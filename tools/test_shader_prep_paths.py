"""Exercise the real shader helper with synthetic files, never game data."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--exe', type=Path, required=True)
args = parser.parse_args()
exe = args.exe.resolve()
root = Path(__file__).resolve().parents[1] / 'out/tests'
root.mkdir(parents=True, exist_ok=True)
results = []
with tempfile.TemporaryDirectory(prefix='shader-paths-', dir=root) as temporary:
    base = Path(temporary)
    for case, depth in [('short', 0), ('unicode-é-測試', 0), ('long', 6), ('long-root', 6)]:
        assets = base / case / 'assets'
        nested = assets
        for i in range(depth):
            nested /= str(i) + '-' + 'a' * 45
        nested.mkdir(parents=True)
        if case == 'long-root':
            assets = nested
        (nested / 'probe.txt').write_text('synthetic file')
        for library in (False, True):
            if library:
                (nested / 'probe.shaderlib').write_bytes(b'not a shader library')
            result = subprocess.run([str(exe), '--assets', str(assets), '--output',
                                     str(assets.parent / ('output-' + str(library)))],
                                    capture_output=True, text=True, encoding='utf-8', timeout=30)
            expected = ('Original shader library contains no valid shaders' if library
                        else 'Original default.xex is missing')
            assert result.returncode != 0 and expected in result.stdout, (case, result.stdout, result.stderr)
            results.append(dict(case=case, library=library, path_length=len(str(nested)), passed=True))
    # Symlink/junction sources must not be followed into a shader library.
    target = base / 'target'
    target.mkdir()
    (target / 'invalid.shaderlib').write_bytes(b'not a shader library')
    assets = base / 'links'
    assets.mkdir()
    link = assets / 'redirect'
    if os.name == 'nt':
        subprocess.run(['powershell.exe', '-NoProfile', '-Command',
                        '$ErrorActionPreference="Stop"; New-Item -ItemType Junction -Path $env:C2_TEST_LINK -Target $env:C2_TEST_TARGET | Out-Null'],
                       env=dict(os.environ, C2_TEST_LINK=str(link), C2_TEST_TARGET=str(target)),
                       check=True, capture_output=True)
    else:
        link.symlink_to(target, target_is_directory=True)
    result = subprocess.run([str(exe), '--assets', str(assets), '--output', str(base / 'link-output')],
                            capture_output=True, text=True, encoding='utf-8', timeout=30)
    assert 'Original default.xex is missing' in result.stdout, (result.stdout, result.stderr)
    # Remove only the junction itself before TemporaryDirectory cleans up fixtures.
    if os.name == 'nt':
        link.rmdir()
    else:
        link.unlink()
    results.append(dict(case='reparse-not-followed', passed=True))
print(json.dumps(results, ensure_ascii=True))
