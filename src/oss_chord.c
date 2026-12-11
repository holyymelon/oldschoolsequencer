/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's chord modules, and the arpeggiator.
 *   pitch    LISTEN (the chord from what you play: the keys on its track, MIDI on its channel, or the other tracks;
 *            it stays till a new one, and every track that follows the chord follows it), VOICE (one voice of the
 *            chord, led smoothly from chord to chord), BASSIST (the root, fifths, octaves or a walk, and a note
 *            leading into the next chord), COUNTER (a second melody against another track, by counterpoint), MOTIF
 *            (the first notes you wrote, developed over a phrase)
 *   FX       ARP (the step's notes, the chord, the keys you hold or another track's, a note a hit or at its own
 *            speed), DUCK (softer when another track hits), GROOVE (swing and feel, for one track)
 * The chord now is chord_mask (its notes) and chord_root; LISTEN's beats CHORDS' and TONNETZ's (oss_mods.c). */
#include "oss_eng.h"

#define KN(c, s, kind, i) knob_of(c, s, kind, i)

uint8_t chord_root;                                     /* (C minor's first chord: C) */
uint8_t voicing[4];                                     /* the chord as four voices, low to high (0: not yet) */

static uint32_t popc(uint32_t v) { uint32_t n = 0; while (v) { v &= v - 1u; n++; } return n; }
static uint32_t rot12(uint32_t m, uint32_t r) { r %= 12u; m &= 0xFFFu; return r ? (m << r | m >> (12u - r)) & 0xFFFu : m; }
static int32_t absi(int32_t v) { return v < 0 ? -v : v; }

/* ---- chords: their shapes, from the root ---- */
#define NSHAPE 10u
static const uint16_t SHAPE[NSHAPE] = {0x091, 0x089, 0x049, 0x111, 0x0A1, 0x085, 0x491, 0x891, 0x489, 0x449};
static const char *const SHAPE_NAME[NSHAPE] = {"MAJOR", "MINOR", "DIMINISHED", "AUGMENTED", "SUSPENDED FOURTH",
                                               "SUSPENDED SECOND", "SEVENTH", "MAJOR SEVENTH", "MINOR SEVENTH",
                                               "HALF DIMINISHED"};

const char *chord_name(uint32_t root, uint32_t mask, char *b)
{
    uint32_t k;
    char *p = b;
    const char *r = ROOT_NAME[root % 12u], *n = "CHORD";
    for (k = 0; k < NSHAPE; k++) if (rot12(SHAPE[k], root) == (mask & 0xFFFu)) { n = SHAPE_NAME[k]; break; }
    while (*r) *p++ = *r++;
    *p++ = ' ';
    while (*n) *p++ = *n++;
    *p = 0;
    return b;
}

/* what chord these notes are: held (bit pc), the lowest one's pc. strict: every note of the shape there, at most one
 * other (the tracks); else the likeliest (the keys: two notes are enough, one is its chord in the key). 1: found */
static int detect(uint32_t held, uint32_t bass, int strict, uint32_t *root, uint32_t *mask)
{
    uint32_t key = pcs_of(key_now, mood_now), r, k;
    int32_t best = -1000;
    held &= 0xFFFu;
    if (!held) return 0;
    if (popc(held) == 1u && !strict) {                  /* one note: its chord in the key (major, minor, diminished) */
        for (k = 0; k < 3u; k++) if (!(rot12(SHAPE[k], bass) & ~key)) break;
        *root = bass % 12u; *mask = rot12(SHAPE[k < 3u ? k : 0u], bass);
        return 1;
    }
    for (r = 0; r < 12u; r++) {
        if (!(held >> r & 1u)) continue;                /* (the root is one of the notes) */
        for (k = 0; k < NSHAPE; k++) {
            uint32_t a = rot12(SHAPE[k], r), in = popc(a & held), miss = popc(a & ~held), extra = popc(held & ~a);
            int32_t sc;
            if (in < 2u || (strict && (miss || extra > 1u))) continue;
            sc = 10 * (int32_t)in - 6 * (int32_t)miss - 3 * (int32_t)extra + (r == bass % 12u ? 2 : 0) + (a & ~key ? 0 : 2) + (k < 6u ? 1 : 0);
            if (sc > best) { best = sc; *root = r; *mask = a; }
        }
    }
    return best > -1000;
}

/* ---- the voices: the chord as four, each moving as little as it can from the last (no crossing, the root there,
 * the third never doubled, the upper ones within an octave of each other, round middle C) ---- */
