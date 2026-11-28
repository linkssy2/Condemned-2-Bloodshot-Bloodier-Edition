@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O2 -Isdk/runtime -Igenerated/game -Isrc tools/test_native_menu_mouse.cpp tools/native_options_mouse_fixture.cpp src/game/main_menu_availability.cpp src/game/forensic_input.cpp src/game/tool_wheel.cpp -fuse-ld=lld -o out/tools/test_native_menu_mouse.exe
if errorlevel 1 exit /b 1
out\tools\test_native_menu_mouse.exe
exit /b %errorlevel%
