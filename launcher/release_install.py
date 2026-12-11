"""Verified portable package replacement with an independent recovery worker."""
from __future__ import annotations

import argparse
from contextlib import contextmanager
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import select
import shutil
import stat
import subprocess
import sys
import tempfile
import time
import uuid

# The recovery interpreter uses its own stdlib; updater modules live beside this file.
sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_download as download

STAGE = "launcher/update"
LIMIT = 8 * 1024 * 1024
PHASES = {"prepared", "applying", "committed", "rolled_back"}


class Cancelled(ValueError):
    pass


def emit(event, message="", **fields):
    print(json.dumps(dict(event=event, message=message, **fields)), flush=True)


def platform():
    if os.name == "nt":
        return "windows"
    if sys.platform.startswith("linux"):
        return "linux"
    raise ValueError("Updates support Windows and native Linux only.")


def root_path(root):
    root = Path(os.path.abspath(root))
    download.safe(root, "launcher")
    if not root.is_dir() or (root / ".launcher").exists() or (root / ".launcher").is_symlink():
        raise ValueError("Update requires a regular portable folder with the current launcher layout.")
    return root


def read(path):
    if path.stat().st_size > LIMIT:
        raise ValueError("Update recovery record is too large.")
    def unique(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError("Duplicate update recovery field.")
            result[key] = value
        return result
    result = json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique)
    if not isinstance(result, dict):
        raise ValueError("Invalid update recovery record.")
    return result


def sync_directory(path):
    if os.name != "nt":
        descriptor = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(descriptor)
        finally:
            os.close(descriptor)


def write(path, value):
    download.safe(path.parent, path.name)
    descriptor, name = tempfile.mkstemp(prefix=".c2-update-", dir=path.parent)
    temporary = Path(name)
    try:
        with os.fdopen(descriptor, "w", encoding="utf-8") as stream:
            json.dump(value, stream)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
        sync_directory(path.parent)
    finally:
        temporary.unlink(missing_ok=True)


def copy_atomic(source, destination):
    download.safe(destination.parent, destination.name)
    destination.parent.mkdir(parents=True, exist_ok=True)
    descriptor, name = tempfile.mkstemp(prefix=".c2-update-", dir=destination.parent)
    temporary = Path(name)
    try:
        with os.fdopen(descriptor, "wb") as target, source.open("rb") as original:
            shutil.copyfileobj(original, target, 1024 * 1024)
            target.flush()
            os.fsync(target.fileno())
        shutil.copystat(source, temporary)
        os.replace(temporary, destination)
        sync_directory(destination.parent)
    finally:
        temporary.unlink(missing_ok=True)


