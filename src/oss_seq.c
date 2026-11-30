/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's sequencer, design 2: tracks.
 *
 * A track is a RHYTHM stack (when notes play), a PITCH stack (which notes) and up to four FX. A stack has three slots
 * (FX four) that keep their places (an empty one is skipped); a module is linked to the filled slot before it: rhythms by OR, AND, XOR, NOT or FLIP (the second's hits flip the first's
 * steps, for good), pitches by ADD, ALTERNATE, PICK or FLIP (the second rewrites the first's notes over time); a link
 * can run both ways. Each FX acts by its WHEN: always, sometimes, every Nth pass, on fills, or taking turns.
 *
 * Every step's note remembers what happened to it (as written, changed, dropped, added, and by which module), for
 * the screens. The clock counts samples in render() (or follows USB MIDI clock, 6 pulses a step). The tracks are
 * edited by the main loop while the audio interrupt plays them: every module reads its knobs as untrusted bytes
 * (clamped), so a half-done edit plays, at worst, one step oddly. */
#include "oss.h"

/* ---- the modules ---- */
#define NSCALE 10u
static const uint16_t SCALE_MASK[NSCALE] = {        /* bit d: degree d (semitones above the root) is in */
    0x0FFF, 0x0AB5, 0x05AD, 0x06AD, 0x05AB, 0x0AD5, 0x06B5, 0x0295, 0x04A9, 0x04E9,
};
static const char *const SCALE_NAME[NSCALE] = {
    "CHROMATIC", "MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "MAJOR PENTATONIC", "MINOR PENTATONIC", "BLUES",
};
static const char *const ROOT_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

const mod_info_t RH_INFO[R_NTYPES] = {
    {"EMPTY", "", 0, {{0, 0, 0, 0, 0}}},
    {"STEPS", "THE STEPS YOU WRITE (ARP: THE NOTES)", 0, {{0, 0, 0, 0, 0}}},
    {"EUCLID", "PULSES SPREAD EVENLY OVER ITS STEPS", 4,
     {{"PULSES", 0, 32, 5, F_NUM}, {"STEPS", 1, 32, 16, F_NUM}, {"ROTATE", 0, 31, 0, F_NUM}, {"VELOCITY", 1, 127, 100, F_NUM}}},
    {"RANDOM", "RANDOM HITS; LOCK KEEPS THEM", 2,
     {{"DENSITY", 0, 100, 25, F_PCT}, {"LOCK", 0, 100, 75, F_PCT}}},
};
const mod_info_t PI_INFO[P_NTYPES] = {
    {"EMPTY", "", 0, {{0, 0, 0, 0, 0}}},
    {"STEPS", "THE NOTES YOU WRITE: AT THE STEP, OR IN TURN", 2,
     {{"MODE", 0, 1, 0, F_PMODE}, {"BASE", 0, 127, 48, F_NOTE}}},
    {"RANDOM", "RANDOM NOTES; LOCK KEEPS THEM", 3,
     {{"LOW", 0, 127, 60, F_NOTE}, {"HIGH", 0, 127, 72, F_NOTE}, {"LOCK", 0, 100, 75, F_PCT}}},
};
const mod_info_t FX_INFO[F_NTYPES] = {
    {"EMPTY", "", 0, {{0, 0, 0, 0, 0}}},
    {"CHANCE", "EACH NOTE PLAYS WITH THIS CHANCE", 1, {{"AMOUNT", 0, 100, 70, F_PCT}}},
    {"SHIFT", "MOVES NOTES, ON EVERY NTH STEP", 2, {{"SEMI", -24, 24, 12, F_SIGNED}, {"EVERY", 1, 16, 1, F_NUM}}},
    {"SCALE", "PULLS NOTES INTO A SCALE", 2, {{"ROOT", 0, 11, 0, F_ROOT}, {"SCALE", 0, NSCALE - 1, 2, F_SCALE_N}}},
};
const char *const RLINK_NAME[L_RN] = {"OR", "AND", "XOR", "NOT", "FLIP"};
const char *const PLINK_NAME[L_PN] = {"ADD", "ALT", "PICK", "FLIP"};
const char *const WHEN_NAME[W_N] = {"ON", "SOMETIMES", "EVERY", "FILL", "ALTERNATE"};

track_t tracks[NTRACK];
disp_t disp[NTRACK][MAXSTEP];
volatile uint8_t pos[NTRACK];
volatile uint8_t running, fill_on;
struct oss_set set = {120, 0, VIEW_BARS, 0, 4};

const mod_info_t *slot_info(uint32_t kind, uint32_t type)
{
    if (kind == KIND_RH) return &RH_INFO[type < R_NTYPES ? type : 0];
    if (kind == KIND_PI) return &PI_INFO[type < P_NTYPES ? type : 0];
    return &FX_INFO[type < F_NTYPES ? type : 0];
}
uint32_t stack_size(uint32_t kind) { return kind == KIND_RH ? NRH : kind == KIND_PI ? NPI : NFX; }
uint32_t ntypes(uint32_t kind) { return kind == KIND_RH ? R_NTYPES : kind == KIND_PI ? P_NTYPES : F_NTYPES; }

slot_t *slot_of(uint32_t t, uint32_t kind, uint32_t i)
{
    track_t *tr = &tracks[t % NTRACK];
    if (i >= stack_size(kind)) i = 0;
    return kind == KIND_RH ? &tr->rh[i] : kind == KIND_PI ? &tr->pi[i] : &tr->fx[i];
}

uint32_t stack_used(uint32_t t, uint32_t kind)          /* how many of its slots hold a module */
{
    uint32_t i, n = 0;
    for (i = 0; i < stack_size(kind); i++) n += slot_of(t, kind, i)->type != 0;
    return n;
}

int slot_before(uint32_t t, uint32_t kind, uint32_t i)  /* the filled slot a link at i joins; -1: i is the first */
{
    while (i-- > 0) if (slot_of(t, kind, i)->type) return (int)i;
    return -1;
}

uint32_t track_len(uint32_t t) { uint32_t l = tracks[t % NTRACK].len; return l < 1u ? 1u : l > MAXSTEP ? MAXSTEP : l; }

int32_t slot_get(const slot_t *s, uint32_t kind, uint32_t i)
{
    const mod_info_t *mi = slot_info(kind, s->type);
    int32_t v;
    if (i >= mi->np) return 0;
    v = mi->p[i].lo + (int32_t)s->p[i];
    return v > mi->p[i].hi ? mi->p[i].hi : v;
}

void slot_set(slot_t *s, uint32_t kind, uint32_t i, int32_t v)
{
    const mod_info_t *mi = slot_info(kind, s->type);
    if (i >= mi->np) return;
    if (v < mi->p[i].lo) v = mi->p[i].lo;
    if (v > mi->p[i].hi) v = mi->p[i].hi;
    s->p[i] = (uint8_t)(v - mi->p[i].lo);
}

/* the main loop's own dice (fresh random modules), not the audio interrupt's */
static uint32_t ui_rng = 0x2545F491u;
static uint32_t urnd(void) { ui_rng ^= ui_rng << 13; ui_rng ^= ui_rng >> 17; ui_rng ^= ui_rng << 5; return ui_rng; }

static void slot_defaults(slot_t *s, uint32_t kind, uint32_t type)
{
    const mod_info_t *mi = slot_info(kind, type);
    uint32_t i;
    for (i = 0; i < 8u; i++) s->p[i] = i < mi->np ? (uint8_t)(mi->p[i].def - mi->p[i].lo) : 0u;
    for (i = 0; i < MAXSTEP / 8u; i++) s->bits[i] = 0;
    for (i = 0; i < MAXSTEP; i++) s->notes[i] = REST;
    if (kind == KIND_RH && type == R_RANDOM)            /* a first roll of the dice */
        for (i = 0; i < MAXSTEP; i++) if (urnd() % 100u < 25u) s->bits[i >> 3] |= (uint8_t)(1u << (i & 7u));
    if (kind == KIND_PI && type == P_RANDOM)
        for (i = 0; i < MAXSTEP; i++) s->notes[i] = (uint8_t)(60u + urnd() % 13u);
    s->type = (uint8_t)type;
}

void slot_type(uint32_t t, uint32_t kind, uint32_t i, uint32_t type)
{
    uint32_t n = stack_size(kind);
    slot_t *s;
    if (t >= NTRACK || i >= n || type >= ntypes(kind)) return;
    s = slot_of(t, kind, i);
    if (type) {
        uint8_t link = s->link, cross = s->cross, amount = s->amount, when = s->when, every = s->every, chance = s->chance;
        s->type = 0;                                    /* plays as nothing while it changes */
        slot_defaults(s, kind, type);
        s->link = link; s->cross = cross; s->amount = amount ? amount : 50u;
        s->when = when; s->every = every ? every : 4u; s->chance = chance ? chance : 50u;
    } else {                                            /* emptied: the others stay where they are */
        s->type = 0;
    }
    seq_preview();
}

int slot_add(uint32_t t, uint32_t kind)                 /* into the first empty slot */
{
    uint32_t i;
    slot_t *s;
    if (t >= NTRACK) return -1;
    for (i = 0; i < stack_size(kind) && slot_of(t, kind, i)->type; i++) {}
    if (i >= stack_size(kind)) return -1;
    s = slot_of(t, kind, i);
    s->link = kind == KIND_RH ? L_OR : L_ADD;
    s->cross = 0; s->amount = 50u; s->when = W_ON; s->every = 4u; s->chance = 50u;
    slot_defaults(s, kind, kind == KIND_RH ? (i ? R_EUCLID : R_STEPS) : kind == KIND_PI ? (i ? P_RANDOM : P_STEPS) : F_CHANCE);
    seq_preview();
    return (int)i;
}

/* ---- playing a step ---- */
static int euclid(uint32_t step, uint32_t len, uint32_t pulses, uint32_t rot)
{
    if (!len || !pulses) return 0;
    if (pulses >= len) return 1;
    return ((step + rot) % len) * pulses % len < pulses;
}

static uint32_t quantize(uint32_t p, uint32_t root, uint32_t scale)
{
    uint32_t mask = SCALE_MASK[scale < NSCALE ? scale : 0], d = (p + 12u - root % 12u) % 12u;
    int32_t off;
    for (off = 0; off < 7; off++) {                     /* the nearest degree, down first */
        if (mask & (1u << ((d + 12u - (uint32_t)off) % 12u))) return p >= (uint32_t)off ? p - (uint32_t)off : p;
        if (mask & (1u << ((d + (uint32_t)off) % 12u))) return p + (uint32_t)off <= 127u ? p + (uint32_t)off : p;
    }
    return p;
}

static uint32_t rng_state = 0x9E3779B9u;               /* the audio interrupt's dice */
static uint32_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static int bit(const slot_t *s, uint32_t i) { return (s->bits[(i >> 3) % (MAXSTEP / 8u)] >> (i & 7u)) & 1u; }
static void flip(slot_t *s, uint32_t i) { s->bits[(i >> 3) % (MAXSTEP / 8u)] ^= (uint8_t)(1u << (i & 7u)); }
#define BY(kind, type) ((uint8_t)((kind) << 4 | (type)))

typedef struct { uint8_t hit, vel, gate; } rh_out_t;

static rh_out_t rhythm_one(const track_t *tr, slot_t *s, uint32_t st, int preview)
{
    rh_out_t o = {0, 100u, 6u};
    switch (s->type) {
    case R_STEPS:
        o.hit = (uint8_t)((tr->note[st] <= 127u) ^ bit(s, st));
        o.vel = tr->vel[st] ? tr->vel[st] : 100u;
        o.gate = tr->gate[st] < 1u ? 1u : tr->gate[st] > 16u ? 16u : tr->gate[st];
        break;
    case R_EUCLID: {
        uint32_t cyc = (uint32_t)slot_live(s, KIND_RH, 1);
        o.hit = (uint8_t)(euclid(st % cyc, cyc, (uint32_t)slot_live(s, KIND_RH, 0), (uint32_t)slot_live(s, KIND_RH, 2)) ^ bit(s, st));
        o.vel = (uint8_t)slot_live(s, KIND_RH, 3);
        break;
    }
    case R_RANDOM:                                      /* its bits are its dice: LOCK keeps them, pass after pass */
        if (!preview && rnd() % 100u >= (uint32_t)slot_live(s, KIND_RH, 1)) {
            int want = rnd() % 100u < (uint32_t)slot_live(s, KIND_RH, 0);
            if (want != bit(s, st)) flip(s, st);
        }
        o.hit = (uint8_t)bit(s, st);
        break;
    default: break;
    }
    return o;
}

static uint32_t note_list(const track_t *tr, uint8_t *list)   /* the written notes in order */
{
    uint32_t i, n = 0, len = tr->len < 1u ? 1u : tr->len > MAXSTEP ? MAXSTEP : tr->len;
    for (i = 0; i < len; i++) if (tr->note[i] <= 127u) list[n++] = tr->note[i];
    return n;
}

static uint32_t pitch_base(const slot_t *s)
{
    return s->type == P_STEPS ? (uint32_t)slot_live(s, KIND_PI, 1) : (uint32_t)slot_live(s, KIND_PI, 0);
}

static uint32_t pitch_one(const track_t *tr, slot_t *s, uint32_t st, uint32_t h, int preview)   /* REST: none */
{
    uint32_t len = tr->len < 1u ? 1u : tr->len > MAXSTEP ? MAXSTEP : tr->len;
    switch (s->type) {
    case P_STEPS: {
        uint32_t i;
        if (s->notes[st] <= 127u) return s->notes[st];  /* a FLIP rewrote it */
        if (slot_live(s, KIND_PI, 0) == 1) {             /* LIST: the written notes in turn */
            uint8_t list[MAXSTEP];
            uint32_t n = note_list(tr, list);
            return n ? list[h % n] : pitch_base(s);
        }
        for (i = 0; i < len; i++) {                     /* STEP: the note at the step, or the last one before it */
            uint32_t j = (st + len - i) % len;
            if (tr->note[j] <= 127u) return tr->note[j];
        }
        return pitch_base(s);
    }
    case P_RANDOM: {
        int32_t lo = slot_live(s, KIND_PI, 0), hi = slot_live(s, KIND_PI, 1);
        if (hi < lo) { int32_t x = lo; lo = hi; hi = x; }
        {
            int out = s->notes[st] > 127u || (int32_t)s->notes[st] < lo || (int32_t)s->notes[st] > hi;   /* LOW / HIGH moved */
            if (!preview && (out || rnd() % 100u >= (uint32_t)slot_live(s, KIND_PI, 2)))
                s->notes[st] = (uint8_t)(lo + (int32_t)(rnd() % (uint32_t)(hi - lo + 1)));
            else if (out)
                return s->notes[st] > 127u ? (uint32_t)lo : (int32_t)s->notes[st] < lo ? (uint32_t)lo : (uint32_t)hi;
        }
        return s->notes[st];
    }
    default: return REST;
    }
}

/* the FX that act on this pass (WHEN) */
static uint8_t fx_pass_on[NTRACK][NFX];

static void fx_active(const track_t *tr, uint32_t t, uint32_t pass, int preview, int *on)
{
    uint32_t k;
    for (k = 0; k < NFX; k++) {
        const slot_t *s = &tr->fx[k];
        uint32_t ev = slot_u8_live(s, DP_EVERY, s->every < 1u ? 1u : s->every, 1, 16);
        switch (slot_u8_live(s, DP_WHEN, s->when % W_N, 0, W_N - 1u)) {
        case W_SOMETIMES: on[k] = !preview && fx_pass_on[t][k]; break;
        case W_EVERY: on[k] = pass % ev == ev - 1u; break;
        case W_FILL: on[k] = !preview && fill_on; break;
        case W_ALT: on[k] = pass % 2u == 0u; break;
        default: on[k] = 1; break;
        }
    }
    for (k = 0; k + 1u < NFX; k++) {                    /* ALTERNATE: the next one takes the other passes */
        uint32_t j = k + 1u;
        while (j < NFX && !tr->fx[j].type) j++;
        if (j < NFX && tr->fx[k].type && slot_u8_live(&tr->fx[k], DP_WHEN, tr->fx[k].when % W_N, 0, W_N - 1u) == W_ALT)
            on[j] = on[j] && pass % 2u == 1u;
    }
}

typedef struct { uint8_t hit, pitch, vel, gate; disp_t d; } step_out_t;

/* track t's step st, its hit number h, on pass `pass`; preview: nothing random, nothing rewritten */
static step_out_t run_step(uint32_t t, uint32_t st, uint32_t h, uint32_t pass, int preview)
{
    track_t *tr = &tracks[t];
    step_out_t o;
    uint32_t k, ra, pa0;
    rh_out_t a, b;
    int r, first, on[NFX];
    uint32_t p, written, by = 0, rby, prev;
    o.hit = 0; o.pitch = REST; o.vel = 100u; o.gate = 6u;
    o.d.written = REST; o.d.played = REST; o.d.kind = K_NONE; o.d.by = 0;
    for (ra = 0; ra < NRH && !tr->rh[ra].type; ra++) {}   /* the first rhythm module: A */
    if (ra >= NRH) return o;

    /* rhythm */
    a = rhythm_one(tr, &tr->rh[ra], st, preview);
    first = a.hit;
    r = a.hit;
    if (a.hit) { o.vel = a.vel; o.gate = a.gate; }
    for (k = ra + 1u, prev = ra; k < NRH; k++) {
        slot_t *s = &tr->rh[k];
        int was = r;
        if (!s->type) continue;
        b = rhythm_one(tr, s, st, preview);
        switch (slot_u8_live(s, DP_LINK, s->link % L_RN, 0, L_RN - 1u)) {
        case L_OR: r = r || b.hit; break;
        case L_AND: r = r && b.hit; break;
        case L_XOR: r = r != (int)b.hit; break;
        case L_NOT: r = r && !b.hit; break;
        default:                                        /* FLIP: B's hits flip A's step, for good */
            if (!preview && b.hit && rnd() % 100u < slot_u8_live(s, DP_AMOUNT, s->amount, 0, 100)) flip(&tr->rh[prev], st);
            if (!preview && s->cross && was && rnd() % 100u < slot_u8_live(s, DP_AMOUNT, s->amount, 0, 100)) flip(s, st);
            break;
        }
        if (r && !was) { by = BY(KIND_RH, s->type); if (b.hit) { o.vel = b.vel; o.gate = b.gate; } }
        if (!r && was) by = BY(KIND_RH, s->type);
        prev = k;
    }
    if (!r && !first) return o;
    rby = by;                                           /* who added or dropped it */

    /* pitch */
    for (pa0 = 0; pa0 < NPI && !tr->pi[pa0].type; pa0++) {}
    if (pa0 < NPI) {
        uint32_t pa = pitch_one(tr, &tr->pi[pa0], st, h, preview);
        written = pa <= 127u ? pa : 48u;
        p = written;
        for (k = pa0 + 1u, prev = pa0; k < NPI; k++) {
            slot_t *s = &tr->pi[k];
            uint32_t pb, before = p;
            if (!s->type) continue;
            pb = pitch_one(tr, s, st, h, preview);
            if (pb > 127u) { prev = k; continue; }
            switch (slot_u8_live(s, DP_LINK, s->link % L_PN, 0, L_PN - 1u)) {
            case L_ADD: { int32_t q = (int32_t)p + (int32_t)pb - (int32_t)pitch_base(s); p = (uint32_t)(q < 0 ? 0 : q > 127 ? 127 : q); break; }
            case L_ALT: if (h % 2u) p = pb; break;
            case L_PICK: {                              /* B chooses which of the written notes */
                uint8_t list[MAXSTEP];
                uint32_t n = note_list(tr, list);
                if (n) p = list[(pb + 120u - pitch_base(s) % 120u) % n];
                break;
            }
            default:                                    /* FLIP: B rewrites A's note at this step, over time */
                if (!preview && rnd() % 100u < slot_u8_live(s, DP_AMOUNT, s->amount, 0, 100)) tr->pi[prev].notes[st] = (uint8_t)pb;
                if (!preview && s->cross && rnd() % 100u < slot_u8_live(s, DP_AMOUNT, s->amount, 0, 100)) s->notes[st] = (uint8_t)before;
                break;
            }
            if (p != before) by = BY(KIND_PI, s->type);
            prev = k;
        }
    } else {
        written = p = 48u;
    }

    o.d.written = first ? (uint8_t)written : REST;
    o.d.kind = first ? (r ? K_WRITTEN : K_DROPPED) : K_ADDED;
    if (!r) { o.d.by = (uint8_t)rby; o.d.played = REST; return o; }
    if (first && p != written) o.d.kind = K_CHANGED;

    /* FX */
    fx_active(tr, t, pass, preview, on);
    for (k = 0; k < NFX; k++) {
        slot_t *s = &tr->fx[k];
        uint32_t before = p;
        if (!s->type || !on[k]) continue;
        switch (s->type) {
        case F_CHANCE:
            if (!preview && rnd() % 100u >= (uint32_t)slot_live(s, KIND_FX, 0)) {
                o.d.kind = K_DROPPED; o.d.by = BY(KIND_FX, F_CHANCE); o.d.played = REST;
                if (!first) o.d.written = (uint8_t)p;   /* an added hit: the note it would have been */
                return o;
            }
            break;
        case F_SHIFT: {
            int32_t semi = slot_live(s, KIND_FX, 0), every = slot_live(s, KIND_FX, 1), q = (int32_t)p + semi;
            if (every > 1 && st % (uint32_t)every) break;
            p = (uint32_t)(q < 0 ? 0 : q > 127 ? 127 : q);
            break;
        }
        case F_SCALE: p = quantize(p, (uint32_t)slot_live(s, KIND_FX, 0), (uint32_t)slot_live(s, KIND_FX, 1)); break;
        default: break;
        }
        if (p != before) { by = BY(KIND_FX, s->type); if (o.d.kind == K_WRITTEN) o.d.kind = K_CHANGED; }
    }
    o.hit = 1;
    o.pitch = (uint8_t)p;
    o.d.played = (uint8_t)p;
    o.d.by = (uint8_t)(o.d.kind == K_WRITTEN ? 0 : by);
    return o;
}

void rhythm_preview(uint32_t t, uint32_t k, uint8_t *out, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) out[i] = k < NRH ? rhythm_one(&tracks[t % NTRACK], &tracks[t % NTRACK].rh[k], i % MAXSTEP, 1).hit : 0u;
}

