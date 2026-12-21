# -*- coding: utf-8 -*-
"""Генератор презентации для защиты компилятора Decaf (этапы 1-3)."""

from pptx import Presentation
from pptx.util import Inches, Pt
from pptx.dml.color import RGBColor
from pptx.enum.text import PP_ALIGN, MSO_ANCHOR
from pptx.enum.shapes import MSO_SHAPE

# ----------------------------------------------------------------------------
# Палитра и константы
# ----------------------------------------------------------------------------
NAVY = RGBColor(0x0E, 0x1C, 0x30)
NAVY_SOFT = RGBColor(0x1A, 0x2C, 0x45)
INK = RGBColor(0x1B, 0x27, 0x33)
MUTED = RGBColor(0x5B, 0x6B, 0x7C)
ACCENT = RGBColor(0x1F, 0x6F, 0xEB)
TEAL = RGBColor(0x0E, 0x9A, 0x8F)
AMBER = RGBColor(0xC9, 0x7B, 0x06)
BG = RGBColor(0xF6, 0xF8, 0xFB)
CARD = RGBColor(0xFF, 0xFF, 0xFF)
BORDER = RGBColor(0xDF, 0xE6, 0xF0)
CODE_BG = RGBColor(0x10, 0x1A, 0x26)
CODE_FG = RGBColor(0xD8, 0xE3, 0xF0)
CODE_KEY = RGBColor(0x7F, 0xC8, 0xFF)
WHITE = RGBColor(0xFF, 0xFF, 0xFF)

FONT = "Calibri"
MONO = "Consolas"

W, H = 13.333, 7.5
prs = Presentation()
prs.slide_width = Inches(W)
prs.slide_height = Inches(H)
BLANK = prs.slide_layouts[6]

slide_no = 0


# ----------------------------------------------------------------------------
# Помощники
# ----------------------------------------------------------------------------
def new_slide(bg=BG):
    global slide_no
    slide_no += 1
    s = prs.slides.add_slide(BLANK)
    rect = s.shapes.add_shape(MSO_SHAPE.RECTANGLE, 0, 0, Inches(W), Inches(H))
    rect.fill.solid()
    rect.fill.fore_color.rgb = bg
    rect.line.fill.background()
    rect.shadow.inherit = False
    return s


def box(slide, x, y, w, h, fill=CARD, line=None, radius=None, line_w=1.0):
    shape_type = MSO_SHAPE.ROUNDED_RECTANGLE if radius else MSO_SHAPE.RECTANGLE
    shp = slide.shapes.add_shape(shape_type, Inches(x), Inches(y), Inches(w), Inches(h))
    if radius:
        shp.adjustments[0] = radius
    if fill is None:
        shp.fill.background()
    else:
        shp.fill.solid()
        shp.fill.fore_color.rgb = fill
    if line is None:
        shp.line.fill.background()
    else:
        shp.line.color.rgb = line
        shp.line.width = Pt(line_w)
    shp.shadow.inherit = False
    return shp


def text(slide, x, y, w, h, runs, size=18, color=INK, bold=False, align=PP_ALIGN.LEFT,
         anchor=MSO_ANCHOR.TOP, line_spacing=1.0, space_after=0, font=FONT,
         margins=(0, 0, 0, 0)):
    tb = slide.shapes.add_textbox(Inches(x), Inches(y), Inches(w), Inches(h))
    tf = tb.text_frame
    tf.word_wrap = True
    tf.auto_size = None
    tf.vertical_anchor = anchor
    tf.margin_left, tf.margin_right, tf.margin_top, tf.margin_bottom = [Inches(m) for m in margins]
    if isinstance(runs, str):
        runs = [[(runs, bold)]]
    first = True
    for para_runs in runs:
        p = tf.paragraphs[0] if first else tf.add_paragraph()
        first = False
        p.alignment = align
        p.line_spacing = line_spacing
        p.space_after = Pt(space_after)
        if isinstance(para_runs, str):
            para_runs = [(para_runs, bold)]
        for item in para_runs:
            if isinstance(item, str):
                item = (item, bold)
            chunk, is_bold = item[0], item[1]
            run = p.add_run()
            run.text = chunk
            run.font.size = Pt(size)
            run.font.name = font
            run.font.bold = is_bold
            run.font.color.rgb = color
    return tb


def header(slide, title, kicker=None, chip=None, chip_color=ACCENT):
    text(slide, 0.62, 0.34, 9.6, 0.34, kicker or "", size=11, color=ACCENT, bold=True)
    text(slide, 0.62, 0.62, 10.9, 0.62, title, size=27, color=NAVY, bold=True)
    bar = box(slide, 0.62, 1.28, 0.95, 0.055, fill=ACCENT)
    bar.line.fill.background()
    if chip:
        cw = 0.16 * len(chip) + 0.42
        shp = box(slide, W - 0.62 - cw, 0.42, cw, 0.34, fill=chip_color, radius=0.5)
        text(slide, W - 0.62 - cw, 0.42, cw, 0.34, chip, size=11, color=WHITE, bold=True,
             align=PP_ALIGN.CENTER, anchor=MSO_ANCHOR.MIDDLE)


def footer(slide, dark=False):
    color = RGBColor(0x8A, 0x9A, 0xAD) if dark else MUTED
    text(slide, 0.62, 7.03, 8.0, 0.3, "Компилятор Decaf · ТЯПиМТ · 2026", size=9, color=color)
    text(slide, W - 1.2, 7.03, 0.58, 0.3, f"{slide_no:02d}", size=9, color=color,
         align=PP_ALIGN.RIGHT)


def bullets(slide, x, y, w, h, items, size=17, color=INK, gap=7, line_spacing=1.02):
    """items: list of (lead, rest) or (lead, rest, level)."""
    tb = slide.shapes.add_textbox(Inches(x), Inches(y), Inches(w), Inches(h))
    tf = tb.text_frame
    tf.word_wrap = True
    tf.auto_size = None
    tf.margin_left = tf.margin_right = tf.margin_top = tf.margin_bottom = 0
    first = True
    for item in items:
        lead, rest = item[0], item[1]
        level = item[2] if len(item) > 2 else 0
        p = tf.paragraphs[0] if first else tf.add_paragraph()
        first = False
        p.line_spacing = line_spacing
        p.space_after = Pt(gap if level == 0 else max(2, gap - 4))
        p.space_before = Pt(0)
        marker = "•  " if level == 0 else "–  "
        indent = "" if level == 0 else "        "
        run = p.add_run()
        run.text = indent + marker
        run.font.size = Pt(size if level == 0 else size - 2)
        run.font.name = FONT
        run.font.bold = True
        run.font.color.rgb = ACCENT if level == 0 else MUTED
        if lead:
            run = p.add_run()
            run.text = lead
            run.font.size = Pt(size if level == 0 else size - 2)
            run.font.name = FONT
            run.font.bold = True
            run.font.color.rgb = NAVY if level == 0 else INK
        if rest:
            run = p.add_run()
            run.text = rest
            run.font.size = Pt(size if level == 0 else size - 2)
            run.font.name = FONT
            run.font.bold = False
            run.font.color.rgb = color if level == 0 else MUTED
    return tb


