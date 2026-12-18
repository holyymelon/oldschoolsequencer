/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's modules, the third lot: time bent, notes that climb forever, turns taken.
 *   rhythm   BOUNCE (a ball dropped: hits closer and softer till it settles), TUPLET (hits spread evenly over so
 *            many steps, off the 16th grid), SIEVE (Xenakis' sieves: where two countings land), FRACTAL (a small
 *            rhythm made of itself at every scale)
 *   pitch    SHEPARD (an endless rise or fall, in octaves fading in and out), TENSION (a phrase that wanders from
 *            home and comes back by its end), TWELVE (a twelve-tone row, forwards, backwards, upside down),
 *            GRAVITY (notes thrown up, falling back, bouncing lower)
 *   FX       REPEAT (beat repeat: a slice of what plays, again and again), HOCKET (tracks take turns at a line),
 *            ACCENTS (accents of its own length, against the bar), SPEED (half, double, dotted, triplets: in time)
 * and the fourth lot:
 *   rhythm   THRESHOLD (where a modulator crosses a level), QUASI (the golden ratio's hits: as even as can be, never
 *            the same twice), CLAVE (timelines from around the world)
 *   pitch    MODULATOR (a modulator's value, as notes of the key), OVERTONE (a root's harmonic series)
 *   FX       PEDAL (every Nth note back to a pedal note), CC OUT (a MIDI CC with each step that plays)
 * and BREAKS (rhythm: 60 drum patterns, a part of one; SEL + EDIT writes it as steps: breaks_write)
 * Off the grid (BOUNCE, TUPLET): a rhythm module says how late its hit is, and up to 3 more in the step. Everything
 * here runs in the audio interrupt but the preview (the screens), which is the same, without the dice. */
#include "oss_eng.h"

#define KN(c, s, kind, i) knob_of(c, s, kind, i)

static uint32_t where(const ctx_t *c) { return c->pass * c->len + c->pos; }   /* steps since PLAY, on this track */
static void hit_at(rh_out_t *o, uint32_t at, uint32_t vel)   /* a hit at a 48th of the step: the first, or one more */
{
    if (!o->hit) { o->hit = 1u; o->late = (uint8_t)(at > 47u ? 47u : at); o->vel = (uint8_t)(vel < 1u ? 1u : vel > 127u ? 127u : vel); }
    else if (o->nmore < 3u) { o->more_at[o->nmore] = (uint8_t)(at > 47u ? 47u : at); o->more_vel[o->nmore++] = (uint8_t)(vel < 1u ? 1u : vel > 127u ? 127u : vel); }
}
static uint32_t mix32(uint32_t h) { h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16; return h; }
static float mod_unit(uint32_t m)                       /* modulator m now, 0..1 (OFF: 0) */
{
    m %= NMOD;
    if (!mods[m].type) return 0.0f;
    return mod_bip(m) ? ((float)mod_out[m] + 32767.0f) * (1.0f / 65534.0f) : (float)mod_out[m] * (1.0f / 32767.0f);
}

#include "oss_breaks.inc"
uint32_t breaks_part(uint32_t t)                        /* PART AUTO: by the lane's drum (1 KICK .. 5 PERC); a track: KICK */
{
#ifdef RECESS
    if (t >= NTRACK && t < NSEQ) {
        switch (lanes[t - NTRACK].snd[D_DRUM]) {
        case DR_KICK: case DR_BOOM: case DR_MKICK: case DR_MBASS: return 1u;
        case DR_SNARE: case DR_CLAP: case DR_80SNARE: case DR_BRUSH: case DR_MSNARE: case DR_MCLAP: return 2u;
        case DR_HAT: case DR_909HAT: case DR_MHATS: case DR_MXHATS: case DR_SHAKER: case DR_MSHAKER: case DR_TAMB: return 3u;
        case DR_OHAT: case DR_CYMBAL: case DR_909RIDE: case DR_MCYMBAL: return 4u;
        default: return 5u;
        }
    }
#else
    (void)t;
#endif
    return 1u;
}
uint32_t breaks_find(const char *name)
{
    uint32_t i, k;
    for (i = 0; i < NBREAK; i++) {
        for (k = 0; name[k] && name[k] == BREAK_NAME[i][k]; k++) {}
        if (!name[k] && !BREAK_NAME[i][k]) return i;
    }
    return 0;
}
int breaks_has(uint32_t pat, uint32_t part) { return part >= 1u && part <= 5u && BREAK[pat % NBREAK][part - 1u] != 0u; }
static const uint8_t BREAK_NOTE[5] = {48, 50, 54, 58, 49};   /* (ALL: each part its kit note, as MAPS') */
static uint32_t breaks_at(uint32_t pat, uint32_t part, uint32_t st32, uint32_t *note)   /* part 1-5, or 6 ALL: its level */
{
    uint32_t k, lv;
    if (part >= 1u && part <= 5u) return (uint32_t)(BREAK[pat % NBREAK][part - 1u] >> (2u * (st32 % 32u))) & 3u;
    for (k = 0; k < 5u; k++) {                          /* ALL: the first of them that plays here */
        lv = (uint32_t)(BREAK[pat % NBREAK][k] >> (2u * (st32 % 32u))) & 3u;
        if (lv) { if (note) *note = BREAK_NOTE[k]; return lv; }
    }
    return 0;
}
uint32_t breaks_level(uint32_t pat, uint32_t part, uint32_t st32) { return part >= 1u && part <= 5u ? breaks_at(pat, part, st32, 0) : 0u; }
static uint32_t breaks_step(uint32_t pat, uint32_t var, uint32_t q, int chop)   /* where it is in the two bars */
{
    if (var == 1u) return q % 16u;
    if (var == 2u) return 16u + q % 16u;
    if (var == 3u && chop && (q / 4u) % 4u) {           /* CHOPPED: each beat but the bar's first one from the two bars' 8 */
        uint32_t pick = mix32(q / 4u * 2654435761u + pat * 977u + 1u) % 8u;
        return pick * 4u + q % 4u;
    }
    return q % 32u;
}
static uint32_t breaks_vel(uint32_t lv, uint32_t v) { return lv == 3u ? (v + 27u > 127u ? 127u : v + 27u) : lv == 2u ? v : 1u + v * 2u / 5u; }

