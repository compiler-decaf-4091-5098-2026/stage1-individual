"""Scanner for the Decaf language.

Token kinds for typed tokens: IDENTIFIER, INTLITERAL, LONGLITERAL,
CHARLITERAL, STRINGLITERAL, BOOLEANLITERAL. Keywords and punctuation
tokens carry their literal text as the kind (they are printed without
a type, per the assignment).

Integers are NOT interpreted: the token keeps the source string
(decimal or hex) verbatim, range checks are deferred to semantic
analysis (see the assignment appendix).
"""

KEYWORDS = frozenset((
    'break', 'continue', 'else', 'for', 'if', 'import',
    'int', 'long', 'bool', 'void', 'len', 'return', 'while',
))

# true/false are keywords, but scan prints them as typed literals
_BOOL_LITERALS = frozenset(('true', 'false'))

_HEX = frozenset('0123456789abcdefABCDEF')
_DIGIT = frozenset('0123456789')
_ESCAPES = frozenset('"\'\\tnrf')


def _is_alpha(c):
    return c == '_' or 'a' <= c <= 'z' or 'A' <= c <= 'Z'

PUNCT = frozenset((
    '(', ')', '[', ']', '{', '}', ';', ',',
    '=', '+=', '-=', '*=', '/=', '%=', '++', '--',
    '+', '-', '*', '/', '%',
    '<', '>', '<=', '>=', '==', '!=', '&&', '||', '!',
))


class Token:
    __slots__ = ('kind', 'text', 'line', 'col')

    def __init__(self, kind, text, line, col):
        self.kind = kind
        self.text = text
        self.line = line
        self.col = col

    def __repr__(self):
        return f'Token({self.kind!r}, {self.text!r}, {self.line}, {self.col})'


class LexEvent:
    """Either a token or an error, in source order.

    kind: 'token' or 'error'; for errors `text` holds the message.
    """

    __slots__ = ('kind', 'token', 'message', 'line', 'col')

    def __init__(self, kind, token=None, message=None, line=0, col=0):
        self.kind = kind
        self.token = token
        self.message = message
        self.line = line
        self.col = col


