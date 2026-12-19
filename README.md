# oldschool, built from e590782

Every screen in fm1-emu's emulator, the sequencer playing the default set:

![every page](screens.png)

The render load (the share of the audio time the module takes; fm1-dock stops it past 100 %):

```
active module 1; render: last 29612 ticks (21.3 %), worst 50176 (36.0 %), 0 overruns, 1670 blocks
strikes: none
```

The same, the set made heavy (chords, harmony, echoes on voices of their own, BURST, ENERGY full):

```
active module 1; render: last 27975 ticks (20.1 %), worst 49810 (35.8 %), 0 overruns, 3669 blocks
strikes: none
```

Where the time goes (the profiling build: each 4 s, the worst block's parts and the average, in %;
voices: this core's, job: the second core's, mods: the modulators, wait: for the second core):

```
(no profile)
```

Sound: emu-audio.wav (the emulator), host-test.wav (the host test).

Firmware: oldschool.fwsc (standalone), oldschool.dock (the module for fm1-dock).

## RECESS

![RECESS, after power-on](recess-start.png)

Firmware: recess.fwsc (standalone), recess.dock (the module). The plan: docs/RECESS.md on main.

recess-drums.wav: every drum RECESS has, from the host test (two loud hits and two soft each).

bluetooth.dock: fm1-dock's BLUETOOTH add-on from holyymelon/fm1-dock, which stamps each message as it comes
in (LINK: docs/LINK.md on main). Add it to both FM-1s as you add a module.

bigscreen.dock: fm1-dock's BIG SCREEN add-on, the FM-1's screen on a computer over USB. Add it as you add
a module, plug the FM-1 into the computer, open https://joakimeriksson.github.io/fm1-dock/bigscreen.html in
Chrome or Edge, allow MIDI with SysEx, pick the FM-1 and press Connect.

## The room each takes

```
module OLDSCHOOL  build/modules/oldschool.dock: code 453984 B, data 200 B, bss 270196 B, ram_text 14832 B, 6380 relocs
app      build/oldschool.bin  580352 B of 581564, 1 modules
module RECESS     build/modules/recess.dock: code 409092 B, data 184 B, bss 228616 B, ram_text 15636 B, 6624 relocs
app      build/recess.bin  537264 B of 581564, 1 modules
```
