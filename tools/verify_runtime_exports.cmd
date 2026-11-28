@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -Isdk/runtime -I.deps/tomlplusplus/include -fsyntax-only sdk/runtime/xam/net.cpp sdk/runtime/xam/user.cpp sdk/runtime/kernel/threads.cpp
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O2 -ffunction-sections -fdata-sections -Isdk/runtime tools/verify_runtime_exports.cpp -fuse-ld=lld -Wl,/OPT:REF -o evidence/verify_runtime_exports.exe
if errorlevel 1 exit /b 1
evidence\verify_runtime_exports.exe
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O2 -ffunction-sections -fdata-sections -Isdk/runtime tools/verify_video_mode.cpp -fuse-ld=lld -Wl,/OPT:REF -o evidence/verify_video_mode.exe
if errorlevel 1 exit /b 1
evidence\verify_video_mode.exe
exit /b %errorlevel%
