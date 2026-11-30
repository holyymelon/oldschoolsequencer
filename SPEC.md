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

## The sequencer: modular lanes

![lanes, edit, controls](docs/mockups/sequencer.png)

Everything is a **module** from one shared pool. A **lane** is a chain of modules of any length; notes flow through it left to right, and each module can change, drop or add them. Stacking is free: any order, the same module twice, two sources merged.

```
LANE 1  [EUC] > [MUT] > [CHN] > [QNT]   > VOICE
LANE 2  [TUR] > [ACC] > [RAT]           > MIDI CH 3
LANE 3  [IN1] > [TRN] > [CHN]           > MIDI CH 4   (lane 1's notes, transposed, thinned)
```

| | |
| --- | --- |
| Pool | 64 modules, each the same fixed-size record: type, 8 parameters (two pages of four knobs), its own state |
| Modulation | 64 routes: a source (LFO, RANDOM, ENV, another lane's notes) turns any parameter of any module |
| Lanes | up to 16, four on screen; each a chain from the pool, with a destination (the voice now, a MIDI channel later) |
| Wiring | chains, plus **LANE IN** (another lane's notes as a source) and **MERGE** (a second source into a chain) |
| The note | pitch, velocity, length, microtiming, and what happened to it (which module changed, dropped or added it), for the display |
| Clock | internal tempo, or USB MIDI clock (start / stop / continue); counted in `render()`, so timing is sample-exact |

### Modules

Every idea below is a module in a lane's chain (S = a source, it makes notes; X = a shaper, it changes, drops or adds
them), a lane setting, or a global feature. The full catalog, with knobs and milestones: [the module catalog](#the-module-catalog).

### The note views (a setting, to try them all)

![four views](docs/mockups/views.png)

**SETTINGS > VIEW**: LIST (written / played / by which module), GRID (4 x 4 cells with note names), BARS (height = pitch), ROLL (one lane on a keyboard). In every view: played as written = solid, changed = the written note dim and the played one solid, dropped = an outline or an X, added = a small mark or a +. The view can be switched while it plays.

### Controls (the sequencer takes the whole panel, `HB_F_PANEL`)

| | |
| --- | --- |
| SELECT turn / SEL press | choose a lane or module / open it |
| ALGORITHM | the module's type |
| PRESETS | the parameter page |
| KNOB 1-4 | the four values |
| SEQ | the lanes screen |
| EDIT | edit the chosen module |
| FX / FX + SEL | add a module after the chosen one / remove it |
| LFO | the modulation routes |
| ENV | the voice's pages |
| GLO | settings: tempo, scale, clock, VIEW; held: the controls screen |
| PLAY / REC | run and stop / record the keys into STEPS |
| KEYS | notes and steps |
| SAVE | save the set |
| HOME held | back to fm1-dock's picker |

Every footer shows the printed button name with what it does; a CONTROLS screen lists them all.

## Milestones

1. **Voice** ✔ oscillators, mixer, filter, ADSR, LFO, glide; the dense green screen.
2. **Engine** ✔ (to try on the FM-1): the pool, lanes, the note pipe, STEPS, EUCLID, CHANCE, TRANSPOSE, QUANTIZE; clock
   (internal + USB, swing); the lanes screen and the four views; the panel takeover; the controls screen; saving.
3. **Evolving:** TURING, MUTATE (+ FREEZE, UNDO), RANDOM (déjà vu, bias, spread), DRUNK, WEIGHTS.
4. **Rules and movement:** COND, ACCUM, DIRECTION, ROTATE, MIRROR, RATCHET, ECHO, ARP, HUMANIZE, ORNAMENT, STRUM,
   RECOMBINE, CONNECT, VELO SHAPE, PLOCK; accent and slide on STEPS.
5. **Lanes together:** LANE IN, MERGE, CANON, CONVERSATION, TIDES, GHOSTS, LANE TRANSPOSE, PHASE.
6. **Harmony:** the chord lane (CHORDS), QUANTIZE following it, HARMONIZE, TONNETZ, KEY WALK, MOOD.
7. **Form and keeping:** FORM, CAPTURE, EROSION, longer lanes (32 / 64 steps, paged), pattern chain and song mode,
   scenes with a crossfade.
8. **Performance and macros:** ENERGY, STEER, WEATHER, HEARTBEAT, WARP, key transpose, PERFORM keys (punch-ins: stutter,
   reverse, half time, jump, re-roll, freeze, burst), FILL, mute groups, SCRUB.
9. **The lab:** MARKOV, SHADOW, LIFE, AUTOMATON, ANT, CARTESIAN, GRIDS, INFINITY, L-SYSTEM, CHAOS, BYTEBEAT, TOMBOLA,
   EVOLVE, ORACLE.
10. **Modulation:** the route list; LFO, RANDOM, ENV and LANE as sources, to any knob of any module.
11. **Outboard MIDI:** each lane to a MIDI channel over USB, clock out.
12. **More voice:** a 4-pole ladder, polyphony or paraphony, within the measured CPU budget.

The order can change: any milestone's modules can be pulled forward. The screen style:
[docs/mockups/screen-sizes.png](docs/mockups/screen-sizes.png) (the dense one, 3, was chosen).

## The module catalog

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

### 3. Evolving

| Module | | What it does | Knobs |
| --- | --- | --- | --- |
| TURING | S | a loop of random notes; LOCK decides how likely each step changes a pass: repeat, drift, or random (Music Thing Turing Machine) | LOCK, RANGE, BASE, DENSITY |
| MUTATE | X | changes notes a little every pass, and the changes stick and build up (Moog Labyrinth's Corrupt); FREEZE keeps it, UNDO steps back | AMOUNT, PITCH, RHYTHM, RANGE |
| RANDOM | S | fresh random notes; DÉJÀ VU reuses recent ones (Mutable Marbles); BIAS and SPREAD shape where they fall | DÉJÀ VU, LOOP, RANGE, BIAS, SPREAD |
| DRUNK | X | each note wanders a step or two up or down the scale from the last | STEP, CHANCE |
| WEIGHTS | X | how likely each scale degree is when notes are picked | 7 degrees (two pages) |

### 4. Rules and movement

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

### 5. Lanes together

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

### 6. Harmony

| Module | | What it does | Knobs |
| --- | --- | --- | --- |
| CHORDS | L | a chord lane: a progression every QUANTIZE can follow (Conductive Labs NDLR) | (per step: chord) |
| HARMONIZE | X | adds a third, fifth or a whole chord to each note | INTERVALS, VOICING |
| TONNETZ | S/L | chords that walk through harmony one note at a time (neo-Riemannian P, L, R; Ornament & Crime) | MOVES, EVERY |
| KEY WALK | G | the key drifts around the circle of fifths every N bars | EVERY, DIRECTION |
| MOOD | G | one knob through the modes, bright to dark: lydian, ionian, mixolydian, dorian, aeolian, phrygian | MOOD |

### 7. Form and keeping

| Feature | | What it does | Knobs |
| --- | --- | --- | --- |
| FORM | X | keeps the bars a lane generates and repeats them in a song shape: A A B A, A B A C... | SHAPE, BARS |
| CAPTURE | P | prints what a generative lane played over the last bars into a STEPS lane | BARS |
| EROSION | X | each pass the pattern loses a note until almost silent, then grows back (bloom) | RATE, FLOOR |
| longer lanes | L | 32 or 64 steps, paged on screen | LENGTH |
| song mode | G | sets chained into a song | |
| scenes | G | two stored sets of knob values and a crossfade between them (Elektron Octatrack) | FADE |

### 8. Performance and macros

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

### 9. The lab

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

A module record has 8 knobs and 64 bytes of its own data. Most modules fit; the big ones (MARKOV's table, LIFE's and
AUTOMATON's cells, EVOLVE's population, CAPTURE's bars) get a buffer from a shared heap in the module RAM (272 KiB,
about 150 KiB free now).

## What fm1-dock allows (read from its code)

| | |
| --- | --- |
| MIDI clock **in over USB** | ✔ reaches a module's `midi()`: clock, start, stop, continue |
| MIDI clock **in over TRS** | ✘ the host drops realtime messages from the jack (`din_get` in `dock.c`); fixing that means changing the host |
| MIDI **out** | over USB and Bluetooth (`midi_send`, main loop only), **not** the TRS jack |
| Audio budget | `render()`: 5.8 ms per 256 frames; aim to stay under half. fm1-dock stops a module that renders slower than real time |
| Second core | available (`c1_run`) if the voice ever needs it |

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

- [ ] Render load of the voice on the FM-1 (milestone 2)
- [x] The sequencer takes the whole panel (`HB_F_PANEL`); the mapping is above, to try on the device
- [ ] Which note view sticks (all four are in SETTINGS to try)
- [ ] Is a module's two pages of four enough, or do some want more?
- [ ] An identity of its own for the standalone package before sharing it
- [ ] Texture Lab TRS MIDI: Type A or B?
- [ ] Does the Model 15 have a MIDI THRU?
- [ ] Shared sequencer code with the nostalgia-box firmware, or separate?
