#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd -- "$(dirname -- "$0")/../.." && pwd)"
. /etc/os-release
case "$ID:$VERSION_ID" in
    debian:12) MAX_GLIBC=2.36 ;;
    debian:13) MAX_GLIBC=2.41 ;;
    *) echo 'Unsupported Debian build baseline' >&2; exit 1 ;;
esac
DISTRO="debian$VERSION_ID"
OUT="$ROOT/release/$DISTRO"
WORK="$(mktemp -d "$OUT/package.XXXXXX")"
trap 'rm -rf -- "$WORK"' EXIT
cd "$WORK"

download_tool() {
    local name="$1" version="$2" digest="$3"
    curl --fail --location --retry 5 --connect-timeout 30 --max-time 600 \
        "https://github.com/linuxdeploy/$name/releases/download/$version/$name-x86_64.AppImage" \
        --output "$name.AppImage"
    echo "$digest  $name.AppImage" | sha256sum --check --status
    chmod +x "$name.AppImage"
    "./$name.AppImage" --appimage-extract >/dev/null
    mv squashfs-root "$name"
    # linuxdeploy otherwise discovers the unextracted plugin beside itself and needs FUSE.
    rm -f "$name.AppImage"
}
download_tool linuxdeploy 1-alpha-20251107-1 c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
download_tool linuxdeploy-plugin-qt 1-alpha-20250213-1 15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724
export PATH="$WORK/linuxdeploy-plugin-qt/usr/bin:$PATH"
export QMAKE="$(command -v qmake6)" ARCH=x86_64 VERSION="${GITHUB_SHA:-local}"
export LD_LIBRARY_PATH="$ROOT/src/univalue/.libs:$ROOT/depends/x86_64-linux-gnu/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
DEPLOY="$WORK/linuxdeploy/AppRun"
APPIMAGETOOL="$WORK/linuxdeploy/plugins/linuxdeploy-plugin-appimage/usr/bin/appimagetool"
cp "$ROOT/share/pixmaps/verge256.png" "$WORK/verge.png"
# Pin the type2-runtime asset (fedfad51, 2026-10-19), not the moving continuous URL.
curl --fail --location --retry 5 --connect-timeout 30 --max-time 300 \
    --header 'Accept: application/octet-stream' \
    https://api.github.com/repos/AppImage/type2-runtime/releases/assets/657374641 \
    --output "$WORK/runtime-x86_64"
echo "617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46  $WORK/runtime-x86_64" | sha256sum --check --status

for name in verge-qt verged verge-cli verge-tx; do
    case "$name" in
        verge-qt) binary="$ROOT/src/qt/.libs/verge-qt"; output=Verge-Qt ;;
        *) binary="$ROOT/src/.libs/$name"; output="$name" ;;
    esac
    test -f "$binary"
    strip "$binary"
    appdir="$WORK/$name.AppDir"
    mkdir -p "$appdir/usr/bin" "$appdir/usr/lib" "$appdir/usr/share/applications" "$appdir/usr/ssl"
    cat > "$appdir/usr/share/applications/$name.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=$output
Exec=$name
Icon=verge
Categories=Network;Finance;
Terminal=false
EOF
    args=(--appdir "$appdir" --executable "$binary"
          --desktop-file "$appdir/usr/share/applications/$name.desktop"
          --icon-file "$WORK/verge.png")
    if [ "$name" = verge-qt ]; then
        args+=(--plugin qt)
    fi
    "$DEPLOY" "${args[@]}"
    cp -a "$ROOT/src/univalue/.libs/"libunivalue.so* "$appdir/usr/lib/"
    cp /etc/ssl/certs/ca-certificates.crt "$appdir/usr/ssl/"
    cat > "$appdir/usr/ssl/openssl.cnf" <<'EOF'
openssl_conf = openssl_init
[openssl_init]
providers = provider_sect
[provider_sect]
default = default_sect
[default_sect]
activate = 1
EOF

    if [ "$name" = verge-qt ]; then
        # Qt's TLS backend uses OpenSSL 3. Core's PQ backend is statically linked from depends.
        system_ssl=/usr/lib/x86_64-linux-gnu
        cp -L "$system_ssl/libssl.so.3" "$system_ssl/libcrypto.so.3" "$appdir/usr/lib/"
        qt_plugins="$(qtpaths6 --query QT_INSTALL_PLUGINS)"
        qt_data="$(qtpaths6 --query QT_INSTALL_DATA)"
        qt_translations="$(qtpaths6 --query QT_INSTALL_TRANSLATIONS)"
        mkdir -p "$appdir/usr/plugins/tls" "$appdir/usr/resources" "$appdir/usr/translations"
        cp "$qt_plugins/tls/libqopensslbackend.so" "$appdir/usr/plugins/tls/"
        install -m755 "$(qtpaths6 --query QT_INSTALL_LIBEXECS)/QtWebEngineProcess" "$appdir/usr/bin/QtWebEngineProcess"
        cp "$qt_data/resources/qtwebengine_resources"*.pak "$appdir/usr/resources/"
        for resource in icudtl.dat v8_context_snapshot.bin qtwebengine_devtools_resources.pak; do
            if [ -f "$qt_data/resources/$resource" ]; then
                cp "$qt_data/resources/$resource" "$appdir/usr/resources/"
            fi
        done
        cp -a "$qt_translations/qtwebengine_locales" "$appdir/usr/translations/"
        # NSS loads these modules dynamically, so ldd of WebEngine does not list them.
        nss_args=()
        for library in libsoftokn3.so libfreebl3.so libfreeblpriv3.so libnssckbi.so libnssdbm3.so; do
            nss_args+=(--library "$system_ssl/$library")
        done
        # Also deploy the helper's dependencies, not just the main executable's.
        "$DEPLOY" --appdir "$appdir" --executable "$appdir/usr/bin/QtWebEngineProcess" \
            --library "$appdir/usr/plugins/tls/libqopensslbackend.so" "${nss_args[@]}"
        cat > "$appdir/usr/bin/qt.conf" <<'EOF'
[Paths]
Prefix=..
Plugins=plugins
Libraries=lib
LibraryExecutables=bin
Data=.
Translations=translations
EOF
        for required in libQt6Core.so.6 libQt6Gui.so.6 libQt6Network.so.6 libQt6Widgets.so.6 libQt6WebEngineCore.so.6 libQt6WebEngineWidgets.so.6; do
            test -e "$appdir/usr/lib/$required"
        done
        test -f "$appdir/usr/plugins/platforms/libqxcb.so"
    fi
    # Replace linuxdeploy's launcher without following its AppRun symlink.
    rm -f "$appdir/AppRun"
    install -m755 "$ROOT/contrib/debian/AppRun" "$appdir/AppRun"
    python3 "$ROOT/contrib/debian/check_elf.py" "$appdir" --max-glibc "$MAX_GLIBC"
    "$APPIMAGETOOL" --runtime-file "$WORK/runtime-x86_64" \
        "$appdir" "$OUT/$output-$DISTRO-x86_64.AppImage"
done
cd "$OUT"
zip -j "verge-$DISTRO-appimages.zip" ./*-"$DISTRO"-x86_64.AppImage
sha256sum ./*-"$DISTRO"-x86_64.AppImage "verge-$DISTRO-appimages.zip" > "verge-$DISTRO-SHA256SUMS"
