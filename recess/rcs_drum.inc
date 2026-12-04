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
 * The LAYER, on any lane (the classics too): BODY, NOISE, CLICK or METAL under the drum, its own envelope. */

static float gnote(float note) { return lerp_tab(OSS_G, 143u, note < 0.0f ? 0.0f : note > 143.0f ? 143.0f : note); }
static float sqw(float ph) { return ph < 0.5f ? 1.0f : -1.0f; }
static float uni_f(voice_t *v) { return rnd_f(v) * 0.5f + 0.5f; }
static uint32_t dk_at(float x) { return x < 0.0f ? 0u : x > 127.0f ? 127u : (uint32_t)x; }
#define WRAP(p) do { if ((p) >= 1.0f) (p) -= (float)(uint32_t)(p); } while (0)
#define CLICK_FALL 0.012f                               /* (a click's fall: ~2 ms) */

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
    float lv = (float)q[D_LLEVEL] * (1.0f / 127.0f) * level * 0.9f, tn = (float)q[D_LTUNE], cd, g, bp, inc, inc2;
    if (v->ly[1] < 0.0004f || !kind || kind >= LK_N) { v->ly[1] = 0.0f; return; }
    cd = OSS_DECAY[kind == LK_CLICK ? q[D_LDECAY] / 4u : q[D_LDECAY]];
    if (v->choke) cd += 0.004f;
    switch (kind) {
    case LK_BODY:                                       /* a low sine, an octave falling to it fast */
        inc = inc_of(28.0f + tn * 0.5f + 12.0f * v->ly[2]);
        for (i = 0; i < n; i++) {
            v->ly[0] += inc; WRAP(v->ly[0]);
            bus[i] += sine(v->ly[0]) * v->ly[1] * lv;
            v->ly[1] -= v->ly[1] * cd;
        }
        v->ly[2] *= 0.83f;                              /* (a block's fall: ~7 ms) */
        break;
    case LK_NOISE:                                      /* noise in a band */
        g = gnote(60.0f + tn * 0.55f);
        for (i = 0; i < n; i++) {
            svf(rnd_f(v), g, 1.0f, &v->ly[3], &v->ly[4], &bp);
            bus[i] += bp * 1.4f * v->ly[1] * lv;
            v->ly[1] -= v->ly[1] * cd;
        }
        break;
    case LK_CLICK: {                                    /* a click: its first sample, then a high burst */
        float lp;
        g = gnote(70.0f + tn * 0.5f);
        for (i = 0; i < n; i++) {
            float x = rnd_f(v);
            lp = svf(x, g, 1.4f, &v->ly[3], &v->ly[4], &bp);
            bus[i] += ((x - lp) * 0.8f + (v->ly[2] > 0.5f ? 1.0f : 0.0f)) * v->ly[1] * lv;
            v->ly[2] = 0.0f;
            v->ly[1] -= v->ly[1] * cd;
        }
        break;
    }
    default:                                            /* METAL: a sine moved by another at an odd ratio */
        inc = inc_of(72.0f + tn * 0.4f); inc2 = inc * 1.47f;
        for (i = 0; i < n; i++) {
            v->ly[5] += inc2; WRAP(v->ly[5]);
            v->ly[0] += inc; WRAP(v->ly[0]);
            bus[i] += sine(v->ly[0] + 0.6f * sine(v->ly[5])) * v->ly[1] * lv;
            v->ly[1] -= v->ly[1] * cd;
        }
        break;
    }
}

