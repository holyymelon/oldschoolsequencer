/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's drum machines: what each one's knobs are, its ENV pages, its sounds (PRESETS on ENV) and the kits made of
 * them (SEL + PRESETS). Their sound: recess/rcs_drum.inc, in the voice.
 *
 * A machine's 8 knobs live in the lane's sound: TUNE, DECAY, COLOUR in the drums' own places (D_TUNE, D_DECAY, D_TONE:
 * MACROS move them, GENERATE's TUNE locks too), SNAP or CLICK in D_SNAP, the rest in D_M0..D_M5, each machine its own
 * meaning. Page 1: DRUM and the three most used; page 2: four more; page 3: the last and VELOCITY; then the LAYER, the
 * FILTER, MIX, FX and GROUP every lane has. */
#include "oss.h"
#ifdef RECESS

#define N_ 255u
static const char *const HTYPE_NAME[4] = {"METAL", "NOISE", "RING", "FM"};
static const char *const CTYPE_NAME[4] = {"SPLASH", "BELL", "CHINA", "RIDE"};
static const char *const N4_NAME[4] = {"1", "2", "3", "4"};
static const char *const N6_NAME[6] = {"1", "2", "3", "4", "5", "6"};
static const char *const PRATIO_NAME[12] = {"0.5", "1", "1.41", "2", "2.76", "3", "3.5", "4.2", "5.4", "7", "8.3", "11"};
#define PT(n) {n, SF_PCT, 127, 0}
#define NM(n) {n, SF_NUM, 127, 0}
#define SM(n) {n, SF_SEMI, 127, 0}
#define LS(n, l, k) {n, SF_LIST, (k) - 1, l}
typedef struct { const char *name; uint8_t slot[8]; sp_t sp[8]; } mach_t;
static const mach_t MACH[NMACH] = {
    {"HATS", {D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4},
     {SM("TUNE"), NM("DECAY"), PT("COLOUR"), LS("TYPE", HTYPE_NAME, 4), PT("METAL"), PT("NOISE"), PT("RESONANCE"), PT("ATTACK")}},
    {"SHAKER", {D_DECAY, D_M0, D_TONE, D_M1, D_M2, D_M3, D_M4, D_M5},
     {NM("LENGTH"), PT("GRAINS"), PT("COLOUR"), LS("SHAKES", N4_NAME, 4), NM("SPACING"), PT("ACCENT"), PT("SHELL"), PT("RESONANCE")}},
    {"CYMBALS", {D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4},
     {SM("TUNE"), NM("DECAY"), PT("COLOUR"), LS("TYPE", CTYPE_NAME, 4), PT("SIZE"), PT("BELL"), PT("WASH"), PT("SHIMMER")}},
    {"SNARE", {D_TUNE, D_DECAY, D_M0, D_SNAP, D_M1, D_M2, D_TONE, D_M3},
     {SM("TUNE"), NM("DECAY"), PT("SNARES"), PT("SNAP"), PT("TENSION"), NM("RATTLE"), PT("COLOUR"), PT("RING")}},
    {"KICK", {D_TUNE, D_DECAY, D_M0, D_M1, D_SNAP, D_M2, D_M3, D_M4},
     {SM("TUNE"), NM("DECAY"), NM("DROP"), PT("SPEED"), PT("CLICK"), PT("SHAPE"), PT("BOOM"), PT("TIGHT")}},
    {"CLAP", {D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_TUNE, D_M4},
     {NM("DECAY"), PT("COLOUR"), LS("CLAPS", N6_NAME, 6), NM("SPREAD"), PT("TAIL"), PT("RESONANCE"), SM("TUNE"), PT("ROOM")}},
    {"TOM", {D_TUNE, D_DECAY, D_M0, D_M1, D_M2, D_M3, D_M4, D_SNAP},
     {SM("TUNE"), NM("DECAY"), NM("DROP"), PT("SPEED"), PT("SKIN"), PT("SHAPE"), PT("RING"), PT("CLICK")}},
    {"PERC", {D_TUNE, D_DECAY, D_M0, D_M1, D_M2, D_M3, D_M4, D_M5},
     {SM("TUNE"), NM("DECAY"), LS("RATIO", PRATIO_NAME, 12), PT("DEPTH"), NM("DROP"), PT("SPEED"), PT("NOISE"), PT("SHAPE")}},
};