void voice_lead(void)
{
    uint32_t P[4], np = 0, i, pc, mask = chord_mask & 0xFFFu, root = chord_root % 12u, c, j;
    int32_t prev[4], cand[4][4], v[4], best[4], bc = 1 << 30;
    if (!mask) mask = 1u << root;
    for (i = 0; i < 12u && np < 4u; i++) { pc = (root + i) % 12u; if (mask >> pc & 1u) P[np++] = pc; }
    if (!voicing[0]) {                                  /* the first: close, round middle C */
        int32_t r0 = 48 + (int32_t)root;
        if (r0 < 53) r0 += 12;
        prev[0] = r0; prev[1] = r0 + 4; prev[2] = r0 + 7; prev[3] = r0 + 12;
    } else for (i = 0; i < 4u; i++) prev[i] = voicing[i];
    for (i = 0; i < 4u; i++)
        for (j = 0; j < np; j++) {                      /* each voice: the nearest of each of the chord's notes */
            int32_t d = (int32_t)((P[j] + 12u - (uint32_t)prev[i] % 12u) % 12u);
            cand[i][j] = prev[i] + (d <= 6 ? d : d - 12);
        }
    for (c = 0; c < np * np * np * np; c++) {
        uint32_t q = c, used = 0, dbl = 0;
        int32_t cost = 0, mid;
        for (i = 0; i < 4u; i++) { v[i] = cand[i][q % np]; q /= np; }
        if (v[0] >= v[1] || v[1] >= v[2] || v[2] >= v[3] || v[3] - v[2] > 12 || v[2] - v[1] > 12 || v[1] - v[0] > 19) continue;
        for (i = 0; i < 4u; i++) {
            uint32_t b = 1u << ((uint32_t)v[i] % 12u);
            if (used & b) dbl |= b;
            used |= b;
            cost += absi(v[i] - prev[i]);
        }
        if (!(used >> root & 1u) || (np >= 3u && popc(used) < (np < 4u ? np : 4u))) continue;
        if (dbl & ~(1u << root)) cost += np >= 2u && (dbl >> P[1] & 1u) ? 6 : 3;   /* (a doubled third, worse) */
        mid = (v[0] + v[3]) / 2;
        if (absi(mid - 64) > 8) cost += 2 * (absi(mid - 64) - 8);
        if (cost < bc) { bc = cost; for (i = 0; i < 4u; i++) best[i] = v[i]; }
    }
    if (bc == 1 << 30) {                                /* (none fits: close, from the root) */
        int32_t r0 = 48 + (int32_t)root;
        if (r0 < 53) r0 += 12;
        best[0] = r0;
        for (i = 1; i < 4u; i++) best[i] = r0 + (int32_t)((P[i % np] + 12u - root) % 12u) + (i >= np ? 12 : 0);
        for (i = 1; i < 4u; i++) if (best[i] <= best[i - 1u]) best[i] += 12;
    }
    for (i = 0; i < 4u; i++) voicing[i] = (uint8_t)clamp_note(best[i]);
}

/* ---- LISTEN: its chord, kept in its slot (bits 0-1 the notes, 2 the root, 3 = 1: it has one, 10 the lowest note + 1);
 * CHANGE: one waiting in bits 4-6, 11 (7 = 1: it waits); FORGET: bits 8, the bars since anything was played ---- */
static void listen_put(slot_t *s, uint32_t root, uint32_t mask, uint32_t bass)
{
    s->bits[8] = 0;
    if (running && slot_get(s, KIND_PI, 6)) {           /* CHANGE: on the beat or the bar */
        s->bits[4] = (uint8_t)mask; s->bits[5] = (uint8_t)(mask >> 8); s->bits[6] = (uint8_t)(root % 12u); s->bits[11] = (uint8_t)(bass % 12u + 1u);
        s->bits[7] = 1u;
        return;
    }
    s->bits[3] = 0;
    s->bits[0] = (uint8_t)mask; s->bits[1] = (uint8_t)(mask >> 8); s->bits[2] = (uint8_t)(root % 12u); s->bits[10] = (uint8_t)(bass % 12u + 1u);
    s->bits[3] = 1u;
}
int listen_of(const slot_t *s, uint32_t *root, uint32_t *mask)
{
    if (s->type != P_LISTEN || s->bits[3] != 1u) return 0;
    *mask = ((uint32_t)s->bits[0] | (uint32_t)s->bits[1] << 8) & 0xFFFu;
    *root = s->bits[2] % 12u;
    return *mask != 0u;
}
static uint32_t playing(void) { return set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks; }

int chord_listen(uint32_t *mask, uint32_t *root)        /* the first LISTEN (of the tracks that play) with a chord */
{
    uint32_t t, i, n = playing(), kit = kit_track();
    for (t = 0; t < n; t++) {
        if (t == kit) continue;
        for (i = 0; i < NPI; i++) if (listen_of(&tracks[t].pi[i], root, mask)) return 1;
    }
    return 0;
}

