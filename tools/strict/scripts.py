# SPDX-License-Identifier: GPL-3.0-only
"""Key scripts for run.py beyond screens.py's: KIT_HEAVY, LANES with four busy lanes."""
from screens import *  # noqa: F401,F403


class S:
    def __init__(self, t): self.t, self.k = t, []
    def at(self, dt=200): self.t += dt; return self.t
    def press(self, b, dt=200): t = self.at(dt); self.k += [f"{t}:{b}", f"{t + 40}:{b}^"]
    def down(self, b, dt=200): self.k += [f"{self.at(dt)}:{b}"]
    def up(self, b, dt=200): self.k += [f"{self.at(dt)}:{b}^"]
    def enc(self, e, c, dt=200): self.k += [f"{self.at(dt)}:e{e}:{c}"]


# the FX picker's places (FX_ORDER in oss_mods.c), clicked one at a time (a quick turn jumps a group)
FXPOS = {"RATCHET": 18, "ECHO": 19, "ARP": 20, "GRACE": 21, "STRUM": 22, "CONNECT": 23, "GHOSTS": 24, "HUMAN": 28}
RFXPOS = {"RATCHET": 14, "ECHO": 15, "GRACE": 16, "STRUM": 17, "GHOSTS": 18, "HUMAN": 22}   # (RECESS's FX picker, oss_mods.c)


def kit_heavy(nlanes=4, fx=("RATCHET", "ECHO", "GRACE", "GHOSTS")):
    """the demo, track 4 LANES (AIRPORT: synth lanes, no drums); lanes 1-4 each 4 more steps and four FX modules;
    PLAY (at ~77 s)"""
    s = S(1200)
    s.enc(1, 3)                       # track 4
    s.press(ENV); s.enc(6, -10)       # a set of 8 there (back past the first sound: the last set)
    s.down(SEL); s.enc(6, -9); s.up(SEL)   # (SEL + PRESETS: the first, AIRPORT)
    s.press(SEQ)
    for lane in range(nlanes):
        if lane:
            s.down(SEL); s.enc(6, 1); s.up(SEL)
        for w in (2, 6, 10, 14):
            s.press(WHITE[w], 150)
        s.press(FX)
        for j, name in enumerate(fx):
            s.press(BLACK[j])
            for _ in range(FXPOS[name]):
                s.enc(6, 1, 200)
        s.press(SEQ)
    s.press(HOME); s.press(PLAY, 400)
    return DEMO + s.k, s.t


KIT_HEAVY, KIT_HEAVY_T = kit_heavy()


def generated(style, complexity=100, density=70, endless=0, tracks=8, song=0, again=0):
    """the demo playing; GLO: TRACKS 8; HOME > GENERATE in a STYLE (0 RANDOM, 1 AMBIENT, 2 IDM, 3 TECHNO, 4 ACID,
    5 DUB TECHNO, 6 BREAKS, 7 HOUSE, 8 LO-FI), COMPLEX (101: ALL) and DENSITY as given (TRACKS as GLO's); SEL builds all of
    them; ENDLESS (0 off, 1: every 4 bars...); SONG ON first: the sections too (INTRO, A, B, the DROP...); it plays on"""
    s = S(1500)
    s.press(GLO); s.enc(0, -9); s.enc(4, tracks - 4, 600)      # (GLO's first page) TRACKS
    s.press(HOME, 800); s.enc(0, -9); s.enc(0, 6, 600)          # GENERATE (after LANES)
    if song:                                                     # (SONG, before it: SONG ON)
        s.enc(0, -1, 600); s.enc(5, 1, 600); s.enc(0, 1, 600)
    s.enc(2, -9, 600); s.enc(2, style, 600)
    s.enc(3, 100, 600)
    if complexity != 101:                                        # (turned up all the way it stands at 101: ALL)
        s.enc(3, complexity - 101, 1500)
    s.enc(4, 100, 1500); s.enc(4, density - 100, 1500)
    s.press(SEL, 1500)
    for _ in range(again): s.press(SEL, 1500)                    # (another song, the same knobs)
    if endless:                                                  # (ENDLESS: HOME > FREE's KNOB 3, after SECTIONS and DICE)
        s.press(HOME, 800); s.press(HOME, 800); s.press(HOME, 800)
        s.enc(4, endless, 1500)
    return RUN + s.k, s.t


