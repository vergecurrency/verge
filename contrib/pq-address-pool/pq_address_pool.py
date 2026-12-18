#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.

"""Provision and issue one-time Verge PQ addresses."""

import argparse
from contextlib import closing, contextmanager
import getpass
import json
import os
from pathlib import Path
import re
import sqlite3
import subprocess
import sys
from tempfile import TemporaryDirectory
from uuid import uuid4
import warnings


PROFILE = "verge-pq-hd-v1"
MAX_INDEX = 2**31 - 1
BATCH_SIZE = 1000  # The importmnemonic RPC limit.
NETWORK_HRP = {"main": "vergeqx", "test": "vergeqxtest", "regtest": "vergeqxreg"}
BECH32_ALPHABET = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"
BECH32_GENERATORS = (0x3B6A57B2, 0x26508E6D, 0x1EA119FA, 0x3D4233DD, 0x2A1462B3)
MANIFEST_FIELDS = {"profile", "issuer_id", "network", "account", "anchor", "first_index", "addresses"}


class PoolError(Exception):
    pass


def valid_address(address, network):
    """Check the canonical single-key PQ encoding from src/key_io.cpp."""
    if not isinstance(address, str):
        return False
    hrp, _, encoded = address.rpartition("1")
    if hrp != NETWORK_HRP[network] or len(encoded) != 58:
        return False
    values = [BECH32_ALPHABET.find(char) for char in encoded]
    # A 32-byte payload uses 52 symbols, including four zero padding bits.
    if -1 in values or values[51] & 15 or not any(values[:52]):
        return False
    prefix = [ord(char) >> 5 for char in hrp] + [0] + [ord(char) & 31 for char in hrp]
    checksum = 1
    for value in prefix + values:
        top = checksum >> 25
        checksum = ((checksum & 0x1FFFFFF) << 5) ^ value
        for bit, generator in enumerate(BECH32_GENERATORS):
            if top & (1 << bit):
                checksum ^= generator
    return checksum == 0x2BC830A3


def is_index(value):
    return type(value) is int and 0 <= value <= MAX_INDEX


def read_manifest(path):
    with path.open(encoding="utf-8") as stream:
        manifest = json.load(stream)
    if not isinstance(manifest, dict) or manifest.keys() != MANIFEST_FIELDS:
        raise PoolError(f"Invalid address manifest: {path}")
    network, issuer_id = manifest["network"], manifest["issuer_id"]
    if (manifest["profile"] != PROFILE or not isinstance(network, str) or network not in NETWORK_HRP or
            not isinstance(issuer_id, str) or not re.fullmatch("[0-9a-f]{32}", issuer_id)):
        raise PoolError(f"Unsupported pool profile or network: {path}")
    first, addresses = manifest["first_index"], manifest["addresses"]
    if (not is_index(manifest["account"]) or not is_index(first) or
            not isinstance(addresses, list) or not 1 <= len(addresses) <= BATCH_SIZE or
            first + len(addresses) - 1 > MAX_INDEX or not valid_address(manifest["anchor"], manifest["network"]) or
            any(not valid_address(address, manifest["network"]) for address in addresses)):
        raise PoolError(f"Invalid address range or encoding in {path}")
    if (len(addresses) != len(set(addresses)) or
            (first == 0 and addresses[0] != manifest["anchor"]) or
            manifest["anchor"] in addresses[(1 if first == 0 else 0):]):
        raise PoolError(f"Duplicate addresses or inconsistent first address in {path}")
    return manifest


@contextmanager
def publish_file(destination):
    """Publish a completed file atomically and refuse to overwrite another file."""
    if destination.exists():
        raise PoolError(f"Destination already exists: {destination}")
    with TemporaryDirectory(prefix=".pq-pool-", dir=destination.parent) as temporary:
        staging = Path(temporary) / "output"
        yield staging
        with staging.open("r+b") as stream:
            os.fsync(stream.fileno())
        os.link(staging, destination)
        if os.name == "posix":
            directory = os.open(destination.parent, os.O_RDONLY)
            try:
                os.fsync(directory)
            finally:
                os.close(directory)


