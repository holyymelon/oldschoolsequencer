/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's modules: what each rhythm, pitch and FX module is (its knobs, in oss.h's mod_info_t) and does.
 *
 * Rhythm modules say whether a step plays; pitch modules give its note; FX turn the note into notes. A module keeps
 * what it must remember in its slot (saved with the set): bits[] (a rhythm's FLIP mask, or its dice) and notes[]
 * (a pitch module's notes; any module's own bytes). What it only needs while playing lives here, per track.
 * Everything runs in the audio interrupt, once per step; the knobs are read as played (knob_of: routes and macros). */
#include "oss_eng.h"

/* ---- names ---- */
#define NSCALE 10u
static const uint16_t SCALE_MASK[NSCALE] = {        /* bit d: degree d (semitones above the root) is in */
    0x0FFF, 0x0AB5, 0x05AD, 0x06AD, 0x05AB, 0x0AD5, 0x06B5, 0x0295, 0x04A9, 0x04E9,
};
const char *const SCALE_NAME[NSCALE] = {
    "CHROMATIC", "MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "MAJOR PENTATONIC", "MINOR PENTATONIC", "BLUES",
};
const char *const ROOT_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const RULE_NAME[8] = {"A:B", "NOT A:B", "FIRST", "NOT FIRST", "FILL", "NOT FILL", "AFTER YES", "AFTER NO"};
static const char *const WHERE_NAME[7] = {"ALL STEPS", "ODD", "EVEN", "ON BEAT", "OFF BEAT", "EARLY", "LATE"};
static const char *const CLIMB_NAME[3] = {"WRAP", "FOLD", "HOLD"};
static const char *const PATH_NAME[5] = {"FORWARD", "BACKWARD", "PINGPONG", "RANDOM", "WANDER"};
static const char *const EVERY_NAME[17] = {"FIXED", "1 PASS", "2 PASSES", "3 PASSES", "4 PASSES", "5 PASSES", "6 PASSES",
                                           "7 PASSES", "8 PASSES", "9 PASSES", "10 PASSES", "11 PASSES", "12 PASSES",
                                           "13 PASSES", "14 PASSES", "15 PASSES", "16 PASSES"};
static const char *const MIRROR_NAME[3] = {"INVERT", "BACKWARDS", "BOTH"};
static const char *const CURVE_NAME[4] = {"EVEN", "FASTER", "SLOWER", "FADING"};
static const char *const TIME_NAME[6] = {"1/4 STEP", "1/2 STEP", "1 STEP", "2 STEPS", "3 STEPS", "4 STEPS"};
static const uint16_t TIME_TICKS[6] = {12, 24, 48, 96, 144, 192};
static const char *const ARP_NAME[5] = {"UP", "DOWN", "UP DOWN", "RANDOM", "AS PLAYED"};
static const char *const RATE_NAME[4] = {"1 A STEP", "2 A STEP", "3 A STEP", "4 A STEP"};
static const char *const GRACE_NAME[4] = {"FLAM", "DRAG", "ABOVE", "BELOW"};
static const char *const STRUM_NAME[4] = {"UP", "DOWN", "BOTH WAYS", "RANDOM"};
static const char *const SHUFFLE_NAME[4] = {"PAIRS", "BEATS", "HALVES", "RANDOM"};
static const char *const CONNECT_NAME[4] = {"LINE", "FROM BELOW", "FROM ABOVE", "REPEAT"};
static const char *const SHAPE_NAME[5] = {"RISE", "FALL", "ARCH", "WAVE", "BEATS"};
static const char *const WITH_NAME[2] = {"WITH IT", "AGAINST"};
static const char *const BACK_NAME[4] = {"1 BEAT", "2 BEATS", "1 BAR", "2 BARS"};
static const uint8_t BACK_16[4] = {4, 8, 16, 32};
static const char *const HISTORY_NAME[9] = {"NOW", "1 PASS AGO", "2 PASSES", "3 PASSES", "4 PASSES", "5 PASSES", "6 PASSES",
                                            "7 PASSES", "8 PASSES"};

#define K(n, lo, hi, def, fmt) {n, lo, hi, def, fmt, ROLE_NONE, 0}
#define KR(n, lo, hi, def, fmt, role) {n, lo, hi, def, fmt, role, 0}
#define KL(n, hi, def, list) {n, 0, hi, def, F_LIST, ROLE_NONE, list}

const mod_info_t RH_INFO[R_NTYPES] = {
    {"EMPTY", "", 0, {K(0, 0, 0, 0, 0)}},
    {"STEPS", "THE STEPS YOU WRITE (SEQ: THE WHITE KEYS)", 0, {K(0, 0, 0, 0, 0)}},
    {"EUCLID", "PULSES SPREAD EVENLY OVER ITS STEPS", 4,
     {KR("PULSES", 0, 32, 5, F_NUM, ROLE_DENSITY), K("STEPS", 1, 32, 16, F_NUM), K("ROTATE", 0, 31, 0, F_NUM), K("VELOCITY", 1, 127, 100, F_NUM)}},
    {"RANDOM", "RANDOM HITS; LOCK KEEPS THEM", 2,
     {KR("DENSITY", 0, 100, 25, F_PCT, ROLE_DENSITY), KR("LOCK", 0, 100, 75, F_PCT, ROLE_LOCK)}},
    {"TURING", "A LOOP OF RANDOM BITS SHIFTING ROUND (MUSIC THING'S TURING MACHINE): LOCK 100% REPEATS IT, LESS LETS IT SLIP. "
               "ITS LENGTH IS ITS OWN, SO IT DRIFTS AGAINST THE TRACK", 3,
     {K("LENGTH", 2, 16, 8, F_NUM), KR("LOCK", 0, 100, 90, F_PCT, ROLE_LOCK), KR("DENSITY", 0, 100, 50, F_PCT, ROLE_DENSITY)}},
    {"FOLLOW", "PLAYS WHEN ANOTHER TRACK PLAYS (WITH IT), OR ONLY WHEN IT DOESN'T (AGAINST)", 2,
     {K("TRACK", 0, 7, 0, F_TRACKN), KL("MODE", 1, 0, WITH_NAME)}},
    {"CANON", "ANOTHER TRACK'S RHYTHM, DELAY 16THS LATER", 2,
     {K("TRACK", 0, 7, 0, F_TRACKN), K("DELAY", 1, 64, 8, F_NUM)}},
    {"REPLY", "ANSWERS ANOTHER TRACK: WHAT IT PLAYED A WHILE BACK, ONLY WHERE IT IS QUIET NOW", 2,
     {K("TRACK", 0, 7, 0, F_TRACKN), KL("BACK", 3, 2, BACK_NAME)}},
};
const mod_info_t PI_INFO[P_NTYPES] = {
    {"EMPTY", "", 0, {K(0, 0, 0, 0, 0)}},
    {"STEPS", "THE NOTES YOU WRITE: AT THE STEP, OR IN TURN", 2,
     {K("MODE", 0, 1, 0, F_PMODE), K("BASE", 0, 127, 48, F_NOTE)}},
    {"RANDOM", "RANDOM NOTES; LOCK KEEPS THEM. BIAS: WHERE THEY TEND TO LAND, SPREAD: HOW FAR FROM IT (MARBLES)", 5,
     {K("LOW", 0, 127, 60, F_NOTE), K("HIGH", 0, 127, 72, F_NOTE), KR("LOCK", 0, 100, 75, F_PCT, ROLE_LOCK),
      K("BIAS", 0, 100, 50, F_PCT), KR("SPREAD", 0, 100, 100, F_PCT, ROLE_WILD)}},
    {"TURING", "A LOOP OF RANDOM NOTES SHIFTING ROUND: EACH NOTE THE LAST ONE'S BITS, MOVED ON. LOCK 100% REPEATS IT", 4,
     {K("LENGTH", 2, 16, 8, F_NUM), KR("LOCK", 0, 100, 90, F_PCT, ROLE_LOCK), K("LOW", 0, 127, 48, F_NOTE), K("HIGH", 0, 127, 72, F_NOTE)}},
    {"DRUNK", "EACH NOTE WANDERS A LITTLE UP OR DOWN FROM THE LAST, BETWEEN LOW AND HIGH", 4,
     {K("STEP", 1, 12, 2, F_NUM), KR("CHANCE", 0, 100, 80, F_PCT, ROLE_WILD), K("LOW", 0, 127, 48, F_NOTE), K("HIGH", 0, 127, 72, F_NOTE)}},
    {"FOLLOW", "THE NOTE ANOTHER TRACK PLAYS NOW (OR LAST PLAYED), MOVED BY INTERVAL", 2,
     {K("TRACK", 0, 7, 0, F_TRACKN), K("INTERVAL", -24, 24, -12, F_SIGNED)}},
    {"CANON", "ANOTHER TRACK'S NOTES, DELAY 16THS LATER, MOVED BY SEMITONES", 3,
     {K("TRACK", 0, 7, 0, F_TRACKN), K("DELAY", 1, 64, 8, F_NUM), K("SEMITONES", -24, 24, 0, F_SIGNED)}},
    {"REPLY", "THE NOTES ANOTHER TRACK PLAYED A WHILE BACK, MOVED BY SEMITONES", 3,
     {K("TRACK", 0, 7, 0, F_TRACKN), KL("BACK", 3, 2, BACK_NAME), K("SEMITONES", -24, 24, 0, F_SIGNED)}},
};
const mod_info_t FX_INFO[F_NTYPES] = {
    {"EMPTY", "", 0, {K(0, 0, 0, 0, 0)}},
    {"CHANCE", "EACH NOTE PLAYS WITH THIS CHANCE", 1, {KR("AMOUNT", 0, 100, 70, F_PCT, ROLE_DENSITY)}},
    {"SHIFT", "MOVES NOTES, ON EVERY NTH STEP", 2, {K("SEMITONES", -24, 24, 12, F_SIGNED), K("EVERY", 1, 16, 1, F_NUM)}},
    {"SCALE", "PULLS NOTES INTO A SCALE", 2, {K("ROOT", 0, 11, 0, F_ROOT), K("SCALE", 0, NSCALE - 1, 2, F_SCALE_N)}},
    {"MUTATE", "EVERY PASS A FEW STEPS CHANGE A LITTLE AND THE CHANGES STAY: THE LINE SLOWLY BECOMES ANOTHER (MOOG LABYRINTH). "
               "FREEZE KEEPS IT; HISTORY GOES BACK", 5,
     {KR("AMOUNT", 0, 100, 25, F_PCT, ROLE_WILD), K("PITCH", 1, 12, 2, F_NUM), K("RHYTHM", 0, 100, 20, F_PCT),
      K("FREEZE", 0, 1, 0, F_OFFON), KL("HISTORY", 8, 0, HISTORY_NAME)}},
    {"WEIGHTS", "HOW LIKELY EACH NOTE IS: A NOTE MOVES TO A LIKELIER ONE WITHIN REACH", 13,
     {K("REACH", 0, 6, 2, F_NUM), K("C", 0, 100, 100, F_PCT), K("C#", 0, 100, 0, F_PCT), K("D", 0, 100, 40, F_PCT),
      K("D#", 0, 100, 70, F_PCT), K("E", 0, 100, 0, F_PCT), K("F", 0, 100, 50, F_PCT), K("F#", 0, 100, 0, F_PCT),
      K("G", 0, 100, 90, F_PCT), K("G#", 0, 100, 40, F_PCT), K("A", 0, 100, 0, F_PCT), K("A#", 0, 100, 50, F_PCT), K("B", 0, 100, 0, F_PCT)}},
    {"RULES", "A NOTE PLAYS ONLY WHEN ITS RULE SAYS SO: A:B ON THE A-TH OF EVERY B PASSES, FIRST ON THE FIRST PASS, FILL "
              "WHILE SEL+ARP IS HELD, AFTER YES WHEN THE LAST RULE PLAYED. WHERE: WHICH STEPS IT JUDGES", 4,
     {KL("RULE", 7, 0, RULE_NAME), K("A", 1, 8, 1, F_NUM), K("B", 2, 8, 2, F_NUM), KL("WHERE", 6, 0, WHERE_NAME)}},
    {"CLIMB", "EACH PASS THE LINE MOVES ON BY INTERVAL, UP TO LIMIT SEMITONES: THEN BACK TO THE START (WRAP), DOWN AGAIN "
              "(FOLD) OR STAYING THERE (HOLD)", 4,
     {K("INTERVAL", -12, 12, 2, F_SIGNED), K("LIMIT", 1, 24, 12, F_NUM), KL("MODE", 2, 0, CLIMB_NAME), K("EVERY", 1, 16, 1, F_NUM)}},
    {"PATH", "THE ORDER THE STEPS PLAY IN: BACKWARD, THERE AND BACK (PINGPONG), ANY STEP (RANDOM), OR MOSTLY ON (WANDER)", 1,
     {KL("MODE", 4, 1, PATH_NAME)}},
    {"ROTATE", "THE STEPS PLAY BY STEPS LATER (OR EARLIER); WITH EVERY, IT MOVES ON BY THAT MUCH AGAIN AND AGAIN", 2,
     {K("BY", -16, 16, 1, F_SIGNED), KL("EVERY", 16, 0, EVERY_NAME)}},
    {"MIRROR", "INVERT: THE NOTES UPSIDE DOWN AROUND AXIS. BACKWARDS: THE NOTES IN THE OTHER ORDER, THE RHYTHM AS IT IS", 2,
     {KL("MODE", 2, 0, MIRROR_NAME), K("AXIS", 0, 127, 60, F_NOTE)}},
    {"RATCHET", "A NOTE PLAYS COUNT TIMES INSIDE ITS STEP, WITH THIS CHANCE", 3,
     {K("COUNT", 2, 8, 2, F_NUM), KR("CHANCE", 0, 100, 50, F_PCT, ROLE_WILD), KL("CURVE", 3, 0, CURVE_NAME)}},
    {"ECHO", "A NOTE COMES BACK, QUIETER EACH TIME; PITCH MOVES EACH ONE. ITS ECHOES RING ON THEIR OWN VOICES", 4,
     {KL("TIME", 5, 2, TIME_NAME), K("REPEATS", 1, 6, 3, F_NUM), K("FADE", 0, 100, 40, F_PCT), K("PITCH", -12, 12, 0, F_SIGNED)}},
    {"ARP", "THE STEP'S NOTES, OVER OCTAVES, ONE AFTER ANOTHER AT RATE (A CHORD FROM HARMONY BEFORE IT; ARP: HERE)", 3,
     {KL("MODE", 4, 0, ARP_NAME), KL("RATE", 3, 1, RATE_NAME), K("OCTAVES", 1, 4, 2, F_NUM)}},
    {"HUMAN", "A LITTLE LATE AND A LITTLE UNEVEN, NOTE BY NOTE, AS A PLAYER WOULD", 2,
     {KR("TIME", 0, 100, 30, F_PCT, ROLE_WILD), K("VELOCITY", 0, 100, 30, F_PCT)}},
    {"GRACE", "A QUICK NOTE JUST BEFORE THE NOTE: THE SAME ONE (FLAM, DRAG: TWO) OR ONE ABOVE OR BELOW", 2,
     {KL("KIND", 3, 0, GRACE_NAME), KR("CHANCE", 0, 100, 50, F_PCT, ROLE_WILD)}},
    {"STRUM", "A CHORD'S NOTES ONE AFTER ANOTHER, SPEED 48THS OF A STEP APART", 2,
     {K("SPEED", 1, 12, 3, F_NUM), KL("DIRECTION", 3, 0, STRUM_NAME)}},
    {"SHUFFLE", "THE STEPS TRADE PLACES: IN PAIRS, BY BEATS, BY HALVES, OR AT RANDOM (A NEW ORDER EVERY N PASSES)", 2,
     {KL("MODE", 3, 0, SHUFFLE_NAME), K("EVERY", 1, 16, 4, F_NUM)}},
    {"CONNECT", "FILLS RESTS WITH NOTES LEADING TO THE NEXT ONE: A LINE, OR A STEP BELOW OR ABOVE IT", 2,
     {KR("AMOUNT", 0, 100, 50, F_PCT, ROLE_DENSITY), KL("STYLE", 3, 0, CONNECT_NAME)}},
    {"DYNAMIC", "LOUDER AND SOFTER OVER THE PASS: RISING, FALLING, AN ARCH, A WAVE EACH BAR, OR THE BEATS", 2,
     {KL("SHAPE", 4, 2, SHAPE_NAME), K("DEPTH", 0, 100, 50, F_PCT)}},
    {"MERGE", "ANOTHER TRACK'S NOTES PLAY HERE TOO, WITH THIS TRACK'S SOUND", 3,
     {K("TRACK", 0, 7, 0, F_TRACKN), K("SEMITONES", -24, 24, 0, F_SIGNED), KR("CHANCE", 0, 100, 100, F_PCT, ROLE_DENSITY)}},
    {"TIDES", "LOUDER WHEN ANOTHER TRACK HAS BEEN BUSY (OVER THE LAST 16THS), SOFTER WHEN IT HAS BEEN QUIET", 3,
     {K("TRACK", 0, 7, 0, F_TRACKN), K("OVER", 4, 64, 16, F_NUM), K("DEPTH", 0, 100, 60, F_PCT)}},
    {"GHOSTS", "QUIET NOTES IN THE RESTS: THE LAST NOTE AGAIN, SOFT AND SHORT", 3,
     {KR("CHANCE", 0, 100, 30, F_PCT, ROLE_DENSITY), K("VELOCITY", 5, 80, 30, F_NUM), K("OCTAVE", -2, 2, 0, F_SIGNED)}},
    {"KEYED", "FOLLOWS ANOTHER TRACK'S KEY: WRITTEN AROUND ROOT, MOVED TO WHERE ITS LAST NOTE IS", 2,
     {K("TRACK", 0, 7, 0, F_TRACKN), K("ROOT", 0, 11, 0, F_ROOT)}},
    {"PHASE", "THE TIMING DRIFTS SLOWLY LATER AND BACK, OVER DRIFT PASSES (STEVE REICH)", 2,
     {K("DRIFT", 1, 64, 8, F_NUM), K("DEPTH", 0, 24, 12, F_STEP48)}},
};

uint32_t quantize(uint32_t p, uint32_t root, uint32_t scale)
{
    uint32_t mask = SCALE_MASK[scale < NSCALE ? scale : 0], d = (p + 12u - root % 12u) % 12u;
    int32_t off;
    for (off = 0; off < 7; off++) {                     /* the nearest degree, down first */
        if (mask & (1u << ((d + 12u - (uint32_t)off) % 12u))) return p >= (uint32_t)off ? p - (uint32_t)off : p;
        if (mask & (1u << ((d + (uint32_t)off) % 12u))) return p + (uint32_t)off <= 127u ? p + (uint32_t)off : p;
    }
    return p;
}

#define KN(c, s, kind, i) knob_of(c, s, kind, i)
static uint32_t span_lo(int32_t lo, int32_t hi) { return (uint32_t)(lo < hi ? lo : hi); }
static uint32_t span_hi(int32_t lo, int32_t hi) { return (uint32_t)(lo < hi ? hi : lo); }

/* ---- what plays only while playing: per track ---- */
#define NHIST 8u
static uint8_t mut_hist[NTRACK][NHIST][MAXSTEP];         /* MUTATE: its pitch offsets, pass by pass (the newest at head) */
static uint8_t mut_hbits[NTRACK][NHIST][MAXSTEP / 8u];
static uint8_t mut_head[NTRACK], mut_n[NTRACK], mut_back[NTRACK];

static uint8_t rule_yes[NTRACK];                        /* RULES: what the last rule said (AFTER YES / NO) */

void mods_reset(void)
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++) { mut_n[t] = 0; mut_back[t] = 0; rule_yes[t] = 0; }
}

