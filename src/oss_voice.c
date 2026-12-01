/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's voices: a pool of 10 for the tracks' notes and one for the keys. A voice plays with the sound of the
 * track whose note it is, in that sound's engine (oss_sound.c names the knobs):
 *   ANALOG   two oscillators (saw, square, triangle, sine; SHAPE a square's width or a fold), OSC 2 tuned against
 *            OSC 1 and hard-synced to it if asked, a sub square, noise; a filter (low 12 or 24 dB, high, band) with
 *            its own drive and envelope; the amp's envelope; LFO 1 to the pitch and cutoff, LFO 2 to the loudness,
 *            the shapes and the mix
 *   FM       four sine operators in one of 8 algorithms, OP 4 with feedback; each its ratio, level and decay
 *            (modulators blooming in with BLOOM); brightness from BRIGHT, the velocity (TOUCH) and the LFO (SWEEP)
 *   DRUMS    kick and tom (a sine falling in pitch, a click), snare (a body and filtered noise), hat (six squares
 *            and noise, high-passed; open, it rings, and a closed one in the same kit cuts it), clap (bursts of
 *            filtered noise, then its tail), rim (two short sines, a click), cowbell (two squares, band-passed),
 *            cymbal (higher squares and noise, ringing), FM blip (a sine moving another, falling fast), metal (sines
 *            at odd ratios, moving each other); KIT: the note picks the drum
 *   lanes    the drum machine's 8 lanes, each a voice of its own (a lane's hit cuts its last), outside the pool
 *   a note   its velocity (VELOCITY: how much), ACCENT (louder, the filter's envelope deeper), SLIDE (glides to
 *            it on the voice still sounding), a step's own cutoff and decay
 *   the pool a track's notes are mono (each cuts the one before); a chord's or an echo's, and a KIT's, take voices
 *            of their own: a free one, else the one let go longest ago, else the oldest
 *   a track  its voices summed, then its own DRIVE, CRUSH, LO-FI and PAN, into the stereo mix and the sends
 *   two cores when fm1-dock offers its second core, it plays half the voices while this one plays the rest */
#include "oss_eng.h"
#include "oss_tables.h"

/* what plays now, for the screen */
volatile uint8_t now_note[NSEQ], now_gate[NSEQ], played[NSEQ];
volatile uint32_t voice_count[NSEQ];
volatile uint8_t last_vel[NSEQ], last_gate[NSEQ];

#define NHELD 8u
static uint8_t held[NHELD], n_held;                     /* the keys held, oldest first (main loop) */

#define NPOOL 10u
#define KEYV NPOOL                                       /* the keys' voice */
#define LV0 (NPOOL + 1u)                                 /* the lanes' voices: LV0 + lane */
#define NVO (LV0 + NLANE)
#define SPLIT 5u                                         /* voices 0..4 on the second core, when there is one */
#define LSPLIT 4u                                        /* (and lanes 0..3) */
typedef struct {
    /* the keys (KEYV only): main loop writes (the pitch before the strike), render reads */
    volatile uint8_t k_note, k_gate;
    volatile uint32_t k_trig;
    uint32_t k_seen;
    /* a note (render only) */
    uint8_t note, trk, accent, slide, lockc, lockd, fresh;
    uint8_t astage, fstage, op_up;                      /* envelopes' stages: 0 idle, 1 attack, 2 decay, 3 release */
    int32_t gate_left;                                  /* samples until it lets go; 0 let go */
    uint32_t age;                                       /* when it began (to steal the oldest) */
    float vel;                                          /* its velocity, 0..1 */
    float pitch;                                        /* the gliding pitch, in semitones */
    float ph[6], sub;                                   /* oscillators', operators' or a hat's phases, 0..1 */
    float aenv, fenv;                                   /* the amp's and the filter's envelopes */
    float lfo1, lfo2, lfo_r;                            /* LFO phases; LFO 1's random value */
    float s1a, s1b, s2a, s2b;                           /* filter states */
    float op[4], fb1, fb2;                              /* FM: the operators' envelopes, OP 4's last two outputs */
    float penv, nenv, clock;                            /* DRUMS: the pitch's and the noise's envelopes, time since */
    uint8_t choke;                                      /* an open hat a closed one cut: going, fast */
    uint32_t noise;
    float dc_x, dc_y;                                   /* the DC blocker's last input and output */
} voice_t;
static voice_t VO[NVO];
static volatile uint8_t lane_req[NLANE], lane_req_vel[NLANE], lane_req_note[NLANE];   /* the keys' lane hits (main loop counts) */
static uint8_t lane_seen[NLANE];
static uint8_t main_of[NTRACK];                         /* the voice playing each track's mono notes (NPOOL: none) */
static uint32_t ages;
static volatile uint8_t key_trk;

