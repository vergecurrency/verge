#!/usr/bin/env python3
# Copyright (c) 2015-2017 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test a node with the -disablewallet option.

- Test that validateaddress RPC works when running with -disablewallet
- Test that validateaddress RPC works when no wallet is selected
"""

from test_framework.test_framework import VergeTestFramework
from test_framework.util import *

class DisableWalletTest (VergeTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        self.extra_args = [["-disablewallet"]]

    def run_test (self):
        # Make sure wallet is really disabled
        assert_raises_rpc_error(-32601, 'Method not found', self.nodes[0].getwalletinfo)
        x = self.nodes[0].validateaddress('3J98t1WpEZ73CNmQviecrnyiWrnqRhWNLy')
        assert(x['isvalid'] == False)
        x = self.nodes[0].validateaddress('mneYUmWYsuk7kySiURxCi3AGxrAqZxLgPZ')
        assert(x['isvalid'] == True)

        # generatetoaddress is a wallet command in Verge, so it is gone too
        assert_raises_rpc_error(-32601, 'Method not found', self.nodes[0].generatetoaddress, 1, 'mneYUmWYsuk7kySiURxCi3AGxrAqZxLgPZ')

        if self.is_wallet_compiled():
            # With two wallets loaded, a request that names neither has no wallet to use either.
            self.restart_node(0, ["-wallet=w1", "-wallet=w2"])
            x = self.nodes[0].validateaddress('mneYUmWYsuk7kySiURxCi3AGxrAqZxLgPZ')
            assert_equal(x['isvalid'], True)
            assert_equal(x['ismine'], False)

if __name__ == '__main__':
    DisableWalletTest ().main ()
