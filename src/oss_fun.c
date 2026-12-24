/* SPDX-License-Identifier: GPL-3.0-only */
/* The fifth lot of modules: games, signals and found things.
 * Rhythm: SNAKE, BLOCKS, RALLY (their state in the slot, moved as they play), MORSE, PLANETS (a sum of time).
 * Each a function of the step being played (ctx_t), as the others (oss_play.c, oss_more.c). */
#include "oss_eng.h"

#define KN(c, s, kind, i) knob_of(c, s, kind, i)
static uint32_t where(const ctx_t *c) { return c->pass * c->len + c->pos; }   /* steps since PLAY, on this track */
static uint32_t mix(uint32_t h) { h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16; return h; }
static void hit_at(rh_out_t *o, uint32_t at, uint32_t vel)   /* a hit at a 48th of the step: the first, or one more (two at
                                                         * once: one, the louder) */
{
    uint32_t k;
    if (at > 47u) at = 47u;
    if (vel < 1u) vel = 1u;
    if (vel > 127u) vel = 127u;
    if (!o->hit) { o->hit = 1u; o->late = (uint8_t)at; o->vel = (uint8_t)vel; return; }
    if (o->late == at) { if (vel > o->vel) o->vel = (uint8_t)vel; return; }
    for (k = 0; k < o->nmore; k++) if (o->more_at[k] == at) { if (vel > o->more_vel[k]) o->more_vel[k] = (uint8_t)vel; return; }
    if (o->nmore < 3u) { o->more_at[o->nmore] = (uint8_t)at; o->more_vel[o->nmore++] = (uint8_t)vel; }
}

/* ---- SNAKE: on a board the size of the track (16 steps: 4 x 4, a row a beat; 32: 8 x 4; 64: 8 x 8). notes[0] its
 * head's cell, [1] its length, [2] its heading (0 up, 1 right, 2 down, 3 left), [3] the food, [4] the moves it lies dead
 * for, [5] the board's cells, [6] 0xA5 once set up; bits: each segment's way to the next, 2 bits each, head first ---- */
#define SN_NONE 255u
uint32_t snake_cells(uint32_t len) { return len > 32u ? 64u : len > 16u ? 32u : 16u; }
static uint32_t sn_w(uint32_t cells) { return cells > 16u ? 8u : 4u; }
static uint32_t sn_step(uint32_t cell, uint32_t d, uint32_t cells, int wrap)   /* the next cell that way (SN_NONE: the wall) */
{
    uint32_t w = sn_w(cells), h = cells / w, x = cell % w, y = cell / w;
    switch (d & 3u) {
    case 0: if (!y && !wrap) return SN_NONE; y = (y + h - 1u) % h; break;
    case 1: if (x == w - 1u && !wrap) return SN_NONE; x = (x + 1u) % w; break;
    case 2: if (y == h - 1u && !wrap) return SN_NONE; y = (y + 1u) % h; break;
    default: if (!x && !wrap) return SN_NONE; x = (x + w - 1u) % w; break;
    }
    return y * w + x;
}
static uint32_t sn_seg(const slot_t *s, uint32_t i) { return (uint32_t)(s->bits[(i >> 2) & 15u] >> ((i & 3u) * 2u)) & 3u; }
static void sn_push(slot_t *s, uint32_t d)              /* a new segment at the head: the rest move down one */
{
    uint32_t i, carry = d & 3u;
    for (i = 0; i < 16u; i++) { uint32_t out = (uint32_t)s->bits[i] >> 6; s->bits[i] = (uint8_t)((uint32_t)s->bits[i] << 2 | carry); carry = out; }
}
uint32_t snake_at(const slot_t *s, uint32_t cell)       /* 0: empty; 1 body, 2 head, 3 food */
{
    uint32_t cells = s->notes[5], q = s->notes[0], i, n = s->notes[1];
    if (s->notes[6] != 0xA5u || !cells) return 0;
    for (i = 0; i < n && q < cells; i++) {
        if (q == cell) return i ? 1u : 2u;
        q = sn_step(q, sn_seg(s, i), cells, 1);
    }
    if (cell == s->notes[3]) return 3u;
    for (i = 0; i < s->notes[7] && i < 2u; i++) if (cell == s->notes[8u + i]) return 3u;   /* (FOOD: the others) */
    return 0u;
}
static int sn_food_at(const slot_t *s, uint32_t cell)   /* -1 none; 0 the food, 1-2 the others */
{
    uint32_t i;
    if (cell == s->notes[3]) return 0;
    for (i = 0; i < s->notes[7] && i < 2u; i++) if (cell == s->notes[8u + i]) return (int)i + 1;
    return -1;
}
static uint32_t sn_tail(const slot_t *s)
{
    uint32_t q = s->notes[0], i;
    for (i = 0; i + 1u < s->notes[1]; i++) q = sn_step(q, sn_seg(s, i), s->notes[5], 1);
    return q;
}
static void sn_food(slot_t *s, uint32_t (*dice)(void))
{
    uint32_t cells = s->notes[5], r = dice() % cells, k;
    for (k = 0; k < cells; k++) {
        uint32_t q = (r + k) % cells;
        uint32_t at = snake_at(s, q);
        if (!at || (at == 3u && sn_food_at(s, q) == 0)) { s->notes[3] = (uint8_t)q; return; }
    }
    s->notes[3] = SN_NONE;                              /* (the board full: it has won) */
}
static void sn_new(slot_t *s, uint32_t cells, uint32_t (*dice)(void))   /* 3 long, heading right, a row of its own */
{
    uint32_t w = sn_w(cells), i;
    for (i = 0; i < 16u; i++) s->bits[i] = 0xFFu;       /* (heading right: each segment's way to the next, left) */
    s->notes[5] = (uint8_t)cells; s->notes[6] = 0xA5u;
    s->notes[0] = (uint8_t)((dice() % (cells / w)) * w + 2u);
    s->notes[1] = 3u; s->notes[2] = 1u; s->notes[4] = 0; s->notes[7] = 0;
    sn_food(s, dice);
}
static uint32_t sn_dist(uint32_t a, uint32_t b, uint32_t cells, int wrap)
{
    uint32_t w = sn_w(cells), h = cells / w;
    int32_t dx = (int32_t)(a % w) - (int32_t)(b % w), dy = (int32_t)(a / w) - (int32_t)(b / w);
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    if (wrap) { if (dx > (int32_t)w / 2) dx = (int32_t)w - dx; if (dy > (int32_t)h / 2) dy = (int32_t)h - dy; }
    return (uint32_t)(dx + dy);
}
static uint32_t sn_near(const slot_t *s, uint32_t q, uint32_t cells, int wrap)   /* to the nearest food */
{
    uint32_t i, d = sn_dist(q, s->notes[3], cells, wrap);
    for (i = 0; i < s->notes[7] && i < 2u; i++) { uint32_t e = sn_dist(q, s->notes[8u + i], cells, wrap); if (e < d) d = e; }
    return d;
}
static void sn_feed(const ctx_t *c, slot_t *s)          /* FOOD: the others, so many on the board */
{
    uint32_t want = (uint32_t)KN(c, s, KIND_RH, 4), cells = s->notes[5];
    want = want > 1u ? want - 1u : 0u;
    if (s->notes[7] > want) s->notes[7] = (uint8_t)want;
    while (s->notes[7] < want && s->notes[3] != SN_NONE) {
        uint32_t r = rnd() % cells, k;
        for (k = 0; k < cells; k++) if (!snake_at(s, (r + k) % cells)) break;
        if (k == cells) return;
        s->notes[8u + s->notes[7]] = (uint8_t)((r + k) % cells); s->notes[7]++;
    }
}
static void sn_move(const ctx_t *c, slot_t *s)
{
    uint32_t cells = s->notes[5], head = s->notes[0], hd = s->notes[2], d, best = 4u, bestd = 999u, tail = sn_tail(s), nx;
    int wrap = KN(c, s, KIND_RH, 2) == 0;
    if (s->notes[4]) { sn_new(s, cells, rnd); return; } /* dead a move: a new one */
    if (!chance((uint32_t)KN(c, s, KIND_RH, 1))) {      /* not hungry: a way at random (it may bite itself) */
        d = (hd + 3u + rnd() % 3u) % 4u;
        best = d;
    } else for (d = 0; d < 4u; d++) {                   /* hungry: toward the food, never into itself if it can help it */
        uint32_t at, q = sn_step(head, d, cells, wrap);
        if (d == (hd + 2u) % 4u || q == SN_NONE) continue;
        at = snake_at(s, q);
        if ((at == 1u || at == 2u) && !(q == tail && sn_food_at(s, q) < 0)) continue;
        if (sn_near(s, q, cells, wrap) < bestd) { bestd = sn_near(s, q, cells, wrap); best = d; }
    }
    if (best > 3u) best = hd;                           /* (nowhere safe: on it goes) */
    if (KN(c, s, KIND_RH, 7) && chance((uint32_t)KN(c, s, KIND_RH, 7))) best = (best + (rnd() & 1u ? 1u : 3u)) % 4u;   /* TURNS */
    nx = sn_step(head, best, cells, wrap);
    if (nx != SN_NONE && sn_food_at(s, nx) < 0) {       /* not eating: the tail moves away first */
        uint32_t at = snake_at(s, nx);
        if ((at == 1u || at == 2u) && nx != tail) nx = SN_NONE;
    }
    if (nx == SN_NONE) { s->notes[4] = 1u; return; }    /* bitten, or the wall: it lies there a move, then again */
    sn_push(s, (best + 2u) % 4u);
    s->notes[0] = (uint8_t)nx; s->notes[2] = (uint8_t)best;
    if (sn_food_at(s, nx) >= 0) {
        int f = sn_food_at(s, nx);
        uint32_t rs = (uint32_t)KN(c, s, KIND_RH, 5);
        if (s->notes[1] < cells) s->notes[1]++;
        if (f) { if (f == 1 && s->notes[7] > 1u) s->notes[8] = s->notes[9]; s->notes[7]--; }   /* (another: a new one later) */
        else sn_food(s, rnd);
        if (s->notes[3] == SN_NONE) s->notes[4] = 1u;   /* (the whole board: won, and again) */
        if (rs && s->notes[1] >= (rs > 4u ? rs : 4u)) s->notes[1] = 3u;   /* RESET: 3 long again */
    }
}
static int snake(ctx_t *c, slot_t *s, rh_out_t *o)
{
    static const uint8_t PER[4] = {16, 8, 4, 2};
    uint32_t cells = snake_cells(c->len), v = (uint32_t)KN(c, s, KIND_RH, 3), at, pl;
    if (!c->preview) {
        if (s->notes[6] != 0xA5u || s->notes[5] != cells) sn_new(s, cells, rnd);
        else if (where(c) % PER[(uint32_t)KN(c, s, KIND_RH, 0) % 4u] == 0u && where(c)) sn_move(c, s);
        sn_feed(c, s);
    }
    at = snake_at(s, c->st % cells);
    pl = (uint32_t)KN(c, s, KIND_RH, 6);                /* PLAYS: all, its head only, no food */
    if (!at || (pl == 1u && at != 2u) || (pl == 2u && at == 3u)) return 1;
    if (s->notes[4]) { if (at != 3u) hit_at(o, 0, v * 2u / 5u); return 1; }   /* dead: its body, softly */
    hit_at(o, 0, at == 2u ? v + 25u : at == 3u ? v * 3u / 10u : v);   /* the head: an accent; the food: a ghost */
    return 1;
}

