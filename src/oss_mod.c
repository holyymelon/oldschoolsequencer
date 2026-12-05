/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's modulation: 8 modulators and 64 routes.
 *
 *   LFO        a wave (sine, triangle, saw up, saw down, square), in time with the tempo (1/16 to 16 bars) or free
 *   S&H        a new random value every 1/16 to 16 bars; LOCK keeps them, so a loop of LENGTH values comes back
 *   ENV        an envelope (attack, decay), started by a track's notes
 *   STEP       its own 16 values, one every 1/16 to 16 bars
 *   CHAOS      a logistic map: a line that never repeats
 *   VELOCITY   the velocity of a track's last note
 *   MIDI CC    a controller from MIDI in
 *
 * Every block (16 frames) the modulators move and every route adds amount x source (x VIA, if it has one) to its
 * destination's offset; the sequencer and the voice read a knob as set plus its offset, clamped (oss.h lists the
 * destinations). Nothing as set is ever changed. The main loop edits routes while the audio interrupt reads them: a
 * route is filled before its source is set, and freed by clearing its source, so a half-done edit is never read. */
#include <stddef.h>
#include "oss.h"

static const char *const SHAPE_NAME[5] = {"SINE", "TRIANGLE", "SAW UP", "SAW DOWN", "SQUARE"};
static const uint16_t SYNC_STEPS[16] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256};
static const char *const SYNC_NAME[16] = {
    "1/16", "1/8", "3/16", "1/4", "3/8", "1/2", "3/4", "1 BAR",
    "1.5 BARS", "2 BARS", "3 BARS", "4 BARS", "6 BARS", "8 BARS", "12 BARS", "16 BARS",
};

#define KP(...) ((const knob_info_t[]){__VA_ARGS__})
const mod_info_t MOD_INFO[M_NTYPES] = {
    {"OFF", "NOTHING YET: ALGO CHOOSES WHAT IT IS", 0, KP({0, 0, 0, 0, 0})},
    {"LFO", "A WAVE, IN TIME WITH THE TEMPO (SYNC ON) OR FREE", 4,
     KP({"SHAPE", 0, 4, 0, F_SHAPE}, {"RATE", 0, 127, 72, F_RATE}, {"PHASE", 0, 99, 0, F_PCT}, {"SYNC", 0, 1, 1, F_ONOFF})},
    {"S&H", "A NEW RANDOM VALUE EACH TIME; LOCK KEEPS THEM, SO A LOOP OF LENGTH VALUES COMES BACK", 4,
     KP({"RATE", 0, 15, 3, F_STEPS}, {"SMOOTH", 0, 100, 0, F_PCT}, {"LOCK", 0, 100, 0, F_PCT}, {"LENGTH", 1, 16, 8, F_NUM})},
    {"ENV", "AN ENVELOPE, STARTED BY A TRACK'S NOTES", 3,
     KP({"TRACK", 0, 7, 0, F_TRACK}, {"ATTACK", 0, 127, 0, F_MS}, {"DECAY", 0, 127, 70, F_MS})},
    {"STEP", "ITS OWN 16 VALUES, ONE EACH TIME (SEL: SET THEM)", 3,
     KP({"RATE", 0, 15, 0, F_STEPS}, {"LENGTH", 1, 16, 8, F_NUM}, {"SMOOTH", 0, 100, 0, F_PCT})},
    {"CHAOS", "A RESTLESS LINE THAT NEVER REPEATS", 3,
     KP({"RATE", 0, 127, 70, F_HZ}, {"CHAOS", 0, 100, 80, F_PCT}, {"SMOOTH", 0, 100, 50, F_PCT})},
    {"VELOCITY", "THE VELOCITY OF A TRACK'S LAST NOTE", 2,
     KP({"TRACK", 0, 7, 0, F_TRACK}, {"SMOOTH", 0, 100, 20, F_PCT})},
    {"MIDI CC", "A CONTROLLER FROM MIDI IN (THE MOD WHEEL IS 1)", 2,
     KP({"NUMBER", 0, 127, 1, F_NUM}, {"SMOOTH", 0, 100, 30, F_PCT})},
    {"PRESSURE", "HOW HARD YOU PRESS A KEY YOU HOLD (THE KEYS THAT SENSE IT)", 1,
     KP({"SMOOTH", 0, 100, 30, F_PCT})},
};

modl_t mods[NMOD];
route_t routes[NROUTE];
volatile int16_t mod_out[NMOD];
volatile uint8_t cc_val[128];
volatile uint8_t key_pressure;