GEN_IDM, GEN_IDM_T = generated(2)
GEN_TECHNO, GEN_TECHNO_T = generated(3)
GEN_ACID, GEN_ACID_T = generated(4)
GEN_AMBIENT, GEN_AMBIENT_T = generated(1)
GEN_RANDOM, GEN_RANDOM_T = generated(0)
GEN_ENDLESS, GEN_ENDLESS_T = generated(2, endless=1)
GEN_DUB, GEN_DUB_T = generated(5)
GEN_BREAKS, GEN_BREAKS_T = generated(6)
GEN_HOUSE, GEN_HOUSE_T = generated(7)
GEN_LOFI, GEN_LOFI_T = generated(8)
GEN_SONG_TECHNO, GEN_SONG_TECHNO_T = generated(3, song=1)       # (to B: 24 bars in, about 45 s after the build)
GEN_SONG_BREAKS, GEN_SONG_BREAKS_T = generated(6, song=1)


# RECESS (docs/RECESS.md): its 16 lanes all busy, written on HOME > GRID with the white keys (bit n: step n + 1)
BUSY = [0x1191, 0x1010, 0x1010, 0x4924, 0xFFFF, 0x4444, 0x0001, 0x2222,
        0x0808, 0x0410, 0x8040, 0x0202, 0x6666, 0xA5A5, 0x1248, 0x9999]


def recess_busy(fx_lanes=0, fx=("RATCHET", "ECHO", "GRACE", "GHOSTS")):
    """RECESS from power-on: every lane's steps (BUSY), the first fx_lanes lanes four FX modules each; PLAY"""
    s = S(1200)
    for lane, bits in enumerate(BUSY):
        if lane:
            s.enc(1, 1, 150)
        for st in range(16):
            if bits >> st & 1:
                s.press(WHITE[st], 80)
    for _ in range(15):
        s.enc(1, -1, 120)
    for lane in range(fx_lanes):
        if lane:
            s.enc(1, 1, 150)
        s.press(FX)
        for j, name in enumerate(fx):
            s.press(BLACK[j])
            for _ in range(RFXPOS[name]):
                s.enc(6, 1, 200)
        s.press(HOME)
    s.press(PLAY, 400)
    return s.k, s.t


RECESS_BUSY, RECESS_BUSY_T = recess_busy()
RECESS_FX, RECESS_FX_T = recess_busy(4)
GEN_ALL_TECHNO, GEN_ALL_TECHNO_T = generated(3, complexity=101)
GEN_ALL_HOUSE, GEN_ALL_HOUSE_T = generated(7, complexity=101)
GEN_50_TECHNO, GEN_50_TECHNO_T = generated(3, complexity=50, density=50)
GEN_50_BREAKS, GEN_50_BREAKS_T = generated(6, complexity=50, density=50)
GEN_50_IDM, GEN_50_IDM_T = generated(2, complexity=50, density=50)
GEN_50_HOUSE, GEN_50_HOUSE_T = generated(7, complexity=50, density=50)
SONG_50_TECHNO, SONG_50_TECHNO_T = generated(3, complexity=50, density=50, song=1)   # (the song, as it comes)
SONG_50_HOUSE, SONG_50_HOUSE_T = generated(7, complexity=50, density=50, song=1)
SONG_50_BREAKS, SONG_50_BREAKS_T = generated(6, complexity=50, density=50, song=1)
SONG_50_IDM, SONG_50_IDM_T = generated(2, complexity=50, density=50, song=1)
SONG_50_GARAGE, SONG_50_GARAGE_T = generated(9, complexity=50, density=50, song=1)
SONG_50_DOWNTEMPO, SONG_50_DOWNTEMPO_T = generated(10, complexity=50, density=50, song=1)
SONG_50_ARCADE, SONG_50_ARCADE_T = generated(11, complexity=50, density=50, song=1)
for _st, _n in ((3, "TECHNO"), (6, "BREAKS"), (7, "HOUSE"), (2, "IDM")):          # (SONG_50_TECHNO_1...: the next songs)
    for _a in (1, 2, 3):
        globals()[f"SONG_50_{_n}_{_a}"], globals()[f"SONG_50_{_n}_{_a}_T"] = generated(_st, complexity=50, density=50, song=1, again=_a)
