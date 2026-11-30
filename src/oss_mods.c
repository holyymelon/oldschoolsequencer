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

void mods_reset(void)
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++) { mut_n[t] = 0; mut_back[t] = 0; }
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
    default: return 60u;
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
    default: return REST;
    }
}

/* ---- FX ---- */
int fx_on_rests(uint32_t type) { return type == F_MUTATE; }
int fx_is_order(uint32_t type) { (void)type; return 0; }
uint32_t fx_order(ctx_t *c, slot_t *s, uint32_t st) { (void)c; (void)s; return st; }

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
                note_t nt = {0, 90u, 24u, 0, 0, 0, 0, 0};
                nt.pitch = (uint8_t)clamp_note((int32_t)c->last + (off > 127u ? 0 : (int32_t)off - 64));
                n->nt[0] = nt; n->n = 1;
            }
        } else if (off <= 127u) transpose(n, (int32_t)off - 64);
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
}