/* the offsets the routes add, in each knob's own units (render writes, everyone reads) */
static int16_t off_slot[NSEQ][NSLOT][DP_N], off_track[NSEQ][3], off_glob[2], off_voice[NSEQ][NS], off_mod[NMOD][8];   /* (8-15: the lanes) */
static uint16_t last_dest[NROUTE];

/* rates and times, from the knob (0-127): free waves 0.02 to 20 Hz, times 1 ms to 8 s, both on a curve */
static float hz_inc[128], ms_len[128];

uint32_t mod_bipolar(uint32_t type) { return type == M_LFO || type == M_SH || type == M_STEP || type == M_CHAOS; }

int32_t mod_get(uint32_t m, uint32_t i)
{
    const mod_info_t *mi = &MOD_INFO[mods[m % NMOD].type < M_NTYPES ? mods[m % NMOD].type : 0];
    int32_t v;
    if (i >= mi->np) return 0;
    v = mi->p[i].lo + (int32_t)mods[m % NMOD].p[i];
    return v > mi->p[i].hi ? mi->p[i].hi : v;
}

void mod_set(uint32_t m, uint32_t i, int32_t v)
{
    const mod_info_t *mi = &MOD_INFO[mods[m % NMOD].type < M_NTYPES ? mods[m % NMOD].type : 0];
    if (i >= mi->np) return;
    if (v < mi->p[i].lo) v = mi->p[i].lo;
    if (v > mi->p[i].hi) v = mi->p[i].hi;
    mods[m % NMOD].p[i] = (uint8_t)(v - mi->p[i].lo);
}

static const int8_t STEP_DEF[16] = {100, -50, 50, -100, 75, 0, -75, 25, 100, -25, 50, -50, 0, 75, -100, 25};

void mod_type(uint32_t m, uint32_t type)
{
    modl_t *md = &mods[m % NMOD];
    const mod_info_t *mi = &MOD_INFO[type < M_NTYPES ? type : 0];
    uint32_t i;
    md->type = 0;                                       /* plays as nothing while it changes */
    for (i = 0; i < 8u; i++) md->p[i] = i < mi->np ? (uint8_t)(mi->p[i].def - mi->p[i].lo) : 0u;
    for (i = 0; i < 16u; i++) md->val[i] = STEP_DEF[i];
    md->type = (uint8_t)(type < M_NTYPES ? type : 0);
}

const char *mod_name(uint32_t m, char *b)
{
    char *p = b;
    const char *n = MOD_INFO[mods[m % NMOD].type < M_NTYPES ? mods[m % NMOD].type : 0].name;
    *p++ = (char)('1' + m % NMOD);
    *p++ = ' ';
    while (*n) *p++ = *n++;
    *p = 0;
    return b;
}

static char *put_u(char *b, uint32_t v)
{
    char t[10];
    uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *b++ = t[--n];
    *b = 0;
    return b;
}
static char *put_s(char *b, const char *s) { while (*s) *b++ = *s++; *b = 0; return b; }

static void fmt_hz(char *b, uint32_t r)                 /* "0.05 HZ", "2.5 HZ", "12 HZ" */
{
    uint32_t c = (uint32_t)(hz_inc[r & 127u] * 4410000.0f + 0.5f);   /* hundredths of a hertz */
    if (c < 100u) { b = put_s(b, "0."); if (c < 10u) b = put_s(b, "0"); b = put_u(b, c); }
    else if (c < 1000u) { b = put_u(b, c / 100u); b = put_s(b, "."); b = put_u(b, c / 10u % 10u); }
    else b = put_u(b, (c + 50u) / 100u);
    put_s(b, " HZ");
}

static void fmt_ms(char *b, uint32_t r)                 /* "5 MS", "250 MS", "1.2 S" */
{
    uint32_t ms = (uint32_t)(ms_len[r & 127u] * (1.0f / 44.1f) + 0.5f);
    if (ms < 1000u) { b = put_u(b, ms); put_s(b, " MS"); }
    else { b = put_u(b, ms / 1000u); b = put_s(b, "."); b = put_u(b, ms / 100u % 10u); put_s(b, " S"); }
}