static uint32_t ctx = DR_KICK;
void drum_ctx(uint32_t drum) { ctx = drum < DR_N ? drum : DR_KICK; }
uint32_t drum_ctx_now(void) { return ctx; }

const sp_t *mach_param(uint32_t drum, uint32_t i)       /* 0: the drums' own (SP_DRUMS) */
{
    static const sp_t NONE = {"", SF_NUM, 127, 0};
    const mach_t *m;
    uint32_t k;
    if (!IS_MACH(drum)) return 0;
    m = &MACH[drum - DR_MHATS];
    for (k = 0; k < 8u; k++) if (m->slot[k] == i) return &m->sp[k];
    if (i == D_TUNE || i == D_DECAY || i == D_TONE || i == D_SNAP || i == D_PUNCH || (i >= D_M0 && i <= D_M5)) return &NONE;
    return 0;
}

/* ---- the pages: three of the machine's, then the LAYER and what every lane has ---- */
#define COMMON_PAGES                                                                                                    \
    {"LAYER", "ONE MORE SOUND UNDER IT: BODY (A LOW THUMP), NOISE, CLICK OR METAL; ITS LEVEL, TUNE (PITCH, OR COLOUR) "  \
              "AND DECAY", {D_LKIND, D_LLEVEL, D_LTUNE, D_LDECAY}, PIC_HIT},                                            \
    {"FILTER", "THE LANE'S FILTER: LOW (DARKER AS CUTOFF FALLS), HIGH (THINNER AS IT RISES) OR BAND; RESONANCE: A RING "\
               "AT THE CUTOFF. FULLY OPEN IT COSTS NOTHING", {D_FTYPE, D_CUTOFF, D_RESO, N_}, PIC_HIT},                 \
    {"MIX", "THE LANE'S LEVEL AND PLACE, AND HOW MUCH GOES TO THE SHARED DELAY AND REVERB (GLO > EFFECTS)",              \
     {S_LEVEL, S_PAN, S_DELAY, S_REVERB}, PIC_SENDS},                                                                   \
    {"FX", "THE LANE'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), AND THE CHORUS SEND",                       \
     {S_DRIVE, S_CRUSH, S_LOFI, S_CHORUS}, PIC_FX},                                                                     \
    {"GROUP", "CHOKE: A HIT CUTS THE LANES OF ITS GROUP STILL RINGING (THE HATS: A). PUMP: HOW MUCH THE LANE DUCKS TO "  \
              "GLO > PUMP. MACROS: WHETHER HOME > MACROS MOVE IT", {D_CHOKE, D_PUMP, D_MACRO, N_}, PIC_SENDS}
#define MPAGES(nm, a1, a2, a3, s0, s1, s2, s3, s4, s5, s6, s7)                                                           \
    {{nm, a1, {D_DRUM, s0, s1, s2}, PIC_DRUM}, {nm " 2", a2, {s3, s4, s5, s6}, PIC_HIT},                                 \
     {nm " 3", a3, {s7, S_VELO, N_, N_}, PIC_HIT}, COMMON_PAGES}