/* ---- BLOCKS: a well 16 wide (the steps) and 8 deep, its rows in bits (row r: bits[2r], bits[2r + 1]; 0 the bottom).
 * notes[0] the piece falling, [1] its turn, [2] its column, [3] its row, [4] a cleared line's steps of 16ths left,
 * [5] the lines it cleared, [6] 0xA5 once set up ---- */
const uint16_t BLOCK[7][4] = {                          /* I O T S Z J L, each turn a 4 x 4: bit y x 4 + x, y up */
    {0x000F, 0x1111, 0x000F, 0x1111}, {0x0033, 0x0033, 0x0033, 0x0033}, {0x0027, 0x0131, 0x0072, 0x0232},
    {0x0063, 0x0132, 0x0063, 0x0132}, {0x0036, 0x0231, 0x0036, 0x0231}, {0x0017, 0x0311, 0x0074, 0x0223},
    {0x0047, 0x0113, 0x0071, 0x0322},
};
uint32_t blocks_row(const slot_t *s, uint32_t r) { return r < 8u ? (uint32_t)s->bits[2u * r] | (uint32_t)s->bits[2u * r + 1u] << 8 : 0u; }
static void bl_put(slot_t *s, uint32_t r, uint32_t v) { s->bits[2u * r] = (uint8_t)v; s->bits[2u * r + 1u] = (uint8_t)(v >> 8); }
static int bl_fits(const uint16_t *rows, uint32_t m, int32_t x, int32_t y)   /* mask m at column x, row y: in the well, free */
{
    uint32_t k;
    for (k = 0; k < 16u; k++) {
        int32_t cx, cy;
        if (!(m >> k & 1u)) continue;
        cx = x + (int32_t)(k % 4u); cy = y + (int32_t)(k / 4u);
        if (cx < 0 || cx > 15 || cy < 0) return 0;
        if (cy < 8 && rows[cy] >> cx & 1u) return 0;
    }
    return 1;
}
static int32_t bl_drop(const uint16_t *rows, uint32_t m, int32_t x) { int32_t y = 8; while (y > 0 && bl_fits(rows, m, x, y - 1)) y--; return y; }
static int bl_lock(uint16_t *rows, uint32_t m, int32_t x, int32_t y, uint32_t *lines)   /* 0: it sticks out (topped out) */
{
    uint32_t k, r, out = 0;
    for (k = 0; k < 16u; k++) if (m >> k & 1u) {
        int32_t cy = y + (int32_t)(k / 4u);
        if (cy >= 8) return 0;
        rows[cy] = (uint16_t)(rows[cy] | 1u << (x + (int32_t)(k % 4u)));
    }
    for (r = 0; r < 8u; r++) if (rows[r] != 0xFFFFu) rows[out++] = rows[r];
    *lines = 8u - out;
    while (out < 8u) rows[out++] = 0;
    return 1;
}
static int32_t bl_score(const uint16_t *rows, uint32_t lines)   /* a placement's worth (the well after it) */
{
    uint32_t col, r, ht[16], holes = 0, agg = 0, bump = 0;
    for (col = 0; col < 16u; col++) {
        ht[col] = 0;
        for (r = 8u; r-- > 0u;) if (rows[r] >> col & 1u) { ht[col] = r + 1u; break; }
        for (r = 0; r < ht[col]; r++) holes += !(rows[r] >> col & 1u);
        agg += ht[col];
        if (col) bump += ht[col] > ht[col - 1u] ? ht[col] - ht[col - 1u] : ht[col - 1u] - ht[col];
    }
    return 76 * (int32_t)lines - 51 * (int32_t)agg - 36 * (int32_t)holes * 3 - 18 * (int32_t)bump;
}
static void bl_spawn(const ctx_t *c, slot_t *s)         /* a new piece, turned and placed (SKILL: well; else anywhere) */
{
    static const uint8_t SET[3][7] = {{0, 1, 2, 3, 4, 5, 6}, {0, 1, 5, 6, 0, 1, 1}, {2, 3, 4, 2, 3, 4, 2}};
    uint16_t rows[8], tmp[8];
    uint32_t p = SET[(uint32_t)KN(c, s, KIND_RH, 2) % 3u][rnd() % 7u], rot, br = 0, r, lines;
    int32_t x, bx = 6, best = -2147483647;
    for (r = 0; r < 8u; r++) rows[r] = (uint16_t)blocks_row(s, r);
    if (chance((uint32_t)KN(c, s, KIND_RH, 1))) {
        for (rot = 0; rot < 4u; rot++)
            for (x = 0; x < 16; x++) {
                int32_t y, sc;
                if (!bl_fits(rows, BLOCK[p][rot], x, 8)) continue;
                y = bl_drop(rows, BLOCK[p][rot], x);
                for (r = 0; r < 8u; r++) tmp[r] = rows[r];
                sc = bl_lock(tmp, BLOCK[p][rot], x, y, &lines) ? bl_score(tmp, lines) : -1000000;
                if (sc > best) { best = sc; br = rot; bx = x; }
            }
    } else {
        br = rnd() % 4u;
        for (r = 0; r < 16u; r++) { bx = (int32_t)(rnd() % 16u); if (bl_fits(rows, BLOCK[p][br], bx, 8)) break; }
        if (!bl_fits(rows, BLOCK[p][br], bx, 8)) bx = 0;
    }
    s->notes[0] = (uint8_t)p; s->notes[1] = (uint8_t)br; s->notes[2] = (uint8_t)bx; s->notes[3] = 8u;
}
static void bl_fall(const ctx_t *c, slot_t *s)          /* a row down, or it lands: lines cleared, a new piece */
{
    uint16_t rows[8];
    uint32_t r, m = BLOCK[s->notes[0] % 7u][s->notes[1] % 4u], lines = 0;
    int32_t x = (int32_t)s->notes[2], y = (int32_t)s->notes[3];
    for (r = 0; r < 8u; r++) rows[r] = (uint16_t)blocks_row(s, r);
    if (y > 0 && bl_fits(rows, m, x, y - 1)) { s->notes[3] = (uint8_t)(y - 1); return; }
    if (!bl_lock(rows, m, x, y, &lines)) for (r = 0; r < 8u; r++) rows[r] = 0;   /* topped out: the well empties */
    for (r = 0; r < 8u; r++) bl_put(s, r, rows[r]);
    if (lines) { s->notes[4] = 16u; s->notes[5] = (uint8_t)lines; }
    bl_spawn(c, s);
}
static int blocks(ctx_t *c, slot_t *s, rh_out_t *o)
{
    static const uint8_t PER[4] = {16, 8, 4, 2};
    uint32_t v = (uint32_t)KN(c, s, KIND_RH, 3), col = c->st % 16u, r, h = 0, row = ((uint32_t)KN(c, s, KIND_RH, 4) + 7u) % 8u;
    uint32_t rs = (uint32_t)KN(c, s, KIND_RH, 5), cl = (uint32_t)KN(c, s, KIND_RH, 7), w = where(c);
    if (!c->preview) {
        uint32_t per = PER[(uint32_t)KN(c, s, KIND_RH, 0) % 4u];
        if (KN(c, s, KIND_RH, 6)) {                     /* GRAVITY: faster as it fills */
            uint32_t top = 0;
            for (r = 0; r < 8u; r++) if (blocks_row(s, r)) top = r + 1u;
            per >>= top / 3u;
            if (!per) per = 1u;
        }
        if (s->notes[6] != 0xA5u) { for (r = 0; r < 16u; r++) s->bits[r] = 0; s->notes[4] = 0; s->notes[6] = 0xA5u; bl_spawn(c, s); }
        else if (w % per == 0u && w) bl_fall(c, s);
        if (rs && w && w % (16u * rs) == 0u) for (r = 0; r < 16u; r++) s->bits[r] = 0;   /* RESET: the well empty */
    }
    if (s->notes[4]) {                                  /* a line cleared: a bar of 16ths, rising (four lines: 32nds) */
        uint32_t k = 16u - s->notes[4], vv = v * (60u + k * 40u / 16u) / 100u;
        if (cl == 1u) { hit_at(o, 0, v + 25u); if (!c->preview) s->notes[4] = 0; return 1; }   /* CLEARS: an accent */
        if (!cl) {                                      /* (a rest: none) */
            hit_at(o, 0, vv);
            if (s->notes[5] >= 4u) hit_at(o, 24, vv * 4u / 5u);
        }
        if (!c->preview) s->notes[4]--;
        return 1;
    }
    if (!(blocks_row(s, row) >> col & 1u)) return 1;    /* ROW: the one that plays */
    for (r = 8u; r-- > 0u;) if (blocks_row(s, r) >> col & 1u) { h = r + 1u; break; }
    hit_at(o, 0, v * (45u + h * 55u / 8u) / 100u);      /* taller columns louder */
    return 1;
}

