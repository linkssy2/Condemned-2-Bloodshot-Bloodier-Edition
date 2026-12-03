"""Embed pinned CACAO HLSL for the standalone GPU fixture."""
from pathlib import Path
import sys

root = Path(__file__).resolve().parent
core = (root / "ffx_cacao.hlsl").read_text(encoding="utf-8-sig")
for name in ("ffx_cacao_defines.h", "ffx_cacao_bindings.hlsl"):
    token = f'#include "{name}"'
    assert core.count(token) == 1
    core = core.replace(token, (root / name).read_text(encoding="utf-8-sig"))
wrapper = (root / "condemned2.hlsl").read_text(encoding="utf-8-sig")
assert wrapper.count('#include "ffx_cacao.hlsl"') == 1
source = wrapper.replace('#include "ffx_cacao.hlsl"', core)
assert ')C2CACAO"' not in source
output = Path(sys.argv[1])
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text('#pragma once\nnamespace condemned2 { inline constexpr char kCacaoShader[] = R"C2CACAO(\n'
                  + source + '\n)C2CACAO"; }\n', encoding="utf-8", newline="\n")
