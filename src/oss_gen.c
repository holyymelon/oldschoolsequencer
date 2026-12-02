/* SPDX-License-Identifier: GPL-3.0-only */
/* GENERATE (HOME): tracks built from the modules, in a style. Each track gets a part (the style's, by its place:
 * TECHNO's track 1 a kick, 2 hats, 3 a bass...), a sound for it, rhythm and pitch modules, FX, its sends. COMPLEXITY:
 * how many modules, and how strange; DENSITY: how many notes. Kept tracks (black keys) stay as they are; with none
 * kept, the key and the shared effects come from the style too. ENDLESS: every few bars one track is built again,
 * in turn.
 * FREE (HOME), a track at a time: SKIP plays without its STEPS modules (its written steps), its stacks filled in the
 * style where they have nothing else; WRITE writes it new steps every few bars, in the key and the style.
 * The drum machine's track is built as its lanes: each by its drum, in the style (a kick by MAPS in IDM, four on the
 * floor in TECHNO...), from the kit's shared pool, the main parts first.
 * Main loop only: the render may be playing (each slot changes through slot_type, silent while it does). */
#include "oss_eng.h"

gen_t gen;
const char *const STYLE_NAME[GS_N] = {"RANDOM", "AMBIENT", "IDM", "TECHNO", "ACID"};
const char *const PART_NAME[PART_N] = {"KICK", "HAT", "SNARE", "PERC", "KIT", "BASS", "ACID", "LEAD", "PAD", "BELL", "STAB"};
const char *const FREE_NAME[FREE_N] = {"OFF", "SKIP", "WRITE"};
const uint8_t ENDLESS_BARS[ENDLESS_N] = {0, 4, 8, 16, 32};
const uint8_t EVERY_BARS[EVERY_N] = {1, 2, 4, 8, 16, 32};
char gen_said[40];
volatile uint32_t gen_n;

static const uint8_t PARTS[GS_N][NTRACK] = {
    {PART_KICK, PART_HAT, PART_BASS, PART_BELL, PART_SNARE, PART_PAD, PART_LEAD, PART_PERC},   /* (RANDOM: shuffled) */
    {PART_PAD, PART_BELL, PART_BASS, PART_LEAD, PART_PAD, PART_BELL, PART_PERC, PART_STAB},   /* AMBIENT */
    {PART_KIT, PART_BELL, PART_BASS, PART_PERC, PART_PAD, PART_LEAD, PART_HAT, PART_STAB},    /* IDM */
    {PART_KICK, PART_HAT, PART_BASS, PART_SNARE, PART_PERC, PART_STAB, PART_PAD, PART_BELL},  /* TECHNO */
    {PART_KICK, PART_HAT, PART_ACID, PART_SNARE, PART_PERC, PART_PAD, PART_BELL, PART_LEAD},  /* ACID */
};

void gen_defaults(void)
{
    uint32_t t;
    gen.style = GS_TECHNO; gen.complexity = 50; gen.density = 50; gen.endless = 0; gen.lock = 0; gen.next = 0;
    for (t = 0; t < NTRACK; t++) { gen.free[t] = FREE_OFF; gen.every[t] = 2u; gen.part[t] = PARTS[GS_TECHNO][t]; }
}
uint32_t gen_part(uint32_t t) { return gen.part[t % NTRACK] < PART_N ? gen.part[t % NTRACK] : PARTS[gen.style % GS_N][t % NTRACK]; }

/* ---- dice ---- */
static uint32_t rn(uint32_t n) { return n ? urnd() % n : 0u; }
static int32_t rr(int32_t lo, int32_t hi) { return hi > lo ? lo + (int32_t)rn((uint32_t)(hi - lo + 1)) : lo; }
static int32_t dens(int32_t v)                          /* a density, as DENSITY scales it (50: as given) */
{
    int32_t d = v * (40 + (int32_t)gen.density * 12 / 10) / 100;
    return d < 0 ? 0 : d > 100 ? 100 : d;
}
static int cx(int32_t over) { return (int32_t)gen.complexity > over + rr(-10, 10); }   /* COMPLEXITY above about this */

