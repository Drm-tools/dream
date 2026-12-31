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


def transmit(work, pcm, mode, occupancy, level, lab=True):
    (work / "Dream.ini").write_text(f"""[Transmitter]
robustness=RM_ROBUSTNESS_MODE_{mode}
spectocc=SO_{occupancy}
msc=CS_2_SM
protlevel=1
msc4protlevel={level}
sdc=CS_1_SM
[Transmitter Service 1]
codec=xHE-AAC
audiomode=mono
label=Test
""")
    return subprocess.run([*BASE, "-t", *(LAB if lab else [])], input=pcm,
                          capture_output=True, timeout=60, cwd=work)


def receive(work, signal, lab=True):
    # The receiver treats EOF as silence. Stop it after it consumes the IF.
    with tempfile.TemporaryFile() as raw, tempfile.TemporaryFile() as output, \
            tempfile.TemporaryFile() as log:
        raw.write(signal)
        raw.seek(0)
        with subprocess.Popen([*BASE, *(LAB if lab else [])], cwd=work,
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


def check_tone(audio):
    if len(audio) < 5 * RATE:
        raise RuntimeError("Too little decoded audio")
    for start in range(RATE, 5 * RATE, RATE):
        window = audio[start:start + RATE]
        i = sum(x * math.cos(OMEGA * n) for n, x in enumerate(window))
        q = sum(x * math.sin(OMEGA * n) for n, x in enumerate(window))
        if 2 * math.hypot(i, q) / RATE < 450:
            raise RuntimeError("Missing 997 Hz in decoded audio")


def main():
    tone = array.array("h", (round(8000 * math.sin(OMEGA * i))
                             for i in range(RATE) for _ in range(2)))
    if sys.byteorder != "little":
        tone.byteswap()
    pcm = tone.tobytes() * 18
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
                    if any(receive(rx, result.stdout, lab=False)):
                        raise RuntimeError("Standard receiver accepted private FAC")
                    normal = transmit(tx, pcm, mode, occupancy, level, lab=False)
                    normal.check_returncode()
                    check_tone(receive(rx, normal.stdout, lab=False))
                    if any(receive(rx, normal.stdout)):
                        raise RuntimeError("Lab receiver accepted standard FAC")


if __name__ == "__main__":
    main()
