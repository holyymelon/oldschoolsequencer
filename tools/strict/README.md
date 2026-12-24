# The render as an FM-1 times it

CI's emulator run (fm1-live, its JIT) counts instructions, not what they cost: the FM-1's flash cache (32 KB, ~300
cycles a miss), its taken branches and calls. fm1-emu's strict mode does count them, and is what these tools run:
the firmware from the branch `builds`, headless, with a key script, and fm1-dock's render log at the end.

Build ossbench once (fm1-emu's machine without its GUI and audio crates, so it builds offline):

    git clone https://github.com/joakimeriksson/fm1-emu
    mkdir ws && cp -r fm1-emu/crates/fm1-core fm1-emu/crates/fm1-isa fm1-emu/crates/fm1-soc ws/ && cp -r tools/strict/ossbench ws/
    printf '[workspace]\nresolver = "2"\nmembers = ["fm1-core", "fm1-isa", "fm1-soc", "ossbench"]\n[workspace.package]\nversion = "0.5.1"\nedition = "2021"\nlicense = "MIT"\n[profile.release]\nopt-level = 3\n' > ws/Cargo.toml
    (cd ws && cargo build --release -p ossbench)     # (ossbench's Cargo.toml: its paths are ../fm1-core, ../fm1-soc)

Then, with the firmware and its symbols from `builds` (`oldschool.fwsc`, `oldschool.syms`, `oldschool-module_02200000.syms`):

    OSSBENCH=ws/target/release/ossbench FM1_DOCK=../fm1-dock OSS_SERIES=1000 tools/strict/run.py STRESS 21500 strict
    OSS_SERIES=4000 tools/strict/run.py KIT_HEAVY 92000 strict          # LANES, four busy lanes (~4 min)
    OSS_PROF=prof.txt OSS_PROF_FROM=15500 tools/strict/run.py STRESS 19000 strict
    FW_SYMS=oldschool.syms tools/strict/prof.py prof.txt oldschool-module_02200000.syms 25
    OSS_HEAVY=95 OSS_PROF=prof.txt OSS_PROF_FROM=69000 tools/strict/run.py RECESS_FX 81000 strict recess.fwsc
    BASE=... FW_SYMS=recess.syms tools/strict/prof.py prof.txt.heavy recess-module_02200000.syms 25
        # OSS_HEAVY: both cores while core 0 renders, prof.txt.render every block, prof.txt.heavy the blocks over 95 %
        # (BASE: as run.py prints it; the module's code: recess-module.dis.gz)
    OSS_SERIES=2000 tools/strict/run.py RECESS_BUSY 32000 strict recess.fwsc   # RECESS: 16 busy lanes
    OSS_SERIES=4000 tools/strict/run.py RECESS_FX 88000 strict recess.fwsc     # and FX (PLAY at 67 s: read from 68 s)
    OSS_POKE=... (the same, with everything on: each lane's FILTER BAND at 60, RESONANCE 100, DELAY and REVERB 60; the bus's
    COMPRESS 80, DRIVE 60; PUMP 80; MACROS DECAY +50, TONE -50, SPACE 50, CRUSH 60; all 16 lanes thrown; RESLICE held:
    the bytes of `lanes`, `rcs`, `throw_mask` and `perf` from recess-module_02200000.syms)

`OSS_SERIES` prints the worst block of each window (% of a block's time: past 100 the audio breaks up) and the
flash cache's misses. `prof.py` attributes each core's cycles to functions (`RAM:` the module's .ram_text). The
render's own code, its effects and the sharing between the cores live in .ram_text (16 KiB, nearly full); the
voices (`voice_run`, 20 KB) and the rest run from the flash.

Where it stood (worst 2-4 s window of strict blocks; "before": the build before the cores shared by cost; now: 2c355ca):

| set | before | now |
|---|---|---|
| the demo, playing | 106-155 %, ~100 overruns in 6 s | 53-68 %, none |
| the drum machine, 4 lanes x RATCHET ECHO GRACE GHOSTS, with the demo (KIT_HEAVY) | 172-185 %, ~50 overruns a second | up to 90 %, none |
| HOME > GENERATE, 8 tracks, COMPLEX 100, DENSITY 70: IDM / TECHNO / ACID / RANDOM | | 86-95 (2b5c962) / 88-99 / 86-98 / 81-95 %, 0-1 overruns in 18 s |
| the same, AMBIENT (swarms, resonators, textures) | 95-106 %, 11 overruns | 89-111 %, 2 overruns in 20 s (2b5c962: the guard sooner) |
| the same, AMBIENT as LANES (8 synth lanes' loops, a HOLD drone, a pad; GEN_AMBIENT) | 95-119 %, 605 overruns in 30 s (a21c9ec: six engines, the flash cache missing 30 % of the time) | 79-99 %, none in 30 s (30d688d: three engines; swarms of 3 or 5; the lanes' notes on 5 of the ten at most, 4 and 3 as the load eases); 64-92 %, none in 42 s (fc6bc4c: no drums, the HOLD drone one of the ten); the pad on whole chords, a voice each: 71-112 %, 178 in 42 s (6331108); on SWARM's CHORD, one voice a chord: 72-96 %, none in 42 s (bfdca87) |
| the same, IDM with ENDLESS every 4 bars | | 86-100 %, 1 overrun |
| STRESS (HARMONY, ECHO, CHORDS on a SWARM, the kit, MIDI out, ENERGY full, BURST held) | | 99-113 %, a few overruns |
| RECESS: all 16 lanes busy (RECESS_BUSY: 74 hits a bar, `recess.fwsc`) | | 80-84 %, none in 20 s (bdf63ca) |
| RECESS: the same, lanes 1-4 with RATCHET, ECHO, GRACE, GHOSTS (RECESS_FX) | | 83-87 %, none in 18 s (bdf63ca) |
| RECESS after step 7 (patterns, locks, the new drums, filter, bus, PUMP, MACROS, RESLICE kept): RECESS_BUSY | | 87-89 %, none in 20 s (5bf5c75) |
| the same, RECESS_FX | | 88-91 %, none in 20 s (5bf5c75) |
| RECESS_BUSY with everything on (above) | | 92-95 %, 0-1 overruns (101 % as PLAY starts) (5bf5c75) |
| RECESS_FX with everything on | | 91-100 %, none in 20 s (5bf5c75; 12 overruns before the lanes not sums were mixed on both cores) |
| RECESS with its drum machines (a fresh start: the MICRO kit, 8 kinds of machine): RECESS_BUSY | | 82-86 %, none in 20 s (6afed1c); 59-63 % (ad1d275) |
| the same, RECESS_FX | 97-107 %, 4 overruns (c845baf) | 89-97 %, none in 20 s (3efe8ed); 88-94 %, none in 16 s (2ec2154); 70-74 % (ad1d275) |
| the same, everything on | 113-125 %, 72-145 overruns (c845baf) | 104-108 %, about one a second (3efe8ed; the classic kit poked in, the same build: 93-102 %, 1); 100-106 %, 4 in 16 s (2ec2154); 92-95 %, none (ad1d275) |
| RECESS with the machines' page 4 (MODELs, 42 new sounds; the MICRO kit as before): RECESS_BUSY | 59-67 % (ad1d275, measured again beside it) | 65-70 % (f2a6c42); 64-69 %, none in 20 s (2f3baa3: the new parts cost nothing when off). The flash cache's misses 7.7 % of the time then, 12.9 % now: the machines' code is bigger |
| the same, RECESS_FX | | 75-78 %, none (2f3baa3) |
| the same, everything on | 90-94 % (ad1d275, again) | 90-97 % (f2a6c42); 89-95 %, none (2f3baa3) |
| each new MODEL's heaviest (16 lanes of it, DECAY 127, pages 3 and 4 up: the weights as they were) | | HATS GLASS 92, BELL 90, CHIP 78, PULSE 79, METAL with TAIL 87; SNARE GATED 86, TRASH 87; CLAP CROWD 80, PALM 80; KICK SKIN 93, FM 94, FOLD 95; SHAKER BELLS 74, SEEDS 74; CYMBALS GONG 87, TRASH 88; TOM HOLLOW 77, ELECTRO 72; PERC MODAL 91, TICK 92 %; none over (2f3baa3) |
| the MUTANTs, 16 lanes of one (WILD 127, LOCK 0: each hit new; DECAY 127) | HATS GLASS 87-90, PERC MODAL 84-91 % (d02ef5b) | MUTANT HATS ANY 84-93, GLASS 87-95; MUTANT PERC ANY 85-93, MODAL 85-95 %; none over (d02ef5b: a hit's knobs worked out as it begins; fbc7d2d, each block: up to 98) |
| BASS, 16 lanes of one model (HOLD on, DECAY 127) | | REESE 85-91, ACID 82-88, FM 83-89, 808 79-84 %; none over (dec3b13) |
| NOISE FX, VOX, GLITCH, 16 lanes of one (DECAY 127; GLITCH WILD 127, LOCK 0) | | CRACKLE 66-68, IMPACT 70-73, ZAP 67-71; VOX CHOIR 69-71, SH 71-74; GLITCH ANY 73-78 %; none over (449b55a) |
| GRAINS gone (OLDSCHOOL) and RESLICE (RECESS), the fourth send bus with them, both firmwares (7902216, before: 4c9c40b) | GEN_IDM 81-103 %, 2 overruns in 32 s; GEN_AMBIENT 91-98 % steady, 100 as GENERATE builds (1); RECESS_BUSY 65-69 % | GEN_IDM 84-102 %, 1 overrun; GEN_AMBIENT 82-90 % steady, 100 as GENERATE builds (1); RECESS_BUSY 65-69 %. RAM free: OLDSCHOOL 28.7 KB (was 3.7), RECESS 48.8 KB (was 4.3); RAM code free: 2.0 KB (was 0.3), 0.9 KB (was 0.6) |
| OLDSCHOOL's new engines and filters (WEST COAST, PHASE DISTORTION, ORGAN; LADDER, COMB, NOTCH; RING + FM: the old sounds on their old loop, the new parts in one of their own, 27bcc78; before: 2fb0156) | GEN_IDM 82-99 %, none in 32 s; GEN_AMBIENT 88-96 % steady, 1 as GENERATE builds; the demo 66-82 % | GEN_IDM 79-103 %, 2 overruns as GENERATE builds; GEN_AMBIENT 83-93 % steady, 1 as it builds; the demo 68-84 %. (With them all in the one loop: GEN_IDM 82-106 %, 7 overruns, the flash cache's misses 17-28 % of the time) |
| OLDSCHOOL's step locks, conditions and retrigs (6004b64; before: 41cb048, SEQ > WRITE) | GEN_IDM 68-108 %, 8 overruns in 32 s (as GENERATE builds), the flash cache's misses 24-27 %; GEN_AMBIENT 82-90 % steady, 102 at 12 s (1) | GEN_IDM 66-109 %, 12 overruns (the same moments), misses 21-24 %; GEN_AMBIENT 84-93 % steady, none. (First, with the voice's locks in its own loop and each step's schedule called: 71-109 %, 12; misses 27-29 %) |
| GENERATE's styles, their own parts and a BEAT (the classic drums back in OLDSCHOOL, a kit's drum choking its last; before: 6004b64), 8 tracks, COMPLEX 100, DENSITY 70 | first, every sound of a style's on its own engine: GEN_TECHNO 97-110 %, 26 overruns in 20 s; GEN_ACID 112-132 %, 171; GEN_BREAKS 129; GEN_IDM 105-131 %, 123 (no BEAT: ACID 105-130 %, still: the parts, not the drums) | three engines a style, the stabs triads in TECHNO, ACID, BREAKS, rolls IDM's only: GEN_TECHNO 91-99 %, GEN_ACID 87-98, GEN_DUB 88-97, GEN_HOUSE 84-98, GEN_LOFI 81-91, GEN_AMBIENT 70-100, none; GEN_IDM 92-106 %, 2 (misses 20-21 %); GEN_BREAKS 94-114 %, 8 (as it builds; jungle's swarms) |
| SONG ON: GENERATE's sections (GEN_SONG_TECHNO, GEN_SONG_BREAKS: 76 s, through INTRO, A and into B; COMPLEX 100) | | TECHNO: INTRO 67-71 %, A and B 93-101 %, 5 overruns (4 as GENERATE builds); BREAKS: INTRO 68-71 %, A and B 91-106 %, 11 |

The drum machines: what a machine kit cost over the classic kit was mostly the flash cache (misses 11-14 % of the
time, the classic kit's 8 %): each kind of machine is code fetched again every block (everything on, a kit of two
kinds: 103 %, of eight: 122 %, c845baf). HATS and CYMBALS now share one loop, KICK, TOM and PERC another, SNARE its
own, and a machine's lane filter, all in .ram_text (16128 of 16384 B; SNARE's and the filter back in the flash since,
for the effects). The voices' room is weighed by each sound's
cost, measured with 16 lanes of one sound held long (`OSS_POKE` the lanes' sound bytes): a classic voice ~5 % of a
block, KICK, SHAKER, CLAP, PERC ~3.7, HATS 5.2, SNARE and TOM ~5.6, CYMBALS ~8. Moving code between the flash and
the RAM shifts the misses a point or two either way (where functions land in the cache).

Where a heavy block's time goes (`OSS_HEAVY`, RECESS_FX, the blocks over 80 %, 9af7f2c): core 0, which decides
whether a block is late: the drum voices 29 %, the effects 25 % (the chorus a fifth of them, sent nothing), the
voices' bookkeeping 19 % (copying 16 lanes' sounds every 16 samples ~6 %), the sequencer's step ~10 %, the dock's
key scan at 10 kHz ~5 %. Core 1 waits ~40 % of core 0's render: what core 0 does alone before and after the voices
(the sequencer, the bookkeeping, the mix), so cutting that pays in full, the voices or the effects about half. Since
(2ec2154): the effects 19 %, the bookkeeping 15 %. Most of what was left was paid every 16 samples (BLK): each
voice's setup, the bookkeeping, the modulators. So RECESS's voices run 64 samples at a time (ad1d275), each note from
its own sample in them: a block's render ~20 % less, the flash cache's misses halved (8.5 % of the time), core 1
waiting 26 % of core 0's render (40 %). On an FM-1 a divide costs about two adds (fm1-emu's cost table, measured):
not worth trading for more sums.

The blocks that go over are the ones where most voices sound at once (a step's new notes over the last ones'
tails): the voices (`voice_run`) are about half of all the work, the effects most of the rest.

## Layout: which routines share the flash cache

`first =` in src/module.cfg puts the render's hot routines side by side at the image's front, in an order that keeps them off
each other's cache lines. The order fits one build: 256 bytes more in the voices (24 December, the mirrored wavetables) cost
the same demo 8 points, and the search below more than won them back. After a change that makes the render heavier for no
reason of its own:

1. Take a CI build's files into a folder; build ossbench with the cache's trace by 16 bytes: in fm1-soc/src/lib.rs,
   `XipCache::access` pushes `(addr >> 4) as u16` to a list when it is neither of the last two, and ossbench writes it out.
2. Run busy scripts with it (SONG_50_TECHNO, _TECHNO_1, _HOUSE, _BREAKS, _IDM, GEN_ACID, GEN_50_TECHNO, RUN), 1.2 s of each from
   18 s in; keep every fifth of 827 equal parts as Q<script>.bin in the folder.
3. `gcc -O3 tools/strict/layout_sim.c -o FOLDER/layout_sim; LIM=2700 python3 tools/strict/layout.py FOLDER`: the last order
   is TOP. The module's code must be the same as in the build traced.
