#!/usr/bin/env python3
"""Configure only this portable GTK process before importing PyGObject."""
import json
import os
from pathlib import Path
import runpy
import sys


def state_directory(root):
    current, legacy = root / "launcher", root / ".launcher"
    has_current, has_legacy = current.exists() or current.is_symlink(), legacy.exists() or legacy.is_symlink()
    if has_current and has_legacy:
        raise ValueError("Both launcher and .launcher folders exist. Keep one installation state folder before continuing.")
    folder = legacy if has_legacy else current
    if folder.is_symlink() or (folder.exists() and not folder.is_dir()):
        raise ValueError("The launcher's working folder is redirected. Use a regular portable folder.")
    return folder


def configure(root):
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
    folder = state_directory(root)
    folder.mkdir(exist_ok=True)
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
        configure(root)
        runpy.run_path(str(root / "linux/launcher.py"), run_name="__main__")
    except (OSError, RuntimeError, ValueError) as error:
        print(str(error), file=sys.stderr)
        raise SystemExit(1)
