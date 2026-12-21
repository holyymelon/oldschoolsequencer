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
| HOME | GRID (all 16 lanes), PERFORM, PATTERNS, SCENES, SONG, GENERATE, DICE, MACROS |
| SEQ | The lane's steps, locks, conditions, retrigs |
| EDIT | The lane's modules |
| FX | The lane's FX modules |
| LFO | Modulators |
| ENV | The drum: model, its knobs, filter, choke, mix, PUMP amount, MACROS ON or OFF |
| GLO | Settings (PRESETS: START FRESH), drum bus, MIXER, effects, PUMP, THROW, KEY |
| HOME, SEQ, EDIT, ENV, GLO held | Its pages as a list, a white key each: straight there (let go untouched: stay); a black key lists another section's (1 HOME, 2 SEQ, 3 EDIT, 4 FX, 5 LFO, 6 ENV, 7 GLO). A section opens where you left it (ENV: each lane's own; EDIT: on the CHAIN). Under the header: the page's name, the next one's, which of how many |
| SEL + GLO | HELP: the screen you're on, in full (on EDIT and FX the module's whole text and its knobs; over PICK, the highlighted one's). PRESETS scrolls; a button closes it |

## Patterns and song

| | |
| --- | --- |
| Patterns | 16 per set; 3 sets saved |
| Lanes | 1 to 64 steps each, own length and DIVIDER (1/4, 1/3, 1/2, 2/3, 1 to 8, 12, 16, 24, 32). SEL + STEPS: twice as long, the steps copied after; left: half |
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
| GLO > MIXER | The 16 lanes as strips: a meter, LEVEL (or PAN or a send); the knobs move four lanes at once: PRESETS picks LEVEL, PAN, DELAY, REVERB or CHORUS, ALGORITHM which four (past the last: the returns). A white key mutes its lane at once (held a second: SOLO, again: all back). Under them the returns, the mix going out and the guard |
| The guard | Always on: the whole mix held louder than -9 dB (over a third of a second) is turned down to -9 dB, its sound as it was; no peak past -1 dB (as OLDSCHOOL) |
| Voices | Weighed by what each costs (measured in fm1-emu's strict mode): room for 48 units at once; KICK, SHAKER, CLAP, PERC 3; HATS 4; SNARE, TOM 5; CYMBALS 6; a LAYER 1 more. 16 kicks fit, 9 snares. Past that, the quietest tails are cut, then softer fresh hits |
| Drum machines | 14 synthesised machines, each with 12 or 13 knobs of its own (most a MODEL that changes how it's made; the two MUTANTs and GLITCH a new sound every hit; BASS and VOX play notes) and 172 sounds between them (below) |
| Classics | Gone: the 24 older drums (OLDSCHOOL's kit and the 13 added for RECESS) clipped. A set kept with them loads each as the machines' nearest sound, its mix and steps kept (KICK: ROUND KICK, COWBELL: COWBELL, CONGA: LOG DRUM ...: recess/rcs_mach.c UNCLASSIC) |
| Filter | Per lane: TYPE (LOW, HIGH, BAND), CUTOFF, RESO; skipped when fully open; lockable |
| Chokes | Groups A-D |
| Layering | One LAYER per lane, under any drum: BODY, NOISE, CLICK or METAL, with LEVEL, TUNE, DECAY |
| Drum bus | COMPRESS, DRIVE, ATTACK, MIX |
| PUMP | GLO > BUS: SOURCE (a lane, or a steady quarter pulse), DEPTH, RELEASE; each lane its own PUMP amount |
| Effects | DELAY, REVERB, CHORUS; PERFORM's held STUTTER, REVERSE, HALF. No GRAINS, no SHIMMER |
| RESLICE | Gone (16 December 2026, not used): its 44 KB buffer back as free RAM, PERFORM's white key 10 and GLO > THROWS' ORDER with it. A set's ORDER byte is kept, unread |

### The drum machines

DRUM's list is the 14 machines (the older CLASSIC drums are gone). Each
machine's knobs: page 1 DRUM and the first three, page 2 the next four, page 3 the last, VELOCITY (how much a harder hit
changes the sound: brighter, snappier, a little longer) and two more, page 4 its MODEL (HATS and CYMBALS: their TYPE, on
page 2, has 8) and what shapes it. Then LAYER, FILTER, MIX, FX and GROUP, as every lane. A MODEL changes how the sound
is made, not just its level or length; pages 3 and 4 at 0 are each machine's sound as it was before them.

| Machine | Knobs (pages 1-2; 3-4) | Models | Sounds |
| --- | --- | --- | --- |
| HATS | TUNE, DECAY, COLOUR, TYPE, METAL, NOISE, RESONANCE, ATTACK; CHICK, TAIL, GRIT, SWEEP | TYPE: METAL, NOISE, RING, FM, CHIP, BELL, PULSE, GLASS | TIGHT HAT, CRISP HAT, DUST HAT, FM TICK, SOFT HAT, PEDAL HAT, OPEN HAT, WASHY OPEN, SIZZLE, CHIP HAT, BIT HAT, BELL HAT, PULSE HAT, GLASS OPEN, ZIP OPEN, DIRTY HAT |
| SHAKER | LENGTH, GRAINS, COLOUR, SHAKES (1-4), SPACING, ACCENT, SHELL, RESONANCE; LOOSE, SWELL, BEAD, SPREAD | SAND, SEEDS, BELLS | SHAKER, TINY SHAKE, MARACA, SAND, BEADS, CABASA, GOURD, RATTLE, SEEDS, SLEIGH, JINGLE, SWELL SHAKE, LOOSE HAND |
| CYMBALS | TUNE, DECAY, COLOUR, TYPE, SIZE, BELL, WASH, SHIMMER; STICK, TAIL, GRIT, DIP | TYPE: SPLASH, BELL, CHINA, RIDE, CRASH, GONG, SIZZLE, TRASH | TINY SPLASH, SPLASH, BELL TINK, RIDE BELL, CHINA, RIDE, MICRO CRASH, DARK WASH, CRASH, GONG, RIVET RIDE, TRASH HIT, STICK RIDE |
| SNARE | TUNE, DECAY, SNARES, SNAP, TENSION, RATTLE, COLOUR, RING; WIRE LOW, ROOM, SHELL, GRIT, CHARACTER | ACOUSTIC, ELECTRO, GATED, TRASH, REVERSE, CHIP, BRUSH, RIMSHOT | SNAPPY, TIGHT SNARE, FAT SNARE, RIMMY, BRUSHED, PICCOLO, GHOST, ROOM SNARE, SYNTH SNARE, GATED SNARE, TRASH SNARE, STEEL SNARE, THICK SNARE, REVERSE, SUCK SNARE, CHIP SNARE, NES NOISE, BRUSH TAP, BRUSH SWEEP, RIMSHOT, CROSS STICK |
| KICK | TUNE, DECAY, DROP, SPEED, CLICK, SHAPE, BOOM, TIGHT; BEND, ATTACK, GROWL, BEATER, CHARACTER | SINE, FM, SKIN, FOLD, SYNC, HARD, RUMBLE, CHIP | ROUND KICK, PUNCH KICK, SUB KICK, CLICKY, SOFT KICK, DIST KICK, FM KICK, SKIN KICK, FOLD KICK, BENT KICK, SOFT THUD, GROWL KICK, SYNC KICK, SYNC ZAP, HARD KICK, GABBER, RUMBLE, DEEP RUMBLE, CHIP KICK, CHIP BLIP |
| CLAP | DECAY, COLOUR, CLAPS (1-6), SPREAD, TAIL, RESONANCE, TUNE, ROOM; LOOSE, BURST, PALM, HANDS | ANALOG, CROWD, CLEAN | CLAP, TIGHT CLAP, BIG CLAP, FINGER SNAP, CROWD, APPLAUSE, CLEAN CLAP, PALM CLAP, LOOSE CLAP |
| TOM | TUNE, DECAY, DROP, SPEED, SKIN, SHAPE, RING, CLICK; HEAD, BEND, GROWL, MODES | SKIN, ELECTRO, HOLLOW | LOW TOM, MID TOM, HIGH TOM, SYNTH TOM, FLOOR TOM, ELECTRO TOM, SLIT DRUM, TUBE TOM, LOG DRUM, BENT TOM |
| PERC | TUNE, DECAY, RATIO (0.5-11), DEPTH, DROP, SPEED, NOISE, SHAPE; CLICK, COLOUR, OVERTONES, RATIO 2 | FM, MODAL, TICK | RIM, WOOD, COWBELL, BLIP, CLAVE, BELL, ZAP, KNOCK, MARIMBA, WOOD BLOCK, CHIME, TICK, RING TICK, CLICK RIM |
| MUTANT HATS | WILD, LOCK, KEEP, TUNE, DECAY, COLOUR, TYPE, METAL; NOISE, RESONANCE, ATTACK, GRIT, TAIL | TYPE: ANY (each hit its own) or HATS' 8 | MUTANT HAT, DRIFT HAT, CHAOS HAT, FOUND HAT, GLASS SPRAY, CHIP RAIN, TICK SWARM, DUST CLOUD, BENT OPEN, RUST HAT, RING SPRAY, BELL SHIMMER |
| MUTANT PERC | WILD, LOCK, KEEP, TUNE, DECAY, COLOUR, MODEL, RATIO; DEPTH, DROP, NOISE, SHAPE, OVERTONES | ANY, FM, MODAL, TICK | MUTANT PERC, DRIFT PERC, CHAOS PERC, FOUND PERC, WOOD SPRAY, METAL RAIN, CLICK SWARM, ZAP STORM, BELL GARDEN, KNOCK BOX, GAMELAN, BLIP CLOUD |
| BASS | MODEL, COLOUR, DECAY, HOLD, RESONANCE, ENV, GLIDE, DRIVE; SHAPE, SUB, CLICK, TUNE, ACCENT | SUB, 808, ACID, FM, REESE | SUB BASS, 808 BOOM, 808 DIST, ACID LINE, ACID SQUARE, SQUELCH, FM BASS, FM GROWL, REESE, DARK REESE, PLUCK BASS, DEEP SINE |
| NOISE FX | MODEL, LENGTH, COLOUR, TUNE, DECAY, DENSITY, NOISE, BODY; SWEEP, RESONANCE, DRIVE, CURVE | CRACKLE, IMPACT, ZAP | VINYL, FIRE, DUST, RAIN CRACKLE, BOOM, DOWNLIFTER, SUB DROP, DEBRIS, LASER, PEW PEW, RISING ZAP, ZAP BURST |
| VOX | VOWEL, TO, MORPH, START, HOLD, DECAY, COLOUR, BREATH; SIZE, VIBRATO, GLIDE, GRIT, TUNE | VOWEL: AH, EH, EE, OH, OO; START: H, T, K, SH | AH CHOP, OOH PAD, HEY, YEAH, TA TA, KA, SHH, ROBOT, CHOIR OO, GIANT, CHIPMUNK, VOCAL FRY |
| GLITCH | WILD, LOCK, KEEP, MODEL, TUNE, DECAY, COLOUR, RATE; CRUSH, JITTER, CHOP, DRIVE, SWEEP | ANY, BITS, BUZZ, MODEM, STUTTER | GLITCH, BIT NOISE, BUZZ JUMP, MODEM, STUTTER, ERROR, DATA, FAX, CRUSHED, CHOPPED, BROKEN, BLEEPS |

**The MUTANTs**: every hit a new sound, made from a seed: each knob moved from where it's set by up to WILD (DECAY and
TAIL only a little longer), TYPE or MODEL ANY picking its own, and what the page doesn't show (CHICK, SWEEP, the hats'
tones' spacing; PERC's SPEED, CLICK, RATIO 2 and its tones' spacing) too. KEEP STEPS: each step's sound as it was the
last pass, LOCK the chance it stays (100%: the same sounds bar after bar; 0: new every pass); KEEP ONE: one sound for
the lane, LOCK the chance the next hit keeps it. A key's hit is the lane's one. WILD 0: exactly HATS or PERC as set.
The sounds are kept with the set (SAVE), each mutant lane's 65 bytes.

**BASS**: a lane that plays notes, an octave under its steps' (a step's C3 is C2), one at a time. Its steps' notes come
from the steps (SEQ's NOTE, LENGTH, ACCENT, SLIDE) or its pitch modules (RANDOM, TURING, DRUNK, FOLLOW), and **GLO >
KEY** (ROOT, SCALE; C MINOR at first) pulls each to the nearest of its scale (CHROMATIC: as written; the drums never).
HOLD on: the step's LENGTH holds it, then DECAY (ACID); off: one shot (808). A SLIDE step glides into its note over
GLIDE without starting again; ACCENT opens the filter more and rings. With a BASS lane chosen (PADS off), the white
keys play it where they play the chosen lane (EDIT, FX, LFO, CHAIN): the key's notes from its root, an octave under
the first white key's C3 (CHROMATIC: as the keys are); held, it holds; REC writes the note on the nearest step, its
LENGTH as long as the key was held. MIDI out: its notes (as it sounds them) on GLO > MIDI's NOTES channel (2 at
first). THROWS and RESLICE's ORDER now share GLO > THROWS, so the KEY has a page.