/* ---- putting modules in: the next empty slot of the stack ---- */
static uint32_t T, MASK;                                /* the track being built; what may change (B_*) */
enum { B_SOUND = 1, B_RH = 2, B_PI = 4, B_FX = 8 };
static slot_t *put(uint32_t kind, uint32_t type)
{
    int i;
    if (!(MASK & (kind == KIND_RH ? B_RH : kind == KIND_PI ? B_PI : B_FX))) return 0;
    if ((i = slot_add(T, kind)) < 0) return 0;
    slot_type(T, kind, (uint32_t)i, type);
    return slot_of(T, kind, (uint32_t)i);
}
static void kn(slot_t *s, uint32_t kind, uint32_t i, int32_t v) { if (s) slot_set(s, kind, i, v); }
static void set_link(slot_t *s, uint32_t l) { if (s) s->link = (uint8_t)l; }
static void feel(slot_t *s, uint32_t x, uint32_t v) { if (s) slot_xtra(s)[x] = (uint8_t)v; }
static void sound(const char *a, const char *b, const char *c)   /* one of these, and the sends as the part has them */
{
    const char *n = c && rn(3) == 2u ? c : b && rn(2) ? b : a;
    uint8_t *q = TR(T)->snd;
    if (!(MASK & B_SOUND)) return;
    sound_preset(q, sound_preset_of(n));
    if (set.ntracks > 4u) q[S_LEVEL] = (uint8_t)(q[S_LEVEL] * 4u / 5u);   /* (more tracks: each a little quieter) */
}
static void sends(int32_t d, int32_t r, int32_t c)
{
    uint8_t *q = TR(T)->snd;
    if (!(MASK & B_SOUND)) return;
    q[S_DELAY] = (uint8_t)(d < 0 ? 0 : d > 127 ? 127 : d);
    q[S_REVERB] = (uint8_t)(r < 0 ? 0 : r > 127 ? 127 : r);
    q[S_CHORUS] = (uint8_t)(c < 0 ? 0 : c > 127 ? 127 : c);
}
static slot_t *euclid(int32_t pulses, int32_t steps, int32_t rot)
{
    slot_t *s = put(KIND_RH, R_EUCLID);
    kn(s, KIND_RH, 0, pulses); kn(s, KIND_RH, 1, steps); kn(s, KIND_RH, 2, rot);
    return s;
}
static slot_t *random_rh(int32_t density, int32_t lock, int32_t beats)
{
    slot_t *s = put(KIND_RH, R_RANDOM);
    kn(s, KIND_RH, 0, dens(density)); kn(s, KIND_RH, 1, lock); kn(s, KIND_RH, 2, beats);
    return s;
}
static slot_t *maps(int32_t drum, int32_t density)
{
    slot_t *s = put(KIND_RH, R_MAPS);
    kn(s, KIND_RH, 0, rr(0, 100)); kn(s, KIND_RH, 1, rr(0, gen.complexity)); kn(s, KIND_RH, 2, drum); kn(s, KIND_RH, 3, dens(density));
    return s;
}
static slot_t *range(uint32_t type, int32_t lo, int32_t hi)   /* a pitch module with LOW and HIGH */
{
    slot_t *s = put(KIND_PI, type);
    uint32_t a = type == P_RANDOM ? 0u : 2u;
    kn(s, KIND_PI, a, lo); kn(s, KIND_PI, a + 1u, hi);
    return s;
}
static void in_key(void) { put(KIND_FX, F_SCALE); }     /* (its ROOT and SCALE: the key's) */

