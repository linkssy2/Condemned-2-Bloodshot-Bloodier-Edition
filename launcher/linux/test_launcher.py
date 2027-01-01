#!/usr/bin/env python3
"""Focused real-process and offscreen GTK checks; never starts the game."""
import base64
import hashlib
import io
import json
import os
from pathlib import Path
import queue
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

import launcher

NEXT_VERSION = str(int(launcher.VERSION.split(".")[0]) + 1) + ".0"
NEXT_URL = "https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/releases/v" + NEXT_VERSION
import bootstrap

PROJECT = Path(__file__).resolve().parents[2]
EVIDENCE = Path(os.environ.get("C2_LAUNCHER_TEST_EVIDENCE", PROJECT / "evidence/linux-native-114"))
EVIDENCE.mkdir(exist_ok=True)


@unittest.skipUnless(sys.platform.startswith("linux"), "Linux AppImage")
class InstallLocationTests(unittest.TestCase):
    def setUp(self):
        import appimage
        self.app = appimage
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.base = Path(scratch.name)
        env = patch.dict(os.environ, HOME=scratch.name, XDG_CONFIG_HOME=str(self.base / "config"),
                         XDG_DATA_HOME=str(self.base / "local"), RECOMPLAUNCHER_DATA="", RECOMPLAUNCHER="",
                         C2_DATA="", C2_APPIMAGE_LOCK="")
        env.start()
        self.addCleanup(env.stop)
        self.card = self.base / "Карта памяти"
        self.card.mkdir()
        self.target = self.card / appimage.TITLE

    def test_reuse_and_reset_leave_both_installations_intact(self):
        app = self.app
        self.assertEqual(app.saved_directory(), app.default_directory())
        self.assertEqual(app.destination(self.card), self.target)
        self.assertFalse(self.target.exists())
        app.remember(self.target)
        self.assertEqual(app.saved_directory(), self.target)
        self.assertEqual(app.destination(self.target), self.target)
        other = self.base / "Previous build"
        for name in ("assets", ".launcher", "hdd"):
            (other / name).mkdir(parents=True)
        (other / ".launcher/active.json").write_text('{"title_id":"534507EF"}')
        save = other / "hdd/checkpoint"
        save.write_bytes(b"save")
        self.assertEqual(app.destination(other), other)
        app.remember(other)
        self.assertEqual(app.saved_directory(), other)
        app.remember(app.default_directory())
        self.assertFalse(app.preference().exists())
        self.assertEqual(app.saved_directory(), app.default_directory())
        self.assertTrue(app.marker(self.target).is_file())
        self.assertEqual(save.read_bytes(), b"save")

    def test_unplug_replacement_and_reconnect(self):
        app = self.app
        app.remember(self.target)
        lock = app.lock_directory(self.target)
        self.addCleanup(os.close, lock)
        unplugged = self.card.rename(self.base / "absent")
        with self.assertRaisesRegex(ValueError, "Reconnect"):
            app.main(["--play"])
        self.assertFalse(self.card.exists())
        self.assertFalse(app.default_directory().exists())
        self.target.mkdir(parents=True)
        with self.assertRaises(ValueError):
            app.saved_directory()
        with patch.dict(os.environ, C2_APPIMAGE_LOCK=str(lock), C2_APPIMAGE_DATA=str(self.target)):
            with self.assertRaisesRegex(ValueError, "changed"):
                launcher.data_directory(app.ROOT)
        self.assertFalse(list(self.target.iterdir()))
        self.card.rename(self.base / "replacement")
        unplugged.rename(self.card)
        self.assertEqual(app.saved_directory(), self.target)
        with self.assertRaisesRegex(BlockingIOError, "already running"):
            app.remember(self.target)

    def test_unusable_storage_does_not_change_selection(self):
        app = self.app
        app.remember(self.target)
        previous = app.preference().read_bytes()
        other = self.base / "other"
        other.mkdir()
        with patch.object(app.shutil, "disk_usage") as usage:
            usage.return_value.free = 0
            with self.assertRaisesRegex(ValueError, "GiB"):
                app.remember(other)
        with patch.object(app.mmap, "mmap", side_effect=PermissionError):
            with self.assertRaisesRegex(ValueError, "noexec"):
                app.remember(other)
        self.assertFalse(list(other.iterdir()))
        redirected = self.base / "link"
        redirected.symlink_to(other, target_is_directory=True)
        for unsafe in (redirected, self.target / "launcher", app.ROOT, Path("relative")):
            with self.subTest(unsafe=unsafe), self.assertRaises(ValueError):
                app.destination(unsafe)
        self.assertEqual(app.preference().read_bytes(), previous)

    def test_default_and_other_titles_checked_before_switching(self):
        app = self.app
        app.remember(self.target)
        default = app.default_directory()
        default.mkdir(parents=True)
        lock = app.lock_directory(default)
        try:
            with self.assertRaises(BlockingIOError):
                app.remember(default)
        finally:
            os.close(lock)
        (default / "assets").write_text("file conflict")
        with self.assertRaisesRegex(ValueError, "assets"):
            app.remember(default)
        other = self.base / "different game"
        (other / "launcher").mkdir(parents=True)
        (other / "launcher/active.json").write_text('{"title_id":"00000000"}')
        with self.assertRaisesRegex(ValueError, "Condemned 2"):
            app.destination(other)
        self.assertEqual(app.saved_directory(), self.target)

    def test_mount_swapped_before_lock(self):
        app = self.app
        app.remember(self.target)
        acquire = app.lock_directory

        def swap(folder, **options):
            self.card.rename(self.base / "disconnected")
            self.target.mkdir(parents=True)
            return acquire(folder, **options)

        with patch.object(app, "lock_directory", swap), patch.object(app.os, "execv") as execute:
            with self.assertRaisesRegex(ValueError, "Reconnect"):
                app.main(["status"])
            execute.assert_not_called()
        self.assertFalse(list(self.target.iterdir()))

    def test_incomplete_install_defers_space_check_to_setup(self):
        app = self.app
        (self.target / "launcher").mkdir(parents=True)
        (self.target / "launcher/pending.json").write_text(json.dumps(
            dict(schema=1, game="assets/.installed/" + "a" * 32, phase="extracting")))
        with patch.object(app.shutil, "disk_usage") as usage:
            usage.return_value.free = 1024
            app.remember(self.target)
        self.assertEqual(app.saved_directory(), self.target)

    def test_explicit_and_managed_roots_ignore_saved_choice(self):
        app = self.app
        app.preference().parent.mkdir(parents=True)
        app.preference().write_text("invalid")
        direct, managed = self.base / "direct", self.base / "managed"
        for overrides, expected in ((dict(C2_DATA=str(direct)), direct),
                                    (dict(C2_DATA=str(direct), RECOMPLAUNCHER_DATA=str(managed)), managed)):
            with patch.dict(os.environ, overrides), patch.object(app.os, "execv") as run:
                app.main([])
                os.close(int(os.environ["C2_APPIMAGE_LOCK"]))
                self.assertEqual(os.environ["C2_APPIMAGE_DATA"], str(expected))
                self.assertEqual(run.call_args.args[0], app.ROOT / "BloodierEdition.sh")
        self.assertEqual(app.preference().read_text(), "invalid")


class WorkerTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="gtk-fixture-", dir=EVIDENCE)
        self.root = Path(self.temporary.name)
        (self.root / "payload").mkdir()

    def tearDown(self):
        self.temporary.cleanup()

    def worker(self, code, action="prepare", diagnostics=False):
        (self.root / "payload/setup_backend.py").write_text(code)
        worker = launcher.Worker(self.root, action, cancel_grace=.08, diagnostics=diagnostics)
        worker.thread.start()
        return worker

    def finish(self, worker, timeout=5):
        events = []
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                row = worker.events.get(timeout=.1)
            except queue.Empty:
                continue
            events.append(row)
            if row["event"] == "finished":
                worker.thread.join(1)
                self.assertFalse(worker.thread.is_alive())
                self.assertFalse(worker.cancel_file.exists())
                return row, events
        worker.cancel()
        self.fail("Owned fixture worker failed to finish")

    def test_progress_and_terminal_success(self):
        worker = self.worker('import json,sys\nprint(json.dumps(dict(event="progress",phase="shaders",progress=.42)))\nprint("fixture stderr",file=sys.stderr)\nprint(json.dumps(dict(event="result",ok=True,ready=True)))\n')
        final, events = self.finish(worker)
        self.assertEqual(final["exit_code"], 0)
        self.assertIsNone(final["error"])
        self.assertTrue(final["result"]["ready"])
        self.assertEqual(events[0]["progress"], .42)
        self.assertIn("fixture stderr", worker.log_path.read_text())

    def test_protocol_failures_keep_final_error(self):
        for output in ('not json', '[]', '{"event":"other"}', '{"event":"result","ok":true}\n{"event":"result","ok":true}', '{"event":"error","message":"failed"}\n{"event":"result","ok":true,"ready":true}'):
            with self.subTest(output=output):
                final, _ = self.finish(self.worker("print(" + repr(output) + ")"))
                self.assertIsNotNone(final["error"])

    def test_nonzero_exit_preserved(self):
        final, _ = self.finish(self.worker('print(\'{"event":"result","ok":true,"ready":true}\')\nraise SystemExit(7)'))
        self.assertEqual(final["exit_code"], 7)

    def test_language_actions_exclude_original_sources_and_diagnostics(self):
        for action in ("install-russian", "remove-russian"):
            worker = launcher.Worker(self.root, action, "old.iso", "title update", diagnostics=True)
            self.assertEqual(worker.command[5:], [action, "--cancel-file", str(worker.cancel_file)])
        path = self.root / "Русский язык.zip"
        worker = launcher.Worker(self.root, "install-russian", pack=path)
        self.assertEqual(worker.command[-1], "--pack=" + str(path))
        with self.assertRaises(ValueError):
            launcher.Worker(self.root, "remove-russian", pack=path)

    def test_diagnostics_flag_only_for_opted_in_launch(self):
        for action in ("status", "prepare", "check", "launch"):
            for enabled in (False, True):
                with self.subTest(action=action, diagnostics=enabled):
                    worker = launcher.Worker(self.root, action, diagnostics=enabled)
                    self.assertEqual("--diagnostics" in worker.command, action == "launch" and enabled)
                    self.assertFalse(worker.thread.is_alive())
        self.assertNotIn("--diagnostics", launcher.Worker(self.root, "launch").command)

    def test_routine_workers_save_logs_only_on_failure_or_diagnostic_launch(self):
        success = 'import sys\nprint("fixture stderr",file=sys.stderr)\nprint(\'{"event":"result","ok":true,"ready":true}\')'
        for action in ("status", "check", "launch"):
            worker = self.worker(success, action)
            final, _ = self.finish(worker)
            self.assertEqual(final["exit_code"], 0)
            self.assertFalse(worker.log_path.exists())
        diagnostic = self.worker(success, "launch", diagnostics=True)
        self.finish(diagnostic)
        self.assertIn("fixture stderr", diagnostic.log_path.read_text())
        for code in (success + "\nraise SystemExit(7)", "print('bad reply')", "print('{}')",
                     'print(\'{"event":"result","ok":false,"message":"failed"}\')'):
            failed = self.worker(code, "launch")
            self.finish(failed)
            self.assertIn("Action: launch", failed.log_path.read_text())

    def test_extracted_folder_uses_its_source_option(self):
        folder = self.root / "extracted game folder"
        folder.mkdir()
        worker = launcher.Worker(self.root, "prepare", folder, "title update")
        self.assertEqual(worker.command[worker.command.index("--game-folder") + 1], str(folder))
        self.assertEqual(worker.command[worker.command.index("--tu") + 1], "title update")
        self.assertNotIn("--iso", worker.command)
        iso = launcher.Worker(self.root, "prepare", "disc image.iso")
        self.assertEqual(iso.command[iso.command.index("--iso") + 1], "disc image.iso")
        self.assertNotIn("--game-folder", iso.command)

    def test_oversized_and_stderr_are_drained(self):
        final, _ = self.finish(self.worker('import sys\nprint("x"*150000)\nsys.stderr.write("e"*300000+"\\n")\nprint(\'{"event":"result","ok":true}\')'))
        self.assertIsNotNone(final["error"])
        self.assertEqual(final["exit_code"], 0)

    def test_missing_payload_and_redirected_working_directory(self):
        worker = launcher.Worker(self.root, "status")
        worker.thread.start()
        final, _ = self.finish(worker)
        self.assertIn("missing", final["error"])
        other = self.root / "other"
        other.mkdir()
        # Only this fresh fixture directory is removed/replaced.
        for path in (self.root / "launcher").iterdir():
            path.unlink()
        (self.root / "launcher").rmdir()
        (self.root / "launcher").symlink_to(other, target_is_directory=True)
        with self.assertRaises(ValueError):
            launcher.Worker(self.root, "status")

    def test_state_folder_name_and_legacy_conflicts(self):
        self.assertEqual(launcher.state_directory(self.root), self.root / "launcher")
        legacy = self.root / ".launcher"
        legacy.mkdir()
        self.assertEqual(launcher.private_directory(self.root), legacy)
        legacy.rename(self.root / "launcher")
        self.assertEqual(launcher.private_directory(self.root), self.root / "launcher")
        legacy.mkdir()
        with self.assertRaises(ValueError):
            launcher.private_directory(self.root)

    def test_appimage_uses_separate_writable_data_and_rejects_redirects(self):
        with tempfile.TemporaryDirectory(prefix="appimage data ") as tmp:
            data = Path(tmp)
            with patch.dict(os.environ, C2_APPIMAGE_DATA=str(data)):
                worker = launcher.Worker(self.root, "launch")
                self.assertEqual(worker.log_path.parent, data / "launcher")
                self.assertEqual(worker.backend, self.root / "payload/setup_backend.py")
                self.assertFalse((self.root / "launcher").exists())
                with self.assertRaises(ValueError):
                    launcher.Worker(self.root, "install_update", version=NEXT_VERSION)
                (data / "assets").symlink_to(self.root, target_is_directory=True)
                with self.assertRaises(ValueError):
                    launcher.data_directory(self.root)
            for location in ("relative", str(self.root), str(self.root / "lib"), str(self.root.parent)):
                with patch.dict(os.environ, C2_APPIMAGE_DATA=location), self.assertRaises(ValueError):
                    launcher.data_directory(self.root)

    def test_managed_backend_uses_local_state_and_private_environment(self):
        state = self.root / "recompdata/launcher"
        state.mkdir(parents=True)
        (state / "active.json").write_text("{}")
        code = """import json, os, sys
from pathlib import Path
root = Path(sys.argv[sys.argv.index("--root")+1])
data = root / "recompdata"
assert root == Path.cwd()
assert os.environ["RECOMPLAUNCHER"] == "1" and os.environ["RECOMPLAUNCHER_DATA"] == str(data)
assert Path(sys.argv[sys.argv.index("--cancel-file")+1]).parent == data / "launcher"
print(json.dumps(dict(event="result", ok=True, ready=True)))"""
        with patch.dict(os.environ, RECOMPLAUNCHER_DATA="ignored", RECOMPLAUNCHER="0"):
            for action in ("status", "launch", "install-russian", "remove-russian"):
                worker = self.worker(code, action)
                final, _ = self.finish(worker)
                self.assertEqual(final["exit_code"], 0, final)
                self.assertEqual(worker.log_path.parent, state)
                self.assertEqual(worker.log_path.exists(), action in ("install-russian", "remove-russian"))
            self.assertEqual(os.environ["RECOMPLAUNCHER_DATA"], "ignored")
            self.assertEqual(os.environ["RECOMPLAUNCHER"], "0")
        with self.assertRaises(ValueError):
            launcher.Worker(self.root, "install_update", version=NEXT_VERSION)
        self.assertFalse((self.root / "launcher").exists())
        for name in ("launcher", ".launcher"):
            standalone = self.root / name
            standalone.mkdir()
            (standalone / "active.json").write_text("{}")
            self.assertEqual(launcher.data_directory(self.root), self.root)
            (standalone / "active.json").unlink()
            standalone.rmdir()

    def test_managed_data_rejects_redirects(self):
        state = self.root / "recompdata/launcher"
        state.mkdir(parents=True)
        (state / "active.json").write_text("{}")
        for relative in ("recompdata", "recompdata/launcher", "recompdata/launcher/active.json",
                         "recompdata/launcher/russian", "recompdata/settings.toml", "recompdata/game"):
            path = self.root / relative
            backup = self.root / "real"
            if path.exists():
                path.rename(backup)
            path.symlink_to(backup)
            with self.assertRaises(ValueError):
                launcher.Worker(self.root, "status")
            path.unlink()
            if backup.exists():
                backup.rename(path)

    def test_cooperative_cancel_and_retry(self):
        worker = self.worker('import json,pathlib,sys,time\np=pathlib.Path(sys.argv[sys.argv.index("--cancel-file")+1])\nwhile not p.exists(): time.sleep(.005)\nprint(json.dumps(dict(event="result",ok=False,cancelled=True)))')
        worker.cancel()
        final, _ = self.finish(worker)
        self.assertTrue(final["requested_cancel"])
        self.assertTrue(final["result"]["cancelled"])
        retry, _ = self.finish(self.worker('print(\'{"event":"result","ok":true,"ready":true}\')'))
        self.assertTrue(retry["result"]["ready"])

    def test_unresponsive_owned_child_group_stops(self):
        worker = self.worker('import signal,subprocess,sys,time,pathlib\nsignal.signal(signal.SIGTERM,signal.SIG_IGN)\nc=subprocess.Popen([sys.executable,"-c","import signal,time;signal.signal(signal.SIGTERM,signal.SIG_IGN);time.sleep(60)"])\npathlib.Path("child.pid").write_text(str(c.pid))\nwhile True: time.sleep(.01)')
        deadline = time.monotonic()+2
        while not (self.root/"child.pid").exists() and time.monotonic()<deadline:
            time.sleep(.01)
        self.assertTrue((self.root/"child.pid").exists())
        child = int((self.root/"child.pid").read_text())
        worker.cancel()
        final, _ = self.finish(worker)
        self.assertEqual(final["exit_code"], -9)
        stat = Path("/proc")/str(child)/"stat"
        # Init may not have reaped the orphan yet, but it cannot keep running.
        self.assertTrue(not stat.exists() or stat.read_text().split()[2] == "Z")

    def test_fraction_and_bounded_lines(self):
        for value in (-1, 1.1, float("nan"), float("inf"), True, "0.5", None):
            self.assertIsNone(launcher.stage_fraction(value))
        for value in (0, .5, 1):
            self.assertEqual(launcher.stage_fraction(value), value)
        good, bad = [], []
        launcher.read_lines(io.BytesIO(b"x"*140000+b"\nnext\n"), good.append, lambda: bad.append(True))
        self.assertEqual(good, ["next"])
        self.assertEqual(len(bad), 1)

    def test_install_worker_uses_owned_helper_and_preserves_handoff(self):
        helper = self.root / "payload/release_install.py"
        helper.write_text('import json,sys\nassert sys.argv[sys.argv.index("--version")+1]=="0.3"\n'
                          'assert "--launcher-pid" in sys.argv and "--iso" not in sys.argv and "--tu" not in sys.argv\n'
                          'assert "--diagnostics" not in sys.argv\nprint(json.dumps(dict(event="result",ok=True,handoff=True)))')
        worker = launcher.Worker(self.root, "install_update", "private.iso", "private.tu", diagnostics=True, version="0.3")
        worker.thread.start()
        final, _ = self.finish(worker)
        self.assertEqual(final["exit_code"], 0)
        self.assertIsNone(final["error"])
        self.assertTrue(worker.handoff_ready)
        self.assertFalse(worker.cancel())
        self.assertFalse(worker.cancel_file.exists())
        for version in (None, "0.3 --root /", "../0.3", "0.03", "v0.3"):
            with self.assertRaises(ValueError):
                launcher.Worker(self.root, "install_update", version=version)

    def test_install_worker_cancel_before_handoff(self):
        (self.root / "payload/release_install.py").write_text(
            'import json,pathlib,sys,time\np=pathlib.Path(sys.argv[sys.argv.index("--cancel-file")+1])\n'
            'while not p.exists(): time.sleep(.005)\nprint(json.dumps(dict(event="result",ok=False,cancelled=True)))')
        worker = launcher.Worker(self.root, "install_update", version="0.3")
        worker.thread.start()
        self.assertTrue(worker.cancel())
        final, _ = self.finish(worker)
        self.assertTrue(final["result"]["cancelled"])
        self.assertFalse(worker.handoff_ready)


