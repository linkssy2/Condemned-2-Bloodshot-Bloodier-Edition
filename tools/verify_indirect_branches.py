"""Verify the four disc-build indirect-branch warnings without changing generated code."""

import hashlib
import json
from pathlib import Path
import re
import struct


root = Path(__file__).resolve().parent.parent
image_path = root / "evidence/disc-image.bin"
raw = image_path.read_bytes()
base, entry = struct.unpack_from("<II", raw)
memory = raw[8:]
assert (base, entry) == (0x82000000, 0x821791F8)
assert memory[:2] == b"MZ"
pe = struct.unpack_from("<I", memory, 60)[0]
assert memory[pe:pe + 4] == b"PE\0\0"
pdata_rva, pdata_size = struct.unpack_from("<II", memory, pe + 24 + 96 + 3 * 8)
assert pdata_size % 8 == 0 and pdata_rva + pdata_size <= len(memory)
pdata = {}
for offset in range(pdata_rva, pdata_rva + pdata_size, 8):
    start, flags = struct.unpack_from(">II", memory, offset)
    pdata[start] = {"start": start, "end": start + ((flags >> 8) & 0x3FFFFF) * 4,
                    "record_address": base + offset, "flags": flags}

generated = root / "generated/disc"
mapping_path = generated / "ppc_func_mapping.cpp"
mapping = mapping_path.read_text()
mapped = {int(value, 16) for value in re.findall(r"\{0x([0-9A-F]+)u, sub_", mapping)}
cases = [
    (0x821AA188, 0x821AA1B0, 0x828E37E8, 0, 4),
    (0x821AA1C0, 0x821AA1F0, 0x828E37E8, 4, 4),
    (0x821F8090, 0x821F80B8, 0x828E3CA8, 0, 7),
    (0x821F80C8, 0x821F80F8, 0x828E3CA8, 4, 7),
]
warnings = {int(value, 16) for value in re.findall(r"bctr at ([0-9A-F]+)",
            (root / "evidence/recompile-disc.log").read_text())}
assert warnings == {case[1] for case in cases}
expected_tables = {
    0x828E37E8: [(0, 0), (0x821AA200, 0x821A9F98), (0x821AA098, 0),
                 (0x821A9FC0, 0x821AA030), (0, 0), (0x821AA140, 0), (0, 0)],
    0x828E3CA8: [(0, 0), (0x821F83B8, 0x821F8050), (0x821F8190, 0),
                 (0, 0), (0, 0), (0x821F8190, 0), (0, 0)],
}
tables = []
all_targets = set()
for table, expected in expected_tables.items():
    rows = [struct.unpack_from(">II", memory, table - base + index * 8) for index in range(7)]
    assert rows == expected
    targets = sorted({value for row in rows for value in row if value})
    assert all(value in mapped and value in pdata for value in targets)
    all_targets.update(targets)
    tables.append({"address": table, "row_count_checked": 7, "row_stride": 8, "rows": rows,
                   "targets": [pdata[value] | {"mapped": True} for value in targets],
                   "next_pair_outside_checked_range": struct.unpack_from(">II", memory, table - base + 56)})

branches = []
for start, branch, table, column, partition in cases:
    if column == 0:
        expected = [0x89630010, 0x3D40828E, 0x394A0000 | (table & 0xFFFF), 0x5569183E,
                    0x7D29502E, 0x2B090000, 0x419A0014, 0x556B1838, 0x7D6B502E,
                    0x7D6903A6, 0x4E800420, 0x38600000, 0x4E800020]
    else:
        expected = [0x3D40828E, 0x89630010, 0x394A0000 | (table & 0xFFFF), 0x5568183E,
                    0x392A0004, 0x7D28482E, 0x2B090000, 0x419A0018, 0x394A0004,
                    0x556B1838, 0x7D6B502E, 0x7D6903A6, 0x4E800420, 0x38600000, 0x4E800020]
    words = list(struct.unpack_from(f">{len(expected)}I", memory, start - base))
    assert words == expected
    assert struct.unpack_from(">I", memory, branch - base)[0] == 0x4E800420  # bctr, LK=0
    source_path = generated / f"ppc_recomp.{partition}.cpp"
    source = source_path.read_text()
    marker = f"PPC_FUNC(__imp__sub_{start:08X}) {{"
    begin = source.index(marker)
    end = source.index("\n#undef PPC_SPILL", begin)
    body = source[begin:end]
    assert f"// {branch:08X} bcctr 20, 0" in body
    assert "[[clang::musttail]] return ppc_jump_ctr(ctx, base);" in body
    assert "switch (" not in body and "ctx.lr =" not in body
    targets = sorted({row[column // 4] for row in expected_tables[table] if row[column // 4]})
    assert all(not start <= target < start + len(words) * 4 for target in targets)
    assert start in mapped and start not in pdata
    assert not any(record["start"] <= start < record["end"] for record in pdata.values())
    branches.append({"branch": branch, "wrapper_start": start, "wrapper_end": start + len(words) * 4,
                     "table": table, "column_offset": column, "index": "unsigned byte at r3 + 16",
                     "null_behavior": "return r3 = 0", "nonzero_behavior": "tail dispatch preserving LR",
                     "wrapper_mapped": True, "wrapper_in_pdata": False,
                     "target_pdata_starts": targets,
                     "instructions": [{"address": start + index * 4, "word": word} for index, word in enumerate(words)],
                     "generated_file": str(source_path.relative_to(root)),
                     "generated_line": source[:begin].count("\n") + 1})

config = (root / "config/game.toml").read_text()
assert "[[switch]]" not in config
report = {
    "result": "PASS: known static function targets are mapped; preserve generated tail-call dispatch",
    "image": str(image_path.relative_to(root)), "image_sha256": hashlib.sha256(raw).hexdigest(),
    "mapping_sha256": hashlib.sha256(mapping_path.read_bytes()).hexdigest(),
    "image_base": base, "entry": entry, "pdata_address": base + pdata_rva, "pdata_size": pdata_size,
    "tables": tables, "branches": branches, "distinct_static_targets": len(all_targets),
    "switch_overrides_added": False,
    "reason": "Nullable table entries select other complete .pdata functions; generated code preserves unlinked bctr tail semantics. The scanner rejects the leading zero entry as non-code.",
    "limits": ["The seven-row table extent is inferred from the adjacent unrelated data, not a checked bound in these leaf wrappers.",
               "Runtime object type values, mutation of writable tables, and values outside indices 0 through 6 were not proved.",
               "This is offline coverage evidence only; it does not establish live execution or gameplay."]
}


def hex_addresses(value):
    if isinstance(value, dict):
        return {key: hex_addresses(item) for key, item in value.items()}
    if isinstance(value, (list, tuple)):
        return [hex_addresses(item) for item in value]
    if isinstance(value, int) and value >= 0x10000000:
        return f"0x{value:08X}"
    return value


output = root / "evidence/indirect-branches.json"
output.write_text(json.dumps(hex_addresses(report), indent=2) + "\n", encoding="utf-8")
print(f"PASS: {len(branches)} indirect branches, {len(tables)} nullable tables, {len(all_targets)} mapped .pdata targets.")
print("No switch overrides needed for the checked table rows. See", output)
