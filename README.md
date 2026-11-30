# oldschoolsequencer

A sequencer firmware for the M-VAVE FM-1, built as a module for [fm1-dock](https://github.com/holyymelon/fm1-dock).
It starts with its own monophonic subtractive voice. A step sequencer comes next, and then sequencing outboard synths over MIDI.

The plan, step by step: [SPEC.md](SPEC.md).

**The latest build in the emulator** (every page; updated on every push):

![every page of the latest build](https://raw.githubusercontent.com/holyymelon/oldschoolsequencer/builds/screens.png)

Render load and sound: [the branch builds](https://github.com/holyymelon/oldschoolsequencer/tree/builds).

## What plays now: the OLDSCHOOL voice

| | |
| --- | --- |
| Oscillators | saw, pulse with PWM, a sub square (−1 or −2 octaves), noise, all into a mixer |
| Filter | 24 dB low-pass (two zero-delay state-variable stages, the second resonant), with envelope, key and LFO amounts |
| Envelope | one ADSR for filter and amp; the amp can follow the gate instead (VCA = GATE) |
| LFO | triangle, to pulse width and cutoff |
| Playing | mono, last note wins; a note played while another is held glides there without retriggering |

The screen is all OLDSCHOOL's, in the style of a groovebox's small OLED: its own 5 × 7 pixel font (`tools/gen_font.py`), the four knobs as rings with their values, and a picture of what the page shapes (the waveform, the pulse and its PWM range, the filter's response, the envelope, the LFO). The palette is four lines in `src/oss.c`.

**SELECT** turns the page, and **KNOB1..4** set the page's four values:

| Page | KNOB1 | KNOB2 | KNOB3 | KNOB4 |
| --- | --- | --- | --- | --- |
| OSC | SAW | PULSE | SUB | NOISE |
| PULSE | WIDTH | PWM | SUB OCT | LEVEL |
| FILTER | CUTOFF | RESO | ENV AMT | KEY TRK |
| ENV | ATTACK | DECAY | SUSTAIN | RELEASE |
| MOD | LFO RATE | LFO>VCF | GLIDE | VCA |

MIDI CC 74, 71, 73 and 72 set cutoff, resonance, attack and release, the same CCs that fm1-dock's KNOBS CC option sends. CC 123 turns all notes off. The sound is saved when you switch to another module.

## Try it

Every push to `main` builds on GitHub Actions (**Actions → build**):

- `oldschool.fwsc`: a standalone firmware with only this module, for the emulator on the phone (or an FM-1).
  Standalone builds have no Bluetooth MIDI.
- `oldschool.dock`: the module, to add to an installed fm1-dock next to the other synths
  (drop it on fm1-dock's console page, or run `tools/dock.py deploy`).
- `host-test.wav`: the module played on a Linux computer, as a quick check of the sound.
- `screens.png`, `screen-start.png`, `emu-audio.wav`, `emu-log.txt`: the firmware run in fm1-emu's emulator:
  every page, a phrase on the keys, and the render load (`tools/screens.py`).

You'll find them on the run's page (the artifact **oldschool**) and on the branch **builds**.

## Work on it

```sh
tests/run_host.sh ../fm1-dock      # the module on your computer: build/host/oldschool.wav, in seconds
python3 tools/gen_tables.py        # after changing a table's range: writes src/oss_tables.h
```

The host test builds the module with flags that refuse `double` (the FM-1 has no double-precision FPU). It then plays a phrase, a glide and a filter sweep, turns every knob to both ends, and fails on a NaN, a voice that never goes silent, or clipping.

`src/` is exactly what goes into fm1-dock's `modules/oldschool/`. The chip's rules are in fm1-dock's
[docs/RULES.md](https://github.com/holyymelon/fm1-dock/blob/main/docs/RULES.md).

GPL-3.0-only, like fm1-dock, which it builds against.
