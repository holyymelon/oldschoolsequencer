/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's shared effects. Every track sends to them (ENV > SENDS); GLO > EFFECTS sets them.
 *   DELAY   an echo at the tempo, left and right taking turns (WIDTH), its TONE inside the loop.
 *           Run at 22 kHz, its 16-bit lines kept at 11 kHz (each pair averaged): 0.74 s a side, the echoes
 *           a little darker each time round; a longer time folds to half.
 *   REVERB  eight delay lines feeding each other through a Householder matrix, damped (TONE), slowly moving
 *           (MOTION) so it doesn't ring like metal; four allpasses blur what comes in. 22 kHz, 16-bit lines.
 *           DECAY all the way: FOREVER, what's in it stays and nothing new gets in.
 *   SHIMMER the reverb's tail, pitched up (an octave, a fifth, a twelfth; or down) and fed back into it, so each
 *           pass climbs again: the glowing tail. Two crossfading read heads in a 16-bit line, 46 ms, at 22 kHz.
 *   CHORUS  two moving taps of one line, left and right; FEEDBACK makes it a flanger. Full rate.
 *   GRAINS  the last 0.56 s of what the tracks send it (22 kHz, 16-bit), played as short overlapping pieces: each
 *           its own place in it (SCATTER), pitch, way (BACKWARDS) and side; FREEZE: nothing new written.
 * WASH sends the delay into the reverb (GRAINS: its own WASH). Silent for a second (in and out): it stops costing
 * anything; so does each of the delay, the reverb and the chorus on its own (nothing sent to it, its tail gone).
 *   STUTTER PERFORM's held STUTTER, REVERSE, HALF: the whole mix kept 0.65 s (22 kHz, mono); held, a slice of it,
 *           in time (GLO > STUTTER: 1/4 to 1/32, or SHRINK), round and round, backwards, or at half speed. */
#include "oss_eng.h"

uint8_t fxs[X_N];
static const uint8_t FX_DEF[X_N] = {70, 60, 80, 20,   7, 40, 50, 80,   70, 45, 60, 40,   30, 50, 40, 50,   0, 0, 60,
                                    70, 45, 50, 30,   3, 0, 0, 30,   0};
static const uint8_t FX_HI[X_N] = {100, 100, 100, 100,   11, 100, 100, 100,   100, 100, 100, 100,   100, 100, 100, 100,   100, 3, 100,
                                   100, 100, 100, 100,   8, 100, 1, 100,   4};
static const char *const FX_NAME[X_N] = {"DELAY", "REVERB", "CHORUS", "WASH",   "TIME", "FEEDBACK", "TONE", "WIDTH",
                                         "SIZE", "DECAY", "TONE", "MOTION",   "RATE", "DEPTH", "TIME", "FEEDBACK",
                                         "AMOUNT", "INTERVAL", "TONE",   "LEVEL", "SIZE", "DENSITY", "SCATTER",
                                         "PITCH", "BACKWARDS", "FREEZE", "WASH",   "SLICE"};
static const char *const GPITCH_NAME[9] = {"2 OCTAVES DOWN", "OCTAVE DOWN", "FIFTH DOWN", "AS IT IS", "FIFTH UP", "OCTAVE UP",
                                           "2 OCTAVES UP", "OCTAVES", "FIFTHS"};
static const char *const SLICE_NAME[5] = {"1/4", "1/8", "1/16", "1/32", "SHRINK"};
static const char *const SINT_NAME[4] = {"OCTAVE", "FIFTH", "TWELFTH", "OCTAVE DOWN"};
static const float SINT_RATIO[4] = {2.0f, 1.5f, 3.0f, 0.5f};
static const char *const TIME_NAME[12] = {"1/32", "1/24", "1/16", "1/12", "3/32", "1/8", "1/6", "3/16", "1/4", "1/3", "3/8", "1/2"};
static const uint8_t TIME_32[12][2] = {{1, 1}, {4, 3}, {2, 1}, {8, 3}, {3, 1}, {4, 1}, {16, 3}, {6, 1}, {8, 1}, {32, 3}, {12, 1}, {16, 1}};   /* in 32nds: a/b */

void fx_defaults(void) { uint32_t i; for (i = 0; i < X_N; i++) fxs[i] = FX_DEF[i]; }
const char *fx_name(uint32_t i) { return i < X_N ? FX_NAME[i] : ""; }
uint32_t fx_hi(uint32_t i) { return i < X_N ? FX_HI[i] : 0u; }

static float ex2(float x)                               /* 2^x, near enough (for times and rates) */
{
    float f, p;
    int32_t i;
    if (x < -30.0f) return 0.0f;
    if (x > 30.0f) x = 30.0f;
    i = (int32_t)(x + 64.0f) - 64;
    f = x - (float)i;
    p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    while (i > 0) { p *= 2.0f; i--; }
    while (i < 0) { p *= 0.5f; i++; }
    return p;
}
float fx_decay_s(uint32_t v) { return 0.3f * ex2((float)v * 0.062f); }      /* 0.3 s .. 22 s; 100: FOREVER */
static float rate_hz(uint32_t v) { return 0.05f * ex2((float)v * 0.07f); }  /* 0.05 .. 6.5 Hz */
static float chorus_ms(uint32_t v) { return 0.5f + (float)v * 0.2f; }      /* 0.5 .. 20.5 ms */
static float grain_ms(uint32_t v) { return 10.0f * ex2((float)v * 0.053f); }  /* 10 .. 394 ms */

