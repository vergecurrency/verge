#!/usr/bin/env python3
# Copyright (c) 2026 Verge
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Converge across final-PoW races without weakening certified finality."""

from pathlib import Path

from feature_pos_activation import PoSActivationTest
from test_framework.authproxy import JSONRPCException
from test_framework.messages import COIN
from test_framework.test_node import ErrorMatch
from test_framework.util import (
    assert_equal, assert_raises_rpc_error, connect_nodes_bi, disconnect_nodes,
    sync_blocks, wait_until,
)


class PoSTransitionTest(PoSActivationTest):
    def set_test_params(self):
        super().set_test_params()

    def add_options(self, parser):
        parser.add_argument("--mempool-boundary", action="store_true",
                            help="Exercise replay-format cleanup around activation and restart")
        parser.add_argument("--snapshot-fork", action="store_true",
                            help="Validate two transition branches diverging before the initial snapshot")
        parser.add_argument("--previous-daemon", type=Path,
                            help="Exercise upgrades using a daemon that writes version-2 PoS state")

    def setup_network(self):
        if self.options.previous_daemon:
            self.current_daemon = self.options.verged
            self.options.verged = str(self.options.previous_daemon.resolve(strict=True))
        if self.options.mempool_boundary or self.options.previous_daemon:
            self.activation_height = 1500
            self.extra_args = [["-posactivationheight=1500", "-without-tor"]
                               for _ in range(self.num_nodes)]
        if self.options.snapshot_fork:
            self.activation_height = 2300
            self.extra_args = [["-posactivationheight=2300", "-without-tor"]
                               for _ in range(self.num_nodes)]
        super().setup_network()

    def stake(self, producer):
        for _ in range(100):
            self.timestamp += 30
            for node in self.nodes:
                node.setmocktime(self.timestamp)
            try:
                return producer.generatestake()
            except JSONRPCException as error:
                assert "wallet has no eligible bond" in error.error["message"]
        raise AssertionError("No eligible producer slot in 100 attempts")

    def isolate(self):
        disconnect_nodes(self.nodes[0], 1)
        disconnect_nodes(self.nodes[1], 0)

    def args(self, *extra):
        return self.extra_args[0] + ["-mocktime={}".format(self.timestamp)] + list(extra)

    def run_mempool_boundary(self):
        first, second = self.nodes
        self.log.info("Public networks reject regtest-only consensus overrides")
        self.stop_node(0)
        for network_args in (["-regtest=0", "-testnet=0"], ["-regtest=0", "-testnet=1"]):
            first.assert_start_raises_init_error(
                network_args + ["-without-tor", "-posactivationheight=1500"],
                "PoS activation height may only be overridden on regtest",
                match=ErrorMatch.PARTIAL_REGEX)
            first.assert_start_raises_init_error(
                network_args + ["-without-tor", "-posunbondingblocks=240"],
                "Unbonding delay override is restricted to regtest",
                match=ErrorMatch.PARTIAL_REGEX)
        for value in ("", "720", "-1", "2147483648", "1500garbage"):
            first.assert_start_raises_init_error(
                ["-without-tor", "-posactivationheight=" + value],
                "Invalid PoS activation height", match=ErrorMatch.PARTIAL_REGEX)
        for value in ("0", "239", "20161", "2147483648", "240garbage"):
            first.assert_start_raises_init_error(
                self.extra_args[0] + ["-posunbondingblocks=" + value],
                "Unbonding delay override is restricted to regtest",
                match=ErrorMatch.PARTIAL_REGEX)
        self.start_node(0)
        connect_nodes_bi(self.nodes, 0, 1)
        for i, node in enumerate(self.nodes):
            node.setstaking(False)
            node.backupwallet(self.options.tmpdir + "/pq-boundary-{}.dat".format(i))
        mining = first.getnewaddress("mining", "legacy")
        self.mine_blocks(first, 721, mining)
        first.createbond(2000)
        self.mine_blocks(first, self.activation_height - 2 - first.getblockcount(), mining)
        source = first.listunspent(721)[0]
        destination = first.getnewaddress("replay boundary", "legacy")

        def queue_chain():
            previous = {"txid": source["txid"], "vout": source["vout"]}
            amount = source["amount"]
            raws, txids = [], []
            for _ in range(2):
                raw = first.createrawtransaction([previous], {destination: amount - 1}, 0)
                signed = first.signrawtransactionwithwallet(raw)
                assert_equal(signed["complete"], True)
                decoded = first.decoderawtransaction(signed["hex"])
                assert_equal(decoded["locktime"], 0)
                for node in self.nodes:
                    node.sendrawtransaction(signed["hex"])
                raws.append(signed["hex"])
                txids.append(decoded["txid"])
                previous = {"txid": decoded["txid"], "vout": 0}
                amount -= 1
            return raws, txids

        self.log.info("The last PoW block clears queued legacy parents and descendants")
        legacy_raws, legacy_ids = queue_chain()
        assert_equal(first.decoderawtransaction(legacy_raws[0])["version"], 1)
        assert_equal(first.getblockchaininfo()["maxreorgdepth"], 6)
        first.prioritisetransaction(legacy_ids[0], 0, -1000 * COIN)
        self.mine_blocks(first, 1, mining)
        last_pow = first.getbestblockhash()
        for node in self.nodes:
            info = node.getblockchaininfo()
            assert_equal(info["reorgprotectionmode"], "pos-finality")
            assert_equal(info["maxreorgdepth"], None)
            assert_equal(node.getrawmempool(), [])
            assert_raises_rpc_error(-26, "legacy-tx-after-pos-activation",
                                    node.sendrawtransaction, legacy_raws[0])

        self.log.info("The wallet can abandon the cleared transactions and reuse their inputs")
        source_outpoint = (source["txid"], source["vout"])
        assert source_outpoint not in {(c["txid"], c["vout"]) for c in first.listunspent()}
        first.syncwithvalidationinterfacequeue()
        first.abandontransaction(legacy_ids[0])
        assert source_outpoint in {(c["txid"], c["vout"]) for c in first.listunspent()}

        protected_raws, protected_ids = queue_chain()
        assert_equal(first.decoderawtransaction(protected_raws[0])["version"], 0x05475658)
        self.timestamp = self.next_slot(first.getblockheader(last_pow)["time"])
        self.isolate()
        self.restart_node(0, self.args())
        wait_until(lambda: set(first.getrawmempool()) == set(protected_ids))

        self.log.info("Rolling back before the last PoW block removes protected parents and descendants")
        first.invalidateblock(last_pow)
        assert_equal(first.getblockcount(), self.activation_height - 2)
        assert_equal(first.getrawmempool(), [])
        assert_raises_rpc_error(-26, "pos-tx-before-pos-activation",
                                first.sendrawtransaction, protected_raws[0])
        replacement = first.generatetoaddress(1, first.getnewaddress("replacement", "legacy"))[0]
        assert replacement != last_pow
        for raw in protected_raws:
            first.sendrawtransaction(raw)
        first_pos = self.stake(first)
        assert_equal(first.getblockcount(), self.activation_height)
        assert set(protected_ids).issubset(set(first.getblock(first_pos)["tx"]))
        assert_equal(first.getrawmempool(), [])
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks(self.nodes)
        assert_equal(second.getbestblockhash(), first_pos)

        self.log.info("Disconnecting only the first PoS block retains valid protected transactions")
        self.isolate()
        first.invalidateblock(first_pos)
        assert_equal(first.getblockcount(), self.activation_height - 1)
        assert_equal(set(first.getrawmempool()), set(protected_ids))
        replacement_pos = self.stake(first)
        assert set(protected_ids).issubset(set(first.getblock(replacement_pos)["tx"]))
        assert_equal(first.verifychain(4, 12), True)

    def run_snapshot_fork(self):
        first, second = self.nodes
        addresses = [node.getnewaddress("mining", "legacy") for node in self.nodes]
        for i, node in enumerate(self.nodes):
            node.setstaking(False)
            node.backupwallet(self.options.tmpdir + "/snapshot-fork-{}.dat".format(i))
        self.mine_blocks(first, 721, addresses[0])
        self.mine_blocks(second, 720, addresses[1])
        first.createbond(2000)
        bond = second.createbond(1000)
        first.sendrawtransaction(second.getrawtransaction(bond["txid"]))
        fork_height = self.activation_height - 240 - 2
        self.mine_blocks(first, fork_height - first.getblockcount(), addresses[0])
        self.isolate()
        branches = [node.generatetoaddress(self.activation_height - 1 - fork_height, address)
                    for node, address in zip(self.nodes, addresses)]
        self.timestamp = max(node.getblockheader(branch[-1])["time"]
                             for node, branch in zip(self.nodes, branches))
        self.stake(first)
        second_tip = self.stake(second)
        for block in branches[0]:
            # Side-chain PoW bodies can be stored before a PoS child selects them.
            assert second.submitblock(first.getblock(block, 0)) in (None, "inconclusive")
        assert_equal(second.getbestblockhash(), second_tip)
        first_pos = first.getbestblockhash()
        assert second.submitblock(first.getblock(first_pos, 0)) in (None, "inconclusive")
        tips = {tip["hash"]: tip["status"] for tip in second.getchaintips()}
        assert tips[first_pos] in ("active", "valid-fork")
        assert_equal(first.getposinfo()["initial_snapshot"], second.getposinfo()["initial_snapshot"])
        assert_equal(second.getposinfo()["initial_snapshot"]["bonds"], 2)

    def run_database_upgrade(self):
        producer, observer = self.nodes

        def switch_binary(index):
            self.stop_node(index)
            node = self.nodes[index]
            node.binary = self.current_daemon
            node.args[0] = self.current_daemon

        for i, node in enumerate(self.nodes):
            node.setstaking(False)
            node.backupwallet(str(Path(self.options.tmpdir) / "upgrade-{}.dat".format(i)))
        address = producer.getnewaddress("mining", "legacy")
        self.mine_blocks(producer, 721, address)
        producer.createbond(2000)
        self.mine_blocks(producer, self.activation_height - 240 - producer.getblockcount(), address)
        snapshot = producer.getposinfo()["initial_snapshot"]
        assert_equal(snapshot["bonds"], 1)
        assert_equal(observer.getposinfo()["initial_snapshot"], snapshot)

        self.log.info("Upgrade a pre-activation v2 node with a captured bond snapshot")
        switch_binary(1)
        self.start_node(1)
        assert_equal(observer.getbestblockhash(), producer.getbestblockhash())
        assert_equal(observer.getposinfo()["initial_snapshot"], snapshot)
        connect_nodes_bi(self.nodes, 0, 1)
        self.mine_blocks(producer, self.activation_height - 1 - producer.getblockcount(), address)
        final_pow = producer.getbestblockhash()
        final_pow_time = producer.getblockheader(final_pow)["time"]
        for epoch in (0, 2):
            self.timestamp = final_pow_time + epoch * 120 * 30
            for _ in range(10):
                self.stake(producer)
                sync_blocks(self.nodes)
                if observer.getposinfo()["latest_justified"].get("epoch") == epoch:
                    break
            assert_equal(observer.getposinfo()["latest_justified"]["epoch"], epoch)
        tip = observer.getbestblockhash()
        reference = observer.getposinfo()
        assert_equal(reference["finalized"]["hash"], final_pow)
        self.stop_node(1)

        self.log.info("Require one full replay for the active v2 node and compare finality")
        switch_binary(0)
        producer.assert_start_raises_init_error(
            self.args(), "full -reindex", match=ErrorMatch.PARTIAL_REGEX)
        with (Path(producer.datadir) / "regtest" / "debug.log").open("rb") as log:
            log.seek(0, 2)
            producer.assert_start_raises_init_error(
                self.args("-reindex-chainstate"), "full -reindex", match=ErrorMatch.PARTIAL_REGEX)
            assert b"Wiping LevelDB" not in log.read()
        self.start_node(0, self.args("-reindex"))
        wait_until(lambda: producer.getbestblockhash() == tip, timeout=120)
        for restarted in (False, True):
            if restarted:
                self.restart_node(0, self.args())
            assert_equal(producer.getbestblockhash(), tip)
            actual = producer.getposinfo()
            for field in ("initial_snapshot", "latest_justified", "finalized"):
                assert_equal(actual[field], reference[field])

    def run_test(self):
        if self.options.previous_daemon:
            self.run_database_upgrade()
            return
        if self.options.snapshot_fork:
            self.run_snapshot_fork()
            return
        if self.options.mempool_boundary:
            self.run_mempool_boundary()
            return
        for i, wallet in enumerate(self.nodes):
            wallet.backupwallet(self.options.tmpdir + "/pq-keypool-{}.dat".format(i))
        first, second = self.nodes
        address = first.getnewaddress("mining", "legacy")
        self.mine_blocks(first, 721, address)
        self.mine_blocks(second, 720, second.getnewaddress("mining", "legacy"))
        first_bond = first.createbond(1500)
        second_bond = second.createbond(1000)
        first.sendrawtransaction(second.getrawtransaction(second_bond["txid"]))
        second.sendrawtransaction(first.getrawtransaction(first_bond["txid"]))
        self.mine_blocks(first, self.activation_height - 2 - 1441, address)
        self.isolate()
        pow_a = first.generatetoaddress(1, address)[0]
        pow_b = second.generatetoaddress(1, second.getnewaddress("mining", "legacy"))[0]
        assert pow_a != pow_b
        self.timestamp = max(first.getblockheader(pow_a)["time"],
                             second.getblockheader(pow_b)["time"]) // 30 * 30
        a0 = self.stake(first)
        assert_equal(first.getposinfo()["finalized"], {})

        self.log.info("P2P must fetch a competing last-PoW body and follow its PoS successor")
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks(self.nodes, timeout=120)
        assert_equal(second.getbestblockhash(), a0)
        assert_equal(second.getposinfo()["finalized"], {})
        self.isolate()
        a1 = self.stake(first)
        second.invalidateblock(pow_a)
        assert_equal(second.getbestblockhash(), pow_b)
        b0 = self.stake(second)
        b1 = self.stake(second)
        assert_equal(second.getposinfo()["finalized"], {})
        second.reconsiderblock(pow_a)

        for block_hash in (pow_b, b0, b1):
            first.submitblock(second.getblock(block_hash, 0))
        for block_hash in (pow_a, a0, a1):
            second.submitblock(first.getblock(block_hash, 0))
        selected = a1 if bytes.fromhex(pow_a)[::-1] < bytes.fromhex(pow_b)[::-1] else b1
        for node in self.nodes:
            assert_equal(node.getbestblockhash(), selected)
            assert_equal(node.getposinfo()["finalized"], {})
        winner, loser = (first, second) if selected == a1 else (second, first)
        selected_pow = pow_a if selected == a1 else pow_b
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks(self.nodes)

        self.log.info("Reindex and restart preserve the same uncertified transition choice")
        self.restart_node(0, self.args("-reindex-chainstate"))
        wait_until(lambda: first.getbestblockhash() == selected, timeout=120)
        self.restart_node(1, self.args())
        assert_equal(second.getbestblockhash(), selected)
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks(self.nodes)

        self.log.info("A later target epoch permits safe voting after an uncertified anchor change")
        activation_slot = first.getblockheader(selected_pow)["time"] // 30 + 1
        self.timestamp = max(self.timestamp, (activation_slot + 120) * 30 - 30)
        self.stake(winner)
        sync_blocks(self.nodes)
        self.stake(loser)
        sync_blocks(self.nodes)
        self.stake(winner)
        sync_blocks(self.nodes)
        assert_equal(first.getposinfo()["latest_justified"]["epoch"], 1)

        self.timestamp = max(self.timestamp, (activation_slot + 240) * 30 - 30)
        for producer in (winner, loser, winner):
            self.stake(producer)
            sync_blocks(self.nodes)
        finality = first.getposinfo()["finalized"]
        assert_equal(finality["epoch"], 1)
        assert_raises_rpc_error(-20, "cannot invalidate finalized PoS history",
                                first.invalidateblock, finality["hash"])

        self.log.info("Signed PoS RPC submission works with a locked or absent wallet")
        self.isolate()
        first.encryptwallet("isolated-transition-test")
        first.wait_until_stopped()
        self.start_node(0, self.args())
        assert_equal(first.getwalletinfo()["unlocked_until"], 0)
        signed = self.stake(second)
        raw = second.getblock(signed, 0)
        assert_equal(first.submitblock(raw), None)
        assert_equal(first.submitblock(raw), "duplicate")
        assert_equal(first.getbestblockhash(), signed)

        self.restart_node(0, self.args("-disablewallet"))
        signed = self.stake(second)
        raw = second.getblock(signed, 0)
        stream = self.extension_stream(second, signed)
        offset = stream.tell() + 1 + 295 + 273 - 64
        damaged = bytearray.fromhex(raw)
        damaged[offset:offset + 64] = bytes(64)
        assert_equal(first.submitblock(damaged.hex()), "bad-pos-signature")
        assert_equal(first.submitblock(raw), None)
        assert_equal(first.getbestblockhash(), signed)
        assert_equal(first.getposinfo()["finalized"], second.getposinfo()["finalized"])


if __name__ == "__main__":
    PoSTransitionTest().main()