/* the keys (and MIDI) a LISTEN hears: what's held now, per track */
static uint8_t lis_key[NTRACK][12], lis_n[NTRACK], lis_dn[NTRACK];
static void held_event(uint8_t *list, uint8_t *n, uint8_t *dn, uint32_t key, uint32_t vel)
{
    uint32_t i;
    key &= 127u;
    if (vel) {
        if (!*dn) *n = 0;                               /* the first key down: a new chord */
        if (*dn < 255u) (*dn)++;
        for (i = 0; i < *n; i++) if (list[i] == key) return;
        if (*n < 12u) { list[*n] = (uint8_t)key; (*n)++; }
        return;
    }
    if (*dn) (*dn)--;
    for (i = 0; i < *n; i++)
        if (list[i] == key) { for (; i + 1u < *n; i++) list[i] = list[i + 1u]; (*n)--; return; }
}
static int listens_to(const slot_t *s, uint32_t src, uint32_t ch)
{
    if (s->type != P_LISTEN || (uint32_t)slot_get(s, KIND_PI, 0) != src) return 0;
    return src != 1u || (uint32_t)slot_get(s, KIND_PI, 1) == ch + 1u;
}
static int listen_apply(uint32_t t, uint32_t src, uint32_t ch)   /* the held notes, as the chord of t's LISTENs */
{
    uint32_t i, held = 0, bass = 127u, root, mask, any = 0;
    for (i = 0; i < lis_n[t]; i++) { held |= 1u << (lis_key[t][i] % 12u); if (lis_key[t][i] < bass) bass = lis_key[t][i]; }
    for (i = 0; i < NPI; i++) if (listens_to(&tracks[t].pi[i], src, ch)) tracks[t].pi[i].bits[8] = 0;   /* (FORGET: played) */
    if (!detect(held, bass % 12u, 0, &root, &mask)) return 0;
    for (i = 0; i < NPI; i++) if (listens_to(&tracks[t].pi[i], src, ch)) { listen_put(&tracks[t].pi[i], root, mask, bass); any = 1; }
    if (any && !running) { chord_mask = (uint16_t)mask; chord_root = (uint8_t)root; voice_lead(); }   /* (stopped: at once) */
    return (int)any;
}
static int has_listen(uint32_t t, uint32_t src, uint32_t ch)
{
    uint32_t i;
    for (i = 0; i < NPI; i++) if (listens_to(&tracks[t].pi[i], src, ch)) return 1;
    return 0;
}
void listen_key(uint32_t t, uint32_t key, uint32_t vel)
{
    if (t >= NTRACK || !has_listen(t, 0, 0)) return;
    held_event(lis_key[t], &lis_n[t], &lis_dn[t], key, vel);
    if (vel) listen_apply(t, 0, 0);
}
int listen_midi(uint32_t ch, uint32_t key, uint32_t vel)
{
    uint32_t t;
    int any = 0;
    for (t = 0; t < NTRACK; t++) {
        if (!has_listen(t, 1, ch & 15u)) continue;
        held_event(lis_key[t], &lis_n[t], &lis_dn[t], key, vel);
        if (vel) listen_apply(t, 1, ch & 15u);
        any = 1;
    }
    return any;
}
/* (render, each beat) LISTEN on the tracks: the notes of the last two beats; a new chord only when it's clear */
void listen_tracks(uint32_t tick)
{
    uint32_t t, i, x, b, n = playing(), kit = kit_track();
    for (t = 0; t < n; t++) {
        if (t == kit) continue;
        for (i = 0; i < NPI; i++) {
            slot_t *s = &tracks[t].pi[i];
            uint32_t src = (uint32_t)slot_get(s, KIND_PI, 0), held = 0, bass = 127u, root, mask, r0, m0;
            if (s->type != P_LISTEN || src < 2u) continue;
            for (x = 0; x < n; x++) {
                if (x == t || x == kit || (src >= 3u && x != src - 3u)) continue;
                for (b = 1; b <= 8u; b++) {
                    uint32_t p = heard[x][(tick + NHEARD - b) % NHEARD];
                    if (p <= 127u) { held |= 1u << (p % 12u); if (p < bass) bass = p; }
                }
            }
            if (held) s->bits[8] = 0;                   /* (FORGET: played) */
            if (popc(held) < 3u || !detect(held, bass % 12u, 1, &root, &mask)) continue;
            if (!listen_of(s, &r0, &m0) || r0 != root || m0 != mask || s->bits[10] != bass % 12u + 1u) listen_put(s, root, mask, bass);
        }
    }
}
void listen_tick(uint32_t tick)                         /* (render, each 16th) CHANGE: the one waiting, taken; FORGET */
{
    uint32_t t, i, n = playing(), kit = kit_track();
    for (t = 0; t < n; t++) {
        if (t == kit) continue;
        for (i = 0; i < NPI; i++) {
            slot_t *s = &tracks[t].pi[i];
            uint32_t ch, fg;
            if (s->type != P_LISTEN) continue;
            ch = (uint32_t)slot_get(s, KIND_PI, 6);
            if (s->bits[7] == 1u && (!ch || tick % (ch == 1u ? 4u : 16u) == 0u)) {
                s->bits[3] = 0;
                s->bits[0] = s->bits[4]; s->bits[1] = s->bits[5]; s->bits[2] = s->bits[6]; s->bits[10] = s->bits[11];
                s->bits[3] = 1u; s->bits[7] = 0;
            }
            if (slot_get(s, KIND_PI, 0) < 2 && lis_n[t]) s->bits[8] = 0;   /* (keys held: played) */
            fg = (uint32_t)slot_get(s, KIND_PI, 5);
            if (tick && tick % 16u == 0u) {
                if (s->bits[8] < 255u) s->bits[8]++;
                if (fg && s->bits[8] > fg) s->bits[3] = 0;   /* FORGET: the chord now again */
            }
        }
    }
}
void listen_rtfs(const slot_t *s, int32_t base, int32_t *q)   /* LISTEN's chord (or the chord now): root, 3rd, 5th, 7th */
{
    uint32_t root = chord_root % 12u, mask = chord_mask & 0xFFFu, iv[4], n = 0, i;
    int mine = listen_of(s, &root, &mask);
    if (!mine && !mask) mask = 1u << root;
    for (i = 0; i < 12u && n < 4u; i++) if (mask >> ((root + i) % 12u) & 1u) iv[n++] = i;
    q[0] = base + (int32_t)root;
    q[1] = q[0] + (int32_t)(n > 1u ? iv[1] : 4u);
    q[2] = q[0] + (int32_t)(n > 2u ? iv[2] : 7u);
    q[3] = q[0] + (int32_t)(n > 3u ? iv[3] : 12u);
    if (mine && slot_get(s, KIND_PI, 7) && s->bits[10]) {   /* BASS LOWEST: the lowest note played, under it */
        int32_t b = base + (int32_t)(s->bits[10] - 1u);
        if (b > q[0]) b -= 12;
        q[0] = b;
    }
}

