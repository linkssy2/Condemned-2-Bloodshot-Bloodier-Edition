@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O2 -Isdk/runtime -I.deps/ffmpeg/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1/include tools/probe_xma_decoder.cpp sdk/runtime/audio/xma_decoder.cpp -o evidence/probe_xma_decoder.exe
if errorlevel 1 exit /b 1
set "PATH=%CD%/out/build/release;%PATH%"
evidence\probe_xma_decoder.exe evidence/audio-global/global.snd 0xC000 0x1800 44100 1
exit /b %errorlevel%
