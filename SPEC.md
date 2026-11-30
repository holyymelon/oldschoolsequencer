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

| Group | Modules |
| --- | --- |
| Source | STEPS, EUCLID, TURING, RANDOM, LANE IN, MERGE; later GRIDS, MARKOV, LIFE, CARTESIAN |
| Shape | CHANCE, COND (A:B, FILL, PRE, NEI, 1ST), MUTATE (with FREEZE and UNDO), RATCHET, ECHO, ARP, PLOCK, HUMANIZE, DIRECTION |
| Pitch | QUANT (scale lock), ACCUM, TRANSPOSE, VOICING |
| Modulators | LFO, RANDOM, ENV, LANE (another lane's notes as a value) |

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
2. **Engine** ✔ (to try on the FM-1): the pool, lanes, the note pipe, STEPS, clock (internal + USB, swing), the lanes screen with all four views in SETTINGS, the panel takeover and controls screen, saving. Brought forward from 3 and 4: EUCLID, CHANCE, QUANTIZE, TRANSPOSE.
3. **Generators:** EUCLID, TURING, RANDOM; MUTATE (FREEZE, UNDO), CHANCE, QUANT.
4. **Shapers:** COND, PLOCK, RATCHET, ACCUM, TRANSPOSE, ECHO, ARP, DIRECTION, HUMANIZE; LANE IN, MERGE.
5. **Modulation:** the route list, LFO / RANDOM / ENV / LANE sources.
6. **The lab:** GRIDS, MARKOV, LIFE, CARTESIAN.
7. **Outboard MIDI:** each lane to a MIDI channel over USB, clock out.
8. **More voice:** a 4-pole ladder, polyphony or paraphony, within the measured CPU budget.

The screen style: [docs/mockups/screen-sizes.png](docs/mockups/screen-sizes.png) (the dense one, 3, was chosen).

## What fm1-dock allows (read from its code)

| | |
| --- | --- |
| MIDI clock **in over USB** | ✔ reaches a module's `midi()`: clock, start, stop, continue |
| MIDI clock **in over TRS** | ✘ the host drops realtime messages from the jack (`din_get` in `dock.c`); fixing that means changing the host |
| MIDI **out** | over USB and Bluetooth (`midi_send`, main loop only), **not** the TRS jack |
| Audio budget | `render()`: 5.8 ms per 256 frames; aim to stay under half. fm1-dock stops a module that renders slower than real time |
| Second core | available (`c1_run`) if the voice ever needs it |

So outboard sequencing (milestone 7) goes FM-1 **USB** → a USB host (phone or laptop) → CME U6MIDI Pro → CME Thru5 → synths. Making the FM-1 its own master over TRS would need fm1-dock host changes, or later a hardware USB host.

## The rig (for milestone 7)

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