/* ---- the machines: each writes n samples into y; 1 while it still sounds ---- */
static int m_hats(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i, k, type = q[D_M0] & 3u, hold = 1u + (uint32_t)((float)q[D_M1] * (6.0f / 127.0f));
    float me = (float)q[D_M1] * (1.0f / 127.0f), nz = (float)q[D_M2] * (1.0f / 127.0f), r = (float)q[D_M3] * (1.0f / 127.0f);
    float a = (float)q[D_M4] * (1.0f / 127.0f), c = (float)q[D_TONE] * (1.0f / 127.0f);
    float bm = inc_of(57.0f + up) / inc_of(57.0f), inc[6], g1, g2, k2 = 2.0f - r * 1.85f, cd, chick, ta, tg, lp, bp, x, t;
    float *ph = v->ph, *s = v->ms;
    cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f + hd * 6.0f)];
    if (v->choke) cd += 0.004f;
    chick = (1.0f - a) * 0.5f * (1.0f + 0.5f * hd);
    ta = 1.0f + a * a * 880.0f;
    tg = type == 1u || type == 3u ? 1.0f : type == 2u ? 1.6f : 1.8f;   /* (each type about as loud) */
    g1 = gnote(94.0f + c * 30.0f + hd * 8.0f + v->penv * 6.0f);
    g2 = gnote(99.0f + c * 30.0f + hd * 8.0f);
    if (type == 2u) {                                   /* RING: three pairs */
        static const float RR[3] = {1.0f, 1.31f, 1.71f};
        for (k = 0; k < 3u; k++) { inc[k] = 380.0f * bm * RR[k] * (1.0f / 44100.0f); inc[k + 3u] = inc[k] * (1.37f + 1.2f * me); }
    } else if (type == 3u) {                            /* FM: a carrier high up, its modulator at an odd ratio */
        inc[0] = 2900.0f * bm * (1.0f / 44100.0f); inc[1] = inc[0] * (1.41f + 2.1f * me);
    } else for (k = 0; k < 6u; k++) inc[k] = 380.0f * bm * (1.0f + (HAT_R[k] - 1.0f) * (0.35f + 1.3f * me)) * (1.0f / 44100.0f);
    for (i = 0; i < n; i++) {
        float tone = 0.0f, e;
        switch (type) {
        case 1:                                         /* NOISE: held a few samples by METAL (grit) */
            if (s[0] <= 0.0f) { s[1] = rnd_f(v); s[0] = (float)hold; }
            s[0] -= 1.0f; tone = s[1]; break;
        case 2:
            for (k = 0; k < 6u; k++) { ph[k] += inc[k]; WRAP(ph[k]); }
            tone = (sqw(ph[0]) * sqw(ph[3]) + sqw(ph[1]) * sqw(ph[4]) + sqw(ph[2]) * sqw(ph[5])) * (1.0f / 3.0f); break;
        case 3:
            ph[1] += inc[1]; WRAP(ph[1]); ph[0] += inc[0]; WRAP(ph[0]);
            t = sine(ph[1] + v->fb1 * 0.25f); v->fb1 = t;
            tone = sine(ph[0] + t * (1.0f + 2.5f * me)); break;
        default:
            for (k = 0; k < 6u; k++) { ph[k] += inc[k]; WRAP(ph[k]); tone += sqw(ph[k]); }
            tone *= 1.0f / 6.0f; break;
        }
        x = type == 1u ? tone : tone * (1.0f - nz) + rnd_f(v) * nz;
        lp = svf(x, g1, 1.4f, &v->f[0], &v->f[1], &bp);
        x = x - lp - 1.4f * bp;                         /* (high-passed) */
        svf(x, g2, k2, &v->f[2], &v->f[3], &bp);
        e = v->aenv + v->penv * chick;
        if (v->clock < ta) e *= v->clock / ta;
        y[i] = (x * (1.0f - 0.5f * r) + bp * r * 1.6f) * e * tg;
        v->aenv -= v->aenv * cd;
        v->penv -= v->penv * 0.0035f;
        v->clock += 1.0f;
    }
    return v->aenv > 0.0004f || v->penv * chick > 0.0004f;
}

