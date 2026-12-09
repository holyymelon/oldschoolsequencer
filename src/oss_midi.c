/* SPDX-License-Identifier: GPL-3.0-only */
/* MIDI out: where OUTPUT sends a track's notes besides (or instead of) its voice.
 *
 *   a track      its notes on its channel (GLO > MIDI; track 1 on channel 1, and so on), as they play: velocity, an
 *                accent at 127, its gate as the note's length, a slide tied over (the next note on before this one off)
 *   LANES        OLDSCHOOL: each lane's notes on the LANES track's channel. RECESS: each lane its General MIDI drum
 *                (LANE_GM: kick 36, snare 38 ...) on the drums' channel (10)
 *   the clock    on its own clock, with CLOCK OUT: 24 a quarter, START with PLAY, STOP with stop (following USB, none)
 *
 * render() sends through fm1-dock's midi_out, on the block the note falls in (over USB and Bluetooth MIDI as the
 * render ends). A dock without it gets them from the main loop instead: a queue, emptied as the screen is drawn (up
 * to a frame late). The keys, played, go out from the main loop as they're pressed; a note that came in as MIDI does
 * not go out again (a computer playing the keys back would hear it twice). */
#include "oss.h"
#include "oss_eng.h"

const char *const DEST_NAME[DEST_N] = {"OFF", "VOICE", "MIDI", "BOTH"};
struct oss_midi midi_cfg;

void midi_defaults(void)
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++) midi_cfg.ch[t] = (uint8_t)t;
    midi_cfg.drums = 9u;                                /* (channel 10: General MIDI's drums) */
#ifdef RECESS
    midi_cfg.ch[1] = 1u;                                /* (RECESS: its BASS lanes', channel 2: one track, ch[1] free) */
#endif
    midi_cfg.clock_out = 1u;                            /* (LINK and NUDGE stay: the unit's, not the set's) */
}

uint32_t midi_ch(uint32_t t)
{
    t %= NSEQ;
#ifdef RECESS
    if (t >= NTRACK && IS_NOTES(lanes[t - NTRACK].snd[D_DRUM])) return midi_cfg.ch[1] & 15u;   /* (BASS, VOX: their notes) */
#endif
#ifndef RECESS
    if (t >= NTRACK) return kit_track() < NTRACK ? midi_cfg.ch[kit_track()] & 15u : 0u;   /* (LANES: its notes, on the LANES
                                                         * track's channel; no drums) */
#else
    if (t >= NTRACK || t == kit_track()) return midi_cfg.drums & 15u;
#endif
    return midi_cfg.ch[t] & 15u;
}

uint32_t out_of(uint32_t t)
{
    uint32_t k;
    t %= NSEQ;
    if (t < NTRACK) return tracks[t].dest & 3u;
    k = kit_track();
    return k < NTRACK ? lanes[t - NTRACK].dest & tracks[k].dest & 3u : 0;
}

/* ---- out, from render: straight to the dock, or queued for the main loop ---- */
#define NQ 256u
static volatile uint32_t q[NQ], q_in, q_out;            /* (render puts, the main loop takes: one each) */

static void out(uint32_t st, uint32_t d1, uint32_t d2)
{
    if (HB_HOST_HAS(H, midi_out)) { H->midi_out(st, d1, d2); return; }
    if (q_in - q_out >= ((st & 0xF0u) == 0x90u ? NQ - 32u : NQ)) return;   /* (nearly full: a note on is dropped, never its off) */
    q[q_in % NQ] = st | (d1 & 0x7Fu) << 8 | (d2 & 0x7Fu) << 16;
    q_in = q_in + 1u;
}

void midi_flush(void)
{
    while (q_out != q_in) {
        uint32_t m = q[q_out % NQ];
        H->midi_send(m & 0xFFu, m >> 8 & 0x7Fu, m >> 16 & 0x7Fu);
        q_out = q_out + 1u;
    }
}

/* ---- the notes on: each its off, in samples (render) ---- */
#define NOFF 48u
typedef struct { uint8_t ch, note, t, pad; int32_t left; uint32_t born; } held_t;
static held_t offs[NOFF];
static uint32_t noff, blk;

static void off_at(uint32_t i)
{
    out(0x80u | offs[i].ch, offs[i].note, 0);
    offs[i] = offs[--noff];
}

void midi_t_off(uint32_t t)                             /* (render) every note of t still on: off now (a HOLD lane let go) */
{
    uint32_t i;
    for (i = 0; i < noff;) { if (offs[i].t == (uint8_t)t) { off_at(i); continue; } i++; }
}

