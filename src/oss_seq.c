/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's sequencer: the engine.
 *
 * A track is a RHYTHM stack (when notes play), a PITCH stack (which notes) and up to four FX. A stack has three slots
 * (FX four) that keep their places (an empty one is skipped); a module is linked to the filled slot before it:
 * rhythms by OR, AND, XOR, NOT or FLIP (the second's hits flip the first's steps, for good), pitches by ADD,
 * ALTERNATE, PICK or FLIP (the second rewrites the first's notes over time); a link can run both ways. Each FX acts by
 * its WHEN: always, sometimes, every Nth pass, on fills, or taking turns. What the modules do is in oss_mods.c.
 *
 * A step makes notes (oss_eng.h): its rhythm, its pitch, then the FX in order; an FX that chooses the step (PATH...)
 * acts first, one that can add a note (MUTATE...) acts on rests too. Each step's note remembers what happened to it
 * (as written, changed, dropped, added, and by which module), for the screens. The notes go to a scheduler, at their
 * time inside (or after) the step, and from there to the voices.
 *
 * The clock counts samples in render() (or follows USB MIDI clock, 6 pulses a step). The tracks are edited by the
 * main loop while the audio interrupt plays them: every module reads its knobs as untrusted bytes (clamped), so a
 * half-done edit plays, at worst, one step oddly. */
#include <stddef.h>
#include "oss_eng.h"

const char *const RLINK_NAME[L_RN] = {"OR", "AND", "XOR", "NOT", "FLIP"};
const char *const PLINK_NAME[L_PN] = {"ADD", "ALT", "PICK", "FLIP"};
const char *const WHEN_NAME[W_N] = {"ON", "SOMETIMES", "EVERY", "FILL", "ALTERNATE"};

track_t tracks[NTRACK] __attribute__((aligned(4)));   /* (each one's sound 2-aligned: read in halves) */
lane_t lanes[NLANE] __attribute__((aligned(4)));
disp_t disp[NSEQ][MAXSTEP];
volatile uint8_t pos[NSEQ];
volatile uint8_t running, fill_on;
#ifdef RECESS
volatile uint8_t mute_req[NLANE], mute_seen[NLANE], fill_req, fill_seen, fill_bar, rec_skip[NSEQ];
volatile uint32_t rcs_tick;
static void bar_begins(void)                            /* render: what was queued for the bar */
{
    uint32_t l;
    for (l = 0; l < NLANE; l++)
        if (mute_req[l] != mute_seen[l]) {
            if ((uint8_t)(mute_req[l] - mute_seen[l]) & 1u) lanes[l].mute = (uint8_t)!lanes[l].mute;
            mute_seen[l] = mute_req[l];
        }
    fill_bar = 0;
    if (fill_req != fill_seen) { fill_seen = fill_req; fill_bar = 1u; }
}
#endif
struct oss_set set = {120, 0, VIEW_BARS, 0, 4};
uint32_t eng_tick;
uint8_t fx_pass_on[NSEQ][NFX];                          /* SOMETIMES: this pass's dice */
uint8_t last_pitch[NSEQ];
uint8_t key_now, mood_now;
uint16_t chord_mask = 0x0089u;                         /* (C minor's first chord) */
static uint8_t walk_off, walk_mood = 0xFFu;             /* where the key has walked since PLAY: its root's distance from
                                                         * GLO's, its mood (0xFF: GLO's) */
static const uint8_t WALK_BARS[5] = {0, 1, 2, 4, 8};
static uint8_t was_root, was_mood, was_on, last_root, last_mood;   /* the key before it last changed (a lock leans off it) */
static uint16_t chord_was, chord_last;
uint8_t trk_lock[NTRACK], trk_spice[NTRACK], trk_live[NTRACK];

static uint32_t lock_pcs_at(uint32_t t, uint32_t root, uint32_t mood, uint32_t chord)
{
    uint32_t r2, m2, l;
    if (t >= NTRACK || (tracks[t].snd[S_ENGINE] == E_DRUMS && t != kit_track())) return 0;   /* (drums: never; LANES: its synth
                                                         * lanes are pulled into its KEY, never its drums) */
    l = trk_lock[t] % KY_N;
    if (l == KY_FREE) return 0;
    if (l == KY_CHORD) return chord ? chord : 1u;
    return lock_of(l, root, mood, &r2, &m2);
}
uint32_t lock_pcs(uint32_t t) { return lock_pcs_at(t, key_now, mood_now, chord_mask); }
static uint32_t lock_was(uint32_t t)                    /* what it was pulled into before the key (or chord) changed */
{
    if (t < NTRACK && trk_lock[t] % KY_N == KY_CHORD) return chord_was;
    return was_on ? lock_pcs_at(t, was_root, was_mood, chord_was) : 0u;
}

uint32_t lock_note(uint32_t p, uint32_t pcs, uint32_t was)
{
    uint32_t d;
    if (!pcs || p > 127u || pcs >> (p % 12u) & 1u) return p;
    for (d = 1; d < 12u; d++) {
        int dn = p >= d && pcs >> ((p - d) % 12u) & 1u, up = p + d <= 127u && pcs >> ((p + d) % 12u) & 1u;
        if (dn && up && was) {                          /* both as near: the one the key before did not have */
            int dw = was >> ((p - d) % 12u) & 1u, uw = was >> ((p + d) % 12u) & 1u;
            if (dw && !uw) return p + d;
        }
        if (dn) return p - d;
        if (up) return p + d;
    }
    return p;
}

uint32_t lock_move(uint32_t p, int32_t k, uint32_t pcs)
{
    int32_t q;
    if (!pcs) return clamp_note((int32_t)p + k);
    q = (int32_t)lock_note(p, pcs, 0);
    while (k > 0 && q < 127) { q++; if (pcs >> (q % 12) & 1u) k--; }
    while (k < 0 && q > 0) { q--; if (pcs >> (q % 12) & 1u) k++; }
    return (uint32_t)q;
}

static void key_now_set(void)                           /* the key now: GLO's, walked; a change remembered */
{
    key_now = (uint8_t)((set.key_root + walk_off) % 12u);
    mood_now = (uint8_t)((walk_mood < NSCALE ? walk_mood : set.mood) % NSCALE);
    if (key_now != last_root || mood_now != last_mood) {
        was_root = last_root; was_mood = last_mood; was_on = 1u;
        last_root = key_now; last_mood = mood_now;
    }
}
uint8_t heard[NHR][NHEARD], heard_vel[NHR], heard_acc[NHR];
uint32_t heard_cnt[NHR];

/* ---- slots ---- */
const mod_info_t *slot_info(uint32_t kind, uint32_t type)
{
    if (kind == KIND_RH) return &RH_INFO[type < R_NTYPES ? type : 0];
    if (kind == KIND_PI) return &PI_INFO[type < P_NTYPES ? type : 0];
    return &FX_INFO[type < F_NTYPES ? type : 0];
}
uint32_t stack_size(uint32_t kind) { return kind == KIND_RH ? NRH : kind == KIND_PI ? NPI : NFX; }
uint32_t ntypes(uint32_t kind) { return kind == KIND_RH ? R_NTYPES : kind == KIND_PI ? P_NTYPES : F_NTYPES; }

/* ---- the drum machine: one a set (on the track set.spare[0] - 1), 8 lanes; their modules from a shared pool ---- */
slot_t kit_slot[NKIT];
uint8_t kit_own[NKIT];                                  /* a pool slot's lane << 4 | its place (0-9); 0xFF: free */
uint8_t lane_slot[NLANE][NSLOT];                        /* each lane's places: a pool slot + 1; 0: empty */
volatile uint8_t kit_pic;                               /* the lane on show (its modules' pictures are kept) */
static slot_t no_slot;                                  /* an empty place of a lane reads as this */

uint32_t kit_track(void) { return set.spare[0] >= 1u && set.spare[0] <= NTRACK ? set.spare[0] - 1u : NTRACK; }
volatile uint8_t pic_track;                             /* the track on show (its modules' pictures are kept) */
uint32_t pic_row(uint32_t t) { return t < NTRACK ? (t == pic_track ? 0u : NPIC) : t == NTRACK + kit_pic % NLANE ? 1u : NPIC; }
uint32_t kit_used(void) { uint32_t p, n = 0; for (p = 0; p < NKIT; p++) n += kit_own[p] != 0xFFu; return n; }

slot_t *slot_of(uint32_t t, uint32_t kind, uint32_t i)
{
    track_t *tr;
    if (i >= stack_size(kind)) i = 0;
    if (t >= NTRACK && t < NSEQ) {
        uint32_t q = lane_slot[t - NTRACK][slot_index(kind, i)];
        if (q >= 1u && q <= NKIT) return &kit_slot[q - 1u];
        no_slot.type = 0;
        return &no_slot;
    }
    tr = &tracks[t % NTRACK];
    return kind == KIND_RH ? &tr->rh[i] : kind == KIND_PI ? &tr->pi[i] : &tr->fx[i];
}

static int kit_take(uint32_t l, uint32_t si)            /* a pool slot for lane l's place si (its own if it has one); -1 full */
{
    uint32_t q;
    if (lane_slot[l][si]) return lane_slot[l][si] - 1;
    for (q = 0; q < NKIT; q++)
        if (kit_own[q] == 0xFFu) {
            kit_slot[q].type = 0;                       /* (silent, then its owner, then it's the lane's) */
            kit_own[q] = (uint8_t)(l << 4 | si);
            lane_slot[l][si] = (uint8_t)(q + 1u);
            return (int)q;
        }
    return -1;
}
static void kit_free(uint32_t l, uint32_t si)
{
    uint32_t q = lane_slot[l][si];
    if (!q || q > NKIT) { lane_slot[l][si] = 0; return; }
    lane_slot[l][si] = 0;                               /* (the lane lets go first) */
    kit_slot[q - 1u].type = 0;
    kit_own[q - 1u] = 0xFFu;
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

uint32_t track_len(uint32_t t) { uint32_t l = TR(t)->len; return l < 1u ? 1u : l > MAXSTEP ? MAXSTEP : l; }
void seq_twice(uint32_t t)
{
    track_t *tr = TR(t);
    uint8_t *st = (uint8_t *)tr + offsetof(track_t, note);   /* (each step's fields: one array each, MAXSTEP long, note .. */
    uint32_t n = track_len(t), f, s, nf = (uint32_t)(offsetof(track_t, xtra) - offsetof(track_t, note)) / MAXSTEP;   /* .. xtra) */
    if (n * 2u > MAXSTEP) return;
    for (f = 0; f < nf; f++) for (s = 0; s < n; s++) st[f * MAXSTEP + n + s] = st[f * MAXSTEP + s];
#ifdef RECESS
    if (t >= NTRACK) {                                  /* (a lane's locks: theirs too) */
        lock_copy(t - NTRACK, n);
    }
#else
    if (t < NTRACK) sx_twice(t, n);                     /* (a track's extras and locks: theirs too) */
#endif
    tr->len = (uint8_t)(n * 2u);
}
static const uint8_t DIV_CODE[DIV_N] = {0x84, 0x83, 0x81, 0x82, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 24, 32};   /* (bit 7: under 1) */
uint32_t div_pos(uint32_t code)
{
    uint32_t i;
    for (i = 0; i < DIV_N; i++) if (DIV_CODE[i] == code) return i;
    return 4u;                                          /* (anything else: 1) */
}
uint32_t div_code(uint32_t pos) { return DIV_CODE[pos < DIV_N ? pos : DIV_N - 1u]; }
void div_ratio(uint32_t code, uint32_t *ticks, uint32_t *steps)
{
    static const uint8_t TK[5] = {1, 1, 2, 1, 1}, SP[5] = {1, 2, 3, 3, 4};   /* (0x81 .. 0x84) */
    if (code >= 0x81u && code <= 0x84u) { *ticks = TK[code - 0x80u]; *steps = SP[code - 0x80u]; return; }
    *ticks = code >= 1u && code <= 32u ? code : 1u; *steps = 1u;
}
char *div_name(uint32_t code, char *b)
{
    uint32_t tk, sp, n = 0;
    div_ratio(code, &tk, &sp);
    if (tk >= 10u) b[n++] = (char)('0' + tk / 10u);
    b[n++] = (char)('0' + tk % 10u);
    if (sp > 1u) { b[n++] = '/'; b[n++] = (char)('0' + sp); }
    b[n] = 0;
    return b;
}

/* a knob's byte: 0-7 in p[], more (WEIGHTS) at the end of notes[] */
/* a knob's byte: 0-7 its p[]; 8-12 its notes' last 5 (WEIGHTS); 13-18 the 6 below them (CC OUT's values) */
static uint32_t cell_at(uint32_t i) { return i < 13u ? MAXSTEP - 13u + i : MAXSTEP + 7u - i; }
static const uint8_t *cell_c(const slot_t *s, uint32_t i) { return i < 8u ? &s->p[i] : &s->notes[cell_at(i)]; }
static uint8_t *cell(slot_t *s, uint32_t i) { return i < 8u ? &s->p[i] : &s->notes[cell_at(i)]; }

int32_t slot_get(const slot_t *s, uint32_t kind, uint32_t i)
{
    const mod_info_t *mi = slot_info(kind, s->type);
    int32_t v;
    if (i >= mi->np) return 0;
    v = mi->p[i].lo + (int32_t)*cell_c(s, i);
    return v > KI_HI(&mi->p[i]) ? KI_HI(&mi->p[i]) : v;
}

void slot_set(slot_t *s, uint32_t kind, uint32_t i, int32_t v)
{
    const mod_info_t *mi = slot_info(kind, s->type);
    if (i >= mi->np) return;
    if (v < mi->p[i].lo) v = mi->p[i].lo;
    if (v > KI_HI(&mi->p[i])) v = KI_HI(&mi->p[i]);
    *cell(s, i) = (uint8_t)(v - mi->p[i].lo);
}

/* the main loop's own dice (fresh random modules), not the audio interrupt's */
static uint32_t ui_rng = 0x2545F491u;
uint32_t urnd(void) { ui_rng ^= ui_rng << 13; ui_rng ^= ui_rng >> 17; ui_rng ^= ui_rng << 5; return ui_rng; }
static uint32_t rng_state = 0x9E3779B9u;               /* the audio interrupt's dice */
uint32_t urnd_at(uint32_t v) { uint32_t was = ui_rng; if (v) ui_rng = v; return was; }   /* (GENERATE: a build's own dice, and back) */
uint32_t rnd(void) { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5; return rng_state; }
#ifdef OSS_TEST
void rnd_seed(uint32_t v) { rng_state = v ? v : 1u; }    /* (tests: the same dice whatever ran before) */
void urnd_seed(uint32_t v) { ui_rng = v ? v : 1u; }     /* (and the UI's) */
#endif

int bit(const slot_t *s, uint32_t i) { return (s->bits[(i >> 3) % (MAXSTEP / 8u)] >> (i & 7u)) & 1u; }
void flip(slot_t *s, uint32_t i) { s->bits[(i >> 3) % (MAXSTEP / 8u)] ^= (uint8_t)(1u << (i & 7u)); }
void put_bit(slot_t *s, uint32_t i, int on) { if (bit(s, i) != !!on) flip(s, i); }
uint32_t clamp_note(int32_t p) { return (uint32_t)(p < 0 ? 0 : p > 127 ? 127 : p); }

/* a knob as played: its routes, then the macros (ENERGY moves DENSITY knobs, STEER moves LOCK knobs down and WILD
 * knobs up, WEATHER drifts both; FREEZE holds every LOCK at 100% and every WILD at 0) */
volatile uint32_t perf, perf_jump;
int32_t weather_now;
static int32_t energy_now, steer_now;
int32_t knob_of(const ctx_t *c, const slot_t *s, uint32_t kind, uint32_t i)
{
    int32_t v = slot_live(s, kind, i), lo, hi;
    const mod_info_t *mi;
    uint32_t frz = perf & 1u << PF_FREEZE || MV_STILL(MV_MODULES);   /* (FREEZE, or MOVING's MODULES held still) */
    (void)c;
    if (!energy_now && !steer_now && !frz) return v;
    mi = slot_info(kind, s->type);
    if (i >= mi->np || KI_ROLE(&mi->p[i]) == ROLE_NONE) return v;
    lo = mi->p[i].lo; hi = KI_HI(&mi->p[i]);
    switch (KI_ROLE(&mi->p[i])) {
    case ROLE_DENSITY: v += energy_now * (hi - lo) / 100; break;
    case ROLE_LOCK: v = frz ? hi : v - steer_now * (hi - lo) / 100; break;
    default: v = frz ? lo : v + steer_now * (hi - lo) / 100; break;
    }
    return v < lo ? lo : v > hi ? hi : v;
}

static void listen_default(slot_t *s, uint32_t kind, uint32_t t)   /* a module hearing another track: the one before */
{
    const mod_info_t *mi = slot_info(kind, s->type);
#ifdef RECESS
    if (mi->np && KI_FMT(&mi->p[0]) == F_TRACKN) slot_set(s, kind, 0, (int32_t)(t > NTRACK ? t - NTRACK - 1u : 1u));   /* (the lane above) */
#else
    if (mi->np && KI_FMT(&mi->p[0]) == F_TRACKN) slot_set(s, kind, 0, (int32_t)(t ? t - 1u : 1u));
#endif
}

static void slot_defaults(slot_t *s, uint32_t kind, uint32_t type)
{
    const mod_info_t *mi = slot_info(kind, type);
    uint32_t i;
    for (i = 0; i < sizeof s->bits; i++) s->bits[i] = 0;
    for (i = 0; i < MAXSTEP; i++) s->notes[i] = REST;
    for (i = 0; i < 8u; i++) s->p[i] = 0;
    for (i = 0; i < mi->np; i++) *cell(s, i) = mi->p[i].dof;
    slot_init(s, kind, type);
    s->type = (uint8_t)type;
}

int slot_type(uint32_t t, uint32_t kind, uint32_t i, uint32_t type)
{
    uint32_t n = stack_size(kind);
    slot_t *s;
    if (t >= NSEQ || i >= n || type >= ntypes(kind)) return -1;
    if (t >= NTRACK && type && kit_take(t - NTRACK, slot_index(kind, i)) < 0) return -1;   /* the kit's pool: full */
    s = slot_of(t, kind, i);
    if (type) {
        uint8_t link = s->link, cross = s->cross, amount = s->amount, when = s->when, every = s->every, ch = s->chance;
        s->type = 0;                                    /* plays as nothing while it changes */
        slot_defaults(s, kind, type);
        listen_default(s, kind, t);
        s->link = link; s->cross = cross; s->amount = amount ? amount : 50u;
        s->when = when; s->every = every ? every : 4u; s->chance = ch ? ch : 50u;
        if (kind == KIND_PI && (type == P_TWELVE || type == P_OVERTONE) && t < NTRACK && trk_lock[t] != KY_FREE) {   /* all twelve,
                                                         * the series' 7th, 11th, 13th: its KEY goes free */
            trk_lock[t] = KY_FREE;
            seq_preview();
            return 1;
        }
    } else {                                            /* emptied: the others stay where they are; its shared knobs, as new */
        uint8_t *x = TR(t)->xtra[slot_index(kind, i)];
        s->type = 0;
        x[0] = x[1] = x[2] = x[3] = 0;
        if (t >= NTRACK) kit_free(t - NTRACK, slot_index(kind, i));
    }
    seq_preview();
    return 0;
}

/* DICE on a module (main loop, SEL + PRESETS on EDIT and FX): its knobs rolled near where they'd start (DENSITY
 * 20-80 %, LOCK 40-100 %, a list anywhere), what it hears, its notes and its key as they are; an FX's WHEN (never
 * FILL only), EVERY and CHANCE too. An empty slot: a module of its kind at random (never STEPS, LISTEN or TWELVE),
 * rolled. 1 a new module, 0 its knobs rolled, -2 the kit's modules all in use */
static int32_t dice_near(int32_t def, int32_t lo, int32_t hi)
{
    int32_t span = hi - lo, v;
    if (span <= 0) return lo;
    v = def + ((int32_t)(urnd() % 1001u) - (int32_t)(urnd() % 1001u)) * (span * 6 / 10 + 1) / 1000;   /* (two dice: near it most) */
    while (v < lo || v > hi) v = v < lo ? 2 * lo - v : 2 * hi - v;   /* (off the end: back in) */
    return v;
}
uint8_t dice_own;                                       /* (GENERATE: only its own dice, so a build can be made again) */
int slot_dice(uint32_t t, uint32_t kind, uint32_t i)
{
    slot_t *s = slot_of(t, kind, i);
    const mod_info_t *mi;
    uint32_t k, made = 0;
    if (H && H->rand && !dice_own) { ui_rng ^= H->rand(); if (!ui_rng) ui_rng = 0x2545F491u; }   /* (not the same rolls each power-on) */
    if (!s->type) {
        uint32_t n = npick(kind), tries, ty = 0;
        for (tries = 0; tries < 32u && n > 1u; tries++) {
            ty = mod_at(kind, 1u + urnd() % (n - 1u));
            if (!(kind == KIND_RH && (ty == R_STEPS || ty == R_THRESHOLD)) && !(kind == KIND_PI && (ty == P_STEPS || ty == P_LISTEN ||
                ty == P_TWELVE || ty == P_MODULATOR)) && !(kind == KIND_FX && (ty == F_CCOUT || ty == F_TRADE))) break;   /* (THRESHOLD, MODULATOR:
                                                         * a modulator to set up; CC OUT: MIDI; LISTEN, TWELVE: the KEY) */
        }
        if (!ty || slot_type(t, kind, i, ty) < 0) return -2;
        made = 1u;
    }
    mi = slot_info(kind, s->type);
    for (k = 0; k < mi->np && k < 8u; k++) {
        const knob_info_t *p = &mi->p[k];
        int32_t lo = p->lo, hi = KI_HI(p), v;
        if (KI_FMT(p) == F_TRACKN || KI_FMT(p) == F_NOTE || KI_FMT(p) == F_ROOT || KI_FMT(p) == F_SCALE_N || KI_FMT(p) == F_MODSRC || KI_FMT(p) == F_CHAN) continue;
        if (kind == KIND_FX && s->type == F_CCOUT && k < 2u) continue;   /* (its CC and SOURCE: the gear it drives) */
        if (kind == KIND_RH && s->type == R_MORSE && k >= 4u) continue;   /* (YOURS: the word you spelled) */
        if (kind == KIND_RH && s->type == R_BREAKS && k == 1u) continue;   /* (BREAKS' PART: the drum it is for) */
        if (kind == KIND_FX && s->type == F_WEIGHTS && k) continue;   /* (its notes' weights: a scale of its own) */
        if (KI_FMT(p) == F_LIST || KI_FMT(p) == F_OFFON || KI_FMT(p) == F_PMODE) v = lo + (int32_t)(urnd() % (uint32_t)(hi - lo + 1));
        else if (KI_ROLE(p) == ROLE_DENSITY) v = lo + (hi - lo) * (20 + (int32_t)(urnd() % 61u)) / 100;
        else if (KI_ROLE(p) == ROLE_LOCK) v = lo + (hi - lo) * (40 + (int32_t)(urnd() % 61u)) / 100;
        else v = dice_near(KI_DEF(p), lo, hi);
        slot_set(s, kind, k, v);
    }
    if (kind == KIND_FX) {
        static const uint8_t W[4] = {W_ON, W_SOMETIMES, W_EVERY, W_ALT}, E[5] = {2, 2, 3, 4, 8};
        s->when = W[urnd() % 4u]; s->every = E[urnd() % 5u]; s->chance = (uint8_t)(30u + urnd() % 61u);
    }
    seq_preview();
    return (int)made;
}

void seq_reroll(uint32_t t)
{
    uint32_t kind, i, j;
    for (kind = 0; kind < 2u; kind++)
        for (i = 0; i < stack_size(kind); i++) {
            slot_t *s = slot_of(t % NSEQ, kind, i);
            uint32_t ty = s->type;
            if (!(kind == KIND_RH ? ty == R_RANDOM || ty == R_TURING : ty == P_RANDOM || ty == P_TURING || ty == P_DRUNK)) continue;
            if (kind == KIND_RH && ty == R_RANDOM) for (j = 0; j < MAXSTEP / 8u; j++) s->bits[j] = 0;
            slot_init(s, kind, ty);
        }
    seq_preview();
}

int slot_add(uint32_t t, uint32_t kind)                 /* into the first empty slot */
{
    uint32_t i;
    slot_t *s;
    if (t >= NSEQ) return -1;
    for (i = 0; i < stack_size(kind) && slot_of(t, kind, i)->type; i++) {}
    if (i >= stack_size(kind)) return -1;
    if (t >= NTRACK && kit_take(t - NTRACK, slot_index(kind, i)) < 0) return -1;
    s = slot_of(t, kind, i);
    s->link = kind == KIND_RH ? L_OR : L_ADD;
    s->cross = 0; s->amount = 50u; s->when = W_ON; s->every = 4u; s->chance = 50u;
    slot_defaults(s, kind, kind == KIND_RH ? (i ? R_EUCLID : R_STEPS) : kind == KIND_PI ? (i ? P_RANDOM : P_STEPS) : F_CHANCE);
    seq_preview();
    return (int)i;
}

/* ---- playing a step ---- */
/* the FX that act on this pass (WHEN) */
static void fx_active(slot_t *const *FX, uint32_t t, uint32_t pass, int preview, int *on)
{
    uint32_t k;
    for (k = 0; k < NFX; k++) {
        const slot_t *s = FX[k];
        uint32_t ev = slot_u8_live(s, DP_EVERY, s->every < 1u ? 1u : s->every, 1, 16);
        switch (slot_u8_live(s, DP_WHEN, s->when % W_N, 0, W_N - 1u)) {
        case W_SOMETIMES: on[k] = !preview && fx_pass_on[t][k]; break;
        case W_EVERY: on[k] = pass % ev == ev - 1u; break;
        case W_FILL: on[k] = !preview && FILLING; break;
        case W_ALT: on[k] = pass % 2u == 0u; break;
        default: on[k] = 1; break;
        }
    }
    for (k = 0; k + 1u < NFX; k++) {                    /* ALTERNATE: the next one takes the other passes */
        uint32_t j = k + 1u;
        while (j < NFX && !FX[j]->type) j++;
        if (j < NFX && FX[k]->type && slot_u8_live(FX[k], DP_WHEN, FX[k]->when % W_N, 0, W_N - 1u) == W_ALT)
            on[j] = on[j] && pass % 2u == 1u;
    }
}

static uint32_t note_list_n(const track_t *tr, uint8_t *list)
{
    uint32_t i, n = 0, len = tr->len < 1u ? 1u : tr->len > MAXSTEP ? MAXSTEP : tr->len;
    for (i = 0; i < len; i++) if (tr->note[i] <= 127u) list[n++] = tr->note[i];
    return n;
}

typedef struct { notes_t n; disp_t d; uint32_t hit, st; } step_out_t;   /* st: the step that played */

/* ---- moving and copying a module (main loop; render may be playing: each slot silent while it changes) ---- */
static void slot_bytes(slot_t *d, const slot_t *s)      /* all but its type */
{
    uint8_t *a = (uint8_t *)d;
    const uint8_t *b = (const uint8_t *)s;
    uint32_t i;
    for (i = 1; i < sizeof(slot_t); i++) a[i] = b[i];
}
typedef char type_comes_first[offsetof(slot_t, type) == 0 ? 1 : -1];
int slot_move(uint32_t t, uint32_t kind, uint32_t i, int32_t dir)
{
    uint32_t n = stack_size(kind), j, si, sj, k;
    slot_t *a, *b, tmp;
    uint8_t ta, tb;
    if (t >= NSEQ || i >= n || !dir || (dir < 0 && i == 0u) || (dir > 0 && i + 1u >= n)) return -1;
    j = dir > 0 ? i + 1u : i - 1u;
    si = slot_index(kind, i); sj = slot_index(kind, j);
    a = slot_of(t, kind, i); b = slot_of(t, kind, j);
    ta = a->type; tb = b->type;
    if (t >= NTRACK) {                                  /* a lane: its places swap pool slots (their scenes go with them) */
        uint32_t l = t - NTRACK;
        uint8_t qa = lane_slot[l][si], qb = lane_slot[l][sj];
        if (qa) kit_slot[qa - 1u].type = 0;
        if (qb) kit_slot[qb - 1u].type = 0;
        lane_slot[l][si] = qb; lane_slot[l][sj] = qa;
        if (qa) kit_own[qa - 1u] = (uint8_t)(l << 4 | sj);
        if (qb) kit_own[qb - 1u] = (uint8_t)(l << 4 | si);
        if (qa) kit_slot[qa - 1u].type = ta;
        if (qb) kit_slot[qb - 1u].type = tb;
    } else {
        a->type = 0; b->type = 0;
        slot_bytes(&tmp, a); slot_bytes(a, b); slot_bytes(b, &tmp);
        scene_swap(t, si, sj);
    }
    for (k = 0; k < 4u; k++) { uint8_t q = TR(t)->xtra[si][k]; TR(t)->xtra[si][k] = TR(t)->xtra[sj][k]; TR(t)->xtra[sj][k] = q; }
    for (k = 0; k < NROUTE; k++) {                      /* its modulation goes with it */
        uint16_t d = routes[k].dest;
        uint32_t q = (d >> 4) & 15u;
        if ((d >> 12) != 1u || DS_T(d) != t || (q != si && q != sj)) continue;
        routes[k].dest = (uint16_t)((d & ~0xF0u) | (q == si ? sj : si) << 4);
    }
    if (kind == KIND_FX) { uint8_t q = fx_pass_on[t][i]; fx_pass_on[t][i] = fx_pass_on[t][j]; fx_pass_on[t][j] = q; }
    if (t < NTRACK) { a->type = tb; b->type = ta; }
    seq_preview();
    return (int)j;
}
int slot_copy(uint32_t t, uint32_t kind, uint32_t i, uint32_t t2)
{
    uint32_t n = stack_size(kind), j, si, sj, k;
    slot_t *a, *b;
    if (t >= NSEQ || t2 >= NSEQ || i >= n) return -1;
    a = slot_of(t, kind, i);
    if (!a->type) return -1;
    for (j = 0; j < n && slot_of(t2, kind, j)->type; j++) {}
    if (j >= n) return -1;
    si = slot_index(kind, i); sj = slot_index(kind, j);
    if (t2 >= NTRACK && kit_take(t2 - NTRACK, sj) < 0) return -2;   /* (the kit's pool: full) */
    b = slot_of(t2, kind, j);
    b->type = 0;
    slot_bytes(b, a);
    for (k = 0; k < 4u; k++) TR(t2)->xtra[sj][k] = TR(t)->xtra[si][k];
    scene_copy(t, si, t2, sj);
    if (kind == KIND_FX) fx_pass_on[t2][j] = fx_pass_on[t][i];
    b->type = a->type;
    seq_preview();
    return (int)j;
}

uint8_t own_hit[NPIC][NRH][MAXSTEP / 8u], own_note[NPIC][NPI][MAXSTEP], played_from[NSEQ][MAXSTEP];
uint8_t fx_did[NPIC][NFX][MAXSTEP], fx_from[NPIC][NFX][MAXSTEP], fx_to[NPIC][NFX][MAXSTEP];
static void own(uint32_t t, uint32_t k, uint32_t st, uint32_t on)
{
    uint32_t r = pic_row(t);
    uint8_t *b;
    if (r >= NPIC) return;
    b = &own_hit[r][k % NRH][(st % MAXSTEP) >> 3];
    *b = (uint8_t)(on ? *b | 1u << (st & 7u) : *b & ~(1u << (st & 7u)));
}

/* ---- clearing and removing steps; one undo (main loop; render may be playing) ---- */
static void copy(void *d, const void *s, uint32_t n);
typedef struct { lane_t l; slot_t s[NSLOT]; uint8_t has[NSLOT]; } lane_keep_t;   /* a lane, and its modules */
typedef union { track_t t; lane_keep_t k; } keep_t;
static keep_t undo_tr;
static keep_t *undo_spare(void);                        /* (the save's scratch: the undo never runs during one) */
static track_t *put_spare(void);
static route_t undo_rt[NROUTE], undo_rtmp[NROUTE];
static uint8_t undo_t = 0xFFu, undo_free, undo_lock;
static void keep_seq(keep_t *d, uint32_t t)             /* track t (or a lane, its modules too) as it is */
{
    if (t < NTRACK) { copy(&d->t, &tracks[t], sizeof d->t); return; }
    {
        uint32_t i;
        copy(&d->k.l, &lanes[t - NTRACK], sizeof d->k.l);
        for (i = 0; i < NSLOT; i++) {
            uint32_t q = lane_slot[t - NTRACK][i];
            d->k.has[i] = q >= 1u && q <= NKIT;
            if (d->k.has[i]) copy(&d->k.s[i], &kit_slot[q - 1u], sizeof(slot_t));
        }
    }
}
static void keep_undo(uint32_t t)
{
    undo_t = (uint8_t)t;
    keep_seq(&undo_tr, t);
    copy(undo_rt, routes, sizeof routes);
    undo_free = t < NTRACK ? gen.free[t] : 0u;
    undo_lock = t < NTRACK ? trk_lock[t] : 0u;
#ifndef RECESS
    if (t < NTRACK) sx_keep(t);
#endif
}
static void put_track(uint32_t t, const track_t *src);
void seq_keep(uint32_t t) { if (t < NSEQ) keep_undo(t); }
uint32_t seq_undo_of(void) { return undo_t; }           /* (the track seq_undo would bring back) */   /* (main loop: before a change to one track, so SEL + OCT+ brings it back) */
uint32_t seq_copy_track(uint32_t from)                 /* the whole track into the next empty one (its number; NTRACK: none) */
{
    uint32_t t;
    for (t = 0; t < NTRACK && (t == from || stack_used(t, KIND_RH)); t++) {}
    if (from >= NTRACK || t >= NTRACK) return NTRACK;
    keep_undo(t);
    put_track(t, &tracks[from]);
#ifndef RECESS
    sx_copy(from, t);
#endif
    tracks[t].mute = 0;
    trk_lock[t] = trk_lock[from]; trk_spice[t] = trk_spice[from]; trk_live[t] = trk_live[from];
    gen.free[t] = gen.free[from];
    if (set.ntracks <= t) set.ntracks = (uint8_t)(t + 1u);
    seq_preview();
    return t;
}
static slot_t *slot_n(track_t *tr, uint32_t i)          /* slot i of 10: rhythm, pitch, FX */
{
    return i < NRH ? &tr->rh[i] : i < NRH + NPI ? &tr->pi[i - NRH] : &tr->fx[(i - NRH - NPI) % NFX];
}
static uint32_t kind_of(uint32_t i) { return i < NRH ? KIND_RH : i < NRH + NPI ? KIND_PI : KIND_FX; }
static uint32_t idx_of(uint32_t i) { return i < NRH ? i : i < NRH + NPI ? i - NRH : i - NRH - NPI; }
static void put_track(uint32_t t, const track_t *src)   /* a whole track in: each slot silent while it changes */
{
    track_t *tr = &tracks[t];
    uint32_t i;
    for (i = 0; i < NSLOT; i++) slot_n(tr, i)->type = 0;
    track_t *put_tmp = put_spare();
    *put_tmp = *src;
    for (i = 0; i < NSLOT; i++) slot_n(put_tmp, i)->type = 0;
    copy(tr, put_tmp, sizeof *put_tmp);
    for (i = 0; i < NSLOT; i++) slot_n(tr, i)->type = slot_n((track_t *)src, i)->type;
}
static void put_lane(uint32_t t, const lane_keep_t *k)  /* a lane back, its modules into the pool (as there is room) */
{
    uint32_t l = t - NTRACK, i;
    for (i = 0; i < NSLOT; i++) kit_free(l, i);
    copy(&lanes[l], &k->l, sizeof k->l);
    for (i = 0; i < NSLOT; i++) {
        int q;
        if (!k->has[i] || !k->s[i].type || (q = kit_take(l, i)) < 0) continue;
        slot_bytes(&kit_slot[q], &k->s[i]);
        kit_slot[q].type = k->s[i].type;
    }
}
int seq_undo(void)
{
    uint32_t t = undo_t, i;
    uint8_t fr;
    if (t >= NSEQ) return -1;
    keep_t *undo_tmp = undo_spare();
    keep_seq(undo_tmp, t);                              /* (what's there now becomes the redo) */
    copy(undo_rtmp, routes, sizeof routes);
    if (t < NTRACK) put_track(t, &undo_tr.t); else put_lane(t, &undo_tr.k);
#ifndef RECESS
    if (t < NTRACK) sx_swap(t);                         /* (its extras and locks: back, and the redo's kept) */
#endif
    for (i = 0; i < NROUTE; i++) { route_t r = undo_rt[i]; uint8_t src = r.src; r.src = 0; routes[i] = r; routes[i].src = src; }
    copy(&undo_tr, undo_tmp, sizeof undo_tr);
    copy(undo_rt, undo_rtmp, sizeof undo_rt);
    if (t < NTRACK) { fr = gen.free[t]; gen.free[t] = undo_free; undo_free = fr; fr = trk_lock[t]; trk_lock[t] = undo_lock; undo_lock = fr; }
    seq_preview();
    return (int)t;
}
static void step_blank(track_t *tr, uint32_t s)
{
    tr->note[s] = REST; tr->vel[s] = 100u; tr->gate[s] = 8u; tr->flags[s] = 0;
    tr->miss[s] = 0; tr->late[s] = 0; tr->lockc[s] = 0; tr->lockd[s] = 0;
#ifdef RECESS
    tr->cond[s] = 0; tr->rtrig[s] = 0; tr->rfade[s] = 0;
#else
    {                                                   /* (one of the tracks: its extras and locks too) */
        uintptr_t a = (uintptr_t)tr, b0 = (uintptr_t)&tracks[0];
        if (a >= b0 && a < b0 + sizeof tracks && (a - b0) % sizeof(track_t) == 0u) sx_blank((uint32_t)((a - b0) / sizeof(track_t)), s);
    }
#endif
}
static int bits_by_step(uint32_t kind, uint32_t type)  /* a module whose bits[] are one a step */
{
    if (kind == KIND_RH) return type == R_STEPS || type == R_EUCLID || type == R_RANDOM || type == R_TURING || type == R_CELLS || type == R_EVOLVE;
    return kind == KIND_FX && type == F_MUTATE;
}
static int notes_by_step(uint32_t kind, uint32_t type) /* a module whose notes[] are one a step */
{
    if (kind == KIND_PI) return type == P_STEPS || type == P_RANDOM || type == P_EVOLVE;
    return kind == KIND_FX && type == F_MUTATE;
}
void seq_clear_steps(uint32_t t)
{
    track_t *tr;
    uint32_t s, k;
    t %= NSEQ;
    tr = TR(t);
    keep_undo(t);
    for (s = 0; s < MAXSTEP; s++) step_blank(tr, s);
#ifdef RECESS
    if (t >= NTRACK) lock_drop_lane(t - NTRACK);        /* (its locks with them) */
#endif
    for (k = 0; k < NRH; k++) {
        slot_t *sl = slot_of(t, KIND_RH, k);
        if (sl->type == R_STEPS || sl->type == R_EUCLID) for (s = 0; s < MAXSTEP / 8u; s++) sl->bits[s] = 0;   /* (their flips) */
    }
    for (k = 0; k < NPI; k++) { slot_t *sl = slot_of(t, KIND_PI, k); if (sl->type == P_STEPS) for (s = 0; s < MAXSTEP; s++) sl->notes[s] = REST; }
    seq_preview();
}
void seq_clear_track(uint32_t t)
{
    track_t *tr;
    uint32_t k, s;
    t %= NSEQ;
    tr = TR(t);
    keep_undo(t);
    for (k = 0; k < NRH; k++) slot_type(t, KIND_RH, k, 0);
    for (k = 0; k < NPI; k++) slot_type(t, KIND_PI, k, 0);
    for (k = 0; k < NFX; k++) slot_type(t, KIND_FX, k, 0);
    for (k = 0; k < NROUTE; k++) {                      /* routes into its modules and steps: gone with them */
        uint16_t d = routes[k].dest;
        if (routes[k].src && (((d >> 12) == 1u && DS_T(d) == t) || ((d >> 12) == 2u && ((d >> 4) & 31u) == t))) route_remove(k);
    }
    for (s = 0; s < MAXSTEP; s++) step_blank(tr, s);
    tr->len = 16u; tr->div = 1u; tr->mute = 0;
    if (t < NTRACK) { gen.free[t] = FREE_OFF; trk_lock[t] = KY_KEY; }   /* (a track from new: in the key) */
    slot_type(t, KIND_RH, 0, R_STEPS);
    if (t < NTRACK) slot_type(t, KIND_PI, 0, P_STEPS);  /* (a lane plays its steps' own tune: no pitch STEPS) */
    seq_preview();
}
uint32_t seq_remove_steps(uint32_t t, const uint8_t *steps, uint32_t n)
{
    track_t *tr;
    static uint8_t gone[MAXSTEP], nb[MAXSTEP / 8u], nn[MAXSTEP];
    uint32_t i, j, len, out = 0, k;
    t %= NSEQ;
    tr = TR(t);
    len = tr->len < 1u ? 1u : tr->len > MAXSTEP ? MAXSTEP : tr->len;
    for (i = 0; i < MAXSTEP; i++) gone[i] = 0;
    for (i = 0; i < n; i++) if (steps[i] < len && !gone[steps[i]]) { gone[steps[i]] = 1; out++; }
    if (!out || out >= len) return 0;                   /* (one step at least stays) */
    keep_undo(t);
    for (i = 0, j = 0; i < MAXSTEP; i++) {              /* the steps after move up */
        if (i < len && gone[i]) continue;
        if (j != i) {
            tr->note[j] = tr->note[i]; tr->vel[j] = tr->vel[i]; tr->gate[j] = tr->gate[i]; tr->flags[j] = tr->flags[i];
            tr->miss[j] = tr->miss[i]; tr->late[j] = tr->late[i]; tr->lockc[j] = tr->lockc[i]; tr->lockd[j] = tr->lockd[i];
#ifndef RECESS
            if (t < NTRACK) sx_move(t, i, j);
#endif
        }
        j++;
    }
    for (; j < MAXSTEP; j++) step_blank(tr, j);
    for (k = 0; k < NSLOT; k++) {                       /* and so does each module's memory of each step */
        slot_t *sl = slot_of(t, kind_of(k), idx_of(k));
        uint32_t kind = kind_of(k);
        if (!sl->type) continue;
        if (bits_by_step(kind, sl->type)) {
            for (i = 0; i < MAXSTEP / 8u; i++) nb[i] = 0;
            for (i = 0, j = 0; i < MAXSTEP; i++) {
                if (i < len && gone[i]) continue;
                if ((sl->bits[i >> 3] >> (i & 7u)) & 1u) nb[j >> 3] |= (uint8_t)(1u << (j & 7u));
                j++;
            }
            for (i = 0; i < MAXSTEP / 8u; i++) sl->bits[i] = nb[i];
        }
        if (notes_by_step(kind, sl->type)) {
            for (i = 0, j = 0; i < MAXSTEP; i++) { if (i < len && gone[i]) continue; nn[j++] = sl->notes[i]; }
            for (; j < MAXSTEP; j++) nn[j] = sl->type == F_MUTATE ? 64u : REST;
            for (i = 0; i < MAXSTEP; i++) sl->notes[i] = nn[i];
        }
    }
    tr->len = (uint8_t)(len - out);
    seq_preview();
    return out;
}

/* ---- the shared knobs every module of a kind has ---- */
static const uint16_t LEN_PCT[LEN_N] = {100, 25, 50, 75, 150, 200, 300, 400};
static uint8_t hold_note[NSEQ][NPI], hold_left[NSEQ][NPI];
static void rh_feel(const slot_t *s, rh_out_t *o, int preview)   /* rhythm: its hits' chance, velocity, length */
{
    const uint8_t *x = slot_xtra(s);
    int32_t v;
    if (!o->hit) return;
    if (x[XR_MISS] && !preview && chance(x[XR_MISS] > 100u ? 100u : x[XR_MISS])) { o->hit = 0; return; }
    v = (int32_t)o->vel + (int32_t)(int8_t)x[XR_VELO];
    o->vel = (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
    if (x[XR_LENGTH] % LEN_N) {
        uint32_t g = (uint32_t)o->gate * LEN_PCT[x[XR_LENGTH] % LEN_N] / 100u;
        o->gate = (uint8_t)(g < 1u ? 1u : g > 80u ? 80u : g);
    }
}
static uint32_t pi_reg(const ctx_t *c, const slot_t *s, uint32_t k, uint32_t pb)   /* pitch: hold, octave, range */
{
    const uint8_t *x = slot_xtra(s);
    int32_t q, oct = (int32_t)(int8_t)x[XP_OCTAVE], lo;
    uint32_t span = x[XP_RANGE] > 4u ? 4u : x[XP_RANGE];
    if (pb > 127u) return pb;
    if (x[XP_HOLD] && !c->preview) {                    /* the same note for several hits */
        if (hold_left[c->t][k] && hold_note[c->t][k] <= 127u) { hold_left[c->t][k]--; pb = hold_note[c->t][k]; }
        else { hold_note[c->t][k] = (uint8_t)pb; hold_left[c->t][k] = x[XP_HOLD]; }
    }
    oct = oct < -3 ? -3 : oct > 3 ? 3 : oct;
    q = (int32_t)pb + 12 * oct;
    if (span) {                                         /* folded into span octaves around its base */
        lo = (int32_t)pi_base(s) + 12 * oct - 6 * (int32_t)span;
        while (q < lo) q += 12;
        while (q >= lo + 12 * (int32_t)span) q -= 12;
    }
    return clamp_note(q);
}
int fs_takes(uint32_t which, uint32_t st, uint32_t len)
{
    switch (which) {
    case FS_BEATS: return st % 4u == 0u;
    case FS_OFFBEATS: return st % 4u == 2u;
    case FS_ODD: return st % 2u == 0u;                  /* (steps 1, 3, 5...) */
    case FS_EVEN: return st % 2u == 1u;
    case FS_EARLY: return st < (len + 1u) / 2u;
    case FS_LATE: return st >= (len + 1u) / 2u;
    case FS_LASTBEAT: return st % 16u >= 12u;
    default: return 1;
    }
}

/* track t's step at the playhead pos, its hit number h, on pass `pass`; preview: nothing random, nothing rewritten */
#ifndef RECESS
void seq_blank_track(uint32_t t)                        /* (GENERATE, before a build) t as if nothing had ever been on it: a new
                                                         * module keeps its slot's WHEN, LINK...; its OUTPUT stays, no undo */
{
    track_t *tr = &tracks[t % NTRACK];
    uint32_t k, s;
    for (k = 0; k < NSLOT; k++) slot_type(t, kind_of(k), idx_of(k), 0);
    for (k = 0; k < NSLOT; k++) {
        static const slot_t none;
        slot_t *q = slot_n(tr, k);
        *q = none; q->amount = 50u; q->every = 4u; q->chance = 50u;
    }
    for (s = 0; s < MAXSTEP; s++) step_blank(tr, s);
    tr->len = 16u; tr->div = 1u; tr->mute = 0;
    gen.free[t % NTRACK] = FREE_OFF; trk_lock[t % NTRACK] = KY_KEY;
    sound_preset(tr->snd, 0);
    for (k = 0; k < WR_N; k++) wr_raw[t % NTRACK][k] = 0;
}
/* the section's LINES: which step plays at this one; up: so many of the key's notes higher */
static uint32_t line_step(uint32_t t, uint32_t st, uint32_t len, uint32_t pass, int32_t *up)
{
    uint32_t line = sect_line, b = t < NTRACK ? 1u << t : 0u, tops = sect_who & b;
    if (len < 8u || !(tops | (line == LI_VARIED ? sect_low & b : 0u))) return st;
    if (line == LI_VARIED && pass & 1u && st >= len - len / 4u) {   /* its last quarter: its second's */
        if (sect_up & b) *up = 2;
        return st - len / 2u;
    }
    if (line == LI_ANSWER) {
        if (sect_up & b && st < len / 2u) *up = 2;
        return (st + len / 2u) % len;
    }
    return st;
}
#endif
static void run_step(uint32_t t, uint32_t posn, uint32_t h, uint32_t pass, int preview, step_out_t *o)
{
    track_t *tr = TR(t);
    slot_t *RH[NRH], *PI[NPI], *FX[NFX];
    ctx_t c;
    uint32_t k, ra, pa0, prev, p = REST, written = REST, st, rests = 0;
    uint32_t drop_by = 0, add_by = 0, chg_by = 0, nudge, rnote;
    int skip = t < NTRACK && gen.free[t] == FREE_SKIP;  /* FREE SKIP: the STEPS modules sit out */
    uint32_t pr = pic_row(t);                           /* (what each module did: kept for the tracks, the lane on show) */
    rh_out_t a, b;
    int r, first, on[NFX];
#ifndef RECESS
    int32_t up = 0;
#endif
    for (k = 0; k < NRH; k++) RH[k] = slot_of(t, KIND_RH, k);
    for (k = 0; k < NPI; k++) PI[k] = slot_of(t, KIND_PI, k);
    for (k = 0; k < NFX; k++) FX[k] = slot_of(t, KIND_FX, k);
    o->n.n = 0; o->hit = 0; o->st = posn % track_len(t);
    o->d.written = REST; o->d.played = REST; o->d.kind = K_NONE; o->d.by = 0;
    c.t = t; c.pos = posn; c.h = h; c.pass = pass; c.preview = (uint32_t)preview; c.tr = tr; c.len = track_len(t);
    c.dropped = REST; c.last = last_pitch[t]; c.nextra = 0; c.extra_of = REST; c.pvel = 0;
    for (k = 0; k < 4u; k++) c.xvel[k] = 0;
    if (!running) { key_now = (uint8_t)(set.key_root % 12u); mood_now = (uint8_t)(set.mood % NSCALE); }
    fx_active(FX, t, pass, preview, on);
    for (k = 0; k < NFX; k++)                           /* each FX's STEPS and AMOUNT */
        if (FX[k]->type && on[k]) {
            const uint8_t *x = tr->xtra[NRH + NPI + k];
            if (!fs_takes(x[XF_STEPS] % FS_N, posn % c.len, c.len)) on[k] = 0;
            else if (x[XF_SKIP] && !preview && chance(x[XF_SKIP] > 100u ? 100u : x[XF_SKIP])) on[k] = 0;
        }
    st = posn % c.len;                                  /* which step plays: the order FX, in their order */
#ifndef RECESS
    st = line_step(t, st, c.len, pass, &up);            /* (the section's LINES first) */
#endif
    for (k = 0; k < NFX; k++)
        if (FX[k]->type && on[k] && fx_is_order(FX[k]->type)) { c.st = st; st = fx_order(&c, FX[k], st) % c.len; }
    c.st = st;
    o->st = st;
    played_from[t][posn % c.len] = (uint8_t)st;
    for (k = 0; k < NRH; k++) own(t, k, st, 0);         /* (what each module did here: none yet) */
    if (pr < NPIC) {
        for (k = 0; k < NPI; k++) own_note[pr][k][st] = REST;
        for (k = 0; k < NFX; k++) fx_did[pr][k][st] = FX[k]->type && on[k] && fx_is_order(FX[k]->type) ? FD_SAME : FD_NONE;
    }
    for (k = 0; k < NFX; k++) rests |= FX[k]->type && on[k] && fx_on_rests(FX[k]->type);

    /* rhythm */
    for (ra = 0; ra < NRH && (!RH[ra]->type || (skip && RH[ra]->type == R_STEPS)); ra++) {}   /* the first rhythm module: A */
    if (ra >= NRH) return;
    a = rh_run(&c, RH[ra]);
    rh_feel(RH[ra], &a, preview);
    own(t, ra, st, a.hit);
    nudge = tr->xtra[ra][XR_NUDGE];
    rnote = a.note;
    first = a.hit;
    r = a.hit;
    for (k = ra + 1u, prev = ra; k < NRH; k++) {
        slot_t *s = RH[k];
        int was = r;
        if (!s->type || (skip && s->type == R_STEPS)) continue;
        b = rh_run(&c, s);
        rh_feel(s, &b, preview);
        own(t, k, st, b.hit);
        switch (slot_u8_live(s, DP_LINK, s->link % L_RN, 0, L_RN - 1u)) {
        case L_OR: r = r || b.hit; break;
        case L_AND: r = r && b.hit; break;
        case L_XOR: r = r != (int)b.hit; break;
        case L_NOT: r = r && !b.hit; break;
        default:                                        /* FLIP: B's hits flip A's step, for good */
            if (!preview && b.hit && chance(slot_u8_live(s, DP_AMOUNT, s->amount, 0, 100))) flip(RH[prev], st);
            if (!preview && s->cross && was && chance(slot_u8_live(s, DP_AMOUNT, s->amount, 0, 100))) flip(s, st);
            break;
        }
        if (r && !was) { add_by = BY(KIND_RH, s->type); if (b.hit) { uint8_t h0 = a.hit; a = b; a.hit = h0; nudge = tr->xtra[k][XR_NUDGE]; rnote = b.note; } }
        if (!r && was) drop_by = BY(KIND_RH, s->type);
        prev = k;
    }
    if (r && tr->miss[st] && !preview && chance(tr->miss[st])) { r = 0; drop_by = 0; }   /* the step's own chance */
    if (!r && !first && !rests) return;
    o->hit = (uint32_t)r;

    /* pitch: where there is (or was) a note; MIRROR may take it from another step */
    if (r || first) {
        uint32_t pst = st;
        for (k = 0; k < NFX; k++) if (FX[k]->type && on[k]) pst = fx_pstep(&c, FX[k], pst) % c.len;
        c.st = pst;
        for (pa0 = 0; pa0 < NPI && (!PI[pa0]->type || (skip && PI[pa0]->type == P_STEPS)); pa0++) {}
        if (pa0 < NPI && rnote > 127u) {
            uint32_t pa = pi_run(&c, PI[pa0]);
            written = pa <= 127u ? pa : 48u;
            p = pi_reg(&c, PI[pa0], pa0, written);
            if (pr < NPIC) own_note[pr][pa0][st] = (uint8_t)p;
            if (p != written) chg_by = BY(KIND_PI, PI[pa0]->type);
            for (k = pa0 + 1u, prev = pa0; k < NPI; k++) {
                slot_t *s = PI[k];
                uint32_t pb, before = p;
                if (!s->type || (skip && s->type == P_STEPS)) continue;
                pb = pi_run(&c, s);
                if (pb > 127u) { prev = k; continue; }
                pb = pi_reg(&c, s, k, pb);
                if (pr < NPIC) own_note[pr][k][st] = (uint8_t)pb;
                switch (slot_u8_live(s, DP_LINK, s->link % L_PN, 0, L_PN - 1u)) {
                case L_ADD: p = clamp_note((int32_t)p + (int32_t)pb - (int32_t)pi_base(s)); break;
                case L_ALT: if (h % 2u) p = pb; break;
                case L_PICK: {                          /* B chooses which of the written notes */
                    uint8_t list[MAXSTEP];
                    uint32_t n = note_list_n(tr, list);
                    if (n) p = list[(pb + 120u - pi_base(s) % 120u) % n];
                    break;
                }
                default:                                /* FLIP: B rewrites A's note at this step, over time */
                    if (!preview && chance(slot_u8_live(s, DP_AMOUNT, s->amount, 0, 100))) PI[prev]->notes[c.st] = (uint8_t)pb;
                    if (!preview && s->cross && chance(slot_u8_live(s, DP_AMOUNT, s->amount, 0, 100))) s->notes[c.st] = (uint8_t)before;
                    break;
                }
                if (p != before) chg_by = BY(KIND_PI, s->type);
                prev = k;
            }
        } else {
            if (t >= NTRACK) written = p = tr->note[st] <= 127u ? tr->note[st] : 48u;   /* a lane: its step's tune (C3: as set) */
            else written = p = rnote <= 127u ? rnote : 48u;   /* (a drum's own note, MAPS ALL; else C3) */
        }
        c.st = st;
#ifndef RECESS
        if (up && !c.nextra) p = key_steps(p, up);
#endif
        if (c.nextra && c.extra_of <= 127u)             /* a chord: its other notes, moved as its own was */
            for (k = 0; k < c.nextra; k++) c.extra[k] = (uint8_t)clamp_note((int32_t)c.extra[k] + (int32_t)p - (int32_t)c.extra_of);
    }
    if (first && !r) c.dropped = written;
    if (r) {                                            /* the note, with its step's own */
        note_t nt;
        uint32_t at0 = (tr->late[st] > 24u ? 24u : tr->late[st]) + (nudge > 24u ? 24u : nudge), v0;
        nt.pitch = (uint8_t)p; nt.vel = a.vel; nt.gate = (uint8_t)(a.gate * 3u);
        nt.flags = (uint8_t)((tr->flags[st] & ST_ACCENT ? N_ACCENT : 0u) | (tr->flags[st] & ST_SLIDE ? N_SLIDE : 0u));
        nt.at = (uint16_t)(at0 + (a.late > 47u ? 47u : a.late));
        nt.lockc = tr->lockc[st]; nt.lockd = tr->lockd[st];
        v0 = nt.vel;
        if (c.pvel) nt.vel = (uint8_t)(1u + v0 * c.pvel / 101u);   /* (SHEPARD: its own note, as loud as its place) */
        o->n.n = 1; o->n.nt[0] = nt;
        for (k = 0; k < c.nextra && k < 4u; k++) {
            nt.pitch = c.extra[k]; nt.flags = (uint8_t)(nt.flags | N_POLY);
            nt.vel = c.xvel[k] ? (uint8_t)(1u + v0 * c.xvel[k] / 101u) : o->n.nt[0].vel;
            o->n.nt[o->n.n++] = nt;
        }
        for (k = 0; k < a.nmore && k < 3u && o->n.n < MAXN; k++) {   /* BOUNCE, TUPLET: more hits in the step */
            note_t m = o->n.nt[0];
            m.at = (uint16_t)(at0 + (a.more_at[k] > 47u ? 47u : a.more_at[k]));
            m.vel = a.more_vel[k] ? a.more_vel[k] : m.vel;
            m.flags = (uint8_t)(m.flags & ~(N_SLIDE | N_ACCENT));
            if (m.gate > 12u) m.gate = 12u;
            o->n.nt[o->n.n++] = m;
        }
    }

#ifndef RECESS
    if (sect_line == LI_SPARSE && t < NTRACK && sect_who >> t & 1u) {   /* every other note (they still count), held longer */
        if (h & 1u) { o->n.n = 0; r = 0; first = 0; }
        else for (k = 0; k < o->n.n; k++) o->n.nt[k].gate = (uint8_t)(o->n.nt[k].gate > 127u ? 255u : o->n.nt[k].gate * 2u);
    }
#endif
    /* FX, in their order (the order FX have acted) */
    for (k = 0; k < NFX; k++) {
        slot_t *s = FX[k];
        uint32_t had = o->n.n, before = had ? o->n.nt[0].pitch : REST;
        if (!s->type || !on[k] || (!had && !fx_on_rests(s->type))) continue;
        fx_note(&c, s, k, &o->n);
        if (pr < NPIC) {
            fx_from[pr][k][st] = (uint8_t)before;
            fx_to[pr][k][st] = (uint8_t)(o->n.n ? o->n.nt[0].pitch : REST);
            fx_did[pr][k][st] = (uint8_t)(had && !o->n.n ? FD_DROPPED : !had && o->n.n ? FD_ADDED : o->n.n > had ? FD_MORE
                                         : had && o->n.nt[0].pitch != before ? FD_CHANGED : FD_SAME);
        }
        if (had && !o->n.n) { drop_by = BY(KIND_FX, s->type); c.dropped = before; }
        else if (!had && o->n.n) add_by = BY(KIND_FX, s->type);
        else if (had && o->n.n && o->n.nt[0].pitch != before) chg_by = BY(KIND_FX, s->type);
    }

#ifdef RECESS
    if (o->n.n && t < NTRACK) {                         /* the track's KEY: the last word on pitch */
        uint32_t pcs = lock_pcs(t), was = lock_was(t), sp = trk_spice[t] > 100u ? 100u : trk_spice[t];
#else
    if (o->n.n && (t < NTRACK ? t != kit_track() : LANE_SYNTH(t - NTRACK))) {   /* the track's KEY: the last word on pitch (a
                                                         * synth lane: the LANES track's) */
        uint32_t kt = t < NTRACK ? t : kit_track(), pcs = lock_pcs(kt), was = lock_was(kt), sp = trk_spice[kt % NTRACK] > 100u ? 100u : trk_spice[kt % NTRACK];
#endif
        for (k = 0; pcs && k < o->n.n; k++) {
            uint32_t q = o->n.nt[k].pitch;
            if (pcs >> (q % 12u) & 1u) continue;
            if (sp && st % 4u && (preview ? sp >= 50u : chance(sp))) continue;   /* SPICE: off the beat, it may stay */
            o->n.nt[k].pitch = (uint8_t)lock_note(q, pcs, was);
            if (!k) chg_by = BY_KEY;
        }
    }
#ifdef RECESS
    if (o->n.n && t >= NTRACK && IS_NOTES(lanes[(t - NTRACK) % NLANE].snd[D_DRUM])) {   /* BASS, VOX: GLO > KEY */
        uint32_t pcs = pcs_of(set.key_root % 12u, set.mood % NSCALE);
        for (k = 0; pcs != 0xFFFu && k < o->n.n; k++) o->n.nt[k].pitch = (uint8_t)lock_note(o->n.nt[k].pitch, pcs, 0);
    }
#endif
    if (o->n.n && !preview) {                           /* HOME > PERFORM: BURST, INVERT; the set's TRANSPOSE */
        int32_t tr8 = (int32_t)(set.transpose > 127u ? 64u : set.transpose) - 64;
#ifndef RECESS
        if (TR(t)->snd[S_ENGINE] == E_DRUMS) { if (t < NTRACK) tr8 = 0; }   /* (a kit's notes are its drums) */
        else tr8 += sect_key;                           /* the section's KEY */
#endif
        if (perf & 1u << PF_BURST && o->n.n * 3u <= MAXN) {
            uint32_t m = o->n.n, j;
            for (k = 0; k < m; k++)
                for (j = 1; j < 3u; j++) {
                    note_t nt = o->n.nt[k];
                    nt.at = (uint16_t)(nt.at + j * 16u); nt.gate = 10u; nt.flags &= (uint8_t)~N_SLIDE;
                    o->n.nt[o->n.n++] = nt;
                }
            for (k = 0; k < m; k++) o->n.nt[k].gate = 10u;
        }
        for (k = 0; k < o->n.n; k++) {
            int32_t q = o->n.nt[k].pitch;
            if (perf & 1u << PF_INVERT) q = 120 - q;
            o->n.nt[k].pitch = (uint8_t)clamp_note(q + tr8);
        }
    }
    if (!o->n.n) {                                      /* what the screens show */
        if (first || drop_by) { o->d.kind = K_DROPPED; o->d.written = (uint8_t)(first ? written : c.dropped); o->d.by = (uint8_t)drop_by; }
        return;
    }
    o->d.played = o->n.nt[0].pitch;
    if (first) {
        o->d.written = (uint8_t)written;
        o->d.kind = o->n.nt[0].pitch != written ? K_CHANGED : K_WRITTEN;
        o->d.by = (uint8_t)(o->d.kind == K_CHANGED ? chg_by : 0u);
    } else { o->d.kind = K_ADDED; o->d.by = (uint8_t)add_by; }
}

void rhythm_preview(uint32_t t, uint32_t k, uint8_t *out, uint32_t n)
{
    uint32_t i;
    ctx_t c;
    slot_t *s = slot_of(t % NSEQ, KIND_RH, k % NRH);
    c.t = t % NSEQ; c.tr = TR(c.t); c.len = track_len(c.t); c.preview = 1; c.h = 0; c.pass = 0; c.dropped = REST; c.last = 60;
    for (i = 0; i < n; i++) { c.pos = c.st = i % MAXSTEP; out[i] = k < NRH && s->type ? rh_run(&c, s).hit : 0u; }
}

void seq_preview(void)
{
    uint32_t t, st;
    static step_out_t o;
    for (t = 0; t < NSEQ; t++) {
        uint32_t h = 0, len = track_len(t);
        for (st = 0; st < MAXSTEP; st++) { disp_t d = {REST, REST, K_NONE, 0}; disp[t][st] = d; }
        for (st = 0; st < len; st++) {
            run_step(t, st, h, 0, 1, &o);
            disp[t][o.st] = o.d;
            h += o.hit;
        }
    }
}

/* ---- the scheduler: notes at their time, to the voices (render) ---- */
#define NEV 192u
typedef struct {                                        /* out: DEST_* bits */
    uint8_t t, pitch, vel, flags, lockc, lockd, st, out;
#ifdef OSS_TEST
    uint16_t pass;                                      /* (the pass that made it: the tests only; 16 bytes without) */
#endif
    int32_t due, gate;
} ev_t;
static ev_t evq[NEV];
static uint32_t nev;

static uint32_t sched_pass;                             /* (the pass of the step being scheduled: the tests) */
#ifdef RECESS
static uint32_t tick_at;                                /* (RECESS: the step's tick, samples into the sequencer's slice) */
#endif
#ifdef RECESS
#define SCHED_INL
#define TRIG_COLD
#else                                                   /* (OLDSCHOOL: a step's own note scheduled as before, in place; the
                                                         * conditions and retrigs, rare, out of the way) */
#define SCHED_INL inline __attribute__((always_inline))
#define TRIG_COLD __attribute__((noinline))
#endif
static SCHED_INL void schedule(uint32_t t, const note_t *nt, float step_samples, uint32_t out)
{
    ev_t e;
    if (nev >= NEV) return;                             /* (full: this note is dropped) */
    last_vel[t % NSEQ] = nt->vel; last_gate[t % NSEQ] = nt->gate;
    e.st = pos[t % NSEQ];                               /* (the step that made it: its locks, the tests) */
#ifdef OSS_TEST
    e.pass = (uint16_t)sched_pass;
#endif
    e.t = (uint8_t)t; e.out = (uint8_t)out; e.pitch = nt->pitch; e.vel = nt->vel; e.flags = nt->flags; e.lockc = nt->lockc; e.lockd = nt->lockd;
    e.due = (int32_t)((float)nt->at * step_samples * (1.0f / (float)TICKS));
#ifdef RECESS
    e.due += (int32_t)tick_at;                          /* (from where in the slice its step's tick fell: on its own sample) */
#endif
    e.gate = (int32_t)((float)(nt->gate ? nt->gate : 1u) * step_samples * (1.0f / (float)TICKS));
    if (e.gate < 64) e.gate = 64;
    evq[nev++] = e;
}

#ifdef OSS_TEST
heard_t heard_log[NHEARD_LOG];
volatile uint32_t heard_n, seq_samples;
#endif
static void events(uint32_t n)
{
#ifdef OSS_TEST
    seq_samples += n;
#endif
    uint32_t i = 0;
    midi_block(n);                                      /* (the notes out that end now, before any begins) */
    while (i < nev) {
        ev_t *e = &evq[i];
        e->due -= (int32_t)n;
#ifdef RECESS
        if (e->due >= 0) { i++; continue; }             /* (due within this slice: from its own sample in it) */
        voice_at_in((uint32_t)((int32_t)n + e->due > 0 ? (int32_t)n + e->due : 0));
#else
        if (e->due > 0) { i++; continue; }
#endif
#ifndef RECESS
        if (e->t >= NTRACK && LANE_HELD(e->t - NTRACK) && running) { e->gate = 44100 * 60; e->flags |= N_SLIDE; }   /* (HOLD: tied on) */
#endif
        if (e->out & DEST_MIDI) midi_note(e->t, e->pitch, e->vel, e->gate, e->flags);
        if (!(e->out & DEST_VOICE)) { evq[i] = evq[--nev]; continue; }
#ifdef RECESS
        rcs_ev_step = e->st;                            /* (its step's locks) */
        voice_note(e->t, e->pitch, e->vel, e->gate, e->flags, e->lockc, e->lockd);
        rcs_ev_step = 0xFFu;
#else
        sx_ev_step = e->t < NTRACK ? e->st : 0xFFu;     /* (a track's step: its locks) */
        voice_note(e->t, e->pitch, e->vel, e->gate, e->flags, e->lockc, e->lockd);
        sx_ev_step = 0xFFu;
#endif
#ifdef OSS_TEST
        {   /* what each voice was given, and when */
            heard_t *g = &heard_log[heard_n % NHEARD_LOG];
            g->t = e->t; g->pitch = e->pitch; g->vel = e->vel; g->st = e->st; g->pass = e->pass; g->gate = e->gate; g->at = seq_samples;
            heard_n = heard_n + 1u;
        }
#endif
        evq[i] = evq[--nev];
    }
#ifdef RECESS
    voice_at_in(0);
#endif
}

/* ---- the clock (render) ---- */
static float acc, since, step_n = 5512.5f, mclk;
static uint32_t tick_n, hits_of[NSEQ];
static uint32_t stp[NSEQ], pass_of[NSEQ];              /* the step each track (and lane) is at, and its pass */
static uint32_t jump_seen;
static uint8_t cur_len[NSEQ], cur_div[NSEQ], set_len[NSEQ];   /* length and divider for this pass */
static volatile uint32_t req_start, req_stop, req_cont; /* the main loop's requests, counted */
static uint32_t seen_start, seen_stop, seen_cont;
static volatile uint32_t usb_epoch;
static uint32_t usb_epoch_seen;
/* following MIDI clock: a flywheel. Each pulse comes stamped with when it came in (fm1-dock's midi_rt_when: to 0.5 ms,
 * a render or not; an older dock: as the render or the main loop got to it, up to a block or more late; late, never
 * early), handed over before the render it falls in. The tempo: a straight line through the last 96 pulses' stamps
 * (least squares, then again through those on or before it); where the pulses are: that line moved down onto the
 * earliest of them (the tenth earliest: the sender's own jitter), so the late ones don't pull it. The sequencer runs
 * CLK_LAT ms behind that (and NUDGE), so even its first step lands where the pulses say: two FM-1s on one clock begin
 * and stay together. A little faster when behind, slower when ahead; far off (a jump), straight there. A tempo change
 * (3 pulses in a row off the line) starts a new line there, and the clock stopping (3 of its gaps) too; one that runs
 * on while stopped (a box that sends it always) keeps its line through START. A step every 6 pulses, each on its own
 * sample (RECESS). */
#define NPULSE 128u
#define FW_N 96u                                        /* (pulses in the line: 4 beats) */
#define FW_PASS 2u                                      /* (the line's passes) */
#define CLK_LAT 12.0f                                   /* ms behind the pulses: a block and a render, the latest one's seen */
static volatile uint32_t pl_n, pl_base, pl_from, pl_stop, pl_t[NPULSE];   /* pulses, and their times (ticks); START's (the
                                                         *  next is step 0's); where the line begins; STOP's */
static float fw_x, fw_pp, fw_b, fw_m, fw_w;             /* where it is (pulses since START), samples a pulse; the line: ticks
                                                         *  a pulse, the newest's place (from its stamp), the spread above it */
static uint32_t fw_early, fw_late, fw_snap, fw_sync;    /* (pulses in a row off the line: before it, after all the rest;
                                                         *  a new line: straight to where it says; PLAY on a running clock) */
static uint32_t fw_step, fw_on, fw_fit;                 /* the next step (at pulse 6 x), the first pulse came, the pulses
                                                         * the line has */
static uint32_t seq_now;                                /* (this slice's time, in ticks, as render maps the audio's clock) */
void seq_time(uint32_t t) { seq_now = t; }

static uint32_t live_u(uint32_t dest, int32_t v, int32_t lo, int32_t hi)
{
    v += live_off(dest);
    return (uint32_t)(v < lo ? lo : v > hi ? hi : v);
}
static float base_len(void) { return 2646000.0f / (float)live_u(0x3000u, set.tempo, 40, 240) / 4.0f; }
float seq_sixteenth(void) { return base_len(); }
float seq_since(void) { return running ? since : 0.0f; }
uint32_t seq_pass(uint32_t t) { return pass_of[t % NSEQ]; }
uint32_t seq_hits(uint32_t t) { return hits_of[t % NSEQ]; }
uint32_t seq_where(uint32_t t) { return pass_of[t % NSEQ] * track_len(t % NSEQ) + stp[t % NSEQ]; }
uint32_t seq_bar(void) { return eng_tick / 16u; }
static float beat_ph;                                   /* HEARTBEAT: the tempo breathes, over 8 bars */
static float breath(void)                               /* HEARTBEAT now: a sine (Bhaskara's), up to 8% either way */
{
    float x, y;
    if (!set.heartbeat || MV_STILL(MV_HEART)) return 1.0f;
    x = beat_ph < 0.5f ? beat_ph * 2.0f : (beat_ph - 0.5f) * 2.0f; y = 16.0f * x * (1.0f - x) / (5.0f - 4.0f * x * (1.0f - x));
    return 1.0f + (beat_ph < 0.5f ? y : -y) * (float)(set.heartbeat > 100u ? 100u : set.heartbeat) * 0.0008f;
}
static float step_len(void)                             /* samples per 16th at the tempo (and swing), as played */
{
    float sw = (float)live_u(0x3001u, set.swing > 50u ? 50 : set.swing, 0, 50) * 0.006f;
    return ((tick_n & 1u) ? base_len() * (1.0f - sw) : base_len() * (1.0f + sw)) * breath() * link_rate();
}

/* MIDI clock out (its own clock, CLOCK OUT): 12 to each pair of 16ths, evenly (a swung pair's length is a straight
 * one's: the clock stays straight, a receiver swings by its own), from where the pair began; what a pair has left
 * when the next begins goes then, so it never drifts from the steps */
static float clk_ph, clk_per;
static uint32_t clk_left;
static int clock_out(void) { return !set.clock && midi_cfg.clock_out; }
static void clock_pair(float ph)                        /* an even 16th is about to play, ph samples ago */
{
    if (!clock_out()) { clk_left = 0; return; }
    while (clk_left) { midi_rt(0xF8u); clk_left--; }
    clk_left = 12u; clk_ph = ph; clk_per = base_len() * breath() * (1.0f / 6.0f);
}
static void clock_due(void)
{
    if (!clock_out()) { clk_left = 0; return; }
    while (clk_left && clk_ph >= (float)(12u - clk_left) * clk_per) { midi_rt(0xF8u); clk_left--; }
}
static void take_len(uint32_t t)                        /* length and divider for the pass starting now */
{
    set_len[t] = TR(t)->len;
    cur_len[t] = (uint8_t)live_u(0x2000u | t << 4, (int32_t)track_len(t), 1, MAXSTEP);
    cur_div[t] = (uint8_t)div_code(live_u(0x2001u | t << 4, (int32_t)div_pos(TR(t)->div), 0, DIV_N - 1u));   /* (moved by its
                                                         * places on the knob: 1/4 .. 8) */
}
float seq_clock(void) { return mclk; }

static void pass_begins(uint32_t t, uint32_t pass)      /* a track's pass begins: its modules hear of it */
{
    track_t *tr = TR(t);
    ctx_t c;
    uint32_t kind, i;
    c.t = t; c.pos = c.st = 0; c.h = hits_of[t]; c.pass = pass; c.preview = 0; c.tr = tr; c.len = track_len(t);
    c.dropped = REST; c.last = last_pitch[t];
    for (i = 0; i < NFX; i++) { const slot_t *f = slot_of(t, KIND_FX, i); fx_pass_on[t][i] = (uint8_t)chance(slot_u8_live(f, DP_CHANCE, f->chance, 0, 100)); }
    for (kind = 0; kind < 3u; kind++)
        for (i = 0; i < stack_size(kind); i++) {
            slot_t *s = slot_of(t, kind, i);
            if (s->type) slot_pass(&c, kind, s);
        }
}

static const slot_t *speed_now(uint32_t t, uint32_t pass, uint32_t *num, uint32_t *den)   /* its SPEED this pass (1/1:
                                                         * none, and 0) */
{
    slot_t *FX[NFX];
    int on[NFX];
    uint32_t k;
    *num = *den = 1u;
    for (k = 0; k < NFX; k++) FX[k] = slot_of(t, KIND_FX, k);
    fx_active(FX, t, pass, 0, on);
    for (k = 0; k < NFX; k++) if (FX[k]->type == F_SPEED && on[k] && speed_ratio(FX[k], num, den)) return FX[k];
    return 0;
}

static int listens(uint32_t t)                          /* a module of it hears another track (FOLLOW...) */
{
    uint32_t kind, i;
    for (kind = 0; kind < 3u; kind++)
        for (i = 0; i < stack_size(kind); i++) if (mod_hears(kind, slot_of(t, kind, i)->type)) return 1;
    return 0;
}

/* a step's condition, as it plays: FILL, FIRST (the lane's first pass since PLAY or its pattern came in), PREVIOUS
 * (the last condition this lane met or not), NEIGHBOUR (the lane above's; lane 1's: lane 16's), A:B (pass A of B).
 * OLDSCHOOL: a track's, the same (NEIGHBOUR: the track above's; track 1's: the last track's) */
static uint8_t lcond[NSEQ];
static TRIG_COLD int cond_ok(uint32_t t, uint32_t c, uint32_t pass)
{
    uint32_t r;
    if (c == CD_PREV || c == CD_NOTPREV) return (lcond[t] != 0) == (c == CD_PREV);
#ifdef RECESS
    if (c == CD_NEIGH || c == CD_NOTNEIGH) return (lcond[t > NTRACK ? t - 1u : NSEQ - 1u] != 0) == (c == CD_NEIGH);
#else
    if (c == CD_NEIGH || c == CD_NOTNEIGH) return (lcond[t ? t - 1u : (set.ntracks ? set.ntracks - 1u : 0u) % NTRACK] != 0) == (c == CD_NEIGH);
#endif
    if (c >= CD_AB) {
        uint32_t k = c - CD_AB, b = 2u;
        while (k >= b) { k -= b; b++; }
        r = pass % b == k;
    } else r = c == CD_FILL ? FILLING != 0 : c == CD_NOTFILL ? !FILLING : c == CD_FIRST ? pass == 0u : c == CD_NOTFIRST ? pass != 0u : 1u;
    lcond[t] = (uint8_t)r;
    return (int)r;
}
const uint8_t RT_RATE[8] = {96, 64, 48, 32, 24, 16, 12, 8};
const char *const RT_NAME[8] = {"1/8", "1/12", "1/16", "1/24", "1/32", "1/48", "1/64", "1/96"};
static TRIG_COLD void retrig(uint32_t t, uint32_t st, const note_t *nt, uint32_t div, uint32_t per, float step_samples, uint32_t out)   /* a step's
                                                         * retrigs (its step: div / per 16ths) */
{
#ifdef RECESS
    const lane_t *ln = &lanes[(t - NTRACK) % NLANE];
    uint32_t rt = ln->rtrig[st % MAXSTEP], n = rt & 7u, j;
    int32_t fade = (int8_t)ln->rfade[st % MAXSTEP];
#else
    uint32_t rt = stx[t % NTRACK].rtrig[st % MAXSTEP], n = rt & 7u, j;
    int32_t fade = (int8_t)stx[t % NTRACK].rfade[st % MAXSTEP];
#endif
    for (j = 1; j <= n; j++) {
        note_t r = *nt;
        int32_t v = (int32_t)nt->vel * (100 + fade * (int32_t)j / (int32_t)n) / 100;
        r.at = (uint16_t)(nt->at + j * RT_RATE[(rt >> 3) & 7u] * (per ? per : 1u) / (div ? div : 1u));
        r.vel = (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
        r.gate = 2u;
        schedule(t, &r, step_samples, out);
    }
}
char *cond_name(uint32_t c, char *b)
{
    static const char *const N[CD_AB] = {"NONE", "FILL", "NOT FILL", "FIRST", "NOT FIRST", "PREVIOUS", "NOT PREVIOUS",
                                         "NEIGHBOUR", "NOT NEIGHBOUR"};
    char *p = b;
    if (c < CD_AB) { const char *s = N[c]; while (*s) *p++ = *s++; *p = 0; return p; }
    {
        uint32_t k = (c - CD_AB) % 35u, n = 2u;
        while (k >= n) { k -= n; n++; }
        *p++ = (char)('1' + k); *p++ = ':'; *p++ = (char)('0' + n); *p = 0;
    }
    return p;
}

static step_out_t tt_o;
static void step_play(uint32_t t, uint32_t k, uint32_t len, uint32_t pass, uint32_t off, float sl, uint32_t div, uint32_t per,
                      uint32_t *said)           /* a step of t's that plays now (off: 48ths of a step on), sl samples a step */
{
    step_out_t *o = &tt_o;
    uint32_t i, out, kit = kit_track(), loud = 0;       /* (loud: a roll, the track muted or not) */
    run_step(t, k % len, hits_of[t], pass, 0, o);
#ifdef RECESS
    if (t >= NTRACK && o->n.n && lanes[t - NTRACK].cond[o->st % MAXSTEP] && !cond_ok(t, lanes[t - NTRACK].cond[o->st % MAXSTEP], pass)) {
        o->n.n = 0; o->hit = 0; o->d.kind = K_DROPPED;  /* (its condition not met: not this time) */
    }
#else
    if (t < NTRACK && o->n.n && stx[t].cond[o->st % MAXSTEP] && !cond_ok(t, stx[t].cond[o->st % MAXSTEP], pass)) {
        o->n.n = 0; o->hit = 0; o->d.kind = K_DROPPED;  /* (its condition not met: not this time) */
    }
#endif
#ifndef RECESS
    if (se_now) loud = song_step(t, &o->n);             /* (the song: the entry's ENDING) */
#endif
    pos[t] = (uint8_t)o->st;                            /* (PATH...: the step that plays, where it is) */
    disp[t][o->st] = o->d;
    hits_of[t] += o->hit;
    if (!o->n.n) return;
#ifdef RECESS
    if (rec_skip[t] && rec_skip[t] - 1u == k % len) { rec_skip[t] = 0; return; }   /* (played as it was recorded) */
#endif
    last_pitch[t] = o->n.nt[0].pitch;
    if (t < NHR && !*said) {
        heard[t][tick_n % NHEARD] = o->n.nt[0].pitch;  /* (muted or not: others may follow it) */
        heard_vel[t] = o->n.nt[0].vel; heard_acc[t] = (uint8_t)(o->n.nt[0].flags & N_ACCENT);
        heard_cnt[t]++; *said = 1u;
    }
#ifdef RECESS
    if (t >= NTRACK) mod_hit(t - NTRACK, o->n.nt[0].vel, o->n.nt[0].pitch);   /* (RECESS: by lane) */
#else
    mod_hit(t < NTRACK ? t : kit, o->n.nt[0].vel, o->n.nt[0].pitch);   /* (a lane's hit: the LANES track played) */
#endif
    if (!(out = out_of(t)) || (!loud && live_u(0x2002u | t << 4, TR(t)->mute != 0, 0, 1))) return;   /* (a lane: its machine's OUTPUT too) */
    if (t >= NTRACK && live_u(0x2002u | kit << 4, tracks[kit % NTRACK].mute != 0, 0, 1)) return;
    sched_pass = pass;
    for (i = 0; i < o->n.n; i++)
        if (!(o->n.nt[i].flags & N_MUTE)) {             /* (HOCKET: not its turn, heard but not played) */
            note_t nt = o->n.nt[i];
            nt.at = (uint16_t)(nt.at + off);
            schedule(t, &nt, sl, out);
#ifdef RECESS
            if (t >= NTRACK) retrig(t, o->st, &nt, div, per, sl, out);
#else
            if (t < NTRACK && stx[t].rtrig[o->st % MAXSTEP] & 7u) retrig(t, o->st, &nt, div, per, sl, out);
#endif
        }
}

#ifndef RECESS
/* DRIFT: a lane a little slow or fast, off the clock: it plays each step where it falls, carried from tick to tick (its
 * pitch with it, as tape: oss_voice.c). Fine near 0, wide out; PLAY (and JUMP) brings every lane back together */
int8_t lane_drift[NLANE];
int32_t drift_live(uint32_t l) { return MV_STILL(MV_DRIFT) ? 0 : lane_drift[l % NLANE]; }
uint16_t mv_off;                                        /* (HOME > MOVING: the rows held still) */
static const uint8_t DRIFT_PCT[DRIFT_N + 1] = {0, 1, 2, 3, 4, 6, 8, 10, 15, 20, 30, 40, 60, 80, 100, 150, 200};   /* (1/20 %) */
static float drem[NLANE];                               /* how far its next step is, in its steps (0: this tick) */
static uint8_t dwas[NLANE];                             /* (it drifted last tick) */
uint32_t drift_pct(int32_t d) { return DRIFT_PCT[d < 0 ? (-d > DRIFT_N ? DRIFT_N : -d) : (d > DRIFT_N ? DRIFT_N : d)]; }
float drift_speed(uint32_t l)
{
    int32_t d = drift_live(l);
    float m = (float)drift_pct(d) * (1.0f / 2000.0f);
    return d < 0 ? 1.0f - m : 1.0f + m;
}
static void drift_tick(uint32_t t, float last, uint32_t *said)
{
    uint32_t l = (t - NTRACK) % NLANE, tk = 1u, per = 1u, st, pass;
    float adv;
    if (cur_div[t] & 0x80u) div_ratio(cur_div[t], &tk, &per);
    else tk = cur_div[t] < 1u ? 1u : cur_div[t];
    if (!dwas[l]) {                                     /* (it starts to drift: its next step where the clock had it) */
        dwas[l] = 1u;
        drem[l] = (float)((tk - tick_n % tk) % tk) * (float)per / (float)tk;
    }
    if (!stack_used(t, KIND_RH)) return;
    adv = drift_speed(l) * (float)per / (float)tk;      /* (its steps a tick) */
    while (drem[l] < adv) {
        uint32_t len = cur_len[t] ? cur_len[t] : 1u;
        st = stp[t] % MAXSTEP;
        pass = pass_of[t];
        if (st == 0u) pass_begins(t, pass);
        step_play(t, st, len, pass, (uint32_t)(drem[l] * 48.0f + 0.5f), last / adv, tk, per, said);   /* (off: 48ths of its step) */
        drem[l] += 1.0f;
        if (++stp[t] >= cur_len[t]) { stp[t] = 0; pass_of[t]++; take_len(t); }
    }
    drem[l] -= adv;
}
static void drift_top(void) { uint32_t l; for (l = 0; l < NLANE; l++) { drem[l] = 0.0f; dwas[l] = (uint8_t)(drift_live(l) != 0); } }
#endif

static void track_tick(uint32_t t, float last)
{
    track_t *tr = TR(t);
    uint32_t div, st, pass, said = 0;
    if (t < NHR) heard[t][tick_n % NHEARD] = REST;
    if (tr->len != set_len[t]) {                        /* the steps knob turned: now, not at the next pass */
        take_len(t);
        if (stp[t] >= cur_len[t]) stp[t] = 0;
    }
#ifndef RECESS
    if (t >= NTRACK) {
        if (drift_live(t - NTRACK)) { drift_tick(t, last, &said); return; }
        dwas[(t - NTRACK) % NLANE] = 0;                 /* (back on the clock: on its next tick of the DIVIDER) */
    }
#endif
#ifndef RECESS
    if (sect_half) {                                    /* the section at HALF speed: every other step from its first, each twice
                                                         * as long; its count goes on underneath, so FULL again is in place */
        uint32_t tk = 1u, per = 1u, j, len, at;
        if (cur_div[t] & 0x80u) div_ratio(cur_div[t], &tk, &per); else tk = cur_div[t] < 1u ? 1u : cur_div[t];
        if (!stack_used(t, KIND_RH) || tick_n % tk) return;
        for (j = 0; j < per; j++) {
            len = cur_len[t] ? cur_len[t] : 1u;
            at = (tick_n / tk - sect_t0 / tk) * per + j;
            if (tick_n >= sect_t0 && !(at & 1u)) {
                at /= 2u;
                if (at % len == 0u) pass_begins(t, at / len);
                step_play(t, at % len, len, at / len, 48u * j, last * (float)tk * 2.0f / (float)per, tk, per, &said);
            }
            if (++stp[t] >= cur_len[t]) { stp[t] = 0; pass_of[t]++; take_len(t); }
        }
        return;
    }
#endif
    if (cur_div[t] & 0x80u) {                           /* DIVIDER under 1: per steps a tick (or two), each at its place */
        uint32_t tk, per, j, len;
        div_ratio(cur_div[t], &tk, &per);
        if (!stack_used(t, KIND_RH) || tick_n % tk) return;
        for (j = 0; j < per; j++) {
            len = cur_len[t] ? cur_len[t] : 1u;
            st = stp[t] % MAXSTEP;
            pass = pass_of[t];
            if (st == 0u) pass_begins(t, pass);
            step_play(t, st, len, pass, 48u * j, last * (float)tk / (float)per, tk, per, &said);
            if (++stp[t] >= cur_len[t]) { stp[t] = 0; pass_of[t]++; take_len(t); }
        }
        return;
    }
    div = cur_div[t] < 1u ? 1u : cur_div[t];
    if (!stack_used(t, KIND_RH) || tick_n % div) return;
    {
        uint32_t num = 1u, den = 1u, k, k1, len = cur_len[t] ? cur_len[t] : 1u;
        st = stp[t] % MAXSTEP;
        pass = pass_of[t];
        if (st == 0u) pass_begins(t, pass);
        const slot_t *sp = speed_now(t, pass, &num, &den);   /* SPEED: this step plays steps k..k1-1, each at its place */
        if (sp) {                                       /* FOR: only the bar's first beats at its speed */
            int32_t fo = slot_live(sp, KIND_FX, 1);
            if (fo > 0 && (tick_n % 16u) / 4u >= (uint32_t)fo) { num = den = 1u; sp = 0; }
        }
        k = (st * num + den - 1u) / den; k1 = ((st + 1u) * num + den - 1u) / den;
        for (; k < k1; k++) {
            uint32_t off = 48u * (k * den - st * num) / den, kk = k;   /* (in 48ths of a played step: den/num of a step) */
            if (sp) {                                   /* OFFSET: steps on into the track; REVERSE: from its end */
                kk += (uint32_t)slot_live(sp, KIND_FX, 2);
                if (slot_live(sp, KIND_FX, 3)) kk = len - 1u - kk % len;
            }
            step_play(t, kk, len, pass, off, last * (float)div * (float)den / (float)num, div, 1u, &said);
        }
        if (++stp[t] >= cur_len[t]) { stp[t] = 0; pass_of[t]++; take_len(t); }
    }
}

#ifndef RECESS
volatile uint8_t mq_set, mq_seen;
#endif
static void tick(void)
{
    uint32_t t, n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, l[NTRACK], kit = kit_track();
    float last = since > 0.0f && set.clock ? since : step_len();
    since = 0.0f;
    if (set.clock) step_n = last;
    eng_tick = tick_n;
#ifndef RECESS
    song_tick(tick_n);
    if (tick_n % 16u == 0u && (mq_set ^ mq_seen)) {     /* a bar begins: the lanes' mutes asked for (HOME > LANES) */
        uint8_t m = (uint8_t)(mq_set ^ mq_seen);
        for (t = 0; t < NLANE; t++) if (m >> t & 1u) lanes[t].mute = (uint8_t)!lanes[t].mute;
        mq_seen = (uint8_t)(mq_seen ^ m);
    }
#endif
    if (tick_n && tick_n % 16u == 0u) {                 /* a bar begins: the key may walk */
        uint32_t bars = WALK_BARS[set.walk % 5u];
        if (bars && (tick_n / 16u) % bars == 0u && !MV_STILL(MV_WALK)) {
            uint32_t r = key_now, m = mood_now, hr = set.key_root % 12u, hm = set.mood % NSCALE;
            key_walk_to(&r, &m, set.walk_dir % WD_N, hr, hm, rnd());
            walk_off = (uint8_t)((r + 12u - hr) % 12u);
            walk_mood = (uint8_t)(m == hm ? 0xFFu : m);
        }
    }
    key_now_set();
#ifdef RECESS
    rcs_tick = tick_n;
    pat_tick(tick_n % 16u == 0u, tick_n == 0u);         /* (a pattern queued: in, before the lanes play) */
    if (tick_n % 16u == 0u) bar_begins();
#endif
    if (perf_jump != jump_seen) {                       /* JUMP: every track to its first step */
        jump_seen = perf_jump;
        for (t = 0; t < NSEQ; t++) stp[t] = 0;
#ifndef RECESS
        drift_top();
#endif
    }
    if (tick_n % 16u == 0u) {                           /* WEATHER: a slow drift, a new heading each bar */
        static int32_t head;
        head += (int32_t)(rnd() % 41u) - 20;
        head = head < -100 ? -100 : head > 100 ? 100 : head;
        weather_now = head;
    }
    {
        int32_t w = MV_STILL(MV_WEATHER) ? 0 : weather_now * (int32_t)(set.weather > 100u ? 100u : set.weather) / 100;
        energy_now = set.energy + w; steer_now = set.steer + w / 2;
        energy_now = energy_now < -100 ? -100 : energy_now > 100 ? 100 : energy_now;
        steer_now = steer_now < -100 ? -100 : steer_now > 100 ? 100 : steer_now;
    }
    beat_ph += 1.0f / 128.0f;                           /* (8 bars a breath) */
    if (beat_ph >= 1.0f) beat_ph -= 1.0f;
    chords_tick(tick_n);
    if (chord_mask != chord_last) { chord_was = chord_last; chord_last = chord_mask; }
    for (t = 0; t < n; t++) l[t] = (uint32_t)listens(t);
#ifndef RECESS
    for (t = 0; t < n; t++) if (l[t]) heard[t][tick_n % NHEARD] = REST;   /* (a listener not yet played: quiet, to another) */
#endif
    for (t = 0; t < n; t++) if (!l[t] && t != kit) track_tick(t, last);   /* those that only speak first, */
    for (t = 0; t < n; t++) if (l[t] && t != kit) track_tick(t, last);    /* then those that listen: they hear this 16th */
    if (kit < n) for (t = NTRACK; t < NSEQ; t++) track_tick(t, last);       /* the drum machine: its lanes, not its own stacks */
    for (t = 0; t < NTRACK; t++) if (t >= n || t == kit) heard[t][tick_n % NHEARD] = REST;
    tick_n++;
}

static void restart(void)
{
    uint32_t t;
    tick_n = 0;
    for (t = 0; t < NSEQ; t++) {
        uint32_t i;
        stp[t] = 0; pass_of[t] = 0; hits_of[t] = 0; take_len(t);
        if (t < NHR) { for (i = 0; i < NHEARD; i++) heard[t][i] = REST; heard_cnt[t] = 0; }
    }
#ifndef RECESS
    drift_top();                                        /* (PLAY: the drifted lanes together again) */
    sect_t0 = 0;                                        /* (HALF: from the top) */
#endif
    mods_reset();
    walk_off = 0; walk_mood = 0xFFu; was_on = 0;
    key_now = last_root = (uint8_t)(set.key_root % 12u);
    mood_now = last_mood = (uint8_t)(set.mood % NSCALE);
    acc = 0.0f;
    since = 0.0f;
}

static void fw_line(uint32_t was, uint32_t N)           /* the pulses' line (a new pulse: render; was: the last line's) */
{
    uint32_t n, j, i, k, pass;
    float r[FW_N], my, mx, b = 0.0f, lo = 1e30f, hi = -1e30f;
    if (was > pl_from && was - pl_from >= 24u && was < N && fw_b > 0.0f) {   /* the new pulses against the line so far: */
        uint32_t a = was - 1u;                          /* 3 in a row 1 ms before it, or 1 ms after the latest of its 96 */
        for (j = was; j < N; j++) {                     /* (a tempo change): it starts again where they left it. A line
                                                         * through 4 beats took 2 s to follow 120 to 140 BPM, the steps
                                                         * up to 24 ms late meanwhile */
            float d = (float)(int32_t)(pl_t[j % NPULSE] - pl_t[a % NPULSE]) - fw_m - fw_b * (float)(j - a);
            fw_early = d < -24000.0f ? fw_early + 1u : 0u;
            fw_late = d > fw_w + 24000.0f ? fw_late + 1u : 0u;
            if (fw_early >= 3u || fw_late >= 3u) { pl_from = j - 3u; fw_early = fw_late = 0; fw_snap = 1u; break; }
        }
    }
    n = N - pl_from < FW_N ? N - pl_from : FW_N;
    if (n < 2u) { fw_b = step_len() / 6.0f * (24000000.0f / 44100.0f); fw_m = 0.0f; return; }
    {
        uint32_t last = pl_t[(N - 1u) % NPULSE];
        for (j = 0; j < n; j++) r[j] = (float)(int32_t)(pl_t[(N - n + j) % NPULSE] - last);   /* (ticks, from the newest) */
    }
    for (pass = 0; pass < FW_PASS; pass++) {            /* a line through them all, then again through those on or
                                                         * before it: a pulse comes late (the sender, the cable, a
                                                         * render that hid it), never early, so the earlier ones say
                                                         * where the line is. The first pulses late, a line through all
                                                         * of them ran ~2% fast for a bar, and the steps ~2 ms early */
        float sx = 0.0f, sy = 0.0f, sxy = 0.0f, sxx = 0.0f, c = 0.0f, b0 = b, y0 = lo;
        if (pass && n < 12u) break;                     /* (a few: all of them) */
        for (j = 0; j < n; j++) if (!pass || r[j] <= y0 + b0 * (float)j) { sx += (float)j; sy += r[j]; c += 1.0f; }
        if (c < 2.0f || (pass && c * 3.0f < (float)n)) break;
        mx = sx / c; my = sy / c;
        for (j = 0; j < n; j++) if (!pass || r[j] <= y0 + b0 * (float)j) { float x = (float)j - mx; sxy += x * (r[j] - my); sxx += x * x; }
        if (sxx <= 0.0f || (pass && sxy <= 0.0f)) break;
        b = sxy / sxx; lo = my - b * mx;
    }
    for (j = 0; j < n; j++) { r[j] -= b * ((float)j - (float)(n - 1u)); if (r[j] > hi) hi = r[j]; }   /* (each one's lateness, but for a constant) */
    k = n / 10u;
    for (i = 0; i <= k; i++) {                          /* (the k-th earliest) */
        uint32_t m = i;
        float t;
        for (j = i + 1u; j < n; j++) if (r[j] < r[m]) m = j;
        t = r[i]; r[i] = r[m]; r[m] = t;
    }
    fw_b = b; fw_m = r[k]; fw_w = hi - r[k];
}
static void flywheel(uint32_t n)
{
    uint32_t N = pl_n;
    float tgt, ahead, rate, x0;
    if (N == pl_base) return;                           /* (waiting for the first pulse) */
    if (N != fw_fit) { fw_line(fw_fit, N); fw_fit = N; }
    fw_pp = fw_b * (44100.0f / 24000000.0f);
    if (fw_pp < 100.0f || fw_pp > 100000.0f) { fw_pp = step_len() / 6.0f; fw_b = fw_pp * (24000000.0f / 44100.0f); fw_m = 0.0f; }   /* (nonsense) */
    ahead = ((float)(int32_t)(seq_now - pl_t[(N - 1u) % NPULSE]) - fw_m) / fw_b;   /* (pulses since the newest truly came) */
    tgt = (float)(N - 1u - pl_base) + (ahead > 1.5f ? 1.5f : ahead) - (CLK_LAT + (float)midi_cfg.nudge) * 24000.0f / fw_b;
    if (!fw_on || fw_sync) {                            /* (PLAY or CONTINUE on a clock that ran on: on its next step; the
                                                         *  steps it passed stopped weren't all played at once) */
        fw_on = 1u; fw_x = tgt;
        if (fw_sync) { fw_sync = 0; fw_step = tgt > 0.0f ? (uint32_t)(tgt / 6.0f) + 1u : 0u; }
    }
    x0 = fw_x;
    {
        float err = tgt - x0, r = 1.0f + err / 6.0f;    /* (behind: faster; ahead: slower; eased over a step's pulses) */
        if (err > 6.0f || err < -6.0f || fw_snap) { x0 = fw_x = tgt; err = 0.0f; fw_snap = 0; r = 1.0f; }
        rate = (r < 0.25f ? 0.25f : r > 1.75f ? 1.75f : r) / fw_pp;
    }
    while (x0 + rate * (float)n + 0.0001f >= (float)(6u * fw_step)) {   /* (each step on its sample in these) */
#ifdef RECESS
        float at = ((float)(6u * fw_step) - x0) / rate;
        tick_at = at <= 0.0f ? 0u : at >= (float)n ? n - 1u : (uint32_t)at;
#endif
        fw_step++;
        if (!(tick_n & 1u)) link_pair(tick_n / 2u, 0.0f);
        tick();
#ifdef RECESS
        tick_at = 0;
#endif
    }
    fw_x = x0 + rate * (float)n;
}

void seq_advance(uint32_t n)
{
    if (req_start != seen_start) {
        float off = 0.0f;
        uint32_t bp = (uint32_t)(beat_ph * 128.0f + 0.5f) & 127u;
        if (!midi_cfg.link || link_start(n, &off, &bp)) {   /* (LINK: at the leader's time) */
            seen_start = req_start;
            if (running) midi_all_off();
            restart();
            running = 1u;
            clk_left = 0;
            if (clock_out()) midi_rt(0xFAu);            /* START, then the first pulse with the first step */
            if (midi_cfg.link) beat_ph = (float)bp / 128.0f;   /* (the follower: the leader's breath) */
            if (!set.clock) {
                if (midi_cfg.link) acc = step_len() - off;   /* (the first step below, off samples into these) */
                else { clock_pair(0.0f); tick(); }
            } else fw_sync = 1u;
        }
    }
    if (req_stop != seen_stop) {
        seen_stop = req_stop;
        link_stopped();
        if (running && clock_out()) midi_rt(0xFCu);
        running = 0u;
        nev = 0;
        clk_left = 0;
        voice_all_off();
        midi_all_off();
    }
    if (req_cont != seen_cont) { seen_cont = req_cont; running = 1u; if (set.clock) fw_sync = 1u; }
#ifdef RECESS
    pat_block();
#endif
    if (set.clock && usb_epoch != usb_epoch_seen) {     /* MIDI start: from the top, the next pulse is step 0 */
        usb_epoch_seen = usb_epoch;
        fw_on = 0; fw_step = 0; fw_x = 0.0f; fw_fit = 0;
        restart();
        running = 1u;
    }
    if (running) {
        since += (float)n;
        if (!set.clock) {
            acc += (float)n;
            clk_ph += (float)n;
            for (;;) {
                float len = step_len();
                if (acc < len) break;
                acc -= len;
                if (!(tick_n & 1u)) { clock_pair(acc); link_pair(tick_n / 2u, (float)n - acc); }
#ifdef RECESS
                tick_at = (float)n - acc > 0.0f ? (uint32_t)((float)n - acc) : 0u;
                tick();
                tick_at = 0;
#else
                tick();
#endif
            }
            clock_due();
        } else flywheel(n);
    }
    events(n);
    /* the clock synced modulators follow: 16ths since PLAY; stopped, it runs on at the tempo */
    if (running && tick_n) {
        float f = set.clock ? since / step_n : acc / step_len();
        mclk = (float)(tick_n - 1u) + (f > 0.999f ? 0.999f : f);
    } else {
        mclk += (float)n / base_len();
        if (mclk > 1048576.0f) mclk -= 1048576.0f;
    }
}

void seq_play(void) { if (!link_play()) req_start = req_start + 1u; }
void seq_play_now(void) { req_start = req_start + 1u; }
void seq_shift(float samples) { acc += samples; }

#ifdef RECESS
void seq_lanes_top(void)
{
    uint32_t t;
    for (t = NTRACK; t < NSEQ; t++) { stp[t] = 0; pass_of[t] = 0; }
}

uint32_t seq_rec_step(uint32_t t, uint32_t *ahead)      /* (render's counts, read as they are: a step off at worst) */
{
    uint32_t len = cur_len[t % NSEQ] ? cur_len[t % NSEQ] : 1u, div, per;
    float sl = set.clock ? step_n : step_len(), el;
    div_ratio(cur_div[t % NSEQ], &div, &per);          /* (under 1: the ticks its steps come in; near enough) */
    *ahead = 0;
    if (!running || !tick_n) return stp[t % NSEQ] % len;
    el = (float)((tick_n - 1u) % div) * sl + since;     /* (since the lane's last step) */
    if (el * 2.0f >= (float)div * sl) { *ahead = 1u; return stp[t % NSEQ] % len; }
    return (stp[t % NSEQ] + len - 1u) % len;
}
#endif
void seq_stop(void) { if (!link_stop()) req_stop = req_stop + 1u; }
void seq_stop_now(void) { req_stop = req_stop + 1u; }

static uint32_t pl_gap(uint32_t n, uint32_t at)        /* the clock stopped since the last pulse (3 of its gaps, 30 ms at
                                                         * the least: a clock jumps a few ms): a new line from here */
{
    int32_t g, was;
    if (n - pl_from < 2u) return n == pl_from || (int32_t)(at - pl_t[(n - 1u) % NPULSE]) > 4800000;
    g = (int32_t)(at - pl_t[(n - 1u) % NPULSE]); was = (int32_t)(pl_t[(n - 1u) % NPULSE] - pl_t[(n - 2u) % NPULSE]);
    return g > 720000 && g > 3 * was;
}
void seq_midi_rt(uint32_t st)                           /* render, before it (HB_F_MIDI_RT); an older dock: the main loop */
{
    uint32_t at = HB_HOST_HAS(H, midi_rt_when) && H->midi_rt_when ? H->midi_rt_when() : 0u, n = pl_n;
    if (!set.clock) return;
    if (!at) at = H->ticks();
    switch (st) {
    case 0xFAu:
    case 0xFBu:                                         /* a new line, but for a clock that ran on while stopped (a box
                                                         * that sends it always): its line goes on, the first step on it */
        if (running || n - pl_stop < 2u || pl_gap(n, at)) pl_from = n;
        if (st == 0xFAu) { pl_base = n; usb_epoch = usb_epoch + 1u; } else req_cont = req_cont + 1u;
        break;
    case 0xFCu: pl_stop = n; req_stop = req_stop + 1u; break;
    case 0xF8u:                                         /* (when it came in; an older dock: now) */
        if (pl_gap(n, at)) pl_from = n;
        pl_t[n % NPULSE] = at; pl_n = n + 1u;           /* (its time first, then the count) */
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
    switch (i < mi->np ? KI_FMT(&mi->p[i]) : F_NUM) {
    case F_NOTE: return note_name((uint32_t)v, b);
    case F_SIGNED: if (v > 0) { *b = '+'; put_num(b + 1, v); } else put_num(b, v); return b;
    case F_ROOT: put_str(b, ROOT_NAME[(uint32_t)v % 12u]); return b;
    case F_SCALE_N: put_str(b, SCALE_NAME[(uint32_t)v < 10u ? (uint32_t)v : 0]); return b;
    case F_PCT: { char *e = put_num(b, v); e[0] = '%'; e[1] = 0; return b; }
    case F_PMODE: put_str(b, v ? "LIST" : "STEP"); return b;
    case F_LIST: put_str(b, mi->p[i].list ? mi->p[i].list[v - mi->p[i].lo] : "?"); return b;
    case F_TRACKN: put_num(b, v + 1); return b;
    case F_OFFON: put_str(b, v ? "ON" : "OFF"); return b;
    case F_STEP48: { char *e = put_num(b, v * 100 / 48); e[0] = '%'; e[1] = 0; return b; }
    case F_MODSRC: return mod_name((uint32_t)v % NMOD, b);
    case F_CCSRC: {
        static const char *const CS[4] = {"VELOCITY", "NOTE", "VALUES", "RANDOM"};
        if (v < 4) { put_str(b, CS[v]); return b; }
        return mod_name((uint32_t)(v - 4) % NMOD, b);
    }
    case F_CHAN: if (v) put_num(b, v); else put_str(b, "TRACK'S"); return b;
    case F_ALL0: if (v) put_num(b, v); else put_str(b, "ALL"); return b;
    case F_OFF0: if (v) put_num(b, v); else put_str(b, "OFF"); return b;
    case F_NEVER0: if (v) put_num(b, v); else put_str(b, "NEVER"); return b;
    default: put_num(b, v); return b;
    }
}

/* ---- the set: settings, modulation, scenes and the song in the first flash bank, each track in one of its own (and
 * with it a lane of the drum machine and an eighth of the kit's pool) ----
 * Sets saved by the version before load too: OSQ7 (before the drum machine: a track's slots came before its steps);
 * what it lacks starts as new. (OSQ4-6, the first versions', no longer: any set saved since is OSQ7 or OSQ8.) */
#define SET_MAGIC 0x3851534Fu                           /* "OSQ8": the drum machine */
#define OSQ7 0x3751534Fu
#ifndef RECESS
#undef SET_MAGIC
#define SET_MAGIC 0x3951534Fu                           /* "OSQ9": eleven sections */
#define OSQ8 0x3851534Fu
#endif
#define HEAD_TAIL song_t song[NSONG]; \
    uint8_t fx[32], gen[32], midi[16], sver[16], keys[64], spare[96]
/* fx: the shared effects' settings; fx[30] how many; fx[31] FX_MARK: there. gen: GENERATE and FREE; gen[31] FX_MARK: there.
 * midi: GLO > MIDI: the channels, the drums', CLOCK OUT; [15] FX_MARK: there. sver: the sounds' format: [15] FX_MARK, envelopes
 * to 30 s (else: to 8). keys: each track's KEY [0-7], SPICE [8-15], LIVE KEYS [16-23], (to OSQ8) each scene's KEYs [24-55]; [63]
 * FX_MARK: there (and 14 moods: SCALE's THE KEY and THE CHORD after them). spare: room to grow without another version */
#ifdef RECESS
typedef struct {
    uint32_t magic; struct oss_set set; modl_t mods[NMOD]; route_t routes[NROUTE];
    scene_t scenes[NSCENE]; HEAD_TAIL;
} head_t;
#else                                                   /* (OSQ9: the eleven sections and their pool; OSQ7, OSQ8: four scenes, whole) */
typedef struct { uint8_t used, mute[NTRACK], p[NTRACK][NSLOT][8], snd[NTRACK][NS]; } scene8_t;
typedef struct {
    uint32_t magic; struct oss_set set; modl_t mods[NMOD]; route_t routes[NROUTE];
    scene8_t scenes[4]; HEAD_TAIL;
} head8_t;
typedef struct { uint8_t used, kit, mute, lmute, b[NTRACK]; } scene9_t;   /* (a scene_t's start; the rest: head's keys) */
typedef struct {
    uint32_t magic; struct oss_set set; modl_t mods[NMOD]; route_t routes[NROUTE];
    scene9_t scenes[NSCENE]; scb_t scb[NSCB]; HEAD_TAIL;
} head_t;
typedef char head_fits[sizeof(head_t) <= HB_BANK_MAX && offsetof(head_t, song) >= sizeof(head8_t) ? 1 : -1];   /* (an old one's
                                                         * tail moves past its scenes) */
#endif
#define FX_MARK 0xF1u
#define LANES_MARK 0xA5u
typedef char gen_fits[sizeof(gen_t) <= 31u ? 1 : -1];
typedef char midi_fits[sizeof(struct oss_midi) <= 15u ? 1 : -1];
typedef struct {                                        /* a track as OSQ7 kept it: its slots before its steps */
    uint8_t len, div, dest, mute, snd[NS];
    slot_t rh[NRH], pi[NPI], fx[NFX];
    uint8_t note[MAXSTEP], vel[MAXSTEP], gate[MAXSTEP], flags[MAXSTEP], miss[MAXSTEP], late[MAXSTEP], lockc[MAXSTEP], lockd[MAXSTEP];
    uint8_t xtra[NRH + NPI + NFX][4];
} track7_t;
#define KPER (NKIT / NLANE)                             /* the pool slots kept with each track */
typedef struct {                                        /* lane t, its places, pool slots KPER t.., the kit's scenes of them */
    lane_t lane;
    uint8_t map[NSLOT];
    slot_t slot[KPER];
    uint8_t smute[4], ssnd[4][KSND], sp[4][KPER][8];    /* (OLDSCHOOL, from OSQ9: the pool's four, its mutes in the head) */
} kitpart_t;
typedef struct { track_t tr; kitpart_t kp; } bank8_t;
/* your own sounds: 48 slots, 6 kept after each track (with the set, but not part of it: a set's save keeps them) */
#define MPER (NMINE / 8u)                               /* (8 banks: RECESS keeps your sounds where OLDSCHOOL does) */
#define MINE_USED 0xA5u
typedef struct { uint8_t used[MPER], from[MPER], snd[MPER][NS]; } mine_t;   /* from: the factory sound's number + 1, 0 none */
typedef struct { track_t tr; kitpart_t kp; mine_t mine; } bank9_t;
/* MORPH's OTHERs: each slot's (when it was saved), and the track's own */
typedef struct { uint8_t ohow[MPER], osnd[MPER][NS], thow, tsnd[NS]; } morph_t;
typedef struct { track_t tr; kitpart_t kp; mine_t mine; morph_t mo; } bank10_t;
/* your own modules and chains (OLDSCHOOL): 2 modules and a chain kept after each track, like your sounds (a set's save
 * keeps them) */
#ifdef RECESS                                           /* (RECESS: its banks are its sets'; none here) */
typedef bank10_t bank11_t;
#define HAS_MINE(n) ((n) == (int)sizeof(bank9_t) || (n) == (int)sizeof(bank10_t))
#define HAS_MORPH(n) ((n) == (int)sizeof(bank10_t))
#define OWN_BLANK() ((void)0)
#define BANK_SAVE(i, n) ((void)(n), H->bank_save_n((i), &tb.m11, sizeof tb.m11))
#define SX_DONE 0
#else
#define OPER (NOWNM / 8u)
#define OWN_USED 0x5Au
typedef struct { uint8_t used, kind, x[4]; slot_t s; } ownm_t;   /* a module: its kind, its FEEL (xtra), the slot */
typedef struct { uint8_t used, x[NSLOT][4]; slot_t s[NSLOT]; } ownc_t;   /* a chain: every slot, as a track's */
typedef struct { ownm_t m[OPER]; ownc_t c; } own_t;
typedef struct { track_t tr; kitpart_t kp; mine_t mine; morph_t mo; own_t own; } bank11_t;
/* and after it, the track's steps' extras (oss_stepx.c): how many records, then each (step, what, value), the bank full */
#define NREC ((HB_BANK_MAX - sizeof(bank11_t) - 2u) / 3u)
typedef struct { bank11_t b; uint8_t xn[2]; uint8_t x[NREC][3]; } bank12_t;
uint32_t sx_cap = NREC;
#define HAS_MINE(n) ((n) == (int)sizeof(bank9_t) || (n) == (int)sizeof(bank10_t) || (n) == (int)sizeof(bank11_t) || (n) == (int)sizeof(bank12_t))
#define HAS_MORPH(n) ((n) == (int)sizeof(bank10_t) || (n) == (int)sizeof(bank11_t) || (n) == (int)sizeof(bank12_t))
#define HAS_OWN(n) ((n) == (int)sizeof(bank11_t) || (n) == (int)sizeof(bank12_t))
#define HAS_SX(n) ((n) == (int)sizeof(bank12_t))
#define SX_KEEP(n) ((void)(HAS_SX(n) ? 0 : (tb.m12.xn[0] = tb.m12.xn[1] = 0)))   /* (an older bank: none, as new) */
#define BANK_SAVE(i, n) (SX_KEEP(n), H->bank_save_n((i), &tb.m12, sizeof tb.m12))   /* (a bank written back: its extras kept) */
#define SX_DONE ((int)sizeof(bank12_t))                 /* (bank_ready's: kept already) */
#define OWN_BLANK() do { uint32_t q_; for (q_ = 0; q_ < OPER; q_++) tb.m11.own.m[q_].used = 0; tb.m11.own.c.used = 0; } while (0)
#endif
uint8_t other_snd[NTRACK][NS], other_how[NTRACK];
typedef char other_sized[sizeof other_snd == NTRACK * NS ? 1 : -1];
/* one scratch for what saving, loading and the undo need, as they never run at once (main loop): the head, a
 * track's bank and a track as read; or the undo's two */
static union {
#ifdef RECESS
    struct { head_t h; union { bank8_t n; bank9_t m9; bank10_t m10; bank11_t m11; track7_t n7; } tb; track_t tbuf; } io;
#else
    struct { head_t h; union { bank8_t n; bank9_t m9; bank10_t m10; bank11_t m11; bank12_t m12; track7_t n7; } tb; track_t tbuf; } io;
#endif
    struct { keep_t tmp; track_t put; } un;
} scr;
#define head (scr.io)
#define tb (scr.io.tb)
#define tbuf (scr.io.tbuf)
static keep_t *undo_spare(void) { return &scr.un.tmp; }
static track_t *put_spare(void) { return &scr.un.put; }
static int tb_n;                                        /* (what the last load_track read) */
static int sound_ok(const uint8_t *snd);
static modl_t lmods[NMOD];
static route_t lroutes[NROUTE];
static struct oss_set lset;
#ifndef RECESS                                          /* (RECESS keeps its sets its own way: recess/rcs_pat.c) */
typedef char track_sizes_differ[sizeof(track7_t) == sizeof(track_t) && sizeof(bank12_t) <= HB_BANK_MAX && NREC >= NTLK ? 1 : -1];
#endif

static void copy(void *d, const void *s, uint32_t n)
{
    uint8_t *a = d;
    const uint8_t *b = s;
    while (n--) *a++ = *b++;
}

/* changed since the last save or load: a sum of what a save keeps (not the modules' own memory, RANDOM's notes and the
 * like, which change as it plays), taken once a second at most; the header marks it */
static uint32_t sum_saved, sum_now, sum_at = 0x80000000u;
static uint32_t fnv(uint32_t h, const void *p, uint32_t n) { const uint8_t *b = (const uint8_t *)p; while (n--) h = (h ^ *b++) * 16777619u; return h; }
static uint32_t set_sum(void)
{
    uint32_t h = 2166136261u, t, k;
    for (t = 0; t < NTRACK; t++) {
        h = fnv(h, &tracks[t], (uint32_t)offsetof(track_t, rh));
        for (k = 0; k < NRH; k++) h = fnv(h, &tracks[t].rh[k], (uint32_t)offsetof(slot_t, bits));
        for (k = 0; k < NPI; k++) h = fnv(h, &tracks[t].pi[k], (uint32_t)offsetof(slot_t, bits));
        for (k = 0; k < NFX; k++) h = fnv(h, &tracks[t].fx[k], (uint32_t)offsetof(slot_t, bits));
    }
    for (k = 0; k < NKIT; k++) h = fnv(h, &kit_slot[k], (uint32_t)offsetof(slot_t, bits));
    h = fnv(h, lanes, sizeof lanes); h = fnv(h, lane_slot, sizeof lane_slot);
    h = fnv(h, &set, sizeof set); h = fnv(h, mods, sizeof mods); h = fnv(h, routes, sizeof routes);
#ifdef RECESS
    h = fnv(h, scenes, sizeof scenes); h = fnv(h, kscenes, sizeof kscenes); h = fnv(h, scene_lock, sizeof scene_lock);
#else
    h = fnv(h, scenes, NSCENE * sizeof scenes[0]); h = fnv(h, scb, sizeof scb); h = fnv(h, kscb, sizeof kscb);
#endif
    h = fnv(h, song, sizeof song);
    h = fnv(h, &gen, sizeof gen); h = fnv(h, fxs, sizeof fxs); h = fnv(h, &midi_cfg, sizeof midi_cfg);
    h = fnv(h, trk_lock, sizeof trk_lock); h = fnv(h, trk_spice, sizeof trk_spice); h = fnv(h, trk_live, sizeof trk_live);
#ifndef RECESS
    h = fnv(h, lane_drift, sizeof lane_drift); h = fnv(h, wr_raw, sizeof wr_raw); h = fnv(h, stx, sizeof stx);
    h = fnv(h, &gen_tracks, 1); h = fnv(h, &gen_mine, 1); h = fnv(h, &mv_off, 2);
    h = fnv(h, song_end, sizeof song_end);
#endif
    return h;
}
uint32_t seq_unsaved(uint32_t now)
{
    if (now - sum_at >= 1000u) { sum_now = set_sum(); sum_at = now; }
    return sum_now != sum_saved;
}
static void sum_take(void) { sum_saved = sum_now = set_sum(); }   /* (saved or loaded: as it is now) */

int seq_save(void)
{
    uint32_t t, i, k, sc;
    int n;
    if (!HB_HOST_HAS(H, bank_save_n)) return -1;
    head.h.magic = SET_MAGIC;
    head.h.set = set;
    copy(head.h.mods, mods, sizeof mods);
    copy(head.h.routes, routes, sizeof routes);
#ifdef RECESS
    copy(head.h.scenes, scenes, sizeof head.h.scenes);
#else
    for (i = 0; i < NSCENE; i++) copy(&head.h.scenes[i], &scenes[i], sizeof head.h.scenes[i]);
#endif
#ifndef RECESS
    copy(head.h.scb, scb, sizeof scb);
#endif
    copy(head.h.song, song, sizeof song);
    for (i = 0; i < sizeof head.h.spare; i++) head.h.spare[i] = 0;
#ifndef RECESS
    for (i = 0; i < NLANE; i++) head.h.spare[i] = (uint8_t)lane_drift[i];   /* (DRIFT: a set from before it, 0s) */
    _Static_assert(sizeof head.h.spare >= 8u + 9u * NTRACK, "SEQ > WRITE's settings need the room");
    wr_pack(head.h.spare + 8);                          /* (SEQ > WRITE's, 72 bytes: a set from before it, 0s) */
    head.h.spare[80] = (uint8_t)(16u + gen_tracks);     /* (GENERATE's TRACKS; 0 and 1: its BEAT, in a set from before) */
    head.h.spare[81] = (uint8_t)(gen_built < GS_N ? gen_built + 1u : 0u);   /* (the style that built it) */
    head.h.spare[82] = gen_mine;                        /* (the sounds you picked: ENDLESS keeps them) */
    head.h.spare[83] = dice_snd;                        /* (HOME > DICE's SOUND) */
    head.h.spare[84] = (uint8_t)((gen_change + 3u) % AUTO_N);   /* (AMBIENT's CHANGE: 0, 16 bars as before) */
    head.h.spare[85] = (uint8_t)mv_off; head.h.spare[86] = (uint8_t)(mv_off >> 8);   /* (HOME > MOVING: the rows held still) */
    head.h.spare[87] = (uint8_t)(scene_live < NSCENE ? scene_live + 1u : 0u);   /* (the scene it is as saved) */
    for (i = 0; i < NSONG; i++) head.h.spare[88u + i / 2u] |= (uint8_t)((song_end[i] & 15u) << (i & 1u ? 4 : 0));   /* (each entry's ENDING) */
#endif
    for (i = 0; i < sizeof head.h.midi; i++) head.h.midi[i] = 0;
    copy(head.h.midi, &midi_cfg, sizeof midi_cfg);
    head.h.midi[15] = FX_MARK;
    for (i = 0; i < sizeof head.h.sver; i++) head.h.sver[i] = 0;
    head.h.sver[0] = 1u; head.h.sver[15] = FX_MARK;
    for (i = 0; i < sizeof head.h.keys; i++) head.h.keys[i] = 0;
    for (t = 0; t < NTRACK; t++) {
        head.h.keys[t] = trk_lock[t]; head.h.keys[8u + t] = trk_spice[t]; head.h.keys[16u + t] = trk_live[t];
#ifdef RECESS
        for (sc = 0; sc < NSCENE; sc++) head.h.keys[24u + sc * NTRACK + t] = scene_lock[sc][t];
#endif
    }
#ifndef RECESS
    for (i = 0; i < NSCENE; i++) {                      /* (each section's LINES, SPEED and KEY, a byte: 0 in a set from before) */
        const scene_t *q = &scenes[i];
        head.h.keys[24u + i] = (uint8_t)((q->line % LI_N) | (q->half ? 4u : 0u) | (uint32_t)(q->key < 0 ? SECT_KEY - q->key : q->key) << 3);
    }
#endif
    head.h.keys[63] = FX_MARK;
    head.h.keys[62] = LANES_MARK;                       /* (LANES: each lane's engine and HOLD, as kept) */
    for (i = 0; i < sizeof head.h.fx; i++) head.h.fx[i] = i < X_N ? fxs[i] : 0u;
    head.h.fx[30] = X_N; head.h.fx[31] = FX_MARK;
    copy(head.h.gen, &gen, sizeof gen);
    for (i = sizeof gen; i < sizeof head.h.gen; i++) head.h.gen[i] = 0;
    head.h.gen[31] = FX_MARK;
    if (H->bank_save(&head.h, sizeof head.h) < 0) return -1;
    for (t = 0; t < NTRACK; t++) {
        kitpart_t *kp = &tb.n.kp;
        n = H->bank_load_n(t + 1u, &tb, sizeof tb);     /* (your own sounds there: kept) */
        if (!HAS_MINE(n)) for (i = 0; i < MPER; i++) tb.m9.mine.used[i] = 0;
        if (!HAS_MORPH(n)) for (i = 0; i < MPER; i++) tb.m10.mo.ohow[i] = 0;
#ifndef RECESS
        if (!HAS_OWN(n)) OWN_BLANK();
#endif
        tb.m10.mo.thow = other_how[t];
        copy(tb.m10.mo.tsnd, other_snd[t], NS);
        copy(&tb.n.tr, &tracks[t], sizeof(track_t));
        copy(&kp->lane, &lanes[t], sizeof(lane_t));
        copy(kp->map, lane_slot[t], NSLOT);
        for (k = 0; k < KPER; k++) {
            copy(&kp->slot[k], &kit_slot[t * KPER + k], sizeof(slot_t));
            if (kit_own[t * KPER + k] == 0xFFu) kp->slot[k].type = 0;
        }
        for (sc = 0; sc < 4u; sc++) {
#ifdef RECESS
            const kscene_t *ks = &kscenes[sc];
            kp->smute[sc] = ks->mute[t];
#else
            const kscb_t *ks = &kscb[sc];
            kp->smute[sc] = 0;
#endif
            copy(kp->ssnd[sc], ks->snd[t], KSND);
            for (k = 0; k < KPER; k++) copy(kp->sp[sc][k], ks->p[t * KPER + k], 8);
        }
#ifndef RECESS
        {                                               /* its steps' extras, after it */
            uint32_t xn = sx_pack(t, &tb.m12.x[0][0], NREC);
            tb.m12.xn[0] = (uint8_t)xn; tb.m12.xn[1] = (uint8_t)(xn >> 8);
        }
        if (H->bank_save_n(t + 1u, &tb.m12, sizeof tb.m12) < 0) return -1;
#else
        if (H->bank_save_n(t + 1u, &tb.m11, sizeof tb.m11) < 0) return -1;
#endif
    }
    sum_take();
    return 0;
}

#if defined OSS_TEST && !defined RECESS
uint32_t seq_old_head(uint8_t *bank, uint32_t magic, const uint8_t *from, uint32_t gens)   /* (the tests) a saved first bank as OSQ8 or OSQ7
                                                         * had it, its four scenes from these sections; its size */
{
    static head_t h;
    static head8_t o;
    uint32_t i, t, k;
    copy(&h, bank, sizeof h);
    copy(&o, &h, offsetof(head8_t, scenes));
    copy(o.song, h.song, sizeof h - offsetof(head_t, song));
    o.magic = magic;
    for (i = 0; i < 4u; i++) {
        const scene9_t *c = &h.scenes[from[i]];
        o.scenes[i].used = c->used;
        for (t = 0; t < NTRACK && c->used; t++) {
            const scb_t *b = &h.scb[c->b[t]];
            o.scenes[i].mute[t] = c->mute >> t & 1u;
            copy(o.scenes[i].p[t], b->p, sizeof b->p); copy(o.scenes[i].snd[t], b->snd, NS);
            o.keys[24u + i * NTRACK + t] = b->lock;
        }
    }
    for (i = 0; i < NSONG; i++) { for (k = 0; k < 4u && from[k] != o.song[i].scene; k++) {} o.song[i].scene = (uint8_t)k; }
    o.set.scene_a = 0; o.set.scene_b = 1;
    o.spare[81] = (uint8_t)gens; o.spare[87] = 0;
    copy(bank, &o, sizeof o);
    return sizeof o;
}
#endif

static int snd_bytes_ok(const uint8_t *snd)            /* every knob 0-127; PRESET to 255 (the factory's 80th sound on: 128-255) */
{
    uint32_t i;
    for (i = 0; i < NS; i++) if (snd[i] > 127u && i != S_PRESET) return 0;
    return 1;
}
static int track_ok(const track_t *tr)
{
    uint32_t i;
    if (!snd_bytes_ok(tr->snd)) return 0;
    if (tr->snd[S_ENGINE] >= E_N) return 0;
    for (i = 0; i < NRH; i++) if (tr->rh[i].type >= R_NTYPES) return 0;
    for (i = 0; i < NPI; i++) if (tr->pi[i].type >= P_NTYPES) return 0;
    for (i = 0; i < NFX; i++) if (tr->fx[i].type >= F_NTYPES) return 0;
    return 1;
}
static int kit_ok(const kitpart_t *kp)
{
    uint32_t i;
    if (!snd_bytes_ok(kp->lane.snd)) return 0;
    for (i = 0; i < NSLOT; i++) if (kp->map[i] > NKIT) return 0;
    for (i = 0; i < KPER; i++)                          /* (its kind is its owner's: checked as it's taken; any kind's types: an
                                                         * FX past the 32nd, ACCENTS, SPEED..., a set once refused) */
        if (kp->slot[i].type >= (uint32_t)F_NTYPES && kp->slot[i].type >= (uint32_t)R_NTYPES && kp->slot[i].type >= (uint32_t)P_NTYPES) return 0;
    return 1;
}

static int load_track(uint32_t t, uint32_t ver)         /* into tbuf, whole (an older one: as near as it goes); its kit part
                                                         * stays in tb (OSQ8) */
{
    int n = H->bank_load_n(t + 1u, &tb, sizeof tb);
    uint32_t i;
    uint8_t *x = &tbuf.xtra[0][0];
    tb_n = n;
    if (ver >= 8) {
        if ((n != (int)sizeof(bank8_t) && !HAS_MINE(n)) || !kit_ok(&tb.n.kp)) return 0;
        copy(&tbuf, &tb.n.tr, sizeof tbuf);
        return track_ok(&tbuf);
    }
    for (i = 0; i < sizeof tbuf.xtra; i++) x[i] = 0;
    if (n == (int)sizeof(track7_t) || n == (int)(sizeof(track7_t) - sizeof tb.n7.xtra)) {   /* (before the shared knobs: none) */
        tbuf.len = tb.n7.len; tbuf.div = tb.n7.div; tbuf.dest = tb.n7.dest; tbuf.mute = tb.n7.mute;
        copy(tbuf.snd, tb.n7.snd, NS);
        copy(tbuf.rh, tb.n7.rh, sizeof tbuf.rh); copy(tbuf.pi, tb.n7.pi, sizeof tbuf.pi); copy(tbuf.fx, tb.n7.fx, sizeof tbuf.fx);
        copy(tbuf.note, tb.n7.note, 8u * MAXSTEP);      /* (note .. lockd: in a row in both) */
        if (n == (int)sizeof(track7_t)) copy(tbuf.xtra, tb.n7.xtra, sizeof tbuf.xtra);
        return track_ok(&tbuf);
    }
    return 0;
}
typedef char steps_in_a_row[offsetof(track_t, lockd) - offsetof(track_t, note) == 7u * MAXSTEP
                            && offsetof(track7_t, lockd) - offsetof(track7_t, note) == 7u * MAXSTEP ? 1 : -1];

static void set_defaults(struct oss_set *s)
{
    s->tempo = 120u; s->clock = 0; s->view = VIEW_ROLL; s->swing = 0; s->ntracks = 4u;
    s->key_root = 0; s->mood = 2; s->walk = 0; s->walk_dir = 0; s->energy = 0; s->steer = 0;
    s->weather = 0; s->heartbeat = 0; s->transpose = 64u; s->keys_mode = 0;
    s->oracle_every = 0; s->oracle_deck = 0; s->scene_a = SC_A; s->scene_b = SC_B; s->fade = 0; s->song_on = 0;
    s->spare[0] = s->spare[1] = s->spare[2] = s->spare[3] = 0;
}

void kit_blank(void)                             /* no drum machine: every lane as new, the pool free */
{
    uint32_t l, i;
    set.spare[0] = 0;
    for (l = 0; l < NLANE; l++) for (i = 0; i < NSLOT; i++) lane_slot[l][i] = 0;
    for (i = 0; i < NKIT; i++) { static const slot_t none; kit_slot[i].type = 0; kit_slot[i] = none; kit_own[i] = 0xFFu; }
#ifdef RECESS
    mut_clear();                                        /* (the mutants' sounds: as new) */
#endif
    for (l = 0; l < NLANE; l++) {
        track_t *tr = TR(NTRACK + l);
        uint32_t s;
        tr->len = 16u; tr->div = 1u; tr->dest = DEST_BOTH; tr->mute = 0;   /* (what the drum machine's track sends) */
#ifndef RECESS
        lane_drift[l] = 0;
#endif
        kit_sound(0, l, tr->snd);
        for (s = 0; s < MAXSTEP; s++) step_blank(tr, s);
        for (i = 0; i < NSLOT; i++) tr->xtra[i][0] = tr->xtra[i][1] = tr->xtra[i][2] = tr->xtra[i][3] = 0;
        last_pitch[NTRACK + l] = 48u;
    }
}

static void env_convert(uint8_t *snd)                   /* a sound's envelopes, from 1 ms .. 8 s to 1 ms .. 30 s: the same times */
{
    static const uint8_t AK[6] = {A_FA, A_FD, A_FR, A_AA, A_AD, A_AR}, FK[4] = {F_AA, F_AD, F_AR, F_BLOOM};
    uint32_t i;
    if (snd[S_ENGINE] == E_ANALOG) for (i = 0; i < 6u; i++) snd[AK[i]] = (uint8_t)env_old(snd[AK[i]]);
    if (snd[S_ENGINE] == E_FM) for (i = 0; i < 4u; i++) snd[FK[i]] = (uint8_t)env_old(snd[FK[i]]);
}

static void scale_convert(void)                         /* a set from before the 4 new moods: SCALE's THE KEY and THE CHORD
                                                         * (10, 11) are 14, 15 now; in the tracks, the kit and the scenes */
{
    uint32_t t, k, sc;
    for (t = 0; t < NTRACK; t++)
        for (k = 0; k < NFX; k++) {
            if (tracks[t].fx[k].type != F_SCALE) continue;
            if (tracks[t].fx[k].p[1] >= 10u) tracks[t].fx[k].p[1] = (uint8_t)(tracks[t].fx[k].p[1] + 4u);
#ifdef RECESS
            for (sc = 0; sc < NSCENE; sc++) { uint8_t *q = &scenes[sc].p[t][NRH + NPI + k][1]; if (*q >= 10u && *q < 12u) *q = (uint8_t)(*q + 4u); }
#else                                                   /* (just loaded: each scene's blocks still its own, or alike) */
            for (sc = 0; sc < NSCB; sc++) {
                uint32_t i, on = 0;
                uint8_t *q = &scb[sc].p[NRH + NPI + k][1];
                for (i = 0; i < NSCENE; i++) on |= scenes[i].used && scenes[i].b[t] == sc;
                if (on && *q >= 10u && *q < 12u) *q = (uint8_t)(*q + 4u);
            }
#endif
        }
    for (k = 0; k < NKIT; k++) {
        if (kit_slot[k].type != F_SCALE || kit_own[k] == 0xFFu || (kit_own[k] & 15u) < NRH + NPI) continue;
        if (kit_slot[k].p[1] >= 10u) kit_slot[k].p[1] = (uint8_t)(kit_slot[k].p[1] + 4u);
#ifdef RECESS
        for (sc = 0; sc < NSCENE; sc++) { uint8_t *q = &kscenes[sc].p[k][1]; if (*q >= 10u && *q < 12u) *q = (uint8_t)(*q + 4u); }
#else
        for (sc = 0; sc < NKB; sc++) { uint8_t *q = &kscb[sc].p[k][1]; if (*q >= 10u && *q < 12u) *q = (uint8_t)(*q + 4u); }
#endif
    }
}

#ifndef RECESS
static const uint8_t OLD_SC[2][4] = {{SC_INTRO, SC_A, SC_B, SC_BREAK}, {SC_A, SC_B, SC_C, SC_D}};   /* (a set with four scenes) */
#endif
int seq_load(void)
{
    uint32_t t, i, ver, conv, keys;
    if (!HB_HOST_HAS(H, bank_load_n)) return -1;
#ifdef RECESS
    if (H->bank_load(&head.h, sizeof head.h) == 0 && (head.h.magic == SET_MAGIC || head.h.magic == OSQ7)) ver = head.h.magic == SET_MAGIC ? 8 : 7;
    else return -1;
#else
    if (H->bank_load(&head.h, sizeof head.h) == 0 && head.h.magic == SET_MAGIC) ver = 9;
    else if (H->bank_load(&head.h, sizeof(head8_t)) == 0 && (head.h.magic == OSQ8 || head.h.magic == OSQ7)) {
        ver = head.h.magic == OSQ8 ? 8 : 7;             /* (four scenes, whole: what's after them to where it is now; they stay
                                                         *  where they are till they're taken, below) */
        copy((uint8_t *)&head.h + offsetof(head_t, song), (const uint8_t *)&head.h + offsetof(head8_t, song), sizeof(head8_t) - offsetof(head8_t, song));
    } else return -1;
#endif
    set_defaults(&lset);
    lset = head.h.set; copy(lmods, head.h.mods, sizeof lmods); copy(lroutes, head.h.routes, sizeof lroutes);
    if (ver < 8) lset.spare[0] = lset.spare[1] = 0;     /* (no drum machine then) */
    for (i = 0; i < NMOD; i++) if (lmods[i].type >= M_NTYPES) return -1;
    for (i = 0; i < NROUTE; i++) if (!route_ok(&lroutes[i])) return -1;
    for (t = 0; t < NTRACK; t++) if (!load_track(t, ver)) return -1;   /* all eight must be whole before any is taken */
    for (i = 0; i < NROUTE; i++) routes[i].src = 0;     /* (nothing half-loaded plays) */
    for (i = 0; i < NMOD; i++) mods[i].type = 0;
    kit_blank();
#ifndef RECESS
    for (i = 0; i < NLANE; i++) {                       /* DRIFT, as saved (a set from before it: 0s) */
        int32_t d = ver >= 8 ? (int8_t)head.h.spare[i] : 0;
        lane_drift[i] = (int8_t)(d < -DRIFT_N ? -DRIFT_N : d > DRIFT_N ? DRIFT_N : d);
    }
#endif
    set = lset;
    for (i = 0; i < NMOD; i++) { modl_t md = lmods[i]; uint8_t ty = md.type; md.type = 0; mods[i] = md; mods[i].type = ty; }
    for (i = 0; i < NROUTE; i++) { route_t r = lroutes[i]; uint8_t src = r.src; r.src = 0; routes[i] = r; routes[i].src = src; }
    gen_defaults();                                     /* GENERATE and FREE: as saved, else as new */
#ifndef RECESS
    if (ver >= 8) wr_unpack(head.h.spare + 8);          /* SEQ > WRITE's (0s: as new) */
    gen_tracks = (uint8_t)(ver >= 8 && head.h.spare[80] > 16u && head.h.spare[80] <= 16u + NTRACK ? head.h.spare[80] - 16u : set.ntracks);
    if (ver >= 8) { gen_mine = head.h.spare[82];
                  dice_snd = (uint8_t)(head.h.spare[83] & 1u); gen_change = (uint8_t)((head.h.spare[84] % AUTO_N + 3u) % AUTO_N);
                  mv_off = (uint16_t)((head.h.spare[85] | head.h.spare[86] << 8) & ((1u << MV_N) - 1u)); }
    gen_built = (uint8_t)(ver >= 9 && head.h.spare[81] && head.h.spare[81] <= GS_N ? head.h.spare[81] - 1u : GS_N);   /* (which style built it) */
#endif
    if (head.h.gen[31] == FX_MARK) {
        copy(&gen, head.h.gen, sizeof gen);
        if (gen.style >= GS_N) gen.style = 0;
#ifndef RECESS
        if (ver == 8 && head.h.spare[81] & 15u && gen.style != GS_RANDOM) gen_built = gen.style;   /* (its scenes GENERATE's) */
#endif
        for (i = 0; i < NTRACK; i++) { gen.free[i] %= FREE_N; gen.every[i] %= EVERY_N; if (gen.part[i] > PART_N) gen.part[i] = 0; }
    }
    midi_defaults();                                    /* MIDI: as saved, else as new */
    if (head.h.midi[15] == FX_MARK) {
        copy(&midi_cfg, head.h.midi, sizeof midi_cfg);
        for (i = 0; i < NTRACK; i++) midi_cfg.ch[i] &= 15u;
        midi_cfg.drums &= 15u; midi_cfg.clock_out = midi_cfg.clock_out != 0;
        midi_cfg.link %= 3u; midi_cfg.nudge = (int8_t)(midi_cfg.nudge < -20 ? -20 : midi_cfg.nudge > 20 ? 20 : midi_cfg.nudge);
    }
    fx_defaults();                                      /* the effects: as saved, else as new */
    if (head.h.fx[31] == FX_MARK)                       /* (saved before GRAINS: 19 of them; the rest as new) */
        for (i = 0; i < X_N && i < (head.h.fx[30] ? head.h.fx[30] : 19u); i++) fxs[i] = (uint8_t)(head.h.fx[i] > fx_hi(i) ? fx_hi(i) : head.h.fx[i]);
    copy(song, head.h.song, sizeof song);
#ifdef RECESS
    copy(scenes, head.h.scenes, sizeof scenes);
#else
    scene_free();
    if (ver >= 9) {
        for (i = 0; i < NSCENE; i++) copy(&scenes[i], &head.h.scenes[i], sizeof head.h.scenes[i]);
        copy(scb, head.h.scb, sizeof scb);
        for (i = 0; i < NSCENE; i++) {
            for (t = 0; t < NTRACK; t++) if (scenes[i].b[t] >= NSCB) scenes[i].used = 0;
            if (scenes[i].kit >= NKB) scenes[i].used = 0;
            t = head.h.keys[24u + i];
            scenes[i].line = (uint8_t)(t & 3u); scenes[i].half = (uint8_t)(t >> 2 & 1u); t >>= 3;
            scenes[i].key = (int8_t)(t > 2u * SECT_KEY ? 0 : t > SECT_KEY ? SECT_KEY - (int32_t)t : (int32_t)t);
        }
        scene_live = (uint8_t)(head.h.spare[87] && head.h.spare[87] <= NSCENE ? head.h.spare[87] - 1u : NSCENE);
    } else {                                            /* four scenes: GENERATE's INTRO, A, B and BREAK as they were, or yours, 1-4,
                                                         * as A, B, C and D */
        const head8_t *h8 = (const head8_t *)(const void *)&head.h;
        const uint8_t *to = OLD_SC[ver == 8 && head.h.spare[81] & 15u ? 0 : 1];
        uint32_t k, ky = ver == 8 && head.h.keys[63] == FX_MARK, cv = head.h.sver[15] != FX_MARK;
        for (i = 0; i < 4u; i++) {
            scene_t *sc = &scenes[to[i]];
            const scene8_t *o = &h8->scenes[i];
            if (!o->used) continue;
            sc->mute = sc->lmute = 0; sc->kit = (uint8_t)i; sc->line = sc->half = 0; sc->key = 0;
            for (t = 0; t < NTRACK; t++) sc->b[t] = NSCB;
            sc->used = 1u;
            for (t = 0; t < NTRACK; t++) {
                scb_t b;
                b.lock = ky ? (uint8_t)(head.h.keys[24u + i * NTRACK + t] % KY_N) : KY_FREE;
                for (k = 0; k < NSLOT; k++) copy(b.p[k], o->p[t][k], 8);
                copy(b.snd, o->snd[t], NS);
                if (cv) env_convert(b.snd);
                scene_put(to[i], t, &b);
                sc->mute |= (uint8_t)((o->mute[t] != 0) << t);
            }
        }
        for (i = 0; i < NSONG; i++) song[i].scene = song[i].scene < 4u ? to[song[i].scene] : SONG_END;
        set.scene_a = to[set.scene_a % 4u]; set.scene_b = to[set.scene_b % 4u];
        scene_live = (uint8_t)(ver == 8 && head.h.spare[87] && head.h.spare[87] <= 4u ? to[head.h.spare[87] - 1u] : NSCENE);
        if (ver < 8) for (i = 0; i < NKB; i++) {        /* (no LANES then: as a plain kit's) */
            for (t = 0; t < NLANE; t++) { uint8_t q[NS]; kit_sound(0, t, q); copy(kscb[i].snd[t], q, KSND); }
            for (t = 0; t < NKIT; t++) for (k = 0; k < 8u; k++) kscb[i].p[t][k] = 0;
        }
    }
    for (i = 0; i < NSONG; i++) {                       /* (a set from before the ENDINGs, 0s: CUT, as it played) */
        uint32_t e = ver >= 8 ? head.h.spare[88u + i / 2u] >> (i & 1u ? 4 : 0) & 15u : 0u;
        song_end[i] = (uint8_t)(e < SE_N ? e : SE_CUT);
    }
#endif
#ifdef RECESS
    if (ver < 8) kscene_init();
#endif
    keys = ver >= 8 && head.h.keys[63] == FX_MARK;      /* each track's KEY: as saved; a set from before it: FREE */
    for (t = 0; t < NTRACK; t++) {
        trk_lock[t] = keys ? (uint8_t)(head.h.keys[t] % KY_N) : KY_FREE;
        trk_spice[t] = keys ? (uint8_t)(head.h.keys[8u + t] > 100u ? 100u : head.h.keys[8u + t]) : 0u;
        trk_live[t] = keys ? (uint8_t)(head.h.keys[16u + t] != 0u) : 0u;
#ifdef RECESS
        for (i = 0; i < NSCENE; i++) scene_lock[i][t] = keys ? (uint8_t)(head.h.keys[24u + i * NTRACK + t] % KY_N) : KY_FREE;
#endif
    }
    conv = head.h.sver[15] != FX_MARK;       /* a set from before 30 s envelopes: each as long as it was */
#ifdef RECESS
    if (conv) for (i = 0; i < NSCENE; i++) for (t = 0; t < NTRACK; t++) env_convert(scenes[i].snd[t]);
#endif
    for (t = 0; t < NTRACK; t++) {
        uint32_t k, sc;
        load_track(t, ver);
        copy(&tracks[t], &tbuf, sizeof tbuf);
#ifndef RECESS
        if (ver >= 8 && HAS_SX(tb_n)) sx_unpack(t, &tb.m12.x[0][0], (uint32_t)(tb.m12.xn[0] | tb.m12.xn[1] << 8) > NREC ? NREC : (uint32_t)(tb.m12.xn[0] | tb.m12.xn[1] << 8));
        else sx_clear(t);                               /* (a set from before them: none) */
#endif
        if (conv) env_convert(tracks[t].snd);
        other_how[t] = OH_NONE;                         /* MORPH's OTHER, if it was saved with one */
        if (ver >= 8 && HAS_MORPH(tb_n) && tb.m10.mo.thow < 4u && sound_ok(tb.m10.mo.tsnd)) {
            copy(other_snd[t], tb.m10.mo.tsnd, NS);
            other_how[t] = tb.m10.mo.thow;
        }
        if (ver < 8) continue;
        {
            const kitpart_t *kp = &tb.n.kp;
            copy(&lanes[t], &kp->lane, sizeof(lane_t));
            if (head.h.keys[62] != LANES_MARK || lanes[t].snd[S_ENGINE] >= E_N) lanes[t].snd[S_ENGINE] = E_DRUMS;   /* (a set
                                                         * from before LANES: drums, as it played) */
            lanes[t].dest &= head.h.keys[62] == LANES_MARK ? 7u : 3u;
            if (head.h.midi[15] != FX_MARK && lanes[t].dest == DEST_VOICE) lanes[t].dest = DEST_BOTH;   /* (before MIDI out: as new) */
            for (k = 0; k < KPER; k++) { copy(&kit_slot[t * KPER + k], &kp->slot[k], sizeof(slot_t)); kit_slot[t * KPER + k].type = 0; }
            for (k = 0; k < NSLOT; k++) lane_slot[t][k] = kp->map[k];
            for (sc = 0; sc < 4u; sc++) {
#ifdef RECESS
                kscene_t *ks = &kscenes[sc];
                ks->mute[t] = kp->smute[sc];
#else
                kscb_t *ks = &kscb[sc];
                if (ver == 8 && kp->smute[sc]) scenes[OLD_SC[head.h.spare[81] & 15u ? 0 : 1][sc]].lmute |= (uint8_t)(1u << t);
#endif
                copy(ks->snd[t], kp->ssnd[sc], KSND);
                for (k = 0; k < KPER; k++) copy(ks->p[t * KPER + k], kp->sp[sc][k], 8);
            }
        }
    }
    if (ver >= 8) {                                     /* the pool: each slot its one owner, of the right kind; then it plays */
        static uint8_t ty[NKIT];
        for (t = 0; t < NTRACK; t++) { if (!load_track(t, ver)) continue; for (i = 0; i < KPER; i++) ty[t * KPER + i] = tb.n.kp.slot[i].type; }
        for (t = 0; t < NLANE; t++)
            for (i = 0; i < NSLOT; i++) {
                uint32_t q = lane_slot[t][i], kind = i < NRH ? KIND_RH : i < NRH + NPI ? KIND_PI : KIND_FX;
                if (!q) continue;
                if (kit_own[q - 1u] != 0xFFu || !ty[q - 1u] || ty[q - 1u] >= ntypes(kind)) { lane_slot[t][i] = 0; continue; }
                kit_own[q - 1u] = (uint8_t)(t << 4 | i);
            }
        for (i = 0; i < NKIT; i++) if (kit_own[i] != 0xFFu) kit_slot[i].type = ty[i];
    }
#ifndef RECESS
    for (t = 0; t < NLANE; t++)                         /* (no drums on the LANES: an old set's drum lanes a plain synth, muted; their
                                                         *  steps kept. A track's drums: GENERATE's BEAT) */
        if (lanes[t].snd[S_ENGINE] == E_DRUMS) {
            sound_engine(lanes[t].snd, E_ANALOG); lanes[t].snd[S_PRESET] = 0; lanes[t].mute = 1; lanes[t].dest &= 3u;
            for (i = 0; i < NSCENE; i++) scenes[i].lmute |= (uint8_t)(1u << t);
        }
    build_at = NBUILD;
    if (scene_live < NSCENE && scenes[scene_live].used) sect_set(scenes[scene_live].line, scenes[scene_live].key, scenes[scene_live].half);
#endif
    if (!keys) scale_convert();
    seq_preview();
    sum_take();
    return 0;
}

/* ---- your own sounds (main loop): their slots read from the banks once, each one read or written when it's used ---- */
static uint8_t mine_on[NMINE], mine_of[NMINE], mine_en[NMINE];   /* used; the factory sound it came from + 1; its engine */
static int sound_ok(const uint8_t *snd) { return snd_bytes_ok(snd) && snd[S_ENGINE] < E_N; }
#ifndef RECESS
static void own_read(uint32_t b, int n);
#endif
void mine_scan(void)
{
    uint32_t b, k;
    for (b = 0; b < NMINE; b++) mine_on[b] = mine_of[b] = 0;
    if (!HB_HOST_HAS(H, bank_load_n)) return;
    for (b = 0; b < NTRACK; b++) {
        int n = H->bank_load_n(b + 1u, &tb, sizeof tb);
        if (!HAS_MINE(n)) continue;
#ifndef RECESS
        own_read(b, n);
#endif
        for (k = 0; k < MPER; k++) {
            mine_on[b * MPER + k] = tb.m9.mine.used[k] == MINE_USED && sound_ok(tb.m9.mine.snd[k]);
            mine_en[b * MPER + k] = tb.m9.mine.snd[k][S_ENGINE];
            mine_of[b * MPER + k] = tb.m9.mine.from[k] <= NPRESET_MAX ? tb.m9.mine.from[k] : 0u;
        }
    }
}
uint32_t mine_used(uint32_t s) { return s < NMINE ? mine_on[s] : 0u; }
uint32_t mine_from(uint32_t s) { return s < NMINE ? mine_of[s] : 0u; }
uint32_t mine_engine(uint32_t s) { return s < NMINE ? mine_en[s] : 0u; }
int mine_other(uint32_t s, uint8_t *snd, uint8_t *how)  /* (after mine_load, the bank's still in tb) */
{
    uint32_t i;
    int n;
    if (s >= NMINE || !mine_on[s]) return -1;
    n = H->bank_load_n(s / MPER + 1u, &tb, sizeof tb);
    if (!HAS_MORPH(n) || !tb.m10.mo.ohow[s % MPER] || tb.m10.mo.ohow[s % MPER] > 3u || !sound_ok(tb.m10.mo.osnd[s % MPER])) return -1;
    for (i = 0; i < NS; i++) snd[i] = tb.m10.mo.osnd[s % MPER][i];
    *how = tb.m10.mo.ohow[s % MPER];
    return 0;
}
int mine_load(uint32_t s, uint8_t *snd)
{
    uint32_t i;
    int n;
    if (s >= NMINE || !mine_on[s]) return -1;
    n = H->bank_load_n(s / MPER + 1u, &tb, sizeof tb);
    if (!HAS_MINE(n)) return -1;
    if (tb.m9.mine.used[s % MPER] != MINE_USED || !sound_ok(tb.m9.mine.snd[s % MPER])) return -1;
    for (i = 0; i < NS; i++) snd[i] = tb.m9.mine.snd[s % MPER][i];
    snd[S_PRESET] = (uint8_t)(64u + s);
    return 0;
}
static int bank_ready(uint32_t b)                       /* track b's bank into tb, ready to change and keep whole (-1: none) */
{
    uint32_t i, k;
    int n;
    if (b >= NTRACK || !HB_HOST_HAS(H, bank_save_n)) return -1;
    n = H->bank_load_n(b + 1u, &tb, sizeof tb);
#ifndef RECESS
    if (!HAS_OWN(n)) OWN_BLANK();                       /* (from before: none) */
    SX_KEEP(n);
#endif
    if (!HAS_MORPH(n)) {                                /* (from before: no OTHERs there) */
        for (k = 0; k < MPER; k++) tb.m10.mo.ohow[k] = 0;
        tb.m10.mo.thow = 0;
    }
    if (!HAS_MINE(n)) {                                 /* (none yet, or from before: the slots empty; no set
                                                         *  yet: this track's own goes with them, as a save would put it) */
        for (k = 0; k < MPER; k++) tb.m9.mine.used[k] = 0;
        if (n != (int)sizeof(bank8_t)) {
            copy(&tb.n.tr, &tracks[b], sizeof(track_t));
            copy(&tb.n.kp.lane, &lanes[b], sizeof(lane_t));
            copy(tb.n.kp.map, lane_slot[b], NSLOT);
            for (k = 0; k < KPER; k++) { copy(&tb.n.kp.slot[k], &kit_slot[b * KPER + k], sizeof(slot_t)); if (kit_own[b * KPER + k] == 0xFFu) tb.n.kp.slot[k].type = 0; }
            for (k = 0; k < 4u; k++) {
#ifdef RECESS
                const kscene_t *ks = &kscenes[k];
                tb.n.kp.smute[k] = ks->mute[b];
#else
                const kscb_t *ks = &kscb[k];
                tb.n.kp.smute[k] = 0;
#endif
                copy(tb.n.kp.ssnd[k], ks->snd[b], KSND);
                for (i = 0; i < KPER; i++) copy(tb.n.kp.sp[k][i], ks->p[b * KPER + i], 8);
            }
        }
    }
    return 0;
}
static int mine_put(uint32_t s, const uint8_t *snd, uint32_t from, const uint8_t *oth, uint32_t how)   /* snd 0: emptied */
{                                                       /* (the sound stalls ~100 ms) */
    uint32_t b = s / MPER, i, k;
    if (s >= NMINE || bank_ready(b) < 0) return -1;
    k = s % MPER;
    if (snd) { for (i = 0; i < NS; i++) tb.m9.mine.snd[k][i] = snd[i] > 127u && i != S_PRESET ? 127u : snd[i]; tb.m9.mine.used[k] = MINE_USED; }
    else tb.m9.mine.used[k] = 0;
    tb.m9.mine.from[k] = (uint8_t)from;
    tb.m10.mo.ohow[k] = (uint8_t)(snd && oth && how && how < 4u && oth[S_ENGINE] == snd[S_ENGINE] ? how : 0u);
    if (tb.m10.mo.ohow[k]) for (i = 0; i < NS; i++) tb.m10.mo.osnd[k][i] = oth[i] > 127u && i != S_PRESET ? 127u : oth[i];
    if (BANK_SAVE(b + 1u, SX_DONE) < 0) return -1;
    mine_on[s] = snd != 0; mine_of[s] = (uint8_t)from; mine_en[s] = snd ? snd[S_ENGINE] : 0u;
    return 0;
}
int mine_save(uint32_t s, const uint8_t *snd, const uint8_t *oth, uint32_t how)
{
    uint32_t p = snd[S_PRESET], from = preset_idx(p) < NPRESET_MAX ? preset_idx(p) + 1u : p >= 64u && p < 64u + NMINE ? mine_of[p - 64u] : 0u;
    return sound_ok(snd) ? mine_put(s, snd, from, oth, how) : -1;
}
int mine_clear(uint32_t s) { return mine_put(s, 0, 0, 0, 0); }

/* ---- your own modules (16) and chains (8): OLDSCHOOL's (RECESS's banks are its sets') ---- */
#ifndef RECESS
static uint8_t ownm_kind[NOWNM], ownm_type[NOWNM], ownc_on[NOWNC], ownc_type[NOWNC][NSLOT];   /* (kind + 1: 0 empty) */
static int own_slot_ok(uint32_t kind, const slot_t *sl)
{
    return sl->type && sl->type < (kind == KIND_RH ? (uint32_t)R_NTYPES : kind == KIND_PI ? (uint32_t)P_NTYPES : (uint32_t)F_NTYPES);
}
static uint32_t own_kind_at(uint32_t k) { return k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX; }   /* (a chain's kth slot) */
static uint32_t own_idx_at(uint32_t k) { return k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI; }
static void own_read(uint32_t b, int n)                 /* (mine_scan) bank b's, from tb */
{
    uint32_t k, j;
    for (k = 0; k < OPER; k++) { ownm_kind[b * OPER + k] = 0; ownm_type[b * OPER + k] = 0; }
    ownc_on[b] = 0;
    if (!HAS_OWN(n)) return;
    for (k = 0; k < OPER; k++) {
        const ownm_t *m = &tb.m11.own.m[k];
        if (m->used == OWN_USED && m->kind < 3u && own_slot_ok(m->kind, &m->s)) { ownm_kind[b * OPER + k] = (uint8_t)(m->kind + 1u); ownm_type[b * OPER + k] = m->s.type; }
    }
    if (tb.m11.own.c.used == OWN_USED) {
        ownc_on[b] = 1u;
        for (j = 0; j < NSLOT; j++) {
            const slot_t *sl = &tb.m11.own.c.s[j];
            ownc_type[b][j] = own_slot_ok(own_kind_at(j), sl) ? sl->type : 0u;
        }
    }
}
uint32_t own_mod_kind(uint32_t s) { return s < NOWNM ? ownm_kind[s] : 0u; }
uint32_t own_mod_type(uint32_t s) { return s < NOWNM ? ownm_type[s] : 0u; }
uint32_t own_chain_used(uint32_t c) { return c < NOWNC ? ownc_on[c] : 0u; }
uint32_t own_chain_type(uint32_t c, uint32_t k) { return c < NOWNC && k < NSLOT ? ownc_type[c][k] : 0u; }
static void slot_write(slot_t *d, const slot_t *v)      /* (a slot written whole: nothing while it's written) */
{
    d->type = 0;
    copy(&d->p[0], &v->p[0], sizeof(slot_t) - 1u);      /* (all bytes: type first, then the rest) */
    d->type = v->type;
}
int own_mod_apply(uint32_t s, uint32_t t, uint32_t kind, uint32_t idx)   /* your module s into t's slot: -2 unreadable;
                                                         * else as slot_type (-1: the lanes' modules all in use) */
{
    int n, r;
    const ownm_t *m;
    if (s >= NOWNM || ownm_kind[s] != kind + 1u) return -2;
    n = H->bank_load_n(s / OPER + 1u, &tb, sizeof tb);
    m = &tb.m11.own.m[s % OPER];
    if (!HAS_OWN(n) || m->used != OWN_USED || m->kind != kind || !own_slot_ok(kind, &m->s)) return -2;
    r = slot_type(t, kind, idx, m->s.type);
    if (r < 0) return r;
    slot_write(slot_of(t, kind, idx), &m->s);
    copy(TR(t)->xtra[slot_index(kind, idx)], m->x, 4);
    return r;
}
int own_mod_save(uint32_t s, uint32_t kind, const slot_t *sl, const uint8_t *x)   /* sl 0: emptied */
{
    ownm_t *m;
    if (s >= NOWNM || (sl && !own_slot_ok(kind, sl)) || bank_ready(s / OPER) < 0) return -1;
    m = &tb.m11.own.m[s % OPER];
    if (sl) { m->used = OWN_USED; m->kind = (uint8_t)kind; copy(&m->s, sl, sizeof(slot_t)); copy(m->x, x, 4); }
    else m->used = 0;
    if (BANK_SAVE(s / OPER + 1u, SX_DONE) < 0) return -1;
    ownm_kind[s] = (uint8_t)(sl ? kind + 1u : 0u); ownm_type[s] = sl ? sl->type : 0u;
    return 0;
}
int own_chain_apply(uint32_t c, uint32_t t)             /* your chain c onto t: -2 unreadable; -1 the lanes' modules ran out
                                                         * partway; 1 TWELVE freed the key; else 0 */
{
    int n, r = 0, q;
    uint32_t k;
    if (c >= NOWNC || !ownc_on[c]) return -2;
    n = H->bank_load_n(c + 1u, &tb, sizeof tb);
    if (!HAS_OWN(n) || tb.m11.own.c.used != OWN_USED) return -2;
    for (k = 0; k < NSLOT; k++) slot_type(t, own_kind_at(k), own_idx_at(k), 0);   /* (all given back first) */
    for (k = 0; k < NSLOT; k++) {
        const slot_t *sl = &tb.m11.own.c.s[k];
        copy(TR(t)->xtra[k], tb.m11.own.c.x[k], 4);
        if (!sl->type || !own_slot_ok(own_kind_at(k), sl)) continue;
        q = slot_type(t, own_kind_at(k), own_idx_at(k), sl->type);
        if (q < 0) { r = -1; continue; }
        if (q > 0 && r == 0) r = 1;
        slot_write(slot_of(t, own_kind_at(k), own_idx_at(k)), sl);
    }
    return r;
}
int own_chain_save(uint32_t c, uint32_t t)              /* track (or lane) t's chain as your chain c; t NSEQ: emptied */
{
    uint32_t k;
    if (c >= NOWNC || bank_ready(c) < 0) return -1;
    if (t < NSEQ) {
        tb.m11.own.c.used = OWN_USED;
        for (k = 0; k < NSLOT; k++) {
            const slot_t *sl = slot_of(t, own_kind_at(k), own_idx_at(k));
            copy(&tb.m11.own.c.s[k], sl, sizeof(slot_t));
            copy(tb.m11.own.c.x[k], TR(t)->xtra[k], 4);
            ownc_type[c][k] = sl->type;
        }
    } else tb.m11.own.c.used = 0;
    if (BANK_SAVE(c + 1u, SX_DONE) < 0) return -1;
    ownc_on[c] = t < NSEQ;
    return 0;
}
#endif

/* ---- the first set: something playing from the start ---- */
static void write_notes(uint32_t t, const uint8_t *notes, uint32_t n)
{
    uint32_t s;
    for (s = 0; s < n; s++) tracks[t].note[s] = notes[s];
}

#ifdef RECESS
static const char *const FIRST_SOUND[8] = {"BASS", "PLUCK", "LEAD", "BELL", "KICK 909", "SNARE", "CLOSED HAT", "PAD"};
#else
/* the tracks' first sounds: a bass, a pluck, a lead, an FM bell, a kalimba, an electric piano, strings, a pad (no drums:
 * RECESS plays them) */
static const char *const FIRST_SOUND[8] = {"BASS", "PLUCK", "LEAD", "BELL", "KALIMBA", "E.PIANO", "STRINGS", "PAD"};
#endif

#ifndef RECESS
static const uint8_t BASS[16] = {48, REST, 51, REST, 48, REST, 53, REST, 46, REST, 51, REST, 48, REST, 55, 53};
static const uint8_t LEAD[16] = {60, REST, REST, 63, REST, REST, 67, REST, 65, REST, REST, 63, REST, 62, REST, REST};
#endif

static void set_clear(void)                             /* every track empty, the settings as new (render may be playing) */
{
#ifndef RECESS
    build_at = NBUILD;                                  /* (none of GENERATE's builds any more) */
#endif
    uint32_t t, s;
    kit_blank();
#ifdef RECESS
    kscene_init();
#endif
    for (t = 0; t < NTRACK; t++) {
        track_t *tr = &tracks[t];
        uint32_t k;
        for (k = 0; k < NRH; k++) tr->rh[k].type = 0;   /* (silent first, then the rest) */
        for (k = 0; k < NPI; k++) tr->pi[k].type = 0;
        for (k = 0; k < NFX; k++) tr->fx[k].type = 0;
        tr->len = 16u; tr->div = 1u; tr->dest = DEST_VOICE; tr->mute = 0;   /* every track sounds */
        other_how[t] = OH_NONE;                         /* (no OTHER to morph toward) */
        trk_lock[t] = KY_KEY; trk_spice[t] = 0; trk_live[t] = 0;   /* (a new track: in the key) */
#ifdef RECESS
        for (k = 0; k < NSCENE; k++) scene_lock[k][t] = KY_KEY;
#endif
        if (t == 0u) { fx_defaults(); gen_defaults(); midi_defaults(); }
        sound_preset(tr->snd, sound_preset_of(FIRST_SOUND[t]));
        for (s = 0; s < MAXSTEP; s++) {
            tr->note[s] = REST; tr->vel[s] = 100u; tr->gate[s] = 8u;
            tr->flags[s] = 0; tr->miss[s] = 0; tr->late[s] = 0; tr->lockc[s] = 0; tr->lockd[s] = 0;
        }
#ifndef RECESS
        sx_clear(t);
#endif
        last_pitch[t] = 60u;
    }
    set_defaults(&set);
    scene_init();
#ifndef RECESS
    gen_built = GS_N;                                   /* (nothing built) */
#endif
    for (t = 0; t < NROUTE; t++) routes[t].src = 0;
    for (t = 0; t < NMOD; t++) mods[t].type = 0;
}

/* ---- the drum machine onto a track (main loop) ---- */
int kit_load(uint32_t t, uint32_t k)
{
    uint32_t l, s;
    if (t >= NTRACK || k >= kit_count()) return -1;
    for (l = 0; l < NLANE; l++) {                       /* the kit's sounds (each lane's mix too) */
        uint8_t q[NS];
        kit_sound(k, l, q);
#ifdef RECESS
        q[S_ENGINE] = E_DRUMS;
#endif
        for (s = 0; s < NS; s++) lanes[l].snd[s] = q[s];
    }
    if (!kit_used()) {                                  /* first: each lane its STEPS (OLDSCHOOL: a few notes, rolled by its
                                                         * sound, as HOME > DICE does) */
        for (l = 0; l < NLANE; l++) {
            slot_type(NTRACK + l, KIND_RH, 0, R_STEPS);
#ifndef RECESS
            lane_dice(l, 1u, 0u);
#endif
        }
    }
    set.spare[1] = (uint8_t)k;
    set.spare[0] = (uint8_t)(t + 1u);                   /* (last: now it plays) */
    seq_preview();
    return 0;
}
void kit_park(void) { set.spare[0] = 0; seq_preview(); }

/* a plain set: track 1 plays exactly the notes written (a bass line), the others empty, nothing routed */
#ifndef RECESS
void seq_plain(void)
{
    uint32_t t;
    set_clear();
    write_notes(0, BASS, 16);
    slot_add(0, KIND_RH); slot_add(0, KIND_PI);
    mod_defaults();
    for (t = 0; t < NROUTE; t++) routes[t].src = 0;
    for (t = 0; t < NTRACK; t++) take_len(t);
    seq_preview();
}
#endif

#ifdef RECESS
/* RECESS's sets: the 808 kit on the 16 lanes, every lane's steps empty (PRESETS' plain set too), the modulators as
 * new and routed nowhere; the demo (beat): a first beat written, to hear at once */
void seq_fresh(uint32_t beat)
{
    uint32_t t, s;
    set_clear();
    pat_fresh();
    rcs_defaults();
    mod_defaults();
    for (t = 0; t < NROUTE; t++) routes[t].src = 0;
    kit_load(0, 0);                                     /* (the machines' first kit, MICRO) */
    for (s = 0; s < 16u && beat; s++) {
        static const struct { uint8_t lane, vel; uint16_t on; } BEAT[] = {
            {0, 112, 0x1111u}, {1, 104, 0x1010u}, {4, 84, 0x5555u}, {4, 56, 0x2222u}, {5, 80, 0x8000u}, {12, 40, 0x0480u}};
        uint32_t i;
        for (i = 0; i < sizeof BEAT / sizeof BEAT[0]; i++)
            if (BEAT[i].on >> s & 1u) { track_t *tr = TR(NTRACK + BEAT[i].lane); tr->note[s] = 48u; tr->vel[s] = BEAT[i].vel; tr->gate[s] = 4u; }
    }
    for (t = 0; t < NSEQ; t++) take_len(t);
    seq_preview();
}
void seq_plain(void) { seq_fresh(0); }
void seq_demo(void) { seq_fresh(1); }
#endif

void seq_init(void)
{
    uint32_t t;
    mod_init();
    set_clear();
    mine_scan();
#ifdef RECESS
    (void)t;
    if (set_load(0) != 0) seq_fresh(0);                 /* (RECESS: set 1 as kept, else a fresh one) */
#else
    if (seq_load() == 0) { for (t = 0; t < NTRACK; t++) take_len(t); return; }
    seq_plain();
#endif
}

/* the demo: four tracks that change themselves */
#ifndef RECESS
void seq_demo(void)
{
    uint32_t t;
    set_clear();
    /* 1: a bass line you wrote, a fifth up every 4th step, in C minor */
    write_notes(0, BASS, 16);
    slot_add(0, KIND_RH); slot_add(0, KIND_PI);
    slot_add(0, KIND_FX); slot_type(0, KIND_FX, 0, F_SHIFT);
    slot_set(&tracks[0].fx[0], KIND_FX, 0, 7); slot_set(&tracks[0].fx[0], KIND_FX, 1, 4);
    slot_add(0, KIND_FX); slot_type(0, KIND_FX, 1, F_SCALE);
    tracks[0].flags[0] = ST_ACCENT; tracks[0].flags[8] = ST_ACCENT; tracks[0].flags[15] = ST_SLIDE;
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
#endif
