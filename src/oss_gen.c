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
const char *const STYLE_NAME[GS_N] = {"RANDOM", "AMBIENT", "IDM", "TECHNO", "ACID", "DUB TECHNO", "BREAKS", "HOUSE", "LO-FI",
#ifndef RECESS
    "GARAGE", "DOWNTEMPO", "ARCADE",
#endif
};
#ifdef RECESS
const char *const PART_NAME[PART_N] = {"KICK", "HAT", "SNARE", "PERC", "KIT", "BASS", "ACID", "LEAD", "PAD", "BELL", "STAB"};
#else
const char *const PART_NAME[PART_N] = {"KICK", "DRUMS", "SNARE", "PERC", "LANES", "BASS", "ACID", "LEAD", "PAD", "BELL", "STAB"};
#endif
const char *const FREE_NAME[FREE_N] = {"OFF", "SKIP", "WRITE"};
const uint8_t ENDLESS_BARS[ENDLESS_N] = {0, 4, 8, 16, 32};
const uint8_t EVERY_BARS[EVERY_N] = {1, 2, 4, 8, 16, 32};
char gen_said[40];
volatile uint32_t gen_n;

#ifdef RECESS
static const uint8_t PARTS[GS_N][8] = {
    {PART_KICK, PART_HAT, PART_BASS, PART_BELL, PART_SNARE, PART_PAD, PART_LEAD, PART_PERC},   /* (RANDOM: shuffled) */
    {PART_PAD, PART_BELL, PART_BASS, PART_LEAD, PART_PAD, PART_BELL, PART_PERC, PART_STAB},   /* AMBIENT */
    {PART_KIT, PART_BELL, PART_BASS, PART_PERC, PART_PAD, PART_LEAD, PART_HAT, PART_STAB},    /* IDM */
    {PART_KICK, PART_HAT, PART_BASS, PART_SNARE, PART_PERC, PART_STAB, PART_PAD, PART_BELL},  /* TECHNO */
    {PART_KICK, PART_HAT, PART_ACID, PART_SNARE, PART_PERC, PART_PAD, PART_BELL, PART_LEAD},  /* ACID */
    {PART_KICK, PART_HAT, PART_BASS, PART_STAB, PART_PAD, PART_PERC, PART_SNARE, PART_BELL},  /* DUB TECHNO */
    {PART_KIT, PART_BASS, PART_PAD, PART_STAB, PART_LEAD, PART_BELL, PART_PERC, PART_HAT},    /* BREAKS */
    {PART_KICK, PART_HAT, PART_BASS, PART_STAB, PART_SNARE, PART_PAD, PART_PERC, PART_BELL},  /* HOUSE */
    {PART_KIT, PART_STAB, PART_BASS, PART_PAD, PART_BELL, PART_LEAD, PART_PERC, PART_HAT},    /* LO-FI */
};
uint32_t gen_style_part(uint32_t style, uint32_t t) { return PARTS[style % GS_N][t % 8u]; }
#endif

void gen_defaults(void)
{
    uint32_t t;
#ifndef RECESS
    gen_tracks = NTRACK; gen_mine = 0; gen_change = 3u; dice_snd = 0; mv_off = 0;   /* (TRACKS: all 8; CHANGE 16 bars; DICE's
                                                         * SOUND off; MOVING: nothing held still) */
#endif
    gen.style = GS_TECHNO; gen.complexity = 50; gen.density = 50; gen.endless = 0; gen.lock = 0; gen.next = 0;
#ifdef RECESS
    for (t = 0; t < NTRACK; t++) { gen.free[t] = FREE_OFF; gen.every[t] = 2u; gen.part[t] = PARTS[GS_TECHNO][t]; }
#else
    for (t = 0; t < NTRACK; t++) { gen.free[t] = FREE_OFF; gen.every[t] = 2u; gen.part[t] = PART_N; }   /* (none yet: GENERATE's) */
    for (t = 0; t < NTRACK * WR_N; t++) wr_raw[t / WR_N][t % WR_N] = 0;   /* (SEQ > WRITE: as new) */
#endif
}
#ifdef RECESS
uint32_t gen_part(uint32_t t) { return gen.part[t % NTRACK] < PART_N ? gen.part[t % NTRACK] : PARTS[gen.style % GS_N][t % NTRACK]; }
#else
uint32_t gen_part(uint32_t t) { return gen.part[t % NTRACK] < PART_N ? gen.part[t % NTRACK] : PART_LEAD; }   /* (none: a lead's) */
#endif
#ifndef RECESS
static void amb_tracks(uint32_t n, uint32_t *lt, uint32_t *pt)   /* AMBIENT: LANES on the first track not kept (or LANES kept
                                                         * where they are), the pad on the next; NTRACK: none */
{
    uint32_t k = kit_track(), t;
    *lt = *pt = NTRACK;
    if (k < n && gen.lock >> k & 1u) *lt = k;
    else for (t = 0; t < n && *lt == NTRACK; t++) if (!(gen.lock >> t & 1u)) *lt = t;
    for (t = 0; t < n && *pt == NTRACK; t++) if (t != *lt && !(gen.lock >> t & 1u)) *pt = t;
}
uint32_t gen_plan(uint32_t t, uint32_t style);
#else
uint32_t gen_part_shown(uint32_t t) { return gen_part(t); }
#endif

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
static uint32_t sound(const char *a, const char *b, const char *c)   /* one of these (which: 0-2), and the sends as the part
                                                         * has them */
{
    uint32_t i = c && rn(3) == 2u ? 2u : b && rn(2) ? 1u : 0u;
    uint8_t *q = TR(T)->snd;
    if (!(MASK & B_SOUND)) return i;
    sound_preset(q, sound_preset_of(i == 2u ? c : i ? b : a));
    if (set.ntracks > 4u) q[S_LEVEL] = (uint8_t)(q[S_LEVEL] * 4u / 5u);   /* (more tracks: each a little quieter) */
    return i;
}
#ifndef RECESS
/* a part's sound, varied: one time in eight any factory sound of its kind (BASS, LEAD, KEYS for stabs and bells, PAD, or
 * AMBIENT's), on the engines that cost least (ANALOG, FM, WAVETABLE, PHASE DISTORTION, ORGAN: the heavy ones stay the
 * styles' own picks), at its own level; and every time its tone nudged a little (sound_nudge). ACID keeps its 303 */
static void other_sound(uint32_t part, uint32_t style)
{
    uint8_t *q = TR(T)->snd;
    uint32_t kind = part == PART_BASS ? PK_BASS : part == PART_LEAD ? PK_LEAD : part == PART_PAD ? (style == GS_AMBIENT ? PK_AMBIENT : PK_PAD) : PK_KEYS;
    uint32_t i, n = 0, pick = 0, np = sound_npresets();
    if (part != PART_ACID && style < GS_GARAGE && rn(8) == 0u) {   /* (nor the newest styles theirs) */
        uint32_t may = 1u << E_ANALOG | 1u << E_FM | 1u << E_WAVE | 1u << E_PHASE | 1u << E_ORGAN;
        if (set.ntracks > 4u) {                         /* (many tracks: from two engines on, one that plays already or ANALOG:
                                                         * more than about three in all and the flash cache thrashes) */
            uint32_t in = 1u << q[S_ENGINE] % E_N, k;
            for (i = 0; i < NTRACK; i++) if (gen.part[i] < PART_N) in |= 1u << tracks[i].snd[S_ENGINE] % E_N;
            in &= ~(1u << E_DRUMS);
            for (k = in, i = 0; k; k &= k - 1u) i++;
            if (i >= 2u) may &= in | 1u << E_ANALOG;
        }
        for (i = 0; i < np; i++)                        /* (one of them, each as likely: the n-th kept one time in n) */
            if (sound_kind(i) == kind && (1u << sound_engine_of(i) & may) && !rn(++n)) pick = i;
        if (n) {
            sound_preset(q, pick);
            if (set.ntracks > 4u) q[S_LEVEL] = (uint8_t)(q[S_LEVEL] * 4u / 5u);
        }
    }
    sound_nudge(q, 8u, urnd);
}
#endif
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
/* the newer styles' drums: one BREAKS pattern for the whole build (its kick under the bass too), chopped or not */
static uint32_t gpat = 0xFFFFFFFFu, gpat_style, gchop;
static uint32_t pat_for(uint32_t style)
{
    static const char *const DUB[4] = {"TECHNO", "FOUR FLOOR", "MINIMAL", "STEPPERS"};
    static const char *const HOU[6] = {"HOUSE", "DEEP HOUSE", "TECH HOUSE", "UK GARAGE", "DISCO", "AFRO HOUSE"};
    static const char *const JUN[6] = {"AMEN", "JUNGLE", "TWO STEP", "ROLLER", "TECHSTEP", "FUNKY DRUM"};
    static const char *const BEAT[6] = {"BREAKBEAT", "BIG BEAT", "FUNKY DRUM", "APACHE", "LEVEE", "AMEN"};
    static const char *const LOFI[5] = {"BOOM BAP", "BOOM BAP 2", "DILLA", "LO-FI", "IMPEACH"};
#ifndef RECESS
    static const char *const GAR[5] = {"2-STEP", "2-STEP", "2-STEP", "UK GARAGE", "SPEED GARAGE"};
    static const char *const DOWN[5] = {"LEVEE", "IMPEACH", "BOOM BAP", "DILLA", "HALF TIME"};
    static const char *const ARC[5] = {"MOTORIK", "DISCO", "ELECTRO", "ROCK", "POLKA"};
#endif
    if (gpat == 0xFFFFFFFFu || gpat_style != style) {
        const char *n;
        switch (style) {
        case GS_DUBTECHNO: n = DUB[rn(4)]; break;
        case GS_HOUSE: n = HOU[rn(6)]; break;
        case GS_BREAKS: n = set.tempo >= 150u ? JUN[rn(6)] : BEAT[rn(6)]; break;
#ifndef RECESS
        case GS_GARAGE: n = GAR[rn(5)]; break;
        case GS_DOWNTEMPO: n = DOWN[rn(5)]; break;
        case GS_ARCADE: n = ARC[rn(5)]; break;
#endif
        default: n = LOFI[rn(5)]; break;
        }
        gpat = breaks_find(n); gpat_style = style;
        gchop = style == GS_BREAKS && set.tempo >= 150u && cx(45);   /* (jungle: chopped, every lane alike) */
    }
    return gpat;
}
static slot_t *breaks(uint32_t part, uint32_t style)    /* BREAKS: the style's pattern, one part (0: AUTO) */
{
    slot_t *s = put(KIND_RH, R_BREAKS);
    kn(s, KIND_RH, 0, (int32_t)pat_for(style)); kn(s, KIND_RH, 1, (int32_t)part); kn(s, KIND_RH, 2, gchop ? 3 : 0);
    return s;
}
static int chords_prog_n(const char *const *names, uint32_t n)   /* a PROGRESS among these, by name */
{
    const char *want = names[rn(n)];
    uint32_t i, k;
    const knob_info_t *p = &slot_info(KIND_PI, P_CHORDS)->p[0];
    for (i = 0; (int32_t)i <= KI_HI(p); i++) {
        for (k = 0; want[k] && want[k] == p->list[i][k]; k++) {}
        if (!want[k] && !p->list[i][k]) return (int)i;
    }
    return 0;
}
static slot_t *range(uint32_t type, int32_t lo, int32_t hi)   /* a pitch module with LOW and HIGH */
{
    slot_t *s = put(KIND_PI, type);
    uint32_t a = type == P_RANDOM ? 0u : 2u;
    kn(s, KIND_PI, a, lo); kn(s, KIND_PI, a + 1u, hi);
    return s;
}
static void in_key(void) { put(KIND_FX, F_SCALE); }     /* (its ROOT and SCALE: the key's) */

/* ---- a chord lane: the track's own steps a progression (CHORDS: WRITTEN), each a chord's root, a step of DIVIDER div
 * (its place on the knob) each; 4 or 8 chords, two of these, in turn. COMPLEX: one borrowed, its own major (bVII, bVI,
 * bIII: the ones outside the key) ---- */
static const uint8_t PROG4[10][4] = {{1, 5, 6, 4}, {1, 4, 5, 1}, {6, 4, 1, 5}, {1, 6, 4, 5}, {2, 5, 1, 1}, {1, 4, 1, 5},
                                     {1, 5, 4, 5}, {1, 3, 4, 4}, {1, 4, 6, 5}, {6, 5, 4, 5}};
static void write_prog(uint32_t div)
{
    track_t *tr = &tracks[T % NTRACK];
    uint16_t mk = key_mask();
    uint8_t dg[12];
    uint32_t m = 0, i, n = rn(2) ? 8u : 4u, a = rn(10), b = (a + 1u + rn(9)) % 10u;
    for (i = 0; i < 12u; i++) if (mk >> i & 1u) dg[m++] = (uint8_t)i;
    if (!m) { dg[0] = 0; m = 1; }
    if (MASK & B_RH) { tr->len = (uint8_t)n; tr->div = (uint8_t)div_code(div); }
    if (!(MASK & B_PI)) return;
    for (i = 0; i < MAXSTEP; i++) {
        tr->note[i] = REST; tr->vel[i] = 100u; tr->gate[i] = 16u; tr->flags[i] = 0;
        tr->miss[i] = 0; tr->late[i] = 0; tr->lockc[i] = 0; tr->lockd[i] = 0;
    }
#ifndef RECESS
    sx_clear(T % NTRACK);                               /* (its conditions, retrigs and locks: gone with the steps) */
#endif
    for (i = 0; i < n; i++) {
        uint32_t d = (uint32_t)(i < 4u ? PROG4[a][i] : PROG4[b][i - 4u]) - 1u;
        tr->note[i] = (uint8_t)(48u + (key_now + dg[d % m]) % 12u);
        tr->vel[i] = (uint8_t)(80u + rn(20));
    }
    if (cx(75)) {
        static const uint8_t BOR[3] = {10, 8, 3};
        uint32_t k, r0 = rn(3);
        for (k = 0; k < 3u; k++) {
            uint32_t r = BOR[(r0 + k) % 3u];
            if (!(mk >> r & 1u)) { tr->note[1u + rn(n - 1u)] = (uint8_t)(48u + (key_now + r) % 12u); break; }
        }
    }
}

#ifdef RECESS
/* ---- the newer styles' own parts: the bass from the chord now, the chords, the pad (the rest: as TECHNO builds them) ---- */
static int build_new(uint32_t part, uint32_t style)
{
    static const char *const P_DUB[4] = {"I IV", "I VI", "I VII", "I II"}, *const P_HOU[5] = {"II V", "I VI", "VI V IV V", "I IV VI V", "I VI II V"};
    static const char *const P_BRK[4] = {"I VI III VII", "I VII VI VII", "ANDALUSIA", "I VI"};
    static const char *const P_LOF[4] = {"II V I VI", "IV III VI", "I VI II V", "II V I I"};
    uint32_t jungle = style == GS_BREAKS && set.tempo >= 150u;
    slot_t *s;
    if (style < GS_DUBTECHNO) return 0;
    switch (part) {
    case PART_BASS:
        if (style == GS_DUBTECHNO) { sound("SUB", "WARM BASS", 0); sends(25, 20, 0); s = euclid(rr(2, 4), 16, 2); }
        else if (style == GS_HOUSE) { sound("ORGAN BASS", "FM BASS", "SUB PLUCK"); sends(5, 10, 0); s = rn(2) ? euclid(4, 16, 2) : breaks(1, style); }
        else if (style == GS_BREAKS) { sound(jungle ? "REESE" : "WARM BASS", jungle ? "SUB" : "FM BASS", 0); sends(10, 15, 0); s = breaks(1, style); }
        else { sound("SUB PLUCK", "WARM BASS", 0); sends(5, 20, 0); s = breaks(1, style); }
        if (jungle) feel(s, XR_LENGTH, 7);              /* (jungle: long, rolling) */
        s = put(KIND_PI, P_BASSIST);
        kn(s, KIND_PI, 0, style == GS_HOUSE ? (rn(2) ? 2 : 1) : style == GS_LOFI ? (cx(40) ? 3 : 1) : 0);
        kn(s, KIND_PI, 1, style == GS_LOFI ? 60 : 30); kn(s, KIND_PI, 2, 2);
        if (style == GS_LOFI) put(KIND_FX, F_HUMAN);
        return 1;
    case PART_STAB:
        if (style == GS_DUBTECHNO) { sound("DUB CHORD", "DUB STAB", "DUB CHORD"); sends(110, 80, 30); euclid(rr(1, 3), 16, 2); }
        else if (style == GS_HOUSE) { sound("HOUSE PIANO", "HOUSE ORGAN", "E.PIANO"); sends(30, 45, 20); euclid(rr(3, 5), 16, rr(1, 3)); }
        else if (style == GS_BREAKS) { sound("RAVE STAB", "ORGAN", "HOUSE PIANO"); sends(45, 60, 20); euclid(rr(1, 3), 16, rr(2, 6)); }
        else { sound("LO-FI KEYS", "E.PIANO", "VIBES"); sends(25, 55, 30); euclid(rr(2, 4), 16, 0); }
        s = put(KIND_PI, P_CHORDS);
        kn(s, KIND_PI, 0, style == GS_DUBTECHNO ? chords_prog_n(P_DUB, 4) : style == GS_HOUSE ? chords_prog_n(P_HOU, 5) :
                          style == GS_BREAKS ? chords_prog_n(P_BRK, 4) : chords_prog_n(P_LOF, 4));
        kn(s, KIND_PI, 1, style == GS_DUBTECHNO ? 2 : 1); kn(s, KIND_PI, 2, 4); kn(s, KIND_PI, 4, 3);
        kn(s, KIND_PI, 5, style == GS_DUBTECHNO ? (rn(2) ? CT_SUS2 : CT_SEVENTHS) : style == GS_LOFI ? (rn(2) ? CT_SEVENTHS : CT_ADD9) :
                          style == GS_HOUSE ? CT_SEVENTHS : (cx(50) ? CT_SEVENTHS : CT_TRIADS));
        if (style == GS_DUBTECHNO) { s = put(KIND_FX, F_ECHO); kn(s, KIND_FX, 0, 4); kn(s, KIND_FX, 1, 5); kn(s, KIND_FX, 2, 25); }
        if (style == GS_LOFI) { s = put(KIND_FX, F_HUMAN); kn(s, KIND_FX, 0, 45); s = put(KIND_FX, F_WARP); kn(s, KIND_FX, 0, 30); kn(s, KIND_FX, 2, 3); }
        if (style == GS_HOUSE && cx(50)) put(KIND_FX, F_DYNAMIC);
        return 1;
    case PART_PAD:
        if (style == GS_DUBTECHNO) sound("PAD", "DUSTY PAD", "HALO");
        else if (style == GS_BREAKS) sound(jungle ? "JUNGLE PAD" : "PWM STRINGS", jungle ? "HALO" : "PAD", 0);
        else if (style == GS_HOUSE) sound("PWM STRINGS", "PAD", 0);
        else sound("DUSTY PAD", "TAPE PAD", "GLASS PAD");
        sends(style == GS_DUBTECHNO ? 60 : 30, 100, 60);
        put(KIND_RH, R_STEPS);                          /* a chord lane, as the others' pads */
        write_prog(style == GS_DUBTECHNO ? 15u : 13u);
        s = put(KIND_PI, P_CHORDS);
        kn(s, KIND_PI, 0, PG_WRITTEN); kn(s, KIND_PI, 2, 4); kn(s, KIND_PI, 3, rr(0, 2)); kn(s, KIND_PI, 4, 3 + rr(0, 1));
        kn(s, KIND_PI, 5, style == GS_LOFI || style == GS_HOUSE ? (rn(3) ? CT_SEVENTHS : CT_ADD9) : style == GS_DUBTECHNO ? CT_SUS2 : CT_TRIADS);
        if (style == GS_LOFI) { s = put(KIND_FX, F_WARP); kn(s, KIND_FX, 0, 35); kn(s, KIND_FX, 2, 0); }
        else if (style == GS_DUBTECHNO && cx(40)) { s = put(KIND_FX, F_DYNAMIC); kn(s, KIND_FX, 0, 3); }   /* (a slow WAVE) */
        return 1;
    default: return 0;                                  /* (LEAD, BELL, ACID: as TECHNO's; LO-FI's: their feel after) */
    }
}
#endif

