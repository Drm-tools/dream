"""Exercise Dream's A/V source, stream budget and AAC playout without RF."""
import array
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from unittest.mock import patch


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
    dream(*tx, "--video-codec", "bogus", reject=True)
    dream(*tx, "--video-codec", "vvc-legacy", reject=True)
    dream(*tx, "--video-audio", "bogus", reject=True)
    for code in ("bz", "bzs1", "bZs", "b-s"):
        dream(*tx, "--video-sign-language", code, reject=True)
    dream(*tx, "--video-stream", "http://localhost", reject=True)
    dream("-t", "--video", source, "--video-size", "bad", "-O", "-", reject=True)
    dream("-t", "--video", source, "--mdiin", "unused.mdi", "-O", "-", reject=True)
    if sys.platform.startswith("linux"):
        # Inspect camera capture arguments without opening real hardware.
        probe = Path(work) / "ffmpeg"
        probe.write_text("#!/bin/sh\nprintf '%s\\n' \"$@\" > capture.args\nexit 1\n")
        probe.chmod(0o700)
        args = Path("capture.args")
        with patch.dict(os.environ, PATH=work + os.pathsep + os.environ["PATH"]):
            for name, backend, device in [("hw:1,0", "alsa", "hw:1,0"),
                                          ("pulse:default", "pulse", "default"),
                                          ("pulse:pulse-input", "pulse", "pulse-input")]:
                _, capture_log = dream(
                    "-t", "--mode-e", "--video-camera", "/dev/video-test",
                    "--video-mic", name, "--iq-out", iq, reject=True)
                if not args.exists():
                    raise RuntimeError(capture_log)
                capture = args.read_text().splitlines()
                args.unlink()
                inputs = [(capture[i-1], capture[i+1]) for i, arg in enumerate(capture) if arg == "-i"]
                if inputs != [("v4l2", "/dev/video-test"), (backend, device)]:
                    raise RuntimeError(capture)
            dream("-t", "--mode-e", "--video-camera", "/dev/video-test",
                  "--video-mic", "pulse:", "--iq-out", iq, reject=True)
            if args.exists():
                raise RuntimeError("Opened camera with missing PulseAudio source")
    if iq.exists():
        raise RuntimeError("Opened output for an invalid programme")
    _, log = dream(*tx, "--video-sign-language", "bzs")
    hevc = "fps, HEVC " in log
    if ("programme delay 6 s" if hevc else "programme delay 16 s") not in log:
        raise RuntimeError(log)
    if "AAC-LC 10000 bit/s" not in log or not re.search(
            r"1 encoded .*?\d+/24894 bytes .*?0 dropped", log):
        raise RuntimeError(log)
    pcm, log = dream("--mode-e", "-f", iq, "-O", "-")
    if "sign-language=bzs" not in log:
        raise RuntimeError(log)
    if not re.search(r"MSC=[1-9]\d* audio=[1-9]\d* errors=0 rate=24000", log):
        raise RuntimeError(log)
    if "--video-rx" in sys.argv and "DRTV synchronous video AUs=16" not in log:
        raise RuntimeError(log)
    samples = array.array("h", pcm)
    if sys.byteorder != "little":
        samples.byteswap()
    # Find the tone after acquisition and the initial programme delay.
    omega = math.tau * 997 / 24000
    window = 6000
    for i in range(0, len(samples)-2*window+1, 2*window):
        block = samples[i:i+2*window:2]
        x = sum(v*math.sin(omega*n) for n, v in enumerate(block))
        y = sum(v*math.cos(omega*n) for n, v in enumerate(block))
        if 2*math.hypot(x, y)/window > 500:
            break
    else:
        raise RuntimeError("Missing 997 Hz audio from video source")

    if "--xhe" in sys.argv:
        # USAC emits variable counts of AUs per 200 ms superframe.
        # Check the decoded timeline independently of the encoder log.
        iq.unlink()
        _, log = dream(*tx, "--video-audio", "xhe-aac", "--video-buffer", "0")
        if "xHE-AAC 10000 bit/s" not in log:
            raise RuntimeError(log)
        pcm, log = dream("--mode-e", "-f", iq, "-O", "-")
        if "DecOpen xHE-AAC" not in log or "errors=0 rate=48000" not in log or "sign-language=" in log:
            raise RuntimeError(log)
        samples = array.array("h", pcm)[::2]
        if sys.byteorder != "little":
            samples.byteswap()
        first = next((i for i, v in enumerate(samples) if abs(v) > 400), 0)
        if not 5.95 < first / 48000 < 6.05:
            raise RuntimeError(f"Unexpected xHE-AAC onset at {first / 48000} s")

    # Mode B, 10 kHz, protection level 1 has just 1048 bytes per logical frame.
    Path("Dream.ini").write_text(
        "[Transmitter]\nrobustness=RM_ROBUSTNESS_MODE_B\nspectocc=SO_3\n"
        "protlevel=1\nmsc=CS_3_SM\nsdc=CS_2_SM\nifformat=OF_REAL_VAL\n")
    signal, log = dream("-t", "--video", source, "--video-buffer", "2", "-O", "-")
    if "programme delay 8 s" not in log:
        raise RuntimeError(log)
    budget = (1048 - 411 - 16) * 5
    if not signal or "HE-AAC 8000 bit/s" not in log or not re.search(
            rf"1 encoded .*?\d+/{budget} bytes .*?0 dropped", log):
        raise RuntimeError(log)
