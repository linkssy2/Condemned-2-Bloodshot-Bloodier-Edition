param([string]$Output, [switch]$Testing)
$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path $PSScriptRoot -Parent
if (!$Output) { $Output = Join-Path $ProjectRoot 'out/launcher/Condemned 2 Bloodier Edition.exe' }
$Output = [IO.Path]::GetFullPath($Output)
$Source = Join-Path $ProjectRoot 'launcher'
$Framework = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319'
$Compiler = Join-Path $Framework 'csc.exe'
if (!(Test-Path -LiteralPath $Compiler)) { throw 'The Windows .NET Framework compiler is unavailable.' }
$Arguments = @('/nologo','/target:winexe','/platform:x64','/optimize+',
    ('/win32manifest:' + (Join-Path $Source 'app.manifest')),
    ('/win32icon:' + (Join-Path $ProjectRoot 'resources/condemned2.ico')),
    ('/resource:' + (Join-Path $ProjectRoot 'resources/condemned2.ico') + ',Condemned2.Icon.ico'),
    ('/resource:' + (Join-Path $Source 'MainWindow.xaml') + ',Condemned2.MainWindow.xaml'),
    ('/resource:' + (Join-Path $ProjectRoot 'src/common/ui_text.inc') + ',Condemned2.UiText'),
    ('/out:' + $Output))
foreach ($Reference in @('System.dll','System.Core.dll','System.Xaml.dll','System.Web.Extensions.dll','System.Windows.Forms.dll',
    'WPF/PresentationFramework.dll','WPF/PresentationCore.dll','WPF/WindowsBase.dll')) {
    $Path = Join-Path $Framework $Reference
    if (!(Test-Path -LiteralPath $Path)) { throw "Missing Windows reference: $Path" }
    $Arguments += '/reference:' + $Path
}
$Cover = Join-Path $Source 'assets/cover-bloodier-title.png'
if (!(Test-Path -LiteralPath $Cover)) { throw 'The launcher cover artwork is missing.' }
$Arguments += '/resource:' + $Cover + ',Condemned2.Cover.png'
foreach ($Asset in @('menu-background','menu-brush','menu-spiral')) {
    $Path = Join-Path $Source ('assets/' + $Asset + '.png')
    if (!(Test-Path -LiteralPath $Path)) { throw "The native menu artwork is missing: $Asset" }
    $Arguments += '/resource:' + $Path + ',Condemned2.' + $Asset + '.png'
}
$Sources = @((Join-Path $Source 'Launcher.cs'), (Join-Path $Source 'Localization.cs'), (Join-Path $Source 'Title.cs'))
if ($Testing) {
    $Arguments += @('/define:LAUNCHER_TESTING', '/target:exe', '/main:Condemned2.LauncherTests')
    $Sources += Join-Path $ProjectRoot 'tools/test_launcher.cs'
}
New-Item -ItemType Directory -Force -Path (Split-Path $Output -Parent) | Out-Null
$Fonts = Join-Path (Split-Path $Output -Parent) 'fonts'
New-Item -ItemType Directory -Force -Path $Fonts | Out-Null
foreach ($Font in @('MiramontePro.ttf','MiramonteProBold.ttf')) {
    Copy-Item -LiteralPath (Join-Path $ProjectRoot ('resources/fonts/' + $Font)) -Destination (Join-Path $Fonts $Font) -Force
}
& $Compiler @Arguments @Sources
if ($LASTEXITCODE) { throw "Launcher compilation failed with exit code $LASTEXITCODE." }
Write-Output $Output