/* ---- the other chord modules (pi_more passes them on) ---- */
static uint32_t has_pc(uint32_t pc) { return (uint32_t)chord_mask >> (pc % 12u) & 1u; }
static uint32_t chord_tone(uint32_t r, const uint8_t *try_, uint32_t n, uint32_t fb)   /* the first interval it has */
{
    uint32_t i;
    for (i = 0; i < n; i++) if (has_pc(r + try_[i])) return try_[i];
    return fb;
}
static uint32_t key_pcs(uint32_t t) { uint32_t p = t < NTRACK ? lock_pcs(t) : 0u; return p ? p : pcs_of(key_now, mood_now); }

static const uint8_t MOTIF_SHAPE[5][4] = {{0, 1, 3, 0}, {0, 1, 2, 3}, {0, 3, 0, 3}, {0, 0, 3, 1}, {0, 3, 1, 4}};

uint32_t pi_chord(ctx_t *c, slot_t *s)
{
    switch (s->type) {
    case P_VOICE: {                                     /* OCTAVE; RANGE; CHANGE: at the bar (bits[0]: held, + 1); DOUBLE */
        uint32_t v, k = (uint32_t)KN(c, s, KIND_PI, 0) % 4u;
        if (!voicing[0]) voice_lead();
        v = voicing[k];
        if (KN(c, s, KIND_PI, 4) && !c->preview) { if (c->pos % 16u && s->bits[0]) v = s->bits[0] - 1u; else s->bits[0] = (uint8_t)(v + 1u); }
        if (c->st % 4u && !c->preview && chance((uint32_t)KN(c, s, KIND_PI, 1)))   /* PASSING: a neighbour, off the beat */
            v = degree_move(v, c->h % 2u ? 1 : -1);
        v = fold_range(clamp_note((int32_t)v + 12 * KN(c, s, KIND_PI, 2)), (uint32_t)KN(c, s, KIND_PI, 3));
        if (KN(c, s, KIND_PI, 5) && c->nextra < 4u) { c->xvel[c->nextra] = 0; c->extra[c->nextra++] = (uint8_t)clamp_note((int32_t)v + 12); c->extra_of = v; }
        return v;
    }
    case P_BASSIST: {
        static const uint8_t THIRD[4] = {4, 3, 2, 5}, FIFTH[3] = {7, 6, 8};
        uint32_t tick = c->preview ? c->st : eng_tick, pos = tick % 16u, root = chord_root % 12u, nr, lead = (uint32_t)KN(c, s, KIND_PI, 1);
        int32_t r = 12 * (KN(c, s, KIND_PI, 2) + 1) + (int32_t)root, th = r + (int32_t)chord_tone(root, THIRD, 4, 4);
        int32_t f = r + (int32_t)chord_tone(root, FIFTH, 3, 7), p, nrp;
        nr = chord_root_at((tick / 16u + 1u) * 16u);
        nrp = r + (int32_t)((nr + 12u - root) % 12u);
        if (nrp - r > 6) nrp -= 12;
        switch (KN(c, s, KIND_PI, 0)) {
        case 1: p = pos % 8u == 0u ? r : pos % 8u == 4u ? f : c->h % 2u ? f : r; break;   /* ROOT FIFTH */
        case 2: p = c->h % 2u ? r + 12 : r; break;                                         /* OCTAVES */
        case 3:                                                                             /* WALKING: up the chord */
            p = pos < 4u ? r : pos < 8u ? th : pos < 12u ? f : nr != root ? nrp - 1 : (int32_t)degree_move((uint32_t)r, -1);
            break;
        default: p = r; break;
        }
        {                                               /* OCTAVES: some up; PASSING: a semitone toward the next chord, off the beat */
            uint32_t ov = (uint32_t)KN(c, s, KIND_PI, 3), ps = (uint32_t)KN(c, s, KIND_PI, 5), ap = (uint32_t)KN(c, s, KIND_PI, 4), rg = (uint32_t)KN(c, s, KIND_PI, 6);
            int32_t sg = ap == 1u ? -1 : ap == 2u ? (mk_hash(tick / 16u, 7u, (uint32_t)(uintptr_t)s) % 2u ? 1 : -1) : 1;
            if (ov && !c->preview && chance(ov)) p += 12;
            if (ps && pos % 2u && !c->preview && chance(ps)) p += nrp > p ? 1 : nrp < p ? -1 : 0;
            if (nr != root && pos >= 14u && (c->preview ? lead >= 50u : chance(lead)))   /* LEAD-IN: into the next chord (APPROACH) */
                p = pos == 15u ? nrp - sg : (int32_t)degree_move((uint32_t)nrp, sg);
            if (rg) { int32_t lo = 12 * (KN(c, s, KIND_PI, 2) + 1), hi = lo + 12 * (int32_t)rg; while (p < lo) p += 12; while (p >= hi) p -= 12; }   /* RANGE */
        }
        return clamp_note(p);
    }
    case P_COUNTER: {                                   /* bits 0: its last note, 1: the other's, 2: the interval */
        uint32_t x = (uint32_t)KN(c, s, KIND_PI, 0) % NTRACK, below = KN(c, s, KIND_PI, 1) != 0, against = (uint32_t)KN(c, s, KIND_PI, 2);
        uint32_t key = key_pcs(c->t), strong = c->st % 4u == 0u, d, iv = 0, best = 0xFFFFFFFFu, bq = REST, far = 12u * (uint32_t)KN(c, s, KIND_PI, 3);
        uint32_t hold = (uint32_t)KN(c, s, KIND_PI, 4), lp = (uint32_t)KN(c, s, KIND_PI, 5);   /* DISTANCE; HOLD: 2 or 4 steps; LEAPS */
        int32_t o = (int32_t)mod_heard_note(c, x), po = s->bits[1] ? (int32_t)s->bits[1] : o;
        int32_t me = s->bits[0] ? (int32_t)s->bits[0] : o + (below ? -9 : 9), dir = o > po ? 1 : o < po ? -1 : 0;
        if (hold && !c->preview && s->bits[0] && c->st % (2u << (hold - 1u))) return fold_range(s->bits[0], (uint32_t)KN(c, s, KIND_PI, 6));
        for (d = 3u + far; d <= 19u + far; d++) {
            int32_t q = below ? o - (int32_t)d : o + (int32_t)d, mv;
            uint32_t i2 = d % 12u, cons = i2 == 3u || i2 == 4u || i2 == 7u || i2 == 8u || i2 == 9u || i2 == 0u, cost;
            if (q < 0 || q > 127 || !(key >> ((uint32_t)q % 12u) & 1u)) continue;
            mv = q - me;
            cost = (uint32_t)absi(mv) * 2u * (100u - lp) / 100u;
            if (!cons) cost += strong ? 40u : 4u;
            if ((i2 == 0u || i2 == 7u) && i2 == s->bits[2] && dir && mv && (mv > 0) == (dir > 0)) cost += 60u;   /* parallel 5ths, 8ves */
            if (dir && mv && (mv > 0) == (dir > 0)) cost += against * 12u / 100u;   /* the same way as the other */
            if (dir && !mv) cost += 3u;
            if (absi(mv) > 7) cost += 6u * (100u - lp) / 100u;
            cost = cost * 4u + (c->preview ? 0u : rnd() % 3u);
            if (cost < best) { best = cost; bq = (uint32_t)q; iv = i2; }
        }
        if (bq > 127u) bq = clamp_note(o + (below ? -12 : 12));
        if (!c->preview) { s->bits[0] = (uint8_t)bq; s->bits[1] = (uint8_t)o; s->bits[2] = (uint8_t)iv; }
        return fold_range(bq, (uint32_t)KN(c, s, KIND_PI, 6));
    }
    case P_MOTIF: {
        uint8_t m[8];
        uint32_t len = (uint32_t)KN(c, s, KIND_PI, 0), n = 0, i, st2, code, ctr = (uint32_t)KN(c, s, KIND_PI, 4) % 3u;
        int32_t mv = KN(c, s, KIND_PI, 2), k = 0;
        const track_t *tr = c->tr;
        uint32_t p, bars = (uint32_t)KN(c, s, KIND_PI, 3);
        if (len < 2u) len = 2u;
        if (len > 8u) len = 8u;
        for (st2 = 0; st2 < c->len && n < len; st2++) if (tr->note[st2] <= 127u) m[n++] = tr->note[st2];
        if (!n) { static const int8_t DEF[8] = {0, 2, 1, 4, 3, 5, 4, 7}; for (n = 0; n < len; n++) m[n] = (uint8_t)degree_move(60u + key_now, DEF[n]); }
        for (i = n; i < len; i++) m[i] = m[i % n];
        code = MOTIF_SHAPE[(uint32_t)KN(c, s, KIND_PI, 1) % 5u][(c->pass / (bars ? bars : 1u)) % 4u];
        i = c->h % len;
        if (code >= 3u && ctr >= 1u) i = len - 1u - i;  /* B: backwards */
        p = m[i];
        if (code >= 3u && ctr != 1u)                    /* B: upside down, round its first note, in the key */
            p = quantize_mask(clamp_note(2 * (int32_t)m[0] - (int32_t)p), key_now, key_mask());
        k = code == 1u || code == 4u ? mv : code == 2u ? 2 * mv : 0;
        return k ? degree_move(p, k) : p;
    }
    default: return pi_play(c, s);
    }
}

