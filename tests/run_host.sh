#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build and run OLDSCHOOL on this computer (tests/host_render.c drives it through its panel):
# build/host/oldschool.wav and build/host/screen-*.png.
#   tests/run_host.sh [path to fm1-dock, for hb_module.h]   (default: ../fm1-dock)
set -e
cd "$(dirname "$0")/.."
DOCK="${1:-../fm1-dock}"
INC="$DOCK/firmware/dock"
[ -f "$INC/hb_module.h" ] || { echo "run_host.sh: no hb_module.h in $INC (give the path to fm1-dock)"; exit 1; }
mkdir -p build/host
rm -f build/host/*.ppm build/host/*.png
# the module's sources, as strict as the FM-1 needs: no double anywhere, no silent float conversions
for f in src/*.c; do
    cc -std=c99 -fsyntax-only -Wall -Wextra -Werror -Wdouble-promotion -Wfloat-conversion -Wno-unused-function \
       -Wno-missing-field-initializers -I"$INC" -Isrc "$f"
done
cc -std=c99 -O2 -Wall -Wextra -Wno-unused-function -Wno-missing-field-initializers -I"$INC" -Isrc \
   -DOSS_TEST -o build/host/oldschool tests/host_render.c src/*.c -lm
build/host/oldschool build/host
python3 - <<'PY' 2>/dev/null || true
from pathlib import Path
from PIL import Image
for p in sorted(Path("build/host").glob("*.ppm")):
    Image.open(p).resize((480, 480), Image.NEAREST).save(p.with_suffix(".png")); p.unlink()
PY
