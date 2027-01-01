#!/usr/bin/env python3
"""Native GTK launcher. Installation and runtime eligibility belong to setup_backend.py."""
from __future__ import annotations

import argparse
import base64
import ctypes
import ctypes.util
import functools
import importlib.util
import json
import math
import os
from pathlib import Path
import queue
import re
import selectors
import signal
import subprocess
import sys
import threading
import time
import uuid
from bootstrap import appimage_directory, recover_pending, state_directory
from localization import Localization

PRODUCT = "Condemned 2 Bloodshot: Bloodier Edition"
VERSION = "0.5.3"
RELEASE_URL = re.compile(r"https://(?:gitlab\.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/releases|github\.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases/tag)/v[0-9]{1,6}(?:\.[0-9]{1,6}){1,2}\Z")
VERSION_NUMBER = re.compile(r"(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})(?:\.(0|[1-9][0-9]{0,5}))?\Z")
ART = ("cover-bloodier-title.png", "menu-background.png", "menu-brush.png", "menu-spiral.png")
TITLE_SIZES = {"background": (1280, 720), "marker": (128, 128), "brush": (256, 64),
               "splatter": (256, 128), "rule": (256, 32)}
RUSSIAN_ACTIONS = ("install-russian", "remove-russian")


@functools.lru_cache(maxsize=1)
def title_reader():
    # Load only our own code, never Python modules from a selected disc or data folder.
    base = Path(__file__).resolve().parents[1]
    script = (base if (base / "setup_backend.py").is_file() and not (base / "payload").is_dir()
              else base / "payload") / "title_art.py"
    spec = importlib.util.spec_from_file_location("title_art", script)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.refresh


def title_images(pixbuf, result):
    if set(result) == {"stamp"}:
        return None
    layers = {}
    for name, size in TITLE_SIZES.items():
        png = base64.b64decode(result[name], validate=True)
        if (png[:16] != b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR" or
                (int.from_bytes(png[16:20], "big"), int.from_bytes(png[20:24], "big")) != size):
            raise ValueError("Invalid title art")
        loader = pixbuf.PixbufLoader.new_with_type("png")
        loader.write(png)
        loader.close()
        layers[name] = loader.get_pixbuf()
    return layers


def installable_version(result):
    latest = result.get("latest")
    url = result.get("url")
    if (result.get("ok") is not True or result.get("available") is not True or
            result.get("installable") is not True or not isinstance(latest, str) or
            not VERSION_NUMBER.fullmatch(latest) or not isinstance(url, str) or not RELEASE_URL.fullmatch(url)):
        return None
    key = lambda value: tuple(int(x) for x in value.split(".")) + (0,) * (3 - len(value.split(".")))
    return latest if key(latest) > key(VERSION) and url.rsplit("/", 1)[-1].removeprefix("v") == latest else None


def data_directory(root):
    """Prefer an existing standalone installation. Only adopt local, unredirected managed data."""
    external = appimage_directory(root)
    if external:
        root = external

    def checked(name):
        path = root
        for part in ("", *name.split("/")):
            path = path / part
            if path.is_symlink():
                raise ValueError("The launcher's data is redirected. Use a regular portable folder.")
        return path

    if external:
        for name in ("assets", "settings.toml", "launcher/russian/active.json"):
            checked(name)
        return root
    if (checked("launcher/active.json").is_file() or checked(".launcher/active.json").is_file()
            or not checked("recompdata/launcher/active.json").is_file()):
        return root
    checked("recompdata/game/settings.toml")
    checked("recompdata/settings.toml")
    checked("recompdata/launcher/russian/active.json")
    return root / "recompdata"


def private_directory(root):
    folder = state_directory(root)
    folder.mkdir(exist_ok=True)
    return folder


def stage_fraction(value):
    return value if isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value) and 0 <= value <= 1 else None


def read_lines(stream, receive, malformed):
    """Bound each record while draining an oversized record through its newline."""
    while True:
        line = stream.readline(65538)
        if not line:
            return
        if len(line) > 65536:
            while line and not line.endswith(b"\n"):
                line = stream.readline(65538)
            malformed()
        else:
            receive(line.decode("utf-8", errors="replace").rstrip("\r\n"))