/* CLAVE: bit i, step i of the bar (the twelve-pulse ones: pulse i of 12) */
static const uint16_t CLAVE[12] = {
    0x1449, 0x4914, 0x1489, 0x8914,                     /* SON 3-2 (0 3 6 10 12), SON 2-3, RUMBA 3-2 (0 3 7 10 12), RUMBA 2-3 */
    0x2449, 0x1041, 0x1141, 0x4449,                     /* BOSSA NOVA (0 3 6 10 13), TRESILLO (0 6 12), HABANERA (0 6 8 12), GAHU (0 3 6 10 14) */
    0x0C49, 0x1451,                                     /* SOUKOUS (0 3 6 10 11), SHIKO (0 4 6 10 12) */
    0x0AB5, 0x0295,                                     /* BEMBE (0 2 4 5 7 9 11 of 12), FUME-FUME (0 2 4 7 9) */
};

/* ---- rhythm ---- */
int rh_play(ctx_t *c, slot_t *s, rh_out_t *o)
{
    switch (s->type) {
    case R_BOUNCE: {                                    /* the gaps: HEIGHT, then each BOUNCY % of the last. VARY: each drop's
                                                         * height; REVERSE: from the settling back up; SNAP; ACCENT */
        static const uint8_t BARS[4] = {0, 1, 2, 4};
        float e = (float)KN(c, s, KIND_RH, 1) * 0.01f, gap = (float)KN(c, s, KIND_RH, 0), tk = 0.0f, fade = (float)KN(c, s, KIND_RH, 3) * 0.01f, lv = 1.0f;
        uint32_t bars = BARS[(uint32_t)KN(c, s, KIND_RH, 2) % 4u], per, q, k, vary = (uint32_t)KN(c, s, KIND_RH, 4), rev = KN(c, s, KIND_RH, 5) != 0;
        uint32_t snap = (uint32_t)KN(c, s, KIND_RH, 6), acc = KN(c, s, KIND_RH, 7) != 0;
        float end = 0.0f, g2 = gap;
        while (g2 >= 0.125f && end < 512.0f) { end += g2; g2 *= e; }   /* where it settles */
        per = bars ? 16u * bars : ((uint32_t)end + 4u) / 4u * 4u;      /* SETTLED: dropped again on the next beat */
        if (!per) per = 16u;
        if (vary) {                                     /* (this drop's own height: the same each time it is heard) */
            int32_t h = (int32_t)(mk_hash(where(c) / per, 5u, (uint32_t)(uintptr_t)s) % (vary + 1u)) - (int32_t)vary / 2;
            gap = gap * (float)(100 + h) * 0.01f;
            if (gap < 0.5f) gap = 0.5f;
        }
        q = where(c) % per;
        for (k = 0; k < 64u && gap >= 0.125f && (rev || tk < (float)(q + 1u)); k++) {
            float t = rev ? end - tk : tk;
            if (t >= (float)q && t < (float)(q + 1u)) {
                uint32_t at = (uint32_t)((t - (float)q) * 48.0f), v = (uint32_t)(127.0f * (1.0f - fade * (1.0f - lv)));
                if (snap) at = snap == 1u ? 0u : at < 24u ? 0u : 24u;
                if (acc && k) v = v * 3u / 4u;
                hit_at(o, at, v);
            }
            tk += gap; gap *= e; lv *= e;
            if (bars && tk >= (float)per) break;
        }
        return 1;
    }
    case R_TUPLET: {                                    /* hit k at k OVER / HITS steps. RESTART; DROP; ACCENT; LOOSE */
        uint32_t n = (uint32_t)KN(c, s, KIND_RH, 0), over = (uint32_t)KN(c, s, KIND_RH, 1), sh = (uint32_t)KN(c, s, KIND_RH, 2) % over;
        uint32_t rs = (uint32_t)KN(c, s, KIND_RH, 4), w = rs ? where(c) % (16u * rs) : where(c);
        uint32_t j = (w + over - sh) % over, k = (j * n + over - 1u) / over, k1 = ((j + 1u) * n + over - 1u) / over;
        uint32_t v = (uint32_t)KN(c, s, KIND_RH, 3), drop = (uint32_t)KN(c, s, KIND_RH, 5), ac = (uint32_t)KN(c, s, KIND_RH, 6), lo = (uint32_t)KN(c, s, KIND_RH, 7);
        for (; k < k1 && k < n; k++) {
            uint32_t at = 48u * (k * over - j * n) / n;
            if (drop && !c->preview && chance(drop)) continue;
            if (lo && !c->preview) at += rnd() % (lo * 12u / 100u + 1u);
            hit_at(o, at, ac == 1u ? v : ac == 2u ? (k % 2u ? v : v + 20u) : k ? v : v + 20u);
        }
        return 1;
    }
    case R_SIEVE: {
        uint32_t n = KN(c, s, KIND_RH, 5) ? where(c) : c->pos, a = (uint32_t)KN(c, s, KIND_RH, 0), b = (uint32_t)KN(c, s, KIND_RH, 2);
        int ha = (n + 16u * a - (uint32_t)KN(c, s, KIND_RH, 1) % a) % a == 0u, hb = (n + 16u * b - (uint32_t)KN(c, s, KIND_RH, 3) % b) % b == 0u;
        switch (KN(c, s, KIND_RH, 4)) {
        case 1: o->hit = (uint8_t)(ha && hb); break;
        case 2: o->hit = (uint8_t)(ha != hb); break;
        case 3: o->hit = (uint8_t)(ha && !hb); break;
        default: o->hit = (uint8_t)(ha || hb); break;
        }
        o->vel = ha && hb ? 120u : 90u;                 /* (both: louder) */
        return 1;
    }
    case R_FRACTAL: {                                   /* the seed's cells, at every scale: CELLS ^ DEPTH steps */
        uint32_t cells = (uint32_t)KN(c, s, KIND_RH, 1), depth = (uint32_t)KN(c, s, KIND_RH, 2), seed = (uint32_t)KN(c, s, KIND_RH, 0) & ((1u << cells) - 1u);
        uint32_t L = 1u, i, n, on = 0, first = 0, dyn = (uint32_t)KN(c, s, KIND_RH, 5);
        seed ^= (s->notes[0] == REST ? 0u : s->notes[0]) & ((1u << cells) - 1u);   /* (MUTATE: its changed cells) */
        if (!seed) seed = 1u << (cells - 1u);
        for (i = 0; i < depth; i++) L *= cells;
        n = (where(c) + L * 32u - (uint32_t)KN(c, s, KIND_RH, 4)) % L;   /* ROTATE */
        for (i = 0; i < depth; i++, n /= cells) {       /* (each level's cell: seed's bits, left to right) */
            uint32_t b = seed >> (cells - 1u - n % cells) & 1u;
            on += b;
            if (!i) first = b;
        }
        if (KN(c, s, KIND_RH, 3)) {                     /* ACCENTS (DYNAMICS: wider) */
            uint32_t v = 45u + 82u * on / depth;
            o->hit = (uint8_t)first;
            o->vel = (uint8_t)((int32_t)v + ((int32_t)(10u + 117u * on * on / (depth * depth)) - (int32_t)v) * (int32_t)dyn / 100);
        } else o->hit = (uint8_t)(on == depth);         /* SPARSE: every level plays here (Cantor's dust) */
        if (KN(c, s, KIND_RH, 6)) o->hit = (uint8_t)!o->hit;   /* INVERT */
        return 1;
    }
    case R_THRESHOLD: {                                 /* notes[0]: where it was (0 not yet, 1 below, 2 above); its bits:
                                                         * the hits it played (the screens, stopped) */
        uint32_t was = where(c) && s->notes[0] <= 2u ? s->notes[0] : 0u, now, cross = (uint32_t)KN(c, s, KIND_RH, 2) % 4u, hit;
        uint32_t hold = (uint32_t)KN(c, s, KIND_RH, 4), dyn = (uint32_t)KN(c, s, KIND_RH, 5), dl = (uint32_t)KN(c, s, KIND_RH, 7);
        float x, lv = (float)KN(c, s, KIND_RH, 1) * 0.01f, mg = 0.02f + (float)KN(c, s, KIND_RH, 6) * 0.01f;   /* MARGIN */
        o->vel = (uint8_t)KN(c, s, KIND_RH, 3);
        if (c->preview) { o->hit = (uint8_t)bit(s, c->st); return 1; }
        x = mod_unit((uint32_t)KN(c, s, KIND_RH, 0));
        if (!was) s->notes[1] = s->notes[2] = s->notes[3] = 0;   /* (DELAY's hits to come, HOLD's count: none yet) */
        if (was == 2u) now = x < lv - mg ? 1u : 2u;     /* (a little either side: a wobble at the level is one crossing) */
        else if (was == 1u) now = x > lv + mg ? 2u : 1u;
        else now = x > lv ? 2u : 1u;
        s->notes[0] = (uint8_t)now;
        if (cross == 3u) hit = now == 2u;               /* ABOVE */
        else hit = was && was != now && (cross == 2u || (cross == 0u) == (now == 2u));
        if (dl) {                                       /* DELAY: so many steps on (notes[1], [2]: the 16 to come) */
            uint32_t pend = (uint32_t)s->notes[1] | (uint32_t)s->notes[2] << 8 | hit << dl;
            hit = pend & 1u; pend >>= 1;
            s->notes[1] = (uint8_t)pend; s->notes[2] = (uint8_t)(pend >> 8);
        }
        if (hold) {                                     /* HOLD: none for so many steps after one (notes[3]) */
            uint32_t n = s->notes[3];
            if (hit && n) hit = 0;
            s->notes[3] = (uint8_t)(hit ? hold : n ? n - 1u : 0u);
        }
        if (hit && dyn) {                               /* DYNAMIC: louder the further past */
            float d = (x > lv ? x - lv : lv - x) * 4.0f;
            o->vel = (uint8_t)((float)o->vel + (127.0f - (float)o->vel) * (d > 1.0f ? 1.0f : d) * (float)dyn * 0.01f);
        }
        put_bit(s, c->st, (int)hit);
        o->hit = (uint8_t)hit;
        return 1;
    }
    case R_QUASI: {                                     /* a hit where n x DENSITY (+ SHIFT) passes a whole number: the
                                                         * golden ratio's spacing. DENSITY + 0.382%: never a fraction that
                                                         * comes round */
        static const float OFF[4] = {0.381966f, 0.414214f, 0.302776f, 0.707107f}, BF[4] = {0.618034f, 0.414214f, 0.302776f, 0.707107f};
        uint32_t n = KN(c, s, KIND_RH, 3) ? where(c) : c->pos, ra = (uint32_t)KN(c, s, KIND_RH, 4) % 4u, rs = (uint32_t)KN(c, s, KIND_RH, 5);
        uint32_t A, R = (uint32_t)KN(c, s, KIND_RH, 1) * 42949673u, drop = (uint32_t)KN(c, s, KIND_RH, 6);   /* RATIO; RESTART; DROP */
        if (rs) n %= 16u * rs;
        A = (uint32_t)(((float)KN(c, s, KIND_RH, 0) + OFF[ra]) * 42949672.96f);
        o->hit = (uint8_t)(n * A + R < A);
        if (o->hit) {
            uint32_t B = (uint32_t)((float)A * BF[ra]), d = (uint32_t)KN(c, s, KIND_RH, 2);
            o->vel = (uint8_t)(n * B + R < B ? 120u : 1u + 119u * (100u - d) / 100u);   /* (a slower one agrees: louder) */
            if (drop && !c->preview && chance(drop)) o->hit = 0;
        }
        if (c->pos % 2u) o->late = (uint8_t)((uint32_t)KN(c, s, KIND_RH, 7) * 12u / 100u);   /* SWING */
        return 1;
    }
    case R_BREAKS: {                                    /* (CHOPPED, stopped: as it is). SWING; GHOSTS; SPEED; FILL */
        uint32_t pat = (uint32_t)KN(c, s, KIND_RH, 0) % NBREAK, part = (uint32_t)KN(c, s, KIND_RH, 1) % 7u, note = REST, lv;
        uint32_t q = where(c), sp = (uint32_t)KN(c, s, KIND_RH, 6), gh = (uint32_t)KN(c, s, KIND_RH, 5), fl = (uint32_t)KN(c, s, KIND_RH, 7);
        uint32_t pt = part ? part : breaks_part(c->t), st32;
        if (q % 2u) o->late = (uint8_t)((uint32_t)KN(c, s, KIND_RH, 4) * 12u / 100u);
        if (sp == 1u) { if (q % 2u) { o->hit = 0; return 1; } q /= 2u; }   /* HALF TIME: a step of it every other one */
        if (sp == 2u) q *= 2u;                          /* DOUBLE TIME: two of it a step */
        st32 = breaks_step(pat, (uint32_t)KN(c, s, KIND_RH, 2) % 4u, q, !c->preview);
        lv = breaks_at(pat, pt, st32, &note);
        if (sp == 2u) {                                 /* (the louder of the two) */
            uint32_t n2 = REST, l2 = breaks_at(pat, pt, breaks_step(pat, (uint32_t)KN(c, s, KIND_RH, 2) % 4u, q + 1u, !c->preview), &n2);
            if (l2 > lv) { lv = l2; note = n2; }
        }
        if (lv == 1u && (gh == 2u || (gh == 1u && mix32(q * 977u + pat) % 2u))) lv = 0;   /* GHOSTS: fewer, none */
        if (!lv && gh == 3u && q % 2u && mix32(q * 2654435761u + pat) % 100u < 30u) lv = 1u;   /* (more) */
        if (fl && (where(c) / 16u) % fl == fl - 1u && where(c) % 16u >= 12u && lv < 2u) lv = 2u;   /* FILL: a roll to the bar's end */
        o->hit = (uint8_t)(lv != 0u);
        o->vel = (uint8_t)breaks_vel(lv, (uint32_t)KN(c, s, KIND_RH, 3));
        if (lv && part == 6u) o->note = (uint8_t)(note == REST ? BREAK_NOTE[1] : note);   /* (added ones: the snare) */
        return 1;
    }
    case R_CLAVE: {                                     /* a bar of 16 (the twelve-pulse ones: as triplets, off the grid). ACCENTS:
                                                         * each half's first stroke; GHOSTS; SPEED: 2 bars, half a bar; FLIP */
        uint32_t pat = (uint32_t)KN(c, s, KIND_RH, 0) % 12u, rot = (uint32_t)KN(c, s, KIND_RH, 1), v = (uint32_t)KN(c, s, KIND_RH, 2);
        uint32_t w = where(c), sp = (uint32_t)KN(c, s, KIND_RH, 5), q, k, n = pat < 10u ? 16u : 12u, gh = (uint32_t)KN(c, s, KIND_RH, 4);
        uint32_t fl = KN(c, s, KIND_RH, 6) ? n / 2u : 0u, acc = (uint32_t)KN(c, s, KIND_RH, 3);
        if (sp == 1u && w % 2u) { o->hit = 0; return 1; }
        q = (sp == 1u ? w / 2u : sp == 2u ? w * 2u : w) % 16u;
        if (pat < 10u) {
            uint32_t at = (q + 16u - rot % 16u + fl) % 16u, on = CLAVE[pat] >> at & 1u;
            if (sp == 2u) on |= CLAVE[pat] >> (at + 1u) % 16u & 1u;   /* (half a bar: two at once, the bar twice) */
            o->hit = (uint8_t)on; o->vel = (uint8_t)v;
            if (on && acc) {                            /* (the first of its half) */
                uint32_t h0 = at / 8u * 8u, j;
                for (j = h0; j < at && !(CLAVE[pat] >> j & 1u); j++) {}
                if (j == at) o->vel = (uint8_t)(v + 27u > 127u ? 127u : v + 27u);
            }
        } else
            for (k = 0; k < 12u; k++)                   /* pulse k: 4/3 of a step each, 64 48ths */
                if (64u * k / 48u == q && CLAVE[pat] >> (k + 12u - rot % 12u + fl) % 12u & 1u) {
                    uint32_t kk = (k + 12u - rot % 12u + fl) % 12u, j;
                    for (j = kk / 6u * 6u; j < kk && !(CLAVE[pat] >> j & 1u); j++) {}
                    hit_at(o, 64u * k % 48u, acc && j == kk ? (v + 27u > 127u ? 127u : v + 27u) : v);
                }
        if (!o->hit && !o->nmore && gh && !c->preview && chance(gh)) { o->hit = 1; o->vel = (uint8_t)(v / 3u + 1u); }   /* GHOSTS */
        return 1;
    }
    default: return rh_fun(c, s, o);
    }
}

