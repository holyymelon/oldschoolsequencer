/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's sounds: what each of a track's 64 sound knobs is, the pages ENV shows them on, and the factory sounds.
 *   0-15   every engine's: ENGINE, LEVEL, PAN, VELOCITY, PITCH, FINE, GLIDE, the track's DRIVE, CRUSH and LO-FI,
 *          its DELAY, REVERB and CHORUS sends, the factory sound it came from, DRIFT, TAPE
 *   16-63  the engine's own: ANALOG (two oscillators, a filter, two envelopes, two LFOs), FM (four operators),
 *          DRUMS (kick, snare, hats, clap, tom, rim, cowbell, cymbal, FM blip, metal, or a kit the note plays),
 *          SWARM and WAVETABLE (ANALOG's, other oscillators), RESONATOR (a body's modes), TEXTURE (noise in bands),
 *          CHIP (a Game Boy's channel)
 * and the drum machine's kits: each of its 8 lanes a DRUMS sound, with its own mix */
#include "oss_eng.h"

static const char *const ENGINE_NAME[E_N] = {"ANALOG", "FM", "DRUMS", "SWARM", "RESONATOR", "TEXTURE", "WAVETABLE", "CHIP",
                                             "WEST COAST", "PHASE", "ORGAN"};   /* (PHASE: PHASE DISTORTION, on the knob) */
const char *engine_name(uint32_t e) { return e % E_N == E_PHASE ? "PHASE DISTORTION" : ENGINE_NAME[e % E_N]; }
static const char *const CWAVE_NAME[CW_N] = {"PULSE 12", "PULSE 25", "SQUARE", "TRIANGLE", "SAW", "ORGAN", "NOISE", "METAL"};
static const char *const CARP_NAME[7] = {"OFF", "THE CHORD", "OCTAVE", "FIFTH", "MAJOR", "MINOR", "SUSPENDED"};
static const char *const CHZ_NAME[8] = {"60 HZ", "50 HZ", "30 HZ", "25 HZ", "20 HZ", "15 HZ", "12 HZ", "10 HZ"};
static const char *const VOICES_NAME[4] = {"3", "5", "7", "CHORD"};   /* (CHORD: a chord's notes on one voice) */
static const char *const MODEL_NAME[RM_N] = {"STRING", "BAR", "BELL", "BOWL", "GLASS", "MEMBRANE", "TUBE", "CHORD"};
static const char *const EXCITER_NAME[RX_N] = {"MALLET", "PLUCK", "BOW", "BREATH"};
static const char *const COLOR_NAME[TC_N] = {"WHITE", "PINK", "RUMBLE", "DUST"};
static const char *const CHORD_NAME[TB_N] = {"ONE", "OCTAVES", "FIFTHS", "MAJOR", "MINOR", "SUS", "CLUSTER", "OPEN"};
static const char *const TABLE_NAME[NWT] = {"CLASSIC", "GLASS", "VOICE", "ORGAN", "PULSE", "DIGITAL", "SPECTRAL", "FOLD",
                                            "SYNC", "PWM", "BELL", "METAL", "NES", "GAME BOY"};
static const char *const WAVE_NAME[4] = {"SAW", "SQUARE", "TRIANGLE", "SINE"};
static const char *const FTYPE_NAME[FT_N] = {"LOW 12", "LOW 24", "HIGH", "BAND", "LADDER", "COMB", "NOTCH"};
static const char *const PWAVE_NAME[PW_N] = {"SAW", "SQUARE", "PULSE", "DOUBLE SINE", "SAW PULSE", "RESONANT 1",
                                             "RESONANT 2", "RESONANT 3"};   /* (a value: 11 characters at most) */
static const char *const WMODE_NAME[WM_N] = {"PING", "HELD"};
static const char *const PERC_NAME[OP_N] = {"OFF", "SECOND", "THIRD"};
static const char *const SCAN_NAME[OV_N] = {"OFF", "VIBRATO 1", "VIBRATO 2", "VIBRATO 3", "CHORUS 1", "CHORUS 2", "CHORUS 3"};
static const char *const SPEED_NAME[OS_N] = {"OFF", "SLOW", "FAST"};
static const char *const LFOW_NAME[4] = {"TRIANGLE", "SQUARE", "SAW", "RANDOM"};
static const char *const ALGO_NAME[8] = {"1 STACK", "2 PAIR", "3 FORK", "4 TWO", "5 SPREAD", "6 ONE", "7 THREE", "8 ORGAN"};
static const char *const RATIO_NAME[18] = {"0.5", "1", "1.41", "2", "2.76", "3", "3.5", "4", "5", "6", "7", "8", "9", "10",
                                           "11", "12", "14", "16"};
const float FM_RATIO[18] = {0.5f, 1.0f, 1.41421f, 2.0f, 2.76f, 3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f,
                            11.0f, 12.0f, 14.0f, 16.0f};
#ifdef RECESS                                           /* (RECESS: the drum machines first on the knob; these after, CLASSIC) */
static const char *const DRUM_NAME[DR_N] = {"CLASSIC KICK", "CLASSIC SNARE", "CLASSIC CLOSED HAT", "CLASSIC CLAP", "CLASSIC TOM",
                                            "KIT", "CLASSIC OPEN HAT", "CLASSIC RIM", "CLASSIC COWBELL", "CLASSIC CYMBAL",
                                            "CLASSIC FM BLIP", "CLASSIC METAL", "CLASSIC SHAKER", "CLASSIC CONGA", "CLASSIC BONGO",
                                            "CLASSIC CLAVE", "CLASSIC TAMBOURINE", "CLASSIC 909 HAT", "CLASSIC 909 RIDE",
                                            "CLASSIC 808 BOOM", "CLASSIC 80S SNARE", "CLASSIC BRUSH", "CLASSIC FELT KICK",
                                            "CLASSIC RIDE BELL", "CLASSIC SKIN TOM",
                                            "HATS", "SHAKER", "CYMBALS", "SNARE", "KICK", "CLAP", "TOM", "PERC",
                                            "MUTANT HATS", "MUTANT PERC", "BASS", "NOISE FX", "VOX", "GLITCH"};
static const char *const LAYER_NAME[LK_N] = {"NONE", "BODY", "NOISE", "CLICK", "METAL"};
#else
static const char *const DRUM_NAME[DR_N] = {"KICK", "SNARE", "CLOSED HAT", "CLAP", "TOM", "KIT", "OPEN HAT", "RIM", "COWBELL",
                                            "CYMBAL", "FM BLIP", "METAL", "SHAKER", "CONGA", "BONGO", "CLAVE", "TAMBOURINE", "909 HAT",
                                            "909 RIDE", "808 BOOM", "80S SNARE", "BRUSH", "FELT KICK", "RIDE BELL", "SKIN TOM"};
static const char *const KIT_KNOB[KT_N] = {"PLAIN", "808", "909", "606", "ELECTRO", "ACOUSTIC", "DUSTY", "DEEP", "MINIMAL",
                                           "INDUSTRIAL", "GLITCH", "TRIBAL"};
#endif
#ifdef RECESS
static const char *const LFILT_NAME[3] = {"LOW", "HIGH", "BAND"};
static const char *const CHOKE_NAME[5] = {"NONE", "A", "B", "C", "D"};
#endif

#define P(n, f) {n, f, 127, 0}
#define L(n, list, cnt) {n, SF_LIST, (cnt) - 1, list}
static const sp_t SP_COMMON[16] = {
    L("ENGINE", ENGINE_NAME, E_N), P("LEVEL", SF_NUM), P("PAN", SF_PAN), P("VELOCITY", SF_PCT),
    P("PITCH", SF_SEMI), P("FINE", SF_CENTS), P("GLIDE", SF_NUM), P("DRIVE", SF_PCT),
    P("CRUSH", SF_PCT), P("LO-FI", SF_PCT), P("DELAY", SF_PCT), P("REVERB", SF_PCT),
    P("CHORUS", SF_PCT), {"PRESET", SF_NUM, 127, 0}, P("DRIFT", SF_PCT), P("TAPE", SF_PCT),
};
#define T(n) {n, SF_TIME, 127, 0}
static const sp_t SP_ANALOG[48] = {
    L("WAVE", WAVE_NAME, 4), P("SHAPE", SF_PCT), P("SUB", SF_PCT), P("NOISE", SF_PCT),
    L("WAVE", WAVE_NAME, 4), P("SHAPE", SF_PCT), P("TUNE", SF_SEMI), P("DETUNE", SF_CENTS),
    P("MIX", SF_PCT), {"SYNC", SF_ONOFF, 1, 0}, L("TYPE", FTYPE_NAME, FT_N), P("DRIVE", SF_PCT),
    P("CUTOFF", SF_NUM), P("RESONANCE", SF_NUM), P("AMOUNT", SF_BI), P("KEYBOARD", SF_PCT),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    P("RATE", SF_NUM), L("WAVE", LFOW_NAME, 4), P("PITCH", SF_PCT), P("CUTOFF", SF_PCT),
    P("RATE", SF_NUM), P("AMP", SF_PCT), P("SHAPE", SF_PCT), P("MIX", SF_PCT),
    P("RING", SF_PCT), P("FM", SF_PCT), P("FM ENV", SF_PCT),
};
static const sp_t SP_SWARM[48] = {
    L("WAVE", WAVE_NAME, 4), P("SHAPE", SF_PCT), P("SUB", SF_PCT), P("NOISE", SF_PCT),
    L("VOICES", VOICES_NAME, 4), P("DETUNE", SF_PCT), P("WIDTH", SF_PCT), P("MOTION", SF_PCT),
    {0, 0, 0, 0}, {0, 0, 0, 0}, L("TYPE", FTYPE_NAME, FT_N), P("DRIVE", SF_PCT),
    P("CUTOFF", SF_NUM), P("RESONANCE", SF_NUM), P("AMOUNT", SF_BI), P("KEYBOARD", SF_PCT),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    P("RATE", SF_NUM), L("WAVE", LFOW_NAME, 4), P("PITCH", SF_PCT), P("CUTOFF", SF_PCT),
    P("RATE", SF_NUM), P("AMP", SF_PCT), P("SHAPE", SF_PCT), P("SPREAD", SF_PCT),
};
static const sp_t SP_WAVE[48] = {
    L("TABLE", TABLE_NAME, NWT), P("POSITION", SF_PCT), P("SUB", SF_PCT), P("NOISE", SF_PCT),
    {0, 0, 0, 0}, P("OFFSET", SF_BI), P("TUNE", SF_SEMI), P("DETUNE", SF_CENTS),
    P("MIX", SF_PCT), {0, 0, 0, 0}, L("TYPE", FTYPE_NAME, FT_N), P("DRIVE", SF_PCT),
    P("CUTOFF", SF_NUM), P("RESONANCE", SF_NUM), P("AMOUNT", SF_BI), P("KEYBOARD", SF_PCT),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    P("RATE", SF_NUM), L("WAVE", LFOW_NAME, 4), P("PITCH", SF_PCT), P("CUTOFF", SF_PCT),
    P("RATE", SF_NUM), P("AMP", SF_PCT), P("SCAN", SF_PCT), P("MIX", SF_PCT),
    P("RING", SF_PCT), P("FM", SF_PCT), P("FM ENV", SF_PCT),
};
static const sp_t SP_PHASE[48] = {
    L("WAVE", PWAVE_NAME, PW_N), P("AMOUNT", SF_PCT), P("SUB", SF_PCT), P("NOISE", SF_PCT),
    L("WAVE", PWAVE_NAME, PW_N), P("AMOUNT", SF_PCT), P("TUNE", SF_SEMI), P("DETUNE", SF_CENTS),
    P("MIX", SF_PCT), P("SWEEP", SF_PCT), L("TYPE", FTYPE_NAME, FT_N), P("DRIVE", SF_PCT),
    P("CUTOFF", SF_NUM), P("RESONANCE", SF_NUM), P("AMOUNT", SF_BI), P("KEYBOARD", SF_PCT),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    P("RATE", SF_NUM), L("WAVE", LFOW_NAME, 4), P("PITCH", SF_PCT), P("CUTOFF", SF_PCT),
    P("RATE", SF_NUM), P("AMP", SF_PCT), P("AMOUNT", SF_PCT), P("MIX", SF_PCT),
    P("RING", SF_PCT), P("FM", SF_PCT), P("FM ENV", SF_PCT),
};
static const sp_t SP_WEST[48] = {
    L("WAVE", WAVE_NAME, 4), L("RATIO", RATIO_NAME, 18), P("FINE", SF_CENTS), P("FM", SF_PCT),
    P("FOLD", SF_PCT), P("SYMMETRY", SF_BI), P("FOLD ENV", SF_PCT), P("FM ENV", SF_PCT),
    L("GATE", WMODE_NAME, WM_N), P("DECAY", SF_NUM), P("LOW PASS", SF_PCT), {0, 0, 0, 0},
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    P("RATE", SF_NUM), L("WAVE", LFOW_NAME, 4), P("PITCH", SF_PCT), P("FOLD", SF_PCT),
};
#define BAR(n) {n, SF_NUM, 8, 0}
static const sp_t SP_ORGAN[48] = {
    BAR("16'"), BAR("5 1/3'"), BAR("8'"), BAR("4'"), BAR("2 2/3'"), BAR("2'"), BAR("1 3/5'"), BAR("1 1/3'"),
    BAR("1'"), L("HARMONIC", PERC_NAME, OP_N), P("DECAY", SF_NUM), P("LEVEL", SF_PCT),
    P("CLICK", SF_PCT), L("VIBRATO", SCAN_NAME, OV_N), P("OVERDRIVE", SF_PCT), P("TONE", SF_PCT),
    L("SPEED", SPEED_NAME, OS_N), P("INERTIA", SF_PCT), P("DEPTH", SF_PCT), P("WIDTH", SF_PCT),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
};
static const sp_t SP_RESON[48] = {
    L("MODEL", MODEL_NAME, RM_N), L("EXCITER", EXCITER_NAME, RX_N), P("DECAY", SF_NUM), P("BRIGHT", SF_PCT),
    P("DAMPING", SF_PCT), P("HARDNESS", SF_PCT), P("POSITION", SF_PCT), P("NOISE", SF_PCT),
    P("STRETCH", SF_BI), P("WIDTH", SF_PCT), {0, 0, 0, 0}, {0, 0, 0, 0},
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    P("RATE", SF_NUM), L("WAVE", LFOW_NAME, 4), P("VIBRATO", SF_PCT), P("BRIGHT", SF_PCT),
};
static const sp_t SP_TEXTURE[48] = {
    L("COLOR", COLOR_NAME, TC_N), P("DENSITY", SF_PCT), P("TONE", SF_PCT), P("AIR", SF_PCT),
    L("CHORD", CHORD_NAME, TB_N), P("RESONANCE", SF_PCT), P("WIDTH", SF_PCT), P("MOTION", SF_PCT),
    P("WANDER", SF_PCT), P("GUSTS", SF_PCT), {0, 0, 0, 0}, {0, 0, 0, 0},
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    P("RATE", SF_NUM), L("WAVE", LFOW_NAME, 4), P("PITCH", SF_PCT), P("TONE", SF_PCT),
};
static const sp_t SP_FM[48] = {
    L("ALGORITHM", ALGO_NAME, 8), P("FEEDBACK", SF_PCT), P("BRIGHT", SF_PCT), P("TOUCH", SF_PCT),
    L("RATIO", RATIO_NAME, 18), P("FINE", SF_CENTS), P("LEVEL", SF_NUM), P("DECAY", SF_NUM),
    L("RATIO", RATIO_NAME, 18), P("FINE", SF_CENTS), P("LEVEL", SF_NUM), P("DECAY", SF_NUM),
    L("RATIO", RATIO_NAME, 18), P("FINE", SF_CENTS), P("LEVEL", SF_NUM), P("DECAY", SF_NUM),
    L("RATIO", RATIO_NAME, 18), P("FINE", SF_CENTS), P("LEVEL", SF_NUM), P("DECAY", SF_NUM),
    T("ATTACK"), T("DECAY"), P("SUSTAIN", SF_NUM), T("RELEASE"),
    P("RATE", SF_NUM), P("VIBRATO", SF_PCT), P("SWEEP", SF_PCT), T("BLOOM"),
};
static const sp_t SP_CHIP[48] = {
    L("WAVE", CWAVE_NAME, CW_N), L("ARP", CARP_NAME, 7), L("SPEED", CHZ_NAME, 8), P("SWEEP", SF_BI),
    P("VIBRATO", SF_PCT), P("FADE", SF_BI), T("RELEASE"),
};
static const sp_t SP_DRUMS[48] = {
    L("DRUM", DRUM_NAME, DR_N), P("TUNE", SF_SEMI), P("DECAY", SF_NUM), P("TONE", SF_PCT),
    P("SNAP", SF_PCT), P("PUNCH", SF_PCT),
#ifdef RECESS
    L("FILTER", LFILT_NAME, 3), P("CUTOFF", SF_NUM), P("RESONANCE", SF_PCT), L("CHOKE", CHOKE_NAME, 5),
    P("PUMP", SF_PCT), {"MACROS", SF_ONOFF, 1, 0},
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},   /* (the machines' own: rcs_mach.c) */
    L("LAYER", LAYER_NAME, LK_N), P("LEVEL", SF_PCT), P("TUNE", SF_NUM), P("DECAY", SF_NUM),
#else
    L("KIT", KIT_KNOB, KT_N),
#endif
};

