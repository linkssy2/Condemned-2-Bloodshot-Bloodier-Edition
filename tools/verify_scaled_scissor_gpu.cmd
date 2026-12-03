@echo off
setlocal
cd /d "%~dp0.."
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Isrc tools/test_scaled_scissor_gpu.cpp src/common/hdr_scene.cpp src/common/gps_prompt_shader.cpp src/common/controller_prompt_art.cpp src/common/key_names.cpp sdk/runtime/gpu/shaders.cpp sdk/runtime/gpu/xenos_format.cpp -fuse-ld=lld -ld3d12 -ldxgi -luser32 -ld3dcompiler -o evidence/hdr/test_scaled_scissor_gpu.exe
if errorlevel 1 exit /b 1
evidence\hdr\test_scaled_scissor_gpu.exe
exit /b %errorlevel%
