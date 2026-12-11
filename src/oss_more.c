/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's modules, continued: the ones that grow, learn and wander.
 *   rhythm   LIFE (Conway's game on a 16 x 8 grid), CELLS (a one-line automaton, Wolfram's rules), ANT (Langton's
 *            ant), MAPS (a drum map: 9 patterns of OLDSCHOOL's own, between them by X and Y), BYTES (bytebeat
 *            formulas), TOMBOLA (balls bouncing), EVOLVE (a pattern evolving toward a target), SHADOW (what you
 *            played on the keys, a while ago)
 *   pitch    MARKOV (learns from the notes you wrote), SHADOW, ENDLESS (Per Norgard's infinity series), GROW (an
 *            L-system), CHAOS (the Lorenz attractor), BYTES, EVOLVE
 *   FX       XY (the steps as a grid, played down its columns, as a snake, by diagonals or a spiral)
 * Each keeps its state in its slot (bits[], notes[]); everything runs in the audio interrupt but the preview. */
#include "oss_eng.h"

#define KN(c, s, kind, i) knob_of(c, s, kind, i)

/* ---- SHADOW: the keys you played, the last 256 16ths (the main loop writes) ---- */
#define NSHADOW 256u
static struct { uint32_t tick; uint8_t note; } shadow[NSHADOW];
static uint8_t shadow_last = 60;

void shadow_add(uint32_t note)
{
    uint32_t i = eng_tick % NSHADOW;
    if (!running || note > 127u) return;
    shadow[i].note = (uint8_t)note;
    shadow[i].tick = eng_tick + 1u;                     /* (+1: 0 is never) */
    shadow_last = (uint8_t)note;
}

static uint32_t shadow_at(const ctx_t *c, uint32_t cyc, uint32_t hold, int32_t off)   /* a key played cyc, 2 cyc... ago (off: 16ths
                                                         * on from then) */
{
    uint32_t k;
    if (c->preview) return REST;
    for (k = 1; k <= hold && k * cyc < NSHADOW; k++) {
        uint32_t then = eng_tick + (uint32_t)off - k * cyc, i = then % NSHADOW;
        if (eng_tick + (uint32_t)off >= k * cyc && then < eng_tick && shadow[i].tick == then + 1u) return shadow[i].note;
    }
    return REST;
}

/* ---- grids (LIFE, ANT): 8 rows of 16 in bits[] ---- */
static int cell(const slot_t *s, uint32_t r, uint32_t col) { return bit(s, (r % 8u) * 16u + col % 16u); }

static uint32_t life_near(const slot_t *s, uint32_t r, uint32_t col, int walled)   /* its live neighbours */
{
    uint32_t n = 0;
    int dr, dc;
    for (dr = -1; dr <= 1; dr++)
        for (dc = -1; dc <= 1; dc++) {
            int32_t y = (int32_t)r + dr, x = (int32_t)col + dc;
            if (!dr && !dc) continue;
            if (walled && (y < 0 || y > 7 || x < 0 || x > 15)) continue;
            n += (uint32_t)cell(s, (uint32_t)(y + 8) % 8u, (uint32_t)(x + 16) % 16u);
        }
    return n;
}

static void life_step(ctx_t *c, slot_t *s)
{
    static const uint16_t BIRTH[4] = {1u << 3, 1u << 3 | 1u << 6, 1u << 2, 1u << 3 | 1u << 6 | 1u << 7 | 1u << 8};
    static const uint16_t STAY[4] = {1u << 2 | 1u << 3, 1u << 2 | 1u << 3, 0, 1u << 3 | 1u << 4 | 1u << 6 | 1u << 7 | 1u << 8};
    uint8_t nb[16];
    uint32_t r, col, rule = (uint32_t)KN(c, s, KIND_RH, 0) % 4u, pop = 0, same = 1;
    for (r = 0; r < 16u; r++) nb[r] = 0;
    for (r = 0; r < 8u; r++)
        for (col = 0; col < 16u; col++) {
            uint32_t n = life_near(s, r, col, KN(c, s, KIND_RH, 5) != 0), i = r * 16u + col;   /* (WRAP: or walled) */
            if (cell(s, r, col) ? (STAY[rule] >> n) & 1u : (BIRTH[rule] >> n) & 1u) { nb[i >> 3] |= (uint8_t)(1u << (i & 7u)); pop++; }
        }
    for (r = 0; r < 16u; r++) { same &= s->bits[r] == nb[r]; s->bits[r] = nb[r]; }
    if (!pop || same)                                   /* it died out, or stopped: seeded again */
        for (r = 0; r < 128u; r++) put_bit(s, r, chance((uint32_t)KN(c, s, KIND_RH, 2)));
}

static void cells_seed(ctx_t *c, slot_t *s)
{
    uint32_t i;
    if (KN(c, s, KIND_RH, 1)) for (i = 0; i < c->len; i++) put_bit(s, i, chance(30));
    else put_bit(s, c->len / 2u, 1);
}

static void cells_step(ctx_t *c, slot_t *s)
{
    uint8_t nb[16];
    uint32_t i, len = c->len, rule = (uint32_t)KN(c, s, KIND_RH, 0), pop = 0;
    for (i = 0; i < 16u; i++) nb[i] = 0;
    for (i = 0; i < len; i++) {
        uint32_t l = (uint32_t)bit(s, (i + len - 1u) % len), m = (uint32_t)bit(s, i), r = (uint32_t)bit(s, (i + 1u) % len);
        if ((rule >> (l << 2 | m << 1 | r)) & 1u) { nb[i >> 3] |= (uint8_t)(1u << (i & 7u)); pop++; }
    }
    for (i = 0; i < 16u; i++) s->bits[i] = nb[i];
    if (!pop) cells_seed(c, s);                         /* all gone: one cell again, or a random line */
}