/* ---- other tracks ---- */
int mod_hears(uint32_t kind, uint32_t type)
{
    if (kind == KIND_RH) return type == R_FOLLOW || type == R_CANON || type == R_REPLY;
    if (kind == KIND_PI) return type == P_FOLLOW || type == P_CANON || type == P_REPLY;
    return type == F_MERGE || type == F_TIDES || type == F_KEYED;
}

static int is_hit(const disp_t *d) { return d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED; }

static uint32_t heard_at(const ctx_t *c, uint32_t x, uint32_t back)   /* what track x played back 16ths ago */
{
    x %= NTRACK;
    if (c->preview) {                                   /* not playing: its last pass, as the screens show it */
        uint32_t lx = track_len(x);
        const disp_t *d = &disp[x][(c->st + lx * (back / lx + 1u) - back) % lx];
        return is_hit(d) ? d->played : REST;
    }
    if (back >= NHEARD) back = NHEARD - 1u;
    return heard[x][(eng_tick + NHEARD - back) % NHEARD];
}

static uint32_t heard_note(const ctx_t *c, uint32_t x, uint32_t back, int32_t by)   /* a note, never a rest */
{
    uint32_t p = heard_at(c, x, back);
    if (p > 127u) p = last_pitch[x % NTRACK];
    return clamp_note((int32_t)p + by);
}