#ifndef RECESS
/* ---- OLDSCHOOL's styles: each a few parts of its own (RECIPE: 3, one more at COMPLEX 50, two at 80), written as the
 * style's lines (an offbeat bass, a 303's, house's stabs...) with the modules on top for the movement; and BEAT (SYNTH):
 * the drum engine on the last two tracks, a kick and a kit, from one of the style's drum patterns. The rest: empty ---- */
uint8_t gen_tracks = NTRACK, gen_built = GS_N, gen_mine;   /* TRACKS: how many a build fills; gen_mine: the tracks
                                                         * whose sound you picked (ENDLESS keeps it), a bit each */
uint8_t gen_change = 3u, dice_snd;                      /* AMBIENT's CHANGE (AUTO_BARS's place: a lane's notes new so often; 16
                                                         * bars, as before it had a knob); HOME > DICE's SOUND (0 OFF, as before) */
static const uint8_t RECIPE[GS_N][5] = {
    {PART_BASS, PART_STAB, PART_LEAD, PART_PAD, PART_BELL},   /* (RANDOM: a style picked) */
    {PART_PAD, PART_BELL, PART_LEAD, PART_PAD, PART_BELL},    /* (AMBIENT: its own) */
    {PART_BELL, PART_BASS, PART_PAD, PART_LEAD, PART_STAB},   /* IDM: glitched keys, a bass, glass; a chaos lead, metal */
    {PART_BASS, PART_LEAD, PART_STAB, PART_PAD, PART_BELL},   /* TECHNO: the bass, a riff, a stab; a dark pad, metal */
    {PART_ACID, PART_STAB, PART_PAD, PART_BELL, PART_ACID},   /* ACID: the 303, a stab, a pad; a bleep, a second 303 */
    {PART_STAB, PART_BASS, PART_PAD, PART_BELL, PART_LEAD},   /* DUB TECHNO: the chords, the sub, the haze; blips, a siren */
    {PART_BASS, PART_PAD, PART_STAB, PART_LEAD, PART_BELL},   /* BREAKS */
    {PART_STAB, PART_BASS, PART_PAD, PART_LEAD, PART_BELL},   /* HOUSE: the chords, the bass, strings; a vox, keys */
    {PART_STAB, PART_BASS, PART_LEAD, PART_PAD, PART_BELL},   /* LO-FI: the keys, the bass, a flute; tape, vibes */
    {PART_STAB, PART_BASS, PART_LEAD, PART_PAD, PART_BELL},   /* GARAGE: the organ skipping, the bass, a chopped lead; a pad, keys */
    {PART_STAB, PART_BASS, PART_PAD, PART_LEAD, PART_BELL},   /* DOWNTEMPO: the keys, the sub, a dark pad; a slow lead, bells */
    {PART_LEAD, PART_BASS, PART_STAB, PART_BELL, PART_PAD},   /* ARCADE: the tune, the bass, arpeggios; a second tune, a pad */
};
static uint32_t gstyle = GS_TECHNO;                     /* (the style being built: RANDOM's pick) */
static uint32_t nth_acid;                               /* (ACID's second 303: higher, its own) */
static uint32_t knote(uint32_t lo, uint32_t deg)        /* the set's key: its deg-th note (0 the root) at or above lo */
{
    uint32_t pcs = pcs_of(set.key_root % 12u, set.mood % NSCALE), r = set.key_root % 12u, p = lo + (r + 12u - lo % 12u) % 12u, n = 0;
    if (!(pcs & 0xFFFu)) pcs = 0xFFFu;
    while (!(pcs >> (p % 12u) & 1u)) p++;
    while (n < deg && p < 127u) { p++; if (pcs >> (p % 12u) & 1u) n++; }
    return p > 127u ? 127u : p;
}
static void blank_steps(track_t *tr)
{
    uint32_t i;
    for (i = 0; i < MAXSTEP; i++) {
        tr->note[i] = REST; tr->vel[i] = 100u; tr->gate[i] = 8u; tr->flags[i] = 0;
        tr->miss[i] = 0; tr->late[i] = 0; tr->lockc[i] = 0; tr->lockd[i] = 0;
    }
    sx_clear(T % NTRACK);
}
static int calm(uint32_t style) { return style == GS_GARAGE || style == GS_DOWNTEMPO || style == GS_LOFI || style == GS_DUBTECHNO; }
/* a line as the style plays it, one bar (a second bar: again, COMPLEX turning its last beat): '.' a rest, '1'-'9' the
 * key's degree from the root (8: an octave up), 'a'-'i' the same accented, '-' the note before held on, 'x' a chord
 * (CHORDS makes it one). Velocities by the beat: the downbeats, the offbeats, the rest; a little uneven */
static void line(const char *a, uint32_t lo, uint32_t gate, int chords)   /* (a: 16 steps, or two bars of 32) */
{
    track_t *tr = &tracks[T % NTRACK];
    uint32_t s, two, len;
    for (two = 0; a[two]; two++) {}
    two = two > 16u;
    len = two || cx(25) ? 32u : 16u;
    if (!(MASK & B_RH) || !(MASK & B_PI)) return;
    blank_steps(tr);
    for (s = 0; s < len; s++) {
        char c = a[two ? s : s % 16u];
        uint32_t deg = 0, acc = 0, v, k;
        if (!two && !calm(gstyle) && s >= 28u && cx(40) && rn(3) == 0u) c = c == '.' ? (rn(2) ? '1' : '5') : rn(2) ? '.' : '5';   /* (the turn) */
        if (c == '.' || c == '-') continue;
        if (c >= '1' && c <= '9') deg = (uint32_t)(c - '1');
        else if (c >= 'a' && c <= 'i') { deg = (uint32_t)(c - 'a'); acc = 1; }
        for (k = 0; k < 4u && a[two ? (s + k + 1u) & 31u : (s + k + 1u) % 16u] == '-'; k++) {}
        tr->note[s] = (uint8_t)knote(lo, chords ? 0u : deg);
        v = (s % 4u == 0u ? 100u : s % 4u == 2u ? 94u : 82u) + rn(12);
        tr->vel[s] = (uint8_t)(acc ? 120u : v);
        tr->gate[s] = (uint8_t)(gate + 16u * k);
        tr->flags[s] = (uint8_t)(acc ? ST_ACCENT : 0u);
    }
    tr->len = (uint8_t)len; tr->div = 1u;
    put(KIND_RH, R_STEPS);
    if (!chords) put(KIND_PI, P_STEPS);
}
/* ---- one HOOK a song: the first top line (LEAD or BELL). A phrase of two bars, its rhythm one of the style's, with rests; the
 * second bar the first again, ending home. Every other top line is made from it, never a tune of its own: the 2nd ANSWERS in its
 * longest rest, every other time; the next goes ALONG a third above, softer; a calm style's holds one LONG note a bar ---- */
static int is_top(uint32_t t) { return gen.part[t] == PART_LEAD || gen.part[t] == PART_BELL; }
static uint32_t key_up(uint32_t p, uint32_t k)          /* p, k notes of the set's key higher */
{
    uint32_t pcs = pcs_of(set.key_root % 12u, set.mood % NSCALE);
    if (!(pcs & 0xFFFu)) pcs = 0xFFFu;
    while (k && p < 115u) { p++; if (pcs >> (p % 12u) & 1u) k--; }
    return p;
}
static const uint16_t HOOK[][2] = {                     /* (two bars: bit s, a note at step s of its 16) */
    /* HOUSE */ {0x0049u, 0x0449u}, /* x..x..x.........|x..x..x...x..... */
    {0x0490u, 0x0090u}, /* ....x..x..x.....|....x..x........ */
    {0x0441u, 0x0041u}, /* x.....x...x.....|x.....x......... */
    /* GARAGE */ {0x0424u, 0x0000u}, /* ..x..x....x.....|................ */
    {0x1240u, 0x0040u}, /* ......x..x..x...|......x......... */
    {0x0409u, 0x0009u}, /* x..x......x.....|x..x............ */
    {0x2400u, 0x0004u}, /* ..........x..x..|..x............. */
    /* DOWNTEMPO */ {0x0051u, 0x0411u}, /* x...x.x.........|x...x.....x..... */
    {0x0114u, 0x0004u}, /* ..x.x...x.......|..x............. */
    {0x0501u, 0x0001u}, /* x.......x.x.....|x............... */
    {0x0050u, 0x0110u}, /* ....x.x.........|....x...x....... */
    /* LOFI */ {0x0045u, 0x0014u}, /* x.x...x.........|..x.x........... */
    {0x0150u, 0x0010u}, /* ....x.x.x.......|....x........... */
    {0x0141u, 0x0041u}, /* x.....x.x.......|x.....x......... */
    /* BREAKS */ {0x0101u, 0x0041u}, /* x.......x.......|x.....x......... */
    {0x0440u, 0x0040u}, /* ......x...x.....|......x......... */
    {0x0001u, 0x0140u}, /* x...............|......x.x....... */
    /* ARCADE */ {0x1149u, 0x0149u}, /* x..x..x.x...x...|x..x..x.x....... */
    {0x5145u, 0x0145u}, /* x.x...x.x...x.x.|x.x...x.x....... */
    {0x1151u, 0x0551u}, /* x...x.x.x...x...|x...x.x.x.x..... */
    /* DUB */ {0x0040u, 0x0000u}, /* ......x.........|................ */
    {0x0048u, 0x0000u}, /* ...x..x.........|................ */
    {0x0400u, 0x0004u}, /* ..........x.....|..x............. */
    {0x0440u, 0x0000u}, /* ......x...x.....|................ */
};
static void top_put(uint32_t s, uint32_t p, uint32_t v, uint32_t g)
{
    track_t *tr = &tracks[T];
    tr->note[s] = (uint8_t)p; tr->vel[s] = (uint8_t)(v + rn(10)); tr->gate[s] = (uint8_t)(g > 80u ? 80u : g);
}
static void hook(uint32_t from, uint32_t n, uint32_t lo, uint32_t hold, uint32_t div)
{
    static const int8_t STEP[6] = {-1, 0, 0, 1, 1, 2};
    const uint16_t *b = HOOK[from + rn(n)];
    uint32_t m = b[0] | (uint32_t)b[1] << 16, s, k, c = 0, c1 = 0;
    int32_t d = 2 * (int32_t)rn(3), bar[16];
    for (s = 0; s < 32u; s++) {                         /* DENSITY: under 40 the offbeats thin out, over 60 some eighths come in */
        if (m >> s & 1u && s % 4u && gen.density < 40u && rn(40) >= gen.density) m &= ~(1u << s);
        if (!(m >> s & 1u) && s % 2u == 0u && gen.density > 60u && rn(100) < gen.density - 60u) m |= 1u << s;
    }
    for (s = 0; s < 32u; s++) {
        if (!(m >> s & 1u)) continue;
        if (s >= 16u && c - c1 < c1) d = bar[c - c1];   /* (the first bar's again) */
        else {
            if (c) d += STEP[rn(6)];
            if (s % 4u == 0u) d &= ~1;                  /* (on the beats the chord's) */
            d = d < 0 ? 1 : d > 7 ? 5 : d;
            if (s < 16u) bar[c1++] = d;
        }
        if (!(m >> s >> 1)) d = rn(2) ? 0 : 4;          /* (home) */
        for (k = 1; k < hold && !(m >> ((s + k) & 31u) & 1u); k++) {}
        top_put(s, knote(lo, (uint32_t)d), s % 4u == 0u ? 100u : 84u, k * 16u - 4u);
        c++;
    }
    tracks[T].len = 32u; tracks[T].div = (uint8_t)div;
}
static void from_hook(uint32_t nth, uint32_t style)     /* the nth top line, from the first */
{
    track_t *tr = &tracks[T];
    const track_t *h;
    uint32_t t = 0, s, k, len, g, best = 0, at = 0, n, q[4] = {60, 60, 60, 60}, qn = 0;
    while (t < NTRACK - 1u && (t == T || !is_top(t))) t++;
    h = &tracks[t]; len = h->len < 1u ? 1u : h->len > 32u ? 32u : h->len;
    tr->len = (uint8_t)len; tr->div = h->div;
    if (nth > 1u && (calm(style) || nth > 2u)) {        /* LONG: a note a bar, the chord's */
        static const uint8_t D[4] = {4, 2, 4, 0};
        tr->len = 4u; tr->div = (uint8_t)div_code(13u);
        for (s = 0, k = rn(4); s < 4u; s++) top_put(s, knote(60u, D[(s + k) & 3u]), 76u, 16u);
    } else if (nth > 1u) {                              /* ALONG */
        for (s = 0; s < len; s++) if (h->note[s] <= 127u && s % 2u == 0u) top_put(s, key_up(h->note[s], 2u), 64u, h->gate[s]);
    } else {                                            /* ANSWER */
        for (s = 0; s < len; s++) {
            if (h->note[s] <= 127u) { q[qn++ & 3u] = h->note[s]; continue; }
            for (g = 0; g < len && h->note[(s + g) % len] > 127u; g++) {}
            if (g > best) { best = g; at = s; }
        }
        n = best >= 10u ? 3u : best >= 5u ? 2u : 1u;
        for (k = 0; k < n; k++) {
            s = (at + (best > 3u ? 2u : best / 2u) + k * 2u) % len;
            g = q[(qn - n + k) & 3u];
            top_put(s, g < 79u ? g + 12u : g, 74u, k + 1u < n ? 20u : 40u);
            stx[T].cond[s] = CD_AB + 1u;                /* (2:2) */
        }
    }
    trk_lock[T] = KY_CHORD;
}
static uint32_t rep_idx(uint32_t n) { uint32_t i; for (i = 0; i < WREP_N; i++) if (WREP[i] == n) return i; return 0; }
/* a line as SEQ > WRITE writes it: its knobs set (they stay, for SEQ > WRITE to roll again) */
static void wline(uint32_t len, int32_t d, uint32_t glen, uint32_t rhy, uint32_t low, uint32_t range_, uint32_t shape,
                  uint32_t rep, uint32_t vary, uint32_t acc, uint32_t slide)
{
    const int32_t v[WR_N] = {dens(d), (int32_t)glen, (int32_t)rhy, 0, (int32_t)low, (int32_t)range_, (int32_t)shape,
                             (int32_t)rep_idx(rep), (int32_t)vary, (int32_t)acc, (int32_t)slide};
    uint32_t i;
    if (!(MASK & B_RH) || !(MASK & B_PI)) return;
    blank_steps(&tracks[T % NTRACK]);
    tracks[T % NTRACK].len = (uint8_t)len; tracks[T % NTRACK].div = 1u;
    for (i = 0; i < WR_N; i++) wr_set(T % NTRACK, i, v[i]);
    seq_write(T % NTRACK, seq_write_seed());
}
static slot_t *chords(const char *const *pr, uint32_t n, uint32_t bars, uint32_t type)   /* CHORDS over the steps: the style's */
{
    slot_t *s = put(KIND_PI, P_CHORDS);
    kn(s, KIND_PI, 0, chords_prog_n(pr, n)); kn(s, KIND_PI, 1, (int32_t)bars); kn(s, KIND_PI, 2, 4); kn(s, KIND_PI, 4, 3);
    kn(s, KIND_PI, 5, (int32_t)type);
    return s;
}
static void human(int32_t a) { slot_t *s = put(KIND_FX, F_HUMAN); kn(s, KIND_FX, 0, a); }
static void pad_lane(uint32_t div, uint32_t type)       /* a chord lane: the progression its steps (the others' stabs follow it) */
{
    slot_t *s;
    put(KIND_RH, R_STEPS);
    write_prog(div);
    s = put(KIND_PI, P_CHORDS);
    kn(s, KIND_PI, 0, PG_WRITTEN); kn(s, KIND_PI, 2, 4); kn(s, KIND_PI, 3, rr(0, 2)); kn(s, KIND_PI, 4, 3 + rr(0, 1));
    kn(s, KIND_PI, 5, (int32_t)type);
}
static void bassist(int32_t style_) { slot_t *s = put(KIND_PI, P_BASSIST); kn(s, KIND_PI, 0, style_); kn(s, KIND_PI, 1, 30); kn(s, KIND_PI, 2, 2); }

/* each style's parts, as data: how each is written (a line, chords over a rhythm, SEQ > WRITE's knobs, a chord lane, the
 * break's own), its sound (one of three), sends, and an FX or two (some only above a COMPLEX) */
enum { HW_LINE, HW_CHORDS, HW_WRITE, HW_PAD, HW_BREAKS, HW_HOOK };
static const char *const TPL[] = {
    /* 0 TECHNO's bass */ "..1...1...1...1.", ".111.111.111.111", "..11..11..11..11", "...1..1....1..1.", "..1..1..1...1.1.", ".1.1.1.1.1.1.18.",
    /* 6 its stabs */ "...x......x.....", "......x.......x.", "..x.....x.....x.", "...x..x....x....",
    /* 10 HOUSE's chords */ "..x...x...x...x.", "x..x..x...x..x..", "...x..x....x..x.", "..x..x....x..x..", ".x..x..x..x..x..",
    /* 15 its bass */ "..1..1..1..1..1.", "1..1..8...1.5...", "..1.1..1..1.1..1", "..1...1.5...1.8.",
    /* 19 DUB TECHNO's chords */ "...x......x.....", "......x.........", "..x.......x.....", "...x....x.......",
    /* 23 its bass */ "..1...1...1...1.", "1---....1---....", "..1.......1.....",
    /* 26 BREAKS' stabs */ "x.....x.....x...", "x.......x.x.....", "...x......x.....",
    /* 29 LO-FI's keys */ "x.......x..x....", "x......x..x.....", "..x.....x...x...", "x.....x.......x.",
    /* 33 AMBIENT's */ "x...............", "........x.......",
    /* 35 GARAGE's chords, two bars */ "..x..x............x..x....x.....", "x..x............x..x......x.....", "......x..x............x.........",
          "..x.......x.......x..x..........",
    /* 39 its bass */ "1--.......1.....1--......11.....", "1-....1---......1-....1-..1.....", "......1-..1-....1-........1.1...",
          "1---......1-....1---..1....1....",
    /* 43 DOWNTEMPO's keys */ "x---......x.....x---............", "x---............x---..x.........", "x---..............x---..........",
          "x---....x---....x---............",
    /* 47 its bass */ "1--......1......1-........1.1...", "1---......1.....1---............", "1--.....1-......1.........1.....",
          "1-....1.........1-......1.......",
    /* 51 ARCADE's arpeggios */ "x.x.x.x.x.x.x.x.", "x..x..x.x..x..x.", "x...x...x...x...", "..x...x...x...x.",
    /* 55 its bass */ "1.1.1.1.1.1.1.1.", "1..11..11..11.1.", "1..1..1.1..1..1.", "1.111.111.111.11",
};
enum { TP_TB = 0, TP_TS = 6, TP_HS = 10, TP_HB = 15, TP_DS = 19, TP_DB = 23, TP_BS = 26, TP_LS = 29, TP_AM = 33, TP_GS = 35, TP_GB = 39, TP_NS = 43, TP_NB = 47,
       TP_CS = 51, TP_CB = 55 };
