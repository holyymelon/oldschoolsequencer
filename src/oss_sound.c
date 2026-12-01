/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's sounds: what each of a track's 64 sound knobs is, the pages ENV shows them on, and the factory sounds.
 *   0-15   every engine's: ENGINE, LEVEL, PAN, VELOCITY, PITCH, FINE, GLIDE, the track's DRIVE, CRUSH and LO-FI,
 *          its DELAY, REVERB and CHORUS sends
 *   16-63  the engine's own: ANALOG (two oscillators, a filter, two envelopes, two LFOs), FM (four operators),
 *          DRUMS (kick, snare, hats, clap, tom, rim, cowbell, cymbal, FM blip, metal, or a kit the note plays)
 * and the drum machine's kits: each of its 8 lanes a DRUMS sound, with its own mix */
#include "oss_eng.h"

static const char *const ENGINE_NAME[E_N] = {"ANALOG", "FM", "DRUMS"};
static const char *const WAVE_NAME[4] = {"SAW", "SQUARE", "TRIANGLE", "SINE"};
static const char *const FTYPE_NAME[4] = {"LOW 12", "LOW 24", "HIGH", "BAND"};
static const char *const LFOW_NAME[4] = {"TRIANGLE", "SQUARE", "SAW", "RANDOM"};
static const char *const ALGO_NAME[8] = {"1 STACK", "2 PAIR", "3 FORK", "4 TWO", "5 SPREAD", "6 ONE", "7 THREE", "8 ORGAN"};
static const char *const RATIO_NAME[18] = {"0.5", "1", "1.41", "2", "2.76", "3", "3.5", "4", "5", "6", "7", "8", "9", "10",
                                           "11", "12", "14", "16"};
const float FM_RATIO[18] = {0.5f, 1.0f, 1.41421f, 2.0f, 2.76f, 3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f,
                            11.0f, 12.0f, 14.0f, 16.0f};
static const char *const DRUM_NAME[DR_N] = {"KICK", "SNARE", "CLOSED HAT", "CLAP", "TOM", "KIT", "OPEN HAT", "RIM", "COWBELL",
                                            "CYMBAL", "FM BLIP", "METAL"};

#define P(n, f) {n, f, 127, 0}
#define L(n, list, cnt) {n, SF_LIST, (cnt) - 1, list}
static const sp_t SP_COMMON[16] = {
    L("ENGINE", ENGINE_NAME, E_N), P("LEVEL", SF_NUM), P("PAN", SF_PAN), P("VELOCITY", SF_PCT),
    P("PITCH", SF_SEMI), P("FINE", SF_CENTS), P("GLIDE", SF_NUM), P("DRIVE", SF_PCT),
    P("CRUSH", SF_PCT), P("LO-FI", SF_PCT), P("DELAY", SF_PCT), P("REVERB", SF_PCT),
    P("CHORUS", SF_PCT), {"PRESET", SF_NUM, 127, 0}, P("", SF_NUM), P("", SF_NUM),
};
static const sp_t SP_ANALOG[48] = {
    L("WAVE", WAVE_NAME, 4), P("SHAPE", SF_PCT), P("SUB", SF_PCT), P("NOISE", SF_PCT),
    L("WAVE", WAVE_NAME, 4), P("SHAPE", SF_PCT), P("TUNE", SF_SEMI), P("DETUNE", SF_CENTS),
    P("MIX", SF_PCT), {"SYNC", SF_ONOFF, 1, 0}, L("TYPE", FTYPE_NAME, 4), P("DRIVE", SF_PCT),
    P("CUTOFF", SF_NUM), P("RESONANCE", SF_NUM), P("AMOUNT", SF_BI), P("KEYBOARD", SF_PCT),
    P("ATTACK", SF_NUM), P("DECAY", SF_NUM), P("SUSTAIN", SF_NUM), P("RELEASE", SF_NUM),
    P("ATTACK", SF_NUM), P("DECAY", SF_NUM), P("SUSTAIN", SF_NUM), P("RELEASE", SF_NUM),
    P("RATE", SF_NUM), L("WAVE", LFOW_NAME, 4), P("PITCH", SF_PCT), P("CUTOFF", SF_PCT),
    P("RATE", SF_NUM), P("AMP", SF_PCT), P("SHAPE", SF_PCT), P("MIX", SF_PCT),
};
static const sp_t SP_FM[48] = {
    L("ALGORITHM", ALGO_NAME, 8), P("FEEDBACK", SF_PCT), P("BRIGHT", SF_PCT), P("TOUCH", SF_PCT),
    L("RATIO", RATIO_NAME, 18), P("FINE", SF_CENTS), P("LEVEL", SF_NUM), P("DECAY", SF_NUM),
    L("RATIO", RATIO_NAME, 18), P("FINE", SF_CENTS), P("LEVEL", SF_NUM), P("DECAY", SF_NUM),
    L("RATIO", RATIO_NAME, 18), P("FINE", SF_CENTS), P("LEVEL", SF_NUM), P("DECAY", SF_NUM),
    L("RATIO", RATIO_NAME, 18), P("FINE", SF_CENTS), P("LEVEL", SF_NUM), P("DECAY", SF_NUM),
    P("ATTACK", SF_NUM), P("DECAY", SF_NUM), P("SUSTAIN", SF_NUM), P("RELEASE", SF_NUM),
    P("RATE", SF_NUM), P("VIBRATO", SF_PCT), P("SWEEP", SF_PCT), P("BLOOM", SF_NUM),
};
static const sp_t SP_DRUMS[48] = {
    L("DRUM", DRUM_NAME, DR_N), P("TUNE", SF_SEMI), P("DECAY", SF_NUM), P("TONE", SF_PCT),
    P("SNAP", SF_PCT), P("PUNCH", SF_PCT),
};

