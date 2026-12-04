/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's drum machines, the sound (included by src/oss_voice.c, RECESS only; their knobs: recess/rcs_mach.c).
 *
 *   HATS      six squares at a hat's odd ratios (METAL: how far apart), or noise (METAL: grit), or three pairs moving
 *             each other (RING), or two sines (FM); NOISE mixed in; high-passed at COLOUR, a resonant band above it;
 *             a quick chick on top of DECAY's fall (ATTACK: softer, swelling in instead)
 *   SHAKER    grains (as Perry Cook's PhISEM): each stroke's energy falling over LENGTH, grains coming as often as the
 *             energy and GRAINS allow, each a short burst of noise; a ringing band for the beads (COLOUR, RESONANCE),
 *             a low one for the SHELL; SHAKES strokes, SPACING apart, the later ones softer by ACCENT
 *   CYMBALS   six squares at a cymbal's ratios (TYPE's), the wash: with noise, high-passed at COLOUR, SHIMMER beating
 *             them; three sines, the BELL; CHINA folded, falling a little; SIZE lower and longer
 *   SNARE     the skin: two (with RING, three) of a drum's modes, its pitch falling as it's hit (TENSION); the wires:
 *             noise between a low cut and COLOUR, over RATTLE; SNAP: the stick's click
 *   KICK      a sine falling DROP semitones over SPEED, shaped (SHAPE), held then cut (TIGHT); BOOM an octave under it;
 *             CLICK the beater
 *   CLAP      noise in a band (COLOUR, RESONANCE), CLAPS bursts SPREAD apart, then the TAIL; ROOM a darker one after
 *   TOM       a sine falling DROP over SPEED, two more of the skin's modes (RING), the head's slap (SKIN), CLICK
 *   PERC      a sine moved by another at RATIO (DEPTH, its own fall: SHAPE), falling DROP over SPEED, NOISE in a band
 * VELOCITY (S_VELO) moves more than the level: each machine harder hits brighter, snappier, a little longer.
 * The LAYER, on any lane (the classics too): BODY, NOISE, CLICK or METAL under the drum, its own envelope.
 *
 * The CPU: in fm1-emu's strict mode what a machine kit cost was mostly the flash cache fetching each machine's code
 * again every block. So HATS and CYMBALS share one loop (metal_run), KICK, TOM and PERC another (body_run), both in
 * .ram_text; each machine only sets up its block in flash. SNARE, SHAKER, CLAP, the LAYER and the lane's filter
 * (mach_out) run from the flash (in RAM they measured no better: the RAM went to the effects). */

static float gnote(float note) { return lerp_tab(OSS_G, 143u, note < 0.0f ? 0.0f : note > 143.0f ? 143.0f : note); }
static inline __attribute__((always_inline)) float sqw(float ph) { return ph < 0.5f ? 1.0f : -1.0f; }
static float uni_f(voice_t *v) { return rnd_f(v) * 0.5f + 0.5f; }
static uint32_t dk_at(float x) { return x < 0.0f ? 0u : x > 127.0f ? 127u : (uint32_t)x; }
#define WRAP(p) do { if ((p) >= 1.0f) { (p) -= 1.0f; if ((p) >= 1.0f) (p) -= (float)(uint32_t)(p); } } while (0)
#define CLICK_FALL 0.012f                               /* (a click's fall: ~2 ms) */

/* the state-variable filter (svf) with its coefficients worked out once a block: its divide was a sample's dearest
 * sum on the FM-1, and a machine has two or three of them. Kept in locals while a block runs */
typedef struct { float a1, a2, a3; } sk_t;
static inline __attribute__((always_inline)) sk_t sk_of(float g, float k)
{
    sk_t c;
    c.a1 = 1.0f / (1.0f + g * (g + k)); c.a2 = g * c.a1; c.a3 = g * c.a2;
    return c;
}
static inline __attribute__((always_inline)) float svk(float x, sk_t c, float *s1, float *s2, float *bp)
{
    float v3 = x - *s2, v1 = c.a1 * *s1 + c.a2 * v3, v2 = *s2 + c.a2 * *s1 + c.a3 * v3;
    *s1 = 2.0f * v1 - *s1; *s2 = 2.0f * v2 - *s2; *bp = v1;
    return v2;
}
/* for the loops kept in RAM (RAMCODE: no call out to the flash): noise, folding, a pitch's step, all in line */
static inline __attribute__((always_inline)) float rnd_i(uint32_t *s)
{
    *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5;
    return (float)(int32_t)*s * (1.0f / 2147483648.0f);
}
static inline __attribute__((always_inline)) float fold_i(float x)
{
    if (x > 1.0f) x = 2.0f - x;
    if (x < -1.0f) x = -2.0f - x;
    if (x > 1.0f) x = 2.0f - x;
    if (x < -1.0f) x = -2.0f - x;
    return x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x;
}
static inline __attribute__((always_inline)) float inc_i(float p)   /* inc_of, in line */
{
    uint32_t i;
    if (p <= 0.0f) return OSS_INC[0];
    if (p >= 127.0f) return OSS_INC[127];
    i = (uint32_t)p;
    return OSS_INC[i] + (OSS_INC[i + 1u] - OSS_INC[i]) * (p - (float)i);
}
static inline __attribute__((always_inline)) float gnote_i(float note)   /* gnote, in line */
{
    uint32_t i;
    if (note <= 0.0f) return OSS_G[0];
    if (note >= 143.0f) return OSS_G[143];
    i = (uint32_t)note;
    return OSS_G[i] + (OSS_G[i + 1u] - OSS_G[i]) * (note - (float)i);
}
static float sweep16(float x)                           /* x to the 16th: a falling envelope 16 samples on */
{
    x *= x; x *= x; x *= x;
    return x * x;
}
#define SWEEP_AT(i) (((i) & 15u) == 0u)                 /* (a falling pitch: worked out every 16 samples, straight between) */