/* ---- rhythm ---- */
static uint32_t turing_len(const ctx_t *c, const slot_t *s, uint32_t kind) { uint32_t n = (uint32_t)KN(c, s, kind, 0); return n < 2u ? 2u : n > 16u ? 16u : n; }
static uint32_t turing_val(uint32_t reg, uint32_t len)  /* the register as 0..255 */
{
    reg &= (1u << len) - 1u;
    return len >= 8u ? reg >> (len - 8u) & 255u : reg << (8u - len) & 255u;
}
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
    return ((step + rot) % len) * pulses % len < pulses;
}

rh_out_t rh_run(ctx_t *c, slot_t *s)
{
    rh_out_t o = {0, 100u, 6u};
    const track_t *tr = c->tr;
    uint32_t st = c->st;
    switch (s->type) {
    case R_STEPS:
        o.hit = (uint8_t)((tr->note[st] <= 127u) ^ bit(s, st));
        o.vel = tr->vel[st] ? tr->vel[st] : 100u;
        o.gate = tr->gate[st] < 1u ? 1u : tr->gate[st] > 16u ? 16u : tr->gate[st];
        break;
    case R_EUCLID: {
        uint32_t cyc = (uint32_t)KN(c, s, KIND_RH, 1);
        o.hit = (uint8_t)(euclid(st % cyc, cyc, (uint32_t)KN(c, s, KIND_RH, 0), (uint32_t)KN(c, s, KIND_RH, 2)) ^ bit(s, st));
        o.vel = (uint8_t)KN(c, s, KIND_RH, 3);
        break;
    }
    case R_RANDOM:                                      /* its bits are its dice: LOCK keeps them, pass after pass */
        if (!c->preview && !chance((uint32_t)KN(c, s, KIND_RH, 1))) {
            int want = chance((uint32_t)KN(c, s, KIND_RH, 0));
            if (want != bit(s, st)) flip(s, st);
        }
        o.hit = (uint8_t)bit(s, st);
        break;
    case R_TURING: {                                    /* its register: notes[0..1] */
        uint32_t len = turing_len(c, s, KIND_RH), reg = (uint32_t)s->notes[0] | (uint32_t)s->notes[1] << 8, v;
        if (c->preview) v = turing_val(turing_rot(reg, len, st), len);
        else {
            reg = turing_step(reg, len, (uint32_t)KN(c, s, KIND_RH, 1));
            s->notes[0] = (uint8_t)reg; s->notes[1] = (uint8_t)(reg >> 8);
            v = turing_val(reg, len);
        }
        o.hit = (uint8_t)((v * 100u < (uint32_t)KN(c, s, KIND_RH, 2) * 256u) ^ (uint32_t)bit(s, st));
        o.vel = (uint8_t)(70u + (v & 63u) / 2u);
        break;
    }
    case R_FOLLOW: {
        uint32_t x = (uint32_t)KN(c, s, KIND_RH, 0);
        o.hit = (uint8_t)((heard_at(c, x, 0) <= 127u) ^ (KN(c, s, KIND_RH, 1) != 0));
        o.vel = c->preview ? 100u : heard_vel[x % NTRACK];
        break;
    }
    case R_CANON: o.hit = (uint8_t)(heard_at(c, (uint32_t)KN(c, s, KIND_RH, 0), (uint32_t)KN(c, s, KIND_RH, 1)) <= 127u); break;
    case R_REPLY: {
        uint32_t x = (uint32_t)KN(c, s, KIND_RH, 0);
        o.hit = (uint8_t)(heard_at(c, x, BACK_16[(uint32_t)KN(c, s, KIND_RH, 1) % 4u]) <= 127u && heard_at(c, x, 0) > 127u);
        break;
    }
    default: break;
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
    default: return 60u;                                /* (FOLLOW, CANON, REPLY: middle C) */
    }
}

