/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's modules: what each rhythm, pitch and FX module is (its knobs, in oss.h's mod_info_t) and does.
 *
 * Rhythm modules say whether a step plays; pitch modules give its note; FX turn the note into notes. A module keeps
 * what it must remember in its slot (saved with the set): bits[] (a rhythm's FLIP mask, or its dice) and notes[]
 * (a pitch module's notes; any module's own bytes). What it only needs while playing lives here, per track.
 * Everything runs in the audio interrupt, once per step; the knobs are read as played (knob_of: routes and macros). */
#include "oss_eng.h"

/* ---- names ---- */
static const uint16_t SCALE_MASK[NSCALE] = {        /* bit d: degree d (semitones above the root) is in */
    0x0FFF, 0x0AB5, 0x05AD, 0x06AD, 0x05AB, 0x0AD5, 0x06B5, 0x0295, 0x04A9, 0x04E9, 0x09AD, 0x0AAD, 0x056B, 0x05B3,
    0x09CD, 0x09B3, 0x06D5, 0x0555,                     /* HUNGARIAN MINOR (0 2 3 6 7 8 11), DOUBLE HARMONIC (0 1 4 5 7 8 11),
                                                         * LYDIAN DOMINANT (0 2 4 6 7 9 10), WHOLE TONE */
    0x018D, 0x028D, 0x04A3, 0x018B,                     /* HIRAJOSHI (0 2 3 7 8), KUMOI (0 2 3 7 9), IN SEN (0 1 5 7 10),
                                                         * PELOG (0 1 3 7 8, as twelve notes come nearest) */
};
const char *const SCALE_NAME[NSCALE] = {
    "CHROMATIC", "MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "MAJOR PENTATONIC", "MINOR PENTATONIC", "BLUES",
    "HARMONIC MINOR", "MELODIC MINOR", "LOCRIAN", "PHRYGIAN DOMINANT",
    "HUNGARIAN MINOR", "DOUBLE HARMONIC", "LYDIAN DOMINANT", "WHOLE TONE", "HIRAJOSHI", "KUMOI", "IN SEN", "PELOG",
};
enum { MO_CHROM, MO_MAJOR, MO_MINOR, MO_DORIAN, MO_PHRYG, MO_LYDIAN, MO_MIXO, MO_MPENT, MO_NPENT, MO_BLUES, MO_HARM, MO_MEL,
       MO_LOCRIAN, MO_PDOM, MO_HUNG, MO_DHARM, MO_LYDDOM, MO_WHOLE, MO_HIRA, MO_KUMOI, MO_INSEN, MO_PELOG };
/* how the moods are kin: the relative (the same notes, another home: its mood, how far up its root), the parallel (the
 * same home), and the modes from dark to bright, each one note raised (past LYDIAN: LOCRIAN a semitone up; the others
 * step from the mode they come nearest) */
static const uint8_t REL[NSCALE][2] = {{MO_CHROM, 0}, {MO_MINOR, 9}, {MO_MAJOR, 3}, {MO_LYDIAN, 3}, {MO_MIXO, 3}, {MO_DORIAN, 9},
                                       {MO_PHRYG, 9}, {MO_NPENT, 9}, {MO_MPENT, 3}, {MO_MPENT, 3}, {MO_PDOM, 7}, {MO_MAJOR, 3},
                                       {MO_MAJOR, 1}, {MO_HARM, 5}, {MO_DHARM, 7}, {MO_HUNG, 5}, {MO_MEL, 7}, {MO_WHOLE, 2},
                                       {MO_HIRA, 0}, {MO_KUMOI, 0}, {MO_INSEN, 0}, {MO_PELOG, 0}};
static const uint8_t PAR[NSCALE] = {MO_CHROM, MO_MINOR, MO_MAJOR, MO_MIXO, MO_PDOM, MO_DORIAN, MO_DORIAN, MO_NPENT, MO_MPENT,
                                    MO_MPENT, MO_MAJOR, MO_MAJOR, MO_MAJOR, MO_PHRYG, MO_DHARM, MO_HUNG, MO_DORIAN, MO_WHOLE,
                                    MO_MPENT, MO_MPENT, MO_MPENT, MO_MPENT};
static const uint8_t LADDER[7] = {MO_LOCRIAN, MO_PHRYG, MO_MINOR, MO_DORIAN, MO_MIXO, MO_MAJOR, MO_LYDIAN};
static const uint8_t UP_OFF[NSCALE] = {MO_CHROM, 0, 0, 0, 0, 0, 0, MO_LYDIAN, MO_DORIAN, MO_DORIAN, MO_MEL, MO_MAJOR, 0, MO_MIXO,
                                       MO_MEL, MO_MAJOR, MO_LYDIAN, MO_LYDIAN, MO_KUMOI, MO_MPENT, MO_NPENT, MO_HIRA};
static const uint8_t DN_OFF[NSCALE] = {MO_CHROM, 0, 0, 0, 0, 0, 0, MO_MIXO, MO_PHRYG, MO_PHRYG, MO_MINOR, MO_HARM, 0, MO_PHRYG,
                                       MO_HARM, MO_PDOM, MO_MIXO, MO_MIXO, MO_PELOG, MO_HIRA, MO_PHRYG, MO_PHRYG};
const char *const KY_NAME[KY_N] = {"FREE", "THE KEY", "THE CHORD", "BRIGHTER", "DARKER", "PARALLEL", "PENTATONIC"};
const char *const WD_NAME[WD_N] = {"FIFTHS", "FOURTHS", "STEP UP", "STEP DOWN", "RANDOM", "RELATIVE", "PARALLEL", "BRIGHTER",
                                   "DARKER", "MEDIANTS", "NEAR HOME"};

static void mood_step(uint32_t *root, uint32_t *mood, int up)   /* a mode one note brighter (or darker) */
{
    uint32_t m = *mood % NSCALE, i;
    for (i = 0; i < 7u; i++) if (LADDER[i] == m) break;
    if (i == 7u) { *mood = up ? UP_OFF[m] : DN_OFF[m]; return; }   /* (not one of the seven: to its nearest) */
    if (up && i == 6u) { *mood = LADDER[0]; *root = (*root + 1u) % 12u; }   /* (C LYDIAN, C raised: C# LOCRIAN) */
    else if (!up && i == 0u) { *mood = LADDER[6]; *root = (*root + 11u) % 12u; }
    else *mood = LADDER[up ? i + 1u : i - 1u];
}

uint32_t pcs_of(uint32_t root, uint32_t mood)
{
    uint32_t m = SCALE_MASK[mood % NSCALE], i, out = 0;
    for (i = 0; i < 12u; i++) if (m >> i & 1u) out |= 1u << ((i + root) % 12u);
    return out;
}

uint32_t pcs_pent(uint32_t root, uint32_t mood)         /* the key's notes, those a half step above another gone (but the
                                                         * root, third and fifth: then the one below goes) */
{
    uint32_t m = SCALE_MASK[mood % NSCALE], keep, out, i;
    if (mood % NSCALE == MO_CHROM) m = SCALE_MASK[MO_MPENT];
    keep = 1u | (m & 16u ? 16u : m & 8u ? 8u : 0u) | (m & 128u ? 128u : m & 64u ? 64u : 256u);
    out = m;
    for (i = 0; i < 12u; i++) {
        uint32_t hi = (i + 1u) % 12u;
        if (!(m >> i & 1u) || !(m >> hi & 1u)) continue;
        if (keep >> hi & 1u) out &= ~(1u << i); else out &= ~(1u << hi);
    }
    root %= 12u;
    return (out << root | out >> (12u - root)) & 0xFFFu;
}

uint32_t lock_of(uint32_t lock, uint32_t root, uint32_t mood, uint32_t *r2, uint32_t *m2)
{
    root %= 12u; mood %= NSCALE;
    switch (lock) {
    case KY_BRIGHTER: mood_step(&root, &mood, 1); break;
    case KY_DARKER: mood_step(&root, &mood, 0); break;
    case KY_PARALLEL: mood = PAR[mood]; break;
    default: break;
    }
    *r2 = root; *m2 = mood;
    return lock == KY_PENT ? pcs_pent(root, mood) : pcs_of(root, mood);
}

void key_walk_to(uint32_t *root, uint32_t *mood, uint32_t dir, uint32_t home_r, uint32_t home_m, uint32_t r)
{
    static const uint8_t BY[5] = {7, 5, 2, 10, 0}, MED[4] = {3, 4, 8, 9};
    int home = *root == home_r && *mood == home_m;
    switch (dir) {
    case WD_RELATIVE:                                   /* there and back: home and its relative */
        if (home) { *root = (home_r + REL[home_m][1]) % 12u; *mood = REL[home_m][0]; } else { *root = home_r; *mood = home_m; }
        break;
    case WD_PARALLEL:
        if (home) *mood = PAR[home_m]; else { *root = home_r; *mood = home_m; }
        break;
    case WD_BRIGHTER: mood_step(root, mood, 1); break;
    case WD_DARKER: mood_step(root, mood, 0); break;
    case WD_MEDIANTS: *root = (*root + MED[r % 4u]) % 12u; break;   /* (the root a third away, the mood kept) */
    case WD_NEAR:                                       /* a key one sharp or flat from home, or its relative; or home */
        if (!home && (r & 1u)) { *root = home_r; *mood = home_m; break; }
        r >>= 1;
        *root = (home_r + (r % 3u == 1u ? 7u : r % 3u == 2u ? 5u : 0u)) % 12u; *mood = home_m;
        if ((r / 3u) % 2u || r % 3u == 0u) { uint32_t m = *mood; *root = (*root + REL[m][1]) % 12u; *mood = REL[m][0]; }
        break;
    default: *root = (*root + (dir >= WD_RANDOM ? 1u + r % 11u : BY[dir])) % 12u; break;
    }
}
const char *const ROOT_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const RULE_NAME[8] = {"A:B", "NOT A:B", "FIRST", "NOT FIRST", "FILL", "NOT FILL", "AFTER YES", "AFTER NO"};
static const char *const WHERE_NAME[7] = {"ALL STEPS", "ODD", "EVEN", "ON BEAT", "OFF BEAT", "EARLY", "LATE"};
static const char *const CLIMB_NAME[3] = {"WRAP", "FOLD", "HOLD"};
static const char *const PATH_NAME[5] = {"FORWARD", "BACKWARD", "PINGPONG", "RANDOM", "WANDER"};
static const char *const EVERY_NAME[17] = {"FIXED", "1 PASS", "2 PASSES", "3 PASSES", "4 PASSES", "5 PASSES", "6 PASSES",
                                           "7 PASSES", "8 PASSES", "9 PASSES", "10 PASSES", "11 PASSES", "12 PASSES",
                                           "13 PASSES", "14 PASSES", "15 PASSES", "16 PASSES"};
static const char *const MIRROR_NAME[3] = {"INVERT", "BACKWARDS", "BOTH"};
static const char *const CKEEP_NAME[4] = {"NONE", "ACCENTS", "THE ONE", "BEATS"};   /* (CHANCE: notes never dropped) */
static const char *const ROUND_NAME[3] = {"NEAREST", "UP", "DOWN"};
static const char *const OUTSIDE_NAME[2] = {"PULL", "DROP"};
static const char *const AXFROM_NAME[3] = {"FIXED", "FIRST", "THE KEY"};
static const char *const MWHICH_NAME[3] = {"ALL", "LAST HALF", "ALTERNATE"};
static const char *const ONTIME_NAME[3] = {"OFF", "ACCENTS", "THE BEATS"};
static const char *const GON_NAME[4] = {"ALL", "ACCENTS", "BEATS", "OFFBEATS"};   /* (GRACE: which notes) */
static const char *const SKEEP_NAME[3] = {"NONE", "THE ONE", "THE BEATS"};
static const char *const CWHERE_NAME[3] = {"ALL", "JUST BEFORE", "JUST AFTER"};
static const char *const KWHEN_NAME[3] = {"NOTE", "BEAT", "BAR"};
static const char *const PHSHAPE_NAME[3] = {"AND BACK", "ONE WAY", "WANDER"};
static const char *const FLIP_NAME[4] = {"NONE", "ACROSS", "UP-DOWN", "BOTH"};
static const char *const CURVE_NAME[4] = {"EVEN", "FASTER", "SLOWER", "FADING"};
static const char *const TIME_NAME[6] = {"1/4 STEP", "1/2 STEP", "1 STEP", "2 STEPS", "3 STEPS", "4 STEPS"};
static const uint16_t TIME_TICKS[6] = {12, 24, 48, 96, 144, 192};
static const char *const ARP_NAME[8] = {"UP", "DOWN", "UP DOWN", "RANDOM", "AS PLAYED", "CONVERGE", "THUMB", "WALK"};
static const char *const RATE_NAME[11] = {"1 A HIT", "2 A HIT", "3 A HIT", "4 A HIT", "1/32", "1/16 TRIPLET", "1/16",
                                          "1/8 TRIPLET", "1/8", "1/4", "1/2"};
static const char *const ARPSRC_NAME[11] = {"THE STEP", "THE CHORD", "THE KEYS", "TRACK 1", "TRACK 2", "TRACK 3", "TRACK 4",
                                            "TRACK 5", "TRACK 6", "TRACK 7", "TRACK 8"};
static const char *const LISSRC_NAME[11] = {"THE KEYS", "MIDI", "ALL TRACKS", "TRACK 1", "TRACK 2", "TRACK 3", "TRACK 4",
                                            "TRACK 5", "TRACK 6", "TRACK 7", "TRACK 8"};
static const char *const VOICE_NAME[4] = {"LOWEST", "SECOND", "THIRD", "HIGHEST"};
static const char *const BASS_NAME[4] = {"ROOT", "ROOT FIFTH", "OCTAVES", "WALKING"};
static const char *const MOTIF_NAME[5] = {"A A' B A", "A A' A'' B", "A B A B", "A A B A'", "A B A' B'"};
static const char *const CONTRAST_NAME[3] = {"UPSIDE DOWN", "BACKWARDS", "BOTH"};
static const char *const GROOVE_NAME[12] = {"54%", "58%", "62%", "66%", "71%", "TRIPLETS", "LAID BACK", "LOOSE",
                                            "8TH SWING", "LAZY", "DRAG", "BROKEN"};
#define GROOVE_HI 11
static const char *const REELS_NAME[4] = {"ALL", "NO PITCH", "NO TIME", "NO FEEL"};
static const char *const PRIZE_NAME[3] = {"RISING", "A ROLL", "AN OCTAVE"};
static const char *const MWHERE_NAME[3] = {"ALWAYS", "IN RESTS", "ON NOTES"};
static const char *const GWHERE_NAME[3] = {"ALL", "OFFBEATS", "JUST BEFORE"};
static const char *const GNOTE_NAME[4] = {"LAST", "NEXT", "NEIGHBOUR", "THE ROOT"};
static const char *const HEARS_NAME[2] = {"THAT ONE", "ALL"};
static const char *const EORDER_NAME[4] = {"SAME", "RANDOM", "FROM THE END", "SOFTEST"};
static const char *const STOPS_NAME[4] = {"NEVER", "4 BARS", "8 BARS", "16 BARS"};
static const char *const FONLY_NAME[3] = {"ALL", "ACCENTS", "LOUD"};
static const char *const FVEL_NAME[2] = {"THEIRS", "OWN"};
static const char *const RWHERE_NAME[2] = {"QUIET", "ALWAYS"};
static const char *const APLAY_NAME[3] = {"LIGHTS", "DARKENS", "BOTH"};
static const char *const ARULE_NAME[4] = {"LANGTON", "LLR", "RLR", "LRRL"};
static const char *const QSNAP_NAME[3] = {"OFF", "8THS", "BEATS"};
static const char *const WRAP_NAME[2] = {"JOINED", "WALLED"};
static const char *const TWALLS_NAME[3] = {"BOTH", "LEFT", "RIGHT"};
static const char *const TVEL_NAME[2] = {"EVEN", "BY SPEED"};
static const char *const CSPEED_NAME[3] = {"ONE BAR", "TWO BARS", "HALF A BAR"};
static const char *const VCHANGE_NAME[2] = {"EACH CHORD", "AT THE BAR"};
static const char *const SORDER_NAME[4] = {"FORWARD", "BACKWARD", "PINGPONG", "RANDOM"};
static const char *const APPROACH_NAME[3] = {"BELOW", "ABOVE", "EITHER"};
static const char *const DIST_NAME[3] = {"NEAR", "AN OCTAVE", "TWO OCTAVES"};
static const char *const CHOLD_NAME[3] = {"EACH STEP", "2 STEPS", "4 STEPS"};
static const char *const BSPEED_NAME[4] = {"AS IT IS", "HALF", "DOUBLE", "FOUR TIMES"};
static const char *const BSNAP_NAME[3] = {"OFF", "16THS", "32NDS"};
static const char *const TACC_NAME[3] = {"FIRST", "NONE", "EVERY OTHER"};
#ifdef RECESS
static const char *const CROSS2_NAME[3] = {"A CUT", "HALF AND HALF", "STEP BY STEP"};
static const char *const WWAY_NAME[3] = {"EITHER", "LATER", "EARLIER"};
#endif
static const char *const EDGES_NAME[2] = {"BOUNCE", "WRAP"};
static const char *const OTHER_NAME[3] = {"DROPPED", "SOFTER", "AN OCTAVE DOWN"};
static const char *const BEATS_NAME[3] = {"ALL", "ON BEAT", "OFF BEAT"};
static const char *const HOCT_NAME[3] = {"AS IT IS", "UP", "DOWN"};
#ifdef RECESS
static const char *const FSPEED_NAME[3] = {"16THS", "32NDS", "TRIPLETS"};
static const char *const RWHICH_NAME[3] = {"AT RANDOM", "THE OLDEST", "BEFORE LAST"};
static const char *const FWAY_NAME[3] = {"LATER", "EARLIER", "EITHER"};
static const char *const TWHERE_NAME[3] = {"ANYWHERE", "ON THE BEAT", "OFF IT"};
#endif
static const char *const RATCH_NAME[3] = {"1 2 4 8", "1 2 4", "NONE"};
static const char *const EWHICH_NAME[2] = {"ALL", "ACCENTS"};
static const char *const GREAD_NAME[3] = {"FORWARD", "BACKWARD", "PINGPONG"};
static const char *const LCHANGE_NAME[3] = {"AT ONCE", "ON THE BEAT", "ON THE BAR"};
static const char *const LBASS_NAME[2] = {"THE ROOT", "LOWEST"};
static const char *const RATIO_NAME[4] = {"GOLDEN", "SILVER", "BRONZE", "ROOT 2"};
static const char *const BGHOST_NAME[4] = {"AS WRITTEN", "FEWER", "NONE", "MORE"};
static const char *const BKSPEED_NAME[3] = {"AS IT IS", "HALF TIME", "DOUBLE TIME"};
static const char *const SPLAYS_NAME[3] = {"ALL", "HEAD ONLY", "NO FOOD"};
static const char *const CLEARS_NAME[3] = {"16THS", "AN ACCENT", "A REST"};
static const char *const SIDES_NAME[3] = {"BOTH", "LEFT", "RIGHT"};
static const char *const GRACE_NAME[4] = {"FLAM", "DRAG", "ABOVE", "BELOW"};
static const char *const STRUM_NAME[4] = {"UP", "DOWN", "BOTH WAYS", "RANDOM"};
#ifdef RECESS
static const char *const SHUFFLE_NAME[5] = {"PAIRS", "BEATS", "HALVES", "RANDOM", "CHOP"};
#define SHUFFLE_HI 4
#else
static const char *const SHUFFLE_NAME[4] = {"PAIRS", "BEATS", "HALVES", "RANDOM"};
#define SHUFFLE_HI 3
#endif
static const char *const CONNECT_NAME[4] = {"LINE", "FROM BELOW", "FROM ABOVE", "REPEAT"};
static const char *const SHAPE_NAME[8] = {"RISE", "FALL", "ARCH", "WAVE", "BEATS", "RANDOM", "OFFBEATS", "SWELL"};
static const char *const ROOTKEY_NAME[13] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "THE KEY"};
static const char *const SCALEKEY_NAME[NSCALE + 2u] = {   /* (SCALE's: the first 14, THE KEY, THE CHORD, then the new ones:
                                                         * a set keeps its numbers) */
    "CHROMATIC", "MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "MAJOR PENTATONIC", "MINOR PENTATONIC", "BLUES",
    "HARMONIC MINOR", "MELODIC MINOR", "LOCRIAN", "PHRYGIAN DOMINANT", "THE KEY", "THE CHORD",
    "HUNGARIAN MINOR", "DOUBLE HARMONIC", "LYDIAN DOMINANT", "WHOLE TONE", "HIRAJOSHI", "KUMOI", "IN SEN", "PELOG",
};
static uint32_t sc_mood(uint32_t sc) { return sc < SC_THEKEY ? sc : sc - 2u; }   /* a SCALE knob's mood (not THE KEY, THE CHORD) */
/* the progressions: the key's degrees 1-7 (in a minor key VI is its own, A flat in C minor); B(n): a borrowed major chord n
 * semitones over the key's root, as WRITTEN's outside the key */
#define B(n) (16u + (n))
typedef struct { uint8_t n, deg[12]; } prog_t;
static const prog_t PROG[NPROG] = {
    {4, {1, 5, 6, 4}}, {4, {1, 4, 5, 1}}, {4, {6, 4, 1, 5}}, {4, {1, 6, 4, 5}},
    {4, {2, 5, 1, 1}}, {4, {1, 4, 1, 5}}, {4, {1, 5, 4, 5}}, {3, {1, 3, 4}},
    /* (after WRITTEN and THE CHORD: a set keeps its numbers) pop and rock */
    {4, {1, 4, 6, 5}}, {4, {6, 5, 4, 5}}, {4, {6, 4, 5, 1}}, {4, {4, 1, 5, 6}}, {4, {1, 3, 6, 4}}, {3, {4, 5, 6}},
    {4, {4, 5, 3, 6}},                                  /* ROYAL ROAD (J-pop) */
    {8, {1, 5, 6, 3, 4, 1, 4, 5}},                      /* CANON (Pachelbel's) */
    /* turnarounds and jazz */
    {4, {1, 6, 2, 5}}, {4, {3, 6, 2, 5}}, {4, {2, 5, 1, 6}}, {4, {6, 2, 5, 1}},
    {8, {1, 4, 7, 3, 6, 2, 5, 1}},                      /* CIRCLE: down by fifths through the key */
    {12, {1, 1, 1, 1, 4, 4, 1, 1, 5, 4, 1, 5}},         /* BLUES 12 */
    /* two chords, for loops */
    {2, {1, 4}}, {2, {1, 6}}, {2, {2, 5}}, {2, {1, 7}}, {2, {1, 2}},
    /* minor and modal */
    {4, {1, 6, 3, 7}}, {4, {1, 7, 6, 7}}, {4, {1, 6, 7, 1}}, {3, {6, 7, 1}}, {4, {1, 7, 6, 5}},
    {4, {1, 7, 6, B(7)}},                               /* ANDALUSIA: i VII VI V (its V major) */
    {2, {1, B(5)}},                                     /* DORIAN: i IV (IV major) */
    {2, {1, B(2)}},                                     /* LYDIAN: I II (II major) */
    /* borrowed */
    {3, {1, B(10), 4}},                                 /* MIXO ROCK: I bVII IV */
    {4, {1, B(8), B(10), 1}},                           /* MARIO: I bVI bVII I */
    {4, {1, B(8), B(3), B(10)}},                        /* EPIC: I bVI bIII bVII */
    {3, {4, B(10), 1}},                                 /* BACKDOOR: IV bVII I */
    {3, {4, B(4), 6}},                                  /* IV III VI (III major: neo soul) */
};
#undef B
static const char *const PROG_NAME[NPROG + 2u] = {"I V VI IV", "I IV V I", "VI IV I V", "I VI IV V", "II V I I", "I IV I V",
    "I V IV V", "I III IV", "WRITTEN", "THE CHORD",
    "I IV VI V", "VI V IV V", "VI IV V I", "IV I V VI", "I III VI IV", "IV V VI", "ROYAL ROAD", "CANON",
    "I VI II V", "III VI II V", "II V I VI", "VI II V I", "CIRCLE", "BLUES 12",
    "I IV", "I VI", "II V", "I VII", "I II",
    "I VI III VII", "I VII VI VII", "I VI VII I", "VI VII I", "I VII VI V", "ANDALUSIA", "DORIAN", "LYDIAN",
    "MIXO ROCK", "MARIO", "EPIC", "BACKDOOR", "IV III VI"};
static const prog_t *prog_of(uint32_t pv)               /* a PROGRESS's degrees (WRITTEN, THE CHORD: none) */
{
    return pv < PG_WRITTEN ? &PROG[pv] : pv > PG_THECHORD && pv - 2u < NPROG ? &PROG[pv - 2u] : &PROG[0];
}
static const char *const CTYPE_NAME[CT_N] = {"TRIADS", "SEVENTHS", "SUS 2", "SUS 4", "ADD 9"};
static const char *const TONES_NAME[6] = {"ROOT", "THIRD", "FIFTH", "IN TURN", "ALL", "SEVENTHS"};
static const char *const VOICING_NAME[3] = {"CLOSE", "OPEN", "SPREAD"};
static const char *const MOVES_NAME[5] = {"P L R", "L R", "P R", "R L P", "RANDOM"};
static const char *const ADD_NAME[7] = {"THIRD", "FIFTH", "SIXTH", "OCTAVE", "TRIAD", "SEVENTH", "THE CHORD"};
static const char *const BELOW_NAME[2] = {"ABOVE", "BELOW"};
static const char *const FORM_NAME[9] = {"AABA", "ABAB", "AAAB", "ABAC", "AABB", "ABCA", "ABCB", "AABC", "ABBA"};
static const char *const RENEW_NAME[4] = {"NEVER", "EACH TIME", "2ND TIME", "4TH TIME"};
static const char *const LIFE_NAME[4] = {"LIFE", "HIGHLIFE", "SEEDS", "DAY NIGHT"};
static const char *const SEED_NAME[2] = {"ONE CELL", "RANDOM"};
static const char *const INST_NAME[4] = {"KICK", "SNARE", "HAT", "ALL"};
static const char *const BYTES_NAME[8] = {"FRACTAL", "STAIRS", "CROWD", "BUZZ", "WAVES", "MELODY", "SPIRAL", "TWIST"};
static const char *const TARGET_R[5] = {"THE STEPS", "OFFBEAT", "STEADY", "SPARSE", "BUSY"};
static const char *const TARGET_P[5] = {"THE NOTES", "RISING", "FALLING", "ARCH", "CALM"};
static const char *const LENGTH_NAME[3] = {"1 BAR", "2 BARS", "4 BARS"};
static const char *const GROW_NAME[4] = {"FIBONACCI", "MORSE", "CANTOR", "BRANCHES"};
static const char *const AXIS_NAME[3] = {"X", "Y", "Z"};
static const char *const XY_NAME[6] = {"COLUMNS", "SNAKE", "DIAGONAL", "SPIRAL", "KNIGHT", "WANDER"};
static const char *const WITH_NAME[2] = {"WITH IT", "AGAINST"};
static const char *const BACK_NAME[4] = {"1 BEAT", "2 BEATS", "1 BAR", "2 BARS"};
static const uint8_t BACK_16[4] = {4, 8, 16, 32};
/* the pickers' order: in groups (EMPTY first; TWELVE last, as passing it frees a KEY). A group starts where its
 * first type is; the names are the screen's */
#ifdef RECESS                                           /* RECESS: its modules (docs/RECESS.md), its own last */
static const uint8_t RH_ORDER[] = {R_NONE, R_STEPS,
    R_EUCLID, R_CLAVE, R_TUPLET, R_SIEVE, R_QUASI, R_FRACTAL, R_MAPS, R_BREAKS, R_MORSE,  R_RANDOM, R_TURING, R_BYTES,
    R_FOLLOW, R_CANON, R_REPLY, R_SHADOW, R_THRESHOLD,  R_LIFE, R_CELLS, R_ANT, R_EVOLVE,  R_BOUNCE, R_TOMBOLA, R_PLANETS,
    R_SNAKE, R_BLOCKS, R_RALLY,  R_BREED, R_SPROUT, R_WANDER, R_STYLE};
static const uint8_t PI_ORDER[] = {P_NONE, P_STEPS, P_RANDOM, P_TURING, P_DRUNK, P_MODULATOR, P_FOLLOW};
static const uint8_t FX_ORDER[] = {F_NONE,
    F_CHANCE, F_SHIFT, F_MUTATE, F_CLIMB, F_MIRROR, F_PEDAL,  F_RULES, F_ERODE, F_FORM, F_BUILD, F_JACKPOT,
    F_PATH, F_ROTATE, F_SHUFFLE, F_XY, F_SPEED,
    F_RATCHET, F_ECHO, F_GRACE, F_ORNAMENT, F_STRUM, F_GHOSTS, F_MERGE, F_REPEAT, F_HOCKET, F_TRADE,
    F_HUMAN, F_DYNAMIC, F_TIDES, F_DUCK, F_GROOVE, F_PHASE, F_WARP, F_ACCENTS,  F_FILL, F_RECALL, F_PREY, F_FLOCK, F_TERRITORY,
    F_CCOUT};
static const struct { uint8_t at; const char *name; } RH_GROUP[] = {{1, "WRITTEN"}, {2, "PATTERNS"}, {11, "CHANCE"},
    {14, "FOLLOWING"}, {19, "GROWING"}, {23, "BOUNCING"}, {26, "GAMES"}, {29, "LIVING"}},
  PI_GROUP[] = {{1, "WRITTEN"}, {2, "CHANCE"}, {6, "FOLLOWING"}},
  FX_GROUP[] = {{1, "NOTES"}, {7, "RULES"}, {12, "ORDER"}, {17, "MORE NOTES"}, {27, "FEEL"}, {35, "DRUMS"}, {40, "MIDI"}};
