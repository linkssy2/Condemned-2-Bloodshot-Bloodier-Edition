@echo off
setlocal
cd /d "E:\Recompilations\Condemned 2"
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -O2 -Iout/build/release/_deps/imgui-src tools/build_gps_prompt_font.cpp -fuse-ld=lld -o out/tools/build_gps_prompt_font.exe
if errorlevel 1 exit /b 1
out\tools\build_gps_prompt_font.exe
exit /b %errorlevel%
