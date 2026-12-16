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
 *             noise between a low cut and COLOUR, over RATTLE; SNAP: the stick's click. REVERSE all of it swelling then
 *             cut, CHIP a square and one bit of noise, BRUSH the wires swept in, RIMSHOT the rim's two tones on it
 *   KICK      a sine falling DROP semitones over SPEED, shaped (SHAPE), held then cut (TIGHT); BOOM an octave under it;
 *             CLICK the beater. SYNC a sine synced to it, HARD clipped, RUMBLE low noise rolling in after, CHIP a 4-bit
 *             triangle or square in steps. CHARACTER: each MODEL's own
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
static const float CYM_R[8][6] = {{1.0f, 1.34f, 1.73f, 2.28f, 2.71f, 3.44f},     /* SPLASH */
                                  {1.0f, 1.48f, 2.09f, 2.76f, 3.31f, 4.17f},     /* BELL */
                                  {1.0f, 1.19f, 1.62f, 1.91f, 2.47f, 3.13f},     /* CHINA */
                                  {1.0f, 1.41f, 1.59f, 2.33f, 2.82f, 3.57f},     /* RIDE */
                                  {1.0f, 1.17f, 1.47f, 1.73f, 2.13f, 2.66f},     /* CRASH: dense */
                                  {1.0f, 1.52f, 2.0f, 2.75f, 3.45f, 4.3f},       /* GONG: low, wide */
                                  {1.0f, 1.41f, 1.73f, 2.13f, 2.66f, 3.17f},     /* SIZZLE: a ride, its rivets' hiss */
                                  {1.0f, 1.08f, 1.61f, 1.79f, 2.43f, 3.31f}};    /* TRASH: beating, folded */
static const float CYM_HZ[8] = {480.0f, 560.0f, 360.0f, 420.0f, 520.0f, 150.0f, 440.0f, 470.0f};
static const float CYM_NW[8] = {0.35f, 0.35f, 0.35f, 0.35f, 0.55f, 0.12f, 0.85f, 0.45f};   /* (each type's hiss) */
static const float CYM_DK[8] = {0.0f, 0.0f, 0.0f, 0.0f, 6.0f, 12.0f, 8.0f, -8.0f};       /* (and how much longer) */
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
    float gt, ct, pw;                                   /* TAIL: a slower second fade's gain, its fall; PULSE's width */
    uint32_t type;                                      /* 0 squares, 1 noise held, 2 RING, 3 FM, 4 CHIP, 5 BELL, 6 PULSE, 7 GLASS */
} metal_t;
static inline __attribute__((always_inline)) void metal_loop(voice_t *v, uint32_t n, const metal_t *P, float *y, uint32_t newer)
{
    uint32_t i, k, type = P->type, nz = v->noise;
    float ph[6], inc[6], b0 = v->ph[6], b1 = v->ph[7], b2 = v->ms[4], hs = v->ms[2], hv = v->ms[3], fb = v->fb1;
    float ae = v->aenv, pe = v->penv, ne = v->nenv, clk = v->clock, f0 = v->f[0], f1 = v->f[1], f2 = v->f[2], f3 = v->f[3];
    float tw = P->tw, nw = P->nw, fg = P->fg, dry = P->dry, wet = P->wet, ga = P->ga, gp = P->gp, cd = P->cd, pr = P->pr;
    float cb = P->cb, ta = P->ta, ita = P->ita, bg = P->bg, hold = P->hold, fm = P->fm, bi0 = P->bi[0], bi1 = P->bi[1], bi2 = P->bi[2];
    float c1n = P->c1n, c1p = P->c1p, dipk = P->dipk, te = v->ms[5], gt = P->gt, ct = P->ct, pw = P->pw;
    sk_t c2 = P->c2, c1 = c2;
    for (k = 0; k < 6u; k++) ph[k] = v->ph[k];
    for (i = 0; i < n; i++) {
        float tone = 0.0f, x, lp, bp, o;
        if (!(i & 15u)) {                               /* (each 16 samples: the hit's sweep of the high pass, the dip) */
            float dip = 1.0f - dipk * pe;
            c1 = sk_of(gnote_i(c1n + pe * c1p), 1.4f);
            for (k = 0; k < 6u; k++) inc[k] = P->inc[k] * dip;
        }
        if (!newer) switch (type) {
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
        } else switch (type) {                          /* (HATS' newer TYPEs: metal_run2, in the flash) */
        case 4:                                         /* CHIP: two squares crossed, flipped by a held bit of noise */
            ph[0] += inc[0]; WRAP(ph[0]); ph[1] += inc[1]; WRAP(ph[1]);
            if (hs <= 0.0f) { hv = rnd_i(&nz) < 0.0f ? -1.0f : 1.0f; hs = hold; }
            hs -= 1.0f; tone = sqw(ph[0]) * sqw(ph[1]) * hv; break;
        case 5:                                         /* BELL: three sines, a bell's partials */
            for (k = 0; k < 3u; k++) { ph[k] += inc[k]; WRAP(ph[k]); }
            tone = (sine_i(ph[0]) + sine_i(ph[1]) * 0.7f + sine_i(ph[2]) * 0.5f) * (1.0f / 2.2f); break;
        case 6:                                         /* PULSE: six narrow pulses */
            for (k = 0; k < 6u; k++) { ph[k] += inc[k]; WRAP(ph[k]); tone += ph[k] < pw ? 1.0f : 0.0f; }
            tone = (tone * (1.0f / 6.0f) - pw) * 2.5f; break;
        default:                                        /* GLASS: two pairs of sines, each pair multiplied */
            for (k = 0; k < 4u; k++) { ph[k] += inc[k]; WRAP(ph[k]); }
            tone = (sine_i(ph[0]) * sine_i(ph[1]) + sine_i(ph[2]) * sine_i(ph[3])) * 0.7f; break;
        }
        x = !newer && type == 1u ? tone : tone * tw + rnd_i(&nz) * nw;
        if (fg > 0.0f) x = fold_i(x * fg);
        lp = svk(x, c1, &f0, &f1, &bp);
        x = x - lp - 1.4f * bp;                         /* (high-passed) */
        svk(x, c2, &f2, &f3, &bp);
        o = ae * ga + pe * gp;
        if (gt > 0.0f) { o += te * gt; te -= te * ct; } /* (TAIL) */
        o *= x * dry + bp * wet;
        if (!newer && bg > 0.0f) {                      /* (CYMBALS' bell) */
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
    v->ms[5] = te;
    v->ph[6] = b0; v->ph[7] = b1; v->ms[4] = b2; v->ms[2] = hs; v->ms[3] = hv; v->fb1 = fb; v->noise = nz;
    v->aenv = ae; v->penv = pe; v->nenv = ne; v->clock = clk; v->f[0] = f0; v->f[1] = f1; v->f[2] = f2; v->f[3] = f3;
}
RAMCODE static void metal_run(voice_t *v, uint32_t n, const metal_t *P, float *y) { metal_loop(v, n, P, y, 0u); }
static void metal_run2(voice_t *v, uint32_t n, const metal_t *P, float *y) { metal_loop(v, n, P, y, 1u); }   /* (CHIP, BELL,
                                                         * PULSE, GLASS: the RAM had no room for them) */

static __attribute__((noinline)) int m_hats(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y, const float *mul)
{                                                       /* (mul: MUTANT HATS' tones each moved its own way; 0: none) */
    uint32_t k;
    float me = (float)q[D_M1] * (1.0f / 127.0f), nz = (float)q[D_M2] * (1.0f / 127.0f), r = (float)q[D_M3] * (1.0f / 127.0f);
    float a = (float)q[D_M4] * (1.0f / 127.0f), c = (float)q[D_TONE] * (1.0f / 127.0f), bm = inc_of(57.0f + up) / inc_of(57.0f), chick, tg;
    float ch = (float)q[D_M6] * (1.0f / 127.0f), tl = (float)q[D_M7] * (1.0f / 127.0f), gr = (float)q[D_M8] * (1.0f / 127.0f);
    float sw = (float)q[D_M9] * (1.0f / 127.0f);
    metal_t P;
    P.type = q[D_M0] & 7u;
    P.hold = (float)(1u + (uint32_t)((float)q[D_M1] * (6.0f / 127.0f)));
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f + hd * 6.0f)];
    P.ct = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f + 22.0f + tl * 20.0f + hd * 6.0f)];   /* (TAIL: slower) */
    if (v->choke) { P.cd += 0.004f; P.ct += 0.004f; }
    chick = (1.0f - a) * 0.5f * (1.0f + 0.5f * hd) * (1.0f + ch * 1.4f);   /* (CHICK: louder and longer) */
    P.ta = 1.0f + a * a * 880.0f; P.ita = 1.0f / P.ta;
    tg = P.type == 1u || P.type == 3u ? 1.0f : P.type == 2u ? 1.6f : P.type == 4u ? 0.8f : P.type == 5u ? 1.3f
       : P.type == 7u ? 1.5f : 1.8f;                    /* (each type about as loud) */
    P.c1n = P.type == 5u ? 80.0f + c * 24.0f + hd * 3.0f : P.type == 7u ? 84.0f + c * 26.0f + hd * 4.0f   /* (BELL, GLASS: */
          : 94.0f + c * 30.0f + hd * 8.0f;              /*  their tones lower, kept) */
    P.c1p = 6.0f + sw * 30.0f; P.dipk = sw * 0.06f;     /* (SWEEP) */
    P.c2 = sk_of(gnote(99.0f + c * 30.0f + hd * 8.0f), 2.0f - r * 1.85f);
    P.tw = 1.0f - nz; P.nw = nz; P.fg = gr > 0.0f ? 1.0f + gr * 5.0f : 0.0f; P.dry = 1.0f - 0.5f * r; P.wet = r * 1.6f;
    P.ga = tg; P.gp = chick * tg; P.pr = 0.0035f / (1.0f + ch * 3.0f); P.cb = 0.0f; P.bg = 0.0f; P.fm = 1.0f + 2.5f * me;
    P.gt = tl * 0.4f * tg; P.pw = 0.05f + me * 0.3f;
    P.bi[0] = P.bi[1] = P.bi[2] = 0.0f;
    for (k = 0; k < 6u; k++) P.inc[k] = 0.0f;
    if (P.type == 2u) {                                 /* RING: three pairs */
        static const float RR[3] = {1.0f, 1.31f, 1.71f};
        for (k = 0; k < 3u; k++) { P.inc[k] = 380.0f * bm * RR[k] * (1.0f / 44100.0f); P.inc[k + 3u] = P.inc[k] * (1.37f + 1.2f * me); }
    } else if (P.type == 3u) {                          /* FM: a carrier high up, its modulator at an odd ratio */
        P.inc[0] = 2900.0f * bm * (1.0f / 44100.0f); P.inc[1] = P.inc[0] * (1.41f + 2.1f * me);
    } else if (P.type == 4u) {                          /* CHIP: METAL lowers the noise's rate (crunchier) */
        P.inc[0] = 1180.0f * bm * (1.0f / 44100.0f); P.inc[1] = P.inc[0] * 1.47f;
        P.hold = 1.0f + (float)(uint32_t)(me * 14.0f);
    } else if (P.type == 5u) {                          /* BELL: METAL spreads its partials */
        P.inc[0] = 2000.0f * bm * (1.0f / 44100.0f); P.inc[1] = P.inc[0] * (2.32f + me * 0.8f); P.inc[2] = P.inc[0] * (4.25f + me * 1.6f);
    } else if (P.type == 7u) {                          /* GLASS: METAL spreads each pair */
        P.inc[0] = 2600.0f * bm * (1.0f / 44100.0f); P.inc[1] = P.inc[0] * (1.41f + me * 1.2f);
        P.inc[2] = P.inc[0] * 1.73f; P.inc[3] = P.inc[2] * (1.19f + me * 0.9f);
    } else for (k = 0; k < 6u; k++)                     /* (METAL's squares, and PULSE's: METAL their width there) */
        P.inc[k] = 380.0f * bm * (1.0f + (HAT_R[k] - 1.0f) * (P.type == 6u ? 0.87f : 0.35f + 1.3f * me)) * (1.0f / 44100.0f);
    if (mul) for (k = 1; k < 6u; k++) P.inc[k] *= mul[k];
    if (P.type >= 4u) metal_run2(v, n, &P, y);
    else FAR(metal_run)(v, n, &P, y);
    return v->aenv > 0.0004f || v->penv * chick > 0.0004f || v->ms[5] * P.gt > 0.0004f;
}

