"""Focused source-integrity and non-overwrite checks for local update tooling."""
from pathlib import Path
import hashlib
import os
import struct
import subprocess
import tempfile
import unittest

from extract import extract

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / "assets/base/default.xex"
PATCH = ROOT / "assets/update/default.xexp"
EXE = Path(os.environ.get("C2_TITLE_UPDATE_TOOL", ROOT / "out/tools/apply-title-update.exe"))


class UpdateTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(dir=ROOT / "out")
        self.directory = Path(self.temp.name)
        self.output = self.directory / "output.xex"

    def tearDown(self):
        self.temp.cleanup()

    def rejected(self, base=BASE, patch=PATCH, expected=""):
        result = subprocess.run([str(EXE), str(base), str(patch), str(self.output)],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn(expected, result.stderr)
        self.assertFalse(self.output.exists())

    def test_verified_output_matches_supported_image(self):
        result = subprocess.run([str(EXE), str(BASE), str(PATCH), str(self.output)],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(hashlib.sha256(self.output.read_bytes()).hexdigest(),
                         "89471c4a46b2efc94e7a8d5c8995cb1e6a821079f2810b642a4a27c11e880afc")

    def test_source_signature_mismatch(self):
        data = bytearray(BASE.read_bytes())
        security = struct.unpack_from(">I", data, 16)[0]
        data[security + 8] ^= 1
        source = self.directory / "wrong-source.xex"
        source.write_bytes(data)
        self.rejected(base=source, expected="SHA1 mismatch")

    def test_encrypted_patch_corruption(self):
        data = bytearray(PATCH.read_bytes())
        payload = struct.unpack_from(">I", data, 8)[0]
        data[payload + 128] ^= 1
        patch = self.directory / "bad-payload.xexp"
        patch.write_bytes(data)
        self.rejected(patch=patch, expected="SHA1 mismatch")

    def test_truncated_patch(self):
        patch = self.directory / "truncated.xexp"
        patch.write_bytes(PATCH.read_bytes()[:64])
        self.rejected(patch=patch, expected="range is invalid")

    def test_existing_output_preserved(self):
        self.output.write_bytes(b"preserve this file")
        result = subprocess.run([str(EXE), str(BASE), str(PATCH), str(self.output)],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn("refusing to overwrite", result.stderr)
        self.assertEqual(self.output.read_bytes(), b"preserve this file")

    def test_package_extraction_idempotent(self):
        package = ROOT / "TU_19KA1VF_0000004000000.00000000000G1"
        first = extract(package, self.directory)
        self.assertEqual(first, extract(package, self.directory))
        self.assertEqual((self.directory / "default.xexp").read_bytes(), PATCH.read_bytes())

    def test_changed_package_rejected(self):
        source = ROOT / "TU_19KA1VF_0000004000000.00000000000G1"
        data = bytearray(source.read_bytes())
        data[-1] ^= 1
        package = self.directory / "changed-tu"
        package.write_bytes(data)
        with self.assertRaisesRegex(ValueError, "SHA256"):
            extract(package, self.directory / "untrusted")
        self.assertFalse((self.directory / "untrusted").exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
