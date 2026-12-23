#!/bin/bash
# Check that an AppImage starts on this system: linux/appimage/test.sh Dream-*.AppImage
# Needs xvfb-run and ps.
set -uo pipefail
APP="$(readlink -f "$1")"
export APPIMAGE_EXTRACT_AND_RUN=1 # no FUSE in a container
cd "$(mktemp -d)"                 # Dream writes its settings to the current directory
if [ "$(id -u)" = 0 ]; then
    export QTWEBENGINE_DISABLE_SANDBOX=1 # Chromium refuses to run as root with it
fi

fail() { echo "FAILED: $*" >&2; [ -f log ] && tail -50 log >&2; exit 1; }

# finds all the libraries that are missing
"$APP" -n --help > log 2>&1
grep -q "Recognized options" log || fail "does not start"
grep -q -- "--sdr-tx" log || fail "built without SDR TX"

# The website viewer starts its processes when the main window is made
timeout 120 xvfb-run -a "$APP" > log 2>&1 &
pid=$!
for _ in $(seq 100); do
    kill -0 $pid 2>/dev/null || fail "the main window ended"
    if ps -eo args | grep -q "[Q]tWebEngineProcess --type"; then
        sleep 10
        kill -0 $pid 2>/dev/null || fail "ended after the website viewer started"
        kill $pid
        echo "OK"
        exit 0
    fi
    sleep 1
done
fail "no main window after 100 s"