/* ---- RALLY: notes[0..3] the time to the next return (steps, from this step's start), [4..7] the gap, [8] which side,
 * [9] the returns so far, [10] 0xA5 once set up, [12..15] the rally's dice (each return's from it: the screens can
 * show what comes) ---- */
typedef struct { float next, gap; uint8_t side, count, ok, spare; uint32_t seed; } rally_t;
typedef union { rally_t r; uint8_t b[16]; } rally_u;
static void ra_get(const slot_t *s, rally_t *r) { rally_u u; uint32_t i; for (i = 0; i < 16u; i++) u.b[i] = s->notes[i]; *r = u.r; }
static void ra_put(slot_t *s, const rally_t *r) { rally_u u; uint32_t i; u.r = *r; for (i = 0; i < 16u; i++) s->notes[i] = u.b[i]; }
void rally_state(const slot_t *s, float *next, float *gap, uint32_t *side, uint32_t *count)   /* (the screens) */
{
    rally_t r;
    ra_get(s, &r);
    *next = r.ok == 0xA5u ? r.next : 0.0f; *gap = r.ok == 0xA5u ? r.gap : 1.0f; *side = r.side; *count = r.count;
}
static float ra_snap(float t, uint32_t w, uint32_t snap, float prev)   /* (32NDS, 16THS: on the grid, after the last) */
{
    float g = snap == 1u ? 0.5f : 1.0f, a, q;
    uint32_t k;
    if (!snap) return t;
    a = (float)(w % 4096u) + t;
    k = (uint32_t)(a / g + 0.5f);
    q = (float)k * g - (float)(w % 4096u);
    if (q <= prev) q = prev + g;
    return q;
}
static int rally(ctx_t *c, slot_t *s, rh_out_t *o)
{
    static rally_t pv;
    rally_t r, *p = c->preview ? &pv : &r;
    float serve = (float)KN(c, s, KIND_RH, 0), faster = (float)KN(c, s, KIND_RH, 1) * 0.01f, skill = (float)KN(c, s, KIND_RH, 2) * 0.01f;
    uint32_t w = where(c), snap = (uint32_t)KN(c, s, KIND_RH, 3) % 3u, k, sides = (uint32_t)KN(c, s, KIND_RH, 4);
    uint32_t sv = (uint32_t)KN(c, s, KIND_RH, 5), acc = (uint32_t)KN(c, s, KIND_RH, 6), wild = (uint32_t)KN(c, s, KIND_RH, 7);
    float t;
    if (!c->preview || c->st == 0u) ra_get(s, p);
    if (p->ok != 0xA5u || p->next > 64.0f || p->next < -1.0f) {
        p->ok = 0xA5u; p->next = 0.0f; p->gap = serve; p->side = 0; p->count = 0; p->seed = mix((c->preview ? 0x52414C4Cu + c->t : rnd()) | 1u);   /* (never the main loop's
                                                         * dice: GENERATE's builds are made from those) */
    }
    if (sv && w && w % (16u * sv) == 0u) {              /* SERVE: a fresh one every N bars */
        p->next = 0.0f; p->gap = serve; p->side = 0; p->count = 0; p->seed = mix(p->seed + 0x9E3779B9u);
    }
    t = p->next;
    for (k = 0; k < 8u && t < 1.0f; k++) {
        uint32_t h = mix(p->seed + (uint32_t)p->count * 2654435761u), vel = !p->count ? 115u : p->side ? 80u : 100u;
        float pmiss = (1.0f - skill) * (0.15f + 0.05f * (float)p->count), jit = 0.8f + 0.4f * (float)(h >> 12 & 1023u) * (1.0f / 1023.0f);
        if (wild) jit = 1.0f + (jit - 1.0f) * (1.0f + (float)wild * 0.025f);   /* WILD: the angles wider */
        if (acc && p->count) vel = p->side ? vel - vel * acc / 160u : vel + 27u * acc / 100u;   /* ACCENT: the first side louder */
        if (t >= 0.0f && (!sides || p->side == sides - 1u)) hit_at(o, (uint32_t)(t * 48.0f), vel);   /* SIDES */
        if (p->count < 255u) p->count++;
        p->side ^= 1u;
        p->gap *= 1.0f - faster;
        if ((float)(h % 1000u) < pmiss * 1000.0f || p->gap < 0.25f) {   /* missed: a bar's rest, then a slow serve */
            uint32_t bar = (w + (uint32_t)(t > 0.0f ? t : 0.0f)) / 16u;
            t = (float)((bar + 2u) * 16u - w);
            p->gap = serve; p->side = 0; p->count = 0; p->seed = mix(p->seed + 0x9E3779B9u);
        } else t = ra_snap(t + p->gap * jit, w, snap, t);
    }
    p->next = t - 1.0f;
    if (!c->preview) ra_put(s, p);
    return 1;
}

/* ---- MORSE: a word in Morse code, a dot a unit, a dash 3; a unit between a letter's marks, 3 between letters, 7 after
 * the word (FIT BARS: then to the bar's end). YOURS: the letters on its knobs 5-12 ---- */
const char *const MORSE_WORD[NMORSE] = {
    "SOS", "CQ", "HELLO", "OLDSCHOOL", "RECESS", "TECHNO", "HOUSE", "DUB", "ACID", "AMBIENT", "JUNGLE", "BREAKS", "IDM", "BASS",
    "DRUM", "BEAT", "LOOP", "DANCE", "LOVE", "PEACE", "MUSIC", "NIGHT", "DREAM", "SIGNAL", "RADIO", "ROBOT", "GHOST", "SPACE",
    "STARS", "MAYDAY", "73", "FM1", "YOURS",
};
const char *const MORSE_LETTER[37] = {
    "END", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W",
    "X", "Y", "Z", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
};
static const char *const MCODE[36] = {
    ".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-", ".-..", "--", "-.", "---", ".--.", "--.-", ".-.",
    "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--..", "-----", ".----", "..---", "...--", "....-", ".....", "-....", "--...",
    "---..", "----.",
};
uint32_t morse_word(const struct ctx_s *c, const slot_t *s, char *b)   /* the word it spells, in b (at most 9 letters) */
{
    uint32_t wd = (uint32_t)(c ? KN(c, s, KIND_RH, 0) : slot_live(s, KIND_RH, 0)) % NMORSE, n = 0, i;
    if (wd + 1u < NMORSE) { const char *w = MORSE_WORD[wd]; while (w[n] && n < 9u) { b[n] = w[n]; n++; } }
    else for (i = 0; i < 8u; i++) {
        uint32_t l = (uint32_t)slot_get(s, KIND_RH, 4u + i) % 37u;
        if (!l) break;
        b[n++] = MORSE_LETTER[l][0];
    }
    b[n] = 0;
    return n;
}
static const char *mcode(char ch) { return ch >= 'A' && ch <= 'Z' ? MCODE[ch - 'A'] : ch >= '0' && ch <= '9' ? MCODE[26 + ch - '0'] : ""; }
const char *morse_code(char ch) { return mcode(ch); }
uint32_t morse_mark(const char *w, uint32_t u, uint32_t *period)   /* what starts at unit u: 0 nothing, 1 a dot, 2 a dash */
{
    uint32_t at = 0, i, j, mark = 0;
    for (i = 0; w[i]; i++) {
        const char *m = mcode(w[i]);
        if (i) at += 3u;                                /* (between letters) */
        for (j = 0; m[j]; j++) {
            if (j) at += 1u;
            if (at == u) mark = m[j] == '-' ? 2u : 1u;
            at += m[j] == '-' ? 3u : 1u;
        }
    }
    *period = at + 7u;
    return mark;
}
static int morse(ctx_t *c, slot_t *s, rh_out_t *o)
{
    char w[10];
    uint32_t unit = (uint32_t)KN(c, s, KIND_RH, 1) % 3u, dash = (uint32_t)KN(c, s, KIND_RH, 2), fit = !KN(c, s, KIND_RH, 3);
    uint32_t per, ups2 = unit == 0u ? 4u : unit == 1u ? 2u : 1u, q = where(c), k, u, len16 = unit == 0u ? 8u : unit == 1u ? 16u : 32u;
    if (!morse_word(c, s, w)) return 1;
    morse_mark(w, 0, &per);
    if (fit) per = (per + 8u * ups2 - 1u) / (8u * ups2) * (8u * ups2);   /* (whole bars: 8 x ups2 units a bar) */
    if (ups2 == 1u && q % 2u) return 1;                 /* (1/8: a unit every other step) */
    for (k = 0; k < (ups2 == 4u ? 2u : 1u); k++) {
        uint32_t m, p2;
        u = (ups2 == 4u ? q * 2u + k : ups2 == 2u ? q : q / 2u) % per;
        m = morse_mark(w, u, &p2);
        if (!m) continue;
        hit_at(o, k * 24u, m == 2u && dash ? 127u : 100u);
        if (!k) o->gate = (uint8_t)(m == 2u && !dash ? len16 * 3u - len16 / 4u : len16 - len16 / 5u);
    }
    return 1;
}