#define NMPAGE 8u
static const spage_t MPAGE[NMACH][NMPAGE] = {
    MPAGES("HATS", "HI-HATS: TUNE, DECAY (CLOSED TO OPEN), COLOUR: HOW HIGH THE SIZZLE SITS. PRESETS: A HAT'S SOUND",
           "TYPE: METAL (SIX SQUARES), NOISE, RING (PAIRS MOVING EACH OTHER) OR FM. METAL: HOW FAR APART ITS TONES; NOISE: "
           "HOW MUCH HISS; RESONANCE: A RING IN THE SIZZLE",
           "ATTACK: A SHARP CHICK, OR SOFTER AND SOFTER. VELOCITY: HARDER HITS LOUDER, BRIGHTER AND A LITTLE LONGER",
           D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4),
    MPAGES("SHAKER", "SHAKERS: A CLOUD OF GRAINS. LENGTH: EACH STROKE'S; GRAINS: A FEW BEADS TO SAND; COLOUR: HOW HIGH THEY "
           "RING. PRESETS: A SHAKER'S SOUND",
           "SHAKES: 1 TO 4 STROKES A HIT, SPACING APART; ACCENT: THE LATER ONES SOFTER; SHELL: THE GOURD'S OWN LOW TONE",
           "RESONANCE: HOW CLEARLY THE BEADS RING. VELOCITY: HARDER SHAKES LOUDER, DENSER, BRIGHTER",
           D_DECAY, D_M0, D_TONE, D_M1, D_M2, D_M3, D_M4, D_M5),
    MPAGES("CYMBALS", "SMALL CYMBALS: TUNE, DECAY, COLOUR: HOW BRIGHT THE WASH. PRESETS: A CYMBAL'S SOUND",
           "TYPE: SPLASH, BELL, CHINA (TRASHY), RIDE. SIZE: TINY TO BIG (LOWER, LONGER); BELL: ITS PING; WASH: ITS HISS "
           "AND SHIMMERING METAL",
           "SHIMMER: THE TONES BEATING AGAINST EACH OTHER. VELOCITY: HARDER HITS LOUDER, BRIGHTER, LONGER",
           D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4),
    MPAGES("SNARE", "SNARES: TUNE AND DECAY OF THE DRUM'S BODY; SNARES: THE WIRES' RATTLE. PRESETS: A SNARE'S SOUND",
           "SNAP: THE STICK'S CLICK. TENSION: THE SKIN'S PITCH FALLING AS IT HITS; RATTLE: HOW LONG THE WIRES GO ON; "
           "COLOUR: HOW BRIGHT THEY ARE",
           "RING: THE SHELL'S OVERTONES, TIGHT TO RINGING. VELOCITY: HARDER HITS LOUDER, SNAPPIER, MORE WIRE",
           D_TUNE, D_DECAY, D_M0, D_SNAP, D_M1, D_M2, D_TONE, D_M3),
    MPAGES("KICK", "KICKS: TUNE, DECAY, DROP: HOW FAR THE PITCH FALLS FROM. PRESETS: A KICK'S SOUND",
           "SPEED: HOW FAST IT FALLS; CLICK: THE BEATER; SHAPE: ROUND TO HARD; BOOM: A LOWER TONE RINGING UNDER IT",
           "TIGHT: HELD, THEN CUT SHORT, INSTEAD OF FADING. VELOCITY: HARDER HITS LOUDER, CLICKIER, FURTHER DROP",
           D_TUNE, D_DECAY, D_M0, D_M1, D_SNAP, D_M2, D_M3, D_M4),
    MPAGES("CLAP", "CLAPS: DECAY OF ITS TAIL; COLOUR: HOW HIGH; CLAPS: HOW MANY HANDS. PRESETS: A CLAP'S SOUND",
           "SPREAD: HOW LOOSELY THEY COME; TAIL: HOW LOUD THE LAST ONE RINGS; RESONANCE: A RING IN IT; TUNE: ALL OF IT "
           "HIGHER OR LOWER",
           "ROOM: A DARKER ECHO AROUND IT. VELOCITY: HARDER CLAPS LOUDER AND BRIGHTER",
           D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_TUNE, D_M4),
    MPAGES("TOM", "TOMS: TUNE, DECAY, DROP: HOW FAR THE PITCH FALLS FROM. PRESETS: A TOM'S SOUND",
           "SPEED: HOW FAST IT FALLS; SKIN: THE HEAD'S SLAP; SHAPE: ROUND TO HARD; RING: THE SHELL'S OVERTONES",
           "CLICK: THE STICK. VELOCITY: HARDER HITS LOUDER, FURTHER DROP, MORE SKIN",
           D_TUNE, D_DECAY, D_M0, D_M1, D_M2, D_M3, D_M4, D_SNAP),
    MPAGES("PERC", "PERCUSSION: TWO SINES, ONE MOVING THE OTHER: RIMS, WOOD, BELLS, BLIPS. TUNE, DECAY, RATIO: THE "
           "SECOND'S PITCH. PRESETS: A SOUND",
           "DEPTH: HOW HARD THE SECOND MOVES THE FIRST; DROP AND SPEED: THE PITCH FALLING; NOISE: A BURST IN IT",
           "SHAPE: THE DEPTH GOING FAST (A KNOCK) OR STAYING (A BELL). VELOCITY: HARDER HITS LOUDER AND BRIGHTER",
           D_TUNE, D_DECAY, D_M0, D_M1, D_M2, D_M3, D_M4, D_M5),
};
const spage_t *mach_pages(uint32_t drum, uint32_t *n) { *n = NMPAGE; return MPAGE[(IS_MACH(drum) ? drum - DR_MHATS : 0u) % NMACH]; }