class SigningWallet:
    def __init__(self, options):
        self.network = options.network
        self.command = [
            options.cli, f"-datadir={options.datadir.resolve()}",
            f"-rpcwallet={options.wallet}", "-rpcconnect=127.0.0.1",
            f"-testnet={int(self.network == 'test')}", f"-regtest={int(self.network == 'regtest')}",
        ]
        if options.rpcport:
            self.command.append(f"-rpcport={options.rpcport}")
        self.chain = self.rpc("getblockchaininfo")
        if self.chain["chain"] != self.network or self.chain["initialblockdownload"]:
            raise PoolError("The local node must be synced on the selected network.")
        wallet = self.rpc("getwalletinfo")
        if not wallet.get("unlocked_until"):
            raise PoolError("Use an encrypted signing wallet and unlock it locally before importing keys.")

    def rpc(self, method, *arguments, secret_input=None):
        command = self.command + ["-rpcclienttimeout=0"]
        if secret_input is not None:
            command.append("-stdin")
        result = subprocess.run(command + [method, *arguments], input=secret_input or "",
                                text=True, capture_output=True, check=False)
        if result.returncode:
            if secret_input is not None:
                code = re.search(r"(?m)^error code: (-?[0-9]+)$", result.stderr)
                detail = f" (RPC error {code[1]})" if code else ""
                raise PoolError(f"{method} failed{detail}. Check the phrase, wallet unlock and PQ activation.")
            raise PoolError(f"{method} failed: {result.stderr.strip()}")
        return json.loads(result.stdout)

    def receiving_addresses(self, phrase, account, first, count):
        options = {"account": account, "range": [first, first + count - 1],
                   "branch": "receive", "type": "pq", "rescan": False}
        result = self.rpc("importmnemonic", secret_input=f"{phrase}\n{json.dumps(options)}\n")
        expected = list(range(first, first + count))
        entries = result["addresses"]
        if (result["pq_profile"] != PROFILE or result["network"] != self.network or
                result["account"] != account or [entry["index"] for entry in entries] != expected or
                any(entry["type"] != "pq" or entry["branch"] != 0 or
                    not valid_address(entry["address"], self.network) for entry in entries)):
            raise PoolError("Wallet returned an unexpected PQ derivation range.")
        return [entry["address"] for entry in entries]


def read_phrase(from_stdin):
    if from_stdin:
        phrase = sys.stdin.readline()
    else:
        if not sys.stdin.isatty():
            raise PoolError("Use an interactive terminal or explicitly supply a secret pipe with --phrase-stdin.")
        with warnings.catch_warnings():
            warnings.simplefilter("error", getpass.GetPassWarning)
            try:
                phrase = getpass.getpass("Dedicated pool recovery phrase: ")
            except getpass.GetPassWarning as error:
                raise PoolError("The terminal could not disable echo for the phrase prompt.") from error
    words = phrase.split()
    if len(words) not in (18, 24) or any(not re.fullmatch("[a-z]+", word) for word in words):
        raise PoolError("Expected an 18- or 24-word English recovery phrase.")
    return " ".join(words)


