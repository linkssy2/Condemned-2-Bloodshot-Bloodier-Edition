param([string]$Evidence)
$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path $PSScriptRoot -Parent
if (!$Evidence) { $Evidence = Join-Path $ProjectRoot 'evidence/windows-launcher-113' }
$Evidence = [IO.Path]::GetFullPath($Evidence)
New-Item -ItemType Directory -Force -Path $Evidence | Out-Null
$TestExe = Join-Path $Evidence 'test-launcher.exe'
$Fixture = Join-Path $Evidence ('ui-fixture-' + [Guid]::NewGuid().ToString('N'))
try {
    & (Join-Path $PSScriptRoot 'build_launcher.ps1') -Testing -Output $TestExe *> (Join-Path $Evidence 'ui-tests-build.log')
    & $TestExe $Fixture *> (Join-Path $Evidence 'ui-tests.log')
    $Result = $LASTEXITCODE
} catch {
    $_ | Out-File (Join-Path $Evidence 'ui-tests.log') -Append
    $Result = 1
}
$Result | Set-Content (Join-Path $Evidence 'ui-tests.exit')
$Fixture | Set-Content (Join-Path $Evidence 'ui-fixture-path.txt')
Get-Content (Join-Path $Evidence 'ui-tests.log')
if ($Result) { throw "Launcher checks failed with exit code $Result." }
