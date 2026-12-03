# SPDX-License-Identifier: GPL-3.0-only
"""Key scripts for run.py beyond screens.py's: KIT_HEAVY, the drum machine with four busy lanes."""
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


def kit_heavy(nlanes=4, fx=("RATCHET", "ECHO", "GRACE", "GHOSTS")):
    """the demo, track 4 the drum machine; lanes 1-4 each 4 more steps and four FX modules; PLAY (at ~77 s)"""
    s = S(1200)
    s.enc(1, 3)                       # track 4
    s.press(ENV); s.enc(6, -13)       # a kit there (back past the first sound: the kits)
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
