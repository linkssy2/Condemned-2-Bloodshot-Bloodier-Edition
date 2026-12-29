"""AppImage dispatcher. Run from the bundled interpreter with -I -S."""
import fcntl
import json
import mmap
import os
from pathlib import Path
import shutil
import sys
import tempfile
import uuid

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "linux"))
from bootstrap import checked_directory, configure, state_directory

TITLE = "Condemned2-BloodierEdition"
GIB = 1024 ** 3


def xdg(key, fallback):
    path = Path(os.environ.get(key, ""))
    return (path if path.is_absolute() else Path.home() / fallback) / TITLE


def default_directory():
    return xdg("XDG_DATA_HOME", ".local/share")


def preference():
    return xdg("XDG_CONFIG_HOME", ".config") / "location.json"


def marker(folder):
    identity = state_directory(folder) / "location.id"
    if identity.is_symlink() or identity.exists() and (not identity.is_file() or identity.stat().st_size != 32):
        raise ValueError("Invalid installation marker.")
    return identity


def saved_directory():
    path = preference()
    if not path.exists() and not path.is_symlink():
        return default_directory()
    if path.is_symlink() or not path.is_file() or path.stat().st_size > 32768:
        raise ValueError("Invalid install location setting.")
    record = json.loads(path.read_bytes())
    if not isinstance(record, dict) or not isinstance(record.get("path"), str):
        raise ValueError("Invalid install location setting.")
    folder = checked_directory(ROOT, record["path"])
    # A missing mount may still leave an empty directory on the internal drive.
    identity = marker(folder)
    if not identity.is_file() or identity.read_text() != record.get("id"):
        raise ValueError(str(folder))
    return folder


def lock_directory(folder, *, verify_saved=False):
    lock = os.open(folder, os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if not os.path.samestat(os.fstat(lock), folder.stat()) or (verify_saved and saved_directory() != folder):
            raise ValueError("Install folder changed. Reconnect the drive and retry.")
    except (OSError, ValueError) as error:
        os.close(lock)
        if isinstance(error, BlockingIOError):
            raise BlockingIOError("The game or launcher is already running for this data folder.") from None
        raise
    return lock


def installed(folder):
    active = state_directory(folder) / "active.json"
    if not active.exists() and not active.is_symlink():
        return False
    if active.is_symlink() or not active.is_file() or active.stat().st_size > 1024 * 1024:
        raise ValueError("Invalid installation record.")
    record = json.loads(active.read_bytes())
    if not isinstance(record, dict) or record.get("title_id") != "534507EF":
        raise ValueError("Choose a Condemned 2 installation or another folder.")
    return True


def destination(selected):
    folder = checked_directory(ROOT, selected)
    if not folder.is_dir():
        raise ValueError("Choose an existing drive or folder.")
    if folder.name != TITLE and not installed(folder) and not marker(folder).exists():
        folder = checked_directory(ROOT, folder / TITLE)
    if any(p.name == TITLE or (p / "launcher/location.id").is_file()
           or (p / "launcher/active.json").is_file() or (p / ".launcher/active.json").is_file()
           for p in folder.parents):
        raise ValueError("Choose a folder outside the existing installation.")
    if folder.exists() and (not folder.is_dir() or folder.is_mount()):
        raise ValueError("Choose a game folder inside the drive.")
    return folder


def validate_storage(folder):
    # Use the same no-overwrite operation that publishes prepared game files.
    payload = ROOT / "payload"
    tools = (payload if payload.is_dir() else ROOT.parent) / "tools"
    sys.path.insert(0, str(tools))
    try:
        from extract_xdvdfs import publish_noreplace
    finally:
        sys.path.pop(0)
    # Setup accounts for files already staged when resuming a partial install.
    if not installed(folder) and not (state_directory(folder) / "pending.json").is_file():
        manifest = json.loads((payload if payload.is_dir() else ROOT).joinpath("disc_manifest.json").read_bytes())
        minimum = GIB + sum(entry["size"] for entry in manifest["files"])
        if shutil.disk_usage(folder).free < minimum:
            raise ValueError(f"New installations need at least {minimum / GIB:.1f} GiB plus space for source copies.")
    with tempfile.TemporaryDirectory(dir=folder, prefix=".c2-check-") as work:
        source, target = Path(work) / "write", Path(work) / "ready"
        source.write_bytes(b"0")
        publish_noreplace(source, target)
        # The generated game library needs executable mappings on this mount.
        with target.open("rb") as stream:
            try:
                with mmap.mmap(stream.fileno(), 0, flags=mmap.MAP_PRIVATE, prot=mmap.PROT_READ | mmap.PROT_EXEC):
                    pass
            except PermissionError:
                raise ValueError("This drive blocks executable game files (noexec). Choose another drive.") from None


def remember(folder):
    path = preference()
    default = folder == default_directory()
    checked_directory(ROOT, folder)
    folder.mkdir(mode=0o700, parents=default, exist_ok=True)
    lock = lock_directory(folder)
    try:
        state = state_directory(folder)
        if any((folder / name).is_symlink() for name in ("assets", "settings.toml", "hdd", "cache", "Condemned2.so")):
            raise ValueError("Choose an installation without symbolic links.")
        if (folder / "assets").exists() and not (folder / "assets").is_dir():
            raise ValueError("The assets path must be a folder.")
        validate_storage(folder)
        if default:
            path.unlink(missing_ok=True)
            return
        identity = marker(folder)
        if not identity.exists():
            state.mkdir(mode=0o700, exist_ok=True)
            with identity.open("x") as stream:
                stream.write(uuid.uuid4().hex)
        record = dict(path=str(folder), id=identity.read_text())
        path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=path.parent) as work:
            staged = Path(work) / path.name
            staged.write_text(json.dumps(record))
            staged.replace(path)
    finally:
        os.close(lock)


