/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL: a sequencer of stacked modules that change each other, with its own monophonic voice, for fm1-dock.
 *
 *   oss_voice.c   the voice: saw, pulse/PWM, sub, noise, 24 dB low-pass, one ADSR, an LFO
 *   oss_seq.c     the sequencer: tracks of stacked rhythm, pitch and FX modules, the clock, saving
 *   oss_mod.c     modulation: 8 modulators, 64 routes to any knob
 *   oss_ui.c      the screens and the panel: all of the screen (HB_F_SCREEN) and all keys and buttons (HB_F_PANEL)
 *   oss.c         this: the module's calls, MIDI in
 *
 * render() runs in the audio interrupt, everything else in the main loop (oss.h says what they share). */
#include "oss.h"

const hb_host_t *H;

static void render(int32_t *out, uint32_t n)
{
    uint32_t b;
    for (b = 0; b < n; b += BLK) {
        uint32_t m = n - b < BLK ? n - b : BLK;
        seq_advance(m);
        mod_block(m);
        voice_block(out + 2u * b, m);
    }
}

static void note(uint32_t ch, uint32_t key, uint32_t vel) { (void)ch; ui_key(key, vel); }

static void cc(uint32_t ch, uint32_t num, uint32_t val)
{
    uint32_t i;
    (void)ch;
    cc_val[num & 127u] = (uint8_t)(val > 127u ? 127u : val);   /* for MIDI CC modulators */
    switch (num) {                                      /* what fm1-dock's KNOBS CC sends */
    case 74u: i = P_CUTOFF; break;
    case 71u: i = P_RES; break;
    case 73u: i = P_ATTACK; break;
    case 72u: i = P_RELEASE; break;
    case 120u:
    case 123u: voice_keys_off(); return;
    default: return;
    }
    P[i] = (uint8_t)(val > 127u ? 127u : val);
}

static void midi(uint32_t st, uint32_t d1, uint32_t d2)    /* every message from USB, BLE and the TRS jack */
{
    if (st >= 0xF8u) { seq_midi_rt(st); return; }       /* clock, start, continue, stop */
    switch (st & 0xF0u) {
    case 0x90u: note(st & 15u, d1, d2); break;
    case 0x80u: note(st & 15u, d1, 0); break;
    case 0xB0u: cc(st & 15u, d1, d2); break;
    default: break;
    }
}

static void ui(uint32_t ev, int32_t arg) { ui_event(ev, arg); }
static void draw(uint32_t full) { ui_draw(full); }

/* the voice's sound, as it was left: the module's settings record */
#define SAVE_MAGIC 0x4F53u
static struct { uint16_t magic, n; uint8_t p[NP]; } rec;

static int init(const hb_host_t *h)
{
    uint32_t i;
    if (h->abi < 2u) return 1;
    H = h;
    for (i = 0; i < NP; i++) P[i] = DEF[i];
    if (H->load(&rec, sizeof rec) == 0 && rec.magic == SAVE_MAGIC && rec.n == NP)
        for (i = 0; i < NP; i++) P[i] = rec.p[i] > 127u ? 127u : rec.p[i];
    voice_keys_off();
    seq_init();
    ui_init();
    H->log("oldschool: ready");
    return 0;
}

static void release(void)
{
    uint32_t i;
    seq_stop();
    voice_keys_off();
    rec.magic = SAVE_MAGIC;
    rec.n = NP;
    for (i = 0; i < NP; i++) rec.p[i] = P[i];
    H->save(&rec, sizeof rec);
}

HB_DESC = {HB_ABI, "OLDSCHOOL", init, release, note, cc, render, ui, draw, 0, 0, HB_F_SCREEN | HB_F_PANEL, midi};