#define NGROUP(kind) ((kind) == KIND_RH ? 8u : (kind) == KIND_PI ? 3u : 7u)
#else
static const uint8_t RH_ORDER[R_NTYPES] = {R_NONE, R_STEPS,
    R_EUCLID, R_CLAVE, R_TUPLET, R_SIEVE, R_QUASI, R_FRACTAL, R_MAPS, R_BREAKS, R_MORSE,  R_RANDOM, R_TURING, R_BYTES,
    R_FOLLOW, R_CANON, R_REPLY, R_GAPS, R_SHADOW, R_THRESHOLD,  R_LIFE, R_CELLS, R_ANT, R_EVOLVE,  R_BOUNCE, R_TOMBOLA, R_PLANETS,
    R_SNAKE, R_BLOCKS, R_RALLY};
static const uint8_t PI_ORDER[P_NTYPES] = {P_NONE, P_STEPS,
    P_RANDOM, P_TURING, P_DRUNK, P_CHAOS, P_BYTES, P_MODULATOR,  P_FOLLOW, P_CANON, P_REPLY, P_SHADOW, P_LISTEN, P_COUNTER,
    P_CHORDS, P_TONNETZ, P_VOICE, P_BASSIST,  P_MARKOV, P_GROW, P_EVOLVE, P_MOTIF, P_ENDLESS,  P_TUNES, P_CHANGES, P_DIGITS,
    P_SHEPARD, P_TENSION, P_GRAVITY, P_OVERTONE, P_TWELVE};
static const uint8_t FX_ORDER[F_NTYPES] = {F_NONE,
    F_CHANCE, F_SHIFT, F_SCALE, F_MUTATE, F_WEIGHTS, F_CLIMB, F_MIRROR, F_HARMONY, F_TINTIN, F_KEYED, F_PEDAL,  F_RULES, F_ERODE, F_FORM,
    F_BUILD, F_JACKPOT,  F_PATH, F_ROTATE, F_SHUFFLE, F_XY, F_SPEED,
    F_RATCHET, F_ECHO, F_ARP, F_GRACE, F_ORNAMENT, F_STRUM, F_CONNECT, F_GHOSTS, F_MERGE, F_REPEAT, F_HOCKET, F_TRADE, F_BIRDS,
    F_HUMAN, F_DYNAMIC, F_TIDES, F_DUCK, F_GROOVE, F_PHASE, F_WARP, F_WORN, F_ACCENTS,  F_CCOUT};
static const struct { uint8_t at; const char *name; } RH_GROUP[] = {{1, "WRITTEN"}, {2, "PATTERNS"}, {11, "CHANCE"},
    {14, "FOLLOWING"}, {20, "GROWING"}, {24, "BOUNCING"}, {27, "GAMES"}},
  PI_GROUP[] = {{1, "WRITTEN"}, {2, "CHANCE"}, {8, "FOLLOWING"}, {14, "CHORDS"}, {18, "GROWING"}, {23, "FOUND"}, {26, "SHAPES"}},
  FX_GROUP[] = {{1, "NOTES"}, {12, "RULES"}, {17, "ORDER"}, {22, "MORE NOTES"}, {35, "FEEL"}, {44, "MIDI"}};
_Static_assert(sizeof RH_ORDER == R_NTYPES && sizeof PI_ORDER == P_NTYPES && sizeof FX_ORDER == F_NTYPES, "a picker misses a type");
#define NGROUP(kind) ((kind) == KIND_RH ? 7u : (kind) == KIND_PI ? 7u : 6u)
#endif
static const uint8_t *order_of(uint32_t kind, uint32_t *n)
{
    *n = kind == KIND_RH ? sizeof RH_ORDER : kind == KIND_PI ? sizeof PI_ORDER : sizeof FX_ORDER;
    return kind == KIND_RH ? RH_ORDER : kind == KIND_PI ? PI_ORDER : FX_ORDER;
}
uint32_t mod_pos(uint32_t kind, uint32_t type)          /* where a type is in its picker */
{
    uint32_t n, i;
    const uint8_t *o = order_of(kind, &n);
    for (i = 0; i < n; i++) if (o[i] == type) return i;
    return 0;
}
uint32_t npick(uint32_t kind) { uint32_t n; order_of(kind, &n); return n; }   /* the picker's places */
uint32_t mod_at(uint32_t kind, uint32_t pos)            /* the type at a place in the picker */
{
    uint32_t n;
    const uint8_t *o = order_of(kind, &n);
    return o[pos < n ? pos : n - 1u];
}
const char *mod_group(uint32_t kind, uint32_t pos, uint32_t *start, uint32_t *next)   /* its group: name, first, the next's first */
{
    uint32_t n = NGROUP(kind), g, tot;
    const uint8_t *o = order_of(kind, &tot);
    (void)o;
    for (g = n; g-- > 0u;) {
        uint32_t at = kind == KIND_RH ? RH_GROUP[g].at : kind == KIND_PI ? PI_GROUP[g].at : FX_GROUP[g].at;
        if (pos >= at || g == 0u) {
            *start = pos ? at : 0u;
            *next = g + 1u < n ? (kind == KIND_RH ? RH_GROUP[g + 1u].at : kind == KIND_PI ? PI_GROUP[g + 1u].at : FX_GROUP[g + 1u].at) : tot;
            if (!pos) *next = 1u;
            return pos ? (kind == KIND_RH ? RH_GROUP[g].name : kind == KIND_PI ? PI_GROUP[g].name : FX_GROUP[g].name) : "EMPTY";
        }
    }
    *start = 0; *next = 1u;
    return "EMPTY";
}

static const char *const AGAIN_NAME[4] = {"SETTLED", "1 BAR", "2 BARS", "4 BARS"};
static const char *const JOIN_NAME[4] = {"OR", "AND", "ONE ONLY", "A NOT B"};
static const char *const COUNT_NAME[2] = {"EACH PASS", "ON AND ON"};
static const char *const FRAC_NAME[2] = {"SPARSE", "ACCENTS"};
static const char *const SDIR_NAME[3] = {"UP", "DOWN", "UP DOWN"};
static const char *const SSTEP_NAME[5] = {"SEMITONE", "THE KEY", "WHOLE TONE", "MINOR THIRD", "FIFTH"};
static const char *const ENDING_NAME[3] = {"HOME", "QUESTION", "SURPRISE"};
static const char *const HOME_NAME[2] = {"THE KEY", "THE CHORD"};
static const char *const FORMS_NAME[4] = {"IN TURN", "THERE AND BACK", "RANDOM", "AS IT IS"};
static const char *const NEWROW_NAME[4] = {"NEVER", "EVERY 4", "EVERY 8", "EVERY 16"};
static const char *const SLICE_NAME[5] = {"1/32", "1/16", "1/8", "1/4", "1/2"};
static const char *const START_NAME[5] = {"BEAT 1", "BEAT 2", "BEAT 3", "BEAT 4", "ANY BEAT"};
static const char *const TURNS_NAME[5] = {"NOTE", "16TH", "BEAT", "BAR", "RANDOM"};
static const char *const SPEED_NAME[5] = {"HALF", "DOUBLE", "DOTTED", "TRIPLETS", "QUARTER"};
static const char *const BPART_NAME[7] = {"AUTO", "KICK", "SNARE", "HAT", "OPEN", "PERC", "ALL"};
static const char *const BVAR_NAME[4] = {"AS IS", "FIRST BAR", "SECOND BAR", "CHOPPED"};
static const char *const CROSS_NAME[4] = {"RISING", "FALLING", "BOTH", "ABOVE"};
static const char *const CLAVE_NAME[12] = {"SON 3-2", "SON 2-3", "RUMBA 3-2", "RUMBA 2-3", "BOSSA NOVA", "TRESILLO", "HABANERA",
                                           "GAHU", "SOUKOUS", "SHIKO", "BEMBE", "FUME-FUME"};