void midi_note(uint32_t t, uint32_t pitch, uint32_t vel, int32_t gate, uint32_t flags)
{
    uint32_t ch = midi_ch(t), note = t % NSEQ >= NTRACK ? LANE_GM[(t % NSEQ - NTRACK) % NLANE] : pitch, i;
#ifndef RECESS
    if (t % NSEQ >= NTRACK && LANE_SYNTH(t % NSEQ - NTRACK)) note = pitch;
#endif
#ifdef RECESS
    if (t % NSEQ >= NTRACK && IS_BASS(lanes[(t % NSEQ - NTRACK) % NLANE].snd[D_DRUM])) note = pitch >= BASS_DOWN ? pitch - BASS_DOWN : 0u;
    if (t % NSEQ >= NTRACK && lanes[(t % NSEQ - NTRACK) % NLANE].snd[D_DRUM] == DR_MVOX) note = pitch;
#endif
    if (note > 127u) return;
    vel = flags & N_ACCENT ? 127u : vel < 1u ? 1u : vel > 127u ? 127u : vel;
    for (i = 0; i < noff;) {                            /* the same note still on: off first, then on again */
        if (offs[i].ch == ch && offs[i].note == note) { off_at(i); continue; }
        i++;
    }
    out(0x90u | ch, note, vel);
    if (flags & N_SLIDE)                                /* a slide: the track's note before it ends now, under it */
        for (i = 0; i < noff;) {
            if (offs[i].t == (uint8_t)t && offs[i].born != blk) { off_at(i); continue; }
            i++;
        }
    if (noff >= NOFF) {                                 /* (all held: the one nearest its end goes now) */
        uint32_t m = 0;
        for (i = 1; i < noff; i++) if (offs[i].left < offs[m].left) m = i;
        off_at(m);
    }
    offs[noff].ch = (uint8_t)ch; offs[noff].note = (uint8_t)note; offs[noff].t = (uint8_t)t;
    offs[noff].left = gate > 1 ? gate : 1; offs[noff].born = blk;
    noff++;
}

void midi_block(uint32_t n)
{
    uint32_t i;
    blk++;
    for (i = 0; i < noff;) {
        offs[i].left -= (int32_t)n;
        if (offs[i].left <= 0) { off_at(i); continue; }
        i++;
    }
}

void midi_all_off(void) { while (noff) off_at(noff - 1u); }

void midi_cc(uint32_t ch, uint32_t cc, uint32_t v) { out(0xB0u | (ch & 15u), cc & 127u, v > 127u ? 127u : v); }   /* (render: CC OUT) */

void midi_rt(uint32_t st) { out(st, 0, 0); }

/* ---- the keys (main loop) ---- */
static uint8_t live_on[128];                            /* a note a key sent: its channel + 1 (0: none) */

void midi_release(void)                                 /* (render has stopped, or is about to) */
{
    uint32_t i;
    midi_flush();
    for (i = 0; i < noff; i++) H->midi_send(0x80u | offs[i].ch, offs[i].note, 0);
    noff = 0;
    if (running && !set.clock && midi_cfg.clock_out) H->midi_send(0xFCu, 0, 0);
    for (i = 0; i < 128u; i++) if (live_on[i]) { H->midi_send(0x80u | (live_on[i] - 1u), i, 0); live_on[i] = 0; }
}

void midi_live(uint32_t t, uint32_t key, uint32_t vel)
{
    uint32_t note = t % NSEQ >= NTRACK ? LANE_GM[(t % NSEQ - NTRACK) % NLANE] : key, ch;
#ifndef RECESS
    if (t % NSEQ >= NTRACK && LANE_SYNTH(t % NSEQ - NTRACK)) note = key;
#endif
#ifdef RECESS
    if (t % NSEQ >= NTRACK && IS_BASS(lanes[(t % NSEQ - NTRACK) % NLANE].snd[D_DRUM])) note = key >= BASS_DOWN ? key - BASS_DOWN : 0u;
    if (t % NSEQ >= NTRACK && lanes[(t % NSEQ - NTRACK) % NLANE].snd[D_DRUM] == DR_MVOX) note = key;
#endif
    if (note > 127u) return;
    if (live_on[note]) { H->midi_send(0x80u | (live_on[note] - 1u), note, 0); live_on[note] = 0; }
    if (!vel) return;
    ch = midi_ch(t);
    H->midi_send(0x90u | ch, note, vel > 127u ? 127u : vel);
    live_on[note] = (uint8_t)(ch + 1u);
}
