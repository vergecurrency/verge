#!/usr/bin/env python3
# Copyright (c) 2026 Verge
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Check that finality stays compatible across partitions with empty epochs."""

from pathlib import Path

from test_framework.authproxy import JSONRPCException
from test_framework.test_framework import VergeTestFramework
from test_framework.util import (
    assert_equal,
    connect_nodes_bi,
    disconnect_nodes,
    sync_blocks,
    wait_until,
)

ACTIVATION_HEIGHT = 1900
EPOCH_SLOTS = 120
SLOT_SECONDS = 30


class PoSFinalitySplitTest(VergeTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.rpc_timewait = 300
        self.extra_args = [["-without-tor", "-posactivationheight={}".format(ACTIVATION_HEIGHT)]
                           for _ in range(self.num_nodes)]

    def mine_to(self, height, address):
        miner = self.nodes[0]
        while miner.getblockcount() < height:
            miner.generatetoaddress(min(100, height - miner.getblockcount()), address)
            sync_blocks(self.nodes, timeout=120)

    def justify_epoch(self, node, wallet, epoch):
        """Produce blocks until this epoch's checkpoint is justified on this branch."""
        for slot in range(5, EPOCH_SLOTS - 2):
            for peer in self.nodes:
                peer.setmocktime(self.final_pow_time + (epoch * EPOCH_SLOTS + slot) * SLOT_SECONDS)
            try:
                wallet.generatestake()
            except JSONRPCException as error:
                if "wallet has no eligible bond in the current slot" not in error.error["message"]:
                    raise
                continue
            info = node.getposinfo()
            assert_equal(info["current_epoch"], epoch)
            if info["latest_justified"]["epoch"] == epoch:
                return info["latest_justified"]["hash"]
        raise AssertionError("Epoch {} was not justified".format(epoch))

    def run_test(self):
        left, right = self.nodes
        for i, node in enumerate(self.nodes):
            node.setstaking(False)
            node.backupwallet(str(Path(self.options.tmpdir) / "default-{}.dat".format(i)))
        address = left.getnewaddress("mining", "legacy")
        self.mine_to(721, address)
        left.createbond(1000)
        self.mine_to(722, address)

        copy = Path(right.datadir) / "regtest" / "wallets" / "staker-copy"
        copy.mkdir(parents=True)
        left.backupwallet(str(copy / "wallet.dat"))
        right.loadwallet("staker-copy")
        staker_copy = right.get_wallet_rpc("staker-copy")

        self.mine_to(ACTIVATION_HEIGHT - 1, address)
        final_pow = left.getbestblockhash()
        self.final_pow_time = left.getblockheader(final_pow)["time"]
        epoch_zero = self.justify_epoch(left, left, 0)
        sync_blocks(self.nodes)
        for node in self.nodes:
            assert_equal(node.getposinfo()["finalized"]["hash"], final_pow)

        self.log.info("Check finality on branches with different empty epochs")
        disconnect_nodes(left, 1)
        disconnect_nodes(right, 0)
        wait_until(lambda: not left.getpeerinfo() and not right.getpeerinfo())
        self.justify_epoch(left, left, 1)
        self.justify_epoch(right, staker_copy, 2)
        self.justify_epoch(left, left, 3)
        self.justify_epoch(right, staker_copy, 4)
        assert left.getbestblockhash() != right.getbestblockhash()
        assert_equal(left.getposinfo()["finalized"]["hash"], epoch_zero)
        assert_equal(right.getposinfo()["finalized"]["hash"], final_pow)

        self.log.info("Check that the branches can converge after reconnecting")
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks(self.nodes, timeout=120)
        assert_equal(left.getposinfo()["finalized"], right.getposinfo()["finalized"])


if __name__ == "__main__":
    PoSFinalitySplitTest().main()