/* DICE: each engine's knobs (16-63), where a roll may put them: {lo, hi}; {255, 0} never; {254, 0} an interval */
static const uint8_t DICE_LIM[E_N][48][2] = {
    {   /* ANALOG */
        {0, 3}, {0, 100}, {0, 80}, {0, 25}, {0, 3}, {0, 100}, {254, 0}, {54, 74},
        {0, 100}, {0, 1}, {0, 1}, {0, 60}, {50, 115}, {0, 95}, {40, 110}, {30, 100},
        {0, 80}, {20, 100}, {0, 127}, {20, 100}, {0, 95}, {30, 100}, {40, 127}, {20, 110},
        {10, 90}, {0, 3}, {0, 12}, {0, 60}, {10, 90}, {0, 30}, {0, 80}, {0, 60},
        {0, 70}, {0, 60}, {0, 70}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* FM */
        {0, 7}, {0, 80}, {30, 100}, {30, 100}, {0, 17}, {54, 74}, {40, 127}, {30, 127},
        {0, 17}, {54, 74}, {40, 127}, {30, 127}, {0, 17}, {54, 74}, {40, 127}, {30, 127},
        {0, 17}, {54, 74}, {40, 127}, {30, 127}, {0, 80}, {30, 110}, {0, 127}, {20, 110},
        {10, 90}, {0, 15}, {0, 60}, {0, 90}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* DRUMS */
#ifdef RECESS
        {0, 11}, {40, 90}, {20, 110}, {20, 110}, {0, 127}, {0, 127}, {255, 0}, {255, 0},
#else
        {0, DR_N - 1}, {40, 90}, {20, 110}, {20, 110}, {0, 127}, {0, 127}, {0, KT_N - 1}, {255, 0},
#endif
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* SWARM */
        {0, 3}, {0, 80}, {0, 70}, {0, 20}, {0, 2}, {20, 95}, {40, 127}, {0, 100},
        {255, 0}, {255, 0}, {0, 1}, {0, 60}, {50, 115}, {0, 95}, {40, 110}, {30, 100},
        {0, 80}, {20, 100}, {0, 127}, {20, 100}, {0, 95}, {30, 100}, {40, 127}, {20, 110},
        {10, 90}, {0, 3}, {0, 12}, {0, 60}, {10, 90}, {0, 30}, {0, 80}, {0, 60},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* RESON */
        {0, 7}, {0, 3}, {50, 120}, {10, 110}, {0, 100}, {10, 120}, {0, 127}, {0, 50},
        {44, 84}, {0, 127}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {0, 100}, {30, 110}, {40, 127}, {40, 120},
        {10, 80}, {0, 3}, {0, 15}, {0, 60}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* TEXTURE */
        {0, 3}, {0, 110}, {30, 127}, {0, 80}, {0, 7}, {40, 125}, {30, 127}, {0, 100},
        {0, 100}, {0, 127}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {0, 110}, {30, 110}, {40, 127}, {40, 120},
        {10, 80}, {0, 3}, {0, 30}, {0, 60}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* WAVE */
        {0, 7}, {0, 127}, {0, 60}, {0, 20}, {255, 0}, {30, 98}, {254, 0}, {54, 74},
        {0, 100}, {255, 0}, {0, 1}, {0, 60}, {50, 115}, {0, 95}, {40, 110}, {30, 100},
        {0, 80}, {20, 100}, {0, 127}, {20, 100}, {0, 95}, {30, 100}, {40, 127}, {20, 110},
        {10, 90}, {0, 3}, {0, 12}, {0, 60}, {10, 90}, {0, 30}, {0, 100}, {0, 60},
        {0, 70}, {0, 60}, {0, 70}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* CHIP */
        {0, 5}, {0, 6}, {0, 7}, {50, 78}, {0, 70}, {20, 100}, {0, 90}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* WEST COAST */
        {0, 3}, {0, 13}, {54, 74}, {0, 90}, {0, 100}, {34, 94}, {0, 100}, {0, 90},
        {0, 1}, {20, 110}, {40, 127}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {0, 60}, {20, 100}, {0, 127}, {20, 100},
        {10, 90}, {0, 3}, {0, 12}, {0, 60}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* PHASE DISTORTION */
        {0, 7}, {0, 127}, {0, 80}, {0, 25}, {0, 7}, {0, 127}, {254, 0}, {54, 74},
        {0, 100}, {0, 100}, {0, 1}, {0, 60}, {50, 115}, {0, 95}, {40, 110}, {30, 100},
        {0, 80}, {20, 100}, {0, 127}, {20, 100}, {0, 95}, {30, 100}, {40, 127}, {20, 110},
        {10, 90}, {0, 3}, {0, 12}, {0, 60}, {10, 90}, {0, 30}, {0, 80}, {0, 60},
        {0, 70}, {0, 60}, {0, 70}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
    {   /* ORGAN */
        {0, 8}, {0, 8}, {0, 8}, {0, 8}, {0, 8}, {0, 8}, {0, 8}, {0, 8},
        {0, 8}, {0, 2}, {10, 100}, {30, 110}, {0, 80}, {0, 6}, {0, 70}, {60, 127},
        {0, 2}, {20, 100}, {50, 127}, {40, 127}, {0, 20}, {20, 100}, {80, 127}, {0, 60},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
        {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0}, {255, 0},
    },
};
/* the common knobs: {255, 0} stay (ENGINE, LEVEL, PAN, PITCH, FINE, PRESET) */
static const uint8_t DICE_COM[16][2] = {{255, 0}, {255, 0}, {255, 0}, {30, 110}, {255, 0}, {255, 0}, {0, 40}, {0, 50},
                                        {0, 30}, {0, 30}, {0, 80}, {0, 100}, {0, 80}, {255, 0}, {0, 80}, {0, 90}};
static const int8_t DICE_IV[8] = {0, 0, 12, -12, 7, -5, 5, 19};   /* (an interval: mostly unison, octaves, fifths) */
uint32_t sound_dice(uint8_t *snd, const uint8_t *knobs, uint32_t n, uint32_t keep, uint32_t (*rnd)(void))
{
    uint32_t e = snd[S_ENGINE] < E_N ? snd[S_ENGINE] : E_ANALOG, k, done = 0;
    for (k = 0; k < n; k++) {
        uint32_t i = knobs[k], lo, hi, r;
        if (i >= NS || i == S_MORPH) continue;
        lo = i < 16u ? DICE_COM[i][0] : DICE_LIM[e][i - 16u][0];
        hi = i < 16u ? DICE_COM[i][1] : DICE_LIM[e][i - 16u][1];
        if (lo == 255u || (keep && rnd() % 100u < keep)) continue;
#ifndef RECESS
        if (e == E_DRUMS && i == D_DRUM && snd[i] == DR_KIT) continue;   /* (a kit stays one: its KIT rolls) */
#endif
        r = rnd();
        if (lo == 254u) snd[i] = (uint8_t)(64 + DICE_IV[r % 8u]);
        else if (sound_param(e, i)->fmt == SF_TIME || i == S_CRUSH || i == S_LOFI || i == S_DRIFT || i == S_TAPE
                 || ((e == E_ANALOG || e == E_WAVE || e == E_PHASE) && i >= A_RING && i <= A_FMENV)) {
            uint32_t a = r % 1000u, b = (r >> 10) % 1000u;    /* (times and the rough ones: more often low) */
            snd[i] = (uint8_t)(lo + (hi - lo) * (a < b ? a : b) / 999u);
        } else snd[i] = (uint8_t)(lo + r % (hi - lo + 1u));
        if (e == E_DRUMS && i == D_DRUM && snd[i] == DR_KIT) snd[i] = DR_TOM;   /* (a track's drum: one drum) */
        done++;
    }
    return done;
}

/* GENERATE (OLDSCHOOL): a patch nudged, so a sound picked again is never quite the same: each of the engine's knobs DICE
 * may move (never the pitch, a list's choice, the level or the sends) up to amt either way, inside DICE's limits (or
 * where the patch already was, past them) */
void sound_nudge(uint8_t *snd, uint32_t amt, uint32_t (*rnd)(void))
{
    uint32_t e = snd[S_ENGINE] < E_N ? snd[S_ENGINE] : E_ANALOG, i;
    for (i = 16u; i < NS; i++) {
        int32_t lo = DICE_LIM[e][i - 16u][0], hi = DICE_LIM[e][i - 16u][1], v = snd[i];
        if (lo >= 254 || i == S_MORPH || sound_is_list(e, i)) continue;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
        v += (int32_t)(rnd() % (2u * amt + 1u)) - (int32_t)amt;
        snd[i] = (uint8_t)(v < lo ? lo : v > hi ? hi : v);
    }
}

static const sp_t SP_MORPH = {"MORPH", SF_PCT, 127, 0};
static uint32_t list_mask[E_N][2];                      /* (each engine's list knobs: switched, not blended) */
void sound_init(void)
{
    uint32_t e, i;
    for (e = 0; e < E_N; e++) {
        list_mask[e][0] = list_mask[e][1] = 0;
        for (i = 0; i < NS; i++) {
            uint32_t f = sound_param(e, i)->fmt;
            if (f == SF_LIST || f == SF_ONOFF) list_mask[e][i >> 5] |= 1u << (i & 31u);
        }
    }
}
uint32_t sound_is_list(uint32_t engine, uint32_t i) { return (list_mask[engine % E_N][(i >> 5) & 1u] >> (i & 31u)) & 1u; }

const sp_t *sound_param(uint32_t engine, uint32_t i)
{
    static const sp_t NONE = {"", SF_NUM, 127, 0};
    const sp_t *p;
    if (i < 16u) return &SP_COMMON[i];
    if (i == S_MORPH) return &SP_MORPH;
    if (i == S_GRAINS) return &NONE;                 /* (GRAINS' send, gone: its byte kept) */
    if (i >= NS) return &NONE;
    switch (engine) {
    case E_FM: p = &SP_FM[i - 16u]; break;
    case E_DRUMS:
#ifdef RECESS
        if ((p = mach_param(drum_ctx_now(), i)) != 0) return p;   /* (a machine lane on screen: its own knobs) */
#endif
        p = &SP_DRUMS[i - 16u]; break;
    case E_SWARM: p = &SP_SWARM[i - 16u]; break;
    case E_RESON: p = &SP_RESON[i - 16u]; break;
    case E_TEXTURE: p = &SP_TEXTURE[i - 16u]; break;
    case E_WAVE: p = &SP_WAVE[i - 16u]; break;
    case E_CHIP: p = &SP_CHIP[i - 16u]; break;
    case E_WEST: p = &SP_WEST[i - 16u]; break;
    case E_PHASE: p = &SP_PHASE[i - 16u]; break;
    case E_ORGAN: p = &SP_ORGAN[i - 16u]; break;
    default: p = &SP_ANALOG[i - 16u]; break;
    }
    return p->name ? p : &NONE;
}

#define N_ 255u
static const spage_t PG_ANALOG[] = {
    {"SOUND", TX("AN ANALOG VOICE: TWO OSCILLATORS, A SUB AND NOISE, A FILTER, TWO ENVELOPES, TWO LFOS. "
              "PRESETS: A FACTORY SOUND"), {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"OSC 1", TX("SHAPE: A SQUARE'S WIDTH, THE OTHERS FOLDED. SUB: A SQUARE AN OCTAVE DOWN"),
     {A_WAVE1, A_SHAPE1, A_SUB, A_NOISE}, PIC_WAVE1},
    {"OSC 2", TX("TUNE AND DETUNE AGAINST OSC 1"), {A_WAVE2, A_SHAPE2, A_TUNE2, A_DETUNE2}, PIC_WAVE2},
    {"MIX", TX("MIX: OSC 1 TO OSC 2. SYNC: OSC 2 STARTS AGAIN WITH OSC 1. PITCH AND GLIDE: THE VOICE'S"),
     {A_MIX, A_SYNC, S_TUNE, S_GLIDE}, PIC_MIX},
    {"RING + FM", TX("RING: OSC 1 TIMES OSC 2, IN PLACE OF THE MIX. FM: OSC 2 MOVES OSC 1'S PITCH (BELLS, GROWLS). FM ENV: THE "
                     "FILTER'S ENVELOPE OPENS IT"), {A_RING, A_FM, A_FMENV, N_}, PIC_CROSS},
    {"FILTER", TX("LOW 12 OR 24 DB, HIGH, BAND, LADDER (A ROUND 24), COMB (RINGING AT THE CUTOFF'S PITCH), NOTCH. AMOUNT: "
                  "HOW FAR ITS ENVELOPE MOVES IT"), {A_FTYPE, A_CUTOFF, A_RES, A_FENV}, PIC_FILTER},
    {"FILTER ENV", TX("THE FILTER'S OWN ENVELOPE"), {A_FA, A_FD, A_FS, A_FR}, PIC_FENV},
    {"AMP ENV", TX("THE LOUDNESS'S ENVELOPE"), {A_AA, A_AD, A_AS, A_AR}, PIC_AENV},
    {"LFO 1", TX("TO THE PITCH (VIBRATO) AND THE CUTOFF"), {A_L1RATE, A_L1WAVE, A_L1PITCH, A_L1CUT}, PIC_LFO1},
    {"LFO 2", TX("A TRIANGLE TO THE LOUDNESS, THE SHAPES AND THE MIX"), {A_L2RATE, A_L2AMP, A_L2SHAPE, A_L2MIX}, PIC_LFO2},
    {"MORE", TX("KEYBOARD: THE CUTOFF FOLLOWS THE NOTE. DRIVE: INTO THE FILTER. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"),
     {A_KEY, A_FDRIVE, S_FINE, S_DRIFT}, PIC_PLAY},
    {"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};
static const spage_t PG_FM[] = {
    {"SOUND", TX("FOUR SINE OPERATORS, EACH CHANGING ANOTHER'S PITCH: BELLS, KEYS, BASSES, METAL. PRESETS: A FACTORY SOUND"),
     {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"ALGORITHM", TX("WHICH OPERATOR CHANGES WHICH. FEEDBACK: OPERATOR 4 ON ITSELF. BRIGHT, TOUCH: HOW HARD THEY DO, "
                  "TOUCH WITH THE VELOCITY"), {F_ALGO, F_FEEDBACK, F_BRIGHT, F_TOUCH}, PIC_ALGO},
    {"OP 1", TX("RATIO: ITS PITCH AGAINST THE NOTE. DECAY: HOW FAST IT FADES (ALL THE WAY: IT HOLDS)"),
     {F_OP + 0, F_OP + 1, F_OP + 2, F_OP + 3}, PIC_OP},
    {"OP 2", TX("RATIO: ITS PITCH AGAINST THE NOTE. DECAY: HOW FAST IT FADES (ALL THE WAY: IT HOLDS)"),
     {F_OP + 4, F_OP + 5, F_OP + 6, F_OP + 7}, PIC_OP},
    {"OP 3", TX("RATIO: ITS PITCH AGAINST THE NOTE. DECAY: HOW FAST IT FADES (ALL THE WAY: IT HOLDS)"),
     {F_OP + 8, F_OP + 9, F_OP + 10, F_OP + 11}, PIC_OP},
    {"OP 4", TX("RATIO: ITS PITCH AGAINST THE NOTE. DECAY: HOW FAST IT FADES (ALL THE WAY: IT HOLDS)"),
     {F_OP + 12, F_OP + 13, F_OP + 14, F_OP + 15}, PIC_OP},
    {"AMP ENV", TX("THE LOUDNESS'S ENVELOPE"), {F_AA, F_AD, F_AS, F_AR}, PIC_AENV},
    {"LFO", TX("VIBRATO, AND SWEEP: THE BRIGHTNESS MOVING. BLOOM: THE BRIGHTNESS COMES IN SLOWLY"),
     {F_LRATE, F_VIB, F_SWEEP, F_BLOOM}, PIC_LFO1},
    {"PLAY", TX("THE VOICE'S PITCH AND GLIDE. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"), {S_TUNE, S_FINE, S_GLIDE, S_DRIFT}, PIC_PLAY},
    {"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};
static const spage_t PG_DRUMS[] = {
    {"SOUND", TX("SYNTHESIZED DRUMS: ONE DRUM, THE NOTE TUNING IT, OR KIT: THE NOTE PICKS THE DRUM (C KICK, D SNARE, "
              "D# CLAP, F# HAT, A# OPEN HAT, F G A TOMS OR PERCUSSION)"), {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"DRUM", TX("TONE: DARKER OR BRIGHTER. DECAY: HOW LONG IT RINGS"), {D_DRUM, D_TUNE, D_DECAY, D_TONE}, PIC_DRUM},
#ifdef RECESS
    {"HIT", TX("SNAP: THE CLICK OR THE NOISE. PUNCH: THE PITCH DROPPING AT THE START"), {D_SNAP, D_PUNCH, S_TUNE, N_}, PIC_HIT},
#else
    {"HIT", TX("SNAP: THE CLICK OR THE NOISE. PUNCH: THE PITCH DROPPING AT THE START. KIT: WHOSE DRUMS; THE "
               "KNOBS MOVE ALL OF THEM"), {D_SNAP, D_PUNCH, S_TUNE, D_KIT}, PIC_HIT},
#endif
    {"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};

static const spage_t PG_SWARM[] = {
    {"SOUND", TX("ONE OSCILLATOR MANY TIMES, DETUNED, SPREAD LEFT AND RIGHT: THE WIDE PAD. PRESETS: A FACTORY SOUND"),
     {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"OSC", TX("SHAPE: A SQUARE'S WIDTH, THE OTHERS FOLDED. SUB: A SQUARE AN OCTAVE DOWN"), {A_WAVE1, A_SHAPE1, A_SUB, A_NOISE}, PIC_WAVE1},
    {"SWARM", TX("VOICES: HOW MANY, OR CHORD: A CHORD ON ONE. DETUNE: HOW FAR APART. WIDTH: LEFT AND RIGHT. MOTION: BREATHING"),
     {W_VOICES, W_DETUNE, W_WIDTH, W_MOTION}, PIC_SWARM},
    {"FILTER", TX("LOW 12 OR 24 DB, HIGH, BAND, LADDER (A ROUND 24), COMB (RINGING AT THE CUTOFF'S PITCH), NOTCH. AMOUNT: "
                  "HOW FAR ITS ENVELOPE MOVES IT"), {A_FTYPE, A_CUTOFF, A_RES, A_FENV}, PIC_FILTER},
    {"FILTER ENV", TX("THE FILTER'S OWN ENVELOPE"), {A_FA, A_FD, A_FS, A_FR}, PIC_FENV},
    {"AMP ENV", TX("THE LOUDNESS'S ENVELOPE (UP TO 30 SECONDS)"), {A_AA, A_AD, A_AS, A_AR}, PIC_AENV},
    {"LFO 1", TX("TO THE PITCH (VIBRATO) AND THE CUTOFF"), {A_L1RATE, A_L1WAVE, A_L1PITCH, A_L1CUT}, PIC_LFO1},
    {"LFO 2", TX("A TRIANGLE TO THE LOUDNESS, THE SHAPE AND THE SPREAD"), {A_L2RATE, A_L2AMP, A_L2SHAPE, A_L2MIX}, PIC_LFO2},
    {"PLAY", TX("THE VOICE'S PITCH AND GLIDE. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"), {S_TUNE, S_FINE, S_GLIDE, S_DRIFT}, PIC_PLAY},
    {"MORE", TX("KEYBOARD: THE CUTOFF FOLLOWS THE NOTE. DRIVE: INTO THE FILTER"), {A_KEY, A_FDRIVE, N_, N_}, PIC_PLAY},
{"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};
static const spage_t PG_WAVE[] = {
    {"SOUND", TX("TWO OSCILLATORS READING A TABLE OF WAVES, MOVING THROUGH IT: GLASS, VOICES, ORGANS. PRESETS: A FACTORY SOUND"),
     {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"TABLE", TX("POSITION: WHERE IN THE TABLE (LFO 2'S SCAN MOVES IT). SUB: A SQUARE AN OCTAVE DOWN"), {T_TABLE, T_POS, A_SUB, A_NOISE},
     PIC_TABLE},
    {"OSC 2", TX("THE SECOND: ITS PLACE IN THE TABLE AGAINST THE FIRST'S, ITS TUNE, AND HOW MUCH OF IT"), {T_OFFSET, A_TUNE2, A_DETUNE2, A_MIX},
     PIC_TABLE},
    {"RING + FM", TX("RING: OSC 1 TIMES OSC 2, IN PLACE OF THE MIX. FM: OSC 2 MOVES OSC 1'S PITCH (BELLS, GROWLS). FM ENV: THE "
                     "FILTER'S ENVELOPE OPENS IT"), {A_RING, A_FM, A_FMENV, N_}, PIC_CROSS},
    {"FILTER", TX("LOW 12 OR 24 DB, HIGH, BAND, LADDER (A ROUND 24), COMB (RINGING AT THE CUTOFF'S PITCH), NOTCH. AMOUNT: "
                  "HOW FAR ITS ENVELOPE MOVES IT"), {A_FTYPE, A_CUTOFF, A_RES, A_FENV}, PIC_FILTER},
    {"FILTER ENV", TX("THE FILTER'S OWN ENVELOPE"), {A_FA, A_FD, A_FS, A_FR}, PIC_FENV},
    {"AMP ENV", TX("THE LOUDNESS'S ENVELOPE (UP TO 30 SECONDS)"), {A_AA, A_AD, A_AS, A_AR}, PIC_AENV},
    {"LFO 1", TX("TO THE PITCH (VIBRATO) AND THE CUTOFF"), {A_L1RATE, A_L1WAVE, A_L1PITCH, A_L1CUT}, PIC_LFO1},
    {"LFO 2", TX("A TRIANGLE TO THE LOUDNESS, THE POSITION (SCAN) AND THE MIX"), {A_L2RATE, A_L2AMP, A_L2SHAPE, A_L2MIX}, PIC_LFO2},
    {"PLAY", TX("THE VOICE'S PITCH AND GLIDE. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"), {S_TUNE, S_FINE, S_GLIDE, S_DRIFT}, PIC_PLAY},
    {"MORE", TX("KEYBOARD: THE CUTOFF FOLLOWS THE NOTE. DRIVE: INTO THE FILTER"), {A_KEY, A_FDRIVE, N_, N_}, PIC_PLAY},
{"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};
static const spage_t PG_RESON[] = {
    {"SOUND", TX("A BODY THAT RINGS: A STRING, A BAR, A BELL, A BOWL, GLASS. STRUCK, PLUCKED, BOWED OR BREATHED INTO. "
              "PRESETS: A FACTORY SOUND"), {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"BODY", TX("MODEL: WHAT RINGS. DECAY: HOW LONG (TO 30 S). BRIGHT: THE HIGHER MODES. DAMPING: THEY FADE FIRST"),
     {R_MODEL, R_DECAY, R_BRIGHT, R_DAMP}, PIC_MODES},
    {"STRIKE", TX("EXCITER: HOW IT'S PLAYED. HARDNESS: SOFT OR HARD. POSITION: WHERE. NOISE: THE STRIKE ITSELF, HEARD"),
     {R_EXCITER, R_HARD, R_POS, R_NOISE}, PIC_MODES},
    {"SHAPE", TX("STRETCH: THE MODES FURTHER APART OR CLOSER. WIDTH: THEY SPREAD LEFT AND RIGHT"), {R_STRETCH, R_WIDTH, S_TUNE, S_GLIDE},
     PIC_MODES},
    {"ENVELOPE", TX("BOWED AND BREATHED: THE PLAYING'S ENVELOPE. STRUCK: RELEASE DAMPS THE BODY WHEN LET GO"), {A_AA, A_AD, A_AS, A_AR},
     PIC_AENV},
    {"LFO", TX("VIBRATO, AND THE BRIGHTNESS MOVING"), {A_L1RATE, A_L1WAVE, A_L1PITCH, A_L1CUT}, PIC_LFO1},
    {"PLAY", TX("THE VOICE'S PITCH. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"), {S_TUNE, S_FINE, S_GLIDE, S_DRIFT}, PIC_PLAY},
{"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};
static const spage_t PG_TEXTURE[] = {
    {"SOUND", TX("NOISE THROUGH THREE BANDS TUNED TO THE NOTE, OR A CHORD ON IT, WANDERING: WIND, SEA, RAIN, BREATH. "
              "PRESETS: A FACTORY SOUND"), {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"NOISE", TX("COLOR: WHAT NOISE. DENSITY: DUST'S DROPS, OR A STEADY NOISE IN GRAINS. TONE: DARK OR BRIGHT. AIR: THE NOISE ITSELF"),
     {TX_COLOR, TX_DENSITY, TX_TONE, TX_AIR}, PIC_BANDS},
    {"BANDS", TX("CHORD: WHERE THE BANDS SIT. RESONANCE: HOW NARROW (HIGH: THEY WHISTLE). WIDTH: LEFT AND RIGHT"),
     {TX_CHORD, TX_RES, TX_WIDTH, S_TUNE}, PIC_BANDS},
    {"MOTION", TX("WANDER: HOW FAR EACH BAND STRAYS. MOTION: HOW FAST. GUSTS: THE WHOLE RISING AND FALLING"),
     {TX_MOTION, TX_WANDER, TX_GUSTS, N_}, PIC_BANDS},
    {"AMP ENV", TX("THE LOUDNESS'S ENVELOPE (UP TO 30 SECONDS)"), {A_AA, A_AD, A_AS, A_AR}, PIC_AENV},
    {"LFO", TX("TO THE BANDS' PITCH AND THE TONE"), {A_L1RATE, A_L1WAVE, A_L1PITCH, A_L1CUT}, PIC_LFO1},
    {"PLAY", TX("THE VOICE'S PITCH. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"), {S_TUNE, S_FINE, S_GLIDE, S_DRIFT}, PIC_PLAY},
{"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};

static const spage_t PG_CHIP[] = {
    {"SOUND", TX("A GAME BOY'S CHANNEL: PULSES, A 4-BIT WAVE, NOISE, ITS LOUDNESS IN 16 STEPS. PRESETS: A FACTORY SOUND"),
     {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"CHIP", TX("WAVE: PULSES, A 4-BIT WAVE, NOISE. ARP: A CHORD ON ONE VOICE, FLICKERING (THE CHORD: THE NOTES IT GETS). "
             "SWEEP: THE PITCH RUNS OFF"), {CP_WAVE, CP_ARP, CP_SPEED, CP_SWEEP}, PIC_CHIP},
    {"LOUDNESS", TX("FADE: DOWN (OR UP) WHILE HELD, IN 16 STEPS. RELEASE: LET GO. VIBRATO: AFTER A MOMENT"),
     {CP_FADE, CP_RELEASE, CP_VIB, S_GLIDE}, PIC_CHIP},
    {"PLAY", TX("THE VOICE'S PITCH AND GLIDE. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"), {S_TUNE, S_FINE, S_GLIDE, S_DRIFT}, PIC_PLAY},
    {"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};


static const spage_t PG_PHASE[] = {
    {"SOUND", TX("CASIO'S CZ WAY: A SINE BENT INTO SAWS, SQUARES, PULSES, RESONANT WAVES; THEN ANALOG'S FILTER AND "
              "ENVELOPES. PRESETS: A FACTORY SOUND"), {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"OSC 1", TX("AMOUNT: HOW FAR THE SINE IS BENT. RESONANT 1-3: A HIGH SINE UNDER A SAW, A TRIANGLE, A TRAPEZOID"),
     {P_WAVE1, P_AMT1, A_SUB, A_NOISE}, PIC_PD},
    {"OSC 2", TX("THE SECOND, BENT ITS OWN WAY. TUNE AND DETUNE AGAINST OSC 1"), {P_WAVE2, P_AMT2, A_TUNE2, A_DETUNE2}, PIC_PD},
    {"MIX", TX("MIX: OSC 1 TO OSC 2. SWEEP: THE FILTER'S ENVELOPE BENDS BOTH TOO (THE CZ'S OWN SWEEP). PITCH AND GLIDE"),
     {A_MIX, P_SWEEP, S_TUNE, S_GLIDE}, PIC_PD},
    {"RING + FM", TX("RING: OSC 1 TIMES OSC 2, IN PLACE OF THE MIX. FM: OSC 2 MOVES OSC 1'S PITCH (BELLS, GROWLS). FM ENV: THE "
                     "FILTER'S ENVELOPE OPENS IT"), {A_RING, A_FM, A_FMENV, N_}, PIC_CROSS},
    {"FILTER", TX("LOW 12 OR 24 DB, HIGH, BAND, LADDER (A ROUND 24), COMB (RINGING AT THE CUTOFF'S PITCH), NOTCH. AMOUNT: "
                  "HOW FAR ITS ENVELOPE MOVES IT"), {A_FTYPE, A_CUTOFF, A_RES, A_FENV}, PIC_FILTER},
    {"FILTER ENV", TX("THE FILTER'S OWN ENVELOPE (SWEEP: THE BENDING'S TOO)"), {A_FA, A_FD, A_FS, A_FR}, PIC_FENV},
    {"AMP ENV", TX("THE LOUDNESS'S ENVELOPE"), {A_AA, A_AD, A_AS, A_AR}, PIC_AENV},
    {"LFO 1", TX("TO THE PITCH (VIBRATO) AND THE CUTOFF"), {A_L1RATE, A_L1WAVE, A_L1PITCH, A_L1CUT}, PIC_LFO1},
    {"LFO 2", TX("A TRIANGLE TO THE LOUDNESS, THE BENDING AND THE MIX"), {A_L2RATE, A_L2AMP, A_L2SHAPE, A_L2MIX}, PIC_LFO2},
    {"MORE", TX("KEYBOARD: THE CUTOFF FOLLOWS THE NOTE. DRIVE: INTO THE FILTER. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"),
     {A_KEY, A_FDRIVE, S_FINE, S_DRIFT}, PIC_PLAY},
    {"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};
static const spage_t PG_WEST[] = {
    {"SOUND", TX("ONE OSCILLATOR MOVING ANOTHER'S PITCH, A WAVEFOLDER, A LOW PASS GATE THAT PINGS LIKE A STRUCK THING. "
              "PRESETS: A FACTORY SOUND"), {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"MODULATOR", TX("THE SECOND OSCILLATOR: ITS WAVE, ITS RATIO TO THE NOTE, FINE. FM: HOW FAR IT MOVES THE FIRST'S PITCH"),
     {WC_WAVE, WC_RATIO, WC_FINE, WC_FM}, PIC_WEST},
    {"FOLDER", TX("FOLD: THE WAVE FOLDED BACK ON ITSELF, AGAIN AND AGAIN. SYMMETRY: ONE SIDE MORE. THE ENVS: HOW FAR THE "
               "GATE OPENS THE FOLD AND THE FM"), {WC_FOLD, WC_SYMM, WC_FOLDENV, WC_FMENV}, PIC_WEST},
    {"GATE", TX("PING: STRUCK, IT RINGS OUT (DECAY). HELD: THE AMP ENV OPENS IT. LOW PASS: HOW MUCH IT DARKENS AS IT CLOSES, "
             "NOT ONLY QUIETER"), {WC_MODE, WC_DECAY, WC_COLOR, N_}, PIC_GATE},
    {"AMP ENV", TX("HELD: THE GATE'S ENVELOPE (PING: DECAY)"), {A_AA, A_AD, A_AS, A_AR}, PIC_AENV},
    {"LFO", TX("TO THE PITCH (VIBRATO) AND THE FOLD"), {A_L1RATE, A_L1WAVE, A_L1PITCH, A_L1CUT}, PIC_LFO1},
    {"PLAY", TX("THE VOICE'S PITCH AND GLIDE. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"), {S_TUNE, S_FINE, S_GLIDE, S_DRIFT}, PIC_PLAY},
    {"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};
static const spage_t PG_ORGAN[] = {
    {"SOUND", TX("A TONEWHEEL ORGAN: NINE DRAWBARS, PERCUSSION, KEY CLICK, VIBRATO AND CHORUS, A ROTARY SPEAKER. "
              "PRESETS: A FACTORY SOUND"), {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"BARS 1-3", TX("THE DRAWBARS, 0 TO 8: 16' AN OCTAVE UNDER THE NOTE, 5 1/3' A FIFTH ABOVE THAT, 8' THE NOTE"),
     {OR_BAR + 0, OR_BAR + 1, OR_BAR + 2, N_}, PIC_BARS},
    {"BARS 4-6", TX("4' AN OCTAVE UP, 2 2/3' AN OCTAVE AND A FIFTH, 2' TWO OCTAVES"), {OR_BAR + 3, OR_BAR + 4, OR_BAR + 5, N_}, PIC_BARS},
    {"BARS 7-9", TX("1 3/5' TWO OCTAVES AND A THIRD, 1 1/3' AND A FIFTH, 1' THREE OCTAVES UP"), {OR_BAR + 6, OR_BAR + 7, OR_BAR + 8, N_},
     PIC_BARS},
    {"PERCUSSION", TX("HARMONIC: A SECOND OR THIRD HARMONIC STRUCK AS A NOTE BEGINS, FADING (DECAY, LEVEL). CLICK: THE KEY'S "
                   "CONTACTS"), {OR_PERC, OR_PDECAY, OR_PLEVEL, OR_CLICK}, PIC_BARS},
    {"TONE", TX("VIBRATO: THE SCANNER, 1 TO 3 DEEPER; CHORUS: IT WITH THE DRY. OVERDRIVE: THE AMP PUSHED. TONE: DARKER"),
     {OR_VIB, OR_OVER, OR_TONE, N_}, PIC_BARS},
    {"ROTARY", TX("THE SPINNING SPEAKER: SLOW OR FAST, THE HORN AND THE DRUM GETTING THERE AS SLOWLY AS INERTIA. DEPTH: ITS "
               "WOBBLE. WIDTH: LEFT AND RIGHT"), {OR_SPEED, OR_INERTIA, OR_DEPTH, OR_WIDTH}, PIC_ROTARY},
    {"AMP ENV", TX("THE LOUDNESS'S ENVELOPE: NONE (A KEY), OR A SWELL"), {A_AA, A_AD, A_AS, A_AR}, PIC_AENV},
    {"PLAY", TX("THE VOICE'S PITCH AND GLIDE. DRIFT: EACH NOTE A LITTLE OUT, WANDERING"), {S_TUNE, S_FINE, S_GLIDE, S_DRIFT}, PIC_PLAY},
    {"FX", TX("THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), TAPE (WOW, FLUTTER, WARMTH)"), {S_DRIVE, S_CRUSH, S_LOFI, S_TAPE}, PIC_FX},
    {"SENDS", TX("HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)"), {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
    {"MORPH", TX("TOWARD AN OTHER SOUND. PRESETS: PICK IT. SEL + PRESETS: ROLL ONE. SEL + ENV: THIS SOUND, AS IT IS NOW"),
     {S_MORPH, N_, N_, N_}, PIC_MORPH},
};

static const spage_t PG_LANE[] = {
#ifdef RECESS
    {"DRUM", TX("THE LANE'S DRUM. TUNE: SEMITONES (A STEP CAN HAVE ITS OWN). DECAY: HOW LONG IT RINGS. TONE: DARKER OR "
             "BRIGHTER"), {D_DRUM, D_TUNE, D_DECAY, D_TONE}, PIC_DRUM},
    {"HIT", TX("SNAP: THE CLICK, THE NOISE, THE FM'S DEPTH. PUNCH: THE PITCH FALLING AT THE START. VELOCITY: HOW MUCH "
            "HARDER HITS ARE LOUDER"), {D_SNAP, D_PUNCH, S_VELO, N_}, PIC_HIT},
#else
    {"DRUM", TX("ENGINE: DRUMS, OR A SYNTH (THEN ITS OWN PAGES; PRESETS ITS SOUNDS). THE LANE'S DRUM. TUNE: SEMITONES (A "
             "STEP CAN HAVE ITS OWN). DECAY: HOW LONG IT RINGS"), {S_ENGINE, D_DRUM, D_TUNE, D_DECAY}, PIC_DRUM},
    {"HIT", TX("TONE: DARKER OR BRIGHTER. SNAP: THE CLICK, THE NOISE, THE FM'S DEPTH. PUNCH: THE PITCH FALLING AT THE START. "
            "VELOCITY: HOW MUCH HARDER HITS ARE LOUDER"), {D_TONE, D_SNAP, D_PUNCH, S_VELO}, PIC_HIT},
#endif
#ifdef RECESS
    {"LAYER", TX("ONE MORE SOUND UNDER IT: BODY (A LOW THUMP), NOISE, CLICK OR METAL; ITS LEVEL, TUNE (PITCH, OR COLOUR) "
              "AND DECAY"), {D_LKIND, D_LLEVEL, D_LTUNE, D_LDECAY}, PIC_HIT},
    {"FILTER", TX("THE LANE'S FILTER: LOW (DARKER AS CUTOFF FALLS), HIGH (THINNER AS IT RISES) OR BAND; RESONANCE: A RING AT "
               "THE CUTOFF. FULLY OPEN IT COSTS NOTHING"), {D_FTYPE, D_CUTOFF, D_RESO, N_}, PIC_HIT},
#endif
    {"MIX", TX("THE LANE'S LEVEL AND PLACE, AND HOW MUCH GOES TO THE SHARED DELAY AND REVERB (GLO > EFFECTS)"),
     {S_LEVEL, S_PAN, S_DELAY, S_REVERB}, PIC_SENDS},
    {"FX", TX("THE LANE'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), AND THE CHORUS SEND"), {S_DRIVE, S_CRUSH, S_LOFI, S_CHORUS},
     PIC_FX},
#ifdef RECESS
    {"GROUP", TX("CHOKE: A HIT CUTS THE LANES OF ITS GROUP STILL RINGING (THE HATS: A). PUMP: HOW MUCH THE LANE DUCKS TO GLO > "
              "PUMP. MACROS: WHETHER HOME > MACROS MOVE IT"), {D_CHOKE, D_PUMP, D_MACRO, N_}, PIC_SENDS},
#endif
};
const spage_t *lane_pages(uint32_t *n)
{
#ifdef RECESS
    if (IS_MACH(drum_ctx_now())) return mach_pages(drum_ctx_now(), n);   /* (a machine: its own three pages first) */
#endif
    *n = sizeof PG_LANE / sizeof PG_LANE[0];
    return PG_LANE;
}
#ifdef RECESS
const sp_t *drum_param(uint32_t drum, uint32_t i)       /* a lane's knob i, whichever lane is on screen */
{
    uint32_t was = drum_ctx_now();
    const sp_t *p;
    drum_ctx(drum); p = sound_param(E_DRUMS, i); drum_ctx(was);
    return p;
}
#endif

const spage_t *sound_pages(uint32_t engine, uint32_t *n)
{
    if (engine == E_FM) { *n = sizeof PG_FM / sizeof PG_FM[0]; return PG_FM; }
    if (engine == E_DRUMS) { *n = sizeof PG_DRUMS / sizeof PG_DRUMS[0]; return PG_DRUMS; }
    if (engine == E_SWARM) { *n = sizeof PG_SWARM / sizeof PG_SWARM[0]; return PG_SWARM; }
    if (engine == E_WAVE) { *n = sizeof PG_WAVE / sizeof PG_WAVE[0]; return PG_WAVE; }
    if (engine == E_RESON) { *n = sizeof PG_RESON / sizeof PG_RESON[0]; return PG_RESON; }
    if (engine == E_TEXTURE) { *n = sizeof PG_TEXTURE / sizeof PG_TEXTURE[0]; return PG_TEXTURE; }
    if (engine == E_CHIP) { *n = sizeof PG_CHIP / sizeof PG_CHIP[0]; return PG_CHIP; }
    if (engine == E_PHASE) { *n = sizeof PG_PHASE / sizeof PG_PHASE[0]; return PG_PHASE; }
    if (engine == E_WEST) { *n = sizeof PG_WEST / sizeof PG_WEST[0]; return PG_WEST; }
    if (engine == E_ORGAN) { *n = sizeof PG_ORGAN / sizeof PG_ORGAN[0]; return PG_ORGAN; }
    *n = sizeof PG_ANALOG / sizeof PG_ANALOG[0];
    return PG_ANALOG;
}

static char *put(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *putn(char *d, int32_t v)
{
    char t[8];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *d++ = '-';
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}

const char *sound_value(uint32_t engine, uint32_t i, uint32_t v, char *b)
{
    const sp_t *p = sound_param(engine, i);
    int32_t s = (int32_t)v - 64;
    b[0] = 0;
    if (!p->name[0]) return b;
    if (v > p->hi) v = p->hi;
    switch (p->fmt) {
    case SF_PCT: put(putn(b, (int32_t)(v * 100u / 127u)), "%"); break;
    case SF_BI: if (s > 0) put(b, "+"); putn(b + (s > 0), s); break;
    case SF_SEMI: s = s < -24 ? -24 : s > 24 ? 24 : s; if (s > 0) put(b, "+"); putn(b + (s > 0), s); break;
    case SF_CENTS: s = s * 50 / 64; if (s > 0) put(b, "+"); put(putn(b + (s > 0), s), "C"); break;
    case SF_LIST: put(b, p->list[v]); break;
    case SF_ONOFF: put(b, v ? "ON" : "OFF"); break;
    case SF_PAN: if (s == 0) put(b, "CENTRE"); else putn(put(b, s < 0 ? "L" : "R"), s < 0 ? -s * 100 / 64 : s * 100 / 63); break;
    case SF_TIME: {                                     /* 1 MS .. 999 MS, 1.0 S .. 9.9 S, 10 S .. 30 S */
        float t = env_time(v);
        if (t < 0.9995f) put(putn(b, (int32_t)(t * 1000.0f + 0.5f)), "MS");
        else if (t < 9.95f) { uint32_t d = (uint32_t)(t * 10.0f + 0.5f); char *q = putn(b, (int32_t)(d / 10u)); *q++ = '.'; put(putn(q, (int32_t)(d % 10u)), "S"); }
        else put(putn(b, (int32_t)(t + 0.5f)), "S");
        break;
    }
    default: putn(b, (int32_t)v); break;
    }
    return b;
}

/* a sound in a line, from its knobs (the PICK list's words: the factory sounds and yours alike) */
static char *sl_val(char *d, uint32_t engine, uint32_t i, const uint8_t *snd)
{
    char v[24];
    return put(d, sound_value(engine, i, snd[i], v));
}
char *sound_line(const uint8_t *snd, char *b)           /* about 120 characters at most */
{
    uint32_t e = snd[S_ENGINE] % E_N, aa = 0, ad = 0, as = 0, ar = 0, env = 1;
    char *d = put(b, engine_name(e));
    d = put(d, ": ");
    switch (e) {
    case E_ANALOG: case E_SWARM: case E_WAVE: case E_PHASE:
        if (e == E_WAVE) d = sl_val(put(d, "THE "), e, T_TABLE, snd), d = put(d, " TABLE");
        else d = sl_val(d, e, A_WAVE1, snd);
        if (e == E_SWARM) d = put(sl_val(put(d, ", "), e, W_VOICES, snd), " VOICES");
        else if (snd[A_MIX] > 15u && (e == E_ANALOG || e == E_PHASE)) d = sl_val(put(d, " + "), e, A_WAVE2, snd);
        if (e != E_SWARM && snd[A_RING] > 30u) d = put(d, ", RINGING");
        if (e != E_SWARM && snd[A_FM] > 20u) d = put(d, ", FM");
        if (snd[A_SUB] > 20u) d = put(d, ", SUB");
        if (snd[A_NOISE] > 20u) d = put(d, ", NOISE");
        d = put(d, ". ");
        d = put(d, snd[A_CUTOFF] < 45u ? "DARK" : snd[A_CUTOFF] < 85u ? "WARM" : "BRIGHT");
        if (snd[A_FTYPE] >= FT_LADDER && snd[A_FTYPE] < FT_N) d = sl_val(put(d, ", "), e, A_FTYPE, snd);
        if (snd[A_RES] > 70u) d = put(d, ", RESONANT");
        if (snd[A_FENV] > 85u || snd[A_FENV] < 43u) d = put(d, ", THE FILTER SWEEPING");
        aa = snd[A_AA]; ad = snd[A_AD]; as = snd[A_AS]; ar = snd[A_AR];
        break;
    case E_FM:
        {
            const char *an = ALGO_NAME[snd[F_ALGO] % 8u];  /* ("4 TWO": ALGORITHM 4 (TWO)) */
            char dg[2] = {an[0], 0};
            d = put(put(put(put(put(d, "ALGORITHM "), dg), " ("), an + 2), "). ");
        }
        d = put(d, snd[F_BRIGHT] < 45u ? "SOFT" : snd[F_BRIGHT] < 90u ? "BELL-LIKE" : "BRIGHT");
        if (snd[F_FEEDBACK] > 70u) d = put(d, ", GRITTY");
        aa = snd[F_AA]; ad = snd[F_AD]; as = snd[F_AS]; ar = snd[F_AR];
        break;
    case E_DRUMS:
        d = sl_val(d, e, D_DRUM, snd);
#ifndef RECESS
        if (snd[D_KIT]) d = sl_val(put(d, ", "), e, D_KIT, snd);
#endif
        d = put(d, snd[D_DECAY] < 40u ? ", SHORT" : snd[D_DECAY] > 90u ? ", LONG" : "");
        env = 0;
        break;
    case E_RESON:
        d = sl_val(d, e, R_MODEL, snd); d = sl_val(put(d, ", "), e, R_EXCITER, snd);
        d = put(d, snd[R_DECAY] > 90u ? ", RINGING ON" : snd[R_DECAY] < 40u ? ", DAMPED" : "");
        aa = snd[A_AA]; ad = snd[A_AD]; as = snd[A_AS]; ar = snd[A_AR];
        break;
    case E_TEXTURE:
        d = sl_val(d, e, TX_COLOR, snd); d = put(d, " NOISE");
        if (snd[TX_CHORD]) d = sl_val(put(d, ", CHORD: "), e, TX_CHORD, snd);
        aa = snd[A_AA]; ad = snd[A_AD]; as = snd[A_AS]; ar = snd[A_AR];
        break;
    case E_WEST:
        d = put(d, snd[WC_FM] > 30u ? "FM" : "A SINE");
        if (snd[WC_FOLD] > 30u) d = put(d, ", FOLDED");
        d = put(d, snd[WC_MODE] ? ". THE GATE HELD" : ". THE GATE PINGED");
        if (snd[WC_COLOR] > 60u) d = put(d, ", DARKENING");
        if (snd[WC_MODE]) { aa = snd[A_AA]; ad = snd[A_AD]; as = snd[A_AS]; ar = snd[A_AR]; } else env = 0;
        break;
    case E_ORGAN: {
        uint32_t k;
        d = put(d, "DRAWBARS ");
        for (k = 0; k < 9u; k++) { char c[2] = {(char)('0' + (snd[OR_BAR + k] > 8u ? 8u : snd[OR_BAR + k])), 0}; d = put(d, c); }
        if (snd[OR_PERC] % OP_N) d = sl_val(put(d, ", PERCUSSION "), e, OR_PERC, snd);
        if (snd[OR_VIB] % OV_N) d = sl_val(put(d, ", "), e, OR_VIB, snd);
        if (snd[OR_SPEED] % OS_N) d = put(sl_val(put(d, ", THE ROTARY "), e, OR_SPEED, snd), "");
        if (snd[OR_OVER] > 30u) d = put(d, ", OVERDRIVEN");
        env = 0;
        break;
    }
    default:                                            /* CHIP */
        d = sl_val(d, e, CP_WAVE, snd);
        if (snd[CP_ARP]) d = put(d, ", AN ARPEGGIO");
        if (snd[CP_VIB] > 20u) d = put(d, ", VIBRATO");
        if (snd[CP_SWEEP] != 64u && snd[CP_SWEEP]) d = put(d, ", SWEEPING");
        env = 0;
        break;
    }
    if (env) {
        d = put(d, ". ");
        d = put(d, aa > 70u ? "A SLOW ATTACK" : aa < 8u ? "A QUICK ATTACK" : "A SOFT ATTACK");
        if (as < 20u && ad < 60u) d = put(d, ", PLUCKED");
        else if (ar > 80u) d = put(d, ", A LONG RELEASE");
    }
    {
        char *f = d;
        d = put(d, ". ");
        if (snd[S_DRIVE] > 40u) d = put(d, "DRIVEN, ");
        if (snd[S_CRUSH] > 20u || snd[S_LOFI] > 20u) d = put(d, "CRUSHED, ");
        if (snd[S_TAPE] > 20u) d = put(d, "TAPE, ");
        if (snd[S_DRIFT] > 40u) d = put(d, "DRIFTING, ");
        if (snd[S_CHORUS] > 40u) d = put(d, "CHORUS, ");
        if (snd[S_DELAY] > 40u) d = put(d, "ECHOES, ");
        if (snd[S_REVERB] > 60u) d = put(d, "A BIG REVERB, ");
        if (snd[S_GLIDE] > 20u) d = put(d, "GLIDING, ");
        if (d - f > 2) d -= 2;                          /* (the last comma off) */
        else d = f;
    }
    put(d, ".");
    return b;
}

/* ---- each engine's first sound ---- */
static const uint8_t DEF_COMMON[16] = {0, 100, 64, 80, 64, 64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static const uint8_t DEF_ANALOG[48] = {
    0, 0, 0, 0,   1, 0, 64, 70,   40, 0, 1, 0,   70, 30, 90, 64,
    0, 50, 30, 30,   0, 60, 100, 30,   60, 0, 0, 0,   40, 0, 0, 0,
};
static const uint8_t DEF_FM[48] = {
    3, 0, 80, 60,
    1, 64, 110, 90,   1, 64, 60, 50,   1, 64, 100, 80,   16, 64, 30, 25,
    0, 80, 60, 50,   50, 0, 0, 0,
};
#ifdef RECESS
static const uint8_t DEF_DRUMS[48] = {DR_KICK, 64, 60, 40, 40, 70, 0, 127, 0, 0, 127, 1,   /* (open, no choke, PUMP all, MACROS on) */
                                      0, 0, 0, 0, 0, 0, LK_NONE, 0, 64, 40};   /* (a machine's knobs; no LAYER) */
#else
static const uint8_t DEF_DRUMS[48] = {DR_KICK, 64, 60, 40, 40, 70};
#endif
static const uint8_t DEF_SWARM[48] = {
    0, 0, 0, 0,   2, 60, 90, 40,   0, 0, 1, 0,   80, 20, 70, 64,
    0, 60, 80, 60,   60, 80, 110, 90,   40, 0, 0, 0,   30, 0, 0, 0,
};
static const uint8_t DEF_WAVE[48] = {
    0, 40, 0, 0,   0, 80, 64, 72,   50, 0, 1, 0,   90, 20, 70, 64,
    0, 60, 60, 50,   10, 70, 100, 60,   40, 0, 0, 0,   25, 0, 40, 0,
};
static const uint8_t DEF_RESON[48] = {
    RM_STRING, RX_MALLET, 80, 50,   50, 60, 40, 20,   64, 50, 0, 0,   0, 0, 0, 0,
    0, 0, 0, 0,   40, 80, 100, 90,   40, 0, 0, 0,
};
static const uint8_t DEF_CHIP[48] = {CW_SQUARE, 1, 0, 64, 0, 64, 30};
static const uint8_t DEF_PHASE[48] = {
    PW_SAW, 70, 0, 0,   PW_SQUARE, 40, 64, 70,   30, 40, FT_LOW12, 0,   80, 25, 84, 64,
    0, 60, 40, 40,   0, 60, 100, 30,   60, 0, 0, 0,   40, 0, 0, 0,
};
static const uint8_t DEF_WEST[48] = {
    3, 3, 64, 40,   35, 64, 50, 40,   WM_PING, 70, 90, 0,   0, 0, 0, 0,
    0, 0, 0, 0,   0, 60, 100, 50,   40, 0, 0, 0,
};
static const uint8_t DEF_ORGAN[48] = {
    8, 8, 8, 0, 0, 0, 0, 0,   0, OP_OFF, 40, 70,   30, OV_C3, 0, 110,   OS_SLOW, 60, 90, 90,
    0, 40, 127, 10,
};
static const uint8_t DEF_TEXTURE[48] = {
    TC_PINK, 0, 70, 20,   TB_FIFTHS, 90, 80, 40,   40, 40, 0, 0,   0, 0, 0, 0,
    0, 0, 0, 0,   80, 80, 110, 95,   20, 0, 0, 0,
};

void sound_engine(uint8_t *snd, uint32_t engine)
{
    const uint8_t *d = engine == E_FM ? DEF_FM : engine == E_DRUMS ? DEF_DRUMS : engine == E_SWARM ? DEF_SWARM : engine == E_WAVE ? DEF_WAVE
                     : engine == E_RESON ? DEF_RESON : engine == E_TEXTURE ? DEF_TEXTURE : engine == E_CHIP ? DEF_CHIP
                     : engine == E_PHASE ? DEF_PHASE : engine == E_WEST ? DEF_WEST : engine == E_ORGAN ? DEF_ORGAN : DEF_ANALOG;
    uint32_t i;
    for (i = 0; i < 16u; i++) if (i == S_ENGINE || i == S_PRESET || i == S_TUNE || i == S_FINE || i == S_GLIDE) snd[i] = DEF_COMMON[i];
    snd[S_ENGINE] = (uint8_t)(engine < E_N ? engine : 0u);
    for (i = 16; i < NS; i++) if (i != S_GRAINS) snd[i] = d[i - 16u];   /* (S_GRAINS: the track's, kept as it was) */
}

/* ---- factory sounds: an engine, its kind (PRESETS goes through them kind by kind), and how they differ from the
 * engine's first sound. New ones only ever go at the end: a sound keeps the number of the one it came from ---- */
const char *const KIND_NAME[PK_N] = {"BASS", "LEAD", "KEYS", "PAD", "AMBIENT", "DRUMS", "CHIP"};
#define END 0
#define FAC(n, e, k, ...) n,
static const char *const PRE_NAME[] = {
#include "oss_sounds.inc"
};
#undef FAC
#define FAC(n, e, k, ...) e, k, __VA_ARGS__,
static const uint8_t PRE_SET[] = {                      /* each: its engine, its kind, index and value pairs, 0 */
#include "oss_sounds.inc"
};
#undef FAC
#define NPRESET (sizeof PRE_NAME / sizeof PRE_NAME[0])
static const uint8_t *pre(uint32_t i)                   /* the ith one's (where each begins: found once) */
{
    static uint16_t at[NPRESET];
    uint32_t k, o = 0;
    if (!at[1])
        for (k = 0; k < NPRESET; k++) { at[k] = (uint16_t)o; for (o += 2u; PRE_SET[o]; o += 2u) {} o++; }
    return PRE_SET + at[i % NPRESET];
}
typedef char npreset_fits[NPRESET <= NPRESET_MAX ? 1 : -1];   /* (S_PRESET's room: 63 + 16, OLDSCHOOL + 128) */
uint32_t sound_kind(uint32_t i) { return pre(i)[1]; }
#define NO_KIND PK_N                                    /* (every kind: OLDSCHOOL's drums too, on a track; a lane's list has none) */
uint32_t sound_order(uint32_t pos)                      /* PRESETS' order: kind by kind, each in the table's order */
{
    uint32_t k, i, n = 0;
    for (k = 0; k < PK_N; k++) if (k != NO_KIND) for (i = 0; i < NPRESET; i++) if (pre(i)[1] == k && n++ == pos) return i;
    return 0;
}
uint32_t sound_pos(uint32_t idx)
{
    uint32_t pos;
    for (pos = 0; pos < NPRESET; pos++) if (sound_order(pos) == idx) return pos;
    return 0;
}

uint32_t sound_engine_of(uint32_t i) { return pre(i)[0]; }
uint32_t sound_npresets(void)
{
    uint32_t i, n = 0;
    for (i = 0; i < NPRESET; i++) n += pre(i)[1] != NO_KIND;
    return n;
}
uint32_t sound_valid(uint32_t pv) { return preset_idx(pv) < NPRESET && pre(preset_idx(pv))[1] != NO_KIND; }   /* (a PRESET: in
                                                         * PRESETS' order) */
const char *sound_preset_name(uint32_t i) { return PRE_NAME[i % NPRESET]; }

void sound_preset(uint8_t *snd, uint32_t i)
{
    const uint8_t *p = pre(i);
    uint32_t k;
    for (k = 0; k < 16u; k++) snd[k] = DEF_COMMON[k];
    snd[S_GRAINS] = 0;
    sound_engine(snd, p[0]);
    for (k = 2; p[k]; k += 2u) if (p[k] < NS) snd[p[k]] = p[k + 1u];
    snd[S_PRESET] = (uint8_t)preset_code(i % NPRESET);
}

uint32_t sound_preset_of(const char *name)
{
    uint32_t i, j;
    for (i = 0; i < NPRESET; i++) {
        for (j = 0; name[j] && name[j] == PRE_NAME[i][j]; j++) {}
        if (!name[j] && !PRE_NAME[i][j]) return i;
    }
    return 0;
}

/* ---- LANES' sets: each lane's sound (OLDSCHOOL: no drums; each set in one or two engines, so the FM-1 keeps up) ---- */
#ifndef RECESS
typedef struct { const char *name; const char *sound[8]; uint8_t reverb; } lset_t;
static const lset_t LSET[] = {
    {"AIRPORT", {"BOWL", "CHIMES", "HALO", "HOVER", "BOWED", "KALIMBA", "BOWL", "CHIMES"}, 70},   /* (resonators, swarms) */
    {"GLASS", {"GLASS", "BELL", "E.PIANO", "MARIMBA", "DRIFT KEYS", "GLASS", "BELL", "ORGAN"}, 50},   /* (FM) */
    {"PLUCKS", {"PLUCK", "BASS", "LEAD", "PAD", "PLUCK", "TAPE PAD", "SUB", "BRASS"}, 30},   /* (ANALOG) */
    {"CHIP", {"CHIP ARP", "CHIP LEAD", "CHIP BASS", "WAVE PAD", "CHIP KICK", "CHIP SNARE", "CHIP HAT", "CHIP ARP"}, 10},
    {"WEST COAST", {"WEST BASS", "BONGO", "WOOD PING", "WEST PING", "STRUCK METAL", "DROPLETS", "BONGO", "WEST PING"}, 40},   /* (WEST
                                                         * COAST: struck, a percussion orchestra) */
    {"CZ", {"CZ BASS", "CZ PLUCK", "CZ KEYS", "CZ CHIME", "CZ LEAD", "CZ PAD", "CZ RESO BASS", "CZ BRASS"}, 35},   /* (PHASE DISTORTION) */
    {"TAPE", {"TAPE BASS", "WORN PIANO", "TAPE PIANO", "LO-FI KEYS", "TAPE LEAD", "TAPE LOOP", "DRIFT KEYS", "WORN PIANO"}, 45},   /* (ANALOG,
                                                         * FM: worn tape) */
};
#define NLSET (sizeof LSET / sizeof LSET[0])
#endif
#ifdef RECESS
uint32_t kit_count(void) { return mach_nkits(); }      /* (the machines' kits: the classics are gone) */
const char *kit_name(uint32_t k) { return mach_kit_name(k); }
#else
uint32_t kit_count(void) { return NLSET; }
const char *kit_name(uint32_t k) { return LSET[k % NLSET].name; }
#ifdef OSS_TEST
uint32_t kit_names_bad(void)                            /* (the tests) the sets' sounds that are no factory sound's name */
{
    uint32_t k, l, j, i, bad = 0;
    for (k = 0; k < NLSET; k++)
        for (l = 0; l < NLANE; l++) {
            const char *n = LSET[k].sound[l];
            for (i = 0; i < NPRESET; i++) { for (j = 0; n[j] && n[j] == PRE_NAME[i][j]; j++) {} if (!n[j] && !PRE_NAME[i][j]) break; }
            bad += i == NPRESET;
        }
    return bad;
}
#endif
#endif
void kit_sound(uint32_t k, uint32_t lane, uint8_t *snd)
{
    uint32_t i;
#ifdef RECESS
    for (i = 0; i < 16u; i++) snd[i] = DEF_COMMON[i];   /* (a machines' kit) */
    snd[S_GRAINS] = 0;
    sound_engine(snd, E_DRUMS);
    mach_kit_sound(k, lane, snd);
#else
    static const uint8_t PAN[NLANE] = {64, 40, 88, 52, 76, 30, 98, 64};
    const lset_t *ls = &LSET[k % NLSET];
    for (i = 0; i < 16u; i++) snd[i] = DEF_COMMON[i];
    sound_preset(snd, sound_preset_of(ls->sound[lane % NLANE]));
    snd[S_LEVEL] = (uint8_t)(snd[S_LEVEL] * 7u / 10u);  /* (eight at once: each quieter) */
    snd[S_PAN] = PAN[lane % NLANE];
    snd[S_REVERB] = (uint8_t)(snd[S_REVERB] > ls->reverb ? snd[S_REVERB] : ls->reverb);
    if (snd[S_ENGINE] == E_SWARM) snd[W_VOICES] = 1u;   /* (5 oscillators, not 7: the FM-1's time) */
#endif
}
#ifdef RECESS                                           /* kick, snare, clap, rim, closed and open hat, crash, cowbell, low, mid */
const uint8_t LANE_GM[NLANE] = {36, 38, 39, 37, 42, 46, 49, 56, 45, 47, 50, 35, 40, 76, 53, 70};   /* and high tom, kick 2, */
#else                                                   /* snare 2, wood block, ride bell, maracas */
const uint8_t LANE_GM[NLANE] = {36, 38, 39, 42, 46, 45, 50, 37};   /* kick, snare, clap, closed hat, open hat, low tom, high tom, rim */
#endif
uint32_t lane_of_note(uint32_t note)
{
    uint32_t l;
    for (l = 0; l < NLANE; l++) if (LANE_GM[l] == note) return l;
#ifdef RECESS
    switch (note) {
    case 44: return 4;                                  /* (pedal hat: the closed one) */
    case 41: case 43: return 8;
    case 48: return 9;
    case 51: case 57: case 59: case 52: case 55: return 6;   /* (cymbals: the crash's lane) */
    default: return NLANE;
    }
#endif
    switch (note) {
    case 35: return 0;
    case 40: return 1;
    case 44: return 3;
    case 41: case 43: return 5;
    case 47: case 48: return 6;
    case 49: case 51: case 57: case 59: return 4;       /* (cymbals: the open hat's lane) */
    default: return NLANE;
    }
}

/* ---- one oscillator's wave, for the drawings (the voice's own are band-limited) ---- */
static float fold(float x)                             /* folded back into -1..1 */
{
    int i;
    for (i = 0; i < 4 && (x > 1.0f || x < -1.0f); i++) x = x > 1.0f ? 2.0f - x : -2.0f - x;
    return x;
}

float osc_shape(uint32_t wave, float t, float shape)  /* shape 0..1 */
{
    float y;
    switch (wave) {
    case 1: { float pw = 0.5f + shape * 0.45f; return t < pw ? 1.0f : -1.0f; }
    case 2: y = t < 0.5f ? 4.0f * t - 1.0f : 3.0f - 4.0f * t; break;
    case 3: { float u = t < 0.5f ? 2.0f * t : 2.0f * t - 1.0f; y = (t < 0.5f ? 4.0f : -4.0f) * u * (1.0f - u); break; }
    default: y = 2.0f * t - 1.0f; break;
    }
    return shape > 0.0f ? fold(y * (1.0f + shape * 3.0f)) : y;
}
