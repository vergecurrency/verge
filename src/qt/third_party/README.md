# Chatkey QR Dependencies

These libraries are confined to Qt public-chatkey sharing. They do not change
keys, network messages, transactions, or consensus. No external executables or
runtime services are required.

## BC-UR

Source: https://github.com/BlockchainCommons/bc-ur
Revision: `4479fb81b2350ae8bafa042a5572b9c64c2c32ca`
License: BSD-2-Clause-Patent, with upstream per-file licensing exceptions:
MIT CBOR-lite, BSD-3-Clause CRC32, and public-domain xoshiro256.
See `bc-ur/LICENSE`, `bc-ur/NOTICE` and file headers.

Only encoding is linked into the wallet. The reference UR/fountain decoders are
linked into Qt tests, not exposed as a wallet scanning interface.

Local adaptations preserve the UR wire format:

- Explicit template types and pairs instead of C++17 deduction/bindings.
- Boost optional/variant in the test-only decoder for C++14 compatibility.
- An initialized integer instead of optional for encoder fragment length.
- Existing Verge `CSHA256` instead of an additional SHA implementation.
- Empty-buffer-safe pointers and unsigned integer shifts in utility functions.
- Explicit standard-library includes for the native Windows toolchain.

## cgif

Source: https://github.com/dloebl/cgif
Revision: `b68f18ac125085923cae83b458e019e89feebe25`
License: MIT. See `cgif/LICENSE`.

The unmodified palette encoder streams monochrome GIF frames through a Qt
`QSaveFile` callback. RGB quantization is not included.
