Linux Build Instructions (Ubuntu 24.04)
=======================================

CI and releases share the [Ubuntu workflow](../.github/workflows/build-ubuntu.yml)
for AppImages and walletless checks on Ubuntu 24.04 and 26.04.

Debian 12 And 13 AppImages (x86_64)
---------------------------------

CI and releases also use the [Debian workflow](../.github/workflows/build-debian.yml).
Separate matrix jobs compile inside Debian 12 and Debian 13 containers on
`ubuntu-26.04` runners. Each has its own dependency cache and glibc baseline
(2.36 for Debian 12, 2.41 for Debian 13), independent of the Ubuntu host.
Core uses the repository's pinned, patched OpenSSL dependency for PQ operations;
users do not need to replace Debian's system OpenSSL.

The `verge-debian12` and `verge-debian13` artifacts each contain the Qt wallet,
daemon, CLI and transaction utility as `*-debian12-x86_64.AppImage` or
`*-debian13-x86_64.AppImage` files, plus a separately named ZIP and SHA256 manifest.
The release workflow attaches both ZIPs and checksum manifests alongside the
existing platform assets. Packaging checks the ELF library requirements, then
starts the packaged daemon and Qt wallet with isolated regtest data and generates
a PQ receiving address. Debian 12 packages are tested on both Debian 12 and 13;
Debian 13 packages are tested on Debian 13, not claimed to run on Debian 12.
This does not imply Debian 11 or ARM support.
The GUI requires a normal Linux desktop's X11/OpenGL, audio and font libraries; Qt,
WebEngine and application-specific libraries are included in the AppImage.

To reproduce on an x86_64 Linux Docker host, from a clean checkout:

```shell
docker build --target builder -t verge-debian12-builder contrib/debian
docker run --rm --user "$(id -u):$(id -g)" \
  -e HOME=/tmp/verge-build-home -v "$PWD:/workspace" -w /workspace \
  verge-debian12-builder bash contrib/debian/build.sh
```

For a Debian 13 build, add `--build-arg DEBIAN_VERSION=13` to `docker build`
and use a separate image tag, checkout and dependency cache.

Make an AppImage executable before launching it. If FUSE is unavailable,
`APPIMAGE_EXTRACT_AND_RUN=1 ./Verge-Qt-debian12-x86_64.AppImage` runs without FUSE.
The wallet's WebEngine sandbox remains enabled in normal use; only the isolated
container smoke test disables it.

Prerequisites
-------------

Install required packages:

```shell
sudo apt-get update
sudo apt-get install -y \
  build-essential xutils-dev libtool gperf autotools-dev automake pkg-config \
  bsdmainutils libattr1-dev make automake bison byacc cmake curl \
  g++-multilib binutils-gold python3 python3-setuptools gyp ccache ninja-build flex nodejs \
  libgl1-mesa-dev libegl1-mesa-dev libopengl-dev
```

Build (default Qt build)
------------------------

```shell
cd depends
make -j4 HOST=x86_64-linux-gnu
cd ..

./autogen.sh

CONFIG_SITE="$PWD/depends/x86_64-linux-gnu/share/config.site" \
./configure --enable-scrypt-sse2 --disable-bench --disable-tests \
  --disable-dependency-tracking --disable-werror \
  --prefix="$PWD/depends/x86_64-linux-gnu" \
  --bindir="$PWD/release/bin" \
  --libdir="$PWD/release/lib"

make -j4
```

Optional strip:

```shell
cd src && strip verged verge-cli verge-tx
cd ../qt && strip verge-qt
```

Build Without Qt WebEngine (faster)
-----------------------------------

This is the no-WebEngine / no-QtDeclarative path used by `ubuntu24-noswap`.

```shell
cd depends
make -j4 HOST=x86_64-linux-gnu QT_SKIP_WEBENGINE=1 QT_SKIP_QTDECLARATIVE=1
cd ..

./autogen.sh

CONFIG_SITE="$PWD/depends/x86_64-linux-gnu/share/config.site" \
./configure --enable-scrypt-sse2 --disable-bench --disable-tests \
  --disable-dependency-tracking --disable-werror \
  --prefix="$PWD/depends/x86_64-linux-gnu" \
  --bindir="$PWD/release/bin" \
  --libdir="$PWD/release/lib"

make -j4
```
