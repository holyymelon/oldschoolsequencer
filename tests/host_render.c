/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL on a computer: a fake fm1-dock host drives the module through its panel, as a person would, and
 * checks what comes out: the default set's notes and what each module did to them, the clock (internal and
 * USB), recording from the keys, adding and removing modules, saving, every screen and view, every knob to both
 * ends, the sound (no clipping, a voice that falls silent). Pictures of every screen land in build/host/.
 *
 *   tests/run_host.sh [path to fm1-dock]      (the module's sources are built with flags that refuse double) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/oss.h"

extern const hb_module_t hb_module;
#define M hb_module
#define FS 44100u
#define FRAMES 256u

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

/* ---- the fake host ---- */
static double sim_ms;
static uint32_t h_ms(void) { return (uint32_t)sim_ms; }
static uint32_t h_ticks(void) { return (uint32_t)(sim_ms * 24000.0); }
static void h_log(const char *s) { printf("log: %s\n", s); }
static void h_log_u32(const char *s, uint32_t v) { printf("log: %s%08x\n", s, v); }
static void h_fill(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
static void h_text(int32_t x, int32_t y, int32_t w, uint32_t big, const char *s, uint16_t fg, uint32_t center)
{ (void)x; (void)y; (void)w; (void)big; (void)s; (void)fg; (void)center; }
static void h_led(uint32_t id, uint32_t on) { (void)id; (void)on; }
static uint32_t h_rand(void) { return (uint32_t)rand(); }
static uint8_t rec_buf[240];
static uint32_t rec_n;
static int h_load(void *p, uint32_t n) { if (!rec_n || n > rec_n) return -1; memcpy(p, rec_buf, n); return 0; }
static void h_save(const void *p, uint32_t n) { if (n <= sizeof rec_buf) { memcpy(rec_buf, p, n); rec_n = n; } }
static uint8_t bank[HB_BANK_MAX];
static uint32_t bank_n;
static int h_bank_load(void *p, uint32_t n) { if (!bank_n || n > bank_n) return -1; memcpy(p, bank, n); return 0; }
static int h_bank_save(const void *p, uint32_t n) { if (n > HB_BANK_MAX) return -1; memcpy(bank, p, n); bank_n = n; return 0; }
static void h_midi_send(uint32_t st, uint32_t d1, uint32_t d2) { (void)st; (void)d1; (void)d2; }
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
static void btn(uint32_t id) { M.ui(HB_EV_BTN_DOWN | id, 0); M.ui(HB_EV_BTN_UP | id, 0); run_ms(20, 0); }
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

static uint32_t count_kind(uint32_t li, uint32_t kind)
{
    uint32_t s, n = 0;
    for (s = 0; s < NSTEP; s++) n += disp[li][s].kind == kind;
    return n;
}

int main(int argc, char **argv)
{
    char wavpath[512];
    uint32_t s, k, before, i;
    FILE *f;
    if (argc > 1) outdir = argv[1];

    host.abi = HB_ABI; host.size = sizeof host;
    host.ms = h_ms; host.ticks = h_ticks; host.log = h_log; host.log_u32 = h_log_u32;
    host.fill = h_fill; host.text = h_text; host.led = h_led; host.rand = h_rand; host.load = h_load; host.save = h_save;
    host.midi_send = h_midi_send; host.master = h_master; host.blit = h_blit;
    host.bank_load = h_bank_load; host.bank_save = h_bank_save;

    wav_cap = FS * 2u * 12u;
    wav = malloc(wav_cap * sizeof *wav);
    CHECK(M.flags == (HB_F_SCREEN | HB_F_PANEL), "the module must own the screen and the panel");
    CHECK(M.init(&host) == 0, "init");
    M.draw(1);

    /* 1. the default set, as written (no randomness in the preview) */
    CHECK(disp[0][0].kind == K_CHANGED && disp[0][0].written == 48 && disp[0][0].played == 55 && disp[0][0].by == M_TRANSPOSE,
          "lane 1 step 1: C-3 moved to G-3 by TRANSPOSE (got kind %u %u > %u by %u)",
          disp[0][0].kind, disp[0][0].written, disp[0][0].played, disp[0][0].by);
    CHECK(disp[0][2].kind == K_WRITTEN && disp[0][2].played == 51, "lane 1 step 3: D#3 as written");
    CHECK(disp[0][1].kind == K_NONE, "lane 1 step 2: a rest");
    CHECK(count_kind(1, K_CHANGED) == 5, "lane 2: 5 euclid pulses, each moved by TRANSPOSE (got %u)", count_kind(1, K_CHANGED));
    for (s = 0; s < NSTEP; s++) if (disp[1][s].kind) CHECK(disp[1][s].played == 67, "lane 2: G-4 after +12");
    CHECK(count_kind(2, K_DROPPED) > 0 && count_kind(2, K_WRITTEN) > 0, "lane 3: KEEP drops the notes off the pulses");
    shot("seq-stopped");

    /* 2. play: the internal clock steps the lanes, the voice sounds */
    btn(HB_BTN_PLAY);
    CHECK(running, "PLAY starts it");
    sum_sq = 0;
    before = pos[0];
    run_ms(1000, 1);                                   /* 120 BPM: 8 steps a second */
    CHECK(pos[0] != before, "the lane moves");
    CHECK(sum_sq > 0, "the sequencer plays the voice");
    {
        uint32_t chance_dropped = 0, rounds;
        for (rounds = 0; rounds < 8; rounds++) { run_ms(2000, rounds < 4); chance_dropped += count_kind(1, K_DROPPED); }
        CHECK(chance_dropped > 0, "CHANCE drops some notes while it plays");
    }
    shot("seq");

    /* every module's EDIT screen, as the default set has them */
    btn(HB_BTN_SEL); btn(HB_BTN_SEL);                   /* lane 1: LANE, then EDIT (STEPS) */
    shot("edit-steps");
    enc(HB_ENC_SELECT, 1); shot("edit-transpose");
    enc(HB_ENC_SELECT, 1); shot("edit-quantize");
    enc(HB_ENC_KNOB2, 1); run_ms(300, 0); shot("edit-quantize-dorian");   /* SCALE: MINOR > DORIAN */
    enc(HB_ENC_KNOB2, -1);
    btn(HB_BTN_SEQ); enc(HB_ENC_SELECT, 1);             /* lane 2 */
    btn(HB_BTN_SEL); btn(HB_BTN_SEL);
    shot("edit-euclid");
    enc(HB_ENC_KNOB1, 3); run_ms(300, 0); shot("edit-euclid-8-pulses");   /* PULSES 5 > 8 */
    enc(HB_ENC_KNOB1, -3);
    enc(HB_ENC_PRESETS, 1); shot("edit-euclid-page2");
    enc(HB_ENC_PRESETS, -1);
    enc(HB_ENC_SELECT, 1); shot("edit-chance");
    enc(HB_ENC_ALGORITHM, 1); shot("edit-algo-chance-to-transpose");      /* ALGO: the module's type */
    enc(HB_ENC_ALGORITHM, -1);
    mod_set(&pool[lanes[1].chain[1]], 0, 70);           /* (back to the default set's 70 %) */
    seq_preview();
    btn(HB_BTN_SEQ); enc(HB_ENC_SELECT, -1);            /* lane 1 again */

    btn(HB_BTN_SEL);                                    /* the lane screen, in every view */
    for (i = 0; i < VIEW_N; i++) {
        static const char *const V[VIEW_N] = {"list", "grid", "bars", "roll"};
        set.view = (uint8_t)i;
        run_ms(140, 0);
        shot(V[i]);
    }
    set.view = VIEW_BARS;
    btn(HB_BTN_SEL);                                    /* EDIT */
    enc(HB_ENC_SELECT, 1);
    shot("edit");
    btn(HB_BTN_FX);                                     /* INSERT */
    enc(HB_ENC_SELECT, 2);
    shot("insert");
    k = lanes[0].n;
    btn(HB_BTN_SEL);
    CHECK(lanes[0].n == k + 1u, "SEL on INSERT adds a module");
    M.ui(HB_EV_BTN_DOWN | HB_BTN_FX, 0);                /* FX + SEL: remove it again */
    M.ui(HB_EV_BTN_DOWN | HB_BTN_SEL, 0); M.ui(HB_EV_BTN_UP | HB_BTN_SEL, 0);
    M.ui(HB_EV_BTN_UP | HB_BTN_FX, 0);
    run_ms(20, 0);
    CHECK(lanes[0].n == k, "FX + SEL removes it");
    btn(HB_BTN_GLO);
    shot("set");
    btn(HB_BTN_GLO);
    M.ui(HB_EV_BTN_DOWN | HB_BTN_GLO, 0);               /* GLO held: the controls */
    run_ms(800, 0);
    shot("help");
    M.ui(HB_EV_BTN_UP | HB_BTN_GLO, 0);
    btn(HB_BTN_ENV);
    shot("voice");
    btn(HB_BTN_SEQ);
    btn(HB_BTN_PLAY);
    run_ms(50, 0);
    CHECK(!running, "PLAY again stops it");

    /* 3. recording: REC, stopped: the keys write at the cursor and move it on */
    btn(HB_BTN_SEL);                                    /* lane 1 */
    enc(HB_ENC_SELECT, -16);
    btn(HB_BTN_REC);
    for (k = 0; k < 4; k++) { key(k * 2u, 1); key(k * 2u, 0); run_ms(10, 0); }
    {
        mod_t *m = lane_steps(0);
        CHECK(m && m->st[0] == 53 && m->st[1] == 55 && m->st[2] == 57 && m->st[3] == 59, "the keys wrote F3 G3 A3 B3");
    }
    btn(HB_BTN_ARP);                                    /* clears the step at the cursor */
    CHECK(lane_steps(0)->st[4] == REST, "ARP clears the step");
    btn(HB_BTN_REC);

    /* 4. every knob on every screen, to both ends: nothing breaks */
    {
        static const uint32_t SCR_BTN[] = {HB_BTN_SEQ, HB_BTN_EDIT, HB_BTN_ENV};
        uint32_t b;
        btn(HB_BTN_PLAY);
        for (b = 0; b < 3; b++) {
            btn(SCR_BTN[b]);
            for (k = 0; k < 4; k++) { enc(HB_ENC_KNOB1 + k, 300); run_ms(30, 0); enc(HB_ENC_KNOB1 + k, -300); run_ms(30, 0); }
            enc(HB_ENC_ALGORITHM, 3); enc(HB_ENC_PRESETS, 5); enc(HB_ENC_SELECT, 40); enc(HB_ENC_SELECT, -40);
        }
        btn(HB_BTN_SEQ);
        btn(HB_BTN_SEL);
        for (k = 0; k < 4; k++) { enc(HB_ENC_KNOB1 + k, 300); enc(HB_ENC_KNOB1 + k, -300); }
        btn(HB_BTN_PLAY);
    }

    /* 5. the pool fills, gracefully */
    for (k = 0; k < 200; k++) seq_insert(k % NLANE, 0, M_CHANCE);
    CHECK(pool_used() <= POOL, "the pool never overflows");
    CHECK(seq_insert(15, 0, M_CHANCE) == -1, "a full pool says no");

    /* 6. saving: the set comes back */
    seq_init();                                         /* (loads nothing yet: the default set) */
    btn(HB_BTN_SAVE);
    CHECK(bank_n > 0, "SAVE writes the bank");
    lanes[0].n = 0;
    CHECK(seq_load() == 0 && lanes[0].n == 3, "the saved set loads");
    seq_preview();

    /* 7. USB clock: start, 6 pulses a step, stop */
    set.clock = 1;
    M.midi(0xFA, 0, 0);
    run_ms(6, 0);
    for (k = 0; k < 6 * 5; k++) { M.midi(0xF8, 0, 0); run_ms(3, 0); }
    CHECK(running && pos[0] == 4, "USB clock: 30 pulses = 5 steps (at step %u)", pos[0]);
    M.midi(0xFC, 0, 0);
    run_ms(10, 0);
    CHECK(!running, "USB stop");
    set.clock = 0;

    /* 8. the voice falls silent */
    voice_keys_off();
    run_ms(9000, 0);
    CHECK(voice_idle(), "the voice falls silent");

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
    printf(fails ? "%d FAILED\n" : "all good\n", fails);
    return fails != 0;
}