static __attribute__((noinline)) int m_cymbals(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t k, type = q[D_M0] & 7u;
    float c = (float)q[D_TONE] * (1.0f / 127.0f), sz = (float)q[D_M1] * (1.0f / 127.0f), bl = (float)q[D_M2] * (1.0f / 127.0f);
    float wa = (float)q[D_M3] * (1.0f / 127.0f), shm = (float)q[D_M4] * (1.0f / 127.0f);
    float st = (float)q[D_M6] * (1.0f / 127.0f), tl = (float)q[D_M7] * (1.0f / 127.0f), gr = (float)q[D_M8] * (1.0f / 127.0f);
    float dp = (float)q[D_M9] * (1.0f / 127.0f), dk = CYM_DK[type];
    float bm = inc_of(57.0f + up - sz * 12.0f) / inc_of(57.0f), base = CYM_HZ[type] * bm, lfo;
    metal_t P;
    P.type = 0u; P.hold = 1.0f; P.fm = 0.0f; P.pw = 0.0f;
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f + sz * 15.0f + hd * 6.0f + dk)];
    P.cb = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f + (type == 1u ? 15.0f : 5.0f) + sz * 10.0f + dk)];
    P.ct = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f + sz * 15.0f + 12.0f + tl * 14.0f + dk)];   /* (TAIL: slower) */
    if (v->choke) { P.cd += 0.004f; P.cb += 0.004f; P.ct += 0.004f; }
    v->ms[0] += 5.3f * (float)n * (1.0f / 44100.0f); WRAP(v->ms[0]);   /* (SHIMMER's beat) */
    lfo = sine_i(v->ms[0]);
    P.ga = wa * (1.0f - shm * 0.35f * (0.5f + 0.5f * lfo)) * 1.6f; P.gp = st * 0.9f * (1.0f + 0.5f * hd); P.pr = 0.0045f;   /* (STICK) */
    P.gt = tl * 0.35f * wa * 1.6f;
    if (type == 5u) { P.ga *= 0.7f; P.gt *= 0.7f; P.gp *= 0.7f; }   /* (GONG: its low end let through) */
    P.bg = bl * 0.5f; P.ta = type == 4u ? 6.0f : 22.0f; P.ita = 1.0f / P.ta;
    P.tw = 1.0f; P.nw = CYM_NW[type]; P.dry = 1.0f; P.wet = 0.5f;
    P.fg = type == 2u ? 1.8f + 1.2f * (1.0f - c) : type == 7u ? 2.4f + 1.4f * (1.0f - c) : 0.0f;
    if (gr > 0.0f) P.fg = (P.fg > 0.0f ? P.fg : 1.0f) + gr * 4.0f;   /* (GRIT, on any) */
    for (k = 0; k < 6u; k++) P.inc[k] = base * CYM_R[type][k] * (1.0f / 44100.0f) * (k == 1u || k == 4u ? 1.0f + shm * 0.006f * lfo : 1.0f);
    for (k = 0; k < 3u; k++) {
        static const float BR[3] = {1.0f, 2.32f, 3.81f};
        P.bi[k] = base * (type == 1u ? 1.6f : type == 5u ? 2.1f : 1.25f) * BR[k] * (1.0f / 44100.0f);
    }
    P.c1n = type == 5u ? 50.0f + c * 24.0f + hd * 6.0f : 92.0f + c * 32.0f + hd * 8.0f; P.c1p = 10.0f;   /* (GONG: low) */
    P.dipk = (type == 2u ? 0.03f : type == 5u ? 0.05f : 0.0f) + dp * 0.12f;   /* (DIP) */
    P.c2 = sk_of(gnote(type == 5u ? 74.0f + c * 20.0f : 99.0f + c * 30.0f), 0.6f);
    FAR(metal_run)(v, n, &P, y);
    return v->aenv * wa > 0.0004f || v->nenv * bl > 0.0004f || v->ms[5] * P.gt > 0.0004f || v->penv * P.gp > 0.0004f;
}

static __attribute__((noinline)) int m_shaker(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i, ns = 1u + (q[D_M1] & 3u), mdl = q[D_M6] % 3u;   /* MODEL: SAND, SEEDS, BELLS */
    float g = (float)q[D_M0] * (1.0f / 127.0f), c = (float)q[D_TONE] * (1.0f / 127.0f), sp = (float)q[D_M2] * (1.0f / 127.0f);
    float ac = (float)q[D_M3] * (1.0f / 127.0f), sh = (float)q[D_M4] * (1.0f / 127.0f), r = (float)q[D_M5] * (1.0f / 127.0f);
    float lo = (float)q[D_M7] * (1.0f / 127.0f), swl = (float)q[D_M8] * (1.0f / 127.0f), bd = (float)q[D_M9] * (1.0f / 127.0f);
    float spr = (float)q[D_M10] * (1.0f / 127.0f);
    float cde = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.63f)], p = (0.0015f + g * g * 0.35f) * (1.0f + 0.4f * hd);
    float gd = 0.95f - g * 0.1f, gap = (0.015f + sp * sp * 0.165f) * 44100.0f, bp, bp2, lp;
    float en = v->ms[0], gl = v->ms[1], nx = v->ms[2], st = v->ms[3], fol = v->ms[4], et = v->ms[5], clk = v->clock;
    float f0 = v->f[0], f1 = v->f[1], f2 = v->f[2], f3 = v->f[3], wb = 1.2f + r, ws = sh * 0.6f, fl = 1.0f - ac * 0.7f;
    float rb = 0.1f + lo * 0.3f, rg = 0.08f + lo * 0.5f, swr = 1.0f / (1.0f + swl * swl * 2000.0f), wn = 0.3f;
    float nb = 88.0f + c * 34.0f + hd * 5.0f + up * 0.5f, kb = 1.6f - r * 1.45f, ka;
    sk_t cb, cs;
    /* (en the energy, gl the grains' level, nx the next stroke, st strokes, fol a follower of the sound, et SWELL's aim) */
    ka = 1.0f - gd;
    gd += (0.997f - gd) * bd;                           /* (BEAD: each grain longer) */
    if (mdl == 1u) gd = 0.55f + bd * 0.44f;             /* (SEEDS: a click each) */
    ka = sqrt_f((1.0f - gd) / ka);                      /* (as loud, the grains longer or shorter) */
    if (ka > 2.0f) ka = 2.0f;
    if (mdl == 2u) {                                    /* BELLS: two rings, SPREAD apart */
        float k2 = 0.02f + (1.0f - r) * 0.05f;
        cb = sk_of(gnote(nb), k2); cs = sk_of(gnote(nb + 3.0f + spr * 24.0f), k2);
        wb = k2 * 4.4f; ws = k2 * 3.6f; wn = 0.06f;
    } else {
        cb = sk_of(gnote(nb), kb); cs = sk_of(gnote(64.0f + c * 10.0f + up * 0.5f + spr * 30.0f), 0.25f);
    }
    wn *= ka; wb *= ka; ws *= ka;
    if (v->choke) cde += 0.004f;
    if (p > 0.6f) p = 0.6f;
    for (i = 0; i < n; i++) {
        float exc, o;
        if (st < (float)ns && clk >= nx) {              /* the next stroke */
            float aim = (en > fl ? en : fl) * (1.0f - rb + 2.0f * rb * uni_f(v));
            if (swl > 0.0f) et = aim; else en = aim;    /* (SWELL: the energy rises to it) */
            st += 1.0f; nx += gap * (1.0f - rg + 2.0f * rg * uni_f(v));
        }
        if (uni_f(v) < p * en) gl += (0.3f + 0.7f * uni_f(v)) * (0.6f + 0.4f * en);
        exc = mdl == 1u ? (rnd_f(v) < 0.0f ? -gl : gl) : rnd_f(v) * gl;
        gl *= gd;
        lp = svk(exc, cb, &f0, &f1, &bp);
        svk(exc, cs, &f2, &f3, &bp2);
        o = bp * wb + (exc - lp) * wn + bp2 * ws;
        y[i] = o * 0.7f;
        fol += ((o < 0.0f ? -o : o) - fol) * 0.01f;
        if (swl > 0.0f) { en += (et - en) * swr; et -= et * cde; }
        else en -= en * cde;
        clk += 1.0f;
    }
    v->ms[0] = en; v->ms[1] = gl; v->ms[2] = nx; v->ms[3] = st; v->ms[4] = fol; v->ms[5] = et; v->clock = clk;
    v->f[0] = f0; v->f[1] = f1; v->f[2] = f2; v->f[3] = f3;
    v->aenv = en + gl + fol;                            /* (for the voice's loudness and its end) */
    return st < (float)ns || en > 0.001f || et > 0.001f || gl > 0.001f || fol > 0.0003f;
}

/* ---- SNARE (its loop in the flash: in RAM it measured no better, and the RAM went to the effects) ---- */
typedef struct {
    float f1, tw, rw, r3, rg, wg, sg, cd, c2, cn;
    float s1r, s2r;                                     /* SHELL: the overtones' ratios */
    float gh, hn, gr;                                   /* GATED: the wires held so long; TRASH: the noise held so many
                                                         * samples (under 2: not); GRIT: folded so hard (0: not) */
    float rgn, rcf;                                     /* ROOM: how loud, its fall */
    sk_t ca, cl, cr;                                    /* the wires' band, their low cut; the room's */
    /* the _x loop's alone (snare_run never reads them): */
    uint32_t xs;                                        /* XS_REVERSE, XS_CHIP, XS_RIM, XS_BRUSH */
    float rmp, irmp;                                    /* the wires' ramp in: 44 samples (BRUSH: its sweep) */
    float rvg, rvh, rvc;                                /* REVERSE: the swell x rvg a sample for rvh samples; then a hit, so loud */
    float chn;                                          /* CHIP: the noise held longer as it fades, up to 1 + chn times */
    float rr1, rr2, rrd, rrg;                           /* RIMSHOT: the rim's two tones (x the skin's), their fall, how loud */
} snare_t;
enum { XS_REVERSE = 1, XS_CHIP = 2, XS_RIM = 4, XS_BRUSH = 8 };
static inline __attribute__((always_inline)) void snare_loop(voice_t *v, uint32_t n, const snare_t *P, float *y, uint32_t ext)
{
    uint32_t i, nz = v->noise, xs = ext ? P->xs : 0u;
    float p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], p3 = v->ph[3], tf = v->ms[0], md = v->ms[1], sn2 = v->ms[2];
    float ae = v->aenv, ne = v->nenv, clk = v->clock, s0 = v->f[0], s1 = v->f[1], s2 = v->f[2], s3 = v->f[3];
    float rl = v->ms[3], rf = v->ms[4], hc = v->ms[5], hw = v->ms[6], q0 = v->ph[4], q1 = v->ph[5];
    float p6 = v->ph[6], p7 = v->ph[7], re = v->ms[7], sv = v->penv, hit = v->fenv;   /* (the rim's; REVERSE's swell, its hit) */
    float f1 = P->f1, tw = P->tw, rw = P->rw, r3 = P->r3, rg = P->rg, wg = P->wg, sg = P->sg, cd = P->cd, c2 = P->c2, cn = P->cn;
    float s1r = P->s1r, s2r = P->s2r, gh = P->gh, hn = P->hn, gr = P->gr, rgn = P->rgn, rcf = P->rcf;
    float rmp = P->rmp, irmp = P->irmp, rvg = P->rvg, rvh = P->rvh, rvc = P->rvc, chn = P->chn;
    float rr1 = P->rr1, rr2 = P->rr2, rrd = P->rrd, rrg = P->rrg;
    float f4 = f1 * 4.0f, lp1, lp2, bp;
    sk_t ca = P->ca, cl = P->cl, cr = P->cr;
    for (i = 0; i < n; i++) {
        float f, body, wire, snap, w = rnd_i(&nz), o;
        if (ext && xs & XS_REVERSE) {                   /* REVERSE: all of it swelling, its pitch rising; then cut, */
            if (clk < rvh) { sv *= rvg; ae = md = sv * sv * sv; ne = sv; sn2 = 0.0f; tf = 1.0f - sv; }   /* or a hit */
            else if (hit == 0.0f) { hit = 1.0f; ae = md = ne = sn2 = rvc; tf = 1.0f; }
        }
        f = f1 * (1.0f + tw * tf);
        if (ext && hn > 1.0f) {                         /* (TRASH: the noise held; CHIP: one bit of it, held longer as it fades) */
            if (hc <= 0.0f) { hw = w; hc = hn * (1.0f + chn * (1.0f - ne)); if (xs & XS_CHIP) hw = hw < 0.0f ? -0.8f : 0.8f; }
            hc -= 1.0f; w = hw;
        }
        if (ext && xs & XS_BRUSH) w *= (nz >> 9 & 7u) < 2u ? 2.2f : 0.55f;   /* (BRUSH: the bristles, uneven) */
        p0 += f; WRAP(p0); p1 += f * s1r; WRAP(p1);
        if (ext && xs & XS_CHIP) body = (p0 < 0.5f ? 0.55f : -0.55f) * ae;   /* (CHIP: a square) */
        else body = sine_i(p0) * ae + sine_i(p1) * rw * md;
        if (rg > 0.05f) { p2 += f * s2r; WRAP(p2); body += sine_i(p2) * r3 * md; }
        if (ext && xs & XS_RIM && re > 0.0003f) {       /* (RIMSHOT: the rim's two tones, till they've gone) */
            p6 += f * rr1; WRAP(p6); p7 += f * rr2; WRAP(p7);
            body += (sine_i(p6) + sine_i(p7) * 0.6f) * re * rrg;
            re -= re * rrd;
        }
        if (ext && xs & XS_CHIP) wire = w * ne * wg * 0.5f;   /* (CHIP: the noise as it is) */
        else {
            lp1 = svk(w, ca, &s0, &s1, &bp);            /* (the wires: noise between a low cut and COLOUR) */
            lp2 = svk(lp1, cl, &s2, &s3, &bp);
            wire = (lp1 - lp2) * ne * wg * (ext ? (clk < rmp ? clk * irmp : 1.0f) : (clk < 44.0f ? clk * (1.0f / 44.0f) : 1.0f));
        }
        p3 += f4; WRAP(p3);
        snap = (w * 0.7f + sine_i(p3) * 0.5f) * sn2 * sg;
        o = (body * 0.9f + wire + snap) * 0.75f;
        if (ext && rgn > 0.0f) {                        /* (ROOM: the noise darker, swelling and fading after) */
            float lr = svk(w, cr, &q0, &q1, &bp);
            rl += (0.9f * rf - rl) * 0.004f;
            o += lr * rl * rgn;
            if (clk >= gh) rf -= rf * rcf;
        }
        if (ext && gr > 0.0f) o = fold_i(o * gr) * 0.9f;
        y[i] = o;
        ae -= ae * cd;
        md -= md * c2;
        if (!ext || clk >= gh) ne -= ne * cn;           /* (GATED: held, then cut; BRUSH: through its sweep) */
        tf -= tf * 0.0012f;
        sn2 -= sn2 * CLICK_FALL;
        clk += 1.0f;
    }
    v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2; v->ph[3] = p3; v->ms[0] = tf; v->ms[1] = md; v->ms[2] = sn2; v->noise = nz;
    v->aenv = ae; v->nenv = ne; v->clock = clk; v->f[0] = s0; v->f[1] = s1; v->f[2] = s2; v->f[3] = s3;
    v->ms[3] = rl; v->ms[4] = rf; v->ms[5] = hc; v->ms[6] = hw; v->ph[4] = q0; v->ph[5] = q1;
    if (ext) { v->ph[6] = p6; v->ph[7] = p7; v->ms[7] = re; v->penv = sv; v->fenv = hit; }
}
static void snare_run(voice_t *v, uint32_t n, const snare_t *P, float *y) { snare_loop(v, n, P, y, 0u); }
static __attribute__((noinline)) void snare_run_x(voice_t *v, uint32_t n, const snare_t *P, float *y) { snare_loop(v, n, P, y, 1u); }
                                                        /* (_x: ROOM, GATED, TRASH, GRIT and the new models; the plain one
                                                         *  as it was, as fast) */
