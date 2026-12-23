"""Scanner tests: token table, literals, comments, error recovery."""

import sys
import os

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from decaf.lexer import scan


def events(src):
    return scan(src, 'test.decaf')


def tokens(src):
    return [(e.token.kind, e.token.text) for e in events(src)
            if e.kind == 'token']


def errors(src):
    return [e.message for e in events(src) if e.kind == 'error']


def lines(src):
    return [e.token.line for e in events(src) if e.kind == 'token']


def test_hello_world_table():
    assert tokens('print("Hello, World!");') == [
        ('IDENTIFIER', 'print'),
        ('(', '('),
        ('STRINGLITERAL', '"Hello, World!"'),
        (')', ')'),
        (';', ';'),
    ]


def test_keywords_have_no_type_identifiers_do():
    src = 'if IF intfortrue intx _under score1'
    assert tokens(src) == [
        ('if', 'if'), ('IDENTIFIER', 'IF'), ('IDENTIFIER', 'intfortrue'),
        ('IDENTIFIER', 'intx'), ('IDENTIFIER', '_under'), ('IDENTIFIER', 'score1'),
    ]


def test_boolean_literals_are_typed():
    assert tokens('true false TRUE') == [
        ('BOOLEANLITERAL', 'true'), ('BOOLEANLITERAL', 'false'),
        ('IDENTIFIER', 'TRUE'),
    ]


def test_int_literals_verbatim_not_interpreted():
    # value must be kept as written; huge numbers stay one token
    assert tokens('0 42 007 123456789123456789123 0x1F 0x0 0XFF') == [
        ('INTLITERAL', '0'), ('INTLITERAL', '42'), ('INTLITERAL', '007'),
        ('INTLITERAL', '123456789123456789123'),
        ('INTLITERAL', '0x1F'), ('INTLITERAL', '0x0'),
        ('INTLITERAL', '0'), ('IDENTIFIER', 'XFF'),  # 0X is not hex prefix
    ]


def test_long_literals():
    # lowercase 'l' is not a suffix: 0xAl is hex 0xA followed by identifier l
    assert tokens('5L 0xAl') == [
        ('LONGLITERAL', '5L'), ('INTLITERAL', '0xA'), ('IDENTIFIER', 'l'),
    ]
    assert tokens('0xABCL') == [('LONGLITERAL', '0xABCL')]


def test_casts_are_separate_tokens():
    assert tokens('int(x) long(y)') == [
        ('int', 'int'), ('(', '('), ('IDENTIFIER', 'x'), (')', ')'),
        ('long', 'long'), ('(', '('), ('IDENTIFIER', 'y'), (')', ')'),
    ]


def test_line_numbers():
    assert lines('a\nbb\n c') == [1, 2, 3]


def test_line_and_block_comments_filtered():
    src = 'a // line comment "not a string"\n/* block\n comment */ b /* c */ d'
    assert tokens(src) == [('IDENTIFIER', 'a'), ('IDENTIFIER', 'b'),
                           ('IDENTIFIER', 'd')]


def test_unterminated_block_comment():
    msgs = errors('a /* never closed')
    assert len(msgs) == 1 and 'unterminated block comment' in msgs[0]


def test_invalid_char_error_and_recovery():
    msgs = errors('a $ b')
    assert len(msgs) == 1
    assert 'invalid character' in msgs[0]
    assert tokens('a $ b') == [('IDENTIFIER', 'a'), ('IDENTIFIER', 'b')]


def test_0x_without_digits_is_error():
    msgs = errors('0x + 0xZ')
    assert len(msgs) == 2
    # recovery: scanning continues; stray Z becomes an identifier
    assert tokens('0x + 0xZ') == [('+', '+'), ('IDENTIFIER', 'Z')]


def test_string_literal_escapes_verbatim():
    src = r'"a\tb\n\"\\end"'
    assert tokens(src) == [('STRINGLITERAL', src)]


def test_char_literal_escapes_verbatim():
    src = r"'\n'"
    assert tokens(src) == [('CHARLITERAL', src)]
    assert tokens("'A'") == [('CHARLITERAL', "'A'")]


def test_invalid_escape_reported_but_literal_emitted():
    msgs = errors(r'"bad \q escape"')
    assert len(msgs) == 1 and 'invalid escape' in msgs[0]
    assert tokens(r'"bad \q escape"') == [('STRINGLITERAL', r'"bad \q escape"')]


def test_unterminated_string():
    msgs = errors('"starts and never ends')
    assert len(msgs) == 1 and 'unterminated string literal' in msgs[0]
    # newline breaks the literal; scanning continues on the next line
    msgs = errors('"newline\nafter"')
    assert len(msgs) == 2  # the stray closing quote starts another bad literal
    assert 'unterminated' in msgs[0] and msgs[1].startswith('test.decaf:2:')
    assert 'after' in [t for _, t in tokens('"newline\nafter"')]


def test_char_literal_must_hold_one_char():
    assert len(errors("''")) == 1
    assert len(errors("'ab'")) == 1
    assert len(errors("'a'")) == 0


def test_escaped_quote_does_not_close_char_literal():
    # '\'' — the quote inside is escaped, literal ends at the third quote
    msgs = errors(r"'\''")
    assert msgs == []
    assert tokens(r"'\''") == [('CHARLITERAL', r"'\''")]


def test_punct_longest_match():
    assert tokens('a <= b >= c == != && || ++ -- += -= *= /= %=') == [
        ('IDENTIFIER', 'a'), ('<=', '<='), ('IDENTIFIER', 'b'), ('>=', '>='),
        ('IDENTIFIER', 'c'), ('==', '=='), ('!=', '!='), ('&&', '&&'),
        ('||', '||'), ('++', '++'), ('--', '--'), ('+=', '+='),
        ('-=', '-='), ('*=', '*='), ('/=', '/='), ('%=', '%='),
    ]


def test_error_message_contains_file_line_col():
    msgs = errors('int a;\n@')
    assert msgs and msgs[0].startswith('test.decaf:2:1:')
