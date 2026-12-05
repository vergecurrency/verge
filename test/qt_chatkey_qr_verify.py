#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying file COPYING.

"""Independently scan every generated chatkey QR/GIF frame with ZXing-C++."""

import json
from pathlib import Path
import sys

from PIL import Image
import zxingcpp


def check_qr(image, expected, description):
    result = zxingcpp.read_barcode(image.convert("RGB"))
    if result is None or not result.valid or result.text != expected:
        raise AssertionError("{}: QR frame did not decode to its complete UR payload".format(description))


def verify(directory):
    manifest = json.loads((directory / "manifest.json").read_text(encoding="utf-8"))
    frames = manifest["frames"]
    if not 2 <= len(frames) <= 128:
        raise AssertionError("Missing or unbounded animated QR coverage")
    count = 0
    filename = directory / "chatkey-v.gif"
    with Image.open(filename) as gif:
        if not gif.is_animated or gif.n_frames != len(frames) or gif.info.get("loop") != 0:
            raise AssertionError("{}: incomplete or non-looping animation".format(filename))
        dimensions = gif.size
        for index, payload in enumerate(frames):
            gif.seek(index)
            if gif.size != dimensions or gif.info.get("duration") != manifest["interval_ms"]:
                raise AssertionError("{}: inconsistent frame geometry/timing".format(filename))
            check_qr(gif, payload, "{} frame {}".format(filename, index))
            count += 1
    for scale in (3, 4):
        for index, payload in enumerate(frames):
            png = directory / "v-{}-{}.png".format(scale, index)
            with Image.open(png) as image:
                check_qr(image, payload, str(png))
                count += 1
    print("PASS: {} independently decoded V-marked QR frames, including the full animated GIF".format(count))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: qt_chatkey_qr_verify.py <Qt-generated chatkey-qr directory>")
    verify(Path(sys.argv[1]))
