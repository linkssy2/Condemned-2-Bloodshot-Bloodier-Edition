"""Enable native HDR surface discovery in the pinned vkd3d 3.0.1 source."""
import argparse
from pathlib import Path


OLD = '''#ifndef _WIN32
        /* TODO: We need to attempt to dlopen() native DXVK DXGI and handle this more gracefully. */
        "VK_KHR_xcb_surface",
        "VK_KHR_xlib_surface",
        "VK_KHR_wayland_surface",
#endif'''
NEW = OLD.replace('        "VK_KHR_xcb_surface",',
                  '        VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME,\n        "VK_KHR_xcb_surface",')


def adapt(source: str) -> str:
    if source.count(NEW) == 1 and OLD not in source:
        return source
    if source.count(OLD) != 1 or 'VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME' in source:
        raise ValueError('Unsupported native vkd3d source; expected the pinned 3.0.1 instance-extension list')
    return source.replace(OLD, NEW)


def check_library(path: Path) -> None:
    data = path.read_bytes()
    if not data.startswith(b'\x7fELF') or b'VK_EXT_swapchain_colorspace\0' not in data:
        raise ValueError('Native vkd3d library lacks HDR surface discovery; apply prepare_vkd3d_linux.py and rebuild/install it')


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--source', type=Path, help='Pinned vkd3d source root to patch before building')
    action.add_argument('--check-library', type=Path, help='Check the installed native d3d12core ELF before building the host')
    args = parser.parse_args()
    if args.check_library:
        check_library(args.check_library)
    else:
        path = args.source / 'libs/d3d12core/main.c'
        source = path.read_text(encoding='utf-8')
        changed = adapt(source)
        if source != changed:
            path.write_text(changed, encoding='utf-8', newline='\n')


if __name__ == '__main__':
    main()