/* ---- the ARP: its notes (the step's, the chord's, the keys', a track's), over octaves, in its order, a few a hit or
 * at its own speed. Its slot keeps: bits 0-1 where it is; notes 0 how many of 1-12 (the step's, at its own speed),
 * 13 the last loudness, 14 WALK's place. Keys held on its track (playing) are its notes, LATCH keeps them ---- */
static uint8_t arp_list[NTRACK][12], arp_n[NTRACK], arp_dn[NTRACK], arp_cap[128];
static slot_t *arp_slot(uint32_t t)
{
    uint32_t k;
    for (k = 0; k < NFX; k++) if (tracks[t].fx[k].type == F_ARP) return &tracks[t].fx[k];
    return 0;
}
int arp_key(uint32_t t, uint32_t key, uint32_t vel)
{
    uint32_t k = key & 127u;
    slot_t *s;
    if (!vel) {
        uint32_t tt = arp_cap[k];
        if (!tt) return 0;
        arp_cap[k] = 0; tt = (tt - 1u) % NTRACK;
        s = arp_slot(tt);
        if (arp_dn[tt]) arp_dn[tt]--;
        if (!s || !slot_get(s, KIND_FX, 4)) {           /* LATCH off: it goes with the key */
            uint8_t dn = 1;
            held_event(arp_list[tt], &arp_n[tt], &dn, k, 0);
        }
        return 1;
    }
    if (t >= NTRACK || !running || !arp_slot(t)) return 0;
    held_event(arp_list[t], &arp_n[t], &arp_dn[t], k, vel);
    arp_cap[k] = (uint8_t)(t + 1u);
    return 1;
}
uint32_t arp_held(uint32_t t) { return t < NTRACK ? arp_n[t] : 0u; }