static const float HAT_R[6] = {1.0f, 1.483f, 1.800f, 2.546f, 2.630f, 3.897f};
static const float CYM_R[4][6] = {{1.0f, 1.34f, 1.73f, 2.28f, 2.71f, 3.44f},     /* SPLASH */
                                  {1.0f, 1.48f, 2.09f, 2.76f, 3.31f, 4.17f},     /* BELL */
                                  {1.0f, 1.19f, 1.62f, 1.91f, 2.47f, 3.13f},     /* CHINA */
                                  {1.0f, 1.41f, 1.59f, 2.33f, 2.82f, 3.57f}};    /* RIDE */
static const float CYM_HZ[4] = {480.0f, 560.0f, 360.0f, 420.0f};
static const float PERC_R[12] = {0.5f, 1.0f, 1.41421f, 2.0f, 2.76f, 3.0f, 3.5f, 4.2f, 5.4f, 7.0f, 8.3f, 11.0f};

static void ly_start(voice_t *v, const uint8_t *q)
{
    v->ly[0] = v->ly[3] = v->ly[4] = v->ly[5] = 0.0f;
    v->ly[1] = q[D_LKIND] && q[D_LKIND] < LK_N && q[D_LLEVEL] ? 1.0f : 0.0f;
    v->ly[2] = 1.0f;
}
static void run_layer(voice_t *v, uint32_t n, const uint8_t *q, float *bus, float level)
{
    uint32_t i, kind = q[D_LKIND];
    float lv = (float)q[D_LLEVEL] * (1.0f / 127.0f) * level * 0.9f, tn = (float)q[D_LTUNE], cd, bp, inc, inc2;
    float a = v->ly[1], p0 = v->ly[0], s1 = v->ly[3], s2 = v->ly[4];
    sk_t c;
    if (a < 0.0004f || !kind || kind >= LK_N) { v->ly[1] = 0.0f; return; }
    cd = OSS_DECAY[kind == LK_CLICK ? q[D_LDECAY] / 4u : q[D_LDECAY]];
    if (v->choke) cd += 0.004f;
    switch (kind) {
    case LK_BODY:                                       /* a low sine, an octave falling to it fast */
        for (i = 0; i < n; ) {                          /* (its fall: each 16 samples, ~7 ms) */
            uint32_t e = i + 16u < n ? i + 16u : n;
            inc = inc_of(28.0f + tn * 0.5f + 12.0f * v->ly[2]);
            for (; i < e; i++) {
                p0 += inc; WRAP(p0);
                bus[i] += sine_i(p0) * a * lv;
                a -= a * cd;
            }
            v->ly[2] *= 0.83f;
        }
        break;
    case LK_NOISE:                                      /* noise in a band */
        c = sk_of(gnote(60.0f + tn * 0.55f), 1.0f);
        for (i = 0; i < n; i++) {
            svk(rnd_f(v), c, &s1, &s2, &bp);
            bus[i] += bp * 1.4f * a * lv;
            a -= a * cd;
        }
        break;
    case LK_CLICK: {                                    /* a click: its first sample, then a high burst */
        float lp, first = v->ly[2] > 0.5f ? 1.0f : 0.0f;
        c = sk_of(gnote(70.0f + tn * 0.5f), 1.4f);
        for (i = 0; i < n; i++) {
            float x = rnd_f(v);
            lp = svk(x, c, &s1, &s2, &bp);
            bus[i] += ((x - lp) * 0.8f + first) * a * lv;
            first = 0.0f;
            a -= a * cd;
        }
        v->ly[2] = 0.0f;
        break;
    }
    default: {                                          /* METAL: a sine moved by another at an odd ratio */
        float p5 = v->ly[5];
        inc = inc_of(72.0f + tn * 0.4f); inc2 = inc * 1.47f;
        for (i = 0; i < n; i++) {
            p5 += inc2; WRAP(p5);
            p0 += inc; WRAP(p0);
            bus[i] += sine_i(p0 + 0.6f * sine_i(p5)) * a * lv;
            a -= a * cd;
        }
        v->ly[5] = p5;
        break;
    }
    }
    v->ly[0] = p0; v->ly[1] = a; v->ly[3] = s1; v->ly[4] = s2;
}

