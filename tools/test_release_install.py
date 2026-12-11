"""Small package transactions: interruption, rollback, ownership and handoff."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "launcher"))
import release_install as update

MANIFEST = "support/package-manifest.json"


def package(root, new=False):
    files = {
        "Condemned 2 Bloodier Edition.exe": b"new launcher" if new else b"old launcher",
        "game/Condemned2.exe": b"new game" if new else b"old game",
        "fonts/MiramontePro.ttf": b"new font" if new else b"old font",
        "fonts/MiramonteProBold.ttf": b"new bold font" if new else b"old bold font",
        "support/payload/release_install.py": (ROOT / "launcher/release_install.py").read_bytes(),
        "support/payload/release_download.py": b"# isolated fixture download\n",
        "support/payload/release_updates.py": b"# isolated fixture checker\n",
        "support/payload/python/python.exe": b"isolated interpreter",
        "support/payload/python/Lib/os.py": b"isolated stdlib",
        "support/payload/python/DLLs/_ssl.pyd": b"isolated extension",
        "support/payload/python/python312._pth": b"DLLs\nLib\n.\n",
        ("support/licenses/new.txt" if new else "support/licenses/obsolete.txt"): b"notice",
    }
    records = {}
    for name, data in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        records[name] = hashlib.sha256(data).hexdigest()
    (root / MANIFEST).write_text(json.dumps(dict(files=records)))


def package_files(root, selected, verify=False):
    records = json.loads((root / MANIFEST).read_text())["files"]
    records[MANIFEST] = update.download.digest(root / MANIFEST)
    for name, checksum in records.items():
        if not update.download.owned(name, selected):
            raise ValueError("Unmanaged fixture member")
        if verify and update.download.digest(root / name) != checksum:
            raise ValueError("Damaged fixture")
    return records


class InstallerTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name) / "portable"
        self.root.mkdir()
        self.preserved = ["assets/My disc.iso", "assets/.installed/" + "a" * 32 + "/default.xex",
                          "game/hdd/save.bin", "game/settings.toml", "game/Condemned2.dll",
                          "game/cache/shaders.bin", "game/compiler/work/old.obj",
                          "launcher/active.json", "launcher/portable.json", "personal-note.txt"]
        for name in self.preserved:
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"user data unchanged")
        package(self.root)
        self.addCleanup(patch.stopall)
        patch.object(update.download, "package_files", side_effect=package_files).start()
        def incoming(stage, selected, version, notify, cancel):
            cancel()
            package(stage / "new", new=True)
            return dict(version=version)
        patch.object(update.download, "prepare", side_effect=incoming).start()

    def snapshot(self):
        return {path.relative_to(self.root).as_posix(): path.read_bytes()
                for path in self.root.rglob("*") if path.is_file() and
                not path.relative_to(self.root).as_posix().startswith(update.STAGE + "/")}

    def prepare(self):
        before = self.snapshot()
        value = update.prepare(self.root, "windows", "0.3", notify=lambda *a, **k: None)
        self.assertEqual(before, self.snapshot())
        return value, before

    def test_installs_in_place_preserving_all_user_files(self):
        value, before = self.prepare()
        self.assertEqual(update.apply(self.root), "0.3")
        self.assertEqual(update.transaction(self.root)["phase"], "committed")
        self.assertFalse((self.root / "support/licenses/obsolete.txt").exists())
        self.assertEqual((self.root / "game/Condemned2.exe").read_bytes(), b"new game")
        for name in self.preserved:
            self.assertEqual((self.root / name).read_bytes(), before[name])
            self.assertNotIn(name, value["files"])
        update.retire(self.root)
        self.assertFalse((self.root / update.STAGE / "transaction.json").exists())
        self.assertTrue(update.cleanup(self.root))
        self.assertFalse((self.root / update.STAGE).exists())

    def test_folder_source_and_installation_metadata_survive_package_update(self):
        installed = "assets/.installed/" + "a" * 32
        source_files = {
            "assets/Disc/default.xex": b"original executable",
            "assets/Disc/Layer00.Arch00": b"original archive",
            "assets/Disc/$systemupdate/su20076000_00000000": b"original console update",
        }
        manifest = json.dumps(dict(schema=1, title_id="534507EF", source_kind="folder",
                                   iso="assets/Disc", tu="assets/TU_supported")).encode()
        preserved = dict(source_files, **{
            "assets/TU_supported": b"original title update",
            installed + "/default.xex": b"installed updated executable",
            installed + "/Layer00.Arch00": b"installed archive",
            installed + "/.setup-manifest.json": manifest,
            "launcher/active.json": json.dumps(dict(game=installed,
                manifest_sha256=hashlib.sha256(manifest).hexdigest())).encode(),
            "game/hdd/save.bin": b"folder install checkpoint",
            "game/settings.toml": b"folder install settings",
        })
        (self.root / "assets/My disc.iso").unlink()
        for name, contents in preserved.items():
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(contents)
            for platform in ("windows", "linux"):
                self.assertFalse(update.download.owned(name, platform), (platform, name))
        value, _ = self.prepare()
        self.assertTrue(set(preserved).isdisjoint(value["files"]))
        self.assertEqual(update.apply(self.root), "0.3")
        self.assertEqual((self.root / "game/Condemned2.exe").read_bytes(), b"new game")
        update.retire(self.root)
        self.assertTrue(update.cleanup(self.root))
        for name, contents in preserved.items():
            self.assertEqual((self.root / name).read_bytes(), contents, name)
        self.assertFalse((self.root / "assets/My disc.iso").exists())

    def test_recovery_runner_preserves_python_subdirectories(self):
        value, _ = self.prepare()
        for name in ("python/Lib/os.py", "python/DLLs/_ssl.pyd", "python/python312._pth"):
            self.assertIn(name, value["runner"])
            self.assertTrue((self.root / update.STAGE / "runner" / name).is_file())
        self.assertFalse((self.root / update.STAGE / "runner/os.py").exists())
        update.verify_runner(self.root, value)

    def test_each_interrupted_replacement_restores_original_bytes(self):
        value, before = self.prepare()
        count = sum(row["new"] is not None for row in value["files"].values())
        original = update.copy_atomic
        for stop in range(1, count + 1):
            with self.subTest(replacement=stop):
                update.write(self.root / update.STAGE / "transaction.json", dict(value, phase="prepared"))
                copied = 0
                def interrupt(source, destination):
                    nonlocal copied
                    original(source, destination)
                    copied += 1
                    if copied == stop:
                        raise KeyboardInterrupt("simulated power interruption")
                with patch.object(update, "copy_atomic", side_effect=interrupt):
                    with self.assertRaises(KeyboardInterrupt):
                        update.apply(self.root)
                self.assertTrue(update.recover(self.root))
                self.assertEqual(self.snapshot(), before)
                self.assertFalse(update.recover(self.root))

    def test_ordinary_copy_failure_rolls_back_and_keeps_backup(self):
        _, before = self.prepare()
        original, fired = update.copy_atomic, False
        def fail_once(source, destination):
            nonlocal fired
            original(source, destination)
            if not fired:
                fired = True
                raise OSError("disk temporarily unavailable")
        with patch.object(update, "copy_atomic", side_effect=fail_once):
            with self.assertRaises(OSError):
                update.apply(self.root)
        self.assertEqual(self.snapshot(), before)
        self.assertEqual(update.transaction(self.root)["phase"], "rolled_back")
        self.assertTrue((self.root / update.STAGE / "backup").exists())

    def test_interrupted_rollback_can_retry(self):
        _, before = self.prepare()
        original = update.copy_atomic
        def crash(source, destination):
            original(source, destination)
            raise KeyboardInterrupt("power loss")
        with patch.object(update, "copy_atomic", side_effect=crash):
            with self.assertRaises(KeyboardInterrupt):
                update.apply(self.root)
            with self.assertRaises(KeyboardInterrupt):
                update.recover(self.root)
        self.assertTrue(update.recover(self.root))
        self.assertEqual(self.snapshot(), before)

    def test_modified_owned_file_and_unknown_collision_refused(self):
        for name in ("game/Condemned2.exe", "support/licenses/new.txt"):
            with self.subTest(path=name):
                path = self.root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"personal modification")
                before = self.snapshot()
                with self.assertRaisesRegex(ValueError, "modified|unrecognized"):
                    update.prepare(self.root, "windows", "0.3", notify=lambda *a, **k: None)
                self.assertEqual(self.snapshot(), before)
                self.assertFalse((self.root / update.STAGE).exists())
                path.unlink()
                package(self.root)

    def test_missing_old_owned_file_is_repaired(self):
        (self.root / "game/Condemned2.exe").unlink()
        self.prepare()
        update.apply(self.root)
        self.assertEqual((self.root / "game/Condemned2.exe").read_bytes(), b"new game")

    def test_tampered_stage_backup_or_runner_rejected_before_mutation(self):
        for relative in ("new/game/Condemned2.exe", "backup/game/Condemned2.exe", "runner/release_install.py"):
            with self.subTest(path=relative):
                _, before = self.prepare()
                (self.root / update.STAGE / relative).write_bytes(b"tampered")
                with self.assertRaises(ValueError):
                    update.apply(self.root)
                self.assertEqual(self.snapshot(), before)
                update.remove_stage(self.root)

    def test_changed_destination_after_staging_is_preserved(self):
        self.prepare()
        path = self.root / "game/Condemned2.exe"
        path.write_bytes(b"changed after staging")
        before = self.snapshot()
        with self.assertRaisesRegex(ValueError, "changed"):
            update.apply(self.root)
        self.assertEqual(self.snapshot(), before)

    def test_recovery_does_not_overwrite_post_interruption_changes(self):
        value, _ = self.prepare()
        update.write(self.root / update.STAGE / "transaction.json", dict(value, phase="applying"))
        (self.root / "game/Condemned2.exe").write_bytes(b"new personal data")
        before = self.snapshot()
        with self.assertRaisesRegex(ValueError, "preserving"):
            update.recover(self.root)
        self.assertEqual(self.snapshot(), before)

    def test_unmanaged_journal_operation_cannot_delete_save(self):
        value, before = self.prepare()
        value["files"]["game/hdd/save.bin"] = dict(old=hashlib.sha256(b"user data unchanged").hexdigest(), new=None, old_mode=0o600, new_mode=None)
        update.write(self.root / update.STAGE / "transaction.json", value)
        with self.assertRaisesRegex(ValueError, "unmanaged"):
            update.recover(self.root)
        self.assertEqual(self.snapshot(), before)

    def test_cancel_before_journal_leaves_current_package_unchanged(self):
        before = self.snapshot()
        def cancel():
            raise update.Cancelled("cancelled")
        with self.assertRaises(update.Cancelled):
            update.prepare(self.root, "windows", "0.3", notify=lambda *a, **k: None, cancel=cancel)
        self.assertEqual(self.snapshot(), before)
        self.assertFalse((self.root / update.STAGE).exists())

    def test_cancel_after_journal_can_retry_without_restart(self):
        value, before = self.prepare()
        update.cancel_prepared(self.root, value)
        self.assertEqual(self.snapshot(), before)
        self.assertFalse((self.root / update.STAGE).exists())
        self.prepare()

    def test_crash_before_journal_can_retry_without_restart(self):
        original_copy = update.copy_atomic
        for phase in ("download", "extraction", "backup"):
            with self.subTest(phase=phase):
                before = self.snapshot()
                def interrupt_download(stage, selected, version, notify, cancel):
                    if phase == "download":
                        (stage / "download.part").write_bytes(b"incomplete archive")
                        raise KeyboardInterrupt("power loss during download")
                    package(stage / "new", new=True)
                    if phase == "extraction":
                        raise KeyboardInterrupt("power loss during extraction")
                    return dict(version=version)
                def interrupt_copy(source, destination):
                    original_copy(source, destination)
                    if "backup" in destination.parts:
                        raise KeyboardInterrupt("power loss during backup")
                # Abrupt termination cannot run Python's exception cleanup.
                with patch.object(update.download, "prepare", side_effect=interrupt_download), \
                        patch.object(update, "copy_atomic", side_effect=interrupt_copy), \
                        patch.object(update, "remove_stage"):
                    with self.assertRaises(KeyboardInterrupt):
                        update.prepare(self.root, "windows", "0.3", notify=lambda *a, **k: None)
                self.assertIsNone(update.transaction(self.root))
                self.assertTrue((self.root / update.STAGE / "preparing.json").is_file())
                self.assertEqual(before, self.snapshot())
                self.prepare()
                update.remove_stage(self.root)

    def test_interrupted_initial_marker_cleanup_is_bounded(self):
        stage = self.root / update.STAGE
        for temporary in (None, ".c2-update-abcd1234"):
            stage.mkdir()
            if temporary:
                (stage / temporary).write_bytes(b"incomplete marker")
            self.assertTrue(update.cleanup(self.root))
            self.assertFalse(stage.exists())
        stage.mkdir()
        (stage / "unrecognized.txt").write_bytes(b"keep")
        with self.assertRaisesRegex(ValueError, "Unrecognized"):
            update.cleanup(self.root)
        self.assertEqual((stage / "unrecognized.txt").read_bytes(), b"keep")

    def test_preparing_marker_does_not_hide_missing_worker_journal(self):
        stage = self.root / update.STAGE
        stage.mkdir()
        update.write(stage / "preparing.json", dict(schema=1, platform="windows", token="a" * 32))
        update.write(stage / "worker-ready.json", dict(pid=1234, token="a" * 32))
        with self.assertRaisesRegex(ValueError, "lacks its recovery journal"):
            update.cleanup(self.root)
        self.assertTrue((stage / "worker-ready.json").is_file())

    def test_interrupted_cleanup_keeps_ownership_record_until_last(self):
        for completed in (False, True):
            with self.subTest(completed=completed):
                self.prepare()
                stage = self.root / update.STAGE
                if completed:
                    update.recover(self.root)
                    update.retire(self.root)
                else:
                    (stage / "transaction.json").unlink()
                marker = stage / ("completed.json" if completed else "preparing.json")
                original = shutil.rmtree
                def interrupt(path, *args, **kwargs):
                    original(path, *args, **kwargs)
                    raise KeyboardInterrupt("power loss during cleanup")
                with patch.object(shutil, "rmtree", side_effect=interrupt):
                    with self.assertRaises(KeyboardInterrupt):
                        update.cleanup(self.root)
                self.assertTrue(marker.is_file())
                self.assertTrue(update.cleanup(self.root))
                self.assertFalse(stage.exists())

    def test_recovery_ignores_stale_apply_abort_while_waiting(self):
        _, before = self.prepare()
        update.write(self.root / update.STAGE / "abort.json", dict(cancelled=True))
        process = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(0.3)"],
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
        try:
            with update.parent_handles([process.pid]) as wait:
                with self.assertRaises(update.Cancelled):
                    wait(self.root)
                wait(self.root, abortable=False)
            self.assertTrue(update.recover(self.root))
            update.retire(self.root)
            self.assertEqual(before, self.snapshot())
            self.assertTrue(update.cleanup(self.root))
        finally:
            process.wait(timeout=5)

    def test_failed_handoff_cleans_prepared_transaction(self):
        before = self.snapshot()
        with patch.object(update, "platform", return_value="windows"), patch.object(update, "game_running", return_value=False), \
                patch.object(update, "launch_worker", side_effect=OSError("helper could not start")), patch.object(update, "emit"):
            result = update.main(["--root", str(self.root), "prepare", "--version", "0.3", "--launcher-pid", "1234"])
        self.assertEqual(result, 1)
        self.assertFalse((self.root / update.STAGE).exists())
        # Lock files are installer state; every original file still matches.
        for name, contents in before.items():
            self.assertEqual((self.root / name).read_bytes(), contents)

    def test_cleanup_defers_while_helper_is_alive(self):
        _, _ = self.prepare()
        update.apply(self.root)
        update.retire(self.root)
        update.write(self.root / update.STAGE / "worker-ready.json", dict(pid=1234))
        with patch.object(update, "process_running", return_value=True):
            self.assertFalse(update.cleanup(self.root))
        self.assertTrue((self.root / update.STAGE / "completed.json").exists())
        with patch.object(update, "process_running", return_value=False):
            self.assertTrue(update.cleanup(self.root))

    def test_low_disk_refused_before_any_replacement(self):
        _, before = self.prepare()
        with patch.object(shutil, "disk_usage", return_value=SimpleNamespace(free=1)):
            with self.assertRaisesRegex(ValueError, "disk space"):
                update.apply(self.root)
        self.assertEqual(self.snapshot(), before)

    def test_legacy_layout_rejected_without_creating_modern_state(self):
        shutil.rmtree(self.root / "launcher")
        (self.root / ".launcher").mkdir()
        with self.assertRaisesRegex(ValueError, "current launcher layout"):
            update.root_path(self.root)
        self.assertFalse((self.root / "launcher").exists())

    def test_second_install_or_update_cannot_lock(self):
        with update.installation_lock(self.root):
            with self.assertRaises(ValueError):
                with update.installation_lock(self.root):
                    self.fail("second installer acquired lock")

    def test_ready_handshake_requires_matching_pid_and_nonce(self):
        value, _ = self.prepare()
        ready = self.root / update.STAGE / "worker-ready.json"
        process = SimpleNamespace(pid=4321, poll=lambda: None)
        calls = []
        def spawn(*args, **kwargs):
            calls.append(kwargs)
            update.write(ready, dict(pid=4321, token=value["token"]))
            return process
        with patch.object(subprocess, "Popen", side_effect=spawn):
            self.assertEqual(update.launch_worker(self.root, 1234), 4321)
        self.assertEqual(calls[0]["stdout"], subprocess.DEVNULL)
        self.assertEqual(calls[0]["stderr"], subprocess.DEVNULL)
        self.assertTrue(calls[0]["close_fds"])
        with patch.object(subprocess, "Popen", return_value=process), patch.object(update.time, "monotonic", side_effect=[0, 11]):
            with self.assertRaisesRegex(ValueError, "did not become ready"):
                update.launch_worker(self.root, 1234)
        self.assertTrue((self.root / update.STAGE / "abort.json").exists())

    @unittest.skipUnless(sys.platform.startswith("linux"), "native POSIX permissions")
    def test_linux_executable_mode_survives_apply_and_recovery(self):
        self.prepare()
        stage = self.root / update.STAGE
        path = stage / "new/game/Condemned2.exe"
        path.chmod(0o755)
        value = update.transaction(self.root)
        value["files"]["game/Condemned2.exe"]["new_mode"] = 0o755
        update.write(stage / "transaction.json", value)
        update.apply(self.root)
        self.assertEqual((self.root / "game/Condemned2.exe").stat().st_mode & 0o777, 0o755)


if __name__ == "__main__":
    unittest.main(verbosity=2)