static const char *const PROG_S[] = {"I VII", "I VI", "I II", "I IV", "I VI", "I VII", "I II", "II V", "I VI", "VI V IV V",
    "I IV VI V", "I VI II V", "I VI III VII", "I VII VI VII", "ANDALUSIA", "I VI", "II V I VI", "IV III VI", "I VI II V", "II V I I",
    "I VI", "II V", "I VI II V", "I VII", "I VII", "I IV", "I VI VII I", "ANDALUSIA", "I V VI IV", "VI IV I V", "I VI IV V", "ROYAL ROAD", "MARIO"};
enum { PR_TEK = 0, PR_DUB = 3, PR_HOU = 7, PR_BRK = 12, PR_LOF = 16, PR_GAR = 20, PR_DWN = 24, PR_ARC = 28 };   /* (where each
                                                         * style's are, how many: 3 4 5 4 4, 4 4 5) */
typedef struct {
    uint8_t style, part, nth, how, d, r, c;             /* sends */
    const char *s1, *s2, *s3;
    uint8_t l1, l2, l3;                                 /* each sound's LEVEL, eight tracks (0: as it has it): the parts even */
    uint8_t t, nt, lo, gate, x1, x2, ty1, ty2;          /* LINE, CHORDS: templates (from, how many), low note, length; LINE x1:
                                                         * BASSIST's style + 1; CHORDS x1, x2: progressions (from, how many),
                                                         * ty1/ty2: the chord (half and half); PAD: lo its DIVIDER; HOOK:
                                                         * HOOK's (from, how many), low note, gate the longest hold, x1 its DIVIDER */
    uint8_t w;                                          /* WRITE: its knobs, in WR */
    uint8_t fx[5];                                      /* an FX: type, COMPLEX above (0: always), knobs 0-2 (255: as it is);
                                                         * a second, LO-FI's keys' WARP and IDM's lead's MUTATE, in the code */
} rec_t;
#define NOFX {0}
static const struct { uint8_t len, dens, glen, rhy, rhy2, shape, shape2, rep, rep2, vary, acc, slide, range; } WR[] = {   /* WRITE's knobs, the
                                                         * n-th for a w of n (len 1-3: 13-15, 11-15, 7-11) */
    {16, 55, 3, RY_OFF, RY_SYNC, SH_CHORD, SH_LEAPS, 3, 5, 10, 25, 0, 1},   /* GS_TECHNO PART_LEAD */
    {16, 75, 7, RY_FREE, RY_FREE, SH_PEDAL, SH_PEDAL, 0, 0, 0, 30, 22, 2},   /* GS_ACID PART_ACID */
    {16, 45, 6, RY_SYNC, RY_SYNC, SH_PEDAL, SH_PEDAL, 3, 3, 0, 30, 22, 1},   /* GS_ACID PART_ACID */
    {1, 45, WLEN_MIXED, RY_BURST, RY_BURST, SH_LEAPS, SH_LEAPS, 5, 7, 40, 20, 0, 2},   /* GS_IDM PART_BELL */
    {2, 40, 5, RY_EVEN, RY_EVEN, SH_WALK, SH_WALK, 0, 0, 0, 25, 10, 1},   /* GS_IDM PART_BASS */
    {3, 35, 2, RY_FREE, RY_FREE, SH_LEAPS, SH_LEAPS, 0, 0, 40, 30, 0, 1},   /* GS_IDM PART_STAB */
    {32, 6, 16, RY_EVEN, RY_EVEN, SH_ONE, SH_ONE, 0, 0, 0, 0, 0, 1},   /* GS_AMBIENT PART_BASS */
    {32, 10, 12, RY_FREE, RY_FREE, SH_WALK, SH_ARCH, 0, 0, 40, 0, 20, 1},   /* GS_AMBIENT PART_LEAD */
    {1, 14, 4, RY_FREE, RY_FREE, SH_LEAPS, SH_LEAPS, 0, 0, 40, 0, 0, 1},   /* GS_AMBIENT PART_BELL */
};
static const rec_t REC[] = {
    {GS_TECHNO, PART_BASS, 0, HW_LINE, 5, 8, 0, "FM BASS", "BOOM BASS", 0, 127, 50, 0, TP_TB, 6, 31, 5, 0, 0, 0, 0, 0, {F_DYNAMIC, 60, 5, 255, 255}},
    {GS_TECHNO, PART_LEAD, 0, HW_WRITE, 40, 25, 0, "FM BLIP", "PLUCK", 0, 97, 124, 0, 0, 0, 60, 3, 0, 0, 0, 0, 1, {F_ECHO, 60, 3, 2, 40}},
    {GS_TECHNO, PART_STAB, 0, HW_CHORDS, 80, 50, 0, "DUB STAB", "DUB CHORD", 0, 108, 116, 0, TP_TS, 4, 48, 3, PR_TEK, 3, CT_TRIADS, CT_TRIADS, 0, NOFX},
    {GS_TECHNO, PART_PAD, 0, HW_PAD, 30, 90, 30, "SLOW SWEEP", "DUSTY PAD", "PAD", 83, 60, 66, 0, 0, 15, 0, 0, 0, CT_SUS2, CT_SUS2, 0, NOFX},
    {GS_TECHNO, PART_BELL, 0, HW_HOOK, 70, 60, 0, "METAL", "BELL", 0, 73, 29, 0, 20, 4, 72, 2, 1, 0, 0, 0, 0, {F_ECHO, 0, 5, 3, 30}},
    {GS_ACID, PART_ACID, 0, HW_WRITE, 35, 10, 0, "ACID", 0, 0, 37, 0, 0, 0, 0, 36, 0, 0, 0, 0, 0, 2, {F_DYNAMIC, 55, 3, 255, 255}},
    {GS_ACID, PART_ACID, 1, HW_WRITE, 50, 10, 0, "ACID", 0, 0, 54, 0, 0, 0, 0, 48, 0, 0, 0, 0, 0, 3, {F_DYNAMIC, 55, 3, 255, 255}},
    {GS_ACID, PART_STAB, 0, HW_CHORDS, 45, 40, 0, "HOUSE PIANO", "DUB STAB", 0, 44, 101, 0, TP_TS, 4, 48, 3, PR_TEK, 3, CT_TRIADS, CT_TRIADS, 0, {F_ECHO, 50, 4, 3, 25}},
    {GS_ACID, PART_PAD, 0, HW_PAD, 25, 80, 20, "SLOW SWEEP", "PAD", 0, 61, 66, 0, 0, 0, 15, 0, 0, 0, CT_TRIADS, CT_TRIADS, 0, NOFX},
    {GS_ACID, PART_BELL, 0, HW_HOOK, 50, 30, 0, "FM BLIP", "BITS LEAD", 0, 127, 81, 0, 20, 4, 72, 1, 1, 0, 0, 0, 0, {F_ECHO, 0, 3, 2, 30}},
    {GS_DUBTECHNO, PART_STAB, 0, HW_CHORDS, 110, 80, 30, "DUB CHORD", "DUB STAB", "DUB CHORD", 120, 127, 127, TP_DS, 4, 48, 4, PR_DUB, 4, CT_SUS2, CT_SEVENTHS, 0, {F_ECHO, 0, 4, 5, 25}},
    {GS_DUBTECHNO, PART_BASS, 0, HW_LINE, 20, 15, 0, "SUB", "WARM BASS", 0, 127, 84, 0, TP_DB, 3, 31, 8, 0, 0, 0, 0, 0, NOFX},
    {GS_DUBTECHNO, PART_PAD, 0, HW_PAD, 60, 100, 40, "DUSTY PAD", "HALO", "PAD", 67, 59, 76, 0, 0, 15, 0, 0, 0, CT_SUS2, CT_SUS2, 0, {F_DYNAMIC, 40, 3, 255, 255}},
    {GS_DUBTECHNO, PART_BELL, 0, HW_HOOK, 110, 70, 0, "RING BELL", "DUB STAB", "FM BLIP", 36, 127, 127, 20, 4, 60, 1, 1, 0, 0, 0, 0, {F_ECHO, 0, 4, 3, 30}},
    {GS_DUBTECHNO, PART_LEAD, 0, HW_HOOK, 100, 70, 0, "DUB SIREN", "DUB SIREN", "TAPE LEAD", 36, 35, 42, 20, 4, 60, 2, 1, 0, 0, 0, 0, {F_ECHO, 0, 4, 6, 30}},
    {GS_HOUSE, PART_STAB, 0, HW_CHORDS, 25, 40, 15, "HOUSE PIANO", "HOUSE ORGAN", "E.PIANO", 58, 127, 60, TP_HS, 5, 48, 4, PR_HOU, 5, CT_SEVENTHS, CT_ADD9, 0, {F_HUMAN, 0, 20, 255, 255}},
    {GS_HOUSE, PART_BASS, 0, HW_LINE, 5, 10, 0, "WARM BASS", "FM BASS", "FM SLAP", 114, 113, 125, TP_HB, 4, 31, 6, 3, 0, 0, 0, 0, {F_HUMAN, 0, 15, 255, 255}},
    {GS_HOUSE, PART_PAD, 0, HW_PAD, 30, 90, 50, "STRINGS", "PAD", 0, 43, 66, 0, 0, 0, 13, 0, 0, 0, CT_SEVENTHS, CT_ADD9, 0, NOFX},
    {GS_HOUSE, PART_LEAD, 0, HW_HOOK, 45, 60, 20, "ORGAN", "FM LEAD", 0, 105, 42, 0, 0, 3, 60, 2, 1, 0, 0, 0, 0, {F_HUMAN, 0, 25, 255, 255}},
    {GS_HOUSE, PART_BELL, 0, HW_HOOK, 40, 60, 20, "TINE KEYS", "CELESTE", "E.PIANO", 103, 114, 108, 0, 3, 67, 2, 1, 0, 0, 0, 0, {F_HUMAN, 0, 25, 255, 255}},
    {GS_BREAKS, PART_BASS, 0, HW_BREAKS, 10, 15, 0, "WARM BASS", "FM BASS", 0, 99, 112, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, NOFX},
    {GS_BREAKS, PART_PAD, 0, HW_PAD, 30, 100, 60, "STRINGS", "PAD", 0, 42, 62, 0, 0, 0, 13, 0, 0, 0, CT_TRIADS, CT_TRIADS, 0, NOFX},
    {GS_BREAKS, PART_STAB, 0, HW_CHORDS, 45, 60, 20, "HOUSE PIANO", "ORGAN", 0, 65, 113, 0, TP_BS, 3, 48, 4, PR_BRK, 4, CT_TRIADS, CT_TRIADS, 0, NOFX},
    {GS_BREAKS, PART_LEAD, 0, HW_HOOK, 50, 50, 0, "HOOVER", "SAW LEAD", 0, 64, 58, 0, 14, 3, 60, 5, 1, 0, 0, 0, 0, NOFX},
    {GS_LOFI, PART_BASS, 0, HW_BREAKS, 5, 20, 0, "TAPE BASS", "WARM BASS", 0, 127, 116, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, {F_HUMAN, 0, 40, 255, 255}},
    {GS_LOFI, PART_LEAD, 0, HW_HOOK, 35, 60, 20, "TAPE LEAD", "WHISTLE", 0, 64, 60, 0, 11, 3, 64, 2, 2, 0, 0, 0, 0, {F_HUMAN, 0, 45, 255, 255}},
    {GS_LOFI, PART_PAD, 0, HW_PAD, 30, 90, 50, "TAPE PAD", "DUSTY PAD", 0, 40, 51, 0, 0, 0, 13, 0, 0, 0, CT_SEVENTHS, CT_ADD9, 0, {F_WARP, 0, 35, 255, 0}},
    {GS_LOFI, PART_BELL, 0, HW_HOOK, 40, 60, 20, "CELESTE", "MARIMBA", 0, 127, 127, 0, 11, 3, 60, 2, 1, 0, 0, 0, 0, {F_HUMAN, 0, 45, 255, 255}},
    {GS_IDM, PART_BELL, 0, HW_WRITE, 50, 50, 20, "CZ CHIME", "GLASS", 0, 71, 88, 0, 0, 0, 60, 0, 0, 0, 0, 0, 4, {F_MUTATE, 60, 255, 255, 255}},
    {GS_IDM, PART_BASS, 0, HW_WRITE, 10, 10, 0, "FM BASS", "CZ BASS", 0, 93, 117, 0, 0, 0, 31, 0, 0, 0, 0, 0, 5, {F_RATCHET, 65, 2, 20, 255}},
    {GS_IDM, PART_PAD, 0, HW_PAD, 40, 100, 40, "FM PAD", "CZ PAD", 0, 26, 28, 0, 0, 0, 13, 0, 0, 0, CT_ADD9, CT_SUS2, 0, NOFX},
    {GS_IDM, PART_LEAD, 0, HW_HOOK, 55, 50, 20, "CZ SYNC", "FM LEAD", 0, 86, 45, 0, 20, 4, 60, 2, 1, 0, 0, 0, 0, {F_ECHO, 0, 2, 3, 30}},
    {GS_IDM, PART_STAB, 0, HW_WRITE, 70, 70, 0, "METAL", "FM BLIP", 0, 64, 127, 0, 0, 0, 72, 0, 0, 0, 0, 0, 6, NOFX},
    {GS_GARAGE, PART_STAB, 0, HW_CHORDS, 35, 50, 20, "HOUSE ORGAN", "TINE KEYS", "ORGAN", 127, 60, 127, TP_GS, 4, 48, 3, PR_GAR, 4, CT_SEVENTHS, CT_ADD9, 0, {F_HUMAN, 0, 15, 255, 255}},
    {GS_GARAGE, PART_BASS, 0, HW_LINE, 5, 10, 0, "SUB", "WARM BASS", 0, 127, 103, 0, TP_GB, 4, 31, 6, 2, 0, 0, 0, 0, {F_DYNAMIC, 60, 5, 255, 255}},
    {GS_GARAGE, PART_LEAD, 0, HW_HOOK, 55, 50, 15, "GLIDE LEAD", "TINE KEYS", 0, 100, 60, 0, 3, 4, 60, 2, 1, 0, 0, 0, 0, {F_ECHO, 40, 4, 2, 35}},
    {GS_GARAGE, PART_PAD, 0, HW_PAD, 25, 80, 40, "WARM PAD", "PAD", 0, 72, 64, 0, 0, 0, 15, 0, 0, 0, CT_SEVENTHS, CT_SEVENTHS, 0, NOFX},
    {GS_GARAGE, PART_BELL, 0, HW_HOOK, 45, 60, 20, "CELESTE", "TINE KEYS", 0, 107, 100, 0, 3, 4, 67, 2, 1, 0, 0, 0, 0, {F_HUMAN, 0, 20, 255, 255}},
    {GS_DOWNTEMPO, PART_STAB, 0, HW_CHORDS, 45, 70, 30, "TINE KEYS", "DRIFT KEYS", "E.PIANO", 59, 48, 67, TP_NS, 4, 48, 14, PR_DWN, 4, CT_SEVENTHS, CT_ADD9, 0, {F_WORN, 40, 12, 16, 60}},
    {GS_DOWNTEMPO, PART_BASS, 0, HW_LINE, 5, 15, 0, "SUB", "TAPE BASS", 0, 127, 108, 0, TP_NB, 4, 31, 12, 2, 0, 0, 0, 0, {F_HUMAN, 0, 20, 255, 255}},
    {GS_DOWNTEMPO, PART_PAD, 0, HW_PAD, 30, 100, 40, "DARK PAD", "WARM PAD", 0, 70, 72, 0, 0, 0, 15, 0, 0, 0, CT_SEVENTHS, CT_TRIADS, 0, NOFX},
    {GS_DOWNTEMPO, PART_LEAD, 0, HW_HOOK, 70, 80, 20, "TAPE LEAD", "FM LEAD", 0, 56, 30, 0, 7, 4, 60, 3, 2, 0, 0, 0, 0, {F_ECHO, 50, 3, 2, 35}},
    {GS_DOWNTEMPO, PART_BELL, 0, HW_HOOK, 60, 80, 20, "CELESTE", "MARIMBA", 0, 115, 115, 0, 7, 4, 67, 2, 1, 0, 0, 0, 0, {F_TINTIN, 0, 4, 0, 60}},
    {GS_ARCADE, PART_LEAD, 0, HW_HOOK, 35, 15, 0, "CHIP LEAD", "CHIP SAW", "CHIP PLUCK", 42, 62, 52, 17, 3, 67, 2, 1, 0, 0, 0, 0, NOFX},
    {GS_ARCADE, PART_BASS, 0, HW_LINE, 0, 0, 0, "CHIP BASS", 0, 0, 127, 0, 0, TP_CB, 4, 36, 5, 3, 0, 0, 0, 0, NOFX},
    {GS_ARCADE, PART_STAB, 0, HW_CHORDS, 30, 15, 0, "CHIP CHORD", "CHIP ARP", 0, 51, 50, 0, TP_CS, 4, 48, 6, PR_ARC, 5, CT_TRIADS, CT_TRIADS, 0, NOFX},
    {GS_ARCADE, PART_BELL, 0, HW_HOOK, 40, 20, 0, "CHIP PLUCK", "CHIP BELL", 0, 74, 75, 0, 17, 3, 72, 2, 1, 0, 0, 0, 0, NOFX},
    {GS_ARCADE, PART_PAD, 0, HW_PAD, 20, 50, 30, "CHIP PAD", "WAVE PAD", 0, 14, 54, 0, 0, 0, 13, 0, 0, 0, CT_TRIADS, CT_SUS2, 0, NOFX},
    /* AMBIENT's (a part picked on its PARTS: a build has the LANES and the pad) */
    {GS_AMBIENT, PART_PAD, 0, HW_PAD, 30, 110, 60, "WANDER PAD", "HOVER", "DEEP SPACE", 44, 30, 29, 0, 0, 15, 0, 0, 0, CT_SUS2, CT_ADD9, 0, {F_TIDES, 0, 255, 255, 255}},
    {GS_AMBIENT, PART_BASS, 0, HW_WRITE, 20, 50, 0, "SUB", "WARM BASS", 0, 127, 110, 0, 0, 0, 31, 0, 0, 0, 0, 0, 7, NOFX},
    {GS_AMBIENT, PART_LEAD, 0, HW_WRITE, 60, 100, 40, "BOWED", "TUBE FLUTE", "VOX", 127, 127, 127, 0, 0, 60, 0, 0, 0, 0, 0, 8, {F_ECHO, 0, 4, 6, 30}},
    {GS_AMBIENT, PART_BELL, 0, HW_WRITE, 70, 100, 40, "CHIMES", "BELL FIELD", "TEMPLE", 25, 53, 127, 0, 0, 60, 0, 0, 0, 0, 0, 9, {F_ECHO, 0, 5, 6, 30}},
    {GS_AMBIENT, PART_STAB, 0, HW_CHORDS, 50, 110, 60, "GLASS PAD", "HALO", "HOVER", 98, 112, 55, TP_AM, 2, 48, 16, PR_DUB, 4, CT_SUS2, CT_ADD9, 0, NOFX},
};
#ifdef OSS_TEST
static int gen_force_snd = -1;                          /* (the tests: one of the three sounds) */
#endif
static int build_style(uint32_t part, uint32_t style)   /* 1: built (as REC has it) */
{
    const rec_t *e = 0;
    uint32_t i, k, nth = part == PART_ACID ? nth_acid++ : 0u, jungle = style == GS_BREAKS && set.tempo >= 150u;
    slot_t *s;
    for (k = 0; k < 2u && !e; k++)                      /* the style's own; or (a part it has none of) the first style's that has it */
        for (i = 0; i < sizeof REC / sizeof REC[0] && !e; i++)
            if ((k || REC[i].style == style) && REC[i].part == part && REC[i].nth == (k ? 0u : nth > 1u ? 1u : nth)) e = &REC[i];
    if (!e) return 0;
    if (jungle && part == PART_BASS) sound("REESE", "SUB", 0);
    else if (jungle && part == PART_PAD) sound("JUNGLE PAD", "HALO", 0);
    else {
        const uint8_t lv[3] = {e->l1, e->l2, e->l3};
        uint32_t l;
#ifdef OSS_TEST
        if (gen_force_snd >= 0) { const char *const n3[3] = {e->s1, e->s2, e->s3}; sound(n3[gen_force_snd], 0, 0); l = lv[gen_force_snd]; } else
#endif
        l = lv[sound(e->s1, e->s2, e->s3)];
        if (l && (MASK & B_SOUND)) TR(T)->snd[S_LEVEL] = (uint8_t)(set.ntracks > 4u || l > 101u ? l : l * 5u / 4u);
#ifndef RECESS
#ifdef OSS_TEST
        if (gen_force_snd < 0)
#endif
        if (MASK & B_SOUND) other_sound(part, style);   /* (now and then any of its kind; always a little nudged) */
#endif
    }
    sends(e->d, e->r, e->c);
    for (k = 0, i = 0; i < T; i++) k += (uint32_t)is_top(i);   /* (the top lines before it) */
    if (k && (part == PART_LEAD || part == PART_BELL) && style != GS_AMBIENT) {
        if (MASK & B_RH && MASK & B_PI) { blank_steps(&tracks[T]); from_hook(k, style); }
        put(KIND_RH, R_STEPS); put(KIND_PI, P_STEPS);
    } else switch (e->how) {
    case HW_HOOK:
        if (MASK & B_RH && MASK & B_PI) { blank_steps(&tracks[T]); hook(e->t, e->nt, e->lo, e->gate, e->x1); trk_lock[T] = calm(style) ? KY_CHORD : KY_KEY; }
        put(KIND_RH, R_STEPS); put(KIND_PI, P_STEPS);
        break;
    case HW_LINE: line(TPL[e->t + rn(e->nt)], e->lo, e->gate, e->x1 != 0u); if (e->x1) bassist(e->x1 - 1); break;
    case HW_CHORDS: line(TPL[e->t + rn(e->nt)], e->lo, e->gate, 1); s = chords(PROG_S + e->x1, e->x2, 1u + (style == GS_TECHNO || style == GS_ACID || style == GS_DUBTECHNO || style == GS_GARAGE || style == GS_DOWNTEMPO), rn(2) ? e->ty1 : e->ty2); (void)s; break;
    case HW_PAD: pad_lane(e->lo, rn(2) ? e->ty1 : e->ty2); break;
    case HW_BREAKS: s = breaks(1, style); if (jungle) feel(s, XR_LENGTH, 7); bassist(e->x1 - 1); break;
    default: {                                          /* HW_WRITE */
        const __typeof__(WR[0]) *w = &WR[(uint32_t)(e->w ? e->w - 1 : 0)];
        uint32_t len = w->len == 1u ? (uint32_t)rr(13, 15) : w->len == 2u ? (uint32_t)rr(11, 15) : w->len == 3u ? (uint32_t)rr(7, 11) : w->len;
        uint32_t two = rn(2);
        wline(len, w->dens, w->glen, two ? w->rhy : w->rhy2, e->lo, w->range, rn(2) ? w->shape : w->shape2, two ? w->rep : w->rep2, w->vary, w->acc, w->slide);
        break;
    }
    }
    if (e->fx[0] && (!e->fx[1] || cx((int32_t)e->fx[1]))) {   /* its FX */
        s = put(KIND_FX, e->fx[0]);
        for (k = 0; k < 3u; k++) if (e->fx[2u + k] != 255u) kn(s, KIND_FX, k, (int32_t)e->fx[2u + k]);
    }
    if (e->style == GS_LOFI && part == PART_STAB) { s = put(KIND_FX, F_WARP); kn(s, KIND_FX, 0, 30); kn(s, KIND_FX, 2, 3); }   /* (worn) */
    if (cx(80) && part != PART_PAD && (style == GS_IDM || style == GS_AMBIENT)) put(KIND_FX, F_MUTATE);   /* (the strange end:
                                                         * it changes itself as it goes) */
    return 1;
}