uint32_t pi_run(ctx_t *c, slot_t *s)
{
    const track_t *tr = c->tr;
    uint32_t st = c->st, len = c->len;
    switch (s->type) {
    case P_STEPS: {
        uint32_t i;
        if (s->notes[st] <= 127u) return s->notes[st];  /* a FLIP rewrote it */
        if (KN(c, s, KIND_PI, 0) == 1) {                /* LIST: the written notes in turn */
            uint8_t list[MAXSTEP];
            uint32_t n = note_list(tr, list);
            return n ? list[c->h % n] : pi_base(s);
        }
        for (i = 0; i < len; i++) {                     /* STEP: the note at the step, or the last one before it */
            uint32_t j = (st + len - i) % len;
            if (tr->note[j] <= 127u) return tr->note[j];
        }
        return pi_base(s);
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
        if (c->preview) v = turing_val(turing_rot(reg, len2, c->h), len2);
        else {
            reg = turing_step(reg, len2, (uint32_t)KN(c, s, KIND_PI, 1));
            s->bits[0] = (uint8_t)reg; s->bits[1] = (uint8_t)(reg >> 8);
            v = turing_val(reg, len2);
        }
        return lo + v * (hi - lo + 1u) / 256u;
    }
    case P_DRUNK: {                                     /* where it stands: bits[0] */
        uint32_t lo = span_lo(KN(c, s, KIND_PI, 2), KN(c, s, KIND_PI, 3)), hi = span_hi(KN(c, s, KIND_PI, 2), KN(c, s, KIND_PI, 3));
        int32_t p = s->bits[0];
        if (p < (int32_t)lo || p > (int32_t)hi) p = (int32_t)(lo + hi) / 2;
        if (!c->preview && chance((uint32_t)KN(c, s, KIND_PI, 1))) {
            int32_t by = 1 + (int32_t)(rnd() % (uint32_t)KN(c, s, KIND_PI, 0));
            p += rnd() & 1u ? by : -by;
            if (p > (int32_t)hi) p = 2 * (int32_t)hi - p;   /* off an edge: back the other way */
            if (p < (int32_t)lo) p = 2 * (int32_t)lo - p;
            if (p < (int32_t)lo || p > (int32_t)hi) p = (int32_t)(lo + hi) / 2;
            s->bits[0] = (uint8_t)p;
        }
        return (uint32_t)p;
    }
    case P_FOLLOW: return heard_note(c, (uint32_t)KN(c, s, KIND_PI, 0), 0, KN(c, s, KIND_PI, 1));
    case P_CANON: return heard_note(c, (uint32_t)KN(c, s, KIND_PI, 0), (uint32_t)KN(c, s, KIND_PI, 1), KN(c, s, KIND_PI, 2));
    case P_REPLY: return heard_note(c, (uint32_t)KN(c, s, KIND_PI, 0), BACK_16[(uint32_t)KN(c, s, KIND_PI, 1) % 4u], KN(c, s, KIND_PI, 2));
    default: return REST;
    }
}

