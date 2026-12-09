#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""BREAKS' patterns (src/oss_breaks.inc): 60 drum patterns, after the breaks and styles they're named for.

Each part (KICK, SNARE, HAT, OPEN: an open hat or a ride or cymbal, PERC) is 16 steps, or 32 as two bars
"bar 1|bar 2" (one bar is played twice): X an accent, x a hit, o a ghost, . nothing. In C: 2 bits a step (0 none,
1 ghost, 2 hit, 3 accent), 32 steps in a uint64_t, step 0 in the low bits."""
from pathlib import Path

PATTERNS = [
    # ---- breaks and hip hop's own ----
    ("AMEN", dict(K="X.X.......XX....|X.X.......X.....", S="....X..o.o..X..o|....X..o.o....X.",
                  H="x.x.x.x.x.x.x.x.|x.x.x.x.x.x.x.x.")),
    ("FUNKY DRUM", dict(K="X.X...X...X..X..", S="....X..o.o.oX..o", H="xxxxxx.xxxxxxxxx", O="......x.........")),
    ("IMPEACH", dict(K="X......XX.....X.", S="....X.......X...", H="x.x.x.x.x.x.x...", O="..............x.")),
    ("LEVEE", dict(K="XX.....X..XX....", S="....X.......X...", H="x.x.x.x.x.x.x.x.")),
    ("APACHE", dict(K="X.....X...X.....", S="....X..o....X...", H="x.x.x.x.x.x.x.x.", P="x..x..x.x..x.x..")),
    ("BOOM BAP", dict(K="X.......X.X.....", S="....X.......X...", H="x.x.x.x.x.x.x.x.")),
    ("BOOM BAP 2", dict(K="X..X......X..X..", S="....X.......X..o", H="x.xxx.x.x.xxx.x.")),
    ("DILLA", dict(K="X.....X...X..X..|X.....X.X.....X.", S="....X.......X...", H="x.x.x.x.x.x.x.x.")),
    ("BIG BEAT", dict(K="X.X...X.X.X.....", S="....X.......X.X.", H="xx.xxx.xxx.xxx.x", O="..x...x...x...x.")),
    ("BREAKBEAT", dict(K="X.........X.X...", S="....X..o....X...", H="x.x.x.x.x.x.x.x.", O="..............x.")),
    # ---- house and techno ----
    ("FOUR FLOOR", dict(K="X...X...X...X...", S="....X.......X...", H="..x...x...x...x.")),
    ("HOUSE", dict(K="X...X...X...X...", S="....X.......X...", H="xx.xxx.xxx.xxx.x", O="..x...x...x...x.")),
    ("DEEP HOUSE", dict(K="X...X...X...X...", S="....X.......X...", H="..x...x...x...x.", P="...x..x....x.x..")),
    ("TECH HOUSE", dict(K="X...X...X...X...", S="....X.......X...", H="xx.xxx.xxx.xxx.x", O="..x...x...x...x.",
                        P="......x.......x.")),
    ("TECHNO", dict(K="X...X...X...X...", S="....X.......X...", H="..x...x...x...x.", P="...x.....x....x.")),
    ("ROLLING", dict(K="X...X...X...X...", H="xxXxxxXxxxXxxxXx", P=".x..x.x..x..x.x.")),
    ("ACID", dict(K="X...X...X...X...", S="....X.......X...", H="xx.xxx.xxx.xxx.x", O="..x...x...x...x.")),
    ("MINIMAL", dict(K="X...X...X...X...", S="....x.......x...", H="..x...x...x...x.", P="..x..x....x..x.x")),
    ("ELECTRO", dict(K="X.....X...X..X..", S="....X.......X...", H="xxxxxxxxxxxxxxxx")),
    ("MIAMI", dict(K="X..X..X.....X...", S="....X.......X...", H="xxxxxxxxxxxxxxxx")),
    # ---- garage and bass ----
    ("2-STEP", dict(K="X.........X..X..", S="....X.......X...", H="..x..xx...x..xx.")),
    ("UK GARAGE", dict(K="X...X...X...X...", S="....X.......X...", H="..x...x...x...x.", P=".x...x.x.x...x..")),
    ("SPEED GARAGE", dict(K="X...X...X...X...", S="....X.......X...", H="x...x...x...x...", O="..x...x...x...x.")),
    ("GRIME", dict(K="X.........X.....", S="........X.......", H="x.x.x.x.x.x.x.x.")),
    ("DUBSTEP", dict(K="X..........X....", S="........X.......", H="x.x.x.x.x.x.x.x.", P="......x.......x.")),
    ("FOOTWORK", dict(K="X..X..X.X..X..X.", S="....X.......X...", H="xxxxxxxxxxxxxxxx")),
    ("BASSLINE", dict(K="X...X...X...X...", S="....X.......X...", H="..x...x...x...x.", P="x.x..x.xx.x..x.x")),
    ("JERSEY CLUB", dict(K="X...X...X.X.X...", S="....X.......X...", H="..x...x...x...x.")),
    # ---- drum and bass, jungle ----
    ("JUNGLE", dict(K="X.X.......X.....|..X.......X.....", S="....X..o.o..X..o|.o..X..o.o.oX..o",
                    H="x.x.x.x.x.x.x.x.|x.x.x.x.x.x.x.x.")),
    ("TWO STEP", dict(K="X.........X.....", S="....X.......X...", H="x.x.x.x.x.x.x.x.")),
    ("HALF TIME", dict(K="X.........X.....", S="........X.......", H="x.x.x.x.x.x.x.x.")),
    ("ROLLER", dict(K="X.........X.X...", S="....X..o....X...", H="xxxxxxxxxxxxxxxx")),
    ("JUMP UP", dict(K="X.....X.X.......", S="....X.......X...", H="..x...x...x...x.")),
    ("TECHSTEP", dict(K="X.........X.....|X......X..X.....", S="....X.......X...|....X.......X..o",
                      H="..x...x...x...x.")),
    # ---- hip hop, trap ----
    ("TRAP", dict(K="X......X..X.....", S="........X.......", H="xxxxxxxxxxxxxxxx")),
    ("DRILL", dict(K="X......X.X......", S="........X.....X.", H="x..x..x.x..x..x.")),
    ("LO-FI", dict(K="X......X..X.....", S="....X.......X...", H="x.x.x.x.x.x.x.x.", P="......x.......x.")),
    ("G-FUNK", dict(K="X.......X.X.....", S="....X.......X...", H="xxxxxxxxxxxxxx.x", O="..............x.")),
    ("MEMPHIS", dict(K="X..X..X...X.....", S="....X.......X...", H="xxxxxxxxxxxxxxxx", P="x..x..x...x..x..")),
    ("PHONK", dict(K="X.....X...X.....", S="....X.......X...", H="x.xxx.xxx.xxx.xx", P="x..x..x.x..x..x.")),
    # ---- Latin, African, Caribbean ----
    ("DEMBOW", dict(K="X...X...X...X...", S="...X..X....X..X.", H="x.x.x.x.x.x.x.x.")),
    ("SAMBA", dict(K="x.......X.......", S="x.oox.oox.oox.oo", H="xxxxxxxxxxxxxxxx", P="x.x..x.x.x..x.x.")),
    ("BOSSA NOVA", dict(K="X..xX..xX..xX..x", S="x..x..x...x..x..", H="x.x.x.x.x.x.x.x.")),
    ("AFROBEAT", dict(K="X.....X...X..X..", S="....x..o.o..x..o", H="x.xx.xx.x.xx.xx.", O="..............x.",
                      P="x..x..x...x..x..")),
    ("AFRO HOUSE", dict(K="X...X...X...X...", S="............X...", H="..x...x...x...x.", P="..x..x.x..x..x.x")),
    ("AMAPIANO", dict(K="X...X...X...X...", S="......x.......x.", H="xxxxxxxxxxxxxxxx", P="X..X......X..X..")),
    ("CUMBIA", dict(K="X.......X.......", S="....X.......X...", H="x.xxx.xxx.xxx.xx", P="..x...x...x...x.")),
    ("BAIAO", dict(K="X..X....X..X....", S="....X.......X...", H="xxXxxxXxxxXxxxXx")),
    ("SOCA", dict(K="X...X...X...X...", S="....X.......X..x", H="x.x.x.x.x.x.x.x.", P="..x...x...x...x.")),
    ("ONE DROP", dict(K="........X.......", S="........X.......", H="x.x.x.x.x.x.x.x.")),
    ("STEPPERS", dict(K="X...X...X...X...", S="........X.......", H="x.x.x.x.x.x.x.x.")),
    ("DANCEHALL", dict(K="X.....X.X.......", S="....X..X....X...", H="x.x.x.x.x.x.x.x.")),
    # ---- rock, pop, soul ----
    ("ROCK", dict(K="X.......X.X.....", S="....X.......X...", H="x.x.x.x.x.x.x.x.")),
    ("DISCO", dict(K="X...X...X...X...", S="....X.......X...", H="x...x...x...x...", O="..x...x...x...x.")),
    ("MOTOWN", dict(K="X.X.....X.X.....", S="....X.......X...", H="x.x.x.x.x.x.x.x.", P="....x.......x...")),
    ("SHUFFLE", dict(K="X.....X.X.....X.", S="....X.......X...", H="x..xx..xx..xx..x")),
    ("MOTORIK", dict(K="X.X.....X.X.....", S="....X.......X...", H="xxxxxxxxxxxxxxxx")),
    ("POLKA", dict(K="X...X...X...X...", S="..X...X...X...X.", H="x.x.x.x.x.x.x.x.")),
    ("BALLAD", dict(K="X.......X.......", S="....X.......X...", H="x.x.x.x.x.x.x.x.")),
    ("FUNK", dict(K="X..X..X...X.X...", S="....X..o.oo.X..o", H="x.x.x.x.x.x.x.x.")),
]
PARTS = "KSHOP"
LEVEL = {".": 0, "o": 1, "x": 2, "X": 3}

def bits(s):
    bars = s.split("|")
    assert all(len(b) == 16 for b in bars) and len(bars) in (1, 2), s
    steps = (bars * 2)[:2] if len(bars) == 1 else bars
    v = 0
    for i, ch in enumerate("".join(steps)):
        v |= LEVEL[ch] << (2 * i)
    return v

assert len(PATTERNS) == 60 and len({n for n, _ in PATTERNS}) == 60
out = ["/* SPDX-License-Identifier: GPL-3.0-only */", "/* Generated by tools/gen_breaks.py. Do not edit by hand. */",
       "/* BREAKS: each pattern's KICK, SNARE, HAT, OPEN, PERC: 2 bits a step (0 none, 1 ghost, 2 hit, 3 accent), two bars */",
       "typedef char nbreak_ok[NBREAK == %d ? 1 : -1];" % len(PATTERNS),
       "const char *const BREAK_NAME[NBREAK] = {"]
line = "   "
for n, _ in PATTERNS:
    t = ' "%s",' % n
    if len(line) + len(t) > 120:
        out.append(line); line = "   "
    line += t
out.append(line)
out.append("};")
out.append("static const uint64_t BREAK[NBREAK][5] = {")
for n, d in PATTERNS:
    vals = ", ".join("0x%016XULL" % bits(d.get(p, "." * 16)) for p in PARTS)
    out.append("    {%s},   /* %s */" % (vals, n))
out.append("};")
Path(__file__).resolve().parent.parent.joinpath("src", "oss_breaks.inc").write_text("\n".join(out) + "\n")
print("src/oss_breaks.inc written")