const sp_t *sound_param(uint32_t engine, uint32_t i)
{
    static const sp_t NONE = {"", SF_NUM, 127, 0};
    const sp_t *p;
    if (i < 16u) return &SP_COMMON[i];
    if (i >= NS) return &NONE;
    p = engine == E_FM ? &SP_FM[i - 16u] : engine == E_DRUMS ? &SP_DRUMS[i - 16u] : &SP_ANALOG[i - 16u];
    return p->name ? p : &NONE;
}

#define N_ 255u
static const spage_t PG_ANALOG[] = {
    {"SOUND", "AN ANALOG VOICE: TWO OSCILLATORS, A SUB AND NOISE, A FILTER, TWO ENVELOPES, TWO LFOS. "
              "PRESETS: A FACTORY SOUND", {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"OSC 1", "SHAPE: A SQUARE'S WIDTH, THE OTHERS FOLDED. SUB: A SQUARE AN OCTAVE DOWN",
     {A_WAVE1, A_SHAPE1, A_SUB, A_NOISE}, PIC_WAVE1},
    {"OSC 2", "TUNE AND DETUNE AGAINST OSC 1", {A_WAVE2, A_SHAPE2, A_TUNE2, A_DETUNE2}, PIC_WAVE2},
    {"MIX", "MIX: OSC 1 TO OSC 2. SYNC: OSC 2 STARTS AGAIN WITH OSC 1. PITCH AND GLIDE: THE VOICE'S",
     {A_MIX, A_SYNC, S_TUNE, S_GLIDE}, PIC_MIX},
    {"FILTER", "LOW 12 OR 24 DB, HIGH, BAND. AMOUNT: HOW FAR ITS ENVELOPE MOVES IT", {A_FTYPE, A_CUTOFF, A_RES, A_FENV},
     PIC_FILTER},
    {"FILTER ENV", "THE FILTER'S OWN ENVELOPE", {A_FA, A_FD, A_FS, A_FR}, PIC_FENV},
    {"AMP ENV", "THE LOUDNESS'S ENVELOPE", {A_AA, A_AD, A_AS, A_AR}, PIC_AENV},
    {"LFO 1", "TO THE PITCH (VIBRATO) AND THE CUTOFF", {A_L1RATE, A_L1WAVE, A_L1PITCH, A_L1CUT}, PIC_LFO1},
    {"LFO 2", "A TRIANGLE TO THE LOUDNESS, THE SHAPES AND THE MIX", {A_L2RATE, A_L2AMP, A_L2SHAPE, A_L2MIX}, PIC_LFO2},
    {"MORE", "KEYBOARD: THE CUTOFF FOLLOWS THE NOTE. DRIVE: INTO THE FILTER", {A_KEY, A_FDRIVE, S_FINE, N_}, PIC_PLAY},
    {"FX", "THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE)", {S_DRIVE, S_CRUSH, S_LOFI, N_}, PIC_FX},
    {"SENDS", "HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)", {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
};
static const spage_t PG_FM[] = {
    {"SOUND", "FOUR SINE OPERATORS, EACH CHANGING ANOTHER'S PITCH: BELLS, KEYS, BASSES, METAL. PRESETS: A FACTORY SOUND",
     {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"ALGORITHM", "WHICH OPERATOR CHANGES WHICH. FEEDBACK: OPERATOR 4 ON ITSELF. BRIGHT, TOUCH: HOW HARD THEY DO, "
                  "TOUCH WITH THE VELOCITY", {F_ALGO, F_FEEDBACK, F_BRIGHT, F_TOUCH}, PIC_ALGO},
    {"OP 1", "RATIO: ITS PITCH AGAINST THE NOTE. DECAY: HOW FAST IT FADES (ALL THE WAY: IT HOLDS)",
     {F_OP + 0, F_OP + 1, F_OP + 2, F_OP + 3}, PIC_OP},
    {"OP 2", "RATIO: ITS PITCH AGAINST THE NOTE. DECAY: HOW FAST IT FADES (ALL THE WAY: IT HOLDS)",
     {F_OP + 4, F_OP + 5, F_OP + 6, F_OP + 7}, PIC_OP},
    {"OP 3", "RATIO: ITS PITCH AGAINST THE NOTE. DECAY: HOW FAST IT FADES (ALL THE WAY: IT HOLDS)",
     {F_OP + 8, F_OP + 9, F_OP + 10, F_OP + 11}, PIC_OP},
    {"OP 4", "RATIO: ITS PITCH AGAINST THE NOTE. DECAY: HOW FAST IT FADES (ALL THE WAY: IT HOLDS)",
     {F_OP + 12, F_OP + 13, F_OP + 14, F_OP + 15}, PIC_OP},
    {"AMP ENV", "THE LOUDNESS'S ENVELOPE", {F_AA, F_AD, F_AS, F_AR}, PIC_AENV},
    {"LFO", "VIBRATO, AND SWEEP: THE BRIGHTNESS MOVING. BLOOM: THE BRIGHTNESS COMES IN SLOWLY",
     {F_LRATE, F_VIB, F_SWEEP, F_BLOOM}, PIC_LFO1},
    {"PLAY", "THE VOICE'S PITCH AND GLIDE", {S_TUNE, S_FINE, S_GLIDE, N_}, PIC_PLAY},
    {"FX", "THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE)", {S_DRIVE, S_CRUSH, S_LOFI, N_}, PIC_FX},
    {"SENDS", "HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)", {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
};
static const spage_t PG_DRUMS[] = {
    {"SOUND", "SYNTHESIZED DRUMS: ONE DRUM, THE NOTE TUNING IT, OR KIT: THE NOTE PICKS THE DRUM (C KICK, D SNARE, "
              "D# CLAP, F# HAT, A# OPEN HAT, F G A TOMS)", {S_ENGINE, S_LEVEL, S_PAN, S_VELO}, PIC_SOUND},
    {"DRUM", "TONE: DARKER OR BRIGHTER. DECAY: HOW LONG IT RINGS", {D_DRUM, D_TUNE, D_DECAY, D_TONE}, PIC_DRUM},
    {"HIT", "SNAP: THE CLICK OR THE NOISE. PUNCH: THE PITCH DROPPING AT THE START", {D_SNAP, D_PUNCH, S_TUNE, N_}, PIC_HIT},
    {"FX", "THE TRACK'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE)", {S_DRIVE, S_CRUSH, S_LOFI, N_}, PIC_FX},
    {"SENDS", "HOW MUCH GOES TO THE SHARED DELAY, REVERB AND CHORUS (GLO > EFFECTS)", {S_DELAY, S_REVERB, S_CHORUS, N_},
     PIC_SENDS},
};

static const spage_t PG_LANE[] = {
    {"DRUM", "THE LANE'S DRUM. TUNE: SEMITONES (A STEP CAN HAVE ITS OWN). DECAY: HOW LONG IT RINGS. TONE: DARKER OR "
             "BRIGHTER", {D_DRUM, D_TUNE, D_DECAY, D_TONE}, PIC_DRUM},
    {"HIT", "SNAP: THE CLICK, THE NOISE, THE FM'S DEPTH. PUNCH: THE PITCH FALLING AT THE START. VELOCITY: HOW MUCH "
            "HARDER HITS ARE LOUDER", {D_SNAP, D_PUNCH, S_VELO, N_}, PIC_HIT},
    {"MIX", "THE LANE'S LEVEL AND PLACE, AND HOW MUCH GOES TO THE SHARED DELAY AND REVERB (GLO > EFFECTS)",
     {S_LEVEL, S_PAN, S_DELAY, S_REVERB}, PIC_SENDS},
    {"FX", "THE LANE'S OWN: DRIVE, CRUSH (FEWER BITS), LO-FI (A LOWER RATE), AND THE CHORUS SEND", {S_DRIVE, S_CRUSH, S_LOFI, S_CHORUS},
     PIC_FX},
};
const spage_t *lane_pages(uint32_t *n) { *n = sizeof PG_LANE / sizeof PG_LANE[0]; return PG_LANE; }

const spage_t *sound_pages(uint32_t engine, uint32_t *n)
{
    if (engine == E_FM) { *n = sizeof PG_FM / sizeof PG_FM[0]; return PG_FM; }
    if (engine == E_DRUMS) { *n = sizeof PG_DRUMS / sizeof PG_DRUMS[0]; return PG_DRUMS; }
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
    default: putn(b, (int32_t)v); break;
    }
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
static const uint8_t DEF_DRUMS[48] = {DR_KICK, 64, 60, 40, 40, 70};

void sound_engine(uint8_t *snd, uint32_t engine)
{
    const uint8_t *d = engine == E_FM ? DEF_FM : engine == E_DRUMS ? DEF_DRUMS : DEF_ANALOG;
    uint32_t i;
    for (i = 0; i < 16u; i++) if (i == S_ENGINE || i == S_PRESET || i == S_TUNE || i == S_FINE || i == S_GLIDE) snd[i] = DEF_COMMON[i];
    snd[S_ENGINE] = (uint8_t)(engine < E_N ? engine : 0u);
    for (i = 16; i < NS; i++) snd[i] = d[i - 16u];
}

/* ---- factory sounds: an engine, and how they differ from its first sound ---- */
typedef struct { const char *name; uint8_t engine; uint8_t set[40]; } preset_t;   /* set: index, value pairs, 0 ends */
#define END 0
static const preset_t PRESETS[] = {
    {"BASS", E_ANALOG, {A_TUNE2, 52, A_MIX, 50, A_SUB, 60, A_CUTOFF, 50, A_RES, 40, A_FENV, 100, A_FD, 45, A_FS, 20,
                        A_AD, 70, A_AS, 90, A_AR, 20, END}},
    {"ACID", E_ANALOG, {A_MIX, 0, A_CUTOFF, 35, A_RES, 105, A_FENV, 115, A_FD, 35, A_FS, 0, A_FR, 20, A_AD, 80, A_AS, 110,
                        A_AR, 10, S_GLIDE, 30, A_FDRIVE, 40, S_DRIVE, 30, END}},
    {"PAD", E_ANALOG, {A_WAVE2, 0, A_DETUNE2, 76, A_MIX, 64, A_CUTOFF, 60, A_RES, 20, A_FENV, 76, A_FA, 80, A_FD, 90,
                       A_FS, 80, A_FR, 90, A_AA, 85, A_AD, 90, A_AS, 110, A_AR, 95, A_L1RATE, 30, A_L1CUT, 20,
                       S_CHORUS, 70, S_REVERB, 70, END}},
    {"LEAD", E_ANALOG, {A_WAVE1, 1, A_SHAPE1, 30, A_WAVE2, 0, A_TUNE2, 76, A_MIX, 30, A_CUTOFF, 80, A_RES, 50, A_AD, 70,
                        A_L1RATE, 70, A_L1PITCH, 8, S_GLIDE, 20, S_DELAY, 40, END}},
    {"PLUCK", E_ANALOG, {A_WAVE2, 2, A_MIX, 40, A_CUTOFF, 40, A_RES, 50, A_FENV, 110, A_FD, 40, A_FS, 0, A_AD, 50,
                         A_AS, 0, A_AR, 40, S_REVERB, 40, S_DELAY, 30, END}},
    {"BRASS", E_ANALOG, {A_WAVE2, 0, A_DETUNE2, 70, A_MIX, 50, A_CUTOFF, 50, A_FENV, 100, A_FA, 40, A_FD, 70, A_FS, 60,
                         A_AA, 30, A_AD, 80, A_AS, 100, END}},
    {"SUB", E_ANALOG, {A_WAVE1, 3, A_MIX, 0, A_SUB, 40, A_CUTOFF, 90, A_FENV, 64, A_AD, 60, A_AS, 110, END}},
    {"WOBBLE", E_ANALOG, {A_TUNE2, 52, A_CUTOFF, 40, A_RES, 70, A_L1RATE, 70, A_L1CUT, 90, A_FDRIVE, 50, END}},
    {"E.PIANO", E_FM, {F_ALGO, 3, F_TOUCH, 90, F_OP + 2, 110, F_OP + 3, 80, F_OP + 6, 60, F_OP + 7, 50, F_OP + 10, 100,
                       F_OP + 11, 70, F_OP + 12, 16, F_OP + 14, 30, F_OP + 15, 20, F_AD, 90, F_AS, 40, F_AR, 60,
                       S_CHORUS, 50, END}},
    {"BELL", E_FM, {F_ALGO, 3, F_OP + 2, 120, F_OP + 3, 110, F_OP + 4, 6, F_OP + 6, 70, F_OP + 7, 80, F_OP + 8, 3,
                    F_OP + 10, 90, F_OP + 11, 100, F_OP + 12, 4, F_OP + 14, 60, F_OP + 15, 70, F_AD, 100, F_AS, 0,
                    F_AR, 100, S_REVERB, 60, END}},
    {"FM BASS", E_FM, {F_ALGO, 0, F_FEEDBACK, 30, F_OP + 2, 120, F_OP + 3, 127, F_OP + 6, 80, F_OP + 7, 50,
                       F_OP + 8, 3, F_OP + 10, 40, F_OP + 11, 40, F_OP + 14, 0, F_AD, 60, F_AS, 100, F_AR, 20, END}},
    {"MARIMBA", E_FM, {F_ALGO, 0, F_OP + 2, 110, F_OP + 3, 60, F_OP + 4, 7, F_OP + 6, 60, F_OP + 7, 30, F_OP + 10, 0,
                       F_OP + 14, 0, F_AD, 60, F_AS, 0, F_AR, 50, S_REVERB, 40, END}},
    {"ORGAN", E_FM, {F_ALGO, 7, F_OP + 0, 0, F_OP + 2, 90, F_OP + 3, 127, F_OP + 4, 1, F_OP + 6, 110, F_OP + 7, 127,
                     F_OP + 8, 3, F_OP + 10, 80, F_OP + 11, 127, F_OP + 12, 5, F_OP + 14, 60, F_OP + 15, 127, F_AA, 5,
                     F_AS, 120, F_AR, 20, F_VIB, 10, S_CHORUS, 60, END}},
    {"METAL", E_FM, {F_ALGO, 1, F_FEEDBACK, 80, F_OP + 4, 2, F_OP + 6, 100, F_OP + 8, 4, F_OP + 10, 90, F_OP + 12, 6,
                     F_OP + 14, 80, F_AD, 70, F_AS, 20, END}},
    {"GLASS", E_FM, {F_ALGO, 4, F_OP + 2, 100, F_OP + 4, 3, F_OP + 6, 80, F_OP + 7, 100, F_OP + 8, 5, F_OP + 10, 60,
                     F_OP + 12, 10, F_OP + 14, 50, F_AD, 100, F_AS, 30, F_AR, 90, S_REVERB, 70, S_DELAY, 30, END}},
    {"CLAV", E_FM, {F_ALGO, 0, F_FEEDBACK, 40, F_OP + 6, 90, F_OP + 7, 40, F_OP + 4, 5, F_AD, 40, F_AS, 0, F_AR, 20, END}},
    {"KICK 808", E_DRUMS, {D_DRUM, DR_KICK, D_DECAY, 90, D_TONE, 20, D_SNAP, 20, D_PUNCH, 60, END}},
    {"KICK 909", E_DRUMS, {D_DRUM, DR_KICK, D_DECAY, 55, D_TONE, 70, D_SNAP, 80, D_PUNCH, 90, S_DRIVE, 40, END}},
    {"SNARE", E_DRUMS, {D_DRUM, DR_SNARE, D_DECAY, 50, D_TONE, 70, D_SNAP, 90, END}},
    {"CLAP", E_DRUMS, {D_DRUM, DR_CLAP, D_DECAY, 50, D_TONE, 50, S_REVERB, 30, END}},
    {"CLOSED HAT", E_DRUMS, {D_DRUM, DR_HAT, D_DECAY, 20, D_TONE, 80, END}},
    {"OPEN HAT", E_DRUMS, {D_DRUM, DR_HAT, D_DECAY, 75, D_TONE, 80, END}},
    {"TOM", E_DRUMS, {D_DRUM, DR_TOM, D_DECAY, 60, D_PUNCH, 60, S_REVERB, 30, END}},
    {"KIT", E_DRUMS, {D_DRUM, DR_KIT, END}},
};
#define NPRESET (sizeof PRESETS / sizeof PRESETS[0])

uint32_t sound_npresets(void) { return NPRESET; }
const char *sound_preset_name(uint32_t i) { return PRESETS[i % NPRESET].name; }

void sound_preset(uint8_t *snd, uint32_t i)
{
    const preset_t *p = &PRESETS[i % NPRESET];
    uint32_t k;
    for (k = 0; k < 16u; k++) snd[k] = DEF_COMMON[k];
    sound_engine(snd, p->engine);
    for (k = 0; k + 1u < sizeof p->set && p->set[k]; k += 2u) if (p->set[k] < NS) snd[p->set[k]] = p->set[k + 1u];
    snd[S_PRESET] = (uint8_t)(i % NPRESET + 1u);
}

uint32_t sound_preset_of(const char *name)
{
    uint32_t i, j;
    for (i = 0; i < NPRESET; i++) {
        for (j = 0; name[j] && name[j] == PRESETS[i].name[j]; j++) {}
        if (!name[j] && !PRESETS[i].name[j]) return i;
    }
    return 0;
}

/* ---- the drum machine's kits: each lane's drum, its knobs and its mix ---- */
enum { KL_DRUM, KL_TUNE, KL_DECAY, KL_TONE, KL_SNAP, KL_PUNCH, KL_LEVEL, KL_PAN, KL_DELAY, KL_REVERB, KL_DRIVE, KL_CRUSH, KL_LOFI, KL_N };
static const uint8_t KL_TO[KL_N] = {D_DRUM, D_TUNE, D_DECAY, D_TONE, D_SNAP, D_PUNCH, S_LEVEL, S_PAN, S_DELAY, S_REVERB, S_DRIVE,
                                    S_CRUSH, S_LOFI};
typedef struct { const char *name; uint8_t lane[NLANE][KL_N]; } kit_t;
static const kit_t KITS[] = {
    {"808 KIT", {{DR_KICK, 64, 95, 15, 15, 55, 112, 64, 0, 4, 0, 0, 0},     {DR_SNARE, 66, 45, 60, 80, 20, 92, 64, 0, 22, 0, 0, 0},
                 {DR_CLAP, 64, 55, 50, 0, 0, 88, 70, 0, 30, 0, 0, 0},       {DR_HAT, 64, 18, 85, 30, 0, 80, 76, 0, 6, 0, 0, 0},
                 {DR_OHAT, 64, 72, 85, 30, 0, 74, 76, 0, 10, 0, 0, 0},     {DR_TOM, 60, 72, 30, 30, 50, 95, 52, 0, 20, 0, 0, 0},
                 {DR_TOM, 71, 62, 30, 30, 50, 90, 80, 0, 20, 0, 0, 0},     {DR_RIM, 64, 40, 60, 50, 0, 84, 58, 0, 12, 0, 0, 0}}},
    {"909 KIT", {{DR_KICK, 64, 55, 70, 80, 90, 112, 64, 0, 4, 40, 0, 0},    {DR_SNARE, 68, 50, 80, 100, 30, 95, 64, 0, 18, 10, 0, 0},
                 {DR_CLAP, 64, 50, 60, 0, 0, 90, 58, 0, 24, 0, 0, 0},       {DR_HAT, 64, 14, 100, 70, 0, 78, 74, 0, 4, 0, 0, 0},
                 {DR_OHAT, 64, 66, 100, 70, 0, 72, 74, 0, 8, 0, 0, 0},     {DR_TOM, 62, 60, 50, 40, 60, 92, 50, 0, 14, 0, 0, 0},
                 {DR_TOM, 69, 52, 50, 40, 60, 88, 78, 0, 14, 0, 0, 0},     {DR_CYMBAL, 64, 100, 70, 60, 0, 66, 84, 0, 16, 0, 0, 0}}},
    {"IDM KIT", {{DR_KICK, 58, 45, 40, 50, 100, 112, 64, 0, 0, 30, 0, 0},   {DR_SNARE, 72, 30, 100, 110, 50, 88, 64, 18, 20, 0, 40, 0},
                 {DR_BLIP, 64, 30, 40, 70, 40, 82, 40, 40, 30, 0, 0, 0},    {DR_HAT, 66, 10, 110, 90, 0, 76, 88, 10, 0, 0, 30, 0},
                 {DR_OHAT, 60, 50, 90, 40, 0, 68, 36, 20, 20, 0, 0, 0},     {DR_METAL, 64, 55, 60, 30, 40, 76, 70, 30, 40, 0, 0, 0},
                 {DR_BLIP, 76, 18, 90, 110, 80, 74, 90, 50, 20, 0, 0, 0},   {DR_RIM, 70, 28, 80, 80, 0, 80, 30, 60, 10, 0, 0, 0}}},
    {"LO-FI KIT", {{DR_KICK, 62, 80, 30, 30, 60, 112, 64, 0, 8, 30, 70, 30}, {DR_SNARE, 64, 45, 50, 90, 20, 92, 64, 0, 24, 0, 80, 40},
                   {DR_CLAP, 62, 55, 40, 0, 0, 88, 60, 0, 30, 0, 70, 50},    {DR_HAT, 64, 20, 70, 40, 0, 78, 72, 0, 8, 0, 90, 60},
                   {DR_OHAT, 64, 66, 70, 40, 0, 72, 72, 0, 12, 0, 90, 60},  {DR_TOM, 60, 66, 30, 20, 50, 92, 54, 0, 24, 20, 70, 30},
                   {DR_COWBELL, 64, 50, 50, 0, 0, 74, 80, 10, 16, 0, 60, 40}, {DR_CYMBAL, 64, 90, 50, 50, 0, 66, 48, 0, 30, 0, 90, 70}}},
};
#define NKITS (sizeof KITS / sizeof KITS[0])
uint32_t kit_count(void) { return NKITS; }
const char *kit_name(uint32_t k) { return KITS[k % NKITS].name; }
void kit_sound(uint32_t k, uint32_t lane, uint8_t *snd)
{
    const uint8_t *l = KITS[k % NKITS].lane[lane % NLANE];
    uint32_t i;
    for (i = 0; i < 16u; i++) snd[i] = DEF_COMMON[i];
    sound_engine(snd, E_DRUMS);
    for (i = 0; i < KL_N; i++) snd[KL_TO[i]] = l[i];
    snd[S_PRESET] = 0;
}
const uint8_t LANE_GM[NLANE] = {36, 38, 39, 42, 46, 45, 50, 37};   /* kick, snare, clap, closed hat, open hat, low tom, high tom, rim */
uint32_t lane_of_note(uint32_t note)
{
    uint32_t l;
    for (l = 0; l < NLANE; l++) if (LANE_GM[l] == note) return l;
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

/* ---- a sound saved before (one subtractive voice, 20 knobs: saw, pulse, sub, noise; width, its LFO, the sub's
 * octave, level; cutoff, resonance, envelope, keyboard; attack, decay, sustain, release; LFO rate, LFO to the
 * filter, glide, amp on the gate) ---- */
enum { O_SAW, O_PULSE, O_SUB, O_NOISE, O_PW, O_PWM, O_SUBOCT, O_LEVEL, O_CUT, O_RES, O_ENV, O_KEY, O_A, O_D, O_S, O_R,
       O_LRATE, O_LFLT, O_GLIDE, O_VCA, O_N };

void sound_from_old(const uint8_t *old, uint8_t *snd)
{
    uint32_t i, sw = old[O_SAW], pu = old[O_PULSE];
    for (i = 0; i < 16u; i++) snd[i] = DEF_COMMON[i];
    sound_engine(snd, E_ANALOG);
    snd[A_WAVE1] = 0; snd[A_WAVE2] = 1; snd[A_TUNE2] = 64; snd[A_DETUNE2] = 64;
    snd[A_MIX] = (uint8_t)(sw + pu ? pu * 127u / (sw + pu) : 0u);
    snd[A_SHAPE2] = old[O_PW]; snd[A_L2SHAPE] = old[O_PWM]; snd[A_L2RATE] = old[O_LRATE];
    snd[A_SUB] = old[O_SUB]; snd[A_NOISE] = old[O_NOISE]; snd[S_LEVEL] = old[O_LEVEL];
    snd[A_FTYPE] = 1; snd[A_CUTOFF] = old[O_CUT]; snd[A_RES] = old[O_RES]; snd[A_FENV] = (uint8_t)(64u + old[O_ENV] / 2u);
    snd[A_KEY] = old[O_KEY];
    snd[A_FA] = snd[A_AA] = old[O_A]; snd[A_FD] = snd[A_AD] = old[O_D]; snd[A_FS] = snd[A_AS] = old[O_S];
    snd[A_FR] = snd[A_AR] = old[O_R];
    if (old[O_VCA] >= 64u) { snd[A_AA] = 0; snd[A_AS] = 127; snd[A_AR] = 5; }
    snd[A_L1RATE] = old[O_LRATE]; snd[A_L1CUT] = (uint8_t)(old[O_LFLT] * 36u / 48u); snd[S_GLIDE] = old[O_GLIDE];
    for (i = 0; i < NS; i++) if (snd[i] > 127u) snd[i] = 127u;
}

uint32_t sound_old_param(uint32_t p)
{
    static const uint8_t MAP[O_N] = {A_MIX, A_MIX, A_SUB, A_NOISE, A_SHAPE2, A_L2SHAPE, A_SUB, S_LEVEL, A_CUTOFF, A_RES,
                                     A_FENV, A_KEY, A_AA, A_AD, A_AS, A_AR, A_L1RATE, A_L1CUT, S_GLIDE, A_AS};
    return p < O_N ? MAP[p] : A_CUTOFF;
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
