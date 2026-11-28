"""Compare generated function imports with SDK export registrations; no runtime claims."""

import argparse
import hashlib
import json
from pathlib import Path
import re


root = Path(__file__).resolve().parent.parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--out", type=Path, default=root / "evidence/import-audit.json")
args = parser.parse_args()
names = {
    ("xam.xex", 0x2CA): "XamShowMessageBoxUI",
    ("xam.xex", 0x1C): "NetDll_WSASetLastError",
    ("xam.xex", 0x227): "XamUserGetSigninInfo",
    ("xboxkrnl.exe", 0x1A1): "XexUnloadImage",
    ("xboxkrnl.exe", 0xAE): "KeTryToAcquireSpinLockAtRaisedIrql",
    ("xboxkrnl.exe", 0x1F3): "XAudioRegisterRenderDriverClient",
    ("xboxkrnl.exe", 0x1F4): "XAudioUnregisterRenderDriverClient",
    ("xboxkrnl.exe", 0x1F5): "XAudioSubmitRenderDriverFrame",
    ("xboxkrnl.exe", 0x1F7): "XAudioGetVoiceCategoryVolumeChangeMask",
    ("xboxkrnl.exe", 0x1F8): "XAudioGetVoiceCategoryVolume",
}
exports = {}
source_hashes = {}
pattern = re.compile(r"\b(KERNEL|XAM)_EXPORT\(\s*(0x[0-9A-Fa-f]+|[0-9]+)\s*,\s*([A-Za-z_][A-Za-z_0-9]*)")
assert pattern.findall("XAM_EXPORT(0x1C, NetDll_WSASetLastError) {") == [("XAM", "0x1C", "NetDll_WSASetLastError")]
for path in sorted((root / "sdk/runtime").rglob("*.cpp")):
    text = path.read_text()
    found = list(pattern.finditer(text))
    if not found:
        continue
    source_hashes[str(path.relative_to(root))] = hashlib.sha256(path.read_bytes()).hexdigest()
    for match in found:
        kind, ordinal, name = match.groups()
        key = ("xboxkrnl.exe" if kind == "KERNEL" else "xam.xex", int(ordinal, 0))
        assert key not in exports, (key, path)
        exports[key] = {"name": name, "source": str(path.relative_to(root)),
                        "line": text[:match.start()].count("\n") + 1}

images = []
for image in ("disc", "game"):
    path = root / "generated" / image / "ppc_func_mapping.cpp"
    if not path.exists():
        continue
    text = path.read_text()
    block = text.split("const PPCImport PPCImports[] = {", 1)[1].split("};", 1)[0]
    imports = [(library, int(ordinal)) for library, ordinal in re.findall(r'\{"([^"]+)", (\d+)\}', block)]
    assert imports and len(imports) == len(set(imports))
    records = []
    for library, ordinal in imports:
        key = (library, ordinal)
        records.append({"library": library, "ordinal": f"0x{ordinal:X}", "registered": key in exports,
                        **exports.get(key, {"name": names.get(key, "unknown")})})
    missing = [record for record in records if not record["registered"]]
    images.append({"image": image, "mapping_sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
                   "function_imports": len(imports), "registered": len(imports) - len(missing),
                   "missing": missing, "imports": records})
    print(f"{image}: {len(imports)} function imports, {len(imports)-len(missing)} registered, {len(missing)} missing")
    for record in missing:
        print(f"  {record['library']} {record['ordinal']} {record['name']}")

report = {"scope": "Source registration coverage only; functions may still be incomplete or stubbed. Data imports are excluded.",
          "sources": ["https://github.com/xenia-project/xenia/blob/master/src/xenia/kernel/xboxkrnl/xboxkrnl_table.inc",
                      "https://github.com/xenia-project/xenia/blob/master/src/xenia/kernel/xam/xam_table.inc"],
          "missing_export_behavior": "sdk/runtime/cpu/dispatch.cpp MissingImport traps when called",
          "runtime_source_sha256": source_hashes, "images": images}
args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