static uint32_t reg16(const slot_t *s) { return (uint32_t)s->bits[0] | (uint32_t)s->bits[1] << 8; }
static void put16(slot_t *s, uint32_t v) { s->bits[0] = (uint8_t)v; s->bits[1] = (uint8_t)(v >> 8); }
static void sort_up(uint8_t *a, uint32_t n)
{
    uint32_t i, j;
    for (i = 1; i < n; i++) for (j = i; j > 0u && a[j] < a[j - 1u]; j--) { uint8_t x = a[j]; a[j] = a[j - 1u]; a[j - 1u] = x; }
}
static uint32_t arp_pick(uint32_t mode, uint32_t idx, uint32_t np, slot_t *s, int preview)   /* the idx-th: which */
{
    uint32_t len2, k2;
    if (mode == 3u) { uint32_t r = preview ? idx : rnd(); return r % np; }   /* RANDOM */
    if (np < 2u) return 0;
    switch (mode) {
    case 1: return np - 1u - idx % np;                  /* DOWN */
    case 2: len2 = 2u * np - 2u; k2 = idx % len2; return k2 >= np ? len2 - k2 : k2;   /* UP DOWN */
    case 5: k2 = idx % np; return k2 & 1u ? np - 1u - k2 / 2u : k2 / 2u;              /* CONVERGE: outside in */
    case 6: len2 = 2u * (np - 1u); k2 = idx % len2; return k2 & 1u ? 1u + k2 / 2u : 0u;   /* THUMB: the lowest between */
    case 7:                                             /* WALK: a neighbour, either way */
        if (preview) { len2 = 2u * np - 2u; k2 = idx % len2; return k2 >= np ? len2 - k2 : k2; }
        k2 = s->notes[14] % np;
        k2 = rnd() & 1u ? (k2 + 1u < np ? k2 + 1u : k2 - 1u) : (k2 ? k2 - 1u : 1u);
        s->notes[14] = (uint8_t)k2;
        return k2;
    default: return idx % np;                           /* UP, AS PLAYED */
    }
}
static int nothing_written(const ctx_t *c)              /* its rhythm is STEPS, and nothing is written */
{
    uint32_t k;
    for (k = 0; k < NRH; k++) if (c->tr->rh[k].type && c->tr->rh[k].type != R_STEPS) return 0;
    for (k = 0; k < c->len; k++) if (c->tr->note[k] <= 127u) return 0;
    return 1;
}
static const uint16_t ARP_TICKS[7] = {24, 32, 48, 64, 96, 192, 384};   /* 1/32, 1/16 triplets, 1/16, ... 1/2 */

