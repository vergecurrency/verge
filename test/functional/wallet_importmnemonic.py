#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.

"""Recover vergexvr legacy/PQ keys from a phrase without replacing a Core wallet."""

from decimal import Decimal
import json
from pathlib import Path

from test_framework.test_framework import VergeTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error, connect_nodes_bi, sync_mempools


# PUBLIC test phrase and addresses independently derived by vergexvr, empty passphrase.
MNEMONIC = "abandon " * 17 + "agent"
LEGACY = "n1eTTxZtaFT6dTo3rMT2b5yHtPCraewKQR"
PQ = "vergeqxreg1crrdf9rw5gcg0q3qd75tg34va5lxmjjzn7mfqup5w3h79a2u86as80j7g4"
LEGACY_CHANGE = "mvymiiqfRyJnPPA7wmGGunDaZEJP6Wphs5"
PQ_CHANGE = "vergeqxreg1hx8zquvr8xlypqhazx94q3zh2v3e5l0p7apnq92rs32kpx66ue2sjtu7kj"


class ImportMnemonicTest(VergeTestFramework):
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


if __name__ == "__main__":
    ImportMnemonicTest().main()