/* ---- the machines: each writes n samples into y; 1 while it still sounds ---- */
/* ---- METAL: HATS and CYMBALS, one loop (in RAM: what the flash cache needn't fetch each block) ---- */
typedef struct {
    float inc[6], bi[3];                                /* the squares' steps (or RING's pairs, FM's two), the bell's */
    sk_t c2;                                            /* the band above the high pass */
    float tw, nw, fg, dry, wet;                         /* tone and noise in; the fold (0: none); after the band */
    float ga, gp, cd, pr, cb, ta, ita, bg, hold, fm;    /* envelopes' gains and falls, the attack's ramp, the bell, grit, FM */
    float c1n, c1p, dipk;                               /* the high pass's note, and how far the hit's sweep moves it; the dip */
    uint32_t type;                                      /* 0 squares, 1 noise held, 2 RING, 3 FM */
} metal_t;
RAMCODE static void metal_run(voice_t *v, uint32_t n, const metal_t *P, float *y)
{
    uint32_t i, k, type = P->type, nz = v->noise;
    float ph[6], inc[6], b0 = v->ph[6], b1 = v->ph[7], b2 = v->ms[4], hs = v->ms[2], hv = v->ms[3], fb = v->fb1;
    float ae = v->aenv, pe = v->penv, ne = v->nenv, clk = v->clock, f0 = v->f[0], f1 = v->f[1], f2 = v->f[2], f3 = v->f[3];
    float tw = P->tw, nw = P->nw, fg = P->fg, dry = P->dry, wet = P->wet, ga = P->ga, gp = P->gp, cd = P->cd, pr = P->pr;
    float cb = P->cb, ta = P->ta, ita = P->ita, bg = P->bg, hold = P->hold, fm = P->fm, bi0 = P->bi[0], bi1 = P->bi[1], bi2 = P->bi[2];
    float c1n = P->c1n, c1p = P->c1p, dipk = P->dipk;
    sk_t c2 = P->c2, c1 = c2;
    for (k = 0; k < 6u; k++) ph[k] = v->ph[k];
    for (i = 0; i < n; i++) {
        float tone = 0.0f, x, lp, bp, o;
        if (!(i & 15u)) {                               /* (each 16 samples: the hit's sweep of the high pass, the dip) */
            float dip = 1.0f - dipk * pe;
            c1 = sk_of(gnote_i(c1n + pe * c1p), 1.4f);
            for (k = 0; k < 6u; k++) inc[k] = P->inc[k] * dip;
        }
        switch (type) {
        case 1:                                         /* NOISE: held a few samples by METAL (grit) */
            if (hs <= 0.0f) { hv = rnd_i(&nz); hs = hold; }
            hs -= 1.0f; tone = hv; break;
        case 2:                                         /* RING: three pairs */
            for (k = 0; k < 6u; k++) { ph[k] += inc[k]; WRAP(ph[k]); }
            tone = (sqw(ph[0]) * sqw(ph[3]) + sqw(ph[1]) * sqw(ph[4]) + sqw(ph[2]) * sqw(ph[5])) * (1.0f / 3.0f); break;
        case 3: {                                       /* FM: a carrier high up, its modulator at an odd ratio */
            float t;
            ph[1] += inc[1]; WRAP(ph[1]); ph[0] += inc[0]; WRAP(ph[0]);
            t = sine_i(ph[1] + fb * 0.25f); fb = t;
            tone = sine_i(ph[0] + t * fm); break;
        }
        default:
            for (k = 0; k < 6u; k++) { ph[k] += inc[k]; WRAP(ph[k]); tone += sqw(ph[k]); }
            tone *= 1.0f / 6.0f; break;
        }
        x = type == 1u ? tone : tone * tw + rnd_i(&nz) * nw;
        if (fg > 0.0f) x = fold_i(x * fg);
        lp = svk(x, c1, &f0, &f1, &bp);
        x = x - lp - 1.4f * bp;                         /* (high-passed) */
        svk(x, c2, &f2, &f3, &bp);
        o = (x * dry + bp * wet) * (ae * ga + pe * gp);
        if (bg > 0.0f) {                                /* (CYMBALS' bell) */
            b0 += bi0; WRAP(b0); b1 += bi1; WRAP(b1); b2 += bi2; WRAP(b2);
            o += (sine_i(b0) + sine_i(b1) * 0.6f + sine_i(b2) * 0.35f) * bg * ne * (1.0f + pe * 0.5f);
        }
        if (clk < ta) o *= clk * ita;
        y[i] = o;
        ae -= ae * cd;
        pe -= pe * pr;
        ne -= ne * cb;
        clk += 1.0f;
    }
    for (k = 0; k < 6u; k++) v->ph[k] = ph[k];
    v->ph[6] = b0; v->ph[7] = b1; v->ms[4] = b2; v->ms[2] = hs; v->ms[3] = hv; v->fb1 = fb; v->noise = nz;
    v->aenv = ae; v->penv = pe; v->nenv = ne; v->clock = clk; v->f[0] = f0; v->f[1] = f1; v->f[2] = f2; v->f[3] = f3;
}

static __attribute__((noinline)) int m_hats(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t k;
    float me = (float)q[D_M1] * (1.0f / 127.0f), nz = (float)q[D_M2] * (1.0f / 127.0f), r = (float)q[D_M3] * (1.0f / 127.0f);
    float a = (float)q[D_M4] * (1.0f / 127.0f), c = (float)q[D_TONE] * (1.0f / 127.0f), bm = inc_of(57.0f + up) / inc_of(57.0f), chick, tg;
    metal_t P;
    P.type = q[D_M0] & 3u;
    P.hold = (float)(1u + (uint32_t)((float)q[D_M1] * (6.0f / 127.0f)));
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f + hd * 6.0f)];
    if (v->choke) P.cd += 0.004f;
    chick = (1.0f - a) * 0.5f * (1.0f + 0.5f * hd);
    P.ta = 1.0f + a * a * 880.0f; P.ita = 1.0f / P.ta;
    tg = P.type == 1u || P.type == 3u ? 1.0f : P.type == 2u ? 1.6f : 1.8f;   /* (each type about as loud) */
    P.c1n = 94.0f + c * 30.0f + hd * 8.0f; P.c1p = 6.0f; P.dipk = 0.0f;
    P.c2 = sk_of(gnote(99.0f + c * 30.0f + hd * 8.0f), 2.0f - r * 1.85f);
    P.tw = 1.0f - nz; P.nw = nz; P.fg = 0.0f; P.dry = 1.0f - 0.5f * r; P.wet = r * 1.6f;
    P.ga = tg; P.gp = chick * tg; P.pr = 0.0035f; P.cb = 0.0f; P.bg = 0.0f; P.fm = 1.0f + 2.5f * me;
    P.bi[0] = P.bi[1] = P.bi[2] = 0.0f;
    if (P.type == 2u) {                                 /* RING: three pairs */
        static const float RR[3] = {1.0f, 1.31f, 1.71f};
        for (k = 0; k < 3u; k++) { P.inc[k] = 380.0f * bm * RR[k] * (1.0f / 44100.0f); P.inc[k + 3u] = P.inc[k] * (1.37f + 1.2f * me); }
    } else if (P.type == 3u) {                          /* FM: a carrier high up, its modulator at an odd ratio */
        P.inc[0] = 2900.0f * bm * (1.0f / 44100.0f); P.inc[1] = P.inc[0] * (1.41f + 2.1f * me);
        for (k = 2; k < 6u; k++) P.inc[k] = 0.0f;
    } else for (k = 0; k < 6u; k++) P.inc[k] = 380.0f * bm * (1.0f + (HAT_R[k] - 1.0f) * (0.35f + 1.3f * me)) * (1.0f / 44100.0f);
    FAR(metal_run)(v, n, &P, y);
    return v->aenv > 0.0004f || v->penv * chick > 0.0004f;
}

