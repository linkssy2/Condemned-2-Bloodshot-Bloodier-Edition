@echo off
setlocal
cd /d "%~dp0../.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
set "PATH=%VSDIR%\VC\Tools\Llvm\x64\bin;%PATH%"
if not exist out\tools mkdir out\tools
clang -O2 -D_CRT_SECURE_NO_WARNINGS -Itools/title_update/mspack -c tools/title_update/mspack/lzxd.c -o out/tools/title_update_lzxd.obj
if errorlevel 1 exit /b 1
clang++ -std=c++20 -O2 -D_CRT_SECURE_NO_WARNINGS -Isdk/runtime -Itools/title_update/mspack tools/title_update/apply.cpp sdk/runtime/xex/lzx.cpp out/tools/title_update_lzxd.obj -fuse-ld=lld -lbcrypt -o out/tools/apply-title-update.exe
exit /b %errorlevel%
