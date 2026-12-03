@echo off
setlocal
cd /d "%~dp0.."
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
if not exist out\tests\renderer-switch mkdir out\tests\renderer-switch
set "IMGUI=out/build/release/_deps/imgui-src"
"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -I%IMGUI% tools/test_ui_texture_switch.cpp sdk/runtime/gpu/ui_textures.cpp %IMGUI%/imgui.cpp %IMGUI%/imgui_draw.cpp %IMGUI%/imgui_tables.cpp %IMGUI%/imgui_widgets.cpp -fuse-ld=lld -luser32 -lgdi32 -limm32 -ldwmapi -o out/tests/renderer-switch/test_ui_texture_switch.exe
if errorlevel 1 exit /b 1
out\tests\renderer-switch\test_ui_texture_switch.exe
exit /b %errorlevel%
