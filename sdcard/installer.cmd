@echo off
rem Oric sur Raspberry Pi : installation de la carte micro-SD (Windows).
rem Double-cliquer ; pour CP/A au demarrage : installer.cmd -cpa
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0installer.ps1" %*
echo.
pause