static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *putn(char *p, uint32_t v) { char t[12]; uint32_t k = 0; do { t[k++] = (char)('0' + v % 10u); v /= 10u; } while (v); while (k) *p++ = t[--k]; *p = 0; return p; }
static char *put1(char *p, float v)                     /* one decimal below 10, none above */
{
    uint32_t t = (uint32_t)(v * 10.0f + 0.5f);
    if (t >= 100u) return putn(p, (t + 5u) / 10u);
    p = putn(p, t / 10u); *p++ = '.'; return putn(p, t % 10u);
}
const char *fx_value(uint32_t i, uint32_t v, char *b)
{
    char *p = b;
    *p = 0;
    switch (i) {
    case X_DTIME: put(p, TIME_NAME[v < 12u ? v : 11u]); break;
    case X_DTONE: case X_CFEED:
        if (v == 50u) put(p, "0");
        else { *p++ = v > 50u ? '+' : '-'; putn(p, v > 50u ? v - 50u : 50u - v); }
        break;
    case X_RDECAY: if (v >= 100u) put(p, "FOREVER"); else put(put1(p, fx_decay_s(v)), "S"); break;
    case X_CRATE: {
        float hz = rate_hz(v);
        uint32_t c = (uint32_t)(hz * 100.0f + 0.5f);
        if (c < 100u) { p = put(p, "0."); *p++ = (char)('0' + c / 10u); *p++ = (char)('0' + c % 10u); *p = 0; }
        else p = put1(p, hz);
        put(p, "HZ");
        break;
    }
    case X_CTIME: put(put1(p, chorus_ms(v)), "MS"); break;
    case X_SINT: put(p, SINT_NAME[v & 3u]); break;
    case X_GSIZE: put(putn(p, (uint32_t)(grain_ms(v) + 0.5f)), "MS"); break;
    case X_GPITCH: put(p, GPITCH_NAME[v < 9u ? v : 3u]); break;
    case X_GFREEZE: put(p, v ? "ON" : "OFF"); break;
    case X_SLICE: put(p, SLICE_NAME[v < 5u ? v : 0u]); break;
    case X_STONE: if (v == 50u) put(p, "0"); else { *p++ = v > 50u ? '+' : '-'; putn(p, v > 50u ? v - 50u : 50u - v); } break;
    default: put(putn(p, v), "%"); break;
    }
    return b;
}

static inline __attribute__((always_inline)) float sat(float x)                               /* a ceiling at 1: untouched below 0.75, bending softly above */
{
    float a = x < 0.0f ? -x : x;
    if (a <= 0.75f) return x;
    a -= 0.75f;
    a = 0.75f + 0.25f * a / (0.25f + a);
    return x < 0.0f ? -a : a;
}
static inline __attribute__((always_inline)) int16_t q16(float x) { x = x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x; return (int16_t)(x * 32767.0f); }   /* (toward 0: tails end) */
static inline __attribute__((always_inline)) float psin(float ph)                             /* a sine from a parabola, ph in cycles */
{
    float x;
    ph -= (float)(int32_t)ph;
    x = ph * 2.0f - 1.0f;                               /* -1..1 */
    return -4.0f * x * (1.0f - (x < 0.0f ? -x : x));
}
#define HALF 22050.0f

/* ---- the delay ---- */
#define DLEN 8192u                                      /* (kept at a quarter of the rate: 0.74 s, in half the room) */
static int16_t dbuf[2][DLEN];
static uint32_t dw, dodd;                               /* where it writes; the half of a pair it's on */
static float dacc[2];                                   /* (a pair's first half, to average with its second) */
static float dcur = 4000.0f, dtgt = 4000.0f, dlp[2], dhp[2], dg, dwid, dlpc, dhpc;

float fx_delay_time(void) { return dtgt / HALF; }       /* (seconds, as it plays: a long one folded) */

static void delay_setup(void)                           /* once a block: the time from the tempo, the tone */
{
    uint32_t k = fxs[X_DTIME] < 12u ? fxs[X_DTIME] : 11u;
    float t = seq_sixteenth() * 0.5f * (float)TIME_32[k][0] / (float)TIME_32[k][1] * 0.5f, tone = ((float)fxs[X_DTONE] - 50.0f) * 0.02f;
    while (t > (float)(2u * DLEN - 8u)) t *= 0.5f;      /* (too long for the line: half) */
    dtgt = t < 8.0f ? 8.0f : t;
    dg = (float)fxs[X_DFEED] * 0.01f;
    dwid = (float)fxs[X_DWIDTH] * 0.01f;
    dlpc = tone < 0.0f ? 6.2832f * 6000.0f * ex2(tone * 4.0f) / HALF : 1.0f;
    dhpc = 6.2832f * (tone > 0.0f ? 40.0f * ex2(tone * 5.5f) : 30.0f) / HALF;
    if (dlpc > 1.0f) dlpc = 1.0f;
}
static inline __attribute__((always_inline)) void delay_step(float x, float *ol, float *or_)
{
    float rp, fr, a[2], fb[2], w[2];
    uint32_t i0, i1, c;
    dcur += (dtgt - dcur) * 0.0008f;                    /* a new time: glides there, like tape */
    rp = ((float)(2u * dw + dodd) - dcur - 0.5f) * 0.5f;   /* (the line's samples: each a pair of these) */
    if (rp < 0.0f) rp += (float)DLEN;
    i0 = (uint32_t)rp & (DLEN - 1u); i1 = (i0 + 1u) & (DLEN - 1u); fr = rp - (float)(uint32_t)rp;
    for (c = 0; c < 2u; c++) a[c] = ((float)dbuf[c][i0] + (float)(dbuf[c][i1] - dbuf[c][i0]) * fr) * (1.0f / 32768.0f);
    fb[0] = dwid * a[1] + (1.0f - dwid) * a[0];           /* WIDTH: each side's echo crosses over */
    fb[1] = dwid * a[0] + (1.0f - dwid) * a[1];
    for (c = 0; c < 2u; c++) {
        dlp[c] += dlpc * (fb[c] - dlp[c]);
        dhp[c] += dhpc * (dlp[c] - dhp[c]);
        fb[c] = dlp[c] - dhp[c];
    }
    w[0] = x * (0.5f + 0.5f * dwid) + dg * fb[0];        /* (wide: it starts on the left) */
    w[1] = x * (0.5f - 0.5f * dwid) + dg * fb[1];
    if (!dodd) { dacc[0] = w[0]; dacc[1] = w[1]; dodd = 1u; }   /* a pair, averaged: the line at a quarter of the rate */
    else {                                              /* (its top above ~5 kHz rolls off: darker, like tape) */
        dbuf[0][dw] = q16(sat(0.5f * (dacc[0] + w[0]))); dbuf[1][dw] = q16(sat(0.5f * (dacc[1] + w[1])));
        dw = (dw + 1u) & (DLEN - 1u); dodd = 0;
    }
    *ol = a[0]; *or_ = a[1];
}