void seq_preview(void)
{
    uint32_t t, st;
    for (t = 0; t < NTRACK; t++) {
        uint32_t h = 0, len = track_len(t);
        for (st = 0; st < MAXSTEP; st++) {
            step_out_t o;
            if (st >= len) { disp_t d = {REST, REST, K_NONE, 0}; disp[t][st] = d; continue; }
            o = run_step(t, st, h, 0, 1);
            disp[t][st] = o.d;
            h += o.hit;
        }
    }
}

/* ---- the clock (render) ---- */
static float acc, since, step_n = 5512.5f, mclk;
static uint32_t tick_n, hits_of[NTRACK];
static uint32_t stp[NTRACK], pass_of[NTRACK];          /* the step each track is at, and its pass */
static uint8_t cur_len[NTRACK], cur_div[NTRACK], set_len[NTRACK];   /* length and divider for this pass */
static int32_t gate_left[NTRACK];                       /* samples until each track's note ends */
static volatile uint32_t req_start, req_stop, req_cont; /* the main loop's requests, counted */
static uint32_t seen_start, seen_stop, seen_cont;
static volatile uint32_t usb_steps, usb_epoch;
static uint32_t usb_seen, usb_epoch_seen, usb_count;

static uint32_t live_u(uint32_t dest, int32_t v, int32_t lo, int32_t hi)
{
    v += live_off(dest);
    return (uint32_t)(v < lo ? lo : v > hi ? hi : v);
}
static float base_len(void) { return 2646000.0f / (float)live_u(0x3000u, set.tempo, 40, 240) / 4.0f; }
static float step_len(void)                             /* samples per 16th at the tempo (and swing), as played */
{
    float sw = (float)live_u(0x3001u, set.swing > 50u ? 50 : set.swing, 0, 50) * 0.006f;
    return (tick_n & 1u) ? base_len() * (1.0f - sw) : base_len() * (1.0f + sw);
}
static void take_len(uint32_t t)                        /* length and divider for the pass starting now */
{
    set_len[t] = tracks[t].len;
    cur_len[t] = (uint8_t)live_u(0x2000u | t << 4, (int32_t)track_len(t), 1, MAXSTEP);
    cur_div[t] = (uint8_t)live_u(0x2001u | t << 4, tracks[t].div < 1u ? 1 : tracks[t].div, 1, 8);
}
float seq_clock(void) { return mclk; }

