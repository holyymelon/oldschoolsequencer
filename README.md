# oldschoolsequencer

A sequencer firmware for the M-VAVE FM-1, built as a module for [fm1-dock](https://github.com/holyymelon/fm1-dock):
up to 8 tracks of stacked rhythm, pitch and FX modules that mutate each other, 8 modulators routed to any knob, and
its own monophonic voice.

The plan, step by step: [SPEC.md](SPEC.md).

**The latest build in the emulator** (every screen, the default set playing; updated on every push):

![every screen of the latest build](https://raw.githubusercontent.com/holyymelon/oldschoolsequencer/builds/screens.png)

Render load and sound: [the branch builds](https://github.com/holyymelon/oldschoolsequencer/tree/builds).

## The sequencer

1 to 8 **tracks** (SETTINGS > TRACKS), each 1 to 128 steps long with its own clock divider, output (the voice, or
off) and mute. A track is three small **stacks**, read left to right:

```
RHYTHM  [EUCLID] XOR [RANDOM] +      which steps play
PITCH   [RANDOM] +                   which note each hit gets
FX      [CHANCE] [SCALE] +           what happens to it on the way out
```

Up to 3 rhythm modules, 3 pitch modules and 4 FX. Between two stacked modules sits a **link**, and links are where
the modules mutate each other:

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
| EUCLID | pulses spread evenly: PULSES, STEPS, ROTATE, VELO |
| RANDOM (rhythm) | random hits: DENSITY, and LOCK keeps them |
| STEPS (pitch) | the notes you write: at their step, or in turn (LIST); BASE moves them |
| RANDOM (pitch) | random notes between LOW and HIGH; LOCK keeps them |
| CHANCE | each note plays with this chance |
| SHIFT | moves notes by semitones, on every Nth step |
| SCALE | pulls notes into a scale (ten, from CHROMATIC to BLUES) |

Every FX has a **WHEN**: ON, SOMETIMES (a pass at random), EVERY (Nth pass), FILL (while FILL is held), ALTERNATE.

The screens show what happened to every note: solid = played as written; the written note dim and the played one
solid = a module changed it; an outline = dropped; small = added. The step playing is spelled out: "7: C3 > G3 BY
SHIFT". The notes come in four views (ARP, again for the next): LIST, GRID, BARS, ROLL; BARS and ROLL zoom out to
32, 64 or 128 steps (PRESETS). The clock is internal (tempo, swing) or USB MIDI clock. SAVE keeps the whole set.

## Modulation

8 modulators, each any of these:

| Modulator | What it plays |
| --- | --- |
| LFO | a wave (sine, triangle, saw up, saw down, square), in time with the tempo (1/16 to 16 bars) or free (0.02-20 Hz) |
| S&H | a new random value every 1/16 to 16 bars, smoothed or not; LOCK keeps them, so a loop of LENGTH values comes back |
| ENV | an envelope (attack, decay), started by a track's notes |
| STEP | its own 16 values, one every 1/16 to 16 bars (set them on its DEEP page) |
| CHAOS | a restless line that never repeats |
| VELOCITY | the velocity of a track's last note |
| MIDI CC | a controller from MIDI in (the mod wheel is 1) |

**Hold LFO and turn any knob, on any page**: the modulator shown on MODULATION goes to that knob, as deep as you turn
(back to nothing, and the route is gone). 64 routes, each with an amount (±100 %) and an optional VIA: a second
modulator that scales it (a route VIA the mod wheel only moves while the wheel is up). A route can go to any module's
knob, a link's type and amount, an FX's WHEN, a track's steps, divider and mute, the tempo and swing, every knob of the
voice, and the modulators' own knobs. Never to which modules there are or where notes go.

What's set never changes: a modulated knob shows its name inverted, and under its value a bar: the tick where it's
set, the block where it plays now. A track's steps and divider change at the start of its next pass, never in the
middle. The first set already moves: 1 LFO opens the voice's filter, 2 LFO and 3 S&H work on track 2's rhythm, and 4
ENV (track 1's notes) on the voice's resonance.

## Controls

A button is a page; pressed again, it goes to the next page. The four knobs are always the four values shown in a
row; SEL goes deeper. GLO held is **FUNC**.

| | |
| --- | --- |
| SEQ | the tracks / again: the track set (length, divider, output, mute) |
| EDIT | the chosen track's stacks / again: the module's next page (an FX's WHEN) |
| ARP | the track's notes / again: the next view |
| ENV | the voice / again: its next page |
| LFO | modulation: the 8 modulators, live / again: every route |
| LFO held + a knob | route the modulator shown to that knob |
| SELECT turn | choose: the track, a module or link, the step, the modulator, the route |
| ALGO | the chosen module's, link's or modulator's type; on a "+", adds one |
| PRESETS | the page; on the notes: the zoom |
| KNOB 1-4 | the four values shown |
| SEL | deeper (every knob, what each link does) / back |
| FX | add a module to the chosen stack |
| PLAY / REC | run and stop / the keys write steps |
| GLO / GLO held | settings / every control |
| FUNC + FX | remove the chosen module (on ROUTES: the chosen route) |
| FUNC + a key | go to track 1-8 |
| FUNC + ARP | FILL, while held |
| FUNC + PLAY / SAVE | restart / reload the saved set |
| FUNC + a knob | ten at a time |
| OCT- / OCT+ | the keys' octave |
| SAVE | save the set |
| HOME held | fm1-dock's picker |

## The voice

| | |
| --- | --- |
| Oscillators | saw, pulse with PWM, a sub square (−1 or −2 octaves), noise, all into a mixer |
| Filter | 24 dB low-pass (two zero-delay state-variable stages, the second resonant), with envelope, key and LFO amounts |
| Envelope | one ADSR for filter and amp; the amp can follow the gate instead (VCA = GATE) |
| LFO | triangle, to pulse width and cutoff |
| Playing | mono; the keys and the sequencer share it, the last to strike plays |

ENV opens its five pages (OSC, PULSE, FILTER, ENV, MOD); ENV again, SELECT or PRESETS turns the page; the knobs set its
four values.
MIDI CC 74, 71, 73 and 72 set cutoff, resonance, attack and release.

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

The host test builds the module with flags that refuse `double` (the FM-1 has no double-precision FPU), then drives the module through its panel as a person would and checks the notes each module makes, every link, FLIP evolving, WHEN, 128-step tracks, modulation (what a route does to the notes, the voice, the tempo and a track's steps; VIA; ENV, S&H with LOCK, STEP; LFO + knob; that nothing as set moves), the clock (internal and USB), recording, FUNC, adding and removing modules, saving, and every screen (pictures in `build/host/`).

`src/` is exactly what goes into fm1-dock's `modules/oldschool/`. The chip's rules are in fm1-dock's
[docs/RULES.md](https://github.com/holyymelon/fm1-dock/blob/main/docs/RULES.md).

GPL-3.0-only, like fm1-dock, which it builds against.