/* ---- MAPS: kick, snare, hat at 9 places, main hits and ghosts (bit i: step i) ---- */
static const uint16_t MAP[9][6] = {
    {0x1111, 0x0000, 0x1010, 0x0000, 0x4444, 0x5555},
    {0x0441, 0x8400, 0x1010, 0x0080, 0x5555, 0xFFFF},
    {0x2449, 0x0100, 0x1090, 0x4404, 0xDDDD, 0xFFFF},
    {0x0101, 0x1010, 0x1010, 0x0000, 0x1111, 0x4444},
    {0x0141, 0x0808, 0x9010, 0x0404, 0x4444, 0x5555},
    {0x2509, 0x4040, 0x1290, 0xA424, 0xB5B5, 0xFFFF},
    {0x0401, 0x0040, 0x0100, 0x0010, 0x5145, 0x1010},
    {0x2409, 0x2020, 0x1210, 0x4414, 0x9249, 0x2492},
    {0x4D4B, 0x2824, 0xD498, 0x4925, 0x7777, 0xFFFF},
};

static uint32_t map_level(uint32_t node, uint32_t inst, uint32_t st)
{
    uint32_t m = MAP[node][inst * 2u], g = MAP[node][inst * 2u + 1u];
    return (m >> (st % 16u)) & 1u ? 255u : (g >> (st % 16u)) & 1u ? 110u : 0u;
}

/* ---- BYTES: eight bytebeat formulas ---- */
static uint32_t bytebeat(uint32_t f, uint32_t t, uint32_t a, uint32_t b)
{
    switch (f % 8u) {
    case 0: return t & (t >> a);
    case 1: return t * (t >> a);
    case 2: return t * ((t >> a) | (t >> b));
    case 3: return (t * a) & (t >> b);
    case 4: return (t >> a) * (t >> b) + t;
    case 5: return t * (b & (t >> a));
    case 6: return (t * a) ^ (t >> b);
    default: return (t | (t >> a)) * b;
    }
}

uint32_t maps_level(const slot_t *s, uint32_t inst, uint32_t st)   /* (as set: X, Y) */
{
    uint32_t X = (uint32_t)slot_get(s, KIND_RH, 0) * 2u, Y = (uint32_t)slot_get(s, KIND_RH, 1) * 2u;
    uint32_t x0 = X / 100u > 1u ? 1u : X / 100u, y0 = Y / 100u > 1u ? 1u : Y / 100u, fx = X - x0 * 100u, fy = Y - y0 * 100u;
    inst %= 3u;
    return ((map_level(y0 * 3u + x0, inst, st) * (100u - fx) + map_level(y0 * 3u + x0 + 1u, inst, st) * fx) * (100u - fy)
          + (map_level((y0 + 1u) * 3u + x0, inst, st) * (100u - fx) + map_level((y0 + 1u) * 3u + x0 + 1u, inst, st) * fx) * fy) / 10000u;
}
uint32_t bytes_value(const slot_t *s, uint32_t t)
{
    return bytebeat((uint32_t)slot_get(s, KIND_RH, 0), t, (uint32_t)slot_get(s, KIND_RH, 1), (uint32_t)slot_get(s, KIND_RH, 2)) & 255u;
}

/* ---- EVOLVE: how good a pattern (or a line) is, for its TARGET ---- */
static int32_t fit_rhythm(const ctx_t *c, const uint8_t *bits, uint32_t target)
{
    uint32_t i, len = c->len, n = 0;
    int32_t f = 0;
    for (i = 0; i < len; i++) {
        uint32_t on = (bits[i >> 3] >> (i & 7u)) & 1u;
        n += on;
        switch (target) {
        case 0: f -= (int32_t)(on != (c->tr->note[i] <= 127u)); break;                      /* THE STEPS */
        case 1: if (on) f += i % 4u == 2u ? 2 : i % 2u ? 1 : i % 4u == 0u ? -2 : 0; break;   /* SYNCOPATED */
        case 2: if (on) f += i % 4u == 0u ? 2 : i % 2u ? -1 : 0; break;                       /* STEADY */
        default: break;
        }
    }
    if (target == 3u) f = -(int32_t)(n > len / 4u ? n - len / 4u : len / 4u - n) * 2 + (int32_t)(n > 0u);   /* SPARSE */
    if (target == 4u) f = (int32_t)n - (int32_t)(n == len) * 4;                         /* BUSY (not all) */
    return f;
}

static uint32_t written_at(const track_t *tr, uint32_t st, uint32_t len)
{
    uint32_t i;
    for (i = 0; i < len; i++) { uint32_t j = (st + len - i) % len; if (tr->note[j] <= 127u) return tr->note[j]; }
    return 60u;
}

static int32_t fit_line(const ctx_t *c, const uint8_t *nt, uint32_t target)
{
    uint32_t i, len = c->len;
    int32_t f = 0;
    for (i = 0; i < len; i++) {
        int32_t d = i + 1u < len ? (int32_t)nt[i + 1u] - (int32_t)nt[i] : 0;
        switch (target) {
        case 0: { int32_t e = (int32_t)nt[i] - (int32_t)written_at(c->tr, i, len); f -= e < 0 ? -e : e; break; }   /* THE NOTES */
        case 1: f += d > 0 ? 1 : d < 0 ? -1 : 0; break;                                    /* RISING */
        case 2: f += d < 0 ? 1 : d > 0 ? -1 : 0; break;                                    /* FALLING */
        case 3: f += (i < len / 2u ? 1 : -1) * (d > 0 ? 1 : d < 0 ? -1 : 0); break;        /* ARCH */
        default: f -= d < 0 ? -d : d; break;                                               /* CALM */
        }
    }
    return f;
}

