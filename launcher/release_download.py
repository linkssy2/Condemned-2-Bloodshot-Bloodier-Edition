"""Download and verify an official release into an inactive, caller-owned stage."""
import ast
import hashlib
from http.client import HTTPException
import json
import os
from pathlib import Path
import re
import stat
import tarfile
import urllib.request
import zipfile
import zlib

import release_updates

CHUNK = 1024 * 1024
MAX_DOWNLOAD = release_updates.MAX_DOWNLOAD
MAX_UNPACKED = 4 * 1024 ** 3
MAX_FILES = 10000
MAX_MANIFEST = 8 * 1024 * 1024
MAX_METADATA = 16 * 1024 * 1024
LINUX_EXTRA = {"licenses/linux-launcher/README.txt", "licenses/linux-launcher/packages.json",
               "payload/gtk/fonts.conf", "payload/gtk/loaders.cache.template"}
LINUX_EMPTY_DIRS = {"payload/gtk/lib/gio", "payload/gtk/lib/gio/modules"}
MANIFESTS = {"windows": ("support/package-manifest.json",),
             "linux": ("native-runtime-manifest.json", "launcher-package-manifest.json")}
WINDOWS_RUNTIME = {"Condemned2.exe", "avcodec-62.dll", "avutil-60.dll", "swresample-6.dll",
                   "dxcompiler.dll", "dxil.dll", "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll"}
PLACEHOLDER = "assets/Place your ISO and title update here.txt"


def relative_path(name):
    if not isinstance(name, str) or not name or len(name) > 1024:
        raise ValueError("Invalid release path.")
    for part in name.split("/"):
        if (not part or part in (".", "..") or part[-1] in ". " or
                any(ord(c) < 32 or ord(c) > 126 or c in '<>:"\\|?*' for c in part) or
                re.fullmatch(r"(?i)(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(?:\..*)?", part)):
            raise ValueError("Invalid release path: " + name)
    return name


def safe(root, name):
    """Lexical containment plus link/reparse rejection, including existing ancestors."""
    relative_path(name)
    root = Path(os.path.abspath(root))
    target = root.joinpath(*name.split("/"))
    for path in reversed((target, *target.parents)):
        try:
            info = path.lstat()
        except FileNotFoundError:
            continue
        if (stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400 or
                not (stat.S_ISREG(info.st_mode) or stat.S_ISDIR(info.st_mode)) or
                stat.S_ISREG(info.st_mode) and (info.st_nlink != 1 or path != target)):
            raise ValueError("Linked or invalid release path: " + str(path))
    return target


def digest(path, cancel=lambda: None):
    safe(path.parent, path.name)
    value = hashlib.sha256()
    with path.open("rb") as source:
        while block := source.read(CHUNK):
            cancel()
            value.update(block)
    return value.hexdigest()


def owned(name, platform):
    relative_path(name)
    if platform not in MANIFESTS:
        return False
    if name.startswith(("compiler/work/", "game/compiler/work/")) or name in {"compiler/work", "game/compiler/work"}:
        return False
    if name in MANIFESTS[platform] or name == "recomplauncher.json":
        return True
    if platform == "windows":
        return (name in {"Condemned 2 Bloodier Edition.exe", "Condemned2.exe", "support/Read me.md",
                         "fonts/MiramontePro.ttf", "fonts/MiramonteProBold.ttf"} or
                name.startswith(("support/licenses/", "support/payload/", "game/compiler/", "game/fonts/")) or
                name.startswith("game/") and name[5:] in WINDOWS_RUNTIME)
    return (name in {"Condemned2", "Condemned2ShaderPrep", "dead-crow-cursor.png", "BloodierEdition.sh", "LINUX-LAUNCHER.md"} or
            name.startswith(("compiler/", "fonts/", "lib/", "licenses/", "linux/", "payload/")))


def unique_object(pairs):
    value = {}
    for key, item in pairs:
        if key in value:
            raise ValueError("Duplicate release manifest key.")
        value[key] = item
    return value


