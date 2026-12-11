#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Packs the long texts (the modules' and the pages' words, HELP) with a table of their commonest words, to save flash.
# Each string marked TX("...") in the sources is rewritten in place: a word from the table becomes one byte, 128 + its
# number; oss_ui.c's reader (tx_get) puts the words back as the text is drawn. The screens look the same.
#   python3 tools/pack_text.py DIR [DIR...]      (in place: a copy of src/ and recess/, as the build and the host test do)
# The table goes to the first DIR's oss_txw.inc. In the sources as written (not packed) TX() is nothing and the table
# is empty, so they build and run as they are.
import re
import sys
from collections import Counter
from pathlib import Path

NTOK = 128                      # bytes 128-255 (the screens' letters are 32-95)
TXRE = re.compile(r'TX\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\)')
LITRE = re.compile(r'"((?:[^"\\]|\\.)*)"')


def unescape(s):
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c == '\\':
            n = s[i + 1]
            if n in '"\\\'?':
                out.append(n); i += 2
            elif n == 'n':
                out.append('\n'); i += 2
            elif n in '01234567':
                j = i + 1
                while j < len(s) and j < i + 4 and s[j] in '01234567':
                    j += 1
                out.append(chr(int(s[i + 1:j], 8))); i = j
            else:
                raise SystemExit(f"pack_text: an escape it does not know: \\{n}")
        else:
            out.append(c); i += 1
    return ''.join(out)


def escape(s):
    out = []
    for ch in s:
        o = ord(ch)
        if ch in '"\\':
            out.append('\\' + ch)
        elif o >= 128 or o < 32:
            out.append('\\%03o' % o)
        else:
            out.append(ch)
    return ''.join(out)


def literal(s, width=110):
    """the packed text as C string literals, a line each so long"""
    e = escape(s)
    parts, cur = [], ''
    i = 0
    while i < len(e):
        k = 4 if e[i] == '\\' and e[i + 1] in '01234567' else 2 if e[i] == '\\' else 1
        if len(cur) + k > width:
            parts.append(cur); cur = ''
        cur += e[i:i + k]; i += k
    parts.append(cur)
    return '"' + '"\n    "'.join(parts) + '"'


def is_word(c):
    return c.isalnum() or c == "'"


def candidates(texts):
    """word n-grams (1-4 words, with the space after them or not) and how often they come"""
    cnt = Counter()
    for t in texts:
        n = len(t)
        i = 0
        while i < n:
            if is_word(t[i]) and (i == 0 or not is_word(t[i - 1])) and ord(t[i]) < 128:
                j, words = i, 0
                while j < n and words < 4:
                    while j < n and is_word(t[j]) and ord(t[j]) < 128:
                        j += 1
                    words += 1
                    if j - i >= 2:
                        cnt[t[i:j]] += 1
                        if j < n and t[j] == ' ':
                            cnt[t[i:j + 1]] += 1
                    if j < n and t[j] == ' ' and j + 1 < n and is_word(t[j + 1]) and ord(t[j + 1]) < 128:
                        j += 1
                    else:
                        break
            i += 1
    return cnt


def build_table(texts):
    words = []
    texts = list(texts)
    for tok in range(NTOK):
        cnt = candidates(texts)
        best, gain = None, 0
        scored = sorted(cnt.items(), key=lambda kv: -(kv[1] * (len(kv[0]) - 1)))[:200]
        for w, _ in scored:
            c = sum(t.count(w) for t in texts)
            g = c * (len(w) - 1) - (len(w) + 1 + 2)
            if g > gain:
                best, gain = w, g
        if not best:
            break
        ch = chr(128 + tok)
        texts = [t.replace(best, ch) for t in texts]
        words.append(best)
    return words


def pack(t, words):
    for i, w in enumerate(words):
        t = t.replace(w, chr(128 + i))
    return t


def main():
    dirs = [Path(d) for d in sys.argv[1:]]
    if not dirs:
        raise SystemExit(__doc__)
    files = [f for d in dirs for f in sorted(d.glob('*')) if f.suffix in ('.c', '.h', '.inc') and f.name != 'oss_txw.inc']
    found = []
    for f in files:
        for m in TXRE.finditer(f.read_text()):
            found.append(''.join(unescape(x) for x in LITRE.findall(m.group(1))))
    if any(ord(ch) >= 128 for t in found for ch in t):
        raise SystemExit("pack_text: these sources are packed already")
    words = build_table(found)
    for t in found:                                     # (each reads back as written)
        assert ''.join(words[ord(ch) - 128] if ord(ch) >= 128 else ch for ch in pack(t, words)) == t, t
    before = sum(len(t) + 1 for t in found)
    after = sum(len(pack(t, words)) + 1 for t in found)
    table = sum(len(w) + 1 for w in words) + 2 * len(words)
    for f in files:
        s = f.read_text()
        s2 = TXRE.sub(lambda m: 'TX(' + literal(pack(''.join(unescape(x) for x in LITRE.findall(m.group(1))), words)) + ')', s)
        if s2 != s:
            f.write_text(s2)
    offs, at = [], 0
    for w in words:
        offs.append(at); at += len(w) + 1
    out = ["/* SPDX-License-Identifier: GPL-3.0-only */",
           "/* Generated by tools/pack_text.py: the packed texts' words (byte 128 + n: TXW + TXO[n]). Do not edit by hand. */",
           f"#define TX_N {len(words)}u",
           "static const char TXW[] =",
           "    " + "\n    ".join(literal(w + '\0', 200) for w in words) + ";",
           f"static const uint16_t TXO[{len(words)}] = {{" + ", ".join(str(o) for o in offs) + "};", ""]
    (dirs[0] / 'oss_txw.inc').write_text("\n".join(out))
    print(f"pack_text: {len(found)} texts, {before} bytes -> {after}, the table {table}: {before - after - table} saved")


if __name__ == '__main__':
    main()
