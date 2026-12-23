"""Stage 3 end-to-end tests: Decaf program -> asm -> run in Docker.

Each case states the exact expected stdout and exit code. The whole batch
is compiled on the host and executed inside one gcc container, so the
tests need Docker; they skip (with a clear reason) when it is unavailable.
"""

import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import codegen_harness as h

pytestmark = pytest.mark.skipif(
    not h.docker_available(), reason='docker daemon is not available')

CASES = [
    ('hello', 'import printf;\nvoid main() { printf("Hello!\\n"); }\n',
     'Hello!\n', 0),

    ('arith', '''import printf;
void main() {
    int x;
    x = -5 * (3 % 2) + 10 / 3;
    printf("%d\\n", x);
}
''', '-2\n', 0),

    ('globals_arrays', '''import printf;
int a[5];
int g;
void init() {
    int i;
    for (i = 0; i < len(a); i += 1) { a[i] = i * i; }
}
void main() {
    init();
    g = a[1] + a[2] + a[3];
    printf("g=%d\\n", g);
}
''', 'g=14\n', 0),

    ('local_arrays_len', '''import printf;
void main() {
    int a[4];
    a[0] = 7;
    printf("%d %d\\n", len(a), a[0]);
}
''', '4 7\n', 0),

    ('control_flow', '''import printf;
void main() {
    int i;
    int s;
    s = 0;
    for (i = 1; i <= 10; i++) {
        if (i % 2 == 0) { continue; }
        if (i > 7) { break; }
        s += i;
    }
    while (s > 0) { s--; }
    printf("s=%d\\n", s);
}
''', 's=0\n', 0),

    ('logic_shortcircuit', '''import printf;
bool side() { return true; }
void main() {
    bool b;
    b = false && side();
    printf("%d\\n", b);
}
''', '0\n', 0),

    ('recursion', '''import printf;
int fact(int n) {
    if (n <= 1) { return 1; }
    return n * fact(n - 1);
}
void main() { printf("%d\\n", fact(10)); }
''', '3628800\n', 0),

    ('long_values', '''import printf;
void main() {
    long big;
    big = 9223372036854775807L / 2L;
    printf("%ld\\n", big);
}
''', '4611686018427387903\n', 0),

    ('many_args', '''import printf;
int sum8(int a, int b, int c, int d, int e, int f, int g, int h) {
    return a + b + c + d + e + f + g + h;
}
void main() { printf("%d\\n", sum8(1, 2, 3, 4, 5, 6, 7, 8)); }
''', '36\n', 0),

    ('casts_bool_eq', '''import printf;
void main() {
    bool b;
    b = 5 == 5;
    printf("%d %d\\n", b, long(3) == 3L);
}
''', '1 1\n', 0),

    ('fall_off_check', '''int f() { }
void main() { f(); }
''', 'runtime error: control reached the end of a '
     'value-returning method\n', 1),

    ('char_literals', '''import printf;
void main() { printf("%c%c\\n", 68, 101); }
''', 'De\n', 0),
]


@pytest.fixture(scope='session')
def batch_results():
    return h.run_batch(CASES)


@pytest.mark.parametrize('name,src,expected_out,expected_rc', CASES, ids=[
    c[0] for c in CASES])
def test_program_runs(batch_results, name, src, expected_out, expected_rc):
    r = next(r for r in batch_results if r['name'] == name)
    assert r['ok'], f"{name}: {r['info']}"
