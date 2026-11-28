@echo off
setlocal
cd /d "%~dp0.."
if "%~2"=="" exit /b 2
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -I"%~1" tools/test_game_code_processes.cpp -fuse-ld=lld -o "%~1\test_game_code_processes.exe"
if errorlevel 1 exit /b 1
"%~1\test_game_code_processes.exe" "%~2"
exit /b %errorlevel%
