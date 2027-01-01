"""Headless launcher contract; no game assets or network required."""
import contextlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "launcher"))
import setup_backend as backend
import release_updates
import release_install
import release_download

PROFILES = (ROOT / "recomplauncher.json", ROOT / "launcher/linux/recomplauncher.json")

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
        for flag, name in [("--iso", "path with spaces.iso"), ("--game", "game.iso"), ("--game", "disc folder")]:
            service = Mock()
            service.prepare.return_value = {"ready": True, "message": "Complete"}
            code, output = self.run_backend("prepare", service, f"{flag}={name}", "--tu=title update")
            self.assertEqual(code, 0)
            service.prepare.assert_called_once_with(Path(name), Path("title update"))
            self.assertIn("progress 1.000 Complete", output)

    def test_launch_waits_and_reports_game_exit_code(self):
        service = Mock()
        service.launch.return_value = {"ready": True, "message": "Game ended", "exit_code": 7}
        code, _ = self.run_backend("launch", service)
        self.assertEqual(code, 7)
        service.launch.assert_called_once_with(False, wait=True)

    def test_wrong_input_names_one_slot_and_keeps_cancellation_separate(self):
        service = Mock()
        for slot in ("game", "update"):
            service.prepare.side_effect = backend.WrongInput(slot, "Bad file\nChoose again")
            code, output = self.run_backend("prepare", service, "--game=disc.iso", "--tu=tu")
            self.assertEqual((code, output.splitlines()), (1, [f"wrong-input {slot} Bad file Choose again"]))
        service.prepare.side_effect = backend.Cancelled("Cancelled")
        code, output = self.run_backend("prepare", service, "--game=disc.iso")
        self.assertEqual(code, 2)
        self.assertNotIn("wrong-input", output)

    def test_failure_is_plain_text_and_nonzero(self):
        service = Mock()
        service.prepare.side_effect = backend.SetupError("Unsupported title update")
        code, output = self.run_backend("prepare", service, "--tu=wrong")
        self.assertEqual(code, 1)
        self.assertIn("Unsupported title update", output)
        self.assertNotIn('"event":', output)

    def test_backend_waits_outside_setup_lock(self):
        with patch.dict(os.environ, RECOMPLAUNCHER="1", RECOMPLAUNCHER_DATA=""):
            service = backend.Backend(ROOT)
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

    def test_managed_storage_inside_package(self):
        # RecompLauncher creates recompdata directly below the installation.
        with tempfile.TemporaryDirectory() as tmp:
            package = Path(tmp).resolve() / "Game installation"
            (package / "launcher").mkdir(parents=True)
            (package / "launcher/portable.json").write_text('{"schema":1,"layout":2}')
            data = package / "recompdata"
            data.mkdir()
            with patch.dict(os.environ, RECOMPLAUNCHER="1", RECOMPLAUNCHER_DATA=str(data)):
                service = backend.Backend(package)
                runtime = data if backend.LINUX else data / "game"
                self.assertEqual(service.package, package)
                self.assertEqual(service.state, data / "launcher")
                self.assertEqual(service.assets, data / "assets")
                self.assertEqual(service.runtime_root, runtime)
                self.assertEqual(service.runtime_environment()["C2_RUNTIME_DATA"], str(runtime))
                # ShaderPrep owns its temporary output. Redirecting its cache to the game
                # folder corrupts rollback and makes the helper report a missing cache.
                with patch.object(backend.subprocess, "Popen", side_effect=OSError("dry run")) as spawn:
                    for phase in ("shaders", "patching", "compiling"):
                        with self.assertRaisesRegex(OSError, "dry run"):
                            service.run_helper(["unused"], phase, data / "test.log")
                        env = spawn.call_args.kwargs["env"]
                        self.assertEqual(env.get("C2_RUNTIME_DATA"), str(runtime) if phase == "compiling" else None)
                for invalid in (package, package / "game", package / "support", package.parent, Path("relative")):
                    os.environ["RECOMPLAUNCHER_DATA"] = str(invalid)
                    with self.assertRaises(backend.SetupError):
                        backend.Backend(package)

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
        for source in PROFILES:
            linux = source.parent.name == "linux"
            data = "{data}/" if linux else "{data}/game/"
            m = json.loads(source.read_bytes())
            # Identical packages can be indexed under either release host.
            self.assertNotIn("repo", m)
            self.assertTrue(m["settings"])
            game, update = m["inputs"]
            self.assertEqual([i["id"] for i in m["inputs"]], ["game", "update"])
            self.assertEqual((game["role"], update["role"]), ("game", "update"))
            self.assertFalse(any(i.get("optional") or i.get("shared") for i in m["inputs"]))
            self.assertEqual(game["formats"], [{"type": "file", "extensions": ["iso"]}, {"type": "folder"}])
            self.assertEqual(game["check"]["ids"], ["534507EF"])
            self.assertEqual(game["dumps"][0]["crc32"], "9d5eadda")
            self.assertEqual(update["sha256"], backend.TU_SHA)
            program = ([f"Condemned2-BloodierEdition-{release_updates.VERSION}-Linux-x86_64.AppImage",
                        "linux/recomplauncher.sh"] if linux else ["support/payload/python/python.exe"])
            prefix = [] if linux else ["-B", "{install}/support/payload/setup_backend.py",
                                       "--root={install}", "--recomplauncher"]
            self.assertEqual(m["start"], dict(program=program, args=prefix + ["launch"], opens="game"))
            self.assertEqual(m["prepare"]["program"], program)
            self.assertEqual(m["prepare"]["args"], prefix + ["prepare", "--game={input:game}", "--tu={input:update}"])
            self.assertTrue(m["prepare"]["keeps_copy"])
            self.assertEqual(m["prepare"]["done"], ["{data}/launcher/active.json",
                             data + ("Condemned2.so" if linux else "Condemned2.dll"), data + "cache/shaders.bin"])
            self.assertEqual(m["folders"]["game"], [{"path": "{data}/assets/.installed"}])
            self.assertEqual(m["folders"]["logs"], [{"path": "{data}/launcher/logs"}])
            self.assertTrue(release_download.owned("recomplauncher.json", "linux" if linux else "windows"))
            # All save owners and history live under Content. Never sync hdd/rexliveless.
            self.assertEqual(m["saves"], [data + path for path in ("hdd/hdd/Content", "settings.toml",
                             "hdd/profile.bin", "hdd/achievements.bin", "hdd/stats.bin")])
            self.assertEqual(m["config"][0]["file"], [{"path": data + "settings.toml"}])

    def test_settings_match_across_platforms(self):
        windows, linux = (json.loads(path.read_bytes()) for path in PROFILES)
        self.assertEqual([s for s in windows["settings"] if s["id"] != "renderer"], linux["settings"])
        self.assertEqual(windows["looks"], {"graphics_key": "renderer", "in": "main"})
        self.assertEqual(linux["looks"], {"graphics": "vulkan"})
        for profile in (windows, linux):
            config, = profile["config"]
            self.assertEqual(config["format"], "toml")
            defaults = {}
            for row in profile["settings"]:
                with self.subTest(setting=row["id"]):
                    self.assertTrue(defaults.keys().isdisjoint(row["defaults"]))
                    defaults.update(row["defaults"])
                    if "slider" in row:
                        slider = row["slider"]
                        value = float(row["defaults"][slider["key"]])
                        self.assertTrue(slider["min"] <= value <= slider["max"])
                    else:
                        self.assertIn(row["defaults"], [c["set"] for c in row["choices"]])
                        for choice in row["choices"]:
                            self.assertEqual(choice["set"].keys(), row["defaults"].keys())
            self.assertLessEqual(config["new"].items(), defaults.items())
            self.assertEqual(defaults["view/skip_intro"], "false")
            self.assertEqual(defaults["pause_on_focus_loss"], "true")
            self.assertEqual(defaults["controller_prompts"], "0")
            self.assertEqual(defaults["flashlight_shadows"], "false")

if __name__ == "__main__":
    unittest.main()
