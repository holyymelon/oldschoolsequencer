# oldschool, built from 2b923bd

Every screen in fm1-emu's emulator, the sequencer playing the default set:

![every page](screens.png)

The render load (the share of the audio time the module takes; fm1-dock stops it past 100 %):

```
active module 1; render: last 29635 ticks (21.3 %), worst 49561 (35.6 %), 0 overruns, 1670 blocks
strikes: none
```

The same, the set made heavy (chords, harmony, echoes on voices of their own, BURST, ENERGY full):

```
active module 1; render: last 28001 ticks (20.1 %), worst 49430 (35.5 %), 0 overruns, 3669 blocks
strikes: none
```

Where the time goes (the profiling build: each 4 s, the worst block's parts and the average, in %;
voices: this core's, job: the second core's, mods: the modulators, wait: for the second core):

```
== the default set
4000 prof worst % 36.3 seq 3.8 voices 22.0 fx 12.3 job 23.4 mods 3.9 wait 2.4 mix 4.1 (fx here), core 1 on
4000 prof avg %   21.0 seq 0.3 voices 11.9 fx 10.4 job 12.9 mods 3.7 wait 2.1 mix 3.3
8000 prof worst % 32.2 seq 0.3 voices 19.0 fx 12.9 job 20.3 mods 4.3 wait 4.7 mix 4.0 (fx here), core 1 on
8000 prof avg %   23.2 seq 0.3 voices 14.8 fx 12.9 job 15.4 mods 3.7 wait 1.8 mix 3.3
active module 1; render: last 29827 ticks (21.4 %), worst 50633 (36.3 %), 0 overruns, 1670 blocks
strikes: none
== the heavy set
4000 prof worst % 12.5 seq 0.1 voices 1.1 fx 0.3 job 1.6 mods 4.9 wait 6.0 mix 3.5 (fx here), core 1 on
4000 prof avg %   10.9 seq 0.1 voices 1.1 fx 0.3 job 1.9 mods 3.6 wait 4.1 mix 3.1
8000 prof worst % 12.0 seq 0.1 voices 1.1 fx 0.3 job 1.5 mods 4.6 wait 5.9 mix 3.1 (fx here), core 1 on
8000 prof avg %   11.0 seq 0.1 voices 1.1 fx 0.3 job 1.5 mods 3.7 wait 4.8 mix 3.1
12017 prof worst % 11.9 seq 0.1 voices 1.1 fx 0.3 job 1.5 mods 4.4 wait 5.7 mix 3.2 (fx here), core 1 on
12017 prof avg %   11.0 seq 0.1 voices 1.1 fx 0.3 job 1.5 mods 3.7 wait 4.8 mix 3.1
16019 prof worst % 35.6 seq 3.9 voices 21.6 fx 12.1 job 23.0 mods 3.9 wait 2.2 mix 4.1 (fx here), core 1 on
16019 prof avg %   18.1 seq 0.2 voices 8.2 fx 5.9 job 8.7 mods 3.8 wait 4.0 mix 3.2
20019 prof worst % 34.6 seq 2.6 voices 19.9 fx 12.8 job 20.8 mods 4.2 wait 4.7 mix 3.6 (fx here), core 1 on
20019 prof avg %   27.1 seq 0.3 voices 16.7 fx 12.8 job 17.4 mods 3.8 wait 3.2 mix 3.3
active module 1; render: last 28253 ticks (20.3 %), worst 49710 (35.7 %), 0 overruns, 3669 blocks
strikes: none
== the stress set: every slot a module (BLOCKS, LIFE, VOICE, CHORDS ALL, HARMONY, RATCHET, ECHO 6, WEIGHTS)
2211 stress: every slot a module, eight tracks
4001 prof worst % 154.7 seq 101.7 voices 43.5 fx 11.8 job 45.1 mods 3.7 wait 1.9 mix 4.6 (fx here), core 1 on
4001 prof avg %   31.7 seq 1.0 voices 21.2 fx 7.8 job 22.6 mods 3.6 wait 2.2 mix 3.7
8001 prof worst % 144.8 seq 87.8 voices 45.3 fx 15.8 job 47.3 mods 3.8 wait 2.7 mix 4.8 (fx here), core 1 on
8001 prof avg %   52.9 seq 2.1 voices 41.7 fx 15.7 job 43.3 mods 3.8 wait 1.0 mix 4.3
12004 prof worst % 118.0 seq 57.2 voices 48.5 fx 15.6 job 50.9 mods 3.7 wait 1.9 mix 5.2 (fx here), core 1 on
12004 prof avg %   53.3 seq 2.1 voices 41.9 fx 15.7 job 43.5 mods 3.7 wait 1.2 mix 4.3
active module 1; render: last 68320 ticks (49.0 %), worst 215637 (154.8 %), 11 overruns, 2710 blocks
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
module OLDSCHOOL  build/modules/oldschool.dock: code 474508 B, data 224 B, bss 263156 B, ram_text 15916 B, 6806 relocs
app      build/oldschool.bin  576640 B of 581564, 1 modules
module RECESS     build/modules/recess.dock: code 410388 B, data 184 B, bss 228792 B, ram_text 15636 B, 6711 relocs
app      build/recess.bin  512192 B of 581564, 1 modules
```