/* a block: each core sums its voices per track; then each track's own, into the stereo mix and the sends */
static float bus0[NSEQ][BLK], bus1[NSEQ][BLK];         /* (8-15: the lanes) */
static uint8_t Q[NSEQ][NS];                              /* each track's (and lane's) sound, as played this block */
static uint8_t q_ok[NSEQ];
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

static float softclip(float x)                         /* tanh-like, smooth up to |x| = 3 */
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

static float sine(float ph)                             /* ph in cycles: between the table's steps, a straight line */
{                                                       /* (truncated, its error was a noise floor; FM multiplied it) */
    float x = ph * 2048.0f, f;
    int32_t i = (int32_t)x;
    if (x < (float)i) i--;                              /* (floor, below 0 too) */
    f = x - (float)i;
    {
        float a = OSS_SIN[(uint32_t)i & 2047u], b = OSS_SIN[(uint32_t)(i + 1) & 2047u];
        return a + (b - a) * f;
    }
}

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

/* ---- ANALOG ---- */
static void run_analog(voice_t *v, uint32_t n, const uint8_t *q, uint32_t gate, float target, float *bus)
{
    uint32_t i, w1 = q[A_WAVE1] & 3u, w2 = q[A_WAVE2] & 3u, type = q[A_FTYPE] & 3u, sync = q[A_SYNC] & 1u;
    float l1, l2, p, inc1, inc2, sub_dt, sh1, sh2, mix, cut, g, k, fdrive, level, trem;
    float m_sub = (float)q[A_SUB] * (1.0f / 127.0f), m_noise = (float)q[A_NOISE] * (1.0f / 127.0f);
    float fa = OSS_ENV[q[A_FA]], fd = OSS_ENV[q[A_FD]], fs = (float)q[A_FS] * (1.0f / 127.0f), fr = OSS_ENV[q[A_FR]];
    float aa = OSS_ENV[q[A_AA]], ad = OSS_ENV[q[A_AD]], as = (float)q[A_AS] * (1.0f / 127.0f), ar = OSS_ENV[q[A_AR]];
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
        p = v->pitch + semis(q[S_TUNE]) + cents(q[S_FINE]) + l1 * d * d * 12.0f;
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
    /* the cutoff in semitones (0 = 8 Hz): the knob, its envelope (as it stood at the block's start), the key, LFO 1 */
    cut = (float)q[A_CUTOFF] * (135.0f / 127.0f)
        + v->fenv * ((float)((int32_t)q[A_FENV] - 64) + (v->accent ? 20.0f : 0.0f)) * (84.0f / 64.0f)
        + (v->pitch - 60.0f) * (float)q[A_KEY] * (1.0f / 127.0f)
        + l1 * (float)q[A_L1CUT] * (48.0f / 127.0f);
    g = lerp_tab(OSS_G, 143u, cut);
    k = 2.0f - (float)q[A_RES] * (1.94f / 127.0f);
    fdrive = 1.0f + (float)q[A_FDRIVE] * (4.0f / 127.0f);
    level = level_of(v, q) * 0.45f;
    trem = 1.0f - (float)q[A_L2AMP] * (1.0f / 127.0f) * (0.5f + 0.5f * l2);
    for (i = 0; i < n; i++) {
        float t1 = v->ph[0], t2 = v->ph[1], o1, o2, sb, x, bp, y;
        o1 = wave(w1, t1, inc1, sh1);
        o2 = wave(w2, t2, inc2, sh2);
        {
            float u = v->sub, u2 = u - 0.5f;
            if (u2 < 0.0f) u2 += 1.0f;
            sb = (u < 0.5f ? 1.0f : -1.0f) + polyblep(u, sub_dt) - polyblep(u2, sub_dt);
        }
        v->ph[0] = t1 + inc1;
        v->ph[1] = t2 + inc2;
        if (v->ph[0] >= 1.0f) {
            v->ph[0] -= 1.0f;
            if (sync) v->ph[1] = v->ph[0] * inc2 / inc1;   /* OSC 2 starts again with OSC 1 */
        }
        if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        v->sub += sub_dt;
        if (v->sub >= 1.0f) v->sub -= 1.0f;
        x = (o1 * (1.0f - mix) + o2 * mix + sb * m_sub + rnd_f(v) * m_noise) * 0.6f;
        if (fdrive > 1.01f) x = softclip(x * fdrive);
        switch (type) {
        case 0: y = svf(x, g, k, &v->s1a, &v->s1b, &bp); break;
        case 2: { float lp = svf(x, g, k, &v->s1a, &v->s1b, &bp); y = x - k * bp - lp; break; }
        case 3: svf(x, g, k, &v->s1a, &v->s1b, &bp); y = bp * k; break;
        default: y = svf(svf(x, g, 1.41421356f, &v->s1a, &v->s1b, &bp), g, k, &v->s2a, &v->s2b, &bp); break;
        }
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
    }
    if (!(v->s1a < 50.0f && v->s1a > -50.0f) || !(v->s2a < 50.0f && v->s2a > -50.0f) ||   /* never run away */
        !(v->s1b < 50.0f && v->s1b > -50.0f) || !(v->s2b < 50.0f && v->s2b > -50.0f))
        v->s1a = v->s1b = v->s2a = v->s2b = 0.0f;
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
        p = v->pitch + semis(q[S_TUNE]) + cents(q[S_FINE]) + l * d * d * 2.0f;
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

/* ---- DRUMS: a KIT's note, its drum and how much higher (semitones); an open hat rings longer ---- */
static const uint8_t KIT_DRUM[12] = {DR_KICK, DR_KICK, DR_SNARE, DR_CLAP, DR_SNARE, DR_TOM, DR_HAT, DR_TOM, DR_HAT, DR_TOM,
                                     DR_HAT, DR_CLAP};
static const int8_t KIT_UP[12] = {0, 5, 0, 0, 4, -5, 0, 0, 2, 5, 0, 3};
static const float HAT_HZ[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};

static int tuned_by_note(uint32_t drum)                /* on a track: the note tunes these (the hats and claps: as set) */
{
    return drum != DR_HAT && drum != DR_OHAT && drum != DR_CLAP && drum != DR_CYMBAL;
}
static void run_drums(voice_t *v, uint32_t n, const uint8_t *q, float *bus)
{
    uint32_t i, k, drum = q[D_DRUM] < DR_N ? q[D_DRUM] : DR_KICK, dk = q[D_DECAY];
    float up = semis(q[S_TUNE]) + semis(q[D_TUNE]), tone = (float)q[D_TONE] * (1.0f / 127.0f);
    float snap = (float)q[D_SNAP] * (1.0f / 127.0f), punch = (float)q[D_PUNCH] * (1.0f / 127.0f);
    float level, base, cd, cn, cp, g, kq;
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
        v->s1a = v->s1b = v->s2a = v->s2b = 0.0f;
        v->fb1 = v->fb2 = 0.0f;
    }
    if (!v->astage) return;
    level = level_of(v, q) * 0.8f;
    cd = OSS_DECAY[dk];
    cn = OSS_DECAY[drum == DR_SNARE ? dk : dk / 2u];
    cp = OSS_DECAY[8];                                  /* the pitch's fall: ~10 ms */
    switch (drum) {
    case DR_KICK: base = 31.0f; break;                  /* 49 Hz */
    case DR_TOM: base = 43.0f; break;                   /* 98 Hz */
    case DR_RIM: base = 89.0f; break;                   /* 1.4 kHz (and a third of it) */
    case DR_COWBELL: base = 73.0f; break;               /* 554 Hz, and 1.48 x */
    case DR_BLIP: base = 72.0f; break;                  /* 523 Hz */
    case DR_METAL: base = 66.0f; break;                 /* 370 Hz */
    default: base = 54.0f; break;                       /* 185 Hz */
    }
    if (drum == DR_RIM) cd = OSS_DECAY[dk / 4u];         /* (short: a knock) */
    {
        float inc = inc_of(base + up);
        float bp, f, y, nz;
        g = lerp_tab(OSS_G, 143u, drum == DR_HAT || drum == DR_OHAT ? 112.0f + tone * 20.0f : drum == DR_CYMBAL ? 104.0f + tone * 24.0f
                                  : drum == DR_CLAP ? 88.0f + tone * 14.0f : drum == DR_COWBELL ? 90.0f + tone * 20.0f
                                  : 100.0f + tone * 30.0f);
        kq = drum == DR_CLAP ? 0.7f : drum == DR_COWBELL ? 0.9f : 1.2f;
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
                lp = svf(m, g, kq, &v->s1a, &v->s1b, &bp);
                y = (m - lp) * v->aenv * (drum == DR_CYMBAL ? 2.0f : 2.4f);
                break;
            }
            case DR_CLAP: {                             /* three bursts 10 ms apart, then the tail */
                float e;
                svf(nz, g, kq, &v->s1a, &v->s1b, &bp);
                if (v->clock < 1323.0f) e = 1.0f - (float)((uint32_t)v->clock % 441u) * (1.0f / 441.0f);
                else e = v->aenv;
                y = bp * e * 1.6f;
                v->clock += 1.0f;
                if (v->clock < 1323.0f) v->aenv = 0.8f;
                break;
            }
            case DR_SNARE: {                            /* a body and the noise */
                svf(nz, g, kq, &v->s1a, &v->s1b, &bp);
                f = inc * (1.0f + 0.3f * punch * v->penv);
                v->ph[0] += f;
                if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                y = sine(v->ph[0]) * v->aenv * (1.0f - snap * 0.5f) * 0.8f + bp * v->nenv * snap * 1.6f;
                break;
            }
            case DR_RIM: {                              /* two short sines (a third apart, the low one quieter), a click */
                v->ph[0] += inc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                v->ph[1] += inc * 0.34f; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
                svf(nz, g, 1.0f, &v->s1a, &v->s1b, &bp);
                y = (sine(v->ph[0]) * (0.7f + tone * 0.3f) + sine(v->ph[1]) * 0.45f) * v->aenv + bp * v->penv * v->penv * snap * 1.2f;
                break;
            }
            case DR_COWBELL: {                          /* two squares, band-passed; quick then slower */
                float m;
                v->ph[0] += inc; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                v->ph[1] += inc * 1.48f; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
                m = (v->ph[0] < 0.5f ? 0.5f : -0.5f) + (v->ph[1] < 0.5f ? 0.5f : -0.5f);
                svf(m, g, kq, &v->s1a, &v->s1b, &bp);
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
                svf(nz, g, 1.2f, &v->s2a, &v->s2b, &bp);
                y = (sine(v->ph[0] + m2 * (1.0f + punch * 2.0f * v->penv)) * v->aenv + bp * snap * v->nenv * 0.8f) * 0.6f;
                break;
            }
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
            bus[i] += y * level;
        }
    }
    if (v->aenv < 0.0005f && (drum != DR_SNARE || v->nenv < 0.0005f) && (drum != DR_CLAP || v->clock >= 1323.0f)) v->astage = 0;
    if (!(v->s1a < 50.0f && v->s1a > -50.0f) || !(v->s1b < 50.0f && v->s1b > -50.0f)) v->s1a = v->s1b = 0.0f;
    if (!(v->s2a < 50.0f && v->s2a > -50.0f) || !(v->s2b < 50.0f && v->s2b > -50.0f)) v->s2a = v->s2b = 0.0f;
    if (!(v->fb1 < 2.0f && v->fb1 > -2.0f)) v->fb1 = 0.0f;
}

