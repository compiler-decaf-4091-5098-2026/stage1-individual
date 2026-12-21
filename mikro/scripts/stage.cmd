@echo off
rem stage.cmd -- один режим компилятора: stage.cmd scan|parse|ir|cfg|opt|asm <файл>
setlocal
set "PS=pwsh"
where pwsh >nul 2>nul || set "PS=powershell"
"%PS%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0stage.ps1" %*
exit /b %errorlevel%
