#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The firmware in fm1-emu's emulator (fm1-live, headless): what the screen shows and how it sounds,
without an FM-1 and without downloading anything.

  FM1_LIVE=path/to/fm1-live tools/screens.py FIRMWARE.fwsc FM1-DOCK-DIR OUT-DIR
  FM1_LIVE=path/to/fm1-live tools/screens.py --boot FIRMWARE.fwsc OUT.png    (one screen after power-on: RECESS)
  FM1_LIVE=path/to/fm1-live tools/screens.py --prof FIRMWARE.fwsc FM1-DOCK-DIR OUT-DIR   (the profiling build: emu-prof.txt)
  FM1_LIVE=path/to/fm1-live tools/screens.py --recess RECESS.fwsc OUT-DIR   (RECESS's screens, a picture each)

writes into OUT-DIR:
  screen-start.png    the tracks screen, playing, at 2 x
  screens.png         every screen side by side, reached the way a person would (the buttons, the keys, the
                      encoders): HOME, SEQ (a step held, steps 17-32, the grid, 128 steps), EDIT (a link, HOW), FX's
                      WHEN, LFO (held, the ROSTER, a modulator, WHERE, STEP's values), the voice's filter, GLO and the controls,
                      SEL held, one track; the sequencer playing the default set
  emu-audio.wav       the default set playing, as the emulated FM-1 sounds
  emu-log.txt         fm1-dock's log and its render load (how much of the audio time the module takes)
  emu-stress-log.txt  the same, the set made heavy: chords, harmony and echoes on voices of their own, LANES'
                      8 lanes, every note burst three times, ENERGY full
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

# the panel's ids (fm1-live's FM1_BENCH_KEYS): buttons by hb_module.h's ids, encoders as eN:clicks
# (e0 SELECT, e1 ALGO, e2..e5 the four knobs, e6 PRESETS)
OCT_UP, FX, SEL, ENV, LFO, EDIT, GLO, HOME, ARP, SEQ, PLAY, REC = 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13
WHITE = [14 + k for k in (0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26)]   # the keys: 14 + k (F3 = 0)
BLACK = [14 + k for k in (1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25)]
def press(t, b): return [f"{t}:{b}", f"{t + 40}:{b}^"]
def hold(t, b): return [f"{t}:{b}"]                      # (held still when the picture is taken)
# the demo set: GLO, PRESETS, SEL (a fresh start is a plain set); from 0.6 s, when fm1-dock is up
DEMO = press(600, GLO) + ["720:e6:2"] + press(840, SEL) + press(960, HOME)
def later(keys, ms):                                     # a script DEMO_MS later (after the demo is in)
    out = []
    for k in keys:
        t, rest = k.split(":", 1)
        out.append(f"{int(t) + ms}:{rest}")
    return out
DEMO_MS = 500
RUN = DEMO + press(1100, PLAY)
TRACK2 = RUN + ["800:e1:1"]                              # ALGORITHM: track 2
LONG = 8000                                             # (the modulators' pictures: 7 seconds of them)
# track 4 LANES, AIRPORT: ENV, PRESETS back 10 from its sound (BELL): past the first sound, the last set; SEL +
# PRESETS back: the first set (on LANES, PRESETS alone changes the chosen lane's sound)
LANES_ON = ["800:e1:3"] + press(900, ENV) + ["1100:e6:-10", f"1200:{SEL}", "1250:e6:-9", f"1350:{SEL}^"]
SHOTS = [
    ("HOME", RUN),
    ("SEQ", RUN + press(900, SEQ)),
    ("SEQ, A STEP HELD", RUN + press(900, SEQ) + hold(1100, WHITE[3]) + ["1300:e2:5"]),
    ("SEQ, STEPS 17-32", RUN + ["800:e1:3"] + press(900, SEQ) + press(1100, OCT_UP)),
    ("SEQ, GRID", RUN + press(900, SEQ) + ["1100:e6:-2"]),
    ("A FRESH START, SEQ", press(600, PLAY) + press(900, SEQ) + press(1100, WHITE[2])),
    ("SEQ, STEP RECORD", press(900, SEQ) + press(1100, REC) + press(1300, WHITE[4]) + press(1450, WHITE[5])
     + press(1600, SEL) + press(1750, WHITE[7])),
    ("EDIT, THE CHAIN", TRACK2 + press(900, EDIT)),
    ("EDIT, A MODULE", TRACK2 + press(900, EDIT) + press(1100, BLACK[1]) + press(1300, EDIT)),
    ("EDIT, EUCLID", TRACK2 + press(900, EDIT) + press(1100, EDIT)),
    ("EDIT, FEEL", TRACK2 + press(900, EDIT) + press(1100, BLACK[1]) + press(1300, EDIT) + ["1500:e0:1"]),
    ("EDIT, LINK", TRACK2 + press(900, EDIT) + press(1100, BLACK[1]) + press(1300, EDIT) + ["1500:e0:2"]),
    ("EDIT, HOW", TRACK2 + press(900, EDIT) + press(1100, BLACK[1]) + press(1300, EDIT) + ["1500:e0:5"]),
    ("FX, WHEN", TRACK2 + press(900, FX) + press(1100, BLACK[1]) + ["1300:e0:2"]),
    ("FX, KEY", RUN + press(900, FX) + press(1100, BLACK[4]) + ["1300:e2:2"]),
    ("LFO HELD", TRACK2 + press(900, EDIT) + hold(1100, LFO)),
    ("LFO, ROSTER", RUN + press(900, LFO), LONG),
    ("LFO, A MODULATOR", RUN + press(900, LFO) + press(1100, LFO), LONG),
    ("LFO, WHERE", RUN + press(900, LFO) + press(1100, EDIT)),
    ("LFO, STEP", RUN + press(900, LFO) + press(1100, BLACK[4]) + ["1300:e0:1"], LONG),
    ("ENV, SOUND", RUN + press(900, ENV)),
    ("ENV, FILTER", RUN + press(900, ENV) + press(1100, ENV) + press(1300, ENV) + press(1500, ENV) + press(1700, ENV) + press(1900, ENV)),
    ("ENV, FM ALGORITHM", RUN + ["800:e1:3"] + press(900, ENV) + press(1100, ENV)),
    ("ENV, SWARM", RUN + press(900, ENV) + ["1100:e6:30", "1300:e0:2"]),   # (7 more BASS and LEAD sounds before them since 2026-12)
    ("ENV, RESONATOR", RUN + press(900, ENV) + ["1100:e6:34", "1300:e0:1"]),
    ("ENV, TEXTURE", RUN + press(900, ENV) + ["1100:e6:37", "1300:e0:2"]),
    ("ENV, WAVETABLE", RUN + press(900, ENV) + ["1100:e6:40", "1300:e0:1"]),
    ("ENV, MORPH", RUN + press(900, ENV) + ["1100:e0:30", "1300:e6:3", "1500:e2:80"]),
    ("GLO", RUN + press(900, GLO)),
    ("GLO, MIDI", RUN + ["800:e1:1"] + press(900, GLO) + press(1100, GLO) + ["1300:e3:1"]),
    ("GLO, LINK", RUN + press(900, GLO) + press(1100, GLO) + press(1300, GLO)),
    ("GLO, THE KEY", RUN + press(900, GLO) + press(1100, GLO) + press(1300, GLO) + press(1400, GLO) + ["1500:e4:2", "1700:e5:5"]),
    ("GLO, MIXER", RUN + press(900, GLO) + press(1100, GLO) + press(1300, GLO) + press(1400, GLO) + press(1500, GLO)),
    ("GLO, EFFECTS", RUN + press(900, GLO) + press(1100, GLO) + press(1300, GLO) + press(1400, GLO) + press(1500, GLO) + press(1600, GLO)),
    ("GLO, DELAY", RUN + press(900, GLO) + press(1100, GLO) + press(1300, GLO) + press(1400, GLO) + press(1500, GLO) + press(1600, GLO)
     + press(1700, GLO)),
    ("GLO, REVERB", RUN + press(900, GLO) + press(1100, GLO) + press(1300, GLO) + press(1400, GLO) + press(1500, GLO)
     + press(1600, GLO) + press(1700, GLO) + press(1900, GLO)),
    ("GLO, SHIMMER", RUN + [x for t in range(900, 2600, 200) for x in press(t, GLO)] + ["2700:e2:60"]),
    ("GLO, SKIN", RUN + [x for t in range(900, 3200, 200) for x in press(t, GLO)] + ["3300:e2:9"]),   # (12 presses: page 11)
    ("A SKIN: NEON, SEQ", RUN + [x for t in range(900, 3200, 200) for x in press(t, GLO)] + ["3300:e2:8"] + press(3500, SEQ)),
    ("GLO, CONTROLS", RUN + [x for t in range(900, 3400, 200) for x in press(t, GLO)]),
    ("SEL HELD", RUN + press(900, SEQ) + hold(1100, SEL)),
    ("ONE TRACK", RUN + press(900, GLO) + ["1100:e4:-3"] + press(1300, HOME)),
    ("A LONG TRACK, ZOOMED", RUN + press(900, SEQ) + ["1000:e0:3", "1100:e2:40"] + press(1300, SEQ) + ["1500:e3:3"]),
    ("HOME, PERFORM", RUN + press(900, HOME), LONG),
    ("HOME, ORACLE", RUN + press(900, HOME) + press(1100, HOME)),
    ("HOME, SCENES", RUN + press(900, HOME) + press(1100, HOME) + press(1300, HOME)),
    ("HOME, SONG", RUN + press(900, HOME) + press(1100, HOME) + press(1300, HOME) + press(1500, HOME)),
    ("HOME, GENERATE, BUILT", RUN + press(900, HOME) + press(1100, HOME) + press(1300, HOME) + press(1500, HOME)
     + press(1700, HOME) + press(1900, SEL)),
    ("HOME, SECTIONS", RUN + press(900, HOME) + press(1100, HOME) + press(1300, HOME) + press(1500, HOME) + press(1700, HOME)
     + press(1900, HOME)),
    ("ARP", RUN + press(900, ARP)),
    ("LANES, SEQ", RUN + LANES_ON + press(1500, SEQ)),
    ("LANES, A LANE", RUN + LANES_ON + press(1500, SEQ)
     + [f"1650:{SEL}", "1700:e6:2", f"1760:{SEL}^"]
     + press(1900, EDIT)),
    ("LANES, HOME", RUN + LANES_ON + press(1500, HOME)),
    ("HOME HELD 2 S: ITS PAGES", RUN + hold(1300, HOME)),   # (not fm1-dock's list: HB_F_SELHOME)
    ("SEL + HOME HELD: FM1-DOCK", RUN + hold(1300, SEL) + hold(1350, HOME)),
]

# the set made heavy, for the render load: track 1 gets HARMONY (a triad on every note), track 2 an ECHO, track 3
# CHORDS (the whole chord) in its third pitch slot and HALO (a SWARM: thinned as the chord piles up), track 4 LANES
# (AIRPORT: 8 synth lanes on the tracks' voices; PRESETS back 10 from its sound: the last set; SEL + PRESETS: the first);
# GLO > MIDI: track 4 and track 1 to BOTH (MIDI out from render, the clock too); then HOME > PERFORM, ENERGY full and
# BURST held
# (the pickers come in groups: a quick turn jumps one; one click at a time, 200 ms apart, moves one)
def clicks(t, e, n): return [f"{t + 200 * i}:e{e}:{1 if n > 0 else -1}" for i in range(abs(n))]
STRESS = DEMO + later(press(300, FX) + press(500, BLACK[2]) + clicks(700, 6, 8) + ["2400:e2:4"]   # HARMONY
                      + ["2600:e1:1"] + press(2800, BLACK[2]) + clicks(3000, 6, 19)              # ECHO
                      + ["6900:e1:1"] + press(7100, EDIT) + press(7300, BLACK[7]) + clicks(7500, 6, 13) + ["10200:e4:4"]   # CHORDS
                      + press(10250, ENV) + ["10300:e6:18"] + ["10800:e1:1", "11000:e6:-10", f"11150:{SEL}", "11200:e6:-9", f"11300:{SEL}^"]   # (a turn's clicks
                      + press(11500, GLO) + press(11600, GLO) + ["11700:e3:2", "11900:e1:-3", "12100:e3:2"]   # come in over
                      + press(12300, HOME) + press(12500, HOME) + ["12700:e2:100"] + press(13300, PLAY) + hold(13500, WHITE[6]), 900)   # time)
STRESS_MS = 21500
# (the scripts after RUN were written for a PLAY at 0.6 s: they move on with it)
SHOTS = [(n, RUN + later(k[len(RUN):], DEMO_MS) if k[:len(RUN)] == RUN else k, *ms) for (n, k, *ms) in SHOTS]
SHOT_MS = 3500


def live():
    p = os.environ.get("FM1_LIVE")
    if not p or not Path(p).exists():
        raise SystemExit("screens.py: set FM1_LIVE to fm1-live")
    return p


def lcd_shot(fw, keys, ms):
    """the 240 x 240 LCD after ms, with the key script (fm1-live's FM1_BENCH_KEYS)"""
    with tempfile.TemporaryDirectory() as wd:
        (Path(wd) / "work").mkdir()
        r = subprocess.run([live(), "--fwsc", str(fw), "--shot", str(ms), "--lcd-only"], cwd=wd,
                           capture_output=True, text=True, env=dict(os.environ, FM1_BENCH_KEYS=",".join(keys)))
        if r.returncode:
            sys.stderr.write(r.stdout + r.stderr)
            raise SystemExit("screens.py: fm1-live --shot failed")
        ppm = next((Path(wd) / "work").glob("*.ppm"), None) or next(Path(wd).glob("*.ppm"), None)
        if not ppm:
            raise SystemExit("screens.py: fm1-live wrote no picture")
        return Image.open(ppm).convert("RGB")


def boot(fw, png):
    """another firmware (RECESS): its screen 1.5 s after power-on, at 2 x"""
    lcd_shot(fw, [], 1500).resize((480, 480), Image.NEAREST).save(png)
    print(f"screens.py: {png}")


# RECESS's screens, one picture each (for its guide): a pattern built by GENERATE (HOME five times from the GRID, SEL),
# then PLAY; the lane chosen with ALGORITHM (lane 2 the snare, lane 5 the hats)
def r_home(t, n): return [x for i in range(n) for x in press(t + 150 * i, HOME)]
def r_sec(t, b, n): return [x for i in range(n) for x in press(t + 150 * i, b)]
R_BUILT = r_home(600, 5) + press(1450, SEL) + press(1650, PLAY)
R_GRID = R_BUILT + press(1800, SEQ) + press(2000, HOME)
R_SHOTS = [
    ("GRID", R_GRID),
    ("GRID, TWO LANES MUTED", R_GRID + press(2200, BLACK[0]) + press(2350, BLACK[4]), 5000),
    ("GRID, PADS", R_GRID + press(2200, BLACK[9])),
    ("GRID, SEL HELD", R_GRID + hold(2300, SEL)),
    ("GRID, HELP", R_GRID + [f"2300:{SEL}"] + press(2400, GLO) + [f"2600:{SEL}^"]),
    ("PERFORM", R_GRID + press(2200, HOME)),
    ("PATTERNS", R_BUILT + press(1850, ARP)),
    ("SCENES", R_GRID + r_home(2200, 3)),
    ("SONG", R_BUILT + press(1850, BLACK[10])),
    ("GENERATE", R_BUILT),
    ("DICE", R_BUILT + press(1850, HOME)),
    ("MACROS", R_BUILT + r_home(1850, 2)),
    ("SEQ", R_BUILT + ["1750:e1:1"] + press(1850, SEQ)),
    ("SEQ, A STEP HELD", R_BUILT + ["1750:e1:1"] + press(1850, SEQ) + hold(2100, WHITE[4])),
    ("SEQ, MORE", R_BUILT + ["1750:e1:1"] + press(1850, SEQ) + ["2050:e0:1"]),
    ("SEQ, TRIG", R_BUILT + ["1750:e1:1"] + press(1850, SEQ) + ["2050:e0:2"]),
    ("SEQ, THE LANE", R_BUILT + ["1750:e1:1"] + press(1850, SEQ) + ["2050:e0:3"]),
    ("EDIT, THE CHAIN", R_BUILT + ["1750:e1:4"] + press(1850, EDIT)),
    ("EDIT, PICK", R_BUILT + ["1750:e1:4"] + press(1850, EDIT) + press(2050, BLACK[1]) + ["2250:e6:1"]),
    ("FX", R_BUILT + ["1750:e1:1"] + press(1850, FX)),
    ("LFO, ROSTER", R_BUILT + press(1850, LFO)),
    ("LFO, A MODULATOR", R_BUILT + r_sec(1850, LFO, 2)),
    ("ENV, KICK", R_BUILT + press(1850, ENV)),
    ("ENV, KICK, PAGE 2", R_BUILT + r_sec(1850, ENV, 2)),
    ("ENV, KICK, PAGE 3", R_BUILT + r_sec(1850, ENV, 3)),
    ("ENV, KICK, MODEL", R_BUILT + r_sec(1850, ENV, 4)),
    ("ENV, KICK, RUMBLE", R_BUILT + r_sec(1850, ENV, 4) + ["2600:e2:6", "2800:e5:60"]),   # (MODEL to RUMBLE, CHARACTER up)
    ("ENV, SNARE, REVERSE", R_BUILT + ["1750:e1:1"] + r_sec(1850, ENV, 4) + ["2600:e2:4", "2800:e5:60"]),
    ("ENV, LAYER", R_BUILT + r_sec(1850, ENV, 5)),
    ("ENV, FILTER", R_BUILT + r_sec(1850, ENV, 6)),
    ("ENV, MIX", R_BUILT + r_sec(1850, ENV, 7)),
    ("ENV, FX", R_BUILT + r_sec(1850, ENV, 8)),
    ("ENV, GROUP", R_BUILT + r_sec(1850, ENV, 9)),
    ("ENV, SNARE", R_BUILT + ["1750:e1:1"] + press(1850, ENV)),
    ("ENV, HATS", R_BUILT + ["1750:e1:4"] + press(1850, ENV)),
    ("ENV, PICK", R_BUILT + press(1850, ENV) + ["2050:e6:1"]),
    ("GLO, SETTINGS", R_BUILT + press(1850, GLO)),
    ("GLO, MIDI", R_BUILT + r_sec(1850, GLO, 2)),
    ("GLO, LINK", R_BUILT + r_sec(1850, GLO, 3)),
    ("GLO, BUS", R_BUILT + r_sec(1850, GLO, 4)),
    ("GLO, MIXER", R_BUILT + r_sec(1850, GLO, 5)),
    ("GLO, EFFECTS", R_BUILT + r_sec(1850, GLO, 6)),
    ("GLO, DELAY", R_BUILT + r_sec(1850, GLO, 7)),
    ("GLO, REVERB", R_BUILT + r_sec(1850, GLO, 8)),
    ("GLO, PUMP", R_BUILT + r_sec(1850, GLO, 9)),
    ("GLO, THROWS", R_BUILT + r_sec(1850, GLO, 11)),
    ("GLO, KEY", R_BUILT + r_sec(1850, GLO, 12), 5500),
    ("GLO, STUTTER", R_BUILT + r_sec(1850, GLO, 13), 5500),   # (past 3.5 s: these take longer to reach)
    ("GLO, SKIN", R_BUILT + r_sec(1850, GLO, 14), 5500),
    ("GLO, CONTROLS", R_BUILT + r_sec(1850, GLO, 15), 5500),
]


def recess(fw, out):
    """RECESS: every screen in R_SHOTS, a picture each at 2 x (out/NN-NAME.png), and all of them on one sheet"""
    out.mkdir(parents=True, exist_ok=True)
    shots = []
    for i, (name, keys, *ms) in enumerate(R_SHOTS):
        try:
            img = lcd_shot(fw, keys, ms[0] if ms else SHOT_MS)
        except SystemExit as e:
            print(f"screens.py: {name}: {e}")
            continue
        slug = "".join(c if c.isalnum() else "-" for c in name.lower()).replace("--", "-").strip("-")
        img.resize((480, 480), Image.NEAREST).save(out / f"{i + 1:02d}-{slug}.png")
        shots.append((name, img))
    pad, label, cols = 12, 22, 6
    rows = (len(shots) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (240 + pad) + pad, rows * (240 + pad + label) + pad), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, (name, img) in enumerate(shots):
        x, y = pad + (i % cols) * (240 + pad), pad + (i // cols) * (240 + pad + label)
        sheet.paste(img, (x, y + label))
        d.text((x, y + 4), name, fill=(200, 200, 200))
    sheet.save(out / "all.png")
    print(f"screens.py: {len(shots)} RECESS screens in {out}")


def prof(fw, dock, out):
    """the profiling build (-DOSS_PROF -DOSS_STRESS): where the worst blocks' time goes, the default set, the heavy one,
    and the stress set (REC: every slot of all eight tracks a module, the heaviest); its log lines into emu-prof.txt"""
    runs = [("the default set", RUN, 9900), ("the heavy set", STRESS, STRESS_MS),
            ("the stress set: every slot a module (BLOCKS, LIFE, VOICE, CHORDS ALL, HARMONY, RATCHET, ECHO 6, WEIGHTS)",
             DEMO + press(1200, REC), 16000)]
    lines = []
    for name, keys, ms in runs:
        r = subprocess.run([sys.executable, str(dock / "tools" / "dock.py"), "emu", "--fwsc", str(fw), "--ms", str(ms),
                            "--keys", ",".join(keys), "--out", str(out / "emu-prof")], capture_output=True, text=True,
                           env=dict(os.environ))
        log = (out / "emu-prof" / "log.txt")
        got = log.read_text(errors="replace").splitlines() if log.exists() else []
        lines += [f"== {name}"] + [l for l in got if "prof " in l or "render:" in l or "stress:" in l or "strikes" in l]
        if r.returncode:
            lines.append("(the emulator failed: " + (r.stderr.strip().splitlines() or ["?"])[-1] + ")")
    (out / "emu-prof.txt").write_text("\n".join(lines) + "\n")
    print("\n".join(lines))


def main():
    if sys.argv[1] == "--boot":                         # screens.py --boot FIRMWARE.fwsc OUT.png
        return boot(Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve())
    if sys.argv[1] == "--recess":                       # screens.py --recess FIRMWARE.fwsc OUT-DIR
        return recess(Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve())
    if sys.argv[1] == "--prof":                         # screens.py --prof FIRMWARE.fwsc FM1-DOCK-DIR OUT-DIR
        return prof(Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve(), Path(sys.argv[4]).resolve())
    fw, dock, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    out.mkdir(parents=True, exist_ok=True)

    shots = []
    for i, (name, keys, *ms) in enumerate(SHOTS):
        img = lcd_shot(fw, keys, ms[0] if ms else SHOT_MS)
        if i == 0:
            img.resize((480, 480), Image.NEAREST).save(out / "screen-start.png")
        shots.append((name, img))

    pad, label, cols = 12, 22, 5
    rows = (len(shots) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (240 + pad) + pad, rows * (240 + pad + label) + pad), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, (name, img) in enumerate(shots):
        x = pad + (i % cols) * (240 + pad)
        y = pad + (i // cols) * (240 + pad + label)
        sheet.paste(img, (x, y + label))
        d.text((x, y + 4), name, fill=(200, 200, 200))
    sheet.save(out / "screens.png")

    # the sound and the render load: the sequencer playing
    keys, t = RUN, 9100                                 # the demo set, eight seconds of it
    r = subprocess.run([sys.executable, str(dock / "tools" / "dock.py"), "emu", "--fwsc", str(fw),
                        "--ms", str(t + 800), "--keys", ",".join(keys), "--out", str(out / "emu")],
                       capture_output=True, text=True, env=dict(os.environ))
    sys.stdout.write(r.stdout)
    if r.returncode:
        sys.stderr.write(r.stderr)
        raise SystemExit("screens.py: dock.py emu failed")
    (out / "emu" / "audio.wav").replace(out / "emu-audio.wav")
    (out / "emu" / "log.txt").replace(out / "emu-log.txt")
    r = subprocess.run([sys.executable, str(dock / "tools" / "dock.py"), "emu", "--fwsc", str(fw),
                        "--ms", str(STRESS_MS), "--keys", ",".join(STRESS), "--out", str(out / "emu-stress")],
                       capture_output=True, text=True, env=dict(os.environ))
    if r.returncode:
        sys.stderr.write(r.stdout + r.stderr)
        print("screens.py: the heavy set did not run")
    else:
        (out / "emu-stress" / "log.txt").replace(out / "emu-stress-log.txt")
        (out / "emu-stress" / "audio.wav").replace(out / "emu-stress-audio.wav")
    print(f"screens.py: {out}")


if __name__ == "__main__":
    main()
