"""Test the production SetGammaRamp wrapper with the title's configured layout."""
from pathlib import Path
import hashlib
import tomllib

root = Path(__file__).resolve().parents[1]
config = tomllib.loads((root / 'config/xdk6534.toml').read_text())
source = (root / 'sdk/runtime/xdk/d3d9.cpp').read_text()
start = source.index('HLE_AFTER(D3DDevice_SetGammaRamp)')
opening = source.index('{', start)
end, depth = opening + 1, 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
body = source[start:end]
out = root / 'out/tests/display-gamma'
out.mkdir(parents=True, exist_ok=True)
address = config['symbols']['D3DDevice_SetGammaRamp']
offset = config['layout']['Device_GammaRamp']
(out / 'image_symbols.h').write_text(
    '#pragma once\n'
    f'#define SUB_D3DDevice_SetGammaRamp sub_{address:08X}\n'
    f'#define IMP_D3DDevice_SetGammaRamp __imp__sub_{address:08X}\n'
    f'#define XDK_Device_GammaRamp 0x{offset:X}\n')
(out / 'gamma_hook.inc').write_text(body + '\n')
print('production gamma hook sha256', hashlib.sha256(body.encode()).hexdigest(), flush=True)
