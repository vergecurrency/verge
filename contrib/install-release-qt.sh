#!/usr/bin/env bash
set -euo pipefail

platform="$1"
root="$2"
# Qt Positioning's NMEA plugin links Qt Serial Port on both platforms.
modules=(qtwebchannel qtpositioning qt5compat qtserialport)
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
"$python" -m aqt --config "$(dirname -- "$0")/release-qt.ini" \
    install-qt "$platform" desktop "$qt_version" "$arch" \
    --outputdir "$root" -m "qtwebengine@$webengine_version" "${modules[@]}"

prefix="$root/$qt_version/$target"
test -x "$prefix/bin/qmake"
if [ "$platform" = linux ]; then
    test -x "$prefix/bin/qmake6"
    test -x "$prefix/bin/qtpaths6"
    test -x "$prefix/libexec/QtWebEngineProcess"
    test -e "$prefix/lib/libQt6SerialPort.so.6"
else
    test -f "$prefix/lib/QtSerialPort.framework/Versions/A/QtSerialPort"
fi
test "$(PKG_CONFIG_PATH="$prefix/lib/pkgconfig" pkg-config --modversion Qt6WebEngineWidgets)" = "$webengine_version"