const char *mod_fmt(uint32_t m, uint32_t i, char *b)
{
    const mod_info_t *mi = &MOD_INFO[mods[m % NMOD].type < M_NTYPES ? mods[m % NMOD].type : 0];
    int32_t v = mod_get(m, i);
    b[0] = 0;
    if (i >= mi->np) return b;
    switch (mi->p[i].fmt) {
    case F_SHAPE: put_s(b, SHAPE_NAME[(uint32_t)v % 5u]); break;
    case F_STEPS: put_s(b, SYNC_NAME[(uint32_t)v & 15u]); break;
    case F_RATE: if (mod_get(m, 3)) put_s(b, SYNC_NAME[((uint32_t)v >> 3) & 15u]); else fmt_hz(b, (uint32_t)v); break;
    case F_HZ: fmt_hz(b, (uint32_t)v); break;
    case F_MS: fmt_ms(b, (uint32_t)v); break;
    case F_TRACK: put_u(b, (uint32_t)v + 1u); break;
    case F_ONOFF: put_s(b, v ? "ON" : "OFF"); break;
    case F_PCT: put_s(put_u(b, (uint32_t)v), "%"); break;
    default: put_u(b, (uint32_t)(v < 0 ? 0 : v)); break;
    }
    return b;
}

const char *mod_rate(uint32_t m, char *b)
{
    b[0] = 0;
    switch (mods[m % NMOD].type) {
    case M_LFO: return mod_fmt(m, 1, b);
    case M_SH: case M_STEP: return mod_fmt(m, 0, b);
    case M_CHAOS: return mod_fmt(m, 0, b);
    case M_ENV: case M_VELO: put_s(put_s(b, "TRACK "), ""); put_u(b + 6, (uint32_t)mod_get(m, 0) + 1u); return b;
    case M_CC: put_s(b, "CC "); put_u(b + 3, (uint32_t)mod_get(m, 0)); return b;
    default: return b;
    }
}

/* ---- where a destination is, and how far it goes ---- */
uint32_t slot_index(uint32_t kind, uint32_t i) { return kind == KIND_RH ? i : kind == KIND_PI ? NRH + i : NRH + NPI + i; }
uint16_t dest_slot(uint32_t t, uint32_t si, uint32_t p)
{
#ifdef RECESS
    if (t < NTRACK) return 0;                           /* (the machine's own stacks never play) */
#endif
    return (uint16_t)(0x1000u | DS_TBITS(t) << 8 | (si & 15u) << 4 | (p & 15u));
}
static void dfields(uint32_t d, uint32_t *a, uint32_t *b, uint32_t *c)   /* a destination's fields, by its kind */
{
    *a = (d >> 8) & 15u; *b = (d >> 4) & 15u; *c = d & 15u;
    if (d >> 12 == 1u) *a = DS_T(d);
    else if (d >> 12 == 2u) { *a = (d >> 9) & 7u; *b = (d >> 4) & 31u; }   /* (t << 4: RECESS's 17th too) */
}

static const slot_t *slot_at(uint32_t t, uint32_t si, uint32_t *kind, uint32_t *idx)
{
    *kind = si < NRH ? KIND_RH : si < NRH + NPI ? KIND_PI : KIND_FX;
    *idx = si < NRH ? si : si < NRH + NPI ? si - NRH : si - NRH - NPI;
    return slot_of(t, *kind, *idx);
}

static int16_t *off_of(uint32_t d)
{
    uint32_t a, b, c;
    dfields(d, &a, &b, &c);
    switch (d >> 12) {
    case 1: return a < NSEQ && b < NSLOT && c < DP_N ? &off_slot[a][b][c] : 0;
    case 2: return b < NSEQ && c < 3u && a == 0 ? &off_track[b][c] : 0;
    case 3: return (d & 0xFFFu) < 2u ? &off_glob[d & 0xFFFu] : 0;
    case 4: return (d & 0xFFFu) >> 6 < NSEQ ? &off_voice[(d >> 6) & 63u][d & 63u] : 0;
    case 5: return a == 0 && b < NMOD && c < 8u ? &off_mod[b][c] : 0;
    default: return 0;
    }
}

