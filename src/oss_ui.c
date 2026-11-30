/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's screens and panel. All of the screen is ours (HB_F_SCREEN) and so are all keys and buttons
 * (HB_F_PANEL; HOME held still opens fm1-dock's picker).
 *
 *   SEQ     the lanes: their chains, their steps as bars (height = pitch), what each module did
 *   LANE    one lane in the VIEW chosen in SETTINGS: LIST, GRID, BARS or ROLL; the keys write steps
 *   EDIT    one module of the chain: its type, its knobs
 *   INSERT  a module to add
 *   SET     tempo, clock, view, swing
 *   VOICE   the synth's five pages
 *   HELP    every control (GLO held)
 *
 * A step's note: solid = played as written; the written note dim and the played one solid = a module changed it;
 * an outline = a module dropped it; small = a module added it.
 *
 * Each frame is painted whole into fb (RGB565, byte-swapped as the panel takes it); only the 16-pixel bands
 * whose content changed go to the panel. */
#include "oss.h"
#include "oss_font.h"

#define SWAP565(r, g, b) ((uint16_t)(HB_RGB(r, g, b) >> 8 | HB_RGB(r, g, b) << 8))
/* the palette: four greens, as the first handheld had them (change it here) */
#define C0 SWAP565(0x0F, 0x38, 0x0F)                    /* darkest: text, bars */
#define C1 SWAP565(0x30, 0x62, 0x30)                    /* dark: quiet text, small bars */
#define C2 SWAP565(0x8B, 0xAC, 0x0F)                    /* light: empty bars, rules */
#define C3 SWAP565(0x9B, 0xBC, 0x0F)                    /* lightest: the ground */

enum { S_SEQ, S_LANE, S_EDIT, S_INSERT, S_SET, S_VOICE, S_HELP };
static uint32_t scr = S_SEQ, back_to = S_SEQ;
static uint32_t sel_lane, cursor, sel_mod, mod_page, ins_type = M_EUCLID, voice_page, rec_on;
static int32_t octave;
static uint8_t key_note[27];                            /* the note each key started, so OCT moves while held are safe */
static uint32_t fx_held, fx_used, glo_held, glo_long, glo_ms;
static char toast_msg[28];
static uint32_t toast_until, dirty = 1u, last_paint, led_play = 2u, led_rec = 2u;

/* ---- drawing ---- */
static uint16_t fb[240 * 240];
static uint32_t band_hash[15];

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
}

static void frame(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    box(x, y, w, 1, c); box(x, y + h - 1, w, 1, c); box(x, y, 1, h, c); box(x + w - 1, y, 1, h, c);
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
                    box(x + i, y + j, 1, 1, fg);
    }
    return x;
}

static int32_t width(const char *s) { int32_t n = 0; while (*s++) n++; return n ? n * 6 - 1 : 0; }
static void say_r(int32_t xr, int32_t y, const char *s, uint16_t fg) { say(xr - width(s), y, s, fg); }

static char *cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *num(char *d, uint32_t v, uint32_t digits)  /* zero-padded to digits (0: as long as it is) */
{
    char t[10];
    uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v || n < digits);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}

static void header(const char *left)
{
    char r[32], *p = r;
    box(0, 0, 240, 11, C0);
    say(4, 2, left, C3);
    r[0] = 0;
    if (rec_on) p = cat(p, "REC ");
    if (octave) { p = cat(p, octave > 0 ? "O+" : "O-"); p = num(p, (uint32_t)(octave > 0 ? octave : -octave), 0); p = cat(p, " "); }
    p = num(p, set.tempo, 0);
    p = cat(p, set.clock ? " USB " : " BPM ");
    cat(p, running ? "PLAY" : "STOP");
    say_r(236, 2, r, C3);
}

