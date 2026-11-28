@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Ievidence/windows-launcher-113 tools/test_game_code_stamp.cpp sdk/runtime/kernel/crypto.cpp -fuse-ld=lld -o evidence/windows-launcher-113/test_game_code_stamp.exe
if errorlevel 1 exit /b 1
evidence\windows-launcher-113\test_game_code_stamp.exe %*
exit /b %errorlevel%