/* ---- the reverb ---- */
#define RN 8u
#define RPAD 40u                                        /* (room for MOTION) */
static const uint16_t RLEN[RN] = {601, 673, 757, 829, 919, 1009, 1103, 1201};
static const uint16_t ALEN[4] = {71, 53, 189, 139};
static int16_t rbuf[601 + 673 + 757 + 829 + 919 + 1009 + 1103 + 1201 + RN * RPAD];
static float abuf[71 + 53 + 189 + 139];
static uint16_t rbase[RN], rpos[RN], abase[4], apos[4];
static float rlp[RN], rgain[RN], rsz = 0.7f, rszt = 0.7f, rdamp = 0.5f, rmot, rph, rinc;
static uint8_t rfrozen;
/* SHIMMER: the reverb's output, pitched by two read heads crossing a 1024-sample window, fed back in */
#define SLEN 2048u
#define SWIN 1024.0f
static int16_t sbuf[SLEN];
static uint32_t sw_;
static float sd1 = SWIN * 0.5f, srate, samt, slp, slpc, sfb;

static void reverb_setup(void)
{
    uint32_t i;
    float t = (float)fxs[X_RTONE] * 0.01f, k;
    rszt = 0.35f + (float)fxs[X_RSIZE] * 0.0065f;
    rfrozen = fxs[X_RDECAY] >= 100u;
    k = 9.966f / (fx_decay_s(fxs[X_RDECAY]) * HALF);    /* log2 of 60 dB, over the decay, a sample */
    for (i = 0; i < RN; i++) rgain[i] = rfrozen ? 1.0f : ex2(-(float)RLEN[i] * rsz * k);
    rdamp = rfrozen ? 1.0f : 0.1f + 0.9f * t * t;
    rmot = (float)fxs[X_RMOTION] * 0.01f * 14.0f;       /* up to 14 samples (0.6 ms) */
    rinc = (0.15f + (float)fxs[X_RMOTION] * 0.008f) / HALF;
    srate = SINT_RATIO[fxs[X_SINT] & 3u] - 1.0f;        /* how fast the heads slide through the window */
    samt = rfrozen ? 0.0f : (float)fxs[X_SAMOUNT] * 0.0055f;   /* (up to 0.55: the tail climbs, the damping keeps it in) */
    {
        float t = (float)fxs[X_STONE] * 0.01f;
        slpc = 0.08f + 0.9f * t * t;
    }
}
static inline __attribute__((always_inline)) float sread(float d)
{
    float rp = (float)sw_ - d, fr;
    uint32_t i0, i1;
    if (rp < 0.0f) rp += (float)SLEN;
    i0 = (uint32_t)rp & (SLEN - 1u); i1 = (i0 + 1u) & (SLEN - 1u); fr = rp - (float)(uint32_t)rp;
    return ((float)sbuf[i0] + (float)(sbuf[i1] - sbuf[i0]) * fr) * (1.0f / 32768.0f);
}
static inline __attribute__((always_inline)) void shimmer_step(float m)                       /* the reverb's output in; what goes back in: sfb, next sample */
{
    float d2, g1, g2, y;
    sbuf[sw_] = q16(sat(m));
    sw_ = (sw_ + 1u) & (SLEN - 1u);
    sd1 -= srate;                                       /* (up: the heads catch up with what's written; down: fall behind) */
    if (sd1 < 1.0f) sd1 += SWIN;
    if (sd1 > SWIN + 1.0f) sd1 -= SWIN;
    d2 = sd1 + SWIN * 0.5f;
    if (d2 > SWIN + 1.0f) d2 -= SWIN;
    g1 = psin(sd1 * (0.5f / SWIN)); g2 = psin(d2 * (0.5f / SWIN));   /* (each head silent where it jumps) */
    y = sread(sd1) * g1 + sread(d2) * g2;
    slp += slpc * (y - slp);
    sfb = slp * samt;
}
static float rlenf[RN] = {601, 673, 757, 829, 919, 1009, 1103, 1201};   /* (RLEN, and with RPAD: here in RAM) */
static uint16_t rlenp[RN] = {601 + RPAD, 673 + RPAD, 757 + RPAD, 829 + RPAD, 919 + RPAD, 1009 + RPAD, 1103 + RPAD, 1201 + RPAD};
static inline __attribute__((always_inline)) float rread(uint32_t i, float d)
{
    const int16_t *rb = rbuf + rbase[i];
    uint32_t len = rlenp[i], i0, i1;
    float rp = (float)rpos[i] - d, fr;
    if (rp < 0.0f) rp += (float)len;
    i0 = (uint32_t)rp; fr = rp - (float)i0;
    if (i0 >= len) i0 -= len;
    i1 = i0 + 1u < len ? i0 + 1u : 0u;
    return ((float)rb[i0] + (float)(rb[i1] - rb[i0]) * fr) * (1.0f / 32768.0f);
}
/* the size not moving (rstill: a bit a line, those without MOTION): where those lines read, worked out once a block */
static uint32_t rstill;
static uint16_t roff[RN];
static float rfr[RN];
static void reverb_still(void)
{
    uint32_t i, k;
    float d;
    if (rsz + (rszt - rsz) * 0.0004f == rsz) rsz = rszt;   /* (the glide stuck an ulp or two short: there) */
    rstill = rsz == rszt ? (rmot > 0.0f ? 0xF0u : 0xFFu) : 0u;
    for (i = 0; i < RN && rstill; i++) {
        d = rlenf[i] * rsz; if (d < 2.0f) d = 2.0f;
        k = (uint32_t)d; d -= (float)k;
        roff[i] = (uint16_t)(d > 0.0f ? k + 1u : k); rfr[i] = d > 0.0f ? 1.0f - d : 0.0f;
    }
}
static inline __attribute__((always_inline)) float rread_k(uint32_t i)   /* (rread, its place worked out already) */
{
    const int16_t *rb = rbuf + rbase[i];
    uint32_t i0 = rpos[i] >= roff[i] ? rpos[i] - roff[i] : rpos[i] + rlenp[i] - roff[i], i1 = i0 + 1u < rlenp[i] ? i0 + 1u : 0u;
    return ((float)rb[i0] + (float)(rb[i1] - rb[i0]) * rfr[i]) * (1.0f / 32768.0f);
}
static inline __attribute__((always_inline)) void reverb_step(float x, float *ol, float *or_)
{
    float a[RN], s = 0.0f, m[4];
    uint32_t i;
    if (!rstill) rsz += (rszt - rsz) * 0.0004f;
    rph += rinc; if (rph >= 1.0f) rph -= 1.0f;
    if (rfrozen) x = 0.0f;
    x = x * 0.35f + sfb;
    for (i = 0; i < 4u; i++) {                          /* the allpasses: what comes in, blurred */
        float z = abuf[abase[i] + apos[i]], v = x + 0.62f * z;
        abuf[abase[i] + apos[i]] = v;
        x = z - 0.62f * v;
        if (++apos[i] >= ALEN[i]) apos[i] = 0;
    }
    m[0] = psin(rph); m[1] = psin(rph + 0.25f); m[2] = -m[0]; m[3] = -m[1];   /* (half a cycle on: the opposite) */
    for (i = 0; i < RN; i++) {
        if (rstill >> i & 1u) a[i] = rread_k(i);
        else {
            float d = rlenf[i] * rsz;
            if (i < 4u) d += rmot * (1.0f + m[i]) * 0.5f;
            a[i] = rread(i, d < 2.0f ? 2.0f : d);
        }
        rlp[i] += rdamp * (a[i] - rlp[i]);
        a[i] = rlp[i] * rgain[i];
        s += a[i];
    }
    *ol = (a[0] - a[2] + a[4] - a[6]) * 0.6f;
    *or_ = (a[1] - a[3] + a[5] - a[7]) * 0.6f;
#ifdef RECESS
    sfb = 0.0f;                                         /* (RECESS: no SHIMMER) */
#else
    if (samt > 0.0f) shimmer_step((*ol + *or_) * 0.5f); else sfb = 0.0f;
#endif
    s *= 2.0f / (float)RN;                              /* Householder: each line, less twice the mean */
    for (i = 0; i < RN; i++) {
        rbuf[rbase[i] + rpos[i]] = q16(a[i] - s + ((i & 1u) ? -x : x));
        if (++rpos[i] >= rlenp[i]) rpos[i] = 0;
    }
}

