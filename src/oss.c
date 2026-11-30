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
 *   screen        all of it ours: a dense tracker page in its own pixel font, four greens (draw())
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

/* ---- the screen: all of it ours (HB_F_SCREEN), a dense tracker page in four greens: the page's four values in full,
 * every other page as four small bars, the note and the gate; the lower part is kept for the step sequencer.
 * The 5 x 7 font at 1 x 1 (6 px a character). Drawn into fb (RGB565, byte-swapped as the panel takes it); only the
 * 16-pixel bands that changed go to the panel. */
#include "oss_font.h"

#define SWAP565(r, g, b) ((uint16_t)(HB_RGB(r, g, b) >> 8 | HB_RGB(r, g, b) << 8))
/* the palette: four greens, as the first handheld had them (change it here) */
#define C0 SWAP565(0x0F, 0x38, 0x0F)                    /* darkest: text, bars */
#define C1 SWAP565(0x30, 0x62, 0x30)                    /* dark: quiet text, small bars */
#define C2 SWAP565(0x8B, 0xAC, 0x0F)                    /* light: empty bars, rules */
#define C3 SWAP565(0x9B, 0xBC, 0x0F)                    /* lightest: the ground */

static uint16_t fb[240 * 240];
static uint32_t dirty_bands;                            /* bit b: pixel rows 16b..16b+15 changed */
static uint8_t drawn_note = 255, drawn_gate = 255;

static void box(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t i, j, b;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > 240) w = 240 - x;
    if (y + h > 240) h = 240 - y;
    if (w <= 0 || h <= 0) return;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            fb[(y + j) * 240 + x + i] = c;
    for (b = y / 16; b <= (y + h - 1) / 16; b++)
        dirty_bands |= 1u << b;
}

static int32_t say(int32_t x, int32_t y, const char *s, uint16_t fg)   /* 5 x 7 at 1 x 1 */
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
                    box(x + i, y + j, 1, 1, fg);
    }
    return x;
}

static int32_t width(const char *s) { int32_t n = 0; while (*s++) n++; return n * 6 - 1; }

static const char *const TAB[NPAGE] = {"OSC", "PLS", "FLT", "ENV", "MOD"};

static void value_text(uint32_t i, char *v)             /* 3 characters */
{
    if (i == P_SUBOCT) { v[0] = ' '; v[1] = '-'; v[2] = P[i] >= 64u ? '2' : '1'; }
    else if (i == P_VCA) { v[0] = P[i] >= 64u ? 'G' : 'E'; v[1] = P[i] >= 64u ? 'A' : 'N'; v[2] = P[i] >= 64u ? 'T' : 'V'; }
    else { v[0] = (char)('0' + P[i] / 100u); v[1] = (char)('0' + P[i] / 10u % 10u); v[2] = (char)('0' + P[i] % 10u); }
    v[3] = 0;
}

static int is_switch(uint32_t i) { return i == P_SUBOCT || i == P_VCA; }

#define ROW_Y 38                                        /* the page's four rows */
#define SUM_Y 98                                        /* the other pages, a row each */
#define NOTE_Y 154

static void draw_rows(void)                             /* the page shown: number, name, value, bar */
{
    uint32_t r;
    box(0, ROW_Y - 2, 240, 4 * 13, C3);
    for (r = 0; r < 4u; r++) {
        uint32_t i = page * 4u + r;
        int32_t y = ROW_Y + (int32_t)r * 13;
        char v[4], k[2] = {(char)('1' + r), 0};
        say(4, y, k, C1);
        say(16, y, PARAM_NAME[i], C0);
        value_text(i, v);
        say(86, y, v, C0);
        if (!is_switch(i)) {
            box(110, y, 126, 7, C2);
            box(110, y, (int32_t)P[i] * 63 / 127 * 2, 7, C0);
        }
    }
}

static void draw_summary(void)                          /* every other page: its name and four small bars */
{
    uint32_t pg, n = 0, r;
    box(0, SUM_Y - 2, 240, 4 * 12, C3);
    for (pg = 0; pg < NPAGE; pg++) {
        int32_t y;
        if (pg == page) continue;
        y = SUM_Y + (int32_t)n++ * 12;
        say(4, y, TAB[pg], C1);
        for (r = 0; r < 4u; r++) {
            uint32_t i = pg * 4u + r;
            int32_t x = 34 + (int32_t)r * 51;
            if (is_switch(i)) {
                char v[4];
                value_text(i, v);
                say(x, y, v[0] == ' ' ? v + 1 : v, C1);
            } else {
                box(x, y + 1, 44, 5, C2);
                box(x, y + 1, (int32_t)P[i] * 22 / 127 * 2, 5, C1);
            }
        }
    }
}

static void draw_status(void)                           /* the note in tracker style, and the gate */
{
    static const char *const NAME[12] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};
    uint8_t nn = n_note, gt = n_gate;
    char s[4] = "---";
    box(0, NOTE_Y - 2, 240, 11, C3);
    say(4, NOTE_Y, "NOTE", C1);
    if (played) {
        s[0] = NAME[nn % 12u][0]; s[1] = NAME[nn % 12u][1];
        s[2] = nn >= 12u ? (char)('0' + nn / 12u - 1u) : '-';
    }
    say(34, NOTE_Y, s, gt || !played ? C0 : C1);
    say(180, NOTE_Y, "GATE", C1);
    box(208, NOTE_Y, 20, 7, gt ? C0 : C2);
    drawn_note = nn;
    drawn_gate = gt;
}

static void draw(uint32_t full)
{
    uint32_t r, c;
    if (full) {
        box(0, 0, 240, 240, C3);
        dirty_page = 1u;
    }
    if (dirty_page) {
        int32_t x = 4;
        box(0, 0, 240, 11, C0);                         /* the title bar */
        say(4, 2, "OLDSCHOOL", C3);
        say(236 - width(PAGE_NAME[page]), 2, PAGE_NAME[page], C3);
        box(0, 11, 240, 18, C3);                        /* the tabs */
        for (c = 0; c < NPAGE; c++) {
            if (c == page) box(x - 2, 15, width(TAB[c]) + 4, 11, C0);
            say(x, 17, TAB[c], c == page ? C3 : C1);
            x += width(TAB[c]) + 10;
        }
        box(4, 30, 232, 1, C2);                         /* rules between the parts */
        box(4, SUM_Y - 8, 232, 1, C2);
        box(4, NOTE_Y - 8, 232, 1, C2);
        box(0, 229, 240, 11, C0);                       /* the footer */
        say(4, 231, "SELECT PAGE", C3);
        say(236 - width("KNOBS 1-4 EDIT"), 231, "KNOBS 1-4 EDIT", C3);
        dirty_vals = 0xFFFFFFFFu;
        drawn_note = drawn_gate = 254;
        dirty_page = 0u;
    }
    if (dirty_vals) {
        draw_rows();
        draw_summary();
        dirty_vals = 0u;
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
