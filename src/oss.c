/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL: a sequencer of stacked modules that change each other, a voice for each of its tracks, for fm1-dock.
 *
 *   oss_voice.c   the voices, one per track: saw, pulse, sub, noise, 24 dB low-pass, one ADSR, an LFO
 *   oss_seq.c     the sequencer: tracks of stacked rhythm, pitch and FX modules, the clock, saving
 *   oss_mod.c     modulation: 8 modulators, 64 routes to any knob
 *   oss_midi.c    MIDI out: the notes OUTPUT sends there, the drums as General MIDI, the clock
 *   oss_ui.c      the screens and the panel: all of the screen (HB_F_SCREEN) and all keys and buttons (HB_F_PANEL)
 *   oss.c         this: the module's calls, MIDI in
 *
 * render() runs in the audio interrupt, everything else in the main loop (oss.h says what they share). */
#include "oss.h"

const hb_host_t *H;

/* Time, from the 24 MHz counter: a render that starts with the interrupt idle before it started on its block (the grid);
 * one that starts right after the last one ended was late, and if the blocks of sound that came due meanwhile are more
 * than this one, the others were lost (the host's interrupt was still busy with the one before): the sequencer passes
 * over them, so the clock keeps its time. The render's own time, against its block's, is the load. */
static uint32_t r_start, r_end, r_grid, r_on;
static float r_per;                                     /* a block's time in ticks, as measured (the audio's own clock) */

static void render(int32_t *out, uint32_t n)
{
    uint32_t b, t0 = H->ticks(), t1, lost = 0, bt = (uint32_t)((float)n * (24000000.0f / 44100.0f));
    if (r_per < (float)bt * 0.9f || r_per > (float)bt * 1.1f) r_per = (float)bt;
    if (r_on && t0 - r_end < bt / 10u) {                /* right after the last: count the blocks that came due */
        uint32_t a = (uint32_t)((float)(r_start - r_grid) / r_per), c = (uint32_t)((float)(t0 - r_grid) / r_per);
        lost = c > a + 1u ? c - a - 1u : 0u;
        if (lost > 8u) lost = 8u;
    } else {                                            /* the interrupt was idle: this one is on its block */
        if (r_on && r_start == r_grid && t0 - r_start > bt / 2u && t0 - r_start < bt * 3u / 2u)
            r_per += ((float)(t0 - r_start) - r_per) * 0.01f;   /* (two on their blocks, one after the other: a block's time) */
        r_grid = t0;
    }
    {
        float tps = r_per / (float)(n ? n : 1u);        /* (ticks a sample: the audio's own clock) */
        link_block(t0, tps);                            /* LINK: the other FM-1's clock, its anchors */
        for (b = 0; b < lost * n; b += SLICE) {         /* (the lost blocks: time, no sound) */
            link_at(t0 - (uint32_t)((float)(lost * n - b) * tps));
            seq_time(t0 - (uint32_t)((float)(lost * n - b) * tps));
            voice_at(0);
            seq_advance(SLICE); mod_block(SLICE);
        }
        for (b = 0; b < n; b += BLK) {
            uint32_t m = n - b < BLK ? n - b : BLK, s;
            for (s = 0; s < m; s += SLICE) {            /* (the sequencer: every 16 samples; RECESS: four to a voices' block, */
                link_at(t0 + (uint32_t)((float)(b + s) * tps));   /*  its notes each where it falls in it) */
                seq_time(t0 + (uint32_t)((float)(b + s) * tps));
                voice_at(s);
                seq_advance(m - s < SLICE ? m - s : SLICE);
            }
            FAR(voice_block)(out + 2u * b, m);         /* (the modulators: on the second core, beside the voices) */
        }
    }
    t1 = H->ticks();
    voice_load((t1 - t0) * 100u / (bt ? bt : 1u));
    r_start = t0; r_end = t1; r_on = 1u;
}

static void note(uint32_t ch, uint32_t key, uint32_t vel) { (void)ch; ui_note(key, vel); }

static void cc(uint32_t ch, uint32_t num, uint32_t val)
{
    uint32_t i;
    (void)ch;
    cc_val[num & 127u] = (uint8_t)(val > 127u ? 127u : val);   /* for MIDI CC modulators */
    switch (num) {                                      /* what fm1-dock's KNOBS CC sends: the chosen track's voice */
    case 74u: i = 1u; break;                            /* (as the engine has them, below) */
    case 71u: i = 2u; break;
    case 73u: i = 3u; break;
    case 72u: i = 4u; break;
    case 120u: voice_hush(); return;                     /* ALL SOUND OFF: the tails too */
    case 123u: voice_keys_off(); return;
    default: return;
    }
    {
        static const uint8_t TO[E_N][5] = {{0, A_CUTOFF, A_RES, A_AA, A_AR}, {0, F_BRIGHT, F_FEEDBACK, F_AA, F_AR},
                                           {0, D_TONE, D_SNAP, D_PUNCH, D_DECAY}, {0, A_CUTOFF, A_RES, A_AA, A_AR},
                                           {0, R_BRIGHT, R_DAMP, A_AA, A_AR}, {0, TX_TONE, TX_RES, A_AA, A_AR},
                                           {0, A_CUTOFF, A_RES, A_AA, A_AR}, {0, CP_SWEEP, CP_VIB, CP_FADE, CP_RELEASE}};
                                                         /* (CHIP: no filter. Its row missing, a CC set its ENGINE) */
        uint8_t *snd = TR(ui_edit())->snd;               /* (the drum machine: the lane chosen) */
        snd[TO[snd[S_ENGINE] < E_N ? snd[S_ENGINE] : 0u][i]] = (uint8_t)(val > 127u ? 127u : val);
    }
}

static void midi(uint32_t st, uint32_t d1, uint32_t d2)    /* every message from USB, BLE and the TRS jack: the main */
{                                                       /*  loop's; clock and transport, just before a render (HB_F_MIDI_RT) */
    if (st >= 0xF8u) { seq_midi_rt(st); return; }       /* clock, start, continue, stop */
    if (link_midi(st, d1, d2)) return;                  /* (LINK's own, on channel 16) */
    switch (st & 0xF0u) {
    case 0x90u: if (!listen_midi(st & 15u, d1, d2)) note(st & 15u, d1, d2); break;   /* (a LISTEN's channel: its chord) */
    case 0x80u: if (!listen_midi(st & 15u, d1, 0)) note(st & 15u, d1, 0); break;
    case 0xB0u: cc(st & 15u, d1, d2); break;
    default: break;
    }
}

static void ui(uint32_t ev, int32_t arg) { ui_event(ev, arg); }
#ifdef RECESS
static void draw(uint32_t full) { midi_flush(); pat_poll(); scene_poll(); gen_poll(); ui_draw(full); }
#else
static void draw(uint32_t full) { midi_flush(); scene_poll(); gen_poll(); ui_draw(full); }
#endif

static int init(const hb_host_t *h)
{
    if (h->abi < 2u) return 1;
    H = h;
    voice_init();
    sound_init();
    voice_keys_off();
    seq_init();                                         /* the saved set (its sounds too), or the first one */
    ui_init();
    H->log(OSS_NAME ": ready");
    return 0;
}

static void release(void)
{
    seq_stop_now();
    voice_keys_off();
    midi_release();                                     /* (MIDI out: nothing left on) */
}

HB_DESC = {HB_ABI, OSS_NAME, init, release, note, cc, render, ui, draw, 0, 0, HB_F_SCREEN | HB_F_PANEL | HB_F_MIDI_RT, midi};
