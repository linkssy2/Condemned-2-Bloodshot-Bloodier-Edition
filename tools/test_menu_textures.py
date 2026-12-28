"""Optional RF disc tests compare every decoded pixel against the native artwork."""

import hashlib
import io
from pathlib import Path
import struct
import sys
import unittest
from unittest import mock
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from launcher import menu_textures
from tools import extract_xdvdfs

LAYER = ROOT / "assets/Layer01.Arch02"
ISO = ROOT / "Condemned 2 Bloodshot [RF].ISO"
DECODER = ROOT / ("out/build/multiplayer/native/Arch02.dll" if sys.platform == "win32"
                  else "out/build/linux-native/libArch02.so")

# SHA-256 of uncompressed RGBA, independent of zlib version. The reference
# background is the top 720 rows of the four original menu splice tiles.
IMAGES = {
    "background": (1280, 720, "236f2e0e1e0114fb598f54cd56103012463c4f6b4de4e82a5f280a0887d691c8"),
    "splatter": (256, 128, "2f7c34d44f39724d96e86e0d2b98b93e06806508ea9b43e03a11f353a3832561"),
    "marker": (128, 128, "b1fa22435d4ced252b74607c7b42d7176248458e1e3eec183e3a6ed0dbd0b862"),
    "brush": (256, 64, "b140b46487fd7431cd6e4f519d17debfb1dfb41bfaa0eaf01cfbec1ef0a48933"),
    "rule": (256, 32, "eed518ec8abdc29e823278624adcf4cfad66844fda52e6428103abb3f7ab09be"),
}


class MenuTextures(unittest.TestCase):
    def test_extent_and_decoder_path_validation(self):
        with mock.patch.object(menu_textures.ctypes, "CDLL") as load:
            for start, size, library in ((0, 100, DECODER), (-1, 2517228532, DECODER),
                                         (0, 2517228532, DECODER), (0, 2517228532, Path("relative"))):
                with self.assertRaises(ValueError):
                    menu_textures.read_menu(io.BytesIO(), start, size, library)
            load.assert_not_called()

    def test_bad_range_is_rejected_before_decoder_load(self):
        stream = mock.Mock()
        stream.seek.return_value = 2517228532
        stream.read.side_effect = lambda count: bytes(count)
        with mock.patch.object(menu_textures.ctypes, "CDLL") as load:
            with self.assertRaisesRegex(ValueError, "Unsupported"):
                menu_textures.read_menu(stream, 0, 2517228532, DECODER)
            stream.read.assert_called_once_with(22420)
            load.assert_not_called()

    def check_images(self, stream, start, size):
        source = mock.Mock(wraps=stream)
        images = menu_textures.read_menu(source, start, size, DECODER)
        self.assertEqual(sum(call.args[0] for call in source.read.call_args_list), 401824)
        self.assertEqual(images.keys(), IMAGES.keys())
        for key, png in images.items():
            width, height, expected = IMAGES[key]
            self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
            self.assertEqual(struct.unpack_from(">IIBB", png, 16), (width, height, 8, 6))
            length, = struct.unpack_from(">I", png, 33)
            rows = zlib.decompress(png[41:41 + length])
            stride = width * 4 + 1
            self.assertEqual(len(rows), stride * height)
            self.assertFalse(any(rows[::stride]))
            pixels = b"".join(rows[i + 1:i + stride] for i in range(0, len(rows), stride))
            self.assertEqual(hashlib.sha256(pixels).hexdigest(), expected, key)

    @unittest.skipUnless(LAYER.is_file() and DECODER.is_file(), "needs the owned Layer01 and decoder")
    def test_extracted(self):
        with LAYER.open("rb") as stream:
            self.check_images(stream, 0, LAYER.stat().st_size)

    @unittest.skipUnless(ISO.is_file() and DECODER.is_file(), "needs the owned RF ISO and decoder")
    def test_iso(self):
        with ISO.open("rb") as stream:
            files = extract_xdvdfs.inventory(stream, ISO.stat().st_size)["entries"]
            layer = next(row for row in files if row["path"].lower() == "layer01.arch02")
            self.assertGreater(layer["offset"], 0)
            self.check_images(stream, layer["offset"], layer["size"])


if __name__ == "__main__":
    unittest.main()
