@echo off
rem demo.cmd -- запуск scripts\demo.ps1 в обход политики выполнения скриптов.
setlocal
set "PS=pwsh"
where pwsh >nul 2>nul || set "PS=powershell"
"%PS%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0demo.ps1" %*
exit /b %errorlevel%