/* ---- BEAT: the drum engine, on the last two tracks: a kick, and a kit (its notes its drums: the snare or the clap,
 * the hats, a perc), from the style's drum pattern (BREAKS'); COMPLEX: rolls, a little looser, some only now and then ---- */
static uint32_t beat_pat(uint32_t style)
{
    static const char *const TEK[4] = {"TECHNO", "ROLLING", "FOUR FLOOR", "MINIMAL"}, *const ACI[3] = {"ACID", "FOUR FLOOR", "TECHNO"};
    static const char *const IDM[5] = {"ELECTRO", "HALF TIME", "FOOTWORK", "BREAKBEAT", "DILLA"};
    if (style == GS_TECHNO) { if (gpat == 0xFFFFFFFFu || gpat_style != style) { gpat = breaks_find(TEK[rn(4)]); gpat_style = style; } return gpat; }
    if (style == GS_ACID) { if (gpat == 0xFFFFFFFFu || gpat_style != style) { gpat = breaks_find(ACI[rn(3)]); gpat_style = style; } return gpat; }
    if (style == GS_IDM) { if (gpat == 0xFFFFFFFFu || gpat_style != style) { gpat = breaks_find(IDM[rn(5)]); gpat_style = style; } return gpat; }
    return pat_for(style);
}
/* its sounds: a KIT for the whole build, one of the style's four, or (one build in four) any; the kick its kit's own, or
 * (one in three) another of the style's; then each knob nudged. The knobs start where the kits count from */
static const uint8_t STYLE_KIT[GS_N][4] = {
    {KT_808, KT_909, KT_MINIMAL, KT_ELECTRO},          /* RANDOM (a style of its own by then) */
    {KT_808, KT_DEEP, KT_MINIMAL, KT_TRIBAL},           /* AMBIENT (no beat) */
    {KT_GLITCH, KT_MINIMAL, KT_ELECTRO, KT_606},        /* IDM */
    {KT_909, KT_INDUSTRIAL, KT_MINIMAL, KT_TRIBAL},     /* TECHNO */
    {KT_909, KT_606, KT_808, KT_INDUSTRIAL},            /* ACID */
    {KT_DEEP, KT_MINIMAL, KT_808, KT_TRIBAL},           /* DUB TECHNO */
    {KT_ACOUSTIC, KT_DUSTY, KT_ELECTRO, KT_INDUSTRIAL}, /* BREAKS */
    {KT_909, KT_808, KT_TRIBAL, KT_606},                /* HOUSE */
    {KT_DUSTY, KT_ACOUSTIC, KT_DEEP, KT_808},           /* LO-FI */
    {KT_909, KT_808, KT_606, KT_MINIMAL},               /* GARAGE */
    {KT_DUSTY, KT_DEEP, KT_ACOUSTIC, KT_808},           /* DOWNTEMPO */
    {KT_606, KT_ELECTRO, KT_GLITCH, KT_808},            /* ARCADE (the kit's bits crushed) */
};
static const char *const KIT_SOUND[KT_N] = {"KIT", "808 KIT", "909 KIT", "606 KIT", "ELECTRO KIT", "ACOUSTIC KIT", "DUSTY KIT",
                                            "DEEP KIT", "MINIMAL KIT", "INDUSTRY KIT", "GLITCH KIT", "TRIBAL KIT"};
static const char *const KICK_SOUND[KT_N] = {"KICK 808", "KICK BOOM", "KICK THUMP", "KICK 606", "KICK ELECTRO", "KICK FELT",
                                             "KICK DUSTY", "KICK DEEP", "KICK MINIMAL", "KICK HARD", "KICK GLITCH", "KICK TRIBAL"};
static uint32_t gkit = KT_N, gkit_style, gkit_was = KT_N;
static uint32_t kit_for(uint32_t style)                 /* (never the last build's again) */
{
    if (gkit >= KT_N || gkit_style != style) {
        do gkit = rn(4) || style >= GS_GARAGE ? STYLE_KIT[style % GS_N][rn(4)] : rn(KT_N); while (gkit == gkit_was);
        gkit_was = gkit; gkit_style = style;
    }
    return gkit;
}
static void drum_nudge(uint8_t *q)
{
    static const uint8_t K[5] = {D_TUNE, D_DECAY, D_TONE, D_SNAP, D_PUNCH}, BY[5] = {1, 12, 14, 12, 14};
    uint32_t k;
    for (k = 0; k < 5u; k++) {
        int32_t v = (int32_t)q[K[k]] + (int32_t)rn(2u * BY[k] + 1u) - (int32_t)BY[k];
        q[K[k]] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
    }
}
static uint32_t lvl_vel(uint32_t lv) { return lv >= 3u ? 120u : lv == 2u ? 92u + rn(14) : 40u + rn(16); }
static void beat_steps(uint32_t pat, int kit, uint32_t style)
{
    track_t *tr = &tracks[T % NTRACK];
    uint32_t s, two = 0, len, snare = style == GS_TECHNO || style == GS_ACID || style == GS_HOUSE || style == GS_DUBTECHNO ? 51u : 50u;
    uint32_t perc = style == GS_HOUSE ? 55u : style == GS_TECHNO || style == GS_ACID ? 56u : 57u, sw0 = 32u, sw1 = 32u;
    if (!(MASK & B_RH) || !(MASK & B_PI)) return;
    if (kit && tr->snd[D_KIT]) {                        /* (a KIT: which percussion, and now and then the other snare, or its
                                                         * rim; a pattern with no percussion but busy hats: two of the
                                                         * hats' steps a bar play it, the rhythm as written) */
        uint32_t r = rn(6), hats = 0, any = 0;
        perc = 55u + rn(3);
        if (r == 4u) snare = snare == 50u ? 51u : 50u;
        if (r == 5u) snare = 52u;
        for (s = 0; s < 32u; s++) { any |= breaks_level(pat, 5, s); if (s < 16u) hats += breaks_level(pat, 3, s) != 0u; }
        if (!any && hats >= 6u) { sw0 = 2u + 4u * rn(2) + rn(2); sw1 = 10u + rn(2) * 4u + rn(2); }
    }
    blank_steps(tr);
    for (s = 0; s < 16u; s++) two |= kit ? (breaks_level(pat, 2, s) != breaks_level(pat, 2, s + 16u)) | (breaks_level(pat, 3, s) != breaks_level(pat, 3, s + 16u))
                                         : breaks_level(pat, 1, s) != breaks_level(pat, 1, s + 16u);
    len = two ? 32u : 16u;
    for (s = 0; s < len; s++) {
        uint32_t lv;
        if (!kit) {
            if ((lv = breaks_level(pat, 1, s)) != 0u) { tr->note[s] = 48u; tr->vel[s] = (uint8_t)lvl_vel(lv); tr->gate[s] = 8u; }
            continue;
        }
        if ((lv = breaks_level(pat, 2, s)) != 0u) tr->note[s] = (uint8_t)snare;   /* (the snare's first, the open hat, the hat, a perc) */
        else if ((lv = breaks_level(pat, 4, s)) != 0u) tr->note[s] = 58u;
        else if ((lv = breaks_level(pat, 3, s)) != 0u) tr->note[s] = (uint8_t)(s % 16u == sw0 || s % 16u == sw1 ? perc : 54u);
        else if ((lv = breaks_level(pat, 5, s)) != 0u) tr->note[s] = (uint8_t)perc;
        if (lv) { tr->vel[s] = (uint8_t)lvl_vel(lv); tr->gate[s] = 4u; }
    }
    if (kit && cx(55)) {                                /* (some only now and then: TRIG's conditions) */
        uint32_t k, d = 0;
        for (k = 0; k < 24u && d < 2u; k++) {
            uint32_t at = rn(len);
            if (tr->note[at] <= 127u || at % 2u == 0u) continue;
            tr->note[at] = 54u; tr->vel[at] = (uint8_t)(55u + rn(20)); tr->gate[at] = 3u;
            stx[T % NTRACK].cond[at] = (uint8_t)(rn(2) ? CD_AB : CD_AB + 1u + rn(2));   /* (1:2, 2:2 or 1:3) */
            d++;
        }
    }
    tr->len = (uint8_t)len; tr->div = 1u;
    put(KIND_RH, R_STEPS); put(KIND_PI, P_STEPS);
}
static void beat_kick(uint32_t style)
{
    uint32_t kt = kit_for(style);
    if (kt && rn(3) == 0u) kt = STYLE_KIT[style % GS_N][rn(4)];
    sound(!kt && (style == GS_TECHNO || style == GS_ACID || style == GS_HOUSE) ? "KICK 909" : KICK_SOUND[kt], 0, 0);
    sends(0, style == GS_DUBTECHNO ? 30 : 6, 0);
    if (MASK & B_SOUND) {
        uint8_t *q = TR(T)->snd;
        if (style == GS_DUBTECHNO) { q[D_DECAY] = 70; q[D_TONE] = 25; }   /* (deep and soft) */
        if (style == GS_LOFI) q[S_LOFI] = 40;
        if (style == GS_ARCADE) { q[S_CRUSH] = 45; q[S_LOFI] = 30; }   /* (a console's drums) */
        if ((style == GS_TECHNO || style == GS_ACID || style == GS_HOUSE) && q[S_DRIVE] < 25u) q[S_DRIVE] = 25;   /* (up front, as the 909's) */
        drum_nudge(q);
    }
    trk_lock[T % NTRACK] = 0;                           /* (the notes: drums, not the key's) */
    beat_steps(beat_pat(style), 0, style);
    if (style == GS_LOFI || style == GS_BREAKS || style == GS_DOWNTEMPO) human(25);
}
static void beat_kit(uint32_t style)
{
    slot_t *s;
    static const uint8_t LV[GS_N] = {75, 75, 127, 85, 65, 84, 112, 95, 127, 95, 120, 95};   /* (LEVEL, eight tracks: the kit a little under
                                                         * the kick, the breaks' and boom bap's snares up) */
    uint32_t kt = kit_for(style);
    sound(KIT_SOUND[kt], 0, 0);
    sends(style == GS_DUBTECHNO ? 60 : style == GS_IDM ? 30 : 8, style == GS_DUBTECHNO ? 60 : 20, 0);
    if (MASK & B_SOUND) {
        uint8_t *q = TR(T)->snd;
        q[S_LEVEL] = (uint8_t)(set.ntracks > 4u || LV[style % GS_N] > 101u ? LV[style % GS_N] : LV[style % GS_N] * 5u / 4u);
        if (style == GS_LOFI) { q[S_LOFI] = 50; if (!kt) q[D_TONE] = 50; }
        if (style == GS_DOWNTEMPO) q[S_LOFI] = 25;
        if (style == GS_ARCADE) { q[S_CRUSH] = 60; q[S_LOFI] = 45; }
        if ((style == GS_TECHNO || style == GS_ACID) && q[S_DRIVE] < 30u) q[S_DRIVE] = 30;
        drum_nudge(q);
    }
    trk_lock[T % NTRACK] = 0;
    beat_steps(beat_pat(style), 1, style);
    if (style == GS_IDM && cx(70)) {                   /* (rolls: IDM's only, the FM-1's time) */
        s = put(KIND_FX, F_RATCHET); kn(s, KIND_FX, 0, rr(2, 3)); kn(s, KIND_FX, 1, 8 + (int32_t)gen.complexity / 6);
    }
    if (style == GS_HOUSE || style == GS_LOFI || style == GS_BREAKS || style == GS_GARAGE || style == GS_DOWNTEMPO || (cx(70) && style != GS_ARCADE)) human(style == GS_LOFI ? 45 : 25);
}
#endif