def code(slide, x, y, w, h, lines, size=11.5, title=None, title_color=CODE_KEY):
    shp = box(slide, x, y, w, h, fill=CODE_BG, radius=0.04)
    shp.line.color.rgb = RGBColor(0x22, 0x30, 0x42)
    shp.line.width = Pt(0.75)
    top = y + 0.14
    if title:
        text(slide, x + 0.22, top, w - 0.44, 0.26, title, size=9.5, color=title_color, bold=True)
        top += 0.3
    tb = slide.shapes.add_textbox(Inches(x + 0.22), Inches(top), Inches(w - 0.44),
                                  Inches(h - (top - y) - 0.1))
    tf = tb.text_frame
    tf.word_wrap = False
    tf.auto_size = None
    tf.margin_left = tf.margin_right = tf.margin_top = tf.margin_bottom = 0
    first = True
    for line in lines:
        p = tf.paragraphs[0] if first else tf.add_paragraph()
        first = False
        p.line_spacing = 1.0
        p.space_after = Pt(0)
        run = p.add_run()
        run.text = line
        run.font.size = Pt(size)
        run.font.name = MONO
        run.font.color.rgb = CODE_FG
    return shp


def stat(slide, x, y, w, value, label, color=ACCENT):
    text(slide, x, y, w, 0.62, value, size=34, color=color, bold=True, align=PP_ALIGN.CENTER)
    text(slide, x, y + 0.66, w, 0.4, label, size=11, color=MUTED, align=PP_ALIGN.CENTER)


def notes(slide, body):
    slide.notes_slide.notes_text_frame.text = body


# ----------------------------------------------------------------------------
# 1. Титул
# ----------------------------------------------------------------------------
s = new_slide(NAVY)
box(s, 0, 0, 0.16, H, fill=ACCENT)
box(s, 0, 0, W, 0.06, fill=TEAL)

text(s, 1.0, 1.15, 9.4, 0.35, "ТЕОРИЯ ЯЗЫКОВ ПРОГРАММИРОВАНИЯ И МЕТОДЫ ТРАНСЛЯЦИИ",
     size=12, color=RGBColor(0x7F, 0xC8, 0xFF), bold=True)
text(s, 1.0, 1.62, 9.6, 1.5, "Компилятор языка Decaf", size=52, color=WHITE, bold=True)
text(s, 1.0, 2.72, 9.8, 0.9,
     "Этапы 1–3: сканер и парсер · семантический анализ · генерация x86-64",
     size=20, color=RGBColor(0xB9, 0xC9, 0xDC))
bar = box(s, 1.0, 3.62, 1.6, 0.06, fill=AMBER)
bar.line.fill.background()

text(s, 1.0, 4.05, 9.6, 0.4,
     "Защита проекта · индивидуальная работа · 2026", size=14,
     color=RGBColor(0x8F, 0xA3, 0xBA))

# декоративный «терминал»
code(s, 1.0, 4.85, 6.5, 1.4, [
    "$ g++ -std=c++17 -O2 -o decaf *.cpp",
    "$ ./decaf -S prog.decaf -o prog.s",
    "$ gcc -o prog prog.s && ./prog",
    "fact(6)=720",
], size=12, title="СБОРКА И ЗАПУСК")

# правая колонка со цифрами
for i, (val, lab) in enumerate([("3", "этапа"), ("4 500", "строк C++17"), ("33/33", "теста")]):
    y = 1.85 + i * 1.35
    text(s, 9.95, y, 2.6, 0.6, val, size=30, color=WHITE, bold=True, align=PP_ALIGN.RIGHT)
    text(s, 9.95, y + 0.55, 2.6, 0.35, lab, size=12, color=RGBColor(0x8F, 0xA3, 0xBA),
         align=PP_ALIGN.RIGHT)

footer(s, dark=True)
notes(s, "Добрый день. Тема защиты — компилятор языка Decaf, который я делал в три этапа: "
         "сканирование и разбор, семантический анализ с построением IR, затем генерация "
         "ассемблера x86-64. Слева — фактический сценарий сборки и запуска, справа — "
         "ключевые цифры проекта. Дальше покажу, что лежит в каталогах, как устроен "
         "компилятор и что именно я проверил.")

# ----------------------------------------------------------------------------
# 2. Что лежит в папках
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Что лежит в каталогах", "ОБЗОР ПРОЕКТА", chip="3 каталога")
cards = [
    ("stage1-lexer-parser", "ЭТАП 1 · СКАНЕР И ПАРСЕР", ACCENT,
     ["decaf.h, lexer.cpp, parser.cpp, main.cpp",
      "827 строк · один бинарник decaf",
      "Собирает AST и печатает его",
      "CLI: decaf file.decaf [--tokens]"],
     "Черновой вариант этапа 1: остановка на первой ошибке, без interface/import."),
    ("stage2-semantic-analysis", "ЭТАП 2 · СЕМАНТИКА", TEAL,
     ["decaf.h, lexer, parser, ir.h/ir.cpp, sema.cpp",
      "3 423 строки · 18/18 тестов",
      "Типизированное IR, таблицы символов",
      "43 вида диагностик"],
     "Полная реализация этапа 1 + IR и все статические проверки."),
    ("stage3-codegen", "ЭТАП 3 · КОДОГЕНЕРАЦИЯ", AMBER,
     ["всё из этапа 2 + cfg.cpp, codegen.cpp",
      "4 505 строк · 33/33 теста",
      "CFG, ассемблер x86-64, runtime checks",
      "CLI: -t scan|parse|ir|cfg|asm"],
     "Файлы этапа 2 совпадают побайтно: этап 3 только добавляет кодогенерацию."),
]
for i, (name, stage, color, lines, note) in enumerate(cards):
    x = 0.62 + i * 4.12
    box(s, x, 1.62, 3.9, 4.35, fill=CARD, line=BORDER, radius=0.05)
    box(s, x, 1.62, 3.9, 0.09, fill=color)
    text(s, x + 0.28, 1.88, 3.3, 0.4, stage, size=10, color=color, bold=True)
    text(s, x + 0.28, 2.2, 3.4, 0.45, name, size=15, color=NAVY, bold=True, font=MONO)
    yy = 2.78
    for line in lines:
        text(s, x + 0.28, yy, 3.35, 0.5, line, size=12.5, color=INK, line_spacing=1.05)
        yy += 0.52
    text(s, x + 0.28, 4.95, 3.35, 0.85, note, size=11, color=MUTED, line_spacing=1.05)

text(s, 0.62, 6.2, 12.1, 0.7,
     [[("Кроме кода: ", True), ("PDF заданий этапов 1–3, README.md в каталогах этапов 2 и 3, "
       "отчёты «Отчет_ЛР2.docx» и «Отчет_ЛР3.docx», каталоги tests/ со снимками ожидаемых "
       "результатов. Артефакты сборки (build/, *.obj) — остатки от MSVC и к текущему "
       "исходнику отношения не имеют.", False)]],
     size=12.5, color=MUTED, line_spacing=1.1)