/* ---- pitch ---- */
static const uint8_t SHEP_STEP[5] = {1, 0, 2, 3, 7};    /* SEMITONE, THE KEY (its own), WHOLE TONE, MINOR THIRD, FIFTH */
static uint32_t shepard(ctx_t *c, slot_t *s)
{
    uint8_t deg[12];
    uint32_t mask = key_mask(), m = 0, i, oct = (uint32_t)KN(c, s, KIND_PI, 2), span = 12u * oct, every = (uint32_t)KN(c, s, KIND_PI, 4);
    uint32_t stepk = SHEP_STEP[(uint32_t)KN(c, s, KIND_PI, 1) % 5u], cyc, w[4], best = 0;
    int32_t k = (int32_t)(c->h / (every ? every : 1u)), off, lo = KN(c, s, KIND_PI, 3) - 6 * (int32_t)oct, x0;
    for (i = 0; i < 12u; i++) if (mask >> i & 1u) deg[m++] = (uint8_t)i;
    if (!m) { deg[0] = 0; m = 1; }
    cyc = stepk == 0u ? m : stepk == 7u ? 12u : 12u / stepk;   /* steps round the octave */
    switch (KN(c, s, KIND_PI, 0)) {
    case 1: k = -k; break;                              /* DOWN */
    case 2: k %= (int32_t)(2u * cyc); if (k > (int32_t)cyc) k = 2 * (int32_t)cyc - k; break;   /* UP DOWN */
    default: break;
    }
    k %= (int32_t)cyc; if (k < 0) k += (int32_t)cyc;
    off = stepk == 0u ? deg[k] : (int32_t)((uint32_t)k * stepk % 12u);
    x0 = ((int32_t)key_now + off - lo) % 12; if (x0 < 0) x0 += 12;   /* the lowest copy, above the span's foot */
    for (i = 0; i < oct; i++) {                         /* each copy's loudness: high in the middle, nothing at the edges */
        uint32_t x = (uint32_t)x0 + 12u * i;
        w[i] = 400u * x * (span - x) / (span * span);
        if (w[i] > w[best]) best = i;
    }
    c->nextra = 0;
    for (i = 0; i < oct; i++) if (i != best) {
        c->extra[c->nextra] = (uint8_t)clamp_note(lo + x0 + 12 * (int32_t)i);
        c->xvel[c->nextra++] = (uint8_t)(1u + w[i] * 100u / (w[best] ? w[best] : 1u));
    }
    c->pvel = (uint8_t)(1u + w[best]);
    c->extra_of = clamp_note(lo + x0 + 12 * (int32_t)best);
    return c->extra_of;
}