static __attribute__((noinline)) int m_cymbals(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t k, type = q[D_M0] & 3u;
    float c = (float)q[D_TONE] * (1.0f / 127.0f), sz = (float)q[D_M1] * (1.0f / 127.0f), bl = (float)q[D_M2] * (1.0f / 127.0f);
    float wa = (float)q[D_M3] * (1.0f / 127.0f), shm = (float)q[D_M4] * (1.0f / 127.0f);
    float bm = inc_of(57.0f + up - sz * 12.0f) / inc_of(57.0f), base = CYM_HZ[type] * bm, lfo;
    metal_t P;
    P.type = 0u; P.hold = 1.0f; P.fm = 0.0f;
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f + sz * 15.0f + hd * 6.0f)];
    P.cb = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f + (type == 1u ? 15.0f : 5.0f) + sz * 10.0f)];
    if (v->choke) { P.cd += 0.004f; P.cb += 0.004f; }
    v->ms[0] += 5.3f * (float)n * (1.0f / 44100.0f); WRAP(v->ms[0]);   /* (SHIMMER's beat) */
    lfo = sine_i(v->ms[0]);
    P.ga = wa * (1.0f - shm * 0.35f * (0.5f + 0.5f * lfo)) * 1.6f; P.gp = 0.0f; P.pr = 0.0045f;
    P.bg = bl * 0.5f; P.ta = 22.0f; P.ita = 1.0f / 22.0f;
    P.tw = 1.0f; P.nw = 0.35f; P.fg = type == 2u ? 1.8f + 1.2f * (1.0f - c) : 0.0f; P.dry = 1.0f; P.wet = 0.5f;
    for (k = 0; k < 6u; k++) P.inc[k] = base * CYM_R[type][k] * (1.0f / 44100.0f) * (k == 1u || k == 4u ? 1.0f + shm * 0.006f * lfo : 1.0f);
    for (k = 0; k < 3u; k++) { static const float BR[3] = {1.0f, 2.32f, 3.81f}; P.bi[k] = base * (type == 1u ? 1.6f : 1.25f) * BR[k] * (1.0f / 44100.0f); }
    P.c1n = 92.0f + c * 32.0f + hd * 8.0f; P.c1p = 10.0f; P.dipk = type == 2u ? 0.03f : 0.0f;
    P.c2 = sk_of(gnote(99.0f + c * 30.0f), 0.6f);
    FAR(metal_run)(v, n, &P, y);
    return v->aenv * wa > 0.0004f || v->nenv * bl > 0.0004f;
}

static __attribute__((noinline)) int m_shaker(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i, ns = 1u + (q[D_M1] & 3u);
    float g = (float)q[D_M0] * (1.0f / 127.0f), c = (float)q[D_TONE] * (1.0f / 127.0f), sp = (float)q[D_M2] * (1.0f / 127.0f);
    float ac = (float)q[D_M3] * (1.0f / 127.0f), sh = (float)q[D_M4] * (1.0f / 127.0f), r = (float)q[D_M5] * (1.0f / 127.0f);
    float cde = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.63f)], p = (0.0015f + g * g * 0.35f) * (1.0f + 0.4f * hd);
    float gd = 0.95f - g * 0.1f, gap = (0.015f + sp * sp * 0.165f) * 44100.0f, bp, bp2, lp;
    float en = v->ms[0], gl = v->ms[1], nx = v->ms[2], st = v->ms[3], fol = v->ms[4], clk = v->clock;
    float f0 = v->f[0], f1 = v->f[1], f2 = v->f[2], f3 = v->f[3], wb = 1.2f + r, ws = sh * 0.6f, fl = 1.0f - ac * 0.7f;
    sk_t cb = sk_of(gnote(88.0f + c * 34.0f + hd * 5.0f + up * 0.5f), 1.6f - r * 1.45f), cs = sk_of(gnote(64.0f + c * 10.0f + up * 0.5f), 0.25f);
    /* (en the energy, gl the grains' level, nx the next stroke, st strokes, fol a follower of the sound) */
    if (v->choke) cde += 0.004f;
    if (p > 0.6f) p = 0.6f;
    for (i = 0; i < n; i++) {
        float exc, o;
        if (st < (float)ns && clk >= nx) {              /* the next stroke */
            en = (en > fl ? en : fl) * (0.9f + 0.2f * uni_f(v));
            st += 1.0f; nx += gap * (0.92f + 0.16f * uni_f(v));
        }
        if (uni_f(v) < p * en) gl += (0.3f + 0.7f * uni_f(v)) * (0.6f + 0.4f * en);
        exc = rnd_f(v) * gl;
        gl *= gd;
        lp = svk(exc, cb, &f0, &f1, &bp);
        svk(exc, cs, &f2, &f3, &bp2);
        o = bp * wb + (exc - lp) * 0.3f + bp2 * ws;
        y[i] = o * 0.7f;
        fol += ((o < 0.0f ? -o : o) - fol) * 0.01f;
        en -= en * cde;
        clk += 1.0f;
    }
    v->ms[0] = en; v->ms[1] = gl; v->ms[2] = nx; v->ms[3] = st; v->ms[4] = fol; v->clock = clk;
    v->f[0] = f0; v->f[1] = f1; v->f[2] = f2; v->f[3] = f3;
    v->aenv = en + gl + fol;                            /* (for the voice's loudness and its end) */
    return st < (float)ns || en > 0.001f || gl > 0.001f || fol > 0.0003f;
}

