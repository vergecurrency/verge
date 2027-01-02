#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.
"""Run the PQ CI checks and retain machine-readable, commit-specific results."""

import argparse
import datetime
import fnmatch
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time
import xml.etree.ElementTree as ET


GROUPS = {
    "crypto": {"name": "Cryptography", "units": ["pos_pqcrypto_tests"]},
    "multisig": {"name": "Multisig", "units": ["pos_pqspend_tests/pq_multisig_*"]},
    "payments": {
        "name": "Payments", "units": ["pos_pqspend_tests"],
        "functional": [("feature_pos_post_quantum.py",)],
    },
    "eligibility": {
        "name": "Eligibility",
        "units": ["pos_public_eligibility_tests", "pos_consensus_tests", "pos_stake_tests",
                  "pos_crypto_tests", "pos_vrf_tests"],
        "functional": [("feature_pos_public_eligibility.py",)],
    },
    "consensus": {
        "name": "Consensus",
        "units": ["clientversion_tests", "pow_tests", "pos_consensus_tests", "main_tests", "mining_template_tests", "reorg_tests",
                  "pos_block_tests", "pos_assembler_tests", "pos_primitives_tests",
                  "pos_validation_tests", "pos_state_tests", "pos_tx_tests", "pos_votepool_tests"],
        "functional": [("feature_pos_activation.py",), ("feature_pos_transition.py",),
                       ("feature_pos_transition.py", "--mempool-boundary"),
                       ("feature_pos_transition.py", "--snapshot-fork"),
                       ("feature_pos_finality_split.py",),
                       ("feature_pos_pow_compatibility.py",),
                       ("feature_pos_block_limits.py",), ("feature_pos_worker.py",)],
    },
    "wallet": {
        "name": "Wallet", "units": ["wallet_tests", "mnemonic_tests"],
        "functional": [("wallet_pq_first.py",), ("wallet_pq_backup.py",),
                       ("wallet_pq_coin_selection.py",),
                       ("wallet_importmnemonic.py",), ("wallet_stealthpq.py",),
                       ("wallet_stealthpq.py", "--mode=native"),
                       ("wallet_pos_bond_batching.py",), ("wallet_pos_unbond.py",)],
    },
    "messaging": {
        "name": "Messaging", "units": ["smsg_pq_tests", "smsg_tests"],
        "functional": [("feature_smsg_post_quantum.py",)],
    },
    "gui": {"name": "Qt Wallet", "qt": True},
    "recovery": {
        "name": "Recovery", "units": ["pos_storage_tests"],
        "functional": [("feature_pos_storage.py",), ("feature_pos_crash_recovery.py",)],
    },
    "network": {
        "name": "Networking",
        "units": ["net_oom_tests"],
        "functional": [("p2p_pos_header_time.py",), ("p2p_pos_unconnecting_headers.py",),
                       ("p2p_pos_prefetch.py",), ("p2p_pos_admission.py",),
                       ("p2p_pos_block_evidence.py",),
                       ("p2p_pos_boundary_tx.py",), ("p2p_initial_header_sync.py",),
                       ("feature_pos_vote_heads.py",), ("feature_pos_fork_tree.py",),
                       ("feature_pos_sync_readiness.py",), ("rpc_pos_info.py",),
                       ("rpc_pos_observability.py",), ("feature_reorg_limit.py",)],
    },
    "stress": {
        "name": "Stress",
        "functional": [("feature_pos_soak.py", "--large-wallet-bonds=1000"),
                       ("feature_pos_soak.py", "--rounds=40", "--bonds-per-node=16")],
    },
}


def check_xml(path, selectors=None):
    """Require actual executed cases; absent reports and skipped tests are not passes."""
    root = ET.parse(path).getroot()
    if root.tag != "testsuite" and root.tag != "testsuites":
        raise ValueError("Not a JUnit test report")
    cases = root.findall(".//testcase")
    if selectors:
        selected = []
        for selector in selectors:
            matches = []
            for case in cases:
                suite = case.get("classname", "").replace(".", "/")
                name = suite + "/" + case.get("name", "")
                if fnmatch.fnmatchcase(suite, selector) or fnmatch.fnmatchcase(name, selector):
                    matches.append(case)
            if not matches:
                raise ValueError("No reported cases match " + selector)
            selected.extend(matches)
        # Boost also reports disabled cases outside --run_test. They are not this check's tests.
        cases = list(dict.fromkeys(selected))
    if not cases:
        raise ValueError("Test report contains no cases")
    for case in cases:
        for tag in ("failure", "error", "skipped"):
            problem = case.find(tag)
            if problem is not None:
                name = case.get("classname", "") + "/" + case.get("name", "unnamed")
                message = problem.get("message") or (problem.text or "").strip()
                raise ValueError("Test case {} reported {}: {}".format(name, tag, message))
    return len(cases)