/* ---- GROW: an L-system, its symbols moves in the key ---- */
static uint32_t grow_gens(const ctx_t *c, const slot_t *s)   /* GROWTH, or (REGROW) a generation more every N passes */
{
    uint32_t g = (uint32_t)KN(c, s, KIND_PI, 1), rg = (uint32_t)KN(c, s, KIND_PI, 4);
    return rg ? 1u + (c->pass / rg) % g : g;
}
static void grow_make(ctx_t *c, slot_t *s)
{
    static const char *const RULE[4][4] = {{"AB", "A", "C", "D"}, {"AB", "BA", "C", "D"}, {"ABA", "BBB", "C", "D"}, {"AC", "A", "DB", "C"}};
    static uint8_t a[MAXSTEP], b[MAXSTEP];
    uint32_t rs = (uint32_t)KN(c, s, KIND_PI, 0) % 4u, gens = grow_gens(c, s), iv = (uint32_t)KN(c, s, KIND_PI, 2), mir = KN(c, s, KIND_PI, 7) != 0;
    uint32_t base = (uint32_t)KN(c, s, KIND_PI, 3), n = 1, g, i, k;
    int32_t deg = 0;
    a[0] = 0;
    for (g = 0; g < gens; g++) {
        uint32_t m = 0;
        for (i = 0; i < n && m < MAXSTEP; i++) {
            const char *r = RULE[rs][a[i] & 3u];
            for (k = 0; r[k] && m < MAXSTEP; k++) b[m++] = (uint8_t)(r[k] - 'A');
        }
        for (i = 0; i < m; i++) a[i] = b[i];
        n = m;
    }
    for (i = 0; i < n; i++) {                           /* A up, B down a note, C again, D down; inside 2 octaves */
        deg += a[i] == 0u ? (int32_t)iv : a[i] == 1u ? -1 : a[i] == 3u ? -(int32_t)iv : 0;
        if (deg > 14) deg = 28 - deg;
        if (deg < -14) deg = -28 - deg;
        s->notes[i] = (uint8_t)degree_move(base, mir ? -deg : deg);   /* (MIRROR: upside down) */
    }
    s->bits[0] = (uint8_t)n;
    s->bits[1] = (uint8_t)rs; s->bits[2] = (uint8_t)gens; s->bits[3] = (uint8_t)iv; s->bits[4] = (uint8_t)base; s->bits[5] = key_now;
    s->bits[6] = (uint8_t)mir;
}

/* ---- CHAOS: the Lorenz attractor, its x, y, z in notes[0..11] ---- */
typedef union { float f[3]; uint8_t b[12]; } xyz_t;
static void xyz_get(const slot_t *s, xyz_t *v) { uint32_t i; for (i = 0; i < 12u; i++) v->b[i] = s->notes[i]; }
static void xyz_put(slot_t *s, const xyz_t *v) { uint32_t i; for (i = 0; i < 12u; i++) s->notes[i] = v->b[i]; }

