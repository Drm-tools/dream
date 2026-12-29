"""Exercise Dream's A/V source, packet budget and HE-AAC playout without RF."""
import array
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


binary = Path(sys.argv[1]).resolve()
if not shutil.which("ffmpeg"):
    sys.exit(77)
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")


def dream(*args, reject=False):
    p = subprocess.run([binary, "-n", *args], capture_output=True, timeout=40)
    log = p.stderr.decode(errors="replace")
    if p.returncode < 0 or bool(p.returncode) != reject:
        raise RuntimeError(log)
    return p.stdout, log


with tempfile.TemporaryDirectory() as work:
    os.chdir(work)
    source = Path(work) / "programme with spaces.mkv"
    iq = Path(work) / "video.iq192"
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i",
                    "testsrc2=size=160x120:rate=8:duration=2", "-f", "lavfi", "-i",
                    "sine=frequency=997:sample_rate=48000:duration=2",
                    "-c:v", "ffv1", "-c:a", "pcm_s16le", source], check=True)
    tx = ["-t", "--mode-e", "--mode-e-qam", "16", "--mode-e-protection", "1",
          "--video", source, "--iq-out", iq, "--video-fps", "8", "--video-size", "160x120"]
    dream(*tx, "--video-buffer", "1", reject=True)
    dream(*tx, "--video-stream", "http://localhost", reject=True)
    dream("-t", "--video", source, "--video-size", "bad", "-O", "-", reject=True)
    dream("-t", "--video", source, "--mdiin", "unused.mdi", "-O", "-", reject=True)
    if iq.exists():
        raise RuntimeError("Opened output for an invalid programme")
    _, log = dream(*tx, "--video-buffer", "2")
    if not re.search(r"1 encoded .*?\d+/180 packets .*?0 dropped", log):
        raise RuntimeError(log)
    pcm, log = dream("--mode-e", "-f", iq, "-O", "-")
    if not re.search(r"MSC=[1-9]\d* audio=[1-9]\d* errors=0 rate=48000", log):
        raise RuntimeError(log)
    samples = array.array("h", pcm)
    if sys.byteorder != "little":
        samples.byteswap()
    # Find the tone after acquisition and the initial programme delay.
    omega = math.tau * 997 / 48000
    window = 12000
    for i in range(0, len(samples)-2*window+1, 2*window):
        block = samples[i:i+2*window:2]
        x = sum(v*math.sin(omega*n) for n, v in enumerate(block))
        y = sum(v*math.cos(omega*n) for n, v in enumerate(block))
        if 2*math.hypot(x, y)/window > 500:
            break
    else:
        raise RuntimeError("Missing 997 Hz audio from video source")

    # Mode B, 10 kHz, protection level 1 has just 1048 bytes per logical frame.
    Path("Dream.ini").write_text(
        "[Transmitter]\nrobustness=RM_ROBUSTNESS_MODE_B\nspectocc=SO_3\n"
        "protlevel=1\nmsc=CS_3_SM\nsdc=CS_2_SM\nifformat=OF_REAL_VAL\n")
    signal, log = dream("-t", "--video", source, "--video-buffer", "2", "-O", "-")
    if not signal or "HE-AAC 8000 bit/s" not in log or not re.search(
            r"1 encoded .*?\d+/20 packets .*?0 dropped", log):
        raise RuntimeError(log)
