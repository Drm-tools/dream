"""Private 4-QAM MSC loopback through Dream's raw 48 kHz stereo interfaces."""
import array
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

BINARY = Path(sys.argv[1]).resolve()
BASE = [BINARY, "-n", "-I", "-", "-O", "-"]
LAB = ["--drm30-4qam-msc"]
RATE = 48000
OMEGA = math.tau * 997 / RATE
os.environ["JACK_NO_START_SERVER"] = "1"
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")


def transmit(work, pcm, mode, occupancy, level, standard_msc=None):
    (work / "Dream.ini").write_text(f"""[Transmitter]
robustness=RM_ROBUSTNESS_MODE_{mode}
spectocc=SO_{occupancy}
msc={standard_msc or "CS_2_SM"}
protlevel=1
msc4protlevel={level}
sdc=CS_1_SM
[Transmitter Service 1]
codec=xHE-AAC
audiomode=mono
label=Test
""")
    return subprocess.run([*BASE, "-t", *([] if standard_msc else LAB)], input=pcm,
                          capture_output=True, timeout=60, cwd=work)


def receive(work, signal, legacy_option=False):
    # The receiver treats EOF as silence. Stop it after it consumes the IF.
    with tempfile.TemporaryFile() as raw, tempfile.TemporaryFile() as output, \
            tempfile.TemporaryFile() as log:
        raw.write(signal)
        raw.seek(0)
        with subprocess.Popen([*BASE, *(LAB if legacy_option else [])], cwd=work,
                              stdin=raw, stdout=output, stderr=log) as rx:
            try:
                deadline = time.monotonic() + 45
                while raw.tell() < len(signal) and rx.poll() is None:
                    if time.monotonic() > deadline:
                        raise TimeoutError("Dream did not consume the IF")
                    time.sleep(0.05)
                time.sleep(0.15)
                if rx.poll() is not None:
                    log.seek(0)
                    raise RuntimeError(log.read().decode(errors="replace"))
            finally:
                rx.terminate()
                rx.wait(timeout=10)
        output.seek(0)
        samples = array.array("h", output.read())
        if sys.byteorder != "little":
            samples.byteswap()
        return samples[::2]


def check_tone(audio, omega=OMEGA):
    if len(audio) < 5 * RATE:
        raise RuntimeError("Too little decoded audio")
    for start in range(RATE, 5 * RATE, RATE):
        window = audio[start:start + RATE]
        i = sum(x * math.cos(omega * n) for n, x in enumerate(window))
        q = sum(x * math.sin(omega * n) for n, x in enumerate(window))
        if 2 * math.hypot(i, q) / RATE < 450:
            raise RuntimeError(f"Missing {round(omega * RATE / math.tau)} Hz in decoded audio")


def make_tone(omega):
    tone = array.array("h", (round(8000 * math.sin(omega * i))
                             for i in range(RATE) for _ in range(2)))
    if sys.byteorder != "little":
        tone.byteswap()
    return tone.tobytes() * 18


def check_switching(tx, rx, private_if):
    # The original RX command line remains valid on upgraded receivers.
    check_tone(receive(rx, private_if, legacy_option=True))
    other = math.tau * 1499 / RATE
    pcm = make_tone(other)
    for scheme in ("CS_2_SM", "CS_3_SM", "CS_3_HMMIX", "CS_3_HMSYM"):
        print(f"Automatic DRM30 reception, {scheme}", flush=True)
        normal = transmit(tx, pcm, "B", 3, 1, standard_msc=scheme)
        normal.check_returncode()
        if scheme == "CS_2_SM":
            # Switch between level 3 and 16-QAM on the same tuned input.
            # Different tones prove the receiver decoded both multiplexes.
            for signal, first, last in [(private_if + normal.stdout, OMEGA, other),
                                        (normal.stdout + private_if, other, OMEGA)]:
                audio = receive(rx, signal)
                check_tone(audio, first)
                check_tone(audio[-8 * RATE:], last)
        else:
            # HMmix shares MSC mode 01 with the private profile.
            check_tone(receive(rx, normal.stdout), other)


def main():
    pcm = make_tone(OMEGA)
    cases = [
        ("A", 3, (0, 4, 4, 6)), ("A", 5, (6, 8, 10, 14)),
        ("B", 3, (0, 0, 4, 4)), ("B", 5, (4, 6, 8, 10)),
    ]
    for mode, occupancy, rates in cases:
        for level, kbps in enumerate(rates):
            with tempfile.TemporaryDirectory() as tmp:
                tx = Path(tmp)
                rx = tx / "rx"
                rx.mkdir()
                print(f"{mode} SO_{occupancy} PL{level}, xHE-AAC {kbps} kbit/s", flush=True)
                result = transmit(tx, pcm, mode, occupancy, level)
                log = result.stderr.decode(errors="replace")
                if not kbps:
                    if not result.returncode or result.stdout or "Cannot start xHE-AAC" not in log:
                        raise RuntimeError(log)
                    continue
                if (result.returncode or f", {kbps * 1000} bit/s," not in log
                        or "16-QAM SDC" in log or "does not fit" in log):
                    raise RuntimeError(log)
                check_tone(receive(rx, result.stdout))
                if (mode, occupancy, level) == ("B", 3, 3):
                    check_switching(tx, rx, result.stdout)


if __name__ == "__main__":
    main()
