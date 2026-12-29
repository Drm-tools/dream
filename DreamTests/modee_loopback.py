"""Generate stereo test tones, modulate into a local file and decode with Dream."""
import array
import math
import os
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


def check_audio(wav, tones=TONES, rate=RATE, minimum=3000):
    with wave.open(str(wav)) as decoded:
        if (decoded.getframerate(), decoded.getnchannels(), decoded.getsampwidth()) != (rate, 2, 2):
            raise RuntimeError("Unexpected stereo output format")
        decoded.setpos(rate // 2)
        samples = array.array("h", decoded.readframes(rate))
    if sys.byteorder != "little":
        samples.byteswap()
    if len(samples) != 2 * rate:
        raise RuntimeError("Incomplete audio")
    for channel, frequency in enumerate(tones):
        # Use the magnitude of the tone bin, independent of codec delay.
        x = samples[channel::2]
        omega = math.tau * frequency / rate
        sine = sum(v * math.sin(omega * n) for n, v in enumerate(x))
        cosine = sum(v * math.cos(omega * n) for n, v in enumerate(x))
        if 2 * math.hypot(sine, cosine) / rate < minimum:
            raise RuntimeError(f"Missing {frequency} Hz tone in channel {channel}")


def check_faac(work, iq, audio):
    # A single tone frame at either end of three 400 ms blocks. Silence
    # at full 16-QAM capacity also exercises padding beyond 4095 bytes.
    for codec, channels, rate, frame in [("aac", 2, RATE, 960), ("aac24", 1, 24000, 1920)]:
        burst = array.array("h", (round(7500 * math.sin(math.tau * 997 * n / RATE))
                                  for n in range(frame) for _ in range(2)))
        if sys.byteorder != "little":
            burst.byteswap()
        pcm = burst.tobytes() + bytes(4 * (RATE * 6 // 5 - 2 * frame)) + burst.tobytes()
        run(work, "-t", "-I", "-", "--iq-out", iq, "--mode-e-codec", codec,
            "--mode-e-channels", str(channels), "--mode-e-qam", "16",
            "--mode-e-protection", "3", "--mode-e-bitrate", "0" if channels == 2 else "24",
            pcm=pcm)
        if iq.stat().st_size != 6 * 4 * 19200 * 8:
            raise RuntimeError("Priming changed the I/Q duration")
        log = run(work, "-f", iq, "-w", audio)
        if f"errors=0 rate={rate}" not in log:
            raise RuntimeError(log)
        with wave.open(str(audio)) as decoded:
            samples = array.array("h", decoded.readframes(decoded.getnframes()))
        if sys.byteorder != "little":
            samples.byteswap()
        left = samples[::2]
        if (max(map(abs, left[:rate // 3]), default=0) < 3000 or
                max(map(abs, left[rate // 3:rate]), default=0) > 500 or
                max(map(abs, left[rate:]), default=0) < 3000):
            raise RuntimeError(f"Missing or misplaced {codec} boundary tones")
        iq.unlink()
        audio.unlink()


def check_profiles(work, iq, audio, pcm):
    for codec, channels, kbps, qam in [
        ("aac", 2, 48, 4), ("aac24", 1, 24, 4), ("he-aac", 1, 32, 16),
        ("he-aac-v2", 2, 24, 4), ("xhe-aac", 2, 32, 4), ("xhe-aac", 1, 16, 16),
    ]:
        tx = run(work, "-t", "-I", "-", "--iq-out", iq, "--mode-e-codec", codec,
                 "--mode-e-channels", str(channels), "--mode-e-bitrate", str(kbps),
                 "--mode-e-qam", str(qam), pcm=pcm * 2)
        if (f"{kbps * 1000} bit/s" not in tx or f"Mode E audio: {channels} channel" not in tx
                or not re.search(r"MSC fill [1-9]", tx)):
            raise RuntimeError(tx)
        rate = 24000 if codec == "aac24" else RATE
        log = run(work, "-f", iq, "-w", audio)
        if f"errors=0 rate={rate}" not in log:
            raise RuntimeError(log)
        check_audio(audio, rate=rate, minimum=600)
        if channels == 1:
            # The mono mix must carry both input tones on both playback channels.
            check_audio(audio, TONES[::-1], rate, 600)
        print(codec, channels, kbps, qam)
        iq.unlink()
        audio.unlink()

    for args in [
        ("--mode-e-codec", "unknown"), ("--mode-e-channels", "3"),
        ("--mode-e-codec", "he-aac-v2", "--mode-e-channels", "1"),
        ("--mode-e-codec", "xhe-aac", "--mode-e-bitrate", "25"),
        ("--mode-e-codec", "aac", "--mode-e-bitrate", "1"),
        ("--mode-e-bitrate", "60"), ("--mode-e-bitrate", "32", "--mdiin", "dump.mdi"),
    ]:
        log = run(work, "-t", "-I", "-", "--iq-out", iq, *args, pcm=pcm, expect_success=False)
        if "--mdiin" in args and "content server" not in log:
            raise RuntimeError(log)
        if iq.exists():
            raise RuntimeError(f"Opened output for invalid profile {args}")


def check_files(work, iq, audio):
    source = pathlib.Path(work) / "programme.wav"
    cases = [(44100, TONES), (48000, TONES[:1])]
    if "--speex" in sys.argv:
        cases += [(22050, TONES[:1]), (96000, TONES)]
    for rate, tones in cases:
        # End partway into a sixth block to check padding and filter drain.
        data = array.array("h", (round(7500 * math.sin(math.tau * f * n / rate))
                                 for n in range(2 * rate + 123) for f in tones))
        if sys.byteorder != "little":
            data.byteswap()
        with wave.open(str(source), "wb") as file:
            file.setparams((len(tones), 2, rate, 0, "NONE", ""))
            file.writeframes(data.tobytes())
        run(work, "-t", "-f", source, "--iq-out", iq)
        if iq.stat().st_size != 9 * 4 * 19200 * 8:
            raise RuntimeError(f"Incorrect signal duration at {rate} Hz")
        log = run(work, "-f", iq, "-w", audio)
        if "errors=0 rate=48000" not in log:
            raise RuntimeError(log)
        check_audio(audio, tones if len(tones) == 2 else tones * 2)
        print(rate, "Hz", len(tones), "channel(s)")
        iq.unlink()
        audio.unlink()
    source.write_bytes(b"invalid file")
    log = run(work, "-t", "-f", source, "--iq-out", iq, expect_success=False)
    if "Cannot open audio file" not in log or iq.exists():
        raise RuntimeError("Invalid input should fail before opening the output")


def check_slide(work, iq, audio, pcm):
    # A real, multi-packet PNG. Its last packet also exercises padding.
    slide = pathlib.Path(__file__).resolve().parents[1] / "src/GUI-QT/res/CSAudSNRHist.png"
    # 56 kbit/s fits EEP 2 alone but exceeds capacity with the slide.
    run(work, "-t", "-I", "-", "--iq-out", iq, "--mode-e-slide", slide,
        "--mode-e-bitrate", "56", pcm=pcm, expect_success=False)
    if iq.exists():
        raise RuntimeError("Audio and slide exceed the multiplex capacity")
    run(work, "-t", "-I", "-", "--iq-out", iq, "--mode-e-slide", slide,
        "--mode-e-codec", "he-aac-v2", "--mode-e-bitrate", "24",
        "--mode-e-robust-sdc", "--mode-e-protection", "0", pcm=pcm * 2)
    log = run(work, "-f", iq, "-w", audio)
    if f"Mode E MOT slideshow: {slide.stat().st_size} bytes" not in log or "errors=0" not in log:
        raise RuntimeError(log)
    check_audio(audio)
    if (iq.parent / slide.name).exists():
        raise RuntimeError("Unexpected extraction of a broadcast filename")
    iq.unlink()
    audio.unlink()
    run(work, "-t", "-I", "-", "--iq-out", iq, "--mode-e-slide", "missing.png",
        pcm=pcm, expect_success=False)
    if iq.exists():
        raise RuntimeError("Invalid slide should fail before opening the output")


def check_pipe(work, audio, pcm):
    pipe = pathlib.Path(work) / "live.iq192"
    os.mkfifo(pipe)
    with subprocess.Popen([BINARY, "-n", "--mode-e", "-f", pipe, "-w", audio],
                          cwd=work, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE) as rx:
        try:
            run(work, "-t", "-I", "-", "--iq-out", pipe, pcm=pcm)
            log = rx.communicate(timeout=20)[1].decode(errors="replace")
            if rx.returncode or "errors=0" not in log:
                raise RuntimeError(log)
            check_audio(audio)
        finally:
            if rx.poll() is None:
                rx.kill()
    audio.unlink()


def main():
    pcm = array.array("h", (round(7500 * math.sin(math.tau * f * n / RATE))
                            for n in range(RATE * 2) for f in TONES))
    if sys.byteorder != "little":
        pcm.byteswap()
    with tempfile.TemporaryDirectory() as work:
        iq = pathlib.Path(work) / "signal.iq192"
        audio = pathlib.Path(work) / "decoded.wav"
        if "--faac" in sys.argv:
            check_faac(work, iq, audio)
            return
        run(work, "-t", "-I", "-", expect_success=False)
        run(work, "-t", "--mode-e-qam", "8", "--iq-out", iq, expect_success=False)
        if "--sndfile" in sys.argv:
            check_files(work, iq, audio)
        check_profiles(work, iq, audio, pcm.tobytes())
        check_slide(work, iq, audio, pcm.tobytes())
        if hasattr(os, "mkfifo"):
            check_pipe(work, audio, pcm.tobytes())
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