/* ---- SNARE (its loop in the flash: in RAM it measured no better, and the RAM went to the effects) ---- */
typedef struct { float f1, tw, rw, r3, rg, wg, sg, cd, c2, cn; sk_t ca, cl; } snare_t;
static void snare_run(voice_t *v, uint32_t n, const snare_t *P, float *y)
{
    uint32_t i, nz = v->noise;
    float p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], p3 = v->ph[3], tf = v->ms[0], md = v->ms[1], sn2 = v->ms[2];
    float ae = v->aenv, ne = v->nenv, clk = v->clock, s0 = v->f[0], s1 = v->f[1], s2 = v->f[2], s3 = v->f[3];
    float f1 = P->f1, tw = P->tw, rw = P->rw, r3 = P->r3, rg = P->rg, wg = P->wg, sg = P->sg, cd = P->cd, c2 = P->c2, cn = P->cn;
    float f4 = f1 * 4.0f, lp1, lp2, bp;
    sk_t ca = P->ca, cl = P->cl;
    for (i = 0; i < n; i++) {
        float f = f1 * (1.0f + tw * tf), body, wire, snap, w = rnd_i(&nz);
        p0 += f; WRAP(p0); p1 += f * 1.59f; WRAP(p1);
        body = sine_i(p0) * ae + sine_i(p1) * rw * md;
        if (rg > 0.05f) { p2 += f * 2.14f; WRAP(p2); body += sine_i(p2) * r3 * md; }
        lp1 = svk(w, ca, &s0, &s1, &bp);              /* (the wires: noise between a low cut and COLOUR) */
        lp2 = svk(lp1, cl, &s2, &s3, &bp);
        wire = (lp1 - lp2) * ne * wg * (clk < 44.0f ? clk * (1.0f / 44.0f) : 1.0f);
        p3 += f4; WRAP(p3);
        snap = (w * 0.7f + sine_i(p3) * 0.5f) * sn2 * sg;
        y[i] = (body * 0.9f + wire + snap) * 0.75f;
        ae -= ae * cd;
        md -= md * c2;
        ne -= ne * cn;
        tf -= tf * 0.0012f;
        sn2 -= sn2 * CLICK_FALL;
        clk += 1.0f;
    }
    v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2; v->ph[3] = p3; v->ms[0] = tf; v->ms[1] = md; v->ms[2] = sn2; v->noise = nz;
    v->aenv = ae; v->nenv = ne; v->clock = clk; v->f[0] = s0; v->f[1] = s1; v->f[2] = s2; v->f[3] = s3;
}
static __attribute__((noinline)) int m_snare(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    float sn = (float)q[D_M0] * (1.0f / 127.0f) * (1.0f + 0.4f * hd), sp = (float)q[D_SNAP] * (1.0f / 127.0f) * (1.0f + 0.6f * hd);
    float c = (float)q[D_TONE] * (1.0f / 127.0f);
    snare_t P;
    P.rg = (float)q[D_M3] * (1.0f / 127.0f);
    P.f1 = inc_of(54.0f + up); P.tw = (float)q[D_M1] * (1.0f / 127.0f) * 0.6f;
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.7f)]; P.c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.5f + P.rg * 50.0f)];
    P.cn = OSS_DECAY[dk_at((float)q[D_M2] * 0.8f + hd * 5.0f)];
    if (v->choke) { P.cd += 0.004f; P.cn += 0.004f; P.c2 += 0.004f; }
    P.rw = 0.35f + 0.4f * P.rg; P.r3 = P.rg * 0.5f; P.wg = sn * 1.2f; P.sg = sp * 1.3f;
    P.ca = sk_of(gnote(100.0f + c * 30.0f + hd * 8.0f), 1.2f); P.cl = sk_of(gnote(70.0f), 1.4f);
    snare_run(v, n, &P, y);
    return v->aenv > 0.0004f || v->nenv * sn > 0.0004f || v->ms[1] > 0.0004f || v->ms[2] > 0.001f;
}

/* ---- BODY: KICK, TOM and PERC, one loop (in RAM too): a sine falling DROP semitones (its step worked out every 16
 * samples, straight between), moved by a second (PERC's FM) or with modes beside it, shaped; noise in a band, a click ---- */
