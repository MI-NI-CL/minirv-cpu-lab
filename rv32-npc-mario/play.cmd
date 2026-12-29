@echo off
setlocal
where pythonw.exe >nul 2>nul
if errorlevel 1 (
    python "%~dp0tools\viewer.py" %*
    if errorlevel 1 pause
) else (
    start "" pythonw.exe "%~dp0tools\viewer.py" %*
)
