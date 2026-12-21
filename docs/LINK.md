# LINK: two FM-1s as one, over Bluetooth

OLDSCHOOL and RECESS can keep time with each other over Bluetooth MIDI, with no cable and no computer between them.
One FM-1 **leads** (its tempo, HEARTBEAT, PLAY and STOP); the other **follows**. PLAY or STOP on either starts or
stops both, from the top. Timing only for now: patterns, fills and the song stay each one's own.

## Setting it up

1. Install the firmware on both FM-1s (`oldschool.fwsc`, `recess.fwsc` from the branch `builds`). Both need fm1-dock from
   `holyymelon/fm1-dock` (these builds have it).
2. Add the **BLUETOOTH** add-on to both: `bluetooth.dock` from the branch `builds`, added as you add a module (fm1-dock's
   page, or `tools/dock.py deploy bluetooth.dock`). The add-on from fm1-dock's own page works too, but it times
   messages less precisely (below).
3. On both: hold SEL + HOME for 1.5 s (fm1-dock's list), past the modules to OPTIONS, the last line **BLUETOOTH**: SEL
   opens its page; turn it **ON**.
4. On one of them, on that page: below ON, the devices it hears. SEL on the other (`FM1-DOCK xxxx`). From then on it
   connects to it by itself (LAST) whenever both are on.
5. Back in the firmware, on each: GLO, again, again: **GLO > LINK**. KNOB 1 to **LEAD** on one, **FOLLOW** on the
   other. Within about 2 s the follower shows **LOCKED**.
6. MIDI CH (fm1-dock's OPTIONS) must stay ALL on the follower: the link talks on channel 16.

GLO > LINK shows how they are doing: the other side, LOCKED or not, the radio's delay, and on the follower, while
playing, how far off its last pair of 16ths was and the drift it learnt between the two crystals. **NUDGE** moves
the follower up to 20 ms earlier or later, by ear.

## How it keeps time

Bluetooth sends at connection events, every 11.25 ms, so a message waits anywhere from nothing to 11 ms. Plain MIDI
clock over it would wobble. So LINK does not follow clock pulses:

- **A shared clock.** Each FM-1 sends a time message about 12 times a second with its own clock reading. Each keeps
  the least of (when it came in, minus when it was sent) over 2 s: a message that hardly waited. Each says its least
  back. Together the two give the radio's delay and the offset between the two clocks, as NTP does.
- **Arrival times from the radio's interrupt.** The BLUETOOTH add-on from `holyymelon/fm1-dock` notes when each
  message came, in the Bluetooth interrupt, which runs even while the sound is being made (fm1-dock's
  `midi_in_at`, `midi_when`). fm1-dock's own add-on hands messages over only between renders; with one FM-1
  busy (90 % of each block) and the other not, that put the follower 1 to 2 ms off in the tests.
- **Scheduled, not sent.** PLAY on the leader starts both 80 ms later: the leader says when, in its clock; the
  follower starts at that moment in its own.
- **Each pair of 16ths checked.** The leader says when each pair began. The follower makes up half of any
  difference over the next pair (steps at most 2 % shorter or longer) and learns a little of it, so the crystals'
  drift is soon made up for and little is left to correct. 30 ms off (after a long gap) it jumps.
- **Gaps.** No message for 1.5 s: **FREE**, playing on at the learnt speed. When the other is heard again, it locks
  and eases back over a few pairs.

On the wire: pitch bends on channel 16 (a 14-bit word each), then CC 102. A computer on USB sees them too.

## What the tests show

The host test (`tests/host_render.c`, `link_test`) runs OLDSCHOOL against a simulated second FM-1: its clock offset
by billions of ticks and up to 80 ppm fast or slow, every message held to the next connection event, and each side
busy for part of each block. The follower's pairs against the leader's, from 4 s after PLAY:

| case | worst |
|---|---|
| the same clocks | 0.2 ms |
| 80 ppm apart | 0.3 ms |
| 111 BPM (its clock pulses would beat with the radio's) | 0.3 ms |
| both busy, 85 % of each block | 0.4 ms |
| one busy (90 %), the other not (25 %) | 0.3 ms |
| the same with fm1-dock's own BLUETOOTH add-on | 2.1 ms |
| 3 s with nothing getting through, then back | under 1 ms before and after |

Each FM-1 also starts its notes on 64-sample boundaries (1.5 ms) of its own, so two hits meant to be together can
differ by up to about a millisecond whatever LINK does.

## Testing it on the two FM-1s

The emulator has no radio, so the real numbers come from you:

1. Set both up as above, the same plain kick on every quarter on each (OLDSCHOOL: a short, clicky sound).
2. Record both outputs, one to each side of a stereo recording.
3. Start from the leader, let it play 10 minutes, start once from the follower too.
4. Zoom in on a few kicks at the start, after 5 minutes and at the end: the gap between left and right is LINK's
   error (plus the 1.5 ms of note boundaries). Send me the file or the numbers, with what GLO > LINK showed.

Also worth a try: a hand over one FM-1, the other across the room, a phone streaming nearby. NUDGE is there if one
always sounds a little late.

## Decided while building

| Choice |
|---|
| Either firmware can lead or follow (GLO > LINK); LINK and NUDGE belong to the unit, kept with the saved set (RECESS: each of its 3) |
| PLAY or STOP on the follower asks the leader, which starts or stops both; with no leader heard, it plays alone |
| The follower takes the leader's TEMPO and HEARTBEAT (its own knobs say so when turned); SWING stays each one's |
| START 80 ms after PLAY on the leader, so even a message that waited for the radio arrives in time |
| FOLLOW turns the follower's USB clock off (CLOCK: INTERNAL) |
| The link talks on channel 16 (pitch bends and CC 102); MIDI CH on the follower stays ALL |
| fm1-dock from holyymelon/fm1-dock, brought up to date with joakimeriksson/fm1-dock (its central role: an FM-1 connects to another), with `midi_when` and the BLUETOOTH add-on's `midi_in_at` added |
