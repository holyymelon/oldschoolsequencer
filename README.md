# oldschool, built from 68c39de

Every screen in fm1-emu's emulator, the sequencer playing the default set:

![every page](screens.png)

The render load (the share of the audio time the module takes; fm1-dock stops it past 100 %):

```
active module 1; render: last 29511 ticks (21.2 %), worst 49908 (35.8 %), 0 overruns, 1670 blocks
strikes: none
```

The same, the set made heavy (chords, harmony, echoes on voices of their own, BURST, ENERGY full):

```
active module 1; render: last 27874 ticks (20.0 %), worst 49604 (35.6 %), 0 overruns, 3669 blocks
strikes: none
```

Where the time goes (the profiling build: each 4 s, the worst block's parts and the average, in %;
voices: this core's, job: the second core's, mods: the modulators, wait: for the second core):

```
== the default set
4000 prof worst % 36.4 seq 3.8 voices 21.8 fx 12.3 job 23.2 mods 4.1 wait 2.8 mix 4.1 (fx here), core 1 on
4000 prof avg %   20.9 seq 0.3 voices 12.0 fx 10.4 job 12.9 mods 3.5 wait 2.2 mix 3.3
8000 prof worst % 32.3 seq 0.3 voices 20.0 fx 12.9 job 21.4 mods 3.8 wait 4.1 mix 4.1 (fx here), core 1 on
8000 prof avg %   23.2 seq 0.3 voices 14.8 fx 12.9 job 15.5 mods 3.5 wait 1.9 mix 3.3
active module 1; render: last 29702 ticks (21.3 %), worst 50838 (36.5 %), 0 overruns, 1670 blocks
strikes: none
== the heavy set
4000 prof worst % 12.4 seq 0.1 voices 1.2 fx 0.4 job 1.6 mods 5.1 wait 6.2 mix 3.2 (fx here), core 1 on
4000 prof avg %   10.9 seq 0.1 voices 1.1 fx 0.3 job 1.9 mods 3.6 wait 4.1 mix 3.1
8000 prof worst % 12.0 seq 0.1 voices 1.2 fx 0.3 job 1.6 mods 4.6 wait 5.8 mix 3.1 (fx here), core 1 on
8000 prof avg %   11.0 seq 0.1 voices 1.1 fx 0.3 job 1.5 mods 3.7 wait 4.9 mix 3.1
12000 prof worst % 12.3 seq 0.1 voices 1.2 fx 0.3 job 1.6 mods 4.7 wait 6.0 mix 3.4 (fx here), core 1 on
12000 prof avg %   11.0 seq 0.1 voices 1.1 fx 0.3 job 1.5 mods 3.7 wait 4.9 mix 3.1
16000 prof worst % 36.3 seq 3.8 voices 21.9 fx 12.1 job 23.4 mods 3.9 wait 2.6 mix 4.1 (fx here), core 1 on
16000 prof avg %   18.1 seq 0.2 voices 8.1 fx 5.9 job 8.7 mods 3.6 wait 4.0 mix 3.2
20000 prof worst % 34.4 seq 2.6 voices 20.1 fx 12.8 job 21.0 mods 3.8 wait 4.5 mix 3.7 (fx here), core 1 on
20000 prof avg %   27.1 seq 0.3 voices 16.8 fx 12.8 job 17.5 mods 3.6 wait 3.2 mix 3.3
active module 1; render: last 28065 ticks (20.1 %), worst 50612 (36.3 %), 0 overruns, 3669 blocks
strikes: none
== the stress set: every slot a module (BLOCKS, LIFE, VOICE, CHORDS ALL, HARMONY, RATCHET, ECHO 6, WEIGHTS)
2188 stress: every slot a module, eight tracks
4001 prof worst % 155.2 seq 101.3 voices 44.4 fx 12.0 job 45.8 mods 3.9 wait 1.8 mix 4.5 (fx here), core 1 on
4001 prof avg %   32.1 seq 1.0 voices 21.7 fx 7.9 job 23.0 mods 3.6 wait 2.3 mix 3.7
8001 prof worst % 144.6 seq 87.3 voices 47.5 fx 15.6 job 49.3 mods 3.6 wait 1.2 mix 4.5 (fx here), core 1 on
8001 prof avg %   53.3 seq 2.1 voices 42.1 fx 15.7 job 43.7 mods 3.7 wait 1.0 mix 4.3
12003 prof worst % 118.0 seq 56.9 voices 49.7 fx 15.4 job 52.0 mods 3.7 wait 1.1 mix 5.2 (fx here), core 1 on
12003 prof avg %   53.7 seq 2.0 voices 42.3 fx 15.7 job 43.9 mods 3.8 wait 1.2 mix 4.3
active module 1; render: last 70000 ticks (50.3 %), worst 216323 (155.3 %), 11 overruns, 2709 blocks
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

bigscreen.dock: fm1-dock's BIG SCREEN add-on, the FM-1's screen on a computer over USB. Add it as you add
a module, plug the FM-1 into the computer, open https://joakimeriksson.github.io/fm1-dock/bigscreen.html in
Chrome or Edge, allow MIDI with SysEx, pick the FM-1 and press Connect.

## The room each takes

```
module OLDSCHOOL  build/modules/oldschool.dock: code 451920 B, data 184 B, bss 270192 B, ram_text 14832 B, 6348 relocs
app      build/oldschool.bin  578272 B of 581564, 1 modules
module RECESS     build/modules/recess.dock: code 409364 B, data 184 B, bss 228616 B, ram_text 15636 B, 6624 relocs
app      build/recess.bin  537536 B of 581564, 1 modules
```