footer(s)
notes(s, "В корне три каталога — это три последовательных этапа одного и того же "
         "компилятора, и имена каталогов говорят сами за себя: stage1-lexer-parser, "
         "stage2-semantic-analysis, stage3-codegen. Первый — черновая версия этапа 1: "
         "сканер и парсер на 827 строк, печатает AST. Второй — полноценный этап 2: IR, "
         "таблицы символов, семантика, 18 тестов. Третий — этап 3: добавлены CFG и "
         "генератор x86-64, 33 теста. Важная деталь: общие файлы этапов 2 и 3 совпадают "
         "побайтно, то есть третий этап действительно только добавляет кодогенерацию, а "
         "не переписывает предыдущий. Рядом лежат PDF заданий, README и отчёты.")

# ----------------------------------------------------------------------------
# 3. Задание
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Что требовалось на каждом этапе", "ПОСТАНОВКА ЗАДАЧИ", chip="ТЗ")
cols = [
    ("ЭТАП 1", ACCENT, "Сканер и парсер",
     ["Распознавать лексемы Decaf, отбрасывать комментарии и пробелы",
      "Сообщать о лексических ошибках с файлом, строкой и столбцом",
      "Продолжать работу после ошибки, находить как можно больше ошибок",
      "Режим -t scan: таблица лексем",
      "Парсер по грамматике; -t parse; ненулевой код возврата при ошибке"]),
    ("ЭТАП 2", TEAL, "Семантика",
     ["Построить дерево IR и печатать его в отладочном режиме",
      "Таблицы символов: среды, классы, поля, методы, импорты",
      "Все семантические проверки по спецификации",
      "Несколько независимых ошибок за один запуск",
      "Формат file:line:col: error: сообщение, без дублирования"]),
    ("ЭТАП 3", AMBER, "Кодогенерация",
     ["Построить CFG / низкоуровневое представление",
      "Генерировать ассемблер x86-64 (System V AMD64, GNU as)",
      "Проверки времени выполнения по спецификации",
      "Поддержка printf и директивы import, выравнивание стека",
      "Тестовая инфраструктура и проектная документация"]),
]
for i, (stage, color, title, items) in enumerate(cols):
    x = 0.62 + i * 4.12
    box(s, x, 1.6, 3.9, 4.55, fill=CARD, line=BORDER, radius=0.05)
    box(s, x, 1.6, 3.9, 0.09, fill=color)
    text(s, x + 0.3, 1.85, 3.3, 0.3, stage, size=10, color=color, bold=True)
    text(s, x + 0.3, 2.14, 3.3, 0.4, title, size=19, color=NAVY, bold=True)
    bullets(s, x + 0.3, 2.72, 3.32, 3.3,
            [("", it) for it in items], size=13, gap=10, line_spacing=1.02)

text(s, 0.62, 6.35, 12.1, 0.5,
     "Общее требование: один исполняемый файл decaf, диагностика в stderr, коды возврата 0/1/2.",
     size=12.5, color=MUTED)
footer(s)
notes(s, "Требования взяты из PDF заданий. Этап 1 — сканер и парсер: таблица лексем по "
         "-t scan, разбор по грамматике, восстановление после ошибок. Этап 2 — IR, "
         "таблицы символов и все статические проверки, причём за один запуск нужно "
         "сообщать о нескольких ошибках. Этап 3 — CFG, ассемблер x86-64 с проверками "
         "времени выполнения, printf и import, плюс тестовая инфраструктура и проектный "
         "документ.")

# ----------------------------------------------------------------------------
# 4. Архитектура
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Архитектура компилятора", "КОНВЕЙЕР", chip="один бинарник")

stages = [
    ("Сканер", "lexer.cpp", "токены + позиции", ACCENT),
    ("Парсер", "parser.cpp", "AST", ACCENT),
    ("Семантика", "sema.cpp", "IR + символы", TEAL),
    ("Кодоген", "codegen.cpp", ".s", AMBER),
]
x0, y0, bw, bh, gap = 0.62, 2.35, 2.45, 1.5, 0.5
for i, (name, file, out, color) in enumerate(stages):
    x = x0 + i * (bw + gap)
    box(s, x, y0, bw, bh, fill=CARD, line=BORDER, radius=0.06)
    box(s, x, y0, bw, 0.07, fill=color)
    text(s, x, y0 + 0.2, bw, 0.35, name, size=16, color=NAVY, bold=True, align=PP_ALIGN.CENTER)
    text(s, x, y0 + 0.58, bw, 0.25, file, size=10.5, color=MUTED, align=PP_ALIGN.CENTER,
         font=MONO)
    text(s, x, y0 + 0.92, bw, 0.5, out, size=11.5, color=color,
         align=PP_ALIGN.CENTER, bold=True)
    if i < len(stages) - 1:
        ar = s.shapes.add_shape(MSO_SHAPE.RIGHT_ARROW, Inches(x + bw + 0.14),
                                Inches(y0 + bh / 2 - 0.11), Inches(0.22), Inches(0.22))
        ar.fill.solid()
        ar.fill.fore_color.rgb = RGBColor(0xB7, 0xC4, 0xD4)
        ar.line.fill.background()
        ar.shadow.inherit = False

# вход
box(s, 0.62, 1.6, 2.45, 0.5, fill=NAVY, radius=0.1)
text(s, 0.62, 1.6, 2.45, 0.5, "prog.decaf", size=12, color=WHITE, bold=True,
     align=PP_ALIGN.CENTER, anchor=MSO_ANCHOR.MIDDLE, font=MONO)
ar = s.shapes.add_shape(MSO_SHAPE.DOWN_ARROW, Inches(1.735), Inches(2.12), Inches(0.22), Inches(0.2))
ar.fill.solid(); ar.fill.fore_color.rgb = RGBColor(0xB7, 0xC4, 0xD4); ar.line.fill.background()
ar.shadow.inherit = False

# CFG — отдельная ветка от IR
cfg_x = x0 + 2 * (bw + gap)
box(s, cfg_x, 4.3, bw, 0.85, fill=CARD, line=BORDER, radius=0.08)
text(s, cfg_x, 4.38, bw, 0.3, "CFG · cfg.cpp", size=12, color=AMBER, bold=True,
     align=PP_ALIGN.CENTER)
text(s, cfg_x, 4.68, bw, 0.3, "дамп -t cfg, вне кодогенерации", size=9.5, color=MUTED,
     align=PP_ALIGN.CENTER)
ar = s.shapes.add_shape(MSO_SHAPE.DOWN_ARROW, Inches(cfg_x + bw / 2 - 0.11), Inches(3.87),
                        Inches(0.22), Inches(0.2))
ar.fill.solid(); ar.fill.fore_color.rgb = RGBColor(0xD8, 0xC0, 0x8A); ar.line.fill.background()
ar.shadow.inherit = False

# выход
out_x = x0 + 3 * (bw + gap)
box(s, out_x, 4.3, bw, 0.6, fill=TEAL, radius=0.1)
text(s, out_x, 4.3, bw, 0.6, "gcc → ELF → ./prog", size=12.5, color=WHITE, bold=True,
     align=PP_ALIGN.CENTER, anchor=MSO_ANCHOR.MIDDLE)
ar = s.shapes.add_shape(MSO_SHAPE.DOWN_ARROW, Inches(out_x + bw / 2 - 0.11), Inches(3.87),
                        Inches(0.22), Inches(0.2))
