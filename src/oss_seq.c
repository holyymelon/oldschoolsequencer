/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's sequencer: lanes of modules.
 *
 * Every module comes from one pool (POOL records of the same size: a type, 8 parameters, its own data). A lane is
 * a chain of them: on each of its steps, notes flow through the chain left to right, and each module can make
 * notes (a source), or change, drop or add them. The first source in a chain writes the notes; whatever comes
 * after can only change them, drop them or add more, and each note remembers which module did, for the screens.
 *
 * The clock counts samples in render() (or follows USB MIDI clock, 6 pulses a step), so steps land within a
 * control block (16 frames, 0.36 ms) of where they belong. The chains are edited by the main loop while the
 * audio interrupt plays them: every module reads its parameters as untrusted bytes (clamped), and a chain is
 * changed in an order whose half-done state plays, at worst, one step oddly. */
#include "oss.h"

/* ---- the modules ---- */
#define NSCALE 10u
static const uint16_t SCALE_MASK[NSCALE] = {        /* bit d: degree d (semitones above the root) is in */
    0x0FFF, 0x0AB5, 0x05AD, 0x06AD, 0x05AB, 0x0AD5, 0x06B5, 0x0295, 0x04A9, 0x04E9,
};
static const char *const SCALE_NAME[NSCALE] = {
    "CHROM", "MAJOR", "MINOR", "DORIAN", "PHRYG", "LYDIAN", "MIXO", "PENTA", "M.PENT", "BLUES",
};
static const char *const ROOT_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const EUC_MODE[3] = {"ADD", "KEEP", "CUT"};

const mod_info_t MODS[M_NTYPES] = {
    {"EMPTY", "---", "", 0, 0, {{0, 0, 0, 0, 0}}},
    {"STEPS", "STP", "THE NOTES YOU WRITE. SEL: EDIT THEM", 1, 0, {{0, 0, 0, 0, 0}}},
    {"EUCLID", "EUC", "PULSES SPREAD EVENLY OVER THE LANE", 1, 5,
     {{"PULSES", 0, 16, 5, F_NUM}, {"ROTATE", 0, 15, 0, F_NUM}, {"NOTE", 0, 127, 55, F_NOTE},
      {"MODE", 0, 2, 0, F_EUC_MODE}, {"VELO", 1, 127, 100, F_NUM}}},
    {"CHANCE", "CHN", "EACH NOTE PLAYS WITH THIS CHANCE", 0, 1, {{"AMOUNT", 0, 100, 70, F_PCT}}},
    {"TRANSPOSE", "TRN", "MOVES NOTES, ON EVERY NTH STEP", 0, 2,
     {{"SEMI", -24, 24, 12, F_SIGNED}, {"EVERY", 1, 8, 1, F_NUM}}},
    {"QUANTIZE", "QNT", "PULLS NOTES INTO A SCALE", 0, 2,
     {{"ROOT", 0, 11, 0, F_ROOT}, {"SCALE", 0, NSCALE - 1, 2, F_SCALE}}},
};

mod_t pool[POOL];
lane_t lanes[NLANE];
disp_t disp[NLANE][NSTEP];
volatile uint8_t pos[NLANE];
volatile uint8_t running;
struct oss_set set = {120, 0, VIEW_BARS, 0};

int32_t mod_get(const mod_t *m, uint32_t i)
{
    const mod_info_t *mi = &MODS[m->type < M_NTYPES ? m->type : 0];
    int32_t v;
    if (i >= mi->np) return 0;
    v = mi->p[i].lo + (int32_t)m->p[i];
    return v > mi->p[i].hi ? mi->p[i].hi : v;
}

void mod_set(mod_t *m, uint32_t i, int32_t v)
{
    const mod_info_t *mi = &MODS[m->type < M_NTYPES ? m->type : 0];
    if (i >= mi->np) return;
    if (v < mi->p[i].lo) v = mi->p[i].lo;
    if (v > mi->p[i].hi) v = mi->p[i].hi;
    m->p[i] = (uint8_t)(v - mi->p[i].lo);
}

