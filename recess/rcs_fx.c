/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's drum bus (docs/RECESS.md), on the lanes' sum before the delay, reverb and chorus come back:
 *   COMPRESS  how far loud hits are pressed down (its threshold falls and its ratio rises together), and made up
 *   DRIVE     a soft clip after it
 *   ATTACK    how quickly it catches a hit (0: at once, its click flattened; up: the click through)
 *   MIX       the bus against the dry sum (parallel compression below 100)
 * PUMP (oss_voice.c) and its settings live here too: rcs, kept with the set. */
#include "oss_eng.h"

#ifdef RECESS
rcs_set_t rcs;

void rcs_defaults(void)
{
    uint32_t i;
    rcs.comp = 0; rcs.drive = 0; rcs.attack = 30; rcs.mix = 100;
    rcs.psrc = 0; rcs.pdepth = 0; rcs.prel = 40;
    rcs.throw_to = 0; rcs.spare0 = 0;
    rcs.mdecay = 0; rcs.mtone = 0; rcs.mspace = 0; rcs.mcrush = 0;
    for (i = 0; i < sizeof rcs.spare; i++) rcs.spare[i] = 0;
    GEN_DEN = 50; GEN_WILD = 20;
}

static float env, att_c, rel_c = 1.0f / (0.12f * 44100.0f);
static uint8_t att_was = 0xFFu;

static float clip(float x) { return x > 3.0f ? 1.0f : x < -3.0f ? -1.0f : x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }

void bus_block(float *l, float *r, uint32_t n)
{
    uint32_t i;
    float cm = (float)(rcs.comp > 100u ? 100u : rcs.comp) * 0.01f, dr = (float)(rcs.drive > 100u ? 100u : rcs.drive) * 0.01f;
    float mx = (float)(rcs.mix > 100u ? 100u : rcs.mix) * 0.01f, thr, slope, mk, dg;
    if ((cm <= 0.0f && dr <= 0.0f) || mx <= 0.0f) { env = 0.0f; return; }
    if (rcs.attack != att_was) {                        /* ATTACK: 0.05 ms to 30 ms */
        float ms = 0.05f + (float)rcs.attack * (float)rcs.attack * 0.003f;
        att_was = rcs.attack;
        att_c = 1.0f / (ms * 44.1f + 1.0f);
    }
    thr = 1.0f - cm * 0.85f;                            /* (from full scale to -16 dB) */
    slope = 1.0f - 1.0f / (1.0f + cm * 7.0f);           /* (ratio 1 to 8) */
    mk = 1.0f + cm * 1.2f;
    dg = 1.0f + dr * 5.0f;
    for (i = 0; i < n; i++) {
        float a = l[i] < 0.0f ? -l[i] : l[i], b = r[i] < 0.0f ? -r[i] : r[i], x = a > b ? a : b, g = 1.0f, wl, wr;
        env += (x - env) * (x > env ? att_c : rel_c);
        if (cm > 0.0f && env > thr) g = 1.0f - slope * (env - thr) / env;
        wl = l[i] * g * mk; wr = r[i] * g * mk;
        if (dr > 0.0f) { wl = clip(wl * dg) / (1.0f + dr); wr = clip(wr * dg) / (1.0f + dr); }
        l[i] += (wl - l[i]) * mx;
        r[i] += (wr - r[i]) * mx;
    }
    if (!(env < 100.0f && env > -100.0f)) env = 0.0f;
}
#endif

