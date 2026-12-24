/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's screens and panel. All of the screen is ours (HB_F_SCREEN), and all keys and buttons (HB_F_PANEL; HOME
 * held 1.5 s still opens fm1-dock's picker). The controls do what the FM-1 prints on them:
 *
 *   buttons   HOME all tracks; SEQ the steps; EDIT rhythm and pitch modules; FX the FX chain; LFO modulation; ENV the
 *             voice; GLO settings (its last page: every control). Pressed again: the next page. The one you're in is
 *             lit. PLAY, REC; SAVE held saves; ARP is kept for an arpeggiator.
 *   encoders  SELECT the page; ALGORITHM the track; PRESETS what goes in the chosen place (a module, a modulator,
 *             EMPTY; in SEQ the view); KNOB 1-4 the four values in the row at the bottom of every page.
 *   keys      in SEQ the 16 white keys are the steps (off: empty, dim: a note, bright: playing; a tap turns one on or
 *             off, held with a knob turned it's edited) and OCT- / OCT+ the 16-step pages. The black keys pick what
 *             the page has: tracks (HOME, SEQ), slots (EDIT: rhythm on the first three, pitch on the second three;
 *             FX: the first four), modulators (LFO). Every other key plays; with REC on, every key plays and records.
 *   SEL held  the only shift; while held the screen lists what it does on that page.
 *   LFO held  + a knob: the modulator shown on LFO goes to that knob, as deep as it's turned (the screen says so).
 *
 * A step's note: solid = as written; the written note dim and the played one solid = changed; an outline = dropped;
 * small = added. Each frame is painted whole into fb (RGB565, byte-swapped as the panel takes it); only the 16-pixel
 * bands whose content changed go to the panel. */
#include "oss.h"
#include "oss_font.h"

#define SWAP565(r, g, b) ((uint16_t)(HB_RGB(r, g, b) >> 8 | HB_RGB(r, g, b) << 8))
/* the four shades, by role: what colour each is, the skin says (oss_skin.c, GLO > SKIN); here, GREEN's, as names */
#define C0 SWAP565(0x0F, 0x38, 0x0F)                    /* text, bars (GREEN: the darkest) */
#define C1 SWAP565(0x30, 0x62, 0x30)                    /* quiet text */
#define C2 SWAP565(0x8B, 0xAC, 0x0F)                    /* rules, empty */
#define C3 SWAP565(0x9B, 0xBC, 0x0F)                    /* the ground */

enum { S_HOME, S_SEQ, S_EDIT, S_FX, S_LFO, S_ENV, S_GLO, S_CHAIN };   /* (CHAIN: EDIT's first page, every slot) */
#ifdef RECESS
enum { GP_SETTINGS, GP_MIDI, GP_LINK, GP_KEY, GP_MIXER, GP_EFFECTS, GP_DELAY, GP_REVERB, GP_SHIMMER, GP_CHORUS, GP_THROWS,
       GP_RKEY, GP_STUTTER, GP_SKIN, GP_CONTROLS, GP_N };   /* GLO's pages (RECESS: the drum bus in the KEY's place, PUMP in SHIMMER's; its KEY) */
#else
enum { GP_SETTINGS, GP_MIDI, GP_LINK, GP_KEY, GP_MIXER, GP_EFFECTS, GP_DELAY, GP_REVERB, GP_SHIMMER, GP_CHORUS, GP_STUTTER,
       GP_SKIN, GP_CONTROLS, GP_N };   /* GLO's pages */
#endif
#ifdef RECESS
enum { HP_TRACKS, HP_PERFORM, HP_ORACLE, HP_SCENES, HP_SONG, HP_GENERATE, HP_DICE, HP_FREE, HP_N };   /* HOME's pages (RECESS: DICE) */
#else
enum { HP_TRACKS, HP_LANES, HP_PERFORM, HP_ORACLE, HP_SCENES, HP_SONG, HP_GENERATE, HP_SECTIONS, HP_DICE, HP_FREE, HP_N };   /* HOME's pages */
#endif
#ifdef RECESS
enum { SP_STEP, SP_MORE, SP_LOCKS, SP_TRACK, SP_VIEW, SP_N };            /* SEQ's pages: the selected step's, the track's, the view */
#else
enum { SP_STEP, SP_MORE, SP_TRIG, SP_LOCKS, SP_TRACK, SP_VIEW, SP_WRITE, SP_WNOTES, SP_WMORE, SP_N };   /* (TRIG: a step's condition
                                                         * and retrig; and WRITE's three) */
#endif
#ifdef RECESS
enum { KP_STEP, KP_MORE, KP_TRIG, KP_LANE, KP_N };                      /* (RECESS: TRIG, a step's condition and retrig) */
#else
enum { KP_STEP, KP_MORE, KP_LANE, KP_N };                               /* (the drum machine's: a lane's step, the lane) */
#endif
enum { KR_NONE, KR_PLAY, KR_STEP, KR_PICK, KR_PERF, KR_DRUM };   /* what a key held is doing (DRUM: a lane's hit) */
#ifdef RECESS                                           /* RECESS's screens and keys: recess/rcs_ui.inc, at this file's end */
static uint8_t rpads;                                   /* PADS: the white keys hit the lanes */
static void rcs_grid(void);
static int rcs_event(uint32_t ev, int32_t arg);
static int rcs_key_down(uint32_t k, uint32_t vel);
static int rcs_key_up(uint32_t k);
static uint32_t rcs_led(uint32_t k);
static void rcs_solo(void);
static uint32_t rcs_soon(uint32_t l);
static void rcs_set(uint32_t l, uint32_t m, uint32_t now);
static void rcs_knob(uint32_t k, int32_t arg);
static uint32_t rcs_maxlen(void);
static void rcs_patterns(void);
static void rcs_song(void);
static void rcs_save(void);
static void rcs_poll(void);
static const uint8_t *rcs_locked(uint32_t l, const uint8_t *own, uint8_t *b);
static void rcs_glo_bus(void);
static void rcs_glo_pump(void);
static void rcs_glo_later(void);
static void rcs_macros(void);
static void rcs_gen_page(void);
static void rcs_dice_page(void);
#endif
static uint32_t sec = S_HOME, page;                     /* the section, its page */
                                                        /* (sel: the track, with voice_value) */
static uint32_t e_slot, f_slot, mod_sel;               /* EDIT's slot (0-2 rhythm, 3-5 pitch), FX's (0-3), LFO's */
static uint32_t step_page, page_ms, cursor, zoom, rec_on;
static uint32_t note_ms, midi_said, glo_pick;            /* a step heard while its note turns; LOCAL OFF said once; GLO's set to load */
static uint8_t pv_note[17] = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                               0xFFu, 0xFFu, 0xFFu, 0xFFu}, pv_trk[17];   /* a step heard: on a white key (16: the knobs, PRESETS) */
static int32_t octave;
static uint8_t key_note[27], key_role[27], held_st[16];
static uint32_t held_steps, held_on, held_turned;      /* SEQ: white keys held (bits), which were on, a knob turned */
static uint32_t sel_held, sel_used, lfo_held, lfo_used, save_held, save_ms, save_done, arp_fill;
static uint32_t picking, pick_slot;                     /* SAVE held: your own slots, one picked: a sound's (ENV), a module's
                                                         * (its page), a chain's (CHAIN) */
enum { PKS_SOUND = 1, PKS_MODULE, PKS_CHAIN };
static uint32_t clr_held, clr_ms, clr_stage;            /* SEL + OCT- held: 1 s the steps, 2 s the track */
static uint32_t pl_btn, pl_ms, pl_keys;                 /* HOME, SEQ, EDIT, ENV or GLO held: which, since when; the keys
                                                         * pressed on its list (their let go: nothing) */
static uint8_t pl_on, pl_tap, pl_sec;                   /* its pages listed (pl_sec's: a black key lists another's); let go
                                                         * untouched: on a page (it was in already) */
static uint8_t clip_note, clip_vel, clip_gate, clip_has, last_note[NSEQ];
static uint16_t where_new;                              /* LFO's WHERE page, a route still to be made: where it'd go */
static uint8_t ros_r = 0xFFu, ros_src = 1u, ros_filter, where_on;   /* LFO's ROSTER: the chosen route (NROUTE: the NEW
                                                         * row), a new one's source, SEL + a black key's track (0: all),
                                                         * WHERE open over it (EDIT) */
static int8_t scope[NMOD][128];                         /* what each modulator played, the last 7 seconds (its top byte) */
static uint32_t scope_n, scope_ms;
static char toast_msg[48];
static uint32_t toast_until, dirty = 1u, last_paint;
static uint8_t led_now[14u + 27u];

/* the keys: F3 (0) .. G5 (26); which white (0-15) or black (0-10) key each is */
static const int8_t WHITE_OF[27] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6, 7, -1, 8, -1, 9, -1, 10, 11, -1, 12, -1, 13, 14, -1, 15};
static const int8_t BLACK_OF[27] = {-1, 0, -1, 1, -1, 2, -1, -1, 3, -1, 4, -1, -1, 5, -1, 6, -1, 7, -1, -1, 8, -1, 9, -1, -1, 10, -1};
static const uint8_t EDIT_BLACK[6] = {0, 1, 2, 5, 6, 7};   /* EDIT's slots: the two groups of three black keys */
static const uint8_t CHAIN_BLACK[10] = {0, 1, 2, 5, 6, 7, 3, 4, 8, 9};   /* CHAIN: and FX on the groups of two */
static uint32_t chain_pos;                              /* CHAIN: the slot chosen, 0-2 rhythm, 3-5 pitch, 6-9 FX */
static uint8_t via_chain;                               /* FX's pages opened from CHAIN: EDIT pages on, back to CHAIN */

static int track_has(uint32_t t, uint32_t fx)          /* the FX slot holding it, or -1 */
{
    uint32_t k;
    for (k = 0; k < NFX; k++) if (slot_of(t, KIND_FX, k)->type == fx) return (int)k;
    return -1;
}

static const char *by_name(uint32_t by) { return by == BY_KEY ? "KEY" : by ? slot_info(BY_KIND(by), BY_TYPE(by))->name : ""; }

/* ---- drawing ----
 * The screen is four colours, so it is kept at 2 bits a pixel (14 KB, not 115): a band of 16 rows is turned into
 * RGB565 only when it changed, as it goes to the display. */
static uint8_t fb[240 * 240 / 4];                       /* pixel i: bits 2 * (i & 3) of byte i / 4 */
static uint16_t line[240 * 4];                          /* a quarter band on its way out (four blits a band: RAM for the rest) */
static uint32_t band_hash[15];

static uint32_t cidx(uint16_t c) { return c == C0 ? 0u : c == C1 ? 1u : c == C2 ? 2u : 3u; }

static void box(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t j;
    uint32_t ci = cidx(c), full = ci * 0x55u;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > 240) w = 240 - x;
    if (y + h > 240) h = 240 - y;
    if (w <= 0 || h <= 0) return;
    for (j = 0; j < h; j++) {
        uint32_t i = (uint32_t)((y + j) * 240 + x), end = i + (uint32_t)w;
        for (; i < end && (i & 3u); i++) fb[i >> 2] = (uint8_t)((fb[i >> 2] & ~(3u << (2u * (i & 3u)))) | ci << (2u * (i & 3u)));
        for (; i + 4u <= end; i += 4u) fb[i >> 2] = (uint8_t)full;   /* four at once */
        for (; i < end; i++) fb[i >> 2] = (uint8_t)((fb[i >> 2] & ~(3u << (2u * (i & 3u)))) | ci << (2u * (i & 3u)));
    }
}

static void frame(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    box(x, y, w, 1, c); box(x, y + h - 1, w, 1, c); box(x, y, 1, h, c); box(x + w - 1, y, 1, h, c);
}

/* the texts, read a letter at a time: a packed one's bytes 128 + n (and past those, 96 + n - 128) are the words TXW +
 * TXO[n] (tools/pack_text.py) */
#include "oss_txw.inc"
typedef struct { const char *p, *w; } txr_t;           /* where in the text, where in a word of the table */
static txr_t tx_of(const char *s) { txr_t r; r.p = s; r.w = ""; return r; }
static char tx_get(txr_t *r)
{
    uint32_t c, k;
    if (*r->w) return *r->w++;
    c = (uint8_t)*r->p;
    if (!c) return 0;
    r->p++;
    k = c >= 128u ? c - 128u : c >= 96u ? c + 32u : 0xFFFFu;   /* (the word's number; a letter: none) */
    if (k + 1u > TX_N) return (char)c;                  /* (k >= TX_N, as the table is empty unpacked) */
    r->w = TXW + TXO[k % (TX_N ? TX_N : 1u)];
    return *r->w++;
}
static char tx_peek(txr_t r) { return tx_get(&r); }
static txr_t tx_line(txr_t r, char *line, uint32_t w)  /* the next line of at most w letters, cut at a space */
{
    txr_t a = r;
    uint32_t k = 0, cut = 0, j;
    char c;
    while (k < w && (c = tx_get(&a)) != 0) { line[k] = c; if (c == ' ') cut = k; k++; }
    if (k < w || !tx_peek(a)) cut = k;
    else if (!cut) cut = k;
    line[cut] = 0;
    for (j = 0; j < cut; j++) tx_get(&r);
    while (tx_peek(r) == ' ') tx_get(&r);
    return r;
}

static int32_t glyphs_at(int32_t x, int32_t y, const char *s, uint16_t fg, int32_t k, int32_t adv)   /* 5 x 7 at k x k */
{
    txr_t r = tx_of(s);
    char ch;
    for (; (ch = tx_get(&r)) != 0; x += adv) {
        const uint8_t *gl;
        int32_t i, j;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        if (ch < 32 || ch > 95) ch = '?';
        gl = OSS_FONT[ch - 32];
        for (j = 0; j < 7; j++)
            for (i = 0; i < 5; i++)
                if (gl[j] & (0x10u >> i))
                    box(x + i * k, y + j * k, k, k, fg);
    }
    return x;
}
static int32_t glyphs(int32_t x, int32_t y, const char *s, uint16_t fg, int32_t k) { return glyphs_at(x, y, s, fg, k, 6 * k); }
static int32_t say(int32_t x, int32_t y, const char *s, uint16_t fg) { return glyphs(x, y, s, fg, 1); }
static int32_t width(const char *s) { txr_t r = tx_of(s); int32_t n = 0; while (tx_get(&r)) n++; return n ? n * 6 - 1 : 0; }
static void say_r(int32_t xr, int32_t y, const char *s, uint16_t fg) { say(xr - width(s), y, s, fg); }

static char *cat(char *d, const char *s) { txr_t r = tx_of(s); while ((*d = tx_get(&r)) != 0) d++; return d; }
static char *catn(char *d, const char *s, const char *end)   /* cat, no further than end (its last byte: the 0) */
{
    txr_t r = tx_of(s);
    while (d < end && (*d = tx_get(&r)) != 0) d++;
    *d = 0;
    return d;
}
#define PK_WORDS 240u                                   /* (PICK's words: six lines of 38, and its "...") */
static char *num(char *d, uint32_t v, uint32_t digits)
{
    char t[10];
    uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v || n < digits);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}

#ifndef RECESS
static uint32_t mv_moving(void);
#endif
static void header(const char *left)
{
    char r[40], *p = r, cut[64];
    uint32_t i, last = 0, n = 0;
    box(0, 0, 240, 11, C0);
    r[0] = 0;
    if (rec_on) p = cat(p, "REC ");
#ifdef RECESS
    if (FILLING) p = cat(p, "FILL ");
    if (sec == S_HOME) {                                /* (HOME: the pattern; elsewhere the header is the page's) */
        p = num(cat(p, "PATTERN "), pat_cur + 1u, 0);
        if (pat_queued() < NPAT) p = num(cat(p, ">"), pat_queued() + 1u, 0);
        p = cat(p, " ");
    }
#else
    if (fill_on) p = cat(p, "FILL ");
#endif
    if (octave) { p = cat(p, octave > 0 ? "OCT +" : "OCT -"); p = num(p, (uint32_t)(octave > 0 ? octave : -octave), 0); p = cat(p, " "); }
#ifndef RECESS
    {                                                   /* MOVING: something changes by itself; STILL: all of it held; *: not saved */
        uint32_t m = mv_moving();
        if (m) p = cat(p, m & ~(uint32_t)mv_off ? "MOVING " : "STILL ");
        if (seq_unsaved(H->ms())) p = cat(p, "* ");
    }
#endif
    cat(p, running ? "PLAY" : "STOP");
    say_r(236, 2, r, C3);
    for (n = 0; left[n] && n + 1u < sizeof cut; n++) { cut[n] = left[n]; if (n >= 2u && left[n - 2u] == ' ' && left[n - 1u] == '>' && left[n] == ' ') last = n - 2u; }
    cut[n] = 0;
    if (width(cut) + width(r) + 10 > 236 && last) {     /* (too long: the part before the last " > " shorter, the page's name whole) */
        while (last > 0u && (width(cut) + width(r) + 10 > 236 || cut[last - 1u] == ' ')) {   /* (and no space left before it) */
            for (i = last - 1u; cut[i]; i++) cut[i] = cut[i + 1u];
            last--;
        }
    }
    say(4, 2, cut, C3);
}

static void footer(const char *const *items, uint32_t n)   /* pairs: a button's printed name, what it does */
{
    uint32_t i;
    int32_t x = 3;
    box(0, 229, 240, 11, C0);
    if (toast_msg[0] && last_paint < toast_until) { say(4, 231, toast_msg, C3); return; }
    for (i = 0; i + 1u < n; i += 2u) {
        int32_t bw = width(items[i]) + 4;
        box(x, 230, bw, 9, C3);
        say(x + 2, 231, items[i], C0);
        x = say(x + bw + 3, 231, items[i + 1u], C3) + 5;
    }
}

static void toast(const char *s)
{
    char *p = toast_msg;
    while (*s && p < toast_msg + sizeof toast_msg - 1) *p++ = *s++;
    *p = 0;
    toast_until = H->ms() + 1500u;
    dirty = 1u;
}


static void pagedots(int32_t y, uint32_t n, uint32_t cur)
{
    uint32_t i;
    int32_t x = 236 - (int32_t)n * 8;
    if (n < 2u) return;
    for (i = 0; i < n; i++) { if (i == cur) box(x + (int32_t)i * 8, y, 6, 6, C0); else frame(x + (int32_t)i * 8, y, 6, 6, C1); }
}

static void bars(uint32_t t, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t start, uint32_t span, int marks)
{
    uint32_t s, lo = 127u, hi = 0u, len = track_len(t);
    int32_t base = y + h - 1;
    for (s = 0; s < len; s++) {                         /* the pitches the track uses */
        const disp_t *d = &disp[t][s];
        if (d->kind == K_NONE) continue;
        if (d->written <= 127u) { if (d->written < lo) lo = d->written; if (d->written > hi) hi = d->written; }
        if (d->played <= 127u) { if (d->played < lo) lo = d->played; if (d->played > hi) hi = d->played; }
    }
    if (lo > hi) { lo = 48u; hi = 60u; }
    if (lo > 2u) lo -= 2u; else lo = 0;
    if (hi - lo < 12u) hi = lo + 12u;
    for (s = 0; s < span; s++) {
        uint32_t st = start + s;
        const disp_t *d = &disp[t][st % MAXSTEP];
        int32_t cx = x + (int32_t)(s * (uint32_t)w / span), cw = x + (int32_t)((s + 1u) * (uint32_t)w / span) - cx;
        int32_t bw = cw > 3 ? cw - 2 : cw > 1 ? cw - 1 : 1, hw, hp;
        if (st >= len) { if (cw > 2) box(cx + bw / 2, base, 1, 1, C2); continue; }
        if (st % 4u == 0u && cw > 4) box(cx - 1, y, 1, h, C2);
        hw = d->written <= 127u ? 2 + (int32_t)((d->written - lo) * (uint32_t)(h - 3) / (hi - lo + 1u)) : 0;
        hp = d->played <= 127u ? 2 + (int32_t)((d->played - lo) * (uint32_t)(h - 3) / (hi - lo + 1u)) : 0;
        switch (d->kind) {
        case K_WRITTEN: box(cx, base - hp + 1, bw, hp, C0); break;
        case K_CHANGED:
            box(cx, base - hp + 1, bw, hp, C0);
            if (bw > 2) box(cx + 1, base - hw + 1, bw - 2, 2, hw <= hp ? C3 : C1);
            break;
        case K_DROPPED: if (bw > 2) frame(cx, base - hw + 1, bw, hw, C1); else box(cx, base, bw, 1, C1); break;
        case K_ADDED: box(cx + bw / 4, base - hp + 1, bw - bw / 2 > 0 ? bw - bw / 2 : 1, hp, C0); break;
        default: if (cw > 2) box(cx + bw / 2, base, 1, 1, C1); break;
        }
        if (marks && running && pos[t] == st) box(cx, base + 2, bw, 2, C0);
    }
}

static void now_line(uint32_t t, int32_t xr, int32_t y, uint16_t c)
{
    char b[40], n1[5], n2[5], *p = b;
    const disp_t *d = &disp[t][pos[t] % MAXSTEP];
    if (!running) return;
    p = num(p, pos[t] + 1u, 0);
    p = cat(p, ": ");
    switch (d->kind) {
    case K_NONE: cat(p, "REST"); say_r(xr, y, b, c); return;
    case K_ADDED: p = cat(p, note_name(d->played, n2)); p = cat(p, " ADDED"); break;
    case K_DROPPED: p = cat(p, note_name(d->written, n1)); p = cat(p, " DROPPED"); break;
    case K_CHANGED: p = cat(p, note_name(d->written, n1)); p = cat(p, " > "); p = cat(p, note_name(d->played, n2)); break;
    default: p = cat(p, note_name(d->played, n1)); break;
    }
    if (d->by && d->kind != K_WRITTEN) { p = cat(p, " BY "); cat(p, by_name(d->by)); }
    say_r(xr, y, b, c);
}

static int32_t say_wrap(int32_t x, int32_t y, const char *s, uint16_t fg, uint32_t w)
{
    txr_t r = tx_of(s);
    while (tx_peek(r)) {
        char line[44];
        r = tx_line(r, line, w < 43u ? w : 43u);
        say(x, y, line, fg);
        y += 10;
    }
    return y;
}

static uint32_t main_knobs_at(uint32_t t, slot_t **sl, uint32_t *kinds, uint32_t *idxs, uint32_t *n)
{
    uint32_t kind, i;
    *n = 0;
    for (kind = 0; kind < 3u && *n < 4u; kind++)
        for (i = 0; i < stack_used(t, kind) && *n < 4u; i++) {
            slot_t *s = slot_of(t, kind, i);
            if (!slot_info(kind, s->type)->np) continue;
            sl[*n] = s; kinds[*n] = kind; if (idxs) idxs[*n] = i; (*n)++;
        }
    return *n;
}

static void trace(uint32_t m, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)   /* the last 7 s */
{
    int32_t i, prev = -1, bip = (int32_t)mod_bip(m);
    for (i = 0; i < w; i++) {
        uint32_t k = (scope_n + (uint32_t)i * 128u / (uint32_t)w) % 128u;   /* oldest first */
        int32_t v = (int32_t)scope[m][k] * 258, yy;
        yy = bip ? y + h / 2 - v * (h / 2 - 1) / 32767 : y + h - 1 - (v < 0 ? 0 : v) * (h - 1) / 32767;
        if (prev < 0) prev = yy;
        box(x + i, yy < prev ? yy : prev, 1, (yy < prev ? prev - yy : yy - prev) + 1, c);
        prev = yy;
    }
}

static void amount_str(char *b, int32_t a)
{
    if (a > 0) b = cat(b, "+"); else if (a < 0) b = cat(b, "-");
    cat(num(b, (uint32_t)(a < 0 ? -a : a), 0), "%");
}

/* the skin: each shade's colour, row by row (a gradient), the ground flashed on the beat (PULSE); a skin's swatch
 * (GLO > SKIN) is a zone drawn in that skin's own colours */
static uint8_t skin, pulse;                              /* kept in the module's settings record, not the set */
static uint32_t flash, flash_shown = 0xFFFFFFFFu, skin_shown = 0xFFFFFFFFu;   /* the ground's flash (0..256) */
typedef struct { int16_t x, y, w, h; uint8_t s; } zone_t;
static zone_t zone[NSKIN];
static uint32_t nzone;
static void row_shades(uint32_t s, uint32_t y, uint32_t h, uint32_t f, uint16_t *p)
{
    uint32_t r;
    for (r = 0; r < 4u; r++) p[r] = skin_shade(s, r, y, h, f);
}

static void flush(uint32_t all)
{
    uint32_t b, i, y, x, z;
    uint16_t sh[4], zs[4];
    int flat = !SKINS[skin % NSKIN].grad;
    if (skin != skin_shown || flash != flash_shown) { all = 1u; skin_shown = skin; flash_shown = flash; }   /* (every band) */
    if (flat) row_shades(skin, 0, 240u, flash, sh);
    for (b = 0; b < 15u; b++) {
        uint32_t h = 2166136261u;
        const uint8_t *p = fb + b * 16u * 240u / 4u;
        for (i = 0; i < 16u * 240u / 4u; i++) h = (h ^ p[i]) * 16777619u;
        if (!all && h == band_hash[b]) continue;
        band_hash[b] = h;
        for (y = 0; y < 16u; y++) {
            int32_t yy = (int32_t)(b * 16u + y);
            const uint8_t *q = p + y * 60u;
            uint16_t *o = line + (y & 3u) * 240u;
            if (!flat) row_shades(skin, (uint32_t)yy, 240u, flash, sh);
            for (x = 0; x < 240u; x++) o[x] = sh[(q[x >> 2] >> (2u * (x & 3u))) & 3u];
            for (z = 0; z < nzone; z++) {
                const zone_t *zn = &zone[z];
                if (yy < zn->y || yy >= zn->y + zn->h) continue;
                row_shades(zn->s, (uint32_t)(yy - zn->y), (uint32_t)zn->h, 0, zs);
                for (x = (uint32_t)zn->x; x < (uint32_t)(zn->x + zn->w); x++) o[x] = zs[(q[x >> 2] >> (2u * (x & 3u))) & 3u];
            }
            if ((y & 3u) == 3u) H->blit(0, (int32_t)(b * 16u + y - 3u), 240, 4, line);
        }
        midi_flush();                                   /* (a dock without midi_out: what render queued, between bands) */
    }
}

static uint32_t sel;
static uint32_t lane;                                   /* the drum machine's lane chosen (SEQ: PRESETS; elsewhere: its key) */
#ifdef RECESS
static int on_kit(void) { return 1; }                   /* (RECESS: always the drum machine: the synth tracks' paths gone) */
#else
static int on_kit(void) { return sel == kit_track(); }
#endif
static void play_key(uint32_t t, uint32_t key, uint32_t vel);
static void choose_track(uint32_t t);
static void pv_off(uint32_t i);
static int env_is_morph(void);
static uint32_t ed(void) { return on_kit() ? NTRACK + lane % NLANE : sel; }   /* what SEQ, EDIT, FX, ENV show: the track, or the lane */
uint32_t ui_edit(void) { return ed(); }
#ifdef RECESS
static int key_here(void) { return !on_kit(); }
static uint32_t key_trk(void) { return ed() % NTRACK; }
#else
static int key_here(void) { return !on_kit() || LANE_SYNTH(lane); }   /* (a synth lane: the LANES track's KEY) */
static uint32_t key_trk(void) { return on_kit() ? kit_track() % NTRACK : ed() % NTRACK; }
#endif
#ifdef RECESS
static const char *drum_of(uint32_t l, char *b) { return lane_label(l, b); }   /* (its sound's name: TIGHT HAT, or the drum's) */
static void lane_ctx(void) { drum_ctx(lanes[lane % NLANE].snd[D_DRUM]); }   /* (the knobs named as the lane on show has them) */
#else
static char *preset_label(uint32_t pv, char *b);
static const char *drum_of(uint32_t l, char *b)         /* a lane's sound: its drum; a synth lane's, its sound's name or engine */
{
    const uint8_t *s = lanes[l % NLANE].snd;
    if (s[S_ENGINE] == E_DRUMS) return sound_value(E_DRUMS, D_DRUM, s[D_DRUM], b);
    b[0] = 0;
    if (s[S_PRESET]) preset_label(s[S_PRESET], b);
    if (!b[0]) sound_value(s[S_ENGINE] % E_N, S_ENGINE, s[S_ENGINE] % E_N, b);
    return b;
}
#endif
static char *who(char *p)                               /* "TRACK 3", or "LANE 2 SNARE" */
{
    char b[16];
    if (!on_kit()) return num(cat(p, "TRACK "), sel + 1u, 0);
    p = num(cat(p, "LANE "), lane + 1u, 0);
    return cat(cat(p, " "), drum_of(lane, b));
}
static void choose_lane(uint32_t l)
{
    l %= NLANE;
    if (l != lane) { lane = l; held_steps = 0; }
    kit_pic = (uint8_t)l;                               /* (its modules' pictures are kept from now) */
    dirty = 1u;
}

static char *preset_label(uint32_t pv, char *b)         /* a sound's PRESET: "HALO", or one of yours, "BOWL 7" */
{
    if (pv >= 64u && pv < 64u + NMINE) {
        uint32_t f = mine_from(pv - 64u);
        return num(cat(cat(b, f ? sound_preset_name(f - 1u) : "MINE"), " "), pv - 64u + 1u, 0);
    }
    if (preset_idx(pv) < NPRESET_MAX) return cat(b, sound_preset_name(preset_idx(pv)));
    return cat(b, "");
}
#ifdef RECESS
static uint32_t env_engine(void) { uint32_t e = TR(ed())->snd[S_ENGINE]; return on_kit() ? E_DRUMS : e < E_N ? e : E_ANALOG; }
#else
static uint32_t env_engine(void) { uint32_t e = TR(ed())->snd[S_ENGINE]; return e < E_N ? e : E_ANALOG; }   /* (a lane: DRUMS, or its synth's) */
#endif
static const spage_t *env_page(uint32_t *n)
{
    const spage_t *pg;
#ifndef RECESS
    if (on_kit() && LANE_SYNTH(lane)) {                 /* a synth lane: its engine's pages, no MORPH (a lane has no OTHER) */
        pg = sound_pages(env_engine(), n);
        if (*n > 1u && pg[*n - 1u].pic == PIC_MORPH) *n -= 1u;
    } else
#endif
    pg = on_kit() ? lane_pages(n) : sound_pages(env_engine(), n);
#ifdef RECESS
    if (on_kit()) {                                     /* (KICK's and SNARE's page 4: its text by the MODEL on it) */
        static spage_t own;
        const char *a = mach_about(lanes[lane % NLANE].snd, page < *n ? page : 0u);
        if (a) { own = pg[page < *n ? page : 0u]; own.about = a; return &own; }
    }
#endif
    return &pg[page < *n ? page : 0u];
}

/* ---- small things ---- */
static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static uint32_t wrap(int32_t v, uint32_t n) { int32_t m = (int32_t)n; return (uint32_t)(((v % m) + m) % m); }
static uint32_t ntr(void) { return set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks; }
static const char *link_name(uint32_t kind, const slot_t *s) { return kind == KIND_RH ? RLINK_NAME[s->link % L_RN] : PLINK_NAME[s->link % L_PN]; }
static void fmt_slot(uint32_t kind, const slot_t *s, uint32_t i, char *b) { fmt_value(slot_info(kind, s->type), i, slot_get(s, kind, i), b); }
static uint32_t main_p(uint32_t kind, const slot_t *s) { return kind == KIND_PI && s->type == P_STEPS ? 1u : 0u; }   /* its BASE */
static void main_knobs(uint32_t t, slot_t **sl, uint32_t *kinds, uint32_t *n) { main_knobs_at(t, sl, kinds, 0, n); }   /* the first 4 modules with knobs */
static const char *const KIND_LABEL[3] = {"RHYTHM", "PITCH", "FX"};
static const char *const VIEW_NAME[VIEW_N] = {"LIST", "GRID", "BARS", "ROLL"};

static void sentence(uint32_t t, char *b, uint32_t room)   /* "EUCLID XOR RANDOM + RANDOM > CHANCE" */
{
    uint32_t kind, i;
    char tmp[160], *p = tmp;
    *p = 0;
    if (t == kit_track()) {                             /* the drum machine */
        p = cat(cat(tmp, "LANES: "), kit_name(set.spare[1]));
        if ((uint32_t)(p - tmp) > room) { tmp[room - 2u] = '.'; tmp[room - 1u] = '.'; tmp[room] = 0; }
        cat(b, tmp);
        return;
    }
    for (kind = 0; kind < 3u; kind++)
        for (i = 0; i < stack_size(kind); i++) {
            const slot_t *s = slot_of(t, kind, i);
            if (!s->type) continue;
            if (kind == KIND_FX) p = cat(p, " > ");
            else if (slot_before(t, kind, i) >= 0) { p = cat(p, " "); p = cat(p, link_name(kind, s)); p = cat(p, " "); }
            else if (kind == KIND_PI && p != tmp) p = cat(p, " + ");
            p = cat(p, slot_info(kind, s->type)->name);
        }
    if ((uint32_t)(p - tmp) > room) { tmp[room - 2u] = '.'; tmp[room - 1u] = '.'; tmp[room] = 0; }
    cat(b, tmp);
}

/* the window of steps shown: the chosen track's page of 16 (or its zoom), the others' playhead */
static uint32_t win_start(uint32_t t, uint32_t span)
{
    uint32_t len = track_len(t), at = t == ed() ? step_page * 16u : running ? pos[t] : 0u;
    if (span >= len) return 0;
    return at / span * span;
}
static uint32_t note_span(void) { return set.view == VIEW_BARS || set.view == VIEW_ROLL ? (16u << zoom) : 16u; }

static int32_t route_amount(uint32_t d)                 /* the modulator shown, to d: its amount (0: none) */
{
    uint32_t r;
    for (r = 0; r < NROUTE; r++) if (d && routes[r].src == mod_sel + 1u && routes[r].dest == d) return routes[r].amount;
    return 0;
}

/* ---- the chosen slot (EDIT, FX) and its pages ---- */
enum { PG_KNOBS, PG_LINK, PG_WHEN, PG_HOW, PG_EMPTY, PG_FEEL };
/* the shared knobs every module of a kind has: rhythm FEEL, pitch REGISTER, FX REACH */
static const char *const XPAGE[3] = {"FEEL", "REGISTER", "REACH"};
static const char *const XNAME[3][4] = {{"VELOCITY", "LENGTH", "NUDGE", "CHANCE"}, {"OCTAVE", "RANGE", "HOLD", ""}, {"AMOUNT", "STEPS", "", ""}};
static const char *const XABOUT[3] = {
    "HOW ITS HITS PLAY: LOUDER OR SOFTER, LONGER OR SHORTER THAN WRITTEN, A LITTLE LATE, AND HOW OFTEN THEY COUNT",
    "WHERE ITS NOTES SIT: OCTAVES UP OR DOWN, FOLDED INTO A RANGE OF OCTAVES (ALL: AS THEY COME), ONE NOTE HELD FOR SEVERAL HITS",
    "WHICH NOTES IT TOUCHES: AMOUNT, THE CHANCE IT ACTS ON EACH; STEPS, WHERE IN THE PASS (ODD: STEPS 1, 3, 5...)",
};
static const char *const LEN_NAME[LEN_N] = {"AS IS", "25%", "50%", "75%", "150%", "200%", "300%", "400%"};
static const char *const FS_NAME[FS_N] = {"ALL", "BEATS", "OFFBEATS", "ODD", "EVEN", "EARLY", "LATE", "LAST BEAT"};
static int keystage(void);
static void chosen(uint32_t *kind, uint32_t *idx)
{
    if (sec == S_CHAIN) {
        uint32_t c = chain_pos % NSLOT;
        *kind = c < NRH ? KIND_RH : c < NRH + NPI ? KIND_PI : KIND_FX;
        *idx = c < NRH ? c : c < NRH + NPI ? c - NRH : c - NRH - NPI;
        return;
    }
    if (sec == S_FX) { *kind = KIND_FX; *idx = f_slot % NFX; }
    else { *kind = e_slot < NRH ? KIND_RH : KIND_PI; *idx = e_slot < NRH ? e_slot : (e_slot - NRH) % NPI; }
}
static uint32_t slot_pages(uint32_t p, uint32_t *what, uint32_t *kpage)   /* how many; what page p is */
{
    uint32_t kind, idx, np, kp, link, when;
    const slot_t *s;
    chosen(&kind, &idx);
    s = slot_of(ed(), kind, idx);
    *kpage = 0;
    if (!s->type) { *what = PG_EMPTY; return 1u; }
    np = slot_info(kind, s->type)->np;
    kp = np ? (np + 3u) / 4u : 1u;
    link = kind != KIND_FX && slot_before(ed(), kind, idx) >= 0;
    when = kind == KIND_FX;
    if (p < kp) { *what = PG_KNOBS; *kpage = p; }
    else if (p == kp) *what = PG_FEEL;
    else if (link && p == kp + 1u) *what = PG_LINK;
    else if (when && p == kp + 1u + link) *what = PG_WHEN;
    else *what = PG_HOW;
    return kp + 1u + link + when + 1u;
}
static char *sgn(char *b, int32_t v) { if (v > 0) *b++ = '+'; else if (v < 0) { *b++ = '-'; v = -v; } return num(b, (uint32_t)v, 0); }
static void xtra_fmt(uint32_t kind, const uint8_t *x, uint32_t k, char *b)
{
    b[0] = 0;
    if (kind == KIND_RH) {
        if (k == 0u) sgn(b, (int8_t)x[XR_VELO]);
        else if (k == 1u) cat(b, LEN_NAME[x[XR_LENGTH] % LEN_N]);
        else if (k == 2u) cat(num(b, (uint32_t)x[XR_NUDGE] * 100u / 48u, 0), "%");
        else cat(num(b, 100u - (x[XR_MISS] > 100u ? 100u : x[XR_MISS]), 0), "%");
    } else if (kind == KIND_PI) {
        if (k == 0u) sgn(b, (int8_t)x[XP_OCTAVE]);
        else if (k == 1u) { if (x[XP_RANGE]) num(b, x[XP_RANGE], 0); else cat(b, "ALL"); }
        else if (k == 2u) { if (x[XP_HOLD]) num(b, x[XP_HOLD] + 1u, 0); else cat(b, "OFF"); }
    } else {
        if (k == 0u) cat(num(b, 100u - (x[XF_SKIP] > 100u ? 100u : x[XF_SKIP]), 0), "%");
        else if (k == 1u) cat(b, FS_NAME[x[XF_STEPS] % FS_N]);
    }
}
static void xtra_turn(uint32_t kind, uint8_t *x, uint32_t k, int32_t arg)
{
    if (kind == KIND_RH) {
        if (k == 0u) x[XR_VELO] = (uint8_t)(int8_t)clampi((int8_t)x[XR_VELO] + arg, -64, 63);
        else if (k == 1u) x[XR_LENGTH] = (uint8_t)clampi((int32_t)(x[XR_LENGTH] % LEN_N) + arg, 0, LEN_N - 1);
        else if (k == 2u) x[XR_NUDGE] = (uint8_t)clampi((int32_t)x[XR_NUDGE] + arg, 0, 24);
        else x[XR_MISS] = (uint8_t)(100 - clampi(100 - (int32_t)x[XR_MISS] + arg, 0, 100));
    } else if (kind == KIND_PI) {
        if (k == 0u) x[XP_OCTAVE] = (uint8_t)(int8_t)clampi((int8_t)x[XP_OCTAVE] + arg, -3, 3);
        else if (k == 1u) x[XP_RANGE] = (uint8_t)clampi((int32_t)x[XP_RANGE] + arg, 0, 4);
        else if (k == 2u) x[XP_HOLD] = (uint8_t)clampi((int32_t)x[XP_HOLD] + arg, 0, 15);
    } else {
        if (k == 0u) x[XF_SKIP] = (uint8_t)(100 - clampi(100 - (int32_t)x[XF_SKIP] + arg, 0, 100));
        else if (k == 1u) x[XF_STEPS] = (uint8_t)clampi((int32_t)(x[XF_STEPS] % FS_N) + arg, 0, FS_N - 1);
    }
}
static uint32_t npages(void)
{
    uint32_t w, k;
    switch (sec) {
    case S_SEQ: return on_kit() ? KP_N : SP_N;
    case S_EDIT: case S_FX: return keystage() ? 1u : slot_pages(0, &w, &k);
    case S_CHAIN: return 1u;
    case S_LFO: return mods[mod_sel].type == M_STEP ? 6u : 2u;   /* (the ROSTER, the modulator, STEP's values) */
    case S_ENV: { uint32_t n; env_page(&n); return n; }
    case S_GLO: return GP_N;
    default: return HP_N;
    }
}

/* the pages by name: the strip under the header, and the list a section's button held shows */
#ifdef RECESS
static const char *const HOME_PG[HP_N] = {"GRID", "PERFORM", "PATTERNS", "SCENES", "SONG", "GENERATE", "DICE", "MACROS"};
static const char *const GLO_PG[GP_N] = {"SETTINGS", "MIDI", "LINK", "BUS", "MIXER", "EFFECTS", "DELAY", "REVERB", "PUMP", "CHORUS",
                                         "THROWS", "KEY", "STUTTER", "SKIN", "CONTROLS"};
static const char *const KIT_PG[KP_N] = {"STEP", "STEP MORE", "TRIG", "LANE"};
#else
static const char *const HOME_PG[HP_N] = {"TRACKS", "LANES", "PERFORM", "ORACLE", "SCENES", "SONG", "GENERATE", "SECTIONS", "DICE", "MOVING"};
static const char *const GLO_PG[GP_N] = {"SETTINGS", "MIDI", "LINK", "THE KEY", "MIXER", "EFFECTS", "DELAY", "REVERB", "SHIMMER", "CHORUS",
                                         "STUTTER", "SKIN", "CONTROLS"};
static const char *const KIT_PG[KP_N] = {"STEP", "STEP MORE", "LANE"};
#endif
#ifdef RECESS
static const char *const SEQ_PG[SP_N] = {"STEP", "STEP MORE", "LOCKS", "TRACK", "VIEW"};
#else
static const char *const SEQ_PG[SP_N] = {"STEP", "STEP MORE", "TRIG", "LOCKS", "TRACK", "VIEW", "WRITE", "WRITE NOTES", "WRITE MORE"};
#endif
static const char *page_name(uint32_t i, char *b)      /* the section's page i (b: room for 12, if it's made) */
{
    switch (sec) {
    case S_SEQ: return on_kit() ? KIT_PG[i % KP_N] : SEQ_PG[i % SP_N];
    case S_EDIT: case S_FX: {
        uint32_t what, kp, w1, k1, kind, idx;
        slot_pages(i, &what, &kp);
        if (what == PG_KNOBS) {
            slot_pages(1, &w1, &k1);
            if (w1 != PG_KNOBS) return "KNOBS";
            num(cat(b, "KNOBS "), kp + 1u, 0);
            return b;
        }
        chosen(&kind, &idx);
        return what == PG_FEEL ? XPAGE[kind % 3u] : what == PG_LINK ? "LINK" : what == PG_WHEN ? "WHEN" : what == PG_HOW ? "HOW" : "EMPTY";
    }
    case S_ENV: {
        uint32_t n, p0 = page;
        const char *nm;
        page = i; nm = env_page(&n)->name; page = p0;
        return nm;
    }
    case S_GLO: return GLO_PG[i % GP_N];
    case S_HOME: return HOME_PG[i % HP_N];
    case S_LFO: {
        char *p;
        if (i < 2u) return i ? "KNOBS" : "ROSTER";
        p = num(cat(b, "STEPS "), (i - 2u) * 4u + 1u, 0); p = cat(p, "-"); num(p, (i - 2u) * 4u + 4u, 0);
        return b;
    }
    default: return "";
    }
}
static void pagestrip(void)                            /* under the header: this page's name, the next one's, where in how many */
{
    uint32_t n = npages(), cur = page < n ? page : 0u;
    char b[16], c[16], *p;
    const char *nm = page_name(cur, b);
    int32_t x = 4, w = width(nm) + 6;
    box(0, 12, 240, 13, C3);
    box(x, 13, w, 11, C0);
    say(x + 3, 15, nm, C3);
    if (n > 1u) {
        x = say(x + w + 6, 15, "NEXT", C1) + 6;
        say(x, 15, page_name((cur + 1u) % n, c), C1);
        p = num(b, cur + 1u, 0); p = cat(p, " OF "); num(p, n, 0);
        say_r(236, 15, b, C1);
    }
    box(0, 24, 240, 1, C2);
}

/* where a knob on this page goes, for LFO + knob and the modulated marks (0: nowhere) */
static uint16_t knob_dest(uint32_t k)
{
    switch (sec) {
    case S_HOME: {
        slot_t *sl[4];
        uint32_t kinds[4], idxs[4], n;
#ifdef RECESS
        return 0;                                       /* (the grid's knobs: the lane's own, not modulated) */
#endif
        if (page != HP_TRACKS) return 0;
        main_knobs_at(ed(), sl, kinds, idxs, &n);
        return k < n ? dest_slot(ed(), slot_index(kinds[k], idxs[k]), main_p(kinds[k], sl[k])) : 0;
    }
    case S_SEQ: return page == (on_kit() ? (uint32_t)KP_LANE : (uint32_t)SP_TRACK) && k != 2u ? (uint16_t)(0x2000u | ed() << 4 | (k == 3u ? 2u : k)) : 0;
    case S_CHAIN: {
        uint32_t kind, idx;
        chosen(&kind, &idx);
        return k < slot_info(kind, slot_of(ed(), kind, idx)->type)->np ? dest_slot(ed(), slot_index(kind, idx), k) : 0;
    }
    case S_EDIT: case S_FX: {
        uint32_t kind, idx, what, kp, si;
        const slot_t *s;
        if (keystage()) return 0;
        chosen(&kind, &idx);
        slot_pages(page, &what, &kp);
        s = slot_of(ed(), kind, idx);
        si = slot_index(kind, idx);
        if (what == PG_KNOBS) return kp * 4u + k < slot_info(kind, s->type)->np ? dest_slot(ed(), si, kp * 4u + k) : 0;
        if (what == PG_LINK) return k == 0u ? dest_slot(ed(), si, DP_LINK) : k == 2u ? dest_slot(ed(), si, DP_AMOUNT) : 0;
        if (what == PG_WHEN) return k < 3u ? dest_slot(ed(), si, DP_WHEN + k) : 0;
        return 0;
    }
    case S_LFO: return page == 1u && k < MOD_INFO[mods[mod_sel].type].np ? (uint16_t)(0x5000u | mod_sel << 4 | k) : 0;
    case S_ENV: { uint32_t n; const spage_t *pg = env_page(&n); return pg->p[k & 3u] < NS ? (uint16_t)(0x4000u | ed() << 6 | pg->p[k & 3u]) : 0; }
    case S_GLO: return page == 0u && (k == 0u || k == 3u) ? (uint16_t)(k == 0u ? 0x3000u : 0x3001u) : 0;
    default: return 0;
    }
}

/* the four knobs' values, in a row at the bottom, in their order: a name above, the value big. A long value may use
 * the empty columns after it; if it can't fit big it's drawn small, never cut and never into its neighbour. A
 * modulated knob: its name inverted, and under the value a bar: the tick where it's set, the block where it plays.
 * With LFO held, each name gives way to how deep the modulator shown goes there. */
static uint32_t knob_mark;                              /* (knobs whose names show inverted: ENV, a held step's locks; bit 31:
                                                         * that mode, the routes' marks left out) */
static void knob_row(int32_t y, const char *const *names, const char *const *values)
{
    uint32_t i, j;
    for (i = 0; i < 4u; i++) box(4 + (int32_t)i * 59, y, 55, 1, C2);
    for (i = 0; i < 4u; i++) {
        int32_t x = 4 + (int32_t)i * 59, room = 55, n = 0, sp = 0, lo, hi;
        const char *v = values[i];
        uint16_t d;
        if (!names[i] || !names[i][0]) continue;
        for (j = i + 1u; j < 4u && (!names[j] || !names[j][0]); j++) room += 59;
        while (v[n]) { if (v[n] == ' ') sp = 1; n++; }
        d = knob_dest(i);
        if (lfo_held) {
            char a[8];
            int32_t amt = route_amount(d);
            if (!d) say(x, y + 4, "-", C2);
            else if (amt) { amount_str(a, amt); box(x - 1, y + 3, width(a) + 2, 9, C0); say(x, y + 4, a, C3); }
            else say(x, y + 4, "NONE", C1);
        } else if (knob_mark >> i & 1u) {               /* (locked for the step held) */
            box(x - 1, y + 3, width(names[i]) + 2, 9, C0);
            say(x, y + 4, names[i], C3);
        } else if (!(knob_mark >> 31) && d && dest_routes(d) && dest_range(d, &lo, &hi) && hi > lo) {
            int32_t sx = x + (dest_set(d) - lo) * 54 / (hi - lo), lx = x + (dest_live(d) - lo) * 54 / (hi - lo);
            box(x - 1, y + 3, width(names[i]) + 2, 9, C1);
            say(x, y + 4, names[i], C3);
            for (j = 0; j < 55u; j += 2u) box(x + (int32_t)j, y + 31, 1, 1, C1);   /* its whole range, dotted */
            box(sx < lx ? sx : lx, y + 30, (sx < lx ? lx - sx : sx - lx) + 1, 3, C1);   /* how far the routes take it */
            box(sx, y + 29, 1, 5, C1);                  /* where it's set */
            box(lx - 1, y + 29, 3, 5, C0);              /* where it plays */
        } else say(x, y + 4, names[i], C1);
        if (n * 12 - 2 <= room) glyphs(x, y + 14, v, C0, 2);
        else if (n * 11 - 1 <= room - 4 && !sp) glyphs_at(x, y + 14, v, C0, 2, 11);   /* (a pixel closer, if it stays clear of the next) */
        else {                                          /* (small: on two lines at its spaces, else cut) */
            char cut[2][16];
            int32_t m = (room + 1) / 6, ln = 0, k = 0;
            uint32_t at = 0;
            cut[0][0] = cut[1][0] = 0;
            while (v[at] && ln < 2) {
                uint32_t e = at;
                while (v[e] && v[e] != ' ') e++;
                if (k && k + 1 + (int32_t)(e - at) > m) { cut[ln][k] = 0; ln++; k = 0; if (ln >= 2) break; }
                if (k) cut[ln][k++] = ' ';
                for (; at < e && k < m && k < 15; at++) cut[ln][k++] = v[at];
                at = e;
                while (v[at] == ' ') at++;
            }
            if (ln < 2) cut[ln][k] = 0;
            if (cut[1][0]) { say(x, y + 13, cut[0], C0); say(x, y + 23, cut[1], C0); }
            else say(x, y + 18, cut[0], C0);
        }
    }
}
#define KNOB_Y 194

/* ---- HOME: every track ---- */
/* ---- HOME > SCENES, HOME > SONG ---- */
static void paint_scenes(void)
{
#ifdef RECESS
    static const char *const F[] = {"BLACK KEYS", "SCENE", "SEL+KEY", "KEEP IT HERE"};
    static const char *const N[4] = {"SCENE A", "SCENE B", "FADE", ""};
#else
    static const char *const F[] = {"BLACK KEYS", "SECTION", "SEL+KEY", "KEEP HERE"};
    static const char *const N[4] = {"FADE FROM", "FADE TO", "FADE", ""};
#endif
    char vals[4][8];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t i;
    int32_t hx;
    header("HOME");
    pagestrip();
#ifdef RECESS
    for (i = 0; i < NSCENE; i++) {
        int32_t x = 4 + (int32_t)i * 59;
        char nm[3];
        int ab = i == set.scene_a || i == set.scene_b;
        frame(x, 28, 55, 44, scenes[i].used ? C0 : C2);
        num(nm, i + 1u, 0);
        glyphs(x + 4, 33, nm, scenes[i].used ? C0 : C2, 2);
        say(x + 4, 58, scenes[i].used ? "KEPT" : "EMPTY", scenes[i].used ? C0 : C2);
        if (ab) { box(x + 38, 31, 14, 11, C0); say(x + 42, 33, i == set.scene_a ? "A" : "B", C3); }
    }
#else
    for (i = 0; i < NSCENE; i++) {                      /* a black key each, by its section's name; dark: kept */
        int32_t x = 4 + (int32_t)(i % 6u) * 39, y = 27 + (int32_t)(i / 6u) * 25;
        frame(x, y, 37, 23, scenes[i].used ? C0 : C2);
        say(x + 4, y + 3, SECTION_NAME[i], scenes[i].used ? C0 : C2);
        if (scene_live == i) say(x + 4, y + 13, "<", C0);
        if (i == set.scene_a || i == set.scene_b) { box(x + 14, y + 13, 21, 2, C1); box(i == set.scene_a ? x + 14 : x + 30, y + 11, 5, 6, C0); }   /* (the
                                                         * fade's two ends, as its line) */
    }
#endif
#ifdef RECESS
    say(4, 82, "A", C0); say(230, 82, "B", C0);
    box(14, 86, 212, 1, C1);
    hx = 14 + (int32_t)(set.fade > 100u ? 100u : set.fade) * 208 / 100;
    box(hx, 80, 5, 13, C0);
    say_wrap(4, 102, TX("SEL AND A BLACK KEY: THE SET AS IT IS NOW, KEPT IN THAT SCENE. A BLACK KEY: THE SCENE BACK. "
                     "FADE: FROM SCENE A TO SCENE B, EVERY KNOB ON THE WAY."), C1, 38);
#else
    say(4, 82, SECTION_NAME[set.scene_a % NSCENE], C0); say_r(236, 82, SECTION_NAME[set.scene_b % NSCENE], C0);
    box(38, 86, 164, 1, C1);
    hx = 38 + (int32_t)(set.fade > 100u ? 100u : set.fade) * 160 / 100;
    box(hx, 80, 5, 13, C0);
    say_wrap(4, 102, TX("SEL AND A BLACK KEY: THE SET AS IT IS NOW, KEPT IN THAT SECTION. A BLACK KEY: THE SECTION BACK. "
                     "FADE: FROM ONE TO ANOTHER, EVERY KNOB ON THE WAY."), C1, 38);
#endif
#ifdef RECESS
    num(vals[0], set.scene_a + 1u, 0); num(vals[1], set.scene_b + 1u, 0);
#else
    vals[0][0] = vals[1][0] = 0; cat(vals[0], SECTION_NAME[set.scene_a % NSCENE]); cat(vals[1], SECTION_NAME[set.scene_b % NSCENE]);
#endif
    cat(num(vals[2], set.fade, 0), "%"); vals[3][0] = 0;
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

static uint32_t song_cur;
static const char *const PF_NAME[PF_N] = {"STUTTER", "REVERSE", "HALF", "JUMP", "RE-ROLL", "FREEZE", "BURST", "INVERT", "FILL"};

static void perform_keys(int32_t y)                     /* the white keys' actions, and the black keys' mutes */
{
    uint32_t i;
    say(4, y, "WHITE KEYS, HELD (1-3: ON THE SOUND):", C1);
    for (i = 0; i < PF_N; i++) {
        int32_t x = 4 + (int32_t)(i % 3u) * 78, yy = y + 12 + (int32_t)(i / 3u) * 13;
        char b[16], *p = b;
        int on = (perf >> i) & 1u || (i == PF_FILL && fill_on);
        p = num(p, i + 1u, 0); p = cat(p, " "); cat(p, PF_NAME[i]);
        if (on) box(x - 2, yy - 2, 76, 11, C0);
        say(x, yy, b, on ? C3 : C0);
    }
#ifdef RECESS
    say(4, y + 67, "BLACK KEYS: MUTE", C1);                 /* (RECESS: 4 rows of white keys; the 16 lanes, sounding or not) */
    for (i = 0; i < NLANE; i++) {
        int32_t x = 104 + (int32_t)i * 8 + (int32_t)(i / 4u) * 2;
        if (!lanes[i].mute) box(x, y + 66, 6, 7, C0); else frame(x, y + 66, 6, 7, C1);
    }
    return;
#endif
    say(4, y + 54, "BLACK KEYS: MUTE", C1);
    for (i = 0; i < NTRACK; i++) {
        int32_t x = 104 + (int32_t)i * 17;
        char nm[3];
        if (i >= ntr()) continue;
        num(nm, i + 1u, 0);
        if (!tracks[i].mute) { box(x, y + 51, 14, 12, C0); say(x + 4, y + 54, nm, C3); }
        else { frame(x, y + 51, 14, 12, C1); say(x + 4, y + 54, nm, C1); }
    }
}

static void paint_perform(void)
{
    static const char *const F[] = {"WHITE KEYS", "PLAY WITH IT", "BLACK KEYS", "MUTE"};
    static const char *const N[4] = {"ENERGY", "STEER", "WEATHER", "HEARTBEAT"};
    char vals[4][8];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("HOME");
    pagestrip();
    say_wrap(4, 28, TX("ENERGY: MORE NOTES OR FEWER. STEER: WILDER OR CALMER. WEATHER: BOTH DRIFT ON THEIR OWN. "
                    "HEARTBEAT: THE TEMPO BREATHES."), C1, 38);
    perform_keys(80);
    { char *p = vals[0]; if (set.energy > 0) *p++ = '+'; else if (set.energy < 0) *p++ = '-'; cat(num(p, (uint32_t)(set.energy < 0 ? -set.energy : set.energy), 0), "%"); }
    { char *p = vals[1]; if (set.steer > 0) *p++ = '+'; else if (set.steer < 0) *p++ = '-'; cat(num(p, (uint32_t)(set.steer < 0 ? -set.steer : set.steer), 0), "%"); }
    cat(num(vals[2], set.weather, 0), "%");
    cat(num(vals[3], set.heartbeat, 0), "%");
    if (running && set.weather) {                       /* where the weather is now */
        int32_t x = 120 + weather_now * 100 / 100 * 110 / 100;
        say(4, 172, "WEATHER NOW", C1);
        box(84, 175, 152, 1, C2);
        box(x < 84 ? 84 : x > 233 ? 233 : x, 172, 3, 7, C0);
    }
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

static void paint_oracle(void)
{
    static const char *const F[] = {"WHITE KEYS", "PLAY WITH IT", "BLACK KEYS", "MUTE"};
    static const char *const N[4] = {"ORACLE", "DECK", "TRANSPOSE", "KEYS"};
    static const char *const EV[5] = {"OFF", "4 BARS", "8 BARS", "16 BARS", "32 BARS"};
    static const char *const DK[3] = {"GENTLE", "BOLD", "WILD"};
    char vals[4][10];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    int32_t tp = (int32_t)set.transpose - 64;
    header("HOME");
    pagestrip();
    say_wrap(4, 28, TX("ORACLE: EVERY FEW BARS IT DRAWS A CARD: A KNOB TURNED (GENTLE), A TRACK IN OR OUT (BOLD), A NEW FX (WILD). "
                    "TRANSPOSE: EVERY TRACK. KEYS TRANSPOSE: A KEY SETS IT."), C1, 38);
    if (oracle_said[0]) { box(4, 92, 232, 1, C2); say_wrap(4, 98, oracle_said, C0, 38); }
    perform_keys(124);
    vals[0][0] = vals[1][0] = vals[3][0] = 0;
    cat(vals[0], EV[set.oracle_every % 5u]);
    cat(vals[1], DK[set.oracle_deck % 3u]);
    { char *p = vals[2]; if (tp > 0) *p++ = '+'; else if (tp < 0) *p++ = '-'; num(p, (uint32_t)(tp < 0 ? -tp : tp), 0); }
    cat(vals[3], set.keys_mode ? "TRANSPOSE" : "PLAY");
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

#ifndef RECESS
#endif
static const char *const NN4[4] = {"1", "2", "3", "4"};
static uint32_t sl(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }
#ifndef RECESS
const char *const SONG_END_NAME[SE_N] = {"CUT", "FILL", "RISER", "NO KICK", "SILENCE", "STUTTER", "FADE", "SURPRISE"};
static const char *const ENDING_TEXT[SE_N] = {          /* (what the chosen entry's ending does, under the strip) */
    TX("CUT: STRAIGHT INTO THE NEXT ONE."),
    TX("FILL: THE DRUMS ROLL OVER ITS LAST HALF BAR."),
    TX("RISER: ITS LAST 4 BARS BUILD, FASTER AND BRIGHTER, THEN A BEAT OF NOTHING."),
    TX("NO KICK: THE KICK AND THE BASS DROP OUT FOR ITS LAST BAR."),
    TX("SILENCE: EVERYTHING STOPS FOR ITS LAST BEAT; THE ECHOES RING."),
    TX("STUTTER: ITS LAST BEAT REPEATS, SHORTER AND SHORTER."),
    TX("FADE: EVERY KNOB SLIDES INTO THE NEXT ONE OVER ITS LAST 4 BARS."),
    TX("SURPRISE: ONE OF THE OTHERS, A NEW ONE EACH TIME ROUND."),
};
static void end_icon(int32_t x, int32_t y, uint32_t e, uint16_t c)      /* 9 x 7 */
{
    int32_t k;
    switch (e % SE_N) {
    case SE_FILL: for (k = 0; k < 5; k++) box(x + k * 2, y + (k & 1 ? 0 : 3), 1, k & 1 ? 7 : 4, c); break;
    case SE_RISER: for (k = 0; k < 9; k++) box(x + k, y + 6 - k * 6 / 8, 1, 1 + k * 6 / 8, c); break;
    case SE_NOKICK: frame(x + 1, y, 7, 7, c); for (k = 0; k < 7; k++) box(x + 1 + k, y + 6 - k, 1, 1, c); break;
    case SE_SILENCE: box(x + 1, y, 2, 7, c); box(x + 6, y, 2, 7, c); break;
    case SE_STUTTER: box(x, y, 3, 7, c); box(x + 4, y, 2, 7, c); box(x + 7, y, 1, 7, c); box(x + 9, y, 1, 7, c); break;
    case SE_FADE: for (k = 0; k < 9; k++) box(x + k, y + k * 6 / 8, 1, 7 - k * 6 / 8, c); break;
    case SE_SURPRISE: say(x + 2, y, "?", c); break;
    default: break;
    }
}
static char *scene_nm(char *p, uint32_t sc) { return cat(p, SECTION_NAME[sc < NSCENE ? sc : NSCENE]); }   /* its section's, or END */
static uint32_t song_len(uint32_t *bars)                /* its entries, up to the END; its bars */
{
    uint32_t n = 0;
    *bars = 0;
    while (n < NSONG && song[n].scene < NSCENE) *bars += song[n++].bars;
    return n;
}
static void track_nm(uint32_t t, char *b)               /* six letters: its part (GENERATE's), or its sound */
{
    b[0] = 0;
    if (t == kit_track()) cat(b, "LANES");
    else if (!stack_used(t, KIND_RH)) cat(b, "-");
    else if (gen_built < GS_N && gen.part[t] < PART_N) cat(b, PART_NAME[gen.part[t]]);
    else if (tracks[t].snd[S_PRESET]) { char q[32]; q[0] = 0; preset_label(tracks[t].snd[S_PRESET], q); q[6] = 0; cat(b, q); }
    else num(cat(b, "TRK "), t + 1u, 0);
}
static void song_names(uint32_t n, uint32_t tot, int32_t X0, int32_t W)   /* over their columns, a name wider than its column too: in the
                                                         * row above where the lower one is taken; the chosen one's always */
{
    int32_t end[2] = {0, 0}, cx = 300, ce = 300;
    uint32_t i, k, r, acc;
    for (k = 0; k < 2u; k++)
        for (i = 0, acc = 0; i < n; i++) {
            uint32_t bars = song[i].bars ? song[i].bars : 1u;
            const char *nm = SECTION_NAME[song[i].scene];
            int32_t mid = X0 + (int32_t)((acc * 2u + bars) * (uint32_t)W / (tot * 2u)), wn = width(nm), x = mid - wn / 2;
            acc += bars;
            if (x + wn > 238) x = 238 - wn;
            if ((i == song_cur) != (k == 0)) continue;
            if (!k) { box(x - 2, 42, wn + 3, 9, C0); say(x, 43, nm, C3); cx = x - 2; ce = x + wn + 1; continue; }
            r = x >= end[0] && (x + wn < cx || x > ce) ? 0u : x >= end[1] ? 1u : 2u;
            if (r == 2u) continue;
            say(x, r ? 35 : 43, nm, C0); end[r] = x + wn + 3;
        }
}
static void paint_song(void)                            /* the arrangement: a row a track, a column an entry, as wide as its bars */
{
    static const char *const F[] = {"HOME", "NEXT PAGE", "ALGORITHM", "AN ENTRY"};
    static const char *const N[4] = {"SECTION", "BARS", "ENDING", "SONG"};
    const int32_t X0 = 42, W = 195, RH = 11;
    char vals[4][10], b[48], *p = b;
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t i, t, tot, n = song_len(&tot), acc = 0, sec, nt = ntr(), e = song_end[song_cur] % SE_N;
    int play = running && set.song_on, have = song_cur < n && scenes[song[song_cur].scene].used;
    header("HOME");
    pagestrip();
    if (gen_built < GS_N) p = cat(cat(p, STYLE_NAME[gen_built]), "  ");
    p = cat(num(p, tot, 0), tot == 1u ? " BAR  " : " BARS  ");
    sec = tot * 240u / (set.tempo ? set.tempo : 120u);  /* (how long it lasts, at the set's tempo) */
    p = cat(num(p, sec / 60u, 0), sec % 60u < 10u ? ":0" : ":"); num(p, sec % 60u, 0);
    say(4, 26, b, C1);
    song_names(n, tot, X0, W);
    for (t = 0; t < nt; t++) { track_nm(t, b); say(4, 53 + (int32_t)t * RH, b, C1); }
    for (i = 0; i < n; i++) {
        uint32_t sc = song[i].scene, bars = song[i].bars ? song[i].bars : 1u;
        int32_t x = X0 + (int32_t)(acc * (uint32_t)W / tot), w = X0 + (int32_t)((acc + bars) * (uint32_t)W / tot) - x - 1;
        int cur = i == song_cur;
        if (w < 1) w = 1;
        if (cur) box(x, 51, w, (int32_t)nt * RH, C2);
        for (t = 0; t < nt; t++)
            if (!scenes[sc].used) box(x, 55 + (int32_t)t * RH, w, 1, C2);   /* (nothing kept there yet) */
            else if (scene_plays(sc, t) && stack_used(t, KIND_RH)) box(x, 52 + (int32_t)t * RH, w, 9, cur ? C0 : C1);
        if (w >= 9) end_icon(x + w - 9, 143, song_end[i], cur ? C0 : C1);
        if (play && i == song_at) {                     /* the playhead */
            int32_t px = x + (int32_t)(song_pos() * (uint32_t)w / bars), h = (int32_t)nt * RH;
            box(px, 50, 1, h + 2, C3); box(px - 2, 49, 5, 2, C0); box(px - 2, 51 + h, 5, 2, C0);
        }
        acc += bars;
    }
    box(X0, 141, W, 1, C2);
    p = cat(num(b, song_cur + 1u, 0), "  "); p = cat(scene_nm(p, song[song_cur].scene), "  ");
    if (song_cur < n) {
        if (play && song_at == song_cur) { p = cat(num(cat(p, "BAR "), song_pos() + 1u, 0), "/"); num(p, song[song_cur].bars, 0); }
        else cat(num(p, song[song_cur].bars, 0), song[song_cur].bars == 1u ? " BAR" : " BARS");
    }
    say(4, 155, b, C0);
    say_wrap(4, 167, song_cur >= n ? TX("ROUND AGAIN FROM HERE. KNOB 1 LEFT: ANOTHER ENTRY.")
                   : !have ? TX("NOTHING KEPT IN THIS SECTION YET: GO TO SECTIONS, OR LET GENERATE WRITE THE SONG.")
                   : ENDING_TEXT[e], C1, 38);
    vals[0][0] = 0; scene_nm(vals[0], song[song_cur].scene);
    num(vals[1], song[song_cur].bars, 0);
    vals[2][0] = 0; cat(vals[2], SONG_END_NAME[e]);
    vals[3][0] = 0; cat(vals[3], set.song_on ? "ON" : "OFF");
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

#endif
/* ---- HOME > GENERATE, HOME > FREE ---- */
static void paint_generate(void)
{
#ifdef RECESS
    static const char *const F[] = {"SEL", "BUILD", "BLACK KEYS", "KEEP"};
    static const char *const N[4] = {"STYLE", "COMPLEX", "DENSITY", "ENDLESS"};
#else
    static const char *const F[] = {"SEL", "BUILD", "OCT", "BUILDS BEFORE", "SAVE", "STAR"};
    static const char *const NB[4] = {"STYLE", "COMPLEX", "DENSITY", "TRACKS"}, *const NA[4] = {"STYLE", "COMPLEX", "DENSITY", "CHANGE"};
    const char *const *N = gen.style % GS_N == GS_AMBIENT ? NA : NB;   /* (AMBIENT: no drums; knob 4 its lanes' CHANGE) */
#endif
    char vals[4][12];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t t, n = ntr();
    header("HOME");
    pagestrip();
#ifdef RECESS
    say_wrap(4, 26, TX("TRACKS BUILT FROM THE MODULES, IN A STYLE. COMPLEX: HOW MANY MODULES, HOW STRANGE. SEL: BUILD. ENDLESS: "
                    "EVERY FEW BARS ONE TRACK AGAIN"), C1, 38);
    for (t = 0; t < n; t++) {
        int32_t y = 68 + (int32_t)t * 15;
        char b[64], *p = b;
        int kept = gen.lock >> t & 1u;
        p = num(p, t + 1u, 0);
        say(4, y, b, t == sel ? C0 : C1);
        if (kept) { box(14, y - 2, 30, 11, C0); say(16, y, "KEPT", C3); }
        else if (gen_part_shown(t) < PART_N) say(48, y, PART_NAME[gen_part_shown(t)], C0);
        else say(48, y, "EMPTY", C1);
        sentence(t, b, 25);
        say(84, y, b, C1);
    }
#else
    {                                                   /* the piece as it is: its style, tempo, key; each track's part, its
                                                         * sound, and (SONG ON) the sections it plays in */
        char b[48], *p = b;
        uint32_t sc;
        p = cat(cat(p, STYLE_NAME[(gen_built < GS_N ? gen_built : gen.style) % GS_N]), "  ");
        p = cat(cat(cat(num(p, set.tempo, 0), " BPM  "), ROOT_NAME[set.key_root % 12u]), " ");
        cat(p, SCALE_NAME[set.mood % NSCALE]);
        say(4, 26, b, C1);
        if (build_n) {                                  /* which of the last builds it is ("*": starred) */
            int st = build_at < build_n && builds[build_at].how & 32u;
            p = cat(b, st ? "* BUILD " : "BUILD ");
            p = build_at < build_n ? num(p, build_at + 1u, 0) : cat(p, "-");
            num(cat(p, " OF "), build_n, 0);
            if (st) { box(4, 38, width(b) + 5, 11, C0); say(7, 40, b, C3); } else say(4, 40, b, C0);
        }
        if (set.song_on)
            { say(136, 42, SECTION_NAME[SC_INTRO], C1); say_r(236, 42, SECTION_NAME[SC_OUTRO], C1); box(170, 46, 32, 1, C2); }   /* (from the
                                                         * first section to the last: SECTIONS names them all) */
        for (t = 0; t < n; t++) {
            int32_t y = 56 + (int32_t)t * 14;
            int kept = gen.lock >> t & 1u;
            uint32_t pt = gen.part[t];
            p = num(b, t + 1u, 0);
            if (t == sel) box(2, y - 2, 10, 11, C0);   /* (the chosen row: EDIT, its sound) */
            say(4, y, b, t == sel ? C3 : C1);
            if (kept) { box(14, y - 2, 30, 11, C0); say(16, y, "KEPT", C3); }
            else say(16, y, pt < PART_N && stack_used(t, KIND_RH) ? PART_NAME[pt] : "-", C0);
            b[0] = 0;
            if (t == kit_track()) cat(b, "8 LANES");    /* (the LANES track: its lanes' sounds, not its own) */
            else if (stack_used(t, KIND_RH) && tracks[t].snd[S_PRESET]) preset_label(tracks[t].snd[S_PRESET], b);
            b[13] = 0;
            say(52, y, b, C1);
            if (set.song_on)
                for (sc = 0; sc < NSCENE; sc++)
                    if (scenes[sc].used && stack_used(t, KIND_RH)) {   /* (filled: it plays there; a line: it rests) */
                        int32_t x = 137 + (int32_t)sc * 9;
                        if (scene_plays(sc, t)) box(x, y - 1, 8, 9, C0); else box(x, y + 7, 8, 1, C2);
                    }
        }
    }
#endif
    vals[0][0] = 0; cat(vals[0], STYLE_NAME[gen.style % GS_N]);
    if (gen.complexity > 100u) { vals[1][0] = 0; cat(vals[1], "ALL"); } else   /* (OLDSCHOOL: any module, from the deck) */
    cat(num(vals[1], gen.complexity, 0), "%");
    cat(num(vals[2], gen.density, 0), "%");
    vals[3][0] = 0;
#ifdef RECESS
    if (gen.endless % ENDLESS_N) cat(num(vals[3], ENDLESS_BARS[gen.endless % ENDLESS_N], 0), " BARS"); else cat(vals[3], "OFF");
#else
    if (N == NB) num(vals[3], gen_tracks, 0);
    else if (gen_change % AUTO_N) cat(num(vals[3], AUTO_BARS[gen_change % AUTO_N], 0), " BARS");
    else cat(vals[3], "OFF");
#endif
    knob_row(KNOB_Y, N, values);
    footer(F, sizeof F / sizeof F[0]);
}
#ifndef RECESS
/* ---- HOME > SECTIONS: which tracks play in which section: a row a section, a column a track ---- */
static uint32_t sec_cur;                                /* (the one chosen: 0 INTRO .. 10 OUTRO, as the black keys) */
static void paint_sections(void)
{
    static const char *const F[] = {"KEYS", "ONE, TRACKS", "SELECT", "ITS LINES"};
    static const char *const F0[] = {"GENERATE", "WRITES THEM", "SEL + BLACK", "KEEP"};
    static const char *const N[4] = {"SECTION", "TRACK", "PLAYS", "VARY"};
    char vals[4][8], b[48], *p;
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t t, sc, n = ntr();
    header("HOME");
    pagestrip();
    p = cat(num(b, sel + 1u, 0), "  ");                 /* the chosen track: its part, its sound */
    if (gen_built < GS_N && gen.part[sel] < PART_N && stack_used(sel, KIND_RH)) p = cat(cat(p, PART_NAME[gen.part[sel]]), "  ");
    if (sel == kit_track()) cat(p, "8 LANES");
    else if (!stack_used(sel, KIND_RH)) cat(p, "EMPTY");
    else if (tracks[sel].snd[S_PRESET]) preset_label(tracks[sel].snd[S_PRESET], p);
    b[28] = 0;
    say(4, 26, b, C0);
    cat(num(cat(b, "LOAD "), load_pct, 0), "%");
    say_r(236, 26, b, load_pct >= 95u ? C0 : C1);       /* (how full the FM-1 is: more tracks at once, more of it) */
    for (t = 0; t < n; t++) {
        int32_t x = 54 + (int32_t)t * 23;
        if (t == sel) { box(x, 38, 22, 11, C0); box(x, 50, 22, 133, C2); }
        num(b, t + 1u, 0); say(x + 9, 40, b, t == sel ? C3 : C1);
    }
    for (sc = 0; sc < NSCENE; sc++) {                   /* filled: it plays there */
        int32_t y = 51 + (int32_t)sc * 12;
        int cur = sc == sec_cur;
        if (cur) box(2, y - 1, 50, 12, C0);
        say(5, y + 1, SECTION_NAME[sc], cur ? C3 : scenes[sc].used ? C0 : C2);
        if (scene_live == sc) say(44, y + 1, "<", cur ? C3 : C0);   /* (the one you hear) */
        for (t = 0; t < n; t++) {
            int32_t x = 55 + (int32_t)t * 23;
            if (!scenes[sc].used) box(x, y + 5, 20, 1, C2);
            else if (scene_plays(sc, t) && stack_used(t, KIND_RH)) box(x, y, 20, 10, cur || t == sel ? C0 : C1);
            else if (cur) frame(x, y, 20, 10, C1);
        }
    }
    vals[0][0] = 0; cat(vals[0], SECTION_NAME[sec_cur]);
    num(vals[1], sel + 1u, 0);
    vals[2][0] = 0; cat(vals[2], !scenes[sec_cur].used ? "-" : scene_plays(sec_cur, sel) ? "ON" : "OFF");
    vals[3][0] = 0; cat(vals[3], !scenes[sec_cur].used ? "-" : "ROLL");
    knob_row(KNOB_Y, N, values);
    for (sc = 0, t = 0; sc < NSCENE; sc++) t += scenes[sc].used;
    footer(t ? F : F0, 4);                              /* (nothing kept yet: how to) */
}
/* its second view (SELECT): how each section plays the lines */
#ifdef OSS_TEST
extern uint32_t sec_view;
#else
static
#endif
uint32_t sec_view;
static char *key_nm(char *p, int32_t k) { if (!k) return cat(p, "0"); return num(cat(p, k < 0 ? "-" : "+"), (uint32_t)(k < 0 ? -k : k), 0); }
static void paint_lines(void)
{
    static const char *const F[] = {"BLACK KEYS", "HEAR ONE", "SELECT", "THE TRACKS"}, *const N[4] = {"SECTION", "LINES", "KEY", "SPEED"};
    static const char *const SAY[LI_N] = {"AS THE STEPS ARE WRITTEN.", "EVERY OTHER TIME ROUND, ANOTHER ENDING.", "THE SECOND HALF FIRST, THE TOP LINES A THIRD UP.",
                                          "EVERY OTHER NOTE, HELD LONGER."};
    char v[4][8], b[8];
    const char *values[4] = {v[0], v[1], v[2], v[3]};
    const scene_t *c = &scenes[sec_cur];
    uint32_t sc;
    header("HOME");
    pagestrip();
    say(62, 26, "LINES", C1); say(134, 26, "KEY", C1); say(182, 26, "SPEED", C1);
    for (sc = 0; sc < NSCENE; sc++) {
        const scene_t *q = &scenes[sc];
        int32_t y = 37 + (int32_t)sc * 12;
        int cur = sc == sec_cur;
        if (cur) box(2, y - 2, 236, 12, C0);
        say(5, y, SECTION_NAME[sc], cur ? C3 : q->used ? C0 : C2);
        if (scene_live == sc) say(44, y, "<", cur ? C3 : C0);
        if (!q->used) { say(62, y, "-", cur ? C3 : C2); continue; }
        b[0] = 0; key_nm(b, q->key);
        say(62, y, LINE_NAME[q->line % LI_N], cur ? C3 : q->line ? C0 : C2);
        say(134, y, b, cur ? C3 : q->key ? C0 : C2);
        say(182, y, q->half ? "HALF" : "FULL", cur ? C3 : q->half ? C0 : C2);
    }
    if (c->used) say_wrap(4, 170, SAY[c->line % LI_N], C1, 38);
    v[0][0] = v[1][0] = v[2][0] = v[3][0] = 0;
    cat(v[0], SECTION_NAME[sec_cur]);
    if (c->used) { cat(v[1], LINE_NAME[c->line % LI_N]); key_nm(v[2], c->key); cat(v[3], c->half ? "HALF" : "FULL"); }
    else { cat(v[1], "-"); cat(v[2], "-"); cat(v[3], "-"); }
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}
static void lines_knob(uint32_t k, int32_t arg)         /* (heard at once if it's the one you hear) */
{
    scene_t *c = &scenes[sec_cur];
    if (k == 0u) { sec_cur = (uint32_t)clampi((int32_t)sec_cur + arg, 0, NSCENE - 1); return; }
    if (!c->used) { char b[32]; cat(cat(b, SECTION_NAME[sec_cur]), " IS EMPTY"); toast(b); return; }
    if (k == 1u) c->line = (uint8_t)clampi((int32_t)c->line + arg, 0, LI_N - 1);
    else if (k == 2u) c->key = (int8_t)clampi(c->key + arg, -SECT_KEY, SECT_KEY);
    else c->half = arg > 0;
    if (scene_live == sec_cur) { sect_set(c->line, c->key, c->half); seq_preview(); }
}
static void no_room(void) { toast("NO ROOM: THE SECTIONS DIFFER TOO MUCH"); }
static void sections_put(uint32_t sc, uint32_t t, uint32_t on)   /* track t in or out of section sc */
{
    char b[48];
    int fresh = !scenes[sc].used;
    if (scene_play(sc, t, on)) { no_room(); return; }
    if (fresh) cat(cat(b, SECTION_NAME[sc]), ": THE SET AS IT IS NOW");
    else cat(cat(num(cat(b, "TRACK "), t + 1u, 0), on ? " PLAYS IN " : " RESTS IN "), SECTION_NAME[sc]);
    toast(b);
}
static void sections_vary(int32_t arg)                  /* right: another version of it; left: as it was before */
{
    char b[48];
    if (!scenes[sec_cur].used) { cat(cat(b, SECTION_NAME[sec_cur]), " IS EMPTY"); toast(b); return; }
    if (arg > 0) { vary(sec_cur); cat(cat(b, SECTION_NAME[sec_cur]), ": ANOTHER VERSION. LEFT: BACK"); }
    else cat(cat(b, SECTION_NAME[sec_cur]), vary_back(sec_cur) ? ": NOTHING TO GO BACK TO" : ": AS IT WAS");
    toast(b);
}

/* ---- HOME > MOVING: everything that changes by itself, a row each, a white key holding it still (its settings kept) ---- */
static const char *const MV_NAME[MV_N] = {"ORACLE", "WEATHER", "HEARTBEAT", "KEY WALK", "ENDLESS", "WRITE", "CHANGE", "DRIFT", "MUTATE",
                                          "MODULES"};
static uint32_t mv_count(uint32_t mods)                 /* MUTATE FX (mods 0), or the modules that change as they play (LOCK under
                                                         * its top), on the tracks and the lanes */
{
    uint32_t t, k, i, n = 0;
    for (t = 0; t < NSEQ; t++) {
        if (t < NTRACK && t >= ntr()) continue;
        for (k = 0; k < NSLOT; k++) {
            uint32_t kind = k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX, idx = k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI;
            const slot_t *s = slot_of(t, kind, idx);
            const mod_info_t *mi;
            if (!s->type) continue;
            if (!mods) { n += kind == KIND_FX && s->type == F_MUTATE; continue; }
            mi = slot_info(kind, s->type);
            for (i = 0; i < mi->np && i < 8u; i++)
                if (KI_ROLE(&mi->p[i]) == ROLE_LOCK && slot_get(s, kind, i) < KI_HI(&mi->p[i])) { n++; break; }
        }
    }
    return n;
}
static uint32_t mv_say(uint32_t k, char *b)             /* row k as it's set ("EVERY 8 BARS", "OFF"); 0: set to nothing */
{
    static const uint8_t OR_EVERY[5] = {0, 4, 8, 16, 32}, WALK_EVERY[5] = {0, 1, 2, 4, 8};
    uint32_t v = 0, t, lanes_ = kit_track() < NTRACK;
    char *p = b;
    *b = 0;
    switch (k) {
    case MV_ORACLE: v = OR_EVERY[set.oracle_every % 5u]; break;
    case MV_WEATHER: if ((v = set.weather) != 0) cat(num(b, v, 0), "%"); break;
    case MV_HEART: if ((v = set.heartbeat) != 0) cat(num(b, v, 0), "%"); break;
    case MV_WALK: v = WALK_EVERY[set.walk % 5u]; break;
    case MV_ENDLESS: v = ENDLESS_BARS[gen.endless % ENDLESS_N]; break;
    case MV_WRITE:
        for (t = 0; t < ntr(); t++) if (gen.free[t] == FREE_WRITE && t != kit_track()) { p = num(cat(p, v ? " " : "TRACK "), t + 1u, 0); v++; }
        return v;
    case MV_CHANGE: v = lanes_ ? AUTO_BARS[AUTO_DICE % AUTO_N] : 0u; break;
    case MV_DRIFT: for (t = 0; t < NLANE && lanes_; t++) v += lane_drift[t] != 0; if (v) cat(num(b, v, 0), v > 1u ? " LANES" : " LANE"); return v;
    case MV_MUTATE: if ((v = mv_count(0)) != 0) cat(num(b, v, 0), " FX"); return v;
    default: if ((v = mv_count(1)) != 0) cat(num(b, v, 0), " CHANGING"); return v;
    }
    if (v && !*b) cat(num(cat(b, "EVERY "), v, 0), v > 1u ? " BARS" : " BAR");
    return v;
}
static uint32_t mv_moving(void)                         /* the rows set to something, a bit each */
{
    char b[24];
    uint32_t k, m = 0;
    for (k = 0; k < MV_N; k++) if (mv_say(k, b)) m |= 1u << k;
    return m;
}
static void mv_toggle(uint32_t k)                       /* a white key: its row held still, or moving again */
{
    char b[40];
    mv_off = (uint16_t)(mv_off ^ 1u << k);
    cat(cat(b, MV_NAME[k]), MV_STILL(k) ? " HELD STILL" : " MOVING AGAIN");
    toast(b);
}
static void mv_all(void)                                /* SEL: all of them still; all still already, moving again */
{
    uint32_t m = mv_moving();
    mv_off = (uint16_t)(m & ~(uint32_t)mv_off ? (1u << MV_N) - 1u : 0u);
    toast(mv_off ? "ALL HELD STILL (SEL AGAIN: MOVING)" : "ALL MOVING AGAIN");
}
static void paint_moving(void)
{
    static const char *const F[] = {"WHITE KEY", "HOLD STILL", "SEL", "ALL"};
    static const char *const N[4] = {"FREE", "EVERY", "ENDLESS", 0};   /* (the chosen track's FREE and EVERY; ENDLESS: all of them) */
    char vals[4][12], b[40], *p;
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t k;
    header("HOME");
    pagestrip();
    for (k = 0; k < MV_N; k++) {                        /* a row each: its key, what it is, as it's set; STILL: held */
        int32_t y = 28 + (int32_t)k * 13;
        uint32_t on = mv_say(k, b);
        char nb[4];
        num(nb, k + 1u, 0);
        say(4, y, nb, C1);
        say(22, y, MV_NAME[k], on ? C0 : C1);
        say(88, y, on ? b : "OFF", on && !MV_STILL(k) ? C0 : C1);
        if (MV_STILL(k)) { box(204, y - 2, 34, 11, on ? C0 : C1); say(206, y, "STILL", C3); }
    }
    p = cat(num(cat(b, "TRACK "), sel + 1u, 0), ": FREE ");
    p = cat(p, FREE_NAME[gen.free[sel] % FREE_N]);
    if (gen.free[sel] == FREE_WRITE) { p = num(cat(p, ", EVERY "), EVERY_BARS[gen.every[sel] % EVERY_N], 0); cat(p, EVERY_BARS[gen.every[sel] % EVERY_N] > 1u ? " BARS" : " BAR"); }
    say(4, 166, b, C1);
    vals[0][0] = 0; cat(vals[0], FREE_NAME[gen.free[sel] % FREE_N]);
    num(vals[1], EVERY_BARS[gen.every[sel] % EVERY_N], 0);
    vals[2][0] = vals[3][0] = 0;
    if (gen.endless % ENDLESS_N) cat(num(vals[2], ENDLESS_BARS[gen.endless % ENDLESS_N], 0), " BARS"); else cat(vals[2], "OFF");
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}
#endif
static void paint_free(void)
{
    static const char *const F[] = {"BLACK KEYS", "TRACK", "KNOBS", "ITS FREEDOM"};
#ifdef RECESS
    static const char *const N[4] = {"FREE", "EVERY", 0, 0};
#else
    static const char *const N[4] = {"FREE", "EVERY", "ENDLESS", 0};   /* (ENDLESS: all the tracks', from GENERATE) */
#endif
    char vals[4][12];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t t, n = ntr();
    header("HOME");
    pagestrip();
#ifdef RECESS
    say_wrap(4, 26, TX("A TRACK FREE OF ITS STEPS. SKIP: IT PLAYS WITHOUT THEM, ITS EMPTY STACKS FILLED IN THE STYLE. WRITE: "
                    "NEW STEPS IN THE KEY, EVERY FEW BARS"), C1, 38);
#else
    say_wrap(4, 26, TX("SKIP: THE TRACK WITHOUT ITS STEPS, IN THE STYLE. WRITE: NEW STEPS EVERY FEW BARS. ENDLESS (ALL "
                    "TRACKS): ONE BUILT AGAIN, IN TURN"), C1, 38);
#endif
    for (t = 0; t < n; t++) {
        int32_t y = 68 + (int32_t)t * 15;
        char b[32], *p = b;
        uint16_t c = t == sel ? C3 : C0;
        if (t == sel) box(2, y - 2, 236, 12, C0);
        p = cat(num(p, t + 1u, 0), " ");
        cat(p, PART_NAME[gen_part(t)]);
        say(4, y, b, c);
        say(84, y, FREE_NAME[gen.free[t] % FREE_N], c);
        if (gen.free[t] == FREE_WRITE) { p = cat(b, "EVERY "); p = num(p, EVERY_BARS[gen.every[t] % EVERY_N], 0); cat(p, EVERY_BARS[gen.every[t] % EVERY_N] > 1u ? " BARS" : " BAR"); say(132, y, b, t == sel ? C3 : C1); }
    }
    vals[0][0] = 0; cat(vals[0], FREE_NAME[gen.free[sel] % FREE_N]);
    num(vals[1], EVERY_BARS[gen.every[sel] % EVERY_N], 0);
    vals[2][0] = vals[3][0] = 0;
#ifndef RECESS
    if (gen.endless % ENDLESS_N) cat(num(vals[2], ENDLESS_BARS[gen.endless % ENDLESS_N], 0), " BARS"); else cat(vals[2], "OFF");
#endif
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

static void kit_mini(int32_t x, int32_t y, int32_t w, int32_t h)   /* the drum machine's lanes, small: 16 steps each */
{
    uint32_t l, i;
    int32_t rh = h / (int32_t)NLANE > 1 ? h / (int32_t)NLANE : 1, ch = rh > 2 ? rh - 1 : rh, cw = w / 16;
    for (i = 4; i < 16u; i += 4u) box(x + (int32_t)i * cw - 2, y, 1, rh * (int32_t)NLANE - 1, C2);   /* (the beats) */
    for (l = 0; l < NLANE; l++) {
        uint32_t t = NTRACK + l, len = track_len(t), ws = running ? pos[t] / 16u * 16u : 0u;
        for (i = 0; i < 16u; i++) {
            uint32_t st = ws + i;
            uint8_t k = st < len ? disp[t][st % MAXSTEP].kind : K_NONE;
            int32_t xx = x + (int32_t)i * cw, yy = y + (int32_t)l * rh;
            if (st >= len) continue;
            if (k == K_WRITTEN || k == K_CHANGED || k == K_ADDED) box(xx, yy, cw - 3, ch, lanes[l].mute ? C1 : C0);
            if (running && pos[t] == st) box(xx - 1, yy, 1, ch, C0);   /* (each lane's playhead: a tick before its step) */
        }
    }
}

static void paint_tracks(void)                         /* each track by its sound's name, its bars, what it just played; the */
{                                                       /* chosen one's chain (how its notes are made) once, under them */
    static const char *const F[] = {"ALGO", "TRACK", "SEQ", "STEPS", "EDIT", "MODULES"};
    uint32_t n = ntr(), t, k, nk;
    int32_t hrow = 144 / (int32_t)n;
    slot_t *sl[4];
    uint32_t kinds[4];
    char vals[4][12], b[48];
    const char *names[4] = {0, 0, 0, 0}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("HOME");
    pagestrip();
    for (t = 0; t < n; t++) {
        int32_t y = 27 + (int32_t)t * hrow, bh = hrow - (hrow >= 30 ? 23 : 11);
        uint16_t ink = t == sel ? C0 : C1;
        const uint8_t *snd = tracks[t].snd;
        char nm[24], no[4];
        if (t == sel) box(0, y, 3, hrow - 2, C0);
        num(no, t + 1u, 0);
        say(6, y + 1, no, ink);
        if (t != kit_track() && !stack_used(t, KIND_RH)) { say(18, y + 1, "EMPTY: EDIT TO BUILD IT", C1); continue; }
        nm[0] = 0;
        if (t == kit_track()) cat(nm, "THE LANES");
        else if (snd[S_PRESET]) preset_label(snd[S_PRESET], nm);
        if (!nm[0]) sound_value(snd[S_ENGINE] % E_N, S_ENGINE, snd[S_ENGINE] % E_N, nm);
        say(18, y + 1, nm, tracks[t].mute ? C2 : ink);
        say_r(236, y + 1, tracks[t].mute ? "MUTE" : DEST_NAME[tracks[t].dest & 3u], C1);
        if (bh < 4) bh = 4;
        if (t == kit_track()) { kit_mini(16, y + 10, 220, bh + (hrow >= 30 ? 10 : 0)); continue; }
        bars(t, 16, y + 10, 220, bh, win_start(t, 16), 16, 1);
        if (hrow >= 30) {
            if (track_len(t) > 16u) {                   /* (longer than the bars: which 16 of how many) */
                char st[20], *p = st;
                uint32_t ws = win_start(t, 16);
                p = num(p, ws + 1u, 0); p = cat(p, "-"); p = num(p, ws + 16u < track_len(t) ? ws + 16u : track_len(t), 0);
                p = cat(p, " OF "); num(p, track_len(t), 0);
                say(16, y + hrow - 11, st, C1);
            }
            now_line(t, 236, y + hrow - 11, ink);
        }
    }
    box(0, 172, 240, 1, C2);
    if (sel == kit_track() || stack_used(sel, KIND_RH)) {
        say(4, 176, "MADE BY", C1);
        sentence(sel, b, 30);
        say(52, 176, b, C0);
    }
    main_knobs(ed(), sl, kinds, &nk);
    for (k = 0; k < nk; k++) { names[k] = slot_info(kinds[k], sl[k]->type)->name; fmt_slot(kinds[k], sl[k], main_p(kinds[k], sl[k]), vals[k]); }
    knob_row(KNOB_Y, names, values);
    footer(F, 6);
}

#ifndef RECESS
/* ---- HOME > LANES: the LANES' 8 lanes at once, each its own length and speed (32 steps a row, its playhead), as
 * RECESS's grid; the black keys mute a lane at the next bar. HOME > DICE: a black key rolls its lane ---- */
static void lane_row(uint32_t l, int32_t y, int32_t ch)   /* a lane: its 32 steps (from the page its playhead is on) */
{
    uint32_t t = NTRACK + l, len = track_len(t), first = running ? pos[t] / 32u * 32u : 0u, s;
    for (s = 0; s < 32u; s++) {
        uint32_t st = first + s, k;
        int32_t x = 12 + (int32_t)s * 7;
        if (st >= len) { if (s < len || !first) box(x + 2, y + ch / 2, 1, 1, C2); continue; }
        k = disp[t][st].kind;
        if (k == K_WRITTEN || k == K_CHANGED || k == K_ADDED) box(x, y, 6, ch, lanes[l].mute ? C1 : C0);
        else if (k == K_DROPPED) frame(x, y, 6, ch, C1);
        else box(x + 2, y + ch / 2, 2, 1, (s & 3u) ? C2 : C1);
        if (running && pos[t] == st) box(x, y + ch + 1, 6, 1, C0);   /* the playhead */
    }
}
static char *drift_name(int32_t d, char *b)             /* DRIFT: "+0.05%" .. "-10%", "0%" */
{
    uint32_t m = drift_pct(d), f = m % 20u * 5u;         /* (1/20 %: its whole and its hundredths) */
    char *p = b;
    if (d) *p++ = d < 0 ? '-' : '+';
    p = num(p, m / 20u, 0);
    if (f) { *p++ = '.'; *p++ = (char)('0' + f / 10u); if (f % 10u) *p++ = (char)('0' + f % 10u); }
    return cat(p, "%");
}
static void paint_lanes(void)
{
    static const char *const F[] = {"ALGO", "LANE", "BLACK", "MUTE (THE BAR)", "SEL+STEPS", "TWICE"};
    static const char *const N[4] = {"STEPS", "DIVIDER", "LEVEL", "DRIFT"};
    uint32_t l, k = kit_track(), blink = (H->ms() / 250u) & 1u;
    char vals[4][16], b[48];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("HOME");
    pagestrip();
    if (k >= NTRACK || k >= ntr()) {
        say_wrap(4, 30, TX("NO LANES YET. LANES: 8 LANES ON ONE TRACK, EACH ITS OWN SOUND, STEPS, LENGTH AND "
                        "SPEED: LOOPS DRIFTING IN AND OUT OF PHASE."), C1, 38);
        num(cat(b, "PRESETS: LANES ON TRACK "), sel + 1u, 0);
        say(4, 100, b, C0);
        say_wrap(4, 116, TX("(OR GENERATE: AMBIENT. ON A TRACK'S ENV, PRESETS PAST THE SOUNDS: A SET OF 8)"), C1, 38);
        footer(F, 2);
        return;
    }
    for (l = 0; l < NLANE; l++) {
        const lane_t *ln = &lanes[l];
        int32_t y = 26 + (int32_t)l * 20;
        uint32_t q = (uint32_t)(mq_set ^ mq_seen) >> l & 1u;
        uint16_t ink = l == lane ? C0 : C1, name = ln->mute ? C2 : ink;
        char nm[16], d[8], *p;
        if (q) name = blink ? C0 : C2;                  /* (a mute waiting for the bar) */
        if (l == lane) box(0, y, 3, 19, C0);
        p = cat(cat(num(b, l + 1u, 0), " "), drum_of(l, nm));
        if (LANE_HELD(l)) cat(p, " (HOLD)");
        say(6, y + 1, b, name);
        p = cat(num(b, track_len(NTRACK + l), 0), " / ");
        p = cat(p, div_name(ln->div, d));
        if (lane_drift[l]) drift_name(lane_drift[l], cat(p, " "));
        say_r(236, y + 1, b, name);
        if (now_gate[NTRACK + l] && running) box(1, y + 12, 2, 6, C0);   /* (it sounds) */
        lane_row(l, y + 11, 6);
    }
    l = lane % NLANE;
    num(vals[0], track_len(NTRACK + l), 0);
    div_name(lanes[l].div, vals[1]);
    sound_value(E_DRUMS, S_LEVEL, lanes[l].snd[S_LEVEL], vals[2]);
    drift_name(lane_drift[l], vals[3]);
    knob_row(KNOB_Y, N, values);
    footer(F, 6);
}
static void lanes_knob(uint32_t k, int32_t arg)         /* HOME > LANES: the chosen lane's */
{
    lane_t *ln = &lanes[lane % NLANE];
    uint32_t t = NTRACK + lane % NLANE;
    if (kit_track() >= NTRACK) return;
    if (k == 0u) ln->len = (uint8_t)clampi((int32_t)track_len(t) + arg, 1, MAXSTEP);
    else if (k == 1u) ln->div = (uint8_t)div_code((uint32_t)clampi((int32_t)div_pos(ln->div) + arg, 0, DIV_N - 1u));
    else if (k == 2u) ln->snd[S_LEVEL] = (uint8_t)clampi((int32_t)ln->snd[S_LEVEL] + arg, 0, 127);
    else lane_drift[lane % NLANE] = (int8_t)clampi((int32_t)lane_drift[lane % NLANE] + arg, -DRIFT_N, DRIFT_N);   /* DRIFT: fine near 0 */
    seq_preview();
}
static void lane_mute_at_bar(uint32_t l)                /* a black key on HOME > LANES: muted (or not) at the next bar */
{
    char b[40], nm[16];
    l %= NLANE;
    if (!running) { lanes[l].mute = !lanes[l].mute; cat(cat(cat(num(cat(b, "LANE "), l + 1u, 0), " "), drum_of(l, nm)), lanes[l].mute ? ": MUTED" : ": ON"); }
    else {
        mq_set = (uint8_t)(mq_set ^ 1u << l);
        cat(cat(cat(num(cat(b, "LANE "), l + 1u, 0), " "), drum_of(l, nm)), (mq_set ^ mq_seen) >> l & 1u ? (lanes[l].mute ? ": ON AT THE BAR" : ": MUTED AT THE BAR") : ": AS IT WAS");
    }
    toast(b);
}

static uint8_t dice_did[NTRACK];                        /* (HOME > DICE: each track's last roll, as track_dice gave it; 128: back) */
static void dice_track(uint32_t t)                      /* HOME > DICE: a track rolled, as the knobs say */
{
    uint32_t what = (~DICE_WHAT & 7u) | (dice_snd ? 8u : 0u), did, lanes_ = t == kit_track();
    char b[48], *p;
    if (!what) { toast("DICE: NOTES, MODULES, FX AND SOUND ALL OFF"); return; }
    if (t != sel) choose_track(t);
    if (!lanes_) seq_keep(t);                           /* (PRESETS left: back) */
    did = track_dice(t, what);
    dice_did[t] = (uint8_t)did;
    p = lanes_ ? cat(b, "LANES") : num(cat(b, "TRACK "), t + 1u, 0);
    cat(p, !did ? ": NOTHING TO ROLL" : lanes_ ? " ROLLED" : " ROLLED. PRESETS LEFT: BACK");
    toast(b);
    dirty = 1u;
}
static void dice_back(void)                             /* HOME > DICE, PRESETS left: the chosen track as before its roll */
{
    uint32_t t = sel, d = t < NTRACK ? dice_did[t] : 0u;
    char b[40];
    if (t == kit_track()) { toast("THE LANES' ROLL HAS NO WAY BACK"); return; }
    if (!d || d & 128u || seq_undo_of() != t || seq_undo() < 0) { toast("NOTHING TO GO BACK TO"); return; }
    if (set.song_on && d & 6u) scene_take(t, 0);        /* (the song's scenes: back too) */
    if (set.song_on && d & 8u) scene_sound(t, 0);
    dice_did[t] = (uint8_t)(d | 128u);
    cat(num(cat(b, "TRACK "), t + 1u, 0), " AS BEFORE THE ROLL");
    toast(b);
    dirty = 1u;
}
static void paint_dice(void)
{
    static const char *const F[] = {"BLACK KEYS", "ROLL", "PRESETS", "AGAIN/BACK"};
    static const char *const N[4] = {"NOTES", "MODULES", "FX", "SOUND"};
    char vals[4][4], b[48], *p;
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t t, k, n = ntr();
    header("HOME");
    pagestrip();
    say_wrap(4, 26, TX("A BLACK KEY ROLLS ITS TRACK. PRESETS RIGHT: AGAIN; LEFT: BACK."), C1, 38);
    for (t = 0; t < n; t++) {                           /* a row a track: its sound, what its last roll changed */
        int32_t y = 56 + (int32_t)t * 14;
        uint32_t d = dice_did[t];
        num(b, t + 1u, 0);
        if (t == sel) box(2, y - 2, 10, 11, C0);
        say(4, y, b, t == sel ? C3 : C1);
        b[0] = 0;
        if (t == kit_track()) cat(b, "LANES");
        else if (!stack_used(t, KIND_RH)) cat(b, "EMPTY");
        else if (tracks[t].snd[S_PRESET]) preset_label(tracks[t].snd[S_PRESET], b);
        else cat(b, engine_name(tracks[t].snd[S_ENGINE]));
        b[13] = 0;
        say(16, y, b, C0);
        p = b; b[0] = 0;
        if (d & 128u) cat(b, "BACK");
        else for (k = 0; k < 4u; k++) if (d >> k & 1u) p = cat(p == b ? p : cat(p, " "), N[k]);
        say(100, y, b, C1);
    }
    for (k = 0; k < 4u; k++) { vals[k][0] = 0; cat(vals[k], (k < 3u ? !(DICE_WHAT >> k & 1u) : dice_snd) ? "ON" : "OFF"); }
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}
static void dice_knob(uint32_t k, int32_t arg)          /* NOTES, MODULES, FX, SOUND: on or off */
{
    if (k < 3u) DICE_WHAT = (uint8_t)(arg > 0 ? DICE_WHAT & ~(1u << k) : DICE_WHAT | 1u << k);
    else dice_snd = (uint8_t)(arg > 0);
}
static void seq_dice(int32_t arg)                       /* SEQ, SEL + PRESETS: the track's notes rolled (as DICE's NOTES);
                                                         * the drum machine: the chosen lane's. Left: back */
{
    uint32_t t = ed(), did;
    char b[40];
    if (arg < 0) {
        if (t < NTRACK) { dice_back(); return; }
        toast(seq_undo_of() == t && seq_undo() >= 0 ? "THE LANE AS BEFORE THE ROLL" : "NOTHING TO GO BACK TO");
        dirty = 1u;
        return;
    }
    if (t < NTRACK) { seq_keep(t); did = track_dice(t, 1u); dice_did[t] = (uint8_t)did; }
    else did = lane_dice(t - NTRACK, 1u, 20u);          /* (keeps the lane's undo itself) */
    if (!did) toast("NOTHING TO ROLL HERE");
    else { cat(b, t < NTRACK ? "NOTES ROLLED. LEFT: BACK" : "THE LANE ROLLED. LEFT: BACK"); toast(b); }
    dirty = 1u;
}
#endif

uint32_t ui_where(void) { return sec << 8 | page | (picking ? 1u << 16 : 0u); }   /* (picking: ENV's slots) */
static uint8_t sec_mem[S_CHAIN + 1u], env_mem[NSEQ];
void ui_forget(void)                                    /* (the tests: every section opens on its first page again) */
{
    uint32_t i;
    for (i = 0; i <= S_CHAIN; i++) sec_mem[i] = 0;
    for (i = 0; i < NSEQ; i++) env_mem[i] = 0;
}

static void paint_home(void)
{
#ifdef RECESS
    if (page == HP_TRACKS) rcs_grid();
    else if (page == HP_ORACLE) rcs_patterns();         /* (RECESS: PATTERNS in ORACLE's place) */
    else if (page == HP_SONG) rcs_song();
    else if (page == HP_PERFORM) paint_perform();
    else if (page == HP_SCENES) paint_scenes();
    else if (page == HP_GENERATE) rcs_gen_page();
    else if (page == HP_DICE) rcs_dice_page();
    else rcs_macros();
    return;
#endif
    if (page == HP_PERFORM) paint_perform();
    else if (page == HP_ORACLE) paint_oracle();
    else if (page == HP_SCENES) paint_scenes();
#ifndef RECESS
    else if (page == HP_SONG) paint_song();
    else if (page == HP_GENERATE) paint_generate();
    else if (page == HP_SECTIONS) { if (sec_view) paint_lines(); else paint_sections(); }
#endif
#ifdef RECESS
    else if (page == HP_FREE) paint_free();
#else
    else if (page == HP_FREE) paint_moving();           /* (OLDSCHOOL: FREE grown into MOVING) */
#endif
#ifndef RECESS
    else if (page == HP_LANES) paint_lanes();
    else if (page == HP_DICE) paint_dice();
#endif
    else paint_tracks();
}

/* ---- SEQ: the chosen track's steps (on the white keys too) ---- */
static void step_map(void)                              /* every step of the track, the window and the playhead */
{
    uint32_t len = track_len(ed()), s, span = note_span(), ws = win_start(ed(), span);
    int32_t x0, x1;
    for (s = 0; s < len; s++) {
        int32_t x = 4 + (int32_t)(s * 200u / len), w = (int32_t)(200u / len) > 1 ? (int32_t)(200u / len) - 1 : 1;
        uint8_t k = disp[ed()][s].kind;
        box(x, 15, w, 4, k == K_NONE ? C2 : k == K_DROPPED ? C1 : C0);
        if (running && pos[ed()] == s) box(x, 20, w, 2, C0);
    }
    x0 = 4 + (int32_t)(ws * 200u / len);
    x1 = 4 + (int32_t)((ws + span < len ? ws + span : len) * 200u / len);
    frame(x0 - 1, 13, x1 - x0 + 1, 8, C1);
}

static void view_list(uint32_t ws)
{
    uint32_t r;
    say(4, 26, "STEP WROTE PLAYED BY", C1);
    for (r = 0; r < 16u; r++) {
        uint32_t s = ws + r;
        const disp_t *d = &disp[ed()][s % MAXSTEP];
        int32_t y = 36 + (int32_t)r * 9;
        int play = running && pos[ed()] == s;
        uint16_t fg = play ? C3 : C0, dim = play ? C3 : C1;
        char b[5], n1[5];
        if (s >= track_len(ed())) break;
        if (play) box(0, y - 1, 240, 9, C0);
        if (s == cursor) say(0, y, ">", play ? C3 : C0);
        num(b, s + 1u, 3);
        say(8, y, b, dim);
        if (d->kind == K_NONE) { say(34, y, "--", dim); say(70, y, "--", dim); continue; }
        say(34, y, d->kind == K_ADDED ? "--" : note_name(d->written, n1), d->kind == K_ADDED ? dim : fg);
        if (d->kind == K_DROPPED) say(70, y, "X", dim);
        else {
            say(70, y, note_name(d->played, n1), fg);
            if (d->kind == K_CHANGED) say(60, y, ">", fg);
            if (d->kind == K_ADDED) say(60, y, "+", fg);
        }
        if (d->by) say(106, y, by_name(d->by), d->kind == K_DROPPED ? dim : fg);
    }
}

static void view_grid(uint32_t ws)
{
    uint32_t r;
    for (r = 0; r < 16u; r++) {
        uint32_t s = ws + r;
        const disp_t *d = &disp[ed()][s % MAXSTEP];
        int32_t x = 4 + (int32_t)(r % 4u) * 58, y = 26 + (int32_t)(r / 4u) * 40;
        char b[5], n1[5];
        if (s >= track_len(ed())) { frame(x, y, 54, 37, C2); continue; }
        frame(x, y, 54, 37, running && pos[ed()] == s ? C0 : C2);
        if (running && pos[ed()] == s) frame(x + 1, y + 1, 52, 35, C0);
        if (s == cursor) box(x + 3, y + 33, 48, 2, C1);
        num(b, s + 1u, 0);
        say(x + 3, y + 3, b, C1);
        switch (d->kind) {
        case K_WRITTEN: say(x + 18, y + 15, note_name(d->written, n1), C0); break;
        case K_CHANGED:
            say(x + 18, y + 11, note_name(d->written, n1), C1);
            box(x + 3, y + 20, 48, 11, C0);
            say(x + 18, y + 22, note_name(d->played, n1), C3);
            break;
        case K_DROPPED: say(x + 18, y + 15, note_name(d->written, n1), C1); box(x + 16, y + 18, 21, 1, C1); say_r(x + 51, y + 3, "X", C1); break;
        case K_ADDED: say_r(x + 51, y + 3, "+", C0); box(x + 3, y + 20, 48, 11, C0); say(x + 18, y + 22, note_name(d->played, n1), C3); break;
        default: say(x + 18, y + 15, "--", C2); break;
        }
    }
}

/* the bars, rebuilt (16 steps on screen): a column a step. On top its note as it plays (inverted: a module changed it
 * or added it; struck through: written but not played); the pitch as a bar; under it how the step plays: velocity
 * as a bar (dotted: CHANCE below 100%), length as a line, a dot for a lock (CUTOFF, DECAY) */
static void view_cols(uint32_t ws)
{
    const track_t *tr = TR(ed());
    uint32_t r, s, len = track_len(ed()), lo = 127u, hi = 0u;
    const int32_t X = 8, CW = 14, PT = 48, PH = 58, w = CW - 1;
    for (s = 0; s < len; s++) {                         /* (the pitches it plays, as the bars) */
        const disp_t *d = &disp[ed()][s];
        uint32_t p = d->kind == K_NONE ? tr->note[s] : d->kind == K_DROPPED ? d->written : d->played;
        if (p <= 127u) { if (p < lo) lo = p; if (p > hi) hi = p; }
    }
    if (lo > hi) { lo = 48u; hi = 60u; }
    if (lo > 2u) lo -= 2u; else lo = 0;
    if (hi - lo < 12u) hi = lo + 12u;
    for (r = 0; r < 16u; r++) {
        uint32_t st = ws + r, p;
        const disp_t *d = &disp[ed()][st % MAXSTEP];
        int32_t x = X + (int32_t)r * CW, hp, k = d->kind, wrote = tr->note[st % MAXSTEP] <= 127u;
        int changed = k == K_CHANGED || k == K_ADDED, silent = k == K_DROPPED || (k == K_NONE && wrote);
        char n1[6], a[4], o[4], *q;
        if (st % 4u == 0u) box(x - 1, 25, 1, PT + PH - 25, C2);   /* (the beats) */
        if (st >= len) { box(x + w / 2, PT + PH - 1, 1, 1, C2); continue; }
        p = k == K_NONE ? tr->note[st] : k == K_DROPPED ? d->written : d->played;
        if (p > 127u) { say(x + w / 2 - 2, 31, "-", C2); }   /* (a rest) */
        else {
            note_name(p, n1);                           /* "C#3": "C#" over "3" */
            q = n1; a[0] = *q++; a[1] = 0;
            if (*q == '#') { a[1] = '#'; a[2] = 0; q++; }
            cat(o, q);
            if (changed) box(x, 25, w, 19, C0);
            say(x + (w - width(a) + 1) / 2, 27, a, changed ? C3 : silent ? C1 : C0);
            say(x + (w - width(o) + 1) / 2, 36, o, changed ? C3 : silent ? C1 : C0);
            if (silent) box(x, 34, w, 1, C1);           /* (struck through: it doesn't play) */
            hp = 2 + (int32_t)((p - lo) * (uint32_t)(PH - 3) / (hi - lo + 1u));
            if (silent) frame(x + 2, PT + PH - hp, w - 4, hp, C1);
            else if (k == K_ADDED) box(x + 4, PT + PH - hp, w - 8, hp, C0);
            else box(x + 2, PT + PH - hp, w - 4, hp, C0);
        }
        if (running && pos[ed()] == st) box(x, PT + PH + 2, w, 2, C0);   /* (playing) */
        if (wrote && k != K_ADDED) {                     /* how it plays: velocity, length, CHANCE, a lock */
            int32_t vh = 1 + (int32_t)tr->vel[st] * 29 / 127, yy, gw = (int32_t)tr->gate[st] * w / 16;
            for (yy = 0; yy < vh; yy++) if (!tr->miss[st] || !(yy & 1)) box(x + 2, 146 - yy, w - 4, 1, C1);
            box(x, 149, gw < 1 ? 1 : gw > w ? w : gw, 2, C0);
#ifndef RECESS
            if (tr->lockc[st] || tr->lockd[st] || lock_any(ed(), st)) box(x + w - 4, 112, 4, 4, C0);   /* (a square: locks) */
            if (stx[ed() % NTRACK].cond[st]) frame(x + 1, 112, 4, 4, C0);   /* (an outline: a condition) */
            if (stx[ed() % NTRACK].rtrig[st] & 7u) { box(x + w / 2 - 2, 112, 1, 4, C0); box(x + w / 2, 112, 1, 4, C0); }   /* (retrigs) */
#else
            if (tr->lockc[st] || tr->lockd[st]) box(x + w - 4, 112, 4, 4, C0);
#endif
        }
    }
}

static void step_info(uint32_t st, char *b)             /* "STEP 5: C3 > G3 BY SHIFT" */
{
    const disp_t *d = &disp[ed()][st % MAXSTEP];
    char n1[5], n2[5], *p = num(cat(b, "STEP "), st + 1u, 0);
    p = cat(p, ": ");
    switch (d->kind) {
    case K_WRITTEN: cat(p, note_name(d->played, n1)); break;
    case K_CHANGED: p = cat(cat(cat(p, note_name(d->written, n1)), " > "), note_name(d->played, n2)); cat(cat(p, " BY "), by_name(d->by)); break;
    case K_DROPPED: p = cat(cat(p, note_name(d->written, n1)), " DROPPED"); if (d->by) cat(cat(p, " BY "), by_name(d->by)); break;
    case K_ADDED: p = cat(cat(p, note_name(d->played, n1)), " ADDED"); if (d->by) cat(cat(p, " BY "), by_name(d->by)); break;
    default: cat(p, TR(ed())->note[st % MAXSTEP] <= 127u ? note_name(TR(ed())->note[st % MAXSTEP], n1) : "A REST"); break;
    }
}

/* the piano roll: a note name for every row, the written note an outline, what played solid (a line between them
 * when a module moved it), the selected step framed, the playing one marked below */
#ifndef RECESS
static void wr_line(char *b);
#endif
static void view_roll(uint32_t ws, uint32_t span)
{
    uint32_t lo = 127u, hi = 0u, s, len = track_len(ed()), c = TR(ed())->note[cursor % MAXSTEP];
    const int32_t top = 26, rh = 10, rows = 15, gx = 28, gw = 208;
    int32_t r, cw = gw / (int32_t)span;
    char b[48];
    if (cw < 1) cw = 1;
    for (s = 0; s < len; s++) {
        const disp_t *d = &disp[ed()][s];
        if (d->kind == K_NONE) continue;
        if (d->written <= 127u) { if (d->written < lo) lo = d->written; if (d->written > hi) hi = d->written; }
        if (d->played <= 127u) { if (d->played < lo) lo = d->played; if (d->played > hi) hi = d->played; }
    }
    if (c <= 127u) { if (c < lo) lo = c; if (c > hi) hi = c; }
    if (lo > hi) { lo = 48u; hi = 60u; }
    lo = (lo + hi) / 2u > 7u ? (lo + hi) / 2u - 7u : 0u;
    if (c <= 127u && c < lo) lo = c;                    /* (the selected step's note always in sight) */
    if (c <= 127u && c > lo + (uint32_t)rows - 1u) lo = c - (uint32_t)rows + 1u;
    if (lo > 113u) lo = 113u;
    for (r = 0; r < rows; r++) {
        uint32_t p = lo + (uint32_t)(rows - 1 - r), black = (0x54Au >> (p % 12u)) & 1u;
        int32_t y = top + r * rh;
        char n1[5];
        if (black) box(gx, y, gw, rh, C2);
        if (p % 12u == 0u) box(gx, y + rh - 1, gw, 1, C1);   /* a C: a line under its row */
        say(2, y + 2, note_name(p, n1), black ? C1 : C0);
    }
    for (s = 0; s < span && ws + s < len; s++) {
        uint32_t st = ws + s, top_p = lo + (uint32_t)rows - 1u;
        const disp_t *d = &disp[ed()][st];
        int32_t x = gx + (int32_t)s * cw, w = cw > 2 ? cw - 2 : 1;
        int32_t yw = d->written <= 127u && d->written >= lo && d->written <= top_p ? top + (int32_t)(top_p - d->written) * rh : -100;
        int32_t yp = d->played <= 127u && d->played >= lo && d->played <= top_p ? top + (int32_t)(top_p - d->played) * rh : -100;
        if (st % 4u == 0u && cw > 3) box(x, top, 1, rows * rh, C1);
        if (st == cursor) frame(x, top - 1, cw, rows * rh + 2, C0);   /* the selected step */
        switch (d->kind) {
        case K_WRITTEN: if (yp >= 0) box(x + 1, yp + 1, w, rh - 2, C0); break;
        case K_CHANGED:                                 /* (as it plays, marked: a line through it, as in the bars' names) */
            if (yp >= 0) { box(x + 1, yp + 1, w, rh - 2, C0); if (w > 4) box(x + 2, yp + rh / 2, w - 2, 1, C3); }
            break;
        case K_DROPPED: if (yw >= 0) { if (w > 2) frame(x + 1, yw + 1, w, rh - 2, C1); else box(x + 1, yw + 4, w, 1, C1); } break;
        case K_ADDED: if (yp >= 0) box(x + 1 + w / 4, yp + 2, w - w / 2 > 0 ? w - w / 2 : 1, rh - 4, C0); break;
        default:
            if (d->kind == K_NONE && TR(ed())->note[st] <= 127u) {   /* written but not played (no rhythm module here) */
                uint32_t q = TR(ed())->note[st];
                if (q >= lo && q <= top_p && w > 2) frame(x + 1, top + (int32_t)(top_p - q) * rh + 1, w, rh - 2, C1);
            }
            break;
        }
        if (running && pos[ed()] == st) box(x + 1, top + rows * rh + 2, w, 3, C0);
    }
    step_info(cursor, b);
#ifndef RECESS
    if (sec == S_SEQ && !on_kit() && page >= SP_WRITE) wr_line(b);   /* (WRITE: where in what was written) */
#endif
    say(4, 180, b, C0);
}

static int first_held(void)                             /* the first white key held, as a step; -1 none */
{
    uint32_t w;
    for (w = 0; w < 16u; w++) if (held_steps & (1u << w)) return (int)held_st[w];
    return -1;
}

/* ---- SEQ on the drum machine: its 8 lanes, a row each, the page of 16 steps; the chosen lane's steps on the keys ---- */
static void tune_str(char *b, uint32_t note)            /* a lane's step: its tune against the lane's own */
{
    int32_t d = (int32_t)note - 48;
    b[0] = 0;
    if (note > 127u) { cat(b, "-"); return; }
    if (!d) { cat(b, "AS SET"); return; }
    sgn(b, d);
}
static void kit_rows(int32_t y0, int32_t rh, uint32_t first)   /* the lanes: name, then the steps from first */
{
    uint32_t l, i;
    for (i = 0; i < 16u; i += 4u) box(77 + (int32_t)i * 10, y0 - 2, 1, (int32_t)NLANE * rh, C2);   /* (the beats) */
    for (l = 0; l < NLANE; l++) {
        const track_t *tr = TR(NTRACK + l);
        uint32_t t = NTRACK + l, len = track_len(t);
        int32_t y = y0 + (int32_t)l * rh;
        int ch = l == lane, mu = tr->mute != 0;
        char b[24], d[16];
        cat(cat(num(b, l + 1u, 0), " "), drum_of(l, d));
        if (rh < 12) {                                  /* (16 lanes: rows of 9) */
            if (ch) { box(2, y - 1, 73, rh, C0); say(4, y + 1, b, C3); }
            else say(4, y + 1, b, mu ? C2 : C0);
        } else if (ch) { box(2, y - 1, 73, rh - 2, C0); say(4, y + 2, b, C3); }
        else say(4, y + 2, b, mu ? C2 : C0);
        if (now_gate[t] && running) box(ch ? 70 : 70, y + 1, 3, rh - 6, ch ? C3 : C0);   /* (it sounds) */
        for (i = 0; i < 16u; i++) {
            uint32_t st = first + i;
            const disp_t *dp = &disp[t][st % MAXSTEP];
            int32_t x = 78 + (int32_t)i * 10, cy = y + 1, chh = rh - 5;
            uint16_t ink = mu ? C1 : C0;
            if (st >= len) { box(x + 4, cy + chh / 2, 1, 1, C2); continue; }
            switch (dp->kind) {
            case K_WRITTEN: case K_CHANGED: box(x, cy, 9, chh, tr->vel[st] < 70u ? C1 : ink); break;
            case K_ADDED: box(x + 2, cy + 2, 5, chh - 4, ink); break;   /* (a module's own hit) */
            case K_DROPPED: frame(x, cy, 9, chh, C1); break;
            default:
                if (tr->note[st] <= 127u) frame(x, cy, 9, chh, C1);   /* (written, no STEPS to play it) */
                else box(x + 4, cy + chh / 2, 1, 1, C1);
                break;
            }
            if (tr->flags[st] & ST_ACCENT && (dp->kind == K_WRITTEN || dp->kind == K_CHANGED)) box(x + 2, cy + 1, 5, 1, C3);
            if (running && pos[t] == st) frame(x - 1, cy - 1, 11, chh + 2, C0);
            if (ch && st == cursor) box(x, cy + chh + 1, 9, 2, C0);
        }
    }
}
static void paint_kit_seq(void)
{
#ifdef RECESS
    static const char *const F[] = {"PRESETS", "A STEP", "SEL+PRESETS", "LANE"};
#else
    static const char *const F[] = {"PRESETS", "A STEP", "ALGO", "LANE"};
#endif
    static const char *const FR[] = {"KEYS", "HIT THIS STEP", "SEL", "THE NEXT"};
    static const char *const FH[] = {"OCT-", "REMOVE THEM", "KNOBS", "SET THEM"};
    const track_t *tr = TR(ed());
    uint32_t len = track_len(ed()), st;
    char t[56], vals[4][16], b[48], *p;
    const char *names[4] = {0, 0, 0, 0}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    int h;
    if (page >= KP_N) page = KP_STEP;                   /* (from a synth track's later pages) */
    if (cursor >= len) cursor = len - 1u;
    h = first_held();
    st = h >= 0 ? (uint32_t)h : cursor;
    p = who(cat(t, "SEQ > "));
    if (rec_on) cat(p, " > STEP RECORD");
    header(t);
    step_map();
    pagedots(14, KP_N, page);
#ifdef RECESS
    kit_rows(26, 9, step_page * 16u);
#else
    kit_rows(26, 18, step_page * 16u);
#endif
    p = num(cat(b, "STEP "), st + 1u, 0);              /* the chosen lane's step, under the rows */
    if (tr->note[st] > 127u) cat(p, ": EMPTY");
#ifndef RECESS
    else if (LANE_SYNTH(lane)) { char v[8]; p = cat(cat(p, ": NOTE "), note_name(tr->note[st], v)); cat(num(cat(p, ", VELOCITY "), tr->vel[st], 0), ""); }
#endif
    else { char v[12]; tune_str(v, tr->note[st]); p = cat(cat(p, ": TUNE "), v); cat(num(cat(p, ", VELOCITY "), tr->vel[st], 0), ""); }
    say(4, 176, b, C0);
    p = cat(num(b, kit_used(), 0), "/");              /* (the kit's modules in use) */
    num(p, NKIT, 0);
    say_r(236, 176, b, C1);
    for (h = 0; h < 4; h++) vals[h][0] = 0;
    if (page == KP_STEP) {
        names[0] = "TUNE"; names[1] = "VELOCITY"; names[2] = "ACCENT"; names[3] = "CHANCE";
        tune_str(vals[0], tr->note[st]);
#ifndef RECESS
        if (LANE_SYNTH(lane)) { names[0] = "NOTE"; vals[0][0] = 0; if (tr->note[st] <= 127u) note_name(tr->note[st], vals[0]); else cat(vals[0], "-"); }
#endif
        if (tr->note[st] <= 127u) num(vals[1], tr->vel[st], 0); else cat(vals[1], "-");
        cat(vals[2], tr->flags[st] & ST_ACCENT ? "ON" : "OFF");
        cat(num(vals[3], 100u - (tr->miss[st] > 100u ? 100u : tr->miss[st]), 0), "%");
    } else if (page == KP_MORE) {
        names[0] = "LATE"; names[1] = "TONE"; names[2] = "DECAY";
        cat(num(vals[0], (uint32_t)tr->late[st] * 100u / 48u, 0), "%");
        if (tr->lockc[st]) num(vals[1], tr->lockc[st] - 1u, 0); else cat(vals[1], "AS SET");
        if (tr->lockd[st]) num(vals[2], tr->lockd[st] - 1u, 0); else cat(vals[2], "AS SET");
#ifndef RECESS
        if (LANE_SYNTH(lane)) {                         /* a synth lane: how long the note holds, in steps (up to 5) */
            uint32_t g = tr->gate[st] < 1u ? 1u : tr->gate[st];
            char *q = num(vals[3], g / 16u, 0);
            names[3] = "LENGTH";
            if (g % 16u) { q = cat(q, "."); num(q, (g % 16u) * 10u / 16u, 0); }
        }
#endif
#ifdef RECESS
    } else if (page == KP_TRIG) {                       /* the step's condition and retrig */
        uint32_t rt = tr->rtrig[st];
        int32_t f = (int8_t)tr->rfade[st];
        names[0] = "CONDITION"; names[1] = "COUNT"; names[2] = "RATE"; names[3] = "FADE";
        cond_name(tr->cond[st] % CD_N, vals[0]);
        if (rt & 7u) num(vals[1], (rt & 7u) + 1u, 0); else cat(vals[1], "OFF");
        cat(vals[2], RT_NAME[(rt >> 3) & 7u]);
        p = vals[3]; if (f > 0) *p++ = '+'; else if (f < 0) *p++ = '-';
        cat(num(p, (uint32_t)(f < 0 ? -f : f), 0), "%");
#endif
    } else {
#ifdef RECESS
        names[0] = "STEPS"; names[1] = "DIVIDER"; names[2] = "OUTPUT"; names[3] = "MUTE";
#else
        names[0] = "STEPS"; names[1] = "DIVIDER"; names[2] = "OUTPUT"; names[3] = "HOLD";
#endif
        num(vals[0], len, 0);
        div_name(tr->div, vals[1]);
        cat(vals[2], DEST_NAME[tr->dest & 3u]);
#ifdef RECESS
        cat(vals[3], tr->mute ? "ON" : "OFF");
#else
        cat(vals[3], !LANE_SYNTH(lane) ? "-" : tr->dest & LANE_HOLD ? "ON" : "OFF");
#endif
    }
    knob_row(KNOB_Y, names, values);
    if (held_steps && !rec_on) footer(FH, 4); else footer(rec_on ? FR : F, 4);
}

#ifndef RECESS
/* SEQ > WRITE: the knobs on its three pages (WR_N: the track's STEPS); what was written, 8 back (their seeds: the knobs
 * as they are now) */
static const uint8_t WR_KNOB[3][4] = {{WR_N, WR_DENS, WR_LEN, WR_RHY}, {WR_SCALE, WR_LOW, WR_RANGE, WR_SHAPE},
                                      {WR_REP, WR_VARY, WR_ACC, WR_SLIDE}};
static const char *const WR_KNAME[3][4] = {{"STEPS", "DENSITY", "LENGTH", "RHYTHM"}, {"SCALE", "LOW NOTE", "RANGE", "SHAPE"},
                                           {"REPEAT", "VARY", "ACCENTS", "SLIDES"}};
#define WR_BACK 8u
static struct { uint32_t seed[WR_BACK], sum; uint8_t n, pos, t; } wh = {{0}, 0, 0, 0, NTRACK};
static int wr_live(void) { return wh.n && wh.t == ed() && seq_write_sum(ed()) == wh.sum; }   /* (as written: no hand since) */
static void wr_again(void) { wh.sum = seq_write(ed(), wh.seed[wh.pos % WR_BACK]); }
static void wr_line(char *b)
{
    char *p = b;
    *p = 0;
    if (!wh.n || wh.t != ed()) { cat(p, "PRESETS OR SEL + SEQ WRITES THEM"); return; }
    p = num(cat(num(cat(p, "WRITE "), wh.pos + 1u, 0), " OF "), wh.n, 0);
    cat(p, wr_live() ? ": THE KNOBS REWRITE IT" : ", CHANGED SINCE");
}
static void wr_new(int32_t dir)                         /* PRESETS (SEL + SEQ: right): a new one, or forward again; left: back */
{
    uint32_t t = ed(), j;
    char b[40];
    if (wh.t != t) { wh.n = 0; wh.pos = 0; wh.t = (uint8_t)t; }
    if (dir < 0) {
        if (!wh.n) { toast("NOTHING WRITTEN YET: PRESETS RIGHT"); return; }
        if (!wh.pos) { toast("THE FIRST (SEL + OCT+: AS BEFORE IT)"); return; }
        wh.pos--;
    } else if (wh.pos + 1u < wh.n) wh.pos++;
    else {
        if (wh.n == WR_BACK) for (j = 0; j + 1u < WR_BACK; j++) wh.seed[j] = wh.seed[j + 1u];
        else wh.n++;
        wh.pos = (uint8_t)(wh.n - 1u);
        wh.seed[wh.pos] = seq_write_seed();
    }
    if (seq_write_sum(t) != wh.sum) seq_keep(t);       /* (the steps before, yours: SEL + OCT+) */
    wr_again();
    num(cat(num(cat(b, "WRITTEN: "), wh.pos + 1u, 0), " OF "), wh.n, 0);
    toast(b);
}
#endif

#ifndef RECESS
static void locks_pic(uint32_t st)                      /* SEQ > LOCKS: the step's locks, each with the track's own beside it */
{
    const track_t *tr = TR(ed());
    uint32_t e = tr->snd[S_ENGINE] < E_N ? tr->snd[S_ENGINE] : E_ANALOG, i, n, s, k = 0;
    uint8_t lp[VLK], lv[VLK];
    char b[48], a[16], *q;
    int32_t y = 28;
    q = num(cat(b, "STEP "), st + 1u, 0);
    cat(q, ": ITS OWN KNOBS");
    say(4, y, b, C0);
    say_r(236, y, "THE TRACK'S", C1);
    y += 14;
    box(4, y - 4, 232, 1, C2);
    n = lock_take(ed(), st, lp, lv, VLK);
    for (i = 0; i < n; i++, y += 12) {
        say(4, y, sound_param(e, lp[i])->name, C0);
        say(110, y, sound_value(e, lp[i], lv[i], a), C0);
        say_r(236, y, sound_value(e, lp[i], tr->snd[lp[i] % NS], a), C1);
    }
    if (!n) say_wrap(4, y, "NONE. HOLD THIS STEP, PRESS ENV (STILL HOLDING), TURN ANY KNOB: IT PLAYS THAT VALUE ON THIS STEP "
                           "ONLY. TURNED BACK TO THE TRACK'S, IT LETS GO. SELECT TURNS ENV'S PAGES.", C1, 38);
    for (s = 0; s < MAXSTEP; s++) k += lock_any(ed(), s);
    q = num(cat(b, "THE TRACK: "), stx[ed() % NTRACK].nlk, 0);
    q = num(cat(q, " OF "), NTLK, 0);
    q = num(cat(q, " LOCKS, ON "), k, 0);
    cat(q, k == 1u ? " STEP" : " STEPS");
    say(4, 180, b, C1);
}
#endif

static void paint_seq(void)
{
    static const char *const F[] = {"TAP", "SELECT", "PRESETS", "MOVE", "REC", "STEP RECORD"};
    static const char *const FR[] = {"KEYS", "A NOTE, THEN ON", "SEL", "A REST", "REC", "DONE"};
#ifdef RECESS
    static const char *const PG[SP_N] = {"STEP", "STEP", "STEP", "TRACK", "VIEW"};
#else
    static const char *const PG[SP_N] = {"STEP", "STEP", "STEP", "STEP", "TRACK", "VIEW", "WRITE", "WRITE NOTES", "WRITE MORE"};
#endif
    uint32_t span = note_span(), ws = win_start(ed(), span), len = track_len(ed());
    char t[48], vals[4][12], *p;
    const char *names[4] = {0, 0, 0, 0}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    int h;
    uint32_t st;
    if (on_kit()) { paint_kit_seq(); return; }          /* (RECESS: always) */
    if (cursor >= len) cursor = len - 1u;
    h = first_held();
    st = h >= 0 ? (uint32_t)h : cursor;
    p = who(cat(t, "SEQ > "));
    if (rec_on) cat(p, " > STEP RECORD");
    else if (page <= SP_LOCKS) { p = cat(p, " > STEP "); num(p, st + 1u, 0); }
    else { p = cat(p, " > "); cat(p, PG[page % SP_N]); }
    header(t);
    step_map();
    pagedots(14, SP_N, page);
#ifndef RECESS
    if (page == SP_LOCKS && !rec_on) locks_pic(st); else   /* (LOCKS: the step's, one a line) */
#endif
    switch (set.view) {
    case VIEW_LIST: view_list(ws); break;
    case VIEW_GRID: view_grid(ws); break;
    case VIEW_ROLL: view_roll(ws, span); break;
    default: {
        uint32_t s;
        int32_t bx = 22, bw = 214, ny = 178;
        if (span == 16u) {                              /* (16 on screen: a column a step, its note named) */
            char si[48];
            view_cols(ws);
            bx = 8; bw = 224; ny = 164;
            step_info(st, si);
#ifndef RECESS
            if (page >= SP_WRITE) wr_line(si);          /* (WRITE: where in what was written) */
#endif
            say(4, 180, si, C0);
        } else bars(ed(), 22, 26, 214, 146, ws, span, 0);   /* (zoomed out: the bars, too narrow for names) */
        for (s = 0; s < span && ws + s < len; s++) {    /* the numbers of the beats, and the cursor's */
            char b[4];
            uint32_t q = ws + s;
            int32_t x = bx + (int32_t)(s * (uint32_t)bw / span), cx;
            if (q % (span / 4u) != 0u && q != cursor) continue;
            num(b, q + 1u, 0);
            cx = x + (int32_t)((uint32_t)bw / 2u / span) - width(b) / 2;
            if (cx < 4) cx = 4;
            if (q == cursor) { box(cx - 2, ny - 2, width(b) + 4, 11, C1); say(cx, ny, b, C3); }
            else say(cx, ny, b, running && pos[ed()] == q ? C0 : C1);
        }
        break;
    }
    }
    for (h = 0; h < 4; h++) vals[h][0] = 0;
    {
        const track_t *tr = TR(ed());
        int on = tr->note[st] <= 127u;
        if (page == SP_STEP) {                          /* the selected step (or the ones held) */
            names[0] = "NOTE"; names[1] = "VELOCITY"; names[2] = "LENGTH"; names[3] = "ACCENT";
            if (on) { note_name(tr->note[st], vals[0]); num(vals[1], tr->vel[st], 0); cat(num(vals[2], tr->gate[st], 0), "/16"); }
            else { cat(vals[0], "REST"); cat(vals[1], "-"); cat(vals[2], "-"); }
            cat(vals[3], tr->flags[st] & ST_ACCENT ? "ON" : "OFF");
        } else if (page == SP_MORE) {
            names[0] = "SLIDE"; names[1] = "CHANCE"; names[2] = "LATE";
            cat(vals[0], tr->flags[st] & ST_SLIDE ? "ON" : "OFF");
            cat(num(vals[1], 100u - (tr->miss[st] > 100u ? 100u : tr->miss[st]), 0), "%");
            cat(num(vals[2], (uint32_t)tr->late[st] * 100u / 48u, 0), "%");
        }
#ifndef RECESS
        else if (page == SP_TRIG) {                     /* the step's condition and retrig (as RECESS's TRIG) */
            const stepx_t *x = &stx[ed() % NTRACK];
            uint32_t rt = x->rtrig[st];
            int32_t f = (int8_t)x->rfade[st];
            names[0] = "CONDITION"; names[1] = "COUNT"; names[2] = "RATE"; names[3] = "FADE";
            cond_name(x->cond[st] % CD_N, vals[0]);
            if (rt & 7u) num(vals[1], (rt & 7u) + 1u, 0); else cat(vals[1], "OFF");
            cat(vals[2], RT_NAME[(rt >> 3) & 7u]);
            p = vals[3]; if (f > 0) *p++ = '+'; else if (f < 0) *p++ = '-';
            cat(num(p, (uint32_t)(f < 0 ? -f : f), 0), "%");
        }
#endif
        else if (page == SP_LOCKS) {
            names[0] = "CUTOFF"; names[1] = "DECAY";
            if (tr->lockc[st]) num(vals[0], tr->lockc[st] - 1u, 0); else cat(vals[0], "AS SET");
            if (tr->lockd[st]) num(vals[1], tr->lockd[st] - 1u, 0); else cat(vals[1], "AS SET");
#ifndef RECESS
            {                                           /* CLEAR: every lock of the step (and these two) */
                uint32_t c = lock_n(ed(), st) + (tr->lockc[st] != 0) + (tr->lockd[st] != 0);
                names[3] = "CLEAR";
                if (c) cat(num(vals[3], c, 0), c > 1u ? " LOCKS" : " LOCK"); else cat(vals[3], "NONE");
            }
#endif
        } else if (page == SP_TRACK) {
            names[0] = "STEPS"; names[1] = "DIVIDER"; names[2] = "OUTPUT"; names[3] = "MUTE";
            num(vals[0], len, 0);
            div_name(tr->div, vals[1]);
            cat(vals[2], DEST_NAME[tr->dest & 3u]);
            cat(vals[3], tr->mute ? "ON" : "OFF");
        } else if (page == SP_VIEW) {
            names[0] = "VIEW"; names[1] = "ZOOM";
            cat(vals[0], VIEW_NAME[set.view % VIEW_N]);
            num(vals[1], 16u << zoom, 0);
        }
#ifndef RECESS
        else {                                          /* WRITE, WRITE NOTES, WRITE MORE: the track's own */
            uint32_t k, t = ed();
            for (k = 0; k < 4u; k++) {
                uint32_t i = WR_KNOB[(page - SP_WRITE) % 3u][k], v = i < WR_N ? wr_get(t, i) : len;
                names[k] = WR_KNAME[(page - SP_WRITE) % 3u][k];
                switch (i) {
                case WR_LEN: if (v >= WLEN_MIXED) cat(vals[k], "MIXED"); else cat(num(vals[k], v, 0), "/16"); break;
                case WR_RHY: cat(vals[k], RY_NAME[v % RY_N]); break;
                case WR_SCALE: cat(vals[k], v ? SCALE_NAME[(v - 1u) % NSCALE] : "THE KEY"); break;
                case WR_LOW: note_name(v, vals[k]); break;
                case WR_RANGE: cat(num(vals[k], v, 0), v > 1u ? " OCTAVES" : " OCTAVE"); break;
                case WR_SHAPE: cat(vals[k], SH_NAME[v % SH_N]); break;
                case WR_REP: if (WREP[v % WREP_N]) cat(num(vals[k], WREP[v % WREP_N], 0), " STEPS"); else cat(vals[k], "OFF"); break;
                case WR_DENS: case WR_VARY: case WR_ACC: case WR_SLIDE: cat(num(vals[k], v, 0), "%"); break;
                default: num(vals[k], v, 0); break;
                }
            }
        }
#endif
    }
    knob_row(KNOB_Y, names, values);
    {
#ifndef RECESS
        static const char *const FH[] = {"OCT-", "REMOVE", "KNOBS", "SET THEM", "ENV", "LOCKS"};   /* (ENV, still held: its locks) */
        static const char *const FW[] = {"PRESETS", "WRITE, LEFT: BACK", "SEL+OCT+", "UNDO"};
        if (page >= SP_WRITE && !held_steps && !rec_on) { footer(FW, 4); return; }
        if (held_steps && !rec_on) footer(FH, 6); else footer(rec_on ? FR : F, 6);
#else
        static const char *const FH[] = {"OCT-", "REMOVE THEM", "KNOBS", "SET THEM"};
        if (held_steps && !rec_on) footer(FH, 4); else footer(rec_on ? FR : F, 6);
#endif
    }
}

/* ---- EDIT and FX: a slot's module, page by page ---- */
static void slot_row(uint32_t kind, int32_t y, int chosen_idx)
{
    uint32_t i;
    int32_t x = kind == KIND_FX ? 18 : 46;
    say(4, y + 2, KIND_LABEL[kind], C1);
    for (i = 0; i < stack_size(kind); i++) {
        const slot_t *s = slot_of(ed(), kind, i);
        const char *label = s->type ? slot_info(kind, s->type)->name : "-";
        int32_t w = width(label) + 4;
        if (kind != KIND_FX && s->type && slot_before(ed(), kind, i) >= 0) { say(x, y + 2, link_name(kind, s), C1); x += width(link_name(kind, s)) + 3; }
        if ((int)i == chosen_idx) { box(x, y, w, 11, C0); say(x + 2, y + 2, label, C3); }
        else { frame(x, y, w, 11, s->type ? C1 : C2); say(x + 2, y + 2, label, s->type ? C0 : C1); }
        if (kind == KIND_FX && s->type && s->when != W_ON) box(x + w - 3, y + 1, 2, 2, (int)i == chosen_idx ? C3 : C0);   /* a WHEN mark */
        x += w + 3;
    }
    if (kind == KIND_FX && key_here()) {                /* the track's KEY, last: its own box at the end */
        int on = trk_lock[key_trk()] % KY_N != KY_FREE && lock_pcs(key_trk());
        if (keystage()) { box(214, y, 23, 11, C0); say(216, y + 2, "KEY", C3); }
        else { frame(214, y, 23, 11, on ? C1 : C2); say(216, y + 2, "KEY", on ? C0 : C1); }
    }
}

#include "oss_pics.inc"

/* ---- EDIT > CHAIN: every slot of the track, in the order it plays ---- */
static void paint_chain(void)
{
    static const char *const F[] = {"SELECT", "SLOT", "PRESETS", "MODULE", "EDIT", "PAGES"};
    uint32_t i, kind, idx;
    char t[48], *p, vals[4][12];
    const char *names[4] = {0, 0, 0, 0}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    const slot_t *s;
    const mod_info_t *mi;
    p = who(cat(t, "EDIT > ")); cat(p, " > CHAIN");
    header(t);
    for (i = 0; i < NSLOT; i++) {
        uint32_t k = i < NRH ? KIND_RH : i < NRH + NPI ? KIND_PI : KIND_FX, j = k == KIND_RH ? i : k == KIND_PI ? i - NRH : i - NRH - NPI;
        int32_t y = 15 + (int32_t)i * 12 + (k == KIND_PI ? 3 : k == KIND_FX ? 6 : 0);
        const slot_t *q = slot_of(ed(), k, j);
        int on = i == chain_pos % NSLOT;
        uint16_t fg = on ? C3 : C0, dim = on ? C3 : C1;
        char lb[16];
        if (on) box(2, y - 2, 236, 12, C0);
        num(cat(cat(lb, KIND_LABEL[k]), " "), j + 1u, 0);
        say(4, y, lb, dim);
        if (!q->type) { say(84, y, "-", dim); continue; }
        if (k != KIND_FX && slot_before(ed(), k, j) >= 0) say(58, y, link_name(k, q), dim);   /* how it joins the one before */
        say(84, y, slot_info(k, q->type)->name, fg);
        pic_mini(ed(), k, j, 138, y, fg, dim);           /* what it gave, step by step */
    }
    chosen(&kind, &idx);
    s = slot_of(ed(), kind, idx);
    mi = slot_info(kind, s->type);
    if (!s->type) say_wrap(4, 146, TX("EMPTY. PRESETS: PUT A MODULE HERE. SEL HELD: SELECT MOVES IT, PRESETS COPIES IT, ALGO COPIES IT TO ANOTHER TRACK"), C1, 38);
    else {
        box(4, 141, 232, 1, C2);
        pic_slot(ed(), kind, idx, 4, 145, 232, 44);      /* the chosen one's picture */
        for (i = 0; i < 4u && i < mi->np; i++) { names[i] = mi->p[i].name; fmt_slot(kind, s, i, vals[i]); }
        knob_row(KNOB_Y, names, values);
    }
    footer(F, 6);
}

static int keystage(void) { return sec == S_FX && f_slot == NFX && key_here(); }

/* FX > KEY: the track's last stage, every note into its key (what's in it lit, the key's own framed), the last pass */
static void paint_key(void)
{
    static const char *const F[] = {"BLACK KEYS", "FX 1-4, KEY", "PRESETS", "KEY"};
    static const char *const N[4] = {"KEY", "SPICE", "LIVE KEYS", ""};
    uint32_t t = key_trk(), lock = trk_lock[t] % KY_N, pcs = lock_pcs(t), key = pcs_of(key_now, mood_now), r2, m2, i, w0, pulled = 0, notes = 0;
    char h[40], vals[4][12], b[64], *p;
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    p = num(cat(h, "FX > TRACK "), t + 1u, 0);
    cat(p, on_kit() ? " > KEY (LANES)" : " > KEY");
    header(h);
    slot_row(KIND_FX, 14, -1);
    say(4, 30, KY_NAME[lock], C0);
    say_wrap(4, 44, TX("AFTER THE FX, EVERY NOTE OF THE TRACK INTO ITS KEY, AS THE KEY WALKS. SPICE: OFF THE BEAT, A NOTE "
                    "OUTSIDE MAY STAY."), C1, 38);
    p = cat(b, "INTO ");
    if (lock == KY_FREE) cat(b, "FREE: AS THE MODULES GIVE THEM");
    else if (lock == KY_CHORD) {
        p = cat(p, "THE CHORD NOW:");
        for (i = 0; i < 12u; i++) if (chord_mask >> i & 1u) p = cat(cat(p, " "), ROOT_NAME[i]);
    } else {
        lock_of(lock, key_now, mood_now, &r2, &m2);
        p = cat(cat(cat(p, ROOT_NAME[r2]), " "), SCALE_NAME[m2]);
        if (lock == KY_PENT) cat(p, ", 5");
    }
    say(4, 88, b, C0);
    for (i = 0; i < 12u; i++) {                         /* the notes: in it (lit), the key's (framed), neither (faint) */
        int32_t x = 12 + (int32_t)i * 18;
        uint32_t in = pcs ? pcs >> i & 1u : 1u, k = key >> i & 1u;
        if (in) box(x, 100, 16, 18, C0); else frame(x, 100, 16, 18, k ? C1 : C2);
        if (i == key_now % 12u) box(x, 120, 16, 2, C0);
        say(x + (ROOT_NAME[i][1] ? 2 : 5), 106, ROOT_NAME[i], in ? C3 : k ? C1 : C2);
    }
    say(4, 128, "LIT: IN IT. FRAMED: THE KEY ONLY", C1);
    box(4, 142, 232, 1, C2);
    w0 = win_start(ed(), 16);                           /* the last pass: each note as it played, pulled ones lit */
    for (i = 0; i < 16u; i++) {
        uint32_t st = w0 + i;
        const disp_t *d;
        int32_t x = 8 + (int32_t)i * 14;
        if (st >= track_len(ed())) break;
        d = &disp[ed()][st];
        if (d->kind == K_NONE || d->kind == K_DROPPED) { box(x + 4, 160, 4, 1, C2); continue; }
        notes++;
        if (d->by == BY_KEY) { pulled++; box(x, 150, 12, 16, C0); }
        else frame(x, 150, 12, 16, C1);
    }
    p = num(cat(b, "PULLED IN: "), pulled, 0);
    p = num(cat(p, " OF "), notes, 0);
    cat(p, " NOTES THIS PASS");
    say(4, 172, b, C1);
    for (i = 0; i < 4u; i++) vals[i][0] = 0;
    cat(vals[0], KY_NAME[lock]);
    cat(num(vals[1], trk_spice[t], 0), "%");
    cat(vals[2], trk_live[t] ? "FREE" : "LOCKED");
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

static void paint_slots(void)
{
    static const char *const FE[] = {"BLACK KEYS", "SLOT", "PRESETS", "MODULE"};
    static const char *const FF[] = {"BLACK KEYS", "FX 1-4, KEY", "PRESETS", "MODULE"};
    uint32_t kind, idx, what, kp, n, i;
    const slot_t *s;
    const mod_info_t *mi;
    char t[64], vals[4][12], *p;
    const char *names[4] = {0, 0, 0, 0}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    int32_t y0 = sec == S_FX ? 30 : 44, y;
    chosen(&kind, &idx);
    s = slot_of(ed(), kind, idx);
    mi = slot_info(kind, s->type);
    n = slot_pages(page, &what, &kp);
    p = cat(t, sec == S_FX ? "FX > " : "EDIT > ");
    p = on_kit() ? num(cat(p, "LANE "), lane + 1u, 0) : num(cat(p, "TRACK "), sel + 1u, 0);
    p = cat(p, " > ");
    p = cat(p, KIND_LABEL[kind]);
    p = cat(p, " ");
    p = num(p, idx + 1u, 0);
    if (what == PG_LINK) cat(p, " > LINK");
    else if (what == PG_FEEL) cat(cat(p, " > "), XPAGE[kind]);
    else if (what == PG_WHEN) cat(p, " > WHEN");
    else if (what == PG_HOW) cat(p, " > HOW");
    else if (what == PG_KNOBS && kp) { p = cat(p, " > KNOBS "); num(p, kp + 1u, 0); }
    header(t);
    if (sec == S_FX) slot_row(KIND_FX, 14, (int)idx);
    else { slot_row(KIND_RH, 14, kind == KIND_RH ? (int)idx : -1); slot_row(KIND_PI, 28, kind == KIND_PI ? (int)idx : -1); }
    say(4, y0, s->type ? mi->name : "EMPTY", C0);
    pagedots(y0 + 1, n, page);
    y = y0 + 14;
    for (i = 0; i < 4u; i++) vals[i][0] = 0;
    switch (what) {
    case PG_EMPTY: {
        char b[240], *q = cat(b, "NOTHING HERE. TURN PRESETS TO PUT ONE OF ");
        q = num(q, npick(kind) - 1u, 0);
        q = cat(q, " MODULES IN THIS SLOT: ");
        for (i = 1; i < npick(kind); i++) {
            if (q - b > 170) { q = cat(q, "AND "); q = num(q, npick(kind) - i, 0); cat(q, " MORE."); break; }
            q = cat(q, slot_info(kind, mod_at(kind, i))->name); q = cat(q, i + 1u < npick(kind) ? ", " : ".");
        }
        say_wrap(4, y, b, C1, 38);
        break;
    }
    case PG_KNOBS: {                                    /* a line on it, its picture, what it gave */
        char ab[44];
        brief(mi->about, ab);
        say(4, y, ab, C1);
        pic_slot(ed(), kind, idx, 4, y + 13, 232, 166 - (y + 13));
        box(4, 168, 232, 1, C2);
        pic_strip(ed(), kind, idx, 4, 172, 232);
        for (i = 0; i < 4u; i++) {
            uint32_t pi = kp * 4u + i;
            if (pi >= mi->np) continue;
            names[i] = mi->p[pi].name;
            fmt_slot(kind, s, pi, vals[i]);
        }
        break;
    }
    case PG_FEEL: {
        const uint8_t *x = TR(ed())->xtra[slot_index(kind, idx)];
        y = say_wrap(4, y, XABOUT[kind], C1, 38) + 4;
        box(4, y, 232, 1, C2);
        bars(ed(), 8, y + 6, 224, 176 - y - 6, win_start(ed(), 16), 16, 1);
        for (i = 0; i < 4u; i++) if (XNAME[kind][i][0]) { names[i] = XNAME[kind][i]; xtra_fmt(kind, x, i, vals[i]); }
        break;
    }
    case PG_LINK: {
        uint32_t a = (uint32_t)slot_before(ed(), kind, idx), l;
        names[0] = "LINK"; names[1] = "BOTH WAYS"; names[2] = "AMOUNT";
        cat(vals[0], link_name(kind, s));
        cat(vals[1], s->cross ? "ON" : "OFF");
        cat(num(vals[2], s->amount, 0), "%");
        if (kind == KIND_RH) {                          /* every link, with what it would play */
            static const char *const ABOUT[L_RN] = {"EITHER PLAYS", "ONLY WHERE BOTH HIT", "WHERE EXACTLY ONE HITS",
                                                    "A, EXCEPT WHERE B HITS", "B FLIPS A'S STEPS, FOR GOOD"};
            uint8_t ha[16], hb[16];
            uint32_t st;
            rhythm_preview(ed(), a, ha, 16);
            rhythm_preview(ed(), idx, hb, 16);
            for (l = 0; l < L_RN; l++) {
                int on = s->link % L_RN == l;
                uint16_t fg = on ? C3 : C0, dim = on ? C3 : C1;
                if (on) box(2, y - 2, 236, 22, C0);
                say(6, y, RLINK_NAME[l], fg);
                say(40, y, ABOUT[l], dim);
                for (st = 0; st < 16u; st++) {
                    int hit = l == L_OR ? ha[st] || hb[st] : l == L_AND ? ha[st] && hb[st] : l == L_XOR ? ha[st] != hb[st] : l == L_NOT ? ha[st] && !hb[st] : -1;
                    int32_t xx = 40 + (int32_t)st * 7;
                    if (hit < 0) { if (st == 0) say(40, y + 10, "EVOLVES: NEVER THE SAME TWICE", dim); }
                    else if (hit) box(xx, y + 10, 6, 7, fg);
                    else box(xx + 3, y + 16, 1, 1, dim);
                }
                y += 24;
            }
        } else {
            static const char *const ABOUT[L_PN] = {"B MOVES A'S NOTES (FROM ITS BASE)", "THEY TAKE TURNS, NOTE BY NOTE",
                                                    "B CHOOSES WHICH WRITTEN NOTE", "B REWRITES A'S NOTES OVER TIME"};
            for (l = 0; l < L_PN; l++) {
                int on = s->link % L_PN == l;
                if (on) box(2, y - 2, 236, 12, C0);
                say(6, y, PLINK_NAME[l], on ? C3 : C0);
                say(40, y, ABOUT[l], on ? C3 : C1);
                y += 15;
            }
            say_wrap(4, y + 6, TX("A: THE PITCH MODULE BEFORE IT. BOTH WAYS: A CHANGES B TOO"), C1, 38);
        }
        break;
    }
    case PG_WHEN: {
        static const char *const ABOUT[W_N] = {"EVERY TIME", "SOME PASSES, BY CHANCE", "EVERY NTH PASS", "WHILE FILL IS HELD",
                                               "IN TURNS WITH THE NEXT FX"};
        uint32_t l;
        names[0] = "WHEN"; names[1] = "EVERY"; names[2] = "CHANCE";
        cat(vals[0], WHEN_NAME[s->when % W_N]);
        num(vals[1], s->every, 0);
        cat(num(vals[2], s->chance, 0), "%");
        say(4, y, "WHEN IT ACTS", C1);
        y += 13;
        for (l = 0; l < W_N; l++) {
            int on = s->when % W_N == l;
            if (on) box(2, y - 2, 236, 12, C0);
            say(6, y, WHEN_NAME[l], on ? C3 : C0);
            say(72, y, ABOUT[l], on ? C3 : C1);
            y += 15;
        }
        break;
    }
    default: {                                          /* HOW: all of it, and what modulates it */
        uint32_t r, any = 0;
        y = say_wrap(4, y, mi->about, C1, 38) + 4;
        for (i = 0; i < mi->np; i++) {
            char v[28], lv[12];
            uint16_t d = dest_slot(ed(), slot_index(kind, idx), i);
            fmt_slot(kind, s, i, v);
            say(4, y, mi->p[i].name, C0);
            if (dest_routes(d)) {                       /* as set > as it plays now */
                char *e = v;
                fmt_value(mi, i, dest_live(d), lv);
                while (*e) e++;
                cat(cat(e, " > "), lv);
                box(76, y - 1, 9, 9, C1); say(78, y, "M", C3);
            }
            say_r(236, y, v, C0);
            y += 10;
        }
        y += 6;
        say(4, y, "MODULATION INTO IT", C1);
        y += 11;
        for (r = 0; r < NROUTE && y < 218; r++) {
            const route_t *rt = &routes[r];
            char nm[16], b2[40], *q = b2;
            if (!rt->src || (rt->dest & 0xFFF0u) != (dest_slot(ed(), slot_index(kind, idx), 0) & 0xFFF0u) || (rt->dest & 15u) >= 8u) continue;
            q = cat(q, mod_name(rt->src - 1u, nm)); q = cat(q, " > "); cat(q, (rt->dest & 7u) < mi->np ? mi->p[rt->dest & 7u].name : "?");
            say(4, y, b2, C0);
            amount_str(b2, rt->amount);
            say_r(236, y, b2, C0);
            y += 10; any = 1;
        }
        if (!any) say_wrap(4, y, TX("NONE. HOLD LFO AND TURN ONE OF ITS KNOBS"), C1, 38);
        footer(sec == S_FX ? FF : FE, 4);
        return;                                         /* (no knobs on this page) */
    }
    }
    if (what != PG_EMPTY) knob_row(KNOB_Y, names, values);
    footer(sec == S_FX ? FF : FE, 4);
}

/* ---- LFO: the modulators, their routes, where they go ---- */
#define NPART (NSEQ + 1u + NMOD)                         /* where a route can go: 8 tracks (their voices too), 8 drum lanes, the clock, 8 modulators */
static int part_ok(uint32_t p) { return p < NTRACK || p >= NSEQ || kit_track() < NTRACK; }   /* (lanes: with a drum machine) */
static void part_name(uint32_t part, char *b)
{
    if (part < NTRACK) num(cat(b, "TRACK "), part + 1u, 0);
    else if (part < NSEQ) num(cat(b, "LANE "), part - NTRACK + 1u, 0);
    else if (part == NSEQ) cat(b, "CLOCK");
    else mod_name(part - NSEQ - 1u, b);
}
static int filled_slot(uint32_t t, uint32_t m, uint32_t *kind, uint32_t *idx)   /* the m-th filled slot of track t */
{
    uint32_t k, i;
    for (k = 0; k < 3u; k++)
        for (i = 0; i < stack_size(k); i++)
            if (slot_of(t, k, i)->type && m-- == 0u) { *kind = k; *idx = i; return 1; }
    return 0;
}
static uint32_t filled(uint32_t t) { return stack_used(t, KIND_RH) + stack_used(t, KIND_PI) + stack_used(t, KIND_FX); }
static uint32_t snd_pages(uint32_t t, const spage_t **pg)   /* a track's sound's pages */
{
    uint32_t n, e = TR(t)->snd[S_ENGINE];
#ifdef RECESS
    uint32_t was = drum_ctx_now();
    if (t >= NTRACK) drum_ctx(lanes[(t - NTRACK) % NLANE].snd[D_DRUM]);
    *pg = t >= NTRACK ? lane_pages(&n) : sound_pages(e < E_N ? e : 0u, &n);
    drum_ctx(was);
    return n;
#else
    *pg = t >= NTRACK && e == E_DRUMS ? lane_pages(&n) : sound_pages(e < E_N ? e : 0u, &n);   /* (a synth lane: its engine's) */
    if (t >= NTRACK && e != E_DRUMS && n > 1u && (*pg)[n - 1u].pic == PIC_MORPH) n--;
    return n;
#endif
}
static uint32_t part_modules(uint32_t part)            /* a track: its steps, its modules, its sound's pages */
{
    const spage_t *pg;
    return part < NSEQ ? 1u + filled(part) + snd_pages(part, &pg) : 1u;
}
static void module_name(uint32_t part, uint32_t m, char *b)
{
    uint32_t kind, idx;
    b[0] = 0;
    if (part < NSEQ) {
        if (m == 0u) cat(b, "STEPS, DIVIDER");
        else if (m <= filled(part) && filled_slot(part, m - 1u, &kind, &idx)) cat(b, slot_info(kind, slot_of(part, kind, idx)->type)->name);
        else { const spage_t *pg; uint32_t np = snd_pages(part, &pg); cat(b, pg[(m - 1u - filled(part)) % np].name); }
    } else if (part == NSEQ) cat(b, "TEMPO, SWING");
    else cat(b, MOD_INFO[mods[part - NSEQ - 1u].type].name);
}
static uint32_t module_knobs(uint32_t part, uint32_t m, uint16_t *out)   /* its destinations */
{
    uint32_t n = 0, j, kind, idx;
    if (part < NSEQ) {
        if (m == 0u) {
            for (j = 0; j < 3u; j++) out[n++] = (uint16_t)(0x2000u | part << 4 | j);
        } else if (m <= filled(part) && filled_slot(part, m - 1u, &kind, &idx)) {
            const slot_t *s = slot_of(part, kind, idx);
            uint32_t si = slot_index(kind, idx);
            for (j = 0; j < slot_info(kind, s->type)->np; j++) out[n++] = dest_slot(part, si, j);
            if (kind != KIND_FX && slot_before(part, kind, idx) >= 0) { out[n++] = dest_slot(part, si, DP_LINK); out[n++] = dest_slot(part, si, DP_AMOUNT); }
            if (kind == KIND_FX) for (j = 0; j < 3u; j++) out[n++] = dest_slot(part, si, DP_WHEN + j);
        } else {
            const spage_t *pg;
            uint32_t np = snd_pages(part, &pg), q = (m - 1u - filled(part)) % np;
            for (j = 0; j < 4u; j++) if (pg[q].p[j] < NS && pg[q].p[j] != S_ENGINE) out[n++] = (uint16_t)(0x4000u | part << 6 | pg[q].p[j]);
        }
    } else if (part == NSEQ) { out[n++] = 0x3000u; out[n++] = 0x3001u; }
    else { uint32_t mm = part - NSEQ - 1u; for (j = 0; j < MOD_INFO[mods[mm].type].np; j++) out[n++] = (uint16_t)(0x5000u | mm << 4 | j); }
    return n;
}
static void where_of(uint32_t dest, uint32_t *part, uint32_t *m, uint32_t *k)   /* a destination's part, module, knob */
{
    uint32_t p, mm, j, n;
    uint16_t list[16];
    for (p = 0; p < NPART; p++)
        for (mm = 0; mm < part_modules(p) && part_ok(p); mm++)
            for (j = 0, n = module_knobs(p, mm, list); j < n; j++)
                if (list[j] == dest) { *part = p; *m = mm; *k = j; return; }
    *part = ed(); *m = 0; *k = 0;
}
static const char *knob_name(uint32_t d, char *b)      /* a destination's knob, by its own name */
{
    static const char *const TW[3] = {"STEPS", "DIVIDER", "MUTE"};
    uint32_t c = d & 15u;
    b[0] = 0;
    switch (d >> 12) {
    case 1: {
        const slot_t *s = slot_of(DS_T(d), ((d >> 4) & 15u) < NRH ? KIND_RH : ((d >> 4) & 15u) < NRH + NPI ? KIND_PI : KIND_FX,
                                  ((d >> 4) & 15u) < NRH ? ((d >> 4) & 15u) : ((d >> 4) & 15u) < NRH + NPI ? ((d >> 4) & 15u) - NRH : ((d >> 4) & 15u) - NRH - NPI);
        uint32_t kind = ((d >> 4) & 15u) < NRH ? KIND_RH : ((d >> 4) & 15u) < NRH + NPI ? KIND_PI : KIND_FX;
        if (c < 8u) cat(b, c < slot_info(kind, s->type)->np ? slot_info(kind, s->type)->p[c].name : "");
        else cat(b, c == DP_LINK ? "LINK" : c == DP_AMOUNT ? "LINK AMOUNT" : c == DP_WHEN ? "WHEN" : c == DP_EVERY ? "EVERY" : "CHANCE");
        break;
    }
    case 2: cat(b, TW[c % 3u]); break;
    case 3: cat(b, c ? "SWING" : "TEMPO"); break;
    case 4: { uint32_t e = TR((d >> 6) & 63u)->snd[S_ENGINE]; cat(b, sound_param(e < E_N ? e : 0u, d & 63u)->name); break; }
    case 5: cat(b, MOD_INFO[mods[(d >> 4) & 7u].type].p[c & 7u].name); break;
    default: break;
    }
    return b;
}

static uint32_t mod_routes(uint32_t *list)              /* the routes from the modulator shown */
{
    uint32_t r, n = 0;
    for (r = 0; r < NROUTE; r++) if (routes[r].src == mod_sel + 1u) list[n++] = r;
    return n;
}
static uint32_t dest_track(uint32_t d)                  /* the track a destination moves (a lane's: the LANES track); NTRACK: none */
{
    uint32_t t = NSEQ;
    switch (d >> 12) {
    case 1: t = DS_T(d); break;
    case 2: t = (d >> 4) & 63u; break;
    case 4: t = (d >> 6) & 63u; break;
    default: return NTRACK;
    }
    if (t >= NSEQ) return NTRACK;
#ifdef RECESS
    return t >= NTRACK ? t - NTRACK : NSEQ;              /* (RECESS: by lane, 0-15) */
#else
    return t < NTRACK ? t : kit_track();
#endif
}
static const char *ros_name(uint32_t d, char *b)        /* a ROSTER row's where: a sound's knob without its page; showing
                                                         * one track's, without the track */
{
    char *p = b, *q;
    if ((d >> 12) == 4u) {
        uint32_t t = (d >> 6) & 63u, e = TR(t % NSEQ)->snd[S_ENGINE];
        if (!ros_filter) p = cat(num(cat(b, t < NTRACK ? "TRACK " : "LANE "), t < NTRACK ? t + 1u : t - NTRACK + 1u, 0), " ");
        cat(p, sound_param(e < E_N ? e : 0u, d & 63u)->name);
        return b;
    }
    dest_name(d, b);
    if (ros_filter && (b[0] == 'T' || b[0] == 'L')) {   /* ("TRACK 2 EUCLID PULSES": "EUCLID PULSES") */
        for (q = b; *q && *q != ' '; q++) ;
        if (*q) for (q++; *q && *q != ' '; q++) ;
        if (*q) { q++; while ((*p++ = *q++) != 0) ; }
    }
    return b;
}
static uint32_t ros_key(const route_t *r)               /* (its place: by modulator, then track, then where) */
{
    return (uint32_t)r->src << 24 | dest_track(r->dest) << 16 | r->dest;
}
static uint32_t ros_list(uint32_t *list)                /* the ROSTER: every route (SEL + a black key: one track's), by
                                                         * modulator, then track, then where */
{
    uint32_t r, n = 0, i, j;
    for (r = 0; r < NROUTE; r++)
        if (routes[r].src && (!ros_filter || dest_track(routes[r].dest) == ros_filter - 1u)) {
            for (i = n; i > 0u; i--) {                  /* (in its place as it goes in) */
                if (ros_key(&routes[list[i - 1u]]) <= ros_key(&routes[r])) break;
                list[i] = list[i - 1u];
            }
            list[i] = r;
            n++;
        }
    if (ros_r == NROUTE) return n;                      /* (the NEW row) */
    for (j = 0; j < n; j++) if (list[j] == ros_r) return n;
    ros_r = (uint8_t)(n ? list[0] : NROUTE);            /* (none chosen yet, or it's gone or filtered out: the first) */
    return n;
}
static uint32_t ros_at(const uint32_t *list, uint32_t n) /* the chosen route's row (n: NEW) */
{
    uint32_t i;
    for (i = 0; i < n; i++) if (list[i] == ros_r) return i;
    return n;
}
static void ros_pick(int32_t by)                        /* PRESETS (KNOB 4): the next route up or down the ROSTER */
{
    uint32_t list[NROUTE], n = ros_list(list);
    int32_t i = clampi((int32_t)ros_at(list, n) + by, 0, (int32_t)n);
    ros_r = (uint8_t)((uint32_t)i < n ? list[i] : NROUTE);
    if (ros_r < NROUTE) mod_sel = routes[ros_r].src - 1u;   /* (LFO held + a knob: from this one) */
    else mod_sel = (ros_src - 1u) % NMOD;
}
static uint16_t where_default(void)
{
    uint32_t kind, idx;
    int32_t lo, hi;
    uint32_t m;
    if (where_new && dest_range(where_new, &lo, &hi)) return where_new;
    for (m = 0; filled_slot(ed(), m, &kind, &idx); m++)  /* the track's first module with knobs */
        if (slot_info(kind, slot_of(ed(), kind, idx)->type)->np) return dest_slot(ed(), slot_index(kind, idx), 0);
    {
        uint32_t e = env_engine();
        return (uint16_t)(0x4000u | ed() << 6 | (e == E_FM ? F_BRIGHT : e == E_DRUMS ? D_TONE : e == E_RESON ? R_BRIGHT : e == E_TEXTURE ? TX_TONE
                                                 : e == E_CHIP ? CP_VIB : e == E_WEST ? WC_FOLD : e == E_ORGAN ? OR_TONE : A_CUTOFF));
    }
}

/* LFO's first page: the ROSTER, every route a row (by modulator, then where): its modulator, where it goes (cut to
 * fit; the chosen one's whole above the knobs), its amount, and a bar of what it does now. EDIT: WHERE over it */
static void paint_roster(void)
{
    static const char *const F[] = {"EDIT", "WHERE", "SEL+EDIT", "REMOVE"};
    static const char *const FW[] = {"EDIT", "THE ROSTER", "BLACK KEYS", "MODULATOR"};
    uint32_t list[NROUTE], n = ros_list(list), at = ros_at(list, n), first, i;
    char t[64], b[64], nm[16], vals[4][24], *p;
    const char *names[4] = {"SOURCE", "AMOUNT", "VIA", "ROUTE"}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    const route_t *rt = ros_r < NROUTE ? &routes[ros_r] : 0;
    int32_t y, dx = 60;
    p = cat(t, "LFO > ROSTER");
    if (where_on) cat(p, " > WHERE");
#ifdef RECESS
    else if (ros_filter) { p = cat(p, " > LANE "); num(p, ros_filter, 0); }
#else
    else if (ros_filter) { p = cat(p, " > TRACK "); num(p, ros_filter, 0); }
#endif
    header(t);
    for (i = 0; i < 4u; i++) vals[i][0] = 0;
    if (where_on) {                                     /* WHERE the chosen route goes (a new one: would go) */
        uint32_t part, mo, k;
        uint16_t d = rt ? rt->dest : where_default();
        where_of(d, &part, &mo, &k);
        say(4, 24, rt ? "THIS ROUTE GOES TO" : "A NEW ROUTE WOULD GO TO", C1);
        say_wrap(4, 36, dest_name(d, b), C0, 38);
        say_wrap(4, 62, rt ? TX("PART, MODULE AND KNOB MOVE IT. EDIT: BACK TO THE ROSTER.")
                           : TX("PART, MODULE AND KNOB PICK WHERE. TURN AMOUNT TO MAKE IT."), C1, 38);
        names[0] = "PART"; names[1] = "MODULE"; names[2] = "KNOB"; names[3] = "AMOUNT";
        part_name(part, vals[0]);
        module_name(part, mo, vals[1]);
        knob_name(d, vals[2]);
        if (rt) amount_str(vals[3], rt->amount); else cat(vals[3], "0%");
        knob_row(KNOB_Y, names, values);
        footer(FW, 2);
        return;
    }
    first = at < 7u ? 0u : at - 6u;                    /* (13 rows: the chosen one kept off the bottom) */
    if (first + 13u > n + 1u) first = n + 1u > 13u ? n + 1u - 13u : 0u;
    {                                                   /* (where starts after the widest modulator shown) */
        int32_t wmax = 0;
        for (i = first; i < n && i < first + 13u; i++) { int32_t w = width(mod_name(routes[list[i]].src - 1u, nm)); if (w > wmax) wmax = w; }
        dx = 5 + wmax + 7;
    }
    for (i = first; i <= n && i < first + 13u; i++) {
        int on = i == at;
        uint16_t c = on ? C3 : C0;
        y = 16 + (int32_t)(i - first) * 11;
        if (on) box(2, y - 2, 236, 11, C0);
        if (i == n) {                                   /* the NEW row */
            p = cat(b, "+ NEW: ");
            mod_name((ros_src - 1u) % NMOD, p);
            say(5, y, b, on ? C3 : C1);
            continue;
        }
        {
            const route_t *r = &routes[list[i]];
            int32_t v = mods[r->src - 1u].type && r->amount ? (int32_t)mod_out[r->src - 1u] : 0, w = v * 11 / 32767;
            uint32_t room;
            if (r->amount < 0) w = -w;                  /* (now: the modulator's move, as the amount turns it) */
            if (!r->amount || !mods[r->src - 1u].type) c = on ? C3 : C1;   /* (doing nothing: dimmed) */
            say(5, y, mod_name(r->src - 1u, nm), c);
            amount_str(b, r->amount);
            say_r(208, y, b, c);
            room = (uint32_t)(208 - width(b) - 6 - dx) / 6u;   /* (where: what fits between, cut with ..) */
            ros_name(r->dest, b);
            if ((uint32_t)(width(b) + 1) / 6u > room && room > 2u) { b[room - 2u] = '.'; b[room - 1u] = '.'; b[room] = 0; }
            say(dx, y, b, c);
            box(225, y, 1, 7, on ? C3 : C2);           /* (a bar out from the middle) */
            if (w > 0) box(226, y + 1, w, 5, on ? C3 : C0);
            else if (w < 0) box(225 + w, y + 1, -w, 5, on ? C3 : C0);
        }
    }
    y = 16 + 13 * 11 + 2;
    box(2, y - 2, 236, 1, C2);
    if (rt) {                                           /* the chosen one, whole */
        p = cat(cat(b, mod_name(rt->src - 1u, nm)), " > ");
        dest_name(rt->dest, p);
        while (*p) p++;
        if (rt->via) cat(cat(p, " VIA "), mod_name(rt->via - 1u, nm));
        say_wrap(4, y + 2, b, C0, 38);
        mod_name(rt->src - 1u, vals[0]);
        amount_str(vals[1], rt->amount);
        if (rt->via) mod_name(rt->via - 1u, vals[2]); else cat(vals[2], "NONE");
        cat(num(cat(num(vals[3], at + 1u, 0), " OF "), n, 0), "");
    } else {
#ifdef RECESS
#define ROS_ONE "LANE"
#else
#define ROS_ONE "TRACK"
#endif
        say_wrap(4, y + 2, n ? TX("A NEW ROUTE: EDIT PICKS WHERE, AMOUNT MAKES IT. SEL + A BLACK KEY: ONE ") ROS_ONE "'S"
                             : ros_filter ? "NOTHING MOVES THIS " ROS_ONE TX(". SEL + ITS BLACK KEY: ALL OF THEM")
                                          : TX("NO ROUTES YET: HOLD LFO AND TURN ANY KNOB, OR EDIT HERE FOR WHERE"), C1, 38);
        mod_name((ros_src - 1u) % NMOD, vals[0]);
        cat(vals[1], "0%"); cat(vals[2], "NONE"); cat(vals[3], "NEW");
    }
    knob_row(KNOB_Y, names, values);
    footer(F, 4);
}

static void paint_lfo(void)
{
    static const char *const F[] = {"BLACK KEYS", "MODULATOR", "PRESETS", "TYPE"};
    uint32_t m, list[NROUTE], nr, i;
    char t[64], nm[16], vals[4][24], b[48], *p;
    const char *names[4] = {0, 0, 0, 0}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    int32_t y;
    if (page == 0u) { paint_roster(); return; }
    p = cat(t, "LFO > ");
    p = cat(p, mod_name(mod_sel, nm));
    if (page >= 2u) { p = cat(p, " > STEPS "); p = num(p, (page - 2u) * 4u + 1u, 0); p = cat(p, "-"); num(p, (page - 2u) * 4u + 4u, 0); }
    header(t);
    for (m = 0; m < NMOD; m++) {                        /* the eight, as they play */
        int32_t x = 4 + (int32_t)(m % 4u) * 59, yy = 14 + (int32_t)(m / 4u) * 40;
        char n[4] = {(char)('1' + m), 0, 0, 0};
        box(x, yy, 55, 10, m == mod_sel ? C0 : C1);
        box(x, yy, 7, 10, m == mod_sel ? C3 : C0);
        frame(x, yy, 55, 38, m == mod_sel ? C0 : C2);
        say(x + 1, yy + 2, n, m == mod_sel ? C0 : C3);
        say(x + 8, yy + 2, MOD_INFO[mods[m].type].name, C3);
        if (mods[m].type) trace(m, x + 2, yy + 12, 51, 24, C0);
        else say(x + 9, yy + 20, "-", C1);
    }
    pagedots(97, npages(), page);
    for (i = 0; i < 4u; i++) vals[i][0] = 0;
    y = 98;
    nr = mod_routes(list);
    if (!mods[mod_sel].type) {
        say_wrap(4, y + 8, TX("OFF. TURN PRESETS TO MAKE IT AN LFO, S&H, ENV, STEP, CHAOS, VELOCITY, MIDI CC, PRESSURE, BOUNCE, LORENZ, DRUNK, SPRING, FOLLOW, LOUDNESS, PHRASE OR MATH."), C1, 38);
    } else if (page == 1u) {
        const mod_info_t *mi = &MOD_INFO[mods[mod_sel].type];
        y = say_wrap(4, y + 8, mi->about, C1, 38) + 3;
        cat(cat(b, mod_name(mod_sel, nm)), " GOES TO");
        say(4, y, b, C1);
        y += 11;
        for (i = 0; i < nr && y < 186; i++) {
            say(4, y, dest_name(routes[list[i]].dest, b), C0);
            amount_str(b, routes[list[i]].amount);
            say_r(236, y, b, C0);
            y += 10;
        }
        if (!nr) say_wrap(4, y, TX("NOWHERE YET: HOLD LFO AND TURN ANY KNOB"), C1, 38);
        for (i = 0; i < mi->np && i < 4u; i++) { names[i] = mi->p[i].name; mod_fmt(mod_sel, i, vals[i]); }
    } else {                                            /* STEP's values, four at a time */
        static const char *const SN[16] = {"STEP 1", "STEP 2", "STEP 3", "STEP 4", "STEP 5", "STEP 6", "STEP 7", "STEP 8",
                                           "STEP 9", "STEP 10", "STEP 11", "STEP 12", "STEP 13", "STEP 14", "STEP 15", "STEP 16"};
        uint32_t g = page - 2u, len = (uint32_t)mod_get(mod_sel, 1);
        for (i = 0; i < 16u; i++) {
            int32_t x = 6 + (int32_t)i * 14, v = mods[mod_sel].val[i], h = v * 30 / 100;
            uint16_t c = i < len ? C0 : C2;
            box(x, 146, 12, 1, C2);
            if (h >= 0) box(x, 146 - h, 12, h > 0 ? h : 1, c); else box(x, 147, 12, -h, c);
            if (i / 4u == g) box(x, 180, 12, 2, C0);
        }
        for (i = 0; i < 4u; i++) {
            int32_t v = mods[mod_sel].val[g * 4u + i];
            names[i] = SN[g * 4u + i];
            amount_str(vals[i], v);
            vals[i][width(vals[i]) / 6] = 0;            /* (no %) */
        }
    }
    if (mods[mod_sel].type) knob_row(KNOB_Y, names, values);
    footer(F, 4);
    (void)list; (void)nr;
}

/* ---- ENV: the chosen track's sound, a section a page, each with a drawing ---- */

static void polyline(int32_t x, const int32_t *ys, uint32_t n, uint16_t c)   /* ys[i] at x + i */
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        int32_t a2 = ys[i], b2 = i ? ys[i - 1u] : ys[i];
        box(x + (int32_t)i, a2 < b2 ? a2 : b2, 1, (a2 < b2 ? b2 - a2 : a2 - b2) + 1, c);
    }
}

static float exp2_ui(float x)                           /* 2^x, near enough to draw with */
{
    int32_t i = (int32_t)(x < 0.0f ? x - 1.0f : x);
    float f = x - (float)i, r = 1.0f + f * (0.6931f + f * (0.2402f + f * 0.0555f));
    for (; i > 0; i--) r *= 2.0f;
    for (; i < 0; i++) r *= 0.5f;
    return r;
}
static float log2_ui(float x)                           /* log2 x, x > 0 */
{
    union { float f; uint32_t u; } v;
    float m;
    v.f = x;
    m = (float)(v.u & 0x7FFFFFu) * (1.0f / 8388608.0f);
    return (float)((int32_t)((v.u >> 23) & 255u) - 127) + m * (1.3466f - 0.3466f * m);
}

#define PX 4
#define PY 70
#define PW 232
#define PH 96
static void pic_frame(void) { box(PX, PY + PH + 1, PW, 1, C2); }

static void pic_wave(uint32_t w1, float sh1, uint32_t w2, float sh2, float mix, float ratio)   /* two cycles of OSC 1 */
{
    int32_t ys[PW];
    uint32_t i;
    for (i = 0; i < PW; i++) {
        float t = (float)i * (2.0f / (float)PW), t1 = t - (float)(uint32_t)t, t2 = t * ratio, y;
        t2 -= (float)(uint32_t)t2;
        y = osc_shape(w1, t1, sh1) * (1.0f - mix) + (mix > 0.0f ? osc_shape(w2, t2, sh2) * mix : 0.0f);
        ys[i] = PY + PH / 2 - (int32_t)(y * (float)(PH / 2 - 4));
    }
    box(PX, PY + PH / 2, PW, 1, C2);
    polyline(PX, ys, PW, C0);
}

static void pic_env(uint8_t a, uint8_t d, uint8_t sus, uint8_t r, int hold)   /* an ADSR as set (hold: sustains) */
{
    int32_t wa = 4 + a * 50 / 127, wd = 4 + d * 50 / 127, wr = 4 + r * 50 / 127, top = PY + 6, bot = PY + PH - 4;
    int32_t sy = hold ? bot - sus * (bot - top) / 127 : bot, x0 = PX + 4, i, ys[PW];
    int32_t ws = PW - 8 - wa - wd - wr;
    uint32_t n = 0;
    for (i = 0; i < wa; i++) ys[n++] = bot - (bot - top) * i / wa;
    for (i = 0; i < wd; i++) ys[n++] = top + (sy - top) * (wd - (wd - i) * (wd - i) / wd) / wd;
    for (i = 0; i < ws && hold; i++) ys[n++] = sy;
    for (i = 0; i < wr && hold; i++) ys[n++] = sy + (bot - sy) * (wr - (wr - i) * (wr - i) / wr) / wr;
    polyline(x0, ys, n, C0);
    box(PX, bot + 1, PW, 1, C2);
}

static void pic_filter(uint32_t type, uint8_t cut, uint8_t res, int32_t envamt)   /* the curve, the cutoff, the envelope's reach */
{
    int32_t ys[PW];
    uint32_t i;
    float fc = (float)cut * (135.0f / 127.0f), Q = 1.0f / (2.0f - (float)res * (1.94f / 127.0f));
    for (i = 0; i < PW; i++) {
        float s2 = (float)i * (135.0f / (float)PW), x = exp2_ui((s2 - fc) / 12.0f), x2 = x * x;
        float den = (1.0f - x2) * (1.0f - x2) + x2 / (Q * Q), m2, db;
        switch (type) {
        case FT_LOW12: m2 = 1.0f / den; break;
        case FT_HIGH: m2 = x2 * x2 / den; break;
        case FT_BAND: m2 = x2 / (Q * Q) / den / (Q > 1.0f ? Q * Q : 1.0f); break;
        case FT_NOTCH: m2 = (1.0f - x2) * (1.0f - x2) / den; break;
        case FT_LADDER: {                               /* 1 / ((1 + jx)^4 + k), the low end made up a little */
            float kl = (float)res * (3.88f / 127.0f), re = (1.0f - x2) * (1.0f - x2) - 4.0f * x2 + kl, im = 4.0f * x * (1.0f - x2);
            m2 = (1.0f + kl * 0.3f) * (1.0f + kl * 0.3f) / (re * re + im * im + 1e-9f);
            break;
        }
        case FT_COMB: {                                 /* peaks at the cutoff and each multiple of it */
            float fb = (float)res * (0.98f / 127.0f), c = osc_shape(3u, x + 0.25f - (float)(int32_t)(x + 0.25f), 0.0f);
            m2 = (1.0f - 0.8f * fb * fb) / (1.0f - 2.0f * fb * c + fb * fb);
            break;
        }
        default: { float d1 = (1.0f - x2) * (1.0f - x2) + 2.0f * x2; m2 = 1.0f / den / d1; break; }
        }
        db = 3.0103f * log2_ui(m2 > 1e-8f ? m2 : 1e-8f);   /* 10 log10 |H|^2 */
        db = db > 15.0f ? 15.0f : db < -45.0f ? -45.0f : db;
        ys[i] = PY + 4 + (int32_t)((15.0f - db) * (float)(PH - 8) / 60.0f);
    }
    box(PX, PY + 4 + (PH - 8) / 4, PW, 1, C2);          /* 0 dB */
    polyline(PX, ys, PW, C0);
    {
        int32_t xc = PX + (int32_t)(fc * (float)PW / 135.0f), xe = xc + envamt * 84 / 64 * PW / 135;
        box(xc, PY, 1, PH, C1);
        if (envamt) { int32_t q; for (q = xc < xe ? xc : xe; q <= (xc < xe ? xe : xc); q += 3) box(q, PY + PH - 3, 1, 3, C1); }
    }
}

static void pic_lfo(uint32_t w, uint8_t rate)           /* two of its cycles */
{
    int32_t ys[PW];
    uint32_t i, r = 0x9E3779B9u;
    float rv = 0.0f;
    for (i = 0; i < PW; i++) {
        float t = (float)i * (2.0f / (float)PW), ph = t - (float)(uint32_t)t, y;
        if (i % (PW / 2u) == 0u || (w == 3u && i % (PW / 8u) == 0u)) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; rv = (float)(int32_t)r * (1.0f / 2147483648.0f); }
        y = w == 1u ? (ph < 0.5f ? 1.0f : -1.0f) : w == 2u ? 1.0f - 2.0f * ph : w == 3u ? rv : (ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph);
        ys[i] = PY + PH / 2 - (int32_t)(y * (float)(PH / 2 - 6));
    }
    box(PX, PY + PH / 2, PW, 1, C2);
    polyline(PX, ys, PW, C0);
    {
        char b[24];
        float hz = 0.05f * exp2_ui((float)rate * 9.2288f / 127.0f);   /* 0.05 .. 30 Hz */
        uint32_t c = (uint32_t)(hz * 100.0f + 0.5f);
        char *q = num(b, c / 100u, 0);
        *q++ = '.';
        q = num(q, c % 100u / 10u, 0);
        cat(cat(q, c % 10u + '0' == '0' ? "" : ""), " HZ");
        say_r(PX + PW, PY - 10, b, C1);
    }
}

static const uint8_t ALG_M[8][4] = {                    /* (as the voice's: which operators each hears) */
    {2, 4, 8, 0}, {2, 12, 0, 0}, {6, 0, 8, 0}, {2, 0, 8, 0}, {8, 8, 8, 0}, {0, 0, 8, 0}, {14, 0, 0, 0}, {0, 0, 0, 0},
};
static const uint8_t ALG_C[8] = {1, 1, 1, 5, 7, 7, 1, 15};

static void pic_algo(uint32_t alg, int32_t hi, int32_t x0, int32_t step)   /* the operators, carriers below, what each hears above it */
{
    int32_t x[4], y[4], k, j;
    uint32_t depth[4], nd[4] = {0, 0, 0, 0}, col[4] = {0, 0, 0, 0};
    alg &= 7u;
    for (k = 0; k < 4; k++) depth[k] = (ALG_C[alg] >> k) & 1u ? 0u : 9u;
    for (j = 0; j < 4; j++)                             /* a modulator: one row above the highest it feeds */
        for (k = 3; k >= 0; k--)
            for (int32_t t = 0; t < 4; t++)
                if ((ALG_M[alg][t] >> k) & 1u && depth[t] != 9u && (depth[k] == 9u || depth[k] < depth[t] + 1u)) depth[k] = depth[t] + 1u;
    for (k = 0; k < 4; k++) { if (depth[k] > 3u) depth[k] = 3u; col[k] = nd[depth[k]]++; }
    for (k = 0; k < 4; k++) {
        x[k] = x0 + (int32_t)col[k] * step;
        y[k] = PY + PH - 22 - (int32_t)depth[k] * 24;
    }
    for (k = 0; k < 4; k++)
        for (j = 0; j < 4; j++)
            if ((ALG_M[alg][k] >> j) & 1u) {            /* j feeds k: a line from j down to k */
                int32_t x0 = x[j] + 10, x1 = x[k] + 10, y0 = y[j] + 16, y1 = y[k];
                box(x0, y0, 1, (y1 - y0) / 2, C1);
                box(x0 < x1 ? x0 : x1, y0 + (y1 - y0) / 2, (x0 < x1 ? x1 - x0 : x0 - x1) + 1, 1, C1);
                box(x1, y0 + (y1 - y0) / 2, 1, y1 - y0 - (y1 - y0) / 2, C1);
            }
    for (k = 0; k < 4; k++) {
        char b[3];
        num(b, (uint32_t)k + 1u, 0);
        if (k == hi) box(x[k], y[k], 22, 16, C0); else frame(x[k], y[k], 22, 16, C0);
        glyphs(x[k] + 5, y[k] + 2, b, k == hi ? C3 : C0, 1);
        if ((ALG_C[alg] >> k) & 1u) box(x[k] + 10, y[k] + 16, 1, 6, C0);
    }
    box(x[3] + 22, y[3] + 4, 6, 1, C1); box(x[3] + 27, y[3] - 4, 1, 9, C1); box(x[3] + 10, y[3] - 4, 18, 1, C1);   /* OP 4's feedback */
    box(x[3] + 10, y[3] - 4, 1, 4, C1);
    box(x0 - 20, PY + PH - 1, PX + PW - x0 + 20, 1, C1);
    say(x0 - 18, PY + PH + 3, "OUT", C1);
}

static void pic_decay(uint8_t dk, int pitch, uint8_t punch, int rev)   /* a hit: its level falling (and its pitch); */
{                                                       /* rev: rising, then cut (RECESS's REVERSE snare) */
    int32_t ys[PW], yp[PW];
    uint32_t i;
    float e = 1.0f, pe = 1.0f, c = 1.0f - exp2_ui(-(float)(PW) / (4.0f + (float)dk * 1.5f) / 8.0f);
    for (i = 0; i < PW; i++) {
        ys[i] = PY + PH - 4 - (int32_t)(e * (float)(PH - 10));
        yp[i] = PY + PH - 4 - (int32_t)(pe * (float)punch * (float)(PH - 10) / 127.0f);
        e -= e * c * 0.25f;
        pe -= pe * 0.12f;
    }
    if (rev) for (i = 0; i < PW / 2u; i++) { int32_t t = ys[i]; ys[i] = ys[PW - 1u - i]; ys[PW - 1u - i] = t; }
    if (pitch && punch) polyline(PX, yp, PW, C1);
    polyline(PX, ys, PW, C0);
    if (rev) box(PX + PW - 1, ys[PW - 1u], 1, PY + PH - 3 - ys[PW - 1u], C0);
    box(PX, PY + PH - 3, PW, 1, C2);
}

static void pic_fx(uint8_t drive, uint8_t crush)        /* drive's curve, crush's steps */
{
    int32_t ys[PW / 2];
    uint32_t i;
    float dr = 1.0f + (float)drive * (6.0f / 127.0f), qn = crush ? (float)(1u << (15u - (uint32_t)crush * 13u / 127u)) : 0.0f;
    if (qn > 8.0f) qn = qn > 64.0f ? 0.0f : qn;          /* (fine steps: drawn as a line) */
    for (i = 0; i < PW / 2u; i++) {
        float x = (float)i * (4.0f / (float)(PW / 2u)) - 2.0f, y = x * dr;
        y = y > 3.0f ? 1.0f : y < -3.0f ? -1.0f : y * (27.0f + y * y) / (27.0f + 9.0f * y * y);
        if (qn > 0.0f) y = (float)(int32_t)(y * qn + (y < 0.0f ? -0.5f : 0.5f)) / qn;
        ys[i] = PY + PH / 2 - (int32_t)(y * (float)(PH / 2 - 6));
    }
    box(PX + PW / 4, PY, 1, PH, C2);
    box(PX, PY + PH / 2, PW / 2, 1, C2);
    polyline(PX, ys, PW / 2u, C0);
    say(PX + PW / 2 + 12, PY + 10, "IN > OUT", C1);
    say(PX + PW / 2 + 12, PY + 24, drive ? "DRIVEN" : "CLEAN", C0);
    say(PX + PW / 2 + 12, PY + 38, crush ? "CRUSHED" : "16 BITS", C0);
}

static void pic_sends(const uint8_t *snd)
{
    static const char *const N[3] = {"DELAY", "REVERB", "CHORUS"};
    uint32_t i;
    for (i = 0; i < 3u; i++) {
        int32_t y = PY + 8 + (int32_t)i * 26, w = snd[S_DELAY + i] * 160 / 127;
        say(PX, y + 2, N[i], C0);
        frame(PX + 60, y, 164, 12, C1);
        box(PX + 62, y + 2, w, 8, C0);
    }
}

/* SWARM: its oscillators across the detune, the outer ones thinned (VOICES), spread left and right (WIDTH) */
static void pic_swarm(const uint8_t *snd)
{
    static const float OFF[3] = {0.22f, 0.55f, 1.0f};
    uint32_t nv = snd[W_VOICES] >= 3u ? 7u : snd[W_VOICES] % 3u * 2u + 3u, k;
    float d = (float)snd[W_DETUNE] / 127.0f, cents = d * d * 70.0f, w = (float)snd[W_WIDTH] / 127.0f;
    int32_t cx = PX + PW / 2, span = PW / 2 - 16, top = PY + 8, h = PH - 34;
    char b[16];
    box(PX, top + h, PW, 1, C2);
    box(cx - 1, top, 3, h, C0);
    for (k = 0; k < 3u; k++) {
        int32_t dx = (int32_t)(OFF[k] * d * d * (float)span), hh = h - 6 - (int32_t)k * 8, lean = (int32_t)(w * 10.0f);
        uint16_t c = 2u * k + 3u <= nv ? C0 : C2;
        box(cx + dx + 2, top + h - hh, 2, hh, c);       /* (the higher of a pair: on the left, so its tick leans that way) */
        box(cx - dx - 3, top + h - hh, 2, hh, c);
        if (lean && c == C0) { box(cx + dx + 2 - lean, top + h - hh, lean, 1, C1); box(cx - dx - 1, top + h - hh, lean, 1, C1); }
    }
    cat(num(b, (uint32_t)(cents + 0.5f), 0), " CENTS");
    say_r(PX + PW, PY + PH - 14, b, C1);
    say(PX, PY + PH - 14, snd[W_VOICES] >= 3u ? "CHORD: ONE VOICE" : nv == 7u ? "7 VOICES" : nv == 5u ? "5 VOICES" : "3 VOICES", C1);
    say(PX, PY - 2, "LEFT", w > 0.01f ? C1 : C2);
    say_r(PX + PW, PY - 2, "RIGHT", w > 0.01f ? C1 : C2);
}

/* RESONATOR: the body's six modes, where they ring (log pitch) and how loud */
static void pic_modes(const uint8_t *snd)
{
    uint32_t k;
    int32_t base = PY + PH - 16, x0 = PX + 6;
    char b[24];
    float span = 56.0f, t = env_time(40u + (uint32_t)snd[R_DECAY] * 87u / 127u);
    box(PX, base + 1, PW, 1, C2);
    for (k = 0; k < 6u; k++) {
        float st, a = reson_mode(snd, k, &st);
        int32_t x = x0 + (int32_t)((st + 12.0f) * (float)(PW - 16) / (span + 12.0f)), hh = (int32_t)(a * (float)(PH - 30));
        if (x < PX || x > PX + PW - 3) continue;
        if (hh < 2) hh = 2;
        box(x, base - hh, 3, hh, C0);
    }
    cat(cat(b, sound_value(E_RESON, R_MODEL, snd[R_MODEL], b + 16)), "");
    say(PX, PY - 2, sound_value(E_RESON, R_MODEL, snd[R_MODEL], b), C0);
    say_r(PX + PW, PY - 2, sound_value(E_RESON, R_EXCITER, snd[R_EXCITER], b), C1);
    {
        char *p2 = cat(b, "RINGS ");
        uint32_t ds = (uint32_t)(t * 10.0f + 0.5f);
        p2 = num(p2, ds / 10u, 0);
        if (ds < 100u) { *p2++ = '.'; p2 = num(p2, ds % 10u, 0); }
        cat(p2, " S");
        say(PX, base + 4, b, C1);
    }
}

/* TEXTURE: the noise, and its bands as peaks at their pitches (a C3 note), how far each wanders */
static void pic_bands(const uint8_t *snd)
{
    static const int8_t ST[TB_N][3] = {{0, 0, 0}, {0, 12, 24}, {0, 7, 19}, {0, 4, 7}, {0, 3, 7}, {0, 5, 7}, {0, 1, 2}, {0, 7, 16}};
    int32_t ys[PW];
    uint32_t i, b, nb = snd[TX_CHORD] % TB_N == TB_ONE ? 1u : 3u;
    float note = 48.0f + (float)((int32_t)snd[S_TUNE] - 64), wid = 0.5f + (2.0f - (float)snd[TX_RES] * (1.97f / 127.0f)) * 6.0f;
    float air = (float)snd[TX_AIR] / 127.0f, wa = (float)snd[TX_WANDER] / 127.0f * 7.0f;
    for (i = 0; i < PW; i++) {
        float x = (float)i * (120.0f / (float)PW), y = air * 0.25f;
        for (b = 0; b < nb; b++) {
            float c = note + (float)ST[snd[TX_CHORD] % TB_N][b], u = (x - c) / wid, pk = 1.0f / (1.0f + u * u);
            y = pk > y ? pk : y;
        }
        ys[i] = PY + PH - 8 - (int32_t)(y * (float)(PH - 20));
    }
    for (b = 0; b < nb && wa > 0.2f; b++) {             /* WANDER: how far each strays */
        float c = note + (float)ST[snd[TX_CHORD] % TB_N][b];
        int32_t a = PX + (int32_t)((c - wa) * (float)PW / 120.0f), z = PX + (int32_t)((c + wa) * (float)PW / 120.0f);
        box(a, PY + PH - 4, z - a + 1, 2, C2);
    }
    box(PX, PY + PH - 7, PW, 1, C2);
    polyline(PX, ys, PW, C0);
    say(PX, PY - 2, sound_value(E_TEXTURE, TX_COLOR, snd[TX_COLOR], (char[16]){0}), C0);
    say_r(PX + PW, PY - 2, sound_value(E_TEXTURE, TX_CHORD, snd[TX_CHORD], (char[16]){0}), C1);
}

/* WAVETABLE: the table's four frames, small, where the oscillators are; the wave they play now, big */
static void pic_table(const uint8_t *snd)
{
    int32_t ys[PW], f, i;
    float pos = (float)snd[T_POS] / 127.0f, p2 = pos + (float)((int32_t)snd[T_OFFSET] - 64) * (0.5f / 64.0f);
    p2 = p2 < 0.0f ? 0.0f : p2 > 1.0f ? 1.0f : p2;
    for (f = 0; f < 4; f++) {                           /* the frames */
        int32_t x0 = PX + f * 58, yy[52];
        for (i = 0; i < 52; i++) yy[i] = PY + 12 - (int32_t)(wt_sample(snd[T_TABLE], (float)f / 3.0f, (float)i / 52.0f) * 10.0f);
        polyline(x0 + 2, yy, 52u, C1);
    }
    box(PX + 2 + (int32_t)(pos * 226.0f), PY + 24, 3, 4, C0);   /* the oscillators' places */
    box(PX + 2 + (int32_t)(p2 * 226.0f), PY + 26, 3, 2, C1);
    box(PX, PY + 28, PW, 1, C2);
    for (i = 0; i < PW; i++) ys[i] = PY + 62 - (int32_t)(wt_sample(snd[T_TABLE], pos, (float)i / (float)PW * 2.0f) * 30.0f);
    polyline(PX, ys, PW, C0);
}

static void paint_slots_mine(void)                     /* ENV, SAVE held: your 48 slots, 12 at a time, the picked one framed */
{
    static const char *const F[] = {"PRESETS", "A SLOT", "SAVE", "INTO IT", "SEL+SAVE", "EMPTY IT"};
    uint32_t i, top = pick_slot / 12u * 12u;
    char t[40], b[32];
    preset_label(tracks[sel].snd[S_PRESET], cat(t, "ENV > SAVE "));
    header(t);
    pagedots(14, NMINE / 12u, pick_slot / 12u);
    say_wrap(4, 26, TX("YOUR OWN SOUNDS: SAVE PUTS THE TRACK'S SOUND IN THE SLOT PICKED (ONE IN USE: REPLACED)."), C1, 38);
    for (i = 0; i < 12u; i++) {
        uint32_t k = top + i;
        int32_t x = 4 + (int32_t)(i / 6u) * 118, y = 64 + (int32_t)(i % 6u) * 21;
        b[0] = 0;
        if (mine_used(k)) preset_label(64u + k, b); else num(cat(b, "EMPTY "), k + 1u, 0);
        if (k == pick_slot) { box(x - 2, y - 3, 114, 13, C0); say(x, y, b, C3); }
        else say(x, y, b, mine_used(k) ? C0 : C1);
    }
    footer(F, 6);
}

#ifndef RECESS
static char *chain_line(uint32_t c, char *b)            /* "EUCLID, STEPS, CHANCE": a chain of yours, its modules; the end */
{
    uint32_t k, n = 0;
    char *e = b;
    *e = 0;
    for (k = 0; k < NSLOT; k++) {
        uint32_t ty = own_chain_type(c, k), kind = k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX;
        if (!ty) continue;
        e = cat(cat(e, n++ ? ", " : ""), slot_info(kind, ty)->name);
    }
    return n ? e : cat(b, "NOTHING IN IT");             /* (the end, to go on from) */
}
static void paint_slots_own(void)                       /* EDIT, SAVE held: your 16 module slots, or on the CHAIN your 8 chains */
{
    static const char *const F[] = {"PRESETS", "A SLOT", "SAVE", "INTO IT", "SEL+SAVE", "EMPTY IT"};
    uint32_t i, kind, idx, ch = picking == PKS_CHAIN, n = ch ? NOWNC : NOWNM;
    char t[48], b[48];
    box(0, 0, 240, 240, C3);
    chosen(&kind, &idx);
    t[0] = 0;
    if (ch) cat(t, "CHAIN > SAVE");
    else cat(cat(t, "EDIT > SAVE "), slot_info(kind, slot_of(ed(), kind, idx)->type)->name);
    header(t);
    say_wrap(4, 16, ch ? TX("YOUR OWN CHAINS: SAVE PUTS THIS TRACK'S MODULES, KNOBS AND ALL, IN THE SLOT PICKED.")
                       : TX("YOUR OWN MODULES: SAVE PUTS THIS ONE, KNOBS AND ALL, IN THE SLOT PICKED (ONE IN USE: REPLACED)."), C1, 38);
    for (i = 0; i < n; i++) {
        int32_t x = ch ? 4 : 4 + (int32_t)(i / 8u) * 118, y = 56 + (int32_t)(ch ? i : i % 8u) * 19;
        uint32_t w = ch ? 232u : 114u;
        b[0] = 0;
        if (ch) {
            if (own_chain_used(i)) { char m[160]; chain_line(i, m); m[34] = 0; cat(cat(num(b, i + 1u, 0), " "), m); }
            else num(cat(b, "EMPTY "), i + 1u, 0);
        } else if (own_mod_kind(i)) num(cat(cat(b, slot_info(own_mod_kind(i) - 1u, own_mod_type(i))->name), " "), i + 1u, 0);
        else num(cat(b, "EMPTY "), i + 1u, 0);
        if (i == pick_slot) { box(x - 2, y - 3, (int32_t)w, 13, C0); say(x, y, b, C3); }
        else say(x, y, b, (ch ? own_chain_used(i) : own_mod_kind(i)) ? C0 : C1);
    }
    footer(F, 6);
}
#endif

#ifndef RECESS
static const uint8_t *step_sound(uint32_t t, const uint8_t *own, uint8_t *b)   /* the first step held's sound, its locks in */
{
    uint32_t i, w, st = 0;
    for (w = 0; w < 16u; w++) if (held_steps >> w & 1u) { st = held_st[w]; break; }
    for (i = 0; i < NS; i++) { int32_t v = lock_val(t, st, i); b[i] = (uint8_t)(v >= 0 ? v : own[i]); }
    return b;
}
#endif
static const uint8_t *heard(uint32_t t, const uint8_t *own, uint8_t *b)   /* the sound as MORPH makes it (the pictures) */
{
    uint32_t i, e = own[S_ENGINE], m = own[S_MORPH];
#ifdef RECESS
    if (t >= NTRACK && t < NSEQ && sec == S_ENV && held_steps) return rcs_locked(t - NTRACK, own, b);   /* (a held step's locks) */
#else
    if (t < NTRACK && sec == S_ENV && held_steps && !on_kit()) return step_sound(t, own, b);   /* (a held step's locks) */
#endif
    if (t >= NTRACK || !other_how[t] || other_snd[t][S_ENGINE] != e || !m) return own;
    for (i = 0; i < NS; i++)
        b[i] = (uint8_t)(i == S_ENGINE || i == S_PRESET || i == S_MORPH ? own[i]
                         : sound_is_list(e, i) ? (m >= 64u ? other_snd[t][i] : own[i])
                         : (uint8_t)((int32_t)own[i] + ((int32_t)other_snd[t][i] - (int32_t)own[i]) * (int32_t)m / 127));
    return b;
}
static char *other_label(uint32_t t, char *b)           /* what the OTHER is: a sound's name, taken, rolled */
{
    switch (t < NTRACK ? other_how[t] : 0u) {
    case OH_PICKED: return preset_label(other_snd[t][S_PRESET], b);
    case OH_TAKEN: return cat(b, "TAKEN");
    case OH_ROLLED: return cat(b, "ROLLED");
    default: return cat(b, "NONE");
    }
}
/* MORPH: this sound and the OTHER, how far between them, and where they differ most */
static void pic_morph(uint32_t t, const uint8_t *own)
{
    uint32_t e = own[S_ENGINE], i, k, shown = 0, used[4] = {NS, NS, NS, NS};
    int32_t x = PX + 4 + (int32_t)((uint32_t)own[S_MORPH] * (PW - 12u) / 127u);
    char b[40], c[16];
    int ok = t < NTRACK && other_how[t] && other_snd[t][S_ENGINE] == e;
    b[0] = 0;
    preset_label(own[S_PRESET], cat(b, "THIS: "));
    say(PX, PY - 2, own[S_PRESET] ? b : "THIS: AS EDITED", C0);
    b[0] = 0;
    other_label(t, cat(b, "OTHER: "));
    if (t < NTRACK && other_how[t] && !ok) cat(b, " (ANOTHER ENGINE)");
    say(PX, PY + 10, b, ok ? C0 : C1);
    box(PX + 4, PY + 30, PW - 8, 1, C2);
    box(x, PY + 25, 3, 11, ok ? C0 : C2);
    if (!ok) { say_wrap(PX, PY + 44, TX("PRESETS: AN OTHER OF THE SAME ENGINE. SEL + PRESETS: ONE ROLLED. SEL + ENV: THIS ONE"), C1, 38); return; }
    for (k = 0; k < 4u; k++) {                          /* the knobs furthest apart */
        uint32_t best = NS, bd = 0;
        for (i = 3u; i < NS; i++) {
            uint32_t d = own[i] > other_snd[t][i] ? own[i] - other_snd[t][i] : other_snd[t][i] - own[i], j, seen = 0;
            for (j = 0; j < k; j++) seen |= used[j] == i;
            if (i == S_PRESET || i == S_MORPH || i == S_TUNE || i == S_FINE || seen || !sound_param(e, i)->name[0]) continue;
            if (d > bd) { bd = d; best = i; }
        }
        if (best == NS || !bd) break;
        used[k] = best;
        {
            uint32_t np2, pi, r2;
            const spage_t *pgs = sound_pages(e, &np2);
            char *q = b;
            int found = 0;
            for (pi = 1; pi < np2 && !found; pi++)          /* (named with its page: FILTER ENV ATTACK, AMP ENV ATTACK; MIX's MIX just MIX) */
                for (r2 = 0; r2 < 4u; r2++) if (pgs[pi].p[r2] == best) {
                    const char *u = pgs[pi].name, *v = sound_param(e, best)->name;
                    while (*u && *u == *v) { u++; v++; }
                    if (*u || *v) q = cat(cat(b, pgs[pi].name), " ");
                    found = 1;
                    break;
                }
            q = cat(cat(cat(q, sound_param(e, best)->name), " "), sound_value(e, best, own[best], c));
            cat(cat(q, " > "), sound_value(e, best, other_snd[t][best], c));
        }
        say(PX, PY + 42 + (int32_t)shown * 10, b, C1);
        shown++;
    }
    if (!shown) say(PX, PY + 42, "THE SAME SOUND", C1);
}

static void pic_chip(const uint8_t *snd)                /* CHIP: two cycles of its wave, as it steps; its flicker's notes */
{
    static const uint8_t O4[32] = {8, 10, 12, 13, 14, 15, 15, 14, 13, 12, 11, 10, 9, 8, 8, 8, 8, 7, 7, 7, 6, 5, 4, 3, 2, 1, 0, 0, 1, 2, 3, 5};
    static const int8_t ARP[7][3] = {{0, 0, 0}, {0, 4, 7}, {0, 12, 12}, {0, 7, 7}, {0, 4, 7}, {0, 3, 7}, {0, 5, 7}};
    uint32_t w = snd[CP_WAVE] % CW_N, x, seed = 99u, a = snd[CP_ARP] % 7u, k;
    int32_t ys[128], fade = (int32_t)snd[CP_FADE] - 64;
    for (x = 0; x < 128u; x++) {
        uint32_t s = x % 64u / 2u, lv;
        if (w <= CW_SQUARE) lv = s < (w == CW_P12 ? 4u : w == CW_P25 ? 8u : 16u) ? 15u : 0u;
        else if (w >= CW_NOISE) { if (x % (w == CW_METAL ? 6u : 2u) == 0u) seed = seed * 1664525u + 1013904223u; lv = (seed >> 20) & 1u ? 15u : 0u; }
        else lv = w == CW_TRI ? (s < 16u ? s : 31u - s) : w == CW_SAW ? s >> 1 : O4[s];
        ys[x] = PY + 12 + (int32_t)(15u - lv) * 3;
    }
    polyline(PX + 4, ys, 128, C0);
    for (k = 0; k < 16u; k++) {                         /* its loudness, step by step (FADE) */
        int32_t v = 15 + fade * (int32_t)k * 15 / 64 / 8, h;
        v = v < 0 ? 0 : v > 15 ? 15 : fade > 2 ? (int32_t)k : v;
        h = v * 2 + 1;
        box(PX + 140 + (int32_t)k * 5, PY + 57 - h, 4, h, C1);
    }
    say(PX + 140, PY + 60, "16 STEPS", C1);
    if (a) for (k = 0; k < 6u; k++) {                   /* the flicker: its notes in turn */
        int32_t d = ARP[a][k % (a == 2u || a == 3u ? 2u : 3u)];
        box(PX + 4 + (int32_t)k * 14, PY + 94 - d * 2, 12, 3, C0);
    }
    say(PX + 100, PY + 86, a ? (a == 1u ? "THE CHORD, FLICKERING" : "FLICKERING") : "ARP OFF", C1);
}

#ifndef RECESS
static float fr_ui(float t) { t -= (float)(int32_t)t; return t < 0.0f ? t + 1.0f : t; }
static float sin2pi(float t) { return osc_shape(3u, fr_ui(t), 0.0f); }   /* (a sine, near enough to draw) */
static float osc_of(uint32_t e, const uint8_t *snd, uint32_t k, float t)   /* OSC k of ANALOG, WAVETABLE or PHASE, to draw */
{
    t = fr_ui(t);
    if (e == E_WAVE) return wt_sample(snd[T_TABLE], (float)snd[T_POS] / 127.0f + (k ? (float)((int32_t)snd[T_OFFSET] - 64) * (0.5f / 64.0f) : 0.0f), t);
    if (e == E_PHASE) return pd_sample(snd[k ? P_WAVE2 : P_WAVE1], (float)snd[k ? P_AMT2 : P_AMT1] / 127.0f, t);
    return osc_shape(snd[k ? A_WAVE2 : A_WAVE1] & 3u, t, (float)snd[k ? A_SHAPE2 : A_SHAPE1] / 127.0f);
}
static float tune2_ratio(const uint8_t *snd)
{
    int32_t s2 = (int32_t)snd[A_TUNE2] - 64;
    return exp2_ui((float)(s2 < -24 ? -24 : s2 > 24 ? 24 : s2) / 12.0f);
}
static void wave_line(const float *y, uint16_t c)       /* two cycles across: -1 .. 1 */
{
    int32_t ys[PW];
    uint32_t i;
    for (i = 0; i < PW; i++) {
        float v = y[i] > 1.2f ? 1.2f : y[i] < -1.2f ? -1.2f : y[i];
        ys[i] = PY + PH / 2 - (int32_t)(v * (float)(PH / 2 - 8));
    }
    polyline(PX, ys, PW, c);
}
static void pic_cross(uint32_t e, const uint8_t *snd)   /* RING + FM: the pair as it sounds (the FM as far as its envelope
                                                         * opens it); OSC 1 alone under it */
{
    float a[PW], b[PW], r = tune2_ratio(snd), ring = (float)snd[A_RING] / 127.0f, mix = (float)snd[A_MIX] / 127.0f;
    float fm = (float)snd[A_FM] / 127.0f + (float)snd[A_FMENV] / 127.0f;
    uint32_t i;
    fm = fm > 1.2f ? 1.2f : fm;
    fm *= fm * 0.8f;
    for (i = 0; i < PW; i++) {
        float t = (float)i * (2.0f / (float)PW), o2 = osc_of(e, snd, 1u, t * r), o1 = osc_of(e, snd, 0u, t + fm * o2);
        a[i] = (o1 * (1.0f - mix) + o2 * mix) * (1.0f - ring) + o1 * o2 * ring * 1.5f;
        b[i] = osc_of(e, snd, 0u, t);
    }
    box(PX, PY + PH / 2, PW, 1, C2);
    wave_line(b, C2);
    wave_line(a, C0);
}
static void pic_pd(const uint8_t *snd, uint32_t which)  /* PHASE: OSC 1, OSC 2 or the mix, bent; the plain sine under it */
{
    float a[PW], b[PW], r = tune2_ratio(snd), mix = (float)snd[A_MIX] / 127.0f;
    uint32_t i;
    for (i = 0; i < PW; i++) {
        float t = (float)i * (2.0f / (float)PW);
        a[i] = which == 0u ? osc_of(E_PHASE, snd, 0u, t) : which == 1u ? osc_of(E_PHASE, snd, 1u, t)
             : osc_of(E_PHASE, snd, 0u, t) * (1.0f - mix) + osc_of(E_PHASE, snd, 1u, t * r) * mix;
        b[i] = -sin2pi(t + 0.25f);
    }
    box(PX, PY + PH / 2, PW, 1, C2);
    wave_line(b, C2);
    wave_line(a, C0);
}
static float west_at(const uint8_t *snd, float t, float e)   /* WEST COAST's wave, the gate open e (0..1) */
{
    float idx = (float)snd[WC_FM] / 127.0f + (float)snd[WC_FMENV] / 127.0f * e, g, oc;
    float om = osc_shape(snd[WC_WAVE] & 3u, fr_ui(t * FM_RATIO[snd[WC_RATIO] % 18u]), 0.0f);
    idx = idx > 1.2f ? 1.2f : idx;
    oc = sin2pi(t + idx * idx * 0.9f * om);
    g = 1.0f + ((float)snd[WC_FOLD] / 127.0f + (float)snd[WC_FOLDENV] / 127.0f * e) * 6.0f;
    g = g > 9.0f ? 9.0f : g;
    return sin2pi((oc * g + (float)((int32_t)snd[WC_SYMM] - 64) / 64.0f) * 0.25f);
}
static void pic_west(const uint8_t *snd)                /* two cycles: struck (dark: as it closes, a third open) */
{
    float a[PW], b[PW];
    uint32_t i;
    for (i = 0; i < PW; i++) { float t = (float)i * (2.0f / (float)PW); a[i] = west_at(snd, t, 1.0f); b[i] = west_at(snd, t, 0.3f); }
    box(PX, PY + PH / 2, PW, 1, C2);
    wave_line(b, C2);
    wave_line(a, C0);
}
static void pic_gate(const uint8_t *snd)                /* the gate over 1.5 s (HELD: its envelope): how loud, and (dotted)
                                                         * how bright */
{
    int32_t ys[PW], top = PY + 8, bot = PY + PH - 4;
    uint32_t i, k;
    float col = (float)snd[WC_COLOR] / 127.0f;
    say_r(PX + PW, PY, snd[WC_MODE] % WM_N ? "HELD: THE AMP ENV" : "PING", C1);
    if (snd[WC_MODE] % WM_N) { pic_env(snd[A_AA], snd[A_AD], snd[A_AS], snd[A_AR], 1); return; }
    {
        float dk = 1.0f / (0.005f * exp2_ui(9.644f * (float)snd[WC_DECAY] / 127.0f) * 44100.0f), e = 0.0f, c36;   /* (OSS_DECAY's) */
        c36 = dk * 36.0f;                               /* (36 samples a step: 8 a pixel, 1.5 s across) */
        c36 = c36 > 0.9f ? 0.9f : c36;
        for (i = 0; i < PW; i++) {
            for (k = 0; k < 8u; k++) {
                if (i < 2u) e += (1.0f - e) * 0.6f;
                else e -= e * c36 * (0.25f + 0.75f * e);
            }
            ys[i] = bot - (int32_t)(e * (float)(bot - top));
            if (!(i & 3u)) box(PX + (int32_t)i, bot - (int32_t)((1.0f - col * (1.0f - e)) * (float)(bot - top)), 1, 1, C1);
        }
    }
    box(PX, bot + 1, PW, 1, C2);
    polyline(PX, ys, PW, C0);
}
static void pic_bars(const uint8_t *snd, const spage_t *pg)   /* the nine drawbars, pulled out as far as set; this page's bright */
{
    static const char *const FT[9] = {"16'", "5 1/3'", "8'", "4'", "2 2/3'", "2'", "1 3/5'", "1 1/3'", "1'"};
    uint32_t k, j;
    for (k = 0; k < 9u; k++) {
        int32_t cx = PX + 13 + (int32_t)k * 26, v = snd[OR_BAR + k] > 8u ? 8 : snd[OR_BAR + k], on = 0;
        char d[2] = {(char)('0' + v), 0};
        for (j = 0; j < 4u; j++) if (pg->p[j] == OR_BAR + k) on = 1;
        box(cx - 6, PY + 2, 13, 3, C2);                 /* (the slot) */
        if (v) { if (on) box(cx - 5, PY + 5, 11, v * 7, C0); else frame(cx - 5, PY + 5, 11, v * 7, C1); }
        say(cx - 2, PY + 8 + v * 7, d, on ? C0 : C1);
        say(cx - width(FT[k]) / 2, PY + PH - 16 + (int32_t)(k & 1u) * 9, FT[k], on ? C0 : C2);
    }
    if (snd[OR_PERC] % OP_N) {                          /* (the percussion: struck at the second or third harmonic) */
        int32_t cx = PX + 13 + (snd[OR_PERC] % OP_N == OP_SECOND ? 3 : 4) * 26;
        say(cx - 2, PY + 70, "P", C0);
    }
}
static void pic_rotary(const uint8_t *snd)              /* two seconds of the horn's loudness, left (bright) and right; the drum's
                                                         * under them */
{
    static const float SPD_UI[OS_N][2] = {{0.0f, 0.0f}, {0.83f, 0.67f}, {6.7f, 5.8f}};
    int32_t yl[PW], yr[PW], yd[PW];
    uint32_t i, s = snd[OR_SPEED] % OS_N;
    float dep = (float)snd[OR_DEPTH] / 127.0f * 0.7071f, wid = (float)snd[OR_WIDTH] / 127.0f;
    for (i = 0; i < PW; i++) {
        float t = (float)i * (2.0f / (float)PW), h = SPD_UI[s][0] * t, dr = SPD_UI[s][1] * t;
        float m = 1.0f + dep * 0.6f * sin2pi(h + 0.25f), sd = dep * 0.6f * sin2pi(h) * wid;
        yl[i] = PY + 30 - (int32_t)((m + sd - 1.0f) * 30.0f);
        yr[i] = PY + 30 - (int32_t)((m - sd - 1.0f) * 30.0f);
        yd[i] = PY + 76 - (int32_t)(dep * 0.35f * sin2pi(dr + 0.25f) * 30.0f);
    }
    say(PX, PY - 2, s ? (s == OS_FAST ? "FAST" : "SLOW") : "OFF: STRAIGHT THROUGH", C0);
    say_r(PX + PW, PY - 2, "2 SECONDS", C2);
    box(PX, PY + 30, PW, 1, C2); box(PX, PY + 76, PW, 1, C2);
    if (!s) return;
    polyline(PX, yr, PW, C1);
    polyline(PX, yl, PW, C0);
    polyline(PX, yd, PW, C1);
    say(PX, PY + 52, "THE HORN, LEFT AND RIGHT", C2);
    say(PX, PY + 86, "THE DRUM", C2);
}
#endif

static void paint_env(void)
{
    static const char *const F[] = {"ENV", "NEXT PAGE", "PRESETS", "A SOUND", "ALGO", "TRACK"};
    static const char *const FM_[] = {"PRESETS", "THE OTHER", "SEL+ENV", "TAKE THIS"};
    uint8_t *own = TR(ed())->snd, mix[NS];
    const uint8_t *snd = heard(ed(), own, mix);
    uint32_t r, n, e = env_engine();
    const spage_t *pg = env_page(&n);
    char t[48], vals[4][12], n1[5], *p;
    if (picking) { paint_slots_mine(); return; }
    const char *names[4], *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    int32_t y;
#ifndef RECESS
    int lk = held_steps && !on_kit() && ed() < NTRACK;  /* (steps held from SEQ: their locks) */
    uint32_t st0 = 0, nh = 0, w;
    for (w = 0; w < 16u; w++) if (held_steps >> w & 1u) { if (!nh) st0 = held_st[w]; nh++; }
#endif
    p = who(cat(t, "ENV > "));
#ifndef RECESS
    if (lk && nh == 1u) num(cat(p, " > STEP "), st0 + 1u, 0);
    else if (lk) num(cat(p, " > STEPS: "), nh, 0);
#endif
    header(t);
    pagestrip();
    y = say_wrap(4, 26, pg->about, C1, 38);
    (void)y;
    switch (pg->pic) {
    case PIC_SOUND: {
        static const char *const CHAIN[E_N][5] = {{"OSC 1 + 2", "FILTER", "AMP", "FX", "SENDS"}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0},
                                                  {"SWARM", "FILTER", "AMP", "FX", "SENDS"}, {"STRIKE", "BODY", "FX", "SENDS", 0},
                                                  {"NOISE", "BANDS", "AMP", "FX", "SENDS"}, {"TABLE", "FILTER", "AMP", "FX", "SENDS"},
                                                  {"CHANNEL", "16 STEPS", "FX", "SENDS", 0}, {"MODULATOR", "FOLDER", "GATE", "FX", "SENDS"},
                                                  {"OSC 1 + 2", "FILTER", "AMP", "FX", "SENDS"}, {"DRAWBARS", "SCANNER", "ROTARY", "FX", "SENDS"}};
        glyphs(PX, PY + 4, engine_name(e), C0, 2);
        if (own[S_PRESET]) { p = cat(t, "FROM "); preset_label(own[S_PRESET], p); say(PX, PY + 28, t, C1); }
        say(PX, PY + 40, "NOTE", C1);
        say(PX + 30, PY + 40, played[ed()] ? note_name(now_note[ed()], n1) : "--", now_gate[ed()] ? C0 : C1);
        if (e == E_FM) pic_algo(snd[F_ALGO], -1, PX + 116, 30);   /* (smaller, beside the name) */
        else if (e == E_DRUMS) {
            char b[16];
            glyphs(PX, PY + 62, sound_value(e, D_DRUM, snd[D_DRUM], b), C0, 2);
#ifndef RECESS
            if (snd[D_KIT]) { t[0] = 0; cat(cat(t, "KIT: "), sound_value(e, D_KIT, snd[D_KIT], b)); say(PX, PY + 82, t, C1); }
#endif
        }
        else {
            const char *const *CH = CHAIN[e < E_N ? e : 0u];
            int32_t x = PX;
            uint32_t k;
            for (k = 0; k < 5u && CH[k]; k++) {
                int32_t w = width(CH[k]) + 6;
                frame(x, PY + 66, w, 14, C0);
                say(x + 3, PY + 69, CH[k], C0);
                if (k < 4u && CH[k + 1u]) box(x + w, PY + 73, 6, 1, C0);
                x += w + 6;
            }
        }
        break;
    }
#ifndef RECESS
    case PIC_WAVE1: pic_wave(snd[A_WAVE1] & 3u, (float)snd[A_SHAPE1] / 127.0f, 0, 0.0f, 0.0f, 1.0f); break;
    case PIC_WAVE2: pic_wave(snd[A_WAVE2] & 3u, (float)snd[A_SHAPE2] / 127.0f, 0, 0.0f, 0.0f, 1.0f); break;
    case PIC_MIX: {
        int32_t s2 = (int32_t)snd[A_TUNE2] - 64;
        s2 = s2 < -24 ? -24 : s2 > 24 ? 24 : s2;
        pic_wave(snd[A_WAVE1] & 3u, (float)snd[A_SHAPE1] / 127.0f, snd[A_WAVE2] & 3u, (float)snd[A_SHAPE2] / 127.0f,
                 (float)snd[A_MIX] / 127.0f, exp2_ui((float)s2 / 12.0f));
        break;
    }
    case PIC_FILTER: pic_filter(snd[A_FTYPE] < FT_N ? snd[A_FTYPE] : FT_LOW12, snd[A_CUTOFF], snd[A_RES], (int32_t)snd[A_FENV] - 64); break;
    case PIC_FENV: pic_env(snd[A_FA], snd[A_FD], snd[A_FS], snd[A_FR], 1); break;
    case PIC_AENV: pic_env(snd[e == E_FM ? F_AA : A_AA], snd[e == E_FM ? F_AD : A_AD], snd[e == E_FM ? F_AS : A_AS], snd[e == E_FM ? F_AR : A_AR], 1); break;
    case PIC_LFO1: pic_lfo(e == E_FM ? 0u : snd[A_L1WAVE] & 3u, snd[e == E_FM ? F_LRATE : A_L1RATE]); break;
    case PIC_LFO2: pic_lfo(0, snd[A_L2RATE]); break;
    case PIC_ALGO: pic_algo(snd[F_ALGO], -1, PX + 20, 56); break;
    case PIC_OP: {
        uint32_t k = page >= 2u ? page - 2u : 0u, alg = snd[F_ALGO] & 7u;
        char b[24];
        pic_algo(alg, (int32_t)k, PX + 20, 56);
        p = cat(t, "RATIO ");
        p = cat(p, sound_value(e, F_OP + 4u * k, snd[F_OP + 4u * k], b));
        say_r(PX + PW, PY + 4, t, C0);
        say_r(PX + PW, PY + 16, (ALG_C[alg] >> k) & 1u ? "HEARD" : "MOVES ANOTHER", C1);
        break;
    }
#endif
    case PIC_DRUM: case PIC_HIT:
        pic_decay(snd[D_DECAY], snd[D_DRUM] == DR_KICK || snd[D_DRUM] == DR_TOM || snd[D_DRUM] == DR_KIT, snd[D_PUNCH],
#ifdef RECESS
                  pg->pic == PIC_HIT && snd[D_DRUM] == DR_MSNARE && (snd[D_M6] & 7u) == 4u);   /* (REVERSE) */
#else
                  0);
#endif
        break;
    case PIC_FX: pic_fx(snd[S_DRIVE], snd[S_CRUSH]); break;
    case PIC_SENDS: pic_sends(snd); break;
#ifndef RECESS
    case PIC_SWARM: pic_swarm(snd); break;
    case PIC_MODES: pic_modes(snd); break;
    case PIC_BANDS: pic_bands(snd); break;
    case PIC_TABLE: pic_table(snd); break;
    case PIC_MORPH: pic_morph(ed(), own); break;
    case PIC_CHIP: pic_chip(snd); break;
    case PIC_CROSS: pic_cross(e, snd); break;
    case PIC_PD: pic_pd(snd, pg->p[0] == P_WAVE1 ? 0u : pg->p[0] == P_WAVE2 ? 1u : 2u); break;
    case PIC_WEST: pic_west(snd); break;
    case PIC_GATE: pic_gate(snd); break;
    case PIC_BARS: pic_bars(snd, pg); break;
    case PIC_ROTARY: pic_rotary(snd); break;
#endif
    default: {
        char b[16];
        say(PX, PY + 10, "NOTE", C1);
        glyphs(PX, PY + 22, played[ed()] ? note_name(now_note[ed()], n1) : "--", now_gate[ed()] ? C0 : C1, 2);
        p = cat(t, "PITCH ");
        cat(p, sound_value(e, S_TUNE, snd[S_TUNE], b));
        say(PX + 100, PY + 22, t, C0);
        break;
    }
    }
    pic_frame();
    knob_mark = 0;
#ifndef RECESS
    if (lk) knob_mark = 1u << 31;
#endif
    for (r = 0; r < 4u; r++) {
        uint32_t i = pg->p[r];
        names[r] = i < NS ? sound_param(e, i)->name : "";
#ifndef RECESS
        if (lk && i < NS && lock_val(ed(), st0, i) >= 0) knob_mark |= 1u << r;   /* (locked: its name inverted, the step's value) */
        if (i < NS) sound_value(e, i, lk ? snd[i] : own[i], vals[r]); else vals[r][0] = 0;
#else
        if (i < NS) sound_value(e, i, own[i], vals[r]); else vals[r][0] = 0;
#endif
    }
    knob_row(KNOB_Y, names, values);
    knob_mark = 0;
#ifndef RECESS
    if (lk) { static const char *const FL[] = {"KNOB", "LOCKS IT FOR THE STEP", "LET GO", "DONE"}; footer(FL, 4); return; }
#endif
    if (pg->pic == PIC_MORPH) footer(FM_, 4); else footer(F, 6);
}

/* ---- GLO > EFFECTS, DELAY, REVERB, CHORUS: the shared effects ---- */
static float sin_ui(float ph)                           /* a sine from a parabola, ph in cycles */
{
    float x;
    ph -= (float)(int32_t)ph;
    x = ph * 2.0f - 1.0f;
    return -4.0f * x * (1.0f - (x < 0.0f ? -x : x));
}
static uint32_t lcg(uint32_t *x) { *x = *x * 1664525u + 1013904223u; return *x >> 16; }
static void pic_returns(void)                           /* what each track sends to each, and what comes back */
{
    static const char *const EN[3] = {"DELAY", "REVERB", "CHORUS"};
    uint32_t t, e;
    for (t = 0; t < NTRACK; t++) {
        char b[3];
        num(b, t + 1u, 0);
        say(PX + 6 + (int32_t)t * 18, PY + 2, b, t < ntr() && !tracks[t].mute ? C0 : C1);
    }
    for (e = 0; e < 3u; e++) {
        int32_t y = PY + 14 + (int32_t)e * 27, lv = (int32_t)fxs[X_DLEVEL + e] * 56 / 100;
        for (t = 0; t < NTRACK; t++) {
            int32_t x = PX + (int32_t)t * 18, h = (int32_t)tracks[t].snd[S_DELAY + e] * 20 / 127;
            box(x + 2, y + 20, 14, 1, C2);
            if (h) box(x + 4, y + 20 - h, 10, h, t < ntr() && !tracks[t].mute ? C0 : C1);
        }
        box(PX + 146, y + 10, 8, 1, C1);
        frame(PX + 156, y + 2, 64, 19, C0);
        say(PX + 159, y + 5, EN[e], C0);
        box(PX + 158, y + 15, lv, 3, C0);               /* what comes back */
    }
    if (fxs[X_WASH]) {                                  /* WASH: the delay into the reverb */
        box(PX + 222, PY + 25, 6, 1, C1); box(PX + 227, PY + 25, 1, 28, C1); box(PX + 220, PY + 52, 8, 1, C1);
    }
}
static void pic_delay(void)                             /* the echoes over 2.5 s: left above, right below */
{
    float t = fx_delay_time(), w = (float)fxs[X_DWIDTH] * 0.01f, g = (float)fxs[X_DFEED] * 0.01f;
    float l = 0.5f + 0.5f * w, r = 0.5f - 0.5f * w, c = (float)(PY + PH / 2);
    uint32_t k;
    char b[16];
    box(PX, PY + PH / 2, PW, 1, C2);
    box(PX, PY + 6, 3, PH - 12, C1);                    /* the hit */
    for (k = 1u; k < 64u; k++) {
        int32_t x = PX + (int32_t)((float)k * t * ((float)PW / 2.5f)), hl = (int32_t)(l * 40.0f), hr = (int32_t)(r * 40.0f);
        float nl = g * (w * r + (1.0f - w) * l), nr = g * (w * l + (1.0f - w) * r);
        if (x >= PX + PW - 2 || (l < 0.02f && r < 0.02f)) break;
        if (hl) box(x, (int32_t)c - hl, 3, hl, C0);
        if (hr) box(x, (int32_t)c + 1, 3, hr, C1);
        l = nl; r = nr;
    }
    say(PX + 8, PY + 2, "LEFT", C1); say(PX + 8, PY + PH - 8, "RIGHT", C1);
    {   /* the time as it plays, at this tempo */
        uint32_t ms = (uint32_t)(t * 1000.0f + 0.5f);
        char *p = cat(num(b, ms, 0), " MS");
        (void)p;
        say(PX + PW - width(b), PY + 2, b, C1);
    }
}
static void pic_reverb(void)                            /* the tail: louder up, 8 seconds across */
{
    uint32_t x, seed = 12345u, v = fxs[X_RDECAY];
    float t60 = fx_decay_s(v), sz = 0.35f + (float)fxs[X_RSIZE] * 0.0065f, bright = (float)fxs[X_RTONE] * 0.01f;
    int32_t base = PY + PH - 4;
    char b[12];
    box(PX, base, PW, 1, C2);
    for (x = 1; x < 9u; x++) box(PX + (int32_t)(x * PW / 8u), base + 1, 1, 3, C2);
    for (x = 0; x < (uint32_t)PW; x += 2u) {
        float s = (float)x * (8.0f / (float)PW), lvl = v >= 100u ? 1.0f : 1.0f - s / t60;   /* (in dB: a straight fall) */
        int32_t h;
        if (s < 0.06f * sz && x > 0u && x % 6u) continue;   /* the first reflections: sparse */
        if (lvl <= 0.0f) break;
        h = (int32_t)(lvl * (float)(PH - 14) * (0.55f + 0.45f * (float)(lcg(&seed) & 255u) / 255.0f * (0.4f + 0.6f * bright)));
        box(PX + (int32_t)x, base - h, 1, h, (x / 2u) & 1u ? C1 : C0);
    }
    say(PX + PW - width("8 S"), base - 10, "8 S", C1);
    if (v >= 100u) say(PX + 2, PY + 2, "FOREVER: NOTHING NEW GETS IN", C0);
    else { fx_value(X_RDECAY, v, b); say(PX + 2, PY + 2, "60 DB DOWN AFTER", C1); say(PX + 2 + width("60 DB DOWN AFTER "), PY + 2, b, C0); }
}
static void pic_shimmer(void)                           /* the tail climbing: each pass up again, quieter, darker */
{
    static const int32_t STEP[4] = {12, 7, 19, -12};
    uint32_t k, iv = fxs[X_SINT] & 3u;
    float amt = (float)fxs[X_SAMOUNT] * 0.01f, tone = (float)fxs[X_STONE] * 0.01f, lvl = 1.0f;
    int32_t base = PY + PH - 6, y = base - 10, st = STEP[iv], x = PX + 4;
    box(PX, base, PW, 1, C2);
    for (k = 0; k < 6u && lvl > 0.04f; k++) {
        int32_t w = (int32_t)(lvl * 60.0f) + 6, yy = y - st * (int32_t)k * (PH - 30) / 60;
        if (yy < PY + 12) yy = PY + 12;
        if (yy > base - 4) yy = base - 4;
        box(x, yy, w, 3, k ? C1 : C0);
        x += 34;
        lvl *= k ? amt * (0.55f + 0.45f * tone) * 1.6f : 1.0f;
        if (amt <= 0.0f) break;
    }
    say(PX + 2, PY + 2, amt > 0.0f ? "THE TAIL, PITCHED AND FED BACK:" : "OFF: TURN AMOUNT UP", C1);
}
static void pic_chorus(void)                            /* the two taps' delay, 4 seconds across: left dark, right light */
{
    int32_t yl[PW], yr[PW];
    uint32_t x;
    float ms = 0.5f + (float)fxs[X_CTIME] * 0.2f, dep = (float)fxs[X_CDEPTH] * 0.01f * (ms * 0.9f < 7.9f ? ms * 0.9f : 7.9f),
          hz = 0.05f * exp2_ui((float)fxs[X_CRATE] * 0.07f);
    for (x = 0; x < (uint32_t)PW; x++) {
        float ph = (float)x * (4.0f / (float)PW) * hz, a = 0.5f + 0.5f * sin_ui(ph), b = 0.5f + 0.5f * sin_ui(ph + 0.25f);
        yl[x] = PY + PH - 6 - (int32_t)((ms + dep * a) * (float)(PH - 20) / 30.0f);
        yr[x] = PY + PH - 6 - (int32_t)((ms + dep * b) * (float)(PH - 20) / 30.0f);
    }
    box(PX, PY + PH - 6, PW, 1, C2);
    polyline(PX, yr, PW, C1);
    polyline(PX, yl, PW, C0);
    say(PX + 2, PY + 2, ms < 4.0f && (fxs[X_CFEED] > 65u || fxs[X_CFEED] < 35u) ? "A FLANGER" : "A CHORUS", C1);
    say(PX + PW - width("30 MS"), PY + 2, "30 MS", C1);
}
static void pic_stutter(void)                           /* a bar, its beats; the slice, round and round */
{
    static const uint8_t W[5] = {48, 24, 12, 6, 48};
    int32_t x = PX + 8, w = W[fxs[X_SLICE] % 5u], k;
    for (k = 0; k < 5; k++) box(PX + 8 + k * 48, PY + 20, 1, 30, C2);
    for (k = 0; k < 4 && x < PX + 8 + 192; k++) {
        int32_t bw = w;
        while (x + bw <= PX + 8 + 192 && bw >= 3) {
            frame(x, PY + 26, bw - 1, 18, k ? C1 : C0);
            x += bw;
            if (fxs[X_SLICE] >= 4u && bw > 6) bw /= 2;  /* SHRINK */
            if (fxs[X_SLICE] < 4u) break;
        }
    }
    say(PX + 2, PY + 2, "ONE BAR: THE SLICE, AGAIN AND AGAIN", C1);
    say_wrap(PX + 2, PY + 56, TX("HOME > PERFORM: HOLD STUTTER, REVERSE (BACKWARDS) OR HALF (AN OCTAVE DOWN)"), C1, 37);
}
static uint32_t fx_g(uint32_t pg)                      /* a GLO effects page: 0 EFFECTS .. 4 CHORUS, 5 STUTTER */
{
    return pg == GP_STUTTER ? 5u : pg >= GP_EFFECTS && pg <= GP_CHORUS ? pg - GP_EFFECTS : 0u;
}
static uint32_t fx_page_base(uint32_t pg)              /* a GLO effects page's first knob in fxs */
{
    static const uint8_t B[6] = {X_DLEVEL, X_DTIME, X_RSIZE, X_SAMOUNT, X_CRATE, X_SLICE};
    return B[fx_g(pg)];
}
static uint32_t fx_page_n(uint32_t pg) { return pg == GP_SHIMMER ? 3u : pg == GP_STUTTER ? 1u : 4u; }
static void paint_effects(void)
{
    static const char *const A[6] = {
        "EVERY TRACK SENDS TO THREE SHARED EFFECTS (ENV > SENDS). THESE KNOBS: HOW MUCH COMES BACK. WASH: THE DELAY INTO THE REVERB",
        "ECHOES AT THE TEMPO. FEEDBACK: HOW MANY. TONE: DARKER OR THINNER EACH TIME. WIDTH: LEFT AND RIGHT TAKE TURNS",
        "A ROOM, A HALL, A CAVE. TONE: DARK OR BRIGHT. MOTION: IT DRIFTS, SO IT DOESN'T RING. DECAY ALL THE WAY: FOREVER",
        "THE REVERB'S TAIL PITCHED UP AND FED BACK IN, EACH PASS HIGHER: THE GLOWING TAIL. TONE: DARK OR BRIGHT",
        "TWO MOVING COPIES, LEFT AND RIGHT: WIDE AND WOBBLY. A SHORT TIME AND FEEDBACK: A FLANGER",
        "PERFORM'S HELD KEYS, ON THE SOUND ITSELF: THE SLICE PLAYING AS YOU PRESS, IN TIME. SHRINK: 1/4 DOWN TO 1/32",
    };
    static const char *const F[] = {"GLO", "NEXT PAGE"};
    uint32_t g = fx_g(page), k, base = fx_page_base(page), nk = fx_page_n(page);
    char vals[4][12];
    const char *names[4], *values[4];
    header("GLO");
    pagestrip();
    say_wrap(4, 26, A[g], C1, 38);
    switch (g) {
    case 0: pic_returns(); break;
    case 1: pic_delay(); break;
    case 2: pic_reverb(); break;
    case 3: pic_shimmer(); break;
    case 4: pic_chorus(); break;
    default: pic_stutter(); break;
    }
    pic_frame();
    for (k = 0; k < 4u; k++) {
        if (k < nk) { names[k] = fx_name(base + k); values[k] = fx_value(base + k, fxs[base + k], vals[k]); }
        else { names[k] = ""; values[k] = ""; }
    }
    knob_row(KNOB_Y, names, values);
    footer(F, 2);
}

/* ---- GLO: settings, and every control ---- */
static void skin_swatch(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t s)   /* skin s as a little screen, in its own colours */
{
    uint32_t j;
    box(x, y, w, h, C3);                                /* its ground, a header, text, quiet text, a rule, steps */
    box(x, y, w, h / 6, C0);
    box(x + 3, y + h * 7 / 24, w / 2, 2, C0);
    box(x + 3, y + h * 11 / 24, w * 3 / 8, 2, C1);
    box(x + 3, y + h * 15 / 24, w - 6, 1, C2);
    for (j = 0; j < 8u; j++) box(x + 3 + (int32_t)j * (w - 6) / 8, y + h * 18 / 24, (w - 6) / 8 - 1, h / 6, j % 3u == 0u ? C0 : j % 3u == 1u ? C2 : C1);
    if (nzone < NSKIN) { zone_t zn = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint8_t)s}; zone[nzone++] = zn; }
}
/* GLO > SKIN: the chosen skin's kind, each as a little screen in its own colours, the chosen one framed; PRESETS: all of
 * them (PICK) */
static const char *skin_group(uint32_t s, uint32_t *g0, uint32_t *g1);   /* (oss_pick.inc: a skin's kind, as listed) */
static uint32_t skin_at(uint32_t i);                    /* (oss_pick.inc: the ith, as listed) */
static void paint_skin(void)
{
    static const char *const F[] = {"PRESETS", "ALL OF THEM", "GLO", "NEXT PAGE"};
    static const char *const N[4] = {"SKIN", "", "", "PULSE"};
    static const char *const PN[PULSE_N] = {"OFF", "SOFT", "HARD"};
    const char *values[4] = {SKINS[skin % NSKIN].name, "", "", PN[pulse % PULSE_N]};
    uint32_t i, g0, g1;
    char b[40];
    header("GLO");
    pagestrip();
    b[0] = 0;
    cat(cat(b, skin_group(skin, &g0, &g1)), " (PRESETS: ALL 32)");
    say(4, 29, b, C1);
    for (i = g0; i < g1 && i < g0 + 8u; i++) {
        uint32_t s = skin_at(i);
        int32_t x = 4 + (int32_t)((i - g0) % 4u) * 59, y = 42 + (int32_t)((i - g0) / 4u) * 40;
        if (s == skin) { box(x - 2, y - 2, 59, 28, C0); box(x - 1, y - 1, 57, 26, C3); }
        skin_swatch(x, y, 55, 24, s);
        say(x, y + 27, SKINS[s].name, s == skin ? C0 : C1);
    }
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

/* GLO > MIDI: each track's channel and OUTPUT (the chosen one on the knobs), the clock out */
static void paint_midi(void)
{
    static const char *const F[] = {"ALGO", "THE TRACK", "GLO", "NEXT PAGE"};
#ifdef RECESS
    static const char *const N[4] = {"CHANNEL", "OUTPUT", "CLOCK OUT", "NOTES"};
#else
    static const char *const N[4] = {"CHANNEL", "OUTPUT", "CLOCK OUT", ""};
#endif
    char vals[4][12];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t t, n = ntr(), kit = kit_track();
    header("GLO");
    pagestrip();
#ifdef RECESS
    say_wrap(4, 30, TX("OUTPUT: THE VOICE, MIDI OUT OR BOTH. THE DRUMS AS GENERAL MIDI DRUMS; BASS AND VOX ON NOTES' CHANNEL."), C1, 38);
#else
    say_wrap(4, 30, TX("OUTPUT: THE VOICE, MIDI OUT ON THE CHANNEL, OR BOTH. LANES: ON THEIR TRACK'S."), C1, 38);
#endif
    for (t = 0; t < n; t++) {
        int32_t y = 64 + (int32_t)t * 11;
        char b[32], c[8];
        uint16_t ink = t == sel ? C0 : C1;
        if (t == sel) box(0, y - 1, 3, 9, C0);
        num(b, t + 1u, 0);
        say(6, y, b, ink);
        if (t == kit) { b[0] = 0; cat(b, "LANES"); } else if (stack_used(t, KIND_RH)) sentence(t, b, 21); else { b[0] = 0; cat(b, "EMPTY"); }
        say(16, y, b, ink);
        num(cat(c, "CH "), midi_ch(t) + 1u, 0);
        say(152, y, c, tracks[t].dest & DEST_MIDI ? ink : C2);
        say_r(236, y, DEST_NAME[tracks[t].dest & 3u], ink);
    }
    say_wrap(4, 64 + (int32_t)n * 11 + 6, set.clock ? TX("CLOCK OUT: NONE WHILE IT FOLLOWS USB CLOCK.")
             : midi_cfg.clock_out ? TX("CLOCK OUT: 24 A QUARTER, START WITH PLAY, STOP WITH STOP.") : "CLOCK OUT: OFF.", C1, 38);
    num(vals[0], midi_ch(sel) + 1u, 0);
    vals[1][0] = 0; cat(vals[1], DEST_NAME[tracks[sel % NTRACK].dest & 3u]);
    vals[2][0] = 0; cat(vals[2], midi_cfg.clock_out ? "ON" : "OFF");
    vals[3][0] = 0;
#ifdef RECESS
    num(cat(vals[3], "CHANNEL "), (midi_cfg.ch[1] & 15u) + 1u, 0);
#endif
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

/* GLO > LINK: two FM-1s as one over Bluetooth MIDI (oss_link.c): which one this is, a nudge, how they keep time */
static void paint_link(void)
{
    static const char *const F[] = {"GLO", "NEXT PAGE"};
    static const char *const N[4] = {"LINK", "NUDGE", "", ""};
    static const char *const ST[6] = {"OFF", "THE OTHER NOT HEARD", "HEARD: SETTING THE CLOCKS", "LOCKED", "", "FREE: THE LINK IS GONE, PLAYING ON"};
    char vals[4][12], l[48], *p;
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t s = link_state();
    header("GLO");
    pagestrip();
    say_wrap(4, 30, TX("TWO FM-1S AS ONE: THE LEADER'S TEMPO, HEARTBEAT, PLAY AND STOP; THE FOLLOWER KEEPS TIME WITH IT, "
                    "ITS PLAY AND STOP ASK THE LEADER. BLUETOOTH ON IN BOTH (SEL + HOME HELD, OPTIONS, BLUETOOTH); ON ONE, "
                    "THE OTHER PICKED BELOW IT."), C1, 38);
    if (link_needs_dock()) say_wrap(4, 112, TX("THIS FM1-DOCK SENDS NO MIDI FROM THE SOUND: LINK NEEDS A NEWER ONE."), C0, 38);
    else if (s) {
        say(4, 112, s == 4u ? (midi_cfg.link == 1u ? "BOTH LEAD: ONE OF THEM TO FOLLOW" : "BOTH FOLLOW: ONE OF THEM TO LEAD") : ST[s], s == 3u ? C0 : C1);
        if (s >= 2u && s != 4u) {
            int32_t d = link_delay_us(), e = link_err_us(), r = link_drift_ppm();
            p = cat(l, "DELAY ");
            p = cat(num(p, (uint32_t)d / 1000u, 0), ".");
            cat(num(p, (uint32_t)(d % 1000) / 100u, 0), " MS");
            say(4, 126, l, C1);
            if (midi_cfg.link == 2u && running) {
                p = cat(l, "OFF BY ");
                if (e < 0) { *p++ = '-'; e = -e; }
                p = cat(num(p, (uint32_t)e / 1000u, 0), ".");
                cat(num(p, (uint32_t)(e % 1000) / 100u, 0), " MS");
                say(4, 138, l, C1);
                p = cat(l, "DRIFT ");
                if (r < 0) { *p++ = '-'; r = -r; } else *p++ = '+';
                cat(num(p, (uint32_t)r, 0), " PPM");
                say(4, 150, l, C1);
            }
        }
    }
    vals[0][0] = vals[1][0] = vals[2][0] = vals[3][0] = 0;
    cat(vals[0], LINK_NAME[midi_cfg.link % 3u]);
    p = vals[1];
    if (midi_cfg.nudge > 0) *p++ = '+'; else if (midi_cfg.nudge < 0) *p++ = '-';
    cat(num(p, (uint32_t)(midi_cfg.nudge < 0 ? -midi_cfg.nudge : midi_cfg.nudge), 0), " MS");
    knob_row(KNOB_Y, N, values);
    footer(F, 2);
}

/* ---- GLO > MIXER: every track (and LANES' lanes; RECESS: its 16 lanes) a strip: its meter, its LEVEL (or PAN or a
 * send: PRESETS picks the row), four at once on the knobs (ALGORITHM: which four; past the last, the returns); the
 * returns, the mix going out and the guard. A white key mutes a strip (held a second: SOLO, again: all back) ---- */
#define MX_MAX 16u
static uint8_t mx_row, mx_bank, mx_k = 0xFFu, mx_s, mx_pre, mx_solo_on;
static uint32_t mx_ms, mx_was;
static float mx_m[NSEQ], mx_o, mx_g = 1.0f;
static const uint8_t MX_ROW[5] = {S_LEVEL, S_PAN, S_DELAY, S_REVERB, S_CHORUS};
static const char *const MX_RN[5] = {"LEVEL", "PAN", "DELAY", "REVERB", "CHORUS"};
static const float MX_SEG[16] = {0.708f, 0.501f, 0.355f, 0.251f, 0.178f, 0.126f, 0.089f, 0.063f,   /* (-3 dB a segment, */
                                 0.045f, 0.032f, 0.022f, 0.016f, 0.011f, 0.008f, 0.0056f, 0.004f};   /*  from -3 to -48) */
static uint32_t mx_strips(uint8_t *who)                 /* the strips, in order: tracks (not LANES), then LANES' lanes */
{
    uint32_t n = 0, l;
#ifdef RECESS
    for (l = 0; l < NLANE && n < MX_MAX; l++) who[n++] = (uint8_t)(NTRACK + l);
#else
    uint32_t t;
    for (t = 0; t < ntr(); t++) if (t != kit_track()) who[n++] = (uint8_t)t;
    if (kit_track() < ntr()) for (l = 0; l < NLANE && n < MX_MAX; l++) who[n++] = (uint8_t)(NTRACK + l);
#endif
    return n;
}
static uint8_t *mx_snd(uint32_t w) { return w < NTRACK ? tracks[w].snd : lanes[(w - NTRACK) % NLANE].snd; }
static uint32_t mx_muted(uint32_t w)
{
#ifdef RECESS
    if (w >= NTRACK) return rcs_soon((w - NTRACK) % NLANE);
#endif
    return w < NTRACK ? tracks[w].mute != 0 : lanes[(w - NTRACK) % NLANE].mute != 0;
}
static void mx_mute(uint32_t w, uint32_t m)             /* (at once) */
{
#ifdef RECESS
    if (w >= NTRACK) { rcs_set((w - NTRACK) % NLANE, m, 1u); return; }
#endif
    if (w < NTRACK) tracks[w].mute = (uint8_t)m; else lanes[(w - NTRACK) % NLANE].mute = (uint8_t)m;
}
static const char *mx_name(uint32_t w, char *b)         /* a strip's sound: its name, or its engine's */
{
    const uint8_t *snd = mx_snd(w);
    if (w >= NTRACK) return drum_of((w - NTRACK) % NLANE, b);
    b[0] = 0;
    if (snd[S_PRESET]) preset_label(snd[S_PRESET], b);
    if (!b[0]) sound_value(snd[S_ENGINE] % E_N, S_ENGINE, snd[S_ENGINE] % E_N, b);
    return b;
}
static void mx_knob_name(uint32_t s, uint32_t w, char *b)   /* "5 KICK": its number, its name (too long: its last word) */
{
    char nm[24], *p = num(b, s + 1u, 0), *last, *q;
    uint32_t room, len = 0;
    mx_name(w, nm);
    *p++ = ' ';
    room = 9u - (uint32_t)(p - b);
    last = nm;
    for (q = nm; *q; q++) { len++; if (*q == ' ') last = q + 1; }
    if (len <= room) last = nm;
    for (; *last && room; room--) *p++ = *last++;
    *p = 0;
}
static uint32_t mx_nbank(uint32_t n) { return (n + 3u) / 4u + 1u; }   /* (the strips by four, then the returns) */
static void mx_knob(uint32_t k, int32_t arg)
{
    uint8_t who[MX_MAX];
    uint32_t n = mx_strips(who), b = mx_bank % mx_nbank(n), s = b * 4u + k;
    if (b == mx_nbank(n) - 1u) {                        /* (the returns: EFFECTS' four) */
        uint32_t i = X_DLEVEL + k;
        fxs[i] = (uint8_t)clampi((int32_t)fxs[i] + arg, 0, (int32_t)fx_hi(i));
        return;
    }
    if (s < n) {
        uint8_t *snd = mx_snd(who[s]);
        uint32_t p = MX_ROW[mx_row % 5u];
        snd[p] = (uint8_t)clampi((int32_t)snd[p] + arg, 0, sound_param(snd[S_ENGINE] % E_N, p)->hi);
    }
}
static void mx_key(uint32_t k, uint32_t w)              /* a white key: its strip muted or back (held a second: SOLO) */

{
    uint8_t who[MX_MAX];
    uint32_t n = mx_strips(who);
    char b[40], nm[24], *p;
    if (w >= n) return;
    mx_pre = (uint8_t)mx_muted(who[w]);
    mx_mute(who[w], !mx_pre);
    mx_k = (uint8_t)k; mx_s = (uint8_t)w; mx_ms = H->ms();
    p = cat(cat(num(b, w + 1u, 0), " "), mx_name(who[w], nm));
    cat(p, mx_pre ? ": PLAYS" : ": MUTED");
    toast(b);
}
static void mx_solo(void)                               /* the key held a second: only its strip plays; again: all back */
{
    uint8_t who[MX_MAX];
    uint32_t n = mx_strips(who), i, s = mx_s;
    char b[40], nm[24];
    if (s >= n) return;
    mx_mute(who[s], mx_pre);                            /* (the press's own toggle, undone) */
    if (mx_solo_on == s + 1u) {
        for (i = 0; i < n; i++) mx_mute(who[i], mx_was >> i & 1u);
        mx_solo_on = 0;
        toast("SOLO OFF: EVERY STRIP AS IT WAS");
        return;
    }
    if (!mx_solo_on) for (mx_was = 0, i = 0; i < n; i++) mx_was |= mx_muted(who[i]) << i;
    for (i = 0; i < n; i++) mx_mute(who[i], i != s);
    mx_solo_on = (uint8_t)(s + 1u);
    cat(cat(num(cat(b, "SOLO: "), s + 1u, 0), " "), mx_name(who[s], nm));
    toast(b);
}
static void mx_meter_h(int32_t x, int32_t y, int32_t w, float v, uint32_t nseg)   /* (across: a row of segments) */
{
    uint32_t i, lit = 0;
    for (i = 0; i < nseg; i++) if (v >= MX_SEG[nseg - 1u - i]) lit = i + 1u;
    for (i = 0; i < nseg; i++) box(x + (int32_t)i * w / (int32_t)nseg, y, w / (int32_t)nseg - 1, 5, i < lit ? (i >= nseg - 2u ? C0 : C1) : C2);
}
static void paint_mixer(void)
{
    static const char *const F[] = {"WHITE KEY", "MUTE", "PRESETS", "ROW", "ALGO", "FOUR"};
    uint8_t who[MX_MAX];
    uint32_t n = mx_strips(who), nb = mx_nbank(n), b = mx_bank % nb, ret = b == nb - 1u, s, r, k, gdb = 0;
    int32_t sw = n <= 8u ? 26 : n <= 12u ? 18 : 14, x;
    float pk[NSEQ], out, g;
    char vals[4][12], nms[4][12], t[24];
    const char *names[4] = {0, 0, 0, 0}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    voice_meters(pk, &out, &g);
    for (s = 0; s < NSEQ; s++) mx_m[s] = pk[s] > mx_m[s] * 0.8f ? pk[s] : mx_m[s] * 0.8f;   /* (up at once, down slowly) */
    mx_o = out > mx_o * 0.8f ? out : mx_o * 0.8f;
    mx_g = g;
    header("GLO");
    pagestrip();
    for (x = 4, r = 0; r < 5u; r++) {                   /* the rows: what the knobs set */
        int32_t w = width(MX_RN[r]) + 6;
        if (r == mx_row % 5u && !ret) { box(x, 26, w, 10, C0); say(x + 3, 28, MX_RN[r], C3); }
        else say(x + 3, 28, MX_RN[r], ret ? C2 : C1);
        x += w + 4;
    }
    for (s = 0; s < n; s++) {                           /* the strips */
        uint32_t w = who[s], m = mx_muted(w), on = !ret && s / 4u == b, v, i, lit = 0;
        const uint8_t *snd = mx_snd(w);
        int32_t xs = 4 + (int32_t)s * sw, bw = sw - 8, vh, px;
        char nb2[4];
        for (i = 0; i < 16u; i++) if (mx_m[w] >= MX_SEG[15u - i]) lit = i + 1u;   /* its meter: 16 segments */
        for (i = 0; i < 16u; i++) box(xs + 1, 148 - (int32_t)i * 6, 3, 5, i < lit ? (i >= 14u ? C0 : C1) : C2);
        px = xs + 5 + (int32_t)snd[S_PAN] * (bw - 2) / 127;   /* its pan: a mark on a line */
        box(xs + 5, 45, bw, 1, C2);
        box(px, 43, 2, 5, mx_row % 5u == 1u && on ? C0 : C1);
        v = mx_row % 5u == 1u ? snd[S_LEVEL] : snd[MX_ROW[mx_row % 5u]];   /* its bar: the row's (PAN's row: LEVEL) */
        vh = 1 + (int32_t)v * 92 / 127;
        if (m) frame(xs + 5, 153 - vh, bw, vh, C1);
        else box(xs + 5, 153 - vh, bw, vh, on ? C0 : C1);
        num(nb2, s + 1u, 0);
        if (mx_solo_on == s + 1u) { box(xs + (sw - width(nb2)) / 2 - 2, 155, width(nb2) + 4, 10, C0); say(xs + (sw - width(nb2)) / 2, 157, nb2, C3); }
        else say(xs + (sw - width(nb2)) / 2, 157, nb2, m ? C2 : on ? C0 : C1);
    }
    if (!ret) box(4 + (int32_t)(b * 4u) * sw, 167, (int32_t)((n - b * 4u < 4u ? n - b * 4u : 4u)) * sw - 2, 2, C0);   /* (the four on the knobs) */
    for (x = 4, k = 0; k < 3u; k++) {                   /* the returns */
        static const char *const RN[3] = {"DELAY", "REVERB", "CHORUS"};
        int32_t w = width(RN[k]);
        say(x, 172, RN[k], ret ? C0 : C1);
        box(x + w + 3, 173, 24, 5, C2);
        box(x + w + 3, 173, 1 + (int32_t)fxs[X_DLEVEL + k] * 23 / (int32_t)(fx_hi(X_DLEVEL + k) ? fx_hi(X_DLEVEL + k) : 1u), 5, ret ? C0 : C1);
        x += w + 3 + 24 + 8;
    }
    if (ret) box(4, 181, x - 12, 2, C0);
    say(4, 185, "MIX", C1);                             /* the mix going out, and the guard */
    mx_meter_h(26, 186, 120, mx_o, 16u);
    {
        float th = 0.891f;
        for (gdb = 0; gdb < 40u && mx_g < th; gdb++) th *= 0.891f;   /* (how far the guard turns it down, in dB) */
    }
    if (gdb) { char *p = cat(t, "GUARD -"); cat(num(p, gdb, 0), " DB"); say_r(236, 185, t, C0); }
    else say_r(236, 185, "GUARD AT REST", C2);
    if (ret) {
        for (k = 0; k < 4u; k++) { names[k] = fx_name(X_DLEVEL + k); values[k] = fx_value(X_DLEVEL + k, fxs[X_DLEVEL + k], vals[k]); }
    } else for (k = 0; k < 4u; k++) {
        s = b * 4u + k;
        if (s >= n) { vals[k][0] = 0; continue; }
        mx_knob_name(s, who[s], nms[k]);
        names[k] = nms[k];
        sound_value(mx_snd(who[s])[S_ENGINE] % E_N, MX_ROW[mx_row % 5u], mx_snd(who[s])[MX_ROW[mx_row % 5u]], vals[k]);
    }
    knob_row(KNOB_Y, names, values);
    footer(F, 6);
}

static void paint_glo(void)
{
    if (page == GP_MIXER) { paint_mixer(); return; }
#ifdef RECESS
    if (page == GP_KEY) { rcs_glo_bus(); return; }      /* (RECESS: the drum bus and PUMP in the KEY's and SHIMMER's places) */
    if (page == GP_SHIMMER) { rcs_glo_pump(); return; }
    if (page == GP_THROWS || page == GP_RKEY) { rcs_glo_later(); return; }   /* (THROWS, the KEY) */
#endif
    if (page == 0u) {
        static const char *const F[] = {"GLO", "NEXT PAGE", "SAVE HELD", "SAVE THE SET"};
        static const char *const N[4] = {"TEMPO", "CLOCK", "TRACKS", "SWING"};
        char vals[4][10];
        const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
        header("GLO");
        pagestrip();
        num(vals[0], set.tempo, 0);
        vals[1][0] = 0; cat(vals[1], set.clock ? "USB" : "INTERNAL");
        num(vals[2], ntr(), 0);
        cat(num(vals[3], set.swing, 0), "%");
        say_wrap(4, 30, TX("TEMPO AND SWING: THE INTERNAL CLOCK; THE WHITE KEYS TAPPED IN TIME SET THE TEMPO. CLOCK USB: FOLLOW "
                        "MIDI CLOCK, START AND STOP FROM THE COMPUTER. TRACKS: HOW MANY PLAY AND SHOW (1-8)."), C1, 38);
        say_wrap(4, 100, TX("GLO AGAIN: THE NEXT PAGE. GLO HELD: EVERY PAGE, A WHITE KEY EACH."), C1, 38);
        if (glo_pick) {                                 /* PRESETS: a new set to start from */
            box(2, 126, 236, 26, C0);
#ifdef RECESS
            say(6, 130, "CLEAR EVERY PATTERN, SOUND AND SONG?", C3);   /* (RECESS: the whole set, as new) */
            say(6, 141, "SEL: YES. THE SAVED SETS STAY.", C3);
#else
            say(6, 130, glo_pick == 1u ? "START A NEW SET? ALL OF IT CLEARED" : "LOAD THE DEMO SET: 4 TRACKS?", C3);
            say(6, 141, "SEL: YES. UNSAVED CHANGES GO.", C3);
#endif
        } else {
            char b[40], *q = cat(b, "BUILT "), d[] = __DATE__;
            uint32_t i;
            for (i = 0; d[i]; i++) if (d[i] >= 'a' && d[i] <= 'z') d[i] = (char)(d[i] - 32);   /* (the font: capitals) */
            q = cat(cat(q, d), " ");
            cat(q, __TIME__);
#ifdef RECESS
            say(4, 130, "PRESETS: START FRESH (ALL OF IT CLEARED)", C1);
#else
            say(4, 130, "PRESETS: START A NEW SET, OR THE DEMO", C1);
#endif
            say(4, 150, b, C1);
            {                                           /* the load: the sound's share of its time, and if it has eased */
                static const char *const EASED[4] = {"", ". EASED: SWARMS THINNER", ". EASED: 8 AT MOST", ". EASED: 6 AT MOST"};
                char l[48], *r = cat(l, "LOAD ");
                r = cat(num(r, load_pct, 0), "%, AT MOST ");
                cat(num(r, load_top, 0), "% OF ITS TIME");
                say(4, 164, l, guard_lvl ? C0 : C1);
                r = cat(num(l, voice_busy(), 0), " OF 10 VOICES");
                cat(r, EASED[guard_lvl & 3u]);
                say(4, 176, l, guard_lvl ? C0 : C1);
            }
        }
        knob_row(KNOB_Y, N, values);
        footer(F, 4);
    } else if (page == GP_MIDI) paint_midi();
    else if (page == GP_LINK) paint_link();
    else if (page == GP_SKIN) paint_skin();
    else if (page == GP_KEY) {
        static const char *const F[] = {"GLO", "NEXT PAGE"};
        static const char *const N[4] = {"ROOT", "MOOD", "WALK", "DIRECTION"};
        static const char *const WALK[5] = {"STILL", "EVERY BAR", "2 BARS", "4 BARS", "8 BARS"};
        char vals[4][20], b[40];
        const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
        header("GLO");
        pagestrip();
        vals[0][0] = vals[1][0] = vals[2][0] = vals[3][0] = 0;
        cat(vals[0], ROOT_NAME[set.key_root % 12u]);
        cat(vals[1], SCALE_NAME[set.mood % NSCALE]);
        cat(vals[2], WALK[set.walk % 5u]);
        cat(vals[3], WD_NAME[set.walk_dir % WD_N]);
        say_wrap(4, 30, TX("THE KEY EVERYTHING PLAYS IN: EACH TRACK'S KEY (FX), SCALE, HARMONY, CHORDS, TONNETZ. WALK: EVERY "
                        "FEW BARS IT MOVES BY AN INTERVAL, TO THE RELATIVE OR PARALLEL AND BACK, A MODE BRIGHTER OR DARKER, "
                        "A MEDIANT, A KEY NEAR HOME."), C1, 38);
        cat(cat(cat(b, ROOT_NAME[(running ? key_now : set.key_root) % 12u]), " "), SCALE_NAME[(running ? mood_now : set.mood) % NSCALE]);
        say(4, 118, running && set.walk ? "PLAYING IN, NOW" : "PLAYING IN", C1);
        { uint32_t n = 0; while (b[n]) n++; if (n <= 19u) glyphs(4, 130, b, C0, 2); else say(4, 134, b, C0); }
        knob_row(KNOB_Y, N, values);
        footer(F, 2);
    } else if (page < GP_CONTROLS) paint_effects();
    else {
        static const char *const F[] = {"GLO", "BACK TO SETTINGS"};
        static const char *const R[] = {
            "HOME", "ALL TRACKS", "SEQ", "STEPS, ON THE WHITE KEYS", "EDIT", "THE CHAIN; AGAIN: A MODULE",
            "FX", "THE FX CHAIN", "LFO", "MODULATION", "ENV", "THE VOICE", "GLO", "SETTINGS, AND THIS PAGE",
            "AGAIN", "A BUTTON AGAIN: NEXT PAGE", "HELD", "ITS PAGES: A WHITE KEY GOES",
            "SELECT", "THE PAGE", "ALGO", "THE TRACK",
            "PRESETS", "WHAT GOES HERE (EMPTY TOO)", "KNOBS", "THE ROW AT THE BOTTOM",
            "BLACK KEYS", "TRACKS, SLOTS, MODULATORS", "WHITE KEYS", "SEQ: TAP A STEP. ELSE: PLAY",
            "OCT", "STEP PAGES, OR OCTAVE", "REC", "STEP RECORD IN SEQ",
            "SAVE HELD", "SAVE THE SET", "SEL HELD", "MORE: THE SCREEN SAYS WHAT", "LFO+KNOB", "ROUTE THE MODULATOR SHOWN",
        };
        uint32_t i;
        header("GLO");
        pagestrip();
        for (i = 0; i + 1u < sizeof R / sizeof R[0]; i += 2u) {
            int32_t y = 27 + (int32_t)(i / 2u) * 10, bw = width(R[i]) + 4;
            box(4, y, bw, 9, C0);
            say(6, y + 1, R[i], C3);
            say(76, y + 1, R[i + 1u], C0);
        }
        footer(F, 2);
    }
}

/* ---- SEL held: what it does here ---- */
static void paint_sel(void)
{
    const char *r[40];
    uint32_t n = 0, i;
    if (sec == S_SEQ) { r[n++] = "WHITE KEY"; r[n++] = "COPY A STEP, THEN PASTE"; }
#ifndef RECESS
    if (sec == S_SEQ && !on_kit()) { r[n++] = "SEQ"; r[n++] = "WRITE STEPS (SEQ > WRITE)"; }
    if (sec == S_SEQ) { r[n++] = "PRESETS"; r[n++] = on_kit() ? "DICE THE LANE, LEFT: BACK" : "DICE THE NOTES, LEFT: BACK"; }
#endif
    if (sec == S_SEQ && on_kit()) { r[n++] = "BLACK KEY"; r[n++] = "MUTE OR UNMUTE LANE 1-8"; }
#ifdef RECESS
    else if (sec == S_HOME && page == HP_DICE) { r[n++] = "BLACK KEY"; r[n++] = "ROLL LANE 9-16"; }
#else
    else if (sec == S_HOME && page == HP_LANES) { }    /* (its black keys: the same with SEL) */
#endif
#ifdef RECESS
    else if (sec == S_SEQ || sec == S_HOME) { r[n++] = "BLACK KEY"; r[n++] = "MUTE OR UNMUTE ITS TRACK"; }
#else
    else if (sec == S_SEQ || sec == S_HOME) { r[n++] = "BLACK KEY"; r[n++] = "MUTE IT; HELD 1 S: SOLO"; }
    if (sec == S_HOME) { r[n++] = "ALGO"; r[n++] = "COPY IT TO AN EMPTY TRACK"; }
    if (sec == S_HOME && page == HP_FREE) { r[n++] = "NOTHING"; r[n++] = "LET GO: ALL OF IT STILL"; }
    if (sec == S_LFO && page == 0u) { r[n++] = "BLACK KEY"; r[n++] = "THAT TRACK'S ROUTES ONLY"; r[n++] = "EDIT"; r[n++] = "REMOVE THE ROUTE"; }
    if (sec == S_GLO && page == 0u && glo_pick) { r[n++] = "NOTHING"; r[n++] = "LET GO: START IT"; }
#endif
    if ((sec == S_SEQ && page == (on_kit() ? (uint32_t)KP_LANE : (uint32_t)SP_TRACK))
#ifdef RECESS
        || (sec == S_HOME && page == HP_TRACKS)
#endif
       ) { r[n++] = "STEPS KNOB"; r[n++] = "TWICE AS LONG; LEFT: HALF"; }
    if (sec == S_HOME && page == HP_GENERATE) { r[n++] = "NOTHING"; r[n++] = "LET GO: BUILD THE TRACKS"; }
#ifndef RECESS
    if (sec == S_HOME && page == HP_LANES) { r[n++] = "STEPS KNOB"; r[n++] = "TWICE AS LONG; LEFT: HALF"; }
#endif
#ifdef RECESS
    if (sec == S_ENV && !on_kit() && sel < NTRACK) {
#else
    if (sec == S_ENV && sel < NTRACK) {                 /* (the drum machine too: the lane's page) */
#endif
        r[n++] = "PRESETS"; r[n++] = env_is_morph() ? "DICE AN OTHER, LEFT: BACK" : "DICE THIS PAGE, LEFT: BACK";
        if (env_is_morph()) { r[n++] = "ENV"; r[n++] = "THE OTHER: THIS SOUND"; }
    }
    r[n++] = "OCT- HELD"; r[n++] = "CLEAR: 1 S STEPS, 2 S ALL";
#ifdef RECESS
    r[n++] = "OCT+"; r[n++] = "UNDO THE LAST CLEAR";
#else
    r[n++] = "OCT+"; r[n++] = "UNDO THE LAST BIG CHANGE";
#endif
    if (sec == S_CHAIN || sec == S_EDIT || sec == S_FX) {
        r[n++] = "SELECT"; r[n++] = "MOVE THE MODULE ALONG";
#ifdef RECESS
        if (sec == S_CHAIN) { r[n++] = "PRESETS"; r[n++] = "COPY IT TO AN EMPTY SLOT"; }
        else { r[n++] = "PRESETS"; r[n++] = "DICE IT, LEFT: BACK"; r[n++] = "BLACK KEY"; r[n++] = "MARK MORE TO DICE TOGETHER"; }
#else
        r[n++] = "PRESETS"; r[n++] = "DICE IT, LEFT: BACK";
#endif
        if (sec == S_EDIT) {
            uint32_t kind, idx;
            chosen(&kind, &idx);
            if ((kind == KIND_RH && slot_of(ed(), kind, idx)->type == R_BREAKS) || (kind == KIND_PI && slot_of(ed(), kind, idx)->type == P_TUNES && ed() < NTRACK)) {
                r[n++] = "EDIT"; r[n++] = "WRITE IT AS THE STEPS";
            }
        }
#ifdef RECESS
        r[n++] = "ALGO"; r[n++] = on_kit() ? "COPY IT TO THE NEXT LANE" : "COPY IT TO THE NEXT TRACK";
#else
        r[n++] = "ALGO RIGHT"; r[n++] = on_kit() ? "COPY IT TO THE NEXT LANE" : "COPY IT TO THE NEXT TRACK";
        r[n++] = "ALGO LEFT"; r[n++] = on_kit() ? "COPY IT INTO THIS LANE" : "COPY IT INTO THIS TRACK";
#endif
    }
    r[n++] = "KNOB"; r[n++] = "TEN AT A TIME";
    r[n++] = "PLAY"; r[n++] = "FROM THE TOP";
    r[n++] = "ARP"; r[n++] = "FILL, WHILE HELD";
    r[n++] = "REC"; r[n++] = "CAPTURE WHAT IT PLAYED";
    if (sec == S_HOME && page == HP_SCENES) { r[n++] = "BLACK KEY"; r[n++] = "KEEP THE SET IN THAT SCENE"; }
#ifndef RECESS
    if (sec == S_HOME && page == HP_SECTIONS) { r[n++] = "BLACK KEY"; r[n++] = "KEEP THE SET IN THAT ONE"; }
#endif
    r[n++] = "SAVE"; r[n++] = "BACK TO THE SAVED SET";
    r[n++] = "GLO"; r[n++] = "HELP: THIS SCREEN IN FULL";
#ifndef RECESS
    r[n++] = "HOME HELD"; r[n++] = "FM1-DOCK (THE OTHER APPS)";
#endif
    box(0, 12, 240, 217, C3);
    frame(2, 14, 236, 212, C0);
    say(10, 22, "SEL HELD, AND ...", C1);
    if (clr_held) {                                     /* SEL + OCT- held: how far it has gone */
        uint32_t el = H->ms() - clr_ms;
        int32_t bw = (int32_t)(el > 2000u ? 2000u : el) * 216 / 2000;
        box(10, 34, 216, 1, C1); box(10 + 108, 31, 1, 7, C1);
        box(10, 32, bw, 5, C0);
        if (on_kit()) say(10, 39, clr_stage >= 2u ? "THE WHOLE LANE: CLEARED" : clr_stage ? "ITS STEPS: CLEARED. ON: THE LANE" : "THE LANE'S STEPS AT 1 S, ALL AT 2 S", C0);
        else say(10, 39, clr_stage >= 2u ? "THE WHOLE TRACK: CLEARED" : clr_stage ? "THE STEPS: CLEARED. ON: THE TRACK" : "THE STEPS AT 1 S, THE TRACK AT 2 S", C0);
    }
    for (i = 0; i + 1u < n; i += 2u) {
        int32_t rows = (int32_t)(n / 2u), gap = rows > 10 ? 166 / (rows - 1) : 17;   /* (more than 10: closer) */
        int32_t y = 48 + (int32_t)(i / 2u) * gap, bw = width(r[i]) + 4;
        box(10, y, bw, 11, C0);
        say(12, y + 2, r[i], C3);
        say(80, y + 2, r[i + 1u], C0);
    }
}

/* ---- the frame ---- */
#include "oss_help.inc"                                 /* (HELP: SEL + GLO) */
#include "oss_pick.inc"                                 /* (PICK: PRESETS where it chooses a module, a type, a sound, a style) */

static const uint8_t PL_SECS[7] = {S_HOME, S_SEQ, S_EDIT, S_FX, S_LFO, S_ENV, S_GLO};   /* (the list's sections: black keys 1-7) */
static const char *const PL_SN[7] = {"HOME", "SEQ", "EDIT", "FX", "LFO", "ENV", "GLO"};
static uint32_t pl_npages(uint32_t s) { uint32_t s0 = sec, n; sec = s; n = npages(); sec = s0; return n; }
static void paint_plist(void)                          /* a section's button held: its pages, a white key each; a black key */
{                                                       /* lists another section's */
    static const char *const F[] = {"WHITE KEY", "GO THERE", "BLACK KEY", "SECTION"};
    uint32_t s0 = sec, n, i, half, cur, k;
    int32_t h, x;
    sec = pl_sec == S_CHAIN ? S_EDIT : pl_sec;          /* (its pages' names, as if there) */
    n = npages(); half = (n + 1u) / 2u;
    cur = sec == s0 || (sec == S_EDIT && s0 == S_FX && via_chain) ? (page < n ? page : 0u) : 0xFFu;
    h = 36 + (int32_t)half * 17;
    box(6, 28, 228, h, C3);
    frame(6, 28, 228, h, C0);
    box(6, 28, 228, 12, C0);
    for (x = 10, k = 0; k < 7u; k++) {                  /* the sections, the listed one inverted (black keys 1-7) */
        int32_t w = width(PL_SN[k]) + 6;
        if (PL_SECS[k] == sec) { box(x - 3, 29, w, 10, C3); say(x, 31, PL_SN[k], C0); }
        else say(x, 31, PL_SN[k], C3);
        x += w + 4;
    }
    say(10, 44, sec == s0 ? "ITS PAGES" : "ITS PAGES: A WHITE KEY GOES THERE", C1);
    for (i = 0; i < n; i++) {
        int32_t col = i >= half, xx = 12 + col * 112, y = 60 + (int32_t)(col ? i - half : i) * 17;
        char b[24], nb[16];
        cat(cat(num(b, i + 1u, 0), " "), page_name(i, nb));
        if (i == cur) { box(xx - 3, y - 3, 106, 13, C0); say(xx, y, b, C3); }
        else say(xx, y, b, C0);
    }
    sec = s0;
    footer(F, 4);
}

#ifndef RECESS
static uint8_t hint_seen;                               /* (a section's hint: once, its first visit after switching on) */
static void hint(void)
{
    static const char *const HINT[S_CHAIN + 1u] = {
        "HOLD SEL: MORE. HOLD HOME: ITS PAGES",          /* HOME */
        "SEL + PRESETS: DICE THE NOTES",                 /* SEQ (the drum machine's below) */
        "SEL + PRESETS: DICE. SAVE HELD: KEEP IT",       /* EDIT */
        "SEL + PRESETS: DICE. SAVE HELD: KEEP IT",       /* FX */
        "HOLD LFO, TURN A KNOB: ROUTE IT",               /* LFO */
        "PRESETS: SOUNDS. SAVE HELD: KEEP IT",           /* ENV */
        "SEL + GLO: HELP, EVERY BUTTON",                 /* GLO */
        "SEL + ALGO: COPY. SAVE HELD: THE CHAIN",        /* CHAIN */
    };
    if (sec > S_CHAIN || hint_seen >> sec & 1u || H->ms() < toast_until) return;   /* (a message on show: after it) */
    hint_seen |= (uint8_t)(1u << sec);
    toast(sec == S_SEQ && on_kit() ? "ALGO: THE LANE. SEL + PRESETS: DICE" : HINT[sec]);
    toast_until = H->ms() + 4000u;
}
#ifdef OSS_TEST
void ui_hints_again(void) { hint_seen = 0; }            /* (the tests: as after switching on) */
#endif
#endif

static void paint(void)
{
    meter_on = (uint8_t)(sec == S_GLO && page == GP_MIXER);   /* (the meters measure only while on show) */
    nzone = 0;
    if (help_on) { paint_help(); return; }
    if (pk_on) { paint_pick(); return; }
#ifndef RECESS
    if (picking == PKS_MODULE || picking == PKS_CHAIN) { paint_slots_own(); return; }   /* (SAVE held on EDIT or the CHAIN) */
#endif
    box(0, 0, 240, 240, C3);
    switch (sec) {
    case S_SEQ: paint_seq(); break;
    case S_EDIT: case S_FX: if (keystage()) paint_key(); else paint_slots(); break;
    case S_CHAIN: paint_chain(); break;
    case S_LFO: paint_lfo(); break;
    case S_ENV: paint_env(); break;
    case S_GLO: paint_glo(); break;
    default: paint_home(); break;
    }
#ifndef RECESS
    if (hint_seen != 0xFFu) { uint32_t tu = toast_until; hint(); if (toast_until != tu) footer(0, 0); }   /* (shown at once) */
#endif
    if (lfo_held) {                                     /* what LFO + a knob will do */
        char b[48], nm[16];
        box(0, 0, 240, 11, C0);
        if (mods[mod_sel].type) cat(cat(cat(b, "TURN A KNOB: "), mod_name(mod_sel, nm)), " GOES THERE");
        else cat(b, "THIS MODULATOR IS OFF: PRESETS ON LFO");
        say(4, 2, b, C3);
    }
    if (sel_held) paint_sel();
    if (pl_on) paint_plist();
}

/* ---- the lights: the button you're in; the keys' steps, tracks, slots ---- */
static void led(uint32_t id, uint32_t on) { if (led_now[id] != on) { led_now[id] = (uint8_t)on; H->led(id, on); } }

static int key_has_role(uint32_t k)                     /* the key does something on this page (not a note) */
{
    int b = BLACK_OF[k], w = WHITE_OF[k];
    uint32_t i;
    switch (sec) {
    case S_HOME:
        if (page == HP_PERFORM || page == HP_ORACLE) return (w >= 0 && w < PF_N) || (b >= 0 && b < 8);
        if (page == HP_SCENES) return b >= 0 && b < (int)NSCENE;
#ifndef RECESS
        if (page == HP_SECTIONS) return (b >= 0 && b < (int)NSCENE) || (w >= 0 && w < (int)NTRACK);
#endif
        return b >= 0 && b < 8;
    case S_SEQ: return 1;
    case S_EDIT: for (i = 0; i < 6u; i++) if (EDIT_BLACK[i] == (uint8_t)b && b >= 0) return 1; return 0;
    case S_FX: return b >= 0 && (b < (int)NFX || (b == (int)NFX && !on_kit()));
    case S_CHAIN: return b >= 0 && b < (int)NSLOT;
    case S_LFO: return b >= 0 && b < (int)NMOD;
    default: return 0;
    }
}

static uint32_t playing_key(void)                       /* the key of the chosen track's note (an octave that fits) */
{
    int32_t k = (int32_t)now_note[ed()] - 53 - 12 * octave;
    while (k < 0) k += 12;
    while (k > 26) k -= 12;
    return (uint32_t)k;
}

static void lights(void)
{
    static const uint8_t SECBTN[7] = {HB_BTN_HOME, HB_BTN_SEQ, HB_BTN_EDIT, HB_BTN_FX, HB_BTN_LFO, HB_BTN_ENV, HB_BTN_GLO};
    uint32_t i, k, len = track_len(ed());
#ifndef RECESS
    uint32_t mva;
#endif
    for (i = 0; i < 7u; i++) led(SECBTN[i], sec == i || (i == S_EDIT && sec == S_CHAIN) || (i == S_LFO && lfo_held) ? 1u : 0u);
    led(HB_BTN_PLAY, running ? 1u : 0u);
    led(HB_BTN_REC, rec_on ? 1u : 0u);
    led(HB_BTN_SEL, sel_held ? 1u : 0u);
#ifdef RECESS
    led(HB_BTN_ARP, pat_queued() < NPAT ? (H->ms() / 250u) & 1u : sec == S_HOME && page == HP_ORACLE ? 1u : 2u);   /* PATTERN */
#else
    led(HB_BTN_ARP, arp_fill ? 1u : track_has(ed(), F_ARP) >= 0 ? 2u : 0u);   /* glows: the track has one */
#endif
    led(HB_BTN_SAVE, save_held ? 1u : 0u);
#ifdef RECESS
    if (sec == S_HOME && page == HP_TRACKS) len = rcs_maxlen();   /* (the grid: every lane's pages) */
    if ((sec == S_SEQ && !rec_on) || (sec == S_HOME && page == HP_TRACKS)) { led(HB_BTN_OCT_DOWN, step_page > 0u ? 1u : 0u); led(HB_BTN_OCT_UP, (step_page + 1u) * 16u < len ? 1u : 0u); }
#else
    if (sec == S_SEQ && !rec_on) { led(HB_BTN_OCT_DOWN, step_page > 0u ? 1u : 0u); led(HB_BTN_OCT_UP, (step_page + 1u) * 16u < len ? 1u : 0u); }
#endif
#ifndef RECESS
    else if (sec == S_HOME && page == HP_GENERATE) { led(HB_BTN_OCT_DOWN, build_n && build_at ? 1u : 0u); led(HB_BTN_OCT_UP, build_at + 1u < build_n ? 1u : 0u); }
#endif
    else { led(HB_BTN_OCT_DOWN, octave < 0 ? 1u : 0u); led(HB_BTN_OCT_UP, octave > 0 ? 1u : 0u); }
#ifndef RECESS
    if (pl_on) {                                        /* a section's pages listed (its button held): a white key a page, the
                                                         * one you're on bright; black keys 1-7 the sections, the listed one */
        uint32_t ls = pl_sec == S_CHAIN ? S_EDIT : pl_sec, np = pl_npages(ls);
        uint32_t cur = ls == sec || (ls == S_EDIT && sec == S_FX && via_chain) ? page : 0xFFu;
        for (k = 0; k < 27u; k++) {
            int b = BLACK_OF[k], w = WHITE_OF[k];
            led(HB_LED_KEY(k), w >= 0 ? ((uint32_t)w < np ? ((uint32_t)w == cur ? 1u : 2u) : 0u) : b >= 0 && b < 7 ? (PL_SECS[b] == ls ? 1u : 2u) : 0u);
        }
        return;
    }
    mva = sec == S_HOME && page == HP_FREE ? mv_moving() : 0u;
#endif
    for (k = 0; k < 27u; k++) {
        int b = BLACK_OF[k], w = WHITE_OF[k];
        uint32_t on = key_role[k] == KR_PLAY ? 1u : 0u;  /* a key playing: lit while held */
#ifdef RECESS
        uint32_t r = rcs_led(k);
        if (r != 0xFFu) { led(HB_LED_KEY(k), on ? 1u : r); continue; }
#endif
        if (!rec_on && !on) {
            if (sec == S_HOME && (page == HP_PERFORM || page == HP_ORACLE) && (b >= 0 || w >= 0)) {
                if (b >= 0) on = b < 8 && (uint32_t)b < ntr() ? (tracks[b].mute ? 2u : 1u) : 0u;
                else on = w < PF_N ? ((perf >> w) & 1u || (w == PF_FILL && fill_on) ? 1u : 2u) : 0u;
            } else if (sec == S_HOME && page == HP_GENERATE && b >= 0) on = b < 8 && (uint32_t)b < ntr() ? (gen.lock >> b & 1u ? 1u : 2u) : 0u;
#ifndef RECESS
            else if (sec == S_HOME && page == HP_LANES && b >= 0)   /* (the lanes: on, muted, blinking: at the bar) */
                on = b < (int)NLANE && kit_track() < NTRACK ? ((mq_set ^ mq_seen) >> b & 1u ? (H->ms() / 250u) & 1u : lanes[b].mute ? 2u : 1u) : 0u;
#endif
            else if (sec == S_HOME && page == HP_SCENES && b >= 0) on = b < (int)NSCENE && scenes[b].used ? ((uint32_t)b == set.scene_a || (uint32_t)b == set.scene_b ? 1u : 2u) : 0u;
#ifndef RECESS
            else if (sec == S_HOME && page == HP_SECTIONS && (b >= 0 || w >= 0))   /* (black: the sections, the chosen one bright;
                                                         * white: the tracks, bright where they play in it) */
                on = b >= 0 ? (b < (int)NSCENE && (scenes[b].used || sec_cur == (uint32_t)b) ? (sec_cur == (uint32_t)b ? 1u : 2u) : 0u)
                            : w < (int)ntr() && scenes[sec_cur].used ? (scene_plays(sec_cur, (uint32_t)w) ? 1u : 2u) : 0u;
            else if (sec == S_HOME && page == HP_FREE && w >= 0) on = (uint32_t)w < MV_N && mva >> w & 1u ? (MV_STILL(w) ? 2u : 1u) : 0u;   /* (MOVING:
                                                         * bright, moving; dim, held still) */
#endif
            else if (on_kit() && sec == S_SEQ && sel_held && b >= 0 && b < (int)NLANE) on = lanes[b].mute ? 2u : 1u;   /* (the lanes' mutes) */
            else if (on_kit() && sec != S_SEQ && w >= 0 && w < (int)NLANE) on = now_gate[NTRACK + (uint32_t)w] ? 1u : (uint32_t)w == lane ? 2u : 0u;
            else if ((sec == S_HOME || sec == S_SEQ) && b >= 0 && b < 8) on = (uint32_t)b == sel ? 1u : (uint32_t)b < ntr() ? 2u : 0u;
            else if (sec == S_SEQ && w >= 0) {
                uint32_t st = step_page * 16u + (uint32_t)w;
                if (st < len) on = (held_steps >> w) & 1u ? 1u : running && pos[ed()] == st ? 1u : TR(ed())->note[st] <= 127u ? 2u : 0u;
            } else if (sec == S_EDIT && b >= 0) {
                for (i = 0; i < 6u; i++)
                    if (EDIT_BLACK[i] == (uint8_t)b) {
                        const slot_t *s = slot_of(ed(), i < NRH ? KIND_RH : KIND_PI, i % NRH);
                        on = i == e_slot ? 1u : s->type ? 2u : 0u;
                    }
            } else if (sec == S_FX && b >= 0 && b < (int)NFX) on = (uint32_t)b == f_slot ? 1u : slot_of(ed(), KIND_FX, (uint32_t)b)->type ? 2u : 0u;
            else if (sec == S_FX && b == (int)NFX && key_here()) on = keystage() ? 1u : lock_pcs(key_trk()) ? 2u : 0u;
            else if (sec == S_CHAIN && b >= 0) {
                for (i = 0; i < NSLOT; i++)
                    if (CHAIN_BLACK[i] == (uint8_t)b) {
                        uint32_t kk = i < NRH ? KIND_RH : i < NRH + NPI ? KIND_PI : KIND_FX;
                        const slot_t *s = slot_of(ed(), kk, kk == KIND_RH ? i : kk == KIND_PI ? i - NRH : i - NRH - NPI);
                        on = i == chain_pos % NSLOT ? 1u : s->type ? 2u : 0u;
                    }
            }
            else if (sec == S_LFO && b >= 0 && b < (int)NMOD) on = (uint32_t)b == mod_sel ? 1u : mods[b].type ? 2u : 0u;
            else if (sec != S_SEQ && !on_kit() && !key_has_role(k) && now_gate[ed()] && k == playing_key()) on = 1u;   /* the note playing */
        }
        led(HB_LED_KEY(k), on);
    }
}

/* PULSE: the ground brightens on each beat while playing and fades in a sixth of a second, in three steps (each a
 * whole screen sent); the bar's first beat harder */
static uint32_t pulse_now(void)
{
    float c, ms;
    uint32_t beat;
    if (!pulse || !running) return 0;
    c = seq_clock();                                    /* (16ths since PLAY) */
    beat = (uint32_t)(c * 0.25f);
    ms = (c - (float)beat * 4.0f) * seq_sixteenth() * (1000.0f / 44100.0f);
    if (ms < 0.0f || ms >= 170.0f) return 0;
    return (3u - (uint32_t)(ms * (3.0f / 170.0f))) * (pulse == PULSE_HARD ? 72u : 34u) * (beat % 4u ? 3u : 5u) / 5u;
}

/* the skin and PULSE: the FM-1's (the module's settings record), whatever set is loaded */
typedef struct { uint32_t magic; uint8_t skin, pulse, spare[10]; } prefs_t;   /* (as it was before FAVOURITES) */
#define PREFS_MAGIC 0x4E4B534Fu                         /* "OSKN" */
typedef struct { uint32_t magic; uint8_t skin, pulse, spare[10]; uint8_t fav[FAV_OLD2]; } prefs2_t;   /* and PICK's first FAVOURITES */
#define PREFS2_MAGIC 0x324B534Fu                        /* "OSK2" */
#define FAV_ROOM 128u                                   /* (FAVOURITES' room from OSK3 on: 1024 stars) */
typedef struct { uint32_t magic; uint8_t skin, pulse, spare[10]; uint8_t fav[FAV_ROOM]; } prefs3_t;
#define PREFS3_MAGIC 0x334B534Fu                        /* "OSK3" */
#ifndef RECESS
typedef struct { prefs3_t p; build_t star[NBUILD]; } prefs4_t;   /* (OLDSCHOOL) and GENERATE's starred builds after it (an older
                                                         * version reads the start, as ever) */
_Static_assert(sizeof(prefs4_t) <= 240u, "the FM-1's settings record holds 240 bytes");
#endif
_Static_assert(sizeof(prefs3_t) <= 240u && FAV_BYTES <= FAV_ROOM, "the FM-1's settings record holds 240 bytes");
static void prefs_put(void)
{
#ifdef RECESS
    prefs3_t r;
#else
    prefs4_t r4;
    prefs3_t *const rp = &r4.p;
#define r (*rp)
    uint32_t n = 0;
#endif
    uint32_t i;
    r.magic = PREFS3_MAGIC; r.skin = skin; r.pulse = pulse;
    for (i = 0; i < sizeof r.spare; i++) r.spare[i] = 0;
    for (i = 0; i < FAV_ROOM; i++) r.fav[i] = i < FAV_BYTES ? pk_favs[i] : 0u;
#ifdef RECESS
    H->save(&r, sizeof r);                              /* (fm1-dock writes it when nothing plays) */
#else
    for (i = 0; i < build_n; i++) if (builds[i].how & 32u) r4.star[n++] = builds[i];
    while (n < NBUILD) { static const build_t none; r4.star[n++] = none; }
    H->save(&r4, sizeof r4);
#undef r
#endif
}
void ui_skin_set(uint32_t s, uint32_t p)
{
    skin = (uint8_t)(s % NSKIN); pulse = (uint8_t)(p < PULSE_N ? p : PULSE_OFF);
    prefs_put();
    dirty = 1u;
}
uint32_t ui_skin(void) { return skin; }
uint32_t ui_pulse(void) { return pulse; }

/* SOLO: a track's black key held a second, where it mutes (SEL + it; PERFORM's black keys): only it plays; held
 * again on it, every track as it was. TAP: GLO > SETTINGS' white keys, in time: 4 taps set the TEMPO */
static uint8_t solo_k = 0xFFu, solo_t, solo_pre, solo_on, solo_was;
static uint32_t solo_ms, tap_at[4], tap_n;
static void solo_arm(uint32_t k, uint32_t t, uint32_t was) { solo_k = (uint8_t)k; solo_t = (uint8_t)t; solo_pre = (uint8_t)was; solo_ms = H->ms(); }
static void solo_now(void)
{
    uint32_t i, t = solo_t;
    char b[32];
#ifdef RECESS
    (void)i; (void)t; (void)b;
    rcs_solo();                                         /* (RECESS: the lanes) */
    return;
#endif
    tracks[t].mute = solo_pre;                          /* (the press's own mute, undone) */
    if (solo_on == t + 1u) {
        for (i = 0; i < NTRACK; i++) tracks[i].mute = (uint8_t)(solo_was >> i & 1u);
        solo_on = 0;
        toast("SOLO OFF: EVERY TRACK AS IT WAS");
        return;
    }
    if (!solo_on) for (solo_was = 0, i = 0; i < NTRACK; i++) solo_was = (uint8_t)(solo_was | (tracks[i].mute ? 1u : 0u) << i);
    for (i = 0; i < NTRACK; i++) tracks[i].mute = i != t;
    solo_on = (uint8_t)(t + 1u);
    num(cat(b, "SOLO: TRACK "), t + 1u, 0);
    toast(b);
}
static void tap_tempo(void)
{
    uint32_t now = H->ms();
    char b[32];
    if (set.clock) { toast("THE TEMPO FOLLOWS THE USB CLOCK"); return; }
    if (link_following()) { toast("LINKED: THE LEADER SETS THE TEMPO"); return; }
    if (tap_n && now - tap_at[(tap_n - 1u) % 4u] > 2000u) tap_n = 0;   /* (a pause: from the start) */
    tap_at[tap_n % 4u] = now; tap_n++;
    if (tap_n < 4u) { num(cat(num(cat(b, "TAP "), tap_n, 0), " OF "), 4u, 0); toast(b); return; }
    {
        uint32_t span = now - tap_at[(tap_n - 4u) % 4u];   /* (the last three gaps) */
        set.tempo = (uint8_t)clampi((int32_t)((180000u + span / 2u) / (span ? span : 1u)), 40, 240);
        cat(num(cat(b, "TEMPO "), set.tempo, 0), " (TAPPED)");
        toast(b);
    }
}

void ui_draw(uint32_t full)
{
    uint32_t now = H->ms();
#ifdef RECESS
    lane_ctx();
#endif
#ifndef RECESS
    if (sec == S_HOME && page == HP_LANES && kit_track() < ntr() && sel != kit_track()) choose_track(kit_track());   /* (the
                                                         * lanes: LANES' track chosen, its lanes on the keys and knobs) */
#endif
    if (sel < NTRACK && pic_track != sel) { pic_track = (uint8_t)sel; seq_preview(); }   /* (another track on show: its pictures) */
    pick_tick(now);                                     /* (PICK: PRESETS at rest, the highlighted one tried) */
    if (now - scope_ms >= 55u) {                        /* the modulators, for their pictures */
        uint32_t m;
        scope_ms = now;
        for (m = 0; m < NMOD; m++) scope[m][scope_n % 128u] = (int8_t)(mod_out[m] >> 8);
        scope_n++;
        if (sec == S_LFO || sec == S_CHAIN || sec == S_EDIT || sec == S_FX || (sec == S_GLO && page == GP_MIXER)) dirty = 1u;   /* (the
                                                         * pictures move; the MIXER's meters) */
    }
    {
        static uint32_t said, gsaid;
        if (oracle_n != said) { said = oracle_n; toast(oracle_said); }   /* the ORACLE's card */
        if (gen_n != gsaid) { gsaid = gen_n; if (gen_said[0]) toast(gen_said); gen_said[0] = 0; dirty = 1u; }   /* ENDLESS */
    }
    if (save_held && !save_done && now - save_ms >= 700u) {
        save_done = 1u;
        if (sec == S_ENV && !on_kit() && !picking) {    /* on ENV: the track's sound, into one of your slots */
            uint32_t k;
            picking = 1u; pick_slot = 0;
            for (k = 0; k < NMINE; k++) if (!mine_used(k)) { pick_slot = k; break; }
            toast("PRESETS: A SLOT. SAVE: INTO IT");
#ifndef RECESS
        } else if (!picking && (sec == S_CHAIN || ((sec == S_EDIT || sec == S_FX) && !keystage()))) {   /* a chain, or a module */
            uint32_t k, kind, idx, n = sec == S_CHAIN ? NOWNC : NOWNM;
            chosen(&kind, &idx);
            if (sec != S_CHAIN && !slot_of(ed(), kind, idx)->type) toast("NOTHING HERE TO KEEP");
            else {
                picking = sec == S_CHAIN ? PKS_CHAIN : PKS_MODULE; pick_slot = 0;
                for (k = 0; k < n; k++) if (picking == PKS_CHAIN ? !own_chain_used(k) : !own_mod_kind(k)) { pick_slot = k; break; }
                toast(picking == PKS_CHAIN ? "PRESETS: A SLOT. SAVE: THE CHAIN INTO IT" : "PRESETS: A SLOT. SAVE: THE MODULE INTO IT");
                dirty = 1u;
            }
#endif
#ifdef RECESS
        } else if (!picking) rcs_save();
#else
        } else if (!picking) toast(seq_save() == 0 ? "SAVED" : "COULD NOT SAVE");
#endif
    }
    if (clr_held && !sel_held) clr_held = 0;
    if (pl_btn && !pl_on && now - pl_ms >= 400u && npages() > 1u && !(sec == S_EDIT || sec == S_FX ? keystage() : 0)) {
        pl_on = 1u; dirty = 1u;                         /* (held: its pages) */
    }
#ifdef RECESS
    rcs_poll();
#endif
    if (clr_held && clr_stage == 0u && now - clr_ms >= 1000u) {   /* SEL + OCT- held a second: the steps */
        seq_clear_steps(ed()); clr_stage = 1u; cursor = 0; step_page = 0; held_steps = 0;
        toast(on_kit() ? "LANE'S STEPS CLEARED. HOLD ON: ALL OF IT" : "STEPS CLEARED. HOLD ON: THE WHOLE TRACK");
    }
    if (clr_held && clr_stage == 1u && now - clr_ms >= 2000u) {   /* two: the track (the undo keeps it as before both) */
        clr_stage = 2u;
        seq_undo();                                     /* (back to before the steps went, so one undo brings all of it back) */
        seq_clear_track(ed());
        toast(on_kit() ? "LANE CLEARED: ITS STEPS, ITS SOUND KEPT" : "TRACK CLEARED: STEPS AND STEPS, ITS SOUND KEPT");
    }
    if (clr_held) dirty = 1u;
    if (pv_note[16] <= 127u && now - note_ms > 300u) pv_off(16);   /* (a step heard by a knob: let go) */
    if (solo_k <= 127u && now - solo_ms >= 1000u) { solo_k = 0xFFu; solo_now(); dirty = 1u; }   /* a black key held: SOLO */
    if (mx_k <= 127u && now - mx_ms >= 1000u) { mx_k = 0xFFu; mx_solo(); dirty = 1u; }   /* MIXER: a white key held: SOLO */
    if (running && !rec_on && !held_steps && track_len(ed()) > 16u && now - page_ms > 4000u && step_page != pos[ed()] / 16u) {
        step_page = pos[ed()] / 16u;                     /* left alone, the step page follows the playhead */
        dirty = 1u;
    }
    lights();
    flash = pulse_now();
    if (!full && (!dirty || load_top >= 75u) && now - last_paint < (!running ? 150u : load_top >= 75u ? 80u : 33u)) {   /* (busy: fewer frames, */
                                                                                                                       /*  more of the main loop for MIDI) */
        if (flash != flash_shown) flush(0);             /* (the PULSE: the same screen, its ground brighter) */
        return;
    }
    last_paint = now;
    dirty = 0u;
    paint();
    flush(full);
}

/* ---- the panel ---- */
uint32_t ui_track(void) { return sel; }

/* a key plays on what OUTPUT says: the voice (OFF too: a key is always heard), MIDI out on the track's channel; a
 * note that came in as MIDI is not sent out again */
static uint8_t from_midi;
static void play_key(uint32_t t, uint32_t key, uint32_t vel)
{
    uint32_t o = out_of(t);
    if (!vel || !o || (o & DEST_VOICE)) voice_key(t, key, vel);
    if (!vel) midi_live(0, key, 0);                     /* (its note off, if it went out: whatever track it went on) */
    else if (!from_midi && (o & DEST_MIDI)) midi_live(t, key, vel);
}
static void play_lane(uint32_t l, uint32_t note, uint32_t vel)   /* a lane hit (vel 0: its key let go): its drum */
{
    uint32_t o = out_of(NTRACK + l % NLANE);
    if (vel && (!o || (o & DEST_VOICE))) voice_lane_hit(l, note, vel);
#ifndef RECESS
    if (!vel && LANE_SYNTH(l)) voice_lane_off(l % NLANE);   /* (a synth lane: held till its key is let go) */
#endif
    if (!vel) midi_live(NTRACK + l % NLANE, note, 0);   /* (the note: a BASS lane's; a drum's is its lane's) */
    else if (!from_midi && (o & DEST_MIDI)) midi_live(NTRACK + l % NLANE, note, vel);
}

static void key_down(uint32_t k, uint32_t vel);
static void key_up(uint32_t k);

/* With fm1-dock's LOCAL OFF the FM-1's keys never reach the module as keys: they go out as MIDI and come back as
 * notes (a computer, or an emulator, playing them back). In SEQ, where the keys are the steps, a note F3-G5 is taken
 * as that key, and the first time the screen says why. */
void ui_note(uint32_t key, uint32_t vel)
{
    from_midi = 1u;
    if (sec == S_SEQ && !rec_on && key >= 53u && key <= 79u) {
        if (vel && !midi_said) { midi_said = 1u; toast("MIDI KEYS: IS FM1-DOCK'S LOCAL OFF?"); }
        if (vel) key_down(key - 53u, vel); else key_up(key - 53u);
    } else ui_key(key, vel);
    from_midi = 0;
}

static void pv_off(uint32_t i)                          /* a step heard: let go, the very note, where it sounds */
{
    uint32_t t = pv_trk[i];
    if (pv_note[i] > 127u) return;
    if (t >= NTRACK) play_lane(t - NTRACK, pv_note[i], 0);
    else play_key(t, pv_note[i], 0);
    pv_note[i] = 0xFFu;
}
static void pv_on(uint32_t i, uint32_t note, uint32_t vel)   /* a step's note, heard (stopped): the voice, or the lane */
{
    pv_off(i);
    if (note > 127u || !vel) return;
    pv_trk[i] = (uint8_t)(on_kit() ? NTRACK + lane % NLANE : sel);
    if (on_kit()) play_lane(lane, note, vel);
    else play_key(sel, note, vel);
    pv_note[i] = (uint8_t)note;
    note_ms = H->ms();
}
static void ensure_steps(uint32_t t)                    /* written steps must play: STEPS in its rhythm stack (OR) */
{
    uint32_t k;
    int i;
    for (k = 0; k < NRH; k++) if (slot_of(t, KIND_RH, k)->type == R_STEPS) return;
    if ((i = slot_add(t, KIND_RH)) < 0) { toast(t >= NTRACK ? "THE LANES' MODULES ARE ALL IN USE" : "NO EMPTY RHYTHM SLOT"); return; }
    slot_type(t, KIND_RH, (uint32_t)i, R_STEPS);
    slot_of(t, KIND_RH, (uint32_t)i)->link = L_OR;
}
static void kit_hit_n(uint32_t l, uint32_t note, uint32_t vel)   /* a lane's key (a synth lane: its note), or its MIDI drum note:
                                                         * it plays, it's chosen; REC keeps it */
{
    track_t *tr = TR(NTRACK + l);
    uint32_t s;
    play_lane(l, note, vel);
    if (sec != S_SEQ) choose_lane(l);
    if (!rec_on) return;
#ifdef RECESS
    {                                                   /* playing: the nearest step (ahead of the playhead: not again) */
        uint32_t ahead = 0;
        s = sec == S_SEQ || !running ? cursor % MAXSTEP : seq_rec_step(NTRACK + l, &ahead);
        if (s >= track_len(NTRACK + l)) return;
        if (ahead && sec != S_SEQ && running) rec_skip[NTRACK + l] = (uint8_t)(s + 1u);
    }
#else
    s = sec == S_SEQ || !running ? cursor % MAXSTEP : pos[NTRACK + l] % MAXSTEP;   /* (step record: this step, in its lane) */
    if (s >= track_len(NTRACK + l)) return;
#endif
    if (tr->note[s] > 127u) { tr->note[s] = 48u; tr->gate[s] = 4u; }
#ifndef RECESS
    if (LANE_SYNTH(l)) { tr->note[s] = (uint8_t)note; if (tr->gate[s] < 8u) tr->gate[s] = 8u; }
#endif
    tr->vel[s] = (uint8_t)(vel > 127u ? 127u : vel);
    ensure_steps(NTRACK + l);
    seq_preview();
    dirty = 1u;
}
static void kit_hit(uint32_t l, uint32_t vel) { kit_hit_n(l, 48u, vel); }

void ui_key(uint32_t key, uint32_t vel)                 /* a note, from the keys or MIDI: on the chosen track's voice; with REC, recorded */
{
    static uint8_t on_trk[128];                         /* (the track a note went to, + 1: its note off goes there too, */
    track_t *tr = TR(ed());                             /*  whatever's chosen by then) */
    uint32_t s, t = sel;
    key &= 127u;
    if (vel) on_trk[key] = (uint8_t)(sel + 1u);
    else if (on_trk[key]) { t = on_trk[key] - 1u; on_trk[key] = 0; }
#ifndef RECESS
    if (t == kit_track() && LANE_SYNTH(lane)) {         /* LANES, a synth lane chosen: the keys play it, as notes */
        if (vel) { shadow_add(key); kit_hit_n(lane % NLANE, key, vel); }
        else play_lane(lane % NLANE, key, 0);
        return;
    }
#endif
    if (t == kit_track()) {                             /* the drum machine: a General MIDI drum note, its lane */
        uint32_t l = lane_of_note(key);
        if (vel) shadow_add(key);
        if (l < NLANE && vel) kit_hit(l, vel);
        else if (l < NLANE) play_lane(l, 0, 0);
        return;
    }
    if (t < NTRACK) listen_key(t, key, vel);            /* (a LISTEN on THE KEYS: the chord) */
    if ((!vel || !rec_on) && arp_key(t, key, vel)) {    /* an ARP, playing: its notes, in time */
        if (vel) shadow_add(key);
        return;
    }
    {                                                   /* LIVE KEYS LOCKED: into the track's KEY (its note off: the same) */
        static uint8_t live_map[128], live_set[128];
        uint32_t k = key & 127u;
        if (vel) { live_map[k] = (uint8_t)(t < NTRACK && !trk_live[t] ? lock_note(k, lock_pcs(t), 0) : k); live_set[k] = 1u; }
        key = live_set[k] ? live_map[k] : k;
    }
    play_key(t, key, vel);
    if (vel) shadow_add(key);                           /* (SHADOW hears every key) */
    if (!vel || !rec_on) return;
    if (sec == S_SEQ) {                                 /* step record: the selected step, then on to the next */
        s = cursor % MAXSTEP;
        if (tr->note[s] > 127u) tr->gate[s] = 8u;
        tr->note[s] = (uint8_t)key;
        tr->vel[s] = (uint8_t)(vel > 127u ? 127u : vel);
        last_note[ed()] = (uint8_t)key;
        cursor = (s + 1u) % track_len(ed());
        step_page = cursor / 16u;
        page_ms = H->ms();
        seq_preview();
        dirty = 1u;
        return;
    }
    s = running ? pos[ed()] % MAXSTEP : cursor % MAXSTEP;
    tr->note[s] = (uint8_t)key;
    tr->vel[s] = (uint8_t)(vel > 127u ? 127u : vel);
    last_note[ed()] = (uint8_t)key;
    if (!running) cursor = (cursor + 1u) % track_len(ed());
    seq_preview();
    dirty = 1u;
}

/* each section opens where you left it (ENV: each track's own); a tap there still goes on. EDIT opens on the CHAIN */
static void mem_page(void)                              /* (leaving a section: its page kept) */
{
    if (sec == S_ENV) env_mem[ed() % NSEQ] = (uint8_t)page;
    else if (sec <= S_CHAIN) sec_mem[sec] = (uint8_t)page;
}
static uint32_t mem_recall(uint32_t s)                  /* (just in: its kept page, if it's still there) */
{
    uint32_t p = s == S_ENV ? env_mem[ed() % NSEQ] : s <= S_CHAIN ? sec_mem[s] : 0u;
    return p < npages() ? p : 0u;
}

static void go(uint32_t s)                              /* a section's button: in, or its next page */
{
#ifndef RECESS
    uint32_t lk = sec == S_SEQ && s == S_ENV && held_steps && !on_kit() && !rec_on && ed() < NTRACK;   /* (steps held into ENV:
                                                         * its knobs lock them, till they're let go) */
#endif
    if (picking) { picking = 0; dirty = 1u; if (sec == s) return; }   /* (the slots: away, as they were) */
    if (sec == s && s == S_LFO && where_on) { where_on = 0; page = 0; }   /* (LFO on WHERE: the ROSTER again) */
    else if (sec == s) {
        if (s == S_LFO && page == 0u) {                 /* (the ROSTER: its chosen route's modulator next) */
            uint32_t l[NROUTE];
            ros_list(l);
            mod_sel = ros_r < NROUTE ? routes[ros_r].src - 1u : (ros_src - 1u) % NMOD;
        }
        page = (page + 1u) % npages();                  /* (LFO: the ROSTER, the chosen route's modulator, STEP's values) */
    }
    else {                                              /* (leaving SEQ: step record done) */
        if (sec == S_SEQ && rec_on) rec_on = 0;
        mem_page();
        sec = s; page = 0; where_on = 0;
        page = mem_recall(s);
    }
    glo_pick = 0;
#ifndef RECESS
    if (lk) { held_turned |= held_steps; seq_keep(ed()); toast("TURN A KNOB: LOCKED FOR THE STEP HELD"); }   /* (let go: no tap) */
    else
#endif
    held_steps = 0;
    dirty = 1u;
}

static void edit_button(void)                           /* EDIT: CHAIN; again: the chosen slot's pages, on; past the last: CHAIN */
{
#ifndef RECESS
    if (sec == S_HOME && page == HP_GENERATE) { pk_start(PK_SOUND, 0); return; }   /* GENERATE: the chosen row's sound, from the list */
#endif
    if (sec == S_LFO && page == 0u) {                   /* the ROSTER: WHERE (again: back); SEL + EDIT removes the route */
        if (sel_held) {
            uint32_t list[NROUTE], n = ros_list(list), at = ros_at(list, n);
            if (ros_r < NROUTE && routes[ros_r].src) {
                route_remove(ros_r);
                ros_r = (uint8_t)(at + 1u < n ? list[at + 1u] : at ? list[at - 1u] : NROUTE);   /* (the next one chosen) */
                toast("THE ROUTE REMOVED");
            }
            sel_used = 1u; where_on = 0;
        } else where_on = !where_on;
        dirty = 1u;
        return;
    }
    if (sec == S_EDIT && sel_held) {                    /* SEL + EDIT on BREAKS: written as the steps, then STEPS */
        uint32_t kind, idx;
        chosen(&kind, &idx);
        if (kind == KIND_RH && breaks_write(ed(), slot_of(ed(), kind, idx))) {
            slot_type(ed(), KIND_RH, idx, R_STEPS);
            seq_preview();
            toast("BREAKS WRITTEN AS STEPS: SEL + OCT+ UNDOES IT");
            sel_used = 1u; dirty = 1u;
            return;
        }
        if (kind == KIND_PI && tunes_write(ed(), slot_of(ed(), kind, idx))) {   /* TUNES: its notes and rhythm, then STEPS both */
            uint32_t k;
            slot_type(ed(), KIND_PI, idx, P_STEPS);
            if (slot_of(ed(), KIND_RH, 0)->type != R_STEPS) slot_type(ed(), KIND_RH, 0, R_STEPS);
            for (k = 1; k < NRH; k++) if (slot_of(ed(), KIND_RH, k)->type) slot_type(ed(), KIND_RH, k, 0);
            seq_preview();
            toast("THE TUNE WRITTEN AS STEPS: SEL + OCT+ UNDOES IT");
            sel_used = 1u; dirty = 1u;
            return;
        }
    }
    if (sec == S_CHAIN) {
        uint32_t c = chain_pos % NSLOT;
        if (c >= NRH + NPI) { sec = S_FX; f_slot = c - NRH - NPI; via_chain = 1u; }
        else { sec = S_EDIT; e_slot = c; via_chain = 0; }
        page = 0;
    } else if (sec == S_EDIT || (sec == S_FX && via_chain)) {
        if (page + 1u < npages()) page++;
        else {                                          /* back to CHAIN, on the slot it was on */
            uint32_t kind, idx;
            chosen(&kind, &idx);
            chain_pos = slot_index(kind, idx);
            sec = S_CHAIN; page = 0; via_chain = 0;
        }
    } else {
        if (sec == S_SEQ && rec_on) rec_on = 0;
        mem_page();
        sec = S_CHAIN; page = 0; via_chain = 0;
    }
    glo_pick = 0;
    held_steps = 0;
    dirty = 1u;
}

static int in_sec(uint32_t s) { return s == S_EDIT ? sec == S_EDIT || (sec == S_FX && via_chain) : sec == s; }
static void sec_down(uint32_t id, uint32_t s)           /* HOME, SEQ, EDIT, ENV, GLO pressed: going in, at once; in already, its */
{                                                       /* next page at let go; held, its pages listed (a white key: there) */
    pl_btn = 0; pl_on = 0;
    if (sel_held) sel_used = 1u;                        /* (SEL + a section: no SEL tap after; SEL + HOME held is fm1-dock's) */
    if (picking || sel_held || lfo_held || !in_sec(s)) {
        if (s == S_EDIT) edit_button(); else go(s);
        if (picking || sel_held || lfo_held || !in_sec(s)) return;
        pl_tap = 0;
    } else pl_tap = 1u;
    pl_btn = id; pl_ms = H->ms(); pl_sec = (uint8_t)sec;
}

static void choose_track(uint32_t t)
{
    if (t >= ntr() && !(sel_held && sec == S_SEQ && on_kit())) { char b[40]; num(cat(b, "TRACKS IN USE: "), ntr(), 0); toast(b); return; }
    if (sel_held && sec == S_SEQ && on_kit()) {         /* the drum machine's SEQ: SEL + black key 1-8 mutes a lane */
        char b[40], d[16];
        lanes[t % NLANE].mute = !lanes[t % NLANE].mute; sel_used = 1u;
        cat(cat(cat(num(cat(b, "LANE "), t % NLANE + 1u, 0), " "), drum_of(t % NLANE, d)), lanes[t % NLANE].mute ? ": MUTED" : ": ON");
        toast(b);
        return;
    }
    if (sel_held) { tracks[t].mute = !tracks[t].mute; sel_used = 1u; toast(tracks[t].mute ? "MUTED" : "UNMUTED"); return; }
    if (t != sel) { sel = t; held_steps = 0; step_page = 0; cursor = 0; }
}

static void step_down(uint32_t w)                       /* SEQ: a white key */
{
    track_t *tr = TR(ed());
    uint32_t st = step_page * 16u + w, bit = 1u << w;
    uint32_t was = cursor;
    if (st >= track_len(ed())) { char b[40]; num(cat(b, on_kit() ? "THIS LANE HAS STEPS 1-" : "THIS TRACK HAS STEPS 1-"), track_len(ed()), 0); toast(b); return; }
    cursor = st;
    page_ms = H->ms();
    if (sel_held) {                                     /* SEL + a step: copy, then paste */
        char b[40];
        sel_used = 1u;
        if (!clip_has) { clip_note = tr->note[st]; clip_vel = tr->vel[st]; clip_gate = tr->gate[st]; clip_has = 1u; num(cat(b, "COPIED STEP "), st + 1u, 0); }
        else { seq_keep(ed()); tr->note[st] = clip_note; tr->vel[st] = clip_vel; tr->gate[st] = clip_gate; num(cat(b, "PASTED TO STEP "), st + 1u, 0); seq_preview(); }
        toast(b);
        return;
    }
    held_steps |= bit;
    held_st[w] = (uint8_t)st;
    held_turned &= ~bit;
    if (tr->note[st] <= 127u) { if (was == st) held_on |= bit; else held_on &= ~bit; }   /* (the selected one: off on a tap) */
    else {
        held_on &= ~bit; tr->note[st] = last_note[ed()]; tr->vel[st] = 100u; tr->gate[st] = (uint8_t)(on_kit() ? 4u : 8u);
        if (on_kit()) ensure_steps(ed());
        seq_preview();
    }
    if (sec == S_SEQ && (on_kit() ? page >= KP_LANE : page >= SP_TRACK)) page = SP_STEP;   /* a step chosen: its knobs */
    if (!running) pv_on(w, tr->note[st], tr->vel[st]);   /* stopped: hear it */
}

static void step_up(uint32_t w)
{
    track_t *tr = TR(ed());
    uint32_t bit = 1u << w, st = held_st[w];
    pv_off(w);                                          /* (whatever happened since: what it sounds, let go) */
    if (!(held_steps & bit)) return;
    held_steps &= ~bit;
    if ((held_on & bit) && !(held_turned & bit)) { tr->note[st] = REST; seq_preview(); }   /* a tap on the selected note: off */
}

#ifdef RECESS
static uint32_t dice_marks, dice_kept;                 /* (EDIT's slots 0-5, FX's 0-3: marked while SEL is held; the track kept) */
static uint32_t page_slot(uint32_t i, uint32_t *kind, uint32_t *idx);
static void dice_mark(uint32_t i)                      /* SEL + a black key on EDIT or FX: that slot marked for DICE, or not */
{
    uint32_t j, kind, idx;
    char b[64], *q;
    sel_used = 1u;
    dice_marks ^= 1u << i;
    q = cat(b, "DICE ON: ");
    if (!dice_marks) cat(q, "THE CHOSEN ONE");
    for (j = 0; j < 6u; j++) if (dice_marks >> j & 1u && page_slot(j, &kind, &idx)) {
        if (q != b + 9) q = cat(q, ", ");
        q = num(cat(q, kind == KIND_RH ? "RHYTHM " : kind == KIND_PI ? "PITCH " : "FX "), idx + 1u, 0);
    }
    toast(b);
}
#else
static uint32_t dice_kept;                              /* (the track kept before SEL's first roll: SEL + OCT+) */
#endif

static void key_down(uint32_t k, uint32_t vel)
{
    int b = BLACK_OF[k], w = WHITE_OF[k];
    uint32_t role = KR_PLAY, i;
#ifdef RECESS
    if (rcs_key_down(k, vel)) return;
#endif
    if (sec == S_GLO && page == GP_MIXER && w >= 0) {   /* GLO > MIXER: a white key mutes its strip (held: SOLO) */
        mx_key(k, (uint32_t)w);
        key_role[k] = KR_PICK; dirty = 1u;
        return;
    }
#ifdef RECESS
    if (0) {                                            /* (RECESS: the white keys hit lanes with PADS only) */
#else
    if (on_kit() && w >= 0 && w < (int)NLANE && (rec_on || sec != S_SEQ) && !(sec == S_HOME && (page == HP_PERFORM || page == HP_ORACLE))
        && !LANE_SYNTH(lane)) {                         /* (a synth lane chosen: the keys play it, as notes) */
#endif
        kit_hit((uint32_t)w, vel ? vel : 100u);         /* the drum machine: white keys 1-8 hit its lanes (and choose them) */
        key_role[k] = KR_DRUM;
        dirty = 1u;
        return;
    }
    if (!rec_on) switch (sec) {
    case S_HOME: case S_SEQ:
        if (sec == S_HOME && (page == HP_PERFORM || page == HP_ORACLE)) {   /* white keys: actions; black keys: mutes */
            if (w >= 0 && w < PF_N) {
                if (w == PF_JUMP) perf_jump = perf_jump + 1u;
                else if (w == PF_REROLL) { seq_keep(ed()); seq_reroll(ed()); toast("RE-ROLLED: THE TRACK'S DICE"); }
                else if (w == PF_FILL) fill_on = 1u;
                else perf |= 1u << w;
            }
            if (b >= 0 && b < 8) {
                if ((uint32_t)b < ntr()) { solo_arm(k, (uint32_t)b, tracks[b].mute); tracks[b].mute = !tracks[b].mute; toast(tracks[b].mute ? "MUTED" : "UNMUTED"); }
            }
            role = KR_PERF;
            break;
        }
#ifndef RECESS
        if (sec == S_HOME && page == HP_LANES && b >= 0) {   /* black keys 1-8: that lane muted (or not) at the next bar */
            if (b < (int)NLANE && kit_track() < NTRACK) lane_mute_at_bar((uint32_t)b);
            role = KR_PICK;
            break;
        }
        if (sec == S_HOME && page == HP_DICE && b >= 0 && !sel_held) {   /* black keys 1-8: that track rolled (SEL: its mute) */
            if (b < 8 && (uint32_t)b < ntr()) dice_track((uint32_t)b);
            role = KR_PICK;
            break;
        }
#endif
#ifndef RECESS
        if (sec == S_HOME && page == HP_SECTIONS && (b >= 0 || w >= 0)) {   /* SECTIONS: a black key: hear that scene; a white
                                                         * key: that track in or out of the one you hear */
            role = KR_PICK;
            if (b >= 0 && b < (int)NSCENE) {            /* (SEL: the set as it is, kept there) */
                char t[40], *q = cat(t, SECTION_NAME[b]);
                sec_cur = (uint32_t)b;
                if (sel_held) { sel_used = 1u; if (scene_store(sec_cur)) { no_room(); break; } cat(q, ": THE SET AS IT IS NOW"); }
                else if (scenes[b].used) scene_recall(sec_cur);
                else cat(q, " IS EMPTY");
                toast(t);
            } else if (w >= 0 && w < (int)ntr()) { sel = (uint32_t)w; sections_put(sec_cur, sel, !scene_plays(sec_cur, sel)); }
            break;
        }
        if (sec == S_HOME && page == HP_FREE && w >= 0) {   /* MOVING: white keys 1-10 hold a row still (again: moving) */
            if ((uint32_t)w < MV_N) mv_toggle((uint32_t)w);
            role = KR_PICK;
            break;
        }
#endif
        if (sec == S_HOME && page == HP_GENERATE) {     /* black keys: keep a track as it is */
            if (b >= 0 && b < 8) {
                if ((uint32_t)b < ntr()) { gen.lock = (uint8_t)(gen.lock ^ 1u << b); toast(gen.lock >> b & 1u ? "KEPT AS IT IS" : "BUILT WITH THE REST"); }
                role = KR_PICK;
            }
            break;
        }
        if (sec == S_HOME && page == HP_SCENES) {       /* black keys 1-4: the scenes */
            if (b >= 0 && b < (int)NSCENE) {
                char t[40], *q;
#ifdef RECESS
                q = num(cat(t, "SCENE "), (uint32_t)b + 1u, 0);
#else
                q = cat(t, SECTION_NAME[b]);
                sec_cur = (uint32_t)b;
#endif
                if (sel_held) cat(q, scene_store((uint32_t)b) ? ": NO ROOM, THEY DIFFER TOO MUCH" : " KEPT"), sel_used = 1u;
                else if (scenes[b].used) { scene_recall((uint32_t)b); cat(q, " BACK"); }
                else cat(q, " IS EMPTY");
                toast(t);
            }
            if (b >= 0) role = KR_PICK;
            break;
        }
        if (b >= 0 && b < 8) {
            uint32_t was = (uint32_t)b < NTRACK ? tracks[b].mute : 0u;
            if (sel_held && (uint32_t)b < ntr() && !(sec == S_SEQ && on_kit())) solo_arm(k, (uint32_t)b, was);   /* (held on: SOLO) */
            choose_track((uint32_t)b); role = KR_PICK;
        }
        else if (sec == S_SEQ && w >= 0) { step_down((uint32_t)w); role = KR_STEP; }
        break;
    case S_GLO:
        if (page == 0u && w >= 0 && !set.keys_mode) { tap_tempo(); role = KR_PICK; }   /* SETTINGS: the white keys tap the tempo (KEYS TRANSPOSE: theirs) */
        break;
    case S_EDIT:
        for (i = 0; i < 6u; i++) if (b >= 0 && EDIT_BLACK[i] == (uint8_t)b) {
#ifdef RECESS
            if (sel_held) { dice_mark(i); role = KR_PICK; break; }   /* (SEL: marked for DICE) */
#endif
            if (e_slot != i) { e_slot = i; page = 0; } role = KR_PICK;
        }
        break;
    case S_FX:
#ifdef RECESS
        if (b >= 0 && sel_held && b < (int)NFX) { dice_mark((uint32_t)b); role = KR_PICK; break; }
#endif
        if (b >= 0 && (b < (int)NFX || (b == (int)NFX && key_here()))) { if (f_slot != (uint32_t)b) { f_slot = (uint32_t)b; page = 0; } role = KR_PICK; }
        break;
    case S_CHAIN:
        for (i = 0; i < NSLOT; i++) if (b >= 0 && CHAIN_BLACK[i] == (uint8_t)b) { chain_pos = i; role = KR_PICK; }
        break;
    case S_LFO:
        if (b >= 0 && b < (int)NMOD) {
            if (sel_held && page == 0u && !where_on) {  /* SEL + a black key on the ROSTER: only that track's; again: all */
#ifdef RECESS
                ros_filter = ros_filter == (uint8_t)(b + 1) ? (uint8_t)(b + 9) : ros_filter == (uint8_t)(b + 9) ? 0u : (uint8_t)(b + 1);   /* (lane n;
                                                         * again: n + 8; again: all) */
#else
                ros_filter = ros_filter == (uint8_t)(b + 1) ? 0u : (uint8_t)(b + 1);
#endif
                sel_used = 1u;
            } else {                                    /* a modulator: its own page */
                mod_sel = (uint32_t)b;
                if (page == 0u) page = 1u;
                if (page >= npages()) page = 1u;
                where_on = 0;
            }
            role = KR_PICK;
        }
        break;
    default: break;
    }
    if (role == KR_PLAY && set.keys_mode && !rec_on && sec != S_SEQ) {   /* KEYS TRANSPOSE: a key sets it, from C4 */
        char b[24], *p;
        int32_t tp = clampi(53 + (int32_t)k + 12 * octave - 60, -24, 24);
        set.transpose = (uint8_t)(64 + tp);
        p = cat(b, "TRANSPOSE ");
        if (tp > 0) p = cat(p, "+"); else if (tp < 0) p = cat(p, "-");
        num(p, (uint32_t)(tp < 0 ? -tp : tp), 0);
        toast(b);
        seq_preview();
        role = KR_PICK;
    }
    key_role[k] = (uint8_t)role;
    if (role == KR_PLAY) {
        key_note[k] = (uint8_t)clampi(53 + (int32_t)k + 12 * octave, 0, 127);   /* key 0 = F3 */
        ui_key(key_note[k], vel ? vel : 100u);
    }
    dirty = 1u;
}

static void key_up(uint32_t k)
{
    if (k == solo_k) solo_k = 0xFFu;
    if (k == mx_k) mx_k = 0xFFu;
#ifdef RECESS
    if (rcs_key_up(k)) return;
#endif
    if (key_role[k] == KR_PLAY) ui_key(key_note[k], 0);
    else if (key_role[k] == KR_DRUM && WHITE_OF[k] >= 0) play_lane((uint32_t)WHITE_OF[k], 0, 0);
    else if (key_role[k] == KR_PERF && WHITE_OF[k] >= 0 && WHITE_OF[k] < PF_N) {
        if (WHITE_OF[k] == PF_FILL) fill_on = arp_fill;
        else perf &= ~(1u << WHITE_OF[k]);
    }
    else if (key_role[k] == KR_STEP && WHITE_OF[k] >= 0) step_up((uint32_t)WHITE_OF[k]);
    key_role[k] = KR_NONE;
    dirty = 1u;
}

static void route_knob(uint32_t k, int32_t arg)         /* LFO held + a knob: the modulator shown goes there */
{
    uint16_t d = knob_dest(k);
    char b[48], nm[16], *p;
    int r;
    lfo_used = 1u;
    if (!d) { toast("THIS KNOB CAN'T BE MODULATED"); return; }
    if (!mods[mod_sel].type) { toast("THIS MODULATOR IS OFF: PRESETS ON LFO"); return; }
    r = route_turn(mod_sel + 1u, d, arg);
    if (r < 0) { toast(route_count() >= NROUTE ? "ALL 64 ROUTES ARE IN USE" : "THIS KNOB CAN'T BE MODULATED"); return; }
    p = cat(b, mod_name(mod_sel, nm));
    p = cat(p, " > ");
    p = cat(p, knob_name(d, nm));
    p = cat(p, " ");
    if (!routes[r].src) cat(p, "GONE");
    else amount_str(p, routes[r].amount);
    toast(b);
}

static void lfo_knob(uint32_t k, int32_t arg)
{
    if (page == 0u) {                                   /* the ROSTER (WHERE over it) */
        uint32_t list[NROUTE], n = ros_list(list);
        route_t *rt = ros_r < NROUTE ? &routes[ros_r] : 0;
        if (where_on) {
            uint32_t part, mo, ki, nn;
            uint16_t d = rt ? rt->dest : where_default(), opts[16];
            where_of(d, &part, &mo, &ki);
            if (k == 3u) {                              /* AMOUNT: 0 keeps it (SEL + EDIT removes); a new one: made */
                if (rt) rt->amount = (int8_t)clampi(rt->amount + arg, -100, 100);
                else if (arg) { int r = route_turn(ros_src, d, arg); if (r >= 0) ros_r = (uint8_t)r; }
                return;
            }
            if (k == 0u) {                              /* the next part with somewhere to go */
                int32_t pp = (int32_t)part;
                do { pp += arg > 0 ? 1 : -1; } while (pp >= 0 && pp < (int32_t)NPART && (!part_ok((uint32_t)pp) || !module_knobs((uint32_t)pp, (uint32_t)pp < NSEQ && part_modules((uint32_t)pp) > 1u ? 1u : 0u, opts)));
                if (pp < 0 || pp >= (int32_t)NPART) return;
                part = (uint32_t)pp; mo = part < NSEQ && part_modules(part) > 1u ? 1u : 0u; ki = 0;
            } else if (k == 1u) { mo = (uint32_t)clampi((int32_t)mo + arg, 0, (int32_t)part_modules(part) - 1); ki = 0; }
            else ki = (uint32_t)((int32_t)ki + arg);
            nn = module_knobs(part, mo, opts);
            if (!nn) return;
            ki = (uint32_t)clampi((int32_t)ki, 0, (int32_t)nn - 1);
            if (rt) rt->dest = opts[ki]; else where_new = opts[ki];
            return;
        }
        if (k == 3u) { ros_pick(arg); return; }         /* ROUTE: up and down the list */
        if (k == 0u) {                                  /* SOURCE: another modulator (the row moves; the cursor with it) */
            if (rt) { rt->src = (uint8_t)(1u + (uint32_t)wrap((int32_t)rt->src - 1 + arg, NMOD)); mod_sel = rt->src - 1u; }
            else { ros_src = (uint8_t)(1u + (uint32_t)wrap((int32_t)ros_src - 1 + arg, NMOD)); mod_sel = ros_src - 1u; }
        } else if (k == 1u) {                           /* AMOUNT: 0 keeps it; the NEW row: made, where WHERE says */
            if (rt) rt->amount = (int8_t)clampi(rt->amount + arg, -100, 100);
            else if (arg) { int r = route_turn(ros_src, where_default(), arg); if (r >= 0) ros_r = (uint8_t)r; }
        } else if (k == 2u && rt) rt->via = (uint8_t)wrap((int32_t)rt->via + arg, NMOD + 1u);
        (void)n;
        return;
    }
    if (!mods[mod_sel].type) return;
    if (page == 1u) {
        if (mods[mod_sel].type == M_LFO && k == 1u && mod_get(mod_sel, 3)) arg *= 8;   /* in time: a step is a length */
        mod_set(mod_sel, k, mod_get(mod_sel, k) + arg);
    } else {
        int8_t *v = &mods[mod_sel].val[((page - 2u) * 4u + k) % 16u];
        *v = (int8_t)clampi(*v + arg, -100, 100);
    }
}

static void kit_knob(uint32_t k, int32_t arg)          /* SEQ on the drum machine: the chosen lane's steps, the lane */
{
    track_t *tr = TR(ed());
    uint32_t t = ed();
    if (page >= KP_N) page = KP_STEP;
    if (page == KP_LANE) {
        if (k == 0u) { tr->len = (uint8_t)clampi((int32_t)track_len(t) + arg, 1, MAXSTEP); if (step_page * 16u >= track_len(t)) step_page = (track_len(t) - 1u) / 16u; }
        else if (k == 1u) tr->div = (uint8_t)div_code((uint32_t)clampi((int32_t)div_pos(tr->div) + arg, 0, DIV_N - 1u));
#ifdef RECESS
        else if (k == 2u) tr->dest = (uint8_t)clampi((int32_t)tr->dest + arg, 0, DEST_N - 1);
        else tr->mute = arg > 0;
#else
        else if (k == 2u) tr->dest = (uint8_t)((tr->dest & LANE_HOLD) | (uint32_t)clampi((int32_t)(tr->dest & 3u) + arg, 0, DEST_N - 1));
        else if (LANE_SYNTH(lane)) {                    /* HOLD: one voice, held, each step gliding it on (a drone) */
            tr->dest = (uint8_t)(arg > 0 ? tr->dest | LANE_HOLD : tr->dest & ~LANE_HOLD);
            if (!(tr->dest & LANE_HOLD)) voice_lane_off(lane % NLANE);
        } else toast("HOLD: A SYNTH LANE'S (ENV: ITS ENGINE)");
#endif
    } else {
        uint32_t w, many = held_steps ? held_steps : 1u;
        for (w = 0; w < 16u; w++) {
            uint32_t q = held_steps ? held_st[w] : cursor % MAXSTEP;
            if (!(many & (1u << w))) continue;
            if (page == KP_STEP) {
#ifndef RECESS
                if (k == 0u && LANE_SYNTH(lane)) { tr->note[q] = (uint8_t)clampi(tr->note[q] > 127u ? (int32_t)last_note[t] : (int32_t)tr->note[q] + arg, 0, 127); last_note[t] = tr->note[q]; }
                else
#endif
                if (k == 0u) { tr->note[q] = (uint8_t)clampi(tr->note[q] > 127u ? (int32_t)last_note[t] : (int32_t)tr->note[q] + arg, 24, 72); last_note[t] = tr->note[q]; }
                else if (k == 1u) tr->vel[q] = (uint8_t)clampi((int32_t)tr->vel[q] + arg, 1, 127);
                else if (k == 2u) tr->flags[q] = (uint8_t)(arg > 0 ? tr->flags[q] | ST_ACCENT : tr->flags[q] & ~ST_ACCENT);
                else tr->miss[q] = (uint8_t)(100 - clampi(100 - (int32_t)tr->miss[q] + arg, 0, 100));
#ifdef RECESS
            } else if (page == KP_TRIG) {
                if (k == 0u) tr->cond[q] = (uint8_t)clampi((int32_t)tr->cond[q] + arg, 0, CD_N - 1);
                else if (k == 1u) {                     /* (the first retrig: at 1/32) */
                    if (!tr->rtrig[q] && arg > 0) tr->rtrig[q] = 4u << 3;
                    tr->rtrig[q] = (uint8_t)((tr->rtrig[q] & 0x38u) | (uint32_t)clampi((int32_t)(tr->rtrig[q] & 7u) + arg, 0, 7));
                }
                else if (k == 2u) tr->rtrig[q] = (uint8_t)((tr->rtrig[q] & 7u) | (uint32_t)clampi((int32_t)((tr->rtrig[q] >> 3) & 7u) + arg, 0, 7) << 3);
                else tr->rfade[q] = (uint8_t)(int8_t)clampi((int32_t)(int8_t)tr->rfade[q] + arg, -100, 100);
#endif
            } else {
                if (k == 0u) tr->late[q] = (uint8_t)clampi((int32_t)tr->late[q] + arg, 0, 24);
                else if (k == 1u) tr->lockc[q] = (uint8_t)clampi((int32_t)tr->lockc[q] + arg, 0, 128);   /* 0: as set */
                else if (k == 2u) tr->lockd[q] = (uint8_t)clampi((int32_t)tr->lockd[q] + arg, 0, 128);
#ifndef RECESS
                else if (LANE_SYNTH(lane)) tr->gate[q] = (uint8_t)clampi((int32_t)tr->gate[q] + arg, 1, 80);   /* LENGTH: 16ths of a step */
#endif
            }
        }
        held_turned |= held_steps;
        if (page == KP_STEP && k == 0u && !held_steps && !running && tr->note[cursor % MAXSTEP] <= 127u)   /* stopped: hear it */
            if (out_of(ed()) & DEST_VOICE || !out_of(ed())) voice_lane_hit(lane, tr->note[cursor % MAXSTEP], tr->vel[cursor % MAXSTEP]);
    }
    seq_preview();
}

static void steps_twice(int32_t arg)                    /* SEL + STEPS: twice as long, the steps copied after; left: half */
{
    static uint32_t last_ms;
    uint32_t now = H->ms(), t = ed(), n = track_len(t), m;
    char b[48];
    sel_used = 1u;
    if (now - last_ms < 300u) return;                   /* (a turn's clicks: once) */
    last_ms = now;
    seq_keep(t);
    if (arg > 0) {
        if (n * 2u > MAXSTEP) { num(cat(b, "AT MOST "), MAXSTEP, 0); cat(b, " STEPS"); toast(b); return; }
        seq_twice(t);
        cat(num(cat(num(b, n * 2u, 0), " STEPS: THE "), n, 0), " COPIED AFTER");
    } else {
        m = n / 2u ? n / 2u : 1u;
        TR(t)->len = (uint8_t)m;
        cat(num(b, m, 0), " STEPS (THE REST KEPT, UNHEARD)");
    }
    if (step_page * 16u >= track_len(t)) step_page = (track_len(t) - 1u) / 16u;
    seq_preview();
    toast(b);
    dirty = 1u;
}

#ifndef RECESS
static void locks_clear(uint32_t st)                    /* SEQ > LOCKS' CLEAR: the step's every lock (one turn: once) */
{
    static uint32_t last_ms;
    track_t *tr = TR(ed());
    uint8_t lp[VLK], lv[VLK];
    uint32_t i, n, now = H->ms();
    char b[40];
    if (now - last_ms < 300u && !held_steps) return;
    last_ms = now;
    n = lock_take(ed(), st, lp, lv, VLK);
    if (!n && !tr->lockc[st] && !tr->lockd[st]) return;
    seq_keep(ed());
    for (i = 0; i < n; i++) lock_set(ed(), st, lp[i], -1);
    tr->lockc[st] = 0; tr->lockd[st] = 0;
    cat(num(cat(b, "STEP "), st + 1u, 0), ": NO LOCKS (SEL + OCT+: BACK)");
    toast(b);
}
static void lock_knob(uint32_t k, int32_t arg)          /* ENV, a step held from SEQ: that knob locked for it (and every step held);
                                                         * from the track's own value; turned back to it, unlocked */
{
    uint32_t n, p = env_page(&n)->p[k & 3u], w, t = ed(), e = env_engine(), done = 0, last = 0, st0 = 0;
    const uint8_t *own = TR(t)->snd;
    char b[48], v[16], *q;
    if (p >= NS) return;
    if (p == S_ENGINE || p == S_PRESET || p == S_MORPH) { toast("ENGINE, PRESET AND MORPH CAN'T BE LOCKED"); return; }
    for (w = 0; w < 16u; w++) {
        uint32_t st = held_st[w];
        int32_t old, nv;
        int r;
        if (!(held_steps >> w & 1u)) continue;
        old = lock_val(t, st, p);
        nv = clampi((old >= 0 ? old : (int32_t)own[p]) + arg, 0, sound_param(e, p)->hi);
        r = lock_set(t, st, p, nv == (int32_t)own[p] ? -1 : nv);
        if (r == -2) { toast("A STEP TAKES 8 LOCKS AT MOST"); return; }
        if (r < 0) { toast("THIS TRACK'S LOCKS ARE ALL IN USE"); return; }
        if (!done) st0 = st;
        done++; last = (uint32_t)nv;
    }
    held_turned |= held_steps;
    q = cat(cat(b, sound_param(e, p)->name), " ");
    q = cat(q, sound_value(e, p, (uint8_t)last, v));
    if (last == own[p]) cat(q, ": AS THE TRACK");
    else if (done > 1u) cat(q, ": THOSE STEPS");
    else num(cat(q, ": STEP "), st0 + 1u, 0);
    toast(b);
}
#endif
static void knob(uint32_t k, int32_t arg)
{
    track_t *tr = TR(ed());
    if (lfo_held) { route_knob(k, arg); dirty = 1u; return; }
#ifndef RECESS
    if (sec == S_ENV && held_steps && !on_kit() && ed() < NTRACK && !sel_held) { lock_knob(k, arg); dirty = 1u; return; }   /* (a step's lock) */
#endif
    if (pick_knob(k)) return;                           /* (a long list: its first turn opens PICK on it) */
    if (sel_held && k == 0u && sec == S_SEQ && page == (on_kit() ? (uint32_t)KP_LANE : (uint32_t)SP_TRACK)) { steps_twice(arg); return; }
#ifdef RECESS
    if (sel_held && k == 0u && sec == S_HOME && page == HP_TRACKS) { steps_twice(arg); return; }   /* (the grid's STEPS too) */
#else
    if (sel_held && k == 0u && sec == S_HOME && page == HP_LANES && on_kit()) { steps_twice(arg); return; }   /* (the lanes' STEPS too) */
    if (sec == S_HOME && page == HP_LANES && !lfo_held) { if (sel_held) { arg *= 10; sel_used = 1u; } if (on_kit()) lanes_knob(k, arg); dirty = 1u; return; }
    if (sec == S_HOME && page == HP_DICE && !lfo_held) { dice_knob(k, arg); dirty = 1u; return; }
#endif
    if (sel_held) { arg *= 10; sel_used = 1u; }        /* SEL: ten at a time */
    switch (sec) {
    case S_HOME: {
        slot_t *sl[4];
        uint32_t kinds[4], n;
        if (page == HP_PERFORM) {
            if (k == 0u) set.energy = (int8_t)clampi(set.energy + arg, -100, 100);
            else if (k == 1u) set.steer = (int8_t)clampi(set.steer + arg, -100, 100);
            else if (k == 2u) set.weather = (uint8_t)clampi((int32_t)set.weather + arg, 0, 100);
            else if (link_following()) toast("LINKED: THE LEADER SETS HEARTBEAT");
            else set.heartbeat = (uint8_t)clampi((int32_t)set.heartbeat + arg, 0, 100);
            break;
        }
        if (page == HP_ORACLE) {
            if (k == 0u) set.oracle_every = (uint8_t)clampi((int32_t)set.oracle_every + arg, 0, 4);
            else if (k == 1u) set.oracle_deck = (uint8_t)clampi((int32_t)set.oracle_deck + arg, 0, 2);
            else if (k == 2u) { set.transpose = (uint8_t)clampi((int32_t)set.transpose + arg, 64 - 24, 64 + 24); seq_preview(); }
            else set.keys_mode = arg > 0;
            break;
        }
        if (page == HP_SCENES) {
            if (k == 0u) set.scene_a = (uint8_t)clampi((int32_t)set.scene_a + arg, 0, NSCENE - 1);
            else if (k == 1u) set.scene_b = (uint8_t)clampi((int32_t)set.scene_b + arg, 0, NSCENE - 1);
            else if (k == 2u) {
                set.fade = (uint8_t)clampi((int32_t)set.fade + arg, 0, 100);
                if (!scenes[set.scene_a].used || !scenes[set.scene_b].used) 
#ifdef RECESS
                    toast("KEEP SCENES A AND B FIRST: SEL + A BLACK KEY");
#else
                    toast("KEEP BOTH FIRST: SEL + THEIR BLACK KEYS");
#endif
                scene_fade();
            }
            break;
        }
        if (page == HP_GENERATE) {
            if (k == 0u) gen.style = (uint8_t)clampi((int32_t)gen.style + arg, 0, GS_N - 1);
#ifdef RECESS
            else if (k == 1u) gen.complexity = (uint8_t)clampi((int32_t)gen.complexity + arg, 0, 100);
#else
            else if (k == 1u) gen.complexity = (uint8_t)clampi((int32_t)gen.complexity + arg, 0, 101);   /* (past 100: ALL, any module) */
#endif
            else if (k == 2u) gen.density = (uint8_t)clampi((int32_t)gen.density + arg, 0, 100);
#ifdef RECESS
            else gen.endless = (uint8_t)clampi((int32_t)gen.endless + arg, 0, ENDLESS_N - 1);
#else
            else if (gen.style % GS_N == GS_AMBIENT) {  /* AMBIENT's CHANGE: a lane's notes new so often (as it plays too) */
                gen_change = (uint8_t)clampi((int32_t)(gen_change % AUTO_N) + arg, 0, AUTO_N - 1u);
                AUTO_DICE = gen_change;
            }
            else gen_tracks = (uint8_t)clampi((int32_t)gen_tracks + arg, 1, NTRACK);   /* TRACKS: the next build fills them */
#endif
            break;
        }
#ifndef RECESS
        if (page == HP_SECTIONS) {
            if (sec_view) { lines_knob(k, arg); break; }
            if (k == 0u) sec_cur = (uint32_t)clampi((int32_t)sec_cur + arg, 0, NSCENE - 1);
            else if (k == 1u) choose_track((uint32_t)clampi((int32_t)sel + arg, 0, (int32_t)ntr() - 1));
            else if (k == 2u) { if (!scenes[sec_cur].used || scene_plays(sec_cur, sel) != (arg > 0)) sections_put(sec_cur, sel, arg > 0); }
            else sections_vary(arg);
            break;
        }
#endif
        if (page == HP_FREE) {
            if (k == 0u) { int32_t m = clampi((int32_t)gen.free[sel] + arg, 0, FREE_N - 1); if ((uint32_t)m != gen.free[sel]) gen_free(sel, (uint32_t)m); }
            else if (k == 1u) gen.every[sel] = (uint8_t)clampi((int32_t)gen.every[sel] + arg, 0, EVERY_N - 1);
#ifndef RECESS
            else if (k == 2u) gen.endless = (uint8_t)clampi((int32_t)gen.endless + arg, 0, ENDLESS_N - 1);
#endif
            break;
        }
        if (page == HP_SONG) {
            song_t *e = &song[song_cur];
            if (k == 0u) e->scene = (uint8_t)clampi((int32_t)e->scene + arg, 0, SONG_END);
            else if (k == 1u) e->bars = (uint8_t)clampi((int32_t)e->bars + arg, 1, 64);
            else if (k == 2u) song_end[song_cur] = (uint8_t)clampi((int32_t)(song_end[song_cur] % SE_N) + arg, 0, SE_N - 1);
            else set.song_on = arg > 0;
            break;
        }
        main_knobs(ed(), sl, kinds, &n);
        if (k < n) { uint32_t i = main_p(kinds[k], sl[k]); slot_set(sl[k], kinds[k], i, slot_get(sl[k], kinds[k], i) + arg); seq_preview(); }
        break;
    }
    case S_SEQ:
        if (on_kit()) { kit_knob(k, arg); break; }
        if (page <= SP_LOCKS) {                         /* the steps held, else the selected one */
            uint32_t w, many = held_steps ? held_steps : 1u;
            for (w = 0; w < 16u; w++) {
                uint32_t s = held_steps ? held_st[w] : cursor % MAXSTEP;
                if (!(many & (1u << w))) continue;
                if (page == SP_STEP) {
                    if (k == 0u) { tr->note[s] = (uint8_t)clampi(tr->note[s] > 127u ? (int32_t)last_note[ed()] : (int32_t)tr->note[s] + arg, 0, 127); last_note[ed()] = tr->note[s]; }
                    else if (k == 1u) tr->vel[s] = (uint8_t)clampi((int32_t)tr->vel[s] + arg, 1, 127);
                    else if (k == 2u) tr->gate[s] = (uint8_t)clampi((int32_t)tr->gate[s] + arg, 1, 16);
                    else tr->flags[s] = (uint8_t)(arg > 0 ? tr->flags[s] | ST_ACCENT : tr->flags[s] & ~ST_ACCENT);
                } else if (page == SP_MORE) {
                    if (k == 0u) tr->flags[s] = (uint8_t)(arg > 0 ? tr->flags[s] | ST_SLIDE : tr->flags[s] & ~ST_SLIDE);
                    else if (k == 1u) tr->miss[s] = (uint8_t)(100 - clampi(100 - (int32_t)tr->miss[s] + arg, 0, 100));
                    else if (k == 2u) tr->late[s] = (uint8_t)clampi((int32_t)tr->late[s] + arg, 0, 24);
                }
#ifndef RECESS
                else if (page == SP_TRIG) {             /* CONDITION, COUNT, RATE, FADE (a new one: if the bank has room) */
                    stepx_t *x = &stx[ed() % NTRACK];
                    uint8_t *f = k == 0u ? &x->cond[s] : k == 3u ? &x->rfade[s] : &x->rtrig[s];
                    uint32_t was = *f, nv;
                    if (k == 0u) nv = (uint32_t)clampi((int32_t)was + arg, 0, CD_N - 1);
                    else if (k == 1u) {                 /* (the first retrig: at 1/32) */
                        uint32_t r = was ? was : arg > 0 ? 4u << 3 : 0u;
                        nv = (r & 0x38u) | (uint32_t)clampi((int32_t)(r & 7u) + arg, 0, 7);
                    } else if (k == 2u) nv = (was & 7u) | (uint32_t)clampi((int32_t)((was >> 3) & 7u) + arg, 0, 7) << 3;
                    else nv = (uint8_t)(int8_t)clampi((int32_t)(int8_t)was + arg, -100, 100);
                    if (!was && nv && !sx_room(ed())) { toast("THIS TRACK'S STEPS KEEP NO MORE: CLEAR SOME"); break; }
                    *f = (uint8_t)nv;
                }
#endif
                else {
                    if (k == 0u) tr->lockc[s] = (uint8_t)clampi((int32_t)tr->lockc[s] + arg, 0, 128);   /* 0: as set */
                    else if (k == 1u) tr->lockd[s] = (uint8_t)clampi((int32_t)tr->lockd[s] + arg, 0, 128);
#ifndef RECESS
                    else if (k == 3u) locks_clear(s);   /* CLEAR */
#endif
                }
            }
            held_turned |= held_steps;
        } else if (page == SP_TRACK) {
            if (k == 0u) { tr->len = (uint8_t)clampi((int32_t)track_len(ed()) + arg, 1, MAXSTEP); if (step_page * 16u >= track_len(ed())) step_page = (track_len(ed()) - 1u) / 16u; }
            else if (k == 1u) tr->div = (uint8_t)div_code((uint32_t)clampi((int32_t)div_pos(tr->div) + arg, 0, DIV_N - 1u));
            else if (k == 2u) tr->dest = (uint8_t)clampi((int32_t)tr->dest + arg, 0, DEST_N - 1);
            else tr->mute = arg > 0;
        } else if (page == SP_VIEW) {
            if (k == 0u) set.view = (uint8_t)wrap((int32_t)set.view + arg, VIEW_N);
            else if (k == 1u) zoom = (uint32_t)clampi((int32_t)zoom + arg, 0, 3);
        }
#ifndef RECESS
        else {                                          /* WRITE's: what was written follows (unless changed since) */
            uint32_t i = WR_KNOB[(page - SP_WRITE) % 3u][k];
            int live = wr_live();
            if (i < WR_N) wr_set(ed(), i, (int32_t)wr_get(ed(), i) + arg);
            else { tr->len = (uint8_t)clampi((int32_t)track_len(ed()) + arg, 1, MAXSTEP); if (step_page * 16u >= track_len(ed())) step_page = (track_len(ed()) - 1u) / 16u; }
            if (live) wr_again();
        }
#endif
        if (page <= SP_LOCKS && !held_steps && !running) {   /* stopped: hear the selected step */
            uint32_t q = tr->note[cursor % MAXSTEP];
            if (q <= 127u && k == 0u) pv_on(16, q, tr->vel[cursor % MAXSTEP]);   /* (the note before it: let go) */
        }
        seq_preview();
        break;
    case S_EDIT: case S_FX: {
        uint32_t kind, idx, what, kp;
        slot_t *s;
        if (keystage()) {                               /* KEY, SPICE, LIVE KEYS */
            uint32_t t = key_trk();
            if (k == 0u) trk_lock[t] = (uint8_t)clampi((int32_t)(trk_lock[t] % KY_N) + arg, 0, KY_N - 1u);
            else if (k == 1u) trk_spice[t] = (uint8_t)clampi((int32_t)trk_spice[t] + arg, 0, 100);
            else if (k == 2u) trk_live[t] = arg > 0;
            seq_preview();
            break;
        }
        chosen(&kind, &idx);
        s = slot_of(ed(), kind, idx);
        slot_pages(page, &what, &kp);
        if (what == PG_KNOBS) { uint32_t i = kp * 4u + k; if (i < slot_info(kind, s->type)->np) { slot_set(s, kind, i, slot_get(s, kind, i) + arg); hint_set(slot_index(kind, idx), i); } }
        else if (what == PG_FEEL) xtra_turn(kind, tr->xtra[slot_index(kind, idx)], k, arg);
        else if (what == PG_LINK) {
            if (k == 0u) s->link = (uint8_t)wrap((int32_t)s->link + arg, kind == KIND_RH ? L_RN : L_PN);
            else if (k == 1u) s->cross = arg > 0;
            else if (k == 2u) s->amount = (uint8_t)clampi((int32_t)s->amount + arg, 0, 100);
        } else if (what == PG_WHEN) {
            if (k == 0u) s->when = (uint8_t)wrap((int32_t)s->when + arg, W_N);
            else if (k == 1u) s->every = (uint8_t)clampi((int32_t)s->every + arg, 1, 16);
            else if (k == 2u) s->chance = (uint8_t)clampi((int32_t)s->chance + arg, 0, 100);
        }
        seq_preview();
        break;
    }
    case S_CHAIN: {
        uint32_t kind, idx;
        slot_t *s;
        chosen(&kind, &idx);
        s = slot_of(ed(), kind, idx);
        if (k < slot_info(kind, s->type)->np) { slot_set(s, kind, k, slot_get(s, kind, k) + arg); hint_set(slot_index(kind, idx), k); seq_preview(); }
        break;
    }
    case S_LFO: lfo_knob(k, arg); break;
    case S_ENV: {
        uint32_t n, i = env_page(&n)->p[k & 3u], e = env_engine();
        int32_t v;
        if (i >= NS) break;
#ifdef RECESS
        if (i == D_DRUM) {                              /* (the machines; one: its first sound) */
            uint32_t was = tr->snd[D_DRUM], nd = drum_step(was, arg);
            if (nd != was) {
                tr->snd[D_DRUM] = (uint8_t)nd;
                if (IS_MACH(nd)) mach_defaults(tr->snd, nd); else tr->snd[S_PRESET] = 0;
                drum_ctx(nd);
            }
            break;
        }
#endif
        v = clampi((int32_t)tr->snd[i] + arg, 0, sound_param(e, i)->hi);
#ifdef RECESS
        if (on_kit() && i == D_DRUM && v == DR_KIT) v = clampi(v + (arg > 0 ? 1 : -1), 0, DR_N - 1);   /* (a lane: one drum, never KIT) */
        if (on_kit() && i == D_DRUM && v == DR_KIT) v = (int32_t)tr->snd[i];
#else
        if (i == S_ENGINE && v == E_DRUMS) v = clampi(v + (arg > 0 ? 1 : -1), 0, E_N - 1);   /* (no drums: RECESS plays them) */
        if (i == S_ENGINE && v == E_DRUMS) v = (int32_t)tr->snd[i];
#endif
        if (i == S_ENGINE && on_kit()) {
#ifndef RECESS
            if ((uint32_t)v != tr->snd[S_ENGINE]) {     /* LANES: the lane's engine */
                char tt[40], b[16];
                voice_lane_off(lane % NLANE);
                sound_engine(tr->snd, (uint32_t)v);
                tr->snd[S_PRESET] = 0; page = 0;
                cat(cat(num(cat(tt, "LANE "), lane % NLANE + 1u, 0), ": "), sound_value((uint32_t)v, S_ENGINE, (uint8_t)v, b));
                toast(tt);
                seq_preview();
            }
#endif
            break;
        }
        if (i == S_ENGINE) {                            /* another engine: its first sound, the level and sends kept */
            if ((uint32_t)v != tr->snd[S_ENGINE]) {
                char t[24], b[12];
                sound_engine(tr->snd, (uint32_t)v); tr->snd[S_PRESET] = 0; page = 0;
                cat(cat(t, "ENGINE: "), sound_value((uint32_t)v, S_ENGINE, (uint8_t)v, b));
                toast(t);
            }
        } else tr->snd[i] = (uint8_t)v;
        break;
    }
    case S_GLO:
        if (page == GP_MIXER) { mx_knob(k, arg); break; }   /* (four strips, or the returns) */
        if (page == 0u) {
            if ((k == 0u || k == 1u) && link_following()) { toast("LINKED: THE LEADER SETS THE TEMPO"); break; }
            if (k == 0u) set.tempo = (uint8_t)clampi((int32_t)set.tempo + arg, 40, 240);
            else if (k == 1u) set.clock = midi_cfg.link == 2u ? 0 : arg > 0;
            else if (k == 2u) { set.ntracks = (uint8_t)clampi((int32_t)ntr() + arg, 1, NTRACK); if (sel >= ntr()) sel = ntr() - 1u;
#ifndef RECESS
                gen_tracks = (uint8_t)ntr();            /* (GENERATE's too) */
#endif
            }
            else set.swing = (uint8_t)clampi((int32_t)set.swing + arg, 0, 50);
        } else if (page == GP_SKIN) {
            if (k == 0u) ui_skin_set(skin_at((uint32_t)wrap((int32_t)skin_pos(skin) + arg, NSKIN)), pulse);   /* (by kind, as PICK lists them) */
            else if (k == 3u) ui_skin_set(skin, (uint32_t)clampi((int32_t)pulse + arg, 0, PULSE_N - 1));
        } else if (page == GP_LINK) {
            if (k == 0u) {
                uint32_t was = midi_cfg.link;
                midi_cfg.link = (uint8_t)clampi((int32_t)midi_cfg.link + arg, 0, 2);
                if (midi_cfg.link != was) { link_reset(); if (midi_cfg.link == 2u) set.clock = 0; }   /* (a follower: the link's clock) */
            } else if (k == 1u) midi_cfg.nudge = (int8_t)clampi(midi_cfg.nudge + arg, -20, 20);
        } else if (page == GP_MIDI) {
            if (k == 0u) {                              /* (RECESS: the drums' channel) */
#ifdef RECESS
                uint8_t *c = sel == kit_track() ? &midi_cfg.drums : &midi_cfg.ch[sel % NTRACK];
#else
                uint8_t *c = &midi_cfg.ch[sel % NTRACK];
#endif
                *c = (uint8_t)clampi((int32_t)*c + arg, 0, 15);
            } else if (k == 1u) tracks[sel % NTRACK].dest = (uint8_t)clampi((int32_t)(tracks[sel % NTRACK].dest & 3u) + arg, 0, DEST_N - 1);
            else if (k == 2u) midi_cfg.clock_out = arg > 0;
#ifdef RECESS
            else midi_cfg.ch[1] = (uint8_t)clampi((int32_t)(midi_cfg.ch[1] & 15u) + arg, 0, 15);   /* (the BASS lanes') */
#endif
        } else if (page == GP_KEY) {
            if (k == 0u) set.key_root = (uint8_t)((set.key_root + 12u + (uint32_t)(arg % 12 + 12)) % 12u);
            else if (k == 1u) set.mood = (uint8_t)clampi((int32_t)set.mood + arg, 0, NSCALE - 1u);
            else if (k == 2u) set.walk = (uint8_t)clampi((int32_t)set.walk + arg, 0, 4);
            else set.walk_dir = (uint8_t)clampi((int32_t)set.walk_dir + arg, 0, WD_N - 1u);
            seq_preview();
        } else if (page >= GP_EFFECTS && page <= GP_STUTTER && k < fx_page_n(page)) {
            uint32_t i = fx_page_base(page) + (k & 3u);
            fxs[i] = (uint8_t)clampi((int32_t)fxs[i] + arg, 0, (int32_t)fx_hi(i));
        }
        break;
    default: break;
    }
    dirty = 1u;
}

/* ---- DICE and MORPH (ENV) ---- */
static int env_is_morph(void)
{
    uint32_t n;
    const spage_t *pg = env_page(&n);
    return !on_kit() && sel < NTRACK && pg->pic == PIC_MORPH;
}
static void pick_other(int32_t arg)                     /* PRESETS on MORPH: the factory sounds of this engine, then yours */
{
    uint8_t *snd = tracks[sel].snd, *o = other_snd[sel % NTRACK];
    uint32_t e = snd[S_ENGINE], np = sound_npresets(), list[64 + NMINE], nl = 0, k, cur = 0, pv;
    char b[48];
    for (k = 0; k < np && nl < 64u; k++) if (sound_engine_of(sound_order(k)) == e) list[nl++] = preset_code(sound_order(k));
    for (k = 0; k < NMINE; k++) if (mine_used(k) && mine_engine(k) == e) list[nl++] = 64u + k;
    if (!nl) { toast("NO OTHER SOUND OF THIS ENGINE"); return; }
    pv = other_how[sel] == OH_PICKED && o[S_ENGINE] == e ? o[S_PRESET] : 0u;
    for (k = 0; k < nl; k++) if (list[k] == pv) cur = k + 1u;
    cur = cur ? (uint32_t)wrap((int32_t)cur - 1 + arg, (int32_t)nl) : arg > 0 ? 0u : nl - 1u;
    if (list[cur] >= 64u && list[cur] < 64u + NMINE) { if (mine_load(list[cur] - 64u, o) != 0) { toast("COULD NOT READ IT"); return; } }
    else sound_preset(o, preset_idx(list[cur]));
    o[S_ENGINE] = (uint8_t)e;
    other_how[sel] = OH_PICKED;
    b[0] = 0;
    toast(other_label(sel, cat(b, "OTHER: ")));
    dirty = 1u;
}
static void take_other(void)                            /* SEL + ENV on MORPH: the OTHER is this sound, as it is now */
{
    uint32_t i;
    for (i = 0; i < NS; i++) other_snd[sel % NTRACK][i] = tracks[sel].snd[i];
    other_snd[sel % NTRACK][S_MORPH] = 0;
    other_how[sel % NTRACK] = OH_TAKEN;
    toast("OTHER: THIS SOUND, TAKEN");
    dirty = 1u;
}
/* DICE: each roll kept, 8 back (and where it started); SEL + PRESETS right: a new one, left: back. A new place (a
 * track, a page, the OTHER) starts again */
static void copy_u8(uint8_t *d, const uint8_t *s_, uint32_t n) { while (n--) *d++ = *s_++; }
static int memcmp_u8(const uint8_t *a, const uint8_t *b, uint32_t n) { while (n--) if (*a++ != *b++) return 1; return 0; }
static uint8_t dh[9][NS];
static uint32_t dh_n, dh_at, dh_where = 0xFFFFFFFFu;
static uint32_t rnd_ui(void) { return H->rand(); }
static void dice(int32_t arg)
{
    uint32_t n, where, i, kit = on_kit(), other = !kit && env_is_morph();
    const spage_t *pg = env_page(&n);
    uint8_t *tgt = kit ? lanes[lane % NLANE].snd : other ? other_snd[sel % NTRACK] : tracks[sel].snd, knobs[NS];   /* (the drum machine: the lane's) */
    char b[40];
    if (sel >= NTRACK) return;
    if (other && (!other_how[sel] || other_snd[sel][S_ENGINE] != tracks[sel].snd[S_ENGINE])) {   /* (none yet: from this one) */
        for (i = 0; i < NS; i++) other_snd[sel][i] = tracks[sel].snd[i];
        other_snd[sel][S_MORPH] = 0;
        other_how[sel] = OH_ROLLED;
    }
    where = (kit ? 16u + lane % NLANE : sel) << 8 | page | other << 7;
    if (where != dh_where || memcmp_u8(dh[dh_at], tgt, NS)) {   /* a new place, or edited since: here is where it starts */
        if (where != dh_where) dh_n = 0;
        else dh_n = dh_at + 1u;
        if (dh_n == 9u) { for (i = 0; i < 8u; i++) copy_u8(dh[i], dh[i + 1u], NS); dh_n = 8u; }
        copy_u8(dh[dh_n], tgt, NS);
        dh_at = dh_n++;
        dh_where = where;
    }
    if (arg < 0) {                                      /* back */
        if (!dh_at) { toast("DICE: AS IT WAS"); return; }
        dh_at--;
        copy_u8(tgt, dh[dh_at], NS);
        if (kit) voice_lane_off(lane % NLANE);
        toast(dh_at ? "DICE: ONE BACK (LEFT AGAIN: ANOTHER)" : "DICE: AS IT WAS");
        dirty = 1u;
        return;
    }
    if (other) { for (i = 16u; i < NS; i++) knobs[i - 16u] = (uint8_t)i; n = NS - 16u; }   /* the OTHER: a relative, half rolled */
    else if (pg->pic == PIC_SOUND) { for (i = 16u; i < NS; i++) knobs[i - 16u] = (uint8_t)i; n = NS - 16u; }
    else { for (i = n = 0; i < 4u; i++) if (pg->p[i] < NS) knobs[n++] = pg->p[i]; }
    if (!sound_dice(tgt, knobs, n, other ? 50u : 0u, rnd_ui)) { toast("DICE: NOTHING HERE TO ROLL"); return; }
    if (other) other_how[sel] = OH_ROLLED;
    if (!other && pg->pic == PIC_SOUND) tgt[S_PRESET] = 0;   /* (a new sound, from no factory one) */
    if (kit) voice_lane_off(lane % NLANE);
    dh_n = dh_at + 1u;                                  /* (rolled from here: what was ahead goes) */
    if (dh_n == 9u) { for (i = 0; i < 8u; i++) copy_u8(dh[i], dh[i + 1u], NS); dh_n = 8u; }
    copy_u8(dh[dh_n], tgt, NS);
    dh_at = dh_n++;
    b[0] = 0;
    cat(cat(cat(b, "DICE: "), other ? "THE OTHER" : pg->name), ". LEFT: BACK");
    toast(b);
    dirty = 1u;
}

/* DICE on EDIT and FX (SEL + PRESETS): the slots marked with the black keys while SEL is held, or the chosen one; a
 * module's knobs rolled, an empty slot a module of its kind at random, rolled (oss_seq.c slot_dice). Each roll kept,
 * 8 back (and as it was): the page's modules, their knobs, an FX's WHEN, EVERY and CHANCE */
typedef struct { uint8_t type, p[8], when, every, chance; } mdh_t;
static mdh_t mdh[9][6];
static uint32_t mdh_n, mdh_at, mdh_where = 0xFFFFFFFFu;
static uint32_t page_slot(uint32_t i, uint32_t *kind, uint32_t *idx)   /* the page's slot i (EDIT 6, FX 4, the CHAIN its chosen one): 0 none */
{
    if (sec == S_CHAIN) { if (i) return 0; chosen(kind, idx); return 1u; }
    if (sec == S_FX) { if (i >= NFX) return 0; *kind = KIND_FX; *idx = i; return 1u; }
    if (sec != S_EDIT || i >= 6u) return 0;
    *kind = i < NRH ? KIND_RH : KIND_PI; *idx = i < NRH ? i : i - NRH;
    return 1u;
}
static void mdh_take(mdh_t *d)
{
    uint32_t i, k, kind, idx;
    for (i = 0; i < 6u; i++) {
        const slot_t *s;
        if (!page_slot(i, &kind, &idx)) { for (k = 0; k < sizeof d[i]; k++) ((uint8_t *)&d[i])[k] = 0; continue; }   /* (all of it: compared whole) */
        s = slot_of(ed(), kind, idx);
        d[i].type = s->type; d[i].when = s->when; d[i].every = s->every; d[i].chance = s->chance;
        for (k = 0; k < 8u; k++) d[i].p[k] = s->p[k];
    }
}
static int mdh_differs(const mdh_t *d)
{
    mdh_t now[6];
    mdh_take(now);
    return memcmp_u8((const uint8_t *)now, (const uint8_t *)d, sizeof now);
}
static void mdh_put(const mdh_t *d)
{
    uint32_t i, k, kind, idx;
    for (i = 0; i < 6u; i++) {
        slot_t *s;
        if (!page_slot(i, &kind, &idx)) continue;
        s = slot_of(ed(), kind, idx);
        if (s->type != d[i].type && slot_type(ed(), kind, idx, d[i].type) < 0) continue;
        if (!d[i].type) continue;
        s->when = d[i].when; s->every = d[i].every; s->chance = d[i].chance;
        for (k = 0; k < 8u; k++) s->p[k] = d[i].p[k];
    }
    seq_preview();
}
#ifdef RECESS
static void mod_dice(int32_t arg)
{
    uint32_t where = ed() << 8 | sec, i, n = 0, made = 0, full = 0, kind, idx, one = 0;
    char b[48], *q;
    if (where != mdh_where || mdh_differs(mdh[mdh_at])) {   /* a new place, or edited since: here is where it starts */
        if (where != mdh_where) mdh_n = 0;
        else mdh_n = mdh_at + 1u;
        if (mdh_n == 9u) { for (i = 0; i < 8u; i++) copy_u8((uint8_t *)mdh[i], (const uint8_t *)mdh[i + 1u], sizeof mdh[0]); mdh_n = 8u; }
        mdh_take(mdh[mdh_n]);
        mdh_at = mdh_n++;
        mdh_where = where;
    }
    if (arg < 0) {                                      /* back */
        if (!mdh_at) { toast("DICE: AS IT WAS"); return; }
        mdh_at--;
        mdh_put(mdh[mdh_at]);
        if (mdh_at) { num(cat(b, "DICE: BACK TO "), mdh_at, 0); toast(b); } else toast("DICE: AS IT WAS");
        dirty = 1u;
        return;
    }
    for (i = 0; i < 6u; i++) {                          /* the marked ones, or the chosen one */
        int r;
        if (dice_marks) { if (!(dice_marks >> i & 1u) || !page_slot(i, &kind, &idx)) continue; }
        else { if (i) break; chosen(&kind, &idx); }
        r = slot_dice(ed(), kind, idx);
        if (r < 0) { full++; continue; }
        made += (uint32_t)r; n++; one = slot_index(kind, idx);
    }
    if (!n) { toast("THE LANES' MODULES ARE ALL IN USE"); return; }
    mdh_n = mdh_at + 1u;                                /* (rolled from here: what was ahead goes) */
    if (mdh_n == 9u) { for (i = 0; i < 8u; i++) copy_u8((uint8_t *)mdh[i], (const uint8_t *)mdh[i + 1u], sizeof mdh[0]); mdh_n = 8u; }
    mdh_take(mdh[mdh_n]);
    mdh_at = mdh_n++;
    if (n == 1u) {                                      /* one: its name; several: how many */
        uint32_t k2 = one < NRH ? KIND_RH : one < NRH + NPI ? KIND_PI : KIND_FX, i2 = one < NRH ? one : one < NRH + NPI ? one - NRH : one - NRH - NPI;
        q = cat(cat(b, made ? "DICE: NEW " : "DICE: "), slot_info(k2, slot_of(ed(), k2, i2)->type)->name);
        if (!made) q = cat(q, "'S KNOBS");
    } else {
        q = cat(num(cat(b, "DICE: "), n, 0), " MODULES");
        if (made) q = cat(num(cat(q, ", "), made, 0), " NEW");
    }
    if (full) cat(q, ", NO ROOM");
    toast(b);
    dirty = 1u;
}
#else
static void mod_dice(int32_t arg)
{
    uint32_t where = ed() << 8 | sec | (sec == S_CHAIN ? (chain_pos % NSLOT + 1u) << 3 : 0u), i, kind, idx;   /* (the CHAIN: its slot) */
    int r;
    char b[48], *q;
    if (where != mdh_where || mdh_differs(mdh[mdh_at])) {   /* a new place, or edited since: here is where it starts */
        if (where != mdh_where) mdh_n = 0;
        else mdh_n = mdh_at + 1u;
        if (mdh_n == 9u) { for (i = 0; i < 8u; i++) copy_u8((uint8_t *)mdh[i], (const uint8_t *)mdh[i + 1u], sizeof mdh[0]); mdh_n = 8u; }
        mdh_take(mdh[mdh_n]);
        mdh_at = mdh_n++;
        mdh_where = where;
    }
    if (arg < 0) {                                      /* back */
        if (!mdh_at) { toast("DICE: AS IT WAS"); return; }
        mdh_at--;
        mdh_put(mdh[mdh_at]);
        toast(mdh_at ? "DICE: ONE BACK (LEFT AGAIN: ANOTHER)" : "DICE: AS IT WAS");
        dirty = 1u;
        return;
    }
    chosen(&kind, &idx);                                /* the chosen slot: its knobs; empty, a module at random */
    if ((r = slot_dice(ed(), kind, idx)) < 0) { toast("THE LANES' MODULES ARE ALL IN USE"); return; }
    mdh_n = mdh_at + 1u;                                /* (rolled from here: what was ahead goes) */
    if (mdh_n == 9u) { for (i = 0; i < 8u; i++) copy_u8((uint8_t *)mdh[i], (const uint8_t *)mdh[i + 1u], sizeof mdh[0]); mdh_n = 8u; }
    mdh_take(mdh[mdh_n]);
    mdh_at = mdh_n++;
    q = cat(cat(b, r ? "DICE: NEW " : "DICE: "), slot_info(kind, slot_of(ed(), kind, idx)->type)->name);
    cat(q, r ? ". LEFT: BACK" : "'S KNOBS. LEFT: BACK");
    toast(b);
    dirty = 1u;
}
#endif

static void copy_here(void)                             /* a copy of the chosen module, into the next empty slot of its stack
                                                         * (RECESS: SEL + PRESETS on the CHAIN; OLDSCHOOL: SEL + ALGO left) */
{
    uint32_t kind, idx;
    int j;
    char b[40];
    chosen(&kind, &idx);
    sel_used = 1u;
    if (!slot_of(ed(), kind, idx)->type) { toast("NOTHING HERE TO COPY"); return; }
    seq_keep(ed());
    j = slot_copy(ed(), kind, idx, ed());
    if (j == -2) { toast("THE LANES' MODULES ARE ALL IN USE"); return; }
    if (j < 0) { cat(cat(cat(b, "NO EMPTY "), KIND_LABEL[kind]), " SLOT"); toast(b); return; }
    num(cat(cat(cat(b, "COPIED HERE: "), KIND_LABEL[kind]), " "), (uint32_t)j + 1u, 0);
    toast(b);
}

static void browse(int32_t arg)                         /* PRESETS: what goes in the chosen place */
{
    switch (sec) {
    case S_HOME:
        if (page == HP_GENERATE) pk_start(PK_STYLE, arg);     /* GENERATE: the list of styles (SEL builds) */
        break;
    case S_SEQ:
        if (!sel_held) {                                /* PRESETS: the selected step, one at a time, its page following */
            track_t *tr = TR(ed());
            uint32_t len = track_len(ed());
            cursor = (uint32_t)wrap((int32_t)(cursor % len) + arg, (int32_t)len);
            step_page = cursor / 16u;
            page_ms = H->ms();
            if (on_kit() ? page >= KP_LANE : page >= SP_TRACK) page = SP_STEP;
            if (!running) pv_on(16, tr->note[cursor], tr->vel[cursor]);   /* stopped: hear it */
            break;
        }
        sel_used = 1u;
#ifndef RECESS
        seq_dice(arg);                                  /* SEL: the notes rolled; left: back */
        break;
#endif
        if (on_kit()) {                                 /* SEL: the drum machine's lanes */
            char b[32], d[16];
            choose_lane((uint32_t)wrap((int32_t)lane + arg, NLANE));
            cat(cat(num(cat(b, "LANE "), lane + 1u, 0), " "), drum_of(lane, d));
            toast(b);
        }
        else set.view = (uint8_t)wrap((int32_t)set.view + arg, VIEW_N);   /* SEL: the view */
        break;
    case S_GLO:
        if (page == GP_MIXER) { mx_row = (uint8_t)wrap((int32_t)mx_row + arg, 5); break; }   /* (MIXER: what the knobs set) */
#ifdef RECESS
        if (page == 0u) glo_pick = (uint32_t)clampi((int32_t)glo_pick + arg, 0, 1);   /* (RECESS: START FRESH) */
#else
        if (page == 0u) glo_pick = (uint32_t)clampi((int32_t)glo_pick + arg, 0, 2);
#endif
        else if (page == GP_SKIN) pk_start(PK_SKIN, arg);   /* (the list of all of them, by kind) */
        break;
    case S_ENV: {                                       /* a factory sound for the chosen track, or a kit (the drum machine, here) */
        uint32_t np = sound_npresets(), nk = kit_count(), n;
        char b[48];
        if (!sel_held && !picking && !env_is_morph()) { pk_start(PK_SOUND, arg); break; }   /* the list of sounds, by kind */
#ifdef RECESS
        if (on_kit() && !sel_held) {                    /* RECESS: the lane's sound, machine by machine */
            uint8_t *snd = lanes[lane % NLANE].snd;
            uint32_t npre = mach_npresets(), cur = mach_preset_of(snd[S_PRESET]), nx;
            if (cur == npre) {                          /* (not one of them now: from its machine's first, or the first) */
                for (cur = 0; cur < npre && mach_preset_drum(cur) != snd[D_DRUM]; cur++) ;
                nx = cur < npre ? cur : 0u;
            } else nx = mach_preset_step(cur, arg);
            mach_preset(snd, nx);
            drum_ctx(snd[D_DRUM]);
            {
                char d[16];
                cat(cat(cat(cat(num(cat(b, "LANE "), lane % NLANE + 1u, 0), ": "), mach_preset_name(nx)), " / "),
                    sound_value(E_DRUMS, D_DRUM, snd[D_DRUM], d));
                toast(b);
            }
            break;
        }
#endif
#ifndef RECESS
        if (on_kit() && LANE_SYNTH(lane) && !sel_held) {   /* a synth lane: the factory sounds kind by kind (not drums'); SEL: kits */
            uint8_t *snd = lanes[lane % NLANE].snd, tmp[NS];
            uint32_t pv = snd[S_PRESET], cur, i, k, n0 = 0, of = 0, step, tries;
            char *q;
            cur = sound_valid(pv) ? sound_pos(preset_idx(pv)) : arg > 0 ? np - 1u : 0u;
            for (step = 0; step < (uint32_t)(arg < 0 ? -arg : arg); step++)
                for (tries = 0; tries < np; tries++) {
                    cur = wrap((int32_t)cur + (arg > 0 ? 1 : -1), np);
                    sound_preset(tmp, sound_order(cur));
                    if (tmp[S_ENGINE] != E_DRUMS) break;
                }
            i = sound_order(cur);
            for (k = 0; k < np; k++) if (sound_kind(sound_order(k)) == sound_kind(i)) { if (k == cur) of = n0; n0++; }
            sound_preset(snd, i);
            voice_lane_off(lane % NLANE);
            q = cat(cat(cat(cat(num(cat(b, "LANE "), lane % NLANE + 1u, 0), ": "), KIND_NAME[sound_kind(i)]), ": "), sound_preset_name(i));
            cat(num(cat(num(cat(q, " ("), of + 1u, 0), " OF "), n0, 0), ")");
            toast(b);
            seq_preview();
            break;
        }
        if (on_kit() && sel_held) { if (!dice_kept) { seq_keep(ed()); dice_kept = 1u; } dice(arg); sel_used = 1u; break; }   /* SEL: DICE, the lane's page (the kits: PRESETS' list) */
#endif
        if (on_kit()) {                                 /* the kits, then none: the track plays its own sound again */
#ifdef RECESS
            int32_t nx = clampi((int32_t)set.spare[1] + arg, 0, (int32_t)nk - 1);   /* (RECESS: SEL + PRESETS, the kits only) */
            sel_used = 1u;
#else
            int32_t nx = clampi((int32_t)set.spare[1] + arg, 0, (int32_t)nk);
#endif
            if ((uint32_t)nx >= nk) { kit_park(); cat(num(cat(b, "NO LANES: TRACK "), sel + 1u, 0), " AS IT WAS"); }
            else { kit_load(sel, (uint32_t)nx); cat(cat(b, "LANES: "), kit_name((uint32_t)nx)); }
        } else if (picking) {                           /* SAVE held: the slots, PRESETS picks one */
            pick_slot = wrap((int32_t)pick_slot + arg, NMINE);
            dirty = 1u;
            break;
        } else if (sel_held) {                          /* SEL: DICE, this page's knobs (SOUND: all; MORPH: the OTHER) */
            if (!dice_kept) { seq_keep(sel); dice_kept = 1u; }   /* (as it was before the first roll: SEL + OCT+; sel_used is already set by the turn) */
            dice(arg);
            sel_used = 1u;
            break;
        } else if (env_is_morph()) {                    /* MORPH: PRESETS picks the OTHER, of this engine */
            pick_other(arg);
            break;
        } else {                                        /* the factory sounds kind by kind, then yours, then the kits */
            uint8_t *snd = tracks[sel].snd;
            uint32_t nm = 0, mi[NMINE], pv = snd[S_PRESET], cur, nx, k, all;
            for (k = 0; k < NMINE; k++) if (mine_used(k)) mi[nm++] = k;
            all = np + nm + nk;
            if (sound_valid(pv)) cur = sound_pos(preset_idx(pv));
            else if (pv >= 64u && pv < 64u + NMINE) { for (cur = np, k = 0; k < nm && mi[k] < pv - 64u; k++) cur++; }
            else cur = all - 1u;                        /* (none yet: the first, or the last) */
            nx = (uint32_t)wrap((int32_t)cur + ((sound_valid(pv)) || (pv >= 64u && pv < 64u + NMINE) || arg < 0 ? arg : arg - 1), all);
            if (nx >= np + nm) {                        /* past the sounds: the kits (the drum machine comes to this track) */
                uint32_t was = kit_track(), kk = nx - np - nm;
                kit_load(sel, kk);
                choose_lane(lane);
                if (was < NTRACK && was != sel) cat(num(cat(cat(cat(b, "LANES: "), kit_name(kk)), ", MOVED FROM TRACK "), was + 1u, 0), "");
                else cat(cat(b, "LANES: "), kit_name(kk));
            } else if (nx >= np) {                      /* one of yours (and its OTHER, if it has one) */
                if (mine_load(mi[nx - np], snd) == 0) {
                    preset_label(snd[S_PRESET], cat(b, "YOURS: "));
                    if (mine_other(mi[nx - np], other_snd[sel % NTRACK], &other_how[sel % NTRACK]) != 0) other_how[sel % NTRACK] = OH_NONE;
                } else cat(b, "COULD NOT READ IT");
            } else {
                uint32_t i = sound_order(nx), n0 = 0, of = 0;
                for (k = 0; k < np; k++) if (sound_kind(sound_order(k)) == sound_kind(i)) { if (k == nx) of = n0; n0++; }
                char *q;
                sound_preset(snd, i);
                q = cat(cat(cat(b, KIND_NAME[sound_kind(i)]), ": "), sound_preset_name(i));
                cat(num(cat(num(cat(q, " ("), of + 1u, 0), " OF "), n0, 0), ")");
            }
        }
        env_page(&n);
        if (page >= n) page = 0;
        toast(b);
        break;
    }
    case S_CHAIN: case S_EDIT: case S_FX: {
#ifndef RECESS
        if (picking == PKS_MODULE || picking == PKS_CHAIN) {   /* SAVE held: your slots, PRESETS picks one */
            pick_slot = wrap((int32_t)pick_slot + arg, picking == PKS_CHAIN ? NOWNC : NOWNM);
            dirty = 1u;
            break;
        }
#endif
#ifdef RECESS
        if (sel_held && sec != S_CHAIN && (dice_marks || arg < 0 || !keystage())) {   /* SEL: DICE (EDIT, FX; on the KEY, the FX marked) */
#else
        if (sel_held && (arg < 0 || !keystage())) {     /* SEL: DICE (the CHAIN, EDIT, FX; not the KEY) */
#endif
            if (!dice_kept) { seq_keep(ed()); dice_kept = 1u; }   /* (as it was before the first roll: SEL + OCT+) */
            sel_used = 1u;
            mod_dice(arg);
            break;
        }
        if (keystage()) {                               /* PRESETS: what it pulls into */
            uint32_t t = ed() % NTRACK;
            if (sel_held) { sel_used = 1u; toast("ONE KEY A TRACK: SEL + ALGO COPIES IT"); break; }
            trk_lock[t] = (uint8_t)wrap((int32_t)(trk_lock[t] % KY_N) + arg, KY_N);
            seq_preview();
            break;
        }
#ifdef RECESS
        if (sel_held) { copy_here(); break; }           /* SEL: a copy, into the next empty slot of its stack (CHAIN) */
#endif
        pk_start(PK_MODULE, arg);                             /* the list: every module, by group (oss_pick.inc) */
        break;
    }
    case S_LFO: {
        if (page == 0u) { if (!where_on) ros_pick(arg); break; }   /* the ROSTER: PRESETS goes up and down it */
        pk_start(PK_LFO, arg);                               /* the list of types, by group */
        break;
    }
    default: break;
    }
}

static void encoder(uint32_t id, int32_t arg)
{
    if (id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4) { knob(id - HB_ENC_KNOB1, arg); return; }
    if ((id == HB_ENC_SELECT || id == HB_ENC_ALGORITHM) && sel_held && keystage()) {   /* the KEY: it stays last; to the next track */
        sel_used = 1u;
        if (id == HB_ENC_SELECT) toast("THE KEY STAYS LAST");
        else {
            uint32_t t2 = (uint32_t)wrap((int32_t)sel + (arg < 0 ? -1 : 1), (int32_t)ntr());
            char b[32];
            if (t2 == sel) toast("ONE TRACK IN USE (GLO > TRACKS)");
            else {
                trk_lock[t2 % NTRACK] = trk_lock[sel % NTRACK]; trk_spice[t2 % NTRACK] = trk_spice[sel % NTRACK]; trk_live[t2 % NTRACK] = trk_live[sel % NTRACK];
                num(cat(b, "KEY COPIED TO TRACK "), t2 + 1u, 0);
                toast(b);
                seq_preview();
            }
        }
    }
    else if (id == HB_ENC_SELECT && sel_held && (sec == S_CHAIN || sec == S_EDIT || sec == S_FX)) {   /* SEL: the module moves */
        uint32_t kind, idx;
        int j;
        char b[40];
        chosen(&kind, &idx);
        sel_used = 1u;
        if (slot_of(ed(), kind, idx)->type) seq_keep(ed());
        if (!slot_of(ed(), kind, idx)->type) toast("NOTHING HERE TO MOVE");
        else if ((j = slot_move(ed(), kind, idx, arg)) < 0) toast(arg < 0 ? "IT'S FIRST ALREADY" : "IT'S LAST ALREADY");
        else {
            uint32_t si = slot_index(kind, (uint32_t)j);
            if (sec == S_CHAIN) chain_pos = si;
            else if (sec == S_FX) f_slot = (uint32_t)j;
            else e_slot = si;
            num(cat(cat(cat(b, "MOVED TO "), KIND_LABEL[kind]), " "), (uint32_t)j + 1u, 0);
            toast(b);
        }
    }
#ifndef RECESS
    else if (id == HB_ENC_ALGORITHM && sel_held && arg < 0 && (sec == S_CHAIN || sec == S_EDIT || sec == S_FX)) copy_here();   /* (left: here) */
    else if (id == HB_ENC_ALGORITHM && sec == S_SEQ && on_kit()) {   /* the drum machine's SEQ: ALGO, the lane (as on LANES) */
        char b[32], d[16];
        choose_lane((uint32_t)clampi((int32_t)(lane % NLANE) + arg, 0, NLANE - 1));
        cat(cat(num(cat(b, "LANE "), lane + 1u, 0), " "), drum_of(lane, d));
        toast(b);
    }
#endif
    else if (id == HB_ENC_ALGORITHM && sel_held && (sec == S_CHAIN || sec == S_EDIT || sec == S_FX)) {   /* SEL: a copy, to a track */
        uint32_t kind, idx, t2 = (uint32_t)wrap((int32_t)sel + (arg < 0 ? -1 : 1), (int32_t)ntr());
        int j;
        char b[48], *q;
        chosen(&kind, &idx);
        sel_used = 1u;
        if (on_kit()) {                                 /* the drum machine: to the next lane */
            uint32_t l2 = (uint32_t)wrap((int32_t)lane + (arg < 0 ? -1 : 1), NLANE);
            if (!slot_of(ed(), kind, idx)->type) toast("NOTHING HERE TO COPY");
            else if ((j = slot_copy(ed(), kind, idx, NTRACK + l2)) == -2) toast("THE LANES' MODULES ARE ALL IN USE");
            else if (j < 0) { q = num(cat(b, "LANE "), l2 + 1u, 0); cat(cat(cat(q, " HAS NO EMPTY "), KIND_LABEL[kind]), " SLOT"); toast(b); }
            else { q = num(cat(b, "COPIED TO LANE "), l2 + 1u, 0); num(cat(cat(cat(q, ", "), KIND_LABEL[kind]), " "), (uint32_t)j + 1u, 0); toast(b); }
        }
        else if (!slot_of(ed(), kind, idx)->type) toast("NOTHING HERE TO COPY");
        else if (t2 == sel) toast("ONE TRACK IN USE (GLO > TRACKS)");
        else if ((seq_keep(t2), j = slot_copy(ed(), kind, idx, t2)) < 0) { q = num(cat(b, "TRACK "), t2 + 1u, 0); cat(cat(cat(q, " HAS NO EMPTY "), KIND_LABEL[kind]), " SLOT"); toast(b); }
        else { q = num(cat(b, "COPIED TO TRACK "), t2 + 1u, 0); num(cat(cat(cat(q, ", "), KIND_LABEL[kind]), " "), (uint32_t)j + 1u, 0); toast(b); }
    }
    else if (id == HB_ENC_ALGORITHM && sel_held && sec == S_HOME) {   /* SEL + ALGO: the whole track, into the next empty */
        char b[48];
        uint32_t t;
        sel_used = 1u;
        if (sel == kit_track()) toast("LANES STAY ON THEIR TRACK");
        else if ((t = seq_copy_track(sel)) >= NTRACK) toast("NO EMPTY TRACK TO COPY INTO");
        else { num(cat(num(cat(b, "TRACK "), sel + 1u, 0), " COPIED TO TRACK "), t + 1u, 0); toast(b); }
    }
    else if (id == HB_ENC_SELECT && sec == S_CHAIN) chain_pos = (uint32_t)clampi((int32_t)(chain_pos % NSLOT) + arg, 0, NSLOT - 1);
#ifndef RECESS
    else if (id == HB_ENC_SELECT && sec == S_HOME && page == HP_SECTIONS && (sec_view != 0u) == (arg < 0)) sec_view = arg > 0;   /* (its two views) */
#endif
    else if (id == HB_ENC_SELECT) {
        page = (uint32_t)clampi((int32_t)page + arg, 0, (int32_t)npages() - 1);
    }
#ifndef RECESS
    else if (id == HB_ENC_ALGORITHM && sec == S_HOME && page == HP_SONG && !sel_held) {   /* (ALGO: the song's entry, to its END) */
        uint32_t bars, n = song_len(&bars);
        song_cur = (uint32_t)clampi((int32_t)song_cur + arg, 0, (int32_t)(n < NSONG ? n : NSONG - 1u));
    }
    else if (id == HB_ENC_ALGORITHM && sec == S_HOME && page == HP_LANES && kit_track() < NTRACK)
        choose_lane((uint32_t)clampi((int32_t)(lane % NLANE) + arg, 0, NLANE - 1));   /* (ALGO: the lane) */
    else if (id == HB_ENC_PRESETS && sec == S_HOME && page == HP_LANES && kit_track() >= NTRACK) {   /* LANES on this track */
        char b[32];
        if (sel == kit_track() || kit_load(sel, 0) == 0) { num(cat(b, "LANES ON TRACK "), sel + 1u, 0); toast(b); choose_lane(0); }
    }
    else if (id == HB_ENC_PRESETS && sec == S_HOME && page == HP_DICE) {   /* PRESETS: right, the chosen track again; left, back */
        if (arg > 0) { if (sel < ntr()) dice_track(sel); }
        else dice_back();
    }
#endif
    else if (id == HB_ENC_ALGORITHM && sec == S_GLO && page == GP_MIXER) {   /* MIXER: which four strips on the knobs (then the returns) */
        uint8_t who[MX_MAX];
        mx_bank = (uint8_t)clampi((int32_t)mx_bank + arg, 0, (int32_t)mx_nbank(mx_strips(who)) - 1);
    }
    else if (id == HB_ENC_ALGORITHM) { uint32_t t = (uint32_t)clampi((int32_t)sel + arg, 0, (int32_t)ntr() - 1); if (t != sel) choose_track(t); }
#ifndef RECESS
    else if (id == HB_ENC_PRESETS && sec == S_SEQ && !on_kit() && page >= SP_WRITE && !sel_held && !rec_on) wr_new(arg);
#endif
    else if (id == HB_ENC_PRESETS) browse(arg);
    dirty = 1u;
}

static void arp_here(void)                              /* ARP: the track's arpeggiator, added if it has none */
{
    int k = track_has(ed(), F_ARP);
    if (k < 0) {
        k = slot_add(ed(), KIND_FX);
        if (k < 0) { toast("NO EMPTY FX SLOT FOR THE ARP"); return; }
        slot_type(ed(), KIND_FX, (uint32_t)k, F_ARP);
        toast("ARP ADDED");
    }
    f_slot = (uint32_t)k;
    mem_page();
    sec = S_FX;
    page = 0;
    held_steps = 0;
}

static void button(uint32_t id, int down)
{
    if (!down) {
        if (id == HB_BTN_SEL) {
            sel_held = 0; clip_has = 0;
#ifdef RECESS
            dice_marks = 0;
#endif
#ifdef RECESS
            if (0) {                                    /* (RECESS: its own GENERATE, recess/rcs_ui.inc) */
#else
            if (sec == S_HOME && page == HP_GENERATE && !sel_used) {   /* GENERATE: SEL alone builds */
#endif
                char b[32];
#ifndef RECESS
                gen_take_tracks();
                if (sel >= ntr()) sel = ntr() - 1u;
#endif
                gen_build_all();
                cat(cat(b, "BUILT: "), STYLE_NAME[gen.style % GS_N]);
                toast(b);
            }
#ifndef RECESS
            if (sec == S_HOME && page == HP_FREE && !sel_used) mv_all();   /* MOVING: SEL alone holds all of it still (again: moving) */
#endif
            if (sec == S_GLO && page == 0u && glo_pick && !sel_used) {   /* a new set, as PRESETS chose */
                seq_stop();
#ifdef RECESS
                seq_fresh(0);                           /* (every pattern, sound, module, the song, the scenes: as new) */
                lane = 0; held_steps = 0;
                toast("A FRESH START: ALL OF IT CLEARED");
#else
                if (glo_pick == 1u) seq_plain(); else seq_demo();
                toast(glo_pick == 1u ? "A NEW SET: TRACK 1 TO START FROM" : "THE DEMO SET");
#endif
                glo_pick = 0; sel = 0; cursor = 0; step_page = 0;
            }
            if (sec == S_SEQ && rec_on && !sel_used) {     /* step record: a rest, and on (the drum machine: on) */
                if (!on_kit()) TR(ed())->note[cursor % MAXSTEP] = REST;
                cursor = (cursor + 1u) % track_len(ed());
                step_page = cursor / 16u;
                seq_preview();
            }
        }
        else if (id == HB_BTN_LFO && lfo_held) { lfo_held = 0; if (!lfo_used) go(S_LFO); }
        else if (pl_btn && id == pl_btn) {              /* a section's button let go: a tap, its next page; its list, shut */
            pl_btn = 0;
            if (pl_on) pl_on = 0;
            else if (pl_tap) { if (id == HB_BTN_EDIT) edit_button(); else go(id == HB_BTN_HOME ? S_HOME : id == HB_BTN_SEQ ? S_SEQ : id == HB_BTN_ENV ? S_ENV : S_GLO); }
        }
        else if (id == HB_BTN_SAVE && save_held) {
            save_held = 0;
#ifndef RECESS
            if (!save_done && sec == S_HOME && page == HP_GENERATE) {   /* GENERATE: a tap stars the build */
                int r = gen_star();
                if (r >= 0) prefs_put();
                toast(r > 0 ? "STARRED: IT STAYS. HOLD SAVE: THE SET" : !r ? "NO STAR ANY MORE" : r == -1 ? "SEL BUILDS ONE FIRST" : "7 STARS AT MOST: TAKE ONE OFF");
            } else
#endif
            if (!save_done) toast("HOLD SAVE TO SAVE THE SET");
        }
        else if (id == HB_BTN_OCT_DOWN && clr_held) { clr_held = 0; if (!clr_stage) toast("HOLD LONGER: 1 S THE STEPS, 2 S THE TRACK"); }
        else if (id == HB_BTN_ARP && arp_fill) { arp_fill = 0; fill_on = 0; }
        dirty = 1u;
        return;
    }
    if (sel_held && id != HB_BTN_SEL) sel_used = 1u;
    switch (id) {
    case HB_BTN_OCT_DOWN: case HB_BTN_OCT_UP: {
        int32_t d = id == HB_BTN_OCT_UP ? 1 : -1;
        if (sel_held && d < 0) { clr_held = 1u; clr_ms = H->ms(); clr_stage = 0; sel_used = 1u; break; }   /* hold: clear */
        if (sel_held) {                                 /* SEL + OCT+: undo the last clear or remove (again: redo) */
            int t = seq_undo();
            char b[40];
            sel_used = 1u;
            if (t < 0) toast("NOTHING TO UNDO");   /* (a clear, a remove, DICE, RE-ROLL, a module, a paste, a capture, a copy, a take) */
            else if ((uint32_t)t >= NTRACK) { cat(num(cat(b, "LANE "), (uint32_t)t - NTRACK + 1u, 0), " AS IT WAS"); toast(b); }
            else { cat(num(cat(b, "TRACK "), (uint32_t)t + 1u, 0), " AS IT WAS"); toast(b); }
            break;
        }
        if (sec == S_SEQ && !rec_on && held_steps && d < 0) {   /* steps held + OCT-: they go, the rest move up */
            uint8_t list[16];
            uint32_t n = 0, w, got;
            char b[40];
            for (w = 0; w < 16u; w++) if (held_steps >> w & 1u) list[n++] = held_st[w];
            got = seq_remove_steps(ed(), list, n);
            if (!got) toast("ONE STEP AT LEAST STAYS");
            else { cat(num(cat(b, got == 1u ? "STEP REMOVED, " : "STEPS REMOVED, "), track_len(ed()), 0), " LEFT"); toast(b); }
            held_steps = 0; held_on = 0;
            if (cursor >= track_len(ed())) cursor = track_len(ed()) - 1u;
            if (step_page * 16u >= track_len(ed())) step_page = (track_len(ed()) - 1u) / 16u;
            break;
        }
#ifndef RECESS
        if (sec == S_HOME && page == HP_GENERATE) {     /* GENERATE: the build before, or after */
            char b[48], *q;
            if (gen_step(d)) { toast(!build_n ? "NO BUILDS YET. SEL: BUILD" : d < 0 ? "THE FIRST ONE KEPT" : "THE LAST ONE. SEL: A NEW ONE"); break; }
            if (sel >= ntr()) sel = ntr() - 1u;
            q = num(cat(b, "BUILD "), build_at + 1u, 0);
            cat(cat(cat(q, ": "), STYLE_NAME[gen_built % GS_N]), ", AS IT WAS BUILT");
            toast(b);
            break;
        }
#endif
        if (sec == S_SEQ && !rec_on) {                  /* the 16-step pages */
            int32_t last = (int32_t)((track_len(ed()) - 1u) / 16u), p = clampi((int32_t)step_page + d, 0, last);
            step_page = (uint32_t)p;
            page_ms = H->ms();
            held_steps = 0;
        } else octave = clampi(octave + d, -3, 3);
        break;
    }
    case HB_BTN_PLAY:
        if (running && !sel_held) seq_stop();
        else {
#ifndef RECESS
            song_cue();                                 /* (the song: its first scene, before the first step) */
#endif
            seq_play();
        }
        break;   /* SEL+PLAY: from the top */
    case HB_BTN_REC:
        if (sel_held) {                                 /* SEL+REC: CAPTURE */
            char b[40], *p;
            uint32_t t;
            for (t = 0; t < NTRACK && stack_used(t, KIND_RH); t++) {}   /* (where it goes, kept: SEL + OCT+) */
            if (on_kit()) seq_keep(ed()); else if (t < NTRACK) seq_keep(t);
            t = capture(ed());
            if (on_kit()) { cat(num(cat(b, "LANE "), lane + 1u, 0), ": WHAT IT PLAYED, NOW ITS STEPS"); toast(b); break; }
            if (t >= NTRACK) { toast("NO EMPTY TRACK TO CAPTURE INTO"); break; }
            p = num(cat(b, "TRACK "), sel + 1u, 0); p = cat(p, " CAPTURED AS TRACK "); num(p, t + 1u, 0);
            toast(b);
        } else {
            rec_on = !rec_on;
            if (rec_on && sec == S_SEQ) seq_keep(ed());     /* (the track before it: SEL + OCT+) */
            if (sec == S_SEQ) toast(rec_on ? (on_kit() ? "STEP RECORD: KEYS 1-8 HIT, SEL ON" : "STEP RECORD: PLAY THE NOTES") : "STEP RECORD DONE");
            else if (rec_on && on_kit()) toast("REC: KEYS 1-8 RECORD WHERE THEY PLAY");
        }
        break;
    case HB_BTN_HOME: sec_down(id, S_HOME); break;
#ifndef RECESS
    case HB_BTN_SEQ: if (sel_held && sec == S_SEQ && !on_kit()) { sel_used = 1u; wr_new(1); } else sec_down(id, S_SEQ); break;   /* (SEL: WRITE) */
#else
    case HB_BTN_SEQ: sec_down(id, S_SEQ); break;
#endif
    case HB_BTN_EDIT: sec_down(id, S_EDIT); break;
    case HB_BTN_FX: via_chain = 0; go(S_FX); break;
    case HB_BTN_ENV: if (sel_held && sec == S_ENV && env_is_morph()) { take_other(); sel_used = 1u; } else sec_down(id, S_ENV); break;
    case HB_BTN_GLO: sec_down(id, S_GLO); break;
    case HB_BTN_LFO: lfo_held = 1u; lfo_used = 0; break;   /* let go untouched: a tap */
    case HB_BTN_SEL: sel_held = 1u; sel_used = 0; clip_has = 0; dice_kept = 0; break;   /* (let go untouched in step record: a rest) */
    case HB_BTN_SAVE:
#ifndef RECESS
        if (picking == PKS_MODULE || picking == PKS_CHAIN) {   /* your module or chain slots: SAVE keeps it there, SEL + SAVE empties */
            char b[40];
            uint32_t kind, idx, ch = picking == PKS_CHAIN;
            sel_used = sel_held;
            save_held = 1u; save_ms = H->ms(); save_done = 1u;   /* (let go: nothing more) */
            b[0] = 0;
            if (sel_held) {
                if (ch ? !own_chain_used(pick_slot) : !own_mod_kind(pick_slot)) toast("THAT SLOT IS EMPTY");
                else toast((ch ? own_chain_save(pick_slot, NSEQ) : own_mod_save(pick_slot, 0, 0, 0)) == 0 ? "SLOT EMPTIED" : "COULD NOT EMPTY IT");
                break;
            }
            chosen(&kind, &idx);
            if ((ch ? own_chain_save(pick_slot, ed()) : own_mod_save(pick_slot, kind, slot_of(ed(), kind, idx), TR(ed())->xtra[slot_index(kind, idx)])) == 0) {
                if (ch) num(cat(b, "SAVED AS CHAIN "), pick_slot + 1u, 0);
                else num(cat(cat(cat(b, "SAVED AS "), slot_info(kind, slot_of(ed(), kind, idx)->type)->name), " "), pick_slot + 1u, 0);
                toast(b);
                picking = 0;
            } else toast("COULD NOT SAVE IT");
            dirty = 1u;
            break;
        }
#endif
        if (picking) {                                  /* the slots: SAVE stores the sound there, SEL + SAVE empties it */
            char b[40];
            sel_used = sel_held;
            if (sel_held) { toast(mine_used(pick_slot) ? (mine_clear(pick_slot) == 0 ? "SLOT EMPTIED" : "COULD NOT EMPTY IT") : "THAT SLOT IS EMPTY"); break; }
            if (mine_save(pick_slot, tracks[sel].snd, other_snd[sel % NTRACK], other_how[sel % NTRACK]) == 0) {
                tracks[sel].snd[S_PRESET] = (uint8_t)(64u + pick_slot);
                preset_label(tracks[sel].snd[S_PRESET], cat(b, "SAVED AS "));
                toast(b);
                picking = 0;
            } else toast("COULD NOT SAVE IT");
            save_held = 1u; save_ms = H->ms(); save_done = 1u;   /* (let go: nothing more) */
#ifdef RECESS
        } else if (sel_held) toast(set_load(rset_cur) == 0 ? "BACK TO THE SET AS KEPT" : "NOTHING KEPT YET");
#else
        } else if (sel_held) toast(seq_load() == 0 ? "BACK TO THE SAVED SET" : "NOTHING SAVED YET");
#endif
        else { save_held = 1u; save_ms = H->ms(); save_done = 0; }
        break;
    case HB_BTN_ARP:
        if (sel_held) { arp_fill = 1u; fill_on = 1u; }  /* SEL+ARP: FILL while held */
        else arp_here();
        break;
    default: break;
    }
    dirty = 1u;
}

#ifdef RECESS
#include "rcs_ui.inc"                                   /* (recess/: RECESS's own screens and keys) */
#endif

static void plist_go(uint32_t s, uint32_t w)            /* the list: another section's page w, from here */
{
    if (s == S_EDIT) {                                  /* (EDIT: the chosen slot's module, as from the CHAIN) */
        if (sec != S_CHAIN) {
            if (sec == S_SEQ && rec_on) rec_on = 0;
            mem_page();
            sec = S_CHAIN; via_chain = 0;
        }
        page = 0;
        edit_button();
    } else if (sec != s) { if (s == S_FX) via_chain = 0; go(s); }
    if (w < npages()) page = w;
    pl_on = 0; pl_tap = 0;
    glo_pick = 0; held_steps = 0;
    dirty = 1u;
}

static int plist_event(uint32_t kind, uint32_t id)
{
    int w, b;
    if (kind == HB_EV_KEY_UP && id < 27u && (pl_keys >> id & 1u)) { pl_keys &= ~(1u << id); return 1; }
    if (!pl_on) return 0;
    if (kind == HB_EV_KEY_DOWN && id < 27u) {
        uint32_t ls = pl_sec == S_CHAIN ? S_EDIT : pl_sec;
        w = WHITE_OF[id]; b = BLACK_OF[id];
        pl_keys |= 1u << id;
        if (b >= 0 && b < 7) { pl_sec = PL_SECS[b]; dirty = 1u; return 1; }   /* (a black key: another section's pages) */
        if (w >= 0 && (uint32_t)w < pl_npages(ls)) {   /* (there, and the list shut; let go then: nothing more) */
            if (ls == sec || (ls == S_EDIT && sec == S_FX && via_chain)) {
                page = (uint32_t)w; pl_on = 0; pl_tap = 0;
                glo_pick = 0; held_steps = 0;
                if (sec == S_SEQ && rec_on) rec_on = 0;
                dirty = 1u;
            } else plist_go(ls, (uint32_t)w);
        }
        return 1;
    }
    return kind == HB_EV_ENC;                           /* (the knobs: nothing while it's open) */
}

static void ui_do(uint32_t ev, int32_t arg)
{
    uint32_t id = HB_EV_ID(ev);
    if (help_event(HB_EV_KIND(ev), id, arg)) return;    /* (HELP open: PRESETS scrolls, the rest closes it) */
    if (pick_event(HB_EV_KIND(ev), id, arg)) return;    /* (PICK open: PRESETS and the keys choose) */
    if (plist_event(HB_EV_KIND(ev), id)) return;        /* (a section's pages listed: a white key goes there) */
#ifdef RECESS
    lane_ctx();
    if (rcs_event(ev, arg)) { lane_ctx(); return; }
#endif
    switch (HB_EV_KIND(ev)) {
    case HB_EV_ENC: if (sel_held) sel_used = 1u; encoder(id, arg); break;
    case HB_EV_BTN_DOWN: button(id, 1); break;
    case HB_EV_BTN_UP: button(id, 0); break;
    case HB_EV_KEY_DOWN: if (id < 27u) key_down(id, arg > 0 ? (uint32_t)arg : 0u); break;
    case HB_EV_KEY_PRESSURE: key_pressure = (uint8_t)(arg < 0 ? 0 : arg > 127 ? 127 : arg); break;
    case HB_EV_KEY_UP: if (id < 27u) { key_up(id); key_pressure = 0; } break;
    default: break;
    }
}

void ui_event(uint32_t ev, int32_t arg)
{
#ifndef RECESS
    static uint32_t told;
    uint32_t k;
    scene_before();                                     /* (the song on: what you change, kept in the scene you hear) */
    ui_do(ev, arg);
    k = scene_stick();
    if (k && k != told && H->ms() >= toast_until) {     /* (said once each time a scene comes in) */
        char b[24], *p;
        told = k;
        p = scene_nm(cat(b, "KEPT IN "), scene_live);
        if (scene_live == SC_A || scene_live == SC_B) scene_nm(cat(p, " AND "), scene_live + 1u);   /* (A2, B2: with it) */
        else if (scene_live == SC_A2 || scene_live == SC_B2) scene_nm(cat(p, " AND "), scene_live - 1u);
        toast(b);
    }
#else
    ui_do(ev, arg);
#endif
}

void ui_init(void)
{
    uint32_t i, t, s;
    sec = S_HOME;
    sel = page = cursor = zoom = step_page = 0;
    e_slot = f_slot = mod_sel = 0;
    ros_r = 0xFFu; ros_src = 1u; ros_filter = 0; where_on = 0;
    held_steps = held_on = held_turned = 0;
    sel_held = lfo_held = save_held = arp_fill = rec_on = 0;
    for (i = 0; i < sizeof led_now; i++) led_now[i] = 0xFFu;   /* every light set once */
    for (i = 0; i < 27u; i++) key_role[i] = KR_NONE;
    for (t = 0; t < NSEQ; t++) {                        /* a new step's note: the track's first written one (a lane: C3) */
        last_note[t] = 48u;
        for (s = 0; s < MAXSTEP && t < NTRACK; s++) if (tracks[t].note[s] <= 127u) { last_note[t] = tracks[t].note[s]; break; }
    }
    lane = 0; kit_pic = 0;
#ifdef RECESS
    rpads = 0;
#endif
    {
        prefs_t r;
        prefs2_t r2;
        prefs3_t r3;
        uint32_t i;
        skin = 0; pulse = PULSE_OFF;
#ifndef RECESS
        prefs4_t r4;
        build_n = 0; build_at = NBUILD;
        if (H->load(&r4, sizeof r4) == 0 && r4.p.magic == PREFS3_MAGIC) {   /* (and the starred builds: this GENERATE's) */
            skin = (uint8_t)(r4.p.skin % NSKIN); pulse = (uint8_t)(r4.p.pulse < PULSE_N ? r4.p.pulse : 0u);
            for (i = 0; i < FAV_BYTES; i++) pk_favs[i] = r4.p.fav[i];
            for (i = 0; i < NBUILD; i++) if (r4.star[i].how & 32u && r4.star[i].style >> 4 == GEN_VER && (r4.star[i].style & 15u) < GS_N) builds[build_n++] = r4.star[i];
        } else
#endif
        if (H->load(&r3, sizeof r3) == 0 && r3.magic == PREFS3_MAGIC) {   /* (and the FAVOURITES) */
            skin = (uint8_t)(r3.skin % NSKIN); pulse = (uint8_t)(r3.pulse < PULSE_N ? r3.pulse : 0u);
            for (i = 0; i < FAV_BYTES; i++) pk_favs[i] = r3.fav[i];
        } else if (H->load(&r2, sizeof r2) == 0 && r2.magic == PREFS2_MAGIC) {   /* (the first FAVOURITES: the same stars, fewer) */
            skin = (uint8_t)(r2.skin % NSKIN); pulse = (uint8_t)(r2.pulse < PULSE_N ? r2.pulse : 0u);
            for (i = 0; i < FAV_BYTES; i++) pk_favs[i] = i < FAV_OLD2 ? r2.fav[i] : 0u;
        } else if (H->load(&r, sizeof r) == 0 && r.magic == PREFS_MAGIC) { skin = (uint8_t)(r.skin % NSKIN); pulse = (uint8_t)(r.pulse < PULSE_N ? r.pulse : 0u); }
    }
    dirty = 1u;
}
