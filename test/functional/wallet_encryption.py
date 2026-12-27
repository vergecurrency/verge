#!/usr/bin/env python3
# Copyright (c) 2016-2017 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test Wallet encryption"""

from pathlib import Path
import time

from test_framework.address import byte_to_base58
from test_framework.test_framework import VergeTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
    assert_greater_than,
    assert_greater_than_or_equal,
)

class WalletEncryptionTest(VergeTestFramework):
    def add_options(self, parser):
        parser.add_argument("--previous-verged", help="Exercise cleanup of an existing encrypted Berkeley DB wallet")

    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        self.extra_args = [["-without-tor", "-posactivationheight=1500", "-keypool=1000"]]
        self.rpc_timewait = 300

    def setup_nodes(self):
        if not self.options.previous_verged:
            return super().setup_nodes()
        self.add_nodes(1, self.extra_args, binary=[self.options.previous_verged])
        self.start_nodes()

    @staticmethod
    def seed_unused_page_space(wallet_file, payload):
        """Model a prior rewrite leaving synthetic secrets in unused B-tree space."""
        data = bytearray(wallet_file.read_bytes())
        order = "little" if int.from_bytes(data[12:16], "little") == 0x53162 else "big"
        assert_equal(int.from_bytes(data[12:16], order), 0x53162)
        page_size = int.from_bytes(data[20:24], order)
        assert page_size and len(data) % page_size == 0
        for offset in range(page_size, len(data), page_size):
            if data[offset + 25] != 5:  # B-tree leaf
                continue
            entries = int.from_bytes(data[offset + 20:offset + 22], order)
            free_end = int.from_bytes(data[offset + 22:offset + 24], order)
            start = 26 + 2 * entries  # Page header and record offsets
            if free_end - start >= len(payload):
                data[offset + start:offset + start + len(payload)] = payload
                wallet_file.write_bytes(data)
                return
        raise AssertionError("No free space in B-tree leaf pages")

    def run_test(self):
        passphrase = "WalletPassphrase"
        passphrase2 = "SecondWalletPassphrase"

        # Make sure the wallet isn't encrypted first
        node = self.nodes[0]
        address = node.getnewaddress("", "legacy")
        privkey = self.nodes[0].dumpprivkey(address)
        assert_equal(privkey[:1], "c")
        assert_equal(len(privkey), 52)

        # Public synthetic keys. Check the raw file, including unused database
        # space, because a database cursor only visits live records.
        entropy = bytes.fromhex("7f" * 24)
        mnemonic = "legal winner thank year wave sausage worth useful " * 2 + "legal will"
        legacy_secret = bytes.fromhex("fd39cc99c505ead3d6f535beb4bc2bd1635a3b79290095374ce7063f6c199c51")
        node.setpqhdseed(mnemonic, {"rescan": False})
        pq_address = node.getnewpqaddress()
        node.importprivkey(byte_to_base58(legacy_secret + b"\x01", 239), "", False)
        wallet_dir = Path(node.datadir) / "regtest" / "wallets"
        wallet_file = wallet_dir / "wallet.dat"
        before = Path(node.datadir) / "before-encryption.dat"
        node.backupwallet(str(before))
        plaintext = before.read_bytes()
        assert entropy in plaintext, "Fixture must store the test entropy before encryption"
        assert legacy_secret in plaintext, "Fixture must store the test legacy key before encryption"

        self.log.info("Checking raw wallet bytes after encryption")
        node.encryptwallet(passphrase)
        node.wait_until_stopped()
        if self.options.previous_verged:
            self.log.info("Upgrading an encrypted wallet with synthetic plaintext in unused space")
            self.seed_unused_page_space(wallet_file, entropy + legacy_secret)
            node.args[0] = self.options.verged
            self.start_node(0)
            self.stop_node(0)
        encrypted = wallet_file.read_bytes()
        assert entropy not in encrypted, "Encrypted wallet contains plaintext PQ entropy"
        assert legacy_secret not in encrypted, "Encrypted wallet contains a plaintext legacy key"

        self.log.info("Encrypted backups copy live records without copying unused page space")
        self.seed_unused_page_space(wallet_file, entropy + legacy_secret)
        self.start_node(0)
        backup_dir = wallet_dir / "encrypted-backup"
        backup_dir.mkdir()
        backup_file = backup_dir / "wallet.dat"
        node.backupwallet(str(backup_file))
        encrypted = backup_file.read_bytes()
        assert entropy not in encrypted, "New backup contains plaintext PQ entropy"
        assert legacy_secret not in encrypted, "New backup contains a plaintext legacy key"

        # Test that the wallet is encrypted
        assert_raises_rpc_error(-13, "Please enter the wallet passphrase with walletpassphrase first", self.nodes[0].dumpprivkey, address)

        # Check that walletpassphrase works
        self.nodes[0].walletpassphrase(passphrase, 2)
        assert_equal(privkey, self.nodes[0].dumpprivkey(address))

        # Check that the timeout is right
        time.sleep(2)
        assert_raises_rpc_error(-13, "Please enter the wallet passphrase with walletpassphrase first", self.nodes[0].dumpprivkey, address)

        # Test wrong passphrase
        assert_raises_rpc_error(-14, "wallet passphrase entered was incorrect", self.nodes[0].walletpassphrase, passphrase + "wrong", 10)

        # Test walletlock
        self.nodes[0].walletpassphrase(passphrase, 84600)
        assert_equal(privkey, self.nodes[0].dumpprivkey(address))
        self.nodes[0].walletlock()
        assert_raises_rpc_error(-13, "Please enter the wallet passphrase with walletpassphrase first", self.nodes[0].dumpprivkey, address)

        # Test passphrase changes
        self.nodes[0].walletpassphrasechange(passphrase, passphrase2)
        assert_raises_rpc_error(-14, "wallet passphrase entered was incorrect", self.nodes[0].walletpassphrase, passphrase, 10)
        self.nodes[0].walletpassphrase(passphrase2, 10)
        assert_equal(privkey, self.nodes[0].dumpprivkey(address))
        self.nodes[0].walletlock()

        # Test timeout bounds
        assert_raises_rpc_error(-8, "Timeout cannot be negative.", self.nodes[0].walletpassphrase, passphrase2, -10)
        # Check the timeout
        # Check a time less than the limit
        MAX_VALUE = 100000000
        expected_time = int(time.time()) + MAX_VALUE - 600
        self.nodes[0].walletpassphrase(passphrase2, MAX_VALUE - 600)
        actual_time = self.nodes[0].getwalletinfo()['unlocked_until']
        assert_greater_than_or_equal(actual_time, expected_time)
        assert_greater_than(expected_time + 5, actual_time) # 5 second buffer
        # Check a time greater than the limit
        expected_time = int(time.time()) + MAX_VALUE - 1
        self.nodes[0].walletpassphrase(passphrase2, MAX_VALUE + 1000)
        actual_time = self.nodes[0].getwalletinfo()['unlocked_until']
        assert_greater_than_or_equal(actual_time, expected_time)
        assert_greater_than(expected_time + 5, actual_time) # 5 second buffer

        self.log.info("The encrypted backup restores both classes of keys")
        self.restart_node(0, self.extra_args[0] + ["-wallet=" + backup_dir.name])
        assert_raises_rpc_error(-13, "Please enter the wallet passphrase", node.dumpprivkey, address)
        node.walletpassphrase(passphrase, 30)
        assert_equal(node.getpqhdseed()["mnemonic"], mnemonic)
        assert_equal(node.getaddressinfo(pq_address)["ismine"], True)
        assert_equal(node.dumpprivkey(address), privkey)

if __name__ == '__main__':
    WalletEncryptionTest().main()
