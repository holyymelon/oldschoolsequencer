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
    return cell == s->notes[3] ? 3u : 0u;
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
        if (!snake_at(s, q) || snake_at(s, q) == 3u) { s->notes[3] = (uint8_t)q; return; }
    }
    s->notes[3] = SN_NONE;                              /* (the board full: it has won) */
}
static void sn_new(slot_t *s, uint32_t cells, uint32_t (*dice)(void))   /* 3 long, heading right, a row of its own */
{
    uint32_t w = sn_w(cells), i;
    for (i = 0; i < 16u; i++) s->bits[i] = 0xFFu;       /* (heading right: each segment's way to the next, left) */
    s->notes[5] = (uint8_t)cells; s->notes[6] = 0xA5u;
    s->notes[0] = (uint8_t)((dice() % (cells / w)) * w + 2u);
    s->notes[1] = 3u; s->notes[2] = 1u; s->notes[4] = 0;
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
        if ((at == 1u || at == 2u) && !(q == tail && q != s->notes[3])) continue;
        if (sn_dist(q, s->notes[3], cells, wrap) < bestd) { bestd = sn_dist(q, s->notes[3], cells, wrap); best = d; }
    }
    if (best > 3u) best = hd;                           /* (nowhere safe: on it goes) */
    nx = sn_step(head, best, cells, wrap);
    if (nx != SN_NONE && nx != s->notes[3]) {           /* not eating: the tail moves away first */
        uint32_t at = snake_at(s, nx);
        if ((at == 1u || at == 2u) && nx != tail) nx = SN_NONE;
    }
    if (nx == SN_NONE) { s->notes[4] = 1u; return; }    /* bitten, or the wall: it lies there a move, then again */
    sn_push(s, (best + 2u) % 4u);
    s->notes[0] = (uint8_t)nx; s->notes[2] = (uint8_t)best;
    if (nx == s->notes[3]) {
        if (s->notes[1] < cells) s->notes[1]++;
        sn_food(s, rnd);
        if (s->notes[3] == SN_NONE) s->notes[4] = 1u;   /* (the whole board: won, and again) */
    }
}
static int snake(ctx_t *c, slot_t *s, rh_out_t *o)
{
    static const uint8_t PER[4] = {16, 8, 4, 2};
    uint32_t cells = snake_cells(c->len), v = (uint32_t)KN(c, s, KIND_RH, 3), at;
    if (!c->preview) {
        if (s->notes[6] != 0xA5u || s->notes[5] != cells) sn_new(s, cells, rnd);
        else if (where(c) % PER[(uint32_t)KN(c, s, KIND_RH, 0) % 4u] == 0u && where(c)) sn_move(c, s);
    }
    at = snake_at(s, c->st % cells);
    if (!at) return 1;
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
    uint32_t v = (uint32_t)KN(c, s, KIND_RH, 3), col = c->st % 16u, r, h = 0;
    if (!c->preview) {
        if (s->notes[6] != 0xA5u) { for (r = 0; r < 16u; r++) s->bits[r] = 0; s->notes[4] = 0; s->notes[6] = 0xA5u; bl_spawn(c, s); }
        else if (where(c) % PER[(uint32_t)KN(c, s, KIND_RH, 0) % 4u] == 0u && where(c)) bl_fall(c, s);
    }
    if (s->notes[4]) {                                  /* a line cleared: a bar of 16ths, rising (four lines: 32nds) */
        uint32_t k = 16u - s->notes[4], vv = v * (60u + k * 40u / 16u) / 100u;
        hit_at(o, 0, vv);
        if (s->notes[5] >= 4u) hit_at(o, 24, vv * 4u / 5u);
        if (!c->preview) s->notes[4]--;
        return 1;
    }
    if (!(blocks_row(s, 0) >> col & 1u)) return 1;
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
    uint32_t w = where(c), snap = (uint32_t)KN(c, s, KIND_RH, 3) % 3u, k;
    float t;
    if (!c->preview || c->st == 0u) ra_get(s, p);
    if (p->ok != 0xA5u || p->next > 64.0f || p->next < -1.0f) {
        p->ok = 0xA5u; p->next = 0.0f; p->gap = serve; p->side = 0; p->count = 0; p->seed = mix(urnd() | 1u);
    }
    t = p->next;
    for (k = 0; k < 8u && t < 1.0f; k++) {
        uint32_t h = mix(p->seed + (uint32_t)p->count * 2654435761u), vel = !p->count ? 115u : p->side ? 80u : 100u;
        float pmiss = (1.0f - skill) * (0.15f + 0.05f * (float)p->count), jit = 0.8f + 0.4f * (float)(h >> 12 & 1023u) * (1.0f / 1023.0f);
        if (t >= 0.0f) hit_at(o, (uint32_t)(t * 48.0f), vel);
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
    uint64_t W = (uint64_t)where(c) << 16;
    nm = marks == 0u ? 1u : marks == 1u ? 2u : 4u;
    if (marks == 0u) f[0] = 0.0f;
    else if (marks == 1u) { f[0] = side; f[1] = 1.0f - side; }
    else { f[0] = 0.0f; f[1] = side; f[2] = 0.5f; f[3] = 1.0f - side; }
    for (i = 0; i < n; i++) {
        float per = planets_period(c, s, i);
        uint64_t P = (uint64_t)(per * 65536.0f);
        if (P < 16384u) P = 16384u;                     /* (a quarter step at the quickest) */
        for (m = 0; m < nm; m++) {
            uint64_t F = (uint64_t)((float)P * f[m]), t;
            t = W <= F ? F : ((W - F + P - 1u) / P) * P + F;
            if (t < W + 65536u) hit_at(o, (uint32_t)(((t - W) * 48u) >> 16), (uint32_t)PL_VEL[sys][i] * (m && nm == 4u ? 4u : 5u) / 5u);
        }
    }
    return 1;
}

int rh_fun(ctx_t *c, slot_t *s, rh_out_t *o)            /* 0: not one of these */
{
    switch (s->type) {
    case R_SNAKE: return snake(c, s, o);
    case R_BLOCKS: return blocks(c, s, o);
    case R_RALLY: return rally(c, s, o);
    case R_MORSE: return morse(c, s, o);
    case R_PLANETS: return planets(c, s, o);
    default: return 0;
    }
}
