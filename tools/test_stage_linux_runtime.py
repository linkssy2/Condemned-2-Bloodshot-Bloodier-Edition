"""Build-only staging safeguards; all destinations are isolated temporary folders."""
import importlib.util
import ctypes
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("stager", Path(__file__).with_name("stage_linux_runtime.py"))
stager = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stager)


class StagingTests(unittest.TestCase):
    @unittest.skipUnless(stager.CURL.is_file() and all(shutil.which(name) for name in ('strip', 'patchelf', 'ldd', 'dpkg-query')),
                         'requires Ubuntu native libcurl and ELF staging tools')
    def test_runtime_loaded_curl_has_portable_dependency_closure_and_notices(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            original = stager.digest(stager.CURL)
            service = stager.Stager(root, root / 'package', root)
            service.library(stager.CURL, 'libcurl.so.4')
            self.assertEqual(stager.digest(stager.CURL), original)
            staged = service.output / 'lib/libcurl.so.4'
            loaded = ctypes.CDLL(str(staged))
            loaded.curl_version.restype = ctypes.c_char_p
            self.assertTrue(loaded.curl_version().startswith(b'libcurl/'))
            dependencies = subprocess.check_output(['ldd', str(staged)], text=True)
            self.assertNotIn('not found', dependencies)
            for line in dependencies.splitlines():
                match = re.match(r'\s*(\S+) => (/.+) \(0x[0-9a-f]+\)', line)
                if match and match[1] not in stager.SYSTEM:
                    self.assertTrue(Path(match[2]).is_relative_to(service.output), line)
            self.assertTrue(list((service.output / 'licenses/native').glob('libcurl*.copyright')))

    @unittest.skipUnless(all(shutil.which(name) for name in ('cc', 'readelf', 'strip', 'patchelf')),
                         'requires native ELF build and staging tools')
    def test_elf_export_sections_and_original_survive_portable_staging(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            code = root / 'probe.c'
            code.write_text('int stage_probe(void) { return 42; }\n')
            source = root / 'probe.so'
            subprocess.run(['cc', '-shared', '-fPIC', '-g', '-fcf-protection=full',
                            '-Wl,-z,ibtplt', str(code), '-o', str(source)], check=True)
            original = source.read_bytes()
            output = root / 'package'; output.mkdir()
            staged = stager.Stager(root, output, root).elf(source, 'lib/probe.so', '$ORIGIN/portable-libraries')
            self.assertEqual(source.read_bytes(), original)
            sections = subprocess.check_output(['readelf', '-SW', str(staged)], text=True)
            symbols = subprocess.check_output(['readelf', '--dyn-syms', '-W', str(staged)], text=True)
            text_index = re.search(r'\[\s*(\d+)\]\s+\.text\s', sections).group(1)
            exported = next(line.split() for line in symbols.splitlines() if line.endswith(' stage_probe'))
            self.assertEqual(exported[6], text_index)
            self.assertNotIn('.symtab', sections)
            self.assertNotIn('.debug_info', sections)
            self.assertIn('.eh_frame', sections)
            self.assertEqual(subprocess.check_output(['patchelf', '--print-rpath', str(staged)], text=True).strip(),
                             '$ORIGIN/portable-libraries')

    def test_only_selected_configuration_closure_is_packaged(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "game.toml").write_text('includes = ["hooks.toml"]\n[xex]\nlibrary="Condemned2.dll"\n')
            (root / "hooks.toml").write_text('includes = ["common.toml"]\n')
            (root / "common.toml").write_text('[symbols]\n')
            (root / "diagnostic.toml").write_text('[xex]\nlibrary="Condemned2.dll"\n')
            self.assertEqual(set(stager.configurations(root)), {"game.toml", "hooks.toml", "common.toml"})
            (root / "hooks.toml").write_text('includes = ["../outside.toml"]\n')
            with self.assertRaisesRegex(RuntimeError, "local TOML filename"):
                stager.configurations(root)
            (root / "hooks.toml").write_text('includes = [\n"common.toml"\n]\n')
            with self.assertRaisesRegex(RuntimeError, "Unsupported compiler include array"):
                stager.configurations(root)
        actual = stager.configurations(stager.ROOT / "config")
        self.assertIn("game.toml", actual)
        self.assertIn("native_tool_wheel.toml", actual)
        self.assertNotIn("xdk6534-disc-candidate.toml", actual)

    def test_redirected_output_and_nested_destination_preserve_outside(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            outside = root / "outside"; outside.mkdir()
            source = root / "source"; source.write_bytes(b"native input")
            output = root / "package"; output.mkdir()
            service = stager.Stager(root, output, root)
            (output / "payload").mkdir()
            (output / "payload/tools").symlink_to(outside, target_is_directory=True)
            with self.assertRaisesRegex(RuntimeError, "must not be redirected"):
                service.copy(source, "payload/tools/apply-title-update")
            self.assertEqual(list(outside.iterdir()), [])
            with self.assertRaisesRegex(RuntimeError, "must not be redirected"):
                service.copy(source, "../outside/escape")
            linked = root / "linked"; linked.symlink_to(output, target_is_directory=True)
            with self.assertRaisesRegex(RuntimeError, "ancestors must not be redirected"):
                stager.Stager(root, linked, root)
            service.copy(source, "safe/file")
            self.assertEqual((output / "safe/file").read_bytes(), b"native input")
            with self.assertRaisesRegex(RuntimeError, "Refusing to overwrite"):
                service.copy(source, "safe/file")
            self.assertEqual(list(outside.iterdir()), [])


if __name__ == "__main__":
    unittest.main(verbosity=2)