@contextmanager
def exclusive(path):
    download.safe(path.parent, path.name)
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a+b") as stream:
        if not path.stat().st_size:
            stream.write(b"0")
            stream.flush()
        stream.seek(0)
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(stream.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as error:
            raise ValueError("Another installation, game launch or update is using this folder.") from error
        yield


@contextmanager
def installation_lock(root):
    with exclusive(download.safe(root, "launcher/setup.lock")), exclusive(download.safe(root, "launcher/update.lock")):
        yield


def game_running(root, selected):
    executable = download.safe(root, "game/Condemned2.exe" if selected == "windows" else "Condemned2")
    if selected == "linux":
        wanted = executable.stat() if executable.exists() else None
        proc = Path("/proc")
        if not proc.is_dir():
            raise ValueError("Cannot check running games; Linux /proc is unavailable.")
        for directory in proc.iterdir():
            if not directory.name.isdecimal():
                continue
            try:
                current = (directory / "exe").stat()
                if wanted and (current.st_dev, current.st_ino) == (wanted.st_dev, wanted.st_ino):
                    return True
                if os.readlink(directory / "exe").removesuffix(" (deleted)") == str(executable):
                    return True
            except (FileNotFoundError, ProcessLookupError):
                continue
            except PermissionError:
                try:
                    if (directory / "comm").read_text().strip() == executable.name[:15]:
                        raise ValueError("Cannot inspect an existing game. Close it before updating.")
                except (FileNotFoundError, ProcessLookupError):
                    continue
        return False
    from ctypes import wintypes
    class Entry(ctypes.Structure):
        _fields_ = [("size", wintypes.DWORD), ("usage", wintypes.DWORD), ("pid", wintypes.DWORD),
                    ("heap", ctypes.c_size_t), ("module", wintypes.DWORD), ("threads", wintypes.DWORD),
                    ("parent", wintypes.DWORD), ("priority", wintypes.LONG), ("flags", wintypes.DWORD),
                    ("name", wintypes.WCHAR * 260)]
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    kernel.Process32FirstW.argtypes = kernel.Process32NextW.argtypes = (wintypes.HANDLE, ctypes.POINTER(Entry))
    kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.QueryFullProcessImageNameW.argtypes = (wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD))
    kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    snapshot = kernel.CreateToolhelp32Snapshot(2, 0)
    if snapshot == ctypes.c_void_p(-1).value:
        raise OSError("Cannot check whether the game is running.")
    try:
        entry = Entry()
        entry.size = ctypes.sizeof(entry)
        more = kernel.Process32FirstW(snapshot, ctypes.byref(entry))
        while more:
            if entry.name.casefold() == executable.name.casefold():
                handle = kernel.OpenProcess(0x1000, False, entry.pid)
                if not handle:
                    if ctypes.get_last_error() != 87:
                        raise ValueError("Cannot inspect an existing game. Close it before updating.")
                else:
                    try:
                        buffer, size = ctypes.create_unicode_buffer(32768), wintypes.DWORD(32768)
                        if not kernel.QueryFullProcessImageNameW(handle, 0, buffer, ctypes.byref(size)):
                            raise OSError("Cannot inspect an existing game. Close it before updating.")
                        if os.path.normcase(os.path.abspath(buffer.value)) == os.path.normcase(str(executable)):
                            return True
                    finally:
                        kernel.CloseHandle(handle)
            more = kernel.Process32NextW(snapshot, ctypes.byref(entry))
        if ctypes.get_last_error() not in (0, 18):
            raise OSError("Cannot finish checking running games.")
        return False
    finally:
        kernel.CloseHandle(snapshot)


def transaction(root):
    path = download.safe(root, STAGE + "/transaction.json")
    if not path.exists():
        path = download.safe(root, STAGE + "/completed.json")
    if not path.exists():
        return None
    value = read(path)
    if (value.get("schema") != 1 or value.get("phase") not in PHASES or
            value.get("platform") not in ("windows", "linux") or
            not re.fullmatch(r"[0-9]+\.[0-9]+(?:\.[0-9]+)?", str(value.get("version"))) or
            not re.fullmatch("[0-9a-f]{32}", str(value.get("token"))) or
            not isinstance(value.get("files"), dict) or len(value["files"]) > 20000 or
            not isinstance(value.get("runner"), dict) or not 0 < len(value["runner"]) <= 20000):
        raise ValueError("Invalid update record. Keep this folder intact for recovery.")
    for name, row in value["files"].items():
        download.safe(root, name)
        if not download.owned(name, value["platform"]) or not isinstance(row, dict):
            raise ValueError("Update record contains an unmanaged path.")
        for key in ("old", "new"):
            digest = row.get(key)
            mode = row.get(key + "_mode")
            if key not in row or (digest is not None and not re.fullmatch("[0-9a-f]{64}", str(digest))):
                raise ValueError("Invalid update file checksum.")
            if (digest is None and mode is not None) or (digest is not None and (type(mode) is not int or not 0 <= mode <= 0o777)):
                raise ValueError("Invalid update file mode.")
        if row["old"] is None and row["new"] is None:
            raise ValueError("Empty update operation.")
    for name, checksum in value["runner"].items():
        download.safe(root, STAGE + "/runner/" + name)
        if not re.fullmatch("[0-9a-f]{64}", str(checksum)):
            raise ValueError("Invalid recovery helper checksum.")
    return value


