"""Read Condemned 2's BDAG v6 database; emit its Xenon default bindings.

The input is the bounded extraction of database/yeti.gamedb from Layer01.Arch02.
All offsets and links are checked; the complete category/record stream must end
at EOF. This reads assets only and does not alter the game database.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path


def bindings(data):
    def words(offset, count):
        if offset < 0 or count < 0 or offset + count * 4 > len(data):
            raise ValueError("database word span out of bounds")
        return struct.unpack_from(f">{count}I", data, offset)

    magic, version, strings_size, category_count, record_count, _, attribute_count = words(0, 7)
    if magic != 0x42444147 or version != 6:
        raise ValueError("expected BDAG v6")
    string_end = 28 + strings_size
    attribute_end = string_end + attribute_count * 8

    def string(offset):
        offset += 28
        if not 28 <= offset < string_end:
            raise ValueError("database string offset out of bounds")
        end = data.index(b"\0", offset, string_end)
        return data[offset:end].decode("ascii")

    if words(attribute_end, 1)[0] != category_count:
        raise ValueError("category counts disagree")
    cursor = attribute_end + 4
    categories = []
    for _ in range(category_count):
        name, count, _ = words(cursor, 3)
        cursor += 12
        records = []
        for _ in range(count):
            position = cursor
            rec_name, value_count, attributes, attribute_index, _ = words(cursor, 5)
            cursor += 20
            if attribute_index + attributes > attribute_count:
                raise ValueError("attribute span out of bounds")
            values = words(cursor, value_count)
            cursor += value_count * 4
            records.append(dict(name=string(rec_name), position=position, values=values))
        categories.append(dict(name=string(name), records=records))
    if cursor != len(data) or sum(len(c["records"]) for c in categories) != record_count:
        raise ValueError("record count or EOF mismatch")

    def resolve(link):
        category, record = link >> 16, link & 65535
        if category >= len(categories) or record >= len(categories[category]["records"]):
            raise ValueError("record link out of bounds")
        return categories[category], categories[category]["records"][record]

    layouts = next(c for c in categories if c["name"] == "Profile/Inputs/Xenon/Bindings")
    result = []
    for layout in layouts["records"]:
        rows = []
        for link in layout["values"]:
            _, binding = resolve(link)
            command_category, command = resolve(binding["values"][0])
            if command_category["name"] != "Profile/Commands":
                raise ValueError("binding command points outside command category")
            inputs = []
            for input_link in binding["values"][1:]:
                input_category, button = resolve(input_link)
                if input_category["name"] != "Profile/Inputs/Xenon/Buttons":
                    raise ValueError("binding button points outside Xenon category")
                inputs.append(button["name"])
            rows.append(dict(command=command["name"], id=f"0x{command['values'][2]:02X}",
                             inputs=inputs, binding_file_offset=f"0x{binding['position']:08X}",
                             links=[f"0x{x:08X}" for x in binding["values"]]))
        result.append(dict(layout=layout["name"], rows=rows))
    return dict(sha256=hashlib.sha256(data).hexdigest(), categories=category_count,
                records=record_count, eof_checked=True, layouts=result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    result = bindings(args.database.read_bytes())
    args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(f"Checked {result['categories']} categories, {result['records']} records, exact EOF.")
