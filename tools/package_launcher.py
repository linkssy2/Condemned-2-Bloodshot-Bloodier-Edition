"""Assemble a fresh portable launcher package; never copy game data or user saves."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ("Condemned2.exe", "dxcompiler.dll", "dxil.dll",
           "avcodec-62.dll", "avutil-60.dll", "swresample-6.dll", "msvcp140.dll",
           "vcruntime140.dll", "vcruntime140_1.dll", "FFmpeg-LICENSE.txt", "VC-RUNTIME.txt")


def copy(source, destination):
    if not source.is_file() or source.is_symlink():
        raise RuntimeError(f"Required package file missing or linked: {source}")
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)


def compiler_configurations(folder):
    """Ship only the selected game's include closure, never alternate image maps."""
    if folder.is_symlink() or folder.is_junction():
        raise RuntimeError(f"Compiler configuration directory is linked: {folder}")
    selected = {}

    def visit(name):
        if (not isinstance(name, str) or not name.endswith(".toml") or
                Path(name).name != name or any(char in name for char in "/\\:")):
            raise RuntimeError("Compiler configuration include must be a local TOML filename.")
        if name in selected:
            return
        path = folder / name
        if not path.is_file() or path.is_symlink():
            raise RuntimeError(f"Required compiler configuration missing or linked: {path}")
        with path.open("rb") as stream:
            document = tomllib.load(stream)
        if name == "game.toml":
            image = document.get("xex")
            if not isinstance(image, dict) or image.get("library") != "Condemned2.dll":
                raise RuntimeError("game.toml must select Condemned2.dll.")
        elif "xex" in document:
            raise RuntimeError(f"Included compiler configuration defines another game image: {name}")
        selected[name] = path
        includes = document.get("includes", [])
        if not isinstance(includes, list):
            raise RuntimeError(f"Compiler includes must be an array: {path}")
        for include in includes:
            visit(include)

    visit("game.toml")
    overrides = folder / "game.overrides"
    if not overrides.is_file() or overrides.is_symlink():
        raise RuntimeError(f"Required compiler overrides missing or linked: {overrides}")
    selected[overrides.name] = overrides
    return selected


def copy_compiler(compiler, destination):
    configurations = compiler_configurations(compiler / "config")
    shutil.copytree(compiler, destination,
                    ignore=shutil.ignore_patterns("config", "work", "logs", "diagnostics", "captures",
                                                   "*.log", "*.dmp", "*.pdb", "*.exp"))
    for name, source in configurations.items():
        copy(source, destination / "config" / name)


def include_multiplayer(output, build):
    src = ROOT / "multiplayer"
    dest = output / "support/payload/multiplayer"
    for name in ("adapter.py", "bridge.py", "guest_protocol.py", "combat_sessions.py",
                 "start.py", "mp_files.py", "gameplay.py", "hands.json", "moves.json",
                 "overlays.py", "overlay_edits.json",
                 "README.md", "edits/units.json"):
        copy(src / name, dest / name)
    for unit in json.loads((dest / "edits/units.json").read_bytes()):
        name = f"edits/ppc_recomp.{int(unit)}.edit"
        copy(src / name, dest / name)
    copy(build / "Arch02.dll", dest / "Arch02.dll")