static __attribute__((noinline)) int m_snare(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    float sn = (float)q[D_M0] * (1.0f / 127.0f) * (1.0f + 0.4f * hd), sp = (float)q[D_SNAP] * (1.0f / 127.0f) * (1.0f + 0.6f * hd);
    float c = (float)q[D_TONE] * (1.0f / 127.0f), wl = (float)q[D_M7] * (1.0f / 127.0f), rm = (float)q[D_M8] * (1.0f / 127.0f);
    float sh = (float)q[D_M9] * (1.0f / 127.0f), gt = (float)q[D_M10] * (1.0f / 127.0f), lo = 70.0f, hi = 100.0f;
    float ch = (float)q[D_M5] * (1.0f / 127.0f), a0 = 1.0f; /* CHARACTER; (the skin's start: CHARACTER's on ACOUSTIC, ELECTRO) */
    uint32_t mdl = q[D_M6] & 7u;                        /* MODEL: ACOUSTIC, ELECTRO, GATED, TRASH, REVERSE, CHIP, BRUSH, RIMSHOT */
    snare_t P;
    P.rg = (float)q[D_M3] * (1.0f / 127.0f);
    P.f1 = inc_of(54.0f + up); P.tw = (float)q[D_M1] * (1.0f / 127.0f) * 0.6f;
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.7f)]; P.c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.5f + P.rg * 50.0f)];
    P.cn = OSS_DECAY[dk_at((float)q[D_M2] * 0.8f + hd * 5.0f)];
    P.rw = 0.35f + 0.4f * P.rg; P.r3 = P.rg * 0.5f; P.wg = sn * 1.2f; P.sg = sp * 1.3f;
    P.s1r = 1.59f + sh * 1.33f; P.s2r = 2.14f + sh * 2.2f;   /* (SHELL: wood to metal) */
    P.gh = 0.0f; P.hn = 0.0f; P.gr = gt > 0.0f ? 1.0f + gt * 5.0f : 0.0f;
    P.rgn = rm * 0.9f; P.rcf = OSS_DECAY[dk_at(30.0f + rm * 30.0f)];
    P.xs = 0; P.rmp = 44.0f; P.irmp = 1.0f / 44.0f; P.rvg = P.rvh = P.rvc = P.chn = 0.0f; P.rr1 = P.rr2 = P.rrd = P.rrg = 0.0f;
    if (mdl == 0u && ch > 0.0f) {                       /* ACOUSTIC: CHARACTER the stick from the centre to the edge: less */
        a0 = 1.0f - 0.5f * ch; P.rw += ch * 0.5f; P.r3 += ch * 0.45f; hi += ch * 6.0f;   /* fundamental, more ring */
        if (P.rg <= 0.05f) P.rg = 0.06f;
    } else if (mdl == 1u) {                             /* ELECTRO: two sines and a bright hiss, the skin falling further */
        P.s1r = 1.83f + sh * 1.2f; P.rw = 0.55f + 0.2f * P.rg; P.r3 = P.rg * 0.3f; P.tw *= 1.8f; P.sg *= 0.6f;
        lo = 82.0f; hi = 110.0f;
        a0 = 1.0f - 0.6f * ch; P.rw *= 1.0f + ch;       /* (CHARACTER: the two sines' balance, low to high) */
    } else if (mdl == 2u) {                             /* GATED: the wires and a room held for DECAY, then cut */
        P.gh = (0.03f + (float)q[D_DECAY] * (0.2f / 127.0f)) * 44100.0f;
        P.cn = OSS_DECAY[dk_at(6.0f + ch * 40.0f)]; P.rgn = 0.45f + rm * 0.6f; P.rcf = OSS_DECAY[dk_at(6.0f + ch * 40.0f)];
    } else if (mdl == 3u) {                             /* TRASH: the noise held (crushed), folded; CHARACTER: held longer */
        P.hn = 3.0f + ch * 21.0f; P.gr = 2.5f + gt * 4.0f; hi = 112.0f;
    } else if (mdl == 4u) {                             /* REVERSE: swelling over DECAY, its pitch rising, then cut dead; */
        P.xs = XS_REVERSE; P.rvh = (0.08f + (float)q[D_DECAY] * (0.6f / 127.0f)) * 44100.0f;   /* CHARACTER: a hit at */
        P.rvg = 5.0f / P.rvh; P.rvg = 1.0f + P.rvg * (1.0f + P.rvg * (0.5f + P.rvg * (1.0f / 6.0f))); P.rvc = ch;   /* the */
                                                        /* cut. (rvg: e to the 5 / rvh, in all 5 / rvh small) */
    } else if (mdl == 5u) {                             /* CHIP: a square falling further, one bit of noise held (COLOUR: */
        P.xs = XS_CHIP; P.hn = 1.5f + (1.0f - c) * 8.0f; P.chn = ch * 12.0f;   /* how fast), longer as it fades */
        P.tw *= 2.5f; P.rg = 0.0f;                      /* (CHARACTER: how much longer) */
    } else if (mdl == 6u) {                             /* BRUSH: a swish of bristles, the skin and stick soft; CHARACTER: */
        P.xs = XS_BRUSH; P.rmp = 88.0f + ch * ch * 6600.0f; P.irmp = 1.0f / P.rmp; P.gh = P.rmp;   /* a tap to a long sweep */
        a0 = 0.35f; P.rw *= 0.35f; P.r3 *= 0.35f; P.sg *= 0.25f; lo = 60.0f; hi = 92.0f;
    } else if (mdl == 7u) {                             /* RIMSHOT: the rim's ringing crack on the skin; CHARACTER: toward */
        P.xs = XS_RIM; P.rr1 = 7.3f - ch * 3.3f; P.rr2 = 11.7f - ch * 5.0f;   /* a cross-stick: the rim alone, woodier, */
        P.rrd = OSS_DECAY[dk_at(30.0f - ch * 18.0f + P.rg * 20.0f)]; P.rrg = 0.45f;   /* shorter; RING: the rim's ring */
        a0 = 1.0f - 0.7f * ch; P.rw *= 1.0f - 0.7f * ch; P.wg *= 1.0f - 0.9f * ch; P.sg *= 1.3f;   /* longer (its two tones */
        P.rg = 0.0f;                                    /*  in the third overtone's place: as heavy as the others) */
    }
    if (v->clock == 0.0f) {                             /* (a hit's start: the skin; the rim's ring; REVERSE's swell) */
        v->aenv = a0; v->ms[7] = 1.0f; v->penv = 0.0067379f; v->fenv = 0.0f;   /* (penv: e to the -5) */
    }
    if (v->choke) { P.cd += 0.004f; P.cn += 0.004f; P.c2 += 0.004f; P.rcf += 0.004f; P.rrd += 0.004f; }
    P.ca = sk_of(gnote(hi + c * 30.0f + hd * 8.0f), 1.2f); P.cl = sk_of(gnote(lo - wl * 36.0f), 1.4f);   /* (WIRE LOW) */
    P.cr = sk_of(gnote(76.0f + c * 10.0f + up * 0.5f), 1.2f);
    if (P.hn > 1.0f || P.rgn > 0.0f || P.gr > 0.0f || P.gh > 0.0f || P.xs) snare_run_x(v, n, &P, y);
    else snare_run(v, n, &P, y);
    return v->aenv > 0.0004f || v->nenv * sn > 0.0004f || v->ms[1] > 0.0004f || v->ms[2] > 0.001f
        || (P.rgn > 0.0f && (v->ms[3] > 0.0004f || v->ms[4] > 0.001f)) || (P.xs & XS_REVERSE && v->clock < P.rvh)
        || (P.xs & XS_RIM && v->ms[7] > 0.0004f);
}

/* ---- BODY: KICK, TOM and PERC, one loop (in RAM too): a sine falling DROP semitones (its step worked out every 16
 * samples, straight between), moved by a second (PERC's FM) or with modes beside it, shaped; noise in a band, a click.
 * The KICK's MODELs past FOLD (and CHARACTER on SINE and FOLD) run the same loop with more in it, from the flash
 * (body_run_x): the others as fast as they were ---- */
typedef struct {
    float base, dr, cp, c16;                            /* the fall: from base + dr (semitones), by cp a sample */
    float db, cp2, c162;                                /* BEND: a second, slower fall of db semitones, by cp2 a sample */
    float r1, i1, r2, i2, fmd, cm;                      /* the second sine: at r1 x (+ i1 steady), it moves the first (FM depth,
                                                         * its fall); the third at r2 x (+ i2 steady: KICK's BOOM) */
    float gs, ga, ta, ita, w1, w2;                      /* shaping (0: none), the body's gain, its ramp in; the modes' */
    sk_t cn;                                            /* the noise's band */
    float a2, a3, a4, a5, rs;                           /* noise: band x a2 (falling by rs); white x a3, low x a4, a first-sample click a5 */
    float cd, c2, hold;                                 /* the body's fall (after hold), the modes' */
    uint32_t fo;                                        /* the shaping folds it (FOLD), not rounds it */
    /* body_run_x's alone (body_run never reads them): */
    uint32_t xk;                                        /* XK_SYNC, XK_CHIP, XK_HARD, XK_RUMBLE, XK_PUNCH, XK_BIAS */
    float sk, sc;                                       /* SYNC: the sine synced at 1 + sk times, sk falling by sc a sample */
    float fr, qz, tq;                                   /* CHIP: a step each fr 16ths, qz semitones a step; the square's share */
    float ph, bb;                                       /* PUNCH: the top held so many samples; FOLD's bias (CHARACTER) */
    float rg, rr, rcf;                                  /* RUMBLE: how loud, how fast it comes in, its fall */
    sk_t cr;                                            /* its band */
} body_t;
enum { XK_SYNC = 1, XK_CHIP = 2, XK_HARD = 4, XK_RUMBLE = 8, XK_PUNCH = 16, XK_BIAS = 32 };
static inline __attribute__((always_inline)) void body_loop(voice_t *v, uint32_t n, const body_t *P, float *y, uint32_t ext)
{
    uint32_t i, nz = v->noise, xk = ext ? P->xk : 0u;
    float p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], sw = v->ms[0], sl = v->ms[1], cl = v->ms[2], de = v->ms[3], s2 = v->ms[4];
    float ae = v->aenv, ne = v->nenv, clk = v->clock, s0 = v->f[0], s1 = v->f[1], fa = 0.0f, df = 0.0f, bp;
    float base = P->base, dr = P->dr, cp = P->cp, c16 = P->c16, db = P->db, cp2 = P->cp2, c162 = P->c162;
    float r1 = P->r1, i1 = P->i1, r2 = P->r2, i2 = P->i2, fmd = P->fmd, cm = P->cm;
    float gs = P->gs, ga = P->ga, ta = P->ta, ita = P->ita, w1 = P->w1, w2 = P->w2, a2 = P->a2, a3 = P->a3, a4 = P->a4;
    float a5 = P->a5, rs = P->rs, cd = P->cd, c2 = P->c2, hold = P->hold;
    float se = v->ms[5], rl = v->ms[6], rf = v->ms[7], fc = v->ph[3], nq = v->ph[4], u0 = v->f[2], u1 = v->f[3];   /* (the
                                                         * KICK's: SYNC's fall, RUMBLE's, CHIP's frame and its note) */
    float sk = P->sk, sc = P->sc, fr = P->fr, qz = P->qz, tq = P->tq, ph = P->ph, bb = P->bb, rg = P->rg, rr = P->rr, rcf = P->rcf;
    uint32_t fo = P->fo;
    sk_t cn = P->cn, cr = P->cr;
    for (i = 0; i < n; i++) {
        float f, m1, x, o, w, lp;
        if (SWEEP_AT(i)) {                              /* (BEND's fall: s2 as it is at each 16th sample) */
            float fb;
            if (i) s2 *= c162;
            if (ext && xk & XK_CHIP) {                  /* (CHIP: the pitch in steps, each held a frame) */
                if (fc <= 0.0f) { nq = base + (float)(int32_t)((dr * sw + db * s2) / qz + 0.5f) * qz; fc += fr; }
                fc -= 1.0f; fa = inc_i(nq); df = 0.0f;
            } else {
                fb = inc_i(base + (ext && xk & XK_PUNCH && clk + 16.0f < ph ? dr * sw : dr * sw * c16) + db * s2 * c162);
                                                        /* (PUNCH: the top, held) */
                fa = i ? fa : inc_i(base + dr * sw + db * s2); df = (fb - fa) * (1.0f / 16.0f);
            }
        }
        f = fa; fa += df;
        p0 += f; WRAP(p0);
        p1 += f * r1 + i1; WRAP(p1);
        m1 = sine_i(p1);
        if (ext && xk & XK_SYNC) x = sine_i(p0 * (1.0f + sk * se) + m1 * fmd * de);   /* (SYNC: reset with the first) */
        else if (ext && xk & XK_CHIP) {                 /* (CHIP: a 4-bit triangle to a square) */
            float pp = p0 + m1 * fmd * de, t;
            pp -= (float)(int32_t)pp; if (pp < 0.0f) pp += 1.0f;
            t = pp < 0.5f ? 4.0f * pp - 1.0f : 3.0f - 4.0f * pp;
            t = (float)(int32_t)((t + 1.0f) * 7.5f + 0.5f) * (2.0f / 15.0f) - 1.0f;
            x = t + ((pp < 0.5f ? 1.0f : -1.0f) - t) * tq;
        } else x = sine_i(p0 + m1 * fmd * de);
        if (gs > 0.0f) {
            if (ext && xk & XK_HARD) { x *= gs; x = x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x; }   /* (HARD: clipped) */
            else if (ext && xk & XK_BIAS) x = fold_i(x * gs + bb) - bb;   /* (FOLD: lopsided) */
            else x = fo ? fold_i(x * gs) : softclip(x * gs);
        }
        o = x * ga * (ext && xk & XK_CHIP ? (float)(int32_t)(ae * 15.0f + 0.5f) * (1.0f / 15.0f) : ae);   /* (CHIP: */
        if (clk < ta) o *= clk * ita;                   /*  its level in 16 steps) */
        if (w2 > 0.0f) { p2 += f * r2 + i2; WRAP(p2); o += (m1 * w1 + sine_i(p2) * w2) * ne; }
        else o += m1 * w1 * ne;
        w = rnd_i(&nz);
        lp = svk(w, cn, &s0, &s1, &bp);
        o += bp * a2 * sl + (w * a3 + lp * a4 + (clk < 1.0f ? a5 : 0.0f)) * cl;
        if (ext && xk & XK_RUMBLE) {                    /* (RUMBLE: noise low in a band, rolling in after it, driven) */
            float ub, ul = svk(w, cr, &u0, &u1, &ub);
            rl += (rf - rl) * rr;
            o += softclip(ul * 5.0f) * rl * rg;
            rf -= rf * rcf;
        }
        y[i] = o;
        if (clk >= hold) ae -= ae * cd;
        ne -= ne * c2;
        if (!ext || !(xk & XK_PUNCH) || clk >= ph) sw -= sw * cp;
        de -= de * cm;
        sl -= sl * rs;
        cl -= cl * CLICK_FALL;
        if (ext) se -= se * sc;
        clk += 1.0f;
    }
    if (n) for (i = (n - 1u) & ~15u; i < n; i++) s2 -= s2 * cp2;   /* (to the block's end, from its last 16th) */
    v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2; v->ms[0] = sw; v->ms[1] = sl; v->ms[2] = cl; v->ms[3] = de; v->ms[4] = s2; v->noise = nz;
    v->aenv = ae; v->nenv = ne; v->clock = clk; v->f[0] = s0; v->f[1] = s1;
    if (ext) { v->ms[5] = se; v->ms[6] = rl; v->ms[7] = rf; v->ph[3] = fc; v->ph[4] = nq; v->f[2] = u0; v->f[3] = u1; }
}
static __attribute__((noinline)) void body_run_x(voice_t *v, uint32_t n, const body_t *P, float *y) { body_loop(v, n, P, y, 1u); }
/* (the plain loop, in RAM: body_loop's with nothing of the KICK's own, written out as it was, so the RAM code stays the
 *  size it was: body_loop with ext 0 came out 144 B bigger) */
