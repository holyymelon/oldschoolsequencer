/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's own modules (docs/RECESS.md): what makes a drum lane grow, wander, breed and live beside the others.
 *
 *   rhythm   BREED   its hits: a child of its steps and another lane's, each EVERY passes, MUTATE flipping a few;
 *                    LIKE (on): this child is the parent from now (LIKE goes back off)
 *            SPROUT  from its steps (or one hit) a hit more each EVERY passes, to MOST % of its steps, WHERE says
 *                    (on the beats first, off them, anywhere); then pruned back to the seed, and again
 *            WANDER  its steps' hits move a step at a time (MOVES each EVERY passes), never more than RANGE from home;
 *                    PULL: the chance a pass brings one home instead
 *            STYLE   what follows what in its steps (MEMORY steps back), learned again each time, makes a new pass
 *                    every EVERY passes; WILD: more chance in it
 *   FX       FILL    the last STEPS of every N bars (and every step while FILL): a ROLL (every step, louder and
 *                    louder), a BUILD (more and more), SCATTER (here and there), a RAMP (doubles, rising)
 *            RECALL  keeps its last 7 passes; at a pass's start, CHANCE that one of the last MEMORY comes back for
 *                    HOLD passes
 *            PREY    plays DELAY steps after the lane (or lanes) WITH, CHANCE of it; gets out of their way
 *            FLOCK   a hit where none of the others play slides to the next step, if they play there (PULL);
 *                    SPACE: the chance it leaves a step three or more others crowd
 *            TERRITORY  leaves the others' steps (KEEP OUT), takes empty ones (CLAIM)
 *   WITH: a lane, ALL the others, or ITS HALF (lanes 1-8 or 9-16). A module's state: bits[0..7] its hits now (64
 *   steps), bits[8..15] BREED's parent; notes[] its own; notes[63] 0 once it has begun (REST: not yet). */
#include "oss_eng.h"

#ifdef RECESS
#define KN(c, s, kind, i) knob_of(c, s, kind, i)
#define BEGUN(s) ((s)->notes[63] == 0u)

static uint32_t lane_of(const ctx_t *c) { return c->t >= NTRACK ? (c->t - NTRACK) % NLANE : 0u; }
static int written(const ctx_t *c, uint32_t st) { return c->tr->note[st % MAXSTEP] <= 127u; }
static int hit_at(uint32_t seq, uint32_t st)            /* a lane's hit at a step, as it last played (or would) */
{
    uint32_t len = track_len(seq);
    uint8_t k = disp[seq % NSEQ][st % (len ? len : 1u)].kind;
    return k == K_WRITTEN || k == K_CHANGED || k == K_ADDED;
}
static uint32_t others(const ctx_t *c, uint32_t with, uint32_t st)   /* how many of WITH hit at a step */
{
    uint32_t l, n = 0, me = lane_of(c);
    for (l = 0; l < NLANE; l++) {
        if (l == me || (with < NLANE && l != with) || (with == NLANE + 1u && l / 8u != me / 8u)) continue;
        n += (uint32_t)hit_at(NTRACK + l, st);
    }
    return n;
}
static void add_hit(const ctx_t *c, notes_t *n, uint32_t vel, uint32_t at)
{
    note_t nt = {48u, 100u, 4u, 0, 0, 0, 0};
    if (n->n >= MAXN) return;
    nt.pitch = (uint8_t)(c->last <= 127u ? c->last : 48u);
    nt.vel = (uint8_t)(vel < 1u ? 1u : vel > 127u ? 127u : vel);
    nt.at = (uint16_t)at;
    n->nt[n->n++] = nt;
}
static int fill_skipped(uint32_t pass, uint32_t skip)   /* FILL SKIP: this pass's fill left out (the same all its steps) */
{
    uint32_t h = pass * 2654435761u;
    h ^= h >> 15;
    return skip && (h >> 8) % 100u < skip;
}
static uint32_t count(const slot_t *s, uint32_t len) { uint32_t i, n = 0; for (i = 0; i < len; i++) n += (uint32_t)bit(s, i); return n; }

