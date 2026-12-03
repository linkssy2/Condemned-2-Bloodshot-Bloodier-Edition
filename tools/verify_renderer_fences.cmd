@echo off
setlocal
cd /d "%~dp0.."
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
if not exist out\tests\renderer-fences mkdir out\tests\renderer-fences
"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime tools/test_renderer_fences.cpp sdk/runtime/gpu/latency.cpp -fuse-ld=lld -lole32 -o out/tests/renderer-fences/test_renderer_fences.exe
if errorlevel 1 exit /b 1
out\tests\renderer-fences\test_renderer_fences.exe
exit /b %errorlevel%
