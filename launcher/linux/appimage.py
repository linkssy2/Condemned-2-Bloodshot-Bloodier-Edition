"""AppImage dispatcher. Run from the bundled interpreter with -I -S."""
import fcntl
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "linux"))
from bootstrap import appimage_directory


def main(args):
    env = os.environ
    env["APPDIR"] = str(ROOT)
    if env.get("RECOMPLAUNCHER_DATA"):
        env["RECOMPLAUNCHER"] = "1"
        data = env["RECOMPLAUNCHER_DATA"]
    elif env.get("C2_DATA"):
        data = env["C2_DATA"]
    else:
        base = Path(env.get("XDG_DATA_HOME", ""))
        if not base.is_absolute():
            base = Path.home() / ".local/share"
        data = str(base / "Condemned2-BloodierEdition")
    env["C2_APPIMAGE_DATA"] = data
    folder = appimage_directory(ROOT)
    folder.mkdir(parents=True, exist_ok=True)
    # Separate mounts give the executable different inodes. Serialize access to
    # the shared installation across mounts, including extract-and-run.
    lock = os.open(folder, os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        raise ValueError("The game or launcher is already running for this data folder.") from None
    os.set_inheritable(lock, True)
    if args[:1] == ["--play"]:
        args[0] = "launch"
    if args and args[0] in ("prepare", "launch", "status", "check", "install-russian", "remove-russian"):
        env["RECOMPLAUNCHER_DATA"] = str(folder)
        program = ROOT / "linux/recomplauncher.sh"
    else:
        program = ROOT / "BloodierEdition.sh"
    os.execv(program, [str(program), *args])


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (ValueError, OSError) as error:
        print(error, file=sys.stderr)
        raise SystemExit(1)
