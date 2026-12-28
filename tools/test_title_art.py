"""Launcher art discovery is read-only and independent of setup eligibility."""
import base64
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

from test_setup_backend import image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "launcher"))
import title_art as art


def fake_menu(stream, offset, size, library):
    stream.seek(offset)
    data = stream.read(size)
    if data == b"bad":
        raise ValueError("Damaged menu")
    return {"background": data}


class TitleArtTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.assets = self.root / "assets"
        self.assets.mkdir()

    def test_add_replace_and_remove_renamed_iso(self):
        empty = art.refresh(self.root)
        self.assertEqual(set(empty), {"stamp"})
        path = self.assets / "My game.iSo"
        path.write_bytes(image({"LAYER01.arch02": b"menu"}))
        with patch.object(art, "read_menu", side_effect=fake_menu) as decode:
            valid = art.refresh(self.root, stamp=empty["stamp"])
            self.assertEqual(base64.b64decode(valid["background"]), b"menu")
            self.assertIsNone(art.refresh(self.root, stamp=valid["stamp"]))
            decode.assert_called_once()
            path.write_bytes(b"not a disc")
            damaged = art.refresh(self.root, stamp=valid["stamp"])
            self.assertEqual(set(damaged), {"stamp"})
            path.unlink()
            self.assertEqual(art.refresh(self.root, stamp=damaged["stamp"]), empty)
        self.assertEqual(list(self.root.iterdir()), [self.assets])
        self.assertFalse(list(self.assets.iterdir()))

    def test_active_before_selected_before_discovery(self):
        active = self.root / "launcher/active.json"
        active.parent.mkdir()
        generation = "assets/.installed/" + "b" * 32
        installed = self.root / generation / "Layer01.Arch02"
        loose = self.assets / "Disc 1/layer01.ARCH02"
        selected = self.root / "Other disc/Layer01.Arch02"
        for file in (installed, selected, loose):
            file.parent.mkdir(parents=True)
            file.write_bytes(file.parent.name.encode())
        with patch.object(art, "read_menu", side_effect=fake_menu):
            def shown(source=None):
                return base64.b64decode(art.refresh(self.root, source)["background"])
            self.assertEqual(shown(), b"Disc 1")
            self.assertEqual(shown(selected.parent), b"Other disc")
            active.write_text(json.dumps(dict(schema=1, title_id="534507EF", game=generation)))
            self.assertEqual(shown(selected.parent), b"b" * 32)
            installed.write_bytes(b"bad")
            self.assertEqual(shown(selected.parent), b"Other disc")
            active.write_text(json.dumps(dict(schema=1, title_id="534507EF", game="assets/../Other disc")))
            self.assertEqual(shown(), b"Disc 1")

    def test_incomplete_files_never_enable_native_art(self):
        (self.assets / "Layer01.Arch02").write_bytes(b"short")
        (self.assets / "Other.iso").write_bytes(image({"default.xex": b"fake"}))
        self.assertEqual(set(art.refresh(self.root)), {"stamp"})

    def test_discard_decode_if_source_changed(self):
        (self.assets / "Layer01.Arch02").write_bytes(b"menu")
        def during_decode(*args):
            (self.assets / "new.iso").write_bytes(b"new")
            return fake_menu(*args)
        with patch.object(art, "read_menu", side_effect=during_decode):
            self.assertIsNone(art.refresh(self.root))

    def test_redirected_folder_skipped(self):
        other = self.root / "elsewhere"
        other.mkdir()
        (other / "Layer01.Arch02").write_bytes(b"test")
        try:
            (self.assets / "link").symlink_to(other, target_is_directory=True)
        except OSError:
            self.skipTest("Symlink creation not available")
        with patch.object(art, "read_menu") as decode:
            self.assertEqual(set(art.refresh(self.root)), {"stamp"})
            decode.assert_not_called()


if __name__ == "__main__":
    unittest.main()