static uint32_t tension(ctx_t *c, slot_t *s)            /* bits 0: where it is (key steps above home, + 64) */
{
    static const uint8_t PH[3] = {16, 32, 64};
    uint32_t plen = PH[(uint32_t)KN(c, s, KIND_PI, 0) % 3u], q = where(c), f = q % plen, ph = q / plen, end = (uint32_t)KN(c, s, KIND_PI, 2);
    uint32_t root = KN(c, s, KIND_PI, 3) ? chord_root % 12u : key_now % 12u, home = 12u * ((uint32_t)KN(c, s, KIND_PI, 4) + 1u) + root;
    int32_t reach = KN(c, s, KIND_PI, 1), cur = s->bits[0] ? (int32_t)s->bits[0] - 64 : 0, tgt, t100;
    t100 = f * 4u < plen * 3u ? (int32_t)(f * 400u / (plen * 3u)) : (int32_t)((plen - f) * 400u / plen);   /* up to 3/4, then down */
    if (f + 4u >= plen) tgt = end == 1u && ph % 2u == 0u ? 4 : end == 2u && ph % 2u ? 5 : 0;   /* the last beat: home (or not) */
    else tgt = (reach * t100 + 50) / 100;
    if (tgt > cur + 2) cur += 2; else if (tgt < cur - 2) cur -= 2; else cur = tgt;
    if (f + 4u < plen && !c->preview && chance((uint32_t)t100 / 2u)) cur += rnd() & 1u ? 1 : -1;   /* tense: restless */
    if (f + 4u >= plen) cur = tgt;
    if (!c->preview) s->bits[0] = (uint8_t)(cur + 64);
    return degree_move(home, cur);
}

