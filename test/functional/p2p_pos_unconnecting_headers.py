#!/usr/bin/env python3
# Copyright (c) 2026 Verge
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""A connecting PoS header resets the unconnecting-header count, as for PoW."""

import os

from test_framework.mininode import P2PInterface
from test_framework.test_framework import VergeTestFramework
from test_framework.util import assert_equal, disconnect_nodes, wait_until


class PoSHeaderMessage:
    command = b"headers"

    def __init__(self, header):
        self.header = bytes(header)

    def serialize(self):
        return b"\x01" + self.header + b"\x00\x00"


class RawBlockMessage:
    command = b"block"

    def __init__(self, block):
        self.block = bytes.fromhex(block)

    def serialize(self):
        return self.block


class QuietPeer(P2PInterface):
    def on_inv(self, message):
        pass


class PoSUnconnectingHeadersTest(VergeTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.rpc_timewait = 300
        self.extra_args = [["-posactivationheight=1500", "-without-tor"]
                           for _ in range(self.num_nodes)]

    @staticmethod
    def mine(node, count, address):
        while count:
            batch = min(count, 100)
            node.generatetoaddress(batch, address)
            count -= batch

    def stake(self):
        self.timestamp += 30
        self.producer.setmocktime(self.timestamp)
        self.observer.setmocktime(self.timestamp)
        block = self.producer.generatestake()
        return bytes.fromhex(self.producer.getblockheader(block, False)), self.producer.getblock(block, 0), block

    def unconnecting(self, peer, header, count):
        for _ in range(count):
            orphan = bytearray(header)
            orphan[4:36] = os.urandom(32)
            peer.send_message(PoSHeaderMessage(orphan))
        peer.sync_with_ping()

    def run_test(self):
        for i, wallet in enumerate(self.nodes):
            wallet.backupwallet(self.options.tmpdir + "/pq-keypool-{}.dat".format(i))
        self.producer, self.observer = self.nodes
        address = self.producer.getnewaddress("mining", "legacy")
        self.mine(self.producer, 721, address)
        self.producer.createbond(1000)
        self.mine(self.producer, 778, address)
        self.sync_all()
        disconnect_nodes(self.producer, 1)
        disconnect_nodes(self.observer, 0)
        self.timestamp = self.producer.getblockheader(self.producer.getbestblockhash())["time"] // 30 * 30
        peer = self.observer.add_p2p_connection(QuietPeer())

        self.log.info("Unconnecting announcements between connecting ones are not penalized")
        for cycle in range(6):
            header, raw, block = self.stake()
            self.unconnecting(peer, header, 9)
            peer.send_and_ping(PoSHeaderMessage(header))
            peer.send_and_ping(RawBlockMessage(raw))
            wait_until(lambda: self.observer.getbestblockhash() == block)
            assert_equal(self.observer.getpeerinfo()[0]["banscore"], 0)

        self.log.info("Announcing a block the node already has also starts a new count")
        for cycle in range(6):
            self.unconnecting(peer, header, 9)
            peer.send_and_ping(PoSHeaderMessage(header))
            assert_equal(self.observer.getpeerinfo()[0]["banscore"], 0)

        self.log.info("Ten unconnecting announcements in a row still are")
        header, _, _ = self.stake()
        self.unconnecting(peer, header, 10)
        assert_equal(self.observer.getpeerinfo()[0]["banscore"], 20)


if __name__ == "__main__":
    PoSUnconnectingHeadersTest().main()