static const char *const ABAR_NAME[4] = {"1 A BAR", "2 A BAR", "4 A BAR", "8 A BAR"};
static const char *const WALLS_NAME[2] = {"WRAP", "SOLID"};
static const char *const PIECES_NAME[3] = {"ALL", "EASY", "HARD"};
static const char *const SNAP_NAME[3] = {"FREE", "32NDS", "16THS"};
static const char *const UNIT_NAME[3] = {"1/32", "1/16", "1/8"};
static const char *const DASH_NAME[2] = {"LONG", "ACCENT"};
static const char *const FIT_NAME[2] = {"BARS", "RUN ON"};
static const char *const SYSTEM_NAME[7] = {"INNER", "OUTER", "JUPITER", "SATURN", "TRAPPIST-1", "PLUTO 2:3", "CUSTOM"};
static const char *const MARKS_NAME[3] = {"ONE", "TWO", "FOUR"};
static const char *const METHOD_NAME[6] = {"ROUNDS", "PLAIN HUNT", "PLAIN BOB", "GRANDSIRE", "STEDMAN", "CAMBRIDGE"};
static const char *const BELLNOTES_NAME[2] = {"THE KEY", "THE CHORD"};
static const char *const NUMBER_NAME[NDIGITS] = {"PI", "E", "GOLDEN", "ROOT 2", "ROOT 3", "1/7", "1/13", "1/17", "1/19", "22/7"};
static const char *const DLOOP_NAME[8] = {"ALL", "4", "6", "8", "12", "16", "24", "32"};
static const char *const TFORM_NAME[4] = {"AS IT IS", "BACKWARDS", "UPSIDE DOWN", "BOTH"};
static const char *const TNOTES_NAME[2] = {"THE KEY", "ITS OWN"};
static const char *const BEVERY_NAME[4] = {"4 BARS", "8 BARS", "16 BARS", "32 BARS"};
static const char *const BGAP_NAME[4] = {"NONE", "1 BEAT", "2 BEATS", "1 BAR"};
static const char *const CALL_NAME[7] = {"CHIRP", "FALL", "TRILL", "WARBLE", "CUCKOO", "ANSWER", "DAWN"};
static const char *const OSPEED_NAME[3] = {"32NDS", "TRIPLETS", "64THS"};
#ifdef RECESS
static const char *const ORN_NAME[5] = {"FLAM", "DRAG", "RUFF", "ROLL", "RANDOM"};
static const char *const OON_NAME[2] = {"EVERY HIT", "ACCENTS"};
#else
static const char *const ORN_NAME[5] = {"TRILL", "MORDENT", "LOWER", "TURN", "RANDOM"};
static const char *const OON_NAME[4] = {"ANY", "A 16TH", "AN 8TH", "A BEAT"};
#endif
static const char *const TEVERY_NAME[4] = {"1 BAR", "2 BARS", "4 BARS", "8 BARS"};
static const char *const TAKE_NAME[3] = {"NOTES", "RHYTHM", "BOTH"};
static const char *const TREG_NAME[2] = {"KEEP", "THEIRS"};
static const char *const MNOTES_NAME[3] = {"THE KEY", "THE CHORD", "ALL 12"};
static const char *const ORDER_NAME[5] = {"UP", "DOWN", "UP DOWN", "RANDOM", "WALK"};
static const char *const OROOT_NAME[14] = {"THE KEY", "THE CHORD", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const PSTYLE_NAME[3] = {"REPLACE", "BETWEEN", "UNDER"};
#ifndef RECESS
static const char *const GHEAR_NAME[3] = {"MELODIES", "DRUMS", "ALL"};
static const char *const TPLACE_NAME[5] = {"1ST ABOVE", "2ND ABOVE", "1ST BELOW", "2ND BELOW", "TURNS"};
static const char *const TRIAD_NAME[2] = {"THE KEY", "THE CHORD"};
#endif
static const char *const PEDAL_NAME[4] = {"THE KEY", "THE CHORD", "LOWEST", "ITS NOTE"};
static const char *const HISTORY_NAME[9] = {"NOW", "1 PASS AGO", "2 PASSES", "3 PASSES", "4 PASSES", "5 PASSES", "6 PASSES",
                                            "7 PASSES", "8 PASSES"};

#define KP(...) ((const knob_info_t[]){__VA_ARGS__})   /* a module's knobs, as many as it has */
#define K(n, lo, hi, def, fmt) KNOB(n, lo, hi, def, fmt, ROLE_NONE, 0)
#define KR(n, lo, hi, def, fmt, role) KNOB(n, lo, hi, def, fmt, role, 0)
#define KL(n, hi, def, list) KNOB(n, 0, hi, def, F_LIST, ROLE_NONE, list)
#ifdef RECESS
#define KTRK K("LANE", 0, 15, 0, F_TRACKN)              /* (the one it hears: RECESS's lanes) */
static const char *const SPROUT_NAME[3] = {"BEATS", "OFFBEATS", "ANYWHERE"}, *const SPSEED_NAME[2] = {"ITS STEPS", "ONE HIT"};
static const char *const FILL_NAME[4] = {"ROLL", "BUILD", "SCATTER", "RAMP"}, *const FEVERY_NAME[5] = {"FILL ONLY", "2 BARS", "4 BARS", "8 BARS", "16 BARS"};
static const char *const WITHL_NAME[18] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16", "ALL", "ITS HALF"};
#else
#define KTRK K("TRACK", 0, 7, 0, F_TRACKN)
#endif

const mod_info_t RH_INFO[R_NTYPES] = {
    {"EMPTY", TX(""), 0, KP(K(0, 0, 0, 0, 0))},
    {"STEPS", TX("THE STEPS YOU WRITE (SEQ: THE WHITE KEYS)"), 0, KP(K(0, 0, 0, 0, 0))},
    {"EUCLID", TX("PULSES SPREAD EVENLY OVER ITS STEPS. ACCENTS: EVERY NTH PULSE LOUDER; FILL: SOFT ONES IN THE GAPS, BY "
               "CHANCE; INVERT: THE GAPS PLAY; DRIFT: THE PULSES ONE MORE OR FEWER EVERY N PASSES"), 8,
     KP(KR("PULSES", 0, 32, 5, F_NUM, ROLE_DENSITY), K("STEPS", 1, 32, 16, F_NUM), K("ROTATE", 0, 31, 0, F_NUM), K("VELOCITY", 1, 127, 100, F_NUM),
        K("ACCENTS", 0, 8, 0, F_OFF0), K("FILL", 0, 100, 0, F_PCT), K("INVERT", 0, 1, 0, F_OFFON), K("DRIFT", 0, 16, 0, F_NEVER0))},
    {"RANDOM", TX("RANDOM HITS; LOCK KEEPS THEM. BEATS: MORE ON THE BEAT, FEWER IN BETWEEN. THE ONE: ALWAYS; ACCENTS: SOME, BY "
               "CHANCE; LENGTH: A LOOP OF SO MANY STEPS; RESEED: ALL NEW EVERY N PASSES"), 7,
     KP(KR("DENSITY", 0, 100, 25, F_PCT, ROLE_DENSITY), KR("LOCK", 0, 100, 75, F_PCT, ROLE_LOCK), K("BEATS", 0, 100, 0, F_PCT),
        K("THE ONE", 0, 1, 0, F_OFFON), K("ACCENTS", 0, 100, 0, F_PCT), K("LENGTH", 0, 16, 0, F_ALL0), K("RESEED", 0, 64, 0, F_NEVER0))},
    {"TURING", TX("A LOOP OF RANDOM BITS SHIFTING ROUND (MUSIC THING'S TURING MACHINE): LOCK 100% REPEATS IT, LESS LETS IT SLIP. "
               "ITS LENGTH IS ITS OWN, AGAINST THE TRACK'S. VELOCITY: HOW MUCH THE BITS SET THE LOUDNESS; WRITE: A SLIP TAKES THE "
               "STEP YOU WROTE; MIRROR: READ THE OTHER WAY; ACCENTS: THE HIGHEST"), 7,
     KP(K("LENGTH", 2, 16, 8, F_NUM), KR("LOCK", 0, 100, 90, F_PCT, ROLE_LOCK), KR("DENSITY", 0, 100, 50, F_PCT, ROLE_DENSITY),
        K("VELOCITY", 0, 100, 0, F_PCT), K("WRITE", 0, 1, 0, F_OFFON), K("MIRROR", 0, 1, 0, F_OFFON), K("ACCENTS", 0, 100, 0, F_PCT))},
    {"FOLLOW", TX("PLAYS WHEN ANOTHER TRACK PLAYS (WITH IT), OR ONLY WHEN IT DOESN'T (AGAINST). DROP: SOME LEFT OUT; ONLY: "
               "ALL ITS HITS, ITS ACCENTS OR ITS LOUD ONES; VELOCITY: AS LOUD AS IT, OR ITS OWN; SKIP: EVERY NTH ONE"), 6,
     KP(KTRK, KL("MODE", 1, 0, WITH_NAME), K("DROP", 0, 100, 0, F_PCT), KL("ONLY", 2, 0, FONLY_NAME), KL("VELOCITY", 1, 0, FVEL_NAME),
        K("SKIP", 1, 8, 1, F_NUM))},
    {"CANON", TX("ANOTHER TRACK'S RHYTHM, DELAY 16THS LATER. MODE: WITH IT, OR AGAINST (ITS RESTS); DROP: SOME LEFT OUT; "
              "EVERY: EACH NTH HIT; SOFTER"), 6,
     KP(KTRK, K("DELAY", 1, 64, 8, F_NUM), KL("MODE", 1, 0, WITH_NAME), K("DROP", 0, 100, 0, F_PCT), K("EVERY", 1, 8, 1, F_NUM),
        K("SOFTER", 0, 100, 0, F_PCT))},
    {"REPLY", TX("ANSWERS ANOTHER TRACK: WHAT IT PLAYED A WHILE BACK, ONLY WHERE IT IS QUIET NOW (WHERE: OR ALWAYS). DROP: "
              "SOME LEFT OUT; OFFSET: SO MANY STEPS LATER; SOFTER"), 6,
     KP(KTRK, KL("BACK", 3, 2, BACK_NAME), K("DROP", 0, 100, 0, F_PCT), KL("WHERE", 1, 0, RWHERE_NAME), K("OFFSET", 0, 15, 0, F_NUM),
        K("SOFTER", 0, 100, 0, F_PCT))},
    {"LIFE", TX("CONWAY'S GAME OF LIFE ON 8 ROWS OF 16, A GENERATION EACH PASS: ROW PLAYS. DIED OUT OR STUCK: SEEDED AGAIN. "
             "EVERY: A GENERATION EACH N PASSES; ROWS: 1-4 HEARD; WRAP: THE EDGES JOINED OR WALLED; VELOCITY: LOUDER WHERE CROWDED"), 7,
     KP(KL("RULE", 3, 0, LIFE_NAME), K("ROW", 1, 8, 4, F_NUM), KR("SEED", 5, 95, 35, F_PCT, ROLE_DENSITY), K("EVERY", 1, 8, 1, F_NUM),
        K("ROWS", 1, 4, 1, F_NUM), KL("WRAP", 1, 0, WRAP_NAME), K("VELOCITY", 0, 1, 0, F_OFFON))},
    {"CELLS", TX("A LINE OF CELLS, EACH PASS THE NEXT BY WOLFRAM'S RULE (90, 30, 110...): A CELL ALIVE PLAYS. EVERY: A NEW "
              "LINE EACH N PASSES; RESEED: BACK TO THE SEED EVERY N; INVERT: THE DEAD ONES PLAY; MIRROR: READ FROM THE RIGHT"), 6,
     KP(K("RULE", 0, 255, 90, F_NUM), KL("SEED", 1, 0, SEED_NAME), K("EVERY", 1, 8, 1, F_NUM), K("RESEED", 0, 64, 0, F_NEVER0),
        K("INVERT", 0, 1, 0, F_OFFON), K("MIRROR", 0, 1, 0, F_OFFON))},
    {"ANT", TX("LANGTON'S ANT ON 8 ROWS OF 16: IT PLAYS WHEN IT LIGHTS A CELL. RESET: A CLEAN GRID EVERY SO MANY PASSES. "
            "ANTS: 1-3; PLAYS ON: LIGHTING, DARKENING OR BOTH; ROW: ONE ROW HEARD, OR ALL; RULE: LANGTON'S, OR THE TURMITES "
            "LLR, RLR, LRRL"), 6,
     KP(K("SPEED", 1, 4, 1, F_NUM), K("RESET", 0, 16, 8, F_NUM), K("ANTS", 1, 3, 1, F_NUM), KL("PLAYS ON", 2, 0, APLAY_NAME),
        K("ROW", 0, 8, 0, F_ALL0), KL("RULE", 3, 0, ARULE_NAME))},
    {"MAPS", TX("A DRUM MAP: 9 PATTERNS (SIMPLE TO BUSY, STRAIGHT TO BROKEN), X AND Y BETWEEN THEM. KICK, SNARE, HAT, OR ALL "
             "THREE: EACH ITS NOTE, FOR A KIT. CHAOS: HITS ADDED AND TAKEN; WALK: X AND Y WANDER BY THEMSELVES; SWING; ACCENTS: "
             "THE STRONG ONES LOUDER"), 8,
     KP(K("X", 0, 100, 0, F_PCT), K("Y", 0, 100, 0, F_PCT), KL("DRUM", 3, 0, INST_NAME), KR("DENSITY", 0, 100, 50, F_PCT, ROLE_DENSITY),
        K("CHAOS", 0, 100, 0, F_PCT), K("WALK", 0, 100, 0, F_PCT), K("SWING", 0, 100, 0, F_PCT), K("ACCENTS", 0, 100, 0, F_PCT))},
    {"BYTES", TX("BYTEBEAT: A FORMULA OF TIME, ITS BYTE LOW ENOUGH (DENSITY) PLAYS. SPEED: TIME AT HALF, DOUBLE OR FOUR TIMES; "
              "OFFSET: LATER IN IT; LOOP: BACK TO ITS START EVERY N BARS; VELOCITY: HOW MUCH THE BYTE SETS THE LOUDNESS"), 8,
     KP(KL("FORMULA", 7, 0, BYTES_NAME), K("A", 1, 16, 3, F_NUM), K("B", 1, 16, 5, F_NUM), KR("DENSITY", 0, 100, 40, F_PCT, ROLE_DENSITY),
        KL("SPEED", 3, 0, BSPEED_NAME), K("OFFSET", 0, 255, 0, F_NUM), K("LOOP", 0, 16, 0, F_NEVER0), K("VELOCITY", 0, 100, 0, F_PCT))},
    {"TOMBOLA", TX("BALLS BOUNCING BETWEEN TWO WALLS, EACH AT ITS OWN SPEED: A BOUNCE PLAYS. SPIN: THE SPEEDS WANDER. WALLS: "
                "BOTH, OR ONE; SYNC: BACK IN LINE EVERY N BARS; VELOCITY: EVEN, OR LOUDER WHEN FASTER; FRICTION: SLOWER OVER THE PASS"), 7,
     KP(K("BALLS", 1, 4, 2, F_NUM), K("SPEED", 1, 100, 30, F_PCT), KR("SPIN", 0, 100, 20, F_PCT, ROLE_WILD), KL("WALLS", 2, 0, TWALLS_NAME),
        K("SYNC", 0, 16, 0, F_NEVER0), KL("VELOCITY", 1, 0, TVEL_NAME), K("FRICTION", 0, 100, 0, F_PCT))},
    {"EVOLVE", TX("A PATTERN THAT EVOLVES, PASS BY PASS, TOWARD ITS TARGET: A CHANGE STAYS IF IT IS NO WORSE. RATE: MORE "
               "CHANGES TRIED; RESTART: A FRESH PATTERN EVERY N PASSES; FREEZE: STILL ONCE NOTHING BETTER COMES; THE ONE: ALWAYS"), 6,
     KP(KL("TARGET", 4, 1, TARGET_R), KR("KEEP", 0, 100, 70, F_PCT, ROLE_LOCK), K("RATE", 1, 8, 1, F_NUM), K("RESTART", 0, 64, 0, F_NEVER0),
        K("FREEZE", 0, 1, 0, F_OFFON), K("THE ONE", 0, 1, 0, F_OFFON))},
    {"SHADOW", TX("WHAT YOU PLAYED ON THE KEYS, A BAR (OR TWO, OR FOUR) AGO, FOR HOLD TIMES ROUND. QUANTIZE: ON THE 8THS OR "
               "THE BEATS; DROP: SOME LEFT OUT; OFFSET: SO MANY STEPS LATER; REVERSE: BACKWARDS"), 6,
     KP(KL("LENGTH", 2, 0, LENGTH_NAME), K("HOLD", 1, 8, 2, F_NUM), KL("QUANTIZE", 2, 0, QSNAP_NAME), K("DROP", 0, 100, 0, F_PCT),
        K("OFFSET", 0, 15, 0, F_NUM), K("REVERSE", 0, 1, 0, F_OFFON))},
    {"BOUNCE", TX("A BALL DROPPED: A HIT EACH BOUNCE, CLOSER AND SOFTER TILL IT SETTLES (OFF THE 16THS); THEN DROPPED AGAIN. "
               "HEIGHT: THE FIRST GAP, IN STEPS. VARY: EACH DROP A LITTLE DIFFERENT; REVERSE: THROWN UP, THE GAPS GROWING; "
               "SNAP: ON THE 16THS OR 32NDS; ACCENT: THE FIRST HIT ABOVE THE REST"), 8,
     KP(K("HEIGHT", 1, 16, 8, F_NUM), KR("BOUNCY", 30, 95, 70, F_PCT, ROLE_DENSITY), KL("AGAIN", 3, 1, AGAIN_NAME), K("FADE", 0, 100, 60, F_PCT),
        K("VARY", 0, 100, 0, F_PCT), K("REVERSE", 0, 1, 0, F_OFFON), KL("SNAP", 2, 0, BSNAP_NAME), K("ACCENT", 0, 1, 0, F_OFFON))},
    {"TUPLET", TX("HITS SPREAD EVENLY OVER STEPS, OFF THE 16TH GRID: 5 OVER 4, 7 OVER 16. THE FIRST A LITTLE LOUDER. ITS COUNT "
               "IS ITS OWN, SO IT DRIFTS AGAINST THE TRACK. RESTART: IN LINE AGAIN EVERY N BARS; DROP: SOME LEFT OUT; ACCENT: THE "
               "FIRST, NONE OR EVERY OTHER; LOOSE: A LITTLE UNEVEN"), 8,
     KP(KR("HITS", 1, 16, 5, F_NUM, ROLE_DENSITY), K("OVER", 1, 32, 4, F_NUM), K("SHIFT", 0, 31, 0, F_NUM), K("VELOCITY", 1, 127, 100, F_NUM),
        K("RESTART", 0, 16, 0, F_NEVER0), K("DROP", 0, 100, 0, F_PCT), KL("ACCENT", 2, 0, TACC_NAME), K("LOOSE", 0, 100, 0, F_PCT))},
    {"SIEVE", TX("XENAKIS' SIEVES: A HIT WHERE COUNTING BY A (FROM A FROM) LANDS, OR BY B; JOIN: EITHER, BOTH, ONE ONLY. "
              "ON AND ON: THE COUNT NEVER STARTS AGAIN, SO IT COMES ROUND IN A X B"), 6,
     KP(K("A", 1, 16, 3, F_NUM), K("A FROM", 0, 15, 0, F_NUM), K("B", 1, 16, 5, F_NUM), K("B FROM", 0, 15, 0, F_NUM),
      KL("JOIN", 3, 0, JOIN_NAME), KL("COUNT", 1, 1, COUNT_NAME))},
    {"FRACTAL", TX("A SMALL RHYTHM (SEED, ITS CELLS) MADE OF ITSELF AT EVERY SCALE. ACCENTS: IT PLAYS, LOUDER WHERE THE BIGGER "
                "ONES AGREE. SPARSE: ONLY WHERE EVERY SCALE PLAYS (CANTOR'S DUST). ROTATE; DYNAMICS: THE AGREEING LOUDER STILL; "
                "INVERT: THE GAPS PLAY; MUTATE: A CELL OF THE SEED CHANGES EVERY N PASSES"), 8,
     KP(K("SEED", 1, 15, 5, F_NUM), K("CELLS", 2, 4, 3, F_NUM), K("DEPTH", 1, 4, 3, F_NUM), KL("MODE", 1, 1, FRAC_NAME), K("ROTATE", 0, 31, 0, F_NUM),
        K("DYNAMICS", 0, 100, 0, F_PCT), K("INVERT", 0, 1, 0, F_OFFON), K("MUTATE", 0, 16, 0, F_NEVER0))},
#ifdef RECESS
    {"BREED", TX("A CHILD OF ITS STEPS AND THE LANE WITH, EVERY N PASSES, A LITTLE MUTATED. LIKE (PAGE 2): THIS CHILD BREEDS ON. "
              "MIX: MORE OF ONE PARENT; MOST: AT MOST SO MANY HITS; THE ONE: ALWAYS; CROSSOVER: A CUT, HALF AND HALF, OR STEP BY "
              "STEP"), 8,
     KP(KTRK, KR("MUTATE", 0, 100, 10, F_PCT, ROLE_WILD), K("EVERY", 1, 16, 2, F_NUM), K("LIKE", 0, 1, 0, F_OFFON), K("MIX", -50, 50, 0, F_SIGNED),
        K("MOST", 0, 64, 0, F_ALL0), K("THE ONE", 0, 1, 0, F_OFFON), KL("CROSSOVER", 2, 0, CROSS2_NAME))},
    {"SPROUT", TX("FROM ITS STEPS (OR ONE HIT) A HIT MORE EVERY N PASSES, TO MOST; THEN PRUNED BACK, AND AGAIN. PRUNE: SO MANY "
               "GO A PASS; HOLD: SO MANY PASSES AT MOST FIRST; NEW SOFT: NEW ONES GROWING LOUDER; THE ONE: ALWAYS"), 8,
     KP(K("EVERY", 1, 16, 1, F_NUM), KR("MOST", 10, 100, 50, F_PCT, ROLE_DENSITY), KL("WHERE", 2, 0, SPROUT_NAME), KL("SEED", 1, 0, SPSEED_NAME),
        K("PRUNE", 1, 8, 1, F_NUM), K("HOLD", 0, 16, 0, F_NUM), K("NEW SOFT", 0, 1, 0, F_OFFON), K("THE ONE", 0, 1, 0, F_OFFON))},
    {"WANDER", TX("ITS STEPS' HITS WANDER A STEP AT A TIME, NEVER FAR FROM HOME; PULL BRINGS THEM BACK. WAY: EITHER, ONLY LATER "
               "OR ONLY EARLIER; KEEP: THE ONE OR THE BEATS STAY; RESET: ALL HOME EVERY N PASSES; SOFTER: THE STRAYS"), 8,
     KP(KR("MOVES", 1, 4, 1, F_NUM, ROLE_WILD), KR("PULL", 0, 100, 30, F_PCT, ROLE_LOCK), K("RANGE", 1, 4, 2, F_NUM), K("EVERY", 1, 16, 1, F_NUM),
        KL("WAY", 2, 0, WWAY_NAME), KL("KEEP", 2, 0, SKEEP_NAME), K("RESET", 0, 64, 0, F_NEVER0), K("SOFTER", 0, 100, 0, F_PCT))},
    {"STYLE", TX("LEARNS THE LANE'S STEPS (WHAT FOLLOWS WHAT) AND PLAYS NEW BARS IN THEIR STYLE, EVERY N PASSES. THE ONE: "
              "ALWAYS; KEEP: THE CHANCE A STEP STAYS AS WRITTEN"), 5,
     KP(K("MEMORY", 1, 4, 2, F_NUM), KR("WILD", 0, 100, 10, F_PCT, ROLE_WILD), K("EVERY", 1, 16, 2, F_NUM),
        K("THE ONE", 0, 1, 0, F_OFFON), K("KEEP", 0, 100, 0, F_PCT))},
#endif
    {"THRESHOLD", TX("HITS WHERE A MODULATOR CROSSES LEVEL: RISING, FALLING, BOTH WAYS, OR EVERY STEP WHILE ABOVE IT. A "
                  "CROSSING PLAYS ON THE STEP AFTER IT. HOLD: NONE FOR SO MANY STEPS AFTER A HIT; DYNAMIC: LOUDER THE FURTHER "
                  "PAST; MARGIN: HOW FAR EITHER SIDE A CROSSING MUST GO; DELAY: SO MANY STEPS LATER"), 8,
     KP(K("MODULATOR", 0, 7, 0, F_MODSRC), K("LEVEL", 0, 100, 50, F_PCT), KL("CROSS", 3, 0, CROSS_NAME), K("VELOCITY", 1, 127, 100, F_NUM),
        K("HOLD", 0, 16, 0, F_OFF0), K("DYNAMIC", 0, 100, 0, F_PCT), K("MARGIN", 0, 20, 0, F_PCT), K("DELAY", 0, 15, 0, F_NUM))},
    {"QUASI", TX("HITS SPREAD BY THE GOLDEN RATIO: AS EVEN AS DENSITY ALLOWS, NEVER QUITE THE SAME TWICE. ACCENTS: THE OTHERS "
              "SOFTER WHERE A SLOWER GOLDEN RHYTHM DOESN'T AGREE. RATIO: GOLDEN, SILVER, BRONZE OR ROOT 2; RESTART: FROM THE "
              "START EVERY N BARS; DROP: SOME LEFT OUT; SWING"), 8,
     KP(KR("DENSITY", 1, 99, 38, F_PCT, ROLE_DENSITY), K("SHIFT", 0, 99, 0, F_PCT), K("ACCENTS", 0, 100, 40, F_PCT), KL("COUNT", 1, 1, COUNT_NAME),
        KL("RATIO", 3, 0, RATIO_NAME), K("RESTART", 0, 16, 0, F_NEVER0), K("DROP", 0, 100, 0, F_PCT), K("SWING", 0, 100, 0, F_PCT))},
    {"CLAVE", TX("A TIMELINE FROM AROUND THE WORLD, A BAR LONG: THE CLAVES, BOSSA NOVA, TRESILLO, HABANERA, GAHU... BEMBE AND "
              "FUME-FUME (12 PULSES) AS TRIPLETS. ACCENTS: EACH HALF'S FIRST STROKE; GHOSTS: SOFT ONES BETWEEN; SPEED: OVER TWO "
              "BARS OR HALF A BAR; FLIP: THE HALVES SWAPPED (3-2, 2-3)"), 7,
     KP(KL("PATTERN", 11, 0, CLAVE_NAME), K("ROTATE", 0, 15, 0, F_NUM), K("VELOCITY", 1, 127, 100, F_NUM), K("ACCENTS", 0, 1, 0, F_OFFON),
        K("GHOSTS", 0, 100, 0, F_PCT), KL("SPEED", 2, 0, CSPEED_NAME), K("FLIP", 0, 1, 0, F_OFFON))},
    {"BREAKS", TX("60 DRUM PATTERNS, AFTER THE BREAKS AND STYLES THEY'RE NAMED FOR; ITS PART (AUTO: THE LANE'S DRUM); CHOPPED: "
               "EACH BAR'S BEATS PICKED FROM THE TWO BARS. SEL + EDIT: WRITTEN AS STEPS. SWING; GHOSTS: AS WRITTEN, FEWER, NONE "
               "OR MORE; SPEED: HALF OR DOUBLE TIME; FILL: A ROLL TO END EVERY N BARS"), 8,
     KP(KL("PATTERN", NBREAK - 1u, 0, BREAK_NAME), KL("PART", 6, 0, BPART_NAME), KL("VARIATION", 3, 0, BVAR_NAME),
      K("VELOCITY", 1, 127, 100, F_NUM), K("SWING", 0, 100, 0, F_PCT), KL("GHOSTS", 3, 0, BGHOST_NAME), KL("SPEED", 2, 0, BKSPEED_NAME),
      K("FILL", 0, 16, 0, F_NEVER0))},
    {"SNAKE", TX("THE GAME ON A BOARD THE TRACK'S SIZE (16 STEPS: 4 X 4, A ROW A BEAT): ITS BODY PLAYS, ITS HEAD "
                 "AN ACCENT, THE FOOD A GHOST. IT EATS AND GROWS; BITTEN (OR THE WALL): 3 LONG AGAIN. HUNGER: HOW STRAIGHT FOR THE "
                 "FOOD. FOOD: 1-3 AT ONCE; RESET: 3 LONG AGAIN ONCE SO LONG; PLAYS: ALL, ITS HEAD ONLY, OR NO FOOD; TURNS: ON A "
                 "WHIM"), 8,
     KP(KL("SPEED", 3, 2, ABAR_NAME), K("HUNGER", 0, 100, 70, F_PCT), KL("WALLS", 1, 0, WALLS_NAME), K("VELOCITY", 1, 127, 100, F_NUM),
        K("FOOD", 1, 3, 1, F_NUM), K("RESET", 0, 64, 0, F_NEVER0), KL("PLAYS", 2, 0, SPLAYS_NAME), K("TURNS", 0, 100, 0, F_PCT))},
    {"BLOCKS", TX("FALLING BLOCKS IN A WELL 16 STEPS WIDE, 8 DEEP: THE BOTTOM ROW PLAYS, LOUDER WHERE PILED "
                  "HIGHER. A LINE CLEARED: A BAR OF 16THS (FOUR: 32NDS); TOPPED OUT: EMPTIED. SKILL: HOW WELL PLACED; SPEED: ROWS A "
                  "BAR. ROW: WHICH ROW PLAYS; RESET: EMPTY EVERY N BARS; GRAVITY: FASTER AS IT FILLS; CLEARS: 16THS, AN ACCENT OR A "
                  "REST"), 8,
     KP(KL("SPEED", 3, 2, ABAR_NAME), K("SKILL", 0, 100, 60, F_PCT), KL("PIECES", 2, 0, PIECES_NAME), K("VELOCITY", 1, 127, 100, F_NUM),
        K("ROW", 1, 8, 1, F_NUM), K("RESET", 0, 16, 0, F_NEVER0), K("GRAVITY", 0, 1, 0, F_OFFON), KL("CLEARS", 2, 0, CLEARS_NAME))},
    {"RALLY", TX("A BALL BETWEEN TWO PADDLES: EACH RETURN A HIT, OFF THE GRID (OR SNAPPED TO IT), QUICKER BY "
                 "FASTER, AT AN ANGLE. A MISS (LESS SKILL: SOONER): A BAR'S REST, THEN A SLOW SERVE. SPEED: THE SERVE'S GAP IN "
                 "STEPS. SIDES: BOTH HEARD, OR ONE; SERVE: A FRESH ONE EVERY N BARS; ACCENT: THE FIRST SIDE LOUDER; WILD: WIDER "
                 "ANGLES"), 8,
     KP(K("SPEED", 1, 16, 4, F_NUM), K("FASTER", 0, 30, 6, F_PCT), K("SKILL", 0, 100, 70, F_PCT), KL("SNAP", 2, 0, SNAP_NAME),
        KL("SIDES", 2, 0, SIDES_NAME), K("SERVE", 0, 16, 0, F_NEVER0), K("ACCENT", 0, 100, 0, F_PCT), K("WILD", 0, 100, 0, F_PCT))},
    {"MORSE", TX("A WORD IN MORSE CODE: A DOT A UNIT, A DASH THREE (OR AN ACCENT); A WORD'S GAP, THEN TO THE BAR'S END (FIT: BARS) "
              "OR STRAIGHT ON. YOURS: THE WORD ON ITS LETTER KNOBS (PAGES 2 AND 3)"), 12,
     KP(KL("WORD", NMORSE - 1u, 0, MORSE_WORD), KL("UNIT", 2, 1, UNIT_NAME), KL("DASH", 1, 0, DASH_NAME), KL("FIT", 1, 0, FIT_NAME),
      KL("LETTER 1", 36, 8, MORSE_LETTER), KL("LETTER 2", 36, 5, MORSE_LETTER), KL("LETTER 3", 36, 12, MORSE_LETTER),
      KL("LETTER 4", 36, 12, MORSE_LETTER), KL("LETTER 5", 36, 15, MORSE_LETTER), KL("LETTER 6", 36, 0, MORSE_LETTER),
      KL("LETTER 7", 36, 0, MORSE_LETTER), KL("LETTER 8", 36, 0, MORSE_LETTER))},
    {"PLANETS", TX("UP TO 4 BODIES ROUND A SUN, A HIT AS EACH PASSES A MARK: THE TOP, THE TWO SIDES, OR ALL FOUR. A REAL SYSTEM'S "
                "ORBITS (SPEED: THE FIRST'S, IN STEPS) OR YOUR OWN (CUSTOM: PAGES 2 AND 3). ECCENTRIC: ELLIPSES, QUICKER NEAR "
                "THE SUN, SO THE SIDES' HITS BUNCH AND SPREAD"), 9,
     KP(KL("SYSTEM", 6, 0, SYSTEM_NAME), K("BODIES", 1, 4, 4, F_NUM), K("SPEED", 1, 32, 4, F_NUM), K("ECCENTRIC", 0, 90, 0, F_PCT),
      KL("MARKS", 2, 0, MARKS_NAME), K("ORBIT 1", 1, 64, 3, F_NUM), K("ORBIT 2", 1, 64, 4, F_NUM), K("ORBIT 3", 1, 64, 5, F_NUM),
      K("ORBIT 4", 1, 64, 7, F_NUM))},
#ifndef RECESS
    {"GAPS", TX("PLAYS WHERE THE OTHER TRACKS LEAVE ROOM: ON THE STEPS NONE OF THEM STARTS A NOTE. HEARS: THE MELODIES, THE DRUMS OR "
             "ALL (A MUTED TRACK LEAVES ROOM); ROOM: SO MANY MAY PLAY WITH IT; WAIT: SO MANY QUIET STEPS FIRST; MOST: HITS IN A "
             "GAP; SOFTER: EACH AFTER A GAP'S FIRST"), 6,
     KP(KL("HEARS", 2, 0, GHEAR_NAME), K("ROOM", 0, 7, 0, F_NUM), K("WAIT", 0, 8, 0, F_NUM), K("MOST", 0, 8, 0, F_ALL0),
        KR("DENSITY", 0, 100, 100, F_PCT, ROLE_DENSITY), K("SOFTER", 0, 100, 0, F_PCT))},
#endif
};
const mod_info_t PI_INFO[P_NTYPES] = {
    {"EMPTY", TX(""), 0, KP(K(0, 0, 0, 0, 0))},
    {"STEPS", TX("THE NOTES YOU WRITE: AT THE STEP, OR IN TURN (ORDER: FORWARD, BACKWARD, PINGPONG OR RANDOM). IN KEY; "
              "OCTAVE: ALL MOVED; JUMPS: SOME AN OCTAVE UP OR DOWN"), 6,
     KP(K("MODE", 0, 1, 0, F_PMODE), K("BASE", 0, 127, 48, F_NOTE), K("IN KEY", 0, 1, 0, F_OFFON), K("OCTAVE", -2, 2, 0, F_SIGNED),
        KL("ORDER", 3, 0, SORDER_NAME), K("JUMPS", 0, 100, 0, F_PCT))},
    {"RANDOM", TX("RANDOM NOTES; LOCK KEEPS THEM. BIAS: WHERE THEY TEND TO LAND, SPREAD: HOW FAR FROM IT (MARBLES)"), 5,
     KP(K("LOW", 0, 127, 60, F_NOTE), K("HIGH", 0, 127, 72, F_NOTE), KR("LOCK", 0, 100, 75, F_PCT, ROLE_LOCK),
      K("BIAS", 0, 100, 50, F_PCT), KR("SPREAD", 0, 100, 100, F_PCT, ROLE_WILD))},
    {"TURING", TX("A LOOP OF RANDOM NOTES SHIFTING ROUND: EACH NOTE THE LAST ONE'S BITS, MOVED ON. LOCK 100% REPEATS IT. IN KEY; "
               "WRITE: A SLIP TAKES THE STEP YOU WROTE; MIRROR: READ THE OTHER WAY; SMOOTH: EACH AT MOST SO FAR FROM THE LAST"), 8,
     KP(K("LENGTH", 2, 16, 8, F_NUM), KR("LOCK", 0, 100, 90, F_PCT, ROLE_LOCK), K("LOW", 0, 127, 48, F_NOTE), K("HIGH", 0, 127, 72, F_NOTE),
        K("IN KEY", 0, 1, 0, F_OFFON), K("WRITE", 0, 1, 0, F_OFFON), K("MIRROR", 0, 1, 0, F_OFFON), K("SMOOTH", 0, 12, 0, F_OFF0))},
    {"DRUNK", TX("EACH NOTE WANDERS A LITTLE UP OR DOWN FROM THE LAST, BETWEEN LOW AND HIGH. IN KEY: ITS NOTES, STEPS IN THEM; "
              "HOME: THE CHANCE A STEP HEADS FOR THE MIDDLE; LEAPS: AN OCTAVE NOW AND THEN; EDGES: BOUNCE BACK, OR WRAP ROUND"), 8,
     KP(K("STEP", 1, 12, 2, F_NUM), KR("CHANCE", 0, 100, 80, F_PCT, ROLE_WILD), K("LOW", 0, 127, 48, F_NOTE), K("HIGH", 0, 127, 72, F_NOTE),
        K("IN KEY", 0, 1, 0, F_OFFON), K("HOME", 0, 100, 0, F_PCT), K("LEAPS", 0, 100, 0, F_PCT), KL("EDGES", 1, 0, EDGES_NAME))},
    {"FOLLOW", TX("THE NOTE ANOTHER TRACK PLAYS NOW (OR LAST PLAYED), MOVED BY INTERVAL. IN KEY; RANGE: FOLDED INTO SO MANY "
               "OCTAVES ROUND C4; OWN: SOME STEPS KEEP THIS TRACK'S NOTE; INVERT: ITS MOVES UPSIDE DOWN, ROUND C4"), 6,
     KP(KTRK, K("INTERVAL", -24, 24, -12, F_SIGNED), K("IN KEY", 0, 1, 0, F_OFFON), K("RANGE", 0, 3, 0, F_ALL0), K("OWN", 0, 100, 0, F_PCT),
        K("INVERT", 0, 1, 0, F_OFFON))},
    {"CANON", TX("ANOTHER TRACK'S NOTES, DELAY 16THS LATER, MOVED BY SEMITONES. IN KEY; RANGE: FOLDED INTO SO MANY OCTAVES "
              "ROUND C4; OWN: SOME STEPS KEEP THIS TRACK'S NOTE; INVERT: ITS MOVES UPSIDE DOWN, ROUND C4"), 7,
     KP(KTRK, K("DELAY", 1, 64, 8, F_NUM), K("SEMITONES", -24, 24, 0, F_SIGNED), K("IN KEY", 0, 1, 0, F_OFFON), K("RANGE", 0, 3, 0, F_ALL0),
        K("OWN", 0, 100, 0, F_PCT), K("INVERT", 0, 1, 0, F_OFFON))},
    {"REPLY", TX("THE NOTES ANOTHER TRACK PLAYED A WHILE BACK, MOVED BY SEMITONES. IN KEY; RANGE: FOLDED INTO SO MANY "
              "OCTAVES ROUND C4; OWN: SOME STEPS KEEP THIS TRACK'S NOTE; INVERT: ITS MOVES UPSIDE DOWN, ROUND C4"), 7,
     KP(KTRK, KL("BACK", 3, 2, BACK_NAME), K("SEMITONES", -24, 24, 0, F_SIGNED), K("IN KEY", 0, 1, 0, F_OFFON), K("RANGE", 0, 3, 0, F_ALL0),
        K("OWN", 0, 100, 0, F_PCT), K("INVERT", 0, 1, 0, F_OFFON))},
    {"CHORDS", TX("A CHORD PROGRESSION IN THE KEY (GLO), A CHORD EVERY BARS: ITS ROOT, THIRD, FIFTH, ONE AFTER ANOTHER, OR ALL. "
               "WRITTEN: THE TRACK'S OWN STEPS, EACH NOTE A CHORD'S ROOT (OUTSIDE THE KEY: ITS MAJOR), A REST HOLDS IT. "
               "THE CHORD: THE CHORD NOW"), 6,
     KP(KL("PROGRESS", NPROG + 1u, 0, PROG_NAME), K("BARS", 1, 4, 1, F_NUM), KL("TONES", 5, 0, TONES_NAME), KL("VOICING", 2, 0, VOICING_NAME),
      K("OCTAVE", 1, 6, 3, F_NUM), KL("TYPE", CT_N - 1, 0, CTYPE_NAME))},
    {"TONNETZ", TX("CHORDS THAT MOVE BY ONE NOTE AT A TIME (P, L, R: RIEMANN'S MOVES), EVERY BARS, FROM THE KEY'S OWN. HOME: "
                "BACK TO IT EVERY N MOVES; VOICING; IN KEY: ONLY MOVES TO THE KEY'S CHORDS; STAY: THE CHANCE A MOVE WAITS"), 8,
     KP(KL("MOVES", 4, 0, MOVES_NAME), K("EVERY", 1, 8, 1, F_NUM), KL("TONES", 5, 4, TONES_NAME), K("OCTAVE", 1, 6, 3, F_NUM),
        K("HOME", 0, 16, 0, F_NEVER0), KL("VOICING", 2, 0, VOICING_NAME), K("IN KEY", 0, 1, 0, F_OFFON), K("STAY", 0, 100, 0, F_PCT))},
    {"MARKOV", TX("LEARNS FROM THE NOTES YOU WROTE WHAT COMES AFTER WHAT. COLD: THE LIKELIEST, HOT: ANY OF THEM. LOCK: THE SAME "
               "CHOICES FOR 1-16 PASSES; RESET: FROM THE FIRST NOTE AGAIN EVERY N PASSES; RANGE: FOLDED INTO SO MANY OCTAVES ROUND C4"), 5,
     KP(K("ORDER", 1, 2, 1, F_NUM), KR("HEAT", 0, 100, 40, F_PCT, ROLE_WILD), K("LOCK", 0, 16, 0, F_OFF0), K("RESET", 0, 64, 0, F_NEVER0),
        K("RANGE", 0, 3, 0, F_ALL0))},
    {"SHADOW", TX("THE NOTES YOU PLAYED ON THE KEYS, A BAR (OR TWO, OR FOUR) AGO. IN KEY; REVERSE: BACKWARDS; OFFSET: SO "
               "MANY STEPS LATER; RANGE: FOLDED INTO SO MANY OCTAVES ROUND C4"), 7,
     KP(KL("LENGTH", 2, 0, LENGTH_NAME), K("HOLD", 1, 8, 2, F_NUM), K("SEMITONES", -24, 24, 0, F_SIGNED), K("IN KEY", 0, 1, 0, F_OFFON),
        K("REVERSE", 0, 1, 0, F_OFFON), K("OFFSET", 0, 15, 0, F_NUM), K("RANGE", 0, 3, 0, F_ALL0))},
    {"ENDLESS", TX("PER NORGARD'S INFINITY SERIES: A MELODY THAT NEVER QUITE REPEATS, FOLDED INSIDE RANGE. IN KEY: IN ITS "
                "NOTES; STRIDE: EVERY NTH NOTE OF IT (4: IT AGAIN); LOOP: FROM THE START EVERY N STEPS; MIRROR: UPSIDE DOWN"), 8,
     KP(K("SEED", 0, 127, 0, F_NUM), K("INTERVAL", 1, 7, 1, F_NUM), K("BASE", 0, 127, 60, F_NOTE), K("RANGE", 3, 24, 12, F_NUM),
        K("IN KEY", 0, 1, 0, F_OFFON), K("STRIDE", 1, 8, 1, F_NUM), K("LOOP", 0, 64, 0, F_NEVER0), K("MIRROR", 0, 1, 0, F_OFFON))},
    {"GROW", TX("A MELODY GROWN BY RULES (AN L-SYSTEM), GENERATION BY GENERATION, IN THE KEY (GLO). REGROW: A GENERATION "
             "MORE EVERY N PASSES, TO GROWTH, THEN AGAIN; START: SO MANY NOTES IN; READ; MIRROR: UPSIDE DOWN"), 8,
     KP(KL("RULES", 3, 0, GROW_NAME), K("GROWTH", 1, 7, 4, F_NUM), K("INTERVAL", 1, 4, 2, F_NUM), K("BASE", 0, 127, 60, F_NOTE),
        K("REGROW", 0, 16, 0, F_NEVER0), K("START", 0, 63, 0, F_NUM), KL("READ", 2, 0, GREAD_NAME), K("MIRROR", 0, 1, 0, F_OFFON))},
    {"CHAOS", TX("THE LORENZ ATTRACTOR, SPEED A STEP: ONE OF ITS AXES, BETWEEN LOW AND HIGH. SHAPE: ITS RHO"), 5,
     KP(K("SPEED", 1, 100, 20, F_PCT), KL("AXIS", 2, 0, AXIS_NAME), K("LOW", 0, 127, 48, F_NOTE), K("HIGH", 0, 127, 72, F_NOTE),
      K("SHAPE", 20, 40, 28, F_NUM))},
    {"BYTES", TX("BYTEBEAT: A FORMULA OF TIME, ITS BYTE AS A NOTE BETWEEN LOW AND HIGH"), 5,
     KP(KL("FORMULA", 7, 0, BYTES_NAME), K("A", 1, 16, 3, F_NUM), K("B", 1, 16, 5, F_NUM), K("LOW", 0, 127, 48, F_NOTE),
      K("HIGH", 0, 127, 72, F_NOTE))},
    {"EVOLVE", TX("A LINE THAT EVOLVES, PASS BY PASS, TOWARD ITS TARGET, BETWEEN LOW AND HIGH. RATE: MORE CHANGES TRIED; IN "
               "KEY: ITS NOTES; RESTART: A FRESH LINE EVERY N PASSES; FREEZE: STILL ONCE NOTHING BETTER COMES"), 8,
     KP(KL("TARGET", 4, 4, TARGET_P), KR("KEEP", 0, 100, 70, F_PCT, ROLE_LOCK), K("LOW", 0, 127, 48, F_NOTE), K("HIGH", 0, 127, 72, F_NOTE),
        K("RATE", 1, 8, 1, F_NUM), K("IN KEY", 0, 1, 0, F_OFFON), K("RESTART", 0, 64, 0, F_NEVER0), K("FREEZE", 0, 1, 0, F_OFFON))},
    {"LISTEN", TX("THE CHORD FROM WHAT YOU PLAY: THE KEYS ON ITS TRACK, MIDI ON ITS CHANNEL, OR THE OTHER TRACKS. IT STAYS TILL "
               "A NEW ONE, AND EVERY TRACK THAT FOLLOWS THE CHORD FOLLOWS IT; ITS HITS PLAY ITS TONES. VOICING; FORGET: THE KEY'S "
               "CHORD AGAIN AFTER N BARS OF NOTHING; CHANGE: A NEW ONE AT ONCE, ON THE BEAT OR BAR; BASS: THE ROOT, OR YOUR LOWEST"), 8,
     KP(KL("SOURCE", 10, 0, LISSRC_NAME), K("CHANNEL", 1, 16, 1, F_NUM), KL("TONES", 5, 4, TONES_NAME), K("OCTAVE", 1, 6, 3, F_NUM),
        KL("VOICING", 2, 0, VOICING_NAME), K("FORGET", 0, 16, 0, F_NEVER0), KL("CHANGE", 2, 0, LCHANGE_NAME), KL("BASS", 1, 0, LBASS_NAME))},
    {"VOICE", TX("ONE VOICE OF THE CHORD NOW, MOVING TO THE NEAREST NOTE OF EACH NEW ONE: ON THREE TRACKS (LOWEST, SECOND, "
              "THIRD), A CHOIR. PASSING: A NOTE EITHER SIDE, OFF THE BEAT. OCTAVE; RANGE: WITHIN SO MANY OCTAVES ROUND C4; "
              "CHANGE: WITH EACH CHORD, OR AT THE BAR; DOUBLE: AN OCTAVE ABOVE WITH IT"), 6,
     KP(KL("VOICE", 3, 0, VOICE_NAME), KR("PASSING", 0, 100, 0, F_PCT, ROLE_WILD), K("OCTAVE", -2, 2, 0, F_SIGNED), K("RANGE", 0, 3, 0, F_ALL0),
        KL("CHANGE", 1, 0, VCHANGE_NAME), K("DOUBLE", 0, 1, 0, F_OFFON))},
    {"BASSIST", TX("A BASSLINE FROM THE CHORD NOW: THE ROOT, FIFTHS, OCTAVES OR A WALK, AND A NOTE LEADING INTO THE NEXT CHORD. "
                "OCTAVES: SOME AN OCTAVE UP; APPROACH: THE LEAD-IN FROM BELOW, ABOVE OR EITHER; PASSING: A SEMITONE TOWARD THE "
                "NEXT CHORD, OFF THE BEAT; RANGE: WITHIN SO MANY OCTAVES FROM ITS OWN"), 7,
     KP(KL("STYLE", 3, 1, BASS_NAME), KR("LEAD-IN", 0, 100, 50, F_PCT, ROLE_WILD), K("OCTAVE", 1, 4, 2, F_NUM), K("OCTAVES", 0, 100, 0, F_PCT),
        KL("APPROACH", 2, 0, APPROACH_NAME), K("PASSING", 0, 100, 0, F_PCT), K("RANGE", 0, 3, 0, F_ALL0))},
    {"COUNTER", TX("A SECOND MELODY AGAINST ANOTHER TRACK, BY COUNTERPOINT: SWEET ON THE BEAT, NO PARALLEL FIFTHS. AGAINST: "
                "HOW MUCH IT MOVES THE OTHER WAY. DISTANCE: NEAR IT, AN OCTAVE OR TWO AWAY; HOLD: A NEW NOTE EACH STEP, 2 OR 4; "
                "LEAPS: HOW FREELY IT LEAPS; RANGE: WITHIN SO MANY OCTAVES ROUND C4"), 7,
     KP(KTRK, KL("WHERE", 1, 0, BELOW_NAME), K("AGAINST", 0, 100, 70, F_PCT), KL("DISTANCE", 2, 0, DIST_NAME), KL("HOLD", 2, 0, CHOLD_NAME),
        K("LEAPS", 0, 100, 0, F_PCT), K("RANGE", 0, 3, 0, F_ALL0))},
    {"MOTIF", TX("THE FIRST NOTES YOU WROTE, DEVELOPED OVER A PHRASE: A AS WRITTEN, A' MOVED ALONG THE KEY, B UPSIDE DOWN OR "
              "BACKWARDS. BARS: PASSES A LETTER"), 5,
     KP(K("LENGTH", 2, 8, 4, F_NUM), KL("SHAPE", 4, 0, MOTIF_NAME), K("MOVE", -4, 4, 2, F_SIGNED), K("BARS", 1, 4, 1, F_NUM),
      KL("CONTRAST", 2, 0, CONTRAST_NAME))},
    {"SHEPARD", TX("A RISE (OR FALL) THAT NEVER ENDS: A STEP ON EACH NOTE (EVERY), IN OCTAVES, THE TOP ONE FADING OUT AS THE "
                "BOTTOM ONE FADES IN (SHEPARD'S TONES)"), 5,
     KP(KL("DIRECTION", 2, 0, SDIR_NAME), KL("STEP", 4, 0, SSTEP_NAME), K("OCTAVES", 2, 4, 3, F_NUM), K("CENTRE", 24, 108, 60, F_NOTE),
      K("EVERY", 1, 8, 1, F_NUM))},
    {"TENSION", TX("A PHRASE THAT WANDERS FROM HOME, FURTHER AND FURTHER (REACH: KEY NOTES), AND COMES HOME BY ITS END. "
                "QUESTION: THE FIRST ENDS ON THE FIFTH, THE NEXT AT HOME. SURPRISE: EVERY OTHER ON THE SIXTH"), 5,
     KP(KL("PHRASE", 2, 1, LENGTH_NAME), KR("REACH", 2, 12, 7, F_NUM, ROLE_WILD), KL("ENDING", 2, 1, ENDING_NAME), KL("HOME", 1, 0, HOME_NAME),
      K("OCTAVE", 1, 6, 3, F_NUM))},
    {"GRAVITY", TX("NOTES THROWN UP FROM FLOOR, FALLING BACK AND BOUNCING, EACH BOUNCE LOWER AND QUICKER; SETTLED, THROWN "
                "AGAIN. HEIGHT: KEY NOTES. TIME: THE FIRST ARC, IN STEPS. VARY: EACH THROW HIGHER OR LOWER; INVERT: UPSIDE "
                "DOWN, FLOOR THE CEILING; REST: STEPS SETTLED; NOTES: THE KEY'S OR THE CHORD'S"), 8,
     KP(K("FLOOR", 0, 127, 48, F_NOTE), K("HEIGHT", 1, 14, 7, F_NUM), KR("BOUNCY", 30, 95, 65, F_PCT, ROLE_WILD), K("TIME", 2, 32, 8, F_NUM),
        K("VARY", 0, 100, 0, F_PCT), K("INVERT", 0, 1, 0, F_OFFON), K("REST", 0, 16, 0, F_NUM), KL("NOTES", 1, 0, MNOTES_NAME))},
    {"TWELVE", TX("A TWELVE-TONE ROW: ALL TWELVE NOTES ONCE EACH, THEN AGAIN: FORWARDS, BACKWARDS, UPSIDE DOWN. MOVE: SEMITONES "
               "ON EACH TIME ROUND. ITS TRACK'S KEY GOES FREE"), 5,
     KP(KL("FORMS", 3, 0, FORMS_NAME), K("MOVE", 0, 11, 0, F_NUM), K("BASE", 0, 127, 60, F_NOTE), K("SPREAD", 1, 3, 1, F_NUM),
      KL("NEW ROW", 3, 0, NEWROW_NAME))},
    {"MODULATOR", TX("NOTES FROM A MODULATOR: WHERE IT IS AT EACH HIT, BETWEEN LOW AND HIGH, ON THE KEY'S NOTES (OR THE CHORD'S, "
                  "OR ALL 12). STOPPED, IT SHOWS ITS LAST PASS. HOLD: A NEW NOTE EVERY N HITS; SMOOTH: AT MOST SO MANY NOTES "
                  "FROM THE LAST; INVERT: HIGH WHEN IT'S LOW; JITTER"), 8,
     KP(K("MODULATOR", 0, 7, 0, F_MODSRC), K("LOW", 0, 127, 48, F_NOTE), K("HIGH", 0, 127, 72, F_NOTE), KL("NOTES", 2, 0, MNOTES_NAME),
        K("HOLD", 1, 16, 1, F_NUM), K("SMOOTH", 0, 12, 0, F_OFF0), K("INVERT", 0, 1, 0, F_OFFON), K("JITTER", 0, 100, 0, F_PCT))},
    {"OVERTONE", TX("A ROOT'S HARMONIC SERIES, PARTIALS FROM TO TO, EACH ITS NEAREST NOTE. THE 7TH, 11TH, 13TH ARE IN NO KEY: "
                 "ITS TRACK'S KEY GOES FREE. WALK: A NEIGHBOUR EACH TIME"), 5,
     KP(KL("ORDER", 4, 4, ORDER_NAME), K("FROM", 1, 16, 2, F_NUM), K("TO", 1, 16, 12, F_NUM), KL("ROOT", 13, 0, OROOT_NAME),
      K("OCTAVE", 0, 4, 1, F_NUM))},
    {"CHANGES", TX("CHANGE RINGING, AS CHURCH BELLS: THE BELLS (THE KEY'S NOTES DOWN FROM TOP, OR THE CHORD'S) EACH ROW IN A NEW "
                "ORDER, NEIGHBOURS SWAPPING BY THE METHOD, TILL ROUNDS COME BACK. GRANDSIRE, STEDMAN: ODD BELLS (AN EVEN'S LAST, "
                "A COVER); CAMBRIDGE: 6 OR 8. BACKWARDS: EACH ROW FROM ITS LAST BELL"), 5,
     KP(KL("METHOD", 5, 2, METHOD_NAME), K("BELLS", 4, 8, 6, F_NUM), KL("NOTES", 1, 0, BELLNOTES_NAME), K("TOP", 0, 127, 72, F_NOTE),
        K("BACKWARDS", 0, 1, 0, F_OFFON))},
    {"DIGITS", TX("A NUMBER'S DIGITS, EACH A NOTE OF THE KEY THAT MANY UP FROM FROM: PI, E, THE GOLDEN RATIO, ROOT 2, ROOT 3 "
               "(500 DIGITS, THEN ROUND), OR A FRACTION'S LOOP (1/7: 142857). START: 10 DIGITS IN EACH; LOOP: SO MANY, AGAIN. "
               "NOTES: THE KEY'S OR THE CHORD'S; MIRROR: DOWN FROM FROM"), 6,
     KP(KL("NUMBER", NDIGITS - 1u, 0, NUMBER_NAME), K("FROM", 0, 127, 60, F_NOTE), K("START", 0, 49, 0, F_NUM), KL("LOOP", 7, 0, DLOOP_NAME),
        KL("NOTES", 1, 0, MNOTES_NAME), K("MIRROR", 0, 1, 0, F_OFFON))},
    {"TUNES", TX("A TUNE'S NOTES ON THE HITS, IN THE KEY (OR ITS OWN NOTES) FROM FROM'S ROOT: 36 OLD ONES, FOLK, CHANT, CLASSICS. "
              "VARY BENDS ONE NOW AND THEN; FORM: BACKWARDS, UPSIDE DOWN. SEL + EDIT: WRITTEN AS STEPS, ITS RHYTHM TOO"), 5,
     KP(KL("TUNE", NTUNE - 1u, 0, TUNE_NAME), K("FROM", 0, 127, 60, F_NOTE), K("VARY", 0, 100, 0, F_PCT), KL("FORM", 3, 0, TFORM_NAME),
      KL("NOTES", 1, 0, TNOTES_NAME))},
};
const mod_info_t FX_INFO[F_NTYPES] = {
    {"EMPTY", TX(""), 0, KP(K(0, 0, 0, 0, 0))},
    {"CHANCE", TX("EACH NOTE PLAYS WITH THIS CHANCE; KEEP: SOME NEVER DROPPED; LOCK: THE SAME ONES DROP FOR N PASSES; QUIET: SOFTER "
               "NOTES DROP FIRST"), 4,
     KP(KR("AMOUNT", 0, 100, 70, F_PCT, ROLE_DENSITY), KL("KEEP", 3, 0, CKEEP_NAME), K("LOCK", 0, 16, 0, F_OFF0), K("QUIET", 0, 100, 0, F_PCT))},
    {"SHIFT", TX("MOVES NOTES, ON EVERY NTH STEP (OFFSET: WHICH OF THE N); IN KEY: BY THE KEY'S NOTES, NEVER LEAVING IT; ALTERNATE: "
              "UP, THEN DOWN"), 5,
     KP(K("SEMITONES", -24, 24, 12, F_SIGNED), K("EVERY", 1, 16, 1, F_NUM), K("IN KEY", 0, 1, 0, F_OFFON), K("OFFSET", 0, 15, 0, F_NUM),
        K("ALTERNATE", 0, 1, 0, F_OFFON))},
    {"SCALE", TX("PULLS NOTES INTO A SCALE: ONE OF ITS OWN, THE KEY (GLO), OR THE CHORD NOW (CHORDS, TONNETZ); LEAVE: SOME LEFT OUT "
              "OF IT; ROUND: WHICH WAY THEY MOVE; OUTSIDE: PULLED IN, OR DROPPED"), 5,
     KP(KL("ROOT", 12, 12, ROOTKEY_NAME), KL("SCALE", NSCALE + 1u, SC_THEKEY, SCALEKEY_NAME), K("LEAVE", 0, 100, 0, F_PCT),
        KL("ROUND", 2, 0, ROUND_NAME), KL("OUTSIDE", 1, 0, OUTSIDE_NAME))},
    {"MUTATE", TX("EVERY PASS A FEW STEPS CHANGE A LITTLE AND THE CHANGES STAY: THE LINE SLOWLY BECOMES ANOTHER (MOOG LABYRINTH). "
               "FREEZE KEEPS IT; HISTORY GOES BACK"), 5,
     KP(KR("AMOUNT", 0, 100, 25, F_PCT, ROLE_WILD), K("PITCH", 1, 12, 2, F_NUM), K("RHYTHM", 0, 100, 20, F_PCT),
      K("FREEZE", 0, 1, 0, F_OFFON), KL("HISTORY", 8, 0, HISTORY_NAME))},
    {"WEIGHTS", TX("HOW LIKELY EACH NOTE IS: A NOTE MOVES TO A LIKELIER ONE WITHIN REACH"), 13,
     KP(K("REACH", 0, 6, 2, F_NUM), K("C", 0, 100, 100, F_PCT), K("C#", 0, 100, 0, F_PCT), K("D", 0, 100, 40, F_PCT),
      K("D#", 0, 100, 70, F_PCT), K("E", 0, 100, 0, F_PCT), K("F", 0, 100, 50, F_PCT), K("F#", 0, 100, 0, F_PCT),
      K("G", 0, 100, 90, F_PCT), K("G#", 0, 100, 40, F_PCT), K("A", 0, 100, 0, F_PCT), K("A#", 0, 100, 50, F_PCT), K("B", 0, 100, 0, F_PCT))},
    {"RULES", TX("A NOTE PLAYS ONLY WHEN ITS RULE SAYS SO: A:B ON THE A-TH OF EVERY B PASSES, FIRST ON THE FIRST PASS, FILL "
              "WHILE SEL+ARP IS HELD, AFTER YES WHEN THE LAST RULE PLAYED. WHERE: WHICH STEPS IT JUDGES. OTHERWISE: A NO "
              "DROPPED, SOFTER OR AN OCTAVE DOWN; DROP: THE CHANCE A YES GOES ANYWAY; OFFSET: A:B'S PASSES MOVED ON; KEEP: "
              "THE ONE OR THE BEATS ALWAYS"), 8,
     KP(KL("RULE", 7, 0, RULE_NAME), K("A", 1, 8, 1, F_NUM), K("B", 2, 8, 2, F_NUM), KL("WHERE", 6, 0, WHERE_NAME),
        KL("OTHERWISE", 2, 0, OTHER_NAME), K("DROP", 0, 100, 0, F_PCT), K("OFFSET", 0, 7, 0, F_NUM), KL("KEEP", 2, 0, SKEEP_NAME))},
    {"CLIMB", TX("EACH PASS THE LINE MOVES ON BY INTERVAL, UP TO LIMIT SEMITONES: THEN BACK TO THE START (WRAP), DOWN AGAIN "
              "(FOLD) OR STAYING THERE (HOLD). IN KEY: IN THE KEY'S NOTES; DRUNK: EACH MOVE UP OR DOWN AT RANDOM, INSIDE LIMIT; "
              "WHERE: ALL ITS NOTES, OR THOSE ON OR OFF THE BEAT"), 7,
     KP(K("INTERVAL", -12, 12, 2, F_SIGNED), K("LIMIT", 1, 24, 12, F_NUM), KL("MODE", 2, 0, CLIMB_NAME), K("EVERY", 1, 16, 1, F_NUM),
        K("IN KEY", 0, 1, 0, F_OFFON), K("DRUNK", 0, 1, 0, F_OFFON), KL("WHERE", 2, 0, BEATS_NAME))},
    {"PATH", TX("THE ORDER THE STEPS PLAY IN: BACKWARD, THERE AND BACK (PINGPONG), ANY STEP (RANDOM), OR MOSTLY ON (WANDER); "
             "START: WHERE IT BEGINS; LENGTH: ONLY THE FIRST N STEPS; LOCK: RANDOM AND WANDER THE SAME FOR N PASSES"), 4,
     KP(KL("MODE", 4, 1, PATH_NAME), K("START", 1, 64, 1, F_NUM), K("LENGTH", 0, 64, 0, F_ALL0), K("LOCK", 0, 16, 0, F_OFF0))},
    {"ROTATE", TX("THE STEPS PLAY BY STEPS LATER (OR EARLIER); WITH EVERY, IT MOVES ON BY THAT MUCH AGAIN AND AGAIN. WITHIN: IN "
               "GROUPS OF N STEPS; BACK: AFTER N MOVES, FROM THE START AGAIN; BOUNCE: A FULL TURN, THEN BACK"), 5,
     KP(K("BY", -16, 16, 1, F_SIGNED), KL("EVERY", 16, 0, EVERY_NAME), K("WITHIN", 0, 16, 0, F_ALL0), K("BACK", 0, 16, 0, F_NEVER0),
        K("BOUNCE", 0, 1, 0, F_OFFON))},
    {"MIRROR", TX("INVERT: THE NOTES UPSIDE DOWN AROUND AXIS (AXIS FROM: THE KNOB, THE PASS'S FIRST NOTE, THE KEY'S ROOT; IN KEY: "
               "KEPT IN IT). BACKWARDS: THE NOTES IN THE OTHER ORDER, THE RHYTHM AS IT IS. WHICH: ALL, THE LAST HALF, ALTERNATE ONES"), 5,
     KP(KL("MODE", 2, 0, MIRROR_NAME), K("AXIS", 0, 127, 60, F_NOTE), K("IN KEY", 0, 1, 0, F_OFFON), KL("AXIS FROM", 2, 0, AXFROM_NAME),
        KL("WHICH", 2, 0, MWHICH_NAME))},
    {"RATCHET", TX("A NOTE PLAYS COUNT TIMES INSIDE ITS STEP, WITH THIS CHANCE. PITCH: EACH ONE MOVED SO FAR (IN KEY: BY THE "
                "KEY'S NOTES); ON: ALL, THE ACCENTS, THE BEATS OR THE OFFBEATS; SPAN: OVER 1-4 STEPS"), 7,
     KP(K("COUNT", 2, 8, 2, F_NUM), KR("CHANCE", 0, 100, 50, F_PCT, ROLE_WILD), KL("CURVE", 3, 0, CURVE_NAME), K("PITCH", -12, 12, 0, F_SIGNED),
        KL("ON", 3, 0, GON_NAME), K("SPAN", 1, 4, 1, F_NUM), K("IN KEY", 0, 1, 0, F_OFFON))},
    {"ECHO", TX("A NOTE COMES BACK, QUIETER EACH TIME; PITCH MOVES EACH ONE. ITS ECHOES RING ON THEIR OWN VOICES. IN KEY: PITCH "
             "IN THE KEY'S NOTES; SHORTER: EACH ECHO; WHICH: ALL, OR THE ACCENTS; DRIFT: EACH A LITTLE LATER, AS TAPE"), 8,
     KP(KL("TIME", 5, 2, TIME_NAME), K("REPEATS", 1, 6, 3, F_NUM), K("FADE", 0, 100, 40, F_PCT), K("PITCH", -12, 12, 0, F_SIGNED),
        K("IN KEY", 0, 1, 0, F_OFFON), K("SHORTER", 0, 100, 0, F_PCT), KL("WHICH", 1, 0, EWHICH_NAME), K("DRIFT", 0, 100, 0, F_PCT))},
    {"ARP", TX("THE STEP'S NOTES (OR THE CHORD, THE KEYS, A TRACK'S) OVER OCTAVES, ONE AFTER ANOTHER: RATE A HIT, OR AT ITS "
            "OWN SPEED. HOLD KEYS ON ITS TRACK: IT PLAYS THEM; LATCH KEEPS THEM"), 5,
     KP(KL("MODE", 7, 0, ARP_NAME), KL("RATE", 10, 0, RATE_NAME), K("OCTAVES", 1, 4, 2, F_NUM), KL("SOURCE", 10, 0, ARPSRC_NAME),
      K("LATCH", 0, 1, 0, F_OFFON))},
    {"HUMAN", TX("A LITTLE LATE AND A LITTLE UNEVEN, NOTE BY NOTE, AS A PLAYER WOULD; DRIFT: THE TIMING WANDERS SLOWLY; LENGTH: "
              "UNEVEN LENGTHS; ON TIME: ACCENTS OR THE BEATS KEPT ON THE GRID; LAID BACK: THE WHOLE TRACK A LITTLE BEHIND"), 6,
     KP(KR("TIME", 0, 100, 30, F_PCT, ROLE_WILD), K("VELOCITY", 0, 100, 30, F_PCT), K("DRIFT", 0, 100, 0, F_PCT), K("LENGTH", 0, 100, 0, F_PCT),
        KL("ON TIME", 2, 0, ONTIME_NAME), K("LAID BACK", 0, 100, 0, F_PCT))},
    {"GRACE", TX("A QUICK NOTE JUST BEFORE THE NOTE: THE SAME ONE (FLAM, DRAG: TWO) OR ONE ABOVE OR BELOW. ON: ALL, THE ACCENTS, "
              "THE BEATS OR THE OFFBEATS; SPACING: HOW EARLY; IN KEY: ABOVE AND BELOW BY THE KEY'S NOTES; FROM LAST: FROM THE NOTE BEFORE"), 6,
     KP(KL("KIND", 3, 0, GRACE_NAME), KR("CHANCE", 0, 100, 50, F_PCT, ROLE_WILD), KL("ON", 3, 0, GON_NAME), K("SPACING", 1, 6, 1, F_NUM),
        K("IN KEY", 0, 1, 0, F_OFFON), K("FROM LAST", 0, 1, 0, F_OFFON))},
    {"STRUM", TX("A CHORD'S NOTES ONE AFTER ANOTHER, SPEED 48THS OF A STEP APART. FADE: EACH LATER ONE SOFTER; CURVE: EVEN, FASTER "
              "OR SLOWER AS IT GOES; RING: EACH HELD TO THE LAST ONE'S END; LOOSE: THE GAPS UNEVEN"), 6,
     KP(K("SPEED", 1, 12, 3, F_NUM), KL("DIRECTION", 3, 0, STRUM_NAME), K("FADE", 0, 100, 0, F_PCT), KL("CURVE", 2, 0, CURVE_NAME),
        K("RING", 0, 1, 0, F_OFFON), K("LOOSE", 0, 100, 0, F_PCT))},
    {"SHUFFLE", TX("THE STEPS TRADE PLACES: IN PAIRS, BY BEATS, BY HALVES, OR AT RANDOM (A NEW ORDER EVERY N PASSES). KEEP: THE ONE "
                "OR THE BEATS IN PLACE; ALTERNATE: EVERY OTHER PASS STRAIGHT; LEAVE: SOME STEPS IN PLACE; FROM: ONLY FROM THAT STEP ON"), 6,
     KP(KL("MODE", SHUFFLE_HI, 0, SHUFFLE_NAME), K("EVERY", 1, 16, 4, F_NUM), KL("KEEP", 2, 0, SKEEP_NAME), K("ALTERNATE", 0, 1, 0, F_OFFON),
        K("LEAVE", 0, 100, 0, F_PCT), K("FROM", 1, 16, 1, F_NUM))},
    {"CONNECT", TX("FILLS RESTS WITH NOTES LEADING TO THE NEXT ONE: A LINE, OR A STEP BELOW OR ABOVE IT. WHERE: EVERY REST, OR ONLY "
                "JUST BEFORE OR JUST AFTER A NOTE; IN KEY; LONGEST: ONLY RESTS SO LONG; LEGATO: SLIDING IN, HELD TO THE NEXT"), 6,
     KP(KR("AMOUNT", 0, 100, 50, F_PCT, ROLE_DENSITY), KL("STYLE", 3, 0, CONNECT_NAME), KL("WHERE", 2, 0, CWHERE_NAME),
        K("IN KEY", 0, 1, 0, F_OFFON), K("LONGEST", 0, 15, 0, F_ALL0), K("LEGATO", 0, 1, 0, F_OFFON))},
    {"DYNAMIC", TX("LOUDER AND SOFTER OVER THE PASS: RISING, FALLING, AN ARCH, A WAVE EACH BAR, THE BEATS, RANDOM, THE OFFBEATS, OR "
                "A SWELL EACH BEAT. OVER: SO MANY PASSES; LENGTH: THE SOFT ONES SHORTER; ALTERNATE: EVERY OTHER TIME UPSIDE DOWN"), 5,
     KP(KL("SHAPE", 7, 2, SHAPE_NAME), K("DEPTH", 0, 100, 50, F_PCT), K("OVER", 1, 8, 1, F_NUM), K("LENGTH", 0, 1, 0, F_OFFON),
        K("ALTERNATE", 0, 1, 0, F_OFFON))},
    {"MERGE", TX("ANOTHER TRACK'S NOTES PLAY HERE TOO, WITH THIS TRACK'S SOUND. LATER: SO MANY STEPS AFTER IT, A CANON; WHERE: "
              "ALWAYS, ONLY IN THIS TRACK'S RESTS OR ONLY ON ITS NOTES; IN KEY; SOFTER"), 7,
     KP(KTRK, K("SEMITONES", -24, 24, 0, F_SIGNED), KR("CHANCE", 0, 100, 100, F_PCT, ROLE_DENSITY), K("LATER", 0, 16, 0, F_NUM),
        KL("WHERE", 2, 0, MWHERE_NAME), K("IN KEY", 0, 1, 0, F_OFFON), K("SOFTER", 0, 100, 0, F_PCT))},
    {"TIDES", TX("LOUDER WHEN ANOTHER TRACK HAS BEEN BUSY (OVER THE LAST 16THS), SOFTER WHEN IT HAS BEEN QUIET. WAY: WITH IT, "
              "OR AGAINST IT; LENGTH: LONGER AND SHORTER TOO; THIN: NOTES DROPPED WHEN QUIET; HEARS: THAT ONE, OR ALL THE OTHERS"), 7,
     KP(KTRK, K("OVER", 4, 64, 16, F_NUM), K("DEPTH", 0, 100, 60, F_PCT), KL("WAY", 1, 0, WITH_NAME), K("LENGTH", 0, 1, 0, F_OFFON),
        K("THIN", 0, 100, 0, F_PCT), KL("HEARS", 1, 0, HEARS_NAME))},
    {"GHOSTS", TX("QUIET NOTES IN THE RESTS: THE LAST NOTE AGAIN, SOFT AND SHORT. WHERE: EVERY REST, THE OFFBEATS, OR JUST "
               "BEFORE A NOTE; NOTE: THE LAST, THE NEXT, A NEIGHBOUR IN THE KEY OR ITS ROOT; LENGTH; DOUBLE: SOME AS TWO 32NDS"), 7,
     KP(KR("CHANCE", 0, 100, 30, F_PCT, ROLE_DENSITY), K("VELOCITY", 5, 80, 30, F_NUM), K("OCTAVE", -2, 2, 0, F_SIGNED),
        KL("WHERE", 2, 0, GWHERE_NAME), KL("NOTE", 3, 0, GNOTE_NAME), K("LENGTH", 6, 48, 6, F_STEP48), K("DOUBLE", 0, 100, 0, F_PCT))},
    {"KEYED", TX("FOLLOWS ANOTHER TRACK'S KEY: WRITTEN AROUND ROOT, MOVED TO WHERE ITS LAST NOTE IS. WHEN: EACH NOTE, BEAT OR BAR; "
              "IN KEY: THEN INTO THE KEY; MOVES: THE NEAREST WAY, UP OR DOWN; OCTAVES: ITS OCTAVE TOO"), 6,
     KP(KTRK, K("ROOT", 0, 11, 0, F_ROOT), KL("WHEN", 2, 0, KWHEN_NAME), K("IN KEY", 0, 1, 0, F_OFFON), KL("MOVES", 2, 0, ROUND_NAME),
        K("OCTAVES", 0, 1, 0, F_OFFON))},
    {"PHASE", TX("THE TIMING DRIFTS SLOWLY LATER AND BACK, OVER DRIFT PASSES (STEVE REICH). SHAPE: AND BACK, ONE WAY (THEN A JUMP "
              "BACK) OR WANDER; OFFSET: SO MANY PASSES ON; ON TIME: THE ACCENTS OR BEATS KEPT ON THE GRID"), 5,
     KP(K("DRIFT", 1, 64, 8, F_NUM), K("DEPTH", 0, 48, 12, F_STEP48), KL("SHAPE", 2, 0, PHSHAPE_NAME), K("OFFSET", 0, 63, 0, F_NUM),
        KL("ON TIME", 2, 0, ONTIME_NAME))},
    {"HARMONY", TX("ADDS NOTES IN THE KEY (GLO) ABOVE OR BELOW EACH NOTE: A THIRD, A FIFTH, A CHORD... ON: ALL, THE ACCENTS, "
                "THE BEATS OR THE OFFBEATS; OCTAVE: THE ADDED ONES MOVED, OPEN; EVERY: EACH NTH NOTE; LATER: STRUMMED"), 7,
     KP(KL("ADD", 6, 0, ADD_NAME), KL("WHERE", 1, 0, BELOW_NAME), K("LEVEL", 10, 100, 80, F_PCT), KL("ON", 3, 0, GON_NAME),
        K("OCTAVE", -2, 2, 0, F_SIGNED), K("EVERY", 1, 8, 1, F_NUM), K("LATER", 0, 12, 0, F_STEP48))},
    {"FORM", TX("A SONG'S FORM FROM WHAT PLAYS: EACH LETTER'S FIRST TIME IS KEPT, AND PLAYS AGAIN WHEN THE LETTER COMES BACK. "
             "BARS: PASSES A LETTER. RENEW: NEW MATERIAL, SO MANY TIMES ROUND. VARY: EACH RETURN A LITTLE CHANGED; B SHIFT: "
             "THE B MOVED; FILL: EACH SECTION'S LAST BAR ENDS IN A FILL"), 6,
     KP(KL("SHAPE", 8, 0, FORM_NAME), K("BARS", 1, 8, 2, F_NUM), KL("RENEW", 3, 0, RENEW_NAME), K("VARY", 0, 100, 0, F_PCT),
        K("B SHIFT", -12, 12, 0, F_SIGNED), K("FILL", 0, 1, 0, F_OFFON))},
    {"ERODE", TX("NOTES FALL AWAY, PASS BY PASS, ALWAYS THE SAME ONES FIRST, DOWN TO FLOOR; BLOOM: THEN THEY GROW BACK. KEEP: "
              "THE ONE OR THE BEATS NEVER GO; ORDER: THE SAME, RANDOM EACH TIME, FROM THE END OR THE SOFTEST FIRST; SOFTEN: "
              "FADING BEFORE THEY GO; HOLD: SO MANY PASSES AT THE FLOOR"), 7,
     KP(K("RATE", 1, 50, 10, F_PCT), K("FLOOR", 0, 100, 20, F_PCT), K("BLOOM", 0, 1, 1, F_OFFON), KL("KEEP", 2, 0, SKEEP_NAME),
        KL("ORDER", 3, 0, EORDER_NAME), K("SOFTEN", 0, 1, 0, F_OFFON), K("HOLD", 0, 16, 0, F_NUM))},
    {"WARP", TX("TIMING LIKE A WORN TAPE: WOW SWAYS IT SLOWLY, FLUTTER SHAKES IT, DROPOUT LOSES NOTES AND LEVEL. RATE: THE "
             "SWAY FASTER; AGE: WORN IN OVER SO MANY PASSES; SMEAR: THE LENGTHS UNEVEN; STOPS: A TAPE STOP EVERY 4, 8 OR 16 BARS"), 7,
     KP(KR("WOW", 0, 100, 40, F_PCT, ROLE_WILD), K("FLUTTER", 0, 100, 30, F_PCT), K("DROPOUT", 0, 100, 10, F_PCT), K("RATE", 1, 8, 1, F_NUM),
        K("AGE", 0, 16, 0, F_NUM), K("SMEAR", 0, 100, 0, F_PCT), KL("STOPS", 3, 0, STOPS_NAME))},
    {"XY", TX("THE STEPS AS A GRID, WIDTH WIDE: PLAYED DOWN ITS COLUMNS, AS A SNAKE, BY DIAGONALS, ROUND A SPIRAL, BY A KNIGHT'S "
           "JUMPS OR WANDERING. FLIP: ACROSS, UP-DOWN OR BOTH; CYCLE: THE NEXT PATH EVERY N PASSES; START: FROM THAT STEP"), 5,
     KP(K("WIDTH", 2, 16, 4, F_NUM), KL("PATH", 5, 0, XY_NAME), KL("FLIP", 3, 0, FLIP_NAME), K("CYCLE", 0, 16, 0, F_NEVER0),
        K("START", 1, 16, 1, F_NUM))},
    {"DUCK", TX("SOFTER (OR GONE) WHEN ANOTHER TRACK HITS, BACK OVER LENGTH 16THS: A SIDECHAIN, ON THE NOTES. ACCENTS: ONLY ITS "
             "ACCENTED HITS; INVERT: LOUDER, NOT SOFTER"), 6,
     KP(KTRK, K("DEPTH", 0, 100, 70, F_PCT), K("DROP", 0, 100, 0, F_PCT), K("LENGTH", 1, 8, 2, F_NUM),
        K("ACCENTS", 0, 1, 0, F_OFFON), K("INVERT", 0, 1, 0, F_OFFON))},
    {"GROOVE", TX("SWING AND FEEL FOR THIS TRACK: EACH SECOND 16TH LATER (54% TO 71%, TRIPLETS), LAID BACK, LOOSE, SWUNG 8THS, "
                "LAZY, DRAGGING OR BROKEN. SOFTER, SHORTER: THE LATE ONES; RAMP: FROM STRAIGHT TO FULL OVER THE PASS"), 5,
     KP(KL("STYLE", GROOVE_HI, 0, GROOVE_NAME), K("AMOUNT", 0, 100, 100, F_PCT), K("SOFTER", 0, 100, 0, F_PCT), K("SHORTER", 0, 100, 0, F_PCT),
        K("RAMP", 0, 1, 0, F_OFFON))},
    {"REPEAT", TX("BEAT REPEAT: AT START, A SLICE OF WHAT PLAYS, AGAIN AND AGAIN FOR LENGTH BEATS; SHRINK: EACH TIME HALF AS "
               "LONG. PITCH, FADE: EACH TIME. WHEN EVERY 4: A FILL"), 6,
     KP(KL("SLICE", 4, 1, SLICE_NAME), KL("START", 4, 2, START_NAME), K("LENGTH", 1, 16, 2, F_NUM), K("SHRINK", 0, 1, 0, F_OFFON),
      K("PITCH", -12, 12, 0, F_SIGNED), K("FADE", 0, 100, 0, F_PCT))},
    {"HOCKET", TX("TRACKS TAKE TURNS AT TRACK'S LINE: SPLIT INTO OF PARTS, THIS ONE PLAYS PART. ON TRACK ITSELF: THE OTHER "
               "TURNS ARE HEARD, NOT PLAYED. OCTAVE: ITS TURNS UP OR DOWN ONE; SWAP: THE PARTS MOVE ROUND EVERY N PASSES; "
               "DOUBLE: THE CHANCE IT PLAYS ANOTHER'S TURN TOO"), 7,
     KP(KTRK, K("PART", 1, 4, 1, F_NUM), K("OF", 2, 4, 2, F_NUM), KL("TURNS", 4, 0, TURNS_NAME),
        KL("OCTAVE", 2, 0, HOCT_NAME), K("SWAP", 0, 16, 0, F_NEVER0), K("DOUBLE", 0, 100, 0, F_PCT))},
    {"ACCENTS", TX("ACCENTS OF ITS OWN: PULSES SPREAD OVER LENGTH STEPS, COUNTED ON AND ON, SO 3 OR 5 PULL AGAINST THE BAR. "
                "THE REST SOFTER BY DEPTH. LONGER: THE ACCENTS HELD; ROTATE: A STEP ON EVERY N PASSES; DROP: THE CHANCE "
                "ONE OF THE REST GOES"), 7,
     KP(K("LENGTH", 2, 16, 3, F_NUM), K("PULSES", 1, 16, 1, F_NUM), K("DEPTH", 0, 100, 50, F_PCT), K("SHIFT", 0, 15, 0, F_NUM),
        K("LONGER", 0, 100, 0, F_PCT), K("ROTATE", 0, 16, 0, F_NEVER0), K("DROP", 0, 100, 0, F_PCT))},
    {"SPEED", TX("THE TRACK AT ANOTHER SPEED, STILL IN TIME WITH THE REST: HALF, DOUBLE, DOTTED, TRIPLETS, QUARTER. WHEN: "
              "SOMETIMES, EVERY NTH PASS, OR A FILL. FOR: ONLY THE BAR'S FIRST N BEATS; OFFSET: STEPS ON INTO THE TRACK; REVERSE: "
              "FROM ITS END"), 4,
     KP(KL("SPEED", 4, 0, SPEED_NAME), K("FOR", 0, 3, 0, F_ALL0), K("OFFSET", 0, 63, 0, F_NUM), K("REVERSE", 0, 1, 0, F_OFFON))},
#ifdef RECESS
    {"FILL", TX("A FILL AT THE END OF EVERY N BARS (AND WHILE FILL): A ROLL, A BUILD, SCATTERED, OR A RAMP OF DOUBLES. SPEED: "
             "16THS, 32NDS OR TRIPLETS; LANDING: THE STEP AFTER IT ACCENTED; SKIP: THE CHANCE ONE DOESN'T COME"), 7,
     KP(KL("KIND", 3, 0, FILL_NAME), KL("EVERY", 4, 2, FEVERY_NAME), K("STEPS", 2, 16, 4, F_NUM), KR("AMOUNT", 0, 100, 70, F_PCT, ROLE_DENSITY),
        KL("SPEED", 2, 0, FSPEED_NAME), K("LANDING", 0, 1, 0, F_OFFON), K("SKIP", 0, 100, 0, F_PCT))},
    {"RECALL", TX("REMEMBERS ITS LAST PASSES; NOW AND THEN ONE COMES BACK FOR A WHILE. SOFTER: WHAT COMES BACK; WHICH: ONE AT "
               "RANDOM, THE OLDEST, OR THE ONE BEFORE LAST; BOTH: ITS OWN HITS TOO"), 6,
     KP(KR("CHANCE", 0, 100, 25, F_PCT, ROLE_WILD), K("MEMORY", 2, 8, 4, F_NUM), K("HOLD", 1, 4, 1, F_NUM),
        K("SOFTER", 0, 100, 0, F_PCT), KL("WHICH", 2, 0, RWHICH_NAME), K("BOTH", 0, 1, 0, F_OFFON))},
    {"PREY", TX("CHASES THE LANE WITH: PLAYS A FEW STEPS AFTER IT, AND GETS OUT OF ITS WAY. SOFTER: WHAT IT ADDS; BOLD: LESS "
             "OFTEN OUT OF ITS WAY; AHEAD: SO MANY STEPS BEFORE IT"), 6,
     KP(KL("WITH", 17, 0, WITHL_NAME), K("DELAY", 1, 4, 1, F_NUM), KR("CHANCE", 0, 100, 60, F_PCT, ROLE_DENSITY),
        K("SOFTER", 0, 100, 0, F_PCT), K("BOLD", 0, 100, 0, F_PCT), K("AHEAD", 0, 1, 0, F_OFFON))},
    {"FLOCK", TX("MOVES WITH THE FLOCK: A LONE HIT SLIDES TO WHERE THE OTHERS PLAY; SPACE: NOT INTO A CROWD. WAY: LATER, "
              "EARLIER (ITS STEPS'), EITHER; JOIN: THE CHANCE IT PLAYS WHERE THEY DO; CROWD: SO MANY OF THEM"), 6,
     KP(KL("WITH", 17, 16, WITHL_NAME), KR("PULL", 0, 100, 40, F_PCT, ROLE_WILD), K("SPACE", 0, 100, 20, F_PCT),
        KL("WAY", 2, 0, FWAY_NAME), K("JOIN", 0, 100, 0, F_PCT), K("CROWD", 3, 6, 3, F_NUM))},
    {"TERRITORY", TX("KEEPS OUT OF THE OTHERS' STEPS, AND CLAIMS EMPTY GROUND. WHERE: IT CLAIMS ANYWHERE, ON THE BEAT OR OFF "
                  "IT; SOFTER: WHAT IT CLAIMS; BORDER: THE STEPS BESIDE THEIRS TOO"), 6,
     KP(KL("WITH", 17, 16, WITHL_NAME), K("KEEP OUT", 0, 100, 70, F_PCT), KR("CLAIM", 0, 100, 15, F_PCT, ROLE_DENSITY),
        KL("WHERE", 2, 0, TWHERE_NAME), K("SOFTER", 0, 100, 0, F_PCT), K("BORDER", 0, 1, 0, F_OFFON))},
#endif
    {"PEDAL", TX("EVERY NTH NOTE GOES BACK TO A PEDAL NOTE (REPLACE), OR ONE COMES HALF A STEP AFTER IT (BETWEEN), OR WITH IT "
              "(UNDER). THE KEY'S ROOT, THE CHORD'S, THE LOWEST IT HEARS, OR ITS NOTE. COUNTED FROM EACH PASS"), 5,
     KP(K("EVERY", 1, 8, 2, F_NUM), KL("STYLE", 2, 0, PSTYLE_NAME), KL("PEDAL", 3, 0, PEDAL_NAME), K("OCTAVE", 1, 6, 2, F_NUM),
      K("NOTE", 0, 127, 36, F_NOTE))},
    {"CC OUT", TX("EACH STEP THAT PLAYS ALSO SENDS A MIDI CC: ITS VELOCITY, ITS NOTE, ITS OWN 16 VALUES (STEP BY STEP), "
               "RANDOM, OR A MODULATOR. ON THE TRACK'S CHANNEL (OR ONE OF ITS OWN), WHATEVER OUTPUT IS"), 19,
     KP(K("CC", 0, 127, 74, F_NUM), K("SOURCE", 0, 11, 0, F_CCSRC), K("CHANNEL", 0, 16, 0, F_CHAN),
      K("STEP 1", 0, 127, 64, F_NUM), K("STEP 2", 0, 127, 64, F_NUM), K("STEP 3", 0, 127, 64, F_NUM), K("STEP 4", 0, 127, 64, F_NUM),
      K("STEP 5", 0, 127, 64, F_NUM), K("STEP 6", 0, 127, 64, F_NUM), K("STEP 7", 0, 127, 64, F_NUM), K("STEP 8", 0, 127, 64, F_NUM),
      K("STEP 9", 0, 127, 64, F_NUM), K("STEP 10", 0, 127, 64, F_NUM), K("STEP 11", 0, 127, 64, F_NUM), K("STEP 12", 0, 127, 64, F_NUM),
      K("STEP 13", 0, 127, 64, F_NUM), K("STEP 14", 0, 127, 64, F_NUM), K("STEP 15", 0, 127, 64, F_NUM), K("STEP 16", 0, 127, 64, F_NUM))},
    {"BUILD", TX("EVERY SO MANY BARS A RISER, ITS LAST LENGTH BARS: THE NOTES RATCHET (1, 2, 4, 8 A STEP), CLIMB RISE SEMITONES, "
              "LOUDER, THE FILTER OPENING; THEN GAP QUIET, AND THE DROP. EVERY TRACK'S BUILD COUNTS THE SAME BARS. RATCHETS: "
              "TO 8, TO 4, OR NONE; IMPACT: THE DROP'S FIRST STEP ACCENTED; DOWN: IT FALLS"), 7,
     KP(KL("EVERY", 3, 1, BEVERY_NAME), K("LENGTH", 1, 8, 2, F_NUM), K("RISE", 0, 24, 12, F_NUM), KL("GAP", 3, 1, BGAP_NAME),
        KL("RATCHETS", 2, 0, RATCH_NAME), K("IMPACT", 0, 1, 0, F_OFFON), K("DOWN", 0, 1, 0, F_OFFON))},
    {"BIRDS", TX("EACH NOTE (CHANCE OF THEM) A BIRD'S CALL, HIGH UP: QUICK NOTES IN THE KEY, CHIRPING UP, FALLING, TRILLING, "
              "WARBLING, A CUCKOO'S THIRD, TWO BIRDS ANSWERING; DAWN: ALL OF THEM. SOFTER; WITH NOTE: THE NOTE STILL UNDER "
              "ITS CALL; SLOW: A CALL OVER TWO STEPS"), 7,
     KP(KL("CALL", 6, 6, CALL_NAME), K("NOTES", 2, 8, 4, F_NUM), K("HIGH", 0, 3, 2, F_NUM), K("CHANCE", 0, 100, 60, F_PCT),
        K("SOFTER", 0, 100, 0, F_PCT), K("WITH NOTE", 0, 1, 0, F_OFFON), K("SLOW", 0, 1, 0, F_OFFON))},
#ifdef RECESS
    {"ORNAMENT", TX("THE DRUMMER'S ORNAMENTS: A FLAM (A SOFT GRACE JUST BEFORE), A DRAG (TWO), A RUFF (THREE), A ROLL ACROSS THE STEP; "
                 "ON EVERY HIT OR THE ACCENTS, CHANCE OF THEM. QUIETER: THE GRACES; WIDE: THEM FURTHER APART"), 6,
     KP(KL("KIND", 4, 0, ORN_NAME), KL("ON", 1, 0, OON_NAME), KL("SPEED", 2, 0, OSPEED_NAME), K("CHANCE", 0, 100, 50, F_PCT),
        K("QUIETER", 0, 100, 0, F_PCT), K("WIDE", 1, 4, 1, F_NUM))},
#else
    {"ORNAMENT", TX("A NOTE AT LEAST SO LONG ORNAMENTED: A TRILL WITH THE NOTE ABOVE (ALL ITS LENGTH), A MORDENT (UP AND BACK), A "
                 "LOWER ONE, A TURN (ABOVE, IT, BELOW, IT); IN THE KEY, CHANCE OF THEM. INTERVAL: ITS NEIGHBOUR 1-3 KEY NOTES "
                 "AWAY; SOFTER: ALL BUT ITS FIRST"), 6,
     KP(KL("KIND", 4, 0, ORN_NAME), KL("AT LEAST", 3, 0, OON_NAME), KL("SPEED", 2, 0, OSPEED_NAME), K("CHANCE", 0, 100, 50, F_PCT),
        K("INTERVAL", 1, 3, 1, F_NUM), K("SOFTER", 0, 100, 0, F_PCT))},
#endif
    {"TRADE", TX("EVERY OTHER SO MANY BARS IT PLAYS ANOTHER'S PART: ITS NOTES (ON ITS OWN RHYTHM), ITS RHYTHM (WITH ITS OWN NOTES), "
              "OR BOTH; KEEP: MOVED BY OCTAVES TO ITS OWN RANGE. TWO TRADING WITH EACH OTHER: A SWAP. FLIP: THE OTHER BARS; "
              "OWN: THE CHANCE A STEP KEEPS ITS OWN; OCTAVE: WHAT IT TAKES UP OR DOWN ONE"), 7,
     KP(KTRK, KL("EVERY", 3, 1, TEVERY_NAME), KL("TAKE", 2, 2, TAKE_NAME), KL("REGISTER", 1, 0, TREG_NAME),
        K("FLIP", 0, 1, 0, F_OFFON), K("OWN", 0, 100, 0, F_PCT), KL("OCTAVE", 2, 0, HOCT_NAME))},
    {"JACKPOT", TX("EVERY SO MANY BARS THREE REELS SPIN: PITCH (AN OCTAVE UP OR DOWN, A FIFTH), TIME (DOUBLE, HALF, RATCHET, LATE), "
                "FEEL (ACCENTS, SWING, A BREAK, SHORT), FOR THOSE BARS; BLANKS BY ODDS. THREE ALIKE: THE JACKPOT, A FILL. REELS: ONE "
                "HELD BLANK; LUCK: A REEL COPIES THE ONE BEFORE; NO BREAK; PRIZE: RISING, A ROLL OR AN OCTAVE"), 6,
     KP(KL("EVERY", 3, 1, TEVERY_NAME), K("ODDS", 0, 100, 50, F_PCT), KL("REELS", 3, 0, REELS_NAME), K("LUCK", 0, 100, 0, F_PCT),
        K("NO BREAK", 0, 1, 0, F_OFFON), KL("PRIZE", 2, 0, PRIZE_NAME))},
#ifndef RECESS
    {"TINTIN", TX("ARVO PART'S BELLS: WITH EACH NOTE, ONE OF A TRIAD'S THREE, NEVER ITS OWN. PLACE: THE NEAREST ABOVE OR BELOW IT, THE "
               "ONE PAST THAT, OR ABOVE AND BELOW BY TURNS; TRIAD: THE KEY'S (IT NEVER CHANGES) OR THE CHORD NOW'S; LATER: THE "
               "BELL AFTER ITS NOTE; ON: ALL, THE ACCENTS, THE BEATS OR THE OFFBEATS"), 6,
     KP(KL("PLACE", 4, 0, TPLACE_NAME), KL("TRIAD", 1, 0, TRIAD_NAME), K("LEVEL", 10, 100, 70, F_PCT), K("LATER", 0, 48, 0, F_STEP48),
        K("OCTAVE", -2, 2, 0, F_SIGNED), KL("ON", 3, 0, GON_NAME))},
    {"WORN", TX("A TAPE LOOP FALLING APART: EACH TIME ROUND EVERY STEP IS A LITTLE MORE WORN, DARKER, QUIETER, LATER, THEN A HOLE, "
             "EACH AT ITS OWN PACE. NEW TAPE: AS IT WAS, EVERY SO MANY PASSES; DULL, QUIET, HOLES, SAG: HOW FAR EACH GOES; KEEP: "
             "THE ONE OR THE BEATS NEVER A HOLE"), 7,
     KP(K("RATE", 1, 100, 25, F_PCT), K("NEW TAPE", 0, 64, 16, F_NEVER0), K("DULL", 0, 100, 70, F_PCT), K("QUIET", 0, 100, 50, F_PCT),
        K("HOLES", 0, 100, 50, F_PCT), K("SAG", 0, 100, 30, F_PCT), KL("KEEP", 2, 0, SKEEP_NAME))},
#endif
};

uint32_t quantize(uint32_t p, uint32_t root, uint32_t scale) { return quantize_mask(p, root, SCALE_MASK[scale < NSCALE ? scale : 0]); }

uint32_t quantize_mask(uint32_t p, uint32_t root, uint32_t mask)
{
    uint32_t d = (p + 12u - root % 12u) % 12u;
    int32_t off;
    for (off = 0; off < 7; off++) {                     /* the nearest degree, down first */
        if (mask & (1u << ((d + 12u - (uint32_t)off) % 12u))) return p >= (uint32_t)off ? p - (uint32_t)off : p;
        if (mask & (1u << ((d + (uint32_t)off) % 12u))) return p + (uint32_t)off <= 127u ? p + (uint32_t)off : p;
    }
    return p;
}

uint16_t key_mask(void) { return SCALE_MASK[mood_now < NSCALE ? mood_now : 0]; }
static uint32_t quantize_dir(uint32_t p, uint32_t root, uint32_t mask, int32_t dir)   /* the next degree up (or down) */
{
    uint32_t d = (p + 12u - root % 12u) % 12u, off;
    if (!(mask & 0xFFFu)) return p;
    for (off = 0; off < 12u; off++) {
        uint32_t q = dir > 0 ? (d + off) % 12u : (d + 12u - off) % 12u;
        if (mask & (1u << q)) return dir > 0 ? (p + off <= 127u ? p + off : p) : (p >= off ? p - off : p);
    }
    return p;
}
uint32_t key_steps(uint32_t p, int32_t by)       /* p moved by the key's notes (into it first) */
{
    uint32_t mask = key_mask(), root = key_now % 12u;
    int32_t q = (int32_t)quantize_mask(p, root, mask), dir = by < 0 ? -1 : 1, k;
    if (!(mask & 0xFFFu)) return (uint32_t)clamp_note(q + by);
    for (k = 0; k != by; k += dir) {
        do q += dir; while (q > 0 && q < 127 && !(mask & (1u << (((uint32_t)q + 12u - root) % 12u))));
        if (q <= 0 || q >= 127) break;
    }
    return (uint32_t)clamp_note(q);
}
static uint32_t hash3(uint32_t a, uint32_t b, uint32_t c)   /* (LOCK: the same dice for the same pass group and step) */
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}

