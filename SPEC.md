# oldschoolsequencer: the plan

**Goal:** an FM-1 firmware that sequences, first its own voice and later outboard synths, with everything synced to one clock. It's built as an fm1-dock module in C and tested in the emulator on an Android phone, then on the FM-1. DIY hardware (Teensy, soldering) is parked.

## Decisions

| Decision | Choice |
| --- | --- |
| Platform | An fm1-dock module (C), in its own repo, built on GitHub Actions against holyymelon/fm1-dock |
| Testing | The emulator on the Android phone first, the FM-1 second; a host test (a WAV) on every push |
| Order | Voice → sequencer engine → generators → shapers → modulation → outboard MIDI |
| Voice | Mono subtractive, after the classic one-oscillator monosynths: saw, pulse/PWM, sub, noise, 24 dB low-pass, one ADSR, LFO |
| Numbers | Floats (one instruction each with the module's flags); no double; controls updated every 16 frames |
| Priority under load | Sequencer and clock always beat audio |
| Pattern storage | A fixed pool of module records; sets saved in the module's flash banks (9 x 8 KiB) |

## The sequencer (design 2: tracks)

Design 1 (lanes as one chain of modules, built in milestone 2) taught us what reads well on this screen. Design 2
replaces it; the engine underneath (the pool, the note pipe, what each module did to each note) stays.

### Tracks

![tracks](docs/mockups/tracks.png)

| | |
| --- | --- |
| Tracks | **1 to 8**, the number is a setting; the tracks screen grows to fill: 1 track = full screen, 2 = half each, 3-4 = quarters, 5-8 = compact rows |
| Steps | **1 to 128 per track**; shown 16 at a time, following the playhead, with a strip map of all the steps above; a ZOOM knob shows 16, 32, 64 or 128 at once |
| Per track | output (the voice now, a MIDI channel later), clock divider, mute |
| Notes on screen | C3, C#3 (as a DAW writes them) |

### A track = a RHYTHM stack + a PITCH stack + FX

![a track's stacks](docs/mockups/track-stacks.png)

- **RHYTHM** (*when* notes play): up to 3 modules, e.g. STEPS, EUCLID, RANDOM, CELLS, MAPS, FOLLOW (another track).
  Linked by **OR**, **AND**, **XOR**, **NOT** (A except where B), or **FLIP** (B's hits flip A's steps for good: they
  mutate each other).
- **PITCH** (*which* notes): up to 3 modules, e.g. STEPS, TURING, RANDOM, MARKOV, DRUNK, INFINITY, CHORDS, FOLLOW.
  Linked by **ADD** (B transposes A), **ALTERNATE**, **PICK** (B chooses which of A's notes), or **FLIP** (B rewrites
  A's notes over time).
- A link can run **both ways** (cross: A mutates B and B mutates A).
- **FX**: up to 4 in order (CHANCE, MUTATE, SHIFT, SCALE, RULES, ...), each with **WHEN**: ON, SOMETIMES, EVERY Nth
  bar, FILL (while held), ALTERNATE (takes turns with the next FX).
- Every note still remembers what happened to it, for the screens: as written, changed, dropped, added, and by which
  module.

### Names

![full names](docs/mockups/full-names.png)

No abbreviations: every module's name is a real word of at most 7 letters (TRANSPOSE is SHIFT, QUANTIZE is SCALE,
COND is RULES, ACCUM is CLIMB, DIRECTION is PATH, HUMANIZE is HUMAN, ORNAMENT is GRACE, RECOMBINE is SHUFFLE,
CONVERSATION is REPLY, LANE IN is FOLLOW, AUTOMATON is CELLS, L-SYSTEM is GROW, BYTEBEAT is BYTES, GRIDS is MAPS,
KEY WALK is DRIFT, EROSION is ERODE). Knob names are spelled out above their knob; values are big (2 x 2), in a row
in the knobs' order.

### Controls: as the FM-1 prints them (design 3)

![the controls on the FM-1's panel](docs/mockups/fm1-controls.png)

The first navigation (SEL deeper, GLO held as FUNC, ARP for the notes) was hard to find your way in on the device:
buttons didn't mean their labels, levels got you lost, steps were reached with SELECT, combos were hidden. Now:

1. **Every button is its label**, as on the stock FM-1: HOME every track, SEQ the steps, EDIT rhythm and pitch, FX the
   FX chain, LFO modulation, ENV the voice, GLO settings (its last page: every control). Pressed again: its next page.
   The one you're in is lit. SAVE is held to save; ARP is kept for an arpeggiator.
2. **Every encoder has one job**: SELECT the page (dots at the top right), ALGORITHM the track (as in Melodee),
   PRESETS what goes here (a module in a slot, EMPTY at the left end; a modulator's type; SEQ's view), KNOB 1-4 the
   row at the bottom of every page.
3. **The keys**, as the stock sequencer uses them: in SEQ the 16 white keys are the steps (lights: off empty, dim a
   note, bright playing; tap on/off; held + knobs: NOTE, VELOCITY, LENGTH) and OCT- / OCT+ the 16-step pages. The
   black keys pick what the page has, like OP1-OP6 in the stock EDIT: tracks 1-8 (HOME, SEQ), slots (EDIT: rhythm on
   the first group of three, pitch on the second; FX: the first four), modulators 1-8 (LFO). Other keys play; with
   REC, all of them play and record.
4. **One level**: a button, what the black keys picked, its pages. No DEEP: a module's link, WHEN and "how it works"
   are its next pages.
5. **SEL held** is the only shift, and the screen lists what it does there: + a knob ten at a time, + PLAY from the
   top, + ARP FILL, + SAVE back to the saved set, in SEQ + a step copy then paste, + a track's key mute.
6. **LFO held + a knob** routes the modulator shown there; while held the screen says so and every knob shows how
   deep it already goes. LFO's ROUTES and WHERE pages do the same from a list.
7. Slots keep their places: emptying one leaves a gap (the next module links to the filled slot before it).

### A voice per track

Tried on the device: only track 1 reached the one voice (the others' OUTPUT was OFF), so editing tracks 2-8 changed
the screen and not the sound. Now every track has its own voice with its own sound (in the track, saved with the set);
all play at once, mixed through a soft clip. ENV edits the chosen track's sound; the keys and MIDI in play its voice.
The voice's modulation destinations are per track (`0x4000 | t << 6 | knob`, 64 knobs a sound since the engines;
older sets' routes are moved to the knob's new place when they load).

### Playing live without menus

![perform](docs/mockups/perform.png)

- On the tracks screen the 4 knobs are the selected track's main knobs (EUCLID's pulses, TURING's lock, ...).
- **PERFORM**: 4 pages of 4 knobs you choose yourself (FX held + turn a knob anywhere puts it there).
- Macros (ENERGY, STEER, MOOD) move many knobs at once; UNDO and RELOAD as safety nets.

### Modulation

![modulation](docs/mockups/modulation.png)

| | |
| --- | --- |
| Modulators | 8, any type: LFO (synced 1/16-16 bars or free 0.02-20 Hz; sine, triangle, saw up, saw down, square; phase), S&H (SMOOTH; LOCK and LENGTH: déjà vu), ENV (attack, decay, from a track's notes), STEP (16 values, LENGTH, SMOOTH), CHAOS (a logistic map), VELOCITY (a track's last note), MIDI CC (any number). Key pressure: fm1-dock sends it (HB_EV_KEY_PRESSURE, sensed keys): a PRESSURE modulator comes with milestone 4 |
| Routes | 64: source, destination, amount (±), optional VIA (a second source scales it) |
| Destinations | any knob of any module, the track settings (steps, divider, mute), tempo, swing, the macros, the voice, the modulators themselves; never the structure (which modules, where notes go) |
| Timing | every 16 samples the modulators move and the routes are added up; the voice follows at once, a module's knobs are read as its track plays a step, a track's steps and divider at the start of its next pass. (A per-route timing override: later, if it's missed) |
| Assigning | hold LFO and turn a knob: the modulator shown on LFO goes to it, as deep as you turn; or on LFO's ROUTES page (NEW, then AMOUNT) and WHERE page (PART, MODULE, KNOB) |
| On screen | a modulated knob's name inverted; under its value a bar: a tick where it's set, a block where it plays. MODULATION draws the 8 as they played the last 7 seconds; ROUTES lists the chosen modulator's routes (ROUTE, AMOUNT, VIA; AMOUNT to 0 removes one), WHERE moves one; STEP's 16 values are four pages of four. Stored values are never changed |

## Milestones

1. **Voice** ✔ oscillators, mixer, filter, ADSR, LFO, glide; the dense green screen.
2. **Engine** ✔ (to try on the FM-1): the pool, lanes, the note pipe, STEPS, EUCLID, CHANCE, TRANSPOSE, QUANTIZE; clock
   (internal + USB, swing); the lanes screen and the four views; the panel takeover; the controls screen; saving.
3. **Design 2** ✔ tracks (1-8, 1-128 steps, pages and zoom), the RHYTHM and PITCH stacks with links, FX with WHEN,
   the navigation, full names, big values; **modulation** ✔ (8 modulators: LFO, S&H, ENV, STEP, CHAOS, VELOCITY,
   MIDI CC; 64 routes with VIA; LFO held + a knob; live bars on modulated knobs); **the controls as the FM-1 prints
   them** ✔ (the keys as steps, tracks and slots; one job per encoder; SEL held as the one shift, shown on screen).
4. **Evolving** ✔ TURING, MUTATE (FREEZE, HISTORY), RANDOM (BIAS, SPREAD), DRUNK, WEIGHTS; PRESSURE.
5. **Rules and movement** ✔ RULES, CLIMB, PATH, ROTATE, MIRROR, RATCHET, ECHO, ARP, HUMAN, GRACE, STRUM, SHUFFLE,
   CONNECT, DYNAMIC; every step's own ACCENT, SLIDE, CHANCE, LATE, CUTOFF and DECAY.
6. **Tracks together** ✔ FOLLOW, CANON, REPLY (rhythm and pitch), MERGE, TIDES, GHOSTS, KEYED, PHASE.
7. **Harmony** ✔ GLO > THE KEY (root, mood, WALK), SCALE on the key or the chord, CHORDS, TONNETZ, HARMONY.
8. **Form and keeping** ✔ FORM, ERODE, CAPTURE (SEL + REC), 4 scenes with a crossfade, a song of 16 entries.
9. **Performance and macros** ✔ HOME > PERFORM (ENERGY, STEER, WEATHER, HEARTBEAT; 9 actions on the white keys;
   mutes on the black keys), HOME > ORACLE (the cards, TRANSPOSE, KEYS TRANSPOSE), WARP.
10. **The lab** ✔ MARKOV, SHADOW, LIFE, CELLS, ANT, XY, MAPS, ENDLESS, GROW, CHAOS, BYTES, TOMBOLA, EVOLVE, ORACLE.
11. **Outboard MIDI:** each track to a MIDI channel over USB, clock out.
12. **More voice** ✔ three engines per track: ANALOG (two oscillators, four filter types, two envelopes, two LFOs),
    FM (four operators, 8 algorithms), DRUMS (five drums, or a KIT played by the note); the sound edited a section a
    page with pictures; 24 factory sounds on PRESETS; half the voices on the second core.
13. **Effects** ✔ a track's own DRIVE, CRUSH, LO-FI, PAN; sends to a shared DELAY (at the tempo, ping-pong),
    REVERB (an 8-line FDN, FOREVER) and CHORUS (or flanger), set on GLO > EFFECTS; on the second core, a block behind.
14. **The chain** ✔ EDIT > CHAIN: every slot on one page; SEL + SELECT / PRESETS / ALGO move a module, copy it to an
    empty slot, copy it to the next track; a shared page per kind (FEEL, REGISTER, REACH).
15. **Generating** ✔ HOME > GENERATE (five styles; COMPLEX, DENSITY; keep tracks; ENDLESS), HOME > FREE (SKIP the
    steps, or WRITE new ones every few bars); MAPS ALL.

The order can change: any milestone's modules can be pulled forward. The screen style:
[docs/mockups/screen-sizes.png](docs/mockups/screen-sizes.png) (the dense one, 3, was chosen).

## The module catalog

The ideas by their first names (design 2 gives them the short names listed under Names); in design 2, sources go
into the RHYTHM or PITCH stacks, shapers into FX.

S = source (makes notes), X = shaper (changes, drops or adds them), L = a lane setting, G = global (the whole set),
P = performance (the panel). ✔ = built.

### Built (milestone 2)

| Module | | What it does | Knobs |
| --- | --- | --- | --- |
| STEPS ✔ | S | the notes you write | (per step: note, velocity, gate, on) |
| EUCLID ✔ | S/X | pulses spread evenly over the lane: ADD notes, KEEP only the pulses, CUT them | PULSES, ROTATE, NOTE, MODE, VELO |
| CHANCE ✔ | X | each note plays with this chance | AMOUNT |
| TRANSPOSE ✔ | X | moves notes, on every Nth step | SEMI, EVERY |
| QUANTIZE ✔ | X | pulls notes into a scale (later: the chord lane's chord) | ROOT, SCALE |

### 4. Evolving

| Module | | What it does | Knobs |
| --- | --- | --- | --- |
| TURING | S | a loop of random notes; LOCK decides how likely each step changes a pass: repeat, drift, or random (Music Thing Turing Machine) | LOCK, RANGE, BASE, DENSITY |
| MUTATE | X | changes notes a little every pass, and the changes stick and build up (Moog Labyrinth's Corrupt); FREEZE keeps it, UNDO steps back | AMOUNT, PITCH, RHYTHM, RANGE |
| RANDOM | S | fresh random notes; DÉJÀ VU reuses recent ones (Mutable Marbles); BIAS and SPREAD shape where they fall | DÉJÀ VU, LOOP, RANGE, BIAS, SPREAD |
| DRUNK | X | each note wanders a step or two up or down the scale from the last | STEP, CHANCE |
| WEIGHTS | X | how likely each scale degree is when notes are picked | 7 degrees (two pages) |

### 5. Rules and movement

| Module | | What it does | Knobs |
| --- | --- | --- | --- |
| COND | X | Elektron's trig conditions: A:B, FILL, PRE, NEI, 1ST, NOT 1ST | TYPE, A, B, ON STEPS |
| ACCUM | X | each pass shifts pitch by an interval until a limit, then folds or wraps (Intellijel Metropolix) | INTERVAL, LIMIT, MODE |
| DIRECTION | L/X | forward, backward, ping-pong, random, Brownian | MODE |
| ROTATE | X | the pattern shifts a step every N bars, so accents travel | BY, EVERY |
| MIRROR | X | inversion around an axis, retrograde (backwards) | AXIS, MODE |
| RATCHET | X | repeats a note 2-4 times in its step, with a chance; curves speed up or slow down | COUNT, CHANCE, CURVE |
| ECHO | X | repeats notes later, quieter, optionally climbing a scale each repeat | TIME, REPEATS, FADE, PITCH |
| ARP | X | arpeggiates held or chord notes | MODE, RATE, OCTAVES |
| HUMANIZE | X | small random timing and velocity | TIME, VELO |
| ORNAMENT | X | grace notes and flams before a note (Ableton Live 12) | KIND, CHANCE |
| STRUM | X | spreads several notes a little in time | SPEED, DIRECTION |
| RECOMBINE | X | shuffles the order of the pitches, the rhythm stays | MODE, EVERY |
| CONNECT | X | fills gaps with passing notes between written ones | DENSITY, STYLE |
| VELO SHAPE | X | a velocity curve or ramp over the bar | SHAPE, DEPTH |
| PLOCK | X | per-step locks of any voice or module knob (Elektron) | (per step) |
| accent, slide | (STEPS) | per-step flags: accent pushes the filter envelope, slide glides without retrigger (TB-303) | (per step) |

### 6. Tracks together

| Module | | What it does | Knobs |
| --- | --- | --- | --- |
| LANE IN | S | another lane's notes as this one's source | LANE |
| MERGE | S | a second lane's notes mixed in | LANE |
| CANON | S | another lane's notes, N steps later, transposed: a round | LANE, DELAY, SEMI |
| CONVERSATION | X | answers when another lane pauses, with a variation of its last phrase; rests while it plays | LANE, VARIATION |
| TIDES | X | trades density with another lane: one swells as the other fades | LANE, RATE, DEPTH |
| GHOSTS | X | notes other modules removed come back now and then, quiet, an octave down | CHANCE, VELO, OCTAVE |
| LANE TRANSPOSE | X | another lane's notes transpose this one (Squarp Hapax) | LANE, ROOT |
| PHASE | L | runs a hair faster, drifts out of sync and back in (Steve Reich) | DRIFT |

### 7. Harmony

| Module | | What it does | Knobs |
| --- | --- | --- | --- |
| CHORDS | L | a chord lane: a progression every QUANTIZE can follow (Conductive Labs NDLR) | (per step: chord) |
| HARMONIZE | X | adds a third, fifth or a whole chord to each note | INTERVALS, VOICING |
| TONNETZ | S/L | chords that walk through harmony one note at a time (neo-Riemannian P, L, R; Ornament & Crime) | MOVES, EVERY |
| KEY WALK | G | the key drifts around the circle of fifths every N bars | EVERY, DIRECTION |
| MOOD | G | one knob through the modes, bright to dark: lydian, ionian, mixolydian, dorian, aeolian, phrygian | MOOD |

### 8. Form and keeping

| Feature | | What it does | Knobs |
| --- | --- | --- | --- |
| FORM | X | keeps the bars a lane generates and repeats them in a song shape: A A B A, A B A C... | SHAPE, BARS |
| CAPTURE | P | prints what a generative lane played over the last bars into a STEPS lane | BARS |
| EROSION | X | each pass the pattern loses a note until almost silent, then grows back (bloom) | RATE, FLOOR |
| song mode | G | sets chained into a song | |
| scenes | G | two stored sets of knob values and a crossfade between them (Elektron Octatrack) | FADE |

### 9. Performance and macros

| Feature | | What it does | Knobs |
| --- | --- | --- | --- |
| ENERGY | G | one knob: every lane busier or sparser | ENERGY |
| STEER | G | one knob: every generative module toward order or chaos | STEER |
| WEATHER | G | a slow "day" over minutes, calm to storm and back: density, mutation, filter together | LENGTH, DEPTH |
| HEARTBEAT | G | the tempo breathes a few BPM | DEPTH, RATE |
| WARP | X/G | tape: wow and flutter on the timing, DROPOUT swallows a note now and then | WOW, FLUTTER, DROPOUT |
| key transpose | P | hold a key while it plays: the sequence moves to that key (Roland SH-101) | |
| PERFORM keys | P | the 27 keys as actions: stutter, reverse, half time, jump, re-roll, freeze, mutation burst, invert, fill (Pocket Operators, OP-Z punch-ins) | |
| FILL, mute groups | P | a fill variation while held; several lanes muted at once (Elektron) | |
| SCRUB | P | a knob drags the playhead back and forth | |

### 10. The lab

| Module | | What it does | Knobs |
| --- | --- | --- | --- |
| MARKOV | S | learns which note follows which from what you play (REC), then improvises in your style | TEMPERATURE, ORDER |
| SHADOW | S | listens to what you play live and answers a bar later in your style | DELAY, VARIATION |
| LIFE | S | steps are cells that live, die and spread each bar (Conway) | RULE, SEED |
| AUTOMATON | S | a 1D cellular automaton: each pass a new row of 16 cells (Wolfram rules 30, 90, 110...) | RULE, SEED |
| ANT | S | Langton's ant walks the 4 x 4 step grid, flipping steps | STEPS, START |
| CARTESIAN | L | the steps as a 4 x 4 grid walked along X and Y at their own speeds (Make Noise René) | X DIV, Y DIV, PATH |
| GRIDS | S | a rhythm map moved through with X and Y, and DENSITY (Mutable Grids) | X, Y, DENSITY |
| INFINITY | S | Per Nørgård's infinity series: self-similar, never repeats | SEED, INTERVAL |
| L-SYSTEM | S | a motif rewrites itself by rules each pass and grows | RULE, DEPTH |
| CHAOS | S | pitch from the Lorenz attractor: smooth, never settles (Ornament & Crime) | SPEED, SHAPE |
| BYTEBEAT | S | a tiny formula over time becomes the pattern (Ornament & Crime) | FORMULA, SHIFT |
| TOMBOLA | S | notes as balls in a spinning shape, playing when they hit a wall (Teenage Engineering OP-1) | SPIN, GRAVITY, BALLS |
| EVOLVE | S | plays variations; KEEP the ones you like; it breeds new ones from them | MUTATION, POPULATION |
| ORACLE | G | every N bars draws a card that changes a rule (like WORKORDER's cards) | EVERY, DECK |

### How the catalog came out (milestones 4-10)

Built in one go, with the engine rebuilt first so that everything fits: a step makes **notes** (up to 12, each with
its own time inside or after the step, velocity, length, accent, slide and locks), a **scheduler** plays them at
their time, and a **pool of 10 voices** plays them with their track's sound (a chord's or an echo's notes on voices
of their own). The names are the short ones the FM-1's screen takes; where the build differs from the plan above:

| Planned | Built | How it differs |
| --- | --- | --- |
| MUTATE's UNDO | HISTORY | a knob: which past pass plays (up to 8 back), as it was |
| RANDOM's DÉJÀ VU | LOCK, BIAS, SPREAD | LOCK keeps the notes (as before); no separate loop |
| DRUNK (FX) | DRUNK (pitch) | a source: each note from the last |
| WEIGHTS on 7 degrees | 12 note names | C to B, and REACH (how far a note may move) |
| COND | RULES | A:B, FIRST, FILL, AFTER YES / NO (PRE), each NOT; no NEI. WHERE: which steps it judges |
| ACCUM, DIRECTION, HUMANIZE, ORNAMENT, VELO SHAPE | CLIMB, PATH, HUMAN, GRACE, DYNAMIC | as planned, the names short |
| RECOMBINE | SHUFFLE | shuffles the steps, rhythm and pitch together |
| PLOCK | a step's CUTOFF and DECAY | locks of those two, not of any knob |
| LANE IN, CONVERSATION, LANE TRANSPOSE | FOLLOW, REPLY, KEYED | REPLY plays back what the other said a beat or bar ago, without a variation |
| GHOSTS | GHOSTS | quiet notes in the rests (the last note again), not the dropped notes coming back |
| PHASE | PHASE (FX) | the timing drifts late and back over many passes, rather than a faster clock |
| TIDES | TIDES | the velocity follows how busy the other track is, not its density |
| CHORDS (a lane, a chord a step) | CHORDS (pitch) | 8 progressions in the key, a chord every 1-4 bars |
| KEY WALK, MOOD | GLO > THE KEY | the mood is one of the ten scales; WALK by fifths, fourths, a step, or at random |
| CAPTURE (the last bars) | SEL + REC | the last pass, into the next empty track |
| song mode (sets chained) | SONG | scenes chained, so many bars each |
| WEATHER | WEATHER | a slow random drift of ENERGY and STEER, not the filter |
| key transpose (held) | KEYS TRANSPOSE | a key sets it (it stays); HOME > ORACLE |
| mute groups, SCRUB | black keys mute, one by one | no groups; SCRUB not built |
| MARKOV (from what you play) | MARKOV | learns from the notes you wrote |
| SHADOW (answers in your style) | SHADOW | plays back what you played, a bar or more later |
| AUTOMATON, CARTESIAN, GRIDS, INFINITY, L-SYSTEM, BYTEBEAT | CELLS, XY, MAPS, ENDLESS, GROW, BYTES | XY: one WIDTH and four paths, not two speeds; MAPS: 9 patterns of OLDSCHOOL's own |
| TOMBOLA (a spinning shape, gravity) | TOMBOLA | balls between two walls; SPIN makes their speeds wander |
| EVOLVE (keep the ones you like) | EVOLVE | evolves toward a TARGET you choose: there is no way to rate a pattern on the FM-1 |

Saving: the set's first bank holds the settings, the modulation, the scenes and the song (OSQ6, with room to grow);
each track keeps its own bank. Sets saved as OSQ4 or OSQ5 load, what they lack starting as new.

## What fm1-dock allows (read from its code)

| | |
| --- | --- |
| MIDI clock **in over USB** | ✔ reaches a module's `midi()`: clock, start, stop, continue |
| MIDI clock **in over TRS** | ✘ the host drops realtime messages from the jack (`din_get` in `dock.c`); fixing that means changing the host |
| MIDI **out** | over USB and Bluetooth (`midi_send`, main loop only), **not** the TRS jack |
| Audio budget | `render()`: 5.8 ms per 256 frames; aim to stay under half. fm1-dock stops a module that renders slower than real time |
| Second core | `c1_run` / `c1_wait` from the render: OLDSCHOOL runs voices 0-4 and the shared effects there |

So outboard sequencing (milestone 11) goes FM-1 **USB** → a USB host (phone or laptop) → CME U6MIDI Pro → CME Thru5 → synths. Making the FM-1 its own master over TRS would need fm1-dock host changes, or later a hardware USB host.

## The rig (for milestone 11)

| Channel | Destination |
| --- | --- |
| 1 | FM-1 A internal voice |
| 2 | FM-1 B internal voice |
| 3 | Behringer Crave |
| 4 | Behringer Model 15 |
| 5 | Sonicware Texture Lab |
| 6 | Tracker Mini |
| 16 | Sequencer control (pattern change, panic) |

Audio: synth outs → analog mini mixer → Tracker Mini line in, for resampling. Power everything from one supply.

## Open questions

- [x] Render load: the emulator's heavy set peaks near 60 % of a block, no overruns (`emu-stress-log.txt` on the builds branch)
- [x] The sequencer takes the whole panel (`HB_F_PANEL`); the mapping is above
- [ ] Which note view sticks (all four are on SEQ's PRESETS to try)
- [x] The FM-1's four knobs are in a row (the photo in fm1-dock's docs): the values are drawn in a row
- [x] The navigation: tried on the device, too hard; design 3 (the controls as the FM-1 prints them) replaces it
- [ ] Standalone firmware (.fwsc, the whole FM-1) or an fm1-dock module?
- [ ] Is a module's two pages of four enough, or do some want more?
- [ ] An identity of its own for the standalone package before sharing it
- [ ] Texture Lab TRS MIDI: Type A or B?
- [ ] Does the Model 15 have a MIDI THRU?
- [ ] Shared sequencer code with the nostalgia-box firmware, or separate?