RAMCODE static void body_run(voice_t *v, uint32_t n, const body_t *P, float *y)
{
    uint32_t i, nz = v->noise;
    float p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], sw = v->ms[0], sl = v->ms[1], cl = v->ms[2], de = v->ms[3], s2 = v->ms[4];
    float ae = v->aenv, ne = v->nenv, clk = v->clock, s0 = v->f[0], s1 = v->f[1], fa = 0.0f, df = 0.0f, bp;
    float base = P->base, dr = P->dr, cp = P->cp, c16 = P->c16, db = P->db, cp2 = P->cp2, c162 = P->c162;
    float r1 = P->r1, i1 = P->i1, r2 = P->r2, i2 = P->i2, fmd = P->fmd, cm = P->cm;
    float gs = P->gs, ga = P->ga, ta = P->ta, ita = P->ita, w1 = P->w1, w2 = P->w2, a2 = P->a2, a3 = P->a3, a4 = P->a4;
    float a5 = P->a5, rs = P->rs, cd = P->cd, c2 = P->c2, hold = P->hold;
    uint32_t fo = P->fo;
    sk_t cn = P->cn;
    for (i = 0; i < n; i++) {
        float f, m1, x, o, w, lp;
        if (SWEEP_AT(i)) {                              /* (BEND's fall: s2 as it is at each 16th sample) */
            float fb;
            if (i) s2 *= c162;
            fb = inc_i(base + dr * sw * c16 + db * s2 * c162);
            fa = i ? fa : inc_i(base + dr * sw + db * s2); df = (fb - fa) * (1.0f / 16.0f);
        }
        f = fa; fa += df;
        p0 += f; WRAP(p0);
        p1 += f * r1 + i1; WRAP(p1);
        m1 = sine_i(p1);
        x = sine_i(p0 + m1 * fmd * de);
        if (gs > 0.0f) x = fo ? fold_i(x * gs) : softclip(x * gs);
        o = x * ga * ae;
        if (clk < ta) o *= clk * ita;
        if (w2 > 0.0f) { p2 += f * r2 + i2; WRAP(p2); o += (m1 * w1 + sine_i(p2) * w2) * ne; }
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
    if (n) for (i = (n - 1u) & ~15u; i < n; i++) s2 -= s2 * cp2;   /* (to the block's end, from its last 16th) */
    v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2; v->ms[0] = sw; v->ms[1] = sl; v->ms[2] = cl; v->ms[3] = de; v->ms[4] = s2; v->noise = nz;
    v->aenv = ae; v->nenv = ne; v->clock = clk; v->f[0] = s0; v->f[1] = s1;
}
static void body_zero(body_t *P)
{
    P->r1 = P->i1 = P->r2 = P->i2 = P->fmd = P->cm = P->gs = P->ta = P->ita = P->w1 = P->w2 = 0.0f;
    P->a2 = P->a3 = P->a4 = P->a5 = P->rs = P->c2 = P->hold = 0.0f;
    P->db = P->cp2 = P->c162 = 0.0f; P->fo = 0;
    P->xk = 0; P->sk = P->sc = P->fr = P->qz = P->tq = P->ph = P->bb = P->rg = P->rr = P->rcf = 0.0f;
    P->cr.a1 = P->cr.a2 = P->cr.a3 = 0.0f;
}
static void body_bend(body_t *P, const uint8_t *q, uint32_t slot)   /* BEND: a second, slower fall (DECAY sets how slow) */
{
    P->db = (float)q[slot] * (24.0f / 127.0f);
    P->cp2 = OSS_DECAY[dk_at(48.0f + (float)q[D_DECAY] * 0.25f)]; P->c162 = sweep16(1.0f - P->cp2);
}
static float lerp2(float a, float b, float t) { return a + (b - a) * t; }

static __attribute__((noinline)) int m_kick(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    float spd = (float)q[D_M1] * (1.0f / 127.0f), ck = (float)q[D_SNAP] * (1.0f / 127.0f) * (1.0f + 0.6f * hd);
    float sh = (float)q[D_M2] * (1.0f / 127.0f), bm = (float)q[D_M3] * (1.0f / 127.0f), tg = (float)q[D_M4] * (1.0f / 127.0f);
    float at = (float)q[D_M8] * (1.0f / 127.0f), gr = (float)q[D_M9] * (1.0f / 127.0f), bt = (float)q[D_M10] * (1.0f / 127.0f);
    float ch = (float)q[D_M5] * (1.0f / 127.0f);       /* CHARACTER */
    uint32_t md = q[D_M6] & 7u;                         /* MODEL: SINE, FM, SKIN, FOLD, SYNC, HARD, RUMBLE, CHIP */
    body_t P;
    body_zero(&P);
    P.base = 31.0f + up; P.dr = (float)q[D_M0] * (48.0f / 127.0f) + hd * 4.0f;
    P.cp = OSS_DECAY[dk_at((1.0f - spd) * 40.0f)]; P.c16 = sweep16(1.0f - P.cp);
    P.cd = OSS_DECAY[q[D_DECAY]] * (1.0f + 3.0f * tg); P.c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f + 15.0f)];
    if (v->choke) { P.cd += 0.004f; P.c2 += 0.004f; }
    P.hold = tg * 0.06f * 44100.0f;
    P.i2 = inc_of(P.base - 12.0f); P.w2 = bm * 0.7f;    /* (BOOM: steady, an octave under, on the third sine) */
    P.gs = 1.0f + sh * 5.0f; P.ga = 0.9f / (1.0f + sh * 0.6f);
    /* CLICK: the noise high-passed, a first sample; BEATER takes it from that to a felt thud (the noise's band, lower) */
    P.cn = sk_of(gnote(100.0f - bt * 52.0f), 1.4f - bt * 0.5f);
    P.a3 = 0.6f * ck * (1.0f - bt); P.a4 = -P.a3; P.a5 = ck * (1.0f - bt * 0.8f);
    P.a2 = ck * bt * 1.6f; P.rs = OSS_DECAY[dk_at(12.0f + bt * 16.0f)];
    body_bend(&P, q, D_M7);
    if (at > 0.0f) { P.ta = 1.0f + at * at * 700.0f; P.ita = 1.0f / P.ta; }   /* (ATTACK: up to 16 ms in) */
    P.r1 = 1.0f; P.fmd = gr * gr * 2.5f; P.cm = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.7f)];   /* (GROWL: the second sine, as high) */
    if (md == 0u && ch > 0.0f) {                        /* SINE: CHARACTER its PUNCH, the top held up to 15 ms */
        P.xk = XK_PUNCH; P.ph = ch * 0.015f * 44100.0f;
    } else if (md == 1u) {                              /* FM: an octave up, hard, falling fast: a bright thwack */
        P.r1 = 2.0f + ch * 3.4f; P.fmd = 1.4f + gr * 3.0f; P.cm = OSS_DECAY[dk_at(16.0f + gr * 22.0f)];   /* (CHARACTER: */
    } else if (md == 2u) {                              /* SKIN: the shell's first overtone, its head's slap (the beater's band) */
        P.r1 = 1.59f; P.w1 = 0.22f + ch * 0.45f; P.fmd = gr * gr * 1.5f;   /* (CHARACTER: the shell louder, longer) */
        if (ch > 0.0f) P.c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f + 15.0f + ch * 35.0f)] + (v->choke ? 0.004f : 0.0f);
        P.cn = sk_of(gnote(P.base + 40.0f - bt * 20.0f), 1.2f); P.a2 += 0.3f; P.rs = OSS_DECAY[dk_at(14.0f + bt * 16.0f)];
    } else if (md == 3u) {                              /* FOLD: folded, not rounded (CHARACTER: lopsided) */
        P.fo = 1u; P.gs = 1.6f + sh * 7.0f; P.ga = 0.75f / (1.0f + sh * 0.3f);
        if (ch > 0.0f) { P.xk = XK_BIAS; P.bb = ch * 0.8f; }
    } else if (md == 4u) {                              /* SYNC: a sine synced to it, 2 to 7 times as high (CHARACTER: the */
        P.xk = XK_SYNC; P.sk = 1.0f + ch * 5.0f;        /* bite), falling to it a little after the pitch */
        P.sc = OSS_DECAY[dk_at((1.0f - spd) * 40.0f + 18.0f)];
    } else if (md == 5u) {                              /* HARD: clipped hard; CHARACTER: its tail held, up to 0.4 s more */
        P.xk = XK_HARD; P.gs = 2.5f + sh * 18.0f; P.ga = 0.62f; P.hold += ch * 0.4f * 44100.0f;
    } else if (md == 6u) {                              /* RUMBLE: a low, driven roar rolling in after it (CHARACTER: how */
        P.xk = XK_RUMBLE; P.rg = 0.55f; P.rr = 0.0012f; P.cr = sk_of(gnote(P.base + 12.0f), 0.45f);   /* long) */
        P.rcf = OSS_DECAY[dk_at(52.0f + ch * 55.0f)] + (v->choke ? 0.004f : 0.0f);
    } else if (md == 7u) {                              /* CHIP: a 4-bit triangle (SHAPE: to a square), the pitch in steps */
        P.xk = XK_CHIP; P.gs = 0.0f; P.tq = sh; P.ga = 0.8f;   /* (CHARACTER: chunkier: longer, bigger) */
        P.fr = 2.0f + ch * ch * 90.0f; P.qz = 1.0f + (float)(uint32_t)(ch * 2.99f);
    }
    if (P.fmd <= 0.0f && P.w1 <= 0.0f) {                /* (no GROWL, no skin: BOOM on the second sine, as it was: */
        P.r1 = 0.0f; P.i1 = P.i2; P.w1 = P.w2; P.w2 = 0.0f; P.i2 = 0.0f;   /*  one sine less) */
    }
    if (v->clock == 0.0f) { v->ms[5] = 1.0f; v->ms[6] = 0.0f; v->ms[7] = 1.0f; v->ph[3] = 0.0f; }   /* (SYNC's, RUMBLE's, CHIP's) */
    if (P.xk) body_run_x(v, n, &P, y);
    else FAR(body_run)(v, n, &P, y);
    return v->aenv > 0.0004f || v->nenv * (bm + (md == 2u ? P.w1 : 0.0f)) > 0.0004f || v->ms[1] * P.a2 > 0.0004f
        || (P.xk & XK_RUMBLE && (v->ms[6] > 0.0004f || v->ms[7] > 0.001f));
}