ar.fill.solid(); ar.fill.fore_color.rgb = RGBColor(0xB7, 0xC4, 0xD4); ar.line.fill.background()
ar.shadow.inherit = False

bullets(s, 0.62, 5.4, 12.1, 1.5, [
    ("Единый бинарник decaf. ", "Стадия останавливается флагом -t scan|parse|ir|cfg|asm; "
     "-S пишет ассемблер в файл, -o задаёт имя."),
    ("IR — единственный интерфейс между этапами 2 и 3. ", "Кодогенератор не обращается к AST "
     "и не знает правил языка: только типы, символы и раскладку."),
    ("CFG — боковая ветка от IR: ", "дамп и анализ, в генерации кода не участвует."),
], size=13.5, gap=6)
footer(s)
notes(s, "Классический конвейер: сканер, парсер, семантический анализ с построением IR, "
         "затем кодогенератор. Ключевое архитектурное решение — IR как единственный "
         "интерфейс между фронтендом и бэкендом: генератор кода видит только типизированное "
         "дерево с разрешёнными символами и раскладкой, но не AST и не правила языка. "
         "CFG показан отдельной веткой: он строится из IR и используется для анализа и "
         "документирования, а не для эмиссии кода.")

# ----------------------------------------------------------------------------
# 5. Сканер
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Этап 1. Сканер", "ЛЕКСИЧЕСКИЙ АНАЛИЗ", chip="lexer.cpp · 286 строк")
bullets(s, 0.62, 1.55, 6.5, 4.9, [
    ("Рукописный, без flex/bison: ", "один проход по строке, принцип максимального совпадения."),
    ("22 ключевых слова, ", "идентификаторы, десятичные и шестнадцатеричные литералы."),
    ("Литералы не интерпретируются: ", "текст сохраняется как есть, диапазон проверяет "
     "семантика — как требует приложение к этапу 1."),
    ("Строки и символы с escape-последовательностями, ", "однострочные // и блочные /* */ "
     "комментарии."),
    ("Ошибка не останавливает сканирование: ", "диагностика + токен Error, работа продолжается."),
    ("Формат диагностики: ", "file:line:col: error: сообщение."),
], size=15, gap=11)

code(s, 7.4, 1.62, 5.3, 2.35, [
    "$ ./decaf -t scan hello.decaf",
    "Id 'print' @1:1",
    "LParen '(' @1:6",
    "StringLit 'Hello, World!' @1:7",
    "RParen ')' @1:22",
    "Semi ';' @1:23",
    "KwClass 'class' @2:1",
    "Id 'Hello' @2:7",
    "LBrace '{' @2:13",
], size=11, title="РЕЖИМ -t scan")

code(s, 7.4, 4.2, 5.3, 2.3, [
    "err.decaf:3:14: error: unterminated",
    "  string literal",
    "err.decaf:5:9: error: unexpected",
    "  character '@'",
    "err.decaf:7:1: error: unterminated",
    "  block comment",
    "err.decaf:9:5: error: unexpected '&';",
    "  did you mean '&&'?",
], size=11, title="ДИАГНОСТИКА: РАБОТА ПРОДОЛЖАЕТСЯ")
footer(s)
notes(s, "Сканер написан вручную, без генераторов: для языка такого размера это проще и "
         "даёт полный контроль над позициями и восстановлением. Важное решение из "
         "приложения к заданию: целочисленные литералы не интерпретируются в сканере, "
         "текст сохраняется до семантики, где и проверяется диапазон вместе со свёрткой "
         "унарного минуса. При лексической ошибке сканер не падает: пишет диагностику с "
         "позицией и продолжает, поэтому одна опечатка не скрывает остальные.")

# ----------------------------------------------------------------------------
# 6. Парсер
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Этап 1. Парсер", "СИНТАКСИЧЕСКИЙ АНАЛИЗ", chip="parser.cpp · 749 строк")
bullets(s, 0.62, 1.55, 6.6, 4.9, [
    ("Рекурсивный спуск, 10 уровней приоритета: ", "присваивание → || → && → равенства → "
     "отношения → + − → * / % → унарные → постфиксные → первичные."),
    ("Грамматика LL(1) ", "с двумя контекстными решениями: looksLikeVarDecl (объявление "
     "внутри оператора) и конструктор (имя члена = имя класса и далее «(»)."),
    ("Восстановление panic-mode: ", "исключение ParseError ловится на границе оператора, "
     "члена класса или объявления; токены пропускаются до якоря «;» / «}»."),
    ("Гарантированное продвижение позиции ", "— восстановление не зацикливается, за запуск "
     "видно несколько независимых ошибок."),
    ("На этапе 2 добавлены ", "interface, import и конструкторы; исправлен разбор new int[5]."),
], size=14.5, gap=9)

code(s, 7.5, 1.62, 5.2, 2.0, [
    "For",
    "  init: VarDecl(int i)",
    "  cond: Binary(<)",
    "    Ident(i)  IntLit(5)",
    "  update: Assign(i, i + 1)",
    "  body: Block",
    "    If (i == 3) Continue",
], size=10.5, title="AST (-t parse), сокращённо")

box(s, 7.5, 3.85, 5.2, 1.95, fill=CARD, line=BORDER, radius=0.05)
text(s, 7.72, 4.0, 4.8, 0.3, "ПОЧЕМУ НЕ ГЕНЕРАТОР", size=9.5, color=ACCENT, bold=True)
text(s, 7.72, 4.3, 4.75, 2.0,
     "flex + bison добавили бы внешние зависимости и усложнили сборку под MSVC, а "
     "управление восстановлением и точными позициями в рукописном коде проще. "
     "Кроме того, ручной код хранит неинтерпретированные литералы и позицию каждого "
     "узла — это понадобилось на этапе 2 для диагностик.",
     size=11.5, color=INK, line_spacing=1.08)
footer(s)
notes(s, "Парсер — рекурсивный спуск с уровнями приоритетов, как в Tiger. Грамматика почти "
         "LL(1); два места требуют контекстной проверки: объявление переменной внутри "
         "оператора и конструктор. Восстановление после ошибки — panic-mode: исключение "
         "ловится на ближайшей границе, токены пропускаются до якоря, позиция гарантированно "
         "продвигается. Генераторы парсеров сознательно не использовались: они добавили бы "
         "зависимости и усложнили бы точные позиции и восстановление.")

# ----------------------------------------------------------------------------
# 7. IR
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Этап 2. IR и таблицы символов", "ПРОМЕЖУТОЧНОЕ ПРЕДСТАВЛЕНИЕ", chip="ir.h · ir.cpp")
bullets(s, 0.62, 1.55, 6.5, 4.9, [
    ("IR — типизированное разрешённое дерево: ", "у выражения есть тип, у идентификатора — "
     "символ, у класса — раскладка полей и таблицы членов."),
    ("Символ знает: ", "вид (локальная / параметр / поле / static-поле), класс-владелец, "
     "метод-владелец, слот кадра или смещение в объекте."),
    ("Стек сред на метод: ", "параметры и неявный this, каждый блок — новая среда, поиск "
     "от внутренней к внешней (затенение)."),
    ("Таблицы членов копируются вниз по иерархии: ", "поиск поля или метода — O(1), "
     "переопределение запрещено."),
    ("Два прохода: ", "глобальные имена → классы и сигнатуры → тела методов. Ссылки в любом "
     "порядке, циклы наследования ловятся до анализа тел."),
], size=14, gap=8)

