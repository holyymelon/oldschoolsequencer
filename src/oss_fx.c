/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's shared effects. Every track sends to them (ENV > SENDS); GLO > EFFECTS sets them.
 *   DELAY   an echo at the tempo, left and right taking turns (WIDTH), its TONE inside the loop.
 *           At half the rate (22 kHz) in 16-bit lines: 0.74 s a side; a longer time folds to half.
 *   REVERB  eight delay lines feeding each other through a Householder matrix, damped (TONE), slowly moving
 *           (MOTION) so it doesn't ring like metal; four allpasses blur what comes in. 22 kHz, 16-bit lines.
 *           DECAY all the way: FOREVER, what's in it stays and nothing new gets in.
 *   CHORUS  two moving taps of one line, left and right; FEEDBACK makes it a flanger. Full rate.
 * WASH sends the delay into the reverb. Silent for a second (in and out): it stops costing anything. */
#include "oss_eng.h"

uint8_t fxs[X_N];
static const uint8_t FX_DEF[X_N] = {70, 60, 80, 20,   7, 40, 50, 80,   70, 45, 60, 40,   30, 50, 40, 50};
static const uint8_t FX_HI[X_N] = {100, 100, 100, 100,   11, 100, 100, 100,   100, 100, 100, 100,   100, 100, 100, 100};
static const char *const FX_NAME[X_N] = {"DELAY", "REVERB", "CHORUS", "WASH",   "TIME", "FEEDBACK", "TONE", "WIDTH",
                                         "SIZE", "DECAY", "TONE", "MOTION",   "RATE", "DEPTH", "TIME", "FEEDBACK"};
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
    default: put(putn(p, v), "%"); break;
    }
    return b;
}

static float sat(float x)                               /* a soft ceiling at 1 (tanh, near enough) */
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
static int16_t q16(float x) { x = x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x; return (int16_t)(x * 32767.0f); }   /* (toward 0: tails end) */
static float psin(float ph)                             /* a sine from a parabola, ph in cycles */
{
    float x;
    ph -= (float)(int32_t)ph;
    x = ph * 2.0f - 1.0f;                               /* -1..1 */
    return -4.0f * x * (1.0f - (x < 0.0f ? -x : x));
}
#define HALF 22050.0f

/* ---- the delay ---- */
#define DLEN 16384u
static int16_t dbuf[2][DLEN];
static uint32_t dw;
static float dcur = 4000.0f, dtgt = 4000.0f, dlp[2], dhp[2], dg, dwid, dlpc, dhpc;

float fx_delay_time(void) { return dtgt / HALF; }       /* (seconds, as it plays: a long one folded) */