int dest_range(uint32_t d, int32_t *lo, int32_t *hi)
{
    uint32_t a, b, c;
    dfields(d, &a, &b, &c);
    if (!off_of(d)) return 0;
    switch (d >> 12) {
    case 1: {
        uint32_t kind, idx;
        const slot_t *s = slot_at(a, b, &kind, &idx);
        if (!s->type) return 0;
        if (c < 8u) {
            const mod_info_t *mi = slot_info(kind, s->type);
            if (c >= mi->np) return 0;
            *lo = mi->p[c].lo; *hi = mi->p[c].hi;
            return 1;
        }
        if (c == DP_LINK || c == DP_AMOUNT) {
            if (kind == KIND_FX || idx == 0u) return 0;
            *lo = 0; *hi = c == DP_AMOUNT ? 100 : kind == KIND_RH ? (int32_t)L_RN - 1 : (int32_t)L_PN - 1;
            return 1;
        }
        if (kind != KIND_FX) return 0;
        if (c == DP_WHEN) { *lo = 0; *hi = W_N - 1; return 1; }
        if (c == DP_EVERY) { *lo = 1; *hi = 16; return 1; }
        if (c == DP_CHANCE) { *lo = 0; *hi = 100; return 1; }
        return 0;
    }
    case 2:
        if (c == 0u) { *lo = 1; *hi = MAXSTEP; }
        else if (c == 1u) { *lo = 0; *hi = DIV_N - 1; }   /* (the DIVIDER's places on its knob: 1/4 .. 8) */
        else { *lo = 0; *hi = 1; }
        return 1;
    case 3:
        if (c == 0u) { *lo = 40; *hi = 240; } else { *lo = 0; *hi = 50; }
        return 1;
    case 4: *lo = 0; *hi = 127; return 1;
    case 5: {
        const mod_info_t *mi = &MOD_INFO[mods[b].type < M_NTYPES ? mods[b].type : 0];
        if (c >= mi->np) return 0;
        *lo = mi->p[c].lo; *hi = mi->p[c].hi;
        return 1;
    }
    default: return 0;
    }
}

int32_t dest_set(uint32_t d)
{
    uint32_t a, b, c;
    dfields(d, &a, &b, &c);
    int32_t lo, hi;
    if (!dest_range(d, &lo, &hi)) return 0;
    switch (d >> 12) {
    case 1: {
        uint32_t kind, idx;
        const slot_t *s = slot_at(a, b, &kind, &idx);
        if (c < 8u) return slot_get(s, kind, c);
        if (c == DP_LINK) return kind == KIND_RH ? (int32_t)(s->link % L_RN) : (int32_t)(s->link % L_PN);
        if (c == DP_AMOUNT) return s->amount;
        if (c == DP_WHEN) return s->when % W_N;
        if (c == DP_EVERY) return s->every < 1u ? 1 : s->every;
        return s->chance;
    }
    case 2: return c == 0u ? (int32_t)track_len(b) : c == 1u ? (int32_t)div_pos(TR(b)->div) : TR(b)->mute != 0;
    case 3: return c == 0u ? set.tempo : set.swing;
    case 4: return TR((d >> 6) & 63u)->snd[d & 63u];
    case 5: return mod_get(b, c);
    default: return 0;
    }
}

int32_t live_off(uint32_t d) { const int16_t *o = off_of(d); return o ? *o : 0; }

int32_t dest_live(uint32_t d)
{
    int32_t lo, hi, v;
    if (!dest_range(d, &lo, &hi)) return 0;
    v = dest_set(d) + live_off(d);
    return v < lo ? lo : v > hi ? hi : v;
}

uint32_t dest_routes(uint32_t d)
{
    uint32_t r, n = 0;
    for (r = 0; r < NROUTE; r++) n += routes[r].src && routes[r].dest == d;
    return n;
}

const char *dest_name(uint32_t d, char *b)
{
    static const char *const TW[3] = {"STEPS", "DIVIDER", "MUTE"};
    uint32_t a, bb, c;
    char *p = b;
    dfields(d, &a, &bb, &c);
    int32_t lo, hi;
    *p = 0;
    if (!dest_range(d, &lo, &hi)) { put_s(b, "NOTHING"); return b; }
    switch (d >> 12) {
    case 1: {
        uint32_t kind, idx;
        const slot_t *s = slot_at(a, bb, &kind, &idx);
        const mod_info_t *mi = slot_info(kind, s->type);
        p = a < NTRACK ? put_u(put_s(p, "TRACK "), a + 1u) : put_u(put_s(p, "LANE "), a - NTRACK + 1u);
        p = put_s(put_s(p, " "), mi->name);
        if (c < 8u) put_s(put_s(p, " "), c < mi->np ? mi->p[c].name : "?");
        else put_s(p, c == DP_LINK ? " LINK" : c == DP_AMOUNT ? " LINK AMOUNT" : c == DP_WHEN ? " WHEN" : c == DP_EVERY ? " EVERY" : " CHANCE");
        break;
    }
    case 2: put_s(put_s(put_u(put_s(p, bb < NTRACK ? "TRACK " : "LANE "), bb < NTRACK ? bb + 1u : bb - NTRACK + 1u), " "), TW[c % 3u]); break;
    case 3: put_s(p, c ? "SWING" : "TEMPO"); break;
    case 4: {                                           /* "TRACK 1 FILTER CUTOFF" */
        uint32_t t = (d >> 6) & 63u, i = d & 63u, e = TR(t)->snd[S_ENGINE] < E_N ? TR(t)->snd[S_ENGINE] : 0u, np, k, j;
        const spage_t *pg = t < NTRACK ? sound_pages(e, &np) : lane_pages(&np);
        const char *pn = "SOUND";
        for (k = 0; k < np; k++) for (j = 0; j < 4u; j++) if (pg[k].p[j] == i) { pn = pg[k].name; k = np; break; }
        put_s(put_s(put_s(put_s(put_u(put_s(p, t < NTRACK ? "TRACK " : "LANE "), t < NTRACK ? t + 1u : t - NTRACK + 1u), " "), pn), " "), sound_param(e, i)->name);
        break;
    }
    case 5: {
        char n[16];
        mod_name(bb, n);
        put_s(put_s(put_s(p, n), " "), MOD_INFO[mods[bb].type].p[c].name);
        break;
    }
    default: break;
    }
    return b;
}