def verify_runner(root, value):
    runner = download.safe(root, STAGE + "/runner")
    actual = set()
    for file in runner.rglob("*"):
        name = file.relative_to(runner).as_posix()
        download.safe(runner, name)
        if file.is_file():
            actual.add(name)
            if value["runner"].get(name) != download.digest(file):
                raise ValueError("The independent recovery helper changed. Keep the update backup.")
    if actual != set(value["runner"]):
        raise ValueError("The independent recovery helper is incomplete.")


def copy_runner(root, old, selected):
    prefix = "support/payload/" if selected == "windows" else "payload/"
    scripts = {prefix + name: name for name in ("release_install.py", "release_download.py", "release_updates.py")}
    for name in old:
        if name.startswith(prefix + "python/"):
            scripts[name] = name[len(prefix):]
        elif selected == "linux" and name.startswith("payload/gtk/lib/"):
            scripts[name] = "lib/" + name[len("payload/gtk/lib/"):]
    required = prefix + ("python/python.exe" if selected == "windows" else "python/bin/python3")
    if required not in scripts or not set(scripts) <= old.keys():
        raise ValueError("This package lacks the independent updater. Extract the complete release package.")
    result = {}
    for name, relative in scripts.items():
        source = download.safe(root, name)
        if not source.is_file() or download.digest(source) != old[name]:
            raise ValueError("The updater runtime is modified or damaged. Restore the complete package.")
        target = download.safe(root, STAGE + "/runner/" + relative)
        copy_atomic(source, target)
        result[relative] = download.digest(target)
        if result[relative] != old[name]:
            raise ValueError("Recovery helper copy failed verification.")
    return result


def remove_stage(root):
    stage = download.safe(root, STAGE)
    for file in stage.rglob("*"):
        download.safe(stage, file.relative_to(stage).as_posix())
    # Keep the recovery/ownership record until everything it owns is gone, so
    # another interruption during cleanup remains recognizable on next startup.
    anchor = next((stage / name for name in ("completed.json", "transaction.json", "preparing.json")
                   if (stage / name).is_file()), None)
    for file in stage.iterdir():
        if file != anchor:
            download.safe(stage, file.name)
            shutil.rmtree(file) if file.is_dir() else file.unlink()
    if anchor:
        anchor.unlink()
    stage.rmdir()


def cleanup(root):
    value = transaction(root)
    if value is None:
        stage = download.safe(root, STAGE)
        if not stage.exists():
            return False
        marker = download.safe(stage, "preparing.json")
        if marker.exists():
            preparing = read(marker)
            if (set(preparing) != {"schema", "platform", "token"} or preparing["schema"] != 1 or
                    preparing["platform"] not in ("windows", "linux") or
                    not re.fullmatch("[0-9a-f]{32}", str(preparing["token"]))):
                raise ValueError("Invalid unfinished download record. Keep this update folder for recovery.")
            if any(download.safe(stage, name).exists() for name in ("worker-ready.json", "abort.json")):
                raise ValueError("Update helper state lacks its recovery journal. Keep this update folder intact.")
        else:
            # mkdir and the first atomic marker write can also be interrupted.
            # Only an empty directory or that write's flat scratch files qualify.
            if any(not file.is_file() or not re.fullmatch(r"\.c2-update-[A-Za-z0-9_-]+", file.name)
                   for file in stage.iterdir()):
                raise ValueError("Unrecognized unfinished update folder. Keep it intact for recovery.")
        remove_stage(root)
        return True
    if value and value["phase"] in ("committed", "rolled_back"):
        for name in ("worker-ready.json", "abort.json"):
            ready = download.safe(root, STAGE + "/" + name)
            if ready.exists():
                pid = read(ready).get("pid")
                if pid is None and name == "abort.json":
                    continue
                if type(pid) is not int or pid <= 0:
                    raise ValueError("Invalid update helper process record.")
                if process_running(pid):
                    return False
        remove_stage(root)
        return True
    return False


