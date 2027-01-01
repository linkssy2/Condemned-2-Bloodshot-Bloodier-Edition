"""Offline archive, authenticity, and ownership regressions for portable updates."""
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import stat
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "launcher"))
import release_download as d

VERSION = "0.3"


def silent(*args, **kwargs):
    pass


def fixture(platform):
    if platform == "windows":
        files = {name: b"binary" for name in ("Condemned 2 Bloodier Edition.exe", "Condemned2.exe", "game/Condemned2.exe", "support/payload/python/python.exe")}
        files[d.PLACEHOLDER] = b"put source here"
        files["launcher/portable.json"] = b'{"schema":1,"layout":2}'
        files["fonts/MiramontePro.ttf"] = b"launcher font"
        files["fonts/MiramonteProBold.ttf"] = b"launcher bold font"
        prefix = "support/payload/"
    else:
        files = {name: b"binary" for name in ("BloodierEdition.sh", "Condemned2", "Condemned2ShaderPrep", "payload/python/bin/python3", "linux/launcher.py")}
        files.update({name: b"generated" for name in d.LINUX_EXTRA})
        prefix = "payload/"
    for name in ("setup_backend.py", "release_download.py", "release_install.py"):
        files[prefix + name] = b"pass\n"
    files[prefix + "release_updates.py"] = ('VERSION = "' + VERSION + '"\n').encode()
    manifests(files, platform)
    return files


def manifests(files, platform):
    for name in d.MANIFESTS[platform]:
        files.pop(name, None)
    rows = {name: {"sha256": hashlib.sha256(content).hexdigest(), "size": len(content)}
            for name, content in files.items()}
    if platform == "windows":
        data = {"schema": 1, "files": [dict(path=name, **row) for name, row in rows.items()]}
        files[d.MANIFESTS[platform][0]] = json.dumps(data).encode()
    else:
        runtime = {name: row for name, row in rows.items() if name.startswith("Condemned")}
        launcher = {name: dict(bytes=row["size"], sha256=row["sha256"]) for name, row in rows.items() if name not in runtime}
        for name, rows in zip(d.MANIFESTS[platform], (runtime, launcher)):
            files[name] = json.dumps(dict(schema=1, platform="linux-x86_64", files=rows)).encode()


def write_archive(path, files, platform, extra=()):
    prefix = "Condemned2-BloodierEdition-" + VERSION + "-" + d.release_updates.SUFFIX[platform].removesuffix(".zip").removesuffix(".tar.gz")
    members = [(prefix + "/" + name, content, 0o755 if name in {"BloodierEdition.sh", "Condemned2", "Condemned2ShaderPrep", "payload/python/bin/python3"} else 0o644) for name, content in files.items()]
    members.extend(extra)
    if platform == "windows":
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as archive:
            for name, content, mode in members:
                info = zipfile.ZipInfo(name)
                info.create_system = 3
                info.external_attr = (stat.S_IFREG | mode) << 16
                archive.writestr(info, content)
    else:
        with tarfile.open(path, "w:gz") as archive:
            for name, content, mode in members:
                info = tarfile.TarInfo(name)
                info.size, info.mode = len(content), mode
                archive.addfile(info, io.BytesIO(content))
    name = prefix + (".zip" if platform == "windows" else ".tar.gz")
    return dict(ok=True, installable=True, latest=VERSION, asset_name=name,
                asset_url=d.release_updates.REPOSITORY + "/-/raw/" + "a" * 40 + "/v" + VERSION + "/" + name + "?inline=false",
                asset_size=path.stat().st_size, asset_digest="sha256:" + d.digest(path))


class Response(io.BytesIO):
    status = 200
    def __init__(self, data, url, length=None):
        super().__init__(data)
        self.url = url
        self.headers = {"Content-Length": str(len(data) if length is None else length)}
    def geturl(self):
        return self.url


