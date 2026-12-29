@echo off
setlocal
title MiniRV UART
cd /d "%~dp0"
python tools\practice.py send
if errorlevel 1 pause