/* ---- rhythm ---- */
static uint32_t sp_age(const slot_t *s, uint32_t st) { return (uint32_t)s->notes[2u + (st % 64u) / 4u] >> (st % 4u * 2u) & 3u; }   /* SPROUT: a
                                                         * new hit's age, 2 bits each in notes[2..17] (0: grown) */
static void sp_set_age(slot_t *s, uint32_t st, uint32_t a)
{
    uint32_t k = 2u + (st % 64u) / 4u, sh = st % 4u * 2u;
    s->notes[k] = (uint8_t)((s->notes[k] & ~(3u << sh)) | (a & 3u) << sh);
}
static void seed(const ctx_t *c, slot_t *s)             /* its hits from its steps (BREED: its parent too) */
{
    uint32_t i;
    for (i = 0; i < 64u; i++) { put_bit(s, i, written(c, i)); if (s->type == R_BREED) put_bit(s, 64u + i, written(c, i)); }
    if (s->type == R_SPROUT && KN(c, s, KIND_RH, 3)) { for (i = 0; i < 64u; i++) put_bit(s, i, 0); put_bit(s, 0, 1); }
    if (s->type == R_SPROUT) for (i = 2; i < 18u; i++) s->notes[i] = 0;   /* (NEW SOFT: none new yet) */
    s->notes[0] = 0; s->notes[1] = 0;
    s->notes[63] = 0;
}

int rcs_rh(ctx_t *c, slot_t *s, rh_out_t *o)
{
    if (s->type != R_BREED && s->type != R_SPROUT && s->type != R_WANDER && s->type != R_STYLE) return 0;
    if (!BEGUN(s)) seed(c, s);
    o->hit = (uint8_t)bit(s, c->st % 64u);
    o->vel = c->tr->note[c->st % MAXSTEP] <= 127u ? c->tr->vel[c->st % MAXSTEP] : 100u;
    o->gate = 4u;
    if (o->hit && s->type == R_SPROUT && KN(c, s, KIND_RH, 6)) {   /* NEW SOFT: a new one a quarter, a half, three quarters */
        uint32_t age = sp_age(s, c->st);
        if (age) o->vel = (uint8_t)(1u + o->vel * age / 4u);
    }
    if (o->hit && s->type == R_WANDER && KN(c, s, KIND_RH, 7) && !written(c, c->st))   /* SOFTER: the strays */
        o->vel = (uint8_t)(1u + o->vel * (100u - (uint32_t)KN(c, s, KIND_RH, 7)) / 100u);
    return 1;
}

static uint32_t free_at(const ctx_t *c, const slot_t *s, uint32_t where)   /* SPROUT: where the next hit goes */
{
    uint32_t len = c->len, tries, st, pass;
    for (pass = 0; pass < 3u; pass++)
        for (tries = 0; tries < 24u; tries++) {
            st = rnd() % len;
            if (bit(s, st)) continue;
            if (pass == 0u && where == 0u && st % 4u) continue;   /* BEATS: on them first, then the 8ths */
            if (pass == 1u && where == 0u && st % 2u) continue;
            if (pass < 2u && where == 1u && !(st % 2u)) continue;   /* OFFBEATS */
            return st;
        }
    return len;
}