static __attribute__((noinline)) int m_clap(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i, mdl = q[D_M6] % 3u, nc;                 /* MODEL: ANALOG, CROWD, CLEAN */
    float c = (float)q[D_TONE] * (1.0f / 127.0f), gap = (3.0f + (float)q[D_M1] * (22.0f / 127.0f)) * 44.1f, tl = (float)q[D_M2] * (1.0f / 127.0f);
    float r = (float)q[D_M3] * (1.0f / 127.0f), rm = (float)q[D_M4] * (1.0f / 127.0f), cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f)];
    float lo = (float)q[D_M7] * (1.0f / 127.0f), pa = (float)q[D_M9] * (1.0f / 127.0f), hn = (float)q[D_M10] * (1.0f / 127.0f);
    float cr = OSS_DECAY[dk_at((float)q[D_DECAY] + 20.0f)], bp, lp, note = 84.0f + c * 30.0f + up + hd * 5.0f, kq;
    float be = v->ms[0], nb = v->ms[1], nx = v->ms[2], rl = v->ms[3], rf = v->ms[4], ae = v->aenv, clk = v->clock;
    float s0 = v->f[0], s1 = v->f[1], s2 = v->f[2], s3 = v->f[3], wb = 1.4f + r, tt = tl * 0.9f, rg = rm * 0.6f;
    float pp = v->ph[0], pe = v->ph[1], pi = inc_of(50.0f + up), rb, rgp, bf;
    sk_t cg, cr2 = sk_of(gnote(76.0f + c * 10.0f + up), 1.4f);
    /* (be the burst's envelope, nb bursts begun, nx the next, rl the room's level, rf its fall, pp and pe the palm's) */
    nc = 1u + (q[D_M0] < 6u ? q[D_M0] : 5u);
    rb = mdl == 1u ? 0.5f : mdl == 2u ? 0.0f : 0.2f; rgp = mdl == 1u ? 1.4f : mdl == 2u ? 0.0f : 0.4f;   /* (how uneven: LOOSE */
    rb += lo * 0.5f; rgp += lo * 1.2f;                  /*  more) */
    if (rb > 1.0f) rb = 1.0f;
    if (rgp > 1.8f) rgp = 1.8f;
    bf = (mdl == 2u ? 0.012f : 0.0075f) / (1.0f + (float)q[D_M8] * (4.0f / 127.0f));   /* (BURST: each clap longer) */
    if (mdl == 1u) { nc = 4u + 2u * (nc - 1u); gap = (1.0f + (float)q[D_M1] * (12.0f / 127.0f)) * 44.1f; hn += 0.5f; }   /* (CROWD) */
    kq = mdl == 2u ? 1.0f - r * 0.9f : 1.5f - r * 1.3f;
    cg = sk_of(gnote(note + (hn > 0.0f ? v->ms[5] : 0.0f)), kq);   /* (the burst's own pitch: HANDS) */
    if (v->choke) { cd += 0.004f; cr += 0.004f; }
    for (i = 0; i < n; i++) {
        float nz = rnd_f(v), o;
        if (nb < (float)nc && clk >= nx) {
            nb += 1.0f; be = 1.0f - rb + rb * uni_f(v);
            nx += gap * (1.0f - rgp * 0.5f + rgp * uni_f(v));
            if (nb >= (float)nc) ae = 1.0f;             /* (the last: its tail) */
            if (hn > 0.0f) { v->ms[5] = (uni_f(v) - 0.5f) * hn * 24.0f; cg = sk_of(gnote(note + v->ms[5]), kq); }
            if (pa > 0.0f) pe = 0.9f + 0.1f * be;
        }
        svk(nz, cg, &s0, &s1, &bp);
        o = bp * wb * (be + ae * tt);
        lp = svk(nz, cr2, &s2, &s3, &bp);
        rl += (0.9f * rf - rl) * 0.004f;
        o += lp * rl * rg;
        if (pa > 0.0f) { pp += pi; WRAP(pp); o += sine_i(pp) * pe * pa * 1.2f; pe -= pe * 0.0035f; }   /* (PALM: a low thump) */
        y[i] = o * 0.8f;
        be -= be * bf;
        ae -= ae * cd;
        rf -= rf * cr;
        clk += 1.0f;
    }
    v->ms[0] = be; v->ms[1] = nb; v->ms[2] = nx; v->ms[3] = rl; v->ms[4] = rf; v->aenv = ae; v->clock = clk;
    v->f[0] = s0; v->f[1] = s1; v->f[2] = s2; v->f[3] = s3; v->ph[0] = pp; v->ph[1] = pe;
    return nb < (float)nc || be > 0.001f || ae * tl > 0.0004f || rl * rm > 0.0004f || rf * rm > 0.0004f || pe * pa > 0.0004f;
}

static __attribute__((noinline)) int m_tom(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    float spd = (float)q[D_M1] * (1.0f / 127.0f), sk = (float)q[D_M2] * (1.0f / 127.0f) * (1.0f + 0.5f * hd);
    float sh = (float)q[D_M3] * (1.0f / 127.0f), rg = (float)q[D_M4] * (1.0f / 127.0f), ck = (float)q[D_SNAP] * (1.0f / 127.0f);
    float hk = (float)q[D_M7] * (1.0f / 127.0f), gr = (float)q[D_M9] * (1.0f / 127.0f), mo = (float)q[D_M10] * (1.0f / 127.0f);
    uint32_t md = q[D_M6] % 3u;                         /* MODEL: SKIN, ELECTRO, HOLLOW */
    body_t P;
    body_zero(&P);
    P.base = 43.0f + up; P.dr = ((float)q[D_M0] * (24.0f / 127.0f) + hd * 2.0f) * (md == 2u ? 0.3f : 1.0f);
    P.cp = OSS_DECAY[dk_at((1.0f - spd) * 45.0f)]; P.c16 = sweep16(1.0f - P.cp);
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f)]; P.c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * (md == 2u ? 0.8f : 0.6f))];
    if (v->choke) { P.cd += 0.004f; P.c2 += 0.004f; }
    if (md == 2u) mo = 0.5f + mo * 0.5f;                /* (HOLLOW: from a bar) */
    P.r1 = mo < 0.5f ? lerp2(1.59f, 2.76f, mo * 2.0f) : lerp2(2.76f, 2.0f, mo * 2.0f - 1.0f);   /* MODES: a skin's, a bar's, */
    P.r2 = mo < 0.5f ? lerp2(2.14f, 5.40f, mo * 2.0f) : lerp2(5.40f, 3.0f, mo * 2.0f - 1.0f);   /* a tube's */
    P.w1 = 0.5f * rg * 0.8f; P.w2 = 0.35f * rg * 0.8f;  /* (RING: two more of its modes) */
    P.gs = 1.0f + sh * 4.0f; P.ga = 0.8f / (1.0f + sh * 0.6f);
    P.cn = sk_of(gnote(P.base + 36.0f + hk * 30.0f), 1.0f); P.a2 = sk * 0.8f; P.rs = 0.0028f; P.a3 = ck * 0.5f;   /* (SKIN, HEAD, CLICK) */
    P.fmd = gr * gr * 2.0f; P.cm = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.6f)];   /* (GROWL) */
    if (md == 1u) {                                     /* ELECTRO: a sine, no skin, no modes; GROWL from a little */
        P.r1 = 1.0f; P.w1 = P.w2 = 0.0f; P.a2 = 0.0f; P.fmd = 0.3f + gr * 2.5f;
    } else if (md == 2u) {                              /* HOLLOW: the modes ring out over a softer body, little skin */
        P.w1 = 0.45f + rg * 0.3f; P.w2 = 0.3f + rg * 0.3f; P.ga *= 0.6f; P.a2 *= 0.3f;
    }
    body_bend(&P, q, D_M8);
    FAR(body_run)(v, n, &P, y);
    return v->aenv > 0.0004f || v->nenv * (P.w1 + P.w2) > 0.0004f;
}

static __attribute__((noinline)) int m_perc(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y, const float *mul)
{                                                       /* (mul: MUTANT PERC's second and third tones moved; 0: none) */
    float spd = (float)q[D_M3] * (1.0f / 127.0f), sh = (float)q[D_M5] * (1.0f / 127.0f), nz = (float)q[D_M4] * (1.0f / 127.0f);
    float ck = (float)q[D_M7] * (1.0f / 127.0f), col = (float)q[D_M8] * (1.0f / 127.0f), ov = (float)q[D_M9] * (1.0f / 127.0f);
    uint32_t md = q[D_M6] % 3u;                         /* MODEL: FM, MODAL, TICK */
    body_t P;
    body_zero(&P);
    P.base = 69.0f + up; P.dr = (float)q[D_M2] * (24.0f / 127.0f);
    P.cp = OSS_DECAY[dk_at((1.0f - spd) * 40.0f)]; P.c16 = sweep16(1.0f - P.cp);
    P.cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f)]; P.c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.75f)];
    if (v->choke) { P.cd += 0.004f; P.c2 += 0.004f; }
    P.r1 = PERC_R[q[D_M0] < 12u ? q[D_M0] : 11u];      /* (RATIO, DEPTH falling by SHAPE) */
    P.r2 = PERC_R[q[D_M10] < 12u ? q[D_M10] : 11u];    /* (RATIO 2) */
    P.fmd = (float)q[D_M1] * (1.0f / 127.0f) * 3.0f * (1.0f + 0.5f * hd); P.cm = OSS_DECAY[dk_at(sh * 110.0f)];
    P.ga = 0.75f; P.ta = 13.0f; P.ita = 1.0f / 13.0f;
    P.w1 = ov * 0.5f; P.w2 = ov * 0.4f;                 /* (OVERTONES: the second and third heard) */
    P.cn = sk_of(gnote(P.base + 24.0f + col * 36.0f), 1.2f); P.a2 = nz * 0.9f; P.rs = 0.0035f;   /* (NOISE, COLOUR) */
    P.a3 = ck * 0.5f * (1.0f + 0.6f * hd); P.a4 = -P.a3; P.a5 = ck * 0.7f * (1.0f + 0.6f * hd);   /* (CLICK) */
    if (md == 1u) {                                     /* MODAL: its tones side by side, a little FM */
        P.fmd *= 0.2f; P.w1 = 0.45f + ov * 0.4f; P.w2 = 0.3f + ov * 0.4f; P.ga = 0.6f;
    } else if (md == 2u) {                              /* TICK: noise ringing at its pitch, a little body */
        P.ga = 0.12f; P.cn = sk_of(gnote(P.base + col * 24.0f + hd * 6.0f), 0.14f);
        P.a2 = (0.36f + nz * 0.2f); P.rs = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f)];
    }
    if (v->choke) P.rs += 0.004f;
    if (mul) { P.r1 *= mul[0]; P.r2 *= mul[1]; }
    FAR(body_run)(v, n, &P, y);
    return v->aenv > 0.0004f || v->ms[1] * P.a2 * (md == 2u ? 10.0f : 1.0f) > 0.0004f || v->nenv * (P.w1 + P.w2) > 0.0004f;
}

/* ---- BASS: a lane's notes, an octave under its steps' (BASS_DOWN), one at a time; a SLIDE step glides into its
 * note (GLIDE: how long) without starting again. MODEL: SUB (a sine, SHAPE its overtones), 808 (a sine falling ENV
 * semitones as it starts, SHAPE how slowly), ACID (a saw to a square, SHAPE, through two filters: 24 dB, RESONANCE
 * on the second, ENV its sweep, ACCENT more of both), FM (a sine moved by another at SHAPE's ratio: 0.5 to 4; COLOUR
 * and ENV how hard), REESE (three saws, SHAPE how far apart, the two filters). SUB: a sine an octave under; DRIVE:
 * rounded off harder; CLICK: a sharper start. HOLD on: held while its step's length lasts, then DECAY; off: DECAY
 * from the start (an 808). Its states: ph 0-2 the oscillators, 4 the SUB; f the filters; fenv the filter's sweep,
 * penv the 808's fall, ms[2] the click ---- */
