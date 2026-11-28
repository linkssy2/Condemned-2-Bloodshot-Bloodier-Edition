"""Compile exact production content-creation bodies; run only in a fresh scratch folder."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import tempfile

from test_read_container import function

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT / 'sdk/runtime/xam/content.cpp')
    parser.add_argument('--label', default='current')
    args = parser.parse_args()
    if not re.fullmatch(r'[a-zA-Z0-9_-]+', args.label):
        parser.error('label must contain letters, numbers, underscore or dash')
    source = args.source.read_text()
    body = '\n\n'.join(function(source, signature) for signature in (
        'uint32_t Create(', 'std::string RootLink(', 'uint32_t CreateContent('))
    print('production body sha256', hashlib.sha256(body.encode()).hexdigest(), flush=True)
    out = ROOT / 'out/tests/content-flags' / args.label
    out.mkdir(parents=True, exist_ok=True)
    (out / 'production_content_flags.inc').write_text(body)
    vswhere = Path(os.environ.get('ProgramFiles(x86)', 'C:/Program Files (x86)')) / 'Microsoft Visual Studio/Installer/vswhere.exe'
    installation = subprocess.check_output([str(vswhere), '-latest', '-products', '*', '-requires',
        'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath'], text=True).strip()
    if not installation:
        raise RuntimeError('Visual Studio C++ toolchain unavailable')
    vcvars = Path(installation) / 'Common7/Tools/VsDevCmd.bat'
    compiler = Path(installation) / 'VC/Tools/Llvm/x64/bin/clang++.exe'
    executable = out / 'test.exe'
    command = subprocess.list2cmdline([str(compiler), '-std=c++20', '-O2', f'-I{out}',
        str(ROOT / 'tools/test_content_flags.cpp'), '-fuse-ld=lld', '-o', str(executable)])
    build = out / 'build.cmd'
    build.write_text(f'@echo off\ncall "{vcvars}" -arch=amd64 -host_arch=amd64 >nul\n'
                     f'if errorlevel 1 exit /b 1\n{command}\nexit /b %errorlevel%\n')
    result = subprocess.run(['cmd.exe', '/d', '/c', str(build)], capture_output=True, text=True)
    (out / 'build.log').write_text(result.stdout + result.stderr)
    if result.returncode:
        print(result.stdout + result.stderr, flush=True)
        return result.returncode
    with tempfile.TemporaryDirectory(prefix='scratch-', dir=out) as scratch:
        result = subprocess.run([str(executable), scratch], capture_output=True, text=True)
    (out / 'test.log').write_text(result.stdout + result.stderr)
    print(result.stdout + result.stderr, end='', flush=True)
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