def location_dialog(Gtk, parent, current, text, error=None):
    from gi.repository import Pango

    dialog = Gtk.Dialog(title=text("Install location"), transient_for=parent, modal=True)
    dialog.set_default_size(510, -1)
    dialog.add_button(text("Cancel"), Gtk.ResponseType.CANCEL)
    apply = dialog.add_button(text("Use folder"), Gtk.ResponseType.ACCEPT)
    apply.set_sensitive(False)
    box = dialog.get_content_area()
    box.set_border_width(18)
    box.set_spacing(12)

    def label(message):
        widget = Gtk.Label(label=message, xalign=0)
        widget.set_line_wrap(True)
        widget.set_line_wrap_mode(Pango.WrapMode.WORD_CHAR)
        widget.set_max_width_chars(55)
        box.pack_start(widget, False, False, 0)
        return widget

    if error:
        label(text("Reconnect the drive or choose another folder."))
    path = label(error or str(current))
    path.set_selectable(True)
    info = label("")
    buttons = Gtk.Box(spacing=8)
    box.pack_start(buttons, False, False, 0)
    for key, action in enumerate(("Browse…", "Use default", "Reconnect"), 1):
        if action == "Reconnect" and not error:
            continue
        button = Gtk.Button.new_with_label(text(action))
        button.connect("clicked", lambda _, response=key: dialog.response(response))
        buttons.pack_start(button, False, False, 0)
    label(text("The launcher will reopen. Existing files and saves stay in their current folder."))
    dialog.show_all()
    selected = None
    try:
        while True:
            response = dialog.run()
            try:
                if response == 3:
                    saved_directory()
                    return True
                if response == 1:
                    chooser = Gtk.FileChooserDialog(title=text("Choose a drive or game folder"), parent=dialog,
                                                    action=Gtk.FileChooserAction.SELECT_FOLDER)
                    chooser.add_buttons(text("Cancel"), Gtk.ResponseType.CANCEL, text("Choose"), Gtk.ResponseType.ACCEPT)
                    # GTK restores the chooser size during mapping, sometimes taller than the Deck screen.
                    chooser.set_position(Gtk.WindowPosition.CENTER_ALWAYS)
                    chooser.connect_after("map", lambda window: window.resize(800, 520))
                    try:
                        if chooser.run() != Gtk.ResponseType.ACCEPT or not chooser.get_filename():
                            continue
                        selected = destination(chooser.get_filename())
                    finally:
                        chooser.destroy()
                elif response == 2:
                    selected = default_directory()
                elif response == Gtk.ResponseType.ACCEPT and apply.get_sensitive():
                    # Never create a missing mount or reuse a replaced drive after browsing.
                    if not os.path.samestat(snapshot, base.stat()):
                        raise ValueError(text("Reconnect the drive or choose another folder."))
                    remember(selected)
                    return True
                else:
                    return False
                path.set_text(str(selected))
                base = selected
                while not base.exists() and base != base.parent:
                    base = base.parent
                snapshot = base.stat()
                kind = text("Existing installation" if installed(selected) else "New installation")
                info.set_text(f"{kind}   ·   {text('Available space')}  {shutil.disk_usage(base).free / GIB:.1f} GiB")
                apply.set_sensitive(selected != current)
            except (OSError, ValueError) as problem:
                apply.set_sensitive(False)
                info.set_text(text("Install folder unavailable") + "\n" + str(problem))
    finally:
        dialog.destroy()


