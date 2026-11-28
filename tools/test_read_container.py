"""Compile isolated tests of the exact production ReadContainer body, with real XDK layouts."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import tomllib

ROOT = Path(__file__).resolve().parents[1]


def function(source, signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT / 'sdk/runtime/xdk/d3d9.cpp')
    parser.add_argument('--label', default='current')
    args = parser.parse_args()
    if not re.fullmatch(r'[a-zA-Z0-9_-]+', args.label):
        parser.error('label must contain letters, numbers, underscore or dash')
    source = args.source.read_text()
    body = '\n\n'.join(function(source, signature) for signature in (
        'std::vector<uint32_t> ReadWords(', 'bool ReadContainer('))
    print('production body sha256', hashlib.sha256(body.encode()).hexdigest(), flush=True)
    required = set(re.findall(r'XDK_([A-Za-z0-9_]+)', body))
    vswhere = Path(os.environ.get('ProgramFiles(x86)', 'C:/Program Files (x86)')) / 'Microsoft Visual Studio/Installer/vswhere.exe'
    installation = subprocess.check_output([str(vswhere), '-latest', '-products', '*', '-requires',
        'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath'], text=True).strip()
    if not installation:
        raise RuntimeError('Visual Studio C++ toolchain unavailable')
    vcvars = Path(installation) / 'Common7/Tools/VsDevCmd.bat'
    compiler = Path(installation) / 'VC/Tools/Llvm/x64/bin/clang++.exe'
    profiles = {
        '6534': ['config/xdk6534-disc-candidate.toml', 'config/xdk6534-shader.toml'],
        '2417': ['sdk/xdk/2417/layout.toml'],
    }
    failed = False
    for name, files in profiles.items():
        layout = {}
        for file in files:
            layout.update(tomllib.loads((ROOT / file).read_text())['layout'])
        out = ROOT / 'out/tests/read-container' / args.label / name
        out.mkdir(parents=True, exist_ok=True)
        (out / 'production_read_container.inc').write_text(body)
        (out / 'test_layout.h').write_text('#pragma once\n' + ''.join(
            f'#define XDK_{key} 0x{layout.get(key, 0xFFFFFFFF):X}u\n' for key in sorted(required)))
        executable = out / 'test.exe'
        command = subprocess.list2cmdline([str(compiler), '-std=c++20', '-O2', f'-I{out}',
            str(ROOT / 'tools/test_read_container.cpp'), '-fuse-ld=lld', '-o', str(executable)])
        build = out / 'build.cmd'
        build.write_text(f'@echo off\ncall "{vcvars}" -arch=amd64 -host_arch=amd64 >nul\n'
                         f'if errorlevel 1 exit /b 1\n{command}\nexit /b %errorlevel%\n')
        result = subprocess.run(['cmd.exe', '/d', '/c', str(build)], capture_output=True, text=True)
        (out / 'build.log').write_text(result.stdout + result.stderr)
        if result.returncode:
            print(result.stdout + result.stderr, flush=True)
            return result.returncode
        run = [str(executable)]
        asset = ROOT / 'evidence/xdk-shader-assets/shaderlibraries/yeti.shaderlib'
        if name == '6534' and asset.exists():
            run.append(str(asset))
        result = subprocess.run(run, capture_output=True, text=True)
        (out / 'test.log').write_text(result.stdout + result.stderr)
        print(f'layout {name}:\n{result.stdout}{result.stderr}', end='', flush=True)
        failed |= result.returncode != 0
    return int(failed)


if __name__ == '__main__':
    raise SystemExit(main())
