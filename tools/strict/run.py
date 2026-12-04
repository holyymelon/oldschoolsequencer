#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The firmware in fm1-emu's machine, headless, as timed or not; the dock's log at the end (README.md here).

  tools/strict/run.py SCRIPT MS [strict|jit] [FWSC]
  SCRIPT: a key script from tools/screens.py (RUN, STRESS) or from scripts.py here (KIT_HEAVY)
  env: OSSBENCH (the ossbench binary), FM1_DOCK (fm1-dock, for its log reader), OSS_SERIES=MS (the worst block of
       each MS and the flash cache's misses), OSS_PROF=FILE (where each core spends its cycles: prof.py),
       OSS_POKE=ADDR:BYTE,... (bytes written 1.5 s in: a module's switch, by its address in the module's .syms)
"""
import os, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, "..")); sys.path.insert(0, here)
sys.path.insert(0, os.path.join(os.environ.get("FM1_DOCK", os.path.join(here, "../../../fm1-dock")), "tools"))
import screens, dock, scripts  # noqa: E402
name, ms = sys.argv[1], int(sys.argv[2])
keys = getattr(scripts, name, None) or getattr(screens, name)
env = dict(os.environ)
if len(sys.argv) > 3 and sys.argv[3] == "strict":
    env["FM1_STRICT"] = "1"
fw = sys.argv[4] if len(sys.argv) > 4 else "oldschool.fwsc"
ram = os.environ.get("OSS_RAM", "ram.bin")
syms = os.path.splitext(fw)[0] + ".syms"


def sym(name):                                          # an address in the firmware's .syms, 0: none
    if os.path.exists(syms):
        for ln in open(syms):
            p = ln.split()
            if len(p) >= 5 and p[-1] == name:
                return int(p[0], 16)
    return 0


if os.environ.get("OSS_HEAVY") and sym("in_render"):     # (OSS_HEAVY: ossbench tells the render blocks by it)
    env["OSS_INRENDER"] = f"{sym('in_render'):08x}"
r = subprocess.run([os.environ.get("OSSBENCH", "ossbench"), fw, str(ms), ",".join(keys), ram], env=env, capture_output=True, text=True)
print(r.stderr.strip()); print(r.stdout.strip())
image = open(ram, "rb").read()
log = dock.read_log(image)
print("\n".join(l for l in log.splitlines() if "render" in l or "strike" in l or "cpu1" in l.lower() or "core" in l.lower()))
# where the module was (for prof.py's BASE): the dock's hb_active, by the firmware's .syms (ossbench's own line is an
# older dock's address)
if sym("hb_active"):
    at = sym("hb_active") - 0x01c00000
    if 0 <= at < len(image) - 4:
        base = int.from_bytes(image[at:at + 4], "little")
        print(f"the module at {base:08x} (prof.py: BASE={base + 0x100:08x})")
