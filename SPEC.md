# oldschoolsequencer: the plan

**Goal:** an FM-1 firmware that sequences, first its own voice and later outboard synths, with everything synced to one clock. It's built as an fm1-dock module in C and tested in the emulator on an Android phone, then on the FM-1. DIY hardware (Teensy, soldering) is parked.

## Decisions

| Decision | Choice |
| --- | --- |
| Platform | An fm1-dock module (C), in its own repo, built on GitHub Actions against holyymelon/fm1-dock |
| Testing | The emulator on the Android phone first, the FM-1 second; a host test (a WAV) on every push |
| Order | Voice → sequencer → outboard MIDI |
| Voice | Mono subtractive, after the classic one-oscillator monosynths: saw, pulse/PWM, sub, noise, 24 dB low-pass, one ADSR, LFO |
| Numbers | Floats (one instruction each with the module's flags); no double; controls updated every 16 frames |
| Priority under load | Sequencer and clock always beat audio |
| Pattern storage | Fixed-size step struct, fixed pattern count (sizes below) |

## Milestones

1. **Voice** ✔ (the first commit): oscillators, mixer, filter, ADSR, LFO, glide, five pages of four knobs.
2. **Voice check on hardware:** play it in the emulator and on the FM-1, read the render load, and tune the ranges by ear.
3. **Sequencer core:** 4 tracks, each with its own length (polymeter), per-step probability, scale quantize, and its own internal clock and tempo. Stepped by counting samples in `render()`, so timing is sample-exact.
4. **Rhythm:** ratchets, microtiming, Euclidean fills.
5. **Generative:** mutation and drift, step conditions (every Nth, fill, first loop), randomize per parameter.
6. **Modulation:** per-step parameter locks, LFOs per track.
7. **Outboard MIDI:** each track gets an output target (internal voice or a MIDI channel), plus clock out and start/stop over USB.
8. **More voice:** a 4-pole ladder, polyphony or paraphony, within the measured CPU budget.

## Step data (from milestone 3)

| Field | Type | Meaning |
| --- | --- | --- |
| note | u8 | MIDI note 0–127 |
| velocity | u8 | 0 = rest |
| probability | u8 | 0–100 % |
| gate | u8 | length in 1/16 of a step |
| ratchet | u8 | 1–4 repeats |
| microtiming | s8 | ± offset in ticks |
| lock | u8 | index into the track's parameter-lock table, 0 = none |
| flags | u8 | tie, accent, mute, condition bits |

4 tracks × 64 steps × 8 bytes = 2 KiB per pattern, so 16 patterns = 32 KiB of the module's 272 KiB of RAM. Patterns are saved in the module's flash banks (9 × 8 KiB).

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
- [ ] Which FM-1 buttons the sequencer takes over (`HB_F_PANEL` gives a module all keys and buttons)
- [ ] An identity of its own for the standalone package before sharing it
- [ ] Texture Lab TRS MIDI: Type A or B?
- [ ] Does the Model 15 have a MIDI THRU?
- [ ] Shared sequencer code with the nostalgia-box firmware, or separate?
