"""Read the RF disc's five menu images in memory, without preparing the game."""

import ctypes
import hashlib
import struct
import zlib


# Layer01 byte offset, packed size, TEX offset in decoded blocks, width, height,
# SHA-256 of the packed range. Common.bndl has the strokes, Shell.bndl the rest.
_TEXTURES = {
    "splatter": (4298784, 22420, 14708, 256, 128, "b4ab6e92289c40d0090235dad11d8771da46f36f170e5c38c3dae42006ec0c54"),
    "rule": (4343200, 18372, 48016, 256, 32, "a8b737f0bfba3fd394c96e2aa6faeb9e094f6a51c801652c7441f903b8f2fddb"),
    "brush": (4382280, 7676, 15668, 256, 64, "59b0aceda0d5a00a5b58752b5f15eeee533d76d54b2020e821b762b36df87868"),
    "marker": (15722980, 9956, 11796, 128, 128, "8eb5382ec8c1e794bfc2dca96e61b1fe048fe1800a7e137964a93c46f33dba2d"),
    "bg4": (15786084, 34420, 46004, 256, 256, "65b4c7d6862ac28ab14dc47645d06911711fd093f674ae2fb973b8bcb6034b46"),
    "bg2": (16308012, 63496, 48644, 256, 512, "ce6605d48c02862791c8dfe806c7d447a9873de5af45a89c003e8f9abbaa1e48"),
    "bg3": (16715636, 78780, 49844, 1024, 256, "cf58f38ee31a618c0ec946a3cd33364c023f8baf85a8021b8ee2531239947fe3"),
    "bg1": (17434320, 166704, 50684, 1024, 512, "a0a0cbdf473fa6119eee22f0c2ae7c058a82e1b0f168f3c6aa2bd890cfb658da"),
}


def _unpack(data, decode):
    # All selected archive blocks expand to exactly 64 KiB.
    output = bytearray()
    block = ctypes.create_string_buffer(65536)
    pos = 0
    while pos < len(data):
        length, = struct.unpack_from(">I", data, pos)
        pos += 4
        if not decode(data[pos:pos + length], length, block, 65536):
            raise ValueError("Cannot decode menu block")
        output.extend(block.raw)
        pos += (length + 3) & ~3
    return output


def _tiled(x, y, pitch, log):
    # Xenos 32 x 32 macrotiles. All eight textures use their width as the pitch.
    macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (log + 7)
    micro = ((x & 7) + ((y & 6) << 2)) << log
    off = macro + ((micro & ~15) << 1) + (micro & 15) + ((y & 8) << (3 + log)) + ((y & 1) << 4)
    bank = (((y & 8) >> 2) + (x >> 3)) & 3
    return ((off & ~511) << 3) + ((off & 448) << 2) + (off & 63) + ((y & 16) << 7) + (bank << 6)


def _colors(a, b, bc3):
    def rgb(v):
        return (v >> 11) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31
    left, right = rgb(a), rgb(b)
    def mix(i, j):
        return bytes((i*x + j*y) // (i+j) for x, y in zip(left, right)) + b"\xff"
    if bc3 or a > b:
        return bytes((*left, 255)), bytes((*right, 255)), mix(2, 1), mix(1, 2)
    return bytes((*left, 255)), bytes((*right, 255)), mix(1, 1), bytes(4)


def _alpha(data, pos):
    a, b = data[pos], data[pos + 1]
    n = 7 if a > b else 5
    table = [a, b] + [((n-i)*a + i*b) // n for i in range(1, n)] + [0, 255]
    bits = int.from_bytes(data[pos + 2:pos + 8], "little")
    return bytes(table[(bits >> i) & 7] for i in range(0, 48, 3))


def _draw(raw, tex, width, height, canvas, stride, x0=0, y0=0):
    fetch, fmt, dimensions = struct.unpack_from(">3I", raw, tex + 28)
    bc3 = fmt & 63 == 20
    if (fmt & 63 not in (18, 20) or fmt >> 6 & 3 != 1 or
            ((fetch >> 22) & 511) * 32 != width or
            (dimensions & 8191) + 1 != width or ((dimensions >> 13) & 8191) + 1 != height):
        raise ValueError("Unexpected menu texture")
    blocks = raw[tex + 52:]
    blocks[::2], blocks[1::2] = blocks[1::2], blocks[::2]
    palettes = {}
    for by in range(min(height, len(canvas) // stride - y0) // 4):
        dest = (y0 + by * 4) * stride + x0 * 4 + 1
        for bx in range(width // 4):
            pos = _tiled(bx, by, width // 4, 4 if bc3 else 3)
            a, b, ids = struct.unpack_from("<HHI", blocks, pos + (8 if bc3 else 0))
            colors = palettes.get((a, b))
            if colors is None:
                palettes[a, b] = colors = _colors(a, b, bc3)
            if bc3:
                alpha = _alpha(blocks, pos)
            at = dest + bx * 16
            for line in range(4):
                canvas[at:at + 16] = (colors[ids & 3] + colors[(ids >> 2) & 3] +
                                      colors[(ids >> 4) & 3] + colors[(ids >> 6) & 3])
                if bc3:
                    canvas[at + 3:at + 16:4] = alpha[4*line:4*line + 4]
                at += stride
                ids >>= 8


def _png(width, height, rows):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
            chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def read_menu(stream, offset, size, library):
    """Return PNG bytes by menu role. The caller supplies the bundled Arch02 decoder."""
    if (not library.is_absolute() or offset < 0 or size != 2517228532 or
            offset + size > stream.seek(0, 2)):
        raise ValueError("Invalid Layer01 source or decoder path")
    packed = {}
    for key, (start, length, _, _, _, digest) in _TEXTURES.items():
        stream.seek(offset + start)
        data = stream.read(length)
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError("Unsupported Layer01 menu data")
        packed[key] = data

    decode = ctypes.CDLL(str(library)).DecodeBlock
    decode.argtypes = (ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t)
    # Shape 457 uses four native tiles. Crop its lower 48 pixels at the stage edge.
    origins = {"bg1": (0, 0), "bg2": (1024, 0), "bg3": (0, 512), "bg4": (1024, 512)}
    stride = 1280 * 4 + 1  # PNG filter byte precedes each RGBA scanline.
    background = bytearray(stride * 720)
    images = {}
    for key, data in packed.items():
        _, _, tex, width, height, _ = _TEXTURES[key]
        raw = _unpack(data, decode)
        if key in origins:
            _draw(raw, tex, width, height, background, stride, *origins[key])
        else:
            canvas = bytearray((width * 4 + 1) * height)
            _draw(raw, tex, width, height, canvas, width * 4 + 1)
            images[key] = _png(width, height, canvas)
    images["background"] = _png(1280, 720, background)
    return images