static int m_shaker(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i, ns = 1u + (q[D_M1] & 3u);
    float g = (float)q[D_M0] * (1.0f / 127.0f), c = (float)q[D_TONE] * (1.0f / 127.0f), sp = (float)q[D_M2] * (1.0f / 127.0f);
    float ac = (float)q[D_M3] * (1.0f / 127.0f), sh = (float)q[D_M4] * (1.0f / 127.0f), r = (float)q[D_M5] * (1.0f / 127.0f);
    float cde = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.63f)], p = (0.0015f + g * g * 0.35f) * (1.0f + 0.4f * hd);
    float gd = 0.95f - g * 0.1f, gb = gnote(88.0f + c * 34.0f + hd * 5.0f + up * 0.5f), kb = 1.6f - r * 1.45f;
    float gs = gnote(64.0f + c * 10.0f + up * 0.5f), gap = (0.015f + sp * sp * 0.165f) * 44100.0f, bp, bp2, lp;
    float *s = v->ms;                                   /* (s[0] the energy, s[1] the grains' level, s[2] the next stroke, s[3] strokes) */
    if (v->choke) cde += 0.004f;
    if (p > 0.6f) p = 0.6f;
    for (i = 0; i < n; i++) {
        float exc, o;
        if (s[3] < (float)ns && v->clock >= s[2]) {     /* the next stroke */
            s[0] = (s[0] > 1.0f - ac * 0.7f ? s[0] : 1.0f - ac * 0.7f) * (0.9f + 0.2f * uni_f(v));
            s[3] += 1.0f; s[2] += gap * (0.92f + 0.16f * uni_f(v));
        }
        if (uni_f(v) < p * s[0]) s[1] += (0.3f + 0.7f * uni_f(v)) * (0.6f + 0.4f * s[0]);
        exc = rnd_f(v) * s[1];
        s[1] *= gd;
        lp = svf(exc, gb, kb, &v->f[0], &v->f[1], &bp);
        svf(exc, gs, 0.25f, &v->f[2], &v->f[3], &bp2);
        o = bp * (1.2f + r) + (exc - lp) * 0.3f + bp2 * sh * 0.6f;
        y[i] = o * 0.7f;
        s[4] += ((o < 0.0f ? -o : o) - s[4]) * 0.01f;
        s[0] -= s[0] * cde;
        v->clock += 1.0f;
    }
    v->aenv = s[0] + s[1] + s[4];                       /* (for the voice's loudness and its end) */
    return s[3] < (float)ns || s[0] > 0.001f || s[1] > 0.001f || s[4] > 0.0003f;
}

