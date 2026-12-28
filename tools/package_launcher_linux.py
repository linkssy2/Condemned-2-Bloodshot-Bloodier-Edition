#!/usr/bin/env python3
"""Stage a relocatable native GTK launcher from a verified Ubuntu22.04 build host.

Copies installed dependencies; never invokes an installer or removes an existing
package. System glibc/loader and graphics drivers remain owned by the target OS.
"""
from __future__ import annotations
import argparse
import ctypes.util
from fnmatch import fnmatchcase
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import sysconfig

ROOT = Path(__file__).resolve().parent.parent
BASE_SYSTEM = re.compile(r"^(?:ld-linux[^/]*|lib(?:c|m|pthread|dl|rt|resolv|util|anl|stdc\+\+|gcc_s)\.so(?:\..*)?)$")
DRIVERS = re.compile(r"^(?:lib(?:GL|EGL|GLX|GLdispatch|OpenGL|vulkan|drm|gbm|nvidia|cuda|va)(?:[-.]|$))")
PYTHON_EXCLUDED = (
    "__pycache__", "test", "tests", "tkinter", "idlelib", "ensurepip",
    "venv", "pydoc_data", "lib2to3", "unittest", "pydoc.py", "doctest.py",
    "turtle.py", "distutils", "config-3.10-x86_64-linux-gnu",
    "_test*.so", "_ctypes_test*.so", "_xxtestfuzz*.so", "xxlimited*.so")


def tree_files(source, excluded=()):
    source = Path(source)
    for path in sorted(source.rglob("*")):
        part = path.relative_to(source)
        if any(fnmatchcase(name, pattern) for name in part.parts for pattern in excluded) or path.suffix in (".pyc", ".pyo"):
            continue
        if path.is_file():
            yield path


def run(*args):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True).stdout


def dependency_paths(path):
    result = {}
    for line in run("ldd", str(path)).splitlines():
        if "=> not found" in line:
            raise RuntimeError("Unresolved build-host dependency: " + line.strip())
        found = re.match(r"\s*(\S+)\s+=>\s+(/\S+)\s+\(", line)
        if found:
            soname, source = found.groups()
            if not BASE_SYSTEM.match(soname) and not DRIVERS.match(soname):
                result[soname] = Path(source)
    return result


class Package:
    def __init__(self, output):
        self.output = output
        if output.is_symlink() or (output.exists() and any(output.iterdir())):
            raise RuntimeError("Choose a new empty output folder; existing packages and user data are never replaced.")
        for parent in output.parents:
            if parent.is_symlink():
                raise RuntimeError("Output ancestors must not be redirected.")
        output.mkdir(parents=True, exist_ok=True)
        self.packages = {}
        self.copied = {}

    def owner(self, path):
        for candidate in (path, path.resolve()):
            try:
                records = run("dpkg-query", "-S", str(candidate)).splitlines()
                for line in records:
                    package = line.split(": ", 1)[0]
                    if package.startswith("diversion "):
                        continue
                    if package not in self.packages:
                        version = run("dpkg-query", "-W", "-f=${Version}", package).strip()
                        self.packages[package] = version
                return
            except subprocess.CalledProcessError:
                pass

    def file(self, source, relative):
        source = Path(source)
        relative = Path(relative)
        if relative.is_absolute() or ".." in relative.parts:
            raise RuntimeError("Package destination must stay inside the output folder.")
        destination = self.output / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        data = source.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if destination.exists():
            if hashlib.sha256(destination.read_bytes()).hexdigest() != digest:
                raise RuntimeError("Conflicting dependency: " + str(relative))
            return destination
        shutil.copy2(source, destination, follow_symlinks=True)
        if hashlib.sha256(destination.read_bytes()).hexdigest() != digest:
            raise RuntimeError("Package copy readback failed: " + str(relative))
        self.copied[str(relative)] = dict(source=str(source.resolve()), sha256=digest, bytes=len(data))
        return destination

    def tree(self, source, relative, excluded=()):
        source = Path(source)
        for path in tree_files(source, excluded):
            self.file(path, Path(relative) / path.relative_to(source))
        self.owner(source)

    def libraries(self, seeds):
        pending = list(seeds)
        visited = set()
        while pending:
            source = pending.pop()
            resolved = Path(source).resolve()
            if resolved in visited:
                continue
            visited.add(resolved)
            for name, dependency in dependency_paths(source).items():
                self.file(dependency, Path("payload/gtk/lib") / name)
                self.owner(dependency)
                pending.append(dependency)

    def notices(self):
        folder = self.output / "licenses/linux-launcher"
        folder.mkdir(parents=True, exist_ok=True)
        for package in sorted(self.packages):
            base = package.split(":", 1)[0]
            copyright = Path("/usr/share/doc") / base / "copyright"
            if not copyright.is_file():
                raise RuntimeError("Missing dependency license: " + package)
            self.file(copyright, Path("licenses/linux-launcher") / (base + ".copyright"))
        self.tree("/usr/share/common-licenses", "licenses/linux-launcher/common-licenses")
        (folder / "packages.json").write_text(json.dumps(self.packages, indent=2, sort_keys=True))
        (folder / "README.txt").write_text(
            "These Ubuntu distribution libraries retain their licenses here.\n"
            "Unneeded debug/static symbols are removed from packaged ELF copies only.\n"
            "Exact binary package versions are in packages.json; corresponding source packages\n"
            "are available from Ubuntu's package archive, https://archive.ubuntu.com/ubuntu/.\n"
            "No glibc, C++/unwind runtime, dynamic loader, graphics driver, or global installation is included.\n")