static void mod_defaults(mod_t *m, uint32_t type)
{
    uint32_t i;
    const mod_info_t *mi = &MODS[type];
    for (i = 0; i < 8u; i++) m->p[i] = i < mi->np ? (uint8_t)(mi->p[i].def - mi->p[i].lo) : 0u;
    for (i = 0; i < 64u; i++) m->st[i] = 0;
    if (type == M_STEPS)
        for (i = 0; i < NSTEP; i++) { m->st[i] = REST; m->st[16u + i] = 100u; m->st[32u + i] = 8u; }
}

/* ---- the note pipe ---- */
typedef struct { uint8_t pitch, vel, gate, written, kind, by; } ev_t;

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

static uint32_t rng_state = 0x9E3779B9u;               /* the audio interrupt's */
static uint32_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static void touch(ev_t *e, uint32_t by)                 /* a module changed this note */
{
    if (e->kind == K_WRITTEN) e->kind = K_CHANGED;
    e->by = (uint8_t)by;
}

/* the notes of lane li's step s; preview: nothing random (what the lane is written to play) */
static uint32_t run_lane(uint32_t li, uint32_t s, ev_t *ev, int preview)
{
    const lane_t *L = &lanes[li];
    uint32_t k, n = 0, first = 1, len = L->len < 1u ? 1u : L->len > NSTEP ? NSTEP : L->len, nmod = L->n;
    if (nmod > MAXCHAIN) nmod = MAXCHAIN;
    for (k = 0; k < nmod; k++) {
        const mod_t *m = &pool[L->chain[k] % POOL];
        uint32_t t = m->type, e;
        switch (t) {
        case M_STEPS:
            if (m->st[s] <= 127u && n < MAXEV) {
                ev_t *x = &ev[n++];
                x->pitch = x->written = m->st[s];
                x->vel = m->st[16u + s] ? m->st[16u + s] : 1u;
                x->gate = m->st[32u + s] < 1u ? 1u : m->st[32u + s] > 16u ? 16u : m->st[32u + s];
                x->kind = first ? K_WRITTEN : K_ADDED;
                x->by = first ? 0u : (uint8_t)t;
                if (!first) x->written = REST;
            }
            first = 0;
            break;
        case M_EUCLID: {
            int hit = euclid(s, len, (uint32_t)mod_get(m, 0), (uint32_t)mod_get(m, 1));
            int32_t mode = mod_get(m, 3);
            if (mode == 0) {                            /* ADD: a note on every pulse */
                if (hit && n < MAXEV) {
                    ev_t *x = &ev[n++];
                    x->pitch = x->written = (uint8_t)mod_get(m, 2);
                    x->vel = (uint8_t)mod_get(m, 4);
                    x->gate = 6u;
                    x->kind = first ? K_WRITTEN : K_ADDED;
                    x->by = first ? 0u : (uint8_t)t;
                    if (!first) x->written = REST;
                }
                first = 0;
            } else {                                    /* KEEP: only the pulses play; CUT: the pulses do not */
                for (e = 0; e < n; e++)
                    if (ev[e].kind != K_DROPPED && (mode == 1 ? !hit : hit)) { ev[e].kind = K_DROPPED; ev[e].by = (uint8_t)t; }
            }
            break;
        }
        case M_CHANCE: {
            uint32_t amt = (uint32_t)mod_get(m, 0);
            if (preview) break;
            for (e = 0; e < n; e++)
                if (ev[e].kind != K_DROPPED && rnd() % 100u >= amt) { ev[e].kind = K_DROPPED; ev[e].by = (uint8_t)t; }
            break;
        }
        case M_TRANSPOSE: {
            int32_t semi = mod_get(m, 0), every = mod_get(m, 1);
            if (!semi || (every > 1 && s % (uint32_t)every)) break;
            for (e = 0; e < n; e++) {
                int32_t p = (int32_t)ev[e].pitch + semi;
                if (ev[e].kind == K_DROPPED) continue;
                ev[e].pitch = (uint8_t)(p < 0 ? 0 : p > 127 ? 127 : p);
                touch(&ev[e], t);
            }
            break;
        }
        case M_QUANT:
            for (e = 0; e < n; e++) {
                uint32_t q;
                if (ev[e].kind == K_DROPPED) continue;
                q = quantize(ev[e].pitch, (uint32_t)mod_get(m, 0), (uint32_t)mod_get(m, 1));
                if (q != ev[e].pitch) { ev[e].pitch = (uint8_t)q; touch(&ev[e], t); }
            }
            break;
        default:
            break;
        }
    }
    return n;
}