static uint32_t key_degrees(uint8_t *deg)               /* the key's notes, semitones above its root */
{
    uint32_t m = 0, i, mask = key_mask();
    for (i = 0; i < 12u; i++) if (mask & (1u << i)) deg[m++] = (uint8_t)i;
    return m ? m : 1u;
}

static int32_t key_off(const uint8_t *deg, uint32_t m, int32_t i)   /* the i-th note of the key, any octave */
{
    int32_t o = i >= 0 ? i / (int32_t)m : -((-i + (int32_t)m - 1) / (int32_t)m);
    return deg[i - o * (int32_t)m] + 12 * o;
}

uint32_t degree_move(uint32_t p, int32_t k)
{
    uint8_t deg[12];
    uint32_t m = key_degrees(deg);
    int32_t rel = (int32_t)p - (int32_t)key_now, i, best = 0, bd = 999;
    for (i = (rel / 12 - 1) * (int32_t)m; i <= (rel / 12 + 1) * (int32_t)m; i++) {   /* the key's note nearest p */
        int32_t d = key_off(deg, m, i) - rel;
        if ((d < 0 ? -d : d) < bd) { bd = d < 0 ? -d : d; best = i; }
    }
    return clamp_note((int32_t)key_now + key_off(deg, m, best + k) + (rel - key_off(deg, m, best)));
}