/* ---- the parts ---- */
static void build_part(uint32_t part, uint32_t style)
{
    int32_t r = (int32_t)(set.key_root % 12u);
    slot_t *s;
    switch (part) {
    case PART_KICK:
        sound(style == GS_TECHNO || style == GS_ACID ? "KICK 909" : "KICK 808", 0, 0);
        sends(0, 8, 0);
        if (style == GS_IDM) maps(0, 60);
        else if (style == GS_AMBIENT) euclid(rr(1, 3), 16, 0);
        else euclid(4, 16, 0);
        if (style != GS_AMBIENT && cx(55)) { s = random_rh(8, 90, 60); set_link(s, L_OR); feel(s, XR_VELO, (uint32_t)(int8_t)-30); }
        break;
    case PART_HAT:
        sound("CLOSED HAT", style == GS_ACID || style == GS_TECHNO ? "OPEN HAT" : 0, 0);
        sends(style == GS_AMBIENT ? 40 : 10, style == GS_AMBIENT ? 70 : 15, 0);
        if (style == GS_TECHNO) { euclid(4, 16, 2); if (cx(40)) set_link(random_rh(30, 70, 0), L_OR); }
        else if (style == GS_ACID) euclid(dens(rr(8, 12)) > 16 ? 16 : rr(8, 12), 16, 0);
        else if (style == GS_IDM) { s = put(KIND_RH, rn(2) ? R_TURING : R_BYTES); kn(s, KIND_RH, s && s->type == R_TURING ? 2u : 3u, dens(50)); }
        else random_rh(15, 50, 30);
        if (cx(45)) { s = put(KIND_FX, F_RATCHET); kn(s, KIND_FX, 0, rr(2, 4)); kn(s, KIND_FX, 1, 15 + (int32_t)gen.complexity / 4); }
        if (cx(30)) put(KIND_FX, F_HUMAN);
        break;
    case PART_SNARE:
        sound(rn(2) ? "CLAP" : "SNARE", 0, 0);
        sends(style == GS_AMBIENT ? 50 : 0, style == GS_AMBIENT ? 90 : 30, 0);
        if (style == GS_IDM) maps(1, 55);
        else if (style == GS_AMBIENT) euclid(1, 16, rr(8, 12));
        else euclid(2, 16, 4);
        if (cx(60)) { s = put(KIND_FX, F_GHOSTS); kn(s, KIND_FX, 0, 10 + (int32_t)gen.complexity / 5); }
        break;
    case PART_PERC:
        sound("TOM", 0, 0);
        sends(style == GS_IDM || style == GS_AMBIENT ? 60 : 20, 40, 0);
        if (style == GS_IDM && cx(40)) { s = put(KIND_RH, R_CELLS); kn(s, KIND_RH, 0, rr(30, 225)); }
        else euclid(rr(3, 5), rr(0, 1) ? 16 : rr(7, 13), rr(0, 7));
        range(P_RANDOM, 43 + r, 55 + r);
        if (style == GS_IDM || style == GS_AMBIENT) { s = put(KIND_FX, F_ECHO); kn(s, KIND_FX, 3, rn(2) ? 7 : -5); }
        break;
    case PART_KIT:
        sound("KIT", 0, 0);
        sends(20, 25, 0);
        maps(3, 55);
        if (cx(40)) { s = put(KIND_FX, F_RATCHET); kn(s, KIND_FX, 0, rr(2, 3)); kn(s, KIND_FX, 1, 10 + (int32_t)gen.complexity / 5); }
        if (cx(70)) put(KIND_FX, F_HUMAN);
        break;
    case PART_BASS:
        sound(style == GS_AMBIENT ? "SUB" : "FM BASS", "BASS", style == GS_IDM ? "WOBBLE" : 0);
        sends(10, style == GS_AMBIENT ? 40 : 5, 0);
        if (style == GS_AMBIENT) { s = euclid(rr(1, 2), 16, 0); feel(s, XR_LENGTH, 7); }
        else if (rn(2)) euclid(dens(rr(4, 7)), 16, rr(0, 3));
        else random_rh(45, 85, 40);
        if (cx(50) && style != GS_AMBIENT) set_link(random_rh(15, 80, 0), rn(2) ? L_XOR : L_OR);
        if (style == GS_IDM && cx(40)) { s = range(P_TURING, 31 + r, 50 + r); kn(s, KIND_PI, 1, rr(60, 90)); }
        else if (cx(35)) { s = range(P_TURING, 36 + r, 48 + r); kn(s, KIND_PI, 1, rr(75, 95)); }
        else { s = range(P_RANDOM, 36 + r, 43 + r); kn(s, KIND_PI, 2, 90); }
        in_key();
        if (cx(65)) { s = put(KIND_FX, F_GHOSTS); kn(s, KIND_FX, 2, -1); }
        break;
    case PART_ACID:
        sound("ACID", 0, 0);
        sends(35, 10, 0);
        random_rh(65, 85, 30);
        if (cx(50)) set_link(put(KIND_RH, R_TURING), L_OR);
        s = range(P_TURING, 36 + r, 55 + r); kn(s, KIND_PI, 1, rr(70, 95));
        in_key();
        if (cx(35)) { s = put(KIND_FX, F_CONNECT); kn(s, KIND_FX, 0, rr(25, 60)); }
        if (cx(60)) put(KIND_FX, F_DYNAMIC);
        break;
    case PART_LEAD:
        if (style == GS_AMBIENT) sound("VOX", "BOWED", "GLASS"); else sound("LEAD", "BRASS", 0);
        sends(55, 50, 20);
        euclid(dens(rr(3, 6)), 16, rr(0, 7));
        if (cx(55)) set_link(random_rh(20, 60, 0), L_XOR);
        if (style == GS_IDM && cx(45)) range(P_CHAOS, 55 + r, 79 + r);
        else { s = range(P_DRUNK, 60 + r, 79 + r); kn(s, KIND_PI, 0, rr(1, 4)); }
        in_key();
        if (cx(30)) { s = put(KIND_FX, F_ECHO); kn(s, KIND_FX, 1, rr(2, 4)); }
        break;
    case PART_PAD:
        if (style == GS_AMBIENT) sound("HALO", "GLASS PAD", "HOVER"); else sound("PAD", style == GS_IDM ? "GLASS" : 0, 0);
        sends(30, 100, 60);
        s = euclid(rr(1, 2), 16, 0); feel(s, XR_LENGTH, 7);
        s = put(KIND_PI, P_CHORDS);
        kn(s, KIND_PI, 0, rr(0, 7)); kn(s, KIND_PI, 1, rr(1, 2)); kn(s, KIND_PI, 2, rr(0, 3)); kn(s, KIND_PI, 4, 3 + rr(0, 1));
        if (cx(60)) { s = put(KIND_FX, F_STRUM); }
        break;
    case PART_BELL:
        if (style == GS_AMBIENT) sound("BOWL", "CHIMES", "BELL"); else sound("E.PIANO", style == GS_IDM ? "MARIMBA" : "BELL", "GLASS");
        sends(60, 70, 20);
        if (cx(40)) { s = put(KIND_RH, R_TURING); kn(s, KIND_RH, 2, dens(35)); }
        else euclid(dens(rr(3, 7)), 16, rr(0, 5));
        if (cx(50)) { s = put(KIND_PI, P_ENDLESS); kn(s, KIND_PI, 0, rr(0, 127)); kn(s, KIND_PI, 2, 64 + r); }
        else range(P_RANDOM, 60 + r, 84 + r);
        in_key();
        if (cx(25)) put(KIND_FX, F_ECHO);
        break;
    default:                                            /* STAB */
        sound("E.PIANO", "CLAV", "ORGAN");
        sends(50, 40, 30);
        euclid(3, rr(0, 1) ? 8 : 16, rr(0, 3));
        s = put(KIND_PI, P_CHORDS); kn(s, KIND_PI, 2, rr(0, 2)); kn(s, KIND_PI, 4, 4);
        if (cx(55)) put(KIND_FX, F_HUMAN);
        break;
    }
    if (cx(80)) {                                       /* the strange end: it changes itself as it goes */
        uint32_t m = part <= PART_KIT ? F_ERODE : rn(2) ? F_MUTATE : F_WARP;
        put(KIND_FX, m);
    }
}

