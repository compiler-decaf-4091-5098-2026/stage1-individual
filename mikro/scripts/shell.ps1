# shell.ps1 -- интерактивная Linux-оболочка с уже собранным компилятором.
#
#   .\scripts\shell.ps1            # войти
#   .\scripts\shell.ps1 -Rebuild   # пересобрать и войти
#
# Внутри: компилятор по пути /tool/decaf, текущий каталог — исходники этапа 4.
# Выход: команда exit.

param([switch]$Rebuild)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '_common.ps1')

try {
    $null = Initialize-Compiler -Force:$Rebuild

    $dockerArgs = @('run', '--rm')

    # -it нужен для интерактивной сессии; при перенаправленном вводе Docker его не примет.
    if (-not [Console]::IsInputRedirected) { $dockerArgs += '-it' }

    $dockerArgs += @(
        '-v', "$($script:RepoRoot):/src:ro",
        '-v', "$($script:CacheDir):/tool:ro",
        '-w', '/src/stage4-optimization/decaf',
        '--entrypoint', 'bash',
        $script:Image,
        '-c', 'bash /src/scripts/shell-banner.sh && exec bash'
    )

    & docker @dockerArgs
    exit $LASTEXITCODE
}
catch {
    Write-Host $_.Exception.Message -ForegroundColor Red
    exit 2
}
