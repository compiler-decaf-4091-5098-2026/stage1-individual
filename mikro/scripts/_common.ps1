# _common.ps1 -- общие функции для scripts\stage.ps1, run.ps1 и shell.ps1.
# Не запускается напрямую: скрипты подключают его через ". (Join-Path $PSScriptRoot '_common.ps1')".

$script:RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$script:Image = 'gcc:13'
$script:Stage4Dir = Join-Path $script:RepoRoot 'stage4-optimization\decaf'
$script:CacheDir = Join-Path $env:TEMP 'decaf-cache'
$script:Binary = Join-Path $script:CacheDir 'decaf'

function Test-DockerRunning {
    try {
        & docker version --format '{{.Server.Version}}' *> $null
        return ($LASTEXITCODE -eq 0)
    }
    catch {
        return $false
    }
}

# Собирает компилятор в %TEMP%\decaf-cache и возвращает путь к каталогу.
# Пересобирает только если бинарника нет или исходники новее него.
function Initialize-Compiler {
    param([switch]$Force)

    if (-not (Test-DockerRunning)) {
        throw 'Docker не запущен. Откройте Docker Desktop и повторите.'
    }

    New-Item -ItemType Directory -Force -Path $script:CacheDir | Out-Null

    $fresh = $false
    if (-not $Force -and (Test-Path $script:Binary)) {
        $binaryTime = (Get-Item $script:Binary).LastWriteTimeUtc
        $newest = Get-ChildItem $script:Stage4Dir -File |
            Where-Object { $_.Extension -in '.cpp', '.h' } |
            Sort-Object LastWriteTimeUtc -Descending |
            Select-Object -First 1
        $fresh = (-not $newest) -or ($newest.LastWriteTimeUtc -le $binaryTime)
    }

    if (-not $fresh) {
        Write-Host 'Сборка компилятора (один раз, ~15 секунд)…' -ForegroundColor DarkGray
        & docker run --rm `
            -v "$($script:RepoRoot):/src:ro" `
            -v "$($script:CacheDir):/tool" `
            -w /src/stage4-optimization/decaf `
            $script:Image `
            g++ -std=c++17 -O2 -Wall -Wextra -o /tool/decaf `
            main.cpp lexer.cpp parser.cpp ir.cpp sema.cpp cfg.cpp opt.cpp codegen.cpp
        if ($LASTEXITCODE -ne 0) {
            throw 'Сборка компилятора не удалась.'
        }
        Write-Host 'Готово.' -ForegroundColor DarkGray
    }

    return $script:CacheDir
}

# Превращает путь Windows в путь внутри контейнера (/src/...).
function ConvertTo-ContainerPath {
    param([string]$Path)

    try {
        $full = (Resolve-Path -LiteralPath $Path -ErrorAction Stop).Path
    }
    catch {
        throw "Файл не найден: $Path"
    }

    $root = $script:RepoRoot
    if (-not $full.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Файл должен лежать внутри репозитория: $root"
    }
    $relative = $full.Substring($root.Length).TrimStart('\', '/') -replace '\\', '/'
    return "/src/$relative"
}
