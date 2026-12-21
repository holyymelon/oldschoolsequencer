/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's drum machines: what each one's knobs are, its ENV pages, its sounds (PRESETS on ENV) and the kits made of
 * them (SEL + PRESETS). Their sound: recess/rcs_drum.inc, in the voice.
 *
 * A machine's 8 knobs live in the lane's sound: TUNE, DECAY, COLOUR in the drums' own places (D_TUNE, D_DECAY, D_TONE:
 * MACROS move them, GENERATE's TUNE locks too), SNAP or CLICK in D_SNAP, the rest in D_M0..D_M5, each machine its own
 * meaning. Page 1: DRUM and the three most used; page 2: four more; page 3: the last, VELOCITY and two more; page 4:
 * its MODEL (HATS and CYMBALS: TYPE, on page 2, has 8) and what shapes it; then the LAYER, the FILTER, MIX, FX and GROUP
 * every lane has. The knobs of pages 3 and 4 live in D_M6..D_M10: 0 is each one's sound as it was before them. */
#include "oss.h"
#ifdef RECESS

#define N_ 255u
static const char *const HTYPE_NAME[8] = {"METAL", "NOISE", "RING", "FM", "CHIP", "BELL", "PULSE", "GLASS"};
static const char *const CTYPE_NAME[8] = {"SPLASH", "BELL", "CHINA", "RIDE", "CRASH", "GONG", "SIZZLE", "TRASH"};
static const char *const N4_NAME[4] = {"1", "2", "3", "4"};
static const char *const N6_NAME[6] = {"1", "2", "3", "4", "5", "6"};
static const char *const PRATIO_NAME[12] = {"0.5", "1", "1.41", "2", "2.76", "3", "3.5", "4.2", "5.4", "7", "8.3", "11"};
static const char *const KMODEL_NAME[8] = {"SINE", "FM", "SKIN", "FOLD", "SYNC", "HARD", "RUMBLE", "CHIP"};
static const char *const SMODEL_NAME[8] = {"ACOUSTIC", "ELECTRO", "GATED", "TRASH", "REVERSE", "CHIP", "BRUSH", "RIMSHOT"};
static const char *const CMODEL_NAME[3] = {"ANALOG", "CROWD", "CLEAN"};
static const char *const TMODEL_NAME[3] = {"SKIN", "ELECTRO", "HOLLOW"};
static const char *const PMODEL_NAME[3] = {"FM", "MODAL", "TICK"};
static const char *const SHMODEL_NAME[3] = {"SAND", "SEEDS", "BELLS"};
static const char *const XTYPE_NAME[9] = {"ANY", "METAL", "NOISE", "RING", "FM", "CHIP", "BELL", "PULSE", "GLASS"};
static const char *const XMODEL_NAME[4] = {"ANY", "FM", "MODAL", "TICK"};
static const char *const KEEP_NAME[KEEP_N] = {"STEPS", "ONE"};
static const char *const BMODEL_NAME[BM_N] = {"SUB", "808", "ACID", "FM", "REESE"};
static const char *const HOLD_NAME[2] = {"OFF", "ON"};
static const char *const NMODEL_NAME[NM_N] = {"CRACKLE", "IMPACT", "ZAP"};
static const char *const LEN_NAME[7] = {"1/16", "1/8", "1/4", "1/2", "1 BAR", "2 BARS", "4 BARS"};
static const char *const VOWEL_NAME[VW_N] = {"AH", "EH", "EE", "OH", "OO"};
static const char *const START_NAME[VS_N] = {"NONE", "H", "T", "K", "SH"};
static const char *const GMODEL_NAME[GM_N] = {"ANY", "BITS", "BUZZ", "MODEM", "STUTTER"};
#define PT(n) {n, SF_PCT, 127, 0}
#define NM(n) {n, SF_NUM, 127, 0}
#define SM(n) {n, SF_SEMI, 127, 0}
#define LS(n, l, k) {n, SF_LIST, (k) - 1, l}
#define NO_ {"", SF_NUM, 127, 0}
#define NMK 14u                                         /* (a machine's knobs: its 8, then pages 3 and 4's 5, then
                                                         *  KICK's and SNARE's CHARACTER) */
