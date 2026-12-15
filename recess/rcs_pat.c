/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's patterns, song and sets (docs/RECESS.md).
 *
 * A pattern is each lane's steps, its length and its divider (the lanes' sounds, modules, mutes and scenes are the
 * set's). The playing one lives in lanes[] as the sequencer plays it; the others are kept as hits only (each lane:
 * its length, divider and hits, a hit its step and its fields), one after another in a pool, the pool closed up as
 * they change. A queued pattern is decoded ahead into nx (the main loop); render swaps it with lanes[] as the bar
 * begins (or, at once, the next 16th) and the main loop then keeps the one that played into the pool.
 *
 *   pat_go   0 nothing queued; 1 nx is queued (main loop sets); 2 withdrawn (main loop), render answers 0
 * The song: up to RSONG entries, each a pattern for so many bars, round and round while SONG is on.
 * A set (3 of them) is all of it, kept in 3 of the module's 9 flash banks as one stream of sections. */
#include "oss.h"

#ifdef RECESS
#include <stddef.h>

#define POOL 14336u
#define STEPF ((uint32_t)(offsetof(lane_t, xtra) - offsetof(lane_t, note)) / MAXSTEP)   /* a step's fields */
#define STEPB (STEPF * MAXSTEP)                         /* a lane's steps, in bytes */
typedef char stepb_words[STEPB % 4u == 0u && offsetof(lane_t, note) % 4u == 0u && sizeof(lane_t) % 4u == 0u ? 1 : -1];

static uint8_t pool[POOL];
static uint16_t pat_off[NPAT], pat_len[NPAT];           /* (len 0: empty, every lane 16 steps and none on) */
static uint32_t pool_used;
static uint8_t nx_steps[NLANE][STEPB] __attribute__((aligned(4)));   /* the queued pattern (saving: the flash's stage) */
static uint8_t nx_len[NLANE], nx_div[NLANE];
typedef char stage_fits[sizeof nx_steps >= HB_BANK_MAX ? 1 : -1];

volatile uint8_t pat_cur, pat_next, pat_prev, pat_go, pat_now, pat_swaps, rcs_ev_step = 0xFFu;
static lock_t plk[NLOCK] __attribute__((aligned(4))), nx_lk[NLOCK] __attribute__((aligned(4)));   /* the locks: playing, queued */
static volatile uint16_t plk_n;
static uint16_t nx_lk_n;
typedef char lock_words[sizeof(lock_t) == 4u ? 1 : -1];
static uint8_t swaps_seen, want = NPAT, want_now;
rsong_t rsong[RSONG];
uint8_t rsong_n, rset_cur;
volatile uint8_t rsong_at, rsong_left;

/* ---- a pattern's steps, wherever they are: lanes[] (0) or nx (1) ---- */
static uint8_t *blk(uint32_t w, uint32_t l) { return w ? nx_steps[l] : lanes[l].note; }
static uint8_t *blen(uint32_t w, uint32_t l) { return w ? &nx_len[l] : &lanes[l].len; }
static uint8_t *bdiv(uint32_t w, uint32_t l) { return w ? &nx_div[l] : &lanes[l].div; }
static lock_t *blk_lk(uint32_t w) { return w ? nx_lk : plk; }
static uint32_t blk_lkn(uint32_t w) { return w ? nx_lk_n : plk_n; }
static void set_lkn(uint32_t w, uint32_t n) { if (w) nx_lk_n = (uint16_t)n; else plk_n = (uint16_t)n; }

static void blank(uint32_t w)                           /* every lane 16 steps at 1, none on (as kit_blank has them) */
{
    uint32_t l, s;
    for (l = 0; l < NLANE; l++) {
        uint8_t *b = blk(w, l);
        for (s = 0; s < STEPB; s++) b[s] = 0;
        for (s = 0; s < MAXSTEP; s++) { b[s] = REST; b[MAXSTEP + s] = 100u; b[2u * MAXSTEP + s] = 8u; }   /* note, vel, gate */
        *blen(w, l) = 16u; *bdiv(w, l) = 1u;
    }
    set_lkn(w, 0);
}

