"""Portable own-disc installation. Stdout is the launcher's JSON-lines protocol."""
from __future__ import annotations

import argparse
from contextlib import contextmanager, ExitStack
import ctypes
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import queue
import re
import secrets
import shutil
import signal
import stat
import struct
import subprocess
import sys
import tempfile
import threading
import time
import uuid

HERE = Path(__file__).resolve().parent
DEFAULT_ROOT = HERE.parent.parent if HERE.name == "payload" and HERE.parent.name == "support" else HERE.parent
TOOLS = HERE / "tools" if (HERE / "tools").is_dir() else HERE.parent / "tools"
CHUNK = 1024 * 1024
TU_SHA = "1ce63d845307c18873b737c4cb6d0ed0622e994aaa6d24ab14654530061e12be"
PATCH_SHA = "fef2cc32be1fe738b0fee1dea7a579cf1f0515745a3466bda593dbad733ae4ef"
UPDATED_SHA = "89471c4a46b2efc94e7a8d5c8995cb1e6a821079f2810b642a4a27c11e880afc"
MANIFEST_SHA = "2513aed3bf6c5efdb957af56e651a6f466071771720259d02e8bb4a932ed797d"
GENERATION = re.compile(r"assets/\.installed/[0-9a-f]{32}\Z")
CANCEL = re.compile(r"cancel-[A-Za-z0-9-]{1,80}\Z")
LINUX = sys.platform.startswith("linux")
RUNTIME = "Condemned2" if LINUX else "Condemned2.exe"
GAME_CODE = "Condemned2.so" if LINUX else "Condemned2.dll"
SHADER_PREP = "Condemned2ShaderPrep" if LINUX else "payload/tools/Condemned2ShaderPrep.exe"
PATCHER = "payload/tools/apply-title-update" + ("" if LINUX else ".exe")
CODE_FILES = (GAME_CODE, "compiler/work/Condemned2/built.txt",
              "compiler/work/Condemned2/architecture.txt")


def child_environment(root):
    """Keep native launches free of inherited test modes and launcher libraries."""
    env = {key: value for key, value in os.environ.items()
           if not key.upper().startswith(("XEX_TRACE", "C2_", "BLOODSHOT_"))
           and key.upper() not in {"XEX_PERF", "XEX_CAPTURE_DIR", "REXLIVELESS_MOCK",
                                   "REXLIVELESS_FORCE_RELAY", "REXGLUE_GUIDE_DATA"}}
    if LINUX:
        for key in ("PYTHONHOME", "PYTHONPATH", "GI_TYPELIB_PATH", "GDK_PIXBUF_MODULE_FILE",
                    "GSETTINGS_SCHEMA_DIR", "FONTCONFIG_FILE", "FONTCONFIG_PATH"):
            env.pop(key, None)
        previous = os.environ.get("C2_ORIGINAL_LD_LIBRARY_PATH", "")
        env["LD_LIBRARY_PATH"] = str(root / "lib") + (":" + previous if previous else "")
    return env


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


disc = module("c2_xdvdfs", TOOLS / "extract_xdvdfs.py")
update = module("c2_title_update", TOOLS / "title_update/extract.py")


class SetupError(ValueError):
    pass


class WrongInput(SetupError):
    def __init__(self, input_id, message):
        super().__init__(message)
        self.input_id = input_id


class Cancelled(SetupError):
    pass


class ReadbackMismatch(SetupError):
    def __init__(self, path, identity):
        super().__init__(f"File readback is not yet consistent: {path.name}. Existing files were preserved; retry installation.")
        self.identity = identity


def emit(event, message="", **fields):
    print(json.dumps(dict(event=event, message=message, **fields)), flush=True)


def recomplauncher_report(event, message="", **fields):
    """RecompLauncher's UTF-8 progress protocol; never mix in GUI JSON."""
    message = " ".join(message.splitlines())
    if event == "progress":
        value = fields.get("progress")
        value = max(0.0, min(1.0, value)) if isinstance(value, (int, float)) else 0.0
        print(f"progress {value:.3f} {message}", flush=True)
    elif message:
        print(message, flush=True)


def require(condition, message):
    if not condition:
        raise SetupError(message)


def wine_mount_ancestor(part, info):
    """Wine reports Linux mount boundaries as Windows reparse points."""
    if sys.platform != "win32" or part not in DEFAULT_ROOT.parents:
        return False
    # Wine's Z: mapping itself can look like a link. Only the drive anchor
    # gets this exception. Directories below it still need a mount tag.
    mount = part.as_posix()[2:]
    if part.drive.upper() != "Z:" or mount not in ("/", "/var", "/var/home", "/home"):
        return False
    if mount != "/" and (not stat.S_ISDIR(info.st_mode) or
                         getattr(info, "st_reparse_tag", None) != 0xA0000003):
        return False
    if not hasattr(ctypes.windll.ntdll, "wine_get_version"):
        return False
    mount = mount.encode("ascii")
    try:
        with open(r"Z:\proc\self\mountinfo", "rb") as records:
            return any(line.split()[4:5] == [mount] for line in records)
    except OSError:
        return False


def no_links(path):
    """Reject links, allowing verified Wine mounts above the package."""
    path = Path(os.path.abspath(path))
    for part in (path, *path.parents):
        try:
            info = part.lstat()
        except FileNotFoundError:
            continue
        reparse = getattr(info, "st_file_attributes", 0) & 0x400
        if stat.S_ISLNK(info.st_mode) or reparse:
            require(wine_mount_ancestor(part, info),
                    f"Setup cannot use a linked or redirected path: {part} "
                    f"(tag {getattr(info, 'st_reparse_tag', 0):#x})")
    return path


def inside(root, relative):
    require(isinstance(relative, str) and relative and "\\" not in relative,
            "Invalid installation path.")
    no_links(root.joinpath(*relative.split("/")))
    target = disc.destination(root, relative)
    require(target != root, "Invalid installation destination.")
    return target


def read_json(path):
    no_links(path)
    require(path.is_file() and path.stat().st_size <= 8 * 1024 * 1024,
            f"Missing or invalid metadata: {path.name}")
    value = json.loads(path.read_text(encoding="utf-8-sig"))
    require(isinstance(value, dict), f"Invalid metadata: {path.name}")
    return value


def atomic_json(path, value):
    no_links(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp-" + uuid.uuid4().hex)
    try:
        with temporary.open("x", encoding="utf-8", newline="\n") as target:
            json.dump(value, target, indent=2)
            target.write("\n")
            target.flush()
            os.fsync(target.fileno())
        no_links(path)
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


@contextmanager
def source_file(path):
    path = no_links(path)
    require(path.is_file(), f"File not found: {path.name}")
    if os.name == "nt":
        import msvcrt
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        create = kernel.CreateFileW
        create.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                           ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
        create.restype = ctypes.c_void_p
        handle = create(str(path), 0x80000000, 1, None, 3, 0x200080, None)
        if handle == ctypes.c_void_p(-1).value:
            raise OSError(ctypes.get_last_error(), f"Cannot lock source for reading: {path.name}")
        try:
            descriptor = msvcrt.open_osfhandle(handle, os.O_RDONLY | os.O_BINARY)
        except BaseException:
            kernel.CloseHandle(ctypes.c_void_p(handle))
            raise
        stream = os.fdopen(descriptor, "rb")
    else:
        import fcntl
        descriptor = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
        stream = os.fdopen(descriptor, "rb")
    with stream:
        require(stat.S_ISREG(os.fstat(stream.fileno()).st_mode), "Source must be a regular file.")
        if os.name != "nt":
            # POSIX locks are advisory; the existing before/after fingerprints still detect source changes.
            fcntl.flock(stream.fileno(), fcntl.LOCK_SH | fcntl.LOCK_NB)
        yield stream


def fingerprint(stream):
    info = os.fstat(stream.fileno())
    return [info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns]


def digest(stream, cancel=lambda: None):
    stream.seek(0)
    result = hashlib.sha256()
    while data := stream.read(CHUNK):
        cancel()
        result.update(data)
    return result.hexdigest()


def file_hash(path, cancel=lambda: None):
    with source_file(path) as stream:
        return digest(stream, cancel)


class DirectReader:
    """Logical seek/read cursor over sector-aligned reads of one locked Windows file."""
    def __init__(self, stream, sector, read_at):
        self.stream, self.sector, self.read_at = stream, sector, read_at
        self.size = os.fstat(stream.fileno()).st_size
        self.position = 0
        self.closed = False

    def check_open(self):
        if self.closed:
            raise ValueError("I/O operation on closed direct reader.")

    def fileno(self):
        self.check_open()
        return self.stream.fileno()

    def tell(self):
        self.check_open()
        return self.position

    def seek(self, offset, whence=os.SEEK_SET):
        self.check_open()
        if whence not in (os.SEEK_SET, os.SEEK_CUR, os.SEEK_END):
            raise ValueError("Invalid seek origin.")
        position = offset + (self.position if whence == os.SEEK_CUR else self.size if whence == os.SEEK_END else 0)
        if position < 0:
            raise ValueError("Negative seek position.")
        self.position = position
        return position

    def read(self, count=-1):
        self.check_open()
        remaining = max(0, self.size - self.position)
        count = remaining if count < 0 else min(count, remaining)
        result = bytearray()
        while count:
            start = self.position // self.sector * self.sector
            prefix = self.position - start
            wanted = min(CHUNK, (prefix + count + self.sector - 1) // self.sector * self.sector)
            data = self.read_at(start, wanted)
            require(len(data) == min(wanted, self.size - start), "Direct file read was incomplete; source was preserved.")
            take = min(count, len(data) - prefix)
            result.extend(data[prefix:prefix + take])
            self.position += take
            count -= take
        return bytes(result)


class DirectAccessUnavailable(SetupError):
    def __init__(self, operation, code):
        self.winerror = code
        super().__init__(f"Windows direct file access is unavailable ({operation}): "
                         f"{ctypes.WinError(code)}. Use a supported local drive.")


@contextmanager
def direct_reader(stream, cancel=lambda: None):
    """Reopen the same locked file; no buffered fallback is permitted."""
    import msvcrt
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    reopen = kernel.ReOpenFile
    reopen.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]
    reopen.restype = ctypes.c_void_p
    info = kernel.GetFileInformationByHandleEx
    info.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32]
    info.restype = ctypes.c_int
    allocate = kernel.VirtualAlloc
    allocate.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_uint32, ctypes.c_uint32]
    allocate.restype = ctypes.c_void_p
    free = kernel.VirtualFree
    free.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_uint32]
    free.restype = ctypes.c_int
    read = kernel.ReadFile
    read.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32,
                     ctypes.POINTER(ctypes.c_uint32), ctypes.c_void_p]
    read.restype = ctypes.c_int
    seek = kernel.SetFilePointerEx
    seek.argtypes = [ctypes.c_void_p, ctypes.c_int64, ctypes.c_void_p, ctypes.c_uint32]
    seek.restype = ctypes.c_int
    close = kernel.CloseHandle
    close.argtypes = [ctypes.c_void_p]
    close.restype = ctypes.c_int
    cancel()
    original = msvcrt.get_osfhandle(stream.fileno())
    storage = (ctypes.c_uint32 * 7)()  # FILE_STORAGE_INFO, FileStorageInfo=0x10.
    if not info(original, 0x10, ctypes.byref(storage), ctypes.sizeof(storage)):
        raise DirectAccessUnavailable("FileStorageInfo", ctypes.get_last_error())
    sector, alignment = storage[0], max(storage[:4])
    require(sector and alignment and not sector & (sector - 1) and
            not alignment & (alignment - 1) and alignment <= CHUNK,
            "Storage alignment could not be verified. Existing files were preserved; retry installation.")
    handle = reopen(original, 0x80000000, 1, 0x20000000)  # GENERIC_READ, SHARE_READ, NO_BUFFERING.
    if handle == ctypes.c_void_p(-1).value:
        raise DirectAccessUnavailable("ReOpenFile", ctypes.get_last_error())
    allocation = None
    reader = None
    try:
        allocation = allocate(None, CHUNK + alignment - 1, 0x3000, 0x04)
        if not allocation:
            raise ctypes.WinError(ctypes.get_last_error())
        buffer = (allocation + alignment - 1) & ~(alignment - 1)
        def read_at(offset, wanted):
            cancel()
            if not seek(handle, offset, None, os.SEEK_SET):
                raise ctypes.WinError(ctypes.get_last_error())
            received = ctypes.c_uint32()
            if not read(handle, buffer, wanted, ctypes.byref(received), None):
                raise ctypes.WinError(ctypes.get_last_error())
            return ctypes.string_at(buffer, received.value)
        reader = DirectReader(stream, sector, read_at)
        yield reader
    finally:
        if reader:
            reader.closed = True
        if allocation:
            free(allocation, 0, 0x8000)
        close(handle)


