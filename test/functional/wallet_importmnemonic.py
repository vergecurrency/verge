#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.

"""Recover vergexvr legacy/PQ keys from a phrase without replacing a Core wallet."""

from decimal import Decimal
import json
from pathlib import Path
from shutil import copyfile

from test_framework.test_framework import VergeTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error, connect_nodes_bi, sync_mempools


# PUBLIC test phrase and addresses independently derived by vergexvr, empty passphrase.
MNEMONIC = "abandon " * 17 + "agent"
LEGACY = "n1eTTxZtaFT6dTo3rMT2b5yHtPCraewKQR"
PQ = "vergeqxreg1crrdf9rw5gcg0q3qd75tg34va5lxmjjzn7mfqup5w3h79a2u86as80j7g4"
LEGACY_CHANGE = "mvymiiqfRyJnPPA7wmGGunDaZEJP6Wphs5"
PQ_CHANGE = "vergeqxreg1hx8zquvr8xlypqhazx94q3zh2v3e5l0p7apnq92rs32kpx66ue2sjtu7kj"


class ImportMnemonicTest(VergeTestFramework):
    def add_options(self, parser):
        parser.add_argument("--previous-verged", help="Also exercise a funded wallet upgrade from a pre-PQ-HD binary")

    def setup_nodes(self):
        if not self.options.previous_verged:
            return super().setup_nodes()
        self.add_nodes(self.num_nodes, self.extra_args,
                       binary=[self.options.previous_verged, self.options.verged])
        self.start_nodes()
        old = self.nodes[0]
        self.log.info("Preserve funded legacy and independent PQ keys across a real binary upgrade")
        mining = old.getnewaddress("old mining", "legacy")
        independent = old.getnewpqaddress("old PQ")
        old.generatetoaddress(121, mining)
        balance = old.getbalance()
        assert balance > 0
        self.stop_node(0)
        old.args[0] = self.options.verged
        self.start_node(0)
        assert_equal(old.getbalance(), balance)
        assert_equal(old.getaddressinfo(mining)["ismine"], True)
        assert_equal(old.getaddressinfo(independent)["ismine"], True)
        assert "pq_hd" not in old.getaddressinfo(independent)
        assert_equal(old.getwalletinfo()["pq_hd"]["enabled"], False)
        assert_equal(old.getaddressinfo(old.getnewpqaddress())["pq_hd"]["index"], 0)
        self.import_deterministic_coinbase_privkeys()

    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2
        self.rpc_timewait = 300
        self.extra_args = [["-without-tor", "-dnsseed=0", "-keypool=2", "-posactivationheight=1500"]
                           for _ in range(self.num_nodes)]

    def run_test(self):
        funder, owner = self.nodes
        for node in self.nodes:
            node.setstaking(False)
        original = owner.getnewaddress("original", "legacy")
        original_pq = owner.getnewpqaddress("original PQ")
        original_info = owner.getwalletinfo()

        self.log.info("Generate only 24 words and leave existing wallet generation unchanged")
        first = owner.createmnemonic()
        second = owner.createmnemonic()
        assert_equal(first["word_count"], 24)
        assert_equal(len(first["mnemonic"].split()), 24)
        assert first["mnemonic"] != second["mnemonic"]
        assert_equal(owner.getwalletinfo()["hdseedid"], original_info["hdseedid"])
        assert_equal(owner.getwalletinfo()["keypoolsize"], original_info["keypoolsize"])

        self.log.info("Reject unsupported phrases and options without importing any addresses")
        options = {"range": [0, 1], "rescan": False}
        for phrase in ("abandon " * 11 + "about", "abandon " * 18, "not a recovery phrase"):
            assert_raises_rpc_error(-5, "", owner.importmnemonic, phrase, options)
        for bad in ({"passphrase": ""}, {"account": -1}, {"account": 0.5},
                    {"account": 2147483648}, {"range": [0, 1000]}, {"range": [2, 1]},
                    {"range": [0]}, {"branch": "other"}, {"type": "other"}, {"rescan": 1}):
            assert_raises_rpc_error(-8, "", owner.importmnemonic, MNEMONIC, bad)
        assert_equal(owner.getaddressinfo(LEGACY)["ismine"], False)
        assert_equal(owner.getaddressinfo(PQ)["ismine"], False)

        self.log.info("Fund both address families and branches before restoring the phrase")
        mining = funder.getnewaddress("", "legacy")
        funder.generatetoaddress(121, mining)
        self.sync_all()
        funder.backupwallet(str(Path(funder.datadir) / "funding-backup.dat"))
        funding = funder.sendmany("", {LEGACY: 5, PQ: 7, LEGACY_CHANGE: 3, PQ_CHANGE: 4})
        funder.generatetoaddress(1, mining)
        self.sync_all()
        assert_equal(owner.getbalance(), 0)
        restored = owner.importmnemonic(MNEMONIC, {"range": [0, 1]})
        assert_equal(restored["imported"], 8)
        assert_equal(restored["already_owned"], 0)
        assert_equal(restored["rescan_completed"], True)
        assert_equal(restored["pq_profile"], "verge-pq-hd-v1")
        assert_equal(owner.getbalance(), 19)
        received = {(a["type"], a["branch"], a["index"]): a["address"] for a in restored["addresses"]}
        assert_equal(received[("legacy", 0, 0)], LEGACY)
        assert_equal(received[("pq", 0, 0)], PQ)
        assert_equal(received[("legacy", 1, 0)], LEGACY_CHANGE)
        assert_equal(received[("pq", 1, 0)], PQ_CHANGE)
        for address in received.values():
            assert_equal(owner.getaddressinfo(address)["ismine"], True)
        assert_equal(owner.getaddressinfo(original)["ismine"], True)
        assert_equal(owner.getaddressinfo(original_pq)["ismine"], True)
        assert_equal(owner.getwalletinfo()["hdseedid"], original_info["hdseedid"])

        self.log.info("Repeated imports preserve labels, and CLI parses positional and named options")
        owner.setlabel(LEGACY, "customer label")
        duplicate = owner.importmnemonic(MNEMONIC, options)
        assert_equal(duplicate["imported"], 0)
        assert_equal(duplicate["already_owned"], 8)
        assert_equal(duplicate["rescan_completed"], False)
        assert LEGACY in owner.getaddressesbylabel("customer label")
        cli_options = {"range": [0, 0], "type": "pq", "branch": "receive", "rescan": False}
        positional = owner.cli("-regtest", "-stdin", input=MNEMONIC + "\n" + json.dumps(cli_options) + "\n").importmnemonic()
        assert_equal(positional["addresses"][0]["address"], PQ)
        named = owner.cli("-regtest").importmnemonic(mnemonic=MNEMONIC, options=json.dumps(cli_options))
        assert_equal(named["addresses"][0]["address"], PQ)

        self.log.info("Encrypted imported keys survive restart and sign a mixed legacy/PQ transaction")
        owner.encryptwallet("wallet-encryption-password")
        owner.wait_until_stopped()
        self.start_node(1)
        assert_raises_rpc_error(-13, "walletpassphrase", owner.importmnemonic, MNEMONIC, options)
        owner.walletpassphrase("wallet-encryption-password", 300)
        connect_nodes_bi(self.nodes, 0, 1)
        assert_equal(owner.getbalance(), 19)
        utxos = owner.listunspent(1, 9999999, [LEGACY, PQ, LEGACY_CHANGE, PQ_CHANGE])
        assert_equal(len(utxos), 4)
        assert_equal({coin["txid"] for coin in utxos}, {funding})
        inputs = [{"txid": coin["txid"], "vout": coin["vout"]} for coin in utxos]
        destination = funder.getnewpqaddress("recovered spend")
        raw = owner.createrawtransaction(inputs, {destination: Decimal("16")})
        signed = owner.signrawtransactionwithwallet(raw)
        assert_equal(signed["complete"], True)
        txid = owner.sendrawtransaction(signed["hex"])
        sync_mempools(self.nodes)
        funder.generatetoaddress(1, mining)
        self.sync_all()
        assert owner.gettransaction(txid)["confirmations"] > 0
        assert_equal(owner.getbalance(), 0)

        self.log.info("Explicit range extension and new 24-word phrases restore reproducibly")
        extended = owner.importmnemonic(MNEMONIC, dict(cli_options, range=[2, 2]))
        assert_equal(extended["imported"], 1)
        assert extended["addresses"][0]["address"] not in received.values()
        generated = owner.importmnemonic(first["mnemonic"], cli_options)
        repeated = owner.importmnemonic(first["mnemonic"], cli_options)
        assert_equal(generated["imported"], 1)
        assert_equal(repeated["already_owned"], 1)
        assert_equal(generated["addresses"][0]["address"], repeated["addresses"][0]["address"])
        assert_equal(owner.getaddressinfo(original)["ismine"], True)
        assert_equal(owner.getaddressinfo(original_pq)["ismine"], True)

        self.log.info("An active seed drives normal receiving and change without resetting on restart")
        owner.createwallet("derived")
        derived = owner.get_wallet_rpc("derived")
        original_seed = derived.getpqhdseed()
        assert_equal(len(original_seed["mnemonic"].split()), 24)
        assert_equal(original_seed["seed_id"], derived.getwalletinfo()["pq_hd"]["seed_id"])
        status = derived.setpqhdseed(MNEMONIC, {"rescan": False, "backup_confirmed": True})
        assert_equal(status["word_count"], 18)
        assert_equal(derived.getnewaddress(), PQ)
        assert_equal(derived.getrawchangeaddress(), PQ_CHANGE)
        assert_equal(derived.getaddressinfo(PQ)["pq_hd"]["branch"], 0)
        assert_equal(derived.getaddressinfo(PQ_CHANGE)["pq_hd"]["branch"], 1)
        assert_equal(derived.getpqhdseed(original_seed["seed_id"])["mnemonic"], original_seed["mnemonic"])
        self.restart_node(1)
        derived = owner.get_wallet_rpc(owner.loadwallet("derived")["name"])
        assert_equal(derived.getpqhdseed()["mnemonic"], MNEMONIC)
        derived.setpqhdseed(MNEMONIC, {"rescan": False})
        assert_equal(derived.getaddressinfo(derived.getnewaddress())["pq_hd"]["index"], 1)

        self.log.info("Recover post-backup outputs with the original wallet.dat removed")
        connect_nodes_bi(self.nodes, 0, 1)
        owner.createwallet("disposable")
        source = owner.get_wallet_rpc("disposable")
        recovery = source.getpqhdseed()["mnemonic"]
        data = Path(owner.datadir)
        backup = data / "before-deposits.dat"
        source.backupwallet(str(backup))
        deposits = []
        for index in range(4):
            receiving, change = source.getnewaddress(), source.getrawchangeaddress()
            for branch, address in enumerate((receiving, change)):
                meta = source.getaddressinfo(address)["pq_hd"]
                assert_equal((meta["branch"], meta["index"]), (branch, index + (branch == 0)))
            funding = funder.sendmany("", {receiving: 5, change: 4})
            self.sync_all()
            funder.generatetoaddress(1, mining)
            self.sync_all()
            deposits.extend([(receiving, funding, 5), (change, funding, 4)])
        assert_equal(len({address for address, _, _ in deposits}), 8)
        assert_equal(source.getbalance(), 36)
        self.stop_node(1)
        wallet_file = data / "regtest" / "wallets" / "disposable" / "wallet.dat"
        wallet_file.rename(data / "original-unavailable.dat")
        copyfile(backup, wallet_file)
        self.start_node(1)
        connect_nodes_bi(self.nodes, 0, 1)
        restored = owner.get_wallet_rpc(owner.loadwallet("disposable")["name"])
        assert_equal(restored.getbalance(), 36)

        owner.createwallet("phrase-only")
        fresh = owner.get_wallet_rpc("phrase-only")
        assert not any(fresh.getaddressinfo(addr)["ismine"] for addr, _, _ in deposits)
        assert_equal(fresh.setpqhdseed(recovery)["rescan_completed"], True)
        assert_equal(fresh.getbalance(), 36)
        for wallet in (restored, fresh):
            assert_equal({(c["address"], c["txid"], c["amount"]) for c in wallet.listunspent()},
                         set(deposits))
            assert_equal(wallet.getaddressinfo(wallet.getnewaddress())["pq_hd"]["index"], 5)
            assert_equal(wallet.getaddressinfo(wallet.getrawchangeaddress())["pq_hd"]["index"], 4)
        for wallet, group in ((restored, deposits[:4]), (fresh, deposits[4:])):
            coins = wallet.listunspent(1, 9999999, [address for address, _, _ in group])
            assert_equal(len(coins), 4)
            raw = wallet.createrawtransaction([{"txid": c["txid"], "vout": c["vout"]} for c in coins],
                                              {destination: sum(c["amount"] for c in coins) - 2})
            signed = wallet.signrawtransactionwithwallet(raw)
            assert_equal(signed["complete"], True)
            spend = wallet.sendrawtransaction(signed["hex"])
            sync_mempools(self.nodes)
            funder.generatetoaddress(1, mining)
            self.sync_all()
            assert wallet.gettransaction(spend)["confirmations"] > 0


if __name__ == "__main__":
    ImportMnemonicTest().main()
