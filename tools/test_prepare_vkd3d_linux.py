"""The pinned native adaptation must fail closed when its source context changes."""
import tempfile
import unittest
from pathlib import Path

from prepare_vkd3d_linux import OLD, NEW, adapt, check_library


class NativeHdrPatchTests(unittest.TestCase):
    def test_patch_and_repeat(self):
        source = 'prefix\n' + OLD + '\nsuffix'
        result = adapt(source)
        self.assertEqual(result, 'prefix\n' + NEW + '\nsuffix')
        self.assertEqual(adapt(result), result)

    def test_unknown_or_ambiguous_source(self):
        for source in ('', OLD.replace('xlib', 'unknown'), OLD + OLD, OLD + NEW,
                       NEW + NEW, OLD + '\nVK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME'):
            with self.subTest(source=source), self.assertRaises(ValueError):
                adapt(source)

    def test_installed_dependency_check(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'd3d12core.so'
            for data in (b'', b'\x7fELF stale', b'VK_EXT_swapchain_colorspace\0'):
                path.write_bytes(data)
                with self.assertRaises(ValueError):
                    check_library(path)
            path.write_bytes(b'\x7fELF\0VK_EXT_swapchain_colorspace\0')
            check_library(path)


if __name__ == '__main__':
    unittest.main()