/* ---- PLANETS: up to 4 bodies round a sun, a hit as each passes a mark (ONE: the top; TWO: the sides; FOUR: the four).
 * Elliptical (ECCENTRIC), quicker near the sun: the sides' hits bunch and spread. Their times in steps, x 65536 ---- */
static const float PL_RATIO[6][4] = {
    {1.0f, 2.5543f, 4.1521f, 7.8094f},                  /* INNER: Mercury, Venus, Earth, Mars */
    {1.0f, 2.4833f, 7.0828f, 13.892f},                  /* OUTER: Jupiter, Saturn, Uranus, Neptune */
    {1.0f, 2.0074f, 4.0446f, 9.4341f},                  /* JUPITER: Io, Europa, Ganymede, Callisto (1:2:4) */
    {1.0f, 1.4544f, 2.0042f, 2.9055f},                  /* SATURN: Mimas, Enceladus, Tethys, Dione (1:2 twice) */
    {1.0f, 1.6029f, 2.6803f, 4.0371f},                  /* TRAPPIST-1: b, c, d, e */
    {1.0f, 1.5042f, 0.0f, 0.0f},                        /* PLUTO 2:3: Neptune, Pluto */
};
static const uint8_t PL_N[7] = {4, 4, 4, 4, 4, 2, 4}, PL_VEL[7][4] = {
    {70, 95, 100, 80}, {120, 110, 90, 90}, {95, 85, 115, 105}, {70, 80, 95, 100}, {100, 100, 75, 85}, {115, 70, 0, 0}, {110, 95, 85, 75},
};
static const uint16_t M90[19] = {16384, 15341, 14301, 13266, 12240, 11223, 10221, 9235, 8268, 7324, 6406, 5519, 4665, 3851, 3082,
                                 2364, 1705, 1117, 613};   /* the share of an orbit from the nearest point to the side, e 0-0.9 */
uint32_t planets_n(const struct ctx_s *c, const slot_t *s)
{
    uint32_t sys = (uint32_t)(c ? KN(c, s, KIND_RH, 0) : slot_live(s, KIND_RH, 0)) % 7u, n = (uint32_t)(c ? KN(c, s, KIND_RH, 1) : slot_live(s, KIND_RH, 1));
    return n < PL_N[sys] ? n : PL_N[sys];
}
float planets_period(const struct ctx_s *c, const slot_t *s, uint32_t i)   /* body i's orbit, in steps */
{
    uint32_t sys = (uint32_t)(c ? KN(c, s, KIND_RH, 0) : slot_live(s, KIND_RH, 0)) % 7u;
    if (sys == 6u) return (float)(c ? KN(c, s, KIND_RH, 5u + i) : slot_get(s, KIND_RH, 5u + i));   /* CUSTOM: its own */
    return (float)(c ? KN(c, s, KIND_RH, 2) : slot_live(s, KIND_RH, 2)) * PL_RATIO[sys][i & 3u];
}
float planets_side(uint32_t ecc)                        /* the side mark's share of the orbit, by ECCENTRIC (0-90 %) */
{
    uint32_t i = ecc / 5u;
    if (i >= 18u) return (float)M90[18] * (1.0f / 65536.0f);
    return ((float)M90[i] + (float)(M90[i + 1u] - M90[i]) * (float)(ecc % 5u) * 0.2f) * (1.0f / 65536.0f);
}
static int planets(ctx_t *c, slot_t *s, rh_out_t *o)
{
    uint32_t n = planets_n(c, s), sys = (uint32_t)KN(c, s, KIND_RH, 0) % 7u, marks = (uint32_t)KN(c, s, KIND_RH, 4) % 3u, i, m, nm;
    float side = planets_side((uint32_t)KN(c, s, KIND_RH, 3)), f[4];
    uint32_t w = where(c), k;                           /* (now, in 1/65536 steps: w << 16; 32-bit sums only, so no 64-bit or
                                                         * double-precision helpers come with it) */
    nm = marks == 0u ? 1u : marks == 1u ? 2u : 4u;
    if (marks == 0u) f[0] = 0.0f;
    else if (marks == 1u) { f[0] = side; f[1] = 1.0f - side; }
    else { f[0] = 0.0f; f[1] = side; f[2] = 0.5f; f[3] = 1.0f - side; }
    for (i = 0; i < n; i++) {
        float per = planets_period(c, s, i);
        uint32_t P = per >= 32767.0f ? 0x7FFF0000u : (uint32_t)(per * 65536.0f), r;
        if (P < 16384u) P = 16384u;                     /* (a quarter step at the quickest) */
        r = w % P;                                      /* (now's place in the orbit: (w << 16) mod P, a bit at a time) */
        for (k = 0; k < 16u; k++) { r <<= 1; if (r >= P) r -= P; }
        for (m = 0; m < nm; m++) {
            uint32_t F = (uint32_t)((float)P * f[m]), d;   /* the mark's place; d: from now to its next pass */
            if (w < 65536u && w << 16 <= F) d = F - (w << 16);
            else { uint32_t Fm = F >= P ? F - P : F; d = Fm >= r ? Fm - r : Fm + P - r; }
            if (d < 65536u) hit_at(o, (d * 48u) >> 16, (uint32_t)PL_VEL[sys][i] * (m && nm == 4u ? 4u : 5u) / 5u);
        }
    }
    return 1;
}

/* ======== pitch (OLDSCHOOL's pickers): CHANGES, DIGITS, TUNES ======== */
#include "oss_fun.inc"
static const uint8_t MODE_SC[3][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}};

/* ---- CHANGES: change ringing. A row: the bells in the order they strike (0 the treble, the highest); each change
 * swaps neighbours but where places are made (a bit each); 0: all of them ("x"). notes[0..7] the row last worked
 * out, [8..9] its number, [10] METHOD x 16 + BELLS, [11..12] the plain course's rows (the screens: rows on) ---- */
#define PL(a) (1u << ((a) - 1u))
static uint32_t ch_lead(uint32_t meth, uint32_t bells, uint16_t *pl, uint32_t *n, uint32_t *m)   /* a lead's changes */
{
    uint32_t L = 0, k, st = bells;
    *m = bells;
    if (meth == 3u || meth == 4u) { if (st % 2u == 0u) st--; if (st < 5u) st = 5u; if (*m < st) *m = st; }   /* odd: the last, a cover */
    if (meth == 5u) { st = bells >= 8u ? 8u : 6u; if (*m < st) *m = st; }
    *n = st;
    switch (meth) {
    case 1: for (k = 0; k < st; k++) { pl[L++] = st % 2u ? (uint16_t)PL(st) : 0; pl[L++] = (uint16_t)(st % 2u ? PL(1) : PL(1) | PL(st)); } break;
    case 2:                                             /* PLAIN BOB: plain hunt, a 12 (12n) at the lead end */
        for (k = 0; k < st; k++) { pl[L++] = st % 2u ? (uint16_t)PL(st) : 0; pl[L++] = (uint16_t)(st % 2u ? PL(1) : PL(1) | PL(st)); }
        pl[L - 1u] = (uint16_t)(st % 2u ? PL(1) | PL(2) | PL(st) : PL(1) | PL(2));
        break;
    case 3:                                             /* GRANDSIRE: 3.1, then n.1 */
        pl[L++] = PL(3); pl[L++] = PL(1);
        for (k = 1; k < st; k++) { pl[L++] = (uint16_t)PL(st); pl[L++] = PL(1); }
        break;
    case 4: {                                           /* STEDMAN: a quick six, a slow six */
        static const uint8_t SIX[12] = {3, 1, 3, 1, 3, 0, 1, 3, 1, 3, 1, 0};
        for (k = 0; k < 12u; k++) pl[L++] = (uint16_t)(SIX[k] ? PL(SIX[k]) : PL(st));
        break;
    }
    case 5: {                                           /* CAMBRIDGE SURPRISE: minor (6) or major (8), its half lead mirrored, 12 */
        static const uint16_t MIN[12] = {0, PL(3) | PL(6), 0, PL(1) | PL(4), 0, PL(1) | PL(2), 0, PL(3) | PL(6), 0, PL(1) | PL(4), 0, PL(5) | PL(6)};
        static const uint16_t MAJ[16] = {0, PL(3) | PL(8), 0, PL(1) | PL(4), 0, PL(1) | PL(2) | PL(5) | PL(8), 0, PL(3) | PL(6), 0, PL(1) | PL(4),
                                         0, PL(5) | PL(8), 0, PL(1) | PL(6), 0, PL(7) | PL(8)};
        const uint16_t *h = st == 8u ? MAJ : MIN;
        uint32_t hl = st == 8u ? 16u : 12u;
        for (k = 0; k < hl; k++) pl[L++] = h[k];
        for (k = hl - 1u; k-- > 0u;) pl[L++] = h[k];
        pl[L++] = PL(1) | PL(2);
        break;
    }
    default: pl[L++] = 0xFFFFu; break;                  /* ROUNDS: every place made */
    }
    return L;
}
static void ch_apply(uint8_t *row, uint32_t n, uint32_t places)
{
    uint32_t i = 0;
    while (i < n) {
        if (places >> i & 1u || i + 1u >= n) { i++; continue; }
        { uint8_t x = row[i]; row[i] = row[i + 1u]; row[i + 1u] = x; }
        i += 2u;
    }
}
static uint32_t ch_course(const uint16_t *pl, uint32_t L, uint32_t n)   /* rows before rounds come back */
{
    uint8_t row[8];
    uint32_t i, r;
    for (i = 0; i < 8u; i++) row[i] = (uint8_t)i;
    for (r = 1; r < 2000u; r++) {
        ch_apply(row, n, pl[(r - 1u) % L]);
        for (i = 0; i < n && row[i] == i; i++) {}
        if (i == n) return r;
    }
    return 2000u;
}
uint32_t changes_row(const slot_t *s, uint32_t meth, uint32_t bells, uint32_t r, uint8_t *row)   /* row r (bells 0..m-1); m */
{
    uint16_t pl[40];
    uint32_t n, m, L = ch_lead(meth % 6u, bells, pl, &n, &m), course = ch_course(pl, L, n), k, i;
    (void)s;
    for (i = 0; i < 8u; i++) row[i] = (uint8_t)i;
    r %= course;
    for (k = 0; k < r; k++) ch_apply(row, n, pl[k % L]);
    return m;
}
static uint32_t chord_down(uint32_t top, uint32_t k)    /* the chord's notes down from top, the kth (none: the key's) */
{
    int32_t p = (int32_t)top;
    if (!chord_mask) return degree_move(top, -(int32_t)k);
    while (p > 0 && !(chord_mask >> (p % 12) & 1u)) p--;
    while (k-- && p > 0) { p--; while (p > 0 && !(chord_mask >> (p % 12) & 1u)) p--; }
    return (uint32_t)p;
}
static uint32_t changes(ctx_t *c, slot_t *s)
{
    uint32_t meth = (uint32_t)KN(c, s, KIND_PI, 0) % 6u, bells = (uint32_t)KN(c, s, KIND_PI, 1), top = (uint32_t)KN(c, s, KIND_PI, 3);
    uint32_t key = meth * 16u + bells, n, m, r, b, L, cr;
    uint16_t pl[40];
    uint8_t row[8];
    L = ch_lead(meth, bells, pl, &n, &m);
    r = c->h / m;
    if (c->preview) changes_row(s, meth, bells, r, row);
    else {
        if (s->notes[10] != key) {                      /* (a new method: its course worked out again) */
            uint32_t course = ch_course(pl, L, n);
            s->notes[11] = (uint8_t)course; s->notes[12] = (uint8_t)(course >> 8);
            s->notes[10] = (uint8_t)key; s->notes[8] = s->notes[9] = 0xFFu;
        }
        cr = (uint32_t)s->notes[11] | (uint32_t)s->notes[12] << 8;
        r %= cr ? cr : 1u;
        {
            uint32_t was = (uint32_t)s->notes[8] | (uint32_t)s->notes[9] << 8, i;
            if (was == r) { for (i = 0; i < 8u; i++) row[i] = s->notes[i]; }
            else if (was + 1u == r && was < 0xFFFFu) { for (i = 0; i < 8u; i++) row[i] = s->notes[i]; ch_apply(row, n, pl[was % L]); }
            else changes_row(s, meth, bells, r, row);
            for (i = 0; i < 8u; i++) s->notes[i] = row[i];
            s->notes[8] = (uint8_t)r; s->notes[9] = (uint8_t)(r >> 8);
        }
    }
    b = c->h % m;
    if (KN(c, s, KIND_PI, 4)) b = m - 1u - b;           /* BACKWARDS: from its last bell */
    b = b < n ? row[b] : b;                             /* (the covers: last, in order) */
    return KN(c, s, KIND_PI, 2) ? chord_down(top, b) : degree_move(top, -(int32_t)b);
}

