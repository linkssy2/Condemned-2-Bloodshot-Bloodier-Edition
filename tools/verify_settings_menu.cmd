@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
set "IMGUIDIR=out/build/release/_deps/imgui-src"
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Isrc/common -I%IMGUIDIR% -I.deps/tomlplusplus/include %* tools/test_settings_menu.cpp src/common/controller_prompt_art.cpp %IMGUIDIR%/imgui.cpp %IMGUIDIR%/imgui_draw.cpp %IMGUIDIR%/imgui_tables.cpp %IMGUIDIR%/imgui_widgets.cpp -fuse-ld=lld -luser32 -o evidence/verify_settings_menu.exe
if errorlevel 1 exit /b 1
evidence\verify_settings_menu.exe
exit /b %errorlevel%