typedef struct {
    float base, dr, cp, c16;                            /* the fall: from base + dr (semitones), by cp a sample */
    float r1, i1, r2, fmd, cm;                          /* the second sine: at r1 x (+ i1 steady); the third at r2; FM depth, its fall */
    float gs, ga, ta, ita, w1, w2;                      /* shaping (0: none), the body's gain, its ramp in; the modes' */
    sk_t cn;                                            /* the noise's band */
    float a2, a3, a4, a5, rs;                           /* noise: band x a2 (falling by rs); white x a3, low x a4, a first-sample click a5 */
    float cd, c2, hold;                                 /* the body's fall (after hold), the modes' */
} body_t;
RAMCODE static void body_run(voice_t *v, uint32_t n, const body_t *P, float *y)
{
    uint32_t i, nz = v->noise;
    float p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], sw = v->ms[0], sl = v->ms[1], cl = v->ms[2], de = v->ms[3];
    float ae = v->aenv, ne = v->nenv, clk = v->clock, s0 = v->f[0], s1 = v->f[1], fa = 0.0f, df = 0.0f, bp;
    float base = P->base, dr = P->dr, cp = P->cp, c16 = P->c16, r1 = P->r1, i1 = P->i1, r2 = P->r2, fmd = P->fmd, cm = P->cm;
    float gs = P->gs, ga = P->ga, ta = P->ta, ita = P->ita, w1 = P->w1, w2 = P->w2, a2 = P->a2, a3 = P->a3, a4 = P->a4;
    float a5 = P->a5, rs = P->rs, cd = P->cd, c2 = P->c2, hold = P->hold;
    sk_t cn = P->cn;
    for (i = 0; i < n; i++) {
        float f, m1, x, o, w, lp;
        if (SWEEP_AT(i)) { float fb = inc_i(base + dr * sw * c16); fa = i ? fa : inc_i(base + dr * sw); df = (fb - fa) * (1.0f / 16.0f); }
        f = fa; fa += df;
        p0 += f; WRAP(p0);
        p1 += f * r1 + i1; WRAP(p1);
        m1 = sine_i(p1);
        x = sine_i(p0 + m1 * fmd * de);
        if (gs > 0.0f) x = softclip(x * gs);
        o = x * ga * ae;
        if (clk < ta) o *= clk * ita;
        if (w2 > 0.0f) { p2 += f * r2; WRAP(p2); o += (m1 * w1 + sine_i(p2) * w2) * ne; }
        else o += m1 * w1 * ne;
        w = rnd_i(&nz);
        lp = svk(w, cn, &s0, &s1, &bp);
        o += bp * a2 * sl + (w * a3 + lp * a4 + (clk < 1.0f ? a5 : 0.0f)) * cl;
        y[i] = o;
        if (clk >= hold) ae -= ae * cd;
        ne -= ne * c2;
        sw -= sw * cp;
        de -= de * cm;
        sl -= sl * rs;
        cl -= cl * CLICK_FALL;
        clk += 1.0f;
    }
    v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2; v->ms[0] = sw; v->ms[1] = sl; v->ms[2] = cl; v->ms[3] = de; v->noise = nz;
    v->aenv = ae; v->nenv = ne; v->clock = clk; v->f[0] = s0; v->f[1] = s1;
}
static void body_zero(body_t *P)
{
    P->r1 = P->i1 = P->r2 = P->fmd = P->cm = P->gs = P->ta = P->ita = P->w1 = P->w2 = 0.0f;
    P->a2 = P->a3 = P->a4 = P->a5 = P->rs = P->c2 = P->hold = 0.0f;
}

static __attribute__((noinline)) int m_kick(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    float spd = (float)q[D_M1] * (1.0f / 127.0f), ck = (float)q[D_SNAP] * (1.0f / 127.0f) * (1.0f + 0.6f * hd);
    float sh = (float)q[D_M2] * (1.0f / 127.0f), bm = (float)q[D_M3] * (1.0f / 127.0f), tg = (float)q[D_M4] * (1.0f / 127.0f);
    body_t P;
    body_zero(&P);
    P.base = 31.0f + up; P.dr = (float)q[D_M0] * (48.0f / 127.0f) + hd * 4.0f;
    P.cp = OSS_DECAY[dk_at((1.0f - spd) * 40.0f)]; P.c16 = sweep16(1.0f - P.cp);
    P.cd = OSS_DECAY[q[D_DECAY]] * (1.0f + 3.0f * tg); P.c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f + 15.0f)];
    if (v->choke) { P.cd += 0.004f; P.c2 += 0.004f; }
    P.hold = tg * 0.06f * 44100.0f;
    P.i1 = inc_of(P.base - 12.0f);                      /* (BOOM: steady, an octave under) */
    P.gs = 1.0f + sh * 5.0f; P.ga = 0.9f / (1.0f + sh * 0.6f); P.w1 = bm * 0.7f;
    P.cn = sk_of(gnote(100.0f), 1.4f); P.a3 = 0.6f * ck; P.a4 = -0.6f * ck; P.a5 = ck;   /* (CLICK: the noise high-passed, a first sample) */
    FAR(body_run)(v, n, &P, y);
    return v->aenv > 0.0004f || v->nenv * bm > 0.0004f;
}