def process_running(pid):
    if os.name != "nt":
        try:
            os.kill(pid, 0)
            return True
        except ProcessLookupError:
            return False
        except PermissionError:
            return True
    from ctypes import wintypes
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.WaitForSingleObject.argtypes = (wintypes.HANDLE, wintypes.DWORD)
    kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    handle = kernel.OpenProcess(0x100000, False, pid)
    if not handle:
        return ctypes.get_last_error() != 87
    try:
        return kernel.WaitForSingleObject(handle, 0) != 0
    finally:
        kernel.CloseHandle(handle)


def prepare(root, selected, version, notify=emit, cancel=lambda: None):
    if os.environ.get("RECOMPLAUNCHER") == "1":
        raise ValueError("Updates are managed by RecompLauncher.")
    root = root_path(root)
    stage = download.safe(root, STAGE)
    if stage.exists():
        if not cleanup(root):
            raise ValueError("A previous update needs recovery. Restart the launcher first.")
    old = download.package_files(root, selected, verify=False)
    stage.mkdir(parents=True)
    try:
        token = uuid.uuid4().hex
        write(stage / "preparing.json", dict(schema=1, platform=selected, token=token))
        release = download.prepare(stage, selected, version, notify, cancel)
        if release.get("version") != version:
            raise ValueError("The selected release changed. Check for updates again.")
        incoming = download.safe(stage, "new")
        new = download.package_files(incoming, selected, verify=True)
        runner = copy_runner(root, old, selected)
        operations = {}
        for name in sorted(set(old) | set(new)):
            cancel()
            target = download.safe(root, name)
            if target.exists() and not target.is_file():
                raise ValueError("An update destination is not a regular file: " + name)
            actual = download.digest(target) if target.exists() else None
            if actual is not None and (name not in old or actual != old[name]):
                raise ValueError("Update would overwrite a modified or unrecognized file: " + name)
            source = download.safe(incoming, name) if name in new else None
            new_mode = stat.S_IMODE(source.stat().st_mode) & 0o777 if source else None
            old_mode = stat.S_IMODE(target.stat().st_mode) & 0o777 if actual else None
            if actual == new.get(name) and (os.name == "nt" or old_mode == new_mode):
                continue
            if actual is not None:
                backup = download.safe(stage, "backup/" + name)
                copy_atomic(target, backup)
                if download.digest(backup) != actual:
                    raise ValueError("Update backup failed verification.")
            operations[name] = dict(old=actual, new=new.get(name), old_mode=old_mode, new_mode=new_mode)
        cancel()
        value = dict(schema=1, phase="prepared", platform=selected, version=version,
                     token=token, files=operations, runner=runner)
        write(stage / "transaction.json", value)
        notify("progress", "Download verified. Restarting the launcher to install the update.", progress=1.0, phase="handoff")
        return value
    except BaseException:
        if not (stage / "transaction.json").exists():
            remove_stage(root)
        raise


def current(path):
    return download.digest(path) if path.is_file() else None


def recover(root):
    value = transaction(root)
    if not value or value["phase"] not in ("prepared", "applying"):
        return False
    stage = download.safe(root, STAGE)
    for name, row in value["files"].items():
        if row["old"] is not None:
            backup = download.safe(stage, "backup/" + name)
            if current(backup) != row["old"]:
                raise ValueError("Update backup is damaged. Keep it and restore the complete package.")
        if value["phase"] == "applying":
            target = download.safe(root, name)
            if target.exists() and (not target.is_file() or current(target) not in (row["old"], row["new"])):
                raise ValueError("An update destination changed after interruption; preserving it: " + name)
    if value["phase"] == "applying":
        for name, row in value["files"].items():
            target = download.safe(root, name)
            if row["old"] is not None:
                if current(target) != row["old"] or (os.name != "nt" and stat.S_IMODE(target.stat().st_mode) != row["old_mode"]):
                    copy_atomic(download.safe(stage, "backup/" + name), target)
            elif target.exists():
                target.unlink()
                sync_directory(target.parent)
    value["phase"] = "rolled_back"
    write(stage / "transaction.json", value)
    return True


