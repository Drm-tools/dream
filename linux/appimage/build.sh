#!/bin/bash
# Make an AppImage of Dream: linux/appimage/build.sh [version]
#
# It runs on any glibc not older than the one of the build system, so build on an old
# distribution (the workflow uses Ubuntu 22.04). The packages to install are in
# .github/workflows/build_appimage.yaml. The result is in artifacts/.
set -euo pipefail

SRC="$(cd "$(dirname "$0")/../.." && pwd)"
HERE="$SRC/linux/appimage"
VERSION="${1:-$(git -C "$SRC" rev-parse --short HEAD)}"
VERSION="${VERSION//\//-}"
ARCH="$(uname -m)"
BUILD="${BUILD_DIR:-$SRC/build-appimage}"
APPDIR="$BUILD/AppDir"
TOOLS="$BUILD/tools"
OUT="$SRC/artifacts"
LIBDIR="/usr/lib/$(gcc -dumpmachine)"

# Fixed versions, so that a new release of a tool cannot change or break the build
LINUXDEPLOY=1-alpha-20251107-1
PLUGIN_QT=1-alpha-20250213-1
RUNTIME=20251108
case "$ARCH" in
    x86_64)
        LINUXDEPLOY_SHA=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
        PLUGIN_QT_SHA=15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724
        RUNTIME_SHA=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d ;;
    aarch64)
        LINUXDEPLOY_SHA=620095110d693282b8ebeb244a95b5e911cf8f65f76c88b4b47d16ae6346fcff
        PLUGIN_QT_SHA=bf1c24aff6d749b5cf423afad6f15abd4440f81dec1aab95706b25f6667cdcf1
        RUNTIME_SHA=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444 ;;
    *) echo "No AppImage tools for $ARCH" >&2; exit 1 ;;
esac

fetch() { # file sha256 url
    [ -f "$TOOLS/$1" ] || curl --fail --location --retry 3 --silent --show-error -o "$TOOLS/$1" "$3"
    echo "$2  $TOOLS/$1" | sha256sum --check --quiet
    chmod +x "$TOOLS/$1"
}

mkdir -p "$TOOLS" "$OUT"
rm -rf "$APPDIR"
GH=https://github.com
fetch linuxdeploy "$LINUXDEPLOY_SHA" "$GH/linuxdeploy/linuxdeploy/releases/download/$LINUXDEPLOY/linuxdeploy-$ARCH.AppImage"
fetch linuxdeploy-plugin-qt "$PLUGIN_QT_SHA" "$GH/linuxdeploy/linuxdeploy-plugin-qt/releases/download/$PLUGIN_QT/linuxdeploy-plugin-qt-$ARCH.AppImage"
fetch runtime "$RUNTIME_SHA" "$GH/AppImage/type2-runtime/releases/download/$RUNTIME/runtime-$ARCH"

# Qt 5 first, as in debian/rules
export PATH="/usr/lib/qt5/bin:$TOOLS:$PATH"
export QMAKE=/usr/lib/qt5/bin/qmake
export APPIMAGE_EXTRACT_AND_RUN=1 # no FUSE in a container

cd "$BUILD"
"$QMAKE" CONFIG+=vendored-fdk "$SRC/dream.pro"
make -j"$(nproc)"
make install INSTALL_ROOT="$APPDIR"

install -Dm644 "$SRC/COPYING" "$APPDIR/usr/share/doc/dream/COPYING"
install -Dm644 "$SRC/libs/fdk-aac/NOTICE" "$APPDIR/usr/share/doc/dream/NOTICE.fdk-aac"

# Libraries loaded with dlopen, which linuxdeploy cannot see.
# The SDR drivers; "audio" is left out, it lists every sound card as an SDR.
MODULES="$APPDIR$LIBDIR/SoapySDR/modules0.8"
mkdir -p "$MODULES"
cp "$LIBDIR"/SoapySDR/modules0.8/*.so "$MODULES/"
rm -f "$MODULES/libaudioSupport.so"
# The crypto modules of NSS: the website viewer has no https without them
mkdir -p "$APPDIR/usr/lib"
for lib in libsoftokn3 libfreebl3 libfreeblpriv3 libnssckbi; do
    for dir in "$LIBDIR/nss" "$LIBDIR"; do
        if [ -f "$dir/$lib.so" ]; then cp -L "$dir/$lib.so" "$APPDIR/usr/lib/"; break; fi
    done
    [ -f "$APPDIR/usr/lib/$lib.so" ] || { echo "$lib.so not found" >&2; exit 1; }
done
# linuxdeploy leaves these to the distribution. See AppRun.
for lib in libjack.so.0 libusb-1.0.so.0; do
    install -Dm644 "$LIBDIR/$lib" "$APPDIR/usr/fallback/$lib/$lib"
done

DEPS=()
for dir in "$MODULES" "$APPDIR/usr/lib" "$APPDIR"/usr/fallback/*/; do
    DEPS+=(--deploy-deps-only "${dir%/}")
done

export LDAI_OUTPUT="$OUT/Dream-$VERSION-$ARCH.AppImage"
export LDAI_RUNTIME_FILE="$TOOLS/runtime"
linuxdeploy --appdir "$APPDIR" \
    --executable "$APPDIR/usr/bin/dream" \
    --custom-apprun "$HERE/AppRun" \
    --desktop-file "$HERE/dream.desktop" \
    --icon-file "$SRC/src/GUI-QT/res/MainIcon.svg" --icon-filename dream \
    "${DEPS[@]}" --plugin qt --output appimage

ls -lh "$LDAI_OUTPUT"