void fx_arp(ctx_t *c, slot_t *s, notes_t *n)
{
    uint8_t src[16], pool[16];
    uint32_t ns = 0, np = 0, i, o2, mode = (uint32_t)KN(c, s, KIND_FX, 0) % 8u, rate = (uint32_t)KN(c, s, KIND_FX, 1);
    uint32_t oct = (uint32_t)KN(c, s, KIND_FX, 2), from = (uint32_t)KN(c, s, KIND_FX, 3), t = c->t, per = rate >= 4u ? ARP_TICKS[(rate - 4u) % 7u] : 0u, idx;
    int held = 0, had;
    note_t base = {60, 100, 24, 0, 0, 0, 0};
    if (t < NTRACK) {
        if (!slot_get(s, KIND_FX, 4) && !arp_dn[t]) arp_n[t] = 0;   /* (LATCH turned off: let go) */
        held = arp_n[t] && !c->preview;
    }
    if (!per && held && !n->n && nothing_written(c)) per = 48u;   /* (nothing written: the keys, a 16th each) */
    if (!per && !n->n) return;                          /* a few a hit: none here */
    if (n->n) base = n->nt[0];
    else base.vel = s->notes[13] >= 1u && s->notes[13] <= 127u ? s->notes[13] : 100u;
    if (held) for (i = 0; i < arp_n[t] && i < 12u; i++) src[ns++] = arp_list[t][i];
    else switch (from) {
    case 0:                                             /* THE STEP (at its own speed: kept, through the rests) */
        if (n->n) {
            for (i = 0; i < n->n && ns < 12u; i++) src[ns++] = n->nt[i].pitch;
            if (per && !c->preview) { s->notes[0] = (uint8_t)ns; for (i = 0; i < ns; i++) s->notes[1u + i] = src[i]; }
        } else if (s->notes[0] <= 12u) for (i = 0; i < s->notes[0]; i++) src[ns++] = s->notes[1u + i];
        break;
    case 1: {                                           /* THE CHORD, from its root at or below the note */
        uint32_t a = n->n ? n->nt[0].pitch : last_pitch[t % NSEQ], r = chord_root % 12u, p0, k;
        if (a > 127u) a = 60u;
        p0 = a - (a % 12u + 12u - r) % 12u;
        for (k = 0; k < 12u; k++) if (chord_mask >> ((r + k) % 12u) & 1u) src[ns++] = (uint8_t)clamp_note((int32_t)(p0 + k));
        break;
    }
    case 2: break;                                      /* THE KEYS: none held */
    default: {                                          /* a TRACK: what it played, the last bar, as it came */
        uint32_t b, j;
        for (b = 16; b-- > 0u && ns < 12u;) {
            uint32_t p = mod_heard(c, from - 3u, b);
            if (p > 127u) continue;
            for (j = 0; j < ns && src[j] != p; j++) {}
            if (j == ns) src[ns++] = (uint8_t)p;
        }
        break;
    }
    }
    if (!ns) return;                                    /* nothing to play: the step as it is */
    if (mode != 4u) sort_up(src, ns);
    for (o2 = 0; o2 < oct; o2++)
        for (i = 0; i < ns && np < 16u; i++) { uint32_t q = src[i] + 12u * o2; if (q <= 127u) pool[np++] = (uint8_t)q; }
    if (!np) return;
    if (n->n && !c->preview) s->notes[13] = base.vel;
    had = n->n != 0u;
    n->n = 0;
    if (!per) {                                         /* RATE notes a hit, across its step */
        uint32_t cnt = rate + 1u, j;
        idx = c->preview ? c->h * cnt : reg16(s);
        for (j = 0; j < cnt; j++, idx++) {
            note_t nt = base;
            nt.pitch = pool[arp_pick(mode, idx, np, s, c->preview != 0u) % np];
            nt.at = (uint16_t)(base.at + j * TICKS / cnt);
            nt.gate = (uint8_t)(TICKS / cnt * 3u / 4u);
            if (j) nt.flags &= (uint8_t)~N_SLIDE;
            n->nt[n->n++] = nt;
        }
    } else {                                            /* at its own speed: the ones falling in this step */
        uint32_t t0 = (c->pass * c->len + c->pos) * TICKS, tt = (t0 + per - 1u) / per * per, g = per * 3u / 4u;
        idx = c->preview ? t0 / per : reg16(s);
        for (; tt < t0 + TICKS && n->n < MAXN; tt += per, idx++) {
            note_t nt = base;
            nt.pitch = pool[arp_pick(mode, idx, np, s, c->preview != 0u) % np];
            nt.at = (uint16_t)(tt - t0);
            nt.gate = (uint8_t)(g > 255u ? 255u : g);
            nt.flags &= (uint8_t)~(N_SLIDE | N_POLY);
            if (n->n || !had) nt.flags &= (uint8_t)~N_ACCENT;   /* (the step's accent: its first only) */
            n->nt[n->n++] = nt;
        }
    }
    if (!c->preview) put16(s, idx);
}

