"""Loop back a mid-frame Icecast join through FDK, Dream TX and Dream RX."""
import array
import http.server
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import threading

dream, fixture = (Path(arg).resolve() for arg in sys.argv[1:3])
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")


class Station(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path not in ("/radio.aac", "/radio.loas", "/bad"):
            self.send_error(404)
            return
        data = b"invalid" * 1500 if self.path == "/bad" else Path(self.path[1:]).read_bytes()[17:]
        self.send_response(200)
        self.send_header("Content-Type", "audio/aacp")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        for start in range(0, len(data), 317):
            self.wfile.write(data[start:start+317])


def run(*args, reject=False):
    p = subprocess.run([dream, "-n", *args], timeout=15, capture_output=True)
    log = p.stderr.decode(errors="replace")
    if p.returncode < 0 or bool(p.returncode) != reject:
        raise RuntimeError(log)
    return p.stdout, log


def test(url):
    with tempfile.TemporaryDirectory() as work:
        previous = Path.cwd()
        try:
            os.chdir(work)
            subprocess.run([fixture], check=True)
            for path, transport, rate in [("radio.aac", "ADTS", 48000),
                                           ("radio.loas", "LOAS", 44100)]:
                iq = Path(work) / (path + ".iq192")
                _, log = run("-t", "--mode-e", "--audio-stream", url+path, "--iq-out", iq)
                if f"Icecast {transport}" not in log or f"Icecast AAC {rate}" not in log:
                    raise RuntimeError(log)
                pcm, log = run("--mode-e", "-f", iq, "-O", "-")
                if not re.search(r"audio=[1-9]\d* errors=0 rate=48000", log):
                    raise RuntimeError(log)
                samples = array.array("h", pcm)
                if sys.byteorder != "little":
                    samples.byteswap()
                for ch in (0, 1):
                    block = samples[96000+ch:192000:2]
                    omega = math.tau * 997 / 48000
                    x = sum(v*math.sin(omega*i) for i, v in enumerate(block))
                    y = sum(v*math.cos(omega*i) for i, v in enumerate(block))
                    if 2*math.hypot(x, y)/48000 < 500:
                        raise RuntimeError(f"No 997 Hz audio for {path}, channel {ch}")
            for invalid in ("missing", "bad"):
                run("-t", "--mode-e", "--audio-stream", url+invalid,
                    "--iq-out", "invalid.iq192", reject=True)
            Path("Dream.ini").write_text(
                "[Transmitter]\nrobustness=RM_ROBUSTNESS_MODE_B\nspectocc=SO_3\n"
                "protlevel=1\nmsc=CS_3_SM\nsdc=CS_2_SM\nifformat=OF_REAL_VAL\n")
            signal, log = run("-t", "--audio-stream", url+"radio.aac", "-O", "-")
            if len(signal)<48000*4*3 or "Icecast ADTS" not in log:
                raise RuntimeError(log)
            if url in Path("Dream.ini").read_text():
                raise RuntimeError("Stream address saved in Dream.ini")
        finally:
            os.chdir(previous)


with http.server.HTTPServer(("127.0.0.1", 0), Station) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        test(f"http://127.0.0.1:{server.server_port}/")
    finally:
        server.shutdown()
