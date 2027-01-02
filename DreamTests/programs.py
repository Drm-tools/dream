#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check that dream_rx and dream_tx are separate programs which fit together.

Run with python3 DreamTests/programs.py [--audio] /path/to/dream_rx /path/to/dream_tx.
With --audio a tone goes through the transmitter and the receiver. This needs a
build with an AAC encoder and libsndfile. No sound card or radio is required.
"""
import array
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import wave

RATE = 48000
TONE = 1000


def environment(tmp):
    return dict(os.environ, HOME=tmp, QT_QPA_PLATFORM="offscreen", JACK_NO_START_SERVER="1",
                SOAPY_SDR_ROOT=tmp, SOAPY_SDR_PLUGIN_PATH=tmp)


def run(program, *args):
    with tempfile.TemporaryDirectory() as tmp:
        done = subprocess.run([program, "-n", *args], cwd=tmp, env=environment(tmp), timeout=20,
                              stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                              stderr=subprocess.PIPE, text=True, errors="replace")
    return done.returncode, done.stderr


def options(program):
    status, text = run(program, "--help")
    assert status == 0 and text.startswith("Usage: "), f"{program} --help: {status}, {text}"
    return {option for line in re.findall(r"^  (-.{28})", text, re.M)
            for option in re.findall(r"(?<!\S)--?[\w?-]+", line)}


def check_options(rx, tx):
    of_rx, of_tx = options(rx), options(tx)
    shared = {"-n", "--console", "-h", "-?", "--help", "-R", "--samplerate", "--audsrate",
              "--sigsrate", "-I", "--snddevin", "-O", "--snddevout"}
    assert of_rx & of_tx == shared, f"Options of both programs: {sorted(of_rx & of_tx)}"
    assert "--rsiin" in of_rx and "--mdiin" in of_tx
    # Refused by name: not taken for an unknown option, and not ignored.
    # Only --mdiout, which neither program implements, is accepted by both.
    for program, other, wrong in ((rx, "dream_tx", of_tx - of_rx - {"--mdiout"} | {"-t"}),
                                  (tx, "dream_rx", of_rx - of_tx)):
        for option in sorted(wrong):
            status, text = run(program, option, "1")
            assert status == 1 and f"'{option}' is an option of the" in text and other in text, \
                f"{program} {option}: {status}, {text}"
    status, text = run(tx, "music.wav")
    assert status == 1 and "'-I'" in text, f"{tx} music.wav: {status}, {text}"
    # Scripts made for "dream -t" need only the new name
    status, text = run(tx, "-t", "--help")
    assert status == 0 and text.startswith("Usage: ")
    print("Options OK")


def level(samples, frequency):
    step = 2 * math.pi * frequency / RATE
    re_, im = (sum(s * f(step * i) for i, s in enumerate(samples)) for f in (math.cos, math.sin))
    return 2 * math.hypot(re_, im) / len(samples)


def check_audio(rx, tx):
    with tempfile.TemporaryDirectory() as tmp:
        env = environment(tmp)
        Path(tmp, "dream_tx.ini").write_text("[Transmitter]\naudiofileloop=0\n")
        with wave.open(str(Path(tmp, "tone.wav")), "wb") as file:
            file.setparams((1, 2, RATE, 0, "NONE", ""))
            file.writeframes(array.array("h", (int(8000 * math.sin(2 * math.pi * TONE * i / RATE))
                                               for i in range(12 * RATE))).tobytes())
        signal = subprocess.run([tx, "-n", "-I", "tone.wav", "-O", "-"], cwd=tmp, env=env, timeout=120,
                                stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, check=True).stdout
        assert len(signal) >= 12 * RATE * 4, f"Only {len(signal)} bytes transmitted"
        with wave.open(str(Path(tmp, "signal.wav")), "wb") as file:
            file.setparams((2, 2, RATE, 0, "NONE", ""))
            file.writeframes(signal)
        # The receiver does not end with its input: stop it here
        with subprocess.Popen([rx, "-n", "-f", "signal.wav", "-O", "-"], cwd=tmp, env=env,
                              stdin=subprocess.DEVNULL, stdout=subprocess.PIPE) as proc:
            try:
                for _ in range(20):
                    data = proc.stdout.read(RATE * 4 // 2)  # 0.5 s, stereo
                    assert data, "The receiver ended without audio"
                    left = array.array("h", data[:len(data) // 4 * 4])[::2]
                    if level(left, TONE) > 3000:
                        assert level(left, 1.5 * TONE) < 400, "The tone is distorted"
                        break
                else:
                    raise AssertionError("No tone in 10 s of received audio")
            finally:
                proc.kill()
    print("Transmitter to receiver OK")


if __name__ == "__main__":
    programs = [str(Path(arg).resolve()) for arg in sys.argv[1:] if arg != "--audio"]
    check_options(*programs)
    if "--audio" in sys.argv:
        check_audio(*programs)
