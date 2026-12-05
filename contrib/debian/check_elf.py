#!/usr/bin/env python3
"""Reject newer glibc requirements and incomplete AppDir dependency bundles."""

import argparse
import os
from pathlib import Path
import re
import subprocess


def glibc_requirements(output):
    return {tuple(map(int, value.split(".")))
            for value in re.findall(r"\bGLIBC_(\d+(?:\.\d+)+)\b", output)}


def check(directory, max_glibc=(2, 36)):
    directory = Path(directory).resolve()
    env = dict(os.environ, LD_LIBRARY_PATH=str(directory / "usr/lib"))
    checked = 0
    for path in directory.rglob("*"):
        if path.is_symlink() or not path.is_file():
            continue
        with path.open("rb") as stream:
            if stream.read(4) != b"\x7fELF":
                continue
        versions = subprocess.check_output(["readelf", "--version-info", str(path)], text=True)
        too_new = sorted(version for version in glibc_requirements(versions) if version > max_glibc)
        if too_new:
            raise RuntimeError(f"{path.name} requires glibc newer than {max_glibc}: {too_new}")
        linkage = subprocess.run(["ldd", str(path)], env=env, text=True,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
        if "not found" in linkage.stdout or linkage.returncode:
            raise RuntimeError(f"Unresolved dependencies for {path}:\n{linkage.stdout}")
        checked += 1
    if not checked:
        raise RuntimeError(f"No ELF files found in {directory}")
    baseline = ".".join(map(str, max_glibc))
    print(f"Checked {checked} ELF files: glibc <= {baseline} and no unresolved dependencies")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--max-glibc", choices=("2.36", "2.41"), default="2.36")
    args = parser.parse_args()
    check(args.directory, tuple(map(int, args.max_glibc.split("."))))