static uint32_t enc_size(uint32_t w)                    /* its bytes kept; 0: as a blank one */
{
    uint32_t l, s, n = 0, any = 0;
    for (l = 0; l < NLANE; l++) {
        const uint8_t *b = blk(w, l);
        n += 3u;
        if (*blen(w, l) != 16u || *bdiv(w, l) != 1u) any = 1u;
        for (s = 0; s < MAXSTEP; s++) if (b[s] <= 127u) { n += 1u + STEPF; any = 1u; }
    }
    n += 2u + 4u * blk_lkn(w);                          /* its locks */
    if (blk_lkn(w)) any = 1u;
    return any ? n : 0u;
}

static void enc(uint32_t w, uint8_t *o)
{
    uint32_t l, s, f;
    for (l = 0; l < NLANE; l++) {
        const uint8_t *b = blk(w, l);
        uint8_t *cnt;
        *o++ = *blen(w, l); *o++ = *bdiv(w, l); cnt = o++; *cnt = 0;
        for (s = 0; s < MAXSTEP; s++) {
            if (b[s] > 127u) continue;
            *o++ = (uint8_t)s;
            for (f = 0; f < STEPF; f++) *o++ = b[f * MAXSTEP + s];
            (*cnt)++;
        }
    }
    {
        const lock_t *k = blk_lk(w);
        uint32_t i, n = blk_lkn(w);
        *o++ = (uint8_t)n; *o++ = (uint8_t)(n >> 8);
        for (i = 0; i < n; i++) { *o++ = k[i].lane; *o++ = k[i].step; *o++ = k[i].p; *o++ = k[i].v; }
    }
}

static void dec(uint32_t p, uint32_t w)                 /* pattern p from the pool into lanes[] or nx */
{
    const uint8_t *o = pool + pat_off[p % NPAT];
    uint32_t l, s, f, n;
    blank(w);
    if (!pat_len[p % NPAT]) return;
    for (l = 0; l < NLANE; l++) {
        uint8_t *b = blk(w, l);
        *blen(w, l) = (uint8_t)(o[0] < 1u ? 1u : o[0] > MAXSTEP ? MAXSTEP : o[0]);
        *bdiv(w, l) = (uint8_t)(o[1] < 1u ? 1u : o[1] > 8u ? 8u : o[1]);
        n = o[2]; o += 3;
        while (n--) {
            s = o[0] % MAXSTEP; o++;
            for (f = 0; f < STEPF; f++) b[f * MAXSTEP + s] = o[f];
            o += STEPF;
        }
    }
    {
        lock_t *k = blk_lk(w);
        uint32_t i, m = 0;
        n = (uint32_t)o[0] | (uint32_t)o[1] << 8; o += 2;
        for (i = 0; i < n; i++, o += 4)
            if (m < NLOCK && o[0] < NLANE && o[1] < MAXSTEP && o[2] < NS) { k[m].lane = o[0]; k[m].step = o[1]; k[m].p = o[2]; k[m].v = o[3]; m++; }
        set_lkn(w, m);
    }
}

static void drop(uint32_t p)                            /* p out of the pool, the rest closed up */
{
    uint32_t i, at = pat_off[p], n = pat_len[p];
    if (!n) return;
    for (i = at; i + n < pool_used; i++) pool[i] = pool[i + n];
    pool_used -= n;
    for (i = 0; i < NPAT; i++) if (pat_len[i] && pat_off[i] > at) pat_off[i] = (uint16_t)(pat_off[i] - n);
    pat_len[p] = 0;
}

static int put(uint32_t p, uint32_t w)                  /* the steps in lanes[] or nx, kept as pattern p; -1 no room */
{
    uint32_t n = enc_size(w);
    p %= NPAT;
    if (pool_used - pat_len[p] + n > POOL) return -1;
    drop(p);
    if (!n) return 0;
    enc(w, pool + pool_used);
    pat_off[p] = (uint16_t)pool_used; pat_len[p] = (uint16_t)n;
    pool_used += n;
    return 0;
}

