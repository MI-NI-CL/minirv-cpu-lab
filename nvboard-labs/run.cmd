@echo off
setlocal
pushd "%~dp0"
set "lab=1"
for %%i in (1 2 3 6 7) do if "%~1"=="%%i" set "lab=%%i"
bin\labs.exe %lab%
set "rc=%errorlevel%"
if not "%rc%"=="0" pause
popd
exit /b %rc%
