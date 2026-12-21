@echo off
rem shell.cmd -- интерактивная Linux-оболочка с собранным компилятором
setlocal
set "PS=pwsh"
where pwsh >nul 2>nul || set "PS=powershell"
"%PS%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0shell.ps1" %*
exit /b %errorlevel%