/* ---- the chorus ---- */
#define CLEN 2048u
static int16_t cbuf[CLEN];
static uint32_t cw;
static float cph, cfb, cbase, cdepth, cinc, cfbg;
static void chorus_setup(void)
{
    float ms = chorus_ms(fxs[X_CTIME]);
    cbase = ms * 44.1f;
    cdepth = (float)fxs[X_CDEPTH] * 0.01f * (cbase * 0.9f < 350.0f ? cbase * 0.9f : 350.0f);
    cinc = rate_hz(fxs[X_CRATE]) / 44100.0f;
    cfbg = ((float)fxs[X_CFEED] - 50.0f) * 0.018f;      /* -0.9 .. 0.9 */
}
static inline __attribute__((always_inline)) float cread(float d)
{
    float rp = (float)cw - d, fr;
    uint32_t i0, i1;
    if (rp < 0.0f) rp += (float)CLEN;
    i0 = (uint32_t)rp & (CLEN - 1u); i1 = (i0 + 1u) & (CLEN - 1u); fr = rp - (float)(uint32_t)rp;
    return ((float)cbuf[i0] + (float)(cbuf[i1] - cbuf[i0]) * fr) * (1.0f / 32768.0f);
}

/* ---- GRAINS ---- */
#define GLEN 12288u                                     /* (0.56 s at 22 kHz) */
#define NGR 8u
static int16_t gbuf[GLEN];
static uint32_t gw_, gnext, grnd = 0x2468ACE1u, gfrz, gidle = 0xFFFFFFFFu;   /* gidle: samples since anything was sent */
static struct { float pos, inc, gl, gr; uint32_t age, len; } grn[NGR];
static float gsize, gint, gscat, gback, gwash, glev;
static const float GRATIO[9] = {0.25f, 0.5f, 0.66742f, 1.0f, 1.49831f, 2.0f, 4.0f, 1.0f, 1.0f};
static inline __attribute__((always_inline)) uint32_t grand(void) { grnd ^= grnd << 13; grnd ^= grnd >> 17; grnd ^= grnd << 5; return grnd; }
static inline __attribute__((always_inline)) float gfrac(void) { return (float)(grand() >> 8) * (1.0f / 16777216.0f); }   /* 0..1 */
static void grains_setup(void)
{
    gsize = grain_ms(fxs[X_GSIZE]) * (HALF / 1000.0f);
    if (gsize > (float)(GLEN / 5u)) gsize = (float)(GLEN / 5u);
    gint = HALF / ex2((float)fxs[X_GDENS] * 0.0566f);    /* a grain every: 1 .. 50 a second */
    gscat = (float)fxs[X_GSCAT] * 0.01f; gback = (float)fxs[X_GBACK]; gwash = (float)fxs[X_GWASH] * 0.01f;
    glev = (float)fxs[X_GLEVEL] * 0.01f; gfrz = fxs[X_GFREEZE];
}
static inline __attribute__((always_inline)) void grain_new(void)
{
    static const float OCT[3] = {0.5f, 1.0f, 2.0f}, FIF[4] = {1.0f, 1.49831f, 2.0f, 0.5f};
    uint32_t k, pi = fxs[X_GPITCH] < 9u ? fxs[X_GPITCH] : 3u;
    float r, len, d, room, p;
    for (k = 0; k < NGR && grn[k].age < grn[k].len; k++) {}
    if (k == NGR) return;
    r = pi == 7u ? OCT[grand() % 3u] : pi == 8u ? FIF[grand() % 4u] : GRATIO[pi];
    r *= 1.0f + (gfrac() - 0.5f) * 0.012f * gscat;      /* (scattered: a little out of tune too) */
    len = gsize * (0.75f + 0.5f * gfrac());
    d = len * (r > 1.0f ? r : 1.0f) + 32.0f;            /* (far enough back that it never reads past the newest) */
    room = (float)GLEN - d - len * r - 64.0f;
    if (room > 0.0f) d += room * gscat * gfrac();
    p = (gfrac() - 0.5f) * 1.4f * (0.3f + 0.7f * gscat);
    grn[k].pos = (float)gw_ - d; if (grn[k].pos < 0.0f) grn[k].pos += (float)GLEN;
    grn[k].inc = (float)(grand() % 100u) < gback ? -r : r;
    if (grn[k].inc < 0.0f) { grn[k].pos += len * r; if (grn[k].pos >= (float)GLEN) grn[k].pos -= (float)GLEN; }   /* (backwards: from its end) */
    grn[k].len = (uint32_t)len; grn[k].age = 0;
    grn[k].gl = 0.55f * (1.0f - p); grn[k].gr = 0.55f * (1.0f + p);
}
static inline __attribute__((always_inline)) void grains_step(float x, float *ol, float *or_)
{
    uint32_t k;
    float l = 0.0f, r = 0.0f;
    if (!gfrz) { gbuf[gw_] = q16(sat(x)); if (++gw_ >= GLEN) gw_ = 0; }
    if (gnext) gnext--;
    else { grain_new(); gnext = (uint32_t)(gint * (0.5f + gfrac())); }
    for (k = 0; k < NGR; k++) {
        float w, fr, y, pos = grn[k].pos;
        uint32_t i0, i1;
        if (grn[k].age >= grn[k].len) continue;
        w = psin((float)grn[k].age * 0.5f / (float)grn[k].len);   /* (a sine's first half: in and out softly) */
        i0 = (uint32_t)pos; fr = pos - (float)i0; if (i0 >= GLEN) i0 = 0; i1 = i0 + 1u < GLEN ? i0 + 1u : 0u;
        y = ((float)gbuf[i0] + (float)(gbuf[i1] - gbuf[i0]) * fr) * (w / 32768.0f);
        l += y * grn[k].gl; r += y * grn[k].gr;
        pos += grn[k].inc;
        if (pos >= (float)GLEN) pos -= (float)GLEN; else if (pos < 0.0f) pos += (float)GLEN;
        grn[k].pos = pos; grn[k].age++;
    }
    *ol = l; *or_ = r;
}

