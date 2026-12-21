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

#ifdef OSS_PROF
volatile uint32_t prof_c[P_N];                          /* (this block's: render, the voices, the job fill them in) */
static uint32_t pw[P_N + 1u], pa[P_N + 1u], pa_n, p_last;   /* (the worst block since the last log, and the sums; [P_N] its total) */
#endif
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
#ifdef OSS_PROF
        for (b = 0; b < P_N; b++) prof_c[b] = 0;
#endif
        for (b = 0; b < n; b += BLK) {
            uint32_t m = n - b < BLK ? n - b : BLK, s;
#ifdef OSS_PROF
            uint32_t ps = H->ticks();
#endif
            for (s = 0; s < m; s += SLICE) {            /* (the sequencer: every 16 samples; RECESS: four to a voices' block, */
                link_at(t0 + (uint32_t)((float)(b + s) * tps));   /*  its notes each where it falls in it) */
                seq_time(t0 + (uint32_t)((float)(b + s) * tps));
                voice_at(s);
                seq_advance(m - s < SLICE ? m - s : SLICE);
            }
#ifdef OSS_PROF
            prof_c[P_SEQ] += H->ticks() - ps;
#endif
            FAR(voice_block)(out + 2u * b, m);         /* (the modulators: on the second core, beside the voices) */
        }
    }
    t1 = H->ticks();
    voice_load((t1 - t0) * 100u / (bt ? bt : 1u));
#ifdef OSS_PROF
    {
        uint32_t i, tot = (t1 - t0) * 1000u / (bt ? bt : 1u);   /* (tenths of a percent of the block) */
        if (tot > pw[P_N]) { for (i = 0; i < P_N; i++) pw[i] = i == P_FXC || i == P_ON1 ? prof_c[i] : prof_c[i] * 1000u / (bt ? bt : 1u); pw[P_N] = tot; }
        for (i = 0; i < P_N; i++) if (i != P_FXC && i != P_ON1) pa[i] += prof_c[i] * 1000u / (bt ? bt : 1u);
        pa[P_N] += tot; pa[P_ON1] += prof_c[P_ON1]; pa_n++;
    }
#endif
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
                                           {0, A_CUTOFF, A_RES, A_AA, A_AR}, {0, CP_SWEEP, CP_VIB, CP_FADE, CP_RELEASE},
                                           {0, WC_FOLD, WC_FM, A_AA, A_AR}, {0, A_CUTOFF, A_RES, A_AA, A_AR},
                                           {0, OR_TONE, OR_OVER, A_AA, A_AR}};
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

#ifdef OSS_STRESS
static void stress_set(void);
static void ui(uint32_t ev, int32_t arg) { if (ev == (HB_EV_BTN_DOWN | HB_BTN_REC)) { stress_set(); return; } if (ev != (HB_EV_BTN_UP | HB_BTN_REC)) ui_event(ev, arg); }
#else
static void ui(uint32_t ev, int32_t arg) { ui_event(ev, arg); }
#endif
#ifdef OSS_PROF
static char *pcat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *pnum(char *d, uint32_t v)                  /* (tenths: 123 as 12.3) */
{
    char t[12];
    uint32_t k = 0;
    if (v >= 10000u) v = 9999u;
    t[k++] = (char)('0' + v % 10u); v /= 10u; t[k++] = '.';
    do { t[k++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (k) *d++ = t[--k];
    *d = 0;
    return d;
}
static void prof_line(const char *what, const uint32_t *p, uint32_t div)
{
    static const char *const NM[P_N] = {" seq ", " voices ", " fx ", "", " job ", " mods ", " wait ", " mix ", ""};
    char b[160], *d = pcat(b, what);
    uint32_t i;
    d = pnum(d, p[P_N] / div);
    for (i = 0; i < P_N; i++) if (*NM[i]) { d = pcat(d, NM[i]); d = pnum(d, p[i] / div); }
    if (div == 1u) { d = pcat(d, p[P_FXC] == 1u ? " (fx on core 1)" : " (fx here)"); d = pcat(d, p[P_ON1] ? ", core 1 on" : ", core 1 off"); }
    H->log(b);
}
static void prof_poll(void)                             /* (main loop) every 4 s: the worst block since, and the average */
{
    uint32_t i, n = pa_n;
    if (H->ms() - p_last < 4000u || !n) return;
    p_last = H->ms();
    prof_line("prof worst % ", pw, 1u);
    prof_line("prof avg %   ", pa, n);
    for (i = 0; i <= P_N; i++) pw[i] = pa[i] = 0;
    pa_n = 0;
}
#else
static void prof_poll(void) {}
#endif
#ifdef OSS_STRESS
static void stress_set(void)                            /* (the stress build: REC makes every track's every slot a module,
                                                         *  the heaviest, all eight playing) */
{
    static const uint8_t RH[2] = {R_BLOCKS, R_LIFE}, PI[2] = {P_VOICE, P_CHORDS}, FX[4] = {F_HARMONY, F_RATCHET, F_ECHO, F_WEIGHTS};
    uint32_t t, k, i;
    seq_demo();
    set.ntracks = 8u;
    for (t = 0; t < NTRACK; t++) {
        track_t *tr = &tracks[t];
        tr->mute = 0;
        if (tr->dest == DEST_OFF) tr->dest = DEST_VOICE;
        if (t >= 4u) for (k = 0; k < 16u; k++) { tr->note[k] = (uint8_t)(48u + 12u * (t % 2u) + (k * 5u) % 12u); tr->vel[k] = 100u; tr->gate[k] = 4u; }
        while (slot_add(t, KIND_RH) >= 0) {}
        while (slot_add(t, KIND_PI) >= 0) {}
        while (slot_add(t, KIND_FX) >= 0) {}
        for (i = 1; i < NRH; i++) slot_type(t, KIND_RH, i, RH[(i - 1u) % 2u]);
        for (i = 1; i < NPI; i++) slot_type(t, KIND_PI, i, PI[(i - 1u) % 2u]);
        for (i = 0; i < NFX; i++) slot_type(t, KIND_FX, i, FX[i % 4u]);
        slot_set(&tr->rh[1], KIND_RH, 1, 100);          /* (BLOCKS: SKILL 100, every piece placed the best way) */
        slot_set(&tr->rh[1], KIND_RH, 0, 3);            /* (8 rows a bar) */
        slot_set(&tr->pi[2], KIND_PI, 2, 4);            /* (CHORDS: TONES ALL) */
        slot_set(&tr->fx[2], KIND_FX, 1, 6);            /* (ECHO: 6 repeats) */
    }
    seq_preview();
    if (!running) seq_play_now();
    H->log("stress: every slot a module, eight tracks");
}
#endif
#ifdef RECESS
static void draw(uint32_t full) { midi_flush(); pat_poll(); scene_poll(); gen_poll(); ui_draw(full); prof_poll(); }
#else
static void draw(uint32_t full) { midi_flush(); scene_poll(); gen_poll(); ui_draw(full); prof_poll(); }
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

HB_DESC = {HB_ABI, OSS_NAME, init, release, note, cc, render, ui, draw, 0, 0, HB_F_SCREEN | HB_F_PANEL | HB_F_MIDI_RT | HB_F_SELHOME, midi};