/* the DRUM knob: the machines first, then the classics (never KIT: a lane is one drum) */
uint32_t drum_step(uint32_t drum, int32_t arg)
{
    uint8_t order[DR_N];
    uint32_t n = 0, d, pos = 0;
    int32_t p;
    for (d = 0; d < NMACH; d++) order[n++] = (uint8_t)(DR_MHATS + d);
    for (d = 0; d < DR_MHATS; d++) if (d != DR_KIT) order[n++] = (uint8_t)d;
    for (d = 0; d < n; d++) if (order[d] == drum) pos = d;
    p = (int32_t)pos + arg;
    return order[p < 0 ? 0 : p >= (int32_t)n ? n - 1u : (uint32_t)p];
}

/* ---- the sounds: each machine's knobs in its own order, then the LAYER (kind, level, tune, decay) ---- */
typedef struct { const char *name; uint8_t drum, v[8], ly[4]; } mpre_t;
#define NOLY {LK_NONE, 0, 64, 40}
static const mpre_t PRE[] = {
    /*                              TUNE DECAY COLOUR TYPE METAL NOISE RESON ATTACK */
    {"TIGHT HAT", DR_MHATS,        {64, 18, 90, 0, 60, 25, 40, 0}, NOLY},
    {"CRISP HAT", DR_MHATS,        {66, 24, 105, 2, 70, 35, 55, 0}, NOLY},
    {"DUST HAT", DR_MHATS,         {64, 22, 80, 1, 20, 100, 30, 6}, NOLY},
    {"FM TICK", DR_MHATS,          {70, 10, 110, 3, 85, 10, 60, 0}, NOLY},
    {"SOFT HAT", DR_MHATS,         {60, 30, 70, 0, 40, 40, 20, 40}, NOLY},
    {"PEDAL HAT", DR_MHATS,        {58, 14, 75, 0, 45, 15, 25, 18}, NOLY},
    {"OPEN HAT", DR_MHATS,         {64, 78, 95, 0, 60, 30, 40, 4}, NOLY},
    {"WASHY OPEN", DR_MHATS,       {62, 90, 85, 1, 30, 80, 25, 10}, NOLY},
    {"SIZZLE", DR_MHATS,           {68, 60, 115, 2, 95, 25, 90, 0}, NOLY},
    {"CHIP HAT", DR_MHATS,         {72, 16, 120, 3, 110, 0, 40, 0}, NOLY},
    /*                              LENGTH GRAINS COLOUR SHAKES SPACING ACCENT SHELL RESON */
    {"SHAKER", DR_MSHAKER,         {34, 75, 95, 1, 40, 60, 10, 40}, NOLY},
    {"TINY SHAKE", DR_MSHAKER,     {18, 85, 110, 0, 20, 50, 0, 30}, NOLY},
    {"MARACA", DR_MSHAKER,         {28, 55, 88, 0, 30, 40, 35, 55}, NOLY},
    {"SAND", DR_MSHAKER,           {60, 115, 100, 2, 30, 30, 0, 20}, NOLY},
    {"BEADS", DR_MSHAKER,          {40, 25, 92, 1, 45, 70, 15, 70}, NOLY},
    {"CABASA", DR_MSHAKER,         {26, 95, 112, 0, 20, 50, 5, 85}, NOLY},
    {"GOURD", DR_MSHAKER,          {45, 60, 80, 1, 55, 45, 75, 50}, NOLY},
    {"RATTLE", DR_MSHAKER,         {50, 40, 98, 3, 25, 20, 20, 60}, NOLY},
    /*                              TUNE DECAY COLOUR TYPE SIZE BELL WASH SHIMMER */
    {"TINY SPLASH", DR_MCYMBAL,    {66, 55, 100, 0, 20, 25, 90, 20}, NOLY},
    {"SPLASH", DR_MCYMBAL,         {64, 70, 92, 0, 45, 30, 95, 30}, NOLY},
    {"BELL TINK", DR_MCYMBAL,      {70, 60, 90, 1, 15, 110, 30, 15}, NOLY},
    {"RIDE BELL", DR_MCYMBAL,      {64, 85, 85, 1, 55, 100, 50, 25}, NOLY},
    {"CHINA", DR_MCYMBAL,          {62, 72, 88, 2, 40, 35, 100, 45}, NOLY},
    {"RIDE", DR_MCYMBAL,           {64, 95, 80, 3, 70, 60, 75, 35}, NOLY},
    {"MICRO CRASH", DR_MCYMBAL,    {68, 64, 108, 0, 8, 15, 110, 40}, NOLY},
    {"DARK WASH", DR_MCYMBAL,      {58, 100, 65, 3, 90, 30, 100, 60}, NOLY},
    /*                              TUNE DECAY SNARES SNAP TENSION RATTLE COLOUR RING */
    {"SNAPPY", DR_MSNARE,          {64, 30, 90, 95, 50, 40, 85, 25}, NOLY},
    {"TIGHT SNARE", DR_MSNARE,     {70, 20, 80, 110, 35, 28, 95, 10}, NOLY},
    {"FAT SNARE", DR_MSNARE,       {58, 50, 85, 60, 60, 60, 70, 40}, {LK_BODY, 50, 40, 40}},
    {"RIMMY", DR_MSNARE,           {74, 18, 45, 120, 25, 22, 100, 60}, NOLY},
    {"BRUSHED", DR_MSNARE,         {60, 25, 110, 20, 20, 70, 60, 5}, NOLY},
    {"PICCOLO", DR_MSNARE,         {80, 24, 75, 100, 45, 35, 110, 55}, NOLY},
    {"GHOST", DR_MSNARE,           {66, 16, 60, 70, 20, 25, 80, 15}, NOLY},
    {"ROOM SNARE", DR_MSNARE,      {62, 45, 95, 80, 55, 80, 75, 50}, NOLY},
    /*                              TUNE DECAY DROP SPEED CLICK SHAPE BOOM TIGHT */
    {"ROUND KICK", DR_MKICK,       {64, 60, 60, 40, 40, 20, 20, 20}, NOLY},
    {"PUNCH KICK", DR_MKICK,       {66, 45, 80, 30, 70, 45, 10, 60}, {LK_CLICK, 45, 90, 20}},
    {"SUB KICK", DR_MKICK,         {60, 90, 50, 55, 15, 5, 80, 10}, NOLY},
    {"CLICKY", DR_MKICK,           {68, 30, 70, 20, 100, 30, 0, 70}, NOLY},
    {"SOFT KICK", DR_MKICK,        {62, 50, 40, 60, 10, 0, 30, 0}, NOLY},
    {"DIST KICK", DR_MKICK,        {64, 55, 75, 35, 60, 110, 20, 40}, NOLY},
    /*                              DECAY COLOUR CLAPS SPREAD TAIL RESON TUNE ROOM */
    {"CLAP", DR_MCLAP,             {50, 80, 3, 40, 70, 40, 64, 30}, NOLY},
    {"TIGHT CLAP", DR_MCLAP,       {30, 90, 2, 25, 50, 50, 64, 0}, NOLY},
    {"BIG CLAP", DR_MCLAP,         {70, 75, 4, 55, 85, 35, 62, 70}, NOLY},
    {"FINGER SNAP", DR_MCLAP,      {18, 105, 0, 20, 30, 70, 70, 0}, NOLY},
    {"CROWD", DR_MCLAP,            {60, 70, 5, 90, 75, 25, 60, 50}, NOLY},
    /*                              TUNE DECAY DROP SPEED SKIN SHAPE RING CLICK */
    {"LOW TOM", DR_MTOM,           {58, 60, 30, 45, 25, 10, 40, 30}, NOLY},
    {"MID TOM", DR_MTOM,           {64, 55, 28, 45, 25, 10, 40, 30}, NOLY},
    {"HIGH TOM", DR_MTOM,          {70, 50, 26, 45, 25, 10, 40, 30}, NOLY},
    {"SYNTH TOM", DR_MTOM,         {64, 65, 70, 40, 10, 40, 10, 20}, NOLY},
    {"FLOOR TOM", DR_MTOM,         {54, 75, 20, 50, 35, 5, 60, 20}, NOLY},
    /*                              TUNE DECAY RATIO DEPTH DROP SPEED NOISE SHAPE */
    {"RIM", DR_MPERC,              {76, 14, 4, 40, 10, 20, 50, 20}, NOLY},
    {"WOOD", DR_MPERC,             {70, 22, 6, 30, 15, 25, 15, 15}, NOLY},
    {"COWBELL", DR_MPERC,          {72, 50, 2, 55, 0, 30, 0, 60}, NOLY},
    {"BLIP", DR_MPERC,             {72, 28, 3, 70, 50, 30, 0, 30}, NOLY},
    {"CLAVE", DR_MPERC,            {86, 26, 1, 10, 0, 20, 10, 10}, NOLY},
    {"BELL", DR_MPERC,             {78, 80, 8, 50, 0, 20, 0, 90}, NOLY},
    {"ZAP", DR_MPERC,              {66, 40, 3, 90, 110, 40, 10, 40}, NOLY},
    {"KNOCK", DR_MPERC,            {62, 18, 0, 50, 30, 30, 40, 10}, NOLY},
};
#define NPRE (sizeof PRE / sizeof PRE[0])
uint32_t mach_npresets(void) { return NPRE; }
const char *mach_preset_name(uint32_t i) { return PRE[i % NPRE].name; }
uint32_t mach_preset_drum(uint32_t i) { return PRE[i % NPRE].drum; }
void mach_preset(uint8_t *snd, uint32_t i)
{
    const mpre_t *p = &PRE[i % NPRE];
    const mach_t *m = &MACH[(p->drum - DR_MHATS) % NMACH];
    uint32_t k;
    snd[D_DRUM] = p->drum;
    for (k = 0; k < 8u; k++) snd[m->slot[k]] = p->v[k];
    snd[D_LKIND] = p->ly[0]; snd[D_LLEVEL] = p->ly[1]; snd[D_LTUNE] = p->ly[2]; snd[D_LDECAY] = p->ly[3];
    snd[S_PRESET] = (uint8_t)(MP_BASE + i % NPRE);
}
void mach_defaults(uint8_t *snd, uint32_t drum)
{
    uint32_t i;
    for (i = 0; i < NPRE; i++) if (PRE[i].drum == drum) { mach_preset(snd, i); return; }
}
static uint32_t pre_of(const char *name)
{
    uint32_t i, k;
    for (i = 0; i < NPRE; i++) {
        for (k = 0; name[k] && PRE[i].name[k] == name[k]; k++) ;
        if (!name[k] && !PRE[i].name[k]) return i;
    }
    return 0;
}

