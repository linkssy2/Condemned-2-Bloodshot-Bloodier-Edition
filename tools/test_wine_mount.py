"""Wine mount regressions, with no real Z: drive or elevated access needed."""
import importlib.util
import io
from pathlib import Path, PureWindowsPath
import stat
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    "setup_backend", Path(__file__).resolve().parents[1] / "launcher/setup_backend.py")
backend = importlib.util.module_from_spec(spec)
spec.loader.exec_module(backend)


class WineMountTests(unittest.TestCase):
    home = PureWindowsPath(r"Z:\var\home")
    root = home / "armada/Documents/Bloodier"
    record = b"139 45 8:3 / /var/home rw - ext4 /dev/sda3 rw\n"

    def check(self, part=home, record=record, tag=0xa0000003, wine=True,
              mode=stat.S_IFDIR, root=root):
        dll = SimpleNamespace(ntdll=SimpleNamespace(wine_get_version=True) if wine else object())
        info = SimpleNamespace(st_mode=mode, st_file_attributes=0x410, st_reparse_tag=tag)
        with patch.object(backend, "DEFAULT_ROOT", root), \
                patch.object(backend, "sys", SimpleNamespace(platform="win32")), \
                patch.object(backend.ctypes, "windll", dll, create=True), \
                patch("builtins.open", return_value=io.BytesIO(record),
                      side_effect=OSError if record is None else None):
            return backend.wine_mount_ancestor(part, info)

    def test_wine_home_mount(self):
        self.assertTrue(self.check())

    def test_wine_drive_anchor(self):
        anchor = PureWindowsPath("Z:/")
        record = b"25 1 8:2 / / rw - ext4 /dev/sda2 rw\n"
        self.assertTrue(self.check(anchor, record))
        self.assertTrue(self.check(anchor, record, tag=0xa000000c, mode=stat.S_IFLNK))
        self.assertFalse(self.check(anchor, record, wine=False))
        self.assertFalse(self.check(anchor, self.record))
        self.assertFalse(self.check(anchor, None))
        self.assertFalse(self.check(PureWindowsPath("C:/"), record, root=PureWindowsPath("C:/Games")))
        self.assertFalse(self.check(self.home, record, tag=0xa000000c, mode=stat.S_IFLNK))

    def test_missing_or_different_mount(self):
        for record in (None, b"", b"broken", self.record.replace(b"home", b"home2")):
            self.assertFalse(self.check(record=record))

    def test_reject_redirects(self):
        self.assertFalse(self.check(wine=False))
        self.assertFalse(self.check(tag=0xa000000c))
        self.assertFalse(self.check(mode=stat.S_IFLNK))
        self.assertFalse(self.check(root=self.home))
        self.assertFalse(self.check(root=PureWindowsPath(r"C:\Games")))
        self.assertFalse(self.check(part=self.root / "assets"))

    def test_link_in_package_still_fails(self):
        info = SimpleNamespace(st_mode=stat.S_IFDIR, st_file_attributes=0x410,
                               st_reparse_tag=0xa0000003)
        with patch.object(Path, "lstat", return_value=info):
            with self.assertRaises(backend.SetupError):
                backend.no_links(Path.cwd() / "assets")


@unittest.skipUnless(backend.os.name == "nt", "Windows handles")
class WineIsoTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.iso = Path(temp.name) / "test.iso"
        self.iso.write_bytes(b"0123456789")

    def simulate(self, code=120, wine=True):
        error = backend.DirectAccessUnavailable("FileStorageInfo", code)
        reader = patch.object(backend, "direct_reader", side_effect=error)
        dll = SimpleNamespace(ntdll=SimpleNamespace(wine_get_version=True) if wine else object())
        wine_api = patch.object(backend.ctypes, "windll", dll)
        for item in (reader, wine_api):
            item.start()
            self.addCleanup(item.stop)

    def test_wine_iso_seek_read_and_close(self):
        self.simulate()
        with backend.iso_source(self.iso) as stream:
            stream.seek(3)
            self.assertEqual(stream.read(4), b"3456")
            stream.seek(-2, 2)
            self.assertEqual(stream.read(), b"89")
        self.assertTrue(stream.closed)
        self.assertEqual(self.iso.read_bytes(), b"0123456789")

    def test_native_error_120_still_fails(self):
        self.simulate(wine=False)
        with self.assertRaises(backend.DirectAccessUnavailable):
            with backend.iso_source(self.iso):
                self.fail()

    def test_permission_error_still_fails(self):
        self.simulate(code=5)
        with self.assertRaises(backend.DirectAccessUnavailable):
            with backend.iso_source(self.iso):
                self.fail()

    def test_verification_never_falls_back(self):
        self.simulate()
        with self.assertRaises(backend.DirectAccessUnavailable):
            backend.verify_file(self.iso, "0" * 64)

    def test_changed_iso_fails(self):
        self.simulate()
        with patch.object(backend, "fingerprint", side_effect=[[1], [2]]):
            with self.assertRaisesRegex(backend.SetupError, "ISO changed"):
                with backend.iso_source(self.iso):
                    pass


if __name__ == "__main__":
    unittest.main()
