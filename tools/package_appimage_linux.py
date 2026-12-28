"""Build one native x86-64 AppImage from a pristine Linux package. No network access."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "launcher"))
from release_download import digest, package_files
from release_updates import VERSION

IMAGE = f"Condemned2-BloodierEdition-{VERSION}-Linux-x86_64.AppImage"
# AppImage/type2-runtime fedfad51acc2860b2916a1eef32ba4a500ff31ef and accompanying license.
RUNTIME = "617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46"
LICENSE = "aa154fc9070614bbe7921f89db11efd1dba7a1f3a41685958110e2230f9c0ca1"
EXECUTABLES = {"BloodierEdition.sh", "linux/recomplauncher.sh", "Condemned2", "Condemned2ShaderPrep",
               "payload/python/bin/python3", "payload/tools/apply-title-update", "compiler/xex_recomp",
               "compiler/clang++", "compiler/ld.lld"}
DESKTOP = b"""[Desktop Entry]
Type=Application
Name=Condemned 2 Bloodshot: Bloodier Edition
Exec=AppRun
Icon=condemned2
Categories=Game;ActionGame;
Terminal=false
"""


def icon_png():
    # The Windows icon already contains an intact 256px PNG.
    icon = (ROOT / "resources/condemned2.ico").read_bytes()
    for n in range(struct.unpack_from("<H", icon, 4)[0]):
        w, h, size, offset = struct.unpack_from("<BB6xII", icon, 6 + 16 * n)
        data = icon[offset:offset + size]
        if w == h == 0 and len(data) == size and data.startswith(b"\x89PNG\r\n\x1a\n"):
            return data
    raise ValueError("Missing 256px PNG in the game icon.")


def build(stage, runtime_dir, output, work):
    runtime = (runtime_dir / "runtime-x86_64").read_bytes()
    license_text = (runtime_dir / "appimage-license.txt").read_bytes()
    if hashlib.sha256(runtime).hexdigest() != RUNTIME or hashlib.sha256(license_text).hexdigest() != LICENSE:
        raise ValueError("Unexpected AppImage runtime or license.")
    hashes = package_files(stage, "linux", verify=True)
    profile = json.loads((stage / "recomplauncher.json").read_bytes())
    if (not EXECUTABLES <= hashes.keys() or
            any(profile[k]["program"][0] != IMAGE for k in ("prepare", "start")) or
            hashes["recomplauncher.json"] != digest(ROOT / "launcher/linux/recomplauncher.json") or
            hashes["payload/release_updates.py"] != digest(ROOT / "launcher/release_updates.py")):
        raise ValueError("Incomplete or stale Linux package.")

    app = work / "AppDir"
    icon = icon_png()
    # GTK uses an isolated font catalog. The language chooser needs Cyrillic
    # before the optional pack has been installed, too.
    font = (ROOT / "out/build/release/_deps/imgui-src/misc/fonts/Roboto-Medium.ttf").read_bytes()
    font_license = (ROOT / "tools/russian/Roboto-LICENSE.txt").read_bytes()
    pinned = json.loads((stage / "payload/russian_manifest.json").read_bytes())["linux"]["files"]
    if (hashlib.sha256(font).hexdigest() != pinned["Roboto-Medium.ttf"] or
            hashlib.sha256(font_license).hexdigest() != pinned["Roboto-LICENSE.txt"]):
        raise ValueError("Wrong Roboto font or license.")
    metadata = {"AppRun": (ROOT / "launcher/linux/AppRun.sh").read_bytes(),
                "linux/appimage.py": (ROOT / "launcher/linux/appimage.py").read_bytes(),
                "fonts/Roboto-Medium.ttf": font, "licenses/Roboto-LICENSE.txt": font_license,
                "condemned2.desktop": DESKTOP, "condemned2.png": icon, ".DirIcon": icon,
                "licenses/AppImage.txt": license_text}
    for name in hashes:
        target = app / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(stage / name, target)
        target.chmod(0o755 if name in EXECUTABLES else 0o644)
    for name, data in metadata.items():
        with (app / name).open("xb") as stream:
            stream.write(data)
        (app / name).chmod(0o755 if name == "AppRun" else 0o644)
        hashes[name] = hashlib.sha256(data).hexdigest()

    image, payload = work / IMAGE, work / "payload.squashfs"
    subprocess.run(["mksquashfs", app, payload, "-noappend", "-all-root", "-no-xattrs",
                    "-all-time", "0", "-mkfs-time", "0", "-processors", "2", "-no-progress",
                    "-comp", "zstd", "-Xcompression-level", "8"], check=True)
    with image.open("xb") as stream, payload.open("rb") as data:
        stream.write(runtime)
        shutil.copyfileobj(data, stream)
    image.chmod(0o755)
    if int(subprocess.check_output([image, "--appimage-offset"], cwd=work)) != len(runtime):
        raise ValueError("Wrong SquashFS offset.")
    subprocess.run([image, "--appimage-extract"], cwd=work, stdout=subprocess.DEVNULL, check=True)
    extracted = work / "squashfs-root"
    actual = {}
    for path in extracted.rglob("*"):
        if path.is_symlink() or not (path.is_dir() or path.is_file()):
            raise ValueError(f"Unexpected AppImage entry {path}.")
        if path.is_file():
            name = path.relative_to(extracted).as_posix()
            expected = 0o755 if name == "AppRun" or name in EXECUTABLES else 0o644
            if path.stat().st_mode & 0o7777 != expected:
                raise ValueError(f"Wrong AppImage permissions for {name}.")
            actual[name] = digest(path)
    if actual != hashes:
        raise ValueError("AppImage inventory differs from the verified package.")
    output.mkdir(parents=True, exist_ok=True)
    target = output / IMAGE
    with target.open("xb") as stream, image.open("rb") as source:
        shutil.copyfileobj(source, stream)
    target.chmod(0o755)
    sha = digest(image)
    if digest(target) != sha:
        raise ValueError("AppImage copy failed readback.")
    print(json.dumps(dict(name=IMAGE, sha256=sha, bytes=image.stat().st_size, files=len(actual))))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--stage", "--runtime-dir", "--output"):
        parser.add_argument(flag, type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="c2-image-") as temp:
        build(args.stage.resolve(strict=True), args.runtime_dir, args.output, Path(temp))
