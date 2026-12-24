#!/usr/bin/env python3
"""Lints the Frontier test sources that feed the GC checks (M4-B1e hardening).

Two mistakes once made an Expansion reference print nothing useful and still
pass (docs/b1d-e7-design.md 18.4):
  - a Test_MgbaPrintf conversion the test runner does not have (%x, %u, ...):
    it prints nothing and every later field shifts. The runner knows only
    %% %c %C %d %p %q %s %S %U, each optionally with .* (test/test_runner.c);
  - PARAMETRIZE_LABEL inside a battle test: it is for function tests only, the
    battle then plays no turn ("TURN 1 incomplete").

  tools/frontier_test_lint.py FRONTIER_DIR [--all] [FILE ...]

Without FILE it reads FRONTIER_DIR/test/battle/gc_*.c (--all: every .c file
under test/). Exit 1 and one line per finding when something is wrong.
"""
import glob
import os
import re
import sys

ALLOWED = set('%cCdpqsSU')
BATTLE_TESTS = re.compile(r'\b(?:SINGLE|DOUBLE|MULTI|TWO_VS_ONE|ONE_VS_TWO|AI_SINGLE|AI_DOUBLE|AI_MULTI|AI_TWO_VS_ONE|'
                          r'AI_ONE_VS_TWO|WILD|BATTLE)_BATTLE_TEST\s*\(')


def strip_comments(text):
    """Blanks comments (keeping newlines and string literals) so that braces and
    names in them are not counted."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i))
            i = j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r'[^\n]', ' ', text[i:j]))
            i = j
        elif c in '"\'':
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def string_args(text, start):
    """The concatenated string literals that open the call whose '(' is at start."""
    i, parts = start + 1, []
    while True:
        while i < len(text) and text[i].isspace():
            i += 1
        if i >= len(text) or text[i] != '"':
            return ''.join(parts)
        j = i + 1
        while j < len(text) and text[j] != '"':
            j += 2 if text[j] == '\\' else 1
        parts.append(text[i + 1:j])
        i = j + 1


def bad_conversions(fmt):
    bad, i = [], 0
    while i < len(fmt):
        if fmt[i] != '%':
            i += 1
            continue
        j = i + 1
        if fmt.startswith('.*', j):
            j += 2
        conv = fmt[j] if j < len(fmt) else ''
        if conv not in ALLOWED:
            k = j
            while k < len(fmt) and (fmt[k].isdigit() or fmt[k] in '-+ #.lhzjt'):
                k += 1
            bad.append(fmt[i:k + 1])
            i = k + 1
        else:
            i = j + 1
    return bad


def body_end(text, open_brace):
    depth = 0
    for k in range(open_brace, len(text)):
        if text[k] == '{':
            depth += 1
        elif text[k] == '}':
            depth -= 1
            if depth == 0:
                return k
    return len(text)


def lint(path):
    raw = open(path, encoding='utf-8', errors='replace').read()
    text = strip_comments(raw)
    line_of = lambda pos: text.count('\n', 0, pos) + 1
    findings = []
    for m in re.finditer(r'\bTest_MgbaPrintf\s*\(', text):
        fmt = string_args(text, m.end() - 1)
        for b in bad_conversions(fmt):
            findings.append('%s:%d: Test_MgbaPrintf conversion %s is not one the test runner has '
                            '(%%%% %%c %%C %%d %%p %%q %%s %%S %%U)' % (path, line_of(m.start()), b))
    for m in BATTLE_TESTS.finditer(text):
        brace = text.find('{', m.end())
        if brace < 0:
            continue
        end = body_end(text, brace)
        for p in re.finditer(r'\bPARAMETRIZE_LABEL\b', text[brace:end]):
            findings.append('%s:%d: PARAMETRIZE_LABEL in a battle test (function tests only: the battle plays no '
                            'turn); use PARAMETRIZE' % (path, line_of(brace + p.start())))
    return findings


def main(argv):
    args = [a for a in argv[1:] if a != '--all']
    if not args:
        print(__doc__)
        return 2
    root, files = args[0], args[1:]
    if not files:
        pattern = '**/*.c' if '--all' in argv else 'battle/gc_*.c'
        files = sorted(glob.glob(os.path.join(root, 'test', pattern), recursive=True))
    if not files:
        print('FAIL: no test sources under %s' % root)
        return 1
    findings = [f for path in files for f in lint(path)]
    for f in findings:
        print(f)
    print('%s: %d files, %d findings' % ('FAIL' if findings else 'PASS', len(files), len(findings)))
    return 1 if findings else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
