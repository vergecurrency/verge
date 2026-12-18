#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.

"""Recover historical file-based StealthPQ test payments. New payments use wallet RPCs."""

import argparse
import json
from pathlib import Path
import subprocess
import sys

from regtest_pq_stealth import RHO, scan, sign, uniform
from test_framework.authproxy import EncodeDecimal, JSONRPCException
from test_framework.test_node import TestNodeCLI

NETWORKS = {
    "test": ("vergeqxtest", "-testnet"),
    "regtest": ("vergeqxreg", "-regtest"),
}


def read_exact_hex(value, length, name):
    if len(value) != length * 2:
        raise ValueError(f"Invalid {name} length")
    if len(bytes.fromhex(value)) != length:
        raise ValueError(f"Invalid {name}")
    return value.lower()


def read_notice(notice_file, txid, network):
    notice = json.loads(notice_file.read_text(encoding="ascii"))
    if notice["network"] != network:
        raise ValueError("Payment notice is for a different network")
    return {
        "txid": read_exact_hex(txid or notice["txid"], 32, "transaction ID"),
        "ciphertext": read_exact_hex(notice["ciphertext"], 1088, "ciphertext"),
    }


class LocalNode(TestNodeCLI):
    def send_cli(self, command=None, *args):
        encoded = [json.dumps(value, default=EncodeDecimal) if isinstance(value, (dict, list)) else value
                   for value in args]
        result = super().send_cli(command, *encoded)
        # verge-cli prints a blank result for a spent or missing outpoint.
        return None if command == "gettxout" and result == "" else result


def lookup(args, executable, network, matrix):
    if (args.backup / "network").read_text(encoding="ascii") != network:
        raise ValueError("Receiver backup is for a different network")
    hrp, network_option = NETWORKS[network]
    node = LocalNode(str(args.verge_cli.resolve(strict=True)), str(args.datadir.resolve(strict=True)))
    node.options = [network_option, "-rpcconnect=127.0.0.1", "-rpcclienttimeout=15"]
    if args.rpcport is not None:
        node.options.append(f"-rpcport={args.rpcport}")
    info = node.getpqinfo()
    if info["network"] != network or info["addresses"]["hrp"] != hrp or not info["chain"]["pos_active"]:
        raise ValueError("Connect to the selected test network after PoS activation")
    if info["chain"]["initial_block_download"]:
        raise ValueError("Wait for the node to finish syncing")
    notice = read_notice(args.notice, args.txid, network)
    matches = scan(executable, node, args.backup, [notice], matrix, hrp=hrp)
    if args.command == "scan":
        return [
            {"txid": txid, "vout": index, "address": output[0], "amount_xvg": str(output[2]),
             "unspent": node.gettxout(txid, index) is not None}
            for (txid, index), output in matches.items()
        ]
    outpoint = (notice["txid"], args.vout)
    if outpoint not in matches or node.gettxout(*outpoint) is None:
        raise ValueError("The notice did not match a confirmed, unspent output at that index")
    output = matches[outpoint]
    if output[2] <= 1:
        raise ValueError("The payment must exceed the experimental spend's 1 XVG fee")
    signed = sign(executable, node, args.backup, notice, args.vout, output, args.destination, matrix,
                  network_id=info["network_id"], activation_height=info["activation"]["pos_height"])
    result = node.testmempoolaccept([signed])[0]
    if not result["allowed"]:
        raise ValueError(result["reject-reason"])
    return {"txid": node.sendrawtransaction(signed)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openssl", type=Path, required=True)
    parser.add_argument("--regtest", action="store_true", help="Use local regtest instead of testnet")
    subparsers = parser.add_subparsers(dest="command", required=True)
    for command in ("scan", "spend"):
        recipient = subparsers.add_parser(command)
        recipient.add_argument("--verge-cli", required=True, type=Path)
        recipient.add_argument("--datadir", required=True, type=Path)
        recipient.add_argument("--rpcport", type=int)
        recipient.add_argument("backup", type=Path)
        recipient.add_argument("notice", type=Path)
        recipient.add_argument("txid", nargs="?", help="Funding txid for a notice that omits it, or a replacement txid")
        if command == "spend":
            recipient.add_argument("vout", type=int)
            recipient.add_argument("destination")
    args = parser.parse_args()
    try:
        executable = args.openssl.resolve(strict=True)
        network = "regtest" if args.regtest else "test"
        matrix = [[uniform(RHO, row, col) for col in range(4)] for row in range(4)]
        result = lookup(args, executable, network, matrix)
        print(json.dumps(result))
    except subprocess.CalledProcessError as error:
        print(f"StealthPQ experiment: {error.output.strip()}", file=sys.stderr)
        return 1
    except (ValueError, OSError, KeyError, RuntimeError, JSONRPCException) as error:
        print(f"StealthPQ experiment: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
