"""Generate Condemned 2 Russian text and font ranges from the player's Layer01."""

import ctypes
import hashlib
import re
import struct

_SOURCE = "e8a81d2de5c8bf3d684ae0310493fdec11b0a3a628d0c975656db214f66bd710"
_GLYPHS = "5b10c15b8456f78928ca52f6df578766a3c06e3e63a49bf2619b41d3942fa591"
_HEADER = "97e4b20e492f4621c929f4202dcca32ce9bb24763db821cd8e2338a959d165ec"
_MOVES = "8e4d883536305f8605a70e105df661a0ddb591e39bb7edc573100c632429a334"
_BLOCK = 65536


def _read_glyphs(data):
    if hashlib.sha256(data).hexdigest() != _GLYPHS:
        raise ValueError("Missing or invalid Russian glyph data")
    glyphs = {}
    pos = 0
    while pos < len(data):
        code, advance, size = struct.unpack_from(">3H", data, pos)
        pos += 6
        glyphs[code] = (data[pos:pos + size], advance)
        pos += size
    return glyphs


def _extend_font(body, glyphs):
    # The four RF DefineFont3 tags all use narrow offsets, wide character codes,
    # a two-byte empty RECT per glyph, and no kerning pairs.
    count_at = 5 + body[4]
    count, = struct.unpack_from("<H", body, count_at)
    start = count_at + 2
    offsets = struct.unpack_from(f"<{count + 1}H", body, start)
    code_at = start + offsets[-1]
    codes = struct.unpack_from(f"<{count}H", body, code_at)
    metrics_at = code_at + 2 * count
    advances = struct.unpack_from(f"<{count}H", body, metrics_at + 6)
    records = {code: (body[start + offsets[i]:start + offsets[i + 1]], advances[i])
               for i, code in enumerate(codes)}
    records.update(glyphs)
    order = sorted(records)
    total = len(order)
    positions = [2 * (total + 1)]
    for code in order:
        positions.append(positions[-1] + len(records[code][0]))
    return b"".join((body[:count_at], struct.pack("<H", total),
                     struct.pack(f"<{total + 1}H", *positions),
                     b"".join(records[c][0] for c in order),
                     struct.pack(f"<{total}H", *order), body[metrics_at:metrics_at + 6],
                     struct.pack(f"<{total}H", *(records[c][1] for c in order)),
                     b"\x08\0" * total, b"\0\0"))


def patch_bundle(original: bytes, glyphs: bytes) -> bytes:
    """Return a new bundle. Never modify the verified source or the retail archive."""
    if hashlib.sha256(original).hexdigest() != _SOURCE:
        raise ValueError("Unsupported Condemned 2 interface bundle")
    return _patch_fonts(original, glyphs, 0)


def _patch_fonts(original, glyphs, base):
    added = _read_glyphs(glyphs)
    result = bytearray(original)
    # Bundle member payloads and DefineFont3 bodies in this exact disc revision.
    # Work backwards so all source offsets remain valid as the movies grow.
    for pos, tags in ((3499046, (26803, 109)), (3461762, (66,)), (3424611, (62,))):
        pos -= base
        size, = struct.unpack_from(">I", original, pos - 4)
        movie = bytearray(original[pos:pos + size])
        for start in tags:
            length, = struct.unpack_from("<I", movie, start - 4)
            body = _extend_font(movie[start:start + length], added)
            movie[start:start + length] = body
            struct.pack_into("<I", movie, start - 4, len(body))
        struct.pack_into("<I", movie, 4, len(movie))
        if base and len(tags) == 2:
            # Pad the bundle member outside the GFx file length, leaving all
            # compressed blocks after #54 byte-identical and directly reusable.
            growth = len(movie) - size
            movie.extend(bytes(_BLOCK - 2 * growth))
        struct.pack_into(">I", result, pos - 4, len(movie))
        result[pos:pos + size] = movie
    return bytes(result)


