#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Exercise optional aggregate indexing, pending stake metrics and pagination."""

from pathlib import Path

from test_framework.authproxy import JSONRPCException
from test_framework.test_framework import VergeTestFramework
from test_framework.util import (
    assert_equal, assert_raises_rpc_error, connect_nodes_bi, disconnect_nodes, sync_blocks,
)


class PoSObservabilityTest(VergeTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.rpc_timewait = 300
        self.base_args = ["-without-tor", "-posactivationheight=1500", "-posunbondingblocks=240"]
        self.extra_args = [self.base_args + ["-posutxoindex=1"], list(self.base_args)]

    def mine(self, count):
        while count:
            size = min(count, 100)
            self.nodes[0].generatetoaddress(size, self.mining)
            count -= size
            sync_blocks(self.nodes)

    def check_index(self):
        node = self.nodes[0]
        info = node.getposutxostats()
        assert_equal(info["available"], True)
        assert_equal(info["bestblockhash"], node.getbestblockhash())
        balances = info["balances"]
        groups = ["legacy_other", "pq_payments", "bonds", "unbonding_locked", "unbonding_unlocked"]
        assert_equal(sum(balances[group]["count"] for group in groups), balances["total"]["count"])
        assert_equal(sum(balances[group]["amount"] for group in groups), balances["total"]["amount"])
        # This deliberately expensive independent check is test-only, not part of polling.
        utxos = node.gettxoutsetinfo()
        assert_equal(balances["total"]["count"], utxos["txouts"])
        assert_equal(balances["total"]["amount"], utxos["total_amount"])
        network = node.getposnetworkstats()
        assert_equal(network["utxo_index"]["available"], True)
        assert_equal(network["bonds"]["unbonding_totals_available"], True)
        assert_equal(network["bonds"]["unbonding_locked"], balances["unbonding_locked"])
        assert_equal(network["bonds"]["unbonding_unlocked"], balances["unbonding_unlocked"])
        assert_equal(network["health"]["scope"], "local_observer")
        return info

    def restart_producer(self, index=True, extra=None):
        args = self.base_args + ["-posutxoindex={}".format(int(index))]
        if hasattr(self, "timestamp"):
            args += ["-mocktime={}".format(self.timestamp)]
        self.restart_node(0, args + (extra or []))
        connect_nodes_bi(self.nodes, 0, 1)

    def stake(self):
        for _ in range(200):
            self.timestamp += 30
            for node in self.nodes:
                node.setmocktime(self.timestamp)
            try:
                block = self.nodes[0].generatestake()
                sync_blocks(self.nodes, wait=0.05)
                return block
            except JSONRPCException as error:
                assert "wallet has no eligible bond" in error.error["message"], error.error
        raise AssertionError("No local eligible slot in 200 attempts")

    def run_test(self):
        producer, observer = self.nodes
        for node in self.nodes:
            node.setstaking(False)
        assert_equal(observer.getposutxostats()["enabled"], False)
        assert not (Path(observer.datadir) / "regtest" / "indexes" / "posutxo").exists()
        self.mining = producer.getnewaddress("mining", "legacy")
        self.mine(731)
        producer.backupwallet(str(Path(producer.datadir) / "pq-observability-backup.dat"))

        self.log.info("Pending bond counters are local, gross, and removed on confirmation")
        bonds = [producer.createbond(2000) for _ in range(2)]
        pending = producer.getmempoolinfo()["staking"]
        assert_equal(pending["local_only"], True)
        assert_equal(pending["bonds"]["transactions"], 2)
        assert_equal(pending["bonds"]["outputs"], 2)
        assert_equal(pending["bonds"]["amount"], 4000)
        assert pending["bonds"]["oldest_time"] is not None
        assert_equal(producer.getposbonds()["bonds"], [])
        self.mine(1)
        assert_equal(producer.getmempoolinfo()["staking"]["bonds"]["transactions"], 0)
        initial = self.check_index()
        assert_equal(initial["balances"]["bonds"]["amount"], 4000)

        self.log.info("Bond inventory uses bounded pages and rejects stale cursors")
        first = producer.getposbonds(1)
        assert_equal(len(first["bonds"]), 1)
        second = producer.getposbonds(1, first["next_cursor"])
        assert_equal(len(second["bonds"]), 1)
        assert_equal(second["next_cursor"], None)
        assert first["bonds"][0]["txid"] != second["bonds"][0]["txid"]
        assert_raises_rpc_error(-8, "between 1 and 1000", producer.getposbonds, 1001)
        self.mine(1)
        assert_raises_rpc_error(-8, "Chain tip changed", producer.getposbonds, 1, first["next_cursor"])

        self.log.info("Clean restart reuses a permanent aggregate checkpoint")
        self.restart_producer()
        assert_equal(self.check_index()["loaded_checkpoint"], True)

        self.log.info("A stale checkpoint rebuilds without reindexing or a transaction index")
        self.restart_producer(index=False)
        self.mine(1)
        self.restart_producer()
        assert_equal(self.check_index()["loaded_checkpoint"], False)

        self.log.info("Competing PoW branches roll aggregates back and increment local replacement counters")
        before = producer.getposnetworkstats()["monitoring"]
        disconnect_nodes(producer, 1)
        disconnect_nodes(observer, 0)
        producer.generatetoaddress(1, self.mining)
        observer.generatetoaddress(2, observer.getnewaddress("fork", "legacy"))
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks(self.nodes)
        self.check_index()
        after = producer.getposnetworkstats()["monitoring"]
        assert after["disconnected_blocks"] > before["disconnected_blocks"]
        assert after["replacement_events"] > before["replacement_events"]
        assert_equal(after["last_replacement"]["depth"], 1)

        self.mine(1499 - producer.getblockcount())
        self.timestamp = producer.getblockheader(producer.getbestblockhash())["time"] // 30 * 30
        self.stake()
        self.log.info("Unbonding totals distinguish pending, locked, unlocked, and spent outputs")
        withdrawal = producer.unbond(bonds[0]["txid"], bonds[0]["vout"])
        assert_equal(producer.getmempoolinfo()["staking"]["unbondings"]["transactions"], 1)
        assert_equal(self.check_index()["balances"]["bonds"]["amount"], 4000)
        self.stake()
        info = self.check_index()
        assert_equal(info["balances"]["bonds"]["amount"], 2000)
        assert_equal(info["balances"]["unbonding_locked"]["amount"], 2000)
        assert_equal(producer.getmempoolinfo()["staking"]["unbondings"]["transactions"], 0)
        for _ in range(241):
            self.stake()
        info = self.check_index()
        assert_equal(info["balances"]["unbonding_locked"]["count"], 0)
        assert_equal(info["balances"]["unbonding_unlocked"]["amount"], 2000)
        tx = producer.gettransaction(withdrawal["txid"])
        decoded = producer.decoderawtransaction(tx["hex"])
        output = next(v for v in decoded["vout"] if v["scriptPubKey"].get("pos", {}).get("type") == "unbond")
        destination = producer.getnewpqaddress("withdrawn")
        producer.backupwallet(str(Path(producer.datadir) / "pq-withdrawn-backup.dat"))
        raw = producer.createrawtransaction([{"txid": withdrawal["txid"], "vout": output["n"]}], {destination: 1999})
        signed = producer.signrawtransactionwithwallet(raw)
        assert_equal(signed["complete"], True)
        producer.sendrawtransaction(signed["hex"])
        self.stake()
        assert_equal(self.check_index()["balances"]["unbonding_unlocked"]["count"], 0)
        pools = producer.getpospoolinfo()
        assert_equal(pools["local_only"], True)
        for name in ("votes", "vote_evidence", "block_evidence"):
            assert pools[name]["entries"] <= pools[name]["max_entries"]
            assert pools[name]["serialized_bytes"] <= pools[name]["max_serialized_bytes"]
        self.log.info("The optional aggregate index is compatible with pruning")
        self.restart_producer(extra=["-prune=550", "-disablewallet"])
        assert_equal(self.check_index()["loaded_checkpoint"], True)


if __name__ == "__main__":
    PoSObservabilityTest().main()
