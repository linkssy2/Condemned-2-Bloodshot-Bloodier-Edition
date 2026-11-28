"""Extract the verified Condemned 2 TU package without changing the disc XEX.

STFS layout reference: Xenia's stfs_xbox.h and stfs_container_device.cc.
Only read-only STFS packages are supported; unsupported layouts fail closed.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

EXPECTED = "1ce63d845307c18873b737c4cb6d0ed0622e994aaa6d24ab14654530061e12be"
BLOCK = 4096
END = 0xFFFFFF


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def extract(package: Path, output: Path) -> dict:
    data = package.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    require(digest == EXPECTED, "Unsupported title update SHA256")
    require(data[:4] == b"LIVE", "Expected LIVE title update")
    u32 = lambda offset: struct.unpack_from(">I", data, offset)[0]
    u24 = lambda offset: int.from_bytes(data[offset:offset + 3], "little")
    require(u32(0x344) == 0xB0000 and u32(0x3A9) == 0, "Expected STFS title update")
    require(data[0x379] == 0x24 and data[0x37B] & 1, "Only read-only STFS is supported")
    first = (u32(0x340) + BLOCK - 1) & -BLOCK
    count = u32(0x395)
    require(count <= 170 * 170, "STFS level 2 is unsupported")

    def block_offset(index: int) -> int:
        require(0 <= index < count, "STFS block index outside volume")
        physical = index + (index + 170) // 170
        if index >= 170:
            physical += (index + 170 * 170) // (170 * 170)
        return first + physical * BLOCK

    def read_block(index: int) -> tuple[bytes, int]:
        offset = block_offset(index)
        raw = data[offset:offset + BLOCK]
        require(len(raw) == BLOCK, "Truncated STFS block")
        hash_block = 0 if index < 170 else index // 170 * 171 + 1
        record = first + hash_block * BLOCK + index % 170 * 24
        require(record + 24 <= len(data), "Truncated STFS hash record")
        require(hashlib.sha1(raw).digest() == data[record:record + 20],
                f"STFS block {index} SHA1 mismatch")
        return raw, int.from_bytes(data[record + 21:record + 24], "big")

    entries = []
    table_count = struct.unpack_from("<H", data, 0x37C)[0]
    table = u24(0x37E)
    visited = set()
    for _ in range(table_count):
        require(table not in visited, "STFS file table cycle")
        visited.add(table)
        raw, table = read_block(table)
        for offset in range(0, BLOCK, 64):
            row = raw[offset:offset + 64]
            if not row[0]:
                break
            flags = row[40]
            name = row[:flags & 63].decode("ascii")
            require(re.fullmatch(r"[A-Za-z0-9_.-]+", name) is not None
                    and name not in (".", ".."), "Unsafe filename")
            require(not flags & 128 and row[50:52] == b"\xff\xff",
                    "Only root files are supported for this title update")
            start = int.from_bytes(row[47:50], "little")
            length = int.from_bytes(row[52:56], "big")
            allocated = int.from_bytes(row[44:47], "little")
            chunks, seen = [], set()
            index = start
            while index != END:
                require(index not in seen and len(seen) < allocated, "Invalid STFS file chain")
                seen.add(index)
                chunk, index = read_block(index)
                chunks.append(chunk)
            require(len(seen) == allocated and allocated == (length + BLOCK - 1) // BLOCK,
                    "STFS file block count mismatch")
            content = b"".join(chunks)[:length]
            target = output / name
            require(not target.exists() or target.read_bytes() == content,
                    f"Refusing to overwrite different file: {target}")
            entries.append((target, content, {"name": name, "size": length,
                            "sha256": hashlib.sha256(content).hexdigest(), "blocks": allocated}))
    require(table == END, "STFS file table has an unexpected continuation")
    require([entry[2]["name"] for entry in entries] == ["default.xexp"], "Unexpected TU contents")
    output.mkdir(parents=True, exist_ok=True)
    for target, content, _ in entries:
        if not target.exists():
            with target.open("xb") as stream:
                stream.write(content)
    return {"package": package.name, "package_sha256": digest,
            "title_id": f"{u32(0x360):08X}", "version": f"{u32(0x358):08X}",
            "verified_data_block_hashes": True, "files": [entry[2] for entry in entries]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--manifest", type=Path, required=True)
    args = parser.parse_args()
    result = extract(args.package, args.output)
    args.manifest.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2))
