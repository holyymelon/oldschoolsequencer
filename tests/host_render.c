/* SPDX-License-Identifier: GPL-3.0-only */
/* The module on a computer: a fake fm1-dock host plays a short phrase through it and writes a WAV, then turns
 * every knob on every page and checks nothing breaks (no NaN, no runaway, no clipping past full scale).
 *
 *   tests/run_host.sh [path to fm1-dock]      -> build/host/oldschool.wav
 *
 * It catches mistakes in the sound and the logic in seconds, before the FM-1's toolchain runs. The compile flags
 * also refuse `double` (the FM-1 has none). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/oss.c"

#define FS 44100u
#define FRAMES 256u

static uint32_t h_ms(void) { return 0; }
static uint32_t h_ticks(void) { return 0; }
static void h_log(const char *s) { printf("log: %s\n", s); }
static void h_log_u32(const char *s, uint32_t v) { printf("log: %s%08x\n", s, v); }
static void h_fill(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    if (x < 0 || y < 0 || w < 0 || h < 0 || x + w > 240 || y + h > 240) {
        printf("FAIL: fill outside the screen: %d %d %d %d\n", x, y, w, h);
        exit(1);
    }
    (void)c;
}
static void h_text(int32_t x, int32_t y, int32_t w, uint32_t big, const char *s, uint16_t fg, uint32_t center)
{
    (void)x; (void)y; (void)w; (void)big; (void)fg; (void)center;
    if (strlen(s) > 20) { printf("FAIL: text too long: %s\n", s); exit(1); }
}
static uint32_t h_rand(void) { return (uint32_t)rand(); }
static uint8_t saved[240];
static uint32_t saved_n;
static int h_load(void *p, uint32_t n) { if (!saved_n || n > saved_n) return -1; memcpy(p, saved, n); return 0; }
static void h_save(const void *p, uint32_t n) { memcpy(saved, p, n); saved_n = n; }
static uint16_t screen[240 * 240];
static void h_blit(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *px)
{
    int32_t j;
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > 240 || y + h > 240) {
        printf("FAIL: blit outside the screen: %d %d %d %d\n", x, y, w, h);
        exit(1);
    }
    for (j = 0; j < h; j++)
        memcpy(screen + (y + j) * 240 + x, px + j * w, (size_t)w * 2u);
}
static void shot(const char *dir, uint32_t n)           /* the panel as the module left it, as PPM */
{
    char path[512];
    FILE *f;
    uint32_t i;
    snprintf(path, sizeof path, "%s-page%u.ppm", dir, n);
    f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n240 240\n255\n");
    for (i = 0; i < 240u * 240u; i++) {
        uint16_t c = (uint16_t)(screen[i] >> 8 | screen[i] << 8);   /* back from the panel's byte order */
        fputc((c >> 11) << 3, f); fputc(((c >> 5) & 63) << 2, f); fputc((c & 31) << 3, f);
    }
    fclose(f);
}
static void h_midi_send(uint32_t st, uint32_t d1, uint32_t d2) { (void)st; (void)d1; (void)d2; }

static hb_host_t host;

static int16_t *wav;
static uint32_t wav_n, wav_cap;
static int32_t peak;
static double render_s;