/* ---- DIGITS: a number's digits, each a degree of the key up from FROM. PI, E, GOLDEN, ROOT 2, ROOT 3: 500 digits,
 * then round; 1/7, 1/13, 1/17, 1/19, 22/7: their loops (6, 6, 16, 18; 22/7: a 3, then 1/7's) ---- */
uint32_t digits_at(uint32_t num, uint32_t k)
{
    static const uint8_t Q[4] = {7, 13, 17, 19}, PER[4] = {6, 6, 16, 18};
    uint32_t q, r = 1, i;
    if (num < 5u) { uint32_t b = DIGIT[num][(k % 500u) / 2u]; return k % 2u ? b >> 4 : b & 15u; }
    if (num == 9u) { if (!k) return 3u; k--; num = 5u; }
    q = Q[(num - 5u) % 4u];
    k %= PER[(num - 5u) % 4u];
    for (i = 0; i < k; i++) r = r * 10u % q;
    return r * 10u / q;
}
static const uint8_t LOOP_N[8] = {0, 4, 6, 8, 12, 16, 24, 32};
uint32_t digits_index(const struct ctx_s *c, const slot_t *s, uint32_t h)   /* (c 0: as set) the digit hit h plays */
{
    uint32_t start = (uint32_t)(c ? KN(c, s, KIND_PI, 2) : slot_live(s, KIND_PI, 2)) * 10u;
    uint32_t loop = LOOP_N[(uint32_t)(c ? KN(c, s, KIND_PI, 3) : slot_live(s, KIND_PI, 3)) % 8u];
    return start + (loop ? h % loop : h);
}
static uint32_t digits(ctx_t *c, slot_t *s)
{
    int32_t d = (int32_t)digits_at((uint32_t)KN(c, s, KIND_PI, 0) % NDIGITS, digits_index(c, s, c->h));
    if (KN(c, s, KIND_PI, 5)) d = -d;                   /* MIRROR: down from FROM */
    return KN(c, s, KIND_PI, 4) ? chord_move((uint32_t)KN(c, s, KIND_PI, 1), d) : degree_move((uint32_t)KN(c, s, KIND_PI, 1), d);   /* NOTES */
}

/* ---- TUNES: a melody's notes (in its own order, or backwards, upside down, both) on the hits, its degrees in the key
 * (or its own intervals) from FROM's root; VARY bends one now and then ---- */
uint32_t tune_len(uint32_t tn) { tn %= NTUNE; return (uint32_t)(TUNE_AT[tn + 1u] - TUNE_AT[tn]); }
uint32_t tune_dur(uint32_t tn, uint32_t j) { return TUNE[TUNE_AT[tn % NTUNE] + j % tune_len(tn)][1]; }   /* its jth's 16ths, a rest's too */
uint32_t tune_note(uint32_t tn, uint32_t j, int32_t *deg, int32_t *alt)   /* its jth (0: a rest); its 16ths */
{
    const uint8_t *e = TUNE[TUNE_AT[tn % NTUNE] + j % tune_len(tn)];
    if (e[0] == 0xFFu) return 0;
    *deg = (int32_t)(e[0] & 63u) - 32; *alt = (int32_t)(e[0] >> 6) - 1;
    return e[1];
}
static uint32_t tu_tonic(uint32_t from) { return from >= key_now % 12u ? from - (from - key_now % 12u) % 12u : key_now % 12u; }
uint32_t tune_pitch(uint32_t tn, int32_t deg, int32_t alt, uint32_t from, uint32_t own)   /* a degree as a note */
{
    uint32_t tonic = tu_tonic(from);
    int32_t o, d;
    if (!own) return degree_move(tonic, deg);
    o = deg >= 0 ? deg / 7 : -((6 - deg) / 7);
    d = deg - 7 * o;
    return clamp_note((int32_t)tonic + 12 * o + (int32_t)MODE_SC[TUNE_MODE[tn % NTUNE] % 3u][d] + alt);
}
static uint32_t tunes(ctx_t *c, slot_t *s)
{
    uint32_t tn = (uint32_t)KN(c, s, KIND_PI, 0) % NTUNE, n = tune_len(tn), cnt = 0, j, k, want, form = (uint32_t)KN(c, s, KIND_PI, 3) % 4u;
    uint32_t vary = (uint32_t)KN(c, s, KIND_PI, 2), r;
    int32_t deg = 0, alt = 0, d2, a2;
    for (j = 0; j < n; j++) cnt += tune_note(tn, j, &d2, &a2) != 0u;
    if (!cnt) return REST;
    want = c->h % cnt;
    r = c->preview ? mix(c->h * 2654435761u + tn) : rnd();
    if (vary && r % 100u < vary && (r >> 8) % 4u >= 2u) want = (want + ((r >> 8) % 4u == 2u ? 1u : cnt - 1u)) % cnt;   /* a note on, or back */
    if (form & 1u) want = cnt - 1u - want;              /* BACKWARDS */
    for (j = 0, k = 0; j < n; j++) if (tune_note(tn, j, &d2, &a2)) { if (k == want) { deg = d2; alt = a2; break; } k++; }
    if (form >= 2u) { deg = -deg; alt = -alt; }         /* UPSIDE DOWN: round its tonic */
    if (vary && r % 100u < vary && (r >> 8) % 4u < 2u) deg += (r >> 8) % 4u ? ((r >> 12) & 1u ? 7 : -7) : ((r >> 12) & 1u ? 1 : -1);
    return tune_pitch(tn, deg, alt, (uint32_t)KN(c, s, KIND_PI, 1), (uint32_t)KN(c, s, KIND_PI, 4));
}
/* TUNES as steps (SEL + EDIT): its notes on t's own steps, each as long as it is (its FORM, no VARY); its 16ths to the
 * bar's end, 128 at most; then the module is STEPS (the caller), the rhythm too */
int tunes_write(uint32_t t, slot_t *s)
{
    uint32_t tn, n, j, at = 0, form, from, own, st;
    track_t *tr;
    if (!s || s->type != P_TUNES || t >= NTRACK) return 0;
    tn = (uint32_t)slot_get(s, KIND_PI, 0) % NTUNE; n = tune_len(tn); form = (uint32_t)slot_get(s, KIND_PI, 3) % 4u;
    from = (uint32_t)slot_get(s, KIND_PI, 1); own = (uint32_t)slot_get(s, KIND_PI, 4);
    tr = TR(t);
    seq_keep(t);
    for (st = 0; st < MAXSTEP; st++) {
        tr->note[st] = REST; tr->vel[st] = 100u; tr->gate[st] = 8u; tr->flags[st] = 0;
        tr->miss[st] = 0; tr->late[st] = 0; tr->lockc[st] = 0; tr->lockd[st] = 0;
    }
#ifndef RECESS
    if (t < NTRACK) sx_clear(t);                        /* (its conditions, retrigs and locks: gone with the steps) */
#endif
    for (j = 0; j < n && at < MAXSTEP; j++) {
        int32_t deg = 0, alt = 0;
        uint32_t jj = form & 1u ? n - 1u - j : j, d = tune_note(tn, jj, &deg, &alt), len;
        if (!d) { at += TUNE[TUNE_AT[tn] + jj][1]; continue; }   /* (a rest: its time, nothing on it) */
        if (form >= 2u) { deg = -deg; alt = -alt; }
        len = d * 16u - 3u;
        tr->note[at] = (uint8_t)tune_pitch(tn, deg, alt, from, own);
        tr->gate[at] = (uint8_t)(len > 80u ? 80u : len);
        at += d;
    }
    tr->len = (uint8_t)((at + 15u) / 16u * 16u > MAXSTEP ? MAXSTEP : (at + 15u) / 16u * 16u);
    if (!tr->len) tr->len = 16u;
    return 1;
}

