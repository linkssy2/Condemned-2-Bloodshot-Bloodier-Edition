"""Stage native runtime/compiler files into a fresh Linux portable package."""
from __future__ import annotations

import argparse
import ast
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
DEPS = ROOT / ".deps/native-linux"
# Keep the platform C ABI/loader and GPU drivers supplied by the target OS.
SYSTEM = {"libc.so.6", "libm.so.6", "libpthread.so.0", "libdl.so.2", "librt.so.1",
          "libresolv.so.2", "libutil.so.1", "ld-linux-x86-64.so.2",
          "libstdc++.so.6", "libgcc_s.so.1"}
CURL = Path("/usr/lib/x86_64-linux-gnu/libcurl.so.4")


def digest(path):
    value = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            value.update(chunk)
    return value.hexdigest()


def command(args, **kwargs):
    return subprocess.check_output([str(item) for item in args], text=True, **kwargs)


def configurations(folder):
    """Follow this title's single-line include arrays; never ship unrelated diagnostic maps."""
    selected = {}
    def visit(name):
        if not isinstance(name, str) or Path(name).name != name or not name.endswith(".toml"):
            raise RuntimeError("Compiler configuration include must be a local TOML filename.")
        if name in selected:
            return
        path = folder / name
        if not path.is_file() or path.is_symlink():
            raise RuntimeError(f"Required compiler configuration missing or linked: {path}")
        selected[name] = path
        lines = re.findall(r"(?m)^\s*includes\s*=\s*(.+)$", path.read_text(encoding="utf-8"))
        if len(lines) > 1:
            raise RuntimeError(f"Ambiguous compiler includes: {path}")
        if lines:
            try:
                includes = ast.literal_eval(lines[0])
            except (SyntaxError, ValueError) as error:
                raise RuntimeError(f"Unsupported compiler include array: {path}") from error
            if not isinstance(includes, list):
                raise RuntimeError(f"Compiler includes must be an array: {path}")
            for include in includes:
                visit(include)
    visit("game.toml")
    return selected


