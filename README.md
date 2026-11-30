# oldschoolsequencer

A sequencer firmware for the M-VAVE FM-1, built as a module for [fm1-dock](https://github.com/holyymelon/fm1-dock):
up to 8 tracks of stacked rhythm, pitch and FX modules that mutate each other, 8 modulators routed to any knob, and
a voice for every track, each with its own sound.

The plan, step by step: [SPEC.md](SPEC.md).

**The latest build in the emulator** (every screen, the default set playing; updated on every push):

![every screen of the latest build](https://raw.githubusercontent.com/holyymelon/oldschoolsequencer/builds/screens.png)

Render load and sound: [the branch builds](https://github.com/holyymelon/oldschoolsequencer/tree/builds).

## The sequencer

1 to 8 **tracks** (GLO > TRACKS), each 1 to 128 steps long with its own clock divider, output (the voice, or
off) and mute. A track is three small **stacks**, read left to right:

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

A link's AMOUNT sets how often a FLIP happens; BOTH WAYS makes A change B too.

| Module | What it does |
| --- | --- |
| STEPS (rhythm) | the steps you write |
| EUCLID | pulses spread evenly: PULSES, STEPS, ROTATE, VELOCITY |
| RANDOM (rhythm) | random hits: DENSITY, and LOCK keeps them |
| STEPS (pitch) | the notes you write: at their step, or in turn (LIST); BASE moves them |
| RANDOM (pitch) | random notes between LOW and HIGH; LOCK keeps them |
| CHANCE | each note plays with this chance |
| SHIFT | moves notes by semitones, on every Nth step |
| SCALE | pulls notes into a scale (ten, from CHROMATIC to BLUES) |

Every FX has a **WHEN**: ON, SOMETIMES (a pass at random), EVERY (Nth pass), FILL (while SEL + ARP is held), ALTERNATE.

The screens show what happened to every note: solid = played as written; the written note dim and the played one
solid = a module changed it; an outline = dropped; small = added. The step playing is spelled out: "7: C3 > G3 BY
SHIFT". The notes come in four views (PRESETS on SEQ): LIST, GRID, BARS, ROLL; BARS and ROLL zoom out to 32, 64 or
128 steps (SEQ's second page). The clock is internal (tempo, swing) or USB MIDI clock. SAVE held keeps the whole set.

## Modulation

8 modulators, each any of these:

| Modulator | What it plays |
| --- | --- |
| LFO | a wave (sine, triangle, saw up, saw down, square), in time with the tempo (1/16 to 16 bars) or free (0.02-20 Hz) |
| S&H | a new random value every 1/16 to 16 bars, smoothed or not; LOCK keeps them, so a loop of LENGTH values comes back |
| ENV | an envelope (attack, decay), started by a track's notes |
| STEP | its own 16 values, one every 1/16 to 16 bars (set them on its STEPS pages) |
| CHAOS | a restless line that never repeats |
| VELOCITY | the velocity of a track's last note |
| MIDI CC | a controller from MIDI in (the mod wheel is 1) |

**Hold LFO and turn any knob, on any page**: the modulator shown on LFO goes to that knob, as deep as you turn (back
to nothing, and the route is gone). LFO's ROUTES and WHERE pages do the same from a list. 64 routes, each with an amount (±100 %) and an optional VIA: a second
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
| HOME | every track; the knobs: the chosen track's main knobs |
| SEQ | the chosen track's steps, **on the 16 white keys** / again: the view and zoom |
| EDIT | its rhythm and pitch modules |
| FX | its FX chain |
| LFO | modulation: the 8 modulators, live / again: their routes / again: where a route goes |
| ENV | the voice / again: its next page |
| GLO | settings / again: every control |
| PLAY / REC | run and stop / every key plays and records |
| SAVE held | save the set |
| SELECT | the page (the dots at the top right) |
| ALGORITHM | the track |
| PRESETS | what goes here: the module in a slot (EMPTY at the left end), the modulator's type, SEQ's view |
| KNOB 1-4 | the four values in the row at the bottom of every page |
| white keys | in SEQ, the steps: off = empty, dim = a note, bright = playing. A tap turns a step on or off; held, the knobs set its NOTE, VELOCITY, LENGTH (hold several to set them all) |
| black keys | what the page has: tracks 1-8 (HOME, SEQ); slots (EDIT: rhythm on the first group of three, pitch on the second; FX: the first four); modulators 1-8 (LFO). Their lights: bright = chosen, dim = in use |
| other keys | play (with REC, all of them) |
| OCT- / OCT+ | in SEQ, the 16-step pages (lit when there are more that way); elsewhere the octave |
| SEL held | the one shift; the screen lists what it does: + a knob, ten at a time; + PLAY, from the top; + ARP, FILL; + SAVE, back to the saved set; in SEQ + a step, copy then paste; + a track's key, mute |
| LFO held + a knob | route the modulator shown to that knob, as deep as you turn (the screen says so while LFO is held) |
| HOME held | fm1-dock's picker |

The button you're in is lit. ARP is kept for an arpeggiator.

## The voices

Every track has its own voice and its own sound (saved with the set): all of them play at once. ENV edits the chosen
track's sound; the keys and MIDI in play the chosen track's voice. A track's OUTPUT (SEQ) is VOICE or OFF.

| | |
| --- | --- |
| Oscillators | saw, pulse (an LFO on its width), a sub square (1 or 2 octaves down), noise, into a mixer |
| Filter | 24 dB low-pass (two zero-delay state-variable stages, the second resonant): CUTOFF, RESONANCE, ENVELOPE, KEYBOARD, LFO SWEEP |
| Envelope | one ADSR for filter and amp; the amp can follow the gate instead (AMP: GATE) |
| LFO | triangle, to the pulse's width and the cutoff |
| Playing | each voice mono: its track and the keys share it, the last to strike plays |
| The mix | the voices summed, then a soft clip: one alone as loud as before, several bend gently together |

The first set: track 1 a bass, 2 a pluck an octave up, 3 a lead, 4 a bell. ENV opens five pages (OSC, PULSE, FILTER,
ENV, MOD); ENV again or SELECT turns the page; the knobs set its four values. MIDI CC 74, 71, 73 and 72 set the chosen
track's cutoff, resonance, attack and release.

## Try it

Every push to `main` builds on GitHub Actions (**Actions → build**):

- `oldschool.fwsc`: a standalone firmware with only this module, for the emulator on the phone (or an FM-1).
  Standalone builds have no Bluetooth MIDI.
- `oldschool.dock`: the module, to add to an installed fm1-dock next to the other synths
  (drop it on fm1-dock's console page, or run `tools/dock.py deploy`).
- `host-test.wav`: the sequencer played on a Linux computer, as a quick check of the sound.
- `screens.png`, `screen-start.png`, `emu-audio.wav`, `emu-log.txt`: the firmware run in fm1-emu's emulator:
  every page, a phrase on the keys, and the render load (`tools/screens.py`).

You'll find them on the run's page (the artifact **oldschool**) and on the branch **builds**.

## Work on it

```sh
tests/run_host.sh ../fm1-dock      # the module on your computer: build/host/oldschool.wav and screen-*.png, in seconds
python3 tools/gen_tables.py        # after changing a table's range: writes src/oss_tables.h
```

The host test builds the module with flags that refuse `double` (the FM-1 has no double-precision FPU), then drives the module through its panel as a person would and checks the notes each module makes, every link, FLIP evolving, WHEN, 128-step tracks, modulation (what a route does to the notes, the voice, the tempo and a track's steps; VIA; ENV, S&H with LOCK, STEP; LFO + knob, ROUTES and WHERE; that nothing as set moves), the clock (internal and USB), and the controls as a person uses them: the white keys as steps and their lights, the black keys, OCT's step pages, PRESETS filling and emptying slots, SEL's shortcuts, SAVE held, REC; and every screen (pictures in `build/host/`).

`src/` is exactly what goes into fm1-dock's `modules/oldschool/`. The chip's rules are in fm1-dock's
[docs/RULES.md](https://github.com/holyymelon/fm1-dock/blob/main/docs/RULES.md).

GPL-3.0-only, like fm1-dock, which it builds against.