/* ---- DUCK, GROOVE (fx_note passes them on) ---- */
uint32_t groove_late(uint32_t style, uint32_t st)       /* GROOVE: how late a 16th plays, in 48ths of a step */
{
    static const uint8_t SW[6] = {4, 8, 12, 15, 20, 16}, LAID[4] = {2, 8, 5, 9};
    uint32_t q = st % 4u;
    static const uint8_t BRK[8] = {0, 6, 2, 10, 0, 4, 3, 12};   /* the feels: swung 8ths, lazy, dragging, broken */
    if (style == 8u) return st % 4u == 2u ? 12u : 0u;
    if (style == 9u) return (q % 2u ? 10u : 0u) + (st % 8u == 4u ? 6u : 0u);
    if (style == 10u) return q * 4u;
    if (style == 11u) return BRK[st % 8u];
    style %= 8u;
    if (style < 6u) return q % 2u ? SW[style] : 0u;     /* each second 16th: 54% .. 71%, TRIPLETS */
    if (style == 6u) return LAID[q] + (st % 8u == 4u ? 4u : 0u);   /* LAID BACK: the backbeat later still */
    return (st * 2654435761u >> 16) % 9u + (q % 2u ? 6u : 0u);      /* LOOSE: each 16th its own, every pass */
}
void fx_chord(ctx_t *c, slot_t *s, notes_t *n)
{
    uint32_t i;
    switch (s->type) {
    case F_DUCK: {                                      /* the other's hit: how near (100: now) */
        uint32_t x = (uint32_t)KN(c, s, KIND_FX, 0), depth = (uint32_t)KN(c, s, KIND_FX, 1), drop = (uint32_t)KN(c, s, KIND_FX, 2);
        uint32_t len = (uint32_t)KN(c, s, KIND_FX, 3), b, str = 0;
        if (HX(x) == c->t || !n->n) break;
        for (b = 0; b < len; b++) if (mod_heard(c, x, b) <= 127u) { str = (len - b) * 100u / len; break; }
        if (!str || (KN(c, s, KIND_FX, 4) && !c->preview && !heard_acc[HX(x)])) break;   /* ACCENTS: its last hit, accented */
        if (c->preview ? drop * str / 100u >= 50u : chance(drop * str / 100u)) { n->n = 0; break; }
        for (i = 0; i < n->n; i++) {
            uint32_t v = KN(c, s, KIND_FX, 5) ? n->nt[i].vel + (127u - n->nt[i].vel) * depth * str / 10000u   /* INVERT: louder */
                                              : n->nt[i].vel * (100u - depth * str / 100u) / 100u;
            n->nt[i].vel = (uint8_t)(v < 1u ? 1u : v > 127u ? 127u : v);
        }
        break;
    }
    case F_GROOVE: {                                    /* SOFTER, SHORTER: the late ones; RAMP: straight to full over the pass */
        uint32_t off = groove_late((uint32_t)KN(c, s, KIND_FX, 0), c->pos) * (uint32_t)KN(c, s, KIND_FX, 1) / 100u;
        uint32_t so = off ? (uint32_t)KN(c, s, KIND_FX, 2) : 0u, sh = off ? (uint32_t)KN(c, s, KIND_FX, 3) : 0u;
        if (KN(c, s, KIND_FX, 4)) off = c->len > 1u ? off * c->pos / (c->len - 1u) : off;
        for (i = 0; i < n->n; i++) {
            uint32_t g = n->nt[i].gate * (100u - sh) / 100u, v = n->nt[i].vel * (100u - so) / 100u;
            n->nt[i].at = (uint16_t)(n->nt[i].at + off);
            if (so) n->nt[i].vel = (uint8_t)(v < 1u ? 1u : v);
            if (sh) n->nt[i].gate = (uint8_t)(g < 1u ? 1u : g);
        }
        break;
    }
    default: fx_play(c, s, n); break;
    }
}