/* ---- FX ---- */
int fx_on_rests(uint32_t type) { return type == F_MUTATE || type == F_CONNECT || type == F_MERGE || type == F_GHOSTS; }
int fx_is_order(uint32_t type) { return type == F_PATH || type == F_ROTATE || type == F_SHUFFLE; }

static uint32_t reg16(const slot_t *s) { return (uint32_t)s->bits[0] | (uint32_t)s->bits[1] << 8; }
static void put16(slot_t *s, uint32_t v) { s->bits[0] = (uint8_t)v; s->bits[1] = (uint8_t)(v >> 8); }

uint32_t fx_order(ctx_t *c, slot_t *s, uint32_t st)
{
    uint32_t len = c->len;
    st %= len;
    switch (s->type) {
    case F_PATH:
        switch (KN(c, s, KIND_FX, 0)) {
        case 1: return len - 1u - st;
        case 2: return c->pass & 1u ? len - 1u - st : st;
        case 3: return c->preview ? st : rnd() % len;
        case 4: {                                       /* WANDER: mostly on, sometimes back or still */
            uint32_t p = reg16(s) % len, r;
            if (c->preview) return st;
            r = rnd() % 100u;
            p = r < 60u ? (p + 1u) % len : r < 80u ? (p + len - 1u) % len : p;
            put16(s, p);
            return p;
        }
        default: return st;
        }
    case F_ROTATE: {
        int32_t by = KN(c, s, KIND_FX, 0), every = KN(c, s, KIND_FX, 1), sh;
        sh = every ? by * (int32_t)(c->pass / (uint32_t)every) : by;
        sh %= (int32_t)len;
        return (uint32_t)(((int32_t)st - sh + 2 * (int32_t)len) % (int32_t)len);
    }
    case F_SHUFFLE:
        switch (KN(c, s, KIND_FX, 0)) {
        case 0: return (st ^ 1u) < len ? st ^ 1u : st;
        case 1: { uint32_t q = ((st >> 2) ^ 1u) << 2 | (st & 3u); return q < len ? q : st; }
        case 2: return (st + len / 2u) % len;
        default: return s->notes[st] < len ? s->notes[st] : st;   /* its order, made each EVERY passes */
        }
    default: return st;
    }
}

uint32_t fx_pstep(ctx_t *c, slot_t *s, uint32_t pst)
{
    if (s->type == F_MIRROR && KN(c, s, KIND_FX, 0) >= 1) return c->len - 1u - pst % c->len;
    return pst;
}

static int first_mutate(const track_t *tr, const slot_t *s)   /* the track's first MUTATE keeps a history */
{
    uint32_t k;
    for (k = 0; k < NFX; k++) if (tr->fx[k].type == F_MUTATE) return &tr->fx[k] == s;
    return 0;
}