/* ---- the parts ---- */
static void build_part(uint32_t part, uint32_t style)
{
    int32_t r = (int32_t)(set.key_root % 12u);
    slot_t *s;
#ifndef RECESS
    static const uint8_t TO[PART_KIT + 1u] = {PART_BASS, PART_STAB, PART_BELL, PART_BELL, PART_LEAD};   /* (an old set's drum
                                                         * part, a melodic one: the kick and the kit are BEAT's) */
    if (part == PART_KICK) { beat_kick(style); return; }
    if (part == PART_HAT) { beat_kit(style); return; }
    if (part <= PART_KIT) part = TO[part];
    build_style(part, style);                           /* (every melodic part: the style's, or another's) */
    (void)r; (void)s;
#else
    if (build_new(part, style)) {
        if (cx(80) && part != PART_PAD) put(KIND_FX, rn(2) ? F_MUTATE : F_WARP);   /* (the strange end) */
        return;
    }
    switch (part) {
#ifdef RECESS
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
#endif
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
        put(KIND_RH, R_STEPS);                          /* a chord lane: its steps the progression, a bar each, the whole chord */
        write_prog(13);
        s = put(KIND_PI, P_CHORDS);
        kn(s, KIND_PI, 0, PG_WRITTEN); kn(s, KIND_PI, 2, 4); kn(s, KIND_PI, 3, rr(0, 2)); kn(s, KIND_PI, 4, 3 + rr(0, 1));
        kn(s, KIND_PI, 5, cx(45) ? (rn(2) ? CT_SEVENTHS : CT_ADD9) : CT_TRIADS);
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
    if (style == GS_LOFI && part != PART_ACID) { slot_t *h = put(KIND_FX, F_HUMAN); kn(h, KIND_FX, 0, 40); }   /* (LO-FI: played,
                                                         * not placed) */
    if (style == GS_DUBTECHNO && (part == PART_BELL || part == PART_LEAD)) { slot_t *e = put(KIND_FX, F_ECHO); kn(e, KIND_FX, 0, 4); }
    if (cx(80)) {                                       /* the strange end: it changes itself as it goes */
        uint32_t m = part <= PART_KIT ? F_ERODE : rn(2) && part != PART_PAD ? F_MUTATE : F_WARP;   /* (a chord lane's chords
                                                         * as written: the others follow them) */
        put(KIND_FX, m);
    }
#endif
}

#ifdef RECESS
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
#else
static void build_kit(uint32_t style)                   /* LANES: each lane emptied, then rolled by its sound, as HOME > DICE
                                                         * does; IDM: some their own length */
{
    uint32_t l, k;
    for (l = 0; l < NLANE; l++)                         /* (first every lane emptied: the pool's slots back) */
        for (k = 0; k < NSLOT; k++) slot_type(NTRACK + l, k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX,
                                              k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI, 0);
    for (l = 0; l < NLANE; l++) {
        lanes[l].mute = 0; lanes[l].div = 1u; lane_drift[l] = 0;
        lanes[l].len = (uint8_t)(style == GS_IDM && l >= 2u && cx(35) ? rr(11, 15) : 16);
        lane_dice(l, 1u | (cx(50) ? 4u : 0u), gen.complexity / 2u);
    }
}
#endif

#ifndef RECESS
static void ambient_lanes(void);
static const struct { const char *n[3]; uint8_t hold, divlo, divhi; } A[NLANE] = {   /* AMBIENT's lanes (five of them heard: more
                                                         * room; the last three muted, for you to bring in) */
    {{"BELL FIELD", "TEMPLE", "GLASS RAIN"}, 0, 5, 7}, {{"KALIMBA", "MUSIC BOX", "HARP"}, 0, 6, 8},
    {{"WANDER PAD", "DEEP SPACE", "COMB CLOUD"}, 1, 13, 15}, {{"TUBE FLUTE", "BOWED", "FIDDLE"}, 0, 9, 11},
    {{"NIGHT AIR", "RAIN", "UNDERWATER"}, 0, 11, 13}, {{"CHIMES", "BOWL", "CHIMES"}, 0, 6, 8}, {{"HOVER", "HALO", "HOVER"}, 0, 9, 11},
    {{"BOWL", "CHIMES", "BOWED"}, 0, 6, 8}};             /* (three engines only: resonators, swarms, a texture. Each engine's
                                                         * code is the flash cache's to keep: more of them, and the FM-1 runs
                                                         * out of time) */
static void amb_sound(uint32_t l, uint32_t i)           /* a lane's sound, the i-th of its three */
{
    uint8_t *q = lanes[l % NLANE].snd;
    sound_preset(q, sound_preset_of(A[l % NLANE].n[i % 3u]));
    if (q[S_ENGINE] == E_DRUMS) sound_engine(q, E_SWARM);   /* (never a drum here) */
    if (q[S_ENGINE] == E_SWARM) q[W_VOICES] = (uint8_t)(A[l % NLANE].hold ? 0u : 1u);   /* (3 or 5 oscillators, not 7: the FM-1's
                                                         * time, many of them ringing at once) */
    q[S_LEVEL] = (uint8_t)(q[S_LEVEL] * 11u / 20u);     /* (eight at once, their tails over each other: quieter) */
    q[S_REVERB] = (uint8_t)(80u + rn(40)); q[S_DELAY] = (uint8_t)(20u + rn(50));
    q[S_PAN] = (uint8_t)(24u + rn(80));
}
static void drone_pad(uint32_t t)                       /* AMBIENT's pad: a chord every four bars, held to the next, moving */
{
    slot_t *s;
    uint32_t k;
    T = t % NTRACK; MASK = B_SOUND | B_RH | B_PI | B_FX;
    for (k = 0; k < NRH; k++) slot_type(T, KIND_RH, k, 0);
    for (k = 0; k < NPI; k++) slot_type(T, KIND_PI, k, 0);
    for (k = 0; k < NFX; k++) slot_type(T, KIND_FX, k, 0);
    if (!(tracks[T].dest & 3u)) tracks[T].dest = DEST_VOICE;
    tracks[T].mute = 0;
    trk_lock[T] = KY_KEY;
    sound("WANDER PAD", "HOVER", "DEEP SPACE");         /* (a swarm: as the lanes' pads, no fourth engine) */
    if (MASK & B_SOUND) tracks[T].snd[W_VOICES] = 3u;   /* (CHORD: the whole chord on one voice, its notes 5 or 7
                                                         * oscillators: the FM-1's time) */
    sends(30, 110, 60);
    if (MASK & B_SOUND) tracks[T].snd[S_LEVEL] = (uint8_t)(tracks[T].snd[S_LEVEL] * 7u / 10u);
    put(KIND_RH, R_STEPS);                              /* a chord lane: 4 or 8 chords, two bars each, held to the next */
    write_prog(15);
    s = put(KIND_PI, P_CHORDS);
    kn(s, KIND_PI, 0, PG_WRITTEN); kn(s, KIND_PI, 2, 4); kn(s, KIND_PI, 4, 3 + rr(0, 1));
    kn(s, KIND_PI, 5, rn(3) == 0u ? CT_TRIADS : rn(2) ? CT_SUS2 : CT_ADD9);
    put(KIND_FX, F_TIDES);                              /* (always moving) */
}
#endif
/* one chord lane: the first track whose CHORDS is WRITTEN leads; every CHORDS just built on another (a second pad, the
 * stabs) follows it: THE CHORD (a second pad a note of it at a time, as the stabs: the voices are ten) */
static void follow_written(uint32_t built)
{
    uint32_t t, i, lead = NTRACK, n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, stab = 0;
    for (t = 0; t < n && lead == NTRACK; t++)
        for (i = 0; i < NPI; i++) if (tracks[t].pi[i].type == P_CHORDS && slot_get(&tracks[t].pi[i], KIND_PI, 0) == PG_WRITTEN) lead = t;
    if (lead == NTRACK) return;
    for (t = 0; t < n; t++)
        if (t != lead)
            for (i = 0; i < NPI; i++)
                if (tracks[t].pi[i].type == P_CHORDS) {
#ifndef RECESS
                    if (gen.part[t] == PART_STAB) {     /* (OLDSCHOOL: the stabs the whole chord; the pad a note of it in
                                                         * turn, then) */
                        if (built >> t & 1u) slot_set(&tracks[t].pi[i], KIND_PI, 0, PG_THECHORD);
                        stab |= slot_get(&tracks[t].pi[i], KIND_PI, 0) == PG_THECHORD;
                        continue;
                    }
#endif
                    if (!(built >> t & 1u)) continue;
                    slot_set(&tracks[t].pi[i], KIND_PI, 0, PG_THECHORD);
                    if (slot_get(&tracks[t].pi[i], KIND_PI, 2) >= 4) slot_set(&tracks[t].pi[i], KIND_PI, 2, rr(0, 3));
                }
    if (stab && built >> lead & 1u && gen.part[lead] == PART_PAD)
        for (i = 0; i < NPI; i++) if (tracks[lead].pi[i].type == P_CHORDS) slot_set(&tracks[lead].pi[i], KIND_PI, 2, 3);
}
#ifndef RECESS
/* ---- COMPLEX ALL (past 100): the style's notes, chords and beat, and from a deck of every module (bar those that need
 * your input or gear) 2 to 6 more on each track, their knobs rolled as the module DICE rolls them. The deck is dealt
 * on from build to build, so every one comes up before it's shuffled again ---- */
static uint16_t deck[128];                              /* kind << 8 | type */
static uint32_t deck_n, deck_at;
static uint8_t deck_no;                                 /* (which shuffle: from its own dice, so a build can deal the same again) */
#ifdef OSS_TEST
static uint8_t deck_got[NTRACK];
uint32_t gen_dealt(uint32_t t) { return deck_got[t % NTRACK]; }   /* (the tests: how many the last ALL build dealt there) */
#endif
static int deck_ok(uint32_t kind, uint32_t ty)
{
    if (kind == KIND_RH) return ty != R_STEPS && ty != R_THRESHOLD;
    if (kind == KIND_PI) return ty != P_STEPS && ty != P_LISTEN && ty != P_MODULATOR;
    return ty != F_CCOUT && ty != F_TRADE;
}
static void deck_make(uint32_t no, uint32_t at)
{
    uint32_t kind, j, n, was = urnd_at(0x9E3779B9u * (no + 1u));
    deck_no = (uint8_t)no; deck_n = 0;
    for (kind = KIND_RH; kind <= KIND_FX; kind++)
        for (j = 1u, n = npick(kind); j < n && deck_n < sizeof deck / sizeof deck[0]; j++) {
            uint32_t ty = mod_at(kind, j);
            if (ty && deck_ok(kind, ty)) deck[deck_n++] = (uint16_t)(kind << 8 | ty);
        }
    for (j = deck_n; j > 1u; j--) { uint32_t i = rn(j); uint16_t q = deck[j - 1u]; deck[j - 1u] = deck[i]; deck[i] = q; }
    deck_at = at;
    urnd_at(was);
}
static void deck_shuffle(void) { deck_make((deck_no + 1u) & 255u, 0); }
static int has_room(uint32_t t, uint32_t kind)
{
    uint32_t k, n = stack_size(kind);
    for (k = 0; k < n; k++) if (!slot_of(t, kind, k)->type) return 1;
    return 0;
}
static int core(uint32_t kind, uint32_t ty)             /* (what carries the part: its written line, chords, break, bass) */
{
    if (kind == KIND_RH) return ty == R_STEPS || ty == R_BREAKS;
    return kind == KIND_PI && (ty == P_STEPS || ty == P_CHORDS || ty == P_BASSIST);
}
static void deck_strip(uint32_t t, uint32_t drums)      /* the style's other modules out (the drums keep their rhythm and notes) */
{
    uint32_t kind, k, n, has;
    for (kind = KIND_RH; kind <= KIND_FX; kind++) {
        n = stack_size(kind);
        if (drums && kind != KIND_FX) continue;
        for (k = 0, has = 0; k < n; k++) has |= core(kind, slot_of(t, kind, k)->type);
        for (k = 0; k < n; k++) {
            uint32_t ty = slot_of(t, kind, k)->type;
            if (!ty || core(kind, ty)) continue;
            if (!has && kind != KIND_FX) { has = 1u; continue; }   /* (no line of its own: its first module stays) */
            slot_type(t, kind, k, 0);
        }
    }
}
static void deck_deal(uint32_t t, uint32_t on_lanes)       /* 2 to 6 cards (the LANES: on the lanes that play) */
{
    uint32_t want = 2u + rn(5), got = 0, look, tries;
    for (tries = 0; got < want && tries < 16u; tries++) {
        uint32_t kind, ty, tt = t, l;
        int i;
        if (deck_at >= deck_n) deck_shuffle();
        if (on_lanes) {                                 /* (a lane that plays, at random) */
            uint32_t n8;
            for (n8 = 0, l = rn(NLANE); n8 < 8u && lanes[l].mute; n8++) l = rn(NLANE);
            tt = NTRACK + l;
        }
        for (look = deck_at; look < deck_n && !has_room(tt, deck[look] >> 8); look++) ;
        if (look >= deck_n) {                           /* (what's left fits nowhere here: a new deck, if it has under two) */
            if (on_lanes) continue;
            if (got >= 2u) break;
            deck_shuffle(); continue;
        }
        { uint16_t q = deck[look]; deck[look] = deck[deck_at]; deck[deck_at] = q; }
        kind = deck[deck_at] >> 8; ty = deck[deck_at] & 0xFFu; deck_at++;
        if ((i = slot_add(tt, kind)) < 0) continue;      /* (the lanes' modules all in use) */
        if (slot_type(tt, kind, (uint32_t)i, ty) < 0) continue;
        slot_dice(tt, kind, (uint32_t)i);
        got++;
    }
#ifdef OSS_TEST
    deck_got[t % NTRACK] = (uint8_t)got;
#endif
}
#endif

static void build(uint32_t t, uint32_t part, uint32_t style, uint32_t mask)
{
    uint32_t k;
#ifndef RECESS
    if (gen.style % GS_N == GS_AMBIENT && mask == (B_SOUND | B_RH | B_PI | B_FX)) {   /* AMBIENT: the LANES' loops, or the pad */
        if (t % NTRACK == kit_track()) { ambient_lanes(); gen.part[t % NTRACK] = PART_KIT; if (gen.complexity > 100u) deck_deal(t, 1u); }
        else { drone_pad(t); gen.part[t % NTRACK] = PART_PAD; if (gen.complexity > 100u) { deck_strip(t % NTRACK, 0); deck_deal(t % NTRACK, 0); } }
        (void)part; (void)style;
        return;
    }
#endif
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
        if (tracks[T].len < 1u || tracks[T].len > 32u || tracks[T].div != 1u) tracks[T].len = 16u;
        tracks[T].div = 1u;                             /* (a chord lane's slow DIVIDER: not for the part after it) */
        gen.part[T] = (uint8_t)part;
        trk_lock[T] = KY_KEY;                           /* (a part from new: in the key) */
#ifndef RECESS
        tracks[T].len = 16u; blank_steps(&tracks[T]);   /* (nothing left from before: a module's part plays its own bars) */
        if (part == PART_BASS && (style == GS_BREAKS || style == GS_LOFI)) tracks[T].len = 32u;   /* (the break's two bars) */
#endif
    }
    build_part(part, style);
#ifndef RECESS
    if (gen.complexity > 100u && mask == (B_SOUND | B_RH | B_PI | B_FX)) { deck_strip(T, part == PART_KICK || part == PART_HAT); deck_deal(T, 0); }
#endif
}

#ifndef RECESS
static uint32_t is_extra(uint32_t t)                    /* its part is past the style's own 3, 4 or 5 */
{
    uint32_t i, own = 0;
    for (i = 0; i < t; i++) own += gen.part[i] < PART_N && gen.part[i] != PART_KICK && gen.part[i] != PART_HAT;
    return own >= 3u + (gen.complexity >= 50u) + (gen.complexity >= 80u) && gen.part[t] < PART_N && gen.part[t] != PART_KICK && gen.part[t] != PART_HAT;
}
static void extra_sound(uint32_t t, uint32_t part)      /* its sound on an engine the piece already plays (each one more costs the
                                                         * FM-1's flash cache, whatever it plays: eight parts on five engines
                                                         * crackled) */
{
    uint8_t *q = tracks[t % NTRACK].snd;
    uint32_t i, n = 0, pick = 0, used = 0, np = sound_npresets(), kind = part == PART_LEAD ? PK_LEAD : PK_KEYS;
    for (i = 0; i < NTRACK; i++) if (!is_extra(i) && gen.part[i] < PART_N && gen.part[i] != PART_KICK && gen.part[i] != PART_HAT) used |= 1u << tracks[i].snd[S_ENGINE] % E_N;
    used &= 1u << E_ANALOG | 1u << E_FM | 1u << E_WAVE | 1u << E_PHASE | 1u << E_ORGAN;   /* (never one more swarm) */
    if (used >> q[S_ENGINE] % E_N & 1u) return;
    for (i = 0; i < np; i++) if (sound_kind(i) == kind && used >> sound_engine_of(i) & 1u && !rn(++n)) pick = i;
    if (n) {
        uint8_t dl = q[S_DELAY], rv = q[S_REVERB], ch = q[S_CHORUS];
        sound_preset(q, pick);
        q[S_LEVEL] = (uint8_t)(q[S_LEVEL] * 4u / 5u); q[S_DELAY] = dl; q[S_REVERB] = rv; q[S_CHORUS] = ch;
        sound_nudge(q, 8u, urnd);
    }
}
static void build_extra(uint32_t t, uint32_t part, uint32_t style)   /* a part past the style's own: a little sparser (IDM's and
                                                         * BREAKS' own are busy: half) */
{
    uint8_t d = gen.density;
    gen.density = (uint8_t)(style == GS_IDM || style == GS_BREAKS ? d / 2u : d * 3u / 4u);
    build(t, part, style, B_SOUND | B_RH | B_PI | B_FX);
    gen.density = d;
    extra_sound(t, part);
}
#endif
static void style_world(uint32_t style);
#if !defined RECESS && defined OSS_TEST
uint32_t gen_rec_n(void) { return sizeof REC / sizeof REC[0]; }
uint32_t gen_rec_style(uint32_t i) { return REC[i % gen_rec_n()].style; }
const char *gen_rec_sound(uint32_t i, uint32_t j) { const rec_t *e = &REC[i % gen_rec_n()]; return j == 0u ? e->s1 : j == 1u ? e->s2 : j == 2u ? e->s3 : 0; }
const char *gen_rec_build(uint32_t i, uint32_t j, uint32_t t)   /* (the tests: REC's i-th part on track t, its j-th sound; 0: none) */
{
    const rec_t *e = &REC[i % gen_rec_n()];
    const char *const n3[3] = {e->s1, e->s2, e->s3};
    if (j > 2u || !n3[j]) return 0;
    gen.style = e->style == GS_AMBIENT ? GS_TECHNO : e->style;
    style_world(e->style);
    gstyle = e->style; nth_acid = e->nth; gen_force_snd = (int)j;
    build(t, e->part, e->style, B_SOUND | B_RH | B_PI | B_FX);
    gen_force_snd = -1;
    return n3[j];
}
#endif
static void style_world(uint32_t style)                 /* none kept: the key and the shared effects, in the style */
{
    static const uint8_t MOODS[GS_N][4] = {{1, 2, 3, 5}, {5, 7, 3, 1}, {3, 5, 8, 1}, {2, 3, 4, 2}, {2, 4, 2, 4},
                                           {2, 3, 2, 3}, {2, 3, 4, 2}, {3, 2, 1, 6}, {1, 3, 2, 5},
#ifndef RECESS
                                           {2, 3, 2, 3}, {2, 3, 10, 2}, {1, 2, 1, 3},
#endif
                                           };
#ifdef RECESS
    static const uint8_t BPM[GS_N][2] = {{90, 130}, {60, 85}, {90, 140}, {126, 134}, {124, 132},
                                         {118, 124}, {125, 135}, {120, 126}, {72, 88}};   /* (BREAKS: or 165-175, jungle) */
#else
    static const uint8_t BPM[GS_N][2] = {{90, 130}, {60, 90}, {85, 160}, {130, 138}, {130, 142},
                                         {116, 124}, {128, 138}, {120, 126}, {70, 90}, {130, 136}, {84, 98}, {140, 168}};   /* (BREAKS: or 170-176, jungle) */
#endif
    static const uint8_t SWING[GS_N][2] = {{0, 0}, {0, 0}, {0, 12}, {0, 0}, {0, 8}, {0, 6}, {0, 10}, {6, 16}, {22, 34},
#ifndef RECESS
                                           {20, 30}, {8, 18}, {0, 0},
#endif
                                           };
    set.key_root = (uint8_t)rn(12);
    set.mood = MOODS[style][rn(4)];
    if (!set.clock && midi_cfg.link != 2u) {            /* (following a clock or a LINK: its tempo stays) */
#ifdef RECESS
        if (style == GS_BREAKS && rn(2)) set.tempo = (uint8_t)rr(165, 175);
#else
        if (style == GS_BREAKS && rn(2)) set.tempo = (uint8_t)rr(170, 176);
#endif
        else set.tempo = (uint8_t)rr(BPM[style][0], BPM[style][1]);
    }
    set.swing = (uint8_t)rr(SWING[style][0], SWING[style][1]);
    gpat = 0xFFFFFFFFu;                                 /* (a new world: a new pattern, a new KIT) */
#ifndef RECESS
    gkit = KT_N;
#endif
    fx_defaults();
    switch (style) {
    case GS_AMBIENT: fxs[X_RDECAY] = 72; fxs[X_RSIZE] = 90; fxs[X_DTIME] = 7; fxs[X_DFEED] = 55; fxs[X_WASH] = 50; fxs[X_RMOTION] = 70; break;
    case GS_IDM: fxs[X_DTIME] = (uint8_t)rr(1, 6); fxs[X_DFEED] = 40; fxs[X_RDECAY] = 55; fxs[X_RMOTION] = 70; break;
    case GS_TECHNO: fxs[X_RDECAY] = 40; fxs[X_DTIME] = 7; fxs[X_DFEED] = 35; fxs[X_WASH] = 15; break;
    case GS_ACID: fxs[X_RDECAY] = 35; fxs[X_DTIME] = 7; fxs[X_DFEED] = 45; break;
    case GS_DUBTECHNO: fxs[X_RDECAY] = 70; fxs[X_RSIZE] = 85; fxs[X_DTIME] = (uint8_t)(rn(2) ? 7 : 9); fxs[X_DFEED] = 72; fxs[X_WASH] = 60;
        fxs[X_RMOTION] = 50; break;
    case GS_BREAKS: fxs[X_RDECAY] = 45; fxs[X_DTIME] = 7; fxs[X_DFEED] = 35; fxs[X_WASH] = 20; break;
    case GS_HOUSE: fxs[X_RDECAY] = 45; fxs[X_DTIME] = 7; fxs[X_DFEED] = 30; fxs[X_WASH] = 10; break;
    case GS_LOFI: fxs[X_RDECAY] = 55; fxs[X_RSIZE] = 50; fxs[X_DTIME] = 5; fxs[X_DFEED] = 25; break;
#ifndef RECESS
    case GS_GARAGE: fxs[X_RDECAY] = 45; fxs[X_DTIME] = 7; fxs[X_DFEED] = 35; fxs[X_WASH] = 15; break;
    case GS_DOWNTEMPO: fxs[X_RDECAY] = 62; fxs[X_RSIZE] = 75; fxs[X_DTIME] = 7; fxs[X_DFEED] = 45; fxs[X_WASH] = 30; break;
    case GS_ARCADE: fxs[X_RDECAY] = 25; fxs[X_RSIZE] = 30; fxs[X_DTIME] = 5; fxs[X_DFEED] = 30; break;
#endif
    default: fxs[X_DTIME] = (uint8_t)rr(2, 10); fxs[X_RDECAY] = (uint8_t)rr(30, 75); break;
    }
}

