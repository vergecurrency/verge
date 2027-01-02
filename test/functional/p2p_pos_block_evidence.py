#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Evidence of two blocks signed for one slot is announced and served to peers."""

import os
import shutil

from test_framework.messages import CInv, msg_getdata
from test_framework.mininode import MESSAGEMAP, P2PInterface, mininode_lock
from test_framework.test_framework import VergeTestFramework
from test_framework.util import assert_equal, connect_nodes_bi, disconnect_nodes, sync_blocks, wait_until


MSG_POS_BLOCK_EVIDENCE = 7


class BlockEvidenceMessage:
    command = b"posbevid"

    def deserialize(self, stream):
        self.data = stream.read()

    def __repr__(self):
        return "posbevid(%d bytes)" % len(self.data)


MESSAGEMAP[BlockEvidenceMessage.command] = BlockEvidenceMessage


class EvidencePeer(P2PInterface):
    """Downloads no blocks, so evidence can only come from an announcement."""
    def __init__(self):
        super().__init__()
        self.evidence = []

    def on_inv(self, message):
        wanted = [CInv(item.type, item.hash) for item in message.inv if item.type == MSG_POS_BLOCK_EVIDENCE]
        if wanted:
            self.send_message(msg_getdata(wanted))

    def on_posbevid(self, message):
        self.evidence.append(message.data)


class PoSBlockEvidenceTest(VergeTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.rpc_timewait = 300
        self.extra_args = [["-posactivationheight=1500", "-without-tor"] for _ in range(self.num_nodes)]

    def evidence(self, node):
        return node.getpospoolinfo()["block_evidence"]["entries"]

    def run_test(self):
        signer, copy = self.nodes
        for i, node in enumerate(self.nodes):
            node.setstaking(False)
            node.backupwallet(self.options.tmpdir + "/pq-keypool-{}.dat".format(i))
        address = signer.getnewaddress("mining", "legacy")
        for count in (100,) * 7 + (21,):
            signer.generatetoaddress(count, address)
        signer.createbond(1000)
        for count in (100,) * 7 + (78,):
            signer.generatetoaddress(count, address)
        sync_blocks(self.nodes)

        self.log.info("Run a copy of the signer's wallet, which cannot see its signing records")
        backup = self.options.tmpdir + "/signer.dat"
        signer.backupwallet(backup)
        self.stop_node(1)
        wallets = os.path.join(copy.datadir, "regtest", "wallets")
        shutil.copy(backup, os.path.join(wallets, "wallet.dat"))
        self.start_node(1)
        copy.setstaking(False)
        disconnect_nodes(signer, 1)
        disconnect_nodes(copy, 0)
        timestamp = signer.getblockheader(signer.getbestblockhash())["time"] // 30 * 30 + 30
        for node in self.nodes:
            node.setmocktime(timestamp)
        copy.sendtoaddress(copy.getnewaddress(), 1)
        blocks = [signer.generatestake(), copy.generatestake()]
        assert blocks[0] != blocks[1]

        peers = [node.add_p2p_connection(EvidencePeer()) for node in self.nodes]
        for peer in peers:
            peer.wait_for_verack()
            peer.sync_with_ping()
        assert_equal([self.evidence(node) for node in self.nodes], [0, 0])

        self.log.info("Once a node sees both blocks, it announces the proof")
        connect_nodes_bi(self.nodes, 0, 1)
        wait_until(lambda: self.evidence(signer) + self.evidence(copy) > 0)
        wait_until(lambda: any(peer.evidence for peer in peers), timeout=30, lock=mininode_lock)
        for node in self.nodes:
            assert all(peer["banscore"] == 0 for peer in node.getpeerinfo())


if __name__ == "__main__":
    PoSBlockEvidenceTest().main()
