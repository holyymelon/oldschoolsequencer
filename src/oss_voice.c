/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's voices: one monophonic subtractive synth per track (8), each with its track's own sound.
 *   oscillators   saw, pulse with an LFO on its width, a sub square (1 or 2 octaves down), noise, into a mixer
 *   filter        24 dB low-pass (two state-variable stages, the second resonant), envelope, keyboard and LFO amount
 *   envelope      one ADSR for filter and amp; the amp can follow the gate instead (AMP GATE)
 *   LFO           triangle, to the pulse's width and the cutoff
 *   playing       each voice mono, two players: its track (audio interrupt) and the keys, when its track is the one
 *                 chosen (main loop); the last to strike plays; from the keys, a new note while one is held glides
 *   the mix       the voices summed, then a soft clip: one alone sounds as it did, several bend gently together */
#include "oss.h"
#include "oss_tables.h"

const uint8_t DEF[NP] = {
    110, 0, 60, 0,
    64, 0, 0, 100,
    50, 40, 70, 64,
    0, 50, 40, 20,
    60, 0, 0, 0,
};
const char *const PAGE_NAME[NPAGE] = {"OSC", "PULSE", "FILTER", "ENV", "MOD"};
const char *const PARAM_NAME[NP] = {
    "SAW", "PULSE", "SUB", "NOISE",
    "WIDTH", "LFO WIDTH", "SUB DOWN", "LEVEL",
    "CUTOFF", "RESONANCE", "ENVELOPE", "KEYBOARD",
    "ATTACK", "DECAY", "SUSTAIN", "RELEASE",
    "LFO RATE", "LFO SWEEP", "GLIDE", "AMP",
};

/* what plays now, for the screen */
volatile uint8_t now_note[NTRACK], now_gate[NTRACK], played[NTRACK];

#define NHELD 8u
static uint8_t held[NHELD], n_held, key_voice;          /* the keys held, oldest first, and their voice (main loop) */

typedef struct {
    /* the keys: main loop writes (the pitch before the strike), render reads */
    volatile uint8_t k_note, k_gate;
    volatile uint32_t k_trig;
    /* its track: written in the audio interrupt, as render is */
    volatile uint8_t s_note, s_gate;
    volatile uint32_t s_trig;
    float ph, sub;                                      /* phases, 0..1 */
    float pitch;                                        /* the gliding pitch, in semitones */
    float env;
    uint32_t stage;                                     /* 0 idle, 1 attack, 2 decay / sustain, 3 release */
    uint32_t k_seen, s_seen, src;                       /* the strikes taken; src: 0 the keys, 1 the sequencer */
    float lfo_ph;
    float s1a, s1b, s2a, s2b;                           /* the two filter stages' states */
    uint32_t noise;
    float dc_x, dc_y;                                   /* the DC blocker's last input and output */
} voice_t;
static voice_t VO[NTRACK];
static float mix[BLK];

