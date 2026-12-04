#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# prof.py OSS_PROF-FILE MODULE.syms [N]: each core's cycles by function (BASE: as run.py prints it, the module + 0x100)
# the dock's own symbols: FW_SYMS (oldschool.syms from the builds branch)
import sys, bisect, collections, os
BASE = int(os.environ.get('BASE', '0x02034100'), 16)
syms = []
for ln in open(sys.argv[2]):
    p = ln.split()
    if len(p) >= 6 and p[2] == 'F' and p[3] == '.text': syms.append((int(p[0],16) - 0x02200000 + BASE, int(p[4],16), p[5]))
    elif len(p) >= 6 and p[2] == 'F' and p[3] == '.ram_text': syms.append((int(p[0],16), int(p[4],16), 'RAM:' + p[5]))
    elif len(p) >= 5 and p[1] in ('g','l') and p[2] in ('F',) : pass
syms.sort(); starts=[s[0] for s in syms]
host = []
for ln in open(os.environ.get('FW_SYMS', 'oldschool.syms')):
    p = ln.split()
    if len(p) >= 6 and p[2] == 'F': host.append((int(p[0],16), int(p[4],16), 'dock:'+p[5]))
host.sort(); hstarts=[s[0] for s in host]
def name(pc):
    i = bisect.bisect_right(starts, pc) - 1
    if i >= 0 and syms[i][0] <= pc < syms[i][0] + syms[i][1]: return syms[i][2]
    i = bisect.bisect_right(hstarts, pc) - 1
    if i >= 0 and host[i][0] <= pc < host[i][0] + host[i][1]: return host[i][2]
    return 'other:%07x' % (pc >> 8 << 8)
tot = collections.Counter(); by = [collections.Counter(), collections.Counter()]
for ln in open(sys.argv[1]):
    c, pc, w = ln.split(); c=int(c); w=int(w); by[c][name(int(pc,16))] += w; tot[c] += w
for c in (0, 1):
    print(f"== core {c}")
    for n, w in by[c].most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 25): print(f"{100*w/tot[c]:5.1f}%  {n}")
