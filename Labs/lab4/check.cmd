@echo off
setlocal
chcp 65001 >nul
set "status=1"

where docker >nul 2>nul
if errorlevel 1 (
    echo Docker Desktop is required to run the Linux tests.
    goto finish
)

set "engine="
for /f "delims=" %%E in ('docker info --format "{{.OSType}}" 2^>nul') do set "engine=%%E"
if /i not "%engine%"=="linux" (
    echo Start Docker Desktop in Linux container mode, wait for it to be ready and retry.
    goto finish
)

pushd "%~dp0" || goto finish
if not exist "build\verification" mkdir "build\verification"
if not exist "build\verification" goto finish
set "results=%CD%\build\verification"
> "%results%\00-start-here.txt" echo Verification in progress.
echo Building Decaf and running the tests. The first run may take a minute.
docker run --rm ^
    --mount "type=bind,source=%CD%,target=/source,readonly" ^
    --mount "type=bind,source=%results%,target=/results" ^
    alpine:3.22 sh /source/tests/check_in_container.sh
set "status=%errorlevel%"
if not "%status%"=="0" > "%results%\00-start-here.txt" echo Verification failed. See the console output.
popd

:finish
if "%status%"=="0" (
    echo [PASS] All checks passed.
    echo Results: "%results%\00-start-here.txt"
    if /i not "%~1"=="--no-pause" start "" notepad.exe "%results%\00-start-here.txt"
) else (
    echo [FAIL] See the message above.
)
if /i not "%~1"=="--no-pause" pause
exit /b %status%