static void run(uint32_t blocks, int keep)
{
    int32_t buf[FRAMES * 2u];
    uint32_t b, i;
    for (b = 0; b < blocks; b++) {
        clock_t t0;
        memset(buf, 0, sizeof buf);
        t0 = clock();
        hb_module.render(buf, FRAMES);
        render_s += (double)(clock() - t0) / CLOCKS_PER_SEC;
        for (i = 0; i < FRAMES * 2u; i++) {
            int32_t s = buf[i];
            if (s > peak) peak = s;
            if (-s > peak) peak = -s;
            if (keep && wav_n < wav_cap) wav[wav_n++] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
    }
}

static uint32_t ms_blocks(uint32_t ms) { return ms * FS / 1000u / FRAMES + 1u; }

static void put32(FILE *f, uint32_t v) { fputc((int)(v & 255u), f); fputc((int)(v >> 8 & 255u), f); fputc((int)(v >> 16 & 255u), f); fputc((int)(v >> 24), f); }
static void put16(FILE *f, uint32_t v) { fputc((int)(v & 255u), f); fputc((int)(v >> 8 & 255u), f); }

int main(int argc, char **argv)
{
    static const uint8_t PHRASE[] = {36, 48, 36, 39, 43, 36, 46, 48};
    const char *out = argc > 1 ? argv[1] : "oldschool.wav";
    uint32_t i, k, pg;
    FILE *f;

    host.abi = HB_ABI; host.size = sizeof host;
    host.ms = h_ms; host.ticks = h_ticks; host.log = h_log; host.log_u32 = h_log_u32;
    host.fill = h_fill; host.text = h_text; host.rand = h_rand; host.load = h_load; host.save = h_save;
    host.midi_send = h_midi_send; host.blit = h_blit;

    wav_cap = FS * 2u * 12u;
    wav = malloc(wav_cap * sizeof *wav);
    if (hb_module.init(&host)) { printf("FAIL: init\n"); return 1; }
    hb_module.draw(1);

    /* 1. a bass line with the defaults, staccato */
    for (i = 0; i < sizeof PHRASE; i++) {
        hb_module.note(0, PHRASE[i], 100);
        run(ms_blocks(150), 1);
        hb_module.note(0, PHRASE[i], 0);
        run(ms_blocks(100), 1);
    }
    /* 2. legato with glide: no retrigger, the pitch slides */
    P[P_GLIDE] = 70;
    hb_module.note(0, 48, 100); run(ms_blocks(300), 1);
    hb_module.note(0, 55, 100); run(ms_blocks(300), 1);
    hb_module.note(0, 55, 0);   run(ms_blocks(300), 1);     /* back to 48 */
    hb_module.note(0, 48, 0);   run(ms_blocks(400), 1);
    P[P_GLIDE] = 0;
    /* 3. a resonant sweep with the pulse and the PWM */
    P[P_SAW] = 0; P[P_PULSE] = 110; P[P_PWM] = 90; P[P_RES] = 115; P[P_LFOFLT] = 40;
    hb_module.note(0, 41, 100);
    for (k = 0; k <= 127; k += 4) { P[P_CUTOFF] = (uint8_t)k; run(ms_blocks(40), 1); }
    hb_module.note(0, 41, 0); run(ms_blocks(600), 1);

    /* the screens, one per page, with a note held */
    hb_module.note(0, 60, 100);
    for (pg = 0; pg < NPAGE; pg++) {
        hb_module.draw(pg == 0);
        shot(out, pg);
        hb_module.ui(HB_EV_ENC | HB_ENC_SELECT, 1);
    }
    hb_module.note(0, 60, 0);
    hb_module.draw(0);

    /* 4. every knob of every page to both ends: no NaN, no runaway */
    for (pg = 0; pg < NPAGE; pg++) {
        hb_module.ui(HB_EV_ENC | HB_ENC_SELECT, 1);
        hb_module.draw(0);
        for (k = 0; k < 4u; k++) {
            hb_module.note(0, 30u + pg * 12u + k * 5u, 127);
            hb_module.ui(HB_EV_ENC | (HB_ENC_KNOB1 + k), 200);  run(ms_blocks(60), 0);
            hb_module.draw(0);
            hb_module.ui(HB_EV_ENC | (HB_ENC_KNOB1 + k), -200); run(ms_blocks(60), 0);
            hb_module.draw(0);
            hb_module.note(0, 30u + pg * 12u + k * 5u, 0);
        }
    }
    if (V.s1a != V.s1a || V.s2b != V.s2b || V.env != V.env) { printf("FAIL: NaN in the voice\n"); return 1; }
    hb_module.cc(0, 123, 0);
    run(ms_blocks(9000), 0);                                   /* the longest release ends */
    if (V.stage != 0u) { printf("FAIL: the voice never went silent\n"); return 1; }

    /* 5. the settings record comes back */
    P[P_CUTOFF] = 99;
    hb_module.release();
    P[P_CUTOFF] = 0;
    hb_module.init(&host);
    if (P[P_CUTOFF] != 99) { printf("FAIL: settings not restored\n"); return 1; }
    /* 6. SELECT counts every click, both ways, and goes round */
    page = 0;
    hb_module.ui(HB_EV_ENC | HB_ENC_SELECT, 3);  if (page != 3u) { printf("FAIL: SELECT +3 -> page %u\n", page); return 1; }
    hb_module.ui(HB_EV_ENC | HB_ENC_SELECT, 4);  if (page != 2u) { printf("FAIL: SELECT +4 -> page %u\n", page); return 1; }
    hb_module.ui(HB_EV_ENC | HB_ENC_SELECT, -3); if (page != 4u) { printf("FAIL: SELECT -3 -> page %u\n", page); return 1; }

    f = fopen(out, "wb");
    if (!f) { printf("FAIL: cannot write %s\n", out); return 1; }
    fwrite("RIFF", 1, 4, f); put32(f, 36u + wav_n * 2u); fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, FS); put32(f, FS * 4u); put16(f, 4); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, wav_n * 2u);
    fwrite(wav, 2, wav_n, f);
    fclose(f);

    printf("peak %d of 32767 (%s)\n", peak, peak > 32767 ? "CLIPS" : "ok");
    printf("wrote %s, %.1f s\n", out, (double)wav_n / 2.0 / FS);
    printf("render on this computer: %.3f s for all of it (not the FM-1's speed)\n", render_s);
    return peak > 32767;
}