def apply(root):
    value = transaction(root)
    if not value or value["phase"] != "prepared":
        raise ValueError("No verified update is ready to install.")
    stage = download.safe(root, STAGE)
    verify_runner(root, value)
    growth = largest = 0
    for name, row in value["files"].items():
        target = download.safe(root, name)
        if (target.exists() and not target.is_file()) or current(target) != row["old"] or (
                row["old"] is not None and os.name != "nt" and stat.S_IMODE(target.stat().st_mode) != row["old_mode"]):
            raise ValueError("Package files changed while preparing the update: " + name)
        sizes = {}
        for key, directory in (("old", "backup"), ("new", "new")):
            source = download.safe(stage, directory + "/" + name)
            if row[key] is not None and (current(source) != row[key] or (os.name != "nt" and stat.S_IMODE(source.stat().st_mode) != row[key + "_mode"])):
                raise ValueError("Staged update or backup failed verification: " + name)
            sizes[key] = source.stat().st_size if row[key] is not None else 0
        growth += max(0, sizes["new"] - sizes["old"])
        largest = max(largest, *sizes.values())
    if shutil.disk_usage(root).free < growth + largest + 16 * 1024 * 1024:
        raise ValueError("Not enough free disk space to install and recover this update safely.")
    value["phase"] = "applying"
    write(stage / "transaction.json", value)
    try:
        for name, row in sorted(value["files"].items(), key=lambda item: (item[0].endswith("manifest.json"), item[0])):
            target = download.safe(root, name)
            if row["new"] is None:
                target.unlink()
                sync_directory(target.parent)
            else:
                copy_atomic(download.safe(stage, "new/" + name), target)
        for name, row in value["files"].items():
            target = download.safe(root, name)
            if current(target) != row["new"] or (row["new"] is not None and os.name != "nt" and stat.S_IMODE(target.stat().st_mode) != row["new_mode"]):
                raise ValueError("Installed update failed verification: " + name)
        value["phase"] = "committed"
        write(stage / "transaction.json", value)
    except Exception:
        recover(root)
        raise
    return value["version"]


def retire(root):
    value = transaction(root)
    if value and value["phase"] in ("committed", "rolled_back"):
        journal = download.safe(root, STAGE + "/transaction.json")
        if journal.exists():
            os.replace(journal, download.safe(root, STAGE + "/completed.json"))
            sync_directory(journal.parent)


def runner_command(root):
    runner = download.safe(root, STAGE + "/runner")
    selected = platform()
    python = runner / ("python/python.exe" if selected == "windows" else "python/bin/python3")
    env = {key: value for key, value in os.environ.items()
           if not key.upper().startswith(("PYTHON", "C2_", "XEX_")) and key not in ("LD_LIBRARY_PATH", "LD_PRELOAD")}
    env["PYTHONNOUSERSITE"] = "1"
    if selected == "linux":
        env["C2_UPDATE_ORIGINAL_LD_LIBRARY_PATH"] = os.environ.get("C2_ORIGINAL_LD_LIBRARY_PATH", os.environ.get("LD_LIBRARY_PATH", ""))
        env["PYTHONHOME"] = str(runner / "python")
        env["LD_LIBRARY_PATH"] = str(runner / "lib") + ":" + str(runner / "python/lib")
    return [str(python), "-S", "-B", str(runner / "release_install.py")], env