#define KN(c, s, kind, i) knob_of(c, s, kind, i)
static uint32_t span_lo(int32_t lo, int32_t hi) { return (uint32_t)(lo < hi ? lo : hi); }
static uint32_t span_hi(int32_t lo, int32_t hi) { return (uint32_t)(lo < hi ? hi : lo); }

/* ---- what plays only while playing: per track ---- */
#define NHIST 8u
/* MUTATE's past and FORM's kept letters: 1.0 and 1.5 KB each, so not one a track but a pool: OLDSCHOOL's six and four, for
 * the tracks and lanes that have the module (any more: MUTATE without its HISTORY, FORM as it plays) */
#ifdef RECESS
#define NMUT (NTRACK + 2u)
#define NFORM (NTRACK + 2u)
#else
#define NMUT 6u
#define NFORM 4u
#endif
#define NROWS NSEQ                                      /* (row_of: none) */
static uint8_t mut_hist[NMUT][NHIST][MAXSTEP];           /* MUTATE: its pitch offsets, pass by pass (the newest at head) */
static uint8_t mut_hbits[NMUT][NHIST][MAXSTEP / 8u];
static uint8_t mut_head[NMUT], mut_n[NMUT], mut_back[NMUT];

static uint8_t rule_yes[NSEQ];                          /* RULES: what the last rule said (AFTER YES / NO) */
typedef struct { uint8_t pitch, vel, gate, flags; } kept_t;
static kept_t form_kept[NFORM][3][MAXSTEP];             /* FORM: each letter's first time (the track's first FORM) */
static uint8_t form_has[NFORM][3], form_mode[NFORM], form_L[NFORM];   /* mode: 0 as it plays, 1 keeping, 2 again */
static uint8_t mut_own[NMUT], form_own[NFORM];          /* whose each is (a track or a lane; 0xFF: free) */

static int fx_in(uint32_t t, uint32_t type)             /* t has an FX of this type */
{
    uint32_t k;
    for (k = 0; k < NFX; k++) if (slot_of(t, KIND_FX, k)->type == type) return 1;
    return 0;
}
static uint32_t row_of(uint32_t t, uint32_t type, int claim)   /* t's memory; NROWS: none (all taken) */
{
    uint8_t *own = type == F_MUTATE ? mut_own : form_own;
    uint32_t i, n = type == F_MUTATE ? NMUT : NFORM;
    for (i = 0; i < n; i++) if (own[i] == t) return i;
    if (!claim) return NROWS;
    for (i = 0; i < n; i++)
        if (own[i] >= NSEQ || !fx_in(own[i], type)) {   /* free, or its track has none now: this one's, from new */
            own[i] = (uint8_t)t;
            if (type == F_MUTATE) mut_n[i] = mut_back[i] = mut_head[i] = 0;
            else form_has[i][0] = form_has[i][1] = form_has[i][2] = form_mode[i] = 0;
            return i;
        }
    return NROWS;
}

void mods_reset(void)
{
    uint32_t t;
    for (t = 0; t < NMUT; t++) { mut_n[t] = 0; mut_back[t] = 0; mut_own[t] = 0xFFu; }
    for (t = 0; t < NFORM; t++) { form_has[t][0] = form_has[t][1] = form_has[t][2] = 0; form_mode[t] = 0; form_own[t] = 0xFFu; }
    for (t = 0; t < NSEQ; t++) rule_yes[t] = 0;
    play_reset();
}

static uint32_t reg16b(const slot_t *s) { return (uint32_t)s->bits[2] | (uint32_t)s->bits[3] << 8; }
static void put16b(slot_t *s, uint32_t v) { s->bits[2] = (uint8_t)v; s->bits[3] = (uint8_t)(v >> 8); }

/* ---- other tracks ---- */
int mod_hears(uint32_t kind, uint32_t type)
{
    if (kind == KIND_RH) return type == R_FOLLOW || type == R_CANON || type == R_REPLY
#ifndef RECESS
        || type == R_GAPS
#endif
        ;
    if (kind == KIND_PI) return type == P_FOLLOW || type == P_CANON || type == P_REPLY || type == P_COUNTER;
    return type == F_MERGE || type == F_TIDES || type == F_KEYED || type == F_DUCK || type == F_HOCKET;
}

static int is_hit(const disp_t *d) { return d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED; }

static uint32_t heard_at(const ctx_t *c, uint32_t x, uint32_t back)   /* what track x played back 16ths ago */
{
    x = HX(x);
    if (c->preview) {                                   /* not playing: its last pass, as the screens show it */
        uint32_t lx = track_len(x);
        const disp_t *d = &disp[x][(c->st + lx * (back / lx + 1u) - back) % lx];
        return is_hit(d) ? d->played : REST;
    }
    if (back >= NHEARD) back = NHEARD - 1u;
    return heard[x][(eng_tick + NHEARD - back) % NHEARD];
}

uint32_t mk_hash(uint32_t a, uint32_t b, uint32_t c) { return hash3(a, b, c); }   /* (LOCK's dice, for the other files) */
static uint32_t heard_note(const ctx_t *c, uint32_t x, uint32_t back, int32_t by);
static uint32_t heard_more(ctx_t *c, slot_t *s, uint32_t back, int32_t by, uint32_t k)   /* FOLLOW, CANON, REPLY: the note heard,
                                                         * then from knob k on: IN KEY, RANGE (round C4), OWN (its own note), INVERT */
{
    uint32_t own = (uint32_t)KN(c, s, KIND_PI, k + 2u), w = c->tr->note[c->st % c->len], p = heard_note(c, (uint32_t)KN(c, s, KIND_PI, 0), back, 0);
    if (own && !c->preview && w <= 127u && chance(own)) return w;
    if (KN(c, s, KIND_PI, k + 3u)) p = (uint32_t)clamp_note(120 - (int32_t)p);
    p = fold_range(clamp_note((int32_t)p + by), (uint32_t)KN(c, s, KIND_PI, k + 1u));
    return KN(c, s, KIND_PI, k) ? quantize_mask(p, key_now, key_mask()) : p;
}
uint32_t fold_range(uint32_t p, uint32_t oct)          /* RANGE: into so many octaves round C4 (0: as it is) */
{
    uint32_t lo = 60u - 6u * oct, hi = 60u + 6u * oct;
    if (!oct) return p;
    while (p < lo) p += 12u;
    while (p >= hi) p -= 12u;
    return p;
}

static uint32_t heard_note(const ctx_t *c, uint32_t x, uint32_t back, int32_t by)   /* a note, never a rest */
{
    uint32_t p = heard_at(c, x, back);
    if (p > 127u) p = last_pitch[HX(x)];
    return clamp_note((int32_t)p + by);
}
uint32_t mod_heard(const ctx_t *c, uint32_t x, uint32_t back) { return heard_at(c, x, back); }
uint32_t mod_heard_note(const ctx_t *c, uint32_t x) { return heard_note(c, x, 0, 0); }

/* ---- chords: CHORDS (a progression in the key), TONNETZ (Riemann's moves) ---- */
typedef struct { int32_t r, t, f, s; } chord_t;         /* root, third, fifth, seventh: semitones above C-1 */

static void voice_chord(chord_t *ch, uint32_t voicing)
{
    if (voicing == 1u) { ch->t += 12; ch->s += 12; }    /* OPEN: the third an octave up */
    else if (voicing == 2u) { ch->r -= 12; ch->t += 12; ch->s += 12; }   /* SPREAD: the root down too */
}

