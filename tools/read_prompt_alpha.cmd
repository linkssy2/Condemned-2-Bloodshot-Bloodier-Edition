@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -O2 -Isdk/runtime tools/read_prompt_alpha.cpp sdk/runtime/gpu/xenos_format.cpp -fuse-ld=lld -o out/tools/read_prompt_alpha.exe
if errorlevel 1 exit /b 1
for %%t in (evidence\prompt-textures\*.tex) do (
    out\tools\read_prompt_alpha.exe "%%t"
    if errorlevel 1 exit /b 1
)
exit /b %errorlevel%
