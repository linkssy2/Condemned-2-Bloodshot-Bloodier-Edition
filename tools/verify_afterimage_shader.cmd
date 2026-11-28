@echo off
setlocal
cd /d "%~dp0.."
call tools\verify_afterimage_route.cmd
if errorlevel 1 exit /b 1
call tools\probe_afterimage_precision.cmd
exit /b %errorlevel%
