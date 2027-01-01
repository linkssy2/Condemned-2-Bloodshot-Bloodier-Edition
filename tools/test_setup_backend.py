"""Installer regression: synthetic discs and isolated portable folders only."""
import hashlib
from contextlib import contextmanager
import errno
import importlib.util
import io
import json
import os
import shutil
import signal
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("setup_backend", ROOT / "launcher/setup_backend.py")
backend = importlib.util.module_from_spec(spec); spec.loader.exec_module(backend)
REAL_GAME_RUNNING = backend.game_running
sha = lambda data: hashlib.sha256(data).hexdigest()
BASE, UPDATED, PATCH, TU = b"XEX2original", b"XEX2updated", b"patch", b"LIVEfixture"
FILES = {"default.xex": BASE, "Layer01.Arch02": b"original archive" * 81, "autoexec.cfg": b"original config"}
CACHE = struct.pack("<IIQQII", 0x4C495844, 2, 1, 2, 8, 0) + b"DXBCtest"


def image(files=FILES):
    result = bytearray(40 * 2048)
    result[32*2048:32*2048+20] = backend.disc.MAGIC
    result[33*2048-20:33*2048] = backend.disc.MAGIC
    struct.pack_into("<II", result, 32*2048+20, 33, 2048)
    for index, (name, data) in enumerate(files.items()):
        start = 33*2048 + index*128
        struct.pack_into("<HHIIBB", result, start, 0, (index+1)*32 if index+1<len(files) else 0,
                         34+index, len(data), 0x20, len(name))
        result[start+14:start+14+len(name)] = name.encode("ascii")
        result[(34+index)*2048:(34+index)*2048+len(data)] = data
    return result


class FileVerificationTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "out").mkdir(exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=ROOT / "out" if os.name == "nt" else None)
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name) / "readback.bin"
        self.path.write_bytes(b"verified file bytes")
        self.expected = sha(self.path.read_bytes())

    def test_normal_match_avoids_direct_read(self):
        with patch.object(backend, "direct_hash", side_effect=AssertionError("unneeded fallback")):
            self.assertTrue(backend.verify_file(self.path, self.expected))

    @unittest.skipUnless(os.name == "nt", "Windows bounded readback recovery")
    def test_transient_mismatch_requires_fresh_locked_normal_read(self):
        streams = []
        def normal(stream, cancel):
            streams.append(stream)
            with self.assertRaises(OSError): self.path.write_bytes(b"writer must be blocked")
            with self.assertRaises(OSError): self.path.unlink()
            return "a" * 64 if len(streams) == 1 else self.expected
        def direct(stream, cancel):
            self.assertIs(stream, streams[0])
            return self.expected
        with patch.object(backend, "digest", side_effect=normal) as buffered, \
             patch.object(backend, "direct_hash", side_effect=direct) as unbuffered:
            self.assertTrue(backend.verify_file(self.path, self.expected))
            self.assertEqual(buffered.call_count, 2); self.assertEqual(unbuffered.call_count, 1)
        self.assertIsNot(streams[0], streams[1])
        self.assertTrue(all(stream.closed for stream in streams))
        self.assertEqual(backend.file_hash(self.path), self.expected)

    @unittest.skipUnless(os.name == "nt", "Windows bounded readback recovery")
    def test_persistent_or_divergent_reads_never_pass(self):
        for normal, direct, calls in (("a" * 64, self.expected, 2), ("a" * 64, "b" * 64, 1)):
            with self.subTest(direct=direct), patch.object(backend, "digest", return_value=normal) as buffered, \
                 patch.object(backend, "direct_hash", return_value=direct) as unbuffered:
                with self.assertRaisesRegex(backend.SetupError, "[Ii]nconsistent|not yet consistent"):
                    backend.verify_file(self.path, self.expected)
                self.assertEqual(buffered.call_count, calls); self.assertEqual(unbuffered.call_count, 1)
            self.assertEqual(backend.file_hash(self.path), self.expected)

    @unittest.skipUnless(os.name == "nt", "Windows bounded readback recovery")
    def test_confirmed_bad_bytes_return_false(self):
        self.path.write_bytes(b"actually corrupted")
        with patch.object(backend, "direct_hash", wraps=backend.direct_hash) as direct:
            self.assertFalse(backend.verify_file(self.path, self.expected))
            self.assertEqual(direct.call_count, 1)

    @unittest.skipUnless(os.name == "nt", "Windows bounded readback recovery")
    def test_direct_failure_and_identity_change_fail_closed(self):
        with patch.object(backend, "digest", return_value="a" * 64), \
             patch.object(backend, "direct_hash", side_effect=OSError("read failed")):
            with self.assertRaisesRegex(OSError, "read failed"):
                backend.verify_file(self.path, self.expected)
        with patch.object(backend, "digest", return_value=self.expected), \
             patch.object(backend, "fingerprint", side_effect=[[1], [2]]):
            with self.assertRaisesRegex(backend.SetupError, "changed while checking"):
                backend.verify_file(self.path, self.expected)
        with patch.object(backend, "digest", return_value="a" * 64), \
             patch.object(backend, "direct_hash", return_value=self.expected), \
             patch.object(backend, "fingerprint", side_effect=[[1], [1], [2]]):
            with self.assertRaisesRegex(backend.SetupError, "changed while checking"):
                backend.verify_file(self.path, self.expected)
        self.assertEqual(backend.file_hash(self.path), self.expected)

    @unittest.skipUnless(os.name == "nt", "Native Windows non-buffered I/O")
    def test_native_direct_full_hash_including_nonsector_tails(self):
        for length in (0, 1, 511, 512, 513, 4095, 4096, 4097, backend.CHUNK + 103):
            with self.subTest(length=length):
                data = (bytes(range(256)) * ((length + 255) // 256))[:length]
                self.path.write_bytes(data)
                before = self.path.stat()
                with backend.source_file(self.path) as stream:
                    stream.seek(length)  # ReOpenFile must read independently from offset zero.
                    self.assertEqual(backend.direct_hash(stream), sha(data))
                self.assertEqual(self.path.stat().st_mtime_ns, before.st_mtime_ns)
                self.assertEqual(self.path.read_bytes(), data)

    @unittest.skipUnless(os.name == "nt", "Native Windows non-buffered cancellation/locking")
    def test_native_direct_cancel_releases_handle_and_preserves_bytes(self):
        self.path.write_bytes(b"x" * (backend.CHUNK * 2 + 17))
        expected = backend.file_hash(self.path); calls = 0
        def cancel():
            nonlocal calls
            calls += 1
            with self.assertRaises(OSError): self.path.write_bytes(b"blocked")
            if calls == 3: raise backend.Cancelled("cancelled")
        with backend.source_file(self.path) as stream:
            with self.assertRaises(backend.Cancelled): backend.direct_hash(stream, cancel)
        self.assertEqual(calls, 3); self.assertEqual(backend.file_hash(self.path), expected)
        self.path.rename(self.path.with_suffix(".released"))  # No leaked read handle.

    def test_cancel_before_verification(self):
        def cancel(): raise backend.Cancelled("cancelled")
        with patch.object(backend, "digest", side_effect=AssertionError("read after cancellation")):
            with self.assertRaises(backend.Cancelled): backend.verify_file(self.path, self.expected, cancel)

    @unittest.skipUnless(os.name == "nt", "Native Windows arbitrary direct reads")
    def test_native_direct_seek_chunk_sector_straddles_and_eof(self):
        data = (bytes(range(251)) * ((backend.CHUNK + 437) // 251 + 1))[:backend.CHUNK + 437]
        self.path.write_bytes(data)
        with backend.source_file(self.path) as source:
            source.seek(77)
            with backend.direct_reader(source) as reader:
                self.assertEqual(reader.fileno(), source.fileno())
                self.assertEqual(backend.fingerprint(reader), backend.fingerprint(source))
                for start, count in ((0, 0), (1, 1), (509, 9), (4093, 13), (32765, 12),
                                     (backend.CHUNK - 7, 19), (17, backend.CHUNK + 19),
                                     (len(data) - 5, 99), (len(data) + 7, 16)):
                    reader.seek(start)
                    self.assertEqual(reader.read(count), data[start:start + count])
                    self.assertEqual(reader.tell(), start + len(data[start:start + count]))
                self.assertEqual(reader.seek(-23, os.SEEK_END), len(data) - 23)
                self.assertEqual(reader.read(), data[-23:]); self.assertEqual(reader.read(), b"")
                reader.seek(-10, os.SEEK_CUR); self.assertEqual(reader.read(-1), data[-10:])
                with self.assertRaises(ValueError): reader.seek(-1)
                with self.assertRaises(ValueError): reader.seek(0, 9)
            with self.assertRaises(ValueError): reader.read(1)
            with self.assertRaises(ValueError): reader.seek(0)
            self.assertEqual(source.tell(), 77)

    @unittest.skipUnless(os.name == "nt", "Native Windows large metadata direct reads")
    def test_native_direct_large_read_and_internal_cancellation(self):
        chunk = bytes(range(256)) * (backend.CHUNK // 256)
        with self.path.open("wb") as output:
            for _ in range(64): output.write(chunk)
            output.write(b"tail")
        with backend.source_file(self.path) as source, backend.direct_reader(source) as reader:
            reader.seek(3)
            actual = reader.read(64 * backend.CHUNK)
            self.assertEqual(sha(actual), sha((chunk * 64 + b"tail")[3:3 + 64 * backend.CHUNK]))
            self.assertEqual(reader.read(), b"l")
        calls = 0
        def cancel():
            nonlocal calls
            calls += 1
            if calls == 3: raise backend.Cancelled("cancelled inside large read")
        with backend.source_file(self.path) as source, backend.direct_reader(source, cancel) as reader:
            with self.assertRaises(backend.Cancelled): reader.read(64 * backend.CHUNK)
        self.assertEqual(calls, 3)
        self.path.rename(self.path.with_suffix(".closed"))

    @unittest.skipUnless(os.name == "nt", "Native Windows direct offsets beyond 4 GiB")
    def test_native_direct_sparse_offset_beyond_4gib(self):
        import msvcrt
        kernel = backend.ctypes.WinDLL("kernel32", use_last_error=True)
        ioctl = kernel.DeviceIoControl
        ioctl.argtypes = [backend.ctypes.c_void_p, backend.ctypes.c_uint32, backend.ctypes.c_void_p,
                          backend.ctypes.c_uint32, backend.ctypes.c_void_p, backend.ctypes.c_uint32,
                          backend.ctypes.POINTER(backend.ctypes.c_uint32), backend.ctypes.c_void_p]
        ioctl.restype = backend.ctypes.c_int
        offset = 2 ** 32 + 37; payload = bytes(range(251)) * 33
        with self.path.open("wb") as output:
            returned = backend.ctypes.c_uint32()
            if not ioctl(msvcrt.get_osfhandle(output.fileno()), 0x900C4, None, 0, None, 0, backend.ctypes.byref(returned), None):
                self.skipTest("Fixture filesystem does not support sparse files")
            output.seek(offset); output.write(payload)
        with backend.source_file(self.path) as source, backend.direct_reader(source) as reader:
            reader.seek(offset - 13)
            self.assertEqual(reader.read(64), bytes(13) + payload[:51])
            reader.seek(offset + 507)
            self.assertEqual(reader.read(), payload[507:])

    @unittest.skipUnless(os.name == "nt", "Windows direct access fails closed")
    def test_direct_reader_unavailable_does_not_fall_back(self):
        with backend.source_file(self.path) as source:
            kernel = Mock()
            kernel.GetFileInformationByHandleEx.return_value = 0
            with patch.object(backend.ctypes, "WinDLL", return_value=kernel):
                with self.assertRaisesRegex(backend.SetupError, "direct file access is unavailable"):
                    with backend.direct_reader(source): self.fail("unexpected reader")
            kernel.ReOpenFile.assert_not_called()
        self.assertEqual(backend.file_hash(self.path), self.expected)


class SetupTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "out").mkdir(exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=ROOT / "out" if os.name == "nt" else None)
        self.folder = Path(self.temp.name)
        self.root = self.folder / "portable"; self.root.mkdir()
        # Existing installations keep their metadata location throughout recovery.
        (self.root / ".launcher").mkdir()
        self.external = self.folder / "sources"; self.external.mkdir()
        self.iso = self.external / "owned.iso"; self.iso.write_bytes(image())
        self.tu = self.external / "update.bin"; self.tu.write_bytes(TU)
        self.expected = {name.casefold(): dict(path=name, size=len(data), sha256=sha(data)) for name, data in FILES.items()}
        self.patches = [patch.object(backend, "expected_files", return_value=self.expected),
                        patch.object(backend, "TU_SHA", sha(TU)), patch.object(backend, "PATCH_SHA", sha(PATCH)),
                        patch.object(backend, "UPDATED_SHA", sha(UPDATED)), patch.object(backend, "game_running", return_value=False),
                        patch.object(backend.update, "extract", side_effect=self.extract_update)]
        for item in self.patches: item.start()
        for name in (backend.PATCHER, backend.SHADER_PREP, backend.RUNTIME):
            path=self.root/name; path.parent.mkdir(parents=True, exist_ok=True); path.write_bytes(Path("/usr/bin/true").read_bytes() if backend.LINUX else b"bundled helper")
            if backend.LINUX: path.chmod(0o755)
        if backend.LINUX:
            for name in ("xex_recomp", "clang++", "ld.lld"):
                path=self.root/"compiler"/name;path.parent.mkdir(parents=True,exist_ok=True)
                shutil.copyfile("/usr/bin/true",path);path.chmod(0o755)
        self.events=[]
        self.service=backend.Backend(self.root, reporter=lambda event, message="", **data: self.events.append(dict(event=event,message=message,**data)))
        self.service.run_helper=self.helper
        self.helpers=[]
        for name in ("settings.toml", "saves/user.sav", "hdd/Content/profile.dat"):
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b"preserve user data")

    def tearDown(self):
        for item in reversed(self.patches): item.stop()
        self.temp.cleanup()

    def extract_update(self, source, output):
        self.assertEqual(source.read_bytes(), TU)
        output.mkdir(parents=True, exist_ok=True)
        (output/"default.xexp").write_bytes(PATCH)

    def helper(self, command, phase, log):
        self.helpers.append(phase)
        if phase=="updating": Path(command[3]).write_bytes(UPDATED)
        if phase=="shaders":
            output=Path(command[-1]);(output/"cache").mkdir(parents=True)
            (output/"cache/shaders.bin").write_bytes(CACHE)
            backend.atomic_json(output/"shader-preparation.json",dict(schema=1,scope="guest-dxil"))
        if phase=="compiling": (self.service.runtime_root/backend.GAME_CODE).write_bytes(Path("/usr/bin/true").read_bytes() if backend.LINUX else b"prepared game code")

    def prepare(self): return self.service.prepare(self.iso,self.tu)

    def extracted_folder(self, destination=None, upper=False):
        folder = destination or self.external / "extracted disc"
        for name, data in FILES.items():
            path = folder / (name.upper() if upper else name)
            path.parent.mkdir(parents=True, exist_ok=True); path.write_bytes(data)
        return folder

    def test_extracted_folder_copies_verified_files_and_preserves_source(self):
        folder = self.extracted_folder(upper=True)
        nested = folder / "GAME" / "nested.bin"; nested.parent.mkdir(); nested.write_bytes(b"nested asset")
        self.expected["game/nested.bin"] = dict(path="game/nested.bin", size=12, sha256=sha(b"nested asset"))
        (folder / "unrelated.txt").write_bytes(b"do not import")
        before = {p.relative_to(folder): p.read_bytes() for p in folder.rglob("*") if p.is_file()}
        status = self.service.status(folder, self.tu)
        self.assertTrue(status["iso"]["valid"]); self.assertEqual(status["iso"]["kind"], "folder")
        self.assertFalse((self.root / "assets").exists())
        with patch.object(self.service, "inspect_iso", side_effect=AssertionError("folder must not read an ISO")):
            self.assertTrue(self.service.prepare(folder, self.tu)["ready"])
        stage = self.root / self.active()["game"]
        self.assertEqual((stage / "game/nested.bin").read_bytes(), b"nested asset")
        self.assertFalse((stage / "unrelated.txt").exists())
        self.assertEqual(before, {p.relative_to(folder): p.read_bytes() for p in folder.rglob("*") if p.is_file()})
        manifest = backend.read_json(stage / ".setup-manifest.json")
        self.assertEqual(manifest["source_kind"], "folder"); self.assertEqual(manifest["iso"], str(folder))
        self.assertEqual(self.service.discover("iso"), folder)
        self.assertTrue(self.service.install_state(deep=True)["ready"]); self.assert_userdata()

    def test_extracted_folder_discovery_direct_nested_and_ambiguous(self):
        folder = self.extracted_folder(self.root / "assets" / "disc", upper=True)
        self.assertEqual(self.service.discover("iso"), folder)
        self.extracted_folder(self.root / "assets")
        with self.assertRaisesRegex(backend.SetupError, "More than one"):
            self.service.discover("iso")
        self.assertEqual(self.service.discover("iso", folder), folder)
        (folder / "DEFAULT.XEX").unlink()
        self.assertEqual(self.service.discover("iso"), self.root / "assets")
        (self.root / "assets" / "disc.iso").write_bytes(self.iso.read_bytes())
        with self.assertRaisesRegex(backend.SetupError, "More than one"):
            self.service.discover("iso")

    def test_incomplete_or_wrong_extracted_disc_rejected_before_installation(self):
        folder = self.extracted_folder()
        (folder / "autoexec.cfg").unlink()
        with self.assertRaisesRegex(backend.SetupError, "incomplete"):
            self.service.prepare(folder, self.tu)
        self.assertFalse((self.root / "assets/.installed").exists())
        self.extracted_folder(); (folder / "default.xex").write_bytes(b"XEX2modified")
        with self.assertRaisesRegex(backend.SetupError, "supported Condemned 2 edition"):
            self.service.prepare(folder, self.tu)
        self.assertEqual(self.helpers, [])

    def test_corrupt_extracted_archive_preserves_existing_install_and_source(self):
        self.prepare(); active = (self.service.state / "active.json").read_bytes()
        folder = self.extracted_folder()
        archive = folder / "Layer01.Arch02"; archive.write_bytes(b"!" * archive.stat().st_size)
        with self.assertRaisesRegex(backend.SetupError, "Disc file failed verification"):
            self.service.prepare(folder, self.tu)
        self.assertEqual((self.service.state / "active.json").read_bytes(), active)
        self.assertEqual(archive.read_bytes(), b"!" * len(FILES["Layer01.Arch02"]))
        self.assertTrue(self.service.install_state(deep=True)["ready"]); self.assert_userdata()

    def test_extracted_source_size_change_during_import_is_rejected(self):
        folder = self.extracted_folder(); pending = self.service.pending_stage
        def change_source():
            stage = pending(); (folder / "Layer01.Arch02").write_bytes(b"changed")
            return stage
        with patch.object(self.service, "pending_stage", side_effect=change_source):
            with self.assertRaisesRegex(backend.SetupError, "Extracted source changed"):
                self.service.prepare(folder, self.tu)
        self.assertFalse((self.service.state / "active.json").exists()); self.assert_userdata()

    def test_extracted_copy_cancellation_resumes_safely(self):
        folder = self.extracted_folder()
        with patch.object(backend.CheckedReader, "read", side_effect=backend.Cancelled("cancelled")):
            with self.assertRaises(backend.Cancelled): self.service.prepare(folder, self.tu)
        self.assertFalse((self.service.state / "active.json").exists())
        self.assertFalse(list((self.root / "assets").rglob(".xdvdfs-*")))
        self.assertTrue(self.service.prepare(folder, self.tu)["ready"])
        self.assertEqual((folder / "default.xex").read_bytes(), BASE); self.assert_userdata()

    @unittest.skipUnless(backend.LINUX, "Case collisions and symlinks on Linux")
    def test_extracted_case_collision_and_redirected_file_rejected(self):
        folder = self.extracted_folder(); (folder / "DEFAULT.XEX").write_bytes(BASE)
        with self.assertRaisesRegex(backend.SetupError, "Ambiguous"):
            self.service.prepare(folder, self.tu)
        (folder / "DEFAULT.XEX").unlink(); (folder / "autoexec.cfg").unlink()
        (folder / "autoexec.cfg").symlink_to(self.iso)
        with self.assertRaisesRegex(backend.SetupError, "linked or redirected"):
            self.service.prepare(folder, self.tu)
        self.assertFalse((self.service.state / "active.json").exists())

    def active(self): return backend.read_json(self.root/".launcher/active.json")

    def assert_userdata(self):
        for name in ("settings.toml", "saves/user.sav", "hdd/Content/profile.dat"):
            self.assertEqual((self.root/name).read_bytes(),b"preserve user data")

    def test_fresh_install_uses_visible_launcher_folder_and_launches(self):
        (self.root / ".launcher").rmdir()
        self.service = backend.Backend(self.root, reporter=lambda *args, **kwargs: None)
        self.service.run_helper = self.helper
        self.assertEqual(self.service.state, self.root / "launcher")
        self.assertFalse(self.service.state.exists())  # Status construction does not create metadata.
        self.assertTrue(self.prepare()["ready"])
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        self.assertFalse((self.root / ".launcher").exists())
        self.assertTrue((self.service.state / "active.json").is_file())
        self.assertTrue((self.service.state / "logs").is_dir())
        real_popen = backend.subprocess.Popen
        def intercept(command, *args, **kwargs):
            return type("Child", (), {"pid": 321})() if command == [str(self.root / backend.RUNTIME)] else real_popen(command, *args, **kwargs)
        with patch.object(backend.subprocess, "Popen", side_effect=intercept):
            self.assertEqual(self.service.launch()["pid"], 321)
        self.assert_userdata()

    @unittest.skipIf(backend.LINUX, "Windows portable layout")
    def test_fresh_organized_install_uses_visible_launcher_metadata(self):
        self.organized_windows()
        (self.root / ".launcher").rename(self.root / "launcher")
        self.service = backend.Backend(self.root, reporter=lambda *args, **kwargs: None)
        self.service.run_helper = self.helper
        self.assertTrue(self.service.organized); self.assertEqual(self.service.state, self.root / "launcher")
        self.assertTrue(self.prepare()["ready"])
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        self.assertEqual({p.name for p in self.root.iterdir()}, {"assets", "game", "support", "launcher"})
        for name in ("settings.toml", "saves/user.sav", "hdd/Content/profile.dat"):
            self.assertEqual((self.root / "game" / name).read_bytes(), b"preserve user data")

    def community_fixture(self):
        self.organized_windows()
        archives = {"moves": FILES["Layer01.Arch02"], "hands": b"second archive"}
        self.iso.write_bytes(image({**FILES, "Layer02.Arch02": archives["hands"]}))
        self.expected["layer02.arch02"] = dict(path="Layer02.Arch02", size=len(archives["hands"]),
                                                sha256=sha(archives["hands"]))
        folder = self.root / "support/payload/multiplayer"
        folder.mkdir(parents=True)
        payload = {"start.py": b"", "gameplay.py": b"", "overlay_edits.json": b"{}", "Arch02.dll": b"fixture",
                   "overlays.py": b"def generate(name, source, cancel):\n    cancel()\n    return name.encode() + source.read_bytes()\n"}
        for name, data in archives.items():
            payload[name + ".json"] = json.dumps(dict(source=sha(data), patch=sha(name.encode() + data))).encode()
        files = []
        for name, data in payload.items():
            path = folder / name
            path.write_bytes(data)
            files.append(dict(path=path.relative_to(self.root).as_posix(), sha256=sha(data)))
        backend.atomic_json(self.root / "support/package-manifest.json", dict(schema=1, files=files))
        return folder, self.service.state / "multiplayer"

    @unittest.skipIf(backend.LINUX, "Windows community multiplayer")
    def test_one_play_with_community_payload(self):
        folder, cache = self.community_fixture()
        self.assertTrue(self.prepare()["ready"])
        self.assertEqual(self.helpers.count("compiling"), 2)
        self.assertEqual((cache / "moves.ranges").read_bytes(), b"moves" + FILES["Layer01.Arch02"])
        self.assertEqual((cache / "hands.ranges").read_bytes(), b"handssecond archive")
        self.assertFalse(list(folder.glob("*.ranges")))
        with patch.object(backend.subprocess, "Popen") as launch, \
             patch.object(backend, "module", side_effect=AssertionError("cache miss")):
            self.service.launch()
            self.assertEqual(launch.call_args.args[0], [str(self.root / "game/Condemned2.exe")])
            env = launch.call_args.kwargs["env"]
            self.assertEqual(env["BLOODSHOT_OVERLAY"], str(cache))
            self.assertNotIn("REXGLUE_GUIDE_DATA", env)
            self.assertNotIn("BLOODSHOT_GAME_BASE", env)
            self.assertFalse((self.root / "Multiplayer").exists())
            (folder / "overlay_edits.json").write_bytes(b"broken")
            with self.assertRaisesRegex(backend.SetupError, "Damaged multiplayer file"):
                self.service.launch()
            folder.rename(folder.with_name("missing"))
            with self.assertRaisesRegex(backend.SetupError, "Missing multiplayer folder"):
                self.service.launch()
            self.assertEqual(launch.call_count, 1)

    @unittest.skipIf(backend.LINUX, "Windows direct start")
    def test_direct_start_uses_play_context_and_waits_for_game(self):
        _, cache = self.community_fixture()
        self.assertTrue(self.prepare()["ready"])
        args = ["--instance", "2", "--root", "two words", "", 'a"b', "trailing\\", "日本語"]
        exe = self.root / "game/Condemned2.exe"
        with patch.object(backend, "DEFAULT_ROOT", self.root), \
             patch.object(backend, "game_running", return_value=False) as running, \
             patch.object(backend.subprocess, "Popen") as launch:
            launch.return_value.wait.return_value = 37
            self.assertEqual(backend.main(["--direct", *args]), 37)
            running.assert_called_once_with(exe, exclude_pid=os.getppid())
            self.assertEqual(launch.call_args.args[0], [str(exe), *args])
            self.assertEqual(launch.call_args.kwargs["cwd"], exe.parent)
            env = launch.call_args.kwargs["env"]
            self.assertEqual(env["BLOODSHOT_OVERLAY"], str(cache))
            self.assertTrue(env["BLOODSHOT_LOGIN_NONCE"])
            self.assertEqual(env["BLOODSHOT_GUIDE_KEY"], "Home")
            self.assertEqual(env["BLOODSHOT_GUIDE_DATA"], str(self.root / "Multiplayer/Integrated/rex-profile"))
            self.service.launch()
            running.assert_called_with(exe)
            self.assertNotEqual(env["BLOODSHOT_LOGIN_NONCE"], launch.call_args.kwargs["env"]["BLOODSHOT_LOGIN_NONCE"])
            running.return_value = True
            with self.assertRaisesRegex(backend.SetupError, "already running"):
                self.service.launch(wait=True, direct_args=[])
            self.assertEqual(launch.call_count, 2)

    @unittest.skipIf(backend.LINUX, "Windows direct start")
    def test_direct_start_never_relaunches_without_multiplayer(self):
        with patch.object(backend.subprocess, "Popen") as launch:
            with self.assertRaisesRegex(backend.SetupError, "complete Windows package"):
                self.service.launch(wait=True, direct_args=[])
            self.organized_windows()
            self.assertTrue(self.prepare()["ready"])
            with self.assertRaisesRegex(backend.SetupError, "Missing multiplayer support"):
                self.service.launch(wait=True, direct_args=[])
            launch.assert_not_called()

    @unittest.skipIf(backend.LINUX, "Windows community multiplayer")
    def test_play_repairs_missing_or_corrupt_overlay(self):
        _, cache = self.community_fixture()
        self.prepare()
        (cache / "hands.ranges").unlink()
        moves = cache / "moves.ranges"
        before = moves.stat()
        with patch.object(backend.subprocess, "Popen") as launch:
            self.service.launch()
            self.assertEqual((cache / "hands.ranges").read_bytes(), b"handssecond archive")
            self.assertEqual(moves.stat().st_ino, before.st_ino)
            moves.write_bytes(b"damaged")
            self.service.launch()
            self.assertEqual(moves.read_bytes(), b"moves" + FILES["Layer01.Arch02"])
            self.assertEqual(launch.call_count, 2)
        self.assertEqual(self.helpers.count("compiling"), 2)

    @unittest.skipIf(backend.LINUX, "Windows community multiplayer")
    def test_failed_overlay_update_rolls_back_and_retries_without_disc(self):
        _, cache = self.community_fixture()
        with patch.object(self.service, "community_payload", return_value=None):
            stage, before = self.runtime_update_fixture()
        generator = Mock()
        generator.generate.side_effect = [b"moves" + FILES["Layer01.Arch02"], b"invalid hands"]
        with patch.object(backend, "module", return_value=generator), self.assertRaisesRegex(backend.SetupError, "verification: hands"):
            self.service.prepare()
        self.assertFalse(list(cache.iterdir()))
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        for name, contents in before["code"].items():
            self.assertEqual((self.root / name).read_bytes(), contents)
        self.assertTrue(self.service.prepare()["ready"])
        self.assertEqual((cache / "hands.ranges").read_bytes(), b"handssecond archive")
        self.assert_retail_unchanged(stage, before)

    @unittest.skipIf(backend.LINUX, "Windows community multiplayer")
    def test_redirected_overlay_cache_is_rejected(self):
        _, cache = self.community_fixture()
        outside = self.folder / "outside"
        outside.mkdir()
        subprocess.run(["cmd", "/c", "mklink", "/J", str(cache), str(outside)], capture_output=True, check=True)
        try:
            with self.assertRaisesRegex(backend.SetupError, "linked|redirected"):
                self.prepare()
            self.assertEqual(list(outside.iterdir()), [])
            self.assertFalse((self.service.state / "active.json").exists())
        finally:
            cache.rmdir()

    def test_legacy_metadata_stays_in_place(self):
        self.assertEqual(self.service.state, self.root / ".launcher")
        self.assertTrue(self.prepare()["ready"])
        self.assertTrue(backend.Backend(self.root).install_state(deep=True)["ready"])
        self.assertFalse((self.root / "launcher").exists()); self.assert_userdata()

    def test_ambiguous_metadata_folders_fail_closed_even_when_empty(self):
        (self.root / "launcher").mkdir()
        before = sorted(str(p.relative_to(self.root)) for p in self.root.rglob("*"))
        with self.assertRaisesRegex(backend.SetupError, "Both launcher and .launcher"):
            backend.Backend(self.root)
        self.assertEqual(sorted(str(p.relative_to(self.root)) for p in self.root.rglob("*")), before)
        self.assert_userdata()

    def test_metadata_file_is_not_a_folder(self):
        legacy = self.root / ".launcher"; legacy.rmdir()
        for path in (self.root / "launcher", legacy):
            path.write_text("preserve")
            with self.assertRaisesRegex(backend.SetupError, "must be a folder"): backend.Backend(self.root)
            self.assertEqual(path.read_text(), "preserve"); path.unlink()

    def test_cancellation_token_must_match_selected_metadata_folder(self):
        legacy = self.root / ".launcher"
        self.assertEqual(backend.Backend(self.root, legacy / "cancel-test").state, legacy)
        with self.assertRaisesRegex(backend.SetupError, "Invalid cancellation"):
            backend.Backend(self.root, self.root / "launcher/cancel-test")
        legacy.rmdir()
        self.assertEqual(backend.Backend(self.root, self.root / "launcher/cancel-test").state, self.root / "launcher")
        with self.assertRaisesRegex(backend.SetupError, "Invalid cancellation"):
            backend.Backend(self.root, legacy / "cancel-test")

    @unittest.skipUnless(os.name == "nt", "Windows owned-stage readback recovery")
    def test_inconsistent_stage_read_never_deletes_valid_archive_patch_or_xex(self):
        original_digest = backend.digest
        for name, data in (("Layer01.Arch02", FILES["Layer01.Arch02"]),
                           (".setup/update/default.xexp", PATCH), ("default.xex", UPDATED)):
            with self.subTest(path=name):
                relative, stage = self.service.pending_stage()
                target = stage / name; target.parent.mkdir(parents=True, exist_ok=True); target.write_bytes(data)
                inode = target.stat().st_ino; before = target.stat().st_mtime_ns
                def inconsistent(stream, cancel=lambda: None):
                    return "a" * 64 if os.fstat(stream.fileno()).st_ino == inode else original_digest(stream, cancel)
                # Check the recovered inode before the later, successful-commit cleanup.
                with patch.object(backend, "digest", side_effect=inconsistent), \
                     patch.object(self.service, "cleanup_installed", return_value=[]):
                    self.assertTrue(self.prepare()["ready"])
                self.assertEqual(target.read_bytes(), data); self.assertNotEqual(target.stat().st_ino, inode)
                backups = list((stage / ".setup/readback-recovery").glob("*/original"))
                self.assertEqual(len(backups), 1); self.assertEqual(backups[0].read_bytes(), data)
                self.assertEqual(backups[0].stat().st_ino, inode); self.assertEqual(backups[0].stat().st_mtime_ns, before)
                self.assertEqual(backend.read_json(backups[0].parent / "record.json")["path"], name)
                self.assertEqual(backend.read_json(self.root / ".launcher/pending.json")["game"], relative)
                self.assertTrue(self.service.install_state(deep=True)["ready"]); self.assert_userdata()

    @unittest.skipUnless(os.name == "nt", "Windows owned-stage readback recovery")
    def test_transient_stage_read_recovers_and_still_compares_disc_source(self):
        _, stage = self.service.pending_stage()
        target = stage / "Layer01.Arch02"; target.write_bytes(FILES[target.name]); inode = target.stat().st_ino
        original_digest = backend.digest; reads = 0; compared = []
        def transient(stream, cancel=lambda: None):
            nonlocal reads
            if os.fstat(stream.fileno()).st_ino == inode:
                reads += 1
                if reads == 1: return "a" * 64
            return original_digest(stream, cancel)
        extract = backend.disc.extract_file
        def compare(reader, entry, destination):
            if destination == target: compared.append(destination.exists())
            return extract(reader, entry, destination)
        with patch.object(backend, "digest", side_effect=transient), \
             patch.object(backend.disc, "extract_file", side_effect=compare):
            self.assertTrue(self.prepare()["ready"])
        self.assertEqual(compared, [True]); self.assertGreaterEqual(reads, 3)
        self.assertTrue(self.service.install_state(deep=True)["ready"]); self.assert_userdata()

    @unittest.skipUnless(os.name == "nt", "Windows final destination readback recovery")
    def test_inconsistent_final_read_keeps_stage_and_prevents_activation(self):
        _, stage = self.service.pending_stage(); target = stage / "Layer01.Arch02"
        original_digest = backend.digest; compiled = False
        def helper(command, phase, log):
            nonlocal compiled
            self.helper(command, phase, log)
            if phase == "compiling": compiled = True
        def inconsistent(stream, cancel=lambda: None):
            if compiled and os.fstat(stream.fileno()).st_ino == target.stat().st_ino: return "a" * 64
            return original_digest(stream, cancel)
        self.service.run_helper = helper
        with patch.object(backend, "digest", side_effect=inconsistent):
            with self.assertRaisesRegex(backend.SetupError, "Recovered file failed normal readback"): self.prepare()
        self.assertEqual(target.read_bytes(), FILES[target.name])
        self.assertFalse((self.root / ".launcher/active.json").exists()); self.assert_userdata()

    @unittest.skipUnless(os.name == "nt", "Windows final readback recovery")
    def test_final_recovery_refreshes_manifest_mtime_and_preserves_original(self):
        _, stage = self.service.pending_stage(); target = stage / "Layer01.Arch02"
        original_digest = backend.digest; stale_inode = None
        def helper(command, phase, log):
            nonlocal stale_inode
            self.helper(command, phase, log)
            if phase == "compiling":
                # Make manifest capture and the recreated file's timestamp measurably different.
                os.utime(target, ns=(1000000000, 1000000000)); stale_inode = target.stat().st_ino
        def inconsistent(stream, cancel=lambda: None):
            return "a" * 64 if os.fstat(stream.fileno()).st_ino == stale_inode else original_digest(stream, cancel)
        self.service.run_helper = helper
        with patch.object(backend, "digest", side_effect=inconsistent): self.assertTrue(self.prepare()["ready"])
        item = next(row for row in backend.read_json(stage / ".setup-manifest.json")["files"] if row["path"] == target.name)
        self.assertEqual(item["mtime_ns"], target.stat().st_mtime_ns)
        self.assertNotEqual(item["mtime_ns"], 1000000000)
        original = next((stage / ".setup/readback-recovery").glob("*/original"))
        self.assertEqual(original.stat().st_ino, stale_inode); self.assertEqual(original.stat().st_mtime_ns, 1000000000)
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    @unittest.skipUnless(os.name == "nt", "Windows scoped recovery failure handling")
    def test_recovery_copy_failure_cancellation_and_publication_rollback(self):
        _, stage = self.service.pending_stage(); target = stage / "Layer01.Arch02"
        data = FILES[target.name]; expected = sha(data); original_digest = backend.digest
        for failure in ("direct", "temp", "cancel-before-move", "cancel-after-move", "publish", "final"):
            with self.subTest(failure=failure):
                target.write_bytes(data); inode = target.stat().st_ino
                direct = backend.direct_hash; publish = backend.disc.publish_noreplace; copied = False; moved = False
                def inconsistent(stream, cancel=lambda: None):
                    if os.fstat(stream.fileno()).st_ino == inode: return "a" * 64
                    if failure == "temp" and copied: return "b" * 64
                    if failure == "final" and moved and target.exists() and os.fstat(stream.fileno()).st_ino == target.stat().st_ino:
                        return "b" * 64
                    return original_digest(stream, cancel)
                def copy(source, cancel=lambda: None, output=None):
                    nonlocal copied
                    if output is not None:
                        if failure == "direct": raise OSError("copy failed")
                        copied = True
                    return direct(source, cancel, output)
                def move(source, destination):
                    nonlocal moved
                    if source.name == "replacement" and failure == "publish": raise OSError("publish failed")
                    publish(source, destination)
                    if source == target and destination.name == "original": moved = True
                def cancel():
                    if (failure == "cancel-before-move" and copied) or (failure == "cancel-after-move" and moved):
                        raise backend.Cancelled("cancelled")
                with patch.object(backend, "digest", side_effect=inconsistent), \
                     patch.object(backend, "direct_hash", side_effect=copy), \
                     patch.object(backend.disc, "publish_noreplace", side_effect=move), \
                     patch.object(self.service, "cancelled", side_effect=cancel):
                    with self.assertRaises((backend.SetupError, OSError)):
                        self.service.verify_staged(stage, target, expected)
                self.assertEqual(target.read_bytes(), data); self.assertEqual(target.stat().st_ino, inode)
                self.assertFalse(list((stage / ".setup/readback-recovery").glob("*/replacement")))
                self.assertTrue(self.service.verify_staged(stage, target, expected)); self.assert_userdata()

    @unittest.skipUnless(os.name == "nt", "Windows scoped recovery ownership")
    def test_recovery_rejects_active_unowned_external_and_changed_source(self):
        relative, stage = self.service.pending_stage(); target = stage / "Layer01.Arch02"
        target.write_bytes(FILES[target.name]); expected = sha(target.read_bytes())
        with backend.source_file(target) as source: identity = backend.fingerprint(source)
        mismatch = backend.ReadbackMismatch(target, identity)
        with patch.object(backend, "verify_file", side_effect=mismatch):
            backend.atomic_json(self.service.state / "active.json", dict(game=relative))
            with self.assertRaisesRegex(backend.SetupError, "active installation"):
                self.service.verify_staged(stage, target, expected)
            (self.service.state / "active.json").unlink()
            with self.assertRaises(ValueError): self.service.verify_staged(stage, self.iso, expected)
            with self.assertRaisesRegex(backend.SetupError, "expected staged"):
                self.service.verify_staged(stage, stage / "user.sav", expected)
            with patch.object(backend, "fingerprint", return_value=[0] * 5):
                with self.assertRaisesRegex(backend.SetupError, "changed before readback"):
                    self.service.verify_staged(stage, target, expected)
            with patch.object(backend.shutil, "disk_usage", return_value=type("Disk", (), {"free": 0})()):
                with self.assertRaisesRegex(backend.SetupError, "Not enough free space"):
                    self.service.verify_staged(stage, target, expected)
            (stage / ".setup-owner.json").unlink()
            with self.assertRaises(backend.SetupError): self.service.verify_staged(stage, target, expected)
        self.assertEqual(target.read_bytes(), FILES[target.name]); self.assertEqual(self.iso.read_bytes(), image())
        self.assert_userdata()

    @unittest.skipUnless(os.name == "nt", "Windows recovery publication race")
    def test_recovery_does_not_overwrite_raced_destination(self):
        _, stage = self.service.pending_stage(); target = stage / "Layer01.Arch02"
        target.write_bytes(FILES[target.name]); inode = target.stat().st_ino
        original_digest, publish = backend.digest, backend.disc.publish_noreplace
        def inconsistent(stream, cancel=lambda: None):
            return "a" * 64 if os.fstat(stream.fileno()).st_ino == inode else original_digest(stream, cancel)
        def race(source, destination):
            if source.name == "replacement": target.write_bytes(b"raced destination")
            publish(source, destination)
        with patch.object(backend, "digest", side_effect=inconsistent), patch.object(backend.disc, "publish_noreplace", side_effect=race):
            with self.assertRaises(FileExistsError): self.service.verify_staged(stage, target, sha(FILES[target.name]))
        self.assertEqual(target.read_bytes(), b"raced destination")
        original = next((stage / ".setup/readback-recovery").glob("*/original"))
        self.assertEqual(original.stat().st_ino, inode); self.assertEqual(original.read_bytes(), FILES[target.name])

    @unittest.skipUnless(os.name == "nt", "Windows process interruption during staged recovery")
    def test_recovery_process_interruption_preserves_original_and_retries(self):
        code = r'''
import importlib.util, json, os, sys
from pathlib import Path
spec = importlib.util.spec_from_file_location("backend", sys.argv[1])
b = importlib.util.module_from_spec(spec); spec.loader.exec_module(b)
root, stage, target = map(Path, sys.argv[2:5])
b.expected_files = lambda: json.loads(sys.argv[5])
service = b.Backend(root, reporter=lambda *args, **kwargs: None)
inode = target.stat().st_ino
digest, publish = b.digest, b.disc.publish_noreplace
b.digest = lambda stream, cancel=lambda: None: "a" * 64 if os.fstat(stream.fileno()).st_ino == inode else digest(stream, cancel)
def interrupted(source, destination):
    publish(source, destination)
    if (sys.argv[7] == "backup" and destination.name == "original") or (sys.argv[7] == "publish" and source.name == "replacement"):
        os._exit(19)
b.disc.publish_noreplace = interrupted
with service.lock(): service.verify_staged(stage, target, sys.argv[6])
raise SystemExit("interruption point was not reached")
'''
        for point in ("backup", "publish"):
            with self.subTest(point=point):
                _, stage = self.service.pending_stage(); target = stage / "Layer01.Arch02"
                target.write_bytes(FILES[target.name]); inode = target.stat().st_ino
                result = subprocess.run([sys.executable, "-B", "-c", code, str(ROOT / "launcher/setup_backend.py"),
                                         str(self.root), str(stage), str(target), json.dumps(self.expected),
                                         sha(FILES[target.name]), point], capture_output=True, text=True, timeout=15)
                self.assertEqual(result.returncode, 19, result.stdout + result.stderr)
                original = next((stage / ".setup/readback-recovery").glob("*/original"))
                self.assertEqual(original.stat().st_ino, inode); self.assertEqual(original.read_bytes(), FILES[target.name])
                self.assertEqual(target.exists(), point == "publish")
                self.assertTrue(self.prepare()["ready"])
                self.assertTrue(self.service.install_state(deep=True)["ready"])
                self.assertEqual(target.read_bytes(), FILES[target.name]); self.assertEqual(original.stat().st_ino, inode)
                self.assert_userdata()

    @unittest.skipUnless(os.name == "nt", "Windows ISO source reads bypass inconsistent buffering")
    def test_iso_inspection_copy_comparison_and_extraction_use_direct_source(self):
        real_source = backend.source_file; buffered_iso_reads = []
        class PoisonedBuffer:
            def __init__(self, stream): self.stream = stream
            def fileno(self): return self.stream.fileno()
            def seek(self, *args): return self.stream.seek(*args)
            def read(self, count=-1):
                buffered_iso_reads.append(count)
                return bytes(len(self.stream.read(count)))
        @contextmanager
        def opened(path):
            with real_source(path) as stream:
                yield PoisonedBuffer(stream) if Path(path).suffix == ".iso" else stream
        before = self.iso.read_bytes()
        with patch.object(backend, "source_file", side_effect=opened):
            self.assertTrue(self.service.inspect_source("iso", self.iso)["valid"])
            self.assertTrue(self.prepare()["ready"])  # Copies through the direct source adapter.
            self.assertTrue(self.prepare()["ready"])  # Existing imported ISO equality check.
            self.assertTrue(self.service.prepare(self.root / "assets/owned.iso", self.root / "assets/update.bin")["ready"])
        self.assertEqual(buffered_iso_reads, [])
        self.assertEqual(self.iso.read_bytes(), before)
        self.assertEqual((self.root / "assets/owned.iso").read_bytes(), before)
        self.assertTrue(self.service.install_state(deep=True)["ready"]); self.assert_userdata()

    @unittest.skipUnless(os.name == "nt", "Windows handles under Wine")
    def test_wine_iso_open_error_120_allows_install_and_reuse(self):
        # Exercise both calls in direct_reader, retaining real file locks and reads.
        kernel = backend.ctypes.WinDLL("kernel32", use_last_error=True)
        def unsupported(*args):
            backend.ctypes.set_last_error(120)
            return 0
        def no_reopen(*args):
            backend.ctypes.set_last_error(120)
            return backend.ctypes.c_void_p(-1).value
        with patch.object(backend.ctypes.windll.ntdll, "wine_get_version", create=True), \
                patch.object(backend.ctypes, "WinDLL", return_value=kernel):
            for api, failure in (("GetFileInformationByHandleEx", unsupported), ("ReOpenFile", no_reopen)):
                with self.subTest(api=api), patch.object(kernel, api, side_effect=failure) as attempt:
                    self.assertTrue(self.service.inspect_source("iso", self.iso)["valid"])
                    self.assertTrue(self.prepare()["ready"])
                    self.assertTrue(self.prepare()["ready"])
                    self.assertTrue(self.service.install_state(deep=True)["ready"])
                    self.assertTrue(attempt.called)
                    self.assertEqual((self.root / "assets/owned.iso").read_bytes(), self.iso.read_bytes())
                    self.assert_userdata()

    def test_unknown_existing_shader_cache_cannot_be_treated_as_absent(self):
        relative, stage = self.service.pending_stage()
        cache = self.root / self.service.cache_path; cache.parent.mkdir(parents=True, exist_ok=True)
        cache.write_bytes(b"unrecognized existing cache")
        backup = stage / ".setup/previous-shaders.bin"; backup.parent.mkdir(parents=True, exist_ok=True)
        backup.write_bytes(CACHE)
        record = dict(schema=1, game=relative, phase="committing", cache=self.service.cache_path,
                      new_cache=sha(CACHE + b"new"), old_cache=sha(CACHE), previous_active=None)
        backend.atomic_json(self.root / ".launcher/pending.json", record)
        with self.assertRaisesRegex(backend.SetupError, "Shader cache changed"):
            self.service.recover_commit()
        self.assertEqual(cache.read_bytes(), b"unrecognized existing cache")
        self.assertEqual(backup.read_bytes(), CACHE)
        self.assertEqual(backend.read_json(self.root / ".launcher/pending.json"), record)

    def organized_windows(self):
        backend.atomic_json(self.root/".launcher/portable.json",dict(schema=1,layout=2))
        for source_name,target_name in ((backend.RUNTIME,"game/"+backend.RUNTIME),
                                       (backend.PATCHER,"support/"+backend.PATCHER),
                                       (backend.SHADER_PREP,"support/"+backend.SHADER_PREP),
                                       ("settings.toml","game/settings.toml"),
                                       ("saves","game/saves"),("hdd","game/hdd")):
            target=self.root/target_name;target.parent.mkdir(parents=True,exist_ok=True)
            (self.root/source_name).rename(target)
        (self.root/"payload/tools").rmdir();(self.root/"payload").rmdir()
        for name in ("dxil.dll", "dxcompiler.dll"):
            (self.root/"game"/name).write_bytes(b"packaged compiler")
        self.service=backend.Backend(self.root,reporter=lambda *args,**kwargs:None)
        self.service.run_helper=self.helper

    @unittest.skipIf(backend.LINUX,"Windows portable layout")
    def test_organized_missing_shared_compiler_stops_before_setup(self):
        self.organized_windows()
        (self.root/"game/dxcompiler.dll").unlink()
        with self.assertRaisesRegex(backend.SetupError, "dxcompiler.dll"):
            self.prepare()
        self.assertFalse(self.helpers)

    @unittest.skipIf(backend.LINUX,"Windows portable layout")
    def test_managed_shaders_use_package_compiler_with_separate_data(self):
        self.organized_windows()
        (self.root/".launcher").rename(self.root/"launcher")
        data = self.root/"recompdata"
        with patch.dict(os.environ, RECOMPLAUNCHER="1", RECOMPLAUNCHER_DATA=str(data)):
            self.service = backend.Backend(self.root, reporter=Mock())
            self.service.run_helper = Mock(side_effect=self.helper)
            self.assertTrue(self.prepare()["ready"])
            command = self.service.run_helper.call_args_list[1].args[0]
            self.assertEqual(command[1:3], ["--dxc-dir", self.root/"game"])
            self.assertTrue((data/"game/cache/shaders.bin").is_file())
            self.assertFalse((self.root/"game/cache/shaders.bin").exists())

    @unittest.skipIf(backend.LINUX,"Windows portable layout")
    def test_organized_fresh_install_check_and_launch(self):
        self.organized_windows()
        self.assertEqual(self.service.runtime_root,self.root/"game")
        calls=[]
        def helper(command,phase,log):
            calls.append((command,phase));self.helper(command,phase,log)
        self.service.run_helper=helper
        self.assertTrue(self.prepare()["ready"])
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        self.assertEqual([str(command[0].relative_to(self.root)).replace("\\","/") for command,phase in calls],
                         ["support/"+backend.PATCHER,"support/"+backend.SHADER_PREP,"game/"+backend.RUNTIME])
        self.assertEqual(calls[1][0][1:3], ["--dxc-dir", self.root/"game"])
        manifest=backend.read_json(self.root/self.active()["game"]/".setup-manifest.json")
        self.assertEqual({item["path"] for item in manifest["prepared"]},
                         {"game/"+backend.RUNTIME,"game/"+backend.GAME_CODE,"game/cache/shaders.bin"})
        self.assertEqual({path.name for path in self.root.iterdir()}, {"assets","game","support",".launcher"})
        for name in ("settings.toml","saves/user.sav","hdd/Content/profile.dat"):
            self.assertEqual((self.root/"game"/name).read_bytes(),b"preserve user data")
        child=type("Child",(),{"pid":321})()
        with patch.object(backend.subprocess,"Popen",return_value=child) as launch:
            self.assertEqual(self.service.launch()["pid"],321)
            self.assertEqual(launch.call_args.args[0],[str(self.root/"game"/backend.RUNTIME)])
            self.assertEqual(launch.call_args.kwargs["cwd"],self.root/"game")
        # A correctly hashed legacy file list cannot authorize root executables.
        for item in manifest["prepared"]:item["path"]=item["path"].removeprefix("game/")
        manifest_path=self.root/self.active()["game"]/".setup-manifest.json"
        backend.atomic_json(manifest_path,manifest);active=self.active()
        active["manifest_sha256"]=backend.file_hash(manifest_path)
        backend.atomic_json(self.root/".launcher/active.json",active)
        self.assertFalse(self.service.install_state()["ready"])

    @unittest.skipIf(backend.LINUX,"Windows portable layout")
    def test_organized_code_recovery_uses_game_paths(self):
        self.organized_windows();self.prepare()
        before={name:(self.root/name).read_bytes() if (self.root/name).exists() else None
                for name in self.service.code_files}
        relative,stage=self.service.pending_stage()
        context=self.service.code_transaction(stage,relative);context.__enter__()
        journal=backend.read_json(self.root/".launcher/code.json")
        self.assertEqual([item["path"] for item in journal["files"]],list(self.service.code_files))
        for name in self.service.code_files:
            target=self.root/name;target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(b"interrupted compile")
        backend.Backend(self.root,reporter=lambda *args,**kwargs:None).recover_code()
        for name,data in before.items():
            self.assertEqual((self.root/name).read_bytes() if (self.root/name).exists() else None,data)
        context.__exit__(None,None,None)
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        self.assertFalse((self.root/backend.GAME_CODE).exists())

    @unittest.skipIf(backend.LINUX,"Windows portable layout")
    def test_organized_cache_recovery_rejects_changed_layout(self):
        self.organized_windows();self.prepare()
        active=self.root/".launcher/active.json";relative,stage=self.service.pending_stage()
        cache=self.root/"game/cache/shaders.bin";previous=cache.read_bytes()
        backup=stage/".setup/previous-shaders.bin";backup.parent.mkdir(parents=True,exist_ok=True)
        backup.write_bytes(previous);cache.write_bytes(CACHE+CACHE[8:])
        record=dict(schema=1,game=relative,phase="committing",cache="game/cache/shaders.bin",
                    new_cache=backend.file_hash(cache),old_cache=sha(previous),previous_active=backend.file_hash(active))
        backend.atomic_json(self.root/".launcher/pending.json",record)
        backend.atomic_json(self.root/".launcher/portable.json",dict(schema=1))
        with self.assertRaisesRegex(backend.SetupError,"layout changed"):
            backend.Backend(self.root,reporter=lambda *args,**kwargs:None).recover_commit()
        self.assertTrue(backup.exists());self.assertFalse((self.root/"cache").exists())
        backend.atomic_json(self.root/".launcher/portable.json",dict(schema=1,layout=2))
        backend.Backend(self.root,reporter=lambda *args,**kwargs:None).recover_commit()
        self.assertEqual(cache.read_bytes(),previous)
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    @unittest.skipIf(backend.LINUX,"Windows portable layout")
    def test_organized_compile_failure_restores_ready_install(self):
        self.organized_windows();self.prepare();original=(self.root/"game"/backend.GAME_CODE).read_bytes()
        def fail(command,phase,log):
            self.helper(command,phase,log)
            if phase=="compiling":
                (self.root/"game"/backend.GAME_CODE).write_bytes(b"partial runtime code")
                raise backend.SetupError("compile interrupted")
        self.service.run_helper=fail
        with self.assertRaisesRegex(backend.SetupError,"compile interrupted"):self.prepare()
        self.assertEqual((self.root/"game"/backend.GAME_CODE).read_bytes(),original)
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_portable_layout_metadata_preserves_legacy_and_linux(self):
        for metadata in (dict(schema=1),dict(schema=1,layout=1)):
            backend.atomic_json(self.root/".launcher/portable.json",metadata)
            self.assertEqual(backend.Backend(self.root).runtime_root,self.root)
        if backend.LINUX:
            backend.atomic_json(self.root/".launcher/portable.json",dict(schema=1,layout=2))
            self.assertEqual(backend.Backend(self.root).runtime_root,self.root)
        else:
            for metadata in (dict(schema=2,layout=2),dict(schema=1,layout=3),dict(schema=1,layout=True),dict(schema=1,layout="2")):
                backend.atomic_json(self.root/".launcher/portable.json",metadata)
                with self.assertRaisesRegex(backend.SetupError,"layout"):backend.Backend(self.root)

    def test_relocated_setup_cli_defaults_to_portable_root(self):
        payload=self.root/"support/payload";payload.mkdir(parents=True)
        for source,relative in ((ROOT/"launcher/setup_backend.py","setup_backend.py"),
                                (ROOT/"tools/extract_xdvdfs.py","tools/extract_xdvdfs.py"),
                                (ROOT/"tools/title_update/extract.py","tools/title_update/extract.py")):
            target=payload/relative;target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(source,target)
        spec=importlib.util.spec_from_file_location("relocated_setup_fixture",payload/"setup_backend.py")
        relocated=importlib.util.module_from_spec(spec);spec.loader.exec_module(relocated)
        self.assertEqual(relocated.DEFAULT_ROOT,self.root)
        with patch.object(relocated,"Backend",return_value=self.service) as create,patch.object(relocated,"emit"):
            self.assertEqual(relocated.main(["status"]),0)
            self.assertEqual(create.call_args.args[0],self.root)

    def test_complete_import_update_prepare_and_verify(self):
        self.assertTrue(self.prepare()["ready"])
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        self.assertEqual(self.helpers,["updating","shaders","compiling"])
        self.assertEqual((self.root/"assets/owned.iso").read_bytes(),self.iso.read_bytes())
        self.assertEqual((self.root/"assets/update.bin").read_bytes(),TU)
        self.assertEqual((self.root/self.active()["game"]/"default.xex").read_bytes(),UPDATED)
        self.assertEqual(self.service.discover("tu"),self.root/"assets/update.bin")
        self.assert_userdata()

    def test_folder_cli_routes_prepare_and_rejects_conflicting_sources(self):
        folder = self.extracted_folder()
        with patch.object(backend, "Backend", return_value=self.service), patch.object(backend, "emit"):
            self.assertEqual(backend.main(["prepare", "--game-folder", str(folder), "--tu", str(self.tu)]), 0)
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        with patch.object(backend, "Backend") as create, patch.object(sys, "stderr", io.StringIO()):
            with self.assertRaises(SystemExit) as rejected:
                backend.main(["prepare", "--game-folder", str(folder), "--iso", str(self.iso)])
        self.assertEqual(rejected.exception.code, 2)
        create.assert_not_called()

    def test_repeated_updates_keep_one_generation_and_preserve_user_sources(self):
        for _ in range(3):
            self.assertTrue(self.prepare()["ready"])
            stage = self.root / self.active()["game"]
            self.assertEqual(list((self.root / "assets/.installed").iterdir()), [stage])
            self.assertFalse((stage / ".setup").exists())
            self.assertFalse((self.service.state / "cleanup.json").exists())
            self.assertTrue(self.service.install_state(deep=True)["ready"])
            self.assertEqual((self.root / "assets/owned.iso").read_bytes(), self.iso.read_bytes())
            self.assertEqual((self.root / "assets/update.bin").read_bytes(), TU)
            self.assert_userdata()
        # Explicit Prepare still recompiles even when runtime readiness was already true.
        self.assertEqual(self.helpers.count("compiling"), 3)

    def runtime_update_fixture(self, remove_sources=True, source=None):
        self.service.prepare(source or self.iso, self.tu)
        # 0.2.1 records have no commit identity. Their supported retail data can
        # still be reused without mistaking that old pointer for a new commit.
        active = backend.read_json(self.service.state / "active.json")
        active.pop("commit_id", None)
        backend.atomic_json(self.service.state / "active.json", active)
        stage = self.root / active["game"]
        for name in self.service.code_files[1:]:
            target = self.root / name; target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(b"previous compiler stamp")
        before = dict(active=(self.service.state / "active.json").read_bytes(),
                      manifest=(stage / ".setup-manifest.json").read_bytes(),
                      cache=(self.root / self.service.cache_path).read_bytes(),
                      code={name: (self.root / name).read_bytes() for name in self.service.code_files},
                      retail={name: ((stage / name).read_bytes(), (stage / name).stat().st_ino,
                                     (stage / name).stat().st_mtime_ns) for name in FILES})
        runtime = self.root / self.service.runtime_path
        runtime.write_bytes(runtime.read_bytes() + b"updated runtime")
        self.assertFalse(self.service.install_state()["ready"])
        self.helpers.clear()
        def revised(command, phase, log):
            self.helper(command, phase, log)
            if phase == "shaders":
                (Path(command[-1]) / "cache/shaders.bin").write_bytes(CACHE + CACHE[8:])
            if phase == "compiling":
                code = self.root / self.service.game_code_path
                code.write_bytes(code.read_bytes() + b"new compiled code")
                for name in self.service.code_files[1:]: (self.root / name).write_bytes(b"updated compiler stamp")
        self.service.run_helper = revised
        if remove_sources:
            for path in (self.iso, self.tu, self.root / "assets/owned.iso", self.root / "assets/update.bin"):
                path.unlink(missing_ok=True)
        return stage, before

    def assert_retail_unchanged(self, stage, before):
        for name, expected in before["retail"].items():
            path = stage / name
            self.assertEqual((path.read_bytes(), path.stat().st_ino, path.stat().st_mtime_ns), expected)

    def test_runtime_update_reuses_game_without_iso_or_title_update(self):
        stage, before = self.runtime_update_fixture()
        with patch.object(self.service, "discover", side_effect=AssertionError("must not read source media")), \
             patch.object(backend.disc, "extract_file", side_effect=AssertionError("must not extract")), \
             patch.object(backend.update, "extract", side_effect=AssertionError("must not apply title update")):
            self.assertTrue(self.service.prepare()["ready"])
        self.assertEqual(self.helpers, ["shaders", "compiling"])
        self.assertEqual(list((self.root / "assets/.installed").iterdir()), [stage])
        self.assertFalse((stage / ".setup").exists())
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        self.assert_retail_unchanged(stage, before); self.assert_userdata()
        self.assertIn("commit_id", backend.read_json(self.service.state / "active.json"))

    def test_folder_runtime_update_reuses_data_after_originals_removed(self):
        folder = self.extracted_folder()
        stage, before = self.runtime_update_fixture(source=folder)
        self.assertTrue(folder.resolve().is_relative_to(self.folder.resolve())); shutil.rmtree(folder)
        with patch.object(self.service, "discover", side_effect=AssertionError("must not require original folder")), \
             patch.object(backend.disc, "extract_file", side_effect=AssertionError("must not recopy game data")), \
             patch.object(backend.update, "extract", side_effect=AssertionError("must not reapply title update")):
            self.assertTrue(self.service.prepare(folder, self.root / "assets/update.bin")["ready"])
        self.assertEqual(self.helpers, ["shaders", "compiling"])
        self.assert_retail_unchanged(stage, before); self.assert_userdata()
        manifest = backend.read_json(stage / ".setup-manifest.json")
        self.assertEqual(manifest["source_kind"], "folder"); self.assertEqual(manifest["iso"], str(folder))
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_folder_install_remains_portable_and_update_respects_new_choice(self):
        folder = self.extracted_folder(self.root / "assets/disc")
        stage, before = self.runtime_update_fixture(source=folder, remove_sources=False)
        relative = stage.relative_to(self.root)
        moved = self.root.with_name("moved portable")
        self.assertTrue(moved.resolve().is_relative_to(self.folder.resolve()))
        self.root.rename(moved); self.root = moved
        helper = self.service.run_helper
        self.service = backend.Backend(moved); self.service.run_helper = helper
        self.assertEqual(self.service.discover("iso"), moved / "assets/disc")
        bad = self.extracted_folder(); (bad / "default.xex").write_bytes(b"XEX2modified")
        with self.assertRaisesRegex(backend.SetupError, "supported Condemned 2 edition"):
            self.service.prepare(bad, self.tu)
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        self.assertTrue(self.service.prepare(moved / "assets/disc", moved / "assets/update.bin")["ready"])
        self.assert_retail_unchanged(moved / relative, before); self.assert_userdata()

    def test_runtime_update_reuses_frontend_autodetected_source_paths(self):
        stage, before = self.runtime_update_fixture(remove_sources=False)
        with patch.object(backend.disc, "extract_file", side_effect=AssertionError("must not extract")), \
             patch.object(self.service, "import_source", side_effect=AssertionError("must not copy source media")):
            self.assertTrue(self.service.prepare(self.root / "assets/owned.iso", self.root / "assets/update.bin")["ready"])
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        self.assert_retail_unchanged(stage, before)
        self.assertEqual((self.root / "assets/owned.iso").read_bytes(), self.iso.read_bytes())
        self.assertEqual((self.root / "assets/update.bin").read_bytes(), TU)

    @unittest.skipIf(backend.LINUX, "Windows organized runtime update")
    def test_runtime_update_reuses_organized_game_without_source_media(self):
        self.organized_windows()
        stage, before = self.runtime_update_fixture()
        self.assertTrue(self.service.prepare()["ready"])
        self.assert_retail_unchanged(stage, before)
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        for name in ("settings.toml", "saves/user.sav", "hdd/Content/profile.dat"):
            self.assertEqual((self.root / "game" / name).read_bytes(), b"preserve user data")

    def test_runtime_update_respects_different_explicit_source(self):
        stage, before = self.runtime_update_fixture(remove_sources=False)
        # A separately selected source retains the full source checks and import
        # behavior, even if there is a reusable installed generation.
        self.iso.write_bytes(image({**FILES, "autoexec.cfg": b"invalid unsupported edition"}))
        with self.assertRaisesRegex(backend.SetupError, "file size"):
            self.service.prepare(self.iso, self.tu)
        self.assertEqual(self.helpers, [])
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        self.assert_retail_unchanged(stage, before)

    def test_runtime_update_does_not_trust_unchanged_timestamps(self):
        stage, before = self.runtime_update_fixture()
        target = stage / "Layer01.Arch02"; info = target.stat()
        content = bytearray(target.read_bytes()); content[17] ^= 8; target.write_bytes(content)
        os.utime(target, ns=(info.st_atime_ns, info.st_mtime_ns))
        with self.assertRaisesRegex(backend.SetupError, "Select the disc ISO"):
            self.service.prepare()
        self.assertEqual(self.helpers, [])
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        self.assertEqual((self.root / self.service.cache_path).read_bytes(), before["cache"])
        self.assert_userdata()

    def test_runtime_update_rechecks_game_after_compiler_runs(self):
        stage, before = self.runtime_update_fixture()
        revised = self.service.run_helper
        def corrupt(command, phase, log):
            revised(command, phase, log)
            if phase == "compiling": (stage / "autoexec.cfg").write_bytes(b"changed by another process")
        self.service.run_helper = corrupt
        with self.assertRaisesRegex(backend.SetupError, "Installed file failed verification"):
            self.service.prepare()
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        self.assertEqual((stage / ".setup-manifest.json").read_bytes(), before["manifest"])
        self.assertEqual((self.root / self.service.cache_path).read_bytes(), before["cache"])
        for name, contents in before["code"].items(): self.assertEqual((self.root / name).read_bytes(), contents)

    def test_runtime_update_cancel_after_compile_restores_prior_code(self):
        stage, before = self.runtime_update_fixture()
        token = self.service.state / "cancel-runtime"; self.service.cancel_file = token
        revised = self.service.run_helper
        def cancel(command, phase, log):
            revised(command, phase, log)
            if phase == "compiling": token.write_text("cancel")
        self.service.run_helper = cancel
        with self.assertRaises(backend.Cancelled): self.service.prepare()
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        self.assertEqual((stage / ".setup-manifest.json").read_bytes(), before["manifest"])
        self.assertEqual((self.root / self.service.cache_path).read_bytes(), before["cache"])
        for name, contents in before["code"].items(): self.assertEqual((self.root / name).read_bytes(), contents)
        self.assert_retail_unchanged(stage, before)
        token.unlink(); self.service.run_helper = revised
        self.assertTrue(self.service.prepare()["ready"])

    def test_runtime_update_missing_commit_identity_never_accepts_old_active(self):
        stage, before = self.runtime_update_fixture()
        with self.assertRaisesRegex(backend.SetupError, "identity is missing"):
            self.service.transaction_committed(dict(game=stage.relative_to(self.root).as_posix(),
                                                    previous_active=sha(before["active"]), scratch={}))
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        self.assert_retail_unchanged(stage, before)

    def test_first_setup_interrupted_between_shaders_and_code(self):
        run = self.service.run_helper
        scratch = []
        def stop(command, phase, log):
            run(command, phase, log)
            if phase == "shaders":
                scratch.append(Path(command[-1]))
                raise backend.SetupError("Close this copy before preparing its code.")
        with patch.object(self.service, "run_helper", stop):
            with self.assertRaisesRegex(backend.SetupError, "Close this copy"):
                self.prepare()
        self.assertEqual(len(scratch), 1)
        self.assertFalse(scratch[0].exists())
        self.assertTrue(self.prepare()["ready"])

    def test_runtime_update_early_shader_failures_cleanup_and_retry(self):
        for mode in ("helper", "metadata", "cache", "cancel"):
            with self.subTest(mode=mode):
                fixture = SetupTests("test_complete_import_update_prepare_and_verify"); fixture.setUp()
                try:
                    stage, before = fixture.runtime_update_fixture()
                    revised = fixture.service.run_helper
                    token = fixture.service.state / "cancel-shaders"; fixture.service.cancel_file = token
                    def fail(command, phase, log):
                        revised(command, phase, log)
                        if phase != "shaders": return
                        output = Path(command[-1])
                        if mode == "helper": raise backend.SetupError("shader helper failed")
                        if mode == "metadata": (output / "shader-preparation.json").write_text("{}")
                        if mode == "cache": (output / "cache/shaders.bin").write_bytes(b"partial cache")
                        if mode == "cancel": token.write_text("cancel")
                    fixture.service.run_helper = fail
                    with fixture.assertRaises(backend.SetupError): fixture.service.prepare()
                    fixture.assertFalse((stage / ".setup").exists())
                    fixture.assert_retail_unchanged(stage, before)
                    fixture.assertEqual((fixture.service.state / "active.json").read_bytes(), before["active"])
                    token.unlink(missing_ok=True); fixture.service.run_helper = revised
                    fixture.assertTrue(fixture.service.prepare()["ready"])
                    fixture.assertFalse((stage / ".setup").exists())
                finally: fixture.tearDown()

    def test_runtime_update_early_cleanup_preserves_unknown_shader_output(self):
        stage, before = self.runtime_update_fixture()
        revised = self.service.run_helper; preserved = []
        def fail(command, phase, log):
            revised(command, phase, log)
            if phase == "shaders":
                target = Path(command[-1]) / "user-file.txt"; target.write_bytes(b"preserve")
                preserved.append(target)
                raise backend.SetupError("shader helper failed")
        self.service.run_helper = fail
        with self.assertRaisesRegex(backend.SetupError, "shader helper failed"): self.service.prepare()
        self.assertEqual(preserved[0].read_bytes(), b"preserve")
        self.assert_retail_unchanged(stage, before)

    def test_runtime_update_cancelled_backup_does_not_leave_unowned_scratch(self):
        stage, before = self.runtime_update_fixture()
        token = self.service.state / "cancel-backup"; self.service.cancel_file = token
        copy_stat = backend.shutil.copystat
        def cancel(source, destination, *args, **kwargs):
            copy_stat(source, destination, *args, **kwargs)
            if Path(destination).parent.name == "code-backup": token.write_text("cancel")
        with patch.object(backend.shutil, "copystat", side_effect=cancel):
            with self.assertRaises(backend.Cancelled): self.service.prepare()
        self.assertFalse((stage / ".setup").exists())
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        self.assert_retail_unchanged(stage, before)
        token.unlink(); self.assertTrue(self.service.prepare()["ready"])

    def test_runtime_update_initial_code_journal_failure_is_retryable(self):
        for after in (False, True):
            with self.subTest(after=after):
                fixture = SetupTests("test_complete_import_update_prepare_and_verify"); fixture.setUp()
                try:
                    stage, before = fixture.runtime_update_fixture()
                    atomic = backend.atomic_json; triggered = False
                    def fail(path, value):
                        nonlocal triggered
                        if path == fixture.service.state / "code.json" and not triggered:
                            triggered = True
                            if after: atomic(path, value)
                            raise OSError("initial code journal failure")
                        return atomic(path, value)
                    with patch.object(backend, "atomic_json", side_effect=fail):
                        with fixture.assertRaisesRegex(OSError, "initial code journal failure"):
                            fixture.service.prepare()
                    fixture.assertTrue(triggered)
                    fixture.assertFalse((stage / ".setup").exists())
                    fixture.assertFalse((fixture.service.state / "code.json").exists())
                    fixture.assertEqual((fixture.service.state / "active.json").read_bytes(), before["active"])
                    fixture.assert_retail_unchanged(stage, before)
                    fixture.assertTrue(fixture.service.prepare()["ready"])
                finally: fixture.tearDown()

    def test_runtime_update_cancelled_active_snapshot_precedes_backups(self):
        stage, before = self.runtime_update_fixture()
        file_hash = backend.file_hash; triggered = False
        def cancel(path, *args, **kwargs):
            nonlocal triggered
            # cleanup_installed also reads active; shader outputs distinguish
            # the transaction's active snapshot from that earlier preflight.
            if path == self.service.state / "active.json" and args and any((stage / ".setup").glob("shaders-*")):
                triggered = True
                raise backend.Cancelled("cancel active snapshot")
            return file_hash(path, *args, **kwargs)
        with patch.object(backend, "file_hash", side_effect=cancel):
            with self.assertRaisesRegex(backend.Cancelled, "cancel active snapshot"): self.service.prepare()
        self.assertTrue(triggered)
        self.assertFalse((stage / ".setup").exists())
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        self.assert_retail_unchanged(stage, before)
        self.assertTrue(self.service.prepare()["ready"])

    def test_runtime_update_cleans_prior_successful_backups_before_next_update(self):
        stage, before = self.runtime_update_fixture()
        with patch.object(self.service, "cleanup_installed", return_value=[]):
            self.assertTrue(self.service.prepare()["ready"])
        self.assertTrue((stage / ".setup/previous-shaders.bin").exists())
        self.assertTrue((stage / ".setup/previous-manifest.json").exists())
        runtime = self.root / self.service.runtime_path
        runtime.write_bytes(runtime.read_bytes() + b"another update")
        self.assertTrue(self.service.prepare()["ready"])
        self.assertFalse((stage / ".setup").exists())
        self.assert_retail_unchanged(stage, before)
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_runtime_update_preserves_unrecorded_legacy_backups(self):
        stage, before = self.runtime_update_fixture()
        backup = stage / ".setup/code-backup/0"; backup.parent.mkdir(parents=True)
        backup.write_bytes(b"unrecorded legacy backup")
        with self.assertRaisesRegex(backend.SetupError, "Select the disc ISO"):
            self.service.prepare()
        self.assertEqual(backup.read_bytes(), b"unrecorded legacy backup")
        self.assertEqual((self.service.state / "active.json").read_bytes(), before["active"])
        self.assertEqual(self.helpers, [])
        self.assert_retail_unchanged(stage, before)

    def test_runtime_update_unknown_backups_repair_from_same_imported_sources(self):
        stage, before = self.runtime_update_fixture(remove_sources=False)
        backup = stage / ".setup/code-backup/0"; backup.parent.mkdir(parents=True)
        backup.write_bytes(b"unrecorded legacy backup")
        self.assertTrue(self.service.prepare(self.root / "assets/owned.iso", self.root / "assets/update.bin")["ready"])
        self.assertEqual(backup.read_bytes(), b"unrecorded legacy backup")
        self.assertNotEqual(backend.read_json(self.service.state / "active.json")["game"], stage.relative_to(self.root).as_posix())
        self.assertIn("updating", self.helpers)
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_runtime_update_rollback_cleanup_interruption_is_retryable(self):
        stage, before = self.runtime_update_fixture()
        revised = self.service.run_helper
        def fail(command, phase, log):
            revised(command, phase, log)
            if phase == "compiling": raise backend.SetupError("compile interrupted")
        self.service.run_helper = fail
        unlink = Path.unlink; triggered = False
        def interrupted(path, *args, **kwargs):
            nonlocal triggered
            result = unlink(path, *args, **kwargs)
            if path == stage / ".setup/code-backup/0" and not triggered:
                triggered = True; raise OSError("cleanup interrupted")
            return result
        with patch.object(Path, "unlink", interrupted):
            with self.assertRaisesRegex(OSError, "cleanup interrupted"): self.service.prepare()
        self.assertTrue(triggered)
        recovered = backend.Backend(self.root, reporter=lambda *args, **kwargs: None)
        recovered.recover_code(); recovered.run_helper = revised
        self.assertTrue(recovered.prepare()["ready"])
        self.assertFalse((stage / ".setup").exists())
        self.assert_retail_unchanged(stage, before)

    def test_runtime_update_restart_at_every_commit_boundary(self):
        points = ("commit_journal", "cache_backup", "cache_publish", "manifest_backup",
                  "manifest_publish", "active_publish", "commit_complete")
        for point in points:
            for after in (False, True):
                with self.subTest(point=point, after=after):
                    fixture = SetupTests("test_complete_import_update_prepare_and_verify")
                    fixture.setUp()
                    try:
                        stage, before = fixture.runtime_update_fixture()
                        service = fixture.service; triggered = False
                        atomic, replace = backend.atomic_json, backend.os.replace
                        def action(label, call):
                            nonlocal triggered
                            if label == point and not triggered:
                                triggered = True
                                if after: call()
                                raise RuntimeError("simulated process loss")
                            return call()
                        def journal(path, value):
                            label = None
                            if path == service.state / "pending.json":
                                label = {"committing": "commit_journal", "complete": "commit_complete"}.get(value.get("phase"))
                            elif path == service.state / "active.json": label = "active_publish"
                            return action(label, lambda: atomic(path, value))
                        def move(source, target):
                            label = None
                            if target == stage / ".setup/previous-shaders.bin": label = "cache_backup"
                            elif target == fixture.root / service.cache_path and source.name == "shaders.bin": label = "cache_publish"
                            elif target == stage / ".setup/previous-manifest.json": label = "manifest_backup"
                            elif target == stage / ".setup-manifest.json" and source.name == "runtime-manifest.json": label = "manifest_publish"
                            return action(label, lambda: replace(source, target))
                        # Leave the persisted journal/files exactly as they were at
                        # process loss. Recovery below uses a new Backend instance.
                        with patch.object(backend, "atomic_json", side_effect=journal), \
                             patch.object(backend.os, "replace", side_effect=move), \
                             patch.object(service, "recover_commit"), patch.object(service, "recover_code"):
                            with fixture.assertRaisesRegex(RuntimeError, "simulated process loss"):
                                service.prepare()
                        fixture.assertTrue(triggered)
                        committed = "commit_id" in backend.read_json(service.state / "active.json")
                        recovered = backend.Backend(fixture.root, reporter=lambda *args, **kwargs: None)
                        recovered.recover_commit(); recovered.recover_code()
                        fixture.assertFalse((service.state / "code.json").exists())
                        fixture.assertFalse((stage / ".setup/runtime-manifest.json").exists())
                        fixture.assert_retail_unchanged(stage, before); fixture.assert_userdata()
                        if committed:
                            fixture.assertTrue(recovered.install_state(deep=True)["ready"])
                            fixture.assertEqual((fixture.root / service.cache_path).read_bytes(), CACHE + CACHE[8:])
                            fixture.assertEqual(recovered.cleanup_installed(), [])
                        else:
                            fixture.assertEqual((service.state / "active.json").read_bytes(), before["active"])
                            fixture.assertEqual((stage / ".setup-manifest.json").read_bytes(), before["manifest"])
                            fixture.assertEqual((fixture.root / service.cache_path).read_bytes(), before["cache"])
                            for name, contents in before["code"].items(): fixture.assertEqual((fixture.root / name).read_bytes(), contents)
                            recovered.run_helper = service.run_helper
                            fixture.assertTrue(recovered.prepare()["ready"])
                            fixture.assertTrue(recovered.install_state(deep=True)["ready"])
                        fixture.assertFalse((stage / ".setup").exists())
                    finally:
                        fixture.tearDown()

    @unittest.skipIf(backend.LINUX, "Windows compact layout")
    def test_organized_updates_clean_generations_and_preserve_game_userdata(self):
        self.organized_windows()
        self.prepare(); old = self.root / self.active()["game"]
        self.prepare(); current = self.root / self.active()["game"]
        self.assertFalse(old.exists()); self.assertFalse((current / ".setup").exists())
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        for name in ("settings.toml", "saves/user.sav", "hdd/Content/profile.dat"):
            self.assertEqual((self.root / "game" / name).read_bytes(), b"preserve user data")

    def test_cleanup_preserves_foreign_modified_unowned_and_non_generation_files(self):
        self.prepare(); old = self.root / self.active()["game"]
        (old / "autoexec.cfg").write_bytes(b"user edited this")
        (old / "keep.sav").write_bytes(b"user save")
        (old / "keep-folder").mkdir()
        unowned = old.parent / ("f" * 32); shutil.copytree(old, unowned)
        (unowned / ".setup-owner.json").unlink()
        other = old.parent / "my-backup"; other.mkdir(); (other / "file").write_bytes(b"keep")
        result = self.prepare()
        self.assertTrue(result["ready"]); self.assertIn("Cleanup retained", result["message"])
        self.assertEqual((old / "autoexec.cfg").read_bytes(), b"user edited this")
        self.assertEqual((old / "keep.sav").read_bytes(), b"user save")
        self.assertTrue((old / "keep-folder").is_dir())
        self.assertFalse((old / "Layer01.Arch02").exists())
        self.assertEqual((unowned / "Layer01.Arch02").read_bytes(), FILES["Layer01.Arch02"])
        self.assertEqual((other / "file").read_bytes(), b"keep")
        self.assertTrue(self.service.install_state(deep=True)["ready"]); self.assert_userdata()

    def test_cleanup_legacy_metadata_preserves_unrecorded_backups_and_recovery(self):
        with patch.object(self.service, "cleanup_installed", return_value=[]): self.prepare()
        old = self.root / self.active()["game"]
        manifest_path = old / ".setup-manifest.json"; manifest = backend.read_json(manifest_path)
        del manifest["temporary"]; backend.atomic_json(manifest_path, manifest)
        active = self.active(); active["manifest_sha256"] = backend.file_hash(manifest_path)
        backend.atomic_json(self.service.state / "active.json", active)
        backup = old / ".setup/code-backup/0"; backup.parent.mkdir(); backup.write_bytes(b"old code")
        recovery = old / ".setup/readback-recovery" / ("a" * 32)
        recovery.mkdir(parents=True); (recovery / "original").write_bytes(b"recovered bytes")
        result = self.prepare()
        self.assertTrue(result["ready"]); self.assertIn("Cleanup retained", result["message"])
        self.assertFalse((old / "Layer01.Arch02").exists()); self.assertFalse((old / ".setup/base/default.xex").exists())
        self.assertEqual(backup.read_bytes(), b"old code")
        self.assertEqual((recovery / "original").read_bytes(), b"recovered bytes")

    def test_cleanup_refuses_forged_manifest_and_temporary_escape(self):
        self.prepare(); old = self.root / self.active()["game"]
        manifest_path = old / ".setup-manifest.json"; manifest = backend.read_json(manifest_path)
        manifest["temporary"]["../../settings.toml"] = sha(b"preserve user data")
        backend.atomic_json(manifest_path, manifest)
        result = self.prepare()
        self.assertTrue(result["ready"]); self.assertIn("Invalid temporary file", result["message"])
        self.assertEqual((old / "Layer01.Arch02").read_bytes(), FILES["Layer01.Arch02"])
        self.assert_userdata()
        manifest["temporary"].pop("../../settings.toml")
        manifest["files"][0]["sha256"] = "0" * 64
        backend.atomic_json(manifest_path, manifest)
        self.assertIn("Installed file list differs", self.service.cleanup_message("Ready."))
        self.assertEqual((old / "Layer01.Arch02").read_bytes(), FILES["Layer01.Arch02"])

    def test_cleanup_hardlinks_stop_whole_generation_preflight(self):
        self.prepare(); old = self.root / self.active()["game"]
        linked = old / "user-link"; outside = self.root / "saves/user.sav"
        os.link(outside, linked)
        result = self.prepare()
        self.assertTrue(result["ready"]); self.assertIn("Linked or special", result["message"])
        self.assertEqual(linked.read_bytes(), b"preserve user data")
        self.assertEqual((old / "Layer01.Arch02").read_bytes(), FILES["Layer01.Arch02"])
        self.assert_userdata()

    @unittest.skipUnless(backend.LINUX, "Native symlink creation")
    def test_cleanup_rejects_linked_generation_and_linked_child(self):
        self.prepare(); old = self.root / self.active()["game"]
        (old / "redirect").symlink_to(self.root / "saves", target_is_directory=True)
        linked = old.parent / ("e" * 32); linked.symlink_to(self.root / "saves", target_is_directory=True)
        result = self.prepare()
        self.assertTrue(result["ready"]); self.assertIn("linked or redirected", result["message"])
        self.assertTrue(linked.is_symlink()); self.assertTrue((old / "redirect").is_symlink())
        self.assertEqual((old / "Layer01.Arch02").read_bytes(), FILES["Layer01.Arch02"])
        self.assert_userdata()

    def test_cleanup_interrupted_file_removal_retries_on_launch_without_prepare(self):
        self.prepare(); old = self.root / self.active()["game"]
        unlink = Path.unlink; interrupted = False
        def fail(path, *args, **kwargs):
            nonlocal interrupted
            if path == old / "Layer01.Arch02":
                interrupted = True; raise OSError("cleanup disk busy")
            return unlink(path, *args, **kwargs)
        with patch.object(Path, "unlink", fail): result = self.prepare()
        self.assertTrue(interrupted); self.assertTrue(result["ready"])
        self.assertIn("cleanup disk busy", result["message"])
        self.assertTrue((self.service.state / "cleanup.json").exists())
        calls = list(self.helpers)
        real_popen = backend.subprocess.Popen
        def launch(command, *args, **kwargs):
            if command == [str(self.root / backend.RUNTIME)]: return type("Child", (), {"pid": 321})()
            return real_popen(command, *args, **kwargs)
        with patch.object(backend.subprocess, "Popen", side_effect=launch): self.service.launch()
        self.assertFalse(old.exists()); self.assertFalse((self.service.state / "cleanup.json").exists())
        self.assertEqual(calls, self.helpers); self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_cleanup_interrupted_final_metadata_removal_retries_safely(self):
        self.prepare(); old = self.root / self.active()["game"]
        unlink = Path.unlink
        def fail(path, *args, **kwargs):
            if path == old / ".setup-owner.json": raise OSError("metadata interruption")
            return unlink(path, *args, **kwargs)
        with patch.object(Path, "unlink", fail): result = self.prepare()
        self.assertTrue(result["ready"]); self.assertIn("metadata interruption", result["message"])
        self.assertFalse((old / ".setup-manifest.json").exists())
        self.assertEqual(self.service.cleanup_installed(), [])
        self.assertFalse(old.exists()); self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_cleanup_changed_active_temporary_file_is_preserved(self):
        with patch.object(self.service, "cleanup_installed", return_value=[]): self.prepare()
        stage = self.root / self.active()["game"]
        metadata = next((stage / ".setup").glob("shaders-*/shader-preparation.json"))
        metadata.write_bytes(b"user changed this report")
        active_before = (self.service.state / "active.json").read_bytes()
        result = self.service.cleanup_installed()
        self.assertTrue(result); self.assertEqual(metadata.read_bytes(), b"user changed this report")
        self.assertEqual((self.service.state / "active.json").read_bytes(), active_before)
        self.assertFalse((stage / ".setup/base/default.xex").exists())
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_cleanup_directory_removal_interruption_retries_from_journal(self):
        self.prepare(); old = self.root / self.active()["game"]
        rmdir = Path.rmdir
        def fail(path):
            if path == old: raise OSError("directory interruption")
            return rmdir(path)
        with patch.object(Path, "rmdir", fail): result = self.prepare()
        self.assertTrue(result["ready"]); self.assertIn("directory interruption", result["message"])
        self.assertTrue(old.exists()); self.assertEqual(list(old.iterdir()), [])
        self.assertEqual(self.service.cleanup_installed(), []); self.assertFalse(old.exists())

    def test_cleanup_removes_verified_code_stamp_and_shader_backups_after_commit(self):
        self.prepare()
        for name in self.service.code_files[1:]:
            path = self.root / name; path.parent.mkdir(parents=True, exist_ok=True); path.write_bytes(b"old build stamp")
        cache = self.root / self.service.cache_path; cache.write_bytes(CACHE + CACHE[8:])
        with patch.object(self.service, "cleanup_installed", return_value=[]): self.prepare()
        stage = self.root / self.active()["game"]
        for index in range(3): self.assertTrue((stage / f".setup/code-backup/{index}").is_file())
        self.assertEqual((stage / ".setup/previous-shaders.bin").read_bytes(), CACHE + CACHE[8:])
        self.assertEqual(self.service.cleanup_installed(), [])
        self.assertFalse((stage / ".setup").exists())
        for name in self.service.code_files[1:]: self.assertEqual((self.root / name).read_bytes(), b"old build stamp")
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_cleanup_cancellation_after_commit_keeps_new_install_ready_and_retryable(self):
        self.prepare(); old = self.root / self.active()["game"]
        original_commit = self.service.commit
        def commit(*args):
            original_commit(*args)
            self.service.cancelled = Mock(side_effect=backend.Cancelled("test cancellation"))
        with patch.object(self.service, "commit", side_effect=commit): result = self.prepare()
        self.assertTrue(result["ready"]); self.assertIn("cleanup paused", result["message"])
        self.assertNotEqual(self.root / self.active()["game"], old); self.assertTrue(old.exists())
        self.service.cancelled = lambda: None
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        self.assertEqual(self.service.cleanup_installed(), []); self.assertFalse(old.exists())

    def test_cleanup_preserves_pending_transaction_until_it_succeeds(self):
        self.prepare(); old = self.root / self.active()["game"]
        relative, stage = self.service.pending_stage()
        (stage / "default.xex").write_bytes(UPDATED)
        self.assertIn("recovery is pending", self.service.cleanup_message("Ready."))
        self.assertEqual((stage / "default.xex").read_bytes(), UPDATED)
        self.assertEqual((old / "Layer01.Arch02").read_bytes(), FILES["Layer01.Arch02"])
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_cleanup_refuses_active_generation_in_recovery_journal(self):
        self.prepare(); active = self.active(); stage = self.root / active["game"]
        backend.atomic_json(self.service.state / "cleanup.json", dict(schema=1, generations={
            active["game"]: dict(manifest_sha256=active["manifest_sha256"], owner_sha256=backend.file_hash(stage / ".setup-owner.json"))}))
        self.assertIn("Invalid cleanup recovery", self.service.cleanup_message("Ready."))
        self.assertEqual((stage / "Layer01.Arch02").read_bytes(), FILES["Layer01.Arch02"])
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_status_sources_never_create_installation(self):
        result=self.service.status(self.iso,self.tu)
        self.assertTrue(result["iso"]["valid"] and result["tu"]["valid"])
        self.assertFalse(result["ready"])
        self.assertFalse((self.root/"assets").exists())

    def test_wrong_edition_tu_and_unsafe_names_rejected(self):
        self.iso.write_bytes(image(dict(FILES, **{"evil.bin":b"bad"})))
        with self.assertRaisesRegex(backend.SetupError,"file list"):self.prepare()
        self.iso.write_bytes(image());self.tu.write_bytes(b"LIVEwrong")
        with self.assertRaisesRegex(backend.SetupError,"update SHA"):self.prepare()
        self.iso.write_bytes(image({"../evil":b"bad"}))
        self.assertFalse(self.service.inspect_source("iso",self.iso)["valid"])
        self.assertFalse((self.root/".launcher/active.json").exists());self.assert_userdata()

    def test_non_executable_disc_corruption_never_commits(self):
        corrupt=image();corrupt[35*2048]^=1;self.iso.write_bytes(corrupt)
        with self.assertRaisesRegex(backend.SetupError,"failed verification"):self.prepare()
        self.assertFalse((self.root/".launcher/active.json").exists());self.assert_userdata()

    def test_helper_failure_retries_same_stage_and_same_imports(self):
        def failed(command,phase,log):
            if phase=="shaders":raise backend.SetupError("simulated shader failure")
            self.helper(command,phase,log)
        self.service.run_helper=failed
        with self.assertRaisesRegex(backend.SetupError,"shader failure"):self.prepare()
        pending=backend.read_json(self.root/".launcher/pending.json")["game"]
        self.assertFalse((self.root/".launcher/active.json").exists())
        self.service.run_helper=self.helper;self.prepare()
        self.assertEqual(self.active()["game"],pending)
        self.assertEqual(self.helpers.count("updating"),1)
        self.assert_userdata()

    def test_failed_repair_keeps_existing_active_data_and_cache(self):
        self.prepare();active=(self.root/".launcher/active.json").read_bytes();cache=(self.root/"cache/shaders.bin").read_bytes()
        def failed(command,phase,log):
            if phase=="compiling":raise backend.SetupError("compiler failed")
            self.helper(command,phase,log)
        self.service.run_helper=failed
        with self.assertRaisesRegex(backend.SetupError,"compiler failed"):self.prepare()
        self.assertEqual((self.root/".launcher/active.json").read_bytes(),active)
        self.assertEqual((self.root/"cache/shaders.bin").read_bytes(),cache)
        self.assertTrue(self.service.install_state(deep=True)["ready"]);self.assert_userdata()

    def test_commit_failure_rolls_back_cache(self):
        self.prepare();active=(self.root/".launcher/active.json").read_bytes()
        cache=self.root/"cache/shaders.bin";cache_before=cache.read_bytes()
        real=backend.atomic_json
        def fail(path,value):
            if path.name=="active.json":raise OSError("pointer write failed")
            return real(path,value)
        with patch.object(backend,"atomic_json",side_effect=fail):
            with self.assertRaisesRegex(OSError,"pointer write failed"):self.prepare()
        self.assertEqual(cache.read_bytes(),cache_before)
        self.assertEqual((self.root/".launcher/active.json").read_bytes(),active)
        self.assertTrue(self.service.install_state(deep=True)["ready"])

    def test_restart_recovers_cache_before_and_after_pointer_commit(self):
        self.prepare();old_active=(self.root/".launcher/active.json").read_bytes()
        relative,stage=self.service.pending_stage();(stage/".setup").mkdir()
        cache=self.root/"cache/shaders.bin";backup=stage/".setup/previous-shaders.bin"
        record=dict(schema=1,game=relative,phase="committing",previous_active=sha(old_active),old_cache=sha(CACHE),new_cache=sha(CACHE+b"new"))
        backend.atomic_json(self.root/".launcher/pending.json",record)
        os.replace(cache,backup);cache.write_bytes(CACHE+b"new")
        self.service.recover_commit()
        self.assertEqual(cache.read_bytes(),CACHE);self.assertEqual((self.root/".launcher/active.json").read_bytes(),old_active)
        backend.atomic_json(self.root/".launcher/pending.json",record)
        # A committed generation may already have been played and grown its operational cache.
        cache.write_bytes(CACHE+CACHE[8:]);backend.atomic_json(self.root/".launcher/active.json",dict(game=relative))
        self.service.recover_commit()
        self.assertEqual(cache.read_bytes(),CACHE+CACHE[8:])
        self.assertEqual(backend.read_json(self.root/".launcher/pending.json")["phase"],"complete")

    def test_failure_and_restart_restore_prior_compiled_code_and_stamps(self):
        self.prepare();prior={name:(self.root/name).read_bytes() if (self.root/name).exists() else None for name in backend.CODE_FILES}
        relative,stage=self.service.pending_stage();context=self.service.code_transaction(stage,relative);context.__enter__()
        for name in backend.CODE_FILES:
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b"new compiled output")
        # A fresh backend recovers a persisted transaction without its old process/context.
        backend.Backend(self.root,reporter=lambda *args,**kwargs:None).recover_code()
        for name,value in prior.items():
            self.assertEqual((self.root/name).read_bytes() if (self.root/name).exists() else None,value)
        context.__exit__(None,None,None)
        def failed(command,phase,log):
            self.helper(command,phase,log)
            if phase=="compiling":
                (self.root/backend.GAME_CODE).write_bytes(b"changed before failure")
                raise backend.SetupError("postcompile failure")
        self.service.run_helper=failed
        with self.assertRaisesRegex(backend.SetupError,"postcompile"):self.prepare()
        self.assertTrue(self.service.install_state(deep=True)["ready"]);self.assert_userdata()

    def test_partial_import_and_title_update_resume(self):
        self.prepare();assets=self.root/"assets";partial=assets/(".import-"+"a"*32);partial.write_bytes(b"LIVEpartial")
        backend.atomic_json(self.root/".launcher/import.json",dict(schema=1,temporary="assets/"+partial.name))
        self.assertEqual(self.service.discover("tu"),assets/"update.bin")
        relative,stage=self.service.pending_stage();patch_file=stage/".setup/update/default.xexp"
        patch_file.parent.mkdir(parents=True);patch_file.write_bytes(b"partial update")
        self.assertTrue(self.service.prepare()["ready"])
        self.assertFalse(partial.exists());self.assertFalse(patch_file.exists())
        self.assertEqual((stage / "default.xex").read_bytes(), UPDATED)

    def test_corrupted_code_backup_never_becomes_rollback_authority(self):
        self.prepare();original=(self.root/backend.GAME_CODE).read_bytes()
        relative,stage=self.service.pending_stage();copy_stat=backend.shutil.copystat
        def corrupt(source,destination,*args,**kwargs):
            copy_stat(source,destination,*args,**kwargs)
            data=bytearray(Path(destination).read_bytes());data[0]^=8;Path(destination).write_bytes(data)
        with patch.object(backend.shutil,"copystat",side_effect=corrupt):
            with self.assertRaisesRegex(backend.SetupError,"backup failed readback"):
                with self.service.code_transaction(stage,relative):self.fail("must not compile")
        self.assertEqual((self.root/backend.GAME_CODE).read_bytes(),original)
        self.assertFalse((self.root/".launcher/code.json").exists());self.assert_userdata()

    def test_corrupted_restore_copy_retains_recoverable_journal(self):
        self.prepare();original=(self.root/backend.GAME_CODE).read_bytes()
        relative,stage=self.service.pending_stage();context=self.service.code_transaction(stage,relative);context.__enter__()
        (self.root/backend.GAME_CODE).write_bytes(b"new code")
        copy=backend.shutil.copy2
        def corrupt(source,destination,*args,**kwargs):
            copy(source,destination,*args,**kwargs)
            data=bytearray(Path(destination).read_bytes());data[0]^=8;Path(destination).write_bytes(data)
        with patch.object(backend.shutil,"copy2",side_effect=corrupt):
            with self.assertRaisesRegex(backend.SetupError,"Restored code failed readback"):
                self.service.recover_code()
        self.assertEqual((self.root/backend.GAME_CODE).read_bytes(),b"new code")
        self.assertTrue((self.root/".launcher/code.json").exists())
        self.service.recover_code();context.__exit__(None,None,None)
        self.assertEqual((self.root/backend.GAME_CODE).read_bytes(),original)

    def test_malformed_prepared_metadata_fails_closed(self):
        self.prepare();active=self.active();manifest_path=self.root/active["game"]/".setup-manifest.json"
        manifest=backend.read_json(manifest_path);manifest["prepared"]=[1,None,"bad"]
        backend.atomic_json(manifest_path,manifest);active["manifest_sha256"]=backend.file_hash(manifest_path)
        backend.atomic_json(self.root/".launcher/active.json",active)
        self.assertFalse(self.service.install_state()["ready"])

    def test_destination_bit_corruption_prevents_activation_and_retries(self):
        def corrupt(command,phase,log):
            self.helper(command,phase,log)
            if phase=="compiling":
                stage=Path(command[-1]);target=stage/"Layer01.Arch02"
                before=target.stat();data=bytearray(target.read_bytes());data[17]^=8;target.write_bytes(data)
                os.utime(target,ns=(before.st_atime_ns,before.st_mtime_ns))
        self.service.run_helper=corrupt
        with self.assertRaisesRegex(backend.SetupError,"Installed file failed verification"):self.prepare()
        self.assertFalse((self.root/".launcher/active.json").exists())
        self.assertFalse((self.root/backend.GAME_CODE).exists())
        self.service.run_helper=self.helper;self.assertTrue(self.prepare()["ready"])
        self.assertTrue(self.service.install_state(deep=True)["ready"]);self.assert_userdata()

    def test_cancel_keeps_prior_install_and_retry_recovers(self):
        self.prepare();active=(self.root/".launcher/active.json").read_bytes()
        token=self.root/".launcher/cancel-test";self.service.cancel_file=token;token.write_text("cancel")
        with self.assertRaises(backend.Cancelled):self.prepare()
        self.assertEqual((self.root/".launcher/active.json").read_bytes(),active)
        token.unlink();self.assertTrue(self.prepare()["ready"]);self.assert_userdata()

    def test_collision_preserves_different_source(self):
        (self.root/"assets").mkdir();collision=self.root/"assets/owned.iso";collision.write_bytes(b"user file")
        with self.assertRaisesRegex(backend.SetupError,"different"):self.prepare()
        self.assertEqual(collision.read_bytes(),b"user file");self.assert_userdata()

    def test_import_readback_rejects_corrupt_copy_before_publishing(self):
        original=self.iso.read_bytes();sync=backend.os.fsync
        def corrupt(descriptor):
            sync(descriptor)
            for temporary in (self.root/"assets").glob(".import-*"):
                if temporary.stat().st_size:
                    with temporary.open("r+b") as stream:
                        first=stream.read(1);stream.seek(0);stream.write(bytes([first[0]^8]))
        with patch.object(backend.os,"fsync",side_effect=corrupt):
            with self.assertRaisesRegex(backend.SetupError,"failed readback verification"):self.prepare()
        self.assertEqual(self.iso.read_bytes(),original)
        self.assertFalse((self.root/"assets/owned.iso").exists())
        self.assertFalse(list((self.root/"assets").glob(".import-*")))
        self.assertFalse((self.root/".launcher/active.json").exists());self.assert_userdata()
        self.assertTrue(self.prepare()["ready"])

    def test_timestamp_precision_change_hashes_bytes_without_rewriting_manifest(self):
        self.prepare();stage=self.root/self.active()["game"];target=stage/"autoexec.cfg"
        manifest=(stage/".setup-manifest.json").read_bytes();before=target.stat()
        rounded=(before.st_mtime_ns//2000000000)*2000000000
        os.utime(target,ns=(before.st_atime_ns,rounded))
        self.assertTrue(self.service.install_state()["ready"])
        self.assertEqual((stage/".setup-manifest.json").read_bytes(),manifest)
        data=bytearray(target.read_bytes());data[0]^=8;target.write_bytes(data)
        os.utime(target,ns=(before.st_atime_ns,rounded))
        self.assertFalse(self.service.install_state()["ready"])

    def test_readiness_detects_corruption_even_restored_mtime(self):
        self.prepare();target=self.root/self.active()["game"]/"autoexec.cfg";info=target.stat()
        target.write_bytes(b"x"*info.st_size);os.utime(target,ns=(info.st_atime_ns,info.st_mtime_ns))
        self.assertFalse(self.service.install_state(deep=True)["ready"])

    def test_runtime_shader_cache_growth_does_not_invalidate_installation(self):
        self.prepare();cache=self.root/"cache/shaders.bin"
        cache.write_bytes(CACHE+CACHE[8:])
        self.assertTrue(self.service.install_state(deep=True)["ready"])
        cache.write_bytes(b"wrong cache")
        self.assertFalse(self.service.install_state()["ready"])

    def test_active_path_escape_and_forged_prepared_list_rejected(self):
        self.prepare();active=self.active();active["game"]="../saves";backend.atomic_json(self.root/".launcher/active.json",active)
        self.assertFalse(self.service.install_state()["ready"]);self.assert_userdata()

    def test_missing_component_and_running_game_fail_before_import(self):
        with patch.object(backend,"game_running",return_value=True):
            with self.assertRaisesRegex(backend.SetupError,"Close this copy"):self.prepare()
        (self.root/backend.SHADER_PREP).unlink()
        with self.assertRaisesRegex(backend.SetupError,"[Cc]omponent is missing"):self.prepare()
        self.assertFalse((self.root/"assets").exists())

    def test_installer_lock_refuses_concurrent_prepare(self):
        with self.service.lock():
            with self.assertRaisesRegex(backend.SetupError,"already running"):
                with self.service.lock():pass

    def test_cancel_path_and_linked_install_paths_rejected(self):
        with self.assertRaisesRegex(backend.SetupError,"cancellation"):
            backend.Backend(self.root,self.root/"settings.toml")
        outside=self.folder/"outside";outside.mkdir()
        if os.name=="nt":
            result=subprocess.run(["cmd","/c","mklink","/J",str(self.root/"assets"),str(outside)],capture_output=True)
            self.assertEqual(result.returncode,0,result.stderr)
        else:(self.root/"assets").symlink_to(outside,target_is_directory=True)
        try:
            with self.assertRaisesRegex(backend.SetupError,"linked|redirected"):backend.Backend(self.root)
            self.assertEqual(list(outside.iterdir()),[])
        finally:
            if os.name=="nt":os.rmdir(self.root/"assets")
            else:(self.root/"assets").unlink()

    def test_launch_validates_and_uses_fixed_executable(self):
        self.prepare()
        real_popen=backend.subprocess.Popen
        child=type("Child",(),{"pid":123})()
        def intercept(command,*args,**kwargs):
            return child if command==[str(self.root/backend.RUNTIME)] else real_popen(command,*args,**kwargs)
        with patch.object(backend.subprocess,"Popen",side_effect=intercept) as launch:
            self.assertEqual(self.service.launch()["pid"],123)
            self.assertEqual(launch.call_args.args[0],[str(self.root/backend.RUNTIME)])
            self.assertEqual(launch.call_args.kwargs["cwd"],self.root)
            if backend.LINUX:
                self.assertTrue(launch.call_args.kwargs["start_new_session"])
                for name in ("stdin", "stdout", "stderr"):
                    self.assertEqual(launch.call_args.kwargs[name], subprocess.DEVNULL)

    def test_diagnostics_are_explicit_and_runs_are_separate(self):
        self.prepare()
        calls = []
        real_popen = backend.subprocess.Popen
        def launch(command, *args, **kwargs):
            if command != [str(self.root / backend.RUNTIME)]:
                return real_popen(command, *args, **kwargs)
            calls.append(kwargs)
            if kwargs["stdout"] != subprocess.DEVNULL:
                kwargs["stdout"].write(b"fixture diagnostic output\n")
            return type("Child", (), {"pid": 123})()
        inherited = {"C2_DIAGNOSTICS": "1", "C2_INPUT_TRACE": "1", "XEX_TRACE_AUDIO_GRAPH": "1",
                     "XEX_CAPTURE_DIR": "elsewhere", "XEX_PERF": "1", "REXLIVELESS_MOCK": "1",
                     "REXLIVELESS_FORCE_RELAY": "1", "REXGLUE_GUIDE_DATA": "private-fixture",
                     "REXLIVELESS_SERVER": "http://fixture.invalid:36100", "KEEP_FOR_GAME": "yes"}
        with patch.dict(os.environ, inherited), patch.object(backend.subprocess, "Popen", side_effect=launch):
            self.service.launch()
            normal = calls[-1]
            for key in inherited:
                if key not in {"KEEP_FOR_GAME", "REXLIVELESS_SERVER"}: self.assertNotIn(key, normal["env"])
            self.assertEqual(normal["env"]["KEEP_FOR_GAME"], "yes")
            self.assertEqual(normal["env"]["REXLIVELESS_SERVER"], inherited["REXLIVELESS_SERVER"])
            self.assertEqual(normal["stdout"], subprocess.DEVNULL)
            self.assertEqual(normal["stderr"], subprocess.DEVNULL)
            self.assertFalse((self.service.state / "diagnostics").exists())
            for _ in range(2): self.service.launch(diagnostics=True)
        folders = []
        for call in calls[1:]:
            self.assertEqual(call["env"]["C2_DIAGNOSTICS"], "1")
            self.assertNotIn("C2_INPUT_TRACE", call["env"])
            for key in ("REXLIVELESS_MOCK", "REXLIVELESS_FORCE_RELAY", "REXGLUE_GUIDE_DATA"):
                self.assertNotIn(key, call["env"])
            self.assertEqual(call["env"]["REXLIVELESS_SERVER"], inherited["REXLIVELESS_SERVER"])
            run = Path(call["env"]["XEX_CAPTURE_DIR"])
            self.assertEqual(run.parent, self.service.state / "diagnostics")
            self.assertEqual((run / "runtime.log").read_bytes(), b"fixture diagnostic output\n")
            self.assertIs(call["stdout"], call["stderr"])
            self.assertTrue(call["stdout"].closed)
            folders.append(run)
        self.assertNotEqual(*folders)

    def test_diagnostics_flag_cannot_modify_setup(self):
        for action in ("status", "check", "prepare", "cancel"):
            with patch("sys.stderr", new=io.StringIO()), self.assertRaises(SystemExit) as failure:
                backend.main([action, "--root", str(self.root), "--diagnostics"])
            self.assertEqual(failure.exception.code, 2)

    def test_real_helper_json_progress_and_raw_log(self):
        log=self.root/"raw.log"
        backend.Backend.run_helper(self.service,[sys.executable,"-c","print('{\"type\":\"progress\",\"stage\":\"compile\",\"done\":1,\"total\":2}');print('raw compiler diagnostic')"],"compiling",log)
        self.assertIn(b"raw compiler diagnostic",log.read_bytes())
        self.assertTrue(any(e.get("progress")==.5 for e in self.events))

    def test_cancellation_remains_live_after_helper_closes_output(self):
        (self.root/".launcher").mkdir(exist_ok=True);token=self.root/".launcher/cancel-eof";self.service.cancel_file=token
        timer=threading.Timer(.3,lambda:token.write_text("cancel"));timer.start()
        started=time.monotonic()
        try:
            with self.assertRaises(backend.Cancelled):
                backend.Backend.run_helper(self.service,[sys.executable,"-c","import os,time;os.close(1);os.close(2);time.sleep(10)"],"compiling",self.root/"eof.log")
        finally:timer.join()
        self.assertLess(time.monotonic()-started,5)

    def test_cancel_kills_only_owned_helper_tree(self):
        marker=self.root/"unexpected-child-output"
        script=self.root/"helper.py"
        script.write_text("import subprocess,sys,time\nsubprocess.Popen([sys.executable,'-c',"+repr("import time;from pathlib import Path;time.sleep(1);Path("+repr(str(marker))+").write_text('bad')")+"])\nprint('child started',flush=True)\ntime.sleep(10)\n")
        (self.root/".launcher").mkdir(exist_ok=True);token=self.root/".launcher/cancel-tree";self.service.cancel_file=token
        timer=threading.Timer(.3,lambda:token.write_text("cancel"));timer.start()
        try:
            with self.assertRaises(backend.Cancelled):
                backend.Backend.run_helper(self.service,[sys.executable,str(script)],"compiling",self.root/"tree.log")
        finally:timer.join()
        time.sleep(1.1);self.assertFalse(marker.exists())

    @unittest.skipUnless(backend.LINUX, "Native Linux boundary")
    def test_linux_requires_real_native_components_before_import(self):
        runtime = self.root / backend.RUNTIME
        for invalid in (b"MZ" + b"\0" * 100, b"#!/bin/sh\nexit 0\n"):
            runtime.write_bytes(invalid)
            result = self.service.install_state()
            self.assertFalse(result["ready"])
            self.assertIn("ELF64", result["message"])
            with self.assertRaisesRegex(backend.SetupError, "ELF64"):
                self.prepare()
            self.assertFalse((self.root / "assets").exists())
        runtime.unlink()
        self.assertIn("Native Linux component is missing", self.service.install_state()["message"])

    @unittest.skipUnless(backend.LINUX, "Native Linux boundary")
    def test_linux_elf_permissions_architecture_and_load_bounds(self):
        path = self.root / backend.RUNTIME
        original = path.read_bytes()
        backend.native_binary(path)
        path.chmod(0o644)
        with self.assertRaisesRegex(backend.SetupError, "not executable"):
            backend.native_binary(path)
        backend.native_binary(path, shared=True)  # Shared objects need readable bytes, not the executable bit.
        path.chmod(0o755)
        for position, value, pattern in ((18, 183, "x86-64"), (16, 1, "x86-64")):
            damaged = bytearray(original); struct.pack_into("<H", damaged, position, value)
            path.write_bytes(damaged)
            with self.assertRaisesRegex(backend.SetupError, pattern): backend.native_binary(path)
        damaged = bytearray(original)
        offset = struct.unpack_from("<Q", damaged, 32)[0]
        count = struct.unpack_from("<H", damaged, 56)[0]
        for index in range(count):
            at = offset + index * 56
            if struct.unpack_from("<I", damaged, at)[0] == 1:
                struct.pack_into("<Q", damaged, at + 8, len(damaged))
                break
        path.write_bytes(damaged)
        with self.assertRaisesRegex(backend.SetupError, "load segment"): backend.native_binary(path)
        path.write_bytes(original[:70])
        with self.assertRaisesRegex(backend.SetupError, "x86-64"): backend.native_binary(path)

    @unittest.skipUnless(backend.LINUX, "Native Linux process identity")
    def test_linux_running_game_matches_inode_and_replaced_path_only(self):
        executable = self.root / backend.RUNTIME
        shutil.copyfile("/usr/bin/sleep", executable)
        executable.chmod(0o755)
        other = self.folder / backend.RUNTIME
        shutil.copy2(executable, other)
        process = subprocess.Popen([str(executable), "30"], start_new_session=True)
        try:
            self.assertTrue(REAL_GAME_RUNNING(executable))
            self.assertFalse(REAL_GAME_RUNNING(other))
            alias = self.folder / "hardlink"
            os.link(executable, alias)
            self.assertTrue(REAL_GAME_RUNNING(alias))
            replacement = self.root / "replacement"
            shutil.copy2("/usr/bin/true", replacement)
            os.replace(replacement, executable)
            self.assertTrue(REAL_GAME_RUNNING(executable))
        finally:
            process.terminate(); process.wait(timeout=5)
        self.assertFalse(REAL_GAME_RUNNING(executable))

    @unittest.skipUnless(backend.LINUX, "Native Linux file locks")
    def test_linux_source_lock_and_symlink_refusal(self):
        import fcntl
        with self.iso.open("rb") as locked:
            fcntl.flock(locked.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
            with self.assertRaises(BlockingIOError):
                with backend.source_file(self.iso): self.fail("locked source was opened")
        linked = self.external / "linked.iso"; linked.symlink_to(self.iso)
        with self.assertRaisesRegex(backend.SetupError, "linked|redirected"):
            with backend.source_file(linked): self.fail("linked source was opened")
        with backend.source_file(self.iso) as opened:
            self.assertEqual(opened.read(), self.iso.read_bytes())

    @unittest.skipUnless(backend.LINUX, "Native Linux subprocesses")
    def test_linux_private_cxx_runtime_cannot_mask_host_driver_dependencies(self):
        self.prepare()
        path=self.root/"lib/libstdc++.so.6";path.parent.mkdir(exist_ok=True);path.write_bytes(b"old private runtime")
        state=self.service.install_state()
        self.assertFalse(state["ready"])
        self.assertIn("private libstdc++",state["message"])
        self.assertEqual(path.read_bytes(),b"old private runtime")
        self.assert_userdata()

    @unittest.skipUnless(backend.LINUX, "Native Linux loader")
    def test_linux_loader_checks_real_dependencies_without_executing_entrypoint_or_path_tools(self):
        executable=self.root/backend.RUNTIME
        shutil.copyfile("/usr/bin/false",executable);executable.chmod(0o755)
        with patch.dict(os.environ,{"PATH":"","PYTHONHOME":"/private/python","LD_LIBRARY_PATH":"/private/gtk"},clear=True):
            backend.native_dependencies(self.root,[executable])
        self.assertNotEqual(subprocess.run([str(executable)]).returncode,0)

    @unittest.skipUnless(backend.LINUX, "Native Linux loader")
    def test_linux_loader_failure_is_actionable_and_prevents_imports(self):
        with patch.object(backend.subprocess,"run",return_value=subprocess.CompletedProcess([],1,"","GLIBCXX_3.4.30 not found")):
            with self.assertRaisesRegex(backend.SetupError,"system C\\+\\+ runtime.*GLIBCXX_3.4.30"):
                backend.native_dependencies(self.root,[self.root/backend.RUNTIME])
        with patch.object(backend,"native_dependencies",side_effect=backend.SetupError("system dependency unavailable")), \
             patch.object(self.service,"inspect_iso") as inspect, patch.object(self.service,"import_source") as importing:
            with self.assertRaisesRegex(backend.SetupError,"dependency unavailable"):self.prepare()
            inspect.assert_not_called();importing.assert_not_called()
        self.assertFalse((self.root/".launcher/active.json").exists())
        self.assert_userdata()

    @unittest.skipUnless(backend.LINUX, "Native Linux loader")
    def test_linux_loader_timeout_and_malformed_interpreter_fail_closed(self):
        executable=self.root/backend.RUNTIME
        with patch.object(backend.subprocess,"run",side_effect=subprocess.TimeoutExpired("loader",10)):
            with self.assertRaisesRegex(backend.SetupError,"Could not check Linux dependencies"):
                backend.native_dependencies(self.root,[executable])
        raw=bytearray(executable.read_bytes());offset=struct.unpack_from("<Q",raw,32)[0];count=struct.unpack_from("<H",raw,56)[0]
        for index in range(count):
            current=offset+56*index
            if struct.unpack_from("<I",raw,current)[0]==3:
                start=struct.unpack_from("<Q",raw,current+8)[0]
                raw[start]=ord('x');break
        executable.write_bytes(raw)
        with patch.object(backend.subprocess,"run") as run:
            with self.assertRaisesRegex(backend.SetupError,"unsupported Linux loader"):
                backend.native_dependencies(self.root,[executable])
            run.assert_not_called()

    @unittest.skipUnless(backend.LINUX, "Native Linux subprocesses")
    def test_linux_filesystem_preflight_precedes_source_reads_and_import(self):
        with patch.object(backend.disc, "publish_noreplace", side_effect=OSError(errno.EINVAL, "unsupported mount")), \
             patch.object(self.service, "inspect_iso") as inspect, \
             patch.object(self.service, "import_source") as importing:
            with self.assertRaisesRegex(OSError, "unsupported mount"):
                self.prepare()
            inspect.assert_not_called(); importing.assert_not_called()
        self.assertFalse(list((self.root / "assets").glob(".publish-check-*")))
        self.assertFalse((self.root / ".launcher/active.json").exists())
        self.assert_userdata()

    @unittest.skipUnless(backend.LINUX, "Native Linux subprocesses")
    def test_linux_filesystem_probe_does_not_remove_raced_destination(self):
        destinations = []
        def collide(source, target):
            target.write_bytes(b"unrelated concurrent file")
            destinations.append(target)
            raise FileExistsError("destination already exists")
        with patch.object(backend.disc, "publish_noreplace", side_effect=collide):
            with self.assertRaises(FileExistsError):
                self.service.check_publication()
        self.assertEqual(destinations[0].read_bytes(), b"unrelated concurrent file")
        self.assertEqual(list((self.root / "assets").glob(".publish-check-*")), destinations)
        self.assert_userdata()

    @unittest.skipUnless(backend.LINUX, "Native Linux subprocesses")
    def test_linux_publish_without_hardlinks_preserves_collisions_and_failures(self):
        source, target = self.folder / "temporary", self.folder / "published"
        source.write_bytes(b"owned complete temporary")
        with patch.object(os, "link", side_effect=AssertionError("hard links are not portable")):
            backend.disc.publish_noreplace(source, target)
        self.assertFalse(source.exists())
        self.assertEqual(target.read_bytes(), b"owned complete temporary")
        source.write_bytes(b"replacement forbidden")
        with self.assertRaises(FileExistsError):
            backend.disc.publish_noreplace(source, target)
        self.assertEqual(source.read_bytes(), b"replacement forbidden")
        self.assertEqual(target.read_bytes(), b"owned complete temporary")
        link = self.folder / "existing-link"; link.symlink_to(target)
        with self.assertRaises(FileExistsError):
            backend.disc.publish_noreplace(source, link)
        self.assertTrue(link.is_symlink())
        with patch.object(backend.disc.ctypes, "CDLL", return_value=object()):
            with self.assertRaisesRegex(OSError, "no-replace rename is unavailable"):
                backend.disc.publish_noreplace(source, self.folder / "unsupported")
        self.assertTrue(source.exists())
        self.assertFalse((self.folder / "unsupported").exists())

    @unittest.skipUnless(backend.LINUX, "Native Linux subprocesses")
    def test_linux_native_environment_excludes_launcher_libraries(self):
        with patch.dict(os.environ, {"PYTHONHOME": "/private/python", "PYTHONPATH": "/private/gi",
                                     "GI_TYPELIB_PATH": "/private/typelib", "LD_LIBRARY_PATH": "/private/gtk",
                                     "C2_ORIGINAL_LD_LIBRARY_PATH": "/user/libs", "XEX_TRACE_AUDIO_GRAPH": "1",
                                     "DISPLAY": ":0"}, clear=True):
            env = backend.child_environment(self.root)
            self.assertEqual(env["LD_LIBRARY_PATH"], str(self.root / "lib") + ":/user/libs")
            self.assertEqual(env["DISPLAY"], ":0")
            for key in ("PYTHONHOME", "PYTHONPATH", "GI_TYPELIB_PATH", "XEX_TRACE_AUDIO_GRAPH",
                        "C2_ORIGINAL_LD_LIBRARY_PATH"):
                self.assertNotIn(key, env)
            backend.Backend.run_helper(self.service, ["/usr/bin/env"], "compiling", self.root / "environment.log")
            actual = (self.root / "environment.log").read_text()
            self.assertIn("LD_LIBRARY_PATH=" + str(self.root / "lib") + ":/user/libs", actual)
            self.assertNotIn("/private/", actual)
        with patch.dict(os.environ, {"LD_LIBRARY_PATH": "/private/gtk"}, clear=True):
            self.assertEqual(backend.child_environment(self.root)["LD_LIBRARY_PATH"], str(self.root / "lib"))

    @unittest.skipUnless(backend.LINUX, "Native Linux subprocesses")
    def test_linux_real_shell_and_elf_helpers_and_failed_exit(self):
        log = self.root / "native.log"
        backend.Backend.run_helper(self.service, ["/bin/sh", "-c", "printf 'native shell output\\n'"], "compiling", log)
        self.assertIn(b"native shell output", log.read_bytes())
        backend.Backend.run_helper(self.service, [self.root / backend.RUNTIME], "compiling", log)
        with self.assertRaisesRegex(backend.SetupError, "Compiling failed"):
            backend.Backend.run_helper(self.service, ["/bin/sh", "-c", "exit 7"], "compiling", log)

    @unittest.skipUnless(backend.LINUX, "Native Linux process group cancellation")
    def test_linux_cancel_kills_descendant_after_parent_exit_and_preserves_other_group(self):
        marker = self.root / "descendant-output"
        child = "import signal,time;from pathlib import Path;signal.signal(signal.SIGTERM,signal.SIG_IGN);time.sleep(1);Path(" + repr(str(marker)) + ").write_text('bad')"
        parent = "import subprocess,sys;subprocess.Popen([sys.executable,'-c'," + repr(child) + "]);print('parent exited',flush=True)"
        unrelated = subprocess.Popen(["/usr/bin/sleep", "30"], start_new_session=True)
        (self.root / ".launcher").mkdir(exist_ok=True)
        token = self.root / ".launcher/cancel-group"; self.service.cancel_file = token
        timer = threading.Timer(.3, lambda: token.write_text("cancel")); timer.start()
        try:
            with self.assertRaises(backend.Cancelled):
                backend.Backend.run_helper(self.service, [sys.executable, "-c", parent], "compiling", self.root / "group.log")
            time.sleep(1.1)
            self.assertFalse(marker.exists())
            self.assertIsNone(unrelated.poll())
        finally:
            timer.join(); unrelated.terminate(); unrelated.wait(timeout=5)

    @unittest.skipUnless(backend.LINUX, "Native Linux manifest isolation")
    def test_linux_rejects_windows_prepared_manifest_and_bad_shared_object(self):
        self.prepare()
        code = self.root / backend.GAME_CODE
        code.write_bytes(b"MZ" + b"\0" * 100)
        active = self.active(); manifest_path = self.root / active["game"] / ".setup-manifest.json"
        manifest = backend.read_json(manifest_path)
        for item in manifest["prepared"]:
            if item["path"] == backend.GAME_CODE:
                item.update(size=code.stat().st_size, sha256=backend.file_hash(code))
        backend.atomic_json(manifest_path, manifest)
        active["manifest_sha256"] = backend.file_hash(manifest_path)
        backend.atomic_json(self.root / ".launcher/active.json", active)
        self.assertIn("ELF64", self.service.install_state()["message"])
        for item in manifest["prepared"]:
            if item["path"] == backend.GAME_CODE: item["path"] = "Condemned2.dll"
            if item["path"] == backend.RUNTIME: item["path"] = "Condemned2.exe"
        backend.atomic_json(manifest_path, manifest)
        active["manifest_sha256"] = backend.file_hash(manifest_path)
        backend.atomic_json(self.root / ".launcher/active.json", active)
        self.assertFalse(self.service.install_state()["ready"])


if __name__=="__main__":unittest.main(verbosity=2)