static int primary(const ev_t *ev, uint32_t n)          /* the note a mono voice plays: the first one not dropped */
{
    uint32_t e;
    for (e = 0; e < n; e++)
        if (ev[e].kind != K_DROPPED) return (int)e;
    return n ? 0 : -1;
}

static void show(uint32_t li, uint32_t s, const ev_t *ev, uint32_t n)
{
    int p = primary(ev, n);
    disp_t d = {REST, REST, K_NONE, 0};
    if (p >= 0) { d.written = ev[p].written; d.played = ev[p].pitch; d.kind = ev[p].kind; d.by = ev[p].by; }
    disp[li][s] = d;
}

void seq_preview(void)
{
    uint32_t li, s;
    ev_t ev[MAXEV];
    for (li = 0; li < NLANE; li++)
        for (s = 0; s < NSTEP; s++) {
            if (!lanes[li].n || s >= lanes[li].len) {
                disp_t d = {REST, REST, K_NONE, 0};
                disp[li][s] = d;
                continue;
            }
            show(li, s, ev, run_lane(li, s, ev, 1));
        }
}

/* ---- the clock (render) ---- */
static float acc, since, last_step = 5512.5f;           /* samples: toward the next step, since the last one */
static uint32_t tick_n, lane_step[NLANE];
static int32_t gate_left;                               /* samples until the sequenced note ends */
static volatile uint32_t req_start, req_stop, req_cont; /* the main loop's requests, counted */
static uint32_t seen_start, seen_stop, seen_cont;
static volatile uint32_t usb_steps, usb_epoch;          /* USB clock: steps since the last start, starts */
static uint32_t usb_seen, usb_epoch_seen, usb_count;

static float step_len(void)                             /* samples per 16th at the tempo (and swing) */
{
    float base = 2646000.0f / (float)(set.tempo < 40u ? 40u : set.tempo) / 4.0f;   /* 44100 * 60 / bpm / 4 */
    float sw = (float)(set.swing > 50u ? 50u : set.swing) * 0.006f;
    return (tick_n & 1u) ? base * (1.0f - sw) : base * (1.0f + sw);
}

static void tick(void)
{
    uint32_t li;
    ev_t ev[MAXEV];
    last_step = since > 0.0f && set.clock ? since : step_len();
    since = 0.0f;
    for (li = 0; li < NLANE; li++) {
        const lane_t *L = &lanes[li];
        uint32_t div = L->div < 1u ? 1u : L->div, len = L->len < 1u ? 1u : L->len > NSTEP ? NSTEP : L->len, s, n;
        int p;
        if (!L->n || tick_n % div) continue;
        s = lane_step[li] % len;
        lane_step[li]++;
        pos[li] = (uint8_t)s;
        n = run_lane(li, s, ev, 0);
        show(li, s, ev, n);
        p = primary(ev, n);
        if (L->dest == DEST_VOICE && !L->mute && p >= 0 && ev[p].kind != K_DROPPED) {
            voice_seq_on(ev[p].pitch);
            gate_left = (int32_t)(last_step * (float)div * (float)ev[p].gate / 16.0f);
            if (gate_left < 64) gate_left = 64;
        }
    }
    tick_n++;
}

static void restart(void)
{
    uint32_t li;
    tick_n = 0;
    for (li = 0; li < NLANE; li++) lane_step[li] = 0;
    acc = 0.0f;
    since = 0.0f;
}