/* ---- routes (main loop) ---- */
void route_remove(uint32_t r) { if (r < NROUTE) routes[r].src = 0; }

uint32_t route_count(void)
{
    uint32_t r, n = 0;
    for (r = 0; r < NROUTE; r++) n += routes[r].src != 0;
    return n;
}

int route_ok(const route_t *r)                          /* (whether its knob is there is asked as it plays) */
{
    return r->src <= NMOD && r->via <= NMOD && r->amount >= -100 && r->amount <= 100 && (!r->src || off_of(r->dest));
}

int route_turn(uint32_t src, uint32_t dest, int32_t by)
{
    uint32_t r, fr = NROUTE;
    int32_t lo, hi;
    if (src < 1u || src > NMOD || !dest_range(dest, &lo, &hi)) return -1;
    for (r = 0; r < NROUTE; r++) {
        route_t *rt = &routes[r];
        if (rt->src == src && rt->dest == dest) {
            int32_t a = rt->amount + by;
            a = a < -100 ? -100 : a > 100 ? 100 : a;
            if (a == 0) route_remove(r);
            else rt->amount = (int8_t)a;
            return (int)r;
        }
        if (!rt->src && fr == NROUTE) fr = r;
    }
    if (!by || fr == NROUTE) return -1;
    routes[fr].dest = (uint16_t)dest;
    routes[fr].amount = (int8_t)(by < -100 ? -100 : by > 100 ? 100 : by);
    routes[fr].via = 0;
    routes[fr].src = (uint8_t)src;                     /* last: now it plays */
    return (int)fr;
}

/* ---- what the sequencer and the voice read ---- */
typedef char slots_in_a_row[offsetof(track_t, fx) == offsetof(track_t, rh) + (NRH + NPI) * sizeof(slot_t) ? 1 : -1];

static int where(const slot_t *s, uint32_t *t, uint32_t *si)   /* a slot in tracks[]: its track and place */
{
    uintptr_t b = (uintptr_t)tracks, p = (uintptr_t)s, k = (uintptr_t)kit_slot;
    uint32_t off, in;
    if (p >= k && p < k + sizeof kit_slot) {            /* the drum machine's pool: its owner, a lane */
        uint32_t q = (uint32_t)(p - k) / (uint32_t)sizeof(slot_t), o = kit_own[q];
        if ((uint32_t)(p - k) % (uint32_t)sizeof(slot_t) || o == 0xFFu || (o & 15u) >= NSLOT || (o >> 4) >= NLANE) return 0;
        *t = NTRACK + (o >> 4); *si = o & 15u;
        return 1;
    }
    if (p < b || p >= b + sizeof tracks) return 0;
    off = (uint32_t)(p - b);
    *t = off / (uint32_t)sizeof(track_t);
    in = off % (uint32_t)sizeof(track_t);
    if (in < offsetof(track_t, rh)) return 0;
    in -= (uint32_t)offsetof(track_t, rh);
    if (in % (uint32_t)sizeof(slot_t)) return 0;
    *si = in / (uint32_t)sizeof(slot_t);
    return *si < NSLOT;
}

uint8_t *slot_xtra(const slot_t *s)
{
    static uint8_t none[4];
    uint32_t t, si;
    if (!where(s, &t, &si)) { none[0] = none[1] = none[2] = none[3] = 0; return none; }
    return TR(t)->xtra[si];
}