static void footer(const char *const *items, uint32_t n)   /* pairs: a button's printed name, what it does */
{
    uint32_t i;
    int32_t x = 3;
    box(0, 229, 240, 11, C0);
    if (toast_msg[0] && last_paint < toast_until) {
        say(4, 231, toast_msg, C3);
        return;
    }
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

/* ---- a step's note in each view ---- */
static uint32_t lane_len(uint32_t li) { uint32_t l = lanes[li].len; return l < 1u ? 1u : l > NSTEP ? NSTEP : l; }

static void range(uint32_t li, uint32_t *lo, uint32_t *hi)   /* the pitches the lane uses */
{
    uint32_t s, a = 127u, b = 0u;
    for (s = 0; s < lane_len(li); s++) {
        const disp_t *d = &disp[li][s];
        if (d->kind == K_NONE) continue;
        if (d->written <= 127u) { if (d->written < a) a = d->written; if (d->written > b) b = d->written; }
        if (d->played <= 127u) { if (d->played < a) a = d->played; if (d->played > b) b = d->played; }
    }
    if (a > b) { a = 48u; b = 60u; }
    *lo = a; *hi = b;
}

/* bars: x, the strip's top y, height h, the cells' width cw; lo..hi the pitches shown */
static void bars(uint32_t li, int32_t x, int32_t y, int32_t h, int32_t cw, uint32_t lo, uint32_t hi, int marks)
{
    uint32_t s, span = hi - lo + 1u;
    int32_t base = y + h - 1;
    for (s = 0; s < NSTEP; s++) {
        const disp_t *d = &disp[li][s];
        int32_t cx = x + (int32_t)s * cw, w = cw - 2, hw, hp;
        if (s >= lane_len(li)) { box(cx + w / 2, base - 1, 1, 1, C2); continue; }
        if (s % 4u == 0u) box(cx - 1, y, 1, h, C2);
        hw = d->written <= 127u ? 3 + (int32_t)((d->written - lo) * (uint32_t)(h - 4) / span) : 0;
        hp = d->played <= 127u ? 3 + (int32_t)((d->played - lo) * (uint32_t)(h - 4) / span) : 0;
        switch (d->kind) {
        case K_WRITTEN: box(cx, base - hp, w, hp, C0); break;
        case K_CHANGED:
            box(cx, base - hp, w, hp, C0);
            box(cx + 1, base - hw, w - 2, 2, hw <= hp ? C3 : C1);   /* a notch where it was written */
            break;
        case K_DROPPED: frame(cx, base - hw, w, hw, C1); break;
        case K_ADDED: box(cx + w / 4, base - hp, w - w / 2, hp, C0); break;
        default: box(cx + w / 2, base - 1, 1, 1, C1); break;
        }
        if (marks && running && pos[li] == s) box(cx, base + 2, w, 2, C0);
    }
}

static const char *by_name(uint32_t t) { return t < M_NTYPES && t ? MODS[t].abbr : ""; }

static void now_line(uint32_t li, int32_t xr, int32_t y, uint16_t c)   /* "C-3 > D#3 TRN" for the step playing */
{
    char b[24], n1[4], n2[4], *p = b;
    const disp_t *d = &disp[li][pos[li] % NSTEP];
    b[0] = 0;
    if (!running || d->kind == K_NONE) { say_r(xr, y, "---", c); return; }
    if (d->kind == K_ADDED) { p = cat(p, "+ "); p = cat(p, note_name(d->played, n2)); }
    else if (d->kind == K_DROPPED) { p = cat(p, note_name(d->written, n1)); p = cat(p, " X"); }
    else {
        p = cat(p, note_name(d->written, n1));
        if (d->kind == K_CHANGED) { p = cat(p, " > "); p = cat(p, note_name(d->played, n2)); }
    }
    if (d->by) { p = cat(p, " "); cat(p, by_name(d->by)); }
    say_r(xr, y, b, c);
}

static int32_t chain(int32_t x, int32_t y, uint32_t li, int32_t lit)   /* [EUC]>[MUT]>... returns the end x */
{
    uint32_t k;
    const lane_t *L = &lanes[li];
    for (k = 0; k < L->n && k < MAXCHAIN; k++) {
        const char *a = MODS[pool[L->chain[k] % POOL].type % M_NTYPES].abbr;
        int32_t w = width(a) + 4;
        if (x + w > 236) { say(x, y + 2, "..", C1); return x + 12; }
        if ((int32_t)k == lit) { box(x, y, w, 11, C0); say(x + 2, y + 2, a, C3); }
        else { frame(x, y, w, 11, C1); say(x + 2, y + 2, a, C0); }
        x += w;
        if (k + 1u < L->n) { say(x + 1, y + 2, ">", C1); x += 8; }
    }
    return x;
}

static void lane_tags(char *b, uint32_t li)             /* "VOICE L16 /2 MUTE" */
{
    const lane_t *L = &lanes[li];
    char *p = cat(b, L->dest == DEST_VOICE ? "VOICE" : "OFF");
    p = cat(p, " L");
    p = num(p, lane_len(li), 0);
    if (L->div > 1u) { p = cat(p, " /"); p = num(p, L->div, 0); }
    if (L->mute) cat(p, " MUTE");
}

/* ---- SEQ: the lanes ---- */
static void paint_seq(void)
{
    static const char *const F[] = {"SEL", "OPEN", "FX", "ADD", "GLO", "SET", "PLAY", "RUN"};
    uint32_t first = sel_lane / 4u * 4u, i;
    header("LANES");
    for (i = 0; i < 4u; i++) {
        uint32_t li = first + i, lo, hi;
        int32_t y = 15 + (int32_t)i * 53, x;
        char b[24];
        if (li == sel_lane) box(0, y - 1, 3, 51, C0);
        num(b, li + 1u, 0);
        say(6, y + 2, b, li == sel_lane ? C0 : C1);
        if (!lanes[li].n) {
            say(22, y + 2, "EMPTY   FX ADDS A MODULE", C1);
            continue;
        }
        x = chain(22, y, li, -1);
        lane_tags(b, li);
        if (x + 6 + width(b) <= 236) say(x + 6, y + 2, b, C1);
        range(li, &lo, &hi);
        bars(li, 6, y + 13, 24, 14, lo, hi, 1);
        now_line(li, 236, y + 42, li == sel_lane ? C0 : C1);
        if (li == sel_lane) say(6, y + 42, "K LEN DIV OUT MUTE", C1);
    }
    footer(F, 8);
}

/* ---- LANE: one lane, in the chosen view ---- */
static void step_info(uint32_t li, int32_t y)          /* the cursor's step, as written */
{
    mod_t *m = lane_steps(li);
    char b[40], n1[4], *p = b;
    p = cat(p, "STEP ");
    p = num(p, cursor + 1u, 2);
    if (m) {
        p = cat(p, "  ");
        p = cat(p, note_name(m->st[cursor], n1));
        if (m->st[cursor] <= 127u) {
            p = cat(p, " VEL ");
            p = num(p, m->st[16u + cursor], 3);
            p = cat(p, " GATE ");
            num(p, m->st[32u + cursor], 2);
        }
    } else {
        cat(p, "  NO STEPS MODULE");
    }
    say(4, y, b, C0);
}

static void view_list(uint32_t li)
{
    uint32_t s;
    say(4, 15, "ST  WROTE  PLAYED  BY", C1);
    box(4, 24, 232, 1, C2);
    for (s = 0; s < NSTEP; s++) {
        const disp_t *d = &disp[li][s];
        int32_t y = 27 + (int32_t)s * 11;
        int play = running && pos[li] == s;
        uint16_t fg = play ? C3 : C0, dim = play ? C3 : C1;
        char b[4], n1[4];
        if (s >= lane_len(li)) { num(b, s + 1u, 2); say(10, y, b, C2); continue; }
        if (play) box(0, y - 2, 240, 11, C0);
        if (s == cursor) say(0, y, ">", play ? C3 : C0);
        num(b, s + 1u, 2);
        say(10, y, b, dim);
        if (d->kind == K_NONE) { say(34, y, "---", dim); say(76, y, "---", dim); continue; }
        say(34, y, d->kind == K_ADDED ? "---" : note_name(d->written, n1), d->kind == K_ADDED ? dim : fg);
        if (d->kind == K_DROPPED) say(76, y, "XXX", dim);
        else {
            say(76, y, note_name(d->played, n1), fg);
            if (d->kind == K_CHANGED) say(62, y, ">", fg);
            if (d->kind == K_ADDED) say(62, y, "+", fg);
        }
        if (d->by) say(124, y, MODS[d->by % M_NTYPES].name, d->kind == K_DROPPED ? dim : fg);
    }
}

static void view_grid(uint32_t li)
{
    uint32_t s;
    for (s = 0; s < NSTEP; s++) {
        const disp_t *d = &disp[li][s];
        int32_t x = 4 + (int32_t)(s % 4u) * 58, y = 15 + (int32_t)(s / 4u) * 48;
        char b[4], n1[4];
        if (s >= lane_len(li)) { frame(x, y, 54, 44, C2); continue; }
        frame(x, y, 54, 44, running && pos[li] == s ? C0 : C2);
        if (running && pos[li] == s) frame(x + 1, y + 1, 52, 42, C0);
        if (s == cursor) box(x + 3, y + 40, 48, 2, C1);
        num(b, s + 1u, 2);
        say(x + 3, y + 3, b, C1);
        switch (d->kind) {
        case K_WRITTEN: say(x + 18, y + 19, note_name(d->written, n1), C0); break;
        case K_CHANGED:
            say(x + 18, y + 14, note_name(d->written, n1), C1);
            box(x + 3, y + 25, 48, 11, C0);
            say(x + 18, y + 27, note_name(d->played, n1), C3);
            say_r(x + 51, y + 3, by_name(d->by), C1);
            break;
        case K_DROPPED:
            say(x + 18, y + 19, note_name(d->written, n1), C1);
            box(x + 16, y + 22, 21, 1, C1);
            say_r(x + 51, y + 3, "X", C1);
            break;
        case K_ADDED:
            say_r(x + 51, y + 3, "+", C0);
            box(x + 3, y + 25, 48, 11, C0);
            say(x + 18, y + 27, note_name(d->played, n1), C3);
            break;
        default: say(x + 18, y + 19, "---", C2); break;
        }
    }
}

static void view_bars(uint32_t li)
{
    uint32_t lo, hi, s, p;
    range(li, &lo, &hi);
    if (lo > 2u) lo -= 2u; else lo = 0;
    if (hi - lo < 12u) hi = lo + 12u;
    for (p = (lo + 11u) / 12u * 12u; p <= hi; p += 12u) {   /* a line at every C */
        int32_t yy = 196 - (int32_t)((p - lo) * 166u / (hi - lo + 1u)) - 3;
        char n1[4];
        int32_t xx;
        say(2, yy - 3, note_name(p, n1), C1);
        for (xx = 22; xx < 236; xx += 4) box(xx, yy, 2, 1, C2);
    }
    bars(li, 24, 26, 171, 13, lo, hi, 0);
    for (s = 0; s < NSTEP; s++) {
        char b[2] = {(char)(s < 10u ? '0' + s : 'A' + s - 10u), 0};
        int32_t x = 24 + (int32_t)s * 13;
        say(x + 3, 200, b, running && pos[li] == s ? C0 : C1);
        if (running && pos[li] == s) box(x, 208, 11, 2, C0);
        if (s == cursor) frame(x - 1, 198, 13, 12, C1);
    }
}

static void view_roll(uint32_t li)
{
    uint32_t lo, hi, s;
    int32_t top = 15, rh = 11, rows = 17, r;
    range(li, &lo, &hi);
    lo = (lo + hi) / 2u > 8u ? (lo + hi) / 2u - 8u : 0u;
    if (lo > 111u) lo = 111u;
    for (r = 0; r < rows; r++) {                        /* the keyboard, the high notes on top */
        uint32_t p = lo + (uint32_t)(rows - 1 - r), black = (0x54Au >> (p % 12u)) & 1u;
        int32_t y = top + r * rh;
        char n1[4];
        box(4, y, 16, rh - 1, black ? C0 : C3);
        frame(4, y, 16, rh, C1);
        if (p % 12u == 0u) say(22, y + 2, note_name(p, n1), C1);
        if (black) box(46, y, 190, rh, C2);
    }
    for (s = 0; s < NSTEP; s++) {
        const disp_t *d = &disp[li][s];
        int32_t x = 46 + (int32_t)s * 12;
        int32_t yw = d->written <= 127u ? top + (int32_t)(lo + 16u - d->written) * rh : -100;
        int32_t yp = d->played <= 127u ? top + (int32_t)(lo + 16u - d->played) * rh : -100;
        if (s % 4u == 0u) box(x, top, 1, rows * rh, C1);
        if (s >= lane_len(li)) continue;
        if (d->written <= 127u && (d->written < lo || d->written > lo + 16u)) yw = -100;
        if (d->played <= 127u && (d->played < lo || d->played > lo + 16u)) yp = -100;
        switch (d->kind) {
        case K_WRITTEN: if (yp >= 0) box(x + 1, yp + 1, 10, rh - 2, C0); break;
        case K_CHANGED:
            if (yw >= 0) frame(x + 1, yw + 1, 10, rh - 2, C1);
            if (yw >= 0 && yp >= 0) { int32_t a = yw < yp ? yw : yp, b = yw < yp ? yp : yw; box(x + 6, a + rh / 2, 1, b - a, C1); }
            if (yp >= 0) box(x + 1, yp + 1, 10, rh - 2, C0);
            break;
        case K_DROPPED: if (yw >= 0) frame(x + 1, yw + 1, 10, rh - 2, C1); break;
        case K_ADDED: if (yp >= 0) box(x + 3, yp + 2, 6, rh - 4, C0); break;
        default: break;
        }
        if (running && pos[li] == s) box(x + 1, top + rows * rh + 1, 10, 2, C0);
        if (s == cursor) box(x + 1, top + rows * rh + 4, 10, 1, C1);
    }
}

static void paint_lane(void)
{
    static const char *const F[] = {"SEL", "EDIT", "ALGO", "VIEW", "REC", "KEYS", "ARP", "CLEAR"};
    char t[24], *p = t;
    p = cat(p, "LANE ");
    p = num(p, sel_lane + 1u, 0);
    p = cat(p, " ");
    cat(p, set.view == VIEW_LIST ? "LIST" : set.view == VIEW_GRID ? "GRID" : set.view == VIEW_BARS ? "BARS" : "ROLL");
    header(t);
    switch (set.view) {
    case VIEW_LIST: view_list(sel_lane); break;
    case VIEW_GRID: view_grid(sel_lane); break;
    case VIEW_ROLL: view_roll(sel_lane); break;
    default: view_bars(sel_lane); break;
    }
    box(4, 212, 232, 1, C2);
    step_info(sel_lane, 217);
    footer(F, 8);
}

/* ---- EDIT: one module ---- */
static void paint_edit(void)
{
    static const char *const F[] = {"ALGO", "TYPE", "FX", "ADD", "FX+SEL", "DEL"};
    const lane_t *L = &lanes[sel_lane];
    char t[24], *p = t;
    p = cat(p, "LANE ");
    p = num(p, sel_lane + 1u, 0);
    cat(p, " EDIT");
    header(t);
    if (!L->n) {
        say(4, 20, "THIS LANE IS EMPTY.", C0);
        say(4, 32, "FX ADDS A MODULE.", C1);
        footer(F, 4);
        return;
    }
    if (sel_mod >= L->n) sel_mod = L->n - 1u;
    chain(4, 15, sel_lane, (int32_t)sel_mod);
    {
        mod_t *m = &pool[L->chain[sel_mod] % POOL];
        const mod_info_t *mi = &MODS[m->type % M_NTYPES];
        uint32_t pages = (mi->np + 3u) / 4u, r, lo, hi;
        char b[16];
        say(4, 31, mi->name, C0);
        if (pages > 1u) {
            p = cat(b, "PAGE ");
            p = num(p, mod_page + 1u, 0);
            p = cat(p, "/");
            num(p, pages, 0);
            say_r(236, 31, b, C1);
        }
        for (r = 0; r < 4u; r++) {
            uint32_t i = mod_page * 4u + r;
            int32_t y = 43 + (int32_t)r * 11, v, w;
            char k[3] = {'K', (char)('1' + r), 0};
            if (i >= mi->np) continue;
            v = mod_get(m, i);
            say(4, y, k, C1);
            say(22, y, mi->p[i].name, C0);
            say(76, y, fmt_value(mi, i, v, b), C0);
            w = (v - mi->p[i].lo) * 118 / (mi->p[i].hi - mi->p[i].lo > 0 ? mi->p[i].hi - mi->p[i].lo : 1);
            box(118, y, 118, 7, C2);
            box(118, y, w, 7, C0);
        }
        if (!mi->np) say(4, 43, "NO KNOBS: SEL OPENS ITS STEPS", C1);
        say(4, 90, mi->about, C1);
        box(4, 101, 232, 1, C2);
        range(sel_lane, &lo, &hi);
        bars(sel_lane, 8, 108, 64, 14, lo, hi, 1);
        now_line(sel_lane, 236, 184, C0);
        say(4, 184, "NOW", C1);
        p = cat(b, "POOL ");
        p = num(p, pool_used(), 0);
        p = cat(p, "/");
        num(p, POOL, 0);
        say(4, 200, b, C1);
    }
    footer(F, 6);
}

/* ---- INSERT: a module to add ---- */
static void paint_insert(void)
{
    static const char *const F[] = {"SEL", "ADD", "FX", "BACK"};
    uint32_t t;
    const lane_t *L = &lanes[sel_lane];
    char h[32], *p = h;
    p = cat(p, "ADD TO LANE ");
    p = num(p, sel_lane + 1u, 0);
    if (L->n && scr == S_INSERT && back_to == S_EDIT && sel_mod < L->n) {
        p = cat(p, " AFTER ");
        cat(p, MODS[pool[L->chain[sel_mod] % POOL].type % M_NTYPES].abbr);
    }
    header(h);
    say(4, 16, "SOURCES", C1);
    say(124, 16, "SHAPERS", C1);
    {
        int32_t ys = 28, yh = 28;
        for (t = 1; t < M_NTYPES; t++) {
            int32_t x = MODS[t].source ? 4 : 124, *y = MODS[t].source ? &ys : &yh, w = 110;
            if (t == ins_type) { box(x, *y - 2, w, 11, C0); say(x + 3, *y, MODS[t].name, C3); }
            else { frame(x, *y - 2, w, 11, C2); say(x + 3, *y, MODS[t].name, C0); }
            *y += 14;
        }
    }
    box(4, 150, 232, 1, C2);
    say(4, 158, MODS[ins_type].name, C0);
    say(4, 170, MODS[ins_type].about, C1);
    {
        char b[24];
        p = cat(b, "POOL ");
        p = num(p, pool_used(), 0);
        p = cat(p, "/");
        p = num(p, POOL, 0);
        p = cat(p, "  CHAIN ");
        p = num(p, L->n, 0);
        p = cat(p, "/");
        num(p, MAXCHAIN, 0);
        say(4, 200, b, C1);
    }
    footer(F, 4);
}

/* ---- SET: tempo, clock, view, swing ---- */
static void paint_set(void)
{
    static const char *const F[] = {"GLO", "BACK", "SAVE", "SAVE SET"};
    static const char *const VIEWS[VIEW_N] = {"LIST", "GRID", "BARS", "ROLL"};
    static const char *const NAMES[4] = {"TEMPO", "CLOCK", "VIEW", "SWING"};
    uint32_t r;
    header("SETTINGS");
    for (r = 0; r < 4u; r++) {
        int32_t y = 22 + (int32_t)r * 16, frac = 0;
        char k[3] = {'K', (char)('1' + r), 0}, b[12];
        say(4, y, k, C1);
        say(22, y, NAMES[r], C0);
        switch (r) {
        case 0: num(b, set.tempo, 0); frac = ((int32_t)set.tempo - 40) * 124 / 200; break;
        case 1: cat(b, set.clock ? "USB" : "INT"); frac = set.clock ? 124 : 0; break;
        case 2: cat(b, VIEWS[set.view % VIEW_N]); frac = (int32_t)set.view * 124 / 3; break;
        default: { char *p = num(b, set.swing, 0); cat(p, "%"); frac = (int32_t)set.swing * 124 / 50; break; }
        }
        say(76, y, b, C0);
        box(112, y, 124, 7, C2);
        box(112, y, frac, 7, C0);
    }
    box(4, 92, 232, 1, C2);
    say(4, 100, "CLOCK USB: FOLLOWS MIDI CLOCK,", C1);
    say(4, 110, "START AND STOP FROM THE COMPUTER.", C1);
    say(4, 124, "VIEW: HOW THE LANE SCREEN SHOWS", C1);
    say(4, 134, "THE NOTES (ALGO TURNS IT THERE).", C1);
    footer(F, 4);
}

/* ---- VOICE: the synth's pages ---- */
static void paint_voice(void)
{
    static const char *const F[] = {"SELECT", "PAGE", "ENV", "BACK"};
    static const char *const TAB[NPAGE] = {"OSC", "PLS", "FLT", "ENV", "MOD"};
    uint32_t r, pg, c, n = 0;
    int32_t x = 4;
    char t[24];
    cat(cat(t, "VOICE "), PAGE_NAME[voice_page]);
    header(t);
    for (c = 0; c < NPAGE; c++) {
        if (c == voice_page) box(x - 2, 15, width(TAB[c]) + 4, 11, C0);
        say(x, 17, TAB[c], c == voice_page ? C3 : C1);
        x += width(TAB[c]) + 10;
    }
    box(4, 30, 232, 1, C2);
    for (r = 0; r < 4u; r++) {
        uint32_t i = voice_page * 4u + r;
        int32_t y = 38 + (int32_t)r * 13;
        char v[8], k[2] = {(char)('1' + r), 0};
        say(4, y, k, C1);
        say(16, y, PARAM_NAME[i], C0);
        if (i == P_SUBOCT) cat(v, P[i] >= 64u ? " -2" : " -1");
        else if (i == P_VCA) cat(v, P[i] >= 64u ? "GAT" : "ENV");
        else num(v, P[i], 3);
        say(86, y, v, C0);
        if (i != P_SUBOCT && i != P_VCA) {
            box(110, y, 126, 7, C2);
            box(110, y, (int32_t)P[i] * 63 / 127 * 2, 7, C0);
        }
    }
    box(4, 90, 232, 1, C2);
    for (pg = 0; pg < NPAGE; pg++) {                    /* the other pages: four small bars each */
        int32_t y;
        if (pg == voice_page) continue;
        y = 98 + (int32_t)n++ * 12;
        say(4, y, TAB[pg], C1);
        for (r = 0; r < 4u; r++) {
            uint32_t i = pg * 4u + r;
            int32_t xb = 34 + (int32_t)r * 51;
            if (i == P_SUBOCT || i == P_VCA) {
                say(xb, y, i == P_SUBOCT ? (P[i] >= 64u ? "-2" : "-1") : (P[i] >= 64u ? "GAT" : "ENV"), C1);
            } else {
                box(xb, y + 1, 44, 5, C2);
                box(xb, y + 1, (int32_t)P[i] * 22 / 127 * 2, 5, C1);
            }
        }
    }
    box(4, 146, 232, 1, C2);
    {
        char n1[4];
        say(4, 154, "NOTE", C1);
        say(34, 154, played ? note_name(now_note, n1) : "---", now_gate || !played ? C0 : C1);
        say(180, 154, "GATE", C1);
        box(208, 154, 20, 7, now_gate ? C0 : C2);
    }
    footer(F, 4);
}

/* ---- HELP: every control ---- */
static void paint_help(void)
{
    static const char *const F[] = {"GLO", "LET GO: BACK"};
    static const char *const R[] = {
        "SELECT", "TURN: LANE, STEP OR MODULE", "SEL", "OPEN / ADD THE MODULE", "ALGO", "MODULE TYPE / VIEW",
        "PRESETS", "THE MODULE'S PAGE", "KNOB1-4", "THE FOUR VALUES", "SEQ", "THE LANES",
        "EDIT", "THE CHOSEN MODULE", "FX", "ADD A MODULE", "FX+SEL", "REMOVE THE MODULE",
        "ENV", "THE VOICE", "GLO", "SETTINGS (HELD: THIS)", "PLAY", "RUN / STOP",
        "REC", "THE KEYS WRITE STEPS", "ARP", "CLEAR THE STEP", "OCT-/+", "THE KEYS' OCTAVE",
        "SAVE", "SAVE THE SET",
    };
    uint32_t i;
    header("CONTROLS");
    for (i = 0; i + 1u < sizeof R / sizeof R[0]; i += 2u) {
        int32_t y = 15 + (int32_t)(i / 2u) * 13, bw = width(R[i]) + 4;
        box(4, y, bw, 10, C0);
        say(6, y + 2, R[i], C3);
        say(58, y + 2, R[i + 1u], C0);
    }
    footer(F, 2);
}

/* ---- the frame ---- */
static void paint(void)
{
    box(0, 0, 240, 240, C3);
    switch (scr) {
    case S_LANE: paint_lane(); break;
    case S_EDIT: paint_edit(); break;
    case S_INSERT: paint_insert(); break;
    case S_SET: paint_set(); break;
    case S_VOICE: paint_voice(); break;
    case S_HELP: paint_help(); break;
    default: paint_seq(); break;
    }
}

static void flush(uint32_t all)                         /* the bands that changed to the panel */
{
    uint32_t b, i;
    for (b = 0; b < 15u; b++) {
        uint32_t h = 2166136261u;
        const uint16_t *p = fb + b * 16u * 240u;
        for (i = 0; i < 16u * 240u; i++) h = (h ^ p[i]) * 16777619u;
        if (all || h != band_hash[b]) {
            band_hash[b] = h;
            H->blit(0, (int32_t)b * 16, 240, 16, p);
        }
    }
}

void ui_draw(uint32_t full)
{
    uint32_t now = H->ms();
    if (glo_held && !glo_long && now - glo_ms >= 600u) {    /* GLO held: the controls */
        glo_long = 1u;
        if (scr != S_HELP) { back_to = scr == S_SET ? back_to : scr; scr = S_HELP; }
        dirty = 1u;
    }
    if (led_play != running) { led_play = running; H->led(HB_BTN_PLAY, running ? 1u : 0u); }
    if (led_rec != rec_on) { led_rec = rec_on; H->led(HB_BTN_REC, rec_on ? 1u : 0u); }
    if (!full && !dirty && now - last_paint < (running ? 33u : 150u))
        return;
    last_paint = now;
    dirty = 0u;
    paint();
    flush(full);
}

/* ---- the panel ---- */
static void go(uint32_t s)
{
    if (s == scr) return;
    if (s == S_INSERT || s == S_SET || s == S_HELP) back_to = scr;
    scr = s;
    mod_page = 0;
    dirty = 1u;
}

static void clamp_cursor(void) { if (cursor >= lane_len(sel_lane)) cursor = lane_len(sel_lane) - 1u; }

void ui_key(uint32_t key, uint32_t vel)                 /* a note: from the keys or MIDI */
{
    mod_t *m;
    voice_key(key, vel);
    if (!vel || !rec_on) return;
    m = lane_steps(sel_lane);
    if (!m) { toast("THIS LANE HAS NO STEPS MODULE"); return; }
    if (running) {                                      /* live: into the step playing */
        uint32_t s = pos[sel_lane] % NSTEP;
        m->st[s] = (uint8_t)key;
        m->st[16u + s] = (uint8_t)(vel > 127u ? 127u : vel);
    } else {                                            /* stopped: at the cursor, then on */
        clamp_cursor();
        m->st[cursor] = (uint8_t)key;
        m->st[16u + cursor] = (uint8_t)(vel > 127u ? 127u : vel);
        cursor = (cursor + 1u) % lane_len(sel_lane);
    }
    seq_preview();
    dirty = 1u;
}

static void insert_now(void)
{
    uint32_t at = lanes[sel_lane].n;
    if (back_to == S_EDIT && lanes[sel_lane].n) at = sel_mod + 1u;
    if (seq_insert(sel_lane, at, ins_type) != 0) { toast(lanes[sel_lane].n >= MAXCHAIN ? "THE CHAIN IS FULL" : "THE POOL IS FULL"); return; }
    if (lanes[sel_lane].dest == DEST_OFF && lanes[sel_lane].n == 1u && sel_lane == 0) lanes[sel_lane].dest = DEST_VOICE;
    sel_mod = at;
    scr = S_EDIT;
    back_to = S_SEQ;
    mod_page = 0;
    dirty = 1u;
}

static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

static void knob(uint32_t k, int32_t arg)
{
    lane_t *L = &lanes[sel_lane];
    switch (scr) {
    case S_SEQ:
        if (k == 0) L->len = (uint8_t)clampi((int32_t)lane_len(sel_lane) + arg, 1, NSTEP);
        else if (k == 1) L->div = (uint8_t)clampi((int32_t)L->div + arg, 1, 8);
        else if (k == 2) L->dest = (uint8_t)clampi((int32_t)L->dest + arg, 0, DEST_N - 1);
        else L->mute = arg > 0;
        seq_preview();
        break;
    case S_LANE: {
        mod_t *m = lane_steps(sel_lane);
        if (!m) { toast("THIS LANE HAS NO STEPS MODULE"); break; }
        clamp_cursor();
        if (k == 0) m->st[cursor] = (uint8_t)clampi(m->st[cursor] > 127u ? 48 : (int32_t)m->st[cursor] + arg, 0, 127);
        else if (k == 1) m->st[16u + cursor] = (uint8_t)clampi((int32_t)m->st[16u + cursor] + arg, 1, 127);
        else if (k == 2) m->st[32u + cursor] = (uint8_t)clampi((int32_t)m->st[32u + cursor] + arg, 1, 16);
        else m->st[cursor] = arg > 0 ? (m->st[cursor] > 127u ? 48u : m->st[cursor]) : REST;
        seq_preview();
        break;
    }
    case S_EDIT:
        if (L->n && sel_mod < L->n) {
            mod_t *m = &pool[L->chain[sel_mod] % POOL];
            uint32_t i = mod_page * 4u + k;
            mod_set(m, i, mod_get(m, i) + arg);
            seq_preview();
        }
        break;
    case S_SET:
        if (k == 0) set.tempo = (uint8_t)clampi((int32_t)set.tempo + arg, 40, 240);
        else if (k == 1) set.clock = arg > 0;
        else if (k == 2) set.view = (uint8_t)clampi((int32_t)set.view + arg, 0, VIEW_N - 1);
        else set.swing = (uint8_t)clampi((int32_t)set.swing + arg, 0, 50);
        break;
    case S_VOICE: {
        uint32_t i = voice_page * 4u + k;
        P[i] = (uint8_t)clampi((int32_t)P[i] + arg, 0, 127);
        break;
    }
    default: break;
    }
    dirty = 1u;
}

static void encoder(uint32_t id, int32_t arg)
{
    const lane_t *L = &lanes[sel_lane];
    if (id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4) { knob(id - HB_ENC_KNOB1, arg); return; }
    if (id == HB_ENC_SELECT) {
        switch (scr) {
        case S_SEQ: sel_lane = (uint32_t)clampi((int32_t)sel_lane + arg, 0, NLANE - 1); sel_mod = 0; break;
        case S_LANE: cursor = (uint32_t)(((int32_t)cursor + arg % 16 + 16) % (int32_t)lane_len(sel_lane)); break;
        case S_EDIT: if (L->n) sel_mod = (uint32_t)clampi((int32_t)sel_mod + arg, 0, (int32_t)L->n - 1); mod_page = 0; break;
        case S_INSERT: ins_type = (uint32_t)(((int32_t)ins_type - 1 + arg % (M_NTYPES - 1) + (M_NTYPES - 1)) % (M_NTYPES - 1) + 1); break;
        case S_VOICE: voice_page = (uint32_t)(((int32_t)voice_page + arg % (int32_t)NPAGE + (int32_t)NPAGE) % (int32_t)NPAGE); break;
        default: break;
        }
    } else if (id == HB_ENC_ALGORITHM) {
        if (scr == S_EDIT && L->n && sel_mod < L->n) {
            uint32_t t = pool[L->chain[sel_mod] % POOL].type;
            t = (uint32_t)(((int32_t)t - 1 + arg % (M_NTYPES - 1) + (M_NTYPES - 1)) % (M_NTYPES - 1) + 1);
            seq_set_type(sel_lane, sel_mod, t);
            mod_page = 0;
        } else if (scr == S_LANE) {
            set.view = (uint8_t)(((int32_t)set.view + arg % VIEW_N + VIEW_N) % VIEW_N);
        }
    } else if (id == HB_ENC_PRESETS && scr == S_EDIT && L->n && sel_mod < L->n) {
        uint32_t pages = (MODS[pool[L->chain[sel_mod] % POOL].type % M_NTYPES].np + 3u) / 4u;
        if (pages) mod_page = (uint32_t)clampi((int32_t)mod_page + arg, 0, (int32_t)pages - 1);
    }
    dirty = 1u;
}

static void button(uint32_t id, int down)
{
    if (!down) {
        if (id == HB_BTN_FX && fx_held) {
            fx_held = 0;
            if (!fx_used) {
                if (scr == S_INSERT) { scr = back_to; dirty = 1u; }
                else go(S_INSERT);
            }
        } else if (id == HB_BTN_GLO && glo_held) {
            glo_held = 0;
            if (glo_long) { if (scr == S_HELP) { scr = back_to; dirty = 1u; } }
            else if (scr == S_SET) { scr = back_to; dirty = 1u; }
            else go(S_SET);
        }
        return;
    }
    switch (id) {
    case HB_BTN_OCT_DOWN: if (octave > -3) octave--; break;
    case HB_BTN_OCT_UP: if (octave < 3) octave++; break;
    case HB_BTN_PLAY: if (running) seq_stop(); else seq_play(); break;
    case HB_BTN_REC: rec_on = !rec_on; break;
    case HB_BTN_SEQ: scr = S_SEQ; break;
    case HB_BTN_EDIT: scr = S_EDIT; mod_page = 0; break;
    case HB_BTN_ENV: scr = scr == S_VOICE ? S_SEQ : S_VOICE; break;
    case HB_BTN_LFO: toast("MOD ROUTES: MILESTONE 5"); break;
    case HB_BTN_GLO: glo_held = 1u; glo_long = 0; glo_ms = H->ms(); break;
    case HB_BTN_FX: fx_held = 1u; fx_used = 0; break;
    case HB_BTN_SAVE: toast(seq_save() == 0 ? "SAVED" : "COULD NOT SAVE"); break;
    case HB_BTN_ARP:
        if (scr == S_LANE) {
            mod_t *m = lane_steps(sel_lane);
            if (m) { clamp_cursor(); m->st[cursor] = REST; seq_preview(); }
        }
        break;
    case HB_BTN_SEL:
        if (fx_held) {                                  /* FX + SEL: remove the chosen module */
            fx_used = 1u;
            if (scr == S_EDIT && lanes[sel_lane].n) {
                seq_remove(sel_lane, sel_mod);
                if (sel_mod && sel_mod >= lanes[sel_lane].n) sel_mod--;
                toast("REMOVED");
            } else {
                toast("OPEN EDIT TO REMOVE A MODULE");
            }
            break;
        }
        switch (scr) {
        case S_SEQ: scr = S_LANE; clamp_cursor(); break;
        case S_LANE: scr = S_EDIT; mod_page = 0; break;
        case S_EDIT: scr = S_LANE; clamp_cursor(); break;
        case S_INSERT: insert_now(); break;
        default: break;
        }
        break;
    default: break;
    }
    dirty = 1u;
}

void ui_event(uint32_t ev, int32_t arg)
{
    uint32_t id = HB_EV_ID(ev);
    switch (HB_EV_KIND(ev)) {
    case HB_EV_ENC: encoder(id, arg); break;
    case HB_EV_BTN_DOWN: button(id, 1); break;
    case HB_EV_BTN_UP: button(id, 0); break;
    case HB_EV_KEY_DOWN:
        if (id < 27u) {
            int32_t n = 53 + (int32_t)id + 12 * octave;    /* key 0 = F3 */
            key_note[id] = (uint8_t)clampi(n, 0, 127);
            ui_key(key_note[id], arg > 0 ? (uint32_t)arg : 100u);
        }
        break;
    case HB_EV_KEY_UP:
        if (id < 27u) ui_key(key_note[id], 0);
        break;
    default: break;
    }
}

void ui_init(void)
{
    scr = S_SEQ;
    sel_lane = cursor = sel_mod = mod_page = 0;
    dirty = 1u;
    led_play = led_rec = 2u;
}
