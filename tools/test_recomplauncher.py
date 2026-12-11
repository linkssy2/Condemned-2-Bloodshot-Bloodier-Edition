"""Headless launcher contract; no game assets or network required."""
import contextlib
import importlib.util
import io
import json
import os
from pathlib import Path
import sys
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "launcher"))
import setup_backend as backend
import release_updates
import release_install
import release_download

class IntegrationTests(unittest.TestCase):
    def run_backend(self, action, service, *args):
        with patch.dict(os.environ, {}, clear=False), patch.object(backend, "Backend", return_value=service), contextlib.redirect_stdout(io.StringIO()) as output:
            code = backend.main([action, "--root", str(ROOT), "--recomplauncher", *args])
        return code, output.getvalue()

    def test_setup_reuses_verified_current_install(self):
        service = Mock()
        service.install_state.return_value = {"ready": True}
        code, output = self.run_backend("prepare", service)
        self.assertEqual(code, 0)
        self.assertIn("progress 1.000 Already built", output)
        service.prepare.assert_not_called()
        service.install_state.assert_called_once_with(deep=True)

    def test_explicit_inputs_are_validated_even_when_installed(self):
        service = Mock()
        service.prepare.return_value = {"ready": True, "message": "Complete"}
        code, output = self.run_backend("prepare", service, "--iso=path with spaces.iso", "--tu=title update")
        self.assertEqual(code, 0)
        service.prepare.assert_called_once_with(Path("path with spaces.iso"), Path("title update"))
        self.assertIn("progress 1.000 Complete", output)

    def test_launch_waits_and_reports_game_exit_code(self):
        service = Mock()
        service.launch.return_value = {"ready": True, "message": "Game ended", "exit_code": 7}
        code, _ = self.run_backend("launch", service)
        self.assertEqual(code, 7)
        service.launch.assert_called_once_with(False, wait=True)

    def test_failure_is_plain_text_and_nonzero(self):
        service = Mock()
        service.prepare.side_effect = backend.SetupError("Unsupported title update")
        code, output = self.run_backend("prepare", service, "--tu=wrong")
        self.assertEqual(code, 1)
        self.assertIn("Unsupported title update", output)
        self.assertNotIn('"event":', output)

    def test_backend_waits_outside_setup_lock(self):
        service = backend.Backend.__new__(backend.Backend)
        service.root = ROOT
        service.runtime_root = ROOT
        service.runtime_path = "Condemned2.exe"
        locked = []
        @contextlib.contextmanager
        def lock():
            locked.append(True)
            try: yield
            finally: locked.pop()
        service.lock = lock
        service.install_state = lambda **kw: {"ready": True, "message": "ready"}
        service.cancelled = lambda: None
        service.cleanup_message = lambda message: message
        process = Mock(pid=12)
        def wait():
            self.assertFalse(locked)
            return 9
        process.wait.side_effect = wait
        with patch.object(backend, "game_running", return_value=False), patch.object(backend.subprocess, "Popen", return_value=process) as launch:
            self.assertEqual(service.launch(wait=True)["exit_code"], 9)
            self.assertFalse(launch.call_args.kwargs["start_new_session"])
            self.assertEqual(launch.call_args.kwargs["stdout"], backend.subprocess.DEVNULL)

    def test_managed_updates_never_download(self):
        with patch.dict(os.environ, {"RECOMPLAUNCHER": "1"}):
            network = Mock(side_effect=AssertionError("Unexpected network"))
            result = release_updates.check_updates(open_url=network)
            self.assertFalse(result["available"])
            self.assertFalse(result["installable"])
            network.assert_not_called()
            with self.assertRaisesRegex(ValueError, "managed by RecompLauncher"):
                release_install.prepare(ROOT, "windows", "99.0")

    def test_platform_manifests(self):
        for linux, source in [(False, ROOT / "recomplauncher.json"), (True, ROOT / "launcher/linux/recomplauncher.json")]:
            m = json.loads(source.read_text())
            self.assertEqual([i["id"] for i in m["inputs"]], ["game", "update"])
            self.assertNotIn("--diagnostics", m["start"]["args"])
            self.assertIn("--iso={input:game}", m["prepare"]["args"])
            self.assertTrue(m["prepare"]["keeps_copy"])
            self.assertTrue(release_download.owned("recomplauncher.json", "linux" if linux else "windows"))
            self.assertEqual(m["saves"][0], "{install}/" + ("" if linux else "game/") + "hdd")

if __name__ == "__main__":
    unittest.main()
