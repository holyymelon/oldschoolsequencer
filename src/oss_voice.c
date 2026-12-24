/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's voices: a pool of 10 for the tracks' notes and one for the keys. A voice plays with the sound of the
 * track whose note it is, in that sound's engine (oss_sound.c names the knobs):
 *   ANALOG   two oscillators (saw, square, triangle, sine; SHAPE a square's width or a fold), OSC 2 tuned against
 *            OSC 1 and hard-synced to it if asked, a sub square, noise; a filter (low 12 or 24 dB, high, band) with
 *            its own drive and envelope; the amp's envelope; LFO 1 to the pitch and cutoff, LFO 2 to the loudness,
 *            the shapes and the mix
 *   FM       four sine operators in one of 8 algorithms, OP 4 with feedback; each its ratio, level and decay
 *            (modulators blooming in with BLOOM); brightness from BRIGHT, the velocity (TOUCH) and the LFO (SWEEP)
 *   SWARM    ANALOG with OSC 1 up to 7 times, detuned, the pairs spread left and right (each side its own filter);
 *            28 oscillators in all, the quietest swarms thinned to 5 or 3 (faded) when many sound
 *   WAVETABLE ANALOG with both oscillators reading a table of 4 frames (oss_tables.h), between them by POSITION
 *   RESONATOR six two-pole modes of a body, struck, plucked, bowed or breathed into; ringing on, RELEASE damping
 *   TEXTURE  noise through three resonant bands on the note (or a chord on it), wandering, in gusts
 *   CHIP     a Game Boy's channel: a pulse (12, 25, 50 %), a 4-bit wave of 32 steps, or noise from a 15- or 7-bit
 *            shift register; its loudness in 16 steps, falling or rising (FADE); the pitch running off (SWEEP);
 *            ARP: a chord on the one voice, flickering through its notes 10 to 60 times a second
 *   every    DRIFT (each note a little out, wandering) and TAPE (its track's wow and flutter) on the pitch
 *   DRUMS    kick and tom (a sine falling in pitch, a click), snare (a body and filtered noise), hat (six squares
 *            and noise, high-passed; open, it rings, and a closed one in the same kit cuts it), clap (bursts of
 *            filtered noise, then its tail), rim (two short sines, a click), cowbell (two squares, band-passed),
 *            cymbal (higher squares and noise, ringing), FM blip (a sine moving another, falling fast), metal (sines
 *            at odd ratios, moving each other); KIT: the note picks the drum
 *   lanes    the drum machine's 8 lanes, each a voice of its own (a lane's hit cuts its last), outside the pool
 *   a note   its velocity (VELOCITY: how much), ACCENT (louder, the filter's envelope deeper), SLIDE (glides to
 *            it on the voice still sounding), a step's own cutoff and decay
 *   the pool a track's notes are mono (each cuts the one before); a chord's or an echo's, and a KIT's, take voices
 *            of their own: a free one, else the quietest let go, else the oldest (a sounding one's last sample fading
 *            out over 5 ms: no click)
 *   a track  its voices summed (and their sides: left minus right), then its own DRIVE, CRUSH, LO-FI, TAPE and PAN,
 *            into the stereo mix and the sends
 *   two cores when fm1-dock offers its second core, it plays half the voices while this one plays the rest */
#include "oss_eng.h"
#include "oss_tables.h"

/* what plays now, for the screen */
volatile uint8_t now_note[NSEQ], now_gate[NSEQ], played[NSEQ];
volatile uint32_t voice_count[NSEQ];
volatile uint8_t last_vel[NSEQ], last_gate[NSEQ];

#define NHELD 8u
static uint8_t held[NHELD], n_held;                     /* the keys held, oldest first (main loop) */

#ifdef RECESS
#define NPOOL 2u                                         /* (RECESS: the lanes play on their own voices; two kept spare) */
#else
#define NPOOL 10u
#endif
#define KEYV NPOOL                                       /* the keys' voice */
static const uint8_t LANE_POOL[4] = {5, 5, 4, 3};       /* (LANES: the most of the ten its synth lanes' notes ring on, by how far
                                                         *  the load has eased) */
#define LV0 (NPOOL + 1u)                                 /* the lanes' voices: LV0 + lane */
#ifdef RECESS
#define NVO (LV0 + NLANE)
#else
#define NVO LV0                                          /* (OLDSCHOOL: no lanes' voices of their own: a lane's notes are the ten's) */
static uint8_t hold_v[NLANE];                           /* (a HOLD lane's held voice, of the ten) */
#endif
typedef struct {
    /* the keys (KEYV only): main loop writes (the pitch before the strike), render reads */
    volatile uint8_t k_note, k_gate;
    volatile uint32_t k_trig;
    uint32_t k_seen;
    /* a note (render only) */
    uint8_t note, trk, accent, slide, lockc, lockd, fresh;
    uint8_t lkn, lkp[VLK], lkv[VLK];                    /* its step's locks, knob and value */
#ifdef RECESS
    float lf1, lf2;                                     /* (its lane's filter) */
    float ms[8], ly[6];                                 /* (a drum machine's own; the LAYER's: phase, level, fall, filter) */
    /* (a note waiting for its sample in this block: what sounds plays on till then) */
    uint8_t pd_on, pd_at, pd_note, pd_acc, pd_lkn, pd_lockc, pd_lockd, pd_lkp[6], pd_lkv[6];
    int32_t pd_gate;
    float pd_vel;
#endif
    uint8_t astage, fstage, op_up;                      /* envelopes' stages: 0 idle, 1 attack, 2 decay, 3 release */
    int32_t gate_left;                                  /* samples until it lets go; 0 let go */
    uint32_t age;                                       /* when it began (to steal the oldest) */
    float vel;                                          /* its velocity, 0..1 */
    float pitch;                                        /* the gliding pitch, in semitones */
    uint8_t eng, uni_n, dk_t;                           /* the engine it played last; SWARM: how many it may play (3 5 7);
                                                         * the track a stolen note's tail goes to */
    uint16_t dk_n, drn;                                 /* that tail's samples left; DRIFT: blocks until it heads elsewhere */
    float ph[8], sub;                                   /* oscillators', operators' or a hat's phases, 0..1 */
    float aenv, fenv;                                   /* the amp's and the filter's envelopes */
    float lfo1, lfo2, lfo_r;                            /* LFO phases; LFO 1's random value */
    float f[4];                                         /* filter states (SWARM wide: its left half's) */
    float op[4], fb1, fb2;                              /* FM: the operators' envelopes, OP 4's last two outputs */
    float penv, nenv, clock;                            /* DRUMS: the pitch's and the noise's envelopes, time since */
    uint8_t choke;                                      /* an open hat a closed one cut: going, fast */
    uint32_t noise;
    float dc_x, dc_y;                                   /* the DC blocker's last input and output */
    float pofs;                                         /* DRIFT and TAPE: the pitch's offset this block (semitones) */
    float dr, drt;                                      /* DRIFT: its offset now, and where it's heading */
    float uni[3];                                       /* SWARM: its outer pairs' gains (thinned: fading out) */
    float m1[6], m2[6];                                 /* RESONATOR: the modes' last two; TEXTURE: the bands' filters;
                                                         * SWARM wide: its right half's filter */
    float wd[3], wt[3];                                 /* TEXTURE: each band's wander, where it's heading; SWARM: MOTION */
    float exc, pk[3], tl[2];                            /* RESONATOR: the strike's time, the exciter's filter; TEXTURE: the
                                                         * gust, pink noise's states, TONE's (mid, side) */
    float last_y, dk_y, loud;                           /* its last sample out; a stolen note's tail; how loud it is now */
    float cph;                                          /* CHIP: where its flicker is; its notes (a chord's), how many */
    uint16_t lfsr;
    uint8_t cn[4], cnn;
#ifndef RECESS
    float vel_to;                                       /* (a HOLD lane's: the velocity it swells or softens to; last: the
                                                         *  others' places as they were, the RAM code's reach) */
#endif
} voice_t;
static voice_t VO[NVO];
#ifndef RECESS
static void lane_keys(void);
static uint8_t lane_sw;                                 /* (a voice of the ten playing a lane's SWARM) */
#endif
static volatile uint8_t lane_req[NLANE], lane_req_vel[NLANE], lane_req_note[NLANE];   /* the keys' lane hits (main loop counts) */
static volatile uint8_t lane_off_req[NLANE];            /* (a held lane's key let go: its note let go; main loop counts) */
static uint8_t lane_off_seen[NLANE];
static uint8_t lane_seen[NLANE];
static volatile uint32_t hush_req;                       /* (main loop counts: every voice silent at once) */
static uint32_t hush_seen;
static uint8_t main_of[NTRACK];                         /* the voice playing each track's mono notes (NPOOL: none) */
volatile uint8_t load_pct, load_top, guard_lvl;
static uint8_t g_over, g_cut;                           /* blocks over in a row; a tail to cut this block */
static uint16_t g_calm;                                 /* blocks at ease in a row */
static float g_top;
static const uint8_t SW_BUDGET[4] = {28, 21, 14, 14};   /* SWARM's oscillators in all, by how far it has eased */
static const uint8_t V_CAP[4] = {NPOOL, NPOOL, 8, 6};   /* voices that may sound at once */
static uint32_t ages;
static volatile uint8_t key_trk;

/* a block: each core sums its voices per track; then each track's own, into the stereo mix and the sends */
#ifdef RECESS
static float bus0[NSEQ][BLK];                           /* (RECESS: one set: a track's voices all on one core, each lane's */
#define bus1 bus0                                       /*  own voice; each track's bus from 0 by its first writer) */
#else
static float bus0[NSEQ][BLK], bus1[NSEQ][BLK];         /* (8-15: the lanes) */
#endif
static uint8_t Q[NSEQ][NS] __attribute__((aligned(4)));   /* each track's (and lane's) sound, as played this block */
static uint8_t q_ok[NSEQ];                              /* (Q's row: this block's) */
static uint32_t job_n;
static float mixl[BLK], mixr[BLK], snd_d[BLK], snd_r[BLK], snd_c[BLK];
static float ins_hold[NSEQ];                            /* LO-FI: the sample it holds, and for how long more */
static uint32_t ins_cnt[NSEQ];

static float polyblep(float t, float dt)               /* the step's correction near a jump, dt < 0.5 */
{
    if (t < dt) { t = t / dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static inline __attribute__((always_inline)) float softclip(float x)   /* tanh-like, smooth up to |x| = 3 */
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

static float lerp_tab(const float *t, uint32_t last, float x)   /* t[0..last+1], x in 0..last */
{
    uint32_t i;
    float f;
    if (x <= 0.0f) return t[0];
    if (x >= (float)last) return t[last];
    i = (uint32_t)x;
    f = x - (float)i;
    return t[i] + (t[i + 1u] - t[i]) * f;
}

static inline __attribute__((always_inline)) float sin_at(uint32_t i)   /* the sine's i-th of 2048, from its first quarter */
{
    uint32_t r = i & 511u;
    float v = i & 512u ? OSS_SINQ[512u - r] : OSS_SINQ[r];
    return i & 1024u ? -v : v;
}
static inline __attribute__((always_inline)) float sine_i(float ph)   /* ph in cycles: between the table's steps, */
{                                                       /* a straight line (truncated, its error was a noise floor; FM multiplied it) */
    float x = ph * 2048.0f, f;
    int32_t i = (int32_t)x;
    if (x < (float)i) i--;                              /* (floor, below 0 too) */
    f = x - (float)i;
    {
        float a = sin_at((uint32_t)i & 2047u), b = sin_at((uint32_t)(i + 1) & 2047u);
        return a + (b - a) * f;
    }
}
static float sine(float ph) { return sine_i(ph); }

static float rnd_f(voice_t *v)                          /* white noise, -1..1 */
{
    v->noise ^= v->noise << 13;
    v->noise ^= v->noise >> 17;
    v->noise ^= v->noise << 5;
    return (float)(int32_t)v->noise * (1.0f / 2147483648.0f);
}

static float fold(float x)                             /* folded back into -1..1 */
{
    if (x > 1.0f) x = 2.0f - x;
    if (x < -1.0f) x = -2.0f - x;
    if (x > 1.0f) x = 2.0f - x;
    if (x < -1.0f) x = -2.0f - x;
    return x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x;
}

static float wave(uint32_t w, float t, float dt, float shape)   /* one band-limited oscillator */
{
    float y;
    switch (w) {
    case 1: {                                           /* square: SHAPE its width, 50 % .. 95 % */
        float pw = 0.5f + shape * 0.45f, t2 = t - pw;
        if (t2 < 0.0f) t2 += 1.0f;
        return (t < pw ? 1.0f : -1.0f) + polyblep(t, dt) - polyblep(t2, dt);
    }
    case 2: y = t < 0.5f ? 4.0f * t - 1.0f : 3.0f - 4.0f * t; break;
    case 3: y = sine(t); break;
    default: y = 2.0f * t - 1.0f - polyblep(t, dt); break;
    }
    return shape > 0.004f ? fold(y * (1.0f + shape * 3.0f)) : y;
}

/* an envelope a sample: attack (to 1), decay (to sustain), release; gate let go: release */
static void adsr(float *e, uint8_t *st, uint32_t gate, float ca, float cd, float sus, float cr)
{
    if (!gate && (*st == 1u || *st == 2u)) *st = 3u;
    switch (*st) {
    case 1u: *e += (1.3f - *e) * ca; if (*e >= 1.0f) { *e = 1.0f; *st = 2u; } break;
    case 2u: *e += (sus - *e) * cd; break;
    case 3u: *e -= *e * cr; if (*e < 0.001f) { *e = 0.0f; *st = 0u; } break;   /* (60 dB down: done) */
    default: break;
    }
}

static float semis(uint8_t v) { int32_t s = (int32_t)v - 64; return (float)(s < -24 ? -24 : s > 24 ? 24 : s); }
static float cents(uint8_t v) { return (float)((int32_t)v - 64) * (50.0f / 64.0f / 100.0f); }   /* in semitones */
static float inc_of(float p) { return lerp_tab(OSS_INC, 127u, p < 0.0f ? 0.0f : p > 127.0f ? 127.0f : p); }

static float lfo_wave(uint32_t w, float ph, float r)   /* -1..1 */
{
    switch (w) {
    case 1: return ph < 0.5f ? 1.0f : -1.0f;
    case 2: return 1.0f - 2.0f * ph;
    case 3: return r;
    default: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    }
}

/* the filter: a zero-delay state-variable stage; returns low, band in *bp */
static float svf(float x, float g, float k, float *ic1, float *ic2, float *bp)
{
    float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2, v3 = x - *ic2, v1, v2;
    v1 = a1 * *ic1 + a2 * v3;
    v2 = *ic2 + a2 * *ic1 + a3 * v3;
    *ic1 = 2.0f * v1 - *ic1;
    *ic2 = 2.0f * v2 - *ic2;
    *bp = v1;
    return v2;
}

static void begin(voice_t *v, uint32_t *gate, float *target)   /* the note's start, and whether it is held */
{
    if (v == &VO[KEYV]) {
        if (v->k_trig != v->k_seen) { v->k_seen = v->k_trig; v->fresh = 2u; }
        v->note = v->k_note;
        *target = (float)v->k_note;
        *gate = v->k_gate;
    } else {
        *target = (float)v->note;
        *gate = v->gate_left > 0;
    }
}

static void glide(voice_t *v, const uint8_t *q, float target)
{
    v->pitch += (target - v->pitch) * (v->slide ? OSS_GLIDE[40] : OSS_GLIDE[q[S_GLIDE]]);
}

static float level_of(const voice_t *v, const uint8_t *q)   /* LEVEL, the velocity as VELOCITY asks, ACCENT */
{
    float sens = (float)q[S_VELO] * (1.0f / 127.0f), vel = v == &VO[KEYV] ? 0.8f : v->vel;
    return (float)q[S_LEVEL] * (1.0f / 127.0f) * (1.0f - sens + sens * vel) * (v->accent ? 1.3f : 1.0f);
}

static float sqrt_f(float x)                            /* (no libm on the chip) */
{
    union { float f; uint32_t u; } c;
    float y;
    if (x <= 0.0f) return 0.0f;
    c.f = x; c.u = 0x1FBD1DF5u + (c.u >> 1);            /* a first guess, then Newton twice */
    y = c.f;
    y = 0.5f * (y + x / y);
    return 0.5f * (y + x / y);
}

/* LADDER: four one-poles, the last fed back round (RESONANCE: 0 .. 3.9), its answer solved, then the input rounded.
 * (The new parts are calls, out of the old ones' way: the flash cache holds what the old sounds run, as before) */
#define COLD __attribute__((noinline))
static COLD float ladder(float x, float g, float k, float *st)
{
    float G = g / (1.0f + g), G2 = G * G, B = 1.0f - G, kl = (2.0f - k) * 2.0f, u, s4, vv, y;
    s4 = (G2 * G2 * x + B * (G2 * G * st[0] + G2 * st[1] + G * st[2] + st[3])) / (1.0f + kl * G2 * G2);
    u = softclip(x - kl * s4);
    vv = (u - st[0]) * G; y = vv + st[0]; st[0] = y + vv;
    vv = (y - st[1]) * G; y = vv + st[1]; st[1] = y + vv;
    vv = (y - st[2]) * G; y = vv + st[2]; st[2] = y + vv;
    vv = (y - st[3]) * G; y = vv + st[3]; st[3] = y + vv;
    return y * (1.0f + kl * 0.3f);                      /* (the low end it loses as it rings: some of it back) */
}

static COLD float notch(float x, float g, float k, float *st)
{
    float bp;
    svf(x, g, k, &st[0], &st[1], &bp);
    return x - k * bp;
}
__attribute__((always_inline)) static inline float filt(uint32_t type, float x, float g, float k, float *st)   /* the filter */
{
    float bp, y;
    if (type >= FT_LADDER) return type == FT_LADDER ? ladder(x, g, k, st) : notch(x, g, k, st);   /* (the new ones: calls) */
    switch (type) {
    case FT_LOW12: y = svf(x, g, k, &st[0], &st[1], &bp); break;
    case FT_HIGH: { float lp = svf(x, g, k, &st[0], &st[1], &bp); y = x - k * bp - lp; break; }
    case FT_BAND: svf(x, g, k, &st[0], &st[1], &bp); y = bp * k; break;
    default: y = svf(svf(x, g, 1.41421356f, &st[0], &st[1], &bp), g, k, &st[2], &st[3], &bp); break;
    }
    return y;
}

#ifndef RECESS
/* each voice's own 512 samples: a COMB's echo, or an ORGAN's two tables (OLDSCHOOL) */
#define VB_LEN 512u
static int16_t vbuf[NVO][VB_LEN];
static uint32_t vb_key[NVO];                            /* what it holds: 0 nothing, 1 a COMB's echo, 2.. an ORGAN's drawbars */
static uint16_t vb_w[NVO];                              /* (COMB: where it writes) */
static COLD float comb_tap(int16_t *cb, uint32_t w, uint32_t mask, float d, float fb, float x, float *lp)
{                                                       /* COMB: what it heard d samples ago, a little darker, fed back; the new one kept */
    float rp = (float)w - d, f, y;
    int32_t i0 = (int32_t)rp;
    uint32_t a, b;
    if (rp < (float)i0) i0--;
    f = rp - (float)i0;
    a = (uint32_t)i0 & mask; b = (a + 1u) & mask;
    *lp += 0.65f * (((float)cb[a] + (float)(cb[b] - cb[a]) * f) * (1.0f / 4096.0f) - *lp);
    y = x + fb * *lp;
    y = y > 7.9f ? 7.9f : y < -7.9f ? -7.9f : y;
    cb[w & mask] = (int16_t)(y * 4096.0f);
    return y;
}
#endif

/* PHASE DISTORTION: a sine read through a bent phase (Casio's CZ): how far bent this block, then each sample */
typedef struct { uint32_t w; float m, im, in, r; } pdo_t;
static COLD void pd_pick(pdo_t *o, uint32_t w, float d, float inc)
{
    float lim = inc * 2.5f;                             /* (the steep part: two and a half samples at least, not to alias) */
    d = d < 0.0f ? 0.0f : d > 1.0f ? 1.0f : d;
    o->w = w % PW_N; o->r = 1.0f;
    switch (o->w) {
    case PW_SAW: case PW_SQUARE: case PW_SAWPULSE: o->m = 0.5f - 0.49f * d; if (o->m < lim) o->m = lim; break;
    case PW_PULSE: o->m = 1.0f - 0.97f * d; if (o->m < lim * 2.0f) o->m = lim * 2.0f; if (o->m > 1.0f) o->m = 1.0f; o->r = 1.0f / o->m; break;
    case PW_DSINE: o->m = 0.9f * d * (1.0f / 12.566371f); break;
    default: {                                          /* the resonant three: a sine up to 15 times the note, never past 0.45 fs */
        float r = 1.0f + d * 14.0f, rmax = 0.45f / (inc > 1e-5f ? inc : 1e-5f);
        o->r = r < rmax ? r : rmax; o->m = 0.5f;
        break;
    }
    }
    o->im = 0.5f / o->m; o->in = 0.5f / (1.0f - o->m + 1e-6f);
    if (o->w == PW_SAWPULSE) { float w2 = 1.0f - 0.97f * d; o->r = 1.0f / (w2 < lim * 4.0f ? lim * 4.0f : w2); }
}
static COLD float pd_run(const pdo_t *o, float t)
{
    float ph, tt;
    switch (o->w) {
    case PW_SAW: ph = t < o->m ? t * o->im : 0.5f + (t - o->m) * o->in; break;   /* up fast, down slow */
    case PW_SQUARE:                                     /* each half: up fast, then held */
        tt = t < 0.5f ? t : t - 0.5f;
        ph = (t < 0.5f ? 0.0f : 0.5f) + (tt < o->m ? tt * o->im : 0.5f);
        break;
    case PW_PULSE: ph = t < o->m ? t * o->r : 1.0f; break;   /* a whole cycle fast, then held */
    case PW_DSINE: ph = t + o->m * sine(2.0f * t); break;   /* twice a cycle faster, then slower */
    case PW_SAWPULSE:                                   /* a saw's half, then a pulse's */
        if (t < 0.5f) { float u = t * 2.0f; ph = 0.5f * (u < o->m ? u * o->im : 0.5f + (u - o->m) * o->in); }
        else { tt = (t - 0.5f) * 2.0f * o->r; ph = 0.5f + 0.5f * (tt < 1.0f ? tt : 1.0f); }
        break;
    default: {                                          /* RESONANT: the high sine started each cycle, under a window */
        float wnd = o->w == PW_RES1 ? 1.0f - t : o->w == PW_RES2 ? (t < 0.5f ? 2.0f * t : 2.0f - 2.0f * t) : (t < 0.5f ? 1.0f : 2.0f - 2.0f * t);
        return wnd * (1.0f - sine(t * o->r + 0.25f)) - (o->w == PW_RES3 ? 0.75f : 0.5f);
    }
    }
    return sine(ph + 0.75f);                            /* (-cos: from the bottom, as the CZ) */
}
float pd_sample(uint32_t w, float d, float t)           /* (the drawings) */
{
    pdo_t o;
    pd_pick(&o, w, d, 0.002f);
    return pd_run(&o, t - (float)(int32_t)t);
}
static inline __attribute__((always_inline)) float wrap1(float t) { t -= (float)(int32_t)t; return t < 0.0f ? t + 1.0f : t; }

/* WAVETABLE: a table's position, between two of its frames; above ~600 Hz its 8-harmonic copy takes over */
typedef struct { const int16_t *a, *b, *ha, *hb; float ff, mb, mir; } wtsel_t;   /* (mir: not 0, only the first half is kept) */
static void wt_pick(wtsel_t *w, uint32_t tab, float pos, float inc)
{
    float fp = (pos < 0.0f ? 0.0f : pos > 1.0f ? 1.0f : pos) * 3.0f, hi = inc * 32.0f;
    uint32_t f = (uint32_t)fp;
    if (f > 2u) f = 2u;
    tab %= NWT;
    w->ff = fp - (float)f;
    w->mir = (float)OSS_WT_AT[tab].mirror;
    { const int16_t *p = OSS_WT_AT[tab].mirror ? OSS_WT2[OSS_WT_AT[tab].at][f] : OSS_WT1[OSS_WT_AT[tab].at][f];
      w->a = p; w->b = p + (OSS_WT_AT[tab].mirror ? 130 : 256); }
    w->ha = OSS_WTH[tab][f]; w->hb = OSS_WTH[tab][f + 1u];
    w->mb = hi < 0.32f ? 0.0f : hi > 0.45f ? 1.0f : (hi - 0.32f) * (1.0f / 0.13f);   /* (32 harmonics past 14-20 kHz) */
}
static float wt_osc(const wtsel_t *w, float ph)
{
    float x = ph * 256.0f, fr, y0, y1 = 0.0f, sg = 1.0f;
    uint32_t i, j;
    if (w->mir != 0.0f && x > 128.0f) { x = 256.0f - x; if (x < 0.0f) x = 0.0f; sg = w->mir; }   /* (the second half: read back) */
    i = (uint32_t)x & 255u; j = (i + 1u) & 255u;
    fr = x - (float)(uint32_t)x;
    if (w->mb < 1.0f) {
        float a = (float)w->a[i] + (float)(w->a[j] - w->a[i]) * fr, b = (float)w->b[i] + (float)(w->b[j] - w->b[i]) * fr;
        y0 = (a + (b - a) * w->ff) * sg;
    } else y0 = 0.0f;
    if (w->mb > 0.0f) {
        float xh = ph * 64.0f, fh = xh - (float)(uint32_t)xh;
        uint32_t ih = (uint32_t)xh & 63u, jh = (ih + 1u) & 63u;
        float a = (float)w->ha[ih] + (float)(w->ha[jh] - w->ha[ih]) * fh, b = (float)w->hb[ih] + (float)(w->hb[jh] - w->hb[ih]) * fh;
        y1 = a + (b - a) * w->ff;
    }
    return (y0 + (y1 - y0) * w->mb) * (1.0f / 32767.0f);
}
float wt_sample(uint32_t table, float pos, float ph)
{
    wtsel_t w;
    wt_pick(&w, table, pos, 0.0f);
    return wt_osc(&w, ph - (float)(int32_t)ph);
}

/* ---- ANALOG, and the two built on it: SWARM (OSC 1 many times, detuned, spread left and right: each side its own
 * filter) and WAVETABLE (both oscillators from a table) ---- */
static const float SW_OFF[3] = {0.22f, 0.55f, 1.0f};   /* the pairs' detune, of DETUNE's (the outer ones farthest) */
static void run_sub(voice_t *v, uint32_t n, const uint8_t *q, uint32_t gate, float target, float *bus, float *side, uint32_t e)
{
    uint32_t i, k, w1 = q[A_WAVE1] & 3u, w2 = q[A_WAVE2] & 3u, type = q[A_FTYPE] & 3u, sync = q[A_SYNC] & 1u, wide = 0;
    float l1, l2, p, inc1, inc2, sub_dt, sh1, sh2, mix, cut, g, k2, fdrive, level, trem, inc_s[7], ug[7], norm = 1.0f, width = 0.0f;
    float m_sub = (float)q[A_SUB] * (1.0f / 127.0f), m_noise = (float)q[A_NOISE] * (1.0f / 127.0f);
    float fa = OSS_ENV[q[A_FA]], fd = OSS_ENV[q[A_FD]], fs = (float)q[A_FS] * (1.0f / 127.0f), fr = OSS_ENV[q[A_FR]];
    float aa = OSS_ENV[q[A_AA]], ad = OSS_ENV[q[A_AD]], as = (float)q[A_AS] * (1.0f / 127.0f), ar = OSS_ENV[q[A_AR]];
    wtsel_t ws1, ws2;
    if (v->fresh) { if (!v->slide || v->fresh == 2u) { v->astage = v->fstage = 1u; } v->fresh = 0; }
    if (!v->astage && !gate) { v->pitch = target; return; }
    glide(v, q, target);
    v->lfo1 += OSS_LFO[q[A_L1RATE]] * (float)n;         /* the LFOs, once a block */
    if (v->lfo1 >= 1.0f) { v->lfo1 -= 1.0f; v->lfo_r = rnd_f(v); }
    v->lfo2 += OSS_LFO[q[A_L2RATE]] * (float)n;
    if (v->lfo2 >= 1.0f) v->lfo2 -= 1.0f;
    l1 = lfo_wave(q[A_L1WAVE] & 3u, v->lfo1, v->lfo_r);
    l2 = lfo_wave(0, v->lfo2, 0.0f);
    {
        float d = (float)q[A_L1PITCH] * (1.0f / 127.0f);
        p = v->pitch + semis(q[S_TUNE]) + cents(q[S_FINE]) + l1 * d * d * 12.0f + v->pofs;
    }
    inc1 = inc_of(p);
    inc2 = inc_of(p + semis(q[A_TUNE2]) + cents(q[A_DETUNE2]));
    sub_dt = inc1 * 0.5f;
    sh1 = (float)q[A_SHAPE1] * (1.0f / 127.0f) + l2 * (float)q[A_L2SHAPE] * (0.5f / 127.0f);
    sh2 = (float)q[A_SHAPE2] * (1.0f / 127.0f) + l2 * (float)q[A_L2SHAPE] * (0.5f / 127.0f);
    sh1 = sh1 < 0.0f ? 0.0f : sh1 > 1.0f ? 1.0f : sh1;
    sh2 = sh2 < 0.0f ? 0.0f : sh2 > 1.0f ? 1.0f : sh2;
    mix = (float)q[A_MIX] * (1.0f / 127.0f) + l2 * (float)q[A_L2MIX] * (0.5f / 127.0f);
    mix = mix < 0.0f ? 0.0f : mix > 1.0f ? 1.0f : mix;
    if (e == E_SWARM) {                                 /* the swarm: the centre, then pairs either side of it */
        uint32_t ch = q[W_VOICES] >= 3u ? v->cnn : 0u, nv = ch ? 5u : q[W_VOICES] % 3u * 2u + 3u, cap = v->uni_n < nv ? v->uni_n : nv;
        float d = (float)q[W_DETUNE] * (1.0f / 127.0f), m = (float)q[W_MOTION] * (1.0f / 127.0f), spread, breath, tot = 1.0f;
        spread = d * d * 0.7f + l2 * (float)q[A_L2MIX] * (0.3f / 127.0f);
        v->wd[0] += (0.07f + m * 0.45f) * (float)n * (1.0f / 44100.0f);
        if (v->wd[0] >= 1.0f) v->wd[0] -= 1.0f;
        breath = m * 0.35f * sine(v->wd[0]);            /* MOTION: the spread breathes, the pairs against each other */
        inc_s[0] = inc1; ug[0] = 1.0f;
        for (k = 0; k < 3u; k++) {
            float o = spread * SW_OFF[k] * (1.0f + ((k & 1u) ? -breath : breath)), tg = 2u * k + 3u <= cap ? 1.0f : 0.0f, c = 0.0f;
            if (ch > 1u) {                              /* CHORD: each other note of it a pair, around its own pitch */
                tg = k + 1u < ch ? 1.0f : 0.0f;
                if (k + 1u < ch) c = (float)((int32_t)v->cn[k + 1u] - (int32_t)v->cn[0]);
            }
            v->uni[k] += tg > v->uni[k] ? 0.08f : tg < v->uni[k] ? -0.08f : 0.0f;   /* (thinned or back: faded, ~4 ms) */
            v->uni[k] = v->uni[k] < 0.0f ? 0.0f : v->uni[k] > 1.0f ? 1.0f : v->uni[k];
            inc_s[2u * k + 1u] = inc_of(p + c + o); inc_s[2u * k + 2u] = inc_of(p + c - o);
            ug[2u * k + 1u] = ug[2u * k + 2u] = v->uni[k];
            tot += 2.0f * v->uni[k];
        }
        norm = 1.6f / sqrt_f(tot);
        width = (float)q[W_WIDTH] * (1.0f / 127.0f);
        wide = width > 0.01f && side;
        mix = 0.0f;
    } else if (e == E_WAVE) {
        float pos = (float)q[T_POS] * (1.0f / 127.0f) + l2 * (float)q[A_L2SHAPE] * (0.5f / 127.0f);
        wt_pick(&ws1, q[T_TABLE], pos, inc1);
        wt_pick(&ws2, q[T_TABLE], pos + (float)((int32_t)q[T_OFFSET] - 64) * (0.5f / 64.0f), inc2);
    }
    /* the cutoff in semitones (0 = 8 Hz): the knob, its envelope (as it stood at the block's start), the key, LFO 1 */
    cut = (float)q[A_CUTOFF] * (135.0f / 127.0f)
        + v->fenv * ((float)((int32_t)q[A_FENV] - 64) + (v->accent ? 20.0f : 0.0f)) * (84.0f / 64.0f)
        + (v->pitch - 60.0f) * (float)q[A_KEY] * (1.0f / 127.0f)
        + l1 * (float)q[A_L1CUT] * (48.0f / 127.0f) + v->dr * 8.0f;
    g = lerp_tab(OSS_G, 143u, cut);
    k2 = 2.0f - (float)q[A_RES] * (1.94f / 127.0f);
    fdrive = 1.0f + (float)q[A_FDRIVE] * (4.0f / 127.0f);
    level = level_of(v, q) * 0.45f * (e == E_SWARM ? 0.63f : 1.0f);   /* (SWARM: 4 dB down, as loud as the rest held) */
    trem = 1.0f - (float)q[A_L2AMP] * (1.0f / 127.0f) * (0.5f + 0.5f * l2);
    for (i = 0; i < n; i++) {
        float t1 = v->ph[0], t2 = v->ph[1], o1, o2 = 0.0f, sb, x, y, xs = 0.0f, ys = 0.0f;
        if (e == E_SWARM) {
            float tot = 0.0f, dif = 0.0f;
            for (k = 0; k < 7u; k++) {
                float t = v->ph[k], o;
                if (ug[k] <= 0.0f) continue;
                o = wave(w1, t, inc_s[k], sh1) * ug[k];
                t += inc_s[k];
                if (t >= 1.0f) t -= 1.0f;
                v->ph[k] = t;
                tot += o;
                if (k) dif += (k & 1u) ? o : -o;        /* (the higher of each pair on the left) */
            }
            o1 = tot * norm; xs = dif * norm;
        } else if (e == E_WAVE) {
            o1 = wt_osc(&ws1, t1); o2 = wt_osc(&ws2, t2);
            v->ph[0] = t1 + inc1; v->ph[1] = t2 + inc2;
            if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
            if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        } else {
            o1 = wave(w1, t1, inc1, sh1);
            o2 = wave(w2, t2, inc2, sh2);
            v->ph[0] = t1 + inc1;
            v->ph[1] = t2 + inc2;
            if (v->ph[0] >= 1.0f) {
                v->ph[0] -= 1.0f;
                if (sync) v->ph[1] = v->ph[0] * inc2 / inc1;   /* OSC 2 starts again with OSC 1 */
            }
            if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        }
        {
            float u = v->sub, u2 = u - 0.5f;
            if (u2 < 0.0f) u2 += 1.0f;
            sb = (u < 0.5f ? 1.0f : -1.0f) + polyblep(u, sub_dt) - polyblep(u2, sub_dt);
        }
        v->sub += sub_dt;
        if (v->sub >= 1.0f) v->sub -= 1.0f;
        x = (o1 * (1.0f - mix) + o2 * mix + sb * m_sub + rnd_f(v) * m_noise) * 0.6f;
        if (fdrive > 1.01f) x = softclip(x * fdrive);
        if (wide) {                                     /* two halves, each filtered: left and right */
            float xa = (x + xs * 0.6f) * 0.5f, xb = (x - xs * 0.6f) * 0.5f, ya = filt(type, xa, g, k2, v->f), yb = filt(type, xb, g, k2, v->m1);
            y = ya + yb; ys = (ya - yb) * width;
        } else y = filt(type, x, g, k2, v->f);
        y = softclip(y * 1.5f);
        adsr(&v->fenv, &v->fstage, gate, fa, fd, fs, fr);
        adsr(&v->aenv, &v->astage, gate, aa, ad, as, ar);
        y *= v->aenv * level * trem;
        {                                               /* DC blocker, ~10 Hz */
            float d = y - v->dc_x + 0.9986f * v->dc_y;
            v->dc_x = y;
            v->dc_y = d;
            y = d;
        }
        bus[i] += y;
        if (wide) side[i] += ys * v->aenv * level * trem;
    }
    for (k = 0; k < 4u; k++)                            /* never run away */
        if (!(v->f[k] < 50.0f && v->f[k] > -50.0f) || !(v->m1[k] < 50.0f && v->m1[k] > -50.0f)) {
            for (i = 0; i < 4u; i++) v->f[i] = v->m1[i] = 0.0f;
            break;
        }
}

/* (the same with what came since: PHASE DISTORTION's oscillators, RING + FM, LADDER, COMB, NOTCH. A sound using none of
 * them runs run_sub above as it always did, its loop the old one, so the old sounds cost what they did) */
static COLD void run_subx(voice_t *v, uint32_t n, const uint8_t *q, uint32_t gate, float target, float *bus, float *side, uint32_t e)
{
    uint32_t i, k, w1 = q[A_WAVE1] & 3u, w2 = q[A_WAVE2] & 3u, type = q[A_FTYPE] < FT_N ? q[A_FTYPE] : FT_LOW12, sync = q[A_SYNC] & 1u, wide = 0;
    float l1, l2, p, inc1, inc2, sub_dt, sh1, sh2, mix, cut, g, k2, fdrive, level, trem, inc_s[7], ug[7], norm = 1.0f, width = 0.0f;
    float m_sub = (float)q[A_SUB] * (1.0f / 127.0f), m_noise = (float)q[A_NOISE] * (1.0f / 127.0f);
    float fa = OSS_ENV[q[A_FA]], fd = OSS_ENV[q[A_FD]], fs = (float)q[A_FS] * (1.0f / 127.0f), fr = OSS_ENV[q[A_FR]];
    float aa = OSS_ENV[q[A_AA]], ad = OSS_ENV[q[A_AD]], as = (float)q[A_AS] * (1.0f / 127.0f), ar = OSS_ENV[q[A_AR]];
    float ring = 0.0f, xfm = 0.0f;                      /* RING + FM: OSC 2 on OSC 1 (not SWARM's: it has no OSC 2) */
    wtsel_t ws1, ws2;
    pdo_t pd1, pd2;
#ifndef RECESS
    uint32_t vi = (uint32_t)(v - VO), comb = type == FT_COMB, cw = 0;
    float cfb = 0.0f, cnorm = 1.0f, cd = 2.0f;
    int16_t *cb = vbuf[vi];
    if (comb && (vb_key[vi] != 1u || (v->fresh && (!v->slide || v->fresh == 2u)))) {   /* (a new note: no echo of the last) */
        for (i = 0; i < VB_LEN; i++) cb[i] = 0;
        vb_key[vi] = 1u; vb_w[vi] = 0;
    }
#endif
    if (v->fresh) { if (!v->slide || v->fresh == 2u) { v->astage = v->fstage = 1u; } v->fresh = 0; }
    if (!v->astage && !gate) { v->pitch = target; return; }
    glide(v, q, target);
    v->lfo1 += OSS_LFO[q[A_L1RATE]] * (float)n;         /* the LFOs, once a block */
    if (v->lfo1 >= 1.0f) { v->lfo1 -= 1.0f; v->lfo_r = rnd_f(v); }
    v->lfo2 += OSS_LFO[q[A_L2RATE]] * (float)n;
    if (v->lfo2 >= 1.0f) v->lfo2 -= 1.0f;
    l1 = lfo_wave(q[A_L1WAVE] & 3u, v->lfo1, v->lfo_r);
    l2 = lfo_wave(0, v->lfo2, 0.0f);
    {
        float d = (float)q[A_L1PITCH] * (1.0f / 127.0f);
        p = v->pitch + semis(q[S_TUNE]) + cents(q[S_FINE]) + l1 * d * d * 12.0f + v->pofs;
    }
    inc1 = inc_of(p);
    inc2 = inc_of(p + semis(q[A_TUNE2]) + cents(q[A_DETUNE2]));
    sub_dt = inc1 * 0.5f;
    sh1 = (float)q[A_SHAPE1] * (1.0f / 127.0f) + l2 * (float)q[A_L2SHAPE] * (0.5f / 127.0f);
    sh2 = (float)q[A_SHAPE2] * (1.0f / 127.0f) + l2 * (float)q[A_L2SHAPE] * (0.5f / 127.0f);
    sh1 = sh1 < 0.0f ? 0.0f : sh1 > 1.0f ? 1.0f : sh1;
    sh2 = sh2 < 0.0f ? 0.0f : sh2 > 1.0f ? 1.0f : sh2;
    mix = (float)q[A_MIX] * (1.0f / 127.0f) + l2 * (float)q[A_L2MIX] * (0.5f / 127.0f);
    mix = mix < 0.0f ? 0.0f : mix > 1.0f ? 1.0f : mix;
    if (e == E_SWARM) {                                 /* the swarm: the centre, then pairs either side of it */
        uint32_t ch = q[W_VOICES] >= 3u ? v->cnn : 0u, nv = ch ? 5u : q[W_VOICES] % 3u * 2u + 3u, cap = v->uni_n < nv ? v->uni_n : nv;
        float d = (float)q[W_DETUNE] * (1.0f / 127.0f), m = (float)q[W_MOTION] * (1.0f / 127.0f), spread, breath, tot = 1.0f;
        spread = d * d * 0.7f + l2 * (float)q[A_L2MIX] * (0.3f / 127.0f);
        v->wd[0] += (0.07f + m * 0.45f) * (float)n * (1.0f / 44100.0f);
        if (v->wd[0] >= 1.0f) v->wd[0] -= 1.0f;
        breath = m * 0.35f * sine(v->wd[0]);            /* MOTION: the spread breathes, the pairs against each other */
        inc_s[0] = inc1; ug[0] = 1.0f;
        for (k = 0; k < 3u; k++) {
            float o = spread * SW_OFF[k] * (1.0f + ((k & 1u) ? -breath : breath)), tg = 2u * k + 3u <= cap ? 1.0f : 0.0f, c = 0.0f;
            if (ch > 1u) {                              /* CHORD: each other note of it a pair, around its own pitch */
                tg = k + 1u < ch ? 1.0f : 0.0f;
                if (k + 1u < ch) c = (float)((int32_t)v->cn[k + 1u] - (int32_t)v->cn[0]);
            }
            v->uni[k] += tg > v->uni[k] ? 0.08f : tg < v->uni[k] ? -0.08f : 0.0f;   /* (thinned or back: faded, ~4 ms) */
            v->uni[k] = v->uni[k] < 0.0f ? 0.0f : v->uni[k] > 1.0f ? 1.0f : v->uni[k];
            inc_s[2u * k + 1u] = inc_of(p + c + o); inc_s[2u * k + 2u] = inc_of(p + c - o);
            ug[2u * k + 1u] = ug[2u * k + 2u] = v->uni[k];
            tot += 2.0f * v->uni[k];
        }
        norm = 1.6f / sqrt_f(tot);
        width = (float)q[W_WIDTH] * (1.0f / 127.0f);
        wide = width > 0.01f && side;
        mix = 0.0f;
    } else if (e == E_WAVE) {
        float pos = (float)q[T_POS] * (1.0f / 127.0f) + l2 * (float)q[A_L2SHAPE] * (0.5f / 127.0f);
        wt_pick(&ws1, q[T_TABLE], pos, inc1);
        wt_pick(&ws2, q[T_TABLE], pos + (float)((int32_t)q[T_OFFSET] - 64) * (0.5f / 64.0f), inc2);
    } else if (e == E_PHASE) {                          /* SWEEP: the filter's envelope bends them too */
        float sw = (float)q[P_SWEEP] * (1.0f / 127.0f) * v->fenv;
        pd_pick(&pd1, q[P_WAVE1], sh1 + sw, inc1);
        pd_pick(&pd2, q[P_WAVE2], sh2 + sw, inc2);
    }
    if (e != E_SWARM) {
        ring = (float)q[A_RING] * (1.0f / 127.0f);
        xfm = (float)q[A_FM] * (1.0f / 127.0f) + v->fenv * (float)q[A_FMENV] * (1.0f / 127.0f);
        xfm = xfm > 1.2f ? 1.2f : xfm;
        xfm *= xfm * 0.8f;                              /* (cycles OSC 1 is pushed at most: 1.15) */
    }
    /* the cutoff in semitones (0 = 8 Hz): the knob, its envelope (as it stood at the block's start), the key, LFO 1 */
    cut = (float)q[A_CUTOFF] * (135.0f / 127.0f)
        + v->fenv * ((float)((int32_t)q[A_FENV] - 64) + (v->accent ? 20.0f : 0.0f)) * (84.0f / 64.0f)
        + (v->pitch - 60.0f) * (float)q[A_KEY] * (1.0f / 127.0f)
        + l1 * (float)q[A_L1CUT] * (48.0f / 127.0f) + v->dr * 8.0f;
    g = lerp_tab(OSS_G, 143u, cut);
    k2 = 2.0f - (float)q[A_RES] * (1.94f / 127.0f);
    fdrive = 1.0f + (float)q[A_FDRIVE] * (4.0f / 127.0f);
    level = level_of(v, q) * 0.45f * (e == E_SWARM ? 0.63f : 1.0f);   /* (SWARM: 4 dB down, as loud as the rest held) */
    trem = 1.0f - (float)q[A_L2AMP] * (1.0f / 127.0f) * (0.5f + 0.5f * l2);
#ifndef RECESS
    if (comb) {                                         /* COMB: an echo at the cutoff's pitch, fed back by RESONANCE */
        float ci = inc_of(cut), lim = wide ? 254.0f : 510.0f;
        cd = 1.0f / (ci > 1e-5f ? ci : 1e-5f) - 0.54f;  /* (the darkening's own half sample) */
        cd = cd > lim ? lim : cd < 2.0f ? 2.0f : cd;
        cfb = (float)q[A_RES] * (0.98f / 127.0f);
        cnorm = sqrt_f(1.0f - cfb * cfb * 0.8f);
        cw = vb_w[vi];
    }
#endif
    for (i = 0; i < n; i++) {
        float t1 = v->ph[0], t2 = v->ph[1], o1, o2 = 0.0f, sb, x, y, xs = 0.0f, ys = 0.0f;
        if (e == E_SWARM) {
            float tot = 0.0f, dif = 0.0f;
            for (k = 0; k < 7u; k++) {
                float t = v->ph[k], o;
                if (ug[k] <= 0.0f) continue;
                o = wave(w1, t, inc_s[k], sh1) * ug[k];
                t += inc_s[k];
                if (t >= 1.0f) t -= 1.0f;
                v->ph[k] = t;
                tot += o;
                if (k) dif += (k & 1u) ? o : -o;        /* (the higher of each pair on the left) */
            }
            o1 = tot * norm; xs = dif * norm;
        } else if (e == E_WAVE) {
            o2 = wt_osc(&ws2, t2);
            o1 = wt_osc(&ws1, xfm > 0.0f ? wrap1(t1 + xfm * o2) : t1);
            v->ph[0] = t1 + inc1; v->ph[1] = t2 + inc2;
            if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
            if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        } else if (e == E_PHASE) {
            o2 = pd_run(&pd2, t2);
            o1 = pd_run(&pd1, xfm > 0.0f ? wrap1(t1 + xfm * o2) : t1);
            v->ph[0] = t1 + inc1; v->ph[1] = t2 + inc2;
            if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
            if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        } else {
            o2 = wave(w2, t2, inc2, sh2);
            o1 = wave(w1, xfm > 0.0f ? wrap1(t1 + xfm * o2) : t1, inc1, sh1);
            v->ph[0] = t1 + inc1;
            v->ph[1] = t2 + inc2;
            if (v->ph[0] >= 1.0f) {
                v->ph[0] -= 1.0f;
                if (sync) v->ph[1] = v->ph[0] * inc2 / inc1;   /* OSC 2 starts again with OSC 1 */
            }
            if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        }
        {
            float u = v->sub, u2 = u - 0.5f;
            if (u2 < 0.0f) u2 += 1.0f;
            sb = (u < 0.5f ? 1.0f : -1.0f) + polyblep(u, sub_dt) - polyblep(u2, sub_dt);
        }
        v->sub += sub_dt;
        if (v->sub >= 1.0f) v->sub -= 1.0f;
        x = o1 * (1.0f - mix) + o2 * mix;
        if (ring > 0.0f) x = x * (1.0f - ring) + o1 * o2 * ring * 1.5f;
        x = (x + sb * m_sub + rnd_f(v) * m_noise) * 0.6f;
        if (fdrive > 1.01f) x = softclip(x * fdrive);
#ifndef RECESS
        if (comb) {
            if (wide) {
                float xa = (x + xs * 0.6f) * 0.5f, xb = (x - xs * 0.6f) * 0.5f;
                float ya = comb_tap(cb, cw, 255u, cd, cfb, xa, &v->f[0]) * cnorm, yb = comb_tap(cb + 256, cw, 255u, cd, cfb, xb, &v->m1[0]) * cnorm;
                y = ya + yb; ys = (ya - yb) * width;
            } else y = comb_tap(cb, cw, 511u, cd, cfb, x, &v->f[0]) * cnorm;
            cw++;
        } else
#endif
        if (wide) {                                     /* two halves, each filtered: left and right */
            float xa = (x + xs * 0.6f) * 0.5f, xb = (x - xs * 0.6f) * 0.5f, ya = filt(type, xa, g, k2, v->f), yb = filt(type, xb, g, k2, v->m1);
            y = ya + yb; ys = (ya - yb) * width;
        } else y = filt(type, x, g, k2, v->f);
        y = softclip(y * 1.5f);
        adsr(&v->fenv, &v->fstage, gate, fa, fd, fs, fr);
        adsr(&v->aenv, &v->astage, gate, aa, ad, as, ar);
        y *= v->aenv * level * trem;
        {                                               /* DC blocker, ~10 Hz */
            float d = y - v->dc_x + 0.9986f * v->dc_y;
            v->dc_x = y;
            v->dc_y = d;
            y = d;
        }
        bus[i] += y;
        if (wide) side[i] += ys * v->aenv * level * trem;
    }
#ifndef RECESS
    if (comb) vb_w[vi] = (uint16_t)(cw & 511u);
#endif
    for (k = 0; k < 4u; k++)                            /* never run away */
        if (!(v->f[k] < 50.0f && v->f[k] > -50.0f) || !(v->m1[k] < 50.0f && v->m1[k] > -50.0f)) {
            for (i = 0; i < 4u; i++) v->f[i] = v->m1[i] = 0.0f;
            break;
        }
}

/* ---- RESONATOR: six modes of a body (two-pole resonators), struck, plucked, bowed or breathed into ---- */
static const float MODE_ST[RM_N][6] = {                 /* each mode, in semitones above the note */
    {0.0f, 12.0f, 19.02f, 24.0f, 27.86f, 31.02f},       /* STRING: the harmonics */
    {0.0f, 17.55f, 29.21f, 37.91f, 44.85f, 50.64f},     /* BAR: free at both ends (1, 2.76, 5.40, 8.93 ...) */
    {-12.0f, 0.0f, 3.01f, 7.02f, 12.0f, 16.94f},        /* BELL: the hum, the prime, the tierce, the quint, the nominal */
    {0.0f, 17.27f, 28.39f, 36.38f, 42.89f, 48.34f},     /* BOWL: a singing bowl (1, 2.71, 5.15, 8.17 ...) */
    {0.0f, 14.57f, 25.05f, 32.74f, 38.75f, 43.73f},     /* GLASS: a wine glass (1, 2.32, 4.25, 6.63 ...) */
    {0.0f, 8.07f, 13.14f, 14.39f, 16.89f, 18.54f},      /* MEMBRANE: a drum's head (1, 1.59, 2.14, 2.30 ...) */
    {0.0f, 19.02f, 27.86f, 33.69f, 38.04f, 41.51f},     /* TUBE: closed at one end, the odd harmonics */
    {0.0f, 4.0f, 7.02f, 12.0f, 16.0f, 19.02f},          /* CHORD: a major chord, an octave up again */
};
float reson_mode(const uint8_t *q, uint32_t k, float *st)   /* (the drawing) mode k: semitones above the note, its level */
{
    float bright = (float)q[R_BRIGHT] * (1.0f / 127.0f), pos = 0.02f + (float)q[R_POS] * (0.48f / 127.0f), r, a, sp;
    *st = MODE_ST[q[R_MODEL] % RM_N][k % 6u] * (1.0f + (float)((int32_t)q[R_STRETCH] - 64) * (0.15f / 64.0f));
    r = inc_of(60.0f + *st) / inc_of(60.0f);
    a = (1.0f - bright) / (r > 0.5f ? r : 0.5f) + bright * 0.8f;
    sp = sine((float)(k % 6u + 1u) * pos * 0.5f);
    return a * (0.25f + 0.75f * (sp < 0.0f ? -sp : sp));
}
static void run_reson(voice_t *v, uint32_t n, const uint8_t *q, uint32_t gate, float target, float *bus, float *side)
{
    uint32_t i, k, nm = 0, ex = q[R_EXCITER] % RX_N, model = q[R_MODEL] % RM_N, imp = ex == RX_MALLET || ex == RX_PLUCK;
    float c1[6], c2[6], gi[6], sg[6], p, base, T, rel, l1, level, bright = (float)q[R_BRIGHT] * (1.0f / 127.0f);
    float damp = (float)q[R_DAMP] * (1.0f / 127.0f), hard = (float)q[R_HARD] * (1.0f / 127.0f);
    float pos = 0.02f + (float)q[R_POS] * (0.48f / 127.0f), stretch = (float)((int32_t)q[R_STRETCH] - 64) * (0.15f / 64.0f);
    float nmix = (float)q[R_NOISE] * (1.0f / 127.0f), width = (float)q[R_WIDTH] * (1.0f / 127.0f), W, cpl, lpc, mal, plk, bc, bn, peak = 0.0f, trim;
    float aa = OSS_ENV[q[A_AA]], ad = OSS_ENV[q[A_AD]], as = (float)q[A_AS] * (1.0f / 127.0f), ar = OSS_ENV[q[A_AR]];
    float vel = v == &VO[KEYV] ? 0.8f : v->vel;
    if (v->fresh) { v->astage = v->fstage = 1u; v->exc = 0.0f; v->penv = 1.0f; v->fresh = 0; }   /* (the modes ring on: struck again) */
    if (!v->astage && !gate) { v->pitch = target; return; }
    glide(v, q, target);
    v->lfo1 += OSS_LFO[q[A_L1RATE]] * (float)n;
    if (v->lfo1 >= 1.0f) { v->lfo1 -= 1.0f; v->lfo_r = rnd_f(v); }
    l1 = lfo_wave(q[A_L1WAVE] & 3u, v->lfo1, v->lfo_r);
    {
        float d = (float)q[A_L1PITCH] * (1.0f / 127.0f);
        p = v->pitch + semis(q[S_TUNE]) + cents(q[S_FINE]) + l1 * d * d * 2.0f + v->pofs;
    }
    bright += l1 * (float)q[A_L1CUT] * (0.5f / 127.0f);
    bright = bright < 0.0f ? 0.0f : bright > 1.0f ? 1.0f : bright;
    base = inc_of(p);
    T = OSS_ENVT[40u + (uint32_t)q[R_DECAY] * 87u / 127u];   /* 17 ms .. 30 s */
    rel = gate || !imp ? 1000.0f : OSS_ENVT[q[A_AR]];     /* let go: a struck body is damped to RELEASE */
    for (k = 0; k < 6u; k++) {
        float st = MODE_ST[model][k] * (1.0f + stretch), pm = p + st, inc, r, ti, R, a, s, c;
        if (pm > 127.0f || (inc = inc_of(pm)) > 0.42f) { gi[k] = 0.0f; c1[k] = c2[k] = 0.0f; sg[k] = 0.0f; continue; }
        nm = k + 1u;
        r = inc / base;
        ti = T / (1.0f + damp * 0.6f * (r - 1.0f));
        if (ti > rel) ti = rel;
        R = 1.0f - 6.9078f / (ti * 44100.0f);
        R = R < 0.0f ? 0.0f : R;
        c = sine(inc + 0.25f); s = sine(inc);
        c1[k] = 2.0f * R * c; c2[k] = R * R;
        a = (1.0f - bright) / (r > 0.5f ? r : 0.5f) + bright * 0.8f;   /* BRIGHT: the higher modes as loud as the first */
        a *= 0.25f + 0.75f * (sine((float)(k + 1u) * pos * 0.5f) < 0.0f ? -sine((float)(k + 1u) * pos * 0.5f) : sine((float)(k + 1u) * pos * 0.5f));
        gi[k] = a * s * (imp ? 1.0f : 1.4f * sqrt_f(1.0f - R) * 8.0f);
        sg[k] = (k & 1u) ? -width : width;
    }
    W = (0.4f + (1.0f - hard) * 6.0f) * 44.1f;          /* the mallet: its contact, 0.4 .. 6.4 ms */
    cpl = OSS_DECAY[(uint32_t)((1.0f - hard) * 40.0f)];   /* the pluck's burst */
    lpc = 0.05f + hard * hard * 0.9f;                  /* the exciter's brightness */
    mal = 2.0f / W;                                     /* (a softer mallet is longer, not louder) */
    plk = 1.2f / sqrt_f(1.0f / (cpl > 0.00001f ? cpl : 0.00001f)) / sqrt_f(lpc);   /* (and a longer pluck) */
    bc = ex == RX_BOW ? lpc * 0.3f : lpc;
    bn = 0.17f / sqrt_f(bc / (2.0f - bc));             /* (a one-pole's noise: its spread, as BOWED's always was) */
    level = level_of(v, q) * 0.35f;
    trim = imp ? 1.0f : 0.355f;                         /* (BOW, BREATH: sounding all along, 9 dB down: as loud as the rest held) */
    for (i = 0; i < n; i++) {
        float x, y = 0.0f, ys = 0.0f, nz = rnd_f(v);
        switch (ex) {
        case RX_MALLET:
            x = v->exc < W ? (0.5f - 0.5f * sine(v->exc / W + 0.25f)) * (1.0f + nz * hard * hard * 0.6f) * mal : 0.0f;
            break;
        case RX_PLUCK:
            v->pk[0] += lpc * (nz - v->pk[0]);
            x = v->pk[0] * v->penv * plk;
            v->penv -= v->penv * cpl;
            break;
        default:                                        /* BOW: dark noise; BREATH: brighter; both by the envelope, */
            adsr(&v->fenv, &v->fstage, gate, aa, ad, as, ar);   /* as loud whatever their brightness */
            v->pk[0] += bc * (nz - v->pk[0]);
            x = v->pk[0] * v->fenv * bn;
            break;
        }
        v->exc += 1.0f;
        x *= vel;
        for (k = 0; k < nm; k++) {
            float m = c1[k] * v->m1[k] - c2[k] * v->m2[k] + x * gi[k];
            v->m2[k] = v->m1[k]; v->m1[k] = m;
            y += m; ys += m * sg[k];
        }
        y += x * nmix * 0.5f;
        y = softclip(y * level * 0.8f) * 1.25f;          /* (a body rung too hard: round, not broken) */
        bus[i] += y * trim;
        if (side && width > 0.0f) side[i] += ys * level * trim;
        peak = peak > (y < 0.0f ? -y : y) ? peak : (y < 0.0f ? -y : y);
    }
    if (v->exc > 4.0e6f) v->exc = 4.0e6f;
    v->loud = peak;
    for (k = 0; k < 6u; k++) if (!(v->m1[k] < 50.0f && v->m1[k] > -50.0f)) { for (i = 0; i < 6u; i++) v->m1[i] = v->m2[i] = 0.0f; break; }
    if (!gate && peak < 0.00002f && (imp ? v->exc > W : !v->fstage)) { v->astage = 0; for (k = 0; k < 6u; k++) v->m1[k] = v->m2[k] = 0.0f; }
    v->aenv = peak > 1.0f ? 1.0f : peak * 4.0f;         /* (for the screen and the voice taking: how loud it rings) */
}

/* ---- TEXTURE: noise through three resonant bands at the note (or a chord on it), wandering; wind, sea, rain ---- */
static const int8_t TX_ST[TB_N][3] = {{0, 0, 0}, {0, 12, 24}, {0, 7, 19}, {0, 4, 7}, {0, 3, 7}, {0, 5, 7}, {0, 1, 2}, {0, 7, 16}};
static void run_texture(voice_t *v, uint32_t n, const uint8_t *q, uint32_t gate, float target, float *bus, float *side)
{
    uint32_t i, b, nb = q[TX_CHORD] % TB_N == TB_ONE ? 1u : 3u, col = q[TX_COLOR] % TC_N;
    float p, l1, g[3], k, kn, tone, air, width, gust, level, dens = (float)q[TX_DENSITY] * (1.0f / 127.0f);
    float mo = (float)q[TX_MOTION] * (1.0f / 127.0f), wa = (float)q[TX_WANDER] * (1.0f / 127.0f), dprob, flick;
    float aa = OSS_ENV[q[A_AA]], ad = OSS_ENV[q[A_AD]], as = (float)q[A_AS] * (1.0f / 127.0f), ar = OSS_ENV[q[A_AR]];
    if (v->fresh) { v->astage = 1u; v->fresh = 0; }
    if (!v->astage && !gate) { v->pitch = target; return; }
    glide(v, q, target);
    v->lfo1 += OSS_LFO[q[A_L1RATE]] * (float)n;
    if (v->lfo1 >= 1.0f) { v->lfo1 -= 1.0f; v->lfo_r = rnd_f(v); }
    l1 = lfo_wave(q[A_L1WAVE] & 3u, v->lfo1, v->lfo_r);
    p = v->pitch + semis(q[S_TUNE]) + cents(q[S_FINE]) + l1 * (float)q[A_L1PITCH] * (12.0f / 127.0f) + v->pofs;
    for (b = 0; b < 3u; b++) {                          /* WANDER: each band heads somewhere new, as fast as MOTION */
        if (v->clock <= 0.0f) { v->wt[b] = rnd_f(v) * wa * 7.0f; if (b == 2u) v->clock = (2.2f - mo * 2.0f) * 2756.0f; }
        v->wd[b] += (v->wt[b] - v->wd[b]) * (0.0004f + mo * 0.006f);
        g[b] = lerp_tab(OSS_G, 143u, p + (float)TX_ST[q[TX_CHORD] % TB_N][b] + v->wd[b]);
    }
    v->clock -= 1.0f;
    if (v->penv <= 0.0f || rnd_f(v) > 0.995f) v->penv = 0.5f + 0.5f * rnd_f(v);   /* GUSTS: the wind rising and falling */
    v->exc += (v->penv - v->exc) * 0.002f;
    gust = 1.0f - (float)q[TX_GUSTS] * (0.85f / 127.0f) * (0.5f + 0.5f * v->exc);
    k = 2.0f - (float)q[TX_RES] * (1.97f / 127.0f);
    kn = sqrt_f(k) * 1.6f;
    tone = (float)q[TX_TONE] * (1.0f / 127.0f) + l1 * (float)q[A_L1CUT] * (0.5f / 127.0f);
    tone = tone < 0.0f ? 0.0f : tone > 1.0f ? 1.0f : tone;
    tone = 0.02f + 0.98f * tone * tone;
    air = (float)q[TX_AIR] * (1.0f / 127.0f);
    width = (float)q[TX_WIDTH] * (1.0f / 127.0f);
    dprob = 0.00005f + dens * dens * 0.02f;
    flick = col == TC_DUST ? 0.0f : dens;
    level = level_of(v, q) * 2.5f;
    if (v->nenv <= 0.0f || v->nenv > 1.0f || flick <= 0.0f) v->nenv = 1.0f;
    else if (rnd_f(v) > 0.92f) v->nenv = 1.0f - flick * (0.5f + 0.5f * rnd_f(v));   /* DENSITY on steady noise: grains */
    for (i = 0; i < n; i++) {
        float w = rnd_f(v), nz, y = 0.0f, ys = 0.0f, bp, o[3];
        switch (col) {
        case TC_PINK:                                   /* (Paul Kellet's three poles) */
            v->pk[0] = 0.99765f * v->pk[0] + w * 0.0990460f; v->pk[1] = 0.96300f * v->pk[1] + w * 0.2965164f;
            v->pk[2] = 0.57000f * v->pk[2] + w * 1.0526913f;
            nz = (v->pk[0] + v->pk[1] + v->pk[2] + w * 0.1848f) * 0.3f;
            break;
        case TC_RUMBLE: v->pk[0] = 0.985f * v->pk[0] + w * 0.12f; nz = v->pk[0] * 1.5f; break;
        case TC_DUST: nz = (rnd_f(v) * 0.5f + 0.5f) < dprob ? (w < 0.0f ? -1.3f : 1.3f) : 0.0f; break;
        default: nz = w; break;
        }
        nz *= v->nenv;
        for (b = 0; b < nb; b++) { svf(nz, g[b], k, &v->m1[b], &v->m2[b], &bp); o[b] = bp * kn; y += o[b]; }
        if (nb == 3u) ys = (o[1] - o[2]) * width * 0.8f;
        else y *= 1.5f;
        y = y * 0.6f + nz * air * 0.35f;
        v->tl[0] += tone * (y - v->tl[0]); v->tl[1] += tone * (ys - v->tl[1]);
        adsr(&v->aenv, &v->astage, gate, aa, ad, as, ar);
        y = softclip(v->tl[0] * v->aenv * level * gust * 0.8f) * 1.25f;   /* (bands rung too hard: round, not broken) */
        bus[i] += y * 0.5f;                             /* (6 dB down: as loud as the rest held) */
        if (side && nb == 3u) side[i] += v->tl[1] * v->aenv * level * gust * 0.5f;
    }
    for (b = 0; b < 3u; b++) if (!(v->m1[b] < 50.0f && v->m1[b] > -50.0f) || !(v->m2[b] < 50.0f && v->m2[b] > -50.0f)) { v->m1[b] = v->m2[b] = 0.0f; }
}

/* ---- FM: which operators each one hears (bit j: OP j + 1), and the ones heard ---- */
static const uint8_t ALG_MOD[8][4] = {
    {1u << 1, 1u << 2, 1u << 3, 0}, {1u << 1, 1u << 2 | 1u << 3, 0, 0}, {1u << 1 | 1u << 2, 0, 1u << 3, 0},
    {1u << 1, 0, 1u << 3, 0}, {1u << 3, 1u << 3, 1u << 3, 0}, {0, 0, 1u << 3, 0}, {1u << 1 | 1u << 2 | 1u << 3, 0, 0, 0},
    {0, 0, 0, 0},
};
static const uint8_t ALG_CAR[8] = {1, 1, 1, 5, 7, 7, 1, 15};

static float pow16(float a) { a *= a; a *= a; a *= a; return a * a; }   /* a ^ 16: a coefficient for a block */

static void run_fm(voice_t *v, uint32_t n, const uint8_t *q, uint32_t gate, float target, float *bus)
{
    uint32_t i, k, alg = q[F_ALGO] & 7u, car = ALG_CAR[alg], ncar = 0;
    float inc[4], lv[4], dec[4], g0[4], gd[4], l, p, bright, level, fbk = (float)q[F_FEEDBACK] * (1.2f / 127.0f);
    float aa = OSS_ENV[q[F_AA]], ad = OSS_ENV[q[F_AD]], as = (float)q[F_AS] * (1.0f / 127.0f), ar = OSS_ENV[q[F_AR]];
    float bloom = 1.0f - pow16(1.0f - OSS_ENV[q[F_BLOOM]]);
    if (v->fresh) {
        if (!v->slide || v->fresh == 2u) {
            v->astage = 1u;
            for (k = 0; k < 4u; k++) v->op[k] = (car >> k) & 1u || !q[F_BLOOM] ? 1.0f : 0.0f;
            v->op_up = 15u;
        }
        v->fresh = 0;
    }
    if (!v->astage && !gate) { v->pitch = target; return; }
    glide(v, q, target);
    v->lfo1 += OSS_LFO[q[F_LRATE]] * (float)n;
    if (v->lfo1 >= 1.0f) v->lfo1 -= 1.0f;
    l = lfo_wave(0, v->lfo1, 0.0f);
    {
        float d = (float)q[F_VIB] * (1.0f / 127.0f);
        p = v->pitch + semis(q[S_TUNE]) + cents(q[S_FINE]) + l * d * d * 2.0f + v->pofs;
    }
    {
        float ib = inc_of(p);
        for (k = 0; k < 4u; k++) {
            const uint8_t *o = &q[F_OP + 4u * k];
            uint32_t r = o[FO_RATIO];
            inc[k] = ib * FM_RATIO[r < 18u ? r : 17u] * (1.0f + cents(o[FO_FINE]) * 0.0578f);
            lv[k] = (float)o[FO_LEVEL] * (1.0f / 127.0f);
            dec[k] = o[FO_DECAY] >= 127u ? 1.0f : pow16(1.0f - OSS_DECAY[o[FO_DECAY]]);
            g0[k] = v->op[k];                           /* (from here to the block's end, sample by sample: a step */
            if ((v->op_up >> k) & 1u) {                 /*  each block was a click, a buzz under every note) blooming in */
                v->op[k] += (1.0f - v->op[k]) * bloom;
                if (v->op[k] > 0.98f) { v->op[k] = 1.0f; v->op_up &= (uint8_t)~(1u << k); }
            } else v->op[k] *= dec[k];
            gd[k] = (v->op[k] - g0[k]) / (float)(n ? n : 1u);
            ncar += (car >> k) & 1u;
        }
    }
    {
        float touch = (float)q[F_TOUCH] * (1.0f / 127.0f), vel = v == &VO[KEYV] ? 0.8f : v->vel;
        bright = (float)q[F_BRIGHT] * (1.0f / 127.0f) * (1.0f - touch + touch * vel) * (1.0f + l * (float)q[F_SWEEP] * (0.5f / 127.0f));
        bright *= 2.0f + (v->accent ? 0.6f : 0.0f);     /* (a full operator moves another's phase two cycles) */
    }
    level = level_of(v, q) * 0.5f / (float)(ncar ? ncar : 1u);
    for (i = 0; i < n; i++) {
        float out[4], g[4], y = 0.0f;
        for (k = 0; k < 4u; k++) g[k] = (g0[k] + gd[k] * (float)(i + 1u)) * lv[k];
        for (k = 4u; k-- > 0u;) {
            uint32_t mm = ALG_MOD[alg][k], j;
            float m = 0.0f;
            for (j = 0; j < 4u; j++) if ((mm >> j) & 1u) m += out[j] * g[j];
            m *= bright;
            if (k == 3u) m += (v->fb1 + v->fb2) * 0.5f * fbk;
            out[k] = sine(v->ph[k] + m);
            v->ph[k] += inc[k];
            if (v->ph[k] >= 1.0f) v->ph[k] -= 1.0f;
        }
        v->fb2 = v->fb1;
        v->fb1 = out[3];
        for (k = 0; k < 4u; k++) if ((car >> k) & 1u) y += out[k] * g[k];
        adsr(&v->aenv, &v->astage, gate, aa, ad, as, ar);
        bus[i] += y * v->aenv * level;
    }
}

#ifndef RECESS
/* ---- WEST COAST: a modulator moving a sine's pitch, a wavefolder, a low pass gate (a vactrol: struck, or held) ---- */
static COLD void run_west(voice_t *v, uint32_t n, const uint8_t *q, uint32_t gate, float target, float *bus)
{
    uint32_t i, mw = q[WC_WAVE] & 3u, held = q[WC_MODE] % WM_N == WM_HELD, lp = q[WC_COLOR] > 0u;
    float p, l1, incc, incm, fm, fme, fo, foe, sym, col, level, dk, gmax, gg = 0.0f;
    float aa = OSS_ENV[q[A_AA]], ad = OSS_ENV[q[A_AD]], as = (float)q[A_AS] * (1.0f / 127.0f), ar = OSS_ENV[q[A_AR]];
    if (v->fresh) {
        if (!v->slide || v->fresh == 2u) { v->astage = v->fstage = 1u; v->exc = 0.55f + 0.45f * (v == &VO[KEYV] ? 0.8f : v->vel); }
        v->fresh = 0;
    }
    if (!v->astage && !gate) { v->pitch = target; return; }
    glide(v, q, target);
    v->lfo1 += OSS_LFO[q[A_L1RATE]] * (float)n;
    if (v->lfo1 >= 1.0f) { v->lfo1 -= 1.0f; v->lfo_r = rnd_f(v); }
    l1 = lfo_wave(q[A_L1WAVE] & 3u, v->lfo1, v->lfo_r);
    p = v->pitch + semis(q[S_TUNE]) + cents(q[S_FINE]) + l1 * (float)q[A_L1PITCH] * (12.0f / 127.0f) + v->pofs;
    incc = inc_of(p);
    incm = inc_of(p + cents(q[WC_FINE])) * FM_RATIO[q[WC_RATIO] % 18u];
    incm = incm > 0.45f ? 0.45f : incm;
    fm = (float)q[WC_FM] * (1.0f / 127.0f); fme = (float)q[WC_FMENV] * (1.0f / 127.0f);
    fo = (float)q[WC_FOLD] * (1.0f / 127.0f) + l1 * (float)q[A_L1CUT] * (0.5f / 127.0f); foe = (float)q[WC_FOLDENV] * (1.0f / 127.0f);
    sym = (float)((int32_t)q[WC_SYMM] - 64) * (1.0f / 64.0f);
    col = (float)q[WC_COLOR] * (1.0f / 127.0f);
    dk = OSS_DECAY[q[WC_DECAY]];
    gmax = (0.45f / (incc > 1e-4f ? incc : 1e-4f) - 1.0f) * 0.64f;   /* (folded no further than stays under 0.45 fs) */
    gmax = gmax < 1.0f ? 1.0f : gmax > 9.0f ? 9.0f : gmax;
    level = level_of(v, q) * (held ? 0.3f : 0.36f);      /* (as loud as ANALOG's, held or struck) */
    for (i = 0; i < n; i++) {
        float e, om, oc, idx, fg, y;
        if (held) {                                     /* HELD: the envelope through the vactrol: quick up, slow down */
            adsr(&v->aenv, &v->astage, gate, aa, ad, as, ar);
            v->fenv += (v->aenv - v->fenv) * (v->aenv > v->fenv ? 0.03f : 0.004f);
        } else if (v->fstage == 1u) {                   /* PING: struck, up in a millisecond */
            v->fenv += (v->exc - v->fenv) * 0.03f;
            if (v->fenv >= v->exc * 0.97f) v->fstage = 2u;
        } else v->fenv -= v->fenv * dk * (0.4f + 0.6f * v->fenv);   /* (and down slower as it closes, as a vactrol) */
        e = v->fenv;
        om = wave(mw, v->ph[1], incm, 0.0f);
        v->ph[1] += incm; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        idx = fm + fme * e; idx = idx > 1.2f ? 1.2f : idx;
        oc = sine(v->ph[0] + idx * idx * 0.9f * om);
        v->ph[0] += incc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
        fg = 1.0f + (fo + foe * e) * 6.0f; fg = fg < 1.0f ? 1.0f : fg > gmax ? gmax : fg;
        y = sine((oc * fg + sym) * 0.25f);               /* the folder: a sine of it, round and round */
        if (lp) {                                       /* the gate's low pass: as far open as it is loud, by LOW PASS */
            float vv;
            if (!(i & 7u)) { gg = lerp_tab(OSS_G, 143u, 135.0f - col * (1.0f - e) * 105.0f); gg = gg / (1.0f + gg); }
            vv = (y - v->f[0]) * gg; y = vv + v->f[0]; v->f[0] = y + vv;
            vv = (y - v->f[1]) * gg; y = vv + v->f[1]; v->f[1] = y + vv;
        }
        y *= e * level;
        {                                               /* DC blocker (SYMMETRY's offset) */
            float d = y - v->dc_x + 0.9986f * v->dc_y;
            v->dc_x = y; v->dc_y = d; y = d;
        }
        bus[i] += y;
    }
    if (!held) {
        v->aenv = v->fenv;                              /* (how loud: for the screen, and the voice taking) */
        if (v->fstage == 2u && v->fenv * v->exc < 0.002f) { v->astage = v->fstage = 0; v->fenv = v->aenv = 0.0f; }   /* (54 dB down) */
    }
    if (!(v->f[0] < 50.0f && v->f[0] > -50.0f) || !(v->f[1] < 50.0f && v->f[1] > -50.0f)) v->f[0] = v->f[1] = 0.0f;
}

/* ---- ORGAN: nine drawbars as two tables a voice (16'-4' the rotary's drum, the rest its horn), read at the note an
 * octave down; percussion and click; the scanner (a delay swept 6.9 times a second); the rotary (each a delay and a
 * loudness turning, two microphones) ---- */
static const uint8_t OR_HARM[9] = {1, 3, 2, 4, 6, 8, 10, 12, 16};   /* each drawbar's harmonic of the table's note */
static const float OR_LV[9] = {0.0f, 0.0891f, 0.1259f, 0.1778f, 0.2512f, 0.3548f, 0.5012f, 0.7079f, 1.0f};   /* 3 dB a step */
static float rot_ang[NSEQ][2], rot_spd[NSEQ][2];       /* each track's rotary, the horn and the drum: where, how fast */
static COLD void organ_tables(int16_t *tb, const uint8_t *q)
{
    uint32_t i, k;
    float a[9];
    for (k = 0; k < 9u; k++) a[k] = OR_LV[q[OR_BAR + k] > 8u ? 8u : q[OR_BAR + k]] * (8192.0f * 0.3f);
    for (i = 0; i < 256u; i++) {
        float lo = 0.0f, hi = 0.0f;
        for (k = 0; k < 4u; k++) if (a[k] > 0.0f) lo += a[k] * sin_at((i * OR_HARM[k] * 8u) & 2047u);
        for (; k < 9u; k++) if (a[k] > 0.0f) hi += a[k] * sin_at((i * OR_HARM[k] * 8u) & 2047u);
        tb[i] = (int16_t)lo; tb[256u + i] = (int16_t)hi;
    }
}
static inline __attribute__((always_inline)) float otab(const int16_t *tb, float ph)
{
    float x = ph * 256.0f, f;
    int32_t i = (int32_t)x;
    uint32_t a, b;
    if (x < (float)i) i--;
    f = x - (float)i; a = (uint32_t)i & 255u; b = (a + 1u) & 255u;
    return (float)tb[a] + (float)(tb[b] - tb[a]) * f;
}
static COLD void run_organ(voice_t *v, uint32_t n, const uint8_t *q, uint32_t gate, float target, float *bus, float *side)
{
    static const float SPD[OS_N][2] = {{0.0f, 0.0f}, {0.83f, 0.67f}, {6.7f, 5.8f}};   /* the horn's and the drum's turns a second */
    static const float SCAN_D[4] = {0.0f, 9.0f, 18.0f, 30.0f};   /* the scanner's sweep, samples (1 to 3) */
    uint32_t i, k, vi = (uint32_t)(v - VO), t = v->trk % NSEQ, key = 2u, sc = q[OR_VIB] % OV_N, spd = q[OR_SPEED] % OS_N;
    uint32_t perc = q[OR_PERC] % OP_N, cho = sc >= OV_C1, rot = spd != OS_OFF, drv = q[OR_OVER] > 0u, tone = q[OR_TONE] < 127u;
    int16_t *tb = vbuf[vi];
    float p, inc, rn = 1.0f / (float)n, level, dep = (float)q[OR_DEPTH] * (1.0f / 127.0f), wid = (float)q[OR_WIDTH] * (1.0f / 127.0f);
    float c0[2] = {0.0f, 0.0f}, c1[2] = {0.0f, 0.0f}, s0[2] = {0.0f, 0.0f}, s1[2] = {0.0f, 0.0f}, sv0 = 0.0f, sv1 = 0.0f, sd;
    float pdk = 1.0f - 6.9f / ((0.15f + (float)q[OR_PDECAY] * (float)q[OR_PDECAY] * (2.35f / 16129.0f)) * 44100.0f);   /* (to 60 dB down:
                                                         * 0.15 .. 2.5 s) */
    float plv = (float)q[OR_PLEVEL] * (0.5f / 127.0f), clk = (float)q[OR_CLICK] * (0.4f / 127.0f), pm = perc == OP_THIRD ? 6.0f : 4.0f;
    float dg = 1.0f + (float)q[OR_OVER] * (7.0f / 127.0f), dn = 1.0f / (1.0f + (float)q[OR_OVER] * (1.2f / 127.0f));
    float tc = 0.04f + (float)q[OR_TONE] * (float)q[OR_TONE] * (0.96f / 16129.0f);
    float aa = OSS_ENV[q[A_AA]], ad = OSS_ENV[q[A_AD]], as = (float)q[A_AS] * (1.0f / 127.0f), ar = OSS_ENV[q[A_AR]];
    for (k = 9u; k-- > 0u;) key = key * 9u + (q[OR_BAR + k] > 8u ? 8u : q[OR_BAR + k]);
    if (vb_key[vi] != key) { organ_tables(tb, q); vb_key[vi] = key; }   /* (the drawbars moved, or it held something else) */
    if (v->fresh) {
        if (!v->slide || v->fresh == 2u) { v->astage = 1u; v->penv = perc ? 1.0f : 0.0f; v->nenv = 1.0f; }
        v->fresh = 0;
        for (k = 0; k < 2u; k++) { v->wd[k] = rot_ang[t][k]; v->wt[k] = rot_spd[t][k]; }   /* (the track's rotary, as it turns) */
    }
    if (!v->astage && !gate) { v->pitch = target; return; }
    glide(v, q, target);
    p = v->pitch + semis(q[S_TUNE]) + cents(q[S_FINE]) + v->pofs - 12.0f;
    inc = inc_of(p);
    if (rot) {                                          /* the rotary: toward its speed (INERTIA: the horn ~1 s, the drum ~5 s) */
        float in = (float)q[OR_INERTIA] * (1.0f / 127.0f), sec = (float)n * (1.0f / 44100.0f);
        for (k = 0; k < 2u; k++) {
            float tau = k ? 0.5f + 6.0f * in : 0.12f + 1.4f * in;
            v->wt[k] += (SPD[spd][k] - v->wt[k]) * (sec / tau > 1.0f ? 1.0f : sec / tau);
            c0[k] = sine(v->wd[k] + 0.25f); s0[k] = sine(v->wd[k]);
            v->wd[k] += v->wt[k] * sec; if (v->wd[k] >= 1.0f) v->wd[k] -= 1.0f;
            c1[k] = sine(v->wd[k] + 0.25f); s1[k] = sine(v->wd[k]);
            rot_ang[t][k] = v->wd[k]; rot_spd[t][k] = v->wt[k];
        }
    }
    if (sc) {                                           /* the scanner: 6.9 Hz */
        float d = SCAN_D[cho ? sc - 3u : sc];
        sv0 = d * (0.5f + 0.5f * sine(v->lfo2));
        v->lfo2 += 6.9f * (float)n * (1.0f / 44100.0f); if (v->lfo2 >= 1.0f) v->lfo2 -= 1.0f;
        sv1 = d * (0.5f + 0.5f * sine(v->lfo2));
    }
    level = level_of(v, q) * 0.38f * (1.0f / 8192.0f);
    sd = dep * 16.0f; dep *= 0.7071f;                  /* (the horn's swing, samples; its loudness's, to each microphone) */
    for (i = 0; i < n; i++) {
        float fr = (float)i * rn, tp = v->ph[0], dv = (sv0 + (sv1 - sv0) * fr) * inc, lo, hi, mid, sid, g;
        float ch = c0[0] + (c1[0] - c0[0]) * fr, cdr = c0[1] + (c1[1] - c0[1]) * fr;
        float dh = -sd * ch * inc, dd = -sd * 0.3f * cdr * inc;
        lo = otab(tb, tp - dv + dd); hi = otab(tb + 256, tp - dv + dh);
        if (cho) { lo = (lo + otab(tb, tp + dd)) * 0.6f; hi = (hi + otab(tb + 256, tp + dh)) * 0.6f; }
        if (v->penv > 0.0001f) { hi += sine((tp - dv + dh) * pm) * v->penv * plv * 8192.0f; v->penv *= pdk; }
        if (v->nenv > 0.001f) { v->pk[0] += 0.5f * (rnd_f(v) - v->pk[0]); hi += v->pk[0] * v->nenv * clk * 8192.0f; v->nenv *= 0.985f; }
        if (rot) {
            float sh = s0[0] + (s1[0] - s0[0]) * fr, sdr = s0[1] + (s1[1] - s0[1]) * fr;
            mid = lo * (1.0f + dep * 0.35f * cdr) + hi * (1.0f + dep * 0.6f * ch);
            sid = (lo * dep * 0.35f * sdr + hi * dep * 0.6f * sh) * wid;
        } else { mid = lo + hi; sid = 0.0f; }
        if (drv) {                                      /* OVERDRIVE: each side pushed into the round */
            float l = softclip((mid + sid) * dg * (1.0f / 8192.0f)) * dn * 8192.0f, r = softclip((mid - sid) * dg * (1.0f / 8192.0f)) * dn * 8192.0f;
            mid = 0.5f * (l + r); sid = 0.5f * (l - r);
        }
        if (tone) { v->f[0] += tc * (mid - v->f[0]); v->f[1] += tc * (sid - v->f[1]); mid = v->f[0]; sid = v->f[1]; }
        adsr(&v->aenv, &v->astage, gate, aa, ad, as, ar);
        g = v->aenv * level;
        bus[i] += mid * g;
        if (side) side[i] += sid * g;
        tp += inc; if (tp >= 1.0f) tp -= 1.0f;
        v->ph[0] = tp;
    }
}
#endif

/* ---- CHIP ---- */
static const uint8_t ORGAN4[32] = {8, 10, 12, 13, 14, 15, 15, 14, 13, 12, 11, 10, 9, 8, 8, 8, 8, 7, 7, 7, 6, 5, 4, 3, 2, 1, 0, 0, 1, 2, 3, 5};
static const int8_t CHIP_ARP[7][3] = {{0, 0, 0}, {0, 0, 0}, {0, 12, 12}, {0, 7, 7}, {0, 4, 7}, {0, 3, 7}, {0, 5, 7}};
static const uint8_t CHIP_ARPN[7] = {1, 1, 2, 2, 3, 3, 3}, CHIP_HZ[8] = {60, 50, 30, 25, 20, 15, 12, 10};
static void run_chip(voice_t *v, uint32_t n, const uint8_t *q, uint32_t gate, float target, float *bus)
{
    uint32_t i, w = q[CP_WAVE] % CW_N, arp = q[CP_ARP] % 7u, cnt, k;
    float fade = ((float)q[CP_FADE] - 64.0f) * (1.0f / 63.0f), dt = (float)n * (1.0f / 44100.0f), sw = ((float)q[CP_SWEEP] - 64.0f) * (1.0f / 63.0f);
    float p, inc, g, vib = (float)q[CP_VIB] * (1.0f / 127.0f), rate = 0.6f + 6.0f * fade * fade;
    if (v->fresh) {
        if (!v->slide || v->fresh == 2u) { v->astage = 1u; v->aenv = fade > 0.02f ? 0.0f : 1.0f; v->penv = 0.0f; v->cph = 0.0f; v->clock = 0.0f; }
        if (!v->lfsr) v->lfsr = 0x7FFFu;
        v->fresh = 0;
    }
    if (!v->astage && !gate) { v->pitch = target; return; }
    glide(v, q, target);
    if (gate) {                                         /* FADE: down (or up) while held; let go: RELEASE */
        if (fade < -0.02f) v->aenv -= dt * rate; else if (fade > 0.02f) v->aenv += dt * rate;
        v->aenv = v->aenv < 0.0f ? 0.0f : v->aenv > 1.0f ? 1.0f : v->aenv;
    } else {
        v->astage = 3u;
        v->aenv -= dt / (env_time(q[CP_RELEASE]) + 0.001f);
        if (v->aenv <= 0.0f) { v->aenv = 0.0f; v->astage = 0; }
    }
    cnt = arp && v->cnn >= 2u ? v->cnn : CHIP_ARPN[arp];   /* ARP: the chord it was given, else its shape on the note */
    v->cph += (float)CHIP_HZ[q[CP_SPEED] % 8u] * dt;
    while (v->cph >= (float)cnt) v->cph -= (float)cnt;
    k = (uint32_t)v->cph % cnt;
    p = arp && v->cnn >= 2u ? v->pitch + (float)v->cn[k] - (float)v->note : v->pitch + (float)CHIP_ARP[arp][k];
    v->penv += sw * (sw < 0.0f ? -sw : sw) * 60.0f * dt;   /* SWEEP: semitones a second, up to 60 */
    v->penv = v->penv < -48.0f ? -48.0f : v->penv > 48.0f ? 48.0f : v->penv;
    v->clock += dt;
    v->lfo1 += 5.5f * dt; if (v->lfo1 >= 1.0f) v->lfo1 -= 1.0f;
    p += semis(q[S_TUNE]) + cents(q[S_FINE]) + v->penv + v->pofs + sine(v->lfo1) * vib * 0.6f * (v->clock < 0.25f ? v->clock * 4.0f : 1.0f);
    inc = inc_of(p);
    g = level_of(v, q) * 0.35f * (float)(uint32_t)(v->aenv * 15.0f + 0.5f) * (1.0f / 15.0f);   /* (16 steps) */
    for (i = 0; i < n; i++) {
        float y;
        if (w <= CW_SQUARE) y = wave(1, v->ph[0], inc, w == CW_P12 ? 0.8333f : w == CW_P25 ? 0.5556f : 0.0f);
        else if (w >= CW_NOISE) {                       /* the shift register, clocked 32 times a cycle */
            uint32_t s;
            v->ph[1] += inc * 32.0f;
            for (s = 0; s < 16u && v->ph[1] >= 1.0f; s++) {
                uint32_t b = (v->lfsr ^ (v->lfsr >> 1)) & 1u;
                v->lfsr = (uint16_t)((v->lfsr >> 1) | (b << 14));
                if (w == CW_METAL) v->lfsr = (uint16_t)((v->lfsr & ~0x40u) | (b << 6));   /* (7 bits: it rings) */
                v->ph[1] -= 1.0f;
            }
            if (v->ph[1] >= 1.0f) v->ph[1] = 0.0f;
            y = v->lfsr & 1u ? -0.7f : 0.7f;
        } else {                                        /* the wave: 32 steps of 4 bits */
            uint32_t s = (uint32_t)(v->ph[0] * 32.0f) & 31u, lv = w == CW_TRI ? (s < 16u ? s : 31u - s) : w == CW_SAW ? s >> 1 : ORGAN4[s];
            y = (float)lv * (2.0f / 15.0f) - 1.0f;
        }
        v->ph[0] += inc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
        bus[i] += y * g;
    }
}

#if 1                                                   /* (OLDSCHOOL too: GENERATE's BEAT, the classic drums; RECESS's
                                                         * machines its own) */
/* ---- DRUMS: a KIT's note, its drum and how much higher (semitones); an open hat rings longer ---- */
static const uint8_t KIT_DRUM[12] = {DR_KICK, DR_KICK, DR_SNARE, DR_CLAP, DR_SNARE, DR_TOM, DR_HAT, DR_TOM, DR_HAT, DR_TOM,
                                     DR_HAT, DR_CLAP};
static const int8_t KIT_UP[12] = {0, 5, 0, 0, 4, -5, 0, 0, 2, 5, 0, 3};
static const float HAT_HZ[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};

static int tuned_by_note(uint32_t drum)                /* on a track: the note tunes these (the hats and claps: as set) */
{
    return drum != DR_HAT && drum != DR_OHAT && drum != DR_CLAP && drum != DR_CYMBAL;
}
#ifdef RECESS
/* the mutants (MUTANT HATS, MUTANT PERC): each hit its sound from a seed. KEEP STEPS: each step's, as it was the last
 * pass; ONE (and a key's hit): the lane's one. LOCK: the chance it's kept; else a new one. The seed: the lane, the
 * step (or one), and a byte for each that a new sound changes (render writes it, the set keeps it) */
uint8_t mut_gen[NLANE][MAXSTEP + 1u];
static uint32_t mut_now[NLANE], mut_rng = 0x6D2B79F5u;
void mut_clear(void)
{
    uint32_t l, s;
    for (l = 0; l < NLANE; l++) for (s = 0; s <= MAXSTEP; s++) mut_gen[l][s] = 0;
}
static uint32_t mut_hash(uint32_t s, uint32_t k)
{
    s ^= k * 0x9E3779B9u; s ^= s >> 16; s *= 0x85EBCA6Bu; s ^= s >> 13; s *= 0xC2B2AE35u; s ^= s >> 16;
    return s;
}
static void mut_roll(uint32_t l, uint32_t st)
{
    const uint8_t *q = lanes[l].snd;
    uint32_t at = q[D_KEEP] == KEEP_STEPS && st < MAXSTEP ? st : MAXSTEP;
    uint8_t *g = &mut_gen[l][at];
    mut_rng ^= mut_rng << 13; mut_rng ^= mut_rng >> 17; mut_rng ^= mut_rng << 5;
    if (mut_rng % 127u >= q[D_LOCK]) *g = (uint8_t)(*g + 1u + (mut_rng >> 8) % 255u);   /* (a new one: never the same byte) */
    mut_now[l] = mut_hash(mut_hash(l * 131u + at, *g), 0x5EEDu);
}
#endif
#ifdef RECESS
#include "rcs_drum.inc"                                 /* (RECESS's drum machines and the LAYER) */
#endif
#ifndef RECESS
#include "oss_drums.inc"
#else
static void run_drums(voice_t *v, uint32_t n, const uint8_t *q, float *bus)
{
    uint32_t i, k, drum = q[D_DRUM] < DR_N ? q[D_DRUM] : DR_KICK, dk = q[D_DECAY];
    float up = semis(q[S_TUNE]) + semis(q[D_TUNE]) + v->pofs, tone = (float)q[D_TONE] * (1.0f / 127.0f);
    float snap = (float)q[D_SNAP] * (1.0f / 127.0f), punch = (float)q[D_PUNCH] * (1.0f / 127.0f);
    float level, base, cd, cn, cp, g, kq;
#ifdef RECESS
    float fg = 0.0f, fk = 1.0f, fbp, att = 1.0f, hold = 0.0f;
    uint32_t fon = 0, fty = 0;
    if (IS_MACH(q[D_DRUM])) { run_machine(v, n, q, bus); return; }
#else
    if (drum > DR_OHAT) drum = DR_TOM;                  /* (OLDSCHOOL: a kit's drums only, BEAT's; the rest RECESS's) */
#endif
    if (drum == DR_KIT) {
        uint32_t pc = v->note % 12u;
        drum = KIT_DRUM[pc];
        up += (float)KIT_UP[pc];
        if (pc == 10u) dk = dk + 30u > 127u ? 127u : dk + 30u;   /* the open hat */
        if (pc == 6u || pc == 8u) dk = dk / 3u;
    } else if (v->trk >= NTRACK || tuned_by_note(drum)) up += (float)v->note - 48.0f;   /* one drum (a lane: any): the note tunes it */
    if (v->fresh) {
        v->fresh = 0;
        v->astage = 1u; v->aenv = 1.0f; v->penv = 1.0f; v->nenv = 1.0f; v->clock = 0.0f; v->choke = 0;
        for (k = 0; k < 6u; k++) v->ph[k] = 0.0f;
        v->f[0] = v->f[1] = v->f[2] = v->f[3] = 0.0f;
        v->fb1 = v->fb2 = 0.0f;
#ifdef RECESS
        v->lf1 = v->lf2 = 0.0f;
        ly_start(v, q);
#endif
    }
    if (!v->astage) return;
    level = level_of(v, q) * 0.8f;
    cd = OSS_DECAY[dk];
    cn = OSS_DECAY[drum == DR_SNARE ? dk : dk / 2u];
    cp = OSS_DECAY[8];                                  /* the pitch's fall: ~10 ms */
    switch (drum) {
    case DR_KICK: base = 31.0f; break;                  /* 49 Hz */
    case DR_TOM: base = 43.0f; break;                   /* 98 Hz */
#ifdef RECESS
    case DR_RIM: base = 89.0f; break;                   /* 1.4 kHz (and a third of it) */
    case DR_COWBELL: base = 73.0f; break;               /* 554 Hz, and 1.48 x */
    case DR_BLIP: base = 72.0f; break;                  /* 523 Hz */
    case DR_METAL: base = 66.0f; break;                 /* 370 Hz */
    case DR_CONGA: base = 57.0f; break;                 /* 220 Hz */
    case DR_BONGO: base = 67.0f; break;                 /* 392 Hz */
    case DR_CLAVE: base = 98.0f; break;                 /* 2.35 kHz */
    case DR_909RIDE: base = 80.0f; break;               /* (its bell) 830 Hz */
    case DR_BOOM: base = 28.0f; break;                  /* 41 Hz */
    case DR_80SNARE: case DR_BRUSH: base = 52.0f; break;   /* 165 Hz */
    case DR_FELT: base = 31.0f; break;
    case DR_BELL: base = 79.0f; break;                  /* 784 Hz */
    case DR_SKIN: base = 45.0f; break;                  /* 110 Hz */
#endif
    default: base = 54.0f; break;                       /* 185 Hz */
    }
#ifdef RECESS
    if (drum == DR_RIM) cd = OSS_DECAY[dk / 4u];         /* (short: a knock) */
    if (drum == DR_CLAVE) cd = OSS_DECAY[dk / 3u];
#endif
    {
        float inc = inc_of(base + up);
        float bp, f, y, nz;
        g = lerp_tab(OSS_G, 143u, drum == DR_HAT || drum == DR_OHAT ? 112.0f + tone * 20.0f : drum == DR_CYMBAL ? 104.0f + tone * 24.0f
                                  : drum == DR_CLAP ? 88.0f + tone * 14.0f : drum == DR_COWBELL ? 90.0f + tone * 20.0f
#ifdef RECESS
                                  : drum == DR_SHAKER || drum == DR_TAMB || drum == DR_909HAT || drum == DR_909RIDE ? 110.0f + tone * 24.0f
                                  : drum == DR_BRUSH ? 92.0f + tone * 24.0f : drum == DR_FELT ? 64.0f + tone * 24.0f
#endif
                                  : 100.0f + tone * 30.0f);
        kq = drum == DR_CLAP ? 0.7f : drum == DR_COWBELL ? 0.9f : 1.2f;
#ifdef RECESS
        {                                               /* the lane's filter: low, high, band (fully open: none) */
            uint32_t ft = q[D_FTYPE] % 3u, fc = q[D_CUTOFF];
            fon = !(ft == 0u && fc >= 127u) && !(ft == 1u && fc == 0u);
            fty = ft;
            fg = lerp_tab(OSS_G, 143u, 24.0f + (float)fc * 0.88f);
            fk = 2.0f - (float)q[D_RESO] * (1.85f / 127.0f);
            att = 40.0f + (1.0f - snap) * (drum == DR_BRUSH ? 1600.0f : 700.0f);   /* (a shaker's, a brush's swell) */
            hold = 1500.0f + (float)dk * 60.0f;         /* (the 80s snare's gate) */
        }
#endif
        for (i = 0; i < n; i++) {
            nz = rnd_f(v);
            switch (drum) {
            case DR_HAT: case DR_OHAT: case DR_CYMBAL: {   /* six squares and noise, high-passed (a cymbal: higher, more noise) */
                float m = 0.0f, lp, mul = (drum == DR_CYMBAL ? 1.9f : 1.0f) * (1.0f / 44100.0f) * (1.0f + up * 0.0578f);
                float sn = drum == DR_CYMBAL ? 0.3f + snap * 0.5f : snap * 0.6f;
                for (k = 0; k < 6u; k++) {
                    v->ph[k] += HAT_HZ[k] * mul;
                    if (v->ph[k] >= 1.0f) v->ph[k] -= 1.0f;
                    m += v->ph[k] < 0.5f ? 1.0f : -1.0f;
                }
                m = m * (1.0f / 6.0f) * (1.0f - sn) + nz * sn;
                lp = svf(m, g, kq, &v->f[0], &v->f[1], &bp);
                y = (m - lp) * v->aenv * (drum == DR_CYMBAL ? 2.0f : 2.4f);
                break;
            }
            case DR_CLAP: {                             /* three bursts 10 ms apart, then the tail */
                float e;
                svf(nz, g, kq, &v->f[0], &v->f[1], &bp);
                if (v->clock < 1323.0f) e = 1.0f - (float)((uint32_t)v->clock % 441u) * (1.0f / 441.0f);
                else e = v->aenv;
                y = bp * e * 1.6f;
                v->clock += 1.0f;
                if (v->clock < 1323.0f) v->aenv = 0.8f;
                break;
            }
            case DR_SNARE: {                            /* a body and the noise */
                svf(nz, g, kq, &v->f[0], &v->f[1], &bp);
                f = inc * (1.0f + 0.3f * punch * v->penv);
                v->ph[0] += f;
                if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                y = sine(v->ph[0]) * v->aenv * (1.0f - snap * 0.5f) * 0.8f + bp * v->nenv * snap * 1.6f;
                break;
            }
#ifdef RECESS
            case DR_RIM: {                              /* two short sines (a third apart, the low one quieter), a click */
                v->ph[0] += inc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                v->ph[1] += inc * 0.34f; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
                svf(nz, g, 1.0f, &v->f[0], &v->f[1], &bp);
                y = (sine(v->ph[0]) * (0.7f + tone * 0.3f) + sine(v->ph[1]) * 0.45f) * v->aenv + bp * v->penv * v->penv * snap * 1.2f;
                break;
            }
            case DR_COWBELL: {                          /* two squares, band-passed; quick then slower */
                float m;
                v->ph[0] += inc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                v->ph[1] += inc * 1.48f; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
                m = (v->ph[0] < 0.5f ? 0.5f : -0.5f) + (v->ph[1] < 0.5f ? 0.5f : -0.5f);
                svf(m, g, kq, &v->f[0], &v->f[1], &bp);
                y = bp * (v->aenv * 0.7f + v->penv * 0.6f) * 1.5f;
                break;
            }
            case DR_BLIP: {                             /* a sine moving another, its depth falling fast */
                float m;
                f = inc * (1.0f + punch * 2.0f * v->penv);
                v->ph[1] += f * (1.0f + tone * 7.0f); if (v->ph[1] >= 1.0f) v->ph[1] -= (float)(uint32_t)v->ph[1];
                m = sine(v->ph[1]) * (0.2f + snap * 3.0f) * v->nenv;
                v->ph[0] += f; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                y = sine(v->ph[0] + m) * v->aenv * 0.7f;
                break;
            }
            case DR_METAL: {                            /* sines at odd ratios, moving each other, with feedback */
                float m1, m2;
                v->ph[1] += inc * 2.76f; if (v->ph[1] >= 1.0f) v->ph[1] -= (float)(uint32_t)v->ph[1];
                v->ph[2] += inc * 1.414f; if (v->ph[2] >= 1.0f) v->ph[2] -= (float)(uint32_t)v->ph[2];
                m1 = sine(v->ph[1] + v->fb1 * tone * 0.8f);
                v->fb1 = m1;
                m2 = sine(v->ph[2] + m1 * (0.5f + tone * 2.0f));
                v->ph[0] += inc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                svf(nz, g, 1.2f, &v->f[2], &v->f[3], &bp);
                y = (sine(v->ph[0] + m2 * (1.0f + punch * 2.0f * v->penv)) * v->aenv + bp * snap * v->nenv * 0.8f) * 0.6f;
                break;
            }
#endif
#ifdef RECESS
            case DR_SHAKER: case DR_BRUSH: {            /* noise swelling in, then falling; a shaker high, a brush lower */
                float lp, e = v->clock < att ? v->clock / att : 1.0f;
                lp = svf(nz, g, drum == DR_BRUSH ? 1.6f : 0.9f, &v->f[0], &v->f[1], &bp);
                y = (drum == DR_BRUSH ? bp * 1.4f : (nz - lp) * 1.1f) * e * v->aenv;
                if (drum == DR_BRUSH) { v->ph[0] += inc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f; y += sine(v->ph[0]) * v->penv * punch * 0.3f; }
                v->clock += 1.0f;
                break;
            }
            case DR_CONGA: case DR_BONGO: {             /* a skin: its note and an overtone, falling a little; SNAP: the slap */
                f = inc * (1.0f + punch * 0.6f * v->penv);
                v->ph[0] += f; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                v->ph[1] += f * 1.51f; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
                svf(nz, g, 1.4f, &v->f[0], &v->f[1], &bp);
                y = (sine(v->ph[0]) * v->aenv + sine(v->ph[1]) * v->nenv * (0.2f + tone * 0.5f) + bp * v->penv * v->penv * snap * 1.5f) * 0.62f;
                break;
            }
            case DR_CLAVE: {                            /* a hard wood's ping, and its click */
                v->ph[0] += inc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                y = (sine(v->ph[0]) * v->aenv * 0.8f + nz * v->penv * v->penv * snap * 0.3f) * (0.8f + tone * 0.4f);
                break;
            }
            case DR_TAMB: case DR_909HAT: case DR_909RIDE: {   /* jingles; the 909's hat and ride (6 bits) */
                float m = 0.0f, lp, e = 1.0f, mul = (drum == DR_TAMB ? 3.1f : drum == DR_909HAT ? 1.35f : 2.3f) * (1.0f / 44100.0f) * (1.0f + up * 0.0578f);
                for (k = 0; k < 6u; k++) {
                    v->ph[k] += HAT_HZ[k] * mul;
                    if (v->ph[k] >= 1.0f) v->ph[k] -= 1.0f;
                    m += v->ph[k] < 0.5f ? 1.0f : -1.0f;
                }
                m = m * (1.0f / 6.0f) * (0.75f - snap * 0.4f) + nz * (0.25f + snap * 0.4f);
                lp = svf(m, g, 0.8f, &v->f[0], &v->f[1], &bp);
                if (drum == DR_TAMB && v->clock < 1764.0f) e = 0.55f + 0.45f * (1.0f - (float)((uint32_t)v->clock % 588u) * (1.0f / 588.0f));
                y = (m - lp) * e * v->aenv * 2.2f;
                if (drum == DR_909RIDE) { v->fb2 += inc; if (v->fb2 >= 1.0f) v->fb2 -= 1.0f; y += sine(v->fb2) * v->nenv * tone * 0.25f; }
                if (drum != DR_TAMB) y = (float)(int32_t)(y * 32.0f) * (1.0f / 32.0f);
                v->clock += 1.0f;
                break;
            }
            case DR_BOOM: case DR_FELT: {               /* the 808's long boom; a felt beater's soft one */
                float lp;
                f = inc * (1.0f + punch * (drum == DR_BOOM ? 1.5f * v->nenv : 1.2f * v->penv));
                v->ph[0] += f; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                if (drum == DR_BOOM) y = softclip(sine(v->ph[0]) * (1.0f + tone * 2.0f)) * v->aenv * 0.85f + nz * snap * v->penv * v->penv * 0.3f;
                else { lp = svf(nz, g, 1.4f, &v->f[0], &v->f[1], &bp); y = (sine(v->ph[0]) * v->aenv + lp * v->penv * snap * 0.8f) * 0.8f; }
                break;
            }
            case DR_80SNARE: {                          /* two tones and noise, gated, in 8 bits */
                float e = v->clock < hold ? 1.0f : v->nenv;
                svf(nz, g, 1.1f, &v->f[0], &v->f[1], &bp);
                f = inc * (1.0f + 0.4f * punch * v->penv);
                v->ph[0] += f; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                v->ph[1] += f * 1.9f; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
                y = (sine(v->ph[0]) + sine(v->ph[1]) * 0.6f) * v->aenv * 0.5f + bp * e * (0.5f + snap) * 1.3f;
                y = (float)(int32_t)(y * 128.0f) * (1.0f / 128.0f);
                if (v->clock < hold) v->nenv = 1.0f;
                v->clock += 1.0f;
                break;
            }
            case DR_BELL: {                             /* sines at a bell's odd ratios; the high ones go first */
                v->ph[0] += inc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                v->ph[1] += inc * 2.4f; if (v->ph[1] >= 1.0f) v->ph[1] -= (float)(uint32_t)v->ph[1];
                v->ph[2] += inc * 3.9f; if (v->ph[2] >= 1.0f) v->ph[2] -= (float)(uint32_t)v->ph[2];
                v->ph[3] += inc * 5.4f; if (v->ph[3] >= 1.0f) v->ph[3] -= (float)(uint32_t)v->ph[3];
                y = ((sine(v->ph[0]) + sine(v->ph[1]) * 0.6f) * v->aenv
                     + (sine(v->ph[2]) * 0.4f + sine(v->ph[3]) * 0.25f) * v->nenv * (0.4f + tone)) * 0.45f + nz * v->penv * v->penv * snap * 0.2f;
                break;
            }
            case DR_SKIN: {                             /* a drum's skin: three modes, each its own decay; tighter as hit */
                f = inc * (1.0f + punch * 0.4f * v->penv);
                v->ph[0] += f; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                v->ph[1] += f * 1.59f; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
                v->ph[2] += f * 2.14f; if (v->ph[2] >= 1.0f) v->ph[2] -= (float)(uint32_t)v->ph[2];
                svf(nz, g, 1.3f, &v->f[0], &v->f[1], &bp);
                y = (sine(v->ph[0]) * v->aenv + sine(v->ph[1]) * v->nenv * (0.3f + tone * 0.4f) + sine(v->ph[2]) * v->nenv * v->nenv * tone * 0.4f
                     + bp * v->penv * v->penv * snap * 0.9f) * 0.55f;
                break;
            }
#endif
            default: {                                  /* kick, tom: a sine falling in pitch, a click */
                f = inc * (1.0f + punch * 5.0f * v->penv);
                v->ph[0] += f;
                if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                y = (softclip(sine(v->ph[0]) * (1.0f + tone * 3.0f)) * v->aenv
                  + nz * snap * v->penv * v->penv * (drum == DR_TOM ? 0.3f : 0.6f)) * 0.55f;
                break;
            }
            }
            v->aenv -= v->aenv * (drum == DR_SNARE ? OSS_DECAY[dk / 2u] : cd);
            if (v->choke) v->aenv -= v->aenv * 0.004f;  /* (cut: gone in ~10 ms) */
            v->nenv -= v->nenv * cn;
            v->penv -= v->penv * cp;
#ifdef RECESS
            if (v->choke) v->nenv -= v->nenv * 0.004f;
            if (fon) { float lo = svf(y, fg, fk, &v->lf1, &v->lf2, &fbp); y = fty == 0u ? lo : fty == 1u ? y - lo - fk * fbp : fbp * fk; }
#endif
            bus[i] += y * level;
        }
    }
#ifdef RECESS
    run_layer(v, n, q, bus, level);                     /* (the LAYER, under any drum) */
    if (v->ly[1] >= 0.0004f) { /* (still sounding) */ }
    else
#endif
    if (v->aenv < 0.0005f && (drum != DR_SNARE || v->nenv < 0.0005f) && (drum != DR_CLAP || v->clock >= 1323.0f)) v->astage = 0;
    if (!(v->f[0] < 50.0f && v->f[0] > -50.0f) || !(v->f[1] < 50.0f && v->f[1] > -50.0f)) v->f[0] = v->f[1] = 0.0f;
    if (!(v->f[2] < 50.0f && v->f[2] > -50.0f) || !(v->f[3] < 50.0f && v->f[3] > -50.0f)) v->f[2] = v->f[3] = 0.0f;
    if (!(v->fb1 < 2.0f && v->fb1 > -2.0f)) v->fb1 = 0.0f;
#ifdef RECESS
    if (!(v->lf1 < 50.0f && v->lf1 > -50.0f) || !(v->lf2 < 50.0f && v->lf2 > -50.0f)) v->lf1 = v->lf2 = 0.0f;
    if (drum == DR_80SNARE && v->clock < hold) v->astage = 1u;   /* (the gate still open) */
#endif
}
#endif
#endif

#ifdef RECESS
static float side0[NTRACK][BLK];
#define side1 side0
#else
static float side0[NTRACK][BLK], side1[NTRACK][BLK];   /* each track's side (left minus right): SWARM, RESONATOR, TEXTURE */
#endif
static uint8_t side_on[NTRACK];                         /* (this block: its sound has a side) */
static float tape_p[NSEQ];                              /* TAPE: each track's wow and flutter now (semitones); a lane's: its
                                                         * DRIFT's, as tape (OLDSCHOOL) */
static inline __attribute__((always_inline)) void steal(voice_t *v)   /* a voice still sounding, taken: its last sample fades in 5 ms */
{
    if (v->astage && (v->last_y > 0.0001f || v->last_y < -0.0001f)) { v->dk_y = v->last_y; v->dk_t = v->trk; v->dk_n = 220u; }
}

#ifndef RECESS
static COLD void step_locks(voice_t *v, uint8_t *q, uint32_t engine)   /* a step's locks: CUTOFF and DECAY, then any knob */
{
    uint32_t i;
    if (v->lockc || v->lockd) {
        uint8_t c = (uint8_t)(v->lockc - 1u > 127u ? 127u : v->lockc - 1u), d = (uint8_t)(v->lockd - 1u > 127u ? 127u : v->lockd - 1u);
        if (v->lockc) q[engine == E_FM ? F_BRIGHT : engine == E_DRUMS ? D_TONE : engine == E_RESON ? R_BRIGHT : engine == E_TEXTURE ? TX_TONE
                        : engine == E_WEST ? WC_FOLD : engine == E_ORGAN ? OR_TONE : A_CUTOFF] = c;
        if (v->lockd) {
            if (engine == E_FM) q[F_AD] = d;
            else if (engine == E_DRUMS) q[D_DECAY] = d;
            else if (engine == E_RESON) q[R_DECAY] = d;
            else if (engine == E_CHIP) q[CP_RELEASE] = d;
            else if (engine == E_WEST) q[WC_DECAY] = d;
            else if (engine == E_ORGAN) q[OR_PDECAY] = d;
            else q[A_AD] = q[A_FD] = d;
        }
    }
    for (i = 0; i < v->lkn; i++) q[v->lkp[i] % NS] = v->lkv[i];
}
#endif
static void voice_run(uint32_t vi, uint32_t n, float (*bus)[BLK], float (*side)[BLK])
{
    voice_t *v = &VO[vi];
    uint8_t q[NS] __attribute__((aligned(4)));
    uint32_t gate, i, engine, t = v->trk % NSEQ;
    float target, before, *sd = t < NTRACK && side_on[t] ? side[t] : 0;
    const uint8_t *src = Q[t];
    begin(v, &gate, &target);
    if (vi != KEYV && v->gate_left > 0) v->gate_left -= (int32_t)n;
#ifndef RECESS
    if (v->trk >= NTRACK && v->gate_left > 0x40000000) {   /* a HOLD lane: let go when it no longer holds (muted, HOLD off,
                                                         * stopped, LANES gone or muted) */
        uint32_t l = (v->trk - NTRACK) % NLANE, k = kit_track();
        if (!LANE_HELD(l) || lanes[l].mute || !running || k >= NTRACK || tracks[k].mute) { v->gate_left = 0; midi_t_off(NTRACK + l); }
        else if (v->vel_to > 0.0f) v->vel += (v->vel_to - v->vel) * (float)n * (1.0f / 22050.0f);   /* (its swell: half a second) */
    }
#endif
    if (v->dk_n) {                                      /* a note it played before this one: its last sample, fading out */
        uint32_t m = v->dk_n < n ? v->dk_n : n;
        float *db = bus[v->dk_t % NSEQ];
        for (i = 0; i < m; i++) db[i] += v->dk_y * (float)(v->dk_n - i) * (1.0f / 220.0f);
        v->dk_n = (uint16_t)(v->dk_n - m);
    }
    if (!v->astage && !gate && !v->fresh) { v->pitch = target; return; }   /* silent: costs nothing */
    for (i = 0; i < NS / 4u; i++) ((uint32_t *)q)[i] = ((const uint32_t *)src)[i];   /* (Q's rows: word aligned) */
    engine = q[S_ENGINE] < E_N ? q[S_ENGINE] : E_ANALOG;
#ifdef RECESS
    if (vi >= LV0) engine = E_DRUMS;                    /* (a lane: always a drum) */
#endif
    if (v->fresh && v->eng != engine) {                 /* another engine than it played last: its states from nothing */
        for (i = 0; i < 6u; i++) v->m1[i] = v->m2[i] = 0.0f;
        for (i = 0; i < 4u; i++) v->f[i] = 0.0f;
        for (i = 0; i < 3u; i++) { v->wd[i] = v->wt[i] = v->pk[i] = 0.0f; v->uni[i] = 1.0f; }
        v->tl[0] = v->tl[1] = v->exc = v->penv = v->nenv = v->clock = v->fenv = v->aenv = 0.0f;
        v->eng = (uint8_t)engine;
    }
#ifdef RECESS
    if (vi != KEYV && (v->lockc || v->lockd)) {          /* a step's locks, for this note */
        uint8_t c = (uint8_t)(v->lockc - 1u > 127u ? 127u : v->lockc - 1u), d = (uint8_t)(v->lockd - 1u > 127u ? 127u : v->lockd - 1u);
        if (v->lockc) q[engine == E_FM ? F_BRIGHT : engine == E_DRUMS ? D_TONE : engine == E_RESON ? R_BRIGHT : engine == E_TEXTURE ? TX_TONE
                        : engine == E_WEST ? WC_FOLD : engine == E_ORGAN ? OR_TONE : A_CUTOFF] = c;
        if (v->lockd) {
            if (engine == E_FM) q[F_AD] = d;
            else if (engine == E_DRUMS) q[D_DECAY] = d;
            else if (engine == E_RESON) q[R_DECAY] = d;
            else if (engine == E_CHIP) q[CP_RELEASE] = d;
            else if (engine == E_WEST) q[WC_DECAY] = d;
            else if (engine == E_ORGAN) q[OR_PDECAY] = d;
            else q[A_AD] = q[A_FD] = d;
        }
    }
    for (i = 0; i < v->lkn; i++) q[v->lkp[i] % NS] = v->lkv[i];   /* its step's locks */
#else
    if (vi != KEYV && (v->lockc | v->lockd | v->lkn)) step_locks(v, q, engine);   /* a step's locks, for this note (out of the way) */
#endif
    if (q[S_DRIFT] && engine != E_DRUMS) {             /* DRIFT: each note a little out, wandering slowly */
        float d = (float)q[S_DRIFT] * (1.0f / 127.0f), depth = d * d * 0.35f;
        if (v->fresh) { v->dr = v->drt = rnd_f(v) * depth; v->drn = 0; }
        if (v->drn == 0u) { v->drt = rnd_f(v) * depth; v->drn = (uint16_t)(800u + (v->noise >> 20)); }
        v->drn--;
        v->dr += (v->drt - v->dr) * 0.002f;
    } else v->dr = 0.0f;
    v->pofs = v->dr + tape_p[t % NSEQ];
    before = bus[t][n - 1u];
#ifdef RECESS
    (void)gate; (void)target; (void)sd;
    run_drums(v, n, q, bus[t]);                         /* (RECESS: drums only; the synth engines are not in it) */
#else
    switch (engine) {
    case E_FM: run_fm(v, n, q, gate, target, bus[t]); break;
    case E_DRUMS: run_drums(vi, n, q, bus[t]); return;  /* (GENERATE's BEAT) */
    case E_RESON: run_reson(v, n, q, gate, target, bus[t], sd); break;
    case E_TEXTURE: run_texture(v, n, q, gate, target, bus[t], sd); break;
    case E_CHIP: run_chip(v, n, q, gate, target, bus[t]); break;
    case E_WEST: run_west(v, n, q, gate, target, bus[t]); break;
    case E_ORGAN: run_organ(v, n, q, gate, target, bus[t], sd); break;
    default:
        if (engine == E_PHASE || (engine != E_SWARM && (q[A_RING] | q[A_FM] | q[A_FMENV])) || (q[A_FTYPE] >= FT_LADDER && q[A_FTYPE] < FT_N))
            run_subx(v, n, q, gate, target, bus[t], sd, engine);   /* (what came since: its own loop) */
        else run_sub(v, n, q, gate, target, bus[t], sd, engine);
        break;
    }
#endif
    v->last_y = bus[t][n - 1u] - before;
    if (engine != E_RESON) v->loud = v->aenv;
    if (v->astage == 3u && engine != E_FM && engine != E_DRUMS && engine != E_RESON && v->aenv * v->vel < 0.002f) {
        steal(v); v->astage = v->fstage = 0; v->aenv = v->fenv = 0.0f;   /* a tail too quiet to hear (54 dB down): done */
    }
}

void voice_load(uint32_t pct)                           /* render: the last block took pct % of its time */
{
    load_pct = (uint8_t)(pct > 255u ? 255u : pct);
    g_top = (float)pct > g_top ? (float)pct : g_top * 0.997f;   /* (the most of late: fading over seconds) */
    load_top = (uint8_t)(g_top > 255.0f ? 255.0f : g_top);
    if (pct >= 95u && !guard_lvl) guard_lvl = 1u;       /* (nearly over in one block: the swarms thin at once, no further) */
#ifdef RECESS
    if (pct >= 100u && guard_lvl < 2u) guard_lvl = 2u;  /* (RECESS: a block over: room for 10 at once) */
#endif
    if (pct >= 70u) g_cut = 1u;                         /* getting short: a tail goes now (the next step's notes land on */
    if (pct >= 78u) {                                   /*  fewer); short of time four blocks running: ease more */
        g_calm = 0;
        if (++g_over >= 4u) { g_over = 0; if (guard_lvl < 3u) guard_lvl = (uint8_t)(guard_lvl + 1u); }
    } else {
        g_over = 0;
        if (pct < 60u) { if (++g_calm >= 344u) { g_calm = 0; if (guard_lvl) guard_lvl = (uint8_t)(guard_lvl - 1u); } }   /* (2 s at ease: a step back) */
        else g_calm = 0;
    }
}

#ifdef RECESS
/* MACROS: DECAY, TONE (down: the low-pass lanes darker and every drum's TONE; up: TONE brighter), SPACE (the sends),
 * CRUSH (CRUSH and a little LO-FI), on every lane whose MACROS is ON; as offsets, so the knobs' own values stay */
volatile uint16_t throw_mask;
static uint8_t c7(int32_t v) { return (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v); }
void macro_apply(void)
{
    uint32_t t;
    if (!rcs.mdecay && !rcs.mtone && !rcs.mspace && !rcs.mcrush) return;
    for (t = NTRACK; t < NSEQ; t++) {
        uint8_t *q = Q[t];
        if (!q_ok[t] || !q[D_MACRO]) continue;
        if (rcs.mdecay) q[D_DECAY] = c7((int32_t)q[D_DECAY] + rcs.mdecay * 64 / 100);
        if (rcs.mtone < 0 && q[D_FTYPE] == 0u) q[D_CUTOFF] = c7((int32_t)q[D_CUTOFF] + rcs.mtone * 127 / 100);
        if (rcs.mtone) q[D_TONE] = c7((int32_t)q[D_TONE] + rcs.mtone * 64 / 100);
        if (rcs.mspace) { q[S_DELAY] = c7((int32_t)q[S_DELAY] + rcs.mspace * 64 / 100); q[S_REVERB] = c7((int32_t)q[S_REVERB] + rcs.mspace); }
        if (rcs.mcrush) { q[S_CRUSH] = c7((int32_t)q[S_CRUSH] + rcs.mcrush); q[S_LOFI] = c7((int32_t)q[S_LOFI] + rcs.mcrush / 3); }
    }
}
/* PUMP: a lane's hits (SOURCE), or each quarter, duck the other lanes by their PUMP amount, DEPTH deep, back over RELEASE */
float pumpg[NSEQ];
static float p_env;
static uint32_t p_seen, p_q;
void pump_block(uint32_t n)
{
    uint32_t t, trig = 0;
    float depth = (float)(rcs.pdepth > 100u ? 100u : rcs.pdepth) * 0.01f;
    if (rcs.psrc < NLANE) { uint32_t c = voice_count[NTRACK + rcs.psrc]; if (c != p_seen) { p_seen = c; trig = depth > 0.0f; } }
    else if (running) { uint32_t q4 = rcs_tick / 4u; if (q4 != p_q) { p_q = q4; trig = 1u; } }
    if (trig) p_env = 1.0f;
    else p_env -= p_env * (float)n / (441.0f + (float)rcs.prel * 220.0f);   /* (RELEASE: 10 ms to 0.6 s) */
    for (t = 0; t < NSEQ; t++)
        pumpg[t] = t < NTRACK || t - NTRACK == rcs.psrc || depth <= 0.0f ? 1.0f : 1.0f - depth * p_env * (float)lanes[t - NTRACK].snd[D_PUMP] * (1.0f / 127.0f);
}
#endif
#if !defined RECESS && defined OSS_TEST
static uint8_t blk_n[NTRACK];
uint32_t voice_trk_locks(uint32_t t, uint8_t *p, uint8_t *v, uint32_t *bus)   /* (the tests: a track's voice's locks) */
{
    uint32_t i, n;
    const voice_t *vo;
    t %= NTRACK;
    *bus = blk_n[t];
    if (main_of[t] >= NPOOL) return 0;
    vo = &VO[main_of[t]];
    for (i = 0, n = vo->lkn; i < n; i++) { p[i] = vo->lkp[i]; v[i] = vo->lkv[i]; }
    return n;
}
#endif
#if defined RECESS && defined OSS_TEST
uint32_t voice_lane_locks(uint32_t l, uint8_t *p, uint8_t *v)   /* (the tests: a lane's voice's locks) */
{
    uint32_t i;
    const voice_t *vo = &VO[LV0 + l % NLANE];
    for (i = 0; i < vo->lkn; i++) { p[i] = vo->lkp[i]; v[i] = vo->lkv[i]; }
    return vo->lkn;
}
uint32_t voice_lane_on(uint32_t l) { const voice_t *v = &VO[LV0 + l % NLANE]; return v->astage || v->fresh || v->pd_on; }
uint32_t voice_lanes_on(void)                           /* (the tests: lanes sounding now) */
{
    uint32_t i, n = 0;
    for (i = LV0; i < NVO; i++) n += VO[i].astage || VO[i].fresh || VO[i].pd_on;
    return n;
}
uint32_t voice_lanes_weight(void)                       /* (the tests: the room they take) */
{
    uint32_t i, n = 0;
    for (i = LV0; i < NVO; i++) if (VO[i].astage || VO[i].fresh) n += drum_weight(lanes[i - LV0].snd);
    return n;
}
#endif
uint32_t voice_busy(void)
{
    uint32_t i, n = 0;
    for (i = 0; i < NPOOL; i++) n += VO[i].astage || VO[i].gate_left > 0 || VO[i].fresh;
    return n;
}

static inline __attribute__((always_inline)) void cut_tail(void)   /* the quietest voice let go: gone, its last sample faded */
{
    uint32_t i, best = NVO;
    float lo = 1e9f;
    for (i = 0; i < NVO; i++) {
        const voice_t *v = &VO[i];
        uint32_t held = i == KEYV ? v->k_gate || v->k_trig != v->k_seen : v->gate_left > 0;
        if (v->astage && !held && !v->fresh && v->loud < lo) { lo = v->loud; best = i; }
    }
    if (best < NVO) {
        voice_t *v = &VO[best];
        steal(v);
        v->astage = v->fstage = 0; v->aenv = v->fenv = 0.0f;
        for (i = 0; i < 6u; i++) v->m1[i] = v->m2[i] = 0.0f;
    }
}

static float fxi_d[BLK], fxi_r[BLK], fxi_c[BLK], fxo_l[BLK], fxo_r[BLK];   /* the effects: the last block's sends, out */
static uint32_t fx_n;
/* The two cores share the work evenly, block by block: each voice that sounds (and the effects) goes to the core with
 * less to do so far, the costliest first, by what each took the last time (measured: an engine, a lane full of hits
 * and the effects' tails cost what they cost here, not what a fixed split guessed). A voice that's silent isn't run. */
static uint8_t run_on[NVO + 1u];                        /* this block: 0 not run, 1 the second core, 2 this one (NVO: the effects) */
static uint32_t vcost[NVO + 1u], xcost;                 /* (ticks, the last times it ran: a running average; the job's own) */
volatile uint8_t oss_split = 1u;                        /* (0: the fixed split as before, for comparing in the emulator) */
/* The mix, shared too: a track with nothing but its pan and sends (no DRIVE, CRUSH, LO-FI, TAPE, side) is a sum, so each
 * core adds in what its own voices made; the rest, the second core's sum and the effects come together after */
static float mg[NSEQ][5];                               /* (this block: each track's left, right, and three sends) */
static uint8_t lin[NSEQ], wrote[3][NSEQ];               /* (a sum; which core's bus it got something on) */
static float mix1[5][BLK];                              /* (the second core's: left, right, the sends) */
#ifdef RECESS
/* RECESS: a lane not a sum (its own drive, crush, lo-fi), heard from its own voice only, is mixed by the core that ran
 * that voice, as soon as it has: own_c 1 or 2 (0: after, on this core, from both cores' buses) */
static uint8_t own_c[NSEQ];
static const float zeros[BLK];
static float *const mo1[5] = {mix1[0], mix1[1], mix1[2], mix1[3], mix1[4]};
static float *const mo2[5] = {mixl, mixr, snd_d, snd_r, snd_c};
RAMCODE static void own_mix(uint32_t t, uint32_t n, float *const o[5], const float *b0, const float *b1);
#else
#if !defined OSS_TEST
static uint8_t blk_n[NTRACK];
#endif
static uint8_t blk_on;                                  /* (the tracks with any: bits) */
static uint8_t blk_p[NTRACK][VLK], blk_v[NTRACK][VLK];   /* each track's last step's locks on its own
                                                         * knobs (pan, sends, drive, crush, lofi, tape) */
static void bus_locks(void)                             /* (render, from the flash) */
{
    uint32_t t, i;
    for (t = 0; t < NTRACK; t++) if (q_ok[t]) for (i = 0; i < blk_n[t]; i++) Q[t][blk_p[t][i] % NS] = blk_v[t][i];
}
#endif
static inline __attribute__((always_inline)) uint32_t sounding(uint32_t i)
{
    const voice_t *v = &VO[i];
#ifdef RECESS
    if (v->pd_on) return 1u;
#endif
    return v->astage || v->fresh || v->gate_left > 0 || v->dk_n || (i == KEYV && (v->k_gate || v->k_trig != v->k_seen));
}
#ifdef RECESS
static inline __attribute__((always_inline)) void bus_take(uint32_t core, float (*bus)[BLK], uint32_t t)
{                                                       /* (a track's bus, the first time its core writes it this block: from 0) */
    uint32_t j;
    if (wrote[core][t]) return;
    wrote[core][t] = 1u;
    for (j = 0; j < BLK; j++) bus[t][j] = 0.0f;
}
static inline __attribute__((always_inline)) void pend_go(voice_t *v)   /* (the note that waited: now) */
{
    uint32_t k;
    v->pd_on = 0;
    v->note = v->pd_note; v->gate_left = v->pd_gate; v->vel = v->pd_vel; v->accent = v->pd_acc; v->slide = 0;
    v->lkn = v->pd_lkn; for (k = 0; k < 6u; k++) { v->lkp[k] = v->pd_lkp[k]; v->lkv[k] = v->pd_lkv[k]; }
    v->lockc = v->pd_lockc; v->lockd = v->pd_lockd;
    v->fresh = 1u;
}
#endif
RAMCODE static void run_one(uint32_t i, uint32_t core, float (*bus)[BLK], float (*side)[BLK])
{
    uint32_t t0;
    if (run_on[i] != core) return;
    t0 = oss_split ? H->ticks() : 0u;
    if (i == NVO) {
        static uint32_t fxs_n;
        if ((fxs_n++ & (64u / BLK - 1u)) == 0u) FAR(fx_setup)();   /* (the tempo, the knobs: every 64 samples) */
        for (i = 0; i < BLK; i++) fxo_l[i] = fxo_r[i] = 0.0f;
#ifdef OSS_PROF
        { uint32_t pf = H->ticks();
#endif
        if (fx_n) fx_block(fxo_l, fxo_r, fxi_d, fxi_r, fxi_c, fx_n);   /* (a block behind: 0.36 ms) */
#ifdef OSS_PROF
          prof_c[P_FX] += H->ticks() - pf; prof_c[P_FXC] = core; }
#endif
        i = NVO;
    } else {
        voice_t *v = &VO[i];
#ifdef RECESS
        bus_take(core, bus, v->trk % NSEQ);
        if (v->dk_n) bus_take(core, bus, v->dk_t % NSEQ);
        if (v->pd_on) {                                 /* a note from its own sample: what sounds till then, then it */
            uint32_t k = v->pd_at < job_n ? v->pd_at : 0u;
            if (k) FAR(voice_run)(i, k, bus, side);
            pend_go(v);
            FAR(voice_run)(i, job_n - k, (float (*)[BLK])(&bus[0][0] + k), side);
        } else FAR(voice_run)(i, job_n, bus, side);
        if (v->dk_n) bus_take(core, bus, v->dk_t % NSEQ);   /* (a tail that began: its own track's bus, its own voice's) */
#else
        wrote[core][v->trk % NSEQ] = 1u;
        if (v->dk_n) wrote[core][v->dk_t % NSEQ] = 1u;
        FAR(voice_run)(i, job_n, bus, side);
        if (v->dk_n) wrote[core][v->dk_t % NSEQ] = 1u;  /* (a tail that began: on its own track's bus) */
#endif
#ifdef RECESS
        if (i >= LV0 && own_c[NTRACK + i - LV0] == core) own_mix(NTRACK + i - LV0, job_n, core == 1u ? mo1 : mo2, bus[NTRACK + i - LV0], zeros);
#endif
    }
    if (oss_split) vcost[i] = (vcost[i] * 3u + (H->ticks() - t0)) / 4u;
}
RAMCODE static void mix_sums(uint32_t core, float (*bus)[BLK], float (*side)[BLK], float *l, float *r, float *d, float *rv,
                             float *c)                  /* (a core's buses, the tracks that are sums: into its own mix) */
{
    uint32_t t, i, n = job_n;
#ifndef RECESS
    for (i = 0; i < n; i++) l[i] = r[i] = d[i] = rv[i] = c[i] = 0.0f;
#endif
    for (t = 0; t < NSEQ; t++) {
        const float *b = bus[t];
        float gl, gr, sd, sr, sc;
        if (!lin[t] || !wrote[core][t]) continue;
        gl = mg[t][0]; gr = mg[t][1]; sd = mg[t][2]; sr = mg[t][3]; sc = mg[t][4];
        for (i = 0; i < n; i++) {
            float x = b[i];
            l[i] += x * gl; r[i] += x * gr;
            d[i] += x * sd; rv[i] += x * sr; c[i] += x * sc;
        }
        if (t < NTRACK && side_on[t])                   /* (SWARM, RESONATOR, TEXTURE: the side, opposite on each) */
            for (i = 0; i < n; i++) { l[i] += side[t][i]; r[i] -= side[t][i]; }
    }
}
RAMCODE static void job(uint32_t arg)                   /* (the second core) its voices, maybe the effects */
{
    uint32_t i, t, t0;
    (void)arg;
#ifdef RECESS
    for (i = 0; i < job_n; i++) mix1[0][i] = mix1[1][i] = mix1[2][i] = mix1[3][i] = mix1[4][i] = 0.0f;
#endif
#ifdef RECESS
    for (t = 0; t < NSEQ; t++) wrote[1][t] = 0;         /* (each bus cleared by its first writer: one set, both cores) */
#else
    for (t = 0; t < NSEQ; t++) { wrote[1][t] = 0; if (q_ok[t]) for (i = 0; i < BLK; i++) bus1[t][i] = 0.0f; }   /* (only the */
    for (t = 0; t < NTRACK; t++) if (side_on[t]) for (i = 0; i < BLK; i++) side1[t][i] = 0.0f;   /*  sounding: no other is read) */
#endif
    for (i = 0; i <= NVO; i++) run_one(i, 1u, bus1, side1);
    t0 = oss_split ? H->ticks() : 0u;
    mix_sums(1u, bus1, side1, mix1[0], mix1[1], mix1[2], mix1[3], mix1[4]);
#ifdef OSS_PROF
    { uint32_t pm = H->ticks();
#endif
    FAR(mod_block)(job_n);                              /* the modulators: what the next block's steps and sounds hear */
    FAR(stutter_rec)();                                 /* (STUTTER, not held: the last block's mix, kept) */
#ifdef OSS_PROF
      prof_c[P_MOD] += H->ticks() - pm; }
#endif
    if (oss_split) xcost = (xcost * 3u + (H->ticks() - t0)) / 4u;
}
static float tlp[NTRACK][2];                            /* (TAPE's dulling, each track's) */
RAMCODE static void own_mix(uint32_t t, uint32_t n, float *const o[5], const float *b0, const float *b1)   /* (a track not a sum) */
{
    const uint8_t *q;
    float gl, gr, dr, sd, sr, sc, qn = 0.0f, tp = 0.0f, tpc = 1.0f;
    float *const ol = o[0], *const or_ = o[1], *const od = o[2], *const orv = o[3], *const oc = o[4];
    uint32_t hold, extra, i;
    q = Q[t];
    if (t < NTRACK && q[S_TAPE]) { tp = (float)q[S_TAPE] * (1.0f / 127.0f); tpc = 1.0f - tp * 0.7f; }
    extra = t < NTRACK && (side_on[t] || tp > 0.0f);
    dr = 1.0f + (float)q[S_DRIVE] * (6.0f / 127.0f);
    if (q[S_CRUSH]) qn = (float)(1u << (15u - (uint32_t)q[S_CRUSH] * 13u / 127u));   /* 16 bits .. 3 */
    hold = 1u + (uint32_t)q[S_LOFI] / 4u;
    gl = q[S_PAN] <= 64u ? 1.0f : (float)(127u - q[S_PAN]) * (1.0f / 63.0f);
    gr = q[S_PAN] >= 64u ? 1.0f : (float)q[S_PAN] * (1.0f / 64.0f);
    sd = (float)q[S_DELAY] * (1.0f / 127.0f); sr = (float)q[S_REVERB] * (1.0f / 127.0f); sc = (float)q[S_CHORUS] * (1.0f / 127.0f);
#ifdef RECESS
    if (t >= NTRACK) {
        gl *= pumpg[t]; gr *= pumpg[t]; sd *= pumpg[t]; sr *= pumpg[t]; sc *= pumpg[t];
        if (throw_mask >> (t - NTRACK) & 1u) { if (rcs.throw_to != 1u) sd = 1.0f; if (rcs.throw_to != 0u) sr = 1.0f; }
    }
#endif
    {
    const uint32_t drv = q[S_DRIVE] != 0u;          /* (all held here: a store to the mix may not change them) */
    const float dg = 1.0f / (0.7f + 0.3f * dr), iqn = qn > 0.0f ? 1.0f / qn : 0.0f;   /* (qn: 2 to a power: exact) */
    const uint32_t cg = sc != 0.0f;                 /* (the chorus send: mostly none) */
    float hx = ins_hold[t];
    uint32_t hc = ins_cnt[t];
    for (i = 0; i < n; i++) {
        float x = b0[i] + b1[i];
        if (drv) x = softclip(x * dr) * dg * 1.4f;
        if (qn > 0.0f) x = (float)(int32_t)(x * qn + (x < 0.0f ? -0.5f : 0.5f)) * iqn;
        if (hold > 1u) {                            /* LO-FI: a sample held for several */
            if (hc == 0u) { hx = x; hc = hold; }
            hc--;
            x = hx;
        }
        if (extra) {                                /* the side (SWARM, RESONATOR, TEXTURE wide); TAPE: warm and dull */
            float s = side_on[t] ? side0[t][i] + side1[t][i] : 0.0f;
            if (tp > 0.0f) {
                x = softclip(x * (1.0f + tp * 1.5f)) * (1.0f / (1.0f + tp * 0.4f));
                tlp[t][0] += tpc * (x - tlp[t][0]); tlp[t][1] += tpc * (s - tlp[t][1]);
                x = tlp[t][0]; s = tlp[t][1];
            }
            ol[i] += s; or_[i] -= s;
        }
        ol[i] += x * gl;
        or_[i] += x * gr;
        od[i] += x * sd; orv[i] += x * sr;
        if (cg) oc[i] += x * sc;
    }
    ins_hold[t] = hx; ins_cnt[t] = hc;
    }
}
RAMCODE static void share(void)                         /* (before the second core starts) who runs what */
{
    uint32_t idx[NVO + 1u], c[NVO + 1u], na = 0, i, j, load[3] = {0, xcost, 0};   /* (the second core's own work first) */
    if (!oss_split) {                                   /* (as before: voices 0-4, lanes 0-3 and the effects there) */
        for (i = 0; i <= NVO; i++) run_on[i] = (uint8_t)(i < 5u || (i >= LV0 && i < LV0 + 4u) || i == NVO ? 1u : 2u);
        return;
    }
    for (i = 0; i <= NVO; i++) {
        run_on[i] = 0;
        if (i == NVO || sounding(i)) {
            uint32_t w = vcost[i] ? vcost[i] : 1u;
            for (j = na; j > 0u && c[j - 1u] < w; j--) { c[j] = c[j - 1u]; idx[j] = idx[j - 1u]; }   /* (the costliest first) */
            c[j] = w; idx[j] = i; na++;
        } else if (i == KEYV) run_on[i] = 2u;           /* (the keys' voice, silent: it follows the key still) */
    }
    for (j = 0; j < na; j++) {
        uint32_t k = load[1] <= load[2] ? 1u : 2u;
#ifdef RECESS
        if (idx[j] < LV0) k = 2u;                       /* (RECESS: the track's voices all here: its bus is one) */
#endif
        run_on[idx[j]] = (uint8_t)k;
        load[k] += c[j];
    }
}

/* the guard, on the whole mix as it comes out, always: held louder than -9 dB (its mean square, rising in a third
 * of a second, falling in a second) it is turned down to -9 dB, its sound as it was (after the soft clip: only
 * quieter); no peak past -1 dB. Mixes as they're made stay under it (ACID's loudest bars: under 1 dB down) */
static float guard_ms, guard_g = 1.0f;
#define GUARD_MS 0.1259f                                /* (-9 dB, as a mean square: 10^(-0.9)) */
static float guard_gain(float sum, uint32_t n)          /* the gain this block ends on, from its sum of squares */
{
    float ms, a;
    ms = sum * 0.5f / (float)(n ? n : 1u);
    a = (float)n / ((ms > guard_ms ? 0.3f : 1.0f) * 44100.0f);
    guard_ms += (ms - guard_ms) * (a < 1.0f ? a : 1.0f);
    if (!(guard_ms < 1.0e6f)) guard_ms = 1.0e6f;       /* (never NaN, never infinite) */
    return guard_ms > GUARD_MS ? sqrt_f(GUARD_MS / guard_ms) : 1.0f;
}

/* GLO > MIXER's meters, measured only while it's on show: each track's (and lane's) peak, after its LEVEL, before its
 * pan; the mix's, as it goes out (after the guard). Every other sample: enough for a meter */
volatile uint8_t meter_on;
static float meter_pk[NSEQ], meter_o;
static void meter_block(uint32_t n)
{
    uint32_t t, i;
    for (t = 0; t < NSEQ; t++) {
        const float *a, *b;
        float p = meter_pk[t];
        if (!q_ok[t]) continue;
#ifdef RECESS
        if (!(wrote[1][t] | wrote[2][t])) continue;
        a = bus0[t]; b = 0;
#else
        a = wrote[2][t] ? bus0[t] : 0; b = wrote[1][t] ? bus1[t] : 0;
#endif
        for (i = 0; i < n; i += 2u) {
            float x = (a ? a[i] : 0.0f) + (b ? b[i] : 0.0f);
            if (x < 0.0f) x = -x;
            if (x > p) p = x;
        }
        meter_pk[t] = p;
    }
}
static void meter_out(uint32_t n)
{
    uint32_t i;
    float p = meter_o;
    for (i = 0; i < n; i += 2u) {
        float x = mixl[i] < 0.0f ? -mixl[i] : mixl[i], y = mixr[i] < 0.0f ? -mixr[i] : mixr[i];
        if (x > p) p = x;
        if (y > p) p = y;
    }
    meter_o = p;
}
void voice_meters(float *pk, float *out, float *guard)  /* the peaks since last asked (then from 0), the guard's gain now */
{
    uint32_t t;
    for (t = 0; t < NSEQ; t++) { pk[t] = meter_pk[t]; meter_pk[t] = 0.0f; }
    *out = meter_o; meter_o = 0.0f;
    *guard = guard_g;
}

RAMCODE void voice_block(int32_t *out, uint32_t n)
{
    uint32_t i, t, on1 = 0, swarms = 0;
    if (n > BLK) n = BLK;
    if (hush_req != hush_seen) {                        /* ALL SOUND OFF: every voice, its tail too, now */
        hush_seen = hush_req;
        for (i = 0; i < NVO; i++) { VO[i].astage = VO[i].fstage = 0; VO[i].aenv = VO[i].fenv = 0.0f; VO[i].gate_left = 0; VO[i].fresh = 0; VO[i].dk_n = 0;
                                    for (t = 0; t < 6u; t++) VO[i].m1[t] = VO[i].m2[t] = 0.0f;
#ifdef RECESS
                                    VO[i].pd_on = 0;
#endif
                                  }
        for (i = 0; i < NTRACK; i++) main_of[i] = NPOOL;
    }
    if (g_cut) { g_cut = 0; cut_tail(); }               /* short of time: the quietest tail goes */
    VO[KEYV].trk = key_trk;
#ifdef RECESS
    FAR(voice_at)(0);                                   /* (the keys' hits: from the block's top) */
#endif
#ifdef RECESS
    for (i = 0; i < NLANE; i++)                         /* the keys' lane hits */
    {                                                   /* (a BASS: held till its key is let go) */
        if (lane_req[i] != lane_seen[i]) {
            lane_seen[i] = lane_req[i];
            FAR(voice_note)(NTRACK + i, lane_req_note[i], lane_req_vel[i], IS_NOTES(lanes[i].snd[D_DRUM]) ? 44100 * 60 : 64, 0, 0, 0);
        }
        if (lane_off_req[i] != lane_off_seen[i]) {
            lane_off_seen[i] = lane_off_req[i];
            if (VO[LV0 + i].gate_left > 0) VO[LV0 + i].gate_left = 0;
            if (VO[LV0 + i].pd_on) VO[LV0 + i].pd_gate = 1;
        }
    }
#else
    FAR(lane_keys)();                                   /* the keys' lane hits (in the flash: the RAM code is full) */
#endif
#ifdef RECESS
    for (t = 0; t < NSEQ; t++) q_ok[t] = 0;
    for (i = 0; i < NVO; i++) {                         /* the sounds of the tracks (and lanes) that sound (and wait) */
        voice_t *v = &VO[i];
        t = v->trk % NSEQ;
        if ((v->astage || v->fresh || v->pd_on || v->gate_left > 0 || (i == KEYV && (v->k_gate || v->k_trig != v->k_seen))) && !q_ok[t]) {
            voice_live_all(t, Q[t]);
            q_ok[t] = 1u;
        }
        if (v->dk_n && !q_ok[v->dk_t % NSEQ]) { voice_live_all(v->dk_t % NSEQ, Q[v->dk_t % NSEQ]); q_ok[v->dk_t % NSEQ] = 1u; }
    }
#else
    for (t = 0; t < NSEQ; t++) q_ok[t] = 0;
    for (i = 0; i < NVO; i++) {                         /* the sounds of the tracks (and lanes) that sound */
        voice_t *v = &VO[i];
        t = v->trk % NSEQ;
        if ((v->astage || v->fresh || v->gate_left > 0 || (i == KEYV && (v->k_gate || v->k_trig != v->k_seen))) && !q_ok[t]) {
            voice_live_all(t, Q[t]);
            q_ok[t] = 1u;
        }
        if (v->dk_n && !q_ok[v->dk_t % NSEQ]) { voice_live_all(v->dk_t % NSEQ, Q[v->dk_t % NSEQ]); q_ok[v->dk_t % NSEQ] = 1u; }
    }
#endif
#ifdef RECESS
    FAR(macro_apply)();                                 /* MACROS: on the sounds of the lanes that sound */
#else
    if (blk_on) FAR(bus_locks)();                       /* (a step's locks on its track's own knobs) */
#endif
    for (t = 0; t < NTRACK; t++) {                      /* TAPE: each track's wow (0.55 Hz) and flutter (6.3 Hz), as pitch */
        static float tw[NTRACK], tf[NTRACK];
        uint32_t e = Q[t][S_ENGINE];
        tw[t] += 0.55f * (float)n * (1.0f / 44100.0f); if (tw[t] >= 1.0f) tw[t] -= 1.0f;
        tf[t] += 6.3f * (float)n * (1.0f / 44100.0f); if (tf[t] >= 1.0f) tf[t] -= 1.0f;
        tape_p[t] = q_ok[t] && Q[t][S_TAPE] ? (float)Q[t][S_TAPE] * (1.0f / 127.0f)
                    * (0.11f * sine_i(tw[t]) + 0.035f * sine_i(tf[t]) * (0.7f + 0.3f * sine_i(tw[t] * 3.0f))) : 0.0f;
        side_on[t] = (uint8_t)(q_ok[t] && (e == E_SWARM || e == E_RESON || e == E_TEXTURE || e == E_ORGAN));
        if (side_on[t]) swarms |= e == E_SWARM;
    }
#define NSWV (NPOOL + 1u)                               /* (a HOLD lane's swarm, on its own voice: never thinned) */
#ifndef RECESS
    swarms |= lane_sw;                                  /* (LANES: a synth lane's swarm notes, the ten's: lane_keys found them) */
#endif
    if (swarms) {                                       /* SWARM: 28 oscillators in all, the quietest swarms thinned first */
        uint32_t nsw = 0, sum = 0, idx[NSWV], j;
        for (i = 0; i < NSWV; i++) {
            voice_t *v = &VO[i];
            if ((v->astage || v->fresh || (i == KEYV && v->k_gate)) && Q[v->trk % NSEQ][S_ENGINE] == E_SWARM) { v->uni_n = 7u; idx[nsw++] = i; sum += 7u; }
        }
        while (sum > SW_BUDGET[guard_lvl & 3u]) {
            uint32_t best = NVO;
            float lo = 1e9f;
            for (j = 0; j < nsw; j++) { voice_t *v = &VO[idx[j]]; if (v->uni_n > 3u && v->loud + (float)v->uni_n * 0.0001f < lo) { lo = v->loud + (float)v->uni_n * 0.0001f; best = idx[j]; } }
            if (best == NVO) break;
            VO[best].uni_n = (uint8_t)(VO[best].uni_n - 2u); sum -= 2u;
        }
    }
    job_n = n;
    for (t = 0; t < NSEQ; t++) {                        /* each track's pan and sends; a sum, or not */
        const uint8_t *q = Q[t];
        lin[t] = 0;
        if (!q_ok[t]) continue;
        mg[t][0] = q[S_PAN] <= 64u ? 1.0f : (float)(127u - q[S_PAN]) * (1.0f / 63.0f);
        mg[t][1] = q[S_PAN] >= 64u ? 1.0f : (float)q[S_PAN] * (1.0f / 64.0f);
        mg[t][2] = (float)q[S_DELAY] * (1.0f / 127.0f); mg[t][3] = (float)q[S_REVERB] * (1.0f / 127.0f);
        mg[t][4] = (float)q[S_CHORUS] * (1.0f / 127.0f);
        lin[t] = (uint8_t)(!q[S_DRIVE] && !q[S_CRUSH] && q[S_LOFI] < 4u && !(t < NTRACK && q[S_TAPE]));   /* (a side: a sum too) */
    }
#ifdef RECESS
    FAR(pump_block)(n);                                 /* PUMP: each lane's share of the duck, this block */
    for (t = NTRACK; t < NSEQ; t++) {
        if (pumpg[t] < 1.0f) for (i = 0; i < 5u; i++) mg[t][i] *= pumpg[t];
        if (throw_mask >> (t - NTRACK) & 1u) { if (rcs.throw_to != 1u) mg[t][2] = 1.0f; if (rcs.throw_to != 0u) mg[t][3] = 1.0f; }   /* a throw */
    }
#endif
    share();
#ifdef RECESS
    {                                                   /* (which lanes not sums one core mixes, as it runs their voice: */
        uint8_t w[NSEQ];                                /*  the ones only their own voice is heard on) */
        for (t = 0; t < NSEQ; t++) w[t] = 0;
        for (i = 0; i < NVO; i++) {
            const voice_t *v = &VO[i];
            if (!run_on[i] && !sounding(i)) continue;
            w[v->trk % NSEQ]++;
            if (v->dk_n && v->dk_t % NSEQ != v->trk % NSEQ) w[v->dk_t % NSEQ] = 2u;
        }
        for (t = 0; t < NSEQ; t++) {
            uint32_t v = LV0 + t - NTRACK;
            own_c[t] = (uint8_t)(t >= NTRACK && !lin[t] && q_ok[t] && w[t] == 1u && run_on[v] && VO[v].trk == t ? run_on[v] : 0u);
        }
    }
    for (i = 0; i < n; i++) mixl[i] = mixr[i] = snd_d[i] = snd_r[i] = snd_c[i] = 0.0f;
#endif
#ifdef OSS_PROF
    uint32_t pj = H->ticks(), pv;
#endif
    if (HB_HOST_HAS(H, c1_wait) && H->c1_run && H->c1_wait && H->c1_run(job, 0)) on1 = 1u;
    else job(0);
#ifdef OSS_PROF
    if (!on1) prof_c[P_JOB] += H->ticks() - pj;
    prof_c[P_ON1] = on1;
    pv = H->ticks();
#endif
#ifdef RECESS
    for (t = 0; t < NSEQ; t++) wrote[2][t] = 0;
#else
    for (t = 0; t < NSEQ; t++) { wrote[2][t] = 0; if (q_ok[t]) for (i = 0; i < BLK; i++) bus0[t][i] = 0.0f; }
    for (t = 0; t < NTRACK; t++) if (side_on[t]) for (i = 0; i < BLK; i++) side0[t][i] = 0.0f;
#endif
    for (i = 0; i <= NVO; i++) run_one(i, 2u, bus0, side0);
#ifdef OSS_PROF
    prof_c[P_V0] += H->ticks() - pv; pv = H->ticks();
#endif
    mix_sums(2u, bus0, side0, mixl, mixr, snd_d, snd_r, snd_c);   /* (this core's sums, while the other finishes) */
#ifdef OSS_PROF
    prof_c[P_MIX] += H->ticks() - pv; pv = H->ticks();
    if (on1) prof_c[P_JOB] += pv - pj;                  /* (core 1's job: from its start till this core is ready for it) */
#endif
    if (on1 && H->c1_wait() != 0) {                     /* (core 1 did not finish: done here, from the start) */
        job(0);
#ifndef RECESS
        mix_sums(2u, bus0, side0, mixl, mixr, snd_d, snd_r, snd_c);   /* (RECESS: this core's sums stand, not zeroed) */
#endif
    }
#ifdef OSS_PROF
    prof_c[P_WAIT] += H->ticks() - pv; pv = H->ticks();
#endif
    for (i = 0; i < n; i++) {                           /* the second core's sums */
        mixl[i] += mix1[0][i]; mixr[i] += mix1[1][i];
        snd_d[i] += mix1[2][i]; snd_r[i] += mix1[3][i]; snd_c[i] += mix1[4][i];
    }
    for (t = 0; t < NSEQ; t++) {                        /* each track (and lane): its own drive, crush, lo-fi, tape; pan; sends */
        float *const mo[5] = {mixl, mixr, snd_d, snd_r, snd_c};
        if (!q_ok[t]) { ins_cnt[t] = 0; continue; }
        if (lin[t]) continue;                           /* (summed already, by each core) */
#ifdef RECESS
        if (own_c[t]) continue;                         /* (mixed already, by the core that ran its voice) */
#endif
#ifdef RECESS
        own_mix(t, n, mo, wrote[1][t] | wrote[2][t] ? bus0[t] : zeros, zeros);   /* (one set of buses) */
#else
        own_mix(t, n, mo, bus0[t], bus1[t]);
#endif
    }
    if (meter_on) FAR(meter_block)(n);                  /* (GLO > MIXER on show) */
#ifdef RECESS
    FAR(bus_block)(mixl, mixr, n);                      /* the drum bus: the lanes' sum, before the effects come back */
#endif
#ifndef RECESS
    if (se_hush | song_gated) FAR(song_gate)(mixl, mixr, snd_d, snd_r, snd_c, n);   /* (the song: SILENCE) */
#endif
    for (i = 0; i < n && i < fx_n; i++) { mixl[i] += fxo_l[i]; mixr[i] += fxo_r[i]; }   /* the shared effects (oss_fx.c) */
    for (i = 0; i < n; i++) { fxi_d[i] = snd_d[i]; fxi_r[i] = snd_r[i]; fxi_c[i] = snd_c[i]; }
    fx_n = n;
    FAR(stutter_block)(mixl, mixr, n);                       /* PERFORM's STUTTER, REVERSE, HALF: the mix, held */
    {
        float sum = 0.0f, g = guard_g, tg, dg;
        for (i = 0; i < n; i++) {                       /* the mix: one voice as it was, more bend together */
            float a = softclip(mixl[i]), b = softclip(mixr[i]);
            mixl[i] = a; mixr[i] = b;
            sum += a * a + b * b;
        }
        tg = FAR(guard_gain)(sum, n);                   /* (the guard: held too loud, turned down) */
        dg = (tg - g) / (float)(n ? n : 1u);
        for (i = 0; i < n; i++) { g += dg; mixl[i] *= g; mixr[i] *= g; }
        guard_g = tg;
    }
    if (meter_on) FAR(meter_out)(n);
    for (i = 0; i < n; i++) {                           /* at most -1 dB */
        float a = mixl[i] * 29205.0f, b = mixr[i] * 29205.0f;   /* (Q15, rounded: truncating */
        out[2u * i] += (int32_t)(a + (a < 0.0f ? -0.5f : 0.5f));                        /*  roughened quiet tails) */
        out[2u * i + 1u] += (int32_t)(b + (b < 0.0f ? -0.5f : 0.5f));
    }
#ifdef OSS_PROF
    prof_c[P_MIX] += H->ticks() - pv;
#endif
    for (t = 0; t < NSEQ; t++) now_gate[t] = 0;
    for (i = 0; i < NVO; i++) {                         /* what plays now, for the screen */
        const voice_t *v = &VO[i];
        uint32_t gate = i == KEYV ? v->k_gate : v->gate_left > 0;
        if (gate || v->astage) {
            now_note[v->trk % NSEQ] = i == KEYV ? v->k_note : v->note;
            if (gate) now_gate[v->trk % NSEQ] = 1u;
        }
    }
}

uint32_t voice_idle(void)
{
    uint32_t i;
    for (i = 0; i < NVO; i++) {
        const voice_t *v = &VO[i];
        if (v->astage || v->gate_left > 0 || v->fresh || v->k_gate || v->k_trig != v->k_seen) return 0;
    }
    for (i = 0; i < NLANE; i++) if (lane_req[i] != lane_seen[i]) return 0;
    return fx_idle();
}

static uint32_t take_voice(void)                         /* a free voice; else the quietest let go; else the oldest */
{                                                       /* (eased far: no more than V_CAP sounding, a free one or not) */
    uint32_t i, best = NPOOL, oldest = NPOOL, oage = 0xFFFFFFFFu, free_v = NPOOL, on = 0;
    float lo = 1e9f;
    for (i = 0; i < NPOOL; i++) {
        const voice_t *v = &VO[i];
        if (!v->astage && v->gate_left <= 0 && !v->fresh) { if (free_v == NPOOL) free_v = i; continue; }
        on++;
        if (v->gate_left <= 0 && !v->fresh && v->loud < lo) { lo = v->loud; best = i; }
        if (v->age < oage && v->gate_left <= 0x40000000) { oage = v->age; oldest = i; }   /* (a HOLD lane's drone: not the
                                                         * oldest to take) */
    }
    if (free_v < NPOOL && on < V_CAP[guard_lvl & 3u]) return free_v;
    return best < NPOOL ? best : oldest < NPOOL ? oldest : free_v < NPOOL ? free_v : 0u;
}


#ifdef RECESS
/* RECESS: room for 12 classic drums at once (while the load guard eases, 11: a block nearly over; 10: one over, or
 * short of time for a while; then 8), each sound weighing what it costs (drum_weight, measured in fm1-emu's strict
 * mode: a classic 4, KICK, SHAKER, CLAP, PERC 3, HATS 4, SNARE and TOM 5, CYMBALS 6, a LAYER 1 more). A hit past that
 * takes the quietest's place (its last sample fading); if every other one only just began, the softest of them and
 * this one gives way: 0, this one is not played */
static const uint8_t LANE_CAP[4] = {12, 11, 10, 8};
static int lane_room(const voice_t *nv, float vel)
{
    uint32_t i, k, m = 0, on = 0, freed = 0, budget = LANE_CAP[guard_lvl & 3u] * 4u;
    uint32_t need = drum_weight(lanes[(uint32_t)(nv - &VO[LV0]) % NLANE].snd), who[NLANE], w[NLANE];
    float key[NLANE];
    for (i = LV0; i < NVO; i++) {                       /* the others sounding: what they take; which could give way */
        const voice_t *v = &VO[i];
        uint32_t wt;
        uint32_t fr = v->fresh || v->pd_on;             /* (one just begun, or waiting for its sample in this block) */
        float vv = v->pd_on ? v->pd_vel : v->vel;
        if (v == nv || !(v->astage || fr)) continue;
        wt = drum_weight(lanes[i - LV0].snd);
        on += wt;
        if (fr && vv >= vel) continue;                  /* (one just begun, as hard or harder: it stays) */
        for (k = m; k > 0u && key[k - 1u] > (fr ? 10.0f + vv : v->loud); k--) { key[k] = key[k - 1u]; who[k] = who[k - 1u]; w[k] = w[k - 1u]; }
        key[k] = fr ? 10.0f + vv : v->loud; who[k] = i; w[k] = wt; m++;   /* (tails first, the quietest first) */
    }
    if (on + need <= budget) return 1;
    for (k = 0; k < m && on + need > budget + freed; k++) freed += w[k];
    if (on + need > budget + freed) return 0;           /* (no room to be made: this one gives way) */
    for (i = 0; i < k; i++) {
        voice_t *v = &VO[who[i]];
        uint32_t j;
        steal(v);
        v->astage = v->fstage = 0; v->aenv = v->fenv = 0.0f; v->fresh = 0; v->gate_left = 0; v->ly[1] = 0.0f; v->pd_on = 0;
        for (j = 0; j < 6u; j++) v->m1[j] = v->m2[j] = 0.0f;
    }
    return 1;
}
#endif

#ifdef RECESS
static uint32_t vn_base, vn_in;                         /* (where in the voices' block the notes now begin: the sequencer's */
void voice_at(uint32_t at) { vn_base = at; vn_in = 0; } /*  slice, and where in it) */
void voice_at_in(uint32_t p) { vn_in = p; }
#else
void voice_at(uint32_t at) { (void)at; }
void voice_at_in(uint32_t p) { (void)p; }
#endif


void voice_note(uint32_t t, uint32_t pitch, uint32_t vel, int32_t gate, uint32_t flags, uint32_t lockc, uint32_t lockd)
{
    voice_t *v;
    uint32_t i, u;
    const uint8_t *snd;
#ifndef RECESS
    uint32_t held = 0, kv = NPOOL;
#endif
    t %= NSEQ;
    if (pitch > 127u) return;
#ifndef RECESS
    if (t >= NTRACK) {                                  /* LANES: a lane's notes are the ten's (no voices of their own) */
        uint32_t l = (t - NTRACK) % NLANE, hv = hold_v[l];
        if (lanes[l].snd[S_ENGINE] == E_DRUMS || lanes[l].snd[S_ENGINE] >= E_N) return;   /* (no drums here: an old set's) */
        if ((lanes[l].dest & LANE_HOLD) && running) {   /* HOLD: one voice, held, gliding on to each note */
            if (hv < NPOOL && VO[hv].trk == t && (VO[hv].astage || VO[hv].fresh) && VO[hv].gate_left > 0x40000000
                && VO[hv].eng == lanes[l].snd[S_ENGINE]) {
                v = &VO[hv];
                v->note = (uint8_t)pitch; v->slide = 1u; v->cn[0] = (uint8_t)pitch;
                v->vel_to = (float)(vel > 127u ? 127u : vel) * (1.0f / 127.0f);
                v->lockc = (uint8_t)lockc; v->lockd = (uint8_t)lockd;
                played[t] = 1u;
                voice_count[t] = voice_count[t] + 1u;
                return;
            }
            gate = 0x7FFFFFFF; held = 1u;               /* (from silence: held till it no longer holds) */
        }
    }
#else
    if (t >= NTRACK) {                                  /* a drum lane: its own voice, from the top */
        uint32_t l = t - NTRACK, drum = lanes[l].snd[D_DRUM];
        v = &VO[LV0 + l];
        if (!lane_room(v, (float)(vel > 127u ? 127u : vel) * (1.0f / 127.0f))) return;
        if (IS_MUTANT(drum)) mut_roll(l, rcs_ev_step);
        if (IS_NOTES(drum)) {                           /* BASS, VOX: a SLIDE glides on into its note, not again */
            if ((flags & N_SLIDE) && v->astage && !v->pd_on && !v->fresh) {
                v->trk = (uint8_t)t; v->note = (uint8_t)pitch; v->gate_left = gate > 1 ? gate : 1; v->slide = 1u;
                v->vel = (float)(vel > 127u ? 127u : vel) * (1.0f / 127.0f); v->accent = (uint8_t)(flags & N_ACCENT ? 1u : 0u);
                v->lkn = (uint8_t)(rcs_ev_step < MAXSTEP ? lock_take(l, rcs_ev_step, v->lkp, v->lkv, 6u) : 0u);
                played[t] = 1u;
                voice_count[t] = voice_count[t] + 1u;
                return;
            }
            if (v->astage) steal(v);                    /* (a note still sounding: its last sample fades, no click) */
        }
        if (lanes[l].snd[D_CHOKE])                      /* its choke group: the others in it, still ringing, cut */
            for (u = 0; u < NLANE; u++) if (u != l && lanes[u].snd[D_CHOKE] == lanes[l].snd[D_CHOKE] && VO[LV0 + u].astage) VO[LV0 + u].choke = 1u;
        if (vn_base + vn_in > 0u && vn_base + vn_in < BLK) {   /* from its own sample in this block: what sounds plays on till then */
            v->pd_on = 1u; v->pd_at = (uint8_t)(vn_base + vn_in);
            v->pd_note = (uint8_t)pitch; v->pd_gate = gate > 1 ? gate : 1;
            v->pd_vel = (float)(vel > 127u ? 127u : vel) * (1.0f / 127.0f);
            v->pd_acc = (uint8_t)(flags & N_ACCENT ? 1u : 0u);
            v->pd_lkn = (uint8_t)(rcs_ev_step < MAXSTEP ? lock_take(l, rcs_ev_step, v->pd_lkp, v->pd_lkv, 6u) : 0u);
            v->pd_lockc = (uint8_t)lockc; v->pd_lockd = (uint8_t)lockd;
            v->trk = (uint8_t)t;
            v->age = ++ages;
            played[t] = 1u;
            voice_count[t] = voice_count[t] + 1u;
            return;
        }
        v->pd_on = 0;                                   /* (one from the block's top: a waiting one gives way) */
        v->trk = (uint8_t)t; v->note = (uint8_t)pitch; v->gate_left = gate > 1 ? gate : 1;
        v->vel = (float)(vel > 127u ? 127u : vel) * (1.0f / 127.0f);
        v->accent = (uint8_t)(flags & N_ACCENT ? 1u : 0u); v->slide = 0;
        v->lkn = (uint8_t)(rcs_ev_step < MAXSTEP ? lock_take(l, rcs_ev_step, v->lkp, v->lkv, 6u) : 0u);
        v->lockc = (uint8_t)lockc; v->lockd = (uint8_t)lockd;
        v->age = ++ages;
        v->fresh = 1u;
        played[t] = 1u;
        voice_count[t] = voice_count[t] + 1u;
        return;
    }
#endif
#ifndef RECESS
    snd = TR(t)->snd;
    if (t >= NTRACK) flags |= N_POLY;                   /* (a synth lane's note: a voice of its own) */
    i = t < NTRACK ? main_of[t] : NPOOL;
#else
    snd = tracks[t].snd;
    i = main_of[t];
#endif
#ifndef RECESS
    if (snd[S_ENGINE] == E_DRUMS && snd[D_DRUM] == DR_KIT) {   /* a kit: each drum its own voice; the same drum again (a hat,
                                                         * the hats) in the last one's place, as a kit's: no more voices */
        uint32_t d = kit_cut(snd, pitch % 12u), j;
        flags |= N_POLY;
        for (j = 0; j < NPOOL; j++)
            if (VO[j].trk == t && (VO[j].astage || VO[j].fresh) && kit_cut(snd, VO[j].note % 12u) == d) { kv = j; steal(&VO[j]); break; }
    }
#else
    if (snd[S_ENGINE] == E_DRUMS && snd[D_DRUM] == DR_KIT) flags |= N_POLY;   /* a kit: each drum its own voice */
#endif
    if ((snd[S_ENGINE] == E_CHIP && snd[CP_ARP] % 7u)  /* CHIP flickering: one voice a track, as a Game Boy's channel; */
        || (snd[S_ENGINE] == E_SWARM && snd[W_VOICES] >= 3u && t < NTRACK)) {   /* SWARM's CHORD: a chord on one voice */
        if (i < NPOOL && VO[i].trk == t && VO[i].fresh && VO[i].cnn < 4u) { VO[i].cn[VO[i].cnn++] = (uint8_t)pitch; return; }
        flags &= ~N_POLY;                               /* (a chord's notes, as they start: into the one) */
    }
    if (!(flags & N_POLY) && i < NPOOL && VO[i].trk == t && (flags & N_SLIDE) && VO[i].gate_left > 0) {
        VO[i].note = (uint8_t)pitch; VO[i].slide = 1u; VO[i].gate_left = gate;   /* SLIDE: on, without starting again */
        VO[i].cn[0] = (uint8_t)pitch; VO[i].cnn = 1u;
        return;
    }
#ifndef RECESS
    if (t >= NTRACK) {                                  /* (a synth lane's note: at most LANE_POOL of the ten ring for the lanes,
                                                         * their oldest the one taken: the tracks keep theirs, the FM-1 its time) */
        uint32_t j, nl = 0, old = NPOOL, oa = 0xFFFFFFFFu;
        for (j = 0; j < NPOOL; j++)
            if (VO[j].trk >= NTRACK && (VO[j].astage || VO[j].fresh)) {
                nl++;
                if (VO[j].age < oa && VO[j].gate_left <= 0x40000000) { oa = VO[j].age; old = j; }   /* (a drone held, not taken) */
            }
        i = nl >= LANE_POOL[guard_lvl & 3u] && old < NPOOL ? old : take_voice();
    } else
#endif
#ifndef RECESS
    if (kv < NPOOL) i = kv; else
#endif
    if (flags & N_POLY || i >= NPOOL || VO[i].trk != t) i = take_voice();
    for (u = 0; u < NTRACK; u++) if (main_of[u] == i && u != t) main_of[u] = NPOOL;   /* (taken from another track) */
    if (!(flags & N_POLY) && t < NTRACK) main_of[t] = (uint8_t)i;
    v = &VO[i];
    if (v->trk != t || (v->eng != snd[S_ENGINE] && snd[S_ENGINE] < E_N)) steal(v);   /* (the same sound: it carries on) */
    if (!v->astage || v->trk != t) v->pitch = (float)pitch;   /* from silence (or another track): no glide */
    v->trk = (uint8_t)t; v->note = (uint8_t)pitch; v->gate_left = gate > 1 ? gate : 1;
    v->vel = (float)(vel > 127u ? 127u : vel) * (1.0f / 127.0f);
    v->accent = (uint8_t)(flags & N_ACCENT ? 1u : 0u); v->slide = (uint8_t)(flags & N_SLIDE ? 1u : 0u) & (v->astage ? 1u : 0u);
    v->lockc = (uint8_t)lockc; v->lockd = (uint8_t)lockd;
#ifndef RECESS
    v->lkn = (uint8_t)(t < NTRACK && sx_ev_step < MAXSTEP && stx[t].nlk ? lock_take(t, sx_ev_step, v->lkp, v->lkv, VLK) : 0u);   /* its step's
                                                         * (none on the track: no call) */
    if (t < NTRACK && sx_ev_step < MAXSTEP && (v->lkn || blk_n[t])) {   /* (the track's own knobs: held from here to its next note) */
        uint32_t k, m = 0;
        for (k = 0; k < v->lkn; k++) if (sx_bus(v->lkp[k])) { blk_p[t][m] = v->lkp[k]; blk_v[t][m] = v->lkv[k]; m++; }
        blk_n[t] = (uint8_t)m;
        blk_on = (uint8_t)(m ? blk_on | 1u << t : blk_on & ~(1u << t));
    }
#endif
    v->age = ++ages;
    v->fresh = 1u;
    v->cn[0] = (uint8_t)pitch; v->cnn = 1u;
#ifndef RECESS
    v->vel_to = held ? v->vel : 0.0f;
    if (held) hold_v[(t - NTRACK) % NLANE] = (uint8_t)i;
#endif
    played[t] = 1u;
    voice_count[t] = voice_count[t] + 1u;
}

void voice_all_off(void)
{
    uint32_t i;
    for (i = 0; i < NPOOL; i++) { VO[i].gate_left = 0; VO[i].fresh = 0; }
    for (i = LV0; i < NVO; i++) {
        VO[i].gate_left = 0; VO[i].fresh = 0;
#ifdef RECESS
        VO[i].pd_on = 0;
#endif
    }
    for (i = 0; i < NTRACK; i++) main_of[i] = NPOOL;
#ifndef RECESS
    for (i = 0; i < NTRACK; i++) blk_n[i] = 0;          /* (the steps' locks on the tracks' own knobs: let go) */
    blk_on = 0;
#endif
}

void voice_lane_off(uint32_t lane) { if (lane < NLANE) lane_off_req[lane] = (uint8_t)(lane_off_req[lane] + 1u); }
static int voice_is(const voice_t *v, uint32_t t)      /* (LOUDNESS, FOLLOW) a voice track t (RECESS: lane t) gave a note */
{
#ifdef RECESS
    return v->trk == NTRACK + t;
#else
    return v->trk == t || (t == kit_track() && v->trk >= NTRACK && v->trk < NSEQ);
#endif
}
float voice_level(uint32_t t)
{
    uint32_t i;
    float s = 0.0f;
    for (i = 0; i < NVO; i++) if (VO[i].astage && voice_is(&VO[i], t)) s += VO[i].aenv * VO[i].vel;
    return s > 1.0f ? 1.0f : s;
}
uint32_t voice_gate(uint32_t t)
{
    uint32_t i;
    for (i = 0; i < NVO; i++) if (VO[i].astage && VO[i].gate_left > 0 && voice_is(&VO[i], t)) return 1u;
    return 0;
}
#ifdef OSS_TEST
uint32_t voice_n_sounding(uint32_t *per_eng)            /* (the tests) voices sounding now; per engine */
{
    uint32_t i, n = 0;
    for (i = 0; i < NVO; i++) if (i != KEYV && (VO[i].astage || VO[i].fresh)) { n++; if (per_eng) per_eng[VO[i].eng % E_N]++; }
    return n;
}
float voice_lane_pitch(uint32_t l) { return tape_p[NTRACK + l % NLANE]; }   /* (the tests) a lane's DRIFT, as pitch (semitones) */
uint32_t voice_held_of(uint32_t t, uint32_t *note, uint32_t *lane_v)   /* (the tests) voices given t's notes and still held */
{
    uint32_t i, n = 0;
    *lane_v = 0;
    for (i = 0; i < NVO; i++) if (i != KEYV && VO[i].trk == t && VO[i].gate_left > 0) { n++; *note = VO[i].note; if (VO[i].gate_left > 0x40000000) *lane_v = 1u; }
    return n;
}
#endif
#ifndef RECESS
static void lane_keys(void)                             /* (render) the keys' lane hits; a synth lane's: held till let go */
{
    static int8_t dr_was[NLANE];
    uint32_t i, j;
    for (i = 0; i < NLANE; i++)                         /* DRIFT: the lane's pitch with its speed, as tape (12 log2 of it) */
        if (drift_live(i) != dr_was[i]) {
            float x = drift_speed(i) - 1.0f;
            dr_was[i] = (int8_t)drift_live(i);
            tape_p[NTRACK + i] = 17.312340f * x * (1.0f - x * (0.5f - x * (0.33333334f - x * 0.25f)));   /* (ln(1 + x), to 0.1 %) */
        }
    for (i = 0; i < NLANE; i++) {
        if (lane_req[i] != lane_seen[i]) { lane_seen[i] = lane_req[i]; voice_note(NTRACK + i, lane_req_note[i], lane_req_vel[i], LANE_SYNTH(i) ? 44100 * 60 : 64, 0, 0, 0); }
        if (lane_off_req[i] != lane_off_seen[i]) {      /* (its key let go: the notes it holds) */
            lane_off_seen[i] = lane_off_req[i];
            for (j = 0; j < NPOOL; j++) if (VO[j].trk == NTRACK + i && VO[j].gate_left > 44100 * 20) VO[j].gate_left = 0;
        }
    }
    for (j = 0, lane_sw = 0; j < NPOOL; j++)             /* (the swarms' budget: a lane's notes count too) */
        if (VO[j].trk >= NTRACK && (VO[j].astage || VO[j].fresh) && lanes[(VO[j].trk - NTRACK) % NLANE].snd[S_ENGINE] == E_SWARM) lane_sw = 1u;
}
#endif
void voice_lane_hit(uint32_t lane, uint32_t note, uint32_t vel)
{
    if (lane >= NLANE) return;
    lane_req_vel[lane] = (uint8_t)(vel < 1u ? 1u : vel > 127u ? 127u : vel);
    lane_req_note[lane] = (uint8_t)(note > 127u ? 48u : note);
    lane_req[lane] = (uint8_t)(lane_req[lane] + 1u);
    played[NTRACK + lane] = 1u;
}

void voice_key(uint32_t t, uint32_t key, uint32_t vel)  /* main loop: a key down (vel > 0) or up, with track t's sound */
{
    voice_t *v = &VO[KEYV];
    uint32_t i, j;
    if (key > 127u)
        return;
    if (t % NTRACK != key_trk) {                        /* another track chosen: its sound, from the next key */
        v->k_gate = 0u;
        n_held = 0;
        key_trk = (uint8_t)(t % NTRACK);
    }
    for (i = 0; i < n_held; i++)                        /* the key out of the list, wherever it is */
        if (held[i] == key) {
            for (j = i; j + 1u < n_held; j++)
                held[j] = held[j + 1u];
            n_held--;
            break;
        }
    if (vel) {
        if (n_held == NHELD) {                          /* full: the oldest goes */
            for (j = 0; j + 1u < n_held; j++)
                held[j] = held[j + 1u];
            n_held--;
        }
        held[n_held++] = (uint8_t)key;
        v->k_note = (uint8_t)key;
        played[key_trk] = 1u;
        if (n_held == 1u || tracks[key_trk].snd[S_ENGINE] == E_DRUMS)
            v->k_trig = v->k_trig + 1u;                 /* no key was held (or a drum): it starts again */
        v->k_gate = 1u;
    } else if (n_held) {
        v->k_note = held[n_held - 1u];                  /* back to the last key still held, legato */
    } else {
        v->k_gate = 0u;
    }
}

void voice_hush(void) { hush_req = hush_req + 1u; voice_keys_off(); }

void voice_keys_off(void)
{
    n_held = 0;
    VO[KEYV].k_gate = 0u;
}

float env_time(uint32_t v) { return OSS_ENVT[v & 127u]; }
uint32_t env_old(uint32_t v)                            /* before: 1 ms * 8000 ^ (v / 127); the same up to 100 */
{
    float t = OSS_ENVT[100];
    uint32_t j;
    if (v <= 100u) return v;
    for (j = 100u; j < v; j++) t *= 1.073337f;          /* (8000 ^ (1 / 127)) */
    for (j = 100u; j < 127u && OSS_ENVT[j + 1u] - t < t - OSS_ENVT[j]; j++) {}
    return j;
}

void voice_init(void)
{
    uint32_t i, k;
    guard_ms = 0.0f; guard_g = 1.0f;                    /* (the guard: at rest) */
    for (i = 0; i < NVO; i++) {
        voice_t *v = &VO[i];
        v->k_note = v->note = 60u; v->pitch = 60.0f;
        v->noise = 0x12345678u + i * 0x9E3779B9u;
        for (k = 0; k < 8u; k++) v->ph[k] = (float)((v->noise >> (k * 3u)) & 255u) * (1.0f / 256.0f);   /* (a swarm: not in phase) */
        v->uni[0] = v->uni[1] = v->uni[2] = 1.0f; v->uni_n = 7u;
        if (i >= LV0) v->trk = (uint8_t)(NTRACK + i - LV0);
    }
    for (i = 0; i < NTRACK; i++) main_of[i] = NPOOL;
    for (i = 0; i < NSEQ; i++) now_note[i] = 60u;
    fx_init();
}
