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
const char *const STYLE_NAME[GS_N] = {"RANDOM", "AMBIENT", "IDM", "TECHNO", "ACID", "DUB TECHNO", "BREAKS", "HOUSE", "LO-FI"};
#ifdef RECESS
const char *const PART_NAME[PART_N] = {"KICK", "HAT", "SNARE", "PERC", "KIT", "BASS", "ACID", "LEAD", "PAD", "BELL", "STAB"};
#else
const char *const PART_NAME[PART_N] = {"KICK", "HAT", "SNARE", "PERC", "LANES", "BASS", "ACID", "LEAD", "PAD", "BELL", "STAB"};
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
#else                                                   /* (OLDSCHOOL: no drums, RECESS plays them; melodic parts only) */
static const uint8_t PARTS[GS_N][8] = {
    {PART_BASS, PART_STAB, PART_BELL, PART_PAD, PART_LEAD, PART_ACID, PART_BELL, PART_STAB},   /* (RANDOM: shuffled) */
    {PART_PAD, PART_BELL, PART_BASS, PART_LEAD, PART_PAD, PART_BELL, PART_BELL, PART_STAB},   /* AMBIENT (LANES, a pad: its own) */
    {PART_BELL, PART_BASS, PART_LEAD, PART_PAD, PART_STAB, PART_BELL, PART_LEAD, PART_PAD},   /* IDM */
    {PART_BASS, PART_STAB, PART_PAD, PART_BELL, PART_LEAD, PART_STAB, PART_BELL, PART_PAD},   /* TECHNO */
    {PART_ACID, PART_STAB, PART_PAD, PART_BELL, PART_LEAD, PART_ACID, PART_BELL, PART_PAD},   /* ACID */
    {PART_STAB, PART_BASS, PART_PAD, PART_BELL, PART_STAB, PART_PAD, PART_LEAD, PART_BELL},   /* DUB TECHNO: chords drowned in echo */
    {PART_PAD, PART_BASS, PART_STAB, PART_LEAD, PART_BELL, PART_PAD, PART_STAB, PART_BELL},   /* BREAKS: the bass on the break's kick */
    {PART_STAB, PART_BASS, PART_PAD, PART_BELL, PART_LEAD, PART_STAB, PART_PAD, PART_BELL},   /* HOUSE (the bass on track 2: LANES
                                                         * on track 1 leaves it) */
    {PART_STAB, PART_BASS, PART_PAD, PART_BELL, PART_LEAD, PART_STAB, PART_PAD, PART_BELL},   /* LO-FI: keys first */
};
#endif
uint32_t gen_style_part(uint32_t style, uint32_t t) { return PARTS[style % GS_N][t % 8u]; }

