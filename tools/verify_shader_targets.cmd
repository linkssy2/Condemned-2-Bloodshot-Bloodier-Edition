@echo off
setlocal
cd /d "%~dp0.."
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
if not exist out\tests\shader-targets mkdir out\tests\shader-targets
"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Itools tools/test_shader_targets.cpp sdk/runtime/gpu/compiler.cpp sdk/runtime/gpu/shaders.cpp -fuse-ld=lld -lole32 -o out/tests/shader-targets/test_shader_targets.exe
if errorlevel 1 exit /b 1
copy /y out\build\release\dxcompiler.dll out\tests\shader-targets\dxcompiler.dll >nul
if errorlevel 1 exit /b 1
copy /y out\build\release\dxil.dll out\tests\shader-targets\dxil.dll >nul
if errorlevel 1 exit /b 1
out\tests\shader-targets\test_shader_targets.exe
exit /b %errorlevel%
