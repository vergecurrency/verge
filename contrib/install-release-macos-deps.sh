#!/usr/bin/env bash
set -euo pipefail

# Read the same pins used by depends, which verifies these release archives.
repo="$(cd -- "$(dirname -- "$0")/.." && pwd)"
prefix="$1"
mkdir -p "$prefix"
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT

fetch() {
    local package="$1" version="$2" archive="$3" url="$4" digest="${5:-}"
    if [ -z "$digest" ]; then
        digest="$(sed -n 's/^\$(package)_sha256_hash=//p' "$repo/depends/packages/$package.mk")"
    fi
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

# Intel Homebrew builds these dependencies (and CMake itself) from source.
# Use the runner's CMake and keep the installed tools and libraries together.
if [ "$(uname -m)" != x86_64 ]; then
    exit 0
fi

intel="$prefix/intel"
version="$(sed -n 's/^\$(package)_version=//p' "$repo/depends/packages/libevent.mk")"
archive="libevent-$version.tar.gz"
fetch libevent "$version" "$archive" "https://github.com/libevent/libevent/releases/download/release-$version/$archive"
CPPFLAGS="-I$prefix/openssl/include" LDFLAGS="-L$prefix/openssl/lib" \
    PKG_CONFIG_PATH="$prefix/openssl/lib/pkgconfig" \
    ./configure --prefix="$intel" --disable-debug-mode --disable-libevent-regress --disable-samples
make -j4
make install

# Match the Protobuf and Abseil releases used by the macOS 26 build.
build_cmake() {
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=17 \
        -DCMAKE_INSTALL_PREFIX="$intel" -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_INSTALL_NAME_DIR="$intel/lib" -DBUILD_SHARED_LIBS=ON "$@"
    cmake --build build --parallel 4
    cmake --install build
}

version=20260817.0
fetch abseil "$version" "abseil-$version.tar.gz" \
    "https://github.com/abseil/abseil-cpp/archive/refs/tags/$version.tar.gz" \
    f7e05179df39c45434cad433f5783840bb3788ef322976f9138bc6b72b3a107d
build_cmake -DABSL_ENABLE_INSTALL=ON -DABSL_PROPAGATE_CXX_STD=ON \
    -DCMAKE_SHARED_LINKER_FLAGS=-Wl,-dead_strip_dylibs

version=37.0
archive="protobuf-$version.tar.gz"
fetch protobuf "$version" "$archive" \
    "https://github.com/protocolbuffers/protobuf/releases/download/v$version/$archive" \
    d754516f16e6b7ebe8a7bb7584e58660732cfff9e26a06d559153d72ed52467d
build_cmake -Dabsl_DIR="$intel/lib/cmake/absl" -DZLIB_ROOT="$prefix/zlib" \
    -Dprotobuf_BUILD_SHARED_LIBS=ON -Dprotobuf_BUILD_TESTS=OFF \
    -Dprotobuf_LOCAL_DEPENDENCIES_ONLY=ON

# The upstream universal binary avoids pulling CMake back in through Homebrew.
version=4.14.4
archive="ccache-$version-darwin.tar.gz"
fetch ccache "$version" "$archive" \
    "https://github.com/ccache/ccache/releases/download/v$version/$archive" \
    de1429cbcd37d761c5b01153aa99f6f7df7b9a6796d0bd6661bea72782954c72
install -m 755 ccache "$intel/bin/ccache"