static void twelve_new(slot_t *s, uint32_t (*dice)(void))   /* a new row: the twelve, shuffled; each its octave */
{
    uint32_t i;
    for (i = 0; i < 12u; i++) s->notes[i] = (uint8_t)i;
    for (i = 11u; i > 0u; i--) { uint32_t j = dice() % (i + 1u); uint8_t x = s->notes[i]; s->notes[i] = s->notes[j]; s->notes[j] = x; }
    for (i = 0; i < 12u; i++) s->notes[12u + i] = (uint8_t)(dice() % 3u);
}
static uint32_t twelve(ctx_t *c, slot_t *s)
{
    static const uint8_t NEWR[4] = {0, 4, 8, 16};
    uint32_t idx = c->h % 12u, round = c->h / 12u, form, nr = NEWR[(uint32_t)KN(c, s, KIND_PI, 4) % 4u], i, ok = 0, pc;
    uint32_t base = (uint32_t)KN(c, s, KIND_PI, 2), spread = (uint32_t)KN(c, s, KIND_PI, 3);
    for (i = 0; i < 12u; i++) ok |= s->notes[i] < 12u ? 1u << s->notes[i] : 0u;
    if (ok != 0xFFFu) twelve_new(s, c->preview ? urnd : rnd);   /* (not a row: a new one) */
    if (!c->preview && idx == 0u && round && nr && round % nr == 0u) twelve_new(s, rnd);
    switch (KN(c, s, KIND_PI, 0)) {
    case 0: form = round % 4u; break;                   /* IN TURN: as it is, backwards, upside down, both */
    case 1: form = round % 2u; break;                   /* THERE AND BACK */
    case 2: form = mix32(round + s->notes[0] * 977u) % 4u; break;
    default: form = 0; break;
    }
    i = form & 1u ? 11u - idx : idx;
    pc = s->notes[i];
    if (form >= 2u) pc = (2u * s->notes[0] + 12u - pc) % 12u;   /* upside down, round its first note */
    pc = (pc + round * (uint32_t)KN(c, s, KIND_PI, 1)) % 12u;
    return clamp_note((int32_t)(base + (pc + 12u - base % 12u) % 12u + 12u * (s->notes[12u + i] % spread)));
}

uint32_t chord_move(uint32_t p, int32_t k)             /* k of the chord's notes up (or down) from p's (the key's, if none) */
{
    uint32_t m = chord_mask & 0xFFFu;
    int32_t q = (int32_t)p;
    if (!m) return degree_move(p, k);
    while (q > 0 && !(m >> (q % 12) & 1u)) q--;
    for (; k > 0 && q < 127; ) { q++; if (m >> (q % 12) & 1u) k--; }
    for (; k < 0 && q > 0; ) { q--; if (m >> (q % 12) & 1u) k++; }
    return clamp_note(q);
}
static uint32_t gravity(ctx_t *c, slot_t *s)            /* thrown up from FLOOR: arcs TIME, TIME x BOUNCY... steps long. VARY;
                                                         * INVERT; REST: settled longer; NOTES: THE CHORD */
{
    float e = (float)KN(c, s, KIND_PI, 2) * 0.01f, T = (float)KN(c, s, KIND_PI, 3), H = (float)KN(c, s, KIND_PI, 1), tot = 0.0f, t, u, g = T;
    uint32_t k, w = where(c), cyc, vary = (uint32_t)KN(c, s, KIND_PI, 4);
    int32_t d;
    while (g >= 1.0f && tot < 1000.0f) { tot += g; g *= e; }
    cyc = (uint32_t)(tot + 1.0f) + (uint32_t)KN(c, s, KIND_PI, 6);
    t = (float)(w % cyc);
    if (vary) H *= 1.0f + (float)vary * 0.005f * ((float)(mix32(w / cyc * 2654435761u + 7u) & 1023u) * (2.0f / 1023.0f) - 1.0f);
    for (k = 0; k < 40u && T >= 1.0f && t >= T; k++) { t -= T; T *= e; H *= e * e; }   /* which arc, how far in */
    if (T < 1.0f) return clamp_note(KN(c, s, KIND_PI, 0));
    u = t / T;
    d = (int32_t)(4.0f * H * u * (1.0f - u) + 0.5f);
    if (KN(c, s, KIND_PI, 5)) d = -d;                   /* INVERT: FLOOR the ceiling */
    return KN(c, s, KIND_PI, 7) ? chord_move((uint32_t)KN(c, s, KIND_PI, 0), d) : degree_move((uint32_t)KN(c, s, KIND_PI, 0), d);
}

static uint32_t modulated(ctx_t *c, slot_t *s)         /* the notes from LOW to HIGH that NOTES allows, one picked by where
                                                         * the modulator is; notes[st]: the note it gave (the screens, stopped) */
{
    int32_t a = KN(c, s, KIND_PI, 1), b = KN(c, s, KIND_PI, 2);
    uint32_t lo = (uint32_t)(a < b ? a : b), hi = (uint32_t)(a < b ? b : a), which = (uint32_t)KN(c, s, KIND_PI, 3) % 3u, pcs, n = 0, p, k;
    uint32_t hold = (uint32_t)KN(c, s, KIND_PI, 4), sm = (uint32_t)KN(c, s, KIND_PI, 5), jit = (uint32_t)KN(c, s, KIND_PI, 7);
    float x;
    if (c->preview) return s->notes[c->st] <= 127u ? s->notes[c->st] : lo;
    if (hold > 1u && c->h % hold && s->bits[0]) { s->notes[c->st] = (uint8_t)(s->bits[0] - 1u); return s->bits[0] - 1u; }   /* HOLD */
    pcs = which == 2u ? 0xFFFu : which == 1u && chord_mask ? chord_mask : pcs_of(key_now, mood_now);
    for (p = lo; p <= hi; p++) n += pcs >> (p % 12u) & 1u;
    if (!n) return lo;
    x = mod_unit((uint32_t)KN(c, s, KIND_PI, 0));
    if (jit) { x += ((float)(rnd() % 1001u) * 0.001f - 0.5f) * (float)jit * 0.01f; x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }   /* JITTER */
    if (KN(c, s, KIND_PI, 6)) x = 1.0f - x;             /* INVERT */
    k = (uint32_t)(x * (float)n);
    if (k >= n) k = n - 1u;
    if (sm && s->bits[1] && s->bits[1] <= n) {          /* SMOOTH: at most so many notes from the last */
        uint32_t kl = s->bits[1] - 1u;
        if (k > kl + sm) k = kl + sm; else if (k + sm < kl) k = kl - sm;
    }
    s->bits[1] = (uint8_t)(k + 1u);
    for (p = lo; p <= hi; p++) if (pcs >> (p % 12u) & 1u) { if (!k) break; k--; }
    s->notes[c->st] = (uint8_t)p; s->bits[0] = (uint8_t)(p + 1u);
    return p;
}