/* ---- render ---- */
static void swap(uint32_t top)                          /* nx playing, lanes[]' into nx */
{
    uint32_t l, i;
    for (l = 0; l < NLANE; l++) {
        uint32_t *a = (uint32_t *)(void *)lanes[l].note, *b = (uint32_t *)(void *)nx_steps[l];
        uint8_t q;
        for (i = 0; i < STEPB / 4u; i++) { uint32_t x = a[i]; a[i] = b[i]; b[i] = x; }
        q = lanes[l].len; lanes[l].len = nx_len[l]; nx_len[l] = q;
        q = lanes[l].div; lanes[l].div = nx_div[l]; nx_div[l] = q;
    }
    {
        uint32_t *a = (uint32_t *)(void *)plk, *b = (uint32_t *)(void *)nx_lk;
        uint16_t n = plk_n;
        for (i = 0; i < NLOCK; i++) { uint32_t x = a[i]; a[i] = b[i]; b[i] = x; }
        plk_n = nx_lk_n; nx_lk_n = n;
    }
    pat_prev = pat_cur; pat_cur = pat_next;
    pat_swaps = (uint8_t)(pat_swaps + 1u);
    pat_go = 0;
    if (top) seq_lanes_top();
}

void pat_block(void) { if (pat_go == 2u) pat_go = 0; }  /* render, every block: a withdrawal taken */

void pat_tick(uint32_t bar, uint32_t first)             /* render, every 16th */
{
    if (set.song_on && rsong_n) {                       /* the song: its entries' patterns, as their bars run out */
        if (!bar || first) return;
        if (rsong_left > 1u) { rsong_left = (uint8_t)(rsong_left - 1u); return; }
        rsong_at = (uint8_t)((rsong_at + 1u) % rsong_n);
        rsong_left = rsong[rsong_at].bars ? rsong[rsong_at].bars : 1u;
        if (rsong[rsong_at].pat != pat_cur && pat_go == 1u && pat_next == rsong[rsong_at].pat) swap(1u);
        return;
    }
    if (pat_go == 1u && (bar || pat_now)) swap(bar && !pat_now);
}

/* ---- main loop ---- */
void pat_poll(void)
{
    if (pat_swaps != swaps_seen) {                      /* the one that played: kept (its edits too) */
        if (put(pat_prev, 1u) < 0) blank(1u);           /* (no room: its last edits are lost, the pool as it was) */
        swaps_seen = pat_swaps;
    }
    if (!running && pat_go == 1u) pat_go = 2u;          /* (stopped: what was on its way, withdrawn) */
    if (set.song_on && rsong_n && running) {            /* the song's next entry, ready */
        uint32_t nx = rsong[(rsong_at + 1u) % rsong_n].pat % NPAT;
        if (nx != pat_cur || pat_go == 1u) { want = (uint8_t)nx; want_now = 0; }
    }
    if (want >= NPAT) return;
    if (pat_go == 1u && (pat_next != want || pat_now != want_now)) { pat_go = 2u; return; }   /* (another: the one queued, withdrawn) */
    if (pat_go != 0u || pat_swaps != swaps_seen) return;
    if (want == pat_cur) { want = NPAT; return; }
    if (!running) {                                     /* stopped: at once */
        if (put(pat_cur, 0u) < 0) { want = NPAT; return; }
        dec(want, 0u); pat_cur = want; want = NPAT;
        seq_lanes_top();
        seq_preview();
        return;
    }
    dec(want, 1u);
    pat_next = want; pat_now = want_now;
    pat_go = 1u;
    want = NPAT;
}

void pat_queue(uint32_t p, uint32_t now) { want = (uint8_t)(p % NPAT); want_now = (uint8_t)(now ? 1u : 0u); pat_poll(); }
uint32_t pat_queued(void) { return want < NPAT ? want : pat_go == 1u ? pat_next : NPAT; }

uint32_t pat_hits(uint32_t p)
{
    uint32_t l, s, n = 0;
    const uint8_t *o;
    p %= NPAT;
    if (p == pat_cur) { for (l = 0; l < NLANE; l++) for (s = 0; s < MAXSTEP; s++) n += lanes[l].note[s] <= 127u; return n; }
    if (!pat_len[p]) return 0;
    o = pool + pat_off[p];
    for (l = 0; l < NLANE; l++) { n += o[2]; o += 3u + o[2] * (1u + STEPF); }
    return n;
}

