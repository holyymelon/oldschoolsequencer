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
    rcs.throw_to = 0; rcs.order = 0;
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

#ifdef RECESS
/* RESLICE (PERFORM, held): the mix of the last 2 s, kept at 22 kHz in 8 bits; held, the last bar's 16ths (or as many
 * as were kept) play re-ordered by GLO > RESLICE's ORDER: SHUFFLE, BACKWARDS, STEPS (each twice), DICE (any, each
 * time); let go: the mix again, the keeping on. In and out over 3 ms. */
#define RSLEN 44100u
static int8_t rsb[RSLEN];
static uint32_t rs_w, rs_held, rs_base, rs_len, rs_n, rs_k, rs_p, rs_half;
static uint8_t rs_ord[32];
static float rs_acc, rs_g, rs_last;

static void rs_start(void)
{
    uint32_t i, n;
    rs_len = 22050u * 15u / (set.tempo ? set.tempo : 120u);   /* a 16th at the tempo, at 22 kHz */
    if (rs_len < 64u) rs_len = 64u;
    n = RSLEN / rs_len;
    rs_n = n < 16u ? n : 16u;
    rs_base = (rs_w + RSLEN - rs_n * rs_len) % RSLEN;
    for (i = 0; i < rs_n; i++) rs_ord[i] = (uint8_t)i;
    switch (rcs.order % 4u) {
    case 0: for (i = rs_n - 1u; i > 0u; i--) { uint32_t j = rnd() % (i + 1u); uint8_t x = rs_ord[i]; rs_ord[i] = rs_ord[j]; rs_ord[j] = x; } break;
    case 1: for (i = 0; i < rs_n; i++) rs_ord[i] = (uint8_t)(rs_n - 1u - i); break;
    case 2: for (i = 0; i < rs_n && 2u * i + 1u < 32u; i++) rs_ord[2u * i] = rs_ord[2u * i + 1u] = (uint8_t)i; rs_n = rs_n * 2u > 32u ? 32u : rs_n * 2u; break;
    default: break;
    }
    rs_k = 0; rs_p = 0;
}

void reslice_block(float *l, float *r, uint32_t n)
{
    uint32_t i, want = perf >> PF_RESLICE & 1u;
    if (want && !rs_held) rs_start();
    rs_held = want;
    if (!want && rs_g < 0.001f) {                       /* (keeping only: the quick way) */
        for (i = 0; i < n; i++) {
            rs_acc += 0.5f * (l[i] + r[i]);
            if ((rs_half ^= 1u) == 0u) {
                float a = rs_acc * 0.5f * 127.0f;
                rsb[rs_w] = (int8_t)(a > 127.0f ? 127 : a < -127.0f ? -127 : (int32_t)a);
                if (++rs_w >= RSLEN) rs_w = 0;
                rs_acc = 0.0f;
            }
        }
        return;
    }
    for (i = 0; i < n; i++) {
        float m = 0.5f * (l[i] + r[i]), y;
        rs_g += ((want ? 1.0f : 0.0f) - rs_g) * 0.008f;
        if (!want && rs_g < 0.001f) {                   /* keeping: 2 of the mix's samples to one, 8 bits */
            rs_acc += m;
            if ((rs_half ^= 1u) == 0u) {
                float a = rs_acc * 0.5f * 127.0f;
                rsb[rs_w] = (int8_t)(a > 127.0f ? 127 : a < -127.0f ? -127 : (int32_t)a);
                if (++rs_w >= RSLEN) rs_w = 0;
                rs_acc = 0.0f;
            }
            continue;
        }
        if (rs_held || rs_g >= 0.001f) {                /* playing the slices (and the last of them as it fades) */
            uint32_t sl = rs_ord[rs_k % (rs_n ? rs_n : 1u)];
            y = (float)rsb[(rs_base + sl * rs_len + rs_p / 2u) % RSLEN] * (1.0f / 127.0f);
            if (++rs_p >= 2u * rs_len) { rs_p = 0; rs_k++; if ((rcs.order % 4u) == 3u) rs_ord[rs_k % (rs_n ? rs_n : 1u)] = (uint8_t)(rnd() % (rs_n ? rs_n : 1u)); }
            rs_last += (y - rs_last) * 0.5f;            /* (the 8 bits, a little smoothed) */
            l[i] += (rs_last - l[i]) * rs_g;
            r[i] += (rs_last - r[i]) * rs_g;
        }
    }
}
#endif
