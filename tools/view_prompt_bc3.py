"""Render the production-untiled BC3 evidence as a PNG for pixel inspection."""
import pathlib
import struct
import sys
import zlib

path = pathlib.Path(sys.argv[1])
blocks = pathlib.Path(str(path) + '.bc3').read_bytes()
magic, dimensions, maximum, alpha = pathlib.Path(str(path) + '.alpha.pgm').read_bytes().split(b'\n', 3)
width, height = map(int, dimensions.split())
assert magic == b'P5' and maximum == b'255' and len(alpha) == width * height
assert len(blocks) == width * height
rgba = bytearray(width * height * 4)

def rgb565(value):
    return ((value >> 11) * 255 // 31, ((value >> 5) & 63) * 255 // 63, (value & 31) * 255 // 31)

for by in range(height // 4):
    for bx in range(width // 4):
        a, b, indices = struct.unpack_from('<HHI', blocks, (by * (width // 4) + bx) * 16 + 8)
        a, b = rgb565(a), rgb565(b)
        colors = [a, b, tuple((2 * x + y) // 3 for x, y in zip(a, b)), tuple((x + 2 * y) // 3 for x, y in zip(a, b))]
        for i in range(16):
            pixel = (by * 4 + i // 4) * width + bx * 4 + i % 4
            rgba[pixel * 4:pixel * 4 + 4] = bytes((*colors[(indices >> (i * 2)) & 3], alpha[pixel]))

def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

scanlines = b''.join(b'\0' + rgba[y * width * 4:(y + 1) * width * 4] for y in range(height))
png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', width, height, 8, 6, 0, 0, 0))
png += chunk(b'IDAT', zlib.compress(scanlines)) + chunk(b'IEND', b'')
pathlib.Path(str(path) + '.png').write_bytes(png)
