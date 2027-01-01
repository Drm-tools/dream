#!/bin/sh
# Build ad hoc signed receiver and transmitter apps for local testing from the CMake GUI build.
set -eu

if [ "$#" -lt 1 ]; then
    echo "Usage: $0 BUILD_DIR [macdeployqt options ...]" >&2
    exit 2
fi

root=$(cd "$(dirname "$0")/.." && pwd)
build=$(cd "$1" && pwd)
shift
cache="$build/CMakeCache.txt"
if [ ! -x "$build/dream_rx" ] || [ ! -x "$build/dream_tx" ] || [ ! -f "$cache" ]; then
    echo "Expected a CMake build containing dream_rx and dream_tx in $build" >&2
    exit 1
fi

out=$(mktemp -d "$build/package.XXXXXX")

# package PROGRAM NAME ID MICROPHONE_USAGE [macdeployqt options ...]
package() {
    program=$1 name=$2 id=$3 usage=$4
    shift 4
    app="$out/Dream/$program.app"
    resources="$app/Contents/Resources"
    mkdir -p "$app/Contents/MacOS" "$resources"
    cp "$build/$program" "$app/Contents/MacOS/$program"
    cp "$root/COPYING" "$resources/"
    if grep -q '^ENABLE_VENDORED_FDK:BOOL=ON$' "$cache"; then
        cp "$root/libs/fdk-aac/NOTICE" "$resources/"
    fi

    plist="$app/Contents/Info.plist"
    plutil -create xml1 "$plist"
    plutil -insert CFBundleExecutable -string "$program" "$plist"
    plutil -insert CFBundleName -string "$name" "$plist"
    plutil -insert CFBundleIdentifier -string "org.drm-tools.$id.localtest" "$plist"
    plutil -insert CFBundlePackageType -string APPL "$plist"
    plutil -insert CFBundleVersion -string 1 "$plist"
    plutil -insert NSHighResolutionCapable -bool YES "$plist"
    plutil -insert NSMicrophoneUsageDescription -string "$usage" "$plist"
    plutil -lint "$plist"

    macdeployqt "$app" "$@"
    codesign --force --deep --sign - --timestamp=none "$app"
    codesign --verify --deep --strict "$app"
    echo "Created $app"
}

package dream_rx "Dream Receiver" dream-rx "Dream uses audio input to decode radio signals." "$@"
package dream_tx "Dream Transmitter" dream-tx "Dream uses audio input to feed the DRM transmitter." "$@"
ditto -c -k --keepParent "$out/Dream" "$out/Dream.zip"
echo "Created $out/Dream.zip"
