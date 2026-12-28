"""Link one guest DLL with the original and multiplayer paths selected at call time."""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import subprocess


EDITS = Path(__file__).resolve().parent / "edits"
XEX_SHA1 = "d10110a201469d5d1fe75cb71bcaedd497544f26"
FLAGS = (
    "-target x86_64-pc-windows-msvc -fms-compatibility-version=19.40 -std=c++20 -O2 "
    "-march=x86-64-v2 -ffp-contract=off -fno-math-errno -mno-stack-arg-probe "
    "-fno-strict-aliasing -DNDEBUG -DPPC_GAME_CODE -nostdinc -nostdinc++ -w "
    "-mllvm -inline-threshold=500"
).split()


def _merge(source, dest, before, after):
    original = source.read_bytes().replace(b"\r\n", b"\n")
    if hashlib.sha256(original).hexdigest() != before:
        raise ValueError(f"Unsupported generated unit {source.name}")
    lines = original.splitlines(True)
    functions = set()
    result = []
    cursor = 0
    # Each @@ gives a zero-based line index and the number of lines to replace.
    edit = EDITS / source.with_suffix(".edit").name
    for line in edit.read_text(encoding="utf-8").splitlines(True):
        if line.startswith("@@ "):
            start, count = map(int, line[3:].split())
            if start < cursor or count < 0 or start + count > len(lines):
                raise ValueError(f"Invalid edit in {source.name}")
            if start > 1 and source.stem not in ("ppc_recomp.0", "ppc_recomp.48"):
                # Both shared resource loaders must run in both modes.
                # Ignore declarations at the head of a unit. All remaining edits
                # belong to complete, hash-verified generated PPC functions.
                functions.add(next(i for i in range(start, -1, -1)
                                   if lines[i].startswith(b"PPC_FUNC(")))
            result.extend(lines[cursor:start])
            cursor = start + count
        else:
            result.append(line.encode())
    updated = b"".join(result + lines[cursor:])
    if hashlib.sha256(updated).hexdigest() != after:
        raise ValueError(f"Unexpected result in {source.name}")
    for index in sorted(functions):
        signature = lines[index]
        stop = lines.index(b"}\n", index + 1)
        name = signature.split(b"(", 1)[1].split(b")", 1)[0]
        if updated.count(signature.rstrip()) != 1:
            raise ValueError(f"Missing or ambiguous multiplayer hook in {source.name}")
        # Keep the original function body and its spill/reload macros verbatim.
        # A mode switch never unloads code from underneath a running guest thread.
        original_path = (b"static void campaign_" + name +
                         b"(PPCContext& __restrict ctx, uint8_t* base) {\n" +
                         b"".join(lines[index + 1:stop + 1]))
        updated = updated.replace(signature.rstrip(), original_path + signature +
                                  b"    if (!C2CommunityActive()) return campaign_" + name + b"(ctx, base);\n")
    (dest / source.name).write_bytes(
        b'extern "C" __declspec(dllimport) int C2CommunityActive();\n' + updated)


def build(game: Path, dest: Path, *, work_game=None) -> Path:
    """Write prepared.dll and compiler intermediates to an empty scratch directory."""
    game, dest = game.resolve(), dest.resolve()
    if dest.is_relative_to(game) or not dest.is_dir() or any(dest.iterdir()):
        raise ValueError("Choose an empty multiplayer build directory outside the game folder.")
    cc = game / "compiler"
    gen = (work_game or game) / "compiler/work/Condemned2"
    host_sha1 = hashlib.sha1((game / "Condemned2.exe").read_bytes()).hexdigest()
    if (gen / "built.txt").read_text().split() != [host_sha1, XEX_SHA1, "x86-64-v2"]:
        raise ValueError("Prepare the supported US Windows game before starting multiplayer.")
    units = json.loads((EDITS / "units.json").read_bytes())
    mods = {int(i): hashes for i, hashes in units.items()}
    for i, hashes in mods.items():
        _merge(gen / f"ppc_recomp.{i}.cpp", dest, *hashes)

    def run(tool, *args):
        subprocess.run([cc / tool, *args], cwd=dest, check=True,
                       creationflags=subprocess.CREATE_NO_WINDOW)

    def compile_unit(i):
        source = dest / f"ppc_recomp.{i}.cpp"
        run("clang.exe", *FLAGS, "-isystem", cc / "include/freestanding",
            "-I", cc / "include", "-I", gen, "-c", source, "-o", source.with_suffix(".obj"))

    # Generate just the imports used by the timing and optional combat hooks.
    # The packaged linker doubles as a librarian, so players need no Windows SDK.
    (dest / "KERNEL32.def").write_text(
        "LIBRARY KERNEL32.dll\nEXPORTS\nGetSystemTimePreciseAsFileTime\n"
        "GetEnvironmentVariableW\nCreateFileW\nWriteFile\n", encoding="ascii")
    run("lld-link.exe", "/lib", "/machine:x64", "/def:KERNEL32.def", "/out:KERNEL32.lib")
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(compile_unit, mods))
    objects = [(dest if i in mods else gen) / f"ppc_recomp.{i}.obj" for i in range(64)]
    run("lld-link.exe", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/opt:noicf",
        "/timestamp:0", f"/def:{gen / 'exports.def'}", "/implib:code.lib", "/out:prepared.dll",
        cc / "Condemned2.lib", gen / "ppc_func_mapping.obj", *objects, "KERNEL32.lib")
    return dest / "prepared.dll"
