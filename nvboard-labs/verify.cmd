@echo off
setlocal
pushd "%~dp0"
set "NVLAB_NATIVE_CHECK="
if not exist build\verify mkdir build\verify
bin\labs.exe --test >build\verify\rtl.txt 2>&1
if errorlevel 1 goto failed
type build\verify\rtl.txt
bin\labs.exe --trace build\verify\labs.vcd
if errorlevel 1 goto failed
bin\labs.exe --smoke build\verify >build\verify\board.txt 2>&1
if errorlevel 1 goto failed
type build\verify\board.txt
echo All five labs passed. Logs, VCD and captures are in build\verify.
set "rc=0"
goto finish
:failed
if exist build\verify\rtl.txt type build\verify\rtl.txt
if exist build\verify\board.txt type build\verify\board.txt
echo Verification failed.
set "rc=1"
:finish
if /i not "%~1"=="--no-pause" pause
popd
exit /b %rc%