static void rh_pass(ctx_t *c, slot_t *s)
{
    uint32_t len = c->len ? c->len : 1u, i, every;
    if (!BEGUN(s)) seed(c, s);
    if (s->type == R_SPROUT && c->pass)                 /* (NEW SOFT: the new ones a pass older) */
        for (i = 0; i < 64u; i++) { uint32_t a = sp_age(s, i); if (a) sp_set_age(s, i, (a + 1u) & 3u); }
    if (s->type == R_WANDER && c->pass && KN(c, s, KIND_RH, 6) && c->pass % (uint32_t)KN(c, s, KIND_RH, 6) == 0u) { seed(c, s); return; }   /* RESET */
    every = (uint32_t)KN(c, s, KIND_RH, s->type == R_BREED || s->type == R_STYLE ? 2 : s->type == R_WANDER ? 3 : 0);
    if (!c->pass || c->pass % (every ? every : 1u)) return;
    switch (s->type) {
    case R_BREED: {                                     /* a child of its parent and WITH's steps; LIKE: this one breeds. MIX;
                                                         * MOST; THE ONE; CROSSOVER: a cut, half and half, step by step */
        uint32_t with = NTRACK + (uint32_t)KN(c, s, KIND_RH, 0) % NLANE, cut = 1u + rnd() % (len > 1u ? len - 1u : 1u);
        uint32_t mut = (uint32_t)KN(c, s, KIND_RH, 1), xo = (uint32_t)KN(c, s, KIND_RH, 7), most = (uint32_t)KN(c, s, KIND_RH, 5);
        int32_t cm = (int32_t)cut + KN(c, s, KIND_RH, 4) * (int32_t)len / 100;
        cut = xo == 1u ? len / 2u : cm < 0 ? 0u : cm > (int32_t)len ? len : (uint32_t)cm;
        if (KN(c, s, KIND_RH, 3)) { for (i = 0; i < 64u; i++) put_bit(s, 64u + i, bit(s, i)); slot_set(s, KIND_RH, 3, 0); }
        for (i = 0; i < len; i++) {
            int a = bit(s, 64u + i), b = TR(with)->note[i % MAXSTEP] <= 127u;
            put_bit(s, i, (xo == 2u ? (rnd() % 100u < (uint32_t)(50 + KN(c, s, KIND_RH, 4)) ? a : b) : i < cut ? a : b) ^ (int)chance(mut / 4u));
        }
        if (KN(c, s, KIND_RH, 6)) put_bit(s, 0, 1);    /* THE ONE */
        while (most && count(s, len) > most) { uint32_t q = rnd() % len; if (bit(s, q) && !(q == 0u && KN(c, s, KIND_RH, 6))) put_bit(s, q, 0); }   /* MOST */
        break;
    }
    case R_SPROUT: {                                    /* a hit more, to MOST; then pruned back to the seed. PRUNE: so many a
                                                         * pass; HOLD: passes at MOST first; THE ONE: always */
        uint32_t n = count(s, len), most = len * (uint32_t)KN(c, s, KIND_RH, 1) / 100u, the1 = KN(c, s, KIND_RH, 7) != 0;
        if (most < 1u) most = 1u;
        if (the1) put_bit(s, 0, 1);
        if (s->notes[0] == 0u) {
            if (n < most) { uint32_t st = free_at(c, s, (uint32_t)KN(c, s, KIND_RH, 2)); if (st < len) { put_bit(s, st, 1); sp_set_age(s, st, 1u); } }
            else if (s->notes[1] < (uint32_t)KN(c, s, KIND_RH, 5)) s->notes[1]++;
            else { s->notes[0] = 1u; s->notes[1] = 0; }
        } else {
            uint32_t tries, done = 1u, one = KN(c, s, KIND_RH, 3) != 0, k, prune = (uint32_t)KN(c, s, KIND_RH, 4);
            for (k = 0; k < (prune ? prune : 1u) && done; k++)
                for (tries = 0, done = 0; tries < 48u && !done; tries++) {
                    uint32_t st = rnd() % len;
                    if (bit(s, st) && !(one ? st == 0u : written(c, st)) && !(the1 && st == 0u)) { put_bit(s, st, 0); done = 1u; }
                }
            if (!done) s->notes[0] = 0;                 /* (back to the seed: growing again) */
        }
        break;
    }
    case R_WANDER: {                                    /* a hit a step, never far from home; PULL: one home again */
        uint32_t m, moves = (uint32_t)KN(c, s, KIND_RH, 0), range = (uint32_t)KN(c, s, KIND_RH, 2);
        uint32_t way = (uint32_t)KN(c, s, KIND_RH, 4), keep = (uint32_t)KN(c, s, KIND_RH, 5);   /* WAY; KEEP */
        for (m = 0; m < moves; m++) {
            uint32_t tries;
            if (chance((uint32_t)KN(c, s, KIND_RH, 1))) {
                for (tries = 0; tries < 32u; tries++) {   /* a home step empty: the nearest stray comes back to it */
                    uint32_t h = rnd() % len, d;
                    if (!written(c, h) || bit(s, h)) continue;
                    for (d = 1; d <= range; d++) {
                        uint32_t a = (h + d) % len, b = (h + len - d) % len;
                        if (bit(s, a) && !written(c, a)) { put_bit(s, a, 0); put_bit(s, h, 1); break; }
                        if (bit(s, b) && !written(c, b)) { put_bit(s, b, 0); put_bit(s, h, 1); break; }
                    }
                    break;
                }
                continue;
            }
            for (tries = 0; tries < 32u; tries++) {
                uint32_t h = rnd() % len, r = rnd() & 1u, to, d, near = 0;
                if (way) r = way == 1u;
                to = r ? (h + 1u) % len : (h + len - 1u) % len;
                if (!bit(s, h) || bit(s, to) || (keep == 1u && !h) || (keep == 2u && !(h % 4u))) continue;
                for (d = 0; d <= range && !near; d++) near = written(c, (to + d) % len) || written(c, (to + len - d) % len);
                if (!near) continue;
                put_bit(s, h, 0); put_bit(s, to, 1);
                break;
            }
        }
        break;
    }
    case R_STYLE: {                                     /* what follows what, learned from its steps; a new pass from it */
        uint8_t n0[16], n1[16];
        uint32_t k = (uint32_t)KN(c, s, KIND_RH, 0), wild = (uint32_t)KN(c, s, KIND_RH, 1), mask = (1u << k) - 1u, ctx = 0, any = 0;
        for (i = 0; i < 16u; i++) n0[i] = n1[i] = 0;
        for (i = 0; i < len; i++) {
            uint32_t j, cx = 0;
            for (j = k; j > 0u; j--) cx = cx << 1 | (uint32_t)written(c, (i + len * 4u - j) % len);
            if (written(c, i)) n1[cx & mask]++; else n0[cx & mask]++;
            any |= (uint32_t)written(c, i);
        }
        if (!any) break;
        for (i = k; i > 0u; i--) ctx = ctx << 1 | (uint32_t)written(c, (len * 4u - i) % len);
        for (i = 0; i < len; i++) {
            uint32_t cx = ctx & mask, tot = (uint32_t)n0[cx] + n1[cx], p = tot ? ((uint32_t)n1[cx] * 100u + 50u) / (tot + 1u) : 25u, on;
            p = p + ((int32_t)50 - (int32_t)p) * (int32_t)wild / 100;
            on = rnd() % 100u < p;
            if (KN(c, s, KIND_RH, 4) && chance((uint32_t)KN(c, s, KIND_RH, 4))) on = (uint32_t)written(c, i);   /* KEEP */
            put_bit(s, i, (int)on);
            ctx = ctx << 1 | on;
        }
        if (!count(s, len)) for (i = 0; i < len; i++) put_bit(s, i, written(c, i));
        if (KN(c, s, KIND_RH, 3)) put_bit(s, 0, 1);    /* THE ONE */
        break;
    }
    default: break;
    }
}