@contextmanager
def parent_handles(pids):
    handles = []
    kernel = None
    try:
        if os.name == "nt":
            from ctypes import wintypes
            kernel = ctypes.WinDLL("kernel32", use_last_error=True)
            kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
            kernel.OpenProcess.restype = wintypes.HANDLE
            kernel.WaitForSingleObject.argtypes = (wintypes.HANDLE, wintypes.DWORD)
            kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
        for pid in set(pids):
            if type(pid) is not int or pid <= 0 or pid == os.getpid():
                raise ValueError("Invalid launcher process.")
            if kernel:
                handle = kernel.OpenProcess(0x100000, False, pid)
                if not handle:
                    if ctypes.get_last_error() == 87:
                        continue
                    raise OSError("Cannot wait for the launcher to close.")
            else:
                if not hasattr(os, "pidfd_open"):
                    raise ValueError("This Linux version needs pidfd support for safe launcher updates.")
                try:
                    handle = os.pidfd_open(pid)
                except ProcessLookupError:
                    continue
            handles.append(handle)
        def wait(root, abortable=True):
            deadline = time.monotonic() + 60
            while handles:
                if abortable and (root / STAGE / "abort.json").exists():
                    raise Cancelled("Update handoff was cancelled; installed files were kept.")
                for handle in list(handles):
                    state = kernel.WaitForSingleObject(handle, 0) if kernel else (0 if select.select([handle], [], [], 0)[0] else 258)
                    if state == 0:
                        kernel.CloseHandle(handle) if kernel else os.close(handle)
                        handles.remove(handle)
                    elif state != 258:
                        raise OSError("Cannot wait for the launcher to close.")
                if handles:
                    if time.monotonic() >= deadline:
                        raise ValueError("The launcher did not close. The update was not installed.")
                    time.sleep(.05)
        yield wait
    finally:
        for handle in handles:
            kernel.CloseHandle(handle) if kernel else os.close(handle)


def launch_worker(root, launcher_pid, cancel=lambda: None):
    value = transaction(root)
    verify_runner(root, value)
    command, env = runner_command(root)
    command += ["--root", str(root), "apply", "--launcher-pid", str(launcher_pid), "--wait-pid", str(os.getpid()), "--restart"]
    ready = download.safe(root, STAGE + "/worker-ready.json")
    ready.unlink(missing_ok=True)
    process = subprocess.Popen(command, cwd=download.safe(root, STAGE + "/runner"), env=env,
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True,
        creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0, start_new_session=os.name != "nt")
    try:
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            cancel()
            if process.poll() is not None:
                raise ValueError("The update helper stopped before it was ready. Restart the launcher to recover.")
            if ready.exists():
                acknowledgment = read(ready)
                if acknowledgment == dict(pid=process.pid, token=value["token"]):
                    if process.poll() is None:
                        return process.pid
            time.sleep(.05)
        raise ValueError("The update helper did not become ready. Restart the launcher to recover.")
    except BaseException:
        write(download.safe(root, STAGE + "/abort.json"), dict(cancelled=True, pid=process.pid))
        raise


def cancel_prepared(root, prepared):
    """The parent still owns setup.lock and is alive, so its helper cannot apply."""
    value = transaction(root)
    if not value or value["token"] != prepared["token"] or value["phase"] != "prepared":
        raise ValueError("Update state changed during cancellation; restart the launcher to recover.")
    abort = download.safe(root, STAGE + "/abort.json")
    if not abort.exists():
        write(abort, dict(cancelled=True))
    recover(root)
    retire(root)
    deadline = time.monotonic() + 5
    while not cleanup(root):
        if time.monotonic() >= deadline:
            # The journal is already finished; a later launch/retry can clean the
            # copied worker once Windows has released its executable mapping.
            return
        time.sleep(.05)


