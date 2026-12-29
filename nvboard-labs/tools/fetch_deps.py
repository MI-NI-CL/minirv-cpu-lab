"""Fetch pinned, checksum-verified NVBoard lab dependencies. No global installs."""
import hashlib
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory
from urllib.request import urlopen
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT / "vendor"
NV_REV = "d8c522716e06164263a10f2be0fcc40c9148f51f"
NV_URL = f"https://codeload.github.com/NJU-ProjectN/nvboard/zip/{NV_REV}"
SDL = [
    ("SDL", "SDL2", "2.30.11", "6011545c022e5aac38077e4b2adf9ebef737aca6fbb645050b5b182f44bae581"),
    ("SDL_image", "SDL2_image", "2.8.4", "341a489a8aa1d91458eea975c6c79433376a5e4a5ceba6f73e397b0a0ac191b1"),
    ("SDL_ttf", "SDL2_ttf", "2.24.0", "d8eb57fca09f3cde022e009d55b6abdba3dbd545bd71390d13fcbe2f11909cb7"),
]
TOOLS = [
    ("mingw/ucrt64", "mingw-w64-ucrt-x86_64-verilator-5.054-1-any.pkg.tar.zst",
     "1f2f5b3b7910122e43a9e770b55b1758e6bf597f83d4ad237d075ec7b1661102"),
    ("msys/x86_64", "make-4.4.1-3-x86_64.pkg.tar.zst",
     "af0bdba17f06fe037f0194069adaa31a8fe45f1a11381501896aea1fae37bd5d"),
]


def download(url, expected, target):
    if target.is_file():
        if hashlib.sha256(target.read_bytes()).hexdigest() != expected:
            raise ValueError(f"Checksum mismatch in {target}. Inspect before replacing.")
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    print("Fetching", url, flush=True)
    with TemporaryDirectory(dir=target.parent) as work:
        tmp = Path(work) / "archive"
        with urlopen(url, timeout=90) as response, tmp.open("wb") as out:
            shutil.copyfileobj(response, out)
        if hashlib.sha256(tmp.read_bytes()).hexdigest() != expected:
            raise ValueError(f"Checksum mismatch for {url}")
        tmp.rename(target)


def unpack(name, url, digest, folder):
    dest = VENDOR / name
    if dest.is_dir():
        print("Keeping existing", dest.name)
        return
    with TemporaryDirectory(dir=VENDOR) as work:
        archive = Path(work) / "source.zip"
        download(url, digest, archive)
        with ZipFile(archive) as z:
            z.extractall(work)
        (Path(work) / folder).rename(dest)


def main():
    VENDOR.mkdir(exist_ok=True)
    unpack("nvboard", NV_URL, "5051384cb8ce02be286b692735b5ebf89d7660bc69278b25cf2addb9d212a969",
           "nvboard-" + NV_REV)
    if os.name == "nt":
        for repo, lib, ver, digest in SDL:
            url = (f"https://github.com/libsdl-org/{repo}/releases/download/"
                   f"release-{ver}/{lib}-devel-{ver}-mingw.zip")
            unpack(f"{lib}-{ver}", url, digest, f"{lib}-{ver}")
        for repo, name, digest in TOOLS:
            download(f"https://repo.msys2.org/{repo}/{name}", digest, VENDOR / "toolchain" / name)
    print("Dependencies ready in vendor/.")


if __name__ == "__main__":
    main()