def provision(args):
    if not is_index(args.account) or not is_index(args.first_index + args.count - 1):
        raise PoolError("Account or range exceeds the wallet derivation limits.")
    wallet = SigningWallet(args)
    phrase = read_phrase(args.phrase_stdin)
    addresses = wallet.receiving_addresses(phrase, args.account, args.first_index, args.count)
    anchor = addresses[0] if args.first_index == 0 else wallet.receiving_addresses(phrase, args.account, 0, 1)[0]
    manifest = {"profile": PROFILE, "issuer_id": args.issuer_id, "network": args.network, "account": args.account,
                "anchor": anchor, "first_index": args.first_index, "addresses": addresses}
    with publish_file(args.output) as staging:
        descriptor = os.open(staging, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(descriptor, "w", encoding="ascii") as stream:
            json.dump(manifest, stream, indent=2)
            stream.write("\n")
    return {"manifest": str(args.output), "first_index": args.first_index, "count": args.count}


def pool_identity(manifest):
    return manifest["issuer_id"], manifest["network"], manifest["account"], manifest["anchor"]


def recover(args):
    manifests = sorted((read_manifest(path) for path in args.manifests), key=lambda item: item["first_index"])
    identity = pool_identity(manifests[0])
    _, network, account, anchor = identity
    if network != args.network:
        raise PoolError("Recovery manifests are for another network.")
    next_index = 0
    for manifest in manifests:
        if pool_identity(manifest) != identity or manifest["first_index"] != next_index:
            raise PoolError("Recovery requires one pool and consecutive manifests starting at index 0.")
        next_index += len(manifest["addresses"])
    wallet = SigningWallet(args)
    if wallet.chain["pruned"] and args.start_height < wallet.chain["pruneheight"]:
        raise PoolError("The local node has pruned blocks needed for this rescan.")
    if args.start_height > wallet.chain["blocks"]:
        raise PoolError("The rescan start is above the current chain tip.")
    phrase = read_phrase(args.phrase_stdin)
    if wallet.receiving_addresses(phrase, account, 0, 1) != [anchor]:
        raise PoolError("The phrase does not match the archived pool.")
    for manifest in manifests:
        addresses = manifest["addresses"]
        if wallet.receiving_addresses(phrase, account, manifest["first_index"], len(addresses)) != addresses:
            raise PoolError("Derived addresses differ from the archived manifest. Recovery stopped before rescan.")
    return {"restored_addresses": next_index, "rescan": wallet.rpc("rescanblockchain", str(args.start_height))}


def create_database(args):
    issuer_id = uuid4().hex
    descriptor = os.open(args.db, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    os.close(descriptor)
    with closing(connect(args.db)) as db:
        db.executescript("""
            BEGIN IMMEDIATE;
            CREATE TABLE pool (
                id INTEGER PRIMARY KEY CHECK (id = 1),
                issuer_id TEXT NOT NULL,
                network TEXT NOT NULL,
                account INTEGER,
                anchor TEXT,
                sealed INTEGER NOT NULL DEFAULT 0 CHECK (sealed IN (0, 1))
            );
            CREATE TABLE addresses (
                child_index INTEGER PRIMARY KEY,
                address TEXT NOT NULL UNIQUE,
                request_id TEXT UNIQUE
            );
            CREATE INDEX unissued ON addresses(child_index) WHERE request_id IS NULL;
            PRAGMA user_version = 1;
        """)
        db.execute("INSERT INTO pool (id, issuer_id, network) VALUES (1, ?, ?)", (issuer_id, args.network))
        db.commit()
    return {"database": str(args.db), "network": args.network, "issuer_id": issuer_id}


def connect(path, readonly=False):
    mode = "ro" if readonly else "rw"
    db = sqlite3.connect(f"{path.resolve().as_uri()}?mode={mode}", uri=True, timeout=30)
    db.row_factory = sqlite3.Row
    if not readonly:
        db.execute("PRAGMA synchronous = EXTRA")
    return db


@contextmanager
def open_pool(path, readonly=False):
    with closing(connect(path, readonly)) as db, db:
        if db.execute("PRAGMA user_version").fetchone()[0] != 1:
            raise PoolError("Unsupported or uninitialized pool database.")
        db.execute("BEGIN" if readonly else "BEGIN IMMEDIATE")
        yield db


def pool_config(db):
    return db.execute("SELECT issuer_id, network, account, anchor, sealed FROM pool WHERE id = 1").fetchone()


def require_issuer(config):
    if config["sealed"]:
        raise PoolError("This database is a recovery snapshot. Use the live issuer or start a new pool.")


def load(args):
    manifest = read_manifest(args.manifest)
    issuer_id, network, account, anchor = pool_identity(manifest)
    first, addresses = manifest["first_index"], manifest["addresses"]
    last = first + len(addresses) - 1
    with open_pool(args.db) as db:
        config = pool_config(db)
        require_issuer(config)
        if (issuer_id != config["issuer_id"] or network != config["network"] or
                (config["anchor"] is not None and (account, anchor) != (config["account"], config["anchor"]))):
            raise PoolError("Manifest belongs to another issuer, network, account or recovery phrase.")
        next_index = db.execute("SELECT COALESCE(MAX(child_index) + 1, 0) FROM addresses").fetchone()[0]
        if first < next_index and last < next_index:
            stored = db.execute("SELECT address FROM addresses WHERE child_index BETWEEN ? AND ? ORDER BY child_index",
                                (first, last))
            if [row["address"] for row in stored] == addresses:
                return {"added": 0, "next_index": next_index}
        if first != next_index:
            raise PoolError(f"Manifest must start at the next unused derivation index ({next_index}).")
        db.executemany("INSERT INTO addresses (child_index, address) VALUES (?, ?)", enumerate(addresses, first))
        if config["anchor"] is None:
            db.execute("UPDATE pool SET account = ?, anchor = ? WHERE id = 1", (account, anchor))
    return {"added": len(addresses), "next_index": last + 1}


def assignment(db, request_id):
    return db.execute("SELECT address, child_index FROM addresses WHERE request_id = ?", (request_id,)).fetchone()


def assignment_result(network, request_id, row):
    return {"network": network, "request_id": request_id, "address": row["address"], "index": row["child_index"]}


def issue(args):
    with open_pool(args.db) as db:
        config = pool_config(db)
        require_issuer(config)
        row = assignment(db, args.request_id)
        if row is None:
            row = db.execute("SELECT address, child_index FROM addresses WHERE request_id IS NULL "
                             "ORDER BY child_index LIMIT 1").fetchone()
            if row is None:
                raise PoolError("Pool exhausted. Load the next archived manifest before accepting new invoices.")
            db.execute("UPDATE addresses SET request_id = ? WHERE child_index = ?", (args.request_id, row["child_index"]))
        result = assignment_result(config["network"], args.request_id, row)
    return result


def lookup(args):
    with open_pool(args.db, readonly=True) as db:
        row = assignment(db, args.request_id)
        if row is None:
            raise PoolError("No assignment for that request ID in this database.")
        return assignment_result(pool_config(db)["network"], args.request_id, row)


def status(args):
    with open_pool(args.db, readonly=True) as db:
        config = dict(pool_config(db))
        total, issued = db.execute("SELECT COUNT(*), COUNT(request_id) FROM addresses").fetchone()
        return {**config, "sealed": bool(config["sealed"]), "next_index": total,
                "issued": issued, "available": 0 if config["sealed"] else total - issued}


def backup(args):
    with publish_file(args.output) as staging:
        # The snapshot is sealed before publication, even while the live issuer continues serving requests.
        file = os.open(staging, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        os.close(file)
        with open_pool(args.db, readonly=True) as source, closing(connect(staging)) as target:
            source.backup(target)
            with target:
                target.execute("UPDATE pool SET sealed = 1 WHERE id = 1")
    return {"snapshot": str(args.output), "sealed": True}


def integer(low, high):
    def convert(value):
        number = int(value)
        if not low <= number <= high:
            raise argparse.ArgumentTypeError(f"expected an integer from {low} to {high}")
        return number
    return convert


def request_id(value):
    if not re.fullmatch(r"[A-Za-z0-9_.:-]{1,128}", value):
        raise argparse.ArgumentTypeError("use an opaque request ID of 1–128 ASCII letters, digits or _.:-")
    return value


def issuer_id(value):
    if not re.fullmatch("[0-9a-f]{32}", value):
        raise argparse.ArgumentTypeError("expected the issuer_id printed by init")
    return value


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for handler in (provision, recover, create_database, load, issue, lookup, status, backup):
        command = commands.add_parser("init" if handler == create_database else handler.__name__)
        command.set_defaults(handler=handler)
        if handler in (provision, recover, create_database):
            command.add_argument("--network", choices=NETWORK_HRP, required=True)
        if handler in (provision, recover):
            command.add_argument("--cli", default="verge-cli")
            command.add_argument("--datadir", type=Path, required=True)
            command.add_argument("--wallet", required=True)
            command.add_argument("--rpcport", type=integer(1, 65535))
            command.add_argument("--phrase-stdin", action="store_true", help="Read the phrase once from a secret pipe.")
        else:
            command.add_argument("--db", type=Path, required=True)
        if handler == provision:
            command.add_argument("--issuer-id", type=issuer_id, required=True)
            command.add_argument("--account", type=integer(0, MAX_INDEX), default=0)
            command.add_argument("--first-index", type=integer(0, MAX_INDEX), required=True)
            command.add_argument("--count", type=integer(1, BATCH_SIZE), required=True)
        if handler in (provision, backup):
            command.add_argument("--output", type=Path, required=True)
        if handler == recover:
            command.add_argument("--start-height", type=integer(0, MAX_INDEX), default=0)
            command.add_argument("manifests", type=Path, nargs="+")
        if handler == load:
            command.add_argument("manifest", type=Path)
        if handler in (issue, lookup):
            command.add_argument("request_id", type=request_id)
    args = parser.parse_args(argv)
    try:
        print(json.dumps(args.handler(args)))
    except (PoolError, OSError, sqlite3.Error, ValueError, EOFError, KeyError) as error:
        print(f"PQ address pool: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