**NOISE FX**: LENGTH in time (1/16 to 4 bars of the tempo), then DECAY. CRACKLE: pops at DENSITY, each ringing at its
own pitch (RESONANCE: how long), BODY their thump, NOISE a hiss, SWEEP under half fading over LENGTH, over half
swelling. IMPACT: a boom falling SWEEP's 36 semitones and a noise falling with it, DENSITY debris. ZAP: 1 to 4 zaps over
LENGTH (DENSITY), SWEEP's 48 semitones down (under half: up). CURVE: the sweep fast then slow, or slow then fast.

**VOX**: a voice singing its steps' notes as BASS plays them (GLO > KEY, the keys, SLIDE, HOLD; no octave down; MIDI on
NOTES' channel too): a saw for the throat (COLOUR dark to bright, BREATH air), three formants for the vowel (SIZE a
bigger or smaller throat), from VOWEL to TO over MORPH; START: H (air, then the voice), T and K (a burst), SH (a hiss);
VIBRATO comes in as it holds; GRIT every other period softer, a fry.

**GLITCH**: as the mutants, each hit from a seed (WILD, LOCK, KEEP; MODEL ANY each its own): BITS (a shift register's
noise, long or short), BUZZ (a pulse jumping pitch at RATE, JITTER how far), MODEM (two tones switching at RATE),
STUTTER (a blip again and again, SWEEP moving each); CRUSH, CHOP (never quite all), COLOUR, DRIVE.

