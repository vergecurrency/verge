#!/usr/bin/env bash
set -euo pipefail

platform="$1"
root="$2"
case "$platform" in
    linux) arch=linux_gcc_64; target=gcc_64 ;;
    mac) arch=clang_64; target=macos ;;
    *) echo "Unsupported Qt release platform $platform" >&2; exit 1 ;;
esac

qt_version=6.12.1
webengine_version=6.140.1
# This aqt revision can select a specific standalone Qt WebEngine release.
python3 -m venv "$root/installer"
python="$root/installer/bin/python"
"$python" -m pip install 'aqtinstall @ git+https://github.com/miurahr/aqtinstall.git@4c759852b1108cc801d8e24979136b895b5155d4'
"$python" -m aqt install-qt "$platform" desktop "$qt_version" "$arch" \
    --outputdir "$root" -m "qtwebengine@$webengine_version" qtwebchannel qtpositioning qt5compat

prefix="$root/$qt_version/$target"
test -x "$prefix/bin/qmake"
if [ "$platform" = linux ]; then
    test -x "$prefix/bin/qmake6"
    test -x "$prefix/bin/qtpaths6"
    test -x "$prefix/libexec/QtWebEngineProcess"
fi
test "$(PKG_CONFIG_PATH="$prefix/lib/pkgconfig" pkg-config --modversion Qt6WebEngineWidgets)" = "$webengine_version"