def inventory(root, platform):
    if platform not in MANIFESTS:
        raise ValueError("Unsupported update platform.")
    result, nodes = {}, {}

    def add(name, row):
        relative_path(name)
        if name in result or len(result) >= MAX_FILES:
            raise ValueError("Duplicate release manifest path: " + name)
        parts = name.split("/")
        for index in range(1, len(parts) + 1):
            node = "/".join(parts[:index])
            kind = index == len(parts)
            if nodes.setdefault(node.lower(), (node, kind)) != (node, kind):
                raise ValueError("Case-colliding or conflicting release paths.")
        if not (owned(name, platform) or platform == "windows" and name in {PLACEHOLDER, "launcher/portable.json"}):
            raise ValueError("Release manifest includes user content: " + name)
        if not isinstance(row, dict):
            raise ValueError("Invalid release file entry.")
        size, sha = row.get("size", row.get("bytes")), row.get("sha256")
        if (type(size) is not int or not 0 <= size <= MAX_UNPACKED or
                not isinstance(sha, str) or not re.fullmatch("[0-9a-f]{64}", sha)):
            raise ValueError("Invalid release file size or SHA256: " + name)
        result[name] = (size, sha)

    for name in MANIFESTS[platform]:
        path = safe(root, name)
        if not path.is_file() or path.stat().st_size > MAX_MANIFEST:
            raise ValueError("Release package manifest is missing or too large.")
        data = json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=unique_object)
        if not isinstance(data, dict):
            raise ValueError("Invalid release manifest.")
        files = data.get("files")
        if platform == "windows":
            if data.get("schema") != 1 or not isinstance(files, list):
                raise ValueError("Unsupported Windows release manifest.")
            for row in files:
                add(row.get("path") if isinstance(row, dict) else None, row)
        else:
            if (data.get("platform") != "linux-x86_64" or not isinstance(files, dict) or
                    name == "native-runtime-manifest.json" and data.get("schema") != 1):
                raise ValueError("Unsupported Linux release manifest.")
            for relative, row in files.items():
                add(relative, row)
        add(name, {"size": path.stat().st_size, "sha256": digest(path)})
    if platform == "linux":
        updater = any(name in result or safe(root, name).exists()
                      for name in ("payload/release_install.py", "payload/release_download.py"))
        if updater and not LINUX_EXTRA <= result.keys():
            raise ValueError("The Linux updater package must record hashes for its generated files.")
        for name in LINUX_EXTRA:
            if name not in result:
                # Historical packages had no installer and omitted these files.
                # New updater packages must use immutable manifest hashes above.
                path = safe(root, name)
                if not path.is_file() or path.stat().st_size > MAX_MANIFEST:
                    raise ValueError("Generated Linux package file missing or too large: " + name)
                add(name, {"size": path.stat().st_size, "sha256": digest(path)})
    required = ({"Condemned 2 Bloodier Edition.exe", "Condemned2.exe", "game/Condemned2.exe", "support/payload/setup_backend.py", "support/payload/python/python.exe"}
                if platform == "windows" else {"BloodierEdition.sh", "Condemned2", "Condemned2ShaderPrep", "payload/setup_backend.py", "payload/python/bin/python3", "linux/launcher.py"})
    if not required <= result.keys() or len(result) > MAX_FILES or sum(row[0] for row in result.values()) > MAX_UNPACKED:
        raise ValueError("Incomplete or oversized release manifest.")
    return result


def package_files(root, platform, verify=False):
    """Only immutable package-owned files can enter the installer's transaction."""
    files = inventory(root, platform)
    if verify:
        verify_tree(root, files)
    return {name: row[1] for name, row in files.items() if owned(name, platform)}


