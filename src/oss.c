/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL: a monophonic subtractive voice for fm1-dock, the start of oldschoolsequencer.
 *
 *   oscillators   saw, pulse with PWM, a sub square (-1 or -2 octaves), noise, into a mixer
 *   filter        24 dB low-pass (two state-variable stages, the second resonant), env, key and LFO amount
 *   envelope      one ADSR for filter and amp; the amp can follow the gate instead (VCA GATE)
 *   LFO           triangle, to pulse width and cutoff
 *   playing       mono, last note wins; a new note while one is held glides and does not retrigger
 *
 *   SELECT        turn: the page (OSC, PULSE, FILTER, ENV, MOD)
 *   screen        all of it ours: small pixel text, four knob rings, a picture of the page (draw())
 *   KNOB1..4      the page's four values
 *   MIDI CC       74 cutoff, 71 resonance, 73 attack, 72 release (what fm1-dock's KNOBS CC sends), 123 all off
 *
 * render() runs in the audio interrupt, everything else in the main loop. They share P[] (one byte each, written
 * by the main loop only) and the note state (written in an order that is safe to see half done). */
#include "hb_module.h"
#include "oss_tables.h"

static const hb_host_t *H;

/* ---- parameters: 0..127 each ---- */
enum {
    P_SAW, P_PULSE, P_SUB, P_NOISE,                     /* OSC */
    P_PW, P_PWM, P_SUBOCT, P_LEVEL,                     /* PULSE */
    P_CUTOFF, P_RES, P_ENVAMT, P_KEYTRK,                /* FILTER */
    P_ATTACK, P_DECAY, P_SUSTAIN, P_RELEASE,            /* ENV */
    P_LFORATE, P_LFOFLT, P_GLIDE, P_VCA,                /* MOD */
    NP
};
static const uint8_t DEF[NP] = {
    110, 0, 60, 0,
    64, 0, 0, 100,
    50, 40, 70, 64,
    0, 50, 40, 20,
    60, 0, 0, 0,
};
static volatile uint8_t P[NP];

#define NPAGE 5u
static const char *const PAGE_NAME[NPAGE] = {"OSC", "PULSE", "FILTER", "ENV", "MOD"};
static const char *const PARAM_NAME[NP] = {
    "SAW", "PULSE", "SUB", "NOISE",
    "WIDTH", "PWM", "SUB OCT", "LEVEL",
    "CUTOFF", "RESO", "ENV AMT", "KEY TRK",
    "ATTACK", "DECAY", "SUSTAIN", "RELEASE",
    "LFO RATE", "LFO>VCF", "GLIDE", "VCA",
};

/* ---- the note: main loop writes, render reads ---- */
static volatile uint8_t n_note = 60;                    /* the pitch to play (set before the gate) */
static volatile uint8_t n_gate;                         /* 1 while a key is held */
static volatile uint32_t n_trig;                        /* +1 for every note that starts the envelope again */

#define NHELD 8u
static uint8_t played;                                  /* a note came since the start (the screen's) */
static uint8_t held[NHELD], n_held;                     /* the keys held, oldest first (main loop only) */

/* ---- the voice: render only ---- */
#define BLK 16u                                         /* frames between control updates */
static struct {
    float ph, sub;                                      /* phases, 0..1 */
    float pitch;                                        /* the gliding pitch, in semitones */
    float env;
    uint32_t stage;                                     /* 0 idle, 1 attack, 2 decay / sustain, 3 release */
    uint32_t trig_seen;
    float lfo_ph;
    float s1a, s1b, s2a, s2b;                           /* the two filter stages' states */
    uint32_t noise;
    float dc_x, dc_y;                                   /* the DC blocker's last input and output */
} V = {0.0f, 0.0f, 60.0f, 0.0f, 0u, 0u, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0x12345678u, 0.0f, 0.0f};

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

static void block(int32_t *out, uint32_t n)
{
    uint32_t i;
    float target = (float)n_note, inc, dt, pw, sub_dt, lfo, cut, g, k2, a1, a2, a3, b1, b2, b3;
    float m_saw = (float)P[P_SAW] * (1.0f / 127.0f), m_pulse = (float)P[P_PULSE] * (1.0f / 127.0f);
    float m_sub = (float)P[P_SUB] * (1.0f / 127.0f), m_noise = (float)P[P_NOISE] * (1.0f / 127.0f);
    float level = (float)P[P_LEVEL] * (1.0f / 127.0f);
    float c_att = OSS_ENV[P[P_ATTACK]], c_dec = OSS_ENV[P[P_DECAY]], c_rel = OSS_ENV[P[P_RELEASE]];
    float sus = (float)P[P_SUSTAIN] * (1.0f / 127.0f);
    uint32_t gate = n_gate, trig = n_trig, vca_gate = P[P_VCA] >= 64u;

    /* the envelope's stage: a new note starts it again, a lifted key releases it */
    if (trig != V.trig_seen) {
        V.trig_seen = trig;
        V.stage = 1u;
    }
    if (!gate && (V.stage == 1u || V.stage == 2u))
        V.stage = 3u;

    /* pitch: glide toward the note, in semitones */
    V.pitch += (target - V.pitch) * OSS_GLIDE[P[P_GLIDE]];
    inc = lerp_tab(OSS_INC, 127u, V.pitch);
    dt = inc;
    sub_dt = P[P_SUBOCT] >= 64u ? inc * 0.25f : inc * 0.5f;

    /* LFO: a triangle, -1..1, once per block */
    V.lfo_ph += OSS_LFO[P[P_LFORATE]] * (float)n;
    if (V.lfo_ph >= 1.0f) V.lfo_ph -= 1.0f;
    lfo = V.lfo_ph < 0.5f ? 4.0f * V.lfo_ph - 1.0f : 3.0f - 4.0f * V.lfo_ph;

    /* pulse width 50 %..95 % (as the knob turns), the LFO on top */
    pw = 0.5f + (float)P[P_PW] * (0.45f / 127.0f) + lfo * (float)P[P_PWM] * (0.4f / 127.0f);
    if (pw < 0.05f) pw = 0.05f;
    if (pw > 0.95f) pw = 0.95f;

    /* the cutoff in semitones (0 = 8 Hz): the knob, the envelope (as it stood at the block's start), the key,
     * the LFO */
    cut = (float)P[P_CUTOFF] * (135.0f / 127.0f)
        + V.env * (float)P[P_ENVAMT] * (84.0f / 127.0f)
        + (V.pitch - 60.0f) * (float)P[P_KEYTRK] * (1.0f / 127.0f)
        + lfo * (float)P[P_LFOFLT] * (36.0f / 127.0f);
    g = lerp_tab(OSS_G, 143u, cut);
    /* stage 1: no resonance (k = sqrt 2); stage 2: resonance 0..127 takes k from 2 to 0.06 */
    k2 = 2.0f - (float)P[P_RES] * (1.94f / 127.0f);
    a1 = 1.0f / (1.0f + g * (g + 1.41421356f));
    a2 = g * a1;
    a3 = g * a2;
    b1 = 1.0f / (1.0f + g * (g + k2));
    b2 = g * b1;
    b3 = g * b2;

    for (i = 0; i < n; i++) {
        float t = V.ph, x, saw, pulse, sub, noise, v1, v2, v3, y, amp;
        int32_t s;

        /* oscillators */
        saw = 2.0f * t - 1.0f - polyblep(t, dt);
        {
            float t2 = t - pw;
            if (t2 < 0.0f) t2 += 1.0f;
            pulse = (t < pw ? 1.0f : -1.0f) + polyblep(t, dt) - polyblep(t2, dt);
        }
        {
            float u = V.sub, u2 = u - 0.5f;
            if (u2 < 0.0f) u2 += 1.0f;
            sub = (u < 0.5f ? 1.0f : -1.0f) + polyblep(u, sub_dt) - polyblep(u2, sub_dt);
        }
        V.noise ^= V.noise << 13;
        V.noise ^= V.noise >> 17;
        V.noise ^= V.noise << 5;
        noise = (float)(int32_t)V.noise * (1.0f / 2147483648.0f);

        V.ph = t + dt;
        if (V.ph >= 1.0f) V.ph -= 1.0f;
        V.sub += sub_dt;
        if (V.sub >= 1.0f) V.sub -= 1.0f;

        x = saw * m_saw + pulse * m_pulse + sub * m_sub + noise * m_noise;
        x = x * 0.5f;

        /* filter: two zero-delay state-variable low-pass stages */
        v3 = x - V.s1b;
        v1 = a1 * V.s1a + a2 * v3;
        v2 = V.s1b + a2 * V.s1a + a3 * v3;
        V.s1a = 2.0f * v1 - V.s1a;
        V.s1b = 2.0f * v2 - V.s1b;
        x = v2;
        v3 = x - V.s2b;
        v1 = b1 * V.s2a + b2 * v3;
        v2 = V.s2b + b2 * V.s2a + b3 * v3;
        V.s2a = 2.0f * v1 - V.s2a;
        V.s2b = 2.0f * v2 - V.s2b;
        y = softclip(v2 * 1.5f);

        /* envelope */
        switch (V.stage) {
        case 1u:
            V.env += (1.3f - V.env) * c_att;
            if (V.env >= 1.0f) { V.env = 1.0f; V.stage = 2u; }
            break;
        case 2u:
            V.env += (sus - V.env) * c_dec;
            break;
        case 3u:
            V.env -= V.env * c_rel;
            if (V.env < 0.0001f) { V.env = 0.0f; V.stage = 0u; }
            break;
        default:
            break;
        }

        amp = vca_gate ? (gate ? 1.0f : 0.0f) : V.env;
        y = y * amp * level * 0.6f;
        {                                               /* DC blocker, ~10 Hz: a narrow pulse leans to one side */
            float d = y - V.dc_x + 0.9986f * V.dc_y;
            V.dc_x = y;
            V.dc_y = d;
            y = d;
        }
        s = (int32_t)(y * 32767.0f);
        out[2u * i] += s;
        out[2u * i + 1u] += s;
    }

    /* the filter's states never run away (a NaN or a huge value would stay forever) */
    if (!(V.s1a < 50.0f && V.s1a > -50.0f) || !(V.s2a < 50.0f && V.s2a > -50.0f) ||
        !(V.s1b < 50.0f && V.s1b > -50.0f) || !(V.s2b < 50.0f && V.s2b > -50.0f))
        V.s1a = V.s1b = V.s2a = V.s2b = 0.0f;
}

static void render(int32_t *out, uint32_t n)
{
    uint32_t b;
    if (V.stage == 0u && !n_gate && n_trig == V.trig_seen)
        return;                                         /* silent: costs nothing */
    for (b = 0; b < n; b += BLK)
        block(out + 2u * b, n - b < BLK ? n - b : BLK);
}

/* ---- notes (main loop) ---- */
static void note(uint32_t ch, uint32_t key, uint32_t vel)
{
    uint32_t i, j;
    (void)ch;
    if (key > 127u)
        return;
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
        played = 1u;
        n_note = (uint8_t)key;
        if (n_held == 1u)
            n_trig = n_trig + 1u;                       /* no key was held: the envelope starts again */
        n_gate = 1u;
    } else if (n_held) {
        n_note = held[n_held - 1u];                     /* back to the last key still held, legato */
    } else {
        n_gate = 0u;
    }
}

