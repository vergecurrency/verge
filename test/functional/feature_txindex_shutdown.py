#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Stop a node while the transaction index is still catching up."""

from pathlib import Path
import shutil

from test_framework.test_framework import VergeTestFramework
from test_framework.util import assert_equal, wait_until


class TxIndexShutdownTest(VergeTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        self.base_args = ["-without-tor", "-dnsseed=0"]
        self.extra_args = [self.base_args]

    def run_test(self):
        node = self.nodes[0]
        address = node.getnewaddress("", "legacy")
        for _ in range(20):
            hashes = node.generatetoaddress(100, address)
        first = node.getblock(node.getblockhash(1))["tx"][0]
        last = node.getblock(hashes[-1])["tx"][0]
        regtest = Path(node.datadir) / "regtest"
        log = regtest / "debug.log"

        interrupted = 0
        for _ in range(10):
            self.stop_node(0)
            shutil.rmtree(str(regtest / "indexes"), ignore_errors=True)
            offset = log.stat().st_size
            self.start_node(0, self.base_args + ["-txindex"])
            # stop_node fails if the process crashes or writes to stderr.
            self.stop_node(0)
            with log.open(encoding="utf-8", errors="ignore") as stream:
                stream.seek(offset)
                output = stream.read()
            assert "Syncing txindex" in output
            interrupted += "txindex is enabled at" not in output
            self.start_node(0, self.base_args)
        self.log.info("Stopped during catch-up in %d of 10 runs", interrupted)
        assert interrupted > 0

        self.log.info("Check that the interrupted index still completes")
        self.stop_node(0)
        shutil.rmtree(str(regtest / "indexes"), ignore_errors=True)
        self.start_node(0, self.base_args + ["-txindex"])
        self.restart_node(0, self.base_args + ["-txindex"])

        def indexed(txid):
            try:
                return node.getrawtransaction(txid, True)["txid"] == txid
            except Exception:
                return False
        wait_until(lambda: indexed(first) and indexed(last), timeout=60)
        assert_equal(node.getblockcount(), 2000)


if __name__ == "__main__":
    TxIndexShutdownTest().main()