int32_t slot_live(const slot_t *s, uint32_t kind, uint32_t i)
{
    const mod_info_t *mi = slot_info(kind, s->type);
    uint32_t t, si;
    int32_t v = slot_get(s, kind, i);
    if (i >= mi->np || !where(s, &t, &si)) return v;
    v += off_slot[t][si][i];
    return v < mi->p[i].lo ? mi->p[i].lo : v > mi->p[i].hi ? mi->p[i].hi : v;
}

uint32_t slot_u8_live(const slot_t *s, uint32_t p, uint32_t v, uint32_t lo, uint32_t hi)
{
    uint32_t t, si;
    int32_t x = (int32_t)v;
    if (p < DP_N && where(s, &t, &si)) x += off_slot[t][si][p];
    return x < (int32_t)lo ? lo : x > (int32_t)hi ? hi : (uint32_t)x;
}

static uint8_t vmod[NSEQ];                              /* (a route moves something of its sound this block) */
RAMCODE void voice_live_all(uint32_t t, uint8_t *q)
{
    const uint8_t *snd = t % NSEQ < NTRACK ? tracks[t % NSEQ].snd : lanes[t % NSEQ - NTRACK].snd, *b = 0;   /* (TR's, here) */
    const int16_t *o = off_voice[t % NSEQ];
    uint32_t i, e = snd[S_ENGINE];
    int32_t m = 0;
    if (t < NTRACK && other_how[t] && other_snd[t][S_ENGINE] == e && e < E_N) {   /* MORPH: toward the OTHER (its LFO too) */
        m = (int32_t)snd[S_MORPH] + o[S_MORPH];
        m = m < 0 ? 0 : m > 127 ? 127 : m;
        if (m) b = other_snd[t];
    }
#ifdef RECESS
    if (!b && !vmod[t % NSEQ] && !((uintptr_t)snd & 3u) && !((uintptr_t)q & 3u)) {   /* (most of the time, a lane's: */
        for (i = 0; i < NS / 4u; i++) {                                                 /*  as set, 4 bytes a time) */
            uint32_t w = ((const uint32_t *)snd)[i];
            if (w & 0x80808080u) {                      /* (a byte past 127: as the full way would have it) */
                uint32_t k;
                for (k = 4u * i; k < 4u * i + 4u; k++) q[k] = (uint8_t)(snd[k] > 127u ? 127u : snd[k]);
            } else ((uint32_t *)q)[i] = w;
        }
        return;
    }
#endif
    if (!b && !vmod[t % NSEQ] && !((uintptr_t)snd & 1u) && !((uintptr_t)q & 3u)) {   /* (most of the time: as set; */
        for (i = 0; i < NS / 2u; i++) {                                                 /*  a track's sound: 2-aligned) */
            uint32_t w = ((const uint16_t *)snd)[i];
            if (w & 0x8080u) {                          /* (a byte past 127: as the full way would have it) */
                q[2u * i] = (uint8_t)(snd[2u * i] > 127u ? 127u : snd[2u * i]);
                q[2u * i + 1u] = (uint8_t)(snd[2u * i + 1u] > 127u ? 127u : snd[2u * i + 1u]);
            } else ((uint16_t *)q)[i] = (uint16_t)w;
        }
        return;
    }
    for (i = 0; i < NS; i++) {
        int32_t v = (int32_t)snd[i];
        if (b && i != S_ENGINE && i != S_PRESET && i != S_MORPH)   /* a list switches halfway; the rest in between */
            v = FAR(sound_is_list)(e, i) ? (m >= 64 ? (int32_t)b[i] : v) : v + ((int32_t)b[i] - v) * m / 127;
        v += o[i];
        q[i] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
    }
}

uint32_t voice_live(uint32_t t, uint32_t i)
{
    int32_t v = (int32_t)TR(t % NSEQ)->snd[i % NS] + off_voice[t % NSEQ][i % NS];
    return v < 0 ? 0u : v > 127 ? 127u : (uint32_t)v;
}

/* ---- the modulators (render) ---- */
static float m_ph[NMOD], m_out[NMOD], m_x[NMOD];
static int16_t sh_v[NMOD][16];
static uint32_t m_last[NMOD], m_pos[NMOD];
static uint8_t env_up[NMOD];
static uint8_t hit_now[NTRACK], hit_vel[NTRACK];
static uint32_t mrng = 0x6C8E9CF5u;
static uint32_t mrnd(void) { mrng ^= mrng << 13; mrng ^= mrng >> 17; mrng ^= mrng << 5; return mrng; }

