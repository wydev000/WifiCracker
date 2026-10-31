@echo off
setlocal
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build-package.ps1" %*
if errorlevel 1 (
    echo.
    echo Packaging failed with error code %errorlevel%
    pause
)
