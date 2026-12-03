@echo off
setlocal
cd /d "%~dp0.."
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
if not exist out\tests\effect-targets mkdir out\tests\effect-targets
"%USERPROFILE%\.local\share\retcomm\toolchains\cmake-clang-v1\1.0.14\python\python.exe" -B src/common/shaders/cacao/embed.py out/tests/effect-targets/cacao_shader.h
if errorlevel 1 exit /b 1
"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Isrc -Itools -Iout/tests/effect-targets tools/test_effect_shader_targets.cpp src/common/hdr_scene.cpp src/common/gps_prompt_shader.cpp src/common/controller_prompt_art.cpp src/common/key_names.cpp src/common/ambient_occlusion_shader.cpp sdk/runtime/gpu/shaders.cpp sdk/runtime/gpu/compiler.cpp sdk/runtime/gpu/xenos_format.cpp -fuse-ld=lld -ld3d12 -ldxgi -lole32 -luser32 -o out/tests/effect-targets/test_effect_shader_targets.exe
if errorlevel 1 exit /b 1
copy /y out\build\release\dxcompiler.dll out\tests\effect-targets\dxcompiler.dll >nul
if errorlevel 1 exit /b 1
copy /y out\build\release\dxil.dll out\tests\effect-targets\dxil.dll >nul
if errorlevel 1 exit /b 1
out\tests\effect-targets\test_effect_shader_targets.exe
exit /b %errorlevel%