static __attribute__((noinline)) int m_clap(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i, nc = 1u + (q[D_M0] < 6u ? q[D_M0] : 5u);
    float c = (float)q[D_TONE] * (1.0f / 127.0f), gap = (3.0f + (float)q[D_M1] * (22.0f / 127.0f)) * 44.1f, tl = (float)q[D_M2] * (1.0f / 127.0f);
    float r = (float)q[D_M3] * (1.0f / 127.0f), rm = (float)q[D_M4] * (1.0f / 127.0f), cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f)];
    float cr = OSS_DECAY[dk_at((float)q[D_DECAY] + 20.0f)], bp, lp;
    float be = v->ms[0], nb = v->ms[1], nx = v->ms[2], rl = v->ms[3], rf = v->ms[4], ae = v->aenv, clk = v->clock;
    float s0 = v->f[0], s1 = v->f[1], s2 = v->f[2], s3 = v->f[3], wb = 1.4f + r, tt = tl * 0.9f, rg = rm * 0.6f;
    sk_t cg = sk_of(gnote(84.0f + c * 30.0f + up + hd * 5.0f), 1.5f - r * 1.3f), cr2 = sk_of(gnote(76.0f + c * 10.0f + up), 1.4f);
    /* (be the burst's envelope, nb bursts begun, nx the next, rl the room's level, rf its fall) */
    if (v->choke) { cd += 0.004f; cr += 0.004f; }
    for (i = 0; i < n; i++) {
        float nz = rnd_f(v), o;
        if (nb < (float)nc && clk >= nx) {
            nb += 1.0f; be = 0.8f + 0.2f * uni_f(v);
            nx += gap * (0.8f + 0.4f * uni_f(v));
            if (nb >= (float)nc) ae = 1.0f;             /* (the last: its tail) */
        }
        svk(nz, cg, &s0, &s1, &bp);
        o = bp * wb * (be + ae * tt);
        lp = svk(nz, cr2, &s2, &s3, &bp);
        rl += (0.9f * rf - rl) * 0.004f;
        o += lp * rl * rg;
        y[i] = o * 0.8f;
        be -= be * 0.0075f;
        ae -= ae * cd;
        rf -= rf * cr;
        clk += 1.0f;
    }
    v->ms[0] = be; v->ms[1] = nb; v->ms[2] = nx; v->ms[3] = rl; v->ms[4] = rf; v->aenv = ae; v->clock = clk;
    v->f[0] = s0; v->f[1] = s1; v->f[2] = s2; v->f[3] = s3;
    return nb < (float)nc || be > 0.001f || ae * tl > 0.0004f || rl * rm > 0.0004f || rf * rm > 0.0004f;
}

static __attribute__((noinline)) int m_tom(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    float spd = (float)q[D_M1] * (1.0f / 127.0f), sk = (float)q[D_M2] * (1.0f / 127.0f) * (1.0f + 0.5f * hd);
    float sh = (float)q[D_M3] * (1.0f / 127.0f), rg = (float)q[D_M4] * (1.0f / 127.0f), ck = (float)q[D_SNAP] * (1.0f / 127.0f);
    body_t P;
    body_zero(&P);
    P.base = 43.0f + up; P.dr = (float)q[D_M0] * (24.0f / 127.0f) + hd * 2.0f;
    P.cp = OSS_DECAY[dk_at((1.0f - spd) * 45.0f)]; P.c16 = sweep16(1.0f - P.cp);
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f)]; P.c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.6f)];
    if (v->choke) { P.cd += 0.004f; P.c2 += 0.004f; }
    P.r1 = 1.59f; P.r2 = 2.14f; P.w1 = 0.5f * rg * 0.8f; P.w2 = 0.35f * rg * 0.8f;   /* (RING: two more of the skin's modes) */
    P.gs = 1.0f + sh * 4.0f; P.ga = 0.8f / (1.0f + sh * 0.6f);
    P.cn = sk_of(gnote(P.base + 36.0f), 1.0f); P.a2 = sk * 0.8f; P.rs = 0.0028f; P.a3 = ck * 0.5f;   /* (SKIN, CLICK) */
    FAR(body_run)(v, n, &P, y);
    return v->aenv > 0.0004f || v->nenv * rg > 0.0004f;
}

static __attribute__((noinline)) int m_perc(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    float spd = (float)q[D_M3] * (1.0f / 127.0f), sh = (float)q[D_M5] * (1.0f / 127.0f);
    body_t P;
    body_zero(&P);
    P.base = 69.0f + up; P.dr = (float)q[D_M2] * (24.0f / 127.0f);
    P.cp = OSS_DECAY[dk_at((1.0f - spd) * 40.0f)]; P.c16 = sweep16(1.0f - P.cp);
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f)];
    if (v->choke) P.cd += 0.004f;
    P.r1 = PERC_R[q[D_M0] < 12u ? q[D_M0] : 11u];      /* (RATIO, DEPTH falling by SHAPE) */
    P.fmd = (float)q[D_M1] * (1.0f / 127.0f) * 3.0f * (1.0f + 0.5f * hd); P.cm = OSS_DECAY[dk_at(sh * 110.0f)];
    P.ga = 0.75f; P.ta = 13.0f; P.ita = 1.0f / 13.0f;
    P.cn = sk_of(gnote(P.base + 24.0f), 1.2f); P.a2 = (float)q[D_M4] * (1.0f / 127.0f) * 0.9f; P.rs = 0.0035f;   /* (NOISE) */
    FAR(body_run)(v, n, &P, y);
    return v->aenv > 0.0004f;
}

/* a machine's block into the lane's bus: the choke's cut, the lane's filter, its level */
typedef struct { sk_t cf; float fk, level; uint32_t ft; } mout_t;   /* (ft 3: no filter) */
static void mach_out(voice_t *v, uint32_t n, const mout_t *P, float *yb, float *bus)
{
    uint32_t i, ft = P->ft;
    float l1 = v->lf1, l2 = v->lf2, fbp, cph = v->cph, fk = P->fk, level = P->level;
    sk_t cf = P->cf;
    if (v->choke) for (i = 0; i < n; i++) { cph -= cph * 0.004f; yb[i] *= cph; }   /* (cut: gone in ~10 ms) */
    if (ft < 3u) for (i = 0; i < n; i++) {
        float lo = svk(yb[i], cf, &l1, &l2, &fbp);
        yb[i] = ft == 0u ? lo : ft == 1u ? yb[i] - lo - fk * fbp : fbp * fk;
    }
    for (i = 0; i < n; i++) bus[i] += yb[i] * level;
    v->lf1 = l1; v->lf2 = l2; v->cph = cph;
}

