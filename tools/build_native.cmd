@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
set "PATH=%VSDIR%\VC\Tools\Llvm\x64\bin;%PATH%"
set "GIT_CONFIG_COUNT=1"
set "GIT_CONFIG_KEY_0=http.sslBackend"
set "GIT_CONFIG_VALUE_0=openssl"
cmake --preset release -DFETCHCONTENT_SOURCE_DIR_FFMPEG="%CD%/.deps/ffmpeg/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1" -DFETCHCONTENT_SOURCE_DIR_TOMLPLUSPLUS="%CD%/.deps/tomlplusplus"
if errorlevel 1 exit /b 1
cmake --build out/build/release --parallel 8 %*
exit /b %errorlevel%