/* ---- the drum machine: each lane by its drum ---- */
static void build_lane(uint32_t l, uint32_t style, uint32_t order)
{
    uint32_t drum = lanes[l].snd[D_DRUM], k, idm = style == GS_IDM, amb = style == GS_AMBIENT, four = style == GS_TECHNO || style == GS_ACID;
    slot_t *s;
    T = NTRACK + l; MASK = B_RH | B_PI | B_FX;
    for (k = 0; k < NFX; k++) slot_type(T, KIND_FX, k, 0);
    for (k = 0; k < NPI; k++) slot_type(T, KIND_PI, k, 0);
    for (k = 0; k < NRH; k++) slot_type(T, KIND_RH, k, 0);
    lanes[l].mute = 0; lanes[l].div = 1u;
    lanes[l].len = (uint8_t)(idm && order >= 2u && cx(35) ? rr(11, 15) : 16);   /* (IDM: some lanes their own length) */
    switch (drum) {
    case DR_KICK:
        if (idm) maps(0, 60);
        else if (amb) euclid(rr(1, 3), 16, 0);
        else euclid(4, 16, 0);
        if (!amb && cx(55)) { s = random_rh(8, 90, 60); set_link(s, L_OR); feel(s, XR_VELO, (uint32_t)(int8_t)-30); }
        break;
    case DR_SNARE: case DR_CLAP:
        if (idm) maps(1, 55);
        else if (amb) euclid(1, 16, rr(8, 12));
        else euclid(2, 16, 4);
        if (cx(60)) { s = put(KIND_FX, F_GHOSTS); kn(s, KIND_FX, 0, 10 + (int32_t)gen.complexity / 5); }
        break;
    case DR_HAT:
        if (four) { euclid(style == GS_ACID ? rr(8, 12) : 4, 16, 2); if (cx(40)) set_link(random_rh(30, 70, 0), L_OR); }
        else if (idm) { s = put(KIND_RH, rn(2) ? R_TURING : R_BYTES); kn(s, KIND_RH, s && s->type == R_TURING ? 2u : 3u, dens(50)); }
        else random_rh(15, 50, 30);
        if (cx(45)) { s = put(KIND_FX, F_RATCHET); kn(s, KIND_FX, 0, rr(2, 4)); kn(s, KIND_FX, 1, 15 + (int32_t)gen.complexity / 4); }
        if (cx(30)) put(KIND_FX, F_HUMAN);
        break;
    case DR_OHAT: case DR_CYMBAL:
        if (four) euclid(4, 16, 2);
        else if (amb) random_rh(6, 60, 0);
        else random_rh(12, 60, 20);
        break;
    default:                                            /* toms, rim, cowbell, blips, metal: the color */
        if (order >= 4u && !cx(20 + (int32_t)order * 8)) { put(KIND_RH, R_STEPS); break; }   /* (quieter: its steps, as written) */
        if (idm && cx(40)) { s = put(KIND_RH, R_CELLS); kn(s, KIND_RH, 0, rr(30, 225)); }
        else euclid(rr(2, 5), rn(2) ? 16 : rr(7, 13), rr(0, 7));
        if ((idm || amb) && cx(45)) { s = range(P_RANDOM, 43, 55); kn(s, KIND_PI, 2, rr(40, 90)); }   /* (tuned: melodic toms, blips) */
        if ((idm || amb) && cx(55)) { s = put(KIND_FX, F_ECHO); kn(s, KIND_FX, 3, rn(2) ? 7 : -5); }
        break;
    }
    if (cx(85)) put(KIND_FX, F_ERODE);                  /* (the strange end: it wears away) */
}
static void build_kit(uint32_t style)                   /* every lane: the kick, snares, hats first (the pool is shared) */
{
    static const uint8_t RANK[DR_N] = {0, 1, 2, 1, 4, 9, 3, 5, 5, 4, 5, 5};
    uint8_t ord[NLANE];
    uint32_t i, j;
    for (i = 0; i < NLANE; i++) ord[i] = (uint8_t)i;
    for (i = 1; i < NLANE; i++)                         /* (by rank: a stable insertion sort) */
        for (j = i; j > 0u && RANK[lanes[ord[j]].snd[D_DRUM] % DR_N] < RANK[lanes[ord[j - 1u]].snd[D_DRUM] % DR_N]; j--) {
            uint8_t q = ord[j]; ord[j] = ord[j - 1u]; ord[j - 1u] = q;
        }
    for (i = 0; i < NLANE; i++) build_lane(ord[i], style, i);
}