static const uint8_t PARTIAL[17] = {0, 0, 12, 19, 24, 28, 31, 34, 36, 38, 40, 42, 43, 44, 46, 47, 48};   /* partial k: semitones
                                                         * above the root, the nearest (12 x log2 k) */
static uint32_t overtone_root(ctx_t *c, slot_t *s)
{
    uint32_t r = (uint32_t)KN(c, s, KIND_PI, 3), pc = r == 0u ? key_now : r == 1u ? (chord_mask ? chord_root : key_now) : r - 2u;
    return 12u * ((uint32_t)KN(c, s, KIND_PI, 4) + 1u) + pc % 12u;
}
static uint32_t overtone(ctx_t *c, slot_t *s)           /* bits[0]: WALK's partial */
{
    int32_t a = KN(c, s, KIND_PI, 1), b = KN(c, s, KIND_PI, 2);
    uint32_t lo = (uint32_t)(a < b ? a : b), hi = (uint32_t)(a < b ? b : a), n = hi - lo + 1u, h = c->h, k;
    switch (KN(c, s, KIND_PI, 0)) {
    case 0: k = h % n; break;                           /* UP */
    case 1: k = n - 1u - h % n; break;                  /* DOWN */
    case 2: if (n < 2u) k = 0; else { k = h % (2u * n - 2u); if (k >= n) k = 2u * n - 2u - k; } break;   /* UP DOWN */
    case 3:                                             /* RANDOM */
        if (c->preview) { k = s->notes[c->st] <= 16u && s->notes[c->st] >= lo && s->notes[c->st] <= hi ? s->notes[c->st] - lo : mix32(h + 1u) % n; break; }
        k = rnd() % n;
        break;
    default:                                            /* WALK: a neighbour, either side */
        if (c->preview) { k = s->notes[c->st] <= 16u && s->notes[c->st] >= lo && s->notes[c->st] <= hi ? s->notes[c->st] - lo : (h * 2u) % n; break; }
        k = s->bits[0] >= lo && s->bits[0] <= hi ? s->bits[0] - lo : 0u;
        if (n > 1u) k = k == 0u ? 1u : k == n - 1u ? n - 2u : rnd() & 1u ? k + 1u : k - 1u;
        s->bits[0] = (uint8_t)(lo + k);
        break;
    }
    if (!c->preview) s->notes[c->st] = (uint8_t)(lo + k);   /* (the partial it played: the screens, stopped) */
    return clamp_note((int32_t)(overtone_root(c, s) + PARTIAL[lo + k]));
}

uint32_t pi_play(ctx_t *c, slot_t *s)
{
    switch (s->type) {
    case P_SHEPARD: return shepard(c, s);
    case P_TENSION: return tension(c, s);
    case P_TWELVE: return twelve(c, s);
    case P_GRAVITY: return gravity(c, s);
    case P_MODULATOR: return modulated(c, s);
    case P_OVERTONE: return overtone(c, s);
    default: return pi_fun(c, s);
    }
}
uint32_t pi_play_base(const slot_t *s)
{
    switch (s->type) {
    case P_SHEPARD: return (uint32_t)slot_live(s, KIND_PI, 3);
    case P_TWELVE: return (uint32_t)slot_live(s, KIND_PI, 2);
    case P_GRAVITY: return (uint32_t)slot_live(s, KIND_PI, 0);
    case P_MODULATOR: return (uint32_t)slot_live(s, KIND_PI, 1);
    case P_OVERTONE: return 12u * ((uint32_t)slot_live(s, KIND_PI, 4) + 1u);
    default: return pi_fun_base(s);
    }
}

/* ---- FX ---- */
/* REPEAT: from START, the first SLICE of what plays is kept (and plays); then it again and again, to LENGTH beats
 * (SHRINK: each time half as long). The notes kept: their time from START, in 48ths of a step */
#define NREP 16u
typedef struct { uint16_t off; uint8_t pitch, vel, gate, flags; } rnote_t;
static struct { uint8_t on, n, pick; uint16_t at0, slice; uint32_t pass; rnote_t nt[NREP]; } rep[NSEQ];
void play_reset(void) { uint32_t t; for (t = 0; t < NSEQ; t++) rep[t].on = 0; }

