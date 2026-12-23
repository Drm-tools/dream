#!/bin/sh
# Build an ad hoc signed app for local testing from the CMake GUI build.
set -eu

if [ "$#" -lt 1 ]; then
    echo "Usage: $0 BUILD_DIR [macdeployqt options ...]" >&2
    exit 2
fi

root=$(cd "$(dirname "$0")/.." && pwd)
build=$(cd "$1" && pwd)
shift
cache="$build/CMakeCache.txt"
if [ ! -x "$build/dream" ] || [ ! -f "$cache" ]; then
    echo "Expected a CMake build containing the dream executable in $build" >&2
    exit 1
fi

out=$(mktemp -d "$build/package.XXXXXX")
app="$out/Dream.app"
resources="$app/Contents/Resources"
mkdir -p "$app/Contents/MacOS" "$resources"
cp "$build/dream" "$app/Contents/MacOS/dream"
cp "$root/COPYING" "$resources/"
if grep -q '^ENABLE_VENDORED_FDK:BOOL=ON$' "$cache"; then
    cp "$root/libs/fdk-aac/NOTICE" "$resources/"
fi
qwt=$(sed -n 's/^QWT_SOURCE_DIR:PATH=//p' "$cache")
if [ -n "$qwt" ]; then
    cp "$qwt/COPYING" "$resources/Qwt-COPYING"
fi

plist="$app/Contents/Info.plist"
plutil -create xml1 "$plist"
plutil -insert CFBundleExecutable -string dream "$plist"
plutil -insert CFBundleName -string Dream "$plist"
plutil -insert CFBundleIdentifier -string org.drm-tools.dream.localtest "$plist"
plutil -insert CFBundlePackageType -string APPL "$plist"
plutil -insert CFBundleVersion -string 1 "$plist"
plutil -insert NSHighResolutionCapable -bool YES "$plist"
plutil -insert NSMicrophoneUsageDescription -string \
    "Dream uses audio input to decode radio signals or feed the DRM transmitter." "$plist"
plutil -lint "$plist"

macdeployqt "$app" "$@"
codesign --force --deep --sign - --timestamp=none "$app"
codesign --verify --deep --strict "$app"
ditto -c -k --keepParent "$app" "$out/Dream.zip"
echo "Created $app and $out/Dream.zip"