static void all_off(void)
{
    n_held = 0;
    n_gate = 0u;
}

/* ---- the panel (main loop) ---- */
static uint32_t page, dirty_page = 1u, dirty_vals = 0xFFFFFFFFu;

static void set_param(uint32_t i, int32_t v)
{
    if (i >= NP) return;
    if (v < 0) v = 0;
    if (v > 127) v = 127;
    if (P[i] != (uint8_t)v) {
        P[i] = (uint8_t)v;
        dirty_vals |= 1u << i;
    }
}

static void cc(uint32_t ch, uint32_t num, uint32_t val)
{
    (void)ch;
    switch (num) {
    case 74u: set_param(P_CUTOFF, (int32_t)val); break;
    case 71u: set_param(P_RES, (int32_t)val); break;
    case 73u: set_param(P_ATTACK, (int32_t)val); break;
    case 72u: set_param(P_RELEASE, (int32_t)val); break;
    case 120u:
    case 123u: all_off(); break;
    default: break;
    }
}

static void ui(uint32_t ev, int32_t arg)
{
    uint32_t id;
    if (HB_EV_KIND(ev) != HB_EV_ENC)
        return;
    id = HB_EV_ID(ev);
    if (id == HB_ENC_SELECT) {
        int32_t p = ((int32_t)page + arg % (int32_t)NPAGE + (int32_t)NPAGE) % (int32_t)NPAGE;   /* every click, round */
        page = (uint32_t)p;
        dirty_page = 1u;
    } else if (id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4) {
        uint32_t i = page * 4u + (id - HB_ENC_KNOB1);
        set_param(i, (int32_t)P[i] + arg);
    }
}

