#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The firmware in fm1-emu's emulator (fm1-live, headless): what the screen shows and how it sounds,
without an FM-1 and without downloading anything.

  FM1_LIVE=path/to/fm1-live tools/screens.py FIRMWARE.fwsc FM1-DOCK-DIR OUT-DIR

writes into OUT-DIR:
  screen-start.png    the lanes screen, playing, at 2 x
  screens.png         every screen side by side: the lanes, the lane in its four views, edit, insert, settings,
                      the controls, the voice; the sequencer playing the default set
  emu-audio.wav       the default set playing, as the emulated FM-1 sounds
  emu-log.txt         fm1-dock's log and its render load (how much of the audio time the module takes)
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

# the panel's ids (fm1-live's FM1_BENCH_KEYS): buttons by hb_module.h's ids, encoders as eN:clicks
SEL, PLAY, EDIT, FX, GLO, ENV = 3, 12, 6, 2, 7, 4
def press(t, b): return [f"{t}:{b}", f"{t + 40}:{b}^"]
RUN = press(600, PLAY)
SHOTS = [
    ("LANES", RUN),
    ("LIST", RUN + press(900, SEL) + ["1000:e1:-2"]),
    ("GRID", RUN + press(900, SEL) + ["1000:e1:-1"]),
    ("BARS", RUN + press(900, SEL)),
    ("ROLL", RUN + press(900, SEL) + ["1000:e1:1"]),
    ("EDIT", RUN + press(900, SEL) + press(1100, SEL) + ["1300:e0:1"]),
    ("INSERT", RUN + press(900, FX) + ["1100:e0:2"]),
    ("SETTINGS", RUN + press(900, GLO)),
    ("CONTROLS", RUN + [f"900:{GLO}", f"3400:{GLO}^"]),
    ("VOICE", RUN + press(900, ENV)),
]
SHOT_MS = 3000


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


def main():
    fw, dock, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    out.mkdir(parents=True, exist_ok=True)

    shots = []
    for i, (name, keys) in enumerate(SHOTS):
        img = lcd_shot(fw, keys, SHOT_MS)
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
    keys, t = press(400, PLAY), 8400                    # the default set, eight seconds of it
    r = subprocess.run([sys.executable, str(dock / "tools" / "dock.py"), "emu", "--fwsc", str(fw),
                        "--ms", str(t + 800), "--keys", ",".join(keys), "--out", str(out / "emu")],
                       capture_output=True, text=True, env=dict(os.environ))
    sys.stdout.write(r.stdout)
    if r.returncode:
        sys.stderr.write(r.stderr)
        raise SystemExit("screens.py: dock.py emu failed")
    (out / "emu" / "audio.wav").replace(out / "emu-audio.wav")
    (out / "emu" / "log.txt").replace(out / "emu-log.txt")
    print(f"screens.py: {out}")


if __name__ == "__main__":
    main()
