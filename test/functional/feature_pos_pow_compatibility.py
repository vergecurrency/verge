#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Keep legacy PoW version flags compatible through the PQPoS boundary."""

import hashlib
import struct

from feature_pos_transition import PoSTransitionTest
from test_framework.util import assert_equal, connect_nodes_bi, sync_blocks, wait_until


POS_MARKER = 1 << 15


class PoSPoWCompatibilityTest(PoSTransitionTest):
    def set_test_params(self):
        super().set_test_params()
        self.activation_height = 1500
        self.extra_args = [["-posactivationheight=1500", "-without-tor",
                            "-blockversion={}".format(4 | POS_MARKER)]
                           for _ in range(self.num_nodes)]

    def check_pow(self, node, block_hash, algorithm=None):
        header = node.getblockheader(block_hash)
        assert_equal(header["proof"], "pow")
        assert header["version"] & POS_MARKER
        assert int(header["bits"], 16) != 0
        raw_header = bytes.fromhex(node.getblockheader(block_hash, False))
        assert_equal(len(raw_header), 80)
        legacy_hash = hashlib.scrypt(raw_header, salt=raw_header, n=1024, r=1, p=1, dklen=32)
        assert_equal(legacy_hash[::-1].hex(), block_hash)
        block = node.getblock(block_hash)
        assert_equal(block["proof"], "pow")
        if algorithm is not None:
            assert_equal(block["algo"], algorithm)
        raw = node.getblock(block_hash, 0)
        assert_equal(node.reserializeblock(raw)["data"], raw)
        assert_equal(node.submitblock(raw), "duplicate")

    def reject_pow_proposal(self, node, raw, parent):
        # Proposal checks skip mining/signature work but must still enforce the
        # height-based proof gate for a legacy-format, marker-bearing header.
        candidate = bytearray.fromhex(raw)
        candidate[4:36] = bytes.fromhex(parent)[::-1]
        struct.pack_into("<I", candidate, 68, node.getblockheader(parent)["time"] + 30)
        assert_equal(node.getblocktemplate({"mode": "proposal", "data": candidate.hex()}),
                     "bad-pow-after-pos")

    def run_test(self):
        producer, observer = self.nodes
        for i, node in enumerate(self.nodes):
            node.setstaking(False)
            node.backupwallet(self.options.tmpdir + "/pow-marker-{}.dat".format(i))
        mining = producer.getnewaddress("mining", "legacy")

        self.log.info("Mine and relay marker-bearing legacy headers for all five PoW algorithms")
        mined = []
        for algorithm in ("scrypt", "groestl", "lyra2re", "blake", "x17"):
            producer.setalgo(algorithm)
            block_hash = producer.generatetoaddress(1, mining)[0]
            sync_blocks(self.nodes)
            for node in self.nodes:
                self.check_pow(node, block_hash, algorithm)
            template = producer.getblocktemplate({}, algorithm)
            assert template["version"] & POS_MARKER
            assert int(template["bits"], 16) != 0
            mined.append((block_hash, algorithm))

        producer.setalgo("scrypt")
        self.mine_blocks(producer, 721 - producer.getblockcount(), mining)
        producer.createbond(2000)
        self.mine_blocks(producer, self.activation_height - 1 - producer.getblockcount(), mining)
        last_pow = producer.getbestblockhash()
        last_pow_raw = producer.getblock(last_pow, 0)
        self.timestamp = self.next_slot(producer.getblockheader(last_pow)["time"])

        self.log.info("Reload historical PoW indexes and rebuild chainstate before activation")
        self.restart_node(0, self.args("-reindex-chainstate"))
        self.restart_node(1, self.args("-reindex"))
        for node in self.nodes:
            wait_until(lambda: node.getbestblockhash() == last_pow, timeout=120)
            for block_hash, algorithm in mined:
                self.check_pow(node, block_hash, algorithm)
            assert_equal(node.verifychain(4, 12), True)
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks(self.nodes)

        self.log.info("The same PoW flags cannot bypass mandatory PQPoS at activation")
        self.reject_pow_proposal(producer, last_pow_raw, last_pow)
        first_pos = self.stake(producer)
        sync_blocks(self.nodes)
        for node in self.nodes:
            assert_equal(node.getblockcount(), self.activation_height)
            assert_equal(node.getblock(first_pos)["proof"], "pos")
            assert_equal(node.getblockheader(first_pos)["bits"], "00000000")
            assert_equal(len(bytes.fromhex(node.getblockheader(first_pos, False))), 112)
        signed_raw = producer.getblock(first_pos, 0)
        self.reject_pow_proposal(producer, last_pow_raw, first_pos)

        self.log.info("Restart preserves the existing PQPoS wire format and block identity")
        self.restart_node(1, self.args())
        assert_equal(observer.getbestblockhash(), first_pos)
        assert_equal(observer.getblock(first_pos, 0), signed_raw)
        assert_equal(observer.verifychain(4, 12), True)
        for block_hash, algorithm in mined:
            self.check_pow(observer, block_hash, algorithm)
        connect_nodes_bi(self.nodes, 0, 1)
        self.stake(producer)
        sync_blocks(self.nodes)


if __name__ == "__main__":
    PoSPoWCompatibilityTest().main()