def reopen():
    env = os.environ.copy()
    env["LD_LIBRARY_PATH"] = env.get("C2_ORIGINAL_LD_LIBRARY_PATH", "")
    os.execve(ROOT / "AppRun", ["AppRun"], env)


def choose_location(Gtk, parent, current, text):
    if location_dialog(Gtk, parent, current, text):
        reopen()


def recover_location(error):
    # GTK normally puts its loader cache in the game folder. That drive is absent.
    with tempfile.TemporaryDirectory() as work:
        configure(ROOT, Path(work))
        from launcher import gtk_modules, register_fonts
        from localization import Localization
        Gtk, *_, PangoCairo = gtk_modules()
        register_fonts(ROOT, True, PangoCairo)
        retry = location_dialog(Gtk, None, None, Localization(work).text, error)
    if retry:
        reopen()


def main(args):
    env = os.environ
    env["APPDIR"] = str(ROOT)
    env.pop("C2_INSTALL_ERROR", None)
    env.pop("C2_APPIMAGE_LOCK", None)
    override = env.get("RECOMPLAUNCHER_DATA") or env.get("C2_DATA")
    if env.get("RECOMPLAUNCHER_DATA"):
        env["RECOMPLAUNCHER"] = "1"
    elif env.get("RECOMPLAUNCHER") == "1" and not override:
        override = default_directory()
    try:
        folder = checked_directory(ROOT, override or saved_directory())
        if override or folder == default_directory():
            folder.mkdir(parents=True, exist_ok=True)
        lock = lock_directory(folder, verify_saved=not override)
    except BlockingIOError:
        raise
    except (OSError, ValueError) as error:
        if args or override or env.get("RECOMPLAUNCHER") == "1":
            raise ValueError(f"Install folder unavailable. Reconnect the drive or open the launcher. {error}") from None
        env["C2_INSTALL_ERROR"] = str(error)
        return os.execv(ROOT / "BloodierEdition.sh", ["BloodierEdition.sh"])
    env["C2_APPIMAGE_DATA"] = str(folder)
    os.set_inheritable(lock, True)
    if args[:1] == ["--play"]:
        args[0] = "launch"
    if args and args[0] in ("prepare", "launch", "status", "check", "install-russian", "remove-russian"):
        env["RECOMPLAUNCHER_DATA"] = str(folder)
        program = ROOT / "linux/recomplauncher.sh"
    else:
        env["C2_APPIMAGE_LOCK"] = str(lock)
        program = ROOT / "BloodierEdition.sh"
    os.execv(program, [str(program), *args])


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (ValueError, OSError) as error:
        print(error, file=sys.stderr)
        raise SystemExit(1)
