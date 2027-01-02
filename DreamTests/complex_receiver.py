# SPDX-License-Identifier: GPL-2.0-or-later
"""Offline regression checks for signed I/Q recording and FM startup."""
import array
import cmath
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import wave

RATE = 48000
DREAM = Path(sys.argv[1]).resolve()


def generate(path):
    # Two distinct tones, neither accompanied by its conjugate image.
    samples = array.array('h')
    for n in range(RATE // 10):
        phase = 2j * math.pi * n / RATE
        z = 8000 * cmath.exp(1300 * phase) + 4000 * cmath.exp(-2700 * phase)
        samples.extend((round(z.real), round(z.imag)))
    if sys.byteorder != 'little':
        samples.byteswap()
    with wave.open(str(path), 'wb') as out:
        out.setparams((2, 2, RATE, 0, 'NONE', ''))
        out.writeframes(samples.tobytes() * 100)


def capture(directory, channel, flip):
    path = directory / 'input.wav'
    generate(path)
    # Start directly in FM. Previously the first block wrote through an
    # unallocated vector even when no audio output device was selected.
    (directory / 'Dream.ini').write_text(
        '[Receiver]\nmode=1\n[AM Demodulation]\ndemodulation=4\nenablepll=0\nautofreqacq=0\n')
    env = dict(os.environ, JACK_NO_START_SERVER='1', PULSE_SERVER='unix:' + str(directory / 'offline'))
    cmd = [str(DREAM), '-n', '-I', str(path), '-O', '-', '-c', str(channel),
           '-p', str(flip), '--recordiq', '1']
    with subprocess.Popen(cmd, cwd=directory, env=env, stdout=subprocess.DEVNULL) as proc:
        try:
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline:
                if proc.poll() is not None:
                    raise RuntimeError(f'Dream exited early ({proc.returncode})')
                files = list(directory.rglob('*.iq48'))
                if files and files[0].stat().st_size >= 4 * RATE:
                    with files[0].open('rb') as f:
                        f.seek(4 * RATE // 2)
                        data = array.array('h')
                        data.fromfile(f, RATE // 5)
                    if sys.byteorder != 'little':
                        data.byteswap()
                    return list(map(complex, data[::2], data[1::2]))
                time.sleep(0.1)
            raise RuntimeError('No complete I/Q recording')
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()


def amplitude(iq, hz):
    step = -2j * math.pi * hz / RATE
    return abs(sum(z * cmath.exp(step * n) for n, z in enumerate(iq))) / len(iq)


for channel in (4, 5, 6, 7):
    for flip in (0, 1):
        with tempfile.TemporaryDirectory() as tmp:
            iq = capture(Path(tmp), channel, flip)
        sign = -1 if (channel % 2) ^ flip else 1
        for tone, level in ((1300, 8000), (-2700, 4000)):
            wanted = amplitude(iq, sign * tone)
            image = amplitude(iq, -sign * tone)
            print(channel, flip, tone, round(wanted, 1), round(image, 1))
            if abs(wanted - level) > 0.05 * level or image > 0.01 * level:
                raise RuntimeError('Unexpected I/Q level or mirrored tone')