static void tick(void)
{
    uint32_t t, n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks;
    float last = since > 0.0f && set.clock ? since : step_len();
    since = 0.0f;
    if (set.clock) step_n = last;
    for (t = 0; t < n; t++) {
        const track_t *tr = &tracks[t];
        uint32_t div, st, pass, k;
        step_out_t o;
        if (tr->len != set_len[t]) {                    /* the steps knob turned: now, not at the next pass */
            take_len(t);
            if (stp[t] >= cur_len[t]) stp[t] = 0;
        }
        div = cur_div[t] < 1u ? 1u : cur_div[t];
        if (!stack_used(t, KIND_RH) || tick_n % div) continue;
        st = stp[t] % MAXSTEP;
        pass = pass_of[t];
        if (st == 0u)                                   /* a new pass: SOMETIMES rolls its dice */
            for (k = 0; k < NFX; k++) fx_pass_on[t][k] = (uint8_t)(rnd() % 100u < slot_u8_live(&tr->fx[k], DP_CHANCE, tr->fx[k].chance, 0, 100));
        pos[t] = (uint8_t)st;
        o = run_step(t, st, hits_of[t], pass, 0);
        disp[t][st] = o.d;
        hits_of[t] += o.hit;
        if (++stp[t] >= cur_len[t]) { stp[t] = 0; pass_of[t]++; take_len(t); }
        if (o.hit) mod_hit(t, o.vel);
        if (o.hit && tr->dest == DEST_VOICE && !live_u(0x2002u | t << 4, tr->mute != 0, 0, 1)) {
            voice_seq_on(t, o.pitch);
            gate_left[t] = (int32_t)(last * (float)div * (float)o.gate / 16.0f);
            if (gate_left[t] < 64) gate_left[t] = 64;
        }
    }
    tick_n++;
}