void mod_hit(uint32_t t, uint32_t vel) { if (t < NTRACK) { hit_now[t] = 1u; hit_vel[t] = (uint8_t)(vel > 127u ? 127u : vel); } }

static int32_t mp(uint32_t m, uint32_t i)               /* a modulator's knob, with what modulates it */
{
    const mod_info_t *mi = &MOD_INFO[mods[m].type < M_NTYPES ? mods[m].type : 0];
    int32_t v;
    if (i >= mi->np) return 0;
    v = mod_get(m, i) + off_mod[m][i];
    return v < mi->p[i].lo ? mi->p[i].lo : v > mi->p[i].hi ? mi->p[i].hi : v;
}

static float wave(uint32_t shape, float ph)             /* ph 0..1 > -1..1 */
{
    float s;
    switch (shape) {
    case 1: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case 2: return 2.0f * ph - 1.0f;
    case 3: return 1.0f - 2.0f * ph;
    case 4: return ph < 0.5f ? 1.0f : -1.0f;
    default:                                            /* a sine, as two parabolas */
        s = ph * 2.0f;
        return s < 1.0f ? 4.0f * s * (1.0f - s) : -4.0f * (s - 1.0f) * (2.0f - s);
    }
}

static uint32_t m_n = SLICE;                            /* (this block's frames) */
static float slew(float smooth)                         /* per block of 16 frames (more: as that many 16s) */
{
    float k = 1.0f / (1.0f + smooth * smooth * 0.3f), a = 1.0f - k;
    uint32_t i;
    if (m_n <= SLICE) return k;
    for (i = 2u * SLICE; i <= m_n; i += SLICE) a *= 1.0f - k;
    return 1.0f - a;
}

static uint32_t sample_at(float clk, uint32_t rate)    /* which 1/16..16-bar slot the clock is in */
{
    float q = clk / (float)SYNC_STEPS[rate & 15u];
    return q > 0.0f ? (uint32_t)q : 0u;
}