/* ---- half the rate and back: a 39-tap half-band filter, flat to 9 kHz, 75 dB down from 14 kHz (without it, whatever
 * went in above 11 kHz folded back down, and what came out had a mirror image above: a hiss) ---- */
#define HBN 10u
static const float HB[HBN] = {0.31523838f, -0.0972097848f, 0.0497928086f, -0.0278684915f, 0.0154436805f,
                              -0.00806024406f, 0.00379279199f, -0.00151536255f, 0.0004541708f, -0.0000624727887f};
static float hx[3][128], hu[2][128];                    /* in: the delay's, the reverb's, the grains' sends; out: left, right */
                                                        /* (each sample twice, at p and p + 64: read straight, never wrapped) */
static uint32_t hxp, hup;
static inline __attribute__((always_inline)) float down2_i(const float *x, uint32_t p)   /* x[p] the newest: the half-rate */
{                                                                                            /* sample centred 19 back */
    uint32_t c = p - 19u, i;
    float y = 0.5f * x[c & 63u];
    for (i = 0; i < HBN; i++) y += HB[i] * (x[(c - 2u * i - 1u) & 63u] + x[(c + 2u * i + 1u) & 63u]);
    return y;
}
static inline __attribute__((always_inline)) float up2_i(const float *u, uint32_t m)   /* u[m] the newest: the full-rate */
{                                                                                          /* sample between u[m-10] and u[m-9] */
    uint32_t i;
    float y = 0.0f;
    for (i = 0; i < HBN; i++) y += HB[i] * (u[(m - 10u - i) & 63u] + u[(m - 9u + i) & 63u]);
    return 2.0f * y;
}
static float down2(const float *x, uint32_t p) { return down2_i(x, p); }   /* (the flash's: STUTTER) */
static float up2(const float *u, uint32_t m) { return up2_i(u, m); }
RAMCODE __attribute__((noinline)) static float down2r(const float *x, uint32_t p)   /* (the effects', in RAM: the same sums, unrolled, on the doubled */
{                                                       /*  history: x + p + 64 the newest, 38 back still in it) */
    const float *b = x + (p & 63u) + 64u;
    return 0.5f * b[-19] + HB[0] * (b[-20] + b[-18]) + HB[1] * (b[-22] + b[-16]) + HB[2] * (b[-24] + b[-14])
         + HB[3] * (b[-26] + b[-12]) + HB[4] * (b[-28] + b[-10]) + HB[5] * (b[-30] + b[-8]) + HB[6] * (b[-32] + b[-6])
         + HB[7] * (b[-34] + b[-4]) + HB[8] * (b[-36] + b[-2]) + HB[9] * (b[-38] + b[0]);
}
RAMCODE __attribute__((noinline)) static float up2r(const float *u, uint32_t m)   /* (one copy each: RAM is short) */
{
    const float *b = u + (m & 63u) + 64u;
    return 2.0f * (HB[0] * (b[-10] + b[-9]) + HB[1] * (b[-11] + b[-8]) + HB[2] * (b[-12] + b[-7]) + HB[3] * (b[-13] + b[-6])
                 + HB[4] * (b[-14] + b[-5]) + HB[5] * (b[-15] + b[-4]) + HB[6] * (b[-16] + b[-3]) + HB[7] * (b[-17] + b[-2])
                 + HB[8] * (b[-18] + b[-1]) + HB[9] * (b[-19] + b[0]));
}

