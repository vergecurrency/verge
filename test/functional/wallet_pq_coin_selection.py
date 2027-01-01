#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Pay with larger PQ coins when many small ones would not fit in a transaction."""

from decimal import Decimal
from pathlib import Path

from test_framework.test_framework import VergeTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error, sync_blocks, sync_mempools


class PQCoinSelectionTest(VergeTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.rpc_timewait = 300
        self.extra_args = [["-without-tor", "-posactivationheight=5000"] for _ in range(2)]

    def confirm(self):
        sync_mempools(self.nodes)
        self.nodes[0].generatetoaddress(1, self.mining)
        sync_blocks(self.nodes)

    def run_test(self):
        funder, owner = self.nodes
        for node in self.nodes:
            node.setstaking(False)
            node.backupwallet(str(Path(node.datadir) / "backup.dat"))
        self.mining = funder.getnewaddress("", "legacy")
        for count in [100] * 7 + [60]:
            funder.generatetoaddress(count, self.mining)
        sync_blocks(self.nodes)
        destination = funder.getnewaddress("destination", "legacy")

        funder.sendmany("", {owner.getnewpqaddress(): 10 for _ in range(100)})
        self.confirm()

        self.log.info("Small PQ coins alone are limited by the transaction size")
        assert_raises_rpc_error(-4, "Transaction too large", owner.sendtoaddress, destination, 300)

        self.log.info("Payments that fit still use the small coins")
        payment = owner.sendtoaddress(destination, 150)
        assert_equal(len(owner.getrawtransaction(payment, True)["vin"]), 16)

        self.log.info("A larger coin is used when the small ones would not fit")
        large = funder.sendtoaddress(owner.getnewpqaddress(), 5000)
        self.confirm()
        for amount in (300, 350):
            balance = owner.getbalance()
            payment = owner.sendtoaddress(destination, amount)
            inputs = owner.getrawtransaction(payment, True)["vin"]
            assert_equal(len(inputs), 1)
            self.confirm()
            assert_equal(owner.getbalance(), balance - amount + owner.gettransaction(payment)["fee"])
            assert_equal(funder.gettransaction(payment)["amount"], Decimal(amount))
            if amount == 300:
                assert_equal(inputs[0]["txid"], large)

        self.log.info("An exact match of small coins is not used either when it would not fit")
        owner.createwallet("rewards")
        rewards = owner.get_wallet_rpc("rewards")
        addresses = [rewards.getnewpqaddress() for _ in range(201)]
        rewards.backupwallet(str(Path(owner.datadir) / "rewards.dat"))
        funder.sendmany("", {address: 1 + index / 1000 for index, address in enumerate(addresses[:200])})
        funder.sendtoaddress(addresses[200], 5000)
        self.confirm()
        for amount in (45, 60, 75, 90):
            payment = rewards.sendtoaddress(destination, amount)
            assert len(owner.getrawtransaction(payment, True)["vin"]) <= 26
            self.confirm()
            assert_equal(funder.gettransaction(payment)["amount"], Decimal(amount))


if __name__ == "__main__":
    PQCoinSelectionTest().main()
