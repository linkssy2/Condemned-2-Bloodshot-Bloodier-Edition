@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
set "SURFACE_TEST_MODE="
if "%1"=="before" set "SURFACE_TEST_MODE=-DDUMPSTER_MATERIAL_BEFORE"
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS %SURFACE_TEST_MODE% -O2 -Isdk/runtime -Igenerated/game -Isrc tools/test_wall_surface.cpp -fuse-ld=lld -o out/tools/test_wall_surface.exe
if errorlevel 1 exit /b 1
out\tools\test_wall_surface.exe
exit /b %errorlevel%
