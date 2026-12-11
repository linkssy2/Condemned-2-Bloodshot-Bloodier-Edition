@echo off
setlocal
cd /d "%~dp0.."
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O2 -Isdk/runtime -Igenerated/game -Isrc tools/test_fist_upgrade_visibility.cpp -fuse-ld=lld -o out/tools/test_fist_upgrade_visibility.exe
if errorlevel 1 exit /b 1
out\tools\test_fist_upgrade_visibility.exe
exit /b %errorlevel%