/* ---- the playing pattern's locks ---- */
int lock_set(uint32_t lane, uint32_t step, uint32_t p, int32_t v)
{
    uint32_t i, n = plk_n;
    for (i = 0; i < n; i++)
        if (plk[i].lane == lane && plk[i].step == step && plk[i].p == p) {
            if (v < 0) { plk[i] = plk[n - 1u]; plk_n = (uint16_t)(n - 1u); }
            else plk[i].v = (uint8_t)(v > 127 ? 127 : v);
            return 0;
        }
    if (v < 0) return 0;
    if (n >= NLOCK || lane >= NLANE || step >= MAXSTEP || p >= NS) return -1;
    plk[n].lane = (uint8_t)lane; plk[n].step = (uint8_t)step; plk[n].p = (uint8_t)p; plk[n].v = (uint8_t)(v > 127 ? 127 : v);
    plk_n = (uint16_t)(n + 1u);                         /* (last: render sees it whole) */
    return 0;
}
int32_t lock_val(uint32_t lane, uint32_t step, uint32_t p)
{
    uint32_t i;
    for (i = 0; i < plk_n; i++) if (plk[i].lane == lane && plk[i].step == step && plk[i].p == p) return plk[i].v;
    return -1;
}
uint32_t lock_any(uint32_t lane, uint32_t step)
{
    uint32_t i;
    for (i = 0; i < plk_n; i++) if (plk[i].lane == lane && plk[i].step == step) return 1u;
    return 0;
}
void lock_drop_lane(uint32_t lane)
{
    uint32_t i = 0;
    while (i < plk_n) { if (plk[i].lane == lane) { plk[i] = plk[plk_n - 1u]; plk_n = (uint16_t)(plk_n - 1u); } else i++; }
}
void lock_copy(uint32_t lane, uint32_t n)
{
    uint32_t i, m = plk_n;
    for (i = 0; i < m; i++) if (plk[i].lane == lane && plk[i].step < n) lock_set(lane, plk[i].step + n, plk[i].p, plk[i].v);
}
uint32_t lock_count(void) { return plk_n; }
uint32_t lock_take(uint32_t lane, uint32_t step, uint8_t *p, uint8_t *v, uint32_t max)   /* render: a note's */
{
    uint32_t i, n = 0, m = plk_n;
    for (i = 0; i < m && n < max; i++) if (plk[i].lane == lane && plk[i].step == step) { p[n] = plk[i].p; v[n] = plk[i].v; n++; }
    return n;
}

uint32_t pat_room(void) { return (POOL - pool_used) * 100u / POOL; }   /* the pool's room left, % */

int pat_copy(uint32_t from, uint32_t to)                /* (the playing one as it is now) */
{
    from %= NPAT; to %= NPAT;
    if (from == to) return 0;
    if (pat_go || pat_swaps != swaps_seen) return -2;   /* (one on its way: after it) */
    if (put(pat_cur, 0u) < 0) return -1;
    if (to == pat_cur) { dec(from, 0u); seq_preview(); return 0; }
    dec(from, 1u);
    return put(to, 1u);
}

void pat_clear(uint32_t p)
{
    p %= NPAT;
    if (p == pat_cur) { blank(0u); seq_preview(); }
    drop(p);
}

void pat_fresh(void)                                    /* every pattern empty, the first playing */
{
    uint32_t p;
    for (p = 0; p < NPAT; p++) { pat_len[p] = 0; pat_off[p] = 0; }
    pool_used = 0;
    pat_go = 0; want = NPAT; pat_cur = 0; pat_next = 0;
    swaps_seen = pat_swaps;
    rsong_n = 0; rsong_at = 0; rsong_left = 0;
}

void song_start(void)                                   /* PLAY, the song on: its first entry, from the top */
{
    if (!rsong_n) return;
    want = rsong[0].pat % NPAT; want_now = 0;
    if (pat_go == 1u) pat_go = 2u;
    pat_go = 0;                                         /* (stopped: render takes nothing; at once, below) */
    pat_poll();
    rsong_at = 0; rsong_left = rsong[0].bars ? rsong[0].bars : 1u;
}

