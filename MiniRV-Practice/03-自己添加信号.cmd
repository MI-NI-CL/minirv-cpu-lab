@echo off
setlocal
cd /d "%~dp0"
python tools\practice.py blank
if errorlevel 1 pause