static void restart(void)
{
    uint32_t t;
    tick_n = 0;
    for (t = 0; t < NTRACK; t++) { stp[t] = 0; pass_of[t] = 0; hits_of[t] = 0; take_len(t); }
    acc = 0.0f;
    since = 0.0f;
}

void seq_advance(uint32_t n)
{
    uint32_t t;
    if (req_start != seen_start) {
        seen_start = req_start;
        restart();
        running = 1u;
        if (!set.clock) tick();
    }
    if (req_stop != seen_stop) {
        seen_stop = req_stop;
        running = 0u;
        for (t = 0; t < NTRACK; t++) { gate_left[t] = 0; voice_seq_off(t); }
    }
    if (req_cont != seen_cont) { seen_cont = req_cont; running = 1u; }
    if (set.clock && usb_epoch != usb_epoch_seen) {     /* USB start: from the top, the next pulse is step 0 */
        usb_epoch_seen = usb_epoch;
        usb_seen = 0;
        restart();
        running = 1u;
    }
    if (running) {
        since += (float)n;
        if (!set.clock) {
            acc += (float)n;
            for (;;) {
                float len = step_len();
                if (acc < len) break;
                acc -= len;
                tick();
            }
        } else {
            while (usb_seen != usb_steps) { usb_seen++; tick(); }
        }
    }
    for (t = 0; t < NTRACK; t++)
        if (gate_left[t] > 0) {
            gate_left[t] -= (int32_t)n;
            if (gate_left[t] <= 0) voice_seq_off(t);
        }
    /* the clock synced modulators follow: 16ths since PLAY; stopped, it runs on at the tempo */
    if (running && tick_n) {
        float f = set.clock ? since / step_n : acc / step_len();
        mclk = (float)(tick_n - 1u) + (f > 0.999f ? 0.999f : f);
    } else {
        mclk += (float)n / base_len();
        if (mclk > 1048576.0f) mclk -= 1048576.0f;
    }
}

