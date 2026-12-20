@echo off
setlocal
set "TVE_LAUNCHER_ROOT=%~dp0"
pushd "%TVE_LAUNCHER_ROOT%" || goto failed
powershell.exe -NoLogo -NoProfile -ExecutionPolicy RemoteSigned -Command "$ErrorActionPreference = 'Stop'; $root = $env:TVE_LAUNCHER_ROOT; $files = @('TrapShack-Windows.ps1','Build-Windows.ps1','Install-Preview.ps1') | ForEach-Object { Join-Path $root $_ }; Unblock-File -LiteralPath $files; & (Join-Path $root 'TrapShack-Windows.ps1')"
set "TVE_LAUNCHER_EXIT=%ERRORLEVEL%"
popd
if not "%TVE_LAUNCHER_EXIT%"=="0" goto failed
exit /b 0

:failed
echo.
echo The launcher could not start or the operation failed. See the message above.
pause
exit /b 1
