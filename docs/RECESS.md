# RECESS: the plan

**Goal:** a drum sequencer firmware for the M-VAVE FM-1, in OLDSCHOOL's style (dense, Game Boy screens, modules
that change the pattern), built from this repo. One FM-1 runs OLDSCHOOL, another runs RECESS; linking the two is
for later.

## Decisions

| Decision | Choice |
| --- | --- |
| Where | This repo, its own build: `recess/` (module.cfg, RECESS's own code), sharing `src/` with OLDSCHOOL (`-DRECESS`) |
| Name | RECESS |
| Link between FM-1s | Later |
| Prototype | Straight to firmware |

## Lanes, keys, pages

| | |
| --- | --- |
| Lanes | **16**, the one you work on chosen with ALGORITHM |
| Black keys 1-8 | Mute lanes 1-8; SEL held: lanes 9-16. Held a second: SOLO (as OLDSCHOOL) |
| Mutes | Queued to the next bar (they blink on the grid until they land; pressed again: cancelled) |
| Black key 9 | Held: FILL. SEL + 9: one bar of fill |
| Black key 10 | PADS on or off: the 16 white keys hit the 16 lanes; REC records them, quantized, velocity from the keys |
| Black key 11 | The SONG page |
| ARP | PATTERN: held + a white key queues that pattern; SEL too: at once |
| FX held | The perform layer. FX + white key 1-16: that lane goes to the delay while held (GLO > THROW: DELAY, REVERB or BOTH). FX + black key: mute at once. FX tapped alone opens FX |
| OCT- / OCT+ | The 16-step pages of a lane (up to 64 steps) |
| HOME | GRID (all 16 lanes), PERFORM, MACROS, SCENES, SONG, GENERATE |
| SEQ | The lane's steps, locks, conditions, retrigs |
| EDIT | The lane's modules |
| FX | The lane's FX modules |
| LFO | Modulators |
| ENV | The drum: model, its knobs, filter, choke, mix, PUMP amount, MACROS ON or OFF |
| GLO | Settings, effects, drum bus, PUMP, THROW, RESLICE's ORDER |

## Patterns and song

| | |
| --- | --- |
| Patterns | 16 per set; 3 sets saved |
| Lanes | 1 to 64 steps each, own length and speed |
| Storage | Patterns as hits (and their locks); sounds per set |
| SONG | Patterns in order, each for so many bars |

## Steps

| | |
| --- | --- |
| Locks | Any sound knob, per step: hold steps + turn |
| Conditions | FILL, NOT FILL, FIRST, NOT FIRST, PREVIOUS, NEIGHBOUR, A:B |
| Retrig | Per step: COUNT, RATE, FADE |
| Not per step | The drum model |

## Sound

| | |
| --- | --- |
| Voices | 12 at once; past that the quietest is cut |
| Drum models | OLDSCHOOL's kit, plus hand percussion (SHAKER, CONGA, BONGO, CLAVE, TAMBOURINE), machine classics (909 hats and ride, 808 boom kick, a Linn-ish snare), acoustic-ish (brush snare, felt kick, ride bell, a physical tom) |
| Filter | Per lane: TYPE (LOW, HIGH, BAND), CUTOFF, RESO; skipped when fully open; lockable |
| Chokes | Groups A-D |
| Layering | None |
| Drum bus | COMPRESS, DRIVE, ATTACK, MIX |
| PUMP | GLO > BUS: SOURCE (a lane, or a steady quarter pulse), DEPTH, RELEASE; each lane its own PUMP amount |
| Effects | DELAY, REVERB, CHORUS; PERFORM's held STUTTER, REVERSE, HALF and RESLICE. No GRAINS, no SHIMMER |
| RESLICE | Its own buffer: 2 s at 22 kHz, 8-bit (44 KB): a whole bar at 120 BPM and up, two beats slower. Held on PERFORM: the slices replay re-ordered in time (GLO > ORDER: SHUFFLE, BACKWARDS, STEPS, DICE); let go, it snaps back. If RAM runs short it shares STUTTER's buffer instead |

## Performing

| | |
| --- | --- |
| PERFORM | As OLDSCHOOL: ENERGY, STEER, WEATHER, HEARTBEAT; white keys: the held actions |
| MACROS | DECAY, TONE (every lane's cutoff), SPACE (the sends), CRUSH; every lane unless its MACROS is OFF; REC + turn writes the moves as locks |
| SCENES | 4 per set, as OLDSCHOOL's: A, B and FADE between them. A scene holds the sounds, filters, mix, mutes and module knobs. Patterns switch on their own; a step's lock wins over the faded value |

## Modules

Every lane has a stack, as OLDSCHOOL's tracks.

| | |
| --- | --- |
| Rhythm | All 19 |
| Pitch (tuning) | STEPS, RANDOM, TURING, DRUNK, FOLLOW |
| FX | CHANCE, MUTATE, RULES, PATH, ROTATE, MIRROR, RATCHET, ECHO, HUMAN, GRACE, SHUFFLE (and its CHOP mode: breaks), DYNAMIC, MERGE, TIDES, GHOSTS, PHASE, ERODE, WARP, XY, DUCK, GROOVE (and new feels), REPEAT, HOCKET, ACCENTS, SPEED, CLIMB, FORM, SHIFT, STRUM |
| New (RECESS only, at first) | FILL, BREED (its LIKE on a page of its own, SEL + PRESETS), RECALL, SPROUT, WANDER, PREY, FLOCK, TERRITORY (partners with WITH: a lane, ALL or half), STYLE (learns the lane's written steps) |
| Dropped | CANON, REPLY, CHORDS, TONNETZ, MARKOV, SHADOW, ENDLESS, GROW, CHAOS, BYTES, EVOLVE, LISTEN, VOICE, BASSIST, COUNTER, MOTIF, SHEPARD, TENSION, GRAVITY, TWELVE; SCALE, WEIGHTS, ARP, CONNECT, KEYED, HARMONY. STYLE and SPROUT start from MARKOV's and GROW's code |
| GENERATE | HOUSE / TECHNO, BREAKS / JUNGLE / DNB, HIP HOP / LO-FI, IDM / GLITCH |

## Room (fm1-dock's limits)

| | OLDSCHOOL | RECESS |
| --- | --- | --- |
| Flash (the app slot, 581,564 B) | 577 KB | measured in step 1 (docs below) |
| Module RAM (278,528 B) | about 4 KB free | frees the 8 synth tracks, GRAINS, SHIMMER; RESLICE takes 44 KB of that |
| RAM code (16 KiB) | nearly full | the synth engines' share goes to the drum voices |

## Build order

1. The repo: `recess/`, CI builds both firmwares; RECESS boots to an empty 16-lane grid; the room measured.
2. Lanes, the grid, the pages, mutes (queued), PADS, the voice limit; a CPU check.
3. Patterns, the queue, SONG, 3 sets.
4. Locks, conditions, retrigs.
5. Drum models, filter, chokes, bus, PUMP.
6. Drum modules and GENERATE.
7. MACROS, SCENES, throws, RESLICE.
8. Guide and polish.