static void build(uint32_t t, uint32_t part, uint32_t style, uint32_t mask)
{
    uint32_t k;
    if (t % NTRACK == kit_track() && mask == (B_SOUND | B_RH | B_PI | B_FX)) {   /* the drum machine: its lanes */
        build_kit(style);
        gen.part[t % NTRACK] = PART_KIT;
        return;
    }
    T = t % NTRACK; MASK = mask;
    if (mask & B_RH) for (k = 0; k < NRH; k++) slot_type(T, KIND_RH, k, 0);
    if (mask & B_PI) for (k = 0; k < NPI; k++) slot_type(T, KIND_PI, k, 0);
    if (mask & B_FX) for (k = 0; k < NFX; k++) slot_type(T, KIND_FX, k, 0);
    if (mask == (B_SOUND | B_RH | B_PI | B_FX)) {
        if (!(tracks[T].dest & 3u)) tracks[T].dest = DEST_VOICE;   /* (MIDI stays MIDI) */
        tracks[T].mute = 0;
        if (tracks[T].len < 1u || tracks[T].len > 32u) tracks[T].len = 16u;
        gen.part[T] = (uint8_t)part;
        trk_lock[T] = KY_KEY;                           /* (a part from new: in the key) */
    }
    build_part(part, style);
}

static void style_world(uint32_t style)                 /* none kept: the key and the shared effects, in the style */
{
    static const uint8_t MOODS[GS_N][4] = {{1, 2, 3, 5}, {5, 7, 3, 1}, {3, 5, 8, 1}, {2, 3, 4, 2}, {2, 4, 2, 4}};
    set.key_root = (uint8_t)rn(12);
    set.mood = MOODS[style][rn(4)];
    fx_defaults();
    switch (style) {
    case GS_AMBIENT: fxs[X_RDECAY] = 72; fxs[X_RSIZE] = 90; fxs[X_DTIME] = 7; fxs[X_DFEED] = 55; fxs[X_WASH] = 50; fxs[X_RMOTION] = 70; break;
    case GS_IDM: fxs[X_DTIME] = (uint8_t)rr(1, 6); fxs[X_DFEED] = 40; fxs[X_RDECAY] = 55; fxs[X_RMOTION] = 70; break;
    case GS_TECHNO: fxs[X_RDECAY] = 40; fxs[X_DTIME] = 7; fxs[X_DFEED] = 35; fxs[X_WASH] = 15; break;
    case GS_ACID: fxs[X_RDECAY] = 35; fxs[X_DTIME] = 7; fxs[X_DFEED] = 45; break;
    default: fxs[X_DTIME] = (uint8_t)rr(2, 10); fxs[X_RDECAY] = (uint8_t)rr(30, 75); break;
    }
}

