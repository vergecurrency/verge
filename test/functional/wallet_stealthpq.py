#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.

"""Exercise native StealthPQ payments, independent PQ address issuance and child-key isolation."""

from base64 import urlsafe_b64decode, urlsafe_b64encode
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import json
import os
from pathlib import Path
from shutil import which
import subprocess
import sys

from test_framework.test_framework import SkipTest, VergeTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error, connect_nodes_bi, rpc_port

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "contrib" / "devtools"))
from regtest_pq_stealth import activate_pos, stake, sync, wait_until
from regtest_pq_address_pool import exercise as exercise_child_key

TOOL = ROOT / "contrib" / "pq-address-pool" / "pq_address_pool.py"
WALLET_PASSWORD = "disposable-regtest-password"


def pool(*args, phrase=None, error=None):
    result = subprocess.run([sys.executable, "-B", str(TOOL), *map(str, args)],
                            input=phrase or "", text=True, capture_output=True, check=False, timeout=300)
    if error is not None:
        assert result.returncode == 1 and error in result.stderr, result
        return
    assert result.returncode == 0, result
    return json.loads(result.stdout)


def exercise_pool(test, folder, producer, funder, observer):
    signer = producer.get_wallet_rpc("pool-signer")
    signer.walletpassphrase(WALLET_PASSWORD, 600)
    phrase = producer.createmnemonic()["mnemonic"] + "\n"
    wallet_options = ("--cli", test.options.vergecli, "--datadir", producer.datadir, "--rpcport", rpc_port(0),
                      "--network", "regtest", "--phrase-stdin")
    first, second = folder / "first.json", folder / "second.json"
    db = folder / "issuer.sqlite"
    issuer_id = pool("init", "--db", db, "--network", "regtest")["issuer_id"]
    for index, count, manifest in ((0, 2, first), (2, 1000, second)):
        pool("provision", *wallet_options, "--wallet", "pool-signer", "--issuer-id", issuer_id,
             "--first-index", index, "--count", count, "--output", manifest, phrase=phrase)
    assert phrase.strip() not in first.read_text(encoding="ascii") + second.read_text(encoding="ascii")
    signer.walletlock()
    pool("provision", *wallet_options, "--wallet", "pool-signer", "--issuer-id", issuer_id,
         "--first-index", 4, "--count", 2, "--output", folder / "locked.json", phrase=phrase, error="unlock")

    issuer = ("--db", db)
    fresh_db = folder / "fresh.sqlite"
    pool("init", "--db", fresh_db, "--network", "regtest")
    pool("load", "--db", fresh_db, first, error="another issuer")
    pool("load", *issuer, second, error="next unused derivation index")
    first_manifest = json.loads(first.read_text(encoding="ascii"))
    second_manifest = json.loads(second.read_text(encoding="ascii"))
    all_addresses = first_manifest["addresses"] + second_manifest["addresses"]
    assert_equal(len(set(all_addresses)), 1002)
    assert_equal(set(first_manifest), {"profile", "issuer_id", "network", "account", "anchor", "first_index", "addresses"})
    damaged = dict(first_manifest, addresses=first_manifest["addresses"].copy())
    last = damaged["addresses"][-1]
    damaged["addresses"][-1] = last[:-1] + ("q" if not last.endswith("q") else "p")
    damaged_path = folder / "damaged.json"
    damaged_path.write_text(json.dumps(damaged), encoding="ascii")
    pool("load", *issuer, damaged_path, error="Invalid address range or encoding")
    duplicate = dict(first_manifest, addresses=[first_manifest["anchor"]] * 2)
    damaged_path.write_text(json.dumps(duplicate), encoding="ascii")
    pool("load", *issuer, damaged_path, error="Duplicate addresses")
    assert_equal(pool("status", *issuer)["next_index"], 0)
    assert pool("load", *issuer, first)["added"] == 2

    with ThreadPoolExecutor(max_workers=6) as workers:
        requests = list(workers.map(lambda name: pool("issue", *issuer, name), ["invoice-a"] * 4 + ["invoice-b"] * 2))
    assert all(item == requests[0] for item in requests[:4])
    assert requests[4] == requests[5] and requests[4]["address"] != requests[0]["address"]
    assert_equal(sorted((requests[0]["index"], requests[4]["index"])), [0, 1])
    pool("issue", *issuer, "invoice-c", error="Pool exhausted")

    snapshot = folder / "snapshot.sqlite"
    assert pool("backup", *issuer, "--output", snapshot)["sealed"]
    assert pool("lookup", "--db", snapshot, "invoice-a") == requests[0]
    pool("issue", "--db", snapshot, "invoice-c", error="recovery snapshot")
    pool("load", "--db", snapshot, second, error="recovery snapshot")
    assert pool("load", *issuer, first)["added"] == 0
    assert pool("load", *issuer, second)["added"] == 1000
    # Abruptly terminate after an update and before commit. The allocator must
    # recover the unissued slot and keep the previously committed assignments.
    subprocess.run([sys.executable, "-B", "-c",
                    "import os, sqlite3, sys\n"
                    "db = sqlite3.connect(sys.argv[1])\n"
                    "db.execute(\"UPDATE addresses SET request_id = 'interrupted' WHERE child_index = 2\")\n"
                    "os._exit(0)", str(db)], check=True, timeout=10)
    next_payment = pool("issue", *issuer, "invoice-c")
    assert next_payment["index"] == 2 and pool("issue", *issuer, "invoice-a") == requests[0]
    assert pool("status", *issuer)["available"] == 999
    pool("lookup", "--db", snapshot, "invoice-c", error="No assignment")
    test.log.info("Verified concurrent allocation, idempotent retries, sealed snapshots and rollback")

    timestamp = producer.getblockheader(producer.getbestblockhash())["time"] // 30 * 30
    # Exercise recovery across a large gap with no payments to the intervening addresses.
    paid_addresses = [requests[0]["address"], all_addresses[-1]]
    decoy = funder.getnewpqaddress("unrelated payment")
    funding = [funder.sendtoaddress(address, amount) for address, amount in
               ((paid_addresses[0], 100), (paid_addresses[1], 200), (decoy, 50))]
    wait_until(lambda: set(funding).issubset(observer.getrawmempool()), "observer to receive the payments")
    for txid in funding:
        assert_equal(observer.getrawtransaction(txid, True).get("confirmations", 0), 0)
    timestamp = stake(funder, observer, timestamp)
    funding_block = sync(producer, observer)
    scripts = {observer.validateaddress(address)["scriptPubKey"] for address in paid_addresses}
    assert_equal(len(scripts), 2)
    outputs = [output for txid in funding for output in observer.getrawtransaction(txid, True)["vout"]]
    assert_equal(sorted(output["value"] for output in outputs if output["scriptPubKey"]["hex"] in scripts), [100, 200])
    recovered = producer.get_wallet_rpc("pool-recovered")
    assert recovered.getbalance() == 0
    recovered.walletpassphrase(WALLET_PASSWORD, 600)
    pool("recover", *wallet_options, "--wallet", "pool-recovered", second, phrase=phrase, error="starting at index 0")
    wrong_phrase = producer.createmnemonic()["mnemonic"] + "\n"
    pool("recover", *wallet_options, "--wallet", "pool-recovered", first, second, phrase=wrong_phrase,
         error="does not match")
    assert_equal(recovered.listunspent(1, 9999999), [])
    result = pool("recover", *wallet_options, "--wallet", "pool-recovered", second, first, phrase=phrase)
    assert result["restored_addresses"] == 1002 and result["rescan"]["stop_height"] == observer.getblockcount()
    payments = recovered.listunspent(1, 9999999)
    assert sorted(payment["amount"] for payment in payments) == [100, 200]
    assert_equal({payment["address"] for payment in payments}, set(paid_addresses))
    inputs = [{"txid": payment["txid"], "vout": payment["vout"]} for payment in payments]
    destination = funder.getnewpqaddress("pool recovery spend")
    raw = recovered.createrawtransaction(inputs, {destination: 299})
    assert_equal(funder.signrawtransactionwithwallet(raw)["complete"], False)
    signed = recovered.signrawtransactionwithwallet(raw)
    assert signed["complete"]
    txid = observer.sendrawtransaction(signed["hex"])
    wait_until(lambda: txid in producer.getrawmempool(), "producer to receive the recovery spend")
    stake(funder, observer, timestamp)
    spend_block = sync(producer, observer)
    assert observer.getrawtransaction(txid, True)["confirmations"] == 1
    test.log.info("Restored both payments across 1,002 addresses and confirmed the stock-wallet spend")

    observer.invalidateblock(spend_block)
    assert_equal(sorted(observer.gettxout(payment["txid"], payment["vout"], False)["value"]
                        for payment in payments), [100, 200])
    observer.invalidateblock(funding_block)
    for payment in payments:
        assert_equal(observer.gettxout(payment["txid"], payment["vout"], False), None)
    observer.reconsiderblock(funding_block)
    sync(producer, observer)
    # Reconsidering the funding block also clears invalidity from its descendants.
    assert_equal(observer.getrawtransaction(txid, True)["confirmations"], 1)
    for payment in payments:
        assert_equal(observer.gettxout(payment["txid"], payment["vout"], False), None)
    test.log.info("Verified deposit and spend state on a walletless peer after block disconnection and revalidation")