static int m_cymbals(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i, k, type = q[D_M0] & 3u;
    float c = (float)q[D_TONE] * (1.0f / 127.0f), sz = (float)q[D_M1] * (1.0f / 127.0f), bl = (float)q[D_M2] * (1.0f / 127.0f);
    float wa = (float)q[D_M3] * (1.0f / 127.0f), shm = (float)q[D_M4] * (1.0f / 127.0f);
    float bm = inc_of(57.0f + up - sz * 12.0f) / inc_of(57.0f), base = CYM_HZ[type] * bm, inc[6], bi[3], g1, g2, cd, cb, lp, bp;
    float *ph = v->ph, *s = v->ms, dip = type == 2u ? 1.0f - 0.03f * v->penv : 1.0f, lfo, am;
    cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f + sz * 15.0f + hd * 6.0f)];
    cb = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f + (type == 1u ? 15.0f : 5.0f) + sz * 10.0f)];
    if (v->choke) { cd += 0.004f; cb += 0.004f; }
    s[0] += 5.3f * (float)n * (1.0f / 44100.0f); WRAP(s[0]);   /* (SHIMMER's beat) */
    lfo = sine(s[0]);
    am = 1.0f - shm * 0.35f * (0.5f + 0.5f * lfo);
    for (k = 0; k < 6u; k++) inc[k] = base * CYM_R[type][k] * dip * (1.0f / 44100.0f) * (k == 1u || k == 4u ? 1.0f + shm * 0.006f * lfo : 1.0f);
    for (k = 0; k < 3u; k++) { static const float BR[3] = {1.0f, 2.32f, 3.81f}; bi[k] = base * (type == 1u ? 1.6f : 1.25f) * BR[k] * (1.0f / 44100.0f); }
    g1 = gnote(92.0f + c * 32.0f + hd * 8.0f + v->penv * 10.0f);
    g2 = gnote(99.0f + c * 30.0f);
    for (i = 0; i < n; i++) {
        float w = 0.0f, b, e = v->clock < 22.0f ? v->clock * (1.0f / 22.0f) : 1.0f;
        for (k = 0; k < 6u; k++) { ph[k] += inc[k]; WRAP(ph[k]); w += sqw(ph[k]); }
        w = w * (1.0f / 6.0f) + rnd_f(v) * 0.35f;
        if (type == 2u) w = fold(w * (1.8f + 1.2f * (1.0f - c)));
        lp = svf(w, g1, 1.4f, &v->f[0], &v->f[1], &bp);
        w = w - lp - 1.4f * bp;
        svf(w, g2, 0.6f, &v->f[2], &v->f[3], &bp);
        w += bp * 0.5f;
        ph[6] += bi[0]; WRAP(ph[6]); ph[7] += bi[1]; WRAP(ph[7]); s[1] += bi[2]; WRAP(s[1]);
        b = sine(ph[6]) + sine(ph[7]) * 0.6f + sine(s[1]) * 0.35f;
        y[i] = (w * wa * v->aenv * am * 1.6f + b * bl * v->nenv * 0.5f * (1.0f + v->penv * 0.5f)) * e;
        v->aenv -= v->aenv * cd;
        v->nenv -= v->nenv * cb;
        v->penv -= v->penv * 0.0045f;
        v->clock += 1.0f;
    }
    return v->aenv * wa > 0.0004f || v->nenv * bl > 0.0004f;
}

static int m_snare(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i;
    float sn = (float)q[D_M0] * (1.0f / 127.0f) * (1.0f + 0.4f * hd), sp = (float)q[D_SNAP] * (1.0f / 127.0f) * (1.0f + 0.6f * hd);
    float te = (float)q[D_M1] * (1.0f / 127.0f), c = (float)q[D_TONE] * (1.0f / 127.0f), rg = (float)q[D_M3] * (1.0f / 127.0f);
    float f1 = inc_of(54.0f + up), cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.7f)], c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.5f + rg * 50.0f)];
    float cn = OSS_DECAY[dk_at((float)q[D_M2] * 0.8f + hd * 5.0f)], g1 = gnote(100.0f + c * 30.0f + hd * 8.0f), g2 = gnote(70.0f);
    float *ph = v->ph, *s = v->ms, lp1, lp2, bp;
    if (v->choke) { cd += 0.004f; cn += 0.004f; c2 += 0.004f; }
    for (i = 0; i < n; i++) {
        float f = f1 * (1.0f + te * 0.6f * s[0]), body, wire, snap, nz = rnd_f(v);
        ph[0] += f; WRAP(ph[0]); ph[1] += f * 1.59f; WRAP(ph[1]);
        body = sine(ph[0]) * v->aenv + sine(ph[1]) * (0.35f + 0.4f * rg) * s[1];
        if (rg > 0.05f) { ph[2] += f * 2.14f; WRAP(ph[2]); body += sine(ph[2]) * rg * 0.5f * s[1]; }
        lp1 = svf(nz, g1, 1.2f, &v->f[0], &v->f[1], &bp);
        lp2 = svf(lp1, g2, 1.4f, &v->f[2], &v->f[3], &bp);
        wire = (lp1 - lp2) * v->nenv * sn * 1.2f * (v->clock < 44.0f ? v->clock * (1.0f / 44.0f) : 1.0f);
        ph[3] += f1 * 4.0f; WRAP(ph[3]);
        snap = (nz * 0.7f + sine(ph[3]) * 0.5f) * s[2] * sp * 1.3f;
        y[i] = (body * 0.9f + wire + snap) * 0.75f;
        v->aenv -= v->aenv * cd;
        s[1] -= s[1] * c2;
        v->nenv -= v->nenv * cn;
        s[0] -= s[0] * 0.0012f;
        s[2] -= s[2] * CLICK_FALL;
        v->clock += 1.0f;
    }
    return v->aenv > 0.0004f || v->nenv * sn > 0.0004f || s[1] > 0.0004f || s[2] > 0.001f;
}

