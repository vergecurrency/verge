#!/usr/bin/env bash
set -euo pipefail

# Read the same pins used by depends, which verifies these release archives.
repo="$(cd -- "$(dirname -- "$0")/.." && pwd)"
prefix="$1"
mkdir -p "$prefix"
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT

fetch() {
    local package="$1" version="$2" archive="$3" url="$4" digest
    digest="$(sed -n 's/^\$(package)_sha256_hash=//p' "$repo/depends/packages/$package.mk")"
    curl --fail --location --retry 3 --connect-timeout 20 --max-time 300 "$url" -o "$work/$archive"
    echo "$digest  $work/$archive" | shasum -a 256 -c -
    mkdir "$work/$package"
    tar -xzf "$work/$archive" -C "$work/$package" --strip-components 1
    cd "$work/$package"
    echo "Building $package $version"
}

version="$(sed -n 's/^\$(package)_version=//p' "$repo/depends/packages/openssl.mk")"
archive="openssl-$version.tar.gz"
fetch openssl "$version" "$archive" "https://github.com/openssl/openssl/releases/download/openssl-$version/$archive"
./Configure --prefix="$prefix/openssl" --libdir=lib no-tests
make -j4
make install_sw

version="$(sed -n 's/^\$(package)_version=//p' "$repo/depends/packages/boost.mk")"
archive="boost_${version//./_}.tar.gz"
fetch boost "$version" "$archive" "https://archives.boost.io/release/$version/source/$archive"
./bootstrap.sh --with-libraries=chrono,filesystem,program_options,thread
./b2 -j4 --layout=system variant=release link=shared threading=multi --prefix="$prefix/boost" install

version="$(sed -n 's/^\$(package)_version=//p' "$repo/depends/packages/zlib.mk")"
archive="zlib-$version.tar.gz"
fetch zlib "$version" "$archive" "https://github.com/madler/zlib/releases/download/v$version/$archive"
./configure --static --prefix="$prefix/zlib"
make -j4
make install
