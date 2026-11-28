#!/usr/bin/env python3
"""Focused real-process and offscreen GTK checks; never starts the game."""
import hashlib
import io
import json
import os
from pathlib import Path
import queue
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

import launcher

PROJECT = Path(__file__).resolve().parents[2]
EVIDENCE = Path(os.environ.get("C2_LAUNCHER_TEST_EVIDENCE", PROJECT / "evidence/linux-native-114"))
EVIDENCE.mkdir(exist_ok=True)


class WorkerTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="gtk-fixture-", dir=EVIDENCE)
        self.root = Path(self.temporary.name)
        (self.root / "payload").mkdir()

    def tearDown(self):
        self.temporary.cleanup()

    def worker(self, code, action="prepare"):
        (self.root / "payload/setup_backend.py").write_text(code)
        worker = launcher.Worker(self.root, action, cancel_grace=.08)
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

    def test_diagnostics_flag_only_for_opted_in_launch(self):
        for action in ("status", "prepare", "check", "launch"):
            for enabled in (False, True):
                with self.subTest(action=action, diagnostics=enabled):
                    worker = launcher.Worker(self.root, action, diagnostics=enabled)
                    self.assertEqual("--diagnostics" in worker.command, action == "launch" and enabled)
                    self.assertFalse(worker.thread.is_alive())
        self.assertNotIn("--diagnostics", launcher.Worker(self.root, "launch").command)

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


class UpdateTests(unittest.TestCase):
    def test_checker_bounds_timeout_and_release_link(self):
        with tempfile.TemporaryDirectory(prefix="release-check-") as temporary:
            root = Path(temporary)
            (root / "payload").mkdir()
            checker = root / "payload/release_updates.py"
            url = "https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases/tag/v0.2"
            checker.write_text("import json,sys\nassert sys.flags.isolated and sys.flags.no_site\nprint(json.dumps(" + repr(dict(ok=True, available=True, url=url)) + "))\n")
            self.assertEqual(launcher.check_release(root)["url"], url)
            for bad in (url.replace("github.com/", "github.com.evil/"), url+"?download=1", url+"/../../other", "file:///tmp/game", "https://github.com/other/repo/releases/tag/v0.2"):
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


class GtkTests(unittest.TestCase):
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

    def test_layout_keyboard_and_error_recovery(self):
        ui = self.ui
        for width,height in ((920,650),(1280,800)):
            ui.window.set_default_size(width,height)
            ui.window.set_size_request(width,height)
            ui.window.resize(width,height)
            self.shot("launcher-%dx%d.png"%(width,height))
            self.assertEqual((ui.width,ui.height),(width,height))
            self.assertLessEqual(ui.footer.get_allocation().y+ui.footer.get_allocation().height,height)
            for name in ("primary","iso","update","refresh","folder","log","check_updates"):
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

    def test_updates_are_manual_async_and_independent_of_preparation(self):
        ui = self.ui
        self.assertIsNone(ui.update_check)
        with tempfile.TemporaryDirectory(prefix="gtk-release-") as temporary:
            ui.root = Path(temporary)
            (ui.root/"payload").mkdir()
            checker = ui.root/"payload/release_updates.py"
            url = "https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases/tag/v0.2"
            checker.write_text("import time; time.sleep(.15)\nprint(" + repr(json.dumps(dict(ok=True, available=True, url=url))) + ")\n")
            ui.preview_state("preparing")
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
                    url="https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases/tag/v0.2"))
                for name in ("check_updates", "release"):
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
                ui.root = Path(temporary)
                for enabled in (False, True):
                    ui.diagnostics.set_active(enabled)
                    for action in ("status", "prepare", "check", "launch"):
                        ui.busy = False
                        with patch.object(launcher, "Worker") as worker:
                            ui.run(action)
                            self.assertEqual(worker.call_args.kwargs["diagnostics"], enabled and action == "launch")
                            worker.return_value.thread.start.assert_called_once()
                            self.assertFalse(ui.diagnostics.get_sensitive())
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
        self.shot("launcher-reduced-settle.png")
        a = self.shot("launcher-reduced-0.png")
        time.sleep(.1)
        b = self.shot("launcher-reduced-1.png")
        self.assertEqual(a,b)
        (EVIDENCE/"gtk-animation-proof.json").write_text(json.dumps(dict(animated_hashes=hashes,unique=len(set(hashes)),reduced_hashes=[a,b]),indent=2))


if __name__ == "__main__":
    unittest.main(verbosity=2)
