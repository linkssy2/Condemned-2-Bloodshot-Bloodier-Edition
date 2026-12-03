@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O2 -Isdk/runtime -Isrc tools/test_gps_prompts.cpp src/common/gps_prompt_shader.cpp src/common/controller_prompt_art.cpp src/common/hdr_scene.cpp src/common/key_names.cpp sdk/runtime/gpu/shaders.cpp sdk/runtime/gpu/compiler.cpp sdk/runtime/gpu/xenos_format.cpp -fuse-ld=lld -ld3d12 -ldxgi -luser32 -lole32 -o out/tools/test_gps_prompts.exe
if errorlevel 1 exit /b 1
out\tools\test_gps_prompts.exe
exit /b %errorlevel%