class Downloads(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.stage = self.root / "stage"
        self.stage.mkdir()

    def tearDown(self):
        self.temp.cleanup()

    def prepare(self, platform="windows", files=None, extra=(), mutate=None, cancel=silent):
        archive = self.root / "source"
        info = write_archive(archive, fixture(platform) if files is None else files, platform, extra)
        if mutate:
            mutate(info)
        def open_response(request, timeout):
            return Response(archive.read_bytes(), request.full_url)
        with patch.object(d.release_updates, "check_updates", return_value=info) as check, patch.object(d.urllib.request, "build_opener") as opener:
            opener.return_value.open.side_effect = open_response
            result = d.prepare(self.stage, platform, VERSION, silent, cancel)
            check.assert_called_once_with(platform=platform)
        return result

    def test_windows_prepare_exact_manifest_and_protected_user_data(self):
        result = self.prepare()
        self.assertEqual(result["version"], VERSION)
        owned = d.package_files(self.stage / "new", "windows", verify=True)
        self.assertIn("support/package-manifest.json", owned)
        self.assertIn("game/Condemned2.exe", owned)
        self.assertNotIn(d.PLACEHOLDER, owned)
        self.assertNotIn("launcher/portable.json", owned)

    def test_native_linux_all_manifests_and_generated_files(self):
        self.prepare("linux")
        files = d.package_files(self.stage / "new", "linux", verify=True)
        self.assertTrue(d.LINUX_EXTRA <= files.keys())
        self.assertTrue(set(d.MANIFESTS["linux"]) <= files.keys())
        if os.name != "nt":
            self.assertEqual(stat.S_IMODE((self.stage / "new/Condemned2").stat().st_mode), 0o755)
            self.assertEqual(stat.S_IMODE((self.stage / "new/payload/setup_backend.py").stat().st_mode), 0o644)

    def test_linux_updater_requires_manifest_hashes_for_generated_files(self):
        files = fixture("linux")
        name = "launcher-package-manifest.json"
        manifest = json.loads(files[name])
        del manifest["files"]["payload/gtk/fonts.conf"]
        files[name] = json.dumps(manifest).encode()
        with self.assertRaisesRegex(ValueError, "record hashes"):
            self.prepare("linux", files=files)

    def test_modified_linux_generated_file_keeps_original_hash_baseline(self):
        self.prepare("linux")
        root = self.stage / "new"
        original = d.package_files(root, "linux")
        for name in sorted(d.LINUX_EXTRA):
            path = root / name
            content = path.read_bytes()
            path.write_bytes(b"user modification")
            self.assertEqual(d.package_files(root, "linux")[name], original[name])
            self.assertNotEqual(d.digest(path), original[name])
            with self.assertRaisesRegex(ValueError, "failed verification"):
                d.package_files(root, "linux", verify=True)
            path.write_bytes(content)

    def test_historical_linux_without_updater_can_still_be_verified(self):
        files = fixture("linux")
        for name in ("payload/release_download.py", "payload/release_install.py"):
            del files[name]
        files["payload/release_updates.py"] = b'VERSION = "0.2"\n'
        manifests(files, "linux")
        name = "launcher-package-manifest.json"
        manifest = json.loads(files[name])
        for extra in d.LINUX_EXTRA:
            del manifest["files"][extra]
        files[name] = json.dumps(manifest).encode()
        for name, content in files.items():
            path = self.stage / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)
        self.assertTrue(d.LINUX_EXTRA <= d.package_files(self.stage, "linux", verify=True).keys())

    def test_wrong_hash_truncation_and_overlong_download_rejected(self):
        for change in (lambda x: x.update(asset_digest="sha256:" + "0" * 64), lambda x: x.update(asset_size=x["asset_size"] + 1), lambda x: x.update(asset_size=x["asset_size"] - 1)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.prepare(mutate=change)
            for file in self.stage.iterdir():
                file.unlink()

    def test_stale_release_and_wrong_repository_rejected_before_download(self):
        for change in (lambda x: x.update(latest="0.4"), lambda x: x.update(installable=False), lambda x: x.update(asset_url="https://github.com/another/release.zip")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.prepare(mutate=change)
            self.assertEqual(list(self.stage.iterdir()), [])

    def test_bad_manifest_hash_and_unlisted_content_rejected(self):
        for mutate in (lambda f: f.update({"game/Condemned2.exe": b"changed"}), lambda f: f.update({"game/Layer01.Arch02": b"retail data"})):
            files = fixture("windows")
            mutate(files)
            with self.assertRaises(ValueError):
                self.prepare(files=files)
            shutil.rmtree(self.stage)
            self.stage.mkdir()

    def test_user_content_cannot_be_claimed_by_manifest(self):
        for name in ("game/Condemned2.dll", "game/hdd/save", "game/cache/shader", "game/Layer01.Arch02", "game/compiler/work/Condemned2/built.txt", "assets/user.iso", "launcher/installed.json", "fonts/custom.ttf"):
            files = fixture("windows")
            files[name] = b"bad"
            manifests(files, "windows")
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.prepare(files=files)
            shutil.rmtree(self.stage)
            self.stage.mkdir()

    def test_owned_linux_excludes_compiled_user_content(self):
        for name in ("compiler/work/Condemned2/built.txt", "Condemned2.so", "hdd/save", "cache/shaders.bin", "settings.toml"):
            self.assertFalse(d.owned(name, "linux"), name)

    def test_wrong_payload_version_rejected(self):
        files = fixture("windows")
        files["support/payload/release_updates.py"] = b'VERSION="99.0"'
        manifests(files, "windows")
        with self.assertRaisesRegex(ValueError, "version"):
            self.prepare(files=files)

    def test_path_traversal_case_collision_and_duplicates(self):
        prefix = "Condemned2-BloodierEdition-0.3-Windows/"
        for name in (prefix + "../escape", prefix + "SUPPORT/other.txt", prefix + "Condemned2.exe", "wrong/root.txt", prefix + "support/a:stream", prefix + "support/NUL.txt"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.prepare(extra=[(name, b"bad", 0o644)])
            self.assertFalse((self.root / "escape").exists())
            shutil.rmtree(self.stage)
            self.stage.mkdir()

    def test_zip_link_and_tar_link_rejected(self):
        for platform in ("windows", "linux"):
            archive = self.root / "link"
            if platform == "windows":
                with zipfile.ZipFile(archive, "w") as bundle:
                    info = zipfile.ZipInfo("Condemned2-BloodierEdition-0.3-Windows/link")
                    info.external_attr = (stat.S_IFLNK | 0o777) << 16
                    bundle.writestr(info, "outside")
            else:
                with tarfile.open(archive, "w:gz") as bundle:
                    info = tarfile.TarInfo("Condemned2-BloodierEdition-0.3-Linux-experimental/link")
                    info.type, info.linkname = tarfile.LNKTYPE, "outside"
                    bundle.addfile(info)
            with self.subTest(platform=platform), self.assertRaises(ValueError):
                d.extract(archive, self.stage, VERSION, platform, silent, silent)

    def test_manifest_duplicate_keys_and_duplicate_paths_rejected(self):
        for content in (b'{"schema":1,"files":[],"files":[]}', b'{"schema":1,"files":[{"path":"support/a","size":0,"sha256":"' + b"0" * 64 + b'"},{"path":"support/a","size":0,"sha256":"' + b"0" * 64 + b'"}]}'):
            files = fixture("windows")
            files["support/package-manifest.json"] = content
            with self.assertRaises(ValueError):
                self.prepare(files=files)
            shutil.rmtree(self.stage)
            self.stage.mkdir()

    def test_limits_enforced_before_extraction(self):
        for constant, value in (("MAX_FILES", 1), ("MAX_UNPACKED", 1), ("MAX_METADATA", 10)):
            with self.subTest(constant=constant), patch.object(d, constant, value), self.assertRaises(ValueError):
                self.prepare()
            shutil.rmtree(self.stage)
            self.stage.mkdir()

    def test_cancel_preserves_live_tree(self):
        save = self.root / "save"
        save.write_bytes(b"keep")
        def cancel():
            raise InterruptedError("cancel")
        with self.assertRaises(InterruptedError):
            self.prepare(cancel=cancel)
        self.assertEqual(save.read_bytes(), b"keep")
        self.assertEqual(list(self.stage.iterdir()), [])

    def test_restarts_interrupted_download_once_in_either_direction(self):
        name = "Condemned2-BloodierEdition-0.5.2-Windows.zip"
        lab = f"{d.release_updates.REPOSITORY}/-/raw/{'a'*40}/v0.5.2/{name}?inline=false"
        hub = f"https://github.com/{d.release_updates.PROFILE}/releases/download/v0.5.2/{name}"
        data = b"complete package"
        target = self.stage / "archive"
        for first, second in ((lab, hub), (hub, lab)):
            info = dict(asset_url=first, mirror_url=second, asset_size=len(data),
                        asset_digest="sha256:" + d.hashlib.sha256(data).hexdigest())
            with patch.object(d.urllib.request, "build_opener") as opener:
                responses = opener.return_value.open
                responses.side_effect = [Response(data[:5], first, len(data)), Response(data, second)]
                d.download(info, target, silent, silent)
                self.assertEqual(target.read_bytes(), data)
                self.assertEqual([call.args[0].full_url for call in responses.call_args_list], [first, second])
                target.unlink()
                responses.reset_mock()
                responses.side_effect = [Response(b"x"*len(data), first), Response(data, second)]
                with self.assertRaisesRegex(ValueError, "SHA256"):
                    d.download(info, target, silent, silent)
                self.assertEqual(responses.call_count, 1)
                target.unlink()
                responses.side_effect = [Response(data[:5], first, len(data))]
                with self.assertRaises(d.Unavailable):
                    d.download(dict(info, mirror_url=None), target, silent, silent)
                self.assertFalse(target.exists())

    def test_redirect_allowlist(self):
        url = d.release_updates.REPOSITORY + "/-/raw/" + "a" * 40 + "/v0.5.2/Condemned2-BloodierEdition-0.5.2-Windows.zip?inline=false"
        self.assertEqual(d.trusted_url(url), url)
        hub = f"https://github.com/{d.release_updates.PROFILE}/releases/download/v0.5.2/Condemned2-BloodierEdition-0.5.2-Windows.zip"
        request = d.urllib.request.Request(hub, method="HEAD")
        cdn = "https://release-assets.githubusercontent.com/blob?key=x"
        redirect = d.release_updates.AssetRedirect().redirect_request
        self.assertEqual(redirect(request, None, 302, "", {}, cdn).get_method(), "HEAD")
        for bad in ("https://example.org/a", cdn.replace(".com/", ".com.evil/"), cdn.replace("https", "http")):
            self.assertIsNone(redirect(request, None, 302, "", {}, bad))
        self.assertIsNone(redirect(d.urllib.request.Request(url), None, 302, "", {}, cdn))
        handler = d.release_updates.NoRedirect()
        self.assertIsNone(handler.redirect_request(None, None, 302, "Moved", {}, url))
        for bad in (url.replace("https:", "http:"), url.replace("gitlab.com", "gitlab.com.evil"),
                    url.replace("gitlab.com", "user@gitlab.com"), url.replace("a" * 40, "main"),
                    url.replace("gitlab.com", "gitlab.com:443"), url + "#frag"):
            with self.subTest(url=bad), self.assertRaises(ValueError):
                d.trusted_url(bad)

    def test_existing_hardlink_and_symlink_rejected(self):
        target = self.root / "target"
        target.write_bytes(b"keep")
        link = self.stage / "link"
        os.link(target, link)
        with self.assertRaises(ValueError):
            d.safe(self.stage, "link")
        link.unlink()
        try:
            link.symlink_to(target)
        except OSError:
            return
        with self.assertRaises(ValueError):
            d.safe(self.stage, "link")

    def test_linux_executable_permission_required(self):
        archive = self.root / "noexec.tar.gz"
        with tarfile.open(archive, "w:gz") as bundle:
            info = tarfile.TarInfo("Condemned2-BloodierEdition-0.3-Linux-experimental/Condemned2")
            info.size, info.mode = 3, 0o644
            bundle.addfile(info, io.BytesIO(b"elf"))
        with self.assertRaisesRegex(ValueError, "execute permission"):
            d.extract(archive, self.stage, VERSION, "linux", silent, silent)

    def test_tar_extension_metadata_is_bounded(self):
        archive = self.root / "metadata.tar.gz"
        with tarfile.open(archive, "w:gz", format=tarfile.PAX_FORMAT) as bundle:
            info = tarfile.TarInfo("Condemned2-BloodierEdition-0.3-Linux-experimental/example")
            info.pax_headers = {"comment": "x" * 65536}
            bundle.addfile(info, io.BytesIO())
        with self.assertRaisesRegex(ValueError, "metadata"):
            d.extract(archive, self.stage, VERSION, "linux", silent, silent)

    def test_cancellation_during_extraction_never_activates_files(self):
        calls = 0
        def cancel():
            nonlocal calls
            calls += 1
            if calls > 8:
                raise InterruptedError("cancelled during extraction")
        with self.assertRaises(InterruptedError):
            self.prepare(cancel=cancel)
        self.assertGreater(calls, 8)
        self.assertFalse((self.root / "Condemned2.exe").exists())


if __name__ == "__main__":
    unittest.main()
