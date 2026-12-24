#!/usr/bin/env python3
"""Fast checks for Debian packaging, independent of a Linux build toolchain."""

import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("debian_check_elf", ROOT / "contrib/debian/check_elf.py")
elf = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(elf)


class DebianPackagingTests(unittest.TestCase):
    def test_glibc_versions_are_numeric(self):
        versions = elf.glibc_requirements("GLIBC_2.9 GLIBC_2.36 GLIBC_2.38 GLIBCXX_3.4.30 GLIBC_PRIVATE")
        self.assertEqual(versions, {(2, 9), (2, 36), (2, 38)})
        self.assertEqual(sorted(version for version in versions if version > (2, 36)), [(2, 38)])

    def test_empty_appdir_is_not_a_pass(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(RuntimeError, "No ELF"):
                elf.check(directory)

    def test_newer_glibc_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / "binary").write_bytes(b"\x7fELF")
            with patch.object(elf.subprocess, "check_output", return_value="Name: GLIBC_2.38"):
                with self.assertRaisesRegex(RuntimeError, "newer than"):
                    elf.check(directory)

    def test_missing_library_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / "binary").write_bytes(b"\x7fELF")
            with patch.object(elf.subprocess, "check_output", return_value="GLIBC_2.36"), \
                    patch.object(elf.subprocess, "run") as run:
                run.return_value.stdout = "libunivalue.so => not found"
                run.return_value.returncode = 0
                with self.assertRaisesRegex(RuntimeError, "Unresolved dependencies"):
                    elf.check(directory)

    def test_debian12_baseline_is_accepted(self):
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / "binary").write_bytes(b"\x7fELF")
            with patch.object(elf.subprocess, "check_output", return_value="GLIBC_2.9 GLIBC_2.36"), \
                    patch.object(elf.subprocess, "run") as run:
                run.return_value.stdout = "libc.so.6 => /lib/libc.so.6"
                run.return_value.returncode = 0
                elf.check(directory)

    def test_debian13_has_a_separate_glibc_baseline(self):
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / "binary").write_bytes(b"\x7fELF")
            with patch.object(elf.subprocess, "check_output", return_value="GLIBC_2.41"), \
                    patch.object(elf.subprocess, "run") as run:
                run.return_value.stdout = "libc.so.6 => /lib/libc.so.6"
                run.return_value.returncode = 0
                with self.assertRaisesRegex(RuntimeError, "newer than"):
                    elf.check(directory)
                elf.check(directory, (2, 41))

    def test_ci_and_release_call_same_workflow(self):
        for filename in ("check-commit.yml", "build-all-and-release.yml"):
            text = (ROOT / ".github/workflows" / filename).read_text(encoding="utf-8")
            self.assertIn("uses: ./.github/workflows/build-debian.yml", text)
        release = (ROOT / ".github/workflows/build-all-and-release.yml").read_text(encoding="utf-8")
        self.assertIn("publish-release-assets: true", release)
        debian = (ROOT / ".github/workflows/build-debian.yml").read_text(encoding="utf-8")
        self.assertIn("if: inputs.publish-release-assets", debian)
        self.assertIn('"verge-debian$DEBIAN_VERSION-appimages.zip"', debian)
        self.assertIn('"verge-debian$DEBIAN_VERSION-SHA256SUMS"', debian)

    def test_both_builds_use_ubuntu26_with_distinct_caches(self):
        text = (ROOT / ".github/workflows/build-debian.yml").read_text(encoding="utf-8")
        self.assertIn("runs-on: ubuntu-26.04", text)
        self.assertIn("debian: '12'", text)
        self.assertIn("debian: '13'", text)
        self.assertIn("key: depends-debian${{ matrix.debian }}", text)


if __name__ == "__main__":
    unittest.main()
