#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check Qt receiver startup against a local RSCI control listener.

Run with python3 DreamTests/startup_rci.py /path/to/dream_rx.
No SDR, external receiver or broadcast signal is required.
"""
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time


def check(executable, extra, expected_khz):
    with tempfile.TemporaryDirectory() as tmp, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind(("127.0.0.1", 0))
        sock.settimeout(0.2)
        Path(tmp, "dream_rx.ini").write_text(
            "[Receiver]\nmode=0\nfrequency=9470\nsnddevout=-\n"
            "[Hamlib]\nhamlib-model=0\n[FrontEnd]\ntunerfreqoffset=12\n")
        env = dict(os.environ, HOME=tmp, QT_QPA_PLATFORM="offscreen",
                   SOAPY_SDR_ROOT=tmp, SOAPY_SDR_PLUGIN_PATH=tmp, JACK_NO_START_SERVER="1")
        if hasattr(os, "geteuid") and os.geteuid() == 0:
            env["QTWEBENGINE_DISABLE_SANDBOX"] = "1"  # Chromium does not run as root with it
        args = [executable, "--rsiin", "127.0.0.1:0",
                "--rciout", f"127.0.0.1:{sock.getsockname()[1]}", *extra]
        packets = []
        with subprocess.Popen(args, cwd=tmp, env=env, stdin=subprocess.DEVNULL,
                              stdout=subprocess.DEVNULL) as proc:
            try:
                deadline = time.monotonic() + 10
                while time.monotonic() < deadline and proc.poll() is None:
                    try:
                        packets.append(sock.recv(4096))
                    except socket.timeout:
                        if any(b"cdmo" in pkt for pkt in packets):
                            break
            finally:
                proc.terminate()
                try:
                    proc.wait(3)
                except subprocess.TimeoutExpired:
                    proc.kill()
        if not any(b"cdmo" in pkt for pkt in packets):
            raise AssertionError("No RSCI startup mode command received")
        frequencies = [int.from_bytes(pkt.split(b"cfre", 1)[1][4:8], "big")
                       for pkt in packets if b"cfre" in pkt]
        if frequencies != [1000 * expected_khz]:
            raise AssertionError(f"Expected {expected_khz} kHz once, received {frequencies} Hz")
        print(f"RSCI startup OK at {expected_khz} kHz")


if __name__ == "__main__":
    dream_rx = str(Path(sys.argv[1]).resolve())
    check(dream_rx, [], 9470)
    check(dream_rx, ["-r", "15200"], 15200)
