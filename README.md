# oldschool, built from 2980b68

Every screen in fm1-emu's emulator, the sequencer playing the default set:

![every page](screens.png)

The render load (the share of the audio time the module takes; fm1-dock stops it past 100 %):

```
active module 1; render: last 29969 ticks (21.5 %), worst 50892 (36.5 %), 0 overruns, 1670 blocks
strikes: none
```

The same, the set made heavy (chords, harmony, echoes on voices of their own, BURST, ENERGY full):

```
active module 1; render: last 28264 ticks (20.3 %), worst 50597 (36.3 %), 0 overruns, 3669 blocks
strikes: none
```

Where the time goes (the profiling build: each 4 s, the worst block's parts and the average, in %;
voices: this core's, job: the second core's, mods: the modulators, wait: for the second core):

```
== the default set
4000 prof worst % 36.7 seq 3.8 voices 22.4 fx 12.8 job 24.1 mods 3.7 wait 2.7 mix 4.0 (fx here), core 1 on
4000 prof avg %   20.9 seq 0.3 voices 12.4 fx 10.8 job 13.4 mods 3.5 wait 1.9 mix 3.0
8000 prof worst % 32.2 seq 0.3 voices 20.0 fx 13.5 job 21.4 mods 3.6 wait 4.0 mix 4.0 (fx here), core 1 on
8000 prof avg %   23.2 seq 0.3 voices 15.4 fx 13.4 job 16.1 mods 3.5 wait 1.5 mix 3.1
active module 1; render: last 30236 ticks (21.7 %), worst 51274 (36.8 %), 0 overruns, 1670 blocks
strikes: none
== the heavy set
4000 prof worst % 11.7 seq 0.1 voices 1.3 fx 0.5 job 1.7 mods 4.5 wait 5.7 mix 2.9 (fx here), core 1 on
4000 prof avg %   10.7 seq 0.1 voices 1.3 fx 0.4 job 2.0 mods 3.6 wait 4.1 mix 2.8
8000 prof worst % 12.0 seq 0.1 voices 1.4 fx 0.6 job 1.8 mods 4.7 wait 5.9 mix 2.8 (fx here), core 1 on
8000 prof avg %   10.9 seq 0.1 voices 1.3 fx 0.4 job 1.7 mods 3.7 wait 4.9 mix 2.8
12000 prof worst % 12.0 seq 0.1 voices 1.4 fx 0.5 job 1.7 mods 4.8 wait 5.9 mix 2.8 (fx here), core 1 on
12000 prof avg %   10.9 seq 0.1 voices 1.2 fx 0.4 job 1.6 mods 3.6 wait 4.8 mix 2.8
16001 prof worst % 36.3 seq 3.7 voices 22.0 fx 12.5 job 23.5 mods 3.5 wait 2.9 mix 3.8 (fx here), core 1 on
16001 prof avg %   18.0 seq 0.2 voices 8.5 fx 6.2 job 9.0 mods 3.6 wait 3.8 mix 2.9
20001 prof worst % 34.8 seq 2.6 voices 21.1 fx 13.3 job 22.2 mods 3.7 wait 4.0 mix 3.4 (fx here), core 1 on
20001 prof avg %   27.1 seq 0.3 voices 17.3 fx 13.3 job 18.1 mods 3.5 wait 2.8 mix 3.1
active module 1; render: last 28532 ticks (20.5 %), worst 50707 (36.4 %), 0 overruns, 3669 blocks
strikes: none
== the stress set: every slot a module (BLOCKS, LIFE, VOICE, CHORDS ALL, HARMONY, RATCHET, ECHO 6, WEIGHTS)
2187 stress: every slot a module, eight tracks
4001 prof worst % 153.9 seq 100.9 voices 42.9 fx 12.8 job 44.7 mods 3.9 wait 2.8 mix 4.2 (fx here), core 1 on
4001 prof avg %   32.1 seq 1.0 voices 21.9 fx 8.2 job 23.4 mods 3.6 wait 2.1 mix 3.5
8001 prof worst % 145.3 seq 87.0 voices 47.9 fx 16.3 job 50.0 mods 3.7 wait 1.7 mix 4.4 (fx here), core 1 on
8001 prof avg %   53.4 seq 2.1 voices 42.5 fx 16.1 job 44.3 mods 3.8 wait 0.8 mix 4.2
12010 prof worst % 118.0 seq 56.6 voices 49.5 fx 16.2 job 51.9 mods 3.7 wait 1.8 mix 5.1 (fx here), core 1 on
12010 prof avg %   53.9 seq 2.0 voices 42.8 fx 16.1 job 44.7 mods 3.8 wait 0.9 mix 4.2
active module 1; render: last 91306 ticks (65.5 %), worst 214441 (153.9 %), 11 overruns, 2710 blocks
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
module OLDSCHOOL  build/modules/oldschool.dock: code 401848 B, data 176 B, bss 274596 B, ram_text 16116 B, 5566 relocs
app      build/oldschool.bin  526400 B of 581564, 1 modules
module RECESS     build/modules/recess.dock: code 397332 B, data 180 B, bss 273916 B, ram_text 15768 B, 6292 relocs
app      build/recess.bin  524352 B of 581564, 1 modules
```