void seq_advance(uint32_t n)
{
    if (req_start != seen_start) {                      /* PLAY (or a USB start in INT mode) */
        seen_start = req_start;
        restart();
        running = 1u;
        if (!set.clock) tick();
    }
    if (req_stop != seen_stop) {
        seen_stop = req_stop;
        running = 0u;
        gate_left = 0;
        voice_seq_off();
    }
    if (req_cont != seen_cont) {
        seen_cont = req_cont;
        running = 1u;
    }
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
    if (gate_left > 0) {
        gate_left -= (int32_t)n;
        if (gate_left <= 0) voice_seq_off();
    }
}

void seq_play(void) { req_start = req_start + 1u; }
void seq_stop(void) { req_stop = req_stop + 1u; }

void seq_midi_rt(uint32_t st)                           /* main loop */
{
    if (!set.clock) return;                             /* INT: USB's transport is not ours */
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

/* ---- editing (main loop) ---- */
uint32_t pool_used(void)
{
    uint32_t i, n = 0;
    for (i = 0; i < POOL; i++) n += pool[i].type != M_NONE;
    return n;
}

int seq_insert(uint32_t lane, uint32_t at, uint32_t type)
{
    lane_t *L;
    uint32_t i, k;
    if (lane >= NLANE || type == M_NONE || type >= M_NTYPES) return -1;
    L = &lanes[lane];
    if (L->n >= MAXCHAIN) return -1;
    for (i = 0; i < POOL && pool[i].type != M_NONE; i++) {}
    if (i == POOL) return -1;
    mod_defaults(&pool[i], type);
    pool[i].type = (uint8_t)type;                       /* taken (and whole) before any lane points at it */
    if (at > L->n) at = L->n;
    for (k = L->n; k > at; k--) L->chain[k] = L->chain[k - 1u];
    L->chain[at] = (uint8_t)i;
    L->n++;
    if (!L->len) { L->len = NSTEP; L->div = 1u; }
    seq_preview();
    return 0;
}

void seq_remove(uint32_t lane, uint32_t at)
{
    lane_t *L;
    uint32_t k, idx;
    if (lane >= NLANE) return;
    L = &lanes[lane];
    if (at >= L->n) return;
    idx = L->chain[at];
    for (k = at; k + 1u < L->n; k++) L->chain[k] = L->chain[k + 1u];
    L->n--;
    pool[idx % POOL].type = M_NONE;
    seq_preview();
}

void seq_set_type(uint32_t lane, uint32_t at, uint32_t type)
{
    mod_t *m;
    if (lane >= NLANE || at >= lanes[lane].n || type == M_NONE || type >= M_NTYPES) return;
    m = &pool[lanes[lane].chain[at] % POOL];
    m->type = M_NONE;                                   /* plays as nothing while it changes */
    mod_defaults(m, type);
    m->type = (uint8_t)type;
    seq_preview();
}

mod_t *lane_steps(uint32_t lane)
{
    uint32_t k;
    if (lane >= NLANE) return 0;
    for (k = 0; k < lanes[lane].n && k < MAXCHAIN; k++)
        if (pool[lanes[lane].chain[k] % POOL].type == M_STEPS) return &pool[lanes[lane].chain[k] % POOL];
    return 0;
}

/* ---- names ---- */
const char *note_name(uint32_t p, char *b)
{
    if (p > 127u) { b[0] = b[1] = b[2] = '-'; b[3] = 0; return b; }
    b[0] = ROOT_NAME[p % 12u][0];
    b[1] = ROOT_NAME[p % 12u][1] ? '#' : '-';
    b[2] = p >= 12u ? (char)('0' + p / 12u - 1u) : '-';
    b[3] = 0;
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
    case F_EUC_MODE: put_str(b, EUC_MODE[v >= 0 && v < 3 ? v : 0]); return b;
    case F_ROOT: put_str(b, ROOT_NAME[(uint32_t)v % 12u]); return b;
    case F_SCALE: put_str(b, SCALE_NAME[(uint32_t)v < NSCALE ? (uint32_t)v : 0]); return b;
    case F_PCT: { char *e = put_num(b, v); e[0] = '%'; e[1] = 0; return b; }
    default: put_num(b, v); return b;
    }
}