static inline __attribute__((always_inline)) float blep(float t, float dt)   /* (a saw's jump, smoothed: PolyBLEP) */
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
static inline __attribute__((always_inline)) float saw_b(float t, float dt) { return 2.0f * t - 1.0f - blep(t, dt); }
static __attribute__((noinline)) int m_bass(voice_t *v, uint32_t n, const uint8_t *q, float hd, float *y)
{
    static const float FM_R[6] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f};
    uint32_t md = q[D_M0] % BM_N, i, j, hold = q[D_M1] != 0u, gate = v->gate_left > 0, nz = v->noise;
    float col = (float)q[D_TONE] * (1.0f / 127.0f), res = (float)q[D_M2] * (1.0f / 127.0f), env = (float)q[D_M3] * (1.0f / 127.0f);
    float drv = (float)q[D_M5] * (1.0f / 127.0f), sh = (float)q[D_M6] * (1.0f / 127.0f), sub = (float)q[D_M7] * (1.0f / 127.0f);
    float ck = (float)q[D_SNAP] * (1.0f / 127.0f), acc = v->accent ? (float)q[D_M8] * (1.0f / 127.0f) : 0.0f;
    float tun = semis(q[D_TUNE]) + semis(q[S_TUNE]) + v->pofs - (float)BASS_DOWN;
    float p0 = v->pitch, p1, rr = 1.0f, cd, fd, pr, ae = v->aenv, fe = v->fenv, pe = v->penv, clk = v->clock, cl = v->ms[2];
    float f0 = v->f[0], f1 = v->f[1], f2 = v->f[2], f3 = v->f[3], ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2], ph4 = v->ph[4];
    float fb = v->fb1, fb2 = v->fb2, dcx = v->dc_x, dcy = v->dc_y, dg = 1.0f + drv * 5.0f, dl = 1.0f / (1.0f + drv * 1.5f), ta = 1.0f + 88.0f * (1.0f - ck), ita;
    float k2 = 2.0f - res * 1.9f - acc * res * 0.06f, rat = FM_R[(uint32_t)(sh * 5.99f)], dt1 = 1.0f + (0.05f + sh * 0.5f) * 0.0578f;
    float dt2 = 2.0f - dt1, inc = 0.0f, dinc = 0.0f, bp;
    sk_t c1 = sk_of(0.5f, 1.41f), c2 = c1;
    if (k2 < 0.06f) k2 = 0.06f;
    ita = 1.0f / ta;
    if (v->slide) for (j = 0; j < n; j += 16u) rr *= 1.0f - OSS_GLIDE[q[D_M4]];   /* (SLIDE: GLIDE's time; else on it) */
    else rr = 0.0f;
    p1 = (float)v->note + (p0 - (float)v->note) * rr;
    v->pitch = p1;
    cd = OSS_DECAY[q[D_DECAY]]; fd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.7f + 22.0f)]; pr = OSS_DECAY[dk_at(8.0f + sh * 40.0f)];
    if (v->choke) cd += 0.004f;
    for (i = 0; i < n; i++) {
        float x, o;
        if (!(i & 15u)) {                               /* (each 16 samples: the pitch, the filters) */
            float at = p0 + (p1 - p0) * (float)i / (float)n + tun, a2 = p0 + (p1 - p0) * (float)(i + 16u < n ? i + 16u : n) / (float)n + tun;
            float cut;
            if (md == BM_808) { at += env * 24.0f * pe; a2 += env * 24.0f * pe * (1.0f - pr * 16.0f); }
            inc = inc_i(at); dinc = (inc_i(a2) - inc) * (1.0f / 16.0f);
            cut = (md == BM_FM ? 76.0f + col * 40.0f : 40.0f + col * 88.0f) + (env * 72.0f + acc * 30.0f) * fe + hd * 8.0f
                + (at - 36.0f) * 0.5f;
            c1 = sk_of(gnote_i(cut), 1.41f); c2 = sk_of(gnote_i(cut), md == BM_ACID || md == BM_REESE ? k2 : 1.41f - res * 1.2f);
        }
        ph0 += inc; WRAP(ph0);
        switch (md) {
        case BM_ACID: {                                 /* a saw, to a square (a saw less one half a cycle on) */
            float h = ph0 + 0.5f;
            if (h >= 1.0f) h -= 1.0f;
            x = saw_b(ph0, inc) - sh * saw_b(h, inc);
            break;
        }
        case BM_FM: {                                   /* (the modulator's feedback: its last two outputs' mean, as a DX7's: */
            float m;                                    /*  one sample's alone rings at the top of the band) */
            ph1 += inc * rat; WRAP(ph1);
            m = sine_i(ph1 + (fb + fb2) * 0.06f); fb2 = fb; fb = m;
            x = sine_i(ph0 + m * (col * 1.5f + (env * 3.0f + acc * 1.5f) * fe + hd * 0.3f));
            break;
        }
        case BM_REESE:
            ph1 += inc * dt1; WRAP(ph1); ph2 += inc * dt2; WRAP(ph2);
            x = (saw_b(ph0, inc) + saw_b(ph1, inc * dt1) + saw_b(ph2, inc * dt2)) * 0.4f;
            break;
        default:                                        /* SUB, 808: a sine (SUB: SHAPE rounding it to more) */
            x = sine_i(ph0);
            if (md == BM_SUB && sh > 0.0f) x = softclip(x * (1.0f + sh * 4.0f)) * (1.0f / (1.0f + sh * 0.5f));
            break;
        }
        if (sub > 0.0f) { ph4 += inc * 0.5f; WRAP(ph4); x += sine_i(ph4) * sub * 0.8f; }
        if (md == BM_ACID || md == BM_REESE) x = svk(svk(x, c1, &f0, &f1, &bp), c2, &f2, &f3, &bp);
        else x = svk(x, c2, &f2, &f3, &bp);
        { float d = x - dcx + 0.997f * dcy; dcx = x; dcy = d; x = d; }   /* (no DC: FM's sidebands reach 0 Hz) */
        if (drv > 0.0f) x = softclip(x * dg) * dl;
        if (ck > 0.0f) { x += (clk < 1.0f ? ck : 0.0f) + rnd_i(&nz) * ck * cl * 0.6f; cl -= cl * CLICK_FALL; }
        o = x * ae;
        if (clk < ta) o *= clk * ita;
        y[i] = o * 0.8f;
        if (hold && gate) ae += (1.0f - ae) * 0.02f; else ae -= ae * cd;
        fe -= fe * fd; pe -= pe * pr; clk += 1.0f;
        inc += dinc;
    }
    v->aenv = ae; v->fenv = fe; v->penv = pe; v->clock = clk; v->ms[2] = cl; v->noise = nz; v->fb1 = fb; v->fb2 = fb2;
    v->dc_x = dcx; v->dc_y = dcy;
    v->f[0] = f0; v->f[1] = f1; v->f[2] = f2; v->f[3] = f3; v->ph[0] = ph0; v->ph[1] = ph1; v->ph[2] = ph2; v->ph[4] = ph4;
    return ae > 0.0004f || (hold && gate) || cl * ck > 0.0004f;
}

/* ---- the MUTANTS: HATS' and PERC's sound, each hit's knobs from its seed (oss_voice.c mut_roll): WILD how far from
 * the lane's knobs (0: as set), TYPE or MODEL ANY each its own, the knobs they don't show and the tones' spacing too.
 * Worked out as the hit begins and kept in the voice's RESONATOR states, unused here (m2: the knobs, three bytes to a
 * float; m1: the tones' spacing), so a block only reads them back ---- */
static float mut_u(uint32_t s, uint32_t k) { return (float)(mut_hash(s, k) >> 8) * (2.0f / 16777216.0f) - 1.0f; }   /* -1 .. 1 */
static uint8_t mut_j(uint32_t s, uint32_t k, uint32_t c, float w)   /* the knob c, moved up to w of its range */
{
    float x = (float)c + mut_u(s, k) * w * 127.0f;
    return (uint8_t)(x < 0.0f ? 0.0f : x > 127.0f ? 127.0f : x + 0.5f);
}
static uint8_t mut_h(uint32_t s, uint32_t k, float w, float most)   /* a knob not shown: from 0, up to w x most */
{
    float x = mut_u(s, k);
    return (uint8_t)((x < 0.0f ? -x : x) * w * most);
}
static void mut_q(uint32_t s, const uint8_t *q, uint32_t m, uint8_t *qm, float *mul)
{
    uint32_t k;
    float w = (float)q[D_WILD] * (1.0f / 127.0f);
    for (k = 0; k < NS; k++) qm[k] = q[k];
    qm[D_TUNE] = mut_j(s, 0, q[D_TUNE], w * 0.3f);
    qm[D_DECAY] = mut_j(s, 1, q[D_DECAY], w * 0.35f);
    if (qm[D_DECAY] > q[D_DECAY] + 16u) qm[D_DECAY] = (uint8_t)(q[D_DECAY] + 16u);   /* (shorter than the knob, or a little longer:
                                                         * how long it rings is the knob's) */
    if (m == 8u) {                                      /* MUTANT HATS: in HATS' places */
        qm[D_TONE] = mut_j(s, 2, q[D_TONE], w * 0.8f);
        qm[D_M0] = (uint8_t)(q[D_M0] ? (q[D_M0] - 1u) & 7u : mut_hash(s, 3) % 8u);
        qm[D_M1] = mut_j(s, 4, q[D_M1], w); qm[D_M2] = mut_j(s, 5, q[D_M2], w); qm[D_M3] = mut_j(s, 6, q[D_M3], w);
        if (qm[D_M2] < 8u) qm[D_M2] = 8u;              /* (a little noise always: GRIT's fold of the squares alone can null) */
        qm[D_M4] = mut_j(s, 7, q[D_M4], w * 0.4f);
        qm[D_M6] = mut_h(s, 8, w, 90.0f);              /* (CHICK) */
        qm[D_M7] = mut_j(s, 9, q[D_M7], w * 0.7f);     /* (TAIL: likewise) */
        if (qm[D_M7] > q[D_M7] + 16u) qm[D_M7] = (uint8_t)(q[D_M7] + 16u);
        qm[D_M8] = mut_j(s, 10, q[D_M8], w * 0.6f);    /* (GRIT, short of its last fold) */
        if (qm[D_M8] > 110u) qm[D_M8] = 110u;
        qm[D_M9] = mut_h(s, 11, w, 100.0f);            /* (SWEEP) */
        mul[0] = 1.0f;
        for (k = 1; k < 6u; k++) mul[k] = 1.0f + mut_u(s, 12u + k) * w * 0.45f;
    } else {                                            /* MUTANT PERC: in PERC's */
        int32_t r = (int32_t)(q[D_M0] < 12u ? q[D_M0] : 11u) + (int32_t)(mut_u(s, 3) * w * 6.5f);
        int32_t r2 = 7 + (int32_t)(mut_u(s, 4) * w * 7.5f);
        qm[D_M8] = mut_j(s, 2, q[D_TONE], w * 0.8f);   /* (COLOUR) */
        qm[D_M6] = (uint8_t)(q[D_M6] ? (q[D_M6] - 1u) % 3u : mut_hash(s, 5) % 3u);
        qm[D_M0] = (uint8_t)(r < 0 ? 0 : r > 11 ? 11 : r);
        qm[D_M10] = (uint8_t)(r2 < 0 ? 0 : r2 > 11 ? 11 : r2);   /* (RATIO 2) */
        qm[D_M1] = mut_j(s, 6, q[D_M1], w);            /* (DEPTH) */
        qm[D_M2] = mut_j(s, 7, q[D_M2], w * 0.7f);     /* (DROP) */
        qm[D_M3] = mut_j(s, 8, 30u, w * 0.6f);         /* (SPEED, not shown) */
        qm[D_M4] = mut_j(s, 9, q[D_M4], w);            /* (NOISE) */
        qm[D_M5] = mut_j(s, 10, q[D_M7], w);           /* (SHAPE, shown in D_M7) */
        qm[D_M7] = mut_h(s, 11, w, 80.0f);             /* (CLICK, not shown) */
        qm[D_M9] = mut_j(s, 12, q[D_M9], w);           /* (OVERTONES) */
        mul[0] = 1.0f + mut_u(s, 13) * w * 0.3f; mul[1] = 1.0f + mut_u(s, 14) * w * 0.4f;
        for (k = 2; k < 6u; k++) mul[k] = 1.0f;
    }
}
#define MUT_N 15u                                       /* (the knobs a hit moves, in HATS' places and PERC's) */
static const uint8_t MUT_AT[2][MUT_N] = {
    {D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4, D_M6, D_M7, D_M8, D_M9, D_TUNE, D_TUNE, D_TUNE},
    {D_TUNE, D_DECAY, D_M8, D_M6, D_M0, D_M10, D_M1, D_M2, D_M3, D_M4, D_M5, D_M7, D_M9, D_TUNE, D_TUNE}};
static void mut_keep(voice_t *v, uint32_t s, const uint8_t *q, uint32_t m)   /* the hit begins: its knobs into the voice */
{
    uint8_t qm[NS];
    float mul[6];
    uint32_t k;
    const uint8_t *at = MUT_AT[m - 8u];
    mut_q(s, q, m, qm, mul);
    for (k = 0; k < 6u; k++) v->m1[k] = mul[k];
    for (k = 0; k < MUT_N / 3u; k++)
        v->m2[k] = (float)((uint32_t)qm[at[3u * k]] | (uint32_t)qm[at[3u * k + 1u]] << 8 | (uint32_t)qm[at[3u * k + 2u]] << 16);
}
static void mut_get(const voice_t *v, const uint8_t *q, uint32_t m, uint8_t *qm)   /* a block: the hit's knobs back */
{
    uint32_t k;
    const uint8_t *at = MUT_AT[m - 8u];
    for (k = 0; k < NS / 4u; k++) ((uint32_t *)qm)[k] = ((const uint32_t *)q)[k];
    for (k = 0; k < MUT_N / 3u; k++) {
        uint32_t u = (uint32_t)v->m2[k];
        qm[at[3u * k]] = (uint8_t)u; qm[at[3u * k + 1u]] = (uint8_t)(u >> 8); qm[at[3u * k + 2u]] = (uint8_t)(u >> 16);
    }
}

/* ---- NOISE FX: CRACKLE (pops at DENSITY, each ringing at its own pitch, RESONANCE how long; BODY their thump; NOISE a
 * hiss; SWEEP: under half fading, over half swelling over LENGTH), IMPACT (a boom falling SWEEP's 36 semitones, a
 * noise falling with it, debris at DENSITY), ZAP (1 to 4 zaps over LENGTH, SWEEP's 48 semitones down, under half up).
 * LENGTH in 16ths of the tempo; then DECAY. CURVE: the sweep fast then slow, or slow then fast. Its states: ph[0] the
 * tone, ms 0-3 a pop's level, the hiss, the thump, a pop's pitch; f the filter ---- */