static void voice_run(uint32_t vi, uint32_t n, float (*bus)[BLK])
{
    voice_t *v = &VO[vi];
    uint8_t q[NS];
    uint32_t gate, i, engine;
    float target;
    const uint8_t *src = Q[v->trk % NSEQ];
    begin(v, &gate, &target);
    if (vi != KEYV && v->gate_left > 0) v->gate_left -= (int32_t)n;
    if (!v->astage && !gate && !v->fresh) { v->pitch = target; return; }   /* silent: costs nothing */
    for (i = 0; i < NS; i++) q[i] = src[i];
    engine = q[S_ENGINE] < E_N ? q[S_ENGINE] : E_ANALOG;
    if (vi != KEYV && (v->lockc || v->lockd)) {          /* a step's locks, for this note */
        uint8_t c = (uint8_t)(v->lockc - 1u > 127u ? 127u : v->lockc - 1u), d = (uint8_t)(v->lockd - 1u > 127u ? 127u : v->lockd - 1u);
        if (v->lockc) q[engine == E_FM ? F_BRIGHT : engine == E_DRUMS ? D_TONE : A_CUTOFF] = c;
        if (v->lockd) {
            if (engine == E_FM) q[F_AD] = d;
            else if (engine == E_DRUMS) q[D_DECAY] = d;
            else q[A_AD] = q[A_FD] = d;
        }
    }
    if (vi >= LV0) engine = E_DRUMS;                    /* (a lane: always a drum) */
    if (engine == E_FM) run_fm(v, n, q, gate, target, bus[v->trk % NSEQ]);
    else if (engine == E_DRUMS) run_drums(v, n, q, bus[v->trk % NSEQ]);
    else run_analog(v, n, q, gate, target, bus[v->trk % NSEQ]);
}

