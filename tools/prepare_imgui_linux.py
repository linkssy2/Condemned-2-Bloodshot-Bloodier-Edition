"""Adapt the pinned upstream DX12 backend for native vkd3d; retain its full license."""
import argparse
from pathlib import Path

def adapt(source: str) -> str:
    def replace(old, new, expected=1):
        nonlocal source
        if source.count(old) != expected:
            raise ValueError(f"Unsupported ImGui DX12 source: expected {expected} occurrences of {old!r}")
        source = source.replace(old, new)
    replace('#include <d3d12.h>', '#include "gpu/imgui_native.h"')
    replace('#include <dxgi1_4.h>', '')
    replace('#include <d3dcompiler.h>', '')
    start = source.index('        // Load d3d12.dll and D3D12SerializeRootSignature()')
    end = source.index('        ID3DBlob* blob = nullptr;', start)
    source = source[:start] + '        auto D3D12SerializeRootSignatureFn = &D3D12SerializeRootSignature;\n\n' + source[end:]
    replace('CreateEvent(0, 0, 0, 0)', 'gpu::native::CreateEvent()')
    replace('WaitForSingleObject(event, INFINITE)', 'gpu::native::WaitEvent(event)')
    replace('CloseHandle(event)', 'gpu::native::CloseEvent(event)')
    replace('ZeroMemory(&desc, sizeof(desc))', 'memset(&desc, 0, sizeof(desc))')
    replace('ZeroMemory(&srvDesc, sizeof(srvDesc))', 'memset(&srvDesc, 0, sizeof(srvDesc))')
    for kind, stage in [('vertex', 'vs'), ('pixel', 'ps')]:
        replace(f'D3DCompile({kind}Shader, strlen({kind}Shader), nullptr, nullptr, nullptr, "main", "{stage}_5_0", 0, 0, &{kind}ShaderBlob, nullptr)',
                f'ImGuiNativeCompile({kind}Shader, strlen({kind}Shader), "{stage}_5_0", &{kind}ShaderBlob)')
    return source

if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--source', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    text = adapt(a.source.read_text(encoding='utf-8'))
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(text, encoding='utf-8')
    header = a.source.with_suffix('.h').read_text(encoding='utf-8')
    old = '#include <dxgiformat.h>'
    if header.count(old) != 1:
        raise ValueError('Unsupported ImGui DX12 header')
    a.output.with_suffix('.h').write_text(header.replace(old, '#include "gpu/native_d3d12.h"'), encoding='utf-8')