static void mutate_pass(ctx_t *c, slot_t *s)            /* a pass begins: keep this one, change a few steps */
{
    uint32_t t = c->t, i, back = (uint32_t)slot_get(s, KIND_FX, 4), hist = first_mutate(c->tr, s);
    if (hist && back == 0u && mut_back[t]) {            /* back to NOW from a pass ago: that one is now, the rest gone */
        uint32_t h = (mut_head[t] + NHIST - mut_back[t]) % NHIST;
        for (i = 0; i < MAXSTEP; i++) s->notes[i] = mut_hist[t][h][i];
        for (i = 0; i < MAXSTEP / 8u; i++) s->bits[i] = mut_hbits[t][h][i];
        mut_n[t] = (uint8_t)(mut_n[t] > mut_back[t] ? (uint32_t)mut_n[t] - mut_back[t] : 0u);
        mut_head[t] = (uint8_t)h;
    }
    if (hist) mut_back[t] = (uint8_t)(back < mut_n[t] ? back : mut_n[t]);
    if (back || slot_get(s, KIND_FX, 3)) return;        /* looking back, or frozen: nothing changes */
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

void slot_pass(ctx_t *c, uint32_t kind, slot_t *s)
{
    if (kind == KIND_FX && s->type == F_MUTATE) mutate_pass(c, s);
    if (kind == KIND_FX && s->type == F_SHUFFLE && c->pass % (uint32_t)KN(c, s, KIND_FX, 1) == 0u) {
        uint32_t i, len = c->len;                       /* RANDOM: a new order */
        for (i = 0; i < len; i++) s->notes[i] = (uint8_t)i;
        for (i = len - 1u; i > 0u; i--) { uint32_t j = rnd() % (i + 1u); uint8_t x = s->notes[i]; s->notes[i] = s->notes[j]; s->notes[j] = x; }
    }
}

/* RULES: is this step one the rule judges, and what does it say */
static int rule_says(ctx_t *c, slot_t *s)
{
    uint32_t st = c->st, len = c->len, a = (uint32_t)KN(c, s, KIND_FX, 1), b = (uint32_t)KN(c, s, KIND_FX, 2), rule = (uint32_t)KN(c, s, KIND_FX, 0);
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
    if (!in) return 1;
    if (a > b) a = b;
    switch (rule) {
    case 0: yes = c->pass % b == a - 1u; break;
    case 1: yes = c->pass % b != a - 1u; break;
    case 2: yes = c->pass == 0u; break;
    case 3: yes = c->pass != 0u; break;
    case 4: yes = !c->preview && fill_on; break;
    case 5: yes = c->preview || !fill_on; break;
    case 6: return rule_yes[c->t % NTRACK];
    default: return !rule_yes[c->t % NTRACK];
    }
    if (!c->preview) rule_yes[c->t % NTRACK] = (uint8_t)yes;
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
        const disp_t *d = &disp[c->t % NTRACK][(c->st + i) % c->len];
        if (d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED) { *gap = i; return d->played; }
    }
    *gap = 1;
    return c->last;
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
    case F_CHANCE:
        if (n->n && !c->preview && !chance((uint32_t)KN(c, s, KIND_FX, 0))) n->n = 0;
        break;
    case F_SHIFT: {
        int32_t every = KN(c, s, KIND_FX, 1);
        if (every > 1 && c->st % (uint32_t)every) break;
        transpose(n, KN(c, s, KIND_FX, 0));
        break;
    }
    case F_SCALE:
        for (i = 0; i < n->n; i++) n->nt[i].pitch = (uint8_t)quantize(n->nt[i].pitch, (uint32_t)KN(c, s, KIND_FX, 0), (uint32_t)KN(c, s, KIND_FX, 1));
        break;
    case F_MUTATE: {                                    /* this pass's changes (or a pass ago's) */
        uint32_t st = c->st, back = first_mutate(c->tr, s) ? mut_back[c->t] : 0u;
        uint8_t off, fl;
        if (back) {
            uint32_t h = (mut_head[c->t] + NHIST - back) % NHIST;
            off = mut_hist[c->t][h][st];
            fl = (uint8_t)(mut_hbits[c->t][h][st >> 3] >> (st & 7u) & 1u);
        } else { off = s->notes[st]; fl = (uint8_t)bit(s, st); }
        if (fl) {
            if (n->n) n->n = 0;                         /* a note became a rest */
            else {                                      /* a rest became a note: the track's last, moved */
                note_t nt = {0, 90u, 24u, 0, 0, 0, 0};
                nt.pitch = (uint8_t)clamp_note((int32_t)c->last + (off > 127u ? 0 : (int32_t)off - 64));
                n->nt[0] = nt; n->n = 1;
            }
        } else if (off <= 127u) transpose(n, (int32_t)off - 64);
        break;
    }
    case F_RULES:
        if (n->n && !rule_says(c, s)) n->n = 0;
        break;
    case F_CLIMB: {
        int32_t iv = KN(c, s, KIND_FX, 0), lim = KN(c, s, KIND_FX, 1), steps, at, k2 = (int32_t)(c->pass / (uint32_t)KN(c, s, KIND_FX, 3));
        if (!iv) break;
        steps = lim / (iv < 0 ? -iv : iv);
        if (steps < 1) steps = 1;
        switch (KN(c, s, KIND_FX, 2)) {
        case 1: at = k2 % (2 * steps); if (at > steps) at = 2 * steps - at; break;
        case 2: at = k2 < steps ? k2 : steps; break;
        default: at = k2 % (steps + 1); break;
        }
        transpose(n, at * iv);
        break;
    }
    case F_MIRROR:
        if (KN(c, s, KIND_FX, 0) != 1)                  /* INVERT, BOTH: upside down around AXIS */
            for (i = 0; i < n->n; i++) n->nt[i].pitch = (uint8_t)clamp_note(2 * KN(c, s, KIND_FX, 1) - (int32_t)n->nt[i].pitch);
        break;
    case F_RATCHET: {
        uint32_t cnt = (uint32_t)KN(c, s, KIND_FX, 0), curve = (uint32_t)KN(c, s, KIND_FX, 2), m = n->n, j, out = 0;
        notes_t r;
        if (!m || m * cnt > MAXN) break;
        if (c->preview ? KN(c, s, KIND_FX, 1) < 50 : !chance((uint32_t)KN(c, s, KIND_FX, 1))) break;
        for (i = 0; i < m; i++)
            for (j = 0; j < cnt; j++) {
                note_t nt = n->nt[i];
                float f = (float)j / (float)cnt;
                uint32_t sp = TICKS / cnt;
                if (curve == 1u) f = 1.0f - (1.0f - f) * (1.0f - f);   /* FASTER: the gaps shrink */
                else if (curve == 2u) f = f * f;                       /* SLOWER: they grow */
                nt.at = (uint16_t)(nt.at + (uint32_t)(f * (float)TICKS));
                nt.gate = (uint8_t)(nt.gate < sp * 3u / 4u ? nt.gate : sp * 3u / 4u < 2u ? 2u : sp * 3u / 4u);
                if (curve == 3u) nt.vel = (uint8_t)(1u + (uint32_t)nt.vel * (cnt - j) / cnt);
                if (j) nt.flags &= (uint8_t)~N_SLIDE;
                r.nt[out++] = nt;
            }
        r.n = out;
        *n = r;
        break;
    }
    case F_ECHO: {
        uint32_t m = n->n, rep = (uint32_t)KN(c, s, KIND_FX, 1), dt = TIME_TICKS[(uint32_t)KN(c, s, KIND_FX, 0) % 6u], j;
        int32_t fade = KN(c, s, KIND_FX, 2), pitch = KN(c, s, KIND_FX, 3);
        for (i = 0; i < m; i++)
            for (j = 1; j <= rep && n->n < MAXN; j++) {
                note_t nt = n->nt[i];
                int32_t v = (int32_t)nt.vel, f;
                for (f = 0; f < (int32_t)j; f++) v = v * (100 - fade) / 100;
                if (v < 1) break;
                nt.at = (uint16_t)(nt.at + j * dt);
                nt.vel = (uint8_t)v;
                nt.pitch = (uint8_t)clamp_note((int32_t)nt.pitch + pitch * (int32_t)j);
                nt.flags = (uint8_t)((nt.flags & ~(N_SLIDE | N_ACCENT)) | N_POLY);
                n->nt[n->n++] = nt;
            }
        break;
    }
    case F_ARP: {
        uint8_t pool[16];
        uint32_t np = 0, oct = (uint32_t)KN(c, s, KIND_FX, 2), rate = (uint32_t)KN(c, s, KIND_FX, 1) + 1u, mode = (uint32_t)KN(c, s, KIND_FX, 0);
        uint32_t j, o2, idx, len2;
        note_t base;
        if (!n->n) break;
        base = n->nt[0];
        if (mode != 4u) sort_notes(n, 0);
        for (o2 = 0; o2 < oct; o2++)
            for (i = 0; i < n->n && np < 16u; i++) {
                uint32_t q = n->nt[i].pitch + 12u * o2;
                if (q <= 127u) pool[np++] = (uint8_t)q;
            }
        if (!np) break;
        len2 = mode == 2u && np > 1u ? 2u * np - 2u : np;
        idx = c->preview ? c->h * rate : reg16(s);
        n->n = 0;
        for (j = 0; j < rate; j++, idx++) {
            note_t nt = base;
            uint32_t k2 = idx % len2;
            switch (mode) {
            case 1: k2 = np - 1u - k2; break;
            case 2: if (k2 >= np) k2 = 2u * np - 2u - k2; break;
            case 3: k2 = c->preview ? k2 : rnd() % np; break;
            default: break;
            }
            nt.pitch = pool[k2 % np];
            nt.at = (uint16_t)(base.at + j * TICKS / rate);
            nt.gate = (uint8_t)(TICKS / rate * 3u / 4u);
            if (j) nt.flags &= (uint8_t)~N_SLIDE;
            n->nt[n->n++] = nt;
        }
        if (!c->preview) put16(s, idx);
        break;
    }
    case F_HUMAN:
        if (c->preview) break;
        for (i = 0; i < n->n; i++) {
            uint32_t late = (uint32_t)KN(c, s, KIND_FX, 0) * 12u / 100u, vv = (uint32_t)KN(c, s, KIND_FX, 1) * 40u / 100u;
            int32_t v = (int32_t)n->nt[i].vel + (int32_t)(rnd() % (2u * vv + 1u)) - (int32_t)vv;
            n->nt[i].at = (uint16_t)(n->nt[i].at + rnd() % (late + 1u));
            n->nt[i].vel = (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
        }
        break;
    case F_GRACE: {
        uint32_t kind = (uint32_t)KN(c, s, KIND_FX, 0), g = kind == 1u ? 2u : 1u, j;
        note_t main;
        if (!n->n || n->n + g > MAXN) break;
        if (c->preview ? KN(c, s, KIND_FX, 1) < 50 : !chance((uint32_t)KN(c, s, KIND_FX, 1))) break;
        main = n->nt[0];
        for (i = n->n; i-- > 1u;) n->nt[i + g] = n->nt[i];
        for (j = 0; j < g; j++) {
            note_t gr = main;
            gr.pitch = (uint8_t)clamp_note((int32_t)main.pitch + (kind == 2u ? 2 : kind == 3u ? -1 : 0));
            gr.vel = (uint8_t)(main.vel * 3u / 5u + 1u);
            gr.gate = 2u;
            gr.at = (uint16_t)(main.at + j * 2u);
            gr.flags = 0;
            n->nt[j] = gr;
        }
        main.at = (uint16_t)(main.at + 2u * g + 1u);
        main.flags &= (uint8_t)~N_SLIDE;
        n->nt[g] = main;
        n->n += g;
        break;
    }
    case F_STRUM: {
        uint32_t dir = (uint32_t)KN(c, s, KIND_FX, 1), sp = (uint32_t)KN(c, s, KIND_FX, 0);
        if (n->n < 2u) break;
        if (dir == 3u && !c->preview)
            for (i = n->n - 1u; i > 0u; i--) { uint32_t j = rnd() % (i + 1u); note_t x = n->nt[i]; n->nt[i] = n->nt[j]; n->nt[j] = x; }
        else sort_notes(n, dir == 1u || (dir == 2u && c->h % 2u));
        for (i = 1; i < n->n; i++) n->nt[i].at = (uint16_t)(n->nt[0].at + i * sp);
        break;
    }
    case F_CONNECT: {                                   /* on a rest: a note leading to the next */
        uint32_t gap, nx;
        int32_t to, from = (int32_t)c->last, p;
        note_t nt = {0, 70u, 24u, 0, 0, 0, 0};
        if (n->n) break;
        if (c->preview ? KN(c, s, KIND_FX, 0) < 50 : !chance((uint32_t)KN(c, s, KIND_FX, 0))) break;
        nx = next_note(c, &gap);
        to = (int32_t)nx;
        switch (KN(c, s, KIND_FX, 1)) {
        case 1: p = to - 1; break;
        case 2: p = to + 2; break;
        case 3: p = from; nt.vel = 55u; break;
        default: p = from + (to - from) / (int32_t)(gap + 1u); if (p == from && to != from) p += to > from ? 1 : -1; break;
        }
        nt.pitch = (uint8_t)clamp_note(p);
        n->nt[0] = nt; n->n = 1;
        break;
    }
    case F_DYNAMIC: {
        uint32_t st = c->st, len = c->len, depth = (uint32_t)KN(c, s, KIND_FX, 1), g;   /* g: 0..100, where it is loud */
        switch (KN(c, s, KIND_FX, 0)) {
        case 0: g = len > 1u ? st * 100u / (len - 1u) : 100u; break;
        case 1: g = len > 1u ? 100u - st * 100u / (len - 1u) : 100u; break;
        case 2: { int32_t x = len > 1u ? (int32_t)(st * 200u / (len - 1u)) - 100 : 0; g = (uint32_t)(100 - (x < 0 ? -x : x)); break; }
        case 3: { uint32_t b = st % 16u; g = b < 8u ? b * 100u / 8u : (16u - b) * 100u / 8u; break; }
        default: g = st % 4u == 0u ? 100u : st % 2u == 0u ? 60u : 25u; break;
        }
        for (i = 0; i < n->n; i++) {
            uint32_t v = n->nt[i].vel * (100u - depth * (100u - g) / 100u) / 100u;
            n->nt[i].vel = (uint8_t)(v < 1u ? 1u : v);
        }
        break;
    }
    case F_MERGE: {
        uint32_t x = (uint32_t)KN(c, s, KIND_FX, 0), p = heard_at(c, x, 0);
        note_t nt = {0, 100u, 24u, 0, 0, 0, 0};
        if (x % NTRACK == c->t || p > 127u || n->n >= MAXN) break;
        if (c->preview ? KN(c, s, KIND_FX, 2) < 50 : !chance((uint32_t)KN(c, s, KIND_FX, 2))) break;
        nt.pitch = (uint8_t)clamp_note((int32_t)p + KN(c, s, KIND_FX, 1));
        nt.vel = c->preview ? 100u : heard_vel[x % NTRACK];
        if (n->n) nt.flags = N_POLY;                    /* with this track's own: a voice of its own */
        n->nt[n->n++] = nt;
        break;
    }
    case F_TIDES: {
        uint32_t x = (uint32_t)KN(c, s, KIND_FX, 0), over = (uint32_t)KN(c, s, KIND_FX, 1), depth = (uint32_t)KN(c, s, KIND_FX, 2), j, busy = 0;
        for (j = 1; j <= over; j++) busy += heard_at(c, x, j) <= 127u;
        busy = busy * 100u / over;
        for (i = 0; i < n->n; i++) {
            uint32_t v = n->nt[i].vel * (100u - depth * (100u - (busy * 2u > 100u ? 100u : busy * 2u)) / 100u) / 100u;
            n->nt[i].vel = (uint8_t)(v < 1u ? 1u : v);
        }
        break;
    }
    case F_GHOSTS: {
        note_t nt = {0, 30u, 6u, 0, 0, 0, 0};
        if (n->n || c->preview || !chance((uint32_t)KN(c, s, KIND_FX, 0))) break;
        nt.pitch = (uint8_t)clamp_note((int32_t)c->last + 12 * KN(c, s, KIND_FX, 2));
        nt.vel = (uint8_t)KN(c, s, KIND_FX, 1);
        n->nt[0] = nt; n->n = 1;
        break;
    }
    case F_KEYED: {
        int32_t sh = ((int32_t)last_pitch[(uint32_t)KN(c, s, KIND_FX, 0) % NTRACK] - KN(c, s, KIND_FX, 1) + 120) % 12;
        if (sh > 6) sh -= 12;
        transpose(n, sh);
        break;
    }
    case F_PHASE: {
        uint32_t cyc = (uint32_t)KN(c, s, KIND_FX, 0) * c->len, at = (c->pass * c->len + c->st) % cyc, half = cyc / 2u, tri;
        tri = half ? (at < half ? at * 100u / half : (cyc - at) * 100u / half) : 0u;
        for (i = 0; i < n->n; i++) n->nt[i].at = (uint16_t)(n->nt[i].at + (uint32_t)KN(c, s, KIND_FX, 1) * tri / 100u);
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
    default: break;
    }
}

/* ---- what a module starts with (main loop) ---- */
void slot_init(slot_t *s, uint32_t kind, uint32_t type)
{
    uint32_t i;
    if (kind == KIND_RH && type == R_RANDOM)            /* a first roll of the dice */
        for (i = 0; i < MAXSTEP; i++) if (urnd() % 100u < 25u) s->bits[i >> 3] |= (uint8_t)(1u << (i & 7u));
    if (kind == KIND_PI && type == P_RANDOM)
        for (i = 0; i < MAXSTEP; i++) s->notes[i] = (uint8_t)(60u + urnd() % 13u);
    if (kind == KIND_RH && type == R_TURING) { uint32_t r = urnd(); s->notes[0] = (uint8_t)r; s->notes[1] = (uint8_t)(r >> 8); }
    if (kind == KIND_PI && type == P_TURING) { uint32_t r = urnd(); s->bits[0] = (uint8_t)r; s->bits[1] = (uint8_t)(r >> 8); }
    if (kind == KIND_PI && type == P_DRUNK) s->bits[0] = 60u;
    if (kind == KIND_FX && type == F_MUTATE) for (i = 0; i < MAXSTEP; i++) s->notes[i] = 64u;   /* no change yet */
    if (kind == KIND_FX && type == F_SHUFFLE) for (i = 0; i < MAXSTEP; i++) s->notes[i] = (uint8_t)i;
}
