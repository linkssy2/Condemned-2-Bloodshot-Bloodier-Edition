"""Windows package configuration checks; all writes use isolated temporary folders."""
import importlib.util
from pathlib import Path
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