/* ---- all three ---- */
static uint32_t ph, quiet, qd, qr, qc;                  /* (quiet: all of them; qd, qr, qc: the delay, reverb, chorus each) */
#define QUIET 44100u                                    /* a second of nothing in, nothing out: stop */
#define FX_TINY 0.0001f                                 /* (below this, out: nothing) */

void fx_setup(void)                                     /* render, before fx_block: the knobs and the tempo, read once */
{
    delay_setup(); reverb_setup(); chorus_setup(); grains_setup();
}
RAMCODE void fx_block(float *l, float *r, const float *d, const float *rv, const float *ch, const float *gs, uint32_t n)
{
    uint32_t i, ind = 0, inr = 0, inc = 0, ing = 0, od = 0, orv = 0, oc = 0, og = 0, grun, dsl, rsl, csl, hsl;
    float dl = (float)fxs[X_DLEVEL] * 0.01f, rl = (float)fxs[X_RLEVEL] * 0.012f, cl = (float)fxs[X_CLEVEL] * 0.01f,
          wash = (float)fxs[X_WASH] * 0.01f;
    for (i = 0; i < n; i++) {                           /* what's sent to each */
        ind |= d[i] != 0.0f; inr |= rv[i] != 0.0f; inc |= ch[i] != 0.0f; ing |= gs[i] != 0.0f;
    }
    if (ing) gidle = 0;
    else if (gidle < 0x40000000u) gidle += n;
    grun = glev > 0.0f && (gidle < 6u * GLEN || gfrz);    /* (nothing sent for a while, not held: nothing to play) */
#ifdef RECESS
    grun = 0;                                           /* (RECESS: no GRAINS) */
#endif
    if (quiet >= QUIET) { dcur = dtgt; rsz = rszt; }    /* (silent: no glide to a new time or size) */
    if (!(ind | inr | inc | ing) && quiet >= QUIET && !(rfrozen && rl > 0.0f) && !(gfrz && glev > 0.0f)) return;   /* (GRAINS held: on) */
    /* each asleep on its own: nothing sent to it, its tail under FX_TINY for a second (the reverb: nor WASH from an
     * echo or grains; FOREVER: never). Asleep it costs nothing, and gives nothing: its tail was gone */
    dsl = !ind && qd >= QUIET;
    rsl = !inr && qr >= QUIET && !rfrozen && (dsl || wash <= 0.0f) && !(grun && gwash > 0.0f);
    csl = !inc && qc >= QUIET;
    hsl = dsl && rsl && !grun;                          /* (the half-rate ones all asleep: no resampling either) */
    if (dsl) dcur = dtgt;
    if (rsl) rsz = rszt;
    else FAR(reverb_still)();
    for (i = 0; i < n; i++) {
        float ol, or_, cy[2];
        hxp = (hxp + 1u) & 63u;
        hx[0][hxp] = hx[0][hxp + 64u] = d[i]; hx[1][hxp] = hx[1][hxp + 64u] = rv[i]; hx[2][hxp] = hx[2][hxp + 64u] = gs[i];
        if (hsl) {                                      /* (all asleep: the output's history kept silent) */
            if (ph) { hup = (hup + 1u) & 63u; hu[0][hup] = hu[0][hup + 64u] = hu[1][hup] = hu[1][hup + 64u] = 0.0f; }
            ol = or_ = 0.0f;
        } else if (ph) {                                /* the second of a pair: the half-rate effects */
            float yl = 0.0f, yr = 0.0f, el = 0.0f, er = 0.0f, gl = 0.0f, gr = 0.0f;
#ifndef RECESS
            if (grun) {
                grains_step(down2r(hx[2], hxp), &gl, &gr);
                if ((gl < 0.0f ? -gl : gl) + (gr < 0.0f ? -gr : gr) > FX_TINY) og = 1u;
            }
#endif
            if (!dsl) {
                delay_step(down2r(hx[0], hxp), &yl, &yr);
                if ((yl < 0.0f ? -yl : yl) + (yr < 0.0f ? -yr : yr) > FX_TINY) od = 1u;
            }
            if (!rsl) {
                reverb_step(down2r(hx[1], hxp) + wash * (yl + yr) * 0.5f + gwash * glev * (gl + gr) * 0.5f, &el, &er);
                if ((el < 0.0f ? -el : el) + (er < 0.0f ? -er : er) > FX_TINY) orv = 1u;
            }
            hup = (hup + 1u) & 63u;
            hu[0][hup] = hu[0][hup + 64u] = yl * dl + el * rl + gl * glev; hu[1][hup] = hu[1][hup + 64u] = yr * dl + er * rl + gr * glev;
            ol = hu[0][(hup - 10u) & 63u]; or_ = hu[1][(hup - 10u) & 63u];
        } else { ol = up2r(hu[0], hup); or_ = up2r(hu[1], hup); }
        ph ^= 1u;
        if (!csl) {                                     /* the chorus */
            cph += cinc; if (cph >= 1.0f) cph -= 1.0f;
            cy[0] = cread(cbase + cdepth * (0.5f + 0.5f * psin(cph)));
            cy[1] = cread(cbase + cdepth * (0.5f + 0.5f * psin(cph + 0.25f)));
            cfb = (cy[0] + cy[1]) * 0.5f;
            cbuf[cw] = q16(sat(ch[i] + cfbg * cfb));
            cw = (cw + 1u) & (CLEN - 1u);
            ol += cy[0] * cl; or_ += cy[1] * cl;
            if ((cy[0] < 0.0f ? -cy[0] : cy[0]) + (cy[1] < 0.0f ? -cy[1] : cy[1]) > FX_TINY) oc = 1u;
        }
        l[i] += ol; r[i] += or_;
    }
    if (ind || od) qd = 0; else if (qd < QUIET) qd += n;
    if (inr || orv) qr = 0; else if (qr < QUIET) qr += n;
    if (inc || oc) qc = 0; else if (qc < QUIET) qc += n;
    if (ind | inr | inc | ing | od | orv | oc | og) quiet = 0; else if (quiet < QUIET) quiet += n;
}
uint32_t fx_idle(void) { return quiet >= QUIET && !(rfrozen && fxs[X_RLEVEL]) && !(fxs[X_GFREEZE] && fxs[X_GLEVEL]); }
void fx_init(void)
{
    uint32_t i, b = 0;
    for (i = 0; i < RN; i++) { rbase[i] = (uint16_t)b; rpos[i] = 0; b += RLEN[i] + RPAD; }
    for (i = 0, b = 0; i < 4u; i++) { abase[i] = (uint16_t)b; apos[i] = 0; b += ALEN[i]; }
    fx_clear();
}
/* ---- STUTTER, REVERSE, HALF: the mix, held ---- */
#define STLEN 14336u                                    /* (0.65 s at 22 kHz: a beat at 92 BPM) */
static int16_t stb[STLEN];
static float st_pend[BLK];                              /* not held: the last block's mix, kept on the second core */
static uint32_t st_pend_n;
static float sx[64], su[64], st_pos, st_g;
static uint32_t sxp, sup, sph, stw, st_on, st_start, st_len, st_rec, st_min;
static void stutter_clear(void)
{
    uint32_t i;
    for (i = 0; i < STLEN; i++) stb[i] = 0;
    for (i = 0; i < 64u; i++) sx[i] = su[i] = 0.0f;
    st_on = 0; st_g = 0.0f; stw = 0; st_pend_n = 0;
}
static float st_read(void)                              /* the slice at st_pos, softened at its edges */
{
    float p = st_pos, fr, e;
    uint32_t i0, i1;
    i0 = (uint32_t)p; fr = p - (float)i0;
    e = p < 32.0f ? p * (1.0f / 32.0f) : (float)st_len - p < 32.0f ? ((float)st_len - p) * (1.0f / 32.0f) : 1.0f;
    i0 = (st_start + i0) % STLEN; i1 = i0 + 1u < STLEN ? i0 + 1u : 0u;
    return ((float)stb[i0] + (float)(stb[i1] - stb[i0]) * fr) * (e / 32768.0f);
}
uint32_t stutter_len(void) { return st_len; }           /* (tests: the slice, held, at 22 kHz) */
void stutter_rec(void)                                  /* (the second core, beside the voices; or here before a key) */
{
    uint32_t i;
    for (i = 0; i < st_pend_n; i++) {
        sxp = (sxp + 1u) & 63u;
        sx[sxp] = st_pend[i];
        if (sph) { stb[stw] = q16(sat(down2(sx, sxp))); if (++stw >= STLEN) stw = 0; }
        sph ^= 1u;
    }
    st_pend_n = 0;
}
void stutter_block(float *l, float *r, uint32_t n)
{
    static const uint8_t S16x2[4] = {8, 4, 2, 1};       /* the slice in 32nds: 1/4, 1/8, 1/16, 1/32 (SHRINK: from 1/4) */
    uint32_t i, want = perf & (1u << PF_STUTTER | 1u << PF_REVERSE | 1u << PF_HALF), rev = perf >> PF_REVERSE & 1u;
    float spd = perf >> PF_HALF & 1u ? 0.5f : 1.0f;
    if (!want && !st_on && st_g <= 0.0f) {              /* not held: only kept (the next block, on the other core) */
        if (st_pend_n) stutter_rec();                   /* (one not taken yet: now) */
        for (i = 0; i < n; i++) st_pend[i] = 0.5f * (l[i] + r[i]);
        st_pend_n = n;
        return;
    }
    if (st_pend_n) stutter_rec();                       /* (what's waiting: kept first, the slice is measured from it) */
    if (want && !st_on) {                               /* the key down: the slice it's in (REVERSE: the one before) */
        float six = seq_sixteenth(), L = six * 0.25f * (float)S16x2[fxs[X_SLICE] < 4u ? fxs[X_SLICE] : 0u], d;
        uint32_t s32 = S16x2[fxs[X_SLICE] < 4u ? fxs[X_SLICE] : 0u];
        for (;;) {                                      /* (too long for what's kept: half) */
            d = ((float)(eng_tick * 2u % s32) * six * 0.5f + seq_since()) * 0.5f;
            while (d >= L) d -= L;
            if ((rev ? L + d : L) <= (float)(STLEN - 64u) || s32 == 1u) break;
            L *= 0.5f; s32 /= 2u;
        }
        st_len = (uint32_t)L; st_min = (uint32_t)(six * 0.25f);
        st_start = (stw + 2u * STLEN - 20u - (uint32_t)d - (rev ? st_len : 0u)) % STLEN;
        st_rec = rev ? 0u : st_len - (uint32_t)d;
        st_pos = rev ? (float)st_len - 1.0f - d : d;
        if (st_g <= 0.0f) for (i = 0; i < 64u; i++) su[i] = 0.0f;   /* (what it played last time: gone) */
        st_on = 1u;
    } else if (!want) st_on = 0;
    if (!st_on && st_g <= 0.0f) {                       /* (not held: only kept) */
        for (i = 0; i < n; i++) {
            sxp = (sxp + 1u) & 63u;
            sx[sxp] = 0.5f * (l[i] + r[i]);
            if (sph) { stb[stw] = q16(sat(down2(sx, sxp))); if (++stw >= STLEN) stw = 0; }
            sph ^= 1u;
        }
        return;
    }
    for (i = 0; i < n; i++) {
        float y;
        sxp = (sxp + 1u) & 63u;
        sx[sxp] = 0.5f * (l[i] + r[i]);
        if (sph) {                                      /* a pair: the mix kept, and the slice's next */
            if (!st_on || st_rec) { stb[stw] = q16(sat(down2(sx, sxp))); if (++stw >= STLEN) stw = 0; if (st_on) st_rec--; }
            sup = (sup + 1u) & 63u;
            su[sup] = st_g > 0.0f || st_on ? st_read() : 0.0f;
            if (st_on || st_g > 0.0f) {
                if (rev) { st_pos -= spd; if (st_pos < 0.0f) st_pos += (float)st_len; }
                else if ((st_pos += spd) >= (float)st_len) {
                    st_pos -= (float)st_len;
                    if (fxs[X_SLICE] >= 4u && st_len / 2u >= st_min) st_len /= 2u;   /* SHRINK: each time half */
                }
            }
            y = su[(sup - 10u) & 63u];
        } else y = up2(su, sup);
        sph ^= 1u;
        st_g += st_on ? (st_g < 1.0f ? 0.008f : 0.0f) : (st_g > 0.0f ? -0.008f : 0.0f);   /* (in and out over 3 ms) */
        if (st_g > 1.0f) st_g = 1.0f;
        if (st_g < 0.0f) st_g = 0.0f;
        if (st_g > 0.0f) { l[i] = l[i] * (1.0f - st_g) + y * st_g; r[i] = r[i] * (1.0f - st_g) + y * st_g; }
    }
}

