@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Iout/build/release/_deps/imgui-src -I.deps/tomlplusplus/include tools/test_keyboard_input.cpp -fuse-ld=lld -o out/tools/test_keyboard_input.exe
if errorlevel 1 exit /b 1
out\tools\test_keyboard_input.exe
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -Isdk/runtime -Iout/build/release/_deps/imgui-src -I.deps/tomlplusplus/include -fsyntax-only src/common/input.cpp src/common/key_names.cpp
exit /b %errorlevel%