const char *lane_label(uint32_t l, char *b)             /* the grid's: its sound's name, or its drum's (short) */
{
    const uint8_t *q = lanes[l % NLANE].snd;
    char *p = b;
    const char *s;
    if (q[S_PRESET] >= MP_BASE && q[S_PRESET] < MP_BASE + NPRE && PRE[q[S_PRESET] - MP_BASE].drum == q[D_DRUM])
        s = PRE[q[S_PRESET] - MP_BASE].name;
    else {
        s = sound_value(E_DRUMS, D_DRUM, q[D_DRUM], b);
        if (s[0] == 'C' && s[1] == 'L' && s[2] == 'A' && s[3] == 'S' && s[4] == 'S' && s[5] == 'I' && s[6] == 'C' && s[7] == ' ') s += 8;
    }
    if (s == b) return b;
    while (*s) *p++ = *s++;
    *p = 0;
    return b;
}

/* ---- the kits: each lane's sound (RECESS's lane roles: kick, snare, clap, rim, closed and open hat, cymbal, cowbell,
 * three toms, kick 2, snare 2, blip, metal, shaker), its level, place and reverb ---- */
typedef struct { const char *name; const char *lane[NLANE]; uint8_t reverb, crush; } mkit_t;
static const mkit_t MKIT[] = {
    {"MICRO", {"ROUND KICK", "TIGHT SNARE", "FINGER SNAP", "RIM", "TIGHT HAT", "OPEN HAT", "TINY SPLASH", "WOOD",
               "LOW TOM", "MID TOM", "HIGH TOM", "CLICKY", "GHOST", "BLIP", "FM TICK", "TINY SHAKE"}, 8, 0},
    {"DUB", {"SUB KICK", "ROOM SNARE", "BIG CLAP", "KNOCK", "SOFT HAT", "WASHY OPEN", "DARK WASH", "BELL",
             "FLOOR TOM", "LOW TOM", "MID TOM", "ROUND KICK", "BRUSHED", "ZAP", "RIDE BELL", "GOURD"}, 30, 0},
    {"GLITCH", {"DIST KICK", "RIMMY", "TIGHT CLAP", "BLIP", "FM TICK", "SIZZLE", "CHINA", "COWBELL",
                "SYNTH TOM", "SYNTH TOM", "SYNTH TOM", "CLICKY", "PICCOLO", "ZAP", "CHIP HAT", "CABASA"}, 10, 40},
    {"WOOD", {"SOFT KICK", "BRUSHED", "CLAP", "WOOD", "DUST HAT", "OPEN HAT", "RIDE", "CLAVE",
              "LOW TOM", "MID TOM", "HIGH TOM", "ROUND KICK", "GHOST", "KNOCK", "BELL TINK", "MARACA"}, 14, 0},
};
#define NMKIT (sizeof MKIT / sizeof MKIT[0])
static const uint8_t KLEVEL[NLANE] = {112, 96, 88, 84, 82, 74, 68, 76, 94, 92, 90, 100, 66, 78, 70, 80};
static const uint8_t KPAN[NLANE] = {64, 64, 58, 56, 74, 74, 84, 46, 48, 64, 80, 64, 64, 40, 88, 82};
static const int8_t KTUNE[NLANE] = {0, 0, 0, 0, 0, 0, 0, 0, -5, 0, 6, 7, 4, 0, 0, 0};
uint32_t mach_nkits(void) { return NMKIT; }
const char *mach_kit_name(uint32_t k) { return MKIT[k % NMKIT].name; }
void mach_kit_sound(uint32_t k, uint32_t lane, uint8_t *snd)   /* (on a fresh drums sound) */
{
    const mkit_t *kt = &MKIT[k % NMKIT];
    uint32_t l = lane % NLANE, i = pre_of(kt->lane[l]);
    int32_t t;
    mach_preset(snd, i);
    if (PRE[i].drum != DR_MCLAP) {                      /* (the role's tune: toms apart, kick 2 and snare 2 up) */
        t = (int32_t)snd[D_TUNE] + KTUNE[l];
        snd[D_TUNE] = (uint8_t)(t < 0 ? 0 : t > 127 ? 127 : t);
    }
    snd[S_LEVEL] = KLEVEL[l]; snd[S_PAN] = KPAN[l];
    snd[S_REVERB] = (uint8_t)(l == 0u || l == 11u ? kt->reverb / 4u : kt->reverb);
    snd[S_CRUSH] = (uint8_t)(l == 0u ? 0u : kt->crush);
    snd[D_CHOKE] = (uint8_t)(l == 4u || l == 5u ? 1u : 0u);   /* (the hats: one group) */
}
#endif