class UpdateTests(unittest.TestCase):
    def test_install_requires_matching_newer_version_and_explicit_asset_availability(self):
        result = dict(ok=True, available=True, installable=True, latest=NEXT_VERSION,
                      url=NEXT_URL)
        self.assertEqual(launcher.installable_version(result), NEXT_VERSION)
        github = "https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases/tag/v" + NEXT_VERSION
        self.assertEqual(launcher.installable_version(dict(result, url=github)), NEXT_VERSION)
        self.assertIsNone(launcher.installable_version(dict(result, url=github.replace("linkssy2", "wrong"))))
        for field, value in (("installable", False), ("installable", "true"), ("latest", "0.2"),
                             ("latest", "0.4"), ("latest", "0.03"), ("latest", None), ("available", False)):
            self.assertIsNone(launcher.installable_version(dict(result, **{field: value})))

    def test_checker_bounds_timeout_and_release_link(self):
        with tempfile.TemporaryDirectory(prefix="release-check-") as temporary:
            root = Path(temporary)
            (root / "payload").mkdir()
            checker = root / "payload/release_updates.py"
            url = "https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/releases/v0.2"
            checker.write_text("import json,sys\nassert sys.flags.isolated and sys.flags.no_site\nprint(json.dumps(" + repr(dict(ok=True, available=True, url=url)) + "))\n")
            self.assertEqual(launcher.check_release(root)["url"], url)
            for bad in (url.replace("gitlab.com/", "gitlab.com.evil/"), url+"?download=1", url+"/../../other", "file:///tmp/game", "https://gitlab.com/other/repo/releases/tag/v0.2"):
                checker.write_text("print(" + repr(json.dumps(dict(ok=True, available=True, url=bad))) + ")\n")
                self.assertFalse(launcher.check_release(root)["ok"])
            for text in ("print('x'*65537)", "print('[]')", "print('{}')", "print('{}'); raise SystemExit(3)", "import time;time.sleep(30)"):
                checker.write_text(text)
                start = time.monotonic()
                self.assertFalse(launcher.check_release(root, timeout=.15)["ok"])
                self.assertLess(time.monotonic()-start, 2)
            checker.unlink()
            self.assertFalse(launcher.check_release(root)["ok"])
            self.assertEqual(list(root.iterdir()), [root/"payload"])


class RecoveryTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="update recovery ", dir=EVIDENCE)
        self.root = Path(self.temporary.name)
        self.stage = self.root / "launcher/update"
        self.runner = self.stage / "runner"
        (self.runner / "python/bin").mkdir(parents=True)
        (self.runner / "python/lib").mkdir()
        (self.runner / "lib").mkdir()
        (self.stage / "transaction.json").write_text('{}')
        (self.runner / "release_install.py").write_text('# isolated recovery fixture')
        self.python = self.runner / "python/bin/python3"
        self.python.write_text('#!/bin/sh\nprintf "%s\\n" "$@" > "$(dirname "$0")/arguments"\n'
                               'printf "%s\\n" "$PYTHONHOME" "$LD_LIBRARY_PATH" "${PYTHONPATH-unset}" > "$(dirname "$0")/environment"\n')
        self.python.chmod(0o755)

    def tearDown(self):
        self.temporary.cleanup()

    def test_bootstrap_uses_isolated_runner_before_mutable_imports(self):
        with patch.object(bootstrap.os, "execve") as execute, patch.dict(os.environ, {"PYTHONPATH":"old", "LD_PRELOAD":"old"}):
            self.assertTrue(bootstrap.recover_pending(self.root))
        command, args, env = execute.call_args.args
        self.assertEqual(command, str(self.python))
        self.assertEqual(args[-2:], ["recover", "--restart"])
        self.assertEqual(env["PYTHONHOME"], str(self.runner / "python"))
        self.assertEqual(env["LD_LIBRARY_PATH"], str(self.runner / "lib") + ":" + str(self.runner / "python/lib"))
        self.assertNotIn("PYTHONPATH", env)
        self.assertNotIn("LD_PRELOAD", env)

    def test_shell_recovers_without_loading_mutable_python(self):
        entry = self.root / "BloodierEdition.sh"
        entry.write_bytes((PROJECT / "launcher/linux/BloodierEdition.sh").read_bytes())
        mutable = self.root / "payload/python/bin/python3"
        mutable.parent.mkdir(parents=True)
        mutable.write_text('#!/bin/sh\nexit 91\n')
        mutable.chmod(0o755)
        env = dict(os.environ, PYTHONPATH="old")
        result = subprocess.run(["/bin/sh", str(entry), "--complete-update"], env=env, capture_output=True, text=True, timeout=5)
        self.assertEqual(result.returncode, 0, result.stderr)
        arguments = (self.python.parent / "arguments").read_text().splitlines()
        self.assertEqual(arguments[-2:], ["recover", "--restart"])
        self.assertEqual(arguments[arguments.index("--root")+1], str(self.root))
        self.assertEqual((self.python.parent / "environment").read_text().splitlines(),
                         [str(self.runner / "python"), str(self.runner / "lib")+":"+str(self.runner / "python/lib"), "unset"])
        self.python.rename(self.python.with_name("saved-python"))
        missing = subprocess.run(["/bin/sh", str(entry)], capture_output=True, text=True, timeout=5)
        self.assertEqual(missing.returncode, 1)
        self.assertIn("recovery files are missing", missing.stderr)
        self.assertTrue((self.stage / "transaction.json").is_file())

    def test_redirected_helper_refused_and_completed_journal_does_not_loop(self):
        helper = self.runner / "release_install.py"
        helper.rename(helper.with_suffix(".saved"))
        helper.symlink_to(helper.with_suffix(".saved"))
        with self.assertRaisesRegex(RuntimeError, "redirected"):
            bootstrap.recover_pending(self.root)
        helper.unlink()
        (self.stage / "transaction.json").rename(self.stage / "completed.json")
        with patch.object(bootstrap.os, "execve") as execute:
            self.assertFalse(bootstrap.recover_pending(self.root))
            execute.assert_not_called()