/* ---- sets: a stream of sections in 3 banks (set s: banks 3s + 1..3), nx its stage ---- */
/* (a set: "RCS2", then its sections) */
static uint8_t *const stg = &nx_steps[0][0];
static uint32_t s_set, s_n, s_bank, s_tot, s_count, s_fail, s_have;

static void s_flush(void)
{
    if (!s_count && s_n) { if (s_bank >= 3u || H->bank_save_n(s_set * 3u + 1u + s_bank, stg, s_n) < 0) s_fail = 1u; }
    s_bank++; s_n = 0;
}
static void s_put(const void *p, uint32_t n)
{
    const uint8_t *q = p;
    s_tot += n;
    while (n--) { if (!s_count) stg[s_n] = *q; q++; if (++s_n == HB_BANK_MAX) s_flush(); }
}
static void s_sec(const void *p, uint32_t n) { uint8_t h[2] = {(uint8_t)n, (uint8_t)(n >> 8)}; s_put(h, 2); s_put(p, n); }

static int s_get(void *p, uint32_t n)
{
    uint8_t *q = p;
    while (n--) {
        if (s_n == s_have) {
            int r;
            if (s_bank >= 3u) return -1;
            r = H->bank_load_n(s_set * 3u + 1u + s_bank, stg, HB_BANK_MAX);
            s_bank++; s_n = 0;
            if (r <= 0) return -1;
            s_have = (uint32_t)r;
        }
        if (q) *q++ = stg[s_n];
        s_n++;
    }
    return 0;
}
static int s_getsec(void *p, uint32_t size)             /* a section: as much of it as fits, the rest passed over */
{
    uint8_t h[2];
    uint32_t n;
    if (s_get(h, 2)) return -1;
    n = (uint32_t)h[0] | (uint32_t)h[1] << 8;
    if (s_get(p, n < size ? n : size)) return -1;
    return n > size ? s_get(0, n - size) : 0;
}

static void stream(void)                                /* the set, out (s_count: only its length) */
{
    uint32_t l, p, n = 0;
    uint8_t head[8] = {0x52, 0x43, 0x53, 0x32, 0, 0, 0, 0}, lane[NLANE][NS + 2u];
    head[4] = pat_cur;
    head[5] = 1u;                                       /* (1: kept with KICK's and SNARE's CHARACTER; before it, 0) */
    s_put(head, sizeof head);
    s_sec(&set, sizeof set);
    for (l = 0; l < NLANE; l++) {
        for (p = 0; p < NS; p++) lane[l][p] = lanes[l].snd[p];
        lane[l][NS] = lanes[l].dest; lane[l][NS + 1u] = lanes[l].mute;
    }
    s_sec(lane, sizeof lane);
    s_sec(lane_slot, sizeof lane_slot);
    s_sec(kit_own, sizeof kit_own);
    for (p = 0; p < NKIT; p++) n += kit_own[p] != 0xFFu;
    s_put(&n, 1);
    for (p = 0; p < NKIT; p++) if (kit_own[p] != 0xFFu) { uint8_t i = (uint8_t)p; s_put(&i, 1); s_put(&kit_slot[p], sizeof kit_slot[p]); }
    s_sec(mods, sizeof mods);
    s_sec(routes, sizeof routes);
    s_sec(kscenes, sizeof kscenes);
    s_put(&rsong_n, 1);
    s_sec(rsong, sizeof rsong);
    for (p = 0; p < NPAT; p++) s_sec(pool + pat_off[p], pat_len[p]);
    s_sec(&rcs, sizeof rcs);                            /* (RECESS's settings: last, so a set without them still loads) */
    s_sec(&midi_cfg, sizeof midi_cfg);                  /* (MIDI's channels, CLOCK OUT, LINK: after them, likewise) */
    {                                                   /* the mutants' sounds: each mutant lane, its number, its steps' */
        uint8_t h[2];
        for (l = 0, n = 0; l < NLANE; l++) n += IS_MUTANT(lanes[l].snd[D_DRUM]) ? 1u : 0u;
        n *= 1u + sizeof mut_gen[0];
        h[0] = (uint8_t)n; h[1] = (uint8_t)(n >> 8);
        s_put(h, 2);
        for (l = 0; l < NLANE; l++) if (IS_MUTANT(lanes[l].snd[D_DRUM])) { uint8_t i = (uint8_t)l; s_put(&i, 1); s_put(mut_gen[l], sizeof mut_gen[l]); }
    }
}

