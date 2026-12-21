# stage.ps1 -- один режим компилятора без ручного управления контейнером.
#
#   .\scripts\stage.ps1 scan stage4-optimization\decaf\tests\valid\08_recursion.decaf
#   .\scripts\stage.ps1 ir   stage4-optimization\decaf\tests\valid\08_recursion.decaf
#   .\scripts\stage.ps1 all  stage4-optimization\decaf\tests\valid\08_recursion.decaf
#   .\scripts\stage.ps1 opt  stage4-optimization\decaf\tests\optimize\01_folding.decaf
#   .\scripts\stage.ps1 ir   <файл> -Optimize
#   .\scripts\stage.ps1 scan <файл> -Lines 10
#
# Режимы: scan, parse, ir, cfg, opt, asm, sema (all = обычная проверка, sema).
# -Optimize включает -O (свёртка констант и удаление мёртвого кода).

param(
    [Parameter(Mandatory = $true, Position = 0)]
    [ValidateSet('scan', 'parse', 'ir', 'cfg', 'opt', 'asm', 'sema', 'all')]
    [string]$Stage,

    [Parameter(Mandatory = $true, Position = 1)]
    [string]$File,

    [int]$Lines = 0,

    [switch]$Optimize
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '_common.ps1')

try {
    $null = Initialize-Compiler
    $containerFile = ConvertTo-ContainerPath $File

    $flags = @()
    if ($Optimize) { $flags += '-O' }
    if ($Stage -ne 'all') { $flags += @('-t', $Stage) }

    $command = "/tool/decaf $($flags -join ' ') '$containerFile'"
    if ($Lines -gt 0) {
        # Вывод режется по head, но код возврата компилятора сохраняется:
        # SIGPIPE от head иначе дал бы 141 вместо реального результата.
        $command = $command + ' > /tmp/out.txt 2>/tmp/err.txt; rc=$?; ' +
            'head -n ' + $Lines + ' /tmp/out.txt; cat /tmp/err.txt >&2; exit $rc'
    }

    $dockerArgs = @(
        'run', '--rm',
        '-v', "$($script:RepoRoot):/src:ro",
        '-v', "$($script:CacheDir):/tool:ro",
        '-w', '/src',
        $script:Image,
        'bash', '-c', $command
    )

    & docker @dockerArgs
    exit $LASTEXITCODE
}
catch {
    Write-Host $_.Exception.Message -ForegroundColor Red
    exit 2
}
