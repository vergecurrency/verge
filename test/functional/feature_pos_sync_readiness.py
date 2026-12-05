#!/usr/bin/env python3
# Copyright (c) 2026 Verge
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Pause signing during authenticated catch-up without trusting peer claims."""

import time

from feature_pos_activation import IgnoredBlockMessage, PoSActivationTest
from p2p_pos_prefetch import DownloadPeer, HeaderMessage, RawBlockMessage
from test_framework.authproxy import JSONRPCException
from test_framework.messages import MSG_POS_VOTE, NODE_NETWORK, msg_version
from test_framework.mininode import MESSAGEMAP, mininode_lock
from test_framework.util import (
    assert_equal, assert_raises_rpc_error, disconnect_nodes, sync_blocks,
    sync_mempools, wait_until,
)


class CatchupPeer(DownloadPeer):
    def __init__(self, hashes, headers, blocks):
        super().__init__(hashes, headers, blocks)
        self.votes = set()

    def peer_connect(self, *args, services=NODE_NETWORK, **kwargs):
        super().peer_connect(*args, services=services, send_version=False, **kwargs)
        version = msg_version()
        version.nServices = services
        version.nStartingHeight = 2000000000
        version.addrTo.ip = self.dstaddr
        version.addrTo.port = self.dstport
        self.send_message(version, True)

    def on_inv(self, message):
        self.votes.update(item.hash for item in message.inv if item.type == MSG_POS_VOTE)

    def vote_count(self):
        with mininode_lock:
            return len(self.votes)


class PoSSyncReadinessTest(PoSActivationTest):
    def set_test_params(self):
        super().set_test_params()
        self.activation_height = 1500
        self.extra_args = [["-posactivationheight=1500", "-without-tor"]
                           for _ in range(self.num_nodes)]

    def run_test(self):
        producer, observer = self.nodes
        for i, node in enumerate(self.nodes):
            node.backupwallet(self.options.tmpdir + "/pq-keypool-{}.dat".format(i))
        address = producer.getnewaddress("mining", "legacy")
        self.mine_blocks(producer, 1, address)
        self.mine_blocks(observer, 720, observer.getnewaddress("mining", "legacy"))
        first = producer.createbond(1500)
        second = observer.createbond(1000)
        observer.sendrawtransaction(producer.getrawtransaction(first["txid"]))
        producer.sendrawtransaction(observer.getrawtransaction(second["txid"]))
        sync_mempools(self.nodes)
        self.mine_blocks(producer, 778, address)
        timestamp = producer.getblockheader(producer.getbestblockhash())["time"] // 30 * 30

        def stake():
            nonlocal timestamp
            for _ in range(100):
                timestamp += 30
                for node in self.nodes:
                    node.setmocktime(timestamp)
                try:
                    return producer.generatestake()
                except JSONRPCException as error:
                    assert "wallet has no eligible bond" in error.error["message"]
            raise AssertionError("No eligible slot in 100 attempts")

        anchor = stake()
        sync_blocks(self.nodes)
        disconnect_nodes(producer, 1)
        disconnect_nodes(observer, 0)
        hashes = [int(anchor, 16)]
        headers = [bytes.fromhex(producer.getblockheader(anchor, False))]
        blocks = [bytes.fromhex(producer.getblock(anchor, 0))]
        for _ in range(20):
            block = stake()
            hashes.append(int(block, 16))
            headers.append(bytes.fromhex(producer.getblockheader(block, False)))
            blocks.append(bytes.fromhex(producer.getblock(block, 0)))
        now = timestamp + 300
        observer.setmocktime(now)
        MESSAGEMAP[b"block"] = IgnoredBlockMessage
        peer = observer.add_p2p_connection(CatchupPeer(hashes, headers, blocks))

        def ready():
            return observer.getstakinginfo()["chain_current_for_services"]

        self.log.info("An inflated peer height and unauthenticated header cannot stop staking")
        assert_equal(observer.getpeerinfo()[0]["startingheight"], 2000000000)
        assert_equal(ready(), True)
        peer.send_and_ping(HeaderMessage(headers[1]))
        wait_until(lambda: hashes[1] in peer.block_requests)
        assert_equal(ready(), True)

        self.log.info("Historical authenticated progress pauses block and vote signing")
        peer.send_and_ping(RawBlockMessage(blocks[1]))
        assert_equal(observer.getblockcount(), 1501)
        assert_equal(observer.getblockchaininfo()["initialblockdownload"], False)
        assert_equal(ready(), False)
        assert_raises_rpc_error(-1, "chain is still synchronizing", observer.generatestake)
        other = observer.add_p2p_connection(CatchupPeer(hashes, headers, blocks))
        other.send_and_ping(HeaderMessage())
        assert_equal(ready(), False)
        votes_before = peer.vote_count()
        observer.setstaking(True, observer.getbalance())
        try:
            observer.setmocktime(now + 30)
            time.sleep(2)
            peer.sync_with_ping()
            assert_equal(observer.getblockcount(), 1501)
            assert_equal(peer.vote_count(), votes_before)
        finally:
            observer.setstaking(False)

        self.log.info("Duplicate bodies and withheld headers cannot renew the grace")
        observer.setmocktime(now + 59)
        peer.send_and_ping(RawBlockMessage(blocks[1]))
        peer.send_and_ping(HeaderMessage(headers[2]))
        assert_equal(ready(), False)
        observer.setmocktime(now + 61)
        peer.send_and_ping(RawBlockMessage(blocks[1]))
        assert_equal(ready(), True)

        self.log.info("New authenticated progress renews the pause, not consensus validity")
        for index in range(2, len(blocks)):
            peer.send_and_ping(RawBlockMessage(blocks[index]))
            assert_equal(observer.getblockcount(), 1500 + index)
            assert_equal(ready(), False)
        assert_equal(observer.getbestblockhash(), producer.getbestblockhash())

        self.log.info("The supplying peer can finish an old history without blocking recovery")
        peer.send_and_ping(HeaderMessage())
        assert_equal(ready(), True)

        self.log.info("Current history immediately restores readiness despite the false height claim")
        timestamp = now + 61
        current = stake()
        peer.send_and_ping(RawBlockMessage(bytes.fromhex(producer.getblock(current, 0))))
        assert_equal(observer.getbestblockhash(), current)
        assert_equal(ready(), True)
        assert_equal(observer.getpeerinfo()[0]["banscore"], 0)

        self.log.info("Automatic voting and production resume only after catch-up")
        height_before = observer.getblockcount()
        observer.setmocktime(timestamp + 30)
        observer.setstaking(True, observer.getbalance())
        try:
            wait_until(lambda: peer.vote_count() > votes_before, timeout=15)
            for attempt in range(30):
                if observer.getblockcount() > height_before:
                    break
                observer.setmocktime(timestamp + 60 + attempt * 30)
                deadline = time.monotonic() + 1.5
                while (observer.getblockcount() == height_before and
                       time.monotonic() < deadline):
                    time.sleep(0.05)
            assert observer.getblockcount() > height_before
        finally:
            observer.setstaking(False)
        observer.disconnect_p2ps()


if __name__ == "__main__":
    PoSSyncReadinessTest().main()
