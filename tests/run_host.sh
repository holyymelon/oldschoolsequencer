#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build and run OLDSCHOOL on this computer (tests/host_render.c drives it through its panel), then RECESS
# (tests/recess_host.c):
# build/host/oldschool.wav and build/host/screen-*.png.
#   tests/run_host.sh [path to fm1-dock, for hb_module.h]   (default: ../fm1-dock)
set -e
cd "$(dirname "$0")/.."
DOCK="${1:-../fm1-dock}"
INC="$DOCK/firmware/dock"
[ -f "$INC/hb_module.h" ] || { echo "run_host.sh: no hb_module.h in $INC (give the path to fm1-dock)"; exit 1; }
mkdir -p build/host
rm -f build/host/*.ppm build/host/*.png
# the texts packed, as the FM-1 builds have them (tools/pack_text.py): a copy in build/packed, tested from here on
P=build/packed
rm -rf "$P" && mkdir -p "$P" && cp -r src recess "$P"/
python3 tools/pack_text.py "$P/src" "$P/recess"
# the module's sources, as strict as the FM-1 needs: no double anywhere, no silent float conversions
for f in src/*.c "$P"/src/*.c; do
    cc -std=c99 -fsyntax-only -Wall -Wextra -Werror -Wdouble-promotion -Wfloat-conversion -Wno-unused-function \
       -Wno-missing-field-initializers -I"$INC" -I"$(dirname "$f")" "$f"
done
cc -std=c99 -O2 -Wall -Wextra -Wno-unused-function -Wno-missing-field-initializers -I"$INC" -I"$P/src" \
   -DOSS_TEST -o build/host/oldschool tests/host_render.c "$P"/src/*.c -lm
# packed or not, every text reads back the same, and breaks into the same lines
cc -std=c99 -O2 -w -I"$INC" -Isrc -DOSS_TEST -o build/host/oldschool-plain tests/host_render.c src/*.c -lm
OSS_TEXTS=1 build/host/oldschool > build/host/texts.txt
OSS_TEXTS=1 build/host/oldschool-plain > build/host/texts-plain.txt
cmp build/host/texts.txt build/host/texts-plain.txt || { echo "run_host.sh: the packed texts do not read back as written"; exit 1; }
build/host/oldschool build/host
# RECESS (docs/RECESS.md): the same files with -DRECESS and recess/; recess/module.cfg must list every one of them
want=$(cd src && ls *.c | sed 's|^|../src/|' | sort | tr '\n' ' ')
have=$(sed -n 's/^sources *= *//p' recess/module.cfg | tr ' ' '\n' | grep . | sort | tr '\n' ' ')
[ "$want" = "$have" ] || { echo "run_host.sh: recess/module.cfg's sources are not src/*.c"; echo " want: $want"; echo " have: $have"; exit 1; }
for f in "$P"/src/*.c "$P"/recess/*.c; do
    cc -std=c99 -O2 -fsyntax-only -Wall -Wextra -Werror -Wdouble-promotion -Wfloat-conversion -Wno-unused-function \
       -Wno-missing-field-initializers -DRECESS -I"$INC" -I"$P/src" -I"$P/recess" "$f"
done
cc -std=c99 -O2 -Wall -Wextra -Wno-unused-function -Wno-missing-field-initializers -I"$INC" -I"$P/src" -I"$P/recess" \
   -DOSS_TEST -DRECESS -o build/host/recess tests/recess_host.c "$P"/src/*.c "$P"/recess/*.c -lm
cc -std=c99 -O2 -w -I"$INC" -Isrc -Irecess -DOSS_TEST -DRECESS -o build/host/recess-plain tests/recess_host.c src/*.c recess/*.c -lm
OSS_TEXTS=1 build/host/recess > build/host/texts-recess.txt
OSS_TEXTS=1 build/host/recess-plain > build/host/texts-recess-plain.txt
cmp build/host/texts-recess.txt build/host/texts-recess-plain.txt || { echo "run_host.sh: RECESS's packed texts do not read back as written"; exit 1; }
build/host/recess build/host
python3 - <<'PY' 2>/dev/null || true
from pathlib import Path
from PIL import Image
for p in sorted(Path("build/host").glob("*.ppm")):
    Image.open(p).resize((480, 480), Image.NEAREST).save(p.with_suffix(".png")); p.unlink()
PY
