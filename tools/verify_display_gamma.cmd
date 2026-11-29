@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
python tools/prepare_display_gamma_test.py
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -O1 -Iout/tests/display-gamma -Isdk/runtime tools/test_display_gamma.cpp -fuse-ld=lld -ld3d11 -ld3dcompiler -o evidence/verify_display_gamma.exe
if errorlevel 1 exit /b 1
evidence\verify_display_gamma.exe %*
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -D_CRT_SECURE_NO_WARNINGS -DDISPLAY_GAMMA_TEST_FALLBACK -O1 -Iout/tests/display-gamma -Isdk/runtime tools/test_display_gamma.cpp -fuse-ld=lld -ld3d11 -ld3dcompiler -o evidence/verify_display_gamma_fallback.exe
if errorlevel 1 exit /b 1
evidence\verify_display_gamma_fallback.exe %*
exit /b %errorlevel%