/* ---- the screen: all of it ours (HB_F_SCREEN), after the small displays of the Swedish grooveboxes: small pixel
 * text, four knobs as rings, a picture of what the page shapes. Drawn into fb (RGB565, byte-swapped as the panel
 * takes it); only the 16-pixel bands that changed go to the panel. */
#include "oss_font.h"

#define SWAP565(r, g, b) ((uint16_t)(HB_RGB(r, g, b) >> 8 | HB_RGB(r, g, b) << 8))
/* the palette: an OLED's white on black, four levels (change it here) */
#define C_BG   SWAP565(0x00, 0x00, 0x00)
#define C_DIM  SWAP565(0x2A, 0x2A, 0x2A)                /* rings' empty part, frames */
#define C_MID  SWAP565(0x80, 0x80, 0x80)                /* quiet text */
#define C_FG   SWAP565(0xF0, 0xF0, 0xF0)                /* text, values, lines */

static uint16_t fb[240 * 240];
static uint32_t dirty_bands;                            /* bit b: pixel rows 16b..16b+15 changed */
static uint8_t drawn_note = 255, drawn_gate = 255;
static uint32_t dirty_pic = 1u;

static void mark(int32_t y, int32_t h)
{
    int32_t b;
    for (b = y / 16; b <= (y + h - 1) / 16 && b < 15; b++)
        dirty_bands |= 1u << b;
}