/* ---- FX ---- */
int rcs_fx(ctx_t *c, slot_t *s, notes_t *n)
{
    uint32_t st = c->st, len = c->len ? c->len : 1u;
    switch (s->type) {
    case F_FILL: {
        uint32_t kind = (uint32_t)KN(c, s, KIND_FX, 0), ev = (uint32_t)KN(c, s, KIND_FX, 1), steps = (uint32_t)KN(c, s, KIND_FX, 2);
        uint32_t amt = (uint32_t)KN(c, s, KIND_FX, 3), bars = ev ? 1u << ev : 0u, start, span, f, vel, sp = (uint32_t)KN(c, s, KIND_FX, 4);
        uint32_t skip = (uint32_t)KN(c, s, KIND_FX, 6);
        if (c->preview) break;
        if (!FILLING && bars && KN(c, s, KIND_FX, 5) && st == 0u && c->pass && c->pass % bars == 0u && !fill_skipped(c->pass - 1u, skip)) {
            if (!n->n) add_hit(c, n, 120u, 0);          /* LANDING: the step after it */
            else { n->nt[0].vel = (uint8_t)(n->nt[0].vel > 100u ? 127u : n->nt[0].vel + 27u); n->nt[0].flags |= N_ACCENT; }
            return 1;
        }
        if (FILLING) { start = 0; span = len; }
        else if (bars && c->pass % bars == bars - 1u && st + steps >= len && !fill_skipped(c->pass, skip)) { start = len > steps ? len - steps : 0u; span = len - start; }
        else break;
        f = (st - start) * 100u / (span ? span : 1u);
        vel = 50u + f * 70u / 100u;
        if (kind == 1u && !chance(amt * f / 100u + 10u)) break;   /* BUILD: more and more */
        if (kind == 2u) { if (!chance(amt)) break; vel = 40u + rnd() % 80u; }   /* SCATTER */
        if (!n->n) add_hit(c, n, vel * (kind == 0u ? amt + 30u : 100u) / 100u, 0);
        else if (n->nt[0].vel < vel) n->nt[0].vel = (uint8_t)vel;
        if (kind == 3u) add_hit(c, n, vel * 7u / 10u, 24u);   /* RAMP: a double, half a step on */
        if (sp == 1u && kind != 3u) add_hit(c, n, vel * 9u / 10u, 24u);   /* SPEED 32NDS */
        if (sp == 2u) { add_hit(c, n, vel * 9u / 10u, 16u); add_hit(c, n, vel * 9u / 10u, 32u); }   /* TRIPLETS */
        return 1;
    }
    case F_RECALL: {                                    /* notes[0..55] 7 passes; 56 where; 57 one back (0: none); 58 hold; 59 how many */
        uint32_t i;
        if (!BEGUN(s)) { for (i = 0; i < 63u; i++) s->notes[i] = 0; s->notes[63] = 0; }
        if (c->preview) return 1;
        put_bit(s, st % 64u, n->n > 0u);                /* this pass, as it would play */
        if (s->notes[57]) {                             /* SOFTER; BOTH: its own hits too */
            uint32_t at = (s->notes[56] + 7u - s->notes[57] % 8u) % 7u, on = s->notes[at * 8u + (st % 64u) / 8u] >> (st % 8u) & 1u;
            uint32_t sf = (uint32_t)KN(c, s, KIND_FX, 3), i;
            if (on && !n->n) add_hit(c, n, 100u * (100u - sf) / 100u, 0);
            else if (!on && !KN(c, s, KIND_FX, 5)) n->n = 0;
            else if (sf) for (i = 0; i < n->n; i++) n->nt[i].vel = (uint8_t)(1u + n->nt[i].vel * (100u - sf) / 100u);
        }
        return 1;
    }
    case F_PREY: {
        uint32_t with = (uint32_t)KN(c, s, KIND_FX, 0), d = (uint32_t)KN(c, s, KIND_FX, 1), ch = (uint32_t)KN(c, s, KIND_FX, 2);
        if (c->preview) return 1;
        if (!n->n && others(c, with, KN(c, s, KIND_FX, 5) ? (st + d) % len : (st + len * 4u - d) % len) && chance(ch))   /* AHEAD */
            add_hit(c, n, 90u * (100u - (uint32_t)KN(c, s, KIND_FX, 3)) / 100u, 0);   /* SOFTER */
        else if (n->n && others(c, with, st) && chance(ch * (100u - (uint32_t)KN(c, s, KIND_FX, 4)) / 200u)) n->n = 0;   /* (out of its way; BOLD: less) */
        return 1;
    }
    case F_FLOCK: {
        uint32_t with = (uint32_t)KN(c, s, KIND_FX, 0), here, next;
        if (c->preview) return 1;
        here = others(c, with, st); next = others(c, with, (st + 1u) % len);
        if (s->notes[0] == 1u && !n->n) { add_hit(c, n, 90u, 0); s->notes[0] = 0; return 1; }
        if (s->notes[0] == 2u && n->n) { n->n = 0; s->notes[0] = 0; return 1; }   /* (EARLIER: it went a step before) */
        s->notes[0] = 0;
        if (KN(c, s, KIND_FX, 3) != 1 && n->n && !here && next && chance((uint32_t)KN(c, s, KIND_FX, 1))) { n->n = 0; s->notes[0] = 1u; }   /* to the next */
        else if (n->n && here >= (uint32_t)KN(c, s, KIND_FX, 5) && chance((uint32_t)KN(c, s, KIND_FX, 2))) n->n = 0;   /* (a crowd: CROWD) */
        else if (KN(c, s, KIND_FX, 3) && !n->n && here && written(c, (st + 1u) % len) && !next && chance((uint32_t)KN(c, s, KIND_FX, 1))) {
            add_hit(c, n, 90u, 0); s->notes[0] = 2u;    /* WAY EARLIER: its next step's lone hit, here with them */
        } else if (KN(c, s, KIND_FX, 4) && !n->n && here && chance((uint32_t)KN(c, s, KIND_FX, 4))) add_hit(c, n, 90u, 0);   /* JOIN */
        return 1;
    }
    case F_TERRITORY: {
        uint32_t with = (uint32_t)KN(c, s, KIND_FX, 0), here, wh;
        if (c->preview) return 1;
        here = others(c, with, st);
        if (KN(c, s, KIND_FX, 5)) here += others(c, with, (st + 1u) % len) + others(c, with, (st + len - 1u) % len);   /* BORDER */
        wh = (uint32_t)KN(c, s, KIND_FX, 3);
        if (n->n && here && chance((uint32_t)KN(c, s, KIND_FX, 1))) n->n = 0;
        else if (!n->n && !here && !(wh == 1u && st % 4u) && !(wh == 2u && !(st % 4u)) && chance((uint32_t)KN(c, s, KIND_FX, 2)))   /* WHERE */
            add_hit(c, n, 80u * (100u - (uint32_t)KN(c, s, KIND_FX, 4)) / 100u, 0);   /* SOFTER */
        return 1;
    }
    default: return 0;
    }
    return 1;
}