static int m_kick(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i;
    float dr = (float)q[D_M0] * (48.0f / 127.0f) + hd * 4.0f, spd = (float)q[D_M1] * (1.0f / 127.0f), ck = (float)q[D_SNAP] * (1.0f / 127.0f) * (1.0f + 0.6f * hd);
    float sh = (float)q[D_M2] * (1.0f / 127.0f), bm = (float)q[D_M3] * (1.0f / 127.0f), tg = (float)q[D_M4] * (1.0f / 127.0f);
    float base = 31.0f + up, cp = OSS_DECAY[dk_at((1.0f - spd) * 40.0f)], cd = OSS_DECAY[q[D_DECAY]] * (1.0f + 3.0f * tg);
    float cb = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f + 15.0f)], ib = inc_of(base - 12.0f), hold = tg * 0.06f * 44100.0f, gc = gnote(100.0f);
    float norm = 1.0f / (1.0f + sh * 0.6f), *ph = v->ph, *s = v->ms, lp, bp;
    if (v->choke) { cd += 0.004f; cb += 0.004f; }
    for (i = 0; i < n; i++) {
        float o, nz = rnd_f(v);
        ph[0] += inc_of(base + dr * s[0]); WRAP(ph[0]);
        ph[1] += ib; WRAP(ph[1]);
        o = softclip(sine(ph[0]) * (1.0f + sh * 5.0f)) * norm * v->aenv * 0.9f + sine(ph[1]) * v->nenv * bm * 0.7f;
        lp = svf(nz, gc, 1.4f, &v->f[0], &v->f[1], &bp);
        o += ((nz - lp) * 0.6f + (v->clock < 1.0f ? 1.0f : 0.0f)) * s[1] * ck;
        y[i] = o;
        if (v->clock >= hold) v->aenv -= v->aenv * cd;
        v->nenv -= v->nenv * cb;
        s[0] -= s[0] * cp;
        s[1] -= s[1] * CLICK_FALL;
        v->clock += 1.0f;
    }
    return v->aenv > 0.0004f || v->nenv * bm > 0.0004f;
}

static int m_clap(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i, nc = 1u + (q[D_M0] < 6u ? q[D_M0] : 5u);
    float c = (float)q[D_TONE] * (1.0f / 127.0f), gap = (3.0f + (float)q[D_M1] * (22.0f / 127.0f)) * 44.1f, tl = (float)q[D_M2] * (1.0f / 127.0f);
    float r = (float)q[D_M3] * (1.0f / 127.0f), rm = (float)q[D_M4] * (1.0f / 127.0f), cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.8f)];
    float cr = OSS_DECAY[dk_at((float)q[D_DECAY] + 20.0f)], g = gnote(84.0f + c * 30.0f + up + hd * 5.0f), k = 1.5f - r * 1.3f;
    float gr = gnote(76.0f + c * 10.0f + up), *s = v->ms, bp, lp;
    /* (s[0] the burst's envelope, s[1] bursts begun, s[2] the next, s[3] the room's level, s[4] its fall) */
    if (v->choke) { cd += 0.004f; cr += 0.004f; }
    for (i = 0; i < n; i++) {
        float nz = rnd_f(v), o;
        if (s[1] < (float)nc && v->clock >= s[2]) {
            s[1] += 1.0f; s[0] = 0.8f + 0.2f * uni_f(v);
            s[2] += gap * (0.8f + 0.4f * uni_f(v));
            if (s[1] >= (float)nc) v->aenv = 1.0f;      /* (the last: its tail) */
        }
        svf(nz, g, k, &v->f[0], &v->f[1], &bp);
        o = bp * (1.4f + r) * (s[0] + v->aenv * tl * 0.9f);
        lp = svf(nz, gr, 1.4f, &v->f[2], &v->f[3], &bp);
        s[3] += (0.9f * s[4] - s[3]) * 0.004f;
        o += lp * s[3] * rm * 0.6f;
        y[i] = o * 0.8f;
        s[0] -= s[0] * 0.0075f;
        v->aenv -= v->aenv * cd;
        s[4] -= s[4] * cr;
        v->clock += 1.0f;
    }
    return s[1] < (float)nc || s[0] > 0.001f || v->aenv * tl > 0.0004f || s[3] * rm > 0.0004f || s[4] * rm > 0.0004f;
}