static uint32_t style_of(uint32_t t)                    /* RANDOM: a style for each track (OLDSCHOOL: the build's own) */
{
    (void)t;
#ifndef RECESS
    if (gen.style % GS_N == GS_RANDOM) return gstyle % GS_N ? gstyle % GS_N : GS_TECHNO;
#endif
    return gen.style % GS_N == GS_RANDOM ? 1u + rn(GS_N - 1u) : gen.style % GS_N;
}

#ifndef RECESS
static void empty_track(uint32_t t)                     /* (nothing on it: no modules, no steps) */
{
    seq_clear_track(t);
    slot_type(t, KIND_RH, 0, 0); slot_type(t, KIND_PI, 0, 0);
    tracks[t].dest = DEST_VOICE;
    gen.part[t] = PART_N;
}
static uint32_t extra_part(uint32_t style, uint32_t np, uint32_t j)   /* the j-th part past the style's np: the style's others, then
                                                         * leads and bells by turns, none twice in a row (no second pad or bass) */
{
    uint32_t k = np, p = PART_N, was;
    for (;; j--) {
        was = p;
        do p = k < 5u ? RECIPE[style % GS_N][k] : k & 1u ? PART_LEAD : PART_BELL; while (k++ < 9u && (p == PART_PAD || p == PART_BASS || p == was));
        if (!j) return p;
    }
}
static uint32_t plan(uint32_t t, uint32_t style, uint32_t n, uint32_t all)   /* what a build in this style puts on track t of n
                                                         * (PART_N: nothing; not all: B's own to come) */
{
    uint32_t nb = n >= 3u ? 2u : 0u;
    uint32_t np = 3u + (gen.complexity >= 50u) + (gen.complexity >= 80u), k, i = 0;
    t %= NTRACK;
    if (t >= n) return PART_N;
    if (t >= n - nb) return t == n - 2u ? PART_KICK : PART_HAT;
    for (k = 0; k < t; k++) if (!(gen.lock >> k & 1u)) i++;
    return i < np ? RECIPE[style % GS_N][i] : all ? extra_part(style, np, i - np) : PART_N;
}
uint32_t gen_plan(uint32_t t, uint32_t style) { return plan(t, style, set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, !set.song_on); }
uint32_t gen_style_part(uint32_t style, uint32_t t)    /* (PICK) what a build in this style puts on track t, as the tracks are now */
{
    uint32_t n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, lt, pt;
    t %= NTRACK;
    if (gen.lock >> t & 1u) return gen.part[t];
    if (style % GS_N != GS_AMBIENT) return plan(t, style, gen_tracks, 1u);   /* (as TRACKS will have it) */
    amb_tracks(n, &lt, &pt);
    return t == lt ? PART_KIT : t == pt ? PART_PAD : PART_N;
}
#endif
#ifndef RECESS
/* ---- SONG ON: the sections too, all eleven, and the song through them: one of the style's three forms, each entry its
 * section (I INTRO, A, a A2, B, b B2, C, D, U BUILD, P DROP, X BREAK, O OUTRO), its bars and its ENDING (. CUT, F FILL,
 * R RISER, K NO KICK, S SILENCE, T STUTTER, D FADE, ? SURPRISE) ---- */
static const char *const FORM[GS_N - 1u][3] = {
    /* AMBIENT */     {"I16DA32Da16DB32DC32DX16DD32DO16D", "X16DI16DA32DB32Db16DC32DO16D", "I24DB32DC16DA32Da16DX16DD32DO16D"},
    /* IDM */         {"I6TA12?a7?X5RD10TB14?b6SC11?U4RP9TO6D", "X5DA9TB12?C7SU6RP13?a5TO5D", "I7?A11?C4TB9?b7KU4RD13KX6?P10?O5D"},
    /* TECHNO */      {"I16FA16.a16KU8RP16Fa16FB16SX16.U8RP32KO16.", "I16KA32FB16SC16FU8RP16TD16FX16RP32TO8.", "I8FA16Fa16KX8RP16FB16Fb16SC16FU8RP32FO16."},
    /* ACID */        {"I8FA16Ta16FU8RP16KB16FC8FU8RP32FO8.", "I16FA16Fa16FX8RP16TB16FD16KU8RP16FO8.", "I8KA16FB16Sb16FX16RP16TD16TU8RP16FO8."},
    /* DUB TECHNO */  {"I16DA32Da16DX16DB32KC16DA32DO16D", "X16DI16FA32DB16Db16DC16DU16RP32DO16D", "I32DA32KD16DX16DB32Db16DO16D"},
    /* BREAKS */      {"I8FA16FU4RP16Ta16KX16RP16FB16FD16FO8.", "I16FU8RP16TA16FB16SX8RP16Sb16FC16FU4RP16FO8.", "I8SA16Ta16FX8.U8RP16KC16FB16TP16TO8."},
    /* HOUSE */       {"I16FA16Fa16KU8RP16FB16Fb16FX8.U8RP16FO16.", "I8FA16FB16KC16SX16RP16FD16Fa16FP16FO8.", "I16FA16Ka16FX8FU8RP16FB16SD16FU8RP16FO16."},
    /* LO-FI */       {"I4.A8.a8FB8.b8FX4.C8FA8.a8FO4D", "A8.a8.X4FB8.C8SD8FX4.A8FO4D", "I8.A8FB8Fb8.X8DC8.D8FA8.O8D"},
    /* GARAGE */      {"I8FA16Fa16KB16FX8SU4RP16Fb16FD16FO8.", "I16FA16Ka16FU8RP16TC16FB16SX8RP16FO8.", "A8Fa16FB16Sb16FX8RP16KD16Fa16FO8."},
    /* DOWNTEMPO */   {"I8DA16Fa16.B16FX8DC16FB16DD16FA16.O8D", "X8DA16.a16FB16Kb16FC8DU8RP16FO8D", "I8.A16FB16Fa16SX8DD16Fb16FA16DO8D"},
    /* ARCADE */      {"I4FA8Fa8FB8RP8FC8FB8FU4RP8TD8FO4.", "A8FB8Fa8TC8SX4RP8Fb8FD8FU4RP8FO4S", "I4TA8Fa8KB8Fb8TX8RP16FC8FD8FP8FO4."},
};
static uint8_t form_was = 0xFFu;                        /* (never the form before) */
static void write_form(uint32_t style)
{
    static const char SEC[] = "IAaBbCDUPXO", END[] = ".FRKSTD?";   /* (as the scenes; as SE_*) */
    static const uint8_t HITS[4] = {SE_FILL, SE_NOKICK, SE_SILENCE, SE_STUTTER};
    uint32_t i, k, f;
    const char *q;
    do f = (style ? style - 1u : GS_TECHNO - 1u) % (GS_N - 1u) * 3u + rn(3); while (f == form_was);
    form_was = (uint8_t)f;
    q = FORM[f / 3u][f % 3u];
    for (i = 0; i < NSONG; i++) {
        uint32_t b = 0, e;
        if (!*q) { song[i].scene = SONG_END; song[i].bars = 4u; song_end[i] = SE_CUT; continue; }
        for (k = 0; k < NSCENE - 1u && SEC[k] != *q; k++) {}
        song[i].scene = (uint8_t)k; q++;
        while (*q >= '0' && *q <= '9') b = b * 10u + (uint32_t)(*q++ - '0');
        for (e = 0; e < SE_N - 1u && END[e] != *q; e++) {}
        q++;
        if ((e == SE_FILL || e == SE_NOKICK || e == SE_STUTTER) && rn(4) == 0u) e = HITS[rn(4)];   /* (one in four: another) */
        song[i].bars = (uint8_t)b; song_end[i] = (uint8_t)e;
    }
}
static uint32_t first(uint32_t m) { return m & (0u - m); }   /* (the first track of these) */
static uint32_t one_of(uint32_t m)                      /* one of these tracks, at random (0: none) */
{
    uint32_t t, n = 0;
    for (t = 0; t < NTRACK; t++) n += m >> t & 1u;
    if (n) for (t = 0, n = rn(n) + 1u; t < NTRACK; t++) if (m >> t & 1u && !--n) return 1u << t;
    return 0;
}
static uint32_t track_in(uint32_t bit) { uint32_t t = 0; while (t < NTRACK - 1u && !(bit >> t & 1u)) t++; return t; }
static struct { uint32_t all, kick, kit, low, stab, pad, hook, answer, more, top, ch; } ro;   /* who plays what, a bit a track (ch: the one making the
                                                         * chords; NTRACK: none) */
static void roles(uint32_t n)
{
    uint32_t t, i;
    ro.all = ro.kick = ro.kit = ro.pad = ro.top = ro.stab = ro.low = ro.hook = ro.answer = ro.more = 0; ro.ch = NTRACK;
    for (t = 0; t < n; t++) {
        uint32_t p = gen.part[t], m = 1u << t;
        if (gen.lock & m || p >= PART_N || !(t == kit_track() || stack_used(t, KIND_RH))) continue;
        ro.all |= m;
        if (p == PART_KICK) ro.kick |= m; else if (p == PART_HAT) ro.kit |= m; else if (p == PART_PAD) ro.pad |= m;
        else if (p == PART_LEAD || p == PART_BELL) { *(!ro.top ? &ro.hook : !ro.answer ? &ro.answer : &ro.more) |= m; ro.top |= m; } else if (p == PART_STAB) ro.stab |= m; else ro.low |= m;   /* (the bass, the 303s) */
        for (i = 0; i < NPI && ro.ch == NTRACK; i++)    /* (the pad, or a stab of its own) */
            if (tracks[t].pi[i].type == P_CHORDS && slot_get(&tracks[t].pi[i], KIND_PI, 0) != PG_THECHORD) ro.ch = t;
    }
}
static void new_sound(uint32_t t, uint32_t style)       /* another of its part's sounds */
{
    uint8_t was = tracks[t].snd[S_PRESET];
    uint32_t i;
    T = t; MASK = B_SOUND;
    for (i = 0; i < 8u && tracks[t].snd[S_PRESET] == was; i++) {
        build_style(gen.part[t], style);
        if (is_extra(t)) extra_sound(t, gen.part[t]);
    }
}
static void new_chords(uint32_t style)                  /* another of the style's progressions than A's */
{
    static uint8_t used[4], un;
    uint32_t i, k, pr = PR_DUB, npr = 4, v = 0, tries;
    if (style == GS_N) { un = 0; return; }              /* (a build begins) */
    for (i = 0; i < sizeof REC / sizeof REC[0]; i++) if (REC[i].style == style && REC[i].how == HW_CHORDS) { pr = REC[i].x1; npr = REC[i].x2; }
    if (ro.ch >= NTRACK) return;
    for (tries = 0; tries < 12u; tries++) {
        v = (uint32_t)chords_prog_n(PROG_S + pr, npr);
        for (k = 0; k < un && used[k] != v; k++) {}
        if (k == un) break;
    }
    if (un < 4u) used[un++] = (uint8_t)v;
    for (i = 0; i < NPI; i++)
        if (tracks[ro.ch].pi[i].type == P_CHORDS) {
            uint32_t d = tracks[ro.ch].div;
            if (slot_get(&tracks[ro.ch].pi[i], KIND_PI, 0) == PG_WRITTEN)   /* (a chord a step: as many bars) */
                slot_set(&tracks[ro.ch].pi[i], KIND_PI, 1, d & 0x80u || d < 16u ? 1 : d >= 64u ? 4 : (int32_t)(d / 16u));
            slot_set(&tracks[ro.ch].pi[i], KIND_PI, 0, (int32_t)v);
        }
}
static void other_side(uint32_t style, uint32_t who)    /* a section of its own: other chords, the basses on them, other sounds */
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++) {
        if (who >> t & 1u) new_sound(t, style);
        if (ro.low >> t & 1u) trk_lock[t] = KY_CHORD;
    }
    new_chords(style);
}
static uint32_t twist(uint32_t on, uint32_t from, uint32_t style)   /* a variation: one of from's comes in for one that plays, a top line
                                                         * or a stab in another sound, a module's knobs moved. What plays now */
{
    uint32_t out = one_of(on & (ro.stab | ro.top)), in = one_of(from & ~on), t, k, n = 0, pick = 0;
    if (!out && !in) out = one_of(on & ro.pad);
    on = (on & ~out) | in;
    if ((k = one_of(on & (ro.stab | ro.top))) != 0u && style < GS_N) new_sound(track_in(k), style);
    if ((k = one_of(on & ~(ro.kick | ro.kit))) == 0u) return on;
    t = track_in(k);
    for (k = 0; k < NSLOT; k++) {                       /* (one of its modules, not what's written nor its chords) */
        uint32_t kind = k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX, i = k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI;
        uint32_t ty = slot_of(t, kind, i)->type;
        if (!ty || (kind == KIND_RH && ty == R_STEPS) || (kind == KIND_PI && (ty == P_STEPS || ty == P_CHORDS))) continue;
        if (!rn(++n)) pick = k;
    }
    if (n) {                                            /* (its amounts, up to a quarter of their way; what it does stays: DICE
                                                         * rolls the WHEN too, and that's every section's) */
        uint32_t kind = pick < NRH ? KIND_RH : pick < NRH + NPI ? KIND_PI : KIND_FX;
        slot_t *s = slot_of(t, kind, pick < NRH ? pick : pick < NRH + NPI ? pick - NRH : pick - NRH - NPI);
        const mod_info_t *mi = slot_info(kind, s->type);
        for (k = 0; k < mi->np && k < 8u; k++) {
            const knob_info_t *p = &mi->p[k];
            uint32_t f = KI_FMT(p);
            int32_t by = (KI_HI(p) - p->lo) / 4;
            if (f == F_LIST || f == F_OFFON || f == F_PMODE || f == F_TRACKN || f == F_NOTE || f == F_ROOT || f == F_SCALE_N || f == F_MODSRC || f == F_CHAN || f == F_CCSRC) continue;
            slot_set(s, kind, k, slot_get(s, kind, k) + rr(-by, by));
        }
    }
    return on;
}
/* how each plays the lines: the same ones all through, a little otherwise in turn, so the song is one piece. A and the DROP as
 * they're written, A2 and B with another ending every other time, B2 and C answering, D as B; the BREAK sparse or at HALF
 * speed; one song in three lifts D (its key), home again after it */
static uint8_t li_of[NSCENE], li_half;
static int8_t li_key;
static void plan_lines(uint32_t style)
{
    static const uint8_t L[NSCENE] = {LI_WRITTEN, LI_WRITTEN, LI_VARIED, LI_VARIED, LI_ANSWER, LI_ANSWER, LI_VARIED, LI_WRITTEN, LI_WRITTEN, LI_SPARSE, LI_SPARSE};
    static const int8_t UP[4] = {2, 3, 2, 5};
    uint32_t i, amb = style == GS_AMBIENT;
    for (i = 0; i < NSCENE; i++) li_of[i] = amb ? (uint8_t)LI_WRITTEN : L[i];
    li_half = !amb && style != GS_DUBTECHNO && rn(2);
    if (li_half) li_of[SC_BREAK] = LI_WRITTEN;
    li_key = (int8_t)(!amb && style != GS_DUBTECHNO && rn(3) == 0u ? UP[rn(4)] : 0);   /* (long echoes: no) */
}
static void keep_as(uint32_t sc, uint32_t on, uint32_t lanes_on)   /* the set as it is now, these tracks playing (a kept one as it is) */
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++) if (ro.all >> t & 1u) tracks[t].mute = (uint8_t)!(on >> t & 1u);
    if (kit_track() < NTRACK && ro.all >> kit_track() & 1u) for (t = 0; t < NLANE; t++) lanes[t].mute = (uint8_t)!(lanes_on >> t & 1u);
    sect_set(li_of[sc], sc == SC_D ? li_key : 0, sc == SC_BREAK && li_half);
    scene_store(sc);
}
/* who plays in which section: few at a time, each section its own lot, the hook out of B so it's missed. (1 the kick, 2 the kit,
 * 4 the bass, 8 the stabs, 16 the pad, 32 the hook, 64 its answer, 128 the lines along with it) */