static uint32_t style_of(uint32_t t)                    /* RANDOM: a style for each track */
{
    (void)t;
    return gen.style % GS_N == GS_RANDOM ? 1u + rn(GS_N - 1u) : gen.style % GS_N;
}

void gen_build_all(void)
{
    uint32_t t, n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, style = gen.style % GS_N;
    uint8_t parts[NTRACK];
    for (t = 0; t < NTRACK; t++) parts[t] = PARTS[style][t];
    if (style == GS_RANDOM)                             /* shuffled, the first one rhythmic */
        for (t = NTRACK - 1u; t > 0u; t--) { uint32_t j = rn(t + 1u); uint8_t q = parts[t]; parts[t] = parts[j]; parts[j] = q; }
    if (!(gen.lock & ((1u << n) - 1u))) style_world(style == GS_RANDOM ? 1u + rn(GS_N - 1u) : style);
    for (t = 0; t < n; t++) if (!(gen.lock >> t & 1u)) build(t, parts[t], style_of(t), B_SOUND | B_RH | B_PI | B_FX);
    seq_preview();
    gen_n = gen_n + 1u;
}

void gen_build(uint32_t t)
{
    build(t, gen_part(t), style_of(t), B_SOUND | B_RH | B_PI | B_FX);
    seq_preview();
}

/* ---- FREE ---- */
static int has_other(uint32_t t, uint32_t kind)         /* a module there that is not STEPS */
{
    uint32_t k, n = stack_size(kind), steps = kind == KIND_RH ? R_STEPS : P_STEPS;
    for (k = 0; k < n; k++) { uint32_t ty = slot_of(t, kind, k)->type; if (ty && ty != steps) return 1; }
    return 0;
}
static void has_steps(uint32_t t, uint32_t kind)        /* STEPS in the stack (WRITE plays through it) */
{
    uint32_t k, n = stack_size(kind), steps = kind == KIND_RH ? R_STEPS : P_STEPS;
    int i;
    for (k = 0; k < n; k++) if (slot_of(t, kind, k)->type == steps) return;
    if ((i = slot_add(t, kind)) < 0) i = 0;             /* (full: the first slot takes it) */
    slot_type(t, kind, (uint32_t)i, steps);
}
static int melodic(uint32_t part) { return part >= PART_BASS || part == PART_PERC; }
void gen_free(uint32_t t, uint32_t mode)
{
    uint32_t part = gen_part(t), mask = 0;
    t %= NTRACK;
    if (t == kit_track()) { gen.free[t] = FREE_OFF; return; }   /* (the drum machine: its lanes play their own) */
    gen.free[t] = (uint8_t)(mode % FREE_N);
    if (mode == FREE_SKIP) {                            /* where a stack has only STEPS: modules in the style */
        if (!has_other(t, KIND_RH)) mask |= B_RH;
        if (melodic(part) && !has_other(t, KIND_PI)) mask |= B_PI;
        if (mask) { T = t; MASK = mask; build_part(part, style_of(t)); }   /* (added after what's there, nothing taken away) */
    } else if (mode == FREE_WRITE) { has_steps(t, KIND_RH); has_steps(t, KIND_PI); gen_write(t); }
    seq_preview();
}

