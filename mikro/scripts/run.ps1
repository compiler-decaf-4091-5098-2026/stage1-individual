# run.ps1 -- скомпилировать программу на Decaf, собрать gcc и запустить.
#
#   .\scripts\run.ps1 stage4-optimization\decaf\tests\valid\08_recursion.decaf
#   .\scripts\run.ps1 stage4-optimization\decaf\tests\runtime\01_bounds_write.decaf
#   .\scripts\run.ps1 <файл> -Optimize     # с оптимизацией (-O)
#
# Показывает stdout программы и её код возврата.

param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$File,

    [switch]$Optimize
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '_common.ps1')

try {
    $null = Initialize-Compiler
    $containerFile = ConvertTo-ContainerPath $File

    $flags = if ($Optimize) { '-O ' } else { '' }
    $command = "/tool/decaf ${flags}-S '$containerFile' -o /tmp/prog.s && gcc -o /tmp/prog /tmp/prog.s && /tmp/prog"

    $dockerArgs = @(
        'run', '--rm',
        '-v', "$($script:RepoRoot):/src:ro",
        '-v', "$($script:CacheDir):/tool:ro",
        '-w', '/src',
        $script:Image,
        'bash', '-c', $command
    )

    & docker @dockerArgs
    $code = $LASTEXITCODE
    Write-Host ''
    Write-Host "код возврата: $code"
    exit $code
}
catch {
    Write-Host $_.Exception.Message -ForegroundColor Red
    exit 2
}
