@echo off
:: RhinoGPS Control Panel Launcher
:: Auto-elevates to Admin, runs PS1 hidden

NET SESSION >nul 2>&1
if %errorLevel% NEQ 0 (
    powershell.exe -WindowStyle Hidden -Command "Start-Process '%~f0' -Verb RunAs"
    exit /b
)

powershell.exe -WindowStyle Hidden -ExecutionPolicy Bypass -File "%~dp0RhinoGPS.ps1"
exit