def verify_tree(root, files, cancel=lambda: None):
    expected = set(files)
    ancestors = {parent.as_posix() for name in expected for parent in Path(name).parents if str(parent) != "."}
    if "native-runtime-manifest.json" in expected:
        ancestors |= LINUX_EMPTY_DIRS
    actual = set()
    for path in Path(root).rglob("*"):
        cancel()
        name = path.relative_to(root).as_posix()
        safe(root, name)
        if path.is_dir():
            if name not in ancestors:
                raise ValueError("Unexpected release directory: " + name)
        elif (name not in expected or not path.is_file() or path.stat().st_size != files[name][0] or digest(path, cancel) != files[name][1]):
            raise ValueError("Release file failed verification: " + name)
        else:
            actual.add(name)
    if actual != expected:
        raise ValueError("Release package files are missing.")


def trusted_url(url):
    if url != release_updates.RUSSIAN_URL:
        release_updates.asset_location(url)
    return url


class Unavailable(ValueError):
    """Only transport failures may switch mirrors."""


def download(info, path, notify, cancel):
    url = trusted_url(info["asset_url"])
    mirror = info.get("mirror_url")
    if mirror:
        primary = release_updates.asset_location(url)
        alternate = release_updates.asset_location(mirror)
        if primary[1:] != alternate[1:] or bool(primary[0]) == bool(alternate[0]):
            raise ValueError("Unexpected release mirror.")
    for source in (url, mirror):
        try:
            return transfer(source, info, path, notify, cancel)
        except Unavailable:
            if not mirror or source == mirror:
                raise
            notify("progress", "Restarting download from the other host...", phase="downloading", progress=0)


def transfer(url, info, path, notify, cancel):
    size, sha = info.get("asset_size"), info.get("asset_digest")
    if (type(size) is not int or not 0 < size <= MAX_DOWNLOAD or
            not isinstance(sha, str) or not re.fullmatch("sha256:[0-9a-f]{64}", sha)):
        raise ValueError("Release metadata did not provide a supported release size and SHA256.")
    request = urllib.request.Request(url, headers={
        "User-Agent": "BloodierEdition-Updater/" + release_updates.VERSION, "Accept-Encoding": "identity"})
    hasher, count, last = hashlib.sha256(), 0, -1
    cancel()
    try:
        response = urllib.request.build_opener(release_updates.AssetRedirect()).open(request, timeout=30)
    except urllib.error.HTTPError as error:
        if error.headers.get("Retry-After"):
            release_updates.retry_after("GitHub" if url.startswith("https://github.com/") else "GitLab",
                                        error.headers["Retry-After"])
        if error.code < 400:
            raise ValueError("Unexpected release redirect.") from error
        raise Unavailable("Release unavailable. Please retry later.") from error
    except (OSError, HTTPException) as error:
        raise Unavailable("Release unavailable. Please retry later.") from error
    with response:
        if not release_updates.valid_destination(url, response.geturl()):
            raise ValueError("Unexpected release URL.")
        if response.status != 200:
            raise ValueError("Release download did not return a complete file.")
        length = response.headers.get("Content-Length")
        if length is not None and (not length.isdecimal() or int(length) != size):
            raise ValueError("Release download size differs from release metadata.")
        try:
            with path.open("xb") as sink:
                while True:
                    cancel()
                    try:
                        block = response.read(CHUNK)
                    except (OSError, HTTPException) as error:
                        raise Unavailable("Download interrupted. Please retry.") from error
                    if not block:
                        if count != size:
                            raise Unavailable("Download interrupted. Please retry.")
                        break
                    count += len(block)
                    if count > size:
                        raise ValueError("Release download exceeds its declared size.")
                    sink.write(block)
                    hasher.update(block)
                    percent = int(65 * count / size)
                    if percent != last:
                        notify("progress", "Downloading the new release...", phase="downloading", progress=percent / 100)
                        last = percent
        except Unavailable:
            path.unlink()
            raise
    if hasher.hexdigest() != sha[7:]:
        raise ValueError("Release download failed its SHA256 check.")
    return hasher.hexdigest()


class BoundedZipReader:
    def __init__(self, source):
        self.source = source
        self.size = os.fstat(source.fileno()).st_size

    def read(self, size=-1):
        if size < 0:
            size = self.size - self.source.tell()
        if size > MAX_METADATA:
            raise ValueError("Release ZIP metadata is too large.")
        return self.source.read(size)

    def __getattr__(self, name):
        return getattr(self.source, name)


