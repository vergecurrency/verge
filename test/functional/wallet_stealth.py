#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.
"""Recognize repeated legacy stealth payments live and after importing the two secrets."""

from pathlib import Path

from test_framework.test_framework import VergeTestFramework
from test_framework.util import assert_equal


class LegacyStealthTest(VergeTestFramework):
    def set_test_params(self):
        self.num_nodes = 3
        self.setup_clean_chain = True
        self.extra_args = [["-without-tor", "-dnsseed=0", "-changetype=legacy"] for _ in range(self.num_nodes)]

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def run_test(self):
        sender, receiver, restored = self.nodes
        mining_address = sender.getnewaddress("", "legacy")
        sender.generatetoaddress(100, mining_address)
        sender.generatetoaddress(50, mining_address)
        self.sync_all()
        sender.backupwallet(str(Path(self.options.tmpdir) / "sender.dat"))
        code = receiver.getnewstealthaddress("reusable")
        keys = receiver.exportstealthaddress(code)
        payments = {sender.sendtostealthaddress(code, amount): amount for amount in (3, 7)}
        self.sync_all()
        sender.generatetoaddress(1, mining_address)
        self.sync_all()

        def check(wallet):
            outputs = wallet.listunspent()
            assert_equal({coin["txid"]: coin["amount"] for coin in outputs}, payments)
            assert_equal(len({coin["address"] for coin in outputs}), 2)
            assert all(coin["spendable"] for coin in outputs)

        check(receiver)
        assert_equal(restored.listunspent(), [])
        restored.importstealthaddress(keys["scan_secret"], keys["spend_secret"], "restored")
        restored.rescanblockchain(0)
        check(restored)


if __name__ == "__main__":
    LegacyStealthTest().main()