int set_save(uint32_t s)                                /* 0 kept; -1 the flash said no; -2 too much; -3 a switch on its way */
{
    uint32_t total;
    if (!HB_HOST_HAS(H, bank_save_n) || s >= NSET) return -1;
    if (pat_go || pat_swaps != swaps_seen || want < NPAT) return -3;
    if (put(pat_cur, 0u) < 0) return -2;
    s_count = 1u; s_tot = 0; s_n = 0; s_bank = 0; s_set = s; s_fail = 0;
    stream();
    total = s_tot;
    if (total > 3u * HB_BANK_MAX) return -2;
    s_count = 0; s_tot = 0; s_n = 0; s_bank = 0;
    stream();
    s_flush();
    for (; s_bank < 3u; s_bank++) H->bank_save_n(s * 3u + 1u + s_bank, 0, 0);   /* (what it no longer needs: given back) */
    if (s_fail) return -1;
    rset_cur = (uint8_t)s;
    return 0;
}

static int kscenes_get(void)                            /* the scenes' drum machine: as kept, or kept before the machines */
{                                                       /* (28 knobs a lane) or before their page 4 (38) */
    uint8_t h[2];
    uint32_t n, sc, t, k, ks;
    if (s_get(h, 2)) return -1;
    n = (uint32_t)h[0] | (uint32_t)h[1] << 8;
    if (n == sizeof kscenes) return s_get(kscenes, n);
    ks = n == NSCENE * (NLANE + NLANE * KSND_OLD + NKIT * 8u) ? KSND_OLD : n == NSCENE * (NLANE + NLANE * KSND_M8 + NKIT * 8u) ? KSND_M8 : 0u;
    if (!ks) { kscene_init(); return s_get(0, n); }
    for (sc = 0; sc < NSCENE; sc++) {                   /* (each lane's first ks knobs; the rest as new: the sound as it was) */
        if (s_get(kscenes[sc].mute, NLANE)) return -1;
        for (t = 0; t < NLANE; t++) {
            if (s_get(kscenes[sc].snd[t], ks)) return -1;
            for (k = ks; k < KSND; k++) kscenes[sc].snd[t][k] = k == D_LTUNE ? 64u : k == D_LDECAY ? 40u : 0u;
        }
        if (s_get(kscenes[sc].p, sizeof kscenes[sc].p)) return -1;
    }
    return 0;
}