class Extraction:
    def __init__(self, root, version, platform, cancel):
        self.root, self.platform, self.cancel = root, platform, cancel
        self.prefix = "Condemned2-BloodierEdition-" + version + "-" + release_updates.SUFFIX[platform].removesuffix(".zip").removesuffix(".tar.gz")
        self.members, self.nodes, self.hashes, self.directories = set(), {}, {}, set()
        self.total = 0

    def entry(self, raw, size, directory):
        self.cancel()
        name = relative_path(raw[:-1] if directory and raw.endswith("/") else raw)
        parts = name.split("/")
        if parts.pop(0) != self.prefix:
            raise ValueError("Unexpected release archive root.")
        name = "/".join(parts)
        if name.lower() in self.members or len(self.members) >= MAX_FILES:
            raise ValueError("Duplicate or excessive release archive entries.")
        self.members.add(name.lower())
        if not name:
            if not directory:
                raise ValueError("Invalid release archive root.")
            return None
        for index in range(1, len(parts) + 1):
            node = "/".join(parts[:index])
            kind = "directory" if index < len(parts) or directory else "file"
            if self.nodes.setdefault(node.lower(), (node, kind)) != (node, kind):
                raise ValueError("Conflicting or case-colliding release paths.")
        if directory:
            self.directories.add(name)
            return None
        if type(size) is not int or size < 0 or size > MAX_UNPACKED - self.total:
            raise ValueError("Release archive exceeds its unpacked size limit.")
        self.total += size
        target = safe(self.root, name)
        target.parent.mkdir(parents=True, exist_ok=True)
        return name, target

    def copy(self, entry, source, size, mode):
        name, target = entry
        if self.platform == "linux" and name in {"BloodierEdition.sh", "Condemned2", "Condemned2ShaderPrep", "payload/python/bin/python3"} and not mode & 0o111:
            raise ValueError("Linux release executable has no execute permission: " + name)
        remaining, hasher = size, hashlib.sha256()
        with target.open("xb") as sink:
            while remaining:
                self.cancel()
                block = source.read(min(CHUNK, remaining))
                if not block:
                    raise ValueError("Truncated release archive member.")
                sink.write(block)
                hasher.update(block)
                remaining -= len(block)
            if source.read(1):
                raise ValueError("Release member exceeds its declared size.")
        self.hashes[name] = hasher.hexdigest()
        os.chmod(target, 0o755 if self.platform == "linux" and mode & 0o111 else 0o644)


def extract(archive, root, version, platform, notify, cancel):
    state = Extraction(root, version, platform, cancel)
    notify("progress", "Extracting the verified release...", phase="staging", progress=.65)
    if platform == "windows":
        with archive.open("rb") as stream, zipfile.ZipFile(BoundedZipReader(stream)) as bundle:
            if len(bundle.infolist()) > MAX_FILES:
                raise ValueError("Too many release archive entries.")
            for member in bundle.infolist():
                mode = member.external_attr >> 16
                kind = stat.S_IFMT(mode)
                if (member.orig_filename != member.filename or member.flag_bits & 1 or
                        kind not in (0, stat.S_IFREG, stat.S_IFDIR) or mode & 0o7000 or
                        member.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED) or
                        kind == stat.S_IFDIR and not member.is_dir() or member.is_dir() and member.file_size):
                    raise ValueError("Unsupported or linked ZIP release member.")
                entry = state.entry(member.filename, member.file_size, member.is_dir())
                if entry:
                    with bundle.open(member) as source:
                        state.copy(entry, source, member.file_size, mode)
    else:
        metadata = 0
        class ReleaseTarInfo(tarfile.TarInfo):
            def _proc_member(self, bundle):
                nonlocal metadata
                if self.type in (tarfile.XHDTYPE, tarfile.XGLTYPE, tarfile.GNUTYPE_LONGNAME, tarfile.GNUTYPE_LONGLINK):
                    metadata += self.size + 512
                    if self.size < 0 or self.size > 65536 or metadata > MAX_METADATA:
                        raise ValueError("Release TAR metadata is too large.")
                elif self.type not in (tarfile.REGTYPE, tarfile.AREGTYPE, tarfile.DIRTYPE):
                    raise ValueError("Unsupported or linked TAR release member.")
                return super()._proc_member(bundle)
        with tarfile.open(archive, "r|gz", tarinfo=ReleaseTarInfo) as bundle:
            for member in bundle:
                if not (member.isfile() or member.isdir()) or member.sparse is not None or member.mode & 0o7000 or member.isdir() and member.size:
                    raise ValueError("Unsupported or linked TAR release member.")
                entry = state.entry(member.name, member.size, member.isdir())
                if entry:
                    with bundle.extractfile(member) as source:
                        state.copy(entry, source, member.size, member.mode)
    return state


