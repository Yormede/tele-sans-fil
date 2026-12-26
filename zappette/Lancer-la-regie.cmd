@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0lancer-regie.ps1"
timeout /t 4 >nul
