# Скрипты сборки, тестов и ручного запуска

Всё, что нужно для работы с компилятором Decaf: от полного прогона тестов до
пошагового показа на защите. Компилятор собирается один раз в
`%TEMP%\decaf-cache` и пересобирается сам, если исходники новее.

## Быстрый старт

| Что нужно | Команда |
|---|---|
| Прогнать все тесты (Windows) | `scripts\test.cmd` |
| Прогнать все тесты (Linux/WSL) | `bash scripts/test.sh` |
| Показать демо на защите | `scripts\demo.cmd` |
| **Ручной режим**: войти в Linux-оболочку | `scripts\shell.cmd` |
| **Ручной режим**: один режим компилятора | `scripts\stage.cmd ir <файл>` |
| **Ручной режим**: скомпилировать и запустить | `scripts\run.cmd <файл>` |

Все команды выполняются из корня репозитория (`C:\Users\TheChosenOne\Desktop\mikro`).

## Ручной запуск: как это устроено

Компилятор живёт в Linux-контейнере, потому что на Windows нет `g++`/`gcc`.
Отсюда главное правило:

> Команды `g++`, `ls`, `/tmp/...` работают **только внутри контейнера**, где
> приглашение выглядит как `root@...#`. В обычной строке `C:\...>` их писать
> бессмысленно — Windows не знает таких команд.

Есть три способа работать вручную.

### 1. Оболочка: `scripts\shell.cmd`

Открывает Linux-оболочку с уже собранным компилятором и подсказкой:

```
scripts\shell.cmd

Вы внутри Linux-контейнера. Компилятор уже собран: /tool/decaf
Текущий каталог: /src/stage4-optimization/decaf (этап 4: оптимизация)

  /tool/decaf -t scan tests/valid/08_recursion.decaf
  /tool/decaf -t ir   tests/valid/08_recursion.decaf | head -n 20
  /tool/decaf -t cfg  tests/valid/08_recursion.decaf | head -n 18
  /tool/decaf tests/invalid/01_semantic_errors.decaf; echo "exit=$?"

  /tool/decaf -S tests/valid/08_recursion.decaf -o /tmp/p.s
  gcc -o /tmp/p /tmp/p.s && /tmp/p

  /tool/decaf -t opt tests/optimize/01_folding.decaf
  /tool/decaf -O -t ir tests/optimize/01_folding.decaf | head -n 20

Выход из контейнера: exit
```

Внутри можно набирать любые команды компилятора. `exit` — выход.
Флаг `-Rebuild` пересобирает компилятор перед входом.

### 2. Одна команда без входа в контейнер

```cmd
scripts\stage.cmd scan stage4-optimization\decaf\tests\valid\08_recursion.decaf -Lines 10
scripts\stage.cmd ir   stage4-optimization\decaf\tests\valid\08_recursion.decaf -Lines 20
scripts\stage.cmd cfg  stage4-optimization\decaf\tests\valid\08_recursion.decaf -Lines 18
scripts\stage.cmd all  stage4-optimization\decaf\tests\invalid\01_semantic_errors.decaf
scripts\stage.cmd opt  stage4-optimization\decaf\tests\optimize\01_folding.decaf
```

Режимы: `scan`, `parse`, `ir`, `cfg`, `opt`, `asm`, `sema`, `all` (обычная
проверка). `-Lines N` обрезает вывод, сохраняя код возврата компилятора.
`opt` всегда запускает оптимизатор и печатает его статистику; флаг
`-Optimize` добавляет `-O` к любому другому режиму.

### 3. Скомпилировать и запустить программу

```cmd
scripts\run.cmd stage4-optimization\decaf\tests\valid\08_recursion.decaf
```

```
fact=720 fib=55 ack=9
sum8=36
1 2 3 4 5 6 7 8 9 10

код возврата: 0
```

Для программы с ошибкой времени выполнения:

```cmd
scripts\run.cmd stage4-optimization\decaf\tests\runtime\01_bounds_write.decaf
```

Флаг `-Optimize` компилирует с `-O`:

```cmd
scripts\run.cmd stage4-optimization\decaf\tests\valid\05_arithmetic.decaf -Optimize
```

```
Decaf runtime error: array index out of bounds

код возврата: 1
```

## Все файлы

| Файл | Назначение |
|---|---|
| `test.cmd`, `test.ps1` | сборка + тесты в контейнере (Windows) |
| `test.sh` | сборка + тесты нативно (Linux/WSL) |
| `demo.cmd`, `demo.ps1`, `demo.sh` | пошаговое демо с паузами |
| `shell.cmd`, `shell.ps1` | интерактивная Linux-оболочка |
| `stage.cmd`, `stage.ps1` | один режим компилятора на файле |
| `run.cmd`, `run.ps1` | компиляция → gcc → запуск |
| `_common.ps1` | общая часть: сборка в кеш, пути |
| `shell-banner.sh` | подсказка при входе в оболочку |

`.cmd` — тонкие обёртки: они вызывают PowerShell с `-ExecutionPolicy Bypass`,
поэтому работают даже при запрете выполнения `.ps1`.

## Опции test

```
--stage 2|3|4|all какие этапы проверять (по умолчанию all)
--asan            собрать с AddressSanitizer и UBSan
--verbose, -v     показывать каждый пройденный тест
--keep            не удалять каталог сборки
--build-dir DIR   собрать в указанный каталог
--cc PATH         C-компилятор для сгенерированного кода (по умолчанию gcc)
-h, --help        справка
```

Этап 4 всегда прогоняется с `--optimize` (компилятор вызывается с `-O`).

В PowerShell: `-Stage`, `-Asan`, `-Verbose`, `-Keep`.

```powershell
.\scripts\test.ps1 -Stage 3 -Asan
.\scripts\test.ps1 -Keep          # бинарники останутся в %TEMP%\decaf-build-...
```

## Опции demo

```
--no-pause   не ждать Enter между шагами
--no-suite   не запускать финальный прогон всех 35 тестов
```

В PowerShell: `-NoPause`, `-NoSuite`.

## Требования

- **Windows:** запущенный Docker Desktop и образ `gcc:13`
  (`docker pull gcc:13`, если его нет). CMake не нужен — сборка идёт напрямую
  `g++`, как в README этапа 4.
- **Linux/WSL:** `g++`, `gcc`, `python3`.
- Запускать из корня репозитория: относительные пути к файлам считаются от
  текущего каталога.

## Что именно проверяется

- **Этап 2** — 18 тестов: 4 корректные программы, 12 наборов семантических
  ошибок, 2 синтаксических; сверяются позиции и тексты диагностик.
- **Этап 3** — 33 теста: 13 программ собираются `gcc` и запускаются (сверяется
  stdout, код возврата и stderr), 6 проверок аварийных ситуаций, 14 наборов
  диагностик.
- **Этап 4** — 35 тестов: те же 33, но с `-O`, плюс 2 теста оптимизатора
  (`tests/optimize/`): сверяется дамп `-t opt` и результат работы программы.

Снимки лежат рядом с тестами (`*.expected`, `*.out`, `*.exit`, `*.err`).
Обновить их после осознанного изменения сообщений можно флагом `--update` у
самого `tests/run_tests.py`.

## Замечания

- Скрипты не пишут в репозиторий: он монтируется в контейнер только на чтение,
  артефакты идут в `/tmp` (или в каталог из `--build-dir`).
- В PowerShell вывод в `stderr` (диагностики компилятора) может подсвечиваться
  красным — это нормально; для показа удобнее `cmd.exe` или Windows Terminal.
- Если Docker не поднят, скрипты завершаются с кодом 2 и подсказкой.