/* ---- the modules ---- */
int rh_more(ctx_t *c, slot_t *s, rh_out_t *o)           /* 0: not one of these */
{
    uint32_t st = c->st;
    switch (s->type) {
    case R_LIFE: {                                      /* ROWS: so many heard from ROW; VELOCITY: louder where crowded */
        uint32_t r0 = (uint32_t)KN(c, s, KIND_RH, 1) - 1u, k, n = 0;
        for (k = 0; k < (uint32_t)KN(c, s, KIND_RH, 4); k++) if (cell(s, r0 + k, st)) { o->hit = 1; r0 += k; break; }
        if (o->hit && KN(c, s, KIND_RH, 6)) { n = life_near(s, r0 % 8u, st % 16u, KN(c, s, KIND_RH, 5) != 0); o->vel = (uint8_t)(60u + n * 8u); }
        return 1;
    }
    case R_CELLS:                                       /* INVERT: the dead ones; MIRROR: from the right */
        o->hit = (uint8_t)(bit(s, KN(c, s, KIND_RH, 5) ? c->len - 1u - st % c->len : st % c->len) ^ (KN(c, s, KIND_RH, 4) != 0));
        return 1;
    case R_ANT: {                                       /* ANTS: 1-3 (notes[3a..3a+2]); PLAYS ON; ROW; RULE: a turmite */
        static const char *const TURN[4] = {"RL", "LLR", "RLR", "LRRL"};   /* (each colour's turn: LANGTON's white right) */
        const char *tn = TURN[(uint32_t)KN(c, s, KIND_RH, 5) % 4u];
        uint32_t k, a, on = 0, nc = 0, ants = (uint32_t)KN(c, s, KIND_RH, 2), pl = (uint32_t)KN(c, s, KIND_RH, 3), row = (uint32_t)KN(c, s, KIND_RH, 4);
        while (tn[nc]) nc++;
        if (c->preview) { o->hit = (uint8_t)cell(s, row ? row - 1u : s->notes[1] % 8u, st); return 1; }
        for (a = 0; a < ants && a < 3u; a++) {
            uint32_t x, y, d;
            if (a && s->notes[3u * a] == REST) { s->notes[3u * a] = (uint8_t)(8u * a - 4u); s->notes[3u * a + 1u] = (uint8_t)(4u * a - 2u); s->notes[3u * a + 2u] = (uint8_t)a; }
            x = s->notes[3u * a] % 16u; y = s->notes[3u * a + 1u] % 8u; d = s->notes[3u * a + 2u] % 4u;
            for (k = 0; k < (uint32_t)KN(c, s, KIND_RH, 0); k++) {
                uint32_t i = y * 16u + x, col = (uint32_t)bit(s, i) | (nc > 2u ? ((~(uint32_t)s->notes[16u + (i >> 3)] >> (i & 7u)) & 1u) << 1 : 0u), nx = (col + 1u) % nc;
                int hit = pl == 2u || (pl == 1u ? nx == 0u : col == 0u);
                d = tn[col % nc] == 'L' ? (d + 3u) % 4u : (d + 1u) % 4u;   /* (then the cell its next colour) */
                if ((nx ^ col) & 1u) flip(s, i);
                if (nc > 2u) s->notes[16u + (i >> 3)] = (uint8_t)((s->notes[16u + (i >> 3)] | 1u << (i & 7u)) & ~(((nx >> 1) & 1u) << (i & 7u)));   /* (its colour's second bit, kept inverted: REST, all 1s, is none) */
                if (hit && (!row || y == row - 1u)) on = 1;
                x = d == 0u ? x : d == 1u ? (x + 1u) % 16u : d == 2u ? x : (x + 15u) % 16u;
                y = d == 0u ? (y + 7u) % 8u : d == 2u ? (y + 1u) % 8u : y;
            }
            s->notes[3u * a] = (uint8_t)x; s->notes[3u * a + 1u] = (uint8_t)y; s->notes[3u * a + 2u] = (uint8_t)d;
        }
        o->hit = (uint8_t)on;
        return 1;
    }
    case R_MAPS: {                                      /* ALL: kick, else snare, else hat; each its kit note. CHAOS; WALK
                                                         * (notes[0], [1]: 64 + X's, Y's wander); SWING; ACCENTS */
        static const uint8_t KIT_NOTE[3] = {48, 50, 54};
        int32_t wx = s->notes[0] == REST ? 0 : (int32_t)s->notes[0] - 64, wy = s->notes[1] == REST ? 0 : (int32_t)s->notes[1] - 64;
        int32_t xx = KN(c, s, KIND_RH, 0) + wx, yy = KN(c, s, KIND_RH, 1) + wy;
        uint32_t X = (uint32_t)(xx < 0 ? 0 : xx > 100 ? 100 : xx) * 2u, Y = (uint32_t)(yy < 0 ? 0 : yy > 100 ? 100 : yy) * 2u, sel = (uint32_t)KN(c, s, KIND_RH, 2) % 4u;
        uint32_t x0 = X / 100u > 1u ? 1u : X / 100u, y0 = Y / 100u > 1u ? 1u : Y / 100u, fx = X - x0 * 100u, fy = Y - y0 * 100u, lv, inst;
        uint32_t ch = c->preview ? 0u : (uint32_t)KN(c, s, KIND_RH, 4) * 128u / 100u, acc = (uint32_t)KN(c, s, KIND_RH, 7);
        for (inst = sel == 3u ? 0u : sel; inst < 3u; inst++) {
            lv = (map_level(y0 * 3u + x0, inst, st) * (100u - fx) + map_level(y0 * 3u + x0 + 1u, inst, st) * fx) * (100u - fy)
               + (map_level((y0 + 1u) * 3u + x0, inst, st) * (100u - fx) + map_level((y0 + 1u) * 3u + x0 + 1u, inst, st) * fx) * fy;
            lv /= 10000u;
            if (ch) { int32_t q = (int32_t)lv + (int32_t)(rnd() % (2u * ch + 1u)) - (int32_t)ch; lv = q < 0 ? 0u : q > 255 ? 255u : (uint32_t)q; }
            o->hit = (uint8_t)(lv > 0u && lv * 100u >= (100u - (uint32_t)KN(c, s, KIND_RH, 3)) * 255u);
            o->vel = (uint8_t)(50u + lv * 77u / 255u);
            if (acc && lv >= 192u) o->vel = (uint8_t)(o->vel + acc * 40u / 100u > 127u ? 127u : o->vel + acc * 40u / 100u);
            if (sel != 3u) break;
            if (o->hit) { o->note = KIT_NOTE[inst]; break; }
        }
        if (st % 2u) o->late = (uint8_t)((uint32_t)KN(c, s, KIND_RH, 6) * 12u / 100u);   /* SWING: the off 16ths */
        return 1;
    }
    case R_BYTES: {                                     /* SPEED; OFFSET; LOOP: every N bars from the start; VELOCITY */
        uint32_t t = c->pass * c->len + c->pos, sp = (uint32_t)KN(c, s, KIND_RH, 4), lp = (uint32_t)KN(c, s, KIND_RH, 6), vd = (uint32_t)KN(c, s, KIND_RH, 7), v;
        if (lp) t %= 16u * lp;
        t = (sp == 1u ? t / 2u : sp == 2u ? t * 2u : sp == 3u ? t * 4u : t) + (uint32_t)KN(c, s, KIND_RH, 5);
        v = bytebeat((uint32_t)KN(c, s, KIND_RH, 0), t, (uint32_t)KN(c, s, KIND_RH, 1), (uint32_t)KN(c, s, KIND_RH, 2)) & 255u;
        o->hit = (uint8_t)(v * 100u < (uint32_t)KN(c, s, KIND_RH, 3) * 256u);
        o->vel = (uint8_t)(60u + v / 4u);
        if (vd) o->vel = (uint8_t)((int32_t)o->vel + ((int32_t)(20u + v * 107u / 255u) - (int32_t)o->vel) * (int32_t)vd / 100);
        return 1;
    }
    case R_TOMBOLA: {                                   /* balls: positions notes[0..3], speeds notes[4..7], ways bits[0] */
        static uint8_t pp[4], pb;
        uint8_t *pos = c->preview ? pp : s->notes, *way = c->preview ? &pb : &s->bits[0];
        uint32_t k, nb = (uint32_t)KN(c, s, KIND_RH, 0), sp = (uint32_t)KN(c, s, KIND_RH, 1), on = 0, walls = (uint32_t)KN(c, s, KIND_RH, 3);
        uint32_t fr = (uint32_t)KN(c, s, KIND_RH, 6), vmax = 0;
        if (c->preview && st == 0u) { for (k = 0; k < 4u; k++) pp[k] = s->notes[k]; pb = s->bits[0]; }
        for (k = 0; k < nb; k++) {                      /* (WALLS: a bounce heard on both, or one; FRICTION: slower on) */
            int32_t p = pos[k], v = (int32_t)(sp * (s->notes[4u + k] | 1u) / 64u + 1u);
            if (fr && c->len > 1u) { v = v * (int32_t)(100u - fr * st / (c->len - 1u)) / 100; if (v < 1) v = 1; }
            if ((*way >> k) & 1u) { p -= v; if (p < 0) { p = -p; *way ^= (uint8_t)(1u << k); if (walls != 2u) { on = 1; if ((uint32_t)v > vmax) vmax = (uint32_t)v; } } }
            else { p += v; if (p > 255) { p = 510 - p; *way ^= (uint8_t)(1u << k); if (walls != 1u) { on = 1; if ((uint32_t)v > vmax) vmax = (uint32_t)v; } } }
            pos[k] = (uint8_t)(p < 0 ? 0 : p > 255 ? 255 : p);
        }
        o->hit = (uint8_t)on;
        if (on && KN(c, s, KIND_RH, 5)) o->vel = (uint8_t)(vmax / 2u > 77u ? 127u : 50u + vmax / 2u);   /* VELOCITY: by speed */
        return 1;
    }
    case R_EVOLVE: o->hit = (uint8_t)(bit(s, st % c->len) || (KN(c, s, KIND_RH, 5) && st % c->len == 0u)); return 1;   /* THE ONE */
    case R_SHADOW: {                                    /* QUANTIZE: 8ths, beats; DROP; OFFSET: later; REVERSE */
        static const uint8_t CYC[3] = {16, 32, 64};
        uint32_t cyc = CYC[(uint32_t)KN(c, s, KIND_RH, 0) % 3u], hold = (uint32_t)KN(c, s, KIND_RH, 1), qz = (uint32_t)KN(c, s, KIND_RH, 2);
        uint32_t w = qz == 2u ? 4u : qz == 1u ? 2u : 1u, k, on = 0, drop = (uint32_t)KN(c, s, KIND_RH, 3);
        int32_t off = -(int32_t)KN(c, s, KIND_RH, 4);
        if (KN(c, s, KIND_RH, 5)) { uint32_t ph = eng_tick % cyc; off += (int32_t)cyc - 1 - 2 * (int32_t)ph; }
        if (eng_tick % w == 0u) for (k = 0; k < w; k++) on |= shadow_at(c, cyc, hold, off + (int32_t)k) <= 127u;
        o->hit = (uint8_t)(on && !(drop && chance(drop)));
        return 1;
    }
    default: return rh_play(c, s, o);
    }
}