static uint32_t who(uint32_t sc)
{
    static const uint8_t WHO[NSCENE] = {2 | 16, 1 | 2 | 4 | 8 | 32, 1 | 2 | 4 | 8 | 16 | 32, 1 | 2 | 4 | 8 | 16, 1 | 2 | 4 | 16 | 64 | 128, 2 | 4 | 16 | 32,
        1 | 2 | 4 | 8 | 32 | 64, 2 | 8 | 16, 1 | 2 | 4 | 8 | 16 | 32 | 128, 16 | 32, 1 | 2 | 16};
    const uint32_t *r = &ro.kick;
    uint32_t k, on = 0;
    for (k = 0; k < 8u; k++) if (WHO[sc] >> k & 1u) on |= r[k];
    if (!(on & ~(ro.kick | ro.kit))) on |= first(ro.stab | ro.top);   /* (none of its lot here: a stab, or a line) */
    return on ? on : ro.all;
}
static void sections(uint32_t style, uint32_t n)
{
    static const uint8_t LN[NSCENE] = {0x03, 0x1F, 0x3D, 0xFF, 0xE7, 0x9A, 0xBD, 0x7F, 0xFF, 0x04, 0x05};   /* (AMBIENT: the lanes heard) */
    uint32_t t, k, i, a, bo = 0, on, amb = style == GS_AMBIENT;
    for (t = 0, k = 0; t < n && !amb; t++) {            /* the hook's answer and the rest, on the free tracks */
        if (gen.lock >> t & 1u || gen.part[t] != PART_N) continue;
        build_extra(t, extra_part(style, 3u + (gen.complexity >= 50u) + (gen.complexity >= 80u), k++), style);
        bo |= 1u << t;
    }
    follow_written(bo);
    roles(n);
    scene_free();
    new_chords(GS_N);
    plan_lines(style);
    a = ro.all & ~bo;
    if (amb) {                                          /* AMBIENT: its lanes come and go; the pad throughout */
        keep_as(SC_A, a, LN[SC_A]);
        for (k = 0; k < NSCENE; k++) if (k != SC_A && k != SC_B && k != SC_B2 && k != SC_C && k != SC_D) keep_as(k, a, LN[k]);
        for (k = SC_B; k <= SC_D; k++) {                /* (B: other chords, the bells' and the plucks' other sounds; C: A's
                                                         * chords, other sounds; D: B's again) */
            if (k == SC_C || k == SC_B) scene_bring(SC_A); else if (k == SC_D) scene_bring(SC_B);
            if (k == SC_C || k == SC_B) for (i = 0; i < 2u; i++) amb_sound(i, 1u + rn(2));
            if (k == SC_B) new_chords(style);
            keep_as(k, a, LN[k]);
        }
    } else {
        keep_as(SC_A, a = who(SC_A), 0);
        keep_as(SC_INTRO, who(SC_INTRO), 0);
        keep_as(SC_OUTRO, who(SC_OUTRO), 0);
        keep_as(SC_DROP, who(SC_DROP), 0);
        keep_as(SC_BUILD, who(SC_BUILD), 0);
        keep_as(SC_BREAK, who(SC_BREAK), 0);
        scene_bring(SC_A);
        on = who(SC_A2);
        keep_as(SC_A2, on != a ? on : twist(on, ro.all, style), 0);
        scene_bring(SC_A);                              /* B: other chords (a busy style: the stab in another sound) */
        other_side(style, calm(style) ? 0u : first(ro.stab));
        keep_as(SC_B, a = who(SC_B), 0);
        on = who(SC_B2);
        keep_as(SC_B2, on != a ? on : twist(on, ro.all, style), 0);
        scene_bring(SC_A);                              /* C: A's chords again */
        keep_as(SC_C, who(SC_C), 0);
        scene_bring(SC_B);                              /* D: B's chords, the hook over them */
        keep_as(SC_D, who(SC_D), 0);
    }
    write_form(style);
    scene_recall(song[0].scene);                        /* (it starts at its first, as a rule the INTRO) */
    song_restart();
}
/* ---- HOME > SECTIONS' VARY: a section as another version of itself (left: as it was) ---- */
static void vary_done(uint32_t live, uint32_t sc)       /* (the song playing another: that one again; else the new one is heard) */
{
    if (live != sc && live < NSCENE && running && set.song_on) scene_bring(live);
    seq_preview();
}
void vary(uint32_t sc)
{
    uint32_t t, live = scene_live, on = 0, style = gen_built < GS_N ? gen_built : GS_N;
    if (sc >= NSCENE || !scenes[sc].used) return;
    scenes[NSCENE] = scenes[sc]; vary_of = (uint8_t)sc;
    scene_bring(sc);
    gstyle = style < GS_N ? style : gstyle;
    roles(NTRACK);
    if (style == GS_N) {                                /* (made by hand: any track may come or go but the drums) */
        for (t = 0; t < NTRACK; t++) if (t != kit_track() && stack_used(t, KIND_RH) && tracks[t].snd[S_ENGINE] != E_DRUMS) ro.all |= 1u << t;
        ro.top = ro.all & ~(ro.kick | ro.kit);
    }
    for (t = 0; t < NTRACK; t++) on |= (uint32_t)!tracks[t].mute << t;
    on &= ro.all;
    if (style == GS_AMBIENT || kit_track() < NTRACK) {  /* the LANES: one in, one out */
        uint32_t ln = 0, in, out;
        for (t = 0; t < NLANE; t++) ln |= (uint32_t)!lanes[t].mute << t;
        in = one_of(0xFFu & ~ln); out = one_of(ln);
        if (in && ln & (ln - 1u)) ln &= ~out;
        ln |= in;
        for (t = 0; t < NLANE; t++) lanes[t].mute = (uint8_t)!(ln >> t & 1u);
    }
    if (style != GS_AMBIENT) {
        uint32_t from = ro.all & ~(ro.kick | ro.kit);
        if (sc == SC_BUILD || sc == SC_BREAK || sc == SC_INTRO || sc == SC_OUTRO) from &= ~ro.low;   /* (never the bass there) */
        on = twist(on, from, style);
        for (t = 0; t < NTRACK; t++) if (ro.all >> t & 1u) tracks[t].mute = (uint8_t)!(on >> t & 1u);
        if (rn(2)) sect_set((sect_line + 1u + rn(LI_N - 1u)) % LI_N, sect_key, sect_half);   /* (now and then, other LINES) */
    }
    scene_store(sc);
    vary_done(live, sc);
}
int vary_back(uint32_t sc)
{
    if (vary_of != sc || sc >= NSCENE || !scenes[NSCENE].used) return -1;
    scenes[sc] = scenes[NSCENE];
    scene_drop(NSCENE);
    if (scene_live == sc || !running || !set.song_on) scene_recall(sc);
    return 0;
}
#endif
#ifndef RECESS
void gen_take_tracks(void)                              /* (SEL, before the build) as many tracks as TRACKS says (AMBIENT: as it is) */
{
    if (gen.style % GS_N != GS_AMBIENT) set.ntracks = (uint8_t)(gen_tracks < 1u ? 1u : gen_tracks > NTRACK ? NTRACK : gen_tracks);
}
#endif
#ifndef RECESS
static void build_all(void);
build_t builds[NBUILD];
uint8_t build_n, build_at = NBUILD;
static void build_from(const build_t *b)                /* the set that b's dice make (tracks kept: as they are now) */
{
    uint32_t t, was;
    gen.style = b->style & 15u; gen.complexity = b->cx; gen.density = b->dens;
    set.ntracks = b->how & 15u;
    set.song_on = b->how >> 4 & 1u;
    form_was = b->form; gkit_was = b->kit;
    if (gen.complexity > 100u) deck_make(b->deck, b->card);
    for (t = 0; t < NTRACK; t++) if (!(gen.lock >> t & 1u)) { gen.part[t] = PART_N; if (t != kit_track()) seq_blank_track(t); }
    sect_set(LI_WRITTEN, 0, 0);
    was = urnd_at(b->seed); dice_own = 1u;
    build_all();
    urnd_at(was); dice_own = 0;
    for (t = 0; t < 3u; t++) urnd();                    /* (the next one's dice are its own) */
}
void gen_build_all(void)                                /* a new one, kept among the last NBUILD (the oldest without a star goes) */
{
    build_t b;
    uint32_t i;
    b.seed = urnd() | 1u; b.style = (uint8_t)(gen.style % GS_N | GEN_VER << 4); b.cx = gen.complexity; b.dens = gen.density;
    b.how = (uint8_t)((set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks) | (set.song_on ? 16u : 0u));
    b.form = form_was; b.kit = (uint8_t)gkit_was; b.deck = deck_no; b.card = (uint8_t)deck_at;
    if (build_n >= NBUILD) {
        for (i = 0; i < NBUILD - 1u && builds[i].how & 32u; i++) {}
        for (; i < NBUILD - 1u; i++) builds[i] = builds[i + 1u];
        build_n = NBUILD - 1u;
    }
    build_at = build_n; builds[build_n++] = b;
    build_from(&b);
}
int gen_step(int32_t by)
{
    int32_t i = build_at < build_n ? (int32_t)build_at + by : by < 0 ? (int32_t)build_n + by : (int32_t)build_n;
    if (i < 0 || i >= (int32_t)build_n) return -1;
    build_at = (uint8_t)i;
    build_from(&builds[i]);
    if (gen.style != GS_AMBIENT) gen_tracks = set.ntracks;
    return 0;
}
int gen_star(void)
{
    uint32_t i, n = 0;
    if (build_at >= build_n) return -1;
    for (i = 0; i < build_n; i++) n += builds[i].how >> 5 & 1u;
    if (!(builds[build_at].how & 32u) && n >= NBUILD - 1u) return -2;   /* (the next build needs a place) */
    builds[build_at].how ^= 32u;
    return builds[build_at].how >> 5 & 1u;
}
static void build_all(void)
#else
void gen_build_all(void)
#endif
{
    uint32_t t, n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, style = gen.style % GS_N;
#ifdef RECESS
    uint8_t parts[NTRACK];
#else
    uint32_t own = 0;                                   /* (the parts so far) */
#endif
#ifndef RECESS
    if (style == GS_RANDOM) style = 1u + rn(GS_N - 1u);  /* (RANDOM: one style picked, for all of it) */
    gstyle = style; nth_acid = 0; gen_built = (uint8_t)style; gen_mine &= gen.lock;   /* (built: the style's sounds again) */
    if (style != GS_AMBIENT) {                          /* the style's parts on the first tracks, BEAT on the last two, the rest
                                                         * empty; the LANES (AMBIENT's) off, unless kept */
        if (!(gen.lock & ((1u << n) - 1u))) style_world(style);
        if (kit_track() < n && !(gen.lock >> kit_track() & 1u)) kit_park();
        for (t = 0; t < n; t++) {
            uint32_t p;
            if (gen.lock >> t & 1u) continue;
            p = gen_plan(t, style);
            if (p < PART_N && own++ >= 3u + (gen.complexity >= 50u) + (gen.complexity >= 80u) && p != PART_KICK && p != PART_HAT) build_extra(t, p, style);
            else if (p < PART_N) build(t, p, style, B_SOUND | B_RH | B_PI | B_FX);
            else empty_track(t);
        }
        follow_written(~(uint32_t)gen.lock);
        if (set.song_on) sections(style, n);
        else { roles(n); for (t = 0; t < n; t++) if (ro.more >> t & 1u) tracks[t].mute = 1u; }   /* (no song: the lines along with the
                                                         * hook wait, muted, for you to bring in) */
        seq_preview();
        gen_n = gen_n + 1u;
        return;
    }
    if (!(gen.lock & ((1u << n) - 1u))) style_world(style);
    {                                                   /* AMBIENT: the LANES (8 loops) on the first track not kept, a pad on
                                                         * the next; the rest left empty. LANES on a kept track stay as they
                                                         * are */
        uint32_t lt, pt;
        amb_tracks(n, &lt, &pt);
        if (lt < NTRACK && !(gen.lock >> lt & 1u)) {
            seq_clear_track(lt);                        /* (its own modules: the pool's, the lanes play their own) */
            kit_blank();                                /* (each lane from new: nothing of the ones before) */
            kit_load(lt, 0);
            build(lt, PART_KIT, style, B_SOUND | B_RH | B_PI | B_FX); }
        if (pt < NTRACK) {
            build(pt, PART_PAD, style, B_SOUND | B_RH | B_PI | B_FX);
            if (lt < NTRACK && !(gen.lock >> lt & 1u)) trk_lock[lt] = KY_CHORD;   /* (the LANES on the pad's chords) */
        }
        for (t = 0; t < n; t++)
            if (t != lt && t != pt && !(gen.lock >> t & 1u)) empty_track(t);   /* (empty: no modules, no steps) */
        if (set.song_on) sections(style, n);
        seq_preview();
        gen_n = gen_n + 1u;
    }
#else
    for (t = 0; t < NTRACK; t++) parts[t] = PARTS[style][t];
    if (style == GS_RANDOM)                             /* shuffled, the first one rhythmic */
        for (t = NTRACK - 1u; t > 0u; t--) { uint32_t j = rn(t + 1u); uint8_t q = parts[t]; parts[t] = parts[j]; parts[j] = q; }
    if (!(gen.lock & ((1u << n) - 1u))) style_world(style == GS_RANDOM ? 1u + rn(GS_N - 1u) : style);
    for (t = 0; t < n; t++) if (!(gen.lock >> t & 1u)) build(t, parts[t], style_of(t), B_SOUND | B_RH | B_PI | B_FX);
    follow_written(~(uint32_t)gen.lock);
    seq_preview();
    gen_n = gen_n + 1u;
#endif
}

void gen_build(uint32_t t)
{
#ifndef RECESS
    uint8_t keep[NS], *s = tracks[t % NTRACK].snd;
    uint32_t k, mine = gen_mine >> (t % NTRACK) & 1u;    /* (a sound you picked: it stays; never the LANES track's) */
    for (k = 0; k < NS; k++) keep[k] = s[k];
#endif
#ifndef RECESS
    if (gen_built < GS_N && gen_built != GS_AMBIENT && is_extra(t % NTRACK)) build_extra(t % NTRACK, gen_part(t), style_of(t));
    else
#endif
    build(t, gen_part(t), style_of(t), B_SOUND | B_RH | B_PI | B_FX);
#ifndef RECESS
    {                                                   /* (the hook anew: the lines made from it too) */
        uint32_t i, n = 0, f = 0;
        for (i = 0; i < NTRACK && gen_built != GS_AMBIENT; i++) {
            if (!is_top(i)) continue;
            if (n && f == t % NTRACK && !(gen.lock >> i & 1u)) { T = i; blank_steps(&tracks[T]); from_hook(n, style_of(t)); }
            if (!n++) f = i;
        }
    }
    if (mine) for (k = 0; k < NS; k++) s[k] = keep[k];
#endif
    follow_written(1u << (t % NTRACK));
#ifndef RECESS
    sect_set(sect_line, sect_key, sect_half);           /* (which tracks its LINES are for) */
#endif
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
#ifndef RECESS
        if (mask && part != PART_KICK && part != PART_HAT) {   /* (added after what's there, nothing taken away: a rhythm, notes in
                                                         * the part's register; BEAT's tracks: their steps) */
            int32_t lo = (part == PART_BASS || part == PART_ACID ? 36 : part == PART_BELL ? 67 : part == PART_LEAD ? 60 : 55) + (int32_t)(set.key_root % 12u);
            T = t; MASK = mask;
            if (mask & B_RH) euclid(dens(rr(3, 6)), 16, rr(0, 7));
            if (mask & B_PI) { range(P_RANDOM, lo, lo + 12); in_key(); }
        }
#else
        if (mask) { T = t; MASK = mask; build_part(part, style_of(t)); }   /* (added after what's there, nothing taken away) */
#endif
    } else if (mode == FREE_WRITE) { has_steps(t, KIND_RH); has_steps(t, KIND_PI); gen_write(t); }
    seq_preview();
}

#ifndef RECESS
/* ---- HOME > DICE: a track rolled, as its knobs say (1 notes: new steps as SEQ > WRITE writes them, a new seed; a drum's
 * by its part; 2 its modules' knobs; 4 its FX; 8 its sound, a new one in safe ranges). The LANES track: every lane that
 * plays, each by what plays on it. SONG ON: the knobs and the sound into every scene (B's own chords and sound stay) ---- */
uint32_t track_dice(uint32_t t, uint32_t what)
{
    uint32_t k, did = 0;
    t %= NTRACK;
    if (t == kit_track()) {
        for (k = 0; k < NLANE; k++) if (!lanes[k].mute) did |= lane_dice(k, what & 7u, 20u);
        if (set.song_on && did & 6u) scene_take(t, 0);
        return did;
    }
    if (what & 1u) {                                    /* (STEPS where the rhythm has none, so they play; pitch STEPS only
                                                         * where there's no pitch module: those still choose the notes) */
        has_steps(t, KIND_RH);
        if (!stack_used(t, KIND_PI)) has_steps(t, KIND_PI);
        if (tracks[t].snd[S_ENGINE] == E_DRUMS) gen_write(t); else seq_write(t, seq_write_seed());
        did |= 1u;
    }
    for (k = 0; k < NSLOT; k++) {
        uint32_t kind = k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX, i = k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI;
        uint32_t ty = slot_of(t, kind, i)->type, bit = kind == KIND_FX ? 4u : 2u;
        if (!(what & bit) || !ty || (kind == KIND_RH && ty == R_STEPS) || (kind == KIND_PI && ty == P_STEPS)) continue;
        if (slot_dice(t, kind, i) >= 0) did |= bit;
    }
    if (what & 8u) {
        uint8_t knobs[NS], was = tracks[t].snd[S_PRESET];
        for (k = 16u; k < NS; k++) knobs[k - 16u] = (uint8_t)k;
        if (tracks[t].snd[S_ENGINE] == E_DRUMS) knobs[0] = D_KIT;   /* (a drum: still the kick, the snare; another KIT's) */
        if (sound_dice(tracks[t].snd, knobs, NS - 16u, 0u, urnd)) {
            tracks[t].snd[S_PRESET] = 0;                /* (a new sound, from no factory one) */
            did |= 8u;
            if (set.song_on) scene_sound(t, was);
        }
    }
    if (set.song_on && did & 6u) scene_take(t, 0);
    seq_preview();
    return did;
}
#endif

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

#ifndef RECESS
/* ---- LANES: HOME > DICE (a lane rolled), its AUTO DICE, and GENERATE's AMBIENT lanes ----
 * A roll writes a lane's steps by what plays on it (no drums: RECESS plays them): a pad a few long notes, a bell or a
 * pluck sparse short ones, a HOLD lane a few glides; all in the LANES track's KEY (else the key). WILD: further from the habit (strays, chances). Its
 * modules' knobs and FX rolled as the module DICE does (a lane with no FX gets one). Its locks are never touched */
enum { LK_PAD, LK_BELL, LK_DRONE };
const uint8_t AUTO_BARS[AUTO_N] = {0, 4, 8, 16, 32, 64};
static uint32_t lane_kind(uint32_t l)
{
    const uint8_t *s = lanes[l % NLANE].snd;
    uint32_t e = s[S_ENGINE];
    if (lanes[l % NLANE].dest & LANE_HOLD) return LK_DRONE;
    if (e == E_TEXTURE) return LK_PAD;
    if (e == E_RESON) return s[R_EXCITER] == RX_BOW || s[R_EXCITER] == RX_BREATH ? LK_PAD : LK_BELL;
    if (e == E_CHIP) return LK_BELL;
    if (e == E_FM) return s[F_AA] > 30u ? LK_PAD : LK_BELL;
    return s[A_AA] > 30u || (s[A_AS] > 60u && s[A_AR] > 60u) ? LK_PAD : LK_BELL;   /* (ANALOG, SWARM, WAVETABLE: by the amp's envelope) */
}
static uint32_t lane_pcs(void)                          /* the notes a synth lane is written in */
{
    uint32_t k = kit_track(), p = k < NTRACK ? lock_pcs(k) : 0u;
    return p && p != 1u ? p : pcs_of(key_now, mood_now);
}
static uint32_t deg_note(uint32_t pcs, uint32_t lo, uint32_t deg)   /* the key's deg-th note above its root at or above lo */
{
    uint32_t p = lo + (key_now % 12u + 12u - lo % 12u) % 12u, n = 0;
    if (!(pcs >> (p % 12u) & 1u)) { while (!(pcs >> (p % 12u) & 1u)) p++; }
    while (n < deg && p < 127u) { p++; if (pcs >> (p % 12u) & 1u) n++; }
    return p > 127u ? 127u : p;
}
static void lane_steps(uint32_t l, uint32_t wild)
{
    lane_t *ln = &lanes[l % NLANE];
    uint32_t len = ln->len < 1u ? 1u : ln->len > MAXSTEP ? MAXSTEP : ln->len, k = lane_kind(l), pcs = lane_pcs(), s, i, n, lo;
    static const uint8_t PAD_DEG[4] = {0, 2, 4, 6}, DRONE_DEG[4] = {0, 4, 7, 3};
    for (s = 0; s < MAXSTEP; s++) {
        ln->note[s] = REST; ln->vel[s] = 100u; ln->gate[s] = 4u; ln->flags[s] = 0; ln->miss[s] = 0; ln->late[s] = 0;
        ln->lockc[s] = 0; ln->lockd[s] = 0;
    }
    lo = k == LK_DRONE ? 36u : k == LK_PAD ? 48u : 60u;
    n = k == LK_DRONE ? 2u + rn(2) : k == LK_PAD ? 1u + rn(2) : 2u + rn(3);
    n += wild / (k == LK_BELL ? 25u : 50u);
    if (n > len) n = len;
    for (i = 0; i < n; i++) {
        uint32_t at = k == LK_BELL ? rn(len) : i * len / n, deg;   /* (a bell anywhere; pads and glides spread out) */
        if (k != LK_BELL && wild > 30u && i) at = (at + rn(1u + wild * len / 400u)) % len;
        if (ln->note[at] <= 127u) continue;
        deg = k == LK_DRONE ? DRONE_DEG[(i + (wild > 60u ? rn(4) : 0u)) % 4u] : k == LK_PAD ? PAD_DEG[rn(wild > 50u ? 4u : 3u)] : rn(7) + (rn(4) ? 0u : 7u);
        ln->note[at] = (uint8_t)deg_note(pcs, lo, deg);
        ln->vel[at] = (uint8_t)(55u + rn(45));
        ln->gate[at] = (uint8_t)(k == LK_BELL ? 4u + rn(6) : k == LK_DRONE ? 16u : (len / n * 16u > 32u ? 32u : 16u));   /* (a pad: one or two
                                                         * steps held; its release rings on) */
        if (k == LK_BELL && wild > 20u) ln->miss[at] = (uint8_t)rn(wild / 2u);   /* (WILD: some passes without it) */
    }
    if (k == LK_DRONE && ln->note[0] > 127u) { ln->note[0] = (uint8_t)deg_note(pcs, lo, 0); ln->vel[0] = 80u; ln->gate[0] = 16u; }   /* (a drone: from the first step) */
}
static void lane_has_steps(uint32_t t)                  /* (its steps play: STEPS in its rhythm stack) */
{
    uint32_t k;
    int i;
    for (k = 0; k < NRH; k++) if (slot_of(t, KIND_RH, k)->type == R_STEPS) return;
    if ((i = slot_add(t, KIND_RH)) < 0) return;
    slot_type(t, KIND_RH, (uint32_t)i, R_STEPS);
    slot_of(t, KIND_RH, (uint32_t)i)->link = L_OR;
}
uint32_t lane_dice(uint32_t l, uint32_t what, uint32_t wild)
{
    uint32_t t = NTRACK + l % NLANE, k, did = 0;
    if (what & 1u) { lane_steps(l, wild); lane_has_steps(t); did |= 1u; }
    if (what & 2u)                                      /* its modules' knobs (not STEPS) */
        for (k = 0; k < NRH + NPI; k++) {
            uint32_t kind = k < NRH ? KIND_RH : KIND_PI, i = k < NRH ? k : k - NRH;
            const slot_t *sl = slot_of(t, kind, i);
            if (!sl->type || (kind == KIND_RH && sl->type == R_STEPS) || (kind == KIND_PI && sl->type == P_STEPS)) continue;
            if (slot_dice(t, kind, i) >= 0) did |= 2u;
        }
    if (what & 4u) {                                    /* its FX (none: one, new) */
        for (k = 0; k < NFX; k++) if (slot_of(t, KIND_FX, k)->type && slot_dice(t, KIND_FX, k) >= 0) did |= 4u;
        if (!(did & 4u) && slot_dice(t, KIND_FX, 0) >= 0) did |= 4u;
    }
    seq_preview();
    return did;
}