static int32_t written_at(uint32_t t, uint32_t tick, int32_t st, uint32_t *idx)   /* WRITTEN: the note of its step now (or the
                                                         * last written before it, round the loop); -1: none written */
{
    const track_t *tr = TR(t % NSEQ);
    uint32_t len = track_len(t % NSEQ), k, at;
    if (len < 1u) len = 1u;
    if (st >= 0) at = (uint32_t)st;
    else {                                              /* (from outside: the step it played last; a 16th to come: that step) */
        uint32_t d = tr->div & 0x80u || !tr->div ? 1u : tr->div;
        at = pos[t % NSEQ] + (tick > eng_tick ? (tick - eng_tick) / d : 0u);
    }
    at %= len;
    for (k = 0; k < len; k++) {
        uint32_t i = (at + len - k) % len, n = tr->note[i % MAXSTEP];
        if (n <= 127u) { if (idx) *idx = i; return (int32_t)n; }
    }
    return -1;
}
static void chords_at2(const ctx_t *c, const slot_t *s, uint32_t tick, int32_t st, chord_t *ch)   /* CHORDS at a 16th (st: its
                                                         * step, playing; -1: from outside) */
{
    uint32_t pg = (uint32_t)KN(c, s, KIND_PI, 0), ty = (uint32_t)KN(c, s, KIND_PI, 5) % CT_N;
    uint8_t deg[12];
    uint32_t m = key_degrees(deg);
    int32_t d = 0, own = -1, base = 12 * (KN(c, s, KIND_PI, 4) + 1);
    if (pg == PG_THECHORD) {                            /* THE CHORD: the chord now, from its root up */
        uint32_t r = chord_root % 12u, i, n = 0;
        int32_t up[3] = {4, 7, 12};
        for (i = 1; i < 12u && n < 3u; i++) if (chord_mask >> ((r + i) % 12u) & 1u) up[n++] = (int32_t)i;
        ch->r = base + (int32_t)r; ch->t = ch->r + up[0]; ch->f = ch->r + up[1]; ch->s = ch->r + up[2];
        voice_chord(ch, (uint32_t)KN(c, s, KIND_PI, 3));
        return;
    }
    base += key_now;
    if (pg == PG_WRITTEN) {                             /* WRITTEN: its own steps, each note a chord's root */
        int32_t n = written_at(c->t, tick, st, 0);
        uint32_t rel = n < 0 ? 0u : (uint32_t)(n - (int32_t)key_now + 120) % 12u, i;
        if (n >= 0) for (own = (int32_t)rel, i = 0; i < m; i++) if (deg[i] == rel) { d = (int32_t)i; own = -1; break; }
    } else {
        const prog_t *pr = prog_of(pg);
        uint32_t dg = pr->deg[(tick / (16u * (uint32_t)KN(c, s, KIND_PI, 1))) % pr->n];
        if (dg >= 16u) own = (int32_t)(dg - 16u) % 12; else d = (int32_t)dg - 1;   /* (borrowed: its own major chord) */
    }
    if (own >= 0) {                                     /* (a root outside the key: its own major chord, borrowed) */
        ch->r = base + own; ch->f = ch->r + 7;
        ch->t = ch->r + (ty == CT_SUS2 ? 2 : ty == CT_SUS4 ? 5 : 4); ch->s = ch->r + (ty == CT_ADD9 ? 14 : 10);
    } else {
        ch->r = base + key_off(deg, m, d); ch->f = base + key_off(deg, m, d + 4);
        ch->t = base + key_off(deg, m, d + (ty == CT_SUS2 ? 1 : ty == CT_SUS4 ? 3 : 2));
        ch->s = base + key_off(deg, m, d + (ty == CT_ADD9 ? 8 : 6));
    }
    voice_chord(ch, (uint32_t)KN(c, s, KIND_PI, 3));
}
static void chords_at(const ctx_t *c, const slot_t *s, uint32_t tick, chord_t *ch) { chords_at2(c, s, tick, -1, ch); }
int chords_four(const slot_t *s)
{
    uint32_t ty = (uint32_t)slot_get(s, KIND_PI, 5);
    return slot_get(s, KIND_PI, 2) == 5 || (s->type == P_CHORDS && (ty == CT_SEVENTHS || ty == CT_ADD9));
}

static int key_is_minor(void) { uint16_t mk = key_mask(); return (mk & 8u) && !(mk & 16u); }

static void tonnetz_at(const ctx_t *c, const slot_t *s, chord_t *ch)   /* TONNETZ: the triad it has reached */
{
    uint32_t root = c->preview ? key_now : s->bits[0] % 12u, minor = c->preview ? (uint32_t)key_is_minor() : s->bits[1] & 1u;
    int32_t base = 12 * (KN(c, s, KIND_PI, 3) + 1) + (int32_t)root;
    ch->r = base; ch->t = base + (minor ? 3 : 4); ch->f = base + 7; ch->s = base + (minor ? 10 : 11);
}

void chord_now(uint32_t t, const slot_t *s, int32_t *rtfs)   /* (the screens) CHORDS or TONNETZ: the chord now */
{
    ctx_t c;
    chord_t ch;
    c.t = t % NSEQ; c.tr = TR(c.t); c.len = track_len(c.t); c.preview = 0; c.h = 0; c.pass = 0; c.pos = c.st = 0;
    c.dropped = REST; c.last = 60; c.nextra = 0; c.extra_of = REST;
    if (s->type == P_TONNETZ) tonnetz_at(&c, s, &ch); else chords_at(&c, s, eng_tick, &ch);
    rtfs[0] = ch.r; rtfs[1] = ch.t; rtfs[2] = ch.f; rtfs[3] = ch.s;
}
uint32_t chords_prog(uint32_t t, const slot_t *s, uint8_t *deg, uint32_t *now)   /* CHORDS: its progression (degrees), where it is */
{
    uint32_t pv = (uint32_t)slot_get(s, KIND_PI, 0);
    const prog_t *pg = prog_of(pv);
    uint32_t i, bars = (uint32_t)slot_get(s, KIND_PI, 1);
    *now = 0;
    if (pv == PG_THECHORD) return 0;
    if (pv == PG_WRITTEN) {                             /* (its written steps, 8 at most: the one now among them) */
        const track_t *tr = TR(t % NSEQ);
        uint8_t dg[12];
        uint32_t m = key_degrees(dg), len = track_len(t % NSEQ), n = 0, at = 0xFFu, k;
        written_at(t, eng_tick, -1, &at);
        for (i = 0; i < len && n < 8u; i++) {
            uint32_t nt = tr->note[i % MAXSTEP], rel;
            if (nt > 127u) continue;
            rel = (nt + 120u - key_now) % 12u;
            deg[n] = (uint8_t)(16u + rel);
            for (k = 0; k < m; k++) if (dg[k] == rel) deg[n] = (uint8_t)(k + 1u);
            if (i <= at) *now = n;
            n++;
        }
        return n;
    }
    for (i = 0; i < pg->n; i++) deg[i] = pg->deg[i];
    *now = (eng_tick / (16u * (bars ? bars : 1u))) % pg->n;
    return pg->n;
}

static void tonnetz_move(slot_t *s, uint32_t mv)        /* 0 P, 1 L, 2 R */
{
    uint32_t root = s->bits[0] % 12u, minor = s->bits[1] & 1u;
    if (mv == 0u) minor = !minor;
    else if (mv == 1u) { root = minor ? (root + 8u) % 12u : (root + 4u) % 12u; minor = !minor; }
    else { root = minor ? (root + 3u) % 12u : (root + 9u) % 12u; minor = !minor; }
    s->bits[0] = (uint8_t)root; s->bits[1] = (uint8_t)minor;
}

static uint16_t chord_bits(const chord_t *ch, int seventh)
{
    uint16_t b = (uint16_t)(1u << ((uint32_t)(ch->r + 120) % 12u) | 1u << ((uint32_t)(ch->t + 120) % 12u) | 1u << ((uint32_t)(ch->f + 120) % 12u));
    return seventh ? (uint16_t)(b | 1u << ((uint32_t)(ch->s + 120) % 12u)) : b;
}

static const uint8_t MOVES[5][3] = {{0, 1, 2}, {1, 2, 2}, {0, 2, 2}, {2, 1, 0}, {0, 0, 0}};
static const uint8_t MLEN[5] = {3, 2, 2, 3, 1};
static int tonnetz_in_key(const slot_t *s)             /* the triad it has reached: all in the key */
{
    uint32_t r = s->bits[0] % 12u, k = pcs_of(key_now, mood_now);
    return (k >> r & 1u) && (k >> (r + ((s->bits[1] & 1u) ? 3u : 4u)) % 12u & 1u) && (k >> (r + 7u) % 12u & 1u);
}
static void tonnetz_step(const ctx_t *c, slot_t *s, uint32_t done, uint32_t mv, int dice)   /* a move; HOME, STAY (dice:
                                                         * not while looking ahead), IN KEY */
{
    uint32_t home = (uint32_t)KN(c, s, KIND_PI, 4), stay = (uint32_t)KN(c, s, KIND_PI, 7), k;
    uint8_t b0 = s->bits[0], b1 = s->bits[1];
    if (home && (done + 1u) % home == 0u) { s->bits[0] = key_now; s->bits[1] = (uint8_t)key_is_minor(); return; }
    if (dice && stay && chance(stay)) return;
    tonnetz_move(s, mv);
    if (!KN(c, s, KIND_PI, 6)) return;
    for (k = 1; k < 3u && !tonnetz_in_key(s); k++) { s->bits[0] = b0; s->bits[1] = b1; tonnetz_move(s, (mv + k) % 3u); }
    if (!tonnetz_in_key(s)) { s->bits[0] = b0; s->bits[1] = b1; }   /* (none: it waits) */
}
static uint16_t led_mask;                               /* (the chord the voices were led to) */
static uint8_t led_root = 0xFFu;
void chords_tick(uint32_t tick)
{
    uint32_t t, i, n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, found = 0, kit = kit_track(), lm, lr;
    uint32_t cm = 0, cr = 0;
    int lis;
    ctx_t c;
    c.preview = 0;
    if (tick % 4u == 0u) listen_tracks(tick);           /* LISTEN: the tracks, each beat; its chord beats the others */
    listen_tick(tick);
    lis = chord_listen(&lm, &lr);
    for (t = 0; t < NSEQ; t++)
        for (i = 0; i < NPI; i++) {
            slot_t *s = slot_of(t, KIND_PI, i);
            chord_t ch;
            if (t < NTRACK ? t >= n || t == kit : kit >= n) break;   /* (the tracks that play, the lanes if they do) */
            c.t = t; c.tr = TR(t);
            if (s->type == P_TONNETZ) {
                uint32_t mv = (uint32_t)KN(&c, s, KIND_PI, 0) % 5u, m = tick / (16u * (uint32_t)KN(&c, s, KIND_PI, 1)), done = reg16b(s);
                if (m < done || done > m + 64u || tick == 0u) {   /* from the top: the key's own chord */
                    s->bits[0] = key_now; s->bits[1] = (uint8_t)key_is_minor(); done = 0;
                }
                for (; done < m; done++) tonnetz_step(&c, s, done, mv == 4u ? rnd() % 3u : MOVES[mv][done % MLEN[mv]], 1);
                put16b(s, done);
                tonnetz_at(&c, s, &ch);
            } else if (s->type == P_CHORDS) {
                uint32_t pg = (uint32_t)KN(&c, s, KIND_PI, 0);
                if (pg == PG_THECHORD) continue;            /* (it follows the chord now, never makes it) */
                chords_at(&c, s, tick, &ch);
                if (pg == PG_WRITTEN && t < NTRACK && found < 2u) found = 0;   /* (a WRITTEN one, a chord lane: before the others) */
            } else continue;
            if (!found && t < NTRACK) {
                int32_t ty = s->type == P_CHORDS ? KN(&c, s, KIND_PI, 5) : 0;
                cm = chord_bits(&ch, KN(&c, s, KIND_PI, 2) == 5 || ty == CT_SEVENTHS || ty == CT_ADD9); cr = (uint32_t)(ch.r + 120) % 12u;
                found = s->type == P_CHORDS && KN(&c, s, KIND_PI, 0) == PG_WRITTEN ? 2u : 1u;
            }
        }
    if (lis) { chord_mask = (uint16_t)lm; chord_root = (uint8_t)lr; }
    else if (found) { chord_mask = (uint16_t)cm; chord_root = (uint8_t)cr; }
    else {                                  /* no chords: the key's own first chord */
        uint8_t deg[12];
        uint32_t m = key_degrees(deg);
        chord_t ch;
        ch.r = 60 + key_now + key_off(deg, m, 0); ch.t = 60 + key_now + key_off(deg, m, 2); ch.f = 60 + key_now + key_off(deg, m, 4); ch.s = ch.r;
        chord_mask = chord_bits(&ch, 0);
        chord_root = (uint8_t)((uint32_t)ch.r % 12u);
    }
    if (chord_mask != led_mask || chord_root != led_root) { led_mask = chord_mask; led_root = chord_root; voice_lead(); }
}

uint32_t chord_root_at(uint32_t tick)                   /* the chord's root at a 16th to come (BASSIST's LEAD-IN) */
{
    uint32_t t, i, n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, kit = kit_track(), lm, lr;
    ctx_t c;
    if (chord_listen(&lm, &lr)) return lr;
    uint32_t w;
    c.preview = 0;
    for (w = 0; w < 2u; w++)                            /* (a WRITTEN one first: a chord lane) */
    for (t = 0; t < n; t++) {
        if (t == kit) continue;
        c.t = t; c.tr = TR(t);
        for (i = 0; i < NPI; i++) {
            const slot_t *s = &tracks[t].pi[i];
            if (s->type == P_CHORDS) {
                uint32_t pg = (uint32_t)KN(&c, s, KIND_PI, 0);
                chord_t ch;
                if (pg == PG_THECHORD || (pg == PG_WRITTEN) != (w == 0u)) continue;
                chords_at(&c, s, tick, &ch);
                return (uint32_t)(ch.r + 120) % 12u;
            }
            if (s->type == P_TONNETZ && w) {            /* where its moves will have taken it (RANDOM: as P) */
                slot_t cp = *s;
                uint32_t mv = (uint32_t)KN(&c, s, KIND_PI, 0) % 5u, m = tick / (16u * (uint32_t)KN(&c, s, KIND_PI, 1)), done = reg16b(s), k;
                for (k = 0; done < m && k < 8u; done++, k++) tonnetz_step(&c, &cp, done, mv == 4u ? 0u : MOVES[mv][done % MLEN[mv]], 0);
                return cp.bits[0] % 12u;
            }
        }
    }
    return key_now % 12u;
}

static uint32_t chord_pitch(ctx_t *c, const slot_t *s, const chord_t *ch, uint32_t tones)   /* the line's note; ALL: the rest too */
{
    int32_t p;
    switch (tones) {
    case 1: p = ch->t; break;
    case 2: p = ch->f; break;
    case 3: { int32_t r3[3]; r3[0] = ch->r; r3[1] = ch->t; r3[2] = ch->f; p = r3[c->h % 3u]; break; }
    default: p = ch->r; break;
    }
    if (tones >= 4u) {
        int32_t ty = s->type == P_CHORDS ? KN(c, s, KIND_PI, 5) : 0;
        c->extra[0] = (uint8_t)clamp_note(ch->t); c->extra[1] = (uint8_t)clamp_note(ch->f);
        c->nextra = 2u;
        if (tones == 5u || ty == CT_SEVENTHS || ty == CT_ADD9) { c->extra[2] = (uint8_t)clamp_note(ch->s); c->nextra = 3u; }   /* (ALL:
                                                         * the chord as TYPE makes it) */
    }
    p = (int32_t)clamp_note(p);
    c->extra_of = (uint32_t)p;
    return (uint32_t)p;
}

/* ---- rhythm ---- */
static uint32_t turing_len(const ctx_t *c, const slot_t *s, uint32_t kind) { uint32_t n = (uint32_t)KN(c, s, kind, 0); return n < 2u ? 2u : n > 16u ? 16u : n; }
static uint32_t turing_val(uint32_t reg, uint32_t len)  /* the register as 0..255 */
{
    reg &= (1u << len) - 1u;
    return len >= 8u ? reg >> (len - 8u) & 255u : reg << (8u - len) & 255u;
}
uint32_t turing_value(uint32_t reg, uint32_t len) { return turing_val(reg, len); }
static uint32_t turing_step(uint32_t reg, uint32_t len, uint32_t lock)   /* shift round; the bit going round may flip */
{
    uint32_t b = reg >> (len - 1u) & 1u;
    if (!chance(lock)) b ^= 1u;
    return (reg << 1 | b) & ((1u << len) - 1u);
}
static uint32_t turing_rot(uint32_t reg, uint32_t len, uint32_t by)   /* locked: where it will be, by steps on */
{
    by %= len;
    reg &= (1u << len) - 1u;
    return by ? ((reg << by) | (reg >> (len - by))) & ((1u << len) - 1u) : reg;
}

static int euclid(uint32_t step, uint32_t len, uint32_t pulses, uint32_t rot)
{
    if (!len || !pulses) return 0;
    if (pulses >= len) return 1;
    return ((step + len - rot % len) % len) * pulses % len < pulses;   /* (ROTATE: the pulses later, as the ROTATE FX) */
}

static uint32_t rh_thin(const ctx_t *c, slot_t *s, uint32_t hit, uint32_t every, uint32_t drop)   /* EVERY Nth hit (its count:
                                                         * notes[0]), DROP: some left out */
{
    if (!hit || c->preview) return hit;
    if (every > 1u && s->notes[0]++ % every) return 0;
    return !(drop && chance(drop));
}

rh_out_t rh_run(ctx_t *c, slot_t *s)
{
    rh_out_t o = {0, 100u, 6u, REST};
    const track_t *tr = c->tr;
    uint32_t st = c->st;
    switch (s->type) {
    case R_STEPS:
        o.hit = (uint8_t)((tr->note[st] <= 127u) ^ bit(s, st));
        o.vel = tr->vel[st] ? tr->vel[st] : 100u;
        o.gate = tr->gate[st] < 1u ? 1u : tr->gate[st] > 80u ? 80u : tr->gate[st];   /* (up to 5 steps: a LANES synth lane's long notes) */
        break;
    case R_EUCLID: {                                    /* ACCENTS: every Nth pulse; FILL; INVERT; DRIFT: notes[0], 64 + the pulses' move */
        uint32_t cyc = (uint32_t)KN(c, s, KIND_RH, 1), rot = (uint32_t)KN(c, s, KIND_RH, 2), acc = (uint32_t)KN(c, s, KIND_RH, 4), fill = (uint32_t)KN(c, s, KIND_RH, 5);
        int32_t pu = KN(c, s, KIND_RH, 0) + (s->notes[0] == REST ? 0 : (int32_t)s->notes[0] - 64);
        uint32_t p = pu < 0 ? 0u : (uint32_t)pu, on = (uint32_t)euclid(st % cyc, cyc, p, rot), j, idx = 0;
        o.vel = (uint8_t)KN(c, s, KIND_RH, 3);
        if (on && acc) {                                /* (which pulse of the cycle this is) */
            for (j = 0; j < st % cyc; j++) idx += (uint32_t)euclid(j, cyc, p, rot);
            if (idx % acc == 0u) o.vel = (uint8_t)(o.vel + 27u > 127u ? 127u : o.vel + 27u);
        }
        if (KN(c, s, KIND_RH, 6)) on = !on;
        o.hit = (uint8_t)(on ^ (uint32_t)bit(s, st));
        if (!o.hit && fill && !c->preview && chance(fill)) { o.hit = 1; o.vel = (uint8_t)(o.vel / 3u + 1u); }
        break;
    }
    case R_RANDOM: {                                    /* its bits are its dice: LOCK keeps them, pass after pass. THE ONE;
                                                         * ACCENTS; LENGTH: a loop of so many; RESEED (slot_pass) */
        uint32_t lp = (uint32_t)KN(c, s, KIND_RH, 5), q = lp ? st % lp : st, acc = (uint32_t)KN(c, s, KIND_RH, 4);
        if (!c->preview && (!lp || st < lp) && !chance((uint32_t)KN(c, s, KIND_RH, 1))) {
            int32_t d = KN(c, s, KIND_RH, 0), b = KN(c, s, KIND_RH, 2);
            int want;
            if (st % 4u == 0u) d += (100 - d) * b / 100;   /* BEATS: the beat likelier, the 16ths between rarer */
            else if (st % 2u) d -= d * b / 100;
            want = chance((uint32_t)(d < 0 ? 0 : d));
            if (want != bit(s, st)) flip(s, st);
        }
        o.hit = (uint8_t)(bit(s, q) || (KN(c, s, KIND_RH, 3) && st == 0u));
        if (o.hit && acc && !c->preview && chance(acc)) o.vel = 127u;
        break;
    }
    case R_TURING: {                                    /* its register: notes[0..1] */
        uint32_t len = turing_len(c, s, KIND_RH), reg = (uint32_t)s->notes[0] | (uint32_t)s->notes[1] << 8, v;
        uint32_t vd = (uint32_t)KN(c, s, KIND_RH, 3), acc = (uint32_t)KN(c, s, KIND_RH, 6), k;
        if (c->preview) v = turing_val(turing_rot(reg, len, st), len);
        else {                                          /* (WRITE: a slip takes the step you wrote) */
            uint32_t b = reg >> (len - 1u) & 1u;
            if (!chance((uint32_t)KN(c, s, KIND_RH, 1))) b = KN(c, s, KIND_RH, 4) ? c->tr->note[st % c->len] <= 127u : b ^ 1u;
            reg = (reg << 1 | b) & ((1u << len) - 1u);
            s->notes[0] = (uint8_t)reg; s->notes[1] = (uint8_t)(reg >> 8);
            v = turing_val(reg, len);
        }
        if (KN(c, s, KIND_RH, 5)) { uint32_t m = 0; for (k = 0; k < 8u; k++) m |= (v >> k & 1u) << (7u - k); v = m; }   /* MIRROR */
        o.hit = (uint8_t)((v * 100u < (uint32_t)KN(c, s, KIND_RH, 2) * 256u) ^ (uint32_t)bit(s, st));
        o.vel = (uint8_t)(70u + (v & 63u) / 2u);
        if (vd) o.vel = (uint8_t)(o.vel + ((int32_t)(20u + v * 107u / 255u) - (int32_t)o.vel) * (int32_t)vd / 100);   /* VELOCITY */
        if (acc && v * 100u >= (100u - acc) * 255u) o.vel = 127u;   /* ACCENTS: the highest */
        break;
    }
    case R_FOLLOW: {                                    /* DROP; ONLY: its accents, its loud ones; VELOCITY: its own; SKIP */
        uint32_t x = (uint32_t)KN(c, s, KIND_RH, 0), v = c->preview ? 100u : heard_vel[HX(x)], on = heard_at(c, x, 0) <= 127u, only = (uint32_t)KN(c, s, KIND_RH, 3);
        if (on && ((only == 1u && v < 110u) || (only == 2u && v < 80u))) on = 0;
        o.hit = (uint8_t)(on ^ (KN(c, s, KIND_RH, 1) != 0));
        o.vel = KN(c, s, KIND_RH, 4) ? 100u : v;
        o.hit = (uint8_t)rh_thin(c, s, o.hit, (uint32_t)KN(c, s, KIND_RH, 5), (uint32_t)KN(c, s, KIND_RH, 2));
        break;
    }
    case R_CANON: {                                     /* MODE: against; DROP; EVERY; SOFTER */
        uint32_t on = heard_at(c, (uint32_t)KN(c, s, KIND_RH, 0), (uint32_t)KN(c, s, KIND_RH, 1)) <= 127u;
        o.hit = (uint8_t)rh_thin(c, s, on ^ (KN(c, s, KIND_RH, 2) != 0), (uint32_t)KN(c, s, KIND_RH, 4), (uint32_t)KN(c, s, KIND_RH, 3));
        o.vel = (uint8_t)(1u + 99u * (100u - (uint32_t)KN(c, s, KIND_RH, 5)) / 100u);
        break;
    }
    case R_REPLY: {                                     /* DROP; WHERE: or always; OFFSET: later; SOFTER */
        uint32_t x = (uint32_t)KN(c, s, KIND_RH, 0), back = BACK_16[(uint32_t)KN(c, s, KIND_RH, 1) % 4u] + (uint32_t)KN(c, s, KIND_RH, 4);
        o.hit = (uint8_t)rh_thin(c, s, heard_at(c, x, back) <= 127u && (KN(c, s, KIND_RH, 3) || heard_at(c, x, 0) > 127u), 1u, (uint32_t)KN(c, s, KIND_RH, 2));
        o.vel = (uint8_t)(1u + 99u * (100u - (uint32_t)KN(c, s, KIND_RH, 5)) / 100u);
        break;
    }
#ifdef RECESS
    default: if (!rcs_rh(c, s, &o)) rh_more(c, s, &o); break;
#else
    default: rh_more(c, s, &o); break;
#endif
    }
    return o;
}

/* ---- pitch ---- */
static uint32_t note_list(const track_t *tr, uint8_t *list)   /* the written notes in order */
{
    uint32_t i, n = 0, len = tr->len < 1u ? 1u : tr->len > MAXSTEP ? MAXSTEP : tr->len;
    for (i = 0; i < len; i++) if (tr->note[i] <= 127u) list[n++] = tr->note[i];
    return n;
}

uint32_t pi_base(const slot_t *s)
{
    switch (s->type) {
    case P_STEPS: return (uint32_t)slot_live(s, KIND_PI, 1);
    case P_RANDOM: return (uint32_t)slot_live(s, KIND_PI, 0);
    case P_TURING: case P_DRUNK: return (uint32_t)slot_live(s, KIND_PI, 2);
    default: return pi_more_base(s);                    /* (FOLLOW, CANON, REPLY...: middle C) */
    }
}

uint32_t pi_run(ctx_t *c, slot_t *s)
{
    const track_t *tr = c->tr;
    uint32_t st = c->st, len = c->len;
    switch (s->type) {
    case P_STEPS: {                                     /* IN KEY; OCTAVE; ORDER (in turn); JUMPS */
        uint32_t i, p = pi_base(s), jm = (uint32_t)KN(c, s, KIND_PI, 5);
        if (s->notes[st] <= 127u) return s->notes[st];  /* a FLIP rewrote it */
        if (KN(c, s, KIND_PI, 0) == 1) {                /* LIST: the written notes in turn */
            uint8_t list[MAXSTEP];
            uint32_t n = note_list(tr, list), k = c->h, o = (uint32_t)KN(c, s, KIND_PI, 4);
            if (n) {
                if (o == 1u) k = n - 1u - k % n;
                else if (o == 2u && n > 1u) { k %= 2u * n - 2u; if (k >= n) k = 2u * n - 2u - k; }
                else if (o == 3u && !c->preview) k = rnd();
                p = list[k % n];
            }
        } else
            for (i = 0; i < len; i++) {                 /* STEP: the note at the step, or the last one before it */
                uint32_t j = (st + len - i) % len;
                if (tr->note[j] <= 127u) { p = tr->note[j]; break; }
            }
        p = clamp_note((int32_t)p + 12 * KN(c, s, KIND_PI, 3));
        if (jm && !c->preview && chance(jm)) p = clamp_note((int32_t)p + (rnd() % 2u ? 12 : -12));
        return KN(c, s, KIND_PI, 2) ? quantize_mask(p, key_now, key_mask()) : p;
    }
    case P_RANDOM: {
        uint32_t lo = span_lo(KN(c, s, KIND_PI, 0), KN(c, s, KIND_PI, 1)), hi = span_hi(KN(c, s, KIND_PI, 0), KN(c, s, KIND_PI, 1));
        int out = s->notes[st] > 127u || s->notes[st] < lo || s->notes[st] > hi;   /* LOW / HIGH moved */
        if (!c->preview && (out || !chance((uint32_t)KN(c, s, KIND_PI, 2)))) {
            int32_t w = (int32_t)(hi - lo) * KN(c, s, KIND_PI, 4) / 100, ctr = (int32_t)lo + (int32_t)(hi - lo) * KN(c, s, KIND_PI, 3) / 100;
            int32_t r = KN(c, s, KIND_PI, 4) >= 100 ? (int32_t)(rnd() % 1001u) : (int32_t)((rnd() % 1001u + rnd() % 1001u) / 2u);
            int32_t p = KN(c, s, KIND_PI, 4) >= 100 ? (int32_t)lo + (r * (int32_t)(hi - lo) + 500) / 1000 : ctr + (r - 500) * w / 1000;
            s->notes[st] = (uint8_t)(p < (int32_t)lo ? lo : p > (int32_t)hi ? hi : (uint32_t)p);
        } else if (out)
            return s->notes[st] > 127u ? lo : s->notes[st] < lo ? lo : hi;
        return s->notes[st];
    }
    case P_TURING: {                                    /* its register: bits[0..1] */
        uint32_t len2 = turing_len(c, s, KIND_PI), reg = (uint32_t)s->bits[0] | (uint32_t)s->bits[1] << 8, v;
        uint32_t lo = span_lo(KN(c, s, KIND_PI, 2), KN(c, s, KIND_PI, 3)), hi = span_hi(KN(c, s, KIND_PI, 2), KN(c, s, KIND_PI, 3));
        uint32_t p, sm = (uint32_t)KN(c, s, KIND_PI, 7), k;
        if (c->preview) v = turing_val(turing_rot(reg, len2, c->h), len2);
        else {                                          /* (WRITE: a slip takes the step you wrote) */
            uint32_t b = reg >> (len2 - 1u) & 1u;
            if (!chance((uint32_t)KN(c, s, KIND_PI, 1))) b = KN(c, s, KIND_PI, 5) ? tr->note[st % len] <= 127u : b ^ 1u;
            reg = (reg << 1 | b) & ((1u << len2) - 1u);
            s->bits[0] = (uint8_t)reg; s->bits[1] = (uint8_t)(reg >> 8);
            v = turing_val(reg, len2);
        }
        if (KN(c, s, KIND_PI, 6)) { uint32_t m = 0; for (k = 0; k < 8u; k++) m |= (v >> k & 1u) << (7u - k); v = m; }   /* MIRROR */
        p = lo + v * (hi - lo + 1u) / 256u;
        if (sm && s->bits[2]) {                         /* SMOOTH: at most so far from its last (bits[2]: it, + 1) */
            int32_t last = (int32_t)s->bits[2] - 1, d = (int32_t)p - last;
            if (d > (int32_t)sm) p = (uint32_t)(last + (int32_t)sm); else if (d < -(int32_t)sm) p = (uint32_t)(last - (int32_t)sm);
        }
        if (KN(c, s, KIND_PI, 4)) p = quantize_mask(p, key_now, key_mask());
        if (!c->preview) s->bits[2] = (uint8_t)(p + 1u);
        return p;
    }
    case P_DRUNK: {                                     /* where it stands: bits[0]. IN KEY; HOME; LEAPS; EDGES */
        uint32_t lo = span_lo(KN(c, s, KIND_PI, 2), KN(c, s, KIND_PI, 3)), hi = span_hi(KN(c, s, KIND_PI, 2), KN(c, s, KIND_PI, 3));
        uint32_t ik = (uint32_t)KN(c, s, KIND_PI, 4), home = (uint32_t)KN(c, s, KIND_PI, 5), leap = (uint32_t)KN(c, s, KIND_PI, 6);
        int32_t p = s->bits[0], mid = (int32_t)(lo + hi) / 2;
        if (p < (int32_t)lo || p > (int32_t)hi) p = mid;
        if (!c->preview && chance((uint32_t)KN(c, s, KIND_PI, 1))) {
            int32_t by = 1 + (int32_t)(rnd() % (uint32_t)KN(c, s, KIND_PI, 0)), up = (int32_t)(rnd() & 1u);
            if (home && chance(home)) up = p < mid;     /* HOME: toward the middle */
            if (leap && chance(leap)) by = ik ? 7 : 12; /* LEAPS: an octave */
            if (!up) by = -by;
            p = ik ? (int32_t)degree_move((uint32_t)p, by) : p + by;
            if (KN(c, s, KIND_PI, 7)) {                 /* EDGES WRAP: round to the other end */
                if (p > (int32_t)hi) p = (int32_t)lo + (p - (int32_t)hi - 1) % (int32_t)(hi - lo + 1u);
                if (p < (int32_t)lo) p = (int32_t)hi - ((int32_t)lo - p - 1) % (int32_t)(hi - lo + 1u);
            }
            if (p > (int32_t)hi) p = 2 * (int32_t)hi - p;   /* off an edge: back the other way */
            if (p < (int32_t)lo) p = 2 * (int32_t)lo - p;
            if (p < (int32_t)lo || p > (int32_t)hi) p = mid;
            s->bits[0] = (uint8_t)p;
        }
        if (ik) {                                       /* (IN KEY: the key's note, inside LOW and HIGH) */
            uint32_t q = quantize_mask((uint32_t)p, key_now, key_mask());
            if (q > hi) q = degree_move(q, -1); else if (q < lo) q = degree_move(q, 1);
            return q;
        }
        return (uint32_t)p;
    }
    case P_CHORDS: { chord_t ch; chords_at2(c, s, c->preview ? c->st : eng_tick, (int32_t)c->st, &ch); return chord_pitch(c, s, &ch, (uint32_t)KN(c, s, KIND_PI, 2)); }
    case P_TONNETZ: { chord_t ch; tonnetz_at(c, s, &ch); voice_chord(&ch, (uint32_t)KN(c, s, KIND_PI, 5)); return chord_pitch(c, s, &ch, (uint32_t)KN(c, s, KIND_PI, 2)); }
    case P_LISTEN: {
        chord_t ch;
        int32_t q[4];
        listen_rtfs(s, 12 * (KN(c, s, KIND_PI, 3) + 1), q);
        ch.r = q[0]; ch.t = q[1]; ch.f = q[2]; ch.s = q[3];
        voice_chord(&ch, (uint32_t)KN(c, s, KIND_PI, 4));   /* VOICING */
        return chord_pitch(c, s, &ch, (uint32_t)KN(c, s, KIND_PI, 2));
    }
    case P_FOLLOW: return heard_more(c, s, 0, KN(c, s, KIND_PI, 1), 2u);
    case P_CANON: return heard_more(c, s, (uint32_t)KN(c, s, KIND_PI, 1), KN(c, s, KIND_PI, 2), 3u);
    case P_REPLY: return heard_more(c, s, BACK_16[(uint32_t)KN(c, s, KIND_PI, 1) % 4u], KN(c, s, KIND_PI, 2), 3u);
    default: return pi_more(c, s);
    }
}

