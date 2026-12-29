#!/usr/bin/env python3
"""Configure only this portable GTK process before importing PyGObject."""
import os
from pathlib import Path
import sys


def appimage_directory(root):
    value = os.environ.get("C2_APPIMAGE_DATA")
    if not value:
        return None
    folder = checked_directory(root, value)
    lock = os.environ.get("C2_APPIMAGE_LOCK")
    if lock and not os.path.samestat(os.fstat(int(lock)), folder.stat()):
        raise ValueError("Install folder changed. Reconnect the drive and reopen the launcher.")
    return folder


def checked_directory(root, value):
    path = Path(value)
    if (not path.is_absolute() or ".." in path.parts or path == path.parent or any(ord(c) < 32 for c in str(path))
            or root.is_relative_to(path) or path.is_relative_to(root) and path != root / "recompdata"
            or any(part.is_symlink() for part in (path, *path.parents))):
        raise ValueError("Choose an absolute, unredirected data folder outside the AppImage.")
    return path


def state_directory(root):
    current, legacy = root / "launcher", root / ".launcher"
    has_current, has_legacy = current.exists() or current.is_symlink(), legacy.exists() or legacy.is_symlink()
    if has_current and has_legacy:
        raise ValueError("Both launcher and .launcher folders exist. Keep one installation state folder before continuing.")
    folder = legacy if has_legacy else current
    if folder.is_symlink() or (folder.exists() and not folder.is_dir()):
        raise ValueError("The launcher's working folder is redirected. Use a regular portable folder.")
    return folder


def recover_pending(root):
    """Use the staged interpreter before importing replaceable GTK/UI modules."""
    root = Path(root)
    stage = root / "launcher/update"
    journal = stage / "transaction.json"
    if not journal.exists() and not journal.is_symlink():
        return False
    runner = stage / "runner"
    python, helper = runner / "python/bin/python3", runner / "release_install.py"
    for target in (journal, python, helper, runner / "lib", runner / "python/lib"):
        for path in (target, *target.parents):
            if path.is_symlink():
                raise RuntimeError("The update recovery folder is redirected. Restore the complete package before continuing.")
            if path == root:
                break
    if not journal.is_file() or not helper.is_file() or not python.is_file() or not os.access(python, os.X_OK):
        raise RuntimeError("Update recovery files are missing. Restore the complete package before continuing.")
    env = dict(os.environ)
    env.setdefault("C2_ORIGINAL_LD_LIBRARY_PATH", env.get("LD_LIBRARY_PATH", ""))
    env.pop("PYTHONPATH", None)
    env.pop("LD_PRELOAD", None)
    env.update(PYTHONHOME=str(runner / "python"), PYTHONNOUSERSITE="1",
               LD_LIBRARY_PATH=str(runner / "lib") + ":" + str(runner / "python/lib"))
    os.execve(str(python), [str(python), "-B", str(helper), "--root", str(root), "recover", "--restart"], env)
    return True


def configure(root, folder=None):
    import json
    gtk = root / "payload/gtk"
    os.environ["GI_TYPELIB_PATH"] = str(gtk / "girepository-1.0")
    os.environ["GSETTINGS_SCHEMA_DIR"] = str(gtk / "share/glib-2.0/schemas")
    os.environ["GSETTINGS_BACKEND"] = "memory"
    os.environ["GTK_DATA_PREFIX"] = str(gtk)
    os.environ["GTK_EXE_PREFIX"] = str(gtk)
    os.environ["GTK_PATH"] = str(gtk / "lib/gtk-3.0")
    os.environ["XDG_DATA_DIRS"] = str(gtk / "share") + ":" + os.environ.get("XDG_DATA_DIRS", "/usr/local/share:/usr/share")
    os.environ["FONTCONFIG_FILE"] = str(gtk / "fonts.conf")
    os.environ["FONTCONFIG_PATH"] = str(gtk)
    os.environ["GIO_MODULE_DIR"] = str(gtk / "lib/gio/modules")
    os.environ["GTK_MODULES"] = ""
    # GdkPixbuf's generated cache contains absolute paths. Rewrite the bundled
    # template in the package's private working directory after every relocation.
    if folder is None:
        data = appimage_directory(root) or root
        folder = state_directory(data)
        folder.mkdir(exist_ok=True)
        if data != root:
            (data / "assets").mkdir(exist_ok=True)
    cache = folder / "pixbuf-loaders.cache"
    if cache.is_symlink():
        raise RuntimeError("The launcher's image-loader cache is redirected.")
    template = (gtk / "loaders.cache.template").read_text()
    escaped = json.dumps(str(gtk / "lib"), ensure_ascii=False)[1:-1]
    temporary = folder / ("pixbuf-" + str(os.getpid()) + ".tmp")
    with temporary.open("x") as stream:
        stream.write(template.replace("@GTK_LIB@", escaped))
    os.replace(temporary, cache)
    os.environ["GDK_PIXBUF_MODULE_FILE"] = str(cache)


if __name__ == "__main__":
    root = Path(__file__).resolve().parent.parent
    try:
        error = os.environ.pop("C2_INSTALL_ERROR", None)
        if error:
            from appimage import recover_location
            recover_location(error)
            raise SystemExit(0)
        lock = os.environ.get("C2_APPIMAGE_LOCK")
        if lock:
            # Keep the directory locked in GTK, but release it on a location switch.
            os.set_inheritable(int(lock), False)
        recover_pending(root)
        try:
            configure(root)
        except (OSError, RuntimeError, ValueError) as error:
            if not lock or os.environ.get("C2_DATA") or os.environ.get("RECOMPLAUNCHER") == "1":
                raise
            # A drive can come back read-only even when its marker is intact.
            os.close(int(lock))
            from appimage import recover_location
            recover_location(str(error))
            raise SystemExit(0)
        import runpy
        runpy.run_path(str(root / "linux/launcher.py"), run_name="__main__")
    except (OSError, RuntimeError, ValueError) as error:
        print(str(error), file=sys.stderr)
        raise SystemExit(1)
