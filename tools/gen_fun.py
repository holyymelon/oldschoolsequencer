#!/usr/bin/env python3
# The fifth lot's tables (src/oss_fun.inc): DIGITS' constants and TUNES' melodies.
# Every tune here was published before 1929 (folk, chant, or composers long gone): public domain.
# A tune: its name, its tonic (as written here), its mode, its notes as NAME:16ths (R: a rest).
from math import isqrt
import os, re

N_DIG = 1000
def pi_digits(n):
    scale = 10 ** (n + 10)
    def arctan_inv(x):
        total = term = scale // x; x2 = x * x; k = 1; sign = -1
        while term:
            term //= x2; total += sign * (term // (2 * k + 1)); sign = -sign; k += 1
        return total
    return str(16 * arctan_inv(5) - 4 * arctan_inv(239))[:n]
def e_digits(n):
    scale = 10 ** (n + 10); total = 0; term = scale; k = 0
    while term: total += term; k += 1; term //= k
    return str(total)[:n]
def root_digits(m, n): return str(isqrt(m * 10 ** (2 * (n + 5))))[:n]
def phi_digits(n): return str((10 ** (n + 5) + isqrt(5 * 10 ** (2 * (n + 5)))) // 2)[:n]
DIG = [pi_digits(N_DIG), e_digits(N_DIG), phi_digits(N_DIG), root_digits(2, N_DIG), root_digits(3, N_DIG)]
assert DIG[0].startswith("31415926535") and DIG[1].startswith("2718281828") and DIG[2].startswith("161803398")
assert DIG[3].startswith("1414213562") and DIG[4].startswith("1732050807")

MODES = {"MAJOR": [0, 2, 4, 5, 7, 9, 11], "MINOR": [0, 2, 3, 5, 7, 8, 10], "DORIAN": [0, 2, 3, 5, 7, 9, 10]}
TUNES = [
 ("ODE TO JOY", "C4", "MAJOR", "E4:4 E4:4 F4:4 G4:4 G4:4 F4:4 E4:4 D4:4 C4:4 C4:4 D4:4 E4:4 E4:6 D4:2 D4:8 "
  "E4:4 E4:4 F4:4 G4:4 G4:4 F4:4 E4:4 D4:4 C4:4 C4:4 D4:4 E4:4 D4:6 C4:2 C4:8"),
 ("FRERE JACQUES", "C4", "MAJOR", "C4:4 D4:4 E4:4 C4:4 C4:4 D4:4 E4:4 C4:4 E4:4 F4:4 G4:8 E4:4 F4:4 G4:8 "
  "G4:2 A4:2 G4:2 F4:2 E4:4 C4:4 G4:2 A4:2 G4:2 F4:2 E4:4 C4:4 C4:4 G3:4 C4:8 C4:4 G3:4 C4:8"),
 ("GREENSLEEVES", "A3", "MINOR", "C5:8 D5:4 E5:6 F5:2 E5:4 D5:8 B4:4 G4:6 A4:2 B4:4 C5:8 A4:4 A4:6 G#4:2 A4:4 B4:8 G#4:4 E4:8 A4:4"),
 ("TWINKLE", "C4", "MAJOR", "C4:4 C4:4 G4:4 G4:4 A4:4 A4:4 G4:8 F4:4 F4:4 E4:4 E4:4 D4:4 D4:4 C4:8 "
  "G4:4 G4:4 F4:4 F4:4 E4:4 E4:4 D4:8 G4:4 G4:4 F4:4 F4:4 E4:4 E4:4 D4:8"),
 ("KOROBEINIKI", "A3", "MINOR", "E5:4 B4:2 C5:2 D5:4 C5:2 B4:2 A4:4 A4:2 C5:2 E5:4 D5:2 C5:2 B4:6 C5:2 D5:4 E5:4 C5:4 A4:4 A4:8 "
  "R:2 D5:4 F5:2 A5:4 G5:2 F5:2 E5:6 C5:2 E5:4 D5:2 C5:2 B4:4 B4:2 C5:2 D5:4 E5:4 C5:4 A4:4 A4:4 R:4"),
 ("MOUNTAIN KING", "B3", "MINOR", "B3:2 C#4:2 D4:2 E4:2 F#4:2 D4:2 F#4:4 E#4:2 C#4:2 E#4:4 E4:2 C4:2 E4:4 "
  "B3:2 C#4:2 D4:2 E4:2 F#4:2 D4:2 F#4:2 B4:2 A4:2 F#4:2 D4:2 F#4:2 A4:8"),
 ("FUR ELISE", "A3", "MINOR", "E5:1 D#5:1 E5:1 B4:1 D5:1 C5:1 A4:2 R:1 C4:1 E4:1 A4:1 B4:2 R:1 E4:1 G#4:1 B4:1 C5:2 R:1 E4:1 E5:1 D#5:1 "
  "E5:1 D#5:1 E5:1 B4:1 D5:1 C5:1 A4:2 R:1 C4:1 E4:1 A4:1 B4:2 R:1 E4:1 C5:1 B4:1 A4:4 E5:1 D#5:1"),
 ("GYMNOPEDIE", "D4", "MAJOR", "R:4 F#5:4 A5:4 G5:4 F#5:4 C#5:4 B4:4 C#5:4 D5:4 A4:12 F#4:12 "
  "R:4 F#5:4 A5:4 G5:4 F#5:4 C#5:4 B4:4 C#5:4 D5:4 A4:12 C#5:12"),
 ("CANON", "D4", "MAJOR", "F#5:8 E5:8 D5:8 C#5:8 B4:8 A4:8 B4:8 C#5:8 D5:4 C#5:4 B4:4 A4:4 G4:4 F#4:4 G4:4 E4:4 "
  "D4:2 F#4:2 A4:2 G4:2 F#4:2 D4:2 F#4:2 E4:2 D4:2 B3:2 D4:2 A4:2 G4:2 B4:2 A4:2 G4:2"),
 ("ENTERTAINER", "C4", "MAJOR", "E4:1 C5:2 E4:1 C5:2 E4:1 C5:1 C5:4 R:2 C5:1 D5:1 D#5:1 E5:1 C5:1 D5:1 E5:2 B4:1 D5:1 C5:6 D4:1 D#4:1 "
  "E4:1 C5:2 E4:1 C5:2 E4:1 C5:1 C5:4 R:2 A4:1 G4:1 F#4:1 A4:1 C5:1 E5:2 D5:1 C5:1 A4:1 D5:6 D4:1 D#4:1"),
 ("SCARBOROUGH", "D4", "DORIAN", "D4:8 D4:4 A4:8 A4:4 E4:6 F4:2 E4:4 D4:12 R:4 A4:4 C5:4 D5:8 C5:4 A4:4 B4:4 G4:4 A4:12"),
 ("DIES IRAE", "D4", "MINOR", "F4:4 E4:4 F4:4 D4:4 E4:4 C4:4 D4:4 D4:4 F4:4 F4:4 G4:4 F4:4 E4:4 D4:4 C4:4 E4:4 F4:4 E4:4 D4:8"),
 ("SAKURA", "A3", "MINOR", "A4:4 A4:4 B4:8 A4:4 A4:4 B4:8 A4:4 B4:4 C5:4 B4:4 A4:4 B4:2 A4:2 F4:8 "
  "E4:4 C4:4 E4:4 F4:4 E4:4 E4:2 C4:2 B3:8 A4:4 B4:4 C5:4 B4:4 A4:4 B4:2 A4:2 F4:8"),
 ("DRUNKEN SAILOR", "D4", "DORIAN", "A4:2 A4:2 A4:2 A4:2 A4:2 D4:2 F4:2 A4:2 G4:2 G4:2 G4:2 G4:2 G4:2 C4:2 E4:2 G4:2 "
  "A4:2 A4:2 A4:2 A4:2 A4:2 B4:2 C5:2 D5:2 C5:2 A4:2 G4:2 E4:2 D4:4 D4:4"),
 ("AMAZING GRACE", "G3", "MAJOR", "G4:8 B4:2 G4:2 B4:8 A4:4 G4:8 E4:4 D4:8 D4:4 G4:8 B4:2 G4:2 B4:8 A4:2 B4:2 D5:12 R:8 D4:4"),
 ("AULD LANG SYNE", "F3", "MAJOR", "F4:6 F4:2 F4:4 A4:4 G4:6 F4:2 G4:4 A4:2 G4:2 F4:6 F4:2 A4:4 C5:4 D5:12 D5:4 "
  "C5:6 A4:2 A4:4 F4:4 G4:6 F4:2 G4:4 A4:2 G4:2 F4:6 D4:2 D4:4 C4:4 F4:12 C4:4"),
 ("LONDON BRIDGE", "C4", "MAJOR", "G4:3 A4:1 G4:2 F4:2 E4:2 F4:2 G4:4 D4:2 E4:2 F4:4 E4:2 F4:2 G4:4 "
  "G4:3 A4:1 G4:2 F4:2 E4:2 F4:2 G4:4 D4:4 G4:4 E4:2 C4:6"),
 ("MARY'S LAMB", "C4", "MAJOR", "E4:3 D4:1 C4:2 D4:2 E4:2 E4:2 E4:4 D4:2 D4:2 D4:4 E4:2 G4:2 G4:4 "
  "E4:3 D4:1 C4:2 D4:2 E4:2 E4:2 E4:2 E4:2 D4:2 D4:2 E4:2 D4:2 C4:8"),
 ("LA CUCARACHA", "F3", "MAJOR", "C4:1 C4:1 C4:1 F4:3 A4:2 R:8 C4:1 C4:1 C4:1 F4:3 A4:2 R:8 F4:2 F4:1 E4:1 E4:1 D4:1 D4:1 C4:9"),
 ("LULLABY", "C4", "MAJOR", "E4:2 E4:2 G4:6 E4:2 E4:4 G4:8 E4:2 G4:2 C5:4 B4:6 A4:2 A4:4 G4:4 D4:2 E4:2 F4:4 D4:4 D4:2 E4:2 "
  "F4:8 D4:2 F4:2 B4:2 A4:2 G4:4 B4:4 C5:8"),
 ("JINGLE BELLS", "C4", "MAJOR", "E4:4 E4:4 E4:8 E4:4 E4:4 E4:8 E4:4 G4:4 C4:6 D4:2 E4:16 F4:4 F4:4 F4:6 F4:2 F4:4 E4:4 E4:4 E4:2 E4:2 "
  "E4:4 D4:4 D4:4 E4:4 D4:8 G4:8"),
 ("MORNING", "C4", "MAJOR", "G4:2 E4:2 D4:2 C4:2 D4:2 E4:2 G4:2 E4:2 D4:2 C4:2 D4:2 E4:2 D4:2 E4:2 G4:2 E4:2 G4:2 A4:2 "
  "E4:2 A4:2 G4:2 E4:2 D4:2 C4:6 R:12"),
 ("SWAN LAKE", "B3", "MINOR", "F#4:16 B3:4 C#4:4 D4:4 E4:4 F#4:12 D4:4 F#4:12 D4:4 F#4:12 B3:4 D4:4 B3:4 G3:4 D4:4 B3:16 R:16"),
 ("YANKEE DOODLE", "C4", "MAJOR", "C4:2 C4:2 D4:2 E4:2 C4:2 E4:2 D4:2 G3:2 C4:2 C4:2 D4:2 E4:2 C4:4 B3:4 "
  "C4:2 C4:2 D4:2 E4:2 F4:2 E4:2 D4:2 C4:2 B3:2 G3:2 A3:2 B3:2 C4:4 C4:4"),
 ("CAN-CAN", "D4", "MAJOR", "D4:8 D4:2 E4:2 G4:2 F#4:2 E4:4 A4:4 A4:2 B4:2 F#4:2 G4:2 E4:4 E4:4 E4:2 G4:2 F#4:2 E4:2 "
  "D4:2 D5:2 C#5:2 B4:2 A4:2 G4:2 F#4:2 E4:2 D4:8 D4:2 E4:2 G4:2 F#4:2 E4:4 A4:4 A4:2 B4:2 F#4:2 G4:2 "
  "E4:4 E4:4 E4:2 G4:2 F#4:2 E4:2 D4:2 A4:2 F#4:2 E4:2 D4:8"),
 ("WILLIAM TELL", "A3", "MAJOR", "E4:1 E4:1 E4:2 E4:1 E4:1 E4:2 E4:1 E4:1 A4:2 B4:2 C#5:2 E4:1 E4:1 E4:2 E4:1 E4:1 E4:2 E4:1 E4:1 B4:2 G#4:2 E4:2 "
  "E4:1 E4:1 E4:2 E4:1 E4:1 E4:2 E4:1 E4:1 A4:2 B4:2 C#5:2 A4:2 C#5:2 B4:2 G#4:2 A4:4 R:4"),
 ("TOREADOR", "F3", "MAJOR", "C5:6 D5:2 C5:4 A4:4 A4:4 A4:2 G4:2 A4:2 Bb4:2 A4:4 Bb4:6 G4:2 C5:4 A4:4 F4:4 D4:2 G4:2 C4:8"),
 ("HABANERA", "D4", "MINOR", "D5:6 C#5:2 C5:4 B4:4 Bb4:6 A4:2 Ab4:4 G4:4 F4:4 G4:2 F4:2 E4:4 F4:4 G4:2 F4:2 E4:4 D4:8"),
 ("BUMBLEBEE", "A3", "MINOR", "E5:1 D#5:1 D5:1 C#5:1 D5:1 C#5:1 C5:1 B4:1 C5:1 C#5:1 D5:1 D#5:1 E5:1 D#5:1 D5:1 C#5:1 "
  "D5:1 C#5:1 C5:1 B4:1 C5:1 C#5:1 D5:1 D#5:1 E5:1 D#5:1 D5:1 C#5:1 D5:1 C#5:1 C5:1 B4:1 "
  "A4:1 G#4:1 G4:1 F#4:1 G4:1 F#4:1 F4:1 E4:1 F4:1 F#4:1 G4:1 G#4:1 A4:1 G#4:1 G4:1 F#4:1 "
  "G4:1 F#4:1 F4:1 E4:1 F4:1 F#4:1 G4:1 G#4:1 A4:1 B4:1 C5:1 D5:1 E5:1 R:3"),
 ("TURKISH MARCH", "A3", "MINOR", "B4:1 A4:1 G#4:1 A4:1 C5:4 D5:1 C5:1 B4:1 C5:1 E5:4 F5:1 E5:1 D#5:1 E5:1 B5:1 A5:1 G#5:1 A5:1 "
  "B5:1 A5:1 G#5:1 A5:1 C6:4 A5:2 C6:2 B5:2 A5:2 G#5:2 A5:2 B5:2 A5:2 G#5:2 A5:2 B5:2 A5:2 G#5:2 F#5:2 E5:4"),
 ("MINUET IN G", "G3", "MAJOR", "D5:4 G4:2 A4:2 B4:2 C5:2 D5:4 G4:4 G4:4 E5:4 C5:2 D5:2 E5:2 F#5:2 G5:4 G4:4 G4:4 "
  "C5:4 D5:2 C5:2 B4:2 A4:2 B4:4 C5:2 B4:2 A4:2 G4:2 F#4:4 G4:2 A4:2 B4:2 G4:2 A4:12"),
 ("FUNERAL MARCH", "D4", "MINOR", "D4:4 D4:3 D4:1 D4:8 F4:3 E4:1 E4:3 D4:1 D4:3 C#4:1 D4:4 D4:4 D4:3 D4:1 D4:8 F4:3 E4:1 E4:3 D4:1 D4:3 C#4:1 D4:4"),
 ("BLUE DANUBE", "D4", "MAJOR", "D4:4 D4:4 F#4:4 A4:4 A4:8 R:4 A5:4 A5:4 R:4 F#5:4 F#5:4 D4:4 D4:4 F#4:4 A4:4 A4:8 R:4 B5:4 B5:4 R:4 G5:4 G5:4"),
 ("TOCCATA", "D4", "MINOR", "A5:1 G5:1 A5:14 G5:1 F5:1 E5:1 D5:1 C#5:4 D5:8 R:16 A4:1 G4:1 A4:14 E4:2 F4:2 C#4:4 D4:8 R:16"),
 ("SUGAR PLUM", "E4", "MINOR", "G4:2 E4:2 G4:2 F#4:2 D#4:4 E4:4 D4:2 D4:2 D4:2 C#4:2 C4:2 C4:2 C4:2 B3:2 "
  "G4:2 E4:2 G4:2 F#4:2 D#4:4 E4:4 A4:2 G4:2 F#4:2 E4:2 D#4:4 E4:4"),
 ("SPRING", "E4", "MAJOR", "E4:4 G#4:4 G#4:4 G#4:4 F#4:2 E4:2 B4:12 B4:2 A4:2 G#4:4 G#4:4 G#4:4 F#4:2 E4:2 B4:12 B4:2 A4:2 "
  "G#4:4 A4:2 B4:2 A4:4 G#4:4 F#4:16 R:12"),
]
NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
def midi(n):
    m = re.fullmatch(r"([A-G])([#b]?)(-?\d)", n)
    assert m, n
    v = NAMES[m.group(1)] + (1 if m.group(2) == "#" else -1 if m.group(2) == "b" else 0)
    return 12 * (int(m.group(3)) + 1) + v
data, at, names, modes, tonics = [], [], [], [], []
for name, tonic, mode, notes in TUNES:
    sc = MODES[mode]; t0 = midi(tonic); total = 0
    at.append(len(data) // 2); names.append(name); modes.append(list(MODES).index(mode))
    for tok in notes.split():
        n, d = tok.split(":"); d = int(d); total += d
        assert 1 <= d <= 16, tok
        if n == "R": data += [0xFF, d]; continue
        s = midi(n) - t0; o, pc = divmod(s, 12)
        if pc in sc: deg, alt = sc.index(pc), 0
        else: deg, alt = max(i for i, x in enumerate(sc) if x < pc), 1   # (between two: the one under it, raised)
        deg += 7 * o
        assert -14 <= deg <= 24, (name, tok, deg)
        data += [(deg + 32) & 63 | (alt + 1) << 6, d]
    assert total <= 128, (name, total)
at.append(len(data) // 2)
assert len(TUNES) == 36

out = ["/* SPDX-License-Identifier: GPL-3.0-only */",
       "/* generated by tools/gen_fun.py: DIGITS' constants, TUNES' melodies (each published before 1929). Don't edit. */",
       "static const uint8_t DIGIT[5][%d] = {   /* PI, E, GOLDEN, ROOT 2, ROOT 3: two digits a byte, the first low */" % (N_DIG // 2)]
for dg in DIG:
    b = [int(dg[i]) | int(dg[i + 1]) << 4 for i in range(0, N_DIG, 2)]
    out.append("    {" + ", ".join(str(x) for x in b) + "},")
out.append("};")
out.append("const char *const TUNE_NAME[NTUNE] = {" + ", ".join('"%s"' % n for n in names) + "};")
out.append("static const uint8_t TUNE_MODE[NTUNE] = {" + ", ".join(str(m) for m in modes) + "};   /* 0 major, 1 minor, 2 dorian */")
out.append("static const uint16_t TUNE_AT[NTUNE + 1] = {" + ", ".join(str(a) for a in at) + "};")
out.append("static const uint8_t TUNE[%d][2] = {   /* each note: its degree + 32 (6 bits; 0xFF a rest), raised (bit 7: +1, 0 as is), its 16ths */" % (len(data) // 2))
row = []
for i in range(0, len(data), 2): row.append("{%d, %d}" % (data[i], data[i + 1]))
for i in range(0, len(row), 12): out.append("    " + ", ".join(row[i:i + 12]) + ",")
out.append("};")
here = os.path.dirname(os.path.abspath(__file__))
open(os.path.join(here, "..", "src", "oss_fun.inc"), "w").write("\n".join(out) + "\n")
print("tunes", len(TUNES), "notes", len(data) // 2)
