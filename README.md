# oldschool, built from ac923aa

Every screen in fm1-emu's emulator, the sequencer playing the default set:

![every page](screens.png)

The render load (the share of the audio time the module takes; fm1-dock stops it past 100 %):

```
active module 1; render: last 33752 ticks (24.2 %), worst 49297 (35.4 %), 0 overruns, 1670 blocks
strikes: none
```

The same, the set made heavy (chords, harmony, echoes on voices of their own, BURST, ENERGY full):

```
active module 1; render: last 72769 ticks (52.2 %), worst 97939 (70.3 %), 0 overruns, 3669 blocks
strikes: none
```

Sound: emu-audio.wav (the emulator), host-test.wav (the host test).

Firmware: oldschool.fwsc (standalone), oldschool.dock (the module for fm1-dock).

## RECESS

![RECESS, after power-on](recess-start.png)

Firmware: recess.fwsc (standalone), recess.dock (the module). The plan: docs/RECESS.md on main.

recess-drums.wav: every drum RECESS has, from the host test (two loud hits and two soft each).

bluetooth.dock: fm1-dock's BLUETOOTH add-on from holyymelon/fm1-dock, which stamps each message as it comes
in (LINK: docs/LINK.md on main). Add it to both FM-1s as you add a module.

## The room each takes

```
module OLDSCHOOL  build/modules/oldschool.dock: code 359888 B, data 176 B, bss 277316 B, ram_text 16044 B, 3163 relocs
app      build/oldschool.bin  474640 B of 581564, 1 modules
module RECESS     build/modules/recess.dock: code 372100 B, data 176 B, bss 276668 B, ram_text 15784 B, 4132 relocs
app      build/recess.bin  490432 B of 581564, 1 modules
```