void mod_block(uint32_t n)
{
    uint32_t m, r, t;
    float clk = seq_clock();
    m_n = n;
    for (m = 0; m < NMOD; m++) {
        float y = m_out[m], tg;
        switch (mods[m].type) {
        case M_LFO: {
            float ph;
            if (mp(m, 3)) {
                float q = clk / (float)SYNC_STEPS[((uint32_t)mp(m, 1) >> 3) & 15u];
                ph = q - (float)(uint32_t)q;
            } else {
                m_ph[m] += hz_inc[mp(m, 1) & 127] * (float)n;
                if (m_ph[m] >= 1.0f) m_ph[m] -= (float)(uint32_t)m_ph[m];
                ph = m_ph[m];
            }
            ph += (float)mp(m, 2) * 0.01f;
            if (ph >= 1.0f) ph -= 1.0f;
            y = wave((uint32_t)mp(m, 0), ph);
            break;
        }
        case M_SH: case M_STEP: {
            uint32_t rate = (uint32_t)mp(m, 0), len = (uint32_t)(mods[m].type == M_SH ? mp(m, 3) : mp(m, 1));
            uint32_t at = sample_at(clk, rate);
            float smooth = (float)(mods[m].type == M_SH ? mp(m, 1) : mp(m, 2));
            if (len < 1u) len = 1u;
            if (at != m_last[m]) {                      /* a new slot */
                m_last[m] = at;
                m_pos[m] = at % len;
                if (mods[m].type == M_SH && mrnd() % 100u >= (uint32_t)mp(m, 2))
                    sh_v[m][m_pos[m]] = (int16_t)((int32_t)(mrnd() & 0xFFFFu) - 32768);
            }
            m_pos[m] %= len;
            tg = mods[m].type == M_SH ? (float)sh_v[m][m_pos[m]] * (1.0f / 32768.0f) : (float)mods[m].val[m_pos[m]] * 0.01f;
            y += (tg - y) * slew(smooth);
            break;
        }
        case M_ENV: {
            uint32_t tr = (uint32_t)mp(m, 0) & 7u;
            if (hit_now[tr]) env_up[m] = 1u;
            if (env_up[m]) {
                y += (float)n / ms_len[mp(m, 1) & 127];
                if (y >= 1.0f) { y = 1.0f; env_up[m] = 0; }
            } else {
                y -= y * (float)n / ms_len[mp(m, 2) & 127];
                if (y < 0.0001f) y = 0.0f;
            }
            break;
        }
        case M_CHAOS: {
            m_ph[m] += hz_inc[mp(m, 0) & 127] * (float)n;
            if (m_ph[m] >= 1.0f) {
                float k = 3.5f + (float)mp(m, 1) * 0.005f;
                m_ph[m] -= (float)(uint32_t)m_ph[m];
                m_x[m] = k * m_x[m] * (1.0f - m_x[m]);
                if (m_x[m] < 0.001f || m_x[m] > 0.999f) m_x[m] = 0.1f + (float)(mrnd() % 800u) * 0.001f;
            }
            y += (2.0f * m_x[m] - 1.0f - y) * slew((float)mp(m, 2));
            break;
        }
        case M_VELO: y += ((float)hit_vel[(uint32_t)mp(m, 0) & 7u] * (1.0f / 127.0f) - y) * slew((float)mp(m, 1)); break;
        case M_CC: y += ((float)cc_val[(uint32_t)mp(m, 0) & 127u] * (1.0f / 127.0f) - y) * slew((float)mp(m, 1)); break;
        case M_PRESS: y += ((float)key_pressure * (1.0f / 127.0f) - y) * slew((float)mp(m, 0)); break;
        default: y = 0.0f; break;
        }
        if (y > 1.0f) y = 1.0f;
        if (y < -1.0f) y = -1.0f;
        m_out[m] = y;
        mod_out[m] = (int16_t)(y * 32767.0f);
    }
    for (t = 0; t < NTRACK; t++) hit_now[t] = 0;

    /* the routes: last block's offsets out, this block's in */
    for (r = 0; r < NROUTE; r++)
        if (last_dest[r]) { int16_t *o = off_of(last_dest[r]); if (o) *o = 0; last_dest[r] = 0; }
    for (t = 0; t < NSEQ; t++) vmod[t] = 0;
    for (r = 0; r < NROUTE; r++) {
        const route_t *rt = &routes[r];
        uint32_t src = rt->src, via = rt->via, dest = rt->dest;
        int32_t v, lo, hi, a = rt->amount;
        int16_t *o;
        if (src < 1u || src > NMOD || !mods[src - 1u].type || !a) continue;
        if (!(o = off_of(dest)) || !dest_range(dest, &lo, &hi)) continue;
        v = mod_out[src - 1u];
        if (via >= 1u && via <= NMOD) {                 /* VIA: its source, 0..1, scales this one */
            int32_t u = mod_out[via - 1u];
            if (mod_bipolar(mods[via - 1u].type)) u = (u + 32767) / 2;
            if (u < 0) u = 0;
            v = v * u / 32767;
        }
        v = v * a * (hi - lo) / 3276700;
        v += *o;
        *o = (int16_t)(v < -32767 ? -32767 : v > 32767 ? 32767 : v);
        last_dest[r] = (uint16_t)dest;
        if (dest >> 12 == 4u) vmod[(dest >> 6) & 63u] = 1u;
    }
}

/* ---- the start ---- */
void mod_init(void)
{
    uint32_t i;
    float hz = 0.02f / 44100.0f, ms = 44.1f;            /* 0.02 Hz as a step per sample; 1 ms in samples */
    for (i = 0; i < 128u; i++) {
        hz_inc[i] = hz; hz *= 1.0558982f;               /* to 20 Hz */
        ms_len[i] = ms; ms *= 1.0733293f;               /* to 8 s */
    }
    for (i = 0; i < NMOD; i++) { m_x[i] = 0.3f + 0.05f * (float)i; m_out[i] = 0.0f; m_last[i] = 0xFFFFFFFFu; }
}

void mod_defaults(void)
{
    uint32_t i;
    static const uint8_t TYPES[NMOD] = {M_LFO, M_LFO, M_SH, M_ENV, M_STEP, M_CHAOS, M_VELO, M_CC};
    for (i = 0; i < NROUTE; i++) routes[i].src = 0;
    for (i = 0; i < NMOD; i++) mod_type(i, TYPES[i]);
    mod_set(1, 0, 1); mod_set(1, 1, 11 * 8);           /* 2: a triangle over 4 bars */
    mod_set(2, 1, 20); mod_set(2, 2, 50);               /* 3: smooth, half locked */
    route_turn(1, 0x4000u | A_CUTOFF, 20);              /* 1 LFO > track 1's cutoff */
    route_turn(2, dest_slot(1, 0, 0), 20);              /* 2 LFO > track 2 EUCLID's pulses */
    route_turn(3, dest_slot(1, 1, 0), 30);              /* 3 S&H > track 2 RANDOM's density */
    route_turn(4, 0x4000u | A_RES, 20);                 /* 4 ENV (track 1's notes) > track 1's resonance */
}
