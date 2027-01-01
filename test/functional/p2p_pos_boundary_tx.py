#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Peers on either side of PoS activation refuse each other's transactions
without penalizing the sender."""

import os

from test_framework.mininode import P2PInterface
from test_framework.test_framework import VergeTestFramework
from test_framework.util import assert_equal, connect_nodes, sync_blocks, wait_until

ACTIVATION_HEIGHT = 1500


class RawTransaction:
    command = b"tx"

    def __init__(self, raw):
        self.raw = raw

    def serialize(self):
        return bytes.fromhex(self.raw)


class PoSBoundaryTransactionTest(VergeTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.extra_args = [["-without-tor", "-dnsseed=0",
                            "-posactivationheight={}".format(ACTIVATION_HEIGHT)]] * 2

    def run_test(self):
        ahead, behind = self.nodes
        for i, node in enumerate(self.nodes):
            node.backupwallet(os.path.join(self.options.tmpdir, "wallet-{}.dat".format(i)))
        address = ahead.getnewaddress("", "legacy")
        for _ in range(3):
            ahead.generatetoaddress(100, address)
        ahead.sendtoaddress(behind.getnewaddress("", "legacy"), 100)
        while ahead.getblockcount() < ACTIVATION_HEIGHT - 2:
            ahead.generatetoaddress(min(100, ACTIVATION_HEIGHT - 2 - ahead.getblockcount()), address)
        sync_blocks(self.nodes, timeout=300)

        self.log.info("Only one node has the last proof-of-work block")
        behind.setnetworkactive(False)
        wait_until(lambda: not ahead.getpeerinfo() and not behind.getpeerinfo())
        ahead.generatetoaddress(1, address)
        old_format = behind.getrawtransaction(behind.sendtoaddress(address, 5))
        new_format = ahead.getrawtransaction(ahead.sendtoaddress(address, 5))
        behind.setnetworkactive(True)

        for node, raw in ((ahead, old_format), (behind, new_format)):
            peer = node.add_p2p_connection(P2PInterface())
            peer.wait_for_verack()
            before = node.getmempoolinfo()["size"]
            peer.send_message(RawTransaction(raw))
            peer.sync_with_ping()
            assert_equal(node.getmempoolinfo()["size"], before)
            assert_equal([info["banscore"] for info in node.getpeerinfo()], [0])
            node.disconnect_p2ps()
            wait_until(lambda: not node.getpeerinfo())

        connect_nodes(behind, 0)
        sync_blocks(self.nodes)


if __name__ == "__main__":
    PoSBoundaryTransactionTest().main()