void gen_write(uint32_t t)                              /* new steps, in the key and the part */
{
    track_t *tr = &tracks[t % NTRACK];
    uint32_t part = gen_part(t), len = tr->len < 1u ? 16u : tr->len > MAXSTEP ? MAXSTEP : tr->len, st, root = set.key_root % 12u;
    int32_t lo, span, prob, cur;
    switch (part) {
    case PART_BASS: case PART_ACID: lo = 36; span = part == PART_ACID ? 19 : 12; prob = part == PART_ACID ? 65 : 45; break;
    case PART_PAD: lo = 55; span = 12; prob = 12; break;
    case PART_BELL: case PART_STAB: lo = 60; span = 24; prob = 35; break;
    case PART_LEAD: lo = 60; span = 19; prob = 40; break;
    case PART_KICK: case PART_SNARE: case PART_HAT: case PART_PERC: case PART_KIT: lo = 48; span = 0; prob = 40; break;
    default: lo = 48; span = 24; prob = 40; break;
    }
    prob = dens(prob);
    cur = lo + span / 2;
    for (st = 0; st < len; st++) {
        int32_t p = prob + (st % 4u == 0u ? 20 : st % 2u ? -10 : 0);
        if ((int32_t)rn(100) >= p) { tr->note[st] = REST; continue; }
        if (part == PART_KIT) { static const uint8_t K[4] = {48, 50, 54, 54}; cur = K[st % 4u == 0u ? 0u : st % 8u == 4u ? 1u : 2u + rn(2)]; }
        else if (span) {                                /* a walk, mostly steps, sometimes a leap */
            cur += rn(4) ? rr(-3, 3) : rr(-span / 2, span / 2);
            while (cur < lo) cur += 12;
            while (cur > lo + span) cur -= 12;
        }
        tr->note[st] = (uint8_t)(span ? quantize((uint32_t)cur + root, root, set.mood) : (uint32_t)cur);
        tr->vel[st] = (uint8_t)(st % 4u == 0u ? rr(105, 120) : rr(75, 105));
        tr->gate[st] = (uint8_t)(part == PART_PAD ? 16 : part == PART_ACID ? rr(4, 12) : rr(5, 10));
        tr->flags[st] = (uint8_t)(part == PART_ACID && !rn(5) ? ST_SLIDE : 0u);
    }
    seq_preview();
}

/* ---- every bar, from the main loop: ENDLESS, and FREE's WRITE ---- */
void gen_poll(void)
{
    static uint32_t last = 0xFFFFFFFFu;
    uint32_t bar = eng_tick / 16u, t, n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks;
    if (!running) { last = 0xFFFFFFFFu; return; }
    if (last == 0xFFFFFFFFu) { last = bar; return; }
    if (bar == last) return;
    last = bar;
    for (t = 0; t < n; t++)
        if (gen.free[t] == FREE_WRITE && t != kit_track() && bar % EVERY_BARS[gen.every[t] % EVERY_N] == 0u) gen_write(t);
    if (gen.endless % ENDLESS_N && bar % ENDLESS_BARS[gen.endless % ENDLESS_N] == 0u) {   /* one track again, in turn */
        uint32_t k;
        for (k = 0; k < n; k++) {
            t = (gen.next + k) % n;
            if (!(gen.lock >> t & 1u)) break;
        }
        if (k < n) {
            char *p = gen_said;
            const char *q = "BUILT AGAIN: TRACK ";
            gen_build(t);
            gen.next = (uint8_t)((t + 1u) % n);
            while (*q) *p++ = *q++;
            *p++ = (char)('1' + t);
            *p++ = ' ';
            for (q = PART_NAME[gen_part(t)]; *q; ) *p++ = *q++;
            *p = 0;
            gen_n = gen_n + 1u;
        }
    }
}