def stage(output, build=None):
    if platform.system() != "Linux" or platform.machine() != "x86_64" or sys.version_info[:2] != (3, 10):
        raise RuntimeError("Build this package with Linux x86-64 CPython3.10 (Ubuntu22.04 baseline).")
    import gi
    gi.require_version("Gtk", "3.0")
    gi.require_version("PangoCairo", "1.0")
    gi.require_version("GIRepository", "2.0")
    from gi.repository import Gtk, Gdk, PangoCairo, GIRepository
    repository = GIRepository.Repository.get_default()
    package = Package(output)
    package.file(ROOT / "launcher/linux/recomplauncher.json", "recomplauncher.json")
    package.file(ROOT / "launcher/linux/recomplauncher.sh", "linux/recomplauncher.sh").chmod(0o755)
    for name in ("launcher.py", "bootstrap.py", "localization.py"):
        package.file(ROOT / "launcher/linux" / name, Path("linux") / name)
    package.file(ROOT / "src/common/ui_text.inc", "linux/ui_text.inc")
    entry = package.file(ROOT / "launcher/linux/BloodierEdition.sh", "BloodierEdition.sh")
    entry.chmod(0o755)
    for name in ("cover-bloodier-title.png", "menu-background.png", "menu-brush.png", "menu-spiral.png"):
        package.file(ROOT / "launcher/assets" / name, Path("linux/assets") / name)
    if not build: # The native runtime stager owns fonts in a complete package.
        for name in ("MiramontePro.ttf", "MiramonteProBold.ttf"):
            package.file(ROOT / "resources/fonts" / name, Path("fonts") / name)
    package.file(ROOT / "launcher/setup_backend.py", "payload/setup_backend.py")
    package.file(ROOT / "launcher/title_art.py", "payload/title_art.py")
    package.file(ROOT / "launcher/menu_textures.py", "payload/menu_textures.py")
    package.file(ROOT / "launcher/russian_pack.py", "payload/russian_pack.py")
    package.file(ROOT / "launcher/russian_manifest.json", "payload/russian_manifest.json")
    package.file(ROOT / "tools/russian/ru_font.py", "payload/tools/russian/ru_font.py")
    package.file(ROOT / "launcher/release_updates.py", "payload/release_updates.py")
    package.file(ROOT / "launcher/release_download.py", "payload/release_download.py")
    package.file(ROOT / "launcher/release_install.py", "payload/release_install.py")
    package.file(ROOT / "launcher/disc_manifest.json", "payload/disc_manifest.json")
    package.file(ROOT / "tools/extract_xdvdfs.py", "payload/tools/extract_xdvdfs.py")
    package.file(ROOT / "tools/title_update/extract.py", "payload/tools/title_update/extract.py")
    package.file(ROOT / "launcher/linux/README.md", "LINUX-LAUNCHER.md")
    package.file(ROOT / "launcher/assets/CREDITS.md", "licenses/launcher-art-credits.md")
    package.file(ROOT / "LICENSE", "licenses/BloodierEdition-MIT.txt")
    python = Path(sys.executable).resolve()
    package.file(python, "payload/python/bin/python3").chmod(0o755)
    package.owner(python)
    stdlib = Path(sysconfig.get_path("stdlib"))
    package.tree(stdlib, "payload/python/lib/python3.10", PYTHON_EXCLUDED)
    gi_folder = Path(gi.__file__).parent
    package.tree(gi_folder, "payload/python/lib/python3.10/site-packages/gi", ("__pycache__",))
    package.owner(gi_folder / "_gi.cpython-310-x86_64-linux-gnu.so")
    seeds = [python, *(path for path in tree_files(stdlib, PYTHON_EXCLUDED) if path.suffix == ".so"), *gi_folder.glob("*.so")]
    library_cache = {}
    for line in run("ldconfig", "-p").splitlines():
        match = re.match(r"\s*(\S+)\s+\(.*x86-64.*\)\s+=>\s+(\S+)", line)
        if match:
            library_cache[match[1]] = Path(match[2])
    for namespace in repository.get_loaded_namespaces():
        typelib = Path(repository.get_typelib_path(namespace))
        package.file(typelib, Path("payload/gtk/girepository-1.0") / typelib.name)
        package.owner(typelib)
        for soname in (repository.get_shared_library(namespace) or "").split(","):
            if not soname:
                continue
            source = library_cache.get(soname)
            if source is None:
                raise RuntimeError("Could not locate GI library " + soname)
            package.file(source, Path("payload/gtk/lib") / soname)
            package.owner(source)
            seeds.append(source)
    loaders = Path("/usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/2.10.0/loaders")
    selected = [loaders / name for name in ("libpixbufloader-svg.so", "libpixbufloader-ico.so", "libpixbufloader-bmp.so")]
    for source in selected:
        package.file(source, Path("payload/gtk/lib/gdk-pixbuf-2.0/loaders") / source.name)
        package.owner(source)
        seeds.append(source)
    query = "/usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/gdk-pixbuf-query-loaders"
    cache = run(query, *map(str, selected)).replace(str(loaders), "@GTK_LIB@/gdk-pixbuf-2.0/loaders")
    (output / "payload/gtk/loaders.cache.template").write_text(cache)
    package.libraries(seeds)
    for source, destination in (("/usr/share/icons/Adwaita", "icons/Adwaita"),
                                ("/usr/share/mime", "mime"), ("/usr/share/glib-2.0/schemas", "glib-2.0/schemas")):
        package.tree(source, Path("payload/gtk/share") / destination)
    (output / "payload/gtk/lib/gio/modules").mkdir(parents=True)
    (output / "payload/gtk/fonts.conf").write_text('<?xml version="1.0"?><!DOCTYPE fontconfig SYSTEM "fonts.dtd"><fontconfig><dir prefix="relative">../../fonts</dir><cachedir prefix="xdg">fontconfig</cachedir></fontconfig>\n')
    package.notices()
    # Record generated support files too, so updates can detect local changes.
    for relative in ("licenses/linux-launcher/README.txt", "licenses/linux-launcher/packages.json",
                     "payload/gtk/fonts.conf", "payload/gtk/loaders.cache.template"):
        data = (output / relative).read_bytes()
        package.copied[relative] = dict(source="generated", generator="tools/package_launcher_linux.py",
                                       sha256=hashlib.sha256(data).hexdigest(), bytes=len(data))
    for relative, item in package.copied.items():
        path = output / relative
        with path.open("rb") as stream:
            is_elf = stream.read(4) == b"\x7fELF"
        if is_elf:
            subprocess.run(["strip", "--strip-unneeded", str(path)], check=True)
            item["source_sha256"] = item["sha256"]
            item.update(sha256=hashlib.sha256(path.read_bytes()).hexdigest(), bytes=path.stat().st_size)
    manifest = dict(platform="linux-x86_64", baseline="Ubuntu22.04 / glibc2.35 or newer", files=package.copied,
                    packages=package.packages, host_owned=["glibc and loader", "C++/unwind runtime (GLIBCXX_3.4.30, CXXABI_1.3.13, GCC_4.2.0)", "graphics drivers", "desktop session"])
    (output / "launcher-package-manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True))
    if build:
        subprocess.run([sys.executable, str(ROOT / "tools/stage_linux_runtime.py"), "--build", str(build), "--output", str(output)], check=True)
    files = [p for p in output.rglob("*") if p.is_file()]
    print(json.dumps(dict(ok=True, output=str(output), files=len(files), bytes=sum(p.stat().st_size for p in files), native_runtime=bool(build))))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--build", type=Path, help="Also stage the native runtime/compiler from this build")
    args = parser.parse_args()
    try:
        stage(args.output.absolute(), args.build)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(str(error), file=sys.stderr)
        raise SystemExit(1)
