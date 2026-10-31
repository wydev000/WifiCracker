@echo off
setlocal
cd /d "%~dp0"
echo ========================================================
echo   WifiCracker External Tools Manager (setup-tools)
echo ========================================================
echo.

if exist "%~dp0..\dist\WifiCracker-tools-win64.7z" goto :WITH_LOCAL

:NO_LOCAL
echo [1] Download tools via Fast Mirror (Recommended in China)
echo [2] Download tools directly from GitHub Releases
echo [3] Pack local tools to 7z (for GitHub Release upload)
echo [4] Exit
echo.
set "opt=1"
set /p "opt=Select an option [1-4] (default 1): "
if "%opt%"=="1" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup-tools.ps1" -Mirror
    goto :END
)
if "%opt%"=="2" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup-tools.ps1"
    goto :END
)
if "%opt%"=="3" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup-tools.ps1" -Pack
    goto :END
)
exit /b 0

:WITH_LOCAL
echo [1] Deploy from local archive: dist\WifiCracker-tools-win64.7z
echo [2] Download tools via Fast Mirror (Recommended in China)
echo [3] Download tools directly from GitHub Releases
echo [4] Pack local tools to 7z (for GitHub Release upload)
echo [5] Exit
echo.
set "opt=1"
set /p "opt=Select an option [1-5] (default 1): "
if "%opt%"=="1" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup-tools.ps1" -FromFile "%~dp0..\dist\WifiCracker-tools-win64.7z"
    goto :END
)
if "%opt%"=="2" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup-tools.ps1" -Mirror
    goto :END
)
if "%opt%"=="3" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup-tools.ps1"
    goto :END
)
if "%opt%"=="4" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup-tools.ps1" -Pack
    goto :END
)
exit /b 0

:END
if errorlevel 1 (
    echo.
    echo Operation failed with exit code: %errorlevel%
)
pause

