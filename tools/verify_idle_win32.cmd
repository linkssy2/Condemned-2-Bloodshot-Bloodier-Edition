@echo off
setlocal
cd /d "%~dp0.."
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
if not exist evidence\screensaver mkdir evidence\screensaver
"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang++.exe" -std=c++20 -O1 -Isdk/runtime tools/test_idle_win32.cpp -o evidence/screensaver/test_idle_win32.exe
if errorlevel 1 exit /b 1
evidence\screensaver\test_idle_win32.exe
exit /b %errorlevel%