static float polyblep(float t, float dt)               /* the step's correction near a jump, dt < 0.5 */
{
    if (t < dt) {
        t = t / dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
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

static void voice_run(uint32_t t, uint32_t n, const uint8_t *Q)   /* Q: the knobs as played (with modulation) */
{
    voice_t *v = &VO[t];
    uint32_t i;
    float target, inc, dt, pw, sub_dt, lfo, cut, g, k2, a1, a2, a3, b1, b2, b3;
    float m_saw = (float)Q[P_SAW] * (1.0f / 127.0f), m_pulse = (float)Q[P_PULSE] * (1.0f / 127.0f);
    float m_sub = (float)Q[P_SUB] * (1.0f / 127.0f), m_noise = (float)Q[P_NOISE] * (1.0f / 127.0f);
    float level = (float)Q[P_LEVEL] * (1.0f / 127.0f);
    float c_att = OSS_ENV[Q[P_ATTACK]], c_dec = OSS_ENV[Q[P_DECAY]], c_rel = OSS_ENV[Q[P_RELEASE]];
    float sus = (float)Q[P_SUSTAIN] * (1.0f / 127.0f);
    uint32_t gate, vca_gate = Q[P_VCA] >= 64u;

    /* two players, the keys and the sequencer: the one that struck last plays; a new strike starts the
     * envelope again, a lifted key (or a sequenced note's end) releases it */
    if (v->k_trig != v->k_seen) { v->k_seen = v->k_trig; v->src = 0u; v->stage = 1u; }
    if (v->s_trig != v->s_seen) { v->s_seen = v->s_trig; v->src = 1u; v->stage = 1u; }
    target = (float)(v->src ? v->s_note : v->k_note);
    gate = v->src ? v->s_gate : v->k_gate;
    now_note[t] = (uint8_t)target;
    now_gate[t] = (uint8_t)gate;
    if (v->stage == 0u && !gate) {                       /* silent: costs nothing */
        v->pitch = target;
        return;
    }
    if (!gate && (v->stage == 1u || v->stage == 2u))
        v->stage = 3u;

    /* pitch: glide toward the note, in semitones */
    v->pitch += (target - v->pitch) * OSS_GLIDE[Q[P_GLIDE]];
    inc = lerp_tab(OSS_INC, 127u, v->pitch);
    dt = inc;
    sub_dt = Q[P_SUBOCT] >= 64u ? inc * 0.25f : inc * 0.5f;

    /* LFO: a triangle, -1..1, once per block */
    v->lfo_ph += OSS_LFO[Q[P_LFORATE]] * (float)n;
    if (v->lfo_ph >= 1.0f) v->lfo_ph -= 1.0f;
    lfo = v->lfo_ph < 0.5f ? 4.0f * v->lfo_ph - 1.0f : 3.0f - 4.0f * v->lfo_ph;

    /* pulse width 50 %..95 % (as the knob turns), the LFO on top */
    pw = 0.5f + (float)Q[P_PW] * (0.45f / 127.0f) + lfo * (float)Q[P_PWM] * (0.4f / 127.0f);
    if (pw < 0.05f) pw = 0.05f;
    if (pw > 0.95f) pw = 0.95f;

    /* the cutoff in semitones (0 = 8 Hz): the knob, the envelope (as it stood at the block's start), the key,
     * the LFO */
    cut = (float)Q[P_CUTOFF] * (135.0f / 127.0f)
        + v->env * (float)Q[P_ENVAMT] * (84.0f / 127.0f)
        + (v->pitch - 60.0f) * (float)Q[P_KEYTRK] * (1.0f / 127.0f)
        + lfo * (float)Q[P_LFOFLT] * (36.0f / 127.0f);
    g = lerp_tab(OSS_G, 143u, cut);
    /* stage 1: no resonance (k = sqrt 2); stage 2: resonance 0..127 takes k from 2 to 0.06 */
    k2 = 2.0f - (float)Q[P_RES] * (1.94f / 127.0f);
    a1 = 1.0f / (1.0f + g * (g + 1.41421356f));
    a2 = g * a1;
    a3 = g * a2;
    b1 = 1.0f / (1.0f + g * (g + k2));
    b2 = g * b1;
    b3 = g * b2;

    for (i = 0; i < n; i++) {
        float t = v->ph, x, saw, pulse, sub, noise, v1, v2, v3, y, amp;

        /* oscillators */
        saw = 2.0f * t - 1.0f - polyblep(t, dt);
        {
            float t2 = t - pw;
            if (t2 < 0.0f) t2 += 1.0f;
            pulse = (t < pw ? 1.0f : -1.0f) + polyblep(t, dt) - polyblep(t2, dt);
        }
        {
            float u = v->sub, u2 = u - 0.5f;
            if (u2 < 0.0f) u2 += 1.0f;
            sub = (u < 0.5f ? 1.0f : -1.0f) + polyblep(u, sub_dt) - polyblep(u2, sub_dt);
        }
        v->noise ^= v->noise << 13;
        v->noise ^= v->noise >> 17;
        v->noise ^= v->noise << 5;
        noise = (float)(int32_t)v->noise * (1.0f / 2147483648.0f);

        v->ph = t + dt;
        if (v->ph >= 1.0f) v->ph -= 1.0f;
        v->sub += sub_dt;
        if (v->sub >= 1.0f) v->sub -= 1.0f;

        x = saw * m_saw + pulse * m_pulse + sub * m_sub + noise * m_noise;
        x = x * 0.5f;

        /* filter: two zero-delay state-variable low-pass stages */
        v3 = x - v->s1b;
        v1 = a1 * v->s1a + a2 * v3;
        v2 = v->s1b + a2 * v->s1a + a3 * v3;
        v->s1a = 2.0f * v1 - v->s1a;
        v->s1b = 2.0f * v2 - v->s1b;
        x = v2;
        v3 = x - v->s2b;
        v1 = b1 * v->s2a + b2 * v3;
        v2 = v->s2b + b2 * v->s2a + b3 * v3;
        v->s2a = 2.0f * v1 - v->s2a;
        v->s2b = 2.0f * v2 - v->s2b;
        y = softclip(v2 * 1.5f);

        /* envelope */
        switch (v->stage) {
        case 1u:
            v->env += (1.3f - v->env) * c_att;
            if (v->env >= 1.0f) { v->env = 1.0f; v->stage = 2u; }
            break;
        case 2u:
            v->env += (sus - v->env) * c_dec;
            break;
        case 3u:
            v->env -= v->env * c_rel;
            if (v->env < 0.0001f) { v->env = 0.0f; v->stage = 0u; }
            break;
        default:
            break;
        }

        amp = vca_gate ? (gate ? 1.0f : 0.0f) : v->env;
        y = y * amp * level * 0.6f;
        {                                               /* DC blocker, ~10 Hz: a narrow pulse leans to one side */
            float d = y - v->dc_x + 0.9986f * v->dc_y;
            v->dc_x = y;
            v->dc_y = d;
            y = d;
        }
        mix[i] += y;
    }

    /* the filter's states never run away (a NaN or a huge value would stay forever) */
    if (!(v->s1a < 50.0f && v->s1a > -50.0f) || !(v->s2a < 50.0f && v->s2a > -50.0f) ||
        !(v->s1b < 50.0f && v->s1b > -50.0f) || !(v->s2b < 50.0f && v->s2b > -50.0f))
        v->s1a = v->s1b = v->s2a = v->s2b = 0.0f;
}

void voice_block(int32_t *out, uint32_t n)
{
    uint8_t Q[NP];
    uint32_t i, t;
    if (n > BLK) n = BLK;
    for (i = 0; i < n; i++) mix[i] = 0.0f;
    for (t = 0; t < NTRACK; t++) {
        for (i = 0; i < NP; i++) Q[i] = (uint8_t)voice_live(t, i);
        voice_run(t, n, Q);
    }
    for (i = 0; i < n; i++) {                           /* the mix: one voice as it was, more bend together */
        int32_t s = (int32_t)(softclip(mix[i]) * 32767.0f);
        out[2u * i] += s;
        out[2u * i + 1u] += s;
    }
}

uint32_t voice_idle(void)
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++) {
        const voice_t *v = &VO[t];
        if (v->stage || v->k_gate || v->s_gate || v->k_trig != v->k_seen || v->s_trig != v->s_seen) return 0;
    }
    return 1;
}

