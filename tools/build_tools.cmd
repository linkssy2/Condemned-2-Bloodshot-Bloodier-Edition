@echo off
setlocal
cd /d "%~dp0.."
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
if errorlevel 1 exit /b 1
set "PATH=%VSDIR%\VC\Tools\Llvm\x64\bin;%PATH%"
if not exist out\tools mkdir out\tools
clang++ -std=c++20 -O2 -D_CRT_SECURE_NO_WARNINGS -I.deps/tomlplusplus/include -Isdk/runtime sdk/tools/symbols/main.cpp sdk/runtime/xex/xex.cpp sdk/runtime/xex/lzx.cpp -fuse-ld=lld -o out/tools/xex_symbols.exe
if errorlevel 1 exit /b 1
clang++ -std=c++20 -O2 -D_CRT_SECURE_NO_WARNINGS -I.deps/tomlplusplus/include -Isdk/runtime -Isdk/tools/recomp sdk/tools/recomp/main.cpp sdk/tools/recomp/analysis.cpp sdk/tools/recomp/ppc_decode.cpp sdk/tools/recomp/codegen.cpp sdk/tools/recomp/codegen_emit.cpp sdk/tools/recomp/codegen_int.cpp sdk/tools/recomp/codegen_fp.cpp sdk/tools/recomp/codegen_vmx.cpp sdk/runtime/xex/xex.cpp sdk/runtime/xex/lzx.cpp -fuse-ld=lld -o out/tools/xex_recomp.exe
exit /b %errorlevel%
