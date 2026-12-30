#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.

import json
import fnmatch
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from io import StringIO
from unittest.mock import patch
from urllib.parse import parse_qs, urlparse

import pq_test_runner as runner


class PQRunnerTests(unittest.TestCase):
    def test_wallet_group_keeps_mnemonic_and_stealthpq_recovery_coverage(self):
        group = runner.GROUPS["wallet"]
        self.assertIn("wallet_tests", group["units"])
        self.assertIn("mnemonic_tests", group["units"])
        self.assertIn(("wallet_importmnemonic.py",), group["functional"])
        self.assertIn(("wallet_stealthpq.py",), group["functional"])
        self.assertIn(("wallet_stealthpq.py", "--mode=native"), group["functional"])

    def test_consensus_group_keeps_version_pow_and_activation_coverage(self):
        group = runner.GROUPS["consensus"]
        for suite in ("clientversion_tests", "pow_tests", "pos_consensus_tests"):
            self.assertIn(suite, group["units"])
        self.assertIn(("feature_pos_activation.py",), group["functional"])
        self.assertIn(("feature_pos_transition.py", "--mempool-boundary"), group["functional"])
        self.assertIn(("feature_pos_transition.py", "--snapshot-fork"), group["functional"])
        self.assertIn(("feature_pos_pow_compatibility.py",), group["functional"])

    def test_workflow_yaml_syntax_and_run_commands(self):
        import yaml
        root = Path(__file__).resolve().parents[1] / ".github/workflows"
        for path in sorted(root.glob("*.yml")):
            with self.subTest(workflow=path.name):
                workflow = yaml.safe_load(path.read_text(encoding="utf-8"))
                self.assertIsInstance(workflow["jobs"], dict)
                for job in workflow["jobs"].values():
                    for step in job.get("steps", ()):
                        if "run" in step:
                            self.assertIsInstance(step["run"], str)

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)

    def report(self, body):
        path = self.directory / "test.xml"
        path.write_text(body, encoding="utf-8")
        return path

    def test_nonempty_passing_report(self):
        self.assertEqual(runner.check_xml(self.report('<testsuites><testsuite><testcase name="pq"/></testsuite></testsuites>')), 1)

    def test_boost_filter_ignores_only_unselected_cases(self):
        path = self.report('<testsuite><testcase classname="pq" name="good"/>'
                           '<testcase classname="other" name="disabled"><skipped/></testcase></testsuite>')
        self.assertEqual(runner.check_xml(path, ['pq/good']), 1)
        self.assertEqual(runner.check_xml(path, ['pq']), 1)
        with self.assertRaises(ValueError):
            runner.check_xml(path, ['other/*'])
        with self.assertRaises(ValueError):
            runner.check_xml(path, ['pq', 'missing'])

    def test_missing_empty_malformed_and_skipped_reports_fail(self):
        with self.assertRaises(OSError):
            runner.check_xml(self.directory / "missing.xml")
        for body in ('<testsuite/>', '<testsuite>', '<unexpected/>',
                     '<testsuite><testcase><skipped/></testcase></testsuite>',
                     '<testsuite><testcase><failure/></testcase></testsuite>',
                     '<testsuite><testcase><error/></testcase></testsuite>'):
            with self.subTest(body=body), self.assertRaises((ValueError, runner.ET.ParseError)):
                runner.check_xml(self.report(body))

    def test_zero_exit_without_required_report_is_failure(self):
        result = runner.run_command("missing-report", [sys.executable, "-c", "pass"],
                                    self.directory, dict(os.environ), 5, self.directory / "missing.xml")
        self.assertEqual(result["status"], "FAIL")

    def test_nonzero_qt_exit_prints_junit_failure_details(self):
        path = self.report('<testsuite><testcase classname="UIDisplayTests" name="pqReceiveFlow">'
                           '<failure message="saw_backup_failure returned FALSE"/>'
                           '</testcase></testsuite>')
        output = StringIO()
        with redirect_stdout(output):
            result = runner.run_command("qt-tests", [sys.executable, "-c", "raise SystemExit(1)"],
                                        self.directory, dict(os.environ), 5, path)
        self.assertEqual(result["status"], "FAIL")
        self.assertIn("UIDisplayTests/pqReceiveFlow", output.getvalue())
        self.assertIn("saw_backup_failure returned FALSE", output.getvalue())

    def test_passing_junit_cannot_override_nonzero_exit(self):
        path = self.report('<testsuite><testcase name="pq"/></testsuite>')
        for code in (1, 77):
            with self.subTest(code=code):
                result = runner.run_command("exit-with-junit-{}".format(code),
                                            [sys.executable, "-c", "raise SystemExit({})".format(code)],
                                            self.directory, dict(os.environ), 5, path)
                self.assertEqual(result["status"], "FAIL")
                self.assertEqual(result["exit_code"], code)

    def test_nonzero_and_skip_exit_are_failures(self):
        for code in (1, 77):
            result = runner.run_command("exit-{}".format(code), [sys.executable, "-c", "raise SystemExit({})".format(code)],
                                        self.directory, dict(os.environ), 5)
            self.assertEqual(result["status"], "FAIL")

    def test_timeout_and_missing_program_are_failures(self):
        with patch.object(runner, "execute", side_effect=subprocess.TimeoutExpired("test", 1)):
            result = runner.run_command("timeout", ["test"], self.directory, {}, 1)
        self.assertEqual(result["status"], "FAIL")
        result = runner.run_command("missing", [str(self.directory / "not-a-program")], self.directory, {}, 1)
        self.assertEqual(result["status"], "FAIL")

    def test_results_keep_commit_and_failure(self):
        results = [{"name": "backend", "status": "PASS", "seconds": 0.1},
                   {"name": "multisig", "status": "FAIL", "seconds": 0.2}]
        self.assertFalse(runner.write_results(self.directory, "multisig", results, "abc123"))
        report = json.loads((self.directory / "results.json").read_text())
        self.assertEqual(report["commit"], "abc123")
        self.assertEqual(report["status"], "FAIL")
        self.assertFalse(runner.write_results(self.directory, "multisig", [], "abc123"))
        self.assertTrue(runner.write_results(self.directory, "multisig", results[:1], "abc123"))

    def test_workflow_and_readme_cover_every_group(self):
        root = Path(__file__).resolve().parents[1]
        workflow = (root / ".github/workflows/pq-tests.yml").read_text()
        matrix = dict(re.findall(r'- group: (\S+)\s+name: ([^\n]+)', workflow))
        self.assertEqual(matrix, {key: value["name"] for key, value in runner.GROUPS.items()})
        readme = (root / "README.md").read_text()
        for key in runner.GROUPS:
            self.assertIn('[pq-ci-{}]:'.format(key), readme)
            badge = re.search(r'\[pq-ci-' + key + r'\]: (\S+)', readme).group(1)
            query = parse_qs(urlparse(badge).query)
            self.assertEqual(query['nameFilter'], ['PQ ' + runner.GROUPS[key]['name']])
            self.assertNotIn('color', query)

    def test_all_pq_functional_scripts_are_listed(self):
        root = Path(__file__).resolve().parents[1] / "test/functional"
        listed = {args[0] for group in runner.GROUPS.values() for args in group.get("functional", ())}
        expected = {path.name for pattern in ('feature_pos_*.py', 'p2p_pos_*.py', 'rpc_pos_*.py', 'wallet_pos_*.py',
                                              'wallet_pq_*.py', 'feature_smsg_post_quantum.py') for path in root.glob(pattern)}
        self.assertFalse(expected - listed, "Uncovered PQ functional tests: {}".format(expected - listed))

    def test_workflow_installs_qt_xcb_link_dependencies(self):
        root = Path(__file__).resolve().parents[1]
        workflow = (root / ".github/workflows/pq-tests.yml").read_text()
        packages = {
            "X11": "libx11-dev", "X11-xcb": "libx11-xcb-dev", "xcb": "libxcb1-dev",
            "xkbcommon": "libxkbcommon-dev", "xkbcommon-x11": "libxkbcommon-x11-dev",
            "fontconfig": "libfontconfig-dev", "freetype": "libfreetype-dev",
            "xcb-cursor": "libxcb-cursor-dev", "xcb-icccm": "libxcb-icccm4-dev",
            "xcb-util": "libxcb-util-dev", "xcb-image": "libxcb-image0-dev",
            "xcb-keysyms": "libxcb-keysyms1-dev", "xcb-randr": "libxcb-randr0-dev",
            "xcb-render-util": "libxcb-render-util0-dev", "xcb-shm": "libxcb-shm0-dev",
            "xcb-sync": "libxcb-sync-dev", "xcb-xfixes": "libxcb-xfixes0-dev",
            "xcb-render": "libxcb-render0-dev", "xcb-shape": "libxcb-shape0-dev",
            "xcb-xkb": "libxcb-xkb-dev",
        }
        qt_macros = (root / "build-aux/m4/bitcoin_qt.m4").read_text()
        link_libraries = set(re.search(r'qt6_xcb_tail_deps="([^"]+)"', qt_macros).group(1).split())
        self.assertEqual(link_libraries - {"-ldl", "-lm", "-lrt"}, {"-l" + name for name in packages})
        install_step = workflow.split("- name: Install build and Qt test dependencies", 1)[1].split("- name:", 1)[0]
        for package in packages.values():
            self.assertIn(package, install_step)
        self.assertIn("qt6-qpa-plugins", install_step)
        self.assertIn('qtpaths6 --query QT_INSTALL_PLUGINS', workflow)
        self.assertIn('--with-qt-plugindir="$QT_PLUGIN_DIR"', workflow)
        self.assertIn('-L$QT_PLUGIN_DIR/platforms', workflow)

    def test_workflow_checks_configured_qt_linkage_before_build(self):
        root = Path(__file__).resolve().parents[1]
        workflow = (root / ".github/workflows/pq-tests.yml").read_text()
        preflight = workflow.index("- name: Verify Qt test linkage and headless platform")
        build = workflow.index("- name: Build shared test binaries once")
        self.assertLess(preflight, build)
        check = workflow[preflight:build]
        self.assertIn("set -euo pipefail", check)
        self.assertIn("$(QT_TEST_LIBS) $(QT_LIBS)", check)
        self.assertIn("$(QT_CXXFLAGS)", check)
        self.assertIn("$(QT_PIE_FLAGS)", check)
        self.assertIn('QT_QPA_PLATFORM=offscreen "$RUNNER_TEMP/pq-qt-link-check"', check)

    def test_workflow_requires_chatkey_qr_support(self):
        root = Path(__file__).resolve().parents[1]
        workflow = (root / ".github/workflows/pq-tests.yml").read_text()
        install = workflow.split("- name: Install build and Qt test dependencies", 1)[1].split("- name:", 1)[0]
        self.assertIn("libqrencode-dev", install)
        configure = workflow.split("- name: Configure wallet-enabled PQ tests", 1)[1].split("- name:", 1)[0]
        self.assertIn("--with-qrencode", configure)
        runtime = workflow.split("- name: Install test runtime dependencies", 1)[1].split("- uses:", 1)[0]
        common, gui = runtime.split('if [[ "$PQ_TEST_GROUP" == gui ]]', 1)
        self.assertNotIn("libqrencode", common)
        self.assertIn("libqrencode4", gui.split("fi", 1)[0])

    def test_workflow_uses_runtime_packages_and_limits_qt_to_gui(self):
        root = Path(__file__).resolve().parents[1]
        workflow = (root / ".github/workflows/pq-tests.yml").read_text()
        install = workflow.split("- name: Install test runtime dependencies", 1)[1].split("- uses:", 1)[0]
        self.assertNotIn("-dev", install)
        self.assertNotIn("libboost", install)
        self.assertNotIn("libboost-all-dev", workflow)
        self.assertIn('--no-install-recommends "${packages[@]}"', install)
        common = install.split('if [[ "$PQ_TEST_GROUP" == gui ]]', 1)[0]
        for package in ("libevent-2.1-7t64", "libevent-pthreads-2.1-7t64", "libcap2", "libseccomp2"):
            self.assertIn(package, common)
        self.assertNotIn("libqt6", common)
        self.assertNotIn("qt6-qpa-plugins", common)
        gui = install.split('if [[ "$PQ_TEST_GROUP" == gui ]]', 1)[1].split("fi", 1)[0]
        for package in ("libqt6widgets6t64", "libqt6network6t64", "libqt6test6t64", "libqt6svg6",
                        "qt6-qpa-plugins", "libprotobuf32t64", "fonts-dejavu-core"):
            self.assertIn(package, gui)

    def test_workflow_bounds_dependency_download_retries(self):
        workflow = (Path(__file__).resolve().parents[1] / ".github/workflows/pq-tests.yml").read_text()
        for name in ("Install build and Qt test dependencies", "Install test runtime dependencies"):
            step = workflow.split("- name: " + name, 1)[1].split("- name:", 1)[0]
            self.assertIn("Acquire::Retries=3", step)
            self.assertIn("Acquire::http::Timeout=30", step)
            self.assertIn("Acquire::https::Timeout=30", step)
            self.assertIn('sudo apt-get "${APT_OPTIONS[@]}" update', step)
            self.assertIn('sudo apt-get "${APT_OPTIONS[@]}" install -y --no-install-recommends', step)

    def test_workflow_checks_runtime_linkage_before_tests(self):
        workflow = (Path(__file__).resolve().parents[1] / ".github/workflows/pq-tests.yml").read_text()
        provenance = workflow.index("- name: Verify test binary provenance")
        runtime = workflow.index("- name: Verify test runtime linkage")
        checks = workflow.index("- name: Run PQ checks")
        self.assertLess(provenance, runtime)
        self.assertLess(runtime, checks)
        step = workflow[runtime:checks]
        self.assertIn("set -euo pipefail", step)
        self.assertIn("LC_ALL: C", step)
        self.assertIn('ldd "$BINARY"', step)
        self.assertIn('"not found"', step)
        self.assertIn('"not a dynamic executable"', step)
        self.assertIn('"statically linked"', step)
        self.assertIn('if [[ "$PQ_TEST_GROUP" == gui ]]', step)

    def test_all_pq_native_sources_are_built(self):
        root = Path(__file__).resolve().parents[1] / "src"
        makefile = (root / "Makefile.test.include").read_text()
        sources = makefile.split('test_test_verge_pq_SOURCES =', 1)[1].split('nodist_test_test_verge_pq_SOURCES', 1)[0]
        for path in list((root / "test").glob('pos_*tests.cpp')) + list((root / "test").glob('smsg*tests.cpp')):
            self.assertIn('test/' + path.name, sources)

    def test_all_pq_native_suites_are_selected(self):
        root = Path(__file__).resolve().parents[1] / 'src/test'
        selectors = [value for group in runner.GROUPS.values() for value in group.get('units', ())]
        for path in list(root.glob('pos_*tests.cpp')) + list(root.glob('smsg*tests.cpp')):
            suites = re.findall(r'BOOST_(?:FIXTURE_TEST_SUITE|AUTO_TEST_SUITE)\((\w+)', path.read_text())
            for suite in suites:
                self.assertTrue(any(fnmatch.fnmatchcase(suite, selector) for selector in selectors), suite)


if __name__ == "__main__":
    unittest.main()
