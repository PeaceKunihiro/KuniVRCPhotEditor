@echo off
setlocal
set "KUNI_TEST_CONFIG=Debug"
if /i "%~1"=="Release" set "KUNI_TEST_CONFIG=Release"
set "KUNI_PHOTOS="
if /i "%~2"=="Photos" set "KUNI_PHOTOS=-Photos"
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0scripts\Verify-Tests.ps1" -Configuration %KUNI_TEST_CONFIG% %KUNI_PHOTOS%
exit /b %errorlevel%