void voice_seq_on(uint32_t t, uint32_t key)
{
    voice_t *v = &VO[t % NTRACK];
    v->s_note = (uint8_t)key; v->s_trig = v->s_trig + 1u; v->s_gate = 1u; played[t % NTRACK] = 1u;
}
void voice_seq_off(uint32_t t) { VO[t % NTRACK].s_gate = 0u; }

void voice_key(uint32_t t, uint32_t key, uint32_t vel)  /* main loop: a key down (vel > 0) or up, on track t's voice */
{
    voice_t *v;
    uint32_t i, j;
    if (key > 127u)
        return;
    t %= NTRACK;
    if (t != key_voice) {                               /* another track chosen: the keys move to its voice */
        VO[key_voice].k_gate = 0u;
        n_held = 0;
        key_voice = (uint8_t)t;
    }
    v = &VO[t];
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
        played[t] = 1u;
        if (n_held == 1u)
            v->k_trig = v->k_trig + 1u;                 /* no key was held: the envelope starts again */
        v->k_gate = 1u;
    } else if (n_held) {
        v->k_note = held[n_held - 1u];                  /* back to the last key still held, legato */
    } else {
        v->k_gate = 0u;
    }
}

void voice_keys_off(void)
{
    uint32_t t;
    n_held = 0;
    for (t = 0; t < NTRACK; t++) VO[t].k_gate = 0u;
}

void voice_init(void)
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++) {
        voice_t *v = &VO[t];
        v->k_note = v->s_note = 60u; v->pitch = 60.0f;
        v->noise = 0x12345678u + t * 0x9E3779B9u;
        now_note[t] = 60u;
    }
}
