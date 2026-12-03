@echo off
setlocal
set "C2_DIAGNOSTICS=1"
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
if not exist out\tests\ambient-occlusion mkdir out\tests\ambient-occlusion
set "PYTHON=python"
where python >nul 2>nul
if errorlevel 1 set "PYTHON=%USERPROFILE%\.local\share\retcomm\toolchains\cmake-clang-v1\latest\python\python.exe"
"%PYTHON%" -B src/common/shaders/cacao/embed.py out/tests/ambient-occlusion/cacao_shader.h
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Isrc -Iout/tests/ambient-occlusion tools/test_ambient_occlusion.cpp src/common/ambient_occlusion.cpp src/common/ambient_occlusion_shader.cpp src/common/cacao_constants.cpp sdk/runtime/gpu/compiler.cpp -fuse-ld=lld -ld3d12 -ldxgi -lole32 -o out/tests/ambient-occlusion/test_ambient_occlusion.exe
if errorlevel 1 exit /b 1
copy /y out\build\release\dxcompiler.dll out\tests\ambient-occlusion\dxcompiler.dll >nul
if errorlevel 1 exit /b 1
copy /y out\build\release\dxil.dll out\tests\ambient-occlusion\dxil.dll >nul
if errorlevel 1 exit /b 1
out\tests\ambient-occlusion\test_ambient_occlusion.exe
exit /b %errorlevel%