static void delay_setup(void)                           /* once a block: the time from the tempo, the tone */
{
    uint32_t k = fxs[X_DTIME] < 12u ? fxs[X_DTIME] : 11u;
    float t = seq_sixteenth() * 0.5f * (float)TIME_32[k][0] / (float)TIME_32[k][1] * 0.5f, tone = ((float)fxs[X_DTONE] - 50.0f) * 0.02f;
    while (t > (float)(DLEN - 8u)) t *= 0.5f;           /* (too long for the line: half) */
    dtgt = t < 8.0f ? 8.0f : t;
    dg = (float)fxs[X_DFEED] * 0.01f;
    dwid = (float)fxs[X_DWIDTH] * 0.01f;
    dlpc = tone < 0.0f ? 6.2832f * 6000.0f * ex2(tone * 4.0f) / HALF : 1.0f;
    dhpc = 6.2832f * (tone > 0.0f ? 40.0f * ex2(tone * 5.5f) : 30.0f) / HALF;
    if (dlpc > 1.0f) dlpc = 1.0f;
}
static void delay_step(float x, float *ol, float *or_)
{
    float rp, fr, a[2], fb[2], w[2];
    uint32_t i0, i1, c;
    dcur += (dtgt - dcur) * 0.0008f;                    /* a new time: glides there, like tape */
    rp = (float)dw - dcur;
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
    dbuf[0][dw] = q16(sat(w[0])); dbuf[1][dw] = q16(sat(w[1]));
    dw = (dw + 1u) & (DLEN - 1u);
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
}
static float rread(uint32_t i, float d)
{
    uint32_t len = RLEN[i] + RPAD, i0, i1;
    float rp = (float)rpos[i] - d, fr;
    if (rp < 0.0f) rp += (float)len;
    i0 = (uint32_t)rp; fr = rp - (float)i0;
    if (i0 >= len) i0 -= len;
    i1 = i0 + 1u < len ? i0 + 1u : 0u;
    return ((float)rbuf[rbase[i] + i0] + (float)(rbuf[rbase[i] + i1] - rbuf[rbase[i] + i0]) * fr) * (1.0f / 32768.0f);
}
static void reverb_step(float x, float *ol, float *or_)
{
    float a[RN], s = 0.0f;
    uint32_t i;
    rsz += (rszt - rsz) * 0.0004f;
    rph += rinc; if (rph >= 1.0f) rph -= 1.0f;
    if (rfrozen) x = 0.0f;
    x *= 0.35f;
    for (i = 0; i < 4u; i++) {                          /* the allpasses: what comes in, blurred */
        float z = abuf[abase[i] + apos[i]], v = x + 0.62f * z;
        abuf[abase[i] + apos[i]] = v;
        x = z - 0.62f * v;
        if (++apos[i] >= ALEN[i]) apos[i] = 0;
    }
    for (i = 0; i < RN; i++) {
        float d = (float)RLEN[i] * rsz;
        if (i < 4u) d += rmot * (1.0f + psin(rph + (float)i * 0.25f)) * 0.5f;
        a[i] = rread(i, d < 2.0f ? 2.0f : d);
        rlp[i] += rdamp * (a[i] - rlp[i]);
        a[i] = rlp[i] * rgain[i];
        s += a[i];
    }
    *ol = (a[0] - a[2] + a[4] - a[6]) * 0.6f;
    *or_ = (a[1] - a[3] + a[5] - a[7]) * 0.6f;
    s *= 2.0f / (float)RN;                              /* Householder: each line, less twice the mean */
    for (i = 0; i < RN; i++) {
        rbuf[rbase[i] + rpos[i]] = q16(a[i] - s + ((i & 1u) ? -x : x));
        if (++rpos[i] >= RLEN[i] + RPAD) rpos[i] = 0;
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
static float cread(float d)
{
    float rp = (float)cw - d, fr;
    uint32_t i0, i1;
    if (rp < 0.0f) rp += (float)CLEN;
    i0 = (uint32_t)rp & (CLEN - 1u); i1 = (i0 + 1u) & (CLEN - 1u); fr = rp - (float)(uint32_t)rp;
    return ((float)cbuf[i0] + (float)(cbuf[i1] - cbuf[i0]) * fr) * (1.0f / 32768.0f);
}

/* ---- all three ---- */
static float pre_d, pre_r, acc_d, acc_r, hl[2], hr[2];
static uint32_t ph, quiet;
#define QUIET 44100u                                    /* a second of nothing in, nothing out: stop */

void fx_setup(void)                                     /* render, before fx_block: the knobs and the tempo, read once */
{
    delay_setup(); reverb_setup(); chorus_setup();
}
void fx_block(float *l, float *r, const float *d, const float *rv, const float *ch, uint32_t n)
{
    uint32_t i, in = 0, out = 0;
    float dl = (float)fxs[X_DLEVEL] * 0.01f, rl = (float)fxs[X_RLEVEL] * 0.012f, cl = (float)fxs[X_CLEVEL] * 0.01f,
          wash = (float)fxs[X_WASH] * 0.01f;
    for (i = 0; i < n; i++) if (d[i] != 0.0f || rv[i] != 0.0f || ch[i] != 0.0f) { in = 1u; break; }
    if (quiet >= QUIET) { dcur = dtgt; rsz = rszt; }    /* (silent: no glide to a new time or size) */
    if (!in && quiet >= QUIET && !(rfrozen && rl > 0.0f)) return;
    for (i = 0; i < n; i++) {
        float ol, or_, cy[2];
        pre_d += 0.55f * (d[i] - pre_d); pre_r += 0.55f * (rv[i] - pre_r);   /* (above 11 kHz: away, before half the rate) */
        acc_d += pre_d; acc_r += pre_r;
        if (ph) {                                       /* the second of a pair: the half-rate effects */
            float yl, yr, el, er;
            delay_step(acc_d * 0.5f, &yl, &yr);
            reverb_step(acc_r * 0.5f + wash * (yl + yr) * 0.5f, &el, &er);
            acc_d = acc_r = 0.0f;
            hl[0] = hl[1]; hr[0] = hr[1];
            hl[1] = yl * dl + el * rl; hr[1] = yr * dl + er * rl;
            ol = hl[1]; or_ = hr[1];
        } else { ol = 0.5f * (hl[0] + hl[1]); or_ = 0.5f * (hr[0] + hr[1]); }
        ph ^= 1u;
        cph += cinc; if (cph >= 1.0f) cph -= 1.0f;      /* the chorus */
        cy[0] = cread(cbase + cdepth * (0.5f + 0.5f * psin(cph)));
        cy[1] = cread(cbase + cdepth * (0.5f + 0.5f * psin(cph + 0.25f)));
        cfb = (cy[0] + cy[1]) * 0.5f;
        cbuf[cw] = q16(sat(ch[i] + cfbg * cfb));
        cw = (cw + 1u) & (CLEN - 1u);
        ol += cy[0] * cl; or_ += cy[1] * cl;
        if (ol > 0.0001f || ol < -0.0001f || or_ > 0.0001f || or_ < -0.0001f || cfb > 0.0001f || cfb < -0.0001f) out = 1u;
        l[i] += ol; r[i] += or_;
    }
    if (in || out) quiet = 0; else if (quiet < QUIET) quiet += n;
}
uint32_t fx_idle(void) { return quiet >= QUIET && !(rfrozen && fxs[X_RLEVEL]); }
void fx_init(void)
{
    uint32_t i, b = 0;
    for (i = 0; i < RN; i++) { rbase[i] = (uint16_t)b; rpos[i] = 0; b += RLEN[i] + RPAD; }
    for (i = 0, b = 0; i < 4u; i++) { abase[i] = (uint16_t)b; apos[i] = 0; b += ALEN[i]; }
    fx_clear();
}
void fx_clear(void)                                     /* every tail, gone */
{
    uint32_t i;
    for (i = 0; i < DLEN; i++) dbuf[0][i] = dbuf[1][i] = 0;
    for (i = 0; i < sizeof rbuf / sizeof rbuf[0]; i++) rbuf[i] = 0;
    for (i = 0; i < sizeof abuf / sizeof abuf[0]; i++) abuf[i] = 0.0f;
    for (i = 0; i < CLEN; i++) cbuf[i] = 0;
    for (i = 0; i < RN; i++) rlp[i] = 0.0f;
    dlp[0] = dlp[1] = dhp[0] = dhp[1] = 0.0f;
    hl[0] = hl[1] = hr[0] = hr[1] = acc_d = acc_r = pre_d = pre_r = cfb = 0.0f;
    quiet = QUIET;
}
