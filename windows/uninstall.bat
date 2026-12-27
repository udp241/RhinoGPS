@echo off

NET SESSION >nul 2>&1
if %errorLevel% NEQ 0 (
    set "file=%~f0"
    powershell.exe -WindowStyle Hidden -Command "Start-Process $env:file -Verb RunAs"
    exit /b
)

powershell.exe -ExecutionPolicy Bypass -File "%~dp0install.ps1" -Remove & pause & exit