def direct_hash(stream, cancel=lambda: None, output=None):
    with direct_reader(stream, cancel) as source:
        result = hashlib.sha256()
        while data := source.read(CHUNK):
            result.update(data)
            if output is not None:
                require(output.write(data) == len(data), "Incomplete staged recovery copy; original file was preserved.")
        return result.hexdigest()


@contextmanager
def iso_source(path, cancel=lambda: None):
    with source_file(path) as source, ExitStack() as readers:
        if os.name != "nt":
            yield source
            return
        try:
            reader = readers.enter_context(direct_reader(source, cancel))
        except DirectAccessUnavailable as error:
            # Only Wine's ERROR_CALL_NOT_IMPLEMENTED during ISO open. Never
            # substitute cached reads for independent verification or recovery.
            if error.winerror != 120 or not hasattr(ctypes.windll.ntdll, "wine_get_version"):
                raise
            cancel()
            identity = fingerprint(source)
            # Duplicate the locked descriptor, never reopen by filename.
            raw = readers.enter_context(os.fdopen(os.dup(source.fileno()), "rb", buffering=0))
            raw.seek(0)
            yield raw
            cancel()
            require(fingerprint(source) == identity, "ISO changed while reading; retry installation.")
        else:
            yield reader


def verify_file(path, expected, cancel=lambda: None):
    """Only a normal buffered read can pass; inconsistent reads never authorize replacement."""
    with source_file(path) as stream:
        cancel()
        identity = fingerprint(stream)
        normal = digest(stream, cancel)
        require(fingerprint(stream) == identity, f"File changed while checking {path.name}.")
        if normal == expected:
            return True
        if os.name != "nt":
            return False
        direct = direct_hash(stream, cancel)
        require(fingerprint(stream) == identity, f"File changed while checking {path.name}.")
        if direct != expected:
            require(direct == normal,
                    f"Inconsistent file readback: {path.name}. Existing files were preserved; retry installation.")
            return False
        # Keep the original no-write/no-delete handle open. A fresh normal stream
        # discards Python's own read buffer and proves the runtime read path works.
        with source_file(path) as fresh:
            require(fingerprint(fresh) == identity, f"File changed while checking {path.name}.")
            checked = digest(fresh, cancel)
            require(fingerprint(fresh) == identity, f"File changed while checking {path.name}.")
        if checked != expected:
            raise ReadbackMismatch(path, identity)
        return True


def shader_cache_ready(path):
    # The runtime appends newly encountered variants. The installed seed hash is not a permanent file identity.
    no_links(path)
    if not path.is_file() or path.stat().st_size < 33 or path.stat().st_size > 2 * 1024 ** 3:
        return False
    with path.open("rb") as source:
        header = source.read(32)
    return len(header) == 32 and header[:8] == struct.pack("<II", 0x4C495844, 2) and 0 < struct.unpack_from("<I", header, 24)[0] <= path.stat().st_size - 32


def native_binary(path, shared=False):
    """Reject Windows binaries and scripts at the Linux native execution boundary."""
    no_links(path)
    require(path.is_file(), f"Native Linux component is missing: {path.name}. Install the native Linux package.")
    with source_file(path) as source:
        size = os.fstat(source.fileno()).st_size
        header = source.read(64)
        require(len(header) == 64 and header[:7] == b"\x7fELF\x02\x01\x01",
                f"{path.name} is not a native Linux ELF64 binary. Windows binaries and Wine are not supported here.")
        kind, machine, version = struct.unpack_from("<HHI", header, 16)
        offset = struct.unpack_from("<Q", header, 32)[0]
        header_size, entry_size, count = struct.unpack_from("<HHH", header, 52)
        require(kind in ((3,) if shared else (2, 3)) and machine == 62 and version == 1 and
                header_size == 64 and entry_size == 56 and 0 < count <= 1024 and
                offset >= 64 and offset + count * entry_size <= size,
                f"{path.name} is not a supported Linux x86-64 {'shared library' if shared else 'executable'}.")
        source.seek(offset)
        loadable = False
        interpreter = None
        for _ in range(count):
            segment = source.read(entry_size)
            require(len(segment) == entry_size, f"{path.name} has a truncated ELF program header.")
            segment_type, _, file_offset, _, _, file_size, memory_size, _ = struct.unpack("<IIQQQQQQ", segment)
            if segment_type == 1:
                require(file_size <= memory_size and file_offset + file_size <= size,
                        f"{path.name} has an invalid ELF load segment.")
                loadable = True
            elif segment_type == 3:
                require(interpreter is None and 1 < file_size <= 4096 and file_offset + file_size <= size,
                        f"{path.name} has an invalid ELF interpreter.")
                position = source.tell()
                source.seek(file_offset)
                value = source.read(file_size)
                source.seek(position)
                require(value[-1:] == b"\0" and b"\0" not in value[:-1], f"{path.name} has an invalid ELF interpreter.")
                interpreter = os.fsdecode(value[:-1])
        require(loadable, f"{path.name} has no ELF load segments.")
    if not shared:
        require(os.access(path, os.X_OK), f"{path.name} is not executable. Restore its Linux executable permission.")
    return interpreter


def native_dependencies(root, paths):
    """Ask the real system loader to resolve/version-check dependencies without running entrypoints."""
    for name in ("libstdc++.so.6", "libgcc_s.so.1"):
        require(not inside(root, "lib/" + name).exists(),
                f"This Linux package contains an outdated private {name}. Replace it with the current native Linux package.")
    for path in paths:
        interpreter = native_binary(path)
        require(interpreter in ("/lib64/ld-linux-x86-64.so.2", "/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2"),
                f"{path.name} requires an unsupported Linux loader. Use the native glibc Linux package.")
        try:
            result = subprocess.run([interpreter, "--list", str(path)], env=child_environment(root),
                                    stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                    text=True, timeout=10)
        except (OSError, subprocess.TimeoutExpired) as error:
            raise SetupError(f"Could not check Linux dependencies for {path.name}: {error}") from error
        require(result.returncode == 0,
                f"Linux dependencies could not load for {path.name}. Use a system C++ runtime providing "
                "GLIBCXX_3.4.30, CXXABI_1.3.13 and GCC_4.2.0 or newer; keep the native package complete. "
                + (result.stderr or result.stdout).strip()[:4000])


def game_running(executable, *, exclude_pid=None):
    if LINUX:
        if not executable.exists():
            return False
        wanted = executable.stat()
        proc = Path("/proc")
        require(proc.is_dir(), "Cannot check running games: Linux /proc is unavailable.")
        for directory in proc.iterdir():
            if not directory.name.isdecimal():
                continue
            try:
                running = (directory / "exe").stat()
                if (running.st_dev, running.st_ino) == (wanted.st_dev, wanted.st_ino):
                    return True
                # Also reject a process whose executable was replaced while it was running.
                if os.readlink(directory / "exe").removesuffix(" (deleted)") == str(executable):
                    return True
            except (FileNotFoundError, ProcessLookupError):
                continue
            except PermissionError:
                try:
                    name = (directory / "comm").read_text().strip()
                except (FileNotFoundError, ProcessLookupError):
                    continue
                require(name != executable.name[:15], "Cannot inspect an existing game process. Close it before setup.")
        return False
    require(os.name == "nt", "This installer supports Windows and native Linux only.")
    from ctypes import wintypes
    class Entry(ctypes.Structure):
        _fields_ = [("size", wintypes.DWORD), ("usage", wintypes.DWORD), ("pid", wintypes.DWORD),
                    ("heap", ctypes.c_size_t), ("module", wintypes.DWORD), ("threads", wintypes.DWORD),
                    ("parent", wintypes.DWORD), ("priority", wintypes.LONG), ("flags", wintypes.DWORD),
                    ("exe", wintypes.WCHAR * 260)]
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel.Process32FirstW.argtypes = kernel.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(Entry)]
    kernel.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
    snapshot = kernel.CreateToolhelp32Snapshot(2, 0)
    require(snapshot != ctypes.c_void_p(-1).value, "Cannot check whether the game is running.")
    try:
        entry = Entry(); entry.size = ctypes.sizeof(entry)
        more = kernel.Process32FirstW(snapshot, ctypes.byref(entry))
        while more:
            if entry.pid != exclude_pid and entry.exe.casefold() == executable.name.casefold():
                process = kernel.OpenProcess(0x1000, False, entry.pid)
                require(process, "Cannot inspect an existing game process. Close it before setup.")
                try:
                    buffer = ctypes.create_unicode_buffer(32768); count = wintypes.DWORD(len(buffer))
                    require(kernel.QueryFullProcessImageNameW(process, 0, buffer, ctypes.byref(count)),
                            "Cannot identify an existing game process. Close it before setup.")
                    if os.path.normcase(os.path.abspath(buffer.value)) == os.path.normcase(str(executable)):
                        return True
                finally:
                    kernel.CloseHandle(process)
            more = kernel.Process32NextW(snapshot, ctypes.byref(entry))
        return False
    finally:
        kernel.CloseHandle(snapshot)