def assemble(output, build, python, launcher_binary=None, multiplayer=False):
    output = output.resolve()
    if output.exists():
        raise RuntimeError("Package output already exists. Choose a fresh directory.")
    if not output.is_relative_to(ROOT):
        raise RuntimeError("Package output must be inside this project.")
    for name in (*RUNTIME, "Condemned2ShaderPrep.exe", "Condemned2Play.exe"):
        if not (build / name).is_file():
            raise RuntimeError(f"Build is incomplete: {name}")
    compiler = build / "compiler" if multiplayer else ROOT / "out/build/release/compiler"
    if multiplayer and b"C2CommunityActive\x00" not in (compiler / "Condemned2.lib").read_bytes():
        raise ValueError("Use the unified Windows build from tools/build_multiplayer.cmd.")
    for name in ("clang.exe", "lld-link.exe", "xex_recomp.exe", "Condemned2.lib"):
        if not (compiler / name).is_file():
            raise RuntimeError(f"Compiler payload is incomplete: {name}")
    output.mkdir(parents=True)
    copy(ROOT / "recomplauncher.json", output / "recomplauncher.json")
    copy(build / "Condemned2Play.exe", output / "Condemned2.exe")
    for name in RUNTIME:
        destination = "support/licenses" if name.endswith(".txt") else "game"
        copy(build / name, output / destination / name)
    shutil.copytree(build / "fonts", output / "game/fonts")
    copy_compiler(compiler, output / "game/compiler")
    if multiplayer:
        include_multiplayer(output, build)
    for source, target in (
        ("launcher/setup_backend.py", "payload/setup_backend.py"),
        ("launcher/title_art.py", "payload/title_art.py"),
        ("launcher/menu_textures.py", "payload/menu_textures.py"),
        ("launcher/russian_pack.py", "payload/russian_pack.py"),
        ("launcher/russian_manifest.json", "payload/russian_manifest.json"),
        ("tools/russian/ru_font.py", "payload/tools/russian/ru_font.py"),
        ("launcher/release_updates.py", "payload/release_updates.py"),
        ("launcher/release_download.py", "payload/release_download.py"),
        ("launcher/release_install.py", "payload/release_install.py"),
        ("launcher/disc_manifest.json", "payload/disc_manifest.json"),
        ("tools/extract_xdvdfs.py", "payload/tools/extract_xdvdfs.py"),
        ("tools/title_update/extract.py", "payload/tools/title_update/extract.py"),
        ("out/tools/apply-title-update.exe", "payload/tools/apply-title-update.exe"),
        ("tools/title_update/LICENSE.Xenia", "licenses/title-update-Xenia.txt"),
        ("tools/title_update/mspack/COPYING.LIB", "licenses/libmspack.txt"),
        ("sdk/LICENSE", "licenses/runtime.txt"),
        ("LICENSE", "licenses/BloodierEdition-MIT.txt"),
        ("src/common/shaders/xegtao/LICENSE", "licenses/XeGTAO-MIT.txt"),
        ("src/common/shaders/cacao/LICENSE", "licenses/FidelityFX-CACAO-MIT.txt"),
        ("out/build/release/_deps/dxc-src/LICENSE-LLVM.txt", "licenses/DXC-LLVM.txt"),
        ("out/build/release/_deps/dxc-src/LICENSE-MIT.txt", "licenses/DXC-MIT.txt"),
        ("out/build/release/_deps/dxc-src/LICENSE-MS.txt", "licenses/DXC-MS.txt"),
        ("out/build/release/_deps/vulkan_headers-src/LICENSE.md", "licenses/Vulkan-Headers.txt"),
        ("out/build/release/_deps/vulkan_headers-src/LICENSES/Apache-2.0.txt", "licenses/Vulkan-Headers-Apache-2.0.txt"),
        ("out/build/release/_deps/vulkan_headers-src/LICENSES/MIT.txt", "licenses/Vulkan-Headers-MIT.txt"),
        ("out/build/release/_deps/sdl3-src/LICENSE.txt", "licenses/SDL.txt"),
        ("out/build/release/_deps/imgui-src/LICENSE.txt", "licenses/ImGui.txt"),
        (".deps/tomlplusplus/LICENSE", "licenses/tomlplusplus.txt"),
        ("docs/INTEGRATION_CREDITS.md", "licenses/INTEGRATION_CREDITS.md"),
        ("docs/REXLIVELESS_PROVENANCE.md", "licenses/REXLIVELESS_PROVENANCE.md"),
        ("third_party/rexliveless/assets/fonts/OFL.txt", "licenses/RexLiveless-Selawik-OFL.txt"),
        ("third_party/rexliveless/assets/keys/LICENSE.txt", "licenses/RexLiveless-Kenney-CC0.txt"),
        ("third_party/rexliveless/assets/gamerpics/README.md", "licenses/RexLiveless-gamerpics-credit.txt"),
        ("third_party/rexliveless/third_party/nlohmann/LICENSE.MIT", "licenses/nlohmann-json-MIT.txt"),
        ("third_party/rexliveless/third_party/stb/LICENSE.txt", "licenses/stb.txt"),
        ("launcher/assets/CREDITS.md", "licenses/cover-art.md"),
        ("launcher/README.md", "Read me.md"),
    ):
        copy(ROOT / source, output / "support" / target)
    for name in ("Condemned2ShaderPrep.exe", "dxcompiler.dll", "dxil.dll",
                 "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll"):
        copy(build / name, output / "support/payload/tools" / name)
    sdk_notices = Path(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)")) / "Windows Kits/10/Licenses"
    licenses = sorted(sdk_notices.glob("*/sdk_license.rtf"), key=lambda p: tuple(map(int, p.parent.name.split("."))))
    if not licenses:
        raise RuntimeError("Windows SDK runtime notices are missing.")
    copy(licenses[-1], output / "support/licenses/Windows-SDK.rtf")
    copy(licenses[-1].with_name("sdk_third_party_notices.rtf"), output / "support/licenses/Windows-SDK-third-party.rtf")
    pyout = output / "support/payload/python"
    for name in ("python.exe", "python3.dll", "python312.dll", "vcruntime140.dll", "vcruntime140_1.dll", "LICENSE.txt"):
        copy(python / name, pyout / name)
    shutil.copytree(python / "Lib", pyout / "Lib", ignore=shutil.ignore_patterns(
        "site-packages", "__pycache__", "*.pyc", "test", "tests", "idlelib", "tkinter", "turtledemo", "ensurepip",
        "venv", "pydoc_data", "lib2to3", "unittest", "pydoc.py", "doctest.py", "turtle.py", "msilib"))
    shutil.copytree(python / "DLLs", pyout / "DLLs", ignore=shutil.ignore_patterns(
        "*_test*", "_test*", "_tkinter.pyd", "tcl*.dll", "tk*.dll", "*.pdb"))
    (pyout / "python312._pth").write_text("DLLs\nLib\n.\n", encoding="ascii")
    subprocess.run([str(pyout / "python.exe"), "-I", "-S", "-B", str(output / "support/payload/setup_backend.py"), "--help"], check=True)
    launcher = output / "Condemned 2 Bloodier Edition.exe"
    if launcher_binary:
        copy(launcher_binary.resolve(), launcher)
        # Match the loose WPF fonts normally installed by build_launcher.ps1.
        for name in ("MiramontePro.ttf", "MiramonteProBold.ttf"):
            copy(ROOT / "resources/fonts" / name, output / "fonts" / name)
    else:
        subprocess.run(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                        str(ROOT / "tools/build_launcher.ps1"), "-Output", str(launcher)], check=True)
    (output / "assets").mkdir()
    (output / "launcher").mkdir()
    (output / "launcher/portable.json").write_text('{"schema":1,"layout":2}\n', encoding="ascii")
    (output / "assets/Place your ISO and title update here.txt").write_text(
        "Place your Condemned 2 Bloodshot Xbox 360 ISO or complete extracted disc folder, plus the title update, here.\n"
        "Open the launcher, or use Choose ISO / Choose game folder to select a source elsewhere.\n"
        "Extracted folders must include default.xex, the archives and $systemupdate. Originals are not modified.\n"
        "Keep the entire portable folder together when moving it; updates reuse its verified installed game data.\n", encoding="utf-8")
    files = []
    for path in sorted(output.rglob("*")):
        if path.is_file():
            with path.open("rb") as stream:
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
            files.append(dict(path=path.relative_to(output).as_posix(), size=path.stat().st_size,
                              sha256=digest))
    (output / "support/package-manifest.json").write_text(json.dumps(dict(schema=1, files=files), indent=2) + "\n", encoding="utf-8")
    print(json.dumps(dict(package=str(output), files=len(files), bytes=sum(x["size"] for x in files))))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--build", required=True, type=Path)
    parser.add_argument("--python", type=Path, default=Path(sys.executable).parent)
    parser.add_argument("--launcher", type=Path, help="Use an already built launcher executable")
    parser.add_argument("--multiplayer", action="store_true", help="Enable the in-game multiplayer features in the unified Windows host")
    args = parser.parse_args()
    assemble(args.output, args.build.resolve(), args.python.resolve(), args.launcher, args.multiplayer)
