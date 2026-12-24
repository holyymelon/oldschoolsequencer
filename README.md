# oldschoolsequencer

A sequencer firmware for the M-VAVE FM-1, built as a module for [fm1-dock](https://github.com/holyymelon/fm1-dock):
up to 8 tracks of stacked rhythm, pitch and FX modules (103 of them) that mutate each other, a generator that builds
tracks from them in a style (and keeps doing so), 8 modulators routed to any knob, a key that walks, scenes and a
song, a performance page, **LANES** (8 lanes on one track, each any synth sound, each its own steps, length, speed
and modules: ambient loops drifting in and out of phase, or eight parts on one track), and a sound for every track on
seven engines (analog, FM, a Game Boy's chip, and for ambient: a swarm, a resonator, textures, wavetables), with 71
factory sounds, 48 slots of your own, 4 sets of 8 for LANES and a shared delay, reverb (with a shimmer) and chorus.
Any track can play out over MIDI too, and send the clock. 32 skins. Drums: a kick and a kit, from eleven kits; the
drum machine is RECESS (below), so the FM-1's time and room go to the synths.

The plan, step by step: [SPEC.md](SPEC.md).

**RECESS**, its drum-sequencer sibling, is built from the same files (`recess/`, `-DRECESS`): 16 lanes of drums with
OLDSCHOOL's modules, patterns, step locks and a song, for a second FM-1, with 14 drum machines of its own (HATS, SHAKER,
CYMBALS, SNARE, KICK, CLAP, TOM, PERC: 12 or 13 knobs each, a MODEL that changes how it's made; MUTANT HATS and MUTANT
PERC: every hit a new sound around the knobs, WILD how far, LOCK how much is kept; BASS: SUB, 808, ACID, FM and REESE,
its steps' notes in GLO > KEY, SLIDE, HOLD, the keys playing it; NOISE FX: CRACKLE, IMPACT, ZAP, in time; VOX: a
voice singing the notes, its vowels moving; GLITCH: every hit a new glitch; 172 sounds, a LAYER per lane; the older
classic drums are gone, a set with them loads as the machines' nearest), HOME > DICE (a black key rolls its lane) and
GLO > SETTINGS' START FRESH. Its plan:
[docs/RECESS.md](docs/RECESS.md).
The two keep time with each other over Bluetooth (GLO > LINK: one leads, one follows): [docs/LINK.md](docs/LINK.md).
So far: 16 lanes of up to 64 steps on a grid, mutes at the bar, SOLO, FILL, PADS that record, 14 drum machines; the builds
branch has `recess.fwsc` and `recess.dock`.

**The latest build in the emulator** (every screen, the default set playing; updated on every push):

![every screen of the latest build](https://raw.githubusercontent.com/holyymelon/oldschoolsequencer/builds/screens.png)

Render load and sound: [the branch builds](https://github.com/holyymelon/oldschoolsequencer/tree/builds).

## The sequencer

1 to 8 **tracks** (GLO > TRACKS), each 1 to 128 steps long with its own clock divider (1/4, 1/3, 1/2 and 2/3 play
faster: 4, 3, 2 and 1.5 steps a 16th; 1 to 8, 12, 16, 24 and 32 slower: 32 is a step every two bars), output (its voice, MIDI out, both, or off:
[MIDI out](#midi-out)) and mute. A track is three small **stacks**, read left to right:

```
RHYTHM  [EUCLID] XOR [RANDOM] +      which steps play
PITCH   [RANDOM] +                   which note each hit gets
FX      [CHANCE] [SCALE] +           what happens to it on the way out
```

3 rhythm slots, 3 pitch slots and 4 FX slots; a slot keeps its place (an empty one is skipped). Between a module and
the filled slot before it sits a **link**, and links are where the modules mutate each other:

| Rhythm link | | Pitch link | |
| --- | --- | --- | --- |
| OR | either plays | ADD | B moves A's notes (from its base) |
| AND | only where both hit | ALT | they take turns, note by note |
| XOR | where exactly one hits | PICK | B chooses which written note |
| NOT | A, except where B hits | FLIP | B rewrites A's notes over time |
| FLIP | B flips A's steps, for good: it evolves | | |

A link's AMOUNT sets how often a FLIP happens; BOTH WAYS makes A change B too. PRESETS chooses what goes in a slot,
from a list on the screen (**PICK**, below); every module's first page says what it does. The modules come **in
groups** (rhythm: WRITTEN, PATTERNS, CHANCE, FOLLOWING, GROWING, BOUNCING, GAMES; pitch: WRITTEN, CHANCE, FOLLOWING,
CHORDS, GROWING, FOUND, SHAPES; FX: NOTES, RULES, ORDER, MORE NOTES, FEEL, MIDI), with EMPTY as the first line.

**PICK**: turning PRESETS where it chooses something (a slot's module on EDIT, FX and the CHAIN; a modulator's type on
LFO; the sound on ENV; GENERATE's style) opens the list there, on what's in place; that first turn changes nothing, so
a bump is harmless. The groups
run down the left (their sizes beside them), the chosen group's own on the right, numbered; below, what's in place
drawn as it plays (a module's picture, the modulator's scope, the sound's envelope, the part each track gets) and its
words (a module's or modulator's text; a sound's line from its own knobs: "ANALOG: SAW + SQUARE, SUB. WARM. A QUICK
ATTACK."). After that a click moves one step, however quickly you turn, straight on from one group into the next,
and where PRESETS rests (a fifth of a second) is tried, playing (TRYING; the old one's row says WAS); a key's at once;
GENERATE's style is only chosen, SEL still builds. A **black key** jumps to a group (EMPTY and OFF not counted), a
**white key** to that number in the group. **EDIT**, or the same white key again, **keeps** it (a module's visit is one
undo: SEL + OCT+). **HOME puts the old one back** exactly as it was, its knobs, tweaks and all ("EUCLID AS IT WAS"; a
set of 8 tried on a track: the track and the lanes' sounds as they were), and so does any other knob or button, which
then does its own: a knob turns the old one. PLAY, REC and SEL leave the list open; **SEL + GLO** shows the highlighted
one's whole text and its knobs, and closing HELP goes back to the list.
The lists: the modules by group, EMPTY first; the modulators OFF, then SHAPES (LFO, S&H, ENV, STEP), WANDERING (CHAOS,
DRUNK, LORENZ), FOLLOWING (VELOCITY, MIDI CC, PRESSURE, FOLLOW, LOUDNESS), MOTION (BOUNCE, SPRING, ORBIT, PENDULUM),
ALIVE (BREATH, HEART, SCRATCH), TIME (PHRASE, MATH); a track's sounds BASS, LEAD, KEYS, PAD, AMBIENT, CHIP, then
YOURS, then LANES (the sets of 8); a synth lane's, the factory sounds but the drums; a drum lane's, the sets, then
NONE; the styles ANY (RANDOM), CALM (AMBIENT, DUB TECHNO, DOWNTEMPO, LO-FI), DANCE (TECHNO, HOUSE, GARAGE, ACID,
ARCADE), BROKEN (IDM, BREAKS).

**A knob's long list** opens the same way: the first turn of BREAKS' PATTERN, TUNES' TUNE, MORSE's WORD, SCALE's SCALE
or the KEY's MOOD (GLO > KEY) opens its list on its value, changing nothing; then that knob (or PRESETS) moves a step a
click, tried where it rests, and the rest is as above (SEL + the knob still turns it ten at a time, no list). BREAKS by
genre: BREAKS, HIP HOP, HOUSE, TECHNO, US CLUB, UK, DRUM+BASS, LATIN, AFRO, CARIBBEAN, BAND, each with a line on where it
comes from ("THE WINSTONS, 1969: AMEN, BROTHER."); TUNES: SINGALONG, FOLK, CHURCH, BAROQUE, CLASSICAL, ROMANTIC, OPERA,
ABOUT 1900, each with its composer or origin and year; the WORDS: RADIO, GENRES, STUDIO, DREAMY, NAMES, YOURS, each
with its dots and dashes; the moods BRIGHT, DARK, WORLD, FREE (SCALE's FOLLOW first: THE KEY, THE CHORD), each with its
notes from the root, lit on an octave. Below the list, the module's own picture as it plays.

**FAVOURITES**: in any list, **SAVE** stars the highlighted one (again: unstars it; the list stays open, nothing is
tried or put back). The starred come first, in a FAVOURITES group (after EMPTY or OFF), in the list's own order, so
black key 1 reaches them; they're marked * in their own group too. They're kept on the FM-1 (its settings record,
with the skin), the same whichever set is loaded; each firmware has its own. Every list has them: the modules, the
LFO's types, the sounds (factory, yours, the sets of 8; RECESS: the machines' sounds), the styles and the knob lists
(the moods shared by the KEY and SCALE), and your own modules and chains.

**Your own modules and chains** (OLDSCHOOL): SAVE held on a module's own page (EDIT or FX) shows 16 slots for your
modules; PRESETS picks one, SAVE puts the module there, knobs, links, WHEN and FEEL and all (SEL + SAVE empties a slot;
HOME, or any section, leaves as it was). They come back in that kind's module list as YOURS, last ("EUCLID 3": the
module and its slot). SAVE held on the CHAIN page does the same with the whole track's chain, every slot's module and all
about it (not its written steps, its sound, its KEY or the LFO routes), into 8 chain slots; they come back as CHAINS,
last in the CHAIN page's list: landing on one tries the whole chain, EDIT keeps it (one undo: SEL + OCT+), HOME puts the
track's own back. Like your sounds they're kept on the FM-1, two modules and a chain in each track's flash bank, kept by
a set's save. (RECESS: not yet; its flash banks are all its three sets'.) Moving away from the module a list opened on
and back to it brings it back as it was, knobs and all.

**EDIT > CHAIN** shows all ten slots of the track at once, in the order they play: each module, how it links, its
hits (rhythm), its first knob (pitch) or when it acts (FX). SELECT or a black key picks a slot (rhythm on the first
group of three, pitch on the second, FX on the groups of two), PRESETS opens PICK on its module, the knobs turn its first
four. EDIT again opens that module's own pages; EDIT past the last brings the CHAIN back. With **SEL held**: SELECT
moves the module along its stack (its knobs, modulation and scenes go with it), PRESETS is the module's **DICE**
(below), ALGO right copies it to the next track, ALGO left into the next empty slot of its own stack.

**Every module is drawn as what it does**, live, on its first page: EUCLID's circle of pulses, TURING's register,
LIFE's and ANT's grids, CELLS' coming generations, MAPS' X/Y map, TOMBOLA's balls; RANDOM's range and dice, CHORDS on
a keyboard, TONNETZ's triad on its lattice, MARKOV's table, the CHAOS attractor; the FX as notes in and out, time
(RATCHET, ECHO, STRUM), loudness (DYNAMIC, TIDES), or the order the steps play in (PATH, ROTATE, SHUFFLE, XY). Under
the picture a strip shows what the module gave at each step and what the track played. A knob just turned lights its
part of the picture. CHAIN shows a mini strip a row, and the chosen module's picture under the list.

Every module also has a **shared page**, the same for its kind (zero is always "as it was"):

| Kind | Page | Knobs |
| --- | --- | --- |
| Rhythm | FEEL | VELOCITY (softer or louder), LENGTH (25-400% of the written length), NUDGE (a little late), CHANCE (how often its hits count) |
| Pitch | REGISTER | OCTAVE (-3 to +3), RANGE (folded into 1-4 octaves around its base), HOLD (one note for 2-16 hits) |
| FX | REACH | AMOUNT (the chance it acts on each note), STEPS (ALL, BEATS, OFFBEATS, ODD, EVEN, EARLY, LATE, LAST BEAT) |

**Rhythm** (28): which steps play

| Module | What it does |
| --- | --- |
| STEPS | the steps you write |
| EUCLID | pulses spread evenly: PULSES, STEPS, ROTATE (the pulses later, as the ROTATE FX turns the steps), VELOCITY; ACCENTS every Nth pulse, FILL the gaps, INVERT, DRIFT |
| RANDOM | random hits: DENSITY, and LOCK keeps them; BEATS makes the beat likelier and the 16ths between rarer; THE ONE always, ACCENTS, a LENGTH of its own, RESEED |
| TURING | a loop of random hits LENGTH long; LOCK how likely it stays (Music Thing's Turing Machine); VELOCITY from the bits, WRITE (a slip takes your step), MIRROR, ACCENTS |
| FOLLOW | plays when another track plays, or only when it doesn't; ONLY its accents or loud ones, its VELOCITY or its own, SKIP, DROP |
| CANON | another track's rhythm, DELAY 16ths later, or AGAINST it (its rests); EVERY Nth, DROP, SOFTER |
| REPLY | what another track played a beat or a bar back (OFFSET steps more), only where it is quiet now, or ALWAYS; DROP, SOFTER |
| LIFE | Conway's game of life on 8 rows of 16, a generation a pass (or EVERY N): one row plays, or ROWS 1-4; WRAP or walled; VELOCITY by its neighbours |
| CELLS | a line of cells, each pass (or EVERY N) the next by Wolfram's RULE (90, 30, 110...); RESEED, INVERT, MIRROR |
| ANT | Langton's ant (or the turmites LLR, RLR, LRRL), 1-3 ANTS: it plays when it lights a cell, darkens one, or both; one ROW heard, or all |
| MAPS | a drum map: 9 patterns, simple to busy and straight to broken, X and Y between them; KICK, SNARE, HAT, or ALL (each on its own note: C, D, F#); CHAOS, WALK (X and Y wander), SWING, ACCENTS |
| BYTES | bytebeat: a formula of time, its byte low enough plays; SPEED, OFFSET, LOOP, VELOCITY |
| TOMBOLA | balls bouncing between two walls at their own speeds; SPIN makes the speeds wander; WALLS both or one, SYNC, VELOCITY by speed, FRICTION |
| EVOLVE | a pattern evolving toward a TARGET (the steps, offbeat, steady, sparse, busy); RATE, RESTART, FREEZE, THE ONE always |
| SHADOW | what you played on the keys, a bar (or two, or four) ago; QUANTIZE to 8ths or beats, DROP, OFFSET, REVERSE |
| BOUNCE | a ball dropped: a hit each bounce, closer and softer (FADE) till it settles, off the 16ths; dropped AGAIN when settled or every 1, 2, 4 bars. HEIGHT: the first gap, BOUNCY: each the % of the last; VARY each drop, REVERSE (thrown up), SNAP, ACCENT |
| TUPLET | HITS spread evenly OVER so many steps, off the 16th grid (3 over 2, 5 over 4, 7 over 16), the first louder; its count its own, so it drifts against the track; RESTART, DROP, ACCENT (first, none, every other), LOOSE |
| SIEVE | Xenakis' sieves: a hit where counting by A (from A FROM) lands, or by B; JOIN: OR, AND, ONE ONLY, A NOT B; both at once louder. ON AND ON: the count never starts again, so it comes round in A x B |
| FRACTAL | a small rhythm (SEED, its CELLS) made of itself at every scale, DEPTH deep: ACCENTS (it plays, louder where the bigger ones agree) or SPARSE (only where every scale plays: Cantor's dust); ROTATE, DYNAMICS, INVERT, MUTATE |
| THRESHOLD | a hit where a MODULATOR crosses LEVEL: RISING, FALLING, BOTH, or ABOVE (every step while it is over); on the step after it crosses. LORENZ, BOUNCE or DRUNK as a rhythm. Stopped, the screen shows its last pass. HOLD: none for so many steps after a hit; DYNAMIC: louder the further past the level; MARGIN: how far either side it must go to count as a crossing (a wobbling modulator, one hit); DELAY: the hits so many steps later |
| QUASI | hits spread by the golden ratio: as even as DENSITY allows, gaps of only two sizes, never quite the same bar twice (DENSITY is nudged a hair off true, so it never comes round). SHIFT moves it; ACCENTS: louder where a slower golden rhythm agrees; COUNT: ON AND ON, or EACH PASS (the same bar again). RATIO: GOLDEN, SILVER, BRONZE or ROOT 2 (another never-repeating spread); RESTART: from the start every N bars; DROP: some left out; SWING |
| BREAKS | 60 drum patterns, after the breaks and styles they're named for: breaks and hip hop (AMEN, FUNKY DRUM, IMPEACH, LEVEE, APACHE, BOOM BAP, DILLA...), house and techno, garage and bass, drum and bass and jungle, trap and its kin, Latin, African and Caribbean (DEMBOW, SAMBA, AFROBEAT, AMAPIANO, ONE DROP...), rock, pop and soul. PART: KICK, SNARE, HAT, OPEN, PERC, or ALL (each its kit note); AUTO: a lane's own drum (a track: KICK). VARIATION: AS IS (two bars where it has them), FIRST or SECOND BAR, CHOPPED (each bar's beats but the first picked from the two bars' eight, the same for every lane). Accents and ghost notes by VELOCITY. **SEL + EDIT** writes it as the track's (or lane's) own steps, 16 or 32, and makes it STEPS (SEL + OCT+: back). SWING; GHOSTS: AS WRITTEN, FEWER, NONE or MORE (soft ones on the off 16ths); SPEED: HALF TIME or DOUBLE TIME; FILL: every N bars, its last beat a roll (ALL: on the snare) |
| CLAVE | a timeline from around the world, a bar long: SON 3-2 and 2-3, RUMBA 3-2 and 2-3, BOSSA NOVA, TRESILLO, HABANERA, GAHU, SOUKOUS, SHIKO, and the twelve-pulse BEMBE and FUME-FUME as triplets, off the grid. ROTATE, VELOCITY; ACCENTS, GHOSTS, SPEED (two bars, half a bar), FLIP |
| MORSE | a word in Morse code: a dot a unit, a dash three (DASH: LONG, or an ACCENT a unit long); a unit between a letter's marks, three between letters, seven after the word; FIT: BARS (then to the bar's end) or RUN ON. UNIT: 1/32, 1/16 or 1/8. WORD: SOS, CQ, HELLO, OLDSCHOOL, RECESS, the styles, music words, MAYDAY, 73, FM1... or YOURS: up to 8 letters and digits on its LETTER knobs (pages 2 and 3; DICE leaves them be) |
| PLANETS | up to 4 BODIES round a sun, a hit as each passes a mark (MARKS: ONE, the top; TWO, the sides; FOUR), off the grid, each body its own loudness. SYSTEM: INNER (Mercury to Mars), OUTER (Jupiter to Neptune), JUPITER (Io, Europa, Ganymede: 1:2:4, and Callisto), SATURN's moons, TRAPPIST-1, PLUTO 2:3 (Neptune and Pluto), their orbits as they are, SPEED the first's in steps; or CUSTOM: ORBIT 1-4 in steps (pages 2 and 3). ECCENTRIC: ellipses, quicker near the sun (Kepler's law), so the sides' hits bunch toward the top and spread at the bottom. Drawn: the orbits and the bodies where they are |
| GAPS | the steps the other tracks leave: HEARS the MELODIES, the DRUMS or ALL (a muted track leaves room); ROOM: so many may play with it; WAIT: so many quiet steps first; MOST: hits in a gap; DENSITY; SOFTER: each after a gap's first |
| SNAKE | the game, on a board the track's size (16 steps: 4 x 4, a row a beat; 32: 8 x 4; 64: 8 x 8): its body plays, its head an accent, the food a ghost note. It moves SPEED times a bar (1, 2, 4, 8), eats and grows; bitten (or into a SOLID wall; WRAP goes round) it lies there a move, softly, and starts again 3 long; the whole board eaten, the same. HUNGER: how often it heads for the food (and steers clear of itself); less, it wanders. FOOD: 1-3 on the board at once (it heads for the nearest); RESET: 3 long again once it is so long; PLAYS: ALL, ITS HEAD only or NO FOOD; TURNS: the chance it turns on a whim each move |
| BLOCKS | falling blocks in a well 16 wide (the steps) and 8 deep: the bottom row plays, louder where the column is piled higher. SPEED: rows a bar; SKILL: how well each piece is placed (the rest anywhere); PIECES: ALL seven, EASY (squares, lines, the Ls) or HARD (S, Z, T). A line cleared: a bar of 16ths, rising (four at once: 32nds); topped out: the well empties. ROW: which row plays (1 the bottom); RESET: the well emptied every N bars; GRAVITY: faster as it fills (half as long a row from 3 high, a quarter from 6); CLEARS: the bar of 16THS, AN ACCENT, or A REST |
| RALLY | a ball between two paddles: each return a hit, the left louder, off the grid (SNAP: FREE, 32NDS, 16THS), each gap FASTER % shorter and at an angle; a miss (less SKILL: sooner; too quick to reach: always) leaves a bar's rest, then a slow serve (SPEED: its gap in steps). Each rally's returns come from its own dice, so the screen shows what's coming. SIDES: BOTH heard, or only the LEFT or RIGHT paddle; SERVE: a fresh serve every N bars; ACCENT: the left louder still, the right softer; WILD: the angles wider |

**Pitch** (30): which note each hit gets

| Module | What it does |
| --- | --- |
| STEPS | the notes you write: at their step, or in turn (LIST: FORWARD, BACKWARD, PINGPONG, RANDOM); BASE moves them; IN KEY, OCTAVE, JUMPS |
| RANDOM | random notes between LOW and HIGH, BIAS and SPREAD shape where; LOCK keeps them |
| TURING | a loop of random notes LENGTH long, LOCK how likely they stay; IN KEY, WRITE (a slip takes your step), MIRROR, SMOOTH |
| DRUNK | each note a step or two from the last, between LOW and HIGH. IN KEY: the key's notes, STEP counted in them; HOME: the chance a step heads for the middle; LEAPS: the chance of an octave; EDGES: BOUNCE back (as before) or WRAP round to the other end |
| FOLLOW, CANON, REPLY | another track's notes: now, later, or a while back, moved by an interval; IN KEY, a RANGE, its OWN note sometimes, INVERT |
| CHORDS | a progression in the key, a chord every few bars (BARS): 40 of them, by the key's degrees (in a minor key VI is its own): I V VI IV and the classics; pop and rock (ROYAL ROAD, CANON); turnarounds and jazz (I VI II V, CIRCLE down by fifths, BLUES 12); two-chord loops (I IV, I VI, II V, I VII, I II); minor and modal (I VI III VII, ANDALUSIA, DORIAN's major IV, LYDIAN's major II); borrowed (MIXO ROCK, MARIO, EPIC, BACKDOOR, IV III VI). Over 8 chords, the picture shows the 8 round the one now. Then: root, third, fifth, in turn, or the whole chord. **WRITTEN**: a chord lane, the track's own steps the progression, each note a chord's root (the key's own chord; outside the key: its major, borrowed), a rest holding the last, at the track's DIVIDER (16: a chord a bar). **THE CHORD**: the chord now, whatever makes it. **TYPE**: TRIADS, SEVENTHS, SUS 2, SUS 4, ADD 9 (ALL plays the chord as TYPE makes it) |
| TONNETZ | chords moving one note at a time (Riemann's P, L, R). HOME: back to the key's own chord every N moves; VOICING: CLOSE, OPEN, SPREAD (as CHORDS); IN KEY: only moves to chords in the key (the next move tried, or it waits); STAY: the chance a move waits |
| MARKOV | learns from the notes you wrote what comes after what; HEAT from the likeliest to any; LOCK, RESET, RANGE |
| SHADOW | the notes you played on the keys, a bar or more ago; IN KEY, REVERSE, OFFSET, RANGE |
| ENDLESS | Per Nørgård's infinity series: a melody that never quite repeats. IN KEY: its steps in the key's notes; STRIDE: every Nth note of it (4: the series again, 2: upside down); LOOP: from the start every N steps; MIRROR: upside down |
| GROW | a melody grown by an L-system, in the key. REGROW: from one generation, a generation more every N passes, to GROWTH, then again; START: so many notes in; READ: FORWARD, BACKWARD, PINGPONG; MIRROR: upside down |
| CHAOS | the Lorenz attractor, one axis between LOW and HIGH |
| BYTES | bytebeat, its byte as a note |
| EVOLVE | a line evolving toward a TARGET (the notes, rising, falling, an arch, calm). RATE: 1-8 times the changes tried; IN KEY: its notes in the key; RESTART: a fresh line every N passes; FREEZE: still once 8 passes bring nothing better |
| LISTEN | the chord from what you play: the keys on its track, MIDI on its CHANNEL, ALL TRACKS or one; it stays till a new one, and beats CHORDS and TONNETZ; its hits play its tones as CHORDS does. VOICING: CLOSE, OPEN, SPREAD; FORGET: after N bars with nothing played, the chord let go (the chord now again); CHANGE: a new chord AT ONCE, ON THE BEAT or ON THE BAR; BASS: THE ROOT, or the LOWEST note played, under the chord |
| VOICE | one voice of the chord now (LOWEST, SECOND, THIRD, HIGHEST), each new chord reached by the nearest notes: on four tracks, a choir; PASSING: a neighbour off the beat; OCTAVE, RANGE, CHANGE at the bar, DOUBLE an octave up |
| BASSIST | a bassline from the chord now: ROOT, ROOT FIFTH, OCTAVES or WALKING, and a LEAD-IN to the next chord (a half step under its root, or a step of the key over: APPROACH from below, above or either); OCTAVES, PASSING, RANGE |
| COUNTER | a second melody against another track, by counterpoint: a consonance on each beat, no parallel fifths or octaves; AGAINST: how much it moves the other way; DISTANCE (near, an octave, two), HOLD (2 or 4 steps), LEAPS, RANGE |
| MOTIF | the first notes you wrote (LENGTH), developed over a phrase: A, A' (MOVE notes along the key), B (CONTRAST: upside down, backwards or both), in a SHAPE (A A' B A, A A' A'' B...) |
| SHEPARD | a rise (or fall, or both) that never ends: a step on each note (a SEMITONE, THE KEY's, a WHOLE TONE, a MINOR THIRD, a FIFTH), in 2-4 OCTAVES at once, the top fading out as the bottom fades in (Shepard's tones) |
| TENSION | a PHRASE (1, 2, 4 bars) that wanders from HOME (the key or the chord now), further and further (REACH), and comes home by its last beat; QUESTION: the first ends on the fifth, the next at home; SURPRISE: every other on the sixth |
| GRAVITY | notes thrown up from FLOOR, falling back and bouncing, each bounce lower and quicker; settled, thrown again. HEIGHT in key notes, TIME: the first arc. VARY: each throw up to half again higher or lower; INVERT: upside down, FLOOR the ceiling; REST: so many more steps settled; NOTES: THE KEY's, or THE CHORD's |
| TWELVE | a twelve-tone row: all twelve notes once each, then again IN TURN (forwards, backwards, upside down, both), THERE AND BACK, at RANDOM or AS IT IS; MOVE: semitones on each time round; a NEW ROW every 4, 8, 16. Added, its track's KEY goes FREE |
| MODULATOR | notes from a MODULATOR: where it is at each hit, between LOW and HIGH, on THE KEY's notes (or THE CHORD's, or ALL 12): LORENZ melodies, BOUNCE arpeggios, PHRASE rising lines. Stopped, the screen shows its last pass. HOLD: a new note every N hits, between them the last again; SMOOTH: at most so many notes from the last; INVERT: high when the modulator is low; JITTER: a little dice in where it is |
| OVERTONE | a ROOT's harmonic series (THE KEY's, THE CHORD's, or a note, in its OCTAVE): partials FROM to TO (1-16), each its nearest note, UP, DOWN, UP DOWN, at RANDOM or a WALK (a neighbour each time). The 7th, 11th and 13th are in no key: added, its track's KEY goes FREE |
| TUNES | a tune's notes on the hits, in turn: 36 old ones (folk, chant and classics, each published before 1929): ODE TO JOY, FRERE JACQUES, GREENSLEEVES, TWINKLE, KOROBEINIKI, MOUNTAIN KING, FUR ELISE, GYMNOPEDIE, CANON, ENTERTAINER, SCARBOROUGH, DIES IRAE, SAKURA, DRUNKEN SAILOR, AMAZING GRACE, AULD LANG SYNE, LONDON BRIDGE, MARY'S LAMB, LA CUCARACHA, LULLABY, JINGLE BELLS, MORNING, SWAN LAKE, YANKEE DOODLE, CAN-CAN, WILLIAM TELL, TOREADOR, HABANERA, BUMBLEBEE, TURKISH MARCH, MINUET IN G, FUNERAL MARCH, BLUE DANUBE, TOCCATA, SUGAR PLUM, SPRING. NOTES: THE KEY (its degrees in the key, from FROM's root: a minor tune in a major key turns major) or ITS OWN (its own intervals, sharps and all; a KEY other than FREE still pulls them in). FORM: AS IT IS, BACKWARDS, UPSIDE DOWN, BOTH; VARY: now and then a note bent a step or an octave, or one skipped or played again. **SEL + EDIT** writes it as the track's own steps, its rhythm too (up to 8 bars), and makes the pitch and the first rhythm module STEPS (SEL + OCT+: back). Drawn: the whole tune, the note now lit |
| CHANGES | change ringing, as church bells: 4-8 BELLS (THE KEY's notes down from TOP, or THE CHORD's), each hit the next bell of the row, each row in a new order by the METHOD, neighbours swapping, till rounds come back (the plain course): ROUNDS, PLAIN HUNT, PLAIN BOB, GRANDSIRE and STEDMAN (odd bells; an even number's last rings last, the cover), CAMBRIDGE (Surprise Minor or Major). Drawn: the rows, the treble's line through them. BACKWARDS: each row from its last bell |
| DIGITS | a NUMBER's digits, each a note of the key that many up from FROM (0 FROM itself, 7 an octave up): PI, E, GOLDEN, ROOT 2, ROOT 3 (500 digits each, then round), or a fraction's loop: 1/7 (142857), 1/13, 1/17 (16 digits: a bar), 1/19, 22/7. START: 10 digits in each; LOOP: ALL, or so many and again. NOTES: THE KEY's, or THE CHORD's; MIRROR: down from FROM |

**FX** (42): what happens to the notes on the way out, in their order (and last, the track's KEY: The key, below)

| Kind | Modules |
| --- | --- |
| notes | CHANCE (each plays with a chance; KEEP the accents, the one or the beats; LOCK the same dice for 1-16 passes; QUIET ones go first), SHIFT (semitones, every Nth step from OFFSET, IN KEY as scale steps, ALTERNATE up and down), SCALE (a scale, THE KEY or THE CHORD now; LEAVE some outside, ROUND up or down, or DROP them), MUTATE (changes that stick and build up; FREEZE, HISTORY plays a past pass: on six tracks and lanes at once), WEIGHTS (how likely each note name is), CLIMB (each pass up by an interval to a limit: wrap, fold, hold; IN KEY; DRUNK: up or down at random inside the limit; WHERE: all, on or off the beat), MIRROR (upside down, IN KEY, round a fixed note, the FIRST of the pass or THE KEY; or backwards with the rhythm kept; ALL, the LAST HALF or ALTERNATE steps), TINTIN (Arvo Part's bells: with each note one of a triad's three, never its own: the 1ST or 2ND above or below, or by TURNS; TRIAD: THE KEY's or THE CHORD's; LEVEL, LATER, OCTAVE; ON all, the accents, beats or offbeats), HARMONY (a third, fifth, triad, seventh or the chord, in the key; ON the accents, beats or offbeats, EVERY Nth, an OCTAVE away, LATER as a strum), KEYED (follows another track's key, each note, beat or bar; the nearest way, up or down, or to its octave; IN KEY), PEDAL (every Nth note, EVERY counted from each pass, back to a pedal: THE KEY's root, THE CHORD's, the LOWEST it hears, or ITS NOTE; STYLE: REPLACE the note, BETWEEN (half a step after it) or UNDER (with it)) |
| rules | RULES (a note plays only when its rule says: A:B, FIRST, FILL, AFTER YES / NO, on the steps WHERE chooses; OTHERWISE a no is DROPPED, SOFTER or AN OCTAVE DOWN; DROP: the chance a yes goes anyway; OFFSET: A:B's passes moved on; KEEP the one or the beats), ERODE (notes fall away pass by pass, always the same first, at random, from the end or the softest, and BLOOM back after a HOLD; KEEP the one or the beats; SOFTEN), FORM (AABA, ABAB, ABBA...: each letter's first time kept and played again when it comes back, on four tracks and lanes at once; VARY, B SHIFT, a FILL at each section's end); BUILD (every 4, 8, 16 or 32 bars a riser over its last LENGTH bars: the notes ratchet 1, 2, 4, 8 a step, climb RISE semitones, louder, the filter opening; then GAP quiet, and the drop; every track's BUILD counts the same bars, so a few at once rise together; RATCHETS to 8, to 4 or NONE; IMPACT: the drop's first step accented; DOWN: it falls), JACKPOT (every 1-8 bars three reels spin (REELS: one held blank; LUCK: more alike; NO BREAK; PRIZE: rising, a roll, an octave), ODDS how often each stops on a symbol: PITCH an octave up or down, a fifth, an octave and a fifth; TIME double, half, ratchet, late; FEEL accents, swing, a break, short; for those bars; three alike: the jackpot, a fill; the reels drawn, spinning the last beat) |
| order | PATH (backward, pingpong, random, wander, over a window from START, LENGTH steps; LOCK keeps a random order 1-16 passes), ROTATE (later or earlier, moving on every N passes, WITHIN groups of steps, BACK to the start after N moves, or BOUNCE back and forth), SHUFFLE (pairs, beats, halves, a new random order; KEEP the one or the beats, LEAVE some, FROM a step on, ALTERNATE with straight), XY (the steps as a grid: columns, snake, diagonals, spiral, a KNIGHT's jumps, WANDER; FLIP it, CYCLE the paths, START anywhere), SPEED (the track at HALF, DOUBLE, DOTTED, TRIPLETS or QUARTER speed, still in time: with WHEN EVERY 4, a fill; FOR 1-3 beats of each bar, OFFSET, REVERSE) |
| more notes | RATCHET (2-8 in a step, even, faster, slower, fading; each moved by PITCH, IN KEY; ON the accents, beats or offbeats; SPAN 1-4 steps), ECHO (comes back quieter, on voices of its own; IN KEY: PITCH in the key's notes; SHORTER each time; WHICH: ALL or the ACCENTS; DRIFT: each a little later, as tape), ARP (below; the ARP button opens or adds it), GRACE (flam, drag, a note above or below, IN KEY or FROM the LAST; ON the accents, beats or offbeats; SPACING), STRUM (a chord's notes one after another: FADE, CURVE faster or slower, RING, LOOSE), CONNECT (rests filled leading to the next note: all, JUST BEFORE or JUST AFTER a note, the LONGEST rest, IN KEY, LEGATO), GHOSTS (quiet notes in the rests, the offbeats or just before a note: the last note, the next, a neighbour or the root; LENGTH; DOUBLE), MERGE (another track's notes, with this track's sound; LATER as a canon, only in rests or on notes, IN KEY, SOFTER), REPEAT (beat repeat: at START a SLICE, 1/32 to 1/2, of what plays, again and again for LENGTH beats; SHRINK: each time half as long; PITCH and FADE each time), HOCKET (tracks take turns at one TRACK's line, by NOTE, 16TH, BEAT, BAR or at RANDOM: this one plays PART of OF; on that track itself the other turns are heard, not played; OCTAVE: its turns UP or DOWN one; SWAP: the parts move round every N passes; DOUBLE: the chance it plays another's turn too); ORNAMENT (on notes AT LEAST so long: a TRILL with the note above all its length, a MORDENT, a LOWER mordent, a TURN; 32NDS, TRIPLETS or 64THS; in the key; INTERVAL: its neighbour 1-3 key notes away; SOFTER: all but its first. RECESS: the drummer's: FLAM, DRAG, RUFF, ROLL, on every hit or the accents; QUIETER: the graces; WIDE: them further apart), TRADE (every other 1-8 bars another track's part: its NOTES on this one's rhythm, its RHYTHM with this one's notes, or BOTH; KEEP moves them by octaves into this one's range; two trading with each other: a swap; FLIP: the other bars; OWN: the chance a step keeps its own; OCTAVE: what it takes UP or DOWN one), BIRDS (each note, CHANCE of them, a bird's call 0-3 octaves up: CHIRP, FALL, TRILL, WARBLE, CUCKOO, two birds' ANSWER, or DAWN, any; 2-8 quick notes in the key; SOFTER; WITH NOTE: the note still under its call; SLOW: a call over two steps) |
| feel | HUMAN (a little late, a little uneven; DRIFT slowly, LENGTH uneven too; ON TIME on the accents or beats; LAID BACK), DYNAMIC (louder and softer: rise, fall, arch, wave, beats, random, offbeats, a swell each beat; OVER 1-8 passes, ALTERNATE, LENGTH too), TIDES (louder while another track is busy, or AGAINST it; LENGTH too; THIN; HEARS all the others), DUCK (softer, or gone, where another track hits, back over LENGTH 16ths: a sidechain on the notes; ACCENTS: only its accented hits; INVERT: louder, not softer), GROOVE (swing for one track: each second 16th later, 54% to 71% or TRIPLETS; LAID BACK; LOOSE; 8TH SWING, LAZY, DRAG, BROKEN; the late ones SOFTER, SHORTER; a RAMP), PHASE (drifts later and back over many passes, Steve Reich; ONE WAY or WANDER, OFFSET, ON TIME, up to a step), WARP (a worn tape: wow at a RATE, flutter, dropout, SMEAR, worn in over an AGE, tape STOPS), WORN (a tape loop falling apart: each pass every step darker, quieter, later, then a hole, at its own pace, by RATE; NEW TAPE: as it was every so many passes; DULL, QUIET, HOLES, SAG: how far each goes; KEEP the one or the beats), ACCENTS (its own accents: PULSES spread over LENGTH steps, counted on and on, so 3 or 5 pull against the bar; the rest softer by DEPTH; LONGER: the accents held; ROTATE: a step on every N passes; DROP: the chance one of the rest goes) |
| MIDI | CC OUT (each step that plays also sends CC number CC: its VELOCITY, its NOTE, its own 16 VALUES (STEP 1-16, on its pages), RANDOM, or a modulator; on the track's CHANNEL or one of its own, whatever OUTPUT is) |

Every FX has a **WHEN**: ON, SOMETIMES (a pass at random), EVERY (Nth pass), FILL (while SEL + ARP is held), ALTERNATE.

**The ARP** plays its notes over OCTAVES, one after another in its MODE: UP, DOWN, UP DOWN, RANDOM, AS PLAYED,
CONVERGE (outside in), THUMB (the lowest between each of the others) or WALK (a neighbour, either way). **RATE**: 1 to
4 A HIT (on the track's rhythm: EUCLID or RANDOM shape the arp), or at its own speed, 1/32 to 1/2 with triplets, through
the rests too. **SOURCE**: THE STEP (its notes; at its own speed, kept until the next), THE CHORD (the chord now), THE
KEYS, or a TRACK (what it played the last bar). **Hold keys on its track while it plays** and it plays them, in time
(on a track with nothing written, a 16th each); let go and it plays its SOURCE again, or with **LATCH** on they stay
until you play a new chord. Stopped, the keys play as keys. Sets saved before: 2 A HIT, as they were.

**Writing a line** (SEQ, on the 16 white keys):

- **A tap selects a step** (an empty one gets a note, the last you used); a tap on the selected step turns it off.
- **Removing steps:** hold one or more steps and press **OCT-**: they go, the steps after them move up (each with its
  velocity, length, flags, locks, and each module's memory of it), and the track gets that much shorter.
- **Clearing:** hold **SEL + OCT-**. At 1 s every step is empty and its settings as new (the modules stay); keep
  holding to 2 s and the whole track is cleared: STEPS and STEPS, 16 steps, the routes into its modules gone, its
  sound kept.
- **Undo: SEL + OCT+** brings the chosen track (or lane) back as it was before the last change to it: a clear, a
  remove, a module chosen (one undo for a turn through the list), copied in or moved, DICE, RE-ROLL, a paste, a
  capture, a track copied in, step record. Again: redoes it.
  SEQ's first pages are the selected step's: NOTE, VELOCITY, LENGTH, ACCENT (louder, the filter's envelope deeper);
  then SLIDE (glides into it without starting again), CHANCE, LATE (up to half a step); then **TRIG** (OLDSCHOOL): its
  CONDITION (FILL, NOT FILL, FIRST: its first pass since PLAY, NOT FIRST, PREVIOUS: the track's last condition met,
  NEIGHBOUR: the track above's, 1:2 ... 8:8: pass A of every B), and its retrigs: COUNT (2-8 hits), RATE (1/8 to 1/96),
  FADE (each louder or softer); then **LOCKS**: its own CUTOFF and DECAY, the list of its locks beside the track's own
  values, and CLEAR (every lock of the step). No key needs holding (hold several steps to set them together). SELECT
  on: the track's STEPS, DIVIDER, OUTPUT, MUTE, then the VIEW.
- **Locks** (OLDSCHOOL, as an Elektron's): **hold a step in SEQ, press ENV still holding it, turn any knob**: that
  knob plays its own value on that step only (several steps held: all of them; SELECT turns ENV's pages). ENV shows
  the step's sound, its locked knobs' names inverted; turned back to the track's value, a lock lets go. Not ENGINE,
  PRESET or MORPH. Pan, the sends, drive, crush, lo-fi and tape are the track's own: their locks hold from the step to
  the track's next note; the rest are the note's own voice's. A step takes 8, a track 128; kept with the set (each
  track's bank, after it), moved and copied with their steps (removed, SEL + STEPS), undone with them. The bars: a
  square, locks; an outline, a condition; two ticks, retrigs. Stopped, a tapped step plays without its locks. **SEL + STEPS** right: twice as long, the steps (their locks, conditions, retrigs)
  copied after (16 to 32 to 64...); left: half (the rest kept, unheard). One turn, once; SEL + OCT+ (undo) brings it
  back.
- **SEQ > WRITE** (OLDSCHOOL; after VIEW, three pages): the track's steps written from its own settings. **PRESETS
  right** writes (again: another), **left** goes back (8 deep; right again: forward); **SEL + SEQ** writes from any
  SEQ page; SEL + OCT+ brings back the steps from before. A knob turned after a write rewrites it with the same dice
  (DENSITY up adds notes and keeps the others; LENGTH changes only lengths); once the steps are changed by hand the
  knobs only set, for the next write. Written: notes, velocities, lengths, accents, slides (chances and lates none);
  the locks and the modules stay (STEPS added to a stack without them).
  **WRITE**: STEPS, DENSITY (how many play), LENGTH (1/16-16/16, or MIXED), RHYTHM (FREE, ON THE BEAT, OFFBEAT,
  SYNCOPATED, EVEN: spread out as a euclid, BURSTS: runs and gaps). **WRITE NOTES**: SCALE (THE KEY: the set's or the
  track's own; or a mood of its own on the key's root, from a list as the KEY's MOOD), LOW NOTE and RANGE (1-4
  octaves; as new by the track's part: a bass from C2, an octave), SHAPE (WALK step by step, LEAPS, RISE, FALL, ARCH
  over each bar or each repeat, CHORD TONES: the scale's 1, 3, 5, PEDAL: the root by turns, ONE NOTE). **WRITE
  MORE**: REPEAT (OFF, 2-8, 12 or 16 steps: the first steps again and again), VARY (how many of the repeats are their
  own), ACCENTS, SLIDES (how many get one). Each track keeps its own, saved with the set.
- **Step record**: REC in SEQ. Every key (or MIDI note) writes the selected step and moves on to the next; SEL
  tapped leaves a rest; OCT- / OCT+ move the keys' octave; REC again (or leaving SEQ) is done.
- **PRESETS in SEQ moves the selected step**, one at a time, the page following (stopped: each heard as it's
  reached); **SEL + PRESETS** rolls the track's notes (as HOME > DICE with only NOTES on; left: back; on LANES: the
  chosen lane's).
- **The piano roll** (SEQ's view; its page's knob 1 for LIST, GRID, BARS): a note name on every row, 16
  steps a page (OCT- / OCT+), the written note an outline and what played solid, joined by a line when a module moved
  it; under it the selected step spelled out: "STEP 3: C3 > G3 BY SHIFT".
- Outside SEQ, **the keys light the chosen track's note** as it plays (the keys that pick something keep their own
  lights).
- A fresh start (nothing saved) is **a new set**: all of it cleared, track 1 a plain bass line to start from.
  To start one: GLO's first page, PRESETS chooses **a new set** or **the demo** (four tracks that change themselves),
  SEL starts it (unsaved changes go).
  The same page shows when the firmware was built.

**If the white keys play notes in SEQ instead of choosing steps**, fm1-dock's **LOCAL** is OFF (SEL + HOME held → OPTIONS
→ LOCAL → SEL turns it ON): then the keys reach OLDSCHOOL only as MIDI. OLDSCHOOL takes MIDI notes F3-G5 in SEQ as
its keys anyway and says so once, but elsewhere (the black keys' slots, modulators, scenes, mutes) it needs LOCAL ON.

The screens show what happened to every note: solid = played as written; the written note dim and the played one
solid = a module changed it; an outline = dropped; small = added. The step playing is spelled out: "7: C3 > G3 BY
SHIFT". The notes come in four views (PRESETS on SEQ): LIST, GRID, BARS, ROLL; BARS and ROLL zoom out to 32, 64 or
128 steps (SEQ's second page). BARS, 16 steps on screen, is a column a step: on top the note as it plays (inverted: a
module changed or added it; struck through: written but not played), its pitch as a bar, then how it plays: velocity
as a lighter bar (striped: CHANCE under 100%), length as a line, a square for a lock; under them the chosen step
spelled out. ROLL draws a changed note where it plays, a line through it. The clock is internal (tempo, swing; **tap it** on GLO's first page: four taps on
any white key, unless KEYS is TRANSPOSE) or MIDI clock (USB, Bluetooth or the jack).
Following it, a flywheel: fm1-dock stamps each pulse as it comes in (to 0.5 ms, even while a render runs), and the
steps run on a line through the last 4 beats' stamps, 12 ms behind the pulses (and NUDGE): even the first one, so two
FM-1s on one clock start and stay together, and pulses late or in bunches don't bunch the notes. A tempo change starts a
new line within 3 pulses; a box that sends its clock always keeps its line through START (the first step on it). PLAY
here on a running clock starts on its next step. From Ableton Live: Sync on for each FM-1's output port (Settings, Link,
Tempo & MIDI); its MIDI Clock Sync Delay (shown with the port picked) a little negative, -12 ms to begin with, lines
the FM-1s up with Live's own sound: set it by ear, it goes with Live's buffer; NUDGE (GLO > LINK) trims each FM-1,
±20 ms. On its own clock, a block of sound the FM-1 lost to a render that ran far over (counted
by its 24 MHz timer) is still counted, so the tempo never drags.
SAVE held keeps the whole set,
scenes, song and LANES included; sets saved by the versions before (OSQ7, OSQ8) still load, their four scenes as INTRO, A, B and
BREAK if GENERATE wrote them, else as A, B, C and D (the first versions', OSQ4-6, no longer; a set saved now does not load
in an older version). A set saved with drums loads with each drum track and lane a plain synth, muted, its steps kept.

## Generating

**HOME > GENERATE** builds a piece in a **STYLE**: RANDOM (one of the others), AMBIENT, IDM, TECHNO, ACID, DUB TECHNO,
BREAKS, HOUSE, LO-FI, GARAGE, DOWNTEMPO or ARCADE (KNOB 1, or PRESETS: PICK, each style's tempos, keys and parts on the screen). Each style has
**its own parts**: three on the first tracks, a fourth at COMPLEX 50, a fifth at 80 (TECHNO: a bass, a riff, a stab;
a dark pad, metal. ACID: the 303, a stab, a pad; a bleep, a second 303. DUB TECHNO: the chords, the sub, the haze;
blips, a siren. HOUSE: piano or organ chords, the bass, strings; an organ or flute line, keys. BREAKS: the bass on the
break's kick, a pad, a stab; a hoover, a bell. LO-FI: the keys, the bass, a flute; tape, a celeste. IDM: glitched
chimes, a bass, a glass pad; a sync lead, pings. GARAGE: an organ skipping, the bass, a chopped lead; a pad, keys.
DOWNTEMPO: the keys on a wearing tape, a sub, a dark pad; a slow lead, a marimba or celeste with TINTIN's bells. ARCADE:
a tune, the bass, arpeggios, all on the CHIP engine, drums with their bits crushed; a second tune, a pad), each written as the style plays it: a line from a few of the
style's own (an offbeat bass, house's chord stabs, dub chords drowned in echo; at COMPLEX a second bar, its last beat
turned) or by SEQ > WRITE with the style's knobs (a 303's accents and slides, IDM's odd lengths), a sound from three
of the style's, each as loud as the part should be (each build that patch nudged a little: its filter, decay,
brightness, never its pitch; one time in eight any factory sound of its kind instead, on the lighter engines; GARAGE, DOWNTEMPO and ARCADE only their own; ACID
always its 303), its sends and an FX or two. **TRACKS** (KNOB 4: 1-8;
8 in a new set) is how many tracks the next build fills: the parts on the first, more on the rest (the style's others, then
leads and bells by turns, made from the hook), and the drums always on the **last two**, the DRUMS engine: a kick and a KIT (a snare or
a clap, the hats, a perc). **Whose drums**: each style has four of the eleven kits below (TECHNO 909, INDUSTRIAL, MINIMAL,
TRIBAL; LO-FI DUSTY, ACOUSTIC, DEEP, 808; GARAGE 909, 808, 606, MINIMAL; DOWNTEMPO LO-FI's; ARCADE 606, ELECTRO, GLITCH, 808), one build in four takes any of them, the last build's never comes twice
running, the kick is from another of the style's one time in three, and each is nudged a little. The perc is chosen each
build too (a bar of busy hats with none gives two of its steps to one). They play one of the style's drum patterns (TECHNO, ROLLING, FOUR FLOOR, MINIMAL; ACID;
ELECTRO, HALF TIME, FOOTWORK, BREAKBEAT, DILLA; the newer styles' below), now and then a hat only every other pass
(TRIG), a drum again cutting its last as a kit's would (a hat the hats); to leave the drums to RECESS, put them out of every section on SECTIONS. Each style
keeps to three of the engines and the drums (more at once and the FM-1's flash cache runs out of time). With SONG OFF the lines along with the hook wait, muted, for you to bring in. The LANES go off (unless kept). The
first **pad is a chord lane**: its steps 4 or 8 chords (CHORDS: WRITTEN; COMPLEX: sevenths or added ninths, and now
and then a borrowed chord), and the stabs play THE CHORD, all of it (the pad then a note of it at a time, IN TURN:
the voices are ten). **COMPLEX ALL** (one click past 100): each part keeps its written line, the pad its chords, a
bass its BASSIST or break, the drums their pattern; the style's other modules go, and 2 to 6 of **any module** go on
each track instead (AMBIENT: on the lanes that play), their knobs rolled as the module DICE rolls them, from a shuffled
deck of all of them (not LISTEN, CC OUT, THRESHOLD, MODULATOR or TRADE: they need your input or gear) dealt on from
build to build, so every one comes up before any comes again; ENDLESS deals from it too. **DENSITY** sets how many notes. **SEL** builds. The black keys **keep** a track as it is
(lit); with none kept, the key, the shared effects, the **tempo** and the swing come from the style too (AMBIENT
60-90 BPM, IDM 85-160, TECHNO 130-138, ACID 130-142, DUB TECHNO 116-124, BREAKS 128-138 or 170-176 jungle, HOUSE
120-126 with a little swing, LO-FI 70-90 swung, GARAGE 130-136 swung, DOWNTEMPO 84-98, ARCADE 140-168; following USB clock or a LINK, the tempo stays). **ENDLESS** (on
HOME > MOVING, KNOB 3: 4-32 bars) builds one track again every so many bars while playing, in turn (the kick stays as
it is), so the piece keeps changing. The screen: the style, the tempo and the key on one line; a row a track, its part
(or KEPT) and its sound, and with SONG ON a box under each section, filled where the track plays, empty where it rests.
**EDIT** there opens the chosen row's sound (ALGORITHM chooses the row) in the list of sounds, as PRESETS does on ENV;
EDIT again keeps it, HOME puts the old one back. A sound you pick is yours: with SONG ON it goes into every section that
had the old one (B's other sound stays), and ENDLESS keeps it when it builds the track again (SEL builds the style's
sounds again).

**With SONG ON** (HOME > SONG), GENERATE writes eleven **sections** too, and a song through them: one of the style's three
**forms**, never the last one again (TECHNO: 16 and 32 bar sections, a BUILD into the DROP; HOUSE, ACID, BREAKS: 8 to 32;
DUB TECHNO, AMBIENT: long ones fading into each other; GARAGE, DOWNTEMPO: 8 and 16; ARCADE: 4 and 8; LO-FI: 4 and 8, mostly straight cuts; IDM: odd lengths, stutters
and surprises), each entry with its **ENDING** (one in four of the fills and stops another than the form's). It starts
from its first entry and goes round again; the sections and the song are yours to edit after; SONG OFF leaves them as
they are.

| section | what it is |
|---|---|
| INTRO, OUTRO | the kit and the pad; the OUTRO with the kick |
| A | the beat, the bass, the stabs and the hook |
| A2 | A and the pad |
| B | other chords (another of the style's progressions, the basses pulled to it, KEY: THE CHORD), and no hook: the beat, the bass, the stabs, the pad (a busy style: the stabs in another sound) |
| B2 | the stabs out, the hook's answer and its other lines in |
| C | A's chords, no kick and no stabs: the kit, the bass, the pad, the hook |
| D | B's chords and the hook over them, its answer; one song in three lifts it (its KEY 2, 3 or 5 semitones up), home again after |
| BUILD | the kit, the stabs, the pad: no kick, no bass, no hook |
| DROP | the beat, the bass, the stabs, the pad, the hook and the line along with it |
| BREAK | the pad and the hook |

**Room to breathe**: a song has **one hook**, the first top line (a LEAD or a BELL): a phrase of two bars in one of the
style's rhythms, with rests, the second bar the first again and home at its end (TECHNO's riff and IDM's glitches are SEQ >
WRITE's; ACID's is its 303). Every other top line is made from it: the second ANSWERS with two or three notes in its longest
rest, every other time round; the next goes ALONG a third above, softer, or in the calm styles (GARAGE, DOWNTEMPO, LO-FI, DUB
TECHNO) holds one LONG note a bar; all of them in the chord now. So at most five parts and the beat play at once, three in A.
ENDLESS building the hook again makes the others from the new one.

AMBIENT's sections are its lanes: INTRO two, A five, B and the DROP all eight (B, C and D with the bells' and the plucks'
other sounds; B's and D's other chords), BREAK the drone; the pad throughout. What's written in a track's steps is the same in
every section (its LINES, below, how they're played). ENDLESS, with the song on, puts each track it builds again into every section (its mutes and its chords as
each has them).

**A song is one piece**: two progressions (A's and B's), the same written steps everywhere, and how a section plays them,
its **LINES**: WRITTEN (A, the BUILD, the DROP), VARIED (A2, B, D: every other time round the last quarter is another
ending), ANSWER (B2, C: the second half first, a top line's a third up in the key) or SPARSE (the BREAK, the OUTRO: every
other note, twice as long). They're for the top lines and the stabs, VARIED for the bass too; the drums, a pad's chords
and AMBIENT's lanes play as written. Half the songs play the BREAK at HALF speed instead. **SELECT on HOME > SECTIONS**
turns to each section's LINES, KEY (-12 to +12, all but the drums) and SPEED (FULL, HALF), yours to set.

**The last 8 builds** come back with OCT- and OCT+ on GENERATE: a build is kept as its dice and its knobs (12 bytes), so
it's made again just as it was built; what you changed since goes (hold SAVE for that: the set). SAVE, tapped, stars the
one you're on: stars (7 at most) aren't pushed out by new builds and stay with the power off, until an update changes
what GENERATE writes for them (`GEN_VER`, `GEN_SAME`: a test knows each style's song from a seed, and fails when it does).

**HOME > SECTIONS** shows them all: a row a section, a column a track, filled where it plays. A **black key** (1-11)
chooses one and plays it, a **white key** (1-8) puts a track in or out of it; the knobs: SECTION, TRACK, PLAYS and
**VARY**, which makes another version of that section as A2 is made from A (left: back as it was). SEL + a black key
keeps the set as it is now there, by hand. The sections share what is the same in them (whole, they'd take 18 KB of
RAM; the pool holds 36 different track settings, GENERATE uses up to 17): when it's full the screen says NO ROOM.

**AMBIENT** builds otherwise, with no beat: **LANES** on the first track not kept, as 8 loops (bells, a kalimba or
music box, a pad as a HOLD drone, a flute or bowed string, a texture; the last three muted, for you to bring in;
resonators, swarms and a texture only: more engines at once and the FM-1's flash cache runs out of time), each one or
a few notes, a playing lane's notes new every 16 bars (**CHANGE**: GENERATE's knob 4 when the style is AMBIENT, where TRACKS
is otherwise; OFF, 4-64 bars, at once as it plays), pulled into the chord now (the LANES track's KEY: THE CHORD), each its own odd length
(7, 9, 11 ... 31 steps) at a slow divider and its own
DRIFT (0.1 to 1 %, slow or fast: a few cents off, as tape), so they drift in and out of phase as Eno's airport tapes do; a drone pad on the next, the chord lane (4 or 8 chords,
two bars each, held to the next: triads, SUS 2 or ADD 9; a SWARM on VOICES CHORD, so each chord is one voice); the rest left empty. ENDLESS rebuilds those two only.

**The newer styles** pick one BREAKS pattern for the build (DUB TECHNO: TECHNO, FOUR FLOOR, MINIMAL, STEPPERS; HOUSE:
HOUSE, DEEP HOUSE, TECH HOUSE, UK GARAGE, DISCO, AFRO HOUSE; BREAKS: AMEN, JUNGLE, ROLLER... at jungle tempo, or
BREAKBEAT, BIG BEAT, APACHE, LEVEE...; LO-FI: BOOM BAP, DILLA, IMPEACH...): the beat's, and the bass's in BREAKS and
LO-FI (BASSIST on the break's kick: the chord's root, LO-FI's walking now and then); chords (DUB TECHNO: I IV, I VI,
I VII or I II, SUS 2 or sevenths, in a long echo; HOUSE: II V, VI V IV V... sevenths; BREAKS: minor, ANDALUSIA;
LO-FI: II V I VI, IV III VI... sevenths and ninths, HUMAN and a WARP of worn tape). GARAGE: 2-STEP (three times in five), UK
GARAGE, SPEED GARAGE, and I VI, II V, I VI II V or I VII in sevenths and ninths; DOWNTEMPO: LEVEE, IMPEACH,
BOOM BAP, DILLA, HALF TIME, and I VII, I IV, I VI VII I or ANDALUSIA; ARCADE: MOTORIK, DISCO, ELECTRO, ROCK, POLKA, and I V VI
IV, VI IV I V, I VI IV V, ROYAL ROAD or MARIO in triads.

**HOME > MOVING** lists everything that changes by itself, a row each, as it's set: ORACLE, WEATHER, HEARTBEAT, the
key's WALK, ENDLESS, WRITE (the tracks set to it), AMBIENT's CHANGE, the lanes' DRIFT, the MUTATE FX and the MODULES
that change as they play (a LOCK under its top). **White keys 1-10 hold a row still**, its settings kept (lit: moving;
dim: held), the key again moving; **SEL** holds all of it still (again: all moving). Held, MODULES repeat as PERFORM's
FREEZE has them. What's held is saved with the set. The header says **MOVING** while anything changes by itself,
**STILL** when all of it is held, and **\*** while the set has changes since it was last saved or loaded (a sum of
what a save keeps, taken once a second: put a knob back and the mark goes). Its knobs free the chosen track (the
black keys pick it) from its written steps:

- **SKIP** plays without its STEPS modules; a stack with nothing else gets a rhythm and notes in the key, in its
  part's register (the drums' tracks: their steps).
- **WRITE** writes it new steps in the key every 1-32 bars (EVERY), as its part would play them.
- **ENDLESS** (all the tracks): one built again every 4-32 bars, in turn (above).

## LANES

One track of the set can be **LANES**: 8 lanes, each **any synth sound**, each with its own steps, its own length
(one over 12 against another over 16), its own DIVIDER and its own stack of modules.

- **Make one**: ENV on a track, PRESETS past the last sound: the sets of 8, **AIRPORT** (bowls, chimes, swarm pads,
  a bowed string, a kalimba), **GLASS** (glass, bells, an electric piano, a marimba, an organ), **PLUCKS** (plucks,
  a bass, a lead, pads, brass), **CHIP** (the Game Boy's), **WEST COAST** (pings, bongos, struck metal, droplets: a
  percussion orchestra), **CZ** (PHASE DISTORTION's plucks, keys, chimes, basses, a pad) and **TAPE** (worn pianos and
  keys, a tape bass and lead, a tape loop). A set on another track moves LANES there (its lanes and
  all); on LANES, PRESETS' list (SETS OF 8) changes the set (the lanes keep their steps), and past the last set the track plays
  its own sound and steps again (the lanes are kept for later). The first time, each lane gets its STEPS and a few
  notes, rolled by its sound (as HOME > DICE does for the LANES track).
- **A lane**: ENV shows the chosen lane's sound, ENGINE first: ANALOG, FM, SWARM, RESONATOR, TEXTURE, WAVETABLE,
  CHIP, WEST COAST, PHASE DISTORTION or ORGAN, with that engine's pages as a track has them (no MORPH); PRESETS goes through the factory sounds kind by kind.
  Its steps are notes (NOTE, and a LENGTH of up to 5 steps on the second page). Each note takes a voice of its own
  from the tracks' ten, so a long release rings on under the next (five at most for the lanes, fewer when the FM-1
  is short of time: one more takes the oldest, so the tracks keep theirs and the FM-1 its time). Its notes are pulled
  into the LANES track's **KEY** (FX, the black key after FX 4). MIDI: on the LANES track's channel, as notes. The
  keys (and MIDI in) play the chosen lane, as notes (REC: into its steps).
- **HOLD** (SEQ's lane page, in MUTE's place): the lane's one voice held while it plays, each step
  gliding it on to that step's note and swelling or softening to its velocity: a drone. Muted, stopped, HOLD off: let
  go.
- **SEQ** shows all 8 lanes, a row each, the steps the lane played (written: solid, a module's own: small, dropped: an
  outline), the playhead in each. **PRESETS** moves the selected step, **ALGO** chooses the lane (as on HOME > LANES; the black keys still choose
  the track), **SEL + PRESETS** rolls the chosen lane (left: back); the
**white keys** are its steps, as on a synth track
  (a tap: on, the chosen one again: off); its pages: NOTE, VELOCITY, ACCENT, CHANCE; LATE, LENGTH, a step's own TONE
  and DECAY; the lane's STEPS, DIVIDER, OUTPUT and HOLD. **SEL + a black key 1-8**
  mutes a lane (the black keys alone still choose tracks).
- **HOME > LANES** (after TRACKS): the 8 at once, RECESS-style: each lane's name, length, divider and DRIFT, its 32
  steps (from the page its playhead is on) and playhead, so the phasing shows. ALGO picks the lane; the knobs: STEPS,
  DIVIDER, LEVEL, **DRIFT** (SEL + STEPS: twice as long, the steps copied after). The **black keys mute a lane at the
  next bar** (blinking till then; again: as it was; stopped: at once). No LANES yet: PRESETS puts them on the chosen
  track.
- **DRIFT**: the lane a little slow or fast, off the clock, so it slides out of phase with the others and keeps going
  (a tape loop's speed, not its length): 0, then 0.05, 0.1, 0.15, 0.2, 0.3, 0.4, 0.5, 0.75, 1, 1.5, 2, 3, 4, 5, 7.5
  and 10 %, slower to the left, faster to the right. Its voice's pitch goes with it, as tape (97 %: half a semitone
  flat); its MIDI notes stay as written. **PLAY** starts every lane together again (JUMP too). Saved with the set; not
  in scenes. (SPEED, the FX, waits on a lane that drifts.)
- **HOME > DICE** (after SECTIONS): a **black key rolls its track**, as the knobs say: **NOTES** (new steps as SEQ >
  WRITE writes them, with a new seed; a drum's by its part; STEPS added where the rhythm has none), **MODULES** (their
  knobs near as they were, as the module DICE), **FX** (their knobs, WHEN, EVERY, CHANCE), **SOUND** (a new one in safe
  ranges; off at first). The LANES track's key rolls **every lane that plays** by what plays on it: a pad a few long
  notes, a bell or pluck sparse short ones, a HOLD lane a few glides; in the key; their sounds stay. A row a track:
  its sound and what its last roll changed. PRESETS right: the chosen track again; left: back as it was (not the
  LANES' roll: eight lanes kept for that would take 9 KB of RAM). SONG ON: the knobs and the sound go into every scene
  (B's own chords and other sound stay). SEL + a black key: its mute.
- **Everywhere else** on LANES, the keys play the chosen lane (EDIT, FX and ENV show it). With REC on, they record
  where they play.
- **Modules**: every lane has a rhythm, a pitch and an FX stack,
  like a track, from a pool of **32 the lanes share** (each lane's STEPS is one of them; SEQ shows how many are in
  use). FORM and MUTATE remember whole passes: four and six tracks and lanes at a time can have each. SEL + ALGO copies a module to the
  next lane; modulation, scenes, the song, undo and SAVE take the lanes in too.
- **GENERATE** turns LANES off unless its track is kept; AMBIENT makes LANES of its own (above).
- The LANES track's own MUTE mutes all its lanes, and its OUTPUT (GLO > MIDI) is where they all go: a lane plays to
  what both its own OUTPUT and the track's have (the lanes start at BOTH, the track at VOICE: the track's OUTPUT to
  MIDI sends every lane out; a lane's own to VOICE keeps it in). Its own steps and modules wait while it's LANES. **SEL + REC** on a lane: what it played becomes its steps.

## MIDI out

A track's **OUTPUT** (SEQ's track page, or GLO > MIDI): **VOICE**, **MIDI** (its notes out, its voice silent),
**BOTH**, or **OFF**. Out over fm1-dock's USB MIDI (and Bluetooth MIDI, when a central listens).

- **The notes** go out on the track's channel as they play, on the block they fall in: velocity, an ACCENT at 127,
  the note's length as its gate (LENGTH and all), a SLIDE tied over (the next note on before the last one off).
  Chords, echoes, ratchets, all of it.
- **LANES** sends each lane's notes on the LANES track's channel.
- **GLO > MIDI**: every track's channel and OUTPUT, the chosen track's on the knobs (CHANNEL, OUTPUT), and **CLOCK
  OUT**: on its own clock, 24 a quarter, START with PLAY, STOP with stop
  (on by default; none while it follows USB clock). The clock stays straight under SWING (the other end swings by its
  own) and breathes with HEARTBEAT; it never drifts from the steps.
- **The keys** play out too, on a track set to MIDI or BOTH (on LANES, as the chosen lane's notes). A
  note that came in over MIDI isn't sent out again, but a computer echoing OLDSCHOOL's own notes back in will play
  them: turn its MIDI through off for the FM-1.
- Saved with the set. On an fm1-dock from before `midi_out`, it all goes out from the main loop instead (up to a
  screen's drawing late).

## The key, scenes, the song

**An entry's ENDING** (HOME > SONG, KNOB 3), how it goes into the next: **CUT** (straight, as ever), **FILL** (the drums
roll over its last half bar, one of four ways; no kit: the notes double up), **RISER** (its last 4 bars: a snare roll, the
beats, 8ths, 16ths, 32nds, though the kit rests there, every other sound's filter opening, then a beat of nothing), **NO
KICK** (the kick and the bass out of its last bar), **SILENCE** (nothing for its last beat, the echoes ringing on),
**STUTTER** (its last beat repeats, 1/8 and shorter each time), **FADE** (every knob slides into the next scene over its
last 4 bars, the choices and mutes halfway), **SURPRISE** (one of the others, a new one each time). RISER and FADE take no
more than half the entry.

**What you turn is kept**: with SONG ON, a knob turned, a sound picked or a page rolled goes into the section you hear, and
A's into A2 too, B's into B2 (and the other way), but for what is that one's own twist (the bottom line says KEPT IN A AND
A2, once each time a section comes in), so it's there when it comes round. Mutes aren't kept: a section brings its own
back. With SONG OFF a section changes only when you keep it (SEL + its black key).

**GLO > THE KEY**: a root and a mood for everything: each track's KEY, SCALE and HARMONY follow it, CHORDS and
TONNETZ build their chords from it. Twenty-two moods: chromatic, major, minor, dorian, phrygian, lydian, mixolydian, the
two pentatonics, blues, harmonic minor, melodic minor, locrian, phrygian dominant (hijaz), hungarian minor, double
harmonic, lydian dominant, whole tone, and the five-note hirajoshi, kumoi, in sen and pelog (as twelve notes come
nearest). SCALE (the FX) has them all. WALK moves it every 1-8 bars while
playing, by DIRECTION: FIFTHS, FOURTHS, STEP UP or DOWN, RANDOM; RELATIVE (C major to A minor, the same notes with
another home, and back), PARALLEL (C major to C minor, and back), BRIGHTER or DARKER (down the modes one note at a
time, lydian > major > mixolydian > dorian > minor > phrygian > locrian, and on round the keys), MEDIANTS (the root
a third away, the mood kept: the film-score jump) or NEAR HOME (to a key one sharp or flat from home, or its relative,
or home again: it never drifts far).

**FX > KEY**, every track's last stage (the fifth black key on FX): after the FX, each of its notes is pulled into
its KEY, as the key walks. **KEY**: FREE (as the modules give them), THE KEY, THE CHORD (the chord now), BRIGHTER,
DARKER or PARALLEL (a colour of the key: over C minor, a lead BRIGHTER plays C dorian, its A raised against the
others' A flat), PENTATONIC (the key's five safest notes). **SPICE**: off the beat, the chance a note outside stays
outside (a passing note keeps its bite, the beats land in the key). **LIVE KEYS**: LOCKED (your keys play into it
too, REC records what it played) or FREE. When the key changes, a note it no longer has goes a half step to the new
key's own (C to G major: F to F#; C major to minor: E to E flat). On a track with a KEY, MUTATE moves notes by the
key's notes, not semitones, so every change lands. New tracks start on THE KEY; sets
saved before it play FREE, as they did. Scenes keep each track's KEY.

**The chord now** (what THE CHORD, VOICE, BASSIST, SCALE and HARMONY's THE CHORD follow): a LISTEN's, if one has a
chord; else a chord lane's (the first CHORDS on WRITTEN); else the first CHORDS or TONNETZ; else the key's own first
chord. **LISTEN** takes it from the keys on its
track (one key: its chord in the key; two or more: the likeliest chord they make, sevenths and suspensions too), from
MIDI on its CHANNEL (those notes only set the chord; other channels play as before), or from the tracks (the last two
beats' notes; a new chord only when it's clear). It stays till you play a new one, and is saved with the set.

**HOME again** turns HOME's pages:

| Page | |
| --- | --- |
| TRACKS | every track; the knobs: the chosen track's main knobs |
| LANES | LANES' 8 lanes at once, their phasing; mutes at the bar (see LANES) |
| PERFORM | ENERGY (every DENSITY knob: more notes or fewer), STEER (LOCK knobs down and WILD knobs up: wilder or calmer), WEATHER (both drift on their own), HEARTBEAT (the tempo breathes over 8 bars). White keys held: STUTTER, REVERSE, HALF (on the sound itself: GLO > STUTTER), JUMP, RE-ROLL, FREEZE, BURST, INVERT, FILL. Black keys: mute the tracks (held 1 s: SOLO, the rest muted; again: as they were) |
| ORACLE | every 4-32 bars a card: a knob turned (GENTLE), a track in or out (BOLD), a new FX (WILD), shown as it happens; TRANSPOSE every track; KEYS TRANSPOSE: a key sets it, from C4 |
| SCENES | the song's eleven sections: SEL + a black key keeps the set in one, a black key brings it back; FADE crossfades every knob FROM one TO another |
| SONG | the arrangement: a row a track, a column an entry (16 of them), as wide as its bars, filled where the track plays, the playhead through it; the song's bars and how long it lasts. ALGORITHM: an entry; the knobs: its SECTION, BARS (1-64) and ENDING, and SONG ON, which plays them through, and round again (GENERATE writes one) |
| GENERATE | a piece built in a style, its own parts and a beat (see Generating) |
| SECTIONS | which tracks play in which section: a row a section (INTRO, A, A2, B, B2, C, D, BUILD, DROP, BREAK, OUTRO), a column a track, filled where it plays; black keys 1-11 choose one and play it (SEL + one: the set as it is, kept there), white keys 1-8 put a track in or out of it; the knobs: SECTION, TRACK, PLAYS, VARY (another version of it; left: back); the LOAD at the top. SELECT, once more: how each plays the lines: SECTION, LINES, KEY, SPEED |
| DICE | a black key rolls its track: NOTES, MODULES, FX, SOUND (see LANES) |
| MOVING | everything that changes by itself, a white key holding it still, SEL all; FREE's SKIP or WRITE a track at a time; ENDLESS |

**SEL + REC** captures what the chosen track just played into the next empty track, as written steps.

## Modulation

8 modulators, each any of these:

| Modulator | What it plays |
| --- | --- |
| LFO | a wave (sine, triangle, saw up, saw down, square), in time with the tempo (1/16 to 16 bars) or free (0.02-20 Hz) |
| S&H | a new random value every 1/16 to 16 bars, smoothed or not; LOCK keeps them, so a loop of LENGTH values comes back |
| ENV | an envelope (attack, decay), started by a track's notes |
| PRESSURE | how hard you press a key you hold (the keys that sense it) |
| STEP | its own 16 values, one every 1/16 to 16 bars (set them on its STEPS pages) |
| CHAOS | a restless line that never repeats |
| VELOCITY | the velocity of a track's last note |
| MIDI CC | a controller from MIDI in (the mod wheel is 1) |
| BOUNCE | a ball dropped by a track's hit (harder: higher) or EVERY 1, 2, 4 or 8 BARS (one DROP knob, the tracks first): it falls, bounces lower and quicker, settles; GRAVITY, ELASTIC |
| LORENZ | the Lorenz attractor's flow, X, Y or Z: smooth, swirling, never repeating (unlike CHAOS's jumps); CHAOS low: it settles to a point |
| DRUNK | a random walk: a STEP up or down every 1/16 to 16 bars, turned back at its edges, smoothed or not |
| SPRING | a spring kicked by a track's notes (harder: further): it overshoots and wobbles back to rest; STIFFNESS, DAMPING |
| FOLLOW | a track's notes: PITCH (C4 the middle, two octaves up the top), DENSITY (how busy: every 16th the top, over about a bar), or GATE (up while a note sounds) |
| LOUDNESS | how loud a track's sound is now (its voices, a LANES track's lanes too): an envelope follower with ATTACK and RELEASE, so its notes pump what it goes to |
| PHRASE | a ramp over 1-64 BARS, from the top each time: RAMP UP, RAMP DOWN, UP AND DOWN, EASE IN (slow, then fast: a build) |
| MATH | two modulators, A and B: their SUM, DIFFERENCE, MIN or MAX; or A alone, QUANTIZED in 2-16 steps (AMOUNT) or LAGGING behind (AMOUNT: how slowly). (Multiplying is VIA.) |
| BREATH | breathing: in (INHALE: its share of the breath, eased), a HOLD at the top, out slower, a hold at the bottom; 2-20 SECONDS a breath, each a little longer or shorter, deeper or shallower; SIGHS: now and then a deep, long one |
| HEART | a heartbeat in time: lub on the beat, dub just after, each a quick fall (DECAY); every half beat, beat, two beats or bar. EXCITED: the dub sooner and harder; SKIPS: now and then a beat missed |
| ORBIT | two moons circling, the second RATIO x 0.5 + 0.56 times as quick (never a whole number: the path never quite comes round) and SIZE smaller; OUTPUT its X, Y, how far out (DISTANCE) or its ANGLE. Two ORBITs, one on X, one on Y: a pair that draws its path |
| PENDULUM | a double pendulum: LIFT both arms (10-180 degrees) and let go: low, a calm swing; high, chaos, tumbling over the top. DAMPING settles it; AGAIN lifts it every 1-32 bars (or NEVER); RATE its gravity. OUTPUT: the tip's X or Y, or the UPPER or LOWER arm's angle |
| SCRATCH | a record scratched back and forth, a PATTERN each RATE (1/16 to a bar): BABY (out and back), CHIRP (out, cut on the way back), TRANSFORMER (the fader cutting it eight times), FLARE (a click each way), SCRIBBLE (quick and tight), TEAR (out in two), or a MIX, another each time; DEPTH |

**Hold LFO and turn any knob, on any page**: the modulator chosen on LFO goes to that knob, as deep as you turn (back
to nothing, and the route is gone).

**LFO opens on the ROSTER**: every route on one list, a row each, by modulator and then where it goes: the modulator,
where (cut to fit; the chosen one's whole name, and its VIA, above the knobs), the amount, and a bar of what it does
right now (a route doing nothing: dimmed). PRESETS (or KNOB 4, ROUTE) goes up and down it; the knobs: SOURCE,
AMOUNT, VIA. AMOUNT 0 keeps the route; **SEL + EDIT removes it**. **EDIT** opens WHERE over it (PART, MODULE, KNOB,
AMOUNT; EDIT or LFO: back). The last row, **+ NEW**: SOURCE picks the modulator, EDIT where, AMOUNT makes it. **SEL + a
black key**: only the routes moving that track (its modules, steps, sound; a lane's: the LANES track's); again: all.
A black key opens that modulator's own page (its knobs and wave; STEP's values after it); LFO again: the chosen
route's modulator, then back to the ROSTER.

64 routes, each with an amount (±100 %) and an optional VIA: a second
modulator that scales it (a route VIA the mod wheel only moves while the wheel is up). A route can go to any module's
knob, a link's type and amount, an FX's WHEN, a track's steps, divider and mute, the tempo and swing, every knob of the
voice, and the modulators' own knobs. Never to which modules there are or where notes go.

What's set never changes: a modulated knob shows its name inverted, and under its value a bar: the tick where it's
set, the block where it plays now. A track's steps and divider change at the start of its next pass, never in the
middle. The first set already moves: 1 LFO opens the voice's filter, 2 LFO and 3 S&H work on track 2's rhythm, and 4
ENV (track 1's notes) on the voice's resonance.

## Controls

The controls do what the FM-1 prints on them ([the map](docs/mockups/fm1-controls.png)):

| | |
| --- | --- |
| HOME | every track; the knobs: the chosen track's main knobs / again: (LANES,) PERFORM, ORACLE, SCENES, SONG, GENERATE, SECTIONS, DICE, MOVING |
| SEQ | the chosen track's steps, **on the 16 white keys**: the selected step's pages, the track's, the view |
| EDIT | the CHAIN: every slot / again: the chosen module's own pages, page by page, then the CHAIN again (on GENERATE: the chosen row's sound, from the list) |
| FX | its FX chain, then its KEY |
| LFO | modulation: the ROSTER, every route / again: the chosen route's modulator (STEP: its values after) / again: the ROSTER |
| ENV | the chosen track's sound, a section a page with a picture / again: its next page |
| GLO | settings (PRESETS: a new set or the demo) / again: MIDI, LINK / again: THE KEY / again: the MIXER / again: EFFECTS, DELAY, REVERB, SHIMMER, CHORUS, STUTTER / again: SKIN / again: every control |
| SEL + GLO | HELP: the screen you're on, in full, on the screen (HOME's and GLO's page, SEQ's, the CHAIN, the KEY; on EDIT and FX the module's whole text, its knobs and their ranges, and what its kind does; on LFO the modulator's, or the ROSTER; on ENV the page's; over PICK, the highlighted one's). PRESETS scrolls; any other knob or a button closes it, and does nothing else |
| PLAY / REC | run and stop / in SEQ step record, elsewhere every key plays and records where the track plays |
| SAVE held | save the set (on ENV: the track's sound into one of your 48 slots; on a module's page: the module into one of your 16; on the CHAIN: the chain into one of your 8); in a list (PICK): SAVE stars the highlighted one, a favourite |
| SEL + PRESETS | DICE, on every page that has one (right: a new roll, left: back): on ENV the page's knobs (on LANES the chosen lane's); on the CHAIN, EDIT and FX the chosen module; in SEQ the track's notes (on LANES the chosen lane's) |
| HOME, SEQ, EDIT, ENV, GLO held | its pages as a list, a white key each: that key goes straight there (let go untouched: you stay where you were); a black key lists another section's pages instead (1 HOME, 2 SEQ, 3 EDIT, 4 FX, 5 LFO, 6 ENV, 7 GLO), and a white key then goes there. While it's open the keys light up to match: a white key for each page (the one you're on bright), black keys 1-7 for the sections (the listed one bright). A tap still goes on a page. A section opens where you left it (ENV: each track's own; EDIT: on the CHAIN). On HOME press the key within 1.5 s: HOME held longer with no key opens fm1-dock's own picker |
| SELECT | the page (its name under the header, inverted; then the next page's name, and which page of how many) |
| ALGORITHM | the track |
| PRESETS | what goes here, from a list on the screen (PICK: the first turn opens it, then each is tried; a black key a group, a white key its number; EDIT or the same key again keeps it, HOME or anything else puts the old one back): the module in a slot (EMPTY first; a click a step, tried where it rests), the sound (ENV), the modulator's type, GENERATE's style; and SEQ's selected step, GLO's new set |
| KNOB 1-4 | the four values in the row at the bottom of every page |
| white keys | in SEQ, the steps: off = empty, dim = a note, bright = playing or held. A tap selects a step (an empty one gets a note); a tap on the selected one turns it off. On PERFORM and ORACLE, the actions |
| black keys | what the page has: tracks 1-8 (HOME, SEQ); mutes (PERFORM, ORACLE); scenes (SCENES); slots (CHAIN: rhythm on the first group of three, pitch on the second, FX on the groups of two; EDIT the six; FX: the first four, the fifth the track's KEY); tracks kept (GENERATE); modulators 1-8 (LFO; SEL + one on the ROSTER: only that track's routes). Their lights: bright = chosen, dim = in use |
| other keys | play (with REC, all of them) |
| OCT- / OCT+ | in SEQ, the 16-step pages (lit when there are more that way); with steps held, OCT- removes them; in step record and elsewhere the octave |
| SEL held | the one shift; the screen lists what it does: + a knob, ten at a time (+ STEPS: twice as long, the steps copied after; left: half); + PLAY, from the top; + ARP, FILL; + REC, capture; + SAVE, back to the saved set; in SEQ + a step, copy then paste; + a track's key, mute (held 1 s: SOLO, the rest muted; again: as they were); on SCENES + a black key, keep the scene; + OCT- held, clear (1 s the steps, 2 s the track); + OCT+, undo the last big change (a clear, a DICE roll, a paste, WRITE, a copy, a move); on HOME + ALGO, the whole track copied into the next empty one; in SEQ + PRESETS, the notes rolled; in CHAIN, EDIT and FX + SELECT moves the module, + PRESETS rolls it (DICE), + ALGO right copies it to the next track, + ALGO left into the next empty slot of its stack; on the ROSTER + a black key, only that track's routes, + EDIT removes the route; on MOVING, SEL alone holds all of it still; on GENERATE, SEL alone builds; on ENV + PRESETS, DICE; on MORPH + ENV, the OTHER is the sound as it is; + GLO, HELP |
| ARP | the chosen track's arpeggiator in FX (added if it has none); it glows when the track has one |
| LFO held + a knob | route the modulator shown to that knob, as deep as you turn (the screen says so while LFO is held) |
| SEL + HOME held 1.5 s | fm1-dock's picker (HOME held alone lists HOME's pages) |

The button you're in is lit. **Hints**: the first time you open each section after switching on, the line at the bottom
shows for 4 s one thing that's easy to miss there (HOME: hold SEL for more, hold HOME for its pages; SEQ: SEL + PRESETS
rolls the notes; EDIT and FX: SEL + PRESETS rolls, SAVE held keeps it; the CHAIN: SEL + ALGO copies, SAVE held keeps the
chain; LFO: hold it and turn a knob to route; ENV: PRESETS lists the sounds, SAVE held keeps one; GLO: SEL + GLO is HELP).
SEL held always lists what SEL does where you are.

## The voices

Every track has its own sound (saved with the set), on one of ten **engines** (DRUMS: a kick, a drum or a whole kit on one track; RECESS is the drum machine). Ten voices play the tracks' notes,
shared between the FM-1's two cores block by block by what each costs, each with its note's track's sound, and one
more plays the keys. **The load**: each block's sound is timed against the time it has; getting short (70%), the
quietest tail goes at once (the next step's notes land on fewer); nearly over (95%) in one block, the swarms thin;
short (78%) four blocks running, they thin (21 oscillators, then 14), then at most 8 voices sound, then 6; two seconds at ease and it steps
back. A tail too quiet to hear (54 dB down) ends by itself. **The guard** (always on, RECESS too): the whole mix held
louder than -9 dB (over a third of a second) is turned down to -9 dB, its sound as it was; no peak past -1 dB.
Mixes as they're made stay under it. SWARM sits 4 dB down, TEXTURE 6 dB, a bowed or breathed RESONATOR 9 dB, so a
held sound on them is as loud as on the rest; WEST COAST, PHASE DISTORTION and ORGAN are set as loud as ANALOG. GLO's first page shows the load, the most of late, the
voices sounding and how far it has eased; while it's busy the screen draws fewer frames, leaving the main loop more
time for MIDI. **ENV** edits
the chosen track's sound one section a page, each with a picture of what it does (a wave, a filter's curve, an
envelope, an FM algorithm, a swarm's spread, a body's modes, a texture's bands, a wavetable's frames, a chip's steps,
the drawbars, the rotary's wobble, a low pass gate's ping);
ENV again or SELECT turns the page. ENGINE (the first knob) changes the engine.

| Engine | Pages |
| --- | --- |
| ANALOG | two oscillators (saw, square, triangle, sine; SHAPE: a square's width, the others folded; TUNE, DETUNE, SYNC), a sub an octave down and noise, RING + FM (RING: OSC 1 times OSC 2 in place of the mix; FM: OSC 2 moving OSC 1's pitch; FM ENV: the filter's envelope opening it; all at 0 as before), a filter (low 12 or 24 dB, high, band; LADDER: a round 24 dB that sings as RESONANCE rises; COMB: an echo at the cutoff's pitch, fed back by RESONANCE, a string or a tube on noise with KEYBOARD all the way; NOTCH) with DRIVE and KEYBOARD, a filter and an amp envelope, LFO 1 to the pitch and cutoff, LFO 2 to the loudness, the shapes and the mix |
| FM | four sine operators in 8 algorithms (drawn as a diagram), FEEDBACK, BRIGHT and TOUCH (how hard they modulate, and with velocity), each operator's ratio, fine tune, level and decay, an amp envelope, vibrato, SWEEP (the brightness moving) and BLOOM (it comes in slowly) |
| SWARM | OSC 1 up to 7 times (VOICES 3, 5, 7; or CHORD: a chord's notes on one voice, the first the centre, each other a pair around its own pitch: a whole chord for one voice's time), DETUNE apart, WIDTH spread left and right (each side its own filter), MOTION: the spread breathing; then ANALOG's filter (its seven types), envelopes and LFOs (LFO 2 moves the spread). 28 oscillators in all: when many swarm notes sound, the quietest drop to 5, then 3, faded, so it never breaks up |
| RESONATOR | a body of six modes: STRING, BAR, BELL, BOWL, GLASS, MEMBRANE, TUBE, CHORD; struck by a MALLET, PLUCKed, BOWed or BREATHed into; DECAY to 30 s, BRIGHT, DAMPING (the higher modes go first), HARDNESS, POSITION, NOISE (the strike heard), STRETCH, WIDTH. Struck, it rings on after the key; RELEASE damps it |
| TEXTURE | noise (WHITE, PINK, RUMBLE, DUST: drops, by DENSITY) through three resonant bands on the note, or a CHORD on it (octaves, fifths, major, minor, sus, cluster, open); RESONANCE (high: they whistle), WIDTH; each band WANDERs as fast as MOTION; GUSTS: the whole rising and falling; TONE, AIR |
| WAVETABLE | two oscillators reading one of 14 tables (CLASSIC, GLASS, VOICE, ORGAN, PULSE, DIGITAL, SPECTRAL, FOLD; SYNC: a triangle hard-synced higher and higher; PWM: a saw with a narrowing pulse in it; BELL and METAL: a bell's and a clang's harmonics, brighter frame by frame; NES: pulses of an eighth, a quarter, a half, its stepped triangle; GAME BOY: its 4-bit sine, saw, organ and half sine) of 4 frames each, POSITION between them, OSC 2 at its own place (OFFSET), tune and level; LFO 2's SCAN moves the position; RING + FM; then ANALOG's filter, envelopes and LFOs |
| CHIP | a Game Boy's channel: WAVE (PULSE 12 or 25 %, SQUARE; TRIANGLE, SAW, ORGAN: a 4-bit wave of 32 steps; NOISE, METAL: a 15- or 7-bit shift register), its loudness in 16 steps (FADE: down or up while held; RELEASE), SWEEP (the pitch running off, up or down), VIBRATO; ARP: a chord on the one voice, flickering through its notes 10 to 60 times a second (THE CHORD: the notes it's given; OCTAVE, FIFTH, MAJOR, MINOR, SUSPENDED: on a single note), as trackers did. With ARP on, the track is one voice, like the Game Boy's |
| WEST COAST | a sine whose pitch a MODULATOR moves (its WAVE, RATIO to the note, FINE; FM: how far), a wavefolder (FOLD: folded back on itself again and again; SYMMETRY: one side more; FOLD ENV and FM ENV: how far the gate opens them), and a low pass GATE, a vactrol: PING (struck, it rings out over DECAY, slower as it closes) or HELD (the AMP ENV opens it); LOW PASS: how much it darkens as it closes, not only quieter. LFO 1 to the pitch and the fold |
| PHASE DISTORTION | (PHASE on the ENGINE knob) Casio's CZ way: each oscillator a sine read through a bent phase, AMOUNT how far: SAW, SQUARE, PULSE, DOUBLE SINE, SAW PULSE, and RESONANT 1-3 (a high sine started each cycle, under a saw, a triangle, a trapezoid); SWEEP: the filter's envelope bends both, the CZ's own sweep; LFO 2 bends them too. Then RING + FM and ANALOG's filter, envelopes and LFOs, as ANALOG |
| ORGAN | a tonewheel organ: nine DRAWBARS (16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1'; 0-8, 3 dB a step); PERCUSSION (the SECOND or THIRD harmonic struck as a note begins, its DECAY and LEVEL) and the keys' CLICK; the scanner's VIBRATO 1-3 and CHORUS 1-3; OVERDRIVE and TONE; a ROTARY speaker (SLOW or FAST, the horn and the drum getting there as slowly as INERTIA; DEPTH, WIDTH: its two microphones left and right); an AMP ENV for swells |

**DRUMS** has a **KIT** knob (ENV > HIT, KNOB 4): PLAIN (the drums as they were), 808, 909, 606, ELECTRO, ACOUSTIC, DUSTY,
DEEP, MINIMAL, INDUSTRIAL, GLITCH or TRIBAL. It says whose drums the track plays, each made its own way (its tuning,
decay, tone, snap, punch and level), and the page's other knobs move all of them together; ENV > SOUND names it.

Envelopes run from 1 ms to **30 seconds** (shown as times; up to 1.2 s as they always were, a set saved before keeps
its times). Every sound also has **DRIFT** (each note a little out of tune and wandering, like an old polysynth) and
**TAPE** (wow, flutter and a warm, dull tape), on its PLAY or MORE and FX pages. When all ten voices are busy, a new
note takes the quietest one let go (its last sound fading in 5 ms, so it doesn't click), else the oldest. MIDI CC 120
(ALL SOUND OFF) silences every voice and tail at once.

**DICE**: SEL + PRESETS on ENV rolls the page's knobs anywhere musical, within limits for each engine (no filter
shut, a pluck's attack short, crush and lo-fi mostly light): on FILTER only the filter, on SOUND the whole patch
(the engine, level, pan, pitch and sends stay). Each turn right a new roll; turned left, back through the last 8
and to where it started. On LANES it rolls the chosen lane's page.

**A module's DICE**: SEL + PRESETS on the CHAIN, EDIT or FX rolls the chosen module's knobs near where they start, within
musical limits (DENSITY 20-80 %, LOCK 40-100 %, a list anywhere): what it listens to, its notes and its key stay. On
FX its WHEN (never FILL only), EVERY and CHANCE are rolled too. An empty slot gets a module of its kind at random
(never STEPS, LISTEN, TWELVE, THRESHOLD, MODULATOR or CC OUT; BREAKS keeps its PART), rolled. Only the chosen one:
a black key with SEL held just chooses. Turned left, back through the last 8 and to where it started; SEL + OCT+ undoes
it all. Each roll says what it did ("DICE: EUCLID'S KNOBS. LEFT: BACK"), ENV's too.

**MORPH** (ENV's last page): the sound blends toward an **OTHER** of the same engine as the MORPH knob turns,
each knob in between, a list (a wave, a model, a filter's type) switching halfway. PRESETS there picks the OTHER
(a factory sound or one of yours), SEL + PRESETS rolls one (a relative: half its knobs rolled), SEL + ENV takes the
sound as it is now. The knobs show the sound's own values; the pictures show what you hear. MORPH is a knob of the
sound, so an LFO can sweep it and a scene keeps it; the OTHER is kept with the track (and goes into your slot when
you save the sound).

**PRESETS** on ENV opens PICK on the sound: the factory sounds kind by kind, then your own (YOURS), then the sets of 8
for LANES:

| Kind | Factory sounds |
| --- | --- |
| BASS | BASS, ACID, SUB, WOBBLE, FM BASS, REESE, SUB PLUCK, ORGAN BASS, WARM BASS, LOG DRUM, SAW PULSE, LADDER BASS, FM GROWL, CZ BASS, WEST BASS, ROUND BASS, SQUELCH, BOOM BASS, FM SLAP, PULSE BASS, TAPE BASS, COMB BASS, RING BASS, CZ RESO BASS, FOLD BASS, BOUNCE BASS |
| LEAD | LEAD, BRASS, DUB SIREN, HOOVER, SYNC LEAD, TUBE FLUTE, CZ BRASS, CZ LEAD, FOLD LEAD, SQUARE LEAD, FAT LEAD, WHISTLE, GLIDE LEAD, FM LEAD, TAPE LEAD, CZ SYNC, RING LEAD, WEST LEAD, SAW LEAD, BITS LEAD, FIDDLE, ORGAN LEAD, CZ FLUTE |
| KEYS | PLUCK, E.PIANO, BELL, MARIMBA, ORGAN, METAL, GLASS, CLAV, KALIMBA, VIBES, DRIFT KEYS, DUB CHORD, DUB STAB, HOUSE PIANO, HOUSE ORGAN, LO-FI KEYS, RAVE STAB, BELL WAVE, CLANG, PLUCKED, HAND DRUM, COMB PLUCK, RING BELL, CZ PLUCK, CZ CHIME, WEST PING, BONGO, STRUCK METAL, TONEWHEEL, JAZZ ORGAN, ROCK ORGAN, GOSPEL, TINE KEYS, TAPE PIANO, MUSIC BOX, CELESTE, HARP, STEEL DRUM, GLITCH KEYS, FM BLIP, CZ KEYS, WOOD PING, WORN PIANO, SOFT MALLET, COMBO ORGAN |
| PAD | PAD, SUPERSAW, STRINGS, GLASS PAD, TAPE PAD, DUSTY PAD, JUNGLE PAD, PWM STRINGS, CZ STRINGS, CHURCH, SOFT FLUTES, WARM PAD, ENSEMBLE, SQUARE PAD, CHOIR, TAPE STRINGS, VHS PAD, CZ PAD, FM PAD, ORGAN PAD, PHASER PAD, DARK PAD, BRASS PAD, WEST PAD, SLOW SWEEP |
| AMBIENT | HALO, HOVER, BOWL, BOWED, CHIMES, WIND, OCEAN, RAIN, BREATH, VOX, DRONE, VINYL, WANDER PAD, GLASS RAIN, COMB DRONE, WEST DRONE, DEEP SPACE, BELL FIELD, TEMPLE, RADIO, UNDERWATER, COMB CLOUD, DROPLETS, CZ HAZE, FM DRIFT, NIGHT AIR, GLASS DRONE, TAPE LOOP |
| CHIP | CHIP LEAD, CHIP BASS, CHIP ARP, WAVE PAD, CHIP KICK, CHIP SNARE, CHIP HAT, NES LEAD, NES BASS, GB WAVE, CHIP CHORD, CHIP BELL, CHIP PAD, CHIP PLUCK, CHIP SAW |
| DRUMS | the eleven kits (808 KIT, 909 KIT, 606 KIT, ELECTRO KIT, ACOUSTIC KIT, DUSTY KIT, DEEP KIT, MINIMAL KIT, INDUSTRY KIT, GLITCH KIT, TRIBAL KIT) and a kick from each (KICK BOOM, THUMP, 606, ELECTRO, FELT, DUSTY, DEEP, MINIMAL, HARD, GLITCH, TRIBAL), after the eight plain ones (KICK 808, KICK 909, SNARE, CLAP, CLOSED HAT, OPEN HAT, TOM, KIT) |

(The newer ones: the newer GENERATE styles' (DUB CHORD and DUB STAB drowned in echo, REESE, HOUSE PIANO and ORGAN,
ORGAN BASS, LO-FI KEYS and DUSTY PAD on worn tape, RAVE STAB, HOOVER, JUNGLE PAD, LOG DRUM, VINYL's crackle), the
newer tables' (SYNC LEAD, PWM STRINGS, SAW PULSE, BELL WAVE, CLANG, NES LEAD and BASS, GB WAVE), and ones that move on
their own or wait for a route (WANDER PAD, PLUCKED, GLASS RAIN, TUBE FLUTE, HAND DRUM); the new engines' and filters'
(LADDER BASS to WEST DRONE, the CZ ones, TONEWHEEL to SOFT FLUTES); and 68 more, IDM and ambient, the classic staples
and worn tape (SQUARE LEAD on: from the 103rd). A sound's PRESET keeps the first 63 as 1-63, yours as 64-111, the 64th
factory sound on as 112-127, the 80th on as 128-255: 207 in all, room for 45 more.)

**Your own sounds**: SAVE held on ENV (with PICK closed: SAVE in a list stars) shows 48 slots; PRESETS picks one (empty, or one to replace), SAVE puts the
track's sound there, named after the sound it came from and its slot ("BOWL 7"); SEL + SAVE empties the slot picked.
They're kept beside the set, in the spare room of its banks: a set's save keeps them, and loading another set or the
demo doesn't touch them (saving one stalls the sound for a tenth of a second, like a set's save).

Every track also has **DRIVE, CRUSH (16 bits down to 3), LO-FI (a lower sample rate), PAN**, and **SENDS** to the
shared effects (**GLO > MIXER**: every track, and the LANES track's lanes, a strip: a meter, its LEVEL, PAN and
sends; the knobs move four strips at once, PRESETS picks LEVEL, PAN, DELAY, REVERB or CHORUS, ALGORITHM which four,
past the last the returns; a white key mutes its strip, held a second SOLO; under them the returns, the mix going out
and how far the guard turns it down), set on **GLO > EFFECTS** (a picture of what each track sends and what comes back; WASH sends
the delay into the reverb) and the pages after it:

| Effect | Knobs |
| --- | --- |
| DELAY | TIME at the tempo (1/32 to 1/2; too long for its 0.74 s: half), FEEDBACK, TONE (darker or thinner each time), WIDTH (left and right take turns). Its line is kept at a quarter of the rate, so each echo loses a little above ~5 kHz, as a tape delay does |
| REVERB | SIZE, DECAY (0.3 s to 22 s, then FOREVER: it holds and nothing new gets in), TONE, MOTION (it drifts, so it doesn't ring) |
| SHIMMER | AMOUNT, INTERVAL (an OCTAVE, a FIFTH, a TWELFTH up, or an OCTAVE DOWN), TONE: the reverb's tail pitched and fed back into it, each pass climbing again (off as new) |
| CHORUS | RATE, DEPTH, TIME, FEEDBACK (a short time and feedback: a flanger) |
| STUTTER | SLICE (1/4, 1/8, 1/16, 1/32, or SHRINK: 1/4 down to 1/32 while held) for PERFORM's held keys 1-3 (HOME > PERFORM), which act on the sound itself: the whole mix kept for 0.65 s; STUTTER: the slice playing as the key went down, round and round, in time; REVERSE: the one before, backwards; HALF: at half speed, an octave down. The steps run on underneath, so letting go lands in time. Too long for 0.65 s (a beat under 92 BPM): half |

LANES' notes take voices from the ten, as a track's chord does (a HOLD lane keeps one); eleven voices at most in all.
A track's notes are mono (each cuts the one before) unless they are a chord's, an echo's or a lane's. Velocity,
ACCENT, SLIDE and a step's own cutoff and decay shape each note. The voices are summed, then softly clipped. MIDI CC
74, 71, 73 and 72 set the chosen track's brightness, resonance, attack and release, whatever the engine.

## Skins

**GLO > SKIN**: 32 looks for the screen, in six kinds; the page shows the chosen one's kind, each as a little screen in
its own colours. KNOB 1 steps through all of them, kind by kind, the screen changing as you turn; **PRESETS** opens them
all as a list (PICK): moving in it tries each on the whole screen, EDIT keeps it, HOME puts the old one back, SAVE
stars favourites. The skin is the FM-1's, not the set's: loading a set or the demo keeps it.

| | |
| --- | --- |
| HANDHELDS | **GREEN** (the first, and as new), **POCKET**, **TEAL**, **VIRTUAL** (red on black), **SEGMENTS** (a calculator's LCD) |
| SCREENS | **AMBER**, **PHOSPHOR** (a green CRT, glowing at the top), **COMMODORE**, **NIGHT** (the green, dark), **CGA** (cyan and magenta on black), **VFD** (a hi-fi's fluorescent display), **PLASMA** (orange gas-plasma), **PAPER** (e-ink) |
| SYNTHWAVE | **NEON**, **SUNSET**, **VAPOR**, **MIDNIGHT** |
| PASTEL | **LAVENDER**, **MINT**, **PEACH**, **CANDY**, **BLOSSOM** |
| NATURE | **OCEAN** (deeper further down), **FOREST**, **DESERT**, **ICE**, **MOSS**, **RUST** |
| MOODS | **CASSETTE** (a tape's label), **COFFEE**, **GOLDEN** (the golden hour), **STORM** |

Some fade top to bottom (PHOSPHOR, SUNSET, VAPOR, MIDNIGHT, OCEAN, FOREST, DESERT, RUST, BLOSSOM, GOLDEN, STORM): the ground and the rules do, the text stays
one colour so it reads the same everywhere. **PULSE** (KNOB 4: OFF, SOFT, HARD) brightens the ground on each beat
while playing, harder on the bar's first, gone in a sixth of a second. Every skin is checked for reading: text at
4.5:1 against its ground (at PULSE's brightest too), quiet text at 3:1.

## Try it

Every push to `main` builds on GitHub Actions (**Actions → build**):

- `oldschool.fwsc`: a standalone firmware with only this module, for the emulator on the phone (or an FM-1).
  Standalone builds have no Bluetooth MIDI.
- `oldschool.dock`: the module, to add to an installed fm1-dock next to the other synths
  (drop it on fm1-dock's console page, or run `tools/dock.py deploy`).
- `host-test.wav`: the sequencer played on a Linux computer, as a quick check of the sound.
- `screens.png`, `screen-start.png`, `emu-audio.wav`, `emu-log.txt`: the firmware run in fm1-emu's emulator:
  every page, the default set playing, and the render load (`tools/screens.py`); `emu-stress-log.txt` the render
  load with the set made heavy (chords, harmony, echoes, BURST, ENERGY full).

- `bluetooth.dock`: fm1-dock's BLUETOOTH add-on from holyymelon/fm1-dock, for LINK ([docs/LINK.md](docs/LINK.md))
- `bigscreen.dock`: fm1-dock's BIG SCREEN add-on, the screen on a computer. Add it as you add a module, plug the FM-1
  into the computer by USB, open [the Big Screen page](https://joakimeriksson.github.io/fm1-dock/bigscreen.html) in
  Chrome or Edge, allow MIDI with SysEx, pick the FM-1 and press Connect. Works for RECESS too.
- `recess.fwsc`, `recess.dock`, `recess-start.png`: RECESS ([docs/RECESS.md](docs/RECESS.md)), the same way; `room.txt`
  the room each firmware takes (the app slot; the module's code, data, bss and RAM code).

You'll find them on the run's page (the artifact **oldschool**) and on the branch **builds**.

## Work on it

```sh
tests/run_host.sh ../fm1-dock      # the module on your computer: build/host/oldschool.wav and screen-*.png; then RECESS
python3 tools/gen_tables.py        # after changing a table's range: writes src/oss_tables.h
```

The long texts (a module's, a sound page's, HELP) are written `TX("...")` and packed at build time: `tools/pack_text.py`
turns the 160 commonest words into one byte each (bytes 128-255, then 96-127: the screens draw no lowercase) in a copy
of the sources (the host test tests that copy, and checks every text reads back as written), and the screens put the
words back as they draw. It saves about 22 KB of flash.

The host test builds the module with flags that refuse `double` (the FM-1 has no double-precision FPU), then drives the module through its panel as a person would and checks the notes each module makes (every one of the 79 played with its knobs at both ends, and what each does: a blinker in LIFE, rule 90 in CELLS, Nørgård's series, a Markov chain, scenes fading, a song, a set from the first versions refused...), every link, FLIP evolving, WHEN, 128-step tracks, LANES (DRIFT: its time and pitch, every lane together at PLAY; a set of 8 from ENV, each lane's notes on the tracks' voices, its modules and the shared pool, polymeter, mutes, every lane of every set sounding, MIDI on its track's channel, REC, GENERATE, saving it; an old set's drum lanes a plain synth, muted), an audit of every module (the notes the voice is given match what
the screen shows, step by step, and what the module says it does: SHIFT +7 is a fifth up, SCALE lands every note in
its scale, PATH BACKWARD plays from the end, ECHO's repeats come later and quieter, CHORDS plays the chord's notes,
MARKOV only moves as the written line does...), the third lot (BOUNCE's hits closer and softer and off the grid, TUPLET 3 over 2, SIEVE's OR and AND, FRACTAL's Cantor dust, SHEPARD's octaves rising forever, TENSION home by the phrase's end and its question, GRAVITY's bounces, TWELVE's row and its KEY freed, REPEAT, its PITCH and SHRINK, HOCKET's turns across two tracks, ACCENTS, SPEED's HALF, DOUBLE, TRIPLETS and WHEN), the fourth lot (THRESHOLD's crossings each way and ABOVE, its last pass on the screen; MODULATOR's notes in ALL 12 and the key; QUASI's two gap sizes and accents, never the same four bars, EACH PASS the same; CLAVE's son, rotated, and BEMBE's triplets; OVERTONE's KEY freed, its partials in turn and walking; PEDAL's REPLACE, BETWEEN, UNDER, LOWEST and ITS NOTE; CC OUT's velocity, values and channel), the sound's STUTTER, REVERSE and HALF repeating exactly, CHIP's pitch, FADE, flickering chord on one voice and noise, the chord modules (LISTEN from the keys, one key's chord in the key, a seventh, MIDI on its channel only, a track's notes once clear; VOICE in the chord, led by a few semitones, never crossing; BASSIST's roots and LEAD-IN; COUNTER sweet on the beats, no parallel fifths; MOTIF's A, A', B and A again), the ARP (as saved before, 1 A HIT, 1/16, 1/8 and triplets through the rests, held keys in time, LATCH, stopped as keys, THUMB on THE CHORD), DUCK and GROOVE, removing steps, clearing, undo (a module chosen, DICE, a track copied), a module's DICE (its knobs in their limits, an FX's WHEN, EVERY and CHANCE, an empty slot a module, the black keys marking more, back, undo), PRESETS a step at a time and heard, the pickers' groups, tap tempo, SOLO and back, a step heard always let go (the NOTE knob turned quickly, a step held while its note, the track, the section or PLAY changes, a key held while LANES is chosen), the CHAIN (moving and copying modules, their routes with them), the shared FEEL, REGISTER and REACH knobs, GENERATE in every style (its parts, the beat on the last two and kept by a save, TRACKS, every one filled, SECTIONS, its tempos, every sound it asks for a factory one), ENDLESS (the kick steady), the song's ENDINGs (each one's last bar and the first beat after it, what you turn kept in its scene and the mutes not, every style's forms), SONG ON's eleven sections (each as its name says in every style, INTRO, BUILD and BREAK without the kick, A2 and B2 never the same as A and B, sharing one pool and NO ROOM when it's full, VARY and back, LINES, KEY and HALF speed on written lines, a song's two progressions, the last 8 builds each the same song again, their stars, a knob in A into A2 but for its own, sets with four scenes loaded, B's own parts, a part resting, other chords and sounds, AMBIENT's lanes, ENDLESS into every scene, SONG OFF leaving the scenes; a sound picked on GENERATE by EDIT in A and wherever the old one was, B's other kept, and ENDLESS keeping it), FREE SKIP and WRITE, the step locks (8 a step, 128 a track, let go; moved with removed steps, doubled, undone, saved; a voice taking its step's, PAN held to the next note; held in SEQ into ENV, a knob locking, let go with the note kept, undo, LOCKS' CLEAR) and TRIG (1:2 every other pass, FIRST never after, 4 retrig hits, the knobs), SEQ > WRITE (the same seed the same steps, DENSITY up keeping the notes, in the key and the register, EVEN, ONE NOTE, RISE, REPEAT and VARY, MIXED and ACCENTS, saved; PRESETS right and left, a knob rewriting it, a hand edit stopping that, SEL + SEQ, undo), every factory sound, PAN and CRUSH, the delay's echo landing on the right at the right time (a 1/4 at 90 too, not folded), the reverb's decay and FOREVER, modulation (what a route does to the notes, the voice, the tempo and a track's steps; VIA; ENV, S&H with LOCK, STEP, BOUNCE's bounces each lower, LORENZ smooth and settling, DRUNK's steps, SPRING's swings dying away, FOLLOW's PITCH, DENSITY and GATE, LOUDNESS, PHRASE, MATH's six; LFO + knob; the ROSTER: by modulator, a track's only, SOURCE, VIA, AMOUNT 0 kept, SEL + EDIT, NEW and WHERE; that nothing as set moves), the clock (internal and USB; a block lost to a long render caught up, a late one not; MIDI clock read in bunches, the steps still even; stamped pulses: two FM-1s together to 0.5 ms from their first step, 12 ms behind, late stamps, a clock running before START, 120 to 140 and 100 BPM, PLAY on a running clock), the load (the quietest tail cut when short of time, and sooner, at 70%, nothing eased; the swarms thinned at once by a block nearly over, then easing step by step to 6 voices, and back at ease; a quiet tail ending sooner), BREAKS (AMEN's kick, two bars; the snare's ghosts; ALL's kit notes; FIRST BAR; CHOPPED still four on the floor, each bar's first beat kept; SEL + EDIT as 32 steps and STEPS, and back; RECESS: AUTO by the lane's drum, written on a lane), more harmony (BLUES 12's bars, MARIO's borrowed chords heard, the new moods' notes, BRIGHTER and PARALLEL among them, KUMOI as the key, SCALE's THE KEY where it was and HUNGARIAN MINOR), the key (the four new moods, PENTATONIC's five notes, RELATIVE and PARALLEL there and back, BRIGHTER and DARKER a note at a time and round the keys, MEDIANTS, NEAR HOME never more than a sharp or flat away, a walk while playing), each track's KEY (RANDOM's notes FREE and then in the key, PENTATONIC, BRIGHTER, THE CHORD, SPICE off the beats only, MUTATE moving in the key's notes, a walk to G major turning F to F#, scenes keeping it and the crossfader switching it halfway, saved, an old set FREE with its SCALE's THE KEY kept, LIVE KEYS locked and free, the panel), the skins (each readable, the screen in its colours, a gradient, every swatch in its own, PULSE on the beat and harder on the bar, kept on the FM-1), DICE (only the page's knobs, within limits, 8 back and as it was, an edit kept, 12 rolls of three engines all playing) and MORPH (an OTHER picked of the same engine, taken, rolled as a relative and back; blended, the lists switching halfway, heard; kept with the set and in a slot, and back with it; none across engines), the ambient engines (a swarm wide and mono, ten at once, thinned and whole; a bowl ringing on and RELEASE damping it, a bow sustaining, the bell's hum; a texture's bands singing the note, wide wind; a wavetable brighter as it moves), envelopes to 30 s and an old set's times kept, DRIFT, TAPE's wow and flutter, SHIMMER an octave up and never running away, ALL SOUND OFF, PRESETS kind by kind, your own sounds saved, found, kept by a set's save and emptied, MIDI out (each OUTPUT, the channels, the velocity and an accent's, every note's off at its gate, a slide tied over, LANES' notes on its track's channel and its OUTPUT over the lanes', the keys out but not MIDI in again, the clock: START, 24 a quarter and even under SWING, locked to the steps under HEARTBEAT, STOP; none when off or following USB; saved with the set, and an older fm1-dock's way, from the main loop), and the controls as a person uses them: the white keys as steps and their lights, the black keys, OCT's step pages, PRESETS filling and emptying slots, SEL's shortcuts, SAVE held, REC, HELP (SEL + GLO open, PRESETS scrolling a module's whole text, a button or knob closing it and nothing else); the fifth lot (SNAKE eating and growing, the whole board eaten and again 3 long; BLOCKS' line cleared; RALLY off the grid and snapped, a miss's bar of rest; MORSE's SOS over three bars, ACCENT, YOURS, 1/32; PLANETS' multiples and ECCENTRIC sides; every CHANGES method's plain course, PLAIN HUNT's rows, THE CHORD; PI's digits, 1/17's and 22/7's loops; ODE TO JOY forwards, backwards, upside down, a minor tune in the key and its own, written as steps; BUILD's riser and gap; BIRDS' chirp and cuckoo; a trill and a mordent; TRADE both ways; JACKPOT's symbols and the jackpot; BREATH, HEART's beats, ORBIT's circle, PENDULUM's swing, chaos, settling and lift, SCRATCH); PICK (the first turn opening it and changing nothing, then a click a step however quick, on into the next group, tried where it rests and EDIT before then keeping the highlighted one; a black key's group, a white key's number; EDIT and the same key again keeping it, one undo for the visit; HOME, another button and a knob putting the old one back with its knobs, the knob then turning it; a tweaked sound, an LFO's knobs and a set of 8 tried on a track all back as they were; EMPTY first; HELP over it and back; the LFO's six groups; the sounds by kind and nothing past the last; GENERATE's style chosen and nothing built; a knob's long list: BREAKS', MORSE's, TUNES', SCALE's and the KEY's, opened by the knob, moved by it and PRESETS, kept, put back, another knob, SEL + the knob ten at a time; FAVOURITES starred by SAVE and again not, first after EMPTY, black key 1, in the list's order, kept in the FM-1's record; your own modules and chains: saved by SAVE held on a module's page and the CHAIN, YOURS and CHAINS last in the lists, tried, put back, kept, undone, emptied, kept by a set's save), DICE on ENV undone as before its first roll; and every screen (pictures in `build/host/`).

**The render's time, as an FM-1 has it**: CI's emulator counts instructions, not the flash cache's misses or a taken
branch's cost; `tools/strict/` runs the built firmware in fm1-emu's strict mode (as the FM-1 is timed) and shows the
worst block, the misses, and where each core spends its cycles. The two cores share the voices block by block by what
each cost last time (the effects and the modulators counted on the second); a voice that's silent isn't run; the
render's own loops, the sharing and the effects run from RAM (`RAMCODE`, fm1-dock's 16 KiB .ram_text), off the rest shares. Its flash routines about fill that cache by themselves, so module.cfg's `first =` links them side by
side at the image's front, in an order found by replaying recorded busy songs (it was 10 % of the render, more or less, by
where an edit happened to move them). A heavy drum machine (before the drums went to RECESS: 4 lanes, each RATCHET, ECHO, GRACE and GHOSTS, with the demo) went from
172-185 % of a block at worst to 86-91 %.

`src/` is exactly what goes into fm1-dock's `modules/oldschool/`. The chip's rules are in fm1-dock's
[docs/RULES.md](https://github.com/holyymelon/fm1-dock/blob/main/docs/RULES.md).

GPL-3.0-only, like fm1-dock, which it builds against.