class GtkTests(unittest.TestCase):
    def test_install_location_browse_cancel_and_confirm(self):
        import appimage
        gtk = self.ui.Gtk
        with tempfile.TemporaryDirectory(prefix="SD card ") as tmp, \
                patch.object(gtk, "FileChooserDialog") as browser, \
                patch.object(gtk.Dialog, "run") as respond, \
                patch.object(appimage, "remember") as remember, patch.object(appimage, "reopen") as reopen:
            browser.return_value.run.return_value = gtk.ResponseType.ACCEPT
            browser.return_value.get_filename.return_value = tmp
            respond.side_effect = [1, gtk.ResponseType.CANCEL]
            appimage.choose_location(gtk, None, self.ui.data, str)
            remember.assert_not_called()
            reopen.assert_not_called()
            self.assertEqual(browser.call_args.kwargs["action"], gtk.FileChooserAction.SELECT_FOLDER)
            respond.side_effect = [1, gtk.ResponseType.ACCEPT]
            appimage.choose_location(gtk, None, self.ui.data, str)
            remember.assert_called_once_with(Path(tmp) / appimage.TITLE)
            reopen.assert_called_once()

    def setUp(self):
        self.ui = launcher.Launcher(PROJECT, preview=True)
        self.ui.preview_state("ready")

    def tearDown(self):
        self.ui.window.destroy()
        self.assertTrue(self.ui.destroyed)
        self.assertFalse(self.ui.apply_layout(920, 650))
        while self.ui.Gtk.events_pending():
            self.ui.Gtk.main_iteration_do(False)

    def shot(self, name):
        path = EVIDENCE / name
        self.ui.snapshot(path)
        return hashlib.sha256(path.read_bytes()).hexdigest()

    def art_result(self):
        # No disc or captured game assets required.
        api = self.ui.Pixbuf
        result = {"stamp": "a" * 64}
        for name, size in launcher.TITLE_SIZES.items():
            bitmap = api.Pixbuf.new(api.Colorspace.RGB, True, 8, *size)
            bitmap.fill(0x311212ff if name == "background" else 0x812016ee)
            _, png = bitmap.save_to_bufferv("png", [], [])
            result[name] = base64.b64encode(png).decode()
        return result

    def finish_title(self):
        ui = self.ui
        deadline = time.monotonic() + 5
        while ui.title_loading and time.monotonic() < deadline:
            ui.Gtk.main_iteration_do(False)
            time.sleep(.005)
        self.assertFalse(ui.title_loading)

    def test_optional_title_art_poll_refresh_and_recovery(self):
        ui = self.ui
        ui.active = True
        title = self.art_result()
        with patch.object(launcher, "title_reader") as helper:
            read = helper.return_value
            read.side_effect = [title, None, {"stamp": "b"*64}, {**title, "rule": "invalid"},
                                title, OSError("device removed")]
            ui.poll_title(100)
            self.finish_title()
            self.assertTrue(ui.title)
            first = ui.title
            self.assertFalse(ui.cover.get_visible())
            self.assertTrue(ui.buttons["primary"].get_sensitive())
            self.assertFalse(ui.refresh_hint.get_visible())
            ui.poll_title(101)
            ui.active = False
            ui.poll_title(104)
            ui.busy, ui.active = True, True
            ui.poll_title(105)
            self.assertEqual(read.call_count, 1)
            ui.busy = False
            ui.poll_title(106)
            self.finish_title()
            read.assert_called_with(ui.data, None, title["stamp"])
            self.assertIs(ui.title, first)
            for n, native in enumerate((False, False, True, False)):
                ui.poll_title(110 + 4*n)
                self.finish_title()
                self.assertEqual(bool(ui.title), native)
                self.assertEqual(ui.cover.get_visible(), not native)
                self.assertEqual(ui.title_rule.get_visible(), native)
                self.assertTrue(ui.ready)
                self.assertIsNone(ui.error)

    def test_late_title_result_after_user_changed_source(self):
        ui = self.ui
        result = self.art_result()
        release = threading.Event()

        def slow(*_):
            release.wait(2)
            return result

        with patch.object(launcher, "title_reader") as helper, patch.object(ui.Gtk, "FileChooserDialog") as chooser:
            read = helper.return_value
            read.side_effect = slow
            ui.poll_title(100)
            self.assertTrue(ui.title_loading)
            dialog = chooser.return_value
            dialog.run.return_value = ui.Gtk.ResponseType.ACCEPT
            dialog.get_filename.return_value = "/media/test disc"
            ui.choose(True, folder=True)
            release.set()
            self.finish_title()
            self.assertIsNone(ui.title)
            ui.poll_title(100.1)
            self.finish_title()
            read.assert_called_with(ui.data, "/media/test disc", None)
            self.assertTrue(ui.title)

    def test_title_layout_focus_motion_and_high_contrast(self):
        ui = self.ui
        ui.set_title_art(launcher.title_images(ui.Pixbuf, self.art_result()))
        ui.window.set_default_size(920, 650)
        ui.window.set_size_request(920, 650)
        ui.window.resize(920, 650)
        ui.select("check_updates", reveal=True)
        self.shot("test-title-layout.png")
        self.assertTrue(ui.marker.get_visible() and ui.splatter.get_visible())
        self.assertEqual(ui.title_label.get_allocation().x, ui.button_rects["primary"][0])
        self.assertLess(ui.marker_y + 82, ui.footer.get_allocation().y)
        self.assertEqual(ui.marker_x, ui.button_rects["check_updates"][0]-68)
        ui.preview_motion = True
        ui.reduced.set_active(False)
        ui.start = time.monotonic()
        ui.tick()
        moving = ui.splatter.get_opacity()
        ui.start -= .38
        ui.tick()
        self.assertNotEqual(moving, ui.splatter.get_opacity())
        ui.reduced.set_active(True)
        ui.tick()
        fixed = ui.splatter.get_opacity()
        ui.start -= .6
        ui.tick()
        self.assertEqual(fixed, ui.splatter.get_opacity())
        with patch.object(ui.Gtk, "Settings") as settings:
            settings.get_property.return_value = "HighContrast"
            ui.theme_changed(settings)
            self.assertFalse(ui.decorations.get_visible())
            self.assertIsNone(ui.title)
            self.assertTrue(ui.buttons["primary"].get_sensitive())

    def test_managed_catalog_preferences_and_updates(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "fonts").symlink_to(PROJECT / "resources/fonts", target_is_directory=True)
            state = root / "recompdata/launcher"
            (state / "russian").mkdir(parents=True)
            (state / "active.json").write_text("{}")
            (state / "russian/active.json").write_text(json.dumps({"ui": {"Play": "Играть"}}))
            ui = launcher.Launcher(root, preview=True)
            try:
                ui.preview_state("ready")
                ui.tick()
                self.assertEqual(ui.buttons["primary"].get_child().get_text(), "Играть")
                self.assertTrue(ui.buttons["russian"].get_sensitive())
                self.assertFalse(ui.buttons["check_updates"].get_visible())
                self.assertNotIn("location", ui.buttons)
                with patch.object(ui, "run") as run:
                    ui.startup(True)
                    run.assert_called_once_with("status")
                with patch.object(ui, "preview", False):
                    ui.save_preference()
                    ui.check_updates()
                    self.assertIsNone(ui.update_check)
                self.assertTrue((state / "linux-ui.json").is_file())
                self.assertFalse((root / "launcher").exists())
            finally:
                ui.window.destroy()

    def test_standalone_appimage_install_location(self):
        self.assertNotIn("location", self.ui.buttons)
        with tempfile.TemporaryDirectory(prefix="Мои игры ") as tmp, \
                patch.dict(os.environ, C2_APPIMAGE_DATA=tmp, C2_DATA="", RECOMPLAUNCHER=""), \
                patch.object(launcher.ctypes.util, "find_library", return_value=None):
            for override in ({"RECOMPLAUNCHER": "1"}, {"C2_DATA": tmp}):
                with patch.dict(os.environ, override):
                    ui = launcher.Launcher(PROJECT, preview=True)
                    self.assertNotIn("location", ui.buttons)
                    ui.window.destroy()
            ui = launcher.Launcher(PROJECT, preview=True)
            try:
                button = ui.buttons["location"]
                path = button.get_parent().get_children()[1]
                self.assertEqual(path.get_text(), tmp)
                self.assertEqual(path.get_tooltip_text(), tmp)
                self.assertTrue(button.get_can_focus())
                for state in ("fresh", "ready"):
                    ui.preview_state(state)
                    ui.snapshot(EVIDENCE / ("location-" + state + ".png"))
                    self.assertTrue(button.get_mapped() and button.is_sensitive())
                    self.assertLess(button.translate_coordinates(ui.scroller, 0, 0)[1],
                                    ui.buttons["iso"].translate_coordinates(ui.scroller, 0, 0)[1])
                ui.localization.russian = {"Play": "Играть"}
                ui.localization.refresh(ui.window, ui.Gtk)
                self.assertEqual(button.get_child().get_text(), "Папка установки")

                def cancel(*args):
                    self.assertFalse(button.is_sensitive())
                    self.assertTrue(ui.busy)
                    ui.tick()
                    ui.check_updates()
                    ui.run("prepare")

                with patch("appimage.choose_location", side_effect=cancel, create=True) as choose, \
                        patch.object(ui, "poll_title") as poll, patch.object(ui, "preview", False):
                    button.emit("clicked")
                    choose.assert_called_once_with(ui.Gtk, ui.window, Path(tmp), ui.localization.text)
                    self.assertTrue(ui.ready and button.is_sensitive())
                    self.assertFalse(ui.busy or ui.worker or ui.update_check)
                    poll.assert_not_called()
                    for ui.busy, ui.update_check in ((True, None), (False, object())):
                        ui.refresh_controls()
                        self.assertFalse(button.is_sensitive())
                        button.emit("clicked")
                    choose.assert_called_once()
            finally:
                ui.window.destroy()

    def test_language_switch_updates_existing_controls(self):
        with tempfile.TemporaryDirectory() as folder:
            self.ui.localization.root=Path(folder)
            for language, play in [(5,"Jugar"),(4,"Jouer"),(6,"Gioca"),(1,"Play")]:
                Path(folder,"settings.toml").write_text(f"language = {language}\n")
                self.ui.localization.read_language()
                self.ui.localization.refresh(self.ui.window,self.ui.Gtk)
                self.assertEqual(self.ui.buttons["primary"].get_child().get_text(),play)
                self.assertEqual(self.ui.buttons["game_folder"].get_child().get_text(),self.ui.localization.text("Choose game folder"))
                self.assertTrue(self.ui.buttons["primary"].get_sensitive())
                self.shot(f"launcher-language-{language}.png")

    def test_layout_keyboard_and_error_recovery(self):
        ui = self.ui
        for width,height in ((920,650),(1280,800)):
            ui.window.set_default_size(width,height)
            ui.window.set_size_request(width,height)
            ui.window.resize(width,height)
            self.shot("launcher-%dx%d.png"%(width,height))
            self.assertEqual((ui.width,ui.height),(width,height))
            self.assertLessEqual(ui.footer.get_allocation().y+ui.footer.get_allocation().height,height)
            for name in ("primary","iso","game_folder","update","refresh","russian","folder","log","check_updates"):
                self.assertTrue(ui.buttons[name].get_can_focus())
                ui.buttons[name].grab_focus()
                self.assertIs(ui.window.get_focus(),ui.buttons[name])
        ui.preview_state("error")
        self.shot("launcher-native-missing.png")
        self.assertFalse(ui.ready)
        self.assertTrue(ui.error_box.get_visible())
        self.assertTrue(ui.error_label.get_mapped())
        self.assertGreater(ui.error_label.get_allocation().height, 20)
        self.assertEqual(ui.buttons["primary"].get_label(),"Try again")
        ui.event(dict(event="finished",exit_code=0,result=dict(ok=True,ready=False,message="Native runtime unavailable")))
        self.assertFalse(ui.ready)
        self.assertIsNone(ui.error)
        ui.event(dict(event="finished",exit_code=7,result=dict(ok=True,ready=True)))
        self.assertFalse(ui.ready)
        ui.event(dict(event="finished",exit_code=0,result=dict(ok=True,ready=True)))
        self.assertTrue(ui.ready)
        self.assertFalse(ui.error_box.get_visible())

    def test_initial_source_choices_visible_without_scrolling(self):
        ui = self.ui
        self.shot("launcher-initial-source-choices.png")
        self.assertEqual(ui.scroller.get_vadjustment().get_value(), 0)
        for name in ("iso", "game_folder"):
            button = ui.buttons[name]
            self.assertTrue(button.get_mapped())
            position = button.translate_coordinates(ui.scroller, 0, 0)
            self.assertGreaterEqual(position[1], 0)
            self.assertLessEqual(position[1]+button.get_allocation().height, ui.scroller.get_allocation().height)

    def test_updates_are_manual_async_and_preserve_preparation_state(self):
        ui = self.ui
        self.assertIsNone(ui.update_check)
        with tempfile.TemporaryDirectory(prefix="gtk-release-") as temporary:
            ui.root = Path(temporary)
            (ui.root/"payload").mkdir()
            checker = ui.root/"payload/release_updates.py"
            url = "https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/releases/v0.2"
            checker.write_text("import time; time.sleep(.15)\nprint(" + repr(json.dumps(dict(ok=True, available=True, url=url))) + ")\n")
            ui.preview_state("preparing")
            ui.check_updates()
            self.assertIsNone(ui.update_check)
            ui.preview_state("ready")
            state = ui.ready, ui.busy, ui.error, ui.worker
            ui.check_updates()
            running = ui.update_check
            ui.check_updates()
            self.assertIs(ui.update_check, running)
            self.assertFalse(ui.buttons["check_updates"].get_sensitive())
            self.assertFalse(ui.buttons["primary"].get_sensitive())
            deadline = time.monotonic()+3
            while ui.update_check and time.monotonic()<deadline:
                ui.tick()
                time.sleep(.01)
            self.assertIsNone(ui.update_check)
            self.assertEqual((ui.ready, ui.busy, ui.error, ui.worker), state)
            self.assertTrue(ui.buttons["release"].get_visible())
            self.assertTrue(ui.buttons["release"].get_can_focus())
            self.assertTrue(ui.buttons["check_updates"].get_sensitive())
            with patch.object(ui.Gtk, "show_uri_on_window") as opened:
                ui.open_release()
                self.assertEqual(opened.call_args.args[1], url)
                ui.release_url="https://example.com/download"
                ui.open_release()
                self.assertEqual(opened.call_count, 1)
            ui.finish_update_check(dict(ok=False, available=False))
            self.assertFalse(ui.buttons["release"].get_visible())
            self.assertIn("retry", ui.update_status.get_text())
            self.assertEqual((ui.ready, ui.busy, ui.error, ui.worker), state)
            ui.finish_update_check(dict(ok=True, available=False))
            self.assertIn("up to date", ui.update_status.get_text())
            self.shot("launcher-update-check.png")

    def test_update_actions_follow_refresh_in_scrolling_menu(self):
        ui = self.ui
        ui.reduced.set_active(True)
        for width, height in ((920, 650), (1120, 760)):
            ui.window.set_default_size(width, height)
            ui.window.set_size_request(width, height)
            ui.window.resize(width, height)
            for state in ("ready", "error"):
                ui.preview_state(state)
                ui.finish_update_check(dict(ok=True, available=True,
                    installable=True, latest=NEXT_VERSION,
                    url=NEXT_URL))
                for name in ("check_updates", "release", "install_update"):
                    button = ui.buttons[name]
                    self.assertIs(button.get_parent().get_parent(), ui.details)
                    button.grab_focus()
                    ui.select(name, reveal=True)
                    self.shot("launcher-update-%s-%s-%d.png" % (name, state, width))
                    self.assertEqual((ui.width, ui.height), (width, height))
                    self.assertIs(ui.window.get_focus(), button)
                    x, y, _, button_height = ui.button_rects[name]
                    self.assertGreater(y, ui.button_rects["refresh"][1])
                    self.assertEqual(ui.marker_x, ui.button_rects["primary"][0]-11)
                    self.assertEqual(ui.marker_y, y+(button_height-64)/2)
                    self.assertLess(y+button_height, ui.footer.get_allocation().y)
                    self.assertLess(x, width/2)
                    self.assertTrue(ui.marker.get_visible())
                ui.scroller.get_vadjustment().set_value(0)
                self.shot("launcher-update-clipped-%s-%d.png" % (state, width))
                _, y, _, button_height = ui.button_rects["release"]
                viewport_y = ui.scroller.translate_coordinates(ui.surface, 0, 0)[1]
                if y+button_height > viewport_y+ui.scroller.get_allocation().height:
                    self.assertFalse(ui.marker.get_visible())
                    self.assertEqual(ui.brushes["release"].get_opacity(), 0)
        self.assertIs(ui.update_status.get_parent(), ui.details)
        self.assertTrue(ui.update_status.get_line_wrap())

    def test_language_menu_and_recovery(self):
        ui = self.ui
        control = ui.buttons["russian"]
        ui.preview_state("fresh")
        self.assertFalse(control.get_sensitive())
        ui.preview_state("ready")
        self.assertTrue(control.get_sensitive())
        with patch.object(ui.Gtk.Menu, "popup_at_widget") as popup, patch.object(ui, "run") as run, patch.object(ui, "choose") as choose:
            control.clicked()
            popup.assert_called_once()
            download, local, remove = ui.pack_menu.get_children()
            download.activate()
            run.assert_called_once_with("install-russian")
            local.activate()
            choose.assert_called_once_with(False, pack=True)
            remove.activate()
            run.assert_called_with("remove-russian")
        with patch.object(launcher, "Worker") as factory, patch.object(ui, "preview", False):
            worker = factory.return_value
            worker.cancel_time, worker.handoff_ready = None, False
            for action, outcome in (("install-russian", dict(error="Network unavailable", exit_code=1)),
                                    ("install-russian", dict(result=dict(ok=True, ready=True), exit_code=0)),
                                    ("remove-russian", dict(requested_cancel=True, exit_code=2))):
                worker.action = action
                ui.run(action)
                self.assertFalse(control.get_sensitive())
                ui.event(dict(event="finished", **outcome))
                self.assertTrue(control.get_sensitive())
                self.assertEqual(ui.buttons["primary"].get_label(), "Play")

    def test_russian_catalog_changes_apply_without_restarting(self):
        ui = self.ui
        texts = {"Play": "Играть", "Ready to return.": "Можно возвращаться.",
                 "Download and install": "Скачать и установить", "Install from local ZIP…": "Установить из ZIP…",
                 "Remove": "Удалить", "Russian translation installed.": "Русский перевод установлен."}
        source = PROJECT / "localization/ru/ui.json"
        catalog = json.loads(source.read_bytes()) if source.is_file() else texts
        with tempfile.TemporaryDirectory() as tmp, patch.object(ui, "preview", False), patch.object(launcher, "Worker") as factory:
            ui.localization.root = Path(tmp)
            (Path(tmp) / "settings.toml").write_text("language = 1\n")
            marker = Path(tmp) / "launcher/russian/active.json"
            marker.parent.mkdir(parents=True)
            worker = factory.return_value
            worker.cancel_time, worker.handoff_ready = None, False
            for install in (True, False):
                worker.action = "install-russian" if install else "remove-russian"
                ui.run(worker.action)
                if install:
                    marker.write_text(json.dumps({"ui": catalog}), encoding="utf-8")
                else:
                    marker.unlink()
                message = "Russian translation installed." if install else "Russian translation removed."
                ui.event(dict(event="finished", exit_code=0, result=dict(ok=True, ready=True, message=message)))
                expected = texts if install else {}
                self.assertEqual(ui.heading.get_text(), expected.get("Ready to return.", "Ready to return."))
                self.assertEqual(ui.description.get_text(), expected.get(message, message))
                self.assertEqual(ui.buttons["primary"].get_child().get_text(), expected.get("Play", "Play"))
                with patch.object(ui.Gtk.Menu, "popup_at_widget"):
                    ui.buttons["russian"].clicked()
                    self.assertEqual([item.get_label() for item in ui.pack_menu.get_children()],
                                     [expected.get(label, label) for label in ("Download and install", "Install from local ZIP…", "Remove")])
                if install:
                    self.shot("launcher-russian.png")

    def begin_install(self):
        ui = self.ui
        ui.preview_state("ready")
        ui.finish_update_check(dict(ok=True, available=True, installable=True, latest=NEXT_VERSION,
            url=NEXT_URL))
        self.assertTrue(ui.buttons["install_update"].get_visible())
        ui.preview = False
        try:
            with patch.object(launcher, "Worker") as factory:
                worker = factory.return_value
                worker.action, worker.cancel_time, worker.handoff_ready = "install_update", None, False
                ui.run("install_update")
                self.assertEqual(factory.call_args.kwargs, dict(diagnostics=False, version=NEXT_VERSION))
                worker.thread.start.assert_called_once()
                ui.run("prepare")
                ui.run("install_update")
                ui.check_updates()
                self.assertEqual(factory.call_count, 1)
                self.assertIsNone(ui.update_check)
                self.assertFalse(ui.buttons["check_updates"].get_sensitive())
                self.assertFalse(ui.buttons["install_update"].get_sensitive())
                return worker
        finally:
            ui.preview = True

    def test_install_success_closes_only_after_verified_handoff(self):
        ui = self.ui
        worker = self.begin_install()
        worker.handoff_ready = True
        ui.refresh_controls()
        self.assertFalse(ui.buttons["cancel"].get_sensitive())
        self.assertTrue(ui.close())
        ui.event(dict(event="finished", exit_code=0, result=dict(ok=True, handoff=True)))
        self.assertTrue(ui.destroyed)
        worker.cancel.assert_not_called()

    def test_install_failure_cancel_and_missing_handoff_keep_existing_play_available(self):
        ui = self.ui
        for outcome in (dict(exit_code=1, result=dict(ok=False, message="Download failed")),
                        dict(exit_code=2, requested_cancel=True, result=dict(ok=False, cancelled=True)),
                        dict(exit_code=0, result=dict(ok=True, handoff=False)),
                        dict(exit_code=0, error="Invalid protocol", result=dict(ok=True, handoff=True))):
            self.begin_install()
            ui.event(dict(event="finished", **outcome))
            self.assertFalse(ui.destroyed)
            self.assertTrue(ui.ready)
            self.assertFalse(ui.busy)
            self.assertEqual(ui.buttons["primary"].get_label(), "Play")
            self.assertTrue(ui.buttons["install_update"].get_sensitive())
        ui.finish_update_check(dict(ok=True, available=True, installable=False,
            url=NEXT_URL))
        self.assertFalse(ui.buttons["install_update"].get_visible())
        self.assertTrue(ui.buttons["release"].get_visible())

    def test_complete_update_startup_selects_normal_preparation(self):
        with patch.object(launcher, "Launcher") as factory, patch.object(launcher, "recover_pending"):
            self.assertEqual(launcher.main(["--root", str(PROJECT), "--complete-update"]), 0)
            self.assertTrue(factory.call_args.kwargs["complete_update"])
            factory.return_value.Gtk.main.assert_called_once()
        with patch.object(self.ui, "run") as run:
            self.ui.startup(True)
            run.assert_called_once_with("prepare")

    def test_startup_surfaces_update_error_then_cleans_completed_stage(self):
        ui = self.ui
        with tempfile.TemporaryDirectory(prefix="completed-update-") as temporary:
            ui.root = Path(temporary)
            stage = ui.root / "launcher/update"
            stage.mkdir(parents=True)
            (stage / "completed.json").write_text('{}')
            (stage / "last-error.json").write_text(json.dumps(dict(message="Copy interrupted; previous files restored.")))
            with patch.object(ui, "run") as run:
                ui.startup()
                run.assert_called_once_with("update_cleanup")
            self.assertIn("previous files restored", ui.update_status.get_text())
            self.assertEqual(ui.after_update_cleanup, "status")
            self.assertTrue((stage / "completed.json").exists())

    def test_startup_delegates_interrupted_download_cleanup_to_owned_helper(self):
        ui = self.ui
        with tempfile.TemporaryDirectory(prefix="staged-download-") as temporary:
            ui.root = Path(temporary)
            stage = ui.root / "launcher/update"
            stage.mkdir(parents=True)
            (stage / "download.partial").write_bytes(b"incomplete isolated fixture")
            with patch.object(ui, "run") as run:
                ui.startup(True)
                run.assert_called_once_with("update_cleanup")
            self.assertEqual(ui.after_update_cleanup, "prepare")
            self.assertTrue((stage / "download.partial").exists())

    def test_animated_update_marker_stays_inside_scroller(self):
        ui = self.ui
        ui.window.set_default_size(920, 650)
        ui.window.set_size_request(920, 650)
        ui.window.resize(920, 650)
        ui.preview_motion = True
        ui.reduced.set_active(False)
        ui.preview_state("error")
        ui.buttons["check_updates"].grab_focus()
        ui.select("check_updates", reveal=True)
        self.shot("launcher-update-motion-scroll-initial.png")
        adjustment = ui.scroller.get_vadjustment()
        self.assertGreater(adjustment.get_upper(), adjustment.get_page_size())
        for value in (0, adjustment.get_upper(), 0, adjustment.get_upper()):
            adjustment.set_value(value)
            for _ in range(8):
                while ui.Gtk.events_pending():
                    ui.Gtk.main_iteration_do(False)
                ui.tick()
                if ui.marker.get_visible():
                    viewport_y = ui.scroller.translate_coordinates(ui.surface, 0, 0)[1]
                    self.assertGreaterEqual(ui.marker_y, viewport_y)
                    self.assertLessEqual(ui.marker_y+64, viewport_y+ui.scroller.get_allocation().height)
                time.sleep(.01)
        self.shot("launcher-update-motion-scroll-final.png")

    def test_diagnostic_run_is_default_off_and_launch_only(self):
        ui = self.ui
        self.assertFalse(ui.diagnostics.get_active())
        self.assertTrue(ui.diagnostics.get_can_focus())
        ui.diagnostics.grab_focus()
        self.assertIs(ui.window.get_focus(), ui.diagnostics)
        self.assertIn("for this launch", ui.diagnostics.get_tooltip_text())
        ui.preview = False
        try:
            with tempfile.TemporaryDirectory(prefix="gtk-diagnostics-") as temporary:
                ui.root = ui.data = Path(temporary)
                for enabled in (False, True):
                    ui.diagnostics.set_active(enabled)
                    for action in ("status", "prepare", "check", "launch"):
                        ui.busy = False
                        with patch.object(launcher, "Worker") as worker:
                            ui.run(action)
                            self.assertEqual(worker.call_args.kwargs["diagnostics"], enabled and action == "launch")
                            worker.return_value.thread.start.assert_called_once()
                            self.assertFalse(ui.diagnostics.get_sensitive())
                            self.assertEqual(ui.diagnostics.get_active(), enabled and action != "launch")
                        ui.worker = None
                ui.save_preference()
                saved = json.loads((ui.root/"launcher/linux-ui.json").read_text())
                self.assertEqual(set(saved), {"reduce_motion"})
        finally:
            ui.preview = True
            ui.worker = None
            ui.preview_state("ready")
        self.shot("launcher-diagnostic-run.png")

    def test_source_labels_keep_paths_internal(self):
        ui = self.ui
        for name, key in (("iso", "iso"), ("update", "tu")):
            path = "/portable/assets/a very long original file name." + name
            ui.event(dict(event="status", **{key: dict(path=path, valid=False, message="Choose a supported file")}))
            filename, detail = ui.source_rows[name]
            self.assertEqual(filename.get_text(), "File selected")
            self.assertIsNone(filename.get_tooltip_text())
            self.assertEqual(getattr(ui, name), path)
            self.assertEqual(detail.get_text(), "Choose a supported file")
            ui.event(dict(event="status", **{key: dict(path="", valid=False, message="Not found")}))
            self.assertEqual(filename.get_text(), "Not found")
        ui.event(dict(event="status", iso=dict(path="/private/extracted game", kind="folder", valid=True, message="Extracted game folder found.")))
        self.assertEqual(ui.source_rows["iso"][0].get_text(), "Folder selected")
        self.assertIsNone(ui.source_rows["iso"][0].get_tooltip_text())
        self.assertEqual(ui.iso, "/private/extracted game")

    def test_extracted_folder_picker_keeps_selection_on_cancel(self):
        ui = self.ui
        with patch.object(ui.Gtk, "FileChooserDialog") as factory, patch.object(ui, "run") as run:
            dialog = factory.return_value
            dialog.run.return_value = ui.Gtk.ResponseType.ACCEPT
            dialog.get_filename.return_value = "/private/extracted game"
            ui.buttons["game_folder"].emit("clicked")
            self.assertEqual(factory.call_args.kwargs["action"], ui.Gtk.FileChooserAction.SELECT_FOLDER)
            self.assertIs(factory.call_args.kwargs["parent"], ui.window)
            dialog.set_create_folders.assert_called_once_with(False)
            dialog.add_filter.assert_not_called()
            dialog.destroy.assert_called_once()
            self.assertEqual(ui.iso, "/private/extracted game")
            run.assert_called_once_with("status")
            self.assertFalse(ui.ready)
            run.reset_mock()
            dialog.run.return_value = ui.Gtk.ResponseType.CANCEL
            ui.choose(True, folder=True)
            self.assertEqual(ui.iso, "/private/extracted game")
            run.assert_not_called()
        ui.preview_state("preparing")
        self.assertFalse(ui.buttons["game_folder"].get_sensitive())
        with patch.object(ui.Gtk, "FileChooserDialog") as factory:
            ui.choose(True, folder=True)
            factory.assert_not_called()

    def test_progress_and_missing_result(self):
        ui = self.ui
        ui.preview_state("preparing")
        self.shot("launcher-preparing.png")
        self.assertEqual(ui.progress.get_fraction(),.42)
        self.assertTrue(ui.progress.get_mapped())
        self.assertTrue(ui.progress_text.get_mapped())
        self.assertFalse(ui.buttons["primary"].get_sensitive())
        self.assertTrue(ui.buttons["cancel"].get_visible())
        ui.event(dict(event="progress",progress=float("nan")))
        self.assertEqual(ui.progress.get_text(),"indeterminate")
        ui.event(dict(event="finished",exit_code=0,result=None))
        self.assertFalse(ui.ready)
        self.assertTrue(ui.error_box.get_visible())

    def test_actual_animation_and_reduced_motion(self):
        ui = self.ui
        ui.preview_motion = True
        ui.reduced.set_active(False)
        self.shot("launcher-motion-initial.png")
        marker_x = ui.marker_x
        ui.selection = "update"
        hashes = []
        for i in range(12):
            hashes.append(self.shot("launcher-motion-%02d.png"%i))
            self.assertEqual(ui.marker_x, marker_x)
        self.assertGreaterEqual(ui.scroller.get_allocation().x, marker_x + 64)
        self.assertGreater(len(set(hashes)), 6)
        ui.reduced.set_active(True)
        # GTK animates the checkbox itself before the reduced-motion state settles.
        for _ in range(4):
            self.shot("launcher-reduced-settle.png")
        a = self.shot("launcher-reduced-0.png")
        time.sleep(.1)
        b = self.shot("launcher-reduced-1.png")
        self.assertEqual(a,b)
        (EVIDENCE/"gtk-animation-proof.json").write_text(json.dumps(dict(animated_hashes=hashes,unique=len(set(hashes)),reduced_hashes=[a,b]),indent=2))


if __name__ == "__main__":
    unittest.main(verbosity=2)
