@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
set "BEFORE="
if "%1"=="before" set "BEFORE=-DWALL_RECOIL_NATIVE_BEFORE"
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS %BEFORE% -O2 -Isdk/runtime -Igenerated/game -Isrc tools/test_wall_recoil.cpp -fuse-ld=lld -o out/tools/test_wall_recoil.exe
if errorlevel 1 exit /b 1
out\tools\test_wall_recoil.exe
exit /b %errorlevel%