static const uint8_t NFX_LEN[7] = {1, 2, 4, 8, 16, 32, 64};
static inline __attribute__((always_inline)) float curve_of(float t, float k) { return t + k * t * (1.0f - t); }   /* (k -1..1) */
static __attribute__((noinline)) int m_noise(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t md = q[D_M0] % NM_N, i, nz = v->noise, reps = 1u + (uint32_t)((float)q[D_M2] * (3.99f / 127.0f));
    float len = FAR(seq_sixteenth)() * (float)NFX_LEN[q[D_M1] % 7u], il, col = (float)q[D_TONE] * (1.0f / 127.0f);
    float dens = (float)q[D_M2] * (1.0f / 127.0f), nl = (float)q[D_M3] * (1.0f / 127.0f), body = (float)q[D_M4] * (1.0f / 127.0f);
    float sw = (float)q[D_M5] * (1.0f / 127.0f), res = (float)q[D_M6] * (1.0f / 127.0f), drv = (float)q[D_M7] * (1.0f / 127.0f);
    float cv = ((float)q[D_M8] - 64.0f) * (1.0f / 64.0f), cd = OSS_DECAY[q[D_DECAY]], ae = v->aenv, clk = v->clock;
    float pk = v->ms[0], hs = v->ms[1], th = v->ms[2], pn = v->ms[3], ph0 = v->ph[0], f0 = v->f[0], f1 = v->f[1], bp;
    float pp = (3.0f + dens * dens * 600.0f) * (1.0f / 44100.0f), pd = 0.02f + (1.0f - col) * 0.05f, ha = 0.03f + col * col * 0.6f;
    float kq = 2.0f - res * 1.8f, inc = 0.0f, lvl = 1.0f, dg = 1.0f + drv * 4.0f, dl = 1.0f / (1.0f + drv * 1.2f);
    sk_t c = sk_of(gnote_i(pn), kq);
    if (len < 64.0f) len = 64.0f;
    il = 1.0f / len;
    if (v->choke) cd += 0.004f;
    for (i = 0; i < n; i++) {
        float x = 0.0f, t = clk * il, w = rnd_i(&nz);
        if (!(i & 15u)) {                               /* (each 16 samples: where the sweep is) */
            float tt = t < 1.0f ? t : 1.0f, u;
            if (md == NM_ZAP) { float zl = 1.0f / (float)reps, tz = tt >= 1.0f ? 1.0f : (tt - zl * (float)(uint32_t)(tt / zl)) / zl;
                                u = curve_of(tz, cv); inc = inc_i(60.0f + up + (sw - 0.5f) * 96.0f * (1.0f - u)); lvl = 1.0f - tz * 0.7f;
                                c = sk_of(gnote_i(72.0f + up + (sw - 0.5f) * 96.0f * (1.0f - u) + col * 24.0f), kq); }
            else if (md == NM_IMPACT) { u = curve_of(tt, cv); inc = inc_i(34.0f + up + sw * 36.0f * (1.0f - u)); lvl = 1.0f - 0.6f * u;
                                        c = sk_of(gnote_i(60.0f + col * 60.0f - sw * 50.0f * u + hd * 6.0f), kq); }
            else { u = curve_of(tt, cv); lvl = 1.0f + (sw - 0.5f) * 2.0f * (u - 0.5f); if (lvl < 0.0f) lvl = 0.0f; }
        }
        switch (md) {
        case NM_IMPACT:
            ph0 += inc; WRAP(ph0);
            x = sine_i(ph0) * body + svk(w, c, &f0, &f1, &bp) * nl * 1.2f;
            if (dens > 0.0f && uni_f(v) < pp * 0.3f) pk = (w < 0.0f ? -w : w);   /* (debris) */
            x += pk * w * dens * 2.0f; pk -= pk * 0.01f;
            break;
        case NM_ZAP:
            ph0 += inc; WRAP(ph0);
            x = (sine_i(ph0) * (1.0f - col * 0.6f) + sqw(ph0) * col * 0.4f) * body;
            svk(w, c, &f0, &f1, &bp); x += bp * nl * 2.0f;
            x *= lvl;
            break;
        default:                                        /* CRACKLE */
            if (uni_f(v) < pp) {                        /* a pop: how loud (mostly small), its own pitch */
                float a = uni_f(v);
                pk = a * a * a * (w < 0.0f ? -1.0f : 1.0f) + w * 0.05f;
                pn = 70.0f + col * 40.0f + uni_f(v) * 20.0f + up;
                c = sk_of(gnote_i(pn), kq);
            }
            svk(pk, c, &f0, &f1, &bp);
            th += (pk * body - th) * 0.02f;             /* (its thump) */
            hs += (w - hs) * ha;
            x = (bp * kq * 0.9f + pk * (1.0f - res) * 0.6f + th * 3.0f + hs * nl * 0.35f) * lvl;
            pk -= pk * pd;
            break;
        }
        if (md == NM_IMPACT) x *= lvl;
        if (drv > 0.0f) x = softclip(x * dg) * dl;
        if (clk < 44.0f) x *= clk * (1.0f / 44.0f);
        y[i] = x * ae * 0.8f;
        if (clk >= len) ae -= ae * cd;
        clk += 1.0f;
    }
    v->aenv = ae; v->clock = clk; v->ms[0] = pk; v->ms[1] = hs; v->ms[2] = th; v->ms[3] = pn; v->ph[0] = ph0; v->noise = nz;
    v->f[0] = f0; v->f[1] = f1;
    return ae > 0.0004f;
}

/* ---- VOX: a voice: a saw for the throat (COLOUR: dark to bright; BREATH: air), three formants for the vowel (SIZE moves
 * them: a bigger or smaller throat), moving from VOWEL to TO (MORPH: how slowly), the note's START before it (H: air
 * through them, T and K: a burst, SH: a hiss), VIBRATO coming in, GRIT a rough fry. Notes as BASS's (no octave down),
 * HOLD and SLIDE too. Its states: ph 0 the throat, 1 the vibrato; f, ms 6-7 the formants; ms 4-5 the START's filter; ms 3
 * the throat's tone; ms 1 the fry's every other; fenv how far it has moved, penv the START ---- */
static const float VXF[VW_N][3] = {{730.0f, 1090.0f, 2440.0f}, {530.0f, 1840.0f, 2480.0f}, {270.0f, 2290.0f, 3010.0f},
                                   {570.0f, 840.0f, 2410.0f}, {300.0f, 870.0f, 2240.0f}};
static const float VXA[VW_N][3] = {{1.0f, 0.5f, 0.25f}, {1.0f, 0.6f, 0.3f}, {1.0f, 0.3f, 0.3f}, {1.0f, 0.45f, 0.2f}, {1.0f, 0.3f, 0.15f}};
static const float VXB[3] = {80.0f, 100.0f, 140.0f};
static const float VXG[VW_N] = {1.3f, 1.2f, 1.1f, 1.0f, 0.9f};   /* (each vowel about as loud) */
static inline __attribute__((always_inline)) sk_t sk_hz(float hz, float bw)   /* (a band at hz, so wide: tan's series) */
{
    float g = hz * (3.14159265f / 44100.0f);
    if (g > 1.2f) g = 1.2f;
    return sk_of(g * (1.0f + g * g * (1.0f / 3.0f)), bw / hz);
}
static __attribute__((noinline)) int m_vox(voice_t *v, uint32_t n, const uint8_t *q, float hd, float *y)
{
    uint32_t a = q[D_M0] % VW_N, b = q[D_M1] % VW_N, st = q[D_M3] % VS_N, hold = q[D_M4] != 0u, gate = v->gate_left > 0, i, j, k;
    uint32_t nz = v->noise;
    float col = (float)q[D_TONE] * (1.0f / 127.0f), br = (float)q[D_M5] * (1.0f / 127.0f), vib = (float)q[D_M7] * (1.0f / 127.0f);
    float gr = (float)q[D_M9] * (1.0f / 127.0f), sz = 1.0f + ((float)q[D_M6] - 64.0f) * (0.55f / 64.0f), tun = semis(q[D_TUNE]) + semis(q[S_TUNE]) + v->pofs;
    float mo = q[D_M2] ? OSS_DECAY[dk_at(30.0f + (float)q[D_M2] * 0.75f)] * 16.0f : 0.0f, mp = v->fenv, pe = v->penv;
    float p0 = v->pitch, p1, rr = 1.0f, ae = v->aenv, clk = v->clock, cd = OSS_DECAY[q[D_DECAY]], ph0 = v->ph[0], ph1 = v->ph[1];
    float s0 = v->f[0], s1 = v->f[1], s2 = v->f[2], s3 = v->f[3], s4 = v->ms[6], s5 = v->ms[7], c0 = v->ms[4], c1 = v->ms[5];
    float tl = v->ms[3], fry = v->ms[1] != 0.0f ? v->ms[1] : 1.0f, tk = 0.1f + col * 0.85f, inc = 0.0f, dinc = 0.0f, bp;
    float pr = st == VS_T ? 0.01f : st == VS_K ? 0.004f : st == VS_SH ? 0.0007f : 0.0012f, kv[3], av[3], vgn = VXG[a];
    sk_t cf[3], cs = sk_of(0.5f, 1.0f);
    if (v->slide) for (j = 0; j < n; j += 16u) rr *= 1.0f - OSS_GLIDE[q[D_M8]]; else rr = 0.0f;
    p1 = (float)v->note + (p0 - (float)v->note) * rr;
    v->pitch = p1;
    if (v->choke) cd += 0.004f;
    if (st == VS_T) cs = sk_hz(4500.0f, 3000.0f); else if (st == VS_K) cs = sk_hz(1700.0f, 900.0f); else if (st == VS_SH) cs = sk_hz(3200.0f, 1600.0f);
    for (k = 0; k < 3u; k++) { kv[k] = 0.0f; av[k] = 0.0f; cf[k] = cs; }
    for (i = 0; i < n; i++) {
        float x, o, w = rnd_i(&nz), vg;
        if (!(i & 15u)) {                               /* (each 16 samples: the pitch, the vowel where it's moved to) */
            float d = vib * 0.6f * (clk < 11025.0f ? clk * (1.0f / 11025.0f) : 1.0f) * sine_i(ph1);
            float at = p0 + (p1 - p0) * (float)i / (float)n + tun + d;
            ph1 += 5.5f * 16.0f / 44100.0f; WRAP(ph1);
            inc = inc_i(at); dinc = 0.0f;
            mp += (1.0f - mp) * mo;
            vgn = VXG[a] + (VXG[b] - VXG[a]) * mp;
            for (k = 0; k < 3u; k++) {
                float hz = (VXF[a][k] + (VXF[b][k] - VXF[a][k]) * mp) * sz;
                av[k] = (VXA[a][k] + (VXA[b][k] - VXA[a][k]) * mp) * hz * (1.0f / 500.0f);   /* (x hz: the saw's 1/n undone) */
                cf[k] = sk_hz(hz, VXB[k] * sz);
                kv[k] = VXB[k] * sz / hz;
            }
        }
        ph0 += inc * (1.0f + gr * 0.004f * w); inc += dinc;
        if (ph0 >= 1.0f) { ph0 -= 1.0f; if (ph0 >= 1.0f) ph0 = 0.0f; fry = fry > 0.0f && gr > 0.0f ? -(1.0f - gr * 0.7f) : 1.0f; }   /* (GRIT: every other period softer) */
        x = saw_b(ph0, inc) * (fry < 0.0f ? -fry : 1.0f);
        tl += (x - tl) * tk; x = tl;                    /* (the throat's tone: COLOUR) */
        vg = st == VS_H || st == VS_SH ? 1.0f - pe : 1.0f;   /* (H and SH: the voice comes in as the air goes) */
        x = x * vg + w * (br * 0.5f + (st == VS_H ? pe * 1.5f : 0.0f));
        svk(x, cf[0], &s0, &s1, &bp); o = bp * kv[0] * av[0];
        svk(x, cf[1], &s2, &s3, &bp); o += bp * kv[1] * av[1];
        svk(x, cf[2], &s4, &s5, &bp); o += bp * kv[2] * av[2] * (1.0f + hd * 0.5f);
        o *= vgn;
        if (st == VS_T || st == VS_K || st == VS_SH) { svk(w, cs, &c0, &c1, &bp); o += bp * pe * (st == VS_SH ? 0.45f : 1.4f); }
        o *= 2.4f * ae;
        if (clk < 441.0f) o *= clk * (1.0f / 441.0f);
        y[i] = o;
        if (hold && gate) ae += (1.0f - ae) * 0.01f; else ae -= ae * cd;
        pe -= pe * pr; clk += 1.0f;
    }
    v->aenv = ae; v->fenv = mp; v->penv = pe; v->clock = clk; v->noise = nz; v->ph[0] = ph0; v->ph[1] = ph1;
    v->f[0] = s0; v->f[1] = s1; v->f[2] = s2; v->f[3] = s3; v->ms[6] = s4; v->ms[7] = s5; v->ms[4] = c0; v->ms[5] = c1;
    v->ms[3] = tl; v->ms[1] = fry;
    return ae > 0.0004f || (hold && gate);
}

/* ---- GLITCH: each hit a new glitch from its seed (as the mutants: WILD how far, LOCK, KEEP). MODEL: BITS (a shift
 * register's noise, long or short: hiss or a metal buzz), BUZZ (a pulse jumping pitch at RATE, JITTER how far), MODEM
 * (two tones switching at RATE, a chirp between), STUTTER (a blip, again and again at RATE, each SWEEP further); CRUSH:
 * held samples, fewer bits; CHOP: cut on and off at RATE; COLOUR: a low pass; DRIVE. A hit's own (from its seed, as it
 * begins, in m1 and m2): its model, how far up, how much faster, more jitter, the chop's phase, more crush; the short
 * register, more sweep, the pulse's width, the second tone, the blip's length ---- */
