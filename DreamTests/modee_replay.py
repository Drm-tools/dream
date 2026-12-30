"""Optional end-to-end Mode E regression using a local DRM Samples.zip."""
import argparse
import pathlib
import re
import subprocess
import tempfile
import wave
import zipfile


def run(binary, directory, source, short_id, constellation, minimum):
    output = directory / "decoded.wav"
    command = [binary, "-n", "--mode-e", "-f", source, "--mode-e-service",
               str(short_id), "-w", output]
    result = subprocess.run(command, cwd=directory, capture_output=True, timeout=120)
    log = result.stderr.decode(errors="replace")
    stats = re.search(r"Mode E FAC=(\d+) SDC=(\d+) MSC=(\d+) audio=(\d+) errors=(\d+) rate=(\d+)", log)
    if result.returncode or not stats or f"Mode E {constellation}-QAM" not in log:
        raise RuntimeError(log)
    counts = tuple(map(int, stats.groups()))
    if any(n < target for n, target in zip(counts, minimum)) or counts[4:] != (0, 48000):
        raise RuntimeError(log)
    if constellation == 4 and "inverted IQ" not in log:
        raise RuntimeError(log)
    with wave.open(str(output)) as audio:
        if (audio.getframerate(), audio.getnchannels(), audio.getsampwidth()) != (48000, 2, 2):
            raise RuntimeError("Unexpected PCM format")
        if audio.getnframes() != 1920 * counts[3]:
            raise RuntimeError("Unexpected HE-AAC sample count")
        samples = audio.readframes(audio.getnframes())
        if not any(samples):
            raise RuntimeError("Silent PCM")
    output.unlink()
    print(source.name, short_id, stats.group())
    return samples


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dream", type=pathlib.Path)
    parser.add_argument("recordings", type=pathlib.Path)
    args = parser.parse_args()
    binary = args.dream.resolve()
    with tempfile.TemporaryDirectory() as work, zipfile.ZipFile(args.recordings) as archive:
        directory = pathlib.Path(work)
        source = directory / "edinburgh_medium.wav"
        source.write_bytes(archive.read(source.name))
        a, b = [run(binary, directory, source, service, 16, (160, 40, 145, 360))
                for service in (0, 2)]
        if a == b:
            raise RuntimeError("Changing services produced identical PCM")
        source = directory / "rfm_2011-05-05_10-34-30_32bit.iq192"
        with archive.open(source.name) as recording:
            source.write_bytes(recording.read(30 * 192000 * 8))
        run(binary, directory, source, 0, 4, (290, 70, 260, 650))


if __name__ == "__main__":
    main()
