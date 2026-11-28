@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
set "CXX=%VSDIR%\VC\Tools\Llvm\x64\bin\clang++.exe"
for %%n in (compiler d3d12 texturedumper latency) do (
 "%CXX%" -std=c++20 -DNDEBUG -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime -Isdk -Iout/build/release/_deps/imgui-src -c sdk/runtime/gpu/%%n.cpp -o evidence/linux-native-114/windows-%%n.obj
 if errorlevel 1 exit /b 1
)
"%CXX%" -std=c++20 -DNDEBUG -D_CRT_SECURE_NO_WARNINGS -O1 -Isdk/runtime tools/test_shader_prep_cache.cpp sdk/runtime/gpu/compiler.cpp -fuse-ld=lld -lole32 -o evidence/linux-native-114/test_shader_cache_windows.exe
if errorlevel 1 exit /b 1
copy /y out\build\release\dxcompiler.dll evidence\linux-native-114\ >nul
copy /y out\build\release\dxil.dll evidence\linux-native-114\ >nul
set "FIXTURE=evidence\linux-native-114\windows-gpu-fixture-%RANDOM%-%RANDOM%"
evidence\linux-native-114\test_shader_cache_windows.exe positive "%FIXTURE%\positive"
if errorlevel 1 exit /b 1
evidence\linux-native-114\test_shader_cache_windows.exe blocked "%FIXTURE%\blocked"
exit /b %errorlevel%
