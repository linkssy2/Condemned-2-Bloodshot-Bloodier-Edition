@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
rc /nologo /I resources /fo evidence\test_menu_cursor.res resources\cursors.rc
if errorlevel 1 exit /b 1
"%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -DUNICODE -D_UNICODE -O1 tools/test_menu_cursor.cpp src/common/menu_cursor.cpp evidence/test_menu_cursor.res -fuse-ld=lld -lwindowscodecs -lole32 -luser32 -lgdi32 -o evidence/verify_menu_cursor.exe
if errorlevel 1 exit /b 1
evidence\verify_menu_cursor.exe
if errorlevel 1 exit /b 1
evidence\verify_menu_cursor.exe --mta
exit /b %errorlevel%
