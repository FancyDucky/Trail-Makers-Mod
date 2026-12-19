@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0src\manage.ps1" -Action uninstall
pause