code(s, 7.4, 1.62, 5.3, 4.85, [
    "Class Point (instance size 16)",
    "  field int x offset=0",
    "  field int y offset=8",
    "  ctor void Point(this : Point, a : int,",
    "                    b : int) frameSlots=3",
    "    Block",
    "      ExprStmt",
    "        Assign [type=int] =",
    "          FieldAccess [type=int] .x offset 0",
    "            This [type=Point]",
    "          Var [type=int] a (kind 1)",
    "  method int sum(this : Point) frameSlots=1",
    "    Block",
    "      Return",
    "        Binary [type=int] op '+'",
    "          FieldAccess [type=int] .x offset 0",
    "            This [type=Point]",
    "          FieldAccess [type=int] .y offset 8",
    "            This [type=Point]",
    "Class Main (instance size 0)",
    "  method void main() [static] frameSlots=3",
    "    Block",
    "      VarDecl p : Point slot=0",
    "        NewObject [type=Point] Point (ctor)",
    "          IntLit [type=int] 1 => 1",
    "          IntLit [type=int] 2 => 2",
    "      VarDecl s : int slot=1",
    "        Call [type=int] Point.sum argc=0",
    "          Var [type=Point] p (kind 0)",
], size=9, title="ДАМП IR (-t ir), сокращённо")
footer(s)
notes(s, "IR — центральная идея этапа 2. Это не копия AST, а дерево с зафиксированными "
         "результатами анализа: типы, привязка идентификаторов к символам, раскладка классов. "
         "Символ сразу знает свой слот кадра или смещение в объекте, поэтому генератору кода "
         "на третьем этапе не нужны ни области видимости, ни таблицы символов. Таблицы "
         "членов копируются вниз по иерархии — поиск за O(1), а переопределение при этом "
         "естественно запрещено. Разрешение идёт в два прохода, чтобы классы могли "
         "ссылаться друг на друга в любом порядке.")

# ----------------------------------------------------------------------------
# 8. Семантика и несколько ошибок
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Этап 2. Семантические проверки", "СТАТИЧЕСКИЙ АНАЛИЗ", chip="sema.cpp · 1 407 строк")

box(s, 0.62, 1.55, 6.15, 4.95, fill=CARD, line=BORDER, radius=0.04)
text(s, 0.86, 1.72, 5.6, 0.3, "ЧТО ПРОВЕРЯЕТСЯ", size=9.5, color=ACCENT, bold=True)
bullets(s, 0.86, 2.05, 5.65, 4.3, [
    ("Имена: ", "дубликаты в области, затенение, необъявленные идентификаторы."),
    ("Наследование: ", "существование предка, циклы, наследование от интерфейса."),
    ("Интерфейсы: ", "полнота реализации и точное совпадение сигнатур."),
    ("Типы: ", "операторы, условия, return, аргументы, upcast, null, void."),
    ("Доступ: ", "static/instance, this, поля и методы, конструкторы."),
    ("Поток: ", "lvalue, break/continue, массивы и индексы."),
    ("Литералы: ", "диапазон 64-битного int и свёртка унарного минуса."),
    ("Импорты: ", "объявление внешних C-функций, аргументы не проверяются."),
    ("Точка входа: ", "ровно один static void main()."),
], size=13, gap=9)

box(s, 6.95, 1.55, 5.75, 4.95, fill=CARD, line=BORDER, radius=0.04)
text(s, 7.19, 1.72, 5.2, 0.3, "НЕСКОЛЬКО ОШИБОК ЗА ЗАПУСК", size=9.5, color=TEAL, bold=True)
bullets(s, 7.19, 2.05, 5.25, 2.1, [
    ("Лексер: ", "без исключений — диагностика и продолжение."),
    ("Парсер: ", "ParseError как сигнал, синхронизация по якорям."),
    ("Семантика: ", "тип Error удовлетворяет любой проверке — каскад подавлен."),
    ("Сток: ", "лимит 200 сообщений, стабильная сортировка по позиции."),
], size=12, gap=5)
code(s, 7.19, 3.9, 5.25, 2.4, [
    "p.decaf:4:9: error: field 'x' is",
    "  already declared in class 'A'",
    "p.decaf:9:9: error: use of",
    "  undeclared identifier 'z'",
    "p.decaf:11:17: error: operand of '+'",
    "  must have type int, got bool",
    "p.decaf:12:13: error: condition of",
    "  'if' must have type bool, got int",
    "p.decaf:36:29: error: array size",
    "  must be greater than zero",
], size=9.5, title="ПРИМЕР ВЫВОДА")
footer(s)
notes(s, "Семантический анализатор проверяет всё, что перечислено в спецификации: имена и "
         "области видимости, наследование и интерфейсы, типы всех операторов и вызовов, "
         "static/instance, lvalue, break/continue, литералы и точку входа. Главное "
         "требование этапа — несколько ошибок за запуск. Для этого на всех трёх уровнях "
         "ошибка не прерывает работу: лексер возвращает токен Error, парсер восстанавливается "
         "по якорям, семантика подставляет тип Error, который удовлетворяет любой проверке. "
         "Диагностики собираются, сортируются по позиции и печатаются в формате "
         "файл:строка:столбец.")

# ----------------------------------------------------------------------------
# 9. CFG
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Этап 3. Граф потока управления", "CFG", chip="cfg.cpp · 254 строки")
bullets(s, 0.62, 1.55, 6.3, 4.9, [
    ("Базовые блоки ", "выделяются по управляющим конструкциям: if, while, for, return, "
     "break, continue."),
    ("Единый вход и единый выход: ", "return ведёт в блок exit; break/continue — к целям цикла."),
    ("Условие цикла — отдельный блок, ", "потому что оно вычисляется повторно."),
    ("Недостижимые блоки помечаются ", "обходом в глубину от входа."),
    ("Дамп -t cfg: ", "блоки, операторы с номерами строк, список преемников."),
    ("Кодогенератор эмитит код напрямую из IR: ", "при стековой модели и без оптимизаций "
     "линейный список блоков не даёт выигрыша, но добавляет риск рассинхронизации меток."),
], size=14, gap=10)

code(s, 7.2, 1.62, 5.5, 3.75, [
    "Method Main.main (12 blocks)",
    "  block 0 [entry]",
    "    line 3: VarDecl total slot=0",
    "    successors: 2",
    "  block 2",
    "    line 4: For (condition)",
    "    successors: 3 5",
    "  block 3",
    "    line 5: If (condition)",
    "    successors: 6 7",
    "  block 4",
    "    line 4: ExprStmt",
    "    successors: 2",
    "  block 8 [unreachable]",
    "    successors: -",
    "  block 9",
    "    line 8: While (condition)",
    "    successors: 10 11",
], size=10, title="ДАМП CFG (-t cfg)")

box(s, 7.2, 5.55, 5.5, 0.95, fill=RGBColor(0xEE, 0xF3, 0xF9), line=None, radius=0.06)
text(s, 7.42, 5.55, 5.1, 0.95,
     [[("12 блоков", True), (" для метода с for, if/continue и while; недостижимый код "
       "помечен явно.", False)]],
     size=11, color=INK, anchor=MSO_ANCHOR.MIDDLE, line_spacing=1.05)