static void repeat(ctx_t *c, slot_t *s, notes_t *n)
{
    static const uint16_t SL[5] = {24, 48, 96, 192, 384};
    uint32_t t = c->t % NSEQ, p = c->pos, start = (uint32_t)KN(c, s, KIND_FX, 1), i, k, rel, R, r, at, len;
    int32_t pitch = KN(c, s, KIND_FX, 4), fade = KN(c, s, KIND_FX, 5);
    notes_t out;
    if (c->preview) return;
    if (p == 0u || rep[t].pass != c->pass) {            /* a new pass: ANY BEAT picks one */
        if (rep[t].pass != c->pass) rep[t].on = 0;
        rep[t].pass = c->pass;
        rep[t].pick = (uint8_t)(rnd() % (c->len / 4u ? c->len / 4u : 1u));
    }
    if (!rep[t].on && p == (start >= 4u ? rep[t].pick * 4u : start * 4u)) {
        rep[t].on = 1u; rep[t].n = 0; rep[t].at0 = (uint16_t)p; rep[t].slice = SL[(uint32_t)KN(c, s, KIND_FX, 0) % 5u];
    }
    if (!rep[t].on) return;
    rel = (p - rep[t].at0) * 48u;
    R = (uint32_t)KN(c, s, KIND_FX, 2) * 192u;
    if (R > (c->len - rep[t].at0) * 48u) R = (c->len - rep[t].at0) * 48u;   /* (to the pass's end at most) */
    if (p < rep[t].at0 || rel >= R) { rep[t].on = 0; return; }
    out.n = 0;
    for (i = 0; i < n->n; i++) {                        /* the slice, as it plays: kept */
        at = rel + n->nt[i].at;
        if (at >= rep[t].slice) continue;
        out.nt[out.n++] = n->nt[i];
        if (rep[t].n < NREP) {
            rnote_t *q = &rep[t].nt[rep[t].n++];
            q->off = (uint16_t)at; q->pitch = n->nt[i].pitch; q->vel = n->nt[i].vel; q->gate = n->nt[i].gate; q->flags = n->nt[i].flags;
        }
    }
    for (r = 1u, at = rep[t].slice; at < rel + 48u && at < R && r < 400u; r++) {   /* each repeat: from at, len long */
        len = KN(c, s, KIND_FX, 3) ? rep[t].slice >> (r - 1u < 6u ? r - 1u : 6u) : rep[t].slice;
        if (len < 6u) len = 6u;
        for (k = 0; k < rep[t].n && out.n < MAXN; k++) {
            uint32_t when = at + rep[t].nt[k].off, v, f;
            note_t nt;
            if (rep[t].nt[k].off >= len || when < rel || when >= rel + 48u || when >= R) continue;
            nt.pitch = (uint8_t)clamp_note((int32_t)rep[t].nt[k].pitch + pitch * (int32_t)r);
            for (v = rep[t].nt[k].vel, f = 0; f < r && f < 16u; f++) v = v * (uint32_t)(100 - fade) / 100u;
            if (v < 1u) continue;
            nt.vel = (uint8_t)v;
            nt.gate = (uint8_t)(rep[t].nt[k].gate < len * 3u / 4u ? rep[t].nt[k].gate : len * 3u / 4u < 2u ? 2u : len * 3u / 4u);
            nt.flags = (uint8_t)(rep[t].nt[k].flags & ~N_SLIDE);
            nt.at = (uint16_t)(when - rel); nt.lockc = 0; nt.lockd = 0;
            out.nt[out.n++] = nt;
        }
        at += len;
    }
    *n = out;
}

static void hocket(ctx_t *c, slot_t *s, notes_t *n)     /* TRACK's line, a turn each: PART of OF */
{
    uint32_t x = (uint32_t)KN(c, s, KIND_FX, 0), part = (uint32_t)KN(c, s, KIND_FX, 1) - 1u, of = (uint32_t)KN(c, s, KIND_FX, 2), turn, idx, i;
    uint32_t oct = (uint32_t)KN(c, s, KIND_FX, 4), sw = (uint32_t)KN(c, s, KIND_FX, 5), dbl = (uint32_t)KN(c, s, KIND_FX, 6);
    int mine;
    uint32_t own = HX(x) == c->t, p = own ? REST : mod_heard(c, x, 0);
    x = HX(x);
    idx = own ? heard_cnt[x] : heard_cnt[x] ? heard_cnt[x] - 1u : 0u;   /* (the notes it played before this one) */
    if (c->preview) idx = c->h;
    switch (KN(c, s, KIND_FX, 3)) {
    case 1: turn = eng_tick; break;                     /* 16TH */
    case 2: turn = eng_tick / 4u; break;                /* BEAT */
    case 3: turn = eng_tick / 16u; break;               /* BAR */
    case 4: turn = mix32(eng_tick * 2654435761u + 77u); break;   /* RANDOM (the same for every track) */
    default: turn = idx; break;                         /* NOTE */
    }
    if (c->preview && KN(c, s, KIND_FX, 3)) turn = c->st;
    if (sw) part += c->pass / sw;                       /* SWAP: the parts move round */
    mine = turn % of == part % of;
    if (!mine && dbl && !c->preview && chance(dbl)) mine = 1;   /* DOUBLE: another's turn too */
    if (own) {                                          /* its own line: the other turns heard, not played */
        for (i = 0; i < n->n; i++) {
            if (!mine) n->nt[i].flags |= N_MUTE;
            else if (oct) n->nt[i].pitch = (uint8_t)clamp_note((int32_t)n->nt[i].pitch + (oct == 1u ? 12 : -12));
        }
        return;
    }
    if (p > 127u || !mine) { n->n = 0; return; }
    if (!n->n) { note_t nt = {0, 100u, 24u, 0, 0, 0, 0}; n->nt[0] = nt; n->n = 1; }
    n->n = 1;
    n->nt[0].pitch = (uint8_t)clamp_note((int32_t)p + (oct == 1u ? 12 : oct == 2u ? -12 : 0)); n->nt[0].vel = c->preview ? 100u : heard_vel[x];   /* OCTAVE */
}

/* PEDAL: notes[0] the lowest note this pass, notes[1] the last pass's, notes[2] the pass (its low byte), notes[3] the
 * notes counted this pass */
static void pedal(ctx_t *c, slot_t *s, notes_t *n)
{
    uint32_t every = (uint32_t)KN(c, s, KIND_FX, 0), style = (uint32_t)KN(c, s, KIND_FX, 1) % 3u, oct = (uint32_t)KN(c, s, KIND_FX, 3);
    uint32_t lo = 127u, i, idx, p;
    if (!n->n) return;
    for (i = 0; i < n->n; i++) if (n->nt[i].pitch < lo) lo = n->nt[i].pitch;
    if (c->preview) idx = c->h;
    else {
        if (s->notes[2] != (uint8_t)c->pass) { s->notes[1] = s->notes[0]; s->notes[0] = REST; s->notes[2] = (uint8_t)c->pass; s->notes[3] = 0; }
        if (s->notes[0] > lo) s->notes[0] = (uint8_t)lo;
        idx = s->notes[3];
        if (s->notes[3] < 255u) s->notes[3]++;
    }
    if (idx % every != every - 1u) return;
    switch (KN(c, s, KIND_FX, 2)) {
    case 0: p = 12u * (oct + 1u) + key_now % 12u; break;   /* THE KEY's root */
    case 1: p = 12u * (oct + 1u) + (chord_mask ? chord_root : key_now) % 12u; break;   /* THE CHORD's */
    case 2: p = s->notes[0] < s->notes[1] ? s->notes[0] : s->notes[1]; if (p > 127u || p > lo) p = lo; break;   /* LOWEST */
    default: p = (uint32_t)KN(c, s, KIND_FX, 4); break;
    }
    p = clamp_note((int32_t)p);
    if (style == 0u) {                                  /* REPLACE: the note is the pedal (a chord's others, gone) */
        uint32_t m = 0;
        for (i = 0; i < n->n; i++) {
            if (i && n->nt[i].flags & N_POLY && n->nt[i].at == n->nt[0].at) continue;
            n->nt[m] = n->nt[i]; n->nt[m++].pitch = (uint8_t)p;
        }
        n->n = m;
    } else if (n->n < MAXN) {                           /* BETWEEN: half a step after it; UNDER: with it, its own voice */
        note_t q = n->nt[0];
        q.pitch = (uint8_t)p; q.flags = (uint8_t)(q.flags & ~N_SLIDE);
        if (style == 1u) { q.at = (uint16_t)(q.at + 24u); if (q.gate > 22u) q.gate = 22u; if (n->nt[0].gate > 24u) n->nt[0].gate = 24u; }
        else { q.flags |= N_POLY; q.vel = (uint8_t)(1u + q.vel * 4u / 5u); }
        n->nt[n->n++] = q;
    }
}