uint32_t pi_more(ctx_t *c, slot_t *s)                   /* REST: not one of these (or no note) */
{
    switch (s->type) {
    case P_MARKOV: {                                    /* the notes you wrote: what tends to come after what */
        uint8_t seq[MAXSTEP];
        uint32_t i, n = 0, len = c->len, prev = s->bits[0], prev2 = s->bits[1], order = (uint32_t)KN(c, s, KIND_PI, 0);
        uint32_t temp = (uint32_t)KN(c, s, KIND_PI, 1), nc = 0, best = 0, bc = 0, p, lock = (uint32_t)KN(c, s, KIND_PI, 2), rs = (uint32_t)KN(c, s, KIND_PI, 3);
        uint32_t salt = (uint32_t)(uintptr_t)s, r0, r1, r2;
        uint8_t cand[MAXSTEP];
        for (i = 0; i < len; i++) if (c->tr->note[i] <= 127u) seq[n++] = c->tr->note[i];
        if (!n) return 60u;
        if (c->preview) return fold_range(seq[c->h % n], (uint32_t)KN(c, s, KIND_PI, 4));
        if (rs && c->pass % rs == 0u && c->st == 0u) { prev = seq[n - 1u]; prev2 = n > 1u ? seq[n - 2u] : prev; }   /* RESET: as if from the top */
        if (lock) { r0 = mk_hash(c->pass / lock, c->st, salt); r1 = mk_hash(c->pass / lock, c->st + 1000u, salt); r2 = mk_hash(c->pass / lock, c->st + 2000u, salt); }
        else { r0 = r1 = r2 = 0; }
        for (i = 0; i < n && order == 2u; i++)
            if (seq[i] == prev && seq[(i + n - 1u) % n] == prev2) cand[nc++] = seq[(i + 1u) % n];
        if (!nc) for (i = 0; i < n; i++) if (seq[i] == prev) cand[nc++] = seq[(i + 1u) % n];
        if (!nc) p = seq[0];                            /* (LOCK: the same dice for the same pass group and step) */
        else if (temp && (lock ? r0 % 100u < (temp > 50u ? (temp - 50u) * 2u : 0u) : chance(temp > 50u ? (temp - 50u) * 2u : 0u))) p = seq[(lock ? r1 : rnd()) % n];   /* hot: any of them */
        else if (temp) p = cand[(lock ? r2 : rnd()) % nc];   /* warm: as often as it comes */
        else {                                          /* cold: the likeliest (the first, of equals) */
            uint8_t cnt[128];
            for (i = 0; i < 128u; i++) cnt[i] = 0;
            for (i = 0; i < nc; i++) if (++cnt[cand[i] & 127u] > bc || (cnt[cand[i] & 127u] == bc && cand[i] == best)) { bc = cnt[cand[i] & 127u]; best = cand[i]; }
            p = best;
        }
        s->bits[1] = (uint8_t)prev; s->bits[0] = (uint8_t)p;
        return fold_range(p, (uint32_t)KN(c, s, KIND_PI, 4));
    }
    case P_SHADOW: {                                    /* IN KEY; REVERSE; OFFSET: later; RANGE */
        static const uint8_t CYC[3] = {16, 32, 64};
        uint32_t cyc = CYC[(uint32_t)KN(c, s, KIND_PI, 0) % 3u], p;
        int32_t off = -(int32_t)KN(c, s, KIND_PI, 5);
        if (KN(c, s, KIND_PI, 4)) off += (int32_t)cyc - 1 - 2 * (int32_t)(eng_tick % cyc);
        p = shadow_at(c, cyc, (uint32_t)KN(c, s, KIND_PI, 1), off);
        p = fold_range(clamp_note((int32_t)(p <= 127u ? p : shadow_last) + KN(c, s, KIND_PI, 2)), (uint32_t)KN(c, s, KIND_PI, 6));
        return KN(c, s, KIND_PI, 3) ? quantize_mask(p, key_now, key_mask()) : p;
    }
    case P_ENDLESS: {                                   /* s(2n) = -s(n), s(2n + 1) = s(n) + 1. IN KEY; STRIDE; LOOP; MIRROR */
        uint32_t lp = (uint32_t)KN(c, s, KIND_PI, 6), n = (uint32_t)KN(c, s, KIND_PI, 0) * 16u + (lp ? c->h % lp : c->h) * (uint32_t)KN(c, s, KIND_PI, 5), k;
        int32_t v = 0, range = KN(c, s, KIND_PI, 3), span;
        for (k = 32u; k-- > 0u;) if ((n >> k) || v) v = (n >> k) & 1u ? v + 1 : -v;
        v *= KN(c, s, KIND_PI, 1);
        if (KN(c, s, KIND_PI, 7)) v = -v;
        span = 4 * range;                               /* folded inside +-RANGE */
        v = ((v + range) % span + span) % span;
        v = v > 2 * range ? span - v : v;
        if (KN(c, s, KIND_PI, 4)) return degree_move(quantize_mask((uint32_t)KN(c, s, KIND_PI, 2), key_now, key_mask()), v - range);
        return clamp_note(KN(c, s, KIND_PI, 2) + v - range);
    }
    case P_GROW: {                                      /* REGROW; START; READ; MIRROR */
        uint32_t n, h = c->h, rd = (uint32_t)KN(c, s, KIND_PI, 6), i;
        if (s->bits[1] != (uint8_t)KN(c, s, KIND_PI, 0) || s->bits[2] != (uint8_t)grow_gens(c, s) || s->bits[3] != (uint8_t)KN(c, s, KIND_PI, 2)
            || s->bits[4] != (uint8_t)KN(c, s, KIND_PI, 3) || s->bits[5] != key_now || !s->bits[0] || s->bits[6] != (uint8_t)KN(c, s, KIND_PI, 7))
            grow_make(c, s);
        n = s->bits[0] ? s->bits[0] : 1u;
        i = rd == 1u ? n - 1u - h % n : rd == 2u && n > 1u ? (h % (2u * n - 2u) < n ? h % (2u * n - 2u) : 2u * n - 2u - h % (2u * n - 2u)) : h % n;
        return s->notes[(i + (uint32_t)KN(c, s, KIND_PI, 5)) % n];
    }
    case P_CHAOS: {
        xyz_t v;
        float dt = (float)KN(c, s, KIND_PI, 0) * 0.0005f, rho = (float)KN(c, s, KIND_PI, 4), lo, hi, x;
        uint32_t k, axis = (uint32_t)KN(c, s, KIND_PI, 1) % 3u;
        int32_t a = KN(c, s, KIND_PI, 2), b = KN(c, s, KIND_PI, 3);
        xyz_get(s, &v);
        if (!(v.f[0] == v.f[0]) || v.f[0] > 100.0f || v.f[0] < -100.0f) { v.f[0] = 0.1f; v.f[1] = 0.0f; v.f[2] = 0.0f; }
        if (!c->preview) {
            for (k = 0; k < 4u; k++) {
                float dx = 10.0f * (v.f[1] - v.f[0]), dy = v.f[0] * (rho - v.f[2]) - v.f[1], dz = v.f[0] * v.f[1] - 2.6667f * v.f[2];
                v.f[0] += dx * dt; v.f[1] += dy * dt; v.f[2] += dz * dt;
            }
            xyz_put(s, &v);
        }
        lo = axis == 2u ? 0.0f : axis == 1u ? -27.0f : -20.0f; hi = axis == 2u ? 50.0f : axis == 1u ? 27.0f : 20.0f;
        x = (v.f[axis] - lo) / (hi - lo);
        x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
        if (a > b) { int32_t t2 = a; a = b; b = t2; }
        return (uint32_t)(a + (int32_t)(x * (float)(b - a) + 0.5f));
    }
    case P_BYTES: {
        uint32_t t = c->pass * c->len + c->pos, a = (uint32_t)KN(c, s, KIND_PI, 3), b = (uint32_t)KN(c, s, KIND_PI, 4);
        uint32_t v = bytebeat((uint32_t)KN(c, s, KIND_PI, 0), t, (uint32_t)KN(c, s, KIND_PI, 1), (uint32_t)KN(c, s, KIND_PI, 2)) & 255u;
        if (a > b) { uint32_t t2 = a; a = b; b = t2; }
        return a + v * (b - a + 1u) / 256u;
    }
    case P_EVOLVE: {
        uint32_t lo = (uint32_t)KN(c, s, KIND_PI, 2), hi = (uint32_t)KN(c, s, KIND_PI, 3), p = s->notes[c->st % c->len];
        if (lo > hi) { uint32_t t2 = lo; lo = hi; hi = t2; }
        p = p < lo ? lo : p > hi ? hi : p;
        return KN(c, s, KIND_PI, 5) ? quantize_mask(p, key_now, key_mask()) : p;   /* IN KEY */
    }
    default: return pi_chord(c, s);
    }
}

