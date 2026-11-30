@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
if not exist evidence\hdr mkdir evidence\hdr
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Isrc tools/test_hdr_route.cpp src/common/hdr_scene.cpp src/common/gps_prompt_shader.cpp src/common/controller_prompt_art.cpp src/common/key_names.cpp sdk/runtime/gpu/shaders.cpp sdk/runtime/gpu/xenos_format.cpp -fuse-ld=lld -ld3d12 -ldxgi -luser32 -o evidence/hdr/test_hdr_route.exe > evidence/hdr/route-build.log 2>&1
set code=%errorlevel%
> evidence\hdr\route-build.exit echo %code%
if not "%code%"=="0" (type evidence\hdr\route-build.log & exit /b %code%)
evidence\hdr\test_hdr_route.exe > evidence/hdr/route-tests.log 2>&1
set code=%errorlevel%
> evidence\hdr\route-tests.exit echo %code%
type evidence\hdr\route-tests.log
exit /b %code%
