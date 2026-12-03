@echo off
setlocal
cd /d "%~dp0.."
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
if not exist out\tests\renderer-switch mkdir out\tests\renderer-switch
"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime tools/test_renderer_switch.cpp sdk/runtime/gpu/threaded.cpp -fuse-ld=lld -o out/tests/renderer-switch/test_renderer_switch.exe
if errorlevel 1 exit /b 1
out\tests\renderer-switch\test_renderer_switch.exe
exit /b %errorlevel%