typedef struct { const char *name; uint8_t slot[NMK]; sp_t sp[NMK]; } mach_t;
static const mach_t MACH[NMACH] = {
    {"HATS", {D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4, D_M6, D_M7, D_M8, D_M9, N_, N_},
     {SM("TUNE"), NM("DECAY"), PT("COLOUR"), LS("TYPE", HTYPE_NAME, 8), PT("METAL"), PT("NOISE"), PT("RESONANCE"), PT("ATTACK"),
      PT("CHICK"), PT("TAIL"), PT("GRIT"), PT("SWEEP"), NO_, NO_}},
    {"SHAKER", {D_DECAY, D_M0, D_TONE, D_M1, D_M2, D_M3, D_M4, D_M5, D_M6, D_M7, D_M8, D_M9, D_M10, N_},
     {NM("LENGTH"), PT("GRAINS"), PT("COLOUR"), LS("SHAKES", N4_NAME, 4), NM("SPACING"), PT("ACCENT"), PT("SHELL"), PT("RESONANCE"),
      LS("MODEL", SHMODEL_NAME, 3), PT("LOOSE"), PT("SWELL"), PT("BEAD"), PT("SPREAD"), NO_}},
    {"CYMBALS", {D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4, D_M6, D_M7, D_M8, D_M9, N_, N_},
     {SM("TUNE"), NM("DECAY"), PT("COLOUR"), LS("TYPE", CTYPE_NAME, 8), PT("SIZE"), PT("BELL"), PT("WASH"), PT("SHIMMER"),
      PT("STICK"), PT("TAIL"), PT("GRIT"), PT("DIP"), NO_, NO_}},
    {"SNARE", {D_TUNE, D_DECAY, D_M0, D_SNAP, D_M1, D_M2, D_TONE, D_M3, D_M6, D_M7, D_M8, D_M9, D_M10, D_M5},
     {SM("TUNE"), NM("DECAY"), PT("SNARES"), PT("SNAP"), PT("TENSION"), NM("RATTLE"), PT("COLOUR"), PT("RING"),
      LS("MODEL", SMODEL_NAME, 8), PT("WIRE LOW"), PT("ROOM"), PT("SHELL"), PT("GRIT"), PT("CHARACTER")}},
    {"KICK", {D_TUNE, D_DECAY, D_M0, D_M1, D_SNAP, D_M2, D_M3, D_M4, D_M6, D_M7, D_M8, D_M9, D_M10, D_M5},
     {SM("TUNE"), NM("DECAY"), NM("DROP"), PT("SPEED"), PT("CLICK"), PT("SHAPE"), PT("BOOM"), PT("TIGHT"),
      LS("MODEL", KMODEL_NAME, 8), NM("BEND"), PT("ATTACK"), PT("GROWL"), PT("BEATER"), PT("CHARACTER")}},
    {"CLAP", {D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_TUNE, D_M4, D_M6, D_M7, D_M8, D_M9, D_M10, N_},
     {NM("DECAY"), PT("COLOUR"), LS("CLAPS", N6_NAME, 6), NM("SPREAD"), PT("TAIL"), PT("RESONANCE"), SM("TUNE"), PT("ROOM"),
      LS("MODEL", CMODEL_NAME, 3), PT("LOOSE"), NM("BURST"), PT("PALM"), PT("HANDS"), NO_}},
    {"TOM", {D_TUNE, D_DECAY, D_M0, D_M1, D_M2, D_M3, D_M4, D_SNAP, D_M6, D_M7, D_M8, D_M9, D_M10, N_},
     {SM("TUNE"), NM("DECAY"), NM("DROP"), PT("SPEED"), PT("SKIN"), PT("SHAPE"), PT("RING"), PT("CLICK"),
      LS("MODEL", TMODEL_NAME, 3), PT("HEAD"), NM("BEND"), PT("GROWL"), PT("MODES"), NO_}},
    {"PERC", {D_TUNE, D_DECAY, D_M0, D_M1, D_M2, D_M3, D_M4, D_M5, D_M6, D_M7, D_M8, D_M9, D_M10, N_},
     {SM("TUNE"), NM("DECAY"), LS("RATIO", PRATIO_NAME, 12), PT("DEPTH"), NM("DROP"), PT("SPEED"), PT("NOISE"), PT("SHAPE"),
      LS("MODEL", PMODEL_NAME, 3), PT("CLICK"), PT("COLOUR"), PT("OVERTONES"), LS("RATIO 2", PRATIO_NAME, 12), NO_}},
    /* the mutants: WILD, LOCK, KEEP first (each hit's sound: recess/rcs_drum.inc mut_q), then where the hits center */
    {"MUTANT HATS", {D_WILD, D_LOCK, D_KEEP, D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4, D_M8, D_M7, N_},
     {PT("WILD"), PT("LOCK"), LS("KEEP", KEEP_NAME, KEEP_N), SM("TUNE"), NM("DECAY"), PT("COLOUR"), LS("TYPE", XTYPE_NAME, 9),
      PT("METAL"), PT("NOISE"), PT("RESONANCE"), PT("ATTACK"), PT("GRIT"), PT("TAIL"), NO_}},
    {"MUTANT PERC", {D_WILD, D_LOCK, D_KEEP, D_TUNE, D_DECAY, D_TONE, D_M6, D_M0, D_M1, D_M2, D_M4, D_M7, D_M9, N_},
     {PT("WILD"), PT("LOCK"), LS("KEEP", KEEP_NAME, KEEP_N), SM("TUNE"), NM("DECAY"), PT("COLOUR"), LS("MODEL", XMODEL_NAME, 4),
      LS("RATIO", PRATIO_NAME, 12), PT("DEPTH"), NM("DROP"), PT("NOISE"), PT("SHAPE"), PT("OVERTONES"), NO_}},
    {"BASS", {D_M0, D_TONE, D_DECAY, D_M1, D_M2, D_M3, D_M4, D_M5, D_M6, D_M7, D_SNAP, D_TUNE, D_M8, N_},
     {LS("MODEL", BMODEL_NAME, BM_N), PT("COLOUR"), NM("DECAY"), LS("HOLD", HOLD_NAME, 2), PT("RESONANCE"), PT("ENV"), PT("GLIDE"),
      PT("DRIVE"), PT("SHAPE"), PT("SUB"), PT("CLICK"), SM("TUNE"), PT("ACCENT"), NO_}},
    {"NOISE FX", {D_M0, D_M1, D_TUNE, D_TONE, D_DECAY, D_M2, D_M3, D_M4, D_M5, D_M6, D_M7, D_M8, N_, N_},
     {LS("MODEL", NMODEL_NAME, NM_N), LS("LENGTH", LEN_NAME, 7), SM("TUNE"), PT("COLOUR"), NM("DECAY"), PT("DENSITY"), PT("NOISE"),
      PT("BODY"), NM("SWEEP"), PT("RESONANCE"), PT("DRIVE"), NM("CURVE"), NO_, NO_}},
    {"VOX", {D_M0, D_M1, D_M2, D_M3, D_M4, D_DECAY, D_TUNE, D_TONE, D_M5, D_M6, D_M7, D_M8, D_M9, N_},
     {LS("VOWEL", VOWEL_NAME, VW_N), LS("TO", VOWEL_NAME, VW_N), NM("MORPH"), LS("START", START_NAME, VS_N), LS("HOLD", HOLD_NAME, 2),
      NM("DECAY"), SM("TUNE"), PT("COLOUR"), PT("BREATH"), NM("SIZE"), PT("VIBRATO"), PT("GLIDE"), PT("GRIT"), NO_}},
    {"GLITCH", {D_WILD, D_LOCK, D_KEEP, D_M0, D_TUNE, D_DECAY, D_TONE, D_M1, D_M2, D_M3, D_M4, D_M6, D_M7, N_},
     {PT("WILD"), PT("LOCK"), LS("KEEP", KEEP_NAME, KEEP_N), LS("MODEL", GMODEL_NAME, GM_N), SM("TUNE"), NM("DECAY"), PT("COLOUR"),
      PT("RATE"), PT("CRUSH"), PT("JITTER"), PT("CHOP"), PT("DRIVE"), NM("SWEEP"), NO_}},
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
    for (k = 0; k < NMK; k++) if (m->slot[k] == i) return &m->sp[k];
    if (i == D_TUNE || i == D_DECAY || i == D_TONE || i == D_SNAP || i == D_PUNCH || (i >= D_M0 && i <= D_M5) || (i >= D_M6 && i <= D_M10))
        return &NONE;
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
#define MPAGESC(nm, a1, a2, a3, a4, s0, s1, s2, s3, s4, s5, s6, s7, t0, t1, u0, u1, u2, u3)                          \
    {{nm, a1, {D_DRUM, s0, s1, s2}, PIC_DRUM}, {nm " 2", a2, {s3, s4, s5, s6}, PIC_HIT},                                 \
     {nm " 3", a3, {s7, S_VELO, t0, t1}, PIC_HIT}, {nm " 4", a4, {u0, u1, u2, u3}, PIC_HIT}, COMMON_PAGES}
#define MPAGES(nm, a1, a2, a3, a4, s0, s1, s2, s3, s4, s5, s6, s7, t0, t1, u0, u1, u2)                               \
    MPAGESC(nm, a1, a2, a3, a4, s0, s1, s2, s3, s4, s5, s6, s7, t0, t1, u0, u1, u2, N_)
#define NMPAGE 9u
static const spage_t MPAGE[NMACH][NMPAGE] = {
    MPAGES("HATS", "HI-HATS: TUNE, DECAY (CLOSED TO OPEN), COLOUR: HOW HIGH THE SIZZLE SITS. PRESETS: A HAT'S SOUND",
           "TYPE: METAL, NOISE, RING, FM, CHIP (ONE BIT), BELL, PULSE OR GLASS. METAL: HOW FAR APART ITS TONES; NOISE: HOW "
           "MUCH HISS; RESONANCE: A RING IN THE SIZZLE",
           "ATTACK: SHARP, OR SOFTER AND SOFTER. VELOCITY: HARDER HITS LOUDER, BRIGHTER, LONGER. CHICK: THE STICK'S CHICK "
           "LOUDER AND LONGER; TAIL: A SLOWER SECOND FADE",
           "GRIT: THE TONE FOLDED, DIRTIER AND CHIPPIER; SWEEP: HOW FAR ITS BRIGHTNESS FALLS AS IT HITS, A ZIPPY OPEN",
           D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4, D_M6, D_M7, D_M8, D_M9, N_),
    MPAGES("SHAKER", "SHAKERS: A CLOUD OF GRAINS. LENGTH: EACH STROKE'S; GRAINS: A FEW BEADS TO SAND; COLOUR: HOW HIGH THEY "
           "RING. PRESETS: A SHAKER'S SOUND",
           "SHAKES: 1 TO 4 STROKES A HIT, SPACING APART; ACCENT: THE LATER ONES SOFTER; SHELL: THE GOURD'S OWN LOW TONE",
           "RESONANCE: HOW CLEARLY THE BEADS RING. VELOCITY: HARDER SHAKES LOUDER, DENSER, BRIGHTER. LOOSE: THE HAND LESS "
           "EVEN; SWELL: EACH STROKE SWELLS IN",
           "MODEL: SAND, SEEDS (HARD CLICKY GRAINS) OR BELLS (GRAINS THAT RING: A SLEIGH). BEAD: EACH GRAIN SHORT TO LONG; "
           "SPREAD: ITS SECOND TONE FURTHER UP",
           D_DECAY, D_M0, D_TONE, D_M1, D_M2, D_M3, D_M4, D_M5, D_M7, D_M8, D_M6, D_M9, D_M10),
    MPAGES("CYMBALS", "SMALL CYMBALS: TUNE, DECAY, COLOUR: HOW BRIGHT THE WASH. PRESETS: A CYMBAL'S SOUND",
           "TYPE: SPLASH, BELL, CHINA, RIDE, CRASH, GONG, SIZZLE (RIVETS) OR TRASH. SIZE: TINY TO BIG; BELL: ITS PING; WASH: "
           "ITS HISS AND SHIMMERING METAL",
           "SHIMMER: THE TONES BEATING AGAINST EACH OTHER. VELOCITY: HARDER HITS LOUDER, BRIGHTER, LONGER. STICK: THE TIP "
           "AS IT HITS; TAIL: A SLOWER SECOND FADE",
           "GRIT: THE METAL FOLDED, TRASHIER, ON ANY TYPE; DIP: ITS PITCH BENDING AS IT IS STRUCK, A GONG'S WOBBLE",
           D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4, D_M6, D_M7, D_M8, D_M9, N_),
    MPAGESC("SNARE", "SNARES: TUNE AND DECAY OF THE DRUM'S BODY; SNARES: THE WIRES' RATTLE. PRESETS: A SNARE'S SOUND",
           "SNAP: THE STICK'S CLICK. TENSION: THE SKIN'S PITCH FALLING AS IT HITS; RATTLE: HOW LONG THE WIRES GO ON; "
           "COLOUR: HOW BRIGHT THEY ARE",
           "RING: THE SHELL'S OVERTONES, TIGHT TO RINGING. VELOCITY: HARDER HITS LOUDER, SNAPPIER. WIRE LOW: HOW LOW THE "
           "WIRES REACH, FIZZY TO THICK; ROOM: A SHORT ROOM",
           "MODEL: 8 SNARES. SHELL: ITS OVERTONES WOOD TO METAL; GRIT: FOLDED; CHARACTER: EACH MODEL'S OWN",
           D_TUNE, D_DECAY, D_M0, D_SNAP, D_M1, D_M2, D_TONE, D_M3, D_M7, D_M8, D_M6, D_M9, D_M10, D_M5),
    MPAGESC("KICK", "KICKS: TUNE, DECAY, DROP: HOW FAR THE PITCH FALLS FROM. PRESETS: A KICK'S SOUND",
           "SPEED: HOW FAST IT FALLS; CLICK: THE BEATER; SHAPE: ROUND TO HARD; BOOM: A LOWER TONE RINGING UNDER IT",
           "TIGHT: HELD, THEN CUT SHORT. VELOCITY: HARDER HITS LOUDER, CLICKIER, FURTHER DROP. BEND: A SLOWER SECOND FALL, "
           "SO MANY SEMITONES; ATTACK: SOFTER IN",
           "MODEL: 8 KICKS. GROWL: A SECOND SINE BENDING IT; BEATER: THE CLICK HARD TO A SOFT THUD; CHARACTER: EACH "
           "MODEL'S OWN",
           D_TUNE, D_DECAY, D_M0, D_M1, D_SNAP, D_M2, D_M3, D_M4, D_M7, D_M8, D_M6, D_M9, D_M10, D_M5),
    MPAGES("CLAP", "CLAPS: DECAY OF ITS TAIL; COLOUR: HOW HIGH; CLAPS: HOW MANY HANDS. PRESETS: A CLAP'S SOUND",
           "SPREAD: HOW LOOSELY THEY COME; TAIL: HOW LOUD THE LAST ONE RINGS; RESONANCE: A RING IN IT; TUNE: ALL OF IT "
           "HIGHER OR LOWER",
           "ROOM: A DARKER ECHO AROUND IT. VELOCITY: HARDER CLAPS LOUDER AND BRIGHTER. LOOSE: THE CLAPS LESS EVEN; BURST: "
           "EACH CLAP SHORT TO LONG",
           "MODEL: ANALOG, CROWD (MANY HANDS AT ONCE) OR CLEAN (EVEN, SYNTHETIC). PALM: A LOW THUMP UNDER EACH; HANDS: "
           "EACH CLAP A DIFFERENT PITCH",
           D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_TUNE, D_M4, D_M7, D_M8, D_M6, D_M9, D_M10),
    MPAGES("TOM", "TOMS: TUNE, DECAY, DROP: HOW FAR THE PITCH FALLS FROM. PRESETS: A TOM'S SOUND",
           "SPEED: HOW FAST IT FALLS; SKIN: THE HEAD'S SLAP; SHAPE: ROUND TO HARD; RING: THE SHELL'S OVERTONES",
           "CLICK: THE STICK. VELOCITY: HARDER HITS LOUDER, FURTHER DROP, MORE SKIN. HEAD: THE SLAP HIGHER; BEND: A SLOWER "
           "SECOND FALL, SO MANY SEMITONES",
           "MODEL: SKIN, ELECTRO (A SINE, NO NOISE) OR HOLLOW (A SLIT DRUM). GROWL: A SECOND SINE BENDING IT; MODES: ITS "
           "OVERTONES, A SKIN TO A BAR TO A TUBE",
           D_TUNE, D_DECAY, D_M0, D_M1, D_M2, D_M3, D_M4, D_SNAP, D_M7, D_M8, D_M6, D_M9, D_M10),
    MPAGES("PERC", "PERCUSSION: TWO SINES, ONE MOVING THE OTHER: RIMS, WOOD, BELLS, BLIPS. TUNE, DECAY, RATIO: THE "
           "SECOND'S PITCH. PRESETS: A SOUND",
           "DEPTH: HOW HARD THE SECOND MOVES THE FIRST; DROP AND SPEED: THE PITCH FALLING; NOISE: A BURST IN IT",
           "SHAPE: THE DEPTH GOING FAST (A KNOCK) OR STAYING (A BELL). VELOCITY: HARDER HITS LOUDER, BRIGHTER. CLICK: A "
           "SHARPER HIT; COLOUR: ITS NOISE HIGHER",
           "MODEL: FM, MODAL (TONES SIDE BY SIDE: WOOD, BARS, BELLS) OR TICK (NOISE RINGING AT ITS PITCH). OVERTONES: THE "
           "OTHER TONES HEARD; RATIO 2: THE THIRD TONE'S PITCH",
           D_TUNE, D_DECAY, D_M0, D_M1, D_M2, D_M3, D_M4, D_M5, D_M7, D_M8, D_M6, D_M9, D_M10),
    MPAGES("MUTANT", "EVERY HIT A NEW HAT AROUND THE KNOBS. WILD: HOW FAR; LOCK: HOW MUCH IS KEPT; KEEP: EACH STEP'S "
           "(STEPS) OR ONE (ONE)",
           "TUNE, DECAY, COLOUR: WHERE THE HITS CENTER. TYPE: ANY (EACH HIT ITS OWN) OR ONE OF HATS' EIGHT",
           "METAL: HOW FAR APART ITS TONES, EACH HIT SPREADING THEM ITS OWN WAY. VELOCITY: HARDER HITS LOUDER, BRIGHTER. "
           "NOISE: HOW MUCH HISS; RESONANCE: A RING IN THE SIZZLE",
           "ATTACK: SHARP TO SOFT; GRIT: FOLDED, DIRTIER; TAIL: A SLOWER SECOND FADE. LOCK 100%: THE SOUNDS STAY, KEPT WITH "
           "THE SET",
           D_WILD, D_LOCK, D_KEEP, D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4, D_M8, D_M7),
    MPAGES("MUTANT", "EVERY HIT A NEW PERCUSSION SOUND AROUND THE KNOBS. WILD: HOW FAR; LOCK: HOW MUCH IS KEPT; KEEP: "
           "EACH STEP'S OR ONE",
           "TUNE, DECAY, COLOUR: WHERE THE HITS CENTER. MODEL: ANY (EACH HIT ITS OWN), FM, MODAL OR TICK",
           "RATIO: THE SECOND TONE'S PITCH, EACH HIT BENDING IT ITS OWN WAY. VELOCITY: HARDER HITS LOUDER, BRIGHTER. "
           "DEPTH: HOW HARD IT MOVES THE FIRST; DROP: THE PITCH FALLING",
           "NOISE: A BURST IN IT; SHAPE: A KNOCK TO A BELL; OVERTONES: THE OTHER TONES HEARD. LOCK 100%: THE SOUNDS STAY, "
           "KEPT WITH THE SET",
           D_WILD, D_LOCK, D_KEEP, D_TUNE, D_DECAY, D_TONE, D_M6, D_M0, D_M1, D_M2, D_M4, D_M7, D_M9),
    MPAGES("BASS", "THE STEP'S NOTE, AN OCTAVE UNDER, IN GLO > KEY'S SCALE. MODEL: SUB, 808, ACID, FM OR REESE. COLOUR: "
           "BRIGHTER; DECAY: HOW LONG",
           "HOLD ON: THE STEP'S LENGTH HOLDS IT, THEN DECAY; OFF: ONE SHOT. RESONANCE: THE FILTER'S RING; ENV: ITS SWEEP "
           "(808: THE DROP; FM: THE GROWL); GLIDE: A SLIDE STEP'S TIME",
           "DRIVE: DIRTIER. VELOCITY: HARDER NOTES LOUDER, BRIGHTER. SHAPE: SUB ITS OVERTONES, 808 THE DROP'S SPEED, ACID "
           "SAW TO SQUARE, FM THE RATIO, REESE HOW FAR APART. SUB: AN OCTAVE UNDER",
           "CLICK: A SHARPER START. TUNE: ALL OF IT HIGHER OR LOWER. ACCENT: HOW MUCH AN ACCENTED STEP OPENS THE FILTER AND "
           "RINGS",
           D_M0, D_TONE, D_DECAY, D_M1, D_M2, D_M3, D_M4, D_M5, D_M6, D_M7, D_SNAP, D_TUNE, D_M8),
    MPAGES("NOISE FX", "MODEL: CRACKLE (VINYL, FIRE), IMPACT (A BOOM FALLING, FOR THE ONE) OR ZAP (LASERS). LENGTH: "
           "1/16 TO 4 BARS, IN TIME",
           "TUNE: HIGHER OR LOWER. DECAY: ITS TAIL AFTER LENGTH. DENSITY: CRACKLE'S POPS, IMPACT'S DEBRIS, HOW MANY ZAPS (1 "
           "TO 4). NOISE: HOW MUCH HISS",
           "BODY: THE TONE (A POP'S THUMP, THE BOOM, THE ZAP). VELOCITY: HARDER LOUDER, BRIGHTER. SWEEP: HOW FAR IT MOVES "
           "(ZAP: UNDER HALF RISING); RESONANCE: A RING",
           "DRIVE: DIRTIER. CURVE: THE SWEEP FAST THEN SLOW, OR SLOW THEN FAST",
           D_M0, D_M1, D_TONE, D_TUNE, D_DECAY, D_M2, D_M3, D_M4, D_M5, D_M6, D_M7, D_M8, N_),
    MPAGES("VOX", "A VOICE SINGING THE STEP'S NOTE, IN GLO > KEY'S SCALE. VOWEL: AH, EH, EE, OH, OO; TO: THE ONE IT MOVES "
           "TO; MORPH: HOW SLOWLY (0: IT STAYS)",
           "START: H, T, K OR SH BEFORE THE VOWEL. HOLD ON: THE STEP'S LENGTH HOLDS IT, THEN DECAY; OFF: ONE SHOT. COLOUR: "
           "DARK TO BRIGHT",
           "BREATH: AIR IN IT. VELOCITY: HARDER LOUDER, BRIGHTER. SIZE: UNDER HALF A BIGGER THROAT, OVER A SMALLER. VIBRATO: "
           "COMING IN AS IT HOLDS",
           "GLIDE: A SLIDE STEP'S TIME. GRIT: ROUGH, A FRY. TUNE: ALL OF IT HIGHER OR LOWER",
           D_M0, D_M1, D_M2, D_M3, D_M4, D_DECAY, D_TONE, D_M5, D_M6, D_M7, D_M8, D_M9, D_TUNE),
    MPAGES("GLITCH", "EVERY HIT A NEW GLITCH AROUND THE KNOBS. WILD: HOW FAR; LOCK: HOW MUCH IS KEPT; KEEP: EACH STEP'S "
           "(STEPS) OR ONE (ONE)",
           "MODEL: ANY (EACH HIT ITS OWN), BITS (A SHIFT REGISTER'S NOISE), BUZZ (A PULSE JUMPING), MODEM (TONES SWITCHING) "
           "OR STUTTER (A BLIP AGAIN AND AGAIN)",
           "RATE: HOW FAST IT CHANGES. VELOCITY: HARDER LOUDER, BRIGHTER. CRUSH: FEWER SAMPLES AND BITS; JITTER: HOW FAR IT "
           "JUMPS",
           "CHOP: CUT ON AND OFF AT RATE. DRIVE: DIRTIER. SWEEP: ITS PITCH MOVING, UNDER HALF DOWN, OVER UP",
           D_WILD, D_LOCK, D_KEEP, D_M0, D_TUNE, D_DECAY, D_TONE, D_M1, D_M2, D_M3, D_M4, D_M6, D_M7),
};
/* KICK's and SNARE's page 4, its text by the MODEL on it (what CHARACTER does: each its own) */
static const char *const KICK4[8] = {
    TX("SINE: A PURE ONE. GROWL: A SECOND SINE BENDING IT; BEATER: THE CLICK HARD TO A SOFT THUD; CHARACTER: PUNCH, THE "
       "TOP PITCH HELD A MOMENT"),
    TX("FM: A BRIGHT THWACK. GROWL: MORE OF IT; BEATER: THE CLICK HARD TO A SOFT THUD; CHARACTER: ITS RATIO, AN OCTAVE TO "
       "METAL"),
    TX("SKIN: A SHELL AND BEATER. GROWL: A SECOND SINE BENDING IT; BEATER: THE CLICK HARD TO A SOFT THUD; CHARACTER: THE "
       "SHELL'S RING, SHORT TO DEEP"),
    TX("FOLD: GNARLY (SHAPE: HOW HARD). GROWL: A SECOND SINE BENDING IT; BEATER: THE CLICK HARD TO A SOFT THUD; "
       "CHARACTER: LOPSIDED, ROUGHER"),
    TX("SYNC: A SECOND SINE SYNCED TO IT, FALLING: A BITING ZAP. GROWL: A SINE BENDING IT; BEATER: CLICK TO THUD; "
       "CHARACTER: THE BITE"),
    TX("HARD: CLIPPED HARD, GABBER (SHAPE: HOW HARD). GROWL: A SINE BENDING IT; BEATER: CLICK TO THUD; CHARACTER: ITS "
       "DISTORTED TAIL, LONGER"),
    TX("RUMBLE: A LOW, DRIVEN ROAR ROLLING IN AFTER IT. GROWL: A SINE BENDING IT; BEATER: CLICK TO THUD; CHARACTER: HOW "
       "LONG IT ROLLS"),
    TX("CHIP: 8-BIT, ITS PITCH IN STEPS (SHAPE: A TRIANGLE TO A SQUARE). GROWL: A SINE BENDING IT; BEATER: CLICK TO "
       "THUD; CHARACTER: CHUNKIER STEPS")};
static const char *const SNARE4[8] = {
    TX("ACOUSTIC: SKIN, SHELL AND WIRES. SHELL: ITS OVERTONES WOOD TO METAL; GRIT: FOLDED; CHARACTER: THE STICK FROM THE "
       "CENTRE TO THE EDGE"),
    TX("ELECTRO: TWO SINES AND HISS. SHELL: ITS OVERTONES WOOD TO METAL; GRIT: FOLDED; CHARACTER: THE TWO SINES' BALANCE, "
       "LOW TO HIGH"),
    TX("GATED: THE WIRES AND A ROOM HELD FOR DECAY, THEN CUT. SHELL: WOOD TO METAL; GRIT: FOLDED; CHARACTER: THE CUT TO A "
       "SHORT FADE"),
    TX("TRASH: CRUSHED, FOLDED. SHELL: ITS OVERTONES WOOD TO METAL; GRIT: FOLDED HARDER; CHARACTER: HOW CRUSHED"),
    TX("REVERSE: SWELLING OVER DECAY, ITS PITCH RISING, THEN CUT DEAD. SHELL: WOOD TO METAL; GRIT: FOLDED; CHARACTER: A "
       "HIT AT THE CUT"),
    TX("CHIP: 8-BIT, A SQUARE AND ONE BIT OF NOISE (COLOUR: HOW HIGH). GRIT: FOLDED; CHARACTER: THE NOISE FALLING AS IT "
       "FADES"),
    TX("BRUSH: A SWISH OF BRISTLES, THE STICK SOFT. SHELL: WOOD TO METAL; GRIT: FOLDED; CHARACTER: A TAP TO A LONG SWEEP"),
    TX("RIMSHOT: THE STICK ON THE RIM AND SKIN AT ONCE, RINGING. SHELL: WOOD TO METAL; GRIT: FOLDED; CHARACTER: TOWARD A "
       "CROSS-STICK")};
const char *mach_about(const uint8_t *snd, uint32_t page)   /* 0: the page's own */
{
    if (page != 3u) return 0;
    if (snd[D_DRUM] == DR_MKICK) return KICK4[snd[D_M6] & 7u];
    if (snd[D_DRUM] == DR_MSNARE) return SNARE4[snd[D_M6] & 7u];
    return 0;
}
const spage_t *mach_pages(uint32_t drum, uint32_t *n) { *n = NMPAGE; return MPAGE[(IS_MACH(drum) ? drum - DR_MHATS : 0u) % NMACH]; }

/* the DRUM knob: the machines first, then the classics (never KIT: a lane is one drum) */
uint32_t drum_step(uint32_t drum, int32_t arg)
{
    uint8_t order[DR_N];
    uint32_t n = 0, d, pos = 0;
    int32_t p;
    for (d = 0; d < NMACH; d++) order[n++] = (uint8_t)(DR_MHATS + d);   /* (the machines only: the classics are gone) */
    for (d = 0; d < n; d++) if (order[d] == drum) pos = d;
    p = (int32_t)pos + arg;
    return order[p < 0 ? 0 : p >= (int32_t)n ? n - 1u : (uint32_t)p];
}

/* ---- the sounds: each machine's knobs in its own order, then the LAYER (kind, level, tune, decay) ---- */
typedef struct { const char *name; uint8_t drum, v[NMK], ly[4]; } mpre_t;   /* (v: the machine's knobs in MACH's order;
                                                         *  one of 8 given: its pages 3 and 4 at 0, as it was) */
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
    /* ---- with pages 3 and 4 (here at the end, so the sounds before keep their numbers; PRESETS goes machine by machine) */
    /*                              TUNE DECAY COLOUR TYPE METAL NOISE RESON ATTACK | CHICK TAIL GRIT SWEEP */
    {"BIT HAT", DR_MHATS,          {66, 16, 110, 4, 40, 0, 30, 0, 30, 0, 0, 0}, NOLY},
    {"BELL HAT", DR_MHATS,         {64, 30, 100, 5, 50, 10, 50, 0, 20, 30, 0, 20}, NOLY},
    {"PULSE HAT", DR_MHATS,        {64, 20, 95, 6, 50, 20, 40, 0, 0, 0, 0, 0}, NOLY},
    {"GLASS OPEN", DR_MHATS,       {62, 70, 100, 7, 60, 15, 50, 4, 10, 60, 0, 30}, NOLY},
    {"ZIP OPEN", DR_MHATS,         {64, 75, 95, 0, 60, 30, 40, 4, 20, 40, 0, 90}, NOLY},
    {"DIRTY HAT", DR_MHATS,        {64, 22, 100, 0, 70, 30, 40, 0, 40, 0, 80, 0}, NOLY},
    /*                              LENGTH GRAINS COLOUR SHAKES SPACING ACCENT SHELL RESON | MODEL LOOSE SWELL BEAD SPREAD */
    {"SEEDS", DR_MSHAKER,          {30, 70, 95, 1, 35, 50, 10, 50, 1, 20, 0, 30, 0}, NOLY},
    {"SLEIGH", DR_MSHAKER,         {50, 60, 90, 2, 30, 40, 0, 80, 2, 30, 0, 20, 40}, NOLY},
    {"JINGLE", DR_MSHAKER,         {40, 70, 100, 1, 30, 40, 0, 90, 2, 10, 0, 10, 70}, NOLY},
    {"SWELL SHAKE", DR_MSHAKER,    {60, 80, 90, 1, 50, 60, 10, 40, 0, 20, 90, 0, 0}, NOLY},
    {"LOOSE HAND", DR_MSHAKER,     {34, 75, 95, 3, 45, 50, 10, 40, 0, 100, 0, 0, 0}, NOLY},
    /*                              TUNE DECAY COLOUR TYPE SIZE BELL WASH SHIMMER | STICK TAIL GRIT DIP */
    {"CRASH", DR_MCYMBAL,          {64, 85, 95, 4, 55, 20, 105, 30, 40, 50, 0, 0}, NOLY},
    {"GONG", DR_MCYMBAL,           {58, 84, 70, 5, 80, 55, 90, 40, 20, 30, 0, 60}, NOLY},
    {"RIVET RIDE", DR_MCYMBAL,     {64, 85, 90, 6, 60, 50, 80, 30, 50, 30, 0, 0}, NOLY},
    {"TRASH HIT", DR_MCYMBAL,      {64, 60, 90, 7, 35, 20, 100, 40, 30, 20, 60, 10}, NOLY},
    {"STICK RIDE", DR_MCYMBAL,     {64, 90, 80, 3, 65, 60, 70, 30, 100, 30, 0, 0}, NOLY},
    /*                              TUNE DECAY SNARES SNAP TENSION RATTLE COLOUR RING | MODEL WIRE-LOW ROOM SHELL GRIT */
    {"SYNTH SNARE", DR_MSNARE,     {64, 30, 90, 80, 50, 35, 90, 20, 1, 0, 0, 0, 0}, NOLY},
    {"GATED SNARE", DR_MSNARE,     {62, 60, 100, 80, 50, 60, 80, 30, 2, 30, 60, 0, 0}, NOLY},
    {"TRASH SNARE", DR_MSNARE,     {66, 25, 90, 90, 30, 40, 90, 30, 3, 0, 0, 20, 40}, NOLY},
    {"STEEL SNARE", DR_MSNARE,     {68, 30, 70, 100, 40, 35, 100, 70, 0, 0, 0, 100, 0}, NOLY},
    {"THICK SNARE", DR_MSNARE,     {58, 45, 100, 60, 55, 70, 70, 40, 0, 100, 40, 0, 0}, NOLY},
    /*                              TUNE DECAY DROP SPEED CLICK SHAPE BOOM TIGHT | MODEL BEND ATTACK GROWL BEATER */
    {"FM KICK", DR_MKICK,          {64, 45, 70, 35, 40, 20, 10, 30, 1, 0, 0, 50, 0}, NOLY},
    {"SKIN KICK", DR_MKICK,        {60, 50, 40, 50, 60, 10, 20, 20, 2, 0, 0, 0, 70}, NOLY},
    {"FOLD KICK", DR_MKICK,        {64, 55, 75, 35, 50, 60, 10, 30, 3, 0, 0, 20, 0}, NOLY},
    {"BENT KICK", DR_MKICK,        {62, 70, 60, 40, 40, 20, 30, 10, 0, 60, 0, 0, 0}, NOLY},
    {"SOFT THUD", DR_MKICK,        {60, 50, 30, 60, 50, 0, 30, 0, 0, 0, 40, 0, 120}, NOLY},
    {"GROWL KICK", DR_MKICK,       {64, 60, 70, 35, 40, 30, 20, 20, 0, 0, 0, 90, 0}, NOLY},
    /*                              DECAY COLOUR CLAPS SPREAD TAIL RESON TUNE ROOM | MODEL LOOSE BURST PALM HANDS */
    {"APPLAUSE", DR_MCLAP,         {70, 75, 5, 60, 60, 30, 64, 50, 1, 40, 30, 0, 30}, NOLY},
    {"CLEAN CLAP", DR_MCLAP,       {40, 85, 3, 30, 60, 50, 64, 20, 2, 0, 20, 0, 0}, NOLY},
    {"PALM CLAP", DR_MCLAP,        {50, 75, 3, 40, 70, 40, 62, 30, 0, 20, 20, 90, 0}, NOLY},
    {"LOOSE CLAP", DR_MCLAP,       {55, 80, 4, 50, 70, 40, 64, 30, 0, 110, 40, 0, 30}, NOLY},
    /*                              TUNE DECAY DROP SPEED SKIN SHAPE RING CLICK | MODEL HEAD BEND GROWL MODES */
    {"ELECTRO TOM", DR_MTOM,       {64, 60, 60, 45, 0, 20, 0, 20, 1, 0, 0, 40, 0}, NOLY},
    {"SLIT DRUM", DR_MTOM,         {66, 55, 10, 50, 20, 0, 60, 30, 2, 40, 0, 0, 0}, NOLY},
    {"TUBE TOM", DR_MTOM,          {62, 60, 25, 45, 20, 10, 60, 20, 0, 0, 0, 0, 120}, NOLY},
    {"LOG DRUM", DR_MTOM,          {58, 70, 5, 50, 10, 0, 80, 20, 2, 20, 0, 0, 60}, NOLY},
    {"BENT TOM", DR_MTOM,          {64, 60, 30, 45, 25, 10, 40, 30, 0, 0, 70, 0, 0}, NOLY},
    /*                              TUNE DECAY RATIO DEPTH DROP SPEED NOISE SHAPE | MODEL CLICK COLOUR OVERTONES RATIO-2 */
    {"MARIMBA", DR_MPERC,          {64, 45, 7, 10, 0, 20, 0, 30, 1, 20, 0, 60, 11}, NOLY},
    {"WOOD BLOCK", DR_MPERC,       {72, 20, 4, 20, 5, 30, 20, 20, 1, 40, 20, 40, 8}, NOLY},
    {"CHIME", DR_MPERC,            {80, 90, 4, 30, 0, 20, 0, 90, 1, 10, 0, 80, 8}, NOLY},
    {"TICK", DR_MPERC,             {70, 25, 3, 20, 0, 20, 40, 20, 2, 30, 30, 0, 0}, NOLY},
    {"RING TICK", DR_MPERC,        {74, 60, 3, 0, 0, 20, 60, 20, 2, 15, 0, 0, 0}, NOLY},
    {"CLICK RIM", DR_MPERC,        {78, 14, 4, 40, 10, 20, 50, 20, 0, 90, 40, 20, 6}, NOLY},
    /* ---- the mutants (TYPE and MODEL: 0 ANY, then HATS' and PERC's in their order) ---- */
    /*                              WILD LOCK KEEP TUNE DECAY COLOUR TYPE METAL NOISE RESON ATTACK GRIT TAIL */
    {"MUTANT HAT", DR_MXHATS,      {40, 127, 0, 64, 20, 95, 0, 60, 30, 40, 0, 0, 0}, NOLY},
    {"DRIFT HAT", DR_MXHATS,       {25, 110, 0, 64, 22, 95, 1, 60, 30, 40, 0, 0, 0}, NOLY},
    {"CHAOS HAT", DR_MXHATS,       {110, 0, 0, 64, 24, 100, 0, 70, 30, 50, 0, 10, 0}, NOLY},
    {"FOUND HAT", DR_MXHATS,       {60, 127, 1, 64, 22, 95, 0, 60, 30, 40, 0, 0, 0}, NOLY},
    {"GLASS SPRAY", DR_MXHATS,     {70, 60, 0, 66, 40, 105, 8, 60, 15, 50, 4, 0, 30}, NOLY},
    {"CHIP RAIN", DR_MXHATS,       {60, 40, 0, 70, 14, 115, 5, 80, 0, 40, 0, 0, 0}, NOLY},
    {"TICK SWARM", DR_MXHATS,      {90, 20, 0, 72, 10, 115, 4, 85, 10, 60, 0, 0, 0}, NOLY},
    {"DUST CLOUD", DR_MXHATS,      {50, 80, 0, 62, 30, 80, 2, 20, 100, 30, 10, 0, 20}, NOLY},
    {"BENT OPEN", DR_MXHATS,       {50, 100, 0, 62, 66, 90, 0, 60, 30, 40, 4, 0, 30}, NOLY},
    {"RUST HAT", DR_MXHATS,        {45, 100, 0, 64, 20, 95, 1, 70, 30, 40, 0, 70, 0}, NOLY},
    {"RING SPRAY", DR_MXHATS,      {80, 50, 0, 64, 25, 100, 3, 70, 20, 50, 0, 0, 0}, NOLY},
    {"BELL SHIMMER", DR_MXHATS,    {55, 90, 0, 66, 45, 100, 6, 50, 10, 50, 0, 0, 40}, NOLY},
    /*                              WILD LOCK KEEP TUNE DECAY COLOUR MODEL RATIO DEPTH DROP NOISE SHAPE OVERTONES */
    {"MUTANT PERC", DR_MXPERC,     {45, 127, 0, 70, 30, 60, 0, 4, 40, 20, 20, 30, 30}, NOLY},
    {"DRIFT PERC", DR_MXPERC,      {25, 110, 0, 70, 30, 60, 1, 4, 40, 20, 20, 30, 20}, NOLY},
    {"CHAOS PERC", DR_MXPERC,      {110, 0, 0, 70, 30, 60, 0, 5, 50, 30, 20, 40, 30}, NOLY},
    {"FOUND PERC", DR_MXPERC,      {70, 127, 1, 70, 30, 60, 0, 4, 40, 20, 20, 30, 30}, NOLY},
    {"WOOD SPRAY", DR_MXPERC,      {50, 60, 0, 72, 20, 40, 2, 6, 20, 5, 20, 20, 40}, NOLY},
    {"METAL RAIN", DR_MXPERC,      {60, 50, 0, 80, 60, 70, 1, 9, 60, 0, 0, 80, 50}, NOLY},
    {"CLICK SWARM", DR_MXPERC,     {90, 20, 0, 74, 20, 60, 3, 3, 20, 0, 40, 20, 0}, NOLY},
    {"ZAP STORM", DR_MXPERC,       {80, 30, 0, 66, 35, 50, 1, 3, 90, 100, 10, 40, 10}, NOLY},
    {"BELL GARDEN", DR_MXPERC,     {50, 100, 0, 78, 75, 50, 2, 8, 30, 0, 0, 90, 70}, NOLY},
    {"KNOCK BOX", DR_MXPERC,       {40, 110, 0, 62, 18, 50, 0, 0, 50, 30, 40, 10, 20}, NOLY},
    {"GAMELAN", DR_MXPERC,         {45, 100, 0, 72, 70, 60, 2, 9, 30, 0, 0, 80, 80}, NOLY},
    {"BLIP CLOUD", DR_MXPERC,      {70, 40, 0, 72, 25, 50, 1, 3, 70, 50, 0, 30, 10}, NOLY},
    /* ---- BASS (MODEL: 0 SUB, 1 808, 2 ACID, 3 FM, 4 REESE; HOLD 0 one shot, 1 the step's length) ---- */
    /*                              MODEL COLOUR DECAY HOLD RESON ENV GLIDE DRIVE SHAPE SUB CLICK TUNE ACCENT */
    {"SUB BASS", DR_MBASS,         {0, 70, 60, 1, 0, 0, 30, 0, 10, 0, 10, 64, 20}, NOLY},
    {"808 BOOM", DR_MBASS,         {1, 90, 85, 0, 0, 40, 20, 20, 30, 0, 30, 64, 20}, NOLY},
    {"808 DIST", DR_MBASS,         {1, 100, 80, 0, 0, 50, 20, 80, 25, 0, 40, 64, 20}, NOLY},
    {"ACID LINE", DR_MBASS,        {2, 50, 40, 1, 90, 70, 40, 20, 0, 0, 0, 64, 80}, NOLY},
    {"ACID SQUARE", DR_MBASS,      {2, 45, 45, 1, 100, 80, 40, 30, 127, 0, 0, 64, 90}, NOLY},
    {"SQUELCH", DR_MBASS,          {2, 35, 30, 1, 115, 100, 50, 50, 30, 0, 0, 64, 100}, NOLY},
    {"FM BASS", DR_MBASS,          {3, 50, 50, 1, 0, 60, 30, 10, 25, 30, 20, 64, 40}, NOLY},
    {"FM GROWL", DR_MBASS,         {3, 80, 60, 1, 0, 90, 30, 60, 70, 40, 20, 64, 50}, NOLY},
    {"REESE", DR_MBASS,            {4, 60, 70, 1, 30, 20, 30, 20, 60, 40, 0, 64, 20}, NOLY},
    {"DARK REESE", DR_MBASS,       {4, 35, 80, 1, 50, 30, 40, 50, 90, 60, 0, 64, 20}, NOLY},
    {"PLUCK BASS", DR_MBASS,       {2, 50, 25, 0, 60, 80, 0, 20, 64, 30, 30, 64, 40}, NOLY},
    {"DEEP SINE", DR_MBASS,        {0, 50, 90, 1, 0, 0, 60, 0, 0, 0, 0, 52, 0}, NOLY},
    /* ---- NOISE FX (MODEL: 0 CRACKLE, 1 IMPACT, 2 ZAP; LENGTH: 1/16 .. 4 BARS, 0-6; SWEEP and CURVE: 64 the middle) ---- */
    /*                              MODEL LENGTH TUNE COLOUR DECAY DENSITY NOISE BODY SWEEP RESON DRIVE CURVE */
    {"VINYL", DR_MNOISE,           {0, 5, 64, 60, 30, 40, 40, 20, 64, 30, 0, 64}, NOLY},
    {"FIRE", DR_MNOISE,            {0, 6, 64, 90, 40, 90, 20, 40, 64, 60, 20, 64}, NOLY},
    {"DUST", DR_MNOISE,            {0, 4, 64, 40, 30, 20, 70, 10, 64, 10, 0, 64}, NOLY},
    {"RAIN CRACKLE", DR_MNOISE,    {0, 6, 64, 100, 50, 110, 50, 0, 100, 40, 0, 64}, NOLY},
    {"BOOM", DR_MNOISE,            {1, 4, 64, 80, 70, 0, 60, 110, 70, 30, 30, 50}, NOLY},
    {"DOWNLIFTER", DR_MNOISE,      {1, 5, 64, 110, 60, 0, 100, 60, 110, 50, 10, 40}, NOLY},
    {"SUB DROP", DR_MNOISE,        {1, 3, 52, 40, 80, 0, 10, 127, 60, 0, 20, 70}, NOLY},
    {"DEBRIS", DR_MNOISE,          {1, 4, 64, 90, 70, 80, 90, 70, 50, 40, 40, 64}, NOLY},
    {"LASER", DR_MNOISE,           {2, 1, 76, 80, 20, 0, 10, 110, 100, 40, 20, 40}, NOLY},
    {"PEW PEW", DR_MNOISE,         {2, 2, 80, 90, 20, 40, 0, 110, 90, 30, 0, 30}, NOLY},
    {"RISING ZAP", DR_MNOISE,      {2, 2, 60, 70, 30, 0, 20, 100, 20, 50, 10, 64}, NOLY},
    {"ZAP BURST", DR_MNOISE,       {2, 3, 84, 100, 20, 127, 30, 100, 110, 60, 30, 30}, NOLY},
    /* ---- VOX (VOWEL, TO: 0 AH, 1 EH, 2 EE, 3 OH, 4 OO; START: 0 NONE, 1 H, 2 T, 3 K, 4 SH; SIZE: 64 a person's) ---- */
    /*                              VOWEL TO MORPH START HOLD DECAY TUNE COLOUR BREATH SIZE VIBRATO GLIDE GRIT */
    {"AH CHOP", DR_MVOX,           {0, 0, 0, 0, 0, 40, 64, 70, 10, 64, 0, 20, 0}, NOLY},
    {"OOH PAD", DR_MVOX,           {4, 4, 0, 1, 1, 90, 64, 50, 30, 64, 50, 40, 0}, NOLY},
    {"HEY", DR_MVOX,               {1, 2, 40, 1, 0, 35, 64, 80, 20, 64, 0, 0, 20}, NOLY},
    {"YEAH", DR_MVOX,              {2, 0, 60, 0, 0, 50, 64, 80, 10, 64, 20, 0, 0}, NOLY},
    {"TA TA", DR_MVOX,             {0, 0, 0, 2, 0, 25, 64, 90, 5, 64, 0, 0, 0}, NOLY},
    {"KA", DR_MVOX,                {0, 3, 30, 3, 0, 30, 64, 80, 10, 64, 0, 0, 10}, NOLY},
    {"SHH", DR_MVOX,               {3, 3, 0, 4, 0, 40, 64, 60, 90, 64, 0, 0, 0}, NOLY},
    {"ROBOT", DR_MVOX,             {1, 3, 80, 0, 1, 60, 64, 100, 0, 64, 0, 0, 60}, NOLY},
    {"CHOIR OO", DR_MVOX,          {4, 0, 100, 1, 1, 100, 64, 40, 40, 70, 60, 60, 0}, NOLY},
    {"GIANT", DR_MVOX,             {3, 0, 50, 0, 1, 70, 52, 50, 20, 20, 30, 30, 50}, NOLY},
    {"CHIPMUNK", DR_MVOX,          {2, 0, 40, 2, 0, 30, 76, 90, 10, 110, 40, 10, 0}, NOLY},
    {"VOCAL FRY", DR_MVOX,         {0, 3, 50, 1, 1, 60, 64, 60, 30, 64, 10, 20, 110}, NOLY},
    /* ---- GLITCH (MODEL: 0 ANY, 1 BITS, 2 BUZZ, 3 MODEM, 4 STUTTER; SWEEP: 64 none) ---- */
    /*                              WILD LOCK KEEP MODEL TUNE DECAY COLOUR RATE CRUSH JITTER CHOP DRIVE SWEEP */
    {"GLITCH", DR_MGLITCH,         {50, 127, 0, 0, 64, 30, 90, 60, 40, 50, 0, 20, 64}, NOLY},
    {"BIT NOISE", DR_MGLITCH,      {30, 100, 0, 1, 70, 25, 100, 50, 60, 20, 0, 20, 64}, NOLY},
    {"BUZZ JUMP", DR_MGLITCH,      {40, 90, 0, 2, 60, 40, 80, 90, 30, 90, 0, 30, 64}, NOLY},
    {"MODEM", DR_MGLITCH,          {40, 80, 0, 3, 76, 60, 100, 80, 20, 40, 0, 10, 64}, NOLY},
    {"STUTTER", DR_MGLITCH,        {40, 100, 0, 4, 64, 50, 90, 100, 30, 30, 0, 20, 90}, NOLY},
    {"ERROR", DR_MGLITCH,          {90, 0, 0, 0, 64, 30, 100, 80, 80, 80, 40, 40, 64}, NOLY},
    {"DATA", DR_MGLITCH,           {60, 60, 0, 3, 84, 30, 110, 110, 10, 60, 30, 0, 64}, NOLY},
    {"FAX", DR_MGLITCH,            {30, 127, 1, 3, 70, 50, 90, 40, 20, 20, 0, 0, 80}, NOLY},
    {"CRUSHED", DR_MGLITCH,        {40, 100, 0, 1, 50, 40, 70, 30, 120, 30, 0, 60, 64}, NOLY},
    {"CHOPPED", DR_MGLITCH,        {50, 80, 0, 2, 60, 50, 80, 100, 50, 40, 110, 20, 64}, NOLY},
    {"BROKEN", DR_MGLITCH,         {110, 20, 0, 0, 64, 40, 90, 90, 90, 100, 60, 50, 64}, NOLY},
    {"BLEEPS", DR_MGLITCH,         {40, 110, 0, 4, 80, 20, 100, 60, 0, 60, 0, 0, 40}, NOLY},
    /* ---- KICK's and SNARE's new MODELs, two each, with CHARACTER (last) */
    /*                              TUNE DECAY SNARES SNAP TENSION RATTLE COLOUR RING | MODEL WIRE-LOW ROOM SHELL GRIT CHARACTER */
    {"REVERSE", DR_MSNARE,         {64, 60, 90, 70, 40, 60, 80, 30, 4, 0, 30, 0, 0, 0}, NOLY},
    {"SUCK SNARE", DR_MSNARE,      {62, 40, 100, 80, 50, 50, 85, 30, 4, 20, 20, 0, 0, 100}, NOLY},
    {"CHIP SNARE", DR_MSNARE,      {64, 30, 100, 60, 50, 50, 80, 0, 5, 0, 0, 0, 0, 40}, NOLY},
    {"NES NOISE", DR_MSNARE,       {70, 25, 110, 80, 80, 70, 40, 0, 5, 0, 0, 0, 0, 120}, NOLY},
    {"BRUSH TAP", DR_MSNARE,       {60, 30, 80, 40, 20, 60, 60, 10, 6, 30, 20, 0, 0, 10}, NOLY},
    {"BRUSH SWEEP", DR_MSNARE,     {58, 40, 90, 30, 20, 90, 55, 10, 6, 30, 40, 0, 0, 100}, NOLY},
    {"RIMSHOT", DR_MSNARE,         {66, 30, 70, 100, 40, 35, 95, 40, 7, 0, 10, 30, 0, 0}, NOLY},
    {"CROSS STICK", DR_MSNARE,     {70, 20, 40, 90, 30, 25, 90, 20, 7, 0, 10, 0, 0, 115}, NOLY},
    /*                              TUNE DECAY DROP SPEED CLICK SHAPE BOOM TIGHT | MODEL BEND ATTACK GROWL BEATER CHARACTER */
    {"SYNC KICK", DR_MKICK,        {64, 50, 60, 40, 40, 10, 10, 20, 4, 0, 0, 0, 0, 40}, NOLY},
    {"SYNC ZAP", DR_MKICK,         {66, 40, 90, 55, 30, 20, 0, 20, 4, 0, 0, 30, 0, 110}, NOLY},
    {"HARD KICK", DR_MKICK,        {64, 55, 70, 45, 60, 50, 0, 30, 5, 0, 0, 0, 0, 30}, NOLY},
    {"GABBER", DR_MKICK,           {62, 70, 90, 40, 70, 110, 0, 20, 5, 20, 0, 20, 0, 90}, NOLY},
    {"RUMBLE", DR_MKICK,           {60, 50, 50, 45, 40, 15, 0, 20, 6, 0, 0, 0, 0, 50}, NOLY},
    {"DEEP RUMBLE", DR_MKICK,      {56, 60, 45, 45, 30, 25, 20, 10, 6, 0, 0, 10, 40, 110}, NOLY},
    {"CHIP KICK", DR_MKICK,        {64, 55, 70, 50, 0, 0, 0, 20, 7, 0, 0, 0, 0, 20}, NOLY},
    {"CHIP BLIP", DR_MKICK,        {70, 45, 100, 60, 0, 127, 0, 30, 7, 0, 0, 0, 0, 110}, NOLY},
};
#define NPRE (sizeof PRE / sizeof PRE[0])
uint32_t mach_npresets(void) { return NPRE; }
uint32_t mach_preset_of(uint32_t code)
{
    uint32_t i = code >= MP_BASE ? code - MP_BASE : code >= 64u ? code - 64u + 128u : NPRE;
    return i < NPRE ? i : NPRE;
}
typedef char npre_fits[NPRE <= 192u ? 1 : -1];         /* (S_PRESET's room: 128 + 64) */
const char *mach_preset_name(uint32_t i) { return PRE[i % NPRE].name; }
uint32_t mach_preset_drum(uint32_t i) { return PRE[i % NPRE].drum; }
uint32_t mach_preset_at(uint32_t pos)                    /* (PICK) machine by machine, each one's sounds in their order */
{
    uint32_t d, j, n = 0;
    for (d = 0; d < NMACH; d++) for (j = 0; j < NPRE; j++) if (PRE[j].drum == DR_MHATS + d) { if (n == pos) return j; n++; }
    return 0;
}
uint32_t mach_preset_pos(uint32_t i)
{
    uint32_t d, j, n = 0;
    for (d = 0; d < NMACH; d++) for (j = 0; j < NPRE; j++) if (PRE[j].drum == DR_MHATS + d) { if (j == i % NPRE) return n; n++; }
    return 0;
}
const char *mach_preset_machine(uint32_t i) { return MACH[(PRE[i % NPRE].drum - DR_MHATS) % NMACH].name; }
uint32_t mach_preset_step(uint32_t i, int32_t arg)      /* PRESETS: machine by machine, each one's sounds in their order
                                                         * (those added later sit at the end of PRE, their numbers kept) */
{
    uint32_t d, j, at = 0, n = 0, pos = 0;
    uint8_t order[NPRE];
    for (d = 0; d < NMACH; d++) for (j = 0; j < NPRE; j++) if (PRE[j].drum == DR_MHATS + d) { if (j == i % NPRE) pos = n; order[n++] = (uint8_t)j; }
    at = (uint32_t)((int32_t)pos + arg < 0 ? 0 : (int32_t)pos + arg >= (int32_t)n ? (int32_t)n - 1 : (int32_t)pos + arg);
    return order[at];
}
void mach_preset(uint8_t *snd, uint32_t i)
{
    const mpre_t *p = &PRE[i % NPRE];
    const mach_t *m = &MACH[(p->drum - DR_MHATS) % NMACH];
    uint32_t k;
    snd[D_DRUM] = p->drum;
    snd[D_DECAY] = snd[D_TONE] = snd[D_SNAP] = snd[D_PUNCH] = 0; snd[D_TUNE] = 64u;   /* (the knobs it doesn't have: as */
    for (k = D_M0; k <= D_M5; k++) snd[k] = 0;          /*  new, nothing left over from the drum before: CHARACTER at 0, */
    for (k = D_M6; k <= D_M10; k++) snd[k] = 0;         /*  the sound as it was) */
    for (k = 0; k < NMK; k++) if (m->slot[k] != N_) snd[m->slot[k]] = p->v[k];
    snd[D_LKIND] = p->ly[0]; snd[D_LLEVEL] = p->ly[1]; snd[D_LTUNE] = p->ly[2]; snd[D_LDECAY] = p->ly[3];
    i %= NPRE;
    snd[S_PRESET] = (uint8_t)(i < 128u ? MP_BASE + i : 64u + (i - 128u));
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

const char *lane_label(uint32_t l, char *b)             /* the grid's: its sound's name, or its drum's (short); b: 16 */
{
    const uint8_t *q = lanes[l % NLANE].snd;
    uint32_t i = mach_preset_of(q[S_PRESET]), n;
    char t[24];
    const char *s;
    if (i < NPRE && PRE[i].drum == q[D_DRUM]) s = PRE[i].name;
    else {                                              /* (the drum's name, its CLASSIC gone: written aside, it's longer) */
        s = sound_value(E_DRUMS, D_DRUM, q[D_DRUM], t);
        if (s[0] == 'C' && s[1] == 'L' && s[2] == 'A' && s[3] == 'S' && s[4] == 'S' && s[5] == 'I' && s[6] == 'C' && s[7] == ' ') s += 8;
    }
    for (n = 0; s[n] && n < 15u; n++) b[n] = s[n];
    b[n] = 0;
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
    {"MUTANT", {"ROUND KICK", "TIGHT SNARE", "CLAP", "MUTANT PERC", "MUTANT HAT", "BENT OPEN", "SPLASH", "WOOD SPRAY",
                "LOW TOM", "MID TOM", "HIGH TOM", "CLICKY", "GHOST", "BLIP CLOUD", "CHIP RAIN", "TINY SHAKE"}, 12, 0},
};
#define NMKIT (sizeof MKIT / sizeof MKIT[0])
static const uint8_t KLEVEL[NLANE] = {112, 96, 88, 84, 82, 74, 68, 76, 94, 92, 90, 100, 66, 78, 70, 80};
static const uint8_t KPAN[NLANE] = {64, 64, 58, 56, 74, 74, 84, 46, 48, 64, 80, 64, 64, 40, 88, 82};
static const int8_t KTUNE[NLANE] = {0, 0, 0, 0, 0, 0, 0, 0, -5, 0, 6, 7, 4, 0, 0, 0};
uint32_t mach_nkits(void) { return NMKIT; }
const char *mach_kit_name(uint32_t k) { return MKIT[k % NMKIT].name; }
/* a classic drum (gone: they clipped) as the machines' nearest sound, its mix kept */
static const char *const UNCLASSIC[DR_MHATS] = {
    "ROUND KICK", "SNAPPY", "TIGHT HAT", "CLAP", "MID TOM", "ROUND KICK", "OPEN HAT", "RIM", "COWBELL", "SPLASH", "BLIP",
    "BELL", "SHAKER", "LOG DRUM", "HIGH TOM", "CLAVE", "JINGLE", "CRISP HAT", "RIDE", "SUB KICK", "GATED SNARE", "BRUSHED",
    "SOFT KICK", "RIDE BELL", "FLOOR TOM"};
uint32_t mach_unclassic(uint8_t *snd)                   /* 1: it was a classic */
{
    uint32_t d = snd[D_DRUM];
    if (d >= DR_MHATS) return 0;
    mach_preset(snd, pre_of(UNCLASSIC[d]));
    return 1u;
}

/* ---- GENERATE's SOUNDS: STYLE, each lane one of the style's for its role (kick, snare, clap, rim, closed and open
 * hat, cymbal, cowbell, three toms, kick 2, snare 2, blip, metal, shaker); ANY, any of its drum's. The role's level,
 * place and tune as a kit has them; its reverb and crush as they were ---- */
static const char *const GSND[5][NLANE] = {
    {"PUNCH KICK|HARD KICK|ROUND KICK", "TIGHT SNARE|SNAPPY|RIMSHOT", "CLAP|TIGHT CLAP|CLEAN CLAP", "RIM|CLICK RIM|CROSS STICK",
     "TIGHT HAT|CRISP HAT|PEDAL HAT", "OPEN HAT|SIZZLE|ZIP OPEN", "RIDE|CRASH|RIVET RIDE", "COWBELL|CLAVE|WOOD BLOCK",
     "LOW TOM|SYNTH TOM|ELECTRO TOM", "LOW TOM|SYNTH TOM|ELECTRO TOM", "LOW TOM|SYNTH TOM|ELECTRO TOM", "SUB KICK|SOFT THUD|RUMBLE",
     "GHOST|PICCOLO", "BLIP|ZAP|TICK", "BELL HAT|FM TICK|RING TICK", "SHAKER|TINY SHAKE|SAND"},
    {"PUNCH KICK|SKIN KICK|ROUND KICK", "SNAPPY|FAT SNARE|THICK SNARE|STEEL SNARE", "CLAP|LOOSE CLAP|PALM CLAP", "RIMSHOT|RIM|CROSS STICK",
     "CRISP HAT|DUST HAT|TIGHT HAT", "OPEN HAT|WASHY OPEN", "RIDE|CRASH|SPLASH", "COWBELL|WOOD|KNOCK",
     "LOW TOM|MID TOM|FLOOR TOM", "LOW TOM|MID TOM|FLOOR TOM", "LOW TOM|MID TOM|FLOOR TOM", "SUB KICK|ROUND KICK",
     "GHOST|RIMMY|PICCOLO", "ZAP|BLIP|TICK", "FM TICK|BELL HAT", "SHAKER|MARACA|CABASA"},
    {"SOFT KICK|SOFT THUD|ROUND KICK", "FAT SNARE|ROOM SNARE|BRUSH TAP", "BIG CLAP|LOOSE CLAP|FINGER SNAP", "RIM|CROSS STICK|KNOCK",
     "DUST HAT|SOFT HAT|DIRTY HAT", "WASHY OPEN|OPEN HAT", "DARK WASH|RIDE|STICK RIDE", "WOOD|CLAVE|MARIMBA",
     "LOW TOM|FLOOR TOM|LOG DRUM", "LOW TOM|FLOOR TOM|LOG DRUM", "LOW TOM|FLOOR TOM|LOG DRUM", "SUB KICK|DEEP RUMBLE",
     "GHOST|BRUSHED", "KNOCK|WOOD BLOCK|TICK", "BELL TINK|RIDE BELL", "GOURD|SEEDS|MARACA"},
    {"FM KICK|FOLD KICK|BENT KICK|SYNC KICK|CHIP KICK", "SYNTH SNARE|TRASH SNARE|CHIP SNARE|REVERSE", "TIGHT CLAP|FINGER SNAP",
     "CLICK RIM|RING TICK|TICK", "FM TICK|BIT HAT|CHIP HAT|PULSE HAT", "GLASS OPEN|ZIP OPEN|BENT OPEN", "TRASH HIT|CHINA|MICRO CRASH",
     "BLIP|ZAP|RING TICK", "SYNTH TOM|ELECTRO TOM|BENT TOM|TUBE TOM", "SYNTH TOM|ELECTRO TOM|BENT TOM|TUBE TOM",
     "SYNTH TOM|ELECTRO TOM|BENT TOM|TUBE TOM", "CHIP BLIP|SYNC ZAP", "NES NOISE|SUCK SNARE", "GLITCH|BIT NOISE|DATA|BLEEPS",
     "FM TICK|BELL HAT|RING TICK", "TINY SHAKE|CABASA|SEEDS"},
    {"SUB KICK|ROUND KICK|SOFT KICK", "ROOM SNARE|RIMSHOT|BRUSHED", "BIG CLAP|CLAP", "KNOCK|RIM|CROSS STICK",
     "SOFT HAT|DUST HAT|PEDAL HAT", "WASHY OPEN|OPEN HAT", "DARK WASH|RIDE|GONG", "BELL|CHIME|WOOD",
     "FLOOR TOM|LOW TOM|LOG DRUM", "FLOOR TOM|LOW TOM|LOG DRUM", "FLOOR TOM|LOW TOM|LOG DRUM", "ROUND KICK|DEEP RUMBLE|RUMBLE",
     "BRUSHED|GHOST", "ZAP|CHIME", "RIDE BELL|BELL TINK", "GOURD|SHAKER|SAND"}};
uint32_t mach_pick_n(uint32_t style, uint32_t lane)     /* (the tests: how many names a role's list has) */
{
    const char *s = GSND[style % 5u][lane % NLANE];
    uint32_t n = 1;
    while (*s) n += *s++ == '|';
    return n;
}
uint32_t mach_pick(uint32_t style, uint32_t lane, uint32_t r)   /* one of the role's, its preset (NPRE: not found) */
{
    const char *s = GSND[style % 5u][lane % NLANE];
    char b[16];
    uint32_t i, k;
    for (r %= mach_pick_n(style, lane); r; s++) if (*s == '|') r--;
    for (i = 0; s[i] && s[i] != '|' && i < 15u; i++) b[i] = s[i];
    b[i] = 0;
    for (k = 0; k < NPRE; k++) {
        for (i = 0; b[i] && PRE[k].name[i] == b[i]; i++) ;
        if (!b[i] && !PRE[k].name[i]) return k;
    }
    return NPRE;
}
void mach_gen_sound(uint32_t lane, uint32_t style, uint32_t how, uint32_t r)   /* GENERATE's SOUNDS (1 STYLE, 2 ANY): a lane's */
{
    uint32_t l = lane % NLANE, i = NPRE, n = 0, d;
    uint8_t *snd = lanes[l].snd, rev = snd[S_REVERB], cr = snd[S_CRUSH];
    int32_t t;
    d = snd[D_DRUM];
    if (how == 1u) i = mach_pick(style, l, r);
    else if (how == 2u) {
        for (i = 0; i < NPRE; i++) n += PRE[i].drum == d;
        if (n) { r %= n; for (i = 0; i < NPRE; i++) if (PRE[i].drum == d && r-- == 0u) break; }
        else i = NPRE;
    }
    if (i >= NPRE) return;
    mach_preset(snd, i);
    if (PRE[i].drum != DR_MCLAP) { t = (int32_t)snd[D_TUNE] + KTUNE[l]; snd[D_TUNE] = (uint8_t)(t < 0 ? 0 : t > 127 ? 127 : t); }
    snd[S_LEVEL] = KLEVEL[l]; snd[S_PAN] = KPAN[l];
    snd[S_REVERB] = rev; snd[S_CRUSH] = cr;
    snd[D_CHOKE] = (uint8_t)(l == 4u || l == 5u ? 1u : 0u);
}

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
