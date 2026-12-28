"""Embed the controller sheets and DualSense system symbols as lossless RLE pixels.

Standard library only. Alpha-weighted area resampling avoids dark fringes.
"""
import argparse
import base64
import hashlib
import math
from pathlib import Path
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
NAMES = (
    ("playstation", ("Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "L3", "R3", "Options", "Back", "DpadVertical", "DpadHorizontal", "StickLeft", "StickRight")),
    ("switch", ("B", "A", "Y", "X", "L", "R", "ZL", "ZR", "LS", "RS", "Plus", "Minus", "DpadVertical", "DpadHorizontal", "StickLeft", "StickRight")),
)


def read_png(path):
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Not a PNG")
    at, packed, dimensions = 8, bytearray(), None
    while at < len(data):
        size = struct.unpack_from(">I", data, at)[0]
        kind, body = data[at + 4:at + 8], data[at + 8:at + 8 + size]
        if zlib.crc32(kind + body) != struct.unpack_from(">I", data, at + 8 + size)[0]:
            raise ValueError("PNG CRC mismatch")
        if kind == b"IHDR":
            width, height, depth, color, compression, filtering, interlace = struct.unpack(">IIBBBBB", body)
            if (depth, color, compression, filtering, interlace) != (8, 6, 0, 0, 0):
                raise ValueError("Expected non-interlaced RGBA8 PNG")
            dimensions = width, height
        elif kind == b"IDAT":
            packed.extend(body)
        at += size + 12
    if not dimensions:
        raise ValueError("PNG dimensions missing")
    width, height = dimensions
    raw = zlib.decompress(packed)
    stride = width * 4
    if len(raw) != (stride + 1) * height:
        raise ValueError("PNG scanline size mismatch")
    pixels, previous = bytearray(), bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        mode, row = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        if mode > 4:
            raise ValueError("Unknown PNG filter")
        for x in range(stride):
            left, up, corner = row[x - 4] if x >= 4 else 0, previous[x], previous[x - 4] if x >= 4 else 0
            if mode == 1:
                predictor = left
            elif mode == 2:
                predictor = up
            elif mode == 3:
                predictor = (left + up) // 2
            elif mode == 4:
                p = left + up - corner
                distances = abs(p - left), abs(p - up), abs(p - corner)
                predictor = (left, up, corner)[distances.index(min(distances))]
            else:
                predictor = 0
            row[x] = (row[x] + predictor) & 255
        pixels.extend(row)
        previous = row
    return width, height, pixels


def write_png(path, width, height, rgba):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = b"".join(b"\0" + rgba[y * width * 4:(y + 1) * width * 4] for y in range(height))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def icon(width, height, rgba, column, row):
    x0, x1, y0, y1 = column * width // 4, (column + 1) * width // 4, row * height // 4, (row + 1) * height // 4
    visible = [(x, y) for y in range(y0, y1) for x in range(x0, x1) if rgba[(y * width + x) * 4 + 3] > 8]
    if not visible:
        raise ValueError("Empty button cell")
    left, right = min(x for x, _ in visible), max(x for x, _ in visible) + 1
    top, bottom = min(y for _, y in visible), max(y for _, y in visible) + 1
    # Keep two transparent pixels around the visible image for bilinear filtering.
    left, right, top, bottom = max(x0, left - 2), min(x1, right + 2), max(y0, top - 2), min(y1, bottom + 2)
    source_w, source_h = right - left, bottom - top
    factor = 60 / max(source_w, source_h)
    target_w, target_h = max(1, round(source_w * factor)), max(1, round(source_h * factor))
    output = bytearray(target_w * target_h * 4)
    for y in range(target_h):
        ya, yb = top + y * source_h / target_h, top + (y + 1) * source_h / target_h
        for x in range(target_w):
            xa, xb = left + x * source_w / target_w, left + (x + 1) * source_w / target_w
            totals, weight = [0., 0., 0., 0.], (xb - xa) * (yb - ya)
            for sy in range(int(ya), min(bottom, int(yb) + 1)):
                wy = max(0., min(yb, sy + 1) - max(ya, sy))
                for sx in range(int(xa), min(right, int(xb) + 1)):
                    w = wy * max(0., min(xb, sx + 1) - max(xa, sx))
                    pixel = rgba[(sy * width + sx) * 4:(sy * width + sx) * 4 + 4]
                    aw = pixel[3] * w
                    for c in range(3):
                        totals[c] += pixel[c] * aw
                    totals[3] += aw
            alpha = round(totals[3] / weight)
            rgb = [round(totals[c] / totals[3]) for c in range(3)] if alpha and totals[3] else [0, 0, 0]
            output[(y * target_w + x) * 4:(y * target_w + x) * 4 + 4] = bytes((*rgb, alpha))
    return target_w, target_h, bytes(output)


def dualsense_button(name):
    # In controller space Options leans right, Create (SDL Back) leans left.
    # Keep the marks above the buttons, with a dark edge for bright HUD scenes.
    if name == "Options":
        marks = [(5, y, 25, y) for y in (4.5, 11.5, 18.5)]
        button = (15, 31, 21, 50)
    else:
        marks = [(10.5, 8, 16, 16), (21, 4.5, 21, 14), (31.5, 8, 26, 16)]
        button = (21, 31, 15, 50)

    def distance(x, y, line):
        ax, ay, bx, by = line
        dx, dy = bx - ax, by - ay
        t = min(1, max(0, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy)))
        return math.hypot(x - ax - t * dx, y - ay - t * dy)

    width, height = 36, 60
    pixels = bytearray()
    for row in range(height):
        for column in range(width):
            x, y = column + .5, row + .5
            # Signed distances give a one-pixel antialiased silhouette and
            # a silver bevel on the lower edge of each pill.
            edge = min(distance(x, y, button) - 7.5, min(distance(x, y, line) for line in marks) - 2)
            alpha = round(255 * min(1, max(0, 2 - edge)))
            if not alpha:
                pixels.extend(bytes(4))
                continue
            shade = max(0, y - 29) + 44 * min(1, max(0, edge + 1.5)) if y > 21 else 0
            value = round(18 + (228 - shade) * min(1, max(0, .5 - edge)))
            pixels.extend((value, value + 2, value + 4, alpha))
    return width, height, bytes(pixels)


def rle(data):
    pixels = [data[i:i + 4] for i in range(0, len(data), 4)]
    output, at = bytearray(), 0
    while at < len(pixels):
        count = 1
        while at + count < len(pixels) and count < 128 and pixels[at + count] == pixels[at]:
            count += 1
        if count > 1:
            output.append(127 + count)
            output.extend(pixels[at])
        else:
            start = at
            at += 1
            while at < len(pixels) and at - start < 128 and not (at + 1 < len(pixels) and pixels[at] == pixels[at + 1]):
                at += 1
            output.append(at - start - 1)
            output.extend(b"".join(pixels[start:at]))
            continue
        at += count
    return output


def generate():
    sprites, hashes = [], []
    for name, names in NAMES:
        path = ROOT / "resources/prompts" / (name + ".png")
        width, height, rgba = read_png(path)
        hashes.append(f"// {path.name}: {hashlib.sha256(path.read_bytes()).hexdigest()}")
        prefix = "PS_" if name == "playstation" else "Switch_"
        for index, suffix in enumerate(names):
            sprite = (dualsense_button(suffix) if name == "playstation" and suffix in ("Options", "Back")
                      else icon(width, height, rgba, index % 4, index // 4))
            sprites.append((prefix + suffix, *sprite))
    for family, first in (("PS", 0), ("Switch", 16)):
        a, b = sprites[first + 6], sprites[first + 7]
        width, height = a[1] + b[1] + 6, max(a[2], b[2])
        pixels = bytearray(width * height * 4)
        for source, dx in ((a, 0), (b, a[1] + 6)):
            for y in range(source[2]):
                at = (((height - source[2]) // 2 + y) * width + dx) * 4
                pixels[at:at + source[1] * 4] = source[3][y * source[1] * 4:(y + 1) * source[1] * 4]
        sprites.append((family + "_Block", width, height, bytes(pixels)))
    data, entries = bytearray(), []
    for token, width, height, pixels in sprites:
        entries.append(f'    {{"{token}", {width}, {height}, {len(data)}}},')
        data.extend(pixels)
    packed = rle(data)
    encoded = base64.b85encode(packed + b"\0" * (-len(packed) % 4)).decode("ascii")
    lines = ["// Generated by tools/build_controller_prompt_art.py; do not hand edit.", *hashes,
             "#pragma once", "namespace condemned2::controller_art_data {",
             "struct Entry { const char* token; unsigned short width, height; unsigned offset; };",
             "inline constexpr Entry entries[] = {", *entries, "};",
             f"inline constexpr unsigned decoded_size = {len(data)}, packed_size = {len(packed)};",
             "inline constexpr char pixels[] ="]
    lines += ['    "' + encoded[i:i + 100].replace("?", "\\?") + '"' for i in range(0, len(encoded), 100)]
    lines += ["    ;", "}", ""]
    return "\n".join(lines), sprites


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args()
    header, sprites = generate()
    destination = ROOT / "src/common/controller_prompt_pixels.h"
    if args.check:
        if destination.read_text() != header:
            raise SystemExit("Controller prompt header is stale")
    else:
        destination.write_text(header, encoding="utf-8", newline="\n")
    if args.preview:
        width, height = 8 * 128, 5 * 128
        pixels = bytearray(width * height * 4)
        for i, (_, sw, sh, rgba) in enumerate(sprites):
            dx, dy = (i % 8) * 128 + (128 - sw) // 2, (i // 8) * 128 + (128 - sh) // 2
            for y in range(sh):
                at = ((dy + y) * width + dx) * 4
                pixels[at:at + sw * 4] = rgba[y * sw * 4:(y + 1) * sw * 4]
        write_png(args.preview, width, height, pixels)
    print(f"Verified {len(sprites)} sprites; embedded header {len(header)} bytes")
