/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL on a computer: a fake fm1-dock host drives the module through its panel, as a person would, and
 * checks what comes out: the default set's notes and what each module did to them, every rhythm and pitch link,
 * slots that keep their places, FLIP evolving, WHEN, 128-step tracks, modulation, the clock (internal and USB); the
 * controls as the FM-1 prints them: the white keys as steps (and their lights), the black keys picking tracks, slots
 * and modulators, OCT as step pages, PRESETS, SEL's shortcuts, LFO + a knob, SAVE held, REC; every screen, every
 * knob to both ends, the sound (no clipping, a voice that falls silent). Pictures of every screen: build/host/.
 *
 *   tests/run_host.sh [path to fm1-dock]      (the module's sources are built with flags that refuse double)
 *   OSS_BENCH=demo|kit4|kit8|kit4h|idle|<an FX's number>: the render's time instead (OSS_SECS long) */
#define _POSIX_C_SOURCE 199309L                         /* (clock_gettime, for OSS_BENCH) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <stddef.h>
#include "../src/oss.h"
#include "../src/oss_eng.h"
void rnd_seed(uint32_t v);                              /* (oss_seq.c, tests only) */
void urnd_seed(uint32_t v);
uint32_t stutter_len(void);
uint32_t degree_move(uint32_t p, int32_t k);
void fx_setup(void);
void fx_clear(void);

extern const hb_module_t hb_module;
#define M hb_module
#define FS 44100u
#define FRAMES 256u

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

/* ---- the fake host ---- */
static double sim_ms;
static uint32_t h_ms(void) { return (uint32_t)sim_ms; }
static uint32_t tq[8], tq_n, tq_i;                     /* the counter's next readings, when a test sets them */
static uint32_t h_ticks(void) { if (tq_i < tq_n) return tq[tq_i++]; return (uint32_t)(uint64_t)(sim_ms * 24000.0); }   /* (wraps, as the
                                                                                                 * FM-1's every 179 s) */
static void h_log(const char *s) { printf("log: %s\n", s); }
static void h_log_u32(const char *s, uint32_t v) { printf("log: %s%08x\n", s, v); }
static void h_fill(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
static void h_text(int32_t x, int32_t y, int32_t w, uint32_t big, const char *s, uint16_t fg, uint32_t center)
{ (void)x; (void)y; (void)w; (void)big; (void)s; (void)fg; (void)center; }
static uint8_t leds[14 + 27];                           /* the lights, as the module left them */
static void h_led(uint32_t id, uint32_t on) { if (id < sizeof leds) leds[id] = (uint8_t)on; }
static uint32_t h_rand(void) { return (uint32_t)rand(); }
static uint8_t rec_buf[240];
static uint32_t rec_n;
static int h_load(void *p, uint32_t n) { if (!rec_n || n > rec_n) return -1; memcpy(p, rec_buf, n); return 0; }
static void h_save(const void *p, uint32_t n) { if (n <= sizeof rec_buf) { memcpy(rec_buf, p, n); rec_n = n; } }
static uint8_t bank[HB_BANK_MAX];
static uint32_t bank_n;
static int h_bank_load(void *p, uint32_t n) { if (!bank_n || n != bank_n) return -1; memcpy(p, bank, n); return 0; }   /* (n as saved) */
static int h_bank_save(const void *p, uint32_t n) { if (n > HB_BANK_MAX) return -1; memcpy(bank, p, n); bank_n = n; return 0; }
static uint8_t banks[10][HB_BANK_MAX];
static uint32_t banks_n[10];
static int h_bank_load_n(uint32_t i, void *p, uint32_t n) { if (i >= 10 || !banks_n[i]) return -1; if (n > banks_n[i]) n = banks_n[i]; memcpy(p, banks[i], n); return (int)n; }
static int h_bank_save_n(uint32_t i, const void *p, uint32_t n) { if (i >= 10 || n > HB_BANK_MAX) return -1; memcpy(banks[i], p, n); banks_n[i] = n; return 0; }
typedef struct { uint8_t st, d1, d2, main; uint32_t at; } mrec_t;   /* MIDI out, as sent: main 1 from the main loop */
#define NMREC 65536u
static mrec_t mrec[NMREC];
static uint32_t mrec_n;
static void mrec_put(uint32_t st, uint32_t d1, uint32_t d2, uint8_t main_)
{
    if (mrec_n >= NMREC) return;
    mrec[mrec_n].st = (uint8_t)st; mrec[mrec_n].d1 = (uint8_t)d1; mrec[mrec_n].d2 = (uint8_t)d2; mrec[mrec_n].main = main_;
    mrec[mrec_n].at = seq_samples;
    mrec_n++;
}
static void h_midi_send(uint32_t st, uint32_t d1, uint32_t d2) { mrec_put(st, d1, d2, 1); }
static void h_midi_out(uint32_t st, uint32_t d1, uint32_t d2) { mrec_put(st, d1, d2, 0); }
static uint32_t h_master(void) { return 4096u; }
static uint16_t screen[240 * 240];
static void h_blit(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *px)
{
    int32_t j;
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > 240 || y + h > 240) {
        printf("FAIL: blit outside the screen: %d %d %d %d\n", x, y, w, h);
        exit(1);
    }
    for (j = 0; j < h; j++) memcpy(screen + (y + j) * 240 + x, px + j * w, (size_t)w * 2u);
}
static hb_host_t host;

/* ---- driving it ---- */
static int16_t *wav;
static uint32_t wav_n, wav_cap;
static int32_t peak;
static double sum_sq;

static void run_ms(double ms, int keep)                 /* render (and draw, as the main loop would) for ms */
{
    double end = sim_ms + ms;
    while (sim_ms < end) {
        int32_t buf[FRAMES * 2u];
        uint32_t i;
        memset(buf, 0, sizeof buf);
        M.render(buf, FRAMES);
        for (i = 0; i < FRAMES * 2u; i++) {
            int32_t s = buf[i];
            if (s > peak) peak = s;
            if (-s > peak) peak = -s;
            sum_sq += (double)s * (double)s;
            if (keep && wav_n < wav_cap) wav[wav_n++] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        sim_ms += FRAMES * 1000.0 / FS;
        M.draw(0);
    }
}
static void run_lr(double ms, double *el, double *er, uint32_t *uniq)   /* render, each channel's energy (and how many
                                                                            levels the right channel takes) */
{
    static uint8_t seen[65536];
    double end = sim_ms + ms;
    *el = *er = 0.0; *uniq = 0;
    memset(seen, 0, sizeof seen);
    while (sim_ms < end) {
        int32_t buf[FRAMES * 2u];
        uint32_t i;
        memset(buf, 0, sizeof buf);
        M.render(buf, FRAMES);
        for (i = 0; i < FRAMES; i++) {
            int32_t l = buf[2u * i], r = buf[2u * i + 1u];
            if (l > peak) peak = l;
            if (r > peak) peak = r;
            *el += (double)l * l; *er += (double)r * r;
            r = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
            if (!seen[r + 32768]) { seen[r + 32768] = 1; (*uniq)++; }
        }
        sim_ms += FRAMES * 1000.0 / FS;
        M.draw(0);
    }
}
static void btn(uint32_t id)                            /* (a press; a section on its first page, as the tests were written:
                                                         * press() keeps where it was left) */
{
    ui_forget(); M.ui(HB_EV_BTN_DOWN | id, 0); M.ui(HB_EV_BTN_UP | id, 0); run_ms(20, 0);
}
static void press(uint32_t id) { M.ui(HB_EV_BTN_DOWN | id, 0); M.ui(HB_EV_BTN_UP | id, 0); run_ms(20, 0); }
static void home(void) { btn(HB_BTN_SEQ); btn(HB_BTN_HOME); }
static void hush(void) { voice_hush(); fx_clear(); run_ms(30, 0); }   /* (long tails from before: gone) */   /* HOME's first page (HOME again: its next) */
static void enc(uint32_t id, int32_t clicks) { M.ui(HB_EV_ENC | id, clicks); run_ms(20, 0); }
static void key(uint32_t k, int down) { M.ui((down ? HB_EV_KEY_DOWN : HB_EV_KEY_UP) | k, down ? 100 : 0); }

static const char *outdir = "build/host";
static void shot(const char *name)                      /* the panel as the module left it, as PPM */
{
    char path[512];
    FILE *f;
    uint32_t i;
    M.draw(1);
    snprintf(path, sizeof path, "%s/screen-%s.ppm", outdir, name);
    f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n240 240\n255\n");
    for (i = 0; i < 240u * 240u; i++) {
        uint16_t c = (uint16_t)(screen[i] >> 8 | screen[i] << 8);   /* back from the panel's byte order */
        fputc((c >> 11) << 3, f); fputc(((c >> 5) & 63) << 2, f); fputc((c & 31) << 3, f);
    }
    fclose(f);
}

static void put32(FILE *f, uint32_t v) { fputc((int)(v & 255u), f); fputc((int)(v >> 8 & 255u), f); fputc((int)(v >> 16 & 255u), f); fputc((int)(v >> 24), f); }
static void put16(FILE *f, uint32_t v) { fputc((int)(v & 255u), f); fputc((int)(v >> 8 & 255u), f); }

static uint32_t count_kind(uint32_t t, uint32_t kind)
{
    uint32_t s, n = 0;
    for (s = 0; s < track_len(t); s++) n += disp[t][s].kind == kind;
    return n;
}
static uint32_t count_hits(uint32_t t)
{
    uint32_t s, n = 0;
    for (s = 0; s < track_len(t); s++) n += disp[t][s].kind == K_WRITTEN || disp[t][s].kind == K_CHANGED || disp[t][s].kind == K_ADDED;
    return n;
}

/* the keys: the white ones (steps in SEQ), the black ones (tracks, slots, modulators) */
static const uint8_t WK[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
static const uint8_t BK[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
#define LK(k) leds[14 + (k)]
static void tap(uint32_t k) { key(k, 1); run_ms(10, 0); key(k, 0); run_ms(10, 0); }
static void mixer_test(void);
static float cap_l[44100 * 40], cap_r[44100 * 40];   /* (up to 40 s: AMBIENT's WAV) */
static uint32_t run_cap(double ms);
extern volatile uint8_t oss_split;
static double rms(const float *x, uint32_t from, uint32_t to);
static double loop_diff(uint32_t n, uint32_t P);
static void down(uint32_t id) { M.ui(HB_EV_BTN_DOWN | id, 0); run_ms(10, 0); }
static void turn(uint32_t id, int32_t n)                /* a knob turned slowly, a click at a time (no flick) */
{
    while (n) { int32_t d = n > 0 ? 1 : -1; M.ui(HB_EV_ENC | id, d); run_ms(200, 0); n -= d; }
}
static void up(uint32_t id) { M.ui(HB_EV_BTN_UP | id, 0); run_ms(10, 0); }

static void clear_track(uint32_t t)
{
    uint32_t k;
    for (k = 0; k < NRH; k++) slot_type(t, KIND_RH, k, 0);
    for (k = 0; k < NPI; k++) slot_type(t, KIND_PI, k, 0);
    for (k = 0; k < NFX; k++) slot_type(t, KIND_FX, k, 0);
    for (k = 0; k < MAXSTEP; k++) tracks[t].note[k] = REST;
    tracks[t].len = 16; tracks[t].div = 1; tracks[t].dest = DEST_OFF; tracks[t].mute = 0;
    trk_lock[t % NTRACK] = KY_FREE;                     /* (the modules' own notes, unpulled) */
    if (t < NTRACK) sx_clear(t);                        /* (no step's locks, conditions, retrigs: GENERATE's kit has some) */
}
static void free_keys(void) { uint32_t t; for (t = 0; t < NTRACK; t++) trk_lock[t] = KY_FREE; }   /* every track as the modules give it */

/* ---- the modules, one by one: track 8 alone, what it plays ---- */
static void t8(uint32_t rh, uint32_t pi, uint32_t fx)   /* track 8: one rhythm, one pitch, one FX module */
{
    uint32_t k;
    clear_track(7);
    tracks[7].dest = DEST_OFF;
    if (rh) { slot_add(7, KIND_RH); slot_type(7, KIND_RH, 0, rh); }
    if (pi) { slot_add(7, KIND_PI); slot_type(7, KIND_PI, 0, pi); }
    if (fx) { slot_add(7, KIND_FX); slot_type(7, KIND_FX, 0, fx); }
    for (k = 0; k < 16; k++) tracks[7].note[k] = (uint8_t)(k % 2 ? REST : 60 + k);
}
static uint32_t pass_kinds(uint32_t t, uint8_t *kinds, uint8_t *notes)   /* one pass, as it played */
{
    uint32_t s, n = 0;
    while (pos[t] != track_len(t) - 1u) run_ms(2, 0);   /* to the pass's end */
    while (pos[t] == track_len(t) - 1u) run_ms(2, 0);
    while (pos[t] != track_len(t) - 1u) run_ms(2, 0);   /* a whole pass */
    run_ms(5, 0);
    for (s = 0; s < track_len(t); s++) {
        int hit = disp[t][s].kind == K_WRITTEN || disp[t][s].kind == K_CHANGED || disp[t][s].kind == K_ADDED;
        if (kinds) kinds[s] = (uint8_t)hit;
        if (notes) notes[s] = hit ? disp[t][s].played : REST;
        n += (uint32_t)hit;
    }
    return n;
}

static void sweep_test(void)                            /* every module of every kind, at its knobs' ends: it plays */
{
    uint32_t kind, type, i, e, n = 0;
    for (kind = 0; kind < 3; kind++)
        for (type = 1; type < ntypes(kind); type++) {
            const mod_info_t *mi = slot_info(kind, type);
            t8(kind == KIND_RH ? type : R_STEPS, kind == KIND_PI ? type : P_STEPS, kind == KIND_FX ? type : 0);
            tracks[7].dest = DEST_VOICE;
            btn(HB_BTN_PLAY);
            for (e = 0; e < 3; e++) {
                slot_t *s = kind == KIND_RH ? &tracks[7].rh[0] : kind == KIND_PI ? &tracks[7].pi[0] : &tracks[7].fx[0];
                for (i = 0; i < mi->np; i++) slot_set(s, kind, i, e == 0 ? mi->p[i].lo : e == 1 ? KI_HI(&mi->p[i]) : KI_DEF(&mi->p[i]));
                run_ms(300, 0);
            }
            btn(HB_BTN_PLAY);
            n++;
        }
    CHECK(n == (R_NTYPES - 1) + (P_NTYPES - 1) + (F_NTYPES - 1), "every module plays, its knobs at both ends (%u)", n);
}

/* the steps track 8 plays, in order, from PLAY */
static void play_order(uint8_t *seq, uint32_t n)
{
    uint32_t got = 0, last;
    if (running) btn(HB_BTN_PLAY);
    btn(HB_BTN_PLAY);
    seq[got++] = pos[7]; last = pos[7];
    while (got < n) { run_ms(5, 0); if (pos[7] != last) { last = pos[7]; seq[got++] = (uint8_t)last; } }
    btn(HB_BTN_PLAY);
}
static uint32_t notes_in(uint32_t ms)                   /* the notes track 8's voices start in ms, from PLAY */
{
    uint32_t n;
    if (running) btn(HB_BTN_PLAY);
    voice_count[7] = 0;
    btn(HB_BTN_PLAY);
    run_ms(ms, 0);
    n = voice_count[7];
    btn(HB_BTN_PLAY);
    run_ms(50, 0);
    return n;
}
static slot_t *fx8(uint32_t type)                       /* track 8, written notes on the even steps, one FX: its slot */
{
    t8(R_STEPS, P_STEPS, type);
    tracks[7].dest = DEST_VOICE;
    return &tracks[7].fx[0];
}

static void m5_test(void)
{
    uint8_t seq[20], na[MAXSTEP], nb[MAXSTEP];
    uint32_t base, n, s, k;
    slot_t *f;
    fx8(0);
    base = notes_in(1940);
    CHECK(base == 8, "track 8 alone: 8 notes a pass (%u)", base);

    f = fx8(F_RULES);                                   /* A:B 1 of 2: every other pass */
    btn(HB_BTN_PLAY);
    n = pass_kinds(7, 0, na); k = pass_kinds(7, 0, nb);
    CHECK((n == 8 && k == 0) || (n == 0 && k == 8), "RULES 1:2: a pass plays, the next doesn't (%u %u)", n, k);
    btn(HB_BTN_PLAY);
    slot_set(f, KIND_FX, 3, 3);                         /* WHERE: on the beat only */
    btn(HB_BTN_PLAY);
    n = pass_kinds(7, 0, na); k = pass_kinds(7, 0, nb);
    CHECK(n + k == 12, "WHERE ON BEAT: only the beats skip (%u + %u)", n, k);
    btn(HB_BTN_PLAY);

    f = fx8(F_CLIMB);                                   /* +2 up to 4, WRAP: 0 2 4 0 2 4 */
    slot_set(f, KIND_FX, 1, 4);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na); pass_kinds(7, 0, nb);
    k = (uint32_t)(nb[0] + 12 - na[0]) % 12u;
    CHECK(k == 2 || k == 8, "CLIMB +2 to 4, WRAP: each pass 2 up, then back (%u -> %u)", na[0], nb[0]);
    btn(HB_BTN_PLAY);

    f = fx8(F_PATH);                                    /* BACKWARD */
    play_order(seq, 5);
    CHECK(seq[0] == 15 && seq[1] == 14 && seq[4] == 11, "PATH BACKWARD: 16, 15, 14... (%u %u %u)", seq[0] + 1, seq[1] + 1, seq[2] + 1);
    slot_set(f, KIND_FX, 0, 2);
    play_order(seq, 18);
    CHECK(seq[0] == 0 && seq[15] == 15 && seq[16] == 14 && seq[17] == 13, "PINGPONG: there, then back (%u %u %u)", seq[15] + 1, seq[16] + 1, seq[17] + 1);
    f = fx8(F_ROTATE);
    play_order(seq, 3);
    CHECK(seq[0] == 15 && seq[1] == 0, "ROTATE BY 1: the pattern a step later (%u %u)", seq[0] + 1, seq[1] + 1);
    f = fx8(F_SHUFFLE);
    play_order(seq, 4);
    CHECK(seq[0] == 1 && seq[1] == 0 && seq[2] == 3 && seq[3] == 2, "SHUFFLE PAIRS: 2 1 4 3 (%u %u %u %u)", seq[0] + 1, seq[1] + 1, seq[2] + 1, seq[3] + 1);
    slot_set(f, KIND_FX, 0, 3);
    play_order(seq, 16);
    for (s = 0, k = 0; s < 16; s++) k |= 1u << seq[s];
    CHECK(k == 0xFFFFu, "SHUFFLE RANDOM: every step once, in a new order");

    f = fx8(F_MIRROR);                                  /* INVERT around C4 (60): 60+k -> 60-k */
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    CHECK(na[2] == 58 && na[4] == 56, "MIRROR INVERT around C4: 62 -> 58 (%u %u)", na[2], na[4]);
    btn(HB_BTN_PLAY);
    slot_set(f, KIND_FX, 0, 1);                         /* BACKWARDS: step 2's note from step 15's (the last before it: 14) */
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    CHECK(na[0] == 74 && na[2] == 72, "MIRROR BACKWARDS: the notes the other way round (%u %u)", na[0], na[2]);
    btn(HB_BTN_PLAY);

    f = fx8(F_RATCHET);
    slot_set(f, KIND_FX, 0, 4); slot_set(f, KIND_FX, 1, 100);
    n = notes_in(1940);
    CHECK(n == 4 * base, "RATCHET 4, CHANCE 100%%: 4 notes a step (%u)", n);
    f = fx8(F_ECHO);
    slot_set(f, KIND_FX, 0, 2); slot_set(f, KIND_FX, 1, 3); slot_set(f, KIND_FX, 2, 0);
    for (s = 1; s < 16; s++) tracks[7].note[s] = REST;  /* one note, at step 1 */
    n = notes_in(1940);
    CHECK(n == 4, "ECHO 3 REPEATS, A STEP APART: the note 4 times (%u)", n);
    f = fx8(F_ARP);
    n = notes_in(1940);
    CHECK(n == base, "ARP as it comes: 1 A HIT, a note each hit (%u)", n);
    slot_set(f, KIND_FX, 1, 1);                         /* (a set saved before: 2 A STEP, as it was) */
    n = notes_in(1940);
    CHECK(n == 2 * base, "ARP, 2 A HIT: 2 notes each step (%u)", n);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    btn(HB_BTN_PLAY);
    f = fx8(F_GRACE);
    slot_set(f, KIND_FX, 1, 100);
    n = notes_in(1940);
    CHECK(n == 2 * base, "GRACE FLAM, CHANCE 100%%: 2 notes a step (%u)", n);
    slot_set(f, KIND_FX, 0, 1);
    n = notes_in(1940);
    CHECK(n == 3 * base, "DRAG: 3 (%u)", n);
    f = fx8(F_CONNECT);
    slot_set(f, KIND_FX, 0, 100);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, 0); n = pass_kinds(7, 0, na);
    btn(HB_BTN_PLAY);
    CHECK(n == 16 && disp[7][1].kind == K_ADDED, "CONNECT 100%%: every rest a note leading on (%u)", n);

    /* the ARP button: the track's arpeggiator, added */
    btn(HB_BTN_SEQ);
    enc(HB_ENC_ALGORITHM, 7);
    clear_track(7);
    t8(R_STEPS, P_STEPS, 0);
    btn(HB_BTN_ARP);
    CHECK(tracks[7].fx[0].type == F_ARP && leds[HB_BTN_FX] == 1, "ARP: an arpeggiator added, and shown in FX");
    shot("fx-arp");
    btn(HB_BTN_ARP);
    CHECK(tracks[7].fx[1].type == 0, "ARP again: the same one");
    enc(HB_ENC_ALGORITHM, -7);
    home();
}

static int hit0(uint32_t s) { const disp_t *d = &disp[0][s % 16u]; return d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED; }

static void m6_test(void)                               /* modules that hear another track: track 8 hears track 1 */
{
    static track_t keep;
    static const uint8_t HITS[8] = {0, 3, 4, 6, 9, 12, 13, 15};
    uint8_t a[MAXSTEP], na[MAXSTEP];
    uint32_t s, k, n, j;
    slot_t *f;
    keep = tracks[0];
    clear_track(0);
    for (s = 0; s < 8; s++) tracks[0].note[HITS[s]] = (uint8_t)(48 + HITS[s]);
    slot_add(0, KIND_RH); slot_add(0, KIND_PI);

    t8(R_FOLLOW, P_STEPS, 0);
    CHECK(slot_get(&tracks[7].rh[0], KIND_RH, 0) == 6, "FOLLOW on track 8: it hears track 7 at first");
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 0);
    btn(HB_BTN_PLAY);
    pass_kinds(7, a, 0);
    btn(HB_BTN_PLAY);
    for (s = 0, k = 1; s < 16; s++) k &= a[s] == hit0(s);
    CHECK(k, "FOLLOW track 1: it plays when track 1 plays");
    slot_set(&tracks[7].rh[0], KIND_RH, 1, 1);
    btn(HB_BTN_PLAY);
    pass_kinds(7, a, 0);
    btn(HB_BTN_PLAY);
    for (s = 0, k = 1; s < 16; s++) k &= a[s] == !hit0(s);
    CHECK(k, "AGAINST: only when it doesn't");

    t8(R_CANON, P_FOLLOW, 0);
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 0); slot_set(&tracks[7].rh[0], KIND_RH, 1, 4);
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 0);
    btn(HB_BTN_PLAY);
    pass_kinds(7, a, na);
    btn(HB_BTN_PLAY);
    for (s = 0, k = 1; s < 16; s++) k &= a[s] == hit0(s + 12u);
    CHECK(k, "CANON, DELAY 4: track 1's rhythm 4 16ths later");
    CHECK(na[4] == 48 + 4 - 12 && na[7] == 48 + 6 - 12, "FOLLOW pitch: track 1's note (or its last), an octave down (%u %u)", na[4], na[7]);
    for (s = 0, k = 1; s < 16; s++) if (a[s] && !hit0(s)) { for (j = s; !hit0(j); j = (j + 15u) % 16u) {} k &= na[s] == disp[0][j].played - 12u; }
    CHECK(k, "and where track 1 rests: its last note");

    t8(R_REPLY, P_CANON, 0);
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 0); slot_set(&tracks[7].rh[0], KIND_RH, 1, 0);   /* a beat back */
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 0); slot_set(&tracks[7].pi[0], KIND_PI, 1, 4); slot_set(&tracks[7].pi[0], KIND_PI, 2, 7);
    btn(HB_BTN_PLAY);
    pass_kinds(7, a, na);
    btn(HB_BTN_PLAY);
    for (s = 0, k = 1, n = 0; s < 16; s++) { k &= a[s] == (hit0(s + 12u) && !hit0(s)); n += a[s]; }
    CHECK(k && n == 4, "REPLY, A BEAT BACK: what track 1 played then, where it is quiet now (%u)", n);
    CHECK(na[7] == 48 + 3 + 7 && na[8] == 48 + 4 + 7, "CANON pitch: track 1's note 4 back, a fifth up (%u %u)", na[7], na[8]);

    f = (t8(R_STEPS, P_STEPS, F_MERGE), &tracks[7].fx[0]);
    for (s = 0; s < 16; s++) tracks[7].note[s] = REST;
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 12);
    btn(HB_BTN_PLAY);
    n = pass_kinds(7, a, na);
    btn(HB_BTN_PLAY);
    CHECK(n == 8 && na[3] == 48 + 3 + 12 && disp[7][3].kind == K_ADDED, "MERGE track 1, +12: its notes play here (%u, %u)", n, na[3]);

    f = (t8(R_STEPS, P_STEPS, F_GHOSTS), &tracks[7].fx[0]);
    slot_set(f, KIND_FX, 0, 100);
    btn(HB_BTN_PLAY);
    n = pass_kinds(7, a, 0);
    btn(HB_BTN_PLAY);
    CHECK(n == 16 && disp[7][1].kind == K_ADDED, "GHOSTS 100%%: every rest a quiet note (%u)", n);

    f = (t8(R_STEPS, P_STEPS, F_KEYED), &tracks[7].fx[0]);
    slot_set(f, KIND_FX, 0, 0);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    btn(HB_BTN_PLAY);
    for (s = 0, k = 1; s < 16; s += 2) {
        int32_t sh;
        for (j = s; !hit0(j); j = (j + 15u) % 16u) {}
        sh = (int32_t)(disp[0][j].played % 12u);
        if (sh > 6) sh -= 12;
        k &= na[s] == (uint32_t)(60 + (int32_t)s + sh);
    }
    CHECK(k, "KEYED to track 1: each note moved to its last note's key");

    clear_track(0);
    tracks[0] = keep;
    seq_preview();
}

static void m7_test(void)                               /* the key and the chords */
{
    uint8_t na[MAXSTEP], r[4];
    uint32_t s, k, n, j, base;
    slot_t *f;
    uint8_t root = set.key_root, mood = set.mood;
    set.key_root = 2; set.mood = 1;                     /* D major */
    f = fx8(F_SCALE);
    for (s = 0; s < 16; s++) tracks[7].note[s] = (uint8_t)(60 + s);
    CHECK(slot_get(f, KIND_FX, 0) == 12 && slot_get(f, KIND_FX, 1) == (int32_t)SC_THEKEY, "SCALE starts on THE KEY");
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    btn(HB_BTN_PLAY);
    for (s = 0, k = 1; s < 16; s++) k &= (0x0AB5u >> ((na[s] + 10u) % 12u)) & 1u;
    CHECK(k, "GLO's key D MAJOR: every note in D major (%u %u %u)", na[0], na[1], na[2]);
    set.key_root = 0; set.mood = 2;                     /* C minor */
    slot_set(f, KIND_FX, 1, SC_THECHORD);               /* THE CHORD (no CHORDS: the key's own, C Eb G) */
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    btn(HB_BTN_PLAY);
    for (s = 0, k = 1; s < 16; s++) k &= na[s] % 12u == 0u || na[s] % 12u == 3u || na[s] % 12u == 7u;
    CHECK(k, "SCALE THE CHORD: C, E flat or G (%u %u %u)", na[0], na[1], na[5]);

    t8(R_STEPS, P_CHORDS, 0);                           /* I V VI IV in C minor: C G A flat F, a bar each */
    tracks[7].dest = DEST_VOICE;
    btn(HB_BTN_PLAY);
    for (j = 0; j < 4; j++) {
        pass_kinds(7, 0, na);
        r[j] = na[0];
        for (s = 0, k = 1; s < 16; s += 2) k &= na[s] == na[0];
        CHECK(k, "CHORDS: one chord a bar (%u %u)", na[0], na[2]);
    }
    btn(HB_BTN_PLAY);
    for (j = 0, k = 0; j < 4; j++) {                    /* (whichever bar it began on) */
        static const uint8_t WANT[4] = {48, 55, 56, 53};
        uint32_t i, ok = 1;
        for (i = 0; i < 4; i++) ok &= r[i] == WANT[(i + j) % 4u];
        k |= ok;
    }
    CHECK(k, "I V VI IV: C3, G3, A flat 3, F3 (%u %u %u %u)", r[0], r[1], r[2], r[3]);
    fx8(0);
    base = notes_in(1940);
    t8(R_STEPS, P_CHORDS, 0);
    tracks[7].dest = DEST_VOICE;
    slot_set(&tracks[7].pi[0], KIND_PI, 2, 4);          /* ALL */
    n = notes_in(1940);
    CHECK(n == 3 * base, "TONES ALL: the whole chord, 3 notes a step (%u)", n);

    t8(R_STEPS, P_TONNETZ, 0);                          /* P L R from C minor: C, E minor, G (their thirds) */
    slot_set(&tracks[7].pi[0], KIND_PI, 2, 1);          /* THIRD */
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na); r[0] = na[0];
    pass_kinds(7, 0, na); r[1] = na[0];
    pass_kinds(7, 0, na); r[2] = na[0];
    btn(HB_BTN_PLAY);
    CHECK(r[0] == 52 && r[1] == 55 && r[2] == 59, "TONNETZ P L R: C minor, C, E minor, G (%u %u %u)", r[0], r[1], r[2]);

    f = fx8(F_HARMONY);
    slot_set(f, KIND_FX, 0, 4);                         /* TRIAD */
    n = notes_in(1940);
    CHECK(n == 3 * base, "HARMONY TRIAD: each note with its third and fifth (%u)", n);
    CHECK(degree_move(60, 2) == 63 && degree_move(62, 2) == 65 && degree_move(60, -1) == 58, "in C minor: C up a third E flat, D F, C down B flat");

    set.walk = 1; set.walk_dir = 0;                     /* WALK: a fifth up every bar */
    fx8(0);
    btn(HB_BTN_PLAY);
    run_ms(2000 * 2 + 300, 0);
    CHECK(key_now == 2, "WALK every bar, by fifths: two bars on, the key is D (%u)", key_now);
    btn(HB_BTN_PLAY);
    set.walk = 0;
    set.key_root = root; set.mood = mood;
    clear_track(7);
}

static void passes_from_play(uint8_t (*out)[MAXSTEP], uint32_t n)   /* track 8's first n passes, from PLAY */
{
    uint32_t j, s;
    if (running) btn(HB_BTN_PLAY);
    btn(HB_BTN_PLAY);
    for (j = 0; j < n; j++) {
        while (pos[7] != 15) run_ms(2, 0);
        run_ms(5, 0);
        for (s = 0; s < 16; s++) { const disp_t *d = &disp[7][s]; out[j][s] = d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED ? d->played : REST; }
        while (pos[7] == 15) run_ms(2, 0);
    }
    btn(HB_BTN_PLAY);
}

uint32_t seq_old_head(uint8_t *bank, uint32_t magic, const uint8_t *from, uint32_t gens);
#define MUT(sc, t) (scenes[sc].mute >> (t) & 1u)
#define SND(sc, t) (SCB(sc, t)->snd)
static void m8_test(void)                               /* FORM, ERODE, scenes, the song, CAPTURE */
{
    static uint8_t ps[6][MAXSTEP];
    uint32_t s, k, n, j, same01, same03, same02;
    slot_t *f;
    t8(R_STEPS, P_RANDOM, F_FORM);                      /* random notes, a new line every pass; FORM AABA, a pass a letter */
    for (s = 0; s < 16; s++) tracks[7].note[s] = 60;
    slot_set(&tracks[7].pi[0], KIND_PI, 2, 0);          /* LOCK 0 */
    f = &tracks[7].fx[0];
    slot_set(f, KIND_FX, 1, 1);
    passes_from_play(ps, 5);
    for (s = 0, same01 = same03 = same02 = 1; s < 16; s++) { same01 &= ps[1][s] == ps[0][s]; same03 &= ps[3][s] == ps[0][s]; same02 &= ps[2][s] == ps[0][s]; }
    CHECK(same01 && same03 && !same02, "FORM AABA: A, A again, B new, A again (%u %u %u)", same01, !same02, same03);
    for (s = 0, k = 1; s < 16; s++) k &= ps[4][s] == ps[0][s];
    CHECK(k, "and round again: A as it was (RENEW NEVER)");

    f = fx8(F_ERODE);                                   /* RATE 50%, FLOOR 0, no BLOOM: all, about half, none */
    slot_set(f, KIND_FX, 0, 50); slot_set(f, KIND_FX, 1, 0); slot_set(f, KIND_FX, 2, 0);
    passes_from_play(ps, 3);
    for (j = 0; j < 3; j++) { for (s = 0, n = 0; s < 16; s++) n += ps[j][s] <= 127u; ps[5][j] = (uint8_t)n; }
    CHECK(ps[5][0] == 8 && ps[5][1] > 0 && ps[5][1] < 8 && ps[5][2] == 0, "ERODE: 8 notes, then %u, then none", ps[5][1]);

    /* scenes: keep, fade, bring back */
    home(); btn(HB_BTN_HOME); btn(HB_BTN_HOME); btn(HB_BTN_HOME); btn(HB_BTN_HOME);
    CHECK(ui_where() == 4u, "HOME again, four times (LANES, PERFORM, ORACLE): SCENES");
    f = &tracks[0].fx[0];                               /* track 1's SHIFT: SEMITONES */
    slot_set(f, KIND_FX, 0, 0);
    down(HB_BTN_SEL); tap(BK[SC_A]); up(HB_BTN_SEL);
    CHECK(scenes[SC_A].used && LK(BK[SC_A]) == 1, "SEL + black key 2: A kept");
    slot_set(f, KIND_FX, 0, 12);
    tracks[1].mute = 1;
    down(HB_BTN_SEL); tap(BK[SC_B]); up(HB_BTN_SEL);
    enc(HB_ENC_KNOB3, 50);
    CHECK(slot_get(f, KIND_FX, 0) == 6 && !tracks[1].mute, "FADE 50%%: halfway, 0 to 12 is 6 (%d); a mute changes at half", slot_get(f, KIND_FX, 0));
    enc(HB_ENC_KNOB3, 1);
    CHECK(tracks[1].mute, "past half: muted, as in B");
    shot("home-scenes");
    tap(BK[SC_A]);
    CHECK(slot_get(f, KIND_FX, 0) == 0 && !tracks[1].mute, "black key 2: A back");

    /* the song: B for a bar, A for a bar */
    btn(HB_BTN_HOME);
    song[0].scene = SC_B; song[0].bars = 1; song[1].scene = SC_A; song[1].bars = 1; song[2].scene = SONG_END;
    enc(HB_ENC_KNOB4, 1);
    CHECK(set.song_on, "SONG ON");
    shot("home-song");
    btn(HB_BTN_PLAY);
    run_ms(300, 0);
    CHECK(slot_get(f, KIND_FX, 0) == 12 && song_at == 0, "PLAY: the song's first entry, B");
    run_ms(2000, 0);
    CHECK(slot_get(f, KIND_FX, 0) == 0 && song_at == 1, "a bar on: A (%d, entry %u)", slot_get(f, KIND_FX, 0), song_at + 1u);
    run_ms(2000, 0);
    CHECK(song_at == 0 && slot_get(f, KIND_FX, 0) == 12, "then END: round again");
    btn(HB_BTN_PLAY);
    enc(HB_ENC_KNOB4, -1);
    tracks[1].mute = 0;
    slot_set(f, KIND_FX, 0, 7);
    scene_free();
    set.fade = 0;
    scene_init();

    /* CAPTURE: SEL + REC, track 2 as it played, into the next empty track */
    home();
    enc(HB_ENC_ALGORITHM, 1);
    btn(HB_BTN_PLAY);
    run_ms(2100, 0);
    btn(HB_BTN_PLAY);
    clear_track(7);
    {
        uint32_t ntr0 = set.ntracks;
        set.ntracks = 4;
        down(HB_BTN_SEL); btn(HB_BTN_REC); up(HB_BTN_SEL);
        for (s = 0, k = 1, n = 0; s < 16; s++) {
            const disp_t *d = &disp[1][s];
            int hit = d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED;
            k &= tracks[4].note[s] == (hit ? d->played : REST);
            n += (uint32_t)hit;
        }
        CHECK(k && n > 0 && set.ntracks == 5 && tracks[4].rh[0].type == R_STEPS && !leds[HB_BTN_REC], "SEL + REC: track 2's notes as played (%u), now track 5", n);
        clear_track(4);
        set.ntracks = (uint8_t)ntr0;
    }
    enc(HB_ENC_ALGORITHM, -1);
    seq_preview();
}

static void m9_test(void)                               /* HOME > PERFORM and ORACLE: macros, the keys' actions */
{
    uint8_t a[MAXSTEP], seq[8], na[MAXSTEP];
    uint32_t n, s, k, base;
    t8(R_EUCLID, P_STEPS, 0);                           /* EUCLID 2 of 16 */
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 2);
    set.energy = 100;
    btn(HB_BTN_PLAY);
    n = pass_kinds(7, a, 0);
    CHECK(n == 16, "ENERGY +100%%: EUCLID's 2 pulses become all 16 (%u)", n);
    set.energy = -100;
    pass_kinds(7, 0, 0);
    n = pass_kinds(7, a, 0);
    CHECK(n == 0, "ENERGY -100%%: none (%u)", n);
    set.energy = 0;
    btn(HB_BTN_PLAY);

    t8(R_RANDOM, P_STEPS, 0);                           /* RANDOM, LOCK 100%: the same; STEER +100: it changes */
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 50); slot_set(&tracks[7].rh[0], KIND_RH, 1, 100);
    set.steer = 100;
    btn(HB_BTN_PLAY);
    pass_kinds(7, a, 0);
    for (n = 0, k = 0; n < 4 && !k; n++) { pass_kinds(7, a, 0); pass_kinds(7, na, 0); for (s = 0; s < 16; s++) k += a[s] != na[s]; }
    CHECK(k > 0, "STEER +100%%: a locked RANDOM changes");
    home(); btn(HB_BTN_HOME); btn(HB_BTN_HOME);
    CHECK(ui_where() == 2u, "HOME again, twice (LANES): PERFORM");
    shot("home-perform");
    key(WK[PF_FREEZE], 1); run_ms(20, 0);
    CHECK(LK(WK[PF_FREEZE]) == 1 && LK(WK[PF_STUTTER]) == 2 && LK(WK[12]) == 0, "white keys: actions, lit while held");
    pass_kinds(7, a, 0); pass_kinds(7, na, 0);
    for (s = 0, k = 1; s < 16; s++) k &= a[s] == na[s];
    CHECK(k, "6 FREEZE held: nothing changes, even steered");
    key(WK[PF_FREEZE], 0); run_ms(20, 0);
    set.steer = 0;
    btn(HB_BTN_PLAY);

    fx8(0);                                             /* the keys' actions, on track 8 */
    btn(HB_BTN_PLAY);
    run_ms(300, 0);
    {                                                   /* 1-3 on the sound: the mix, held; the steps run on underneath */
        uint32_t P = 2u * (uint32_t)(seq_sixteenth() * 2.0f), n, p0, R;
        double live, held, rev, half, half1;
        fxs[X_SLICE] = 0;
        n = run_cap(1500); live = loop_diff(n, P);
        p0 = pos[7];
        key(WK[PF_STUTTER], 1); n = run_cap(1500); held = loop_diff(n, P); key(WK[PF_STUTTER], 0);
        CHECK(pos[7] != p0, "1 STUTTER held: the steps go on underneath (%u %u)", p0 + 1, pos[7] + 1);
        CHECK(held < 0.02 && live > 0.2, "1 STUTTER held: the mix's beat, round and round (%.3f; playing: %.3f)", held, live);
        run_ms(500, 0);
        key(WK[PF_REVERSE], 1); n = run_cap(1500); R = 2u * stutter_len(); rev = loop_diff(n, R); key(WK[PF_REVERSE], 0);
        CHECK(rev < 0.02 && R + 8u >= P / 2u && R <= P, "2 REVERSE held: the beat before (or its half), backwards, round and round (%.3f)", rev);
        run_ms(500, 0);
        key(WK[PF_HALF], 1); n = run_cap(2500); half = loop_diff(n, 2u * P); half1 = loop_diff(n, P); key(WK[PF_HALF], 0);
        CHECK(half < 0.02 && half1 > 0.1, "3 HALF held: the beat at half speed, twice as long (%.3f, %.3f)", half, half1);
        n = run_cap(600);
        CHECK(rms(cap_l, n / 2u, n) > 50.0, "let go: the mix again (%.0f)", rms(cap_l, n / 2u, n));
    }
    tap(WK[PF_JUMP]);
    run_ms(140, 0);
    CHECK(pos[7] <= 1u, "4 JUMP: back to the first step (%u)", pos[7] + 1);
    btn(HB_BTN_PLAY);
    base = notes_in(1940);
    key(WK[PF_BURST], 1);
    n = notes_in(1940);
    key(WK[PF_BURST], 0);
    CHECK(n == 3 * base, "7 BURST held: three of each (%u)", n);
    key(WK[PF_INVERT], 1);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    btn(HB_BTN_PLAY);
    key(WK[PF_INVERT], 0);
    CHECK(na[2] == 120 - 62 && na[4] == 120 - 64, "8 INVERT held: upside down around C4 (%u %u)", na[2], na[4]);
    key(WK[PF_FILL], 1);
    CHECK(fill_on, "9 FILL held: FILL");
    key(WK[PF_FILL], 0);
    CHECK(!fill_on, "let go: no FILL");
    tap(BK[7]);
    CHECK(tracks[7].mute && LK(BK[7]) == 2, "black key 8: track 8 muted (its light dim)");
    tap(BK[7]);
    CHECK(!tracks[7].mute && LK(BK[7]) == 1, "again: playing");

    btn(HB_BTN_HOME);                                   /* ORACLE: TRANSPOSE, KEYS, the cards */
    CHECK(ui_where() == 3u, "HOME again: ORACLE");
    enc(HB_ENC_KNOB3, 5);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    btn(HB_BTN_PLAY);
    CHECK(na[0] == 65 && na[2] == 67, "TRANSPOSE +5: every note (%u %u)", na[0], na[2]);
    enc(HB_ENC_KNOB3, -5);
    enc(HB_ENC_KNOB4, 1);
    btn(HB_BTN_GLO);
    tap(WK[4]);                                         /* C4 */
    CHECK(set.transpose == 64 && leds[HB_BTN_GLO], "KEYS TRANSPOSE: C4 is +0, elsewhere");
    tap(WK[5]);                                         /* D4 */
    CHECK(set.transpose == 66, "D4: +2 (%u)", set.transpose);
    set.transpose = 64;
    set.keys_mode = 0;
    home(); btn(HB_BTN_HOME); btn(HB_BTN_HOME); btn(HB_BTN_HOME);
    set.oracle_every = 1;                               /* every 4 bars, GENTLE */
    t8(R_EUCLID, P_RANDOM, F_ECHO);
    k = oracle_n;
    btn(HB_BTN_PLAY);
    run_ms(2000 * 9, 0);
    btn(HB_BTN_PLAY);
    CHECK(oracle_n - k == 2 && oracle_said[0], "ORACLE every 4 bars: 2 cards in 9 bars (%s)", oracle_said);
    shot("home-oracle");
    set.oracle_every = 0;
    home();
    clear_track(7);
}

static void m10_test(void)                              /* the ones that grow, learn and wander */
{
    static uint8_t ps[24][MAXSTEP];
    uint8_t seq[16], na[MAXSTEP];
    uint32_t s, k, n, j;
    slot_t *r;

    t8(R_LIFE, P_STEPS, 0);                             /* a blinker in row 4: 3 across, then 1 */
    r = &tracks[7].rh[0];
    for (s = 0; s < MAXSTEP / 8; s++) r->bits[s] = 0;
    put_bit(r, 3 * 16 + 4, 1); put_bit(r, 3 * 16 + 5, 1); put_bit(r, 3 * 16 + 6, 1);
    passes_from_play(ps, 3);
    for (s = 0, k = 0, n = 0; s < 16; s++) { k += ps[0][s] <= 127u; n += ps[1][s] <= 127u; }
    CHECK(k == 3 && n == 1 && ps[1][5] <= 127u && ps[2][4] <= 127u, "LIFE: a blinker, 3 across, 1, 3 again (%u %u)", k, n);

    t8(R_CELLS, P_STEPS, 0);                            /* rule 90 from one cell: each line from the last */
    passes_from_play(ps, 5);
    for (j = 1, k = 1; j < 5; j++)
        for (s = 0; s < 16; s++) k &= (ps[j][s] <= 127u) == ((ps[j - 1][(s + 15) % 16] <= 127u) != (ps[j - 1][(s + 1) % 16] <= 127u));
    CHECK(k && ps[0][8] <= 127u, "CELLS, RULE 90: each pass the last one's neighbours, XOR");

    t8(R_MAPS, P_STEPS, 0);                             /* X 0, Y 0, KICK: four on the floor */
    for (s = 0; s < 16; s++) tracks[7].note[s] = 60;
    passes_from_play(ps, 1);
    for (s = 0, k = 1; s < 16; s++) k &= (ps[0][s] <= 127u) == (s % 4 == 0);
    CHECK(k, "MAPS at X 0, Y 0: the kick on the beats");
    slot_set(&tracks[7].rh[0], KIND_RH, 2, 2);          /* HAT, DENSITY 100: its ghosts too */
    slot_set(&tracks[7].rh[0], KIND_RH, 3, 100);
    passes_from_play(ps, 1);
    for (s = 0, n = 0; s < 16; s++) n += ps[0][s] <= 127u;
    CHECK(n == 8, "the hat, DENSITY 100%%: its 8 (%u)", n);

    t8(R_BYTES, P_STEPS, 0);                            /* FRACTAL: t & t >> 3, under 40%% of 256 */
    for (s = 0; s < 16; s++) tracks[7].note[s] = 60;
    passes_from_play(ps, 2);
    for (j = 0, k = 1; j < 2; j++) for (s = 0; s < 16; s++) { uint32_t t = j * 16 + s, v = (t & (t >> 3)) & 255u; k &= (ps[j][s] <= 127u) == (v * 100u < 40u * 256u); }
    CHECK(k, "BYTES: the formula's rhythm");

    t8(R_EVOLVE, P_STEPS, 0);                           /* toward STEADY: never worse */
    for (s = 0; s < 16; s++) tracks[7].note[s] = 60;
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 2); slot_set(&tracks[7].rh[0], KIND_RH, 1, 0);
    passes_from_play(ps, 20);
    {
        int32_t f0 = 0, f1 = 0;
        for (s = 0; s < 16; s++) {
            int32_t w = s % 4 == 0 ? 2 : s % 2 ? -1 : 0;
            f0 += (ps[0][s] <= 127u) * w; f1 += (ps[19][s] <= 127u) * w;
        }
        CHECK(f1 > f0, "EVOLVE toward STEADY: 20 passes on, on the beats (%d > %d)", f1, f0);
    }

    t8(R_TOMBOLA, P_STEPS, 0);
    for (s = 0; s < 16; s++) tracks[7].note[s] = 60;
    passes_from_play(ps, 2);
    for (s = 0, n = 0; s < 32; s++) n += ps[s / 16][s % 16] <= 127u;
    CHECK(n > 1 && n < 32, "TOMBOLA: the balls bounce, now and then (%u)", n);

    t8(R_STEPS, P_MARKOV, 0);                           /* cold, from C4: what came after it, in turn */
    slot_set(&tracks[7].pi[0], KIND_PI, 1, 0);
    passes_from_play(ps, 2);
    for (s = 2, k = 1; s < 16; s += 2) k &= ps[1][s] == (ps[1][s - 2] == 74 ? 60 : ps[1][s - 2] + 2);
    CHECK(k, "MARKOV, cold: each note the one you wrote after it (%u %u %u)", ps[1][0], ps[1][2], ps[1][4]);

    t8(R_STEPS, P_ENDLESS, 0);                          /* 0 1 -1 2 1 0 -2 3 */
    passes_from_play(ps, 1);
    {
        static const int8_t WANT[8] = {0, 1, -1, 2, 1, 0, -2, 3};
        for (s = 0, k = 1; s < 8; s++) k &= ps[0][2 * s] == 60 + WANT[s];
        CHECK(k, "ENDLESS: Norgard's series, 60 61 59 62 61 60 58 63 (%u %u %u %u)", ps[0][0], ps[0][2], ps[0][4], ps[0][6]);
    }

    t8(R_STEPS, P_GROW, 0);                             /* FIBONACCI, 4: ABAABABA, A up 2, B down 1, in C minor */
    passes_from_play(ps, 1);
    {
        static const uint8_t WANT[8] = {63, 62, 65, 68, 67, 70, 68, 72};
        for (s = 0, k = 1; s < 8; s++) k &= ps[0][2 * s] == WANT[s];
        CHECK(k, "GROW: the L-system's melody in C minor (%u %u %u %u)", ps[0][0], ps[0][2], ps[0][4], ps[0][6]);
    }

    t8(R_STEPS, P_CHAOS, 0);
    for (s = 0; s < 16; s++) tracks[7].note[s] = 60;
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 100);
    passes_from_play(ps, 3);
    for (s = 0, k = 1, n = 0; s < 16; s++) { k &= ps[2][s] >= 48 && ps[2][s] <= 72; n += ps[2][s] != ps[2][0]; }
    CHECK(k && n > 0, "CHAOS: the attractor's notes, inside 48-72, moving (%u %u %u)", ps[2][0], ps[2][1], ps[2][2]);

    fx8(F_XY);                                          /* 4 wide, down the columns: 1 5 9 13 2 6... */
    play_order(seq, 6);
    CHECK(seq[0] == 0 && seq[1] == 4 && seq[2] == 8 && seq[3] == 12 && seq[4] == 1 && seq[5] == 5, "XY COLUMNS: 1 5 9 13 2 6 (%u %u %u %u %u)", seq[0] + 1, seq[1] + 1, seq[2] + 1, seq[3] + 1, seq[4] + 1);

    t8(R_SHADOW, P_SHADOW, 0);                          /* a key you played, a bar later */
    btn(HB_BTN_PLAY);
    while (pos[7] != 5) run_ms(2, 0);
    run_ms(20, 0);
    key(WK[4], 1); run_ms(30, 0); key(WK[4], 0);
    pass_kinds(7, 0, na);
    btn(HB_BTN_PLAY);
    for (s = 0, n = 0; s < 16; s++) n += na[s] <= 127u;
    CHECK(n == 1 && na[5] == 60, "SHADOW: C4, played on step 6, comes back a bar later (%u notes, %u)", n, na[5]);
    clear_track(7);
}


/* ---- LINK: a second FM-1 beside this one, simulated. Its clock runs DRIFT faster and THETA ticks on from ours; what
 * either sends waits for the next Bluetooth connection event (every 11.25 ms), takes 0.5 ms, and is stamped on the
 * 2 kHz grid as it comes in (oss_link.c) ---- */
#define CE_T 270000.0                                   /* 11.25 ms of ticks */
typedef struct { double at; uint8_t st, d1, d2; } lkm_t;
static lkm_t lk_in[8192];                               /* the far one's, on the way here (by when they come in) */
static uint32_t lk_in_n, lk_in_r;
static uint32_t lk_when_v;
static uint32_t h_midi_when(void) { return lk_when_v; }
static uint32_t rt_when_v;                              /* (a clock pulse's stamp, as fm1-dock's midi_rt_when gives it) */
static uint32_t h_midi_rt_when(void) { return rt_when_v; }
/* MIDI clock (120 BPM), reaching the module as fm1-dock hands it over: each pulse stamped as it came in, given just
 * before the next render. clk_slop of them up to 4.5 ms late (an older dock, BLE: the pulses as a render's end found
 * them), the rest within 0.5 ms; a tempo change at pulse clk_k2 (clk_p2 ticks a pulse from there). A step every 6
 * pulses: each step's time against its pulse's true one (ms; ticks: 24 MHz) */
static uint32_t clk_rnd = 0x1234567u, clk_k2 = 1000000u, clk_npulse = 24u * 8u + 6u, clk_skip = 2u;
static double clk_slop, clk_p2;
static double clk_u(void) { clk_rnd ^= clk_rnd << 13; clk_rnd ^= clk_rnd >> 17; clk_rnd ^= clk_rnd << 5; return (double)(clk_rnd >> 8) / 16777216.0; }
static double clk_true(double t0, double P, uint32_t k) { return k < clk_k2 ? t0 + (double)k * P : t0 + (double)clk_k2 * P + (double)(k - clk_k2) * clk_p2; }
static void clock_run(uint32_t seed, double phase_ms, uint32_t pre, double *mean_ms, double *jit_ms, double *first_ms, uint32_t *steps)
{
    const double P = 24000000.0 * 60.0 / 120.0 / 24.0;   /* (ticks a pulse) */
    double t0, start_at, st[256], sum = 0.0;
    uint32_t k = 0, h0, s0, i, nst = 0, sent_fa = 0;
    clk_rnd = seed;
    run_ms(phase_ms, 0);
    t0 = sim_ms * 24000.0 + 2400000.0;                  /* (the first pulse 0.1 s on) */
    start_at = clk_true(t0, P, pre) - 0.3 * P;          /* (START a third of a pulse before step 0's; pre pulses before it) */
    h0 = heard_n; s0 = seq_samples;
    while (k < pre + clk_npulse) {
        double now = sim_ms * 24000.0;
        for (;;) {                                      /* what came in since the last block, in order */
            double tr = clk_true(t0, P, k), late, at;
            if (!sent_fa && start_at <= tr) {
                if (start_at + 2400.0 > now) break;
                rt_when_v = (uint32_t)(uint64_t)(start_at + 2400.0); M.midi(0xFA, 0, 0); sent_fa = 1;
                continue;
            }
            late = clk_u() < clk_slop ? clk_u() * 4.5 : clk_u() * 0.5; at = tr + late * 24000.0;
            if (at > now) { clk_rnd ^= 0x9E3779B9u; break; }   /* (not in yet: drawn again next block, the same way) */
            rt_when_v = (uint32_t)(uint64_t)at;
            M.midi(0xF8, 0, 0);
            if (++k >= pre + clk_npulse) break;
        }
        run_ms(1, 0);
    }
    for (i = h0; i < heard_n && nst < 256u; i++) {      /* each step: how far behind its pulse's true time */
        const heard_t *g = &heard_log[i % NHEARD_LOG];
        double at_ms = (double)(g->at - s0) * 1000.0 / 44100.0, base_ms = sim_ms - (double)(seq_samples - s0) * 1000.0 / 44100.0;
        if (g->t != 7u) continue;
        st[nst] = at_ms - (clk_true(t0, P, pre + 6u * nst) / 24000.0 - base_ms);
        nst++;
    }
    for (i = clk_skip; i < nst; i++) sum += st[i];     /* (the lag: from the steps after the first clk_skip) */
    *mean_ms = nst > clk_skip ? sum / (double)(nst - clk_skip) : 0.0;
    *jit_ms = 0.0;
    for (i = clk_skip; i < nst; i++) { double d = st[i] - *mean_ms; if (d < 0) d = -d; if (d > *jit_ms) *jit_ms = d; }
    *first_ms = nst ? st[0] - *mean_ms : 99.0;
    *steps = nst;
    M.midi(0xFC, 0, 0); run_ms(10, 0);
}
static uint8_t lk_cap[8192][3];
static double lk_cap_t[8192];
static uint32_t lk_cap_n;
static void h_midi_cap(uint32_t st, uint32_t d1, uint32_t d2)
{
    if (lk_cap_n < 8192u) { lk_cap[lk_cap_n][0] = (uint8_t)st; lk_cap[lk_cap_n][1] = (uint8_t)d1; lk_cap[lk_cap_n][2] = (uint8_t)d2; lk_cap_t[lk_cap_n++] = sim_ms * 24000.0; }
}
static struct {
    double theta, drift, ce0;                           /* far = here x (1 + drift) + theta */
    double load, fload, far_ph;                         /* how much of each block a render takes (here, there); its blocks */
    uint32_t poll;                                      /* stamped at TIMER5 (an ABI 4 BLUETOOTH), not as they came */
    uint32_t role, drop, tempo;                         /* 1 LEAD, 2 FOLLOW; nothing gets through */
    double next_time, start, pair;                      /* (far ticks) the next TIME; START; a pair's length */
    uint32_t win_min, win_n, dmin, dok, sched, running, next_pair;
    uint16_t rx[8]; uint32_t rxn;
    uint32_t got_start, got_anchor_n, played;           /* what came from here (when it leads, or asks) */
    double got_start_t, anchor_t[256];
} far;
static double here_t(void) { return sim_ms * 24000.0; }
static double far_of(double h) { return h * (1.0 + far.drift) + far.theta; }
static double here_of(double f) { return (f - far.theta) / (1.0 + far.drift); }
static uint32_t u32_of(double t) { return (uint32_t)(uint64_t)fmod(t, 4294967296.0); }
static double ce_after(double t) { return far.ce0 + ceil((t - far.ce0) / CE_T) * CE_T; }
#define BLK_T (256.0 * 24000000.0 / 44100.0)
static double lk_blk0;                                  /* (here: when this block's render began) */
static double busy_end(double t, double blk0, double load)   /* stamped as TIMER5 gets to it: not while a render runs */
{
    double in = fmod(t - blk0, BLK_T);
    if (in < 0.0) in += BLK_T;
    return in < load * BLK_T ? t - in + load * BLK_T : t;
}
static void far_out(uint32_t st, uint32_t d1, uint32_t d2)   /* the far one sends now */
{
    double at;
    if (far.drop || lk_in_n >= 8192u) return;
    at = ce_after(here_t() + 4800.0) + 12000.0;          /* (to the next event, the air, then the 2 kHz grid) */
    at = far.poll ? ceil(busy_end(at, lk_blk0, far.load) / 12000.0) * 12000.0 : at + 240.0;   /* (the BLE interrupt: 10 us) */
    lk_in[lk_in_n].at = at; lk_in[lk_in_n].st = (uint8_t)st; lk_in[lk_in_n].d1 = (uint8_t)d1; lk_in[lk_in_n].d2 = (uint8_t)d2; lk_in_n++;
}
static void far_pb(uint32_t w) { far_out(0xEFu, w & 127u, (w >> 7) & 127u); }
static void far_w32(uint32_t v) { far_pb(v & 0x3FFFu); far_pb((v >> 14) & 0x3FFFu); far_pb(v >> 28); }
static void far_commit(uint32_t type, uint32_t ok) { far_out(0xBFu, 102u, type | far.role << 3 | (ok ? 32u : 0u)); }
static uint32_t far_r32(uint32_t i) { return (uint32_t)far.rx[i] | (uint32_t)far.rx[i + 1u] << 14 | (uint32_t)far.rx[i + 2u] << 28; }
static void far_hears(double here_sent, const uint8_t *m)   /* one of ours reaches the far one */
{
    double arr;
    if (far.drop) return;
    arr = ce_after(here_sent + 4800.0) + 12000.0;
    arr = far.poll ? ceil(busy_end(far_of(arr), far.far_ph, far.fload) / 12000.0) * 12000.0 : far_of(arr) + 240.0;
    if (m[0] == 0xEFu) { if (far.rxn < 8u) far.rx[far.rxn] = (uint16_t)(m[1] | m[2] << 7); far.rxn++; return; }
    if (m[0] != 0xBFu || m[1] != 102u) return;
    switch (m[2] & 7u) {
    case 1:                                             /* TIME */
        if (far.rxn == 6u) {
            uint32_t d = u32_of(arr) - far_r32(0);
            if (!far.win_n || (int32_t)(d - far.win_min) < 0) far.win_min = d;
            if (++far.win_n >= 24u) { far.dmin = far.win_min; far.dok = 1u; far.win_n = 0; }
        }
        break;
    case 2: far.got_start = 1u; far.got_start_t = (double)far_r32(0); break;   /* START (we lead) */
    case 4: if (far.rxn == 4u && far.got_anchor_n < 256u) { far.anchor_t[far.rx[0] & 255u] = (double)far_r32(1); far.got_anchor_n++; } break;
    case 6: far.sched = 1u; far.played++; break;        /* PLAY, asked */
    default: break;
    }
    far.rxn = 0;
}
static void far_block(void)                             /* the far one, once a block */
{
    double f = far_of(here_t());
    if (f >= far.next_time) {                           /* its TIME */
        far.next_time = f + 81.0 * 24000.0;
        far_w32(u32_of(f)); far_w32(far.dmin); far_commit(1u, far.dok);
    }
    if (far.role != 1u) return;
    if (far.sched) {                                    /* START, 80 ms on */
        far.sched = 0; far.running = 1u; far.next_pair = 0;
        far.start = f + 80.0 * 24000.0;
        far_w32(u32_of(far.start)); far_pb(far.tempo); far_pb(0); far_pb(0);
        far_commit(2u, 0);
    }
    while (far.running && f >= far.start + (double)far.next_pair * far.pair) {   /* each pair's ANCHOR */
        far_pb(far.next_pair & 0x3FFFu); far_w32(u32_of(far.start + (double)far.next_pair * far.pair));
        far_commit(4u, 0);
        far.next_pair++;
    }
}
static void lk_run(double ms)                           /* both, for ms */
{
    double end = sim_ms + ms;
    while (sim_ms < end) {
        int32_t buf[FRAMES * 2u];
        uint32_t i;
        while (lk_in_r < lk_in_n && lk_in[lk_in_r].at <= here_t()) {   /* (in the main loop: what came in) */
            lk_when_v = u32_of(lk_in[lk_in_r].at);
            M.midi(lk_in[lk_in_r].st, lk_in[lk_in_r].d1, lk_in[lk_in_r].d2);
            lk_in_r++;
        }
        if (lk_in_r == lk_in_n) lk_in_r = lk_in_n = 0;
        lk_cap_n = 0;
        lk_blk0 = here_t();
        memset(buf, 0, sizeof buf);
        M.render(buf, FRAMES);
        for (i = 0; i < lk_cap_n; i++) far_hears(lk_cap_t[i], lk_cap[i]);
        far_block();
        sim_ms += FRAMES * 1000.0 / FS;
        M.draw(0);
    }
}
static double lk_worst(uint32_t from, uint32_t to)      /* our pairs against the far one's, the worst (ms) */
{
    double w = 0.0;
    uint32_t k;
    for (k = from; k < to; k++) {
        double t = here_of(far.start + (double)k * far.pair), e;
        uint32_t own = link_own(k);
        if (!own) return 999.0;
        e = (double)(int32_t)(own - u32_of(t)) / 24000.0;
        if (fabs(e) > w) w = fabs(e);
    }
    return w;
}
static void link_case(double drift, double theta, uint32_t tempo, double load, double fload, uint32_t poll, double ok_ms, const char *what)
{
    uint32_t k0;
    double w, wfree;
    memset(&far, 0, sizeof far);
    far.load = load; far.fload = fload; far.far_ph = 31337.0; far.poll = poll;
    far.drift = drift; far.theta = theta; far.ce0 = here_t() + 3333.0; far.role = 1u; far.tempo = tempo;
    far.pair = 2.0 * (2646000.0 / (double)tempo / 4.0) * (24000000.0 / 44100.0);   /* (its ticks: its sound's clock) */
    far.next_time = far_of(here_t());
    lk_in_n = lk_in_r = 0;
    seq_stop_now(); lk_run(50);
    midi_cfg.link = 2u; midi_cfg.nudge = 0; link_reset(); set.clock = 0; set.swing = 0; set.heartbeat = 0;
    lk_run(4000);                                       /* (the clocks first) */
    CHECK(link_state() == 3u && link_following(), "%s: LOCKED, following (%u)", what, link_state());
    CHECK(fabs((double)(int32_t)(link_offset() - u32_of(-theta)) / 24000.0) < 1.0 || drift != 0.0,
          "%s: the clocks' offset, within a ms (%.2f)", what, (double)(int32_t)(link_offset() - u32_of(-theta)) / 24000.0);
    seq_play();                                         /* (ours: it asks the far one) */
    lk_run(200);
    CHECK(far.played == 1u && far.running, "%s: PLAY here asks the leader, which starts", what);
    CHECK(set.tempo == tempo, "%s: the leader's tempo (%u)", what, set.tempo);
    lk_run(12000);
    k0 = (uint32_t)(4000.0 * 24000.0 / far.pair);       /* (from 4 s in) */
    w = lk_worst(k0, (uint32_t)(12000.0 * 24000.0 / far.pair) - 2u);
    CHECK(w < ok_ms, "%s: every pair within %.1f ms of the leader's, after 4 s (worst %.2f ms, drift learnt %d ppm)", what, ok_ms, w, link_drift_ppm());
    printf("LINK %s: worst %.2f ms, delay %.2f ms, drift %d ppm\n", what, w, link_delay_us() / 1000.0, link_drift_ppm());
    if (theta == 123456789.0) shot("glo-link-locked");
    far.drop = 1u; lk_run(3000);                        /* a gap */
    CHECK(link_state() == 5u, "%s: the link gone: FREE (%u)", what, link_state());
    k0 = (uint32_t)((here_of(far_of(here_t())) - here_of(far.start)) / (far.pair / (1.0 + far.drift))) - 2u;
    wfree = lk_worst(k0 - 8u, k0);
    CHECK(wfree < ok_ms + 0.5, "%s: 3 s without it: still within %.1f ms (%.2f)", what, ok_ms + 0.5, wfree);
    far.drop = 0; lk_run(8000);
    k0 = (uint32_t)((here_of(far_of(here_t())) - here_of(far.start)) / (far.pair / (1.0 + far.drift))) - 2u;
    w = lk_worst(k0 - 10u, k0);
    CHECK(link_state() == 3u && w < ok_ms, "%s: back, within %.1f ms again (%.2f, %u)", what, ok_ms, w, link_state());
    seq_stop_now(); lk_run(100);
}
static void link_test(void)
{
    uint32_t i, n;
    const hb_host_t keep = host;
    double t0;
    host.midi_out = h_midi_cap; host.midi_when = h_midi_when;
    seq_plain();
    home(); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO);   /* (GLO > LINK, to see it) */
    link_case(0.0, 123456789.0, 120u, 0.3, 0.3, 0, 1.0, "the same clocks");
    link_case(80e-6, 3.9e9, 120u, 0.3, 0.5, 0, 1.0, "80 ppm apart");
    link_case(-60e-6, 1.7e9, 111u, 0.4, 0.3, 0, 1.0, "111 BPM (its pulses beat with the radio's)");
    link_case(50e-6, 9.1e8, 133u, 0.85, 0.85, 0, 1.0, "both busy: 85 % of each block rendering");
    link_case(20e-6, 2.5e9, 97u, 0.9, 0.25, 0, 1.0, "this one busy (90 %), the other not (25 %)");
    link_case(20e-6, 2.5e9, 97u, 0.9, 0.25, 1, 3.0, "the same, an ABI 4 BLUETOOTH (stamped at TIMER5)");
    link_case(-20e-6, 1.1e9, 140u, 0.6, 0.3, 1, 1.5, "an ABI 4 BLUETOOTH, 60 % and 30 %");
    /* this one leading: START 80 ms on, its pairs where it said */
    memset(&far, 0, sizeof far);
    far.drift = 30e-6; far.theta = 2.2e9; far.ce0 = here_t() + 1111.0; far.role = 2u; far.next_time = far_of(here_t());
    midi_cfg.link = 1u; link_reset(); set.tempo = 128; lk_run(3000);
    t0 = here_t();
    seq_play(); lk_run(1600);
    CHECK(far.got_start && (uint32_t)(link_own(0) - u32_of(far.got_start_t) + 4u) <= 8u, "leading: START said for its first pair (%u %u)", link_own(0), u32_of(far.got_start_t));
    CHECK((double)(uint32_t)(link_own(0) - u32_of(t0)) / 24000.0 > 79.0 && (double)(uint32_t)(link_own(0) - u32_of(t0)) / 24000.0 < 90.0,
          "leading: 80 ms after PLAY (%.1f)", (double)(uint32_t)(link_own(0) - u32_of(t0)) / 24000.0);
    for (i = 1, n = 0; i < 6u; i++) { n += link_own(i) == u32_of(far.anchor_t[i]); if (getenv("LKDBG")) printf("pair %u own %u anchor %u\n", i, link_own(i), u32_of(far.anchor_t[i])); }
    CHECK(n == 5u && far.got_anchor_n >= 6u, "leading: each pair's ANCHOR where it played (%u of 5)", n);
    seq_stop_now(); lk_run(100);
    midi_cfg.link = 0; link_reset();
    host = keep;
}

static void write_test(void)                            /* writing a line: tap, the STEP page, step record, MIDI keys */
{
    uint32_t k, lit = 0, n;
    uint8_t keep[MAXSTEP];
    for (k = 0; k < MAXSTEP; k++) keep[k] = tracks[0].note[k];
    if (running) btn(HB_BTN_PLAY);
    set.view = VIEW_ROLL;                               /* (as a fresh set opens) */
    home(); btn(HB_BTN_SEQ);
    CHECK(ui_where() == (1u << 8 | 0u), "SEQ opens on the selected step's page");
    tap(WK[2]);                                         /* step 3 holds D#3: a tap selects it, keeps it */
    CHECK(tracks[0].note[2] == 51, "a tap on a note: selected, still there");
    enc(HB_ENC_KNOB1, 2);
    CHECK(tracks[0].note[2] == 53, "KNOB 1 on the STEP page: its note, no key held (%u)", tracks[0].note[2]);
    tap(WK[2]);
    CHECK(tracks[0].note[2] == REST, "a tap on the selected step: off");
    tap(WK[2]);
    CHECK(tracks[0].note[2] == 53, "and on again, with the last note (%u)", tracks[0].note[2]);
    shot("seq-roll");

    btn(HB_BTN_REC);                                    /* step record from step 3 */
    CHECK(leds[HB_BTN_REC] == 1, "REC in SEQ: step record");
    tap(WK[4]); tap(WK[5]);                             /* C4, D4 */
    btn(HB_BTN_SEL);                                    /* a rest */
    M.midi(0x90, 64, 90); run_ms(10, 0); M.midi(0x80, 64, 0); run_ms(10, 0);   /* E4, from MIDI */
    CHECK(tracks[0].note[2] == 60 && tracks[0].note[3] == 62 && tracks[0].note[4] == REST && tracks[0].note[5] == 64 && tracks[0].vel[5] == 90,
          "step record: C4 D4, a rest, E4 (from MIDI) (%u %u %u %u)", tracks[0].note[2], tracks[0].note[3], tracks[0].note[4], tracks[0].note[5]);
    shot("seq-step-record");
    btn(HB_BTN_REC);
    CHECK(leds[HB_BTN_REC] == 0, "REC again: done");
    tap(WK[7]);
    CHECK(tracks[0].note[7] <= 127u, "the white keys are steps again");

    M.midi(0x90, 53 + 9, 100); run_ms(10, 0); M.midi(0x80, 53 + 9, 0); run_ms(10, 0);   /* LOCAL OFF: key 9 comes back as MIDI */
    CHECK(tracks[0].note[5] == 64, "a MIDI note in SEQ (LOCAL OFF) acts as its key: step 6 selected (%u)", tracks[0].note[5]);
    M.midi(0x90, 53 + 9, 100); run_ms(10, 0); M.midi(0x80, 53 + 9, 0); run_ms(10, 0);
    CHECK(tracks[0].note[5] == REST, "again: off; the keys work as steps");

    btn(HB_BTN_ENV);                                    /* outside SEQ: the keys light the note playing */
    btn(HB_BTN_PLAY);
    for (n = 0; n < 200 && !lit; n++) {
        run_ms(10, 0);
        if (now_gate[0]) { int32_t kk = (int32_t)now_note[0] - 53; while (kk < 0) kk += 12; while (kk > 26) kk -= 12; lit = LK((uint32_t)kk) == 1; }
    }
    btn(HB_BTN_PLAY);
    CHECK(lit, "ENV: the key of track 1's note lights while it plays");

    btn(HB_BTN_GLO);                                    /* GLO: a plain set, then the demo again */
    enc(HB_ENC_PRESETS, 1);
    shot("glo-new-set");
    btn(HB_BTN_SEL);
    CHECK(route_count() == 0 && !tracks[1].rh[0].type && tracks[0].rh[0].type == R_STEPS, "GLO, PRESETS, SEL: a plain set");
    enc(HB_ENC_PRESETS, 2);
    btn(HB_BTN_SEL);
    CHECK(route_count() == 4 && tracks[1].rh[0].type == R_EUCLID, "and the demo set again");
    set.view = VIEW_BARS;
    for (k = 0; k < MAXSTEP; k++) tracks[0].note[k] = keep[k];
    seq_preview();
    home();
}

static uint32_t run_cap(double ms)                      /* render, and keep both channels (up to 40 s) */
{
    uint32_t n = 0;
    double end = sim_ms + ms;
    while (sim_ms < end) {
        int32_t buf[FRAMES * 2u];
        uint32_t i;
        memset(buf, 0, sizeof buf);
        M.render(buf, FRAMES);
        for (i = 0; i < FRAMES && n < 44100u * 40u; i++, n++) { cap_l[n] = (float)buf[2u * i]; cap_r[n] = (float)buf[2u * i + 1u]; }
        sim_ms += FRAMES * 1000.0 / FS;
        M.draw(0);
    }
    return n;
}
static double rms(const float *x, uint32_t from, uint32_t to)
{
    double e = 0.0;
    uint32_t i;
    for (i = from; i < to; i++) e += (double)x[i] * x[i];
    return to > from ? sqrt(e / (to - from)) : 0.0;
}
static double loop_diff(uint32_t n, uint32_t P)        /* the capture's last stretch against itself P earlier: 0, it repeats */
{
    double e = 0.0, a = 0.0;
    uint32_t i, from = n > 2u * P ? n - 2u * P : 0u;
    for (i = from; i + P < n; i++) { double d = (double)cap_l[i + P] - cap_l[i]; e += d * d; a += (double)cap_l[i] * cap_l[i]; }
    return a > 0.0 ? sqrt(e / a) : 1.0;
}
static void hit(uint32_t t)                             /* one note on track t, now (a twentieth of a second) */
{
    voice_note(t, 60, 110, 2205, 0, 0, 0);
}
static void fx_test(void)                               /* the shared effects: the echo's time and side, the reverb's tail, the chorus */
{
    uint8_t keep[X_N], mute[NTRACK];
    uint32_t i, k, n, first = 0;
    double a, b, c;
    hush();
    voice_init();                                       /* (the voices as at power-up: what they did before, forgotten) */
    if (running) btn(HB_BTN_PLAY);
    voice_all_off(); run_ms(3000, 0);
    memcpy(keep, fxs, sizeof keep);
    for (k = 0; k < NTRACK; k++) { mute[k] = tracks[k].mute; tracks[k].mute = 1; }
    sound_preset(tracks[7].snd, sound_preset_of("CHIP KICK"));
    tracks[7].snd[S_PAN] = 0;                           /* (the hit: left only) */
    tracks[7].snd[S_DELAY] = 127; tracks[7].snd[S_REVERB] = tracks[7].snd[S_CHORUS] = 0;
    set.tempo = 120;
    fx_defaults();
    fxs[X_DLEVEL] = 100; fxs[X_DTIME] = 5; fxs[X_DFEED] = 50; fxs[X_DWIDTH] = 100; fxs[X_WASH] = 0;   /* 1/8: a quarter second */
    fx_clear();
    hit(7);
    n = run_cap(1200);
    for (i = 0; i + 441u <= n; i += 441u) if (rms(cap_r, i, i + 441u) > 300.0) { first = i; break; }
    CHECK(first >= 21609u && first <= 23373u, "DELAY 1/8 at 120, WIDTH all the way: the echo's turn on the right at half a second (%.3f s)", first / 44100.0);
    CHECK(rms(cap_r, 0, 21000) < 1.0, "and nothing on the right before it (%.1f)", rms(cap_r, 0, 21000));
    a = rms(cap_l, 11025, 11025 + 2205);
    fxs[X_DWIDTH] = 0; voice_all_off(); run_ms(4000, 0); fx_clear();
    hit(7); n = run_cap(400);
    b = rms(cap_r, 11025, 11025 + 2205);
    CHECK(b > 300.0 && a > b * 1.5, "WIDTH 0: the first echo on both sides (%.0f %.0f)", a, b);
    fxs[X_DTIME] = 11; set.tempo = 60;                  /* 1/2 at 60: two seconds, folded to half, half again */
    voice_all_off(); run_ms(4000, 0);
    CHECK(fx_delay_time() > 0.49f && fx_delay_time() < 0.74f, "a time too long for the line folds to half (%.2f s)", fx_delay_time());
    set.tempo = 120;
    fxs[X_DTIME] = 8; set.tempo = 90; fxs[X_DWIDTH] = 0;   /* 1/4 at 90: two thirds of a second, the line's whole length */
    voice_all_off(); run_ms(4000, 0); fx_clear();
    hit(7); n = run_cap(1200);
    for (i = 0, first = 0; i + 441u <= n; i += 441u) if (i > 4410u && rms(cap_r, i, i + 441u) > 300.0) { first = i; break; }
    CHECK(fx_delay_time() > 0.66f && first >= 28224u && first <= 30429u, "DELAY 1/4 at 90: the echo at two thirds of a second, not folded (%.3f s)", first / 44100.0);
    set.tempo = 120;

    /* the reverb: a longer DECAY, a longer tail; FOREVER holds */
    tracks[7].snd[S_DELAY] = 0; tracks[7].snd[S_REVERB] = 127;
    fxs[X_RLEVEL] = 100; fxs[X_DLEVEL] = 0;
    fxs[X_RDECAY] = 20; voice_all_off(); run_ms(3000, 0); fx_clear();
    hit(7); n = run_cap(1500);
    a = rms(cap_r, 30870, 44100);
    fxs[X_RDECAY] = 60; voice_all_off(); run_ms(5000, 0); fx_clear();
    hit(7); n = run_cap(1500);
    b = rms(cap_r, 30870, 44100);
    CHECK(b > 30.0 && b > a * 4.0, "REVERB: DECAY 0.7 s, quiet a second on; 3.9 s, still there (%.1f %.1f)", a, b);
    CHECK(rms(cap_r, 0, 4410) > 30.0, "the reverb: on the right too, the hit left only");
    fxs[X_RDECAY] = 100;
    n = run_cap(2000);
    a = rms(cap_r, 0, 22050); c = rms(cap_r, 66150, 88200);
    hit(7); n = run_cap(3000);
    b = rms(cap_r, 0, 44100 * 3);
    CHECK(c > a * 0.7 && c > 20.0, "FOREVER: it holds (%.1f, then %.1f)", a, c);
    CHECK(b < c * 1.5, "and nothing new gets in (%.1f)", b);
    CHECK(!fx_idle(), "FOREVER: never idle");
    fxs[X_RDECAY] = 10; voice_all_off(); run_ms(4000, 0);
    CHECK(fx_idle(), "a short decay again: it falls silent");

    /* the chorus: two taps, so the right gets its own */
    tracks[7].snd[S_REVERB] = 0; tracks[7].snd[S_CHORUS] = 127;
    fxs[X_RLEVEL] = 0; fxs[X_CLEVEL] = 100;
    sound_preset(tracks[7].snd, sound_preset_of("PAD"));
    tracks[7].snd[S_PAN] = 0; tracks[7].snd[S_DELAY] = tracks[7].snd[S_REVERB] = 0; tracks[7].snd[S_CHORUS] = 127;
    voice_note(7, 60, 110, 30000, 0, 0, 0); n = run_cap(600);
    a = rms(cap_l, 8820, 26460); b = rms(cap_r, 8820, 26460);
    CHECK(b > 100.0 && b < a * 1.3, "CHORUS: the right hears its own tap, not the note (%.0f of %.0f)", b, a);   /* (the left:
                                                         * the note and its tap, which may cancel a little or add up) */

    /* GLO > EFFECTS, DELAY, REVERB, CHORUS */
    voice_all_off(); run_ms(3000, 0);
    fx_defaults();
    home(); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO);
    CHECK(ui_where() == (6u << 8 | 4u), "GLO, again (MIDI), again (LINK), again (the key), again: MIXER (%04X)", ui_where());
    mixer_test();
    btn(HB_BTN_GLO);
    CHECK(ui_where() == (6u << 8 | 5u), "again: EFFECTS (%04X)", ui_where());
    tracks[0].snd[S_DELAY] = 90; tracks[1].snd[S_REVERB] = 127; tracks[2].snd[S_CHORUS] = 60;
    shot("glo-effects");
    enc(HB_ENC_KNOB4, 30);
    CHECK(fxs[X_WASH] == 50, "KNOB 4: WASH (%u)", fxs[X_WASH]);
    btn(HB_BTN_GLO); shot("glo-delay");
    enc(HB_ENC_KNOB1, 1);
    CHECK(fxs[X_DTIME] == 8, "DELAY's TIME: 3/16 > 1/4 (%u)", fxs[X_DTIME]);
    enc(HB_ENC_KNOB1, 20);
    CHECK(fxs[X_DTIME] == 11, "to 1/2, no further");
    btn(HB_BTN_GLO); shot("glo-reverb");
    enc(HB_ENC_KNOB2, 100);
    CHECK(fxs[X_RDECAY] == 100, "REVERB's DECAY: up to FOREVER");
    shot("glo-reverb-forever");
    btn(HB_BTN_GLO); shot("glo-shimmer");
    CHECK(ui_where() == (6u << 8 | 8u), "then SHIMMER (%04X)", ui_where());
    btn(HB_BTN_GLO); shot("glo-chorus");
    btn(HB_BTN_GLO); shot("glo-stutter");
    CHECK(ui_where() == (6u << 8 | 10u), "then STUTTER, GRAINS gone (%04X)", ui_where());
    enc(HB_ENC_KNOB1, 4);
    CHECK(fxs[X_SLICE] == 4, "STUTTER's SLICE: to SHRINK (%u)", fxs[X_SLICE]);
    shot("glo-stutter-shrink");
    enc(HB_ENC_KNOB1, -4);
    btn(HB_BTN_GLO);
    CHECK(ui_where() == (6u << 8 | 11u), "then SKIN (%04X)", ui_where());
    btn(HB_BTN_GLO);
    CHECK(ui_where() == (6u << 8 | 12u), "then CONTROLS (%04X)", ui_where());
    btn(HB_BTN_GLO);
    CHECK(ui_where() == (6u << 8 | 0u), "and round to SETTINGS");
    {                                                   /* a section's button held: its pages; a white key goes there */
        uint32_t tempo = set.tempo;
        M.ui(HB_EV_BTN_DOWN | HB_BTN_GLO, 0); run_ms(500, 0);
        shot("glo-held");
        CHECK(ui_where() == (6u << 8 | 0u), "GLO held: still SETTINGS, its pages listed");
        {                                               /* its lights: a white key a page, SETTINGS bright; the sections */
            uint32_t i, np = 0, bad = 0;
            for (i = 0; i < 16u; i++) np += LK(WK[i]) != 0;
            for (i = 0; i < np; i++) bad += LK(WK[i]) != (i == 0u ? 1u : 2u);
            for (i = 0; i < 7u; i++) bad += LK(BK[i]) != (i == 6u ? 1u : 2u);
            for (i = 7u; i < 11u; i++) bad += LK(BK[i]) != 0;
            CHECK(np == 13u && !bad, "GLO held: 13 white keys lit (%u), SETTINGS bright; black keys 1-7 the sections, GLO bright (%u off)", np, bad);
        }
        key(11, 1); run_ms(10, 0); key(11, 0); run_ms(10, 0);
        M.ui(HB_EV_BTN_UP | HB_BTN_GLO, 0); run_ms(20, 0);
        CHECK(ui_where() == (6u << 8 | 6u), "white key 7: DELAY; let go: still there (%04X)", ui_where());
        CHECK(set.tempo == tempo, "the white key on the list: no tempo tapped");
        M.ui(HB_EV_BTN_DOWN | HB_BTN_GLO, 0); run_ms(500, 0); M.ui(HB_EV_BTN_UP | HB_BTN_GLO, 0); run_ms(20, 0);
        CHECK(ui_where() == (6u << 8 | 6u), "held, let go untouched: it stays (%04X)", ui_where());
        btn(HB_BTN_GLO);
        CHECK(ui_where() == (6u << 8 | 7u), "a tap: on to REVERB, as before (%04X)", ui_where());
        home();
        M.ui(HB_EV_BTN_DOWN | HB_BTN_ENV, 0); run_ms(500, 0);
        CHECK(ui_where() == (5u << 8 | 0u), "ENV held from HOME: in at once, its pages listed (%04X)", ui_where());
        shot("env-held");
        key(4, 1); run_ms(10, 0); key(4, 0); run_ms(10, 0);
        M.ui(HB_EV_BTN_UP | HB_BTN_ENV, 0); run_ms(20, 0);
        CHECK(ui_where() == (5u << 8 | 2u), "white key 3: ENV's third page (%04X)", ui_where());
        shot("env-strip");
        M.ui(HB_EV_BTN_DOWN | HB_BTN_ENV, 0); run_ms(500, 0);   /* held: a black key lists another section's pages */
        key(BK[6], 1); run_ms(10, 0); key(BK[6], 0); run_ms(10, 0);
        shot("list-glo-from-env");
        key(WK[6], 1); run_ms(10, 0); key(WK[6], 0); run_ms(10, 0);
        M.ui(HB_EV_BTN_UP | HB_BTN_ENV, 0); run_ms(20, 0);
        CHECK(ui_where() == (6u << 8 | 6u), "ENV held, black key 7 (GLO), white key 7: GLO > DELAY, from ENV (%04X)", ui_where());
        M.ui(HB_EV_BTN_DOWN | HB_BTN_GLO, 0); run_ms(500, 0);
        key(BK[0], 1); run_ms(10, 0); key(BK[0], 0); run_ms(10, 0);
        {                                               /* HOME's list from GLO: 10 white keys, none bright (not there) */
            uint32_t i, np = 0, br = 0;
            for (i = 0; i < 16u; i++) { np += LK(WK[i]) != 0; br += LK(WK[i]) == 1u; }
            CHECK(np == 10u && !br && LK(BK[0]) == 1u && LK(BK[6]) == 2u, "black key 1: HOME's 10 pages lit, none bright; HOME bright (%u, %u)", np, br);
        }
        key(WK[4], 1); run_ms(10, 0); key(WK[4], 0); run_ms(10, 0);
        M.ui(HB_EV_BTN_UP | HB_BTN_GLO, 0); run_ms(20, 0);
        CHECK(ui_where() == (0u << 8 | 4u), "GLO held, black key 1 (HOME), white key 5: HOME > SCENES (%04X)", ui_where());
        press(HB_BTN_GLO);
        CHECK(ui_where() == (6u << 8 | 6u), "GLO again, from HOME: where it was left, DELAY (%04X)", ui_where());
        press(HB_BTN_ENV);
        CHECK(ui_where() == (5u << 8 | 2u), "ENV: its third page, where it was left (%04X)", ui_where());
        press(HB_BTN_ENV);
        CHECK(ui_where() == (5u << 8 | 3u), "a tap there: on, as ever (%04X)", ui_where());
        press(HB_BTN_HOME); enc(HB_ENC_ALGORITHM, 1); press(HB_BTN_ENV);
        CHECK(ui_where() == (5u << 8 | 0u), "another track's ENV: its own, first page (%04X)", ui_where());
        press(HB_BTN_HOME); enc(HB_ENC_ALGORITHM, -1); press(HB_BTN_ENV);
        CHECK(ui_where() == (5u << 8 | 3u), "the first track's again: where it was left (%04X)", ui_where());
    }
    home();
    tracks[0].snd[S_DELAY] = 0; tracks[1].snd[S_REVERB] = 0; tracks[2].snd[S_CHORUS] = 0;
    memcpy(fxs, keep, sizeof keep);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = mute[k];
    clear_track(7);
    sound_preset(tracks[7].snd, sound_preset_of("PAD"));
    fx_clear();
}

static uint32_t changes(const uint8_t *n, uint32_t len) { uint32_t i, c = 0; for (i = 1; i < len; i++) c += n[i] != n[i - 1u]; return c; }
static void chain_test(void)                            /* EDIT > CHAIN: moving and copying modules; the shared knobs */
{
    uint8_t ntr0 = set.ntracks, kinds[16], notes[16], mute[NTRACK];
    uint32_t k, n, r, found = 0;
    uint16_t d0 = 0x1000u | 6u << 8 | 0u << 4 | 0u, d1 = 0x1000u | 6u << 8 | 1u << 4 | 0u;
    if (running) btn(HB_BTN_PLAY);
    set.ntracks = 8;
    for (k = 0; k < NTRACK; k++) mute[k] = tracks[k].mute;
    clear_track(6); clear_track(7);
    slot_type(6, KIND_RH, 0, R_EUCLID); slot_type(6, KIND_RH, 1, R_RANDOM);
    slot_type(6, KIND_PI, 0, P_STEPS); slot_type(6, KIND_FX, 0, F_SHIFT);
    for (k = 0; k < 16; k++) tracks[6].note[k] = 60;
    for (r = 0; r < NROUTE; r++) route_remove(r);
    CHECK(route_turn(1, d0, 40) >= 0, "a route to rhythm 1's PULSES");
    home(); enc(HB_ENC_ALGORITHM, -7); enc(HB_ENC_ALGORITHM, 6);
    btn(HB_BTN_EDIT);
    CHECK(ui_where() == (7u << 8), "track 7: the CHAIN");
    down(HB_BTN_SEL); enc(HB_ENC_SELECT, 1); up(HB_BTN_SEL);
    CHECK(tracks[6].rh[0].type == R_RANDOM && tracks[6].rh[1].type == R_EUCLID, "SEL + SELECT: EUCLID moves to rhythm 2 (%u %u)",
          tracks[6].rh[0].type, tracks[6].rh[1].type);
    for (r = 0; r < NROUTE; r++) found |= routes[r].src && routes[r].dest == d1;
    CHECK(found && !dest_routes(d0), "its modulation goes with it");
    down(HB_BTN_SEL); enc(HB_ENC_SELECT, 1); up(HB_BTN_SEL);
    CHECK(tracks[6].rh[2].type == R_EUCLID, "and on, to rhythm 3");
    down(HB_BTN_SEL); enc(HB_ENC_SELECT, 1); up(HB_BTN_SEL);
    CHECK(tracks[6].rh[2].type == R_EUCLID, "no further");
    down(HB_BTN_SEL); enc(HB_ENC_SELECT, -1); up(HB_BTN_SEL);
    CHECK(tracks[6].rh[1].type == R_EUCLID && tracks[6].rh[2].type == 0, "and back");
    down(HB_BTN_SEL); enc(HB_ENC_ALGORITHM, -1); up(HB_BTN_SEL);
    CHECK(tracks[6].rh[2].type == R_EUCLID, "SEL + ALGO left: a copy in the next empty slot, rhythm 3");
    down(HB_BTN_SEL); enc(HB_ENC_ALGORITHM, 1); up(HB_BTN_SEL);
    CHECK(tracks[7].rh[0].type == R_EUCLID && tracks[6].rh[1].type == R_EUCLID, "SEL + ALGO: a copy on track 8, rhythm 1");
    down(HB_BTN_SEL); enc(HB_ENC_ALGORITHM, -1); up(HB_BTN_SEL);
    CHECK(tracks[6].rh[2].type == R_EUCLID, "SEL + ALGO left, the stack full: nothing changes");
    {                                                   /* the CHAIN, SEL + PRESETS: the chosen module's DICE, as on EDIT */
        static track_t was;
        memcpy(&was, &tracks[6], sizeof was);
        down(HB_BTN_SEL); enc(HB_ENC_PRESETS, 1); up(HB_BTN_SEL);
        CHECK(memcmp(&was, &tracks[6], sizeof was), "CHAIN, SEL + PRESETS: the chosen module diced");
        down(HB_BTN_SEL); enc(HB_ENC_PRESETS, -1); up(HB_BTN_SEL);
        CHECK(!memcmp(was.rh, tracks[6].rh, sizeof was.rh), "CHAIN: and left, back");
    }
    shot("chain-moved");
    enc(HB_ENC_SELECT, 5);                              /* FX 1: SHIFT */
    enc(HB_ENC_KNOB1, -5);
    CHECK(slot_get(&tracks[6].fx[0], KIND_FX, 0) == 7, "CHAIN: the knobs turn the chosen module's (%d)", (int)slot_get(&tracks[6].fx[0], KIND_FX, 0));
    enc(HB_ENC_SELECT, -5);
    btn(HB_BTN_EDIT); enc(HB_ENC_SELECT, 2);
    CHECK(ui_where() == (2u << 8 | 2u), "EDIT, SELECT: past EUCLID's two pages of knobs, rhythm 2's FEEL (%04X)", ui_where());
    enc(HB_ENC_KNOB1, 20); enc(HB_ENC_KNOB2, 5); enc(HB_ENC_KNOB4, -25);
    CHECK((int8_t)tracks[6].xtra[1][XR_VELO] == 20 && tracks[6].xtra[1][XR_LENGTH] == 5 && tracks[6].xtra[1][XR_MISS] == 25,
          "FEEL: VELOCITY +20, LENGTH 200%%, CHANCE 75%%");
    shot("edit-feel");
    M.ui(HB_EV_BTN_DOWN | HB_BTN_EDIT, 0); run_ms(500, 0);   /* EDIT held: the module's pages; white key 1: its first */
    shot("edit-held");
    key(0, 1); run_ms(10, 0); key(0, 0); M.ui(HB_EV_BTN_UP | HB_BTN_EDIT, 0); run_ms(20, 0);
    CHECK(ui_where() == (2u << 8 | 0u), "EDIT held, white key 1: EUCLID's first page (%04X)", ui_where());
    M.ui(HB_EV_BTN_DOWN | HB_BTN_EDIT, 0); run_ms(500, 0); key(4, 1); run_ms(10, 0); key(4, 0);
    M.ui(HB_EV_BTN_UP | HB_BTN_EDIT, 0); run_ms(20, 0);
    CHECK(ui_where() == (2u << 8 | 2u), "white key 3: FEEL again (%04X)", ui_where());
    for (k = 0; k < 9 && ui_where() != (7u << 8); k++) btn(HB_BTN_EDIT);
    CHECK(k == 3, "EDIT on, past its last page (LINK, HOW): the CHAIN again (%u)", k);
    home();

    /* DICE on EDIT and FX: SEL + PRESETS rolls the chosen module's knobs (left: back), an empty slot gets a module at
     * random; only the chosen one (no marks); an FX's WHEN, EVERY and CHANCE too; notes and key kept */
    {
        uint8_t was[8], lo0, hi0;
        uint32_t i, bad = 0, wb = 0;
        clear_track(6);
        slot_type(6, KIND_RH, 0, R_RANDOM); slot_type(6, KIND_PI, 0, P_RANDOM); slot_type(6, KIND_FX, 0, F_RATCHET);
        tracks[6].fx[0].when = W_ON; tracks[6].fx[0].every = 4u; tracks[6].fx[0].chance = 50u;
        home(); enc(HB_ENC_ALGORITHM, -7); enc(HB_ENC_ALGORITHM, 6);
        btn(HB_BTN_EDIT); btn(HB_BTN_EDIT);
        CHECK(ui_where() >> 8 == 2u, "EDIT (%04X)", ui_where());
        tap(BK[0]);
        memcpy(was, tracks[6].rh[0].p, 8);
        down(HB_BTN_SEL); enc(HB_ENC_PRESETS, 1); up(HB_BTN_SEL);
        CHECK(tracks[6].rh[0].type == R_RANDOM && memcmp(was, tracks[6].rh[0].p, 8) && slot_get(&tracks[6].rh[0], KIND_RH, 0) >= 20
              && slot_get(&tracks[6].rh[0], KIND_RH, 0) <= 80, "SEL + PRESETS on EDIT: RANDOM's knobs rolled, DENSITY 20-80 (%d)",
              (int)slot_get(&tracks[6].rh[0], KIND_RH, 0));
        down(HB_BTN_SEL); enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, -1); enc(HB_ENC_PRESETS, -1); up(HB_BTN_SEL);
        CHECK(!memcmp(was, tracks[6].rh[0].p, 8), "left: back to as it was");
        tap(BK[1]);
        down(HB_BTN_SEL); enc(HB_ENC_PRESETS, 1); up(HB_BTN_SEL);
        CHECK(tracks[6].rh[1].type && tracks[6].rh[1].type != R_STEPS, "an empty slot: a module at random (%s)", slot_info(KIND_RH, tracks[6].rh[1].type)->name);
        lo0 = tracks[6].pi[0].p[0]; hi0 = tracks[6].pi[0].p[1];
        memcpy(was, tracks[6].rh[0].p, 8);
        down(HB_BTN_SEL); tap(BK[0]); tap(BK[5]); tap(BK[0]);
        for (i = 0; i < 40u; i++) enc(HB_ENC_PRESETS, 1);
        up(HB_BTN_SEL);
        CHECK(memcmp(was, tracks[6].rh[0].p, 8) && tracks[6].pi[0].type == P_RANDOM && tracks[6].pi[0].p[0] == lo0 && tracks[6].pi[0].p[1] == hi0,
              "SEL + a black key chooses (no marks): rhythm 1 rolled, pitch 1 as it was");
        down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
        CHECK(!memcmp(was, tracks[6].rh[0].p, 8), "SEL + OCT+: as before the first roll");
        down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
        btn(HB_BTN_FX); tap(BK[0]);
        down(HB_BTN_SEL);
        for (i = 0; i < 40u; i++) {
            const slot_t *f = &tracks[6].fx[0];
            enc(HB_ENC_PRESETS, 1);
            bad += f->type != F_RATCHET || f->when == W_FILL || f->chance < 30u || f->chance > 90u || !f->every || f->every > 8u;
            wb |= 1u << (f->when % 8u);
        }
        up(HB_BTN_SEL);
        CHECK(!bad && (wb & 0x17u) == 0x17u, "FX: RATCHET's WHEN (never FILL only), EVERY and CHANCE rolled too (%u off, %02X)", bad, wb);
        down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
        CHECK(tracks[6].fx[0].when == 0 && tracks[6].fx[0].chance == 50u, "SEL + OCT+: back to before the first roll (%u %u)",
              tracks[6].fx[0].when, tracks[6].fx[0].chance);
        home();
    }

    /* what they do: track 8 alone */
    for (k = 0; k < NTRACK; k++) tracks[k].mute = k != 7u;
    clear_track(7);
    slot_type(7, KIND_RH, 0, R_STEPS); slot_type(7, KIND_PI, 0, P_STEPS);
    tracks[7].dest = DEST_VOICE;
    for (k = 0; k < 16; k++) { tracks[7].note[k] = 60; tracks[7].vel[k] = 100; tracks[7].gate[k] = 8; }
    tracks[7].xtra[0][XR_VELO] = (uint8_t)(int8_t)-30; tracks[7].xtra[0][XR_LENGTH] = 6;
    btn(HB_BTN_PLAY);
    n = pass_kinds(7, kinds, notes);
    CHECK(n == 16 && last_vel[7] == 70 && last_gate[7] == 72, "FEEL: VELOCITY -30, LENGTH 300%%: 70, 3 steps (%u %u)", last_vel[7], last_gate[7]);
    tracks[7].xtra[0][XR_MISS] = 100;
    n = pass_kinds(7, kinds, notes);
    CHECK(n == 0, "CHANCE 0%%: none of its hits (%u)", n);
    tracks[7].xtra[0][XR_MISS] = 0;
    tracks[7].xtra[3][XP_OCTAVE] = 1;
    n = pass_kinds(7, kinds, notes);
    CHECK(notes[0] == 72 && disp[7][0].kind == K_CHANGED, "REGISTER: OCTAVE +1: C4 plays C5 (%u)", notes[0]);
    tracks[7].xtra[3][XP_OCTAVE] = 0;
    slot_type(7, KIND_PI, 0, P_RANDOM);
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 30); slot_set(&tracks[7].pi[0], KIND_PI, 1, 100);
    tracks[7].xtra[3][XP_RANGE] = 1;
    n = pass_kinds(7, kinds, notes);
    {
        uint32_t lo = 127, hi = 0;
        for (k = 0; k < 16; k++) { if (notes[k] < lo) lo = notes[k]; if (notes[k] > hi) hi = notes[k]; }
        CHECK(hi - lo <= 11u, "RANGE 1: random notes over 6 octaves, folded into one (%u..%u)", lo, hi);
    }
    tracks[7].xtra[3][XP_RANGE] = 0; tracks[7].xtra[3][XP_HOLD] = 3;
    n = pass_kinds(7, kinds, notes);
    CHECK(changes(notes, 16) <= 4u, "HOLD 4: a note for four hits (%u changes)", changes(notes, 16));
    tracks[7].xtra[3][XP_HOLD] = 0;
    slot_type(7, KIND_PI, 0, P_STEPS);
    slot_type(7, KIND_FX, 0, F_SHIFT);                  /* +12 */
    tracks[7].xtra[6][XF_STEPS] = FS_BEATS;
    n = pass_kinds(7, kinds, notes);
    for (k = 0, r = 0; k < 16; k++) r += (notes[k] == 72) == (k % 4u == 0u);
    CHECK(r == 16, "REACH: STEPS BEATS: SHIFT on steps 1, 5, 9, 13 only (%u of 16)", r);
    tracks[7].xtra[6][XF_STEPS] = FS_ALL; tracks[7].xtra[6][XF_SKIP] = 100;
    n = pass_kinds(7, kinds, notes);
    for (k = 0, r = 0; k < 16; k++) r += notes[k] == 60;
    CHECK(r == 16, "AMOUNT 0%%: it leaves every note (%u)", r);
    slot_type(7, KIND_RH, 0, R_RANDOM);                 /* RANDOM's BEATS: every beat, no 16th between */
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 50); slot_set(&tracks[7].rh[0], KIND_RH, 1, 0); slot_set(&tracks[7].rh[0], KIND_RH, 2, 100);
    for (k = 0, r = 0; k < 3; k++) {
        uint32_t st;
        n = pass_kinds(7, kinds, notes);
        for (st = 0; st < 16; st++) r += st % 4u == 0u ? !kinds[st] : st % 2u ? kinds[st] : 0u;
    }
    CHECK(r == 0, "RANDOM, BEATS 100%%: on every beat, never on the 16ths between (%u wrong)", r);
    btn(HB_BTN_PLAY);
    slot_type(7, KIND_FX, 0, 0);
    CHECK(!tracks[7].xtra[6][XF_SKIP], "an emptied slot: its shared knobs as new");
    for (r = 0; r < NROUTE; r++) route_remove(r);
    clear_track(6); clear_track(7);
    sound_preset(tracks[6].snd, sound_preset_of("STRINGS")); sound_preset(tracks[7].snd, sound_preset_of("PAD"));
    for (k = 0; k < NTRACK; k++) tracks[k].mute = mute[k];
    home(); enc(HB_ENC_ALGORITHM, -7);
    set.ntracks = ntr0;
    voice_all_off(); run_ms(3000, 0);
}

uint32_t voice_n_sounding(uint32_t *per_eng);
static void wav_out(const char *path, uint32_t n)      /* what run_cap kept, as a 16-bit stereo WAV */
{
    FILE *f = fopen(path, "wb");
    uint32_t i, v;
    if (!f) return;
    fwrite("RIFF", 1, 4, f); v = 36u + n * 4u; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    v = 16; fwrite(&v, 4, 1, f); v = 1u | 2u << 16; fwrite(&v, 4, 1, f); v = 44100; fwrite(&v, 4, 1, f);
    v = 44100u * 4u; fwrite(&v, 4, 1, f); v = 4u | 16u << 16; fwrite(&v, 4, 1, f);
    fwrite("data", 1, 4, f); v = n * 4u; fwrite(&v, 4, 1, f);
    for (i = 0; i < n; i++) {
        int16_t a = (int16_t)(cap_l[i] > 32767.0f ? 32767 : cap_l[i] < -32768.0f ? -32768 : cap_l[i]);
        int16_t b = (int16_t)(cap_r[i] > 32767.0f ? 32767 : cap_r[i] < -32768.0f ? -32768 : cap_r[i]);
        fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f);
    }
    fclose(f);
}
static int fx_in(uint32_t t, uint32_t type) { uint32_t k; for (k = 0; k < NFX; k++) if (tracks[t].fx[k].type == type) return 1; return 0; }
static void drumkit_test(void)                          /* the KITs: GENERATE's drums vary, PLAIN as it was, every drum heard and within bounds */
{
    static uint8_t ks[24][NS], kt[24][NS];
    struct oss_set set0 = set;
    static track_t was[NTRACK];
    uint32_t b, i, j, nk = 0, nd = 0, k, quiet = 0, loud = 0, apart = 0, n, again = 0;
    uint8_t q[NS];
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    set.ntracks = 8; gen.lock = 0; gen.style = GS_TECHNO; gen.complexity = 50;
    for (b = 0, n = KT_N; b < 24u; b++) {
        gen_build_all();
        again += tracks[7].snd[D_KIT] == n; n = tracks[7].snd[D_KIT];
        for (j = 0; j < nk && memcmp(ks[j], tracks[6].snd, NS); j++) ;
        if (j == nk) memcpy(ks[nk++], tracks[6].snd, NS);
        for (j = 0; j < nd && memcmp(kt[j], tracks[7].snd, NS); j++) ;
        if (j == nd) memcpy(kt[nd++], tracks[7].snd, NS);
        CHECK(tracks[6].snd[D_DRUM] == DR_KICK && tracks[7].snd[D_DRUM] == DR_KIT, "BEAT: a kick and a kit (%u %u)", tracks[6].snd[D_DRUM], tracks[7].snd[D_DRUM]);
    }
    CHECK(nk > 20u && nd > 20u, "24 builds: the kick's and the kit's sounds vary (%u, %u)", nk, nd);
    CHECK(!again, "and never the same KIT twice in a row (%u)", again);
    track_dice(7, 8u);
    CHECK(tracks[7].snd[D_DRUM] == DR_KIT && tracks[7].snd[D_KIT] < KT_N, "DICE's SOUND: a kit stays a kit");
    track_dice(6, 8u);
    CHECK(tracks[6].snd[D_DRUM] == DR_KICK, "and a kick a kick");
    sound_preset(q, sound_preset_of("KIT"));
    CHECK(q[D_KIT] == KT_PLAIN && q[D_DRUM] == DR_KIT, "KIT: PLAIN, as before");
    for (k = 0; k < NTRACK; k++) clear_track(k);
    for (k = 0; k < KT_N; k++) {                        /* each kit's twelve */
        double lv[12];
        for (i = 0; i < 12u; i++) {
            double r;
            voice_all_off(); run_ms(60, 0);
            sound_preset(tracks[0].snd, sound_preset_of("KIT")); tracks[0].snd[D_KIT] = (uint8_t)k; tracks[0].dest = DEST_VOICE;
            voice_note(0, 48u + i, 110, 2000, 0, 0, 0);
            n = run_cap(60);
            r = rms(cap_l, 0, n); lv[i] = r;
            quiet += r < 60.0; loud += r > 14000.0;
        }
        apart += fabs(lv[0] - lv[2]) > 0.5;
    }
    CHECK(!quiet && !loud, "every kit's twelve drums heard, none too loud (%u quiet, %u loud)", quiet, loud);
    CHECK(apart == KT_N, "and each kit's kick is not its snare");
    voice_all_off(); run_ms(300, 0);
    CHECK(sound_kind(sound_preset_of("909 KIT")) == PK_DRUMS && sound_order(sound_pos(sound_preset_of("909 KIT"))) == sound_preset_of("909 KIT"), "the kits: in PRESETS' list");
    memcpy(tracks, was, sizeof was); set = set0; gen_defaults(); seq_preview();
}

static void gen_test(void)                              /* HOME > GENERATE, ENDLESS, FREE; MAPS ALL */
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    uint8_t fx0[X_N];
    uint8_t ntr0 = set.ntracks, kinds[16], notes[16], before[MAXSTEP], key0 = set.key_root;
    uint32_t k, t, st, n, total, said, quiet = 0;
    track_t keep;
    if (running) btn(HB_BTN_PLAY);
    rnd_seed(0x9E3779B9u); urnd_seed(0x2545F491u);      /* (the same dice, the UI's too, whatever tests ran before) */
    memcpy(was, tracks, sizeof was); memcpy(fx0, fxs, sizeof fx0);
    /* MAPS ALL: a kit from one module */
    t8(R_MAPS, 0, 0);
    tracks[7].dest = DEST_VOICE;
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 60); slot_set(&tracks[7].rh[0], KIND_RH, 1, 40);
    slot_set(&tracks[7].rh[0], KIND_RH, 2, 3); slot_set(&tracks[7].rh[0], KIND_RH, 3, 80);
    btn(HB_BTN_PLAY);
    n = pass_kinds(7, kinds, notes);
    btn(HB_BTN_PLAY);
    {
        uint32_t kick = 0, snare = 0, hat = 0, other = 0;
        for (st = 0; st < 16; st++) if (kinds[st]) { if (notes[st] == 48) kick++; else if (notes[st] == 50) snare++; else if (notes[st] == 54) hat++; else other++; }
        CHECK(kick && snare && hat && !other, "MAPS, DRUM ALL: kick, snare and hat, each its kit note (%u %u %u %u)", kick, snare, hat, other);
    }
    clear_track(7);

    /* GENERATE: TECHNO, track 2 kept */
    set.ntracks = 4; gen_tracks = 4;
    home(); for (k = 0; k < 6; k++) btn(HB_BTN_HOME);
    CHECK(ui_where() == (0u << 8 | 6u), "HOME, six more: GENERATE (%04X)", ui_where());
    enc(HB_ENC_KNOB1, -9); enc(HB_ENC_KNOB1, 3);
    CHECK(gen.style == GS_TECHNO, "STYLE: TECHNO");
    tap(BK[1]);
    CHECK(gen.lock == 2u && LK(BK[1]) == 1 && LK(BK[0]) == 2, "black key 2: track 2 kept (lit)");
    memcpy(&keep, &tracks[1], sizeof keep);
    down(HB_BTN_SEL); up(HB_BTN_SEL);
    for (st = 0, k = 0, n = 0; st < MAXSTEP; st++)
        if (tracks[0].note[st] <= 127u) { n++; k += tracks[0].note[st] != quantize(tracks[0].note[st], set.key_root, set.mood); }
    CHECK(gen.part[0] == PART_BASS && tracks[0].snd[S_ENGINE] != E_DRUMS && stack_used(0, KIND_RH) && stack_used(0, KIND_PI) && n >= 4u && !k,
          "SEL: built; TECHNO's track 1: its bass, written, in the key (%u notes, %u outside)", n, k);
    CHECK(gen.part[2] == PART_KICK && gen.part[3] == PART_HAT && tracks[2].snd[S_ENGINE] == E_DRUMS && tracks[3].snd[S_ENGINE] == E_DRUMS,
          "BEAT SYNTH: tracks 3 and 4 a kick and a kit, the drums");
    {                                                   /* (saved and loaded: the drums as they were, heard) */
        uint8_t m0 = tracks[2].mute, m1 = tracks[3].mute, e2 = tracks[2].snd[S_PRESET];
        CHECK(seq_save() == 0 && seq_load() == 0 && tracks[2].snd[S_ENGINE] == E_DRUMS && tracks[3].snd[S_ENGINE] == E_DRUMS
              && tracks[2].mute == m0 && tracks[3].mute == m1 && tracks[2].snd[S_PRESET] == e2,
              "saved, loaded: the beat's drums kept, as they were");
    }
    CHECK(!memcmp(&keep, &tracks[1], sizeof keep), "track 2, kept: as it was");
    CHECK(set.key_root == key0, "a track kept: the key stays");
    shot("home-generate");
    btn(HB_BTN_PLAY);
    for (t = 0; t < 4; t++) voice_count[t] = 0;
    run_ms(8000, 0);
    CHECK(voice_count[0] > 8 && voice_count[2] > 2 && voice_count[3] > 1, "they play (%u %u %u)", voice_count[0], voice_count[2], voice_count[3]);
    btn(HB_BTN_PLAY);
    voice_all_off(); run_ms(200, 0);
    enc(HB_ENC_KNOB4, 9);
    CHECK(gen_tracks == 8u && set.ntracks == 4u, "TRACKS 8: asked for (%u), not before the build", gen_tracks);
    down(HB_BTN_SEL); up(HB_BTN_SEL);
    for (t = 0, k = 0; t < 8u; t++) k += stack_used(t, KIND_RH) != 0;
    CHECK(set.ntracks == 8u && k == 8u && gen.part[6] == PART_KICK && gen.part[7] == PART_HAT, "TRACKS 8: all of them filled (%u), the beat on the last two", k);
    enc(HB_ENC_KNOB4, -4);
    down(HB_BTN_SEL); up(HB_BTN_SEL);
    CHECK(set.ntracks == 4u && gen.part[2] == PART_KICK && gen.part[3] == PART_HAT, "TRACKS 4 again");
    tap(BK[1]);

    /* every style, eight tracks, three complexities: each plays */
    set.ntracks = 8;
    for (k = 0; k < GS_N * 3u; k++) {
        gen.style = (uint8_t)(k % GS_N); gen.complexity = (uint8_t)(k / GS_N * 50u); gen.density = (uint8_t)(k / GS_N * 50u);
        gen_build_all();
        if (gen.style == GS_AMBIENT) {                  /* AMBIENT: LANES on track 1 (8 loops), a pad on 2, the rest empty */
            uint32_t empty = 0, hl = 0, odd = 0, hold = 0, l, um;
            for (t = 2; t < 8; t++) empty += !stack_used(t, KIND_RH);
            for (l = 0; l < NLANE; l++) { odd += lanes[l].len % 2u == 1u || LANE_HELD(l); hold += LANE_HELD(l); }
            {                                           /* (each lane its own DRIFT, 0.1-1 %) */
                uint32_t seen = 0, ok = 1;
                for (l = 0; l < NLANE; l++) {
                    uint32_t m = drift_pct(lane_drift[l]);
                    ok &= m >= 2u && m <= 20u && !(seen >> m & 1u);
                    seen |= 1u << m;
                }
                if (!ok) { quiet++; printf("  AMBIENT: the lanes' DRIFT not each its own, 0.1-1 %%\n"); }
            }
            btn(HB_BTN_PLAY);
            for (t = 0; t < NSEQ; t++) voice_count[t] = 0;
            if (getenv("OSS_AMB_DEBUG")) {
                uint32_t pe[E_N] = {0}, mx = 0, sum = 0, j, e;
                for (l = 0; l < NLANE; l++) printf("  lane %u eng %u preset %s len %u div %u hold %u lvl %u\n", l, lanes[l].snd[S_ENGINE], lanes[l].snd[S_PRESET] ? sound_preset_name(preset_idx(lanes[l].snd[S_PRESET])) : "-", lanes[l].len, lanes[l].div, LANE_HELD(l), lanes[l].snd[S_LEVEL]);
                printf("  pad eng %u %s\n", tracks[1].snd[S_ENGINE], tracks[1].snd[S_PRESET] ? sound_preset_name(preset_idx(tracks[1].snd[S_PRESET])) : "-");
                btn(HB_BTN_PLAY);
                for (j = 0; j < 300; j++) { uint32_t c = voice_n_sounding(pe); run_ms(100, 0); sum += c; if (c > mx) mx = c; }
                btn(HB_BTN_PLAY);
                printf("  voices: max %u mean %u;", mx, sum / 300);
                for (e = 0; e < E_N; e++) printf(" e%u:%u", e, pe[e] / 300);
                printf("\n");
            }
            if (getenv("OSS_STYLE_WAV") && k / GS_N == 1u) {
                char path[128];
                snprintf(path, sizeof path, "%s/generate-AMBIENT.wav", getenv("OSS_STYLE_WAV"));
                wav_out(path, run_cap(30000));
            } else run_ms(16000, 0);
            btn(HB_BTN_PLAY);
            for (l = 0, um = 0; l < NLANE; l++) { hl += voice_count[NTRACK + l] > 0; um += !lanes[l].mute; }
            if (kit_track() != 0u || !stack_used(1, KIND_RH) || empty != 6u || hl < 3u || um != 5u || !voice_count[1] || odd != NLANE || hold != 1u) {
                quiet++;   /* (five lanes heard, the last three muted, to bring in; the drone and the texture slow) */
                printf("  AMBIENT: LANES on %u, pad %u, empty %u, lanes heard %u of %u, pad heard %u, odd %u, hold %u\n", kit_track(),
                       stack_used(1, KIND_RH), empty, hl, um, voice_count[1], odd, hold);
            }
            voice_all_off(); run_ms(200, 0);
            continue;
        }
        {
            uint32_t np = 6u, e = 0;                    /* (its 3, 4 or 5 by COMPLEX, then more) */
            for (t = 0, total = 0; t < 8; t++) { total += stack_used(t, KIND_RH) > 0; e += gen.part[t] >= PART_N && !stack_used(t, KIND_RH); }
            if ((total != np + 2u || e != 6u - np || gen.part[6] != PART_KICK || gen.part[7] != PART_HAT || kit_track() < NTRACK)
                && !(gen.style == GS_RANDOM && kit_track() == 0u && gen.part[1] == PART_PAD)) {   /* (RANDOM: AMBIENT, now and then) */
                quiet++;
                printf("  %s, COMPLEX %u: %u tracks (%u), %u empty, beat %u %u, LANES %u\n", STYLE_NAME[gen.style], gen.complexity, total,
                       np + 2u, e, gen.part[6], gen.part[7], kit_track());
            }
        }
        for (t = 0; t < 8; t++) voice_count[t] = 0;     /* (before PLAY: the first step counts, a slow pad's first chord) */
        btn(HB_BTN_PLAY);
        if (getenv("OSS_STYLE_WAV") && k / GS_N == 1u) {   /* (each style at COMPLEX 50, as a WAV to hear) */
            char path[128];
            snprintf(path, sizeof path, "%s/generate-%s.wav", getenv("OSS_STYLE_WAV"), STYLE_NAME[gen.style]);
            wav_out(path, run_cap(6000));
        } else run_ms(9000, 0);
        btn(HB_BTN_PLAY);
        for (t = 0, n = 0; t < 8; t++) n += voice_count[t] > 0 || tracks[t].mute;   /* (SONG OFF: the lines along with the hook wait, muted) */
        if (n + 1u < total) { quiet++; printf("  %s, COMPLEX %u: %u of %u heard\n", STYLE_NAME[gen.style], gen.complexity, n, total); }
        voice_all_off(); run_ms(200, 0);
    }
    CHECK(!quiet, "every style, simple to strange: six parts and the beat, heard; AMBIENT: LANES' loops, a pad (%u not)", quiet);
    {   /* the newer styles' world: their tempo and swing (not while following a clock); LO-FI's worn feel; DUB TECHNO's echoes */
        uint32_t w = 0, e = 0, bk = 0, tempo0;
        gen.complexity = 50; gen.density = 50; gen.lock = 0;
        gen.style = GS_LOFI; gen_build_all();
        for (t = 0; t < 8; t++) for (k = 0; k < NFX; k++) w += tracks[t].fx[k].type == F_WARP || tracks[t].fx[k].type == F_HUMAN;
        CHECK(set.tempo >= 70u && set.tempo <= 90u && set.swing >= 22u && set.swing <= 34u && w >= 3u,
              "LO-FI: 70-90 BPM, swung, played and worn (%u, %u%%, %u)", set.tempo, set.swing, w);
        gen.style = GS_DUBTECHNO; gen_build_all();
        for (t = 0; t < 8; t++) for (k = 0; k < NFX; k++) e += tracks[t].fx[k].type == F_ECHO;
        CHECK(set.tempo >= 116u && set.tempo <= 124u && e >= 2u && fxs[X_DFEED] >= 70u, "DUB TECHNO: 116-124, its chords in echoes (%u, %u)", set.tempo, e);
        gen.style = GS_BREAKS; gen_build_all();
        for (t = 0; t < 8; t++) for (k = 0; k < NRH; k++) bk += tracks[t].rh[k].type == R_BREAKS;
        CHECK(((set.tempo >= 128u && set.tempo <= 138u) || (set.tempo >= 170u && set.tempo <= 176u)) && bk >= 1u,
              "BREAKS: breakbeat or jungle tempo, the bass on the break's kick (%u, %u)", set.tempo, bk);
        {   /* every sound GENERATE asks for by name is one (none falls back to BASS) */
            static const char *const NM[] = {"REESE", "SUB", "JUNGLE PAD", "HALO", "KICK 909", "KICK 808", "KIT", "WANDER PAD", "HOVER", "DEEP SPACE"};
            extern uint32_t gen_rec_n(void);
            extern const char *gen_rec_sound(uint32_t i, uint32_t j);
            uint32_t q, j, miss = 0;
            const char *nm;
            for (q = 0; q < sizeof NM / sizeof NM[0]; q++) if (!sound_preset_of(NM[q])) { miss++; printf("  no sound %s\n", NM[q]); }
            for (q = 0; q < gen_rec_n(); q++)
                for (j = 0; j < 3u; j++) if ((nm = gen_rec_sound(q, j)) != 0 && !sound_preset_of(nm)) { miss++; printf("  no sound %s\n", nm); }
            CHECK(!miss, "every style's sounds, each a factory sound (%u not)", miss);
        }
        set.clock = 1; tempo0 = set.tempo;
        gen.style = GS_LOFI; gen_build_all();
        CHECK(set.tempo == tempo0, "following USB clock: GENERATE leaves the tempo (%u)", set.tempo);
        set.clock = 0; set.tempo = 120; set.swing = 0;
    }
    {                                                   /* SONG ON: GENERATE writes the sections too (scenes, the song) */
        static scene_t sk[NSCENE + 1u];
        static song_t sg[NSONG];
        uint32_t t, k, bo = 0, intro_ok = 1, brk_ok = 1, rest = 0, pr = 0, lk = 0, chg = 0, form = 1, lanes_ok = 1, ln, l;
        memcpy(sk, scenes, sizeof sk); memcpy(sg, song, sizeof sg);
        set.ntracks = 8; set.song_on = 0;
        gen.style = GS_TECHNO; gen.complexity = 60; gen.density = 50; gen.lock = 0;
        gen_build_all();
        CHECK(!memcmp(sk, scenes, sizeof sk) && !memcmp(sg, song, sizeof sg), "SONG OFF: GENERATE leaves the scenes and the song as they were");
        set.song_on = 1;
        gen_build_all();
        for (k = 0; k < NSONG && song[k].scene < NSCENE; k++) form &= song[k].bars >= 4u && song[k].bars <= 32u && song_end[k] < SE_N && scenes[song[k].scene].used;
        form &= k >= 5u && k < NSONG && (song[0].scene == SC_INTRO || song[0].scene == SC_BREAK) && scenes[SC_A].used && scenes[SC_B].used;
        CHECK(form, "SONG ON: a song of %u entries, each its bars and ENDING; its scenes kept", k);
        for (t = 0; t < 8u; t++) {
            uint32_t p = gen.part[t], ch = 0;
            if (MUT(SC_A, t) && !MUT(SC_B, t)) bo++;          /* (B's own) */
            if (!MUT(SC_A, t) && MUT(SC_B, t)) rest++;        /* (A's, resting in B) */
            if ((p == PART_KICK || p == PART_BASS) && !MUT(SC_INTRO, t)) intro_ok = 0;
            if ((p == PART_HAT || p == PART_PAD) && MUT(SC_INTRO, t)) intro_ok = 0;
            if ((p == PART_KICK || p == PART_HAT || p == PART_BASS) && !MUT(SC_BREAK, t)) brk_ok = 0;
            if (p == PART_BASS && SCB(SC_B, t)->lock == KY_CHORD && SCB(SC_A, t)->lock != KY_CHORD) lk++;
            if ((p == PART_STAB || p == PART_LEAD || p == PART_BELL) && !MUT(SC_A, t) && SND(SC_A, t)[S_PRESET] != SND(SC_B, t)[S_PRESET]) chg++;
            for (k = 0; k < NPI; k++)
                if (tracks[t].pi[k].type == P_CHORDS && SCB(SC_A, t)->p[NRH + k][0] == PG_WRITTEN) ch = SCB(SC_B, t)->p[NRH + k][0] != PG_WRITTEN;
            pr += ch;
        }
        CHECK(bo >= 1u && rest == 1u, "B: its own parts on the free tracks (%u), one of A's resting (%u)", bo, rest);
        CHECK(intro_ok && brk_ok, "INTRO: the kit and the pad, no kick, no bass; BREAK: no kick, no kit, no bass");
        CHECK(pr == 1u && lk == 1u && chg >= 1u, "B: the pad on other chords (%u), the bass on THE CHORD (%u), other sounds (%u)", pr, lk, chg);
        for (t = 0, k = 0; t < 8u; t++) k += tracks[t].mute != MUT(song[0].scene, t);
        CHECK(!k, "built: it starts at its first");
        home(); for (k = 0; k < 5u; k++) btn(HB_BTN_HOME);
        run_ms(100, 0); shot("home-song-gen");
        btn(HB_BTN_HOME); run_ms(100, 0); shot("home-generate-song");   /* (and on GENERATE, as before) */
        btn(HB_BTN_PLAY);
        run_ms((double)song[0].bars * 240000.0 / set.tempo + 300.0, 0);
        for (t = 0, k = 0; t < 8u; t++) k += tracks[t].mute != MUT(song[1].scene, t);
        CHECK(!k && song_at == 1u, "the INTRO's bars on: the second entry (%u, entry %u)", k, song_at + 1u);
        run_ms(3.0 * 240000.0 / set.tempo, 0);
        run_ms(10, 0); shot("home-generate-playing");
        for (k = 0; k < 9u; k++) btn(HB_BTN_HOME);     /* (round to SONG, and back to GENERATE) */
        run_ms(100, 0); shot("home-song-playing");
        btn(HB_BTN_HOME);
        {                                               /* GENERATE, EDIT: the chosen row's sound from the list; SONG ON, into
                                                         * every scene that had the old one (B's other stays); ENDLESS keeps it */
            uint32_t ts = NTRACK, op, bp, np, ok = 1, said = gen_n;
            for (t = 0; t < 8u && ts == NTRACK; t++) {
                uint32_t p = gen.part[t];
                if ((p == PART_STAB || p == PART_LEAD || p == PART_BELL) && !MUT(SC_A, t) && SND(SC_A, t)[S_PRESET] != SND(SC_B, t)[S_PRESET]) ts = t;
            }
            CHECK(ts < NTRACK, "a part with B's other sound to pick on");
            ts %= NTRACK;
            op = tracks[ts].snd[S_PRESET]; bp = SND(SC_B, ts)[S_PRESET];
            enc(HB_ENC_ALGORITHM, -7); enc(HB_ENC_ALGORITHM, (int32_t)ts);
            gen_mine = 0;
            btn(HB_BTN_EDIT); run_ms(50, 0); shot("home-generate-sound");
            enc(HB_ENC_PRESETS, 1); run_ms(400, 0);
            if (tracks[ts].snd[S_PRESET] == op) { enc(HB_ENC_PRESETS, -2); run_ms(400, 0); }
            btn(HB_BTN_EDIT); run_ms(50, 0);
            np = tracks[ts].snd[S_PRESET];
            CHECK(ui_where() == (0u << 8 | 6u) && np != op && gen_mine == 1u << ts, "EDIT on GENERATE: track %u's sound picked (%u, was %u), GENERATE again", ts + 1u, np, op);
            for (k = 0; k < NSCENE; k++) ok &= SND(k, ts)[S_PRESET] == np || SND(k, ts)[S_PRESET] != op;
            CHECK(ok && SND(SC_A, ts)[S_PRESET] == np && SND(SC_B, ts)[S_PRESET] == bp, "SONG ON: in A and wherever the old one was; B keeps its other");
            shot("home-generate-picked");
            gen.next = (uint8_t)ts; gen.endless = 1u;
            run_ms(5.0 * 240000.0 / set.tempo, 0);
            gen.endless = 0;
            CHECK(gen_n > said && gen.next != ts && tracks[ts].snd[S_PRESET] == np && SND(SC_A, ts)[S_PRESET] == np && SND(SC_B, ts)[S_PRESET] == bp,
                  "ENDLESS: track %u built again, the sound you picked kept, B its other", ts + 1u);
        }
        {                                               /* ENDLESS: a track built again goes into every scene */
            uint32_t said = gen_n, rt;
            gen.endless = 1u;
            run_ms(5.0 * 240000.0 / set.tempo, 0);
            gen.endless = 0;
            rt = (uint32_t)(gen_said[19] - '1') % 8u;
            for (k = 0, l = 0; k < NSCENE; k++) l += memcmp(SND(k, rt), tracks[rt].snd, NS) != 0;
            CHECK(gen_n > said && !l, "ENDLESS, the song on: track %u built again, its sound in every scene (%u not)", rt + 1u, l);
        }
        {                                               /* HOME > DICE: a black key rolls its track (notes, its modules'
                                                         * knobs, FX, sound); SONG ON into every scene; PRESETS left: back */
            static track_t before;
            uint32_t td = 0, kn = 0, sk_ok = 1, j;
            if (!stack_used(td, KIND_FX)) slot_type(td, KIND_FX, 0, F_ECHO);   /* (something for MODULES and FX to roll) */
            memcpy(&before, &tracks[td], sizeof before);
            home(); for (k = 0; k < 12u && ui_where() != 8u; k++) btn(HB_BTN_HOME);
            DICE_WHAT = 0; dice_snd = 0;
            enc(HB_ENC_KNOB4, 1);
            CHECK(ui_where() == 8u && dice_snd == 1u, "DICE: knob 4, SOUND on");
            tap(BK[td]);
            for (j = 0; j < NRH; j++) kn += memcmp(before.rh[j].p, tracks[td].rh[j].p, 8) != 0;
            for (j = 0; j < NPI; j++) kn += memcmp(before.pi[j].p, tracks[td].pi[j].p, 8) != 0;
            for (j = 0; j < NFX; j++) kn += memcmp(before.fx[j].p, tracks[td].fx[j].p, 8) != 0;
            for (k = 0; k < NSCENE; k++) if (scenes[k].used) sk_ok &= SND(k, td)[S_PRESET] == 0 && SND(k, td)[16] == tracks[td].snd[16];
            CHECK(memcmp(before.note, tracks[td].note, MAXSTEP) && kn >= 1u && tracks[td].snd[S_PRESET] == 0 && memcmp(before.snd, tracks[td].snd, NS),
                  "black key 1: track 1 rolled, its notes, %u modules' knobs, a new sound", kn);
            CHECK(sk_ok, "SONG ON: the rolled sound in every scene that had the old one");
            run_ms(50, 0); shot("home-dice-track");
            enc(HB_ENC_PRESETS, -1);
            CHECK(!memcmp(before.note, tracks[td].note, MAXSTEP) && !memcmp(before.snd, tracks[td].snd, NS) && !memcmp(before.rh, tracks[td].rh, sizeof before.rh),
                  "PRESETS left: track 1 as before the roll");
            btn(HB_BTN_SEQ);                            /* SEQ, SEL + PRESETS: the notes only (DICE's NOTES); left: back */
            down(HB_BTN_SEL); enc(HB_ENC_PRESETS, 1); up(HB_BTN_SEL);
            CHECK(memcmp(before.note, tracks[td].note, MAXSTEP) && !memcmp(before.snd, tracks[td].snd, NS), "SEQ, SEL + PRESETS: track 1's notes rolled, its sound kept");
            down(HB_BTN_SEL); enc(HB_ENC_PRESETS, -1); up(HB_BTN_SEL);
            CHECK(!memcmp(before.note, tracks[td].note, MAXSTEP), "SEL + PRESETS left: as before");
            enc(HB_ENC_KNOB4, -1);
            home(); for (k = 0; k < 12u && ui_where() != 6u; k++) btn(HB_BTN_HOME);   /* (GENERATE again, as before) */
        }
        btn(HB_BTN_PLAY);
        gen.style = GS_AMBIENT; gen_build_all();
        for (k = 0; k < NSCENE; k++) {
            static const uint8_t LN[NSCENE] = {0x03, 0x1F, 0x3D, 0xFF, 0xE7, 0x9A, 0xBD, 0x7F, 0xFF, 0x04, 0x05};
            ln = 0xFFu & ~(uint32_t)scenes[k].lmute;
            lanes_ok &= ln == LN[k];
        }
        CHECK(lanes_ok && kit_track() < NTRACK, "AMBIENT: the lanes in by section (2, 5, 8, the drone...)");
        CHECK(AUTO_DICE == 3u && gen_change == 3u && ui_where() == 6u, "AMBIENT: CHANGE, a lane's notes new every 16 bars (%04X)", ui_where());
        enc(HB_ENC_KNOB4, -1); run_ms(50, 0); shot("home-generate-ambient");
        CHECK(gen_change == 2u && AUTO_DICE == 2u, "GENERATE's knob 4 on AMBIENT: CHANGE, 8 bars, at once (%u %u)", gen_change, AUTO_DICE);
        enc(HB_ENC_KNOB4, 1);
        voice_all_off(); run_ms(200, 0);
        set.song_on = 0; gen.next = 0; gen_said[0] = 0;
        for (t = 0; t < NTRACK; t++) tracks[t].mute = 0;
        scene_free(); memcpy(song, sg, sizeof sg);
    }
    {                                                   /* (AMBIENT's LANES gone again: the kit's tests start from none) */
        uint32_t l, i;
        for (l = 0; l < NLANE; l++) {
            for (i = 0; i < NRH; i++) slot_type(NTRACK + l, KIND_RH, i, 0);
            for (i = 0; i < NPI; i++) slot_type(NTRACK + l, KIND_PI, i, 0);
            for (i = 0; i < NFX; i++) slot_type(NTRACK + l, KIND_FX, i, 0);
            for (i = 0; i < MAXSTEP; i++) { lanes[l].note[i] = REST; lanes[l].miss[i] = 0; lanes[l].late[i] = 0; lanes[l].flags[i] = 0; lanes[l].lockc[i] = lanes[l].lockd[i] = 0; }
            lanes[l].len = 16; lanes[l].div = 1; lanes[l].dest = DEST_BOTH; lanes[l].mute = 0;
        }
        kit_park();
    }

    {                                                   /* GENERATE's sounds vary: the same pick nudged (never its pitch or its
                                                         * list knobs), and now and then another of its kind */
        uint8_t first[NS] = {0};
        uint32_t b, other = 0, nudged = 0, pitch_bad = 0, same = 0, i, fm = sound_preset_of("FM BASS"), boom = sound_preset_of("BOOM BASS");
        gen.style = GS_TECHNO; gen.complexity = 50; gen.density = 50; set.ntracks = 4; gen.lock = 0;
        for (b = 0; b < 96u; b++) {
            uint8_t ref[NS];
            gen_build_all();
            if (preset_idx(tracks[0].snd[S_PRESET]) != fm && preset_idx(tracks[0].snd[S_PRESET]) != boom) { other++; continue; }
            memcpy(ref, tracks[0].snd, NS); sound_preset(ref, preset_idx(tracks[0].snd[S_PRESET]));
            for (i = 16u; i < NS; i++) {
                if (sound_is_list(ref[S_ENGINE], i) || ref[i] == tracks[0].snd[i]) continue;
                nudged++;
                if (ref[i] > tracks[0].snd[i] + 8u || tracks[0].snd[i] > ref[i] + 8u) pitch_bad++;
            }
            if (preset_idx(tracks[0].snd[S_PRESET]) == fm) { if (!first[S_PRESET]) memcpy(first, tracks[0].snd, NS); else same += !memcmp(first, tracks[0].snd, NS); }
        }
        CHECK(other >= 6u && other <= 45u && nudged > 0u && !pitch_bad && !same,
              "TECHNO's bass, 96 builds: %u another BASS of its kind, its picks nudged (%u knobs, none past 8; %u the same twice)", other, nudged, same);
    }

    /* ENDLESS: every 4 bars, one track again */
    gen.style = GS_TECHNO; gen.complexity = 50; gen.density = 50; set.ntracks = 4;
    gen_build_all();
    btn(HB_BTN_HOME); btn(HB_BTN_HOME); btn(HB_BTN_HOME);
    CHECK(ui_where() == (0u << 8 | 9u), "HOME again, three times (SECTIONS, DICE): MOVING");
    enc(HB_ENC_KNOB3, 1);
    CHECK(gen.endless == 1, "FREE's ENDLESS: every 4 bars");
    memcpy(before, tracks[2].note, sizeof before);
    said = gen_n;
    btn(HB_BTN_PLAY);
    run_ms(17000, 0);                                   /* (8 bars at 120) */
    btn(HB_BTN_PLAY);
    CHECK(gen_n >= said + 2u && gen.next >= 2u && gen.part[2] == PART_KICK && !memcmp(before, tracks[2].note, sizeof before), "ENDLESS: tracks built again, in turn, the kick steady (%u, next %u)",
          gen_n - said, gen.next);
    enc(HB_ENC_KNOB3, -1);

    /* FREE: SKIP, WRITE */
    clear_track(3);
    slot_type(3, KIND_RH, 0, R_STEPS); slot_type(3, KIND_PI, 0, P_STEPS);
    tracks[3].dest = DEST_VOICE;
    for (st = 0; st < 16; st++) tracks[3].note[st] = st % 4u ? REST : 60;
    gen.part[3] = PART_BELL;
    enc(HB_ENC_ALGORITHM, 3);
    enc(HB_ENC_KNOB1, 1);
    CHECK(gen.free[3] == FREE_SKIP && stack_used(3, KIND_RH) >= 2 && stack_used(3, KIND_PI) >= 2, "FREE SKIP: its stacks filled in the style");
    btn(HB_BTN_PLAY);
    for (quiet = 0, k = 0; quiet < 4u && !k; quiet++) {   /* (a TURING may sit a bar out: a few bars) */
        n = pass_kinds(3, kinds, notes);
        for (st = 0; st < 16; st++) k += kinds[st] && notes[st] != 60;
    }
    CHECK(k > 0, "and its steps sit out: other notes play (%u)", k);
    btn(HB_BTN_PLAY);
    enc(HB_ENC_KNOB1, 1);
    enc(HB_ENC_KNOB2, -9);
    CHECK(gen.free[3] == FREE_WRITE && gen.every[3] == 0, "FREE WRITE, EVERY 1 BAR");
    shot("home-free");
    memcpy(before, tracks[3].note, sizeof before);
    btn(HB_BTN_PLAY);
    run_ms(4500, 0);
    btn(HB_BTN_PLAY);
    CHECK(memcmp(before, tracks[3].note, 16), "WRITE: new steps, bar by bar");
    {                                                   /* MOVING: white key 6 holds WRITE still (its settings kept); again,
                                                         * moving; SEL: all of it; kept by a save */
        set.oracle_every = 1u;
        tap(WK[5]);
        CHECK(MV_STILL(MV_WRITE) && gen.free[3] == FREE_WRITE, "MOVING, white key 6: WRITE held still, still set to WRITE");
        shot("home-moving");
        memcpy(before, tracks[3].note, sizeof before);
        k = oracle_n;
        btn(HB_BTN_PLAY); run_ms(4500, 0); btn(HB_BTN_PLAY);
        CHECK(!memcmp(before, tracks[3].note, 16), "held still: the same steps after two bars");
        btn(HB_BTN_SEL);
        CHECK(mv_off == (1u << MV_N) - 1u, "SEL: all of it held still (%03X)", mv_off);
        shot("home-moving-still");
        for (st = 0; st < MAXSTEP; st++) before[st] = tracks[3].note[st];
        oracle_said[0] = 0;
        btn(HB_BTN_PLAY); run_ms(9000, 0); btn(HB_BTN_PLAY);
        CHECK(!memcmp(before, tracks[3].note, 16) && !oracle_said[0], "ORACLE (every 4 bars) and WRITE: nothing moved in four bars");
        mv_off = (uint16_t)(mv_off & ~(1u << MV_ORACLE));
        btn(HB_BTN_PLAY); run_ms(9000, 0); btn(HB_BTN_PLAY);
        CHECK(oracle_said[0] != 0, "ORACLE moving again: a card drawn (%s)", oracle_said);
        mv_off = (uint16_t)((1u << MV_N) - 1u);
        CHECK(seq_save() == 0 && seq_load() == 0 && mv_off == (1u << MV_N) - 1u && !seq_unsaved(1000000u), "saved and loaded: still held, nothing unsaved");
        set.tempo++;
        CHECK(seq_unsaved(2000000u), "a change: unsaved");
        set.tempo--;
        CHECK(!seq_unsaved(3000000u), "and back as saved: not");
        btn(HB_BTN_SEL);
        CHECK(mv_off == 0u, "SEL again: all of it moving");
        set.oracle_every = 0;
        (void)k;
    }
    for (st = 0, k = 0; st < 16; st++) k += tracks[3].note[st] <= 127u && tracks[3].note[st] != quantize(tracks[3].note[st], set.key_root, set.mood);
    CHECK(!k, "in the key (%u outside)", k);
    enc(HB_ENC_KNOB1, -2);
    CHECK(gen.free[3] == FREE_OFF, "FREE OFF");
    enc(HB_ENC_ALGORITHM, -3);
    home();
    for (t = 0; t < NTRACK; t++) gen.free[t] = FREE_OFF;
    gen.lock = 0;
    {                                                   /* COMPLEX ALL: the style's notes, chords and beat, 2-6 of any module a
                                                         * track, every one before any again */
        static uint8_t seen[3][128];
        uint32_t kind, j, b, missing = 0, few = 0, lost = 0, steps = 0;
        memset(seen, 0, sizeof seen);
        set.ntracks = 8;
        home(); for (k = 0; k < 12u && ui_where() != 6u; k++) btn(HB_BTN_HOME);
        gen.complexity = 99; gen.style = GS_TECHNO;
        enc(HB_ENC_KNOB2, 1); enc(HB_ENC_KNOB2, 1);
        CHECK(gen.complexity == 101u, "COMPLEX past 100: ALL (%u)", gen.complexity);
        enc(HB_ENC_KNOB2, 1);
        CHECK(gen.complexity == 101u, "no further");
        run_ms(50, 0); shot("home-generate-all");
        for (b = 0; b < 24u; b++) {
            gen.style = (uint8_t)(b % 3u == 2u ? GS_IDM : b % 3u ? GS_HOUSE : GS_TECHNO);   /* (AMBIENT's lanes: the LANES tests' own) */
            gen_build_all();
            for (t = 0; t < NTRACK; t++) {
                uint32_t m = 0, part = gen.part[t];
                if (t == kit_track() || part >= PART_N) continue;
                for (kind = KIND_RH; kind <= KIND_FX; kind++)
                    for (j = 0; j < stack_size(kind); j++) {
                        uint32_t ty = slot_of(t, kind, j)->type;
                        if (!ty) continue;
                        if (ty < 128u) seen[kind][ty] = 1u;
                        if (!(kind == KIND_RH && (ty == R_STEPS || ty == R_BREAKS)) && !(kind == KIND_PI && (ty == P_STEPS || ty == P_CHORDS || ty == P_BASSIST))) m++;
                        if (kind == KIND_RH && ty == R_STEPS) steps++;
                    }
                { uint32_t gen_dealt(uint32_t); few += gen_dealt(t) < 2u || gen_dealt(t) > 6u || m + 3u < gen_dealt(t); }   /* (CHORDS, BASSIST, BREAKS dealt: of the line's kinds) */
                lost += stack_used(t, KIND_RH) == 0u;
            }
            if (kit_track() < NTRACK)
                for (j = 0; j < NLANE; j++)
                    for (kind = KIND_RH; kind <= KIND_FX; kind++)
                        for (k = 0; k < stack_size(kind); k++) { uint32_t ty = slot_of(NTRACK + j, kind, k)->type; if (ty && ty < 128u) seen[kind][ty] = 1u; }
        }
        for (kind = KIND_RH; kind <= KIND_FX; kind++)
            for (j = 1; j < npick(kind); j++) {
                uint32_t ty = mod_at(kind, j);
                if ((kind == KIND_RH && (ty == R_STEPS || ty == R_THRESHOLD)) || (kind == KIND_PI && (ty == P_STEPS || ty == P_LISTEN || ty == P_MODULATOR))
                    || (kind == KIND_FX && (ty == F_CCOUT || ty == F_TRADE))) continue;
                if (!seen[kind][ty]) { if (missing < 4u) printf("  not dealt: %s\n", slot_info(kind, ty)->name); missing++; }
            }
        CHECK(!missing, "ALL: every module dealt over 24 builds (%u not)", missing);
        CHECK(!few, "ALL: 2-6 modules dealt on each track (%u tracks not)", few);
        CHECK(!lost && steps, "ALL: every track keeps a rhythm, the parts their written STEPS (%u)", lost);
        btn(HB_BTN_PLAY); run_ms(3000, 0); btn(HB_BTN_PLAY);
        CHECK(1, "ALL: plays");
        gen.complexity = 50;
    }
    (void)ntr0;
    voice_all_off(); run_ms(3000, 0);
    memcpy(tracks, was, sizeof was); memcpy(fxs, fx0, sizeof fx0);
    set = set0;
    gen_defaults();
    seq_preview();
}

static void pics_test(void)                             /* every module's picture, live (screen-pic-*.png) */
{
    uint8_t ntr0 = set.ntracks, mute[NTRACK];
    uint32_t k, ty;
    char nm[40];
    if (running) btn(HB_BTN_PLAY);
    set.ntracks = 8;
    for (k = 0; k < NTRACK; k++) { mute[k] = tracks[k].mute; tracks[k].mute = k != 7u && k != 0u; }
    home(); enc(HB_ENC_ALGORITHM, 7);
    for (ty = 1; ty < R_NTYPES; ty++) {
        const char *n = slot_info(KIND_RH, ty)->name;
        uint32_t i;
        t8(ty, P_RANDOM, 0);
        tracks[7].dest = DEST_VOICE;
        if (ty == R_FOLLOW || ty == R_CANON || ty == R_REPLY) slot_set(&tracks[7].rh[0], KIND_RH, 0, 0);
        if (ty == R_CANON) slot_set(&tracks[7].rh[0], KIND_RH, 1, 2);
        if (ty == R_MAPS) { slot_set(&tracks[7].rh[0], KIND_RH, 0, 70); slot_set(&tracks[7].rh[0], KIND_RH, 1, 35); slot_set(&tracks[7].rh[0], KIND_RH, 2, 3); }
        if (ty == R_TOMBOLA) slot_set(&tracks[7].rh[0], KIND_RH, 0, 3);
        btn(HB_BTN_EDIT); tap(BK[0]); btn(HB_BTN_EDIT);
        btn(HB_BTN_PLAY);
        run_ms(ty == R_CELLS || ty == R_LIFE ? 9000 : 2600, 0);
        for (i = 0, nm[0] = 0; n[i]; i++) nm[i] = (char)(n[i] >= 'A' && n[i] <= 'Z' ? n[i] + 32 : n[i]);
        nm[i] = 0;
        { char f[48]; snprintf(f, sizeof f, "pic-rh-%s", nm); shot(f); }
        if (ty == R_EUCLID) { enc(HB_ENC_KNOB1, 2); run_ms(60, 0); shot("pic-rh-euclid-hint"); }
        btn(HB_BTN_PLAY);
        CHECK(ui_where() == (2u << 8 | 0u), "%s: its first page, with its picture", n);
        home();
    }
    for (ty = 1; ty < P_NTYPES; ty++) {                 /* pitch */
        static const int8_t LINE[8] = {0, 3, 7, 10, 12, 7, 5, 3};
        const char *n = slot_info(KIND_PI, ty)->name;
        uint32_t i;
        t8(R_STEPS, ty, 0);
        tracks[7].dest = DEST_VOICE;
        for (i = 0; i < 16; i++) tracks[7].note[i] = (uint8_t)(i % 4u == 3u ? REST : 48 + LINE[i % 8u] + (i >= 8u ? 2 : 0));
        if (ty == P_FOLLOW || ty == P_CANON || ty == P_REPLY) { slot_set(&tracks[7].pi[0], KIND_PI, 0, 0); slot_set(&tracks[7].pi[0], KIND_PI, ty == P_FOLLOW ? 1 : 2, 7); }
        if (ty == P_TONNETZ) slot_set(&tracks[7].pi[0], KIND_PI, 1, 1);
        if (ty == P_CHAOS) slot_set(&tracks[7].pi[0], KIND_PI, 0, 60);
        btn(HB_BTN_EDIT); tap(BK[5]); btn(HB_BTN_EDIT);
        btn(HB_BTN_PLAY);
        run_ms(ty == P_TONNETZ || ty == P_CHAOS ? 6000 : 2600, 0);
        for (i = 0; n[i]; i++) nm[i] = (char)(n[i] >= 'A' && n[i] <= 'Z' ? n[i] + 32 : n[i]);
        nm[i] = 0;
        { char f[48]; snprintf(f, sizeof f, "pic-pi-%s", nm); shot(f); }
        if (ty == P_RANDOM) { enc(HB_ENC_KNOB4, -20); run_ms(60, 0); shot("pic-pi-random-hint"); }
        btn(HB_BTN_PLAY);
        CHECK(ui_where() == (2u << 8 | 0u), "%s: its first page, with its picture", n);
        home();
    }
    for (ty = 1; ty < F_NTYPES; ty++) {                 /* FX */
        static const int8_t LINE[8] = {0, 3, 7, 10, 12, 7, 5, 3};
        const char *n = slot_info(KIND_FX, ty)->name;
        uint32_t i;
        slot_t *f;
        t8(R_STEPS, P_STEPS, ty);
        tracks[7].dest = DEST_VOICE;
        for (i = 0; i < 16; i++) tracks[7].note[i] = (uint8_t)(i % 4u == 3u ? REST : 48 + LINE[i % 8u] + (i >= 8u ? 2 : 0));
        f = &tracks[7].fx[0];
        if (ty == F_RATCHET || ty == F_GRACE) slot_set(f, KIND_FX, 1, 100);
        if (ty == F_RATCHET) slot_set(f, KIND_FX, 0, 4);
        if (ty == F_PATH) slot_set(f, KIND_FX, 0, 1);
        if (ty == F_ROTATE) slot_set(f, KIND_FX, 0, 3);
        if (ty == F_GHOSTS) slot_set(f, KIND_FX, 0, 80);
        if (ty == F_CONNECT) slot_set(f, KIND_FX, 0, 90);
        if (ty == F_MERGE || ty == F_KEYED || ty == F_TIDES) slot_set(f, KIND_FX, 0, 0);
        if (ty == F_PHASE || ty == F_HUMAN || ty == F_WARP) { slot_set(f, KIND_FX, 0, 60); slot_set(f, KIND_FX, 1, 60); }
        btn(HB_BTN_EDIT); tap(BK[3]); btn(HB_BTN_EDIT);
        btn(HB_BTN_PLAY);
        run_ms(3000, 0);
        for (i = 0; n[i]; i++) nm[i] = (char)(n[i] >= 'A' && n[i] <= 'Z' ? n[i] + 32 : n[i]);
        nm[i] = 0;
        { char fn[48]; snprintf(fn, sizeof fn, "pic-fx-%s", nm); shot(fn); }
        btn(HB_BTN_PLAY);
        CHECK(ui_where() == (3u << 8 | 0u), "%s: its first page, with its picture (%04X)", n, ui_where());
        home();
    }
    t8(R_EUCLID, P_RANDOM, F_SHIFT);
    tracks[7].dest = DEST_VOICE;
    slot_type(7, KIND_RH, 1, R_RANDOM);
    btn(HB_BTN_PLAY); btn(HB_BTN_EDIT); tap(BK[0]); run_ms(2000, 0); shot("pic-chain"); btn(HB_BTN_PLAY);
    home(); enc(HB_ENC_ALGORITHM, -7);
    clear_track(7);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = mute[k];
    set.ntracks = ntr0;
    voice_all_off(); run_ms(2000, 0);
}

/* ---- the audit: what each module says it does, against what the voice is given ---- */
typedef struct { uint8_t n, p[16], v[16]; uint32_t at[16]; } hstep_t;
static hstep_t hs[MAXSTEP];
static uint8_t hseq[512], hseq_v[512];                  /* the pitches in the order they sounded */
static uint32_t hseq_n;
static disp_t dsnap[MAXSTEP];
static uint32_t next_pass = 0xFFFFFFFFu, next_from;
static uint32_t listen_at(uint32_t t, int cont)         /* a whole pass of track t, as its voice was given it: the next one */
{                                                        /* to begin, or (cont) the one after the last listened to */
    uint32_t p, from, i, total = 0;
    if (!running) btn(HB_BTN_PLAY);
    if (cont && seq_pass(t) == next_pass) { p = next_pass; from = next_from; }
    else {
        p = seq_pass(t);
        while (seq_pass(t) == p) run_ms(5, 0);
        p = seq_pass(t);
        from = heard_n;
    }
    while (seq_pass(t) == p) run_ms(5, 0);
    memcpy(dsnap, disp[t], sizeof dsnap);               /* (what the screen said, for this pass) */
    next_pass = seq_pass(t); next_from = heard_n;
    run_ms(500, 0);                                     /* (the late ones: echoes...) */
    memset(hs, 0, sizeof hs);
    hseq_n = 0;
    for (i = from; i != heard_n; i++) {
        const heard_t *g = &heard_log[i % NHEARD_LOG];
        hstep_t *h = &hs[g->st % MAXSTEP];
        if (g->t != t || g->pass != (uint16_t)p) continue;
        if (h->n < 16u) { h->p[h->n] = g->pitch; h->v[h->n] = g->vel; h->at[h->n] = g->at; h->n++; }
        if (hseq_n < 512u) { hseq_v[hseq_n] = g->vel; hseq[hseq_n++] = g->pitch; }
        total++;
    }
    return total;
}
static uint32_t listen(uint32_t t) { return listen_at(t, 0); }

/* the FX's new knobs, lot 1: CHANCE, PATH, SPEED, SHIFT, SCALE, ROTATE, MIRROR, HUMAN (each at its first: as before) */
static void fx_more_test(void)
{
    uint8_t seq[100], na[MAXSTEP], nb[MAXSTEP];
    uint32_t n, k, i, root = set.key_root, mood = set.mood;
    slot_t *f;
    set.key_root = 0; set.mood = 1;                     /* C major */

    f = fx8(F_CHANCE);                                  /* KEEP BEATS: none else */
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 3);
    btn(HB_BTN_PLAY);
    n = pass_kinds(7, 0, 0);
    CHECK(n == 4, "CHANCE 0 %%, KEEP BEATS: the four beats only (%u)", n);
    slot_set(f, KIND_FX, 0, 50); slot_set(f, KIND_FX, 1, 0); slot_set(f, KIND_FX, 2, 16);
    pass_kinds(7, na, 0); pass_kinds(7, nb, 0);
    CHECK(!memcmp(na, nb, 16), "LOCK 16: the same notes dropped pass after pass");
    btn(HB_BTN_PLAY);
    slot_set(f, KIND_FX, 0, 100); slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 3, 100);
    memcpy(nb, tracks[7].vel, 16);
    for (i = 0; i < 16u; i++) tracks[7].vel[i] = 1;
    btn(HB_BTN_PLAY);
    n = pass_kinds(7, 0, 0);
    CHECK(n == 0, "QUIET 100 %%, the notes as soft as can be: dropped first (%u)", n);
    btn(HB_BTN_PLAY);
    memcpy(tracks[7].vel, nb, 16);

    f = fx8(F_PATH);                                    /* START, LENGTH, LOCK */
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 5);
    play_order(seq, 3);
    CHECK(seq[1] == 5 && seq[2] == 6, "PATH FORWARD, START 5: from the 5th step (%u %u)", seq[1] + 1, seq[2] + 1);
    slot_set(f, KIND_FX, 1, 1); slot_set(f, KIND_FX, 2, 4);
    play_order(seq, 9);
    CHECK(seq[4] == 0 && seq[5] == 1 && seq[8] == 0, "LENGTH 4: the first 4, again and again (%u %u %u)", seq[4] + 1, seq[5] + 1, seq[8] + 1);
    slot_set(f, KIND_FX, 0, 3); slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 3, 16);
    {
        ctx_t c;
        memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];
        for (i = 0; i < 16u; i++) { c.pass = 1; na[i] = (uint8_t)fx_order(&c, f, i); c.pass = 9; nb[i] = (uint8_t)fx_order(&c, f, i); }
        k = !memcmp(na, nb, 16);
        for (i = 0, n = 0; i < 16u; i++) { c.pass = 17; n += fx_order(&c, f, i) != na[i]; }
        CHECK(k && n, "RANDOM, LOCK 16: the same order pass after pass, a new one after 16 (%u changed)", n);
    }

    f = fx8(F_SPEED);                                   /* DOUBLE: 16 notes a bar; FOR 1: 4 + 6; REVERSE: the odd ones */
    slot_set(f, KIND_FX, 0, 1);
    n = notes_in(1940);
    k = (slot_set(f, KIND_FX, 1, 1), notes_in(1940));
    CHECK(n == 16 && k == 10, "SPEED DOUBLE: 16 a bar; FOR 1 BEAT: the first beat's 4, then 6 (%u %u)", n, k);
    slot_set(f, KIND_FX, 1, 0); slot_set(f, KIND_FX, 3, 1);
    listen(7);
    btn(HB_BTN_PLAY);
    for (i = 1, n = 0; i < hseq_n; i++) n += hseq[i] == hseq[i - 1u] - 2u || (hseq[i - 1u] == 60 && hseq[i] == 74);
    CHECK(hseq_n >= 4u && n == hseq_n - 1u, "DOUBLE, REVERSE: from the end, down (%u of %u)", n, hseq_n);

    f = fx8(F_SHIFT);                                   /* IN KEY, OFFSET, ALTERNATE */
    slot_set(f, KIND_FX, 0, 2); slot_set(f, KIND_FX, 2, 1);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    CHECK(na[0] == 64 && na[2] == 65, "SHIFT +2 IN KEY: C to E, D to F (%u %u)", na[0], na[2]);
    btn(HB_BTN_PLAY);
    slot_set(f, KIND_FX, 0, 12); slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 1, 2); slot_set(f, KIND_FX, 3, 1);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    CHECK(na[0] == 60 && na[2] == 62, "EVERY 2, OFFSET 1: the odd steps only, not these (%u %u)", na[0], na[2]);
    btn(HB_BTN_PLAY);
    slot_set(f, KIND_FX, 3, 0); slot_set(f, KIND_FX, 4, 1);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    CHECK(na[0] == 72 && na[2] == 50, "ALTERNATE: up, then down (%u %u)", na[0], na[2]);
    btn(HB_BTN_PLAY);

    f = fx8(F_SCALE);                                   /* C MAJOR: F# G# A# (66 68 70) outside */
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 1);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    CHECK(na[6] == 65 && na[8] == 67 && na[10] == 69, "SCALE C MAJOR, NEAREST: down first (%u %u %u)", na[6], na[8], na[10]);
    slot_set(f, KIND_FX, 3, 1);
    pass_kinds(7, 0, na);
    CHECK(na[6] == 67 && na[8] == 69 && na[10] == 71, "ROUND UP (%u %u %u)", na[6], na[8], na[10]);
    slot_set(f, KIND_FX, 3, 0); slot_set(f, KIND_FX, 4, 1);
    n = pass_kinds(7, 0, na);
    CHECK(n == 5 && na[6] == REST, "OUTSIDE DROP: the three outside gone (%u)", n);
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 2, 100);
    pass_kinds(7, 0, na);
    CHECK(na[6] == 66 && na[8] == 68, "LEAVE 100 %%: all left as they are (%u %u)", na[6], na[8]);
    btn(HB_BTN_PLAY);

    f = fx8(F_ROTATE);                                  /* WITHIN 4; BACK 2; BOUNCE: its order, pass by pass */
    {
        ctx_t c;
        memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];
        slot_set(f, KIND_FX, 2, 4);
        CHECK(fx_order(&c, f, 0) == 3 && fx_order(&c, f, 1) == 0 && fx_order(&c, f, 4) == 7, "ROTATE BY 1 WITHIN 4: 4 1 2 3, 8 5 6 7");
        slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 1, 1); slot_set(f, KIND_FX, 3, 2);
        for (i = 0, k = 0; i < 6u; i++) { c.pass = i; k |= (fx_order(&c, f, 0) != (i % 2u ? 15u : 0u)) << i; }
        CHECK(!k, "EVERY PASS, BACK 2: on one, then from the start again (%X)", k);
        slot_set(f, KIND_FX, 0, 4); slot_set(f, KIND_FX, 3, 0); slot_set(f, KIND_FX, 4, 1);
        c.pass = 5;
        n = fx_order(&c, f, 0);
        slot_set(f, KIND_FX, 4, 0);
        k = fx_order(&c, f, 0);
        CHECK(n == 4 && k == 12, "BY 4, BOUNCE: the sixth pass turned back (step %u, not %u)", n + 1, k + 1);
        play_order(seq, 3);
    }

    f = fx8(F_MIRROR);                                  /* IN KEY; AXIS FROM; WHICH */
    slot_set(f, KIND_FX, 2, 1);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    CHECK(na[2] == 57, "MIRROR IN KEY: 62 -> 58, A# -> A in C major (%u)", na[2]);
    btn(HB_BTN_PLAY);
    slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 1, 70); slot_set(f, KIND_FX, 3, 1);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na); pass_kinds(7, 0, na);
    CHECK(na[2] == 58, "AXIS FROM FIRST: the pass's first note, C4 (%u)", na[2]);
    btn(HB_BTN_PLAY);
    set.key_root = 2; seq_preview();
    slot_set(f, KIND_FX, 1, 60); slot_set(f, KIND_FX, 3, 2);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    CHECK(na[2] == 62 && na[4] == 60, "AXIS FROM THE KEY: D, the nearest to C4 (%u %u)", na[2], na[4]);
    btn(HB_BTN_PLAY);
    set.key_root = 0;
    slot_set(f, KIND_FX, 3, 0); slot_set(f, KIND_FX, 4, 1);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    CHECK(na[2] == 62 && na[10] == 50, "WHICH LAST HALF: the first half as written (%u %u)", na[2], na[10]);
    btn(HB_BTN_PLAY);

    {                                                   /* HUMAN, note by note: ON TIME, LAID BACK, DRIFT, LENGTH */
        ctx_t c;
        notes_t nn;
        uint32_t late = 0, ontime = 0, most = 0, gates = 0;
        f = fx8(F_HUMAN);
        slot_set(f, KIND_FX, 0, 100); slot_set(f, KIND_FX, 4, 2); slot_set(f, KIND_FX, 5, 100);
        memset(&c, 0, sizeof c); c.t = 7; c.len = 16;
        for (i = 0; i < 40u; i++) {
            memset(&nn, 0, sizeof nn); nn.n = 1; nn.nt[0].pitch = 60; nn.nt[0].vel = 100; nn.nt[0].gate = 24;
            c.st = i % 16u;
            fx_note(&c, f, 0, &nn);
            if (c.st % 4u == 0u) ontime |= nn.nt[0].at; else if (nn.nt[0].at < 12u) late = 1;
        }
        CHECK(!ontime && !late, "HUMAN ON TIME BEATS: the beats on the grid; LAID BACK 100 %%: the rest a quarter step behind or more");
        slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 5, 0); slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 2, 100); slot_set(f, KIND_FX, 3, 100);
        for (i = 0; i < 200u; i++) {
            memset(&nn, 0, sizeof nn); nn.n = 1; nn.nt[0].pitch = 60; nn.nt[0].vel = 100; nn.nt[0].gate = 24;
            c.st = i % 16u;
            fx_note(&c, f, 0, &nn);
            if (nn.nt[0].at > most) most = nn.nt[0].at;
            gates |= nn.nt[0].gate != 24u;
        }
        CHECK(most > 2u && most <= 12u && gates, "DRIFT: the timing wanders, never past a quarter step (%u); LENGTH: uneven", most);
    }
    set.key_root = (uint8_t)root; set.mood = (uint8_t)mood;
    fx8(0);
}

/* the FX's new knobs, lot 2: GRACE, STRUM, SHUFFLE, CONNECT, DYNAMIC, KEYED, PHASE, XY */
static notes_t chord3(void)                             /* three notes at once: C E G */
{
    notes_t n;
    uint32_t i;
    memset(&n, 0, sizeof n);
    for (i = 0; i < 3u; i++) { n.nt[i].pitch = (uint8_t)(60u + 4u * i - (i == 2u)); n.nt[i].vel = 100; n.nt[i].gate = 12; }
    n.n = 3;
    return n;
}
static void fx_lot2_test(void)
{
    uint32_t n, k, i, d1, root = set.key_root, mood = set.mood;
    uint8_t na[MAXSTEP];
    slot_t *f;
    ctx_t c;
    notes_t q;
    set.key_root = 0; set.mood = 1;                     /* C major */
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];

    f = fx8(F_GRACE);                                   /* ON BEATS; SPACING; IN KEY; FROM LAST */
    slot_set(f, KIND_FX, 1, 100); slot_set(f, KIND_FX, 2, 2);
    n = notes_in(1940);
    CHECK(n == 12, "GRACE ON THE BEATS: 8 notes and 4 graces (%u)", n);
    slot_set(f, KIND_FX, 2, 0);
    listen(7); d1 = hs[0].at[1] - hs[0].at[0];
    slot_set(f, KIND_FX, 3, 6);
    listen(7); btn(HB_BTN_PLAY);
    CHECK(hs[0].n == 2 && hs[0].at[1] - hs[0].at[0] > d1, "SPACING 6: the flam wider (%u, not %u)", hs[0].at[1] - hs[0].at[0], d1);
    slot_set(f, KIND_FX, 3, 1); slot_set(f, KIND_FX, 0, 2); slot_set(f, KIND_FX, 4, 1);
    listen(7); listen_at(7, 1); btn(HB_BTN_PLAY);
    CHECK(hs[4].p[0] == 65, "ABOVE, IN KEY: over E, F (%u)", hs[4].p[0]);
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 5, 1);
    listen(7); listen_at(7, 1); btn(HB_BTN_PLAY);
    CHECK(hs[2].p[0] == 60, "FROM LAST: D's flam from the C before (%u)", hs[2].p[0]);

    f = fx8(F_STRUM);                                   /* FADE, CURVE, RING */
    slot_set(f, KIND_FX, 0, 4);
    q = chord3(); fx_note(&c, f, 0, &q);
    k = q.nt[2].at; n = q.nt[2].vel;
    slot_set(f, KIND_FX, 2, 60); slot_set(f, KIND_FX, 3, 2);
    q = chord3(); fx_note(&c, f, 0, &q);
    CHECK(k == 8 && n == 100 && q.nt[2].at == 8 && q.nt[1].at == 2 && q.nt[2].vel == 60, "STRUM SLOWER, FADE 60: 0 2 8, the last at 60 (%u %u, %u)", q.nt[1].at, q.nt[2].at, q.nt[2].vel);
    slot_set(f, KIND_FX, 4, 1);
    q = chord3(); fx_note(&c, f, 0, &q);
    CHECK(q.nt[0].gate == 20 && q.nt[2].gate == 12, "RING: the first held to the last's end (%u)", q.nt[0].gate);

    f = fx8(F_SHUFFLE);                                 /* PAIRS; KEEP THE BEATS; ALTERNATE; FROM */
    slot_set(f, KIND_FX, 2, 2);
    c.pass = 0;
    CHECK(fx_order(&c, f, 0) == 0 && fx_order(&c, f, 1) == 1 && fx_order(&c, f, 2) == 3 && fx_order(&c, f, 3) == 2, "SHUFFLE PAIRS, KEEP THE BEATS: 1 2 4 3");
    slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 3, 1); c.pass = 1;
    k = fx_order(&c, f, 2); c.pass = 2;
    CHECK(k == 2 && fx_order(&c, f, 2) == 3, "ALTERNATE: straight, then shuffled");
    slot_set(f, KIND_FX, 3, 0); slot_set(f, KIND_FX, 5, 9);
    CHECK(fx_order(&c, f, 2) == 2 && fx_order(&c, f, 10) == 11, "FROM 9: the first 8 in place");
    c.pass = 0;

    f = fx8(F_CONNECT);                                 /* two notes a pass, rests of 7: WHERE, LONGEST */
    for (i = 0; i < 16u; i++) tracks[7].note[i] = i % 8u ? REST : (uint8_t)(60u + i);
    slot_set(f, KIND_FX, 0, 100);
    n = notes_in(1940);
    slot_set(f, KIND_FX, 2, 1);
    k = (notes_in(1940), notes_in(1940));
    slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 4, 6);
    d1 = (notes_in(1940), notes_in(1940));
    CHECK(n == 16 && k == 4 && d1 == 2, "CONNECT: every rest; JUST BEFORE: one each; LONGEST 6: none in 7 (%u %u %u)", n, k, d1);

    f = fx8(F_DYNAMIC);                                 /* OVER 2; ALTERNATE; LENGTH */
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 2, 2);
    n = dyn_g(f, 15, 16, 0); k = dyn_g(f, 15, 16, 1);
    slot_set(f, KIND_FX, 2, 1); slot_set(f, KIND_FX, 4, 1);
    CHECK(n == 48 && k == 100 && dyn_g(f, 15, 16, 1) == 0, "DYNAMIC RISE OVER 2: halfway at the first's end; ALTERNATE: falling (%u %u)", n, k);
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 1, 100); slot_set(f, KIND_FX, 3, 1);
    q = chord3(); c.st = 8; fx_note(&c, f, 0, &q); c.st = 0;
    CHECK(q.nt[0].vel == 53 && q.nt[0].gate == 6, "LENGTH: softer and shorter (%u %u)", q.nt[0].vel, q.nt[0].gate);

    f = fx8(F_KEYED);                                   /* MOVES; OCTAVES; WHEN */
    slot_set(f, KIND_FX, 0, 0); last_pitch[0] = 71;
    q = chord3(); fx_note(&c, f, 0, &q); n = q.nt[0].pitch;
    slot_set(f, KIND_FX, 4, 1);
    q = chord3(); fx_note(&c, f, 0, &q); k = q.nt[0].pitch;
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 5, 1); last_pitch[0] = 48;
    q = chord3(); fx_note(&c, f, 0, &q);
    CHECK(n == 59 && k == 71 && q.nt[0].pitch == 48, "KEYED: to B the nearest way, UP, and with OCTAVES (%u %u %u)", n, k, q.nt[0].pitch);
    slot_set(f, KIND_FX, 5, 0); slot_set(f, KIND_FX, 2, 2); last_pitch[0] = 62;
    q = chord3(); fx_note(&c, f, 0, &q); last_pitch[0] = 65; c.pos = 5;
    q = chord3(); fx_note(&c, f, 0, &q); n = q.nt[0].pitch; c.pos = 16;
    q = chord3(); fx_note(&c, f, 0, &q); c.pos = 0;
    CHECK(n == 62 && q.nt[0].pitch == 65, "WHEN BAR: held till the bar, then moved (%u %u)", n, q.nt[0].pitch);

    f = fx8(F_PHASE);                                   /* ONE WAY; ON TIME */
    slot_set(f, KIND_FX, 0, 1); slot_set(f, KIND_FX, 1, 48); slot_set(f, KIND_FX, 2, 1);
    q = chord3(); c.st = 15; fx_note(&c, f, 0, &q); n = q.nt[0].at;
    slot_set(f, KIND_FX, 4, 2);
    q = chord3(); c.st = 4; fx_note(&c, f, 0, &q); c.st = 0;
    CHECK(n == 44 && q.nt[0].at == 0, "PHASE ONE WAY: later and later; ON TIME: the beats kept (%u %u)", n, q.nt[0].at);

    f = fx8(F_XY);                                      /* KNIGHT; FLIP; START; CYCLE */
    slot_set(f, KIND_FX, 1, 4);
    CHECK(fx_order(&c, f, 1) == 9 && fx_order(&c, f, 2) == 2, "XY KNIGHT: 1 10 3");
    slot_set(f, KIND_FX, 1, 0); slot_set(f, KIND_FX, 2, 1);
    n = fx_order(&c, f, 1);
    slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 4, 2);
    k = fx_order(&c, f, 1);
    slot_set(f, KIND_FX, 4, 1); slot_set(f, KIND_FX, 3, 1); c.pass = 1;
    d1 = fx_order(&c, f, 4); c.pass = 0;
    CHECK(n == 7 && k == 5 && d1 == 7, "COLUMNS FLIPPED ACROSS: 8; START 2: 6; CYCLE: the next pass a snake (%u %u %u)", n + 1, k + 1, d1 + 1);
    for (i = 0; i < 16u; i++) na[i] = 0;
    for (i = 0; i < 16u; i++) { c.pass = 2; na[fx_order(&c, f, i)]++; }
    for (i = 0, n = 0; i < 16u; i++) n += na[i] == 1u;
    CHECK(n == 16, "CYCLE to DIAGONAL: each step once (%u)", n);
    c.pass = 0;
    fx8(0);
    set.key_root = (uint8_t)root; set.mood = (uint8_t)mood;
}

/* the FX's new knobs, lot 3: GROOVE, JACKPOT, RATCHET, MERGE, TIDES, GHOSTS, HARMONY, FORM */
static notes_t one_note(uint32_t p)
{
    notes_t n;
    memset(&n, 0, sizeof n);
    n.nt[0].pitch = (uint8_t)p; n.nt[0].vel = 100; n.nt[0].gate = 12; n.n = 1;
    return n;
}
static void fx_lot3_test(void)
{
    uint32_t n, k, i, root = set.key_root, mood = set.mood, kn = key_now, mn = mood_now;
    uint8_t na[MAXSTEP], nb[MAXSTEP];
    slot_t *f;
    ctx_t c;
    notes_t q;
    set.key_root = 0; set.mood = 1; key_now = 0; mood_now = 1;   /* C major */
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7]; c.last = 64;

    f = fx8(F_GROOVE);                                  /* 54%: the second 16th later; SOFTER, SHORTER; RAMP; 8TH SWING */
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 2, 50); slot_set(f, KIND_FX, 3, 50);
    q = one_note(60); c.pos = 1; fx_note(&c, f, 0, &q);
    n = q.nt[0].at; k = q.nt[0].vel;
    CHECK(n == 4 && k == 50 && q.nt[0].gate == 6, "GROOVE 54%%, SOFTER, SHORTER: the late one (%u %u %u)", n, k, q.nt[0].gate);
    q = one_note(60); c.pos = 0; fx_note(&c, f, 0, &q);
    CHECK(q.nt[0].at == 0 && q.nt[0].vel == 100, "on the beat: as it was");
    slot_set(f, KIND_FX, 4, 1); q = one_note(60); c.pos = 1; fx_note(&c, f, 0, &q); n = q.nt[0].at;
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 0, 8); q = one_note(60); c.pos = 2; fx_note(&c, f, 0, &q); c.pos = 0;
    CHECK(n == 0 && q.nt[0].at == 12, "RAMP: straight at the start; 8TH SWING (%u %u)", n, q.nt[0].at);

    f = fx8(F_JACKPOT);                                 /* ODDS 100, LUCK 100: three alike; PRIZE AN OCTAVE; REELS NO PITCH */
    slot_set(f, KIND_FX, 1, 100); slot_set(f, KIND_FX, 3, 100); slot_set(f, KIND_FX, 5, 2);
    q = one_note(60); fx_note(&c, f, 0, &q);
    CHECK(q.n == 2 && q.nt[1].pitch == 72, "JACKPOT, LUCK 100: the jackpot, an octave (%u notes)", q.n);
    slot_set(f, KIND_FX, 2, 1);
    q = one_note(60); fx_note(&c, f, 0, &q);
    for (i = 0, k = 0; i < q.n; i++) k += q.nt[i].pitch != 60;
    CHECK(!k, "REELS NO PITCH: no jackpot, the pitch as it was");

    f = fx8(F_RATCHET);                                 /* PITCH +2; SPAN 2; IN KEY; ON THE BEATS */
    slot_set(f, KIND_FX, 1, 100); slot_set(f, KIND_FX, 3, 2);
    q = one_note(60); fx_note(&c, f, 0, &q);
    CHECK(q.n == 2 && q.nt[1].pitch == 62 && q.nt[1].at == 24, "RATCHET PITCH +2: 60 then 62 (%u)", q.nt[1].pitch);
    slot_set(f, KIND_FX, 5, 2); slot_set(f, KIND_FX, 3, 1); slot_set(f, KIND_FX, 6, 1);
    q = one_note(64); fx_note(&c, f, 0, &q);
    CHECK(q.nt[1].at == 48 && q.nt[1].pitch == 65, "SPAN 2: a step apart; IN KEY: E then F (%u %u)", q.nt[1].at, q.nt[1].pitch);
    slot_set(f, KIND_FX, 4, 2); c.st = 2;
    q = one_note(60); fx_note(&c, f, 0, &q); c.st = 0;
    CHECK(q.n == 1, "ON THE BEATS: not on step 3");

    f = fx8(F_MERGE);                                   /* LATER 1: step 5's; WHERE IN RESTS; IN KEY; SOFTER */
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 3, 1); slot_set(f, KIND_FX, 6, 50);
    for (i = 0; i < MAXSTEP; i++) disp[0][i].kind = K_NONE;   /* (track 1's last pass, as the previews hear it) */
    disp[0][4].kind = K_WRITTEN; disp[0][4].played = 64; disp[0][5].kind = K_WRITTEN; disp[0][5].played = 65;
    c.preview = 1; c.st = 5;
    q = one_note(60); fx_note(&c, f, 0, &q);
    n = q.n == 2 ? q.nt[1].pitch : 0; k = q.n == 2 ? q.nt[1].vel : 0;
    slot_set(f, KIND_FX, 4, 1);
    q = one_note(60); fx_note(&c, f, 0, &q);
    CHECK(n == 64 && k == 50 && q.n == 1, "MERGE LATER 1: the step before's E, softer; IN RESTS: not on a note (%u %u)", n, k);
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 3, 0); slot_set(f, KIND_FX, 1, 1); slot_set(f, KIND_FX, 5, 1);
    q = one_note(60); fx_note(&c, f, 0, &q);
    CHECK(q.n == 2 && q.nt[1].pitch == 65, "+1, IN KEY: F stays F (%u)", q.n == 2 ? q.nt[1].pitch : 0);

    f = fx8(F_TIDES);                                   /* track 1 quiet: softer; AGAINST: louder; LENGTH */
    slot_set(f, KIND_FX, 0, 0);
    for (i = 0; i < MAXSTEP; i++) disp[0][i].kind = K_NONE;
    q = one_note(60); fx_note(&c, f, 0, &q); n = q.nt[0].vel;
    slot_set(f, KIND_FX, 4, 1);
    q = one_note(60); fx_note(&c, f, 0, &q); k = q.nt[0].gate;
    slot_set(f, KIND_FX, 3, 1);
    q = one_note(60); fx_note(&c, f, 0, &q);
    CHECK(n == 40 && k == 4 && q.nt[0].vel == 100, "TIDES, the other quiet: 40; LENGTH shorter; AGAINST: full (%u %u %u)", n, k, q.nt[0].vel);
    c.preview = 0; c.st = 0;

    f = fx8(F_GHOSTS);                                  /* WHERE OFFBEATS; NOTE THE ROOT; LENGTH; DOUBLE */
    slot_set(f, KIND_FX, 0, 100); slot_set(f, KIND_FX, 3, 1); slot_set(f, KIND_FX, 4, 3); slot_set(f, KIND_FX, 5, 24); slot_set(f, KIND_FX, 6, 100);
    memset(&q, 0, sizeof q); c.st = 4; fx_note(&c, f, 0, &q); n = q.n;
    memset(&q, 0, sizeof q); c.st = 5; fx_note(&c, f, 0, &q); c.st = 0;
    CHECK(n == 0 && q.n == 2 && q.nt[0].pitch == 60 && q.nt[1].at == 24 && q.nt[0].gate == 18, "GHOSTS OFFBEATS: not on the beat; THE ROOT, twice (%u %u)", q.n, q.nt[0].pitch);

    f = fx8(F_HARMONY);                                 /* a third above, OCTAVE +1, LATER 3; ON THE BEATS; EVERY 2 */
    slot_set(f, KIND_FX, 4, 1); slot_set(f, KIND_FX, 6, 3);
    q = one_note(60); fx_note(&c, f, 0, &q);
    CHECK(q.n == 2 && q.nt[1].pitch == 76 && q.nt[1].at == 3, "HARMONY OCTAVE +1, LATER 3: E an octave up, later (%u %u)", q.nt[1].pitch, q.nt[1].at);
    slot_set(f, KIND_FX, 3, 2); c.st = 2;
    q = one_note(60); fx_note(&c, f, 0, &q); n = q.n; c.st = 0;
    slot_set(f, KIND_FX, 3, 0); slot_set(f, KIND_FX, 5, 2);
    for (i = 0, k = 0; i < 4u; i++) { q = one_note(60); fx_note(&c, f, 0, &q); k += q.n == 2u; }
    CHECK(n == 1 && k == 2, "ON THE BEATS: not on step 3; EVERY 2: two of four (%u)", k);

    f = fx8(F_FORM);                                    /* BARS 1, ABAB: B SHIFT +12; FILL */
    slot_set(f, KIND_FX, 0, 1); slot_set(f, KIND_FX, 1, 1); slot_set(f, KIND_FX, 4, 12);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na); pass_kinds(7, 0, nb);
    btn(HB_BTN_PLAY);
    CHECK((na[0] == 72 && nb[0] == 60) || (na[0] == 60 && nb[0] == 72), "FORM ABAB, B SHIFT +12: B an octave up (%u %u)", na[0], nb[0]);
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 5, 1);
    n = notes_in(1940);
    CHECK(n == 10, "FILL: the last beat's notes twice (%u)", n);
    fx8(0);
    set.key_root = (uint8_t)root; set.mood = (uint8_t)mood; key_now = (uint8_t)kn; mood_now = (uint8_t)mn;
}

/* lot 4: ERODE, WARP; the rhythms FOLLOW, CANON, REPLY, CELLS, ANT, EVOLVE */
static uint32_t rh8(ctx_t *c, uint32_t st) { c->st = st; return rh_run(c, &tracks[7].rh[0]).hit; }
static void lot4_test(void)
{
    uint32_t n, k, i, h0 = heard[0][eng_tick % NHEARD], v0 = heard_vel[0];
    uint8_t lv[6];
    slot_t *f;
    ctx_t c;
    notes_t q;
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];

    f = fx8(F_ERODE);                                   /* RATE 50, FLOOR 0: the levels pass by pass; HOLD 2 */
    slot_set(f, KIND_FX, 0, 50); slot_set(f, KIND_FX, 1, 0); slot_set(f, KIND_FX, 6, 2);
    for (i = 0; i < 6u; i++) { c.pass = i; slot_pass(&c, KIND_FX, f); lv[i] = f->bits[0]; }
    CHECK(lv[1] == 50 && lv[2] == 100 && lv[3] == 100 && lv[4] == 100 && lv[5] == 50, "ERODE HOLD 2: at the floor two passes more (%u %u %u %u %u)", lv[1], lv[2], lv[3], lv[4], lv[5]);
    c.pass = 0; f->bits[0] = 100; slot_set(f, KIND_FX, 3, 2);
    q = one_note(60); c.st = 4; fx_note(&c, f, 0, &q); n = q.n;
    q = one_note(60); c.st = 5; fx_note(&c, f, 0, &q);
    CHECK(n == 1 && q.n == 0, "KEEP THE BEATS: all worn away but the beats");
    slot_set(f, KIND_FX, 3, 0); slot_set(f, KIND_FX, 4, 2); slot_set(f, KIND_FX, 5, 1); f->bits[0] = 50;
    q = one_note(60); c.st = 15; fx_note(&c, f, 0, &q); n = q.n;
    q = one_note(60); c.st = 5; fx_note(&c, f, 0, &q); c.st = 0;
    CHECK(n == 0 && q.n == 1 && q.nt[0].vel == 61, "ORDER FROM THE END: the last step gone first; SOFTEN: the next ones softer (%u)", q.nt[0].vel);

    f = fx8(F_WARP);                                    /* nothing but STOPS 4 BARS: the 4th bar's last beat slows, fades, stops */
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 0); slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 6, 1);
    c.pass = 3; c.pos = 13; q = one_note(60); fx_note(&c, f, 0, &q); n = q.nt[0].at; k = q.nt[0].vel;
    c.pos = 15; q = one_note(60); fx_note(&c, f, 0, &q);
    CHECK(n == 8 && k == 67 && q.n == 0, "WARP STOPS: later, softer, then nothing (%u %u)", n, k);
    c.pass = 2; c.pos = 15; q = one_note(60); fx_note(&c, f, 0, &q); c.pass = 0; c.pos = 0;
    CHECK(q.n == 1 && q.nt[0].at == 0, "not in the 3rd bar");

    heard[0][eng_tick % NHEARD] = 60; heard_vel[0] = 50;   /* (track 1: a soft note now) */
    t8(R_FOLLOW, P_STEPS, 0); f = &tracks[7].rh[0];    /* VELOCITY; ONLY; SKIP; DROP */
    slot_set(f, KIND_RH, 0, 0);
    n = rh_run(&c, f).vel;
    slot_set(f, KIND_RH, 4, 1); k = rh_run(&c, f).vel;
    CHECK(rh8(&c, 0) && n == 50 && k == 100, "FOLLOW: as loud as it, or its OWN (%u %u)", n, k);
    slot_set(f, KIND_RH, 3, 2);
    n = rh8(&c, 0);
    slot_set(f, KIND_RH, 3, 0); slot_set(f, KIND_RH, 5, 2);
    for (i = 0, k = 0; i < 4u; i++) k += rh8(&c, 0);
    slot_set(f, KIND_RH, 5, 1); slot_set(f, KIND_RH, 2, 100);
    CHECK(!n && k == 2 && !rh8(&c, 0), "ONLY LOUD: not a soft one; SKIP 2: every other; DROP 100: none (%u)", k);

    t8(R_CANON, P_STEPS, 0); f = &tracks[7].rh[0];     /* DELAY 8: what it played 8 16ths ago; MODE AGAINST; SOFTER */
    slot_set(f, KIND_RH, 0, 0); slot_set(f, KIND_RH, 1, 8); slot_set(f, KIND_RH, 5, 50);
    heard[0][(eng_tick + NHEARD - 8u) % NHEARD] = 62;
    n = rh8(&c, 0); k = rh_run(&c, f).vel;
    slot_set(f, KIND_RH, 2, 1);
    CHECK(n && k == 50 && !rh8(&c, 0), "CANON: 8 later, softer; AGAINST: not then (%u)", k);

    t8(R_REPLY, P_STEPS, 0); f = &tracks[7].rh[0];     /* BACK 1 BEAT, OFFSET 4: 8 ago; WHERE ALWAYS */
    slot_set(f, KIND_RH, 0, 0); slot_set(f, KIND_RH, 1, 0); slot_set(f, KIND_RH, 4, 4);
    n = rh8(&c, 0);
    slot_set(f, KIND_RH, 3, 1);
    CHECK(!n && rh8(&c, 0), "REPLY: not while it plays; ALWAYS: then too");
    heard[0][eng_tick % NHEARD] = (uint8_t)h0; heard_vel[0] = (uint8_t)v0; heard[0][(eng_tick + NHEARD - 8u) % NHEARD] = REST;

    t8(R_CELLS, P_STEPS, 0); f = &tracks[7].rh[0];     /* RULE 90 from one cell; EVERY 2; RESEED 4; INVERT; MIRROR */
    slot_set(f, KIND_RH, 2, 2);
    c.pass = 1; slot_pass(&c, KIND_RH, f); n = rh8(&c, 8);
    c.pass = 2; slot_pass(&c, KIND_RH, f);
    CHECK(n && !rh8(&c, 8) && rh8(&c, 7) && rh8(&c, 9), "CELLS EVERY 2: still one cell, then rule 90's two");
    slot_set(f, KIND_RH, 4, 1); n = rh8(&c, 8);
    slot_set(f, KIND_RH, 4, 0); slot_set(f, KIND_RH, 5, 1); k = rh8(&c, 6);
    slot_set(f, KIND_RH, 5, 0); slot_set(f, KIND_RH, 3, 4);
    c.pass = 4; slot_pass(&c, KIND_RH, f); c.pass = 0;
    CHECK(n && k && rh8(&c, 8) && !rh8(&c, 7), "INVERT: the dead one plays; MIRROR: 7 read at 6; RESEED 4: the one cell again");

    t8(R_ANT, P_STEPS, 0); f = &tracks[7].rh[0];       /* ANTS 2; PLAYS ON; ROW; RULE LLR */
    for (i = 0; i < 3u; i++) rh8(&c, i);
    for (i = 0, n = 0; i < 128u; i++) n += (uint32_t)bit(f, i);
    t8(R_ANT, P_STEPS, 0); f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 2, 2);
    for (i = 0; i < 3u; i++) rh8(&c, i);
    for (i = 0, k = 0; i < 128u; i++) k += (uint32_t)bit(f, i);
    CHECK(n == 3 && k == 6, "ANT: three cells lit; ANTS 2: six (%u %u)", n, k);
    t8(R_ANT, P_STEPS, 0); f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 3, 1); n = rh8(&c, 0);
    slot_set(f, KIND_RH, 3, 2); k = rh8(&c, 0);
    slot_set(f, KIND_RH, 3, 0); slot_set(f, KIND_RH, 4, 1);
    CHECK(!n && k && !rh8(&c, 0), "PLAYS ON DARKENS: not on a white grid; BOTH: every step; ROW 1: not where it is");
    t8(R_ANT, P_STEPS, 0); f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 5, 1); rh8(&c, 0);
    CHECK(f->notes[0] == 7, "RULE LLR: its first turn left (%u)", f->notes[0]);

    t8(R_EVOLVE, P_STEPS, 0); f = &tracks[7].rh[0];    /* THE ONE; RESTART */
    for (i = 0; i < 16u; i++) f->bits[i] = 0;
    n = rh8(&c, 0);
    slot_set(f, KIND_RH, 5, 1); k = rh8(&c, 0);
    slot_set(f, KIND_RH, 3, 4); c.pass = 4; c.len = 64; slot_pass(&c, KIND_RH, f); c.pass = 0; c.len = 16;
    for (i = 0, q.n = 0; i < 8u; i++) q.n += f->bits[i] != 0;
    CHECK(!n && k && q.n, "EVOLVE THE ONE: the first step always; RESTART: a fresh pattern");
    fx8(0);
}

/* lot 5: the rhythms SHADOW, RANDOM, TURING, LIFE, TOMBOLA, CLAVE; the pitches FOLLOW, MARKOV */
static void put_cell(slot_t *f, uint32_t r, uint32_t col) { uint32_t i = r * 16u + col; f->bits[i >> 3] |= (uint8_t)(1u << (i & 7u)); }
static void lot5_test(void)
{
    uint32_t n, k, i, t0 = eng_tick;
    uint8_t run0 = running, was[16];
    slot_t *f;
    ctx_t c;
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];

    t8(R_SHADOW, P_STEPS, 0); f = &tracks[7].rh[0];    /* a key at 200000 and one at 200017: a bar later */
    running = 1; eng_tick = 200000u; shadow_add(60); eng_tick = 200017u; shadow_add(62); running = 0;
    eng_tick = 200016u; n = rh8(&c, 0);
    slot_set(f, KIND_RH, 4, 2); eng_tick = 200018u; k = rh8(&c, 2);
    CHECK(n && k, "SHADOW: a bar later; OFFSET 2: two steps after that");
    slot_set(f, KIND_RH, 4, 0); slot_set(f, KIND_RH, 2, 1); eng_tick = 200032u; n = rh8(&c, 0); eng_tick = 200033u; k = rh8(&c, 1);
    CHECK(n && !k, "QUANTIZE 8THS: the odd one on the 8th before it");
    slot_set(f, KIND_RH, 2, 0); slot_set(f, KIND_RH, 5, 1); eng_tick = 200031u; n = rh8(&c, 15); eng_tick = 200016u; k = rh8(&c, 0);
    slot_set(f, KIND_RH, 5, 0); slot_set(f, KIND_RH, 3, 100);
    CHECK(n && !k && !rh8(&c, 0), "REVERSE: the bar's first at its end; DROP 100: none");
    eng_tick = t0; running = run0;

    t8(R_RANDOM, P_STEPS, 0); f = &tracks[7].rh[0];    /* LOCK 100: no new dice. THE ONE; LENGTH 4; ACCENTS; RESEED */
    slot_set(f, KIND_RH, 1, 100);
    for (i = 0; i < 16u; i++) f->bits[i] = 0;
    f->bits[0] = 2;                                     /* (step 2 alone) */
    n = rh8(&c, 0); slot_set(f, KIND_RH, 3, 1); k = rh8(&c, 0);
    CHECK(!n && k, "RANDOM THE ONE: the first step always");
    slot_set(f, KIND_RH, 3, 0); n = rh8(&c, 5); slot_set(f, KIND_RH, 5, 4); k = rh8(&c, 5);
    slot_set(f, KIND_RH, 4, 100); c.st = 1;
    CHECK(!n && k && rh_run(&c, f).vel == 127, "LENGTH 4: step 6 plays step 2's; ACCENTS 100: loud");
    slot_set(f, KIND_RH, 5, 0); slot_set(f, KIND_RH, 0, 100); slot_set(f, KIND_RH, 6, 4);
    c.pass = 4; slot_pass(&c, KIND_RH, f); c.pass = 0;
    CHECK(rh8(&c, 3) && rh8(&c, 11), "RESEED 4: all new, at DENSITY 100 every step");

    t8(R_TURING, P_STEPS, 0); f = &tracks[7].rh[0];    /* LOCK 0, WRITE: the written steps go round; ACCENTS */
    slot_set(f, KIND_RH, 1, 0); slot_set(f, KIND_RH, 4, 1);
    for (i = 0; i < 8u; i++) rh8(&c, i);
    n = f->notes[0];
    slot_set(f, KIND_RH, 6, 100); c.st = 0;
    CHECK(n == 0xAA && rh_run(&c, f).vel == 127, "TURING WRITE: its bits the steps you wrote (%02X); ACCENTS 100: loud", n);

    t8(R_LIFE, P_STEPS, 0); f = &tracks[7].rh[0];      /* ROW 4: ROWS 2 hears row 5 too; VELOCITY; WRAP; EVERY */
    for (i = 0; i < 16u; i++) f->bits[i] = 0;
    put_cell(f, 4, 0); put_cell(f, 4, 1); put_cell(f, 5, 0);
    n = rh8(&c, 0); slot_set(f, KIND_RH, 4, 2); slot_set(f, KIND_RH, 6, 1);
    k = rh8(&c, 0); c.st = 0;
    CHECK(!n && k && rh_run(&c, f).vel == 76, "LIFE ROWS 2: row 5 heard too; VELOCITY: two near, 76");
    for (i = 0; i < 16u; i++) f->bits[i] = 0;
    put_cell(f, 0, 0); put_cell(f, 7, 0);
    slot_set(f, KIND_RH, 1, 1); slot_set(f, KIND_RH, 4, 1); n = rh_run(&c, f).vel;
    slot_set(f, KIND_RH, 5, 1); k = rh_run(&c, f).vel;
    CHECK(n == 68 && k == 60, "WRAP: the edges joined, a neighbour; WALLED: none (%u %u)", n, k);
    slot_set(f, KIND_RH, 3, 2); memcpy(was, f->bits, 16);
    c.pass = 1; slot_pass(&c, KIND_RH, f); n = !memcmp(was, f->bits, 16);
    c.pass = 2; slot_pass(&c, KIND_RH, f); c.pass = 0;
    CHECK(n && memcmp(was, f->bits, 16), "EVERY 2: a generation every other pass");

    t8(R_TOMBOLA, P_STEPS, 0); f = &tracks[7].rh[0];   /* one ball near the right wall, fast: WALLS; VELOCITY; SYNC */
    slot_set(f, KIND_RH, 0, 1); slot_set(f, KIND_RH, 1, 100); slot_set(f, KIND_RH, 5, 1);
    f->notes[0] = 250; f->notes[4] = 64; f->bits[0] = 0; c.st = 0;
    { rh_out_t o = rh_run(&c, f); n = o.hit; k = o.vel; }
    f->notes[0] = 250; f->bits[0] = 0; slot_set(f, KIND_RH, 3, 1);
    CHECK(n && k == 101 && !rh8(&c, 0), "TOMBOLA: a bounce on the right, 101 loud; WALLS LEFT: not heard (%u)", k);
    slot_set(f, KIND_RH, 4, 2); c.pass = 2; slot_pass(&c, KIND_RH, f); c.pass = 0;
    CHECK(!f->notes[0] && !f->bits[0], "SYNC 2: the balls in line");

    t8(R_CLAVE, P_STEPS, 0); f = &tracks[7].rh[0];     /* SON 3-2: 0 3 6 10 12. ACCENTS; FLIP; GHOSTS; TWO BARS */
    slot_set(f, KIND_RH, 3, 1);
    c.pos = 0; n = rh_run(&c, f).vel; c.pos = 3; k = rh_run(&c, f).vel; c.pos = 10;
    CHECK(n == 127 && k == 100 && rh_run(&c, f).vel == 127, "CLAVE ACCENTS: each half's first stroke (%u %u)", n, k);
    slot_set(f, KIND_RH, 3, 0); slot_set(f, KIND_RH, 6, 1);
    c.pos = 0; n = rh8(&c, 0); c.pos = 2; k = rh8(&c, 2);
    slot_set(f, KIND_RH, 6, 0); slot_set(f, KIND_RH, 4, 100); c.pos = 1;
    { rh_out_t o = rh_run(&c, f); CHECK(!n && k && o.hit && o.vel == 34, "FLIP: 2-3; GHOSTS: soft ones between (%u)", o.vel); }
    slot_set(f, KIND_RH, 4, 0); slot_set(f, KIND_RH, 5, 1);
    c.pos = 1; n = rh8(&c, 1); c.pos = 6; k = rh8(&c, 6); c.pos = 0;
    CHECK(!n && k, "SPEED TWO BARS: its 4th stroke at step 7");

    t8(R_STEPS, P_FOLLOW, 0); f = &tracks[7].pi[0];    /* track 1's E at step 6: IN KEY; RANGE; INVERT; OWN */
    slot_set(f, KIND_PI, 0, 0); slot_set(f, KIND_PI, 1, 2);
    for (i = 0; i < MAXSTEP; i++) disp[0][i].kind = K_NONE;
    disp[0][5].kind = K_WRITTEN; disp[0][5].played = 64;
    c.preview = 1; c.st = 5;
    n = pi_run(&c, f); slot_set(f, KIND_PI, 2, 1); k = pi_run(&c, f);
    CHECK(n == 66 && k == 65, "FOLLOW +2: F#; IN KEY: F (%u %u)", n, k);
    slot_set(f, KIND_PI, 2, 0); slot_set(f, KIND_PI, 1, 12); slot_set(f, KIND_PI, 3, 1); n = pi_run(&c, f);
    slot_set(f, KIND_PI, 1, 0); slot_set(f, KIND_PI, 3, 0); slot_set(f, KIND_PI, 5, 1); k = pi_run(&c, f);
    c.preview = 0; c.st = 4; slot_set(f, KIND_PI, 5, 0); slot_set(f, KIND_PI, 4, 100);
    CHECK(n == 64 && k == 56 && pi_run(&c, f) == 64, "RANGE 1: an octave up folded back; INVERT round C4; OWN 100: its own E (%u %u)", n, k);
    c.st = 0;

    t8(R_STEPS, P_MARKOV, 0); f = &tracks[7].pi[0];    /* the written line: 60 62 ... 74. RANGE; LOCK; RESET */
    slot_set(f, KIND_PI, 4, 1); c.preview = 1; c.h = 7;
    n = pi_run(&c, f); c.preview = 0; c.h = 0;
    CHECK(n == 62, "MARKOV RANGE 1: 74 folded to 62 (%u)", n);
    slot_set(f, KIND_PI, 4, 0); slot_set(f, KIND_PI, 1, 100); slot_set(f, KIND_PI, 2, 4);
    c.st = 3; c.pass = 0; n = pi_run(&c, f); c.pass = 1; k = pi_run(&c, f);
    CHECK(n == k, "LOCK 4: the same choice the next pass (%u %u)", n, k);
    slot_set(f, KIND_PI, 2, 0); slot_set(f, KIND_PI, 1, 0); slot_set(f, KIND_PI, 3, 4);
    c.st = 0; c.pass = 4; n = pi_run(&c, f); c.pass = 0;
    CHECK(n == 60, "RESET 4: from the first note again (%u)", n);
    fx8(0);
}

/* lot 6: the pitches VOICE, STEPS, CANON, REPLY, SHADOW, BASSIST, COUNTER, TURING */
static uint32_t pi8(ctx_t *c, uint32_t st) { c->st = st; c->h = st; return pi_run(c, &tracks[7].pi[0]); }
static void lot6_test(void)
{
    uint32_t n, k, i, t0 = eng_tick, h0 = heard[0][eng_tick % NHEARD], kn = key_now, mn = mood_now;
    uint8_t run0 = running;
    slot_t *f;
    ctx_t c;
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];
    key_now = 0; mood_now = 1;

    t8(R_STEPS, P_STEPS, 0); f = &tracks[7].pi[0];     /* 60 62 ... 74 on the even steps */
    slot_set(f, KIND_PI, 0, 1); slot_set(f, KIND_PI, 4, 1); n = pi8(&c, 0);
    slot_set(f, KIND_PI, 4, 2); k = pi8(&c, 9);
    CHECK(n == 74 && k == 70, "STEPS IN TURN, BACKWARD: from 74; PINGPONG: the 10th 70 (%u %u)", n, k);
    slot_set(f, KIND_PI, 0, 0); slot_set(f, KIND_PI, 4, 0); slot_set(f, KIND_PI, 3, 1); n = pi8(&c, 2);
    slot_set(f, KIND_PI, 3, 0); slot_set(f, KIND_PI, 2, 1); k = pi8(&c, 6);
    slot_set(f, KIND_PI, 2, 0); slot_set(f, KIND_PI, 5, 100);
    i = pi8(&c, 2);
    CHECK(n == 74 && k == 65 && (i == 50 || i == 74), "OCTAVE +1; IN KEY: F# to F; JUMPS 100: an octave away (%u %u %u)", n, k, i);

    t8(R_STEPS, P_TURING, 0); f = &tracks[7].pi[0];    /* LOCK 0, WRITE: the written steps go round; MIRROR; SMOOTH */
    slot_set(f, KIND_PI, 1, 0); slot_set(f, KIND_PI, 5, 1);
    for (i = 0; i < 8u; i++) pi8(&c, i);
    n = f->bits[0];
    slot_set(f, KIND_PI, 6, 1); k = pi8(&c, 8);
    slot_set(f, KIND_PI, 6, 0); slot_set(f, KIND_PI, 7, 2); f->bits[2] = 51;
    i = pi8(&c, 9);
    CHECK(n == 0xAA && k == 64 && i == 52, "TURING WRITE: your steps (%02X); MIRROR: read back, 64; SMOOTH 2: 50 to 52 (%u %u)", n, k, i);

    for (i = 0; i < MAXSTEP; i++) disp[0][i].kind = K_NONE;
    t8(R_STEPS, P_CANON, 0); f = &tracks[7].pi[0];     /* track 1's E at step 5: CANON 1 later; INVERT; RANGE */
    slot_set(f, KIND_PI, 0, 0); slot_set(f, KIND_PI, 1, 1); slot_set(f, KIND_PI, 6, 1);
    disp[0][4].kind = K_WRITTEN; disp[0][4].played = 64;
    c.preview = 1; n = pi8(&c, 5);
    slot_set(f, KIND_PI, 6, 0); slot_set(f, KIND_PI, 2, 12); slot_set(f, KIND_PI, 4, 1); k = pi8(&c, 5);
    CHECK(n == 56 && k == 64, "CANON INVERT: E to G# below; +12, RANGE 1: back to E (%u %u)", n, k);
    t8(R_STEPS, P_REPLY, 0); f = &tracks[7].pi[0];     /* REPLY a beat back, +2, IN KEY */
    slot_set(f, KIND_PI, 0, 0); slot_set(f, KIND_PI, 1, 0); slot_set(f, KIND_PI, 2, 2); slot_set(f, KIND_PI, 3, 1);
    for (i = 0; i < MAXSTEP; i++) disp[0][i].kind = K_NONE;
    disp[0][4].kind = K_WRITTEN; disp[0][4].played = 64;
    n = pi8(&c, 8); c.preview = 0;
    CHECK(n == 65, "REPLY +2, IN KEY: F (%u)", n);

    t8(R_STEPS, P_SHADOW, 0); f = &tracks[7].pi[0];    /* a key at 300000: SHADOW +2 IN KEY; REVERSE; RANGE */
    running = 1; eng_tick = 300000u; shadow_add(60); running = 0;
    slot_set(f, KIND_PI, 2, 2); slot_set(f, KIND_PI, 3, 1);
    eng_tick = 300016u; n = pi8(&c, 0);
    slot_set(f, KIND_PI, 4, 1); eng_tick = 300031u; k = pi8(&c, 15);
    slot_set(f, KIND_PI, 4, 0); slot_set(f, KIND_PI, 3, 0); slot_set(f, KIND_PI, 2, 12); slot_set(f, KIND_PI, 6, 1); eng_tick = 300016u;
    i = pi8(&c, 0);
    eng_tick = t0; running = run0;
    CHECK(n == 62 && k == 62 && i == 60, "SHADOW +2: D; REVERSE: the bar's first at its end; +12, RANGE 1: C again (%u %u %u)", n, k, i);

    t8(R_STEPS, P_VOICE, 0); f = &tracks[7].pi[0];     /* OCTAVE; DOUBLE; CHANGE AT THE BAR */
    n = pi8(&c, 0); slot_set(f, KIND_PI, 2, 1); slot_set(f, KIND_PI, 5, 1); c.nextra = 0; k = pi8(&c, 0);
    CHECK(k == n + 12u && c.nextra == 1u && c.extra[0] == k + 12u, "VOICE OCTAVE +1, DOUBLE: an octave above with it (%u %u)", n, k);
    c.nextra = 0; slot_set(f, KIND_PI, 2, 0); slot_set(f, KIND_PI, 5, 0); slot_set(f, KIND_PI, 4, 1);
    f->bits[0] = 51; c.pos = 5; n = pi8(&c, 5); c.pos = 0;
    CHECK(n == 50, "CHANGE AT THE BAR: held till the bar (%u)", n);

    t8(R_STEPS, P_BASSIST, 0); f = &tracks[7].pi[0];   /* on the bar's first 16th: OCTAVES; RANGE */
    eng_tick = 320000u; n = pi8(&c, 0);
    slot_set(f, KIND_PI, 3, 100); k = pi8(&c, 0);
    slot_set(f, KIND_PI, 6, 1); i = pi8(&c, 0);
    eng_tick = t0;
    CHECK(k == n + 12u && i >= 36u && i < 48u, "BASSIST OCTAVES 100: an octave up; RANGE 1: within its octave (%u %u %u)", n, k, i);

    t8(R_STEPS, P_COUNTER, 0); f = &tracks[7].pi[0];   /* against track 1's C: HOLD; DISTANCE; RANGE */
    heard[0][eng_tick % NHEARD] = 60;
    slot_set(f, KIND_PI, 0, 0); slot_set(f, KIND_PI, 4, 1);
    f->bits[0] = 70; n = pi8(&c, 1);
    slot_set(f, KIND_PI, 4, 0); slot_set(f, KIND_PI, 3, 1); f->bits[0] = 0; f->bits[1] = 0; k = pi8(&c, 0);
    slot_set(f, KIND_PI, 6, 1); f->bits[0] = 0; f->bits[1] = 0; i = pi8(&c, 0);
    heard[0][eng_tick % NHEARD] = (uint8_t)h0;
    CHECK(n == 70 && k >= 75u && k <= 91u && i >= 54u && i < 66u, "COUNTER HOLD 2: kept; AN OCTAVE away; RANGE 1: round C4 (%u %u %u)", n, k, i);
    key_now = (uint8_t)kn; mood_now = (uint8_t)mn;
    fx8(0);
}

/* lot 7: the rhythms EUCLID, MAPS, BYTES, BOUNCE, TUPLET, FRACTAL */
static rh_out_t rh8w(ctx_t *c, uint32_t w) { c->pass = w / 16u; c->pos = w % 16u; c->st = w % 16u; return rh_run(c, &tracks[7].rh[0]); }
static void lot7_test(void)
{
    uint32_t n, k, i, a, b;
    slot_t *f;
    ctx_t c;
    rh_out_t o, o2;
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];

    t8(R_EUCLID, P_STEPS, 0); f = &tracks[7].rh[0];    /* 4 over 16: ACCENTS 2; INVERT; FILL; DRIFT */
    slot_set(f, KIND_RH, 0, 4); slot_set(f, KIND_RH, 4, 2);
    a = rh8w(&c, 0).vel; b = rh8w(&c, 4).vel;
    CHECK(a == 127 && b == 100 && rh8w(&c, 8).vel == 127, "EUCLID ACCENTS 2: every other pulse louder (%u %u)", a, b);
    slot_set(f, KIND_RH, 4, 0); slot_set(f, KIND_RH, 6, 1); n = rh8w(&c, 1).hit;
    slot_set(f, KIND_RH, 6, 0); slot_set(f, KIND_RH, 5, 100); o = rh8w(&c, 1);
    CHECK(n && o.hit && o.vel == 34, "INVERT: the gaps; FILL 100: soft ones in them (%u)", o.vel);
    slot_set(f, KIND_RH, 5, 0); slot_set(f, KIND_RH, 7, 2);
    c.pass = 2; slot_pass(&c, KIND_RH, f);
    for (i = 0, n = 0; i < 16u; i++) n += rh8w(&c, i).hit;
    CHECK(n == 3 || n == 5, "DRIFT 2: a pulse more or fewer (%u)", n);

    t8(R_MAPS, P_STEPS, 0); f = &tracks[7].rh[0];      /* SWING; WALK */
    slot_set(f, KIND_RH, 6, 100);
    CHECK(rh8w(&c, 1).late == 12 && rh8w(&c, 2).late == 0, "MAPS SWING 100: the off 16ths a quarter of a step later");
    slot_set(f, KIND_RH, 5, 100); c.pass = 1; slot_pass(&c, KIND_RH, f);
    CHECK(f->notes[0] != REST && f->notes[1] != REST, "WALK: X and Y moved off");

    t8(R_BYTES, P_STEPS, 0); f = &tracks[7].rh[0];     /* OFFSET; SPEED; LOOP */
    for (i = 0, n = 0; i < 8u; i++) { o = rh8w(&c, i + 5u); slot_set(f, KIND_RH, 5, 5); o2 = rh8w(&c, i); slot_set(f, KIND_RH, 5, 0); n += o.hit == o2.hit && o.vel == o2.vel; }
    CHECK(n == 8, "BYTES OFFSET 5: as 5 steps on (%u)", n);
    for (i = 0, n = 0; i < 8u; i++) { o = rh8w(&c, 2u * i); slot_set(f, KIND_RH, 4, 2); o2 = rh8w(&c, i); slot_set(f, KIND_RH, 4, 0); n += o.hit == o2.hit && o.vel == o2.vel; }
    CHECK(n == 8, "SPEED DOUBLE: twice as far (%u)", n);
    slot_set(f, KIND_RH, 6, 1);
    for (i = 0, n = 0; i < 16u; i++) { o = rh8w(&c, i); o2 = rh8w(&c, i + 48u); n += o.hit == o2.hit && o.vel == o2.vel; }
    CHECK(n == 16, "LOOP 1: each bar the same (%u)", n);

    t8(R_BOUNCE, P_STEPS, 0); f = &tracks[7].rh[0];    /* AGAIN SETTLED: REVERSE; ACCENT; SNAP */
    slot_set(f, KIND_RH, 2, 0);
    a = rh8w(&c, 26).hit ? rh8w(&c, 26).vel : 0u; b = rh8w(&c, 8).vel;
    slot_set(f, KIND_RH, 5, 1); o = rh8w(&c, 26);
    CHECK(o.hit && o.vel == 127 && a < 127u, "BOUNCE REVERSE: the loud first hit last, where it settled (%u)", o.vel);
    slot_set(f, KIND_RH, 5, 0); slot_set(f, KIND_RH, 7, 1); n = rh8w(&c, 8).vel;
    slot_set(f, KIND_RH, 7, 0); slot_set(f, KIND_RH, 6, 1);
    for (i = 0, k = 0; i < 28u; i++) { o = rh8w(&c, i); k += o.hit && (o.late || (o.nmore && o.more_at[0])); }
    CHECK(n == b * 3u / 4u && !k, "ACCENT: the rest softer (%u, was %u); SNAP 16THS: on the grid", n, b);

    t8(R_TUPLET, P_STEPS, 0); f = &tracks[7].rh[0];    /* 5 over 4: ACCENT NONE; EVERY OTHER; DROP; RESTART */
    slot_set(f, KIND_RH, 6, 1); a = rh8w(&c, 0).vel;
    slot_set(f, KIND_RH, 6, 2); o = rh8w(&c, 0);
    CHECK(a == 100 && o.vel == 120 && o.nmore == 1 && o.more_vel[0] == 100, "TUPLET ACCENT NONE; EVERY OTHER (%u)", a);
    slot_set(f, KIND_RH, 6, 0); slot_set(f, KIND_RH, 5, 100);
    CHECK(!rh8w(&c, 0).hit, "DROP 100: none");
    slot_set(f, KIND_RH, 5, 0); slot_set(f, KIND_RH, 1, 3); o = rh8w(&c, 0); o2 = rh8w(&c, 16);
    slot_set(f, KIND_RH, 4, 1); n = rh8w(&c, 16).late == o.late && rh8w(&c, 16).hit == o.hit;
    CHECK(n && (o2.late != o.late || o2.hit != o.hit), "RESTART 1: each bar in line again");

    t8(R_FRACTAL, P_STEPS, 0); f = &tracks[7].rh[0];   /* INVERT; ROTATE; DYNAMICS; MUTATE */
    for (i = 0, n = 0, k = 0; i < 27u; i++) { o = rh8w(&c, i); slot_set(f, KIND_RH, 6, 1); n += rh8w(&c, i).hit != o.hit; slot_set(f, KIND_RH, 6, 0);
        slot_set(f, KIND_RH, 4, 1); o2 = rh8w(&c, i + 1u); slot_set(f, KIND_RH, 4, 0); k += o2.hit == o.hit; }
    CHECK(n == 27 && k == 27, "FRACTAL INVERT: every step the other way; ROTATE 1: a step later (%u %u)", n, k);
    for (i = 0, n = 0; i < 27u; i++) { o = rh8w(&c, i); slot_set(f, KIND_RH, 5, 100); o2 = rh8w(&c, i); slot_set(f, KIND_RH, 5, 0); n += o.hit && o2.vel < o.vel; }
    slot_set(f, KIND_RH, 7, 1); c.pass = 1; slot_pass(&c, KIND_RH, f); c.pass = 0;
    CHECK(n > 0 && f->notes[0] != REST, "DYNAMICS: the lone ones softer still (%u); MUTATE: a cell changed", n);
    fx8(0);
}
static void lot8_test(void)
{
    static modl_t mw;
    uint32_t n, k, i, a, b, w;
    int16_t m0 = mod_out[0];
    uint8_t keep[16], after[16];
    slot_t *f;
    ctx_t c;
    rh_out_t o, o2;
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];
    memcpy(&mw, &mods[0], sizeof mw);
    mod_type(0, M_STEP);

    t8(R_THRESHOLD, P_STEPS, 0); f = &tracks[7].rh[0]; /* ABOVE, the modulator at the top: HOLD 2; DYNAMIC; DELAY 3 */
    slot_set(f, KIND_RH, 2, 3); mod_out[0] = 32767;
    rh8w(&c, 0); slot_set(f, KIND_RH, 4, 2);
    for (w = 1, n = 0; w < 7u; w++) n |= rh8w(&c, w).hit << w;
    CHECK(n == 0x12u, "THRESHOLD HOLD 2: none for 2 steps after each (%02x)", n);
    slot_set(f, KIND_RH, 4, 0); slot_set(f, KIND_RH, 5, 100);
    CHECK(rh8w(&c, 7).vel == 127, "DYNAMIC 100: far past, as loud as it goes");
    slot_set(f, KIND_RH, 5, 0); slot_set(f, KIND_RH, 7, 3);
    for (w = 0, n = 0; w < 6u; w++) n |= rh8w(&c, w).hit << w;
    CHECK(n == 0x38u, "DELAY 3: 3 steps later (%02x)", n);
    slot_set(f, KIND_RH, 7, 0); slot_set(f, KIND_RH, 2, 0);   /* RISING, from the bottom to 60%: MARGIN 20 */
    mod_out[0] = -32767; rh8w(&c, 0); mod_out[0] = 6553; a = rh8w(&c, 1).hit;
    slot_set(f, KIND_RH, 6, 20); mod_out[0] = -32767; rh8w(&c, 0); mod_out[0] = 6553; b = rh8w(&c, 1).hit;
    CHECK(a && !b, "MARGIN 20: just past the level, no crossing (%u %u)", a, b);
    mod_out[0] = m0;

    t8(R_QUASI, P_STEPS, 0); f = &tracks[7].rh[0];     /* RATIO; RESTART 1; DROP 100; SWING */
    for (w = 0, n = 0; w < 128u; w++) { a = rh8w(&c, w).hit; slot_set(f, KIND_RH, 4, 3); n += rh8w(&c, w).hit != a; slot_set(f, KIND_RH, 4, 0); }
    CHECK(n > 0u, "QUASI RATIO ROOT 2: another spread (%u steps differ)", n);
    slot_set(f, KIND_RH, 5, 1);
    for (w = 0, n = 0; w < 16u; w++) n += rh8w(&c, w).hit == rh8w(&c, w + 32u).hit;
    slot_set(f, KIND_RH, 5, 0); slot_set(f, KIND_RH, 6, 100);
    for (w = 0, k = 0; w < 32u; w++) k += rh8w(&c, w).hit;
    slot_set(f, KIND_RH, 6, 0); slot_set(f, KIND_RH, 7, 100);
    CHECK(n == 16u && !k && rh8w(&c, 3).late == 12 && !rh8w(&c, 4).late, "RESTART 1: each bar the same (%u); DROP 100: none (%u); SWING", n, k);

    t8(R_BREAKS, P_STEPS, 0); f = &tracks[7].rh[0];    /* the snare: GHOSTS; SPEED HALF; FILL 1; SWING */
    slot_set(f, KIND_RH, 1, 2);
    for (w = 0, a = 0, b = 0, k = 0, n = 0; w < 32u; w++) {
        o = rh8w(&c, w); a += o.hit; k += o.hit && o.vel < 60u;
        slot_set(f, KIND_RH, 5, 2); o = rh8w(&c, w); n += o.hit && o.vel < 60u;
        slot_set(f, KIND_RH, 5, 3); b += rh8w(&c, w).hit; slot_set(f, KIND_RH, 5, 0);
    }
    CHECK(!n && b > a, "BREAKS GHOSTS NONE: none of %u; MORE: more hits (%u, was %u)", k, b, a);
    for (w = 0, n = 0; w < 16u; w++) {
        o = rh8w(&c, w); slot_set(f, KIND_RH, 6, 1); o2 = rh8w(&c, 2u * w); n += o.hit == o2.hit && (!o.hit || o.vel == o2.vel) && !rh8w(&c, 2u * w + 1u).hit;
        slot_set(f, KIND_RH, 6, 0);
    }
    slot_set(f, KIND_RH, 7, 1);
    for (w = 12, k = 0; w < 16u; w++) k += rh8w(&c, w).hit && rh8w(&c, w).vel >= 100u;
    slot_set(f, KIND_RH, 7, 0); slot_set(f, KIND_RH, 4, 100);
    CHECK(n == 16u && k == 4u && rh8w(&c, 1).late == 12, "SPEED HALF TIME: every step twice as long (%u); FILL 1: a bar's last beat all hits (%u)", n, k);

    t8(R_SNAKE, P_STEPS, 0); f = &tracks[7].rh[0];     /* FOOD 3; PLAYS; RESET 4; TURNS */
    slot_set(f, KIND_RH, 4, 3); rh8w(&c, 0);
    for (i = 0, n = 0; i < 16u; i++) n += snake_at(f, i) == 3u;
    c.preview = 1;
    for (i = 0, a = 0; i < 16u; i++) a += rh8w(&c, i).hit;
    slot_set(f, KIND_RH, 6, 1); for (i = 0, b = 0; i < 16u; i++) b += rh8w(&c, i).hit;
    slot_set(f, KIND_RH, 6, 2); for (i = 0, k = 0; i < 16u; i++) k += rh8w(&c, i).hit;
    c.preview = 0;
    CHECK(n == 3u && a == 6u && b == 1u && k == 3u, "SNAKE FOOD 3 (%u); PLAYS ALL %u, ITS HEAD %u, NO FOOD %u", n, a, b, k);
    for (k = 0; k < 3u; k++) {                          /* the food just ahead: as before; RESET 4; TURNS 100 */
        t8(R_SNAKE, P_STEPS, 0); f = &tracks[7].rh[0];
        slot_set(f, KIND_RH, 1, 100); if (k) slot_set(f, KIND_RH, k == 1u ? 5 : 7, k == 1u ? 4 : 100); rh8w(&c, 0);
        f->notes[3] = (uint8_t)(f->notes[0] + 1u); rh8w(&c, 4);
        keep[k] = f->notes[1]; after[k] = f->notes[2];
    }
    CHECK(keep[0] == 4u && keep[1] == 3u && keep[2] == 3u && after[2] % 2u == 0u, "SNAKE: fed, 4 long; RESET 4: 3 long again (%u); TURNS 100: "
          "off the way to the food (%u long)", keep[1], keep[2]);

    t8(R_BLOCKS, P_STEPS, 0); f = &tracks[7].rh[0];    /* ROW 2; CLEARS; RESET 1; GRAVITY */
    rh8w(&c, 0);
    for (i = 0; i < 16u; i++) f->bits[i] = 0;
    f->bits[2] = 0x0F; c.preview = 1;
    for (i = 0, a = 0; i < 16u; i++) a += rh8w(&c, i).hit;
    slot_set(f, KIND_RH, 4, 2); for (i = 0, b = 0; i < 16u; i++) b += rh8w(&c, i).hit;
    slot_set(f, KIND_RH, 4, 1); c.preview = 0;
    CHECK(!a && b == 4u, "BLOCKS ROW 2: the second row plays (%u, the bottom %u)", b, a);
    f->notes[4] = 16; f->notes[5] = 1; slot_set(f, KIND_RH, 7, 1); o = rh8w(&c, 1);
    a = o.hit && o.vel == 125 && !f->notes[4];
    f->notes[4] = 16; slot_set(f, KIND_RH, 7, 2); o = rh8w(&c, 1);
    CHECK(a && !o.hit && f->notes[4] == 15u, "CLEARS AN ACCENT: one, louder; A REST: none");
    f->notes[4] = 0; slot_set(f, KIND_RH, 7, 0);
    f->bits[0] = 0xFF; slot_set(f, KIND_RH, 5, 1); rh8w(&c, 16);
    for (i = 0, n = 0; i < 16u; i++) n |= f->bits[i];
    slot_set(f, KIND_RH, 5, 0); slot_set(f, KIND_RH, 0, 0);
    for (i = 0; i < 12u; i += 2u) { f->bits[i] = 0xFF; f->bits[i + 1u] = 0x7F; }
    f->notes[3] = 8; rh8w(&c, 4); a = f->notes[3];
    slot_set(f, KIND_RH, 6, 1); f->notes[3] = 8; rh8w(&c, 4);
    CHECK(!n && a == 8u && f->notes[3] == 7u, "BLOCKS RESET 1: the well empty at the bar; GRAVITY: six rows high, faster (%u %u)", a, f->notes[3]);

    t8(R_RALLY, P_STEPS, 0); f = &tracks[7].rh[0];     /* SIDES; ACCENT; SERVE 1; WILD */
    slot_set(f, KIND_RH, 2, 100);
    for (k = 1; k < 3u; k++) {
        t8(R_RALLY, P_STEPS, 0); f = &tracks[7].rh[0]; slot_set(f, KIND_RH, 2, 100); slot_set(f, KIND_RH, 4, k);
        for (w = 0, a = 0, b = 0; w < 64u; w++) { o = rh8w(&c, w); if (o.hit) { a++; b += (o.vel == 80u) != (k == 2u); } }
        CHECK(a >= 2u && !b, "RALLY SIDES %s: that side's returns alone (%u, %u the other's)", k == 1u ? "LEFT" : "RIGHT", a, b);
    }
    t8(R_RALLY, P_STEPS, 0); f = &tracks[7].rh[0]; slot_set(f, KIND_RH, 2, 100); slot_set(f, KIND_RH, 6, 100);
    for (w = 0, b = 0; w < 64u; w++) { o = rh8w(&c, w); for (i = 0; i <= o.nmore && o.hit; i++) { a = i ? o.more_vel[i - 1u] : o.vel; b += a != 115u && a != 127u && a != 30u; } }
    t8(R_RALLY, P_STEPS, 0); f = &tracks[7].rh[0]; slot_set(f, KIND_RH, 2, 100); slot_set(f, KIND_RH, 5, 1);
    for (w = 0; w < 16u; w++) rh8w(&c, w);
    o = rh8w(&c, 16);
    CHECK(!b && o.hit && o.vel == 115 && !o.late, "ACCENT 100: 127 and 30 (%u others); SERVE 1: a fresh serve at the bar", b);
    t8(R_RALLY, P_STEPS, 0); f = &tracks[7].rh[0]; slot_set(f, KIND_RH, 2, 100);
    memcpy(keep, f->notes, 16); rh8w(&c, 0); memcpy(after, f->notes, 16);
    memcpy(f->notes, keep, 16); slot_set(f, KIND_RH, 7, 100); rh8w(&c, 0);
    CHECK(f->notes[10] == 0xA5u && memcmp(after, f->notes, 16) != 0, "RALLY WILD: the next return elsewhere");
    memcpy(&mods[0], &mw, sizeof mw);
    fx8(0);
}
static uint32_t popc32(uint32_t v) { uint32_t n = 0; while (v) { n += v & 1u; v >>= 1; } return n; }
static uint32_t pi8w(ctx_t *c, uint32_t w) { c->pass = w / 16u; c->pos = c->st = w % 16u; c->h = w; return pi_run(c, &tracks[7].pi[0]); }
static void lot9_test(void)
{
    static modl_t mw;
    uint32_t n, k, i, a, b, w, kn = key_now, mn = mood_now, ok;
    struct oss_set set0 = set;
    uint16_t cm = chord_mask;
    int16_t m0 = mod_out[0];
    uint8_t keep[16], cr = chord_root, vc[4];
    slot_t *f;
    ctx_t c;
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];
    set.key_root = 0; set.mood = 1; set.walk = 0; key_now = 0; mood_now = 1; set.ntracks = NTRACK;   /* C major */
    memcpy(&mw, &mods[0], sizeof mw); memcpy(vc, voicing, 4);

    t8(R_STEPS, P_DRUNK, 0); f = &tracks[7].pi[0];     /* CHANCE 100: IN KEY; HOME; LEAPS; EDGES WRAP */
    slot_set(f, KIND_PI, 1, 100); slot_set(f, KIND_PI, 4, 1);
    for (i = 0, ok = 1; i < 40u; i++) { n = pi8(&c, i % 16u); ok &= n >= 48u && n <= 72u && (0xAB5u >> (n % 12u) & 1u); }
    slot_set(f, KIND_PI, 4, 0); slot_set(f, KIND_PI, 5, 100);
    f->bits[0] = 50; a = pi8(&c, 0); f->bits[0] = 70; b = pi8(&c, 0);
    CHECK(ok && a > 50u && b < 70u, "DRUNK IN KEY: C major's notes alone; HOME 100: toward the middle (%u %u)", a, b);
    slot_set(f, KIND_PI, 5, 0); slot_set(f, KIND_PI, 6, 100); f->bits[0] = 60; n = pi8(&c, 0);
    slot_set(f, KIND_PI, 6, 0); slot_set(f, KIND_PI, 7, 1); slot_set(f, KIND_PI, 0, 1);
    for (i = 0, a = 0, b = 0; i < 20u; i++) { f->bits[0] = 72; k = pi8(&c, 0); a += k == 48u; b += k != 48u && k != 71u; }
    CHECK((n == 48u || n == 72u) && a && !b, "LEAPS 100: an octave (%u); EDGES WRAP: past the top, the bottom (%u of 20)", n, a);

    t8(R_STEPS, P_TONNETZ, 0); f = &tracks[7].pi[0];   /* from C major, P L R: HOME 1; STAY 100; IN KEY; VOICING */
    chords_tick(0); chords_tick(16); a = f->bits[0] | (uint32_t)f->bits[1] << 8;
    slot_set(f, KIND_PI, 4, 1); chords_tick(0); chords_tick(16); b = f->bits[0] | (uint32_t)f->bits[1] << 8;
    slot_set(f, KIND_PI, 4, 0); slot_set(f, KIND_PI, 7, 100); chords_tick(0); chords_tick(16); chords_tick(32); n = f->bits[0] | (uint32_t)f->bits[1] << 8;
    slot_set(f, KIND_PI, 7, 0); slot_set(f, KIND_PI, 6, 1); chords_tick(0); chords_tick(16); k = f->bits[0] | (uint32_t)f->bits[1] << 8;
    CHECK(a == 0x100u && b == 0u && n == 0u && k == 0x104u, "TONNETZ: P, C minor (%03x); HOME 1: C major; STAY 100: C major; IN KEY: L, E minor (%03x)", a, k);
    slot_set(f, KIND_PI, 6, 0); c.preview = 1; a = pi8(&c, 0); k = c.extra[0];
    slot_set(f, KIND_PI, 5, 1); pi8(&c, 0); n = c.extra[0];
    slot_set(f, KIND_PI, 5, 2); b = pi8(&c, 0); c.preview = 0;
    CHECK(a == 48u && k == 52u && n == 64u && b == 36u, "VOICING OPEN: the third an octave up (%u); SPREAD: the root down (%u)", n, b);

    t8(R_STEPS, P_ENDLESS, 0); f = &tracks[7].pi[0];   /* 60 61 59 62 61 60 58 63: MIRROR; STRIDE 2; LOOP 4; IN KEY */
    slot_set(f, KIND_PI, 7, 1); a = pi8(&c, 1);
    slot_set(f, KIND_PI, 7, 0); slot_set(f, KIND_PI, 5, 2); b = pi8(&c, 3);
    slot_set(f, KIND_PI, 5, 1); slot_set(f, KIND_PI, 6, 4); n = pi8(&c, 5);
    slot_set(f, KIND_PI, 6, 0); slot_set(f, KIND_PI, 4, 1); k = pi8(&c, 3);
    CHECK(a == 59u && b == 58u && n == 61u && k == 64u, "ENDLESS MIRROR 59; STRIDE 2: the 7th, 58; LOOP 4: the 6th as the 2nd, 61; IN KEY: two notes up, E (%u %u %u %u)", a, b, n, k);

    t8(R_STEPS, P_GROW, 0); f = &tracks[7].pi[0];      /* FIBONACCI, 4 (8 notes): READ BACKWARD; START 1; MIRROR; REGROW 1 */
    for (i = 0; i < 8u; i++) keep[i] = (uint8_t)pi8(&c, i);
    slot_set(f, KIND_PI, 6, 1); a = pi8(&c, 0);
    slot_set(f, KIND_PI, 6, 0); slot_set(f, KIND_PI, 5, 1); b = pi8(&c, 0);
    slot_set(f, KIND_PI, 5, 0); slot_set(f, KIND_PI, 7, 1); n = pi8(&c, 0);
    slot_set(f, KIND_PI, 7, 0);
    CHECK(f->bits[0] == 8u && a == keep[7] && b == keep[1] && n < 60u && keep[0] > 60u, "GROW BACKWARD: the last first; START 1; MIRROR: down, not up (%u %u)", keep[0], n);
    slot_set(f, KIND_PI, 4, 1); c.pass = 0; pi8(&c, 0); a = f->bits[0]; c.pass = 3; pi8(&c, 0); b = f->bits[0]; c.pass = 0;
    CHECK(a == 2u && b == 8u, "REGROW 1: a generation a pass, 2 notes, then 8 (%u %u)", a, b);

    t8(R_STEPS, P_EVOLVE, 0); f = &tracks[7].pi[0];    /* IN KEY; RESTART 1; FREEZE; RATE */
    f->notes[0] = 61; a = pi8(&c, 0); slot_set(f, KIND_PI, 5, 1); b = pi8(&c, 0); slot_set(f, KIND_PI, 5, 0);
    for (i = 0; i < 16u; i++) { f->notes[i] = 60; keep[i] = 60; }
    slot_set(f, KIND_PI, 6, 1); c.pass = 2; slot_pass(&c, KIND_PI, f);
    for (i = 0, n = 0, ok = 1; i < 16u; i++) { n += f->notes[i] != 60u; ok &= f->notes[i] >= 48u && f->notes[i] <= 72u; }
    CHECK(a == 61u && b == 60u && n > 0u && ok, "EVOLVE IN KEY: C sharp to C; RESTART 1: a fresh line, in LOW to HIGH (%u changed)", n);
    slot_set(f, KIND_PI, 6, 0); slot_set(f, KIND_PI, 7, 1); slot_set(f, KIND_PI, 1, 0);
    for (i = 0; i < 16u; i++) keep[i] = f->notes[i];
    f->bits[0] = 8; c.pass = 3; slot_pass(&c, KIND_PI, f);
    for (i = 0, n = 0; i < 16u; i++) n += f->notes[i] != keep[i];
    slot_set(f, KIND_PI, 7, 0);
    rnd_seed(77); slot_pass(&c, KIND_PI, f); a = rnd();
    for (i = 0; i < 16u; i++) f->notes[i] = keep[i];
    slot_set(f, KIND_PI, 4, 8); rnd_seed(77); slot_pass(&c, KIND_PI, f); b = rnd(); c.pass = 0;
    CHECK(!n && a != b, "FREEZE: still after 8 passes with nothing better (%u changed); RATE 8: more tried", n);

    t8(R_STEPS, P_LISTEN, 0); f = &tracks[7].pi[0];    /* C major, E the lowest played: BASS; VOICING; CHANGE ON THE BAR; FORGET 1 */
    f->bits[0] = 0x91; f->bits[1] = 0; f->bits[2] = 0; f->bits[10] = 5; f->bits[3] = 1; f->bits[8] = 0;
    a = pi8(&c, 0); slot_set(f, KIND_PI, 7, 1); b = pi8(&c, 0);
    slot_set(f, KIND_PI, 7, 0); slot_set(f, KIND_PI, 4, 1); pi8(&c, 0); n = c.extra[0]; slot_set(f, KIND_PI, 4, 0);
    CHECK(a == 48u && b == 40u && n == 64u, "LISTEN BASS LOWEST: E under C (%u); VOICING OPEN: the third an octave up (%u)", b, n);
    slot_set(f, KIND_PI, 6, 2); f->bits[4] = 0x24; f->bits[5] = 0x02; f->bits[6] = 2; f->bits[11] = 3; f->bits[7] = 1;
    listen_tick(4); a = f->bits[2]; listen_tick(16); b = f->bits[2];
    slot_set(f, KIND_PI, 6, 0); slot_set(f, KIND_PI, 5, 1); f->bits[8] = 0;
    listen_tick(32); n = f->bits[3]; listen_tick(48); k = f->bits[3];
    CHECK(a == 0u && b == 2u && n == 1u && k == 0u, "CHANGE ON THE BAR: D minor waits for it; FORGET 1: a bar of nothing, the chord let go");

    mod_type(0, M_STEP);                                /* GRAVITY: INVERT; REST; VARY; NOTES THE CHORD */
    t8(R_STEPS, P_GRAVITY, 0); f = &tracks[7].pi[0];
    a = pi8w(&c, 4); slot_set(f, KIND_PI, 5, 1); b = pi8w(&c, 4); slot_set(f, KIND_PI, 5, 0);
    n = pi8w(&c, 25); slot_set(f, KIND_PI, 6, 16); k = pi8w(&c, 25); slot_set(f, KIND_PI, 6, 0);
    CHECK(a == 60u && b == 36u && n == 60u && k == 48u, "GRAVITY: an octave up mid-arc; INVERT: down (%u); REST 16: still settled (%u)", b, k);
    slot_set(f, KIND_PI, 4, 100);
    for (i = 0, n = 0; i < 8u; i++) n |= 1u << (pi8w(&c, 4u + 21u * i) % 32u);
    slot_set(f, KIND_PI, 4, 0); slot_set(f, KIND_PI, 7, 1); chord_mask = 0x91; a = pi8w(&c, 4); chord_mask = cm;
    CHECK(popc32(n) >= 2u && a == 76u, "VARY 100: throws higher and lower; THE CHORD: 7 of its notes up, E5 (%u)", a);

    t8(R_STEPS, P_MODULATOR, 0); f = &tracks[7].pi[0]; /* HOLD 2; SMOOTH 2; INVERT; JITTER */
    mod_out[0] = 32767; a = pi8(&c, 0); slot_set(f, KIND_PI, 6, 1); b = pi8(&c, 0); slot_set(f, KIND_PI, 6, 0);
    slot_set(f, KIND_PI, 4, 2); pi8(&c, 0); mod_out[0] = -32767; n = pi8(&c, 1); k = pi8(&c, 2);
    CHECK(a == 72u && b == 48u && n == 72u && k == 48u, "MODULATOR at the top, 72; INVERT: 48; HOLD 2: every other hit the last again (%u %u)", n, k);
    slot_set(f, KIND_PI, 4, 1); mod_out[0] = 32767; pi8(&c, 0); slot_set(f, KIND_PI, 5, 2); mod_out[0] = -32767; a = pi8(&c, 1);
    slot_set(f, KIND_PI, 5, 0); slot_set(f, KIND_PI, 7, 100); mod_out[0] = 0;
    for (i = 0, n = 0; i < 20u; i++) n |= 1u << (pi8(&c, i % 16u) % 32u);
    CHECK(a == 69u && popc32(n) >= 2u, "SMOOTH 2: from the top two notes down, 69 (%u); JITTER 100: here and there", a);

    memcpy(&mods[0], &mw, sizeof mw); mod_out[0] = m0;
    set = set0; key_now = kn; mood_now = mn; chord_mask = cm; chord_root = cr; memcpy(voicing, vc, 4);
    fx8(0);
    (void)w;
}
static void lot10_test(void)
{
    uint32_t a, b, n, k, kn = key_now, mn = mood_now;
    struct oss_set set0 = set;
    uint16_t cm = chord_mask;
    slot_t *f;
    notes_t q;
    ctx_t c;
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];
    set.key_root = 0; set.mood = 1; set.walk = 0;

    t8(R_STEPS, P_DIGITS, 0); f = &tracks[7].pi[0];    /* PI from C4 in C major: 3 notes up, F; MIRROR; NOTES THE CHORD */
    key_now = 0; mood_now = 1;
    a = pi8(&c, 0); slot_set(f, KIND_PI, 5, 1); b = pi8(&c, 0);
    slot_set(f, KIND_PI, 5, 0); slot_set(f, KIND_PI, 4, 1); chord_mask = 0x91; n = pi8(&c, 0); chord_mask = cm;
    CHECK(a == 65u && b == 55u && n == 72u, "DIGITS PI: 3 up, F; MIRROR: 3 down, G (%u); THE CHORD: 3 of C major's notes up, C5 (%u)", b, n);

    f = fx8(F_RULES); c.preview = 0;                    /* 1:2, so the second pass says no: OTHERWISE; OFFSET 1; DROP 100; KEEP */
    c.pass = 1; c.st = 1; q = one_note(60); fx_note(&c, f, 0, &q); a = q.n;
    slot_set(f, KIND_FX, 4, 1); q = one_note(60); fx_note(&c, f, 0, &q); b = q.n && q.nt[0].vel == 41u;
    slot_set(f, KIND_FX, 4, 2); q = one_note(60); fx_note(&c, f, 0, &q); n = q.n && q.nt[0].pitch == 48u;
    slot_set(f, KIND_FX, 4, 0);
    CHECK(!a && b && n, "RULES 1:2, the second pass: none; OTHERWISE SOFTER, AN OCTAVE DOWN");
    slot_set(f, KIND_FX, 6, 1); q = one_note(60); fx_note(&c, f, 0, &q); a = q.n;
    slot_set(f, KIND_FX, 6, 0); c.pass = 0; slot_set(f, KIND_FX, 5, 100); q = one_note(60); fx_note(&c, f, 0, &q); b = q.n;
    slot_set(f, KIND_FX, 7, 2); c.st = 4; q = one_note(60); fx_note(&c, f, 0, &q); k = q.n;
    c.st = 5; q = one_note(60); fx_note(&c, f, 0, &q); n = q.n;
    CHECK(a && !b && k && !n, "OFFSET 1: the second pass plays; DROP 100: a yes gone; KEEP THE BEATS: they stay");

    t8(R_STEPS, P_CHANGES, 0); f = &tracks[7].pi[0];   /* rounds: BACKWARDS, the last bell first */
    key_now = 0; mood_now = 1; c.preview = 1; c.pass = 0;
    a = pi8(&c, 5); slot_set(f, KIND_PI, 4, 1); b = pi8(&c, 0); c.preview = 0;
    CHECK(a == b && a < 72u, "CHANGES BACKWARDS: rounds from the last bell (%u %u)", a, b);

    f = fx8(F_CLIMB); c.pass = 1; c.st = 1;             /* +2 a pass: IN KEY; WHERE ON BEAT; DRUNK */
    q = one_note(60); fx_note(&c, f, 0, &q); a = q.nt[0].pitch;
    slot_set(f, KIND_FX, 4, 1); q = one_note(60); fx_note(&c, f, 0, &q); b = q.nt[0].pitch; slot_set(f, KIND_FX, 4, 0);
    slot_set(f, KIND_FX, 6, 1); q = one_note(60); fx_note(&c, f, 0, &q); n = q.nt[0].pitch;
    c.st = 4; q = one_note(60); fx_note(&c, f, 0, &q); k = q.nt[0].pitch; slot_set(f, KIND_FX, 6, 0);
    CHECK(a == 62u && b == 64u && n == 60u && k == 62u, "CLIMB +2; IN KEY: two notes up, E (%u); WHERE ON BEAT: the beat alone (%u %u)", b, n, k);
    slot_set(f, KIND_FX, 5, 1); c.pass = 0; slot_pass(&c, KIND_FX, f); c.pass = 1; slot_pass(&c, KIND_FX, f);
    c.pass = 5; q = one_note(60); fx_note(&c, f, 0, &q); a = q.nt[0].pitch;
    CHECK(f->bits[0] == 1u && a == 62u, "DRUNK: from the bottom, one move up whatever the pass (%u)", a);

    f = fx8(F_ECHO); c.pass = 0; c.st = 0;              /* PITCH 2: IN KEY; SHORTER 50; WHICH ACCENTS; DRIFT 100 */
    slot_set(f, KIND_FX, 3, 2); slot_set(f, KIND_FX, 4, 1); q = one_note(60); fx_note(&c, f, 0, &q); a = q.nt[1].pitch;
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 5, 50); q = one_note(60); fx_note(&c, f, 0, &q); b = q.nt[1].gate; n = q.nt[2].gate;
    slot_set(f, KIND_FX, 5, 0);
    CHECK(q.n == 4u && a == 64u && b == 6u && n == 3u, "ECHO IN KEY: two notes up, E (%u); SHORTER 50: half, a quarter (%u %u)", a, b, n);
    slot_set(f, KIND_FX, 6, 1); q = one_note(60); fx_note(&c, f, 0, &q); a = q.n;
    q = one_note(60); q.nt[0].flags = N_ACCENT; fx_note(&c, f, 0, &q); b = q.n; slot_set(f, KIND_FX, 6, 0);
    slot_set(f, KIND_FX, 7, 100); q = one_note(60); fx_note(&c, f, 0, &q); k = (uint32_t)(q.nt[2].at - q.nt[1].at) * 4u - (uint32_t)(q.nt[1].at - q.nt[0].at) * 5u;
    CHECK(a == 1u && b == 4u && !k, "WHICH ACCENTS: an accent echoed, the rest not (%u %u); DRIFT 100: each gap a quarter longer", a, b);

    f = fx8(F_DUCK); c.pass = 0;                        /* the other's hit now: ACCENTS; INVERT */
    {
        uint32_t x = (uint32_t)slot_get(f, KIND_FX, 0) % NTRACK, at = eng_tick % NHEARD;
        uint8_t h0 = heard[x][at], a0 = heard_acc[x];
        heard[x][at] = 60; heard_acc[x] = 0;
        q = one_note(60); fx_note(&c, f, 0, &q); a = q.nt[0].vel;
        slot_set(f, KIND_FX, 4, 1); q = one_note(60); fx_note(&c, f, 0, &q); b = q.nt[0].vel;
        heard_acc[x] = N_ACCENT; q = one_note(60); fx_note(&c, f, 0, &q); n = q.nt[0].vel; slot_set(f, KIND_FX, 4, 0);
        slot_set(f, KIND_FX, 5, 1); q = one_note(60); fx_note(&c, f, 0, &q); k = q.nt[0].vel;
        heard[x][at] = h0; heard_acc[x] = a0;
    }
    CHECK(a == 30u && b == 100u && n == 30u && k == 118u, "DUCK ACCENTS: only an accented hit ducks it (%u, %u); INVERT: louder (%u)", b, n, k);
    set = set0; key_now = kn; mood_now = mn;
    fx8(0);
}
static void lot11_test(void)
{
    uint32_t a, b, n, k, e;
    slot_t *f;
    notes_t q;
    ctx_t c;
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];

    f = fx8(F_HOCKET);                                  /* track 7 heard: 64, turn by 16th: OCTAVE UP; SWAP 1; DOUBLE 100 */
    {
        uint32_t x = (uint32_t)slot_get(f, KIND_FX, 0) % NTRACK, at = eng_tick % NHEARD;
        uint8_t h0 = heard[x][at];
        e = eng_tick;
        heard[x][at] = 64;
        slot_set(f, KIND_FX, 3, 1); slot_set(f, KIND_FX, 1, (int32_t)(e % 2u) + 1);
        q = one_note(60); fx_note(&c, f, 0, &q); a = q.n ? q.nt[0].pitch : 0u;
        slot_set(f, KIND_FX, 4, 1); q = one_note(60); fx_note(&c, f, 0, &q); b = q.n ? q.nt[0].pitch : 0u; slot_set(f, KIND_FX, 4, 0);
        slot_set(f, KIND_FX, 5, 1); c.pass = 1; q = one_note(60); fx_note(&c, f, 0, &q); n = q.n;
        slot_set(f, KIND_FX, 6, 100); q = one_note(60); fx_note(&c, f, 0, &q); k = q.n; c.pass = 0;
        heard[x][at] = h0;
    }
    CHECK(a == 64u && b == 76u && !n && k == 1u, "HOCKET: its turn, 64; OCTAVE UP, 76; SWAP 1: the next pass not its turn; DOUBLE 100: it plays");

    f = fx8(F_ACCENTS);                                 /* 1 in 3: LONGER 100; DROP 100; ROTATE 1 */
    slot_set(f, KIND_FX, 4, 100); c.pos = c.st = 0; q = one_note(60); fx_note(&c, f, 0, &q); a = q.nt[0].gate;
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 6, 100); c.pos = c.st = 1; q = one_note(60); fx_note(&c, f, 0, &q); b = q.n;
    slot_set(f, KIND_FX, 6, 0); c.pass = 1; c.pos = c.st = 2; q = one_note(60); fx_note(&c, f, 0, &q); n = q.nt[0].flags & N_ACCENT;
    slot_set(f, KIND_FX, 5, 1); q = one_note(60); fx_note(&c, f, 0, &q); k = q.nt[0].flags & N_ACCENT; c.pass = 0; c.pos = c.st = 0;
    CHECK(a == 24u && !b && n && !k, "ACCENTS LONGER 100: held twice as long (%u); DROP 100: the rest gone; ROTATE 1: a step on", a);

    f = fx8(F_BUILD);                                   /* 8 bars, the last 2 a riser: RATCHETS; DOWN; IMPACT */
    c.pass = 110u / 16u; c.pos = c.st = 110u % 16u; q = one_note(60); fx_note(&c, f, 0, &q); a = q.n; b = q.nt[0].pitch;
    slot_set(f, KIND_FX, 6, 1); q = one_note(60); fx_note(&c, f, 0, &q); n = q.nt[0].pitch; slot_set(f, KIND_FX, 6, 0);
    c.pass = 120u / 16u; c.pos = c.st = 120u % 16u;
    slot_set(f, KIND_FX, 4, 1); q = one_note(60); fx_note(&c, f, 0, &q); k = q.n;
    slot_set(f, KIND_FX, 4, 2); q = one_note(60); fx_note(&c, f, 0, &q); e = q.n; slot_set(f, KIND_FX, 4, 0);
    CHECK(a == 4u && b == 66u && n == 54u && k == 4u && e == 1u, "BUILD halfway: 4 a step, up 6; DOWN: down 6; RATCHETS TO 4, NONE (%u %u)", k, e);
    slot_set(f, KIND_FX, 5, 1); c.pass = 8; c.pos = c.st = 0; q = one_note(60); fx_note(&c, f, 0, &q);
    CHECK(q.nt[0].vel == 127u && (q.nt[0].flags & N_ACCENT), "IMPACT: the drop's first step accented (%u)", q.nt[0].vel);
    c.pass = 0;

    f = fx8(F_BIRDS);                                   /* a CHIRP of 4, two octaves up, always: WITH NOTE; SOFTER 50; SLOW */
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 3, 100);
    q = one_note(60); fx_note(&c, f, 0, &q); a = q.n; b = q.nt[0].vel;
    slot_set(f, KIND_FX, 5, 1); q = one_note(60); fx_note(&c, f, 0, &q); n = q.n == 5u && q.nt[0].pitch == 60u && q.nt[1].pitch == 84u;
    slot_set(f, KIND_FX, 5, 0); slot_set(f, KIND_FX, 4, 50); q = one_note(60); fx_note(&c, f, 0, &q); k = q.nt[0].vel;
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 6, 1); q = one_note(60); fx_note(&c, f, 0, &q); e = q.nt[1].at;
    CHECK(a == 4u && b == 101u && n && k == 51u && e == 24u, "BIRDS WITH NOTE: under its call; SOFTER 50: half (%u); SLOW: a call over two steps (%u)", k, e);
    fx8(0);
}
static void lot12_test(void)
{
    uint32_t a, b, n, k, kn = key_now, mn = mood_now;
    struct oss_set set0 = set;
    slot_t *f;
    notes_t q;
    ctx_t c;
    memset(&c, 0, sizeof c); c.t = 7; c.len = 16; c.tr = &tracks[7];
    set.key_root = 0; set.mood = 1; set.walk = 0;

    f = fx8(F_ORNAMENT); key_now = 0; mood_now = 1;    /* a TRILL on a beat-long C, always: INTERVAL 2; SOFTER 50 */
    slot_set(f, KIND_FX, 3, 100);
    q = one_note(60); q.nt[0].gate = 48; fx_note(&c, f, 0, &q); a = q.nt[1].pitch;
    slot_set(f, KIND_FX, 4, 2); slot_set(f, KIND_FX, 5, 50); q = one_note(60); q.nt[0].gate = 48; fx_note(&c, f, 0, &q);
    CHECK(a == 62u && q.nt[1].pitch == 64u && q.nt[0].vel == 100u && q.nt[1].vel == 50u, "ORNAMENT TRILL with D; INTERVAL 2: with E (%u); SOFTER 50: all but the first (%u)",
          q.nt[1].pitch, q.nt[1].vel);

    f = fx8(F_TRADE);                                   /* track 7 heard: 64, every other 2 bars: FLIP; OCTAVE UP; OWN 100 */
    {
        uint32_t x = (uint32_t)slot_get(f, KIND_FX, 0) % NTRACK, at = eng_tick % NHEARD;
        uint8_t h0 = heard[x][at];
        heard[x][at] = 64; c.pass = 0; c.pos = c.st = 0;
        q = one_note(60); fx_note(&c, f, 0, &q); a = q.nt[0].pitch;
        slot_set(f, KIND_FX, 4, 1); q = one_note(60); fx_note(&c, f, 0, &q); b = q.nt[0].pitch;
        slot_set(f, KIND_FX, 6, 1); q = one_note(60); fx_note(&c, f, 0, &q); n = q.nt[0].pitch;
        slot_set(f, KIND_FX, 5, 100); q = one_note(60); fx_note(&c, f, 0, &q); k = q.nt[0].pitch;
        heard[x][at] = h0;
    }
    CHECK(a == 60u && b == 64u && n == 76u && k == 60u, "TRADE: its own first; FLIP: theirs (%u); OCTAVE UP (%u); OWN 100: its own", b, n);
    set = set0; key_now = kn; mood_now = mn;
    fx8(0);
}
static int screen_agrees(uint32_t t, char *why)         /* each step: what the screen said played is what the voice got */
{
    uint32_t st, j;
    for (st = 0; st < track_len(t); st++) {
        const disp_t *d = &dsnap[st];
        int shown = d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED, in = 0;
        for (j = 0; j < hs[st].n; j++) in |= hs[st].p[j] == d->played;
        if (shown != (hs[st].n > 0) || (shown && !in)) {
            sprintf(why, "step %u: screen %s %u, voice %u notes (%u)", st + 1u, shown ? "played" : "silent", d->played, hs[st].n, hs[st].n ? hs[st].p[0] : 0u);
            return 0;
        }
    }
    return 1;
}
static const uint8_t ALINE[16] = {48, 51, 55, REST, 60, 55, 53, REST, 50, 53, 57, REST, 62, 57, 55, REST};
static void audit_track(uint32_t rh, uint32_t pi, uint32_t fx, int every_step)   /* track 8 alone: one of each, a line */
{
    uint32_t k;
    t8(rh, pi, fx);
    tracks[7].dest = DEST_VOICE;
    for (k = 0; k < 16; k++) { tracks[7].note[k] = every_step && ALINE[k] > 127u ? (uint8_t)(ALINE[k - 1u] + 2u) : ALINE[k]; tracks[7].vel[k] = 100; tracks[7].gate[k] = 8; tracks[7].flags[k] = 0; }
}
static uint32_t pc_of(uint32_t p) { return p % 12u; }
static void audit_test(void)
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    uint8_t mute[NTRACK], ntr0 = set.ntracks, root0 = set.key_root, mood0 = set.mood;
    uint32_t kind, ty, k, st, n, bad, j;
    char why[96], list[400];
    slot_t *f;
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    set.ntracks = 8; set.key_root = 0; set.mood = 1;    /* (C major) */
    for (k = 0; k < NTRACK; k++) { mute[k] = tracks[k].mute; tracks[k].mute = k != 7u; }

    /* 1. every module: the screen and the voice agree, step by step */
    list[0] = 0;
    for (kind = 0; kind < 3u; kind++)
        for (ty = 1; ty < ntypes(kind); ty++) {
            audit_track(kind == KIND_RH ? ty : R_STEPS, kind == KIND_PI ? ty : P_STEPS, kind == KIND_FX ? ty : 0, kind == KIND_PI);
            listen(7); listen_at(7, 1);
            if (!screen_agrees(7, why)) { size_t l = strlen(list); snprintf(list + l, sizeof list - l, "%s (%s); ", slot_info(kind, ty)->name, why); }
        }
    CHECK(!list[0], "every module: what the screen shows played is what the voice was given: %s", list);

    /* 2. what each says it does */
    audit_track(R_STEPS, P_STEPS, 0, 0);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) bad += ALINE[st] <= 127u ? !(hs[st].n == 1 && hs[st].p[0] == ALINE[st] && hs[st].v[0] == 100) : hs[st].n != 0;
    CHECK(n == 12 && !bad, "STEPS + STEPS: the written line, note for note (%u notes, %u wrong)", n, bad);

    audit_track(R_EUCLID, P_STEPS, 0, 0);
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 5); slot_set(&tracks[7].rh[0], KIND_RH, 1, 16); slot_set(&tracks[7].rh[0], KIND_RH, 2, 0);
    n = listen(7);
    {
        uint32_t on[16], m = 0, gmax = 0, gmin = 99, first = 99;
        for (st = 0; st < 16; st++) if (hs[st].n) { on[m++] = st; if (first == 99u) first = st; }
        for (j = 0; j < m; j++) { uint32_t g = (on[(j + 1u) % m] + 16u - on[j]) % 16u; if (g > gmax) gmax = g; if (g < gmin) gmin = g; }
        CHECK(m == 5 && gmax - gmin <= 1u, "EUCLID 5 OF 16: five hits, spread evenly (%u, gaps %u..%u)", m, gmin, gmax);
        slot_set(&tracks[7].rh[0], KIND_RH, 2, 3);
        n = listen(7);
        for (j = 0, bad = 0; j < m; j++) bad += !hs[(on[j] + 3u) % 16u].n;
        CHECK(!bad && n == 5, "ROTATE 3: the same, three steps later (%u off)", bad);
    }
    audit_track(R_RANDOM, P_STEPS, 0, 0);
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 0); slot_set(&tracks[7].rh[0], KIND_RH, 1, 0);
    listen(7); n = listen(7);
    CHECK(n == 0, "RANDOM, DENSITY 0: nothing (%u)", n);
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 100);
    listen(7); n = listen(7);
    CHECK(n == 16, "DENSITY 100: every step (%u)", n);
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 50); listen(7); slot_set(&tracks[7].rh[0], KIND_RH, 1, 100);
    {
        uint8_t a[16];
        listen(7); for (st = 0; st < 16; st++) a[st] = hs[st].n > 0;
        listen_at(7, 1); for (st = 0, bad = 0; st < 16; st++) bad += a[st] != (hs[st].n > 0);
        CHECK(!bad, "LOCK 100: the same hits, pass after pass (%u differ)", bad);
    }
    audit_track(R_MAPS, P_STEPS, 0, 1);
    slot_set(&tracks[7].rh[0], KIND_RH, 3, 100);
    n = listen(7);
    CHECK(n == 4 && hs[0].n && hs[4].n && hs[8].n && hs[12].n, "MAPS at X 0, Y 0, KICK: four on the floor (%u)", n);
    audit_track(R_BYTES, P_STEPS, 0, 1);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) {
        uint32_t v = bytes_value(&tracks[7].rh[0], (seq_pass(7) - 1u) * 16u + st);
        bad += (v * 100u < (uint32_t)slot_get(&tracks[7].rh[0], KIND_RH, 3) * 256u) != (hs[st].n > 0);
    }
    CHECK(!bad, "BYTES: plays where its formula is low enough, exactly (%u off)", bad);

    /* pitch: a hit on every step */
    audit_track(R_STEPS, P_RANDOM, 0, 1);
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 60); slot_set(&tracks[7].pi[0], KIND_PI, 1, 72); slot_set(&tracks[7].pi[0], KIND_PI, 2, 0);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) bad += !(hs[st].n == 1 && hs[st].p[0] >= 60 && hs[st].p[0] <= 72);
    CHECK(n == 16 && !bad, "pitch RANDOM, C4..C5: every note in it (%u off)", bad);
    audit_track(R_STEPS, P_DRUNK, 0, 1);
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 2); slot_set(&tracks[7].pi[0], KIND_PI, 1, 100);
    listen(7); n = listen(7);
    for (j = 1, bad = 0; j < hseq_n; j++) { int32_t d = (int32_t)hseq[j] - (int32_t)hseq[j - 1u]; bad += d > 2 || d < -2 || hseq[j] < 48 || hseq[j] > 72; }
    CHECK(n == 16 && !bad, "DRUNK, STEP 2: each note at most 2 from the last, inside LOW..HIGH (%u off)", bad);
    audit_track(R_STEPS, P_STEPS, 0, 1);                /* track 1 a line, for FOLLOW and CANON */
    clear_track(0); slot_type(0, KIND_RH, 0, R_STEPS); slot_type(0, KIND_PI, 0, P_STEPS); tracks[0].dest = DEST_VOICE; tracks[0].mute = 0;
    for (st = 0; st < 16; st++) { tracks[0].note[st] = (uint8_t)(60 + st); tracks[0].vel[st] = 90; }
    slot_type(7, KIND_PI, 0, P_FOLLOW); slot_set(&tracks[7].pi[0], KIND_PI, 0, 0); slot_set(&tracks[7].pi[0], KIND_PI, 1, 7);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) bad += !(hs[st].n == 1 && hs[st].p[0] == 67 + st);
    CHECK(!bad, "pitch FOLLOW track 1, +7: track 1's note, a fifth up (%u off)", bad);
    slot_type(7, KIND_PI, 0, P_CANON); slot_set(&tracks[7].pi[0], KIND_PI, 0, 0); slot_set(&tracks[7].pi[0], KIND_PI, 1, 2); slot_set(&tracks[7].pi[0], KIND_PI, 2, 12);
    listen(7); n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) bad += !(hs[st].n == 1 && hs[st].p[0] == 72 + (st + 14u) % 16u);
    CHECK(!bad, "pitch CANON track 1, 2 later, +12: its note two steps back, an octave up (%u off)", bad);
    tracks[0].mute = 1;
    audit_track(R_STEPS, P_MARKOV, 0, 1);
    slot_set(&tracks[7].pi[0], KIND_PI, 1, 0);
    listen(7); n = listen(7);
    for (j = 1, bad = 0; j < hseq_n; j++) {            /* each step from one note to the next: one the written line takes */
        uint32_t q, ok = 0;
        for (q = 0; q < 16; q++) ok |= tracks[7].note[q] == hseq[j - 1u] && tracks[7].note[(q + 1u) % 16u] == hseq[j];
        bad += !ok;
    }
    CHECK(n == 16 && !bad, "MARKOV: every move it makes is one the written line makes (%u not)", bad);
    audit_track(R_STEPS, P_GROW, 0, 1);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) {
        uint32_t q, ok = 0;
        for (q = 0; q < tracks[7].pi[0].bits[0]; q++) ok |= tracks[7].pi[0].notes[q] == hs[st].p[0];
        bad += !ok;
    }
    CHECK(n == 16 && !bad, "GROW: every note from the melody its rules grew (%u not)", bad);
    audit_track(R_STEPS, P_CHORDS, 0, 1);
    slot_set(&tracks[7].pi[0], KIND_PI, 1, 4); slot_set(&tracks[7].pi[0], KIND_PI, 2, 4);
    {
        int32_t c0[4], c1[4];
        chord_now(7, &tracks[7].pi[0], c0); n = listen(7); chord_now(7, &tracks[7].pi[0], c1);
        for (st = 0, bad = 0; st < 16; st++)
            for (j = 0; j < hs[st].n; j++) {
                uint32_t q = pc_of(hs[st].p[j]);
                bad += q != pc_of((uint32_t)c0[0]) && q != pc_of((uint32_t)c0[1]) && q != pc_of((uint32_t)c0[2])
                    && q != pc_of((uint32_t)c1[0]) && q != pc_of((uint32_t)c1[1]) && q != pc_of((uint32_t)c1[2]);
            }
        CHECK(n >= 16 && !bad, "CHORDS, ALL: the chord's notes, all three each step (%u notes, %u not in it)", n, bad);
    }

    /* FX: a line through STEPS and STEPS */
    audit_track(R_STEPS, P_STEPS, F_SHIFT, 0);
    f = &tracks[7].fx[0];
    slot_set(f, KIND_FX, 0, 7); slot_set(f, KIND_FX, 1, 1);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) bad += ALINE[st] <= 127u ? !(hs[st].n == 1 && hs[st].p[0] == ALINE[st] + 7) : hs[st].n != 0;
    CHECK(n == 12 && !bad, "SHIFT +7: every note a fifth up (%u off)", bad);
    slot_set(f, KIND_FX, 1, 2);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) if (ALINE[st] <= 127u) bad += hs[st].p[0] != ALINE[st] + (st % 2u ? 0 : 7);
    CHECK(!bad, "EVERY 2: only on every other step (%u off)", bad);
    audit_track(R_STEPS, P_STEPS, F_SCALE, 1);
    for (st = 0; st < 16; st++) tracks[7].note[st] = (uint8_t)(60 + st);   /* chromatic */
    f = &tracks[7].fx[0]; slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 1);   /* C MAJOR */
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) {
        int32_t d = (int32_t)hs[st].p[0] - (60 + (int32_t)st);
        uint32_t q = pc_of(hs[st].p[0]);
        bad += !(hs[st].n == 1 && (q == 0 || q == 2 || q == 4 || q == 5 || q == 7 || q == 9 || q == 11) && d <= 1 && d >= -1);
    }
    CHECK(n == 16 && !bad, "SCALE, C MAJOR: a chromatic run, every note to the nearest in C major (%u off)", bad);
    audit_track(R_STEPS, P_STEPS, F_CHANCE, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 0);
    n = listen(7);
    CHECK(n == 0, "CHANCE 0%%: nothing (%u)", n);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 100);
    n = listen(7);
    CHECK(n == 12, "CHANCE 100%%: all of it (%u)", n);
    audit_track(R_STEPS, P_STEPS, F_MIRROR, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 0); slot_set(&tracks[7].fx[0], KIND_FX, 1, 60);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) if (ALINE[st] <= 127u) bad += !(hs[st].n == 1 && hs[st].p[0] == 120 - ALINE[st]);
    CHECK(n == 12 && !bad, "MIRROR, INVERT round C4: every note turned over (%u off)", bad);
    audit_track(R_STEPS, P_STEPS, F_PATH, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 1);
    n = listen(7);
    for (j = 0, k = 16, bad = 0; j < hseq_n; j++) { do k--; while (k > 0 && ALINE[k] > 127u); bad += hseq[j] != ALINE[k]; }
    CHECK(n == 12 && !bad, "PATH BACKWARD: the line from its end (%u off)", bad);
    audit_track(R_STEPS, P_STEPS, F_ROTATE, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 3); slot_set(&tracks[7].fx[0], KIND_FX, 1, 0);
    n = listen(7);
    {
        uint32_t want[16], m = 0;
        for (j = 0; j < 16; j++) { uint32_t q = (j + 16u - 3u) % 16u; if (ALINE[q] <= 127u) want[m++] = ALINE[q]; }
        for (j = 0, bad = 0; j < m && j < hseq_n; j++) bad += hseq[j] != want[j];
        CHECK(n == 12 && !bad, "ROTATE BY 3: the line three steps round (%u off)", bad);
    }
    audit_track(R_STEPS, P_STEPS, F_RATCHET, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 4); slot_set(&tracks[7].fx[0], KIND_FX, 1, 100);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) if (ALINE[st] <= 127u) { for (j = 0; j < hs[st].n; j++) bad += hs[st].p[j] != ALINE[st]; bad += hs[st].n != 4; }
    CHECK(n == 48 && !bad, "RATCHET 4, 100%%: each note four times in its step (%u notes, %u off)", n, bad);
    audit_track(R_STEPS, P_STEPS, F_ECHO, 0);
    f = &tracks[7].fx[0]; slot_set(f, KIND_FX, 1, 3); slot_set(f, KIND_FX, 2, 40); slot_set(f, KIND_FX, 3, 12);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) if (ALINE[st] <= 127u) {
        bad += hs[st].n != 4;
        for (j = 1; j < hs[st].n; j++) bad += !(hs[st].p[j] == ALINE[st] + 12u * j && hs[st].v[j] < hs[st].v[j - 1u] && hs[st].at[j] > hs[st].at[j - 1u]);
    }
    CHECK(n == 48 && !bad, "ECHO, 3 REPEATS, +12: each note back three times, later, quieter, an octave up each (%u off)", bad);
    audit_track(R_STEPS, P_STEPS, F_HARMONY, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 0); slot_set(&tracks[7].fx[0], KIND_FX, 1, 0);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) if (ALINE[st] <= 127u) {
        int32_t d = hs[st].n == 2 ? (int32_t)hs[st].p[1] - (int32_t)hs[st].p[0] : 0;
        bad += !(hs[st].n == 2 && hs[st].p[0] == ALINE[st] && (d == 3 || d == 4));
    }
    CHECK(n == 24 && !bad, "HARMONY, A THIRD ABOVE: each note and a third over it (%u off)", bad);
    audit_track(R_STEPS, P_STEPS, F_GRACE, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 0); slot_set(&tracks[7].fx[0], KIND_FX, 1, 100);
    n = listen(7);
    for (st = 0, bad = 0; st < 16; st++) if (ALINE[st] <= 127u) bad += !(hs[st].n == 2 && hs[st].v[0] < hs[st].v[1] && hs[st].p[1] == ALINE[st]);
    CHECK(n == 24 && !bad, "GRACE, FLAM: a quiet note just before each (%u off)", bad);
    audit_track(R_STEPS, P_STEPS, F_CONNECT, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 100);
    n = listen(7);
    CHECK(n == 16 && hs[3].n && hs[7].n && hs[11].n, "CONNECT 100%%: every rest gets a note leading on (%u)", n);
    audit_track(R_STEPS, P_STEPS, F_GHOSTS, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 100); slot_set(&tracks[7].fx[0], KIND_FX, 1, 30);
    n = listen(7);
    CHECK(n == 16 && hs[3].v[0] == 30 && hs[7].v[0] == 30 && hs[0].v[0] == 100, "GHOSTS 100%%: the rests get quiet notes, at 30 (%u)", n);
    audit_track(R_STEPS, P_STEPS, F_DYNAMIC, 1);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 0); slot_set(&tracks[7].fx[0], KIND_FX, 1, 100);
    n = listen(7);
    for (j = 1, bad = 0; j < hseq_n; j++) bad += hseq_v[j] < hseq_v[j - 1u];
    CHECK(n == 16 && !bad && hseq_v[15] > hseq_v[0], "DYNAMIC, RISE: louder step by step (%u to %u)", hseq_v[0], hseq_v[15]);
    audit_track(R_STEPS, P_STEPS, F_SHUFFLE, 0);
    n = listen(7);
    {
        uint32_t ca[128], cb[128];
        memset(ca, 0, sizeof ca); memset(cb, 0, sizeof cb);
        for (st = 0; st < 16; st++) if (ALINE[st] <= 127u) ca[ALINE[st]]++;
        for (j = 0; j < hseq_n; j++) cb[hseq[j] & 127u]++;
        CHECK(n == 12 && !memcmp(ca, cb, sizeof ca), "SHUFFLE: the same notes, in another order");
    }
    audit_track(R_STEPS, P_STEPS, F_CLIMB, 0);
    f = &tracks[7].fx[0]; slot_set(f, KIND_FX, 0, 2); slot_set(f, KIND_FX, 1, 12); slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 3, 1);
    {
        uint8_t a = 0, b = 0;
        listen(7); a = hs[0].p[0]; listen_at(7, 1); b = hs[0].p[0];
        CHECK(b == a + 2 || (a == ALINE[0] + 12 && b == ALINE[0]), "CLIMB +2: each pass two up, back after 12 (%u then %u)", a, b);
    }
    audit_track(R_STEPS, P_STEPS, F_ERODE, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 25); slot_set(&tracks[7].fx[0], KIND_FX, 1, 0); slot_set(&tracks[7].fx[0], KIND_FX, 2, 0);
    {
        uint32_t a = listen(7), b = listen_at(7, 1), c2 = listen_at(7, 1), d = listen_at(7, 1), e = listen_at(7, 1);
        CHECK(a >= b && b >= c2 && c2 >= d && d >= e && a > e && e == 0, "ERODE 25%%, FLOOR 0, no BLOOM: notes fall away pass by pass, to none (%u %u %u %u %u)", a, b, c2, d, e);
    }
    if (running) btn(HB_BTN_PLAY);
    voice_all_off(); run_ms(2000, 0);
    memcpy(tracks, was, sizeof was);                     /* (the set as the rest expects it) */
    (void)mute; (void)ntr0; (void)root0; (void)mood0;
    set = set0;
    seq_preview();
}

static void clear_test(void)                            /* removing steps, clearing, undo */
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    uint8_t snd[NS];
    uint32_t k, r, found;
    uint16_t dst = 0x1000u | 7u << 8 | 1u << 4 | 0u;
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    set.ntracks = 8;
    audit_track(R_STEPS, P_STEPS, F_SHIFT, 0);
    slot_type(7, KIND_RH, 1, R_RANDOM);
    for (k = 0; k < 16; k++) { tracks[7].vel[k] = (uint8_t)(10 + k); tracks[7].late[k] = (uint8_t)k; }
    memset(tracks[7].rh[1].bits, 0, sizeof tracks[7].rh[1].bits);
    tracks[7].rh[1].bits[0] = 0x10;                     /* (its dice: step 5) */
    for (r = 0; r < NROUTE; r++) route_remove(r);
    CHECK(route_turn(1, dst, 30) >= 0, "a route to rhythm 2 of track 8");
    memcpy(snd, tracks[7].snd, NS);
    home(); enc(HB_ENC_ALGORITHM, 7); btn(HB_BTN_SEQ);

    /* steps held + OCT-: they go, the rest move up */
    key(WK[1], 1); key(WK[2], 1); run_ms(20, 0);
    shot("seq-held-steps");
    btn(HB_BTN_OCT_DOWN);
    key(WK[1], 0); key(WK[2], 0); run_ms(20, 0);
    CHECK(tracks[7].len == 14 && tracks[7].note[0] == ALINE[0] && tracks[7].note[1] == ALINE[3] && tracks[7].note[2] == ALINE[4]
          && tracks[7].vel[2] == 14 && tracks[7].late[2] == 4 && tracks[7].note[13] == ALINE[15] && tracks[7].note[14] == REST,
          "steps 2 and 3 held, OCT-: gone, the rest one place up, each with all its own (%u steps)", tracks[7].len);
    CHECK(tracks[7].rh[1].bits[0] == 0x04, "and a module's memory of each step with them (RANDOM's dice: %02X)", tracks[7].rh[1].bits[0]);
    down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
    CHECK(tracks[7].len == 16 && tracks[7].note[1] == ALINE[1] && tracks[7].vel[2] == 12 && tracks[7].rh[1].bits[0] == 0x10, "SEL + OCT+: undone");
    down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
    CHECK(tracks[7].len == 14, "again: redone");
    down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
    CHECK(tracks[7].len == 16, "and undone again");

    /* SEL + OCT- held */
    down(HB_BTN_SEL); down(HB_BTN_OCT_DOWN); run_ms(500, 0); up(HB_BTN_OCT_DOWN); up(HB_BTN_SEL);
    CHECK(tracks[7].note[0] == ALINE[0], "SEL + OCT- for half a second: nothing cleared");
    down(HB_BTN_SEL); down(HB_BTN_OCT_DOWN); run_ms(1150, 0);
    shot("sel-clearing");
    up(HB_BTN_OCT_DOWN); up(HB_BTN_SEL);
    for (k = 0, r = 0; k < MAXSTEP; k++) r += tracks[7].note[k] <= 127u || tracks[7].vel[k] != 100u || tracks[7].late[k];
    CHECK(!r && tracks[7].len == 16 && tracks[7].rh[1].type == R_RANDOM && tracks[7].fx[0].type == F_SHIFT,
          "held a second: every step empty, its settings as new; the modules stay (%u left)", r);
    down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
    CHECK(tracks[7].note[0] == ALINE[0] && tracks[7].vel[3] == 13, "SEL + OCT+: the steps back");
    down(HB_BTN_SEL); down(HB_BTN_OCT_DOWN); run_ms(2200, 0); up(HB_BTN_OCT_DOWN); up(HB_BTN_SEL);
    for (r = 0, found = 0; r < NROUTE; r++) found |= routes[r].src && routes[r].dest == dst;
    CHECK(tracks[7].rh[0].type == R_STEPS && tracks[7].pi[0].type == P_STEPS && !tracks[7].rh[1].type && !tracks[7].fx[0].type
          && tracks[7].note[0] == REST && tracks[7].len == 16 && !memcmp(snd, tracks[7].snd, NS) && !found,
          "held two seconds: the whole track, STEPS and STEPS, its sound kept, its routes gone");
    down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
    for (r = 0, found = 0; r < NROUTE; r++) found |= routes[r].src && routes[r].dest == dst;
    CHECK(tracks[7].rh[1].type == R_RANDOM && tracks[7].fx[0].type == F_SHIFT && tracks[7].note[0] == ALINE[0] && found,
          "one undo: all of it back, the steps, the modules, the route");
    home(); enc(HB_ENC_ALGORITHM, -7);
    for (r = 0; r < NROUTE; r++) route_remove(r);
    memcpy(tracks, was, sizeof was);
    set = set0;
    seq_preview();
}

/* ---- the drum machine: a kit on a track, its 8 lanes, their modules from the shared pool ---- */
static uint32_t lane_hits(uint32_t l, uint32_t *steps)   /* a whole pass of lane l, as its voice was given it: hits; steps: bits */
{
    uint32_t st, n = 0;
    listen(NTRACK + l);
    *steps = 0;
    for (st = 0; st < 32u; st++) if (hs[st].n) { n += hs[st].n; *steps |= 1u << st; }
    return n;
}
uint32_t voice_held_of(uint32_t t, uint32_t *note, uint32_t *lane_v);
float voice_lane_pitch(uint32_t l);
static uint32_t first_on(uint32_t note, uint32_t from, uint32_t nth)   /* the nth MIDI note on of a note, from mrec[from] (0: none) */
{
    uint32_t i;
    for (i = from; i < mrec_n; i++) if ((mrec[i].st & 0xF0u) == 0x90u && mrec[i].d1 == note && mrec[i].d2 && !nth--) return mrec[i].at + 1u;
    return 0;
}
static void drift_test(void)                            /* DRIFT: a lane a little slow or fast, its pitch with it; PLAY: together */
{
    uint32_t i, s, n, a, b, c, d, t0, t1;
    char nm[24];
    hush();
    if (running) btn(HB_BTN_PLAY);
    seq_plain(); free_keys();
    set.ntracks = 4; set.tempo = 120;
    CHECK(kit_load(0, 0) == 0 && kit_track() == 0u, "LANES on track 1");
    trk_lock[0] = KY_FREE;
    for (i = 0; i < NLANE; i++) { lanes[i].mute = i > 1u; lanes[i].len = 16; lanes[i].div = 1; lanes[i].dest = DEST_BOTH; lane_drift[i] = 0; }
    for (i = 0; i < 2u; i++) for (s = 0; s < MAXSTEP; s++) { lanes[i].note[s] = REST; lanes[i].gate[s] = 2; lanes[i].miss[s] = 0; lanes[i].late[s] = 0; }
    for (s = 0; s < 16u; s++) lanes[0].note[s] = s ? 48u : 50u;   /* (lane 1: every step, its first a D) */
    lanes[1].note[0] = 55;                              /* (lane 2: its first step only, on the clock) */
    tracks[0].dest = DEST_BOTH;

    /* HOME > LANES, knob 4: DRIFT, fine near 0 */
    for (i = 0; i < 12u && ui_where() != 1u; i++) btn(HB_BTN_HOME);
    enc(HB_ENC_ALGORITHM, -9);
    CHECK(ui_where() == 1u && ui_edit() == NTRACK, "HOME > LANES, lane 1 (%04X)", ui_where());
    enc(HB_ENC_KNOB4, 1);
    CHECK(lane_drift[0] == 1 && drift_pct(1) == 1u && drift_speed(0) > 1.00049f && drift_speed(0) < 1.00051f, "DRIFT, one right: +0.05 %%");
    enc(HB_ENC_KNOB4, 40);
    CHECK(lane_drift[0] == DRIFT_N && drift_speed(0) > 1.0999f && drift_speed(0) < 1.1001f, "as far as +10 %%");
    enc(HB_ENC_KNOB4, -28);
    CHECK(lane_drift[0] == -12 && drift_speed(0) > 0.9699f && drift_speed(0) < 0.9701f, "-3 %%: 97 %% as fast");
    for (i = 0, n = 0; i <= DRIFT_N; i++) n += i && drift_pct((int32_t)i) <= drift_pct((int32_t)i - 1);
    CHECK(!n, "each place further than the one before");
    shot("home-lanes-drift");

    /* its time: each step 1/0.97 as long; lane 2 on the clock */
    mrec_n = 0;
    btn(HB_BTN_PLAY); run_ms(4300, 0); btn(HB_BTN_PLAY); run_ms(100, 0);
    a = first_on(50, 0, 0); b = first_on(55, 0, 0); c = first_on(50, 0, 1); d = first_on(55, 0, 1);
    CHECK(a && b && a == b, "PLAY: both lanes' first steps together (%u, %u)", a, b);
    CHECK(c && d && c > d + 2400u && c < d + 3100u, "a pass on: lane 1 later, 16 x 3 %% of a 16th (%d samples)", (int)c - (int)d);
    for (i = 0, n = 0, t0 = 0, t1 = 0; i < mrec_n; i++)
        if ((mrec[i].st & 0xF0u) == 0x90u && mrec[i].d2 && (mrec[i].d1 == 48u || mrec[i].d1 == 50u)) { if (!n) t0 = mrec[i].at; t1 = mrec[i].at; n++; }
    {
        float r = n > 1u ? (float)(t1 - t0) / (float)(n - 1u) / (44100.0f * 0.125f) : 0.0f;
        CHECK(r > 1.025f && r < 1.037f, "its steps: 1/0.97 of a 16th apart on average (%.4f, %u notes)", r, n);
    }
    for (i = 0, s = 0; i < mrec_n; i++) s += (mrec[i].st & 0xF0u) == 0x90u && mrec[i].d2 && mrec[i].d1 != 48u && mrec[i].d1 != 50u && mrec[i].d1 != 55u;
    CHECK(n > 20u && !s, "MIDI: its notes as written, in tune (%u others)", s);
    {
        float p = voice_lane_pitch(0), q = voice_lane_pitch(1);
        CHECK(p < -0.52f && p > -0.535f && q == 0.0f, "its voice: as tape, 12 log2 0.97 = -0.527 semitones (%.4f; lane 2 %.2f)", p, q);
    }
    mrec_n = 0;                                         /* PLAY again: together again */
    btn(HB_BTN_PLAY); run_ms(300, 0); btn(HB_BTN_PLAY); run_ms(100, 0);
    a = first_on(50, 0, 0); b = first_on(55, 0, 0);
    CHECK(a && a == b, "PLAY again: together (%u, %u)", a, b);
    lane_drift[0] = 0; mrec_n = 0;                      /* back to 0: on the clock again */
    btn(HB_BTN_PLAY); run_ms(2300, 0); btn(HB_BTN_PLAY); run_ms(100, 0);
    c = first_on(50, 0, 1); d = first_on(55, 0, 1);
    CHECK(c && c == d, "DRIFT 0: on the clock, a pass on together (%u, %u)", c, d);
    {
        float p = voice_lane_pitch(0);
        CHECK(p == 0.0f, "and in tune (%.3f)", p);
    }
    lane_drift[0] = 12; mrec_n = 0;                     /* fast: +3 % */
    btn(HB_BTN_PLAY); run_ms(2300, 0); btn(HB_BTN_PLAY); run_ms(100, 0);
    c = first_on(50, 0, 1); d = first_on(55, 0, 1);
    CHECK(c && d && d > c + 2400u && d < c + 3100u, "+3 %%: a pass on, lane 1 earlier (%d samples)", (int)d - (int)c);
    lanes[0].div = (uint8_t)div_code(13); lane_drift[0] = -16;   /* (a slow DIVIDER: 1/0.9 of 16 16ths a step) */
    mrec_n = 0;
    btn(HB_BTN_PLAY); run_ms(4800, 0); btn(HB_BTN_PLAY); run_ms(100, 0);
    a = first_on(50, 0, 0); b = first_on(48, 0, 0);
    CHECK(a && b && b > a + 96500u && b < a + 99500u, "DIVIDER 16, -10 %%: its next step 16 / 0.9 16ths on, 98000 samples (%d)", (int)b - (int)a);
    lanes[0].div = (uint8_t)div_code(1); lane_drift[0] = 4;   /* (a fast DIVIDER: 1/3) */
    mrec_n = 0;
    btn(HB_BTN_PLAY); run_ms(1000, 0); btn(HB_BTN_PLAY); run_ms(100, 0);
    for (i = 0, n = 0; i < mrec_n; i++) n += (mrec[i].st & 0xF0u) == 0x90u && mrec[i].d2 && (mrec[i].d1 == 48u || mrec[i].d1 == 50u);
    CHECK(n >= 23u && n <= 25u, "DIVIDER 1/3, +0.2 %%: three steps a 16th, a little more (%u in 1 s)", n);
    lanes[0].div = 1;

    /* saved with the set; a new set: none */
    lane_drift[0] = -7; lane_drift[5] = 3;
    CHECK(seq_save() == 0, "saved");
    lane_drift[0] = lane_drift[5] = 0;
    CHECK(seq_load() == 0 && lane_drift[0] == -7 && lane_drift[5] == 3 && !lane_drift[1], "loaded: each lane's DRIFT");
    seq_plain();
    CHECK(!lane_drift[0] && !lane_drift[5], "a new set: no DRIFT");
    (void)nm;
    hush();
}
static void lanes_test(void)                            /* LANES: a lane any engine, ringing on; HOLD; the KEY; MIDI; HOME > LANES, DICE */
{
    uint32_t l, s, n, i, note, lv, k, bad, hits, pcs;
    uint8_t was[MAXSTEP];
    hush();
    if (running) btn(HB_BTN_PLAY);
    seq_plain(); free_keys();
    set.ntracks = 4; set.tempo = 120; set.key_root = 0; set.mood = 1;   /* (C major) */
    CHECK(kit_load(0, 0) == 0 && kit_track() == 0u, "LANES on track 1");
    for (l = 1; l < NLANE; l++) lanes[l].mute = 1;
    home(); enc(HB_ENC_ALGORITHM, -9);
    btn(HB_BTN_ENV); enc(HB_ENC_SELECT, -20);
    CHECK(ui_edit() == NTRACK + 0u && ui_where() == (5u << 8 | 0u), "ENV: lane 1, its first page (%04X)", ui_where());
    CHECK(lanes[0].snd[S_ENGINE] == E_RESON, "AIRPORT's lane 1: a RESONATOR");
    enc(HB_ENC_KNOB1, -1);
    CHECK(lanes[0].snd[S_ENGINE] == E_SWARM, "ENGINE, down one: SWARM");
    enc(HB_ENC_KNOB1, -1);
    CHECK(lanes[0].snd[S_ENGINE] == E_FM, "down again: FM, past the drums (none here)");
    enc(HB_ENC_KNOB1, 1);
    shot("lanes-env");
    enc(HB_ENC_PRESETS, 1);
    for (i = 0; i < 6u; i++) { turn(HB_ENC_PRESETS, 1); CHECK(lanes[0].snd[S_ENGINE] != E_DRUMS && lanes[0].snd[S_PRESET], "PRESETS: a factory sound, never a drum"); }
    btn(HB_BTN_EDIT);
    k = sound_preset_of("HALO");
    sound_preset(lanes[0].snd, k);
    CHECK(lanes[0].snd[S_ENGINE] != E_DRUMS && lanes[0].snd[A_AR] > 40u, "HALO on lane 1: a long release");
    enc(HB_ENC_SELECT, 30);
    CHECK((ui_where() & 255u) < 20u, "its engine's pages (no MORPH)");

    /* a synth lane: its notes ring on, each its own voice; in the LANES track's KEY; MIDI on its channel */
    for (s = 0; s < MAXSTEP; s++) lanes[0].note[s] = REST;
    lanes[0].len = 8; lanes[0].div = 1;
    lanes[0].note[0] = 60; lanes[0].note[1] = 61; lanes[0].note[2] = 67; lanes[0].gate[0] = lanes[0].gate[1] = lanes[0].gate[2] = 64;   /* (4 steps each) */
    lanes[0].vel[0] = lanes[0].vel[1] = lanes[0].vel[2] = 100;
    trk_lock[0] = KY_KEY;
    midi_cfg.ch[0] = 4; tracks[0].dest = DEST_BOTH; lanes[0].dest = DEST_BOTH;
    mrec_n = 0;
    btn(HB_BTN_PLAY);
    while (pos[NTRACK] != 2u) run_ms(2, 0);
    run_ms(30, 0);
    n = voice_held_of(NTRACK, &note, &lv);
    CHECK(n >= 3u && !lv, "three notes held at once, each its own voice from the pool (%u)", n);
    for (i = 0, bad = 0, hits = 0; i < heard_n && i < NHEARD_LOG; i++) {
        const heard_t *g = &heard_log[(heard_n - 1u - i) % NHEARD_LOG];
        if (g->t != NTRACK) continue;
        hits++; bad += g->pitch == 61u;
        if (hits >= 3u) break;
    }
    CHECK(hits >= 3u && !bad, "C#: pulled into the LANES track's KEY, C major (%u of %u)", bad, hits);
    for (i = 0, k = 0; i < mrec_n; i++) if (mrec[i].st == (0x90u | 4u) && mrec[i].d1 == 60u) k++;
    CHECK(k >= 1u, "MIDI: its real notes, on the LANES track's channel (5)");
    btn(HB_BTN_PLAY);
    hush();
    for (s = 0; s < 8u; s++) { lanes[0].note[s] = (uint8_t)(60u + s * 2u); lanes[0].gate[s] = 80; }   /* (8 long notes at once) */
    btn(HB_BTN_PLAY);
    while (pos[NTRACK] != 7u) run_ms(2, 0);
    run_ms(30, 0);
    n = voice_held_of(NTRACK, &note, &lv);
    btn(HB_BTN_PLAY);
    CHECK(n >= 3u && n <= 5u, "eight long notes: at most five of the ten ring for the lanes, the oldest taken (%u held)", n);
    lanes[0].note[3] = lanes[0].note[4] = lanes[0].note[5] = lanes[0].note[6] = lanes[0].note[7] = REST;
    lanes[0].note[0] = 60; lanes[0].note[1] = 61; lanes[0].note[2] = 67; lanes[0].gate[0] = lanes[0].gate[1] = lanes[0].gate[2] = 64;
    hush();

    /* HOLD: one voice, held, gliding to each step's note */
    btn(HB_BTN_SEQ); enc(HB_ENC_SELECT, 9);
    CHECK(ui_where() == (1u << 8 | 2u), "SEQ: the lane's page (%04X)", ui_where());
    enc(HB_ENC_KNOB4, 1);
    CHECK(LANE_HELD(0), "HOLD on (MUTE's place)");
    shot("lanes-hold");
    lanes[0].note[1] = REST;
    btn(HB_BTN_PLAY);
    while (pos[NTRACK] != 0u) run_ms(2, 0);
    run_ms(30, 0);
    n = voice_held_of(NTRACK, &note, &lv);
    CHECK(n == 1u && lv && note == 60u, "a held lane: its one voice, held (%u, %u)", n, note);
    while (pos[NTRACK] != 2u) run_ms(2, 0);
    run_ms(30, 0);
    n = voice_held_of(NTRACK, &note, &lv);
    CHECK(n == 1u && lv && note == 67u, "the next note: the same voice, gliding on to it (%u, %u)", n, note);
    while (pos[NTRACK] != 5u) run_ms(2, 0);
    n = voice_held_of(NTRACK, &note, &lv);
    CHECK(n == 1u, "past its gate: still held (%u)", n);
    lanes[0].mute = 1; run_ms(40, 0);
    CHECK(voice_held_of(NTRACK, &note, &lv) == 0u, "muted: let go");
    lanes[0].mute = 0;
    btn(HB_BTN_PLAY);
    run_ms(40, 0);
    CHECK(voice_held_of(NTRACK, &note, &lv) == 0u, "stopped: let go");
    enc(HB_ENC_KNOB4, -1);
    hush();

    /* a synth lane chosen: the keys play it */
    btn(HB_BTN_ENV);
    key(4, 1); run_ms(40, 0);                           /* (key 4: A3) */
    n = voice_held_of(NTRACK, &note, &lv);
    CHECK(n == 1u && note == 57u, "a key: lane 1's sound, its note (%u, %u)", n, note);
    key(4, 0); run_ms(40, 0);
    CHECK(voice_held_of(NTRACK, &note, &lv) == 0u, "let go: its note too");

    /* the DIVIDER, slower: 16, a step a bar */
    for (s = 0; s < 16u; s++) { lanes[0].note[s] = 60; lanes[0].gate[s] = 2; }
    lanes[0].len = 16; lanes[0].div = 16;
    btn(HB_BTN_PLAY); run_ms(300, 0);
    k = heard_n; run_ms(8000, 0);
    for (i = k, n = 0; i != heard_n; i++) n += heard_log[i % NHEARD_LOG].t == NTRACK;
    btn(HB_BTN_PLAY);
    CHECK(n >= 3u && n <= 5u, "DIVIDER 16: a step a bar (%u in 4 bars)", n);
    lanes[0].div = 1;

    /* HOME > LANES: the 8 at once; mutes at the next bar; STEPS twice */
    for (l = 1; l < NLANE; l++) lanes[l].mute = 0;
    home(); btn(HB_BTN_HOME);
    CHECK(ui_where() == 1u && ui_track() == 0u, "HOME again: LANES, the LANES track chosen (%04X)", ui_where());
    enc(HB_ENC_ALGORITHM, 2);
    CHECK(ui_edit() == NTRACK + 2u, "ALGO: lane 3");
    k = lanes[2].len;
    enc(HB_ENC_KNOB1, 1);
    CHECK(lanes[2].len == k + 1u, "STEPS: one more (%u)", lanes[2].len);
    run_ms(400, 0);
    down(HB_BTN_SEL); enc(HB_ENC_KNOB1, 1); up(HB_BTN_SEL);
    CHECK(lanes[2].len == (k + 1u) * 2u, "SEL + STEPS: twice as long (%u)", lanes[2].len);
    lanes[2].len = 16;
    btn(HB_BTN_PLAY);
    while (pos[NTRACK + 2] != 3u) run_ms(2, 0);
    tap(BK[2]);
    CHECK(!lanes[2].mute && (mq_set ^ mq_seen) == 4u, "black key 3: lane 3 muted at the bar, not yet");
    shot("home-lanes");
    while (pos[NTRACK + 2] != 1u) run_ms(2, 0);
    CHECK(lanes[2].mute && (mq_set ^ mq_seen) == 0u, "the bar: muted");
    tap(BK[2]);
    tap(BK[2]);
    while (pos[NTRACK + 2] != 1u) run_ms(2, 0);
    CHECK(lanes[2].mute, "pressed twice: back as it was (still muted)");
    btn(HB_BTN_PLAY);
    tap(BK[2]);
    CHECK(!lanes[2].mute, "stopped: at once");

    /* HOME > DICE: the LANES' track's black key rolls every lane that plays, in the key (the muted ones stay); no way back */
    for (k = 0; k < 7u; k++) btn(HB_BTN_HOME);
    CHECK(ui_where() == 8u, "HOME, seven more: DICE (%04X)", ui_where());
    {
        uint8_t was1[MAXSTEP], was2[MAXSTEP];
        uint32_t rolls = 0;
        DICE_WHAT = 0; dice_snd = 0;
        lanes[0].mute = lanes[2].mute = 0; lanes[1].mute = 1;
        for (s = 0; s < MAXSTEP; s++) { was[s] = lanes[0].note[s]; was1[s] = lanes[1].note[s]; was2[s] = lanes[2].note[s]; }
        tap(BK[0]);
        pcs = pcs_of(0, 1);
        for (l = 0, bad = 0, hits = 0; l < 3u; l += 2u)
            for (s = 0; s < 16u; s++) if (lanes[l].note[s] <= 127u) { hits++; bad += !(pcs >> (lanes[l].note[s] % 12u) & 1u); }
        CHECK(hits >= 2u && !bad && memcmp(was, lanes[0].note, MAXSTEP) && memcmp(was2, lanes[2].note, MAXSTEP) && !memcmp(was1, lanes[1].note, MAXSTEP),
              "black key 1 (LANES): lanes 1 and 3 rolled, in C major (%u, %u off); lane 2, muted, as it was", hits, bad);
        shot("home-dice");
        for (s = 0; s < MAXSTEP; s++) was[s] = lanes[0].note[s];
        enc(HB_ENC_PRESETS, -1);
        CHECK(!memcmp(was, lanes[0].note, MAXSTEP), "PRESETS left: the lanes' roll has no way back (as it is)");
        for (i = 0, k = 0; i < 6u; i++) {
            for (s = 0; s < MAXSTEP; s++) { was[s] = lanes[0].note[s]; was2[s] = lanes[2].note[s]; }
            enc(HB_ENC_PRESETS, 1);
            for (s = 0; s < 16u; s++) if (lanes[0].note[s] <= 127u) k += !(pcs >> (lanes[0].note[s] % 12u) & 1u);
            rolls += memcmp(was, lanes[0].note, MAXSTEP) != 0 || memcmp(was2, lanes[2].note, MAXSTEP) != 0;
        }
        CHECK(!k && rolls >= 5u, "PRESETS right: again, each time new notes in the key (%u off, %u of 6)", k, rolls);
    }

    /* kept: each lane's engine and HOLD */
    lanes[3].dest = (uint8_t)(DEST_BOTH | LANE_HOLD); sound_engine(lanes[3].snd, E_RESON);
    for (i = 0; i < NFX; i++) slot_type(NTRACK + 5, KIND_FX, i, 0);
    slot_type(NTRACK + 5, KIND_FX, 0, F_SPEED);         /* (an FX past the 32nd: a set with one was refused) */
    CHECK(seq_save() == 0, "saved");
    lanes[3].dest = DEST_VOICE; lanes[3].snd[S_ENGINE] = E_DRUMS;
    CHECK(seq_load() == 0 && lanes[3].snd[S_ENGINE] == E_RESON && LANE_HELD(3) && slot_of(NTRACK + 5, KIND_FX, 0)->type == F_SPEED,
          "loaded: lane 4 a RESONATOR, HOLD on; lane 6's SPEED (an FX past the 32nd) kept");
    hush();
}

static void kit_test(void)                              /* LANES (no drums: RECESS plays them): a set of 8 synth lanes on a track */
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    uint32_t k, l, n, st, i, bits, before, notes;
    uint8_t mute[NTRACK];
    double a, b;
    char why[80] = "";
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    set.ntracks = 8;
    for (k = 0; k < NTRACK; k++) { mute[k] = tracks[k].mute; tracks[k].mute = k != 4u; }
    clear_track(4);
    tracks[4].dest = DEST_VOICE;
    for (st = 0; st < 16; st++) tracks[4].note[st] = 60;   /* (its own steps: they must not play while it's LANES) */
    slot_add(4, KIND_RH); slot_add(4, KIND_PI);

    /* a set of 8, from ENV's PRESETS on track 5: past the sounds */
    home(); enc(HB_ENC_ALGORITHM, -7); enc(HB_ENC_ALGORITHM, 4);
    CHECK(ui_track() == 4, "ALGO: track 5");
    btn(HB_BTN_ENV);
    for (i = 0; i < 300u && kit_track() != 4u; i++) turn(HB_ENC_PRESETS, 1);
    btn(HB_BTN_EDIT);                                   /* (kept) */
    trk_lock[4] = KY_FREE;                              /* (the notes as written, for the checks below) */
    for (l = 0, n = 0; l < NLANE; l++) n += lanes[l].snd[S_ENGINE] == E_DRUMS;
    CHECK(kit_track() == 4 && !n && lanes[0].snd[S_ENGINE] == E_RESON && lanes[2].snd[S_ENGINE] == E_SWARM && !strcmp(kit_name(set.spare[1]), "AIRPORT"),
          "ENV, PRESETS past the sounds: LANES, AIRPORT, on track 5: resonators and swarms, no drums (%u)", kit_track());
    for (l = 0, n = 0, notes = 0; l < NLANE; l++) {
        uint32_t m = 0;
        for (st = 0; st < 16u; st++) m += lanes[l].note[st] <= 127u;
        n += slot_of(NTRACK + l, KIND_RH, 0)->type == R_STEPS && m > 0u;
        notes += m;
    }
    CHECK(kit_used() == NLANE && n == NLANE, "first: each lane its STEPS (%u of the pool) and a few notes, rolled by its sound (%u lanes, %u notes)",
          kit_used(), n, notes);
    shot("kit-env");

    /* it plays its lanes, on the ten's voices; not its own steps */
    for (l = 0; l < NLANE; l++) for (st = 0; st < MAXSTEP; st++) lanes[l].note[st] = REST;
    for (st = 0; st < 16u; st += 4u) { lanes[0].note[st] = 48; lanes[0].gate[st] = 4; }
    lanes[1].note[4] = 55; lanes[1].note[12] = 55;
    for (st = 2; st < 16u; st += 4u) { lanes[3].note[st] = 60; lanes[3].gate[st] = 2; }
    played[4] = 0;
    n = lane_hits(0, &bits);
    CHECK(n == 4 && bits == 0x1111u, "lane 1: 4 hits, steps 1 5 9 13 (%u, %04X)", n, bits);
    n = lane_hits(1, &bits);
    CHECK(n == 2 && bits == 0x1010u, "lane 2: steps 5 and 13 (%u, %04X)", n, bits);
    n = lane_hits(3, &bits);
    CHECK(n == 4 && bits == 0x4444u, "lane 4: the offbeats (%u, %04X)", n, bits);
    CHECK(!played[4], "the track's own steps: silent while it's LANES");
    CHECK(screen_agrees(NTRACK + 3, why), "lane 4: what the screen said is what the voice got: %s", why);
    lanes[0].mute = 1;
    n = lane_hits(0, &bits);
    CHECK(n == 0, "a lane muted: silent (%u)", n);
    lanes[0].mute = 0;
    tracks[4].mute = 1;
    n = lane_hits(3, &bits);
    CHECK(n == 0, "the LANES track muted: every lane silent (%u)", n);
    tracks[4].mute = 0;
    btn(HB_BTN_PLAY);

    /* modules on lanes: EUCLID on lane 3, a RATCHET on lane 4, a pitch module on lane 6 */
    slot_type(NTRACK + 2, KIND_RH, 0, R_EUCLID);
    slot_set(slot_of(NTRACK + 2, KIND_RH, 0), KIND_RH, 0, 5);
    n = lane_hits(2, &bits);
    CHECK(n == 5, "lane 3's EUCLID, 5 of 16: 5 hits (%u)", n);
    k = (uint32_t)slot_add(NTRACK + 3, KIND_FX);
    slot_type(NTRACK + 3, KIND_FX, k, F_RATCHET);
    slot_set(slot_of(NTRACK + 3, KIND_FX, k), KIND_FX, 0, 3); slot_set(slot_of(NTRACK + 3, KIND_FX, k), KIND_FX, 1, 100);
    n = lane_hits(3, &bits);
    CHECK(n == 12, "lane 4's RATCHET 3: 12 notes (%u)", n);
    for (st = 0; st < 16; st += 4) lanes[5].note[st] = 48;
    k = (uint32_t)slot_add(NTRACK + 5, KIND_PI);
    slot_type(NTRACK + 5, KIND_PI, k, P_RANDOM);
    slot_set(slot_of(NTRACK + 5, KIND_PI, k), KIND_PI, 0, 53); slot_set(slot_of(NTRACK + 5, KIND_PI, k), KIND_PI, 1, 53);
    for (st = 0; st < MAXSTEP; st++) slot_of(NTRACK + 5, KIND_PI, k)->notes[st] = 53;
    lane_hits(5, &bits);
    CHECK(hs[0].n == 1 && hs[0].p[0] == 53, "a pitch module on lane 6: its notes (%u)", hs[0].n ? hs[0].p[0] : 0u);
    lanes[5].note[4] = 50; slot_type(NTRACK + 5, KIND_PI, k, 0);
    lane_hits(5, &bits);
    CHECK(hs[4].n == 1 && hs[4].p[0] == 50 && hs[0].p[0] == 48, "no pitch module: each step's own note (%u %u)", hs[4].p[0], hs[0].p[0]);
    lanes[1].len = 12;                                  /* polymeter */
    listen(NTRACK + 1);
    for (st = 0, n = 0; st < 16; st++) n += hs[st].n;
    CHECK(track_len(NTRACK + 1) == 12 && n == 1 && hs[4].n == 1, "a lane of its own length: 12 (%u)", n);
    lanes[1].len = 16;
    btn(HB_BTN_PLAY);

    /* the pool: 32 modules for the 8 lanes */
    before = kit_used();
    for (l = 0, n = 0; l < NLANE; l++)
        for (k = 0; k < 3u; k++) { int r = slot_add(NTRACK + l, k); if (r >= 0) n++; }
    CHECK(kit_used() == NKIT && before + n == NKIT, "the pool: full at %u (%u)", NKIT, kit_used());
    CHECK(slot_type(NTRACK + 7, KIND_FX, 3, F_HUMAN) < 0 && !slot_of(NTRACK + 7, KIND_FX, 3)->type, "full: a lane takes no more");
    for (l = 0; l < NLANE; l++) slot_type(NTRACK + l, KIND_FX, 3, 0);
    for (l = 4; l < NLANE; l++) { slot_type(NTRACK + l, KIND_PI, 0, 0); slot_type(NTRACK + l, KIND_PI, 1, 0); }
    CHECK(kit_used() < NKIT && slot_type(NTRACK + 7, KIND_FX, 3, F_HUMAN) == 0, "emptied: room again (%u)", kit_used());
    {                                                   /* each pool slot: one owner, the one that points at it */
        uint32_t own = 1;
        for (i = 0; i < NKIT; i++)
            if (kit_own[i] != 0xFFu) own &= lane_slot[kit_own[i] >> 4][kit_own[i] & 15u] == i + 1u;
        for (l = 0; l < NLANE; l++) for (k = 0; k < NSLOT; k++) if (lane_slot[l][k]) own &= kit_own[lane_slot[l][k] - 1u] == (l << 4 | k);
        CHECK(own, "the pool's owners and the lanes agree");
    }
    for (l = 0; l < NLANE; l++)
        for (k = 0; k < NSLOT; k++)
            if (!(k == 0u) && !(l == 2u && k == 0u)) slot_type(NTRACK + l, k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX,
                                                              k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI, 0);
    CHECK(kit_used() == NLANE, "back to the STEPS (and lane 3's EUCLID): %u", kit_used());

    /* moving and copying a lane's module; modulation to it; undo of a lane's clear */
    k = (uint32_t)slot_add(NTRACK + 2, KIND_RH);       /* lane 3: EUCLID, RANDOM */
    slot_type(NTRACK + 2, KIND_RH, k, R_RANDOM);
    CHECK(slot_move(NTRACK + 2, KIND_RH, 0, 1) == 1 && slot_of(NTRACK + 2, KIND_RH, 0)->type == R_RANDOM && slot_of(NTRACK + 2, KIND_RH, 1)->type == R_EUCLID,
          "a lane's module moves along its stack");
    CHECK(slot_copy(NTRACK + 2, KIND_RH, 1, NTRACK + 6) >= 0 && slot_of(NTRACK + 6, KIND_RH, 1)->type == R_EUCLID, "and copies to another lane");
    for (i = 0; i < NROUTE; i++) route_remove(i);
    CHECK(route_turn(1, dest_slot(NTRACK + 2, 1, 0), 40) >= 0 && dest_range(dest_slot(NTRACK + 2, 1, 0), (int32_t *)&a, (int32_t *)&b), "a route to lane 3's EUCLID PULSES");
    {
        char nm[48];
        dest_name(dest_slot(NTRACK + 2, 1, 0), nm);
        CHECK(!strcmp(nm, "LANE 3 EUCLID PULSES"), "named: %s", nm);
    }
    slot_move(NTRACK + 2, KIND_RH, 1, -1);
    CHECK(routes[0].src && routes[0].dest == dest_slot(NTRACK + 2, 0, 0), "its route moves with it (%04X)", routes[0].dest);
    seq_clear_track(NTRACK + 2);
    CHECK(slot_of(NTRACK + 2, KIND_RH, 0)->type == R_STEPS && !slot_of(NTRACK + 2, KIND_RH, 1)->type && !routes[0].src && lanes[2].note[0] == REST,
          "a lane cleared: STEPS, no steps, its route gone");
    CHECK(seq_undo() == (int)(NTRACK + 2) && slot_of(NTRACK + 2, KIND_RH, 0)->type == R_EUCLID && slot_of(NTRACK + 2, KIND_RH, 1)->type == R_RANDOM
          && routes[0].src, "undone: its modules and route back");

    /* saved and loaded: LANES, their sounds, the pool, its route */
    lanes[6].snd[S_PAN] = 99; lanes[7].late[3] = 7;
    CHECK(seq_save() == 0 && banks_n[1] > sizeof(track_t), "saved, each track's bank with a lane (%u bytes)", banks_n[1]);
    n = kit_used();
    kit_park(); lanes[6].snd[S_PAN] = 0; lanes[7].late[3] = 0;
    for (l = 0; l < NLANE; l++) for (k = 0; k < NRH; k++) slot_type(NTRACK + l, KIND_RH, k, 0);
    for (i = 0; i < NROUTE; i++) route_remove(i);
    CHECK(seq_load() == 0 && kit_track() == 4 && kit_used() == n && lanes[6].snd[S_PAN] == 99 && lanes[7].late[3] == 7
          && lanes[0].snd[S_ENGINE] == E_RESON && slot_of(NTRACK + 2, KIND_RH, 0)->type == R_EUCLID && slot_of(NTRACK + 6, KIND_RH, 1)->type == R_EUCLID
          && routes[0].src && routes[0].dest == dest_slot(NTRACK + 2, 0, 0), "loaded: LANES on track 5, %u modules, its route", kit_used());
    for (i = 0; i < NROUTE; i++) route_remove(i);

    /* scenes: the lanes' sounds and mutes, the pool's knobs */
    scene_store(3);
    lanes[0].snd[S_PAN] = 5; lanes[3].mute = 1; slot_set(slot_of(NTRACK + 2, KIND_RH, 0), KIND_RH, 0, 9);
    scene_recall(3);
    CHECK(lanes[0].snd[S_PAN] != 5 && !lanes[3].mute && slot_get(slot_of(NTRACK + 2, KIND_RH, 0), KIND_RH, 0) == 5, "a scene keeps the lanes and their modules' knobs");
    scene_free();

    /* the panel: SEQ shows the lanes; ALGO picks one (as on LANES); its steps on the white keys; SEL + a black key mutes a lane */
    btn(HB_BTN_SEQ);
    CHECK(ui_edit() == NTRACK, "SEQ on LANES: lane 1 (%u)", ui_edit());
    shot("kit-seq");
    down(HB_BTN_SEL); shot("x-sel-kit-seq"); up(HB_BTN_SEL);
    enc(HB_ENC_ALGORITHM, 2);
    CHECK(ui_edit() == NTRACK + 2 && kit_pic == 2, "ALGO: lane 3");
    tap(WK[1]);
    CHECK(lanes[2].note[1] <= 127u, "a white key: the lane's step 2 on");
    tap(WK[1]);
    CHECK(lanes[2].note[1] == REST, "tapped again: off");
    down(HB_BTN_SEL); tap(BK[1]); up(HB_BTN_SEL);
    CHECK(lanes[1].mute && tracks[1].mute, "SEL + black key 2: lane 2 muted (not track 2)");
    down(HB_BTN_SEL); tap(BK[1]); up(HB_BTN_SEL);
    CHECK(!lanes[1].mute, "again: on");
    btn(HB_BTN_PLAY); run_ms(600, 0);
    shot("kit-seq-playing");
    btn(HB_BTN_PLAY);
    tap(WK[0]);
    CHECK(lanes[2].note[0] <= 127u, "step 1 of lane 3 on");
    k = lanes[2].note[0];
    enc(HB_ENC_KNOB1, 2);
    CHECK(lanes[2].note[0] == k + 2u, "NOTE: +2 (%u)", lanes[2].note[0]);
    btn(HB_BTN_EDIT);
    shot("kit-chain");
    CHECK(ui_where() >> 8 == 7u, "EDIT: the lane's CHAIN");
    btn(HB_BTN_ENV);
    n = voice_count[NTRACK + 2];
    tap(WK[6]);                                         /* outside SEQ: the keys play the chosen lane, as notes */
    CHECK(ui_edit() == NTRACK + 2 && voice_count[NTRACK + 2] > n, "a white key outside SEQ: lane 3 plays it, as a note");
    shot("kit-env-lane");
    n = voice_count[NTRACK + 2];
    M.note(0, 62, 100); run_ms(30, 0); M.note(0, 62, 0); run_ms(30, 0);
    CHECK(voice_count[NTRACK + 2] == n + 1u, "a MIDI note: the chosen lane plays it");
    home(); shot("kit-home");

    /* REC: keys record where they play */
    btn(HB_BTN_HOME);
    CHECK(ui_where() == 1u, "HOME > LANES");
    enc(HB_ENC_ALGORITHM, 9);
    CHECK(ui_edit() == NTRACK + 7, "ALGO: lane 8");
    lanes[7].note[0] = REST;
    btn(HB_BTN_PLAY);
    while (pos[NTRACK + 7] != 15u) run_ms(2, 0);
    while (pos[NTRACK + 7] != 0u) run_ms(2, 0);
    btn(HB_BTN_REC); key(7, 1); run_ms(20, 0); key(7, 0); btn(HB_BTN_REC);
    btn(HB_BTN_PLAY);
    CHECK(lanes[7].note[0] <= 127u && lanes[7].note[0] != 48u, "REC, playing: lane 8's key, its note recorded at its step (%u)", lanes[7].note[0]);

    {
        uint32_t kit_names_bad(void);
        CHECK(kit_names_bad() == 0 && kit_count() == 7u, "the 7 sets: each lane a factory sound by its name (%u not)", kit_names_bad());
    }
    /* every lane of each set sounds */
    for (k = 0; k < kit_count(); k++) {
        kit_load(4, k);
        for (l = 0; l < NLANE; l++) {
            hush(); run_ms(200, 0);
            voice_lane_hit(l, 60, 110);
            n = run_cap(500);
            a = rms(cap_l, 0, n);
            voice_lane_off(l);
            CHECK(a > 30.0 && a < 20000.0, "%s, lane %u: it sounds (%.0f)", kit_name(k), l + 1u, a);
        }
    }
    kit_load(4, 0);

    /* GENERATE: LANES kept, as they were; not kept, off (the style's parts on their tracks) */
    {
        uint8_t snd[NTRACK][sizeof tracks[0].snd];
        uint32_t sum = 0, sum2 = 0, nt = set.ntracks, t;
        for (t = 0; t < NTRACK; t++) memcpy(snd[t], tracks[t].snd, sizeof snd[t]);   /* (the sounds the next tests had) */
        set.ntracks = 8;
        for (l = 0; l < NLANE; l++) for (st = 0; st < MAXSTEP; st++) sum += lanes[l].note[st] + lanes[l].snd[S_PRESET];
        gen.style = GS_IDM; gen.complexity = 90; gen.lock = 1u << 4;
        gen_build_all();
        for (l = 0; l < NLANE; l++) for (st = 0; st < MAXSTEP; st++) sum2 += lanes[l].note[st] + lanes[l].snd[S_PRESET];
        CHECK(kit_track() == 4u && sum == sum2 && gen.part[6] == PART_KICK, "GENERATE (IDM), track 5 kept: the LANES as they were");
        gen.lock = 0;
        gen_build_all();
        CHECK(kit_track() == NTRACK && gen.part[4] < PART_N, "not kept: the LANES off, track 5 the style's (%u)", gen.part[4]);
        kit_load(4, 0);
        for (t = 0; t < NTRACK; t++) if (t != 4u) { clear_track(t); memcpy(tracks[t].snd, snd[t], sizeof snd[t]); }
        set.ntracks = nt;
    }

    /* parked: past the last set, the track plays its own again */
    btn(HB_BTN_ENV);
    enc(HB_ENC_PRESETS, 1);
    CHECK(kit_track() == 4u && lanes[ui_edit() % NLANE].snd[S_PRESET] != 0u, "ENV PRESETS on LANES: the chosen lane's sound");
    {                                                   /* SEL + PRESETS: the lane's page diced (the kits: PRESETS' list) */
        uint8_t was[NS];
        memcpy(was, lanes[ui_edit() % NLANE].snd, NS);
        down(HB_BTN_SEL); turn(HB_ENC_PRESETS, 1); up(HB_BTN_SEL);
        CHECK(kit_track() == 4u && memcmp(was, lanes[ui_edit() % NLANE].snd, NS), "ENV SEL + PRESETS on LANES: the lane's page diced");
        down(HB_BTN_SEL); turn(HB_ENC_PRESETS, -1); up(HB_BTN_SEL);
        CHECK(!memcmp(was, lanes[ui_edit() % NLANE].snd, NS), "ENV on LANES: and left, back");
    }
    kit_park();                                         /* (PICK's last kit line: past the last set) */
    CHECK(kit_track() == NTRACK && ui_edit() == 4, "past the last set: no LANES, track 5 as it was");
    home(); enc(HB_ENC_ALGORITHM, -7);
    for (l = 0; l < NLANE; l++) for (k = 0; k < NSLOT; k++)
        slot_type(NTRACK + l, k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX, k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI, 0);
    memcpy(tracks, was, sizeof was);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = mute[k];
    set = set0;
    seq_preview();
}

static track_t sound_was[NTRACK];
static void sound_test(void)                            /* the engines: every factory sound plays, panned, crushed */
{
    uint32_t i, k, uq, n = sound_npresets(), bad = 0;
    double el, er, worst = 1e30;
    uint8_t mute[NTRACK], ntr = set.ntracks;
    char why[64] = "";
    hush();
    if (running) btn(HB_BTN_PLAY);
    rnd_seed(0x9E3779B9u);                              /* (the same dice, and nothing else rolling them: whatever tests ran before) */
    voice_init();                                       /* (and the voices as at the start: their phases, a swarm's spread) */
    memcpy(sound_was, tracks, sizeof sound_was);
    for (k = 0; k < NTRACK; k++) { mute[k] = tracks[k].mute; if (k != 7u) clear_track(k); tracks[k].mute = k != 7u; }
    set.ntracks = 8;
    clear_track(7);
    slot_add(7, KIND_RH); slot_add(7, KIND_PI);
    for (k = 0; k < 16; k += 4) tracks[7].note[k] = (uint8_t)(k == 4 ? 50 : k == 8 ? 54 : k == 12 ? 58 : 48);   /* (a kit: kick, snare, hat, open hat) */
    tracks[7].dest = DEST_VOICE;
    for (i = 0; i < n; i++) {
        uint32_t ix = sound_order(i);                   /* (in PRESETS' order: OLDSCHOOL's, no drums) */
        sound_preset(tracks[7].snd, ix);
        tracks[7].snd[S_DELAY] = tracks[7].snd[S_REVERB] = tracks[7].snd[S_CHORUS] = 0;
        btn(HB_BTN_PLAY);
        run_lr(1000, &el, &er, &uq);
        btn(HB_BTN_PLAY);
        voice_hush();                                   /* (the long tails: gone, so the next is heard alone) */
        run_ms(1000, 0);
        el = sqrt(el / (44100.0 * 1.0));
        if (el < worst) worst = el;
        if (getenv("OSS_LOUD")) printf("loud %-10s %6.0f\n", sound_preset_name(ix), el);
        if (el < (tracks[7].snd[A_AA] >= 100u ? 60.0 : 150.0) || el > 8000.0) {   /* (TAPE PAD: a little quieter or louder by
                                                         * where its wow is; HALO's attack, SWARM 4 dB down: a second in,
                                                         * by its dice, 65-150; REESE by its saws' phases, SLOW SWEEP by its LFO's, 179 on. None past -12 dB) */
            bad++; snprintf(why, sizeof why, "%s: %.0f", sound_preset_name(ix), el);
        }
    }
    CHECK(!bad, "every factory sound plays (%u of them; the quietest at %.0f RMS) %s", n, worst, why);
    {   /* past 63 factory sounds: their PRESET 112-127 (64-111: yours), named, browsed, found again */
        uint8_t q2[NS];
        sound_preset(q2, sound_npresets() - 1u);
        CHECK(sound_npresets() > 63u && preset_code(63) == 112u && preset_idx(112) == 63u && preset_idx(64) == 0xFFu &&
              q2[S_PRESET] == preset_code(sound_npresets() - 1u) && sound_valid(q2[S_PRESET]) && preset_idx(q2[S_PRESET]) == sound_npresets() - 1u,
              "the 64th sound on: PRESET 112 and up, found again (%u)", q2[S_PRESET]);
    }
    sound_preset(tracks[7].snd, sound_preset_of("BASS"));
    tracks[7].snd[S_PAN] = 0;
    btn(HB_BTN_PLAY); run_lr(1000, &el, &er, &uq); btn(HB_BTN_PLAY); run_ms(2000, 0);
    CHECK(el > 1e6 && er < el * 1e-6, "PAN all the way left: nothing on the right (%.0f %.0f)", el, er);
    tracks[7].snd[S_PAN] = 64;
    tracks[7].snd[S_CRUSH] = 127;
    btn(HB_BTN_PLAY); run_lr(1000, &el, &er, &uq); btn(HB_BTN_PLAY); run_ms(2000, 0);
    CHECK(uq < 40, "CRUSH all the way: a handful of levels (%u)", uq);
    tracks[7].snd[S_CRUSH] = 0;
    btn(HB_BTN_PLAY); run_lr(1000, &el, &er, &uq); btn(HB_BTN_PLAY); run_ms(2000, 0);
    CHECK(uq > 400, "no CRUSH: thousands (%u)", uq);

    /* ENV: pages a section each, PRESETS, the engine */
    home(); enc(HB_ENC_ALGORITHM, 7);
    btn(HB_BTN_ENV);
    CHECK(ui_where() == (5u << 8 | 0u), "ENV: the SOUND page");
    enc(HB_ENC_SELECT, 5);
    shot("env-filter");
    enc(HB_ENC_SELECT, 30);
    CHECK(ui_where() == (5u << 8 | 13u), "ANALOG: 14 pages (%u)", ui_where() & 255u);
    enc(HB_ENC_SELECT, -40);
    k = tracks[7].snd[S_PRESET];
    enc(HB_ENC_PRESETS, 1);
    CHECK(ui_pick() && tracks[7].snd[S_PRESET] == k, "PRESETS' first turn: the list, nothing changed");
    enc(HB_ENC_PRESETS, 1); btn(HB_BTN_EDIT);
    CHECK(!ui_pick() && tracks[7].snd[S_PRESET] == sound_preset_of("ACID") + 1u, "PRESETS: the next factory sound, EDIT keeps it (%u)", tracks[7].snd[S_PRESET]);
    enc(HB_ENC_KNOB1, 1);
    CHECK(tracks[7].snd[S_ENGINE] == E_FM && tracks[7].snd[S_PRESET] == 0, "ENGINE turned: FM");
    shot("env-fm");
    enc(HB_ENC_SELECT, 1);
    shot("env-fm-algorithm");
    enc(HB_ENC_SELECT, 30);
    CHECK(ui_where() == (5u << 8 | 11u), "FM: 12 pages (%u)", ui_where() & 255u);
    enc(HB_ENC_SELECT, -40);
    enc(HB_ENC_KNOB1, 1);
    CHECK(tracks[7].snd[S_ENGINE] == E_SWARM, "and past DRUMS (gone: RECESS plays them): SWARM");
    enc(HB_ENC_ALGORITHM, -7);
    home();
    clear_track(7);
    sound_preset(tracks[7].snd, sound_preset_of("PAD"));
    for (k = 0; k < 7u; k++) tracks[k] = sound_was[k]; /* (the others back) */
    for (k = 0; k < NTRACK; k++) tracks[k].mute = mute[k];
    set.ntracks = ntr;
}

static void modules_test(void)
{
    uint8_t a[MAXSTEP], b[MAXSTEP], na[MAXSTEP], nb[MAXSTEP];
    uint32_t s, k, n;
    uint8_t ntr = set.ntracks;
    set.ntracks = 8;
    if (running) btn(HB_BTN_PLAY);
    sweep_test();

    /* PRESSURE: a held key pressed harder moves it */
    mod_type(7, M_PRESS);
    M.ui(HB_EV_KEY_PRESSURE | 4u, 120);
    run_ms(300, 0);
    CHECK(mod_out[7] > 20000, "PRESSURE follows the key's aftertouch (%d)", mod_out[7]);
    M.ui(HB_EV_KEY_UP | 4u, 0);
    run_ms(300, 0);
    CHECK(mod_out[7] < 3000, "and lets go with it (%d)", mod_out[7]);
    mod_type(7, M_CC);

    /* each step's own: CHANCE 0% never plays; ACCENT, SLIDE, LATE and the locks play (and the voices count them) */
    t8(R_STEPS, P_STEPS, 0);
    tracks[7].dest = DEST_VOICE;
    for (s = 0; s < 16; s += 2) { tracks[7].miss[s] = s < 8 ? 100u : 0u; tracks[7].flags[s] = ST_ACCENT | (s == 10 ? ST_SLIDE : 0u);
                                  tracks[7].late[s] = 12u; tracks[7].lockc[s] = 100u; tracks[7].lockd[s] = 20u; }
    btn(HB_BTN_PLAY);
    voice_count[7] = 0;
    n = pass_kinds(7, a, 0);
    CHECK(n == 4 && !a[0] && !a[6] && a[8] && a[14], "a step's CHANCE 0%%: it never plays (%u of 8 play)", n);
    run_ms(500, 0);
    CHECK(voice_count[7] >= 4, "and the others reach the voices, late, accented, locked (%u)", voice_count[7]);
    btn(HB_BTN_PLAY);
    for (s = 0; s < 16; s++) { tracks[7].miss[s] = 0; tracks[7].flags[s] = 0; tracks[7].late[s] = 0; tracks[7].lockc[s] = 0; tracks[7].lockd[s] = 0; }

    /* TURING, LOCK 100%: a loop of LENGTH, against the track's 16 */
    t8(R_TURING, P_STEPS, 0);
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 4); slot_set(&tracks[7].rh[0], KIND_RH, 1, 100);
    btn(HB_BTN_PLAY);
    pass_kinds(7, a, 0);
    for (s = 0, k = 1; s + 4 < 16; s++) k &= a[s] == a[s + 4];
    CHECK(k, "TURING rhythm, LENGTH 4, LOCK 100%%: it repeats every 4 steps");
    slot_set(&tracks[7].rh[1 - 1], KIND_RH, 1, 50);
    for (n = 0, k = 0; n < 4 && !k; n++) { pass_kinds(7, a, 0); pass_kinds(7, b, 0); for (s = 0; s < 16; s++) k += a[s] != b[s]; }
    CHECK(k > 0, "LOCK 50%%: it changes");
    slot_set(&tracks[7].rh[0], KIND_RH, 1, 0);          /* LOCK 0%: every bit flips going round: a loop twice as long */
    pass_kinds(7, a, 0);
    for (s = 0, k = 1; s + 8 < 16; s++) k &= a[s] == a[s + 8];
    CHECK(k, "LOCK 0%%: locked again, twice as long (8 steps)");
    btn(HB_BTN_PLAY);
    t8(R_STEPS, P_TURING, 0);
    for (s = 0; s < 16; s++) tracks[7].note[s] = 60;    /* every step */
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 3); slot_set(&tracks[7].pi[0], KIND_PI, 1, 100);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    for (s = 0, k = 1; s + 3 < 16; s++) k &= na[s] == na[s + 3];
    CHECK(k && na[0] >= 48 && na[0] <= 72, "TURING pitch, LENGTH 3, LOCK 100%%: a loop of 3 notes in LOW-HIGH (%u %u %u)", na[0], na[1], na[2]);
    btn(HB_BTN_PLAY);

    /* DRUNK: a step or two from the last, between LOW and HIGH */
    t8(R_STEPS, P_DRUNK, 0);
    for (s = 0; s < 16; s++) tracks[7].note[s] = 60;
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 2); slot_set(&tracks[7].pi[0], KIND_PI, 1, 100);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    for (s = 1, k = 1; s < 16; s++) k &= (uint32_t)(na[s] > na[s - 1] ? na[s] - na[s - 1] : na[s - 1] - na[s]) <= 2u && na[s] >= 48 && na[s] <= 72;
    CHECK(k && na[0] != na[15], "DRUNK, STEP 2: each note within 2 of the last, inside 48-72 (%u .. %u)", na[0], na[15]);
    btn(HB_BTN_PLAY);

    /* RANDOM, SPREAD 0: every note on its BIAS */
    t8(R_STEPS, P_RANDOM, 0);
    for (s = 0; s < 16; s++) tracks[7].note[s] = 60;
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 60); slot_set(&tracks[7].pi[0], KIND_PI, 1, 80);
    slot_set(&tracks[7].pi[0], KIND_PI, 2, 0); slot_set(&tracks[7].pi[0], KIND_PI, 3, 50); slot_set(&tracks[7].pi[0], KIND_PI, 4, 0);
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    for (s = 0, k = 1; s < 16; s++) k &= na[s] == 70;
    CHECK(k, "RANDOM, BIAS 50%% of 60-80, SPREAD 0: always 70 (%u %u)", na[0], na[1]);
    btn(HB_BTN_PLAY);

    /* MUTATE: the changes stay and grow; FREEZE keeps them; rests become notes */
    t8(R_STEPS, P_STEPS, F_MUTATE);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 100); slot_set(&tracks[7].fx[0], KIND_FX, 2, 0);   /* every step, pitch only */
    btn(HB_BTN_PLAY);
    {
        uint32_t moved = 0, j;
        for (j = 0; j < 5; j++) { pass_kinds(7, 0, nb); for (s = 0; s < 16; s += 2) moved |= (uint32_t)(nb[s] != 60 + s) << s; }
        for (s = 0, k = 0; s < 16; s += 2) k += (moved >> s) & 1u;
    }
    CHECK(k >= 7, "MUTATE, AMOUNT 100%%: pass by pass the notes move (%u of 8)", k);
    slot_set(&tracks[7].fx[0], KIND_FX, 3, 1);          /* FREEZE */
    pass_kinds(7, 0, na); pass_kinds(7, 0, nb);
    for (s = 0, k = 1; s < 16; s++) k &= na[s] == nb[s];
    CHECK(k, "FREEZE: pass after pass the same");
    slot_set(&tracks[7].fx[0], KIND_FX, 3, 0);
    slot_set(&tracks[7].fx[0], KIND_FX, 2, 100);        /* RHYTHM 100%: notes and rests trade places */
    n = pass_kinds(7, a, 0); pass_kinds(7, b, 0);       /* (every step flips each pass: one pass of the two) */
    CHECK(a[1] || a[3] || a[5] || a[7] || b[1] || b[3] || b[5] || b[7], "MUTATE, RHYTHM 100%%: rests became notes (%u hits)", n);
    slot_set(&tracks[7].fx[0], KIND_FX, 4, 2);          /* HISTORY: 2 passes ago */
    pass_kinds(7, 0, na); pass_kinds(7, 0, nb);
    for (s = 0, k = 1; s < 16; s++) k &= na[s] == nb[s];
    CHECK(k, "HISTORY 2: it plays a pass of two ago, and holds it");
    slot_set(&tracks[7].fx[0], KIND_FX, 4, 0);
    pass_kinds(7, 0, na);
    btn(HB_BTN_PLAY);

    m5_test();
    fx_more_test();
    fx_lot2_test();
    fx_lot3_test();
    lot4_test();
    lot5_test();
    lot6_test();
    lot7_test();
    lot8_test();
    lot9_test();
    lot10_test();
    lot11_test();
    lot12_test();
    m6_test();
    m7_test();
    m8_test();
    m9_test();
    m10_test();

    /* WEIGHTS: only G weighs, and it is always within REACH 6: every note a G */
    t8(R_STEPS, P_STEPS, F_WEIGHTS);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 6);
    for (k = 1; k <= 12; k++) slot_set(&tracks[7].fx[0], KIND_FX, k, k == 8 ? 100 : 0);
    CHECK(slot_get(&tracks[7].fx[0], KIND_FX, 12) == 0 && slot_get(&tracks[7].fx[0], KIND_FX, 8) == 100, "WEIGHTS keeps 13 knobs");
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    for (s = 0, k = 1; s < 16; s += 2) k &= na[s] % 12 == 7;
    CHECK(k, "WEIGHTS, only G: every note a G (%u %u %u)", na[0], na[2], na[4]);
    btn(HB_BTN_PLAY);

    clear_track(7);
    set.ntracks = ntr;
    seq_preview();
}

static void dump(const char *name, uint32_t n)          /* run_cap's capture as a raw float file */
{
    char path[256];
    FILE *f;
    snprintf(path, sizeof path, "%s/%s.f32", getenv("OSS_NOISE"), name);
    f = fopen(path, "wb");
    if (!f) return;
    fwrite(cap_l, sizeof(float), n, f); fwrite(cap_r, sizeof(float), n, f);
    fclose(f);
}
static void noise_probe(void)
{
    uint32_t t, k, n;
    char nm[32];
    n = run_cap(1500); dump("boot-stopped", n);       /* a fresh start, nothing playing */
    seq_demo(); free_keys();
    for (t = 0; t < NTRACK; t++) tracks[t].mute = 1;
    btn(HB_BTN_PLAY); n = run_cap(3000); dump("demo-all-muted", n); btn(HB_BTN_PLAY);
    for (t = 0; t < 4; t++) {                           /* each of the demo's tracks alone, with its sends, then without */
        for (k = 0; k < NTRACK; k++) tracks[k].mute = k != t;
        voice_all_off(); run_ms(6000, 0); fx_clear();
        btn(HB_BTN_PLAY); n = run_cap(4000); btn(HB_BTN_PLAY);
        snprintf(nm, sizeof nm, "solo%u", t + 1u); dump(nm, n);
        {
            uint8_t d = tracks[t].snd[S_DELAY], r = tracks[t].snd[S_REVERB], c = tracks[t].snd[S_CHORUS];
            tracks[t].snd[S_DELAY] = tracks[t].snd[S_REVERB] = tracks[t].snd[S_CHORUS] = 0;
            voice_all_off(); run_ms(6000, 0); fx_clear();
            btn(HB_BTN_PLAY); n = run_cap(4000); btn(HB_BTN_PLAY);
            snprintf(nm, sizeof nm, "solo%u-dry", t + 1u); dump(nm, n);
            tracks[t].snd[S_DELAY] = d; tracks[t].snd[S_REVERB] = r; tracks[t].snd[S_CHORUS] = c;
        }
    }
    for (k = 0; k < sound_npresets(); k++) {            /* every factory sound, a held C3, dry */
        sound_preset(tracks[7].snd, k);
        tracks[7].snd[S_DELAY] = tracks[7].snd[S_REVERB] = tracks[7].snd[S_CHORUS] = 0;
        voice_all_off(); run_ms(6000, 0); fx_clear();
        voice_note(7, 48, 100, 44100 * 2, 0, 0, 0);
        run_ms(300, 0);
        n = run_cap(1500);
        snprintf(nm, sizeof nm, "preset-%02u", k); dump(nm, n);
        printf("preset %02u %s\n", k, sound_preset_name(k));
    }
    sound_preset(tracks[7].snd, sound_preset_of("PAD"));
    for (k = 0; k < NTRACK; k++) tracks[k].mute = k >= 4u;
    voice_all_off(); run_ms(6000, 0); fx_clear();
    btn(HB_BTN_PLAY); n = run_cap(4000); btn(HB_BTN_PLAY); dump("demo", n);
    n = run_cap(6000); dump("demo-after-stop", n);
    for (t = 0; t < 4u; t++) printf("track %u: %s, delay %u reverb %u chorus %u\n", t + 1u, sound_preset_name(tracks[t].snd[S_PRESET] ? preset_idx(tracks[t].snd[S_PRESET]) : 0u),
                                     tracks[t].snd[S_DELAY], tracks[t].snd[S_REVERB], tracks[t].snd[S_CHORUS]);
}

/* ---- MIDI out: OUTPUT, the channels, the drums, the clock ---- */
static uint32_t mcount(uint32_t st, int d1, int main_)  /* sent: status st (d1: any if < 0; main_: either if < 0) */
{
    uint32_t i, n = 0;
    for (i = 0; i < mrec_n; i++)
        if (mrec[i].st == st && (d1 < 0 || mrec[i].d1 == (uint32_t)d1) && (main_ < 0 || mrec[i].main == (uint32_t)main_)) n++;
    return n;
}
static int notes_closed(uint32_t ch, char *why)          /* each note on its off, after it, before that note's next on */
{
    uint32_t i, j;
    for (i = 0; i < mrec_n; i++) {
        if (mrec[i].st != (0x90u | ch)) continue;
        for (j = i + 1u; j < mrec_n; j++) {
            if (mrec[j].st == (0x80u | ch) && mrec[j].d1 == mrec[i].d1) break;
            if (mrec[j].st == (0x90u | ch) && mrec[j].d1 == mrec[i].d1) { sprintf(why, "note %u on twice", mrec[i].d1); return 0; }
        }
        if (j >= mrec_n) { sprintf(why, "note %u never off", mrec[i].d1); return 0; }
    }
    return 1;
}
static void clock_check(double *dev, uint32_t *got, uint32_t *want)   /* the pulses from START: how many, how even */
{
    uint32_t i, a = 0, z = 0, prev = 0, n = 0, fa = mrec_n;
    *dev = 0.0;
    for (i = 0; i < mrec_n; i++) {
        if (mrec[i].st == 0xFAu && fa == mrec_n) fa = i;
        if (mrec[i].st == 0xFCu) z = mrec[i].at;
        if (mrec[i].st != 0xF8u || i < fa) continue;
        if (!n) a = mrec[i].at;
        else { double d = fabs((double)(mrec[i].at - prev) - 2646000.0 / set.tempo / 24.0); if (d > *dev) *dev = d; }
        prev = mrec[i].at;
        n++;
    }
    *got = n;
    *want = z > a ? (uint32_t)((double)(z - a) / (2646000.0 / set.tempo / 24.0)) + 1u : 0;
}
static uint32_t pass_out(uint32_t ms)                   /* PLAY, ms, stop: what went out (mrec), from START */
{
    if (running) btn(HB_BTN_PLAY);
    run_ms(60, 0);
    mrec_n = 0;
    btn(HB_BTN_PLAY);
    run_ms(ms, 0);
    btn(HB_BTN_PLAY);
    return mrec_n;
}
static void midi_test(void)
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    struct oss_midi m0 = midi_cfg;
    uint32_t i, k, l, n, v0, got, want, first, idx[8], q;
    uint8_t mute[NTRACK], ln[NLANE][MAXSTEP];
    double dev;
    char why[80] = "";
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    for (l = 0; l < NLANE; l++) memcpy(ln[l], lanes[l].note, MAXSTEP);
    set.ntracks = 8; set.tempo = 120; set.swing = 0; set.heartbeat = 0; set.clock = 0;
    for (k = 0; k < NTRACK; k++) { mute[k] = tracks[k].mute; tracks[k].mute = k != 1u; }
    midi_defaults();
    CHECK(midi_ch(0) == 0 && midi_ch(7) == 7 && midi_cfg.drums == 9 && midi_cfg.clock_out, "MIDI as new: track n on channel n, the drums on 10, CLOCK OUT on");
    clear_track(1);
    slot_add(1, KIND_RH); slot_add(1, KIND_PI);
    for (i = 0; i < 16; i++) { tracks[1].vel[i] = 100; tracks[1].gate[i] = 8; tracks[1].flags[i] = 0; tracks[1].miss[i] = 0; tracks[1].late[i] = 0; }
    tracks[1].note[0] = 60; tracks[1].note[4] = 62; tracks[1].note[8] = 64; tracks[1].note[12] = 65;
    tracks[1].flags[8] = ST_ACCENT;
    tracks[1].dest = DEST_MIDI; midi_cfg.ch[1] = 2;
    seq_preview();

    /* OUTPUT MIDI: its notes on its channel, from render, not its voice */
    v0 = voice_count[1];
    pass_out(1960);
    for (i = 0, n = 0; i < mrec_n && n < 8u; i++) if (mrec[i].st == 0x92u) idx[n++] = i;
    CHECK(n == 4 && mrec[idx[0]].d1 == 60 && mrec[idx[1]].d1 == 62 && mrec[idx[2]].d1 == 64 && mrec[idx[3]].d1 == 65,
          "OUTPUT MIDI: track 2's notes, on channel 3 (%u: %u %u %u %u)", n, mrec[idx[0]].d1, mrec[idx[1]].d1, mrec[idx[2]].d1, mrec[idx[3]].d1);
    CHECK(mrec[idx[0]].d2 == 100 && mrec[idx[2]].d2 == 127 && mrec[idx[3]].d2 == 100, "its velocity; an accent at 127 (%u %u %u)",
          mrec[idx[0]].d2, mrec[idx[2]].d2, mrec[idx[3]].d2);
    CHECK(voice_count[1] == v0, "and not its voice (%u notes)", voice_count[1] - v0);
    CHECK(mcount(0x92u, -1, 1) == 0 && mcount(0xF8u, -1, 1) == 0, "all of it from render (midi_out)");
    CHECK(notes_closed(2, why), "each note its note off: %s", why);
    for (i = idx[0]; i < mrec_n && !(mrec[i].st == 0x82u && mrec[i].d1 == 60); i++) {}
    CHECK(i < mrec_n && mrec[i].at - mrec[idx[0]].at > 2000u && mrec[i].at - mrec[idx[0]].at < 3200u,
          "the note off: its gate later, half a 16th (%u samples)", i < mrec_n ? mrec[i].at - mrec[idx[0]].at : 0);
    q = (uint32_t)(mrec[idx[1]].at - mrec[idx[0]].at);
    CHECK(q > 4u * 5512u - 40u && q < 4u * 5512u + 40u, "on time: a beat apart (%u samples)", q);

    /* the clock: START, 24 a quarter, even, STOP */
    for (first = 0; first < mrec_n && mrec[first].st != 0xFAu; first++) {}
    CHECK(first == 0 && mrec_n > 2 && mrec[1].st == 0xF8u && mrec[2].st == 0x92u, "PLAY: START, a pulse, then the first note (%02X %02X %02X)",
          mrec[0].st, mrec[1].st, mrec[2].st);
    clock_check(&dev, &got, &want);
    CHECK(got >= 90 && (got == want || got + 1u == want || got == want + 1u) && dev < 24.0,
          "CLOCK OUT: 24 a quarter (%u of %u), evenly (within %.0f samples)", got, want, dev);
    CHECK(mcount(0xFCu, -1, 0) == 1 && mrec[mrec_n - 1u].st != 0x92u, "stop: STOP");
    set.swing = 40;
    pass_out(1960);
    clock_check(&dev, &got, &want);
    CHECK(got >= 90 && (got == want || got + 1u == want || got == want + 1u) && dev < 24.0,
          "with SWING the clock stays straight (%u of %u, within %.0f samples)", got, want, dev);
    set.swing = 0;
    set.heartbeat = 100;
    pass_out(6000);
    for (i = 0, n = 0, got = 0, first = mrec_n; i < mrec_n; i++) {   /* the pulses from the first note to the last: 24 a beat */
        if (mrec[i].st == 0x92u) { if (first == mrec_n) first = i; n++; want = got; }
        if (mrec[i].st == 0xF8u && first < mrec_n) got++;
    }
    CHECK(n >= 11 && want == 24u * (n - 1u), "with HEARTBEAT the clock breathes with the steps (%u pulses over %u notes)", want, n);
    set.heartbeat = 0;
    midi_cfg.clock_out = 0;
    pass_out(400);
    CHECK(!mcount(0xF8u, -1, -1) && !mcount(0xFAu, -1, -1) && !mcount(0xFCu, -1, -1) && mcount(0x92u, -1, -1) == 1,
          "CLOCK OUT off: no clock, START or STOP; the notes still (%u %u %u, %u)", mcount(0xF8u, -1, -1), mcount(0xFAu, -1, -1), mcount(0xFCu, -1, -1), mcount(0x92u, -1, -1));
    midi_cfg.clock_out = 1;
    set.clock = 1;
    pass_out(400);
    CHECK(!mcount(0xF8u, -1, -1) && !mcount(0xFAu, -1, -1) && !mcount(0xFCu, -1, -1), "following USB clock: no clock out");
    set.clock = 0;

    /* BOTH, VOICE */
    tracks[1].dest = DEST_BOTH; v0 = voice_count[1];
    pass_out(1960);
    CHECK(mcount(0x92u, -1, -1) == 4 && voice_count[1] - v0 == 4, "BOTH: out, and its voice (%u, %u)", mcount(0x92u, -1, -1), voice_count[1] - v0);
    tracks[1].dest = DEST_VOICE;
    pass_out(1960);
    CHECK(mcount(0x92u, -1, -1) == 0 && mcount(0x82u, -1, -1) == 0, "VOICE: nothing out (%u)", mcount(0x92u, -1, -1));

    /* a slide: the next note on before this one's off */
    tracks[1].dest = DEST_MIDI;
    tracks[1].gate[0] = 16; tracks[1].xtra[0][XR_LENGTH] = 5;   /* (200%: two steps, still on at the next) */
    tracks[1].note[1] = 61; tracks[1].flags[1] = ST_SLIDE;
    pass_out(400);
    for (i = 0; i < mrec_n && !(mrec[i].st == 0x92u && mrec[i].d1 == 61); i++) {}
    CHECK(i + 1u < mrec_n && mrec[i + 1u].st == 0x82u && mrec[i + 1u].d1 == 60, "SLIDE: 61 on, then 60 off (%02X %u)",
          i + 1u < mrec_n ? mrec[i + 1u].st : 0, i + 1u < mrec_n ? mrec[i + 1u].d1 : 0);
    tracks[1].gate[0] = 8; tracks[1].xtra[0][XR_LENGTH] = 0; tracks[1].note[1] = REST; tracks[1].flags[1] = 0;

    /* the keys: out as they're played (the main loop); MIDI in, not again */
    home(); enc(HB_ENC_ALGORITHM, -7); enc(HB_ENC_ALGORITHM, 1);
    mrec_n = 0;
    key(WK[4], 1); run_ms(20, 0);
    CHECK(mcount(0x92u, 60, 1) == 1, "a key on track 2 (MIDI): its note out on channel 3, from the main loop (%u)", mcount(0x92u, -1, 1));
    key(WK[4], 0); run_ms(20, 0);
    CHECK(mcount(0x82u, -1, 1) == 1, "let go: its note off");
    M.note(0, 67, 100); run_ms(20, 0); M.note(0, 67, 0); run_ms(20, 0);
    CHECK(mcount(0x92u, 67, -1) == 0 && mcount(0x82u, 67, -1) == 0, "a note in over MIDI: not out again");

    /* LANES: each lane's notes on the LANES track's channel, by the track's OUTPUT and the lane's own (no drums) */
    for (l = 0; l < NLANE; l++) { lanes[l].dest = DEST_BOTH; lanes[l].mute = 0; }
    for (l = 0; l < NLANE; l++) for (k = 0; k < NSLOT; k++)
        slot_type(NTRACK + l, k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX, k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI, 0);
    CHECK(kit_load(4, 0) == 0 && kit_track() == 4, "LANES on track 5");
    trk_lock[4] = KY_FREE;
    for (l = 0; l < NLANE; l++) for (i = 0; i < MAXSTEP; i++) { lanes[l].note[i] = REST; lanes[l].gate[i] = 4; }
    for (l = 0; l < NLANE; l++) { lanes[l].len = 16u; lanes[l].div = 1u; lane_drift[l] = 0; }   /* (as an earlier GENERATE may not have
                                                         * left them: AMBIENT's lanes drift) */
    for (i = 0; i < 16u; i += 4u) { lanes[0].note[i] = 48; lanes[3].note[i + 2u] = 67; }
    lanes[1].note[4] = 55; lanes[1].note[12] = 55;
    tracks[1].mute = 1; tracks[4].mute = 0; tracks[4].dest = DEST_VOICE;
    pass_out(1960);
    CHECK(mcount(0x94u, -1, -1) == 0, "LANES' OUTPUT VOICE: its lanes stay in (%u)", mcount(0x94u, -1, -1));
    tracks[4].dest = DEST_MIDI; v0 = voice_count[NTRACK];
    pass_out(1960);
    CHECK(mcount(0x94u, 48, 0) == 4 && mcount(0x94u, 55, 0) == 2 && mcount(0x94u, 67, 0) == 4 && voice_count[NTRACK] == v0,
          "OUTPUT MIDI: the lanes' own notes on the LANES track's channel (5), no voices (%u %u %u, %u)",
          mcount(0x94u, 48, 0), mcount(0x94u, 55, 0), mcount(0x94u, 67, 0), voice_count[NTRACK] - v0);
    CHECK(notes_closed(4, why), "the lanes' note offs: %s", why);
    lanes[3].dest = DEST_VOICE; v0 = voice_count[NTRACK + 3];
    tracks[4].dest = DEST_BOTH;
    pass_out(1960);
    CHECK(mcount(0x94u, 67, -1) == 0 && mcount(0x94u, 48, -1) == 4 && voice_count[NTRACK + 3] - v0 == 4,
          "a lane's own OUTPUT VOICE: its notes stay in, the rest go out (%u, %u)", mcount(0x94u, 67, -1), voice_count[NTRACK + 3] - v0);
    lanes[3].dest = DEST_BOTH;
    midi_cfg.ch[4] = 3;
    pass_out(1960);
    CHECK(mcount(0x93u, 48, -1) == 4 && mcount(0x94u, -1, -1) == 0, "the LANES track's channel: 4 (%u)", mcount(0x93u, 48, -1));
    midi_cfg.ch[4] = 4;
    tracks[4].dest = DEST_MIDI;
    home(); enc(HB_ENC_ALGORITHM, 3);
    CHECK(ui_track() == 4, "track 5: LANES");
    mrec_n = 0;
    key(WK[1], 1); run_ms(20, 0); key(WK[1], 0); run_ms(20, 0);
    CHECK(mcount(0x94u, -1, 1) == 1 && mcount(0x84u, -1, 1) == 1, "a key: the chosen lane's note out, on and off (%u %u)", mcount(0x94u, -1, 1), mcount(0x84u, -1, 1));

    /* GLO > MIDI */
    btn(HB_BTN_GLO); btn(HB_BTN_GLO);
    CHECK(ui_where() == (6u << 8 | 1u), "GLO, again: MIDI (%04X)", ui_where());
    enc(HB_ENC_KNOB1, 2);
    CHECK(midi_cfg.ch[4] == 6 && midi_cfg.drums == 9, "on LANES, CHANNEL is its track's (%u)", midi_cfg.ch[4] + 1u);
    enc(HB_ENC_ALGORITHM, -3);
    enc(HB_ENC_KNOB1, 3); enc(HB_ENC_KNOB2, -1);
    CHECK(midi_cfg.ch[1] == 5 && tracks[1].dest == DEST_VOICE, "track 2: CHANNEL 6, OUTPUT VOICE (%u %u)", midi_cfg.ch[1] + 1u, tracks[1].dest);
    enc(HB_ENC_KNOB2, 2);
    tracks[0].mute = tracks[2].mute = tracks[3].mute = 0;
    tracks[2].dest = DEST_BOTH;
    shot("glo-midi-routed");
    tracks[0].mute = tracks[2].mute = tracks[3].mute = 1;
    enc(HB_ENC_KNOB3, -1);
    CHECK(!midi_cfg.clock_out, "CLOCK OUT: off");

    /* kept with the set */
    i = midi_cfg.ch[1];
    seq_save();
    midi_defaults();
    CHECK(seq_load() == 0 && midi_cfg.ch[1] == i && midi_cfg.ch[4] == 6 && !midi_cfg.clock_out && tracks[1].dest == DEST_BOTH,
          "saved and loaded: the channels, CLOCK OUT, OUTPUT");
    lanes[2].dest = DEST_VOICE;
    seq_save();
    {   /* (a set saved before MIDI out: no MIDI there) */
        uint8_t m[16] = {0};
        memcpy(m, &midi_cfg, sizeof midi_cfg); m[15] = 0xF1u;
        for (i = 0; i + 16u <= bank_n && memcmp(bank + i, m, 16); i++) {}
        CHECK(i + 16u <= bank_n, "the set's MIDI, found");
        memset(bank + i, 0, 16);
    }
    CHECK(seq_load() == 0 && midi_cfg.ch[4] == 4 && midi_cfg.ch[1] == 1 && midi_cfg.clock_out && lanes[2].dest == DEST_BOTH,
          "a set from before: MIDI as new, its lanes' VOICE as BOTH (%u)", lanes[2].dest);

    /* a dock without midi_out: queued, out from the main loop */
    host.size = (uint32_t)offsetof(hb_host_t, midi_out);
    tracks[1].dest = DEST_MIDI; tracks[1].mute = 0; tracks[4].mute = 1; midi_cfg.ch[1] = 2;
    pass_out(1960);
    CHECK(mcount(0x92u, -1, 1) == 4 && mcount(0x92u, -1, 0) == 0 && mcount(0xF8u, -1, 1) > 90, "an older fm1-dock: the same, from the main loop (%u)",
          mcount(0x92u, -1, 1));
    CHECK(notes_closed(2, why), "its note offs too: %s", why);
    host.size = sizeof host;

    kit_park();
    for (l = 0; l < NLANE; l++) {
        for (k = 0; k < NSLOT; k++)
            slot_type(NTRACK + l, k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX, k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI, 0);
        memcpy(lanes[l].note, ln[l], MAXSTEP);
    }
    memcpy(tracks, was, sizeof was);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = mute[k];
    set = set0;
    midi_cfg = m0;
    home(); enc(HB_ENC_ALGORITHM, -7);
    seq_preview();
}

/* ---- skins: every one readable, the screen in its colours, a gradient, the swatches, PULSE, kept on the FM-1 ---- */
static double lin(uint8_t v) { double c = v / 255.0; return c <= 0.03928 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
static double lum3(const uint8_t *c) { return 0.2126 * lin(c[0]) + 0.7152 * lin(c[1]) + 0.0722 * lin(c[2]); }
static double contrast(const uint8_t *a, const uint8_t *b)
{
    double x = lum3(a), y = lum3(b);
    return x > y ? (x + 0.05) / (y + 0.05) : (y + 0.05) / (x + 0.05);
}
static uint16_t row_ground(int32_t y)                   /* the colour most of row y is */
{
    static uint16_t c[240];
    uint32_t n[240] = {0}, i, j, best = 0, nc = 0;
    for (i = 0; i < 240u; i++) {
        uint16_t v = screen[y * 240 + (int32_t)i];
        for (j = 0; j < nc && c[j] != v; j++) {}
        if (j == nc) c[nc++] = v;
        n[j]++;
    }
    for (j = 1; j < nc; j++) if (n[j] > n[best]) best = j;
    return c[best];
}
static void skin_test(void)
{
    uint32_t s, k, f;
    char why[96] = "";
    for (s = 0; s < NSKIN; s++) {                        /* each readable: text 4.5:1, quiet text 3:1, on every ground */
        const skin_t *sk = &SKINS[s];
        uint8_t g[4][3];
        double t = 99.0, q = 99.0;
        for (k = 0; k < 3u; k++) {
            g[0][k] = sk->c[3][k]; g[1][k] = sk->grad ? sk->bot[1][k] : sk->c[3][k];
            g[2][k] = (uint8_t)(g[0][k] + (sk->flash[k] - g[0][k]) * 216 / 256);
            g[3][k] = (uint8_t)(g[1][k] + (sk->flash[k] - g[1][k]) * 216 / 256);
        }
        for (k = 0; k < 4u; k++) { double a = contrast(sk->c[0], g[k]), b = contrast(sk->c[1], g[k]); if (a < t) t = a; if (b < q) q = b; }
        if ((t < 4.5 || q < 3.0) && !why[0]) sprintf(why, "%s: text %.2f, quiet %.2f", sk->name, t, q);
        for (k = 0; sk->name[k]; k++) if (sk->name[k] >= 'a' && sk->name[k] <= 'z' && !why[0]) sprintf(why, "%s: lower case", sk->name);
        if (k > 9u && !why[0]) sprintf(why, "%s: longer than 9", sk->name);
    }
    CHECK(!why[0], "every skin reads: %s", why);
    CHECK(!strcmp(SKINS[0].name, "GREEN") && ui_skin() == 0 && ui_pulse() == PULSE_OFF, "GREEN first, and as new");
    home(); run_ms(50, 0);
    CHECK(row_ground(120) == skin_shade(0, 3, 120, 240, 0), "GREEN: the ground as ever (%04X)", row_ground(120));

    /* GLO > SKIN */
    for (k = 0; k < 12u; k++) btn(HB_BTN_GLO);
    CHECK(ui_where() == (6u << 8 | 11u), "GLO, eleven times again: SKIN (%04X)", ui_where());
    enc(HB_ENC_KNOB1, 14);                              /* (KNOB 1 by kind, as PICK lists them: SUNSET the 15th) */
    CHECK(ui_skin() == 9 && !strcmp(SKINS[9].name, "SUNSET"), "KNOB 1: SUNSET (%u)", ui_skin());
    CHECK(row_ground(4) == skin_shade(9, 0, 4, 240, 0) && row_ground(200) == skin_shade(9, 3, 200, 240, 0)
          && skin_shade(9, 3, 20, 240, 0) != skin_shade(9, 3, 220, 240, 0),
          "the screen in SUNSET: its header, its ground fading to the bottom");
    for (k = 0; k < 4u; k++) {                          /* its kind, SYNTHWAVE: each swatch in its own colours */
        int32_t x = 4 + (int32_t)k * 59, y = 42;
        s = (uint32_t[]){8, 9, 10, 11}[k];
        if (screen[(y + 1) * 240 + x + 50] != skin_shade(s, 0, 1, 24, 0) || screen[(y + 20) * 240 + x + 52] != skin_shade(s, 3, 20, 24, 0)) break;
    }
    CHECK(k == 4u, "SYNTHWAVE's four, each swatch in its own colours (not %u)", k);
    shot("glo-skin-sunset");
    enc(HB_ENC_PRESETS, 1);
    CHECK(ui_pick() == 15u && ui_skin() == 9, "PRESETS: every skin, by kind (PICK), on SUNSET (%u)", ui_pick());
    enc(HB_ENC_PRESETS, 1); run_ms(200, 0);
    CHECK(ui_skin() == 10 && row_ground(200) == skin_shade(10, 3, 200, 240, 0) && rec_buf[4] == 9,
          "the next, VAPOR, tried: the whole screen in it, not yet kept (%u)", ui_skin());
    tap(BK[4]);
    CHECK(ui_skin() == 15, "black key 5: NATURE, OCEAN (%u)", ui_skin());
    shot("pick-skin");
    btn(HB_BTN_HOME);
    CHECK(!ui_pick() && ui_skin() == 9 && rec_buf[4] == 9, "HOME: SUNSET as it was");
    enc(HB_ENC_PRESETS, 1); tap(BK[4]); tap(WK[3]); btn(HB_BTN_EDIT);
    CHECK(!ui_pick() && ui_skin() == 24 && !strcmp(SKINS[24].name, "ICE") && rec_buf[4] == 24, "white key 4, EDIT: ICE kept on the FM-1 (%u)", ui_skin());
    shot("glo-skin-ice");
    enc(HB_ENC_KNOB1, -(int32_t)25);
    CHECK(ui_skin() == 0, "KNOB 1 back to the first, GREEN (%u)", ui_skin());
    enc(HB_ENC_KNOB1, -1);
    CHECK(ui_skin() == 31 && !strcmp(SKINS[31].name, "STORM"), "round from GREEN to the last, STORM (%u)", ui_skin());
    enc(HB_ENC_KNOB1, -18);
    CHECK(ui_skin() == 8 && !strcmp(SKINS[8].name, "NEON"), "NEON (%u)", ui_skin());

    /* PULSE: the ground on the beat, harder on the bar's first */
    enc(HB_ENC_KNOB4, 5);
    CHECK(ui_pulse() == PULSE_HARD, "KNOB 4: PULSE HARD");
    home(); btn(HB_BTN_SEQ);
    if (running) btn(HB_BTN_PLAY);
    run_ms(300, 0);
    f = row_ground(120);
    CHECK(f == skin_shade(8, 3, 120, 240, 0), "stopped: no pulse");
    btn(HB_BTN_PLAY);                                   /* (20 ms in: the first beat, bar 1) */
    CHECK(row_ground(120) == skin_shade(8, 3, 120, 240, 216), "PLAY: the ground flashes on bar 1 (%04X, %04X)", row_ground(120), f);
    shot("skin-neon-pulse");
    run_ms(220, 0);
    CHECK(row_ground(120) == f, "and is back within a sixth of a second");
    run_ms(500 - 240 + 2, 0);                           /* (the second beat, a few ms in) */
    CHECK(row_ground(120) == skin_shade(8, 3, 120, 240, 129), "the second beat, softer (%04X)", row_ground(120));
    btn(HB_BTN_PLAY);
    run_ms(50, 0);
    CHECK(row_ground(120) == f, "stopped: as it was");

    /* the FM-1's, not the set's: in the settings record, back at the next start */
    {
        struct { uint32_t magic; uint8_t skin, pulse, spare[10]; } r;   /* (its start; PICK's FAVOURITES after) */
        memcpy(&r, rec_buf, sizeof r);
        CHECK(rec_n > sizeof r && rec_n <= 240u && !memcmp(rec_buf, "OSK3", 4) && r.skin == 8 && r.pulse == PULSE_HARD,
              "kept in the module's settings record (%u %u)", r.skin, r.pulse);
        r.skin = 5; r.pulse = PULSE_SOFT;
        memcpy(rec_buf, &r, sizeof r);
        ui_init();
        CHECK(ui_skin() == 5 && ui_pulse() == PULSE_SOFT, "at the next start: as kept (%u %u)", ui_skin(), ui_pulse());
        {
            uint8_t keep[240];
            uint32_t kn = rec_n;
            memcpy(keep, rec_buf, sizeof keep);
            memcpy(rec_buf, "OSKN", 4); rec_buf[4] = 3; rec_buf[5] = PULSE_SOFT; rec_n = 16;   /* (a record from before FAVOURITES) */
            ui_init();
            CHECK(ui_skin() == 3 && ui_pulse() == PULSE_SOFT, "an older record: its skin still read");
            memcpy(rec_buf, keep, sizeof keep); rec_n = kn;
            ui_init();
        }
    }
    home(); run_ms(50, 0); shot("skin-phosphor-home");
    ui_skin_set(11, 0); home(); btn(HB_BTN_SEQ); run_ms(50, 0); shot("skin-midnight-seq");
    ui_skin_set(13, 0); btn(HB_BTN_ENV); run_ms(50, 0); shot("skin-mint-env");
    ui_skin_set(0, 0);
    home(); run_ms(50, 0);
    CHECK(row_ground(120) == skin_shade(0, 3, 120, 240, 0), "and back to GREEN");
}

/* ---- the ambient engines and extras: SWARM, RESONATOR, TEXTURE, WAVETABLE; 30 s envelopes, DRIFT, TAPE, SHIMMER;
 * your own sounds; PRESETS kind by kind ---- */
static uint32_t note_cap(uint32_t pitch, double gate_ms, double ms)   /* track 8 plays pitch, gate_ms long: ms of it, kept */
{
    voice_note(7, pitch, 100, (int32_t)(gate_ms * 44.1), 4u, 0, 0);
    return run_cap(ms);
}
static double freq_est(const float *x, uint32_t a, uint32_t b)   /* from the upward zero crossings, interpolated */
{
    uint32_t i, n = 0;
    double first = -1.0, last = 0.0;
    for (i = a + 1u; i < b; i++)
        if (x[i - 1u] < 0.0f && x[i] >= 0.0f) {
            double t = (double)(i - 1u) + (double)(-x[i - 1u]) / (double)(x[i] - x[i - 1u]);
            if (first < 0.0) first = t; else n++;
            last = t;
        }
    return n ? 44100.0 * (double)n / (last - first) : 0.0;
}
static double side_ratio(uint32_t a, uint32_t b)       /* how much differs left and right, against both */
{
    double s = 0.0, m = 0.0;
    uint32_t i;
    for (i = a; i < b; i++) { double d = cap_l[i] - cap_r[i], u = cap_l[i] + cap_r[i]; s += d * d; m += u * u; }
    return m > 0.0 ? sqrt(s / m) : 0.0;
}
static double goertzel(const float *x, uint32_t a, uint32_t b, double hz)
{
    double w = 2.0 * 3.14159265358979 * hz / 44100.0, c = 2.0 * cos(w), s1 = 0.0, s2 = 0.0;
    uint32_t i;
    for (i = a; i < b; i++) { double s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    return s1 * s1 + s2 * s2 - c * s1 * s2;
}
static double peak_hz(uint32_t a, uint32_t b)          /* the loudest pitch, 100 .. 900 Hz, to 2 Hz */
{
    double best = 0.0, hz = 0.0, f;
    for (f = 100.0; f <= 900.0; f += 2.0) { double e = goertzel(cap_l, a, b, f); if (e > best) { best = e; hz = f; } }
    return hz;
}
static void plain_sine(uint8_t *q)                      /* ANALOG: one sine, the filter open */
{
    sound_preset(q, sound_preset_of("SUB"));
    q[A_WAVE1] = 3; q[A_SHAPE1] = 0; q[A_SUB] = 0; q[A_NOISE] = 0; q[A_MIX] = 0; q[A_CUTOFF] = 127; q[A_FENV] = 64; q[A_RES] = 0;
    q[A_AA] = 0; q[A_AS] = 127; q[A_AR] = 10; q[A_L1PITCH] = 0; q[A_L1CUT] = 0; q[A_L2AMP] = 0; q[S_GLIDE] = 0; q[A_KEY] = 0;
    q[S_DELAY] = q[S_REVERB] = q[S_CHORUS] = 0;
}
static void ambient_test(void)
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    uint8_t keepfx[X_N], *q = tracks[7].snd;
    uint32_t n, i, k, s0;
    double a, b, c, d;
    voice_init();                                       /* (the voices as at power-up) */
    char vb[16];
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    memcpy(keepfx, fxs, sizeof keepfx);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = 1;
    set.ntracks = 8;

    /* SWARM: wide, and mono with no WIDTH; ten at once (thinned) still whole */
    sound_preset(q, sound_preset_of("SUPERSAW")); q[S_REVERB] = q[S_CHORUS] = q[S_DELAY] = 0;
    n = note_cap(48, 1000, 800);
    a = side_ratio(4410, n); c = rms(cap_l, 4410, n);
    CHECK(a > 0.15 && c > 300.0, "SWARM: wide, left and right apart (%.2f, %.0f)", a, c);
    hush(); q[W_WIDTH] = 0;
    n = note_cap(48, 1000, 800);
    CHECK(side_ratio(4410, n) < 0.001, "WIDTH 0: the same both sides (%.4f)", side_ratio(4410, n));
    hush(); q[W_WIDTH] = 110;
    for (i = 0; i < 10u; i++) voice_note(7, 40 + i * 2, 100, 44100, 4u, 0, 0);
    n = run_cap(600);
    for (i = 0, a = 0.0; i < n; i++) { if (cap_l[i] != cap_l[i]) a = 1e9; if (fabs(cap_l[i]) > a) a = fabs(cap_l[i]); }
    CHECK(a > 1000.0 && a < 32767.0, "ten SWARM notes at once: whole, not clipped (peak %.0f)", a);
    hush();

    /* RESONATOR: a struck bowl rings on; a short RELEASE damps it; a bow sustains */
    sound_preset(q, sound_preset_of("BOWL")); q[S_REVERB] = 0; q[A_L1PITCH] = 0;
    n = note_cap(60, 100, 2500);
    a = rms(cap_l, 0, 17640); b = rms(cap_l, 88200, n);
    CHECK(a > 100.0 && b > a * 0.05, "a bowl, struck: still ringing after 2 s (%.0f of %.0f)", b, a);
    hush(); q[A_AR] = 30;
    n = note_cap(60, 100, 2500);
    b = rms(cap_l, 88200, n);
    CHECK(b < a * 0.002, "RELEASE short: let go, it's damped (%.1f)", b);
    hush();
    sound_preset(q, sound_preset_of("BOWED")); q[S_REVERB] = 0;
    n = note_cap(55, 3000, 2600);
    a = rms(cap_l, 44100, 66150); b = rms(cap_l, 88200, 110250);
    CHECK(a > 100.0 && b > a * 0.5, "BOW: held, it sustains (%.0f, %.0f)", a, b);
    hush();
    {
        float st, lv;
        q[R_MODEL] = RM_BELL; lv = reson_mode(q, 0, &st);
        CHECK(st < -11.9f && st > -12.1f && lv > 0.0f, "BELL: its hum an octave under the note (%.2f)", st);
    }

    /* TEXTURE: bands at the note (an octave up: twice as many crossings); wide */
    sound_preset(q, sound_preset_of("BREATH"));
    q[TX_RES] = 127; q[TX_AIR] = 0; q[TX_TONE] = 127; q[TX_GUSTS] = 0; q[TX_WANDER] = 0; q[A_L1PITCH] = 0; q[A_L1CUT] = 0; q[S_REVERB] = 0;
    q[A_AA] = 0; q[A_AS] = 127;
    n = note_cap(57, 1500, 1200); a = peak_hz(8820, n);
    hush();
    n = note_cap(69, 1500, 1200); b = peak_hz(8820, n);
    CHECK(fabs(a - 220.0) < 8.0 && fabs(b - 440.0) < 16.0, "TEXTURE: narrow bands sing the note (A3 %.0f Hz, A4 %.0f Hz)", a, b);
    hush();
    sound_preset(q, sound_preset_of("WIND")); q[S_REVERB] = 0; q[A_AA] = 0;
    n = note_cap(48, 1500, 1200);
    CHECK(rms(cap_l, 8820, n) > 100.0 && side_ratio(8820, n) > 0.1, "WIND: wide (%.2f)", side_ratio(8820, n));
    hush();

    /* WAVETABLE: CLASSIC from a sine to a square, brighter as POSITION goes */
    sound_preset(q, sound_preset_of("GLASS PAD"));
    q[T_TABLE] = 0; q[A_MIX] = 0; q[A_CUTOFF] = 127; q[A_FENV] = 64; q[A_RES] = 0; q[A_L2SHAPE] = 0; q[A_AA] = 0; q[A_AS] = 127; q[S_REVERB] = q[S_CHORUS] = 0;
    q[T_POS] = 0;
    n = note_cap(45, 1000, 800);
    for (i = 8821, a = 0.0; i < n; i++) a += (cap_l[i] - cap_l[i - 1u]) * (cap_l[i] - cap_l[i - 1u]);
    a = sqrt(a / (double)(n - 8821u)) / rms(cap_l, 8820, n);
    hush(); q[T_POS] = 127;
    n = note_cap(45, 1000, 800);
    for (i = 8821, b = 0.0; i < n; i++) b += (cap_l[i] - cap_l[i - 1u]) * (cap_l[i] - cap_l[i - 1u]);
    b = sqrt(b / (double)(n - 8821u)) / rms(cap_l, 8820, n);
    CHECK(b > a * 3.0, "WAVETABLE: POSITION from the sine to the square: brighter (%.3f > %.3f)", b, a);
    CHECK(fabsf(wt_sample(0, 0.0f, 0.25f) - 0.95f) < 0.02f && wt_sample(4, 0.0f, 0.0f) > 0.5f && wt_sample(4, 0.0f, 0.5f) < -0.5f,
          "the tables: CLASSIC starts as a sine, PULSE a pulse");
    {   /* the six later ones: SYNC a triangle first, NES's first frame an eighth up, GAME BOY's half sine quiet half the cycle;
         * each heard, and its last frame not its first */
        double e[2];
        uint32_t tb, bad = 0;
        CHECK(fabsf(wt_sample(8, 0.0f, 0.5f) - 0.95f) < 0.05f && wt_sample(12, 0.0f, 0.06f) > 0.5f && wt_sample(12, 0.0f, 0.5f) < 0.0f && wt_sample(12, 0.0f, 0.5f) > -0.3f &&
              fabsf(wt_sample(13, 1.0f, 0.75f) - wt_sample(13, 1.0f, 0.9f)) < 0.15f,
              "SYNC starts as a triangle, NES an eighth pulse (no DC: the rest just under), GAME BOY's last half a sine");
        for (tb = 8; tb < NWT; tb++) {
            float d = 0.0f;
            for (i = 0; i < 64u; i++) d += fabsf(wt_sample(tb, 0.0f, (float)i / 64.0f) - wt_sample(tb, 1.0f, (float)i / 64.0f));
            hush(); q[T_TABLE] = (uint8_t)tb; q[T_POS] = 64;
            n = note_cap(45, 500, 400);
            e[0] = rms(cap_l, 8820, n);
            if (e[0] < 300.0 || d < 3.0f) { bad++; printf("table %u: %.0f RMS, frames %.2f apart\n", tb, e[0], (double)d); }
        }
        CHECK(!bad, "the six later tables: each heard, each moving (%u not)", bad);
        (void)e[1];
    }
    hush();

    /* envelopes to 30 s, the old ones where they were */
    CHECK(fabsf(env_time(127) - 30.0f) < 0.1f && fabsf(env_time(100) - 1.185f) < 0.01f && env_time(0) < 0.0011f,
          "envelopes: 1 ms .. 30 s, 1.2 s at 100 as ever (%.2f %.3f)", env_time(127), env_time(100));
    CHECK(env_old(100) == 100 && env_old(127) == 116 && env_old(64) == 64, "an old 8 s: 116 now (%u)", env_old(127));
    CHECK(!strcmp(sound_value(E_ANALOG, A_AR, 127, vb), "30S") && !strcmp(sound_value(E_ANALOG, A_AR, 100, vb), "1.2S")
          && !strcmp(sound_value(E_ANALOG, A_AA, 40, vb), "17MS"), "shown as times (%s)", sound_value(E_ANALOG, A_AA, 40, vb));
    plain_sine(q); q[A_AA] = 127;
    n = note_cap(57, 6000, 6000);
    a = rms(cap_l, 66150, 88200); b = rms(cap_l, 242550, 264600);
    CHECK(b > a * 1.8, "ATTACK 30 S: still rising at 6 s (%.0f > %.0f)", b, a);
    hush();

    /* DRIFT: two notes apart; without it, the same */
    plain_sine(q); q[S_DRIFT] = 127;
    n = note_cap(69, 1200, 1100); a = freq_est(cap_l, 4410, n);
    hush(); voice_hush(); run_ms(30, 0);
    n = note_cap(69, 1200, 1100); b = freq_est(cap_l, 4410, n);
    hush(); q[S_DRIFT] = 0;
    n = note_cap(69, 1200, 1100); c = freq_est(cap_l, 4410, n);
    hush();
    n = note_cap(69, 1200, 1100); d = freq_est(cap_l, 4410, n);
    CHECK(fabs(a - b) > 0.3 && fabs(a - 440.0) < 10.0 && fabs(c - d) < 0.05 && fabs(c - 440.0) < 0.2,
          "DRIFT: each note a little out (%.2f, %.2f Hz); none: 440 both (%.2f, %.2f)", a, b, c, d);
    hush();

    /* TAPE: the pitch wobbles (wow, flutter); none: steady */
    plain_sine(q); q[S_TAPE] = 127;
    n = note_cap(69, 5000, 3000);
    for (i = 0, a = 1e9, b = 0.0; i < 25u; i++) { c = freq_est(cap_l, 4410u + i * 4410u, 8820u + i * 4410u); if (c < a) a = c; if (c > b) b = c; }
    hush(); q[S_TAPE] = 0;
    n = note_cap(69, 5000, 3000);
    for (i = 0, c = 1e9, d = 0.0; i < 25u; i++) { double f = freq_est(cap_l, 4410u + i * 4410u, 8820u + i * 4410u); if (f < c) c = f; if (f > d) d = f; }
    CHECK(b - a > 1.5 && d - c < 0.3, "TAPE: wow and flutter (%.1f .. %.1f Hz); none: steady (%.2f)", a, b, d - c);
    hush();

    /* SHIMMER: the tail an octave up; at its most, with the longest decay, it still falls */
    plain_sine(q); q[S_REVERB] = 127;
    fxs[X_RLEVEL] = 100; fxs[X_DLEVEL] = 0; fxs[X_CLEVEL] = 0; fxs[X_RDECAY] = 80; fxs[X_SAMOUNT] = 0;
    n = note_cap(57, 300, 2000);
    a = goertzel(cap_l, 44100, 88200, 440.0) / (goertzel(cap_l, 44100, 88200, 220.0) + 1.0);
    hush();
    fxs[X_SAMOUNT] = 90; fxs[X_SINT] = 0; fxs[X_STONE] = 80;
    n = note_cap(57, 300, 2000);
    b = goertzel(cap_l, 44100, 88200, 440.0) / (goertzel(cap_l, 44100, 88200, 220.0) + 1.0);
    CHECK(b > a * 5.0 + 0.01, "SHIMMER: an octave up in the tail (%.3f against %.4f)", b, a);
    hush();
    fxs[X_SAMOUNT] = 100; fxs[X_RDECAY] = 99; q[S_REVERB] = 127;
    n = note_cap(57, 500, 6000);
    a = rms(cap_l, 30870, 52920); b = rms(cap_l, 242550, 264600);
    for (i = 0, c = 0.0; i < n; i++) if (fabs(cap_l[i]) > c) c = fabs(cap_l[i]);
    CHECK(b < a && c < 32767.0, "SHIMMER all the way, the longest decay: the tail still falls (%.0f, then %.0f; peak %.0f)", a, b, c);
    memcpy(fxs, keepfx, sizeof keepfx);
    hush();

    /* ALL SOUND OFF (CC 120): every tail, at once */
    sound_preset(q, sound_preset_of("BOWL")); q[S_REVERB] = 0;
    note_cap(60, 100, 300);
    M.cc(0, 120, 0);
    n = run_cap(200);
    CHECK(rms(cap_l, 441, n) < 1.0, "CC 120: silent at once (%.2f)", rms(cap_l, 441, n));

    /* fm1-dock's KNOBS CCs (74, 71, 73, 72): the chosen sound's; CHIP has no filter: its own four */
    home(); enc(HB_ENC_ALGORITHM, -7); enc(HB_ENC_ALGORITHM, 7);
    sound_preset(q, sound_preset_of("CHIP LEAD"));
    M.cc(0, 74, 100); M.cc(0, 72, 33); run_ms(20, 0);
    CHECK(q[S_ENGINE] == E_CHIP && q[CP_SWEEP] == 100 && q[CP_RELEASE] == 33, "CC 74 and 72 on CHIP: SWEEP and RELEASE, the engine kept (%u)", q[S_ENGINE]);
    sound_preset(q, sound_preset_of("BASS"));
    M.cc(0, 74, 90); run_ms(20, 0);
    CHECK(q[S_ENGINE] == E_ANALOG && q[A_CUTOFF] == 90, "CC 74 on ANALOG: CUTOFF");

    /* PRESETS on ENV: kind by kind, the screen saying which */
    home(); enc(HB_ENC_ALGORITHM, -7); enc(HB_ENC_ALGORITHM, 7);
    btn(HB_BTN_ENV);
    sound_preset(q, sound_order(0));
    for (i = 0, k = 1; i < 30u && i + 1u < sound_npresets(); i++) {   /* (not past the last: the sets of LANES) */
        uint32_t was_k = sound_kind(preset_idx(q[S_PRESET]));
        enc(HB_ENC_PRESETS, 1);
        if (preset_idx(q[S_PRESET]) >= NPRESET_MAX || sound_kind(preset_idx(q[S_PRESET])) < was_k) k = 0;
    }
    CHECK(k && sound_kind(sound_order(0)) == PK_BASS && sound_kind(sound_order(sound_npresets() - 1u)) == PK_CHIP,
          "PRESETS: BASS first, then each kind in turn, CHIP last");
    sound_preset(q, sound_preset_of("HALO"));
    enc(HB_ENC_PRESETS, 1);
    CHECK(sound_kind(preset_idx(q[S_PRESET])) == PK_AMBIENT, "the next after HALO: ambient still (%s)", sound_preset_name(preset_idx(q[S_PRESET])));
    sound_preset(q, sound_preset_of("SUPERSAW")); q[S_ENGINE] = E_SWARM;
    enc(HB_ENC_SELECT, 2); shot("env-swarm");
    sound_preset(q, sound_preset_of("BOWL")); enc(HB_ENC_SELECT, -2); enc(HB_ENC_SELECT, 1); shot("env-reson-body");
    sound_preset(q, sound_preset_of("WIND")); enc(HB_ENC_SELECT, 1); shot("env-texture-bands");
    sound_preset(q, sound_preset_of("DRONE")); enc(HB_ENC_SELECT, -2); enc(HB_ENC_SELECT, 1); shot("env-wave-table");
    enc(HB_ENC_SELECT, -1); shot("env-wave-sound");

    /* your own: SAVE held on ENV, a slot, SAVE; back by PRESETS; kept by a set's save; SEL + SAVE empties it */
    sound_preset(q, sound_preset_of("BOWL")); q[R_DECAY] = 77; q[S_LEVEL] = 99;
    memcpy(was[7].snd, q, NS);
    down(HB_BTN_SAVE); run_ms(800, 0); up(HB_BTN_SAVE);
    CHECK(ui_where() & 0x10000u, "SAVE held on ENV: your slots (%05X)", ui_where());
    s0 = 0; while (s0 < NMINE && mine_used(s0)) s0++;
    enc(HB_ENC_PRESETS, 2);
    shot("env-save-slots");
    btn(HB_BTN_SAVE);
    CHECK(!(ui_where() & 0x10000u) && mine_used(s0 + 2u) && q[S_PRESET] == 64u + s0 + 2u && mine_from(s0 + 2u) == sound_preset_of("BOWL") + 1u,
          "PRESETS twice, SAVE: in slot %u, named after BOWL", s0 + 3u);
    sound_preset(q, sound_preset_of("BASS"));
    for (i = 0; i < 300u && q[S_PRESET] != 64u + s0 + 2u; i++) turn(HB_ENC_PRESETS, 1);
    CHECK(q[S_PRESET] == 64u + s0 + 2u && q[R_DECAY] == 77 && q[S_LEVEL] == 99 && q[S_ENGINE] == E_RESON,
          "PRESETS: past the factory sounds, yours, as saved");
    btn(HB_BTN_EDIT);                                   /* (kept: SAVE in the list would star it) */
    seq_save(); mine_scan();
    CHECK(mine_used(s0 + 2u), "a set's save keeps your sounds; read back at the start");
    down(HB_BTN_SAVE); run_ms(800, 0); up(HB_BTN_SAVE);
    enc(HB_ENC_PRESETS, 2);
    down(HB_BTN_SEL); btn(HB_BTN_SAVE); up(HB_BTN_SEL);
    btn(HB_BTN_HOME);
    CHECK(!mine_used(s0 + 2u) && !(ui_where() & 0x10000u), "SEL + SAVE on it: emptied; HOME: out of the slots");

    /* a set from before 30 s envelopes: each the time it was */
    tracks[7].snd[0] = E_ANALOG; sound_preset(tracks[7].snd, sound_preset_of("PAD")); tracks[7].snd[A_AR] = 127;
    seq_save();
    {
        uint8_t m[16] = {1};
        m[15] = 0xF1u;
        for (i = 0; i + 16u <= bank_n && memcmp(bank + i, m, 16); i++) {}
        CHECK(i + 16u <= bank_n, "the set's sound format, found");
        memset(bank + i, 0, 16);
    }
    CHECK(seq_load() == 0 && tracks[7].snd[A_AR] == 116, "an old set's 8 s release: 116 now (%u)", tracks[7].snd[A_AR]);

    memcpy(tracks, was, sizeof was);
    set = set0;
    memcpy(fxs, keepfx, sizeof keepfx);
    home(); enc(HB_ENC_ALGORITHM, -7);
    seq_preview();
    hush();
}

/* ---- DICE (SEL + PRESETS on ENV: the page's knobs, anywhere musical; back through 8) and MORPH (toward the OTHER) ---- */
static uint32_t differ(const uint8_t *a, const uint8_t *b, uint32_t *first)
{
    uint32_t i, n = 0;
    for (i = 0; i < NS; i++) if (a[i] != b[i]) { if (!n && first) *first = i; n++; }
    return n;
}
static void roll(int32_t arg) { down(HB_BTN_SEL); enc(HB_ENC_PRESETS, arg); up(HB_BTN_SEL); }

#ifndef N_POLY
#define N_POLY 4u
#endif
static int in_pcs(uint32_t p, uint32_t pcs) { return (int)(pcs >> (p % 12u) & 1u); }
static void steady_key_test(void)                       /* the load guard, the clock, the moods and walks, the track's KEY */
{
    uint32_t i, k, n, r, m, ok, out, bad;
    uint8_t na[MAXSTEP];
    char nm[64];

    /* ---- the guard: tails cut when short of time, then swarms thinner, then fewer voices; back when at ease ---- */
    if (running) btn(HB_BTN_PLAY);
    set.ntracks = 8; set.tempo = 120; set.swing = 0; set.heartbeat = 0; set.clock = 0;
    hush();
    sound_preset(tracks[0].snd, sound_preset_of("ACID"));
    tracks[0].snd[A_AR] = 127; tracks[0].mute = 1;
    for (i = 0; i < 6u; i++) voice_note(0, 48u + i * 3u, 30u + i * 15u, 400, N_POLY, 0, 0);
    run_ms(600, 0);
    n = voice_busy();
    CHECK(n == 6u && guard_lvl == 0u, "six tails ringing (%u), at ease", n);
    voice_load(90); run_ms(6, 0);
    CHECK(voice_busy() == n - 1u, "short of time: the quietest tail cut (%u left)", voice_busy());
    voice_load(72); run_ms(6, 0);
    CHECK(voice_busy() == n - 2u && guard_lvl == 0u, "getting short (72%%): a tail cut sooner, nothing eased (%u left)", voice_busy());
    voice_load(97);
    CHECK(guard_lvl == 1u, "nearly over in one block (97%%): the swarms thin at once (%u)", guard_lvl);
    voice_load(97);
    CHECK(guard_lvl == 1u, "and no further by that alone (%u)", guard_lvl);
    guard_lvl = 0; voice_load(40);
    for (i = 0; i < 4u; i++) voice_load(90);
    CHECK(guard_lvl == 1u, "four blocks short: eased once (%u)", guard_lvl);
    for (i = 0; i < 8u; i++) voice_load(90);
    CHECK(guard_lvl == 3u && load_top >= 89u, "twelve: as far as it goes (%u, the most %u%%)", guard_lvl, load_top);
    hush();
    for (i = 0; i < 10u; i++) voice_note(0, 48u + i, 100u, 40000, N_POLY, 0, 0);
    run_ms(20, 0);
    CHECK(voice_busy() == 6u, "eased all the way: 6 voices at most (%u)", voice_busy());
    for (i = 0; i < 344u * 3u; i++) voice_load(40);
    CHECK(guard_lvl == 0u, "six seconds at ease: all ten again (%u)", guard_lvl);
    hush();
    tracks[0].snd[A_AR] = 94;                           /* (5.3 s to 60 dB down) */
    voice_note(0, 60u, 12u, 200, N_POLY, 0, 0);         /* a quiet note: it ends when it can't be heard */
    run_ms(4000, 0);
    k = voice_busy();
    voice_note(0, 60u, 127u, 200, N_POLY, 0, 0);
    run_ms(4000, 0);
    CHECK(k == 0u && voice_busy() == 1u, "a quiet tail ends 54 dB down, sooner than a loud one (%u, %u)", k, voice_busy());
    tracks[0].mute = 0;
    load_pct = load_top = 0;

    /* ---- the clock: a block lost to a long render is caught up ---- */
    {
        uint32_t g = (uint32_t)(sim_ms * 24000.0), bt = (uint32_t)(256.0f * (24000000.0f / 44100.0f)), before;
        int32_t buf[512];
        run_ms(30, 0);
        g = (uint32_t)(sim_ms * 24000.0);
        before = seq_samples;
        tq[0] = g; tq[1] = g + bt * 5u / 2u;            /* a render 2.5 blocks long */
        tq[2] = g + bt * 5u / 2u + 100u; tq[3] = tq[2] + 100u;   /* the next right after it: one block was lost */
        tq[4] = g + 3u * bt; tq[5] = g + 3u * bt;       /* then on its block again */
        tq_n = 6; tq_i = 0; oss_split = 0;              /* (the cores' sharing reads the counter too: not now) */
        for (i = 0; i < 3u; i++) { memset(buf, 0, sizeof buf); M.render(buf, 256); sim_ms += 256.0 * 1000.0 / FS; }
        tq_n = tq_i = 0; oss_split = 1;
        CHECK(seq_samples - before == 4u * 256u, "a lost block: the sequencer passes it too (%u samples for 4 blocks)", seq_samples - before);
        run_ms(30, 0);
        g = (uint32_t)(sim_ms * 24000.0);
        before = seq_samples;
        tq[0] = g; tq[1] = g + bt * 7u / 5u;            /* 1.4 blocks: late, nothing lost */
        tq[2] = g + bt * 7u / 5u + 100u; tq[3] = tq[2] + 100u;
        tq[4] = g + 2u * bt; tq[5] = g + 2u * bt;
        tq_n = 6; tq_i = 0; oss_split = 0;              /* (the cores' sharing reads the counter too: not now) */
        for (i = 0; i < 3u; i++) { memset(buf, 0, sizeof buf); M.render(buf, 256); sim_ms += 256.0 * 1000.0 / FS; }
        tq_n = tq_i = 0; oss_split = 1;
        CHECK(seq_samples - before == 3u * 256u, "late but nothing lost: nothing caught up (%u)", seq_samples - before);
        hush();
    }

    /* ---- MIDI clock, each pulse stamped as it came in (fm1-dock's midi_rt_when): two FM-1s on one clock, their
     *      blocks out of step with each other, each pulse's lateness its own: each step where the pulses say ---- */
    {
        const double P120 = 500000.0;
        double m1, j1, f1, m2, j2, f2;
        uint32_t n1, n2;
        if (running) btn(HB_BTN_PLAY);
        t8(R_STEPS, P_STEPS, 0);
        for (k = 0; k < 16; k++) tracks[7].note[k] = 60;
        tracks[7].dest = DEST_VOICE;
        set.clock = 1; midi_cfg.nudge = 0;
        host.midi_rt_when = h_midi_rt_when;
        clk_slop = 0.0;                                 /* (fm1-dock: TIMER5 sees them in a render too, to 0.5 ms) */
        clock_run(0x1234567u, 0.0, 0u, &m1, &j1, &f1, &n1);
        clock_run(0x7654321u, 2.3, 0u, &m2, &j2, &f2, &n2);
        CHECK(n1 >= 30u && n2 >= 30u && j1 < 0.5 && j2 < 0.5, "two FM-1s on a computer's clock: steps even to 0.5 ms (%.2f, %.2f)", j1, j2);
        CHECK(m1 - m2 < 0.5 && m2 - m1 < 0.5 && m1 > 11.5 && m1 < 13.0, "the same lag behind the pulses: 12 ms (%.2f, %.2f)", m1, m2);
        CHECK(f1 > -0.5 && f1 < 0.5 && f2 > -0.5 && f2 < 0.5, "and their first step with the rest (%+.2f, %+.2f)", f1, f2);
        clk_slop = 0.66; clk_skip = 4u;                 /* an older dock, BLE: 2 of 3 up to 4.5 ms late */
        clock_run(0x2468ACEu, 0.7, 0u, &m1, &j1, &f1, &n1);
        clock_run(0x13579BDu, 3.1, 0u, &m2, &j2, &f2, &n2);
        CHECK(j1 < 0.75 && j2 < 0.75 && f1 < 5.0 && f2 < 5.0 && f1 > -5.0 && f2 > -5.0,
              "pulses up to 4.5 ms late: steps even to 0.75 ms from the second beat (%.2f, %.2f), the first within 5 ms (%+.2f, %+.2f)", j1, j2, f1, f2);
        clk_skip = 2u;
        clock_run(0x5151515u, 1.1, 48u, &m1, &j1, &f1, &n1);   /* (a box that sends it always: 2 beats before START) */
        CHECK(n1 >= 30u && j1 < 0.75 && f1 > -0.75 && f1 < 0.75, "a clock running before START: the first step on its line too, late stamps or not (%+.2f, %.2f)", f1, j1);
        clk_slop = 0.0; clk_k2 = 96u;                   /* (the tempo changed on the fifth beat) */
        clk_p2 = P120 * 120.0 / 140.0; clock_run(0x3333333u, 0.4, 0u, &m1, &j1, &f1, &n1);
        clk_p2 = P120 * 120.0 / 100.0; clock_run(0x4444444u, 1.9, 0u, &m2, &j2, &f2, &n2);
        CHECK(n1 >= 30u && n2 >= 24u && j1 < 1.0 && j2 < 1.0, "120 to 140, 120 to 100 BPM: each step within 1 ms through the change (%.2f, %.2f)", j1, j2);
        clk_k2 = 1000000u;
        {                                               /* PLAY here on a clock that runs (no START): from the top on its
                                                         * next step, not every step it ran stopped at once */
            double t = sim_ms * 24000.0, end;
            uint32_t h0 = heard_n, first = 0, all = 0;
            for (end = t + 3.0 * 24000000.0; t < end; t += P120) {   /* (2 s stopped, then PLAY, then 1 s) */
                while (sim_ms * 24000.0 < t) run_ms(1, 0);
                rt_when_v = (uint32_t)(uint64_t)t; M.midi(0xF8, 0, 0);
                if (t >= end - 24000000.0 && !running) { h0 = heard_n; btn(HB_BTN_PLAY); }
                if (running && heard_n != h0 && !first) for (k = h0; k < heard_n; k++) first += heard_log[k % NHEARD_LOG].t == 7u;
            }
            for (k = h0; k < heard_n; k++) all += heard_log[k % NHEARD_LOG].t == 7u;
            CHECK(first == 1u && all >= 7u && all <= 9u, "PLAY on a running clock: one step, then on (%u at once, %u in a second)", first, all);
            btn(HB_BTN_PLAY); M.midi(0xFC, 0, 0); run_ms(100, 0);   /* (and the clock stops) */
        }
        host.midi_rt_when = 0;
        set.clock = 0;
        clear_track(7);
    }

    /* ---- MIDI clock: pulses read in bunches (a busy main loop), steps still even ---- */
    {
        double next = 0.0, per = 1000.0 / 48.0;         /* 120 BPM: 48 pulses a second */
        uint32_t pulses = 0, h0, worst = 0, steps = 0, last_at = 0, blk = 0;
        if (running) btn(HB_BTN_PLAY);
        t8(R_STEPS, P_STEPS, 0);
        for (k = 0; k < 16; k++) tracks[7].note[k] = 60;
        tracks[7].dest = DEST_VOICE;
        set.clock = 1;
        M.midi(0xFA, 0, 0);
        next = sim_ms;
        h0 = heard_n;
        while (pulses < 48u * 4u) {
            if (++blk % 4u == 0u)                        /* every 4th block: the pulses due, all at once */
                while (next <= sim_ms && pulses < 48u * 4u) { M.midi(0xF8, 0, 0); pulses++; next += per; }
            run_ms(5, 0);
        }
        for (i = h0; i < heard_n; i++) {
            const heard_t *g = &heard_log[i % NHEARD_LOG];
            if (g->t != 7u) continue;
            if (steps++ >= 2u) { uint32_t d = g->at - last_at, e = d > 5512u ? d - 5512u : 5512u - d; if (e > worst) worst = e; }
            last_at = g->at;
        }
        CHECK(steps >= 30u && steps <= 34u, "192 pulses: 32 steps (%u)", steps);
        CHECK(worst < 350u, "bunched pulses, even steps: a 16th 125 ms, at most %u samples off", worst);
        M.midi(0xFC, 0, 0); run_ms(10, 0);
        set.clock = 0;
        clear_track(7);
    }

    /* ---- the moods and their kin ---- */
    CHECK(pcs_of(0, 10) == 0x9ADu && pcs_of(0, 11) == 0xAADu && pcs_of(0, 12) == 0x56Bu && pcs_of(0, 13) == 0x5B3u && pcs_of(2, 1) == 0xAD6u,
          "HARMONIC MINOR, MELODIC MINOR, LOCRIAN, PHRYGIAN DOMINANT; D MAJOR");
    CHECK(pcs_pent(0, 1) == 0x295u && pcs_pent(0, 2) == 0x4A9u && pcs_pent(0, 3) == 0x2A9u && pcs_pent(9, 2) == pcs_of(0, 7),
          "PENTATONIC: C major's, C minor's, C dorian's five; A minor's is C major's (%03X %03X %03X)", pcs_pent(0, 1), pcs_pent(0, 2), pcs_pent(0, 3));
    r = 0; m = 1; key_walk_to(&r, &m, WD_RELATIVE, 0, 1, 0); ok = r == 9u && m == 2u;
    key_walk_to(&r, &m, WD_RELATIVE, 0, 1, 0); ok &= r == 0u && m == 1u;
    CHECK(ok, "RELATIVE: C major to A minor, and back");
    r = 0; m = 1; key_walk_to(&r, &m, WD_PARALLEL, 0, 1, 0); ok = r == 0u && m == 2u;
    key_walk_to(&r, &m, WD_PARALLEL, 0, 1, 0); ok &= r == 0u && m == 1u;
    CHECK(ok, "PARALLEL: C major to C minor, and back");
    r = 0; m = 1; key_walk_to(&r, &m, WD_BRIGHTER, 0, 1, 0); ok = r == 0u && m == 5u && __builtin_popcount(pcs_of(0, 1) ^ pcs_of(r, m)) == 2;
    key_walk_to(&r, &m, WD_BRIGHTER, 0, 1, 0); ok &= r == 1u && m == 12u && __builtin_popcount(pcs_of(0, 5) ^ pcs_of(r, m)) == 2;
    CHECK(ok, "BRIGHTER: C major, C lydian (F#), C# locrian (C#): a note raised each time (%u %u)", r, m);
    r = 0; m = 12; key_walk_to(&r, &m, WD_DARKER, 0, 12, 0); ok = r == 11u && m == 5u && pcs_of(r, m) == (pcs_of(0, 12) & ~1u) + 0x800u;
    r = 0; m = 1; key_walk_to(&r, &m, WD_DARKER, 0, 1, 0); ok &= r == 0u && m == 6u;
    CHECK(ok, "DARKER: C locrian to B lydian (C lowered); C major to C mixolydian");
    for (i = 0, ok = 1; i < 8u; i++) { r = 0; m = 1; key_walk_to(&r, &m, WD_MEDIANTS, 0, 1, i); ok &= (r == 3u || r == 4u || r == 8u || r == 9u) && m == 1u; }
    CHECK(ok, "MEDIANTS: the root a third away, the mood kept");
    for (i = 0, ok = 1, out = 0; i < 64u; i++) {
        uint32_t pc;
        r = 0; m = 1; key_walk_to(&r, &m, WD_NEAR, 0, 1, i * 2654435761u);
        pc = pcs_of(r, m);
        ok &= __builtin_popcount(pc ^ pcs_of(0, 1)) <= 2;   /* one sharp or flat at most */
        out += pc != pcs_of(0, 1) || r != 0u;
        r = 7; m = 1; key_walk_to(&r, &m, WD_NEAR, 0, 1, i * 2654435761u);
        ok &= __builtin_popcount(pcs_of(r, m) ^ pcs_of(0, 1)) <= 2;
    }
    CHECK(ok && out == 64u, "NEAR HOME: always a key one sharp or flat from home (or home), never further (%u away)", out);

    /* ---- the walk, playing: RELATIVE every bar ---- */
    set.key_root = 0; set.mood = 1; set.walk = 1; set.walk_dir = WD_RELATIVE;
    btn(HB_BTN_PLAY);
    run_ms(250, 0);
    run_ms(16 * 125, 0);
    CHECK(key_now == 9u && mood_now == 2u, "a bar in: A minor (%u %u)", key_now, mood_now);
    run_ms(16 * 125, 0);
    CHECK(key_now == 0u && mood_now == 1u, "another: C major again (%u %u)", key_now, mood_now);
    btn(HB_BTN_PLAY);
    set.walk = 0; set.walk_dir = 0;

    /* ---- the track's KEY ---- */
    CHECK(lock_note(65, pcs_of(7, 1), pcs_of(0, 1)) == 66u && lock_note(64, pcs_of(0, 2), pcs_of(0, 1)) == 63u
          && lock_note(69, pcs_of(0, 2), pcs_of(0, 1)) == 68u && lock_note(66, pcs_of(0, 1), 0) == 65u,
          "into the key, leaning to the new: C>G F to F#, C>C minor E to E flat, A to A flat; nothing before: down");
    CHECK(lock_move(60, 2, pcs_of(0, 1)) == 64u && lock_move(60, -1, pcs_of(0, 1)) == 59u && lock_move(61, 1, pcs_of(0, 1)) == 62u
          && lock_move(60, 3, 0) == 63u, "moving in the key's notes: C up 2 is E, down 1 B; free: semitones");
    set.key_root = 0; set.mood = 2;                     /* C minor */
    t8(R_STEPS, P_RANDOM, 0);
    tracks[7].dest = DEST_VOICE;
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 48); slot_set(&tracks[7].pi[0], KIND_PI, 1, 72); slot_set(&tracks[7].pi[0], KIND_PI, 2, 0);
    for (k = 0; k < 16; k++) tracks[7].note[k] = 60;
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na);
    for (k = 0, out = 0; k < 16; k++) out += na[k] <= 127u && !in_pcs(na[k], pcs_of(0, 2));
    CHECK(out > 0u, "FREE: RANDOM's notes, some outside C minor (%u)", out);
    trk_lock[7] = KY_KEY;
    pass_kinds(7, 0, na);
    for (k = 0, bad = 0, n = 0; k < 16; k++) { bad += na[k] <= 127u && !in_pcs(na[k], pcs_of(0, 2)); n += disp[7][k].by == BY_KEY; }
    CHECK(!bad && n > 0u, "THE KEY: every note in C minor (%u outside), %u pulled in and shown so", bad, n);
    trk_lock[7] = KY_PENT;
    pass_kinds(7, 0, na);
    for (k = 0, bad = 0; k < 16; k++) bad += na[k] <= 127u && !in_pcs(na[k], pcs_pent(0, 2));
    CHECK(!bad, "PENTATONIC: C minor's five (%u outside)", bad);
    trk_lock[7] = KY_BRIGHTER;
    pass_kinds(7, 0, na);
    for (k = 0, bad = 0; k < 16; k++) bad += na[k] <= 127u && !in_pcs(na[k], pcs_of(0, 3));
    CHECK(!bad, "BRIGHTER: C dorian, C minor's A raised (%u outside)", bad);
    trk_lock[7] = KY_CHORD;
    pass_kinds(7, 0, na);
    for (k = 0, bad = 0; k < 16; k++) bad += na[k] <= 127u && !in_pcs(na[k], chord_mask);
    CHECK(!bad && chord_mask == 0x089u, "THE CHORD: C, E flat, G (%u outside)", bad);
    trk_lock[7] = KY_KEY; trk_spice[7] = 100;
    pass_kinds(7, 0, na);
    for (k = 0, bad = 0, out = 0; k < 16; k++) {
        int o2 = na[k] <= 127u && !in_pcs(na[k], pcs_of(0, 2));
        if (k % 4u == 0u) bad += o2; else out += o2;
    }
    CHECK(!bad && out > 0u, "SPICE 100%%: the beats in the key, %u notes off them left outside", out);
    trk_spice[7] = 0;
    btn(HB_BTN_PLAY);
    tracks[7].snd[S_ENGINE] = E_DRUMS;
    CHECK(lock_pcs(7) == 0u, "a drum track: never pulled into a key");
    sound_preset(tracks[7].snd, sound_preset_of("ACID"));

    /* MUTATE, in the key's notes */
    t8(R_STEPS, P_STEPS, F_MUTATE);
    tracks[7].dest = DEST_VOICE;
    for (k = 0; k < 16; k++) tracks[7].note[k] = (uint8_t)(k % 2 ? REST : 60);
    slot_set(&tracks[7].fx[0], KIND_FX, 0, 100); slot_set(&tracks[7].fx[0], KIND_FX, 1, 1); slot_set(&tracks[7].fx[0], KIND_FX, 2, 0);
    trk_lock[7] = KY_KEY;
    btn(HB_BTN_PLAY);
    pass_kinds(7, 0, na); pass_kinds(7, 0, na);
    for (k = 0, bad = 0, out = 0; k < 16; k++) if (na[k] <= 127u) { bad += !in_pcs(na[k], pcs_of(0, 2)); out += na[k] != 60u; }
    CHECK(!bad && out > 0u, "MUTATE on a track in C minor: %u notes moved, all in the key (%u outside)", out, bad);
    btn(HB_BTN_PLAY);

    /* the walk: a line with F, the key C major to G major: F leans to F# */
    t8(R_STEPS, P_STEPS, 0);
    tracks[7].dest = DEST_VOICE;
    for (k = 0; k < 16; k++) tracks[7].note[k] = 65;
    trk_lock[7] = KY_KEY;
    set.key_root = 0; set.mood = 1; set.walk = 3; set.walk_dir = WD_FIFTHS;   /* (every 4 bars) */
    btn(HB_BTN_PLAY);
    for (i = 0; i < 4000u && key_now != 7u; i++) run_ms(5, 0);
    pass_kinds(7, 0, na);
    CHECK(key_now == 7u && na[0] == 66u, "the key walks to G major: F, outside it, to F# (%u, %u)", key_now, na[0]);
    btn(HB_BTN_PLAY);
    set.walk = 0;

    /* scenes keep it; a set keeps it; a set from before: FREE, its SCALE's THE KEY still THE KEY */
    trk_lock[7] = KY_PARALLEL; scene_store(0);
    trk_lock[7] = KY_KEY; scene_store(1);
    scene_recall(0);
    CHECK(trk_lock[7] == KY_PARALLEL, "a scene brings back the track's KEY");
    set.scene_a = 0; set.scene_b = 1; set.fade = 40; scene_fade();
    ok = trk_lock[7] == KY_PARALLEL;
    set.fade = 60; scene_fade();
    CHECK(ok && trk_lock[7] == KY_KEY, "the crossfader: the scene's KEY halfway");
    scene_free(); set.fade = 0;
    trk_lock[7] = KY_PENT; trk_spice[7] = 35; trk_live[7] = 1;
    slot_add(7, KIND_FX); slot_type(7, KIND_FX, 0, F_SCALE);
    CHECK(seq_save() == 0, "saved");
    trk_lock[7] = KY_FREE; trk_spice[7] = 0; trk_live[7] = 0;
    CHECK(seq_load() == 0 && trk_lock[7] == KY_PENT && trk_spice[7] == 35 && trk_live[7] == 1, "loaded: KEY, SPICE, LIVE KEYS as saved");
    tracks[7].fx[0].p[1] = 10;                          /* (as a set from before kept THE KEY) */
    CHECK(seq_save() == 0, "saved again");
    for (i = bank_n; i-- > 0u;) if (bank[i] == 0xF1u) { bank[i] = 0; break; }   /* (and without the KEYs' mark, the last: a set from before them) */
    CHECK(seq_load() == 0 && trk_lock[7] == KY_FREE && trk_lock[0] == KY_FREE && slot_get(&tracks[7].fx[0], KIND_FX, 1) == (int32_t)SC_THEKEY,
          "a set from before: FREE as it played; SCALE's THE KEY still THE KEY (%d)", slot_get(&tracks[7].fx[0], KIND_FX, 1));

    /* FX > KEY on the panel */
    clear_track(7);
    enc(HB_ENC_ALGORITHM, 7);
    btn(HB_BTN_FX);
    tap(BK[4]);
    trk_lock[7] = KY_FREE;
    enc(HB_ENC_KNOB1, 1);
    CHECK(trk_lock[7] == KY_KEY, "FX, the fifth black key: the KEY; its first knob: THE KEY");
    enc(HB_ENC_PRESETS, 4);
    CHECK(trk_lock[7] == KY_PARALLEL, "PRESETS turns it too (%u)", trk_lock[7]);
    enc(HB_ENC_KNOB2, 30); enc(HB_ENC_KNOB3, 1);
    CHECK(trk_spice[7] == 30 && trk_live[7] == 1, "SPICE, LIVE KEYS (%u %u)", trk_spice[7], trk_live[7]);
    enc(HB_ENC_PRESETS, -2);
    set.key_root = 0; set.mood = 2; seq_preview();
    shot("fx-key");
    btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO);
    down(HB_BTN_SEL); enc(HB_ENC_KNOB2, 2); up(HB_BTN_SEL);   /* (SEL: ten at a time, no list) */
    enc(HB_ENC_KNOB4, 20);
    CHECK(set.mood == NSCALE - 1u && set.walk_dir == WD_N - 1u, "GLO > THE KEY: up to PELOG, NEAR HOME (%u %u)", set.mood, set.walk_dir);
    snprintf(nm, sizeof nm, "glo-key-walks");
    shot(nm);
    set.mood = 2; set.walk_dir = 0;
    trk_spice[7] = 0; trk_live[7] = 0; trk_lock[7] = KY_FREE;
    enc(HB_ENC_ALGORITHM, -7);
    home();
}

/* the chord modules, and the ARP's new ways: LISTEN, VOICE, BASSIST, COUNTER, MOTIF; held keys, its own speed,
 * SOURCE; DUCK, GROOVE */
static uint32_t pcs_heard(uint32_t from_pass_hs)        /* the notes hs holds, as pitch classes (bits) */
{
    uint32_t st, j, m = 0;
    (void)from_pass_hs;
    for (st = 0; st < MAXSTEP; st++) for (j = 0; j < hs[st].n; j++) m |= 1u << (hs[st].p[j] % 12u);
    return m;
}
static void choose(uint32_t t) { home(); enc(HB_ENC_ALGORITHM, -7); enc(HB_ENC_ALGORITHM, (int32_t)t); }


/* ---- a chord lane: CHORDS WRITTEN (the track's own steps, each a chord's root), its TYPE, THE CHORD, GENERATE's ---- */
static uint32_t chord_at_step(uint32_t t, uint32_t st)  /* the chord now while track t plays its step st (root << 16 | mask) */
{
    uint32_t i;
    for (i = 0; i < 4000u && pos[t] != st; i++) run_ms(5, 0);
    run_ms(300, 0);
    return (uint32_t)chord_root << 16 | chord_mask;
}
#define PCS3(a, b, c) (1u << (a) | 1u << (b) | 1u << (c))
static void written_test(void)
{
    slot_t *w, *f;
    uint32_t c, k, t, st, n, lead, bad;
    uint8_t deg[12];
    hush();
    if (running) btn(HB_BTN_PLAY);
    seq_plain(); free_keys();
    set.ntracks = 4; set.tempo = 120; set.key_root = 0; set.mood = 1;   /* (C major) */
    for (t = 0; t < 4u; t++) { clear_track(t); tracks[t].mute = 0; tracks[t].dest = DEST_VOICE; }
    slot_add(0, KIND_RH); slot_type(0, KIND_RH, 0, R_EUCLID);   /* track 1: a fixed progression (I V VI IV) */
    slot_add(0, KIND_PI); slot_type(0, KIND_PI, 0, P_CHORDS);
    slot_add(1, KIND_RH); slot_type(1, KIND_RH, 0, R_STEPS);    /* track 2: the chord lane, a bar a step */
    slot_add(1, KIND_PI); slot_type(1, KIND_PI, 0, P_CHORDS);
    w = &tracks[1].pi[0];
    slot_set(w, KIND_PI, 0, PG_WRITTEN); slot_set(w, KIND_PI, 2, 4);   /* (TONES: ALL) */
    tracks[1].len = 4; tracks[1].div = (uint8_t)div_code(13);
    tracks[1].note[0] = 48; tracks[1].note[1] = 57; tracks[1].note[3] = 55;   /* C, A, (rest), G */
    for (st = 0; st < 4u; st++) tracks[1].gate[st] = 16;
    btn(HB_BTN_PLAY);
    c = chord_at_step(1, 0);
    CHECK(c == (0u << 16 | PCS3(0, 4, 7)), "WRITTEN, a C: C major (%05X)", c);
    c = chord_at_step(1, 1);
    CHECK(c == (9u << 16 | PCS3(9, 0, 4)), "an A: A minor, the key's own (%05X)", c);
    c = chord_at_step(1, 2);
    CHECK(c == (9u << 16 | PCS3(9, 0, 4)), "a rest: A minor held (%05X)", c);
    c = chord_at_step(1, 3);
    CHECK(c == (7u << 16 | PCS3(7, 11, 2)), "a G: G major; before track 1's own I V VI IV (%05X)", c);
    btn(HB_BTN_PLAY);
    tracks[1].note[2] = 58;                             /* A#: outside C major */
    btn(HB_BTN_PLAY);
    c = chord_at_step(1, 2);
    CHECK(c == (10u << 16 | PCS3(10, 2, 5)), "an A#, outside the key: its own major, borrowed (%05X)", c);
    n = chords_prog(1, w, deg, &k);
    CHECK(n == 4u && deg[0] == 1u && deg[1] == 6u && deg[2] == 16u + 10u && deg[3] == 5u && k == 2u, "its progression shown: I VI A# V, the third now (%u: %u %u %u %u, %u)",
          n, deg[0], deg[1], deg[2], deg[3], k);
    slot_set(w, KIND_PI, 5, CT_SEVENTHS);
    c = chord_at_step(1, 2);
    CHECK(c == (10u << 16 | PCS3(10, 2, 5) | 1u << 8), "SEVENTHS, the A#: A# seventh, its G# (%05X)", c);
    c = chord_at_step(1, 0);
    CHECK(c == (0u << 16 | PCS3(0, 4, 7) | 1u << 11), "SEVENTHS, the C: C major seventh (%05X)", c);
    slot_set(w, KIND_PI, 5, CT_SUS4);
    c = chord_at_step(1, 0);
    CHECK(c == (0u << 16 | PCS3(0, 5, 7)), "SUS 4: C F G (%05X)", c);
    slot_set(w, KIND_PI, 5, CT_SUS2);
    c = chord_at_step(1, 0);
    CHECK(c == (0u << 16 | PCS3(0, 2, 7)), "SUS 2: C D G (%05X)", c);
    slot_set(w, KIND_PI, 5, CT_ADD9);
    c = chord_at_step(1, 0);
    CHECK(c == (0u << 16 | PCS3(0, 4, 7) | 1u << 2), "ADD 9: C E G D (%05X)", c);
    btn(HB_BTN_PLAY);
    choose(1); shot("chords-written");

    /* what it plays: the chord (ALL, as TYPE makes it); THE CHORD on another track plays the chord now */
    slot_set(w, KIND_PI, 5, CT_TRIADS);
    for (st = 0; st < 4u; st++) tracks[1].note[st] = 57;   /* (A minor, every bar) */
    tracks[1].len = 1; tracks[1].div = 1;
    listen(1);
    c = pcs_heard(0);
    CHECK(c == PCS3(9, 0, 4), "it plays it: A C E (%03X)", c);
    slot_set(w, KIND_PI, 5, CT_SEVENTHS);
    listen(1);
    c = pcs_heard(0);
    CHECK(c == (PCS3(9, 0, 4) | 1u << 7), "SEVENTHS, ALL: A C E G (%03X)", c);
    slot_set(w, KIND_PI, 5, CT_TRIADS);
    {                                                   /* SWARM's VOICES: CHORD, the chord on one voice */
        uint32_t nt, lv, nv[2];
        sound_preset(tracks[1].snd, sound_preset_of("HALO"));
        tracks[1].len = 4; tracks[1].div = (uint8_t)div_code(13);   /* (a chord a bar, held) */
        for (k = 0; k < 2u; k++) {
            tracks[1].snd[W_VOICES] = (uint8_t)(k ? 3u : 1u);
            if (running) btn(HB_BTN_PLAY);
            hush(); btn(HB_BTN_PLAY); run_ms(800, 0);
            nv[k] = voice_held_of(1, &nt, &lv);
            btn(HB_BTN_PLAY);
        }
        CHECK(nv[0] == 3u && nv[1] == 1u, "SWARM, VOICES 5: the chord on 3 voices; CHORD: on 1 (%u, %u)", nv[0], nv[1]);
        listen(1);
        btn(HB_BTN_PLAY);
        CHECK(pcs_heard(0) == PCS3(9, 0, 4), "and every note of it given (MIDI, the screens) (%03X)", pcs_heard(0));
        sound_preset(tracks[1].snd, sound_preset_of("PAD"));
        tracks[1].len = 1; tracks[1].div = 1;
    }
    slot_add(2, KIND_RH); slot_type(2, KIND_RH, 0, R_EUCLID); slot_set(&tracks[2].rh[0], KIND_RH, 0, 16);
    slot_add(2, KIND_PI); slot_type(2, KIND_PI, 0, P_CHORDS);
    f = &tracks[2].pi[0];
    slot_set(f, KIND_PI, 0, PG_THECHORD); slot_set(f, KIND_PI, 2, 4);
    listen(2);
    c = pcs_heard(0);
    CHECK(c == PCS3(9, 0, 4), "track 3, THE CHORD: the chord lane's, A minor (%03X)", c);
    tracks[1].note[0] = 53;                             /* (an F major lane now) */
    for (st = 1; st < 4u; st++) tracks[1].note[st] = 53;
    run_ms(600, 0);
    listen(2);
    c = pcs_heard(0);
    CHECK(c == PCS3(5, 9, 0) && chord_root == 5u, "it follows: F major (%03X)", c);
    btn(HB_BTN_PLAY);

    /* GENERATE: the pad a chord lane, 4 or 8 chords two bars each; the stab follows it, the whole chord, the pad then a note
     * of it in turn */
    uint8_t snd[NTRACK][sizeof tracks[0].snd];
    for (t = 0; t < NTRACK; t++) memcpy(snd[t], tracks[t].snd, sizeof snd[t]);   /* (the sounds the next tests had) */
    gen.style = GS_TECHNO; gen.complexity = 50; gen.lock = 0; set.ntracks = 8;
    gen_build_all();
    for (t = 0, lead = NTRACK, bad = 0; t < 8u; t++)
        for (k = 0; k < NPI; k++) {
            const slot_t *s = &tracks[t].pi[k];
            if (s->type != P_CHORDS) continue;
            if (slot_get(s, KIND_PI, 0) == PG_WRITTEN) { if (lead == NTRACK) lead = t; else bad++; }
            else bad += slot_get(s, KIND_PI, 0) != PG_THECHORD || slot_get(s, KIND_PI, 2) != 4;
        }
    CHECK(lead == 3u && !bad && tracks[2].pi[0].type == P_CHORDS, "TECHNO: track 4's pad the chord lane, the stab on THE CHORD, ALL of it (%u, %u)", lead, bad);
    if (lead < NTRACK) {
        for (st = 0, n = 0; st < MAXSTEP; st++) n += tracks[lead].note[st] <= 127u;
        CHECK((n == 4u || n == 8u) && track_len(lead) == n && tracks[lead].div == div_code(15) && slot_get(&tracks[lead].pi[0], KIND_PI, 2) == 3,
              "its steps: %u chords, two bars each, IN TURN", n);
    }
    gen.style = GS_AMBIENT;
    gen_build_all();
    for (t = 0, lead = NTRACK; t < 8u; t++) if (tracks[t].pi[0].type == P_CHORDS && slot_get(&tracks[t].pi[0], KIND_PI, 0) == PG_WRITTEN) lead = t;
    CHECK(lead == 1u && tracks[1].div == div_code(15) && trk_lock[kit_track() % NTRACK] == KY_CHORD,
          "AMBIENT: the drone pad the chord lane, two bars a chord; LANES' KEY: THE CHORD (%u)", lead);
    for (t = 0; t < NTRACK; t++) memcpy(tracks[t].snd, snd[t], sizeof snd[t]);
    hush();
}

/* ---- the eight new modulators: BOUNCE, LORENZ, DRUNK, SPRING, FOLLOW, LOUDNESS, PHRASE, MATH ---- */
static float mo(uint32_t m) { return (float)mod_out[m] * (1.0f / 32767.0f); }
static void modsrc_test(void)
{
    float v[400], a, b, mx, mn, dmax;
    uint32_t i, k, n, st;
    hush();
    if (running) btn(HB_BTN_PLAY);
    seq_plain(); free_keys();
    set.tempo = 120; set.ntracks = 2;
    for (k = 0; k < NROUTE; k++) route_remove(k);
    for (k = 0; k < NMOD; k++) mod_type(k, M_OFF);

    /* BOUNCE, every bar: dropped from the top, each bounce lower */
    mod_type(0, M_BOUNCE); mod_set(0, 0, NHIT);        /* (DROP: 1 BAR) */
    btn(HB_BTN_PLAY);
    for (i = 0; i < 4000u && !(pos[0] == 0u && mo(0) > 0.97f); i++) run_ms(1, 0);
    for (i = 0; i < 190u; i++) { v[i] = mo(0); run_ms(10, 0); }
    {                                                   /* (its peaks after the drop, each lower; down near the floor between) */
        uint32_t peaks = 0, lows = 0, lower = 1;
        float last = 2.0f;
        for (i = 1; i + 1u < 150u; i++) {                /* (1.5 s: before the next bar's drop) */
            if (v[i] > v[i - 1u] && v[i] >= v[i + 1u] && v[i] > 0.01f) { lower &= v[i] < last; last = v[i]; peaks++; }
            if (v[i] < v[i - 1u] && v[i] <= v[i + 1u] && v[i] < 0.1f) lows++;
        }
        CHECK(v[0] > 0.9f && peaks >= 3u && lows >= 3u && lower, "BOUNCE, 1 BAR: from the top, %u bounces (%u lows), each lower (%d)", peaks, lows, lower);
    }
    mod_set(0, 0, 0); mod_set(0, 2, 0);                 /* (DROP: track 1's hits; ELASTIC 0: it stays down) */
    for (i = 0; i < 300u && mo(0) < 0.2f; i++) run_ms(5, 0);
    CHECK(mo(0) > 0.2f, "BOUNCE on track 1's hits: dropped by a note (%.2f)", mo(0));
    btn(HB_BTN_PLAY);

    /* LORENZ: smooth, both ways, never stuck; CHAOS 0: it settles */
    mod_type(1, M_LORENZ);
    for (i = 0; i < 300u; i++) { v[i] = mo(1); run_ms(10, 0); }
    for (i = 1, mx = -2, mn = 2, dmax = 0; i < 300u; i++) {
        float d = v[i] - v[i - 1u];
        if (v[i] > mx) mx = v[i]; if (v[i] < mn) mn = v[i];
        if (d < 0) d = -d; if (d > dmax) dmax = d;
    }
    CHECK(mx > 0.3f && mn < -0.3f && dmax < 0.25f, "LORENZ: both ways (%.2f .. %.2f), smooth (%.2f a 10 ms at most)", mn, mx, dmax);
    mod_set(1, 2, 0); mod_set(1, 0, 110);
    run_ms(8000, 0);
    for (i = 0; i < 50u; i++) { v[i] = mo(1); run_ms(10, 0); }
    for (i = 1, dmax = 0; i < 50u; i++) { float d = v[i] - v[0]; if (d < 0) d = -d; if (d > dmax) dmax = d; }
    CHECK(dmax < 0.05f, "LORENZ, CHAOS 0: settled (%.3f)", dmax);

    /* DRUNK: a step at most STEP each 1/16, inside -1..1, wandering */
    mod_type(2, M_DRUNK); mod_set(2, 0, 0); mod_set(2, 1, 10); mod_set(2, 2, 0);   /* (1/16, 10%, not smoothed) */
    btn(HB_BTN_PLAY);
    for (i = 0; i < 300u; i++) { v[i] = mo(2); run_ms(25, 0); }
    btn(HB_BTN_PLAY);
    for (i = 1, mx = -2, mn = 2, dmax = 0, n = 0; i < 300u; i++) {
        float d = v[i] - v[i - 1u];
        if (v[i] > mx) mx = v[i]; if (v[i] < mn) mn = v[i];
        if (d < 0) d = -d; if (d > dmax) dmax = d;
        n += d > 0.001f;
    }
    CHECK(dmax <= 0.41f && mx <= 1.0f && mn >= -1.0f && mx - mn > 0.1f && n > 50u, "DRUNK: small steps (%.2f at most), wandering (%.2f .. %.2f)", dmax, mn, mx);

    /* SPRING: a note kicks it, it swings past rest and back, smaller each time */
    for (st = 0; st < MAXSTEP; st++) tracks[0].note[st] = REST;
    tracks[0].note[0] = 60;                             /* (one note a bar) */
    mod_type(3, M_SPRING); mod_set(3, 1, 30); mod_set(3, 2, 15);
    btn(HB_BTN_PLAY);
    for (i = 0; i < 4000u && !(pos[0] == 0u); i++) run_ms(1, 0);
    run_ms(5, 0);
    for (i = 0; i < 150u; i++) { v[i] = mo(3); run_ms(10, 0); }
    btn(HB_BTN_PLAY);
    for (i = 1, n = 0, a = 0, b = 0; i < 150u; i++) {
        n += (v[i] > 0.0f) != (v[i - 1u] > 0.0f);
        if (i < 40u) { if (v[i] > a) a = v[i]; if (-v[i] > a) a = -v[i]; }
        else if (i > 100u) { if (v[i] > b) b = v[i]; if (-v[i] > b) b = -v[i]; }
    }
    CHECK(n >= 4u && a > 0.3f && b < a * 0.5f, "SPRING: kicked by a note, %u swings past rest, dying away (%.2f, then %.2f)", n, a, b);

    /* FOLLOW: PITCH around C4; DENSITY; GATE */
    mod_type(4, M_FOLLOW); mod_set(4, 2, 0);
    for (st = 0; st < 16u; st++) { tracks[0].note[st] = 72; tracks[0].gate[st] = 8; }
    btn(HB_BTN_PLAY); run_ms(500, 0);
    a = mo(4);
    CHECK(a > 0.48f && a < 0.52f, "FOLLOW, PITCH: C5 is half way up (%.3f)", a);
    mod_set(4, 1, 1); run_ms(2500, 0);
    a = mo(4);
    for (st = 0; st < 16u; st++) tracks[0].note[st] = st % 4u ? REST : 72;
    run_ms(4500, 0);
    b = mo(4);
    CHECK(a > 0.8f && b > 0.15f && b < 0.4f, "DENSITY: every 16th near the top (%.2f), every 4th a quarter (%.2f)", a, b);
    mod_set(4, 1, 2);
    for (i = 0, n = 0, k = 0; i < 200u; i++) { run_ms(5, 0); n += mo(4) > 0.5f; k += mo(4) < 0.5f; }
    CHECK(n > 10u && k > 10u, "GATE: up while a note sounds, down between (%u, %u)", n, k);
    btn(HB_BTN_PLAY);

    /* LOUDNESS: up while it plays, down after */
    mod_type(5, M_LOUD);
    for (st = 0; st < 16u; st++) { tracks[0].note[st] = 60; tracks[0].gate[st] = 12; }
    btn(HB_BTN_PLAY); run_ms(1000, 0);
    a = mo(5);
    btn(HB_BTN_PLAY); hush(); run_ms(2000, 0);
    b = mo(5);
    CHECK(a > 0.05f && b < a * 0.2f, "LOUDNESS: up while track 1 plays (%.2f), down after (%.3f)", a, b);

    /* PHRASE: 2 BARS; RAMP UP half way at the bar; EASE IN an eighth */
    mod_type(6, M_PHRASE); mod_set(6, 0, 2);
    btn(HB_BTN_PLAY);
    for (i = 0; i < 6000u; i++) { float q = seq_clock(); q -= 32.0f * (float)(uint32_t)(q / 32.0f); if (q >= 16.0f && q < 16.3f) break; run_ms(1, 0); }
    a = mo(6);
    mod_set(6, 1, 3); run_ms(3, 0);
    b = mo(6);
    btn(HB_BTN_PLAY);
    CHECK(a > 0.45f && a < 0.56f && b > 0.1f && b < 0.18f, "PHRASE, 2 BARS: half way at the bar (%.2f); EASE IN an eighth there (%.2f)", a, b);

    /* MATH: A = 2 (STEP, 0.5), B = 3 (STEP, -0.3) */
    for (k = 0; k < NMOD; k++) mod_type(k, M_OFF);
    mod_type(1, M_STEP); mod_type(2, M_STEP);
    for (i = 0; i < 16u; i++) { mods[1].val[i] = 50; mods[2].val[i] = -30; }
    mod_type(7, M_MATH); mod_set(7, 0, 1); mod_set(7, 1, 3);
    {
        static const float WANT[5] = {0.2f, 0.8f, -0.3f, 0.5f, 1.0f};
        static const char *const NM[5] = {"SUM", "DIFFERENCE", "MIN", "MAX", "QUANTIZE (3 steps)"};
        for (k = 0; k < 5u; k++) {
            mod_set(7, 2, (int32_t)k); mod_set(7, 3, 0); run_ms(300, 0);
            a = mo(7);
            CHECK(a > WANT[k] - 0.02f && a < WANT[k] + 0.02f, "MATH, %s: %.2f (%.2f)", NM[k], WANT[k], a);
        }
        mod_set(7, 2, 5); mod_set(7, 3, 80); run_ms(300, 0);
        for (i = 0; i < 16u; i++) mods[1].val[i] = -50;
        run_ms(40, 0);
        a = mo(7);
        run_ms(3000, 0);
        b = mo(7);
        CHECK(a > -0.4f && b < -0.45f, "LAG: A from 0.5 to -0.5, slowly (%.2f, then %.2f)", a, b);
    }

    /* the eight on LFO's page, as they play */
    for (k = 0; k < NMOD; k++) mod_type(k, M_BOUNCE + k);
    mod_set(0, 0, NHIT); mod_set(3, 1, 30); mod_set(6, 0, 1);
    mod_set(7, 0, 1); mod_set(7, 1, 3);                 /* (MATH: LORENZ + SPRING) */
    for (st = 0; st < 16u; st++) { tracks[0].note[st] = st % 3u ? REST : (uint8_t)(55 + st); tracks[0].gate[st] = 8; }
    home(); btn(HB_BTN_PLAY); btn(HB_BTN_LFO); btn(HB_BTN_LFO);
    run_ms(7000, 0);
    shot("lfo-new-eight");
    for (k = 0; k < NMOD; k++) { tap(BK[k]); run_ms(10, 0); { char nm[24]; snprintf(nm, sizeof nm, "lfo-new-%u", k + 1u); shot(nm); } }
    btn(HB_BTN_PLAY);
    for (k = 0; k < NROUTE; k++) route_remove(k);
    mod_defaults();
    home();
}

/* ---- OSS_ROS_SHOTS: LFO's ROSTER on a set with a dozen routes, playing (screens only) ---- */
static void roster_shots(void)
{
    uint32_t e;
    mod_type(5, M_CHAOS); mod_type(6, M_CC);
    route_turn(1, dest_slot(1, 0, 1), -35);             /* (the demo's four, and more) */
    route_turn(2, 0x4000u | 1u << 6 | A_CUTOFF, 45);
    route_turn(3, 0x2000u | 2u << 4 | 1u, 25);
    route_turn(5, 0x4000u | 2u << 6 | A_RES, -20);
    route_turn(5, 0x3001u, 15);
    route_turn(6, 0x4000u | 3u << 6 | S_PAN, 60);
    route_turn(7, 0x4000u | A_CUTOFF, 70);
    route_turn(7, dest_slot(1, 0, 0), 25);
    route_turn(4, 0x5000u | 0u << 4 | 1u, 30);
    for (e = 0; e < NROUTE; e++) if (routes[e].src == 7u) routes[e].via = 1u;
    home(); btn(HB_BTN_PLAY); btn(HB_BTN_LFO); run_ms(5000, 0);
    shot("ros-1-roster");
    enc(HB_ENC_PRESETS, 4); run_ms(1500, 0); shot("ros-2-chosen");
    down(HB_BTN_SEL); tap(BK[1]); up(HB_BTN_SEL); run_ms(800, 0); shot("ros-3-track2");
    down(HB_BTN_SEL); tap(BK[1]); up(HB_BTN_SEL);
    btn(HB_BTN_EDIT); run_ms(300, 0); shot("ros-4-where");
    btn(HB_BTN_EDIT); btn(HB_BTN_LFO); run_ms(800, 0); shot("ros-5-modulator");
    btn(HB_BTN_LFO); enc(HB_ENC_PRESETS, 99); run_ms(300, 0); shot("ros-6-new");
    btn(HB_BTN_PLAY);
}

/* ---- OSS_AMB_SHOTS: the ambient pages, on a set GENERATE's AMBIENT made, playing (screens only, no checks) ---- */
static void ambient_shots(void)
{
    uint32_t t, i, pad = NTRACK, lt, hl = NLANE;
    if (running) btn(HB_BTN_PLAY);
    set.ntracks = 8;
    home(); for (i = 0; i < 12u && ui_where() != 6u; i++) btn(HB_BTN_HOME);   /* HOME > GENERATE, STYLE: AMBIENT, SEL: built */
    enc(HB_ENC_KNOB1, -9); enc(HB_ENC_KNOB1, 1);
    gen.complexity = 60;
    down(HB_BTN_SEL); up(HB_BTN_SEL);
    for (t = 0; t < NTRACK; t++) if (tracks[t].pi[0].type == P_CHORDS && slot_get(&tracks[t].pi[0], KIND_PI, 0) == PG_WRITTEN) pad = t;
    lt = kit_track();
    for (i = 0; i < NLANE; i++) if (LANE_HELD(i) && hl == NLANE) hl = i;
    printf("ambient: LANES on track %u, the pad (chord lane) on %u, HOLD lane %u, tempo %u\n", lt + 1u, pad + 1u, hl + 1u, set.tempo);
    btn(HB_BTN_PLAY); run_ms(9000, 0);
    shot("amb-1-generate");
    choose(lt); run_ms(3000, 0); shot("amb-2-tracks");
    btn(HB_BTN_HOME); run_ms(8000, 0); shot("amb-3-lanes");
    home(); for (i = 0; i < 12u && ui_where() != 8u; i++) btn(HB_BTN_HOME);
    run_ms(500, 0); shot("amb-4-dice");
    CHECK(AUTO_DICE == 3u && gen_change == 3u, "AMBIENT: CHANGE, a lane's notes new every 16 bars");
    home(); for (i = 0; i < 12u && ui_where() != 6u; i++) btn(HB_BTN_HOME);
    enc(HB_ENC_KNOB4, -1); run_ms(50, 0); shot("amb-5-change");
    CHECK(gen_change == 2u && AUTO_DICE == 2u, "GENERATE's knob 4 on AMBIENT: CHANGE, 8 bars, at once (%u %u)", gen_change, AUTO_DICE);
    enc(HB_ENC_KNOB4, 1);
    choose(lt); btn(HB_BTN_SEQ);
    if (hl < NLANE) { down(HB_BTN_SEL); enc(HB_ENC_PRESETS, (int32_t)hl - (int32_t)(ui_edit() - NTRACK)); up(HB_BTN_SEL); }
    run_ms(2000, 0); shot("amb-5-seq");
    enc(HB_ENC_SELECT, 9); run_ms(500, 0); shot("amb-6-seq-lane");
    btn(HB_BTN_ENV); run_ms(500, 0); shot("amb-7-lane-env");
    btn(HB_BTN_FX); tap(BK[4]); run_ms(500, 0); shot("amb-8-lanes-key");
    if (pad < NTRACK) {
        choose(pad); btn(HB_BTN_EDIT); tap(BK[5]); btn(HB_BTN_EDIT); run_ms(2500, 0); shot("amb-9-pad-chords");
        btn(HB_BTN_ENV); enc(HB_ENC_SELECT, 2); run_ms(500, 0); shot("amb-10-pad-swarm");
        btn(HB_BTN_SEQ); run_ms(1000, 0); shot("amb-11-pad-seq");
    }
    btn(HB_BTN_PLAY);
}

/* ---- small things: a step at a time, the pickers in groups, undo for every one-track change, a track copied,
 * the tempo tapped, a track soloed ---- */
static void qol_test(void)
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    uint8_t snd0[NS], mut[NTRACK];
    uint32_t k, t, n0;
    double q0, q1;
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    set.ntracks = 8; set.spare[0] = 0;                  /* (eight tracks, no drum machine) */
    for (k = 0; k < NTRACK; k++) { mut[k] = tracks[k].mute; trk_lock[k] = KY_FREE; tracks[k].mute = 0; }
    for (k = 2; k < NTRACK; k++) clear_track(k);

    /* SEQ: PRESETS walks the selected step, the page following; stopped, each heard */
    choose(1); btn(HB_BTN_SEQ);
    tracks[1].len = 32;
    for (k = 0; k < 32u; k++) { tracks[1].note[k] = (uint8_t)(48u + k % 12u); tracks[1].vel[k] = 100u; }
    seq_preview();
    tap(WK[14]);                                        /* step 15 */
    run_ms(1500, 0);
    n0 = run_cap(150); q0 = rms(cap_l, 0, n0);
    M.ui(HB_EV_ENC | HB_ENC_PRESETS, 1);
    n0 = run_cap(150); q1 = rms(cap_l, 0, n0);
    run_ms(100, 0);
    turn(HB_ENC_PRESETS, 1);                            /* 16, 17: the second page */
    CHECK(leds[HB_BTN_OCT_DOWN] == 1 && leds[HB_BTN_OCT_UP] == 0, "PRESETS: a step at a time, onto the second page");
    CHECK(q1 > 4.0 * q0 && q1 > 1e-4, "stopped: each step heard as it's reached (%.5f, %.5f before)", q1, q0);
    shot("seq-step-17");
    turn(HB_ENC_PRESETS, -2);
    CHECK(leds[HB_BTN_OCT_UP] == 1 && leds[HB_BTN_OCT_DOWN] == 0, "and back: the first page");
    tracks[1].len = 16;

    /* the pickers: in groups; a click a step however quick, straight on into the next group, tried where it rests; one
     * undo for the visit */
    t8(R_EUCLID, P_STEPS, 0);
    choose(7); btn(HB_BTN_FX); tap(BK[0]);
    enc(HB_ENC_PRESETS, 1);
    CHECK(ui_pick() == 1u && tracks[7].fx[0].type == 0, "FX 1, PRESETS' first turn: the list, on EMPTY, nothing changed");
    run_ms(300, 0);
    turn(HB_ENC_PRESETS, 1);
    CHECK(tracks[7].fx[0].type == F_CHANCE, "FX 1, PRESETS from EMPTY: CHANCE, NOTES' first (%u)", tracks[7].fx[0].type);
    {
        uint32_t g0, g1;
        mod_group(KIND_FX, mod_pos(KIND_FX, F_CHANCE), &g0, &g1);
        for (k = g0; k < g1; k++) M.ui(HB_EV_ENC | HB_ENC_PRESETS, 1);   /* (quick: no time between) */
        run_ms(20, 0);
        CHECK(ui_pick() == g1 + 1u && tracks[7].fx[0].type == F_CHANCE, "a quick turn: a click a step, straight on into the next group; nothing tried yet (%u)", ui_pick());
        run_ms(250, 0);
        CHECK(tracks[7].fx[0].type == mod_at(KIND_FX, g1) && tracks[7].fx[0].type == F_RULES, "at rest: RULES tried (%u)", tracks[7].fx[0].type);
        enc(HB_ENC_PRESETS, 3);                         /* (three clicks at once: three on) */
        run_ms(250, 0);
        CHECK(tracks[7].fx[0].type == mod_at(KIND_FX, g1 + 3u), "three at once: three on (%u)", tracks[7].fx[0].type);
        enc(HB_ENC_PRESETS, -1); enc(HB_ENC_PRESETS, -1);
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick() && tracks[7].fx[0].type == mod_at(KIND_FX, g1 + 1u), "EDIT before it rests: the highlighted one kept (%u)", tracks[7].fx[0].type);
    }
    down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
    CHECK(tracks[7].fx[0].type == 0, "SEL + OCT+: as before the visit, EMPTY (%u)", tracks[7].fx[0].type);
    for (k = 1, t = 0; k < F_NTYPES; k++) t |= mod_at(KIND_FX, mod_pos(KIND_FX, k)) != k;
    for (k = 1; k < R_NTYPES; k++) t |= mod_at(KIND_RH, mod_pos(KIND_RH, k)) != k;
    for (k = 1; k < P_NTYPES; k++) t |= mod_at(KIND_PI, mod_pos(KIND_PI, k)) != k;
    CHECK(!t && mod_at(KIND_PI, P_NTYPES - 1u) == P_TWELVE, "every module in its picker once; TWELVE last");

    /* PICK: PRESETS' first turn opens the list where you are, then each is tried live; a black key a group, a white key its
     * own; EDIT or the same white key again keeps it; HOME, a knob or another button puts the old one back, knobs and all;
     * EMPTY first; SEL + GLO: HELP over it */
    {
        uint32_t g0, g1, at, w, l;
        static track_t tw[NTRACK];
        static uint8_t lw[NLANE][NS], sw[NS];
        slot_t sv;
        modl_t mv;
        choose(7); btn(HB_BTN_EDIT); tap(BK[0]);
        w = ui_where();
        at = mod_pos(KIND_RH, R_EUCLID);
        enc(HB_ENC_KNOB1, 2);                           /* (EUCLID's knobs not as new: to see them come back) */
        sv = tracks[7].rh[0];
        enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == at + 1u && !memcmp(&sv, &tracks[7].rh[0], sizeof sv), "PICK: PRESETS' first turn opens the list on EUCLID, nothing changed (%u)", ui_pick());
        run_ms(300, 0);
        turn(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == at + 2u && tracks[7].rh[0].type == mod_at(KIND_RH, at + 1u), "the next turn: the next one, tried live (%u)", ui_pick());
        shot("pick-module");
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && ui_where() == w && !memcmp(&sv, &tracks[7].rh[0], sizeof sv), "HOME: EUCLID back as it was, its knobs too");
        enc(HB_ENC_PRESETS, 1); run_ms(300, 0); turn(HB_ENC_PRESETS, 1);
        btn(HB_BTN_SEQ);
        CHECK(!ui_pick() && ui_where() >> 8 == 1u && !memcmp(&sv, &tracks[7].rh[0], sizeof sv), "another button: EUCLID back, and SEQ");
        btn(HB_BTN_EDIT);
        CHECK(ui_where() == w, "(EDIT: back on rhythm 1)");
        enc(HB_ENC_PRESETS, 1); run_ms(300, 0); turn(HB_ENC_PRESETS, 1);
        enc(HB_ENC_KNOB1, sv.p[0] ? -1 : 1);
        CHECK(!ui_pick() && tracks[7].rh[0].type == R_EUCLID && tracks[7].rh[0].p[0] != sv.p[0], "a knob: EUCLID back, and the knob turns it");
        enc(HB_ENC_PRESETS, 1);
        mod_group(KIND_RH, 1u, &g0, &g1); mod_group(KIND_RH, g1, &g0, &g1);
        tap(BK[1]);
        CHECK(tracks[7].rh[0].type == mod_at(KIND_RH, g0) && ui_pick() == g0 + 1u, "a black key: the second group's first (%u)", tracks[7].rh[0].type);
        tap(WK[2]);
        CHECK(tracks[7].rh[0].type == mod_at(KIND_RH, g0 + 2u), "a white key: the group's third");
        tap(WK[2]);
        CHECK(!ui_pick() && tracks[7].rh[0].type == mod_at(KIND_RH, g0 + 2u) && ui_where() == w, "the same white key again: kept, closed");
        tap(WK[0]);
        CHECK(tracks[7].rh[0].type == mod_at(KIND_RH, g0 + 2u), "closed: the white keys their own again");
        enc(HB_ENC_PRESETS, 1); run_ms(300, 0); turn(HB_ENC_PRESETS, 1);
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick() && ui_where() == w && tracks[7].rh[0].type == mod_at(KIND_RH, g0 + 3u), "EDIT: the next one kept");
        enc(HB_ENC_PRESETS, -1);
        for (k = 0; k < 12u; k++) { enc(HB_ENC_PRESETS, -3); run_ms(200, 0); }
        CHECK(ui_pick() == 1u && tracks[7].rh[0].type == 0u, "quick turns back, a group at a time: EMPTY, the first line");
        tap(WK[0]);
        mod_group(KIND_RH, 1u, &g0, &g1);
        CHECK(tracks[7].rh[0].type == mod_at(KIND_RH, 1u), "on EMPTY, white key 1: the first group's first");
        down(HB_BTN_SEL); btn(HB_BTN_GLO); up(HB_BTN_SEL);
        CHECK(ui_help() && ui_pick(), "SEL + GLO: HELP over the list");
        shot("pick-help");
        btn(HB_BTN_EDIT);
        CHECK(!ui_help() && ui_pick() == 2u, "a button closes HELP: back in the list");
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick() && tracks[7].rh[0].type == mod_at(KIND_RH, 1u), "EDIT: kept");
        tracks[7].rh[0].type = R_EUCLID;

        /* LFO: the types in six groups */
        home(); btn(HB_BTN_LFO); btn(HB_BTN_LFO); tap(BK[7]);
        mods[7].type = M_OFF;
        enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == 1u && mods[7].type == M_OFF, "LFO: the list, on OFF");
        enc(HB_ENC_PRESETS, 1); run_ms(200, 0);         /* (tried once PRESETS rests) */
        CHECK(ui_pick() == 2u && mods[7].type == M_LFO, "LFO: OFF first, then SHAPES: LFO (%u)", mods[7].type);
        tap(BK[3]);
        CHECK(mods[7].type == M_BOUNCE, "black key 4: MOTION, BOUNCE (%u)", mods[7].type);
        tap(WK[3]);
        CHECK(mods[7].type == M_PENDULUM, "white key 4: PENDULUM");
        run_ms(1500, 0);
        shot("pick-lfo");
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick() && mods[7].type == M_PENDULUM, "EDIT: PENDULUM kept");
        enc(HB_ENC_KNOB1, 3);
        mv = mods[7];
        enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, -2); run_ms(200, 0);
        CHECK(mods[7].type == M_SPRING, "tried: SPRING");
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && !memcmp(&mv, &mods[7], sizeof mv), "HOME: PENDULUM back, its knobs too");
        mod_type(7, M_OFF);

        /* ENV: the sounds by kind, then yours, then LANES */
        choose(7); btn(HB_BTN_ENV);
        sound_preset(tracks[7].snd, sound_order(0));
        enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == 1u && preset_idx(tracks[7].snd[S_PRESET]) == sound_order(0), "ENV: the list, on the sound");
        enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == 2u && preset_idx(tracks[7].snd[S_PRESET]) == sound_order(0), "ENV: PRESETS, the next highlighted, not yet tried");
        run_ms(200, 0);
        CHECK(preset_idx(tracks[7].snd[S_PRESET]) == sound_order(1), "at rest: tried");
        tap(BK[1]);
        for (at = 0; sound_kind(sound_order(at)) == PK_BASS; at++) {}
        CHECK(sound_kind(preset_idx(tracks[7].snd[S_PRESET])) == PK_LEAD && preset_idx(tracks[7].snd[S_PRESET]) == sound_order(at),
              "black key 2: LEAD's first (%s)", sound_preset_name(preset_idx(tracks[7].snd[S_PRESET])));
        tap(WK[1]);
        CHECK(preset_idx(tracks[7].snd[S_PRESET]) == sound_order(at + 1u), "white key 2: LEAD's second");
        shot("pick-sound");
        tap(BK[10]);                                    /* (past the last group: LANES) */
        CHECK(kit_track() == NTRACK && preset_idx(tracks[7].snd[S_PRESET]) == sound_order(at + 1u), "a black key past the last group: nothing");
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick() && ui_where() >> 8 == 5u && preset_idx(tracks[7].snd[S_PRESET]) == sound_order(at + 1u), "EDIT: kept, still ENV");
        tracks[7].snd[S_PAN] = 33;                      /* (a tweak, to see it come back) */
        for (k = 0; k < NS; k++) sw[k] = tracks[7].snd[k];
        for (l = 0; l < NLANE; l++) for (k = 0; k < NS; k++) lw[l][k] = lanes[l].snd[k];
        enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, 1);
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && !memcmp(sw, tracks[7].snd, NS), "HOME: the sound back as it was, the tweak too");
        enc(HB_ENC_PRESETS, 1);
        for (k = 0; k < 300u && kit_track() != 7u; k++) turn(HB_ENC_PRESETS, 1);
        CHECK(kit_track() == 7u, "past the sounds: a set of 8 tried, LANES on track 8");
        btn(HB_BTN_HOME);
        for (l = 0, k = 0; l < NLANE; l++) k |= (uint32_t)memcmp(lw[l], lanes[l].snd, NS);
        CHECK(!ui_pick() && kit_track() == NTRACK && !k && !memcmp(sw, tracks[7].snd, NS), "HOME: the track as it was, no LANES, the lanes' sounds back");

        /* GENERATE: the style chosen, nothing built till SEL */
        home(); for (k = 0; k < 6u; k++) btn(HB_BTN_HOME);
        memcpy(tw, tracks, sizeof tw);
        gen.style = GS_RANDOM;
        enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == 1u && gen.style == GS_RANDOM, "GENERATE: the list, on RANDOM");
        enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == 2u && gen.style == GS_AMBIENT && !memcmp(tw, tracks, sizeof tw), "GENERATE: PRESETS chooses AMBIENT, nothing built");
        tap(BK[2]);
        CHECK(gen.style == GS_TECHNO, "black key 3: DANCE, TECHNO (%u)", gen.style);
        shot("pick-style");
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && ui_where() == (0u << 8 | 6u) && !memcmp(tw, tracks, sizeof tw), "HOME: closed, on GENERATE, nothing built");
        gen.style = GS_RANDOM;
    }

    /* PICK for a knob's long list (BREAKS' PATTERN, MORSE's WORD, TUNES' TUNE, SCALE's SCALE, the KEY's MOOD): its first turn
     * opens it on the value; that knob or PRESETS a step a click, tried where it rests; a black key a group, a white key its
     * own; EDIT keeps, HOME puts back, another knob puts back and turns; SEL + the knob ten at a time, no list */
    {
        uint8_t mood0 = set.mood;
        clear_track(6);
        slot_add(6, KIND_RH); slot_type(6, KIND_RH, 0, R_BREAKS);
        tracks[6].rh[0].p[0] = 0;                       /* AMEN */
        choose(6); btn(HB_BTN_EDIT); tap(BK[0]);
        enc(HB_ENC_KNOB1, 1);
        CHECK(ui_pick() == 1u && tracks[6].rh[0].p[0] == 0, "BREAKS' PATTERN: the first turn opens its list on AMEN, nothing changed (%u)", ui_pick());
        enc(HB_ENC_KNOB1, 1); run_ms(200, 0);
        CHECK(ui_pick() == 2u && tracks[6].rh[0].p[0] == 1, "the knob again: FUNKY DRUM, tried where it rests (%u)", tracks[6].rh[0].p[0]);
        enc(HB_ENC_PRESETS, 1); run_ms(200, 0);
        CHECK(tracks[6].rh[0].p[0] == 2, "PRESETS moves in it too: IMPEACH");
        tap(BK[2]);
        CHECK(tracks[6].rh[0].p[0] == 10, "black key 3: HOUSE's first, FOUR FLOOR (%u)", tracks[6].rh[0].p[0]);
        tap(WK[1]);
        CHECK(tracks[6].rh[0].p[0] == 11, "white key 2: HOUSE");
        shot("pick-breaks");
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && tracks[6].rh[0].p[0] == 0, "HOME: AMEN back");
        enc(HB_ENC_KNOB1, 1); enc(HB_ENC_KNOB1, 3); run_ms(200, 0);
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick() && tracks[6].rh[0].p[0] == 3, "EDIT: LEVEE kept");
        enc(HB_ENC_KNOB1, 1); enc(HB_ENC_KNOB1, 1); run_ms(200, 0);
        k = tracks[6].rh[0].p[1];
        enc(HB_ENC_KNOB2, 1);
        CHECK(!ui_pick() && tracks[6].rh[0].p[0] == 3 && tracks[6].rh[0].p[1] != k, "another knob: LEVEE back, and PART turned");
        down(HB_BTN_SEL); enc(HB_ENC_KNOB1, 1); up(HB_BTN_SEL);
        CHECK(!ui_pick() && tracks[6].rh[0].p[0] == 13, "SEL + the knob: ten on, no list (%u)", tracks[6].rh[0].p[0]);

        slot_type(6, KIND_RH, 0, R_MORSE);
        enc(HB_ENC_KNOB1, 1);
        CHECK(ui_pick() == 1u, "MORSE's WORD: its list, on SOS");
        tap(BK[5]);
        CHECK(tracks[6].rh[0].p[0] == NMORSE - 1u, "black key 6: YOURS");
        tap(BK[1]);
        shot("pick-morse");
        btn(HB_BTN_EDIT);
        CHECK(tracks[6].rh[0].p[0] == 5, "black key 2: GENRES' first, TECHNO, kept (%u)", tracks[6].rh[0].p[0]);

        slot_add(6, KIND_PI); slot_type(6, KIND_PI, 0, P_TUNES);
        tap(BK[5]);                                     /* (pitch 1) */
        enc(HB_ENC_KNOB1, 1);
        CHECK(ui_pick() == 20u, "TUNES' TUNE: its list, on ODE TO JOY, CLASSICAL's first (%u)", ui_pick());
        tap(BK[0]);
        CHECK(tracks[6].pi[0].p[0] == 3, "black key 1: SINGALONG's first, TWINKLE");
        shot("pick-tunes");
        btn(HB_BTN_HOME);
        CHECK(tracks[6].pi[0].p[0] == 0, "HOME: ODE TO JOY back");

        slot_add(6, KIND_FX); slot_type(6, KIND_FX, 0, F_SCALE);
        btn(HB_BTN_FX); tap(BK[0]);
        enc(HB_ENC_KNOB2, 1);
        CHECK(ui_pick() == 1u && tracks[6].fx[0].p[1] == SC_THEKEY, "SCALE's SCALE: its list, THE KEY first (%u)", ui_pick());
        tap(BK[2]);
        CHECK(tracks[6].fx[0].p[1] == 2, "black key 3: DARK's first, MINOR (%u)", tracks[6].fx[0].p[1]);
        shot("pick-scale");
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick() && tracks[6].fx[0].p[1] == 2, "EDIT: MINOR kept");

        set.mood = 1;
        btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO);
        enc(HB_ENC_KNOB2, 1);
        CHECK(ui_pick() == 1u && set.mood == 1u, "GLO > KEY's MOOD: its list, on MAJOR");
        enc(HB_ENC_KNOB2, 1); run_ms(200, 0);
        CHECK(set.mood == 5u, "the next: LYDIAN (%u)", set.mood);
        shot("pick-mood");
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && set.mood == 1u, "HOME: MAJOR back");
        set.mood = mood0;
        clear_track(6);
        choose(7);
    }

    /* FAVOURITES: SAVE in a list stars the highlighted one (again: not); the starred come first (after EMPTY), in their own
     * group, black key 1; marked * in their own group too; kept in the FM-1's settings record */
    {
        uint32_t at = mod_pos(KIND_RH, R_EUCLID), u;
        t8(R_EUCLID, P_STEPS, 0);
        choose(7); btn(HB_BTN_EDIT); tap(BK[0]);
        enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == at + 1u, "the list, on EUCLID");
        btn(HB_BTN_SAVE);
        CHECK(ui_pick() == at + 2u && rec_n > 16u && !memcmp(rec_buf, "OSK3", 4), "SAVE: EUCLID a favourite, FAVOURITES after EMPTY, still on it in its own group; kept on the FM-1");
        tap(BK[0]);
        CHECK(ui_pick() == 2u && tracks[7].rh[0].type == R_EUCLID, "black key 1: FAVOURITES, EUCLID");
        run_ms(300, 0); turn(HB_ENC_PRESETS, 1);
        CHECK(tracks[7].rh[0].type == mod_at(KIND_RH, 1u), "a step on: out of FAVOURITES, WRITTEN's first (%u)", tracks[7].rh[0].type);
        btn(HB_BTN_SAVE);
        tap(BK[0]);
        CHECK(ui_pick() == 2u && tracks[7].rh[0].type == mod_at(KIND_RH, 1u), "two favourites, in the list's order: STEPS first");
        tap(WK[1]);
        CHECK(ui_pick() == 3u && tracks[7].rh[0].type == R_EUCLID, "white key 2: EUCLID");
        shot("pick-favourites");
        btn(HB_BTN_SAVE);
        CHECK(ui_pick() == at + 2u && tracks[7].rh[0].type == R_EUCLID, "SAVE again: EUCLID no longer a favourite, on it in its own group (%u)", ui_pick());
        tap(BK[0]); btn(HB_BTN_SAVE);
        CHECK(ui_pick() == 2u, "STEPS no longer either: no FAVOURITES (%u)", ui_pick());
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && tracks[7].rh[0].type == R_EUCLID, "HOME: EUCLID back");
        enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == at + 1u, "opened again: as it was, no FAVOURITES");
        btn(HB_BTN_HOME);

        btn(HB_BTN_ENV);                                /* a sound, kept the same way */
        sound_preset(tracks[7].snd, sound_order(3));
        enc(HB_ENC_PRESETS, 1);
        u = ui_pick();
        btn(HB_BTN_SAVE);
        CHECK(u == 4u && ui_pick() == 5u, "ENV: SAVE, a sound a favourite: FAVOURITES first (%u %u)", u, ui_pick());
        tap(BK[0]);
        CHECK(ui_pick() == 1u && preset_idx(tracks[7].snd[S_PRESET]) == sound_order(3), "black key 1: FAVOURITES, it");
        btn(HB_BTN_SAVE);
        CHECK(ui_pick() == 4u, "SAVE: no longer");
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick(), "EDIT: closed");
        home();
    }

    /* your own modules and chains: SAVE held on a module's page, a slot, SAVE; YOURS last in its kind's list; SAVE held on
     * the CHAIN page: the whole chain, CHAINS last in that page's list; tried live, EDIT keeps, HOME puts the track's back;
     * a set's save keeps them */
    {
        uint32_t w;
        t8(R_EUCLID, P_STEPS, F_CHANCE);
        tracks[7].rh[0].p[0] = 7;
        choose(7); btn(HB_BTN_EDIT); tap(BK[0]); btn(HB_BTN_EDIT);
        w = ui_where();
        down(HB_BTN_SAVE); run_ms(800, 0); up(HB_BTN_SAVE);
        CHECK(w >> 8 == 2u && (ui_where() & 0x10000u), "SAVE held on EUCLID's page: your module slots (%05X)", ui_where());
        shot("edit-save-module");
        btn(HB_BTN_SAVE);
        CHECK(!(ui_where() & 0x10000u) && own_mod_kind(0) == KIND_RH + 1u && own_mod_type(0) == R_EUCLID, "SAVE: EUCLID 1, yours");
        tracks[7].rh[0].p[0] = 3;
        enc(HB_ENC_PRESETS, 1);
        tap(BK[7]);
        CHECK(ui_pick() == npick(KIND_RH) + 1u && tracks[7].rh[0].type == R_EUCLID && tracks[7].rh[0].p[0] == 7,
              "the list: black key 8, YOURS, EUCLID 1 tried, its 7 pulses (%u %u)", ui_pick(), tracks[7].rh[0].p[0]);
        shot("pick-yours");
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && tracks[7].rh[0].p[0] == 3, "HOME: the track's EUCLID back, 3 pulses");
        enc(HB_ENC_PRESETS, 1); tap(BK[7]); btn(HB_BTN_EDIT);
        CHECK(tracks[7].rh[0].p[0] == 7, "EDIT: yours kept");
        enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, 1); run_ms(200, 0); enc(HB_ENC_PRESETS, -1); run_ms(200, 0);
        CHECK(tracks[7].rh[0].type == R_EUCLID && tracks[7].rh[0].p[0] == 7, "away and back to EUCLID in the list: as it was, knobs and all");
        btn(HB_BTN_HOME);

        home(); choose(7); btn(HB_BTN_EDIT);
        down(HB_BTN_SAVE); run_ms(800, 0); up(HB_BTN_SAVE);
        CHECK(ui_where() == (7u << 8 | 0x10000u), "SAVE held on the CHAIN: your chain slots (%05X)", ui_where());
        shot("chain-save");
        btn(HB_BTN_SAVE);
        CHECK(own_chain_used(0) && own_chain_type(0, 0) == R_EUCLID && own_chain_type(0, NRH) == P_STEPS && own_chain_type(0, NRH + NPI) == F_CHANCE,
              "SAVE: the chain kept, EUCLID, STEPS, CHANCE");
        seq_save(); mine_scan();
        CHECK(own_mod_kind(0) == KIND_RH + 1u && own_chain_used(0), "a set's save keeps them; read back at the start");
        slot_type(7, KIND_RH, 0, R_SNAKE); slot_type(7, KIND_FX, 0, 0);
        enc(HB_ENC_PRESETS, 1);
        tap(BK[8]);
        CHECK(tracks[7].rh[0].type == R_EUCLID && tracks[7].rh[0].p[0] == 7 && tracks[7].fx[0].type == F_CHANCE,
              "black key 9: CHAINS, chain 1 tried, the whole track's (%u %u)", tracks[7].rh[0].type, tracks[7].fx[0].type);
        shot("pick-chains");
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && tracks[7].rh[0].type == R_SNAKE && tracks[7].fx[0].type == 0, "HOME: the track's own chain back");
        enc(HB_ENC_PRESETS, 1); tap(BK[8]); btn(HB_BTN_EDIT);
        CHECK(tracks[7].rh[0].type == R_EUCLID && tracks[7].fx[0].type == F_CHANCE, "EDIT: the chain kept");
        down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
        CHECK(tracks[7].rh[0].type == R_SNAKE && tracks[7].fx[0].type == 0, "SEL + OCT+: as before it");
        down(HB_BTN_SAVE); run_ms(800, 0); up(HB_BTN_SAVE);
        enc(HB_ENC_PRESETS, -1);                        /* (it opens on the first empty: back to chain 1) */
        down(HB_BTN_SEL); btn(HB_BTN_SAVE); up(HB_BTN_SEL);
        btn(HB_BTN_HOME);
        CHECK(!own_chain_used(0) && !(ui_where() & 0x10000u), "chain 1: SEL + SAVE on it, emptied; HOME: out of the slots");
        CHECK(own_mod_save(0, 0, 0, 0) == 0 && !own_mod_kind(0), "(your module emptied too)");
        home();
    }

    /* DICE, then SEL + OCT+: the sound as it was */
    btn(HB_BTN_ENV);
    memcpy(snd0, tracks[7].snd, NS);
    down(HB_BTN_SEL); enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, 1); up(HB_BTN_SEL);
    CHECK(memcmp(snd0, tracks[7].snd, NS) != 0, "DICE: the sound rolled");
    down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
    CHECK(memcmp(snd0, tracks[7].snd, NS) == 0, "SEL + OCT+: as before the first roll");

    /* SEL + ALGO on HOME: the whole track into the next empty one; SEL + OCT+: gone again */
    choose(0);
    down(HB_BTN_SEL); enc(HB_ENC_ALGORITHM, 1); up(HB_BTN_SEL);
    for (t = 0; t < NTRACK && !(t != 0u && tracks[t].rh[0].type == tracks[0].rh[0].type && !memcmp(tracks[t].note, tracks[0].note, MAXSTEP)); t++) {}
    CHECK(t < NTRACK && t >= 2u && !memcmp(tracks[t].snd, tracks[0].snd, NS), "SEL + ALGO: track 1, all of it, into an empty track (%u)", t + 1u);
    if (t < NTRACK) {
        down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
        CHECK(!tracks[t].rh[0].type, "SEL + OCT+: the copy undone (%u)", tracks[t].rh[0].type);
    }

    /* GLO > SETTINGS: four taps half a second apart, 120 */
    btn(HB_BTN_GLO);
    set.clock = 0; set.tempo = 90;
    for (k = 0; k < 4u; k++) { key(WK[k], 1); run_ms(20, 0); key(WK[k], 0); run_ms(480, 0); }
    CHECK(set.tempo >= 118u && set.tempo <= 122u, "GLO, the white keys tapped every half second: 120 (%u)", set.tempo);
    shot("glo-tapped");

    /* SOLO: SEL + track 2's key held a second: only it; again: as it was */
    home();
    tracks[3].mute = 1;
    down(HB_BTN_SEL); key(BK[1], 1); run_ms(1200, 0); key(BK[1], 0); up(HB_BTN_SEL);
    for (k = 0, t = 0; k < 8u; k++) t += tracks[k].mute != (k != 1u);
    CHECK(!t, "SEL + track 2 held: SOLO, the rest muted (%u wrong)", t);
    shot("home-solo");
    down(HB_BTN_SEL); key(BK[1], 1); run_ms(1200, 0); key(BK[1], 0); up(HB_BTN_SEL);
    CHECK(tracks[3].mute && !tracks[0].mute && !tracks[1].mute && !tracks[2].mute, "again: every track as it was (track 4 still muted)");
    down(HB_BTN_SEL); tap(BK[2]); up(HB_BTN_SEL);
    CHECK(tracks[2].mute == 1, "SEL + a black key, a tap: mute, as before");
    down(HB_BTN_SEL); tap(BK[2]); up(HB_BTN_SEL);

    memcpy(tracks, was, sizeof was);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = mut[k];
    set = set0;
    seq_preview();
    home();
}


/* ---- a step heard is always let go: the NOTE knob turned quickly, a step held while its note turns, while the
 * track changes, the section changes or PLAY starts ---- */
static void stuck_test(void)
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    uint32_t k, sound;
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    set.ntracks = 8; set.spare[0] = 0;
    for (k = 0; k < 16u; k++) { tracks[1].note[k] = (uint8_t)(48u + k); tracks[1].vel[k] = 100u; }
    tracks[1].len = 16; tracks[1].dest = DEST_VOICE; tracks[1].mute = 0;
    seq_preview();
    choose(1); btn(HB_BTN_SEQ);
    enc(HB_ENC_SELECT, -5);                             /* the step's page */
#define LET_GO(what) do { run_ms(600, 0); sound = now_gate[1] || now_gate[0]; CHECK(!sound, "a step heard, let go: " what); hush(); } while (0)
    tap(WK[2]);
    for (k = 0; k < 5u; k++) enc(HB_ENC_KNOB1, 1);      /* NOTE, quickly */
    LET_GO("the NOTE knob turned quickly");
    for (k = 0; k < 5u; k++) enc(HB_ENC_KNOB1, -1);
    key(WK[3], 1); run_ms(30, 0);
    enc(HB_ENC_KNOB1, 3);                               /* held, its note turned */
    key(WK[3], 0); run_ms(20, 0);
    LET_GO("a step held while its NOTE turns");
    enc(HB_ENC_KNOB1, -3);
    key(WK[4], 1); run_ms(30, 0);
    enc(HB_ENC_ALGORITHM, -1);                          /* held: another track */
    key(WK[4], 0); run_ms(20, 0);
    LET_GO("a step held while the track changes");
    choose(1); btn(HB_BTN_SEQ);
    key(WK[5], 1); run_ms(30, 0);
    btn(HB_BTN_EDIT);                                   /* held: another section */
    key(WK[5], 0); run_ms(20, 0);
    LET_GO("a step held while the section changes");
    btn(HB_BTN_SEQ);
    key(WK[6], 1); run_ms(30, 0);
    btn(HB_BTN_PLAY);                                   /* held: PLAY */
    key(WK[6], 0); run_ms(20, 0);
    btn(HB_BTN_PLAY);
    LET_GO("a step held while PLAY starts");
    key(WK[7], 1); key(WK[7 + 1], 1); run_ms(30, 0);
    btn(HB_BTN_OCT_DOWN);                               /* held: removed */
    key(WK[7], 0); key(WK[8], 0); run_ms(20, 0);
    LET_GO("steps held and removed");
    tap(WK[2]);
    turn(HB_ENC_PRESETS, 3);
    LET_GO("PRESETS through the steps");
    home(); choose(1);
    key(WK[9], 1); run_ms(30, 0);
    set.spare[0] = 8;                                   /* held: track 8, the drum machine, chosen */
    enc(HB_ENC_ALGORITHM, 6);
    key(WK[9], 0); run_ms(20, 0);
    set.spare[0] = 0;
    LET_GO("a key held while the drum machine is chosen");
    clear_track(1); tracks[1].dest = DEST_VOICE;
    choose(1); btn(HB_BTN_ARP); home(); choose(1);
    btn(HB_BTN_PLAY);
    key(WK[9], 1); run_ms(100, 0);
    CHECK(arp_held(1) == 1u, "the ARP has the key held (%u)", arp_held(1));
    enc(HB_ENC_ALGORITHM, 1);                           /* held, its ARP playing: another track */
    key(WK[9], 0); run_ms(100, 0);
    btn(HB_BTN_PLAY);
    CHECK(arp_held(1) == 0u, "a step heard, let go: a key held on an ARP while the track changes (%u)", arp_held(1));
    hush();
#undef LET_GO
    memcpy(tracks, was, sizeof was);
    set = set0;
    seq_preview();
    home();
}

/* ---- the third lot: off the grid, endless, turns ---- */
static void every_step(uint32_t pi)                     /* track 8: a hit on every step, pitch module pi */
{
    t8(R_EUCLID, pi, 0);
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 16);
    tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
}
static void play_test(void)
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    slot_t *f;
    uint32_t n, i, k, st, bad, total;
    double six;
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    for (k = 0; k < NTRACK; k++) { tracks[k].mute = 1; trk_lock[k] = KY_FREE; }
    set.walk = 0; set.key_root = 0; set.mood = 2;       /* C minor */
    six = seq_sixteenth();

    /* BOUNCE: 8, 4, 2, 1, then within the last step a half and a quarter; softer each time */
    t8(R_BOUNCE, P_STEPS, 0); tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 0, 8); slot_set(f, KIND_RH, 1, 50); slot_set(f, KIND_RH, 2, 1); slot_set(f, KIND_RH, 3, 100);
    total = listen(7);
    for (st = 0, bad = 0; st < 16u; st++) bad += hs[st].n != (st == 0u || st == 8u || st == 12u || st == 14u ? 1u : st == 15u ? 3u : 0u);
    CHECK(!bad && total == 7u, "BOUNCE: hits on 1, 9, 13, 15, and three in 16 (%u; %u %u %u %u)", total, hs[0].n, hs[8].n, hs[12].n, hs[15].n);
    CHECK(hs[0].v[0] > hs[8].v[0] && hs[8].v[0] > hs[12].v[0] && hs[12].v[0] > hs[14].v[0], "BOUNCE: each softer (%u %u %u %u)", hs[0].v[0], hs[8].v[0], hs[12].v[0], hs[14].v[0]);
    if (hs[15].n == 3u) {
        double a = (double)(hs[15].at[1] - hs[15].at[0]) / six, b = (double)(hs[15].at[2] - hs[15].at[1]) / six;
        CHECK(a > 0.4 && a < 0.6 && b > 0.15 && b < 0.35, "BOUNCE: off the grid, half a step then a quarter (%.2f %.2f)", a, b);
    }

    /* TUPLET: 3 over 2 steps, 24 a bar, two in the first step of each pair (at 0 and 2/3) */
    t8(R_TUPLET, P_STEPS, 0); tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 0, 3); slot_set(f, KIND_RH, 1, 2);
    total = listen(7);
    CHECK(total == 24u && hs[0].n == 2u && hs[1].n == 1u, "TUPLET 3 over 2: 24 a bar (%u; %u %u)", total, hs[0].n, hs[1].n);
    if (hs[0].n == 2u && hs[1].n) {
        double a = (double)(hs[0].at[1] - hs[0].at[0]) / six, b = (double)(hs[1].at[0] - hs[0].at[1]) / six;
        CHECK(a > 0.55 && a < 0.8 && b > 0.55 && b < 0.8, "TUPLET: evenly, two thirds of a step apart (%.2f %.2f)", a, b);
    }

    /* SIEVE: by 3 or by 4: 1 4 5 7 9 10 13 16; AND: 1 and 13 */
    t8(R_SIEVE, P_STEPS, 0); tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 0, 3); slot_set(f, KIND_RH, 2, 4); slot_set(f, KIND_RH, 5, 0);
    total = listen(7);
    CHECK(total == 8u && hs[0].n && hs[3].n && hs[4].n && hs[15].n && !hs[1].n && hs[0].v[0] > hs[3].v[0],
          "SIEVE 3 OR 4: eight, both louder (%u)", total);
    slot_set(f, KIND_RH, 4, 1);
    total = listen(7);
    CHECK(total == 2u && hs[0].n && hs[12].n, "SIEVE 3 AND 4: 1 and 13 (%u)", total);

    /* FRACTAL: 101 in three cells, two deep, nine steps: 1 3 7 9 (SPARSE); ACCENTS: six, louder where both */
    t8(R_FRACTAL, P_STEPS, 0); tracks[7].dest = DEST_VOICE; tracks[7].mute = 0; tracks[7].len = 9;
    f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 0, 5); slot_set(f, KIND_RH, 1, 3); slot_set(f, KIND_RH, 2, 2); slot_set(f, KIND_RH, 3, 0);
    total = listen(7);
    CHECK(total == 4u && hs[0].n && hs[2].n && hs[6].n && hs[8].n, "FRACTAL SPARSE: Cantor's 1 3 7 9 of 9 (%u)", total);
    slot_set(f, KIND_RH, 3, 1);
    total = listen(7);
    CHECK(total == 6u && hs[0].v[0] > hs[3].v[0], "FRACTAL ACCENTS: six of nine, louder where both scales play (%u)", total);
    tracks[7].len = 16;

    /* SHEPARD: three octaves at once, a semitone up each note; twelve on, the same again */
    every_step(P_SHEPARD);
    f = &tracks[7].pi[0];
    total = listen(7);
    for (st = 0, bad = 0; st < 16u; st++) {
        uint32_t lo = 127, hi = 0, vmin = 127, vmax = 0;
        for (i = 0; i < hs[st].n; i++) {
            if (hs[st].p[i] < lo) lo = hs[st].p[i];
            if (hs[st].p[i] > hi) hi = hs[st].p[i];
            if (hs[st].v[i] < vmin) vmin = hs[st].v[i];
            if (hs[st].v[i] > vmax) vmax = hs[st].v[i];
        }
        if (hs[st].n != 3u || hi - lo != 24u || vmin == vmax) bad++;
        if (st && hs[st].n && hs[st - 1u].n && (hs[st].p[0] + 12u - hs[st - 1u].p[0]) % 12u != 1u) bad++;
    }
    CHECK(!bad, "SHEPARD: three octaves each note, not as loud, a semitone up each time (%u wrong)", bad);
    if (hs[0].n == 3u && hs[12].n == 3u) {
        uint32_t a0 = hs[0].p[0] + hs[0].p[1] + hs[0].p[2], a12 = hs[12].p[0] + hs[12].p[1] + hs[12].p[2];
        CHECK(a0 == a12, "SHEPARD: twelve semitones on, where it began: it never ends (%u %u)", a0, a12);
    }

    /* TENSION: home at the end of the phrase; QUESTION: the fifth, then home */
    every_step(P_TENSION);
    f = &tracks[7].pi[0];
    slot_set(f, KIND_PI, 0, 0); slot_set(f, KIND_PI, 2, 0);   /* (a phrase a bar) */
    total = listen(7);
    {
        uint32_t home = 48u, far = 0;
        for (st = 0; st < 12u; st++) if (hs[st].n) { uint32_t d = hs[st].p[0] > home ? hs[st].p[0] - home : home - hs[st].p[0]; if (d > far) far = d; }
        CHECK(hs[15].n && hs[15].p[0] == home && hs[12].p[0] == home && far >= 5u, "TENSION: away (%u semitones), and home by its end (%u)", far, hs[15].p[0]);
        slot_set(f, KIND_PI, 2, 1);
        listen(7); k = hs[15].p[0];
        listen_at(7, 1); n = hs[15].p[0];
        CHECK((k == 55u && n == home) || (n == 55u && k == home), "TENSION QUESTION: the fifth, then home (%u %u)", k, n);
    }

    /* GRAVITY: the floor, up 7 key notes at the top of the first arc, back down; the second arc lower */
    every_step(P_GRAVITY);
    f = &tracks[7].pi[0];
    slot_set(f, KIND_PI, 0, 48); slot_set(f, KIND_PI, 1, 7); slot_set(f, KIND_PI, 2, 50); slot_set(f, KIND_PI, 3, 8);
    listen(7);
    CHECK(hs[0].p[0] == 48u && hs[8].p[0] == 48u && hs[4].p[0] == degree_move(48, 7) && hs[10].p[0] > 48u && hs[10].p[0] < hs[4].p[0],
          "GRAVITY: thrown up from the floor, falling back, the next bounce lower (%u %u %u %u)", hs[0].p[0], hs[4].p[0], hs[8].p[0], hs[10].p[0]);

    /* TWELVE: its track's KEY goes free; all twelve, then (IN TURN) backwards */
    t8(R_EUCLID, 0, 0); slot_set(&tracks[7].rh[0], KIND_RH, 0, 12); slot_set(&tracks[7].rh[0], KIND_RH, 1, 12);
    tracks[7].len = 12; tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    trk_lock[7] = KY_KEY;
    slot_add(7, KIND_PI);
    CHECK(slot_type(7, KIND_PI, 0, P_TWELVE) == 1 && trk_lock[7] == KY_FREE, "TWELVE: its track's KEY, free");
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 1);          /* THERE AND BACK */
    if (running) btn(HB_BTN_PLAY);                      /* (from PLAY: its first note, the row's first) */
    listen(7);
    for (st = 0, k = 0; st < 12u; st++) if (hs[st].n) k |= 1u << hs[st].p[0] % 12u;
    {
        uint8_t row[12];
        for (st = 0; st < 12u; st++) row[st] = hs[st].p[0];
        listen_at(7, 1);
        for (st = 0, bad = 0; st < 12u; st++) bad += hs[st].p[0] % 12u != row[11u - st] % 12u;
        CHECK(k == 0xFFFu, "TWELVE: all twelve notes, once each (%03x)", k);
        CHECK(!bad, "TWELVE THERE AND BACK: the next time round, backwards (%u wrong)", bad);
    }
    tracks[7].len = 16;

    /* REPEAT: a 1/8 at beat 3, for 2 beats: step 9's note again on 11, 13, 15; PITCH +1 each time */
    f = fx8(F_REPEAT); tracks[7].mute = 0;
    slot_set(f, KIND_FX, 0, 2); slot_set(f, KIND_FX, 1, 2); slot_set(f, KIND_FX, 2, 2);
    listen(7);
    CHECK(hs[6].p[0] == 66u && hs[8].p[0] == 68u && hs[10].p[0] == 68u && hs[12].p[0] == 68u && hs[14].p[0] == 68u,
          "REPEAT: beat 3's 1/8, again and again (%u %u %u %u)", hs[8].p[0], hs[10].p[0], hs[12].p[0], hs[14].p[0]);
    slot_set(f, KIND_FX, 4, 1);
    listen(7);
    CHECK(hs[10].p[0] == 69u && hs[12].p[0] == 70u && hs[14].p[0] == 71u, "REPEAT PITCH +1: up each time (%u %u %u)", hs[10].p[0], hs[12].p[0], hs[14].p[0]);
    slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 3, 1);
    listen(7);
    CHECK(hs[10].n == 1u && hs[12].n == 1u && hs[13].n >= 2u && hs[15].n > hs[13].n, "REPEAT SHRINK: faster and faster (%u %u %u %u)", hs[10].n, hs[12].n, hs[13].n, hs[15].n);

    /* HOCKET: track 1's line, beat by beat: track 1 the odd beats, track 2 the even, the same notes */
    for (k = 0; k < 2u; k++) {
        clear_track(k);
        slot_add(k, KIND_RH); slot_type(k, KIND_RH, 0, R_EUCLID); slot_set(&tracks[k].rh[0], KIND_RH, 0, 16);
        if (!k) { slot_add(k, KIND_PI); slot_type(k, KIND_PI, 0, P_STEPS); }
        slot_add(k, KIND_FX); slot_type(k, KIND_FX, 0, F_HOCKET);
        f = &tracks[k].fx[0];
        slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, (int32_t)k + 1); slot_set(f, KIND_FX, 2, 2); slot_set(f, KIND_FX, 3, 2);
        tracks[k].dest = DEST_VOICE; tracks[k].mute = 0;
    }
    for (st = 0; st < 16u; st++) tracks[0].note[st] = (uint8_t)(60u + st);
    listen(0);
    for (st = 0, bad = 0; st < 16u; st++) bad += hs[st].n != (st / 4u % 2u == 0u ? 1u : 0u) || (hs[st].n && hs[st].p[0] != 60u + st);
    CHECK(!bad, "HOCKET: track 1 its own line on the odd beats (%u wrong)", bad);
    listen(1);
    for (st = 0, bad = 0; st < 16u; st++) bad += hs[st].n != (st / 4u % 2u ? 1u : 0u) || (hs[st].n && hs[st].p[0] != 60u + st);
    CHECK(!bad, "HOCKET: track 2 the same line, the even beats (%u wrong)", bad);
    tracks[0].mute = tracks[1].mute = 1;

    /* ACCENTS: one in three, the rest at half */
    f = fx8(F_ACCENTS); tracks[7].mute = 0;
    listen(7);
    for (st = 0, k = 0, n = 0; st < 16u; st++) if (hs[st].n) { if (hs[st].v[0] >= 90u) k++; else n++; }
    CHECK(k >= 2u && n >= 4u, "ACCENTS 1 IN 3: some as loud, the rest softer (%u, %u)", k, n);

    /* SPEED: HALF: the first half of the steps, twice as long; DOUBLE: twice round; TRIPLETS: one and a half */
    f = fx8(F_SPEED); tracks[7].mute = 0;
    total = listen(7);
    CHECK(total == 4u, "SPEED HALF: four of the eight a bar (%u)", total);
    slot_set(f, KIND_FX, 0, 1);
    total = listen(7);
    CHECK(total == 16u, "SPEED DOUBLE: the eight twice a bar (%u)", total);
    slot_set(f, KIND_FX, 0, 3);
    total = listen(7);
    CHECK(total == 12u, "SPEED TRIPLETS: twelve a bar (%u)", total);
    f->when = W_EVERY; f->every = 2;
    k = listen(7); n = listen_at(7, 1);
    CHECK((k == 8u && n == 12u) || (k == 12u && n == 8u), "SPEED, WHEN EVERY 2: every other bar (%u %u)", k, n);

    btn(HB_BTN_PLAY);
    memcpy(tracks, was, sizeof was);
    set = set0;
    for (k = 0; k < NTRACK; k++) trk_lock[k] = KY_FREE;
    seq_preview();
}

/* ---- the fourth lot: a modulator's crossings and notes, the golden ratio, claves, overtones, a pedal, CCs out ---- */
static uint32_t hits_mask(void) { uint32_t st, m = 0; for (st = 0; st < 16u; st++) if (hs[st].n) m |= 1u << st; return m; }
static uint32_t cc_count(uint32_t from, uint32_t st, uint32_t cc, uint32_t *vals)   /* CCs sent since from; vals: bit v/8 */
{
    uint32_t i, n = 0;
    *vals = 0;
    for (i = from; i < mrec_n; i++) if (mrec[i].st == st && mrec[i].d1 == cc) { n++; *vals |= 1u << (mrec[i].d2 / 8u); }
    return n;
}
static void four_test(void)
{
    static track_t was[NTRACK];
    static modl_t mwas[NMOD];
    struct oss_set set0 = set;
    slot_t *f;
    uint32_t i, k, n, st, bad, total, m0, vals, pos[128], np;
    double six;
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was); memcpy(mwas, mods, sizeof mwas);
    for (k = 0; k < NTRACK; k++) { tracks[k].mute = 1; trk_lock[k] = KY_FREE; }
    set.walk = 0; set.key_root = 0; set.mood = 2;       /* C minor */
    six = seq_sixteenth();
    mod_type(0, M_STEP); mod_set(0, 0, 0); mod_set(0, 1, 16); mod_set(0, 2, 0);   /* modulator 1: low four 16ths, high four */
    for (i = 0; i < 16u; i++) mods[0].val[i] = (int8_t)(i / 4u % 2u ? 100 : -100);

    /* THRESHOLD: rising twice a bar, falling twice, both four times; above, half the steps */
    t8(R_THRESHOLD, P_STEPS, 0); tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    f = &tracks[7].rh[0];
    listen(7); total = listen(7);
    k = hits_mask();
    CHECK(total == 2u && (k & 0x0030u) && (k & 0x3000u), "THRESHOLD RISING: just after it goes up, twice a bar (%u, %04x)", total, k);
    slot_set(f, KIND_RH, 2, 1); listen(7); total = listen(7); k = hits_mask();
    CHECK(total == 2u && (k & 0x0300u) && (k & 0x0003u), "THRESHOLD FALLING: just after it goes down (%u, %04x)", total, k);
    slot_set(f, KIND_RH, 2, 2); total = listen(7);
    CHECK(total == 4u, "THRESHOLD BOTH: four a bar (%u)", total);
    slot_set(f, KIND_RH, 2, 3); slot_set(f, KIND_RH, 1, 100); total = listen(7);
    CHECK(total == 0u, "THRESHOLD: LEVEL 100%%, never above (%u)", total);
    slot_set(f, KIND_RH, 1, 50); total = listen(7);
    CHECK(total == 8u, "THRESHOLD ABOVE: every step while above it, half the bar (%u)", total);
    btn(HB_BTN_PLAY); seq_preview();
    for (st = 0, n = 0; st < 16u; st++) n += disp[7][st].kind == K_WRITTEN || disp[7][st].kind == K_CHANGED || disp[7][st].kind == K_ADDED;
    CHECK(n == 8u, "THRESHOLD stopped: its last pass on the screen (%u)", n);

    /* MODULATOR: ALL 12 from C4 to B4: the bottom while low, the top while high; THE KEY (C minor): its top, B flat */
    every_step(P_MODULATOR);
    f = &tracks[7].pi[0];
    slot_set(f, KIND_PI, 1, 60); slot_set(f, KIND_PI, 2, 71); slot_set(f, KIND_PI, 3, 2);
    listen(7); listen(7);
    for (st = 0, k = 0, n = 0, bad = 0; st < 16u; st++) if (hs[st].n) { if (hs[st].p[0] == 60u) k++; else if (hs[st].p[0] == 71u) n++; else bad++; }
    CHECK(k >= 6u && n >= 6u && !bad, "MODULATOR ALL 12: C4 while low, B4 while high (%u %u, %u others)", k, n, bad);
    slot_set(f, KIND_PI, 3, 0);
    listen(7);
    for (st = 0, k = 0, bad = 0; st < 16u; st++) if (hs[st].n) { k |= hs[st].p[0] == 70u; bad += hs[st].p[0] != 60u && hs[st].p[0] != 70u; }
    CHECK(k && !bad, "MODULATOR THE KEY: C minor's top note under B4, B flat (%u others)", bad);
    btn(HB_BTN_PLAY);

    /* QUASI: hits two or three steps apart, never another gap; about 38%; not the same two bars running. EACH PASS: the same */
    t8(R_QUASI, P_STEPS, 0); tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    f = &tracks[7].rh[0];
    for (k = 0, np = 0, total = 0; k < 4u; k++) {
        uint32_t m;
        total += listen_at(7, k > 0u);
        m = hits_mask();
        for (st = 0; st < 16u; st++) if (m >> st & 1u && np < 128u) pos[np++] = 16u * k + st;
        if (k == 0u) vals = m; else if (m != vals) vals = 0xFFFFFFFFu;
    }
    for (i = 1, bad = 0; i < np; i++) bad += pos[i] - pos[i - 1u] != 2u && pos[i] - pos[i - 1u] != 3u;
    CHECK(!bad && total >= 23u && total <= 26u && vals == 0xFFFFFFFFu, "QUASI 38%%: %u in four bars, always 2 or 3 apart (%u not), the bars not all alike", total, bad);
    for (st = 0, k = 0, n = 0; st < 16u; st++) if (hs[st].n) { k |= hs[st].v[0] >= 110u; n |= hs[st].v[0] < 90u; }
    CHECK(k && n, "QUASI ACCENTS: some loud, some softer");
    slot_set(f, KIND_RH, 3, 0);
    listen(7); k = hits_mask(); listen_at(7, 1);
    CHECK(k == hits_mask(), "QUASI EACH PASS: the same bar again (%04x %04x)", k, hits_mask());
    btn(HB_BTN_PLAY);

    /* CLAVE: SON 3-2 on 1 4 7 11 13; ROTATE 8: SON 2-3; BEMBE: seven of twelve, as triplets */
    t8(R_CLAVE, P_STEPS, 0); tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    f = &tracks[7].rh[0];
    listen(7);
    CHECK(hits_mask() == 0x1449u, "CLAVE SON 3-2 (%04x)", hits_mask());
    slot_set(f, KIND_RH, 1, 8); listen(7); k = hits_mask();
    slot_set(f, KIND_RH, 0, 1); slot_set(f, KIND_RH, 1, 0); listen(7);
    CHECK(k == 0x4914u && hits_mask() == 0x4914u, "CLAVE ROTATE 8 is SON 2-3 (%04x %04x)", k, hits_mask());
    slot_set(f, KIND_RH, 0, 10); total = listen(7);
    CHECK(total == 7u && hits_mask() == ((1u << 0) | (1u << 2) | (1u << 5) | (1u << 6) | (1u << 9) | (1u << 12) | (1u << 14)),
          "CLAVE BEMBE: seven, on the bar's triplets (%u, %04x)", total, hits_mask());
    if (hs[0].n && hs[2].n) {
        double a = (double)(hs[2].at[0] - hs[0].at[0]) / six;
        CHECK(a > 2.55 && a < 2.8, "CLAVE BEMBE: its second two triplet eighths on, off the grid (%.2f steps)", a);
    }
    btn(HB_BTN_PLAY);

    /* OVERTONE: its track's KEY goes free; C1's partials 2-8 in turn (C2 G2 C3 E3 G3 B flat 3 C4); WALK: a neighbour each time */
    every_step(0);
    trk_lock[7] = KY_KEY;
    slot_add(7, KIND_PI);
    CHECK(slot_type(7, KIND_PI, 0, P_OVERTONE) == 1 && trk_lock[7] == KY_FREE, "OVERTONE: its track's KEY, free");
    f = &tracks[7].pi[0];
    slot_set(f, KIND_PI, 0, 0); slot_set(f, KIND_PI, 1, 2); slot_set(f, KIND_PI, 2, 8); slot_set(f, KIND_PI, 3, 2); slot_set(f, KIND_PI, 4, 1);
    listen(7);
    {
        static const uint8_t SER[7] = {36, 43, 48, 52, 55, 58, 60};
        int32_t prev = -1;
        for (i = 0, bad = 0; i < hseq_n; i++) {
            int32_t j;
            for (j = 0; j < 7 && SER[j] != hseq[i]; j++) {}
            if (j == 7) { bad++; continue; }
            if (prev >= 0 && j != (prev + 1) % 7) bad++;
            prev = j;
        }
        CHECK(hseq_n >= 16u && !bad, "OVERTONE UP: C1's partials 2 to 8, in turn (%u wrong of %u)", bad, hseq_n);
        slot_set(f, KIND_PI, 0, 4);
        listen(7);
        for (i = 0, bad = 0, prev = -1, k = 0; i < hseq_n; i++) {
            int32_t j;
            for (j = 0; j < 7 && SER[j] != hseq[i]; j++) {}
            if (j == 7) { bad++; continue; }
            if (prev >= 0 && j != prev + 1 && j != prev - 1) bad++;
            if (j != 0) k |= 1u << j;
            prev = j;
        }
        CHECK(!bad && k != 0u, "OVERTONE WALK: a neighbouring partial each time (%u wrong)", bad);
    }
    btn(HB_BTN_PLAY);

    /* PEDAL: every second note C2 (the key's root); BETWEEN: added half a step on; UNDER: with it; LOWEST; ITS NOTE */
    f = fx8(F_PEDAL); tracks[7].mute = 0;
    listen(7);
    CHECK(hs[0].p[0] == 60u && hs[2].p[0] == 36u && hs[4].p[0] == 64u && hs[6].p[0] == 36u && hs[14].p[0] == 36u && hs[2].n == 1u,
          "PEDAL REPLACE: every second note the key's root, C2 (%u %u %u %u)", hs[0].p[0], hs[2].p[0], hs[4].p[0], hs[6].p[0]);
    slot_set(f, KIND_FX, 1, 1); total = listen(7);
    CHECK(total == 12u && hs[2].n == 2u && hs[2].p[0] == 62u && hs[2].p[1] == 36u, "PEDAL BETWEEN: twelve, each pedal after its note (%u)", total);
    if (hs[2].n == 2u) { double a = (double)(hs[2].at[1] - hs[2].at[0]) / six; CHECK(a > 0.4 && a < 0.6, "PEDAL BETWEEN: half a step on (%.2f)", a); }
    slot_set(f, KIND_FX, 1, 2); total = listen(7);
    CHECK(total == 12u && hs[6].n == 2u && hs[6].at[0] == hs[6].at[1], "PEDAL UNDER: twelve, the pedal with its note (%u)", total);
    slot_set(f, KIND_FX, 1, 0); slot_set(f, KIND_FX, 2, 2); listen(7); listen(7);
    CHECK(hs[2].p[0] == 60u && hs[10].p[0] == 60u, "PEDAL LOWEST: the lowest it hears, C4 (%u)", hs[2].p[0]);
    slot_set(f, KIND_FX, 2, 3); slot_set(f, KIND_FX, 4, 40); listen(7);
    CHECK(hs[2].p[0] == 40u && hs[4].p[0] == 64u, "PEDAL ITS NOTE: E2 (%u)", hs[2].p[0]);
    btn(HB_BTN_PLAY);

    /* TINTIN: C D E ... over C's triad (the key's third and fifth): never its own note, the nearest above or below, turns */
    f = fx8(F_TINTIN); tracks[7].mute = 0;
    {
        uint32_t third = 60u + (key_mask() >> 4 & 1u ? 4u : 3u);
        total = listen(7);
        CHECK(total == 16u && hs[0].n == 2u && hs[0].p[0] == 60u && hs[0].p[1] == third && hs[2].p[1] == third, "TINTIN 1ST ABOVE: C with E(b), D with it too (%u: %u %u, %u)", total, hs[0].p[0], hs[0].p[1], hs[2].p[1]);
        slot_set(f, KIND_FX, 0, 1); listen(7);
        CHECK(hs[0].p[1] == 67u, "2ND ABOVE: C with G (%u)", hs[0].p[1]);
        slot_set(f, KIND_FX, 0, 2); listen(7);
        CHECK(hs[0].p[1] == 55u && hs[2].p[1] == 60u, "1ST BELOW: C with the G under it, D with C (%u %u)", hs[0].p[1], hs[2].p[1]);
        slot_set(f, KIND_FX, 0, 4); listen(7);
        CHECK(hs[0].n == 2u && hs[2].n == 2u && (hs[0].p[1] > hs[0].p[0]) != (hs[2].p[1] > hs[2].p[0]), "TURNS: above, then below (%u %u)", hs[0].p[1], hs[2].p[1]);
        slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 4, 1); slot_set(f, KIND_FX, 5, 2); listen(7);
        CHECK(hs[0].n == 2u && hs[0].p[1] == third + 12u && hs[2].n == 1u, "OCTAVE 1, ON THE BEATS (%u, %u)", hs[0].p[1], hs[2].n);
    }
    btn(HB_BTN_PLAY);

    /* WORN: a pass on a new tape as written; later quieter, holes, a step's own CUTOFF down; NEW TAPE: as it was; KEEP */
    f = fx8(F_WORN); tracks[7].mute = 0;
    {
        uint32_t st, holes = 0, up = 0, p, prev;
        slot_set(f, KIND_FX, 4, 100);
        for (st = 0; st < 16u; st++) for (p = 0, prev = 0; p < 16u; p++) { uint32_t w = worn_at(0, f, 7, st, p); up += w < prev; prev = w; }
        for (st = 0; st < 16u; st++) { up += worn_at(0, f, 7, st, 0) != 0u || worn_at(0, f, 7, st, 16) != 0u; holes += worn_at(0, f, 7, st, 15) == 255u; }
        CHECK(!up && holes > 4u, "WORN: more each pass, a new tape after 16; at the end holes (%u)", holes);
        slot_set(f, KIND_FX, 6, 2);
        for (st = 0, holes = 0; st < 16u; st += 4u) holes += worn_at(0, f, 7, st, 15) == 255u;
        CHECK(!holes, "KEEP THE BEATS: no hole there");
        slot_set(f, KIND_FX, 1, 0); CHECK(worn_at(0, f, 7, 0, 5000) == 100u, "NEW TAPE NEVER: worn out, and stays so");
        slot_set(f, KIND_FX, 1, 0); slot_set(f, KIND_FX, 0, 100); slot_set(f, KIND_FX, 3, 100); slot_set(f, KIND_FX, 4, 100); slot_set(f, KIND_FX, 6, 1);
        listen(7);
        { uint32_t v0 = hs[0].v[0], n0 = 0, n1 = 0; for (p = 0; p < 7u; p++) { for (st = 0, n1 = 0; st < 16u; st++) n1 += hs[st].n; if (!p) n0 = n1; if (p < 6u) listen(7); }
          CHECK(n1 < n0 && hs[0].n && hs[0].v[0] < v0, "played: %u notes, then %u; the one quieter (%u, %u)", n0, n1, v0, hs[0].v[0]); }
    }
    btn(HB_BTN_PLAY);

    /* CC OUT: CC 74 on track 8's channel with each note, its velocity; VALUES: its own; CHANNEL 3; OUTPUT VOICE or not */
    f = fx8(F_CCOUT); tracks[7].mute = 0;
    m0 = mrec_n; listen(7);
    n = cc_count(m0, 0xB0u | midi_ch(7), 74u, &vals);
    CHECK(n >= 8u && vals == 1u << (100u / 8u), "CC OUT VELOCITY: CC 74 with each note, at 100 (%u, %x)", n, vals);
    slot_set(f, KIND_FX, 1, 2);
    for (k = 0; k < 16u; k++) slot_set(f, KIND_FX, 3u + k, (int32_t)(k * 8u));
    CHECK(slot_get(f, KIND_FX, 18) == 120 && slot_get(f, KIND_FX, 12) == 72 && slot_get(f, KIND_FX, 3) == 0, "CC OUT: its 16 values kept (%d %d)",
          slot_get(f, KIND_FX, 18), slot_get(f, KIND_FX, 12));
    m0 = mrec_n; listen(7);
    n = cc_count(m0, 0xB0u | midi_ch(7), 74u, &vals);
    CHECK(n >= 8u && vals == 0x5555u, "CC OUT VALUES: step by step, its own (%u, %x)", n, vals);
    slot_set(f, KIND_FX, 2, 3); m0 = mrec_n; listen(7);
    n = cc_count(m0, 0xB2u, 74u, &vals);
    CHECK(n >= 8u, "CC OUT CHANNEL 3 (%u)", n);
    btn(HB_BTN_PLAY);
    CHECK(mod_at(KIND_FX, mod_pos(KIND_FX, F_CCOUT)) == F_CCOUT && !strcmp(mod_group(KIND_FX, mod_pos(KIND_FX, F_CCOUT), &i, &k), "MIDI"),
          "CC OUT: in the picker, under MIDI");

    memcpy(tracks, was, sizeof was); memcpy(mods, mwas, sizeof mwas);
    set = set0;
    for (k = 0; k < NTRACK; k++) trk_lock[k] = KY_FREE;
    seq_preview();
}

/* ---- BREAKS: AMEN's kick, its two bars; the snare's ghosts; ALL's kit notes; one bar; CHOPPED; SEL + EDIT as steps ---- */
static void breaks_test(void)
{
    static track_t was[NTRACK];
    slot_t *f;
    uint32_t k, a, b, st, bad;
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    for (k = 0; k < NTRACK; k++) { tracks[k].mute = 1; trk_lock[k] = KY_FREE; }
    t8(R_BREAKS, P_STEPS, 0); tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    f = &tracks[7].rh[0];
    CHECK(!strcmp(BREAK_NAME[0], "AMEN") && slot_get(f, KIND_RH, 1) == 0, "BREAKS: AMEN first, PART AUTO (a track's: KICK)");
    listen(7); a = hits_mask(); listen_at(7, 1); b = hits_mask();
    CHECK((a == 0x0C05u && b == 0x0405u) || (a == 0x0405u && b == 0x0C05u), "BREAKS AMEN, KICK: 1 3 11 12, then 1 3 11 (%04x %04x)", a, b);
    slot_set(f, KIND_RH, 1, 2); listen(7);
    CHECK(hs[4].n && hs[7].n && hs[4].v[0] > hs[7].v[0] * 2u, "BREAKS SNARE: its ghosts softer (%u %u)", hs[4].v[0], hs[7].v[0]);
    slot_set(f, KIND_RH, 1, 6); listen(7);
    CHECK(hs[0].n && hs[4].n && hs[6].n && hs[0].p[0] == 48u && hs[4].p[0] == 50u && hs[6].p[0] == 54u,
          "BREAKS ALL: every hit, each part its kit note (%u %u %u)", hs[0].p[0], hs[4].p[0], hs[6].p[0]);
    slot_set(f, KIND_RH, 1, 1); slot_set(f, KIND_RH, 2, 1);
    listen(7); a = hits_mask(); listen_at(7, 1); b = hits_mask();
    CHECK(a == 0x0C05u && b == 0x0C05u, "BREAKS FIRST BAR: the first, every bar (%04x %04x)", a, b);
    slot_set(f, KIND_RH, 0, 10); slot_set(f, KIND_RH, 2, 3);   /* FOUR FLOOR, CHOPPED: the beats moved, still four */
    for (k = 0, bad = 0; k < 3u; k++) { listen_at(7, k > 0u); bad += hits_mask() != 0x1111u; }
    CHECK(!bad, "BREAKS CHOPPED: FOUR FLOOR's beats shuffled are still four on the floor (%u)", bad);
    slot_set(f, KIND_RH, 0, 0);                         /* AMEN CHOPPED: the bar's first beat its own */
    for (k = 0, bad = 0; k < 4u; k++) { listen_at(7, k > 0u); bad += !hs[0].n || !hs[2].n; }
    CHECK(!bad, "BREAKS CHOPPED: each bar's first beat as it is (%u)", bad);
    btn(HB_BTN_PLAY);

    /* SEL + EDIT: AMEN's kick as track 8's own 32 steps, its first note; then STEPS plays them */
    slot_set(f, KIND_RH, 2, 0);
    choose(7); btn(HB_BTN_EDIT); btn(HB_BTN_EDIT);
    CHECK(ui_where() >> 8 == 2u, "EDIT (%04X)", ui_where());
    tap(BK[0]);
    down(HB_BTN_SEL); btn(HB_BTN_EDIT); up(HB_BTN_SEL);
    for (st = 0, bad = 0; st < 32u; st++) bad += (tracks[7].note[st] <= 127u) != (st == 0u || st == 2u || st == 10u || st == 11u || st == 16u || st == 18u || st == 26u);
    CHECK(tracks[7].rh[0].type == R_STEPS && tracks[7].len == 32u && !bad && tracks[7].note[0] == 60u && tracks[7].vel[0] == 127u,
          "SEL + EDIT: written as 32 steps, accents at 127, then STEPS (%u wrong, %u)", bad, tracks[7].len);
    listen(7); a = hits_mask();
    CHECK(a == 0x0C05u || a == 0x0405u, "and heard as before (%04x)", a);
    btn(HB_BTN_PLAY);
    down(HB_BTN_SEL); btn(HB_BTN_OCT_UP); up(HB_BTN_SEL);
    CHECK(tracks[7].rh[0].type == R_BREAKS && tracks[7].len == 16u, "SEL + OCT+: BREAKS again, as it was (%u)", tracks[7].rh[0].type);
    home();

    memcpy(tracks, was, sizeof was);
    for (k = 0; k < NTRACK; k++) trk_lock[k] = KY_FREE;
    seq_preview();
}

/* ---- the fifth lot, rhythm: SNAKE, BLOCKS, RALLY, MORSE, PLANETS ---- */
static uint32_t snake_len_now(const slot_t *f) { uint32_t q, n = 0; for (q = 0; q < 64u; q++) n += snake_at(f, q) == 1u || snake_at(f, q) == 2u; return n; }
static void fun_t8(uint32_t rh)                         /* track 8: rh alone, C4 on every step, heard */
{
    uint32_t k;
    t8(rh, P_STEPS, 0);
    for (k = 0; k < MAXSTEP; k++) tracks[7].note[k] = 60;
    tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
}
static uint32_t fun_off_grid(double six)               /* the pass's hits off the 16ths (from its first 16th on the grid) */
{
    uint32_t st, k, off = 0;
    double base = -1.0;
    for (st = 0; st < 16u && base < 0.0; st++) if (hs[st].n) base = (double)hs[st].at[0] - (double)st * six;   /* (the grid, from the first) */
    for (st = 0; st < 16u; st++) for (k = 0; k < hs[st].n; k++) {
        double r = fmod((double)hs[st].at[k] - base + 64.0 * six, six);
        off += r > six * 0.1 && r < six * 0.9;
    }
    return off;
}
static void fun_rhythm_test(void)
{
    static const uint8_t SEGS[14] = {1, 1, 2, 3, 3, 3, 2, 1, 1, 1, 2, 3, 3, 3};   /* a body filling 4 x 4 but cell 0 */
    slot_t *f;
    uint32_t i, k, n, st, m, total, mx, first, quiet, off;
    double six = seq_sixteenth();
    uint32_t ntr0 = set.ntracks, swing0 = set.swing;
    uint8_t mute0[NTRACK];
    hush();
    if (running) btn(HB_BTN_PLAY);
    set.ntracks = NTRACK; set.swing = 0;
    for (k = 0; k < NTRACK; k++) { mute0[k] = tracks[k].mute; tracks[k].mute = 1; }

    /* SNAKE: its body plays, the head accented, the food a ghost; it eats and grows */
    fun_t8(R_SNAKE);
    f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 1, 100);
    for (i = 0, k = 0, n = 0, mx = 0, first = 99; i < 4u; i++) {
        total = listen_at(7, i > 0u);
        if (total > mx) mx = total;
        if (total < first) first = total;
        for (st = 0; st < 16u; st++) if (hs[st].n) { k |= hs[st].v[0] >= 120u; n |= hs[st].v[0] < 40u; }
    }
    CHECK(first >= 2u && k && n, "SNAKE: its body (an accented head) and the food, a ghost (%u-%u hits a bar, head %u, food %u)", first, mx, k, n);
    for (i = 0, mx = 0; i < 10u; i++) { listen(7); if (f->notes[1] > mx) mx = f->notes[1]; }
    CHECK(mx > 3u && snake_len_now(f) == f->notes[1], "SNAKE: it eats and grows (%u long; %u cells on the board)", mx, snake_len_now(f));
    btn(HB_BTN_PLAY);
    f->notes[0] = 1; f->notes[1] = 15; f->notes[2] = 3; f->notes[3] = 0; f->notes[4] = 0; f->notes[5] = 16; f->notes[6] = 0xA5;
    for (i = 0; i < 16u; i++) f->bits[i] = 0;
    for (i = 0; i < 14u; i++) f->bits[i >> 2] |= (uint8_t)(SEGS[i] << ((i & 3u) * 2u));
    CHECK(snake_len_now(f) == 15u && snake_at(f, 12) == 1u && snake_at(f, 0) == 3u, "SNAKE: a body set by hand (%u)", snake_len_now(f));
    btn(HB_BTN_PLAY);
    while (pos[7] < 6u) run_ms(2, 0);
    k = f->notes[1]; n = f->notes[4];
    while (pos[7] < 10u) run_ms(2, 0);
    CHECK(k == 16u && n == 1u && f->notes[1] == 3u, "SNAKE: the whole board eaten (%u long, lying %u), then 3 long again (%u)", k, n, f->notes[1]);
    btn(HB_BTN_PLAY);

    /* BLOCKS: the bottom row plays; a line cleared, a bar of 16ths */
    fun_t8(R_BLOCKS);
    f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 0, 3); slot_set(f, KIND_RH, 1, 100); slot_set(f, KIND_RH, 2, 1);   /* 8 rows a bar, skilled, EASY */
    for (i = 0, mx = 0, first = 99; i < 40u && mx < 16u; i++) { n = listen_at(7, i > 0u); if (n > mx) mx = n; if (n >= 16u && first == 99) first = i; }
    CHECK(mx >= 16u, "BLOCKS: a line cleared, a bar of 16ths (the most in a bar %u, at bar %u)", mx, first);
    for (st = 0, k = 0; st < 16u; st++) k += hs[st].n > 0u;
    for (i = 0, n = 0; i < 16u; i++) n += blocks_row(f, 0) >> i & 1u;
    btn(HB_BTN_PLAY);
    CHECK(blocks_row(f, 7) == 0u || n < 16u, "BLOCKS: the well never full (%u at the bottom)", n);

    /* RALLY: returns off the grid, quicker each; FASTER 30%: soon missed, a bar's rest */
    fun_t8(R_RALLY);
    f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 1, 30); slot_set(f, KIND_RH, 2, 100);
    for (i = 0, total = 0, quiet = 0, off = 0; i < 6u; i++) {
        n = listen_at(7, i > 0u); total += n; quiet += n == 0u;
        off += fun_off_grid(six);
    }
    CHECK(total >= 8u && quiet >= 1u && off >= 3u, "RALLY: %u returns in 6 bars, %u bars of rest after a miss, %u off the grid", total, quiet, off);
    slot_set(f, KIND_RH, 3, 2);                         /* SNAP 16THS: all on the grid */
    for (i = 0, off = 0, total = 0; i < 4u; i++) { total += listen_at(7, i > 0u); off += fun_off_grid(six); }
    CHECK(total >= 4u && !off, "RALLY SNAP 16THS: on the grid (%u of %u off)", off, total);
    btn(HB_BTN_PLAY);

    /* MORSE: SOS, a 16th a unit: S O S over three bars (9 marks); ACCENT; YOURS */
    fun_t8(R_MORSE);
    f = &tracks[7].rh[0];
    k = 0;
    for (i = 0; i < 6u; i++) {                          /* (find SOS's first bar: the one with 0, 2, 4, 8, 12) */
        listen_at(7, i > 0u);
        m = hits_mask();
        if (m == 0x1115u) { listen_at(7, 1); k = hits_mask(); listen_at(7, 1); n = hits_mask(); break; }
    }
    CHECK(m == 0x1115u && k == 0x0541u && n == 0u, "MORSE SOS: ... --- ... over three bars (%04x %04x %04x)", m, k, n);
    slot_set(f, KIND_RH, 2, 1);
    for (i = 0, k = 0, n = 0; i < 3u; i++) { listen_at(7, i > 0u); for (st = 0; st < 16u; st++) if (hs[st].n) { k += hs[st].v[0] == 127u; n++; } }
    CHECK(k == 3u && n == 9u, "MORSE DASH ACCENT: O's three loud (%u of %u)", k, n);
    slot_set(f, KIND_RH, 0, NMORSE - 1u); slot_set(f, KIND_RH, 4, 5); slot_set(f, KIND_RH, 5, 0);   /* YOURS: E */
    listen(7);
    CHECK(hits_mask() == 0x0001u, "MORSE YOURS: E, a dot a bar (%04x)", hits_mask());
    slot_set(f, KIND_RH, 0, 0); slot_set(f, KIND_RH, 1, 0); slot_set(f, KIND_RH, 2, 0);   /* SOS in 32nds: a bar and a bit */
    for (i = 0, total = 0; i < 2u; i++) total += listen_at(7, i > 0u);
    CHECK(total == 9u, "MORSE 1/32: SOS's 9 marks in two bars (%u)", total);
    btn(HB_BTN_PLAY);

    /* PLANETS: CUSTOM 4 and 3: their multiples; the sides with ECCENTRIC: bunched at the top */
    fun_t8(R_PLANETS);
    f = &tracks[7].rh[0];
    slot_set(f, KIND_RH, 0, 6); slot_set(f, KIND_RH, 1, 2); slot_set(f, KIND_RH, 5, 4); slot_set(f, KIND_RH, 6, 3);
    btn(HB_BTN_PLAY);
    while (seq_pass(7) == 0u) run_ms(5, 0);
    k = 0; m = 0;
    for (i = 0; i < 4u; i++) { uint32_t mm; listen_at(7, i > 0u); mm = hits_mask(); if (mm == 0x9359u) k = 1; if (mm == 0x5935u) m = 1; }
    CHECK(k && m, "PLANETS CUSTOM 4 and 3: their beats, bar by bar (%u %u)", k, m);
    slot_set(f, KIND_RH, 1, 1); slot_set(f, KIND_RH, 5, 16); slot_set(f, KIND_RH, 4, 1);   /* one body, 16 steps, the sides */
    listen(7); k = hits_mask();
    slot_set(f, KIND_RH, 3, 90); listen(7); m = hits_mask();
    CHECK(k == 0x1010u && m == 0x8001u, "PLANETS: the sides at 4 and 12; ECCENTRIC 90%%, either side of the top (%04x %04x)", k, m);
    slot_set(f, KIND_RH, 0, 0); slot_set(f, KIND_RH, 1, 4); slot_set(f, KIND_RH, 3, 0); slot_set(f, KIND_RH, 4, 0);   /* INNER */
    total = listen(7);
    CHECK(total >= 4u && (hits_mask() & 0x1111u) == 0x1111u, "PLANETS INNER: Mercury every 4, the others between (%u)", total);
    btn(HB_BTN_PLAY);

    /* GAPS: the steps track 1 (0 3 6 9 12) and track 2 (its drums: 4 8) leave; ROOM; WAIT; MOST; a muted track leaves room */
    {
        static const uint8_t ONE[5] = {0, 3, 6, 9, 12};
        static track_t tw[2];
        uint32_t m1;
        memcpy(tw, tracks, sizeof tw);
        t8(R_STEPS, P_STEPS, 0);
        clear_track(0); clear_track(1);
        for (i = 0; i < 2u; i++) {
            slot_type(i, KIND_RH, 0, R_STEPS); slot_type(i, KIND_PI, 0, P_STEPS); tracks[i].len = 16; tracks[i].div = 1; tracks[i].mute = 0;
            for (st = 0; st < 16u; st++) tracks[i].note[st] = REST;
        }
        for (i = 0; i < 5u; i++) tracks[0].note[ONE[i]] = 60;
        tracks[0].snd[S_ENGINE] = E_ANALOG; tracks[1].snd[S_ENGINE] = E_DRUMS;
        tracks[1].note[4] = tracks[1].note[8] = 48;
        m1 = 0x1249u;
        fun_t8(R_GAPS); f = &tracks[7].rh[0];
        for (i = 2; i < 7u; i++) tracks[i].mute = 1;
        listen(7); CHECK(hits_mask() == (0xFFFFu & ~m1), "GAPS: every step track 1's melody leaves (%04x)", hits_mask());
        slot_set(f, KIND_RH, 0, 1); listen(7); CHECK(hits_mask() == (0xFFFFu & ~0x0110u), "HEARS DRUMS: every step the drums leave (%04x)", hits_mask());
        slot_set(f, KIND_RH, 0, 2); listen(7); CHECK(hits_mask() == (0xFFFFu & ~(m1 | 0x0110u)), "HEARS ALL: both (%04x)", hits_mask());
        slot_set(f, KIND_RH, 1, 1); listen(7); CHECK(hits_mask() == 0xFFFFu, "ROOM 1: one may play too (%04x)", hits_mask());
        slot_set(f, KIND_RH, 1, 0); slot_set(f, KIND_RH, 0, 0); slot_set(f, KIND_RH, 2, 1); listen(7);
        CHECK(hits_mask() == 0xC924u, "WAIT 1: a quiet step first (%04x)", hits_mask());
        slot_set(f, KIND_RH, 2, 0); slot_set(f, KIND_RH, 3, 1); listen(7);
        CHECK(hits_mask() == 0x2492u, "MOST 1: the first of each gap (%04x)", hits_mask());
        slot_set(f, KIND_RH, 3, 0); slot_set(f, KIND_RH, 5, 100); listen(7);
        CHECK(hs[13].n && hs[15].n && hs[13].v[0] > hs[14].v[0] && hs[14].v[0] > hs[15].v[0], "SOFTER: each of a gap softer (%u %u %u)", hs[13].v[0], hs[14].v[0], hs[15].v[0]);
        slot_set(f, KIND_RH, 5, 0); tracks[0].mute = 1; listen(7); CHECK(hits_mask() == 0xFFFFu, "track 1 muted: all the room there is (%04x)", hits_mask());
        tracks[0].mute = 0;
        choose(7); btn(HB_BTN_EDIT); btn(HB_BTN_EDIT); run_ms(1000, 0); shot("edit-gaps"); btn(HB_BTN_PLAY); home();
        memcpy(tracks, tw, sizeof tw); seq_preview();
    }

    /* their screens */
    {
        static const uint8_t TY[5] = {R_SNAKE, R_BLOCKS, R_RALLY, R_MORSE, R_PLANETS};
        static const char *const NM[5] = {"snake", "blocks", "rally", "morse", "planets"};
        for (i = 0; i < 5u; i++) {
            char nm[32];
            fun_t8(TY[i]);
            if (TY[i] == R_BLOCKS) slot_set(&tracks[7].rh[0], KIND_RH, 0, 3);
            choose(7); btn(HB_BTN_EDIT); btn(HB_BTN_EDIT);
            btn(HB_BTN_PLAY); run_ms(4000, 0);
            sprintf(nm, "edit-%s", NM[i]); shot(nm);
            btn(HB_BTN_PLAY); home();
        }
    }
    clear_track(7);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = mute0[k];
    set.ntracks = (uint8_t)ntr0; set.swing = (uint8_t)swing0;
}

/* ---- the fifth lot, pitch: CHANGES, DIGITS, TUNES (C major, as previewed: the hits from the first) ---- */
static uint32_t fun_course(uint32_t meth, uint32_t bells)   /* rows till rounds come back */
{
    uint8_t row[8];
    uint32_t r, i, m;
    for (r = 1; r < 400u; r++) {
        m = changes_row(0, meth, bells, r, row);
        for (i = 0; i < m && row[i] == i; i++) {}
        if (i == m) return r;
    }
    return 0;
}
static void fun_pitch_test(void)
{
    static const uint8_t HUNT[16] = {72, 71, 69, 67, 71, 72, 67, 69, 71, 67, 72, 69, 67, 71, 69, 72};
    static const uint8_t PI6[6] = {65, 62, 67, 62, 69, 76};
    static const uint8_t ODE[8] = {64, 64, 65, 67, 67, 65, 64, 62};
    static const struct { uint8_t m, b; uint16_t c; } COURSE[9] = {
        {1, 4, 8}, {2, 6, 60}, {2, 5, 40}, {3, 5, 30}, {3, 7, 70}, {4, 5, 60}, {4, 7, 84}, {5, 6, 120}, {5, 8, 224}};
    struct oss_set set0 = set;
    slot_t *f;
    uint32_t i, bad, k, a, b;
    hush();
    if (running) btn(HB_BTN_PLAY);
    set.walk = 0; set.key_root = 0; set.mood = 1; set.ntracks = NTRACK;   /* C major, all 8 tracks */
    for (i = 0, bad = 0; i < 9u; i++) {
        k = fun_course(COURSE[i].m, COURSE[i].b);
        if (k != COURSE[i].c) { bad++; printf("  CHANGES method %u on %u: %u rows, want %u\n", COURSE[i].m, COURSE[i].b, k, COURSE[i].c); }
    }
    CHECK(!bad, "CHANGES: each method's plain course as long as it should be (%u wrong)", bad);

    every_step(P_CHANGES);                              /* PLAIN HUNT on 4 from C5: C B A G, swapping */
    f = &tracks[7].pi[0];
    slot_set(f, KIND_PI, 0, 1); slot_set(f, KIND_PI, 1, 4); slot_set(f, KIND_PI, 3, 72);
    seq_preview();
    for (i = 0, bad = 0; i < 16u; i++) bad += disp[7][i].played != HUNT[i];
    CHECK(!bad, "CHANGES PLAIN HUNT on 4: rounds, then 2143, 2413, 4231 (%u wrong; %u %u %u %u)", bad,
          disp[7][4].played, disp[7][5].played, disp[7][6].played, disp[7][7].played);
    slot_set(f, KIND_PI, 2, 1); chord_mask = 0x091u;    /* THE CHORD (C E G): from C5, C G E C */
    seq_preview();
    CHECK(disp[7][0].played == 72 && disp[7][1].played == 67 && disp[7][2].played == 64 && disp[7][3].played == 60,
          "CHANGES THE CHORD: the chord's notes down from TOP (%u %u %u %u)", disp[7][0].played, disp[7][1].played, disp[7][2].played, disp[7][3].played);
    chord_mask = 0;
    listen(7); listen_at(7, 1);
    for (i = 0, bad = 0; i < 16u; i++) bad += !hs[i].n;
    CHECK(!bad, "CHANGES: heard, every step (%u silent)", bad);
    btn(HB_BTN_PLAY);

    every_step(P_DIGITS);                               /* PI from C4: 3 1 4 1 5 9 as F D G D A E */
    f = &tracks[7].pi[0];
    seq_preview();
    for (i = 0, bad = 0; i < 6u; i++) bad += disp[7][i].played != PI6[i];
    CHECK(!bad, "DIGITS PI: 3 1 4 1 5 9 (%u %u %u %u %u %u)", disp[7][0].played, disp[7][1].played, disp[7][2].played,
          disp[7][3].played, disp[7][4].played, disp[7][5].played);
    slot_set(f, KIND_PI, 0, 7); seq_preview();          /* 1/17: 0588235294117647, a 16 loop */
    CHECK(digits_at(7, 0) == 0u && digits_at(7, 1) == 5u && digits_at(7, 15) == 7u && digits_at(7, 16) == 0u && disp[7][1].played == 69,
          "DIGITS 1/17: 0588235294117647, again (%u)", disp[7][1].played);
    CHECK(digits_at(9, 0) == 3u && digits_at(9, 1) == 1u && digits_at(9, 6) == 7u && digits_at(9, 7) == 1u && digits_at(1, 999) <= 9u,
          "DIGITS 22/7: 3 then 142857");
    slot_set(f, KIND_PI, 0, 0); slot_set(f, KIND_PI, 3, 1); seq_preview();   /* LOOP 4: 3 1 4 1, 3 1 4 1 */
    CHECK(disp[7][4].played == PI6[0] && disp[7][7].played == PI6[3], "DIGITS LOOP 4: the first four again (%u)", disp[7][4].played);

    every_step(P_TUNES);                                /* ODE TO JOY in C: E E F G G F E D */
    f = &tracks[7].pi[0];
    seq_preview();
    for (i = 0, bad = 0; i < 8u; i++) bad += disp[7][i].played != ODE[i];
    CHECK(!bad, "TUNES ODE TO JOY: E E F G G F E D (%u wrong)", bad);
    slot_set(f, KIND_PI, 3, 1); seq_preview();
    CHECK(disp[7][0].played == 60 && disp[7][1].played == 60 && disp[7][2].played == 62, "TUNES BACKWARDS: its end first (%u %u %u)",
          disp[7][0].played, disp[7][1].played, disp[7][2].played);
    slot_set(f, KIND_PI, 3, 2); seq_preview();
    CHECK(disp[7][0].played == 57, "TUNES UPSIDE DOWN: E a third over C, A a third under (%u)", disp[7][0].played);
    slot_set(f, KIND_PI, 3, 0); slot_set(f, KIND_PI, 0, 2); seq_preview(); a = disp[7][0].played;   /* GREENSLEEVES, A minor's C */
    slot_set(f, KIND_PI, 4, 1); seq_preview(); b = disp[7][0].played;
    CHECK(a == 76u && b == 75u, "TUNES GREENSLEEVES from C: THE KEY a major third up (%u), ITS OWN minor (%u)", a, b);
    for (i = 0, bad = 0; i < NTUNE; i++) {             /* every tune: notes, a sane range, 128 16ths at most */
        uint32_t j, tot = 0, cnt = 0;
        int32_t d, al;
        for (j = 0; j < tune_len(i); j++) { tot += tune_dur(i, j); cnt += tune_note(i, j, &d, &al) != 0u; }
        bad += !cnt || tot > 128u || !TUNE_NAME[i];
    }
    CHECK(!bad, "TUNES: all 36 there, each 8 bars at most (%u not)", bad);
    slot_set(f, KIND_PI, 0, 0); slot_set(f, KIND_PI, 4, 0);
    CHECK(tunes_write(7, f) && tracks[7].len == 128u && tracks[7].note[0] == 64 && tracks[7].note[4] == 64 && tracks[7].note[8] == 65 &&
          tracks[7].note[1] == REST && tracks[7].note[48] == 64 && tracks[7].note[54] == 62 && tracks[7].gate[54] == 29u && tracks[7].gate[56] == 80u,
          "TUNES written as steps: ODE TO JOY, 8 bars, each note its length (%u %u %u)", tracks[7].len, tracks[7].note[54], tracks[7].gate[54]);
    every_step(P_TUNES);                                /* SEL + EDIT on it: STEPS both */
    choose(7); btn(HB_BTN_EDIT); btn(HB_BTN_EDIT); tap(BK[5]);
    shot("edit-tunes");
    down(HB_BTN_SEL); btn(HB_BTN_EDIT); up(HB_BTN_SEL);
    CHECK(tracks[7].pi[0].type == P_STEPS && tracks[7].rh[0].type == R_STEPS && tracks[7].note[0] == 64, "SEL + EDIT on TUNES: the tune as STEPS (%u %u)",
          tracks[7].pi[0].type, tracks[7].rh[0].type);
    home();
    every_step(P_CHANGES); slot_set(&tracks[7].pi[0], KIND_PI, 0, 2);
    choose(7); btn(HB_BTN_EDIT); btn(HB_BTN_EDIT); tap(BK[5]); btn(HB_BTN_PLAY); run_ms(3000, 0);
    shot("edit-changes"); btn(HB_BTN_PLAY); home();
    every_step(P_DIGITS);
    choose(7); btn(HB_BTN_EDIT); btn(HB_BTN_EDIT); tap(BK[5]); btn(HB_BTN_PLAY); run_ms(2000, 0);
    shot("edit-digits"); btn(HB_BTN_PLAY); home();
    clear_track(7);
    set = set0;
}

/* ---- the fifth lot, FX: BUILD, BIRDS, ORNAMENT, TRADE, JACKPOT (track 8: C4 on every step, or every beat) ---- */
static void fun_fx8(uint32_t fx, uint32_t every)        /* track 8: STEPS, C4 every so many steps, fx */
{
    uint32_t k;
    t8(R_STEPS, P_STEPS, fx);
    for (k = 0; k < MAXSTEP; k++) tracks[7].note[k] = k % every ? REST : 60;
    tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
}
static void fun_fx_test(void)
{
    struct oss_set set0 = set;
    uint8_t mute0[NTRACK];
    slot_t *f;
    uint32_t i, k, n, st, bad, p, cnt[4], hi[4], q12[4];
    hush();
    if (running) btn(HB_BTN_PLAY);
    set.walk = 0; set.key_root = 0; set.mood = 1; set.ntracks = NTRACK; set.swing = 0;
    for (k = 0; k < NTRACK; k++) { mute0[k] = tracks[k].mute; tracks[k].mute = 1; }

    /* BUILD: every 4 bars, the last 2 a riser: more notes, higher; the last beat quiet */
    fun_fx8(F_BUILD, 1);
    f = &tracks[7].fx[0];
    slot_set(f, KIND_FX, 0, 0);
    for (i = 0; i < 4u; i++) cnt[i] = hi[i] = q12[i] = 0;
    for (i = 0; i < 4u; i++) {
        listen_at(7, i > 0u);
        p = (next_pass - 1u) % 4u;
        for (st = 0; st < 16u; st++) { cnt[p] += hs[st].n; for (k = 0; k < hs[st].n; k++) if (hs[st].p[k] > hi[p]) hi[p] = hs[st].p[k]; if (st >= 12u) q12[p] += hs[st].n; }
    }
    CHECK(cnt[0] == 16u && cnt[1] == 16u && hi[0] == 60u && cnt[2] > 20u && cnt[3] > 48u && q12[3] == 0u && hi[3] >= 70u,
          "BUILD: two bars plain (%u %u), the riser (%u then %u notes, up to %u), the last beat quiet (%u)", cnt[0], cnt[1], cnt[2], cnt[3], hi[3], q12[3]);
    btn(HB_BTN_PLAY);

    /* BIRDS: CHIRP, 4 notes, an octave up: each beat four rising from C5 */
    fun_fx8(F_BIRDS, 4);
    f = &tracks[7].fx[0];
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 4); slot_set(f, KIND_FX, 2, 1); slot_set(f, KIND_FX, 3, 100);
    listen(7);
    for (st = 0, bad = 0; st < 16u; st += 4u) bad += !(hs[st].n == 4u && hs[st].p[0] == 72u && hs[st].p[1] == 74u && hs[st].p[3] == 77u);
    CHECK(!bad, "BIRDS CHIRP: each beat C5 D5 E5 F5, quick (%u wrong; %u notes, %u %u)", bad, hs[0].n, hs[0].p[0], hs[0].p[3]);
    slot_set(f, KIND_FX, 0, 4); listen(7);
    CHECK(hs[0].n == 2u && hs[0].p[0] == 76u && hs[0].p[1] == 72u, "BIRDS CUCKOO: a third, falling (%u %u)", hs[0].p[0], hs[0].p[1]);
    btn(HB_BTN_PLAY);

    /* ORNAMENT: a long note trilled (C D C D...), a mordent C D C */
    fun_fx8(F_ORNAMENT, 4);
    for (k = 0; k < 16u; k++) tracks[7].gate[k] = 32;   /* (two steps long) */
    f = &tracks[7].fx[0];
    slot_set(f, KIND_FX, 3, 100);
    listen(7);
    CHECK(hs[0].n == 8u && hs[0].p[0] == 60u && hs[0].p[1] == 62u && hs[0].p[6] == 60u && hs[0].p[7] == 62u, "ORNAMENT TRILL: C D, all its length (%u notes)", hs[0].n);
    slot_set(f, KIND_FX, 0, 1); listen(7);
    CHECK(hs[4].n == 3u && hs[4].p[0] == 60u && hs[4].p[1] == 62u && hs[4].p[2] == 60u, "ORNAMENT MORDENT: C D C (%u)", hs[4].n);
    slot_set(f, KIND_FX, 1, 3); listen(7);          /* LONGER THAN A BEAT: none */
    CHECK(hs[0].n == 1u, "ORNAMENT: only longer notes (%u)", hs[0].n);
    btn(HB_BTN_PLAY);

    /* TRADE: track 8 (C4 every step) and track 7 (C5 every beat), every other bar track 7's part */
    fun_fx8(F_TRADE, 1);
    clear_track(6);
    slot_add(6, KIND_RH); slot_type(6, KIND_RH, 0, R_STEPS); slot_add(6, KIND_PI); slot_type(6, KIND_PI, 0, P_STEPS);
    for (k = 0; k < 16u; k++) tracks[6].note[k] = k % 4u ? REST : 72;
    tracks[6].dest = DEST_VOICE; tracks[6].mute = 0;
    f = &tracks[7].fx[0];
    slot_set(f, KIND_FX, 0, 6); slot_set(f, KIND_FX, 1, 0); slot_set(f, KIND_FX, 2, 2); slot_set(f, KIND_FX, 3, 1);   /* BOTH, THEIRS */
    for (i = 0, n = 0, k = 0; i < 2u; i++) {
        uint32_t m;
        listen_at(7, i > 0u);
        m = hits_mask();
        if (m == 0xFFFFu && hs[1].p[0] == 60u) n++;
        if (m == 0x1111u && hs[0].p[0] == 72u) k++;
    }
    CHECK(n == 1u && k == 1u, "TRADE BOTH: a bar its own, a bar track 7's (%u %u)", n, k);
    slot_set(f, KIND_FX, 2, 0); slot_set(f, KIND_FX, 3, 0);   /* NOTES, KEEP: its rhythm, their note, in its register */
    for (i = 0, n = 0; i < 2u; i++) { listen_at(7, i > 0u); if (hits_mask() == 0xFFFFu && hs[1].p[0] == 60u && hs[0].p[0] == 60u) n++; }
    CHECK(n == 2u, "TRADE NOTES, KEEP: every step still, C5 moved down to C4 (%u)", n);
    clear_track(6); tracks[6].mute = 1;
    btn(HB_BTN_PLAY);

    /* JACKPOT: its reels as set: CHERRY (an octave up); HALF; three BARS, the jackpot; ODDS 0: blanks */
    fun_fx8(F_JACKPOT, 1);
    f = &tracks[7].fx[0];
    slot_set(f, KIND_FX, 0, 3);                         /* 8 bars a spin */
    f->notes[0] = 1; f->notes[1] = 0; f->notes[2] = 0; f->notes[3] = 0; f->notes[4] = 0xA5;
    listen(7);
    CHECK(hits_mask() == 0xFFFFu && hs[3].p[0] == 72u, "JACKPOT CHERRY: an octave up (%u)", hs[3].p[0]);
    f->notes[0] = 0; f->notes[1] = 2;
    listen(7);
    CHECK(hits_mask() == 0x5555u, "JACKPOT HALF: every other step (%04x)", hits_mask());
    f->notes[0] = f->notes[1] = f->notes[2] = 3;
    listen(7);
    for (st = 0, n = 0; st < 16u; st++) n += hs[st].n;
    CHECK(n == 64u, "JACKPOT, three BARS: the jackpot, four a step (%u)", n);
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 0);   /* a spin a bar, never a symbol */
    listen_at(7, 1); listen_at(7, 1);
    CHECK(!f->notes[0] && !f->notes[1] && !f->notes[2] && hits_mask() == 0xFFFFu && hs[0].p[0] == 60u, "JACKPOT ODDS 0: all blanks, as it was");
    btn(HB_BTN_PLAY);

    {   /* their screens */
        static const uint8_t TY[5] = {F_BUILD, F_BIRDS, F_ORNAMENT, F_TRADE, F_JACKPOT};
        static const char *const NM[5] = {"build", "birds", "ornament", "trade", "jackpot"};
        for (i = 0; i < 5u; i++) {
            char nm[32];
            fun_fx8(TY[i], 2);
            if (TY[i] == F_BUILD) slot_set(&tracks[7].fx[0], KIND_FX, 0, 0);
            if (TY[i] == F_JACKPOT) { slot_set(&tracks[7].fx[0], KIND_FX, 0, 0); slot_set(&tracks[7].fx[0], KIND_FX, 1, 100); }
            choose(7); btn(HB_BTN_FX);
            btn(HB_BTN_PLAY); run_ms(TY[i] == F_BUILD ? 13000 : 1700, 0);
            sprintf(nm, "fx-%s", NM[i]); shot(nm);
            btn(HB_BTN_PLAY); home();
        }
    }
    clear_track(7);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = mute0[k];
    set = set0;
}

/* ---- the fifth lot, modulators: BREATH, HEART, ORBIT, PENDULUM, SCRATCH ---- */
static float fmo(uint32_t m) { return (float)mod_out[m] * (1.0f / 32767.0f); }
static void fun_mod_test(void)
{
    static modl_t mwas[NMOD];
    static route_t rwas[NROUTE];
    float v[1000], mx, mn;
    uint32_t i, k, n, lubs, dubs, zeros;
    uint8_t tempo0 = set.tempo, swing0 = set.swing;
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(mwas, mods, sizeof mwas); memcpy(rwas, routes, sizeof rwas);
    for (k = 0; k < NROUTE; k++) route_remove(k);       /* (nothing moving the tempo) */
    set.tempo = 120; set.swing = 0;
    for (k = 0; k < NMOD; k++) mod_type(k, M_OFF);

    /* BREATH: 2 s a breath: up from nothing, held, down; about three in 6 s */
    mod_type(0, M_BREATH); mod_set(0, 0, 2); mod_set(0, 3, 0);
    for (i = 0; i < 600u; i++) { v[i] = fmo(0); run_ms(10, 0); }
    for (i = 1, n = 0, mx = 0.0f, mn = 1.0f; i < 600u; i++) { n += v[i - 1u] == 0.0f && v[i] > 0.0f; if (v[i] > mx) mx = v[i]; if (v[i] < mn) mn = v[i]; }
    CHECK(n >= 2u && n <= 4u && mx > 0.6f && mx <= 1.0f && mn == 0.0f, "BREATH, 2 S: %u breaths in 6 s, up to %.2f, nothing between", n, mx);

    /* HEART: a beat at 120, lub then dub: four of each in 2 s; SKIPS 100: still */
    mod_type(1, M_HEART);
    btn(HB_BTN_PLAY);
    mx = seq_clock();
    for (i = 0; i < 1000u; i++) { v[i] = fmo(1); run_ms(2, 0); }
    n = (uint32_t)((seq_clock() - mx) / 4.0f + 0.5f);   /* (the beats it took: a render block is 5.8 ms) */
    for (i = 1, lubs = 0, dubs = 0; i + 1u < 1000u; i++)
        if (v[i] > v[i - 1u] && v[i] >= v[i + 1u]) { lubs += v[i] > 0.8f; dubs += v[i] > 0.3f && v[i] <= 0.8f; }
    CHECK(lubs + 1u >= n && lubs <= n + 1u && dubs + 1u >= n && dubs <= n + 1u, "HEART, A BEAT: %u lubs, %u dubs in %u beats", lubs, dubs, n);
    mod_set(1, 3, 100); run_ms(500, 0);
    CHECK(fmo(1) == 0.0f, "HEART, SKIPS 100%%: every beat missed");
    btn(HB_BTN_PLAY);

    /* ORBIT: SIZE 0, a circle: DISTANCE always out; SIZE 100: the moons cancel now and then; X both ways */
    mod_type(2, M_ORBIT); mod_set(2, 0, 100); mod_set(2, 2, 0); mod_set(2, 3, 2);
    for (i = 0, mn = 2.0f; i < 200u; i++) { run_ms(10, 0); if (fmo(2) < mn) mn = fmo(2); }
    CHECK(mn > 0.97f, "ORBIT SIZE 0: a circle, always as far out (%.3f)", mn);
    mod_set(2, 2, 100);
    for (i = 0, mn = 2.0f; i < 600u; i++) { run_ms(10, 0); if (fmo(2) < mn) mn = fmo(2); }
    mod_set(2, 3, 0);
    for (i = 0, mx = -2.0f, k = 0; i < 300u; i++) { run_ms(10, 0); if (fmo(2) > mx) mx = fmo(2); k += fmo(2) < -0.3f; }
    CHECK(mn < -0.3f && mx > 0.3f && k > 0u, "ORBIT SIZE 100: in near the middle (%.2f); X both ways (%.2f, %u)", mn, mx, k);

    /* PENDULUM: LIFT 30, no damping: a swing either side, its tip low; LIFT 170: it tumbles over the top; DAMPING: still */
    mod_type(3, M_PENDULUM); mod_set(3, 1, 30); mod_set(3, 2, 0); mod_set(3, 3, 0);
    for (i = 0, mx = -2.0f, mn = 2.0f; i < 400u; i++) { run_ms(10, 0); if (fmo(3) > mx) mx = fmo(3); if (fmo(3) < mn) mn = fmo(3); }
    CHECK(mx > 0.25f && mx < 0.75f && mn < -0.25f && mn > -0.75f, "PENDULUM LIFT 30: a swing either side (%.2f .. %.2f)", mn, mx);
    mod_type(3, M_PENDULUM); mod_set(3, 1, 170); mod_set(3, 2, 0); mod_set(3, 3, 0); mod_set(3, 4, 1);
    for (i = 0, mx = -2.0f; i < 800u; i++) { run_ms(10, 0); if (fmo(3) > mx) mx = fmo(3); }
    CHECK(mx > 0.3f, "PENDULUM LIFT 170: its tip over the top (%.2f)", mx);
    mod_type(3, M_PENDULUM); mod_set(3, 1, 60); mod_set(3, 2, 100); mod_set(3, 3, 0);
    run_ms(15000, 0);
    for (i = 0, mx = 0.0f; i < 100u; i++) { float a = fmo(3) < 0.0f ? -fmo(3) : fmo(3); run_ms(10, 0); if (a > mx) mx = a; }
    CHECK(mx < 0.05f, "PENDULUM DAMPING 100: settled (%.3f)", mx);
    mod_set(3, 3, 1);                                   /* AGAIN 1 BAR: lifted again */
    btn(HB_BTN_PLAY);
    for (i = 0, mx = 0.0f; i < 300u; i++) { float a = fmo(3) < 0.0f ? -fmo(3) : fmo(3); run_ms(10, 0); if (a > mx) mx = a; }
    btn(HB_BTN_PLAY);
    CHECK(mx > 0.3f, "PENDULUM AGAIN 1 BAR: lifted again (%.2f)", mx);

    /* SCRATCH: BABY a beat: out and back, full; TRANSFORMER: cut now and then; DEPTH 0: nothing */
    mod_type(4, M_SCRATCH);
    btn(HB_BTN_PLAY);
    for (i = 0, mx = -2.0f, mn = 2.0f; i < 500u; i++) { run_ms(2, 0); if (fmo(4) > mx) mx = fmo(4); if (fmo(4) < mn) mn = fmo(4); }
    CHECK(mx > 0.8f && mn < -0.8f, "SCRATCH BABY: out and back, all the way (%.2f .. %.2f)", mn, mx);
    mod_set(4, 0, 2);
    for (i = 0, zeros = 0; i < 500u; i++) { run_ms(2, 0); zeros += fmo(4) > -0.05f && fmo(4) < 0.05f; }
    CHECK(zeros > 60u, "SCRATCH TRANSFORMER: the fader cutting it (%u of 500 at nothing)", zeros);
    mod_set(4, 2, 0); run_ms(200, 0);
    CHECK(fmo(4) > -0.01f && fmo(4) < 0.01f, "SCRATCH DEPTH 0: nothing");
    btn(HB_BTN_PLAY);

    /* on LFO's page, as they play */
    mod_type(0, M_BREATH); mod_type(1, M_HEART); mod_type(2, M_ORBIT); mod_type(3, M_PENDULUM); mod_type(4, M_SCRATCH);
    mod_set(3, 1, 150);
    home(); btn(HB_BTN_PLAY); btn(HB_BTN_LFO); btn(HB_BTN_LFO);
    run_ms(5000, 0);
    shot("lfo-fun");
    btn(HB_BTN_PLAY); home();
    memcpy(mods, mwas, sizeof mwas); memcpy(routes, rwas, sizeof rwas);
    set.tempo = tempo0; set.swing = swing0;
}

/* ---- HELP: SEL + GLO, the screen in full; PRESETS scrolls; a button closes it and does nothing else ---- */
static void help_test(void)
{
    uint32_t w;
    hush();
    if (running) btn(HB_BTN_PLAY);
    home();
    w = ui_where();
    down(HB_BTN_SEL); btn(HB_BTN_GLO); up(HB_BTN_SEL);
    CHECK(ui_help() == 1u && ui_where() == w, "SEL + GLO on HOME: HELP open, HOME still under it (%u)", ui_help());
    shot("help-home");
    enc(HB_ENC_PRESETS, 3); run_ms(40, 0);
    CHECK(ui_help() >= 1u, "PRESETS scrolls it (%u)", ui_help());
    btn(HB_BTN_EDIT);
    CHECK(!ui_help() && ui_where() == w, "a button closes it, and nothing else (%04X)", ui_where());
    t8(R_BREAKS, P_STEPS, 0);                           /* EDIT on a module: its whole text and knobs */
    choose(7); btn(HB_BTN_EDIT); btn(HB_BTN_EDIT); tap(BK[0]);
    down(HB_BTN_SEL); btn(HB_BTN_GLO); up(HB_BTN_SEL);
    CHECK(ui_help() == 1u, "SEL + GLO on EDIT: HELP");
    shot("help-edit-breaks");
    enc(HB_ENC_PRESETS, 50); run_ms(40, 0);
    CHECK(ui_help() > 1u, "a long one scrolls to its end (%u)", ui_help());
    shot("help-edit-breaks-end");
    enc(HB_ENC_KNOB1, 1);
    CHECK(!ui_help() && slot_get(&tracks[7].rh[0], KIND_RH, 0) == 0, "another knob closes it, its knob not turned (%d)", slot_get(&tracks[7].rh[0], KIND_RH, 0));
    btn(HB_BTN_LFO); run_ms(20, 0);
    down(HB_BTN_SEL); btn(HB_BTN_GLO); up(HB_BTN_SEL);
    shot("help-lfo"); btn(HB_BTN_HOME);
    btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO);
    down(HB_BTN_SEL); btn(HB_BTN_GLO); up(HB_BTN_SEL);
    CHECK(ui_help() == 1u && ui_where() >> 8 == 6u, "and on GLO itself: HELP, GLO not turned on (%04X)", ui_where());
    shot("help-glo");
    btn(HB_BTN_HOME);
    home();
    clear_track(7);
}

/* ---- more harmony: 32 more progressions (after WRITTEN and THE CHORD), 8 more moods (SCALE's after THE KEY, THE CHORD) ---- */
static void harmony_test(void)
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    slot_t *s, *f;
    uint8_t deg[12];
    uint32_t n, now, k, p, got = 0, bad, r2, m2;
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    for (k = 0; k < NTRACK; k++) { tracks[k].mute = 1; trk_lock[k] = KY_FREE; }
    set.walk = 0; set.key_root = 0; set.mood = 1;       /* C major */
    t8(R_EUCLID, P_CHORDS, 0); slot_set(&tracks[7].rh[0], KIND_RH, 0, 16);
    tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    s = &tracks[7].pi[0];
    CHECK(!strcmp(slot_info(KIND_PI, P_CHORDS)->p[0].list[23], "BLUES 12") && !strcmp(slot_info(KIND_PI, P_CHORDS)->p[0].list[9], "THE CHORD") &&
          KI_HI(&slot_info(KIND_PI, P_CHORDS)->p[0]) == (int32_t)NPROG + 1, "PROGRESS: 40 and WRITTEN, THE CHORD where they were");
    slot_set(s, KIND_PI, 0, 23);
    n = chords_prog(7, s, deg, &now);
    CHECK(n == 12u && deg[4] == 4u && deg[8] == 5u && deg[11] == 5u, "BLUES 12: twelve bars, IV on the fifth, V on the ninth (%u)", n);
    slot_set(s, KIND_PI, 0, 38);                        /* MARIO: I bVI bVII I */
    n = chords_prog(7, s, deg, &now);
    CHECK(n == 4u && deg[1] == 16u + 8u && deg[2] == 16u + 10u, "MARIO: borrowed, A flat and B flat (%u %u)", deg[1], deg[2]);
    slot_set(s, KIND_PI, 2, 4);                         /* TONES: ALL */
    for (k = 0; k < 4u; k++) {
        uint32_t pcs = 0, st;
        listen_at(7, k > 0u);
        for (st = 0; st < 16u; st++) for (p = 0; p < hs[st].n; p++) pcs |= 1u << (hs[st].p[p] % 12u);
        if (pcs == ((1u << 8) | (1u << 0) | (1u << 3))) got |= 1u;   /* A flat major */
        if (pcs == ((1u << 10) | (1u << 2) | (1u << 5))) got |= 2u;  /* B flat major */
        if (pcs == ((1u << 0) | (1u << 4) | (1u << 7))) got |= 4u;   /* C major */
    }
    CHECK(got == 7u, "MARIO heard: C, A flat and B flat major, a bar each (%u)", got);
    btn(HB_BTN_PLAY);

    /* the moods: HIRAJOSHI's notes; HUNGARIAN MINOR's relative, DOUBLE HARMONIC a fifth up; LYDIAN DOMINANT one note from LYDIAN */
    CHECK(pcs_of(0, 18) == 0x18Du && pcs_of(2, 21) == ((0x18Bu << 2 | 0x18Bu >> 10) & 0xFFFu), "HIRAJOSHI, PELOG: their notes, on any root");
    for (k = 14, bad = 0; k < NSCALE; k++) bad += !SCALE_NAME[k] || !SCALE_NAME[k][0];
    CHECK(!bad && !strcmp(SCALE_NAME[17], "WHOLE TONE"), "the eight new moods named");
    lock_of(KY_BRIGHTER, 0, 16, &r2, &m2);
    CHECK(m2 == 5u && r2 == 0u, "LYDIAN DOMINANT, BRIGHTER: LYDIAN (%u)", m2);
    lock_of(KY_PARALLEL, 0, 14, &r2, &m2);
    CHECK(m2 == 15u, "HUNGARIAN MINOR's PARALLEL: DOUBLE HARMONIC (%u)", m2);
    set.mood = 19;                                      /* KUMOI: every note on track 8 in it */
    t8(R_EUCLID, P_RANDOM, 0); slot_set(&tracks[7].rh[0], KIND_RH, 0, 16); tracks[7].dest = DEST_VOICE; tracks[7].mute = 0;
    trk_lock[7] = KY_KEY;
    listen(7);
    for (k = 0, bad = 0, n = 0; k < 16u; k++) for (p = 0; p < hs[k].n; p++) { n++; bad += !(0x28Du >> (hs[k].p[p] % 12u) & 1u); }
    CHECK(n >= 8u && !bad, "KUMOI as the key: every note in it (%u of %u out)", bad, n);
    btn(HB_BTN_PLAY);

    /* SCALE (the FX): 14 still THE KEY, 16 HUNGARIAN MINOR */
    f = fx8(F_SCALE); tracks[7].mute = 0; trk_lock[7] = KY_FREE;
    CHECK(slot_get(f, KIND_FX, 1) == (int32_t)SC_THEKEY, "SCALE: THE KEY as it was, 14 (%d)", slot_get(f, KIND_FX, 1));
    slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 16);
    listen(7);
    for (k = 0, bad = 0, n = 0; k < 16u; k++) for (p = 0; p < hs[k].n; p++) { n++; bad += !(0x9CDu >> (hs[k].p[p] % 12u) & 1u); }
    CHECK(n == 8u && !bad, "SCALE HUNGARIAN MINOR: each note into it (%u of %u out)", bad, n);
    btn(HB_BTN_PLAY);

    memcpy(tracks, was, sizeof was);
    set = set0;
    for (k = 0; k < NTRACK; k++) trk_lock[k] = KY_FREE;
    seq_preview();
}

/* CHIP: a Game Boy's voice, its chords flickering */
static void chip_voice_test(void)
{
    static track_t was[NTRACK];
    uint8_t *q = tracks[7].snd;
    uint32_t k, n, busy;
    double a, b, hz;
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = k != 7u;
    clear_track(7);
    tracks[7].dest = DEST_VOICE;
    sound_preset(q, sound_preset_of("CHIP LEAD"));
    q[S_DELAY] = q[S_REVERB] = q[S_CHORUS] = 0; q[CP_VIB] = 0; q[CP_FADE] = 64; q[CP_ARP] = 0;
    CHECK(q[S_ENGINE] == E_CHIP, "CHIP LEAD: the CHIP engine");
    choose(7); btn(HB_BTN_ENV); enc(HB_ENC_SELECT, 1); shot("env-chip"); enc(HB_ENC_SELECT, 1); shot("env-chip-loudness");
    q[CP_ARP] = 4; q[CP_WAVE] = CW_NOISE; enc(HB_ENC_SELECT, -1); shot("env-chip-noise"); home();
    q[CP_ARP] = 0; q[CP_WAVE] = CW_P25;

    voice_note(7, 57, 110, 44100 * 2, 0, 0, 0);         /* an A3: 220 Hz */
    n = run_cap(400);
    hz = peak_hz(n / 4u, n);
    CHECK(hz > 215.0 && hz < 225.0, "CHIP: an A3 at 220 Hz (%.1f)", hz);
    voice_hush(); run_ms(50, 0);

    q[CP_FADE] = 10;                                    /* FADE down: quieter, step by step */
    voice_note(7, 57, 110, 44100 * 2, 0, 0, 0);
    n = run_cap(800);
    a = rms(cap_l, 0, 4410); b = rms(cap_l, n - 4410u, n);
    CHECK(a > 3.0 * b, "CHIP FADE: down while held (%.0f, %.0f)", a, b);
    voice_hush(); run_ms(50, 0);
    q[CP_FADE] = 64;

    q[CP_ARP] = 1;                                      /* a chord: one voice, flickering */
    voice_note(7, 60, 110, 44100, 0, 0, 0); voice_note(7, 64, 110, 44100, N_POLY, 0, 0); voice_note(7, 67, 110, 44100, N_POLY, 0, 0);
    run_ms(100, 0); busy = voice_busy();
    CHECK(busy == 1u, "CHIP, ARP THE CHORD: a chord on one voice (%u)", busy);
    voice_hush(); run_ms(50, 0);
    q[CP_ARP] = 0;
    voice_note(7, 60, 110, 44100, 0, 0, 0); voice_note(7, 64, 110, 44100, N_POLY, 0, 0); voice_note(7, 67, 110, 44100, N_POLY, 0, 0);
    run_ms(100, 0); busy = voice_busy();
    CHECK(busy == 3u, "CHIP, ARP OFF: a chord, three voices (%u)", busy);
    voice_hush(); run_ms(50, 0);

    q[CP_WAVE] = CW_NOISE;
    voice_note(7, 60, 110, 44100, 0, 0, 0);
    n = run_cap(200);
    CHECK(rms(cap_l, 0, n) > 300.0, "CHIP NOISE: it hisses (%.0f)", rms(cap_l, 0, n));
    voice_hush(); run_ms(50, 0);
    run_ms(3900, 0);                                    /* (where GRAINS' test ran: the tests after it in time as they were) */

    fx_defaults(); fx_setup();
    memcpy(tracks, was, sizeof was);
}

static void chord_test(void)
{
    static track_t was[NTRACK];
    struct oss_set set0 = set;
    slot_t *f, *s;
    uint32_t n, i, k, st, m, bad;
    uint8_t v0[4], a[MAXSTEP], b[MAXSTEP];
    char nm[40];
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    for (k = 0; k < NTRACK; k++) { tracks[k].mute = 1; trk_lock[k] = KY_FREE; }
    set.walk = 0; set.key_root = 0; set.mood = 2;       /* C minor, still */

    /* the ARP at its own speed: a 16th each, through the rests too (the step's notes, kept) */
    f = fx8(F_ARP); tracks[7].mute = 0;
    slot_set(f, KIND_FX, 1, 6);
    n = notes_in(1940);
    CHECK(n >= 15u && n <= 16u, "ARP 1/16: a note every 16th, rests too (%u)", n);
    slot_set(f, KIND_FX, 1, 8);
    n = notes_in(1940);
    CHECK(n == 8u, "ARP 1/8: a note every 8th (%u)", n);
    slot_set(f, KIND_FX, 1, 5);
    n = notes_in(1940);
    CHECK(n >= 23u && n <= 24u, "ARP 1/16 TRIPLET: 24 a bar (%u)", n);
    slot_set(f, KIND_FX, 1, 7);
    n = notes_in(1940);
    CHECK(n >= 11u && n <= 12u, "ARP 1/8 TRIPLET: 12 a bar (%u)", n);

    /* held keys: the ARP plays them, in time; let go, the steps again; LATCH keeps them */
    f = fx8(F_ARP); tracks[7].mute = 0;
    slot_set(f, KIND_FX, 2, 1);                         /* (one octave) */
    choose(7);
    btn(HB_BTN_PLAY);
    ui_key(60, 100); ui_key(64, 100); ui_key(67, 100);
    CHECK(arp_held(7) == 3u, "three keys held: the ARP has them (%u)", arp_held(7));
    listen(7);
    m = pcs_heard(0);
    CHECK(m == (1u << 0 | 1u << 4 | 1u << 7), "held C E G: it plays them, only them (%03x)", m);
    ui_key(60, 0); ui_key(64, 0); ui_key(67, 0);
    CHECK(arp_held(7) == 0u, "let go, LATCH off: none held");
    listen(7);
    m = pcs_heard(0);
    CHECK(m & (1u << 2 | 1u << 6), "and the steps play again (%03x)", m);
    slot_set(f, KIND_FX, 4, 1);                         /* LATCH */
    ui_key(62, 100); ui_key(65, 100); ui_key(62, 0); ui_key(65, 0);
    listen(7);
    m = pcs_heard(0);
    CHECK(arp_held(7) == 2u && m == (1u << 2 | 1u << 5), "LATCH: D F, let go, still played (%u, %03x)", arp_held(7), m);
    ui_key(69, 100); ui_key(69, 0);
    CHECK(arp_held(7) == 1u, "LATCH: a new key, a new chord (%u)", arp_held(7));
    slot_set(f, KIND_FX, 4, 0); run_ms(300, 0);
    CHECK(arp_held(7) == 0u, "LATCH off: the latched keys go");
    btn(HB_BTN_PLAY);
    ui_key(60, 100); run_ms(30, 0); ui_key(60, 0);
    CHECK(arp_held(7) == 0u, "stopped: a key plays as a key, not into the ARP");

    /* the orders: CONVERGE (outside in), THUMB (the lowest between) */
    f = fx8(F_ARP); tracks[7].mute = 0;
    tracks[7].pi[0].type = P_STEPS;
    slot_set(f, KIND_FX, 2, 1); slot_set(f, KIND_FX, 3, 1);   /* THE CHORD (C minor: C D# G), an octave */
    slot_set(f, KIND_FX, 0, 6);                         /* THUMB */
    for (k = 0; k < 16; k++) tracks[7].note[k] = 60;
    btn(HB_BTN_PLAY);
    listen(7);
    btn(HB_BTN_PLAY);
    for (i = 0, bad = 0; i + 1u < hseq_n && i < 12u; i += 2u) bad += hseq[i] % 12u != 0u;
    CHECK(hseq_n >= 12u && !bad && pcs_heard(0) == (1u << 0 | 1u << 3 | 1u << 7), "ARP THUMB on THE CHORD: C, then each other, C again (%u bad)", bad);

    /* LISTEN: the keys on its track make the chord (stopped: at once); it stays when let go */
    clear_track(6); tracks[6].mute = 0;
    slot_add(6, KIND_RH); slot_type(6, KIND_RH, 0, R_EUCLID);
    slot_add(6, KIND_PI); slot_type(6, KIND_PI, 0, P_LISTEN);
    s = &tracks[6].pi[0];
    choose(6);
    ui_key(62, 100); ui_key(65, 100); ui_key(69, 100);
    CHECK(chord_root == 2u && chord_mask == (1u << 2 | 1u << 5 | 1u << 9), "LISTEN: D F A held, the chord is D minor (%u %03x)", chord_root, chord_mask);
    ui_key(62, 0); ui_key(65, 0); ui_key(69, 0);
    CHECK(chord_root == 2u, "let go: it stays");
    CHECK(!strcmp(chord_name(chord_root, chord_mask, nm), "D MINOR"), "its name: %s", nm);
    ui_key(67, 100); ui_key(67, 0);
    CHECK(chord_root == 7u && chord_mask == (1u << 7 | 1u << 10 | 1u << 2), "one key, G: its chord in C minor, G minor (%u %03x)", chord_root, chord_mask);
    ui_key(55, 100); ui_key(59, 100); ui_key(62, 100); ui_key(65, 100);
    CHECK(chord_root == 7u && chord_mask == (1u << 7 | 1u << 11 | 1u << 2 | 1u << 5), "G B D F: G seventh (%u %03x)", chord_root, chord_mask);
    ui_key(55, 0); ui_key(59, 0); ui_key(62, 0); ui_key(65, 0);

    /* VOICE: four tracks, four voices of it, each a note of the chord; a new chord, they move little */
    t8(R_EUCLID, P_VOICE, 0); tracks[7].mute = 0; tracks[7].dest = DEST_VOICE;
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 4);
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 2);
    btn(HB_BTN_PLAY);
    listen(7);
    m = pcs_heard(0);
    CHECK(m && !(m & ~(uint32_t)chord_mask), "VOICE: its notes are the chord's (%03x of %03x)", m, chord_mask);
    for (i = 0; i < 4u; i++) v0[i] = voicing[i];
    choose(6); ui_key(60, 100); ui_key(63, 100); ui_key(67, 100); ui_key(60, 0); ui_key(63, 0); ui_key(67, 0);
    run_ms(200, 0);
    for (i = 0, n = 0, bad = 0; i < 4u; i++) { int32_t d = (int32_t)voicing[i] - v0[i]; n += (uint32_t)(d < 0 ? -d : d); bad += d > 5 || d < -5; }
    CHECK(chord_root == 0u && n <= 8u && !bad && voicing[0] < voicing[1] && voicing[1] < voicing[2] && voicing[2] < voicing[3],
          "G7 to C minor: the voices move %u semitones in all, none far, none crossing (%u %u %u %u)", n, voicing[0], voicing[1], voicing[2], voicing[3]);
    for (i = 0, m = 0; i < 4u; i++) m |= 1u << (voicing[i] % 12u);
    CHECK(m == chord_mask, "and between them, every note of it (%03x)", m);
    btn(HB_BTN_PLAY);

    /* LISTEN on MIDI: its channel only */
    slot_set(s, KIND_PI, 0, 1); slot_set(s, KIND_PI, 1, 5);
    CHECK(!listen_midi(3, 65, 100), "LISTEN on channel 5: channel 4 is not its");
    CHECK(listen_midi(4, 65, 100) && listen_midi(4, 69, 100) && listen_midi(4, 72, 100) && chord_root == 5u,
          "channel 5: F A C, F major (%u)", chord_root);
    listen_midi(4, 65, 0); listen_midi(4, 69, 0); listen_midi(4, 72, 0);

    /* LISTEN on a track: track 8 plays A C E, round and round: A minor, once it's clear */
    t8(R_STEPS, P_STEPS, 0); tracks[7].mute = 0;
    for (k = 0; k < 16; k++) tracks[7].note[k] = (uint8_t)(k % 3 == 0 ? 57 : k % 3 == 1 ? 60 : 64);
    slot_set(s, KIND_PI, 0, 10);                        /* TRACK 8 */
    btn(HB_BTN_PLAY); run_ms(1200, 0);
    CHECK(chord_root == 9u && chord_mask == (1u << 9 | 1u << 0 | 1u << 4), "LISTEN TRACK 8: A minor (%u %03x)", chord_root, chord_mask);
    for (k = 0; k < 16; k++) tracks[7].note[k] = (uint8_t)(k % 2 ? 62 : 65);   /* two notes: not clear, it stays */
    run_ms(1200, 0);
    CHECK(chord_root == 9u, "two notes only: not clear, A minor stays (%u)", chord_root);
    btn(HB_BTN_PLAY);

    /* BASSIST: the root of each chord (CHORDS, I V VI IV, a bar each), and a note leading into the next */
    clear_track(6); tracks[6].mute = 0;
    slot_add(6, KIND_RH); slot_type(6, KIND_RH, 0, R_EUCLID);
    slot_add(6, KIND_PI); slot_type(6, KIND_PI, 0, P_CHORDS);
    set.mood = 1;                                       /* C major: C G A F */
    t8(R_EUCLID, P_BASSIST, 0); tracks[7].mute = 0; tracks[7].dest = DEST_VOICE;
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 16);
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 0); slot_set(&tracks[7].pi[0], KIND_PI, 1, 0);
    btn(HB_BTN_PLAY);
    for (i = 0, bad = 0; i < 3u; i++) {
        uint32_t r;
        listen(7);
        r = hs[0].n ? hs[0].p[0] % 12u : 99u;
        for (st = 0; st < 16u; st++) bad += !hs[st].n || hs[st].p[0] % 12u != r;
        CHECK(r == 0u || r == 7u || r == 9u || r == 5u, "BASSIST ROOT: a bar of %u, the chord's root", r);
    }
    CHECK(!bad, "ROOT, no LEAD-IN: the root, every step (%u off)", bad);
    slot_set(&tracks[7].pi[0], KIND_PI, 1, 100);
    for (i = 0, bad = 0, n = 0; i < 4u; i++) {
        uint32_t r, nx;
        listen(7);
        r = hs[0].p[0] % 12u;
        nx = r == 0u ? 7u : r == 7u ? 9u : r == 9u ? 5u : 0u;
        n += hs[15].n && hs[15].p[0] % 12u == (nx + 11u) % 12u;
        bad += !hs[12].n || hs[12].p[0] % 12u != r;
    }
    CHECK(n >= 3u && !bad, "LEAD-IN 100%%: the last 16th a half step under the next chord's root (%u of 4; %u off)", n, bad);
    btn(HB_BTN_PLAY);

    /* COUNTER against track 7's line: sweet on the beat, no parallel fifths or octaves */
    clear_track(6); tracks[6].mute = 0;
    slot_add(6, KIND_RH); slot_add(6, KIND_PI);
    { static const uint8_t L7[16] = {60, 62, 64, 65, 67, 65, 64, 62, 60, 59, 57, 59, 60, 64, 62, 60};
      for (k = 0; k < 16; k++) tracks[6].note[k] = L7[k]; }
    t8(R_EUCLID, P_COUNTER, 0); tracks[7].mute = 0; tracks[7].dest = DEST_VOICE;
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 16);
    slot_set(&tracks[7].pi[0], KIND_PI, 0, 6);
    btn(HB_BTN_PLAY);
    listen(7); listen(7);
    btn(HB_BTN_PLAY);
    for (st = 0, bad = 0, n = 0; st < 16u; st++) {
        uint32_t o = disp[6][st].played, me = hs[st].n ? hs[st].p[0] : 0u, iv = me > o ? (me - o) % 12u : 99u;
        if (st % 4u == 0u) bad += !(iv == 0u || iv == 3u || iv == 4u || iv == 7u || iv == 8u || iv == 9u);
        if (st) {
            uint32_t o0 = disp[6][st - 1u].played, m0 = hs[st - 1u].n ? hs[st - 1u].p[0] : 0u, iv0 = m0 > o0 ? (m0 - o0) % 12u : 99u;
            if ((iv == 0u || iv == 7u) && iv == iv0 && o != o0 && ((me > m0) == (o > o0)) && me != m0) n++;
        }
    }
    CHECK(!bad && !n, "COUNTER: above, sweet on every beat (%u not), no parallel fifths or octaves (%u)", bad, n);

    /* MOTIF: A, A' (moved along the key), B (upside down), A again */
    t8(R_EUCLID, P_MOTIF, 0); tracks[7].mute = 0; tracks[7].dest = DEST_VOICE;
    slot_set(&tracks[7].rh[0], KIND_RH, 0, 16);
    btn(HB_BTN_PLAY);
    while (seq_pass(7) % 4u != 3u) run_ms(5, 0);
    listen(7); memcpy(a, hseq, 16);
    k = next_pass;
    listen_at(7, 1); memcpy(b, hseq, 16);
    CHECK(k % 4u == 1u && !memcmp(a, a + 4, 4) && b[0] == 64 && b[1] == 65 && a[0] == 60 && a[1] == 62 && a[2] == 64,
          "MOTIF: A plays the first four written (%u %u %u %u), A' two notes of the key up (%u %u %u %u)", a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3]);
    listen_at(7, 1);
    CHECK(hseq[0] == a[0] && hseq[1] < a[0] && hseq[2] < hseq[1], "B: upside down round its first note (%u %u %u)", hseq[0], hseq[1], hseq[2]);
    listen_at(7, 1);
    CHECK(!memcmp(hseq, a, 16), "then A again, as it was");
    btn(HB_BTN_PLAY);

    /* DUCK: track 8 softer where track 7 hits */
    clear_track(6); tracks[6].mute = 0;
    slot_add(6, KIND_RH); slot_type(6, KIND_RH, 0, R_EUCLID);   /* (4 of 16: the beats) */
    slot_add(6, KIND_PI);
    f = fx8(F_DUCK); tracks[7].mute = 0;
    slot_set(f, KIND_FX, 0, 6); slot_set(f, KIND_FX, 1, 100); slot_set(f, KIND_FX, 3, 1);
    for (k = 0; k < 16; k++) { tracks[7].note[k] = 60; tracks[7].vel[k] = 100; }
    for (k = 0; k < 16; k++) tracks[6].note[k] = REST;
    slot_set(&tracks[6].rh[0], KIND_RH, 0, 4);
    btn(HB_BTN_PLAY);
    listen(7);
    btn(HB_BTN_PLAY);
    for (st = 0, bad = 0; st < 16u; st++) bad += !hs[st].n || (st % 4u == 0u ? hs[st].v[0] > 10u : hs[st].v[0] < 90u);
    CHECK(!bad, "DUCK DEPTH 100%%: on track 7's beats, a whisper; between, as it was (%u off; %u %u)", bad, hs[0].v[0], hs[1].v[0]);

    /* GROOVE: 66%: each second 16th later */
    f = fx8(F_GROOVE); tracks[7].mute = 0;
    slot_set(f, KIND_FX, 0, 3);
    for (k = 0; k < 16; k++) tracks[7].note[k] = 60;
    btn(HB_BTN_PLAY);
    listen(7);
    btn(HB_BTN_PLAY);
    {
        double l1 = (double)hs[1].at[0] - hs[0].at[0], l2 = (double)hs[2].at[0] - hs[1].at[0];
        CHECK(hs[0].n && hs[1].n && hs[2].n && l1 > l2 * 1.6, "GROOVE 66%%: long, short (%.0f %.0f samples)", l1, l2);
    }
    memcpy(tracks, was, sizeof was);
    set = set0;
    clear_track(6); clear_track(7);
    free_keys();
    seq_preview();
}


static double hf_ratio(uint32_t a, uint32_t b)          /* how bright: the slope's loudness against the sound's */
{
    double d = 0.0, e = 0.0;
    uint32_t i;
    for (i = a + 1u; i < b; i++) { double x = (double)cap_l[i] - cap_l[i - 1u]; d += x * x; e += (double)cap_l[i] * cap_l[i]; }
    return e > 0.0 ? sqrt(d / e) : 0.0;
}
static double acorr(uint32_t a, uint32_t b, uint32_t lag)
{
    double c = 0.0, e = 0.0;
    uint32_t i;
    for (i = a; i + lag < b; i++) { c += (double)cap_l[i] * cap_l[i + lag]; e += (double)cap_l[i] * cap_l[i]; }
    return e > 0.0 ? c / e : 0.0;
}
static int cap_ok(uint32_t n) { uint32_t i; for (i = 0; i < n; i++) if (cap_l[i] != cap_l[i] || fabsf(cap_l[i]) >= 32767.0f) return 0; return 1; }
static void plock_test(void)                            /* OLDSCHOOL's step extras: locks, conditions, retrigs (track 5) */
{
    track_t *tr = &tracks[4];
    uint8_t lp[VLK], lv[VLK];
    uint32_t i, s, n, bus, p0;
    static track_t was0;
    static stepx_t sx0;
    clear_track(4); sx_clear(4);
    CHECK(lock_set(4, 3, A_CUTOFF, 20) == 0 && lock_val(4, 3, A_CUTOFF) == 20 && lock_any(4, 3) && !lock_any(4, 2), "LOCKS: set and read");
    for (i = 0; i < 7u; i++) lock_set(4, 3, 20u + i, 50);
    CHECK(lock_n(4, 3) == 8u && lock_set(4, 3, 40, 1) == -2, "LOCKS: a step takes 8 (%u)", lock_n(4, 3));
    lock_set(4, 3, A_CUTOFF, -1);
    CHECK(lock_n(4, 3) == 7u && lock_val(4, 3, A_CUTOFF) < 0, "LOCKS: one let go");
    sx_clear(4);
    for (s = 0; s < 16u; s++) for (i = 0; i < 8u; i++) lock_set(4, s, 20u + i, 1);
    CHECK(stx[4].nlk == NTLK && lock_set(4, 16, 20, 1) == -1, "LOCKS: a track takes %u", NTLK);
    sx_clear(4);
    for (s = 0; s < 16u; s++) tr->note[s] = 48;          /* removed, doubled, undone: the locks and conditions go with their steps */
    lock_set(4, 5, A_CUTOFF, 33); stx[4].cond[5] = CD_FIRST;
    { uint8_t gone[1] = {1}; seq_remove_steps(4, gone, 1); }
    CHECK(lock_val(4, 4, A_CUTOFF) == 33 && lock_val(4, 5, A_CUTOFF) < 0 && stx[4].cond[4] == CD_FIRST && !stx[4].cond[5], "LOCKS: step 2 removed, step 6's to 5");
    seq_keep(4); seq_twice(4);
    CHECK(track_len(4) == 30u && lock_val(4, 19, A_CUTOFF) == 33 && stx[4].cond[19] == CD_FIRST, "LOCKS: twice as long, copied after");
    seq_undo();
    CHECK(track_len(4) == 15u && lock_val(4, 19, A_CUTOFF) < 0 && lock_val(4, 4, A_CUTOFF) == 33, "LOCKS: undone with the track");
    stx[4].rtrig[2] = (uint8_t)(3u | 2u << 3); stx[4].rfade[2] = (uint8_t)(int8_t)-40; lock_set(4, 9, S_PAN, 10);
    CHECK(seq_save() == 0, "LOCKS: saved");
    sx_clear(4);
    CHECK(seq_load() == 0 && lock_val(4, 4, A_CUTOFF) == 33 && lock_val(4, 9, S_PAN) == 10 && stx[4].cond[4] == CD_FIRST
          && stx[4].rtrig[2] == (3u | 2u << 3) && (int8_t)stx[4].rfade[2] == -40 && stx[4].nlk == 2u, "LOCKS: loaded with the set");
    {                                                   /* a note of a step: its voice takes its locks; PAN the track's, held */
        sx_clear(4); clear_track(4);
        tr->dest = DEST_VOICE; set.ntracks = 8;
        lock_set(4, 6, A_CUTOFF, 11); lock_set(4, 6, S_PAN, 0); lock_set(4, 6, A_RES, 99);
        sx_ev_step = 6; voice_note(4, 60, 100, 4000, 0, 0, 0); sx_ev_step = 0xFFu;
        n = voice_trk_locks(4, lp, lv, &bus);
        CHECK(n == 3u && bus == 1u, "LOCKS: the voice takes the step's 3, PAN the track's (%u %u)", n, bus);
        sx_ev_step = 7; voice_note(4, 62, 100, 4000, 0, 0, 0); sx_ev_step = 0xFFu;
        n = voice_trk_locks(4, lp, lv, &bus);
        CHECK(n == 0u && bus == 0u, "LOCKS: the next step without: none, the track's PAN back (%u %u)", n, bus);
        voice_all_off(); run_ms(50, 0);
    }
    {                                                   /* conditions and retrigs, as they play */
        static const char *const W[4] = {"1:2", "NONE", "FIRST", "4 HITS"};
        uint32_t c1[2] = {0, 0}, c0 = 0, c3 = 0, c2 = 0, pass;
        sx_clear(4); clear_track(4);
        for (i = 0; i < 4u; i++) tr->note[i] = 60;
        tr->len = 4; tr->dest = DEST_VOICE; set.ntracks = 8;
        slot_add(4, KIND_RH); slot_type(4, KIND_RH, 0, R_STEPS); slot_add(4, KIND_PI); slot_type(4, KIND_PI, 0, P_STEPS);
        stx[4].cond[0] = CD_AB; stx[4].cond[2] = CD_FIRST; stx[4].rtrig[3] = (uint8_t)(3u | 4u << 3);
        seq_preview();
        for (pass = 0; pass < 4u; pass++) {
            uint32_t t0 = listen_at(4, pass != 0);
            (void)t0;
            c1[next_pass % 2u] += hs[0].n;              /* (next_pass: the pass after the one heard) */
            c0 += hs[1].n; c2 += hs[2].n; c3 += hs[3].n;
        }
        CHECK(c1[0] + c1[1] == 2u && (c1[0] == 0u || c1[1] == 0u), "TRIG: %s, every other pass (%u %u)", W[0], c1[0], c1[1]);
        CHECK(c0 == 4u, "TRIG: %s, every pass (%u)", W[1], c0);
        CHECK(c2 == 0u, "TRIG: %s, never after the first (%u)", W[2], c2);
        CHECK(c3 == 16u, "TRIG: RETRIG %s a pass (%u in 4)", W[3], c3);
        btn(HB_BTN_PLAY); run_ms(50, 0);
        if (running) { btn(HB_BTN_PLAY); run_ms(50, 0); }
    }
    sx_clear(4); clear_track(4);
    {                                                   /* the panel: a step held in SEQ, ENV, a knob: locked */
        uint32_t want;
        was0 = tracks[0]; sx0 = stx[0];
        sx_clear(0);
        for (s = 0; s < 16u; s++) tracks[0].note[s] = s % 2u ? REST : 48;
        home(); ui_forget(); btn(HB_BTN_SEQ);
        key(WK[2], 1); run_ms(20, 0);                   /* (step 3 held) */
        press(HB_BTN_ENV);
        CHECK(ui_where() >> 8 == 5u, "LOCKS: ENV, the step still held (%x)", ui_where());
        p0 = tracks[0].snd[S_LEVEL];
        enc(HB_ENC_KNOB1, 5); enc(HB_ENC_KNOB2, 7);
        n = lock_n(0, 2);
        want = tracks[0].note[2];
        CHECK(n >= 1u && tracks[0].snd[S_LEVEL] == p0, "LOCKS: ENV's knobs locked for step 3 (%u), the track's own kept", n);
        shot("lk-env-held");
        key(WK[2], 0); run_ms(20, 0);
        CHECK(tracks[0].note[2] == want && want <= 127u, "LOCKS: let go, the step's note stays");
        down(HB_BTN_SEL); press(HB_BTN_OCT_UP); up(HB_BTN_SEL);
        CHECK(lock_n(0, 2) == 0u, "LOCKS: SEL + OCT+: as before");
        down(HB_BTN_SEL); press(HB_BTN_OCT_UP); up(HB_BTN_SEL);
        CHECK(lock_n(0, 2) == n, "LOCKS: and again: back (%u)", lock_n(0, 2));
        home(); ui_forget(); btn(HB_BTN_SEQ);
        for (i = 0; i < 3u; i++) enc(HB_ENC_SELECT, 1);   /* (LOCKS) */
        CHECK(ui_where() == (1u << 8 | 3u), "LOCKS: SEQ's 4th page (%x)", ui_where());
        key(WK[2], 1); run_ms(20, 0);
        shot("lk-seq-locks");
        enc(HB_ENC_KNOB4, 1);
        key(WK[2], 0); run_ms(20, 0);
        CHECK(lock_n(0, 2) == 0u && tracks[0].note[2] == want, "LOCKS: CLEAR, the step's every lock");
        home(); ui_forget(); btn(HB_BTN_SEQ);
        for (i = 0; i < 2u; i++) enc(HB_ENC_SELECT, 1);   /* (TRIG) */
        key(WK[4], 1); run_ms(20, 0);
        enc(HB_ENC_KNOB1, 9); enc(HB_ENC_KNOB2, 3);
        key(WK[4], 0); run_ms(20, 0);
        CHECK(stx[0].cond[4] == CD_AB && (stx[0].rtrig[4] & 7u) == 3u, "TRIG: CONDITION 1:2, COUNT 4 (%u %u)", stx[0].cond[4], stx[0].rtrig[4]);
        tracks[0] = was0; stx[0] = sx0; seq_preview(); home();
    }
}
static void wr_seq(uint32_t page)                        /* (SEQ on track 1, at a page) */
{
    uint32_t i;
    home(); ui_forget(); btn(HB_BTN_SEQ);
    for (i = 0; i < page; i++) enc(HB_ENC_SELECT, 1);
}
static void seqwrite_test(void)                         /* SEQ > WRITE: steps from a track's settings and a seed */
{
    track_t *tr = &tracks[5];
    uint8_t keep[MAXSTEP];
    uint32_t s, a, b, n = 0, pcs, i, lo, hi;
    clear_track(5); trk_lock[5] = KY_KEY;
    for (i = 0; i < WR_N; i++) wr_raw[5][i] = 0;
    CHECK(wr_get(5, WR_DENS) == 50u && wr_get(5, WR_LEN) == 8u && wr_get(5, WR_SCALE) == 0u && wr_get(5, WR_REP) == 0u,
          "WRITE: as new, 50%%, 8/16, THE KEY, no repeat");
    wr_set(5, WR_DENS, 40);
    a = seq_write(5, 1234u);
    memcpy(keep, tr->note, MAXSTEP);
    b = seq_write(5, 1234u);
    CHECK(a == b && !memcmp(keep, tr->note, MAXSTEP) && a == seq_write_sum(5), "WRITE: the same seed, the same steps");
    for (s = 0; s < 16u; s++) n += tr->note[s] <= 127u;
    CHECK(n == 6u, "WRITE: DENSITY 40%% of 16 steps: 6 notes (%u)", n);
    CHECK(tr->rh[0].type == R_STEPS && tr->pi[0].type == P_STEPS, "WRITE: STEPS added to the stacks that had none");
    pcs = lock_pcs(5); if (!pcs || pcs == 1u) pcs = pcs_of(key_now, mood_now);
    lo = wr_get(5, WR_LOW); hi = lo + 12u * wr_get(5, WR_RANGE);
    for (s = 0; s < 16u; s++) if (tr->note[s] <= 127u)
        CHECK(pcs >> (tr->note[s] % 12u) & 1u && tr->note[s] >= lo && tr->note[s] <= hi, "WRITE: step %u in the key, low to range (%u)", s + 1u, tr->note[s]);
    wr_set(5, WR_DENS, 75); seq_write(5, 1234u);
    for (s = 0, n = 0; s < 16u; s++) { n += tr->note[s] <= 127u; if (keep[s] <= 127u) CHECK(tr->note[s] == keep[s], "WRITE: DENSITY up keeps step %u (%u, was %u)", s + 1u, tr->note[s], keep[s]); }
    CHECK(n == 12u, "WRITE: DENSITY 75%%: 12 notes (%u)", n);
    wr_set(5, WR_RHY, RY_EVEN); wr_set(5, WR_DENS, 25); seq_write(5, 77u);
    for (s = 0; s < 16u; s++) CHECK((tr->note[s] <= 127u) == (s % 4u == 0u), "WRITE: EVEN, 4 of 16 on the beats (step %u)", s + 1u);
    wr_set(5, WR_RHY, RY_FREE); wr_set(5, WR_DENS, 100); wr_set(5, WR_SHAPE, SH_ONE); seq_write(5, 5u);
    for (s = 1; s < 16u; s++) CHECK(tr->note[s] == tr->note[0] && tr->note[0] <= 127u, "WRITE: ONE NOTE");
    wr_set(5, WR_SHAPE, SH_RISE); wr_set(5, WR_RANGE, 2); seq_write(5, 5u);
    CHECK(tr->note[15] > tr->note[0] + 12u, "WRITE: RISE climbs (%u to %u)", tr->note[0], tr->note[15]);
    wr_set(5, WR_SHAPE, SH_LEAPS); wr_set(5, WR_DENS, 60); wr_set(5, WR_REP, 3); wr_set(5, WR_VARY, 0); tr->len = 32; seq_write(5, 99u);
    for (s = 4; s < 32u; s++) CHECK(tr->note[s] == tr->note[s % 4u] && tr->vel[s] == tr->vel[s % 4u], "WRITE: REPEAT 4, VARY 0: step %u as %u", s + 1u, s % 4u + 1u);
    wr_set(5, WR_VARY, 100); seq_write(5, 99u);
    for (s = 4, n = 0; s < 32u; s++) n += tr->note[s] != tr->note[s % 4u];
    CHECK(n > 4u, "WRITE: VARY 100%%, the repeats their own (%u differ)", n);
    wr_set(5, WR_LEN, (int32_t)WLEN_MIXED); wr_set(5, WR_ACC, 100); wr_set(5, WR_SLIDE, 0); wr_set(5, WR_REP, 0); seq_write(5, 3u);
    for (s = 0, n = 0; s < 32u; s++) if (tr->note[s] <= 127u) { CHECK(tr->flags[s] == ST_ACCENT && tr->gate[s] >= 2u && tr->gate[s] <= 16u, "WRITE: ACCENTS 100%%, MIXED lengths (step %u)", s + 1u); n |= 1u << (tr->gate[s] & 15u); }
    CHECK(__builtin_popcount(n) > 3, "WRITE: MIXED: lengths of their own");
    for (i = 0; i <= 2u; i++) { wr_set(5, WR_SCALE, (int32_t)(i * 7u)); CHECK(wr_get(5, WR_SCALE) == i * 7u, "WRITE: SCALE set"); }
    wr_set(5, WR_SCALE, 999); CHECK(wr_get(5, WR_SCALE) == NSCALE, "WRITE: SCALE clamped");
    wr_set(5, WR_LOW, 31); wr_set(5, WR_SHAPE, SH_ARCH); tr->len = 16;
    CHECK(seq_save() == 0, "WRITE: saved");
    wr_set(5, WR_SHAPE, SH_WALK); wr_set(5, WR_LOW, 90); wr_raw[2][WR_DENS] = 30;
    CHECK(seq_load() == 0 && wr_get(5, WR_SHAPE) == SH_ARCH && wr_get(5, WR_LOW) == 31u && wr_get(5, WR_LEN) == WLEN_MIXED
          && wr_get(5, WR_SCALE) == NSCALE && wr_get(5, WR_RANGE) == 2u && wr_raw[2][WR_DENS] == 0u, "WRITE: loaded, each track's own");
    {                                                   /* the panel: SEQ > WRITE, PRESETS right and left, a knob, SEL + SEQ */
        static track_t was;
        uint8_t w1[MAXSTEP], w2[MAXSTEP];
        uint32_t len0;
        was = tracks[0];                                /* (track 1 as it was, for the tests after) */
        set.ntracks = 8; for (i = 0; i < WR_N; i++) wr_raw[0][i] = 0;
        wr_seq(6);
        CHECK(ui_where() == (1u << 8 | 6u), "WRITE: SEQ's 7th page (%x)", ui_where());
        memcpy(w1, tracks[0].note, MAXSTEP);
        enc(HB_ENC_PRESETS, 1); memcpy(w2, tracks[0].note, MAXSTEP);
        CHECK(memcmp(w1, w2, MAXSTEP) != 0, "WRITE: PRESETS right writes");
        enc(HB_ENC_PRESETS, 1);
        CHECK(memcmp(w2, tracks[0].note, MAXSTEP) != 0, "WRITE: and again, another");
        enc(HB_ENC_PRESETS, -1);
        CHECK(!memcmp(w2, tracks[0].note, MAXSTEP), "WRITE: PRESETS left: back to the first");
        turn(HB_ENC_KNOB2, 20);                         /* DENSITY up: rewritten, the first's notes kept */
        for (s = 0, n = 0; s < 16u; s++) { n += tracks[0].note[s] <= 127u; if (w2[s] <= 127u) CHECK(tracks[0].note[s] == w2[s], "WRITE: the knob rewrites, keeps step %u", s + 1u); }
        CHECK(n > 8u && wr_get(0, WR_DENS) == 70u, "WRITE: DENSITY 70%%: more notes (%u)", n);
        len0 = track_len(0);
        turn(HB_ENC_KNOB1, 16);
        for (s = len0, n = 0; s < len0 + 16u; s++) n += tracks[0].note[s] <= 127u;
        CHECK(track_len(0) == len0 + 16u && n > 4u, "WRITE: STEPS longer, written on (%u notes)", n);
        tracks[0].note[0] = 30;                         /* a hand since: the knobs wait */
        memcpy(w1, tracks[0].note, MAXSTEP);
        turn(HB_ENC_KNOB2, -5);
        CHECK(!memcmp(w1, tracks[0].note, MAXSTEP) && wr_get(0, WR_DENS) == 65u, "WRITE: changed by hand since, the knob only sets");
        press(HB_BTN_SEQ);                              /* (back to the first page) */
        while ((ui_where() & 255u) != 0u) press(HB_BTN_SEQ);
        down(HB_BTN_SEL); press(HB_BTN_SEQ); up(HB_BTN_SEL);
        CHECK((ui_where() & 255u) == 0u && memcmp(w1, tracks[0].note, MAXSTEP) != 0, "WRITE: SEL + SEQ writes from STEP");
        down(HB_BTN_SEL); press(HB_BTN_OCT_UP); up(HB_BTN_SEL);
        CHECK(!memcmp(w1, tracks[0].note, MAXSTEP), "WRITE: SEL + OCT+: the steps from before it");
        tracks[0] = was; seq_preview(); home();
    }
}
static void engines_test(void)                          /* the new engines, filters, RING and FM */
{
    static track_t was[NTRACK];
    uint8_t *q = tracks[7].snd;
    uint32_t k, n, bad, best = 0;
    double a0, a1, b0, b1, c;
    memcpy(was, tracks, sizeof was);
    if (running) btn(HB_BTN_PLAY);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = k != 7u;
#define ESET(e) do { sound_engine(q, e); q[S_PRESET] = 0; q[S_REVERB] = q[S_DELAY] = q[S_CHORUS] = 0; q[S_LEVEL] = 100; q[S_PAN] = 64; \
                     q[S_DRIFT] = q[S_TAPE] = 0; hush(); } while (0)

    /* RING and FM: at 0 the pair as ever; up, OSC 2 on OSC 1 */
    ESET(E_ANALOG); q[A_WAVE1] = 3; q[A_WAVE2] = 3; q[A_TUNE2] = 71; q[A_MIX] = 0; q[A_CUTOFF] = 127; q[A_FENV] = 64;
    n = note_cap(57, 700, 600); a0 = freq_est(cap_l, 4410, n); b0 = hf_ratio(4410, n);
    hush(); q[A_RING] = 127; n = note_cap(57, 700, 600); a1 = freq_est(cap_l, 4410, n);
    CHECK(fabs(a0 - 220.0) < 4.0 && fabs(a1 - a0) > 20.0 && cap_ok(n), "RING: OSC 1 times OSC 2, not OSC 1 (%.0f Hz, then %.0f)", a0, a1);
    hush(); q[A_RING] = 0; q[A_FM] = 90; n = note_cap(57, 700, 600); b1 = hf_ratio(4410, n);
    CHECK(b1 > b0 * 1.8 && cap_ok(n), "FM: OSC 2 moves OSC 1, brighter (%.3f, then %.3f)", b0, b1);
    hush(); q[A_FM] = 0; q[A_FMENV] = 127; q[A_FS] = 127; n = note_cap(57, 700, 600); b1 = hf_ratio(4410, n);
    CHECK(b1 > b0 * 1.8, "FM ENV: the filter's envelope opens it (%.3f)", b1);

    /* the filters: LADDER, COMB, NOTCH play; COMB rings at the cutoff's pitch */
    ESET(E_ANALOG); q[A_MIX] = 0; q[A_FENV] = 64; q[A_KEY] = 0; q[A_CUTOFF] = 70; q[A_RES] = 90;
    for (k = FT_LADDER, bad = 0; k < FT_N; k++) {
        q[A_FTYPE] = (uint8_t)k; hush(); n = note_cap(45, 700, 600);
        if (!cap_ok(n) || rms(cap_l, 4410, n) < 300.0) { bad++; printf("  filter %u: %.0f\n", k, rms(cap_l, 4410, n)); }
    }
    CHECK(!bad, "LADDER, COMB, NOTCH: each plays, none breaks");
    q[A_FTYPE] = FT_COMB; q[A_WAVE1] = 3; q[A_NOISE] = 127; q[A_CUTOFF] = 65; q[A_RES] = 127;   /* (444 Hz: 99 samples) */
    hush(); n = note_cap(24, 900, 800);
    for (k = n - 1u; k > 8820u; k--) cap_l[k] -= cap_l[k - 1u];   /* (its slope: the low OSC 1 out of the way) */
    for (k = 90, c = -1.0; k < 110u; k++) if (acorr(8820, n, k) > c) { c = acorr(8820, n, k); best = k; }
    CHECK(best >= 97u && best <= 101u && c > 0.3 && acorr(8820, n, best / 2u) < c * 0.5, "COMB: noise rings at the cutoff (every %u samples, %.2f; %.2f half way)", best, c,
          acorr(8820, n, best / 2u));

    /* PHASE DISTORTION: AMOUNT 0 a sine, bent brighter; every wave plays; SWEEP bends it with the filter's envelope */
    ESET(E_PHASE); q[A_MIX] = 0; q[P_SWEEP] = 0; q[P_AMT1] = 0; q[A_CUTOFF] = 127; q[A_FENV] = 64; q[A_SUB] = 0; q[A_NOISE] = 0; q[A_FS] = 127;
    n = note_cap(57, 700, 600); b0 = hf_ratio(4410, n); a0 = freq_est(cap_l, 4410, n);
    hush(); q[P_AMT1] = 127; n = note_cap(57, 700, 600); b1 = hf_ratio(4410, n);
    CHECK(fabs(a0 - 220.0) < 4.0 && b1 > b0 * 2.5, "PHASE: a sine (%.0f Hz), bent all the way brighter (%.3f, then %.3f)", a0, b0, b1);
    for (k = 0, bad = 0; k < PW_N; k++) {
        q[P_WAVE1] = (uint8_t)k; q[P_AMT1] = 64; hush(); n = note_cap(57, 500, 400);
        if (!cap_ok(n) || rms(cap_l, 2205, n) < 300.0) bad++;
    }
    CHECK(!bad, "PHASE: its eight waves each play");
    q[P_WAVE1] = PW_SAW; q[P_AMT1] = 0; q[P_SWEEP] = 127; hush(); n = note_cap(57, 700, 600); b1 = hf_ratio(4410, n);
    CHECK(b1 > b0 * 2.5, "SWEEP: the filter's envelope bends it (%.3f)", b1);

    /* WEST COAST: struck it rings out, the voice free; held it holds; FOLD brighter */
    ESET(E_WEST);
    n = note_cap(57, 100, 4000); a0 = rms(cap_l, 2205, 13230); a1 = rms(cap_l, n - 22050, n);
    CHECK(a0 > 300.0 && a1 < a0 * 0.01 && voice_n_sounding(0) == 0 && cap_ok(n), "WEST COAST PING: struck, rings out, the voice free (%.0f, then %.0f)", a0, a1);
    q[WC_MODE] = WM_HELD; q[A_AS] = 127; q[A_AD] = 40; hush();
    n = note_cap(57, 1600, 1500); a0 = rms(cap_l, 13230, 30870); a1 = rms(cap_l, 44100, 61740);
    CHECK(a1 > a0 * 0.7 && a1 < a0 * 1.4, "HELD: it holds while the key does (%.0f, %.0f)", a0, a1);
    q[WC_FOLD] = 0; q[WC_FOLDENV] = 0; q[WC_FM] = 0; q[WC_FMENV] = 0; hush(); n = note_cap(57, 700, 600); b0 = hf_ratio(4410, n);
    q[WC_FOLD] = 127; hush(); n = note_cap(57, 700, 600); b1 = hf_ratio(4410, n);
    CHECK(b1 > b0 * 2.0, "FOLD: folded, brighter (%.3f, then %.3f)", b0, b1);

    /* ORGAN: the drawbars' pitches; the rotary's stereo; percussion; a drawbar never past 8 */
    ESET(E_ORGAN); q[OR_SPEED] = OS_OFF; q[OR_VIB] = OV_OFF; q[OR_CLICK] = 0;
    for (k = 0; k < 9u; k++) q[OR_BAR + k] = 0;
    q[OR_BAR + 2] = 8; n = note_cap(57, 700, 600); a0 = freq_est(cap_l, 4410, n); b0 = side_ratio(4410, n);
    q[OR_BAR + 2] = 0; q[OR_BAR + 0] = 8; hush(); n = note_cap(57, 700, 600); a1 = freq_est(cap_l, 4410, n);
    CHECK(fabs(a0 - 220.0) < 4.0 && fabs(a1 - 110.0) < 3.0, "ORGAN: 8' the note (%.1f Hz), 16' an octave down (%.1f)", a0, a1);
    q[OR_BAR + 2] = 8; q[OR_SPEED] = OS_FAST; q[OR_WIDTH] = 127; q[OR_DEPTH] = 127; hush(); n = note_cap(57, 1500, 1400); b1 = side_ratio(22050, n);
    CHECK(b0 < 0.01 && b1 > 0.05, "ROTARY: off, the middle; FAST, left and right (%.3f, then %.3f)", b0, b1);
    q[OR_SPEED] = OS_OFF; q[OR_PERC] = OP_OFF; hush(); n = note_cap(57, 700, 600); a0 = rms(cap_l, 0, 2205);
    q[OR_PERC] = OP_THIRD; q[OR_PLEVEL] = 127; hush(); n = note_cap(57, 700, 600); a1 = rms(cap_l, 0, 2205);
    CHECK(a1 > a0 * 1.2, "PERCUSSION: struck at the start (%.0f, then %.0f)", a0, a1);
    q[OR_PERC] = OP_OFF; q[OR_BAR + 2] = 127; hush(); n = note_cap(57, 700, 600); a1 = rms(cap_l, 4410, n);
    q[OR_BAR + 2] = 8; hush(); n = note_cap(57, 700, 600); a0 = rms(cap_l, 4410, n);
    CHECK(fabs(a1 - a0) < a0 * 0.02, "a drawbar at 127 (a CC): as at 8 (%.0f, %.0f)", a0, a1);

    /* ENV: their pages; the factory's 80th sound on: PRESET 128 and up */
    home(); enc(HB_ENC_ALGORITHM, 7); sound_engine(q, E_ORGAN); ui_forget(); btn(HB_BTN_ENV); enc(HB_ENC_SELECT, 40);
    CHECK(ui_where() == (5u << 8 | 11u), "ORGAN: 12 pages (%u)", ui_where() & 255u);
    sound_engine(q, E_PHASE); ui_forget(); btn(HB_BTN_SEQ); btn(HB_BTN_ENV); enc(HB_ENC_SELECT, 40);
    CHECK(ui_where() == (5u << 8 | 13u), "PHASE DISTORTION: 14 pages (%u)", ui_where() & 255u);
    enc(HB_ENC_ALGORITHM, -7); home();
    k = sound_preset_of("TONEWHEEL");
    sound_preset(q, k);
    CHECK(k >= 79u && q[S_PRESET] >= 128u && preset_idx(q[S_PRESET]) == k && sound_valid(q[S_PRESET]) && q[S_ENGINE] == E_ORGAN,
          "TONEWHEEL: the factory's %uth, its PRESET %u, found again", k + 1u, q[S_PRESET]);
    {                                                   /* (a PRESET past 127: a set keeps it, and a slot of yours takes it) */
        uint32_t s0 = 0, pv = q[S_PRESET];
        CHECK(seq_save() == 0 && seq_load() == 0 && tracks[7].snd[S_PRESET] == pv, "a set with it saved and loaded, PRESET %u kept", pv);
        while (s0 < NMINE && mine_used(s0)) s0++;
        CHECK(s0 < NMINE && mine_save(s0, q, 0, 0) == 0 && mine_used(s0) && mine_from(s0) == k + 1u, "and saved as one of yours, from TONEWHEEL");
        if (s0 < NMINE) mine_clear(s0);
    }
#undef ESET
    hush();
    memcpy(tracks, was, sizeof was);
    seq_preview();
}

static void dice_morph_test(void)
{
    static track_t was[NTRACK];
    uint8_t *q = tracks[7].snd, before[NS], live[NS], o2[NS], h2;
    uint32_t i, k, n, bad, f = 0, s0;
    double a;
    hush();
    if (running) btn(HB_BTN_PLAY);
    memcpy(was, tracks, sizeof was);
    for (k = 0; k < NTRACK; k++) tracks[k].mute = 1;
    sound_preset(q, sound_preset_of("PAD")); q[S_REVERB] = q[S_DELAY] = q[S_CHORUS] = 0;
    other_how[7] = OH_NONE;
    home(); enc(HB_ENC_ALGORITHM, -7); enc(HB_ENC_ALGORITHM, 7);
    btn(HB_BTN_ENV); enc(HB_ENC_SELECT, 5);             /* FILTER */
    down(HB_BTN_SEL); run_ms(300, 0); shot("env-sel-dice"); up(HB_BTN_SEL);
    memcpy(before, q, NS);
    roll(1);
    for (i = 0, bad = 0, n = 0; i < NS; i++) if (q[i] != before[i]) { n++; if (i != A_FTYPE && i != A_CUTOFF && i != A_RES && i != A_FENV) bad++; }
    CHECK(n >= 1 && !bad, "DICE on FILTER: only the filter's knobs (%u, %u others)", n, bad);
    CHECK(q[A_CUTOFF] >= 50 && q[A_CUTOFF] <= 115 && q[A_FTYPE] <= 1, "within its limits: never shut, low-pass (%u)", q[A_CUTOFF]);
    roll(1); roll(1); roll(1);
    memcpy(o2, q, NS);
    roll(-1); roll(-1); roll(-1);
    CHECK(differ(q, before, 0) && !differ(q, before, 0) == 0, "back three: the first roll");
    roll(-1);
    CHECK(!differ(q, before, &f), "back once more: as it was (%u)", f);
    roll(-1);
    CHECK(!differ(q, before, 0), "and no further");
    roll(1);
    CHECK(differ(q, before, 0) && differ(q, o2, 0), "right again: a new roll");
    q[A_RES] = 3;                                       /* edited by hand: that's where it goes back to now */
    memcpy(o2, q, NS);
    roll(1); roll(-1);
    CHECK(!differ(q, o2, 0), "edited, rolled, back: as edited");

    /* SOUND: the whole patch, the engine, level, pan, pitch and sends kept; every roll plays */
    for (k = 0, bad = 0; k < 12u; k++) {
        static const char *const E[3] = {"PAD", "BOWL", "WIND"};
        sound_preset(q, sound_preset_of(E[k / 4u])); q[S_REVERB] = q[S_DELAY] = q[S_CHORUS] = 0; q[S_LEVEL] = 100; q[S_PAN] = 64;
        btn(HB_BTN_SEQ); btn(HB_BTN_ENV);              /* (SOUND, a new place) */
        memcpy(before, q, NS);
        roll(1);
        if (q[S_ENGINE] != before[S_ENGINE] || q[S_LEVEL] != 100 || q[S_PAN] != 64 || q[S_TUNE] != before[S_TUNE]
            || q[S_DELAY] || q[S_REVERB] || q[S_CHORUS] || differ(q, before, 0) < 6u) bad |= 1u;
        hush();
        n = note_cap(48, 700, 700);
        a = rms(cap_l, 2205, n);
        for (i = 0; i < n; i++) if (cap_l[i] != cap_l[i] || fabs(cap_l[i]) >= 32767.0) { if (!(bad & 2u)) { uint32_t j; printf("  loud roll: %s %u:", E[k / 4u], k); for (j = 16; j < NS; j++) printf(" %u", q[j]); printf("\n"); } bad |= 2u; }
        if (a < 15.0) { bad |= 4u; printf("  quiet roll: %s %u %.1f\n", E[k / 4u], k, a); }
    }
    CHECK(!bad, "DICE on SOUND: 12 rolls of 3 engines, each a whole new patch that plays, its engine, level, pan, pitch and sends kept (%u)", bad);
    hush();

    /* MORPH: an OTHER picked, taken, rolled; the knob blends (a list halfway); kept with the set and in your slots */
    sound_preset(q, sound_preset_of("PAD")); q[S_REVERB] = q[S_DELAY] = q[S_CHORUS] = 0;
    btn(HB_BTN_SEQ); btn(HB_BTN_ENV); enc(HB_ENC_SELECT, 30);
    CHECK(ui_where() == (5u << 8 | 13u), "ENV, the last page: MORPH (%u)", ui_where() & 255u);
    enc(HB_ENC_PRESETS, 1);
    CHECK(other_how[7] == OH_PICKED && other_snd[7][S_ENGINE] == E_ANALOG && q[S_PRESET] == sound_preset_of("PAD") + 1u,
          "PRESETS on MORPH: an OTHER of the same engine, the sound as it was (%s)", sound_preset_name(preset_idx(other_snd[7][S_PRESET])));
    for (i = 0; i < 40u && other_snd[7][S_PRESET] != sound_preset_of("ACID") + 1u; i++) enc(HB_ENC_PRESETS, 1);
    for (i = 0, bad = 0; i < 40u; i++) { enc(HB_ENC_PRESETS, 1); if (other_snd[7][S_ENGINE] != E_ANALOG) bad = 1; }
    CHECK(!bad, "and only ANALOG ones");
    for (i = 0; i < 40u && other_snd[7][S_PRESET] != sound_preset_of("ACID") + 1u; i++) enc(HB_ENC_PRESETS, 1);
    voice_live_all(7, live);
    CHECK(!differ(live, q, 0), "MORPH 0: the sound itself");
    enc(HB_ENC_KNOB1, 127);
    voice_live_all(7, live);
    CHECK(q[S_MORPH] == 127 && live[A_CUTOFF] == other_snd[7][A_CUTOFF] && live[A_RES] == other_snd[7][A_RES] && live[A_WAVE1] == other_snd[7][A_WAVE1]
          && live[S_PRESET] == q[S_PRESET], "MORPH all the way: the OTHER (%u %u)", live[A_CUTOFF], other_snd[7][A_CUTOFF]);
    enc(HB_ENC_KNOB1, -64);
    voice_live_all(7, live);
    CHECK(abs((int)live[A_CUTOFF] - ((int)q[A_CUTOFF] + ((int)other_snd[7][A_CUTOFF] - (int)q[A_CUTOFF]) * 63 / 127)) <= 1
          && live[A_FTYPE] == q[A_FTYPE] && live[A_WAVE2] == q[A_WAVE2], "MORPH halfway, just under: between; the lists still this one's");
    enc(HB_ENC_KNOB1, 1);
    voice_live_all(7, live);
    CHECK(live[A_WAVE2] == other_snd[7][A_WAVE2] && live[A_FTYPE] == other_snd[7][A_FTYPE], "at half: the lists switch");
    hush();
    q[S_MORPH] = 0; n = note_cap(45, 800, 600); a = rms(cap_l, 4410, n);
    hush();
    q[S_MORPH] = 127; n = note_cap(45, 800, 600);
    {
        double d = 0.0, b2 = rms(cap_l, 4410, n);
        CHECK(fabs(b2 - a) > 0.05 * a, "and it sounds so (%.0f, %.0f)", a, b2);
        (void)d;
    }
    hush();
    enc(HB_ENC_KNOB1, -127); enc(HB_ENC_KNOB1, 80);
    shot("env-morph");
    down(HB_BTN_SEL); btn(HB_BTN_ENV); up(HB_BTN_SEL);
    CHECK(other_how[7] == OH_TAKEN && other_snd[7][A_CUTOFF] == q[A_CUTOFF] && other_snd[7][S_MORPH] == 0 && (ui_where() & 255u) == 13u,
          "SEL + ENV on MORPH: the OTHER is this sound, taken (still on MORPH)");
    memcpy(before, other_snd[7], NS);
    roll(1);
    n = differ(other_snd[7], before, 0);
    CHECK(other_how[7] == OH_ROLLED && other_snd[7][S_ENGINE] == E_ANALOG && n >= 3u && n <= 30u && !differ(q, q, 0),
          "SEL + PRESETS on MORPH: the OTHER rolled, a relative (%u knobs)", n);
    roll(-1);
    CHECK(!differ(other_snd[7], before, 0), "and back");
    roll(1);
    memcpy(before, other_snd[7], NS); h2 = other_how[7];
    seq_save();
    other_how[7] = OH_NONE; memset(other_snd[7], 0, NS);
    CHECK(seq_load() == 0 && other_how[7] == h2 && !differ(other_snd[7], before, 0), "kept with the set");
    down(HB_BTN_SAVE); run_ms(800, 0); up(HB_BTN_SAVE);
    s0 = 0; while (s0 < NMINE && mine_used(s0)) s0++;
    btn(HB_BTN_SAVE);
    CHECK(mine_used(s0) && mine_other(s0, o2, &h2) == 0 && !differ(o2, before, 0), "and in your slot %u with the sound", s0 + 1u);
    other_how[7] = OH_NONE;
    sound_preset(q, sound_preset_of("BASS"));
    btn(HB_BTN_SEQ); btn(HB_BTN_ENV); enc(HB_ENC_PRESETS, 1);
    for (i = 0; i < 300u && q[S_PRESET] != 64u + s0; i++) turn(HB_ENC_PRESETS, 1);
    btn(HB_BTN_EDIT);
    CHECK(q[S_PRESET] == 64u + s0 && other_how[7] == OH_ROLLED && !differ(other_snd[7], before, 0), "PRESETS to it: its OTHER comes too");
    mine_clear(s0);
    sound_preset(q, sound_preset_of("E.PIANO")); q[S_MORPH] = 127;
    voice_live_all(7, live);
    CHECK(!differ(live, q, 0), "another engine than the OTHER's: no MORPH");

    memcpy(tracks, was, sizeof was);
    for (k = 0; k < NTRACK; k++) other_how[k] = OH_NONE;
    home(); enc(HB_ENC_ALGORITHM, -7);
    seq_preview();
    hush();
}


/* ---- OSS_BENCH: the render's time, block by block (256 frames, as the FM-1's), for heavy sets ---- */
static double now_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec * 1e6 + (double)ts.tv_nsec / 1e3; }
static void bench_run(const char *name, double secs)
{
    static int32_t buf[256u * 2u];
    uint32_t nb = (uint32_t)(secs * 44100.0 / 256.0), i;
    double sum = 0, worst = 0;
    if (!running) { M.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0); M.ui(HB_EV_BTN_UP | HB_BTN_PLAY, 0); }
    for (i = 0; i < 40u; i++) { memset(buf, 0, sizeof buf); M.render(buf, 256u); sim_ms += 256.0 * 1000.0 / 44100.0; }
    for (i = 0; i < nb; i++) {
        double t, d;
        memset(buf, 0, sizeof buf);
        t = now_us(); M.render(buf, 256u); d = now_us() - t;
        sum += d; if (d > worst) worst = d;
        if (getenv("OSS_SPIKES") && i > 2u && d > 3.0 * sum / (i + 1u)) printf("  spike block %u (%.1f ms in): %.0f us\n", i, i * 5.805, d);
        sim_ms += 256.0 * 1000.0 / 44100.0;
        if (i % 8u == 0u) M.draw(0);
    }
    printf("%-34s avg %7.1f us  worst %7.1f us\n", name, sum / nb, worst);
    M.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0); M.ui(HB_EV_BTN_UP | HB_BTN_PLAY, 0);
    for (i = 0; i < 20u; i++) { memset(buf, 0, sizeof buf); M.render(buf, 256u); sim_ms += 5.8; }
}
static void bench_kit(uint32_t lanes_n, const uint8_t *fx, uint32_t nfx, uint32_t ratchet)
{
    uint32_t t, l, k;
    for (t = 0; t < NTRACK; t++) clear_track(t);
    kit_load(0, 0);
    tracks[0].dest = DEST_VOICE; set.ntracks = 8;
    for (l = 0; l < NLANE; l++) {
        for (k = 0; k < 16u; k++) { lanes[l].note[k] = l < lanes_n ? 48u : REST; lanes[l].vel[k] = 100u; lanes[l].gate[k] = 4u; }
        for (k = 0; k < NFX; k++) slot_type(NTRACK + l, KIND_FX, k, 0);
        for (k = 1; k < NRH; k++) slot_type(NTRACK + l, KIND_RH, k, 0);
        for (k = 0; k < NPI; k++) slot_type(NTRACK + l, KIND_PI, k, 0);
    }
    for (l = 0; l < lanes_n; l++)
        for (k = 0; k < nfx; k++) {
            int j = slot_add(NTRACK + l, KIND_FX);
            if (j < 0) { printf("(lane %u: no slot for FX %u)\n", l + 1u, k + 1u); continue; }
            slot_type(NTRACK + l, KIND_FX, (uint32_t)j, fx[k]);
            if (fx[k] == F_RATCHET) { slot_set(slot_of(NTRACK + l, KIND_FX, (uint32_t)j), KIND_FX, 0, ratchet); slot_set(slot_of(NTRACK + l, KIND_FX, (uint32_t)j), KIND_FX, 1, 100); }
        }
    seq_preview();
    printf("(kit pool: %u of %u)\n", kit_used(), NKIT);
}
static void bench(void)
{
    static const uint8_t HEAVY[4] = {F_RATCHET, F_ECHO, F_GRACE, F_GHOSTS};
    const char *w = getenv("OSS_BENCH");
    double secs = getenv("OSS_SECS") ? atof(getenv("OSS_SECS")) : 6.0;
    set.tempo = 120;
    if (!strcmp(w, "demo")) { seq_demo(); seq_preview(); bench_run("the demo set", secs); }
    else if (!strcmp(w, "stress")) {                    /* (built with -DOSS_STRESS: REC makes the stress set) */
        M.ui(HB_EV_BTN_DOWN | HB_BTN_REC, 0); M.ui(HB_EV_BTN_UP | HB_BTN_REC, 0);
        printf("stress set: tracks %u, track 1: %u %u %u / %u %u %u / %u %u %u %u\n", set.ntracks, tracks[0].rh[0].type, tracks[0].rh[1].type,
               tracks[0].rh[2].type, tracks[0].pi[0].type, tracks[0].pi[1].type, tracks[0].pi[2].type, tracks[0].fx[0].type, tracks[0].fx[1].type,
               tracks[0].fx[2].type, tracks[0].fx[3].type);
        bench_run("the stress set", secs);
    }
    else if (!strcmp(w, "kit8")) { bench_kit(8, 0, 0, 0); bench_run("kit, 8 lanes every 16th", secs); }
    else if (!strcmp(w, "kit4")) { bench_kit(4, 0, 0, 0); bench_run("kit, 4 lanes every 16th", secs); }
    else if (!strcmp(w, "kit4h")) { bench_kit(4, HEAVY, 4, 4); bench_run("kit, 4 lanes x RATCHET ECHO GRACE GHOSTS", secs); }
    else if (!strcmp(w, "info")) {                       /* (the demo's tracks: where ENV's PRESETS starts, how far the kits) */
        uint32_t t;
        seq_demo();
        for (t = 0; t < 4u; t++) printf("track %u: preset %u (pos %u)\n", t + 1u, tracks[t].snd[S_PRESET], tracks[t].snd[S_PRESET] ? sound_pos(preset_idx(tracks[t].snd[S_PRESET])) : 0u);
        printf("sounds %u, kits %u\n", sound_npresets(), kit_count());
    }
    else if (!strcmp(w, "idle")) { bench_kit(0, 0, 0, 0); bench_run("kit, nothing playing", secs); }
    else { uint8_t one[1]; char nm[64]; one[0] = (uint8_t)atoi(w); bench_kit(4, one, 1, 4); snprintf(nm, sizeof nm, "kit, 4 lanes x %s", FX_INFO[one[0]].name); bench_run(nm, secs); }
}
void tx_dump(void (*out)(const char *));
static void put_line(const char *s) { puts(s); }
static void guard_test(void)                            /* the guard: nothing held past -9 dB, no peak past -1 dB; the ambient
                                                         * sounds held no louder than the rest (BOWED, OCEAN, WIND were 15-20 dB past a PAD) */
{
    static const uint8_t CH[4] = {48, 55, 60, 64};
    uint32_t t, k, i, m, c, n = sound_npresets(), bad = 0;
    double r, p = 0.0, worst = 0.0;
    char why[48] = "";
    if (running) btn(HB_BTN_PLAY);
    for (t = 0; t < NTRACK; t++) { clear_track(t); tracks[t].mute = 1; }
    fx_defaults(); voice_hush(); fx_clear(); run_ms(500, 0);
    for (i = 0; i < n; i++) {                           /* the ambient sounds, a chord held: none past -10 dB */
        if (sound_kind(i) != PK_AMBIENT) continue;
        sound_preset(tracks[0].snd, i);
        tracks[0].snd[S_DELAY] = tracks[0].snd[S_REVERB] = tracks[0].snd[S_CHORUS] = 0;
        for (k = 0; k < 4u; k++) voice_note(0, CH[k], 110, 44100 * 3, N_POLY, 0, 0);
        m = run_cap(3000); r = rms(cap_l, 22050, m);
        voice_hush(); fx_clear(); run_ms(300, 0);
        if (r > worst) { worst = r; snprintf(why, sizeof why, "%s", sound_preset_name(i)); }
        if (r > 32767.0 * 0.3162) bad++;                /* (-10 dB: before, BOWED -4) */
    }
    CHECK(!bad, "the ambient sounds, a chord held: none past -10 dB (the loudest %s, %.1f dB)", why, 20.0 * log10(worst / 32767.0));
    for (t = 0; t < NTRACK; t++) {                      /* every track BOWED, as loud as it goes, a chord each */
        sound_preset(tracks[t].snd, sound_preset_of("BOWED"));
        tracks[t].snd[S_LEVEL] = 127; tracks[t].snd[S_REVERB] = 127; tracks[t].snd[S_DELAY] = 127;
        for (k = 0; k < 4u; k++) voice_note(t, (uint32_t)CH[k] + t, 127, 44100 * 4, N_POLY, 0, 0);
    }
    m = run_cap(4000); r = rms(cap_l, 44100, m);
    for (c = 0; c < m; c++) if (fabs(cap_l[c]) > p) p = fabs(cap_l[c]);
    CHECK(r < 32767.0 * 0.3388 && p <= 29206.0, "the guard: eight tracks of BOWED held, no louder than -9 dB (%.1f), no peak past -1 dB (%.1f)",
          20.0 * log10(r / 32767.0), 20.0 * log10(p / 32767.0));
    voice_hush(); fx_clear(); run_ms(1500, 0);
    for (t = 0; t < NTRACK; t++) sound_preset(tracks[t].snd, sound_preset_of("PAD"));
    for (i = 0; i < NROUTE; i++) route_remove(i);       /* (the set's LFOs off track 1's CUTOFF: the sound as it is, whenever) */
    voice_note(0, 60, 100, 44100, 0, 0, 0);
    m = run_cap(1000); r = rms(cap_l, 11025, m);
    CHECK(r > 32767.0 * 0.01, "after it, a quiet sound as loud as ever: the guard let go (%.1f dB)", 20.0 * log10(r / 32767.0));
    voice_hush(); fx_clear(); run_ms(300, 0);
}


/* (OSS_SYNTH=dir: the new engines, filters, RING and FM heard: a phrase each, as WAVs; how loud; what a voice costs here) */
static float sp_l[44100 * 240], sp_r[44100 * 240];
static uint32_t sp_n;
static void sp_run(double ms)
{
    double end = sim_ms + ms;
    while (sim_ms < end) {
        int32_t buf[FRAMES * 2u];
        uint32_t i;
        memset(buf, 0, sizeof buf);
        M.render(buf, FRAMES);
        for (i = 0; i < FRAMES && sp_n < 44100u * 240u; i++, sp_n++) { sp_l[sp_n] = (float)buf[2u * i]; sp_r[sp_n] = (float)buf[2u * i + 1u]; }
        sim_ms += FRAMES * 1000.0 / FS;
    }
}
static void sp_wav(const char *path)
{
    FILE *f = fopen(path, "wb");
    uint32_t i, v;
    if (!f) return;
    fwrite("RIFF", 1, 4, f); v = 36u + sp_n * 4u; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    v = 16; fwrite(&v, 4, 1, f); v = 1u | 2u << 16; fwrite(&v, 4, 1, f); v = 44100; fwrite(&v, 4, 1, f);
    v = 44100u * 4u; fwrite(&v, 4, 1, f); v = 4u | 16u << 16; fwrite(&v, 4, 1, f);
    fwrite("data", 1, 4, f); v = sp_n * 4u; fwrite(&v, 4, 1, f);
    for (i = 0; i < sp_n; i++) {
        int16_t a = (int16_t)(sp_l[i] > 32767.0f ? 32767 : sp_l[i] < -32768.0f ? -32768 : sp_l[i]);
        int16_t b = (int16_t)(sp_r[i] > 32767.0f ? 32767 : sp_r[i] < -32768.0f ? -32768 : sp_r[i]);
        fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f);
    }
    fclose(f);
}
static void sp_phrase(uint32_t sustained)               /* a line, then a chord held (OSS_SYNTH_SHORT: half the line, shorter) */
{
    static const uint8_t LINE[8] = {48, 55, 60, 63, 67, 63, 60, 55};
    uint32_t k, sh = getenv("OSS_SYNTH_SHORT") != 0, nl = sh ? 4u : 8u;
    for (k = 0; k < nl; k++) { voice_note(0, LINE[k], 70u + (k % 3u) * 25u, 44100 / 6, N_POLY, 0, 0); sp_run(250); }
    for (k = 0; k < 4u; k++) voice_note(0, (uint32_t)(k == 0 ? 48 : k == 1 ? 55 : k == 2 ? 63 : 70), 100,
                                        sustained ? (sh ? 44100 : 44100 * 2) : 44100 / 4, N_POLY, 0, 0);
    sp_run(sustained ? (sh ? 1800 : 3200) : (sh ? 1100 : 1600));
}
static void synth_probe(void)
{
    typedef struct { const char *name; uint8_t e, held; uint8_t set[30]; } sp_snd_t;
    static const sp_snd_t S[] = {
        {"analog-ladder", E_ANALOG, 0, {A_FTYPE, FT_LADDER, A_CUTOFF, 50, A_RES, 110, A_FENV, 110, A_FD, 50, A_FS, 20, 0}},
        {"analog-comb", E_ANALOG, 0, {A_FTYPE, FT_COMB, A_CUTOFF, 64, A_KEY, 127, A_RES, 115, A_FENV, 64, A_NOISE, 60, A_MIX, 0, 0}},
        {"analog-notch", E_ANALOG, 1, {A_FTYPE, FT_NOTCH, A_CUTOFF, 60, A_RES, 40, A_FENV, 64, A_L1RATE, 40, A_L1CUT, 80, 0}},
        {"analog-ring", E_ANALOG, 0, {A_RING, 127, A_TUNE2, 71, A_WAVE1, 3, A_WAVE2, 3, A_CUTOFF, 110, 0}},
        {"analog-fm", E_ANALOG, 0, {A_FM, 60, A_FMENV, 70, A_WAVE1, 3, A_WAVE2, 3, A_TUNE2, 76, A_CUTOFF, 110, A_FD, 50, A_FS, 0, 0}},
        {"wave-fm", E_WAVE, 0, {A_FM, 50, A_FMENV, 40, A_TUNE2, 64, A_MIX, 30, 0}},
        {"swarm-comb", E_SWARM, 1, {A_FTYPE, FT_COMB, A_CUTOFF, 70, A_KEY, 127, A_RES, 100, A_FENV, 64, 0}},
        {"phase-saw", E_PHASE, 0, {P_WAVE1, PW_SAW, P_AMT1, 30, A_MIX, 0, P_SWEEP, 90, A_FD, 60, A_FS, 10, A_CUTOFF, 127, 0}},
        {"phase-square", E_PHASE, 0, {P_WAVE1, PW_SQUARE, P_AMT1, 80, A_MIX, 0, A_CUTOFF, 127, P_SWEEP, 0, 0}},
        {"phase-pulse", E_PHASE, 0, {P_WAVE1, PW_PULSE, P_AMT1, 70, A_MIX, 0, A_CUTOFF, 127, P_SWEEP, 0, 0}},
        {"phase-dsine", E_PHASE, 0, {P_WAVE1, PW_DSINE, P_AMT1, 127, A_MIX, 0, A_CUTOFF, 127, P_SWEEP, 0, 0}},
        {"phase-sawpulse", E_PHASE, 0, {P_WAVE1, PW_SAWPULSE, P_AMT1, 90, A_MIX, 0, A_CUTOFF, 127, P_SWEEP, 0, 0}},
        {"phase-res1", E_PHASE, 0, {P_WAVE1, PW_RES1, P_AMT1, 20, A_MIX, 0, A_CUTOFF, 127, P_SWEEP, 100, A_FD, 70, A_FS, 0, 0}},
        {"phase-res2", E_PHASE, 0, {P_WAVE1, PW_RES2, P_AMT1, 40, A_MIX, 0, A_CUTOFF, 127, P_SWEEP, 80, A_FD, 60, A_FS, 0, 0}},
        {"phase-res3", E_PHASE, 0, {P_WAVE1, PW_RES3, P_AMT1, 60, A_MIX, 0, A_CUTOFF, 127, P_SWEEP, 60, A_FD, 60, A_FS, 0, 0}},
        {"phase-default", E_PHASE, 0, {0}},
        {"west-default", E_WEST, 0, {0}},
        {"west-bongo", E_WEST, 0, {WC_RATIO, 5, WC_FM, 20, WC_FMENV, 90, WC_FOLD, 10, WC_FOLDENV, 80, WC_DECAY, 45, WC_COLOR, 127, 0}},
        {"west-fold", E_WEST, 1, {WC_FM, 0, WC_FOLD, 90, WC_SYMM, 80, WC_FOLDENV, 30, WC_MODE, WM_HELD, A_AA, 30, A_AR, 70, A_L1RATE, 50, A_L1CUT, 60, 0}},
        {"west-metal", E_WEST, 0, {WC_RATIO, 4, WC_FM, 90, WC_FMENV, 60, WC_FOLD, 50, WC_DECAY, 80, 0}},
        {"organ-default", E_ORGAN, 1, {0}},
        {"organ-full-fast", E_ORGAN, 1, {OR_BAR + 3, 8, OR_BAR + 4, 6, OR_BAR + 5, 8, OR_BAR + 8, 8, OR_SPEED, OS_FAST, OR_OVER, 70, OR_VIB, OV_OFF, 0}},
        {"organ-jazz-perc", E_ORGAN, 1, {OR_BAR + 0, 8, OR_BAR + 1, 8, OR_BAR + 2, 8, OR_PERC, OP_THIRD, OR_PLEVEL, 100, OR_CLICK, 60, OR_SPEED, OS_OFF, 0}},
        {"organ-flute", E_ORGAN, 1, {OR_BAR + 0, 0, OR_BAR + 1, 0, OR_BAR + 2, 8, OR_BAR + 3, 4, OR_VIB, OV_V2, OR_SPEED, OS_SLOW, 0}},
        {"analog-default", E_ANALOG, 0, {0}},
    };
    static const uint8_t COST_E[5] = {E_ANALOG, E_SWARM, E_WEST, E_PHASE, E_ORGAN};
    const char *dir = getenv("OSS_SYNTH");
    char path[300];
    uint32_t i, k, t;
    for (t = 0; t < NTRACK; t++) { tracks[t].mute = 1; clear_track(t); }
    if (running) btn(HB_BTN_PLAY);
    fx_defaults(); hush();
    if (getenv("OSS_SYNTH_PRESETS")) {                  /* (the factory's 80th sound on, one after another, as one WAV) */
        sp_n = 0;
        uint32_t from = getenv("OSS_SYNTH_FROM") ? (uint32_t)atoi(getenv("OSS_SYNTH_FROM")) : 79u;
        for (i = from; i < sound_npresets() + 8u && i < 250u; i++) {
            if (sound_engine_of(i) == E_DRUMS || !sound_preset_name(i)[0]) continue;
            sound_preset(tracks[0].snd, i);
            if (i > from && !strcmp(sound_preset_name(i), sound_preset_name(from))) break;
            printf("%u:%02u %s\n", sp_n / 44100u / 60u, sp_n / 44100u % 60u, sound_preset_name(i));
            sp_phrase(tracks[0].snd[A_AS] > 60u || sound_kind(i) == PK_PAD || sound_kind(i) == PK_AMBIENT);
            voice_all_off(); sp_run(400);
        }
        if (dir) { snprintf(path, sizeof path, "%s/new-sounds.wav", dir); sp_wav(path); }
        return;
    }
    for (i = 0; i < sizeof S / sizeof S[0]; i++) {
        double r, pk = 0.0;
        uint8_t *q = tracks[0].snd;
        sound_engine(q, S[i].e);
        q[S_LEVEL] = 100; q[S_PAN] = 64; q[S_VELO] = 60; q[S_REVERB] = 35; q[S_DELAY] = 0; q[S_CHORUS] = 0;
        for (k = 0; k + 1u < sizeof S[i].set && S[i].set[k]; k += 2u) q[S[i].set[k]] = S[i].set[k + 1u];
        sp_n = 0;
        sp_phrase(S[i].held);
        r = 0.0; for (k = 0; k < sp_n; k++) { r += (double)sp_l[k] * sp_l[k]; if (fabs(sp_l[k]) > pk) pk = fabs(sp_l[k]); }
        r = sqrt(r / sp_n);
        printf("%-16s rms %5.1f dB  peak %5.1f dB\n", S[i].name, 20 * log10(r / 32767 + 1e-9), 20 * log10(pk / 32767 + 1e-9));
        if (dir) { snprintf(path, sizeof path, "%s/%s.wav", dir, S[i].name); sp_wav(path); }
        voice_hush(); fx_clear(); run_ms(300, 0);
    }
    for (i = 0; i < 5u; i++) {                          /* what eight voices of it cost, here (against ANALOG's) */
        clock_t c0;
        double sec;
        sound_engine(tracks[0].snd, COST_E[i]);
        tracks[0].snd[S_REVERB] = tracks[0].snd[S_DELAY] = tracks[0].snd[S_CHORUS] = 0;
        if (COST_E[i] == E_WEST) tracks[0].snd[WC_MODE] = WM_HELD;
        for (k = 0; k < 8u; k++) voice_note(0, 48u + k * 3u, 100, 44100 * 4, N_POLY, 0, 0);
        run_ms(100, 0);
        c0 = clock(); sp_n = 0; sp_run(3000); sec = (double)(clock() - c0) / CLOCKS_PER_SEC;
        printf("cost: engine %u, 8 voices, 3 s: %.3f s\n", COST_E[i], sec);
        voice_hush(); fx_clear(); run_ms(300, 0);
    }
}

static uint32_t lp_x = 0x12345678u;
static uint32_t lp_rnd(void) { lp_x ^= lp_x << 13; lp_x ^= lp_x >> 17; lp_x ^= lp_x << 5; return lp_x; }
static void loud_probe(void)                            /* (OSS_LOUD2: how loud each sound can get, held chords, random knobs, the effects) */
{
    uint32_t e, i, k, n = sound_npresets(), t;
    static const uint8_t CH[4] = {48, 55, 60, 64};
    for (t = 0; t < NTRACK; t++) { tracks[t].mute = 1; clear_track(t); }
    if (running) btn(HB_BTN_PLAY);
    fx_defaults(); hush();
    for (i = 0; i < n; i++) {                           /* each factory sound: one note, then a chord, held */
        double r1, r4, p1 = 0, p4 = 0;
        uint32_t m, c;
        if (sound_engine_of(i) == E_DRUMS) continue;
        sound_preset(tracks[0].snd, i);
        tracks[0].snd[S_DELAY] = tracks[0].snd[S_REVERB] = tracks[0].snd[S_CHORUS] = 0;
        voice_note(0, 60, 110, 44100 * 3, N_POLY, 0, 0);
        m = run_cap(3000); r1 = rms(cap_l, 22050, m);
        for (c = 0; c < m; c++) if (fabsf(cap_l[c]) > p1) p1 = fabsf(cap_l[c]);
        voice_hush(); fx_clear(); run_ms(300, 0);
        for (k = 0; k < 4u; k++) voice_note(0, CH[k], 110, 44100 * 3, N_POLY, 0, 0);
        m = run_cap(3000); r4 = rms(cap_l, 22050, m);
        for (c = 0; c < m; c++) if (fabsf(cap_l[c]) > p4) p4 = fabsf(cap_l[c]);
        voice_hush(); fx_clear(); run_ms(300, 0);
        printf("preset %-12s e%u kind%u  note rms %6.0f peak %6.0f   chord rms %6.0f peak %6.0f\n", sound_preset_name(i), sound_engine_of(i),
               sound_kind(i), r1, p1, r4, p4);
    }
    {                                                   /* the demo set, and GENERATE's styles, as a mix: how loud */
        uint32_t g, m;
        for (g = 0; g < 10u; g++) {
            double r, p = 0; uint32_t c;
            seq_demo(); free_keys();
            if (g) { gen.style = (uint8_t)(g - 1u); gen_build_all(); }
            btn(HB_BTN_PLAY); run_ms(2000, 0);
            m = run_cap(8000); r = rms(cap_l, 0, m);
            for (c = 0; c < m; c++) if (fabsf(cap_l[c]) > p) p = fabsf(cap_l[c]);
            btn(HB_BTN_PLAY); voice_hush(); fx_clear(); run_ms(500, 0);
            printf("mix %-10s rms %.1f dB peak %.1f dB\n", g ? STYLE_NAME[g - 1u] : "DEMO", 20 * log10(r / 32767), 20 * log10(p / 32767));
        }
        for (t = 0; t < NTRACK; t++) { tracks[t].mute = 1; clear_track(t); }
    }
    for (e = 0; e < E_N; e++) {                         /* each engine: random knobs, anywhere they turn */
        double worst = 0, wp = 0;
        uint8_t ws[NS];
        uint32_t trial;
        if (e == E_DRUMS) continue;
        for (trial = 0; trial < 150u; trial++) {
            double r, p = 0;
            uint32_t m, c;
            sound_engine(tracks[0].snd, e);
            for (k = 0; k < NS; k++) {
                const sp_t *sp = sound_param(e, k);
                if (k == S_ENGINE || k == S_LEVEL || k == S_PAN || k == S_PRESET || k == S_DELAY || k == S_REVERB || k == S_CHORUS || k == S_MORPH || !sp || !sp->name) continue;
                tracks[0].snd[k] = (uint8_t)(lp_rnd() % ((uint32_t)sp->hi + 1u));
            }
            voice_note(0, 48 + lp_rnd() % 24u, 127, 44100 * 2, N_POLY, 0, 0);
            m = run_cap(2000); r = rms(cap_l, 11025, m);
            for (c = 0; c < m; c++) if (fabsf(cap_l[c]) > p) p = fabsf(cap_l[c]);
            voice_hush(); fx_clear(); run_ms(200, 0);
            if (r > worst) { worst = r; wp = p; memcpy(ws, tracks[0].snd, NS); }
        }
        printf("engine %u random: loudest rms %6.0f peak %6.0f; level %u; knobs:", e, worst, wp, ws[S_LEVEL]);
        for (k = 0; k < NS; k++) if (sound_param(e, k) && sound_param(e, k)->name && k != S_ENGINE) printf(" %s=%u", sound_param(e, k)->name, ws[k]);
        printf("\n");
    }
}

static void mixer_test(void)                            /* GLO > MIXER: the strips on the knobs, four at once; mute, solo; the
                                                         * returns; the meters */
{
    uint32_t t0 = kit_track() == 0u ? 1u : 0u, t1 = t0 + 1u == kit_track() ? t0 + 2u : t0 + 1u, lv = tracks[t0].snd[S_LEVEL];
    uint32_t dl = tracks[t1].snd[S_DELAY], i, other = 0, rl = fxs[X_DLEVEL], was = 0;
    float pk[NSEQ], o, g;
    for (i = 0; i < NTRACK; i++) { was |= (tracks[i].mute ? 1u : 0u) << i; tracks[i].mute = 0; }   /* (every track playing) */
    shot("glo-mixer");
    enc(HB_ENC_KNOB1, -10);
    CHECK(tracks[t0].snd[S_LEVEL] == lv - 10u, "MIXER: KNOB 1, the first strip's LEVEL (%u)", tracks[t0].snd[S_LEVEL]);
    enc(HB_ENC_PRESETS, 2); enc(HB_ENC_KNOB2, 5);
    CHECK(tracks[t1].snd[S_DELAY] == dl + 5u, "PRESETS twice: the DELAY row; KNOB 2, the second strip's send (%u)", tracks[t1].snd[S_DELAY]);
    tap(0);
    CHECK(tracks[t0].mute, "white key 1: the first strip muted");
    tap(0);
    CHECK(!tracks[t0].mute, "again: back");
    key(0, 1); run_ms(1100, 0); key(0, 0); run_ms(20, 0);
    for (i = 0; i < set.ntracks; i++) if (i != t0 && i != kit_track() && !tracks[i].mute) other++;
    CHECK(!tracks[t0].mute && !other, "held a second: SOLO, only it plays");
    key(0, 1); run_ms(1100, 0); key(0, 0); run_ms(20, 0);
    for (other = 0, i = 0; i < set.ntracks; i++) if (tracks[i].mute) other++;
    CHECK(!other, "held again: every strip back");
    enc(HB_ENC_ALGORITHM, 9); enc(HB_ENC_KNOB1, -10);
    CHECK(fxs[X_DLEVEL] == rl - 10u, "ALGORITHM past the strips: the returns; KNOB 1, the delay's (%u)", fxs[X_DLEVEL]);
    CHECK(meter_on, "on show: the meters measure");
    if (!running) btn(HB_BTN_PLAY);
    voice_meters(pk, &o, &g); run_ms(1500, 0); voice_meters(pk, &o, &g);
    for (other = 0, i = 0; i < NSEQ; i++) if (pk[i] > 0.01f) other++;
    CHECK(o > 0.01f && other && g > 0.99f, "playing: the mix's meter moves (%.2f), %u tracks' too, the guard at rest (%.2f)", o, other, g);
    shot("glo-mixer-returns");
    tracks[t0].snd[S_LEVEL] = (uint8_t)lv; tracks[t1].snd[S_DELAY] = (uint8_t)dl; fxs[X_DLEVEL] = (uint8_t)rl;
    for (i = 0; i < NTRACK; i++) tracks[i].mute = (uint8_t)(was >> i & 1u);
    enc(HB_ENC_ALGORITHM, -9); enc(HB_ENC_PRESETS, -2);
}


static void eng_shot(uint32_t e, const uint8_t *set, uint32_t page, const char *name)   /* (a sound on track 1, ENV at a page) */
{
    uint8_t *q = tracks[0].snd;
    uint32_t k;
    home();
    sound_engine(q, e); q[S_PRESET] = 0;
    for (k = 0; set[k]; k += 2u) q[set[k]] = set[k + 1u];
    ui_forget(); btn(HB_BTN_ENV);
    if (page) enc(HB_ENC_SELECT, (int32_t)page);
    run_ms(100, 0);
    shot(name);
}
static void ctx_levels(uint32_t builds)                /* (OSS_CTX_LEVELS: each style built so many times, each track alone: how loud) */
{
    static const uint8_t ST[7] = {GS_TECHNO, GS_ACID, GS_HOUSE, GS_DUBTECHNO, GS_BREAKS, GS_IDM, GS_LOFI};
    uint32_t i, b, t, u, n;
    set.ntracks = 8;
    for (i = 0; i < 7u; i++)
        for (b = 0; b < builds; b++) {
            if (running) btn(HB_BTN_PLAY);
            voice_all_off(); run_ms(300, 0);
            gen.style = ST[i]; gen.complexity = getenv("OSS_CX") ? (uint8_t)atoi(getenv("OSS_CX")) : 85u; gen.density = 50; gen.lock = 0;
            gen_build_all();
            for (t = 0; t < 8u; t++) {
                if (gen.part[t] >= PART_N) continue;
                for (u = 0; u < 8u; u++) tracks[u].mute = u != t;
                btn(HB_BTN_PLAY); run_ms(400, 0);
                n = run_cap(5000);
                printf("L %u %u %s|%s|%s|%u|%.2f\n", i, t, STYLE_NAME[ST[i]], PART_NAME[gen.part[t]], sound_preset_name(preset_idx(tracks[t].snd[S_PRESET])),
                       tracks[t].snd[S_LEVEL], 20.0 * log10((rms(cap_l, 0, n) + rms(cap_r, 0, n)) / 2.0 / 2147483648.0 + 1e-12));
                btn(HB_BTN_PLAY); voice_all_off(); run_ms(200, 0);
            }
        }
}
static void snd_test(const char *nm)                   /* (OSS_SND_TEST: a preset, a note every beat at four octaves: how loud) */
{
    static const uint8_t OCT[4] = {48, 60, 72, 84};
    uint32_t o, t, s, n;
    for (o = 0; o < 4u; o++) {
        if (running) btn(HB_BTN_PLAY);
        voice_all_off(); run_ms(300, 0);
        clear_track(0); sx_clear(0); trk_lock[0] = KY_KEY;
        for (s = 0; s < 16u; s++) tracks[0].note[s] = s % 4u ? REST : OCT[o];
        slot_add(0, KIND_RH); slot_type(0, KIND_RH, 0, R_STEPS); slot_add(0, KIND_PI); slot_type(0, KIND_PI, 0, P_STEPS);
        tracks[0].dest = DEST_VOICE; tracks[0].len = 16; tracks[0].div = 1;
        sound_preset(tracks[0].snd, sound_preset_of(nm));
        for (t = 0; t < NTRACK; t++) tracks[t].mute = t != 0u;
        seq_preview();
        btn(HB_BTN_PLAY); run_ms(300, 0);
        n = run_cap(4000);
        printf("%-12s note %u: %6.1f\n", nm, OCT[o], 20.0 * log10((rms(cap_l, 0, n) + rms(cap_r, 0, n)) / 2.0 / 2147483648.0 + 1e-12));
    }
}
static void rec_levels(void)                            /* (OSS_REC_LEVELS: each style's part, each of its sounds, alone: how loud) */
{
    extern uint32_t gen_rec_n(void), gen_rec_style(uint32_t i);
    extern const char *gen_rec_build(uint32_t i, uint32_t j, uint32_t t);
    uint32_t i, j, t, k, n, rep = getenv("OSS_REPS") ? (uint32_t)atoi(getenv("OSS_REPS")) : 3u;
    set.ntracks = 8;
    for (i = 0; i < gen_rec_n(); i++)
        for (j = 0; j < 3u; j++) {
            double e = 0.0;
            const char *nm = 0;
            for (k = 0; k < rep; k++) {
                if (running) btn(HB_BTN_PLAY);
                voice_all_off(); run_ms(300, 0);
                gen.complexity = 50; gen.density = 50; gen.lock = 0;
                if (!(nm = gen_rec_build(i, j, 0))) break;
                for (t = 0; t < NTRACK; t++) tracks[t].mute = t != 0u;
                seq_preview();
                btn(HB_BTN_PLAY); run_ms(500, 0);
                n = run_cap(8000);
                e += (rms(cap_l, 0, n) + rms(cap_r, 0, n)) / 2.0;
                btn(HB_BTN_PLAY);
            }
            if (!nm) continue;
            printf("%2u %u %-10s %-5s %-12s %6.1f %3u\n", i, j, STYLE_NAME[gen_rec_style(i)], PART_NAME[gen.part[0]], nm, 20.0 * log10(e / rep / 2147483648.0 + 1e-12), tracks[0].snd[S_LEVEL]);
        }
    for (k = 0; k < 4u; k++) {                          /* (the beat: a TECHNO and a HOUSE build, the kick and the kit) */
        if (running) btn(HB_BTN_PLAY);
        voice_all_off(); run_ms(300, 0);
        gen.style = k & 1u ? GS_HOUSE : GS_TECHNO; gen.complexity = 50; gen.lock = 0;
        gen_build_all();
        for (j = 6; j < 8u; j++) {
            for (t = 0; t < NTRACK; t++) tracks[t].mute = t != j;
            btn(HB_BTN_PLAY); run_ms(500, 0);
            n = run_cap(8000);
            printf("   %-10s %-5s %-12s %6.1f\n", STYLE_NAME[gen.style], PART_NAME[gen.part[j]], sound_preset_name(preset_idx(tracks[j].snd[S_PRESET])),
                   20.0 * log10((rms(cap_l, 0, n) + rms(cap_r, 0, n)) / 2.0 / 2147483648.0 + 1e-12));
            btn(HB_BTN_PLAY); voice_all_off(); run_ms(300, 0);
        }
    }
}
static void genre_wavs(const char *dir)                 /* (OSS_GENRE_WAV: each style, built, 20 s of it; what's on each track) */
{
    static const uint8_t ST[8] = {GS_TECHNO, GS_ACID, GS_HOUSE, GS_DUBTECHNO, GS_BREAKS, GS_IDM, GS_LOFI, GS_AMBIENT};
    uint32_t i, t, secs = getenv("OSS_SECS") ? (uint32_t)atoi(getenv("OSS_SECS")) : 20u;
    const char *one = getenv("OSS_GENRE_ONLY");
    char path[160];
    set.ntracks = 8;
    for (i = 0; i < 8u; i++) {
        if (one && strcmp(one, STYLE_NAME[ST[i]])) continue;
        if (running) btn(HB_BTN_PLAY);
        voice_all_off(); run_ms(300, 0);
        gen.style = ST[i]; gen.complexity = getenv("OSS_CX") ? (uint8_t)atoi(getenv("OSS_CX")) : 50u; gen.density = 50; gen.lock = 0;
        set.song_on = getenv("OSS_SONG") != 0;
        gen_build_all();
        printf("%s: %u BPM, swing %u, key %u mood %u\n", STYLE_NAME[ST[i]], set.tempo, set.swing, set.key_root, set.mood);
        if (set.song_on) {                              /* (the song: each scene's tracks, sounds; B's chords) */
            uint32_t c, u;
            for (c = 0; c < NSCENE; c++) {
                printf("  %-5s", SECTION_NAME[c]);
                for (u = 0; u < 8u; u++) printf(" %u:%-11s", u + 1u, MUT(c, u) ? "-" : sound_preset_name(preset_idx(SND(c, u)[S_PRESET])));
                if (kit_track() < NTRACK) { printf(" lanes "); for (u = 0; u < NLANE; u++) printf("%c", scenes[c].lmute >> u & 1u ? '.' : 'x'); }
                printf("\n");
            }
            secs = 48u * 4u * 60u / (set.tempo ? set.tempo : 120u) + 2u;
        }
        for (t = 0; t < 8u; t++) {
            const uint8_t *q = tracks[t].snd;
            printf("  %u %-6s %-12s len %2u  rh %u pi %u fx %u  ", t + 1u, gen.part[t] < PART_N ? PART_NAME[gen.part[t]] : "-",
                   q[S_PRESET] ? sound_preset_name(preset_idx(q[S_PRESET])) : "-", tracks[t].len, stack_used(t, KIND_RH), stack_used(t, KIND_PI), stack_used(t, KIND_FX));
            { uint32_t s; for (s = 0; s < 16u; s++) { uint32_t nt = tracks[t].note[s]; printf("%c", nt > 127u ? '.' : "0123456789AB"[(nt + 12u - set.key_root % 12u) % 12u]); } }
            printf("\n");
        }
        if (getenv("OSS_SOLO")) {                       /* (each track alone, 6 s: the balance) */
            uint8_t mu[NTRACK];
            uint32_t u;
            for (u = 0; u < 8u; u++) mu[u] = tracks[u].mute;
            for (t = 0; t < 8u; t++) {
                if (!stack_used(t, KIND_RH)) continue;
                for (u = 0; u < 8u; u++) tracks[u].mute = (uint8_t)(u != t ? 1u : mu[u]);
                btn(HB_BTN_PLAY);
                snprintf(path, sizeof path, "%s/solo-%s-%u.wav", dir, STYLE_NAME[ST[i]], t + 1u);
                wav_out(path, run_cap(6000));
                btn(HB_BTN_PLAY); voice_all_off(); run_ms(300, 0);
            }
            for (u = 0; u < 8u; u++) tracks[u].mute = mu[u];
        }
        btn(HB_BTN_PLAY);
        if (set.song_on) {                              /* (the song: in parts of 20 s, the capture's room) */
            uint32_t c;
            for (c = 0; c * 20u < secs; c++) {
                snprintf(path, sizeof path, "%s/song-%s-%02u.wav", dir, STYLE_NAME[ST[i]], c);
                wav_out(path, run_cap(20000u));
            }
        } else {
            snprintf(path, sizeof path, "%s/genre-%s.wav", dir, STYLE_NAME[ST[i]]);
            wav_out(path, run_cap(secs * 1000u));
        }
        btn(HB_BTN_PLAY);
    }
}
static void lock_shots(void)                            /* (OSS_LOCK_SHOTS: locks, TRIG, LOCKS) */
{
    static const uint8_t NT[16] = {36, REST, 48, 36, REST, 43, 36, REST, 36, 48, REST, 39, 36, REST, 46, 48};
    uint32_t t, s;
    for (t = 0; t < NTRACK; t++) tracks[t].mute = 1;
    clear_track(0); trk_lock[0] = KY_KEY; sx_clear(0);
    for (s = 0; s < 16u; s++) tracks[0].note[s] = NT[s];
    slot_add(0, KIND_RH); slot_type(0, KIND_RH, 0, R_STEPS); slot_add(0, KIND_PI); slot_type(0, KIND_PI, 0, P_STEPS);
    tracks[0].dest = DEST_VOICE;
    lock_set(0, 2, A_CUTOFF, 110); lock_set(0, 2, A_RES, 90); lock_set(0, 2, S_DELAY, 70);
    lock_set(0, 9, A_CUTOFF, 25); lock_set(0, 9, A_AD, 15); lock_set(0, 14, S_PAN, 10);
    stx[0].cond[5] = CD_AB; stx[0].cond[11] = CD_FILL; stx[0].rtrig[12] = (uint8_t)(2u | 4u << 3);
    seq_preview();
    set.view = VIEW_BARS;
    home(); ui_forget(); btn(HB_BTN_SEQ); run_ms(100, 0); shot("lk-0-bars");
    key(WK[9], 1); run_ms(100, 0); shot("lk-1-held");
    press(HB_BTN_ENV); run_ms(1700, 0); shot("lk-2-env");
    for (s = 0; s < 5u; s++) enc(HB_ENC_SELECT, 1);
    run_ms(100, 0); shot("lk-3-filter");
    enc(HB_ENC_KNOB3, 30); run_ms(300, 0); shot("lk-4-locked");
    key(WK[9], 0); run_ms(1700, 0); shot("lk-5-let-go");
    home(); ui_forget(); btn(HB_BTN_SEQ);
    enc(HB_ENC_SELECT, 1); enc(HB_ENC_SELECT, 1);
    key(WK[12], 1); key(WK[12], 0); run_ms(1700, 0); shot("lk-6-trig");
    enc(HB_ENC_SELECT, 1);
    key(WK[2], 1); key(WK[2], 0); run_ms(1700, 0); shot("lk-7-locks");
    key(WK[4], 1); key(WK[4], 0); run_ms(1700, 0); shot("lk-8-locks-none");
}
static void write_shots(void)                           /* (OSS_WRITE_SHOTS: SEQ > WRITE's pages) */
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++) tracks[t].mute = 1;
    clear_track(0); trk_lock[0] = KY_KEY;               /* (track 1 plain: what's written, as it plays) */
    for (t = 0; t < 16u; t++) tracks[0].note[t] = t % 4u == 0u ? 48u : t % 4u == 2u ? 55u : REST;
    slot_add(0, KIND_RH); slot_type(0, KIND_RH, 0, R_STEPS); slot_add(0, KIND_PI); slot_type(0, KIND_PI, 0, P_STEPS);
    tracks[0].dest = DEST_VOICE;
    seq_preview();
    set.view = VIEW_BARS;
    rnd_seed(7);
    wr_seq(6); run_ms(100, 0); shot("wr-0-before");
    enc(HB_ENC_PRESETS, 1); run_ms(1700, 0); shot("wr-1-written");
    enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, 1); run_ms(100, 0); shot("wr-2-toast");
    run_ms(1700, 0);
    turn(HB_ENC_KNOB2, 25); run_ms(1700, 0); shot("wr-3-denser");
    turn(HB_ENC_KNOB4, 2); run_ms(1700, 0); shot("wr-4-rhythm");
    enc(HB_ENC_SELECT, 1); run_ms(100, 0); shot("wr-5-notes");
    turn(HB_ENC_KNOB4, 4); run_ms(1700, 0); shot("wr-6-arch");
    turn(HB_ENC_KNOB1, 1); run_ms(100, 0); shot("wr-7-scale-list");
    btn(HB_BTN_SEQ); wr_seq(8); run_ms(100, 0);
    turn(HB_ENC_KNOB1, 2); run_ms(1700, 0); shot("wr-8-more");
    set.view = VIEW_ROLL; run_ms(100, 0); shot("wr-9-roll");
    set.view = VIEW_BARS;
    wr_seq(0); run_ms(100, 0);
    down(HB_BTN_SEL); run_ms(300, 0); shot("wr-10-sel"); press(HB_BTN_SEQ); up(HB_BTN_SEL); run_ms(100, 0); shot("wr-11-selseq");
}
static void engine_shots(void)                          /* (OSS_ENGINE_SHOTS: the new engines' and filters' pages) */
{
    static const uint8_t NONE[1] = {0};
    static const uint8_t LAD[] = {A_FTYPE, FT_LADDER, A_CUTOFF, 70, A_RES, 100, 0}, COMB[] = {A_FTYPE, FT_COMB, A_CUTOFF, 60, A_RES, 110, 0};
    static const uint8_t NOTCH[] = {A_FTYPE, FT_NOTCH, A_CUTOFF, 70, A_RES, 40, 0};
    static const uint8_t RING[] = {A_RING, 90, A_FM, 50, A_FMENV, 30, A_TUNE2, 71, A_WAVE1, 3, A_WAVE2, 0, 0};
    static const uint8_t PD[] = {P_WAVE1, PW_SAW, P_AMT1, 100, P_WAVE2, PW_RES2, P_AMT2, 60, 0};
    static const uint8_t WH[] = {WC_MODE, WM_HELD, WC_FOLD, 70, 0}, OR[] = {OR_BAR + 3, 6, OR_BAR + 5, 4, OR_PERC, OP_THIRD, OR_SPEED, OS_FAST, 0};
    for (uint32_t t = 0; t < NTRACK; t++) tracks[t].mute = 1;
    eng_shot(E_ANALOG, LAD, 5, "eng-ladder");
    eng_shot(E_ANALOG, COMB, 5, "eng-comb");
    eng_shot(E_ANALOG, NOTCH, 5, "eng-notch");
    eng_shot(E_ANALOG, RING, 4, "eng-ring-fm");
    eng_shot(E_PHASE, PD, 0, "eng-phase-sound");
    eng_shot(E_PHASE, PD, 1, "eng-phase-osc1");
    eng_shot(E_PHASE, PD, 2, "eng-phase-osc2");
    eng_shot(E_PHASE, PD, 3, "eng-phase-mix");
    eng_shot(E_WEST, NONE, 0, "eng-west-sound");
    eng_shot(E_WEST, NONE, 1, "eng-west-modulator");
    eng_shot(E_WEST, NONE, 2, "eng-west-folder");
    eng_shot(E_WEST, NONE, 3, "eng-west-gate");
    eng_shot(E_WEST, WH, 3, "eng-west-gate-held");
    eng_shot(E_ORGAN, OR, 0, "eng-organ-sound");
    eng_shot(E_ORGAN, OR, 1, "eng-organ-bars1");
    eng_shot(E_ORGAN, OR, 2, "eng-organ-bars2");
    eng_shot(E_ORGAN, OR, 4, "eng-organ-perc");
    eng_shot(E_ORGAN, OR, 5, "eng-organ-tone");
    eng_shot(E_ORGAN, OR, 6, "eng-organ-rotary");
}

static void guide_shots(void)                           /* (the guide's pictures: HOME playing, a section held, ENV's strip) */
{
    btn(HB_BTN_PLAY); run_ms(2600, 0);
    home(); run_ms(200, 0); shot("guide-home");
    btn(HB_BTN_ENV); btn(HB_BTN_ENV); btn(HB_BTN_ENV); btn(HB_BTN_ENV); btn(HB_BTN_ENV); run_ms(300, 0); shot("guide-env");
    M.ui(HB_EV_BTN_DOWN | HB_BTN_ENV, 0); run_ms(500, 0); shot("guide-env-held"); M.ui(HB_EV_BTN_UP | HB_BTN_ENV, 0); run_ms(20, 0);
    M.ui(HB_EV_BTN_DOWN | HB_BTN_GLO, 0); run_ms(500, 0); shot("guide-glo-held"); M.ui(HB_EV_BTN_UP | HB_BTN_GLO, 0); run_ms(20, 0);
    btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); run_ms(100, 0); shot("guide-glo-delay");
    home(); btn(HB_BTN_HOME); btn(HB_BTN_HOME); run_ms(100, 0); shot("guide-perform");
    {                                                   /* (SEQ: track 1, steps with their own velocity, length, chance, locks) */
        track_t *tr = &tracks[0];
        uint32_t i;
        home();
        for (i = 0; i < 16u; i++) { tr->vel[i] = (uint8_t)(40u + (i * 37u) % 88u); tr->gate[i] = (uint8_t)(2u + (i * 5u) % 15u); }
        tr->miss[2] = 50; tr->miss[9] = 25; tr->lockc[5] = 61; tr->lockd[12] = 31;
        seq_preview();
        set.view = VIEW_BARS; btn(HB_BTN_SEQ); run_ms(400, 0); shot("guide-seq");
        set.view = VIEW_ROLL; tap(6); run_ms(100, 0); shot("guide-seq-roll");
        set.view = VIEW_BARS;
    }
    {                                                   /* (GLO > MIXER: the demo playing; then DELAY's row, the returns) */
        uint32_t i;
        home(); btn(HB_BTN_GLO); for (i = 0; i < 4u; i++) btn(HB_BTN_GLO);
        run_ms(600, 0); shot("guide-mixer");
        enc(HB_ENC_PRESETS, 2); enc(HB_ENC_ALGORITHM, 1); run_ms(300, 0); shot("guide-mixer-delay");
        gen.style = GS_AMBIENT; gen_build_all(); enc(HB_ENC_PRESETS, -2); enc(HB_ENC_ALGORITHM, -1); run_ms(2500, 0); shot("guide-mixer-lanes");
    }
}

/* ---- the song: its ENDINGs, what you turn kept in the scene you hear, the styles' forms ---- */
static uint32_t in16(uint32_t t, uint32_t from, double at0, double six, uint32_t n, uint32_t *by)   /* t's notes since from: how many in each 16th from at0 */
{
    uint32_t i, all = 0;
    for (i = 0; i < n; i++) by[i] = 0;
    for (i = from; i < heard_n; i++) {
        const heard_t *g = &heard_log[i % NHEARD_LOG];
        double k = ((double)(uint32_t)g->at - at0) / six;
        if (g->t == t && k > -0.4 && k < (double)n - 0.4) { by[(uint32_t)(k + 0.4)]++; all++; }
    }
    return all;
}
static void song_test(void)
{
    static uint32_t by[64], kb[64];
    uint32_t e, k, t, kit = 0, kick = 0, bass = 0, st;
    double bar, six;
    set.ntracks = 8; set.song_on = 1; set.swing = 50; set.weather = 0;
    gen.style = GS_TECHNO; gen.complexity = 50; gen.density = 60; gen.lock = 0;
    gen_build_all();
    for (t = 0; t < 8u; t++) { if (gen.part[t] == PART_KICK) kick = t; if (gen.part[t] == PART_HAT) kit = t; if (gen.part[t] == PART_BASS) bass = t; }
    CHECK(kick && kit, "a kick (%u) and a kit (%u)", kick + 1u, kit + 1u);
    six = 44100.0 * 60.0 / set.tempo / 4.0; bar = 240000.0 / set.tempo;
    for (e = 0; e < SE_N; e++) {                        /* A for 4 bars, ending each way, then B, a bar of it */
        uint32_t from, n4, i, quiet = 0, lowb = 0, kk = 0, ki = 0, ahead;
        double at0, loud, tail;
        for (i = 0; i < NSONG; i++) { song[i].scene = SONG_END; song[i].bars = 4u; song_end[i] = 0; }
        song[0].scene = SC_A; song[0].bars = 4u; song_end[0] = (uint8_t)e; song[1].scene = SC_B; song[1].bars = 2u;
        if (running) btn(HB_BTN_PLAY);
        run_ms(600, 0); hush();
        from = heard_n;
        btn(HB_BTN_PLAY);
        CHECK(song_at == 0 && scene_live == SC_A, "PLAY: its first scene in (%u, %u)", song_at, scene_live);
        for (i = from; i < heard_n && heard_log[i % NHEARD_LOG].t != kick; i++) {}
        at0 = (double)(uint32_t)heard_log[i % NHEARD_LOG].at;
        n4 = run_cap(bar * 5.0 - 20.0);
        if (getenv("OSS_SONGWAV")) {                    /* (each ENDING, to hear: 5 bars, 16 bits, two channels) */
            char path[256];
            FILE *f;
            snprintf(path, sizeof path, "%s/ending-%u.raw", getenv("OSS_SONGWAV"), e);
            f = fopen(path, "wb");
            for (i = 0; f && i < n4; i++) { int16_t q[2] = {(int16_t)(cap_l[i] / 2.0f), (int16_t)(cap_r[i] / 2.0f)}; fwrite(q, 2, 2, f); }
            if (f) fclose(f);
        }
        ahead = (uint32_t)(3.75 * bar * 44.1);
        loud = rms(cap_l, ahead - (uint32_t)(bar * 44.1 / 2.0), ahead - 2000u); tail = rms(cap_l, ahead + 2500u, ahead + (uint32_t)(bar * 44.1 / 4.0) - 4000u);
        in16(kick, from, at0, six, 64, kb);
        for (i = 48; i < 64u; i++) ki += kb[i];
        for (i = 0; i < 16u; i++) kk += kb[i];
        for (i = 0; i < 64u; i++) by[i] = 0;
        in16(kit, from, at0, six, 64, by);
        for (i = 56; i < 64u; i++) quiet += by[i];
        if (bass != kick) { static uint32_t bb[64]; in16(bass, from, at0, six, 64, bb); for (i = 48; i < 64u; i++) lowb += bb[i]; }
        if (e == SE_CUT) CHECK(ki == kk, "CUT: the kick to the end (%u, %u)", ki, kk);
        if (e == SE_FILL) CHECK(quiet >= 4u && !kb[60] && !kb[56 + 4], "FILL: the kit rolls (%u in half a bar), the kick out of the last beat", quiet);
        if (e == SE_RISER) CHECK(by[63 - 5] >= 2u && by[63 - 5] > by[33 - 1] , "RISER: the roll faster (%u, %u)", by[32], by[58]);
        if (e == SE_NOKICK) CHECK(ki == 0 && lowb == 0 && kk, "NO KICK: no kick (%u) or bass (%u) in the last bar", ki, lowb);
        if (e == SE_SILENCE || e == SE_RISER) CHECK(tail < loud * 0.35, "%s: the last beat quiet (%.0f, %.0f before)", SONG_END_NAME[e], tail, loud);
        if (e == SE_CUT || e == SE_STUTTER) CHECK(tail > loud * 0.2, "%s: the last beat heard (%.0f, %.0f before)", SONG_END_NAME[e], tail, loud);
        CHECK(song_at == 1u && scene_live == SC_B, "%s: then the next entry (%u, scene %u)", SONG_END_NAME[e], song_at + 1u, scene_live + 1u);
        for (t = 0, k = 0; t < 8u; t++) k += tracks[t].mute != MUT(SC_B, t);
        CHECK(!k && !se_now, "%s: its tracks as it has them", SONG_END_NAME[e]);
    }
    /* the first beat of a section is its own: from the BREAK (no kick) into A, the kick on the one */
    song[0].scene = SC_BREAK; song[0].bars = 1; song_end[0] = 0; song[1].scene = SC_A; song[1].bars = 1;
    if (running) btn(HB_BTN_PLAY);
    run_ms(300, 0);
    for (k = 0, st = 0; k < 4u; k++) {
        uint32_t from = heard_n, i, n = 0;
        btn(HB_BTN_PLAY); run_ms(bar + six / 44.1 * 0.5 - 20.0, 0);
        for (i = from; i < heard_n; i++) n += heard_log[i % NHEARD_LOG].t == kick;
        st += n == 1u;
        btn(HB_BTN_PLAY); run_ms(200 + 7 * k, 0);
    }
    CHECK(st == 4u, "BREAK into A: the kick on A's first beat, every time (%u of 4)", st);
    /* what you turn, kept in the scene you hear; the mutes not */
    song[0].scene = SC_A; song[0].bars = 2; song[1].scene = SC_B; song[1].bars = 2; song[2].scene = SONG_END;
    btn(HB_BTN_PLAY);
    run_ms(400, 0);
    choose(bass); btn(HB_BTN_ENV);
    {
        uint8_t was = tracks[bass].snd[S_LEVEL], b = SND(SC_B, bass)[S_LEVEL], m = MUT(SC_A, kit);
        uint32_t to;
        enc(HB_ENC_KNOB2, was > 60 ? -9 : 9);
        to = tracks[bass].snd[S_LEVEL];
        CHECK(to != was && SND(SC_A, bass)[S_LEVEL] == to && SND(SC_B, bass)[S_LEVEL] == b, "A: a knob turned (%u to %u), kept in A (%u), not in B", was, to, SND(SC_A, bass)[S_LEVEL]);
        shot("song-kept");
        tracks[kit].mute = !m;
        run_ms(1600, 0); enc(HB_ENC_KNOB2, 1); to = tracks[bass].snd[S_LEVEL];
        CHECK(MUT(SC_A, kit) == m, "a mute is not");
        run_ms(4.0 * bar, 0);
        CHECK(song_at == 0 && tracks[bass].snd[S_LEVEL] == to && tracks[kit].mute == m, "A again: the knob as you left it (%u, %u), the mute gone", tracks[bass].snd[S_LEVEL], to);
        btn(HB_BTN_PLAY);
        set.song_on = 0; b = SND(scene_live % NSCENE, bass)[S_LEVEL];
        enc(HB_ENC_KNOB2, -5);
        CHECK(SND(scene_live % NSCENE, bass)[S_LEVEL] == b, "SONG OFF: a scene as it was kept");
        set.song_on = 1;
    }
    /* saved and loaded */
    for (k = 0; k < NSONG; k++) song_end[k] = (uint8_t)((k * 3u) % SE_N);
    CHECK(seq_save() == 0, "saved");
    for (k = 0; k < NSONG; k++) song_end[k] = 0;
    CHECK(seq_load() == 0, "loaded");
    for (k = 0, t = 0; k < NSONG; k++) t += song_end[k] != (k * 3u) % SE_N;
    CHECK(!t && !seq_unsaved(2000000u), "each entry's ENDING as saved");
    /* the panel: ALGO an entry, KNOB 1-3 its scene, bars, ENDING */
    home(); for (k = 0; k < 5u; k++) btn(HB_BTN_HOME);
    for (k = 0; k < NSONG; k++) { song[k].scene = k < 3u ? (uint8_t)k : SONG_END; song[k].bars = 8; song_end[k] = 0; }
    enc(HB_ENC_ALGORITHM, -16); enc(HB_ENC_ALGORITHM, 1); enc(HB_ENC_KNOB1, 1); enc(HB_ENC_KNOB2, 3); enc(HB_ENC_KNOB3, 2);
    CHECK(song[1].scene == 2u && song[1].bars == 11u && song_end[1] == SE_RISER, "the panel: entry 2, scene %u, %u bars, %s", song[1].scene + 1u, song[1].bars, SONG_END_NAME[song_end[1]]);
    enc(HB_ENC_ALGORITHM, 9); enc(HB_ENC_KNOB1, -1);
    CHECK(song[3].scene == SC_OUTRO, "past the last: another entry");
    /* the forms: every style's, each a song that plays through */
    for (k = 1; k < GS_N; k++) {
        uint32_t f, bad = 0, same = 0, was = 0, i, bars, sum;
        for (f = 0; f < 12u; f++) {
            gen.style = (uint8_t)k; gen_build_all();
            for (i = 0, bars = 0, sum = 0; i < NSONG && song[i].scene < NSCENE; i++) { bars += song[i].bars; sum = sum * 31u + song[i].scene * 64u + song[i].bars; bad += !scenes[song[i].scene].used || song_end[i] >= SE_N; }
            bad += i < 5u || bars < 30u || bars > 200u;
            same += f && sum == was; was = sum;
        }
        CHECK(!bad && !same, "%s: every build a song, never the same form twice running (%u, %u)", STYLE_NAME[k], bad, same);
    }
    if (getenv("OSS_SONGWAV")) {                        /* (short songs with the ENDINGs in place, to hear) */
        static const uint8_t SG[3][3][7] = {{{SC_INTRO, SC_A, SC_B, SC_BUILD, SC_DROP, SC_B2, SONG_END}, {2, 4, 4, 4, 4, 2, 4}, {SE_FILL, SE_NOKICK, SE_STUTTER, SE_RISER, SE_SILENCE, 0, 0}},
                                            {{SC_A, SC_B, SC_BREAK, SC_DROP, SONG_END}, {4, 4, 4, 4, 4}, {SE_FILL, SE_SILENCE, SE_RISER, 0, 0}},
                                            {{SC_A, SC_BREAK, SC_C, SONG_END}, {4, 4, 4, 4}, {SE_FILL, SE_FADE, 0, 0}}};
        static const uint8_t SS[3] = {GS_TECHNO, GS_HOUSE, GS_LOFI};
        for (e = 0; e < 3u; e++) {
            char path[256];
            FILE *f;
            uint32_t i, n;
            double bars = 0;
            if (running) btn(HB_BTN_PLAY);
            gen.style = SS[e]; gen.complexity = 50; gen_build_all();
            for (i = 0; i < NSONG; i++) song[i].scene = SONG_END;
            for (i = 0; i < 7u && SG[e][0][i] < SONG_END; i++) { song[i].scene = SG[e][0][i]; song[i].bars = SG[e][1][i]; song_end[i] = SG[e][2][i]; bars += SG[e][1][i]; }
            run_ms(1500, 0); hush();
            btn(HB_BTN_PLAY);
            n = run_cap(bars * 240000.0 / set.tempo > 39500.0 ? 39500.0 : bars * 240000.0 / set.tempo);
            printf("%s %u BPM, %.0f bars\n", STYLE_NAME[SS[e]], set.tempo, bars);
            snprintf(path, sizeof path, "%s/songdemo-%u.raw", getenv("OSS_SONGWAV"), e);
            f = fopen(path, "wb");
            for (i = 0; f && i < n; i++) { int16_t q[2] = {(int16_t)(cap_l[i] / 2.0f), (int16_t)(cap_r[i] / 2.0f)}; fwrite(q, 2, 2, f); }
            if (f) fclose(f);
        }
    }
    if (running) btn(HB_BTN_PLAY);
    gen.style = GS_HOUSE; gen_build_all();
    home(); for (k = 0; k < 5u; k++) btn(HB_BTN_HOME);
    enc(HB_ENC_ALGORITHM, -16); enc(HB_ENC_ALGORITHM, 3); run_ms(1700, 0); shot("song-arranged");
    set.song_on = 0;
}

/* ---- HOME > SECTIONS: which tracks play in which section ---- */
static uint32_t pool_used(void)                         /* blocks of the pool some section has */
{
    uint32_t i, t, n = 0;
    uint8_t u[NSCB] = {0};
    for (i = 0; i <= NSCENE; i++) for (t = 0; scenes[i].used && t < NTRACK; t++) u[scenes[i].b[t] % NSCB] = 1;
    for (i = 0; i < NSCB; i++) n += u[i];
    return n;
}
static uint32_t scene_sum(uint32_t sc)                  /* all it holds */
{
    uint32_t h = 2166136261u, t, i;
    const uint8_t *p;
    h = (h ^ scenes[sc].mute) * 16777619u; h = (h ^ scenes[sc].lmute) * 16777619u;
    h = (h ^ scenes[sc].line) * 16777619u; h = (h ^ scenes[sc].half) * 16777619u; h = (h ^ (uint8_t)scenes[sc].key) * 16777619u;
    for (t = 0; t < NTRACK; t++) for (p = (const uint8_t *)SCB(sc, t), i = 0; i < sizeof(scb_t); i++) h = (h ^ p[i]) * 16777619u;
    for (p = (const uint8_t *)&kscb[scenes[sc].kit], i = 0; i < sizeof(kscb_t); i++) h = (h ^ p[i]) * 16777619u;
    return h;
}
static uint32_t scene_differ(uint32_t a, uint32_t b)    /* tracks heard in one and not the other, or not alike in both */
{
    uint32_t t, n = 0;
    for (t = 0; t < NTRACK; t++) n += MUT(a, t) != MUT(b, t) || (!MUT(a, t) && memcmp(SCB(a, t), SCB(b, t), sizeof(scb_t)));
    return n;
}
/* a track's notes over some bars of a section, by 16ths (0: none) */
static void line_heard(uint32_t t, uint32_t from, uint8_t *o, uint32_t n)
{
    uint32_t i, at0 = 0xFFFFFFFFu;
    double six = 44100.0 * 60.0 / set.tempo / 4.0;
    memset(o, 0, n);
    for (i = from; i < heard_n; i++) { uint32_t a = (uint32_t)heard_log[i % NHEARD_LOG].at; if (a < at0) at0 = a; }
    for (i = from; i < heard_n; i++) {
        const heard_t *g = &heard_log[i % NHEARD_LOG];
        double p = ((double)(uint32_t)g->at - at0) / six + 0.3;
        if (g->t == t && p >= 0 && p < n) o[(uint32_t)p] = g->pitch ? g->pitch : 1u;
    }
}
static void play_section(uint32_t line, int32_t key, uint32_t half, uint8_t (*o)[64])
{
    uint32_t t, from;
    if (running) btn(HB_BTN_PLAY);
    sect_set(line, key, half); run_ms(300, 0);
    from = heard_n; btn(HB_BTN_PLAY); run_ms(4.0 * 240000.0 / set.tempo + 60.0, 0); btn(HB_BTN_PLAY);
    for (t = 0; t < 4u; t++) line_heard(t, from, o[t], 64);
}
/* the sections' LINES, KEY and SPEED, on lines written by hand; and GENERATE's: one piece, never the same notes throughout */
static void lines_test(void)
{
    static const uint8_t A[16] = {60, 0, 0, 62, 0, 64, 0, 0, 65, 0, 67, 0, 0, 0, 69, 0};
    static uint8_t w[4][64], q[4][64];
    uint32_t t, i, bad, k, r;
    seq_plain(); free_keys();
    set.ntracks = 4; set.song_on = 0; set.tempo = 120; set.key_root = 0; set.mood = 1;
    for (t = 0; t < 4u; t++) {                          /* 1 a lead, 2 a bass, 3 drums, 4 a chord lane */
        seq_clear_track(t);
        tracks[t].len = 16; tracks[t].div = 1; tracks[t].mute = 0;
        for (i = 0; i < 16u; i++) { tracks[t].note[i] = A[i] ? (uint8_t)(A[i] - (t == 1u ? 24u : 0u)) : 0xFFu; tracks[t].vel[i] = 100; tracks[t].gate[i] = 4; }
        sound_preset(tracks[t].snd, sound_preset_of(t == 1u ? "SUB" : t == 2u ? "KICK 808" : t == 3u ? "PAD" : "LEAD"));
    }
    slot_type(3, KIND_PI, 0, P_CHORDS);
    for (i = 0; i < 64u && slot_get(&tracks[3].pi[0], KIND_PI, 0) != PG_WRITTEN; i++) slot_set(&tracks[3].pi[0], KIND_PI, 0, (int32_t)i);
    for (t = 0; t < 4u; t++) trk_lock[t] = KY_FREE;
    seq_preview();
    play_section(LI_WRITTEN, 0, 0, w);
    for (i = 0, bad = 0; i < 64u; i++) bad += w[0][i] != A[i % 16u];
    CHECK(!bad && (sect_who & 15u) == 1u && sect_low == 2u, "WRITTEN: the steps (%u wrong; %u, %u)", bad, sect_who, sect_low);
    play_section(LI_VARIED, 0, 0, q);
    for (i = 0, bad = 0; i < 64u; i++) {                /* (odd bars: the last beat the second's, the lead's a third up) */
        uint32_t odd = i / 16u & 1u && i % 16u >= 12u, a = A[odd ? i % 16u - 8u : i % 16u];
        bad += q[0][i] != (a && odd ? key_steps(a, 2) : a); bad += q[1][i] != (a ? a - 24u : 0u);
        bad += q[2][i] != w[2][i]; bad += (q[3][i] != 0) != (w[3][i] != 0);
    }
    CHECK(!bad, "VARIED: every other bar another ending, the bass too; the drums, the chords as written (%u wrong)", bad);
    play_section(LI_ANSWER, 0, 0, q);
    for (i = 0, bad = 0; i < 64u; i++) {
        uint32_t a = A[(i + 8u) % 16u];
        bad += q[0][i] != (a && i % 16u < 8u ? key_steps(a, 2) : a); bad += q[1][i] != w[1][i]; bad += q[2][i] != w[2][i];
    }
    CHECK(!bad, "ANSWER: the second half first, a third up; the bass as written (%u wrong)", bad);
    play_section(LI_SPARSE, 0, 0, q);
    for (i = 0, bad = 0, k = 0; i < 64u; i++) { bad += q[0][i] && q[0][i] != w[0][i]; k += q[0][i] != 0; bad += q[1][i] != w[1][i]; }
    CHECK(!bad && k == 12u, "SPARSE: every other note (%u of 24), none new (%u wrong)", k, bad);
    play_section(LI_WRITTEN, 3, 0, q);
    for (i = 0, bad = 0; i < 64u; i++) { bad += q[0][i] != (w[0][i] ? w[0][i] + 3u : 0u); bad += q[1][i] != (w[1][i] ? w[1][i] + 3u : 0u); bad += q[2][i] != w[2][i]; }
    CHECK(!bad, "KEY +3: all but the drums (%u wrong)", bad);
    play_section(LI_WRITTEN, 0, 1, q);
    for (i = 0, bad = 0; i < 64u; i++) for (t = 0; t < 3u; t++) bad += q[t][i] != (i & 1u ? 0u : w[t][i / 2u]);
    CHECK(!bad, "HALF: every step two (%u wrong)", bad);
    set.transpose = 64 + 5; play_section(LI_WRITTEN, 0, 0, q); set.transpose = 64;
    for (i = 0, bad = 0; i < 64u; i++) { bad += q[0][i] != (w[0][i] ? w[0][i] + 5u : 0u); bad += q[2][i] != w[2][i]; }
    CHECK(!bad, "the set's TRANSPOSE: all but the drums (%u wrong)", bad);
    /* the screen's second view */
    for (t = 0; t < 2u; t++) { sect_set(0, 0, 0); scene_store(t ? SC_B : SC_A); }
    home(); for (k = 0; k < 12u && ui_where() != 7u; k++) btn(HB_BTN_HOME);
    { extern uint32_t sec_view; sec_view = 0; }
    enc(HB_ENC_SELECT, 1); CHECK(ui_where() == 7u, "SELECT: SECTIONS' lines, still SECTIONS");
    enc(HB_ENC_KNOB1, -20); enc(HB_ENC_KNOB1, 3);
    enc(HB_ENC_KNOB2, 2); enc(HB_ENC_KNOB3, -5); enc(HB_ENC_KNOB4, 1);
    CHECK(scenes[SC_B].line == LI_ANSWER && scenes[SC_B].key == -5 && scenes[SC_B].half == 1 && sect_line == LI_ANSWER && sect_key == -5 && sect_half, "the knobs: B's, and heard");
    CHECK(scenes[SC_A].line == 0 && scenes[SC_A].key == 0 && !scenes[SC_A].half, "A's as they were");
    tap(BK[SC_A]); CHECK(sect_line == 0 && sect_key == 0 && !sect_half, "black key 2: A's again");
    enc(HB_ENC_SELECT, 1); CHECK(ui_where() == 8u, "SELECT again: DICE");
    enc(HB_ENC_SELECT, -1); enc(HB_ENC_SELECT, -1); CHECK(ui_where() == 7u, "and back over both");
    for (i = 0; i < 13u; i++) { scenes[SC_B].key = (int8_t)(i - 12); scenes[SC_A].key = (int8_t)i; scenes[SC_B].line = (uint8_t)(i % 4u); CHECK(seq_save() == 0, "saved"); scenes[SC_B].key = scenes[SC_A].key = 1; scenes[SC_B].line = 0; scenes[SC_B].half = 0;
        CHECK(seq_load() == 0 && scenes[SC_B].key == (int8_t)(i - 12) && scenes[SC_A].key == (int8_t)i && scenes[SC_B].line == i % 4u && scenes[SC_B].half == 1 && !scenes[SC_A].half, "saved with the set (%u)", i); }
    /* GENERATE's songs: A's chords in C, B's in D; A and the DROP as written; all home but D */
    for (k = 1; k < GS_N; k++) {
        uint32_t same = 0, tot = 0, up = 0, hf = 0;
        for (r = 0; r < 30u; r++) {
            uint32_t sc;
            set.song_on = 1; set.ntracks = 8; gen.style = (uint8_t)k; gen.complexity = 50; gen.lock = 0; gen_build_all();
            bad = scenes[SC_A].line != LI_WRITTEN || scenes[SC_DROP].line != LI_WRITTEN;
            for (sc = 0; sc < NSCENE; sc++) { bad += sc != SC_D && scenes[sc].key; bad += sc != SC_BREAK && scenes[sc].half; }
            up += scenes[SC_D].key != 0; hf += scenes[SC_BREAK].half; tot += bad;
            for (t = 0; t < 8u; t++) for (i = 0; i < NPI; i++) if (tracks[t].pi[i].type == P_CHORDS)
                same += SCB(SC_C, t)->p[NRH + i][0] != SCB(SC_A, t)->p[NRH + i][0] || SCB(SC_D, t)->p[NRH + i][0] != SCB(SC_B, t)->p[NRH + i][0];
        }
        CHECK(!tot && !same && (k == GS_AMBIENT || k == GS_DUBTECHNO ? !up && !hf : up > 2u && up < 20u && hf > 5u && hf < 25u), "%s: one piece (%u, %u; D lifted %u, the BREAK at half speed %u of 30)", STYLE_NAME[k], tot, same, up, hf);
    }
    set.song_on = 0;
}
static uint32_t song_part[6];                           /* (what differs: the tests' own look) */
static uint32_t song_sum(void)                          /* the piece, all of it that's there to hear */
{
    uint32_t h, k, i, j, n = set.ntracks, kit = kit_track() < n;
#define H(x) (h = (h ^ (uint32_t)(x)) * 16777619u)
    h = 1; H(set.tempo); H(set.key_root); H(set.mood); H(set.swing); H(n); H(kit); for (i = 0; i < X_N; i++) H(fxs[i]); song_part[0] = h;
    for (h = 1, i = 0; i < n; i++) if (stack_used(i, KIND_RH)) { H(tracks[i].len); H(tracks[i].div); for (k = 0; k < MAXSTEP; k++) { H(tracks[i].note[k]); H(tracks[i].vel[k]); H(tracks[i].gate[k]); H(tracks[i].flags[k]); } } song_part[1] = h;
    for (h = 1, i = 0; i < n; i++) for (k = 0; k < NRH + NPI + NFX; k++) {
        uint32_t kd = k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX;
        const slot_t *q = slot_of(i, kd, k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI);
        H(q->type); if (q->type) { H(q->link); H(q->when); H(q->every); H(q->chance); H(q->amount); for (j = 0; j < slot_info(kd, q->type)->np; j++) H(slot_get(q, kd, j)); for (j = 0; j < 20u; j++) H(tracks[i].xtra[k][j % sizeof tracks[i].xtra[k]]); } } song_part[2] = h;
    for (h = 1, i = 0; kit && i < NLANE; i++) { const track_t *r = TR(NTRACK + i); H(r->len); for (k = 0; k < r->len; k++) { H(r->note[k]); H(r->gate[k]); } for (k = 0; k < KSND; k++) H(lanes[i].snd[k]); H(lanes[i].mute); } song_part[3] = h;
    h = 1;
    if (set.song_on) {
        for (i = 0; i < NSONG && song[i].scene < NSCENE; i++) { H(song[i].scene); H(song[i].bars); H(song_end[i]); }
        for (k = 0; k < NSCENE; k++) {
            H(scenes[k].line); H(scenes[k].half); H(scenes[k].key);
            for (i = 0; i < n; i++) {
                if (!stack_used(i, KIND_RH)) continue;
                H(MUT(k, i)); H(SCB(k, i)->lock);
                if (i != kit_track()) for (j = 0; j < NS; j++) H(SND(k, i)[j]);
            }
        }
    }
    song_part[4] = h;
    for (h = 1, i = 0; i < n; i++) if (stack_used(i, KIND_RH) && i != kit_track()) for (j = 0; j < NS; j++) H(tracks[i].snd[j]);
    song_part[5] = h;
    for (h = 1, i = 0; i < 6u; i++) H(song_part[i]);
    return h;
#undef H
}
static void builds_test(void)
{
    uint32_t sum[NBUILD], part[NBUILD][6], i, k, r, bad = 0;
    seq_plain(); free_keys(); build_n = 0;
    home(); for (k = 0; k < 12u && ui_where() != 6u; k++) btn(HB_BTN_HOME);
    btn(HB_BTN_OCT_DOWN); CHECK(build_n == 0, "no builds: OCT- does nothing");
    { uint32_t was = urnd_at(77u); fun_t8(R_RALLY); urnd_at(77u); for (k = 0; k < 4u; k++) seq_preview(); CHECK(urnd_at(was) == 77u, "a preview (RALLY's too) leaves the builds' dice alone"); }
    for (r = 0; r < 12u; r++) {
        uint32_t cx[4] = {50, 100, 20, 101};
        build_n = 0;
        for (i = 0; i < NBUILD; i++) {
            set.song_on = i != 2u; gen.style = (uint8_t)((i * 3u + r) % GS_N); gen.complexity = (uint8_t)cx[(i + r) % 4u]; gen.density = (uint8_t)(30u + 7u * i);
            gen_tracks = 8u - i % 3u;
            down(HB_BTN_SEL); up(HB_BTN_SEL); sum[i] = song_sum(); memcpy(part[i], song_part, sizeof song_part);
        }
        for (i = NBUILD - 1u; i-- > 0;) { btn(HB_BTN_OCT_DOWN); if (build_at != i || song_sum() != sum[i]) { bad++; printf("  build %u of round %u: another song (style %u > %u, complex %u, song %u, parts:", i, r, gen.style, gen_built, gen.complexity, set.song_on); for (k = 0; k < 6u; k++) printf("%c", part[i][k] == song_part[k] ? '.' : 'X'); printf(")\n"); } }
        for (i = 1; i < NBUILD; i++) { btn(HB_BTN_OCT_UP); bad += build_at != i || song_sum() != sum[i]; }
    }
    CHECK(!bad, "OCT- and OCT+: the last 8 builds, each the very same song (%u not)", bad);
    btn(HB_BTN_OCT_UP); CHECK(build_at == NBUILD - 1u && song_sum() == sum[NBUILD - 1u], "past the last: nothing");
    btn(HB_BTN_OCT_DOWN); btn(HB_BTN_OCT_DOWN); btn(HB_BTN_SAVE);
    CHECK(builds[5].how & 32u, "SAVE: starred"); run_ms(2500, 0); shot("home-generate-builds");
    btn(HB_BTN_HOME); enc(HB_ENC_SELECT, 1); enc(HB_ENC_KNOB1, -20); enc(HB_ENC_KNOB1, 5); run_ms(6500, 0); shot("home-sections-lines"); enc(HB_ENC_SELECT, -1);
    home(); for (i = 0; i < 12u && ui_where() != 6u; i++) btn(HB_BTN_HOME);
    k = builds[5].seed;
    for (i = 0; i < 20u; i++) { down(HB_BTN_SEL); up(HB_BTN_SEL); }
    CHECK(build_n == NBUILD && builds[0].seed == k, "20 more: it's still there");
    ui_init();
    CHECK(build_n == 1u && builds[0].seed == k && build_at == NBUILD, "off and on: the star kept (%u)", build_n);
    home(); for (i = 0; i < 12u && ui_where() != 6u; i++) btn(HB_BTN_HOME);
    btn(HB_BTN_OCT_DOWN); CHECK(build_at == 0u && song_sum() == sum[5], "and it's the same song");
    btn(HB_BTN_SAVE); CHECK(!(builds[0].how & 32u), "SAVE again: no star");
    for (i = 0; i < 7u; i++) { down(HB_BTN_SEL); up(HB_BTN_SEL); btn(HB_BTN_SAVE); }
    down(HB_BTN_SEL); up(HB_BTN_SEL); btn(HB_BTN_SAVE);
    for (i = 0, k = 0; i < build_n; i++) k += builds[i].how >> 5 & 1u;
    CHECK(k == 7u, "7 stars at most (%u)", k);
    btn(HB_BTN_PLAY); run_ms(500, 0); btn(HB_BTN_OCT_DOWN); run_ms(3000, 0); btn(HB_BTN_PLAY);
    build_n = 0; build_at = NBUILD;
    /* GEN_VER: what a seed gives. If this fails, GENERATE writes otherwise than before: raise GEN_VER, put the new sums here */
    {
        static const uint32_t WANT[GS_N - 1u] = {0xA0C1C611u, 0xDC2B7F3Bu, 0x06A4CAABu, 0xB6C51D3Au, 0x97F05C35u, 0x63411A60u, 0xFA4FC776u, 0x56E96B2Du,
                                                    0x23E2E095u, 0x05064A52u, 0x7B910F0Fu};
        uint32_t off = 0;
        for (i = 1; i < GS_N; i++) {
            build_t b = {12345u + i, (uint8_t)(i | GEN_VER << 4), 50, 50, 8u | 16u, 255, 12, 0, 0};
            gen.lock = 0; build_n = 1; builds[0] = b; build_at = NBUILD; gen_step(-1);
            if (song_sum() != WANT[i - 1u]) { off++; printf("  0x%08Xu,\n", song_sum()); }
        }
        CHECK(!off && GEN_VER == 3u, "a seed's song: as at GEN_VER 3 (%u not)", off);
        {
            build_t v = {1, GS_HOUSE | (GEN_VER - 1u) << 4, 50, 50, 8, 0, 0, 0, 0};
            CHECK(!GEN_SAME(v), "an older GENERATE's star: not this one's to make"); v.style = GS_HOUSE | GEN_VER << 4;
            CHECK(GEN_SAME(v), "this one's: kept");
        }
    }
    build_n = 0; build_at = NBUILD; set.song_on = 0;
}

static void sections_test(void)
{
    uint32_t t, k, sc, bad = 0, sum[NSCENE], most = 0;
    seq_plain(); free_keys();
    { extern uint32_t sec_view; sec_view = 0; }         /* (the view it was left in) */
    CHECK(gen_tracks == 8u, "a new set: GENERATE fills 8 (%u)", gen_tracks);
    CHECK(song[0].scene == SC_A && song[1].scene == SC_B && song[2].scene == SONG_END, "a new set's song: A, B");
    home(); for (k = 0; k < 12u && ui_where() != 7u; k++) btn(HB_BTN_HOME);
    run_ms(4500, 0); shot("home-sections-none");
    enc(HB_ENC_KNOB1, -20); enc(HB_ENC_KNOB1, 1);       /* (A) */
    enc(HB_ENC_KNOB3, -1);
    CHECK(scenes[SC_A].used && MUT(SC_A, 0) && !scenes[SC_INTRO].used && scene_live == SC_A && tracks[0].mute, "nothing kept: PLAYS OFF keeps the set there, the track out of it");
    enc(HB_ENC_KNOB3, 1);
    CHECK(!MUT(SC_A, 0) && !tracks[0].mute, "and in again");
    down(HB_BTN_SEL); tap(BK[SC_DROP]); up(HB_BTN_SEL);
    CHECK(scenes[SC_DROP].used && scene_live == SC_DROP && pool_used() == pool_used(), "SEL + black key 9: the set as it is, kept in the DROP");
    set.song_on = 1; gen.style = GS_HOUSE; gen.complexity = 50; gen.lock = 0;
    home(); for (k = 0; k < 12u && ui_where() != 6u; k++) btn(HB_BTN_HOME);
    down(HB_BTN_SEL); up(HB_BTN_SEL);
    CHECK(set.ntracks == 8u, "SEL: built on 8 tracks (%u)", set.ntracks);
    for (sc = 0; sc < NSCENE; sc++) bad += !scenes[sc].used;
    CHECK(!bad, "every section written (%u not)", bad);
    btn(HB_BTN_HOME); CHECK(ui_where() == 7u, "HOME again: SECTIONS");
    enc(HB_ENC_KNOB2, -9); enc(HB_ENC_KNOB2, 1); enc(HB_ENC_KNOB1, -20);
    CHECK(ui_edit() == 1u, "KNOB 2: track 2 (%u)", ui_edit() + 1u);
    for (sc = 0; sc < NSCENE; sc++) {                   /* KNOB 1 a section, KNOB 3 both ways: that one's, no other's */
        uint32_t was[NSCENE];
        for (k = 0; k < NSCENE; k++) was[k] = MUT(k, 1);
        enc(HB_ENC_KNOB3, -1); bad += !MUT(sc, 1);
        enc(HB_ENC_KNOB3, 1); bad += MUT(sc, 1);
        for (k = 0; k < NSCENE; k++) bad += k != sc && was[k] != MUT(k, 1);
        enc(HB_ENC_KNOB1, 1);
    }
    CHECK(!bad, "a section, a track: in and out (%u wrong)", bad);
    for (k = 0; k < NSCENE; k++) { tap(BK[k]); bad += scene_live != k || LK(BK[k]) != 1; }
    CHECK(!bad, "black keys 1-11: each section heard and lit (%u wrong)", bad);
    tap(BK[SC_A]);
    for (t = 0, bad = 0; t < 8u; t++) {
        uint32_t m = MUT(SC_A, t);
        tap(WK[t]); bad += MUT(SC_A, t) == m || tracks[t].mute == m;
        if (!m) { bad += LK(WK[t]) != 2; } else bad += LK(WK[t]) != 1;
        if (!MUT(SC_A, t)) continue;
        tap(WK[t]); bad += MUT(SC_A, t) != m;
    }
    CHECK(!bad, "white keys 1-8: a track in or out of A, heard and lit (%u wrong)", bad);
    /* VARY: another version of the one chosen, the others as they were; left: back */
    for (sc = 0, bad = 0; sc < NSCENE; sc++) {
        uint32_t none = 0;
        enc(HB_ENC_KNOB1, -20); enc(HB_ENC_KNOB1, (int32_t)sc);
        for (k = 0; k < NSCENE; k++) sum[k] = scene_sum(k);
        enc(HB_ENC_KNOB4, 1); none = scene_sum(sc) == sum[sc];
        if (none) printf("  VARY left %s as it was\n", SECTION_NAME[sc]);
        bad += none; if (sc == SC_A) shot("home-sections-vary");
        for (k = 0; k < NSCENE; k++) bad += k != sc && scene_sum(k) != sum[k];
        enc(HB_ENC_KNOB4, -1); bad += scene_sum(sc) != sum[sc];
        enc(HB_ENC_KNOB4, -1); bad += scene_sum(sc) != sum[sc];
    }
    CHECK(!bad, "VARY: that section another, no other touched; left: as it was (%u wrong)", bad);
    for (t = 0; t < 8u; t++) if (MUT(SC_A, t)) scene_play(SC_A, t, 1);
    enc(HB_ENC_KNOB1, -20); enc(HB_ENC_KNOB1, 1);
    btn(HB_BTN_PLAY); run_ms(9000, 0); enc(HB_ENC_KNOB2, 2); run_ms(1600, 0); shot("home-sections");
    btn(HB_BTN_PLAY);
    home(); for (k = 0; k < 12u && ui_where() != 4u; k++) btn(HB_BTN_HOME);
    enc(HB_ENC_KNOB3, 40); run_ms(1600, 0); shot("home-scenes-eleven"); enc(HB_ENC_KNOB3, -40);
    home(); for (k = 0; k < 12u && ui_where() != 5u; k++) btn(HB_BTN_HOME);
    run_ms(100, 0); shot("home-song-eleven");
    btn(HB_BTN_HOME); run_ms(100, 0); shot("home-generate-eleven");
    home(); for (k = 0; k < 12u && ui_where() != 7u; k++) btn(HB_BTN_HOME);
    /* A's knobs go to A2 too, but for A2's own; B's and B2's not */
    {
        uint32_t b = 0, a2 = 0, tb = NTRACK;
        for (t = 0; t < 8u; t++) if (gen.part[t] == PART_BASS && tb == NTRACK) tb = t;
        tap(BK[SC_A]); choose(tb % NTRACK); btn(HB_BTN_ENV);
        a2 = SND(SC_A, tb)[S_LEVEL] == SND(SC_A2, tb)[S_LEVEL]; b = SND(SC_B, tb)[S_LEVEL];
        enc(HB_ENC_KNOB2, SND(SC_A, tb)[S_LEVEL] > 60 ? -9 : 9);
        CHECK(tb < NTRACK && a2 && SND(SC_A, tb)[S_LEVEL] == tracks[tb].snd[S_LEVEL] && SND(SC_A2, tb)[S_LEVEL] == tracks[tb].snd[S_LEVEL] && SND(SC_B, tb)[S_LEVEL] == b,
              "SONG ON, A: a knob turned, in A and A2 (%u), not in B", SND(SC_A2, tb)[S_LEVEL]);
        { scb_t q = *SCB(SC_A2, tb); q.snd[S_LEVEL] = 11; CHECK(scene_put(SC_A2, tb, &q) == 0, "A2's level its own"); }
        enc(HB_ENC_KNOB2, -3);
        CHECK(SND(SC_A2, tb)[S_LEVEL] == 11 && SND(SC_A, tb)[S_LEVEL] == tracks[tb].snd[S_LEVEL], "A's knob again: A2's own stays (%u)", SND(SC_A2, tb)[S_LEVEL]);
    }
    /* every style: the sections what their names say; they fit, with room for your own */
    for (k = 1; k < GS_N; k++) {
        uint32_t r, a2 = 0, b2 = 0, dr = 0, beat = 0, c = 0, d = 0, n, pad = 0, empty = 0, more = 0, swarms = 0;
        for (r = 0; r < 24u; r++) {
            uint32_t on[NSCENE];
            set.song_on = 1; set.ntracks = 8; gen.style = (uint8_t)k; gen.complexity = r % 3u == 0u ? 50u : r % 3u == 1u ? 100u : 101u; gen_build_all();
            if ((n = pool_used()) > most) most = n;
            if (k != GS_AMBIENT && gen.complexity == 50u) {  /* (4 parts of the style's own, then the extras) */
                uint32_t own = 0, sw = 0;
                for (t = 0; t < 8u; t++) if (gen.part[t] < PART_N && gen.part[t] != PART_KICK && gen.part[t] != PART_HAT) { if (own++ >= 4u) swarms += sw && SND(SC_DROP, t)[S_ENGINE] == E_SWARM; else sw |= SND(SC_DROP, t)[S_ENGINE] == E_SWARM; }
            }
            for (sc = 0; sc < NSCENE; sc++) for (t = 0, on[sc] = 0; t < 8u; t++) on[sc] += !MUT(sc, t) && (t == kit_track() || stack_used(t, KIND_RH));
            for (sc = 0; sc < NSCENE; sc++) empty += !scenes[sc].used || !on[sc];
            if (k == GS_AMBIENT) continue;
            a2 += !scene_differ(SC_A, SC_A2); b2 += !scene_differ(SC_B, SC_B2);
            dr += on[SC_DROP] < on[SC_A] || on[SC_DROP] < on[SC_B];
            more += on[SC_INTRO] >= on[SC_A] || on[SC_OUTRO] > on[SC_A];
            c += !scene_differ(SC_C, SC_A) || !scene_differ(SC_C, SC_B); d += !scene_differ(SC_D, SC_DROP) || !scene_differ(SC_D, SC_A);
            for (t = 0; t < 8u; t++) {
                beat += gen.part[t] == PART_KICK && (!MUT(SC_BREAK, t) || !MUT(SC_BUILD, t) || !MUT(SC_INTRO, t) || MUT(SC_DROP, t) || MUT(SC_A, t));
                pad += gen.part[t] == PART_PAD && MUT(SC_BREAK, t);
            }
        }
        CHECK(!swarms, "%s: no extra part on SWARM beside another (%u)", STYLE_NAME[k], swarms);
        CHECK(!empty && !a2 && !b2 && !dr && !beat && !pad && !more && !c && !d, "%s: 24 builds, its sections as named (%u %u %u %u %u %u %u %u %u)", STYLE_NAME[k], empty, a2, b2, dr, beat, pad, more, c, d);
    }
    /* room to breathe: few parts at a time, one hook and the other lines made from it, B without it */
    for (k = 2; k < GS_N; k++) {
        uint32_t r, a = 0, d = 0, hk = 0, un = 0, dr = 0;
        for (r = 0; r < 24u; r++) {
            uint32_t h = NTRACK, tops = 0, q, v;
            set.song_on = 1; set.ntracks = 8; gen.style = (uint8_t)k; gen.complexity = 50; gen_build_all();
            for (sc = 0; sc < NSCENE; sc++) {
                for (t = 0, q = 0; t < 8u; t++) q += !MUT(sc, t) && gen.part[t] != PART_KICK && gen.part[t] != PART_HAT;
                if (sc == SC_A) a += q > (k == GS_ACID ? 4u : 3u);
                if (sc == SC_DROP) dr += q > 5u;
                d += q > 5u;
            }
            for (t = 0; t < 8u; t++) if (gen.part[t] == PART_LEAD || gen.part[t] == PART_BELL) { if (h == NTRACK) { h = t; hk += !MUT(SC_B, t) || MUT(SC_A, t); } else tops |= 1u << t; }
            for (t = 0; t < 8u; t++) if (tops >> t & 1u && tracks[t].len == tracks[h].len && tracks[t].div == tracks[h].div)
                for (q = 0, v = 0; q < 32u && q < tracks[t].len; q++) if (tracks[t].note[q] <= 127u) {
                    if (stx[t].cond[q]) v += tracks[h].note[q] <= 127u;   /* (the answer: only where the hook rests) */
                    else v += tracks[h].note[q] > 127u;                   /* (along with it: only where it plays) */
                    un += v; v = 0;
                }
        }
        if (k == GS_HOUSE) {                            /* ENDLESS builds the hook again: the others from the new one */
            uint32_t h = 0, q, o = 0;
            while (h < 7u && gen.part[h] != PART_LEAD && gen.part[h] != PART_BELL) h++;
            for (r = 0; r < 8u; r++) { gen_build(h); for (t = h + 1u; t < 6u; t++) for (q = 0; q < 32u; q++) if (tracks[t].note[q] <= 127u) o += stx[t].cond[q] ? tracks[h].note[q] <= 127u : tracks[h].note[q] > 127u; }
            CHECK(!o, "the hook built again: its answer still in its rests, the line along still with it (%u)", o);
        }
        CHECK(!a && !d && !dr && !hk && !un, "%s: three parts and the beat in A, five at most anywhere, the hook in A and not in B, the other lines its own (%u %u %u %u %u)", STYLE_NAME[k], a, dr, d, hk, un);
    }
    CHECK(most <= NSCB - 6u, "at most %u of the pool's %u blocks", most, NSCB);
    printf("  (the sections: up to %u of %u blocks)\n", most, NSCB);
    /* no room: said, nothing lost */
    gen.style = GS_TECHNO; gen.complexity = 50; gen_build_all();
    {
        uint32_t room = 0, i;
        for (i = 0; i < 40u && !room; i++) {
            sc = i % NSCENE;
            for (k = 0; k < NSCENE; k++) sum[k] = scene_sum(k);
            for (t = 0; t < 8u; t++) tracks[t].snd[S_LEVEL] = (uint8_t)(1u + i * 2u);
            if (scene_store(sc)) room = 1u;
            for (k = 0, bad = 0; k < NSCENE; k++) bad += k != sc && scene_sum(k) != sum[k];
        }
        CHECK(room && !bad, "eleven sections all their own: no room, said; the others as they were");
        home(); for (k = 0; k < 12u && ui_where() != 7u; k++) btn(HB_BTN_HOME);
        for (t = 0; t < 8u; t++) tracks[t].snd[S_LEVEL] = 99;
        down(HB_BTN_SEL); tap(BK[sc]); up(HB_BTN_SEL); run_ms(100, 0); shot("home-sections-room");
    }
    for (k = 1; k < GS_N; k++) {                        /* SONG OFF: every track filled too (AMBIENT its two) */
        uint32_t f = 0;
        set.song_on = 0; set.ntracks = 8; gen.style = (uint8_t)k; gen_build_all();
        for (t = 0; t < 8u; t++) f += gen.part[t] < PART_N && (t == kit_track() || stack_used(t, KIND_RH));
        CHECK(k == GS_AMBIENT ? f == 2u : f == 8u, "%s, SONG OFF: %u tracks filled", STYLE_NAME[k], f);
    }
    /* saved and loaded: each section as it was */
    set.song_on = 1; gen.style = GS_IDM; gen_build_all();
    for (k = 0; k < NSCENE; k++) sum[k] = scene_sum(k);
    CHECK(seq_save() == 0, "saved"); gen_tracks = 3; scene_free(); memset(scb, 0, sizeof scb); memset(kscb, 0, sizeof kscb);
    CHECK(seq_load() == 0 && gen_tracks == 8u, "TRACKS saved (%u)", gen_tracks);
    for (k = 0, bad = 0; k < NSCENE; k++) bad += !scenes[k].used || scene_sum(k) != sum[k];
    CHECK(!bad && gen_built == GS_IDM, "the eleven sections as saved (%u not)", bad);
    for (sc = 0; sc < 2u; sc++) {                       /* a set from before, with four scenes: GENERATE's by their names; yours, A-D */
        static const uint8_t F4[2][4] = {{SC_INTRO, SC_A, SC_B, SC_BREAK}, {SC_A, SC_B, SC_C, SC_D}};
        uint32_t others = 0;
        CHECK(seq_load() == 0, "loaded");
        song[0].scene = F4[sc][3]; song[1].scene = F4[sc][2]; song[2].scene = SONG_END;
        CHECK(seq_save() == 0, "saved");
        bank_n = seq_old_head(bank, 0x3851534Fu, F4[0], sc ? 0u : 15u);   /* (always these four in it) */
        if (sc) for (k = 0; k < NSCENE; k++) sum[k] = scene_sum(k);
        scene_free();
        CHECK(seq_load() == 0, "a set with four scenes loads");
        for (k = 0, bad = 0; k < 4u; k++) for (t = 0; t < NTRACK; t++) bad += !scenes[F4[sc][k]].used;
        for (k = 0; k < NSCENE; k++) others += scenes[k].used;
        CHECK(!bad && others == 4u, "%s (%u, %u)", sc ? "yours: A, B, C, D" : "GENERATE's: INTRO, A, B, BREAK", bad, others);
        if (!sc) CHECK(song[0].scene == SC_BREAK && song[1].scene == SC_B && song[2].scene == SONG_END, "its song the same (%u %u %u)", song[0].scene, song[1].scene, song[2].scene);
        CHECK(set.scene_a == F4[sc][0] && set.scene_b == F4[sc][1], "its crossfader too");
        bank_n = 0;
        if (!sc) { set.song_on = 1; gen.style = GS_IDM; gen_build_all(); CHECK(seq_save() == 0, "saved"); }
    }
    set.song_on = 0;
}

int main(int argc, char **argv)
{
    char wavpath[512];
    uint32_t s, k, l;
    FILE *f;
    if (argc > 1) outdir = argv[1];
    if (getenv("OSS_TEXTS")) { tx_dump(put_line); return 0; }   /* (the texts as read back: run_host.sh, packed and not) */

    host.abi = HB_ABI; host.size = sizeof host;
    host.ms = h_ms; host.ticks = h_ticks; host.log = h_log; host.log_u32 = h_log_u32;
    host.fill = h_fill; host.text = h_text; host.led = h_led; host.rand = h_rand; host.load = h_load; host.save = h_save;
    host.midi_send = h_midi_send; host.midi_out = h_midi_out; host.master = h_master; host.blit = h_blit;
    host.bank_load = h_bank_load; host.bank_save = h_bank_save;
    host.bank_load_n = h_bank_load_n; host.bank_save_n = h_bank_save_n;

    wav_cap = FS * 2u * 12u;
    wav = malloc(wav_cap * sizeof *wav);
    CHECK(M.flags == (HB_F_SCREEN | HB_F_PANEL | HB_F_MIDI_RT | HB_F_SELHOME), "the module must own the screen and the panel, take clock before its render, and leave fm1-dock SEL + HOME held (its HOME held is its own)");
    CHECK(M.init(&host) == 0, "init");
    M.draw(1);
    CHECK(tracks[0].rh[0].type == R_STEPS && tracks[0].pi[0].type == R_STEPS && !tracks[0].fx[0].type && !tracks[1].rh[0].type
          && route_count() == 0 && set.view == VIEW_ROLL, "a fresh start: one plain track, nothing routed, the piano roll");
    CHECK(disp[0][0].kind == K_WRITTEN && disp[0][0].played == 48 && disp[0][14].played == 55, "track 1 plays exactly what's written");
    if (getenv("OSS_NOISE")) { noise_probe(); return 0; }
    if (getenv("OSS_BENCH")) { bench(); return 0; }   /* (a look at the noise floor, then out) */
    if (getenv("OSS_MOD_TEST")) { seq_demo(); free_keys(); modsrc_test(); printf(fails ? "FAILED\n" : "mods: all good\n"); return 0; }
    if (getenv("OSS_BUILDT")) { seq_demo(); free_keys(); lines_test(); builds_test(); return 0; }
    if (getenv("OSS_SONGT")) { seq_demo(); free_keys(); song_test(); sections_test(); lines_test(); builds_test(); printf(fails ? "FAILED\n" : "song: all good\n"); return 0; }
    if (getenv("OSS_ROS_SHOTS")) { seq_demo(); free_keys(); roster_shots(); return 0; }   /* (LFO's ROSTER's screens) */
    if (getenv("OSS_AMB_SHOTS")) { seq_demo(); free_keys(); ambient_shots(); return 0; }   /* (the ambient pages' screens) */
    if (getenv("OSS_LOUD2")) { seq_demo(); free_keys(); loud_probe(); return 0; }   /* (how loud the sounds can get) */
    if (getenv("OSS_SYNTH")) { seq_demo(); free_keys(); synth_probe(); return 0; }   /* (the new engines, heard) */
    if (getenv("OSS_GUIDE_SHOTS")) { seq_demo(); free_keys(); guide_shots(); return 0; }   /* (the guide's pictures) */
    if (getenv("OSS_CTX_LEVELS")) { seq_demo(); free_keys(); ctx_levels((uint32_t)atoi(getenv("OSS_CTX_LEVELS"))); return 0; }
    if (getenv("OSS_SND_TEST")) { seq_demo(); free_keys(); snd_test(getenv("OSS_SND_TEST")); return 0; }
    if (getenv("OSS_REC_LEVELS")) { seq_demo(); free_keys(); rec_levels(); return 0; }
    if (getenv("OSS_GENRE_WAV")) { seq_demo(); free_keys(); genre_wavs(getenv("OSS_GENRE_WAV")); return 0; }   /* (the styles, to hear) */
    if (getenv("OSS_LOCK_SHOTS")) { seq_demo(); free_keys(); lock_shots(); return 0; }   /* (locks, TRIG, LOCKS) */
    if (getenv("OSS_WRITE_SHOTS")) { seq_demo(); free_keys(); write_shots(); return 0; }   /* (SEQ > WRITE's pages) */
    if (getenv("OSS_ENGINE_SHOTS")) { seq_demo(); free_keys(); engine_shots(); return 0; }   /* (the new engines' pages) */
    if (getenv("OSS_GEN")) { seq_demo(); free_keys(); gen_test(); printf(fails ? "FAILED\n" : "gen: all good\n"); return 0; }
    if (getenv("OSS_FUN")) { seq_demo(); free_keys(); if (strchr(getenv("OSS_FUN"), 'r')) fun_rhythm_test(); if (strchr(getenv("OSS_FUN"), 'p')) fun_pitch_test(); if (strchr(getenv("OSS_FUN"), 'x')) fun_fx_test(); if (strchr(getenv("OSS_FUN"), 'm')) fun_mod_test(); if (strchr(getenv("OSS_FUN"), 'k')) { fx_more_test(); fx_lot2_test(); fx_lot3_test(); lot4_test(); lot5_test(); lot6_test(); lot7_test(); lot8_test(); lot9_test(); lot10_test(); lot11_test(); lot12_test(); } printf(fails ? "FAILED\n" : "fun: all good\n"); return 0; }   /* (the fifth lot alone) */
    seq_demo(); free_keys();                            /* (the tests: the demo set, its notes as the modules give them) */
    set.view = VIEW_BARS;

    /* 1. the default set, as written */
    CHECK(disp[0][0].kind == K_CHANGED && disp[0][0].written == 48 && disp[0][0].played == 55 && disp[0][0].by == BY(KIND_FX, F_SHIFT),
          "track 1 step 1: C3 moved to G3 by SHIFT (kind %u %u > %u by %u)", disp[0][0].kind, disp[0][0].written, disp[0][0].played, disp[0][0].by);
    CHECK(disp[0][2].kind == K_WRITTEN && disp[0][2].played == 51, "track 1 step 3: D#3 as written");
    CHECK(disp[0][1].kind == K_NONE, "track 1 step 2: a rest");
    {
        uint8_t a[16], b[16];
        uint32_t want = 0;
        rhythm_preview(1, 0, a, 16); rhythm_preview(1, 1, b, 16);
        for (s = 0; s < 16; s++) want += a[s] != b[s];
        CHECK(count_hits(1) == want, "track 2: EUCLID XOR RANDOM: %u hits, want %u", count_hits(1), want);
        rhythm_preview(2, 0, a, 16); rhythm_preview(2, 1, b, 16);
        for (s = 0; s < 16; s++) if (a[s] && !b[s]) CHECK(disp[2][s].kind == K_DROPPED && disp[2][s].by == BY(KIND_RH, R_EUCLID), "track 3 step %u: AND drops it", s + 1);
    }
    for (s = 0; s < 16; s++)
        if (disp[2][s].kind == K_WRITTEN || disp[2][s].kind == K_CHANGED) {
            uint8_t p = disp[2][s].played;
            CHECK(p == 60 || p == 63 || p == 67 || p == 65 || p == 62, "track 3: PICK plays only the written notes (got %u)", p);
        }
    CHECK(track_len(3) == 32, "track 4: 32 steps");
    shot("home-stopped");

    /* 2. every rhythm link, on a track of our own: STEPS (every other step) and EUCLID (5 of 16) */
    clear_track(7);
    for (s = 0; s < 16; s += 2) tracks[7].note[s] = 60;
    slot_add(7, KIND_RH); slot_add(7, KIND_RH); slot_type(7, KIND_RH, 1, R_EUCLID);
    slot_add(7, KIND_PI);
    for (l = 0; l < L_FLIP; l++) {
        uint8_t a[16], b[16];
        tracks[7].rh[1].link = (uint8_t)l;
        seq_preview();
        rhythm_preview(7, 0, a, 16); rhythm_preview(7, 1, b, 16);
        for (s = 0; s < 16; s++) {
            int want = l == L_OR ? a[s] || b[s] : l == L_AND ? a[s] && b[s] : l == L_XOR ? a[s] != b[s] : a[s] && !b[s];
            int got = disp[7][s].kind == K_WRITTEN || disp[7][s].kind == K_CHANGED || disp[7][s].kind == K_ADDED;
            CHECK(got == want, "rhythm %s, step %u: %d, want %d", RLINK_NAME[l], s + 1, got, want);
            if (got && !a[s]) CHECK(disp[7][s].kind == K_ADDED, "rhythm %s step %u: added", RLINK_NAME[l], s + 1);
        }
    }
    /* pitch ALT: every other hit takes B's note */
    tracks[7].rh[1].link = L_AND; slot_type(7, KIND_RH, 1, 0);
    slot_add(7, KIND_PI); slot_type(7, KIND_PI, 1, P_RANDOM);
    slot_set(&tracks[7].pi[1], KIND_PI, 0, 72); slot_set(&tracks[7].pi[1], KIND_PI, 1, 72);
    for (s = 0; s < MAXSTEP; s++) tracks[7].pi[1].notes[s] = 72;
    tracks[7].pi[1].link = L_ALT;
    seq_preview();
    CHECK(disp[7][0].played == 60 && disp[7][2].played == 72 && disp[7][4].played == 60, "pitch ALT: 60 72 60 (%u %u %u)",
          disp[7][0].played, disp[7][2].played, disp[7][4].played);
    tracks[7].pi[1].link = L_ADD;                       /* ADD: B's offset from its LOW (72 - 72 = 0) */
    seq_preview();
    CHECK(disp[7][2].played == 60, "pitch ADD with no offset");
    slot_set(&tracks[7].pi[1], KIND_PI, 0, 60);         /* LOW 60, the note 72: +12 */
    seq_preview();
    CHECK(disp[7][2].played == 72 && disp[7][2].kind == K_CHANGED && disp[7][2].by == BY(KIND_PI, P_RANDOM), "pitch ADD +12");

    /* 3. WHEN: a SCALE (C major) on every 2nd pass, over a C#4 on every step */
    clear_track(6);
    slot_add(6, KIND_RH); slot_type(6, KIND_RH, 0, R_EUCLID);
    slot_set(&tracks[6].rh[0], KIND_RH, 0, 16);
    slot_add(6, KIND_PI); slot_type(6, KIND_PI, 0, P_RANDOM);
    slot_set(&tracks[6].pi[0], KIND_PI, 0, 61); slot_set(&tracks[6].pi[0], KIND_PI, 1, 61);
    slot_add(6, KIND_FX); slot_type(6, KIND_FX, 0, F_SCALE); slot_set(&tracks[6].fx[0], KIND_FX, 1, 1);
    tracks[6].fx[0].when = W_EVERY; tracks[6].fx[0].every = 2;
    for (s = 0; s < MAXSTEP; s++) tracks[6].pi[0].notes[s] = 61;
    set.ntracks = 8;
    seq_preview();
    btn(HB_BTN_PLAY);
    CHECK(running, "PLAY starts it");
    CHECK(disp[6][0].played == 61, "WHEN EVERY 2: pass 1 untouched (%u)", disp[6][0].played);
    run_ms(2000, 0);
    CHECK(disp[6][0].played == 60 && disp[6][0].by == BY(KIND_FX, F_SCALE), "WHEN EVERY 2: pass 2 in the scale (%u)", disp[6][0].played);
    btn(HB_BTN_PLAY);

    /* every track sounds, each on its own voice, with its own sound */
    {
        uint32_t t;
        for (t = 0; t < 4; t++) played[t] = 0;
        btn(HB_BTN_PLAY);
        run_ms(4000, 1);
        btn(HB_BTN_PLAY);
        for (t = 0; t < 4; t++) CHECK(played[t] && tracks[t].dest == DEST_VOICE, "track %u reaches its voice", t + 1);
        CHECK(tracks[1].snd[A_CUTOFF] != tracks[0].snd[A_CUTOFF], "track 2 has a sound of its own");
        played[1] = 0;
        tracks[1].dest = DEST_OFF;
        btn(HB_BTN_PLAY); run_ms(2000, 0); btn(HB_BTN_PLAY);
        CHECK(!played[1], "OUTPUT OFF: track 2's voice is silent");
        tracks[1].dest = DEST_VOICE;
    }

    /* 4. FLIP evolves: track 4's random hits flip its euclid's steps, for good */
    {
        uint32_t flipped = 0, i;
        for (s = 0; s < 16; s++) tracks[3].rh[0].bits[s] = 0;
        btn(HB_BTN_PLAY);
        for (i = 0; i < 80; i++) {                      /* (a step can flip back: watch it as it plays) */
            run_ms(100, 1);
            for (s = 0; s < 16; s++) flipped += tracks[3].rh[0].bits[s] != 0;
        }
        CHECK(flipped > 0, "FLIP: the euclid's steps changed for good");
    }
    modules_test();
    sound_test();
    fx_test();
    chain_test();
    gen_test();
    drumkit_test();
    pics_test();
    audit_test();
    clear_test();
    kit_test();
    midi_test();
    skin_test();
    ambient_test();
    dice_morph_test();
    engines_test();
    seqwrite_test();
    plock_test();
    chord_test();
    qol_test();
    stuck_test();
    play_test();
    four_test();
    harmony_test();
    breaks_test();
    help_test();
    fun_rhythm_test();
    fun_pitch_test();
    fun_fx_test();
    fun_mod_test();
    chip_voice_test();
    steady_key_test();
    shot("home-8");
    set.ntracks = 1; run_ms(100, 0); shot("home-1");
    set.ntracks = 2; run_ms(100, 0); shot("home-2");
    set.ntracks = 4;
    clear_track(6); clear_track(7);
    seq_preview();

    /* 5. HOME: ALGORITHM and the black keys pick the track; their lights show which */
    if (running) btn(HB_BTN_PLAY);                      /* (stopped, from here) */
    run_ms(20, 0);
    CHECK(!running, "PLAY stops it");
    shot("home");
    down(HB_BTN_SEL); shot("x-sel-home"); up(HB_BTN_SEL);
    CHECK(LK(BK[0]) == 1 && LK(BK[1]) == 2 && LK(BK[3]) == 2 && LK(BK[4]) == 0 && leds[HB_BTN_HOME] == 1,
          "HOME: track 1 bright, 2-4 dim, 5 dark; HOME lit (%u %u %u %u)", LK(BK[0]), LK(BK[1]), LK(BK[3]), LK(BK[4]));
    enc(HB_ENC_ALGORITHM, 1);
    CHECK(LK(BK[1]) == 1 && LK(BK[0]) == 2, "ALGORITHM: track 2");
    tap(BK[2]);
    CHECK(LK(BK[2]) == 1, "black key 3: track 3");
    tap(BK[6]);
    CHECK(LK(BK[2]) == 1, "black key 7: not in use, track 3 stays");
    tap(BK[0]);

    /* 6. SEQ: the white keys are the steps */
    btn(HB_BTN_SEQ);
    CHECK(leds[HB_BTN_SEQ] == 1 && leds[HB_BTN_HOME] == 0, "SEQ lit, HOME not");
    CHECK(LK(WK[0]) == 2 && LK(WK[1]) == 0 && LK(WK[2]) == 2, "a note: dim; a rest: dark (%u %u %u)", LK(WK[0]), LK(WK[1]), LK(WK[2]));
    tap(WK[1]);
    CHECK(tracks[0].note[1] == 48, "a tap on a rest: a note (the track's first, C3) (%u)", tracks[0].note[1]);
    CHECK(LK(WK[1]) == 2, "and its light");
    tap(WK[1]);
    CHECK(tracks[0].note[1] == REST, "a tap on a note: a rest");
    key(WK[3], 1); run_ms(20, 0);
    enc(HB_ENC_KNOB1, 5);
    shot("seq-held");
    key(WK[3], 0); run_ms(20, 0);
    CHECK(tracks[0].note[3] == 53, "held + KNOB 1: its note (C3 + 5 = F3), and it stays (%u)", tracks[0].note[3]);
    tap(WK[3]);
    CHECK(tracks[0].note[3] == REST, "tapped again: off");
    key(WK[0], 1); key(WK[2], 1); run_ms(20, 0);
    enc(HB_ENC_KNOB2, -20);
    key(WK[0], 0); key(WK[2], 0); run_ms(20, 0);
    CHECK(tracks[0].vel[0] == 80 && tracks[0].vel[2] == 80 && tracks[0].note[0] == 48, "two held + KNOB 2: both velocities (%u %u)", tracks[0].vel[0], tracks[0].vel[2]);
    key(WK[0], 1); run_ms(20, 0);                      /* a step's own pages: SELECT while it is held */
    enc(HB_ENC_KNOB4, 1);
    enc(HB_ENC_SELECT, 1);
    enc(HB_ENC_KNOB1, 1); enc(HB_ENC_KNOB2, -30); enc(HB_ENC_KNOB3, 12);
    shot("seq-held-2");
    enc(HB_ENC_SELECT, 1); enc(HB_ENC_SELECT, 1);      /* (past TRIG) */
    enc(HB_ENC_KNOB1, 90); enc(HB_ENC_KNOB2, 30);
    key(WK[0], 0); run_ms(20, 0);
    CHECK(tracks[0].flags[0] == (ST_ACCENT | ST_SLIDE) && tracks[0].miss[0] == 30 && tracks[0].late[0] == 12,
          "held, page 1: ACCENT; page 2: SLIDE, CHANCE 70%%, LATE (%u %u %u)", tracks[0].flags[0], tracks[0].miss[0], tracks[0].late[0]);
    CHECK(tracks[0].lockc[0] == 90 && tracks[0].lockd[0] == 30, "page 4: its own CUTOFF and DECAY (%u %u)", tracks[0].lockc[0], tracks[0].lockd[0]);
    key(WK[0], 1); run_ms(20, 0);
    enc(HB_ENC_SELECT, -9);                             /* (the pages stay where they were: back to STEP) */
    enc(HB_ENC_KNOB1, -127); enc(HB_ENC_KNOB2, -127); enc(HB_ENC_KNOB3, -127); enc(HB_ENC_KNOB4, -1);
    key(WK[0], 0); run_ms(20, 0);
    CHECK(tracks[0].note[0] == 0 && tracks[0].vel[0] == 1, "held again, SELECT back: STEP (%u)", tracks[0].note[0]);
    tracks[0].note[0] = 48; tracks[0].vel[0] = 80; tracks[0].gate[0] = 8;
    tracks[0].flags[0] = 0; tracks[0].miss[0] = 0; tracks[0].late[0] = 0; tracks[0].lockc[0] = 0; tracks[0].lockd[0] = 0;
    btn(HB_BTN_PLAY);
    run_ms(700, 0);
    CHECK(LK(WK[pos[0] % 16u]) == 1, "playing: the playhead's key bright");
    shot("seq");
    if (set.view == VIEW_BARS && track_len(0) == 16u) {   /* the bars: each step's note on top, inverted where a module changed it */
        uint32_t c, ok = 1;
        for (c = 0; c < 16u; c++) {
            uint8_t k = disp[0][c].kind;
            int inv = screen[26 * 240 + 8 + (int)c * 14] != screen[26 * 240 + 0];
            if ((k == K_CHANGED || k == K_ADDED) != inv) ok = 0;
        }
        CHECK(ok, "SEQ's bars: a changed or added note's name inverted, the rest not");
    }
    btn(HB_BTN_PLAY);
    enc(HB_ENC_ALGORITHM, 3);                           /* track 4: 32 steps */
    CHECK(leds[HB_BTN_OCT_UP] == 1 && leds[HB_BTN_OCT_DOWN] == 0, "OCT+ lit: more steps that way");
    btn(HB_BTN_OCT_UP);
    CHECK(leds[HB_BTN_OCT_UP] == 0 && leds[HB_BTN_OCT_DOWN] == 1, "OCT+: steps 17-32");
    tap(WK[0]);
    CHECK(tracks[3].note[16] <= 127u, "white key 1 on page 2: step 17");
    shot("seq-page-2");
    tap(WK[0]);
    btn(HB_BTN_OCT_DOWN);
    down(HB_BTN_SEL); shot("x-sel-seq"); up(HB_BTN_SEL);
    btn(HB_BTN_SEQ);                                    /* again: VIEW */
    for (k = 0; k < VIEW_N; k++) {
        static const char *const V[VIEW_N] = {"list", "grid", "bars", "roll"};
        set.view = (uint8_t)k;                          /* (VIEW's knob 1) */
        run_ms(60, 0);
        shot(V[k]);
    }
    set.view = VIEW_BARS;
    enc(HB_ENC_KNOB2, 1);                               /* ZOOM 32 */
    shot("bars-32");
    enc(HB_ENC_ALGORITHM, -3);
    tracks[0].len = 128;                                /* 128 steps: the zoom */
    for (s = 16; s < 128; s++) tracks[0].note[s] = tracks[0].note[s % 16];
    seq_preview();
    enc(HB_ENC_KNOB2, 3); run_ms(60, 0); shot("bars-128");
    enc(HB_ENC_KNOB2, -3);
    tracks[0].len = 16;
    for (s = 16; s < 128; s++) tracks[0].note[s] = REST;
    seq_preview();

    /* 7. EDIT: the black keys pick the slot, PRESETS what's in it, SELECT its pages */
    enc(HB_ENC_ALGORITHM, 1);                           /* track 2: EUCLID XOR RANDOM + RANDOM > CHANCE > SCALE */
    btn(HB_BTN_EDIT);
    CHECK(ui_where() == (7u << 8), "EDIT: the CHAIN first (%04X)", ui_where());
    tap(BK[0]);                                         /* rhythm 1 */
    shot("chain");
    down(HB_BTN_SEL); shot("x-sel-chain"); up(HB_BTN_SEL);
    CHECK(LK(BK[0]) == 1 && LK(BK[1]) == 2 && LK(BK[2]) == 0 && LK(BK[5]) == 2 && LK(BK[6]) == 0 && LK(BK[3]) == 2 && LK(BK[8]) == 0,
          "CHAIN: rhythm 1 bright, rhythm 2 dim, rhythm 3 dark, pitch 1 dim, pitch 2 dark, FX 1 dim, FX 3 dark");
    tap(BK[1]);                                         /* rhythm 2: RANDOM */
    btn(HB_BTN_EDIT);
    CHECK(ui_where() == (2u << 8 | 0u), "EDIT again: rhythm 2's own pages (%04X)", ui_where());
    shot("edit");
    enc(HB_ENC_SELECT, 3);                              /* past its two pages of knobs and its FEEL: its LINK */
    shot("edit-link");
    enc(HB_ENC_KNOB1, 1);
    CHECK(tracks[1].rh[1].link == L_NOT, "LINK page, KNOB 1: XOR > NOT (%u)", tracks[1].rh[1].link);
    enc(HB_ENC_KNOB1, -1);
    enc(HB_ENC_SELECT, 5);
    shot("edit-how");
    tap(BK[0]);                                         /* rhythm 1: EUCLID > EMPTY */
    turn(HB_ENC_PRESETS, -5);
    CHECK(tracks[1].rh[0].type == 0 && tracks[1].rh[1].type == R_RANDOM, "PRESETS to EMPTY: rhythm 1 empty, RANDOM stays in 2");
    CHECK(LK(BK[0]) == 1 && LK(BK[1]) == 2, "its light: chosen; RANDOM's: dim");
    shot("edit-empty");
    enc(HB_ENC_PRESETS, 2); run_ms(200, 0);
    CHECK(tracks[1].rh[0].type == R_EUCLID, "PRESETS back: EUCLID");
    CHECK(ui_pick() != 0u, "PRESETS: the list open");
    btn(HB_BTN_EDIT);                                   /* (EDIT: the list closed, EUCLID kept) */
    CHECK(ui_pick() == 0u && ui_where() >> 8 == 2u && tracks[1].rh[0].type == R_EUCLID, "EDIT: the list closed, EUCLID kept");
    tap(BK[7]);                                         /* pitch 3, with pitch 2 empty */
    enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, 1); run_ms(200, 0);
    CHECK(tracks[1].pi[2].type == P_STEPS && tracks[1].pi[1].type == 0, "PRESETS on pitch 3: STEPS there, a gap before it");
    CHECK(slot_before(1, KIND_PI, 2) == 0, "its link joins pitch 1");
    enc(HB_ENC_PRESETS, -1);

    /* 8. FX: the first four black keys */
    btn(HB_BTN_FX);
    tap(BK[1]);                                         /* FX 2: SCALE */
    enc(HB_ENC_SELECT, 3);                              /* past its two pages of knobs and its REACH: its WHEN */
    shot("fx-when");
    enc(HB_ENC_KNOB1, 1);
    CHECK(tracks[1].fx[1].when == W_SOMETIMES, "WHEN page, KNOB 1: ON > SOMETIMES (%u)", tracks[1].fx[1].when);
    enc(HB_ENC_KNOB1, -1);
    btn(HB_BTN_ENV); btn(HB_BTN_ENV); btn(HB_BTN_ENV);  /* ENV, again, again: the filter */
    shot("env");
    btn(HB_BTN_GLO); shot("glo");
    btn(HB_BTN_GLO); shot("glo-midi");
    btn(HB_BTN_GLO); shot("glo-link");
    btn(HB_BTN_GLO); shot("glo-key");
    btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO);
    btn(HB_BTN_GLO); btn(HB_BTN_GLO); shot("glo-skin");
    btn(HB_BTN_GLO); shot("glo-controls");
    down(HB_BTN_SEL); shot("sel"); up(HB_BTN_SEL);

    /* SEL: mute, copy and paste, FILL, from the top */
    btn(HB_BTN_SEQ);
    down(HB_BTN_SEL);
    tap(BK[2]);
    CHECK(tracks[2].mute, "SEL + black key 3: track 3 muted");
    tap(BK[2]);
    CHECK(!tracks[2].mute, "again: unmuted");
    tap(WK[0]); tap(WK[5]);
    CHECK(tracks[1].note[5] == tracks[1].note[0] && tracks[1].vel[5] == tracks[1].vel[0], "SEL + step 1, then step 6: pasted");
    down(HB_BTN_ARP);
    CHECK(fill_on, "SEL + ARP: FILL");
    up(HB_BTN_ARP);
    CHECK(!fill_on, "FILL ends with ARP");
    up(HB_BTN_SEL);
    tracks[1].note[5] = REST;
    seq_preview();

    /* REC: every key plays and records, at the step chosen */
    enc(HB_ENC_ALGORITHM, -1);                          /* track 1 */
    tap(WK[8]); tap(WK[8]);                             /* step 9 chosen (on, then off again) */
    btn(HB_BTN_REC);
    trk_lock[0] = KY_KEY; trk_live[0] = 1;              /* LIVE KEYS FREE: as played */
    tap(0); tap(2); tap(1);                             /* F3, G3, F#3 (a black key: it plays too) */
    CHECK(tracks[0].note[8] == 53 && tracks[0].note[9] == 55 && tracks[0].note[10] == 54,
          "REC: F3 G3 F#3 on steps 9-11 (%u %u %u)", tracks[0].note[8], tracks[0].note[9], tracks[0].note[10]);
    {
        uint8_t was = set.key_root, wm = set.mood;
        set.key_root = 0; set.mood = 2; seq_preview();  /* C minor: F#3 is out */
        trk_live[0] = 0;                                /* LIVE KEYS LOCKED: into the track's KEY */
        tap(1);
        CHECK(tracks[0].note[11] == 53, "LIVE KEYS LOCKED: F#3 played, F3 in C minor (%u)", tracks[0].note[11]);
        trk_lock[0] = KY_FREE;
        tap(1);
        CHECK(tracks[0].note[12] == 54, "a track FREE: F#3 as played (%u)", tracks[0].note[12]);
        trk_live[0] = 1; set.key_root = was; set.mood = wm;
        for (k = 11; k < 13; k++) tracks[0].note[k] = REST;
    }
    btn(HB_BTN_REC);

    /* every knob on every page of every section, to both ends; PRESETS through every type */
    {
        static const uint32_t SEC_BTN[] = {HB_BTN_HOME, HB_BTN_SEQ, HB_BTN_EDIT, HB_BTN_FX, HB_BTN_LFO, HB_BTN_ENV, HB_BTN_GLO};
        uint32_t b, pg, i;
        btn(HB_BTN_PLAY);
        for (b = 0; b < 7; b++) {
            btn(SEC_BTN[b]);
            for (i = 0; i < 6; i++) {                   /* six slots (or tracks, or modulators) */
                tap(BK[i < 3 ? i : i + 2]);
                for (pg = 0; pg < 8; pg++) {
                    for (k = 0; k < 4; k++) { enc(HB_ENC_KNOB1 + k, 300); enc(HB_ENC_KNOB1 + k, -300); }
                    enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, (int32_t)(pg % 3) - 1);
                    enc(HB_ENC_SELECT, 1);
                    run_ms(25, 0);
                }
                enc(HB_ENC_SELECT, -9);
            }
        }
        btn(HB_BTN_PLAY);
        home();
        CHECK(!running, "stopped after the sweep");
    }

    /* 9. modulation: what a route does to the notes and the sound; the knob as set never moves */
    seq_demo(); free_keys();
    CHECK(route_count() == 4, "the first set has 4 routes (%u)", route_count());
    run_ms(500, 0);
    {
        int16_t lo = 32767, hi = -32767;
        for (k = 0; k < 100; k++) { run_ms(40, 0); if (mod_out[0] < lo) lo = mod_out[0]; if (mod_out[0] > hi) hi = mod_out[0]; }
        CHECK(hi - lo > 30000, "1 LFO (2 bars) swings, stopped too (%d..%d)", lo, hi);
    }
    for (k = 0; k < NROUTE; k++) route_remove(k);
    set.ntracks = 8;
    clear_track(6);                                     /* track 7: EUCLID 4 of 16, on one note */
    slot_add(6, KIND_RH); slot_type(6, KIND_RH, 0, R_EUCLID);
    slot_set(&tracks[6].rh[0], KIND_RH, 0, 4);
    slot_add(6, KIND_PI); slot_type(6, KIND_PI, 0, P_RANDOM);
    slot_set(&tracks[6].pi[0], KIND_PI, 0, 60); slot_set(&tracks[6].pi[0], KIND_PI, 1, 60);
    mod_type(4, M_STEP);
    for (k = 0; k < 16; k++) mods[4].val[k] = 100;      /* 5 STEP: always all the way up */
    {
#define HITS7() (count_hits(6))
        CHECK(route_turn(5, dest_slot(6, 0, 0), 100) >= 0, "a route: 5 STEP > track 7 EUCLID PULSES +100%%");
        btn(HB_BTN_PLAY);
        run_ms(2200, 0);
        CHECK(HITS7() == 16, "+100%%: pulses 4 + 32 > every step plays (%u hits)", HITS7());
        CHECK(slot_get(&tracks[6].rh[0], KIND_RH, 0) == 4, "the knob as set is still 4");
        CHECK(dest_live(dest_slot(6, 0, 0)) == 32 && dest_set(dest_slot(6, 0, 0)) == 4, "as played 32, as set 4");
        route_turn(5, dest_slot(6, 0, 0), -200);       /* -100%: none */
        run_ms(2200, 0);
        CHECK(HITS7() == 0, "-100%%: no pulses (%u hits)", HITS7());
        route_turn(5, dest_slot(6, 0, 0), 100);        /* back to 0: the route is gone */
        CHECK(dest_routes(dest_slot(6, 0, 0)) == 0, "turned back to nothing, the route is gone");
        run_ms(2200, 0);
        CHECK(HITS7() == 4, "no route: 4 pulses again (%u)", HITS7());

        /* VIA: the mod wheel (8 MIDI CC, number 1) lets it through */
        k = (uint32_t)route_turn(5, dest_slot(6, 0, 0), 100);
        routes[k].via = 8;
        M.cc(0, 1, 0);
        run_ms(2200, 0);
        CHECK(HITS7() == 4, "VIA the mod wheel at 0: nothing gets through (%u)", HITS7());
        M.cc(0, 1, 127);
        run_ms(2400, 0);
        CHECK(HITS7() == 16, "VIA the mod wheel at 127: all of it (%u)", HITS7());
        route_remove(k);

        /* the voice: 5 STEP > CUTOFF +50%: 50 + 63 */
        route_turn(5, 0x4000u | A_CUTOFF, 50);
        run_ms(50, 0);
        CHECK(voice_live(0, A_CUTOFF) == 113 && tracks[0].snd[A_CUTOFF] == 50, "track 1's cutoff plays at 113, set at 50 (%u)", voice_live(0, A_CUTOFF));
        route_turn(5, 0x4000u | A_CUTOFF, -50);

        /* the steps: taken at the start of the next pass, never in the middle */
        while (pos[6] < 8) run_ms(5, 0);
        route_turn(5, 0x2000u | 6u << 4, -10);         /* -10% of 127: 16 > 4 steps */
        {
            uint32_t most = 0, after = 0, wrapped = 0, last = pos[6];
            for (k = 0; k < 400; k++) {
                run_ms(10, 0);
                if (!wrapped) { if (pos[6] > most) most = pos[6]; if (pos[6] < last) wrapped = 1; }
                else if (pos[6] > after) after = pos[6];
                last = pos[6];
            }
            CHECK(most == 15 && wrapped && after == 3, "steps: this pass to 16, the next only 4 (%u, %u)", most + 1, after + 1);
        }
        route_turn(5, 0x2000u | 6u << 4, 10);

        /* tempo: 5 STEP > TEMPO +50%: 120 + 100 */
        route_turn(5, 0x3000u, 50);
        {
            uint32_t n = 0, last = pos[6];
            double t0 = sim_ms;                         /* (a second of the render's own time) */
            while (sim_ms - t0 < 1000.0) { run_ms(1, 0); if (pos[6] != last) { n++; last = pos[6]; } }
            CHECK(n >= 14 && n <= 15, "tempo 220: 14-15 steps a second (%u)", n);
        }
        route_turn(5, 0x3000u, -50);

        /* ENV, from track 1's notes */
        mod_type(3, M_ENV);
        {
            int16_t most = 0;
            for (k = 0; k < 100; k++) { run_ms(10, 0); if (mod_out[3] > most) most = mod_out[3]; }
            CHECK(most > 30000, "4 ENV opens on track 1's notes (%d)", most);
            btn(HB_BTN_PLAY);
            run_ms(3000, 0);
            CHECK(mod_out[3] < 300, "and closes when they stop (%d)", mod_out[3]);
        }

        /* S&H, LOCK 100: the same 4 values, pass after pass */
        mod_type(2, M_SH);
        mod_set(2, 3, 4);                               /* LENGTH 4, RATE 1/16 */
        mod_set(2, 0, 0);
        btn(HB_BTN_PLAY);
        run_ms(1000, 0);
        mod_set(2, 2, 100);                             /* LOCK */
        {
            int16_t a[8];
            for (k = 0; k < 8; k++) { uint32_t p0 = pos[6]; while (pos[6] == p0) run_ms(2, 0); run_ms(20, 0); a[k] = mod_out[2]; }
            CHECK(a[0] == a[4] && a[1] == a[5] && a[2] == a[6] && a[3] == a[7] && a[0] != a[1], "S&H locked: a loop of 4 (%d %d %d %d / %d %d %d %d)",
                  a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
        }
        btn(HB_BTN_PLAY);
    }

    /* LFO: the black keys pick the modulator; held + a knob anywhere: a route */
    home();
    tap(BK[6]);                                         /* track 7 */
    btn(HB_BTN_LFO);
    CHECK(leds[HB_BTN_LFO] == 1, "LFO tapped: modulation, lit");
    tap(BK[1]);                                         /* 2 LFO */
    CHECK(LK(BK[1]) == 1 && LK(BK[0]) == 2, "its light bright, 1 LFO's dim");
    btn(HB_BTN_EDIT);
    tap(BK[0]);                                         /* track 7's EUCLID */
    down(HB_BTN_LFO);
    shot("lfo-held");
    enc(HB_ENC_KNOB1, 25);
    up(HB_BTN_LFO);
    {
        uint32_t found = 0;
        for (k = 0; k < NROUTE; k++) found += routes[k].src == 2 && routes[k].dest == dest_slot(6, 0, 0) && routes[k].amount == 25;
        CHECK(found == 1, "LFO + KNOB 1 on track 7's EUCLID: 2 LFO > PULSES +25%%");
        CHECK(leds[HB_BTN_EDIT] == 1, "and EDIT stays (LFO was held, not tapped)");
    }
    btn(HB_BTN_PLAY);
    run_ms(1500, 0);
    shot("edit-modulated");
    enc(HB_ENC_SELECT, 9); shot("edit-how-modulated"); enc(HB_ENC_SELECT, -9);
    btn(HB_BTN_PLAY);
    for (k = 0; k < NROUTE; k++) route_remove(k);
    mod_defaults();
    home(); tap(BK[0]);
    btn(HB_BTN_PLAY);
    btn(HB_BTN_LFO);
    run_ms(4000, 0);
    {                                                   /* LFO: the ROSTER first, every route a row */
        uint32_t n = route_count(), r, f;
        CHECK(ui_where() == (4u << 8 | 0u) && n >= 4u, "LFO: the ROSTER first (%04X, %u routes)", ui_where(), n);
        shot("lfo-roster");
        down(HB_BTN_SEL); tap(BK[1]); up(HB_BTN_SEL);    /* SEL + black key 2: only what moves track 2 */
        enc(HB_ENC_PRESETS, -99); enc(HB_ENC_KNOB3, 5);
        for (r = 0, f = NROUTE; r < NROUTE; r++) if (routes[r].src && routes[r].via == 5u) f = r;
        CHECK(f < NROUTE && (routes[f].dest >> 12) == 1u && DS_T(routes[f].dest) == 1u, "SEL + black key 2: track 2's routes only; VIA on its first");
        shot("lfo-roster-track");
        enc(HB_ENC_KNOB3, -5);
        down(HB_BTN_SEL); tap(BK[1]); up(HB_BTN_SEL);    /* again: all */
        btn(HB_BTN_LFO);
        CHECK(ui_where() == (4u << 8 | 1u) && f < NROUTE && LK(BK[routes[f].src - 1u]) == 1, "LFO again: the chosen route's modulator (%04X)", ui_where());
        shot("lfo");
        btn(HB_BTN_LFO);
        CHECK(ui_where() == (4u << 8 | 0u), "and again: the ROSTER");
        enc(HB_ENC_PRESETS, -99); enc(HB_ENC_KNOB3, 8);  /* the first row: 1 LFO's */
        for (r = 0, f = NROUTE; r < NROUTE; r++) if (routes[r].src == 1u && routes[r].via == 8u) f = r;
        CHECK(f < NROUTE, "PRESETS to the top: 1 LFO's route first; VIA set");
        enc(HB_ENC_KNOB2, -127);
        CHECK(route_count() == n && routes[f].src == 1u && routes[f].amount == -100, "AMOUNT through 0 to -100: kept (%d)", routes[f].amount);
        enc(HB_ENC_KNOB2, 100);
        CHECK(route_count() == n && routes[f].amount == 0, "AMOUNT at 0: kept (%u routes)", route_count());
        enc(HB_ENC_KNOB1, 2);
        CHECK(routes[f].src == 3u, "SOURCE: 3 S&H now (%u)", routes[f].src);
        enc(HB_ENC_KNOB2, 15);
        CHECK(routes[f].amount == 15, "the cursor on it still, moved down the roster (%d)", routes[f].amount);
        down(HB_BTN_SEL); btn(HB_BTN_EDIT); up(HB_BTN_SEL);
        CHECK(route_count() == n - 1u && !routes[f].src, "SEL + EDIT: removed (%u)", route_count());
        enc(HB_ENC_PRESETS, 99);                         /* the NEW row */
        enc(HB_ENC_KNOB1, 5);                            /* its SOURCE: 6 CHAOS */
        btn(HB_BTN_EDIT);
        CHECK(ui_where() == (4u << 8 | 0u), "EDIT: WHERE, over the ROSTER");
        enc(HB_ENC_KNOB1, 1);
        shot("lfo-where");
        enc(HB_ENC_KNOB4, 30);
        for (r = 0, f = NROUTE; r < NROUTE; r++) if (routes[r].src == 6u && routes[r].amount == 30) f = r;
        CHECK(route_count() == n && f < NROUTE, "WHERE on NEW, AMOUNT: a route from 6 CHAOS (%u)", route_count());
        enc(HB_ENC_KNOB4, -30);
        CHECK(route_count() == n && routes[f].src == 6u && !routes[f].amount, "WHERE, AMOUNT to 0: kept");
        btn(HB_BTN_EDIT);
        down(HB_BTN_SEL); btn(HB_BTN_EDIT); up(HB_BTN_SEL);
        CHECK(route_count() == n - 1u, "EDIT: the ROSTER again; SEL + EDIT: gone");
    }
    tap(BK[4]);                                         /* 5 STEP */
    enc(HB_ENC_SELECT, -9); enc(HB_ENC_SELECT, 2);      /* its page STEPS 1-4 */
    enc(HB_ENC_KNOB1, -50);
    CHECK(mods[4].val[0] == 50, "5 STEP, page STEPS 1-4, KNOB 1: step 1 (%d)", mods[4].val[0]);
    shot("lfo-step");
    btn(HB_BTN_ENV); btn(HB_BTN_ENV); btn(HB_BTN_ENV);
    run_ms(300, 0);
    shot("env-modulated");
    btn(HB_BTN_PLAY);
    home();

    /* 10. saving: the set comes back, its modulation too */
    seq_demo(); free_keys();
    route_turn(5, 0x4000u | A_RES, 33);
    mods[4].val[3] = -77;
    fxs[X_RSIZE] = 33; fxs[X_DTIME] = 2;
    bank_n = 0;
    btn(HB_BTN_SAVE);
    CHECK(bank_n == 0, "SAVE tapped: nothing saved (it says to hold it)");
    down(HB_BTN_SAVE); run_ms(800, 0); up(HB_BTN_SAVE);
    CHECK(bank_n > 0 && banks_n[8] > 0, "SAVE held: all the banks");
    tracks[0].rh[0].type = 0;
    for (k = 0; k < NROUTE; k++) route_remove(k);
    mods[4].val[3] = 0;
    fxs[X_RSIZE] = 90; fxs[X_DTIME] = 9;
    CHECK(seq_load() == 0 && tracks[0].rh[0].type == R_STEPS, "the saved set loads");
    CHECK(fxs[X_RSIZE] == 33 && fxs[X_DTIME] == 2, "with its effects (%u %u)", fxs[X_RSIZE], fxs[X_DTIME]);
    {                                                   /* a set saved before the drum machine (OSQ7: a track's slots before its steps) */
        typedef struct { uint8_t len, div, dest, mute, snd[NS]; slot_t rh[NRH], pi[NPI], fx[NFX]; uint8_t steps[8u * MAXSTEP]; uint8_t xtra[NSLOT][4]; } t7_t;
        static t7_t o7;
        uint32_t magic7 = 0x3751534Fu;
        tracks[0].xtra[0][XR_VELO] = 5;
        for (k = 0; k < NTRACK; k++) {
            memset(&o7, 0, sizeof o7);
            o7.len = tracks[k].len; o7.div = tracks[k].div; o7.dest = tracks[k].dest; o7.mute = tracks[k].mute;
            memcpy(o7.snd, tracks[k].snd, NS);
            memcpy(o7.rh, tracks[k].rh, sizeof o7.rh); memcpy(o7.pi, tracks[k].pi, sizeof o7.pi); memcpy(o7.fx, tracks[k].fx, sizeof o7.fx);
            memcpy(o7.steps, tracks[k].note, sizeof o7.steps);
            memcpy(o7.xtra, tracks[k].xtra, sizeof o7.xtra);
            memcpy(banks[k + 1], &o7, sizeof o7); banks_n[k + 1] = (uint32_t)sizeof o7;
        }
        { static const uint8_t F4[4] = {SC_A, SC_B, SC_C, SC_D}; bank_n = seq_old_head(bank, magic7, F4, 0); }
        kit_load(4, 0);
        tracks[0].rh[0].type = 0; tracks[0].xtra[0][XR_VELO] = 0; tracks[1].note[3] = 99;
        CHECK(seq_load() == 0 && tracks[0].rh[0].type == R_STEPS && tracks[0].xtra[0][XR_VELO] == 5 && tracks[1].rh[0].type == R_EUCLID
              && tracks[1].note[3] != 99 && kit_track() == NTRACK && kit_used() == 0, "a set saved before the drum machine (OSQ7) loads, its steps and knobs, no drum machine");
        for (k = 1; k <= NTRACK; k++) banks_n[k] = (uint32_t)(sizeof o7 - sizeof o7.xtra);   /* (OSQ7 saved before the shared knobs) */
        tracks[0].xtra[0][XR_VELO] = 9;
        CHECK(seq_load() == 0 && tracks[0].rh[0].type == R_STEPS && tracks[0].xtra[0][XR_VELO] == 0 && tracks[1].rh[0].type == R_EUCLID,
              "a set saved before the shared knobs loads, its knobs as new");
    }
    CHECK(route_count() == 5 && dest_routes(0x4000u | A_RES) == 2 && mods[4].val[3] == -77, "with its routes (%u) and modulators", route_count());
    tracks[0].mute = 1;
    down(HB_BTN_SEL); btn(HB_BTN_SAVE); up(HB_BTN_SEL);
    CHECK(!tracks[0].mute, "SEL + SAVE: back to the saved set");
    {                                                   /* a set from the first versions (OSQ4): no longer loaded, nothing changes */
        static struct { uint32_t magic; struct { uint8_t tempo, clock, view, swing, ntracks; } set; modl_t mods[NMOD]; route_t routes[NROUTE]; } o4;
        uint8_t keep0 = tracks[0].note[0], tempo0 = set.tempo;
        memset(&o4, 0, sizeof o4);
        o4.magic = 0x3451534Fu; o4.set.tempo = 97; o4.set.ntracks = 3;
        memcpy(bank, &o4, sizeof o4); bank_n = sizeof o4;
        CHECK(seq_load() != 0 && set.tempo == tempo0 && tracks[0].note[0] == keep0, "a set from the first versions (OSQ4): not loaded, the set as it was");
        set.tempo = 120; set.ntracks = 4;
        down(HB_BTN_SAVE); run_ms(800, 0); up(HB_BTN_SAVE);
    }

    /* 11. USB clock: start, 6 pulses a step, stop */
    set.clock = 1; midi_cfg.nudge = 0;
    M.midi(0xFA, 0, 0);
    run_ms(6, 0);
    for (k = 0; k < 6 * 5; k++) { M.midi(0xF8, 0, 0); run_ms(3, 0); }
    CHECK(running && pos[0] == 4, "USB clock: 30 pulses = 5 steps (at step %u)", pos[0]);
    M.midi(0xFC, 0, 0);
    run_ms(10, 0);
    CHECK(!running, "USB stop");
    set.clock = 0;

    write_test();
    link_test();

    /* 12. the voice falls silent */
    voice_keys_off();
    run_ms(9000, 0);
    CHECK(voice_idle(), "the voice falls silent");

    lanes_test();                                       /* (after the WAV's last: its own sounds) */
    drift_test();
    written_test();
    modsrc_test();
    guard_test();                                       /* (last: it leaves the tracks as BOWED and PAD) */
    snprintf(wavpath, sizeof wavpath, "%s/oldschool.wav", outdir);
    f = fopen(wavpath, "wb");
    if (f) {
        fwrite("RIFF", 1, 4, f); put32(f, 36u + wav_n * 2u); fwrite("WAVEfmt ", 1, 8, f);
        put32(f, 16); put16(f, 1); put16(f, 2); put32(f, FS); put32(f, FS * 4u); put16(f, 4); put16(f, 16);
        fwrite("data", 1, 4, f); put32(f, wav_n * 2u);
        fwrite(wav, 2, wav_n, f);
        fclose(f);
    }
    CHECK(peak <= 32767, "clipping: peak %d", peak);
    printf("peak %d of 32767; wrote %s, %.1f s\n", peak, wavpath, (double)wav_n / 2.0 / FS);
    {                                                   /* a section's hint: once, its first visit after switching on */
        void ui_hints_again(void);
        run_ms(2000, 0); ui_hints_again();
        btn(HB_BTN_LFO); run_ms(50, 0); shot("hint-lfo");
        run_ms(4100, 0);
        btn(HB_BTN_HOME); run_ms(50, 0); shot("hint-home");
    }
    song_test();
    sections_test();
    lines_test();
    builds_test();
    printf(fails ? "%d FAILED\n" : "all good\n", fails);
    return fails != 0;
}