static int m_tom(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i;
    float dr = (float)q[D_M0] * (24.0f / 127.0f) + hd * 2.0f, spd = (float)q[D_M1] * (1.0f / 127.0f), sk = (float)q[D_M2] * (1.0f / 127.0f) * (1.0f + 0.5f * hd);
    float sh = (float)q[D_M3] * (1.0f / 127.0f), rg = (float)q[D_M4] * (1.0f / 127.0f), ck = (float)q[D_SNAP] * (1.0f / 127.0f);
    float base = 43.0f + up, cp = OSS_DECAY[dk_at((1.0f - spd) * 45.0f)], cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f)];
    float c2 = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.6f)], gs = gnote(base + 36.0f), norm = 1.0f / (1.0f + sh * 0.6f), *ph = v->ph, *s = v->ms, bp;
    if (v->choke) { cd += 0.004f; c2 += 0.004f; }
    for (i = 0; i < n; i++) {
        float f = inc_of(base + dr * s[0]), nz = rnd_f(v), o;
        ph[0] += f; WRAP(ph[0]); ph[1] += f * 1.59f; WRAP(ph[1]); ph[2] += f * 2.14f; WRAP(ph[2]);
        o = (softclip(sine(ph[0]) * (1.0f + sh * 4.0f)) * norm * v->aenv + (sine(ph[1]) * 0.5f + sine(ph[2]) * 0.35f) * rg * v->nenv) * 0.8f;
        svf(nz, gs, 1.0f, &v->f[0], &v->f[1], &bp);
        o += bp * s[1] * sk * 0.8f + nz * s[2] * ck * 0.5f;
        y[i] = o;
        v->aenv -= v->aenv * cd;
        v->nenv -= v->nenv * c2;
        s[0] -= s[0] * cp;
        s[1] -= s[1] * 0.0028f;
        s[2] -= s[2] * CLICK_FALL;
        v->clock += 1.0f;
    }
    return v->aenv > 0.0004f || v->nenv * rg > 0.0004f;
}

static int m_perc(voice_t *v, uint32_t n, const uint8_t *q, float up, float hd, float *y)
{
    uint32_t i;
    float ra = PERC_R[q[D_M0] < 12u ? q[D_M0] : 11u], dp = (float)q[D_M1] * (1.0f / 127.0f) * 3.0f * (1.0f + 0.5f * hd);
    float dr = (float)q[D_M2] * (24.0f / 127.0f), spd = (float)q[D_M3] * (1.0f / 127.0f), nz = (float)q[D_M4] * (1.0f / 127.0f);
    float sh = (float)q[D_M5] * (1.0f / 127.0f), base = 69.0f + up, cp = OSS_DECAY[dk_at((1.0f - spd) * 40.0f)];
    float cm = OSS_DECAY[dk_at(sh * 110.0f)], cd = OSS_DECAY[dk_at((float)q[D_DECAY] * 0.85f)], gn = gnote(base + 24.0f), *ph = v->ph, *s = v->ms, bp;
    if (v->choke) cd += 0.004f;
    for (i = 0; i < n; i++) {
        float f = inc_of(base + dr * s[0]), o, e = v->clock < 13.0f ? v->clock * (1.0f / 13.0f) : 1.0f;
        ph[1] += f * ra; WRAP(ph[1]);
        ph[0] += f; WRAP(ph[0]);
        o = sine(ph[0] + sine(ph[1]) * dp * s[1]) * v->aenv * 0.75f * e;
        svf(rnd_f(v), gn, 1.2f, &v->f[0], &v->f[1], &bp);
        o += bp * s[2] * nz * 0.9f;
        y[i] = o;
        v->aenv -= v->aenv * cd;
        s[0] -= s[0] * cp;
        s[1] -= s[1] * cm;
        s[2] -= s[2] * 0.0035f;
        v->clock += 1.0f;
    }
    return v->aenv > 0.0004f;
}