/* GENERATE's AMBIENT, on the LANES track: 8 loops of odd lengths at slow dividers, drifting in and out of phase (Eno's
 * airport tapes): bells, pads, a HOLD drone, a voice, a texture; each one or a few notes of the key */
static void ambient_lanes(void)
{
    static const uint8_t ODD[13] = {7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31};
    uint32_t l, k, used = 0, dused = 0;
    for (l = 0; l < NLANE; l++) {                       /* (first every lane emptied: the pool's slots back) */
        for (k = 0; k < NFX; k++) slot_type(NTRACK + l, KIND_FX, k, 0);
        for (k = 0; k < NPI; k++) slot_type(NTRACK + l, KIND_PI, k, 0);
        for (k = 0; k < NRH; k++) slot_type(NTRACK + l, KIND_RH, k, 0);
    }
    for (l = 0; l < NLANE; l++) {
        lane_t *ln = &lanes[l];
        uint32_t len, j;
        slot_t *s;
        amb_sound(l, rn(3) == 2u ? 2u : rn(2));
        do { j = rn(13); } while (used >> j & 1u && used != 0x1FFFu);   /* (each its own length: they never line up again soon) */
        used |= 1u << j;
        len = ODD[j];
        if (A[l].hold) len = 3u + rn(3);
        ln->len = (uint8_t)len;
        do { j = 2u + rn(8); } while (dused >> j & 1u);  /* DRIFT: each its own, 0.1-1 % slow or fast (a few cents, as tape) */
        dused |= 1u << j;
        lane_drift[l] = (int8_t)(rn(2) ? (int32_t)j : -(int32_t)j);
        ln->div = (uint8_t)div_code(A[l].divlo + rn((uint32_t)(A[l].divhi - A[l].divlo + 1u)));
        ln->mute = (uint8_t)(l >= 5u);
        ln->dest = (uint8_t)((ln->dest & 3u ? ln->dest & 3u : DEST_BOTH) | (A[l].hold ? LANE_HOLD : 0u));
        T = NTRACK + l; MASK = B_RH | B_PI | B_FX;
        put(KIND_RH, R_STEPS);
        lane_steps(l, gen.density / 2u);
        if (cx(55) && !A[l].hold) { s = put(KIND_FX, rn(2) ? F_MUTATE : F_ECHO); (void)s; }   /* (it changes itself, or echoes) */
        if (cx(75)) put(KIND_FX, F_HUMAN);
    }
    AUTO_DICE = gen_change;                             /* (and it moves: CHANGE, a lane's notes new every so many bars) */
}
#endif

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
        if (gen.free[t] == FREE_WRITE && t != kit_track() && bar % EVERY_BARS[gen.every[t] % EVERY_N] == 0u && !MV_STILL(MV_WRITE)) gen_write(t);
#ifndef RECESS
    if (AUTO_DICE % AUTO_N && kit_track() < n && bar % AUTO_BARS[AUTO_DICE % AUTO_N] == 0u && !MV_STILL(MV_CHANGE)) {   /* AMBIENT's CHANGE: a playing
                                                         * lane's notes new */
        uint32_t l = 0, k, cand = 0, m;
        char *p = gen_said, nm[16];
        const char *q = "NEW NOTES: LANE ";
        for (k = 0; k < NLANE; k++) if (!lanes[k].mute) cand |= 1u << k;
        if (cand) {
            for (m = rn(8), k = 0; k < 64u; k++) { l = (m + k) % NLANE; if (cand >> l & 1u) break; }
            seq_keep(NTRACK + l);
            lane_dice(l, 1u, 20u);                      /* (its notes, a little wild) */
            while (*q) *p++ = *q++;
            *p++ = (char)('1' + l);
            *p++ = ' ';
            if (lanes[l].snd[S_ENGINE] == E_DRUMS) q = sound_value(E_DRUMS, D_DRUM, lanes[l].snd[D_DRUM], nm);
            else q = preset_idx(lanes[l].snd[S_PRESET]) < NPRESET_MAX ? sound_preset_name(preset_idx(lanes[l].snd[S_PRESET])) : "";
            while (*q && p < gen_said + 38) *p++ = *q++;
            *p = 0;
            gen_n = gen_n + 1u;
        }
    }
#endif
    if (gen.endless % ENDLESS_N && bar % ENDLESS_BARS[gen.endless % ENDLESS_N] == 0u && !MV_STILL(MV_ENDLESS)) {   /* one track again, in turn */
        uint32_t k;
        for (k = 0; k < n; k++) {
            t = (gen.next + k) % n;
#ifndef RECESS
            if (!(gen.lock >> t & 1u) && gen.part[t] < PART_N && gen.part[t] != PART_KICK
                && !(gen.style % GS_N == GS_AMBIENT && t != kit_track() && !stack_used(t, KIND_RH))) break;   /* (the empty ones
                                                         * stay empty; the kick steady) */
#else
            if (!(gen.lock >> t & 1u) && !(gen.style % GS_N == GS_AMBIENT && t != kit_track() && !stack_used(t, KIND_RH))) break;   /* (AMBIENT:
                                                         * the empty ones stay empty) */
#endif
        }
        if (k < n) {
            char *p = gen_said;
            const char *q = "BUILT AGAIN: TRACK ";
            gen_build(t);
#ifndef RECESS
            if (set.song_on) scene_take(t, 1u);         /* (the song's scenes: the track as it is now, in each) */
#endif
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

#ifndef RECESS
/* ---- SEQ > WRITE: a track's steps from its own settings and a seed ----
 * Each step's dice come from the seed and the step's place, never from what was drawn before it: so DENSITY up adds notes
 * and keeps the rest, LENGTH changes only the lengths, and so on (the knobs turned after a write rewrite it, the same seed).
 * The pitch is a line under every step, played or not; the rhythm only chooses where it is heard. REPEAT: the first steps
 * (the motif) again and again, VARY of the copies their own. Written: notes, velocities, lengths, accents, slides; chances
 * and lates back to none; the locks and the modules stay (STEPS added to a stack without them, as FREE's WRITE) */
const uint8_t WREP[WREP_N] = {0, 2, 3, 4, 5, 6, 7, 8, 12, 16};
const char *const RY_NAME[RY_N] = {"FREE", "ON THE BEAT", "OFFBEAT", "SYNCOPATED", "EVEN", "BURSTS"};
const char *const SH_NAME[SH_N] = {"WALK", "LEAPS", "RISE", "FALL", "ARCH", "CHORD TONES", "PEDAL", "ONE NOTE"};
uint8_t wr_raw[NTRACK][WR_N];
static const uint8_t WR_HI[WR_N] = {100, WLEN_MIXED, RY_N - 1, NSCALE, 127, 4, SH_N - 1, WREP_N - 1, 100, 100, 100};
uint32_t wr_hi(uint32_t i) { return WR_HI[i % WR_N]; }
static uint32_t wr_def(uint32_t t, uint32_t i)          /* as new: the register by the track's part */
{
    uint32_t part = gen_part(t), low = part == PART_BASS || part == PART_ACID, high = part == PART_LEAD || part == PART_BELL || part == PART_STAB;
    switch (i) {
    case WR_DENS: return 50u;
    case WR_LEN: return 8u;
    case WR_LOW: return low ? 36u : high ? 60u : 48u;
    case WR_RANGE: return low ? 1u : 2u;
    case WR_VARY: return 25u;
    case WR_ACC: return 10u;
    default: return 0;
    }
}
uint32_t wr_get(uint32_t t, uint32_t i)
{
    uint32_t r = wr_raw[t % NTRACK][i % WR_N], lo = i == WR_LEN || i == WR_RANGE ? 1u : 0u, v = r ? r - 1u : wr_def(t, i);
    return v < lo ? lo : v > WR_HI[i % WR_N] ? WR_HI[i % WR_N] : v;
}
void wr_set(uint32_t t, uint32_t i, int32_t v)
{
    int32_t lo = i == WR_LEN || i == WR_RANGE ? 1 : 0, hi = WR_HI[i % WR_N];
    wr_raw[t % NTRACK][i % WR_N] = (uint8_t)((v < lo ? lo : v > hi ? hi : v) + 1);
}
void wr_pack(uint8_t *b)                                /* 9 bytes a track, 0s: as new (a set from before WRITE) */
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++, b += 9) {
        const uint8_t *r = wr_raw[t];
        b[0] = r[WR_DENS]; b[1] = r[WR_LEN]; b[2] = (uint8_t)(r[WR_RHY] | r[WR_SHAPE] << 3); b[3] = r[WR_SCALE];
        b[4] = r[WR_LOW]; b[5] = (uint8_t)(r[WR_REP] | r[WR_RANGE] << 4); b[6] = r[WR_VARY]; b[7] = r[WR_ACC]; b[8] = r[WR_SLIDE];
    }
}
void wr_unpack(const uint8_t *b)
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++, b += 9) {
        uint8_t *r = wr_raw[t];
        r[WR_DENS] = b[0]; r[WR_LEN] = b[1]; r[WR_RHY] = b[2] & 7u; r[WR_SHAPE] = b[2] >> 3 & 15u; r[WR_SCALE] = b[3];
        r[WR_LOW] = b[4]; r[WR_REP] = b[5] & 15u; r[WR_RANGE] = b[5] >> 4 & 7u; r[WR_VARY] = b[6]; r[WR_ACC] = b[7]; r[WR_SLIDE] = b[8];
    }
}
static uint32_t wr_h(uint32_t seed, uint32_t s, uint32_t what)   /* a step's own dice */
{
    uint32_t x = seed ^ (s + 1u) * 0x9E3779B1u ^ (what + 1u) * 0x85EBCA77u;
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return x;
}
uint32_t seq_write_seed(void) { return urnd() | 1u; }
uint32_t seq_write_sum(uint32_t t)
{
    const track_t *tr = &tracks[t % NTRACK];
    uint32_t s, x = 2166136261u ^ tr->len;
    for (s = 0; s < MAXSTEP; s++) {
        x = (x ^ tr->note[s]) * 16777619u; x = (x ^ tr->vel[s]) * 16777619u; x = (x ^ tr->gate[s]) * 16777619u;
        x = (x ^ tr->flags[s]) * 16777619u; x = (x ^ tr->miss[s]) * 16777619u; x = (x ^ tr->late[s]) * 16777619u;
    }
    return x;
}
uint32_t seq_write(uint32_t t, uint32_t seed)
{
    static uint16_t w[MAXSTEP];
    static uint8_t hit[MAXSTEP], nt[64], ci[64];
    track_t *tr = &tracks[t % NTRACK];
    uint32_t len = tr->len < 1u ? 16u : tr->len > MAXSTEP ? MAXSTEP : tr->len;
    uint32_t dens = wr_get(t, WR_DENS), glen = wr_get(t, WR_LEN), rhy = wr_get(t, WR_RHY), sc = wr_get(t, WR_SCALE);
    uint32_t lo = wr_get(t, WR_LOW), shape = wr_get(t, WR_SHAPE), rep = WREP[wr_get(t, WR_REP) % WREP_N];
    uint32_t vary = wr_get(t, WR_VARY), acc = wr_get(t, WR_ACC), sld = wr_get(t, WR_SLIDE), root = key_now % 12u;
    uint32_t hi = lo + 12u * wr_get(t, WR_RANGE), m = rep && rep < len ? rep : len, P, n, s, j, k = 0, nc = 0, ri = 0, ct = 0;
    uint32_t pcs, played = 0, on = 0, left = 0, r;
    int32_t cur;
    t %= NTRACK;
    if (sc) pcs = pcs_of(key_now, sc - 1u);             /* SCALE: a mood of its own, on the key's root */
    else { uint32_t p = lock_pcs(t); pcs = p && p != 1u ? p : pcs_of(key_now, mood_now); }   /* THE KEY (or the track's) */
    if (hi > 127u) hi = 127u;
    for (j = lo; j <= hi && k < sizeof nt; j++) if (pcs >> (j % 12u) & 1u) nt[k++] = (uint8_t)j;
    if (!k) { nt[0] = (uint8_t)lo; k = 1; }
    for (j = 0; j < k && nt[j] % 12u != root; j++) {}
    ri = j < k ? j : 0u;                                 /* the root's place, else the lowest */
    {                                                   /* the chord on the root: the scale's 1st, 3rd and 5th */
        uint32_t d = 0, c = 0;
        for (j = 0; j < 12u && c < 3u; j++) if (pcs >> ((root + j) % 12u) & 1u) { if (d % 2u == 0u) { ct |= 1u << (root + j) % 12u; c++; } d++; }
        for (j = 0; j < k; j++) if (ct >> (nt[j] % 12u) & 1u) ci[nc++] = (uint8_t)j;
        if (!nc) { ci[0] = (uint8_t)ri; nc = 1; }
    }
    /* where the notes go: the motif's best placed by the rhythm's weights (each step's own dice to break ties) */
    n = (m * dens + 50u) / 100u;
    if (dens && !n) n = 1;
    for (s = 0; s < m; s++) {
        uint32_t b = 0, h = wr_h(seed, s, 0);
        switch (rhy) {
        case RY_BEAT: b = s % 4u == 0u ? 3u : s % 2u == 0u ? 2u : 0u; break;
        case RY_OFF: b = s % 4u == 2u ? 3u : s % 4u == 3u ? 2u : s % 4u == 1u ? 1u : 0u; break;
        case RY_SYNC: b = s % 8u == 0u || s % 8u == 3u || s % 8u == 6u ? 3u : s % 8u == 7u ? 2u : s % 8u == 2u || s % 8u == 5u ? 1u : 0u; break;
        case RY_BURST:                                  /* runs of 2-4 and gaps of 1-5 */
            if (!left) { on = !on; left = on ? 2u + wr_h(seed, s, 9) % 3u : 1u + wr_h(seed, s, 9) % 5u; }
            left--;
            b = on ? 3u : 0u;
            break;
        default: break;
        }
        w[s] = (uint16_t)(b * 160u + (h & 255u));
    }
    for (s = 0; s < m; s++) {
        if (rhy == RY_EVEN) { hit[s] = n && (s * n) % m < n; continue; }   /* (spread as evenly as they go) */
        for (j = 0, r = 0; j < m; j++) if (w[j] > w[s] || (w[j] == w[s] && j < s)) r++;   /* (its place among them) */
        hit[s] = r < n;
    }
    P = rep && m < len ? m : len < 16u ? len : 16u;     /* RISE, FALL, ARCH: over the motif, else each bar */
    cur = (int32_t)ri;
    for (s = 0; s < len; s++) {
        uint32_t h = wr_h(seed, s, 1), src = s, own = s < m || wr_h(seed, s, 7) % 100u < vary, pos = s % P, f;
        if (s >= m) hit[s] = own ? wr_h(seed, s, 8) % 100u < dens : hit[s % m];
        switch (shape) {
        case SH_WALK: case SH_PEDAL: {                  /* mostly a step or two, sometimes a leap (PEDAL: every other) */
            int32_t d = h % 8u < 6u ? (int32_t)((h >> 8) % 5u) - 2 : ((h >> 11) & 1u ? 1 : -1) * (int32_t)(3u + (h >> 12) % 3u);
            if (s) cur += d;
            if (cur < 0) cur = -cur;
            if (cur >= (int32_t)k) cur = 2 * ((int32_t)k - 1) - cur;
            if (cur < 0 || cur >= (int32_t)k) cur = (int32_t)ri;
            break;
        }
        case SH_LEAPS: j = h % k; if (k > 1u && (int32_t)j == cur) j = (j + 1u + (h >> 16) % (k - 1u)) % k; cur = (int32_t)j; break;
        case SH_RISE: case SH_FALL: case SH_ARCH:
            if (shape == SH_ARCH) { uint32_t hf = P / 2u; f = pos <= hf ? pos * (k - 1u) / (hf ? hf : 1u) : (P - 1u - pos) * (k - 1u) / (P - 1u - hf ? P - 1u - hf : 1u); }
            else f = P > 1u ? pos * (k - 1u) / (P - 1u) : 0u;
            if (shape == SH_FALL) f = k - 1u - f;
            if (h % 4u == 0u) f = (h >> 8) & 1u ? (f + 1u < k ? f + 1u : f) : (f ? f - 1u : f);   /* (a little astray) */
            cur = (int32_t)f;
            break;
        case SH_CHORD: cur = ci[h % nc]; break;
        default: cur = (int32_t)ri; break;              /* ONE NOTE */
        }
        if (!own) src = s % m;
        tr->miss[s] = 0; tr->late[s] = 0;
        stx[t].cond[s] = 0; stx[t].rtrig[s] = 0; stx[t].rfade[s] = 0;   /* (no conditions, no retrigs: the locks stay) */
        if (src != s) { tr->note[s] = tr->note[src]; tr->vel[s] = tr->vel[src]; tr->gate[s] = tr->gate[src]; tr->flags[s] = tr->flags[src]; continue; }
        if (!hit[s]) { tr->note[s] = REST; tr->flags[s] = 0; continue; }
        j = (uint32_t)cur;
        if (shape == SH_PEDAL && played % 2u == 0u) j = ri;   /* PEDAL: the root, then the walk, by turns */
        tr->note[s] = nt[j % k];
        h = wr_h(seed, s, 3);
        tr->vel[s] = (uint8_t)((s % 4u == 0u ? 100u : s % 2u == 0u ? 88u : 78u) + h % 17u);
        tr->gate[s] = (uint8_t)(glen >= WLEN_MIXED ? 2u + wr_h(seed, s, 4) % 15u : glen);
        tr->flags[s] = (uint8_t)((wr_h(seed, s, 5) % 100u < acc ? ST_ACCENT : 0u) | (s && hit[s - 1u] && wr_h(seed, s, 6) % 100u < sld ? ST_SLIDE : 0u));
        played++;
    }
    has_steps(t, KIND_RH); has_steps(t, KIND_PI);
    seq_preview();
    return seq_write_sum(t);
}
#endif