def execute(command, output, env, timeout):
    with subprocess.Popen(command, stdout=output, stderr=subprocess.STDOUT, env=env,
                          start_new_session=(os.name != "nt")) as process:
        try:
            return process.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            # Terminate only this test's process tree, including its private nodes.
            if os.name == "nt":
                subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                               stdout=output, stderr=subprocess.STDOUT, check=False, timeout=15)
            else:
                try:
                    os.killpg(process.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
            process.kill()
            process.wait()
            raise


def run_command(name, command, directory, env, timeout, xml=None, selectors=None):
    started = time.monotonic()
    result = {"name": name, "command": [str(arg) for arg in command], "status": "FAIL"}
    log = directory / (name + ".log")
    print("Running {}".format(name), flush=True)
    try:
        with log.open("w", encoding="utf-8") as output:
            code = execute(command, output, env, timeout)
        result["exit_code"] = code
        if xml:
            result["test_cases"] = check_xml(xml, selectors)
        if code != 0:
            raise ValueError("Exit code {} (including skips) is not a pass".format(code))
        result["status"] = "PASS"
    except (OSError, ValueError, ET.ParseError, subprocess.TimeoutExpired) as error:
        result["error"] = str(error)
    result["seconds"] = round(time.monotonic() - started, 3)
    print("{}: {} ({:.1f}s)".format(name, result["status"], result["seconds"]), flush=True)
    if result["status"] != "PASS":
        print(result["error"], flush=True)
        if log.exists():
            print("\n".join(log.read_text(encoding="utf-8", errors="replace").splitlines()[-40:]), flush=True)
    return result


def write_results(directory, group, results, commit):
    passed = bool(results) and all(result["status"] == "PASS" for result in results)
    document = {"schema_version": 1, "commit": commit, "group": group,
                "check": "PQ " + GROUPS[group]["name"], "status": "PASS" if passed else "FAIL",
                "recorded_at": datetime.datetime.now(datetime.timezone.utc).isoformat(), "tests": results}
    (directory / "results.json").write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")
    lines = ["## {}: {}".format(document["check"], document["status"]),
             "", "Commit: `{}`".format(commit), "", "| Test | Result | Seconds |",
             "| :-- | :-- | --: |"]
    lines += ["| {} | {} | {:.3f} |".format(item["name"], item["status"], item["seconds"]) for item in results]
    (directory / "summary.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return passed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--group", choices=GROUPS, required=True)
    parser.add_argument("--builddir", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--unit-binary", type=Path)
    parser.add_argument("--qt-binary", type=Path)
    parser.add_argument("--configfile", type=Path)
    parser.add_argument("--timeout", type=int, default=1200)
    options = parser.parse_args()
    if options.timeout <= 0:
        parser.error("--timeout must be positive")
    source = Path(__file__).resolve().parents[1]
    build = options.builddir.resolve()
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    suffix = ".exe" if os.name == "nt" else ""
    unit = (options.unit_binary or build / ("src/test/test_verge-pq" + suffix)).resolve()
    qt = (options.qt_binary or build / ("src/qt/test/test_verge-pq" + suffix)).resolve()
    config = (options.configfile or build / "test/config.ini").resolve()
    env = dict(os.environ, VERGE_TEST_REQUIRE_PQ="1", QT_QPA_PLATFORM="offscreen")
    group = GROUPS[options.group]
    results = []

    def unit_test(name, selectors):
        report = output / (name + ".xml")
        return run_command(name, [str(unit), "--run_test=" + ",".join(selectors),
                                 "--log_format=JUNIT", "--log_level=test_suite",
                                 "--log_sink=" + str(report), "--report_level=detailed"],
                           output, env, options.timeout, report, selectors)

    # Positive coverage must not silently disappear when a provider is unavailable.
    results.append(unit_test("required-pq-backends", ["pos_pqcrypto_tests/required_backends_for_ci"]))
    if results[-1]["status"] == "PASS":
        if group.get("units"):
            results.append(unit_test("unit-tests", group["units"]))
        if group.get("qt"):
            report = output / "qt.xml"
            env["VERGE_QT_TEST_QR_OUTPUT"] = str(output / "chatkey-qr")
            results.append(run_command("qt-tests", [str(qt), "-o", str(report) + ",junitxml"],
                                       output, env, options.timeout, report))
            if results[-1]["status"] == "PASS":
                results.append(run_command("chatkey-qr-decoding", [sys.executable,
                    str(source / "test/qt_chatkey_qr_verify.py"), str(output / "chatkey-qr")],
                    output, env, options.timeout))
        for index, arguments in enumerate(group.get("functional", ())):
            name = "{:02d}-{}".format(index, Path(arguments[0]).stem)
            command = [sys.executable, str(source / "test/functional" / arguments[0]),
                       "--configfile=" + str(config), "--tmpdir=" + str(output / (name + "-data")),
                       "--portseed=" + str(1000 + index)] + list(arguments[1:])
            results.append(run_command(name, command, output, env, options.timeout))
    passed = write_results(output, options.group, results, env.get("GITHUB_SHA", "local-uncommitted"))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