footer(s)
notes(s, "CFG строится для каждого метода: базовые блоки, рёбра для ветвлений, циклов, "
         "break и continue, единый блок выхода, пометка недостижимых блоков. Дамп доступен "
         "по -t cfg и используется для отладки и документирования. Здесь важно честно "
         "сказать: кодогенератор CFG не использует, он идёт по структурированному IR. Это "
         "осознанный выбор в пользу простоты, и он зафиксирован в проектном документе; на "
         "этапах анализа потока данных CFG станет основой.")

# ----------------------------------------------------------------------------
# 10. Кодогенератор
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Этап 3. Генератор x86-64", "КОДОГЕНЕРАЦИЯ", chip="codegen.cpp · 657 строк")
bullets(s, 0.62, 1.55, 6.35, 4.9, [
    ("AT&T-синтаксис GNU as, ", "один файл .s, компоновка стандартным gcc."),
    ("Стековая машина: ", "результат выражения в %rax, промежуточные значения — push/pop."),
    ("Кадр: ", "push %rbp; sub $16·k, %rsp; параметры копируются в слоты, this — первый "
     "аргумент."),
    ("Вызовы: ", "область под аргументы, первые шесть — в %rdi…%r9, остальные на стек; "
     "%rsp кратен 16 в точке call; для printf %al = 0."),
    ("Имена: ", "_D_Class_method, конструктор _D_Class_ctor; внешние функции — name@PLT."),
    ("Точка входа: ", "обёртка main вызывает статический main класса и возвращает 0."),
], size=13.5, gap=7)

code(s, 7.25, 1.62, 5.45, 4.85, [
    "_D_Main_fact:",
    "  pushq %rbp",
    "  movq %rsp, %rbp",
    "  subq $16, %rsp",
    "  movq %rdi, -8(%rbp)",
    "  ...",
    "  cmpq %rax, %rcx",
    "  setle %al",
    "  testq %rax, %rax",
    "  je .Lendif2",
    "  movabsq $1, %rax",
    "  jmp .Lret0",
    "  ...",
    "  movq %rax, 0(%rsp)",
    "  movq 0(%rsp), %rdi",
    "  xorl %eax, %eax",
    "  call _D_Main_fact",
    "  addq $8, %rsp",
    "  popq %rcx",
    "  imulq %rcx, %rax",
    "  jmp .Lret0",
    "  call __decaf_falloff_error",
    ".Lret0:",
    "  movq %rbp, %rsp",
    "  popq %rbp",
    "  ret",
], size=9.5, title="fact(n): n <= 1 ? 1 : n * fact(n-1)")
footer(s)
notes(s, "Генератор выдаёт AT&T-ассемблер и использует простую стековую модель: каждое "
         "выражение оставляет результат в rax, промежуточные значения кладутся в стек. "
         "Регистрового распределения нет — это прямо разрешено заданием. Основная "
         "аккуратность нужна в вызовах: область под аргументы, первые шесть в регистры, "
         "остальные на стек, выравнивание rsp по 16 байт и обнуление al для вариативных "
         "функций. На слайде — реальный фрагмент для рекурсивного факториала.")

# ----------------------------------------------------------------------------
# 11. Данные и runtime checks
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Этап 3. Данные и проверки времени выполнения", "МОДЕЛЬ ПАМЯТИ", chip="System V AMD64")

rows = [
    ("Объект", "calloc(1, instanceSize); поля по смещениям 0, 8, 16…; конструктор после выделения"),
    ("Массив", "заголовок длины 8 байт + элементы по 8 байт; new T[n] проверяет n > 0"),
    ("Строка", ".rodata с экранированием; == и != сравнивают содержимое через strcmp"),
    ("Static-поле", ".bss, метка _D_Class_field"),
    ("Кадр метода", "слоты по 8 байт, размер округлён до 16"),
]
y = 1.6
for i, (name, desc) in enumerate(rows):
    fill = CARD if i % 2 == 0 else RGBColor(0xEE, 0xF3, 0xF9)
    box(s, 0.62, y, 7.55, 0.62, fill=fill, line=None)
    text(s, 0.82, y, 1.85, 0.62, name, size=13, color=NAVY, bold=True, anchor=MSO_ANCHOR.MIDDLE)
    text(s, 2.62, y, 5.4, 0.62, desc, size=11.5, color=INK, anchor=MSO_ANCHOR.MIDDLE)
    y += 0.64

code(s, 0.62, 4.95, 7.55, 1.55, [
    "# a[i]: проверка границ перед загрузкой",
    "testq %rax, %rax        # index < 0 ?",
    "js    .Lbounds_error",
    "cmpq  (%rcx), %rax      # index >= len ?",
    "jl    .Lbounds_ok",
], size=9.5, title="ОБРАЩЕНИЕ К ЭЛЕМЕНТУ МАССИВА")

box(s, 8.45, 1.6, 4.25, 2.4, fill=CARD, line=BORDER, radius=0.05)
text(s, 8.67, 1.76, 3.8, 0.3, "ПРОВЕРКИ ВРЕМЕНИ ВЫПОЛНЕНИЯ", size=9.5, color=AMBER, bold=True)
bullets(s, 8.67, 2.08, 3.85, 2.0, [
    ("Индекс вне границ: ", "сообщение в stderr, exit(1)."),
    ("Размер массива ≤ 0: ", "сообщение, exit(1)."),
    ("Конец non-void метода: ", "сообщение, exit(2)."),
    ("Коды возврата: ", "1 — границы и размер, 2 — конец метода."),
], size=11, gap=5)

code(s, 8.45, 4.35, 4.25, 2.15, [
    "movl $2, %edi      # stderr",
    "leaq msg(%rip), %rsi",
    "movl $len, %edx",
    "movl $1, %eax      # write",
    "syscall",
    "movl $1, %edi      # code",
    "movl $60, %eax     # exit",
    "syscall",
], size=9, title="СИСТЕМНЫЕ ВЫЗОВЫ, НЕ libc")
footer(s)
notes(s, "Модель данных простая и предсказуемая: объект — это calloc плюс последовательные "
         "смещения полей, массив — восьмибайтный заголовок с длиной и элементы по восемь "
         "байт, строки лежат в rodata. Проверки времени выполнения сделаны системными "
         "вызовами write и exit, а не через libc, поэтому они работают даже до инициализации "
         "stdio. Индекс проверяется при каждом обращении, размер массива — при создании, "
         "достижение конца non-void метода — отдельной заглушкой с кодом 2.")

# ----------------------------------------------------------------------------
# 12. Демонстрация
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Сквозной пример", "ДЕМОНСТРАЦИЯ", chip="работает end-to-end")

code(s, 0.62, 1.6, 5.6, 3.3, [
    "import printf;",
    "",
    "// Сквозной пример: рекурсия и printf",
    "class Main {",
    "  static int fact(int n) {",
    "    if (n <= 1) return 1;",
    "    return n * fact(n - 1);",
    "  }",
    "  static void main() {",
    '    printf("fact(6)=%d\\n",',
    "           fact(6));",
    "  }",
    "}",
], size=11, title="prog.decaf")

