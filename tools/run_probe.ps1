param(
    [Parameter(Mandatory)][string]$Session,
    [ValidateRange(1, 60)][int]$Seconds = 15
)
$ErrorActionPreference = 'Stop'
if ($Session -notmatch '^[a-zA-Z0-9_-]+$') { throw 'Use a simple session name.' }
$projectRoot = Split-Path $PSScriptRoot -Parent
$buildDir = Join-Path $projectRoot 'out/build/release'
$sessionDir = Join-Path $projectRoot "evidence/$Session"
if (Test-Path -LiteralPath $sessionDir) { throw 'Session already exists; preserve prior evidence.' }
New-Item -ItemType Directory -Path $sessionDir | Out-Null
$paths = @('Condemned2.exe', 'Condemned2.dll') | ForEach-Object { Join-Path $buildDir $_ }
Get-FileHash -Algorithm SHA256 -LiteralPath ($paths + (Join-Path $projectRoot 'assets/default.xex')) |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $sessionDir 'hashes.json')
Copy-Item -LiteralPath (Join-Path $projectRoot 'config/game.toml') -Destination $sessionDir
$start = [DateTime]::UtcNow
$game = Start-Process -FilePath $paths[0] -WorkingDirectory $buildDir -PassThru
$finished = $game.WaitForExit($Seconds * 1000)
$exitCode = $null
if ($finished) { $game.Refresh(); $exitCode = $game.ExitCode }
else { Stop-Process -Id $game.Id; $game.WaitForExit() }
$log = Join-Path $buildDir 'logs/condemned2.log'
if (Test-Path -LiteralPath $log) { Copy-Item -LiteralPath $log -Destination $sessionDir }
Get-ChildItem -LiteralPath (Join-Path $buildDir 'CrashDumps') -Filter '*.dmp' -ErrorAction SilentlyContinue |
    Where-Object { $_.LastWriteTimeUtc -ge $start } |
    Copy-Item -Destination $sessionDir
[ordered]@{ started_utc = $start.ToString('o'); process_id = $game.Id; seconds = $Seconds;
    exited_before_timeout = $finished; exit_code = $exitCode; stopped_by_probe = !$finished } |
    ConvertTo-Json | Tee-Object -FilePath (Join-Path $sessionDir 'result.json')
if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log -Tail 35 }
