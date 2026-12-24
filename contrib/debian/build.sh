#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "$0")/../.." && pwd)"
cd "$ROOT"
. /etc/os-release
if [ "$ID" != debian ] || [[ "$VERSION_ID" != 12 && "$VERSION_ID" != 13 ]] || [ "$(uname -m)" != x86_64 ]; then
    echo 'Debian AppImages must be built on Debian 12 or 13 x86_64.' >&2
    exit 1
fi
mkdir -p "$HOME" "release/debian$VERSION_ID"
JOBS="${BUILD_JOBS:-4}"
make -C depends -j"$JOBS" HOST=x86_64-linux-gnu NO_QT=1 ALLOW_HOST_PACKAGES=1 install
bash ./autogen.sh

QT_ROOT="$ROOT/release/debian$VERSION_ID/qt"
bash contrib/install-release-qt.sh linux "$QT_ROOT"
QT_PREFIX="$QT_ROOT/6.12.1/gcc_64"
export PATH="$QT_PREFIX/bin:$PATH"
export LD_LIBRARY_PATH="$QT_PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

ALIAS_DIR="$ROOT/release/debian$VERSION_ID/qt-tools"
mkdir -p "$ALIAS_DIR"
for tool in moc uic rcc; do
    target="$(qtpaths6 --query QT_HOST_LIBEXECS)/$tool"
    test -x "$target"
    ln -sf "$target" "$ALIAS_DIR/$tool"
    ln -sf "$target" "$ALIAS_DIR/$tool-qt6"
done
export MOC="$ALIAS_DIR/moc" UIC="$ALIAS_DIR/uic" RCC="$ALIAS_DIR/rcc"
export PATH="$ALIAS_DIR:$PATH"
DEPENDS_PREFIX="$ROOT/depends/x86_64-linux-gnu"
export CPPFLAGS="-I$DEPENDS_PREFIX/include -I$DEPENDS_PREFIX/include/db4"
export LDFLAGS="-L$DEPENDS_PREFIX/lib -L$(qtpaths6 --query QT_INSTALL_PLUGINS)/platforms"
export PKG_CONFIG_PATH="$DEPENDS_PREFIX/lib/pkgconfig:$DEPENDS_PREFIX/share/pkgconfig:$QT_PREFIX/lib/pkgconfig"
export BDB_CFLAGS="-I$DEPENDS_PREFIX/include/db4"
export BDB_LIBS="-L$DEPENDS_PREFIX/lib -ldb_cxx-4.8"
export LIBCAP_LIBS=-lcap
CONFIG_SITE="$DEPENDS_PREFIX/share/config.site" ./configure \
    --enable-scrypt-sse2 --disable-bench --disable-tests \
    --disable-dependency-tracking --disable-werror --with-gui=qt6 --with-qrencode \
    --with-qt-bindir="$ALIAS_DIR" --prefix="$DEPENDS_PREFIX" \
    --bindir="$ROOT/release/bin" --libdir="$ROOT/release/lib"
make -j"$JOBS" V=1
bash contrib/debian/package.sh
