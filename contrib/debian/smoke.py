#!/usr/bin/env python3
"""Run only packaged binaries against private, network-isolated regtest data."""

import argparse
import base64
import json
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request


def rpc(port, cookie, method, params=None):
    body = json.dumps({"jsonrpc": "1.0", "id": "debian-smoke", "method": method,
                       "params": params or []}).encode()
    request = urllib.request.Request(f"http://127.0.0.1:{port}", body)
    request.add_header("Authorization", "Basic " + base64.b64encode(cookie.encode()).decode())
    request.add_header("Content-Type", "application/json")
    with urllib.request.urlopen(request, timeout=3) as response:
        result = json.load(response)
    if result["error"] is not None:
        raise RuntimeError(f"RPC {method} failed: {result['error']}")
    return result["result"]


def check_node(image, root, gui=False):
    datadir = root / ("gui" if gui else "daemon")
    datadir.mkdir()
    with socket.socket() as connection:
        connection.bind(("127.0.0.1", 0))
        port = connection.getsockname()[1]
    command = [str(image), "-regtest", f"-datadir={datadir}", f"-rpcport={port}",
               "-rpcbind=127.0.0.1", "-server=1", "-listen=0", "-discover=0",
               "-dnsseed=0", "-connect=0", "-without-tor", "-smsg=0", "-staking=0", "-keypool=1"]
    if gui:
        command = ["xvfb-run", "-a"] + command
    env = dict(os.environ, APPIMAGE_EXTRACT_AND_RUN="1", QTWEBENGINE_DISABLE_SANDBOX="1",
               QTWEBENGINE_CHROMIUM_FLAGS="--disable-gpu", HOME=str(root))
    cookie = None
    with (root / ("gui-output.log" if gui else "daemon-output.log")).open("w+") as log:
        process = subprocess.Popen(command, env=env, stdout=log, stderr=subprocess.STDOUT,
                                   start_new_session=True)
        try:
            deadline = time.monotonic() + 120
            while time.monotonic() < deadline:
                if process.poll() is not None:
                    raise RuntimeError(f"{image.name} exited during startup ({process.returncode})")
                try:
                    cookie = (datadir / "regtest/.cookie").read_text().strip()
                    chain = rpc(port, cookie, "getblockchaininfo")
                    break
                except (OSError, urllib.error.URLError):
                    time.sleep(0.5)
            else:
                raise RuntimeError(f"{image.name} did not start RPC")
            if chain["chain"] != "regtest" or chain["blocks"] != 0:
                raise RuntimeError("Smoke test did not start an isolated genesis chain")
            info = rpc(port, cookie, "getposinfo")
            if not info["pq_spending_active"] or info["authentication_scheme"] != "schnorr-mldsa44-v2":
                raise RuntimeError("Packaged node did not enable the expected PQ backend")
            address = rpc(port, cookie, "getnewaddress", ["packaging smoke test", "pq"])
            if not rpc(port, cookie, "validateaddress", [address])["isvalid"]:
                raise RuntimeError("Packaged wallet could not generate a valid PQ address")
            rpc(port, cookie, "stop")
            process.wait(timeout=45)
            if process.returncode:
                raise RuntimeError(f"{image.name} failed shutdown ({process.returncode})")
            print(f"PASS: {image.name} startup, RPC, PQ key generation and clean shutdown")
        except Exception:
            log.flush()
            log.seek(0)
            print(log.read()[-12000:], file=sys.stderr)
            raise
        finally:
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGTERM)
                try:
                    process.wait(timeout=15)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait(timeout=10)


def main(directory, debian="12"):
    directory = Path(directory).resolve()
    with tempfile.TemporaryDirectory(prefix="verge-debian-smoke-") as name:
        root = Path(name)
        env = dict(os.environ, APPIMAGE_EXTRACT_AND_RUN="1", HOME=name)
        for binary, flag in (("verged", "-version"), ("verge-cli", "-version"), ("verge-tx", "-help")):
            image = directory / f"{binary}-debian{debian}-x86_64.AppImage"
            result = subprocess.run([str(image), flag], env=env, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60, check=True)
            if "Verge" not in result.stdout:
                raise RuntimeError(f"Missing version/help output from {binary}")
            print(f"PASS: {binary} packaged command")
        check_node(directory / f"verged-debian{debian}-x86_64.AppImage", root)
        check_node(directory / f"Verge-Qt-debian{debian}-x86_64.AppImage", root, gui=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--debian", choices=("12", "13"), default="12")
    args = parser.parse_args()
    main(args.directory, args.debian)
