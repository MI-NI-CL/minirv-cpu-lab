@echo off
setlocal
cd /d "%~dp0"
python tools\practice.py sum
if errorlevel 1 pause