class ProcessJob:
    """The setup helper and its descendants die together on cancellation."""
    def __init__(self, process):
        self.handle = None
        self.group = None
        if os.name != "nt":
            require(os.getpgid(process.pid) == process.pid,
                    "Cannot safely supervise the installation helper process group.")
            self.group = process.pid
            return
        from ctypes import wintypes
        class Limits(ctypes.Structure):
            _fields_ = [("process_time", ctypes.c_int64), ("job_time", ctypes.c_int64), ("flags", wintypes.DWORD),
                        ("min_work", ctypes.c_size_t), ("max_work", ctypes.c_size_t), ("active", wintypes.DWORD),
                        ("affinity", ctypes.c_size_t), ("priority", wintypes.DWORD), ("scheduling", wintypes.DWORD)]
        class Extended(ctypes.Structure):
            _fields_ = [("basic", Limits), ("io", ctypes.c_uint64 * 6), ("memory", ctypes.c_size_t * 4)]
        self.kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        self.kernel.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
        self.kernel.CreateJobObjectW.restype = wintypes.HANDLE
        self.kernel.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
        self.kernel.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
        self.kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        self.handle = self.kernel.CreateJobObjectW(None, None)
        info = Extended(); info.basic.flags = 0x2000
        if not self.handle or not self.kernel.SetInformationJobObject(self.handle, 9, ctypes.byref(info), ctypes.sizeof(info)) or not self.kernel.AssignProcessToJobObject(self.handle, int(process._handle)):
            self.close()
            process.terminate(); process.wait()
            raise SetupError("Cannot safely supervise the installation helper process.")

    def close(self):
        if self.group is not None:
            # run_helper creates a private session. Kill remaining descendants even if its leader already exited.
            try:
                os.killpg(self.group, signal.SIGKILL)
            except ProcessLookupError:
                pass
            self.group = None
        if self.handle:
            self.kernel.CloseHandle(self.handle); self.handle = None


def expected_files():
    path = HERE / "disc_manifest.json"
    require(hashlib.sha256(path.read_bytes()).hexdigest() == MANIFEST_SHA,
            "The installer's disc manifest is damaged. Restore the complete launcher package.")
    value = read_json(path)
    require(value.get("schema") == 1 and value.get("title_id") == "534507EF", "Unsupported disc manifest.")
    files = value.get("files", [])
    require(isinstance(files, list) and 0 < len(files) < 10000, "Invalid disc manifest files.")
    result = {}
    for item in files:
        require(isinstance(item, dict) and isinstance(item.get("size"), int) and item["size"] >= 0 and
                re.fullmatch("[0-9a-f]{64}", item.get("sha256", "")), "Invalid expected file metadata.")
        disc.destination(Path.cwd(), item["path"])
        key = item["path"].casefold()
        require(key not in result, "Duplicate expected disc file.")
        result[key] = item
    require(result["default.xex"]["sha256"] == value["base_xex_sha256"], "Invalid executable manifest.")
    return result


class CheckedReader:
    def __init__(self, stream, check, progress=lambda count: None):
        self.stream, self.check, self.progress = stream, check, progress

    def read(self, count=-1):
        self.check()
        data = self.stream.read(count)
        self.progress(len(data))
        return data

    def seek(self, *args):
        return self.stream.seek(*args)


