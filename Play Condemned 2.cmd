@echo off
setlocal
if exist "%~dp0out\portable\Condemned 2 Bloodier Edition\Condemned 2 Bloodier Edition.exe" (
    start "" /D "%~dp0out\portable\Condemned 2 Bloodier Edition" "%~dp0out\portable\Condemned 2 Bloodier Edition\Condemned 2 Bloodier Edition.exe"
    exit /b 0
)
cd /d "%~dp0out\build\release"
if errorlevel 1 exit /b 1
if not exist "Condemned2.exe" (
    echo Build first with tools\build_native.cmd.
    pause
    exit /b 1
)
start "" "Condemned2.exe"
