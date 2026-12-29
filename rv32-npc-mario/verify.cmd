@echo off
setlocal
if "%~1"=="" (
    python "%~dp0tools\verify.py" --smoke
) else (
    python "%~dp0tools\verify.py" %*
)
if errorlevel 1 (
    pause
    exit /b 1
)
pause
