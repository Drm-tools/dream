"""Package the flat Windows release in a portable SoapySDR prefix (Python 3.14)."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess
import tarfile
import zipfile

HERE = Path(__file__).resolve().parent
MANIFEST = HERE / "sdr-packages.json"
CONDA = "https://conda.anaconda.org/conda-forge/win-64/"
IMAGES = "https://files.ettus.com/binaries/cache/"


def download(name, digest, cache):
    base = CONDA if name.endswith(".conda") else IMAGES
    path = cache / Path(name).name
    if not path.exists():
        subprocess.run(["curl", "--fail", "--location", "--retry", "3",
                        "--silent", "--show-error", "-o", path, base + name], check=True)
    if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError(f"SHA256 mismatch for {path}")
    return zipfile.ZipFile(path)


def unpack_conda(archive, files, root):
    # Use Dream's SoapySDR.dll. Only replace Hamlib's older shared runtimes.
    licenses = root / "share/licenses" / Path(archive.filename).stem
    pending = set(files)
    for part in archive.namelist():
        if not part.endswith(".tar.zst"):
            continue
        with archive.open(part) as stream, tarfile.open(fileobj=stream, mode="r|zst") as tar:
            for entry in tar:
                if not entry.isfile():
                    continue
                if entry.name in pending:
                    dest = root / Path(entry.name).relative_to("Library")
                    if dest.exists() and dest.name not in ("libusb-1.0.dll", "libwinpthread-1.dll"):
                        raise FileExistsError(dest)
                    pending.remove(entry.name)
                elif entry.name.startswith("info/licenses/"):
                    dest = licenses / Path(entry.name).relative_to("info/licenses")
                    dest.resolve().relative_to(licenses.resolve())
                else:
                    continue
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(tar.extractfile(entry).read())
    if pending or not licenses.exists():
        raise ValueError(f"Missing files {pending} or licenses in {archive.filename}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=Path("sdr-cache"))
    args = parser.parse_args()
    args.cache.mkdir(exist_ok=True)
    root = Path("bundle")
    root.mkdir()
    Path("release").rename(root / "bin")
    images = root / "share/uhd/images"
    images.mkdir(parents=True)
    for name, spec in json.loads(MANIFEST.read_text()).items():
        print(f"Bundling {name}", flush=True)
        with download(name, spec["sha256"], args.cache) as archive:
            if name.endswith(".conda"):
                unpack_conda(archive, spec["files"], root)
            else:
                for file in spec["files"]:
                    (images / file).write_bytes(archive.read(file))
    shutil.copy(MANIFEST, root / "share")
    shutil.copy(HERE / "README.txt", root)


if __name__ == "__main__":
    main()