void seq_play(void) { req_start = req_start + 1u; }
void seq_stop(void) { req_stop = req_stop + 1u; }

void seq_midi_rt(uint32_t st)                           /* main loop */
{
    if (!set.clock) return;
    switch (st) {
    case 0xFAu: usb_count = 0; usb_steps = 0; usb_epoch = usb_epoch + 1u; break;
    case 0xFBu: req_cont = req_cont + 1u; break;
    case 0xFCu: req_stop = req_stop + 1u; break;
    case 0xF8u:
        if (usb_count % 6u == 0u) usb_steps = usb_steps + 1u;   /* 24 a quarter: a step every 6 */
        usb_count++;
        break;
    default: break;
    }
}

/* ---- names ---- */
const char *note_name(uint32_t p, char *b)
{
    char *q = b;
    if (p > 127u) { b[0] = b[1] = '-'; b[2] = 0; return b; }
    *q++ = ROOT_NAME[p % 12u][0];
    if (ROOT_NAME[p % 12u][1]) *q++ = '#';
    if (p < 12u) *q++ = '-';                            /* octave -1 */
    *q++ = (char)('0' + (p < 12u ? 1u : p / 12u - 1u));
    *q = 0;
    return b;
}

static char *put_num(char *b, int32_t v)
{
    char t[8];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *b++ = '-';
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *b++ = t[--n];
    *b = 0;
    return b;
}