static void cc_out(ctx_t *c, slot_t *s, notes_t *n)     /* sends as the step is worked out: just before its notes */
{
    uint32_t src = (uint32_t)KN(c, s, KIND_FX, 1), ch = (uint32_t)KN(c, s, KIND_FX, 2), v;
    if (c->preview || !n->n) return;
    switch (src) {
    case 0: v = n->nt[0].vel; break;
    case 1: v = n->nt[0].pitch; break;
    case 2: v = (uint32_t)KN(c, s, KIND_FX, 3u + c->st % 16u); break;   /* VALUES: its 16, step by step */
    case 3: v = rnd() % 128u; break;
    default: v = (uint32_t)(mod_unit(src - 4u) * 127.0f + 0.5f); break;
    }
    midi_cc(ch ? ch - 1u : midi_ch(c->t), (uint32_t)KN(c, s, KIND_FX, 0), v);
}

int speed_ratio(const slot_t *s, uint32_t *num, uint32_t *den)
{
    static const uint8_t R[5][2] = {{1, 2}, {2, 1}, {2, 3}, {3, 2}, {1, 4}};   /* HALF, DOUBLE, DOTTED, TRIPLETS, QUARTER */
    uint32_t i = (uint32_t)slot_live(s, KIND_FX, 0) % 5u;
    *num = R[i][0]; *den = R[i][1];
    return 1;
}

void fx_play(ctx_t *c, slot_t *s, notes_t *n)
{
    uint32_t i;
    switch (s->type) {
    case F_REPEAT: repeat(c, s, n); break;
    case F_HOCKET: hocket(c, s, n); break;
    case F_PEDAL: pedal(c, s, n); break;
    case F_CCOUT: cc_out(c, s, n); break;
    case F_ACCENTS: {                                   /* PULSES spread over LENGTH, counted on and on. LONGER; ROTATE; DROP */
        uint32_t len = (uint32_t)KN(c, s, KIND_FX, 0), pu = (uint32_t)KN(c, s, KIND_FX, 1), d = (uint32_t)KN(c, s, KIND_FX, 2);
        uint32_t rot = (uint32_t)KN(c, s, KIND_FX, 5), lg = (uint32_t)KN(c, s, KIND_FX, 4), dr = (uint32_t)KN(c, s, KIND_FX, 6);
        uint32_t j = (where(c) + (uint32_t)KN(c, s, KIND_FX, 3) + (rot ? c->pass / rot : 0u)) % len;
        int acc = pu >= len || j * pu % len < pu;
        if (!acc && dr && n->n && !c->preview && chance(dr)) { n->n = 0; break; }
        for (i = 0; i < n->n; i++) {
            if (acc) { uint32_t g = n->nt[i].gate * (100u + lg) / 100u; n->nt[i].flags |= N_ACCENT; n->nt[i].gate = (uint8_t)(g > 255u ? 255u : g); }
            else { uint32_t v = n->nt[i].vel * (100u - d) / 100u; n->nt[i].vel = (uint8_t)(v < 1u ? 1u : v); n->nt[i].flags &= (uint8_t)~N_ACCENT; }
        }
        break;
    }
    default: fx_fun(c, s, n); break;                    /* (SPEED: the sequencer's, speed_ratio) */
    }
}

void init_play(slot_t *s, uint32_t kind, uint32_t type)  /* (main loop) */
{
    if (kind == KIND_PI && type == P_TWELVE) twelve_new(s, urnd);
    if (kind == KIND_PI && type == P_TENSION) s->bits[0] = 64u;
}

/* BREAKS as steps (SEL + EDIT): its PART (as it plays: AUTO by the lane's drum) of its bars (AS IS and CHOPPED: both,
 * 32 steps if they differ; FIRST or SECOND BAR: 16), on t's own steps: each hit the step's note (ALL: each part its
 * kit note), its velocity; then the module is STEPS, playing them. Undo: SEL + OCT+ */
int breaks_write(uint32_t t, slot_t *s)
{
    uint32_t pat, part, var, v, len, st, lv, note, base = REST, two = 0;
    track_t *tr;
    if (!s || s->type != R_BREAKS || t >= NSEQ) return 0;
    pat = (uint32_t)slot_get(s, KIND_RH, 0) % NBREAK; part = (uint32_t)slot_get(s, KIND_RH, 1) % 7u;
    var = (uint32_t)slot_get(s, KIND_RH, 2) % 4u; v = (uint32_t)slot_get(s, KIND_RH, 3);
    if (!part) part = breaks_part(t);
    tr = TR(t);
    for (st = 0; st < track_len(t) && base > 127u; st++) if (tr->note[st] <= 127u) base = tr->note[st];   /* (its note: the
                                                         * first written, or C3 a lane's, C4 a track's) */
    if (base > 127u) base = t >= NTRACK ? 48u : 60u;
    if (var == 0u || var == 3u)
        for (st = 0; st < 16u; st++) two |= breaks_at(pat, part, st, 0) != breaks_at(pat, part, st + 16u, 0);
    len = two ? 32u : 16u;
    seq_keep(t);
    for (st = 0; st < MAXSTEP; st++) {
        tr->note[st] = REST; tr->vel[st] = 100u; tr->gate[st] = t >= NTRACK ? 4u : 8u; tr->flags[st] = 0;
        tr->miss[st] = 0; tr->late[st] = 0; tr->lockc[st] = 0; tr->lockd[st] = 0;
#ifdef RECESS
        tr->cond[st] = 0; tr->rtrig[st] = 0; tr->rfade[st] = 0;
#else
        if (t < NTRACK) sx_blank(t, st);
#endif
    }
    for (st = 0; st < len; st++) {
        note = base;
        lv = breaks_at(pat, part, breaks_step(pat, var, st, 0), &note);
        if (!lv) continue;
        tr->note[st] = (uint8_t)note; tr->vel[st] = (uint8_t)breaks_vel(lv, v);
    }
    tr->len = (uint8_t)len;
    return 1;                                           /* (the caller makes it STEPS: slot_type) */
}