void fx_clear(void)                                     /* every tail, gone */
{
    uint32_t i;
    for (i = 0; i < DLEN; i++) dbuf[0][i] = dbuf[1][i] = 0;
    dacc[0] = dacc[1] = 0.0f; dodd = 0;
    for (i = 0; i < sizeof rbuf / sizeof rbuf[0]; i++) rbuf[i] = 0;
    for (i = 0; i < sizeof abuf / sizeof abuf[0]; i++) abuf[i] = 0.0f;
    for (i = 0; i < CLEN; i++) cbuf[i] = 0;
#ifndef RECESS
    for (i = 0; i < SLEN; i++) sbuf[i] = 0;
#endif
    slp = sfb = 0.0f;
    for (i = 0; i < RN; i++) rlp[i] = 0.0f;
    dlp[0] = dlp[1] = dhp[0] = dhp[1] = 0.0f;
    for (i = 0; i < 128u; i++) hx[0][i] = hx[1][i] = hx[2][i] = hu[0][i] = hu[1][i] = 0.0f;
#ifndef RECESS
    for (i = 0; i < GLEN; i++) gbuf[i] = 0;
#endif
    for (i = 0; i < NGR; i++) grn[i].age = grn[i].len = 0;
    gw_ = 0; gnext = 0; grnd = 0x2468ACE1u; gidle = 0xFFFFFFFFu;
    stutter_clear();
    cfb = 0.0f;
    cph = rph = 0.0f; sd1 = SWIN * 0.5f;                /* (the chorus's and the reverb's motion, the shimmer's heads: */
    quiet = qd = qr = qc = QUIET;                       /*  as at power-up, so a fresh start sounds the same) */
}