static void put_str(char *b, const char *s) { while ((*b++ = *s++) != 0) {} }

const char *fmt_value(const mod_info_t *mi, uint32_t i, int32_t v, char *b)
{
    switch (i < mi->np ? mi->p[i].fmt : F_NUM) {
    case F_NOTE: return note_name((uint32_t)v, b);
    case F_SIGNED: if (v > 0) { *b = '+'; put_num(b + 1, v); } else put_num(b, v); return b;
    case F_ROOT: put_str(b, ROOT_NAME[(uint32_t)v % 12u]); return b;
    case F_SCALE_N: put_str(b, SCALE_NAME[(uint32_t)v < NSCALE ? (uint32_t)v : 0]); return b;
    case F_PCT: { char *e = put_num(b, v); e[0] = '%'; e[1] = 0; return b; }
    case F_PMODE: put_str(b, v ? "LIST" : "STEP"); return b;
    default: put_num(b, v); return b;
    }
}

/* ---- the set: settings in the first flash bank, each track in one of its own ---- */
#define SET_MAGIC 0x3451534Fu                           /* "OSQ4": with modulation, a sound per track */
static struct { uint32_t magic; struct oss_set set; modl_t mods[NMOD]; route_t routes[NROUTE]; } head;
static track_t tbuf;

