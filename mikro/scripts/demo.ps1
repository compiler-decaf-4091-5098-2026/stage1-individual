# demo.ps1 -- сценарий показа компилятора на защите (в контейнере gcc:13).
#
#   .\scripts\demo.ps1              # с паузами между шагами
#   .\scripts\demo.ps1 -NoPause     # без пауз
#   .\scripts\demo.ps1 -NoSuite     # без финального прогона всех тестов
#
# Нужен запущенный Docker Desktop. На Linux/WSL используйте scripts/demo.sh.

[CmdletBinding()]
param(
    [switch]$NoPause,
    [switch]$NoSuite,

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
    Write-Host 'Либо выполните в Linux/WSL: bash scripts/demo.sh'
    exit 2
}

$dockerArgs = @('run', '--rm')

# -it нужен только для пауз; при перенаправленном вводе Docker его не принимает.
$interactive = (-not $NoPause) -and (-not [Console]::IsInputRedirected)
if ($interactive) { $dockerArgs += '-it' }

$dockerArgs += @(
    '-v', "${root}:/src:ro",
    '-w', '/src',
    '--entrypoint', 'bash',
    $Image,
    '/src/scripts/demo.sh'
)

if ($NoPause) { $dockerArgs += '--no-pause' }
if ($NoSuite) { $dockerArgs += '--no-suite' }

& docker @dockerArgs
exit $LASTEXITCODE