static void run_machine(voice_t *v, uint32_t n, const uint8_t *q, float *bus)
{
    uint32_t k, m = (uint32_t)(q[D_DRUM] - DR_MHATS) % NMACH;
    float yb[BLK], level, up, hd;
    int alive;
    up = semis(q[S_TUNE]) + semis(q[D_TUNE]) + v->pofs + (float)v->note - 48.0f;
    if (m == 1u || m == 5u) up = semis(q[S_TUNE]) + v->pofs + (float)v->note - 48.0f + (m == 5u ? semis(q[D_TUNE]) * 0.5f : 0.0f);
    hd = (v->vel - 0.6f) * 2.5f * (float)q[S_VELO] * (1.0f / 127.0f);   /* (how much harder than usual: -1 .. 1) */
    hd = hd < -1.0f ? -1.0f : hd > 1.0f ? 1.0f : hd;
    if (v->fresh) {
        v->fresh = 0;
        v->astage = 1u; v->aenv = 1.0f; v->penv = 1.0f; v->nenv = 1.0f; v->clock = 0.0f; v->choke = 0; v->cph = 1.0f;
        for (k = 0; k < 8u; k++) { v->ph[k] = 0.0f; v->ms[k] = 0.0f; }
        v->f[0] = v->f[1] = v->f[2] = v->f[3] = 0.0f;
        v->fb1 = v->fb2 = 0.0f;
        v->lf1 = v->lf2 = 0.0f;
        if (m == 3u || m == 4u || m == 6u || m == 7u)   /* (the pitch's fall from the top; the snare's ring and snap; */
            v->ms[0] = v->ms[1] = v->ms[2] = 1.0f;     /*  the body's noise and click) */
        if (m == 4u || m == 6u || m == 7u) v->ms[3] = 1.0f;   /* (PERC's depth) */
        if (m == 5u) v->ms[4] = 1.0f;                   /* (the clap's room) */
        if (m == 5u) v->aenv = 0.0f;                    /* (no tail before the last burst) */
        ly_start(v, q);
    }
    if (!v->astage) return;
    level = level_of(v, q) * 0.8f;
    switch (m) {
    case 0: alive = m_hats(v, n, q, up, hd, yb); break;
    case 1: alive = m_shaker(v, n, q, up, hd, yb); break;
    case 2: alive = m_cymbals(v, n, q, up, hd, yb); break;
    case 3: alive = m_snare(v, n, q, up, hd, yb); break;
    case 4: alive = m_kick(v, n, q, up, hd, yb); break;
    case 5: alive = m_clap(v, n, q, up, hd, yb); break;
    case 6: alive = m_tom(v, n, q, up, hd, yb); break;
    default: alive = m_perc(v, n, q, up, hd, yb); break;
    }
    {                                                   /* the choke's cut, the lane's filter (low, high, band; fully open: none) */
        uint32_t ft = q[D_FTYPE] % 3u, fc = q[D_CUTOFF];
        mout_t P;
        P.ft = !(ft == 0u && fc >= 127u) && !(ft == 1u && fc == 0u) ? ft : 3u;
        P.fk = 2.0f - (float)q[D_RESO] * (1.85f / 127.0f);
        P.cf = sk_of(lerp_tab(OSS_G, 143u, 24.0f + (float)fc * 0.88f), P.fk);
        P.level = level;
        mach_out(v, n, &P, yb, bus);
    }
    run_layer(v, n, q, bus, level);
    for (k = 0; k < 4u; k++) if (!(v->f[k] < 50.0f && v->f[k] > -50.0f)) v->f[0] = v->f[1] = v->f[2] = v->f[3] = 0.0f;
    if (!(v->lf1 < 50.0f && v->lf1 > -50.0f) || !(v->lf2 < 50.0f && v->lf2 > -50.0f)) v->lf1 = v->lf2 = 0.0f;
    if (!(v->ly[3] < 50.0f && v->ly[3] > -50.0f) || !(v->ly[4] < 50.0f && v->ly[4] > -50.0f)) v->ly[3] = v->ly[4] = 0.0f;
    if (!(v->fb1 < 2.0f && v->fb1 > -2.0f)) v->fb1 = 0.0f;
    if ((!alive && v->ly[1] < 0.0004f) || (v->choke && v->cph < 0.0005f)) v->astage = 0;
}

/* how much of the voices' room a lane's sound takes (a classic drum 4): what lane_room counts. Measured in fm1-emu's
 * strict mode, 16 lanes of one sound, long: a classic's voice ~5 % of a block, KICK, SHAKER, CLAP, PERC ~3.7, HATS
 * 5.2, SNARE and TOM ~5.6, CYMBALS ~8 */
static uint32_t drum_weight(const uint8_t *s)
{
    static const uint8_t W[NMACH] = {4, 3, 6, 5, 3, 3, 5, 3};   /* HATS SHAKER CYMBALS SNARE KICK CLAP TOM PERC */
    uint32_t w = IS_MACH(s[D_DRUM]) ? W[s[D_DRUM] - DR_MHATS] : 4u;
    return w + (s[D_LKIND] && s[D_LKIND] < LK_N && s[D_LLEVEL] ? 1u : 0u);
}
