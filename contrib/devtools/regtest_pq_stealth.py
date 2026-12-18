#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://www.opensource.org/licenses/mit-license.php.

"""Run the experimental StealthPQ notice scheme against two stock Verge daemons.

The experimental key distribution and plaintext backups are for disposable
test keys only.
"""

import argparse
from contextlib import ExitStack, contextmanager
from decimal import Decimal
from hashlib import sha256, shake_128, shake_256
import json
from pathlib import Path
import secrets
import socket
from struct import pack
import subprocess
import sys
import tempfile
from time import monotonic, sleep

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "test" / "functional"))

from test_framework.authproxy import AuthServiceProxy, JSONRPCException
from test_framework.messages import COIN, hash256, ser_string
from test_framework.segwit_addr import CHARSET, bech32_hrp_expand, bech32_polymod, convertbits

ACTIVATION = 1500
SIGHASH_TYPE = 0x41
SIGNING_CONTEXT = b"Verge/Transaction/MLDSA44/v1"
# The shared matrix and small coefficients are for compatibility testing only.
RHO = shake_256(b"Verge experimental regtest shared matrix").digest(32)

Q, N, D = 8380417, 256, 13
ZETAS = [pow(1753, int(f"{i:08b}"[::-1], 2), Q) for i in range(N)]

def transform(poly, inverse=False):
    """Apply the FIPS 204 number-theoretic transform or its inverse."""
    values = list(poly)
    idx = N if inverse else 0
    widths = (1, 2, 4, 8, 16, 32, 64, 128)
    for width in (widths if inverse else reversed(widths)):
        for first in range(0, N, 2 * width):
            idx += -1 if inverse else 1
            zeta = ZETAS[idx]
            for j in range(first, first + width):
                x, y = values[j], values[j + width]
                if inverse:
                    values[j], values[j + width] = (x + y) % Q, (zeta * (y - x)) % Q
                else:
                    values[j], values[j + width] = (x + zeta * y) % Q, (x - zeta * y) % Q
    if inverse:
        values = [x * pow(N, -1, Q) % Q for x in values]
    return values

def uniform(rho, row, col):
    buf = shake_128(rho + bytes([col, row])).digest(2048)
    samples = [int.from_bytes(buf[i:i + 3], "little") & 0x7fffff for i in range(0, len(buf) - 2, 3)]
    samples = [x for x in samples if x < Q]
    assert len(samples) >= N
    return samples[:N]

def small(seed):
    # Adding two norm-one vectors fits the ML-DSA-44 expanded-key encoding.
    vector = []
    for i in range(8):
        raw = shake_256(seed + i.to_bytes(2, "little")).digest(512)
        nibbles = [n for b in raw for n in (b & 15, b >> 4) if n < 15]
        assert len(nibbles) >= N
        vector.append([1 - n % 3 for n in nibbles[:N]])
    return vector

def add(a, b):
    return [[x + y for x, y in zip(u, v, strict=True)] for u, v in zip(a, b, strict=True)]

def apply(matrix, s1, s2):
    s1_ntt = [transform(p) for p in s1]
    out = []
    for row, err in zip(matrix, s2, strict=True):
        prod = [sum(a[i] * s[i] for a, s in zip(row, s1_ntt, strict=True)) % Q for i in range(N)]
        out.append([(a + b) % Q for a, b in zip(transform(prod, inverse=True), err, strict=True)])
    return out