uint32_t pi_fun(ctx_t *c, slot_t *s)                    /* REST: not one of these */
{
    switch (s->type) {
    case P_CHANGES: return changes(c, s);
    case P_DIGITS: return digits(c, s);
    case P_TUNES: return tunes(c, s);
    default: return REST;
    }
}
uint32_t pi_fun_base(const slot_t *s)
{
    switch (s->type) {
    case P_CHANGES: return (uint32_t)slot_live(s, KIND_PI, 3);
    case P_DIGITS: case P_TUNES: return (uint32_t)slot_live(s, KIND_PI, 1);
    default: return 60u;
    }
}

/* ======== FX: BUILD, BIRDS, ORNAMENT, TRADE, JACKPOT ======== */
static void ratchet(notes_t *n, uint32_t r)             /* each note r times inside its step (as many as fit) */
{
    notes_t o;
    uint32_t i, j, sp;
    if (r < 2u || !n->n) return;
    while (r > 1u && n->n * r > MAXN) r /= 2u;
    if (r < 2u) return;
    sp = TICKS / r;
    o.n = 0;
    for (i = 0; i < n->n; i++)
        for (j = 0; j < r; j++) {
            note_t nt = n->nt[i];
            nt.at = (uint16_t)(nt.at + j * sp);
            nt.gate = (uint8_t)(nt.gate < sp * 3u / 4u ? nt.gate : sp * 3u / 4u < 2u ? 2u : sp * 3u / 4u);
            if (j) nt.flags &= (uint8_t)~N_SLIDE;
            o.nt[o.n++] = nt;
        }
    *n = o;
}
static void lift(notes_t *n, int32_t semis)
{
    uint32_t i;
    for (i = 0; i < n->n; i++) n->nt[i].pitch = (uint8_t)clamp_note((int32_t)n->nt[i].pitch + semis);
}

/* ---- BUILD: every EVERY bars, its last LENGTH bars a riser: the notes ratchet (1, 2, 4, 8), climb RISE semitones,
 * louder, the filter opening; then GAP quiet, and the drop ---- */
static const uint8_t GAP_ST[4] = {0, 4, 8, 16};
static const uint8_t EV[4] = {4, 8, 16, 32};
uint32_t build_phase(const struct ctx_s *c, const slot_t *s, uint32_t q, uint32_t *in, uint32_t *gap)   /* 0-99 in the build */
{
    uint32_t cyc = 16u * EV[(uint32_t)(c ? KN(c, s, KIND_FX, 0) : slot_live(s, KIND_FX, 0)) % 4u];
    uint32_t len = 16u * (uint32_t)(c ? KN(c, s, KIND_FX, 1) : slot_live(s, KIND_FX, 1)), g = GAP_ST[(uint32_t)(c ? KN(c, s, KIND_FX, 3) : slot_live(s, KIND_FX, 3)) % 4u];
    uint32_t p = q % cyc, bs = len >= cyc ? 0u : cyc - len, gs = cyc - g;
    *in = 0; *gap = 0;
    if (p >= gs) { *gap = 1u; return 99u; }
    if (p < bs || gs <= bs) return 0;
    *in = 1u;
    return (p - bs) * 100u / (gs - bs);
}
static void build(ctx_t *c, slot_t *s, notes_t *n)
{
    uint32_t in, gap, ph = build_phase(c, s, where(c), &in, &gap), i, r, rs = (uint32_t)KN(c, s, KIND_FX, 4), cyc = 16u * EV[(uint32_t)KN(c, s, KIND_FX, 0) % 4u];
    int32_t up;
    if (gap) { n->n = 0; return; }
    if (KN(c, s, KIND_FX, 5) && !in && where(c) >= cyc && where(c) % cyc == 0u)   /* IMPACT: the drop's first step */
        for (i = 0; i < n->n; i++) { n->nt[i].flags |= N_ACCENT; n->nt[i].vel = (uint8_t)(n->nt[i].vel > 100u ? 127u : n->nt[i].vel + 27u); }
    if (!in || !n->n) return;
    r = ph < 25u ? 1u : ph < 50u ? 2u : ph < 75u ? 4u : 8u;
    ratchet(n, rs == 2u ? 1u : rs == 1u && r > 4u ? 4u : r);   /* RATCHETS: to 8, to 4, none */
    up = (int32_t)((uint32_t)KN(c, s, KIND_FX, 2) * ph / 100u);
    lift(n, KN(c, s, KIND_FX, 6) ? -up : up);           /* DOWN */
    for (i = 0; i < n->n; i++) {
        uint32_t v = n->nt[i].vel * (55u + ph * 45u / 100u) / 100u + (ph >= 90u ? 15u : 0u);
        n->nt[i].vel = (uint8_t)(v < 1u ? 1u : v > 127u ? 127u : v);
        n->nt[i].lockc = (uint8_t)(20u + ph * 107u / 100u);   /* (the filter opening) */
    }
}

/* ---- BIRDS: each note (CHANCE of them) a call, HIGH octaves up: quick notes in the key ---- */
static void birds(ctx_t *c, slot_t *s, notes_t *n)
{
    uint32_t call = (uint32_t)KN(c, s, KIND_FX, 0) % 7u, cnt = (uint32_t)KN(c, s, KIND_FX, 1), hi = (uint32_t)KN(c, s, KIND_FX, 2), j, h, sp;
    note_t m;
    notes_t o;
    if (!n->n) return;
    h = c->preview ? mix(c->st * 2654435761u + c->pass) : rnd();
    if (h % 100u >= (uint32_t)KN(c, s, KIND_FX, 3)) return;
    if (call == 6u) call = (h >> 8) % 6u;               /* DAWN: any of them */
    m = n->nt[0];
    m.pitch = (uint8_t)clamp_note((int32_t)m.pitch + 12 * (int32_t)hi);
    m.flags &= (uint8_t)~(N_SLIDE | N_ACCENT);
    o = *n; o.n = 0;
    if (call == 4u) cnt = 2u;                           /* CUCKOO: two, a third apart */
    if (KN(c, s, KIND_FX, 5)) o.nt[o.n++] = n->nt[0];  /* WITH NOTE: it still plays */
    if (cnt + n->n - 1u + o.n > MAXN) cnt = MAXN - n->n + 1u - o.n;
    sp = (call == 4u ? 24u : TICKS / cnt) * (KN(c, s, KIND_FX, 6) ? 2u : 1u);   /* SLOW: over two steps */
    for (j = 0; j < cnt; j++) {
        note_t nt = m;
        int32_t d;
        switch (call) {
        case 0: d = (int32_t)j; break;                  /* CHIRP: up */
        case 1: d = -(int32_t)j; break;                 /* FALL */
        case 2: d = (int32_t)(j % 2u); break;           /* TRILL */
        case 3: d = (int32_t)(mix(h + j * 977u) % 5u) - 2; break;   /* WARBLE */
        case 4: d = j ? 0 : 2; break;                   /* CUCKOO */
        default: d = j < cnt / 2u ? (int32_t)j : -7 - (int32_t)(j - cnt / 2u); break;   /* ANSWER: up, then lower, falling */
        }
        nt.pitch = (uint8_t)degree_move(m.pitch, d);
        nt.at = (uint16_t)(m.at + j * sp);
        nt.gate = (uint8_t)(call == 4u ? 20u : sp * 2u / 3u < 2u ? 2u : sp * 2u / 3u);
        nt.vel = (uint8_t)(1u + (uint32_t)m.vel * (100u - j * 30u / cnt) / 100u * (100u - (uint32_t)KN(c, s, KIND_FX, 4)) / 100u);   /* SOFTER */
        o.nt[o.n++] = nt;
    }
    for (j = 1; j < n->n && o.n < MAXN; j++) o.nt[o.n++] = n->nt[j];
    *n = o;
}

/* ---- ORNAMENT: OLDSCHOOL, on notes at least so long: TRILL, MORDENT, LOWER (mordent), TURN; RECESS, the drummer's:
 * FLAM, DRAG, RUFF, ROLL (on every hit, or the accents) ---- */