def prepare(stage, platform, wanted_version, notify, cancel):
    if platform not in MANIFESTS or release_updates.version_key(wanted_version) is None or wanted_version.startswith("v"):
        raise ValueError("Invalid selected release.")
    stage = Path(stage).absolute()
    root = safe(stage, "new")
    archive = safe(stage, "download.zip" if platform == "windows" else "download.tar.gz")
    if not stage.is_dir() or root.exists() or archive.exists():
        raise ValueError("Release stage is missing or already occupied.")
    cancel()
    notify("progress", "Checking the latest official release...", phase="checking", progress=0)
    info = release_updates.check_updates(platform=platform)
    cancel()
    if info.get("ok") is not True or info.get("installable") is not True or info.get("latest") != wanted_version:
        raise ValueError("The selected release changed or cannot be installed. Check for updates again.")
    asset = "Condemned2-BloodierEdition-" + wanted_version + "-" + release_updates.SUFFIX[platform]
    # The newly checked release is the authority; never use a cached UI download URL.
    if (info.get("asset_name") != asset or
            release_updates.asset_location(info.get("asset_url"))[1:] != (wanted_version, asset)):
        raise ValueError("Unexpected official release asset URL.")
    sha = download(info, archive, notify, cancel)
    cancel()
    root.mkdir()
    try:
        state = extract(archive, root, wanted_version, platform, notify, cancel)
    except (zipfile.BadZipFile, tarfile.TarError, EOFError, zlib.error) as error:
        raise ValueError("Release archive is invalid or truncated.") from error
    notify("progress", "Verifying every new release file...", phase="verifying", progress=.9)
    files = inventory(root, platform)
    if set(state.hashes) != files.keys() or any(state.hashes[name] != row[1] for name, row in files.items()):
        raise ValueError("Unexpected, missing, or invalid release files.")
    ancestors = {parent.as_posix() for name in files for parent in Path(name).parents if str(parent) != "."}
    if platform == "linux":
        ancestors |= LINUX_EMPTY_DIRS
    if not state.directories <= ancestors:
        raise ValueError("Unexpected release directories.")
    verify_tree(root, files, cancel)
    prefix = "support/payload/" if platform == "windows" else "payload/"
    if not all(prefix + name in files for name in ("release_download.py", "release_install.py", "release_updates.py")):
        raise ValueError("Release is missing its updater.")
    if files[prefix + "release_updates.py"][0] > 65536:
        raise ValueError("Release updater metadata is too large.")
    module = ast.parse(safe(root, prefix + "release_updates.py").read_text(encoding="utf-8-sig"))
    versions = [node.value.value for node in module.body if isinstance(node, ast.Assign) and
                any(isinstance(target, ast.Name) and target.id == "VERSION" for target in node.targets) and
                isinstance(node.value, ast.Constant)]
    if versions != [wanted_version]:
        raise ValueError("Release payload version does not match the selected release.")
    cancel()
    notify("progress", "The new release is verified and ready to install.", progress=1)
    return {"version": wanted_version, "directory": str(root), "asset_sha256": sha}