int set_load(uint32_t s)                                /* 0 loaded; -1 none there (nothing changed) */
{
    uint32_t l, p, n;
    uint8_t head[8], lane[NLANE][NS + 2u];
    if (!HB_HOST_HAS(H, bank_load_n) || s >= NSET) return -1;
    s_set = s; s_n = 0; s_have = 0; s_bank = 0;
    if (s_get(head, sizeof head) || head[0] != 0x52 || head[1] != 0x43 || head[2] != 0x53 || head[3] != 0x32) return -1;
    seq_fresh(0);                                       /* (everything as new first: what the set lacks stays so) */
    if (s_getsec(&set, sizeof set) || s_getsec(lane, sizeof lane)) goto bad;
    for (l = 0; l < NLANE; l++) {
        for (p = 0; p < NS; p++) lanes[l].snd[p] = lane[l][p];
        lanes[l].dest = lane[l][NS] & 3u; lanes[l].mute = lane[l][NS + 1u] ? 1u : 0u;
    }
    if (s_getsec(lane_slot, sizeof lane_slot) || s_getsec(kit_own, sizeof kit_own)) goto bad;
    n = 0;
    if (s_get(&n, 1)) goto bad;
    while (n--) {
        uint8_t i;
        if (s_get(&i, 1) || i >= NKIT || s_get(&kit_slot[i], sizeof kit_slot[i])) goto bad;
    }
    for (p = 0; p < NKIT; p++) if (kit_own[p] == 0xFFu) kit_slot[p].type = 0;
    if (s_getsec(mods, sizeof mods) || s_getsec(routes, sizeof routes) || kscenes_get()) goto bad;
    if (s_get(&rsong_n, 1) || s_getsec(rsong, sizeof rsong)) goto bad;
    if (rsong_n > RSONG) rsong_n = RSONG;
    pool_used = 0;
    for (p = 0; p < NPAT; p++) {
        uint8_t h[2];
        if (s_get(h, 2)) goto bad;
        n = (uint32_t)h[0] | (uint32_t)h[1] << 8;
        if (pool_used + n > POOL || s_get(pool + pool_used, n)) goto bad;
        pat_off[p] = (uint16_t)pool_used; pat_len[p] = (uint16_t)n;
        pool_used += n;
    }
    rcs_defaults();                                     /* (an older set's shorter settings: the rest as new) */
    (void)s_getsec(&rcs, sizeof rcs);
    if (s_getsec(&midi_cfg, sizeof midi_cfg) == 0) {    /* (a set from before it: MIDI as it is) */
        uint32_t i;
        for (i = 0; i < 8u; i++) midi_cfg.ch[i] &= 15u;
        midi_cfg.drums &= 15u; midi_cfg.clock_out = midi_cfg.clock_out != 0; midi_cfg.link %= 3u;
        midi_cfg.nudge = (int8_t)(midi_cfg.nudge < -20 ? -20 : midi_cfg.nudge > 20 ? 20 : midi_cfg.nudge);
    }
    mut_clear();                                        /* the mutants' sounds (a set from before them: as new) */
    {
        uint8_t h[2];
        if (s_get(h, 2) == 0) {
            n = (uint32_t)h[0] | (uint32_t)h[1] << 8;
            while (n >= 1u + sizeof mut_gen[0]) {
                uint8_t i, g[sizeof mut_gen[0]];
                if (s_get(&i, 1) || s_get(g, sizeof g)) break;
                if (i < NLANE) for (l = 0; l < sizeof g; l++) mut_gen[i][l] = g[l];
                n -= 1u + sizeof mut_gen[0];
            }
        }
    }
    if (head[5] == 0u) for (l = 0; l < NLANE; l++) {    /* (a set from before CHARACTER: a kick's or snare's knob there, */
        uint32_t sc;                                    /*  left over from another drum, back to 0: the sound as it was) */
        if (lanes[l].snd[D_DRUM] == DR_MKICK || lanes[l].snd[D_DRUM] == DR_MSNARE) lanes[l].snd[D_M5] = 0;
        for (sc = 0; sc < NSCENE; sc++)
            if (kscenes[sc].snd[l][D_DRUM] == DR_MKICK || kscenes[sc].snd[l][D_DRUM] == DR_MSNARE) kscenes[sc].snd[l][D_M5] = 0;
    }
    for (l = 0; l < NLANE; l++) {                       /* (the classics, gone: as the machines' nearest, the lanes' and scenes') */
        uint32_t sc, k;
        mach_unclassic(lanes[l].snd);
        for (sc = 0; sc < NSCENE; sc++) {
            uint8_t q[NS];
            for (k = 0; k < NS; k++) q[k] = k < KSND ? kscenes[sc].snd[l][k] : lanes[l].snd[k];
            if (mach_unclassic(q)) for (k = 0; k < KSND; k++) kscenes[sc].snd[l][k] = q[k];
        }
    }
    pat_cur = (uint8_t)(head[4] % NPAT);
    dec(pat_cur, 0u);
    rset_cur = (uint8_t)s;
    seq_lanes_top();
    seq_preview();
    return 0;
bad:
    seq_fresh(0);                                       /* (half a set: none) */
    return -1;
}

uint32_t set_used(uint32_t s)                           /* a set is kept there */
{
    uint8_t head[4];
    return HB_HOST_HAS(H, bank_load_n) && s < NSET && H->bank_load_n(s * 3u + 1u, head, sizeof head) >= 4
           && head[0] == 0x52 && head[1] == 0x43 && head[2] == 0x53 && head[3] == 0x32;
}
#endif