def scan(src, filename='<input>'):
    """Lex `src` into a list of LexEvents in source order."""
    events = []
    n = len(src)
    i = 0
    line = 1
    col = 1

    def error(msg, ln, cl):
        events.append(LexEvent('error', message=f'{filename}:{ln}:{cl}: error: {msg}',
                               line=ln, col=cl))

    def emit(kind, text, ln, cl):
        events.append(LexEvent('token', token=Token(kind, text, ln, cl)))

    def is_char(c):
        """Printable ASCII 32..126."""
        return 32 <= ord(c) <= 126

    while i < n:
        c = src[i]
        if c == '\n':
            i += 1
            line += 1
            col = 1
            continue
        if c in ' \t\r\f\v':
            i += 1
            col += 1
            continue
        if c == '/' and i + 1 < n and src[i + 1] == '/':
            while i < n and src[i] != '\n':
                i += 1
            continue  # col reset by the newline branch
        if c == '/' and i + 1 < n and src[i + 1] == '*':
            ln, cl = line, col
            i += 2
            col += 2
            closed = False
            while i < n:
                if src[i] == '*' and i + 1 < n and src[i + 1] == '/':
                    i += 2
                    col += 2
                    closed = True
                    break
                if src[i] == '\n':
                    i += 1
                    line += 1
                    col = 1
                else:
                    i += 1
                    col += 1
            if not closed:
                error('unterminated block comment', ln, cl)
            continue

        start_line, start_col = line, col

        if _is_alpha(c):
            j = i
            while j < n and (_is_alpha(src[j]) or src[j] in _DIGIT):
                j += 1
            text = src[i:j]
            if text in _BOOL_LITERALS:
                kind = 'BOOLEANLITERAL'
            elif text in KEYWORDS:
                kind = text
            else:
                kind = 'IDENTIFIER'
            emit(kind, text, start_line, start_col)
            col += j - i
            i = j
            continue

        if c in _DIGIT:
            j = i
            if c == '0' and i + 1 < n and src[i + 1] == 'x':
                if i + 2 < n and src[i + 2] in _HEX:
                    j = i + 2
                    while j < n and src[j] in _HEX:
                        j += 1
                    ln, cl = line, col
                    # long suffix
                    if j < n and src[j] == 'L':
                        j += 1
                        kind = 'LONGLITERAL'
                    else:
                        kind = 'INTLITERAL'
                    emit(kind, src[i:j], ln, cl)
                    col += j - i
                    i = j
                else:
                    error('invalid hexadecimal literal: 0x must be followed '
                          'by at least one hex digit', line, col)
                    i += 2
                    col += 2
                continue
            while j < n and src[j] in _DIGIT:
                j += 1
            if j < n and src[j] == 'L':
                j += 1
                kind = 'LONGLITERAL'
            else:
                kind = 'INTLITERAL'
            emit(kind, src[i:j], start_line, start_col)
            col += j - i
            i = j
            continue

        if c == '"':
            j, text, msg = _scan_literal(src, n, i, quote='"')
            _finish_literal(events, error, emit, j, text, msg, i, n,
                            start_line, start_col, 'STRINGLITERAL',
                            'unterminated string literal',
                            src)
            i = j
            col += j - i
            continue

        if c == "'":
            j, text, msg = _scan_literal(src, n, i, quote="'")
            _finish_literal(events, error, emit, j, text, msg, i, n,
                            start_line, start_col, 'CHARLITERAL',
                            'unterminated char literal',
                            src)
            i = j
            col += j - i
            continue

        # punctuation, longest match first
        two = src[i:i + 2]
        if two in PUNCT:
            emit(two, two, start_line, start_col)
            i += 2
            col += 2
            continue
        if c in PUNCT:
            emit(c, c, start_line, start_col)
            i += 1
            col += 1
            continue

        error(f'invalid character {c!r}', start_line, start_col)
        i += 1
        col += 1

    return events


def _scan_literal(src, n, i, quote):
    """Scan a char/string literal starting at the opening quote `src[i]`.

    Returns (index_after, raw_text, error_message_or_None). On an
    unterminated literal the text covers everything up to the stop point.
    """
    j = i + 1
    while j < n:
        c = src[j]
        if c == quote:
            return j + 1, src[i:j + 1], None
        if c == '\\':
            if j + 1 >= n:
                break
            if src[j + 1] not in _ESCAPES:
                # invalid escape: reported by caller, keep scanning
                j += 2
                continue
            j += 2
            continue
        if not (32 <= ord(c) <= 126):
            break  # newline/control char -> unterminated
        j += 1
    return j, src[i:j], 'unterminated literal'


def _finish_literal(events, error, emit, j, text, msg, i, n, ln, cl, kind,
                    unterminated_msg, src):
    if msg is None:
        bad = _bad_escape(text)
        if bad is not None:
            error(f"invalid escape sequence \\{bad} in literal", ln, cl)
        if kind == 'CHARLITERAL' and not _valid_char_body(text):
            error('invalid char literal: expected exactly one char', ln, cl)
        emit(kind, text, ln, cl)
        return
    # unterminated: report, emit what was scanned so the parser can recover
    error(unterminated_msg, ln, cl)
    emit(kind, text, ln, cl)


def _valid_char_body(text):
    """`'c'` where c is one plain char, or `'\\e'` with a known escape."""
    if len(text) == 3 and text[1] != '\\' and text[1] not in "'":
        return True
    return len(text) == 4 and text[1] == '\\' and text[2] in _ESCAPES


def _bad_escape(text):
    """Return the first invalid escape char inside literal `text`, or None."""
    k = 1  # skip opening quote
    end = len(text) - 1
    while k < end:
        if text[k] == '\\':
            if k + 1 >= end or text[k + 1] not in _ESCAPES:
                return text[k + 1] if k + 1 < end else '\\'
            k += 2
            continue
        k += 1
    return None
