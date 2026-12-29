@echo off
setlocal
pushd "%~dp0"
python -X utf8 tools\build.py
set "rc=%errorlevel%"
if not "%rc%"=="0" pause
popd
exit /b %rc%