void rcs_pass(ctx_t *c, uint32_t kind, slot_t *s)
{
    uint32_t len = c->len ? c->len : 1u, i;
    if (kind == KIND_RH && (s->type == R_BREED || s->type == R_SPROUT || s->type == R_WANDER || s->type == R_STYLE)) { rh_pass(c, s); return; }
    if (kind == KIND_FX && s->type == F_SHUFFLE && KN(c, s, KIND_FX, 0) == 4 && c->pass % (uint32_t)KN(c, s, KIND_FX, 1) == 0u) {
        uint32_t sl = len / 2u;                         /* CHOP: two-step slices, the first in place, the rest chopped */
        for (i = 0; i < sl; i++) {
            uint32_t from = i ? rnd() % sl : 0u;
            s->notes[2u * i] = (uint8_t)(2u * from); s->notes[2u * i + 1u] = (uint8_t)(2u * from + 1u);
        }
        if (len & 1u) s->notes[len - 1u] = (uint8_t)(len - 1u);
    }
    if (kind == KIND_FX && s->type == F_RECALL && BEGUN(s) && c->pass) {   /* the pass that ended: kept; maybe one back */
        uint32_t at = s->notes[56] % 7u, mem = (uint32_t)KN(c, s, KIND_FX, 1), have;
        for (i = 0; i < 8u; i++) { s->notes[at * 8u + i] = s->bits[i]; s->bits[i] = 0; }
        s->notes[56] = (uint8_t)((at + 1u) % 7u);
        if (s->notes[59] < 7u) s->notes[59]++;
        have = s->notes[59];
        if (s->notes[58]) s->notes[58]--;
        else s->notes[57] = 0;
        if (!s->notes[57] && have >= 2u && chance((uint32_t)KN(c, s, KIND_FX, 0))) {
            uint32_t wc = (uint32_t)KN(c, s, KIND_FX, 4), most = mem < have ? mem : have;   /* WHICH */
            s->notes[57] = (uint8_t)(wc == 1u ? most : wc == 2u ? 2u : 2u + rnd() % (most - 1u));   /* (2 back or more: the last is what plays) */
            s->notes[58] = (uint8_t)(KN(c, s, KIND_FX, 2) - 1);
        }
    }
}
#endif