class Backend:
    def __init__(self, root, cancel_file=None, reporter=emit):
        require(os.name == "nt" or LINUX, "This installer supports Windows and native Linux only.")
        self.package = no_links(root)
        require(self.package.is_dir(), "The portable game folder does not exist.")
        managed = os.environ.get("RECOMPLAUNCHER_DATA") if os.environ.get("RECOMPLAUNCHER") == "1" else None
        self.root = self.package
        if managed:
            location = Path(managed)
            require(location.is_absolute() and ".." not in location.parts,
                    "RecompLauncher requires an absolute data directory.")
            self.root = no_links(location)
            require(self.root != self.root.parent and not self.package.is_relative_to(self.root)
                    and (not self.root.is_relative_to(self.package) or self.root == self.package / "recompdata"),
                    "RecompLauncher data must be separate from the program folder.")
            self.root.mkdir(parents=True, exist_ok=True)
        self.assets = inside(self.root, "assets")
        state, legacy = inside(self.root, "launcher"), inside(self.root, ".launcher")
        require(not (state.exists() and legacy.exists()),
                "Both launcher and .launcher folders exist. Keep the matching installation metadata together before continuing.")
        self.state = legacy if legacy.exists() else state
        require(not self.state.exists() or self.state.is_dir(), "The launcher metadata path must be a folder.")
        self.organized = False
        portable = inside(self.package, "launcher/portable.json") if managed else inside(self.state, "portable.json")
        if not LINUX and portable.exists():
            metadata = read_json(portable)
            layout = metadata.get("layout", 1)
            require(metadata.get("schema") == 1 and type(layout) is int and layout in (1, 2),
                    "Unsupported portable installation layout.")
            self.organized = layout == 2
        prefix = "game/" if self.organized else ""
        self.runtime_root = inside(self.root, "game") if self.organized else self.root
        if managed:
            self.runtime_root.mkdir(parents=True, exist_ok=True)
            self.state.mkdir(parents=True, exist_ok=True)
            if self.organized:
                marker = inside(self.state, "portable.json")
                if not marker.exists():
                    atomic_json(marker, dict(schema=1, layout=2))
                require(read_json(marker) == dict(schema=1, layout=2), "Invalid managed runtime layout.")
        self.runtime_path = prefix + RUNTIME
        self.game_code_path = prefix + GAME_CODE
        self.cache_path = prefix + "cache/shaders.bin"
        self.code_files = tuple(prefix + path for path in CODE_FILES)
        self.shader_path = "support/" + SHADER_PREP if self.organized else SHADER_PREP
        self.patcher_path = "support/" + PATCHER if self.organized else PATCHER
        self.report = reporter
        self.expected = expected_files()
        self.cancel_file = None
        if cancel_file:
            target = no_links(cancel_file)
            require(target.parent == self.state and CANCEL.fullmatch(target.name), "Invalid cancellation file.")
            self.cancel_file = target
        self.last_progress = 0.0

    def runtime_environment(self):
        env = child_environment(self.package)
        if self.package != self.root:
            env["C2_RUNTIME_DATA"] = str(self.runtime_root)
        return env

    def cancelled(self):
        if self.cancel_file:
            no_links(self.cancel_file)
            if self.cancel_file.exists():
                raise Cancelled("Installation cancelled. Your existing game and saves are unchanged.")

    def progress(self, phase, message, fraction=None, force=False):
        self.cancelled()
        now = time.monotonic()
        if force or now - self.last_progress >= .15:
            self.report("progress", message, phase=phase, progress=fraction)
            self.last_progress = now

    @contextmanager
    def lock(self):
        self.state.mkdir(parents=True, exist_ok=True)
        path = inside(self.state, "setup.lock")
        with path.open("a+b") as stream:
            if not path.stat().st_size:
                stream.write(b"0"); stream.flush()
            stream.seek(0)
            try:
                if os.name == "nt":
                    import msvcrt
                    msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
                else:
                    import fcntl
                    fcntl.flock(stream.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError as error:
                raise SetupError("Another installation is already running.") from error
            yield

    def discover(self, kind, selected=None):
        if selected:
            path = no_links(selected)
            require(kind != "iso" or path.is_dir() or path.suffix.lower() == ".iso",
                    "Select an ISO disc image or extracted game folder.")
            return path
        if kind == "iso":
            recorded = self.recorded_folder()
            if recorded is not None:
                return recorded
        if not self.assets.is_dir():
            return None
        candidates = []
        if kind == "iso" and self.is_disc_folder(self.assets):
            candidates.append(self.assets)
        for path in sorted(self.assets.iterdir(), key=lambda p: p.name.casefold()):
            if path.name.startswith("."):
                continue
            if kind == "iso" and self.is_disc_folder(path):
                candidates.append(no_links(path))
                continue
            candidate = kind == "iso" and path.suffix.lower() == ".iso"
            if kind == "tu" and path.is_file() and path.suffix.lower() != ".iso" and path.stat().st_size <= 64 * 1024 * 1024:
                with source_file(path) as source:
                    candidate = source.read(4) == b"LIVE"
            if candidate:
                no_links(path)
                if path.is_file():
                    candidates.append(path)
        require(len(candidates) <= 1, f"More than one {kind.upper()} source is in assets. Select the one to install.")
        return candidates[0] if candidates else None

    @staticmethod
    def is_disc_folder(path):
        no_links(path)
        return path.is_dir() and any(p.name.casefold() == "default.xex" for p in path.iterdir())

    def folder_source_path(self, name):
        require(isinstance(name, str) and name, "Invalid extracted source record.")
        path = Path(name)
        return no_links(path) if path.is_absolute() else inside(self.root, name)

    def recorded_folder(self):
        active_path = inside(self.state, "active.json")
        if not active_path.exists():
            return None
        try:
            active = read_json(active_path)
            require(GENERATION.fullmatch(active.get("game", "")), "Invalid installation record.")
            manifest_path = inside(self.root, active["game"] + "/.setup-manifest.json")
            require(verify_file(manifest_path, active.get("manifest_sha256"), self.cancelled), "Installed manifest changed.")
            manifest = read_json(manifest_path)
            if manifest.get("source_kind") == "folder":
                return self.folder_source_path(manifest.get("iso"))
        except Cancelled:
            raise
        except (OSError, ValueError, KeyError, TypeError):
            pass  # Broken installation metadata must not choose a source for repair.
        return None

    def inspect_folder(self, path):
        path = no_links(path)
        require(path.is_dir(), "Extracted game folder is missing. Select the folder containing default.xex.")
        directories, files = {}, {}
        for key, expected in self.expected.items():
            self.cancelled()
            current = path
            for part in expected["path"].split("/"):
                if current not in directories:
                    require(current.is_dir(), f"Extracted game folder is incomplete: {expected['path']}")
                    entries = {}
                    for child in current.iterdir():
                        folded = child.name.casefold()
                        require(folded not in entries, f"Ambiguous extracted file names in {current.name}.")
                        entries[folded] = child
                    directories[current] = entries
                child = directories[current].get(part.casefold())
                require(child is not None, f"Extracted game folder is incomplete: {expected['path']}")
                current = no_links(child)
            require(current.is_file() and current.stat().st_size == expected["size"],
                    f"Unsupported extracted file size: {expected['path']}")
            files[key] = dict(path=expected["path"], source=current, size=expected["size"], offset=0)
        require(verify_file(files["default.xex"]["source"], self.expected["default.xex"]["sha256"], self.cancelled),
                "This disc executable is not the supported Condemned 2 edition.")
        return files

    def inspect_iso(self, stream):
        total = os.fstat(stream.fileno()).st_size
        inventory = disc.inventory(CheckedReader(stream, self.cancelled), total)
        files = {item["path"].casefold(): item for item in inventory["entries"] if not item["directory"]}
        require(files.keys() == self.expected.keys(), "Unsupported disc edition or incomplete image: file list differs.")
        for key, item in files.items():
            disc.destination(self.assets, item["path"])
            require(item["size"] == self.expected[key]["size"], f"Unsupported disc file size: {item['path']}")
        xex = files["default.xex"]
        require(xex["size"] <= 64 * 1024 * 1024, "Invalid disc executable size.")
        raw = disc.read_at(stream, total, xex["offset"], xex["size"])
        require(hashlib.sha256(raw).hexdigest() == self.expected["default.xex"]["sha256"],
                "This disc executable is not the supported Condemned 2 edition.")
        return files

    def inspect_source(self, kind, selected=None):
        path = selected
        try:
            path = self.discover(kind, selected)
            if path is None:
                message = "Place your disc ISO or extracted game folder in assets, or select it." if kind == "iso" else "Place your title update in assets or select it."
                return dict(path="", valid=False, message=message)
            if kind == "iso" and path.is_dir():
                self.inspect_folder(path)
                return dict(path=str(path), kind="folder", valid=True, message="Extracted game folder found.")
            with (iso_source(path, self.cancelled) if kind == "iso" else source_file(path)) as stream:
                if kind == "iso":
                    self.inspect_iso(stream)
                else:
                    require(digest(stream, self.cancelled) == TU_SHA, "Unsupported title update SHA256.")
            return dict(path=str(path), valid=True, message="Supported source found.")
        except Cancelled:
            raise
        except (OSError, ValueError, KeyError) as error:
            return dict(path=str(path or ""), valid=False, message=str(error))

    def install_state(self, deep=False, *, game_only=False):
        active_path = inside(self.state, "active.json")
        if LINUX:
            try:
                native_dependencies(self.package, [inside(self.package, self.runtime_path)])
            except (OSError, ValueError) as error:
                return dict(ready=False, message=str(error))
        if not active_path.exists():
            return dict(ready=False, message="Install the game from your ISO or extracted folder and title update.")
        try:
            active = read_json(active_path)
            require(active.get("schema") == 1 and active.get("title_id") == "534507EF" and
                    GENERATION.fullmatch(active.get("game", "")), "Invalid active installation record.")
            game = inside(self.root, active["game"])
            manifest_path = inside(game, ".setup-manifest.json")
            require(verify_file(manifest_path, active.get("manifest_sha256"), self.cancelled), "Installed manifest changed.")
            manifest = read_json(manifest_path)
            expected = {key: dict(value) for key, value in self.expected.items()}
            expected["default.xex"]["sha256"] = UPDATED_SHA
            listed = manifest.get("files", [])
            require(isinstance(listed, list) and len(listed) == len(expected), "Incomplete installed file list.")
            seen = set()
            for index, item in enumerate(listed):
                require(isinstance(item, dict) and isinstance(item.get("path"), str), "Invalid installed file entry.")
                key = item["path"].casefold()
                require(key in expected and key not in seen and item.get("sha256") == expected[key]["sha256"], "Installed file list differs.")
                seen.add(key)
                path = inside(game, item["path"])
                require(path.is_file() and path.stat().st_size == item.get("size"), f"Installed file is missing or changed: {item['path']}")
                if key != "default.xex":
                    require(item["size"] == expected[key]["size"], "Invalid installed file size.")
                if deep or game_only or path.stat().st_mtime_ns != item.get("mtime_ns"):
                    self.progress("checking", f"Checking {item['path']}", index / len(listed))
                    require(verify_file(path, item["sha256"], self.cancelled), f"Installed file failed verification: {item['path']}")
            prepared = manifest.get("prepared", [])
            require(isinstance(prepared, list) and len(prepared) == 3 and
                    all(isinstance(item, dict) for item in prepared) and
                    {item.get("path") for item in prepared} == {self.runtime_path, self.game_code_path, self.cache_path},
                    "Installation preparation is incomplete.")
            require(manifest.get("schema") == 1 and manifest.get("title_id") == "534507EF",
                    "Installation preparation is incomplete.")
            if game_only:
                return dict(ready=True, game=active["game"], message="Installed game data verified.")
            for item in prepared:
                path = inside(self.package if item["path"] == self.runtime_path else self.root, item["path"])
                if item["path"] == self.cache_path:
                    require(shader_cache_ready(path), "Shader cache is missing or needs preparation.")
                    continue
                require(path.is_file() and path.stat().st_size == item["size"], f"Prepared file is missing: {item['path']}")
                require(verify_file(path, item["sha256"], self.cancelled), f"Prepared file changed: {item['path']}")
                if LINUX:
                    native_binary(path, shared=item["path"] == self.game_code_path)
            return dict(ready=True, game=active["game"], message="Ready to play.")
        except Cancelled:
            raise
        except (OSError, ValueError, KeyError, TypeError) as error:
            return dict(ready=False, message=f"Installation needs repair: {error}")

    def status(self, iso=None, tu=None, deep=False):
        installed = self.install_state(deep)
        result = dict(installed, iso=self.inspect_source("iso", iso), tu=self.inspect_source("tu", tu))
        self.report("status", **result)
        return result

    def recover_import(self):
        import_record = self.state / "import.json"
        if import_record.exists():
            prior = read_json(import_record)
            name = prior.get("temporary", "")
            require(prior.get("schema") == 1 and re.fullmatch(r"assets/\.import-[0-9a-f]{32}", name), "Invalid interrupted source-copy record.")
            inside(self.root, name).unlink(missing_ok=True)
            import_record.unlink()

    def import_source(self, source, stream, kind):
        self.assets.mkdir(parents=True, exist_ok=True)
        target = inside(self.root, "assets/" + source.name)
        self.recover_import()
        import_record = self.state / "import.json"
        if source == target:
            return target
        if target.exists():
            with (iso_source(target, self.cancelled) if kind == "iso" else source_file(target)) as prior:
                require(os.fstat(prior.fileno()).st_size == os.fstat(stream.fileno()).st_size and
                        digest(prior, self.cancelled) == digest(stream, self.cancelled),
                        f"assets already contains a different {source.name}. Rename the new source and retry.")
            return target
        total = os.fstat(stream.fileno()).st_size
        temporary = inside(self.root, "assets/.import-" + uuid.uuid4().hex)
        atomic_json(import_record, dict(schema=1, temporary=temporary.relative_to(self.root).as_posix()))
        try:
            stream.seek(0)
            copied = hashlib.sha256()
            with temporary.open("xb") as output:
                done = 0
                while chunk := stream.read(CHUNK):
                    self.cancelled(); output.write(chunk); copied.update(chunk); done += len(chunk)
                    self.progress("importing", f"Copying {source.name} into assets", done / max(total, 1))
                output.flush(); os.fsync(output.fileno())
            self.progress("validating", f"Verifying copied {source.name}", force=True)
            require(verify_file(temporary, copied.hexdigest(), self.cancelled),
                    f"Copied {source.name} failed readback verification. The original source was preserved; retry the copy.")
            no_links(target)
            disc.publish_noreplace(temporary, target)
            return target
        finally:
            temporary.unlink(missing_ok=True)
            import_record.unlink(missing_ok=True)

    def run_helper(self, command, phase, log_path):
        self.progress(phase, "Preparing " + phase, force=True)
        # ShaderPrep supplies its own ExeDir for the transactional --output folder.
        # Only the game compiler and multiplayer builder should write into runtime_root.
        env = self.runtime_environment() if phase == "compiling" else child_environment(self.package)
        flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
        process = subprocess.Popen([str(part) for part in command], cwd=self.runtime_root, env=env,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=flags,
                                   start_new_session=os.name != "nt")
        job = ProcessJob(process)
        lines = queue.Queue(maxsize=128)
        def reader():
            with process.stdout:
                while line := process.stdout.readline(16384):
                    lines.put(line)
            lines.put(None)
        threading.Thread(target=reader, daemon=True).start()
        last_output = time.monotonic()
        first_fraction = True
        try:
            with log_path.open("ab") as log:
                while True:
                    self.cancelled()
                    try:
                        line = lines.get(timeout=.1)
                    except queue.Empty:
                        require(time.monotonic() - last_output < 15 * 60, "Preparation stopped responding. Retry the installation.")
                        continue
                    if line is None:
                        break
                    last_output = time.monotonic(); log.write(line); log.flush()
                    text = line.decode("utf-8", errors="replace").strip()
                    try:
                        value = json.loads(text)
                        total, done = value.get("total", 0), value.get("completed", value.get("done", 0))
                        fraction = done / total if isinstance(total, (int, float)) and total > 0 and isinstance(done, (int, float)) else None
                        message = value.get("message", "Preparing game code" if value.get("stage") else text)
                        self.progress(phase, str(message)[:4096], fraction,
                                      force=fraction is not None and (first_fraction or fraction >= 1))
                        if fraction is not None:
                            first_fraction = False
                    except (ValueError, AttributeError, TypeError):
                        self.progress(phase, text[:4096])
                while process.poll() is None:
                    self.cancelled()
                    require(time.monotonic() - last_output < 15 * 60, "Preparation stopped responding. Retry the installation.")
                    try:
                        process.wait(timeout=.1)
                    except subprocess.TimeoutExpired:
                        pass
                require(process.returncode == 0, f"{phase.capitalize()} failed. See {log_path.relative_to(self.root)} and retry.")
        finally:
            job.close()
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill(); process.wait()

    def pending_stage(self):
        pending = self.state / "pending.json"
        if pending.exists():
            value = read_json(pending)
            if value.get("phase") != "complete":
                relative = value.get("game", "")
                require(GENERATION.fullmatch(relative), "Invalid interrupted installation record.")
                stage = inside(self.root, relative)
                owner = read_json(stage / ".setup-owner.json")
                require(owner == dict(schema=1, product="Condemned2", transaction=stage.name), "Interrupted stage is not owned by this installer.")
                active = self.state / "active.json"
                require(not active.exists() or read_json(active).get("game") != relative, "Interrupted stage is already active.")
                return relative, stage
        transaction = uuid.uuid4().hex
        relative = "assets/.installed/" + transaction
        stage = inside(self.root, relative)
        stage.mkdir(parents=True)
        atomic_json(stage / ".setup-owner.json", dict(schema=1, product="Condemned2", transaction=transaction))
        atomic_json(pending, dict(schema=1, game=relative, phase="extracting"))
        return relative, stage

    def verify_staged(self, stage, path, expected):
        try:
            return verify_file(path, expected, self.cancelled)
        except ReadbackMismatch as mismatch:
            identity = mismatch.identity
        # Only known assets in this pending, uncommitted generation may be recreated.
        stage, path = no_links(stage), no_links(path)
        relative = stage.relative_to(self.root).as_posix()
        pending = read_json(self.state / "pending.json")
        require(GENERATION.fullmatch(relative) and pending.get("game") == relative and
                pending.get("phase") == "extracting", "Readback recovery requires the pending installation stage.")
        require(read_json(stage / ".setup-owner.json") == dict(schema=1, product="Condemned2", transaction=stage.name),
                "Readback recovery stage is not owned by this installer.")
        active = self.state / "active.json"
        require(not active.exists() or read_json(active).get("game") != relative,
                "Readback recovery cannot modify the active installation.")
        name = path.relative_to(stage).as_posix()
        allowed = {item["path"]: item["sha256"] for key, item in self.expected.items() if key != "default.xex"}
        allowed.update({".setup/base/default.xex": self.expected["default.xex"]["sha256"],
                        ".setup/update/default.xexp": PATCH_SHA, "default.xex": UPDATED_SHA})
        require(allowed.get(name) == expected and inside(stage, name) == path,
                "Readback recovery is limited to expected staged game assets.")
        require(shutil.disk_usage(stage).free >= identity[2] + CHUNK,
                "Not enough free space for a verified recovery copy. The original file was preserved.")
        folder = inside(stage, ".setup/readback-recovery/" + uuid.uuid4().hex)
        folder.mkdir(parents=True)
        replacement, original = folder / "replacement", folder / "original"
        atomic_json(folder / "record.json", dict(schema=1, path=name, sha256=expected, identity=identity))
        moved = published = False
        try:
            with source_file(path) as source:
                require(fingerprint(source) == identity, "Staged file changed before readback recovery.")
                self.progress("checking", f"Recovering the readback of {name}", force=True)
                with replacement.open("xb") as output:
                    require(direct_hash(source, self.cancelled, output) == expected,
                            "Recovery source failed verification; original file was preserved.")
                    output.flush(); os.fsync(output.fileno())
                # A replacement must work through normal runtime reads, with no fallback.
                require(file_hash(replacement, self.cancelled) == expected,
                        "Recovery copy failed normal readback; original file was preserved.")
                require(fingerprint(source) == identity, "Staged file changed during readback recovery.")
                with source_file(replacement) as copy:
                    replacement_identity = fingerprint(copy)
                self.cancelled()
            # The source lock denies rename on Windows. Close it only after proving
            # the copy, then retain the old inode and check it again before publishing.
            disc.publish_noreplace(path, original)
            moved = True
            with source_file(original) as source:
                # Moving across directories updates ctime; volume, inode, size and
                # modification time must still identify the locked source we copied.
                require(fingerprint(source)[:4] == identity[:4], "Staged file changed before recovery publication.")
            self.cancelled()
            disc.publish_noreplace(replacement, path)
            published = True
            require(file_hash(path, self.cancelled) == expected,
                    "Recovered file failed normal readback; installation was not activated.")
            return True
        except BaseException:
            if published:
                with source_file(path) as copy:
                    require(fingerprint(copy)[:4] == replacement_identity[:4],
                            "Recovery destination changed; the original remains in readback-recovery.")
                disc.publish_noreplace(path, replacement)
            if moved and not path.exists():
                disc.publish_noreplace(original, path)
                with source_file(path) as restored:
                    require(fingerprint(restored)[:4] == identity[:4],
                            "Recovery rollback changed; the replacement remains in readback-recovery.")
                replacement.unlink(missing_ok=True)
            raise
        finally:
            if not moved:
                replacement.unlink(missing_ok=True)

    def recover_commit(self):
        path = self.state / "pending.json"
        if not path.exists():
            return
        record = read_json(path)
        if record.get("phase") != "committing":
            return
        relative = record.get("game", "")
        require(GENERATION.fullmatch(relative), "Invalid interrupted commit record.")
        stage = inside(self.root, relative)
        require(read_json(stage / ".setup-owner.json") == dict(schema=1, product="Condemned2", transaction=stage.name), "Unowned interrupted installation.")
        require(record.get("cache", "cache/shaders.bin") == self.cache_path,
                "Installation layout changed during shader recovery.")
        cache = inside(self.root, self.cache_path)
        backup = inside(stage, ".setup/previous-shaders.bin")
        active = self.state / "active.json"
        if self.transaction_committed(record):
            require(shader_cache_ready(cache), "Committed shader cache is invalid; repair is required.")
            if "new_manifest" in record:
                require(verify_file(stage / ".setup-manifest.json", record["new_manifest"]),
                        "Committed installation manifest changed.")
            atomic_json(path, dict(schema=1, game=relative, phase="complete"))
            return
        require(verify_file(active, record.get("previous_active")) if active.exists() else record.get("previous_active") is None,
                "Active installation changed during recovery.")
        current = next((expected for expected in (record.get("new_cache"), record.get("old_cache"))
                        if expected is not None and verify_file(cache, expected)), None) if cache.exists() else None
        require(not cache.exists() or current is not None, "Shader cache changed during recovery; nothing was overwritten.")
        # A runtime update retains the game directory, but its manifest still
        # changes atomically with the active pointer. Restore it before code.
        if "previous_manifest" in record:
            manifest = inside(stage, ".setup-manifest.json")
            saved = inside(stage, ".setup/previous-manifest.json")
            require(not manifest.exists() or any(verify_file(manifest, value) for value in
                    (record["previous_manifest"], record.get("new_manifest"))),
                    "Installation manifest changed during recovery; nothing was overwritten.")
            if saved.exists():
                require(verify_file(saved, record["previous_manifest"]), "Manifest backup changed during recovery.")
                os.replace(saved, manifest)
            else:
                require(verify_file(manifest, record["previous_manifest"]),
                        "Previous installation manifest is missing; recovery stopped safely.")
        if backup.exists():
            require(verify_file(backup, record.get("old_cache")), "Shader backup changed during recovery.")
            os.replace(backup, cache)
        elif record.get("old_cache") is not None:
            require(current == record["old_cache"], "The previous shader cache is missing; recovery stopped safely.")
        elif cache.exists():
            cache.unlink()
        atomic_json(path, dict(schema=1, game=relative,
                              phase="complete" if "previous_manifest" in record else "extracting"))

    def transaction_committed(self, record):
        active = self.state / "active.json"
        if not active.exists():
            return False
        value = read_json(active)
        if value.get("game") != record["game"]:
            return False
        if "commit_id" not in record:
            require(not any(name in record for name in ("new_manifest", "previous_manifest", "staged_manifest", "scratch")),
                    "Installation commit identity is missing; recovery stopped safely.")
            return True  # Recovery of older, separate-generation installs.
        identity = record["commit_id"]
        require(isinstance(identity, str) and re.fullmatch(r"[0-9a-f]{32}", identity),
                "Invalid installation commit identity.")
        return value.get("commit_id") == identity

    def commit(self, stage, relative, cache_source, manifest_path):
        cache = inside(self.root, self.cache_path); cache.parent.mkdir(parents=True, exist_ok=True)
        backup = inside(stage, ".setup/previous-shaders.bin")
        require(not backup.exists(), "An earlier shader backup still needs recovery.")
        active = self.state / "active.json"
        code_record = read_json(self.state / "code.json")
        require(code_record.get("game") == relative, "Code and installation transactions differ.")
        record = dict(schema=1, game=relative, phase="committing", cache=self.cache_path, new_cache=file_hash(cache_source, self.cancelled),
                      old_cache=file_hash(cache, self.cancelled) if cache.exists() else None,
                      previous_active=file_hash(active, self.cancelled) if active.exists() else None,
                      commit_id=code_record["commit_id"], new_manifest=file_hash(manifest_path, self.cancelled))
        reuse = manifest_path != stage / ".setup-manifest.json"
        if reuse:
            require(active.exists() and read_json(active).get("game") == relative,
                    "Runtime update installation changed.")
            record["previous_manifest"] = read_json(active).get("manifest_sha256")
            require(verify_file(stage / ".setup-manifest.json", record["previous_manifest"], self.cancelled),
                    "Previous installation manifest changed.")
            require(not inside(stage, ".setup/previous-manifest.json").exists(),
                    "An earlier manifest backup still needs recovery.")
        self.cancelled()
        atomic_json(self.state / "pending.json", record)
        try:
            # No cancellation between these journalled commit operations; recovery restores the prior cache if interrupted.
            if cache.exists():
                os.replace(cache, backup)
            os.replace(cache_source, cache)
            if reuse:
                os.replace(stage / ".setup-manifest.json", stage / ".setup/previous-manifest.json")
                os.replace(manifest_path, stage / ".setup-manifest.json")
            atomic_json(active, dict(schema=1, title_id="534507EF", game=relative,
                                     manifest_sha256=record["new_manifest"], commit_id=record["commit_id"]))
            atomic_json(self.state / "pending.json", dict(schema=1, game=relative, phase="complete"))
        except BaseException:
            self.recover_commit()
            raise

    def recover_code(self):
        journal = self.state / "code.json"
        if not journal.exists():
            return
        record = read_json(journal)
        relative = record.get("game", "")
        require(record.get("schema") == 1 and GENERATION.fullmatch(relative), "Invalid code recovery record.")
        stage = inside(self.root, relative)
        require(read_json(stage / ".setup-owner.json") == dict(schema=1, product="Condemned2", transaction=stage.name),
                "Unowned code recovery folder.")
        active = self.state / "active.json"
        if self.transaction_committed(record):
            journal.unlink()  # The new code and installation were committed together.
            return
        require(verify_file(active, record.get("previous_active")) if active.exists() else record.get("previous_active") is None,
                "Active installation changed during code recovery.")
        entries = record.get("files")
        require(isinstance(entries, list) and len(entries) == len(self.code_files) and
                all(isinstance(item, dict) for item in entries) and
                [item.get("path") for item in entries] == list(self.code_files), "Invalid code recovery file list.")
        staged_manifest = inside(stage, ".setup/runtime-manifest.json")
        if "staged_manifest" in record and staged_manifest.exists():
            require(verify_file(staged_manifest, record["staged_manifest"]),
                    "Staged runtime manifest changed during recovery.")
        scratch = record.get("scratch", {})
        require(isinstance(scratch, dict) and len(scratch) <= 2 and
                all(isinstance(name, str) and re.fullmatch(r"\.setup/shaders-[0-9a-f]{32}/(?:shader-preparation\.json|cache/shaders\.bin)", name)
                    and isinstance(sha, str) and re.fullmatch(r"[0-9a-f]{64}", sha) for name, sha in scratch.items()),
                "Invalid runtime preparation scratch record.")
        for name, sha in scratch.items():
            target = inside(stage, name)
            require(not target.exists() or verify_file(target, sha), "Runtime preparation scratch file changed.")
        if record.get("restored") is True:
            for item in entries:
                target = inside(self.root, item["path"])
                require(not target.exists() if item.get("sha256") is None else verify_file(target, item["sha256"]),
                        "Restored code changed before recovery cleanup.")
        else:
            # Validate every backup before restoring any file. Copies keep recovery repeatable after interruption.
            for index, item in enumerate(entries):
                if item.get("sha256") is not None:
                    require(verify_file(inside(stage, f".setup/code-backup/{index}"), item["sha256"]), "Code backup changed.")
            for index, item in enumerate(entries):
                target = inside(self.root, item["path"])
                if item.get("sha256") is None:
                    target.unlink(missing_ok=True)
                else:
                    backup = inside(stage, f".setup/code-backup/{index}")
                    target.parent.mkdir(parents=True, exist_ok=True)
                    temporary = target.with_name(target.name + ".restore-" + uuid.uuid4().hex)
                    try:
                        shutil.copy2(backup, temporary)
                        require(verify_file(temporary, item["sha256"]), "Restored code failed readback verification; recovery can be retried.")
                        os.replace(temporary, target)
                    finally:
                        temporary.unlink(missing_ok=True)
            if scratch:
                record["restored"] = True
                atomic_json(journal, record)
        if "staged_manifest" in record:
            staged_manifest.unlink(missing_ok=True)
        for name in scratch:
            inside(stage, name).unlink(missing_ok=True)
        for name in sorted({parent.as_posix() for name in scratch for parent in Path(name).parents
                            if parent.as_posix() not in (".", ".setup")}, key=len, reverse=True):
            folder = inside(stage, name)
            if folder.exists() and not any(folder.iterdir()): folder.rmdir()
        if scratch:
            for index, item in enumerate(entries):
                if item.get("sha256") is not None:
                    backup = inside(stage, f".setup/code-backup/{index}")
                    if backup.exists():
                        require(verify_file(backup, item["sha256"]), "Code backup changed before cleanup.")
                        backup.unlink()
            folder = inside(stage, ".setup/code-backup")
            if folder.exists() and not any(folder.iterdir()): folder.rmdir()
        journal.unlink()

    @contextmanager
    def code_transaction(self, stage, relative, *, scratch=None):
        entries, created = [], []
        active, journal = self.state / "active.json", self.state / "code.json"
        previous_active = file_hash(active, self.cancelled) if active.exists() else None
        commit_id = uuid.uuid4().hex
        require(not journal.exists(), "Code recovery is still pending.")
        try:
            for index, name in enumerate(self.code_files):
                source = inside(self.root, name)
                sha = None
                if source.exists():
                    backup = inside(stage, f".setup/code-backup/{index}")
                    backup.parent.mkdir(parents=True, exist_ok=True)
                    copied = hashlib.sha256()
                    with source_file(source) as stream, backup.open("xb" if scratch else "wb") as target:
                        if scratch: created.append((backup, copied))
                        while chunk := stream.read(CHUNK):
                            self.cancelled(); target.write(chunk); copied.update(chunk)
                        target.flush(); os.fsync(target.fileno())
                    shutil.copystat(source, backup)
                    sha = copied.hexdigest()
                    require(verify_file(backup, sha, self.cancelled), "Code backup failed readback verification.")
                entries.append(dict(path=name, sha256=sha))
            atomic_json(journal, dict(schema=1, game=relative, files=entries, commit_id=commit_id,
                                      scratch=scratch or {}, previous_active=previous_active))
        except BaseException:
            # Publication may have succeeded immediately before an I/O error.
            # In that case use the journal, never discard its backup authority.
            if journal.exists():
                require(read_json(journal).get("commit_id") == commit_id, "Code recovery transaction changed.")
                self.recover_code()
                raise
            # A cancelled backup has no recovery authority yet. Remove only
            # bytes this call exclusively created and can still identify.
            for backup, copied in created:
                try:
                    if verify_file(backup, copied.hexdigest()): backup.unlink()
                except (OSError, ValueError):
                    pass
            folder = inside(stage, ".setup/code-backup")
            if scratch and folder.is_dir() and not any(folder.iterdir()): folder.rmdir()
            raise
        try:
            yield
        finally:
            self.recover_code()

    def check_publication(self):
        """Fail before large imports if this mount cannot safely publish installation files."""
        no_links(self.assets).mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=self.assets, prefix=".publish-check-", delete=False) as probe:
            source = Path(probe.name)
        target = source.with_name(source.name + ".ready")
        published = False
        try:
            disc.publish_noreplace(source, target)
            published = True
        finally:
            source.unlink(missing_ok=True)
            if published:
                target.unlink(missing_ok=True)

    def temporary_files(self, stage, shader_output):
        """Record only installer-created scratch files, before committing their generation."""
        files = {".setup/base/default.xex": self.expected["default.xex"]["sha256"],
                 ".setup/update/default.xexp": PATCH_SHA}
        for name in ("shader-preparation.json", "cache/shaders.bin"):
            path = inside(shader_output, name)
            files[path.relative_to(stage).as_posix()] = file_hash(path, self.cancelled)
        for index, entry in enumerate(read_json(self.state / "code.json")["files"]):
            if entry["sha256"] is not None:
                files[f".setup/code-backup/{index}"] = entry["sha256"]
        cache = inside(self.root, self.cache_path)
        if cache.exists():
            files[".setup/previous-shaders.bin"] = file_hash(cache, self.cancelled)
        return files

    def cleanup_installed(self):
        """Called under the setup lock only after the active installation is verified.

        Content is checked before removal. Metadata remains until the directory is
        empty; the small journal makes its final removals retryable after interruption.
        Unknown or changed files are never part of the deletion plan.
        """
        retained = []
        journal_path = self.state / "cleanup.json"
        try:
            active_path = self.state / "active.json"
            active = read_json(active_path)
            current = active.get("game", "")
            require(GENERATION.fullmatch(current), "Invalid active installation for cleanup.")
            active_hash = file_hash(active_path)
            require(not (self.state / "code.json").exists(), "Code recovery is pending.")
            pending_path = self.state / "pending.json"
            if pending_path.exists():
                pending = read_json(pending_path)
                require(pending.get("phase") == "complete" and pending.get("game") == current,
                        "Installation recovery is pending.")
            journal = read_json(journal_path) if journal_path.exists() else dict(schema=1, generations={})
            records = journal.get("generations")
            require(journal.get("schema") == 1 and isinstance(records, dict) and len(records) <= 1024 and
                    all(GENERATION.fullmatch(name) and name != current and isinstance(value, dict) and
                        set(value) == {"manifest_sha256", "owner_sha256"} and
                        all(isinstance(sha, str) and re.fullmatch(r"[0-9a-f]{64}", sha) for sha in value.values())
                        for name, value in records.items()), "Invalid cleanup recovery record.")
            installed = inside(self.root, "assets/.installed")
            candidates = list(installed.iterdir())
            require(len(candidates) <= 1024, "Too many installation folders for automatic cleanup.")
            names = sorted({path.relative_to(self.root).as_posix() for path in candidates
                            if GENERATION.fullmatch(path.relative_to(self.root).as_posix())} | set(records))
            for relative in names:
                try:
                    self.cancelled()
                    stage = inside(self.root, relative)
                    require(verify_file(active_path, active_hash), "Active installation changed during cleanup.")
                    owner_path, manifest_path = stage / ".setup-owner.json", stage / ".setup-manifest.json"
                    record = records.get(relative)
                    if record is not None and not manifest_path.exists():
                        # Only a previously journalled final metadata removal may resume here.
                        if stage.exists():
                            require({p.name for p in stage.iterdir()} <= {".setup-owner.json"},
                                    "Cleanup metadata is missing but other files remain.")
                            if owner_path.exists():
                                require(read_json(owner_path) == dict(schema=1, product="Condemned2", transaction=stage.name)
                                        and owner_path.stat().st_nlink == 1 and
                                        verify_file(owner_path, record.get("owner_sha256")), "Cleanup ownership changed.")
                                owner_path.unlink()
                            stage.rmdir()
                        del records[relative]; atomic_json(journal_path, journal)
                        continue
                    require(read_json(owner_path) == dict(schema=1, product="Condemned2", transaction=stage.name),
                            "Folder is not owned by this installer.")
                    manifest = read_json(manifest_path)
                    manifest_hash, owner_hash = file_hash(manifest_path), file_hash(owner_path)
                    require(relative != current or manifest_hash == active.get("manifest_sha256"),
                            "Active installation manifest changed.")
                    if record is not None:
                        require(record == dict(manifest_sha256=manifest_hash, owner_sha256=owner_hash),
                                "Cleanup metadata changed.")
                    expected = {item["path"]: item["sha256"] for item in self.expected.values()}
                    expected["default.xex"] = UPDATED_SHA
                    entries = manifest.get("files")
                    require(manifest.get("schema") == 1 and manifest.get("title_id") == "534507EF" and
                            isinstance(entries, list) and len(entries) == len(expected) and
                            all(isinstance(item, dict) and expected.get(item.get("path")) == item.get("sha256")
                                and item.get("path") in expected for item in entries) and
                            len({item["path"] for item in entries}) == len(expected), "Installed file list differs.")
                    allowed = {} if relative == current else dict(expected)
                    allowed.update({".setup/base/default.xex": self.expected["default.xex"]["sha256"],
                                    ".setup/update/default.xexp": PATCH_SHA})
                    temporary = manifest.get("temporary", {})
                    require(isinstance(temporary, dict) and len(temporary) <= 128, "Invalid temporary file record.")
                    for name, sha in temporary.items():
                        require(isinstance(sha, str) and re.fullmatch(r"[0-9a-f]{64}", sha) and
                                (name in (".setup/base/default.xex", ".setup/update/default.xexp", ".setup/previous-shaders.bin", ".setup/previous-manifest.json") or
                                 re.fullmatch(r"\.setup/code-backup/[0-2]", name) or
                                 re.fullmatch(r"\.setup/shaders-[0-9a-f]{32}/(?:shader-preparation\.json|cache/shaders\.bin)", name)) and
                                (name not in allowed or allowed[name] == sha), "Invalid temporary file path or hash.")
                        allowed[name] = sha
                    known_dirs = {parent.as_posix() for name in allowed for parent in Path(name).parents if parent != Path(".")}
                    # Preflight the complete tree without following links, before deleting anything.
                    directories, files, todo = [], [], [stage]
                    while todo:
                        folder = todo.pop()
                        for path in no_links(folder).iterdir():
                            no_links(path); info = path.stat()
                            require(len(directories) + len(files) < 4096, "Installation has too many files for cleanup.")
                            if stat.S_ISDIR(info.st_mode):
                                directories.append(path); todo.append(path)
                            else:
                                require(stat.S_ISREG(info.st_mode) and info.st_nlink == 1, "Linked or special file prevents cleanup.")
                                files.append(path)
                    deletions = []
                    for index, path in enumerate(files):
                        name = path.relative_to(stage).as_posix()
                        if name not in allowed:
                            continue
                        self.progress("checking", "Checking completed installation files for cleanup", index / max(len(files), 1))
                        with source_file(path) as stream:
                            identity = fingerprint(stream)
                            matches = digest(stream, self.cancelled) == allowed[name]
                            require(fingerprint(stream) == identity, "File changed during cleanup verification.")
                        if matches:
                            deletions.append((name, identity))
                    if relative != current and record is None:
                        records[relative] = dict(manifest_sha256=manifest_hash, owner_sha256=owner_hash)
                        atomic_json(journal_path, journal)
                    for name, identity in deletions:
                        self.cancelled()
                        path = inside(stage, name)
                        with source_file(path) as stream:
                            require(fingerprint(stream) == identity and os.fstat(stream.fileno()).st_nlink == 1,
                                    "File changed before cleanup removal.")
                        no_links(path).unlink()
                    for folder in sorted(directories, key=lambda path: len(path.parts), reverse=True):
                        if folder.relative_to(stage).as_posix() in known_dirs and not any(no_links(folder).iterdir()):
                            folder.rmdir()
                    remaining = {p.name for p in stage.iterdir()}
                    if relative == current:
                        if (stage / ".setup").exists():
                            retained.append(f"{relative}/.setup (unrecognized or changed temporary files)")
                    elif remaining == {".setup-owner.json", ".setup-manifest.json"}:
                        require(verify_file(manifest_path, manifest_hash) and verify_file(owner_path, owner_hash),
                                "Cleanup metadata changed before removal.")
                        manifest_path.unlink(); owner_path.unlink(); stage.rmdir()
                        del records[relative]; atomic_json(journal_path, journal)
                    else:
                        retained.append(f"{relative} (unrecognized or changed files)")
                except Cancelled:
                    retained.append("cleanup paused; remaining files will be checked on the next Play")
                    break
                except (OSError, ValueError, KeyError, TypeError) as error:
                    retained.append(f"{relative} ({error})")
            if not records:
                journal_path.unlink(missing_ok=True)
        except (OSError, ValueError, KeyError, TypeError) as error:
            retained.append(str(error))
        return retained

    def cleanup_message(self, message):
        retained = self.cleanup_installed()
        if retained:
            message += " Cleanup retained: " + "; ".join(retained[:3])
            if len(retained) > 3:
                message += f"; and {len(retained) - 3} more folders."
            message += " Unrecognized files were preserved. Play retries cleanup."
        return message

    def runtime_update_source(self, iso=None, tu=None):
        """Use only verified installed bytes when the bundled runtime changed.

        Frontends pass auto-detected source paths back to prepare. Matching the
        manifest's imported paths preserves that flow; a different chosen source
        always takes the normal source-validation and installation path.
        """
        pending = self.state / "pending.json"
        if pending.exists() and read_json(pending).get("phase") != "complete":
            return None
        result = self.install_state(deep=True, game_only=True)
        if not result["ready"]:
            return None
        stage = inside(self.root, result["game"])
        active = read_json(self.state / "active.json")
        manifest_path = inside(stage, ".setup-manifest.json")
        require(verify_file(manifest_path, active.get("manifest_sha256"), self.cancelled),
                "Installed manifest changed during verification.")
        manifest = read_json(manifest_path)
        runtime = next(item for item in manifest["prepared"] if item["path"] == self.runtime_path)
        if verify_file(inside(self.package, self.runtime_path), runtime.get("sha256"), self.cancelled):
            return None
        for selected, kind in ((iso, "iso"), (tu, "tu")):
            name = manifest.get(kind)
            if kind == "iso" and manifest.get("source_kind") == "folder":
                original = self.folder_source_path(name)
            else:
                if not isinstance(name, str) or not name.startswith("assets/"):
                    return None
                original = inside(self.root, name)
                if original.parent != self.assets:
                    return None
            if selected and no_links(selected) != original:
                return None
        require(read_json(stage / ".setup-owner.json") ==
                dict(schema=1, product="Condemned2", transaction=stage.name),
                "Runtime update folder is not owned by this installer.")
        # A prior successful commit may have been interrupted during cleanup.
        # Only its recorded, hash-verified scratch is eligible for removal.
        self.cleanup_installed()
        self.cancelled()
        reserved = [inside(stage, name) for name in (".setup/previous-shaders.bin", ".setup/previous-manifest.json",
                                                     ".setup/runtime-manifest.json")]
        backups = inside(stage, ".setup/code-backup")
        if any(path.exists() for path in reserved) or backups.exists() and (not backups.is_dir() or any(backups.iterdir())):
            return None  # Repair in a new generation; never overwrite uncertain backups.
        return result["game"], stage, manifest

    def discard_shader_work(self, stage, output):
        """Best-effort cleanup of the two outputs in this call's fresh directory.

        Unknown/linked files are retained. A hard termination before the code
        journal exists may leave scratch behind; it is never guessed at later.
        """
        try:
            require(re.fullmatch(r"\.setup/shaders-[0-9a-f]{32}", output.relative_to(stage).as_posix()),
                    "Invalid shader scratch directory.")
            known = []
            for name in ("shader-preparation.json", "cache/shaders.bin"):
                path = inside(output, name)
                if path.exists():
                    with source_file(path) as stream:
                        require(os.fstat(stream.fileno()).st_nlink == 1, "Linked scratch file was preserved.")
                        identity = fingerprint(stream)
                        sha = digest(stream)
                        require(fingerprint(stream) == identity, "Scratch file changed.")
                    known.append((path, identity, sha))
            for path, identity, sha in known:
                with source_file(path) as stream:
                    require(fingerprint(stream) == identity and digest(stream) == sha, "Scratch file changed.")
                path.unlink()
            for folder in (output / "cache", output, stage / ".setup"):
                no_links(folder)
                if folder.is_dir() and not any(folder.iterdir()): folder.rmdir()
        except (OSError, ValueError):
            pass  # Preserve uncertain output; do not mask the original failure.

    def prepare(self, iso=None, tu=None):
        with self.lock(), ExitStack() as held:
            self.cancelled()
            require(not game_running(inside(self.package, self.runtime_path)), "Close this copy of Condemned 2 before installing or repairing it.")
            self.recover_commit()
            self.recover_code()
            self.recover_import()
            patcher = inside(self.package, self.patcher_path)
            shader = inside(self.package, self.shader_path)
            runtime = inside(self.package, self.runtime_path)
            helpers = [patcher, shader, runtime]
            if self.organized:
                helpers.extend(inside(self.package, "game/" + name) for name in ("dxil.dll", "dxcompiler.dll"))
            for helper in helpers:
                if LINUX:
                    native_binary(helper)
                else:
                    require(helper.is_file(), f"Installer component is missing: {helper.name}")
            if LINUX:
                native_dependencies(self.package, [runtime, shader, patcher, *(
                    inside(self.package, "compiler/" + name) for name in ("xex_recomp", "clang++", "ld.lld"))])
                self.check_publication()
            reused = self.runtime_update_source(iso, tu)
            if reused:
                relative, stage, manifest = reused
                require(shutil.disk_usage(self.root).free >= 1024 ** 3,
                        "Not enough free space to prepare the updated runtime.")
                self.progress("checking", "Reusing verified installed game data", force=True)
                log_dir = inside(self.state, "logs"); log_dir.mkdir(parents=True, exist_ok=True)
                return self.prepare_runtime(stage, relative, manifest["files"], manifest["iso"], manifest["tu"],
                                            log_dir / (uuid.uuid4().hex + ".log"), reuse=True,
                                            source_kind=manifest.get("source_kind", "iso"))
            iso_path, tu_path = self.discover("iso", iso), self.discover("tu", tu)
            require(iso_path and tu_path, "Select the disc ISO or extracted game folder and the supported title update first.")
            folder = iso_path.is_dir()
            iso_stream = None if folder else held.enter_context(iso_source(iso_path, self.cancelled))
            tu_stream = held.enter_context(source_file(tu_path))
            self.progress("validating", "Checking the disc edition and title update", force=True)
            try:
                files = self.inspect_folder(iso_path) if folder else self.inspect_iso(iso_stream)
            except Cancelled:
                raise
            except ValueError as error:
                raise WrongInput("game", str(error)) from error
            if digest(tu_stream, self.cancelled) != TU_SHA:
                raise WrongInput("update", "Unsupported title update SHA256.")
            streams = [tu_stream] if folder else [iso_stream, tu_stream]
            identities = [fingerprint(stream) for stream in streams]
            relative, stage = self.pending_stage()
            transaction = stage.name
            required = 1024 ** 3 + sum(item["size"] for key, item in files.items()
                                      if not inside(stage, ".setup/base/default.xex" if key == "default.xex" else self.expected[key]["path"]).exists())
            imports = [(tu_path, tu_stream)] if folder else [(iso_path, iso_stream), (tu_path, tu_stream)]
            required += sum(os.fstat(stream.fileno()).st_size for path, stream in imports
                            if path.parent != self.assets and not (self.assets / path.name).exists())
            require(shutil.disk_usage(self.root).free >= required, "Not enough free space for staged installation and source copies.")
            if folder:
                source_name = iso_path.relative_to(self.root).as_posix() if iso_path != self.root and iso_path.is_relative_to(self.root) else str(iso_path)
            else:
                source_name = "assets/" + self.import_source(iso_path, iso_stream, "iso").name
            imported_tu = self.import_source(tu_path, tu_stream, "tu")
            if imported_tu != tu_path:
                held.enter_context(source_file(imported_tu))
            total = sum(item["size"] for item in files.values()); done = 0
            installed = []
            for key, entry in files.items():
                expected = self.expected[key]
                target = inside(stage, ".setup/base/default.xex" if key == "default.xex" else expected["path"])
                if target.exists() and (target.stat().st_size != entry["size"] or
                                        not self.verify_staged(stage, target, expected["sha256"])):
                    target.unlink()  # Only an expected file in this owned, uncommitted generation.
                read = 0
                def progress(count):
                    nonlocal read
                    read += count
                    self.progress("extracting", f"{'Copying' if folder else 'Extracting'} {expected['path']}", (done + read) / max(total, 1))
                if folder:
                    with source_file(entry["source"]) as stream:
                        identity = fingerprint(stream)
                        require(identity[2] == entry["size"], f"Extracted source changed: {entry['path']}")
                        sha = disc.extract_file(CheckedReader(stream, self.cancelled, progress), entry, target)
                        require(fingerprint(stream) == identity, f"Extracted source changed: {entry['path']}")
                else:
                    sha = disc.extract_file(CheckedReader(iso_stream, self.cancelled, progress), entry, target)
                require(sha == expected["sha256"], f"Disc file failed verification: {expected['path']}")
                done += entry["size"]
                if key != "default.xex":
                    installed.append(dict(path=expected["path"], size=entry["size"], sha256=sha, mtime_ns=target.stat().st_mtime_ns))
            require(identities == [fingerprint(stream) for stream in streams], "A source changed during installation.")
            self.progress("updating", "Verifying and applying the title update", force=True)
            patch_file = inside(stage, ".setup/update/default.xexp")
            if patch_file.exists() and not self.verify_staged(stage, patch_file, PATCH_SHA):
                patch_file.unlink()  # Resume an interrupted write in this owned, uncommitted stage.
            update.extract(imported_tu, stage / ".setup/update")
            require(self.verify_staged(stage, stage / ".setup/update/default.xexp", PATCH_SHA), "Extracted title update differs.")
            log_dir = inside(self.state, "logs"); log_dir.mkdir(parents=True, exist_ok=True)
            log = log_dir / (transaction + ".log")
            if (stage / "default.xex").exists() and not self.verify_staged(stage, stage / "default.xex", UPDATED_SHA):
                inside(stage, "default.xex").unlink()  # Only the owned, uncommitted patcher's partial output.
            if not (stage / "default.xex").exists():
                self.run_helper([patcher, stage / ".setup/base/default.xex", stage / ".setup/update/default.xexp", stage / "default.xex"], "updating", log)
            require(self.verify_staged(stage, stage / "default.xex", UPDATED_SHA), "Updated executable failed verification.")
            installed.append(dict(path="default.xex", size=(stage / "default.xex").stat().st_size,
                                  sha256=UPDATED_SHA, mtime_ns=(stage / "default.xex").stat().st_mtime_ns))
            return self.prepare_runtime(stage, relative, installed, source_name,
                                        "assets/" + imported_tu.name, log, source_kind="folder" if folder else "iso")

    def prepare_runtime(self, stage, relative, installed, iso, tu, log, *, reuse=False, source_kind="iso"):
        runtime = inside(self.package, self.runtime_path)
        shader = inside(self.package, self.shader_path)
        shader_output = stage / (".setup/shaders-" + uuid.uuid4().hex)
        require(not shader_output.exists(), "Shader preparation folder already exists.")
        try:
            # Managed installs keep runtime data separate from the packaged compiler.
            dxc = ["--dxc-dir", runtime.parent] if self.organized else []
            self.run_helper([shader, *dxc, "--assets", stage, "--output", shader_output], "shaders", log)
            shader_info = read_json(shader_output / "shader-preparation.json")
            require(shader_info.get("schema") == 1 and shader_info.get("scope") == "guest-dxil", "Shader preparation returned invalid metadata.")
            shader_cache = shader_output / "cache/shaders.bin"
            require(shader_cache_ready(shader_cache), "Shader preparation did not produce a valid cache.")
            require(not game_running(runtime), "Close this copy of Condemned 2 before preparing its code.")
            scratch = {path.relative_to(stage).as_posix(): file_hash(path, self.cancelled)
                       for path in (shader_output / "shader-preparation.json", shader_cache)} if reuse else None
        except BaseException:
            self.discard_shader_work(stage, shader_output)
            raise
        try:
            with self.code_transaction(stage, relative, scratch=scratch):
                self.run_helper([runtime, "--prepare-only", "--assets", stage], "compiling", log)
                if folder := self.community_payload():
                    self.run_helper([sys.executable, "-I", "-S", "-B", folder / "start.py", "prepare"],
                                    "compiling", log)
                code = inside(self.root, self.game_code_path)
                require(code.is_file() and code.stat().st_size > 0, "Game code preparation is incomplete.")
                if LINUX:
                    native_binary(code, shared=True)
                # Source hashes alone do not prove the bytes persisted to the destination.
                for index, item in enumerate(installed):
                    self.progress("checking", f"Verifying installed {item['path']}", index / len(installed))
                    target = inside(stage, item["path"])
                    check = verify_file(target, item["sha256"], self.cancelled) if reuse else self.verify_staged(stage, target, item["sha256"])
                    require(check,
                            f"Installed file failed verification: {item['path']}. " +
                            ("Reinstall from your ISO or extracted folder to repair game data." if reuse else "Retry to replace its staged copy."))
                    item["mtime_ns"] = target.stat().st_mtime_ns
                if folder:
                    self.community_overlays(folder, stage)
                prepared = [dict(path=name, size=path.stat().st_size, sha256=file_hash(path, self.cancelled))
                            for name, path in ((self.runtime_path, runtime), (self.game_code_path, code))]
                prepared.append(dict(path=self.cache_path, size=shader_cache.stat().st_size, sha256=file_hash(shader_cache, self.cancelled)))
                temporary = self.temporary_files(stage, shader_output)
                if reuse:
                    temporary[".setup/previous-manifest.json"] = file_hash(stage / ".setup-manifest.json", self.cancelled)
                manifest_path = stage / ".setup/runtime-manifest.json" if reuse else stage / ".setup-manifest.json"
                manifest = dict(schema=1, title_id="534507EF", files=installed, prepared=prepared,
                                temporary=temporary, iso=iso, tu=tu, source_kind=source_kind)
                if reuse:
                    require(not manifest_path.exists(), "A staged runtime manifest still needs recovery.")
                    code_record = read_json(self.state / "code.json")
                    code_record["staged_manifest"] = hashlib.sha256((json.dumps(manifest, indent=2) + "\n").encode("utf-8")).hexdigest()
                    atomic_json(self.state / "code.json", code_record)
                atomic_json(manifest_path, manifest)
                self.cancelled()
                self.commit(stage, relative, shader_cache, manifest_path)
        except BaseException:
            if not (self.state / "code.json").exists(): self.discard_shader_work(stage, shader_output)
            raise
        return dict(ready=True, message=self.cleanup_message("Installation complete. Ready to play."))

    def community_payload(self):
        if not self.organized:
            return None
        folder = inside(self.package, "support/payload/multiplayer")
        manifest_path = inside(self.package, "support/package-manifest.json")
        if not folder.exists() and not manifest_path.exists():
            return None
        manifest = read_json(manifest_path)
        checked = set()
        for item in manifest["files"]:
            if item["path"].startswith("support/payload/multiplayer/"):
                require(folder.is_dir(), "Missing multiplayer folder. Restore the package and retry.")
                path = inside(self.package, item["path"])
                require(verify_file(path, item["sha256"], self.cancelled),
                        f"Damaged multiplayer file: {path.name}. Restore the package and retry.")
                checked.add(path)
        if not checked and not folder.exists():
            return None
        for name in ("start.py", "gameplay.py", "overlays.py", "overlay_edits.json",
                     "moves.json", "hands.json", "Arch02.dll"):
            require(folder / name in checked, "Incomplete multiplayer package. Restore the package and retry.")
        return folder

    def community_overlays(self, folder, game):
        # Only called under the setup lock after verifying the installed archives.
        cache = inside(self.state, "multiplayer")
        generator = None
        pending = []
        with ExitStack() as cleanup:
            for name, archive in (("moves", "Layer01.Arch02"), ("hands", "Layer02.Arch02")):
                spec = read_json(inside(folder, name + ".json"))
                expected = spec.get("patch", "")
                require(spec.get("source") == self.expected[archive.casefold()]["sha256"] and
                        re.fullmatch("[0-9a-f]{64}", expected), f"Invalid multiplayer specification for {archive}.")
                target = inside(cache, name + ".ranges")
                if target.exists() and verify_file(target, expected, self.cancelled):
                    continue
                self.progress("compiling", f"Preparing multiplayer data from {archive}", force=True)
                if generator is None:
                    generator = module("c2_overlays", inside(folder, "overlays.py"))
                    cache.mkdir(exist_ok=True)
                data = generator.generate(name, inside(game, archive), self.cancelled)
                require(hashlib.sha256(data).hexdigest() == expected,
                        f"Generated multiplayer data failed verification: {name}.")
                temporary = inside(cache, name + ".tmp-" + uuid.uuid4().hex)
                with temporary.open("xb") as stream:
                    cleanup.callback(temporary.unlink, missing_ok=True)
                    stream.write(data)
                    stream.flush()
                    os.fsync(stream.fileno())
                require(verify_file(temporary, expected, self.cancelled),
                        f"Multiplayer data failed readback verification: {name}.")
                pending.append((temporary, target))
            # Validate both results before publishing any repaired cache file.
            self.cancelled()
            for temporary, target in pending:
                os.replace(no_links(temporary), no_links(target))
        return cache

    def launch(self, diagnostics=False, wait=False, *, direct_args=None):
        with self.lock():
            direct = direct_args is not None
            if direct:
                require(self.organized and not LINUX, "Direct start requires the complete Windows package.")
            result = self.install_state(deep=True)
            require(result["ready"], result["message"])
            executable = inside(self.package, self.runtime_path)
            # A direct start comes from the waiting game executable itself.
            running = game_running(executable, exclude_pid=os.getppid()) if direct else game_running(executable)
            require(not running, "This copy of Condemned 2 is already running.")
            self.cancelled()
            message = self.cleanup_message("Diagnostic run started. Logs are in the launcher's diagnostics folder." if diagnostics else "Game started.")
            env = self.runtime_environment()
            if inside(self.state, "russian/active.json").is_file():
                module("c2_russian", HERE / "russian_pack.py").activate(sys.modules[__name__], self, env)
            folder = self.community_payload()
            if direct:
                require(folder is not None, "Missing multiplayer support. Restore the complete Windows package.")
            if folder:
                guide = inside(self.root, "Multiplayer/Integrated/rex-profile")
                binding = inside(self.root, "Multiplayer/GuideKey.txt")
                key = "Home"
                if binding.is_file() and binding.stat().st_size <= 1024:
                    value = binding.read_text(encoding="utf-8-sig", errors="replace").split("#", 1)[0].strip()
                    if re.fullmatch(r"Home|End|Insert|PageUp|PageDown|F10|Ctrl\+Shift\+[A-Z]", value, re.I):
                        key = value
                overlays = self.community_overlays(folder, inside(self.root, result["game"]))
                env.update(BLOODSHOT_OVERLAY=str(overlays), BLOODSHOT_GUIDE_DATA=str(guide),
                           BLOODSHOT_LOGIN_NONCE=secrets.token_urlsafe(32), BLOODSHOT_GUIDE_KEY=key,
                           C2_LAN_PICKER="1", C2_LAN_CLOCK="1")
            with ExitStack() as streams:
                output = subprocess.DEVNULL
                if diagnostics:
                    run = inside(self.state, "diagnostics/" + time.strftime("%Y%m%d-%H%M%S") + "-" + uuid.uuid4().hex[:8])
                    run.mkdir(parents=True, exist_ok=False)
                    output = streams.enter_context((run / "runtime.log").open("xb"))
                    env.update(C2_DIAGNOSTICS="1", XEX_CAPTURE_DIR=str(run))
                process = subprocess.Popen([str(executable), *(direct_args or ())], cwd=self.runtime_root, close_fds=True,
                                           start_new_session=LINUX and not wait, env=env, stdin=subprocess.DEVNULL,
                                           stdout=output, stderr=output)
        result = dict(ready=True, message=message, pid=process.pid)
        if wait:
            result["exit_code"] = process.wait()
        return result


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if os.name == "nt" and argv[:1] == ["--direct"]:
        # All following arguments belong to the game, even if they resemble launcher switches.
        try:
            backend = Backend(DEFAULT_ROOT, reporter=lambda *args, **kwargs: None)
            return backend.launch(wait=True, direct_args=argv[1:])["exit_code"]
        except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
            ctypes.windll.user32.MessageBoxW(None, f"{error}\n\nOpen Condemned 2 Bloodier Edition.exe to check your installation.",
                                             "Condemned 2", 0x10)
            return 1
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("status", "check", "prepare", "cancel", "launch", "install-russian", "remove-russian"))
    parser.add_argument("--root", type=Path, default=DEFAULT_ROOT)
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--iso", "--game", type=Path)
    source.add_argument("--game-folder", dest="iso", type=Path, help="Install from a complete extracted disc folder")
    parser.add_argument("--tu", type=Path)
    parser.add_argument("--pack", type=Path, help="Install Russian from a local language ZIP")
    parser.add_argument("--cancel-file", type=Path)
    parser.add_argument("--diagnostics", action="store_true", help="Record diagnostics for this game launch only")
    parser.add_argument("--recomplauncher", action="store_true", help="Headless setup/play with RecompLauncher progress and session tracking")
    args = parser.parse_args(argv)
    if args.pack and args.action != "install-russian":
        parser.error("--pack requires install-russian")
    if args.diagnostics and args.action != "launch":
        parser.error("--diagnostics is only valid with launch")
    report = recomplauncher_report if args.recomplauncher else emit
    if args.recomplauncher:
        os.environ["RECOMPLAUNCHER"] = "1"
        for stream in (sys.stdout, sys.stderr):
            if hasattr(stream, "reconfigure"):
                stream.reconfigure(encoding="utf-8")
    try:
        backend = Backend(args.root, args.cancel_file, reporter=report)
        if args.action == "cancel":
            require(backend.cancel_file is not None, "A cancellation token is required.")
            backend.state.mkdir(parents=True, exist_ok=True)
            with backend.cancel_file.open("xb"):
                pass
            result = dict(ready=False, message="Cancellation requested.")
        elif args.action in ("install-russian", "remove-russian"):
            language = module("c2_russian", HERE / "russian_pack.py")
            result = language.change(sys.modules[__name__], backend, args.action == "remove-russian", args.pack)
        elif args.action == "prepare":
            # Explicit new inputs still go through the full disc/TU validation.
            if args.recomplauncher and args.iso is None and args.tu is None and backend.install_state(deep=True)["ready"]:
                result = dict(ready=True, message="Already built")
            else:
                result = backend.prepare(args.iso, args.tu)
            if args.recomplauncher:
                report("progress", result["message"], progress=1.0)
        elif args.action == "launch":
            # Keep the mounted AppImage (or its extract-and-run copy) alive until the game exits.
            wait = args.recomplauncher or (LINUX and bool(os.environ.get("C2_APPIMAGE_DATA")))
            result = backend.launch(args.diagnostics, wait=True) if wait else backend.launch(args.diagnostics)
        else:
            result = backend.status(args.iso, args.tu, args.action == "check")
        ok = args.action != "check" or result["ready"]
        report("result", result["message"], ok=ok, ready=result["ready"], cancelled=False)
        return result.get("exit_code", 0) if ok else 1
    except Cancelled as error:
        report("result", str(error), ok=False, ready=False, cancelled=True)
        return 2
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        if args.recomplauncher and isinstance(error, WrongInput):
            report("error", f"wrong-input {error.input_id} {error}", ready=False)
            return 1
        report("error", str(error), ready=False)
        report("result", str(error), ok=False, ready=False, cancelled=False)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
