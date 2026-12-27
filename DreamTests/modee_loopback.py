"""Generate stereo test tones, modulate into a local file and decode with Dream."""
import array
import math
import pathlib
import re
import subprocess
import sys
import tempfile
import wave

BINARY = pathlib.Path(sys.argv[1]).resolve()
RATE = 48000
TONES = (997, 1499)


def run(directory, *args, pcm=b"", expect_success=True):
    result = subprocess.run([BINARY, "-n", "--mode-e", *args], input=pcm,
                            capture_output=True, timeout=90, cwd=directory)
    log = result.stderr.decode(errors="replace")
    if (result.returncode == 0) != expect_success:
        raise RuntimeError(log)
    return log


def check_audio(wav):
    with wave.open(str(wav)) as decoded:
        if (decoded.getframerate(), decoded.getnchannels(), decoded.getsampwidth()) != (RATE, 2, 2):
            raise RuntimeError("Unexpected stereo output format")
        decoded.setpos(RATE // 2)
        samples = array.array("h", decoded.readframes(RATE))
    if sys.byteorder != "little":
        samples.byteswap()
    if len(samples) != 2 * RATE:
        raise RuntimeError("Incomplete audio")
    for channel, frequency in enumerate(TONES):
        # Use the magnitude of the tone bin, independent of codec delay.
        x = samples[channel::2]
        omega = math.tau * frequency / RATE
        sine = sum(v * math.sin(omega * n) for n, v in enumerate(x))
        cosine = sum(v * math.cos(omega * n) for n, v in enumerate(x))
        if 2 * math.hypot(sine, cosine) / RATE < 3000:
            raise RuntimeError(f"Missing {frequency} Hz tone in channel {channel}")


def main():
    pcm = array.array("h", (round(7500 * math.sin(math.tau * f * n / RATE))
                            for n in range(RATE * 2) for f in TONES))
    if sys.byteorder != "little":
        pcm.byteswap()
    with tempfile.TemporaryDirectory() as work:
        iq = pathlib.Path(work) / "signal.iq192"
        audio = pathlib.Path(work) / "decoded.wav"
        run(work, "-t", "-I", "-", expect_success=False)
        run(work, "-t", "--mode-e-qam", "8", "--iq-out", iq, expect_success=False)
        for qam in (4, 16):
            for level in range(4):
                robust = ["--mode-e-robust-sdc"] if level == 0 else []
                run(work, "-t", "-I", "-", "--iq-out", iq, "--mode-e-label", "Dream Test",
                    "--mode-e-qam", str(qam), "--mode-e-protection", str(level), *robust,
                    pcm=pcm.tobytes())
                if iq.stat().st_size != 8 * 4 * 19200 * 8:
                    raise RuntimeError("Wrong I/Q sample count")
                log = run(work, "-f", iq, "-w", audio)
                match = re.search(r"FAC=(\d+) SDC=(\d+) MSC=(\d+) audio=(\d+) errors=0 rate=48000", log)
                if (f"Mode E {qam}-QAM" not in log or "Service 0 Dream Test" not in log or
                        not match or any(int(v) < n for v, n in zip(match.groups(), (30, 7, 24, 50)))):
                    raise RuntimeError(log)
                check_audio(audio)
                print(qam, level, match.group())
                iq.unlink()
                audio.unlink()


if __name__ == "__main__":
    main()