void gen_defaults(void)
{
    uint32_t t;
    gen.style = GS_TECHNO; gen.complexity = 50; gen.density = 50; gen.endless = 0; gen.lock = 0; gen.next = 0;
    for (t = 0; t < NTRACK; t++) { gen.free[t] = FREE_OFF; gen.every[t] = 2u; gen.part[t] = PARTS[GS_TECHNO][t]; }
#ifndef RECESS
    for (t = 0; t < NTRACK * WR_N; t++) wr_raw[t / WR_N][t % WR_N] = 0;   /* (SEQ > WRITE: as new) */
#endif
}
uint32_t gen_part(uint32_t t) { return gen.part[t % NTRACK] < PART_N ? gen.part[t % NTRACK] : PARTS[gen.style % GS_N][t % NTRACK]; }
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
uint32_t gen_part_shown(uint32_t t)                     /* (HOME > GENERATE) what GENERATE would build there: AMBIENT, the
                                                         * LANES, the pad, the rest nothing (PART_N) */
{
    uint32_t n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, lt, pt;
    if (gen.style != GS_AMBIENT) return gen_part(t);
    amb_tracks(n, &lt, &pt);
    return t == lt ? PART_KIT : t == pt ? PART_PAD : PART_N;
}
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
/* the newer styles' drums: one BREAKS pattern for the whole build (its kick under the bass too), chopped or not */
static uint32_t gpat = 0xFFFFFFFFu, gpat_style, gchop;
static uint32_t pat_for(uint32_t style)
{
    static const char *const DUB[4] = {"TECHNO", "FOUR FLOOR", "MINIMAL", "STEPPERS"};
    static const char *const HOU[6] = {"HOUSE", "DEEP HOUSE", "TECH HOUSE", "UK GARAGE", "DISCO", "AFRO HOUSE"};
    static const char *const JUN[6] = {"AMEN", "JUNGLE", "TWO STEP", "ROLLER", "TECHSTEP", "FUNKY DRUM"};
    static const char *const BEAT[6] = {"BREAKBEAT", "BIG BEAT", "FUNKY DRUM", "APACHE", "LEVEE", "AMEN"};
    static const char *const LOFI[5] = {"BOOM BAP", "BOOM BAP 2", "DILLA", "LO-FI", "IMPEACH"};
    if (gpat == 0xFFFFFFFFu || gpat_style != style) {
        const char *n;
        switch (style) {
        case GS_DUBTECHNO: n = DUB[rn(4)]; break;
        case GS_HOUSE: n = HOU[rn(6)]; break;
        case GS_BREAKS: n = set.tempo >= 150u ? JUN[rn(6)] : BEAT[rn(6)]; break;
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
    if (cx(55)) {
        static const uint8_t BOR[3] = {10, 8, 3};
        uint32_t k, r0 = rn(3);
        for (k = 0; k < 3u; k++) {
            uint32_t r = BOR[(r0 + k) % 3u];
            if (!(mk >> r & 1u)) { tr->note[1u + rn(n - 1u)] = (uint8_t)(48u + (key_now + r) % 12u); break; }
        }
    }
}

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

/* ---- the parts ---- */
static void build_part(uint32_t part, uint32_t style)
{
    int32_t r = (int32_t)(set.key_root % 12u);
    slot_t *s;
#ifndef RECESS
    static const uint8_t TO[PART_KIT + 1u] = {PART_BASS, PART_STAB, PART_BELL, PART_BELL, PART_LEAD};   /* (no drums: an old
                                                         * set's drum part, a melodic one) */
    if (part <= PART_KIT) part = TO[part];
#endif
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
    sound("HALO", "HOVER", "HALO");                     /* (a swarm: as the lanes' pads, no fourth engine) */
    if (MASK & B_SOUND) tracks[T].snd[W_VOICES] = 3u;   /* (CHORD: the whole chord on one voice, its notes 5 or 7
                                                         * oscillators: the FM-1's time) */
    sends(30, 110, 60);
    if (MASK & B_SOUND) tracks[T].snd[S_LEVEL] = (uint8_t)(tracks[T].snd[S_LEVEL] * 7u / 10u);
    put(KIND_RH, R_STEPS);                              /* a chord lane: 4 or 8 chords, two bars each, held to the next */
    write_prog(15);
    s = put(KIND_PI, P_CHORDS);
    kn(s, KIND_PI, 0, PG_WRITTEN); kn(s, KIND_PI, 2, 4); kn(s, KIND_PI, 4, 3 + rr(0, 1));
    kn(s, KIND_PI, 5, rn(3) == 0u ? CT_TRIADS : rn(2) ? CT_SUS2 : CT_ADD9);
    if (cx(60)) put(KIND_FX, F_TIDES);
}
#endif
/* one chord lane: the first track whose CHORDS is WRITTEN leads; every CHORDS just built on another (a second pad, the
 * stabs) follows it: THE CHORD (a second pad a note of it at a time, as the stabs: the voices are ten) */
static void follow_written(uint32_t built)
{
    uint32_t t, i, lead = NTRACK, n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks;
    for (t = 0; t < n && lead == NTRACK; t++)
        for (i = 0; i < NPI; i++) if (tracks[t].pi[i].type == P_CHORDS && slot_get(&tracks[t].pi[i], KIND_PI, 0) == PG_WRITTEN) lead = t;
    if (lead == NTRACK) return;
    for (t = 0; t < n; t++)
        if (t != lead && built >> t & 1u)
            for (i = 0; i < NPI; i++)
                if (tracks[t].pi[i].type == P_CHORDS) {
                    slot_set(&tracks[t].pi[i], KIND_PI, 0, PG_THECHORD);
                    if (slot_get(&tracks[t].pi[i], KIND_PI, 2) >= 4) slot_set(&tracks[t].pi[i], KIND_PI, 2, rr(0, 3));
                }
}
static void build(uint32_t t, uint32_t part, uint32_t style, uint32_t mask)
{
    uint32_t k;
#ifndef RECESS
    if (gen.style % GS_N == GS_AMBIENT && mask == (B_SOUND | B_RH | B_PI | B_FX)) {   /* AMBIENT: the LANES' loops, or the pad */
        if (t % NTRACK == kit_track()) { ambient_lanes(); gen.part[t % NTRACK] = PART_KIT; }
        else { drone_pad(t); gen.part[t % NTRACK] = PART_PAD; }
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
    }
    build_part(part, style);
}

static void style_world(uint32_t style)                 /* none kept: the key and the shared effects, in the style */
{
    static const uint8_t MOODS[GS_N][4] = {{1, 2, 3, 5}, {5, 7, 3, 1}, {3, 5, 8, 1}, {2, 3, 4, 2}, {2, 4, 2, 4},
                                           {2, 3, 2, 3}, {2, 3, 4, 2}, {3, 2, 1, 6}, {1, 3, 2, 5}};
    static const uint8_t BPM[GS_N][2] = {{90, 130}, {60, 85}, {90, 140}, {126, 134}, {124, 132},
                                         {118, 124}, {125, 135}, {120, 126}, {72, 88}};   /* (BREAKS: or 165-175, jungle) */
    static const uint8_t SWING[GS_N][2] = {{0, 0}, {0, 0}, {0, 12}, {0, 0}, {0, 8}, {0, 6}, {0, 10}, {6, 16}, {22, 34}};
    set.key_root = (uint8_t)rn(12);
    set.mood = MOODS[style][rn(4)];
    if (!set.clock && midi_cfg.link != 2u) {            /* (following a clock or a LINK: its tempo stays) */
        if (style == GS_BREAKS && rn(2)) set.tempo = (uint8_t)rr(165, 175);
        else set.tempo = (uint8_t)rr(BPM[style][0], BPM[style][1]);
    }
    set.swing = (uint8_t)rr(SWING[style][0], SWING[style][1]);
    gpat = 0xFFFFFFFFu;                                 /* (a new world: a new pattern) */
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
#ifndef RECESS
    if (style == GS_AMBIENT) {                          /* the LANES (8 loops) on the first track not kept, a pad on the next;
                                                         * the rest left empty. LANES on a kept track stay as they are */
        uint32_t lt, pt;
        amb_tracks(n, &lt, &pt);
        if (lt < NTRACK && !(gen.lock >> lt & 1u)) { if (kit_track() != lt) kit_load(lt, 0); build(lt, PART_KIT, style, B_SOUND | B_RH | B_PI | B_FX); }
        if (pt < NTRACK) {
            build(pt, PART_PAD, style, B_SOUND | B_RH | B_PI | B_FX);
            if (lt < NTRACK && !(gen.lock >> lt & 1u)) trk_lock[lt] = KY_CHORD;   /* (the LANES on the pad's chords) */
        }
        for (t = 0; t < n; t++)
            if (t != lt && t != pt && !(gen.lock >> t & 1u)) {   /* (empty: no modules, no steps) */
                seq_clear_track(t);
                slot_type(t, KIND_RH, 0, 0); slot_type(t, KIND_PI, 0, 0);
                tracks[t].dest = DEST_VOICE;
            }
        seq_preview();
        gen_n = gen_n + 1u;
        return;
    }
#endif
    for (t = 0; t < n; t++) if (!(gen.lock >> t & 1u)) build(t, parts[t], style_of(t), B_SOUND | B_RH | B_PI | B_FX);
    follow_written(~(uint32_t)gen.lock);
    seq_preview();
    gen_n = gen_n + 1u;
}

void gen_build(uint32_t t)
{
    build(t, gen_part(t), style_of(t), B_SOUND | B_RH | B_PI | B_FX);
    follow_written(1u << (t % NTRACK));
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
    static const struct { const char *a, *b, *c; uint8_t hold, divlo, divhi; } A[NLANE] = {
        {"BOWL", "CHIMES", "BOWL", 0, 5, 7}, {"CHIMES", "BOWL", "CHIMES", 0, 6, 8}, {"HALO", "HOVER", "HALO", 0, 9, 11},
        {"HOVER", "HALO", "HOVER", 0, 9, 11}, {"HALO", "HOVER", "HALO", 1, 13, 15}, {"BOWED", "BOWED", "BOWL", 0, 8, 10},
        {"WIND", "OCEAN", "RAIN", 0, 11, 13}, {"BOWL", "CHIMES", "BOWED", 0, 6, 8}};   /* (three engines only: resonators,
                                                         * swarms, a texture. Each engine's code is the flash cache's to keep:
                                                         * more of them, and the FM-1 runs out of time) */
    static const uint8_t ODD[13] = {7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31};
    uint32_t l, k, used = 0, dused = 0;
    for (l = 0; l < NLANE; l++) {                       /* (first every lane emptied: the pool's slots back) */
        for (k = 0; k < NFX; k++) slot_type(NTRACK + l, KIND_FX, k, 0);
        for (k = 0; k < NPI; k++) slot_type(NTRACK + l, KIND_PI, k, 0);
        for (k = 0; k < NRH; k++) slot_type(NTRACK + l, KIND_RH, k, 0);
    }
    for (l = 0; l < NLANE; l++) {
        lane_t *ln = &lanes[l];
        const char *n = rn(3) == 2u ? A[l].c : rn(2) ? A[l].b : A[l].a;
        uint32_t len, j;
        slot_t *s;
        sound_preset(ln->snd, sound_preset_of(n));
        if (ln->snd[S_ENGINE] == E_DRUMS) sound_engine(ln->snd, E_SWARM);   /* (never a drum here) */
        if (ln->snd[S_ENGINE] == E_SWARM) ln->snd[W_VOICES] = (uint8_t)(A[l].hold ? 0u : 1u);   /* (3 or 5 oscillators, not 7: the
                                                         * FM-1's time, many of them ringing at once) */
        ln->snd[S_LEVEL] = (uint8_t)(ln->snd[S_LEVEL] * 11u / 20u);   /* (eight at once, their tails over each other: quieter) */
        ln->snd[S_REVERB] = (uint8_t)(80u + rn(40)); ln->snd[S_DELAY] = (uint8_t)(20u + rn(50));
        ln->snd[S_PAN] = (uint8_t)(24u + rn(80));
        do { j = rn(13); } while (used >> j & 1u && used != 0x1FFFu);   /* (each its own length: they never line up again soon) */
        used |= 1u << j;
        len = ODD[j];
        if (A[l].hold) len = 3u + rn(3);
        ln->len = (uint8_t)len;
        do { j = 2u + rn(8); } while (dused >> j & 1u);  /* DRIFT: each its own, 0.1-1 % slow or fast (a few cents, as tape) */
        dused |= 1u << j;
        lane_drift[l] = (int8_t)(rn(2) ? (int32_t)j : -(int32_t)j);
        ln->div = (uint8_t)div_code(A[l].divlo + rn((uint32_t)(A[l].divhi - A[l].divlo + 1u)));
        ln->mute = 0;
        ln->dest = (uint8_t)((ln->dest & 3u ? ln->dest & 3u : DEST_BOTH) | (A[l].hold ? LANE_HOLD : 0u));
        T = NTRACK + l; MASK = B_RH | B_PI | B_FX;
        put(KIND_RH, R_STEPS);
        lane_steps(l, gen.density / 2u);
        if (cx(55) && !A[l].hold) { s = put(KIND_FX, rn(2) ? F_MUTATE : F_ECHO); (void)s; }   /* (it changes itself, or echoes) */
        if (cx(75)) put(KIND_FX, F_HUMAN);
    }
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
        if (gen.free[t] == FREE_WRITE && t != kit_track() && bar % EVERY_BARS[gen.every[t] % EVERY_N] == 0u) gen_write(t);
#ifndef RECESS
    if (AUTO_DICE % AUTO_N && kit_track() < n && bar % AUTO_BARS[AUTO_DICE % AUTO_N] == 0u) {   /* AUTO DICE: a lane rolls itself */
        uint32_t l = 0, k, cand = 0, m;
        char *p = gen_said, nm[16];
        const char *q = "AUTO DICE: LANE ";
        for (k = 0; k < NLANE; k++) if (!lanes[k].mute) cand |= 1u << k;
        if (cand) {
            for (m = rn(8), k = 0; k < 64u; k++) { l = (m + k) % NLANE; if (cand >> l & 1u) break; }
            seq_keep(NTRACK + l);
            lane_dice(l, ~DICE_WHAT & 7u, (DICE_WHAT >> 3) * 5u);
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
    if (gen.endless % ENDLESS_N && bar % ENDLESS_BARS[gen.endless % ENDLESS_N] == 0u) {   /* one track again, in turn */
        uint32_t k;
        for (k = 0; k < n; k++) {
            t = (gen.next + k) % n;
            if (!(gen.lock >> t & 1u) && !(gen.style % GS_N == GS_AMBIENT && t != kit_track() && !stack_used(t, KIND_RH))) break;   /* (AMBIENT:
                                                         * the empty ones stay empty) */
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