/* ---- FX ---- */
#ifdef RECESS
int fx_on_rests(uint32_t type) { return type == F_MUTATE || type == F_MERGE || type == F_GHOSTS || type == F_FORM || type == F_REPEAT || type == F_HOCKET
                                        || type == F_FILL || type == F_RECALL || type == F_PREY || type == F_FLOCK || type == F_TERRITORY
                                        || type == F_TRADE; }
#else
int fx_on_rests(uint32_t type) { return type == F_MUTATE || type == F_CONNECT || type == F_MERGE || type == F_GHOSTS || type == F_FORM || type == F_ARP || type == F_REPEAT || type == F_HOCKET
                                        || type == F_TRADE; }
#endif
int fx_is_order(uint32_t type) { return type == F_PATH || type == F_ROTATE || type == F_SHUFFLE || type == F_XY; }

static uint32_t reg16(const slot_t *s) { return (uint32_t)s->bits[0] | (uint32_t)s->bits[1] << 8; }
static void put16(slot_t *s, uint32_t v) { s->bits[0] = (uint8_t)v; s->bits[1] = (uint8_t)(v >> 8); }

uint32_t fx_scale_pcs(const slot_t *s)
{
    uint32_t root = (uint32_t)slot_get(s, KIND_FX, 0), sc = (uint32_t)slot_get(s, KIND_FX, 1), mask, pc, out = 0;
    if (sc == SC_THECHORD) { mask = chord_mask ? chord_mask : 1u; root = 0; }
    else { mask = sc == SC_THEKEY ? key_mask() : SCALE_MASK[sc_mood(sc) % NSCALE]; if (root >= 12u) root = key_now; }
    for (pc = 0; pc < 12u; pc++) if ((mask >> pc) & 1u) out |= 1u << ((pc + root) % 12u);
    return out;
}

static int shuffle_stays(ctx_t *c, slot_t *s, uint32_t x)   /* SHUFFLE: a step kept in its place */
{
    uint32_t keep = (uint32_t)KN(c, s, KIND_FX, 2), leave = (uint32_t)KN(c, s, KIND_FX, 4);
    return (keep == 1u && x == 0u) || (keep == 2u && x % 4u == 0u) || x + 1u < (uint32_t)KN(c, s, KIND_FX, 5)
        || (leave && hash3(c->pass / (uint32_t)KN(c, s, KIND_FX, 1), x, (uint32_t)(uintptr_t)s) % 100u < leave);
}

uint32_t dyn_g(const slot_t *s, uint32_t st, uint32_t len, uint32_t pass)   /* DYNAMIC: how loud here, 0..100 */
{
    uint32_t over = (uint32_t)slot_live(s, KIND_FX, 2), g, L;
    if (!over) over = 1u;
    L = len * over; st += (pass % over) * len;
    switch (slot_live(s, KIND_FX, 0)) {
    case 0: g = L > 1u ? st * 100u / (L - 1u) : 100u; break;
    case 1: g = L > 1u ? 100u - st * 100u / (L - 1u) : 100u; break;
    case 2: { int32_t x = L > 1u ? (int32_t)(st * 200u / (L - 1u)) - 100 : 0; g = (uint32_t)(100 - (x < 0 ? -x : x)); break; }
    case 3: { uint32_t b = st % 16u; g = b < 8u ? b * 100u / 8u : (16u - b) * 100u / 8u; break; }
    case 5: g = hash3(pass, st, (uint32_t)(uintptr_t)s) % 101u; break;
    case 6: g = st % 4u == 2u ? 100u : st % 2u ? 60u : 25u; break;
    case 7: g = st % 4u * 100u / 3u; break;
    default: g = st % 4u == 0u ? 100u : st % 2u == 0u ? 60u : 25u; break;
    }
    return slot_live(s, KIND_FX, 4) && (pass / over) % 2u ? 100u - g : g;
}

uint32_t fx_order(ctx_t *c, slot_t *s, uint32_t st)
{
    uint32_t len = c->len;
    st %= len;
    switch (s->type) {
    case F_PATH: {                                      /* START: where it begins; LENGTH: the first N; LOCK: the same dice */
        uint32_t start = (uint32_t)KN(c, s, KIND_FX, 1) - 1u, wl = (uint32_t)KN(c, s, KIND_FX, 2), lock = (uint32_t)KN(c, s, KIND_FX, 3);
        uint32_t w = wl && wl < len ? wl : len, i = st % w, r, salt = (uint32_t)(uintptr_t)s;
        switch (KN(c, s, KIND_FX, 0)) {
        case 1: r = w - 1u - i; break;
        case 2: r = c->pass & 1u ? w - 1u - i : i; break;
        case 3: r = c->preview ? i : (lock ? hash3(c->pass / lock, st, salt) : rnd()) % w; break;
        case 4: {                                       /* WANDER: mostly on, sometimes back or still */
            uint32_t p = reg16(s) % w, d;
            if (c->preview) { r = i; break; }
            if (lock && !st) p = w - 1u;                /* (LOCK: each pass from the same place, the same way) */
            d = (lock ? hash3(c->pass / lock, st, salt) : rnd()) % 100u;
            p = d < 60u ? (p + 1u) % w : d < 80u ? (p + w - 1u) % w : p;
            put16(s, p);
            r = p;
            break;
        }
        default: r = i; break;
        }
        return (start + r) % len;
    }
    case F_ROTATE: {                                    /* WITHIN: in groups of N; BACK: after N moves, again; BOUNCE: back */
        int32_t by = KN(c, s, KIND_FX, 0), every = KN(c, s, KIND_FX, 1), within = KN(c, s, KIND_FX, 2), back = KN(c, s, KIND_FX, 3), sh, m, wl;
        uint32_t w = within > 0 && (uint32_t)within < len ? (uint32_t)within : len, base = st / w * w;
        wl = (int32_t)(len - base < w ? len - base : w);
        m = every ? (int32_t)(c->pass / (uint32_t)every) : 1;
        if (back > 0 && every) m %= back;
        if (KN(c, s, KIND_FX, 4) && every && by) {
            int32_t ab = by < 0 ? -by : by, T = (wl + ab - 1) / ab, ph = m % (2 * T);
            m = ph <= T ? ph : 2 * T - ph;
        }
        sh = (by * m) % wl;
        return base + (uint32_t)(((int32_t)(st - base) - sh + 2 * wl) % wl);
    }
    case F_SHUFFLE: {                                   /* KEEP, LEAVE, FROM: those stay, and none moves onto them; ALTERNATE */
        uint32_t r;
        switch (KN(c, s, KIND_FX, 0)) {
        case 0: r = (st ^ 1u) < len ? st ^ 1u : st; break;
        case 1: { uint32_t q = ((st >> 2) ^ 1u) << 2 | (st & 3u); r = q < len ? q : st; break; }
        case 2: r = (st + len / 2u) % len; break;
        default: r = s->notes[st] < len ? s->notes[st] : st; break;   /* its order, made each EVERY passes */
        }
        if ((KN(c, s, KIND_FX, 3) && c->pass % 2u) || shuffle_stays(c, s, st) || shuffle_stays(c, s, r)) return st;
        return r;
    }
    default: return order_more(c, s, st);
    }
}

uint32_t fx_pstep(ctx_t *c, slot_t *s, uint32_t pst)
{
    if (s->type == F_MIRROR && KN(c, s, KIND_FX, 0) >= 1) {   /* BACKWARDS (WHICH: the last half's own, or the odd ones') */
        uint32_t len = c->len, p = pst % len, which = (uint32_t)KN(c, s, KIND_FX, 4), h = len / 2u;
        if (which == 1u) return p < h ? p : h + (len - 1u - p);
        if (which == 2u) return p & 1u ? 2u * (h - 1u - p / 2u) + 1u : p;
        return len - 1u - p;
    }
    return pst;
}

static int first_of(uint32_t t, const slot_t *s, uint32_t type)   /* the track's (or lane's) first of its type */
{
    uint32_t k;
    for (k = 0; k < NFX; k++) { const slot_t *f = slot_of(t, KIND_FX, k); if (f->type == type) return f == s; }
    return 0;
}

static void mutate_pass(ctx_t *c, slot_t *s)            /* a pass begins: keep this one, change a few steps */
{
    uint32_t t = row_of(c->t, F_MUTATE, 1), i, back = (uint32_t)slot_get(s, KIND_FX, 4);
    uint32_t hist = t < NROWS && first_of(c->t, s, F_MUTATE);   /* it keeps a history (if one's free) */
    if (hist && back == 0u && mut_back[t]) {            /* back to NOW from a pass ago: that one is now, the rest gone */
        uint32_t h = (mut_head[t] + NHIST - mut_back[t]) % NHIST;
        for (i = 0; i < MAXSTEP; i++) s->notes[i] = mut_hist[t][h][i];
        for (i = 0; i < MAXSTEP / 8u; i++) s->bits[i] = mut_hbits[t][h][i];
        mut_n[t] = (uint8_t)(mut_n[t] > mut_back[t] ? (uint32_t)mut_n[t] - mut_back[t] : 0u);
        mut_head[t] = (uint8_t)h;
    }
    if (hist) mut_back[t] = (uint8_t)(back < mut_n[t] ? back : mut_n[t]);
    if (back || slot_get(s, KIND_FX, 3) || MV_STILL(MV_MUTATE)) return;   /* looking back, frozen (or MOVING's MUTATE held
                                                         * still): nothing changes */
    if (hist) {                                         /* this pass, kept */
        mut_head[t] = (uint8_t)((mut_head[t] + 1u) % NHIST);
        for (i = 0; i < MAXSTEP; i++) mut_hist[t][mut_head[t]][i] = s->notes[i];
        for (i = 0; i < MAXSTEP / 8u; i++) mut_hbits[t][mut_head[t]][i] = s->bits[i];
        if (mut_n[t] < NHIST - 1u) mut_n[t]++;
    }
    for (i = 0; i < c->len; i++) {
        int32_t o;
        if (!chance((uint32_t)KN(c, s, KIND_FX, 0))) continue;
        if (chance((uint32_t)KN(c, s, KIND_FX, 2))) { flip(s, i); continue; }   /* a note becomes a rest, or a rest a note */
        o = s->notes[i] > 127u ? 0 : (int32_t)s->notes[i] - 64;
        o += (int32_t)(1u + rnd() % (uint32_t)KN(c, s, KIND_FX, 1)) * (rnd() & 1u ? 1 : -1);
        s->notes[i] = (uint8_t)(64 + (o < -24 ? -24 : o > 24 ? 24 : o));
    }
}

static uint32_t erode_rank(uint32_t t, uint32_t st)    /* a step's place in the order notes fall away: 0..99 */
{
    uint32_t h = (st + 1u) * 2654435761u ^ (t + 1u) * 40503u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return h % 100u;
}

void slot_pass(ctx_t *c, uint32_t kind, slot_t *s)
{
    pass_more(c, kind, s);
    if (kind == KIND_FX && s->type == F_ERODE) {        /* how far it has worn: bits[0]; growing back: bits[1] */
        uint32_t lvl = s->bits[0], top = 100u - (uint32_t)KN(c, s, KIND_FX, 1), r = (uint32_t)KN(c, s, KIND_FX, 0);
        if (c->pass == 0u) { lvl = 0; s->bits[1] = 0; s->bits[2] = 0; s->bits[3] = 0; }
        else if (!s->bits[1]) {                         /* (HOLD: so many passes at the floor first: bits[3]) */
            lvl += r;
            if (lvl >= top) { lvl = top; if (s->bits[3] < (uint32_t)KN(c, s, KIND_FX, 6)) s->bits[3]++; else { s->bits[1] = (uint8_t)KN(c, s, KIND_FX, 2); s->bits[3] = 0; } }
        } else { lvl = lvl > r ? lvl - r : 0u; if (!lvl) { s->bits[1] = 0; s->bits[2]++; } }   /* (grown back: RANDOM's next order) */
        s->bits[0] = (uint8_t)lvl;
    }
    if (kind == KIND_FX && s->type == F_MUTATE) mutate_pass(c, s);
    if (kind == KIND_FX && s->type == F_CLIMB && KN(c, s, KIND_FX, 5)) {   /* DRUNK: a move up or down each EVERY passes */
        int32_t iv = KN(c, s, KIND_FX, 0), st = iv ? KN(c, s, KIND_FX, 1) / (iv < 0 ? -iv : iv) : 1, at = s->bits[0];
        if (st < 1) st = 1;
        if (!c->pass) at = 0;
        else if (c->pass % (uint32_t)KN(c, s, KIND_FX, 3) == 0u) { at += rnd() & 1u ? 1 : -1; if (at < 0) at = 1; if (at > st) at = st - 1; if (at < 0) at = 0; }
        s->bits[0] = (uint8_t)at;
    }
    if (kind == KIND_FX && s->type == F_SHUFFLE && c->pass % (uint32_t)KN(c, s, KIND_FX, 1) == 0u) {
        uint32_t i, len = c->len;                       /* RANDOM: a new order */
        for (i = 0; i < len; i++) s->notes[i] = (uint8_t)i;
        for (i = len - 1u; i > 0u; i--) { uint32_t j = rnd() % (i + 1u); uint8_t x = s->notes[i]; s->notes[i] = s->notes[j]; s->notes[j] = x; }
    }
#ifdef RECESS
    rcs_pass(c, kind, s);                               /* (RECESS's modules; SHUFFLE's CHOP) */
#endif
}

/* RULES: is this step one the rule judges, and what does it say */
static int rule_says(ctx_t *c, slot_t *s)
{
    uint32_t st = c->st, len = c->len, a = (uint32_t)KN(c, s, KIND_FX, 1), b = (uint32_t)KN(c, s, KIND_FX, 2), rule = (uint32_t)KN(c, s, KIND_FX, 0);
    uint32_t ps = c->pass + (uint32_t)KN(c, s, KIND_FX, 6);   /* OFFSET */
    int in, yes;
    switch (KN(c, s, KIND_FX, 3)) {
    case 1: in = st % 2u == 0u; break;                  /* (steps counted from 1) */
    case 2: in = st % 2u == 1u; break;
    case 3: in = st % 4u == 0u; break;
    case 4: in = st % 4u != 0u; break;
    case 5: in = st < len / 2u; break;
    case 6: in = st >= len / 2u; break;
    default: in = 1; break;
    }
    if (!in) return 2;                                  /* (not judged: it plays) */
    if (a > b) a = b;
    switch (rule) {
    case 0: yes = ps % b == a - 1u; break;
    case 1: yes = ps % b != a - 1u; break;
    case 2: yes = c->pass == 0u; break;
    case 3: yes = c->pass != 0u; break;
    case 4: yes = !c->preview && FILLING; break;
    case 5: yes = c->preview || !FILLING; break;
    case 6: return rule_yes[c->t % NSEQ];
    default: return !rule_yes[c->t % NSEQ];
    }
    if (!c->preview) rule_yes[c->t % NSEQ] = (uint8_t)yes;
    return yes;
}

static void sort_notes(notes_t *n, int down)
{
    uint32_t i, j;
    for (i = 1; i < n->n; i++)
        for (j = i; j > 0u && (down ? n->nt[j].pitch > n->nt[j - 1u].pitch : n->nt[j].pitch < n->nt[j - 1u].pitch); j--) {
            note_t x = n->nt[j]; n->nt[j] = n->nt[j - 1u]; n->nt[j - 1u] = x;
        }
}

static uint32_t next_note(const ctx_t *c, uint32_t *gap)  /* the next note the track played (last pass), and how far */
{
    uint32_t i;
    for (i = 1; i < c->len; i++) {
        const disp_t *d = &disp[c->t % NSEQ][(c->st + i) % c->len];
        if (d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED) { *gap = i; return d->played; }
    }
    *gap = 1;
    return c->last;
}

static int its_note(const ctx_t *c, uint32_t off)     /* a note the track itself played, off steps on (CONNECT) */
{
    uint32_t k = disp[c->t % NSEQ][(c->st + off) % c->len].kind;
    return k == K_WRITTEN || k == K_CHANGED;
}

static void transpose(notes_t *n, int32_t by)
{
    uint32_t i;
    for (i = 0; i < n->n; i++) n->nt[i].pitch = (uint8_t)clamp_note((int32_t)n->nt[i].pitch + by);
}

static uint32_t weight(const ctx_t *c, slot_t *s, uint32_t pc) { return (uint32_t)KN(c, s, KIND_FX, 1u + pc % 12u); }