def pack_polynomials(parts, bits):
    values = [x for p in parts for x in p]
    assert all(0 <= x < 1 << bits for x in values)
    return sum(x << (bits * i) for i, x in enumerate(values)).to_bytes(len(values) * bits // 8, "little")

def der(tag, data):
    n = len(data)
    encoded = n.to_bytes((n.bit_length() + 7) // 8, "big")
    length = bytes([n]) if n < 128 else bytes([0x80 + len(encoded)]) + encoded
    return bytes([tag]) + length + data


MLDSA44_ALGORITHM = der(0x30, der(6, bytes.fromhex("608648016503040311")))
MLKEM768_ALGORITHM = der(0x30, der(6, bytes.fromhex("608648016503040402")))
MLKEM768_PUBLIC_KEY_SIZE = 1184


def scan_public_der(raw):
    return der(0x30, MLKEM768_ALGORITHM + der(3, b"\x00" + raw))

def secret_vectors(domain, secret):
    return small(shake_256(domain + secret).digest(64))


def public_vector(vectors, matrix):
    return apply(matrix, vectors[:4], vectors[4:])


def key_material(vector):
    upper = [[(x + (1 << (D - 1)) - 1) >> D for x in poly] for poly in vector]
    lower = [[x - (y << D) for x, y in zip(poly, high, strict=True)]
             for poly, high in zip(vector, upper, strict=True)]
    return RHO + pack_polynomials(upper, 10), lower


def private_key(public, lower, child, master_seed, shared):
    nonce_key = shake_256(b"Verge regtest child nonce" + master_seed + shared).digest(32)
    expanded = (
        RHO + nonce_key + shake_256(public).digest(64)
        + pack_polynomials([[2 - x for x in poly] for poly in child], 3)
        + pack_polynomials([[(1 << (D - 1)) - x for x in poly] for poly in lower], D)
    )
    assert len(expanded) == 2560
    return der(0x30, b"\x02\x01\x00" + MLDSA44_ALGORITHM + der(4, der(4, expanded)))


def native_destination(public, hrp="vergeqxreg"):
    assert len(public) == 1312
    key_id = hash256(ser_string(b"Verge/PQKey/MLDSA44/v1") + ser_string(public))
    data = convertbits(key_id, 8, 5)
    checksum = bech32_polymod(bech32_hrp_expand(hrp) + data + [0] * 6) ^ 0x2BC830A3
    data += [(checksum >> shift) & 31 for shift in range(25, -1, -5)]
    return hrp + "1" + "".join(CHARSET[x] for x in data), b"\x53\x20" + key_id + b"\xb3"


def openssl(executable, folder, *args):
    result = subprocess.run([executable, *args], cwd=folder, capture_output=True, timeout=20)
    if result.returncode:
        raise RuntimeError(result.stderr.decode(errors="replace"))
    return result.stdout


def read_scan_public(executable, backup):
    encoded = openssl(executable, backup, "pkey", "-in", "scan.pem", "-pubout", "-outform", "DER")
    raw = encoded[-MLKEM768_PUBLIC_KEY_SIZE:]
    if len(raw) != MLKEM768_PUBLIC_KEY_SIZE or scan_public_der(raw) != encoded:
        raise ValueError("Invalid ML-KEM-768 public key")
    return raw


def create_backup(executable, folder, matrix):
    backup = folder / "backup"
    contact = folder / "contact"
    backup.mkdir()
    contact.mkdir()
    openssl(executable, backup, "genpkey", "-algorithm", "ML-KEM-768", "-out", "scan.pem")
    (contact / "scan-public.bin").write_bytes(read_scan_public(executable, backup))
    master_seed = secrets.token_bytes(32)
    master = secret_vectors(b"Verge regtest master", master_seed)
    public = json.dumps(public_vector(master, matrix))
    (contact / "public.json").write_text(public, encoding="ascii")
    (backup / "public.json").write_text(public, encoding="ascii")
    (backup / "spend.seed").write_bytes(master_seed)
    return backup, contact


def tweak(shared):
    return secret_vectors(b"Verge regtest payment tweak", shared)


def public_child(master_public, shared, matrix):
    vector = add(master_public, public_vector(tweak(shared), matrix))
    return key_material([[x % Q for x in poly] for poly in vector])[0]


def prepare_payment(executable, scan_public, master_public, matrix, hrp="vergeqxreg"):
    with tempfile.TemporaryDirectory(prefix="pq-payer-") as temporary:
        folder = Path(temporary)
        (folder / "public.der").write_bytes(scan_public_der(scan_public))
        openssl(executable, folder, "pkeyutl", "-encap", "-pubin", "-keyform", "DER", "-inkey", "public.der",
                "-out", "notice.bin", "-secret", "shared.bin")
        ciphertext = (folder / "notice.bin").read_bytes()
        shared = (folder / "shared.bin").read_bytes()
    assert len(ciphertext) == 1088
    address, _ = native_destination(public_child(master_public, shared, matrix), hrp)
    return address, ciphertext.hex()


def send(executable, node, contact, amount, matrix):
    master_public = json.loads((contact / "public.json").read_text(encoding="ascii"))
    address, ciphertext = prepare_payment(executable, (contact / "scan-public.bin").read_bytes(), master_public, matrix)
    assert node.validateaddress(address)["isvalid"]
    return {"txid": node.sendtoaddress(address, amount), "ciphertext": ciphertext}


def decapsulate(executable, backup, notice):
    with tempfile.TemporaryDirectory(prefix="pq-scanner-") as temporary:
        folder = Path(temporary)
        (folder / "scan.pem").write_bytes((backup / "scan.pem").read_bytes())
        (folder / "notice.bin").write_bytes(bytes.fromhex(notice["ciphertext"]))
        openssl(executable, folder, "pkeyutl", "-decap", "-inkey", "scan.pem",
                "-in", "notice.bin", "-secret", "shared.bin")
        return (folder / "shared.bin").read_bytes()


def scan(executable, node, backup, notices, matrix, *, hrp="vergeqxreg"):
    master_public = json.loads((backup / "public.json").read_text(encoding="ascii"))
    matches = {}
    for notice in notices:
        txid = notice["txid"]
        try:
            transaction = node.getrawtransaction(txid, True)
        except JSONRPCException as error:
            if error.error["code"] != -5:
                raise
            continue
        if transaction.get("confirmations", 0) < 1:
            continue
        shared = decapsulate(executable, backup, notice)
        address, script = native_destination(public_child(master_public, shared, matrix), hrp)
        for output in transaction["vout"]:
            if output["scriptPubKey"]["hex"] == script.hex():
                matches[txid, output["n"]] = (address, script, output["value"])
    return matches


def sign(executable, node, backup, notice, output_index, output, destination, matrix,
         context=SIGNING_CONTEXT, *, network_id=3, activation_height=ACTIVATION):
    _, script, _ = output
    master_seed = (backup / "spend.seed").read_bytes()
    shared = decapsulate(executable, backup, notice)
    child = add(secret_vectors(b"Verge regtest master", master_seed), tweak(shared))
    public, lower = key_material(public_vector(child, matrix))
    assert native_destination(public)[1] == script
    key = public, private_key(public, lower, child, master_seed, shared)
    return sign_native(executable, node, (notice["txid"], output_index), output, destination, key, context,
                       network_id=network_id, activation_height=activation_height)


def sign_native(executable, node, outpoint, output, destination, key, context=SIGNING_CONTEXT, *,
                network_id=3, activation_height=ACTIVATION):
    _, script, amount = output
    public, key_der = key
    inputs = [{"txid": outpoint[0], "vout": outpoint[1]}]
    raw = bytes.fromhex(node.createrawtransaction(inputs, {destination: amount - Decimal("1")}))
    script_offset = 12 + 1 + 36
    assert raw[:4] == pack("<I", 0x05475658)
    assert raw[8:12] == pack("<I", 0x47565800)
    assert raw[12] == 1 and raw[script_offset] == 0
    # The legacy signature serialization includes nTime and omits the wire marker.
    preimage = raw[:8] + raw[12:script_offset] + ser_string(script) + raw[script_offset + 1:]
    base_hash = hash256(preimage + pack("<I", SIGHASH_TYPE))
    replay_domain = pack("<Ii", network_id, activation_height)
    replay_hash = hash256(b"VergePoS/TxSignature/v1" + replay_domain + base_hash)
    digest = hash256(ser_string(SIGNING_CONTEXT) + replay_domain + pack("<q", int(amount * COIN)) + replay_hash)

    with tempfile.TemporaryDirectory(prefix="pq-signer-") as temporary:
        folder = Path(temporary)
        (folder / "key.der").write_bytes(key_der)
        (folder / "digest.bin").write_bytes(digest)
        signature = openssl(executable, folder, "pkeyutl", "-sign", "-rawin", "-inkey", "key.der",
                            "-keyform", "DER", "-in", "digest.bin",
                            "-pkeyopt", "context-string:" + context.decode("ascii"))
    assert len(signature) == 2420
    script_sig = pushes(signature + bytes([SIGHASH_TYPE])) + pushes(public)
    assert len(script_sig) == 3757
    return (raw[:script_offset] + ser_string(script_sig) + raw[script_offset + 1:]).hex()


def pushes(data):
    script = bytearray()
    for start in range(0, len(data), 520):
        piece = data[start:start + 520]
        script += b"\x4d" + pack("<H", len(piece)) + piece
    return script


def wait_until(predicate, description, seconds=90):
    deadline = monotonic() + seconds
    while monotonic() < deadline:
        value = predicate()
        if value:
            return value
        sleep(0.1)
    raise RuntimeError("Timed out waiting for " + description)


def allocate_ports():
    with ExitStack() as stack:
        sockets = [stack.enter_context(socket.socket()) for _ in range(4)]
        for listener in sockets:
            listener.bind(("127.0.0.1", 0))
        return [listener.getsockname()[1] for listener in sockets]


@contextmanager
def daemon(executable, folder, rpc_port, p2p_port, wallet):
    folder.mkdir(exist_ok=True)
    args = [
        str(executable), "-regtest", "-without-tor", "-dnsseed=0", "-discover=0",
        "-listenonion=0", "-connect=0", "-bind=127.0.0.1", "-listen=1", "-server", "-txindex=1",
        "-posactivationheight=" + str(ACTIVATION), "-rpcbind=127.0.0.1",
        "-rpcport=" + str(rpc_port), "-port=" + str(p2p_port), "-datadir=" + str(folder),
    ]
    if not wallet:
        args.append("-disablewallet=1")
    node = None
    with (folder / "console.log").open("wb") as log:
        process = subprocess.Popen(args, stdout=log, stderr=subprocess.STDOUT)
        try:
            cookie_path = folder / "regtest" / ".cookie"

            def ready():
                if process.poll() is not None:
                    raise RuntimeError("Daemon exited with status " + str(process.returncode))
                try:
                    cookie = cookie_path.read_text(encoding="ascii").strip()
                    candidate = AuthServiceProxy(f"http://{cookie}@127.0.0.1:{rpc_port}", timeout=10)
                    assert candidate.getblockchaininfo()["chain"] == "regtest"
                    return candidate
                except OSError:
                    return None
                except JSONRPCException as error:
                    if error.error["code"] != -28:
                        raise
                    return None

            node = wait_until(ready, "regtest RPC")
            yield node
        except Exception:
            log_path = folder / "regtest" / "debug.log"
            if not log_path.exists():
                log_path = folder / "console.log"
            print(f"{folder.name} log tail:", file=sys.stderr)
            print("\n".join(log_path.read_text(encoding="utf-8", errors="replace").splitlines()[-20:]),
                  file=sys.stderr)
            raise
        finally:
            if node is not None and process.poll() is None:
                try:
                    node.stop()
                except (OSError, JSONRPCException):
                    pass
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=10)


def mine(node, count, address):
    while count:
        batch = min(count, 100)
        assert len(node.generatetoaddress(batch, address)) == batch
        count -= batch


def stake(producer, observer, timestamp):
    for _ in range(200):
        timestamp += 30
        producer.setmocktime(timestamp)
        observer.setmocktime(timestamp)
        try:
            producer.generatestake()
            return timestamp
        except JSONRPCException as error:
            if "wallet has no eligible bond" not in error.error["message"]:
                raise
    raise RuntimeError("No eligible staking slot")


def sync(producer, observer):
    block_hash = producer.getbestblockhash()
    wait_until(lambda: observer.getbestblockhash() == block_hash, "observer to validate " + block_hash)
    return block_hash


def activate_pos(folder, producer, observer):
    producer.setstaking(False)
    payout = producer.getnewaddress("mining", "legacy")
    destination = producer.getnewpqaddress("spend destination")
    producer.backupwallet(str(folder / "node-wallet.dat"))
    mine(producer, 731, payout)
    bond = producer.createbond(2000)
    mine(producer, 1499 - producer.getblockcount(), payout)
    sync(producer, observer)
    print("Stock nodes synchronized through height 1499; bond", bond["txid"], flush=True)

    timestamp = producer.getblockheader(producer.getbestblockhash())["time"] // 30 * 30
    timestamp = stake(producer, observer, timestamp)
    assert producer.getblockcount() == ACTIVATION
    sync(producer, observer)
    return timestamp, destination


def exercise(executable, folder, producer, observer):
    matrix = [[uniform(RHO, row, col) for col in range(4)] for row in range(4)]
    backup, contact = create_backup(executable, folder, matrix)
    other = folder / "other-recipient"
    other.mkdir()
    other_backup, _ = create_backup(executable, other, matrix)
    watch_only = folder / "watch-only-restore"
    watch_only.mkdir()
    for name in ("scan.pem", "public.json"):
        (watch_only / name).write_bytes((backup / name).read_bytes())
    timestamp, destination = activate_pos(folder, producer, observer)

    notice_file = folder / "notices.json"
    notice_file.write_text(json.dumps([send(executable, producer, contact, amount, matrix) for amount in (100, 200)]),
                           encoding="ascii")
    notices = json.loads(notice_file.read_text(encoding="ascii"))
    wait_until(lambda: all(notice["txid"] in observer.getrawmempool() for notice in notices),
               "observer to receive both payments")
    assert not scan(executable, observer, watch_only, notices, matrix)
    timestamp = stake(producer, observer, timestamp)
    funding_block = sync(producer, observer)
    matches = scan(executable, observer, watch_only, notices + notices[:1], matrix)
    assert sorted(out[2] for out in matches.values()) == [100, 200]
    assert len({out[0] for out in matches.values()}) == 2
    assert not scan(executable, observer, other_backup, notices, matrix)
    print(f"Watch-only restore found two distinct payments at height {observer.getblockcount()}", flush=True)

    one, two = notices
    one_ref = next(ref for ref in matches if ref[0] == one["txid"])
    two_ref = next(ref for ref in matches if ref[0] == two["txid"])
    damaged = bytearray.fromhex(one["ciphertext"])
    damaged[0] ^= 1
    assert not scan(executable, observer, watch_only, [dict(one, ciphertext=damaged.hex())], matrix)
    assert not scan(executable, observer, watch_only, [dict(one, txid=two["txid"])], matrix)
    print("Watch-only restore rejected corrupted and mismatched notices and deduplicated a repeated notice", flush=True)

    output = matches[one_ref]
    signed = sign(executable, producer, backup, one, one_ref[1], output, destination, matrix)
    wrong_context = sign(executable, producer, backup, one, one_ref[1], output, destination, matrix, b"wrong/regtest/context")
    second_key = public_child(json.loads((backup / "public.json").read_text(encoding="ascii")),
                              decapsulate(executable, backup, two), matrix)
    first_key = public_child(json.loads((backup / "public.json").read_text(encoding="ascii")),
                             decapsulate(executable, backup, one), matrix)
    assert first_key != second_key
    first_pushes = pushes(first_key).hex()
    assert signed.count(first_pushes) == 1
    wrong_key = signed.replace(first_pushes, pushes(second_key).hex(), 1)
    for label, invalid in (("wrong context", wrong_context), ("wrong key", wrong_key)):
        result = observer.testmempoolaccept([invalid])[0]
        assert not result["allowed"] and "script" in result["reject-reason"], result
        print(f"Walletless observer rejected {label}: {result['reject-reason']}", flush=True)

    accepted = observer.testmempoolaccept([signed])[0]
    assert accepted["allowed"], accepted
    spend = producer.sendrawtransaction(signed)
    stake(producer, observer, timestamp)
    spend_block = sync(producer, observer)
    transaction = observer.getrawtransaction(spend, True)
    assert transaction["confirmations"] == 1 and transaction["blockhash"] == spend_block
    assert transaction["vout"][0]["value"] == 99
    assert observer.gettxout(*one_ref) is None
    assert observer.gettxout(*two_ref)["value"] == 200
    print(f"Walletless observer confirmed {spend} at height {observer.getblockcount()}", flush=True)

    observer.invalidateblock(funding_block)
    assert not scan(executable, observer, watch_only, notices, matrix)
    observer.reconsiderblock(funding_block)
    sync(producer, observer)
    assert scan(executable, observer, watch_only, notices, matrix) == matches
    assert observer.gettxout(*one_ref) is None
    assert observer.gettxout(*two_ref)["value"] == 200
    print("Observer disconnected and revalidated the funding and spend blocks", flush=True)


def run_regtest(description, prefix, exercise_test):
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--verged", type=Path, required=True)
    parser.add_argument("--openssl", type=Path, required=True)
    args = parser.parse_args()
    daemon_path = args.verged.resolve(strict=True)
    executable = args.openssl.resolve(strict=True)
    print(subprocess.check_output([str(daemon_path), "-version"], text=True).splitlines()[0], flush=True)
    print("Daemon SHA-256", sha256(daemon_path.read_bytes()).hexdigest(), flush=True)
    print(subprocess.check_output([str(executable), "version"], text=True).strip(), flush=True)
    sender_rpc, sender_p2p, observer_rpc, observer_p2p = allocate_ports()
    with tempfile.TemporaryDirectory(prefix=prefix) as temporary:
        folder = Path(temporary)
        with daemon(daemon_path, folder / "producer", sender_rpc, sender_p2p, wallet=True) as producer:
            with daemon(daemon_path, folder / "observer", observer_rpc, observer_p2p, wallet=False) as observer:
                observer.addnode(f"127.0.0.1:{sender_p2p}", "onetry")
                wait_until(lambda: len(observer.getpeerinfo()) == 1, "isolated regtest P2P connection")
                exercise_test(executable, folder, producer, observer)


if __name__ == "__main__":
    run_regtest(__doc__, "verge-pq-stealth-", exercise)