uint32_t pi_more_base(const slot_t *s)
{
    switch (s->type) {
    case P_ENDLESS: case P_GROW: return (uint32_t)slot_live(s, KIND_PI, s->type == P_GROW ? 3 : 2);
    default: return pi_play_base(s);
    }
}

static uint32_t gcd_u(uint32_t a, uint32_t b) { while (b) { uint32_t t2 = a % b; a = b; b = t2; } return a; }

uint32_t order_more(ctx_t *c, slot_t *s, uint32_t st)   /* XY: the steps as a grid, WIDTH wide; FLIP, CYCLE, START */
{
    uint8_t ord[MAXSTEP];
    uint32_t w = (uint32_t)KN(c, s, KIND_FX, 0), len = c->len, h = (len + w - 1u) / w, n = 0, r, col, d, cy = (uint32_t)KN(c, s, KIND_FX, 3);
    uint32_t fl = (uint32_t)KN(c, s, KIND_FX, 2), x, y, cell = st;
    if (s->type != F_XY) return st;
    switch (((uint32_t)KN(c, s, KIND_FX, 1) + (cy ? c->pass / cy : 0u)) % 6u) {
    case 4: for (d = 2u * w + 1u; gcd_u(d, len) != 1u; d++) {}   /* KNIGHT: two rows down and one across, each step */
        cell = st * d % len; break;
    case 5:                                             /* WANDER: to a neighbour, at random (its place in its bits) */
        if (c->preview) break;
        cell = ((uint32_t)s->bits[0] | (uint32_t)s->bits[1] << 8) % len; x = cell % w; y = cell / w;
        switch (rnd() % 4u) { case 0: x = (x + 1u) % w; break; case 1: x = (x + w - 1u) % w; break; case 2: y = (y + 1u) % h; break; default: y = (y + h - 1u) % h; break; }
        if (y * w + x < len) cell = y * w + x;
        s->bits[0] = (uint8_t)cell; s->bits[1] = (uint8_t)(cell >> 8);
        break;
    case 0: for (col = 0; col < w; col++) for (r = 0; r < h; r++) if (r * w + col < len) ord[n++] = (uint8_t)(r * w + col); break;   /* COLUMNS */
    case 1: for (r = 0; r < h; r++) for (col = 0; col < w; col++) { uint32_t cc = r % 2u ? w - 1u - col : col; if (r * w + cc < len) ord[n++] = (uint8_t)(r * w + cc); } break;
    case 2: for (d = 0; d + 1u < w + h; d++) for (r = 0; r < h; r++) if (d >= r && d - r < w && r * w + d - r < len) ord[n++] = (uint8_t)(r * w + d - r); break;
    default: {                                          /* SPIRAL: round the edge, inward */
        int32_t t0 = 0, b0 = (int32_t)h - 1, l0 = 0, r0 = (int32_t)w - 1, i;
        while (t0 <= b0 && l0 <= r0) {
            for (i = l0; i <= r0; i++) if ((uint32_t)(t0 * (int32_t)w + i) < len) ord[n++] = (uint8_t)(t0 * (int32_t)w + i);
            for (i = t0 + 1; i <= b0; i++) if ((uint32_t)(i * (int32_t)w + r0) < len) ord[n++] = (uint8_t)(i * (int32_t)w + r0);
            if (t0 < b0) for (i = r0 - 1; i >= l0; i--) if ((uint32_t)(b0 * (int32_t)w + i) < len) ord[n++] = (uint8_t)(b0 * (int32_t)w + i);
            if (l0 < r0) for (i = b0 - 1; i > t0; i--) if ((uint32_t)(i * (int32_t)w + l0) < len) ord[n++] = (uint8_t)(i * (int32_t)w + l0);
            t0++; b0--; l0++; r0--;
        }
        break;
    }
    }
    if (n) cell = ord[st % n];
    x = cell % w; y = cell / w;                         /* FLIP: unless it lands past the end */
    if (fl & 1u) x = w - 1u - x;
    if (fl & 2u) y = h - 1u - y;
    if (y * w + x < len) cell = y * w + x;
    return (cell + (uint32_t)KN(c, s, KIND_FX, 4) - 1u) % len;
}

