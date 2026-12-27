#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Recover automatic PQ change and bond credentials from a prior full backup."""

from decimal import Decimal
from pathlib import Path

from test_framework.test_framework import VergeTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
    sync_blocks,
    sync_mempools,
)


class PQBackupTest(VergeTestFramework):
    def set_test_params(self):
        self.num_nodes = 3
        self.setup_clean_chain = True
        self.rpc_timewait = 300
        self.extra_args = [["-without-tor", "-posactivationheight=1500"] for _ in range(3)]
        # Recovering a phrase needs the default address lookahead.
        self.extra_args[2].append("-keypool=1000")

    def stake(self, node, unable=None):
        self.timestamp += 30
        for peer in self.nodes:
            peer.setmocktime(self.timestamp)
        if unable is not None:
            assert_raises_rpc_error(-1, "no eligible bond", unable.generatestake)
        node.generatestake()
        sync_blocks(self.nodes)

    def run_test(self):
        sender, observer, mixed_node = self.nodes
        for node in self.nodes:
            node.setstaking(False)
        mining = sender.getnewaddress("mining", "legacy")
        destination = observer.getnewpqaddress("recipient")
        for count in [100] * 7 + [31]:
            sender.generatetoaddress(count, mining)
        sync_blocks(self.nodes)

        self.log.info("No unbacked internal key can receive change or bonding principal")
        assert_equal(sender.getwalletinfo()["pq_backup_required"], True)
        assert_raises_rpc_error(-4, "needs a backup", sender.sendtoaddress, destination, 100)
        assert_raises_rpc_error(-4, "needs a backup", sender.createbond, 2000)
        assert_equal(sender.getrawmempool(), [])

        restored_dir = Path(observer.datadir) / "regtest" / "wallets" / "recovered"
        restored_dir.mkdir()
        sender.backupwallet(str(restored_dir / "wallet.dat"))
        assert_equal(sender.getwalletinfo()["pq_backed_up_internal_keys"], 1000)
        payment = sender.sendtoaddress(destination, 100)
        bond = sender.createbond(2000)
        # Holds the signing key of this bond, but not of the later automatic one.
        mixed_dir = Path(mixed_node.datadir) / "regtest" / "wallets" / "mixed"
        mixed_dir.mkdir()
        sender.backupwallet(str(mixed_dir / "wallet.dat"))
        sender.generatetoaddress(1, mining)
        sync_blocks(self.nodes)
        mature = sum(coin["amount"] for coin in sender.listunspent(720))
        automatic = sender.setstaking(True, mature - Decimal("4000"))
        assert_equal(automatic["status"], "bond_created")
        sender.setstaking(False)
        sender.generatetoaddress(1, mining)
        sync_blocks(self.nodes)
        outputs = sender.getrawtransaction(payment, True)["vout"]
        change = next(v["scriptPubKey"]["addresses"][0] for v in outputs
                      if v["scriptPubKey"].get("addresses", []) != [destination])

        self.log.info("A backup preceding both payments and bonds restores their owners")
        observer.loadwallet(restored_dir.name)
        restored = observer.get_wallet_rpc(restored_dir.name)
        for address in (change, bond["reward_address"], bond["withdrawal_address"]):
            assert_equal(restored.getaddressinfo(address)["ismine"], True)
        owned = {b["txid"] for b in restored.listbonds()}
        assert bond["txid"] in owned
        assert automatic["bond_txid"] in owned

        mixed_node.loadwallet(mixed_dir.name)
        mixed = mixed_node.get_wallet_rpc(mixed_dir.name)
        both = {bond["txid"], automatic["bond_txid"]}

        def check_signing(wallet, status, signable, eligible, owned=both):
            assert_equal({b["txid"]: b["signing_key_available"] for b in wallet.listbonds()},
                         {txid: txid in signable for txid in owned})
            wallet.setstaking(True, wallet.getbalance())
            info = wallet.getstakinginfo()
            wallet.setstaking(False)
            assert_equal(info["status"], status)
            assert_equal(info["active"], status == "staking")
            assert_equal(info["owned_bonds"], len(owned))
            assert_equal(info["bonds_missing_signing_key"], len(owned) - len(signable))
            assert_equal(info["eligible_owned_bonds"], eligible)

        self.log.info("Maturing bonds without their signing key are reported")
        check_signing(sender, "bond_maturing", both, 0)
        check_signing(mixed, "bond_maturing", {bond["txid"]}, 0)
        check_signing(restored, "missing_signing_key", set(), 0)
        assert_equal(restored.getwalletinfo()["pq_backed_up_internal_keys"], 0)
        assert restored.getwalletinfo()["pq_internal_keypool_size"] < 1000
        restored.backupwallet(str(Path(observer.datadir) / "renewed-pq-backup.dat"))
        assert_equal(restored.getwalletinfo()["pq_backed_up_internal_keys"], 1000)
        assert restored.sendtoaddress(destination, 1)
        sync_mempools(self.nodes)

        self.log.info("Eligible bonds without their signing key are never reported as staking")
        while sender.getblockcount() < 1499:
            sender.generatetoaddress(min(100, 1499 - sender.getblockcount()), mining)
        sync_blocks(self.nodes)
        self.timestamp = sender.getblockheader(sender.getbestblockhash())["time"] // 30 * 30
        self.stake(sender)
        check_signing(sender, "staking", both, 2)
        check_signing(mixed, "staking", {bond["txid"]}, 2)
        check_signing(restored, "missing_signing_key", set(), 2)

        self.log.info("A new bond on a phrase-only wallet is signable while the old ones are not")
        mixed_node.createwallet("phrase")
        phrase = mixed_node.get_wallet_rpc("phrase")
        phrase.setpqhdseed(sender.getpqhdseed()["mnemonic"])
        check_signing(phrase, "missing_signing_key", set(), 2)
        phrase.backupwallet(str(Path(mixed_node.datadir) / "phrase-backup.dat"))
        new_bond = phrase.createbond(1000)["txid"]
        sync_mempools(self.nodes)
        self.stake(sender, unable=phrase)
        check_signing(phrase, "bond_maturing", {new_bond}, 2, both | {new_bond})

        self.log.info("Locked wallets report the same signing keys")
        phrase.encryptwallet("passphrase")
        mixed_node.wait_until_stopped()
        self.start_node(2, self.extra_args[2] + ["-mocktime={}".format(self.timestamp)])
        mixed_node.loadwallet("phrase")
        phrase = mixed_node.get_wallet_rpc("phrase")
        assert_equal({b["txid"]: b["signing_key_available"] for b in phrase.listbonds()},
                     {txid: txid == new_bond for txid in both | {new_bond}})
        assert_equal(phrase.getstakinginfo()["bonds_missing_signing_key"], 2)
        self.restart_node(0)
        assert sender.getwalletinfo()["pq_backed_up_internal_keys"] < 1000
        assert_equal(sender.getwalletinfo()["pq_backup_required"], False)


if __name__ == "__main__":
    PQBackupTest().main()
