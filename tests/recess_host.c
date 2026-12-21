/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS on this computer (tests/run_host.sh): it starts, draws its grid, plays a second without a sound or a fault,
 * and ALGORITHM moves the lane. Its screens as build/host/screen-recess-*.ppm. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../src/oss.h"
#include "../src/oss_eng.h"
void rnd_seed(uint32_t v);                              /* (oss_seq.c, tests only) */

extern const hb_module_t hb_module;
#define M hb_module
#define FRAMES 256u

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static double sim_ms;
static uint32_t h_ms(void) { return (uint32_t)sim_ms; }
static uint32_t h_ticks(void) { return (uint32_t)(sim_ms * 24000.0); }
static uint32_t rt_when_v;                              /* (a clock pulse's stamp: fm1-dock's midi_rt_when) */
static uint32_t h_midi_rt_when(void) { return rt_when_v; }
static void h_log(const char *s) { printf("log: %s\n", s); }
static void h_log_u32(const char *s, uint32_t v) { printf("log: %s%08x\n", s, v); }
static void h_fill(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
static void h_text(int32_t x, int32_t y, int32_t w, uint32_t big, const char *s, uint16_t fg, uint32_t center)
{ (void)x; (void)y; (void)w; (void)big; (void)s; (void)fg; (void)center; }
static void h_led(uint32_t id, uint32_t on) { (void)id; (void)on; }
static uint32_t h_rand(void) { return (uint32_t)rand(); }
static int h_load(void *p, uint32_t n) { (void)p; (void)n; return -1; }
static void h_save(const void *p, uint32_t n) { (void)p; (void)n; }
static uint32_t saves;                                  /* (flash writes: none yet) */
static int h_bank_load(void *p, uint32_t n) { (void)p; (void)n; return -1; }
static int h_bank_save(const void *p, uint32_t n) { (void)p; (void)n; saves++; return 0; }
static uint8_t banks[10][HB_BANK_MAX];
static uint32_t banks_n[10];
static int h_bank_load_n(uint32_t i, void *p, uint32_t n) { if (i >= 10 || !banks_n[i]) return -1; if (n > banks_n[i]) n = banks_n[i]; memcpy(p, banks[i], n); return (int)n; }
static int h_bank_save_n(uint32_t i, const void *p, uint32_t n) { if (i >= 10 || n > HB_BANK_MAX) return -1; if (n) memcpy(banks[i], p, n); banks_n[i] = n; saves++; return 0; }
static uint32_t mlog[512], mlog_n;                    /* (MIDI out, as sent) */
static void h_midi(uint32_t st, uint32_t d1, uint32_t d2) { mlog[mlog_n++ % 512u] = st | (d1 & 127u) << 8 | (d2 & 127u) << 16; }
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
static double esum, dsum;                               /* (the energy rendered since it was zeroed; its slope's) */
static int32_t prev_l;
static int16_t *cap;                                    /* (a WAV of the new drums, as they are rendered) */
static uint32_t cap_n, cap_max;
static void run_ms(double ms)
{
    double end = sim_ms + ms;
    while (sim_ms < end) {
        int32_t buf[FRAMES * 2u];
        uint32_t i;
        memset(buf, 0, sizeof buf);
        M.render(buf, FRAMES);
        for (i = 0; i < FRAMES * 2u; i++) { if (buf[i] > peak) peak = buf[i]; if (-buf[i] > peak) peak = -buf[i]; esum += (double)buf[i] * (double)buf[i]; }
        for (i = 0; i < FRAMES * 2u; i += 2u) { double d = (double)(buf[i] - prev_l); dsum += d * d; prev_l = buf[i]; }
        for (i = 0; cap && i < FRAMES * 2u && cap_n < cap_max; i++) cap[cap_n++] = (int16_t)(buf[i] > 32767 ? 32767 : buf[i] < -32768 ? -32768 : buf[i]);
        sim_ms += FRAMES * 1000.0 / 44100.0;
        M.draw(0);
    }
}

static const char *outdir = "build/host";
static void hit_for(uint32_t l, uint32_t vel, double ms)   /* a lane's key, held ms (a BASS: let go after 250 ms) */
{
    voice_lane_hit(l, 48, vel);
    if (IS_NOTES(lanes[l].snd[D_DRUM])) { run_ms(250.0); voice_lane_off(l); run_ms(ms - 250.0); }
    else run_ms(ms);
}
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
    for (l = 0; l < 16u; l++) if (screen[(26 + l * 10 + 4) * 240 + 1] != screen[(26 + l * 10 + 4) * 240 + 4]) return l;
    return 99u;
}