void fx_note(ctx_t *c, slot_t *s, uint32_t k, notes_t *n)
{
    uint32_t i;
    (void)k;
    switch (s->type) {
    case F_CHANCE: {                                    /* KEEP: some never dropped; LOCK: the same dice; QUIET: softer first */
        uint32_t amt = (uint32_t)KN(c, s, KIND_FX, 0), keep = (uint32_t)KN(c, s, KIND_FX, 1), lock = (uint32_t)KN(c, s, KIND_FX, 2);
        uint32_t quiet = (uint32_t)KN(c, s, KIND_FX, 3), acc = 0, v = 0, r;
        if (!n->n || c->preview) break;
        for (i = 0; i < n->n; i++) { acc |= n->nt[i].flags & N_ACCENT; if (n->nt[i].vel > v) v = n->nt[i].vel; }
        if ((keep == 1u && acc) || (keep == 2u && c->st % 16u == 0u) || (keep == 3u && c->st % 4u == 0u)) break;
        if (quiet) amt = amt * (100u - quiet * (128u - (v > 127u ? 127u : v < 1u ? 1u : v)) / 127u) / 100u;   /* (the softest, 1: gone at 100%) */
        r = (lock ? hash3(c->pass / lock, c->st, (uint32_t)(uintptr_t)s) : rnd()) % 100u;
        if (r >= amt) n->n = 0;
        break;
    }
    case F_SHIFT: {                                     /* IN KEY: by its notes; OFFSET: which of each EVERY; ALTERNATE */
        int32_t by = KN(c, s, KIND_FX, 0), every = KN(c, s, KIND_FX, 1);
        uint32_t e = every > 1 ? (uint32_t)every : 1u;
        if (e > 1u && c->st % e != (uint32_t)KN(c, s, KIND_FX, 3) % e) break;
        if (KN(c, s, KIND_FX, 4) && (c->st / e) & 1u) by = -by;
        if (KN(c, s, KIND_FX, 2)) { for (i = 0; i < n->n; i++) n->nt[i].pitch = (uint8_t)key_steps(n->nt[i].pitch, by); }
        else transpose(n, by);
        break;
    }
    case F_SCALE: {                                     /* LEAVE: some outside left; ROUND: which way; OUTSIDE: PULL, DROP */
        uint32_t root = (uint32_t)KN(c, s, KIND_FX, 0), sc = (uint32_t)KN(c, s, KIND_FX, 1), mask, j = 0;
        uint32_t leave = (uint32_t)KN(c, s, KIND_FX, 2), round = (uint32_t)KN(c, s, KIND_FX, 3), drop = (uint32_t)KN(c, s, KIND_FX, 4);
        if (sc == SC_THECHORD) { mask = chord_mask ? chord_mask : 1u; root = 0; }   /* THE CHORD: its notes, as they are */
        else { mask = sc == SC_THEKEY ? key_mask() : SCALE_MASK[sc_mood(sc) % NSCALE]; if (root >= 12u) root = key_now; }
        for (i = 0; i < n->n; i++) {
            note_t nt = n->nt[i];
            if (!(mask & (1u << ((nt.pitch + 12u - root % 12u) % 12u)))) {   /* (outside it) */
                if (leave && !c->preview && rnd() % 100u < leave) {}
                else if (drop) continue;
                else nt.pitch = (uint8_t)(round ? quantize_dir(nt.pitch, root, mask, round == 1u ? 1 : -1) : quantize_mask(nt.pitch, root, mask));
            }
            n->nt[j++] = nt;
        }
        n->n = j;
        break;
    }
    case F_HARMONY: {
        static const int8_t ADDS[6][3] = {{2, 0, 0}, {4, 0, 0}, {5, 0, 0}, {7, 0, 0}, {2, 4, 0}, {2, 4, 6}};
        uint32_t add = (uint32_t)KN(c, s, KIND_FX, 0), m = n->n, j, on = (uint32_t)KN(c, s, KIND_FX, 3), ev = (uint32_t)KN(c, s, KIND_FX, 5);
        uint32_t later = (uint32_t)KN(c, s, KIND_FX, 6);
        int32_t dir = KN(c, s, KIND_FX, 1) ? -1 : 1, oc = 12 * KN(c, s, KIND_FX, 4);
        if (!m || (on == 2u && c->st % 4u) || (on == 3u && !(c->st % 4u))) break;
        if (ev > 1u && !c->preview && s->bits[0]++ % ev) break;   /* (EVERY: its count of notes, in its bits) */
        for (i = 0; i < m; i++) {
            note_t nt = n->nt[i];
            uint32_t m0 = n->n, q;
            if (on == 1u && !(nt.flags & N_ACCENT)) continue;
            nt.vel = (uint8_t)(1u + nt.vel * (uint32_t)KN(c, s, KIND_FX, 2) / 100u);
            nt.flags = (uint8_t)((nt.flags & ~N_SLIDE) | N_POLY);
            if (add == 3u) {                            /* OCTAVE */
                if (n->n < MAXN) { nt.pitch = (uint8_t)clamp_note((int32_t)n->nt[i].pitch + 12 * dir); n->nt[n->n++] = nt; }
            } else if (add == 6u) {                     /* THE CHORD: its notes within an octave */
                for (j = 1; j < 12u && n->n < MAXN; j++) {
                    int32_t q = (int32_t)n->nt[i].pitch + (int32_t)j * dir;
                    if (q >= 0 && q <= 127 && (chord_mask >> (q % 12)) & 1u) { nt.pitch = (uint8_t)q; n->nt[n->n++] = nt; }
                }
            } else
                for (j = 0; j < 3u && ADDS[add % 6u][j] && n->n < MAXN; j++) {
                    nt.pitch = (uint8_t)degree_move(n->nt[i].pitch, ADDS[add % 6u][j] * dir);
                    n->nt[n->n++] = nt;
                }
            for (q = m0; q < n->n; q++) {               /* (OCTAVE: the added ones moved; LATER: one after another) */
                n->nt[q].pitch = (uint8_t)clamp_note((int32_t)n->nt[q].pitch + oc);
                n->nt[q].at = (uint16_t)(n->nt[q].at + later * (q - m0 + 1u));
            }
        }
        break;
    }
    case F_MUTATE: {                                    /* this pass's changes (or a pass ago's) */
        uint32_t st = c->st, row = row_of(c->t, F_MUTATE, 0), back = row < NROWS && first_of(c->t, s, F_MUTATE) ? mut_back[row] : 0u;
        uint8_t off, fl;
        if (back) {
            uint32_t h = (mut_head[row] + NHIST - back) % NHIST;
            off = mut_hist[row][h][st];
            fl = (uint8_t)(mut_hbits[row][h][st >> 3] >> (st & 7u) & 1u);
        } else { off = s->notes[st]; fl = (uint8_t)bit(s, st); }
        {
            uint32_t pcs = lock_pcs(c->t), j;           /* (a track with a KEY: it moves in its notes, not semitones) */
            int32_t by = off > 127u ? 0 : (int32_t)off - 64;
            if (fl) {
                if (n->n) n->n = 0;                     /* a note became a rest */
                else {                                  /* a rest became a note: the track's last, moved */
                    note_t nt = {0, 90u, 24u, 0, 0, 0, 0};
                    nt.pitch = (uint8_t)lock_move(c->last, by, pcs);
                    n->nt[0] = nt; n->n = 1;
                }
            } else if (by) for (j = 0; j < n->n; j++) n->nt[j].pitch = (uint8_t)lock_move(n->nt[j].pitch, by, pcs);
        }
        break;
    }
    case F_RULES: {                                     /* OTHERWISE; DROP; KEEP */
        uint32_t ow = (uint32_t)KN(c, s, KIND_FX, 4), dr = (uint32_t)KN(c, s, KIND_FX, 5), kp = (uint32_t)KN(c, s, KIND_FX, 7), i;
        int y;
        if (!n->n) break;
        y = rule_says(c, s);
        if (y == 1 && dr && !c->preview && chance(dr)) y = 0;
        if ((kp == 1u && !c->st) || (kp == 2u && !(c->st % 4u))) y = 1;
        if (y) break;
        if (ow == 1u) for (i = 0; i < n->n; i++) n->nt[i].vel = (uint8_t)(1u + n->nt[i].vel * 2u / 5u);
        else if (ow == 2u) transpose(n, -12);
        else n->n = 0;
        break;
    }
    case F_CLIMB: {                                     /* IN KEY; DRUNK (where it walked: bits[0]); WHERE */
        int32_t iv = KN(c, s, KIND_FX, 0), lim = KN(c, s, KIND_FX, 1), steps, at, k2 = (int32_t)(c->pass / (uint32_t)KN(c, s, KIND_FX, 3));
        uint32_t wh = (uint32_t)KN(c, s, KIND_FX, 6);
        if (!iv || (wh == 1u && c->st % 4u) || (wh == 2u && !(c->st % 4u))) break;
        steps = lim / (iv < 0 ? -iv : iv);
        if (steps < 1) steps = 1;
        switch (KN(c, s, KIND_FX, 2)) {
        case 1: at = k2 % (2 * steps); if (at > steps) at = 2 * steps - at; break;
        case 2: at = k2 < steps ? k2 : steps; break;
        default: at = k2 % (steps + 1); break;
        }
        if (KN(c, s, KIND_FX, 5)) at = s->bits[0] > (uint32_t)steps ? steps : (int32_t)s->bits[0];
        if (KN(c, s, KIND_FX, 4)) { for (i = 0; i < n->n; i++) n->nt[i].pitch = (uint8_t)degree_move(n->nt[i].pitch, at * iv); }
        else transpose(n, at * iv);
        break;
    }
    case F_MIRROR: {                                    /* INVERT, BOTH: upside down around AXIS (AXIS FROM; IN KEY; WHICH) */
        int32_t axis = KN(c, s, KIND_FX, 1);
        uint32_t from = (uint32_t)KN(c, s, KIND_FX, 3), which = (uint32_t)KN(c, s, KIND_FX, 4);
        if (KN(c, s, KIND_FX, 0) == 1) break;
        if ((which == 1u && c->st < c->len / 2u) || (which == 2u && !(c->st & 1u))) break;
        if (from == 1u) {                               /* FIRST: the pass's first note (kept in its bits) */
            if (!c->preview && n->n && s->bits[5] != (uint8_t)(c->pass + 1u)) { s->bits[4] = n->nt[0].pitch; s->bits[5] = (uint8_t)(c->pass + 1u); }
            if (s->bits[5]) axis = s->bits[4];
        } else if (from == 2u) {                        /* THE KEY: its root, nearest the AXIS knob */
            int32_t a = axis - (int32_t)(((uint32_t)axis + 12u - key_now % 12u) % 12u);
            axis = axis - a > 6 ? a + 12 : a;
        }
        for (i = 0; i < n->n; i++) {
            uint32_t q = (uint32_t)clamp_note(2 * axis - (int32_t)n->nt[i].pitch);
            n->nt[i].pitch = (uint8_t)(KN(c, s, KIND_FX, 2) ? quantize_mask(q, key_now, key_mask()) : q);
        }
        break;
    }
    case F_RATCHET: {                                   /* PITCH (IN KEY): each one moved; ON: which notes; SPAN: 1-4 steps */
        uint32_t cnt = (uint32_t)KN(c, s, KIND_FX, 0), curve = (uint32_t)KN(c, s, KIND_FX, 2), m = n->n, j, out = 0;
        uint32_t on = (uint32_t)KN(c, s, KIND_FX, 4), span = TICKS * (uint32_t)KN(c, s, KIND_FX, 5);
        int32_t pt = KN(c, s, KIND_FX, 3);
        notes_t r;
        if (!m || m * cnt > MAXN) break;
        if ((on == 1u && !(n->nt[0].flags & N_ACCENT)) || (on == 2u && c->st % 4u) || (on == 3u && !(c->st % 4u))) break;
        if (c->preview ? KN(c, s, KIND_FX, 1) < 50 : !chance((uint32_t)KN(c, s, KIND_FX, 1))) break;
        for (i = 0; i < m; i++)
            for (j = 0; j < cnt; j++) {
                note_t nt = n->nt[i];
                float f = (float)j / (float)cnt;
                uint32_t sp = span / cnt;
                if (curve == 1u) f = 1.0f - (1.0f - f) * (1.0f - f);   /* FASTER: the gaps shrink */
                else if (curve == 2u) f = f * f;                       /* SLOWER: they grow */
                nt.at = (uint16_t)(nt.at + (uint32_t)(f * (float)span));
                if (pt && j) nt.pitch = (uint8_t)(KN(c, s, KIND_FX, 6) ? key_steps(nt.pitch, pt * (int32_t)j) : (uint32_t)clamp_note((int32_t)nt.pitch + pt * (int32_t)j));
                nt.gate = (uint8_t)(nt.gate < sp * 3u / 4u ? nt.gate : sp * 3u / 4u < 2u ? 2u : sp * 3u / 4u);
                if (curve == 3u) nt.vel = (uint8_t)(1u + (uint32_t)nt.vel * (cnt - j) / cnt);
                if (j) nt.flags &= (uint8_t)~N_SLIDE;
                r.nt[out++] = nt;
            }
        r.n = out;
        *n = r;
        break;
    }
    case F_ECHO: {                                      /* IN KEY; SHORTER; WHICH; DRIFT */
        uint32_t m = n->n, rep = (uint32_t)KN(c, s, KIND_FX, 1), dt = TIME_TICKS[(uint32_t)KN(c, s, KIND_FX, 0) % 6u], j;
        uint32_t ik = (uint32_t)KN(c, s, KIND_FX, 4), sh = (uint32_t)KN(c, s, KIND_FX, 5), dr = (uint32_t)KN(c, s, KIND_FX, 7);
        int32_t fade = KN(c, s, KIND_FX, 2), pitch = KN(c, s, KIND_FX, 3);
        for (i = 0; i < m; i++) {
            if (KN(c, s, KIND_FX, 6) && !(n->nt[i].flags & N_ACCENT)) continue;
            for (j = 1; j <= rep && n->n < MAXN; j++) {
                note_t nt = n->nt[i];
                int32_t v = (int32_t)nt.vel, f;
                uint32_t g = nt.gate;
                for (f = 0; f < (int32_t)j; f++) { v = v * (100 - fade) / 100; g = g * (100u - sh) / 100u; }
                if (v < 1) break;
                nt.at = (uint16_t)(nt.at + j * dt + dt * dr * j * (j - 1u) / 800u);
                nt.vel = (uint8_t)v;
                if (sh) nt.gate = (uint8_t)(g < 1u ? 1u : g);
                nt.pitch = (uint8_t)(ik ? degree_move(nt.pitch, pitch * (int32_t)j) : clamp_note((int32_t)nt.pitch + pitch * (int32_t)j));
                nt.flags = (uint8_t)((nt.flags & ~(N_SLIDE | N_ACCENT)) | N_POLY);
                n->nt[n->n++] = nt;
            }
        }
        break;
    }
    case F_ARP: fx_arp(c, s, n); break;
    case F_HUMAN: {                                     /* DRIFT: a slow walk late; LENGTH; ON TIME: some kept on the grid; LAID BACK */
        uint32_t drift = (uint32_t)KN(c, s, KIND_FX, 2), lenv = (uint32_t)KN(c, s, KIND_FX, 3), ontime = (uint32_t)KN(c, s, KIND_FX, 4);
        uint32_t back = (uint32_t)KN(c, s, KIND_FX, 5) * 12u / 100u, walk = 0;
        if (c->preview) break;
        if (drift && n->n) {                            /* (its place in its bits: a step at a time, up, down or still) */
            uint32_t most = drift * 12u / 100u, d = rnd() % 3u;
            walk = s->bits[6];
            walk = d == 0u && walk ? walk - 1u : d == 2u && walk < most ? walk + 1u : walk;
            if (walk > most) walk = most;
            s->bits[6] = (uint8_t)walk;
        }
        for (i = 0; i < n->n; i++) {
            uint32_t late = (uint32_t)KN(c, s, KIND_FX, 0) * 12u / 100u, vv = (uint32_t)KN(c, s, KIND_FX, 1) * 40u / 100u, a;
            int32_t v = (int32_t)n->nt[i].vel + (int32_t)(rnd() % (2u * vv + 1u)) - (int32_t)vv;
            a = rnd() % (late + 1u);
            if (!((ontime == 1u && (n->nt[i].flags & N_ACCENT)) || (ontime == 2u && c->st % 4u == 0u))) n->nt[i].at = (uint16_t)(n->nt[i].at + a + walk + back);
            n->nt[i].vel = (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
            if (lenv) {
                int32_t g = n->nt[i].gate, r = g * (int32_t)lenv / 200;
                g += (int32_t)(rnd() % (uint32_t)(2 * r + 1)) - r;
                n->nt[i].gate = (uint8_t)(g < 1 ? 1 : g > 255 ? 255 : g);
            }
        }
        break;
    }
    case F_GRACE: {                                     /* ON: which notes; SPACING; IN KEY; FROM LAST */
        uint32_t kind = (uint32_t)KN(c, s, KIND_FX, 0), g = kind == 1u ? 2u : 1u, j, on = (uint32_t)KN(c, s, KIND_FX, 2);
        uint32_t sp = (uint32_t)KN(c, s, KIND_FX, 3), prev = s->bits[9];
        note_t main;
        if (!n->n || n->n + g > MAXN) break;
        if (!c->preview) s->bits[9] = (uint8_t)(n->nt[0].pitch + 1u);   /* (FROM LAST: the note before, kept) */
        if ((on == 1u && !(n->nt[0].flags & N_ACCENT)) || (on == 2u && c->st % 4u) || (on == 3u && !(c->st % 4u))) break;
        if (c->preview ? KN(c, s, KIND_FX, 1) < 50 : !chance((uint32_t)KN(c, s, KIND_FX, 1))) break;
        main = n->nt[0];
        for (i = n->n; i-- > 1u;) n->nt[i + g] = n->nt[i];
        for (j = 0; j < g; j++) {
            note_t gr = main;
            int32_t by = kind == 2u ? 2 : kind == 3u ? -1 : 0;
            gr.pitch = (uint8_t)(KN(c, s, KIND_FX, 5) && prev ? prev - 1u
                                 : KN(c, s, KIND_FX, 4) && by ? key_steps(main.pitch, by > 0 ? 1 : -1) : (uint32_t)clamp_note((int32_t)main.pitch + by));
            gr.vel = (uint8_t)(main.vel * 3u / 5u + 1u);
            gr.gate = (uint8_t)(2u * sp);
            gr.at = (uint16_t)(main.at + j * 2u * sp);
            gr.flags = 0;
            n->nt[j] = gr;
        }
        main.at = (uint16_t)(main.at + 2u * g * sp + 1u);
        main.flags &= (uint8_t)~N_SLIDE;
        n->nt[g] = main;
        n->n += g;
        break;
    }
    case F_STRUM: {                                     /* FADE; CURVE: the gaps; RING: held to the last's end; LOOSE */
        uint32_t dir = (uint32_t)KN(c, s, KIND_FX, 1), sp = (uint32_t)KN(c, s, KIND_FX, 0), fade = (uint32_t)KN(c, s, KIND_FX, 2);
        uint32_t cv = (uint32_t)KN(c, s, KIND_FX, 3), loose = c->preview ? 0u : (uint32_t)KN(c, s, KIND_FX, 5), m, T, end;
        if (n->n < 2u) break;
        if (dir == 3u && !c->preview)
            for (i = n->n - 1u; i > 0u; i--) { uint32_t j = rnd() % (i + 1u); note_t x = n->nt[i]; n->nt[i] = n->nt[j]; n->nt[j] = x; }
        else sort_notes(n, dir == 1u || (dir == 2u && c->h % 2u));
        m = n->n - 1u; T = m * sp;
        for (i = 1; i < n->n; i++) {
            uint32_t d = cv == 2u ? T * i * i / (m * m) : cv == 1u ? T - T * (m - i) * (m - i) / (m * m) : i * sp, v;
            if (loose) d += (rnd() % (sp + 1u)) * loose / 100u;
            n->nt[i].at = (uint16_t)(n->nt[0].at + d);
            v = n->nt[i].vel * (100u - fade * i / n->n) / 100u;
            n->nt[i].vel = (uint8_t)(v < 1u ? 1u : v);
        }
        end = n->nt[m].at + n->nt[m].gate;
        if (KN(c, s, KIND_FX, 4))
            for (i = 0; i < m; i++) { uint32_t g = end - n->nt[i].at; n->nt[i].gate = (uint8_t)(g > 255u ? 255u : g); }
        break;
    }
    case F_CONNECT: {                                   /* on a rest: a note leading to the next; WHERE; IN KEY; LONGEST; LEGATO */
        uint32_t gap, nx, back = 0, fwd = 1, where = (uint32_t)KN(c, s, KIND_FX, 2), lg = (uint32_t)KN(c, s, KIND_FX, 4);
        int32_t to, from = (int32_t)c->last, p;
        note_t nt = {0, 70u, 24u, 0, 0, 0, 0};
        if (n->n) break;
        nx = next_note(c, &gap);
        if (where || lg) {                              /* (the rest it is in: back to, and on to, a note of its own) */
            while (back + 1u < c->len && !its_note(c, c->len - 1u - back)) back++;
            while (fwd < c->len && !its_note(c, fwd)) fwd++;
        }
        if ((where == 1u && fwd != 1u) || (where == 2u && back) || (lg && back + fwd > lg)) break;
        if (c->preview ? KN(c, s, KIND_FX, 0) < 50 : !chance((uint32_t)KN(c, s, KIND_FX, 0))) break;
        to = (int32_t)nx;
        switch (KN(c, s, KIND_FX, 1)) {
        case 1: p = to - 1; break;
        case 2: p = to + 2; break;
        case 3: p = from; nt.vel = 55u; break;
        default: p = from + (to - from) / (int32_t)(gap + 1u); if (p == from && to != from) p += to > from ? 1 : -1; break;
        }
        nt.pitch = (uint8_t)clamp_note(p);
        if (KN(c, s, KIND_FX, 3)) nt.pitch = (uint8_t)quantize_mask(nt.pitch, key_now, key_mask());
        if (KN(c, s, KIND_FX, 5)) { nt.flags = N_SLIDE; nt.gate = 48u; }
        n->nt[0] = nt; n->n = 1;
        break;
    }
    case F_DYNAMIC: {                                   /* g: 0..100, where it is loud; LENGTH: the gate too */
        uint32_t depth = (uint32_t)KN(c, s, KIND_FX, 1), f = 100u - depth * (100u - dyn_g(s, c->st, c->len, c->pass)) / 100u;
        for (i = 0; i < n->n; i++) {
            uint32_t v = n->nt[i].vel * f / 100u, g = n->nt[i].gate * f / 100u;
            n->nt[i].vel = (uint8_t)(v < 1u ? 1u : v);
            if (KN(c, s, KIND_FX, 3)) n->nt[i].gate = (uint8_t)(g < 1u ? 1u : g);
        }
        break;
    }
    case F_MERGE: {                                     /* LATER: a canon; WHERE; IN KEY; SOFTER */
        uint32_t x = (uint32_t)KN(c, s, KIND_FX, 0), later = (uint32_t)KN(c, s, KIND_FX, 3), p = heard_at(c, x, later), wh = (uint32_t)KN(c, s, KIND_FX, 4);
        note_t nt = {0, 100u, 24u, 0, 0, 0, 0};
        if (HX(x) == c->t || p > 127u || n->n >= MAXN || (wh == 1u && n->n) || (wh == 2u && !n->n)) break;
        if (c->preview ? KN(c, s, KIND_FX, 2) < 50 : !chance((uint32_t)KN(c, s, KIND_FX, 2))) break;
        nt.pitch = (uint8_t)clamp_note((int32_t)p + KN(c, s, KIND_FX, 1));
        if (KN(c, s, KIND_FX, 5)) nt.pitch = (uint8_t)quantize_mask(nt.pitch, key_now, key_mask());
        nt.vel = c->preview || later ? 100u : heard_vel[HX(x)];
        if (KN(c, s, KIND_FX, 6)) { uint32_t v = nt.vel * (100u - (uint32_t)KN(c, s, KIND_FX, 6)) / 100u; nt.vel = (uint8_t)(v < 1u ? 1u : v); }
        if (n->n) nt.flags = N_POLY;                    /* with this track's own: a voice of its own */
        n->nt[n->n++] = nt;
        break;
    }
    case F_TIDES: {                                     /* WAY: with it or against; LENGTH; THIN: quiet drops some; HEARS: all */
        uint32_t x = (uint32_t)KN(c, s, KIND_FX, 0), over = (uint32_t)KN(c, s, KIND_FX, 1), depth = (uint32_t)KN(c, s, KIND_FX, 2), j, busy = 0;
        uint32_t nx = 1u, lv, f, thin = (uint32_t)KN(c, s, KIND_FX, 5);
        if (KN(c, s, KIND_FX, 6)) {                     /* (every other one, each counted) */
            uint32_t k, all = (uint32_t)KI_HI(&slot_info(KIND_FX, F_TIDES)->p[0]) + 1u;
            for (k = 0, nx = 0; k < all; k++) if (HX(k) != c->t) { nx++; for (j = 1; j <= over; j++) busy += heard_at(c, k, j) <= 127u; }
            if (!nx) nx = 1u;
        } else for (j = 1; j <= over; j++) busy += heard_at(c, x, j) <= 127u;
        busy = busy * 100u / (over * nx);
        lv = busy * 2u > 100u ? 100u : busy * 2u;
        if (KN(c, s, KIND_FX, 3)) lv = 100u - lv;
        f = 100u - depth * (100u - lv) / 100u;
        if (thin && n->n && !c->preview && chance(thin * (100u - f) / 100u)) { n->n = 0; break; }
        for (i = 0; i < n->n; i++) {
            uint32_t v = n->nt[i].vel * f / 100u, g = n->nt[i].gate * f / 100u;
            n->nt[i].vel = (uint8_t)(v < 1u ? 1u : v);
            if (KN(c, s, KIND_FX, 4)) n->nt[i].gate = (uint8_t)(g < 1u ? 1u : g);
        }
        break;
    }
    case F_GHOSTS: {                                    /* WHERE; NOTE: last, next, a neighbour, the root; LENGTH; DOUBLE */
        note_t nt = {0, 30u, 6u, 0, 0, 0, 0};
        uint32_t wh = (uint32_t)KN(c, s, KIND_FX, 3), nm = (uint32_t)KN(c, s, KIND_FX, 4), p = c->last, gap, dbl = (uint32_t)KN(c, s, KIND_FX, 6);
        if (n->n || c->preview || (wh == 1u && !(c->st % 4u)) || (wh == 2u && !its_note(c, 1u))) break;
        if (!chance((uint32_t)KN(c, s, KIND_FX, 0))) break;
        if (nm == 1u) p = next_note(c, &gap);
        else if (nm == 2u) p = key_steps(p, rnd() % 2u ? 1 : -1);
        else if (nm == 3u) p = p - (p + 12u - key_now % 12u) % 12u;
        nt.pitch = (uint8_t)clamp_note((int32_t)p + 12 * KN(c, s, KIND_FX, 2));
        nt.vel = (uint8_t)KN(c, s, KIND_FX, 1);
        nt.gate = (uint8_t)KN(c, s, KIND_FX, 5);
        n->nt[0] = nt; n->n = 1;
        if (dbl && chance(dbl)) { nt.at = 24u; if (nt.gate > 18u) nt.gate = 18u; n->nt[0].gate = nt.gate; n->nt[1] = nt; n->n = 2; }
        break;
    }
    case F_KEYED: {                                     /* WHEN: held to the beat or bar (in its bits); IN KEY; MOVES; OCTAVES */
        int32_t lp = (int32_t)last_pitch[(uint32_t)KN(c, s, KIND_FX, 0) % NTRACK], sh = (lp - KN(c, s, KIND_FX, 1) + 120) % 12;
        uint32_t mv = (uint32_t)KN(c, s, KIND_FX, 4), wh = (uint32_t)KN(c, s, KIND_FX, 2);
        if (mv == 2u ? sh > 0 : !mv && sh > 6) sh -= 12;
        if (KN(c, s, KIND_FX, 5) && lp <= 127) sh = lp - 60 - KN(c, s, KIND_FX, 1);
        if (wh && !c->preview) {                        /* (the beat or bar it is in, and its move: the first note's there) */
            uint32_t idx = (c->pass * c->len + c->pos) / (wh == 1u ? 4u : 16u) % 255u + 1u;
            if (s->bits[7] == idx) sh = (int32_t)s->bits[8] - 128;
            else { s->bits[7] = (uint8_t)idx; s->bits[8] = (uint8_t)(sh + 128); }
        }
        transpose(n, sh);
        if (KN(c, s, KIND_FX, 3)) for (i = 0; i < n->n; i++) n->nt[i].pitch = (uint8_t)quantize_mask(n->nt[i].pitch, key_now, key_mask());
        break;
    }
    case F_PHASE: {                                     /* SHAPE: and back, one way, wander; OFFSET; ON TIME */
        uint32_t cyc = (uint32_t)KN(c, s, KIND_FX, 0) * c->len, k = ((c->pass + (uint32_t)KN(c, s, KIND_FX, 3)) * c->len + c->st);
        uint32_t at = k % cyc, half = cyc / 2u, tri, shp = (uint32_t)KN(c, s, KIND_FX, 2), ot = (uint32_t)KN(c, s, KIND_FX, 4);
        if (shp == 1u) tri = at * 100u / cyc;
        else if (shp == 2u && half) {                   /* (WANDER: from one dice to the next, a half cycle apart) */
            uint32_t salt = (uint32_t)(uintptr_t)s, a = hash3(k / half, 0, salt) % 101u, b = hash3(k / half + 1u, 0, salt) % 101u;
            tri = (a * (half - k % half) + b * (k % half)) / half;
        } else tri = half ? (at < half ? at * 100u / half : (cyc - at) * 100u / half) : 0u;
        for (i = 0; i < n->n; i++)
            if (!((ot == 1u && (n->nt[i].flags & N_ACCENT)) || (ot == 2u && c->st % 4u == 0u)))
                n->nt[i].at = (uint16_t)(n->nt[i].at + (uint32_t)KN(c, s, KIND_FX, 1) * tri / 100u);
        break;
    }
    case F_FORM: {                                      /* each section: keep it (a letter's first time) or play it back */
        const char *sh = FORM_NAME[(uint32_t)KN(c, s, KIND_FX, 0) % 9u];
        uint32_t bars = (uint32_t)KN(c, s, KIND_FX, 1), t, pp = (c->pass % bars) * c->len + c->pos;
        kept_t *kp;
        if (c->preview || !first_of(c->t, s, F_FORM)) break;
        if ((t = row_of(c->t, F_FORM, 1)) >= NROWS) break;   /* (FORM's memories, four at once) */
        if (c->pass % bars == 0u && c->pos == 0u) {     /* a section begins */
            uint32_t sec = (c->pass / bars) % 4u, round = c->pass / (bars * 4u), renew = (uint32_t)KN(c, s, KIND_FX, 2), j, first = 1;
            uint32_t L = (uint32_t)(sh[sec] - 'A') % 3u;
            for (j = 0; j < sec; j++) first &= sh[j] != sh[sec];
            form_L[t] = (uint8_t)L;
            if (!form_has[t][L] || (first && round && (renew == 1u || (renew == 2u && round % 2u == 0u) || (renew == 3u && round % 4u == 0u))))
                { form_mode[t] = 1u; form_has[t][L] = 1u; }
            else form_mode[t] = 2u;
        }
        if (pp >= MAXSTEP || !form_mode[t]) break;      /* (longer than 128 steps a section: as it plays) */
        kp = &form_kept[t][form_L[t] % 3u][pp];
        if (form_mode[t] == 1u) {                       /* keeping it, as it plays */
            kp->pitch = n->n ? n->nt[0].pitch : REST; kp->vel = n->n ? n->nt[0].vel : 0u;
            kp->gate = n->n ? n->nt[0].gate : 0u; kp->flags = n->n ? n->nt[0].flags : 0u;
        } else {                                        /* its letter again: as it was */
            note_t nt = {0, 100u, 24u, 0, 0, 0, 0};
            if (kp->pitch > 127u) { n->n = 0; break; }
            nt.pitch = kp->pitch; nt.vel = kp->vel; nt.gate = kp->gate; nt.flags = kp->flags;
            if (n->n) { nt.at = n->nt[0].at; nt.lockc = n->nt[0].lockc; nt.lockd = n->nt[0].lockd; }
            if (KN(c, s, KIND_FX, 3) && chance((uint32_t)KN(c, s, KIND_FX, 3))) nt.pitch = (uint8_t)key_steps(nt.pitch, rnd() % 2u ? 1 : -1);
            n->nt[0] = nt; n->n = 1;
        }
        if (form_L[t] == 1u) transpose(n, KN(c, s, KIND_FX, 4));   /* (B SHIFT) */
        if (KN(c, s, KIND_FX, 5) && n->n == 1u && c->pass % bars == bars - 1u && c->pos + 4u >= c->len) {   /* FILL: two each */
            note_t nt = n->nt[0];
            if (nt.gate > 18u) nt.gate = 18u;
            n->nt[0].gate = nt.gate; nt.at = (uint16_t)(nt.at + 24u); nt.flags = (uint8_t)((nt.flags & ~N_SLIDE) | N_ACCENT);
            n->nt[0].flags |= N_ACCENT; n->nt[1] = nt; n->n = 2;
        }
        break;
    }
    case F_WARP: {                                      /* RATE; AGE: worn in; SMEAR: the lengths; STOPS: a tape stop */
        uint32_t ph = eng_tick * (uint32_t)KN(c, s, KIND_FX, 3) % 64u, wow = (uint32_t)KN(c, s, KIND_FX, 0) * 16u / 100u, fl = (uint32_t)KN(c, s, KIND_FX, 1) * 4u / 100u;
        uint32_t tri = ph < 32u ? ph : 64u - ph, drop = (uint32_t)KN(c, s, KIND_FX, 2), age = (uint32_t)KN(c, s, KIND_FX, 4), sm = (uint32_t)KN(c, s, KIND_FX, 5);
        uint32_t sb = (uint32_t)KN(c, s, KIND_FX, 6);
        if (c->preview) break;
        if (age && c->pass < age) { wow = wow * c->pass / age; fl = fl * c->pass / age; drop = drop * c->pass / age; }
        for (i = 0; i < n->n; i++) {
            n->nt[i].at = (uint16_t)(n->nt[i].at + wow * tri / 32u + rnd() % (fl + 1u));
            if (drop) n->nt[i].vel = (uint8_t)(1u + n->nt[i].vel * (200u - rnd() % (drop + 1u)) / 200u);
            if (sm) { int32_t g = n->nt[i].gate, r = g * (int32_t)sm / 200; g += (int32_t)(rnd() % (uint32_t)(2 * r + 1)) - r; n->nt[i].gate = (uint8_t)(g < 1 ? 1 : g > 255 ? 255 : g); }
        }
        if (n->n && chance(drop / 4u)) n->n = 0;
        if (sb && n->n && c->pass % (2u << sb) == (2u << sb) - 1u && c->pos + 4u >= c->len) {   /* (STOPS: the bar's last beat slows, fades) */
            uint32_t k = c->pos + 4u - c->len;
            if (k >= 3u) n->n = 0;
            for (i = 0; i < n->n; i++) { n->nt[i].at = (uint16_t)(n->nt[i].at + k * 8u); n->nt[i].vel = (uint8_t)(1u + n->nt[i].vel * (3u - k) / 3u); }
        }
        break;
    }
    case F_ERODE: {                                     /* KEEP; ORDER: same, random each time, from the end, softest; SOFTEN */
        uint32_t keep = (uint32_t)KN(c, s, KIND_FX, 3), ord = (uint32_t)KN(c, s, KIND_FX, 4), lvl = c->preview ? 0u : s->bits[0], rk;
        if (!n->n || (keep == 1u && c->st == 0u) || (keep == 2u && c->st % 4u == 0u)) break;
        rk = ord == 1u ? hash3(s->bits[2], c->st, (uint32_t)(uintptr_t)s) % 100u : ord == 2u ? (c->len - 1u - c->st % c->len) * 100u / c->len
           : ord == 3u ? n->nt[0].vel * 100u / 128u : erode_rank(c->t, c->st);
        if (rk < lvl) { n->n = 0; break; }
        if (KN(c, s, KIND_FX, 5) && lvl && rk < lvl + 20u)   /* (SOFTEN: the next to go, quieter) */
            for (i = 0; i < n->n; i++) n->nt[i].vel = (uint8_t)(1u + n->nt[i].vel * (rk - lvl) / 20u);
        break;
    }
    case F_WEIGHTS: {                                   /* each note: a likelier one within REACH */
        int32_t reach = KN(c, s, KIND_FX, 0), d;
        for (i = 0; i < n->n; i++) {
            uint32_t p = n->nt[i].pitch, total = 0, best = p, bw = 0;
            for (d = -reach; d <= reach; d++) {
                int32_t q = (int32_t)p + d;
                uint32_t w;
                if (q < 0 || q > 127) continue;
                w = weight(c, s, (uint32_t)q);
                total += w;
                if (w > bw || (w == bw && (d < 0 ? -d : d) < ((int32_t)best - (int32_t)p < 0 ? (int32_t)p - (int32_t)best : (int32_t)best - (int32_t)p))) { bw = w; best = (uint32_t)q; }
            }
            if (!total) continue;
            if (c->preview) { n->nt[i].pitch = (uint8_t)best; continue; }
            {
                uint32_t r = rnd() % total;
                for (d = -reach; d <= reach; d++) {
                    int32_t q = (int32_t)p + d;
                    uint32_t w;
                    if (q < 0 || q > 127) continue;
                    w = weight(c, s, (uint32_t)q);
                    if (r < w) { n->nt[i].pitch = (uint8_t)q; break; }
                    r -= w;
                }
            }
        }
        break;
    }
#ifdef RECESS
    default: if (!rcs_fx(c, s, n)) fx_chord(c, s, n); break;
#else
    default: fx_chord(c, s, n); break;
#endif
    }
}

/* ---- what a module starts with (main loop) ---- */
void slot_init(slot_t *s, uint32_t kind, uint32_t type)
{
    uint32_t i;
    init_more(s, kind, type);
    if (kind == KIND_RH && type == R_RANDOM)            /* a first roll of the dice */
        for (i = 0; i < MAXSTEP; i++) if (urnd() % 100u < 25u) s->bits[i >> 3] |= (uint8_t)(1u << (i & 7u));
    if (kind == KIND_PI && type == P_RANDOM)
        for (i = 0; i < MAXSTEP; i++) s->notes[i] = (uint8_t)(60u + urnd() % 13u);
    if (kind == KIND_RH && type == R_TURING) { uint32_t r = urnd(); s->notes[0] = (uint8_t)r; s->notes[1] = (uint8_t)(r >> 8); }
    if (kind == KIND_PI && type == P_TURING) { uint32_t r = urnd(); s->bits[0] = (uint8_t)r; s->bits[1] = (uint8_t)(r >> 8); }
    if (kind == KIND_PI && type == P_DRUNK) s->bits[0] = 60u;
    if (kind == KIND_PI && type == P_TONNETZ) { s->bits[0] = key_now; s->bits[1] = (uint8_t)key_is_minor(); }
    if (kind == KIND_FX && type == F_MUTATE) for (i = 0; i < MAXSTEP; i++) s->notes[i] = 64u;   /* no change yet */
    if (kind == KIND_FX && type == F_SHUFFLE) for (i = 0; i < MAXSTEP; i++) s->notes[i] = (uint8_t)i;
}

uint32_t knob_lib(const char *const *list)              /* (PICK) a knob whose names read like a library: its list */
{
    if (!list) return LIB_NONE;
    if (list == BREAK_NAME) return LIB_BREAK;
    if (list == MORSE_WORD) return LIB_WORD;
    if (list == SCALEKEY_NAME) return LIB_SCALE;
#ifndef RECESS
    if (list == TUNE_NAME) return LIB_TUNE;
#endif
    return LIB_NONE;
}
uint32_t mood_mask(uint32_t mood) { return SCALE_MASK[mood % NSCALE]; }