code(s, 6.5, 1.6, 6.2, 3.3, [
    "_D_Main_main:",
    "  pushq %rbp",
    "  movq %rsp, %rbp",
    "  subq $16, %rsp",
    "  leaq .Lstr3(%rip), %rax",
    "  movq %rax, 0(%rsp)",
    "  subq $16, %rsp",
    "  movabsq $6, %rax",
    "  movq %rax, 8(%rsp)",
    "  movq 8(%rsp), %rdi",
    "  xorl %eax, %eax",
    "  call _D_Main_fact",
    "  movq %rax, 8(%rsp)",
    "  movq 0(%rsp), %rdi",
    "  movq 8(%rsp), %rsi",
    "  call printf@PLT",
], size=9.5, title="prog.s (фрагмент)")

box(s, 0.62, 5.15, 12.08, 1.15, fill=NAVY, radius=0.06)
text(s, 0.95, 5.15, 5.4, 1.15, "$ ./decaf -S prog.decaf -o prog.s\n$ gcc -o prog prog.s\n$ ./prog",
     size=11.5, color=RGBColor(0x9F, 0xB4, 0xCA), font=MONO, anchor=MSO_ANCHOR.MIDDLE,
     line_spacing=1.15)
text(s, 6.4, 5.15, 5.9, 1.15, "fact(6)=720", size=26, color=WHITE, bold=True, font=MONO,
     align=PP_ALIGN.RIGHT, anchor=MSO_ANCHOR.MIDDLE)
footer(s)
notes(s, "Вот полный путь за один запуск: исходник на Decaf, сгенерированный ассемблер и "
         "результат. Обратите внимание на вызов printf: строка кладётся в rodata, аргументы "
         "раскладываются в область вызова, al обнуляется, потому что функция вариативная. "
         "Программа собирается обычным gcc и печатает fact(6)=720 — это ровно тот пример, "
         "который есть в README.")

# ----------------------------------------------------------------------------
# 13. Тестирование
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Тестовая инфраструктура", "ПРОВЕРКА КАЧЕСТВА", chip="run_tests.py")

stat(s, 0.62, 1.55, 2.9, "18/18", "тестов этапа 2", TEAL)
stat(s, 3.62, 1.55, 2.9, "33/33", "тестов этапа 3", AMBER)
stat(s, 6.62, 1.55, 2.9, "102", "ожидаемые диагностики", ACCENT)
stat(s, 9.62, 1.55, 3.08, "6", "проверок runtime", NAVY_SOFT)

box(s, 0.62, 2.95, 5.95, 3.3, fill=CARD, line=BORDER, radius=0.04)
text(s, 0.86, 3.1, 5.4, 0.3, "ЭТАП 2 · 18 ТЕСТОВ", size=9.5, color=TEAL, bold=True)
bullets(s, 0.86, 3.42, 5.45, 2.7, [
    ("valid/ — 4 программы: ", "код 0, пустой stderr, -t ir строит дерево."),
    ("invalid/ — 12 программ: ", "снимок .expected, сверяются позиция и текст."),
    ("syntax/ — 2 программы: ", "лексические и синтаксические ошибки."),
    ("Лишние диагностики запрещены: ", "проверяется и отсутствие дубликатов."),
    ("--update ", "перезаписывает снимки после осознанного изменения сообщений."),
], size=13, gap=10)

box(s, 6.72, 2.95, 5.98, 3.3, fill=CARD, line=BORDER, radius=0.04)
text(s, 6.96, 3.1, 5.4, 0.3, "ЭТАП 3 · 33 ТЕСТА", size=9.5, color=AMBER, bold=True)
bullets(s, 6.96, 3.42, 5.5, 2.7, [
    ("valid/ — 13 программ: ", "-S → gcc → запуск; stdout, exit и stderr сверяются со "
     "снимками; дополнительно -t cfg."),
    ("runtime/ — 6 программ: ", "ожидаемые код возврата и подстрока сообщения."),
    ("invalid/ и syntax/ — 14 программ: ", "снимки диагностик, как на этапе 2."),
    ("Таймауты ", "на компиляцию, сборку и запуск; сборка в temp-каталоге."),
    ("Флаги --update и --keep, ", "прогон под ASan/UBSan."),
], size=13, gap=10)
footer(s)
notes(s, "Тестовая инфраструктура — обычный Python-скрипт без зависимостей. На этапе 2 "
         "18 тестов: корректные программы, 12 наборов семантических ошибок и 2 "
         "синтаксических; для плохих программ сверяются и позиции, и тексты, и отсутствие "
         "лишних сообщений. На этапе 3 — 33 теста: 13 программ реально собираются gcc и "
         "запускаются, вывод сравнивается со снимком; 6 тестов проверяют аварийные ситуации "
         "по коду возврата и тексту; остальные 14 — диагностики. Всё это прогоняется и под "
         "санитайзерами.")

# ----------------------------------------------------------------------------
# 14. Что проверено
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Что я проверил", "ФАКТИЧЕСКИЙ ПРОГОН", chip="14.12.2026", chip_color=TEAL)

box(s, 0.62, 1.6, 7.6, 4.9, fill=CARD, line=BORDER, radius=0.04)
text(s, 0.86, 1.76, 7.0, 0.3, "СБОРКА И ПРОГОН (LINUX, G++ 13.5, -WALL -WEXTRA)",
     size=9.5, color=TEAL, bold=True)
checks = [
    ("Сборка всех трёх этапов", "0 ошибок, 0 предупреждений"),
    ("этап 2 · run_tests.py", "18/18 тестов пройдено"),
    ("этап 3 · run_tests.py", "33/33 теста пройдено"),
    ("этап 2 под ASan + UBSan", "18/18, сообщений санитайзеров нет"),
    ("этап 3 под ASan + UBSan", "33/33, сообщений санитайзеров нет"),
    ("Сквозной пример", "prog.decaf → prog.s → gcc → «fact(6)=720», код 0"),
    ("Режимы -t scan/parse/ir/cfg/asm", "работают, дампы корректны"),
    ("Диагностика", "file:line:col, несколько ошибок за запуск"),
]
y = 2.12
for name, result in checks:
    text(s, 0.86, y, 0.32, 0.3, "✓", size=13, color=TEAL, bold=True)
    text(s, 1.18, y, 3.55, 0.3, name, size=11.5, color=INK)
    text(s, 4.72, y, 3.3, 0.3, result, size=11.5, color=MUTED)
    y += 0.52

box(s, 8.45, 1.6, 4.25, 2.2, fill=RGBColor(0xFF, 0xF6, 0xE5), line=RGBColor(0xF0, 0xD9,
    0xA8), radius=0.05)
text(s, 8.67, 1.74, 3.85, 0.3, "ОКРУЖЕНИЕ", size=9.5, color=AMBER, bold=True)
text(s, 8.67, 2.04, 3.85, 1.7,
     "На этой машине нет MSVC/CMake и Linux-дистрибутива WSL, поэтому сборка и тесты "
     "выполнены в контейнере gcc:13 (Debian). Целевая платформа компилятора — Linux "
     "x86-64, так что это штатное окружение.",
     size=11, color=INK, line_spacing=1.08)