On a lane's ENV, PRESETS opens PICK (README) on the 124 sounds, machine by machine (HATS, SHAKER, CYMBALS...: a black key each, a white key a sound); SEL + PRESETS picks a
kit for all 16 lanes: MICRO, DUB, GLITCH, WOOD, MUTANT
(none with a BASS: pick it on a lane's DRUM).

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

Measured by CI (`room.txt` on the builds branch):

| | Limit | OLDSCHOOL | RECESS, step 1 | RECESS, step 2 | Free now |
| --- | --- | --- | --- | --- | --- |
| Flash (the app slot, with fm1-dock) | 581,564 B | 577,248 B | 577,248 B | 564,960 B | 16,604 B |
| Module code | | 345,568 B | 346,256 B | 336,352 B | |
| Module RAM (data + bss) | 278,528 B | 274,564 B | 274,580 B | 213,044 B | 65,484 B |
| RAM code | 16,384 B | 15,604 B | 15,604 B | 11,932 B | 4,452 B |

Step 2 freed more than the step-1 estimate: one track instead of 8, 64 steps instead of 128 (every per-step
table halves), 2 spare voices instead of a pool of 10. RESLICE's own 44 KB buffer now fits with room to spare.

What step 1 expected RECESS could drop, from the symbol map (sizes measured unless marked *about*):

| RAM it frees | | RAM it needs | |
| --- | --- | --- | --- |
| GRAINS' buffer | 24,576 B | RESLICE's own buffer | 44,100 B |
| The 8 synth tracks | 21,776 B | 8 more lanes | about 9 KB |
| Track-sized scratch and undo | up to about 13 KB | The next pattern, queued | about 9 KB |
| The tracks' scenes | 4,644 B | Locks | about 4 KB |
| SHIMMER's buffer | 4,096 B | Scenes for 16 lanes | about 2 KB |
| 64 steps, not 128 (the step display) | 4,096 B | RECALL, the new modules | about 5 KB |
| SHADOW's memory | 2,048 B | | |
| Free now | about 4 KB | | |
| **In all** | **about 66-78 KB** | **In all** | **about 73 KB** |

(Step 1's estimate, before the lanes were made: kept for the record.)

| Flash it frees | | Flash it needs | |
| --- | --- | --- | --- |
| Wavetables | 20,480 B | 16-lane screens: grid, patterns, song, locks, conditions | about 25 KB |
| 7 synth engines, 49 sounds | about 23 KB | 14 drum models | about 15 KB |
| The chord modules (oss_chord.c) | about 12 KB | 9 new modules and their pictures | about 20 KB |
| 26 dropped modules and their pictures | about 30 KB | Filter, bus, PUMP, MACROS, RESLICE, throws | about 6 KB |
| The KEY, GRAINS, SHIMMER | about 9 KB | GENERATE's 4 styles | about 5 KB |
| Free now | 4,316 B | | |
| **In all** | **about 98 KB** | **In all** | **about 71 KB** |

RAM code: 780 B free; the per-lane filter and PUMP run from flash unless the engines' share frees room there.

## Decided while building (my calls, change any of them)

Steps 3-7 were built without stopping for questions; these are the choices made on the way.

| Step | Choice |
| --- | --- |
| 3 | A pattern is each lane's steps, length and divider; sounds, modules, mutes and scenes belong to the set |
| 3 | Queued patterns switch as the next bar begins, every lane from its first step; ARP + SEL + a key: at the next 16th, the lanes where they were |
| 3 | Stopped, a pattern switches at once |
| 3 | ARP tapped opens HOME > PATTERNS (in ORACLE's place); its white keys queue; SEL + a key copies, SEL + another pastes; SEL + OCT- held a second clears the playing one |
| 3 | SET (KNOB 1 on PATTERNS) picks which of the 3 sets SAVE keeps into and SEL (tapped there) loads; an empty set starts fresh. Power-on loads set 1 |
| 3 | ALL STEPS (KNOB 2 on PATTERNS) sets every lane's length at once |
| 3 | The song: up to 32 entries, each a pattern for 1-64 bars, round and round; PATTERN turned below 1 removes an entry; queuing by hand waits while the song plays |
| 3 | The patterns share 14 KB, kept as hits only (a full pattern, 1024 hits, takes 9 KB); a set takes up to 3 of the 9 flash banks |
| 3 | Your own sound slots (OLDSCHOOL's 48) are not in RECESS: the banks hold the 3 sets |
| 4 | Locks are set on ENV: its white keys become the chosen lane's steps (OCT: pages); hold steps, turn a knob; turned back to the lane's value, the lock goes. Up to 256 locks a pattern, kept with it |
| 4 | Held, ENV shows the step's sound as it will play; the drum model itself is never locked |
| 4 | Conditions and retrigs are on SEQ's new TRIG page: CONDITION, COUNT (2-8 hits), RATE (1/8 to 1/96, first 1/32), FADE (-100 to +100 %) |
| 4 | NOT PREVIOUS and NOT NEIGHBOUR were added beside PREVIOUS and NEIGHBOUR; lane 1's neighbour is lane 16; A:B runs 1:2 to 8:8 |
| 4 | FIRST: the lane's first pass since PLAY or since its pattern came in |
| 4 | The grid marks a hit's condition (a line under), retrig (a corner) and locks (a dot) |
| 5 | The 13 new drums: SHAKER, CONGA, BONGO, CLAVE, TAMBOURINE, 909 HAT, 909 RIDE (both 6-bit), 808 BOOM, 80S SNARE (gated, 8-bit; named for the era, not a maker), BRUSH, FELT KICK, RIDE BELL, SKIN TOM (three modes). Each has the same knobs: TUNE, DECAY, TONE, SNAP, PUNCH |
| 5 | Lane 16's spare is a SHAKER |
| 5 | A lane's ENV gains FILTER (FILTER: LOW, HIGH, BAND; CUTOFF; RESONANCE) and GROUP (CHOKE: NONE, A-D; PUMP %; MACROS) pages. The hats start in choke group A (replacing the old closed-cuts-open rule) |
| 5 | GLO > BUS (COMPRESS, DRIVE, ATTACK, MIX) and GLO > PUMP (SOURCE: a lane or QUARTERS; DEPTH; RELEASE 10-600 ms) take the KEY's and SHIMMER's GLO pages |
| 5 | PUMP ducks a lane's whole output (its sends too); each lane's PUMP starts at 100 %, DEPTH at 0 (off) |
| 5 | The host test writes `recess-drums.wav` (every drum, two loud and two soft hits) to the builds branch |
| 6 | The pickers: 23 rhythm modules (the 19 and BREED, SPROUT, WANDER, STYLE in a new group LIVING), 5 pitch, 34 FX (the 29 and FILL, RECALL, PREY, FLOCK, TERRITORY in a new group DRUMS). The dropped ones can't be picked; their code goes later if room is needed |
| 6 | BREED: WITH (a lane), MUTATE, EVERY, LIKE; later MIX (more of one parent), MOST (at most so many hits), THE ONE, CROSSOVER (a cut, half and half, step by step). LIKE is a knob on its second page (turned on, the child breeds on at the next pass, then it goes back off), not SEL + PRESETS |
| 6 | SPROUT: EVERY, MOST, WHERE (BEATS, OFFBEATS, ANYWHERE), SEED (ITS STEPS, ONE HIT); PRUNE (1-8 hits a pass), HOLD (passes at MOST before pruning), NEW SOFT (a new hit a quarter, a half, three quarters as loud, then grown), THE ONE (always). WANDER: MOVES, PULL, RANGE, EVERY; WAY (EITHER, LATER, EARLIER), KEEP (NONE, THE ONE, THE BEATS: they never move), RESET (all home every N passes), SOFTER (the strays, off their written steps). STYLE: MEMORY (1-4 steps), WILD, EVERY; THE ONE (always), KEEP (the chance a step stays as written) |
| 6 | FILL is an FX: KIND (ROLL, BUILD, SCATTER, RAMP), EVERY (FILL ONLY, 2-16 BARS), STEPS (at the end), AMOUNT; SPEED (16THS, 32NDS, TRIPLETS), LANDING (the step after it accented), SKIP (the chance one doesn't come; its landing too). RECALL: CHANCE, MEMORY (up to 7 passes), HOLD; SOFTER (what comes back), WHICH (AT RANDOM, THE OLDEST, BEFORE LAST), BOTH (its own hits too) |
| 6 | PREY, FLOCK, TERRITORY: WITH is a lane, ALL, or ITS HALF (lanes 1-8 or 9-16). PREY: SOFTER (what it adds), BOLD (less often out of its way), AHEAD (DELAY steps before it). FLOCK: WAY (LATER, EARLIER: its next written step's lone hit a step early, EITHER), JOIN (the chance it plays where they do), CROWD (3-6). TERRITORY: WHERE (it claims ANYWHERE, ON THE BEAT, OFF IT), SOFTER, BORDER (the steps beside theirs too) |
| 6 | SHUFFLE's CHOP: two-step slices, the first kept, the rest re-picked every EVERY passes (repeats allowed, as chopped breaks have). GROOVE's new feels: 8TH SWING, LAZY, DRAG, BROKEN |
| 6 | OLDSCHOOL's modules that hear another (FOLLOW, CANON, REPLY, SHADOW, MERGE, TIDES, DUCK, HOCKET) hear a LANE in RECESS |
| 6 | GENERATE writes the playing pattern only (all 16 lanes; modules and other patterns stay): STYLE, DENSITY, WILD, SOUNDS (KEEP: the sounds stay, as before; STYLE: each lane one of the style's for its role, at random; ANY: any preset of its drum; the role's level, place and tune as a kit's, its reverb and crush kept; BASS and VOX never); SEL builds. HIP HOP / LO-FI darkens the hats and lays the off-beats back; IDM / GLITCH adds retrigs, conditions and TUNE locks, and at WILD over 50 lanes of 10, 12 and 15 steps |
| 7 | MACROS replaces HOME's free page: DECAY and TONE -100 to +100 %, SPACE and CRUSH 0-100 %. They add to each lane's own knobs as it plays (the knobs stay as set); TONE down also closes the low-pass lanes' CUTOFF. REC on, playing: a turn locks the move on the step each lane is on |
| 7 | The MACROS settings belong to the set, not to the scenes; the scenes keep sounds, filter, mix, mutes and module knobs, and a lock still wins over a faded knob |
| 7 | A throw sends the lane's whole sound into the delay, the reverb or both (GLO > THROWS, in GRAINS' place) while held, on top of its dry sound; the echoes ring on after |
| 7 | RESLICE is PERFORM's white key 10. It keeps the last 2 s of the mix at 22 kHz, 8 bits (43 KB, in the RAM GRAINS and SHIMMER used: they are not in RECESS); held, the last bar's 16ths replay re-ordered by ORDER (GLO > RESLICE): SHUFFLE, BACKWARDS, STEPS (each twice), DICE. The lanes play on underneath, unheard; let go and they are back, in time |
| 7 | PERFORM's black-keys line shows the 16 lanes (filled: sounding) |
| DRUMS | The drum machines replaced nothing at first: the 24 older drums stayed, as CLASSIC (until QOL, below) |
| DRUMS | A fresh start (and a new set) is the MICRO kit: ROUND KICK, TIGHT SNARE, FINGER SNAP, RIM, TIGHT HAT, OPEN HAT, TINY SPLASH, WOOD; LOW, MID, HIGH TOM, CLICKY, GHOST, BLIP, FM TICK, TINY SHAKE (the lane order as before) |
| DRUMS | PRESETS on ENV without SEL is the lane's sound now, not the kit; from a sound that is none of the 58, it starts at its machine's first |
| DRUMS | VELOCITY (page 3) is the knob every lane had (how much velocity changes the loudness); on a machine it also reaches into the sound. At 0 every hit is the same |
| DRUMS | A LAYER goes through the lane's filter, mix and FX with the drum and is choked with it; its TUNE is its own (not the lane's TUNE or the step's note) |
| DRUMS | The machines' 8 knobs share the lane's sound slots (TUNE, DECAY, COLOUR and SNAP where a machine has them, so MACROS, scenes, locks and GENERATE's TUNE locks reach them); scenes fade them too |
| DRUMS | CPU with the MICRO kit, in fm1-emu's strict mode: 16 busy lanes 59-63 %, with FX 70-74 %, everything on at once 92-95 %, none over (tools/strict/README.md). The machines' code was what cost first (the flash cache): HATS and CYMBALS share a loop, KICK, TOM and PERC another, in the RAM |
| DRUMS | The delay, the reverb and the chorus each sleep when nothing's sent to it and its tail is gone (OLDSCHOOL: all three together, as before; its RAM has no room) |
| DRUMS | The voices run 64 samples at a time (OLDSCHOOL's 16); the sequencer still looks every 16, and each note begins on its own sample in the 64 (a step's tick and its lateness, to the sample: before, on the 16-sample grid). Knobs and modulation reach a sound within 1.45 ms; the effects hear the sends 1.45 ms behind |
| DRUMS | The load guard eases the lanes sooner in RECESS: a block nearly over, room for 11 classics; one over, 10 |
| DRUMS | The host test plays every machine sound soft and hard and checks each is heard, stays clear of clipping, stops, and that harder is louder and no duller; it writes `recess-machines.wav` locally only (not to the builds branch) |
| MODELS | Each machine got a page 4 and two more knobs on page 3, in five new sound slots (D_M6..D_M10, after the LAYER's): 0 in each is the sound as it was, so sets kept before load unchanged (their scenes with them: a lane's 38 knobs then, 43 now). The 58 sounds before keep their numbers; the 42 new ones sit after them, PRESETS goes machine by machine |
| MUTANTS | MUTANT HATS and MUTANT PERC are HATS and PERC with each hit's knobs worked out from a seed (recess/rcs_drum.inc mut_q): the same loops, so the same CPU; their WILD, LOCK and KEEP sit in D_M5, D_SNAP and D_PUNCH (no machine's knobs there). Each hit's sound eased past a level no single sound reaches (some corners of HATS' knobs ring hard: RESONANCE with the squares), its noise never quite 0 (GRIT's fold of the squares alone can null). 1.1 KB of RAM: each lane's 65 bytes (a hit's knobs, worked out as it begins, kept in the voice's RESONATOR states, unused here). CPU, 16 lanes of mutants held long (WILD 127, LOCK 0, DECAY 127) in fm1-emu's strict mode: 84-95 %, none over (16 of GLASS HATS or MODAL PERC: 84-91 %). A sound's number (S_PRESET): MP_BASE + it for the first 128, past them 64 + (it - 128) (RECESS has no sounds of your own there): room for 192 |
| MODELS | KICK, TOM and PERC share one loop: GROWL is its second sine moving the first, BEND a second, slower fall of the pitch, FOLD its shaping folded; KICK's BOOM moved to the third sine so the second is free for GROWL |
| MODELS | HATS' 4 new TYPEs (CHIP, BELL, PULSE, GLASS) are new cases in the metal loop; CYMBALS' (CRASH, GONG, SIZZLE, TRASH) are table rows. TAIL is a second, slower fade in that loop |
| MODELS | The host test plays every MODEL and TYPE with pages 3 and 4 at 0, at 127 and between, soft and hard: heard, clear of clipping, and over |
| MODELS | CPU with the MICRO kit (strict mode): 16 busy lanes 64-69 %, with FX 75-78 %, everything on 89-95 %, none over; each MODEL's heaviest, 16 lanes of it held long, 72-95 %: the voices' weights stand. The new parts cost nothing when off (BEND's fall worked out every 16 samples, KICK's BOOM where it was, TAIL only when up, SNARE's ROOM, GATED, TRASH and GRIT in a loop of their own, HATS' CHIP, BELL, PULSE and GLASS in one in the flash: the RAM code has 776 B left) |
| CHARACTER | KICK and SNARE got 4 more MODELs each (KICK: SYNC, a sine synced to it and falling; HARD, clipped, its tail held; RUMBLE, low noise driven, rolling in after the hit; CHIP, a 4-bit triangle or square, the pitch in steps and the level in 16. SNARE: REVERSE, swelling over DECAY with its pitch rising, then cut; CHIP, a square and one bit of noise held longer as it fades; BRUSH, bristles swept in; RIMSHOT, the rim's two tones over the skin) and a fourth knob on page 4, CHARACTER, each MODEL's own: KICK SINE the top held (PUNCH), FM its ratio, SKIN the shell's ring, FOLD lopsided, SYNC the bite, HARD the tail, RUMBLE how long, CHIP chunkier steps; SNARE ACOUSTIC the stick toward the edge, ELECTRO the two sines' balance, GATED the cut to a fade, TRASH how crushed, REVERSE a hit at the cut, CHIP the noise falling, BRUSH the sweep's length, RIMSHOT toward a cross-stick. Page 4's text follows the MODEL (rcs_mach.c mach_about). CHARACTER sits in D_M5; at 0 each of the 8 old MODELs is its sound as it was, to the sample (the host test's render of the 172 sounds before: the same bytes). The new parts run in a loop of their own (KICK's body_run_x and SNARE's _x, in the flash): the plain loops are as they were (body_run in RAM written out as it was: as a template with the new parts switched off it came out 144 B bigger). Measured in fm1-emu's strict mode, RECESS_BUSY, 16 lanes of one model, DECAY, pages 3 and 4 and CHARACTER all at 127, worst block of each 2 s: KICK SYNC 75-98 %, HARD 71-95, RUMBLE 71-95, CHIP 73-99, SINE (PUNCH) 72-97, FOLD (lopsided) 71-97 (FOLD at CHARACTER 0, the RAM loop: 71-96); SNARE REVERSE 77-96, CHIP 61-84, BRUSH 75-96, RIMSHOT 72-100 (GATED: 75-96); no overruns. The top of each is PLAY's first hit, all 16 at once. KICK's new loop and RIMSHOT weigh a point more in the voices' room (drum_weight): HARD at CHARACTER 127 overran once at 3, not at 4; RIMSHOT's rim tones stand in for the third overtone (RING: their ring), skipped once gone |
| CHARACTER | A sound (a preset, a kit, the DRUM knob) sets its machine's knobs and puts the others back to as new (before, a knob the machine doesn't have kept the last drum's value). A set's head carries a 1 in its sixth byte: a set kept before CHARACTER (a 0 there) has its kicks' and snares' D_M5 put back to 0 as it loads, lanes and scenes (left over from another drum there, it would have changed their sound). The 16 new sounds sit after the others (188 of 192) |
| DICE | SEL + PRESETS on EDIT and FX rolls the chosen module (as OLDSCHOOL's, README: A module's DICE); SEL + black keys mark more slots. An empty slot's module comes from the kit's pool: with the pool full, it says so and nothing else changes; going back gives the modules back to the pool. In CHAIN, SEL + PRESETS still copies |
| QOL | The classic drums are gone (on the FM-1 they clipped): DRUM and the kits (SEL + PRESETS on ENV) offer the machines only. Loading a set turns each classic lane, and each scene's, into the machines' nearest sound by its name; its level, pan, sends, filter and steps stay. Their code stays (OLDSCHOOL plays them) |
| QOL | GLO > SETTINGS: PRESETS picks START FRESH, SEL clears it all (every pattern, sound, module, the song, the scenes; the MICRO kit), as an empty set loads. The 3 saved sets stay |
| ROSTER | LFO opens on the ROSTER, as OLDSCHOOL's (every route a row, by modulator, then lane). SEL + a black key: only lane n's routes; again: lane n + 8's; again: all |
| MODULATORS | 8 more types, as OLDSCHOOL's: BOUNCE, LORENZ, DRUNK, SPRING, FOLLOW, LOUDNESS, PHRASE, MATH. ENV, VELOCITY and the new ones follow a LANE (1-16), not a track (before: track 1's hits, whatever the knob said) |
| MODULATORS | 5 more, as OLDSCHOOL's: BREATH, HEART (in time with the pattern), ORBIT, PENDULUM, SCRATCH |
| GENERATE | A fifth STYLE, DUB TECHNO: one of BREAKS' TECHNO, FOUR FLOOR, MINIMAL or STEPPERS, each part on the first lane of its drum (the kick lane its kick, a hat lane its hats...), the other lanes a hit here and there off the beat (DENSITY), WILD's strays. As the others, it writes the playing pattern only: the tempo stays |
| KEY | GLO > KEY's MOOD: 22 now, as OLDSCHOOL's (hungarian minor, double harmonic, lydian dominant, whole tone, hirajoshi, kumoi, in sen, pelog after the 14) |
| MODULES | As OLDSCHOOL's: THRESHOLD (FOLLOWING), QUASI and CLAVE (PATTERNS) for rhythm; MODULATOR (CHANCE) for a BASS or VOX lane's notes; PEDAL (NOTES), and CC OUT in a new group MIDI (a lane's CC on its channel: the drums', or BASS and VOX's). Not OVERTONE. BREAKS (PATTERNS): 60 drum patterns, PART AUTO by the lane's drum (a kick lane the kick, a hat lane the hats...), CHOPPED the same on every lane; SEL + EDIT writes it as the lane's steps. The pickers: 27 rhythm, 6 pitch, 36 FX |
| MODULES | As OLDSCHOOL's fifth lot: MORSE (PATTERNS), PLANETS (BOUNCING), and a new group GAMES: SNAKE (its board the lane's size: 16, 32 or 64 steps), BLOCKS, RALLY; FX BUILD and JACKPOT (RULES), ORNAMENT and TRADE (MORE NOTES). ORNAMENT here is the drummer's: FLAM (a soft grace just before), DRAG (two), RUFF (three), ROLL (a buzz across the step, rising), on EVERY HIT or the ACCENTS. TRADE: lanes trading hits (the kick lane playing the snare's every other bar, say). Not the pitch lot (CHANGES, DIGITS, TUNES) nor BIRDS. The pickers: 32 rhythm, 6 pitch, 40 FX |
| QOL | DIVIDER 1/4, 1/3, 1/2 and 2/3 (OLDSCHOOL too): 4, 3, 2 and 1.5 steps a 16th, evenly (2/3: 3 steps every two 16ths). Its 16 places run 1/4 .. 2/3, 1 .. 8, then 12, 16, 24 and 32 (a step every two bars, for slow loops); a DIVIDER modulated (a link to it) moves through the same 16. Step record still writes at the lane's whole-number speed |
| QOL | SEL + STEPS (the grid's knob 1, SEQ's lane page, OLDSCHOOL's TRACK page): right doubles (16 to 32 to 64), steps 1-16 copied onto 17-32 with all of theirs (velocity, length, conditions, retrigs, locks); left halves (the rest kept, unheard). One turn of the knob does it once; SEL + OCT+ undoes it. SEL's ten-at-a-time stays on every other knob |
| Step lights | On HOME > GRID and ENV the white keys light what plays: a written step, or a module's hit (EUCLID's...), dim; a step a module drops, dark; the playhead and held steps bright |
| QOL | HOME > DICE (after GENERATE): a black key rolls its lane (SEL: 9-16), never mutes it; PRESETS right rolls the chosen lane again, left goes back (SEL + OCT+'s one undo: the lane's steps and modules; its locks are never touched). The knobs: STEPS, MODULES, FX (ON or OFF: what a roll changes) and WILD (0-100 %, kept with the set). STEPS: each 16th's chance by what plays on the lane (a kick: the one, then the beats; snare and clap: 2 and 4; hats, shaker, mutant hats: the 8ths, some 16ths; cymbals: the one; NOISE FX: the one; BASS and VOX: notes in GLO > KEY's scale, the root and fifth most, a slide and an accent here and there; toms, perc, glitch: off the beat); WILD adds strays, past 50 % retrigs, past 60 % conditions. MODULES: each one's knobs (not STEPS), as the module DICE does. FX: each one's; a lane with none gets one from the pool. The sound itself is never rolled |
| BASS | Its notes an octave under the steps' (BASS_DOWN): a step's default C3 sounds C2; RANDOM's 60-72 sounds C3-C4 (its LOW and HIGH lower for deeper lines). ACID and REESE through two state-variable filters (24 dB, the resonance on the second), FM and the rest through one; PolyBLEP saws; FM's feedback the mean of its last two (one alone rings at the top of the band); a DC blocker after (FM's sidebands reach 0 Hz). A lane's voice is one, so a BASS is one note at a time; a SLIDE moves it on at its block, not its sample (1.45 ms). CPU, 16 lanes of one model held long (strict mode): REESE 85-91 %, ACID 82-88, FM 83-89, 808 79-84; its weight 4 |
| NOISE FX, VOX, GLITCH | GLITCH's seed and in-hit noise both from LOCK's byte: LOCK 100% the very same glitch. NOISE FX's LENGTH reads the tempo each block (a change mid-hit moves its end). VOX: each formant x its frequency over 500 Hz (the saw's 1/n undone), each vowel's level evened out. GLO > MIDI's fourth knob is NOTES now: BASS and VOX lanes both on its channel. CPU, 16 lanes of one held long (strict mode): NOISE FX 66-73 %, VOX 69-74, GLITCH 73-78; their weights 4, 5 and 3 |
| BASS | GLO > KEY uses the set's ROOT and MOOD (OLDSCHOOL's GLO > THE KEY fields, kept with the set): no WALK, no track KEYs. The white keys play its scale's notes, not the piano's; the black keys keep their jobs (EDIT, FX: slots) |
| 7 | At most 12 lanes sound at once; while the load guard eases (a block nearly over, or short of time for a while) 10, then 8. CPU after step 7, in fm1-emu's strict mode: 16 busy lanes 87-89 %, with FX 88-91 %; with everything on at once (every lane filtered and sent, the bus, PUMP, all four MACROS, every lane thrown, RESLICE held) 91-100 %, at most one block over, as PLAY starts (tools/strict/README.md) |
| PICK | As OLDSCHOOL's (README: PICK): PRESETS opens a list on the screen where it chooses, groups on the left (a black key each), their own numbered on the right (a white key each), what's in place drawn and in words below. The first turn only opens it; then each is tried live; EDIT (or the same white key again) keeps it, HOME or any other knob or button puts the old one back as it was, knobs and all. A lane's modules (EMPTY first), the LFO's types (six groups), a lane's sound (the machines' 124, machine by machine; SEL + PRESETS still the kits), GENERATE's 5 styles (chosen; SEL builds); and a knob's long list, BREAKS' PATTERN (by genre) and MORSE's WORD (by theme), opened by turning it. SAVE in a list stars the highlighted one: FAVOURITES first, black key 1, kept on the FM-1 for every set |

## Build order

1. Done. The repo: `recess/`, CI builds both firmwares; RECESS boots to an empty 16-lane grid; the room measured.
2. Done. Lanes, the grid, the pages, mutes (queued), PADS, the voice limit; a CPU check: all 16 lanes busy, 80-84 %
   of a block's time in fm1-emu's strict mode, none over; with 4 lanes of RATCHET, ECHO, GRACE and GHOSTS, 83-87 %
   (tools/strict/README.md). Lane order: KICK, SNARE, CLAP, RIM, CLOSED HAT, OPEN HAT, CYMBAL, COWBELL; LOW, MID,
   HIGH TOM, KICK 2, SNARE 2 (a ghost), BLIP, METAL, a spare for hand percussion. A fresh start: that kit, no steps.
   On the grid each row shows its playhead's 16 steps; with PADS off the white keys are the chosen lane's steps.
3. Done. Patterns, the queue, SONG, 3 sets (see "Decided while building").
4. Done. Locks, conditions, retrigs.
5. Done. Drum models, filter, chokes, bus, PUMP.
6. Done. Drum modules and GENERATE.
7. Done. MACROS, SCENES, throws, RESLICE.
8. Guide and polish.
