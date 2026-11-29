"""Audit/export source without playable game data. No ZIP is written without --output.

Presentation art is deliberately retained on an explicit allowlist. This is not
an asset-free release: see launcher/assets/CREDITS.md and SOURCE_MANIFEST.json.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SDK_BASE = "acb3d86cac9205bfad6f9b8493ba48db8cd5a6d1"
SDK_ORIGIN = "https://github.com/TGP482/Xbox360XEXRecomp.git"
ROOT_FILES = {
    ".gitattributes", ".gitignore", "CMakeLists.txt", "CMakePresets.json",
    "build.bat", "release.bat", "Play Condemned 2.cmd", "VC-RUNTIME.txt",
    "README.md", "CONTROLS.md", "LICENSE", "LICENSE.md", "NOTICE", "NOTICE.md",
    "CHANGELOG.md", "BUILDING.md", "CONTRIBUTING.md", "RELEASE_NOTES.md",
}
TEXT_EXTENSIONS = {
    ".cpp", ".c", ".h", ".hpp", ".inl", ".inc", ".hlsl", ".hlsli", ".py", ".ps1",
    ".cmd", ".bat", ".sh", ".md", ".txt", ".cmake", ".toml", ".overrides",
    ".cs", ".xaml", ".manifest", ".rc", ".json",
}
SOURCE_TREES = (
    "src", "config", "tools", "linux", "launcher/linux", "docs", "cmake",
    "sdk/cmake", "sdk/runtime", "sdk/tools", "sdk/xdk", "sdk/third_party", "sdk/harness",
)
EXPLICIT_TEXT = {
    "launcher/Launcher.cs", "launcher/MainWindow.xaml", "launcher/app.manifest",
    "launcher/setup_backend.py", "launcher/disc_manifest.json", "launcher/release_updates.py",
    "launcher/release_download.py", "launcher/release_install.py",
    "launcher/README.md", "launcher/assets/CREDITS.md",
    "resources/cursor_ids.h", "resources/cursors.rc", "resources/game_entry.rc",
    "resources/dead-crow-cursor.txt", "sdk/LICENSE", "sdk/README.md", "sdk/SDK_VERSION",
    "sdk/THIRD_PARTY.txt", "tools/title_update/LICENSE.Xenia",
    "tools/title_update/mspack/COPYING.LIB",
    "src/common/shaders/xegtao/LICENSE",
    *("sdk/runtime/cpu/freestanding/" + name
      for name in ("cmath", "cstdint", "cstring", "limits", "type_traits")),
}
PRESENTATION = {
    "launcher/assets/cover-bloodier-title.png": "Edited retail cover; final baked Bloodier Edition title",
    "launcher/assets/menu-background.png": "Extracted native menu background",
    "launcher/assets/menu-brush.png": "Extracted native menu selection brush",
    "launcher/assets/menu-spiral.png": "Extracted native menu target",
    "resources/condemned2.ico": "Native target adapted as executable/window icon",
    "resources/fonts/MiramontePro.ttf": "Original game UI font",
    "resources/fonts/MiramonteProBold.ttf": "Original game UI font",
    "resources/dead-crow-cursor.png": "Authored generated crow cursor; resources/dead-crow-cursor.txt",
}
DOC_IMAGES = {
    "docs/images/forensic-examination.png",
    "docs/images/launcher.png", "docs/images/pc-controls.png",
}
DERIVED_SOURCE = {
    "src/common/gps_prompt_font.h": "Rasterized Miramonte presentation glyphs, not gameplay data",
    "src/common/native_option_shapes.h": "Measured native option outline geometry",
    "src/game/tool_arrow_pixels.h": "Measured native arrow silhouette; native pixels loaded from user data",
    "src/game/native_menu_geometry.h": "Measured native UI hit regions/transforms",
    "src/game/dumpster_material_data.h": "Material association fingerprints/indices; no playable mesh",
}
EXCLUDED_DIRS = {
    ".git", ".aws", ".codex", ".agents", ".deps", ".venv", "__pycache__",
    "cache", "out", "build", "generated", "evidence", "hdd", "saves", "logs",
    "crashdumps", "node_modules", "work",
}
# Captured world geometry is game data, even when stored as a C++ test fixture.
EXCLUDED_FILES = {
    "tools/wall_surface_capture.h", "tools/dumpster_surface_capture.h",
    "tools/test_wall_surface.cpp", "tools/test_dumpster_surface.inc",
    "tools/verify_wall_surface.cmd",
}
GAME_EXTENSIONS = {
    ".iso", ".xex", ".xexp", ".bndl", ".arch02", ".archcfg", ".vid", ".sav",
    ".gfx", ".tex", ".ltb", ".ltc", ".bik", ".xma", ".wav", ".mp4", ".mp3", ".ogg",
}
PRESENTATION_EXTENSIONS = {".png", ".jpg", ".jpeg", ".webp", ".ico", ".ttf", ".otf", ".gif", ".bmp", ".svg"}
SECRET = re.compile(
    rb"-----BEGIN (?:RSA |EC |OPENSSH |DSA |ENCRYPTED )?PRIVATE KEY-----|"
    rb"\b(?:gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{40,}|AKIA[A-Z0-9]{16})\b"
)
TITLE_HASHES = {
    "1ce63d845307c18873b737c4cb6d0ed0622e994aaa6d24ab14654530061e12be": "title update",
    "fef2cc32be1fe738b0fee1dea7a579cf1f0515745a3466bda593dbad733ae4ef": "executable title patch",
    "89471c4a46b2efc94e7a8d5c8995cb1e6a821079f2810b642a4a27c11e880afc": "updated game executable",
}


def linked(path):
    return path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction())


def safe_file(root, name):
    path = root / name
    # Check each ancestor, not just the leaf: an allowed folder may be a junction.
    for item in (path, *path.parents):
        if item == root:
            break
        if linked(item):
            raise ValueError(f"Linked export input: {name}")
    if not path.is_file() or not path.resolve().is_relative_to(root):
        raise ValueError(f"Missing/unsafe export input: {name}")
    return path


def selected(name):
    parts = Path(name).parts
    if name in EXCLUDED_FILES or any(part.lower() in EXCLUDED_DIRS for part in parts) or any(part.startswith(".env") for part in parts):
        return False
    if name in ROOT_FILES or name in EXPLICIT_TEXT or name in PRESENTATION or name in DOC_IMAGES:
        return True
    suffix = Path(name).suffix.lower()
    return any(name.startswith(tree + "/") for tree in SOURCE_TREES) and suffix in TEXT_EXTENSIONS


def source_names(root):
    names = set()
    for name in ROOT_FILES | EXPLICIT_TEXT | PRESENTATION.keys():
        if (root / name).exists() or linked(root / name):
            names.add(name)
    for tree in SOURCE_TREES:
        base = root / tree
        if not base.exists():
            continue
        if linked(base):
            raise ValueError(f"Linked export input: {tree}")
        for current, dirs, files in os.walk(base, followlinks=False):
            for directory in list(dirs):
                path = Path(current) / directory
                if directory.lower() in EXCLUDED_DIRS:
                    dirs.remove(directory)
                elif linked(path):
                    raise ValueError(f"Linked export input: {path.relative_to(root).as_posix()}")
            for filename in files:
                name = (Path(current) / filename).relative_to(root).as_posix()
                if selected(name):
                    names.add(name)
    return sorted(names)


def known_game_hashes(root):
    root = root.resolve()
    known = dict(TITLE_HASHES)
    manifest = safe_file(root, "launcher/disc_manifest.json")
    for entry in json.loads(manifest.read_text(encoding="utf-8"))["files"]:
        # The retail disc includes an empty cmdline.txt. Empty source files are safe.
        if entry["size"] > 0:
            known[entry["sha256"].lower()] = entry["path"]
    return known


def inspect_file(path, name, known, is_text=False):
    digest = hashlib.sha256()
    size = 0
    tail = b""
    with path.open("rb") as stream:
        head = stream.read(4)
        if head == b"XEX2":
            raise ValueError(f"Retail executable signature in: {name}")
        stream.seek(0)
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
            size += len(chunk)
            if is_text:
                text = tail + chunk
                if b"\0" in chunk:
                    raise ValueError(f"Binary bytes in source-text input: {name}")
                if SECRET.search(text):
                    raise ValueError(f"Potential private credential in: {name}")
                tail = text[-256:]
    sha = digest.hexdigest()
    if sha in known:
        raise ValueError(f"Known playable game data in: {name} (matches {known[sha]})")
    return {"path": name, "size": size, "sha256": sha}


def collect_source(root):
    root = root.resolve()
    required = EXPLICIT_TEXT | {
        "LICENSE", "CMakeLists.txt", "CMakePresets.json", "config/game.toml", "src/common/input.cpp",
        "src/game/input_hooks.cpp", "sdk/cmake/XexRecomp.cmake", "sdk/LICENSE",
        "sdk/THIRD_PARTY.txt", "sdk/tools/LLVM-LICENSE.txt", "tools/title_update/LICENSE.Xenia",
        "tools/title_update/mspack/COPYING.LIB", "launcher/assets/CREDITS.md",
        *PRESENTATION,
    }
    names = source_names(root)
    if missing := required - set(names):
        raise ValueError("Required source inputs absent: " + ", ".join(sorted(missing)))
    if (root / "sdk/.git").exists():
        commit = subprocess.check_output(["git", "-C", str(root / "sdk"), "rev-parse", "HEAD"], text=True).strip()
        if commit != SDK_BASE:
            raise ValueError("SDK base changed; review and update source provenance before export")
    known = known_game_hashes(root)
    entries = []
    for name in names:
        path = safe_file(root, name)
        presentation = name in PRESENTATION or name in DOC_IMAGES
        entry = inspect_file(path, name, known, not presentation)
        entry["category"] = "presentation" if presentation else "source"
        if name in PRESENTATION:
            entry["provenance"] = PRESENTATION[name]
        elif name in DOC_IMAGES:
            entry["provenance"] = "Documentation screenshot; presentation exception"
        elif name in DERIVED_SOURCE:
            entry["category"] = "derived-presentation-source" if "dumpster" not in name else "source-metadata"
            entry["provenance"] = DERIVED_SOURCE[name]
        entries.append(entry)
    return {
        "schema": 1, "kind": "source", "policy": "No playable game data; documented presentation assets retained",
        "sdk": {"origin": SDK_ORIGIN, "base_commit": SDK_BASE,
                "local_changes": "Current patched SDK source is included; per-file hashes below are authoritative"},
        "limitations": ["An allowlist, known retail hashes and filename/signature checks are not a license grant",
                        "No game executable, generated PPC or runtime game DLL is included; building needs user-supplied game data"],
        "files": entries,
    }


def write_zip(root, output, manifest):
    output = output.resolve()
    if output.exists():
        raise ValueError("ZIP output already exists; choose a fresh filename")
    output.parent.mkdir(parents=True, exist_ok=True)
    # Exclusive creation also prevents replacing a file created after the check.
    with output.open("xb") as destination:
        try:
            with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
                for entry in manifest["files"]:
                    name = entry["path"]
                    data = safe_file(root.resolve(), name).read_bytes()
                    if len(data) != entry["size"] or hashlib.sha256(data).hexdigest() != entry["sha256"]:
                        raise ValueError(f"Source changed during export: {name}")
                    zip_entry(archive, name, data)
                zip_entry(archive, "SOURCE_MANIFEST.json", json_bytes(manifest))
        except BaseException:
            destination.close()
            output.unlink()  # Only this newly-created output, never an input tree.
            raise


def zip_entry(archive, name, data):
    info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
    info.create_system = 3
    mode = 0o755 if name.endswith(".sh") else 0o644
    info.external_attr = (stat.S_IFREG | mode) << 16
    archive.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)


def audit_package(root, folder):
    root = root.resolve()
    folder = folder.resolve()
    if not folder.is_dir():
        raise ValueError("Package directory is missing")
    known = known_game_hashes(root)
    allowed_art = {
        hashlib.sha256(safe_file(root, name).read_bytes()).hexdigest()
        for name in PRESENTATION.keys() | DOC_IMAGES if (root / name).exists()
    }
    files = []
    for current, dirs, filenames in os.walk(folder, followlinks=False):
        for directory in dirs:
            path = Path(current) / directory
            if linked(path):
                raise ValueError(f"Linked package directory: {path.relative_to(folder)}")
            if directory.lower() in EXCLUDED_DIRS:
                raise ValueError(f"Private/generated directory in package: {path.relative_to(folder)}")
        for filename in sorted(filenames):
            path = Path(current) / filename
            name = path.relative_to(folder).as_posix()
            low = filename.lower()
            if (path.suffix.lower() in GAME_EXTENSIONS or low.startswith("tu_") or
                    low in {"condemned2.dll", "settings.toml"} or path.suffix.lower() in {".log", ".dmp", ".sav"}):
                raise ValueError(f"Playable/user/runtime-generated file in package: {name}")
            entry = inspect_file(safe_file(folder, name), name, known,
                                 path.suffix.lower() in TEXT_EXTENSIONS)
            if path.suffix.lower() in PRESENTATION_EXTENSIONS:
                if entry["sha256"] not in allowed_art:
                    raise ValueError(f"Unapproved presentation asset in package: {name}")
                entry["category"] = "approved-presentation"
            files.append(entry)
    return {"schema": 1, "kind": "package", "policy": "No playable game data; presentation resources may be embedded",
            "presentation_inputs": PRESENTATION, "derived_source_inputs": DERIVED_SOURCE,
            "limitations": ["Host binaries can embed the documented launcher/cursor/icon/font presentation assets",
                            "This content audit supplements package/build identity verification; it does not reverse engineer binaries"],
            "files": sorted(files, key=lambda entry: entry["path"])}


def json_bytes(document):
    return (json.dumps(document, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--output", type=Path, help="Write a deterministic source ZIP; omit to audit only")
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--audit-package", type=Path, help="Audit an assembled package directory instead of source")
    args = parser.parse_args()
    if args.output and args.audit_package:
        parser.error("--output and --audit-package are mutually exclusive")
    if args.output and (args.output.suffix.lower() != ".zip" or args.output.resolve() == args.report.resolve()):
        parser.error("Use a .zip output distinct from the JSON audit report")
    if args.report.suffix.lower() != ".json":
        parser.error("The audit report must use a .json filename")
    report = args.report.resolve()
    if args.audit_package and report.is_relative_to(args.audit_package.resolve()):
        parser.error("The audit report must be outside the audited package")
    if report.is_relative_to(args.root.resolve()) and selected(report.relative_to(args.root.resolve()).as_posix()):
        parser.error("The audit report must not replace source inputs; use an evidence or out folder")
    try:
        document = audit_package(args.root, args.audit_package) if args.audit_package else collect_source(args.root)
        if args.output:
            write_zip(args.root, args.output, document)
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_bytes(json_bytes(document))
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, str(error) + "\n")
    print(f"PASS: {document['kind']} audit, {len(document['files'])} files, "
          f"{sum(entry['size'] for entry in document['files']):,} bytes" + ("; ZIP written" if args.output else "; no ZIP written"))


if __name__ == "__main__":
    main()
