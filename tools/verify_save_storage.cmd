@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Isrc -Igenerated/game -I.deps/tomlplusplus/include tools/test_save_storage.cpp src/game/save_storage.cpp src/common/save_history.cpp sdk/runtime/kernel/crypto.cpp -fuse-ld=lld -o evidence/verify_save_storage.exe
if errorlevel 1 exit /b 1
evidence\verify_save_storage.exe
exit /b %errorlevel%
