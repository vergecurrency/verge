#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.

"""Test a public-only PQ address pool and a single disclosed key on stock regtest."""

from hashlib import pbkdf2_hmac
from hmac import digest
import json
from pathlib import Path
from secrets import token_bytes
from struct import pack
from tempfile import TemporaryDirectory

from regtest_pq_stealth import (
    ACTIVATION, MLDSA44_ALGORITHM, activate_pos, der, native_destination, openssl,
    run_regtest, sign_native, stake, sync, wait_until,
)

POOL_SIZE = 2
# Account 0, receiving branch 0, on the Verge regtest network.
HD_PREFIX = b"Verge/PQWallet/Account/v1" + pack(">I", 3)


def receiving_seeds(root, genesis_hash, count):
    """Implement the receiving branch of Verge's existing verge-pq-hd-v1 profile."""
    master = digest(b"Verge/PQWallet/Recovery/v1", root, "sha512")
    account_info = HD_PREFIX + bytes.fromhex(genesis_hash) + pack(">I", 0)
    account = digest(master, account_info + b"\x01", "sha512")
    signing = digest(b"Verge/PQWallet/MLDSA44/v1", account, "sha512")
    for index in range(count):
        yield digest(signing, b"key" + pack(">II", 0, index) + b"\x01", "sha512")[:32]


def key_from_seed(executable, seed):
    assert len(seed) == 32
    private = der(0x30, b"\x02\x01\x00" + MLDSA44_ALGORITHM + der(4, der(0x80, seed)))
    with TemporaryDirectory(prefix="pq-pool-key-") as temporary:
        folder = Path(temporary)
        (folder / "key.der").write_bytes(private)
        public_der = openssl(executable, folder, "pkey", "-inform", "DER", "-in", "key.der",
                             "-pubout", "-outform", "DER")
    public = public_der[-1312:]
    assert public_der == der(0x30, MLDSA44_ALGORITHM + der(3, b"\x00" + public))
    return public, private


def validate_profile(executable, genesis_hash):
    # Public fixture from test/functional/wallet_importmnemonic.py.
    phrase = "abandon " * 17 + "agent"
    root = pbkdf2_hmac("sha512", phrase.encode("ascii"), b"mnemonic", 2048)
    public, _ = key_from_seed(executable, next(receiving_seeds(root, genesis_hash, 1)))
    assert native_destination(public)[0] == "vergeqxreg1crrdf9rw5gcg0q3qd75tg34va5lxmjjzn7mfqup5w3h79a2u86as80j7g4"


def pool_addresses(executable, backup_file, genesis_hash):
    return [native_destination(key_from_seed(executable, seed)[0])[0]
            for seed in receiving_seeds(backup_file.read_bytes(), genesis_hash, POOL_SIZE)]


def scan_payments(node, addresses, start_height):
    scripts = {}
    for address in addresses:
        decoded = node.validateaddress(address)
        assert decoded["isvalid"], decoded
        scripts[decoded["scriptPubKey"]] = address
    payments = {}
    for height in range(start_height, node.getblockcount() + 1):
        block = node.getblock(node.getblockhash(height), 2)
        for tx in block["tx"]:
            for output in tx["vout"]:
                script = output["scriptPubKey"]["hex"]
                if script in scripts:
                    payments[tx["txid"], output["n"]] = (scripts[script], bytes.fromhex(script), output["value"])
    return payments


def exercise(executable, folder, producer, observer):
    genesis_hash = observer.getblockhash(0)
    validate_profile(executable, genesis_hash)
    print("Pool derivation matches the Verge PQ wallet recovery fixture", flush=True)

    backup_file = folder / "pool-root.backup"
    # Random disposable input to the same derivation that follows BIP39.
    backup_file.write_bytes(token_bytes(64))
    issuer_file = folder / "public-addresses.json"
    issuer_file.write_text(json.dumps(pool_addresses(executable, backup_file, genesis_hash)), encoding="ascii")
    timestamp, destination = activate_pos(folder, producer, observer)

    # The issuer and payer use public addresses. No payment notice is produced.
    inventory = json.loads(issuer_file.read_text(encoding="ascii"))
    assert len(set(inventory)) == POOL_SIZE
    for address, amount in zip(inventory, (100, 200), strict=True):
        producer.sendtoaddress(address, amount)
    timestamp = stake(producer, observer, timestamp)
    sync(producer, observer)

    watch_payments = scan_payments(observer, inventory, ACTIVATION + 1)
    restored = pool_addresses(executable, backup_file, genesis_hash)
    assert restored == inventory
    payments = scan_payments(observer, restored, ACTIVATION + 1)
    assert payments == watch_payments
    assert sorted(output[2] for output in payments.values()) == [100, 200]
    print(f"Public-only discovery and root backup restore recovered both payments at height {observer.getblockcount()}",
          flush=True)

    first_ref, first = next((ref, out) for ref, out in payments.items() if out[0] == restored[0])
    second_ref, second = next((ref, out) for ref, out in payments.items() if out[0] == restored[1])
    assert observer.gettxout(*first_ref)["value"] == 100
    assert observer.gettxout(*second_ref)["value"] == 200

    first_seed, second_seed = receiving_seeds(backup_file.read_bytes(), genesis_hash, POOL_SIZE)
    assert first_seed != second_seed
    disclosed = folder / "disclosed-first-key.seed"
    disclosed.write_bytes(first_seed)
    # The disclosed-key signer receives one child seed and public transaction data.
    disclosed_key = key_from_seed(executable, disclosed.read_bytes())
    wrong = sign_native(executable, observer, second_ref, second, destination, disclosed_key)
    rejected = observer.testmempoolaccept([wrong])[0]
    assert not rejected["allowed"] and "script" in rejected["reject-reason"], rejected
    print(f"Walletless observer rejected the disclosed key on the second payment: {rejected['reject-reason']}",
          flush=True)

    signed_first = sign_native(executable, observer, first_ref, first, destination, disclosed_key)
    accepted = observer.testmempoolaccept([signed_first])[0]
    assert accepted["allowed"], accepted
    first_spend = observer.sendrawtransaction(signed_first)
    wait_until(lambda: first_spend in producer.getrawmempool(), "producer to receive the first spend")
    timestamp = stake(producer, observer, timestamp)
    sync(producer, observer)
    assert observer.getrawtransaction(first_spend, True)["confirmations"] == 1
    assert observer.gettxout(*first_ref) is None
    assert observer.gettxout(*second_ref)["value"] == 200
    print(f"Disclosed key spent only its own output at height {observer.getblockcount()}", flush=True)

    restored_key = key_from_seed(executable, second_seed)
    assert native_destination(disclosed_key[0])[1] == first[1]
    assert native_destination(restored_key[0])[1] == second[1]
    assert disclosed_key[0][:32] != restored_key[0][:32]
    signed_second = sign_native(executable, observer, second_ref, second, destination, restored_key)
    accepted = observer.testmempoolaccept([signed_second])[0]
    assert accepted["allowed"], accepted
    second_spend = producer.sendrawtransaction(signed_second)
    stake(producer, observer, timestamp)
    sync(producer, observer)
    assert observer.getrawtransaction(second_spend, True)["confirmations"] == 1
    assert observer.gettxout(*second_ref) is None
    print(f"Restored second key spent its payment at height {observer.getblockcount()}", flush=True)


if __name__ == "__main__":
    run_regtest(__doc__, "verge-pq-address-pool-", exercise)
