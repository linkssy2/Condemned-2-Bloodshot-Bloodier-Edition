"""Safety and reproducibility checks for the source exporter; uses disposable fixtures."""
import hashlib
import importlib.util
import contextlib
import io
import json
from pathlib import Path
import re
import tempfile
import sys
import unittest
from unittest.mock import patch
import zipfile

spec = importlib.util.spec_from_file_location("package_source", Path(__file__).with_name("package_source.py"))
package = importlib.util.module_from_spec(spec)
spec.loader.exec_module(package)


class SourceExportTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="c2-source-export-")
        self.root = Path(self.temp.name) / "project"
        self.root.mkdir()
        names = package.EXPLICIT_TEXT | package.PRESENTATION.keys() | {
            "LICENSE", "CMakeLists.txt", "CMakePresets.json", "config/game.toml", "src/common/input.cpp",
            "src/game/input_hooks.cpp", "sdk/cmake/XexRecomp.cmake", "sdk/tools/LLVM-LICENSE.txt",
        }
        for name in names:
            self.put(name, b"presentation\0test" if name in package.PRESENTATION else b"// fixture source\n")
        self.retail = b"known positive-length disc data"
        self.put("launcher/disc_manifest.json", json.dumps({"files": [
            {"path": "Layer01.Arch02", "size": len(self.retail), "sha256": hashlib.sha256(self.retail).hexdigest()},
            {"path": "cmdline.txt", "size": 0, "sha256": hashlib.sha256(b"").hexdigest()},
        ]}).encode())

    def tearDown(self):
        self.temp.cleanup()

    def put(self, name, data):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def collect(self):
        return package.collect_source(self.root)

    def test_explicit_presentation_and_license_exceptions(self):
        self.put("src/common/gps_prompt_font.h", b"const int glyphs[] = {1,2};\n")
        self.put("docs/images/launcher.png", b"screenshot\0test")
        entries = {entry["path"]: entry for entry in self.collect()["files"]}
        for name in package.PRESENTATION:
            self.assertEqual(entries[name]["category"], "presentation")
        self.assertIn("tools/title_update/mspack/COPYING.LIB", entries)
        self.assertIn("sdk/runtime/cpu/freestanding/cstdint", entries)
        self.assertEqual(entries["src/common/gps_prompt_font.h"]["category"], "derived-presentation-source")
        self.assertEqual(entries["docs/images/launcher.png"]["category"], "presentation")

    def test_excluded_data_and_unused_art_never_enter_archive(self):
        for name in ("assets/default.xex", "generated/game/part0.cpp", ".git/config", "tools/cache/secret.py",
                     "src/cache/test.cpp", "src/game/game.dll", "src/game/.env", "src/game/retail.vid",
                     "launcher/assets/cover-bloodshot.jpg", "launcher/assets/native-menu/test.png",
                     "evidence/trace.cpp", "hdd/profile.txt", "CONTINUATION.md", "settings.toml"):
            self.put(name, b"excluded")
        names = {entry["path"] for entry in self.collect()["files"]}
        self.assertNotIn("generated/game/part0.cpp", names)
        self.assertFalse(any("cache" in name or name.endswith((".dll", ".vid", ".jpg")) for name in names))
        self.assertNotIn("CONTINUATION.md", names)

    def test_missing_required_art_or_license_fails_closed(self):
        for name in ("resources/condemned2.ico", "LICENSE", "sdk/runtime/cpu/freestanding/cstdint",
                     "src/common/shaders/xegtao/LICENSE", "src/common/shaders/cacao/LICENSE", "third_party/rexliveless/src/guest_exports.inc",
                     "third_party/rexliveless/assets/fonts/OFL.txt", "tests/rexliveless_guest_fixture.h"):
            path = self.root / name
            original = path.read_bytes()
            path.unlink()
            with self.assertRaisesRegex(ValueError, "Required source inputs absent"):
                self.collect()
            path.write_bytes(original)

    def test_rexliveless_build_inputs_and_notices_survive_export(self):
        manifest = self.collect()
        entries = {entry["path"]: entry for entry in manifest["files"]}
        self.assertTrue((package.REX_TEXT | package.REX_TESTS) <= entries.keys())
        self.assertEqual(manifest["rexliveless"]["base_commit"], package.REX_BASE)
        self.assertIn("User confirmed permission", manifest["rexliveless"]["license_status"])
        self.assertIn("not an upstream MIT license", manifest["rexliveless"]["license_status"])
        self.assertIn("CC0", entries[package.REX_ROOT + "/assets/keys/mouse_left.png"]["provenance"])
        self.assertEqual(entries[package.REX_ROOT + "/assets/fonts/selawik_regular.ttf"]["category"], "presentation")

    def test_rexliveless_private_data_and_unreviewed_assets_are_excluded(self):
        excluded = {
            package.REX_ROOT + "/" + name for name in (
                ".git/config", "assets/sounds/select.wav", "assets/sounds/select.wav.inc",
                "assets/gamerpics/Jlnrtht.jpeg", "assets/gamerpics/uploaded.png", "assets/themes/private.json",
                "accounts.json", "settings.json", "src/local_credentials.json", "logs/guide.log",
                "generated/assets.cpp", "build/fixture.json", "src/unreviewed.cpp",
            )
        } | {"tests/fixtures/accounts.json", "tests/fixtures/private.wav", "tests/generated/guest.cpp"}
        for name in excluded:
            self.put(name, b"private fixture data")
        with patch.object(package.subprocess, "check_output", return_value=package.REX_BASE + "\n"):
            self.assertFalse(excluded & {entry["path"] for entry in self.collect()["files"]})

    def test_rexliveless_allowlist_covers_current_build_references(self):
        # Check the real build declarations, so adding a source or embedded asset
        # cannot silently make the next exported checkout incomplete.
        guide = package.ROOT / package.REX_ROOT
        cmake = (guide / "CMakeLists.txt").read_text(encoding="utf-8")
        for source in re.findall(r"\$\{dir\}/(src/[\w.]+)", cmake):
            self.assertIn(package.REX_ROOT + "/" + source, package.REX_TEXT)
        for name in ("assets.cpp", "key_icons.cpp"):
            source = (guide / "src" / name).read_text(encoding="utf-8")
            for asset in re.findall(r'#include "([^"]+)\.inc"', source):
                if not asset.startswith("sounds/"):  # Optional private sound inputs never ship.
                    self.assertIn(package.REX_ROOT + "/assets/" + asset, package.PRESENTATION)
        tests = (package.ROOT / "tools/rexliveless_tests.cmake").read_text(encoding="utf-8")
        for source in re.findall(r"\$\{root\}/((?:tests|tools)/[\w.]+)", tests):
            self.assertIn(source, package.REX_TESTS)

    def test_captured_world_geometry_and_dependent_probes_are_excluded(self):
        for name in package.EXCLUDED_FILES:
            self.put(name, b"// captured world geometry fixture or dependent probe\n")
        self.put("src/game/dumpster_material_data.h", b"// production material fingerprints\n")
        names = {entry["path"] for entry in self.collect()["files"]}
        self.assertFalse(names & package.EXCLUDED_FILES)
        self.assertIn("src/game/dumpster_material_data.h", names)

    def test_source_changes_and_sdk_fixes_are_exported(self):
        self.put("sdk/runtime/core/input.cpp", b"// locally fixed SDK input\n")
        entry = next(item for item in self.collect()["files"] if item["path"] == "sdk/runtime/core/input.cpp")
        self.assertEqual(entry["sha256"], hashlib.sha256(b"// locally fixed SDK input\n").hexdigest())

    def test_shader_includes_build_rules_and_license_survive_export(self):
        required = {
            "src/common/shaders/xegtao/XeGTAO.hlsli": b"// vendored shader include\n",
            "src/common/shaders/xegtao/condemned2.hlsl": b'#include "XeGTAO.hlsli"\n',
            "cmake/AmbientOcclusion.cmake": b"# shader build rules\n",
            "src/common/shaders/xegtao/LICENSE": b"MIT license fixture\n",
            "src/common/shaders/cacao/LICENSE": b"MIT license fixture\n",
        }
        for name, data in required.items():
            self.put(name, data)
        manifest = self.collect()
        output = Path(self.temp.name) / "shaders.zip"
        package.write_zip(self.root, output, manifest)
        with zipfile.ZipFile(output) as archive:
            for name, data in required.items():
                self.assertEqual(archive.read(name), data)

    def test_credentials_and_disguised_data_are_rejected_without_exposure(self):
        for data, message in (
            (b"github_" + b"pat_" + b"x" * 55, "Potential private credential"),
            (b"-----BEGIN " + b"PRIVATE KEY-----", "Potential private credential"),
            (b"XEX2game", "Retail executable signature"),
            (b"binary\0data", "Binary bytes"),
            (self.retail, "Known playable game data"),
        ):
            self.put("src/game/disguised.cpp", data)
            with self.assertRaisesRegex(ValueError, message) as caught:
                self.collect()
            self.assertNotIn(data.decode("utf-8", errors="replace"), str(caught.exception))

    def test_empty_source_is_not_confused_with_empty_retail_file(self):
        self.put("src/common/empty.cpp", b"")
        self.assertIn("src/common/empty.cpp", {item["path"] for item in self.collect()["files"]})

    def test_deterministic_zip_and_preserved_build_paths(self):
        self.put("tools/build.sh", b"#!/bin/sh\nexit 0\n")
        manifest = self.collect()
        first = Path(self.temp.name) / "one.zip"
        second = Path(self.temp.name) / "two.zip"
        package.write_zip(self.root, first, manifest)
        package.write_zip(self.root, second, manifest)
        self.assertEqual(first.read_bytes(), second.read_bytes())
        with zipfile.ZipFile(first) as archive:
            self.assertIsNone(archive.testzip())
            self.assertEqual(json.loads(archive.read("SOURCE_MANIFEST.json")), manifest)
            self.assertEqual(archive.getinfo("tools/build.sh").external_attr >> 16 & 0o777, 0o755)
            for entry in manifest["files"]:
                self.assertEqual(hashlib.sha256(archive.read(entry["path"])).hexdigest(), entry["sha256"])

    def test_refuses_overwrite_and_discards_only_its_incomplete_zip(self):
        output = Path(self.temp.name) / "release.zip"
        manifest = self.collect()
        output.write_bytes(b"keep existing output")
        with self.assertRaisesRegex(ValueError, "already exists"):
            package.write_zip(self.root, output, manifest)
        self.assertEqual(output.read_bytes(), b"keep existing output")
        output.unlink()
        self.put("src/common/input.cpp", b"changed after audit")
        with self.assertRaisesRegex(ValueError, "Source changed"):
            package.write_zip(self.root, output, manifest)
        self.assertFalse(output.exists())
        self.assertEqual((self.root / "src/common/input.cpp").read_bytes(), b"changed after audit")

    def test_cli_rejects_source_report_and_colliding_output(self):
        for args in (
            ["--report", str(self.root / "config/game.json")],
            ["--report", str(self.root / "out/archive.zip"), "--output", str(self.root / "out/archive.zip")],
            ["--report", str(self.root / "out/audit.json"), "--output", str(self.root / "out/archive.cpp")],
        ):
            with patch.object(sys, "argv", ["package_source", "--root", str(self.root), *args]):
                with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as caught:
                    package.main()
                self.assertEqual(caught.exception.code, 2)
        self.assertFalse((self.root / "config/game.json").exists())

    def test_package_report_cannot_overwrite_audited_input(self):
        folder = self.root / "out/package"
        target = self.put("out/package/support/package-manifest.json", b'{"keep":"existing manifest"}')
        original = target.read_bytes()
        with patch.object(sys, "argv", ["package_source", "--root", str(self.root),
                                       "--audit-package", str(folder), "--report", str(target)]):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as caught:
                package.main()
            self.assertEqual(caught.exception.code, 2)
        self.assertEqual(target.read_bytes(), original)

    def test_linked_source_input_is_rejected(self):
        outside = Path(self.temp.name) / "outside.cpp"
        outside.write_bytes(b"do not export")
        link = self.root / "src/common/link.cpp"
        try:
            link.symlink_to(outside)
        except OSError as error:
            self.skipTest(f"Host cannot create a test symlink: {error.winerror}")
        with self.assertRaisesRegex(ValueError, "Linked export input"):
            self.collect()

    def test_linked_ancestor_is_rejected_even_for_explicit_asset(self):
        ancestor = self.root.resolve() / "resources/fonts"
        actual = package.linked
        with patch.object(package, "linked", side_effect=lambda path: path == ancestor or actual(path)):
            with self.assertRaisesRegex(ValueError, "Linked export input"):
                self.collect()

    def test_package_detects_renamed_game_content_and_user_state(self):
        folder = Path(self.temp.name) / "package"
        folder.mkdir()
        target = folder / "renamed.bin"
        target.write_bytes(self.retail)
        with self.assertRaisesRegex(ValueError, "Known playable game data"):
            package.audit_package(self.root, folder)
        target.unlink()
        for name in ("default.xex", "Condemned2.dll", "TU_unknown", "settings.toml", "save.sav"):
            target = folder / name
            target.write_bytes(b"file")
            with self.assertRaisesRegex(ValueError, "Playable/user/runtime-generated"):
                package.audit_package(self.root, folder)
            target.unlink()
        (folder / "Condemned2.exe").write_bytes(b"MZhost executable fixture")
        self.assertEqual(len(package.audit_package(self.root, folder)["files"]), 1)
        (folder / "unapproved.png").write_bytes(b"not approved art")
        with self.assertRaisesRegex(ValueError, "Unapproved presentation"):
            package.audit_package(self.root, folder)
        (folder / "unapproved.png").unlink()
        (folder / "cover.png").write_bytes((self.root / "launcher/assets/cover-bloodier-title.png").read_bytes())
        self.assertEqual(len(package.audit_package(self.root, folder)["files"]), 2)


if __name__ == "__main__":
    unittest.main(verbosity=2)
