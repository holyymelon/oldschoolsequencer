#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The firmware in fm1-emu's emulator (fm1-live, headless): what the screen shows and how it sounds,
without an FM-1 and without downloading anything.

  FM1_LIVE=path/to/fm1-live tools/screens.py FIRMWARE.fwsc FM1-DOCK-DIR OUT-DIR

writes into OUT-DIR:
  screen-start.png    the screen after the start, nothing touched
  screens.png         every page side by side (SELECT turned 0..4 times)
  emu-audio.wav       a short phrase played on the keys, as the emulated FM-1 sounds
  emu-log.txt         fm1-dock's log and its render load (how much of the audio time the module takes)
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

PAGES = ["OSC", "PULSE", "FILTER", "ENV", "MOD"]
SHOT_MS = 1500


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
    for i, name in enumerate(PAGES):
        keys = [f"300:e0:{i}"] if i else []
        img = lcd_shot(fw, keys, SHOT_MS)
        if i == 0:
            img.resize((480, 480), Image.NEAREST).save(out / "screen-start.png")
        shots.append((name, img))

    pad, label = 12, 22
    w = len(shots) * (240 + pad) + pad
    sheet = Image.new("RGB", (w, 240 + 2 * pad + label), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, (name, img) in enumerate(shots):
        x = pad + i * (240 + pad)
        sheet.paste(img, (x, pad + label))
        d.text((x, pad), f"SELECT x{i}: {name}", fill=(200, 200, 200))
    sheet.save(out / "screens.png")

    # the sound and the render load: a phrase on the note keys (14 + k, k = 0 for F3)
    phrase = [0, 12, 0, 3, 7, 0, 10, 12]
    keys, t = [], 400
    for k in phrase:
        keys += [f"{t}:{14 + k}", f"{t + 180}:{14 + k}^"]
        t += 300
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
