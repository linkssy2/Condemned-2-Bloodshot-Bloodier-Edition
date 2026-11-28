@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
if not exist out\tools mkdir out\tools
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -DNDEBUG -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime tools/test_diagnostics.cpp sdk/runtime/core/log.cpp -fuse-ld=lld -o out/tools/test_diagnostics.exe
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime tools/test_diagnostics.cpp sdk/runtime/core/log.cpp -fuse-ld=lld -o out/tools/test_diagnostics_debug.exe
if errorlevel 1 exit /b 1
set "TEST_PYTHON=%~1"
if not defined TEST_PYTHON set "TEST_PYTHON=python"
"%TEST_PYTHON%" -I -S -B tools/test_diagnostics.py --exe out/tools/test_diagnostics.exe --exe out/tools/test_diagnostics_debug.exe
exit /b %errorlevel%