/* ---- the set: saved in the module's first flash bank ---- */
#define SET_MAGIC 0x3151534Fu                           /* "OSQ1" */
static struct {
    uint32_t magic;
    struct oss_set set;
    lane_t lanes[NLANE];
    mod_t pool[POOL];
} save_buf;

static void copy(void *d, const void *s, uint32_t n)
{
    uint8_t *a = d;
    const uint8_t *b = s;
    while (n--) *a++ = *b++;
}

int seq_save(void)
{
    if (!HB_HOST_HAS(H, bank_save)) return -1;
    save_buf.magic = SET_MAGIC;
    save_buf.set = set;
    copy(save_buf.lanes, lanes, sizeof lanes);
    copy(save_buf.pool, pool, sizeof pool);
    return H->bank_save(&save_buf, sizeof save_buf) < 0 ? -1 : 0;
}

int seq_load(void)
{
    uint32_t i, k;
    if (!HB_HOST_HAS(H, bank_load) || H->bank_load(&save_buf, sizeof save_buf) != 0 || save_buf.magic != SET_MAGIC)
        return -1;
    for (i = 0; i < POOL; i++)
        if (save_buf.pool[i].type >= M_NTYPES) return -1;
    for (i = 0; i < NLANE; i++) {
        if (save_buf.lanes[i].n > MAXCHAIN) return -1;
        for (k = 0; k < save_buf.lanes[i].n; k++)
            if (save_buf.lanes[i].chain[k] >= POOL) return -1;
    }
    set = save_buf.set;
    copy(lanes, save_buf.lanes, sizeof lanes);
    copy(pool, save_buf.pool, sizeof pool);
    return 0;
}

/* ---- the first set: something playing from the start ---- */
static void write_steps(mod_t *m, const uint8_t *notes)
{
    uint32_t s;
    for (s = 0; s < NSTEP; s++) m->st[s] = notes[s];
}

void seq_init(void)
{
    static const uint8_t BASS[NSTEP] = {48, REST, 51, REST, 48, REST, 53, REST, 46, REST, 51, REST, 48, REST, 55, 53};
    static const uint8_t LEAD[NSTEP] = {60, REST, REST, 63, REST, REST, 67, REST, 65, REST, REST, 63, REST, 62, REST, REST};
    uint32_t i;
    for (i = 0; i < POOL; i++) pool[i].type = M_NONE;
    for (i = 0; i < NLANE; i++) { lanes[i].n = 0; lanes[i].len = NSTEP; lanes[i].div = 1u; lanes[i].dest = DEST_OFF; lanes[i].mute = 0; }
    if (seq_load() != 0) {
        /* lane 1: a bass line into a scale, on the voice */
        seq_insert(0, 0, M_STEPS);
        write_steps(lane_steps(0), BASS);
        seq_insert(0, 1, M_TRANSPOSE);
        mod_set(&pool[lanes[0].chain[1]], 0, 7);        /* up a fifth, every 4th step */
        mod_set(&pool[lanes[0].chain[1]], 1, 4);
        seq_insert(0, 2, M_QUANT);
        lanes[0].dest = DEST_VOICE;
        /* lane 2: euclid pulses, thinned by chance, an octave up */
        seq_insert(1, 0, M_EUCLID);
        seq_insert(1, 1, M_CHANCE);
        seq_insert(1, 2, M_TRANSPOSE);
        /* lane 3: a lead, only where 7 pulses fall, at half speed */
        seq_insert(2, 0, M_STEPS);
        write_steps(lane_steps(2), LEAD);
        seq_insert(2, 1, M_EUCLID);
        mod_set(&pool[lanes[2].chain[1]], 0, 7);
        mod_set(&pool[lanes[2].chain[1]], 3, 1);        /* KEEP */
        lanes[2].div = 2u;
    }
    seq_preview();
}