static void ornament(ctx_t *c, slot_t *s, notes_t *n)
{
    static const uint8_t SPD[3] = {12, 8, 6};           /* 32NDS, TRIPLETS (of 16ths), 64THS: ticks a note (a step: 48) */
    uint32_t kind = (uint32_t)KN(c, s, KIND_FX, 0) % 5u, h, j, sp = SPD[(uint32_t)KN(c, s, KIND_FX, 2) % 3u];
    note_t m;
    notes_t o;
    if (!n->n) return;
    h = c->preview ? mix(c->st * 2654435761u + 5u) : rnd();
    if (h % 100u >= (uint32_t)KN(c, s, KIND_FX, 3)) return;
    if (kind == 4u) kind = (h >> 8) % 4u;               /* RANDOM */
    m = n->nt[0];
    o.n = 0;
#ifdef RECESS
    if (KN(c, s, KIND_FX, 1) && !(m.flags & N_ACCENT) && m.vel < 100u) return;   /* (ACCENTS only) */
    if (kind < 3u) {                                    /* FLAM, DRAG, RUFF: graces, soft, just before */
        uint32_t g = kind + 1u;
        if (n->n + g > MAXN) return;
        for (j = 0; j < g; j++) {
            note_t gr = m;
            gr.vel = (uint8_t)(m.vel * (35u + 10u * j) / 100u * (100u - (uint32_t)KN(c, s, KIND_FX, 4)) / 100u + 1u); gr.gate = 2u; gr.flags = 0;
            gr.at = (uint16_t)(m.at + j * 2u * (uint32_t)KN(c, s, KIND_FX, 5));   /* QUIETER; WIDE */
            o.nt[o.n++] = gr;
        }
        m.at = (uint16_t)(m.at + 2u * g * (uint32_t)KN(c, s, KIND_FX, 5) + 1u);
        o.nt[o.n++] = m;
    } else {                                            /* ROLL: a buzz across the step, rising to the hit's own */
        uint32_t r = TICKS / sp;
        if (r > MAXN - n->n + 1u) r = MAXN - n->n + 1u;
        for (j = 0; j < r; j++) {
            note_t nt = m;
            nt.at = (uint16_t)(m.at + j * sp); nt.gate = 2u;
            nt.vel = (uint8_t)(1u + m.vel * (40u + 60u * j / r) / 100u);
            if (j) nt.flags &= (uint8_t)~N_ACCENT;
            o.nt[o.n++] = nt;
        }
    }
#else
    static const uint8_t LONG[4] = {0, 40, 88, 180};    /* (ANY, A 16TH, AN 8TH, A BEAT: its gate, 48ths) */
    if (m.gate < LONG[(uint32_t)KN(c, s, KIND_FX, 1) % 4u]) return;
    {
        static const int8_t SEQ[4][4] = {{0, 1, 0, 1}, {0, 1, 0, 0}, {0, -1, 0, 0}, {1, 0, -1, 0}};   /* (the last held) */
        uint32_t cnt = kind == 0u ? m.gate / sp : kind == 3u ? 4u : 3u, end = (uint32_t)m.at + m.gate;
        if (cnt < 2u) return;
        if (cnt > MAXN - n->n + 1u) cnt = MAXN - n->n + 1u;
        for (j = 0; j < cnt; j++) {
            note_t nt = m;
            int32_t d = (kind == 0u ? (int32_t)(j % 2u) : SEQ[kind][j & 3u]) * KN(c, s, KIND_FX, 4);   /* INTERVAL */
            nt.pitch = (uint8_t)degree_move(m.pitch, d);
            if (j && KN(c, s, KIND_FX, 5) && nt.vel) nt.vel = (uint8_t)(1u + (nt.vel - 1u) * (100u - (uint32_t)KN(c, s, KIND_FX, 5)) / 100u);   /* SOFTER */
            nt.at = (uint16_t)(m.at + j * sp);
            nt.gate = (uint8_t)(j + 1u == cnt && kind ? (end > nt.at ? end - nt.at : 2u) : sp * 3u / 4u);
            if (j) nt.flags &= (uint8_t)~(N_SLIDE | N_ACCENT);
            o.nt[o.n++] = nt;
        }
    }
#endif
    for (j = 1; j < n->n && o.n < MAXN; j++) o.nt[o.n++] = n->nt[j];
    *n = o;
}

/* ---- TRADE: every other EVERY bars, WITH's part instead of its own: its NOTES (on its own rhythm), its RHYTHM (with
 * its own notes) or BOTH; KEEP: moved by octaves to its own register ---- */
uint32_t trade_now(const struct ctx_s *c, const slot_t *s, uint32_t q)   /* 1: its turn to take */
{
    static const uint8_t EV[4] = {1, 2, 4, 8};
    return (q / (16u * EV[(uint32_t)(c ? KN(c, s, KIND_FX, 1) : slot_live(s, KIND_FX, 1)) % 4u]) % 2u) ^ (uint32_t)((c ? KN(c, s, KIND_FX, 4) : slot_live(s, KIND_FX, 4)) != 0);   /* FLIP */
}
static uint32_t near_oct(uint32_t p, uint32_t ref)      /* p moved by octaves nearest ref */
{
    int32_t q = (int32_t)p;
    while (q - (int32_t)ref > 6 && q >= 12) q -= 12;
    while ((int32_t)ref - q > 6 && q <= 115) q += 12;
    return (uint32_t)q;
}
static void trade(ctx_t *c, slot_t *s, notes_t *n)
{
    uint32_t x = (uint32_t)KN(c, s, KIND_FX, 0), take = (uint32_t)KN(c, s, KIND_FX, 2) % 3u, keep = !KN(c, s, KIND_FX, 3), p, i;
    uint32_t ref = n->n ? n->nt[0].pitch : c->last <= 127u ? c->last : 60u, own = (uint32_t)KN(c, s, KIND_FX, 5);
    int32_t oc = KN(c, s, KIND_FX, 6) == 1 ? 12 : KN(c, s, KIND_FX, 6) == 2 ? -12 : 0;   /* OCTAVE */
    if (HX(x) == c->t || !trade_now(c, s, where(c))) return;
    if (own && !c->preview && chance(own)) return;      /* OWN: this step its own */
    p = mod_heard(c, x, 0);
    if (take == 0u) {                                   /* NOTES: theirs (the last they played), on its hits */
        int32_t by;
        if (!n->n) return;
        if (p > 127u) p = mod_heard_note(c, x);
        if (keep) p = near_oct(p, ref);
        by = (int32_t)p - (int32_t)n->nt[0].pitch + oc;
        lift(n, by);
        return;
    }
    if (p > 127u) { n->n = 0; return; }                 /* RHYTHM, BOTH: quiet where they are */
    if (!n->n) { note_t nt = {0, 100u, 24u, 0, 0, 0, 0}; nt.pitch = (uint8_t)ref; n->nt[0] = nt; n->n = 1; }
    if (take == 2u) {
        n->n = 1;
        n->nt[0].pitch = (uint8_t)clamp_note((int32_t)(keep ? near_oct(p, ref) : p) + oc);
        n->nt[0].vel = c->preview ? 100u : heard_vel[HX(x) % NHR];
    }
    for (i = 0; i < n->n; i++) if (!n->nt[i].vel) n->nt[i].vel = 100u;
}

/* ---- JACKPOT: every EVERY bars three reels spin (ODDS: how often each stops on something); for those bars: PITCH
 * (CHERRY an octave up, BELL a fifth, BAR an octave down, SEVEN up an octave and a fifth), TIME (DOUBLE, HALF, RATCHET,
 * LATE), FEEL (ACCENT, SWING, A BREAK, SHORT). Three alike: the jackpot, a fill. notes[0..2] the reels, [3] the
 * bars they're for, [4] 0xA5 once spun ---- */
uint32_t jackpot_block(const struct ctx_s *c, const slot_t *s, uint32_t q)
{
    static const uint8_t EV[4] = {1, 2, 4, 8};
    return q / (16u * EV[(uint32_t)(c ? KN(c, s, KIND_FX, 0) : slot_live(s, KIND_FX, 0)) % 4u]);
}
static void jackpot(ctx_t *c, slot_t *s, notes_t *n)
{
    uint32_t q = where(c), blk = jackpot_block(c, s, q), r0, r1, r2, i;
    if (!c->preview && (s->notes[4] != 0xA5u || s->notes[3] != (uint8_t)blk)) {   /* a new spin */
        uint32_t odds = (uint32_t)KN(c, s, KIND_FX, 1);
        uint32_t luck = (uint32_t)KN(c, s, KIND_FX, 3);
        for (i = 0; i < 3u; i++) s->notes[i] = (uint8_t)(chance(odds) ? 1u + rnd() % 4u : 0u);
        for (i = 1; luck && i < 3u; i++) if (chance(luck)) s->notes[i] = s->notes[i - 1u];   /* (LUCK: as the one before) */
        s->notes[3] = (uint8_t)blk; s->notes[4] = 0xA5u;
    }
    if (s->notes[4] != 0xA5u) return;
    r0 = s->notes[0] % 5u; r1 = s->notes[1] % 5u; r2 = s->notes[2] % 5u;
    switch (KN(c, s, KIND_FX, 2)) { case 1: r0 = 0; break; case 2: r1 = 0; break; case 3: r2 = 0; break; default: break; }   /* REELS */
    if (r2 == 3u && KN(c, s, KIND_FX, 4)) r2 = 0;      /* (NO BREAK) */
    if (r0 && r0 == r1 && r1 == r2) {                   /* the jackpot: ratchets, rising, loud (PRIZE: a roll, an octave) */
        uint32_t pz = (uint32_t)KN(c, s, KIND_FX, 5), m = n->n;
        if (!n->n) return;
        if (pz == 2u) for (i = 0; i < m && n->n < MAXN; i++) { note_t nt = n->nt[i]; nt.pitch = (uint8_t)clamp_note((int32_t)nt.pitch + 12); nt.flags |= N_POLY; n->nt[n->n++] = nt; }
        else ratchet(n, pz == 1u ? 8u : 4u);
        if (!pz) lift(n, (int32_t)(q % 16u) / 2);
        for (i = 0; i < n->n; i++) { n->nt[i].flags |= N_ACCENT; n->nt[i].vel = (uint8_t)(n->nt[i].vel > 107u ? 127u : n->nt[i].vel + 20u); }
        return;
    }
    if (r2 == 3u || (r1 == 2u && q % 2u)) { n->n = 0; return; }   /* A BREAK; HALF: every other step */
    if (!n->n) return;
    if (r1 == 1u) {                                     /* DOUBLE */
        uint32_t m = n->n;
        for (i = 0; i < m && n->n < MAXN; i++) { note_t nt = n->nt[i]; nt.at = (uint16_t)(nt.at + 24u); if (nt.gate > 18u) nt.gate = 18u; nt.flags &= (uint8_t)~N_SLIDE; n->nt[n->n++] = nt; }
    } else if (r1 == 3u) ratchet(n, 4u);
    else if (r1 == 4u) for (i = 0; i < n->n; i++) n->nt[i].at = (uint16_t)(n->nt[i].at + 24u);   /* LATE */
    if (r0) lift(n, r0 == 1u ? 12 : r0 == 2u ? 7 : r0 == 3u ? -12 : 19);
    for (i = 0; i < n->n; i++) {
        if (r2 == 1u) { n->nt[i].flags |= N_ACCENT; n->nt[i].vel = (uint8_t)(n->nt[i].vel > 107u ? 127u : n->nt[i].vel + 20u); }
        if (r2 == 2u && q % 2u) n->nt[i].at = (uint16_t)(n->nt[i].at + 12u);   /* SWING */
        if (r2 == 4u) n->nt[i].gate = 6u;                /* SHORT */
    }
}

