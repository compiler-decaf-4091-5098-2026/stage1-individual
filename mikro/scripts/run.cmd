@echo off
rem run.cmd -- скомпилировать программу, собрать gcc и запустить: run.cmd <файл.decaf>
setlocal
set "PS=pwsh"
where pwsh >nul 2>nul || set "PS=powershell"
"%PS%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0run.ps1" %*
exit /b %errorlevel%
