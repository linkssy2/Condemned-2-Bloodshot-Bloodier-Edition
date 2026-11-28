# Condemned 2 title update preparation

This offline utility extracts and applies the user-supplied title update with the
active XEXRecomp loader, its AES implementation, and libmspack's LZX decoder. It
does not run Xenia or use RexGlue. The installed game runtime remains XEXRecomp.

The original disc executable is preserved at `assets/base/default.xex`. The
extracted patch and normalized updated executable are in `assets/update`.
The root build uses a copy of the normalized executable at `assets/default.xex`.

1. Run `python tools/title_update/extract.py TU_19KA1VF_0000004000000.00000000000G1 assets/update --manifest evidence/title-update-extraction.json`.
2. Run `tools\title_update\build.cmd` from a Windows command prompt.
3. Run `out\tools\apply-title-update.exe assets\base\default.xex assets\update\default.xexp assets\update\default.xex`.
4. Run `python -B tools/title_update/test_update.py`.

The patcher refuses an existing output. Extraction accepts existing identical
files but refuses different contents. The package SHA256, every extracted data
block SHA1, the source XEX signature digest, source and target versions, delta
image keys, and every encrypted patch block SHA1 are checked. The normalized
result is loaded again by XEXRecomp and its complete memory image is compared.
This proves offline preparation; it does not prove gameplay or sound.

The normalized output stores the patched image without compression or encryption
for XEXRecomp. Its modified header is not a console-authenticated retail XEX.

Expected SHA256 values:

| File | SHA256 |
| --- | --- |
| Supplied title update | `1ce63d845307c18873b737c4cb6d0ed0622e994aaa6d24ab14654530061e12be` |
| Original disc XEX | `554b2ae2c3abfe6f33d6b7c7616e89c725c8008cff675f481a6df918110310fd` |
| Extracted XEXP | `fef2cc32be1fe738b0fee1dea7a579cf1f0515745a3466bda593dbad733ae4ef` |
| Normalized updated XEX | `89471c4a46b2efc94e7a8d5c8995cb1e6a821079f2810b642a4a27c11e880afc` |

The patch updates XEX version `0x1` to `0x201`, entry point `0x821792C0`,
title ID `0x534507EF`, and an image size of 10,485,760 bytes. Application consumes
one header delta, 310 image deltas, and 14 authenticated patch blocks.

The independent format reference is [Xenia's XEX patch loader](https://github.com/xenia-project/xenia/blob/95a5c3ee250f80c3b9d139658649d9ffb6db3eec/src/xenia/cpu/xex_module.cc)
and [LZX adapter](https://github.com/xenia-project/xenia/blob/95a5c3ee250f80c3b9d139658649d9ffb6db3eec/src/xenia/cpu/lzx.cc).
Xenia's BSD license is retained in `LICENSE.Xenia`. The unchanged libmspack subset
in `mspack/` is LGPL-2.1; its license is retained in `mspack/COPYING.LIB`.
Pinned URLs and source hashes are in `evidence/title-update-source-provenance.json`.