class Stager:
    def __init__(self, build, output, llvm):
        absolute = output.absolute()
        if any(path.is_symlink() for path in (absolute, *absolute.parents)):
            raise RuntimeError("Package output ancestors must not be redirected.")
        self.build, self.output, self.llvm = build.resolve(), output.resolve(), llvm.resolve()
        self.files, self.libraries, self.packages = {}, {}, {}
        self.search = [DEPS / "ffmpeg/lib", DEPS / "dxc-1.8.2505.1/lib",
                       DEPS / "vkd3d-3.0.1-install/lib/x86_64-linux-gnu", llvm / "lib"]

    def copy(self, source, relative, executable=False):
        source = source.resolve(strict=True)
        if not source.is_file():
            raise RuntimeError(f"Required package file is not regular: {source}")
        destination = self.output / relative
        if not destination.resolve().is_relative_to(self.output) or any(
                path.is_symlink() for path in (destination, *destination.parents)):
            raise RuntimeError(f"Package destination must not be redirected: {destination}")
        if destination.exists() or destination.is_symlink():
            raise RuntimeError(f"Refusing to overwrite package content: {destination}")
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)
        destination.chmod(0o755 if executable else 0o644)
        source_hash = digest(source)
        if digest(destination) != source_hash:
            raise RuntimeError(f"Package copy readback failed: {relative}")
        self.files[str(relative)] = {"source": str(source), "source_sha256": source_hash}
        return destination

    def tree(self, source, relative, pattern="*"):
        for path in sorted(source.rglob(pattern)):
            if path.is_file():
                self.copy(path, Path(relative) / path.relative_to(source))

    def elf(self, source, relative, rpath):
        with source.open("rb") as stream:
            magic = stream.read(4)
        if magic != b"\x7fELF":
            raise RuntimeError(f"Not a native ELF input: {source}")
        destination = self.copy(source, relative, executable=True)
        # Strip the fresh copy before patchelf changes ELF section layout.
        # GNU strip 2.38 can otherwise misassociate exported symbol sections.
        subprocess.run(["strip", "--strip-unneeded", str(destination)], check=True)
        subprocess.run(["patchelf", "--set-rpath", rpath, str(destination)], check=True)
        return destination

    def dependencies(self, source):
        env = dict(os.environ, LD_LIBRARY_PATH=":".join(map(str, self.search)))
        output = command(["ldd", source], env=env)
        if "not found" in output:
            raise RuntimeError(f"Unresolved input dependency for {source}:\n{output}")
        for line in output.splitlines():
            match = re.match(r"\s*(\S+) => (/\S+) \(", line)
            # ldd paths can contain spaces (the Windows workspace mount does).
            if not match:
                match = re.match(r"\s*(\S+) => (/.+) \(0x[0-9a-f]+\)", line)
            if match and match[1] not in SYSTEM:
                yield match[1], Path(match[2])

    def library(self, source, name=None):
        source = source.resolve(strict=True)
        name = name or source.name
        if name in SYSTEM:
            return
        if name in self.libraries:
            if digest(self.libraries[name]) != digest(source):
                raise RuntimeError(f"Conflicting native library versions: {name}")
            return
        self.libraries[name] = source
        self.elf(source, Path("lib") / name, "$ORIGIN")
        self.notice(source)
        for soname, dependency in self.dependencies(source):
            self.library(dependency, soname)

    def notice(self, source):
        if source.is_relative_to(DEPS):
            return  # Explicit upstream notices copied below.
        if source.is_relative_to(Path("/usr/local")):
            if source.name.startswith("libSDL2"):
                if "SDL2-local" not in self.packages:
                    self.copy(Path("/usr/local/share/licenses/SDL2/LICENSE.txt"), "licenses/native/SDL2.txt")
                    self.packages["SDL2-local"] = {"source": "https://libsdl.org/"}
                return
            raise RuntimeError(f"Missing provenance for locally built dependency: {source}")
        candidates = [source]
        if str(source).startswith("/usr/lib/"):
            candidates.append(Path(str(source)[4:]))
        for candidate in candidates:
            result = subprocess.run(["dpkg-query", "-S", str(candidate)], text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            if result.returncode == 0:
                package = result.stdout.split(": ", 1)[0].splitlines()[0]
                if package not in self.packages:
                    version = command(["dpkg-query", "-W", "-f=${Version}", package]).strip()
                    short = package.split(":", 1)[0]
                    self.copy(Path("/usr/share/doc") / short / "copyright",
                              f"licenses/native/{short}.copyright")
                    self.packages[package] = {"version": version}
                return
        raise RuntimeError(f"Cannot identify license for dependency: {source}")

    def run(self):
        if sys.platform != "linux":
            raise RuntimeError("Build this package on native Linux.")
        if not self.output.is_relative_to(ROOT) or self.output == ROOT:
            raise RuntimeError("Choose a fresh package directory inside this project.")
        for name in ("Condemned2", "Condemned2.so", "Condemned2ShaderPrep", "compiler", "lib", "fonts"):
            if (self.output / name).exists():
                raise RuntimeError(f"Package runtime destination already exists: {name}")
        for name in ("settings.toml", "hdd", "saves", ".launcher/active.json"):
            if (self.output / name).exists():
                raise RuntimeError(f"Refusing to stage over an existing user installation: {name}")
        for name in ("Condemned2", "Condemned2ShaderPrep", "apply-title-update", "xex_recomp"):
            if not (self.build / name).is_file():
                raise RuntimeError(f"Native build is incomplete: {name}")
        self.output.mkdir(parents=True, exist_ok=True)
        executables = [(self.build / "Condemned2", "Condemned2", "$ORIGIN/lib"),
                       (self.build / "Condemned2ShaderPrep", "Condemned2ShaderPrep", "$ORIGIN/lib"),
                       (self.build / "libArch02.so", "payload/tools/libArch02.so", "$ORIGIN/../../lib"),
                       (self.build / "apply-title-update", "payload/tools/apply-title-update", "$ORIGIN/../../lib"),
                       (self.build / "xex_recomp", "compiler/xex_recomp", "$ORIGIN/../lib"),
                       (self.llvm / "bin/clang", "compiler/clang++", "$ORIGIN/../lib"),
                       (self.llvm / "bin/lld", "compiler/ld.lld", "$ORIGIN/../lib")]
        for source, target, rpath in executables:
            self.elf(source, target, rpath)
            for name, dependency in self.dependencies(source):
                self.library(dependency, name)
        for source in (self.llvm / "bin/clang", self.llvm / "bin/lld"):
            self.notice(source.resolve())
        # These are opened at runtime and are not necessarily DT_NEEDED entries.
        # RexLiveless HTTPS uses this ABI; trusted certificates remain host-owned.
        self.library(CURL, "libcurl.so.4")
        for folder, patterns in [(self.search[0], ("libavcodec.so.*", "libavutil.so.*")),
                                 (self.search[1], ("libdxcompiler.so", "libdxil.so")),
                                 (self.search[2], ("libvkd3d-proton-d3d12core.so",))]:
            for pattern in patterns:
                matches = sorted(folder.glob(pattern))
                if not matches:
                    raise RuntimeError(f"Missing dynamic library: {folder / pattern}")
                # Include each loader-visible SONAME as a regular file (also exFAT friendly).
                for source in matches:
                    self.library(source, source.name)
        self.tree(self.llvm / "lib/clang/22/include", "lib/clang/22/include")
        self.tree(ROOT / "sdk/runtime/cpu", "compiler/include/cpu", "*.h")
        self.tree(ROOT / "sdk/runtime/cpu/freestanding", "compiler/include/freestanding")
        for name, source in configurations(ROOT / "config").items():
            self.copy(source, Path("compiler/config") / name)
        self.copy(self.build / "generated/game/overrides.txt", "compiler/config/game.overrides")
        self.tree(ROOT / "sdk/xdk", "compiler/xdk", "*.toml")
        self.tree(ROOT / "resources/fonts", "fonts", "*.ttf")
        for source, target in [
            (ROOT / "resources/dead-crow-cursor.png", "dead-crow-cursor.png"),
            (DEPS / "ffmpeg/COPYING.LGPLv2.1", "licenses/native/FFmpeg-LGPL.txt"),
            (DEPS / "ffmpeg/LICENSE.md", "licenses/native/FFmpeg-license.md"),
            (DEPS / "dxc-1.8.2505.1/LICENSE-LLVM.txt", "licenses/native/DXC-LLVM.txt"),
            (DEPS / "dxc-1.8.2505.1/LICENSE-MS.txt", "licenses/native/DXC-MS.txt"),
            (DEPS / "vkd3d-proton-3.0.1/COPYING", "licenses/native/vkd3d.txt"),
            (ROOT / "sdk/LICENSE", "licenses/native/runtime.txt"),
            (ROOT / "docs/REXLIVELESS_PROVENANCE.md", "licenses/REXLIVELESS_PROVENANCE.md"),
            (ROOT / "docs/INTEGRATION_CREDITS.md", "licenses/INTEGRATION_CREDITS.md"),
            (ROOT / "third_party/rexliveless/assets/fonts/OFL.txt", "licenses/RexLiveless-Selawik-OFL.txt"),
            (ROOT / "third_party/rexliveless/assets/keys/LICENSE.txt", "licenses/RexLiveless-Kenney-CC0.txt"),
            (ROOT / "third_party/rexliveless/assets/gamerpics/README.md", "licenses/RexLiveless-gamerpics.txt"),
            (ROOT / "third_party/rexliveless/third_party/nlohmann/LICENSE.MIT", "licenses/RexLiveless-nlohmann-MIT.txt"),
            (ROOT / "third_party/rexliveless/third_party/stb/LICENSE.txt", "licenses/RexLiveless-stb.txt"),
            (ROOT / "src/common/shaders/xegtao/LICENSE", "licenses/native/XeGTAO-MIT.txt"),
            (ROOT / "src/common/shaders/cacao/LICENSE", "licenses/native/FidelityFX-CACAO-MIT.txt"),
            (ROOT / "sdk/THIRD_PARTY.txt", "licenses/native/runtime-third-party.txt"),
            (ROOT / "sdk/third_party/bcdec/bcdec.h", "licenses/native/bcdec.h"),
            (ROOT / "sdk/third_party/bcdec/README.md", "licenses/native/bcdec-provenance.md"),
            (ROOT / "out/build/release/_deps/sdl3-src/LICENSE.txt", "licenses/native/SDL3.txt"),
            (ROOT / "out/build/release/_deps/imgui-src/LICENSE.txt", "licenses/native/ImGui.txt"),
            (ROOT / ".deps/tomlplusplus/LICENSE", "licenses/native/tomlplusplus.txt"),
            (ROOT / "tools/title_update/LICENSE.Xenia", "licenses/native/title-update-Xenia.txt"),
            (ROOT / "tools/title_update/mspack/COPYING.LIB", "licenses/native/libmspack.txt")]:
            self.copy(source, target)
        env = dict(os.environ, LD_LIBRARY_PATH=str(self.output / "lib"), PATH="/usr/bin:/bin")
        for _, target, _ in executables:
            loaded = command(["ldd", self.output / target], env=env)
            if "not found" in loaded:
                raise RuntimeError(f"Staged dependency unresolved:\n{loaded}")
            for line in loaded.splitlines():
                match = re.match(r"\s*(\S+) => (/.+) \(0x[0-9a-f]+\)", line)
                if match and match[1] not in SYSTEM and not Path(match[2]).is_relative_to(self.output):
                    raise RuntimeError(f"Staged executable still uses a host library: {line}")
        for target in ("compiler/clang++", "compiler/ld.lld"):
            subprocess.run([str(self.output / target), "--version"], env=env, check=True,
                           stdout=subprocess.DEVNULL)
        for relative, item in self.files.items():
            path = self.output / relative
            item.update(sha256=digest(path), size=path.stat().st_size)
        manifest = {"schema": 1, "platform": "linux-x86_64", "cpu": "x86-64-v2",
                    "system_requirements": ["glibc 2.35 or newer", "libstdc++ providing GLIBCXX_3.4.30 and CXXABI_1.3.13",
                                            "libgcc_s providing GCC_4.2.0", "native Vulkan driver", "X11 or Wayland session",
                                            "system trusted CA certificates for online HTTPS"],
                    "packages": self.packages, "files": self.files}
        (self.output / "native-runtime-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
        print(json.dumps({"event": "runtime_staged", "files": len(self.files),
                          "bytes": sum(item["size"] for item in self.files.values())}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--llvm", type=Path, default=Path("/usr/lib/llvm-22"))
    args = parser.parse_args()
    Stager(args.build, args.output, args.llvm).run()
