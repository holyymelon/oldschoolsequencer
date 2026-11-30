#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build and run the module on this computer: build/host/oldschool.wav.
#   tests/run_host.sh [path to fm1-dock, for hb_module.h]   (default: ../fm1-dock)
set -e
cd "$(dirname "$0")/.."
DOCK="${1:-../fm1-dock}"
INC="$DOCK/firmware/dock"
[ -f "$INC/hb_module.h" ] || { echo "run_host.sh: no hb_module.h in $INC (give the path to fm1-dock)"; exit 1; }
mkdir -p build/host
# the module alone, as strict as the FM-1 needs: no double anywhere, no silent float conversions
cc -std=c99 -fsyntax-only -Wall -Wextra -Werror -Wdouble-promotion -Wfloat-conversion -Wno-unused-function -Wno-missing-field-initializers \
   -I"$INC" -Isrc src/oss.c
cc -std=c99 -O2 -Wall -Wextra -Wno-unused-function -Wno-missing-field-initializers -I"$INC" -Isrc -o build/host/oldschool tests/host_render.c
build/host/oldschool build/host/oldschool.wav