static float fxi_d[BLK], fxi_r[BLK], fxi_c[BLK], fxo_l[BLK], fxo_r[BLK];   /* the effects: the last block's sends, out */
static uint32_t fx_n;
static void job(uint32_t arg)                           /* (the second core) voices 0..SPLIT-1, and the effects */
{
    uint32_t i, t;
    (void)arg;
    for (t = 0; t < NSEQ; t++) if (q_ok[t]) for (i = 0; i < BLK; i++) bus1[t][i] = 0.0f;   /* (only the ones sounding: */
    for (i = 0; i < SPLIT; i++) voice_run(i, job_n, bus1);                                   /*  no other is written or read) */
    for (i = 0; i < LSPLIT; i++) voice_run(LV0 + i, job_n, bus1);
    for (i = 0; i < BLK; i++) fxo_l[i] = fxo_r[i] = 0.0f;
    if (fx_n) fx_block(fxo_l, fxo_r, fxi_d, fxi_r, fxi_c, fx_n);   /* (a block behind: 0.36 ms) */
}

void voice_block(int32_t *out, uint32_t n)
{
    uint32_t i, t, on1 = 0;
    if (n > BLK) n = BLK;
    VO[KEYV].trk = key_trk;
    for (i = 0; i < NLANE; i++)                         /* the keys' lane hits */
        if (lane_req[i] != lane_seen[i]) { lane_seen[i] = lane_req[i]; voice_note(NTRACK + i, lane_req_note[i], lane_req_vel[i], 64, 0, 0, 0); }
    for (t = 0; t < NSEQ; t++) q_ok[t] = 0;
    for (i = 0; i < NVO; i++) {                         /* the sounds of the tracks (and lanes) that sound */
        voice_t *v = &VO[i];
        t = v->trk % NSEQ;
        if ((v->astage || v->fresh || v->gate_left > 0 || (i == KEYV && (v->k_gate || v->k_trig != v->k_seen))) && !q_ok[t]) {
            uint32_t k;
            for (k = 0; k < NS; k++) Q[t][k] = (uint8_t)voice_live(t, k);
            q_ok[t] = 1u;
        }
    }
    job_n = n;
    fx_setup();                                         /* (the tempo, the knobs: read here, on this core) */
    if (HB_HOST_HAS(H, c1_wait) && H->c1_run && H->c1_wait && H->c1_run(job, 0)) on1 = 1u;
    else job(0);
    for (t = 0; t < NSEQ; t++) if (q_ok[t]) for (i = 0; i < BLK; i++) bus0[t][i] = 0.0f;
    for (i = SPLIT; i <= NPOOL; i++) voice_run(i, n, bus0);
    for (i = LSPLIT; i < NLANE; i++) voice_run(LV0 + i, n, bus0);
    if (on1 && H->c1_wait() != 0) job(0);               /* (core 1 did not finish: done here, from the start) */
    for (i = 0; i < n; i++) mixl[i] = mixr[i] = snd_d[i] = snd_r[i] = snd_c[i] = 0.0f;
    for (t = 0; t < NSEQ; t++) {                        /* each track (and lane): its own drive, crush, lo-fi; pan; sends */
        const uint8_t *q;
        float gl, gr, dr, sd, sr, sc, qn = 0.0f;
        uint32_t hold;
        if (!q_ok[t]) { ins_cnt[t] = 0; continue; }
        q = Q[t];
        dr = 1.0f + (float)q[S_DRIVE] * (6.0f / 127.0f);
        if (q[S_CRUSH]) qn = (float)(1u << (15u - (uint32_t)q[S_CRUSH] * 13u / 127u));   /* 16 bits .. 3 */
        hold = 1u + (uint32_t)q[S_LOFI] / 4u;
        gl = q[S_PAN] <= 64u ? 1.0f : (float)(127u - q[S_PAN]) * (1.0f / 63.0f);
        gr = q[S_PAN] >= 64u ? 1.0f : (float)q[S_PAN] * (1.0f / 64.0f);
        sd = (float)q[S_DELAY] * (1.0f / 127.0f); sr = (float)q[S_REVERB] * (1.0f / 127.0f); sc = (float)q[S_CHORUS] * (1.0f / 127.0f);
        for (i = 0; i < n; i++) {
            float x = bus0[t][i] + bus1[t][i];
            if (q[S_DRIVE]) x = softclip(x * dr) * (1.0f / (0.7f + 0.3f * dr)) * 1.4f;
            if (qn > 0.0f) x = (float)(int32_t)(x * qn + (x < 0.0f ? -0.5f : 0.5f)) / qn;
            if (hold > 1u) {                            /* LO-FI: a sample held for several */
                if (ins_cnt[t] == 0u) { ins_hold[t] = x; ins_cnt[t] = hold; }
                ins_cnt[t]--;
                x = ins_hold[t];
            }
            mixl[i] += x * gl;
            mixr[i] += x * gr;
            snd_d[i] += x * sd; snd_r[i] += x * sr; snd_c[i] += x * sc;
        }
    }
    for (i = 0; i < n && i < fx_n; i++) { mixl[i] += fxo_l[i]; mixr[i] += fxo_r[i]; }   /* the shared effects (oss_fx.c) */
    for (i = 0; i < n; i++) { fxi_d[i] = snd_d[i]; fxi_r[i] = snd_r[i]; fxi_c[i] = snd_c[i]; }
    fx_n = n;
    for (i = 0; i < n; i++) {                           /* the mix: one voice as it was, more bend together */
        float a = softclip(mixl[i]) * 32767.0f, b = softclip(mixr[i]) * 32767.0f;   /* (Q15, rounded: truncating */
        out[2u * i] += (int32_t)(a + (a < 0.0f ? -0.5f : 0.5f));                        /*  roughened quiet tails) */
        out[2u * i + 1u] += (int32_t)(b + (b < 0.0f ? -0.5f : 0.5f));
    }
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

static uint32_t take_voice(void)                         /* a free voice; else the one let go longest ago; else the oldest */
{
    uint32_t i, best = NPOOL, oldest = 0, bage = 0xFFFFFFFFu, oage = 0xFFFFFFFFu;
    for (i = 0; i < NPOOL; i++) {
        const voice_t *v = &VO[i];
        if (!v->astage && v->gate_left <= 0 && !v->fresh) return i;
        if (v->gate_left <= 0 && v->age < bage) { bage = v->age; best = i; }
        if (v->age < oage) { oage = v->age; oldest = i; }
    }
    return best < NPOOL ? best : oldest;
}

void voice_note(uint32_t t, uint32_t pitch, uint32_t vel, int32_t gate, uint32_t flags, uint32_t lockc, uint32_t lockd)
{
    voice_t *v;
    uint32_t i, u;
    const uint8_t *snd;
    t %= NSEQ;
    if (pitch > 127u) return;
    if (t >= NTRACK) {                                  /* a drum lane: its own voice, from the top */
        uint32_t l = t - NTRACK, drum = lanes[l].snd[D_DRUM];
        v = &VO[LV0 + l];
        if (drum == DR_HAT)                             /* a closed hat cuts the kit's open ones */
            for (u = 0; u < NLANE; u++) if (lanes[u].snd[D_DRUM] == DR_OHAT && VO[LV0 + u].astage) VO[LV0 + u].choke = 1u;
        v->trk = (uint8_t)t; v->note = (uint8_t)pitch; v->gate_left = gate > 1 ? gate : 1;
        v->vel = (float)(vel > 127u ? 127u : vel) * (1.0f / 127.0f);
        v->accent = (uint8_t)(flags & N_ACCENT ? 1u : 0u); v->slide = 0;
        v->lockc = (uint8_t)lockc; v->lockd = (uint8_t)lockd;
        v->age = ++ages;
        v->fresh = 1u;
        played[t] = 1u;
        voice_count[t] = voice_count[t] + 1u;
        return;
    }
    snd = tracks[t].snd;
    if (snd[S_ENGINE] == E_DRUMS && snd[D_DRUM] == DR_KIT) flags |= N_POLY;   /* a kit: each drum its own voice */
    i = main_of[t];
    if (!(flags & N_POLY) && i < NPOOL && VO[i].trk == t && (flags & N_SLIDE) && VO[i].gate_left > 0) {
        VO[i].note = (uint8_t)pitch; VO[i].slide = 1u; VO[i].gate_left = gate;   /* SLIDE: on, without starting again */
        return;
    }
    if (flags & N_POLY || i >= NPOOL || VO[i].trk != t) i = take_voice();
    for (u = 0; u < NTRACK; u++) if (main_of[u] == i && u != t) main_of[u] = NPOOL;   /* (taken from another track) */
    if (!(flags & N_POLY)) main_of[t] = (uint8_t)i;
    v = &VO[i];
    if (!v->astage || v->trk != t) v->pitch = (float)pitch;   /* from silence (or another track): no glide */
    v->trk = (uint8_t)t; v->note = (uint8_t)pitch; v->gate_left = gate > 1 ? gate : 1;
    v->vel = (float)(vel > 127u ? 127u : vel) * (1.0f / 127.0f);
    v->accent = (uint8_t)(flags & N_ACCENT ? 1u : 0u); v->slide = (uint8_t)(flags & N_SLIDE ? 1u : 0u) & (v->astage ? 1u : 0u);
    v->lockc = (uint8_t)lockc; v->lockd = (uint8_t)lockd;
    v->age = ++ages;
    v->fresh = 1u;
    played[t] = 1u;
    voice_count[t] = voice_count[t] + 1u;
}

void voice_all_off(void)
{
    uint32_t i;
    for (i = 0; i < NPOOL; i++) { VO[i].gate_left = 0; VO[i].fresh = 0; }
    for (i = LV0; i < NVO; i++) { VO[i].gate_left = 0; VO[i].fresh = 0; }
    for (i = 0; i < NTRACK; i++) main_of[i] = NPOOL;
}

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

void voice_keys_off(void)
{
    n_held = 0;
    VO[KEYV].k_gate = 0u;
}

void voice_init(void)
{
    uint32_t i;
    for (i = 0; i < NVO; i++) {
        voice_t *v = &VO[i];
        v->k_note = v->note = 60u; v->pitch = 60.0f;
        v->noise = 0x12345678u + i * 0x9E3779B9u;
        if (i >= LV0) v->trk = (uint8_t)(NTRACK + i - LV0);
    }
    for (i = 0; i < NTRACK; i++) main_of[i] = NPOOL;
    for (i = 0; i < NSEQ; i++) now_note[i] = 60u;
    fx_init();
}
