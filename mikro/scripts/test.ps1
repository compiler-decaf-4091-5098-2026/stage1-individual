# test.ps1 -- сборка компилятора Decaf и прогон тестов в контейнере gcc:13.
#
#   .\scripts\test.ps1                  # этапы 2, 3 и 4
#   .\scripts\test.ps1 -Stage 4         # только этап 4 (с оптимизацией)
#   .\scripts\test.ps1 -Asan            # под ASan + UBSan
#   .\scripts\test.ps1 -Verbose         # печатать каждый пройденный тест
#   .\scripts\test.ps1 -Keep            # сохранить каталог сборки на диск
#
# Нужен запущенный Docker Desktop. На Linux/WSL используйте scripts/test.sh.

param(
    [ValidateSet('2', '3', '4', 'all')]
    [string]$Stage = 'all',

    [switch]$Asan,
    [switch]$Verbose,
    [switch]$Keep,

    [string]$Image = 'gcc:13'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

function Test-DockerRunning {
    try {
        & docker version --format '{{.Server.Version}}' *> $null
        return ($LASTEXITCODE -eq 0)
    }
    catch {
        return $false
    }
}

if (-not (Test-DockerRunning)) {
    Write-Host 'Docker не запущен или недоступен.' -ForegroundColor Red
    Write-Host 'Запустите Docker Desktop и повторите.'
    Write-Host 'Либо выполните в Linux/WSL: bash scripts/test.sh'
    exit 2
}

$runArgs = @('run', '--rm', '-v', "${root}:/src:ro", '-w', '/src')
$scriptArgs = @()

if ($Stage -ne 'all') { $scriptArgs += @('--stage', $Stage) }
if ($Asan) { $scriptArgs += '--asan' }
if ($Verbose) { $scriptArgs += '--verbose' }

if ($Keep) {
    $hostDir = Join-Path $env:TEMP ('decaf-build-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
    New-Item -ItemType Directory -Force -Path $hostDir | Out-Null
    $runArgs += @('-v', "${hostDir}:/build")
    $scriptArgs += @('--build-dir', '/build')
    Write-Host "каталог сборки: $hostDir" -ForegroundColor DarkGray
}

$dockerArgs = $runArgs + @('--entrypoint', 'bash', $Image, '/src/scripts/test.sh') + $scriptArgs

& docker @dockerArgs
exit $LASTEXITCODE