def restart(root, completed):
    target = download.safe(root, "Condemned 2 Bloodier Edition.exe" if platform() == "windows" else "BloodierEdition.sh")
    env = {key: value for key, value in os.environ.items()
           if not key.upper().startswith(("PYTHON", "C2_", "XEX_")) and key not in (
               "LD_LIBRARY_PATH", "LD_PRELOAD", "GI_TYPELIB_PATH", "GDK_PIXBUF_MODULE_FILE",
               "GSETTINGS_SCHEMA_DIR", "GSETTINGS_BACKEND", "GTK_DATA_PREFIX", "GTK_EXE_PREFIX",
               "GTK_PATH", "GTK_MODULES", "GIO_MODULE_DIR", "FONTCONFIG_FILE", "FONTCONFIG_PATH")}
    original = os.environ.get("C2_UPDATE_ORIGINAL_LD_LIBRARY_PATH", os.environ.get("C2_ORIGINAL_LD_LIBRARY_PATH", ""))
    if original:
        env["LD_LIBRARY_PATH"] = original
    subprocess.Popen([str(target)] + (["--complete-update"] if completed else []), cwd=root, env=env,
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True,
        creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0, start_new_session=os.name != "nt")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("action", choices=("prepare", "apply", "recover", "cleanup"))
    parser.add_argument("--version")
    parser.add_argument("--launcher-pid", type=int)
    parser.add_argument("--wait-pid", type=int, action="append", default=[])
    parser.add_argument("--cancel-file", type=Path)
    parser.add_argument("--restart", action="store_true")
    args = parser.parse_args(argv)
    root = None
    parents_closed = False
    try:
        root = root_path(args.root)
        selected = platform()
        if args.action == "prepare":
            if not args.version or args.launcher_pid is None or args.launcher_pid <= 0 or args.launcher_pid == os.getpid():
                raise ValueError("Select a release and supply the launcher process before installing.")
            cancellation = None
            if args.cancel_file:
                cancellation = Path(os.path.abspath(args.cancel_file))
                if cancellation.parent != root / "launcher" or not re.fullmatch(r"cancel-[A-Za-z0-9-]{1,80}", cancellation.name):
                    raise ValueError("Invalid update cancellation file.")
                download.safe(root, "launcher/" + cancellation.name)
            def cancel():
                if cancellation and download.safe(root, "launcher/" + cancellation.name).exists():
                    raise Cancelled("Update cancelled; installed files were kept.")
            with installation_lock(root):
                if game_running(root, selected):
                    raise ValueError("Close the game before installing an update.")
                prepared = prepare(root, selected, args.version, emit, cancel)
                try:
                    cancel()
                    if game_running(root, selected):
                        raise ValueError("Close the game before installing an update.")
                    pid = launch_worker(root, args.launcher_pid, cancel)
                except BaseException:
                    cancel_prepared(root, prepared)
                    raise
            emit("result", "The verified update is ready. Restarting the launcher.", ok=True, cancelled=False, handoff=True, pid=pid)
            return 0
        if args.action == "cleanup":
            with installation_lock(root):
                done = cleanup(root)
            emit("result", "Finished update files cleaned up." if done else "No completed update is ready for cleanup.", ok=True, cancelled=False, handoff=False)
            return 0
        value = transaction(root)
        if not value or value["platform"] != selected:
            raise ValueError("No matching update recovery record exists.")
        verify_runner(root, value)
        # This process must run the copied interpreter/modules, not mutable package files.
        if Path(__file__).resolve() != download.safe(root, STAGE + "/runner/release_install.py").resolve():
            command, env = runner_command(root)
            return subprocess.call(command + list(argv if argv is not None else sys.argv[1:]), env=env)
        pids = args.wait_pid + ([args.launcher_pid] if args.launcher_pid else [])
        with parent_handles(pids) as wait:
            write(download.safe(root, STAGE + "/worker-ready.json"), dict(pid=os.getpid(), token=value["token"]))
            wait(root, abortable=args.action == "apply")
            parents_closed = True
            if args.action == "apply" and download.safe(root, STAGE + "/abort.json").exists():
                raise Cancelled("Update handoff was cancelled; installed files were kept.")
            with installation_lock(root):
                if game_running(root, selected):
                    raise ValueError("Close the game before installing or recovering an update.")
                if args.action == "apply":
                    apply(root)
                else:
                    recover(root)
                committed = transaction(root)["phase"] == "committed"
                retire(root)
            if args.restart:
                restart(root, committed)
        return 0
    except Exception as error:
        if root is not None and args.action in ("apply", "recover"):
            try:
                write(download.safe(root, STAGE + "/last-error.json"), dict(message=str(error)))
                value = transaction(root)
                if args.action == "apply" and value and value["phase"] == "prepared":
                    with installation_lock(root):
                        recover(root)
                    value = transaction(root)
                if args.restart and parents_closed and not isinstance(error, Cancelled) and value and value["phase"] == "rolled_back":
                    with installation_lock(root):
                        retire(root)
                    restart(root, False)
            except (OSError, ValueError):
                pass
        emit("result", str(error), ok=False, cancelled=isinstance(error, Cancelled), handoff=False)
        return 2 if isinstance(error, Cancelled) else 1


if __name__ == "__main__":
    raise SystemExit(main())