static void run_machine(voice_t *v, uint32_t n, const uint8_t *q, float *bus)
{
    uint32_t i, k, m = (uint32_t)(q[D_DRUM] - DR_MHATS) % NMACH;
    float yb[BLK], level, up, hd, fg = 0.0f, fk = 1.0f, fbp;
    uint32_t fon, fty;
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
        v->ms[0] = (m == 3u || m == 4u || m == 6u || m == 7u) ? 1.0f : 0.0f;   /* (the pitch's fall from the top) */
        v->ms[1] = (m == 4u || m == 6u || m == 7u) ? 1.0f : v->ms[1];   /* (a click, a skin, the depth) */
        v->ms[2] = (m == 3u || m == 6u || m == 7u) ? 1.0f : 0.0f;
        if (m == 3u) v->ms[1] = 1.0f;                   /* (the snare's ring) */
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
    {                                                   /* the lane's filter: low, high, band (fully open: none) */
        uint32_t ft = q[D_FTYPE] % 3u, fc = q[D_CUTOFF];
        fon = !(ft == 0u && fc >= 127u) && !(ft == 1u && fc == 0u);
        fty = ft;
        fg = lerp_tab(OSS_G, 143u, 24.0f + (float)fc * 0.88f);
        fk = 2.0f - (float)q[D_RESO] * (1.85f / 127.0f);
    }
    for (i = 0; i < n; i++) {
        float o = yb[i];
        if (v->choke) { v->cph -= v->cph * 0.004f; o *= v->cph; }   /* (cut: gone in ~10 ms) */
        if (fon) { float lo = svf(o, fg, fk, &v->lf1, &v->lf2, &fbp); o = fty == 0u ? lo : fty == 1u ? o - lo - fk * fbp : fbp * fk; }
        bus[i] += o * level;
    }
    run_layer(v, n, q, bus, level);
    for (k = 0; k < 4u; k++) if (!(v->f[k] < 50.0f && v->f[k] > -50.0f)) v->f[0] = v->f[1] = v->f[2] = v->f[3] = 0.0f;
    if (!(v->lf1 < 50.0f && v->lf1 > -50.0f) || !(v->lf2 < 50.0f && v->lf2 > -50.0f)) v->lf1 = v->lf2 = 0.0f;
    if (!(v->ly[3] < 50.0f && v->ly[3] > -50.0f) || !(v->ly[4] < 50.0f && v->ly[4] > -50.0f)) v->ly[3] = v->ly[4] = 0.0f;
    if (!(v->fb1 < 2.0f && v->fb1 > -2.0f)) v->fb1 = 0.0f;
    if ((!alive && v->ly[1] < 0.0004f) || (v->choke && v->cph < 0.0005f)) v->astage = 0;
}

/* how much of the voices' room a lane's sound takes (classic drums 2): what lane_room counts */
static uint32_t drum_weight(const uint8_t *s)
{
    static const uint8_t W[NMACH] = {2, 1, 3, 2, 1, 1, 2, 1};   /* HATS SHAKER CYMBALS SNARE KICK CLAP TOM PERC */
    uint32_t w = IS_MACH(s[D_DRUM]) ? W[s[D_DRUM] - DR_MHATS] : 2u;
    return w + (s[D_LKIND] && s[D_LKIND] < LK_N && s[D_LLEVEL] ? 1u : 0u);
}
