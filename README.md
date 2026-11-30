# oldschoolsequencer

A sequencer firmware for the M-VAVE FM-1, built as a module for [fm1-dock](https://github.com/holyymelon/fm1-dock):
lanes of stackable modules that make notes and change them, with its own monophonic voice.

The plan, step by step: [SPEC.md](SPEC.md).

**The latest build in the emulator** (every screen, the default set playing; updated on every push):

![every screen of the latest build](https://raw.githubusercontent.com/holyymelon/oldschoolsequencer/builds/screens.png)

Render load and sound: [the branch builds](https://github.com/holyymelon/oldschoolsequencer/tree/builds).

## The sequencer

A **lane** is a chain of **modules** from one shared pool (64). Notes flow through the chain: the first source writes
them, and every module after it can change, drop or add notes. The screens show what happened to each one.

| Module | What it does |
| --- | --- |
| STEPS | the notes you write (the keys with REC, or the knobs on the lane screen) |
| EUCLID | pulses spread evenly over the lane: ADD notes, KEEP only the pulses, or CUT them |
| CHANCE | each note plays with this chance |
| TRANSPOSE | moves notes by semitones, on every Nth step |
| QUANTIZE | pulls notes into a scale |

Up to 16 lanes of up to 16 steps, each with its own length, clock divider, output (the voice, or off) and mute. The
clock is internal (tempo, swing) or USB MIDI clock. The set is saved with SAVE.

**The note views** (SETTINGS > VIEW, or ALGO on the lane screen): LIST, GRID, BARS, ROLL. Solid = played as written;
the written note dim and the played one solid = a module changed it; an outline = dropped; small = added.

## Controls

| | |
| --- | --- |
| SELECT turn | the lane, the step or the module |
| SEL | open: lanes > lane > module; on INSERT: add it |
| ALGO | the module's type (EDIT), the view (LANE) |
| PRESETS | the module's page |
| KNOB 1-4 | the four values: lane length, divider, output, mute (LANES); note, velocity, gate, on (LANE); the module's (EDIT) |
| SEQ / EDIT / ENV | the lanes / the chosen module / the voice |
| FX / FX + SEL | add a module / remove the chosen one |
| GLO / GLO held | settings / every control |
| PLAY / REC | run and stop / the keys write steps |
| ARP | clear the step at the cursor |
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

ENV opens its five pages (OSC, PULSE, FILTER, ENV, MOD); SELECT turns the page, the knobs set its four values.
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

The host test builds the module with flags that refuse `double` (the FM-1 has no double-precision FPU), then drives the module through its panel as a person would and checks the notes each module makes, the clock (internal and USB), recording, adding and removing modules, saving, and every screen (pictures in `build/host/`).

`src/` is exactly what goes into fm1-dock's `modules/oldschool/`. The chip's rules are in fm1-dock's
[docs/RULES.md](https://github.com/holyymelon/fm1-dock/blob/main/docs/RULES.md).

GPL-3.0-only, like fm1-dock, which it builds against.