void pass_more(ctx_t *c, uint32_t kind, slot_t *s)      /* a pass begins */
{
    uint32_t i;
    if (kind == KIND_RH && s->type == R_LIFE && c->pass && c->pass % (uint32_t)KN(c, s, KIND_RH, 3) == 0u) life_step(c, s);   /* EVERY */
    if (kind == KIND_RH && s->type == R_RANDOM && KN(c, s, KIND_RH, 6) && c->pass && c->pass % (uint32_t)KN(c, s, KIND_RH, 6) == 0u)
        for (i = 0; i < c->len; i++) put_bit(s, i, chance((uint32_t)KN(c, s, KIND_RH, 0)));   /* RESEED: all new */
    if (kind == KIND_RH && s->type == R_CELLS && c->pass) {   /* EVERY N passes a new line; RESEED: the seed again */
        uint32_t rs = (uint32_t)KN(c, s, KIND_RH, 3);
        if (rs && c->pass % rs == 0u) { for (i = 0; i < 16u; i++) s->bits[i] = 0; cells_seed(c, s); }
        else if (c->pass % (uint32_t)KN(c, s, KIND_RH, 2) == 0u) cells_step(c, s);
    }
    if (kind == KIND_RH && s->type == R_ANT && KN(c, s, KIND_RH, 1) && c->pass % (uint32_t)KN(c, s, KIND_RH, 1) == 0u && c->pass)
        for (i = 0; i < 16u; i++) { s->bits[i] = 0; s->notes[16u + i] = REST; }   /* RESET: a clean grid */
    if (kind == KIND_RH && s->type == R_EUCLID && KN(c, s, KIND_RH, 7) && c->pass && c->pass % (uint32_t)KN(c, s, KIND_RH, 7) == 0u) {
        int32_t d = (s->notes[0] == REST ? 0 : (int32_t)s->notes[0] - 64) + (rnd() % 2u ? 1 : -1), m = KN(c, s, KIND_RH, 1) / 2;   /* DRIFT */
        s->notes[0] = (uint8_t)(64 + (d > m ? m : d < -m ? -m : d));
    }
    if (kind == KIND_RH && s->type == R_MAPS && KN(c, s, KIND_RH, 5)) {   /* WALK: X and Y a little further each pass */
        uint32_t k, w = 1u + (uint32_t)KN(c, s, KIND_RH, 5) / 20u;
        for (k = 0; k < 2u; k++) {
            int32_t d = (s->notes[k] == REST ? 0 : (int32_t)s->notes[k] - 64) + (int32_t)(rnd() % (2u * w + 1u)) - (int32_t)w;
            s->notes[k] = (uint8_t)(64 + (d > 50 ? 50 : d < -50 ? -50 : d));
        }
    }
    if (kind == KIND_RH && s->type == R_FRACTAL && KN(c, s, KIND_RH, 7) && c->pass && c->pass % (uint32_t)KN(c, s, KIND_RH, 7) == 0u)
        s->notes[0] = (uint8_t)((s->notes[0] == REST ? 0u : s->notes[0]) ^ 1u << rnd() % (uint32_t)KN(c, s, KIND_RH, 1));   /* MUTATE */
    if (kind == KIND_RH && s->type == R_TOMBOLA && KN(c, s, KIND_RH, 4) && c->pass % (uint32_t)KN(c, s, KIND_RH, 4) == 0u) {
        for (i = 0; i < 4u; i++) s->notes[i] = 0;       /* SYNC: the balls in line again, all going right */
        s->bits[0] = 0;
    }
    if (kind == KIND_RH && s->type == R_TOMBOLA)        /* SPIN: the speeds wander */
        for (i = 0; i < 4u; i++) {
            int32_t sp = s->notes[4u + i], w = KN(c, s, KIND_RH, 2) / 10;
            sp += (int32_t)(rnd() % (uint32_t)(2 * w + 1)) - w;
            s->notes[4u + i] = (uint8_t)(sp < 32 ? 32 : sp > 255 ? 255 : sp);
        }
    if (kind == KIND_RH && s->type == R_EVOLVE && c->pass) {   /* a mutant; kept if it is no worse. RATE; RESTART; FREEZE */
        uint8_t m[MAXSTEP / 8u];
        uint32_t k, flips = (1u + (100u - (uint32_t)KN(c, s, KIND_RH, 1)) * c->len / 400u) * (uint32_t)KN(c, s, KIND_RH, 2);
        uint32_t target = (uint32_t)KN(c, s, KIND_RH, 0), rs = (uint32_t)KN(c, s, KIND_RH, 3);
        int32_t fm, fs;
        if (c->pass == 1u || s->notes[0] > 200u) s->notes[0] = 0;   /* (FREEZE: passes with nothing better, notes[0]) */
        if (rs && c->pass % rs == 0u) {
            for (i = 0; i < MAXSTEP / 8u; i++) s->bits[i] = 0;
            for (i = 0; i < c->len; i++) if (rnd() % 100u < 30u) s->bits[i >> 3] |= (uint8_t)(1u << (i & 7u));
            s->notes[0] = 0;
        } else if (!(KN(c, s, KIND_RH, 4) && s->notes[0] >= 8u)) {
            for (i = 0; i < MAXSTEP / 8u; i++) m[i] = s->bits[i];
            for (k = 0; k < flips; k++) { uint32_t j = rnd() % c->len; m[j >> 3] ^= (uint8_t)(1u << (j & 7u)); }
            fm = fit_rhythm(c, m, target); fs = fit_rhythm(c, s->bits, target);
            if (fm >= fs) for (i = 0; i < MAXSTEP / 8u; i++) s->bits[i] = m[i];
            s->notes[0] = (uint8_t)(fm > fs ? 0u : s->notes[0] + 1u);
        }
    }
    if (kind == KIND_PI && s->type == P_EVOLVE && c->pass) {   /* RATE; RESTART; FREEZE (bits[0]: passes with nothing better) */
        uint8_t m[MAXSTEP];
        uint32_t k, lo = (uint32_t)KN(c, s, KIND_PI, 2), hi = (uint32_t)KN(c, s, KIND_PI, 3), target = (uint32_t)KN(c, s, KIND_PI, 0);
        uint32_t changes = (1u + (100u - (uint32_t)KN(c, s, KIND_PI, 1)) * c->len / 400u) * (uint32_t)KN(c, s, KIND_PI, 4);
        uint32_t rs = (uint32_t)KN(c, s, KIND_PI, 6);
        int32_t fm, fs;
        if (lo > hi) { k = lo; lo = hi; hi = k; }
        if (c->pass == 1u || s->bits[0] > 200u) s->bits[0] = 0;
        if (rs && c->pass % rs == 0u) {                 /* RESTART: a fresh line */
            for (i = 0; i < c->len; i++) s->notes[i] = (uint8_t)(lo + rnd() % (hi - lo + 1u));
            s->bits[0] = 0;
        } else if (!(KN(c, s, KIND_PI, 7) && s->bits[0] >= 8u)) {
            for (i = 0; i < c->len; i++) m[i] = s->notes[i] < lo ? (uint8_t)lo : s->notes[i] > hi ? (uint8_t)hi : s->notes[i];
            for (k = 0; k < changes; k++) {
                uint32_t j = rnd() % c->len;
                int32_t q = (int32_t)m[j] + (int32_t)(rnd() % 7u) - 3;
                m[j] = (uint8_t)(q < (int32_t)lo ? lo : q > (int32_t)hi ? hi : (uint32_t)q);
            }
            fm = fit_line(c, m, target); fs = fit_line(c, s->notes, target);
            if (fm >= fs) for (i = 0; i < c->len; i++) s->notes[i] = m[i];
            s->bits[0] = (uint8_t)(fm > fs ? 0u : s->bits[0] + 1u);
        }
    }
}