#ifndef RECESS                                          /* (OLDSCHOOL's own: GAPS, TINTIN, WORN) */
/* ---- GAPS: hits on the steps where the others start no note (they've played this 16th: it listens, so it runs after; of
 * two that listen the later hears the earlier) ---- */
int gaps_counts(const slot_t *s, uint32_t t, uint32_t k)
{
    uint32_t what = (uint32_t)slot_live(s, KIND_RH, 0) % 3u;
    uint32_t dr = tracks[k % NTRACK].snd[S_ENGINE] == E_DRUMS;
    return k != t && k < set.ntracks && !tracks[k % NTRACK].mute && (what == 2u || dr == what);
}
static int gaps(ctx_t *c, slot_t *s, rh_out_t *o)
{
    uint32_t room = (uint32_t)KN(c, s, KIND_RH, 1), wait = (uint32_t)KN(c, s, KIND_RH, 2), most = (uint32_t)KN(c, s, KIND_RH, 3), soft = (uint32_t)KN(c, s, KIND_RH, 5);
    uint32_t who = 0, k, b, quiet = 0, need = wait + (most ? most : soft ? 4u : 0u);
    for (k = 0; k < NTRACK; k++) if (gaps_counts(s, c->t, k)) who |= 1u << k;
    for (b = 0; b <= need; b++) {                       /* (this step, then back: how long it has been quiet) */
        uint32_t busy = 0;
        for (k = 0; who >> k; k++) if (who >> k & 1u) busy += mod_heard(c, k, b) <= 127u;
        if (busy > room) break;
        quiet++;
    }
    if (!quiet || quiet <= wait) return 1;              /* (not now; or not long enough) */
    quiet -= wait + 1u;                                 /* which hit of the gap this is */
    if (most && quiet >= most) return 1;
    if (!c->preview && !chance((uint32_t)KN(c, s, KIND_RH, 4))) return 1;
    o->hit = 1; o->vel = (uint8_t)(1u + 99u * (100u - soft * (quiet > 4u ? 4u : quiet) / 5u) / 100u);
    return 1;
}

/* ---- TINTIN: Part's two voices: the melody, and with each of its notes one of the triad's, never the same one ---- */
static uint32_t triad(uint32_t chord)                   /* its notes: a bit a pitch class */
{
    uint32_t m = key_mask(), r = key_now % 12u, t, f;
    if (chord && chord_mask) return chord_mask;
    t = m >> 4 & 1u ? 4u : m >> 3 & 1u ? 3u : m >> 5 & 1u ? 5u : 2u;   /* (the key's third, the nearest it has) */
    f = m >> 7 & 1u ? 7u : m >> 6 & 1u ? 6u : 8u;
    return 1u << r | 1u << (r + t) % 12u | 1u << (r + f) % 12u;
}
uint32_t tintin_of(const struct ctx_s *c, const slot_t *s, uint32_t p, uint32_t h)
{
    uint32_t pl = (uint32_t)(c ? KN(c, s, KIND_FX, 0) : slot_live(s, KIND_FX, 0)), m = triad((uint32_t)(c ? KN(c, s, KIND_FX, 1) : slot_live(s, KIND_FX, 1)));
    int32_t q = (int32_t)p, dir, left;
    if (pl == 4u) pl = h % 2u ? 2u : 0u;
    dir = pl < 2u ? 1 : -1; left = pl % 2u ? 2 : 1;
    while (left) { q += dir; if (q < 0 || q > 127) return REST; if (m >> (q % 12) & 1u) left--; }
    q += 12 * (c ? KN(c, s, KIND_FX, 4) : slot_live(s, KIND_FX, 4));
    return q < 0 || q > 127 ? REST : (uint32_t)q;
}
static void tintin(ctx_t *c, slot_t *s, notes_t *n)
{
    uint32_t i, m = n->n, on = (uint32_t)KN(c, s, KIND_FX, 5), h;
    if (!m || (on == 2u && c->st % 4u) || (on == 3u && !(c->st % 4u))) return;
    h = c->preview ? c->h : s->notes[0]++;
    for (i = 0; i < m && n->n < MAXN; i++) {
        note_t nt = n->nt[i];
        uint32_t q;
        if (on == 1u && !(nt.flags & N_ACCENT)) continue;
        if ((q = tintin_of(c, s, nt.pitch, h)) > 127u) continue;
        nt.pitch = (uint8_t)q;
        nt.vel = (uint8_t)(1u + nt.vel * (uint32_t)KN(c, s, KIND_FX, 2) / 100u);
        nt.at = (uint16_t)(nt.at + (uint32_t)KN(c, s, KIND_FX, 3));
        nt.flags = (uint8_t)((nt.flags & ~N_SLIDE) | N_POLY);
        n->nt[n->n++] = nt;
    }
}

/* ---- WORN: a loop on a tape that sheds: each pass each step a little darker, quieter, later, at its own pace, till some
 * are holes; NEW TAPE: from the start again. Nothing is kept: the wear is worked out from the pass ---- */
uint32_t worn_at(const struct ctx_s *c, const slot_t *s, uint32_t t, uint32_t st, uint32_t pass)
{
    uint32_t rate = (uint32_t)(c ? KN(c, s, KIND_FX, 0) : slot_live(s, KIND_FX, 0)), tape = (uint32_t)(c ? KN(c, s, KIND_FX, 1) : slot_live(s, KIND_FX, 1));
    uint32_t holes = (uint32_t)(c ? KN(c, s, KIND_FX, 4) : slot_live(s, KIND_FX, 4)), keep = (uint32_t)(c ? KN(c, s, KIND_FX, 6) : slot_live(s, KIND_FX, 6));
    uint32_t h = mk_hash(st, t, 0x57u), w;
    if (tape) pass %= tape;
    if (pass > 1000u) pass = 1000u;
    w = pass * rate * (40u + h % 61u) / 260u;
    if (w > 100u) w = 100u;
    if ((h >> 8) % 100u < holes && w >= 50u + (h >> 16) % 50u && !(keep && (keep == 1u ? st == 0u : st % 4u == 0u))) return 255u;
    return w;
}
static void worn(ctx_t *c, slot_t *s, notes_t *n)
{
    static const uint8_t TONE[E_N] = {[E_ANALOG] = A_CUTOFF, [E_FM] = F_BRIGHT, [E_DRUMS] = D_TONE, [E_SWARM] = A_CUTOFF, [E_RESON] = R_BRIGHT,
        [E_TEXTURE] = TX_TONE, [E_WAVE] = A_CUTOFF, [E_PHASE] = A_CUTOFF, [E_WEST] = WC_FOLD, [E_ORGAN] = OR_TONE};   /* (a chip has none) */
    uint32_t w, i, tone, d = (uint32_t)KN(c, s, KIND_FX, 2), qu = (uint32_t)KN(c, s, KIND_FX, 3), sag = (uint32_t)KN(c, s, KIND_FX, 5);
    if (!n->n || !(w = worn_at(c, s, c->t, c->st, c->pass))) return;
    if (w == 255u) { n->n = 0; return; }
    tone = TONE[c->t < NSEQ ? TR(c->t)->snd[S_ENGINE] % E_N : 0u];
    for (i = 0; i < n->n; i++) {
        note_t *nt = &n->nt[i];
        nt->vel = (uint8_t)(1u + nt->vel * (100u - qu * w / 100u) / 100u);
        nt->at = (uint16_t)(nt->at + sag * w * (mk_hash(c->st, 7u, i) % 25u) / 10000u);
        if (tone && d) {                                /* (from the step's own CUTOFF, or the sound's) */
            uint32_t v = nt->lockc ? nt->lockc - 1u : TR(c->t)->snd[tone];
            nt->lockc = (uint8_t)(1u + v * (100u - d * w * 4u / 500u) / 100u);
        }
    }
}
#endif

void fx_fun(ctx_t *c, slot_t *s, notes_t *n)
{
    switch (s->type) {
    case F_BUILD: build(c, s, n); break;
    case F_BIRDS: birds(c, s, n); break;
    case F_ORNAMENT: ornament(c, s, n); break;
    case F_TRADE: trade(c, s, n); break;
    case F_JACKPOT: jackpot(c, s, n); break;
#ifndef RECESS
    case F_TINTIN: tintin(c, s, n); break;
    case F_WORN: worn(c, s, n); break;
#endif
    default: break;
    }
}

int rh_fun(ctx_t *c, slot_t *s, rh_out_t *o)            /* 0: not one of these */
{
    switch (s->type) {
    case R_SNAKE: return snake(c, s, o);
    case R_BLOCKS: return blocks(c, s, o);
    case R_RALLY: return rally(c, s, o);
    case R_MORSE: return morse(c, s, o);
    case R_PLANETS: return planets(c, s, o);
#ifndef RECESS
    case R_GAPS: return gaps(c, s, o);
#endif
    default: return 0;
    }
}