def _translate(original, strings):
    # BDKS v4 stores aligned UTF-8 keys, display strings, sound paths and index pairs.
    if not isinstance(strings, list) or len(strings) != 4091:
        raise ValueError("Expected 4091 Russian strings")
    data = bytearray(original[:127784])
    pos = len(data)
    for i, text in enumerate(strings):
        end = original.index(0, pos)
        if not isinstance(text, str) or len(text) > 4096 or "\0" in text or (not text) != (i == 5):
            raise ValueError(f"Invalid Russian string {i}")
        value = text.encode("utf-8")
        tokens = rb"%[0-9]+![^!]*!|%"
        if (len(value) > 4096 or
                sorted(re.findall(tokens, original[pos:end])) != sorted(re.findall(tokens, value))):
            raise ValueError(f"Invalid Russian size or placeholders in string {i}")
        data.extend(value)
        data.extend(bytes(4 - len(value) % 4))
        pos = (end + 4) & ~3
    data.extend(original[pos:])
    if len(data) > 1024 * 1024:
        raise ValueError("Russian database is too large")
    struct.pack_into(">I", data, 20, 429100 + len(data) - len(original))
    return data


def _decode(stream, offset, size, length, digest, unpack, cancel):
    stream.seek(offset)
    raw = stream.read(size)
    if hashlib.sha256(raw).hexdigest() != digest:
        raise ValueError("Invalid Layer01 language or interface data")
    out = bytearray()
    pos = 0
    while pos < size:
        cancel()
        count, = struct.unpack_from(">I", raw, pos)
        pos += 4
        expected = min(_BLOCK, length - len(out))
        block = ctypes.create_string_buffer(expected)
        if not unpack(raw[pos:pos + count], count, block, expected):
            raise ValueError("Failed to decode Layer01 language data")
        out.extend(block.raw)
        pos += (count + 3) & ~3
    return out


def _pack(data):
    # Same uncompressed Arch02 framing as the multiplayer ranges.
    packed = bytearray()
    for start in range(0, len(data), _BLOCK):
        block = data[start:start + _BLOCK]
        packed.extend(struct.pack(">I", 0xf0000000 | len(block)))
        packed.extend(block)
        packed.extend(bytes(-len(block) % 4))
    return packed


def generate(source, translations, glyphs, decoder, moves=None, cancel=lambda: None):
    """Return (ranges, virtual archive size). Caller verifies its bundled decoder."""
    if source.stat().st_size != 2517228532:
        raise ValueError("Unsupported Layer01 archive")
    with source.open("rb") as stream:
        header = bytearray(stream.read(83556))
        if hashlib.sha256(header).hexdigest() != _HEADER:
            raise ValueError("Unsupported Layer01 header")
        unpack = ctypes.CDLL(str(decoder.resolve(strict=True))).DecodeBlock
        unpack.argtypes = (ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t)
        english = _decode(stream, 2222476, 118996, 477212,
                          "2e0bf7fe93a305563ae9a68b66e95eaec93e57192acf68bb0f29a4e9f1846a55",
                          unpack, cancel)
        fonts = _decode(stream, 4434424, 108304, 3 * _BLOCK,
                        "ceeff596b6277b4e3bf246f2422978a69fb28d9733b760747b23166c3fd59a61",
                        unpack, cancel)

    database = _translate(english, translations)
    interface = _patch_fonts(fonts, glyphs, 52 * _BLOCK)
    # Each tuple uses physical disc offsets, independent of the virtual offsets
    # in the archive header. The MP moves and animations occupy disjoint records.
    edits = {6: (2222476, 2341472, _pack(database), len(database) - len(english)),
             46: (4434424, 4542728, _pack(interface), len(interface) - len(fonts))}
    ranges = []
    if moves is not None:
        if hashlib.sha256(moves).hexdigest() != _MOVES:
            raise ValueError("Unsupported multiplayer moves data")
        header[:] = moves[12:12 + len(header)]
        pos = 12 + len(header)
        while pos < len(moves):
            lo, hi, size = struct.unpack_from(">3I", moves, pos)
            pos += 12
            ranges.append((lo, hi, moves[pos:pos + size]))
            pos += size

    _, _, names, _, count = struct.unpack_from(">5I", header)
    delta = 0
    for index in range(count):
        entry = 48 + names + 32 * index + 4
        offset, packed, unpacked = struct.unpack_from(">3Q", header, entry)
        if offset:
            struct.pack_into(">Q", header, entry, offset + delta)
        if index in edits:
            lo, hi, content, growth = edits[index]
            change = len(content) - (hi - lo)
            struct.pack_into(">2Q", header, entry + 8, packed + change, unpacked + growth)
            ranges.append((lo, hi, content))
            delta += change

    ranges.append((0, len(header), header))
    output = bytearray()
    virtual = 2517228532
    for lo, hi, content in sorted(ranges):
        output.extend(struct.pack(">3I", lo, hi, len(content)))
        output.extend(content)
        virtual += len(content) - (hi - lo)
    return bytes(output), virtual
