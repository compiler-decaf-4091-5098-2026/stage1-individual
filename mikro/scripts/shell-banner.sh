#!/usr/bin/env bash
# Подсказка, которая печатается при входе в scripts\shell.cmd

cat <<'EOF'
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
EOF
