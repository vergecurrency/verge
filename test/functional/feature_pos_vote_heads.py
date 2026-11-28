#!/usr/bin/env python3
# Copyright (c) 2026 Verge
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Check independent PoS producers converge without orphan-header history."""

import time
from pathlib import Path

from test_framework.authproxy import JSONRPCException
from test_framework.test_framework import VergeTestFramework
from test_framework.util import (
    assert_equal,
    connect_nodes_bi,
    disconnect_nodes,
    sync_blocks,
    sync_mempools,
    wait_until,
)


class PoSVoteHeadsTest(VergeTestFramework):
    def add_options(self, parser):
        parser.add_argument("--reference-binary", help="Run the second producer with a previous daemon for differential validation")

    def setup_nodes(self):
        if not self.options.reference_binary:
            return super().setup_nodes()
        self.add_nodes(self.num_nodes, self.extra_args, binary=[
            self.options.verged, self.options.reference_binary, self.options.verged,
        ])
        self.start_nodes()
        self.import_deterministic_coinbase_privkeys()

    def assert_consensus_matches(self):
        reference = self.nodes[0].getposinfo()
        fields = ("best_block_hash", "state_block_hash", "tracked_bonds",
                  "tracked_bond_value", "latest_votes", "latest_vote_weight",
                  "initial_snapshot", "latest_checkpoint", "latest_justified", "finalized")
        for node in self.nodes[1:]:
            info = node.getposinfo()
            for field in fields:
                assert_equal(info[field], reference[field])

    def set_test_params(self):
        self.num_nodes = 3
        self.setup_clean_chain = True
        self.rpc_timewait = 120
        self.extra_args = [["-posactivationheight=1500", "-without-tor"]
                           for _ in range(self.num_nodes)]

    def setup_network(self):
        self.setup_nodes()
        connect_nodes_bi(self.nodes, 0, 1)

    @staticmethod
    def mine(node, count, address):
        while count:
            batch = min(count, 100)
            node.generatetoaddress(batch, address)
            count -= batch

    def stake(self, producer):
        for _ in range(100):
            self.timestamp += 30
            for node in self.nodes:
                node.setmocktime(self.timestamp)
            try:
                return producer.generatestake()
            except JSONRPCException as error:
                assert "wallet has no eligible bond" in error.error["message"]
        raise AssertionError("No eligible slot in 100 attempts")

    @staticmethod
    def assert_services_ready(node):
        wait_until(lambda: node.getblockchaininfo()["chaincurrentforservices"], timeout=5)
        info = node.getblockchaininfo()
        assert_equal(info["initialblockdownload"], False)
        assert_equal(info["chaincurrentforservices"], True)
        assert_equal(node.getstakinginfo()["chain_current_for_services"], True)

    def run_test(self):
        for i, wallet in enumerate(self.nodes):
            wallet.backupwallet(self.options.tmpdir + "/pq-keypool-{}.dat".format(i))
        first, second, fresh = self.nodes
        address = first.getnewaddress("mining", "legacy")
        self.mine(first, 1, address)
        sync_blocks([first, second])
        self.mine(second, 720, second.getnewaddress("mining", "legacy"))
        sync_blocks([first, second])
        # Prefer this producer's votes without letting it justify alone.
        first_bond = first.createbond(1500)
        second_bond = second.createbond(1000)
        # Test consensus rather than transaction-inventory trickle timing.
        second.sendrawtransaction(first.getrawtransaction(first_bond["txid"]))
        first.sendrawtransaction(second.getrawtransaction(second_bond["txid"]))
        sync_mempools([first, second])
        self.mine(first, 778, address)
        sync_blocks([first, second])
        assert_equal(first.getblockcount(), 1499)
        assert_equal(second.getstakinginfo()["eligible_owned_bonds"], 1)
        self.timestamp = first.getblockheader(first.getbestblockhash())["time"]
        self.timestamp = self.timestamp // 30 * 30
        self.stake(first)
        sync_blocks([first, second])

        self.log.info("Partition independent producers and build competing branches")
        disconnect_nodes(first, 1)
        disconnect_nodes(second, 0)
        for _ in range(3):
            self.stake(first)
            self.stake(second)
        self.stake(second)
        preferred = first.getbestblockhash()
        assert_equal(second.getblockcount(), first.getblockcount() + 1)
        assert first.getbestblockhash() != second.getbestblockhash()
        assert_equal(fresh.getblockcount(), 0)
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks([first, second], timeout=120)
        common = first.getbestblockhash()
        assert_equal(common, preferred)
        for node in (first, second):
            assert not any(tip["status"] == "invalid"
                           for tip in node.getchaintips())
            self.assert_services_ready(node)

        self.log.info("Fresh sync must not require losing-branch headers")
        connect_nodes_bi(self.nodes, 0, 2)
        sync_blocks(self.nodes, timeout=120)
        assert_equal(fresh.getbestblockhash(), common)
        self.assert_consensus_matches()
        log = Path(first.datadir) / "regtest" / "debug.log"
        assert "PoS branch summary cache hit" in log.read_text(encoding="utf-8")
        for node in self.nodes:
            self.assert_services_ready(node)

        self.log.info("Losing headers must not prevent production after missed epochs")
        self.timestamp += 3 * 120 * 30
        for node in self.nodes:
            node.setmocktime(self.timestamp)
        previous_height = first.getblockcount()
        first.setstaking(True, first.getbalance())
        try:
            for _ in range(100):
                self.timestamp += 30
                for node in self.nodes:
                    node.setmocktime(self.timestamp)
                deadline = time.monotonic() + 1.5
                while (first.getblockcount() == previous_height and
                       time.monotonic() < deadline):
                    time.sleep(0.05)
                if first.getblockcount() > previous_height:
                    break
            else:
                raise AssertionError("Automatic staking did not resume in 100 slots")
        finally:
            first.setstaking(False)
        sync_blocks(self.nodes, timeout=120)
        common = first.getbestblockhash()
        self.assert_consensus_matches()
        for node in self.nodes:
            self.assert_services_ready(node)

        self.log.info("Explicit reconsideration and restart retain convergence")
        disconnect_nodes(fresh, 0)
        disconnect_nodes(first, 2)
        fresh.invalidateblock(common)
        assert fresh.getbestblockhash() != common
        fresh.reconsiderblock(common)
        assert_equal(fresh.getbestblockhash(), common)
        for index in (1, 2):
            self.restart_node(index, self.extra_args[index] + [
                "-mocktime={}".format(self.timestamp),
            ])
            assert_equal(self.nodes[index].getbestblockhash(), common)
            self.assert_services_ready(self.nodes[index])
        self.restart_node(2, self.extra_args[2] + [
            "-mocktime={}".format(self.timestamp), "-reindex-chainstate",
        ])
        wait_until(lambda: fresh.getbestblockhash() == common, timeout=120)
        # The tip is visible before the asynchronous startup flush completes.
        wait_until(lambda: not fresh.getblockchaininfo()["initialblockdownload"], timeout=120)
        assert_equal(fresh.getposinfo()["state_block_hash"], common)
        self.assert_services_ready(fresh)
        connect_nodes_bi(self.nodes, 0, 1)
        connect_nodes_bi(self.nodes, 0, 2)
        sync_blocks(self.nodes, timeout=120)
        self.assert_consensus_matches()


if __name__ == "__main__":
    PoSVoteHeadsTest().main()
