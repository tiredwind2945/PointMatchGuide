@echo off
rem PointMatchGuide - one-click Windows packaging entry.
rem Invokes package_windows.ps1 (see it for options: -Build, -NoZip, -OutDir, -QtBin).
chcp 65001 >nul
set "ROOT=%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%package_windows.ps1" %*
set "EXITCODE=%ERRORLEVEL%"
echo.
if not "%EXITCODE%"=="0" (
    echo Packaging FAILED with exit code %EXITCODE%.
) else (
    echo Packaging done.
)
pause
exit /b %EXITCODE%