/* the panel, as a person uses it */
static const uint8_t WK[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
static const uint8_t BK[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
static void bdown(uint32_t id) { M.ui(HB_EV_BTN_DOWN | id, 0); run_ms(10.0); }
static void bup(uint32_t id) { M.ui(HB_EV_BTN_UP | id, 0); run_ms(10.0); }
static void btn(uint32_t id) { ui_forget(); bdown(id); bup(id); }   /* (a section on its first page, as written) */
static void enc(uint32_t id, int32_t n) { M.ui(HB_EV_ENC | id, n); run_ms(10.0); }
static void kdown(uint32_t k, uint32_t vel) { M.ui(HB_EV_KEY_DOWN | k, (int32_t)vel); }
static void kup(uint32_t k) { M.ui(HB_EV_KEY_UP | k, 0); }
static void tap(uint32_t k) { kdown(k, 100); run_ms(10.0); kup(k); run_ms(10.0); }
static uint32_t heard_since(uint32_t from, uint32_t t)  /* notes lane t (a sequence) was given since heard_n was from */
{
    uint32_t i, n = 0;
    for (i = from; i < heard_n; i++) n += heard_log[i % NHEARD_LOG].t == t;
    return n;
}
static void until_step(uint32_t t, uint32_t st)         /* play on until sequence t has just played step st */
{
    uint32_t i;
    for (i = 0; i < 2000u && !(pos[t] == st && running); i++) run_ms(1.0);
    for (i = 0; i < 2000u && pos[t] == st; i++) { if (pos[t] != st) break; run_ms(1.0); if (pos[t] != st) break; }
    for (i = 0; i < 2000u && pos[t] != st; i++) run_ms(1.0);
}
#define LN(l) (NTRACK + (l))
static uint32_t count_bits(const slot_t *f) { uint32_t i, n = 0; for (i = 0; i < 16u; i++) n += (uint32_t)bit(f, i); return n; }

void tx_dump(void (*out)(const char *));
static void put_line(const char *s) { puts(s); }
int main(int argc, char **argv)
{
    static const uint8_t WANT[16] = {DR_MKICK, DR_MSNARE, DR_MCLAP, DR_MPERC, DR_MHATS, DR_MHATS, DR_MCYMBAL, DR_MPERC,
                                     DR_MTOM, DR_MTOM, DR_MTOM, DR_MKICK, DR_MSNARE, DR_MPERC, DR_MHATS, DR_MSHAKER};
    uint32_t l, s, h, ok, b0, i, most;
    if (argc > 1) outdir = argv[1];
    if (getenv("OSS_TEXTS")) { tx_dump(put_line); return 0; }   /* (the texts as read back: run_host.sh, packed and not) */
    host.abi = HB_ABI; host.size = sizeof host;
    host.ms = h_ms; host.ticks = h_ticks; host.log = h_log; host.log_u32 = h_log_u32;
    host.fill = h_fill; host.text = h_text; host.led = h_led; host.rand = h_rand; host.load = h_load; host.save = h_save;
    host.midi_send = h_midi; host.midi_out = h_midi; host.master = h_master; host.blit = h_blit;
    host.bank_load = h_bank_load; host.bank_save = h_bank_save;
    host.bank_load_n = h_bank_load_n; host.bank_save_n = h_bank_save_n;

    /* 1. a fresh start: the machine on track 1, a kit on its 16 lanes in order, every lane's steps empty */
    CHECK(strcmp(M.name, "RECESS") == 0, "the module is RECESS (%s)", M.name);
    CHECK(M.init(&host) == 0, "init");
    CHECK(NTRACK == 1u && NLANE == 16u && MAXSTEP == 64u && kit_track() == 0u, "one machine, 16 lanes of 64 steps");
    for (l = 0, ok = 1; l < NLANE; l++) {
        ok &= lanes[l].snd[S_ENGINE] == E_DRUMS && lanes[l].snd[D_DRUM] == WANT[l] && stack_used(LN(l), KIND_RH) == 1u;
        for (s = 0; s < MAXSTEP; s++) ok &= lanes[l].note[s] > 127u;
    }
    CHECK(ok, "16 lanes, MICRO's drum machines: KICK, SNARE, CLAP, RIM, HATS, CYMBAL, WOOD, 3 TOMS, KICK, SNARE, BLIP, METAL, SHAKER; no steps");
    CHECK(lanes[8].snd[D_TUNE] < lanes[9].snd[D_TUNE] && lanes[9].snd[D_TUNE] < lanes[10].snd[D_TUNE], "the toms: low, mid, high");
    CHECK(lanes[12].snd[S_LEVEL] < lanes[1].snd[S_LEVEL], "SNARE 2 softer: a ghost");
    M.draw(1);
    shot("grid");
    CHECK(marked() == 0u, "the grid starts on lane 1 (%u)", marked());
    btn(HB_BTN_PLAY);
    run_ms(1000.0);
    CHECK(peak == 0, "an empty set plays silence (peak %d)", peak);
    btn(HB_BTN_PLAY);
    CHECK(!running, "PLAY again: stopped");

    /* 2. ALGORITHM: the lane, on any page */
    enc(HB_ENC_ALGORITHM, 3); M.draw(1);
    CHECK(marked() == 3u && ui_edit() == LN(3), "ALGORITHM 3 clicks: lane 4 (%u)", marked());
    enc(HB_ENC_ALGORITHM, 40); M.draw(1);
    CHECK(marked() == 15u, "ALGORITHM stops at lane 16 (%u)", marked());
    shot("grid-16");
    btn(HB_BTN_SEQ); enc(HB_ENC_ALGORITHM, -13);
    CHECK(ui_edit() == LN(2), "in SEQ too: lane 3 (%u)", ui_edit());
    btn(HB_BTN_HOME); enc(HB_ENC_ALGORITHM, -40);
    CHECK(ui_where() == 0u && ui_edit() == LN(0), "back on the grid, lane 1");

    /* 3. the grid's white keys: the chosen lane's steps */
    for (s = 0; s < 16u; s += 4u) tap(WK[s]);
    enc(HB_ENC_ALGORITHM, 1); tap(WK[4]); tap(WK[12]);
    enc(HB_ENC_ALGORITHM, 3); for (s = 0; s < 16u; s += 2u) tap(WK[s]);
    for (s = 0, ok = 1; s < 16u; s++) ok &= (lanes[0].note[s] <= 127u) == !(s % 4u) && (lanes[1].note[s] <= 127u) == (s == 4u || s == 12u)
                                         && (lanes[4].note[s] <= 127u) == !(s % 2u) && lanes[2].note[s] > 127u;
    CHECK(ok, "the keys wrote: a kick on the beats, a snare on 2 and 4, eighth hats");
    M.draw(1);
    shot("beat");
    CHECK(screen[(26 + 1 + 2) * 240 + 84] != screen[(26 + 1 + 2) * 240 + 92], "the grid shows lane 1's step 1 (a hit), not step 2's (none)");
    enc(HB_ENC_ALGORITHM, -4);

    /* 4. playing: each lane on its voice */
    h = heard_n;
    btn(HB_BTN_PLAY);
    run_ms(2100.0);
    CHECK(heard_since(h, LN(0)) >= 4u && heard_since(h, LN(1)) >= 2u && heard_since(h, LN(4)) >= 8u && !heard_since(h, LN(2)),
          "a bar: kicks %u, snares %u, hats %u, claps %u", heard_since(h, LN(0)), heard_since(h, LN(1)), heard_since(h, LN(4)), heard_since(h, LN(2)));
    CHECK(peak > 0, "and it sounds");

    /* 5. mutes: at the next bar; twice before it: none; FX held: at once; SEL: lanes 9-16; stopped: at once */
    until_step(LN(4), 6);
    b0 = seq_bar();
    tap(BK[0]);
    CHECK(!lanes[0].mute, "black key 1 mid-bar: the kick still plays");
    for (i = 0; i < 3000u && !lanes[0].mute; i++) run_ms(1.0);
    CHECK(lanes[0].mute && seq_bar() == b0 + 1u && pos[LN(4)] == 0u, "it mutes as the next bar begins (bar %u of %u, step %u)", seq_bar(), b0 + 1u, pos[LN(4)] + 1u);
    h = heard_n; run_ms(1900.0);
    CHECK(!heard_since(h, LN(0)) && heard_since(h, LN(1)), "that bar: no kick, the snare on");
    until_step(LN(4), 3);
    tap(BK[0]); tap(BK[0]);
    b0 = seq_bar();
    for (i = 0; i < 2500u && seq_bar() == b0; i++) run_ms(1.0);
    run_ms(20.0);
    CHECK(lanes[0].mute, "pressed twice before the bar: as it was");
    bdown(HB_BTN_FX); tap(BK[1]); bup(HB_BTN_FX);
    CHECK(lanes[1].mute && ui_where() >> 8 == 0u, "FX held + black key 2: the snare muted at once, still on HOME");
    btn(HB_BTN_FX);
    CHECK(ui_where() >> 8 == 3u, "FX tapped alone: FX (%x)", ui_where());
    btn(HB_BTN_HOME);
    bdown(HB_BTN_SEL); tap(BK[0]); bup(HB_BTN_SEL);
    for (i = 0; i < 2500u && !lanes[8].mute; i++) run_ms(1.0);
    CHECK(lanes[8].mute && !lanes[4].mute, "SEL + black key 1: lane 9, at the bar");
    btn(HB_BTN_PLAY);
    tap(BK[2]);
    CHECK(lanes[2].mute, "stopped: at once");
    tap(BK[2]); tap(BK[0]); bdown(HB_BTN_SEL); tap(BK[0]); bup(HB_BTN_SEL); bdown(HB_BTN_FX); tap(BK[1]); bup(HB_BTN_FX);
    for (l = 0, ok = 1; l < NLANE; l++) ok &= !lanes[l].mute;
    CHECK(ok, "every lane playing again");

    /* 6. SOLO: a black key held a second; again: every lane as it was */
    lanes[6].mute = 1u;
    kdown(BK[4], 100); run_ms(1200.0); kup(BK[4]); run_ms(20.0);
    for (l = 0, ok = 1; l < NLANE; l++) ok &= lanes[l].mute == (l != 4u);
    CHECK(ok, "black key 5 held: SOLO, lane 5 alone");
    kdown(BK[4], 100); run_ms(1200.0); kup(BK[4]); run_ms(20.0);
    for (l = 0, ok = 1; l < NLANE; l++) ok &= lanes[l].mute == (l == 6u);
    CHECK(ok, "held again: every lane as it was (lane 7 still muted)");
    lanes[6].mute = 0;

    /* 7. FILL: held; SEL + it: the next bar */
    kdown(BK[8], 100); run_ms(20.0);
    CHECK(FILLING, "black key 9 held: FILL");
    kup(BK[8]); run_ms(20.0);
    CHECK(!FILLING, "let go: none");
    btn(HB_BTN_PLAY);
    until_step(LN(4), 5);
    bdown(HB_BTN_SEL); tap(BK[8]); bup(HB_BTN_SEL);
    CHECK(!FILLING, "SEL + black key 9: not yet");
    b0 = seq_bar();
    for (i = 0; i < 2500u && seq_bar() == b0; i++) run_ms(1.0);
    run_ms(5.0);
    CHECK(FILLING, "the next bar: a fill");
    for (i = 0; i < 2500u && seq_bar() == b0 + 1u; i++) run_ms(1.0);
    run_ms(5.0);
    CHECK(!FILLING, "and only that bar");

    /* 8. PADS: the white keys hit lanes 1-16; REC keeps a hit at the nearest step, not played twice */
    tap(BK[9]);
    h = voice_count[LN(2)];
    tap(WK[2]);
    run_ms(10.0);
    CHECK(voice_count[LN(2)] == h + 1u && ui_edit() == LN(2), "PADS: white key 3 hits the clap, and chooses it");
    btn(HB_BTN_REC);
    until_step(LN(2), 3);
    run_ms(80.0);                                       /* (two thirds of a step on: the next is nearer) */
    h = heard_n;
    tap(WK[2]);
    CHECK(lanes[2].note[4] <= 127u && lanes[2].note[3] > 127u, "a late hit: kept at step 5, the nearest");
    run_ms(120.0);
    CHECK(!heard_since(h, LN(2)), "and not played again as step 5 comes (%u)", heard_since(h, LN(2)));
    until_step(LN(2), 8);
    run_ms(15.0);
    tap(WK[2]);
    CHECK(lanes[2].note[8] <= 127u, "an early-in-the-step hit: kept at step 9");
    h = heard_n;
    run_ms(2000.0);
    CHECK(heard_since(h, LN(2)) == 2u, "the next bar plays both (%u)", heard_since(h, LN(2)));
    btn(HB_BTN_REC);
    tap(BK[9]);
    CHECK(!rec_skip[LN(2)], "nothing left waiting");

    /* 9. black key 11: the SONG page */
    tap(BK[10]);
    CHECK(ui_where() == (0u << 8 | 4u), "black key 11: HOME > SONG (%x)", ui_where());
    btn(HB_BTN_SEQ); btn(HB_BTN_HOME);

    /* 10. the room (12 classic drums): a hit on all 16 together, the softest gives way */
    btn(HB_BTN_PLAY);
    for (l = 0; l < NLANE; l++) { lanes[l].note[0] = 48u; lanes[l].vel[0] = (uint8_t)(60u + l * 4u); lanes[l].gate[0] = 4u; lanes[l].mute = 0; }
    seq_preview();
    btn(HB_BTN_PLAY);
    for (i = 0, most = 0, b0 = 0; i < 400u; i++) { run_ms(5.0); if (voice_lanes_weight() > most) most = voice_lanes_weight(); if (voice_lanes_on() > b0) b0 = voice_lanes_on(); }
    CHECK(most <= 48u && b0 >= 10u, "16 lanes hit together: their room (48) never over (%u, %u of them)", most, b0);
    btn(HB_BTN_PLAY);

    /* 11. 64 steps: STEPS, OCT's pages, the keys there */
    enc(HB_ENC_ALGORITHM, -10);
    enc(HB_ENC_KNOB1, 100);
    CHECK(track_len(LN(0)) == 64u, "STEPS: up to 64 (%u)", track_len(LN(0)));
    btn(HB_BTN_OCT_UP); btn(HB_BTN_OCT_UP); btn(HB_BTN_OCT_UP); btn(HB_BTN_OCT_UP);
    tap(WK[1]);
    CHECK(lanes[0].note[49] <= 127u, "OCT+ three times (a fourth stays): white key 2 is step 50");
    M.draw(1);
    shot("64");
    enc(HB_ENC_KNOB1, -48);
    CHECK(track_len(LN(0)) == 16u, "back to 16");

    /* 12. patterns: ARP, the PATTERNS page, queued at the bar, at once, the edits kept */
    btn(HB_BTN_ARP);
    CHECK(ui_where() == 2u, "ARP tapped: HOME > PATTERNS (%x)", ui_where());
    h = pat_hits(0);
    tap(WK[1]);
    CHECK(pat_cur == 1u && pat_hits(1) == 0u && pat_hits(0) == h && h > 0u, "stopped: pattern 2 at once, empty; pattern 1 kept (%u hits)", h);
    M.draw(1);
    shot("patterns");
    while (ui_where() != 0u) btn(HB_BTN_HOME);
    tap(WK[0]); tap(WK[8]);
    enc(HB_ENC_ALGORITHM, 4); tap(WK[2]); tap(WK[6]); tap(WK[10]); tap(WK[14]); enc(HB_ENC_ALGORITHM, -4);
    CHECK(pat_hits(1) == 6u, "pattern 2: a kick and four hats written (%u)", pat_hits(1));
    btn(HB_BTN_PLAY);
    until_step(LN(4), 5);
    bdown(HB_BTN_ARP); tap(WK[0]); bup(HB_BTN_ARP);
    CHECK(pat_cur == 1u && pat_queued() == 0u, "ARP + white key 1 playing: queued (%u, %u)", pat_cur, pat_queued());
    b0 = seq_bar();
    for (i = 0; i < 3000u && pat_cur == 1u; i++) run_ms(1.0);
    CHECK(pat_cur == 0u && seq_bar() == b0 + 1u && lanes[0].note[4] <= 127u, "pattern 1 from the next bar");
    enc(HB_ENC_ALGORITHM, 3); tap(WK[6]); enc(HB_ENC_ALGORITHM, -3);
    bdown(HB_BTN_ARP); tap(WK[1]); bup(HB_BTN_ARP);
    for (i = 0; i < 3000u && pat_cur == 0u; i++) run_ms(1.0);
    run_ms(30.0);
    CHECK(pat_cur == 1u && lanes[3].note[6] > 127u, "pattern 2 in");
    until_step(LN(4), 9);
    bdown(HB_BTN_ARP); bdown(HB_BTN_SEL); tap(WK[0]); bup(HB_BTN_SEL); bup(HB_BTN_ARP);
    for (i = 0; i < 400u && pat_cur == 1u; i++) run_ms(1.0);
    CHECK(pat_cur == 0u && i < 160u && pos[LN(4)] >= 9u, "ARP + SEL: at once, mid-bar (%u ms, step %u)", i, pos[LN(4)] + 1u);
    CHECK(lanes[3].note[6] <= 127u, "and the rim written in pattern 1 just before it went is there");
    btn(HB_BTN_PLAY);

    /* 13. the song: pattern 1 a bar, pattern 2 two, round */
    tap(BK[10]);
    enc(HB_ENC_KNOB2, 1); enc(HB_ENC_KNOB3, -3);
    enc(HB_ENC_KNOB1, 1); enc(HB_ENC_KNOB2, 1); enc(HB_ENC_KNOB2, 1); enc(HB_ENC_KNOB3, -2);
    enc(HB_ENC_KNOB4, 1);
    CHECK(rsong_n == 2u && rsong[0].pat == 0u && rsong[0].bars == 1u && rsong[1].pat == 1u && rsong[1].bars == 2u && set.song_on,
          "two entries: 1 x 1 bar, 2 x 2 bars (%u: %u x %u, %u x %u)", rsong_n, rsong[0].pat + 1u, rsong[0].bars, rsong[1].pat + 1u, rsong[1].bars);
    M.draw(1);
    shot("song");
    btn(HB_BTN_PLAY);
    {
        uint32_t seen[8], n = 0, last = 99u;
        for (i = 0; i < 9000u && n < 8u; i++) {
            run_ms(1.0);
            if (pat_cur != last) { last = pat_cur; seen[n++] = seq_bar() * 10u + pat_cur; }
        }
        CHECK(n >= 4u && seen[0] % 10u == 0u && seen[1] % 10u == 1u && seen[2] % 10u == 0u && seen[1] / 10u == seen[0] / 10u + 1u
              && seen[2] / 10u == seen[1] / 10u + 2u && seen[3] / 10u == seen[2] / 10u + 1u,
              "the song: 1, a bar later 2, two bars later 1, then 2 (%u %u %u %u)", seen[0], seen[1], seen[2], seen[3]);
    }
    btn(HB_BTN_PLAY);
    enc(HB_ENC_KNOB4, -1);

    /* 14. sets: SAVE keeps set 1 in 3 banks; cleared, then loaded back; set 2 fresh; set 1 again; on power-on */
    {
    uint32_t h0 = pat_hits(0), h1 = pat_hits(1), cur = pat_cur;
    bdown(HB_BTN_SAVE); run_ms(900.0); bup(HB_BTN_SAVE);
    CHECK(saves >= 1u && banks_n[1] > 0u && !banks_n[4], "SAVE held: set 1 kept (banks %u %u %u)", banks_n[1], banks_n[2], banks_n[3]);
    btn(HB_BTN_ARP);
    bdown(HB_BTN_SEL); bdown(HB_BTN_OCT_DOWN); run_ms(1100.0); bup(HB_BTN_OCT_DOWN); bup(HB_BTN_SEL);
    CHECK(pat_hits(pat_cur) == 0u, "SEL + OCT- held a second on PATTERNS: the playing one cleared");
    rsong_n = 0;
    btn(HB_BTN_SEL);
    CHECK(pat_cur == cur && pat_hits(0) == h0 && pat_hits(1) == h1 && h1 == 6u && rsong_n == 2u, "SEL: set 1 back as kept (pattern %u, %u and %u hits)", pat_cur + 1u, pat_hits(0), pat_hits(1));
    enc(HB_ENC_KNOB1, 1); btn(HB_BTN_SEL);
    for (l = 0, ok = 1; l < NPAT; l++) ok &= !pat_hits(l);
    CHECK(ok && rset_cur == 1u, "SET 2, SEL: a fresh set");
    enc(HB_ENC_KNOB1, -1); btn(HB_BTN_SEL);
    CHECK(rset_cur == 0u && pat_hits(1) == 6u, "SET 1, SEL: back");
    CHECK(M.init(&host) == 0 && pat_hits(1) == h1 && pat_hits(0) == h0, "power on again: set 1 as kept");
    }
    while (ui_where() != 0u) btn(HB_BTN_HOME);

    /* 15. the patterns' room: a full one, and copies until there is none */
    for (l = 0; l < NLANE; l++) { lanes[l].len = MAXSTEP; for (s = 0; s < MAXSTEP; s++) { lanes[l].note[s] = 48u; } }
    for (i = 0, ok = 0; i < NPAT; i++) if (i != pat_cur && pat_copy(pat_cur, i) == -1) { ok = 1u; break; }
    CHECK(ok && pat_hits(pat_cur) == 1024u, "a full pattern (1024 hits): no room for a copy of it (%u)", pat_hits(pat_cur));
    pat_clear(pat_cur);

    /* 16. locks: on ENV a step held and a knob turned; played with its note; gone turned back; with its pattern */
    for (l = 0; l < NLANE; l++) { lanes[l].len = 16u; for (s = 0; s < MAXSTEP; s++) lanes[l].note[s] = REST; lanes[l].mute = 0; }
    lanes[0].note[0] = lanes[0].note[4] = 48u; lanes[0].vel[0] = lanes[0].vel[4] = 100u;
    seq_preview();
    enc(HB_ENC_ALGORITHM, -20);
    btn(HB_BTN_ENV);
    kdown(WK[0], 100); run_ms(20.0); enc(HB_ENC_KNOB2, 20); kup(WK[0]); run_ms(20.0);
    {
        uint8_t lp[6], lv[6];
        uint32_t n = lock_take(0, 0, lp, lv, 6);
        CHECK(n == 1u && lv[0] == (uint8_t)(lanes[0].snd[lp[0]] + 20u) && lanes[0].note[0] <= 127u && lock_count() == 1u,
              "ENV, step 1 held, KNOB 2 +20: locked (%u locks), the step still on", n);
        M.draw(1); shot("env-lock");
        btn(HB_BTN_PLAY);
        until_step(LN(0), 0); run_ms(20.0);
        n = voice_lane_locks(0, lp, lv);
        CHECK(n == 1u && lv[0] == (uint8_t)(lanes[0].snd[lp[0]] + 20u), "step 1 plays the kick with it (%u)", n);
        until_step(LN(0), 4); run_ms(20.0);
        CHECK(voice_lane_locks(0, lp, lv) == 0u, "step 5 plays it as the lane has it");
        btn(HB_BTN_PLAY);
        kdown(WK[0], 100); run_ms(20.0); enc(HB_ENC_KNOB2, -20); kup(WK[0]); run_ms(20.0);
        CHECK(lock_count() == 0u && lanes[0].note[0] <= 127u, "turned back: unlocked");
        kdown(WK[4], 100); run_ms(20.0); enc(HB_ENC_KNOB2, -10); kup(WK[4]); run_ms(20.0);
        h = pat_cur;
        btn(HB_BTN_ARP); tap(WK[(h + 1u) % 16u]);
        CHECK(lock_count() == 0u, "another pattern: its own locks (none)");
        tap(WK[h]);
        CHECK(lock_count() == 1u && lock_val(0, 4, lp[0]) >= 0, "back: the lock kept with its pattern");
    }

    /* 17. conditions and retrigs, on SEQ's TRIG page */
    while (ui_where() >> 8 != 1u) btn(HB_BTN_SEQ);
    while ((ui_where() & 0xFFu) != 2u) btn(HB_BTN_SEQ);
    kdown(WK[0], 100); run_ms(20.0); enc(HB_ENC_KNOB1, CD_FIRST); kup(WK[0]); run_ms(20.0);
    CHECK(lanes[0].cond[0] == CD_FIRST && lanes[0].note[0] <= 127u, "SEQ > TRIG, step 1 held, CONDITION: FIRST (%u)", lanes[0].cond[0]);
    M.draw(1); shot("trig");
    lanes[1].note[4] = 48u; lanes[1].cond[4] = CD_FILL;                 /* the snare: in fills only */
    lanes[2].note[2] = 48u; lanes[2].cond[2] = CD_AB;                   /* the clap: 1:2 */
    lanes[2].note[6] = 48u; lanes[2].cond[6] = CD_PREV;                 /* and with it */
    lanes[3].note[8] = 48u; lanes[3].cond[8] = CD_NEIGH;                /* the rim: as the clap above it */
    lanes[4].note[2] = 48u; lanes[4].vel[2] = 120u;                     /* the hat: 4 hits, 1/32 apart, softer */
    kdown(WK[2], 100); run_ms(20.0); kup(WK[2]); run_ms(20.0);         /* (on the clap's lane: chosen below) */
    lanes[4].rtrig[2] = (uint8_t)(3u | 4u << 3); lanes[4].rfade[2] = (uint8_t)(int8_t)-50;
    seq_preview();
    h = heard_n;
    btn(HB_BTN_PLAY);
    run_ms(4 * 2000.0 + 50.0);
    btn(HB_BTN_PLAY);
    {
        uint32_t k1 = 0, sn = 0, cl[2] = {0, 0}, rim = 0, hat = 0, at[8], vv[8];
        for (i = h; i < heard_n; i++) {
            const heard_t *g = &heard_log[i % NHEARD_LOG];
            if (g->t == LN(0) && g->st == 0u) k1++;
            if (g->t == LN(1)) sn++;
            if (g->t == LN(2)) cl[g->st == 6u]++;
            if (g->t == LN(3)) rim++;
            if (g->t == LN(4) && hat < 8u) { at[hat] = g->at; vv[hat] = g->vel; hat++; }
        }
        CHECK(k1 == 1u, "FIRST: the kick's step 1 in the first bar only (%u)", k1);
        CHECK(sn == 0u, "FILL: the snare not without one (%u)", sn);
        CHECK(cl[0] == 2u && cl[1] == 2u && rim == 2u, "1:2 twice in 4 bars, PREVIOUS and NEIGHBOUR with it (%u %u %u)", cl[0], cl[1], rim);
        CHECK(hat == 8u && at[1] > at[0] && at[1] - at[0] > 2500u && at[1] - at[0] < 3000u && vv[0] == 120u && vv[3] < vv[2] && vv[3] == 60u,
              "a retrig: 4 hits 1/32 apart (%u samples), from 120 down to %u", hat > 1u ? at[1] - at[0] : 0u, hat > 3u ? vv[3] : 0u);
    }
    kdown(BK[8], 100);
    h = heard_n;
    btn(HB_BTN_PLAY); run_ms(500.0); btn(HB_BTN_PLAY);
    kup(BK[8]);
    for (i = h, s = 0; i < heard_n; i++) s += heard_log[i % NHEARD_LOG].t == LN(1);
    CHECK(s == 1u, "FILL held: the snare (%u)", s);
    bdown(HB_BTN_SAVE); run_ms(900.0); bup(HB_BTN_SAVE);
    lanes[0].cond[0] = 0; lock_drop_lane(0);
    btn(HB_BTN_ARP); btn(HB_BTN_SEL);
    CHECK(lanes[0].cond[0] == CD_FIRST && lanes[4].rtrig[2] == (3u | 4u << 3) && lock_count() == 1u, "kept with the set, and back");

    /* 18. the new drums: each sounds and dies away; the lane's filter; chokes; the bus; PUMP */
    btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
    for (l = 0; l < NLANE; l++) lanes[l].mute = 0;
    {
        uint32_t d, bad = 0, quiet = 0;
        char nm[24], path[512];
        FILE *f;
        cap_max = 44100u * 2u * 40u; cap = malloc(cap_max * sizeof *cap); cap_n = 0;
        for (d = DR_KICK; d < DR_N; d++) {                /* (every drum, the old ones first, for the WAV) */
            uint32_t r;
            if (d == DR_KIT) continue;
            lanes[8].snd[D_DRUM] = (uint8_t)d;
            if (IS_MACH(d)) mach_defaults(lanes[8].snd, d);   /* (a machine: its first sound) */
            run_ms(d >= DR_SHAKER ? 300.0 : 100.0);
            esum = 0.0; dsum = 0.0; peak = 0;
            for (r = 0; r < 4u; r++) { voice_lane_hit(8, 48, r & 1u ? 70u : 120u); run_ms(r == 3u ? 1000.0 : 250.0); }
            voice_lane_off(8);                          /* (a BASS: its key let go) */
            if (d >= DR_SHAKER && (esum < 1e8 || peak < 500)) { quiet++; printf("  %s: quiet\n", sound_value(E_DRUMS, D_DRUM, (uint8_t)d, nm)); }
            printf("  %-11s peak %5d, about %5.0f Hz\n", sound_value(E_DRUMS, D_DRUM, (uint8_t)d, nm), peak, sqrt(dsum / (esum * 0.5 + 1.0)) * 44100.0 / 6.2832);
            if (d >= DR_SHAKER) {
                uint32_t k;
                for (k = 0; k < 2000u && voice_lane_on(8); k++) { uint32_t was = cap_n; uint8_t *c = (uint8_t *)cap; (void)c; run_ms(5.0); if (cap_n > was) cap_n = was; }   /* (its tail, not kept) */
                if (voice_lane_on(8)) { bad++; printf("  %s: still sounding\n", sound_value(E_DRUMS, D_DRUM, (uint8_t)d, nm)); }
            }
        }
        snprintf(path, sizeof path, "%s/recess-drums.wav", outdir);
        if ((f = fopen(path, "wb"))) {                  /* every drum: two loud and two soft hits each */
            uint32_t bytes = cap_n * 2u, v;
            fwrite("RIFF", 1, 4, f); v = 36u + bytes; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
            v = 16u; fwrite(&v, 4, 1, f); v = 1u | 2u << 16; fwrite(&v, 4, 1, f); v = 44100u; fwrite(&v, 4, 1, f);
            v = 44100u * 4u; fwrite(&v, 4, 1, f); v = 4u | 16u << 16; fwrite(&v, 4, 1, f); fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
            fwrite(cap, 2, cap_n, f); fclose(f);
        }
        free(cap); cap = 0;
        CHECK(!quiet && !bad, "the 13 new drums: each sounds, and stops (%u quiet, %u on)", quiet, bad);
    }
    {
        double open, shut;
        lanes[4].snd[D_FTYPE] = 0; lanes[4].snd[D_CUTOFF] = 127;
        esum = 0.0; voice_lane_hit(4, 48, 110); run_ms(300.0); open = esum;
        lanes[4].snd[D_CUTOFF] = 20; run_ms(500.0);
        esum = 0.0; voice_lane_hit(4, 48, 110); run_ms(300.0); shut = esum;
        CHECK(shut < open * 0.2, "the closed hat through LOW at 20: much quieter (%.3f of it)", shut / open);
        lanes[4].snd[D_FTYPE] = 1; lanes[4].snd[D_CUTOFF] = 0; run_ms(500.0);
        {                                               /* (four hits each: a hat's noise differs a few % hit to hit) */
            double hi = 0.0, op = 0.0;
            uint32_t z;
            for (z = 0; z < 4u; z++) { esum = 0.0; voice_lane_hit(4, 48, 110); run_ms(300.0); hi += esum; }
            lanes[4].snd[D_FTYPE] = 0; lanes[4].snd[D_CUTOFF] = 127; run_ms(500.0);
            for (z = 0; z < 4u; z++) { esum = 0.0; voice_lane_hit(4, 48, 110); run_ms(300.0); op += esum; }
            CHECK(hi > op * 0.95 && hi < op * 1.05, "HIGH at 0: as open (%.3f)", hi / op);
        }
        lanes[4].snd[D_FTYPE] = 0; lanes[4].snd[D_CUTOFF] = 127;
    }
    CHECK(lanes[4].snd[D_CHOKE] == 1u && lanes[5].snd[D_CHOKE] == 1u && !lanes[0].snd[D_CHOKE], "the hats in choke group A, the rest none");
    voice_lane_hit(5, 48, 110); run_ms(200.0);
    CHECK(voice_lane_on(5), "the open hat rings");
    voice_lane_hit(4, 48, 110); run_ms(60.0);
    CHECK(!voice_lane_on(5), "the closed hat cuts it");
    lanes[8].snd[D_CHOKE] = lanes[9].snd[D_CHOKE] = 2u;
    lanes[8].snd[D_DRUM] = DR_TOM;
    run_ms(3000.0);
    voice_lane_hit(8, 48, 110); run_ms(100.0); voice_lane_hit(9, 48, 110); run_ms(60.0);
    CHECK(!voice_lane_on(8) && voice_lane_on(9), "two toms in group B: the second cuts the first");
    voice_lane_hit(10, 48, 110); run_ms(60.0);
    CHECK(voice_lane_on(9) && voice_lane_on(10), "a third, in no group: both on");
    lanes[8].snd[D_CHOKE] = lanes[9].snd[D_CHOKE] = 0;
    run_ms(3000.0);
    {
        int32_t dry, bus;
        double edry, ebus;
        kit_load(0, 0);                                 /* (the machines' first kit from here) */
        run_ms(500.0);
        peak = 0; esum = 0.0; voice_lane_hit(0, 48, 127); voice_lane_hit(1, 48, 127); run_ms(200.0); dry = peak; edry = esum;
        run_ms(2500.0);
        btn(HB_BTN_GLO); while (ui_where() != (6u << 8 | 3u)) btn(HB_BTN_GLO);   /* (GLO > BUS: the KEY's place) */
        enc(HB_ENC_KNOB1, 100); enc(HB_ENC_KNOB3, -30);
        CHECK(rcs.comp == 100u && rcs.attack == 0u, "GLO > BUS: COMPRESS 100, ATTACK 0");
        M.draw(1); shot("bus");
        peak = 0; esum = 0.0; voice_lane_hit(0, 48, 127); voice_lane_hit(1, 48, 127); run_ms(200.0); bus = peak; ebus = esum;
        CHECK(ebus < edry * 0.6, "compressed: the loudness down (%.0f%% of it; the peak %d from %d)", ebus * 100.0 / edry, bus, dry);
        rcs.comp = 0; rcs.attack = 30;
    }
    btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO); btn(HB_BTN_GLO);   /* (GLO > PUMP: the SHIMMER's place) */
    CHECK(ui_where() == (6u << 8 | 8u), "GLO > PUMP (%x)", ui_where());
    enc(HB_ENC_KNOB2, 100);
    M.draw(1); shot("pump");
    run_ms(2000.0);
    voice_lane_hit(0, 48, 110); run_ms(15.0);
    CHECK(rcs.pdepth == 100u && pumpg[LN(4)] < 0.2f && pumpg[LN(0)] == 1.0f, "PUMP on the kick: the hat ducked (%.2f), the kick not", (double)pumpg[LN(4)]);
    run_ms(600.0);
    CHECK(pumpg[LN(4)] > 0.8f, "and back (%.2f)", (double)pumpg[LN(4)]);
    lanes[4].snd[D_PUMP] = 0;
    voice_lane_hit(0, 48, 110); run_ms(15.0);
    CHECK(pumpg[LN(4)] == 1.0f, "its PUMP at 0: untouched");
    btn(HB_BTN_SAVE); bdown(HB_BTN_SAVE); run_ms(900.0); bup(HB_BTN_SAVE);
    rcs.pdepth = 0;
    btn(HB_BTN_ARP); btn(HB_BTN_SEL);
    CHECK(rcs.pdepth == 100u, "PUMP kept with the set");

    /* 19. the modules RECESS keeps (no CHORDS, no SCALE...) and its own; partners are lanes */
    CHECK(npick(KIND_RH) == 33u && npick(KIND_PI) == 7u && npick(KIND_FX) == 41u, "the pickers: 32 rhythm, 6 pitch, 40 FX (%u %u %u)",
          npick(KIND_RH) - 1u, npick(KIND_PI) - 1u, npick(KIND_FX) - 1u);
    {
        uint32_t k, bad = 0;
        for (k = 0; k < npick(KIND_PI); k++) bad += mod_at(KIND_PI, k) == P_CHORDS || mod_at(KIND_PI, k) == P_MARKOV;
        for (k = 0; k < npick(KIND_FX); k++) bad += mod_at(KIND_FX, k) == F_SCALE || mod_at(KIND_FX, k) == F_ARP || mod_at(KIND_FX, k) == F_HARMONY;
        CHECK(!bad, "none of the dropped ones");
    }
    btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
    for (l = 0; l < NLANE; l++) { lanes[l].len = 16u; lanes[l].mute = 0; for (s = 0; s < MAXSTEP; s++) { lanes[l].note[s] = REST; lanes[l].cond[s] = lanes[l].rtrig[s] = 0; } lock_drop_lane(l); }
    for (s = 0; s < 16u; s += 4u) lanes[0].note[s] = 48u;  /* a kick on the beats */
    for (s = 2; s < 16u; s += 4u) lanes[4].note[s] = 48u;  /* hats off them */
    seq_preview();
    {
        uint32_t pass, b0, b1, changed = 0, grew = 0, far = 0;
        uint8_t was[16];
        /* BREED on lane 9, its partner the kick (lane 1), its own steps the hats' */
        for (s = 2; s < 16u; s += 4u) lanes[8].note[s] = 48u;
        slot_type(LN(8), KIND_RH, 0, R_BREED);
        slot_set(slot_of(LN(8), KIND_RH, 0), KIND_RH, 0, 0); slot_set(slot_of(LN(8), KIND_RH, 0), KIND_RH, 2, 1);
        /* SPROUT on lane 10 from one hit; WANDER on lane 11 from the hats' steps; STYLE on lane 12 from the kick's */
        slot_type(LN(9), KIND_RH, 0, R_SPROUT); slot_set(slot_of(LN(9), KIND_RH, 0), KIND_RH, 3, 1);
        lanes[10].note[2] = lanes[10].note[10] = 48u;
        slot_type(LN(10), KIND_RH, 0, R_WANDER); slot_set(slot_of(LN(10), KIND_RH, 0), KIND_RH, 0, 2);
        for (s = 0; s < 16u; s += 4u) lanes[11].note[s] = 48u;
        slot_type(LN(11), KIND_RH, 0, R_STYLE); slot_set(slot_of(LN(11), KIND_RH, 0), KIND_RH, 2, 1);
        seq_preview();
        btn(HB_BTN_PLAY);
        for (pass = 0; pass < 8u; pass++) {
            for (s = 0; s < 16u; s++) was[s] = (uint8_t)(disp[LN(8)][s].kind == K_WRITTEN || disp[LN(8)][s].kind == K_ADDED);
            b0 = seq_bar();
            while (seq_bar() == b0) run_ms(5.0);
            run_ms(30.0);
            for (s = 0; s < 16u; s++) changed += was[s] != (disp[LN(8)][s].kind == K_WRITTEN || disp[LN(8)][s].kind == K_ADDED);
        }
        b1 = 0;
        for (s = 0; s < 16u; s++) {
            uint32_t d2 = s > 2u ? s - 2u : 2u - s, d10 = s > 10u ? s - 10u : 10u - s;
            if (d2 > 8u) d2 = 16u - d2;
            if (d10 > 8u) d10 = 16u - d10;
            b1 += bit(slot_of(LN(9), KIND_RH, 0), s);
            if (bit(slot_of(LN(10), KIND_RH, 0), s) && d2 > 2u && d10 > 2u) far++;
        }
        grew = b1;
        CHECK(changed > 0u, "BREED: its children change, pass by pass (%u steps)", changed);
        CHECK(grew >= 4u, "SPROUT from one hit: %u after 8 passes", grew);
        CHECK(far == 0u, "WANDER: its hits stay within 2 steps of home");
        for (s = 0, b1 = 0; s < 16u; s++) b1 += bit(slot_of(LN(11), KIND_RH, 0), s);
        CHECK(b1 >= 1u && b1 <= 10u, "STYLE: bars in the kick's style (%u hits)", b1);
        slot_set(slot_of(LN(8), KIND_RH, 0), KIND_RH, 5, 2); slot_set(slot_of(LN(8), KIND_RH, 0), KIND_RH, 6, 1);   /* MOST 2, THE ONE */
        for (pass = 0; pass < 2u; pass++) { b0 = seq_bar(); while (seq_bar() == b0) run_ms(5.0); }
        run_ms(30.0);
        for (s = 0, b1 = 0; s < 16u; s++) b1 += bit(slot_of(LN(8), KIND_RH, 0), s);
        CHECK(b1 <= 2u && bit(slot_of(LN(8), KIND_RH, 0), 0), "BREED MOST 2, THE ONE: at most two hits, the first always (%u)", b1);
        btn(HB_BTN_PLAY);
    }
    {
        /* lot 8, pass by pass on lanes 10 and 11: SPROUT HOLD, PRUNE, NEW SOFT, THE ONE; WANDER WAY, KEEP, RESET, SOFTER */
        ctx_t c;
        rh_out_t o;
        slot_t *f;
        uint32_t p, n, ok, st, young = 0, soft = 0, lr, bad;
        memset(&c, 0, sizeof c); c.t = LN(9); c.len = 16; c.tr = TR(LN(9));
        for (s = 0; s < 16u; s++) lanes[9].note[s] = REST;
        CHECK(slot_type(LN(9), KIND_RH, 0, R_SPROUT) >= 0, "SPROUT again"); f = slot_of(LN(9), KIND_RH, 0);
        slot_set(f, KIND_RH, 3, 1); slot_set(f, KIND_RH, 5, 2); slot_set(f, KIND_RH, 4, 3); slot_set(f, KIND_RH, 6, 1);
        f->notes[63] = REST;                            /* (seeded again, from one hit) */
        for (p = 0, ok = 0; p <= 9u; p++) {             /* one hit to 8 (MOST 50%) by pass 7, held 2 passes */
            c.pass = p; rcs_pass(&c, KIND_RH, f);
            if (p == 1u) for (st = 1; st < 16u; st++) if (bit(f, st)) { c.st = st; rcs_rh(&c, f, &o); young = st; soft = o.vel; }
        }
        n = count_bits(f); ok = f->notes[0] == 0u;
        c.pass = 10; rcs_pass(&c, KIND_RH, f); ok = ok && f->notes[0] == 1u;
        c.pass = 11; rcs_pass(&c, KIND_RH, f);
        CHECK(n == 8u && ok && count_bits(f) == 5u && soft == 26u, "SPROUT HOLD 2: 8 hits, held; PRUNE 3: 5 (%u); NEW SOFT: the new one at "
              "step %u a quarter (%u)", count_bits(f), young + 1u, soft);
        slot_set(f, KIND_RH, 3, 0); slot_set(f, KIND_RH, 7, 1); slot_set(f, KIND_RH, 4, 8); f->notes[63] = REST;
        lanes[9].note[6] = 48u;
        for (p = 0, bad = 0; p < 8u; p++) { c.pass = p; rcs_pass(&c, KIND_RH, f); bad += p && !bit(f, 0); }
        CHECK(!bad && bit(f, 6), "SPROUT THE ONE: always there (%u passes without), its steps kept", bad);
        lanes[9].note[6] = REST;

        c.t = LN(10); c.tr = TR(LN(10));                /* WANDER from one hit, step 1: 4 moves a pass, up to 2 away */
        for (s = 0; s < 16u; s++) lanes[10].note[s] = (uint8_t)(s ? REST : 48u);
        for (lr = 1; lr <= 2u; lr++) {
            slot_type(LN(10), KIND_RH, 0, R_WANDER); f = slot_of(LN(10), KIND_RH, 0);
            slot_set(f, KIND_RH, 0, 4); slot_set(f, KIND_RH, 1, 0); slot_set(f, KIND_RH, 4, lr);
            for (p = 0, bad = 0, n = 0; p < 6u; p++) {
                c.pass = p; rcs_pass(&c, KIND_RH, f);
                bad += lr == 1u ? bit(f, 15) || bit(f, 14) : bit(f, 1) || bit(f, 2);
                n += !bit(f, 0);
            }
            CHECK(!bad && n, "WANDER WAY %s: only that way (%u passes away)", lr == 1u ? "LATER" : "EARLIER", n);
        }
        slot_set(f, KIND_RH, 4, 0); slot_set(f, KIND_RH, 7, 100);
        for (st = 0; st < 16u; st++) put_bit(f, st, st == 5u);
        c.st = 5; rcs_rh(&c, f, &o); soft = o.hit ? o.vel : 0u;
        slot_set(f, KIND_RH, 6, 2); c.pass = 6; rcs_pass(&c, KIND_RH, f);
        CHECK(soft == 1u && count_bits(f) == 1u && bit(f, 0), "WANDER SOFTER 100: the stray as soft as it goes (%u); RESET 2: home again", soft);
        slot_set(f, KIND_RH, 6, 0); slot_set(f, KIND_RH, 5, 1);
        for (p = 7, bad = 0; p < 13u; p++) { c.pass = p; rcs_pass(&c, KIND_RH, f); bad += !bit(f, 0); }
        CHECK(!bad, "WANDER KEEP THE ONE: it stays (%u passes away)", bad);
        lanes[10].note[0] = REST; lanes[10].note[2] = lanes[10].note[10] = 48u;
        c.t = LN(11); c.tr = TR(LN(11));                /* STYLE on the kick's steps: KEEP 100; THE ONE */
        f = slot_of(LN(11), KIND_RH, 0);
        slot_set(f, KIND_RH, 4, 100); slot_set(f, KIND_RH, 2, 1); c.pass = 1; rcs_pass(&c, KIND_RH, f);
        for (st = 0, bad = 0; st < 16u; st++) bad += bit(f, st) != (lanes[11].note[st] <= 127u);
        slot_set(f, KIND_RH, 4, 0); slot_set(f, KIND_RH, 1, 0); slot_set(f, KIND_RH, 3, 1);
        for (p = 2, n = 0; p < 12u; p++) { c.pass = p; rcs_pass(&c, KIND_RH, f); n += !bit(f, 0); }
        CHECK(!bad && !n, "STYLE KEEP 100: as written (%u off); THE ONE: always there", bad);
    }
    {
        /* FILL on the snare lane: ROLL over the last 4 steps every 2 bars */
        uint32_t i, ends = 0, h0;
        for (l = 8; l < 12u; l++) slot_type(LN(l), KIND_RH, 0, R_STEPS);
        slot_add(LN(1), KIND_FX); slot_type(LN(1), KIND_FX, 0, F_FILL);
        slot_set(slot_of(LN(1), KIND_FX, 0), KIND_FX, 1, 1);
        seq_preview();
        h0 = heard_n;
        btn(HB_BTN_PLAY); run_ms(4 * 2000.0 + 50.0); btn(HB_BTN_PLAY);
        for (i = h0; i < heard_n; i++) if (heard_log[i % NHEARD_LOG].t == LN(1) && heard_log[i % NHEARD_LOG].st >= 12u) ends++;
        CHECK(ends == 8u, "FILL: a roll over the last 4 steps of every second bar (%u hits)", ends);
        {                                               /* lot 12, step by step: FILL SPEED, LANDING, SKIP; ORNAMENT QUIETER, WIDE */
            ctx_t c;
            notes_t q;
            slot_t *f = slot_of(LN(1), KIND_FX, 0);
            uint32_t a, b, k, n;
            memset(&c, 0, sizeof c); c.t = LN(1); c.len = 16; c.tr = TR(LN(1)); c.last = 48;
            c.pass = 1; c.pos = c.st = 12;
            slot_set(f, KIND_FX, 4, 1); q.n = 0; fx_note(&c, f, 0, &q); a = q.n;
            slot_set(f, KIND_FX, 4, 2); q.n = 0; fx_note(&c, f, 0, &q); b = q.n; slot_set(f, KIND_FX, 4, 0);
            slot_set(f, KIND_FX, 5, 1); c.pass = 2; c.pos = c.st = 0; q.n = 0; fx_note(&c, f, 0, &q); k = q.n == 1u && q.nt[0].vel == 120u;
            slot_set(f, KIND_FX, 6, 100); q.n = 0; fx_note(&c, f, 0, &q); n = q.n;
            c.pass = 1; c.pos = c.st = 12; q.n = 0; fx_note(&c, f, 0, &q); n += q.n;
            CHECK(a == 2u && b == 3u && k && !n, "FILL SPEED 32NDS: two a step, TRIPLETS three (%u %u); LANDING: the step after; SKIP 100: none", a, b);
            slot_type(LN(1), KIND_FX, 0, F_ORNAMENT); f = slot_of(LN(1), KIND_FX, 0);
            slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 3, 100); c.pass = 0; c.pos = c.st = 0;
            memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1;
            fx_note(&c, f, 0, &q); a = q.nt[0].vel; b = q.nt[1].at;
            slot_set(f, KIND_FX, 4, 50); slot_set(f, KIND_FX, 5, 2);
            memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1;
            fx_note(&c, f, 0, &q);
            CHECK(a == 36u && b == 3u && q.nt[0].vel == 18u && q.nt[1].at == 5u, "ORNAMENT FLAM QUIETER 50: the grace half as loud (%u); WIDE 2: twice as far (%u)",
                  q.nt[0].vel, q.nt[1].at);
            {                                           /* lot 13: PREY, FLOCK, TERRITORY against lane 1's hits; RECALL */
                uint32_t z, ln;
                uint8_t n5 = lanes[1].note[5];
                CHECK(slot_type(LN(1), KIND_FX, 0, F_PREY) >= 0, "PREY on lane 2"); f = slot_of(LN(1), KIND_FX, 0);
                for (ln = 0; ln < NLANE; ln++) for (z = 0; z < 16u; z++) disp[LN(ln)][z].kind = K_NONE;   /* (after: a new module redraws them) */
                disp[LN(0)][3].kind = K_WRITTEN;
                slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 2, 100); c.pass = 0;
                c.pos = c.st = 4; q.n = 0; fx_note(&c, f, 0, &q); a = q.n && q.nt[0].vel == 90u;
                slot_set(f, KIND_FX, 3, 50); q.n = 0; fx_note(&c, f, 0, &q); b = q.n && q.nt[0].vel == 45u; slot_set(f, KIND_FX, 3, 0);
                c.pos = c.st = 2; q.n = 0; fx_note(&c, f, 0, &q); k = q.n;
                slot_set(f, KIND_FX, 5, 1); q.n = 0; fx_note(&c, f, 0, &q); n = q.n; slot_set(f, KIND_FX, 5, 0);
                CHECK(a && b && !k && n, "PREY a step after lane 1, 90; SOFTER 50: 45; AHEAD: a step before it (%u %u %u %u)", a, b, k, n);
                slot_set(f, KIND_FX, 4, 100); c.pos = c.st = 3;
                for (z = 0, a = 0; z < 20u; z++) { memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1; fx_note(&c, f, 0, &q); a += q.n; }
                CHECK(a == 20u, "BOLD 100: never out of its way (%u of 20)", a);

                CHECK(slot_type(LN(1), KIND_FX, 0, F_FLOCK) >= 0, "FLOCK on lane 2"); f = slot_of(LN(1), KIND_FX, 0);
                for (ln = 0; ln < NLANE; ln++) for (z = 0; z < 16u; z++) disp[LN(ln)][z].kind = K_NONE;
                slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 100); slot_set(f, KIND_FX, 3, 1); f->notes[0] = 0;
                disp[LN(0)][3].kind = K_NONE; disp[LN(0)][4].kind = K_WRITTEN; lanes[1].note[5] = 48u;
                c.pos = c.st = 4; q.n = 0; fx_note(&c, f, 0, &q); a = q.n;
                c.pos = c.st = 5; memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1; fx_note(&c, f, 0, &q); b = q.n;
                slot_set(f, KIND_FX, 3, 0); slot_set(f, KIND_FX, 4, 100); f->notes[0] = 0; c.pos = c.st = 4; q.n = 0; fx_note(&c, f, 0, &q); k = q.n;
                CHECK(a == 1u && !b && k == 1u, "FLOCK WAY EARLIER: its next lone hit a step early, with lane 1 (%u %u); JOIN 100: with them", a, b);
                slot_set(f, KIND_FX, 4, 0); slot_set(f, KIND_FX, 0, 16); slot_set(f, KIND_FX, 2, 100);
                disp[LN(0)][6].kind = disp[LN(2)][6].kind = disp[LN(3)][6].kind = K_WRITTEN; c.pos = c.st = 6;
                memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1; fx_note(&c, f, 0, &q); a = q.n;
                slot_set(f, KIND_FX, 5, 4);
                memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1; fx_note(&c, f, 0, &q); b = q.n;
                CHECK(!a && b == 1u, "SPACE 100: out of a crowd of 3; CROWD 4: 3 are not one (%u %u)", a, b);
                lanes[1].note[5] = n5;

                CHECK(slot_type(LN(1), KIND_FX, 0, F_TERRITORY) >= 0, "TERRITORY on lane 2"); f = slot_of(LN(1), KIND_FX, 0);
                for (ln = 0; ln < NLANE; ln++) for (z = 0; z < 16u; z++) disp[LN(ln)][z].kind = K_NONE;
                slot_set(f, KIND_FX, 0, 0); slot_set(f, KIND_FX, 1, 100); slot_set(f, KIND_FX, 2, 100); slot_set(f, KIND_FX, 3, 1);
                c.pos = c.st = 5; q.n = 0; fx_note(&c, f, 0, &q); a = q.n;
                c.pos = c.st = 8; q.n = 0; fx_note(&c, f, 0, &q); b = q.n && q.nt[0].vel == 80u;
                slot_set(f, KIND_FX, 4, 50); q.n = 0; fx_note(&c, f, 0, &q); k = q.n && q.nt[0].vel == 40u; slot_set(f, KIND_FX, 4, 0);
                disp[LN(0)][3].kind = K_WRITTEN; c.pos = c.st = 4;
                memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1; fx_note(&c, f, 0, &q); n = q.n;
                slot_set(f, KIND_FX, 5, 1);
                memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1; fx_note(&c, f, 0, &q);
                CHECK(!a && b && k && n == 1u && !q.n, "TERRITORY WHERE ON THE BEAT: claims there alone; SOFTER 50; BORDER: out of the step beside theirs");

                CHECK(slot_type(LN(1), KIND_FX, 0, F_RECALL) >= 0, "RECALL on lane 2"); f = slot_of(LN(1), KIND_FX, 0);
                for (z = 0; z < 64u; z++) f->notes[z] = 0;
                f->notes[57] = 2; f->notes[56] = 2; f->notes[0] = 1;   /* (two passes back: step 1 alone) */
                slot_set(f, KIND_FX, 3, 50); c.pos = c.st = 0; q.n = 0; fx_note(&c, f, 0, &q); a = q.n && q.nt[0].vel == 50u;
                c.pos = c.st = 1; memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1; fx_note(&c, f, 0, &q); b = q.n;
                slot_set(f, KIND_FX, 5, 1);
                memset(&q, 0, sizeof q); q.nt[0].pitch = 48; q.nt[0].vel = 100; q.nt[0].gate = 4; q.n = 1; fx_note(&c, f, 0, &q); k = q.n;
                slot_set(f, KIND_FX, 0, 100); slot_set(f, KIND_FX, 4, 1); f->notes[57] = 0; f->notes[58] = 0; f->notes[59] = 5;
                c.pass = 1; rcs_pass(&c, KIND_FX, f); a = a && f->notes[57] == 4u;
                slot_set(f, KIND_FX, 4, 2); f->notes[57] = 0; f->notes[58] = 0; c.pass = 2; rcs_pass(&c, KIND_FX, f); c.pass = 0;
                CHECK(a && !b && k == 1u && f->notes[57] == 2u, "RECALL SOFTER 50: what comes back half as loud; BOTH: its own too; WHICH THE OLDEST, BEFORE LAST");
            }
        }
        slot_type(LN(1), KIND_FX, 0, 0);
        /* TERRITORY on the hats' lane, keeping out of the kick's steps: none there; PREY after the kick */
        for (s = 0; s < 16u; s++) lanes[4].note[s] = 48u;
        slot_add(LN(4), KIND_FX); slot_type(LN(4), KIND_FX, 0, F_TERRITORY);
        slot_set(slot_of(LN(4), KIND_FX, 0), KIND_FX, 0, 0); slot_set(slot_of(LN(4), KIND_FX, 0), KIND_FX, 1, 100); slot_set(slot_of(LN(4), KIND_FX, 0), KIND_FX, 2, 0);
        seq_preview();
        h0 = heard_n; ends = 0;
        btn(HB_BTN_PLAY); run_ms(2 * 2000.0 + 50.0); btn(HB_BTN_PLAY);
        for (i = h0; i < heard_n; i++) { const heard_t *g = &heard_log[i % NHEARD_LOG]; if (g->t == LN(4) && g->st % 4u == 0u && g->at > 44100u / 4u) ends++; }
        CHECK(ends == 0u, "TERRITORY: the hats keep out of the kick's steps (%u)", ends);
        slot_type(LN(4), KIND_FX, 0, 0);
    }

    /* 20. GENERATE: each style's habits */
    btn(HB_BTN_HOME); while (ui_where() != 5u) btn(HB_BTN_HOME);
    M.draw(1); shot("generate");
    enc(HB_ENC_KNOB3, -100);                            /* (WILD 0: the habits only) */
    btn(HB_BTN_SEL);
    CHECK(lanes[0].note[0] <= 127u && lanes[0].note[4] <= 127u && lanes[0].note[8] <= 127u && lanes[0].note[12] <= 127u
          && lanes[2].note[4] <= 127u && lanes[2].note[12] <= 127u, "HOUSE / TECHNO: four on the floor, claps on 2 and 4");
    enc(HB_ENC_KNOB1, 1); btn(HB_BTN_SEL);
    CHECK(lanes[0].note[0] <= 127u && lanes[0].note[10] <= 127u && lanes[1].note[4] <= 127u && lanes[1].note[12] <= 127u && lanes[0].note[4] > 127u,
          "BREAKS: the kick on 1 and the and of 3, the snare on 2 and 4");
    enc(HB_ENC_KNOB1, 2); enc(HB_ENC_KNOB3, 80); btn(HB_BTN_SEL);
    {
        uint32_t rt = 0;
        for (l = 0; l < NLANE; l++) for (s = 0; s < 16u; s++) rt += lanes[l].note[s] <= 127u && (lanes[l].rtrig[s] || lanes[l].cond[s]);
        CHECK(rt > 0u && GEN_ST == 3u, "IDM, WILD 80: retrigs and conditions in it (%u)", rt);
    }
    M.draw(1); shot("generated");
    {                                                   /* SOUNDS (knob 4): KEEP leaves them; STYLE, each lane the style's for its
                                                         * role (every name in the lists a sound); ANY, one of its drum's */
        uint8_t was[NLANE][NS];
        uint32_t st, r, bad = 0, ok = 1, d0 = lanes[0].snd[D_DRUM], ch = 0;
        for (st = 0; st < 5u; st++) for (l = 0; l < NLANE; l++) for (r = 0; r < mach_pick_n(st, l); r++) bad += mach_pick(st, l, r) >= mach_npresets();
        CHECK(!bad, "GENERATE's SOUNDS: every name in the styles' lists is a sound (%u not)", bad);
        CHECK(GEN_SND == 0u, "SOUNDS: KEEP at first (as before)");
        for (l = 0; l < NLANE; l++) memcpy(was[l], lanes[l].snd, NS);
        btn(HB_BTN_SEL);
        for (l = 0; l < NLANE; l++) ok &= !memcmp(was[l], lanes[l].snd, NS);
        CHECK(ok, "KEEP: SEL again, the sounds as they were");
        enc(HB_ENC_KNOB4, 1); enc(HB_ENC_KNOB1, -9);
        M.draw(1); shot("generate-sounds");
        btn(HB_BTN_SEL);
        for (l = 0, ok = 1; l < NLANE; l++) {
            uint32_t hit = 0;
            if (IS_NOTES(was[l][D_DRUM])) { ok &= !memcmp(was[l], lanes[l].snd, NS); continue; }
            for (r = 0; r < mach_pick_n(0, l); r++) hit |= mach_preset_of(lanes[l].snd[S_PRESET]) == mach_pick(0, l, r);
            ok &= hit && lanes[l].snd[S_REVERB] == was[l][S_REVERB];
            ch += memcmp(was[l], lanes[l].snd, NS) != 0;
        }
        CHECK(GEN_SND == 1u && ok && ch >= 8u, "STYLE (HOUSE / TECHNO): each lane one of its role's, its reverb kept (%u changed)", ch);
        enc(HB_ENC_KNOB4, 1);
        for (r = 0, ok = 1; r < 6u; r++) { btn(HB_BTN_SEL); ok &= lanes[0].snd[D_DRUM] == d0 || IS_NOTES(d0); }
        CHECK(GEN_SND == 2u && ok, "ANY: the kick lane stays a kick (its drum), another of its sounds");
        enc(HB_ENC_KNOB4, -2);
        enc(HB_ENC_KNOB1, 3);
    }

    /* 21. MACROS: every lane (MACROS on) at once; REC writes them; a lane with MACROS off untouched */
    while (ui_where() != 7u) btn(HB_BTN_HOME);
    CHECK(ui_where() == 7u, "HOME > MACROS (%x)", ui_where());
    for (l = 0; l < NLANE; l++) { lanes[l].len = 16u; for (s = 0; s < MAXSTEP; s++) { lanes[l].note[s] = REST; lanes[l].cond[s] = lanes[l].rtrig[s] = 0; } lock_drop_lane(l); }
    for (l = 0; l < NLANE; l++) while (stack_used(LN(l), KIND_FX)) slot_type(LN(l), KIND_FX, 0, 0);
    seq_preview();
    {
        double e0, e1, e2;
        run_ms(2000.0);
        esum = 0.0; voice_lane_hit(5, 48, 110); run_ms(600.0); e0 = esum;   /* the open hat, as set */
        run_ms(2000.0);
        enc(HB_ENC_KNOB1, 100);
        esum = 0.0; voice_lane_hit(5, 48, 110); run_ms(600.0); e1 = esum;
        run_ms(3000.0);
        lanes[5].snd[D_MACRO] = 0;
        esum = 0.0; voice_lane_hit(5, 48, 110); run_ms(600.0); e2 = esum;
        CHECK(rcs.mdecay == 100 && e1 > e0 * 1.5 && e2 < e1 * 0.8, "DECAY +100: the open hat rings longer (%.2f x); MACROS off: as set (%.2f x)", e1 / e0, e2 / e0);
        lanes[5].snd[D_MACRO] = 1u;
        enc(HB_ENC_KNOB1, -100);
        M.draw(1); shot("macros");
    }
    lanes[0].note[0] = lanes[0].note[8] = 48u; seq_preview();
    btn(HB_BTN_REC); btn(HB_BTN_PLAY);
    until_step(LN(0), 0); run_ms(5.0);
    enc(HB_ENC_KNOB4, 60);
    btn(HB_BTN_PLAY); btn(HB_BTN_REC);
    CHECK(lock_val(0, 0, S_CRUSH) == (int32_t)(lanes[0].snd[S_CRUSH] + 60u) && lock_val(0, 8, S_CRUSH) < 0, "REC, playing: CRUSH +60 locked on the kick's step 1 (only)");
    enc(HB_ENC_KNOB4, -100);
    {                                                   /* CRUSH: every lane not a sum, still heard (each core mixes its own) */
        double e0, e1;
        uint32_t keep[NLANE];
        for (l = 0; l < NLANE; l++) { keep[l] = lanes[l].len; lanes[l].note[0] = lanes[l].note[8] = REST; }
        seq_preview(); run_ms(2000.0);
        esum = 0.0; for (l = 0; l < 8u; l++) voice_lane_hit(l, 48, 110); run_ms(400.0); e0 = esum;
        run_ms(2000.0);
        rcs.mcrush = 80;
        esum = 0.0; for (l = 0; l < 8u; l++) voice_lane_hit(l, 48, 110); run_ms(400.0); e1 = esum;
        rcs.mcrush = 0;
        CHECK(e1 > e0 * 0.6 && e1 < e0 * 1.6, "CRUSH 80 %% on 8 lanes at once: as loud, near enough (%.2f x)", e1 / e0);
        (void)keep;
    }

    /* 22. throws: FX + a white key, held: the lane to the delay; GLO > THROWS: where to */
    bdown(HB_BTN_FX); kdown(WK[0], 100); run_ms(10.0);
    CHECK(throw_mask == 1u, "FX + white key 1 held: lane 1 thrown");
    {
        double dry, thrown;
        run_ms(3000.0); kup(WK[0]); bup(HB_BTN_FX); run_ms(3000.0);
        CHECK(!throw_mask && ui_where() >> 8 == 0u, "let go: none; FX not opened");
        esum = 0.0; voice_lane_hit(1, 48, 120); run_ms(150.0); esum = 0.0; run_ms(900.0); dry = esum;
        run_ms(4000.0);
        bdown(HB_BTN_FX); kdown(WK[1], 100); run_ms(5.0);
        esum = 0.0; voice_lane_hit(1, 48, 120); run_ms(150.0); kup(WK[1]); bup(HB_BTN_FX); esum = 0.0; run_ms(900.0); thrown = esum;
        CHECK(thrown > dry * 2.0, "a snare thrown: its echoes ring on (%.1f x)", thrown / (dry + 1.0));
    }
    bdown(HB_BTN_GLO); run_ms(500.0);                  /* GLO held: its fifteen pages; white key 11: THROWS */
    M.draw(1); shot("glo-held");
    kdown(WK[10], 100); run_ms(10.0); kup(WK[10]); bup(HB_BTN_GLO);
    CHECK(ui_where() == (6u << 8 | 10u), "GLO held, white key 11: THROWS (%x)", ui_where());
    enc(HB_ENC_KNOB1, 2);
    CHECK(rcs.throw_to == 2u, "GLO > THROWS: BOTH");
    M.draw(1); shot("throws");
    {
        uint8_t fx0[X_N];
        memcpy(fx0, fxs, sizeof fx0);
        enc(HB_ENC_KNOB2, 3); enc(HB_ENC_KNOB3, 3); enc(HB_ENC_KNOB4, 3);
        CHECK(ui_where() == (6u << 8 | 10u) && !memcmp(fx0, fxs, sizeof fx0) && rcs.throw_to == 2u,
              "GLO > THROWS: its other knobs move nothing (RESLICE's ORDER gone)");
    }
    btn(HB_BTN_GLO);
    CHECK(ui_where() == (6u << 8 | 11u), "then GLO > KEY");
    M.draw(1); shot("key");

    {                                                   /* GLO > MIXER: 16 strips, a lane each; a white key mutes its lane at once */
        uint32_t lv = lanes[0].snd[S_LEVEL], m3 = lanes[2].mute;
        btn(HB_BTN_GLO); while (ui_where() != (6u << 8 | 4u)) btn(HB_BTN_GLO);
        M.draw(1); shot("glo-mixer");
        enc(HB_ENC_KNOB1, -8);
        CHECK(lanes[0].snd[S_LEVEL] == lv - 8u, "MIXER: KNOB 1, lane 1's LEVEL (%u)", lanes[0].snd[S_LEVEL]);
        kdown(WK[2], 100); run_ms(10.0); kup(WK[2]);
        CHECK(lanes[2].mute == !m3, "white key 3: lane 3 muted at once, not at the bar");
        kdown(WK[2], 100); run_ms(10.0); kup(WK[2]);
        CHECK(lanes[2].mute == m3, "again: back");
        lanes[0].snd[S_LEVEL] = (uint8_t)lv;
    }
    /* 23. PERFORM: nine held keys (RESLICE, the tenth, gone): white key 10 holds nothing */
    while (ui_where() != 1u) btn(HB_BTN_HOME);
    kdown(WK[9], 100); run_ms(30.0);
    CHECK(PF_N == 9u && !perf, "white key 10 on PERFORM: nothing held (%08X)", (unsigned)perf);
    kup(WK[9]); run_ms(30.0);
    M.draw(1); shot("perform");

    /* 24. SCENES: kept with a lane's level, faded between */
    while (ui_where() != 3u) btn(HB_BTN_HOME);
    lanes[0].snd[S_LEVEL] = 20u;
    bdown(HB_BTN_SEL); tap(BK[0]); bup(HB_BTN_SEL);
    lanes[0].snd[S_LEVEL] = 120u;
    bdown(HB_BTN_SEL); tap(BK[1]); bup(HB_BTN_SEL);
    enc(HB_ENC_KNOB1, -4); enc(HB_ENC_KNOB2, -4); enc(HB_ENC_KNOB2, 1);
    enc(HB_ENC_KNOB3, -100); run_ms(50.0);
    s = lanes[0].snd[S_LEVEL];
    enc(HB_ENC_KNOB3, 50); run_ms(50.0);
    CHECK(s == 20u && lanes[0].snd[S_LEVEL] > 60u && lanes[0].snd[S_LEVEL] < 80u, "SCENES: FADE from A (level %u) halfway to B: %u", s, lanes[0].snd[S_LEVEL]);
    M.draw(1); shot("scenes");

    /* 25. the drum machines: every sound of theirs, soft and hard, sounds, stays clear of clipping and stops */
    {
        uint32_t i, loud = 0, quiet = 0, on = 0, bright = 0;
        char path[512], nm[24];
        FILE *f;
        btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
        for (l = 0; l < NLANE; l++) lock_drop_lane(l);
        cap_max = 44100u * 2u * 120u; cap = malloc(cap_max * sizeof *cap); cap_n = 0;
        for (i = 0; i < mach_npresets(); i++) {
            double ehard, esoft, bh, bs;
            int32_t ph, ps;
            uint32_t k;
            lanes[15].snd[S_LEVEL] = 100u; lanes[15].snd[S_PAN] = 64u; lanes[15].snd[S_VELO] = 80u;
            lanes[15].snd[S_DELAY] = lanes[15].snd[S_REVERB] = lanes[15].snd[S_CHORUS] = 0;
            lanes[15].snd[S_DRIVE] = lanes[15].snd[S_CRUSH] = lanes[15].snd[S_LOFI] = 0;
            lanes[15].snd[D_FTYPE] = 0; lanes[15].snd[D_CUTOFF] = 127u; lanes[15].snd[D_CHOKE] = 0; lanes[15].mute = 0;
            mach_preset(lanes[15].snd, i);
            if (IS_MUTANT(lanes[15].snd[D_DRUM])) { lanes[15].snd[D_LOCK] = 127u; lanes[15].snd[D_KEEP] = KEEP_ONE; }   /* (soft and
                                                         *  hard: the same sound) */
            run_ms(50.0);
            esum = dsum = 0.0; peak = 0; hit_for(15, 64, 600.0); esoft = esum; bs = dsum; ps = peak;
            esum = dsum = 0.0; peak = 0; hit_for(15, 127, 900.0); ehard = esum; bh = dsum; ph = peak;
            for (k = 0; k < 2000u && voice_lane_on(15); k++) { uint32_t was = cap_n; run_ms(5.0); if (cap_n > was) cap_n = was; }
            printf("  %-12s %-8s peak %5d / %5d, about %5.0f Hz soft, %5.0f hard%s\n", mach_preset_name(i),
                   sound_value(E_DRUMS, D_DRUM, mach_preset_drum(i), nm), ps, ph,
                   sqrt(bs / (esoft * 0.5 + 1.0)) * 44100.0 / 6.2832, sqrt(bh / (ehard * 0.5 + 1.0)) * 44100.0 / 6.2832,
                   voice_lane_on(15) ? " STILL ON" : "");
            if (ph > 32000) loud++;
            if (ph < 1500 || esoft < 1e7) quiet++;
            if (voice_lane_on(15)) on++;
            if (!(ehard > esoft * 1.3 && bh / (ehard + 1.0) >= bs / (esoft + 1.0) * 0.75)) { bright++; printf("  (%s: energy x%.2f, brightness x%.2f)\n", mach_preset_name(i), ehard / (esoft + 1.0), (bh / (ehard + 1.0)) / (bs / (esoft + 1.0) + 1e-12)); }
        }
        snprintf(path, sizeof path, "%s/recess-machines.wav", outdir);
        if ((f = fopen(path, "wb"))) {
            uint32_t bytes = cap_n * 2u, v;
            fwrite("RIFF", 1, 4, f); v = 36u + bytes; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
            v = 16u; fwrite(&v, 4, 1, f); v = 1u | 2u << 16; fwrite(&v, 4, 1, f); v = 44100u; fwrite(&v, 4, 1, f);
            v = 44100u * 4u; fwrite(&v, 4, 1, f); v = 4u | 16u << 16; fwrite(&v, 4, 1, f); fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
            fwrite(cap, 2, cap_n, f); fclose(f);
        }
        free(cap); cap = 0;
        CHECK(!loud && !quiet && !on, "every drum machine sound: heard, clear of clipping, and over (%u loud, %u quiet, %u on)", loud, quiet, on);
        CHECK(!bright, "harder hits louder and no duller (%u not)", bright);
    }

    /* 26. the voices run 64 samples at a time, each note from its own sample in them: a RIM on every 16th at 123 BPM
     *     (5378.05 samples a step), its onsets a step apart to the sample (they were on a 16-sample grid) */
    {
        uint32_t st, k, n = 0, quiet_for = 0, ons[80];
        int32_t worst = 0;
        double step = 2646000.0 / 123.0 / 4.0;
        btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
        seq_fresh(0);
        set.tempo = 123u; set.swing = 0; set.heartbeat = 0;
        for (l = 0; l < NLANE; l++) lanes[l].mute = l != 0u;
        for (k = 0; k < mach_npresets() && strcmp(mach_preset_name(k), "RIM"); k++) {}
        mach_preset(lanes[0].snd, k);
        lanes[0].snd[S_DELAY] = lanes[0].snd[S_REVERB] = lanes[0].snd[S_CRUSH] = lanes[0].snd[S_LOFI] = 0;
        lanes[0].snd[S_VELO] = 0; lanes[0].snd[D_M4] = 0;   /* (no noise in it: each hit the same wave) */
        for (st = 0; st < 16u; st++) { lanes[0].note[st] = 48u; lanes[0].vel[st] = 100u; lanes[0].gate[st] = 4u; }
        seq_preview();
        run_ms(500.0);
        cap_max = 44100u * 2u * 4u; cap = malloc(cap_max * sizeof *cap); cap_n = 0;
        btn(HB_BTN_PLAY); run_ms(3500.0); btn(HB_BTN_PLAY);
        for (k = 0; 2u * k + 1u < cap_n && n < 80u; k++) {   /* (the left channel: where each hit first rises past 4000, */
            int32_t x = cap[2u * k] < 0 ? -cap[2u * k] : cap[2u * k];   /*  half a step after the last) */
            if (x > 4000 && (!n || (double)k > (double)ons[n - 1u] + step * 0.5)) ons[n++] = k;
        }
        (void)quiet_for;
        free(cap); cap = 0;
        for (k = 1; k < n; k++) {
            double want = (double)ons[0] + step * (double)k;
            int32_t off = (int32_t)((double)ons[k] - want + (want < 0 ? -0.5 : 0.5));
            if (off < 0) off = -off;
            if (off > worst) worst = off;
        }
        CHECK(n >= 20u && worst <= 2, "16ths at 123 BPM: %u hits, each on its own sample (at most %d off; a 16-sample grid: up to 16)", n, worst);
    }

    /* 27. on a MIDI clock at 123 BPM, each pulse stamped as it came in (up to 0.5 ms late, as fm1-dock's midi_rt_when):
     *     a RIM on every 16th, the steps on the pulses' 16ths, each on its own sample in the voices' 64 */
    {
        const double P = 24000000.0 * 60.0 / 123.0 / 24.0, step = 2646000.0 / 123.0 / 4.0;
        uint32_t st, k, n = 0, ons[80], rnd = 0x2468ACEu;
        double t0, cap0, sx = 0, sy = 0, sxy = 0, sxx = 0, b, a, worst = 0, lag;
        btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
        seq_fresh(0);
        set.swing = 0; set.heartbeat = 0;
        for (l = 0; l < NLANE; l++) lanes[l].mute = l != 0u;
        for (k = 0; k < mach_npresets() && strcmp(mach_preset_name(k), "RIM"); k++) {}
        mach_preset(lanes[0].snd, k);
        lanes[0].snd[S_DELAY] = lanes[0].snd[S_REVERB] = lanes[0].snd[S_CRUSH] = lanes[0].snd[S_LOFI] = 0;
        lanes[0].snd[S_VELO] = 0; lanes[0].snd[D_M4] = 0;
        for (st = 0; st < 16u; st++) { lanes[0].note[st] = 48u; lanes[0].vel[st] = 100u; lanes[0].gate[st] = 4u; }
        seq_preview();
        set.clock = 1; midi_cfg.nudge = 0; host.midi_rt_when = h_midi_rt_when;
        run_ms(300.0);
        cap_max = 44100u * 2u * 5u; cap = malloc(cap_max * sizeof *cap); cap_n = 0; cap0 = sim_ms;
        t0 = sim_ms * 24000.0 + 480000.0;               /* (the first pulse 20 ms on, START a third of a pulse before) */
        for (k = 0; k < 24u * 8u; k++) {
            double at;
            rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5;
            at = t0 + (double)k * P + (double)(rnd >> 8) / 16777216.0 * 12000.0;
            if (!k) { while (sim_ms * 24000.0 < t0 - P / 3.0) run_ms(1.0); rt_when_v = (uint32_t)(uint64_t)(t0 - P / 3.0); M.midi(0xFA, 0, 0); }
            while (sim_ms * 24000.0 < at) run_ms(1.0);
            rt_when_v = (uint32_t)(uint64_t)at; M.midi(0xF8, 0, 0);
        }
        run_ms(20.0);
        M.midi(0xFC, 0, 0); run_ms(20.0);
        for (k = 0; 2u * k + 1u < cap_n && n < 80u; k++) {   /* (the onsets, as in 26) */
            int32_t x = cap[2u * k] < 0 ? -cap[2u * k] : cap[2u * k];
            if (x > 4000 && (!n || (double)k > (double)ons[n - 1u] + step * 0.5)) ons[n++] = k;
        }
        free(cap); cap = 0;
        for (k = 0; k < n; k++) { sx += k; sy += ons[k]; }   /* a grid through them: its step, and each one off it */
        if (n) { sx /= n; sy /= n; }
        for (k = 0; k < n; k++) { sxy += ((double)k - sx) * ((double)ons[k] - sy); sxx += ((double)k - sx) * ((double)k - sx); }
        b = sxx > 0 ? sxy / sxx : 0; a = sy - b * sx;
        for (k = 0; k < n; k++) { double d = (double)ons[k] - (a + b * (double)k); if (d < 0) d = -d; if (d > worst) worst = d; }
        lag = cap0 + a * 1000.0 / 44100.0 - t0 / 24000.0;   /* (the grid's first step after the first pulse, ms) */
        printf("clock: %u hits, a step %.2f samples (%.2f), at most %.1f off, %.2f ms behind the pulses\n", n, b, step, worst, lag);
        CHECK(n >= 28u && b > step - 0.5 && b < step + 0.5 && worst <= 22.0,
              "RIMs on a stamped clock: %u hits, a step %.2f samples (%.2f), each within 0.5 ms of its grid (%.1f samples)", n, b, step, worst);
        CHECK(lag > 11.5 && lag < 13.5, "and 12 ms behind its pulses (%.2f)", lag);
        set.clock = 0; host.midi_rt_when = 0;
    }

    /* 28. the drum machines' pages: one sound of each on lane 1's ENV (its picture and first knobs) and its page 4 (its
     *     MODEL), and HATS' pages 2 to 4, as screen-recess-machine-*.png */
    {
        static const char *const pick[NMACH][2] = {{"OPEN HAT", "hats"}, {"MARACA", "shaker"}, {"CHINA", "cymbals"},
            {"SNAPPY", "snare"}, {"PUNCH KICK", "kick"}, {"BIG CLAP", "clap"}, {"LOW TOM", "tom"}, {"COWBELL", "perc"},
            {"MUTANT HAT", "mutant-hats"}, {"MUTANT PERC", "mutant-perc"}, {"ACID LINE", "bass"}, {"BOOM", "noise"},
            {"OOH PAD", "vox"}, {"GLITCH", "glitch"}};
        uint32_t i, k, pg;
        char nm[40];
        btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
        while (ui_where() != 0u) btn(HB_BTN_HOME);
        enc(HB_ENC_ALGORITHM, -20);
        for (i = 0; i < NMACH; i++) {
            for (k = 0; k < mach_npresets() && strcmp(mach_preset_name(k), pick[i][0]); k++) {}
            mach_preset(lanes[0].snd, k);
            seq_preview();
            while (ui_where() != 0u) btn(HB_BTN_HOME);
            btn(HB_BTN_ENV);
            voice_lane_hit(0, 48, 110); run_ms(60.0);
            snprintf(nm, sizeof nm, "machine-%s", pick[i][1]); shot(nm);
            for (pg = 2; pg <= 4u; pg++) {              /* (HATS: pages 2 to 4; the rest: page 4, its MODEL) */
                btn(HB_BTN_ENV); run_ms(20.0);
                snprintf(nm, sizeof nm, "machine-%s-%u", pick[i][1], pg);
                if (i == 0u || pg == 4u) shot(nm);
            }
        }
        while (ui_where() != 0u) btn(HB_BTN_HOME);
    }

    /* 29. the machines' MODELs (HATS' and CYMBALS' 8 TYPEs) and their pages 3 and 4: each, from its machine's first
     *     sound, with those knobs at 0, at 127 and between, soft and hard: heard, clear of clipping, and over */
    {
        static const uint8_t NMDL[NMACH] = {8, 3, 8, 8, 8, 3, 3, 3, 9, 4, BM_N, NM_N, VW_N, GM_N};   /* HATS SHAKER CYMBALS SNARE KICK */
        static const uint8_t MSLOT[NMACH] = {D_M0, D_M6, D_M0, D_M6, D_M6, D_M6, D_M6, D_M6, D_M0, D_M6, D_M0, D_M0, D_M0, D_M0};   /* CLAP
                                                         * TOM PERC, the mutants, BASS, NOISE FX, VOX (its VOWEL), GLITCH */
        uint32_t m, md, set, i, k, loud = 0, quiet = 0, on = 0;
        char path[512], nm[24];
        FILE *f;
        btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
        for (l = 0; l < NLANE; l++) lock_drop_lane(l);
        cap_max = 44100u * 2u * 200u; cap = malloc(cap_max * sizeof *cap); cap_n = 0;
        for (m = 0; m < NMACH; m++) for (md = 0; md < NMDL[m]; md++) for (set = 0; set < 3u; set++) {
            double ehard, esoft, bh, bs;
            int32_t ph, ps;
            for (i = 0; i < mach_npresets() && mach_preset_drum(i) != DR_MHATS + m; i++) {}
            lanes[15].snd[S_LEVEL] = 100u; lanes[15].snd[S_PAN] = 64u; lanes[15].snd[S_VELO] = 80u;
            lanes[15].snd[S_DELAY] = lanes[15].snd[S_REVERB] = lanes[15].snd[S_CHORUS] = 0;
            lanes[15].snd[S_DRIVE] = lanes[15].snd[S_CRUSH] = lanes[15].snd[S_LOFI] = 0;
            lanes[15].snd[D_FTYPE] = 0; lanes[15].snd[D_CUTOFF] = 127u; lanes[15].snd[D_CHOKE] = 0; lanes[15].mute = 0;
            mach_preset(lanes[15].snd, i);
            lanes[15].snd[MSLOT[m]] = (uint8_t)md;
            for (k = D_M6; k <= D_M10; k++) if (k != MSLOT[m])
                lanes[15].snd[k] = (uint8_t)(set == 0u ? 0u : set == 1u ? 127u : (k * 37u + md * 19u) % 128u);
            if (m == 7u) lanes[15].snd[D_M10] = (uint8_t)(lanes[15].snd[D_M10] % 12u);   /* (PERC's RATIO 2: a list) */
            if (m == 3u || m == 4u) lanes[15].snd[D_M5] = (uint8_t)(set == 0u ? 0u : set == 1u ? 127u : (md * 41u + 23u) % 128u);   /*
                                                         * (SNARE's and KICK's CHARACTER) */
            run_ms(50.0);
            esum = dsum = 0.0; peak = 0; hit_for(15, 64, 600.0); esoft = esum; bs = dsum; ps = peak;
            esum = dsum = 0.0; peak = 0; hit_for(15, 127, 900.0); ehard = esum; bh = dsum; ph = peak;
            for (k = 0; k < 4000u && voice_lane_on(15); k++) { uint32_t was = cap_n; run_ms(5.0); if (cap_n > was) cap_n = was; }
            if (getenv("MODELS"))
                printf("  %-7s model %u knobs %s: peak %5d / %5d, about %5.0f Hz soft, %5.0f hard%s\n",
                       sound_value(E_DRUMS, D_DRUM, DR_MHATS + m, nm), md, set == 0u ? "0  " : set == 1u ? "127" : "mid", ps, ph,
                       sqrt(bs / (esoft * 0.5 + 1.0)) * 44100.0 / 6.2832, sqrt(bh / (ehard * 0.5 + 1.0)) * 44100.0 / 6.2832,
                       voice_lane_on(15) ? " STILL ON" : "");
            if (ph > 32600) { loud++; printf("  LOUD: machine %u model %u knobs %u: %d\n", m, md, set, ph); }   /* (the corners: up
                                                         * to the edge, not over) */
            if (ph < 1200 || esoft < 1e6) { quiet++; printf("  QUIET: machine %u model %u knobs %u: %d %.0f\n", m, md, set, ph, esoft); }
            if (voice_lane_on(15)) { on++; printf("  STILL ON: machine %u model %u knobs %u\n", m, md, set); }
        }
        snprintf(path, sizeof path, "%s/recess-models.wav", outdir);
        if (getenv("MODELS") && (f = fopen(path, "wb"))) {
            uint32_t bytes = cap_n * 2u, v;
            fwrite("RIFF", 1, 4, f); v = 36u + bytes; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
            v = 16u; fwrite(&v, 4, 1, f); v = 1u | 2u << 16; fwrite(&v, 4, 1, f); v = 44100u; fwrite(&v, 4, 1, f);
            v = 44100u * 4u; fwrite(&v, 4, 1, f); v = 4u | 16u << 16; fwrite(&v, 4, 1, f); fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
            fwrite(cap, 2, cap_n, f); fclose(f);
        }
        free(cap); cap = 0;
        CHECK(!loud && !quiet && !on, "every MODEL and TYPE, pages 3 and 4 at 0, 127 and between: heard, clear of clipping, and over (%u loud, %u quiet, %u on)", loud, quiet, on);
    }
    /* 29b. KICK's and SNARE's CHARACTER: a sound leaves none behind; a set keeps it; a set from before it (its head's
     *      sixth byte 0) has a kick's or snare's back to 0 (left over from another drum there: the sound as it was) */
    {
        uint32_t i, k, kick = 0, perc = 0;
        for (i = 0; i < mach_npresets(); i++) { if (!kick && mach_preset_drum(i) == DR_MKICK) kick = i; if (!perc && mach_preset_drum(i) == DR_MPERC) perc = i; }
        mach_preset(lanes[0].snd, perc); lanes[0].snd[D_M5] = 99u;   /* (PERC's SHAPE) */
        mach_preset(lanes[0].snd, kick);
        CHECK(lanes[0].snd[D_DRUM] == DR_MKICK && lanes[0].snd[D_M5] == 0u, "a kick after a PERC: CHARACTER 0 (%u)", lanes[0].snd[D_M5]);
        lanes[0].snd[D_M5] = 77u;
        mach_preset(lanes[1].snd, perc); lanes[1].snd[D_M5] = 88u;
        CHECK(set_save(2) == 0 && banks[7][5] == 1u, "SAVE: the head says CHARACTER");
        lanes[0].snd[D_M5] = 0;
        CHECK(set_load(2) == 0 && lanes[0].snd[D_M5] == 77u && lanes[1].snd[D_M5] == 88u, "LOAD: CHARACTER kept (%u, PERC's %u)",
              lanes[0].snd[D_M5], lanes[1].snd[D_M5]);
        banks[7][5] = 0;
        CHECK(set_load(2) == 0 && lanes[0].snd[D_M5] == 0u && lanes[1].snd[D_M5] == 88u,
              "LOAD from before CHARACTER: the kick's 0, the PERC's kept (%u, %u)", lanes[0].snd[D_M5], lanes[1].snd[D_M5]);
        for (k = 0; k < 2u; k++) mach_defaults(lanes[k].snd, k ? DR_MSNARE : DR_MKICK);
    }
    {                                                   /* PRESETS: machine by machine, the new sounds with their own */
        uint32_t a, b, c, d;
        for (a = 0; a < mach_npresets() && strcmp(mach_preset_name(a), "CHIP HAT"); a++) {}
        for (c = 0; c < mach_npresets() && strcmp(mach_preset_name(c), "DIRTY HAT"); c++) {}
        b = mach_preset_step(a, 1); d = mach_preset_step(c, 1);
        CHECK(!strcmp(mach_preset_name(b), "BIT HAT") && !strcmp(mach_preset_name(d), "SHAKER") && mach_preset_step(d, -1) == c,
              "PRESETS: after CHIP HAT the new hats (%s), after the last of them the shakers (%s)", mach_preset_name(b), mach_preset_name(d));
    }

    /* 31. the mutants. WILD 127, LOCK 0: 150 hits of each, their knobs anywhere (new every 10): each heard, clear of
     *     clipping, over, and its own. LOCK 100%: KEEP STEPS each step's sound pass after pass, LOCK 0 new each pass; KEEP
     *     ONE the lane's alone; and the set keeps them */
    {
        static const uint8_t RK[13] = {D_TUNE, D_DECAY, D_TONE, D_M0, D_M1, D_M2, D_M3, D_M4, D_M6, D_M7, D_M8, D_M9, D_M10};
        uint32_t m, i, k, s, loud = 0, quiet = 0, on = 0, same = 0, rs = 12345u, low = 99999u, kept = 1, moved = 0, others = 0;
        uint8_t was[MAXSTEP + 1u];
        double cprev = 0.0;
        btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
        for (l = 0; l < NLANE; l++) lock_drop_lane(l);
        for (m = 0; m < 3u; m++) for (i = 0; i < 150u; i++) {   /* (MUTANT HATS, MUTANT PERC, GLITCH) */
            double c;
            if (i % 10u == 0u) {
                uint32_t dr = m < 2u ? DR_MXHATS + m : DR_MGLITCH;
                for (k = 0; k < mach_npresets() && mach_preset_drum(k) != dr; k++) {}
                lanes[15].snd[S_LEVEL] = 100u; lanes[15].snd[S_PAN] = 64u; lanes[15].snd[S_VELO] = 80u;
                lanes[15].snd[S_DELAY] = lanes[15].snd[S_REVERB] = lanes[15].snd[S_CHORUS] = 0;
                lanes[15].snd[S_DRIVE] = lanes[15].snd[S_CRUSH] = lanes[15].snd[S_LOFI] = 0;
                lanes[15].snd[D_FTYPE] = 0; lanes[15].snd[D_CUTOFF] = 127u; lanes[15].snd[D_CHOKE] = 0; lanes[15].mute = 0;
                mach_preset(lanes[15].snd, k);
                for (k = 0; k < 13u; k++) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; lanes[15].snd[RK[k]] = (uint8_t)(rs % 128u); }
                lanes[15].snd[D_DECAY] = (uint8_t)(lanes[15].snd[D_DECAY] * 60u / 127u);   /* (a long ring: the DECAY and TAIL */
                if (m == 0u) lanes[15].snd[D_M7] = (uint8_t)(lanes[15].snd[D_M7] * 70u / 127u);   /*  knobs', not the dice's) */
                if (m == 0u) lanes[15].snd[D_M0] %= 9u;
                else if (m == 1u) { lanes[15].snd[D_M6] %= 4u; lanes[15].snd[D_M0] %= 12u; }
                else lanes[15].snd[D_M0] %= GM_N;
                lanes[15].snd[D_WILD] = 127u; lanes[15].snd[D_LOCK] = 0; lanes[15].snd[D_KEEP] = KEEP_ONE;
            }
            esum = dsum = 0.0; peak = 0;
            rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5;
            voice_lane_hit(15, 48, 30u + rs % 98u); run_ms(400.0);
            for (k = 0; k < 2400u && voice_lane_on(15); k++) run_ms(5.0);
            c = sqrt(dsum / (esum * 0.5 + 1.0));
            if (peak > 32000) { loud++; printf("  LOUD: mutant %u hit %u: %d\n", m, i, peak); }
            if (peak < 300) { quiet++; printf("  QUIET: mutant %u hit %u: %d\n", m, i, peak); }
            if ((uint32_t)peak < low) low = (uint32_t)peak;
            if (voice_lane_on(15)) { on++; printf("  STILL ON: mutant %u hit %u (DECAY %u, TAIL %u, RESONANCE %u, TYPE %u)\n", m, i, lanes[15].snd[D_DECAY], lanes[15].snd[D_M7], lanes[15].snd[D_M3], lanes[15].snd[D_M0]); }
            if (c > cprev * 0.999 && c < cprev * 1.001) same++;
            cprev = c;
        }
        printf("  mutants: the quietest hit's peak %u\n", low);
        CHECK(!loud && !quiet && !on, "the mutants, WILD 127, every knob anywhere: each hit heard, clear of clipping and over (%u loud, %u quiet, %u on)", loud, quiet, on);
        CHECK(same <= 2u, "each hit its own (%u alike)", same);
        for (k = 0; k < mach_npresets() && strcmp(mach_preset_name(k), "MUTANT HAT"); k++) {}
        mach_preset(lanes[15].snd, k);
        lanes[15].snd[D_WILD] = 60u; lanes[15].snd[D_DECAY] = 10u; lanes[15].snd[D_LOCK] = 127u; lanes[15].snd[D_KEEP] = KEEP_STEPS;
        for (s = 0; s < MAXSTEP; s++) lanes[15].note[s] = s < 16u && s % 4u == 0u ? 48u : REST;
        lanes[15].len = 16u; lanes[15].div = 1u;
        mut_clear();
        seq_preview();
        btn(HB_BTN_PLAY); run_ms(2 * 2000.0 + 50.0); btn(HB_BTN_PLAY);
        for (s = 0; s <= MAXSTEP; s++) kept &= mut_gen[15][s] == 0u;
        CHECK(kept, "LOCK 100%%, KEEP STEPS: each step's sound kept pass after pass");
        lanes[15].snd[D_LOCK] = 0;
        btn(HB_BTN_PLAY); run_ms(2000.0 - 100.0); btn(HB_BTN_PLAY);
        for (s = 0; s <= MAXSTEP; s++) { if (s < 16u && s % 4u == 0u) moved += mut_gen[15][s] != 0u; else others += mut_gen[15][s] != 0u; }
        CHECK(moved == 4u && !others, "LOCK 0: each step a new one (%u of 4; %u else)", moved, others);
        for (s = 0; s <= MAXSTEP; s++) was[s] = mut_gen[15][s];
        lanes[15].snd[D_KEEP] = KEEP_ONE;
        btn(HB_BTN_PLAY); run_ms(2000.0 - 100.0); btn(HB_BTN_PLAY);
        for (s = 0, others = 0; s < MAXSTEP; s++) others += mut_gen[15][s] != was[s];
        CHECK(!others && mut_gen[15][MAXSTEP] != was[MAXSTEP], "KEEP ONE: the lane's one sound, the steps' as they were");
        for (s = 0; s <= MAXSTEP; s++) was[s] = mut_gen[15][s];
        CHECK(set_save(2) == 0, "SAVE with a mutant");
        for (s = 0; s <= MAXSTEP; s++) mut_gen[15][s] = (uint8_t)(mut_gen[15][s] ^ 0x5Au);
        CHECK(set_load(2) == 0 && !memcmp(was, mut_gen[15], sizeof was) && lanes[15].snd[D_DRUM] == DR_MXHATS,
              "the set back: the mutant's sounds with it");
    }

    /* 32. BASS: a held key holds it (HOLD on), let go it ends; a SLIDE step glides into its note, a plain one jumps;
     *     GLO > KEY pulls its notes in; MIDI out on the BASS channel, an octave under the steps'; on EDIT the white keys
     *     play the key's notes from its root, REC writes them */
    {
        uint32_t k, s, j, i0, n0, glide_mid = 0, jump_mid = 0, sent = 0;
        double e1, f_lo = 0.0, f_hi = 0.0;
        btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
        for (l = 0; l < NLANE; l++) lock_drop_lane(l);
        for (l = 0; l < NLANE; l++) lanes[l].mute = l != 15u;
        for (k = 0; k < mach_npresets() && strcmp(mach_preset_name(k), "SUB BASS"); k++) {}
        lanes[15].snd[S_LEVEL] = 100u; lanes[15].snd[S_PAN] = 64u; lanes[15].snd[S_VELO] = 80u;
        lanes[15].snd[S_DELAY] = lanes[15].snd[S_REVERB] = lanes[15].snd[S_CHORUS] = 0;
        lanes[15].snd[S_DRIVE] = lanes[15].snd[S_CRUSH] = lanes[15].snd[S_LOFI] = 0;
        lanes[15].snd[D_FTYPE] = 0; lanes[15].snd[D_CUTOFF] = 127u; lanes[15].snd[D_CHOKE] = 0; lanes[15].mute = 0;
        mach_preset(lanes[15].snd, k);
        run_ms(50.0);
        voice_lane_hit(15, 48, 100); run_ms(300.0); esum = 0.0; run_ms(700.0); e1 = esum;
        CHECK(e1 > 1e9 && voice_lane_on(15), "BASS, HOLD on: a key held a second, still sounding (%.3g)", e1);
        voice_lane_off(15);
        for (k = 0; k < 2000u && voice_lane_on(15); k++) run_ms(5.0);
        CHECK(!voice_lane_on(15) && k > 10u, "let go: it fades and ends (%u ms)", k * 5u);
        /* SLIDE: step 1 C (two steps long), step 2 G sliding; at 120 BPM, a 16th 125 ms. The pitch from the zero crossings */
        set.tempo = 120u; set.swing = 0; set.heartbeat = 0;
        lanes[15].snd[D_M4] = 60u;                      /* (GLIDE: about 50 ms) */
        for (j = 0; j < 2u; j++) {
            for (s = 0; s < MAXSTEP; s++) { lanes[15].note[s] = REST; lanes[15].flags[s] = 0; }
            lanes[15].note[0] = 48u; lanes[15].gate[0] = 32u; lanes[15].vel[0] = 100u;
            lanes[15].note[1] = 55u; lanes[15].gate[1] = 16u; lanes[15].vel[1] = 100u; lanes[15].flags[1] = j ? 0u : ST_SLIDE;
            lanes[15].len = 16u; lanes[15].div = 1u;
            seq_preview();
            cap_max = 44100u * 2u * 2u; cap = malloc(cap_max * sizeof *cap); cap_n = 0;
            btn(HB_BTN_PLAY); run_ms(600.0); btn(HB_BTN_PLAY);
            for (i0 = 0, n0 = 0; i0 + 2u < cap_n / 2u; i0++) {   /* each period between rising zero crossings */
                int32_t a = cap[2u * i0], b2 = cap[2u * i0 + 2u];
                if (a < 0 && b2 >= 0) {
                    double t = (double)i0 + (double)-a / (double)(b2 - a);
                    if (n0) {
                        double f = 44100.0 / (t - (double)n0 / 1000.0), at = t / 44.1;
                        if (at > 60.0 && at < 120.0) f_lo = f;
                        if (at > 400.0 && at < 500.0) f_hi = f;
                        if (at > 140.0 && at < 190.0 && f > 72.0 && f < 92.0) { if (j) jump_mid++; else glide_mid++; }
                    }
                    n0 = (uint32_t)(t * 1000.0);
                }
            }
            free(cap); cap = 0;
            if (!j) CHECK(f_lo > 63.0 && f_lo < 68.0 && f_hi > 95.0 && f_hi < 101.0, "BASS: C2 then G2, an octave under the steps' C3 and G3 (%.1f, %.1f Hz)", f_lo, f_hi);
            run_ms(300.0);
        }
        CHECK(glide_mid >= 2u && jump_mid == 0u, "SLIDE: gliding from C to G (%u periods between); without, a jump (%u)", glide_mid, jump_mid);
        /* GLO > KEY, C MINOR: E written plays E flat; MIDI out on the BASS channel (2), an octave under */
        set.key_root = 0; set.mood = 2;
        tracks[kit_track()].dest = DEST_BOTH; lanes[15].dest = DEST_BOTH;
        for (s = 0; s < MAXSTEP; s++) { lanes[15].note[s] = REST; lanes[15].flags[s] = 0; }
        lanes[15].note[0] = 52u; lanes[15].gate[0] = 8u;
        seq_preview();
        mlog_n = 0;
        btn(HB_BTN_PLAY); run_ms(200.0); btn(HB_BTN_PLAY);
        for (j = 0; j < mlog_n && j < 512u; j++) sent |= mlog[j] == (0x91u | 39u << 8 | 100u << 16);
        CHECK(sent && midi_cfg.ch[1] == 1u, "GLO > KEY C MINOR: E written, E flat played; MIDI: channel 2, an octave under (%u sent)", mlog_n);
        /* on EDIT, the white keys: C MINOR's notes from C; REC writes them (stopped: on the chosen step) */
        enc(HB_ENC_ALGORITHM, 40);
        btn(HB_BTN_EDIT); btn(HB_BTN_EDIT);
        mlog_n = 0;
        tap(WK[0]); tap(WK[2]);
        for (j = 0, sent = 0; j < mlog_n && j < 512u; j++) sent |= (mlog[j] == (0x91u | 36u << 8 | 100u << 16) ? 1u : 0u) | (mlog[j] == (0x91u | 39u << 8 | 100u << 16) ? 2u : 0u);
        CHECK(ui_where() >> 8 == 2u && sent == 3u, "EDIT, a BASS lane: white keys 1 and 3 play C and E flat (%x, %u)", ui_where(), sent);
        btn(HB_BTN_REC);
        kdown(WK[4], 100); run_ms(300.0); kup(WK[4]); run_ms(10.0);
        btn(HB_BTN_REC);
        for (s = 0, j = 0; s < 16u; s++) if (lanes[15].note[s] == 55u) j = lanes[15].gate[s];
        CHECK(j >= 30u, "REC: G written, its length as held (%u/16)", j);
        tracks[kit_track()].dest = DEST_VOICE;
        for (l = 0; l < NLANE; l++) lanes[l].mute = 0;
        btn(HB_BTN_HOME);
    }

    /* 33. NOISE FX's LENGTH in time: at 120 BPM a BAR's IMPACT still falling at 1.8 s, a 1/4's long over; VOX's vowels:
     *     EE brighter than OO; GLITCH: LOCK 100%, KEEP ONE, the same glitch hit after hit, LOCK 0 a new one each */
    {
        uint32_t k, j;
        double e1 = 0.0, e2 = 0.0, ee = 0.0, oo = 0.0, g[4];
        btn(HB_BTN_PLAY); if (running) btn(HB_BTN_PLAY);
        for (l = 0; l < NLANE; l++) { lock_drop_lane(l); lanes[l].mute = l != 15u; }
        set.tempo = 120u;
        for (j = 0; j < 2u; j++) {
            for (k = 0; k < mach_npresets() && strcmp(mach_preset_name(k), "BOOM"); k++) {}
            mach_preset(lanes[15].snd, k);
            lanes[15].snd[S_REVERB] = lanes[15].snd[S_DELAY] = 0; lanes[15].snd[D_DECAY] = 10u;
            lanes[15].snd[D_M1] = j ? 2u : 4u;           /* (1 BAR, then 1/4) */
            run_ms(300.0);
            voice_lane_hit(15, 48, 100); run_ms(1700.0); esum = 0.0; run_ms(200.0);
            if (j) e2 = esum; else e1 = esum;
            for (k = 0; k < 2000u && voice_lane_on(15); k++) run_ms(5.0);
        }
        CHECK(e1 > 1e8 && e2 < e1 * 0.01, "NOISE FX: LENGTH 1 BAR still sounding at 1.8 s, 1/4 long over (%.3g, %.3g)", e1, e2);
        for (j = 0; j < 2u; j++) {                       /* (VOX: AH CHOP sung on EE, then on OO; the share above 1.5 kHz) */
            for (k = 0; k < mach_npresets() && strcmp(mach_preset_name(k), "AH CHOP"); k++) {}
            mach_preset(lanes[15].snd, k);
            lanes[15].snd[D_M0] = lanes[15].snd[D_M1] = (uint8_t)(j ? VW_OO : VW_EE); lanes[15].snd[D_M4] = 1u;
            lanes[15].snd[S_REVERB] = lanes[15].snd[S_DELAY] = 0;
            run_ms(200.0);
            voice_lane_hit(15, 48, 100); run_ms(100.0); esum = dsum = 0.0; run_ms(300.0); voice_lane_off(15);
            if (j) oo = dsum / (esum + 1.0); else ee = dsum / (esum + 1.0);
            for (k = 0; k < 2000u && voice_lane_on(15); k++) run_ms(5.0);
        }
        CHECK(ee > oo * 3.0, "VOX: EE brighter than OO (%.4f, %.4f)", ee, oo);
        for (k = 0; k < mach_npresets() && strcmp(mach_preset_name(k), "GLITCH"); k++) {}
        mach_preset(lanes[15].snd, k);
        lanes[15].snd[S_REVERB] = lanes[15].snd[S_DELAY] = 0; lanes[15].snd[D_LOCK] = 127u; lanes[15].snd[D_KEEP] = KEEP_ONE;
        for (j = 0; j < 4u; j++) {
            if (j == 2u) lanes[15].snd[D_LOCK] = 0;
            run_ms(100.0);
            esum = 0.0; voice_lane_hit(15, 48, 100); run_ms(400.0); g[j] = esum;
            for (k = 0; k < 2000u && voice_lane_on(15); k++) run_ms(5.0);
        }
        CHECK(g[0] > 1e8 && g[0] == g[1] && g[2] != g[3] && g[2] != g[1], "GLITCH: LOCK 100%% the same glitch again, LOCK 0 new ones (%.6g %.6g %.6g %.6g)", g[0], g[1], g[2], g[3]);
        for (l = 0; l < NLANE; l++) lanes[l].mute = 0;
    }

    /* 30. DICE on EDIT and FX (SEL + PRESETS): the chosen module's knobs, an empty slot a module from the kit's pool,
     * the marked ones (SEL + black keys); left: back; the pool full: a word, nothing lost */
    {
        uint32_t i, j, bad = 0, wb = 0;
        uint8_t was[8];
        slot_t *f;
        btn(HB_BTN_HOME); while (ui_where() != 0u) btn(HB_BTN_HOME);
        enc(HB_ENC_ALGORITHM, -40); enc(HB_ENC_ALGORITHM, 5);
        CHECK(ui_edit() == LN(5), "lane 6 (%u)", ui_edit());
        for (i = 0; i < NSLOT; i++) slot_type(LN(5), i < NRH ? KIND_RH : i < NRH + NPI ? KIND_PI : KIND_FX, i < NRH ? i : i < NRH + NPI ? i - NRH : i - NRH - NPI, 0);
        slot_type(LN(5), KIND_RH, 0, R_RANDOM);
        btn(HB_BTN_EDIT); btn(HB_BTN_EDIT);
        CHECK(ui_where() >> 8 == 2u, "EDIT (%x)", ui_where());
        tap(BK[0]);
        memcpy(was, slot_of(LN(5), KIND_RH, 0)->p, 8);
        bdown(HB_BTN_SEL); enc(HB_ENC_PRESETS, 1); bup(HB_BTN_SEL);
        CHECK(slot_of(LN(5), KIND_RH, 0)->type == R_RANDOM && memcmp(was, slot_of(LN(5), KIND_RH, 0)->p, 8), "SEL + PRESETS: RANDOM's knobs rolled");
        bdown(HB_BTN_SEL); enc(HB_ENC_PRESETS, -1); bup(HB_BTN_SEL);
        CHECK(!memcmp(was, slot_of(LN(5), KIND_RH, 0)->p, 8), "left: back");
        j = kit_used();
        bdown(HB_BTN_SEL); tap(BK[1]); tap(BK[2]); enc(HB_ENC_PRESETS, 1); bup(HB_BTN_SEL);
        CHECK(slot_of(LN(5), KIND_RH, 1)->type && slot_of(LN(5), KIND_RH, 1)->type != R_STEPS && slot_of(LN(5), KIND_RH, 2)->type
              && kit_used() == j + 2u, "SEL + black keys 2 and 3: two new modules from the pool (%u)", kit_used() - j);
        bdown(HB_BTN_SEL); enc(HB_ENC_PRESETS, -1); bup(HB_BTN_SEL);
        CHECK(!slot_of(LN(5), KIND_RH, 1)->type && !slot_of(LN(5), KIND_RH, 2)->type && kit_used() == j, "back: empty again, the pool as it was");
        slot_type(LN(5), KIND_FX, 0, F_RATCHET);
        f = slot_of(LN(5), KIND_FX, 0);
        btn(HB_BTN_FX); tap(BK[0]);
        CHECK(ui_where() >> 8 == 3u, "FX (%x)", ui_where());
        bdown(HB_BTN_SEL);
        for (i = 0; i < 40u; i++) {
            enc(HB_ENC_PRESETS, 1);
            bad += f->type != F_RATCHET || f->when == W_FILL || f->chance < 30u || f->chance > 90u || !f->every || f->every > 8u;
            wb |= 1u << (f->when % 8u);
        }
        bup(HB_BTN_SEL);
        CHECK(!bad && (wb & 0x17u) == 0x17u, "FX: WHEN, EVERY and CHANCE rolled too (%u off, %02X)", bad, wb);
        for (i = 0; i < NLANE && kit_used() < NKIT; i++) if (i != 5u) {   /* the pool full */
            while (kit_used() < NKIT && slot_add(LN(i), KIND_RH) >= 0) {}
            while (kit_used() < NKIT && slot_add(LN(i), KIND_PI) >= 0) {}
            while (kit_used() < NKIT && slot_add(LN(i), KIND_FX) >= 0) {}
        }
        CHECK(kit_used() == NKIT, "the pool full (%u of %u)", kit_used(), NKIT);
        tap(BK[1]);
        memcpy(was, slot_of(LN(5), KIND_FX, 0)->p, 8);
        bdown(HB_BTN_SEL); enc(HB_ENC_PRESETS, 1); bup(HB_BTN_SEL);
        CHECK(!slot_of(LN(5), KIND_FX, 1)->type && kit_used() == NKIT && !memcmp(was, slot_of(LN(5), KIND_FX, 0)->p, 8),
              "an empty FX, the pool full: nothing taken, nothing else rolled");
    }

    /* 34. GLO > SETTINGS: START FRESH (the saved sets stay); the classics gone (the machines' kits only, an old set's
     * classic lanes as the machines' nearest); DIVIDER under 1 (1/2, 2/3, 1/3, 1/4: so many more hits, evenly);
     * SEL + STEPS: twice as long, the steps (conditions, retrigs, locks) copied after, left: half; HOME > DICE */
    {
        uint32_t l, s, d, ok, n1, n2, h, i, k;
        uint8_t q[NS];
        char nm[24];
        if (running) btn(HB_BTN_PLAY);
        lanes[3].snd[D_DRUM] = DR_COWBELL; lanes[3].snd[S_LEVEL] = 77u; lanes[3].note[2] = 48u;
        CHECK(set_save(2) == 0, "set 3 kept, a classic COWBELL on lane 4");
        btn(HB_BTN_GLO); while (ui_where() != (6u << 8 | 0u)) btn(HB_BTN_GLO);
        enc(HB_ENC_PRESETS, 1);
        M.draw(1); shot("fresh");
        btn(HB_BTN_SEL);
        for (l = 0, ok = 1; l < NLANE; l++) for (s = 0; s < MAXSTEP; s++) ok &= lanes[l].note[s] > 127u;
        CHECK(ok && !rsong_n && lanes[3].snd[D_DRUM] >= DR_MHATS && kit_used() <= NLANE * 2u && set_used(2),
              "START FRESH: every lane empty, no song, the machines' first kit; set 3 still kept (%u)", kit_used());
        CHECK(kit_count() == mach_nkits(), "the kits: the machines' only (%u)", kit_count());
        for (d = DR_MHATS, ok = 1; d < DR_MHATS + NMACH; d++) ok &= drum_step(d, -1) >= DR_MHATS && drum_step(d, 1) >= DR_MHATS;
        CHECK(ok && drum_step(DR_MHATS, -1) == DR_MHATS, "DRUM: the machines only");
        for (d = 0, ok = 1; d < DR_MHATS; d++) {
            for (k = 0; k < NS; k++) q[k] = lanes[0].snd[k];
            q[D_DRUM] = (uint8_t)d; q[S_LEVEL] = 55u;
            ok &= mach_unclassic(q) && q[D_DRUM] >= DR_MHATS && q[S_LEVEL] == 55u && (d == DR_HAT || mach_preset_of(q[S_PRESET]) != 0u);
        }
        CHECK(ok, "every classic: a machine's sound of its name, the mix kept");
        CHECK(set_load(2) == 0 && lanes[3].snd[D_DRUM] >= DR_MHATS && lanes[3].snd[S_LEVEL] == 77u && lanes[3].note[2] == 48u
              && !strcmp(mach_preset_name(mach_preset_of(lanes[3].snd[S_PRESET])), "COWBELL"),
              "set 3 loaded: the classic COWBELL now the machines' COWBELL, its level and steps kept");
        btn(HB_BTN_GLO); while (ui_where() != (6u << 8 | 0u)) btn(HB_BTN_GLO);
        enc(HB_ENC_PRESETS, 1); btn(HB_BTN_SEL);

        /* DIVIDER: lane 1 all 16 on; the hits in 4 s at 1, then each under 1 */
        for (s = 0; s < 16u; s++) { lanes[0].note[s] = 48u; lanes[0].vel[s] = 100u; lanes[0].gate[s] = 2u; }
        seq_preview();
        btn(HB_BTN_PLAY); run_ms(500.0);
        h = heard_n; run_ms(4000.0); n1 = heard_since(h, LN(0));
        {
            static const uint8_t CODE[4] = {0x81, 0x82, 0x83, 0x84};
            static const float WANT[4] = {2.0f, 1.5f, 3.0f, 4.0f};
            for (i = 0; i < 4u; i++) {
                uint32_t g, a, b, j, m, spread = 0;
                lanes[0].div = CODE[i];
                run_ms(2500.0);                         /* (the lane's next pass: the new DIVIDER) */
                h = heard_n; run_ms(4000.0); n2 = heard_since(h, LN(0));
                for (j = h, g = 0, a = 0, m = 0xFFFFFFFFu; j < heard_n; j++)   /* (the gaps: even) */
                    if (heard_log[j % NHEARD_LOG].t == LN(0)) {
                        b = heard_log[j % NHEARD_LOG].at;
                        if (g) { uint32_t dd = b - a; if (dd < m) m = dd; if (dd > spread) spread = dd; }
                        a = b; g++;
                    }
                CHECK((float)n2 > (float)n1 * WANT[i] * 0.92f && (float)n2 < (float)n1 * WANT[i] * 1.08f && spread - m <= 16u,                 /* (a block of 16: when it was given) */
                      "DIVIDER %s: %.2f x the hits (%u, %u), evenly (%u..%u samples)", div_name(CODE[i], nm), (double)n2 / n1, n1, n2, m, spread);
            }
        }
        btn(HB_BTN_PLAY);
        lanes[0].div = 1u;
        CHECK(div_code(div_pos(0x83)) == 0x83 && div_code(0) == 0x84 && div_pos(1) == 4u && div_pos(8) == 11u && div_pos(32) == DIV_N - 1u
              && !strcmp(div_name(24, nm), "24") && !strcmp(div_name(0x82, nm), "2/3"), "the DIVIDER's 16 places, 1/4 to 32");

        /* EXPAND: SEL + STEPS on the grid */
        btn(HB_BTN_HOME); while (ui_where() != 0u) btn(HB_BTN_HOME);
        enc(HB_ENC_ALGORITHM, -40);
        for (s = 0; s < MAXSTEP; s++) lanes[0].note[s] = REST;
        lanes[0].note[0] = 48u; lanes[0].note[5] = 50u; lanes[0].vel[5] = 77u; lanes[0].cond[5] = CD_NOTFIRST; lanes[0].rtrig[5] = (uint8_t)(2u | 5u << 3);
        lanes[0].len = 16u;
        lock_set(0, 5, S_LEVEL, 33);
        bdown(HB_BTN_SEL); enc(HB_ENC_KNOB1, 1); bup(HB_BTN_SEL);
        CHECK(lanes[0].len == 32u && lanes[0].note[16] == 48u && lanes[0].note[21] == 50u && lanes[0].vel[21] == 77u
              && lanes[0].cond[21] == CD_NOTFIRST && lanes[0].rtrig[21] == lanes[0].rtrig[5] && lock_val(0, 21, S_LEVEL) == 33,
              "SEL + STEPS right: 32 steps, the 16 copied after (note, velocity, condition, retrig, lock) (%u)", lanes[0].len);
        M.draw(1); shot("expand");
        run_ms(400.0);
        bdown(HB_BTN_SEL); enc(HB_ENC_KNOB1, 1); bup(HB_BTN_SEL);
        CHECK(lanes[0].len == 64u && lanes[0].note[53] == 50u, "again: 64 (%u)", lanes[0].len);
        run_ms(400.0);
        bdown(HB_BTN_SEL); enc(HB_ENC_KNOB1, 1); bup(HB_BTN_SEL);
        CHECK(lanes[0].len == 64u, "at 64: no further");
        run_ms(400.0);
        bdown(HB_BTN_SEL); enc(HB_ENC_KNOB1, -1); bup(HB_BTN_SEL);
        CHECK(lanes[0].len == 32u, "left: half (%u)", lanes[0].len);
        run_ms(400.0);
        bdown(HB_BTN_SEL); enc(HB_ENC_KNOB1, -3); enc(HB_ENC_KNOB1, -3); bup(HB_BTN_SEL);
        CHECK(lanes[0].len == 16u, "a turn's clicks: once (%u)", lanes[0].len);
        enc(HB_ENC_KNOB1, 1);
        CHECK(lanes[0].len == 17u, "STEPS alone: one at a time, as ever (%u)", lanes[0].len);
        lanes[0].len = 16u;

        /* HOME > DICE */
        while (ui_where() != 6u) btn(HB_BTN_HOME);
        CHECK(ui_where() == 6u, "HOME > DICE (%x)", ui_where());
        mach_defaults(lanes[8].snd, DR_MBASS);
        set.key_root = 2u; set.mood = 1u;                /* (D major) */
        {
            uint8_t was[MAXSTEP], was8[MAXSTEP];
            uint32_t pcs = pcs_of(2u, 1u), bad = 0, hits = 0;
            for (s = 0; s < MAXSTEP; s++) was[s] = lanes[0].note[s];
            tap(BK[0]);
            CHECK(lanes[0].note[0] <= 127u && memcmp(was, lanes[0].note, MAXSTEP) && lanes[0].mute == 0u && ui_edit() == LN(0),
                  "black key 1: lane 1's steps rolled (a kick on the one), not muted, chosen");
            M.draw(1); shot("dice");
            enc(HB_ENC_PRESETS, -1);
            CHECK(!memcmp(was, lanes[0].note, MAXSTEP), "PRESETS left: back as it was");
            enc(HB_ENC_PRESETS, 1);
            CHECK(memcmp(was, lanes[0].note, MAXSTEP) != 0, "PRESETS right: the lane again");
            for (i = 0; i < 20u; i++) {                 /* SEL + black key 1: lane 9, a BASS: its notes in D major */
                bdown(HB_BTN_SEL); tap(BK[0]); bup(HB_BTN_SEL);
                for (s = 0; s < 16u; s++) if (lanes[8].note[s] <= 127u) { hits++; bad += !(pcs >> (lanes[8].note[s] % 12u) & 1u); }
            }
            CHECK(!bad && hits > 40u && slot_of(LN(8), KIND_FX, 0)->type, "SEL + black key: lane 9's BASS notes all in D major (%u of %u off), an FX",
                  bad, hits);
            for (s = 0; s < MAXSTEP; s++) was8[s] = lanes[8].note[s];
            enc(HB_ENC_KNOB1, -1);
            CHECK(DICE_OFF & 1u, "STEPS knob: OFF");
            bdown(HB_BTN_SEL); tap(BK[0]); bup(HB_BTN_SEL);
            CHECK(!memcmp(was8, lanes[8].note, MAXSTEP), "STEPS OFF: its steps kept");
            enc(HB_ENC_KNOB1, 1);
            enc(HB_ENC_KNOB4, 20);
            CHECK(!(DICE_OFF & 1u) && (DICE_OFF >> 3) == 20u, "STEPS on, WILD 100%%");
            for (i = 0, k = 0; i < 20u; i++) { tap(BK[4]); for (s = 0; s < 16u; s++) k += lanes[4].rtrig[s] != 0u || lanes[4].cond[s] != 0u; }
            CHECK(k > 0u, "WILD: retrigs, conditions (%u)", k);
        }
    }

    {                                                   /* LFO's ROSTER: every route; SEL + a black key: one lane's (again: n + 8) */
        uint32_t r, f, n0;
        for (r = 0; r < NROUTE; r++) route_remove(r);
        route_turn(1, 0x4000u | LN(1) << 6 | D_DECAY, 30);   /* (lane 2's DECAY, lane 10's TUNE, lane 2's TUNE) */
        route_turn(2, 0x4000u | LN(9) << 6 | D_TUNE, -20);
        route_turn(3, 0x4000u | LN(1) << 6 | D_TUNE, 25);
        n0 = route_count();
        CHECK(n0 == 3u, "three routes (%u)", n0);
        btn(HB_BTN_HOME); btn(HB_BTN_LFO);
        M.draw(1); shot("roster");
        bdown(HB_BTN_SEL); tap(BK[1]); bup(HB_BTN_SEL);   /* lane 2's */
        enc(HB_ENC_PRESETS, -99); enc(HB_ENC_KNOB3, 4);
        for (r = 0, f = NROUTE; r < NROUTE; r++) if (routes[r].src && routes[r].via == 4u) f = r;
        CHECK(f < NROUTE && routes[f].src == 1u, "ROSTER, SEL + black key 2: lane 2's routes, 1 LFO's first (%u)", f < NROUTE ? routes[f].src : 0u);
        M.draw(1); shot("roster-lane");
        enc(HB_ENC_KNOB3, -4);
        bdown(HB_BTN_SEL); tap(BK[1]); bup(HB_BTN_SEL);   /* again: lane 10's */
        enc(HB_ENC_PRESETS, -99); enc(HB_ENC_KNOB3, 4);
        for (r = 0, f = NROUTE; r < NROUTE; r++) if (routes[r].src && routes[r].via == 4u) f = r;
        CHECK(f < NROUTE && routes[f].src == 2u, "again: lane 10's (%u)", f < NROUTE ? routes[f].src : 0u);
        enc(HB_ENC_KNOB3, -4);
        bdown(HB_BTN_SEL); tap(BK[1]); bup(HB_BTN_SEL);   /* again: all */
        bdown(HB_BTN_SEL); btn(HB_BTN_EDIT); bup(HB_BTN_SEL);
        CHECK(route_count() == n0 - 1u, "SEL + EDIT: removed (%u)", route_count());
    }

    {                                                   /* the modulators follow a LANE (1-16): FOLLOW's PITCH, ENV on lane 16 */
        uint32_t st;
        for (st = 0; st < MAXSTEP; st++) lanes[1].note[st] = st % 4u ? REST : 72;
        lanes[1].mute = 0;
        mod_type(0, M_FOLLOW); mod_set(0, 0, 1); mod_set(0, 2, 0);
        mod_type(1, M_ENV); mod_set(1, 0, 15);
        CHECK(mod_get(1, 0) == 15, "ENV: LANE 16 can be picked (%d)", mod_get(1, 0));
        if (!running) btn(HB_BTN_PLAY);
        run_ms(1200.0);
        CHECK(mod_out[0] > 15500 && mod_out[0] < 17300, "FOLLOW, lane 2's PITCH: C5, half way up (%d)", mod_out[0]);
        btn(HB_BTN_PLAY);
        mod_defaults();
    }

    {                                                   /* GENERATE DUB TECHNO: a BREAKS pattern's parts on the kit (the kick on
                                                         * the beats), the hats on the offbeats */
        uint32_t s2, kick = 0, hats = 0, kl = NLANE, hl = NLANE, l;
        for (l = 0; l < NLANE; l++) {
            if (kl == NLANE && breaks_part(LN(l)) == 1u && !IS_NOTES(lanes[l].snd[D_DRUM])) kl = l;
            if (hl == NLANE && breaks_part(LN(l)) == 3u) hl = l;
        }
        rcs_generate(4, 50, 0);
        for (s2 = 0; s2 < 16u; s2++) { kick |= (uint32_t)(kl < NLANE && lanes[kl].note[s2] <= 127u) << s2; hats |= (uint32_t)(hl < NLANE && lanes[hl].note[s2] <= 127u) << s2; }
        CHECK(!strcmp(GEN_STYLE[4], "DUB TECHNO") && kick == 0x1111u && (hats & 0x4444u),
              "GENERATE DUB TECHNO: four on the floor on lane %u, hats on the offbeats on lane %u (%04x %04x)", kl + 1u, hl + 1u, kick, hats);
    }
    {                                                   /* the fourth lot: CLAVE on lane 3, CC OUT on its notes; the pickers */
        uint32_t st, n = 0, i, bad = 0;
        if (running) btn(HB_BTN_PLAY);
        for (st = 0; st < MAXSTEP; st++) lanes[2].note[st] = REST;
        lanes[2].mute = 0; lanes[2].len = 16u;
        slot_type(LN(2), KIND_RH, 0, R_CLAVE);
        seq_preview();
        for (st = 0; st < 16u; st++) {
            int on = disp[LN(2)][st].kind == K_WRITTEN || disp[LN(2)][st].kind == K_ADDED || disp[LN(2)][st].kind == K_CHANGED;
            bad += on != (int)(0x1449u >> st & 1u);
        }
        CHECK(!bad, "CLAVE on lane 3: SON 3-2 (%u wrong)", bad);
        slot_add(LN(2), KIND_FX); slot_type(LN(2), KIND_FX, 0, F_CCOUT);
        mlog_n = 0;
        btn(HB_BTN_PLAY); run_ms(2100.0); btn(HB_BTN_PLAY);
        for (i = 0; i < mlog_n && i < 512u; i++) n += (mlog[i] & 0xFFFFu) == ((0xB0u | midi_ch(LN(2))) | 74u << 8);
        CHECK(n >= 5u, "CC OUT on lane 3: CC 74 with its hits, on its channel (%u)", n);
        slot_type(LN(2), KIND_FX, 0, 0); slot_type(LN(2), KIND_RH, 0, R_STEPS);
        {                                               /* BREAKS AUTO: the kick lane AMEN's kick, the snare lane its snare */
            uint32_t ks = 0, ss = 0;
            slot_type(LN(0), KIND_RH, 0, R_BREAKS); slot_type(LN(1), KIND_RH, 0, R_BREAKS);
            seq_preview();
            for (st = 0; st < 16u; st++) {
                ks |= (uint32_t)(disp[LN(0)][st].kind == K_WRITTEN || disp[LN(0)][st].kind == K_ADDED || disp[LN(0)][st].kind == K_CHANGED) << st;
                ss |= (uint32_t)(disp[LN(1)][st].kind == K_WRITTEN || disp[LN(1)][st].kind == K_ADDED || disp[LN(1)][st].kind == K_CHANGED) << st;
            }
            CHECK(ks == 0x0C05u && ss == 0x9290u, "BREAKS AUTO: lane 1 AMEN's kick, lane 2 its snare (%04x %04x)", ks, ss);
            CHECK(breaks_write(LN(1), slot_of(LN(1), KIND_RH, 0)) && lanes[1].len == 32u && lanes[1].note[4] <= 127u && lanes[1].vel[7] < 60u,
                  "BREAKS written on lane 2: 32 steps, its ghosts soft (%u)", lanes[1].vel[7]);
            slot_type(LN(0), KIND_RH, 0, R_STEPS); slot_type(LN(1), KIND_RH, 0, R_STEPS);
        }
        {                                               /* the fifth lot on lanes: SNAKE and BLOCKS play; MORSE's and PLANETS' far knobs */
            uint32_t a = 0, b = 0, q;
            slot_t *ms;
            slot_type(LN(0), KIND_RH, 0, R_SNAKE); slot_type(LN(1), KIND_RH, 0, R_BLOCKS);
            slot_set(slot_of(LN(1), KIND_RH, 0), KIND_RH, 0, 3);
            btn(HB_BTN_PLAY); run_ms(6000.0);
            for (q = 0; q < 16u; q++) {
                a += disp[LN(0)][q].kind == K_WRITTEN || disp[LN(0)][q].kind == K_ADDED || disp[LN(0)][q].kind == K_CHANGED;
                b += disp[LN(1)][q].kind == K_WRITTEN || disp[LN(1)][q].kind == K_ADDED || disp[LN(1)][q].kind == K_CHANGED;
            }
            btn(HB_BTN_PLAY);
            CHECK(a >= 2u && b >= 1u && slot_of(LN(0), KIND_RH, 0)->notes[5] == 16u, "SNAKE and BLOCKS on lanes 1 and 2 (%u, %u hits)", a, b);
            slot_type(LN(2), KIND_RH, 0, R_MORSE); ms = slot_of(LN(2), KIND_RH, 0);
            slot_set(ms, KIND_RH, 11, 20); slot_set(ms, KIND_RH, 4, 19);
            CHECK(slot_get(ms, KIND_RH, 11) == 20 && slot_get(ms, KIND_RH, 4) == 19 && slot_get(ms, KIND_RH, 5) == 5,
                  "MORSE on a lane: its letters 1 and 8 kept (%d %d)", slot_get(ms, KIND_RH, 4), slot_get(ms, KIND_RH, 11));
            slot_type(LN(0), KIND_RH, 0, R_STEPS); slot_type(LN(1), KIND_RH, 0, R_STEPS); slot_type(LN(2), KIND_RH, 0, R_STEPS);
        }
        {                                               /* ORNAMENT FLAM on lane 1: each hit two (a grace before); BIRDS: none here */
            uint32_t h0, plain, flam, bd = 0, q, gr = 0, mn = 0;
            btn(HB_BTN_PLAY); h0 = heard_n; run_ms(2000.0); plain = heard_since(h0, LN(0)); btn(HB_BTN_PLAY);
            slot_add(LN(0), KIND_FX); slot_type(LN(0), KIND_FX, 0, F_ORNAMENT);
            slot_set(slot_of(LN(0), KIND_FX, 0), KIND_FX, 3, 100);
            slot_of(LN(0), KIND_FX, 0)->when = W_ON;    /* (its WHEN as the slot's last module left it: ON here) */
            rnd_seed(0x9E3779B9u);                      /* (the same dice, whatever ran before) */
            btn(HB_BTN_PLAY); h0 = heard_n; run_ms(4000.0); flam = heard_since(h0, LN(0)); btn(HB_BTN_PLAY);
            for (q = h0; q < heard_n; q++) if (heard_log[q % NHEARD_LOG].t == LN(0)) { if (heard_log[q % NHEARD_LOG].vel < 60u) gr++; else mn++; }
            CHECK(plain >= 2u && mn >= 2u && gr == mn, "ORNAMENT FLAM on lane 1: a grace with each hit (%u hits, %u graces; %u without it)", mn, gr, plain);   /* (the
                                                         * kit's own chance drops some: each counted as heard) */
            (void)flam;
            slot_type(LN(0), KIND_FX, 0, 0);
            for (q = 0; q < npick(KIND_FX); q++) bd += mod_at(KIND_FX, q) == F_BIRDS;
            CHECK(!bd && mod_at(KIND_FX, mod_pos(KIND_FX, F_BUILD)) == F_BUILD && mod_at(KIND_FX, mod_pos(KIND_FX, F_JACKPOT)) == F_JACKPOT &&
                  mod_at(KIND_FX, mod_pos(KIND_FX, F_TRADE)) == F_TRADE, "the FX pickers: BUILD, JACKPOT, TRADE, ORNAMENT; not BIRDS");
        }
        CHECK(mod_at(KIND_RH, mod_pos(KIND_RH, R_THRESHOLD)) == R_THRESHOLD && mod_at(KIND_RH, mod_pos(KIND_RH, R_QUASI)) == R_QUASI &&
              mod_at(KIND_PI, mod_pos(KIND_PI, P_MODULATOR)) == P_MODULATOR && mod_at(KIND_FX, mod_pos(KIND_FX, F_PEDAL)) == F_PEDAL &&
              mod_at(KIND_PI, mod_pos(KIND_PI, P_OVERTONE)) != P_OVERTONE, "the pickers: the new ones, but OVERTONE");
    }

    {   /* HELP: SEL + GLO on the grid; PRESETS scrolls; a button closes it, nothing else; a module's text on EDIT */
        uint32_t w;
        btn(HB_BTN_HOME); while (ui_where() >> 8 != 0u || (ui_where() & 255u) != 0u) btn(HB_BTN_HOME);
        w = ui_where();
        bdown(HB_BTN_SEL); btn(HB_BTN_GLO); bup(HB_BTN_SEL);
        CHECK(ui_help() == 1u && ui_where() == w, "SEL + GLO on the grid: HELP (%u)", ui_help());
        shot("help-grid");
        enc(HB_ENC_PRESETS, 2);
        CHECK(ui_help() >= 1u, "PRESETS scrolls it");
        btn(HB_BTN_FX);
        CHECK(!ui_help() && ui_where() == w, "a button closes it, FX not opened (%04x)", ui_where());
        btn(HB_BTN_EDIT);
        w = ui_where();
        bdown(HB_BTN_SEL); btn(HB_BTN_GLO); bup(HB_BTN_SEL);
        CHECK(ui_help() == 1u && ui_where() == w && w >> 8 == 7u, "and on EDIT's chain (%04x)", ui_where());
        shot("help-edit");
        btn(HB_BTN_HOME);
        CHECK(!ui_help(), "closed");
        btn(HB_BTN_HOME);
    }

    {   /* PICK: a lane's sounds, drum machine by drum machine; the LFO types; the modules; the 5 styles (chosen, SEL builds) */
        static uint8_t nw[NLANE][MAXSTEP];
        uint32_t g, w, l2, k, sum0, sum1;
        enc(HB_ENC_ALGORITHM, -20);                     /* lane 1 */
        btn(HB_BTN_ENV);
        mach_preset(lanes[0].snd, mach_preset_at(0)); drum_ctx(lanes[0].snd[D_DRUM]);
        enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == 1u && mach_preset_of(lanes[0].snd[S_PRESET]) == mach_preset_at(0), "ENV: PRESETS' first turn, the list, nothing changed");
        enc(HB_ENC_PRESETS, 1); run_ms(200.0);          /* (tried once PRESETS rests) */
        CHECK(ui_pick() == 2u && mach_preset_of(lanes[0].snd[S_PRESET]) == mach_preset_at(1u), "ENV: PRESETS, the sounds by drum machine: the next in place");
        for (g = 0; g < mach_npresets() && mach_preset_machine(mach_preset_at(g)) == mach_preset_machine(mach_preset_at(0)); g++) {}
        tap(BK[1]);
        CHECK(g < mach_npresets() && mach_preset_of(lanes[0].snd[S_PRESET]) == mach_preset_at(g), "black key 2: the second machine's first (%s)", mach_preset_machine(mach_preset_at(g)));
        tap(WK[1]);
        CHECK(mach_preset_of(lanes[0].snd[S_PRESET]) == mach_preset_at(g + 1u), "white key 2: its second");
        M.draw(1); shot("pick-sound");
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick() && ui_where() >> 8 == 5u && mach_preset_of(lanes[0].snd[S_PRESET]) == mach_preset_at(g + 1u), "EDIT: kept, still ENV");
        {
            uint8_t sw[NS];
            lanes[0].snd[S_PAN] = 33;
            for (k = 0; k < NS; k++) sw[k] = lanes[0].snd[k];
            enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, 3); run_ms(200.0);
            CHECK(mach_preset_of(lanes[0].snd[S_PRESET]) != mach_preset_at(g + 1u), "tried: another");
            btn(HB_BTN_HOME);
            CHECK(!ui_pick() && !memcmp(sw, lanes[0].snd, NS), "HOME: the lane's sound back as it was, the tweak too");
        }

        btn(HB_BTN_HOME); btn(HB_BTN_LFO); btn(HB_BTN_LFO); tap(BK[7]);
        mods[7].type = M_OFF;
        enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, 1); run_ms(200.0);
        CHECK(ui_pick() == 2u && mods[7].type == M_LFO, "LFO: OFF first, then LFO (%u)", mods[7].type);
        tap(BK[4]);
        CHECK(mods[7].type == M_BREATH, "black key 5: ALIVE, BREATH (%u)", mods[7].type);
        M.draw(1); shot("pick-lfo");
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && mods[7].type == M_OFF, "HOME: OFF again");

        btn(HB_BTN_HOME); btn(HB_BTN_EDIT);
        w = ui_where();
        for (k = 0, sum0 = 0; k < 3u; k++) sum0 += slot_of(LN(0), KIND_RH, k)->type + slot_of(LN(0), KIND_PI, k)->type * 64u + slot_of(LN(0), KIND_FX, k)->type * 4096u;
        enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, 1); run_ms(200.0);
        for (k = 0, sum1 = 0; k < 3u; k++) sum1 += slot_of(LN(0), KIND_RH, k)->type + slot_of(LN(0), KIND_PI, k)->type * 64u + slot_of(LN(0), KIND_FX, k)->type * 4096u;
        CHECK(ui_pick() != 0u && sum1 != sum0, "EDIT: PRESETS, the modules' list, the next tried");
        M.draw(1); shot("pick-module");
        btn(HB_BTN_EDIT);
        CHECK(!ui_pick() && ui_where() == w, "EDIT: kept");
        bdown(HB_BTN_SEL); btn(HB_BTN_OCT_UP); bup(HB_BTN_SEL);
        for (k = 0, sum1 = 0; k < 3u; k++) sum1 += slot_of(LN(0), KIND_RH, k)->type + slot_of(LN(0), KIND_PI, k)->type * 64u + slot_of(LN(0), KIND_FX, k)->type * 4096u;
        CHECK(!ui_pick() && sum1 == sum0 && ui_where() == w, "SEL + OCT+ after EDIT: as before the visit");

        btn(HB_BTN_HOME); while (ui_where() != (0u << 8 | 5u)) btn(HB_BTN_HOME);
        for (l2 = 0; l2 < NLANE; l2++) memcpy(nw[l2], lanes[l2].note, MAXSTEP);
        GEN_ST = 0;
        enc(HB_ENC_PRESETS, 1); enc(HB_ENC_PRESETS, 1);
        CHECK(ui_pick() == 2u && GEN_ST == 1u, "GENERATE: PRESETS chooses the next style (%u)", GEN_ST);
        tap(WK[4]);
        CHECK(GEN_ST == 4u, "white key 5: DUB TECHNO");
        M.draw(1); shot("pick-style");
        btn(HB_BTN_HOME);
        for (l2 = 0, k = 0; l2 < NLANE; l2++) k |= (uint32_t)memcmp(nw[l2], lanes[l2].note, MAXSTEP);
        CHECK(!ui_pick() && ui_where() == (0u << 8 | 5u) && !k, "HOME: closed, nothing built");
        GEN_ST = 0;
        btn(HB_BTN_HOME);
    }

    {   /* a knob's long list: BREAKS' PATTERN on a lane, grouped by genre */
        slot_t sv = *slot_of(LN(0), KIND_RH, 0);
        enc(HB_ENC_ALGORITHM, -20);                     /* (lane 1) */
        btn(HB_BTN_HOME); btn(HB_BTN_EDIT); tap(BK[0]);
        slot_type(LN(0), KIND_RH, 0, R_BREAKS);
        slot_of(LN(0), KIND_RH, 0)->p[0] = 0;
        enc(HB_ENC_KNOB1, 1);
        CHECK(ui_pick() == 1u && slot_of(LN(0), KIND_RH, 0)->p[0] == 0, "BREAKS' PATTERN: its list on AMEN, nothing changed (%u)", ui_pick());
        tap(BK[1]);
        CHECK(slot_of(LN(0), KIND_RH, 0)->p[0] == 5, "black key 2: HIP HOP's first, BOOM BAP (%u)", slot_of(LN(0), KIND_RH, 0)->p[0]);
        M.draw(1); shot("pick-breaks");
        btn(HB_BTN_HOME);
        CHECK(!ui_pick() && slot_of(LN(0), KIND_RH, 0)->p[0] == 0, "HOME: AMEN back");
        slot_type(LN(0), KIND_RH, 0, sv.type); *slot_of(LN(0), KIND_RH, 0) = sv;
        btn(HB_BTN_HOME);
    }
    {   /* FAVOURITES: SAVE stars a lane's sound; first, black key 1 */
        uint32_t u;
        btn(HB_BTN_ENV);
        mach_preset(lanes[0].snd, mach_preset_at(5)); drum_ctx(lanes[0].snd[D_DRUM]);
        enc(HB_ENC_PRESETS, 1);
        u = ui_pick();
        btn(HB_BTN_SAVE);
        CHECK(u == 6u && ui_pick() == 7u, "SAVE: the sound a favourite, FAVOURITES first (%u %u)", u, ui_pick());
        tap(BK[0]);
        CHECK(ui_pick() == 1u && mach_preset_of(lanes[0].snd[S_PRESET]) == mach_preset_at(5), "black key 1: FAVOURITES, it");
        M.draw(1); shot("pick-favourites");
        btn(HB_BTN_SAVE); btn(HB_BTN_EDIT);
        CHECK(!ui_pick(), "SAVE again, EDIT: no longer a favourite, closed");
        btn(HB_BTN_HOME);
    }

    if (fails) { printf("recess: %d failed\n", fails); return 1; }
    printf("recess: all passed\n");
    return 0;
}