static void box(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t i, j;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > 240) w = 240 - x;
    if (y + h > 240) h = 240 - y;
    if (w <= 0 || h <= 0) return;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            fb[(y + j) * 240 + x + i] = c;
    mark(y, h);
}

static void dot(int32_t x, int32_t y, uint16_t c)
{
    if (x < 0 || y < 0 || x >= 240 || y >= 240) return;
    fb[y * 240 + x] = c;
    mark(y, 1);
}

static void line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c)   /* Bresenham */
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int32_t sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {
        int32_t e2;
        dot(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

static int32_t say(int32_t x, int32_t y, const char *s, uint16_t fg)   /* 5 x 7 at 1 x 1, 6 px a character */
{
    for (; *s; s++, x += 6) {
        char ch = *s;
        const uint8_t *gl;
        int32_t i, j;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        if (ch < 32 || ch > 95) ch = '?';
        gl = OSS_FONT[ch - 32];
        for (j = 0; j < 7; j++)
            for (i = 0; i < 5; i++)
                if (gl[j] & (0x10u >> i))
                    dot(x + i, y + j, fg);
    }
    return x;
}

static int32_t width(const char *s) { int32_t n = 0; while (*s++) n++; return n * 6 - 1; }

static void tag(int32_t x, int32_t y, const char *s, int on)   /* text in a box: lit (inverted) or not */
{
    int32_t w = width(s) + 4;
    box(x, y, w, 11, on ? C_FG : C_BG);
    say(x + 2, y + 2, s, on ? C_BG : C_MID);
}

/* ---- small maths for the pictures (main loop) ---- */
static float exp2_approx(float x)                       /* 2^x, ~0.1 % */
{
    int32_t i = (int32_t)(x < 0.0f ? x - 1.0f : x);
    float f = x - (float)i, r = 1.0f + f * (0.6951f + f * (0.2262f + f * 0.0781f));
    while (i > 0) { r *= 2.0f; i--; }
    while (i < 0) { r *= 0.5f; i++; }
    return r;
}

static float sqrt_approx(float x)
{
    float r = x > 1.0f ? x : 1.0f;
    int k;
    if (x <= 0.0f) return 0.0f;
    for (k = 0; k < 12; k++) r = 0.5f * (r + x / r);
    return r;
}

/* the picture box: x 12..227, y 46..137 */
#define PX 12
#define PY 46
#define PW 216
#define PH 92

static void plot(const float *v, uint32_t n, int fill)  /* v[0..n-1] in -1..1 (or 0..1), as a line across the box */
{
    uint32_t i;
    int32_t px = 0, py = 0, base = PY + PH - 4, x, y;
    for (i = 0; i < n; i++) {
        float t = v[i];
        x = PX + 2 + (int32_t)i * (PW - 4) / (int32_t)(n - 1u);
        if (t > 1.0f) t = 1.0f;
        if (t < -1.0f) t = -1.0f;
        y = fill ? base - (int32_t)(t * (float)(PH - 10)) : PY + PH / 2 - (int32_t)(t * (float)(PH / 2 - 6));
        if (i) line(px, py, x, y, C_FG);
        px = x;
        py = y;
    }
    if (fill)                                           /* a dotted fill under the line, as OLEDs do it */
        for (x = PX + 2; x < PX + PW - 2; x++) {
            for (y = PY + 2; y < base && fb[y * 240 + x] != C_FG; y++) {}
            for (y += 2; y <= base; y++)
                if (((uint32_t)(x + y) & 1u) == 0u && ((uint32_t)y & 1u) == 0u) dot(x, y, C_DIM);
        }
}

static void draw_picture(void)
{
    static float v[108];
    uint32_t i, n = 108u;
    box(PX, PY, PW, PH, C_BG);
    box(PX, PY, PW, 1, C_DIM); box(PX, PY + PH - 1, PW, 1, C_DIM);
    box(PX, PY, 1, PH, C_DIM); box(PX + PW - 1, PY, 1, PH, C_DIM);
    switch (page) {
    case 0: {                                           /* OSC: two cycles of the mix */
        float ms = (float)P[P_SAW] / 127.0f, mp = (float)P[P_PULSE] / 127.0f, mu = (float)P[P_SUB] / 127.0f;
        float mn = (float)P[P_NOISE] / 127.0f, pw = 0.5f + (float)P[P_PW] * (0.45f / 127.0f), peak = 0.0f;
        uint32_t seed = 12345u;
        for (i = 0; i < n; i++) {
            float t = (float)i / (float)(n - 1u) * 2.0f, ph = t - (float)(int32_t)t, nz;
            seed = seed * 1103515245u + 12345u;
            nz = (float)(int32_t)(seed >> 16 & 0x7FFFu) / 16384.0f - 1.0f;
            v[i] = ms * (2.0f * ph - 1.0f) + mp * (ph < pw ? 1.0f : -1.0f) + mu * (t < 1.0f ? 1.0f : -1.0f) + mn * nz * 0.6f;
            if (v[i] > peak) peak = v[i];
            if (-v[i] > peak) peak = -v[i];
        }
        if (peak > 0.001f) for (i = 0; i < n; i++) v[i] /= peak;
        plot(v, n, 0);
        break;
    }
    case 1: {                                           /* PULSE: the pulse, its PWM range in dim */
        float pw = 0.5f + (float)P[P_PW] * (0.45f / 127.0f), r = (float)P[P_PWM] * (0.4f / 127.0f);
        float lo = pw - r < 0.05f ? 0.05f : pw - r, hi = pw + r > 0.95f ? 0.95f : pw + r;
        uint32_t c;
        for (c = 0; c < 2u; c++) {
            int32_t x0 = PX + 2 + (int32_t)c * (PW - 4) / 2;
            int32_t xa = x0 + (int32_t)(lo * (float)(PW - 4) / 2.0f), xb = x0 + (int32_t)(hi * (float)(PW - 4) / 2.0f);
            int32_t xx;
            for (xx = xa; xx <= xb; xx += 2) dot(xx, PY + PH / 2, C_MID);
        }
        for (i = 0; i < n; i++) {
            float t = (float)i / (float)(n - 1u) * 2.0f, ph = t - (float)(int32_t)t;
            v[i] = ph < pw ? 0.8f : -0.8f;
        }
        plot(v, n, 0);
        break;
    }
    case 2: {                                           /* FILTER: the response, 8 Hz .. 20 kHz across */
        float cut = (float)P[P_CUTOFF] * (135.0f / 127.0f), k2 = 2.0f - (float)P[P_RES] * (1.94f / 127.0f);
        for (i = 0; i < n; i++) {
            float q = (float)i * (135.0f / (float)(n - 1u)), w = exp2_approx((q - cut) / 12.0f), w2 = w * w;
            float a = (1.0f - w2) * (1.0f - w2), d1 = a + 2.0f * w2, d2 = a + k2 * k2 * w2, m;
            m = 1.0f / sqrt_approx(d1 * d2);
            v[i] = 0.5f * m / (1.0f + 0.04f * m * m);   /* the passband at half height, the peak squeezed in */
        }
        plot(v, n, 1);
        break;
    }
    case 3: {                                           /* ENV: the shape, the times as the knobs set them */
        float wa = 2.0f + (float)P[P_ATTACK], wd = 2.0f + (float)P[P_DECAY], wr = 2.0f + (float)P[P_RELEASE];
        float ws = 60.0f, tot = wa + wd + ws + wr, s = (float)P[P_SUSTAIN] / 127.0f;
        for (i = 0; i < n; i++) {
            float x = (float)i / (float)(n - 1u) * tot, u;
            if (x < wa) { u = 1.0f - x / wa; v[i] = 1.0f - u * u * u; }
            else if (x < wa + wd) { u = 1.0f - (x - wa) / wd; v[i] = s + (1.0f - s) * u * u * u; }
            else if (x < wa + wd + ws) v[i] = s;
            else { u = 1.0f - (x - wa - wd - ws) / wr; v[i] = s * u * u * u; }
        }
        plot(v, n, 1);
        break;
    }
    default: {                                          /* MOD: the LFO, its speed as cycles, its depth as height */
        float cyc = 1.0f + (float)P[P_LFORATE] * (7.0f / 127.0f), dep = 0.25f + (float)P[P_LFOFLT] * (0.65f / 127.0f);
        for (i = 0; i < n; i++) {
            float t = (float)i / (float)(n - 1u) * cyc, ph = t - (float)(int32_t)t;
            v[i] = dep * (ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph);
        }
        plot(v, n, 0);
        break;
    }
    }
}

/* ---- the knobs: four rings in a row ---- */
static const char *const KNOB_LABEL[NP] = {
    "SAW", "PULS", "SUB", "NOIS",
    "WDTH", "PWM", "SUB8", "LEV",
    "FREQ", "RESO", "ENV", "KTRK",
    "ATK", "DEC", "SUS", "REL",
    "SPD", "DEP", "GLID", "VCA",
};
#define KY 176                                          /* the rings' centre */

static void draw_knob(uint32_t r)
{
    uint32_t i = page * 4u + r, k, on;
    int32_t cx = 30 + (int32_t)r * 60;
    char v[4];
    box(cx - 29, KY - 21, 58, 54, C_BG);
    if (i == P_SUBOCT || i == P_VCA) {
        on = 0;
        if (i == P_SUBOCT) { v[0] = '-'; v[1] = P[i] >= 64u ? '2' : '1'; v[2] = 0; }
        else { v[0] = P[i] >= 64u ? 'G' : 'E'; v[1] = P[i] >= 64u ? 'A' : 'N'; v[2] = P[i] >= 64u ? 'T' : 'V'; v[3] = 0; }
    } else {
        on = ((uint32_t)P[i] * OSS_RING_N + 63u) / 127u;
        v[0] = (char)('0' + P[i] / 100u); v[1] = (char)('0' + P[i] / 10u % 10u); v[2] = (char)('0' + P[i] % 10u); v[3] = 0;
    }
    for (k = 0; k < OSS_RING_N; k++)
        box(cx + OSS_RING[k][0] - 1, KY + OSS_RING[k][1] - 1, 2, 2, k < on ? C_FG : C_DIM);
    say(cx - width(v) / 2, KY - 3, v, C_FG);
    say(cx - width(KNOB_LABEL[i]) / 2, KY + 23, KNOB_LABEL[i], C_MID);
}

static void draw_status(void)                           /* top right: the note in tracker style, the gate */
{
    static const char *const NAME[12] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};
    uint8_t nn = n_note, gt = n_gate;
    char s[4] = "---";
    box(176, 2, 64, 11, C_BG);
    if (played) {
        s[0] = NAME[nn % 12u][0]; s[1] = NAME[nn % 12u][1];
        s[2] = nn >= 12u ? (char)('0' + nn / 12u - 1u) : '-';
    }
    say(206, 4, s, gt ? C_FG : C_MID);
    box(226, 4, 7, 7, gt ? C_FG : C_DIM);
    drawn_note = nn;
    drawn_gate = gt;
}

static const char *const TAB[NPAGE] = {"OSC", "PLS", "FLT", "ENV", "MOD"};

static void draw(uint32_t full)
{
    uint32_t r, c;
    if (full) {
        box(0, 0, 240, 240, C_BG);
        dirty_page = 1u;
    }
    if (dirty_page) {
        int32_t x = 12;
        box(0, 0, 240, 44, C_BG);
        say(12, 4, "OLDSCHOOL", C_FG);
        box(12, 15, 216, 1, C_DIM);
        for (c = 0; c < NPAGE; c++) {                   /* the pages, the one shown lit */
            tag(x, 24, TAB[c], c == page);
            x += width(TAB[c]) + 10;
        }
        say(228 - width(PAGE_NAME[page]), 26, PAGE_NAME[page], C_FG);
        box(0, 150, 240, 90, C_BG);
        box(12, 222, 216, 1, C_DIM);
        say(12, 228, "SELECT PAGE", C_MID);
        say(228 - width("KNOBS 1-4 EDIT"), 228, "KNOBS 1-4 EDIT", C_MID);
        dirty_vals = 0xFFFFFFFFu;
        dirty_pic = 1u;
        drawn_note = drawn_gate = 254;
        dirty_page = 0u;
    }
    if (dirty_vals) {
        for (r = 0; r < 4u; r++)
            if (dirty_vals & (1u << (page * 4u + r))) {
                draw_knob(r);
                dirty_pic = 1u;
            }
        dirty_vals = 0u;
    }
    if (dirty_pic) {
        draw_picture();
        dirty_pic = 0u;
    }
    if (n_note != drawn_note || n_gate != drawn_gate)
        draw_status();
    for (r = 0; r < 15u; r++)                           /* the changed bands to the panel */
        if (dirty_bands & (1u << r))
            H->blit(0, (int32_t)r * 16, 240, 16, fb + r * 16u * 240u);
    dirty_bands = 0;
}

/* ---- life ---- */
#define SAVE_MAGIC 0x4F53u                              /* 'OS': the settings record is ours, this layout */
static struct { uint16_t magic, n; uint8_t p[NP]; } rec;

static int init(const hb_host_t *h)
{
    uint32_t i;
    if (h->abi < 2u) return 1;
    H = h;
    for (i = 0; i < NP; i++) P[i] = DEF[i];
    if (H->load(&rec, sizeof rec) == 0 && rec.magic == SAVE_MAGIC && rec.n == NP)
        for (i = 0; i < NP; i++) P[i] = rec.p[i] > 127u ? 127u : rec.p[i];
    all_off();
    page = 0;
    dirty_page = 1u;
    H->log("oldschool: ready");
    return 0;
}

static void release(void)
{
    uint32_t i;
    all_off();
    rec.magic = SAVE_MAGIC;
    rec.n = NP;
    for (i = 0; i < NP; i++) rec.p[i] = P[i];
    H->save(&rec, sizeof rec);                          /* the sound, as it was left, for next time */
}

HB_DESC = {HB_ABI, "OLDSCHOOL", init, release, note, cc, render, ui, draw, 0, 0, HB_F_SCREEN, 0};
