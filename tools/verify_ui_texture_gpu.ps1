$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$output = Join-Path $root 'evidence/rexliveless-compat/ui-texture-gpu'
New-Item -ItemType Directory -Force -Path $output | Out-Null
$sourcePath = Join-Path $root 'sdk/runtime/gpu/d3d12.cpp'
$source = [IO.File]::ReadAllText($sourcePath)

function Extract-Function([string]$marker) {
    $start = $source.IndexOf($marker, [StringComparison]::Ordinal)
    if ($start -lt 0 -or $source.IndexOf($marker, $start + 1, [StringComparison]::Ordinal) -ge 0) {
        throw "Expected exactly one production function: $marker"
    }
    $opening = $source.IndexOf('{', $start)
    if ($opening -lt 0) { throw "Missing function body: $marker" }
    $depth = 0
    for ($at = $opening; $at -lt $source.Length; ++$at) {
        if ($source[$at] -eq '{') { ++$depth }
        if ($source[$at] -eq '}') {
            --$depth
            if ($depth -eq 0) { return $source.Substring($start, $at - $start + 1) }
        }
    }
    throw "Unterminated production function: $marker"
}

# These bodies contain no braces in string literals. Any source change changes
# the recorded hash; missing/duplicate signatures fail the fixture generation.
$prelude = @()
foreach ($marker in @('constexpr uint32_t kUiTextures =', 'constexpr uint64_t kUiTextureBudget =')) {
    $lines = @($source -split "`n" | Where-Object { $_.StartsWith($marker) })
    if ($lines.Count -ne 1) { throw "Expected one production constant: $marker" }
    $prelude += $lines[0]
}
$prelude += Extract-Function 'D3D12_RESOURCE_DESC BufferDesc('
$prelude += Extract-Function 'D3D12_RESOURCE_DESC TextureDesc('
$methods = @()
foreach ($marker in @('uint64_t D3D12Backend::MakeUiTexture(', 'void D3D12Backend::RetireUiTextures(',
                       'void D3D12Backend::RecycleUiSlots(', 'void D3D12Backend::Transition(')) {
    $methods += Extract-Function $marker
}
$queue = Extract-Function 'void QueueUiTextureDelete('
$public = @((Extract-Function 'uint64_t CreateUiTexture('), (Extract-Function 'void DestroyUiTexture('))
$utf8 = [Text.UTF8Encoding]::new($false)
foreach ($entry in @(@('production-prelude.inc', $prelude), @('production-methods.inc', $methods),
                     @('production-queue.inc', @($queue)), @('production-public.inc', $public))) {
    [IO.File]::WriteAllText((Join-Path $output $entry[0]), (($entry[1] -join "`n`n") + "`n"), $utf8)
}
@($sourcePath, (Join-Path $root 'tools/test_ui_texture_gpu.cpp')) |
    ForEach-Object { Get-FileHash -LiteralPath $_ -Algorithm SHA256 } |
    Select-Object Path, Hash | ConvertTo-Json |
    Set-Content -LiteralPath (Join-Path $output 'source-hashes.json') -Encoding utf8
& (Join-Path $PSScriptRoot 'verify_ui_texture_gpu.cmd') *> (Join-Path $output 'verification.log')
$code = $LASTEXITCODE
Set-Content -LiteralPath (Join-Path $output 'verification.exit') -Value $code
Get-Content -LiteralPath (Join-Path $output 'verification.log')
exit $code
