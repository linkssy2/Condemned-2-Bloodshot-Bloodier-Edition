"""Windows package configuration checks; all writes use isolated temporary folders."""
import asyncio
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import sys
import tempfile
import tomllib
import unittest
from unittest import mock

spec = importlib.util.spec_from_file_location("package_launcher", Path(__file__).with_name("package_launcher.py"))
packager = importlib.util.module_from_spec(spec)
spec.loader.exec_module(packager)


class PackageConfigurationTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.compiler = self.root / "compiler"
        self.config = self.compiler / "config"
        self.config.mkdir(parents=True)
        self.output = self.root / "package"
        self.write("game.toml", 'includes = ["hooks.toml"]\n[xex]\nlibrary = "Condemned2.dll"\n')
        self.write("hooks.toml", 'includes = [\n "common.toml", # supported TOML syntax\n]\n')
        self.write("common.toml", '[symbols]\nHandler = 0x82000000\n')
        self.write("game.overrides", "sub_82000000\n")

    def write(self, name, text):
        (self.config / name).write_text(text, encoding="utf-8")

    def test_generated_multiplayer_edits_match_current_build(self):
        # Each new guest hook can move a patch or invalidate its input digest.
        generated = packager.ROOT / "out/build/multiplayer/source/generated/game"
        if not generated.is_dir():
            self.skipTest("Build the unified Windows runtime to check its generated units")
        self.enterContext(mock.patch.object(sys, "path", [str(packager.ROOT), *sys.path]))
        from multiplayer import gameplay
        units = json.loads((gameplay.EDITS / "units.json").read_bytes())
        self.assertIn("16", units)
        for unit, hashes in units.items():
            with self.subTest(unit=unit):
                source = generated / f"ppc_recomp.{unit}.cpp"
                gameplay._merge(source, self.root, *hashes)
        merged = (self.root / "ppc_recomp.16.cpp").read_bytes()
        self.assertEqual(merged.count(b"HoldFilmBurnBoundary(ctx, base)"), 1)
        self.assertIn(b"if (!C2CommunityActive()) return campaign_", merged)

    def test_multiplayer_package_uses_local_edits(self):
        (self.compiler / "Arch02.dll").write_bytes(b"fixture decoder")
        packager.include_multiplayer(self.output, self.compiler)
        folder = self.output / "support/payload/multiplayer"
        for name in ("overlays.py", "overlay_edits.json", "Arch02.dll", "moves.json", "hands.json"):
            self.assertTrue((folder / name).is_file(), name)
        self.assertFalse(any(p.suffix in {".ranges", ".patch"} for p in folder.rglob("*")))

    def test_matchmaking_log_requires_diagnostic_launch(self):
        self.enterContext(mock.patch.dict(sys.modules))
        paths = [str(packager.ROOT / name) for name in ("multiplayer", "launcher")]
        self.enterContext(mock.patch.object(sys, "path", [*paths, *sys.path]))
        from adapter import Adapter

        async def publish():
            client = Adapter(self.root, self.root, None)
            client.client = mock.Mock(token="fixture", api=mock.AsyncMock(return_value=(200, {})))
            listing = {"id": "abcdef0123456789", "slots_public": 2, "filled_public": 1}
            result = await client.api("POST", "/api/sessions", listing, "Bearer fixture")
            self.assertEqual(result, (200, {}))
            self.assertEqual(client.last_listing, listing["id"].upper())

        log = self.root / "matchmaking.txt"
        with mock.patch.dict(os.environ, {"C2_MATCH_NETWORK": "1"}):
            os.environ.pop("C2_DIAGNOSTICS", None)
            asyncio.run(publish())
            self.assertFalse(log.exists())
            os.environ["C2_DIAGNOSTICS"] = "1"
            asyncio.run(publish())
            self.assertIn("Publish 200 public slots used 1/2", log.read_text())
            before = log.read_bytes()
            os.environ["C2_DIAGNOSTICS"] = "0"
            asyncio.run(publish())
            self.assertEqual(log.read_bytes(), before)

    def test_generated_overlays_match_mp_v1(self):
        root = packager.ROOT
        build = root / "out/build/multiplayer/native"
        if not (build / "Arch02.dll").is_file() or not all(
                (root / "assets" / f"Layer0{i}.Arch02").is_file() for i in (1, 2)):
            self.skipTest("Requires the Windows decoder and local US game archives")
        folder = root / "multiplayer"
        spec = importlib.util.spec_from_file_location("overlays", folder / "overlays.py")
        overlays = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(overlays)
        # Windows locks loaded DLLs until exit. Use the built decoder in place.
        decoder = overlays.ctypes.CDLL(str(build / "Arch02.dll"))
        self.enterContext(mock.patch.object(overlays.ctypes, "CDLL", return_value=decoder))
        for index, name in enumerate(("moves", "hands"), 1):
            source = root / "assets" / f"Layer0{index}.Arch02"
            expected = json.loads((folder / (name + ".json")).read_bytes())
            with source.open("rb") as stream:
                self.assertEqual(hashlib.file_digest(stream, "sha256").hexdigest(), expected["source"])
            result = overlays.generate(name, source, lambda: None)
            self.assertEqual(hashlib.sha256(result).hexdigest(), expected["patch"])
        with self.assertRaisesRegex(ValueError, "Truncated"):
            overlays.generate("moves", folder / "moves.json", lambda: None)

    def test_copy_contains_only_selected_image_closure_and_exact_overrides(self):
        self.write("diagnostic.toml", '[xex]\nlibrary = "Condemned2.dll"\n')
        (self.compiler / "clang.exe").write_bytes(b"fixture compiler")
        (self.compiler / "work").mkdir()
        (self.compiler / "work/old.obj").write_bytes(b"generated code")
        (self.compiler / "private.pdb").write_bytes(b"symbols")
        for name in ("private.log", "private.dmp"):
            (self.compiler / name).write_bytes(b"private diagnostic data")
        for name in ("logs", "diagnostics", "captures"):
            (self.compiler / name).mkdir()
            (self.compiler / name / "private.bin").write_bytes(b"private diagnostic data")
        original = {path.name: path.read_bytes() for path in self.config.iterdir()}
        packager.copy_compiler(self.compiler, self.output)
        self.assertEqual({path.name for path in (self.output / "config").iterdir()},
                         {"game.toml", "hooks.toml", "common.toml", "game.overrides"})
        images = []
        for path in (self.output / "config").glob("*.toml"):
            with path.open("rb") as stream:
                if "xex" in tomllib.load(stream):
                    images.append(path.name)
            self.assertEqual(path.read_bytes(), original[path.name])
        self.assertEqual(images, ["game.toml"])
        self.assertEqual((self.output / "config/game.overrides").read_bytes(), original["game.overrides"])
        self.assertEqual((self.output / "clang.exe").read_bytes(), b"fixture compiler")
        self.assertFalse((self.output / "work").exists())
        self.assertFalse((self.output / "private.pdb").exists())
        for name in ("private.log", "private.dmp", "logs", "diagnostics", "captures"):
            self.assertFalse((self.output / name).exists())
        self.assertEqual({path.name: path.read_bytes() for path in self.config.iterdir()}, original)

    def test_nonlocal_or_invalid_includes_fail_before_copy(self):
        for include in ('"../outside.toml"', '"sub/other.toml"', '"sub\\\\other.toml"',
                        '"C:outside.toml"', '"other.txt"', '17'):
            with self.subTest(include=include):
                self.write("hooks.toml", f"includes = [{include}]\n")
                with self.assertRaisesRegex(RuntimeError, "local TOML filename"):
                    packager.copy_compiler(self.compiler, self.output)
                self.assertFalse(self.output.exists())

    def test_missing_include_and_overrides_fail_before_copy(self):
        (self.config / "common.toml").unlink()
        with self.assertRaisesRegex(RuntimeError, "configuration missing or linked"):
            packager.copy_compiler(self.compiler, self.output)
        self.assertFalse(self.output.exists())
        self.write("common.toml", "")
        (self.config / "game.overrides").unlink()
        with self.assertRaisesRegex(RuntimeError, "overrides missing or linked"):
            packager.copy_compiler(self.compiler, self.output)
        self.assertFalse(self.output.exists())

    def test_wrong_include_type_and_invalid_toml_are_rejected(self):
        self.write("hooks.toml", 'includes = "common.toml"\n')
        with self.assertRaisesRegex(RuntimeError, "includes must be an array"):
            packager.compiler_configurations(self.config)
        self.write("hooks.toml", 'includes = ["common.toml"\n')
        with self.assertRaises(tomllib.TOMLDecodeError):
            packager.compiler_configurations(self.config)

    def test_included_image_is_rejected_even_with_same_library(self):
        self.write("common.toml", '[xex]\nlibrary = "Condemned2.dll"\n')
        with self.assertRaisesRegex(RuntimeError, "another game image"):
            packager.copy_compiler(self.compiler, self.output)
        self.assertFalse(self.output.exists())

    def test_selected_image_is_required(self):
        for text in ('[xex]\nlibrary="Other.dll"\n', 'xex = 7\n', ''):
            with self.subTest(text=text):
                self.write("game.toml", text)
                with self.assertRaisesRegex(RuntimeError, "must select Condemned2.dll"):
                    packager.compiler_configurations(self.config)

    def test_linked_configuration_directory_files_and_overrides_are_rejected(self):
        original = Path.is_symlink
        for linked in (self.config, self.config / "hooks.toml", self.config / "game.overrides"):
            with self.subTest(linked=linked):
                with mock.patch.object(Path, "is_symlink", lambda path: path == linked or original(path)):
                    with self.assertRaisesRegex(RuntimeError, "linked"):
                        packager.copy_compiler(self.compiler, self.output)
                self.assertFalse(self.output.exists())
        with mock.patch.object(Path, "is_junction", lambda path: path == self.config):
            with self.assertRaisesRegex(RuntimeError, "directory is linked"):
                packager.copy_compiler(self.compiler, self.output)
        self.assertFalse(self.output.exists())

    def test_current_compiler_payload_has_one_selected_game_image(self):
        actual = packager.compiler_configurations(packager.ROOT / "out/build/release/compiler/config")
        self.assertIn("game.overrides", actual)
        self.assertIn("native_tool_wheel.toml", actual)
        self.assertNotIn("xdk6534-disc-candidate.toml", actual)
        images = []
        for name, path in actual.items():
            if path.suffix == ".toml":
                with path.open("rb") as stream:
                    if "xex" in tomllib.load(stream):
                        images.append(name)
        self.assertEqual(images, ["game.toml"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
