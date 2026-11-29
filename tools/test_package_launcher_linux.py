#!/usr/bin/env python3
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import package_launcher_linux as bundle


class PackagingTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(prefix="launcher-package-test-")
        self.base=Path(self.temp.name)
    def tearDown(self):self.temp.cleanup()
    def test_existing_user_folder_is_untouched(self):
        root=self.base/"existing";root.mkdir();sentinel=root/"settings.toml";sentinel.write_text("keep")
        with self.assertRaises(RuntimeError):bundle.Package(root)
        self.assertEqual(sentinel.read_text(),"keep")
    def test_redirected_output_and_parent_rejected(self):
        actual=self.base/"actual";actual.mkdir();link=self.base/"link";link.symlink_to(actual,target_is_directory=True)
        for root in (link,link/"new"):
            with self.assertRaises(RuntimeError):bundle.Package(root)
        self.assertEqual(list(actual.iterdir()),[])
    def test_exact_duplicate_and_conflict(self):
        package=bundle.Package(self.base/"package");source=self.base/"input";source.write_bytes(b"verified")
        destination=package.file(source,"payload/file");package.file(source,"payload/file")
        self.assertEqual(destination.read_bytes(),b"verified")
        source.write_bytes(b"different")
        with self.assertRaises(RuntimeError):package.file(source,"payload/file")
        self.assertEqual(destination.read_bytes(),b"verified")
        with self.assertRaises(RuntimeError):package.file(source,"../outside")
    def test_copy_readback_mismatch_rejected(self):
        package=bundle.Package(self.base/"package");source=self.base/"input";source.write_bytes(b"verified")
        with patch.object(bundle.shutil,"copy2",side_effect=lambda src,dst,**_:dst.write_bytes(b"damaged")):
            with self.assertRaisesRegex(RuntimeError,"readback"):package.file(source,"payload/file")
        self.assertEqual(package.copied,{})
    def test_host_platform_and_gpu_libraries_excluded(self):
        output="libgtk-3.so.0 => /usr/lib/libgtk-3.so.0 (0x123)\nlibc.so.6 => /lib/libc.so.6 (0x123)\nlibstdc++.so.6 => /lib/libstdc++.so.6 (0x123)\nlibgcc_s.so.1 => /lib/libgcc_s.so.1 (0x123)\nlibvulkan.so.1 => /lib/libvulkan.so.1 (0x123)\nlibGL.so.1 => /lib/libGL.so.1 (0x123)\n"
        with patch.object(bundle,"run",return_value=output):self.assertEqual(bundle.dependency_paths("fixture"),{"libgtk-3.so.0":Path("/usr/lib/libgtk-3.so.0")})
        with patch.object(bundle,"run",return_value="missing.so => not found"):
            with self.assertRaises(RuntimeError):bundle.dependency_paths("fixture")

    def test_python_test_extensions_excluded_from_copy_and_dependency_seeds(self):
        stdlib=self.base/"stdlib";extensions=stdlib/"lib-dynload";extensions.mkdir(parents=True)
        removed=("_testcapi", "_testbuffer", "_testinternalcapi", "_testmultiphase",
                 "_ctypes_test", "_xxtestfuzz", "xxlimited", "xxlimited_35")
        kept=("_ssl", "_hashlib", "_ctypes", "_asyncio", "select", "zlib")
        names=lambda modules:{name+".cpython-310-x86_64-linux-gnu.so" for name in modules}
        for name in names(removed+kept):(extensions/name).write_bytes(b"fixture")
        (stdlib/"test").mkdir();(stdlib/"test/fixture.so").write_bytes(b"test dependency")
        package=bundle.Package(self.base/"package")
        with patch.object(package,"owner"):
            package.tree(stdlib,"python",bundle.PYTHON_EXCLUDED)
        copied={Path(path).name for path in package.copied}
        seeds={path.name for path in bundle.tree_files(stdlib,bundle.PYTHON_EXCLUDED) if path.suffix==".so"}
        self.assertEqual(copied,names(kept))
        self.assertEqual(seeds,names(kept))


if __name__=="__main__":unittest.main(verbosity=2)