class StealthPQTest(VergeTestFramework):
    def add_options(self, parser):
        parser.add_argument("--mode", choices=("pool", "native", "child-key"), default="pool")
        parser.add_argument("--openssl", default=os.environ.get("STEALTHPQ_OPENSSL"),
                            help="Path to a PQ-enabled OpenSSL executable for the child-key test")

    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.rpc_timewait = 300
        args = ["-posactivationheight=1500", "-without-tor", "-dnsseed=0", "-txindex=1"]
        self.extra_args = [args, args.copy()]

    def setup_nodes(self):
        if self.options.mode != "native":
            self.extra_args[1].append("-disablewallet=1")
        else:
            # Both the producer and wallet must relay with mainnet standardness.
            self.extra_args[0].append("-acceptnonstdtxn=0")
        super().setup_nodes()

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()
        if self.options.mode != "child-key":
            self.skip_if_no_cli()
            return
        executable = which(self.options.openssl or "openssl")
        required = [("-signature-algorithms", "ML-DSA-44")]
        if executable:
            for flag, algorithm in required:
                result = subprocess.run([executable, "list", flag], capture_output=True, text=True, timeout=20)
                if result.returncode or algorithm not in result.stdout:
                    break
            else:
                self.openssl = str(Path(executable).resolve())
                return
        if self.options.openssl:
            raise AssertionError("The configured OpenSSL executable lacks the required PQ algorithms")
        raise SkipTest("Use --openssl or STEALTHPQ_OPENSSL to supply an executable with the required PQ algorithms")

    def exercise_rpc(self, producer, observer, default_wallet):
        wallet_name = "pool-signer"
        wallet = producer.get_wallet_rpc(wallet_name)
        assert_raises_rpc_error(-13, "Unlock the wallet", wallet.getnewpqrequestaddress, "", "invoice-a")
        assert_raises_rpc_error(-8, "opaque request ID", wallet.getpqrequestaddress, "bad id")
        assert_raises_rpc_error(-8, "No PQ address", wallet.getpqrequestaddress, "invoice-a")
        wallet.walletpassphrase(WALLET_PASSWORD, 600)

        # Each CLI invocation opens its own connection to the same wallet.
        def issue():
            return producer.cli("-rpcwallet=" + wallet_name).getnewpqrequestaddress(
                label="Invoice A", request_id="invoice-a")

        with ThreadPoolExecutor(max_workers=4) as workers:
            assigned = list(workers.map(lambda _: issue(), range(4)))
        address = assigned[0]
        assert_equal(assigned, [address] * len(assigned))
        other_addresses = {
            wallet.getnewpqrequestaddress("Invoice B", "invoice-b"),
            wallet.getnewpqrequestaddress(),
            wallet.getnewpqrequestaddress(),
            wallet.getnewpqaddress(),
        }
        assert_equal(len(other_addresses | {address}), 5)

        wallet.walletlock()
        assert_equal(wallet.getpqrequestaddress("invoice-a"), address)
        assert_equal(wallet.getnewpqrequestaddress("", "invoice-a"), address)
        timestamp = producer.getblockheader(producer.getbestblockhash())["time"] // 30 * 30
        self.restart_node(0)
        producer.setmocktime(timestamp)
        if wallet_name not in producer.listwallets():
            producer.loadwallet(wallet_name)
        connect_nodes_bi(self.nodes, 0, 1)
        sync(producer, observer)
        wallet = producer.get_wallet_rpc(wallet_name)
        assert_equal(wallet.getpqrequestaddress("invoice-a"), address)
        assert_equal(wallet.getnewpqrequestaddress("", "invoice-a"), address)
        assert_equal(wallet.getaddressinfo(address)["label"], "Invoice A")

        funder = producer.get_wallet_rpc(default_wallet)
        legacy_address = funder.getnewaddress("", "legacy")
        assert_equal(funder.getaddressinfo(address)["ismine"], False)
        txid = producer.cli("-rpcwallet=" + default_wallet).sendtoaddress(
            address=address, amount=100, subtractfeefromamount="false")
        assert txid in producer.getrawmempool()
        wait_until(lambda: txid in observer.getrawmempool(), "observer to receive the PQ request payment")
        timestamp = stake(funder, observer, timestamp)
        sync(producer, observer)
        paid, = wallet.listunspent(1, 9999999, [address])
        assert_equal(paid["txid"], txid)
        assert_equal(paid["amount"], 100)
        tx = observer.getrawtransaction(txid, True)
        assert_equal(tx["confirmations"], 1)
        assert_equal(tx["vout"][paid["vout"]]["scriptPubKey"]["hex"], observer.validateaddress(address)["scriptPubKey"])
        wallet.walletpassphrase(WALLET_PASSWORD, 60)
        raw = wallet.createrawtransaction([{"txid": txid, "vout": paid["vout"]}], {legacy_address: 99})
        assert_equal(funder.signrawtransactionwithwallet(raw)["complete"], False)
        signed = wallet.signrawtransactionwithwallet(raw)
        assert_equal(signed["complete"], True)
        spend = observer.sendrawtransaction(signed["hex"])
        wait_until(lambda: spend in producer.getrawmempool(), "producer to receive the PQ request spend")
        stake(funder, observer, timestamp)
        sync(producer, observer)
        assert_equal(observer.getrawtransaction(spend, True)["confirmations"], 1)

    def exercise_native(self, producer, receiver, folder):
        receiver.encryptwallet(WALLET_PASSWORD)
        receiver.wait_until_stopped()
        receiver.stdout.close()
        receiver.stderr.close()
        strict = self.extra_args[1] + ["-acceptnonstdtxn=0"]
        self.start_node(1, strict + ["-datacarriersize=83"])
        connect_nodes_bi(self.nodes, 0, 1)
        timestamp, destination = activate_pos(folder, producer, receiver)
        assert_equal(receiver.getwalletinfo()["stealthpq_scan_status"], "no_profiles")
        assert_raises_rpc_error(-13, "walletpassphrase", receiver.getnewstealthpqcode)
        receiver.walletpassphrase(WALLET_PASSWORD, 600)

        def confirm(txids, peer):
            nonlocal timestamp
            wait_until(lambda: set(txids).issubset(peer.getrawmempool()), "payment relay")
            timestamp = stake(producer, receiver, timestamp)
            sync(producer, receiver)

        self.log.info("Register a profile and wait for its block before sharing the code")
        funding = producer.sendtoaddress(receiver.getnewpqaddress(), 1000)
        confirm([funding], receiver)
        receiver.backupwallet(str(folder / "initial.dat"))
        # A policy rejection must not leave a pending registration or consume the funding.
        assert_raises_rpc_error(-4, "Local node rejected", receiver.getnewstealthpqcode)
        assert_equal(receiver.liststealthpqcodes(), [])
        assert_equal(receiver.getrawmempool(), [])
        self.restart_node(1, strict)
        receiver.setmocktime(timestamp)
        connect_nodes_bi(self.nodes, 0, 1)
        receiver.walletpassphrase(WALLET_PASSWORD, 600)
        result = receiver.cli.getnewstealthpqcode()
        assert result["fee"] > 0
        assert_equal(result["status"], "pending")
        txid = result["txid"]
        pending = receiver.getstealthpqcode(txid)
        assert_equal(pending["status"], "pending")
        assert_equal(pending["backup_required"], True)
        assert "code" not in pending
        confirm([txid], producer)
        # The earlier backup does not include this registration. A failed backup does not count either.
        assert_raises_rpc_error(-4, "backup failed", receiver.backupwallet, str(folder / "missing" / "wallet.dat"))
        unsaved = receiver.cli.getstealthpqcode(txid)
        assert_equal(unsaved["status"], "ready")
        assert_equal(unsaved["backup_required"], True)
        receiver.backupwallet(str(folder / "registered.dat"))
        ready = receiver.cli.getstealthpqcode(txid)
        assert_equal(ready, dict(unsaved, backup_required=False))
        assert_equal(receiver.liststealthpqcodes(), [ready])
        assert_raises_rpc_error(-8, "Unknown StealthPQ registration", receiver.getstealthpqcode, funding)
        self.log.info("Withdraw a disconnected registration code until its block is active again")
        registration_block = receiver.getbestblockhash()
        receiver.invalidateblock(registration_block)
        disconnected = receiver.getstealthpqcode(txid)
        assert disconnected["status"] in ("pending", "unbroadcast")
        assert "code" not in disconnected
        assert_equal(receiver.liststealthpqcodes(), [disconnected])
        receiver.reconsiderblock(registration_block)
        sync(producer, receiver)
        assert_equal(receiver.getstealthpqcode(txid), ready)
        registration = receiver.getrawtransaction(txid, True)
        record, = [out for out in registration["vout"] if out["scriptPubKey"]["hex"].startswith("6a0453505201")]
        assert_equal(record["value"], 0)
        assert_equal(len(bytes.fromhex(record["scriptPubKey"]["hex"])), 4186)
        code = ready["code"]
        prefix = "vergespqreg3"
        assert code.startswith(prefix)
        assert_equal(len(code), 108)
        assert_equal(producer.validateaddress(code)["isvalid"], False)
        assert_raises_rpc_error(-5, "Expected a StealthPQ", producer.sendtostealthpqaddress, destination, 1)
        payload = urlsafe_b64decode(code[len(prefix):])[:-4]

        def encode(data, network=prefix):
            checksum = sha256(network.encode() + data).digest()[:4]
            return network + urlsafe_b64encode(data + checksum).decode()

        for invalid in (code[:-1], code + "A", encode(payload, "vergetestspq"), encode(payload, "vergespqmain"),
                        encode(bytes(4) + payload[4:]), encode(b"\xff" * 4 + payload[4:]),
                        encode(payload[:4] + bytes(32) + payload[36:]), encode(payload[:36] + bytes(32)),
                        code[:-1] + ("A" if code[-1] != "A" else "B")):
            assert_raises_rpc_error(-5, "Invalid StealthPQ", producer.sendtostealthpqaddress, invalid, 1)
        assert_raises_rpc_error(-5, "block unavailable", producer.sendtostealthpqaddress,
                                encode((producer.getblockcount() + 1).to_bytes(4, "little") + payload[4:]), 1)
        for index in (4, 36):
            modified = bytearray(payload)
            modified[index] ^= 1
            assert_raises_rpc_error(-5, "profile missing or invalid", producer.sendtostealthpqaddress,
                                    encode(modified), 1)
        assert_equal(producer.getrawmempool(), [])
        restored_dir = Path(receiver.datadir) / "regtest" / "wallets" / "restored"
        restored_dir.mkdir()
        receiver.backupwallet(str(restored_dir / "wallet.dat"))
        backup = (restored_dir / "wallet.dat").read_bytes()
        assert b"\x0bcspqprofile" in backup
        assert b"\x0aspqprofile" not in backup
        assert payload[4:36] not in backup
        receiver.walletlock()
        assert_equal(receiver.getwalletinfo()["stealthpq_scan_status"], "current")

        self.log.info("Pay the same code twice through verge-cli and check automatic discovery")
        payments = [producer.cli.sendtostealthpqaddress(address=code, amount=amount) for amount in (100, 200)]
        confirm(payments, receiver)

        def received(wallet):
            return sorted((coin["txid"], coin["vout"], coin["address"], coin["amount"])
                          for coin in wallet.listunspent() if coin["txid"] in payments and coin["spendable"])

        coins = received(receiver)
        assert_equal(sorted(c[3] for c in coins), [100, 200])
        assert_equal(len({c[2] for c in coins}), 2)
        for payment, index, address, _ in coins:
            tx = receiver.getrawtransaction(payment, True)
            assert_equal(tx["vout"][index]["scriptPubKey"]["addresses"], [address])
            notices = [out for out in tx["vout"] if out["scriptPubKey"]["hex"].startswith("6a0453505101")]
            assert_equal(len(notices), 1)
            assert_equal(notices[0]["value"], 0)
            assert_equal(len(bytes.fromhex(notices[0]["scriptPubKey"]["hex"])), 1101)
            assert_equal(producer.getaddressinfo(address)["ismine"], False)

        self.log.info("Restore a pre-payment backup, unlock to catch up, and spend both children")
        # Berkeley DB cannot open two copies of the same database concurrently.
        restored_args = strict + ["-datacarrier=0", "-wallet=" + restored_dir.name]
        self.restart_node(1, restored_args)
        receiver.setmocktime(timestamp)
        connect_nodes_bi(self.nodes, 0, 1)
        restored = receiver.get_wallet_rpc(restored_dir.name)
        assert_equal(received(restored), [])
        assert_equal(restored.getwalletinfo()["stealthpq_scan_status"], "unlock_required")
        locked = restored.getstealthpqcode(txid)
        assert_equal(locked["status"], "locked")
        assert "code" not in locked
        assert_raises_rpc_error(-13, "Unlock the wallet once after startup", restored.rescanblockchain, 1500)
        assert_raises_rpc_error(-14, "passphrase entered was incorrect", restored.walletpassphrase, "wrong", 600)
        assert_equal(received(restored), [])
        assert_equal(restored.getwalletinfo()["stealthpq_scan_status"], "unlock_required")
        assert_equal(restored.walletpassphrase(WALLET_PASSWORD, 600), None)
        assert_equal(restored.getwalletinfo()["stealthpq_scan_status"], "current")
        assert_equal(restored.getstealthpqcode(txid), dict(ready, confirmations=2))
        assert_equal(received(restored), coins)
        restored.backupwallet(str(folder / "received.dat"))
        backup = (folder / "received.dat").read_bytes()
        assert b"\x09cspqchild" in backup
        assert b"\x08spqchild" not in backup
        assert payload[4:36] not in backup
        raw = producer.createrawtransaction([{"txid": c[0], "vout": c[1]} for c in coins], {destination: 299})
        assert_equal(producer.signrawtransactionwithwallet(raw)["complete"], False)
        # Restart again to exercise the persisted child records without a rescan.
        self.restart_node(1, restored_args)
        receiver.setmocktime(timestamp)
        connect_nodes_bi(self.nodes, 0, 1)
        restored = receiver.get_wallet_rpc(restored_dir.name)
        assert_equal(received(restored), coins)
        assert_equal(restored.getstealthpqcode(txid)["status"], "locked")
        restored.walletpassphrase(WALLET_PASSWORD, 600)
        assert_equal(restored.getstealthpqcode(txid), dict(ready, confirmations=2))
        assert_raises_rpc_error(-4, "Local node rejected", restored.sendtostealthpqaddress, code, 1)
        assert_equal(receiver.getrawmempool(), [])
        assert_equal(received(restored), coins)
        signed = restored.signrawtransactionwithwallet(raw)
        assert_equal(signed["complete"], True)
        spend = receiver.sendrawtransaction(signed["hex"])
        confirm([spend], producer)
        assert_equal(producer.getrawtransaction(spend, True)["confirmations"], 1)
        assert_equal(received(restored), [])

    def run_test(self):
        producer, observer = self.nodes
        folder = Path(self.options.tmpdir)
        if self.options.mode == "native":
            self.exercise_native(producer, observer, folder)
            return
        if self.options.mode == "child-key":
            exercise_child_key(self.openssl, folder, producer, observer)
            return

        default_wallet, = producer.listwallets()
        for name in ("pool-signer", "pool-recovered"):
            producer.createwallet(name)
            producer.get_wallet_rpc(name).encryptwallet(WALLET_PASSWORD)
            producer.wait_until_stopped()
            producer.stdout.close()
            producer.stderr.close()
            self.start_node(0)
        for name in ("pool-signer", "pool-recovered"):
            if name not in producer.listwallets():
                producer.loadwallet(name)
        connect_nodes_bi(self.nodes, 0, 1)
        funder = producer.get_wallet_rpc(default_wallet)
        activate_pos(folder, funder, observer)
        exercise_pool(self, folder, producer, funder, observer)
        self.log.info("Issuing, paying and spending a PQ request through wallet RPCs")
        self.exercise_rpc(producer, observer, default_wallet)


if __name__ == "__main__":
    StealthPQTest().main()