box(s, 8.45, 4.05, 4.25, 2.45, fill=RGBColor(0xFD, 0xEE, 0xEE), line=RGBColor(0xF2, 0xC9,
    0xC9), radius=0.05)
text(s, 8.67, 4.19, 3.85, 0.3, "НАЙДЕНО ПРИ ПРОВЕРКЕ", size=9.5, color=RGBColor(0xB4, 0x3A,
    0x3A), bold=True)
text(s, 8.67, 4.49, 3.85, 1.9,
     "В stage1-lexer-parser/build лежит decaf.exe, собранный из другого каталога "
     "(Desktop\\trr), — устаревший артефакт. Сам исходник этапа 1 собирается заново и "
     "работает, но его CLI — --tokens, а не -t scan. Каталоги build/ и *.obj к текущей "
     "сборке отношения не имеют.",
     size=11, color=INK, line_spacing=1.08)
footer(s)
notes(s, "Теперь главное — что я реально проверил. Все три каталога собираются g++ 13.5 "
         "без единого предупреждения при -Wall -Wextra. Оба набора тестов проходят: 18/18 "
         "на этапе 2 и 33/33 на этапе 3, в том числе под ASan и UBSan. Сквозной пример "
         "компилируется, линкуется и печатает fact(6)=720. Отдельно отмечу два факта: на "
         "этой машине нет MSVC и CMake, поэтому сборка шла в Linux-контейнере — это штатная "
         "целевая платформа; и старый decaf.exe в build — артефакт из другого каталога, к "
         "текущему исходнику отношения не имеет.")

# ----------------------------------------------------------------------------
# 15. Ограничения
# ----------------------------------------------------------------------------
s = new_slide()
header(s, "Ограничения и принятые решения", "ЧЕСТНО О ГРАНИЦАХ", chip="допущения")
left = [
    ("Статическая диспетчеризация: ", "переопределение и перегрузка методов не поддерживаются, "
     "вызов разрешается по статическому типу."),
    ("Интерфейсы — только контракты: ", "переменная интерфейсного типа запрещена."),
    ("Конструктор предка не вызывается автоматически: ", "поля обнуляются при выделении."),
    ("int — 64-битный, string — указатель на C-строку, ", "массивы одномерные с заголовком "
     "длины."),
    ("Нет проверок null, деления на 0 и переполнения: ", "спецификация этапа их не требует."),
    ("Нет распределения регистров и оптимизаций: ", "код объёмный, но корректный."),
]
right = [
    ("CFG не используется кодогенератором: ", "эмиссия идёт из структурированного IR."),
    ("Цель — Linux x86-64: ", "на Windows нужен WSL или контейнер."),
    ("Формат -t scan отличается от примера в задании: ", "тип, лексема и позиция вместо "
     "«строка тип текст»."),
    ("Каталог этапа 1 — черновой: ", "--tokens вместо -t scan, остановка на первой ошибке; "
     "актуальная реализация — в каталогах этапов 2 и 3."),
    ("Тестовый раннер требует gcc: ", "на Windows запускается через WSL или контейнер."),
    ("Диагностики — только на английском, ", "без примечаний «ранее объявлено здесь»."),
]
box(s, 0.62, 1.6, 5.95, 4.45, fill=CARD, line=BORDER, radius=0.04)
text(s, 0.86, 1.76, 5.4, 0.3, "РЕШЕНИЯ ПО ЯЗЫКУ И КОДУ", size=9.5, color=ACCENT, bold=True)
bullets(s, 0.86, 2.1, 5.45, 3.8, left, size=13, gap=12)

box(s, 6.75, 1.6, 5.95, 4.45, fill=CARD, line=BORDER, radius=0.04)
text(s, 6.99, 1.76, 5.4, 0.3, "ГРАНИЦЫ РЕАЛИЗАЦИИ", size=9.5, color=AMBER, bold=True)
bullets(s, 6.99, 2.1, 5.45, 3.8, right, size=13, gap=12)

text(s, 0.62, 6.15, 12.1, 0.5,
     "Все перечисленные решения и допущения зафиксированы в README.md и в отчётах по этапам 2 и 3.",
     size=12.5, color=MUTED)
footer(s)
notes(s, "Хочу сразу обозначить границы, чтобы не было неожиданных вопросов. Диспетчеризация "
         "статическая, переопределения и перегрузки нет; интерфейсы — только контракты. "
         "Проверок на null, деление на ноль и переполнение нет, потому что спецификация "
         "этапа требует только границ массива и конца non-void метода. Регистрового "
         "распределения и оптимизаций нет — это прямо разрешено. CFG кодогенератором не "
         "используется. И отдельно: каталог первого этапа — черновой, его CLI отличается от "
         "спецификации; актуальная реализация этапа 1 живёт в каталогах этапов 2 и 3.")

# ----------------------------------------------------------------------------
# 16. Итоги
# ----------------------------------------------------------------------------
s = new_slide(NAVY)
box(s, 0, 0, 0.16, H, fill=ACCENT)
box(s, 0, 0, W, 0.06, fill=TEAL)
text(s, 1.0, 0.95, 9.0, 0.35, "ИТОГИ", size=12, color=RGBColor(0x7F, 0xC8, 0xFF), bold=True)
text(s, 1.0, 1.35, 10.8, 0.9, "Полный конвейер Decaf → x86-64 работает", size=36, color=WHITE,
     bold=True)
bar = box(s, 1.0, 2.35, 1.6, 0.06, fill=AMBER)
bar.line.fill.background()

items = [
    ("Три этапа собраны в один компилятор: ", "сканер → парсер → IR и семантика → CFG → "
     "ассемблер x86-64."),
    ("Проверено: ", "18/18 и 33/33 теста, ASan/UBSan, сквозной запуск, 102 диагностики с "
     "точными позициями."),
    ("Документация: ", "README, отчёты по этапам 2 и 3, проектный документ по структуре "
     "задания."),
    ("Дальше: ", "этапы 4–5 — анализ потока данных и оптимизация; CFG для них уже построен."),
]
y = 2.85
for lead, rest in items:
    text(s, 1.0, y, 0.3, 0.4, "—", size=16, color=AMBER, bold=True)
    tb = text(s, 1.42, y, 10.4, 0.75, [[(lead, True), (rest, False)]], size=15,
              color=RGBColor(0xC9, 0xD6, 0xE4), line_spacing=1.1)
    y += 0.82

text(s, 1.0, 6.35, 6.0, 0.5, "Спасибо! Готов ответить на вопросы.", size=18, color=WHITE,
     bold=True)
footer(s, dark=True)
notes(s, "Резюме: получился полный компилятор, который превращает программу на Decaf в "
         "ассемблер x86-64, собирает его gcc и запускает. Все тесты проходят, в том числе "
         "под санитайзерами, документация есть. Дальнейшие этапы — анализ потока данных и "
         "оптимизация — лягут на уже построенный CFG. Спасибо, готов ответить на вопросы.")

# ----------------------------------------------------------------------------
prs.save(r"C:\Users\TheChosenOne\Desktop\mikro\Защита_компилятора_Decaf.pptx")
print("saved, slides:", len(prs.slides))