static void copy(void *d, const void *s, uint32_t n)
{
    uint8_t *a = d;
    const uint8_t *b = s;
    while (n--) *a++ = *b++;
}

int seq_save(void)
{
    uint32_t t;
    if (!HB_HOST_HAS(H, bank_save_n)) return -1;
    head.magic = SET_MAGIC;
    head.set = set;
    copy(head.mods, mods, sizeof mods);
    copy(head.routes, routes, sizeof routes);
    if (H->bank_save(&head, sizeof head) < 0) return -1;
    for (t = 0; t < NTRACK; t++) {
        copy(&tbuf, &tracks[t], sizeof tbuf);
        if (H->bank_save_n(t + 1u, &tbuf, sizeof tbuf) < 0) return -1;
    }
    return 0;
}

static int track_ok(const track_t *tr)
{
    uint32_t i;
    for (i = 0; i < NP; i++) if (tr->snd[i] > 127u) return 0;
    for (i = 0; i < NRH; i++) if (tr->rh[i].type >= R_NTYPES) return 0;
    for (i = 0; i < NPI; i++) if (tr->pi[i].type >= P_NTYPES) return 0;
    for (i = 0; i < NFX; i++) if (tr->fx[i].type >= F_NTYPES) return 0;
    return 1;
}

int seq_load(void)
{
    uint32_t t;
    uint32_t i;
    if (!HB_HOST_HAS(H, bank_load_n) || H->bank_load(&head, sizeof head) != 0 || head.magic != SET_MAGIC) return -1;
    for (i = 0; i < NMOD; i++) if (head.mods[i].type >= M_NTYPES) return -1;
    for (i = 0; i < NROUTE; i++) if (!route_ok(&head.routes[i])) return -1;
    for (t = 0; t < NTRACK; t++)                        /* all eight must be whole before any is taken */
        if (H->bank_load_n(t + 1u, &tbuf, sizeof tbuf) != (int)sizeof tbuf || !track_ok(&tbuf)) return -1;
    set = head.set;
    for (i = 0; i < NROUTE; i++) routes[i].src = 0;     /* (nothing half-loaded plays) */
    for (i = 0; i < NMOD; i++) mods[i].type = 0;
    for (i = 0; i < NMOD; i++) { modl_t md = head.mods[i]; uint8_t ty = md.type; md.type = 0; mods[i] = md; mods[i].type = ty; }
    for (i = 0; i < NROUTE; i++) { route_t r = head.routes[i]; uint8_t src = r.src; r.src = 0; routes[i] = r; routes[i].src = src; }
    for (t = 0; t < NTRACK; t++) {
        H->bank_load_n(t + 1u, &tbuf, sizeof tbuf);
        copy(&tracks[t], &tbuf, sizeof tbuf);
    }
    seq_preview();
    return 0;
}

/* ---- the first set: something playing from the start ---- */
static void write_notes(uint32_t t, const uint8_t *notes, uint32_t n)
{
    uint32_t s;
    for (s = 0; s < n; s++) tracks[t].note[s] = notes[s];
}