static void glitch_keep(voice_t *v, uint32_t s, const uint8_t *q)
{
    float w = (float)q[D_WILD] * (1.0f / 127.0f);
    v->m1[0] = (float)(q[D_M0] % GM_N ? q[D_M0] % GM_N : 1u + mut_hash(s, 1) % 4u);
    v->m1[1] = mut_u(s, 2) * w * 12.0f;
    v->m1[2] = 1.0f + mut_u(s, 3) * w * 0.8f;
    v->m1[3] = (mut_u(s, 4) * 0.5f + 0.5f) * w * 0.5f;
    v->m1[4] = mut_u(s, 5) * 0.5f + 0.5f;
    v->m1[5] = (mut_u(s, 6) * 0.5f + 0.5f) * w * 0.4f;
    v->m2[0] = mut_hash(s, 7) & 1u ? 1.0f : 0.0f;
    v->m2[1] = mut_u(s, 8) * w * 24.0f;
    v->m2[2] = 0.15f + (mut_u(s, 9) * 0.5f + 0.5f) * 0.35f;
    v->m2[3] = 1.2f + (mut_u(s, 10) * 0.5f + 0.5f) * (0.6f + w * 1.2f);
    v->m2[4] = 200.0f + (mut_u(s, 11) * 0.5f + 0.5f) * 1400.0f;
    v->noise = s | 1u;
    v->lfsr = (uint16_t)(s >> 8 | 1u);
}
static __attribute__((noinline)) int m_glitch(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t md = (uint32_t)v->m1[0] % GM_N, i, nz = v->noise, lf = v->lfsr, shorty = v->m2[0] > 0.5f;
    float col = (float)q[D_TONE] * (1.0f / 127.0f), rate = (float)q[D_M1] * (1.0f / 127.0f), cr = (float)q[D_M2] * (1.0f / 127.0f) + v->m1[5];
    float ji = (float)q[D_M3] * (1.0f / 127.0f) + v->m1[3], ch = (float)q[D_M4] * (1.0f / 127.0f), drv = (float)q[D_M6] * (1.0f / 127.0f);
    float sw = ((float)q[D_M7] - 64.0f) * (24.0f / 64.0f) + v->m2[1], cd = OSS_DECAY[q[D_DECAY]], ae = v->aenv, clk = v->clock;
    float ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2], gt = v->ph[3], hv = v->ms[0], hc = v->ms[1], hx = v->ms[2], nx = v->ms[3];
    float jo = v->ms[4], lp = v->f[0], ival = 44100.0f / ((2.0f + rate * rate * 60.0f) * v->m1[2]), la = 0.02f + col * col * 0.98f;
    float hold, qs, iqs;
    float dg = 1.0f + drv * 5.0f, dl = 1.0f / (1.0f + drv * 1.5f), inc = 0.0f, pw = v->m2[2], r2 = v->m2[3], gl = v->m2[4];
    float base = 60.0f + up + v->m1[1] + hd * 3.0f;
    if (ch > 1.0f) ch = 1.0f;
    if (cr > 1.0f) cr = 1.0f;                           /* (before its bits: 3 at most of them gone .. 12) */
    hold = 1.0f + cr * cr * 40.0f; qs = cr > 0.0f ? (float)(1u << (uint32_t)(15.0f - cr * 12.0f)) : 0.0f; iqs = qs > 0.0f ? 1.0f / qs : 0.0f;
    if (v->choke) cd += 0.004f;
    for (i = 0; i < n; i++) {
        float x;
        if (!(i & 15u)) inc = inc_i(base + jo + sw * (clk * (1.0f / 44100.0f) < 1.0f ? clk * (1.0f / 44100.0f) : 1.0f));
        if (clk >= nx) {                                /* (RATE: a jump, a switch, a blip again) */
            nx = clk + ival * (1.0f - 0.5f * ji * uni_f(v));
            jo = md == GM_STUTTER ? jo + sw * 0.15f : rnd_i(&nz) * ji * 24.0f;
            if (md == GM_MODEM) ph2 = ph2 > 0.5f ? 0.0f : 1.0f;
            gt = 0.0f;
        }
        switch (md) {
        case GM_BUZZ:
            ph0 += inc; WRAP(ph0); x = ph0 < pw ? 1.0f : -1.0f; break;
        case GM_MODEM:                                  /* (two tones: which one, ph2) */
            ph0 += inc * (ph2 > 0.5f ? r2 : 1.0f); WRAP(ph0); x = sine_i(ph0) * 0.7f + sqw(ph0) * 0.3f; break;
        case GM_STUTTER:                                /* (a blip of gl samples, from each jump) */
            ph0 += inc; WRAP(ph0);
            x = gt < gl ? (sqw(ph0) * 0.6f + rnd_i(&nz) * 0.4f) * (1.0f - gt / gl) : 0.0f;
            gt += 1.0f;
            break;
        default:                                        /* BITS: the register clocked at the pitch (x 8) */
            ph0 += inc * 8.0f;
            if (ph0 >= 1.0f) {
                uint32_t bt = (lf ^ (lf >> (shorty ? 6u : 1u))) & 1u;
                ph0 -= (float)(uint32_t)ph0;
                lf = (lf >> 1) | bt << 14;
            }
            x = lf & 1u ? 0.8f : -0.8f;
            break;
        }
        if (cr > 0.0f) {                                /* CRUSH: held, and fewer bits */
            if (hc <= 0.0f) { hv = qs > 0.0f ? (float)(int32_t)(x * qs) * iqs : x; hc = hold; }
            hc -= 1.0f; x = hv;
        }
        if (ch > 0.0f && ph1 < 0.5f) x *= 1.0f - ch * 0.92f;   /* CHOP (never quite all) */
        ph1 += 1.0f / ival; if (ph1 >= 1.0f) ph1 -= 1.0f;
        lp += (x - lp) * la; x = lp;
        if (drv > 0.0f) x = softclip(x * dg) * dl;
        hx = x;
        if (clk < 44.0f) x *= clk * (1.0f / 44.0f);
        y[i] = x * ae * 1.1f;
        ae -= ae * cd; clk += 1.0f;
    }
    v->aenv = ae; v->clock = clk; v->ph[0] = ph0; v->ph[1] = ph1; v->ph[2] = ph2; v->ph[3] = gt; v->ms[0] = hv; v->ms[1] = hc;
    v->ms[2] = hx; v->ms[3] = nx; v->ms[4] = jo; v->f[0] = lp; v->noise = nz; v->lfsr = (uint16_t)lf;
    return ae > 0.0004f;
}

/* a machine's block into the lane's bus: the choke's cut, the lane's filter, its level */
typedef struct { sk_t cf; float fk, level; uint32_t ft, lim; } mout_t;   /* (ft 3: no filter; lim: a mutant's, eased past 2) */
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
    if (P->lim) for (i = 0; i < n; i++) {              /* (a mutant: past 2, eased, a corner's ringing kept from clipping) */
        float y = yb[i], a = y < 0.0f ? -y : y;
        if (a > 2.0f) { a -= 2.0f; y = (y < 0.0f ? -1.0f : 1.0f) * (2.0f + a / (1.0f + a)); }
        bus[i] += y * level;
    } else for (i = 0; i < n; i++) bus[i] += yb[i] * level;
    v->lf1 = l1; v->lf2 = l2; v->cph = cph;
}

static void run_machine(voice_t *v, uint32_t n, const uint8_t *q, float *bus)
{
    uint32_t k, m = (uint32_t)(q[D_DRUM] - DR_MHATS) % NMACH, mb = m == 8u ? 0u : m == 9u ? 7u : m;   /* (mb: the mutants' */
    int bass = m == 10u;
    float yb[BLK], level, up, hd, mul[6];               /*  own machine) */
    uint8_t qm[NS] __attribute__((aligned(4)));
    int alive;
    up = semis(q[S_TUNE]) + semis(q[D_TUNE]) + v->pofs + (float)v->note - 48.0f;
    if (m == 1u || m == 5u) up = semis(q[S_TUNE]) + v->pofs + (float)v->note - 48.0f + (m == 5u ? semis(q[D_TUNE]) * 0.5f : 0.0f);
    hd = (v->vel - 0.6f) * 2.5f * (float)q[S_VELO] * (1.0f / 127.0f);   /* (how much harder than usual: -1 .. 1) */
    hd = hd < -1.0f ? -1.0f : hd > 1.0f ? 1.0f : hd;
    if (v->fresh) {
        v->fresh = 0;
        if (m == 8u || m == 9u) mut_keep(v, mut_now[(v->trk - NTRACK) % NLANE], q, m);
        m = mb;
        v->astage = 1u; v->aenv = 1.0f; v->penv = 1.0f; v->nenv = 1.0f; v->clock = 0.0f; v->choke = 0; v->cph = 1.0f;
        for (k = 0; k < 8u; k++) { v->ph[k] = 0.0f; v->ms[k] = 0.0f; }
        v->f[0] = v->f[1] = v->f[2] = v->f[3] = 0.0f;
        v->fb1 = v->fb2 = 0.0f;
        v->lf1 = v->lf2 = 0.0f;
        if (m == 3u || m == 4u || m == 6u || m == 7u)   /* (the pitch's fall from the top; the snare's ring and snap; */
            v->ms[0] = v->ms[1] = v->ms[2] = 1.0f;     /*  the body's noise and click) */
        if (m == 4u || m == 6u || m == 7u) v->ms[3] = 1.0f;   /* (PERC's depth) */
        if (m >= 3u) v->ms[4] = 1.0f;                   /* (the clap's room, the snare's; BEND's fall from the top) */
        if (m == 0u || m == 2u) v->ms[5] = 1.0f;        /* (TAIL's fade) */
        if (m == 5u) v->aenv = 0.0f;                    /* (no tail before the last burst) */
        if (bass) { v->ms[4] = 0.0f; v->fenv = 1.0f; v->ms[2] = 1.0f; v->pitch = (float)v->note; }   /* (BASS: on its note) */
        if (m == 11u || m == 12u || m == 13u) { v->ms[4] = 0.0f; v->fenv = 0.0f; v->penv = 1.0f; v->pitch = (float)v->note; }
        if (m == 12u) v->ms[3] = 0.0f;                  /* (VOX: the throat from nothing) */
        if (m == 13u) { glitch_keep(v, mut_now[(v->trk - NTRACK) % NLANE], q); v->ms[3] = 0.0f; v->ph[1] = 0.5f + 0.49f * v->m1[4]; }   /* (CHOP:
                                                         * from its open half) */
        ly_start(v, q);
    }
    if (!v->astage) return;
    level = level_of(v, q) * 0.8f;
    m = (uint32_t)(q[D_DRUM] - DR_MHATS) % NMACH;
    if (m == 8u || m == 9u) {                           /* the mutants: this hit's knobs */
        mut_get(v, q, m, qm);
        for (k = 0; k < 6u; k++) mul[k] = v->m1[k];
        up += semis(qm[D_TUNE]) - semis(q[D_TUNE]);
        level *= 0.85f;                                 /* (room for the knobs' corners no one sound would sit in) */
        alive = m == 8u ? m_hats(v, n, qm, up, hd, yb, mul) : m_perc(v, n, qm, up, hd, yb, mul);
    } else switch (m) {
    case 10: alive = m_bass(v, n, q, hd, yb); break;
    case 11: alive = m_noise(v, n, q, up, hd, yb); break;
    case 12: alive = m_vox(v, n, q, hd, yb); break;
    case 13: alive = m_glitch(v, n, q, up, hd, yb); break;
    case 0: alive = m_hats(v, n, q, up, hd, yb, 0); break;
    case 1: alive = m_shaker(v, n, q, up, hd, yb); break;
    case 2: alive = m_cymbals(v, n, q, up, hd, yb); break;
    case 3: alive = m_snare(v, n, q, up, hd, yb); break;
    case 4: alive = m_kick(v, n, q, up, hd, yb); break;
    case 5: alive = m_clap(v, n, q, up, hd, yb); break;
    case 6: alive = m_tom(v, n, q, up, hd, yb); break;
    default: alive = m_perc(v, n, q, up, hd, yb, 0); break;
    }
    {                                                   /* the choke's cut, the lane's filter (low, high, band; fully open: none) */
        uint32_t ft = q[D_FTYPE] % 3u, fc = q[D_CUTOFF];
        mout_t P;
        P.ft = !(ft == 0u && fc >= 127u) && !(ft == 1u && fc == 0u) ? ft : 3u;
        P.fk = 2.0f - (float)q[D_RESO] * (1.85f / 127.0f);
        P.cf = sk_of(lerp_tab(OSS_G, 143u, 24.0f + (float)fc * 0.88f), P.fk);
        P.level = level; P.lim = m == 8u || m == 9u;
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
    static const uint8_t W[NMACH] = {4, 3, 6, 5, 3, 3, 5, 3, 4, 3, 4, 4, 5, 3};   /* HATS SHAKER CYMBALS SNARE KICK CLAP TOM PERC, the mutants,
                                                                         * BASS, NOISE FX, VOX, GLITCH */
    uint32_t w = IS_MACH(s[D_DRUM]) ? W[s[D_DRUM] - DR_MHATS] : 4u, md = s[D_M6] & 7u;
    if (s[D_DRUM] == DR_MKICK && (md >= 4u || (s[D_M5] && (md == 0u || md == 3u)))) w++;   /* (KICK's loop from the flash, */
    if (s[D_DRUM] == DR_MSNARE && md == 7u) w++;        /*  RIMSHOT's two tones more: measured, 16 lanes of each) */
    return w + (s[D_LKIND] && s[D_LKIND] < LK_N && s[D_LLEVEL] ? 1u : 0u);
}
