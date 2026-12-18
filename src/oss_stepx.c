/* oss_stepx.c: OLDSCHOOL's step extras, by track: each step's condition, retrig and fade (as RECESS's lanes have them)
 * and its locks (any knob of the track's sound, at its own value, for that step's note). The main loop writes, the
 * render reads (lock_take: a lock added is whole before the count says so; one taken out, the last moved into its
 * place, a note may miss or see twice for a moment) */
#include "oss.h"
#ifndef RECESS

stepx_t stx[NTRACK];
volatile uint8_t sx_ev_step = 0xFFu;
static stepx_t sx_u;                                    /* (the undo's) */

int sx_bus(uint32_t p)
{
    return p == S_PAN || p == S_DELAY || p == S_REVERB || p == S_CHORUS || p == S_DRIVE || p == S_CRUSH || p == S_LOFI || p == S_TAPE;
}
uint32_t sx_records(uint32_t t)
{
    const stepx_t *x = &stx[t % NTRACK];
    uint32_t s, n = x->nlk;
    for (s = 0; s < MAXSTEP; s++) n += (x->cond[s] != 0) + (x->rtrig[s] != 0) + (x->rfade[s] != 0);
    return n;
}
int sx_room(uint32_t t) { return sx_records(t) < sx_cap; }
static void drop(stepx_t *x, uint32_t i)
{
    uint32_t n = x->nlk;
    if (i >= n) return;
    x->lk[i] = x->lk[n - 1u];
    x->nlk = (uint8_t)(n - 1u);
}
int lock_set(uint32_t t, uint32_t st, uint32_t p, int32_t v)   /* -1: the track's are all in use; -2: the step's */
{
    stepx_t *x = &stx[t % NTRACK];
    uint32_t i, n = x->nlk;
    for (i = 0; i < n; i++)
        if (x->lk[i].step == st && x->lk[i].p == p) {
            if (v < 0) drop(x, i); else x->lk[i].v = (uint8_t)(v > 127 ? 127 : v);
            return 0;
        }
    if (v < 0) return 0;
    if (st >= MAXSTEP || p >= NS) return 0;
    if (lock_n(t, st) >= VLK) return -2;
    if (n >= NTLK || !sx_room(t)) return -1;
    x->lk[n].step = (uint8_t)st; x->lk[n].p = (uint8_t)p; x->lk[n].v = (uint8_t)(v > 127 ? 127 : v);
    x->nlk = (uint8_t)(n + 1u);                         /* (last: the render sees it whole) */
    return 0;
}
int32_t lock_val(uint32_t t, uint32_t st, uint32_t p)
{
    const stepx_t *x = &stx[t % NTRACK];
    uint32_t i;
    for (i = 0; i < x->nlk; i++) if (x->lk[i].step == st && x->lk[i].p == p) return x->lk[i].v;
    return -1;
}
uint32_t lock_n(uint32_t t, uint32_t st)
{
    const stepx_t *x = &stx[t % NTRACK];
    uint32_t i, n = 0;
    for (i = 0; i < x->nlk; i++) n += x->lk[i].step == st;
    return n;
}
uint32_t lock_any(uint32_t t, uint32_t st) { return lock_n(t, st) != 0u; }
uint32_t lock_take(uint32_t t, uint32_t st, uint8_t *p, uint8_t *v, uint32_t max)   /* render: a note's */
{
    const stepx_t *x = &stx[t % NTRACK];
    uint32_t i, n = 0, m = x->nlk;
    for (i = 0; i < m && n < max; i++) if (x->lk[i].step == st) { p[n] = x->lk[i].p; v[n] = x->lk[i].v; n++; }
    return n;
}
void sx_blank(uint32_t t, uint32_t s)
{
    stepx_t *x = &stx[t % NTRACK];
    uint32_t i = 0;
    s %= MAXSTEP;
    x->cond[s] = 0; x->rtrig[s] = 0; x->rfade[s] = 0;
    while (i < x->nlk) { if (x->lk[i].step == s) drop(x, i); else i++; }
}
void sx_move(uint32_t t, uint32_t from, uint32_t to)
{
    stepx_t *x = &stx[t % NTRACK];
    uint32_t i;
    from %= MAXSTEP; to %= MAXSTEP;
    if (from == to) return;
    sx_blank(t, to);
    x->cond[to] = x->cond[from]; x->rtrig[to] = x->rtrig[from]; x->rfade[to] = x->rfade[from];
    for (i = 0; i < x->nlk; i++) if (x->lk[i].step == from) x->lk[i].step = (uint8_t)to;
    x->cond[from] = 0; x->rtrig[from] = 0; x->rfade[from] = 0;
}
void sx_twice(uint32_t t, uint32_t n)
{
    stepx_t *x = &stx[t % NTRACK];
    uint32_t s, i, m;
    if (n * 2u > MAXSTEP) return;
    for (s = 0; s < n; s++) { sx_blank(t, n + s); x->cond[n + s] = x->cond[s]; x->rtrig[n + s] = x->rtrig[s]; x->rfade[n + s] = x->rfade[s]; }
    for (i = 0, m = x->nlk; i < m; i++)                 /* (as many as there's room for) */
        if (x->lk[i].step < n) (void)lock_set(t, x->lk[i].step + n, x->lk[i].p, x->lk[i].v);
}
void sx_clear(uint32_t t)
{
    stepx_t *x = &stx[t % NTRACK];
    uint32_t s;
    x->nlk = 0;
    for (s = 0; s < MAXSTEP; s++) { x->cond[s] = 0; x->rtrig[s] = 0; x->rfade[s] = 0; }
}
void sx_copy(uint32_t from, uint32_t to) { if (from % NTRACK != to % NTRACK) stx[to % NTRACK] = stx[from % NTRACK]; }
void sx_keep(uint32_t t) { sx_u = stx[t % NTRACK]; }
void sx_swap(uint32_t t)
{
    static stepx_t tmp;
    tmp = stx[t % NTRACK]; stx[t % NTRACK] = sx_u; sx_u = tmp;
}
uint32_t sx_pack(uint32_t t, uint8_t *b, uint32_t max)  /* (step, what, value): what < NS a lock; NS + 0..2 the step's
                                                         * condition, retrig, fade */
{
    const stepx_t *x = &stx[t % NTRACK];
    uint32_t i, s, n = 0;
    for (i = 0; i < x->nlk && n < max; i++, n++) { b[0] = x->lk[i].step; b[1] = x->lk[i].p; b[2] = x->lk[i].v; b += 3; }
    for (s = 0; s < MAXSTEP; s++) {
        const uint8_t v3[3] = {x->cond[s], x->rtrig[s], x->rfade[s]};
        for (i = 0; i < 3u; i++) if (v3[i] && n < max) { b[0] = (uint8_t)s; b[1] = (uint8_t)(NS + i); b[2] = v3[i]; b += 3; n++; }
    }
    return n;
}
void sx_unpack(uint32_t t, const uint8_t *b, uint32_t n)   /* (whatever is off: left out) */
{
    stepx_t *x = &stx[t % NTRACK];
    uint32_t i;
    sx_clear(t);
    for (i = 0; i < n; i++, b += 3) {
        uint32_t s = b[0], p = b[1], v = b[2];
        if (s >= MAXSTEP) continue;
        if (p < NS) { if (v <= 127u && p != S_ENGINE && p != S_PRESET && x->nlk < NTLK && lock_n(t, s) < VLK) { x->lk[x->nlk].step = (uint8_t)s; x->lk[x->nlk].p = (uint8_t)p; x->lk[x->nlk].v = (uint8_t)v; x->nlk++; } }
        else if (p == NS) x->cond[s] = (uint8_t)(v < CD_N ? v : 0u);
        else if (p == NS + 1u) x->rtrig[s] = (uint8_t)(v & 0x3Fu);
        else if (p == NS + 2u) x->rfade[s] = (uint8_t)((int8_t)v < -100 || (int8_t)v > 100 ? 0u : v);
    }
}
#endif