void init_more(slot_t *s, uint32_t kind, uint32_t type) /* (main loop) */
{
    uint32_t i;
    if (kind == KIND_RH && (type == R_LIFE || type == R_EVOLVE))
        for (i = 0; i < MAXSTEP; i++) if (urnd() % 100u < (type == R_LIFE ? 35u : 30u)) s->bits[i >> 3] |= (uint8_t)(1u << (i & 7u));
    if (kind == KIND_RH && type == R_CELLS) s->bits[1] = 1u;   /* one cell, at step 9 */
    if (kind == KIND_RH && type == R_ANT) { s->notes[0] = 8; s->notes[1] = 4; s->notes[2] = 0; }
    if (kind == KIND_RH && type == R_TOMBOLA) {
        for (i = 0; i < 4u; i++) { s->notes[i] = (uint8_t)(urnd() % 256u); s->notes[4u + i] = (uint8_t)(64u + i * 37u); }
        s->bits[0] = 0;
    }
    if (kind == KIND_PI && type == P_MARKOV) { s->bits[0] = 60; s->bits[1] = 60; }
    if (kind == KIND_PI && type == P_GROW) s->bits[0] = 0;
    if (kind == KIND_PI && type == P_CHAOS) { xyz_t v; v.f[0] = 0.1f; v.f[1] = 0.0f; v.f[2] = 0.0f; xyz_put(s, &v); }
    if (kind == KIND_PI && type == P_EVOLVE) for (i = 0; i < MAXSTEP; i++) s->notes[i] = (uint8_t)(55u + urnd() % 13u);
    init_play(s, kind, type);
}
