/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS on this computer (tests/run_host.sh): it starts, draws its grid, plays a second without a sound or a fault,
 * and ALGORITHM moves the lane. Its screens as build/host/screen-recess-*.ppm. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/oss.h"

extern const hb_module_t hb_module;
#define M hb_module
#define FRAMES 256u

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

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
static int h_load(void *p, uint32_t n) { (void)p; (void)n; return -1; }
static void h_save(const void *p, uint32_t n) { (void)p; (void)n; }
static int h_bank_load(void *p, uint32_t n) { (void)p; (void)n; return -1; }
static int h_bank_save(const void *p, uint32_t n) { (void)p; (void)n; return 0; }
static int h_bank_load_n(uint32_t i, void *p, uint32_t n) { (void)i; (void)p; (void)n; return -1; }
static int h_bank_save_n(uint32_t i, const void *p, uint32_t n) { (void)i; (void)p; (void)n; return 0; }
static void h_midi(uint32_t st, uint32_t d1, uint32_t d2) { (void)st; (void)d1; (void)d2; }
static uint32_t h_master(void) { return 4096u; }
static uint16_t screen[240 * 240];
static void h_blit(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *px)
{
    int32_t j;
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > 240 || y + h > 240) { printf("FAIL: blit outside the screen\n"); exit(1); }
    for (j = 0; j < h; j++) memcpy(screen + (y + j) * 240 + x, px + j * w, (size_t)w * 2u);
}
static hb_host_t host;

static int32_t peak;
static void run_ms(double ms)
{
    double end = sim_ms + ms;
    while (sim_ms < end) {
        int32_t buf[FRAMES * 2u];
        uint32_t i;
        memset(buf, 0, sizeof buf);
        M.render(buf, FRAMES);
        for (i = 0; i < FRAMES * 2u; i++) { if (buf[i] > peak) peak = buf[i]; if (-buf[i] > peak) peak = -buf[i]; }
        sim_ms += FRAMES * 1000.0 / 44100.0;
        M.draw(0);
    }
}

static const char *outdir = "build/host";
static void shot(const char *name)
{
    char path[512];
    FILE *f;
    uint32_t i;
    M.draw(1);
    snprintf(path, sizeof path, "%s/screen-recess-%s.ppm", outdir, name);
    if (!(f = fopen(path, "wb"))) return;
    fprintf(f, "P6\n240 240\n255\n");
    for (i = 0; i < 240u * 240u; i++) {
        uint16_t c = (uint16_t)(screen[i] >> 8 | screen[i] << 8);
        fputc((c >> 11) << 3, f); fputc(((c >> 5) & 63) << 2, f); fputc((c & 31) << 3, f);
    }
    fclose(f);
}

static uint32_t marked(void)                            /* the row with the lane mark (x 0-2): its lane, or 99 */
{
    uint32_t l;
    for (l = 0; l < 16u; l++) if (screen[(23 + l * 10 + 4) * 240 + 1] != screen[(23 + l * 10 + 4) * 240 + 4]) return l;
    return 99u;
}

int main(int argc, char **argv)
{
    if (argc > 1) outdir = argv[1];
    host.abi = HB_ABI; host.size = sizeof host;
    host.ms = h_ms; host.ticks = h_ticks; host.log = h_log; host.log_u32 = h_log_u32;
    host.fill = h_fill; host.text = h_text; host.led = h_led; host.rand = h_rand; host.load = h_load; host.save = h_save;
    host.midi_send = h_midi; host.midi_out = h_midi; host.master = h_master; host.blit = h_blit;
    host.bank_load = h_bank_load; host.bank_save = h_bank_save;
    host.bank_load_n = h_bank_load_n; host.bank_save_n = h_bank_save_n;

    CHECK(strcmp(M.name, "RECESS") == 0, "the module is RECESS (%s)", M.name);
    CHECK(M.init(&host) == 0, "init");
    M.draw(1);
    shot("grid");
    CHECK(marked() == 0u, "the grid starts on lane 1 (%u)", marked());
    M.ui(HB_EV_ENC | HB_ENC_ALGORITHM, 3);
    M.draw(1);
    CHECK(marked() == 3u, "ALGORITHM 3 clicks: lane 4 (%u)", marked());
    M.ui(HB_EV_ENC | HB_ENC_ALGORITHM, 40);
    M.draw(1);
    CHECK(marked() == 15u, "ALGORITHM stops at lane 16 (%u)", marked());
    shot("grid-16");
    M.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0); M.ui(HB_EV_BTN_UP | HB_BTN_PLAY, 0);
    run_ms(1000.0);
    CHECK(peak == 0, "an empty set plays silence (peak %d)", peak);
    if (fails) { printf("recess: %d failed\n", fails); return 1; }
    printf("recess: all passed\n");
    return 0;
}