/* the first set's sounds: 1 the bass (DEF), 2 a pluck, 3 a lead, 4 a bell; 5-8 as 1 */
static const uint8_t SOUNDS[3][NP] = {
    {0, 100, 0, 0,   40, 30, 0, 70,   60, 60, 60, 80,   0, 35, 0, 25,   70, 0, 0, 0},
    {90, 40, 0, 0,   64, 50, 0, 62,   70, 30, 40, 64,   10, 60, 60, 50, 50, 15, 20, 0},
    {0, 60, 0, 30,   20, 0, 0, 52,    80, 80, 30, 100,  0, 20, 0, 15,   60, 0, 0, 0},
};

void seq_init(void)
{
    static const uint8_t BASS[16] = {48, REST, 51, REST, 48, REST, 53, REST, 46, REST, 51, REST, 48, REST, 55, 53};
    static const uint8_t LEAD[16] = {60, REST, REST, 63, REST, REST, 67, REST, 65, REST, REST, 63, REST, 62, REST, REST};
    uint32_t t, s;
    for (t = 0; t < NTRACK; t++) {
        track_t *tr = &tracks[t];
        uint32_t k;
        tr->len = 16u; tr->div = 1u; tr->dest = DEST_VOICE; tr->mute = 0;   /* every track sounds */
        for (k = 0; k < NP; k++) tr->snd[k] = t >= 1u && t <= 3u ? SOUNDS[t - 1u][k] : DEF[k];
        for (k = 0; k < NRH; k++) tr->rh[k].type = 0;
        for (k = 0; k < NPI; k++) tr->pi[k].type = 0;
        for (k = 0; k < NFX; k++) tr->fx[k].type = 0;
        for (s = 0; s < MAXSTEP; s++) { tr->note[s] = REST; tr->vel[s] = 100u; tr->gate[s] = 8u; }
    }
    set.tempo = 120u; set.clock = 0; set.view = VIEW_BARS; set.swing = 0; set.ntracks = 4u;
    mod_init();
    for (t = 0; t < NROUTE; t++) routes[t].src = 0;
    for (t = 0; t < NMOD; t++) mods[t].type = 0;
    if (seq_load() == 0) { for (t = 0; t < NTRACK; t++) take_len(t); return; }

    /* 1: a bass line you wrote, a fifth up every 4th step, in C minor; on the voice */
    write_notes(0, BASS, 16);
    slot_add(0, KIND_RH); slot_add(0, KIND_PI);
    slot_add(0, KIND_FX); slot_type(0, KIND_FX, 0, F_SHIFT);
    slot_set(&tracks[0].fx[0], KIND_FX, 0, 7); slot_set(&tracks[0].fx[0], KIND_FX, 1, 4);
    slot_add(0, KIND_FX); slot_type(0, KIND_FX, 1, F_SCALE);
    /* 2: euclid XOR random hits; random notes an octave up that LOCK keeps; chance; in C minor */
    slot_add(1, KIND_RH); slot_type(1, KIND_RH, 0, R_EUCLID);
    slot_add(1, KIND_RH); slot_type(1, KIND_RH, 1, R_RANDOM); tracks[1].rh[1].link = L_XOR;
    slot_add(1, KIND_PI); slot_type(1, KIND_PI, 0, P_RANDOM);
    slot_add(1, KIND_FX);
    slot_add(1, KIND_FX); slot_type(1, KIND_FX, 1, F_SCALE);   /* (always: random notes, in the key) */
    slot_set(&tracks[1].pi[0], KIND_PI, 0, 67); slot_set(&tracks[1].pi[0], KIND_PI, 1, 79);   /* (an octave up) */
    /* 3: a lead, only where 7 euclid pulses fall; random notes PICK among the lead's; half speed */
    write_notes(2, LEAD, 16);
    slot_add(2, KIND_RH);
    slot_add(2, KIND_RH); tracks[2].rh[1].link = L_AND; slot_set(&tracks[2].rh[1], KIND_RH, 0, 7);
    slot_add(2, KIND_PI);
    slot_add(2, KIND_PI); tracks[2].pi[1].link = L_PICK;
    tracks[2].div = 2u;
    /* 4: euclid whose steps random hits FLIP, for good: it evolves; 32 steps */
    tracks[3].len = 32u;
    write_notes(3, LEAD, 16);
    slot_add(3, KIND_RH); slot_type(3, KIND_RH, 0, R_EUCLID);
    slot_set(&tracks[3].rh[0], KIND_RH, 0, 3); slot_set(&tracks[3].rh[0], KIND_RH, 1, 8);
    slot_add(3, KIND_RH); slot_type(3, KIND_RH, 1, R_RANDOM); tracks[3].rh[1].link = L_FLIP;
    slot_set(&tracks[3].rh[1], KIND_RH, 0, 10); tracks[3].rh[1].amount = 30u;
    slot_add(3, KIND_PI); slot_set(&tracks[3].pi[0], KIND_PI, 0, 1);   /* LIST */
    slot_add(3, KIND_FX); slot_type(3, KIND_FX, 0, F_SHIFT); tracks[3].fx[0].when = W_ALT;
    slot_add(3, KIND_FX);
    mod_defaults();
    for (t = 0; t < NTRACK; t++) take_len(t);
    seq_preview();
}