def check_release(root, timeout=12):
    """Read one bounded result from our bundled checker; never alter setup state."""
    process = None
    try:
        command = [sys.executable, "-I", "-S", "-B", str(Path(root) / "payload/release_updates.py")]
        process = subprocess.Popen(command, cwd=root, stdin=subprocess.DEVNULL,
                                   stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        output = bytearray()
        deadline = time.monotonic() + timeout
        with selectors.DefaultSelector() as selector:
            selector.register(process.stdout, selectors.EVENT_READ)
            while selector.get_map():
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError()
                for key, _ in selector.select(min(.1, remaining)):
                    chunk = os.read(key.fd, 8192)
                    if not chunk:
                        selector.unregister(key.fileobj)
                    elif len(output) + len(chunk) > 65536:
                        raise ValueError("Oversized update response")
                    else:
                        output.extend(chunk)
        if process.wait(timeout=max(.01, deadline-time.monotonic())) != 0:
            raise ValueError("Update check failed")
        result = json.loads(output)
        if not isinstance(result, dict) or type(result.get("ok")) is not bool or type(result.get("available")) is not bool:
            raise ValueError("Invalid update response")
        if result["ok"] and result["available"]:
            if not isinstance(result.get("url"), str) or not RELEASE_URL.fullmatch(result["url"]):
                raise ValueError("Invalid release link")
            if result.get("installable") is True and not installable_version(result):
                raise ValueError("Invalid installable version")
        return result
    except (OSError, ValueError, subprocess.SubprocessError):
        return dict(ok=False, available=False, message="Couldn't check for updates. Check your connection and try again.")
    finally:
        if process:
            if process.poll() is None:
                process.kill()
            process.wait()
            process.stdout.close()


class Worker:
    def __init__(self, root, action, iso=None, update=None, cancel_grace=5, diagnostics=False, version=None, pack=None):
        if action not in ("status", "prepare", "launch", "check", "install_update", "update_cleanup", *RUSSIAN_ACTIONS):
            raise ValueError("Unknown launcher action.")
        if pack is not None and action != "install-russian":
            raise ValueError("Unexpected language pack.")
        if action == "install_update" and (not isinstance(version, str) or not VERSION_NUMBER.fullmatch(version)):
            raise ValueError("Invalid update version.")
        self.root, self.action = Path(root), action
        self.data = data_directory(self.root)
        if self.data != self.root and action in ("install_update", "update_cleanup"):
            raise ValueError("Use RecompLauncher to manage updates.")
        self.events = queue.Queue(maxsize=128)
        folder = private_directory(self.data)
        token = uuid.uuid4().hex
        self.cancel_file = folder / ("cancel-" + token)
        self.log_path = folder / ("linux-launcher-" + token + ".log")
        self.backend = self.root / "payload" / ("release_install.py" if action in ("install_update", "update_cleanup") else "setup_backend.py")
        self.command = [sys.executable, "-B", str(self.backend), "--root", str(self.root),
                        "prepare" if action == "install_update" else "cleanup" if action == "update_cleanup" else action,
                        "--cancel-file", str(self.cancel_file)]
        if action == "install_update":
            self.command.extend(("--version", version, "--launcher-pid", str(os.getpid())))
        if action == "launch" and diagnostics:
            self.command.append("--diagnostics")
        if pack is not None:
            self.command.append(f"--pack={pack}")
        if action in ("status", "prepare", "launch", "check"):
            source_option = "--game-folder" if iso and Path(iso).is_dir() else "--iso"
            for key, value in ((source_option, iso), ("--tu", update)):
                if value:
                    self.command.extend((key, str(value)))
        self.handoff_ready = False
        self.cancel_time = None
        self.cancel_grace = cancel_grace
        self.process = None
        self.log_lock = threading.Lock()
        self.log_size = 0
        # Keep routine checks and Play off disk unless the worker fails.
        quiet = action in ("status", "check") or (action == "launch" and not diagnostics)
        self.pending_log = bytearray() if quiet else None
        self.thread = threading.Thread(target=self.run, daemon=True)

    def log(self, text):
        with self.log_lock:
            if self.log_size >= 4 * 1024 * 1024:
                return
            data = (text[:65536] + "\n").encode("utf-8", errors="replace")
            data = data[:4 * 1024 * 1024 - self.log_size]
            try:
                if self.pending_log is not None:
                    self.pending_log.extend(data)
                else:
                    with self.log_path.open("ab") as stream:
                        stream.write(data)
                self.log_size += len(data)
            except OSError:
                pass

    def cancel(self):
        if self.handoff_ready:
            return False
        if self.cancel_time is None:
            descriptor = os.open(self.cancel_file, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
            os.close(descriptor)
            self.cancel_time = time.monotonic()
        return True

    def run(self):
        result = None
        reported_error = False
        protocol_error = None
        exit_code = -1
        try:
            if not self.backend.is_file():
                raise ValueError("Some launcher files are missing. Extract the complete Linux package again.")
            if self.pending_log is None:
                with self.log_path.open("xb"):
                    pass
            self.log("Action: " + self.action)
            env = os.environ.copy()
            env.pop("C2_APPIMAGE_LOCK", None)
            if self.data != self.root:
                env.update(RECOMPLAUNCHER="1", RECOMPLAUNCHER_DATA=str(self.data))
            else:
                env.pop("RECOMPLAUNCHER_DATA", None)
            self.process = subprocess.Popen(self.command, cwd=self.root, env=env, stdin=subprocess.DEVNULL,
                                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, start_new_session=True)

            def malformed():
                nonlocal protocol_error
                protocol_error = "The preparation service returned an unreadable response. View the log, then retry."

            def receive(line):
                nonlocal result, reported_error
                self.log(line)
                if not line.strip():
                    return
                try:
                    row = json.loads(line)
                    if not isinstance(row, dict) or result is not None:
                        raise ValueError("Invalid event")
                    event = row.get("event")
                    if event == "result":
                        if reported_error and row.get("ok") is True:
                            raise ValueError("Success after error")
                        result = row
                        if self.action == "install_update" and row.get("ok") is True and row.get("handoff") is True:
                            self.handoff_ready = True
                    elif event not in ("status", "progress", "error", "log"):
                        raise ValueError("Unknown event")
                    if event == "error":
                        reported_error = True
                    self.events.put(row)
                except (ValueError, TypeError):
                    malformed()

            def drain(stream, receiver, invalid):
                try:
                    with stream:
                        read_lines(stream, receiver, invalid)
                except OSError as error:
                    self.log(str(error))
                    malformed()

            readers = [threading.Thread(target=drain, args=(self.process.stdout, receive, malformed), daemon=True),
                       threading.Thread(target=drain, args=(self.process.stderr, lambda line: self.log("stderr: " + line), malformed), daemon=True)]
            for reader in readers:
                reader.start()
            terminated = killed = False
            while self.process.poll() is None or any(reader.is_alive() for reader in readers):
                if self.cancel_time is not None and not self.handoff_ready:
                    elapsed = time.monotonic() - self.cancel_time
                    sig = signal.SIGKILL if elapsed >= self.cancel_grace + 2 else signal.SIGTERM if elapsed >= self.cancel_grace else None
                    if sig and not (killed if sig == signal.SIGKILL else terminated):
                        # This is the new session created above, never a discovered game/process.
                        try:
                            os.killpg(self.process.pid, sig)
                        except ProcessLookupError:
                            pass
                        if sig == signal.SIGKILL:
                            killed = True
                        else:
                            terminated = True
                time.sleep(.02)
            exit_code = self.process.wait()
            for reader in readers:
                reader.join()
            self.log("Exit code: " + str(exit_code))
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            protocol_error = str(error)
            self.log(protocol_error)
        finally:
            if self.pending_log is not None and (protocol_error or exit_code != 0 or not result or result.get("ok") is not True):
                try:
                    with self.log_path.open("xb") as stream:
                        stream.write(self.pending_log)
                except OSError:
                    pass
            try:
                self.cancel_file.unlink(missing_ok=True)
            except OSError:
                pass
            self.events.put(dict(event="finished", result=result, exit_code=exit_code, error=protocol_error,
                                 requested_cancel=self.cancel_time is not None))


def gtk_modules():
    try:
        import gi
        gi.require_version("Gtk", "3.0")
        gi.require_version("Gdk", "3.0")
        gi.require_version("PangoCairo", "1.0")
        from gi.repository import Gtk, Gdk, GdkPixbuf, GLib, Pango, PangoCairo
        return Gtk, Gdk, GdkPixbuf, GLib, Pango, PangoCairo
    except (ImportError, ValueError) as error:
        raise RuntimeError("The native launcher requires Python 3, PyGObject and GTK 3. On Ubuntu/Debian install python3-gi and gir1.2-gtk-3.0.") from error


def register_fonts(root, appimage, PangoCairo):
    fonts = root / "fonts"
    if not fonts.is_dir() and (root / "resources/fonts").is_dir():
        fonts = root / "resources/fonts"
    library = ctypes.util.find_library("fontconfig")
    if library:
        fontconfig = ctypes.CDLL(library)
        fontconfig.FcConfigAppFontAddFile.argtypes = (ctypes.c_void_p, ctypes.c_char_p)
        fontconfig.FcConfigAppFontAddFile.restype = ctypes.c_int
        names = ["MiramontePro.ttf", "MiramonteProBold.ttf"]
        if appimage:
            names.append("Roboto-Medium.ttf")  # Cyrillic, including the language chooser before installation.
        for font in names:
            if not fontconfig.FcConfigAppFontAddFile(None, os.fsencode(fonts / font)):
                raise RuntimeError("The bundled fonts are missing. Extract the complete package again.")
        PangoCairo.FontMap.get_default().changed()


class Launcher:
    def __init__(self, root, preview=False, complete_update=False):
        self.Gtk, self.Gdk, self.Pixbuf, self.GLib, self.Pango, PangoCairo = gtk_modules()
        Gtk, Gdk = self.Gtk, self.Gdk
        class FlexibleFixed(Gtk.Fixed):
            # Artwork follows allocation; old child requests must not prevent
            # shrinking the native window back to its declared minimum size.
            def do_get_preferred_width(self):
                return (0, 0)
            def do_get_preferred_height(self):
                return (0, 0)
        self.root, self.preview = Path(root), preview
        self.data = data_directory(self.root)
        self.appimage = bool(os.environ.get("C2_APPIMAGE_DATA"))
        self.managed = os.environ.get("RECOMPLAUNCHER") == "1" or (self.data != self.root and not self.appimage)
        self.localization = Localization(self.data)
        self.next_translation = 0
        self.ready = self.busy = self.closing = False
        self.destroyed = False
        self.error = self.worker = self.iso = self.update = None
        self.update_check = None
        self.update_results = queue.Queue(maxsize=1)
        self.release_url = None
        self.install_version = None
        self.previous_ready = False
        self.after_update_cleanup = None
        self.last_log = None
        self.width = self.height = 0
        self.selection = "primary"
        self.marker_x = self.marker_y = 0.0
        self.button_rects = {}
        self.brush_alpha = {}
        self.last_tick = time.monotonic()
        self.start = self.last_tick
        self.active = True
        self.preview_motion = False
        self.title = self.title_stamp = self.manual_source = None
        self.title_generation = self.next_title = 0
        self.title_loading = False
        self.valid_inputs = set()
        assets = Path(__file__).parent / "assets"
        if not assets.is_dir():
            assets = Path(__file__).parent.parent / "assets"
        self.art = {name: self.Pixbuf.Pixbuf.new_from_file(str(assets / name)) for name in ART}
        register_fonts(self.root, self.appimage, PangoCairo)

        self.window = Gtk.OffscreenWindow() if preview else Gtk.Window(title=PRODUCT)
        self.window.set_default_size(1120, 760)
        self.window.set_size_request(920, 650)
        if preview:
            self.window.set_size_request(1120, 760)
        self.window.connect("delete-event", self.close)
        self.window.connect("destroy", lambda *_: Gtk.main_quit() if Gtk.main_level() else None)
        self.window.connect("destroy", lambda *_: setattr(self, "destroyed", True))
        self.window.connect("notify::is-active", self.activation)
        css = Gtk.CssProvider()
        css.load_from_data(b"""
          .surface * { font-family: 'Miramonte Pro'; }
          .surface { background-color: #080605; color: #eee9df; }
          .surface label { color: #eee9df; font-size: 13px; }
          .surface button { background: transparent; background-image: none; border: 0; border-radius: 0;
                   box-shadow: none; text-shadow: none; color: #e5dcd0; padding: 4px 8px; font-size: 19px; }
          .surface button:hover { color: white; }
          .surface button:focus { outline: 1px solid #ead7b9; outline-offset: -3px; }
          .surface button:disabled { color: #74675e; }
          .surface button.primary { font-size: 36px; font-weight: bold; padding-left: 58px; }
          .surface button.menu-action { font-size: 25px; min-height: 36px; padding: 4px 0; }
          .surface button label { font-size: inherit; color: inherit; }
          .surface button.small { font-size: 14px; }
          .surface .muted { color: #bfb0a0; font-size: 13px; }
          .surface .detail { color: #a99a8a; font-size: 12px; }
          .surface .status { color: #c65b42; font-size: 14px; }
          .surface .heading { font-size: 16px; }
          .footer { background-color: rgba(0,0,0,0.86); }
          .shade { background-image: linear-gradient(to right, rgba(8,6,5,.80) 0%, rgba(8,6,5,.80) 30%, rgba(8,6,5,.54) 42%, rgba(8,6,5,.086) 56%, rgba(8,6,5,.086) 100%); }
          .lower-shade { background-image: linear-gradient(to bottom, rgba(0,0,0,.18) 0%, rgba(0,0,0,0) 55%, rgba(8,6,5,.90) 100%); }
          .light { background-image: linear-gradient(to right, transparent, #ffe8c7); }
          .error { background-color: rgba(42,13,9,.78); border-left: 2px solid #a63826; padding: 10px 12px; }
          .progress { border-left: 2px solid #9d3e2a; padding-left: 12px; }
          .surface progressbar trough { min-height: 3px; background: #45312a; border: 0; }
          .surface progressbar progress { min-height: 3px; background: #bc402d; border: 0; }
          .surface checkbutton { color: #b7ada1; font-size: 12px; }
          .surface scrollbar { background: transparent; } .surface scrollbar slider { background: #715348; min-width: 5px; }
          .game-menu .title { color: #e9e3de; font-size: 24px; text-shadow: 1px 2px 3px black; }
          .game-menu button.menu-action, .game-menu button.primary {
              font-size: 29px; min-height: 38px; padding: 2px 0; color: #bdb7b3;
              transition: none; font-weight: normal; text-shadow: 1px 2px 3px black; }
          .game-menu button.current { color: white; }
          .game-menu button:disabled { color: #8f8781; }
          .game-menu .rust { background-color: #6f291b; }
          .game-menu scrolledwindow, .game-menu viewport { background: transparent; }
          .game-menu .shade { background-image: linear-gradient(to right, rgba(0,0,0,.82) 0%, rgba(0,0,0,.67) 32%, transparent 61%); }
          .game-menu .lower-shade { background-image: none; }
          .game-menu .footer { background-color: rgba(0,0,0,.89); }
          .high-contrast label, .high-contrast button { color: white; }
          .high-contrast button:disabled { color: #aaa; }
          .high-contrast button.current { background-color: #fff; color: #000; }
          .high-contrast button.current label { color: #000; }
        """)
        Gtk.StyleContext.add_provider_for_screen(Gdk.Screen.get_default(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        self.surface = Gtk.Overlay()
        self.surface.get_style_context().add_class("surface")
        self.window.add(self.surface)
        self.background = Gtk.Layout()
        self.background.set_size(1, 1)
        self.surface.add(self.background)
        self.backdrop, self.cover = Gtk.Image(), Gtk.Image()
        self.background.put(self.backdrop, 0, 0)
        self.background.put(self.cover, 0, 0)
        for style in ("shade", "lower-shade", "light"):
            layer = Gtk.Box()
            layer.get_style_context().add_class(style)
            self.surface.add_overlay(layer)
            self.surface.set_overlay_pass_through(layer, True)
            if style == "light":
                self.light = layer
                layer.set_opacity(.04)
        self.decorations, self.controls = FlexibleFixed(), FlexibleFixed()
        self.surface.add_overlay(self.decorations)
        self.surface.set_overlay_pass_through(self.decorations, True)
        self.surface.add_overlay(self.controls)
        self.splatter = Gtk.Image()
        self.decorations.put(self.splatter, 0, 0)
        self.buttons, self.brushes = {}, {}
        for name, text in (("primary", "Prepare game"), ("location", "Install location"),
                           ("iso", "Choose ISO"), ("game_folder", "Choose game folder"), ("update", "Choose title update"),
                           ("refresh", "Refresh files"), ("cancel", "Cancel"), ("folder", "Open folder"), ("log", "View log"),
                           ("russian", "Russian / Русский"), ("check_updates", "Check for updates"),
                           ("release", "View release"), ("install_update", "Install update")):
            if name == "location" and (not self.appimage or self.managed or os.environ.get("C2_DATA")):
                continue
            button = Gtk.Button.new_with_label(text)
            button.get_child().set_xalign(0)
            button.set_property("xalign", 0)
            button.set_halign(Gtk.Align.FILL)
            button.get_style_context().add_class("primary" if name == "primary" else "small" if name in ("folder", "log") else "menu-action" if name != "cancel" else "cancel")
            button.connect("enter-notify-event", lambda widget, event, key=name: self.select(key))
            button.connect("focus-in-event", lambda widget, event, key=name: self.select(key, reveal=True))
            self.controls.put(button, 0, 0)
            self.buttons[name] = button
            brush = Gtk.Image()
            self.decorations.put(brush, 0, 0)
            self.brushes[name] = brush
            self.brush_alpha[name] = .85 if name == "primary" else 0.0
        self.buttons["primary"].get_style_context().add_class("current")
        self.buttons["primary"].set_can_default(True)
        self.window.set_default(self.buttons["primary"])
        self.buttons["primary"].connect("clicked", lambda *_: self.run("launch" if self.ready else "prepare"))
        self.buttons["refresh"].connect("clicked", lambda *_: self.run("status"))
        self.buttons["russian"].connect("clicked", self.russian_menu)
        self.buttons["iso"].connect("clicked", lambda *_: self.choose(True))
        self.buttons["game_folder"].connect("clicked", lambda *_: self.choose(True, folder=True))
        self.buttons["update"].connect("clicked", lambda *_: self.choose(False))
        self.buttons["cancel"].connect("clicked", lambda *_: self.cancel())
        self.buttons["folder"].connect("clicked", lambda *_: self.open_location(self.data))
        self.buttons["log"].connect("clicked", lambda *_: self.open_location(self.last_log or self.data))
        self.buttons["check_updates"].connect("clicked", lambda *_: self.check_updates())
        self.buttons["release"].connect("clicked", lambda *_: self.open_release())
        self.buttons["install_update"].connect("clicked", lambda *_: self.run("install_update"))
        self.marker = Gtk.Image()
        self.decorations.put(self.marker, 41, 158)

        def label(text="", style=None):
            widget = Gtk.Label(label=text)
            widget.set_xalign(0)
            widget.set_line_wrap(True)
            if style:
                widget.get_style_context().add_class(style)
            return widget

        self.hint = label("Prepared files stay in this portable folder.", "detail")
        self.controls.put(self.hint, 0, 0)
        self.title_label = label(PRODUCT, "title")
        self.controls.put(self.title_label, 0, 0)
        self.title_rule = Gtk.Box()
        self.title_rule.get_style_context().add_class("rust")
        self.decorations.put(self.title_rule, 0, 0)
        self.details = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        self.details.set_margin_bottom(16)
        self.scroller = Gtk.ScrolledWindow()
        self.scroller.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.scroller.add(self.details)
        self.controls.put(self.scroller, 0, 0)
        self.error_label = label("", "muted")
        self.error_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.error_box.get_style_context().add_class("error")
        self.error_box.pack_start(label("Unable to continue", "heading"), False, False, 0)
        self.error_box.pack_start(self.error_label, False, False, 0)
        self.details.pack_start(self.error_box, False, False, 0)
        self.progress_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        self.progress_box.get_style_context().add_class("progress")
        self.stage, self.progress_text = label("Checking files", "muted"), label("", "detail")
        self.progress = Gtk.ProgressBar()
        self.progress_box.pack_start(self.stage, False, False, 0)
        self.progress_box.pack_start(self.progress, False, False, 0)
        self.progress_box.pack_start(self.progress_text, False, False, 0)
        self.details.pack_start(self.progress_box, False, False, 0)
        if "location" in self.buttons:
            button = self.buttons["location"]
            button.connect("clicked", self.install_location)
            self.controls.remove(button)
            location = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=3)
            location.pack_start(button, False, False, 0)
            path = label(str(self.data), "muted")
            path.set_line_wrap(False)
            path.set_ellipsize(self.Pango.EllipsizeMode.MIDDLE)
            path.set_tooltip_text(str(self.data))
            location.pack_start(path, False, False, 0)
            self.details.pack_start(location, False, False, 0)
        self.source_rows = {}
        for name in ("iso", "update"):
            box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=3)
            # Keep chooser actions in the scrolling menu with their source status below.
            self.controls.remove(self.buttons[name])
            box.pack_start(self.buttons[name], False, False, 0)
            if name == "iso":
                self.controls.remove(self.buttons["game_folder"])
                box.pack_start(self.buttons["game_folder"], False, False, 0)
            filename, detail = label("Looking in assets…", "muted"), label("", "detail")
            filename.set_ellipsize(self.Pango.EllipsizeMode.END)
            filename.set_line_wrap(False)
            box.pack_start(filename, False, False, 0)
            box.pack_start(detail, False, False, 0)
            self.details.pack_start(box, False, False, 8)
            self.source_rows[name] = filename, detail
        self.refresh_row = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=3)
        self.controls.remove(self.buttons["refresh"])
        self.refresh_row.pack_start(self.buttons["refresh"], False, False, 0)
        self.refresh_hint = label("ISO, extracted game folder and update are found automatically in assets.", "detail")
        self.refresh_row.pack_start(self.refresh_hint, False, False, 0)
        self.details.pack_start(self.refresh_row, False, False, 0)
        for name in ("russian", "check_updates", "release", "install_update"):
            update_row = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
            self.controls.remove(self.buttons[name])
            update_row.pack_start(self.buttons[name], False, False, 0)
            self.details.pack_start(update_row, False, False, 0)
        self.update_status = label("", "detail")
        self.details.pack_start(self.update_status, False, False, 0)

        self.footer = Gtk.Box()
        self.footer.get_style_context().add_class("footer")
        self.controls.put(self.footer, 0, 0)
        self.footer_content = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=3)
        self.footer_content.set_margin_start(28)
        self.footer_content.set_margin_end(20)
        self.footer_content.set_margin_top(8)
        self.footer.add(self.footer_content)
        self.status = label("Checking", "status")
        self.heading = label("Return to the scene.", "heading")
        self.description = label("Checking the files beside your launcher…", "detail")
        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=18)
        row.pack_start(self.status, False, False, 0)
        captions = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        captions.pack_start(self.heading, False, False, 0)
        captions.pack_start(self.description, False, False, 0)
        row.pack_start(captions, True, True, 0)
        self.footer_content.pack_start(row, True, True, 0)
        self.footer_content.pack_start(label("Version " + VERSION + " · Experimental", "detail"), False, False, 0)
        lower = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        self.reduced = Gtk.CheckButton.new_with_label("Reduce motion")
        self.reduced.set_active(self.load_preference())
        self.reduced.connect("toggled", self.save_preference)
        lower.pack_start(self.reduced, True, True, 0)
        self.diagnostics = Gtk.CheckButton.new_with_label("Diagnostic run")
        self.diagnostics.set_tooltip_text("Record troubleshooting logs and enable frame captures for this launch.")
        lower.pack_start(self.diagnostics, False, False, 12)
        for name in ("folder", "log"):
            self.controls.remove(self.buttons[name])
            lower.pack_end(self.buttons[name], False, False, 0)
        self.footer_content.pack_end(lower, False, False, 0)
        self.footer_rule = Gtk.Image()
        self.decorations.put(self.footer_rule, 0, 0)
        self.surface.connect("size-allocate", self.layout)
        self.error_box.show_all()
        self.progress_box.show_all()
        for widget in (self.error_box, self.progress_box, self.buttons["cancel"], self.buttons["release"], self.buttons["install_update"],
                       self.title_label, self.title_rule, self.splatter):
            widget.set_no_show_all(True)
        self.window.show_all()
        settings = Gtk.Settings.get_default()
        handler = settings.connect("notify::gtk-theme-name", self.theme_changed)
        self.window.connect("destroy", lambda *_: settings.disconnect(handler))
        self.theme_changed(settings)
        self.refresh_controls()
        self.buttons["primary"].grab_focus()
        timer = self.GLib.timeout_add(16, self.tick)
        self.window.connect("destroy", lambda *_: self.GLib.source_remove(timer))
        if not preview:
            self.GLib.idle_add(lambda: self.startup(complete_update) or False)

    def activation(self, *_):
        self.active = self.window.is_active()
        if self.active:
            self.next_title = 0

    def theme_changed(self, settings, *_):
        self.high_contrast = "highcontrast" in settings.get_property("gtk-theme-name").lower().replace("-", "")
        style = self.surface.get_style_context()
        (style.add_class if self.high_contrast else style.remove_class)("high-contrast")
        self.background.set_visible(not self.high_contrast)
        self.decorations.set_visible(not self.high_contrast)
        if self.high_contrast:
            self.set_title_art(None)
        self.title_generation += 1
        self.title_stamp = None
        self.next_title = 0

    def poll_title(self, now):
        if (self.title_loading or self.high_contrast or self.closing or
                (self.next_title and (not self.active or self.busy or self.update_check or now < self.next_title))):
            return
        generation = self.title_generation
        root, source, previous = self.data, self.manual_source, self.title_stamp
        self.title_loading = True
        self.next_title = now + 3

        def read():
            stamp, layers = previous, None
            try:
                result = title_reader()(root, source, previous)
                if result is not None:
                    stamp = result["stamp"]
                    layers = title_images(self.Pixbuf, result)
            except Exception:
                # Artwork is optional. A damaged disc, decoder or helper must not stop setup.
                stamp = None
            self.GLib.idle_add(finish, stamp, layers)

        def finish(stamp, layers):
            self.title_loading = False
            if not self.destroyed and generation == self.title_generation and stamp != previous:
                self.title_stamp = stamp
                self.set_title_art(layers)
            return False

        threading.Thread(target=read, daemon=True).start()

    def set_title_art(self, layers):
        if self.title is layers:
            return
        self.title = layers
        native = bool(layers)
        style = self.surface.get_style_context()
        (style.add_class if native else style.remove_class)("game-menu")
        self.cover.set_visible(not native)
        self.title_label.set_visible(native)
        self.title_rule.set_visible(native)
        self.splatter.set_visible(False)
        self.footer_content.set_hexpand(native)
        self.details.set_spacing(2 if native else 12)
        for name in ("iso", "update"):
            box = self.source_rows[name][0].get_parent()
            self.details.child_set_property(box, "padding", 0 if native else 8)
        self.refresh_labels()
        self.button_rects.clear()
        if self.width:
            self.apply_layout(self.width, self.height, force=True)
            self.GLib.idle_add(self.initial_scroll)

    def refresh_labels(self):
        self.hint.set_text("Progress is reported by the current preparation stage." if self.title and self.busy else
                           "Launches your prepared copy." if self.title and self.ready else
                           "Prepared files stay in this portable folder.")
        for name, (filename, detail) in self.source_rows.items():
            compact = self.title and (self.ready or name in self.valid_inputs)
            filename.set_visible(not compact)
            detail.set_visible(not compact)
        self.refresh_hint.set_visible(not self.title)

    def place(self, widget, x, y, width, height):
        widget.set_size_request(max(1, int(width)), max(1, int(height)))
        self.controls.move(widget, int(x), int(y))

    def layout(self, _widget, allocation):
        if self.destroyed:
            return
        width, height = allocation.width, allocation.height
        if width < 100 or (width, height) == (self.width, self.height):
            return
        # GtkFixed ignores a child's resize request issued during allocation.
        # Apply once after that pass so all images and controls use the new size.
        self.GLib.idle_add(self.apply_layout, width, height)

    def apply_layout(self, width, height, force=False):
        if self.destroyed or not force and (width, height) == (self.width, self.height):
            return False
        initial = self.width == 0 and self.height == 0
        self.width, self.height = width, height
        interp = self.Pixbuf.InterpType.BILINEAR
        if self.title:
            art = self.title["background"]
            x, w = int(width * .097), max(430, int(width * .43))
            self.place(self.title_label, x, 34, width-2*x, 36)
            self.title_rule.set_size_request(width-2*x, 1)
            self.title_rule.set_opacity(.72)
            self.decorations.move(self.title_rule, x, 74)
            self.place(self.buttons["primary"], x, 97, w, 42)
            self.place(self.buttons["cancel"], x+w, 97, 130, 42)
            self.place(self.scroller, x, 141, w, height-141-174)
            self.place(self.hint, x, height-163, w, 34)
            self.splatter.set_from_pixbuf(self.title["splatter"].scale_simple(192, 84, interp))
            self.marker.set_from_pixbuf(self.title["marker"].scale_simple(82, 82, interp))
            self.footer_rule.set_from_pixbuf(self.title["brush"].new_subpixbuf(64, 0, 128, 64).scale_simple(width, 4, interp))
            self.decorations.move(self.footer_rule, 0, height-124)
            self.backdrop.set_from_pixbuf(self.fill(art, width, height))
        else:
            self.backdrop.set_from_pixbuf(self.art["menu-background.png"].flip(True).scale_simple(width, height, interp))
            cover_width = int(width * .6)
            self.cover.set_from_pixbuf(self.fill(self.art["cover-bloodier-title.png"], cover_width, height))
            self.background.move(self.cover, width-cover_width, 0)
            self.cover.set_opacity(.9)
            left = int((width-52)*.42-22)
            self.place(self.buttons["primary"], 52, 154, left, 74)
            self.place(self.hint, 110, 228, left-58, 30)
            self.place(self.buttons["cancel"], 52+left-100, 228, 100, 30)
            self.place(self.scroller, 110, 267, left-58, height-267-134)
            self.marker.set_from_pixbuf(self.art["menu-spiral.png"].scale_simple(64, 64, interp))
            self.footer_rule.set_from_pixbuf(self.art["menu-brush.png"].scale_simple(width, 3, interp))
            self.decorations.move(self.footer_rule, 0, height-120)
        self.place(self.footer, 0, height-120, width, 120)
        if initial:
            # GTK may retain the scroll offset of initially hidden error or progress panels.
            self.GLib.idle_add(self.initial_scroll)

    def fill(self, art, width, height):
        scale = max(width/art.get_width(), height/art.get_height())
        interp = self.Pixbuf.InterpType.BILINEAR
        scaled = art.scale_simple(math.ceil(art.get_width()*scale), math.ceil(art.get_height()*scale), interp)
        return scaled.new_subpixbuf((scaled.get_width()-width)//2, (scaled.get_height()-height)//2, width, height)

    def initial_scroll(self):
        if not self.destroyed:
            if self.selection == "primary":
                self.scroller.get_vadjustment().set_value(0)
            else:
                self.reveal_selection(self.selection)
        return False

    def select(self, name, reveal=False):
        self.buttons[self.selection].get_style_context().remove_class("current")
        self.selection = name
        self.buttons[name].get_style_context().add_class("current")
        if reveal:
            self.GLib.idle_add(self.reveal_selection, name)
        return False

    def reveal_selection(self, name):
        if self.destroyed or name != self.selection:
            return False
        button = self.buttons[name]
        if button.get_ancestor(self.Gtk.ScrolledWindow) is self.scroller and button.get_mapped():
            position = button.translate_coordinates(self.details, 0, 0)
            if position is not None:
                top = position[1]
                self.scroller.get_vadjustment().clamp_page(top-16, top+button.get_allocation().height+16)
        return False

    def tick(self):
        if self.destroyed:
            return False
        if not self.window.get_sensitive():
            return True
        now = time.monotonic()
        if not self.preview:
            self.poll_title(now)
        if now >= self.next_translation:
            self.localization.read_language()
            self.localization.refresh(self.window, self.Gtk)
            self.next_translation = now + .25
        now = time.monotonic()
        dt = min(.1, now-self.last_tick)
        self.last_tick = now
        motion = (self.preview_motion if self.preview else self.active) and not self.reduced.get_active() and not self.high_contrast
        glow = .045 + .03*math.sin((now-self.start)*math.pi/12) if motion else .04
        self.light.set_opacity(0 if self.title or self.high_contrast else glow)
        marker_row = "primary" if self.selection in ("folder", "log") else self.selection
        marker_geometry_changed = False
        visible_rows = set()
        for name, button in self.buttons.items():
            if not button.get_visible() or not button.get_mapped():
                self.brushes[name].set_opacity(0)
                continue
            position = button.translate_coordinates(self.surface, 0, 0)
            if position is None:
                continue
            x, y = position
            allocation = button.get_allocation()
            rect = (x, y, allocation.width, allocation.height)
            if self.button_rects.get(name) != rect:
                if name == marker_row:
                    marker_geometry_changed = True
                self.button_rects[name] = rect
                if self.title:
                    self.brushes[name].set_from_pixbuf(self.title["rule"].scale_simple(min(286, allocation.width), 18, self.Pixbuf.InterpType.BILINEAR))
                    self.decorations.move(self.brushes[name], x, y+allocation.height-12)
                else:
                    self.brushes[name].set_from_pixbuf(self.art["menu-brush.png"].scale_simple(max(1, allocation.width), max(1, allocation.height), self.Pixbuf.InterpType.BILINEAR))
                    self.decorations.move(self.brushes[name], x, y)
            # Decorations live outside the scroller; do not paint a clipped row over the footer.
            if button.get_ancestor(self.Gtk.ScrolledWindow) is self.scroller:
                viewport_y = self.scroller.translate_coordinates(self.surface, 0, 0)[1]
                if y < viewport_y or y+allocation.height > viewport_y+self.scroller.get_allocation().height:
                    self.brushes[name].set_opacity(0)
                    continue
            visible_rows.add(name)
            target = .85 if name == self.selection else .18 if self.title else 0
            alpha = self.brush_alpha[name]
            self.brush_alpha[name] = min(target, alpha+dt*3) if target>alpha else max(target, alpha-dt*3) if motion else target
            if not motion:
                self.brush_alpha[name] = target
            self.brushes[name].set_opacity(self.brush_alpha[name] * (1 if button.get_sensitive() else .4))
        if self.title:
            marker_row = self.selection
            self.splatter.set_visible(marker_row in visible_rows and marker_row not in ("folder", "log")
                                      and self.buttons[marker_row].get_sensitive())
        rect = self.button_rects.get(marker_row)
        self.marker.set_visible(marker_row in visible_rows)
        if rect and self.title:
            x, y, width, height = rect
            self.marker.set_visible(self.splatter.get_visible())
            self.marker_x, self.marker_y = x-68, y+(height-82)//2
            self.decorations.move(self.marker, self.marker_x, self.marker_y)
            self.decorations.move(self.splatter, x-17, y+(height-84)//2)
            self.splatter.set_opacity(.90+.08*math.sin((now-self.start)*4) if motion else .90)
        elif rect:
            x, y, width, height = rect
            primary_x = self.button_rects["primary"][0]
            target_x, target_y = primary_x-11, y+(height-64)/2
            factor = 1-math.exp(-13*dt) if motion and not marker_geometry_changed else 1
            self.marker_x = target_x
            self.marker_y += (target_y-self.marker_y)*factor
            if self.buttons[marker_row].get_ancestor(self.Gtk.ScrolledWindow) is self.scroller:
                viewport_y = self.scroller.translate_coordinates(self.surface, 0, 0)[1]
                self.marker.set_visible(marker_row in visible_rows and self.marker_y >= viewport_y and
                                        self.marker_y+64 <= viewport_y+self.scroller.get_allocation().height)
            self.decorations.move(self.marker, int(self.marker_x), int(self.marker_y))
        if self.busy and self.progress.get_fraction() == 0 and self.progress.get_text() == "indeterminate":
            self.progress.pulse()
        worker = self.worker
        if worker:
            for _ in range(20):
                try:
                    event = worker.events.get_nowait()
                except queue.Empty:
                    break
                self.event(event)
                if self.worker is not worker:
                    break
        try:
            self.finish_update_check(self.update_results.get_nowait())
        except queue.Empty:
            pass
        return True

    def check_updates(self):
        if self.managed or self.update_check or self.busy:
            return
        self.release_url = None
        self.install_version = None
        self.buttons["release"].hide()
        self.buttons["install_update"].hide()
        self.update_status.set_text("Checking for updates…")
        self.update_check = threading.Thread(target=lambda: self.update_results.put(check_release(self.root)), daemon=True)
        self.refresh_controls()
        self.update_check.start()

    def startup(self, complete_update=False):
        if self.managed or self.appimage:
            self.run("status")
            return
        action = "prepare" if complete_update else "status"
        stage = self.root / "launcher/update"
        try:
            if any(path.is_symlink() for path in (self.root / "launcher", stage)):
                raise ValueError("Update recovery files are redirected. Restore the complete package before continuing.")
            error = stage / "last-error.json"
            if error.exists() or error.is_symlink():
                if error.is_symlink() or not error.is_file() or error.stat().st_size > 65536:
                    raise ValueError("The previous update needs attention. Keep its recovery files and view the log.")
                value = json.loads(error.read_text())
                if not isinstance(value, dict) or not isinstance(value.get("message"), str):
                    raise ValueError("The previous update returned an unreadable error.")
                self.update_status.set_text("Previous update: " + value["message"][:4096])
            completed = stage / "completed.json"
            if completed.exists() or completed.is_symlink():
                if completed.is_symlink() or not completed.is_file():
                    raise ValueError("Update recovery files are redirected. Restore the complete package before continuing.")
            if stage.exists():
                if not stage.is_dir():
                    raise ValueError("Update recovery files are not a folder. Restore the complete package before continuing.")
                self.after_update_cleanup = action
                self.run("update_cleanup")
                return
        except (OSError, ValueError) as error:
            self.update_status.set_text(str(error))
        self.run(action)

    def finish_update_check(self, result):
        if self.managed:
            return
        self.update_check = None
        self.install_version = None if self.appimage else installable_version(result)
        self.buttons["install_update"].set_visible(self.install_version is not None)
        self.release_url = result.get("url") if result.get("ok") and result.get("available") else None
        if self.release_url and RELEASE_URL.fullmatch(self.release_url):
            self.update_status.set_text(result.get("message") or "A new version is available.")
            self.buttons["release"].show()
        else:
            self.release_url = None
            self.buttons["release"].hide()
            self.update_status.set_text(result.get("message") or ("You're up to date." if result.get("ok") else "Check unavailable. Please retry."))
        self.refresh_controls()

    def open_release(self):
        if not self.release_url or not RELEASE_URL.fullmatch(self.release_url):
            return
        try:
            self.Gtk.show_uri_on_window(self.window, self.release_url, self.Gdk.CURRENT_TIME)
        except self.GLib.Error:
            self.update_status.set_text("Couldn't open your browser. Please try again.")

    def load_preference(self):
        if self.preview:
            return True
        settings = self.Gtk.Settings.get_default()
        if settings and not settings.get_property("gtk-enable-animations"):
            return True
        try:
            folder = state_directory(self.data)
            path = folder/"linux-ui.json"
            if not folder.is_symlink() and not path.is_symlink() and path.stat().st_size <= 4096:
                data = json.loads(path.read_text())
                return isinstance(data, dict) and data.get("reduce_motion") is True
        except (OSError, ValueError):
            pass
        return False

    def save_preference(self, *_):
        if self.preview:
            return
        temporary = None
        try:
            if data_directory(self.root) != self.data:
                return
            folder = private_directory(self.data)
            target = folder/"linux-ui.json"
            if target.is_symlink():
                return
            temporary = folder/("linux-ui-"+uuid.uuid4().hex)
            with temporary.open("x") as stream:
                json.dump(dict(reduce_motion=self.reduced.get_active()), stream)
            os.replace(temporary, target)
        except (OSError, ValueError):
            pass
        finally:
            if temporary:
                try:
                    temporary.unlink(missing_ok=True)
                except OSError:
                    pass

    def refresh_controls(self):
        for name in ("primary", "iso", "game_folder", "update", "refresh"):
            self.buttons[name].set_sensitive(not self.busy and self.update_check is None)
        if "location" in self.buttons:
            self.buttons["location"].set_sensitive(not self.busy and self.update_check is None)
        self.buttons["russian"].set_sensitive(self.ready and not self.busy and self.update_check is None)
        self.buttons["check_updates"].set_visible(not self.managed)
        self.buttons["check_updates"].set_sensitive(not self.managed and not self.busy and self.update_check is None)
        self.buttons["install_update"].set_sensitive(not self.busy and self.update_check is None and self.install_version is not None)
        self.diagnostics.set_sensitive(not self.busy)
        updating = self.worker and self.worker.action == "install_update"
        self.buttons["primary"].set_label("Updating…" if self.busy and updating else "Preparing…" if self.busy else "Play" if self.ready else "Try again" if self.error else "Prepare game")
        self.buttons["cancel"].set_visible(self.busy)
        self.buttons["cancel"].set_sensitive(self.busy and (not self.worker or (self.worker.cancel_time is None and not self.worker.handoff_ready)))
        self.progress_box.set_visible(self.busy)
        self.error_box.set_visible(bool(self.error))
        self.refresh_labels()
        self.status.set_text("IN PROGRESS" if self.busy else "ATTENTION" if self.error else "READY" if self.ready else "NOT PREPARED")

    def fail(self, message):
        message = str(message)
        self.ready = False
        self.error = message
        self.error_label.set_text(message)
        self.heading.set_text("A lead needs attention.")
        self.description.set_text("Russian translation could not be changed." if self.worker and self.worker.action in RUSSIAN_ACTIONS
                                  else "Your source files are safe. Resolve the issue above, then try again.")
        self.scroller.get_vadjustment().set_value(0)
        self.refresh_controls()

    def run(self, action, pack=None):
        if self.busy or self.preview or self.update_check:
            return
        updating = action == "install_update"
        russian = action in RUSSIAN_ACTIONS
        if (updating and self.install_version is None) or (russian and not self.ready):
            return
        self.previous_ready = self.ready
        try:
            if data_directory(self.root) != self.data:
                raise ValueError("Installation changed. Reopen the launcher.")
            options = dict(diagnostics=action == "launch" and self.diagnostics.get_active())
            if updating:
                options["version"] = self.install_version
            if pack is not None:
                options["pack"] = pack
            self.worker = Worker(self.root, action, self.iso, self.update, **options)
            if self.worker.pending_log is None:
                self.last_log = self.worker.log_path
            self.busy, self.ready, self.error = True, False, None
            self.progress.set_fraction(0)
            self.progress.set_text("indeterminate")
            self.stage.set_text("Checking files")
            self.progress_text.set_text("Checking the native Linux package…")
            self.heading.set_text("Installing the update." if updating else "Preparing your game." if action=="prepare" else "Checking your files.")
            if russian:
                self.heading.set_text("Installing Russian translation…" if action == "install-russian" else "Removing Russian translation…")
                self.stage.set_text(self.buttons["russian"].get_label())
            self.description.set_text("The launcher will reopen to prepare the update. Your saves and source files stay in place." if updating else "The native Linux runtime is verified before setup or launch.")
            self.refresh_controls()
            self.worker.thread.start()
            if options["diagnostics"]:
                self.diagnostics.set_active(False)
            if self.appimage and action == "launch":
                self.window.hide()
        except (OSError, ValueError) as error:
            self.busy = False
            self.worker = None
            self.fail(str(error))
            if updating or russian:
                self.ready = self.previous_ready
                self.refresh_controls()

    def event(self, row):
        kind = row.get("event")
        if kind == "status":
            for name, key in (("iso", "iso"), ("update", "tu")):
                source = row.get(key)
                if isinstance(source, dict):
                    (self.valid_inputs.add if source.get("valid") else self.valid_inputs.discard)(name)
                    path = source.get("path")
                    if isinstance(path, str) and path:
                        setattr(self, name, path)
                    filename, detail = self.source_rows[name]
                    filename.set_text(("Folder selected" if source.get("kind") == "folder" else "File selected") if isinstance(path, str) and path else "Not found")
                    detail.set_text(str(source.get("message", "")))
            self.refresh_labels()
            self.description.set_text(str(row.get("message", "")))
        elif kind == "progress":
            phase = str(row.get("phase", "preparing"))
            names = {"checking":"Checking files", "validating":"Verifying files", "importing":"Copying your files", "extracting":"Extracting game data", "updating":"Applying title update", "shaders":"Preparing graphics", "compiling":"Preparing game code", "downloading":"Downloading update", "verifying":"Verifying update", "staging":"Preparing update", "handoff":"Restarting launcher"}
            fraction = stage_fraction(row.get("progress"))
            label = self.buttons["russian"].get_label() if self.worker and self.worker.action in RUSSIAN_ACTIONS else names.get(phase, "Preparing game")
            self.stage.set_text(label + (" — %.0f%%" % (fraction*100) if fraction is not None else ""))
            self.progress.set_fraction(fraction if fraction is not None else 0)
            self.progress.set_text("" if fraction is not None else "indeterminate")
            if not self.worker or self.worker.cancel_time is None:
                self.progress_text.set_text(str(row.get("message", "")))
        elif kind == "error":
            self.fail(str(row.get("message", "Preparation failed.")))
        elif kind == "finished":
            if self.worker and self.worker.log_path.is_file():
                self.last_log = self.worker.log_path
            if self.appimage and self.worker and self.worker.action == "launch":
                self.window.show()
            if self.worker and self.worker.action == "prepare":
                self.title_generation += 1
                self.next_title = 0
            updating = self.worker is not None and self.worker.action == "install_update"
            russian = self.worker is not None and self.worker.action in RUSSIAN_ACTIONS
            cleaning = self.worker is not None and self.worker.action == "update_cleanup"
            self.busy = False
            result = row.get("result")
            if cleaning:
                self.worker = None
                action, self.after_update_cleanup = self.after_update_cleanup or "status", None
                if row.get("error") or row.get("exit_code") != 0 or not isinstance(result, dict) or result.get("ok") is not True:
                    self.update_status.set_text("Update files were kept for recovery. Cleanup will retry when the launcher reopens.")
                self.refresh_controls()
                if self.closing:
                    self.window.destroy()
                else:
                    self.GLib.idle_add(lambda: self.run(action) or False)
                return
            if updating and not row.get("error") and row.get("exit_code") == 0 and isinstance(result, dict) and result.get("ok") is True and result.get("handoff") is True:
                self.worker = None
                self.window.destroy()  # Verified detached helper owns the transaction; never cancel it.
                return
            if row.get("requested_cancel") and (not result or result.get("cancelled") is True):
                self.ready, self.error = False, None
                self.heading.set_text("Preparation cancelled.")
                self.description.set_text("Your source files are unchanged. Choose Prepare to retry safely.")
            elif row.get("error") or not isinstance(result, dict) or row.get("exit_code") != 0 or result.get("ok") is not True:
                self.fail(row.get("error") or (result or {}).get("message", "This step stopped before finishing. View the log, then retry."))
            else:
                self.ready, self.error = result.get("ready") is True, None
                self.heading.set_text("Ready to return." if self.ready else "Prepare your copy.")
                self.description.set_text(str(result.get("message", "")))
            self.worker = None
            if russian or updating:
                self.ready = self.previous_ready
            if updating:
                if not self.error and not row.get("requested_cancel"):
                    self.fail("The update did not complete its restart handoff. Retry the update.")
                    self.ready = self.previous_ready
                self.heading.set_text("Update cancelled." if row.get("requested_cancel") else "Update not installed.")
                self.description.set_text("Your existing game and saves are unchanged. Retry the update when ready.")
            self.refresh_controls()
            if russian:
                self.localization.read_language()
                self.localization.refresh(self.window, self.Gtk)
            if self.closing:
                self.window.destroy()

    def cancel(self):
        if not self.worker:
            return
        try:
            if not self.worker.cancel():
                self.progress_text.set_text("Update ready. Restarting the launcher…")
                self.refresh_controls()
                return
            self.progress_text.set_text("Cancelling safely. Please keep the launcher open…")
            self.refresh_controls()
        except OSError as error:
            self.closing = False
            self.fail("Could not request cancellation: " + str(error))

    def close(self, *_):
        if not self.busy:
            return False
        if self.worker and (self.worker.handoff_ready or self.appimage and self.worker.action == "launch"):
            return True
        if not self.closing:
            updating = self.worker and self.worker.action == "install_update"
            dialog = self.Gtk.MessageDialog(transient_for=self.window, modal=True, message_type=self.Gtk.MessageType.QUESTION,
                                           buttons=self.Gtk.ButtonsType.NONE, text=self.localization.text("Cancel the update and close safely?" if updating else "Cancel preparation and close safely?"))
            dialog.add_buttons(self.localization.text("Keep updating" if updating else "Keep preparing"), self.Gtk.ResponseType.CANCEL, self.localization.text("Cancel and close"), self.Gtk.ResponseType.ACCEPT)
            dialog.set_default_response(self.Gtk.ResponseType.CANCEL)
            accepted = dialog.run() == self.Gtk.ResponseType.ACCEPT
            dialog.destroy()
            if accepted:
                self.closing = True
                self.cancel()
        return True

    def russian_menu(self, button):
        Gtk, Gdk = self.Gtk, self.Gdk
        self.pack_menu = Gtk.Menu()
        for label, selected in (("Download and install", lambda *_: self.run("install-russian")),
                                ("Install from local ZIP…", lambda *_: self.choose(False, pack=True)),
                                ("Remove", lambda *_: self.run("remove-russian"))):
            item = Gtk.MenuItem.new_with_label(self.localization.text(label))
            item.connect("activate", selected)
            self.pack_menu.append(item)
        self.pack_menu.show_all()
        self.pack_menu.popup_at_widget(button, Gdk.Gravity.SOUTH_WEST, Gdk.Gravity.NORTH_WEST, Gtk.get_current_event())

    def install_location(self, button):
        if self.busy or self.update_check or "location" not in self.buttons:
            return
        from appimage import choose_location
        # GTK runs a nested event loop while the picker is open.
        self.busy = True
        self.window.set_sensitive(False)
        try:
            choose_location(self.Gtk, self.window, self.data, self.localization.text)
        except (OSError, ValueError) as error:
            self.fail(error)
        finally:
            self.window.set_sensitive(True)
            self.busy = False

    def choose(self, disc, folder=False, pack=False):
        if self.busy:
            return
        Gtk = self.Gtk
        title = "Choose the extracted folder containing default.xex." if folder else "Choose your Condemned 2 disc ISO" if disc else "Choose your title update"
        if pack:
            title = "Choose the Russian language ZIP"
        dialog = Gtk.FileChooserDialog(title=self.localization.text(title), parent=self.window,
                                      action=Gtk.FileChooserAction.SELECT_FOLDER if folder else Gtk.FileChooserAction.OPEN)
        dialog.add_buttons(self.localization.text("Cancel"), Gtk.ResponseType.CANCEL, self.localization.text("Choose"), Gtk.ResponseType.ACCEPT)
        if folder:
            dialog.set_create_folders(False)
        elif disc or pack:
            file_filter = Gtk.FileFilter()
            file_filter.set_name("ZIP (*.zip)" if pack else "Disc image (*.iso)")
            file_filter.add_pattern("*.zip" if pack else "*.iso")
            file_filter.add_pattern("*.ZIP" if pack else "*.ISO")
            dialog.add_filter(file_filter)
        if dialog.run() == Gtk.ResponseType.ACCEPT and dialog.get_filename():
            if pack:
                self.run("install-russian", pack=dialog.get_filename())
            else:
                if disc:
                    self.iso = dialog.get_filename()
                    self.manual_source = self.iso
                    self.title_generation += 1
                    self.next_title = 0
                else:
                    self.update = dialog.get_filename()
                self.ready = False
                self.run("status")
        dialog.destroy()

    def open_location(self, path):
        try:
            self.Gtk.show_uri_on_window(self.window, Path(path).resolve().as_uri(), self.Gdk.CURRENT_TIME)
        except self.GLib.Error as error:
            self.fail("Could not open that location: " + str(error))

    def preview_state(self, state):
        if not self.preview:
            raise ValueError("Not a preview instance.")
        self.event(dict(event="status", iso=dict(path="assets/Condemned 2.iso", message="Disc image located"),
                        tu=dict(path="assets/TU_Condemned2", message="Title update located")))
        self.ready, self.busy, self.error = state=="ready", state=="preparing", None
        self.heading.set_text("Ready to return." if self.ready else "Preparing your game." if self.busy else "Prepare your copy.")
        self.description.set_text("Native Linux setup preview.")
        if state=="error":
            self.fail("The native Linux game runtime is not bundled. This package cannot prepare or launch a native game yet.")
        if self.busy:
            self.event(dict(event="progress", phase="shaders", progress=.42, message="Preparing graphics — 420 of 1,000 files"))
        self.refresh_controls()

    def snapshot(self, path):
        for _ in range(8):
            while self.Gtk.events_pending():
                self.Gtk.main_iteration_do(False)
            self.tick()
            time.sleep(.01)
        pixbuf = self.window.get_pixbuf()
        if pixbuf is None:
            raise RuntimeError("The offscreen GTK window could not be rendered.")
        pixbuf.savev(str(path), "png", [], [])


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--snapshot", type=Path)
    parser.add_argument("--preview-state", choices=("fresh", "ready", "preparing", "error"), default="fresh")
    parser.add_argument("--complete-update", action="store_true")
    args = parser.parse_args(argv)
    try:
        if args.snapshot is None:
            recover_pending(args.root.resolve())
        ui = Launcher(args.root.resolve(), preview=args.snapshot is not None, complete_update=args.complete_update)
        if args.snapshot:
            ui.preview_state(args.preview_state)
            ui.snapshot(args.snapshot)
            ui.window.destroy()
        else:
            ui.Gtk.main()
        return 0
    except (OSError, ValueError, RuntimeError) as error:
        print(str(error), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
