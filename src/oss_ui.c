/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's screens and panel, design 2. All of the screen is ours (HB_F_SCREEN), and all keys and buttons
 * (HB_F_PANEL; HOME held still opens fm1-dock's picker).
 *
 * The rules: every button is a page, pressed again it turns to its next page; the 4 knobs always turn the 4 values
 * drawn in a row in their order; SEL goes one level deeper and back; GLO held is FUNC, the second job of everything.
 *
 *   SEQ     TRACKS: every track as a sentence and its notes; the knobs: the chosen track's main knobs
 *           again: TRACK SET (steps, divider, output, mute)
 *   EDIT    a TRACK: its RHYTHM, PITCH and FX stacks; SELECT picks a module or a link, ALGO its type, the knobs its
 *           values; again: its next page (an FX's last page is WHEN)
 *   SEL     DEEP: what the chosen module or link does, and how
 *   ARP     NOTES: the track's steps in the chosen view (LIST, GRID, BARS, ROLL); again: the next view
 *   ENV     the VOICE's pages
 *   LFO     MODULATION: the 8 modulators, live; again: every ROUTE. Held, with a knob turned anywhere: the modulator
 *           shown goes to that knob, as deep as it's turned. A modulated knob's name is inverted, and a bar under it
 *           shows where it plays now (the tick: where it's set)
 *   GLO     SETTINGS (tapped), CONTROLS (held alone); FUNC (held with another control)
 *
 * A step's note: solid = as written; the written note dim and the played one solid = changed; an outline = dropped;
 * small = added. Each frame is painted whole into fb (RGB565, byte-swapped as the panel takes it); only the
 * 16-pixel bands whose content changed go to the panel. */
#include "oss.h"
#include "oss_font.h"

#define SWAP565(r, g, b) ((uint16_t)(HB_RGB(r, g, b) >> 8 | HB_RGB(r, g, b) << 8))
/* the palette: four greens, as the first handheld had them (change it here) */
#define C0 SWAP565(0x0F, 0x38, 0x0F)                    /* darkest: text, bars */
#define C1 SWAP565(0x30, 0x62, 0x30)                    /* dark: quiet text */
#define C2 SWAP565(0x8B, 0xAC, 0x0F)                    /* light: rules, empty */
#define C3 SWAP565(0x9B, 0xBC, 0x0F)                    /* lightest: the ground */

enum { S_TRACKS, S_TRACKSET, S_TRACK, S_DEEP, S_NOTES, S_SET, S_VOICE, S_HELP, S_MOD, S_MODDEEP };
static uint32_t scr = S_TRACKS, back_to = S_TRACKS;
static uint32_t sel, item, page, cursor, zoom, voice_page, set_page, rec_on;
static int32_t octave;
static uint8_t key_note[27];
static uint32_t glo_held, glo_used, glo_long, glo_ms, arp_fill, cursor_ms;
static uint32_t lfo_held, lfo_used, mod_sel, mod_page, route_sel, step_grp;
static int16_t scope[NMOD][128];                        /* what each modulator played, the last 7 seconds */
static uint32_t scope_n, scope_ms;
static char toast_msg[48];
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

static int32_t glyphs_at(int32_t x, int32_t y, const char *s, uint16_t fg, int32_t k, int32_t adv)   /* 5 x 7 at k x k */
{
    for (; *s; s++, x += adv) {
        char ch = *s;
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
static int32_t width(const char *s) { int32_t n = 0; while (*s++) n++; return n ? n * 6 - 1 : 0; }
static void say_r(int32_t xr, int32_t y, const char *s, uint16_t fg) { say(xr - width(s), y, s, fg); }

static char *cat(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *num(char *d, uint32_t v, uint32_t digits)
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
    if (fill_on) p = cat(p, "FILL ");
    if (octave) { p = cat(p, octave > 0 ? "OCT +" : "OCT -"); p = num(p, (uint32_t)(octave > 0 ? octave : -octave), 0); p = cat(p, " "); }
    cat(p, running ? "PLAY" : "STOP");
    say_r(236, 2, r, C3);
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

static uint16_t knob_dest(uint32_t k);

/* the four knobs' values, in a row, in their order: a name above, the value big. A long value may use the
 * empty columns after it; if it can't fit big, it's drawn small, never cut and never into its neighbour.
 * A modulated knob: its name inverted, and under the value a bar: the tick where it's set, the block where it plays. */
static void knob_row(int32_t y, const char *const *names, const char *const *values)
{
    uint32_t i, j;
    for (i = 0; i < 4u; i++) box(4 + (int32_t)i * 59, y, 55, 1, C2);   /* (y + 31: the modulated knobs' bars) */
    for (i = 0; i < 4u; i++) {
        int32_t x = 4 + (int32_t)i * 59, room = 55, n = 0, lo, hi;
        const char *v = values[i];
        uint16_t d;
        if (!names[i] || !names[i][0]) continue;
        for (j = i + 1u; j < 4u && (!names[j] || !names[j][0]); j++) room += 59;
        while (v[n]) n++;
        d = knob_dest(i);
        if (d && dest_routes(d) && dest_range(d, &lo, &hi) && hi > lo) {
            int32_t sx = x + (dest_set(d) - lo) * 54 / (hi - lo), lx = x + (dest_live(d) - lo) * 54 / (hi - lo);
            box(x - 1, y + 3, width(names[i]) + 2, 9, C1);
            say(x, y + 4, names[i], C3);
            for (j = 0; j < 55u; j += 2u) box(x + (int32_t)j, y + 31, 1, 1, C1);   /* its whole range, dotted */
            box(sx < lx ? sx : lx, y + 30, (sx < lx ? lx - sx : sx - lx) + 1, 3, C1);   /* how far the routes take it */
            box(sx, y + 29, 1, 5, C1);                  /* where it's set */
            box(lx - 1, y + 29, 3, 5, C0);              /* where it plays */
        } else say(x, y + 4, names[i], C1);
        if (n * 12 - 2 <= room) glyphs(x, y + 14, v, C0, 2);
        else if (n * 11 - 1 <= room) glyphs_at(x, y + 14, v, C0, 2, 11);    /* (a pixel closer) */
        else {
            char cut[16];
            int32_t m = (room + 1) / 6;
            for (j = 0; j < 15u && (int32_t)j < m && v[j]; j++) cut[j] = v[j];
            cut[j] = 0;
            say(x, y + 18, cut, C0);
        }
    }
}

static void pagedots(int32_t y, uint32_t n, uint32_t cur)
{
    uint32_t i;
    int32_t x = 236 - (int32_t)n * 8;
    if (n < 2u) return;
    for (i = 0; i < n; i++) { if (i == cur) box(x + (int32_t)i * 8, y, 6, 6, C0); else frame(x + (int32_t)i * 8, y, 6, 6, C1); }
}

/* ---- the track's parts ---- */
static uint32_t ntr(void) { return set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks; }
static const char *by_name(uint32_t by) { return by ? slot_info(by >> 4, by & 15u)->name : ""; }

typedef struct { uint8_t kind, idx, link, add; } item_t;   /* a module, the link before it, or "+" */

static uint32_t items_of(uint32_t t, item_t *it)
{
    uint32_t kind, n = 0, i;
    for (kind = 0; kind < 3u; kind++) {
        uint32_t used = stack_used(t, kind);
        for (i = 0; i < used; i++) {
            if (i && kind != KIND_FX) { item_t l = {(uint8_t)kind, (uint8_t)i, 1, 0}; it[n++] = l; }
            { item_t m = {(uint8_t)kind, (uint8_t)i, 0, 0}; it[n++] = m; }
        }
        if (used < stack_size(kind)) { item_t a = {(uint8_t)kind, (uint8_t)used, 0, 1}; it[n++] = a; }
    }
    return n;
}

static item_t cur_item(uint32_t *n_out)
{
    item_t it[24];
    uint32_t n = items_of(sel, it);
    if (item >= n) item = n - 1u;
    if (n_out) *n_out = n;
    return it[item];
}

static const char *link_name(uint32_t kind, const slot_t *s) { return kind == KIND_RH ? RLINK_NAME[s->link % L_RN] : PLINK_NAME[s->link % L_PN]; }

static void sentence(uint32_t t, char *b, uint32_t room)   /* "EUCLID XOR RANDOM + RANDOM > CHANCE" */
{
    uint32_t kind, i;
    char tmp[96], *p = tmp;
    *p = 0;
    for (kind = 0; kind < 3u; kind++) {
        uint32_t used = stack_used(t, kind);
        for (i = 0; i < used; i++) {
            const slot_t *s = slot_of(t, kind, i);
            if (kind == KIND_PI && i == 0 && p != tmp) p = cat(p, " + ");
            if (kind == KIND_FX) p = cat(p, " > ");
            else if (i) { p = cat(p, " "); p = cat(p, link_name(kind, s)); p = cat(p, " "); }
            p = cat(p, slot_info(kind, s->type)->name);
        }
    }
    if ((uint32_t)(p - tmp) > room) { tmp[room - 2u] = '.'; tmp[room - 1u] = '.'; tmp[room] = 0; }
    cat(b, tmp);
}

/* the steps window: 16 (or zoom) steps around the playhead or the cursor */
static uint32_t win_start(uint32_t t, uint32_t span)
{
    uint32_t len = track_len(t), at = running && H->ms() - cursor_ms > 3000u ? pos[t] : cursor;
    if (t != sel && running) at = pos[t];
    if (span >= len) return 0;
    return at / span * span;
}

/* bars: one track's steps from `start`, `span` of them, in a box; height = pitch */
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

/* the step playing, in words: "7: C3 > G3 BY SHIFT", "9: D#3 DROPPED BY CHANCE", "12: F3 ADDED BY RANDOM" */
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

/* words over lines `w` letters wide; returns the y after them */
static int32_t say_wrap(int32_t x, int32_t y, const char *s, uint16_t fg, uint32_t w)
{
    while (*s) {
        char line[44];
        uint32_t n = 0, cut = 0;
        while (s[n] && n < w && n < 43u) { if (s[n] == ' ') cut = n; n++; }
        if (!s[n]) cut = n;
        else if (!cut) cut = n;
        for (n = 0; n < cut; n++) line[n] = s[n];
        line[cut] = 0;
        say(x, y, line, fg);
        y += 10;
        s += cut;
        while (*s == ' ') s++;
    }
    return y;
}

static void fmt_slot(uint32_t kind, const slot_t *s, uint32_t i, char *b) { fmt_value(slot_info(kind, s->type), i, slot_get(s, kind, i), b); }
static uint32_t main_p(uint32_t kind, const slot_t *s) { return kind == KIND_PI && s->type == P_STEPS ? 1u : 0u; }   /* its BASE */

/* ---- TRACKS ---- */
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
static void main_knobs(uint32_t t, slot_t **sl, uint32_t *kinds, uint32_t *n) { main_knobs_at(t, sl, kinds, 0, n); }   /* the first 4 modules with knobs */

static void paint_tracks(void)
{
    static const char *const F[] = {"SEQ", "TRACK SET", "EDIT", "TRACK", "ARP", "NOTES"};
    uint32_t n = ntr(), t, k, nk;
    int32_t area = 176, hrow = area / (int32_t)n;
    slot_t *sl[4];
    uint32_t kinds[4];
    char vals[4][12];
    const char *names[4] = {0, 0, 0, 0}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("TRACKS");
    for (t = 0; t < n; t++) {
        int32_t y = 13 + (int32_t)t * hrow, bh = hrow - (hrow >= 40 ? 24 : 12);
        char b[48], nm[3];
        if (t == sel) box(0, y, 3, hrow - 2, C0);
        num(nm, t + 1u, 0);
        say(6, y + 1, nm, t == sel ? C0 : C1);
        if (!tracks[t].rh[0].type) { say(16, y + 1, "EMPTY - EDIT TO BUILD IT", C1); continue; }
        sentence(t, b, 30);
        say(16, y + 1, b, t == sel ? C0 : C1);
        say_r(236, y + 1, tracks[t].dest == DEST_VOICE ? (tracks[t].mute ? "MUTE" : "VOICE") : "OFF", C1);
        if (bh < 4) bh = 4;
        bars(t, 16, y + 10, 220, bh, win_start(t, 16), 16, 1);
        if (hrow >= 40) {
            char st[20], *p = st;
            uint32_t ws = win_start(t, 16);
            p = num(p, ws + 1u, 0); p = cat(p, "-"); p = num(p, ws + 16u < track_len(t) ? ws + 16u : track_len(t), 0);
            p = cat(p, " OF "); num(p, track_len(t), 0);
            say(16, y + hrow - 11, st, C1);
            now_line(t, 236, y + hrow - 11, t == sel ? C0 : C1);
        }
    }
    main_knobs(sel, sl, kinds, &nk);
    for (k = 0; k < nk; k++) { names[k] = slot_info(kinds[k], sl[k]->type)->name; fmt_slot(kinds[k], sl[k], main_p(kinds[k], sl[k]), vals[k]); }
    knob_row(194, names, values);
    footer(F, 6);
}

/* ---- TRACK SET ---- */
static void paint_trackset(void)
{
    static const char *const F[] = {"SEQ", "TRACKS", "SELECT", "TRACK"};
    static const char *const NAMES[4] = {"STEPS", "DIVIDER", "OUTPUT", "MUTE"};
    uint32_t t;
    char vals[4][8];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("TRACK SET");
    for (t = 0; t < ntr(); t++) {
        int32_t y = 17 + (int32_t)t * 20;
        char b[40], *p = b;
        uint16_t c = t == sel ? C3 : C0;
        if (t == sel) box(2, y - 3, 236, 13, C0);
        p = num(p, t + 1u, 0); p = cat(p, "  ");
        if (track_len(t) < 100u) p = cat(p, track_len(t) < 10u ? "  " : " ");
        p = num(p, track_len(t), 0); p = cat(p, track_len(t) == 1u ? " STEP   " : " STEPS  ");
        if (tracks[t].div > 1u) { p = cat(p, "/"); p = num(p, tracks[t].div, 0); p = cat(p, "  "); } else p = cat(p, "    ");
        p = cat(p, tracks[t].dest == DEST_VOICE ? "VOICE" : "OFF  ");
        if (tracks[t].mute) cat(p, "  MUTE");
        say(6, y, b, c);
    }
    num(vals[0], track_len(sel), 0);
    num(vals[1], tracks[sel].div < 1u ? 1u : tracks[sel].div, 0);
    cat(vals[2], tracks[sel].dest == DEST_VOICE ? "VOICE" : "OFF");
    cat(vals[3], tracks[sel].mute ? "ON" : "OFF");
    knob_row(194, NAMES, values);
    footer(F, 4);
}

/* ---- TRACK: its stacks ---- */
static uint32_t item_pages(item_t c)
{
    const slot_t *s;
    uint32_t np;
    if (c.add || c.link) return 1u;
    s = slot_of(sel, c.kind, c.idx);
    np = slot_info(c.kind, s->type)->np;
    return (np ? (np + 3u) / 4u : 1u) + (c.kind == KIND_FX ? 1u : 0u);
}

static void item_title(item_t c, char *b)
{
    const slot_t *s = slot_of(sel, c.kind, c.idx);
    if (c.add) { cat(b, "ADD"); return; }
    if (c.link) { cat(cat(b, "LINK "), link_name(c.kind, s)); return; }
    cat(b, slot_info(c.kind, s->type)->name);
}

static void paint_track(void)
{
    static const char *const F[] = {"SELECT", "PICK", "ALGO", "TYPE", "FX", "ADD", "SEL", "DEEPER"};
    static const char *const KIND_LABEL[3] = {"RHYTHM", "PITCH", "FX"};
    item_t it[24];
    uint32_t n = items_of(sel, it), i, pages, row = 3u;
    item_t c;
    char t[40], b[24], vals[4][12], *p;
    const char *names[4] = {0, 0, 0, 0}, *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    int32_t x = 0, y = 0;
    if (item >= n) item = n - 1u;
    c = it[item];
    pages = item_pages(c);
    if (page >= pages) page = 0;
    p = cat(t, "TRACK ");
    p = num(p, sel + 1u, 0);
    p = cat(p, " > ");
    item_title(c, p);
    header(t);
    for (i = 0; i < n; i++) {                           /* the stacks, a row each */
        const item_t *e = &it[i];
        const slot_t *s = slot_of(sel, e->kind, e->idx);
        const char *label;
        int32_t w;
        if (e->kind != row) { row = e->kind; y = 15 + (int32_t)row * 14; x = 44; say(4, y + 2, KIND_LABEL[row], C1); }
        label = e->add ? "+" : e->link ? link_name(e->kind, s) : slot_info(e->kind, s->type)->name;
        w = width(label) + 4;
        if (e->link) {
            if (i == item) box(x, y, w, 11, C0);
            say(x + 2, y + 2, label, i == item ? C3 : C1);
        } else if (i == item) {
            box(x, y, w, 11, C0); say(x + 2, y + 2, label, C3);
        } else {
            frame(x, y, w, 11, e->add ? C2 : C1); say(x + 2, y + 2, label, e->add ? C1 : C0);
        }
        if (e->kind == KIND_FX && !e->add && s->when != W_ON) box(x + w - 3, y + 1, 2, 2, i == item ? C3 : C0);   /* a WHEN mark */
        x += w + 3;
    }
    b[0] = 0;
    item_title(c, b);
    say(4, 59, b, C0);
    pagedots(60, pages, page);
    for (i = 0; i < 4u; i++) vals[i][0] = 0;
    if (c.add) {
        say(4, 76, "ALGO OR FX ADDS A MODULE HERE", C1);
    } else if (c.link) {
        static const char *const LN[4] = {"LINK", "BOTH WAYS", "AMOUNT", ""};
        slot_t *s = slot_of(sel, c.kind, c.idx);
        cat(vals[0], link_name(c.kind, s));
        cat(vals[1], s->cross ? "ON" : "OFF");
        cat(num(vals[2], s->amount, 0), "%");
        knob_row(70, LN, values);
        say(4, 106, c.kind == KIND_RH ? "HOW THE TWO RHYTHMS COMBINE" : "HOW THE TWO PITCHES COMBINE", C1);
    } else {
        slot_t *s = slot_of(sel, c.kind, c.idx);
        const mod_info_t *mi = slot_info(c.kind, s->type);
        uint32_t mpages = mi->np ? (mi->np + 3u) / 4u : 1u;
        if (c.kind == KIND_FX && page == mpages) {     /* an FX's WHEN page */
            static const char *const WN[4] = {"WHEN", "EVERY", "CHANCE", ""};
            cat(vals[0], WHEN_NAME[s->when % W_N]);
            num(vals[1], s->every, 0);
            cat(num(vals[2], s->chance, 0), "%");
            knob_row(70, WN, values);
            say(4, 106, "WHEN IT ACTS (EVERY: NTH PASS)", C1);
        } else if (!mi->np) {
            say(4, 76, "NO KNOBS: ARP SHOWS ITS NOTES", C1);
            say(4, 106, mi->about, C1);
        } else {
            for (i = 0; i < 4u; i++) {
                uint32_t pi = page * 4u + i;
                if (pi >= mi->np) continue;
                names[i] = mi->p[pi].name;
                fmt_slot(c.kind, s, pi, vals[i]);
            }
            knob_row(70, names, values);
            say(4, 106, mi->about, C1);
        }
    }
    box(4, 115, 232, 1, C2);
    bars(sel, 8, 121, 224, 60, win_start(sel, 16), 16, 1);
    say(4, 194, running ? "NOW" : "STOPPED", C1);
    now_line(sel, 236, 194, C0);
    footer(F, 8);
}

/* ---- DEEP: what the chosen thing does ---- */
static void paint_deep(void)
{
    static const char *const F[] = {"SEL", "BACK", "GLO+FX", "REMOVE"};
    uint32_t n;
    item_t c = cur_item(&n);
    char t[48], b[24], *p;
    int32_t y = 16;
    b[0] = 0;
    item_title(c, b);
    p = cat(t, "TRACK ");
    p = num(p, sel + 1u, 0);
    p = cat(p, " > ");
    p = cat(p, b);
    cat(p, " > DEEP");
    header(t);
    if (c.link && c.kind == KIND_RH) {                  /* every link, with what it would play */
        static const char *const ABOUT[L_RN] = {"EITHER PLAYS", "ONLY WHERE BOTH HIT", "WHERE EXACTLY ONE HITS",
                                                "A, EXCEPT WHERE B HITS", "B FLIPS A'S STEPS, FOR GOOD"};
        uint8_t a[16], bb[16];
        uint32_t l, s;
        const slot_t *sl = slot_of(sel, KIND_RH, c.idx);
        rhythm_preview(sel, c.idx - 1u, a, 16);
        rhythm_preview(sel, c.idx, bb, 16);
        say(4, y, "HOW THE TWO RHYTHMS COMBINE (ALGO)", C1);
        y += 13;
        for (l = 0; l < L_RN; l++) {
            int on = sl->link % L_RN == l;
            uint16_t fg = on ? C3 : C0, dim = on ? C3 : C1;
            if (on) box(2, y - 2, 236, 25, C0);
            say(6, y, RLINK_NAME[l], fg);
            say(40, y, ABOUT[l], dim);
            for (s = 0; s < 16u; s++) {
                int h = l == L_OR ? a[s] || bb[s] : l == L_AND ? a[s] && bb[s] : l == L_XOR ? a[s] != bb[s] : l == L_NOT ? a[s] && !bb[s] : -1;
                int32_t xx = 40 + (int32_t)s * 7;
                if (h < 0) { if (s == 0) say(40, y + 11, "EVOLVES: NEVER THE SAME TWICE", dim); }
                else if (h) box(xx, y + 10, 6, 8, fg);
                else box(xx + 3, y + 17, 1, 1, dim);
            }
            y += 30;
        }
        say(4, y + 4, "BOTH WAYS: A FLIPS B TOO", C1);
    } else if (c.link) {
        static const char *const ABOUT[L_PN] = {"B MOVES A'S NOTES (FROM ITS BASE)", "THEY TAKE TURNS, NOTE BY NOTE",
                                                "B CHOOSES WHICH WRITTEN NOTE", "B REWRITES A'S NOTES OVER TIME"};
        uint32_t l;
        const slot_t *sl = slot_of(sel, KIND_PI, c.idx);
        say(4, y, "HOW THE TWO PITCHES COMBINE (ALGO)", C1);
        y += 14;
        for (l = 0; l < L_PN; l++) {
            int on = sl->link % L_PN == l;
            if (on) box(2, y - 2, 236, 12, C0);
            say(6, y, PLINK_NAME[l], on ? C3 : C0);
            say(40, y, ABOUT[l], on ? C3 : C1);
            y += 15;
        }
        say(4, y + 6, "BOTH WAYS: A CHANGES B TOO", C1);
    } else if (!c.add) {
        const slot_t *s = slot_of(sel, c.kind, c.idx);
        const mod_info_t *mi = slot_info(c.kind, s->type);
        uint32_t i;
        say(4, y, mi->name, C0);
        y = say_wrap(4, y + 11, mi->about, C1, 38) + 7;
        say(4, y, "ALL ITS KNOBS", C1);
        y += 11;
        for (i = 0; i < mi->np; i++) {
            char v[28], lv[12];
            uint16_t d = dest_slot(sel, slot_index(c.kind, c.idx), i);
            fmt_slot(c.kind, s, i, v);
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
        y += 8;
        {
            uint32_t r, any = 0;
            say(4, y, "MODULATION INTO IT", C1);
            y += 11;
            for (r = 0; r < NROUTE && y < 218; r++) {
                const route_t *rt = &routes[r];
                char nm[16], b2[40], *q = b2;
                if (!rt->src || (rt->dest & 0xFFF0u) != (dest_slot(sel, slot_index(c.kind, c.idx), 0) & 0xFFF0u)) continue;
                if ((rt->dest & 15u) >= 8u) continue;
                q = cat(q, mod_name(rt->src - 1u, nm)); q = cat(q, " > "); cat(q, mi->p[rt->dest & 7u].name);
                say(4, y, b2, C0);
                q = b2; if (rt->amount > 0) q = cat(q, "+"); else if (rt->amount < 0) q = cat(q, "-");
                cat(num(q, (uint32_t)(rt->amount < 0 ? -rt->amount : rt->amount), 0), "%");
                say_r(236, y, b2, C0);
                y += 10; any = 1;
            }
            if (!any) say_wrap(4, y, "NONE. HOLD LFO AND TURN ONE OF ITS KNOBS: THE MODULATOR SHOWN ON MODULATION GOES TO IT", C1, 38);
        }
    }
    footer(F, 4);
}

/* ---- NOTES: one track's steps ---- */
static void step_info(int32_t y)
{
    char b[48], n1[5], *p = b;
    const track_t *tr = &tracks[sel];
    p = cat(p, "STEP ");
    p = num(p, cursor + 1u, 0);
    p = cat(p, "  ");
    p = cat(p, note_name(tr->note[cursor % MAXSTEP], n1));
    if (tr->note[cursor % MAXSTEP] <= 127u) {
        p = cat(p, "  VELO ");
        p = num(p, tr->vel[cursor % MAXSTEP], 0);
        p = cat(p, "  GATE ");
        num(p, tr->gate[cursor % MAXSTEP], 0);
    }
    say(4, y, b, C0);
}

static uint32_t note_span(void) { return set.view == VIEW_BARS || set.view == VIEW_ROLL ? (16u << zoom) : 16u; }

static void step_map(void)                              /* every step of the track, the window and the playhead */
{
    uint32_t len = track_len(sel), s, span = note_span(), ws = win_start(sel, span);
    for (s = 0; s < len; s++) {
        int32_t x = 4 + (int32_t)(s * 232u / len), w = (int32_t)(232u / len) > 1 ? (int32_t)(232u / len) - 1 : 1;
        uint8_t k = disp[sel][s].kind;
        box(x, 14, w, 4, k == K_NONE ? C2 : k == K_DROPPED ? C1 : C0);
        if (running && pos[sel] == s) box(x, 19, w, 2, C0);
    }
    {
        int32_t x0 = 4 + (int32_t)(ws * 232u / len), x1 = 4 + (int32_t)((ws + span < len ? ws + span : len) * 232u / len);
        frame(x0 - 1, 12, x1 - x0 + 1, 8, C1);
    }
}

static void view_list(uint32_t ws)
{
    uint32_t r;
    say(4, 25, "STEP WROTE PLAYED BY", C1);
    for (r = 0; r < 16u; r++) {
        uint32_t s = ws + r;
        const disp_t *d = &disp[sel][s % MAXSTEP];
        int32_t y = 36 + (int32_t)r * 10;
        int play = running && pos[sel] == s;
        uint16_t fg = play ? C3 : C0, dim = play ? C3 : C1;
        char b[5], n1[5];
        if (s >= track_len(sel)) break;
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
        const disp_t *d = &disp[sel][s % MAXSTEP];
        int32_t x = 4 + (int32_t)(r % 4u) * 58, y = 25 + (int32_t)(r / 4u) * 46;
        char b[5], n1[5];
        if (s >= track_len(sel)) { frame(x, y, 54, 42, C2); continue; }
        frame(x, y, 54, 42, running && pos[sel] == s ? C0 : C2);
        if (running && pos[sel] == s) frame(x + 1, y + 1, 52, 40, C0);
        if (s == cursor) box(x + 3, y + 38, 48, 2, C1);
        num(b, s + 1u, 0);
        say(x + 3, y + 3, b, C1);
        switch (d->kind) {
        case K_WRITTEN: say(x + 18, y + 18, note_name(d->written, n1), C0); break;
        case K_CHANGED:
            say(x + 18, y + 13, note_name(d->written, n1), C1);
            box(x + 3, y + 24, 48, 11, C0);
            say(x + 18, y + 26, note_name(d->played, n1), C3);
            break;
        case K_DROPPED: say(x + 18, y + 18, note_name(d->written, n1), C1); box(x + 16, y + 21, 21, 1, C1); say_r(x + 51, y + 3, "X", C1); break;
        case K_ADDED: say_r(x + 51, y + 3, "+", C0); box(x + 3, y + 24, 48, 11, C0); say(x + 18, y + 26, note_name(d->played, n1), C3); break;
        default: say(x + 18, y + 18, "--", C2); break;
        }
    }
}

static void view_roll(uint32_t ws, uint32_t span)
{
    uint32_t lo = 127u, hi = 0u, s, len = track_len(sel);
    int32_t top = 25, rh = 10, rows = 18, r, cw = 192 / (int32_t)span;
    if (cw < 1) cw = 1;
    for (s = 0; s < len; s++) {
        const disp_t *d = &disp[sel][s];
        if (d->kind == K_NONE) continue;
        if (d->written <= 127u) { if (d->written < lo) lo = d->written; if (d->written > hi) hi = d->written; }
        if (d->played <= 127u) { if (d->played < lo) lo = d->played; if (d->played > hi) hi = d->played; }
    }
    if (lo > hi) { lo = 48u; hi = 60u; }
    lo = (lo + hi) / 2u > 8u ? (lo + hi) / 2u - 8u : 0u;
    if (lo > 110u) lo = 110u;
    for (r = 0; r < rows; r++) {
        uint32_t p = lo + (uint32_t)(rows - 1 - r), black = (0x54Au >> (p % 12u)) & 1u;
        int32_t y = top + r * rh;
        char n1[5];
        box(4, y, 14, rh - 1, black ? C0 : C3);
        frame(4, y, 14, rh, C1);
        if (p % 12u == 0u) say(20, y + 2, note_name(p, n1), C1);
        if (black) box(44, y, 192, rh, C2);
    }
    for (s = 0; s < span && ws + s < len; s++) {
        uint32_t st = ws + s;
        const disp_t *d = &disp[sel][st];
        int32_t x = 44 + (int32_t)s * cw, w = cw > 2 ? cw - 2 : 1;
        int32_t yw = d->written <= 127u && d->written >= lo && d->written < lo + 18u ? top + (int32_t)(lo + 17u - d->written) * rh : -100;
        int32_t yp = d->played <= 127u && d->played >= lo && d->played < lo + 18u ? top + (int32_t)(lo + 17u - d->played) * rh : -100;
        if (st % 4u == 0u && cw > 3) box(x, top, 1, rows * rh, C1);
        switch (d->kind) {
        case K_WRITTEN: if (yp >= 0) box(x + 1, yp + 1, w, rh - 2, C0); break;
        case K_CHANGED:
            if (yw >= 0 && w > 2) frame(x + 1, yw + 1, w, rh - 2, C1);
            if (yw >= 0 && yp >= 0) { int32_t a = yw < yp ? yw : yp, b = yw < yp ? yp : yw; box(x + 1 + w / 2, a + rh / 2, 1, b - a, C1); }
            if (yp >= 0) box(x + 1, yp + 1, w, rh - 2, C0);
            break;
        case K_DROPPED: if (yw >= 0) { if (w > 2) frame(x + 1, yw + 1, w, rh - 2, C1); else box(x + 1, yw + 4, w, 1, C1); } break;
        case K_ADDED: if (yp >= 0) box(x + 1 + w / 4, yp + 2, w - w / 2 > 0 ? w - w / 2 : 1, rh - 4, C0); break;
        default: break;
        }
        if (running && pos[sel] == st) box(x + 1, top + rows * rh + 1, w, 2, C0);
        if (st == cursor) box(x + 1, top + rows * rh + 4, w, 1, C1);
    }
}

static void paint_notes(void)
{
    static const char *const F[] = {"ARP", "VIEW", "PRESETS", "ZOOM", "REC", "KEYS"};
    static const char *const VN[VIEW_N] = {"LIST", "GRID", "BARS", "ROLL"};
    uint32_t span = note_span(), ws;
    char t[40], *p = t;
    p = cat(p, "TRACK ");
    p = num(p, sel + 1u, 0);
    p = cat(p, " > NOTES ");
    p = cat(p, VN[set.view % VIEW_N]);
    if (span > 16u) { p = cat(p, " "); p = num(p, span, 0); }
    header(t);
    if (cursor >= track_len(sel)) cursor = track_len(sel) - 1u;
    ws = win_start(sel, span);
    step_map();
    switch (set.view) {
    case VIEW_LIST: view_list(ws); break;
    case VIEW_GRID: view_grid(ws); break;
    case VIEW_ROLL: view_roll(ws, span); break;
    default: {
        uint32_t s;
        bars(sel, 22, 25, 214, 166, ws, span, 0);
        for (s = 0; s < span && ws + s < track_len(sel); s++) {   /* the numbers of the beats, and the cursor's */
            char b[4];
            uint32_t st = ws + s;
            int32_t x = 22 + (int32_t)(s * 214u / span), cx;
            if (st % (span / 4u) != 0u && st != cursor) continue;
            num(b, st + 1u, 0);
            cx = x + (int32_t)(107u / span) - width(b) / 2;
            if (cx < 4) cx = 4;
            if (st == cursor) { box(cx - 2, 193, width(b) + 4, 11, C1); say(cx, 195, b, C3); }
            else say(cx, 195, b, running && pos[sel] == st ? C0 : C1);
        }
        break;
    }
    }
    box(4, 207, 232, 1, C2);
    step_info(213);
    footer(F, 6);
}

/* ---- SETTINGS ---- */
static void paint_set(void)
{
    static const char *const F[] = {"GLO", "NEXT PAGE", "SAVE", "SAVE SET"};
    static const char *const VIEWS[VIEW_N] = {"LIST", "GRID", "BARS", "ROLL"};
    char vals[4][10];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header(set_page ? "SETTINGS 2" : "SETTINGS");
    pagedots(16, 2, set_page);
    vals[1][0] = vals[2][0] = vals[3][0] = 0;
    if (!set_page) {
        static const char *const N[4] = {"TEMPO", "CLOCK", "TRACKS", "SWING"};
        num(vals[0], set.tempo, 0);
        cat(vals[1], set.clock ? "USB" : "INT");
        num(vals[2], ntr(), 0);
        cat(num(vals[3], set.swing, 0), "%");
        knob_row(26, N, values);
        say(4, 70, "CLOCK USB FOLLOWS MIDI CLOCK, START", C1);
        say(4, 80, "AND STOP FROM THE COMPUTER.", C1);
        say(4, 94, "TRACKS: HOW MANY PLAY AND SHOW.", C1);
    } else {
        static const char *const N[4] = {"VIEW", "", "", ""};
        vals[0][0] = 0;
        cat(vals[0], VIEWS[set.view % VIEW_N]);
        knob_row(26, N, values);
        say(4, 70, "VIEW: HOW NOTES ARE SHOWN (ARP).", C1);
    }
    footer(F, 4);
}

/* ---- VOICE ---- */
static void voice_value(uint32_t i, char *v)
{
    v[0] = 0;
    if (i == P_SUBOCT) cat(v, P[i] >= 64u ? "-2" : "-1");
    else if (i == P_VCA) cat(v, P[i] >= 64u ? "GATE" : "ENV");
    else num(v, P[i], 0);
}

static void paint_voice(void)
{
    static const char *const F[] = {"ENV", "NEXT PAGE", "SEQ", "TRACKS"};
    static const char *const TAB[NPAGE] = {"OSC", "PULSE", "FILTER", "ENV", "MOD"};
    uint32_t r, pg, c, nrow = 0;
    int32_t x = 4;
    char t[24], vals[4][8], n1[5];
    const char *names[4], *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    t[0] = 0;
    cat(cat(t, "VOICE > "), PAGE_NAME[voice_page]);
    header(t);
    for (c = 0; c < NPAGE; c++) {
        if (c == voice_page) box(x - 2, 15, width(TAB[c]) + 4, 11, C0);
        say(x, 17, TAB[c], c == voice_page ? C3 : C1);
        x += width(TAB[c]) + 10;
    }
    for (r = 0; r < 4u; r++) { names[r] = PARAM_NAME[voice_page * 4u + r]; voice_value(voice_page * 4u + r, vals[r]); }
    knob_row(32, names, values);
    box(4, 70, 232, 1, C2);
    for (pg = 0; pg < NPAGE; pg++) {                    /* the other pages, at a glance */
        int32_t y;
        if (pg == voice_page) continue;
        y = 76 + (int32_t)nrow++ * 23;
        say(4, y, TAB[pg], C1);
        for (r = 0; r < 4u; r++) {
            char v[8];
            voice_value(pg * 4u + r, v);
            if (dest_routes(0x4000u | (pg * 4u + r))) {   /* modulated: its name inverted */
                box(3 + (int32_t)r * 59, y + 10, width(PARAM_NAME[pg * 4u + r]) + 2, 9, C1);
                say(4 + (int32_t)r * 59, y + 11, PARAM_NAME[pg * 4u + r], C3);
            } else say(4 + (int32_t)r * 59, y + 11, PARAM_NAME[pg * 4u + r], C1);
            say_r(4 + (int32_t)r * 59 + 54, y, v, C0);
        }
    }
    box(4, 172, 232, 1, C2);
    say(4, 180, "NOTE", C1);
    say(34, 180, played ? note_name(now_note, n1) : "--", now_gate || !played ? C0 : C1);
    say(180, 180, "GATE", C1);
    box(208, 180, 20, 7, now_gate ? C0 : C2);
    footer(F, 4);
}

/* ---- CONTROLS ---- */
static void paint_help(void)
{
    static const char *const F[] = {"GLO", "LET GO: BACK"};
    static const char *const R[] = {
        "SEQ", "TRACKS / AGAIN: TRACK SET", "EDIT", "THE TRACK / AGAIN: NEXT PAGE",
        "ARP", "ITS NOTES / AGAIN: NEXT VIEW", "ENV", "THE VOICE / AGAIN: NEXT PAGE",
        "SELECT", "CHOOSE: TRACK, MODULE, STEP", "ALGO", "THE CHOSEN THING'S TYPE",
        "PRESETS", "PAGE (NOTES: ZOOM)", "LFO", "MODULATION / AGAIN: ROUTES",
        "LFO+KNOB", "ROUTE THE MODULATOR SHOWN",
        "SEL", "DEEPER / BACK", "FX", "ADD A MODULE",
        "PLAY", "RUN / STOP", "REC", "THE KEYS WRITE STEPS",
        "GLO", "SETTINGS; HELD: FUNC", "FUNC+FX", "REMOVE THE MODULE",
        "FUNC+KEY", "GO TO TRACK 1-8", "FUNC+ARP", "FILL (HOLD)",
        "FUNC+SAVE", "RELOAD THE SET", "FUNC+KNOB", "TEN AT A TIME",
    };
    uint32_t i;
    header("CONTROLS");
    for (i = 0; i + 1u < sizeof R / sizeof R[0]; i += 2u) {
        int32_t y = 14 + (int32_t)(i / 2u) * 11, bw = width(R[i]) + 4;
        box(4, y, bw, 10, C0);
        say(6, y + 2, R[i], C3);
        say(66, y + 2, R[i + 1u], C0);
    }
    footer(F, 2);
}

/* ---- MODULATION ---- */
static void trace(uint32_t m, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)   /* the last 7 s */
{
    int32_t i, prev = -1, bip = (int32_t)mod_bipolar(mods[m].type);
    for (i = 0; i < w; i++) {
        uint32_t k = (scope_n + (uint32_t)i * 128u / (uint32_t)w) % 128u;   /* oldest first */
        int32_t v = scope[m][k], yy;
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

static uint32_t route_at(uint32_t i)                    /* the i-th route in use; NROUTE: none */
{
    uint32_t r, n = 0;
    for (r = 0; r < NROUTE; r++) if (routes[r].src && n++ == i) return r;
    return NROUTE;
}

static void mod_knobs(const char **names, char (*vals)[16])
{
    const mod_info_t *mi = &MOD_INFO[mods[mod_sel].type];
    uint32_t i;
    for (i = 0; i < 4u; i++) { names[i] = 0; vals[i][0] = 0; }
    for (i = 0; i < mi->np && i < 4u; i++) { names[i] = mi->p[i].name; mod_fmt(mod_sel, i, vals[i]); }
}

static void paint_mod(void)
{
    static const char *const F[] = {"LFO+KNOB", "ROUTE", "ALGO", "TYPE", "SEL", "DEEPER"};
    uint32_t m, r, any = 0;
    char vals[4][16], nm[16], b[48];
    const char *names[4], *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    int32_t y;
    header("MODULATION");
    for (m = 0; m < NMOD; m++) {                        /* the eight, as they play */
        int32_t x = 4 + (int32_t)(m % 4u) * 59, yy = 14 + (int32_t)(m / 4u) * 40;
        char n[4] = {(char)('1' + m), 0, 0, 0};
        box(x, yy, 55, 10, m == mod_sel ? C0 : C1);     /* its number on a tag, and what it is, on a bar */
        box(x, yy, 7, 10, m == mod_sel ? C3 : C0);
        frame(x, yy, 55, 38, m == mod_sel ? C0 : C2);
        say(x + 1, yy + 2, n, m == mod_sel ? C0 : C3);
        say(x + 8, yy + 2, MOD_INFO[mods[m].type].name, C3);
        if (mods[m].type) trace(m, x + 2, yy + 12, 51, 24, C0);
        else say(x + 9, yy + 20, "-", C1);
    }
    mod_knobs(names, vals);
    if (mods[mod_sel].type) knob_row(98, names, values);
    else say(4, 104, "OFF: ALGO CHOOSES WHAT IT IS", C1);
    y = say_wrap(4, 136, MOD_INFO[mods[mod_sel].type].about, C1, 38) + 4;
    box(4, y, 232, 1, C2);
    y += 4;
    cat(cat(b, mod_name(mod_sel, nm)), " GOES TO");
    say(4, y, b, C1);
    y += 11;
    for (r = 0; r < NROUTE && y < 218; r++) {
        if (routes[r].src != mod_sel + 1u) continue;
        dest_name(routes[r].dest, b);
        say(4, y, b, C0);
        amount_str(b, routes[r].amount);
        say_r(236, y, b, C0);
        y += 10; any = 1;
    }
    if (!any) say_wrap(4, y, "NOWHERE YET. HOLD LFO AND TURN ANY KNOB, ON ANY PAGE: IT GOES THERE, AS DEEP AS YOU TURN", C1, 38);
    footer(F, 6);
}

static void paint_routes(void)
{
    static const char *const F[] = {"SELECT", "PICK", "GLO+FX", "REMOVE", "LFO", "MODULATORS"};
    static const char *const N[4] = {"SOURCE", "AMOUNT", "VIA", ""};
    uint32_t n = route_count(), i, first;
    char vals[4][16], b[48], nm[16], *p;
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("MODULATION > ROUTES");
    p = num(b, n, 0); cat(p, " OF 64 ROUTES");
    say(4, 14, b, C1);
    if (!n) {
        say_wrap(4, 30, "NONE YET. HOLD LFO AND TURN ANY KNOB, ON ANY PAGE: THE MODULATOR SHOWN ON MODULATION GOES TO IT, "
                        "AS DEEP AS YOU TURN. TURN IT BACK TO NOTHING AND THE ROUTE IS GONE.", C1, 38);
        footer(F, 6);
        return;
    }
    if (route_sel >= n) route_sel = n - 1u;
    first = route_sel < 4u ? 0 : route_sel - 3u;
    if (first + 8u > n) first = n > 8u ? n - 8u : 0;
    for (i = first; i < n && i < first + 8u; i++) {     /* two lines a route: where; from what, how deep, via */
        const route_t *rt = &routes[route_at(i)];
        int32_t y = 26 + (int32_t)(i - first) * 20;
        uint16_t c0 = i == route_sel ? C3 : C0, c1 = i == route_sel ? C3 : C1;
        if (i == route_sel) box(2, y - 2, 236, 20, C0);
        say(6, y, dest_name(rt->dest, b), c0);
        p = cat(b, "FROM "); p = cat(p, mod_name(rt->src - 1u, nm));
        if (rt->via) { p = cat(p, "  VIA "); cat(p, mod_name(rt->via - 1u, nm)); }
        say(6, y + 9, b, c1);
        amount_str(b, rt->amount);
        say_r(234, y + 4, b, c0);
    }
    {
        const route_t *rt = &routes[route_at(route_sel)];
        mod_name(rt->src - 1u, vals[0]);
        amount_str(vals[1], rt->amount);
        if (rt->via) mod_name(rt->via - 1u, vals[2]); else cat(vals[2], "NONE");
        vals[3][0] = 0;
        knob_row(194, N, values);
    }
    footer(F, 6);
}

static void paint_moddeep(void)
{
    static const char *const F[] = {"SEL", "BACK", "LFO+KNOB", "ROUTE"};
    char t[48], nm[16], vals[4][16];
    const char *names[4], *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    int32_t y;
    cat(cat(cat(t, "MODULATION > "), mod_name(mod_sel, nm)), " > DEEP");
    header(t);
    frame(4, 14, 232, 52, C1);
    box(5, 39, 230, 1, C2);
    if (mods[mod_sel].type) trace(mod_sel, 6, 16, 228, 48, C0);
    y = say_wrap(4, 72, MOD_INFO[mods[mod_sel].type].about, C1, 38) + 4;
    if (mods[mod_sel].type == M_STEP) {                 /* its 16 values: four at a time on the knobs */
        static const char *const SN[4][4] = {{"STEP 1", "STEP 2", "STEP 3", "STEP 4"}, {"STEP 5", "STEP 6", "STEP 7", "STEP 8"},
                                             {"STEP 9", "STEP 10", "STEP 11", "STEP 12"}, {"STEP 13", "STEP 14", "STEP 15", "STEP 16"}};
        uint32_t i, len = (uint32_t)mod_get(mod_sel, 1);
        for (i = 0; i < 16u; i++) {
            int32_t x = 6 + (int32_t)i * 14, v = mods[mod_sel].val[i], h = v * 22 / 100;
            uint16_t c = i < len ? C0 : C2;
            box(x, 136, 12, 1, C2);
            if (h >= 0) box(x, 136 - h, 12, h > 0 ? h : 1, c); else box(x, 137, 12, -h, c);
            if (i / 4u == step_grp) box(x, 162, 12, 2, C0);
        }
        for (i = 0; i < 4u; i++) {
            int32_t v = mods[mod_sel].val[step_grp * 4u + i];
            char *p = vals[i];
            names[i] = SN[step_grp][i];
            if (v > 0) p = cat(p, "+"); else if (v < 0) p = cat(p, "-");
            num(p, (uint32_t)(v < 0 ? -v : v), 0);
        }
        knob_row(170, names, values);
        say(4, 208, "SELECT: THE NEXT FOUR STEPS", C1);
    } else if (mods[mod_sel].type) {
        uint32_t i;
        const mod_info_t *mi = &MOD_INFO[mods[mod_sel].type];
        say(4, y, "ALL ITS KNOBS", C1);
        y += 11;
        for (i = 0; i < mi->np; i++) {
            char v[16];
            say(4, y, mi->p[i].name, C0);
            say_r(236, y, mod_fmt(mod_sel, i, v), C0);
            y += 10;
        }
    }
    footer(F, 4);
}

/* where a knob on this page goes, for LFO + knob (0: nowhere) */
static uint16_t knob_dest(uint32_t k)
{
    switch (scr) {
    case S_TRACKS: {
        slot_t *sl[4];
        uint32_t kinds[4], idxs[4], n;
        main_knobs_at(sel, sl, kinds, idxs, &n);
        return k < n ? dest_slot(sel, slot_index(kinds[k], idxs[k]), main_p(kinds[k], sl[k])) : 0;
    }
    case S_TRACKSET: return k == 2u ? 0 : (uint16_t)(0x2000u | sel << 4 | (k == 3u ? 2u : k));
    case S_TRACK: case S_DEEP: {
        item_t c = cur_item(0);
        const slot_t *s = slot_of(sel, c.kind, c.idx);
        uint32_t si = slot_index(c.kind, c.idx), np, mpages;
        if (c.add) return 0;
        if (c.link) return k == 0u ? dest_slot(sel, si, DP_LINK) : k == 2u ? dest_slot(sel, si, DP_AMOUNT) : 0;
        np = slot_info(c.kind, s->type)->np;
        mpages = np ? (np + 3u) / 4u : 1u;
        if (c.kind == KIND_FX && page == mpages) return k < 3u ? dest_slot(sel, si, DP_WHEN + k) : 0;
        return page * 4u + k < np ? dest_slot(sel, si, page * 4u + k) : 0;
    }
    case S_SET: return set_page ? 0 : k == 0u ? 0x3000u : k == 3u ? 0x3001u : 0;
    case S_VOICE: return (uint16_t)(0x4000u | (voice_page * 4u + k));
    case S_MOD: return mod_page == 0u && k < MOD_INFO[mods[mod_sel].type].np ? (uint16_t)(0x5000u | mod_sel << 4 | k) : 0;
    default: return 0;
    }
}

/* ---- the frame ---- */
static void paint(void)
{
    box(0, 0, 240, 240, C3);
    switch (scr) {
    case S_TRACKSET: paint_trackset(); break;
    case S_TRACK: paint_track(); break;
    case S_DEEP: paint_deep(); break;
    case S_NOTES: paint_notes(); break;
    case S_SET: paint_set(); break;
    case S_VOICE: paint_voice(); break;
    case S_HELP: paint_help(); break;
    case S_MOD: if (mod_page) paint_routes(); else paint_mod(); break;
    case S_MODDEEP: paint_moddeep(); break;
    default: paint_tracks(); break;
    }
}

static void flush(uint32_t all)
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
    if (glo_held && !glo_used && !glo_long && now - glo_ms >= 600u) {   /* GLO held alone: the controls */
        glo_long = 1u;
        if (scr != S_HELP) { back_to = scr; scr = S_HELP; }
        dirty = 1u;
    }
    if (now - scope_ms >= 55u) {                        /* the modulators, for their pictures */
        uint32_t m;
        scope_ms = now;
        for (m = 0; m < NMOD; m++) scope[m][scope_n % 128u] = mod_out[m];
        scope_n++;
        if (scr == S_MOD || scr == S_MODDEEP) dirty = 1u;
    }
    if (led_play != running) { led_play = running; H->led(HB_BTN_PLAY, running ? 1u : 0u); }
    if (led_rec != rec_on) { led_rec = rec_on; H->led(HB_BTN_REC, rec_on ? 1u : 0u); }
    if (!full && !dirty && now - last_paint < (running ? 33u : 150u)) return;
    last_paint = now;
    dirty = 0u;
    paint();
    flush(full);
}

/* ---- the panel ---- */
static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static uint32_t wrap(int32_t v, uint32_t n) { int32_t m = (int32_t)n; return (uint32_t)(((v % m) + m) % m); }

void ui_key(uint32_t key, uint32_t vel)                 /* a note: from the keys or MIDI */
{
    track_t *tr = &tracks[sel];
    uint32_t s;
    voice_key(key, vel);
    if (!vel || !rec_on) return;
    s = running ? pos[sel] % MAXSTEP : cursor % MAXSTEP;
    tr->note[s] = (uint8_t)key;
    tr->vel[s] = (uint8_t)(vel > 127u ? 127u : vel);
    if (!running) { cursor = (cursor + 1u) % track_len(sel); cursor_ms = H->ms(); }
    seq_preview();
    dirty = 1u;
}

static void go(uint32_t s) { if (s != scr) { scr = s; page = 0; dirty = 1u; } }

static void route_knob(uint32_t k, int32_t arg)         /* LFO held + a knob: the modulator shown goes there */
{
    uint16_t d = knob_dest(k);
    char b[48], nm[16], *p;
    int r;
    lfo_used = 1u;
    if (!d) { toast("THIS KNOB CAN'T BE MODULATED"); return; }
    if (!mods[mod_sel].type) { toast("THIS MODULATOR IS OFF: ALGO SETS IT"); return; }
    r = route_turn(mod_sel + 1u, d, arg);
    if (r < 0) { toast(route_count() >= NROUTE ? "ALL 64 ROUTES ARE IN USE" : "THIS KNOB CAN'T BE MODULATED"); return; }
    p = cat(b, mod_name(mod_sel, nm));
    p = cat(p, " > ");
    {
        char dn[40], *q = dn;
        dest_name(d, dn);
        if (d >> 12 == 1u) { q = dn; while (*q && *q != ' ') q++; if (*q) q++; while (*q && *q != ' ') q++; if (*q) q++; }   /* (no "TRACK n") */
        p = cat(p, q);
    }
    p = cat(p, " ");
    if (!routes[r].src) cat(p, "GONE");
    else amount_str(p, routes[r].amount);
    toast(b);
}

static void knob(uint32_t k, int32_t arg)
{
    track_t *tr = &tracks[sel];
    if (lfo_held) { route_knob(k, arg); dirty = 1u; return; }
    if (glo_held) arg *= 10;                            /* FUNC: ten at a time */
    switch (scr) {
    case S_TRACKS: {
        slot_t *sl[4];
        uint32_t kinds[4], n;
        main_knobs(sel, sl, kinds, &n);
        if (k < n) { uint32_t i = main_p(kinds[k], sl[k]); slot_set(sl[k], kinds[k], i, slot_get(sl[k], kinds[k], i) + arg); seq_preview(); }
        break;
    }
    case S_TRACKSET:
        if (k == 0) tr->len = (uint8_t)clampi((int32_t)track_len(sel) + arg, 1, MAXSTEP);
        else if (k == 1) tr->div = (uint8_t)clampi((int32_t)tr->div + arg, 1, 8);
        else if (k == 2) tr->dest = (uint8_t)clampi((int32_t)tr->dest + arg, 0, DEST_N - 1);
        else tr->mute = arg > 0;
        seq_preview();
        break;
    case S_TRACK: case S_DEEP: {
        item_t c = cur_item(0);
        slot_t *s = slot_of(sel, c.kind, c.idx);
        if (c.add) break;
        if (c.link) {
            if (k == 0) s->link = (uint8_t)wrap((int32_t)s->link + arg, c.kind == KIND_RH ? L_RN : L_PN);
            else if (k == 1) s->cross = arg > 0;
            else if (k == 2) s->amount = (uint8_t)clampi((int32_t)s->amount + arg, 0, 100);
        } else {
            uint32_t np = slot_info(c.kind, s->type)->np, mpages = np ? (np + 3u) / 4u : 1u;
            if (c.kind == KIND_FX && page == mpages) {
                if (k == 0) s->when = (uint8_t)wrap((int32_t)s->when + arg, W_N);
                else if (k == 1) s->every = (uint8_t)clampi((int32_t)s->every + arg, 1, 16);
                else if (k == 2) s->chance = (uint8_t)clampi((int32_t)s->chance + arg, 0, 100);
            } else {
                uint32_t i = page * 4u + k;
                if (i < np) slot_set(s, c.kind, i, slot_get(s, c.kind, i) + arg);
            }
        }
        seq_preview();
        break;
    }
    case S_NOTES: {
        uint32_t s = cursor % MAXSTEP;
        if (k == 0) tr->note[s] = (uint8_t)clampi(tr->note[s] > 127u ? 48 : (int32_t)tr->note[s] + arg, 0, 127);
        else if (k == 1) tr->vel[s] = (uint8_t)clampi((int32_t)tr->vel[s] + arg, 1, 127);
        else if (k == 2) tr->gate[s] = (uint8_t)clampi((int32_t)tr->gate[s] + arg, 1, 16);
        else tr->note[s] = arg > 0 ? (tr->note[s] > 127u ? 48u : tr->note[s]) : REST;
        cursor_ms = H->ms();
        seq_preview();
        break;
    }
    case S_SET:
        if (!set_page) {
            if (k == 0) set.tempo = (uint8_t)clampi((int32_t)set.tempo + arg, 40, 240);
            else if (k == 1) set.clock = arg > 0;
            else if (k == 2) { set.ntracks = (uint8_t)clampi((int32_t)ntr() + arg, 1, NTRACK); if (sel >= ntr()) sel = ntr() - 1u; }
            else set.swing = (uint8_t)clampi((int32_t)set.swing + arg, 0, 50);
        } else if (k == 0) {
            set.view = (uint8_t)wrap((int32_t)set.view + arg, VIEW_N);
        }
        break;
    case S_VOICE: {
        uint32_t i = voice_page * 4u + k;
        P[i] = (uint8_t)clampi((int32_t)P[i] + arg, 0, 127);
        break;
    }
    case S_MOD:
        if (!mod_page) {
            if (mods[mod_sel].type == M_LFO && k == 1u && mod_get(mod_sel, 3)) arg *= 8;   /* in time: a step is a length */
            mod_set(mod_sel, k, mod_get(mod_sel, k) + arg);
        } else if (route_count()) {
            route_t *rt = &routes[route_at(route_sel)];
            if (k == 0u) rt->src = (uint8_t)(wrap((int32_t)rt->src - 1 + arg, NMOD) + 1u);
            else if (k == 1u) rt->amount = (int8_t)clampi(rt->amount + arg, -100, 100);
            else if (k == 2u) rt->via = (uint8_t)wrap((int32_t)rt->via + arg, NMOD + 1u);
        }
        break;
    case S_MODDEEP:
        if (mods[mod_sel].type == M_STEP) {
            int8_t *v = &mods[mod_sel].val[(step_grp * 4u + k) % 16u];
            *v = (int8_t)clampi(*v + arg, -100, 100);
        } else {
            if (mods[mod_sel].type == M_LFO && k == 1u && mod_get(mod_sel, 3)) arg *= 8;
            mod_set(mod_sel, k, mod_get(mod_sel, k) + arg);
        }
        break;
    default: break;
    }
    dirty = 1u;
}

static void encoder(uint32_t id, int32_t arg)
{
    if (id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4) { knob(id - HB_ENC_KNOB1, arg); return; }
    if (id == HB_ENC_SELECT) {
        switch (scr) {
        case S_TRACKS: case S_TRACKSET: sel = (uint32_t)clampi((int32_t)sel + arg, 0, (int32_t)ntr() - 1); item = 0; break;
        case S_TRACK: { uint32_t n; cur_item(&n); item = (uint32_t)clampi((int32_t)item + arg, 0, (int32_t)n - 1); page = 0; break; }
        case S_NOTES: cursor = wrap((int32_t)cursor + arg, track_len(sel)); cursor_ms = H->ms(); break;
        case S_VOICE: voice_page = wrap((int32_t)voice_page + arg, NPAGE); break;
        case S_MOD:
            if (!mod_page) mod_sel = (uint32_t)clampi((int32_t)mod_sel + arg, 0, NMOD - 1);
            else { uint32_t n = route_count(); route_sel = n ? (uint32_t)clampi((int32_t)route_sel + arg, 0, (int32_t)n - 1) : 0; }
            break;
        case S_MODDEEP: step_grp = wrap((int32_t)step_grp + arg, 4); break;
        default: break;
        }
    } else if (id == HB_ENC_ALGORITHM) {
        if (scr == S_TRACK || scr == S_DEEP) {
            item_t c = cur_item(0);
            slot_t *s = slot_of(sel, c.kind, c.idx);
            if (c.link) s->link = (uint8_t)wrap((int32_t)s->link + arg, c.kind == KIND_RH ? L_RN : L_PN);
            else if (c.add) {
                if (slot_add(sel, c.kind) >= 0)
                    slot_type(sel, c.kind, c.idx, wrap((int32_t)slot_of(sel, c.kind, c.idx)->type - 1 + arg, ntypes(c.kind) - 1u) + 1u);
            }
            else slot_type(sel, c.kind, c.idx, wrap((int32_t)s->type - 1 + arg, ntypes(c.kind) - 1u) + 1u);
            page = 0;
            seq_preview();
        } else if (scr == S_NOTES) {
            set.view = (uint8_t)wrap((int32_t)set.view + arg, VIEW_N);
        } else if ((scr == S_MOD && !mod_page) || scr == S_MODDEEP) {
            mod_type(mod_sel, wrap((int32_t)mods[mod_sel].type + arg, M_NTYPES));
        }
    } else if (id == HB_ENC_PRESETS) {
        if (scr == S_TRACK) { item_t c = cur_item(0); page = wrap((int32_t)page + arg, item_pages(c)); }
        else if (scr == S_NOTES) zoom = (uint32_t)clampi((int32_t)zoom + arg, 0, 3);
        else if (scr == S_SET) set_page = wrap((int32_t)set_page + arg, 2);
        else if (scr == S_VOICE) voice_page = wrap((int32_t)voice_page + arg, NPAGE);
        else if (scr == S_MOD) mod_page = wrap((int32_t)mod_page + arg, 2);
    }
    dirty = 1u;
}

static void button(uint32_t id, int down)
{
    if (!down) {
        if (id == HB_BTN_GLO && glo_held) {
            glo_held = 0;
            if (glo_long) { if (scr == S_HELP) scr = back_to; }
            else if (!glo_used) {                       /* tapped: settings, then its next page, then back */
                if (scr != S_SET) { back_to = scr == S_HELP ? back_to : scr; scr = S_SET; set_page = 0; }
                else if (set_page == 0) set_page = 1;
                else scr = back_to;
            }
            dirty = 1u;
        } else if (id == HB_BTN_ARP && arp_fill) {
            arp_fill = 0; fill_on = 0; dirty = 1u;
        } else if (id == HB_BTN_LFO && lfo_held) {
            lfo_held = 0;
            if (!lfo_used) {                            /* tapped: modulation, again its routes, again back */
                if (scr == S_MOD) mod_page = (mod_page + 1u) % 2u;
                else { scr = S_MOD; mod_page = 0; }
            }
            dirty = 1u;
        }
        return;
    }
    if (glo_held && id != HB_BTN_GLO) glo_used = 1u;
    switch (id) {
    case HB_BTN_OCT_DOWN: if (octave > -3) octave--; break;
    case HB_BTN_OCT_UP: if (octave < 3) octave++; break;
    case HB_BTN_PLAY: if (running && !glo_held) seq_stop(); else seq_play(); break;   /* FUNC+PLAY: from the top */
    case HB_BTN_REC: rec_on = !rec_on; break;
    case HB_BTN_SEQ: go(scr == S_TRACKS ? S_TRACKSET : S_TRACKS); break;
    case HB_BTN_EDIT:
        if (scr == S_TRACK) { item_t c = cur_item(0); page = (page + 1u) % item_pages(c); }
        else go(S_TRACK);
        break;
    case HB_BTN_ARP:
        if (glo_held) { arp_fill = 1u; fill_on = 1u; break; }   /* FUNC+ARP: FILL while held */
        if (scr == S_NOTES) set.view = (uint8_t)((set.view + 1u) % VIEW_N);
        else go(S_NOTES);
        break;
    case HB_BTN_ENV:
        if (scr == S_VOICE) voice_page = (voice_page + 1u) % NPAGE;
        else go(S_VOICE);
        break;
    case HB_BTN_LFO: lfo_held = 1u; lfo_used = 0; break;   /* (let go: a tap; with a knob turned: a route) */
    case HB_BTN_GLO: glo_held = 1u; glo_used = 0; glo_long = 0; glo_ms = H->ms(); break;
    case HB_BTN_FX:
        if (scr == S_MOD && mod_page && glo_held) {    /* FUNC+FX on ROUTES: remove the chosen one */
            if (!route_count()) break;
            route_remove(route_at(route_sel));
            if (route_sel && route_sel >= route_count()) route_sel--;
            toast("ROUTE REMOVED");
            break;
        }
        if (scr != S_TRACK && scr != S_DEEP) { go(S_TRACK); break; }
        {
            item_t c = cur_item(0);
            if (glo_held) {                             /* FUNC+FX: remove the chosen module */
                if (c.add || c.link) { toast("CHOOSE A MODULE TO REMOVE"); break; }
                slot_type(sel, c.kind, c.idx, 0);       /* (the one after it moves into its place) */
                toast("REMOVED");
                scr = S_TRACK;
            } else {                                    /* FX: a module, at the end of the chosen one's stack */
                int at = slot_add(sel, c.kind);
                item_t it[24];
                uint32_t i, m;
                if (at < 0) { toast("THIS STACK IS FULL"); break; }
                m = items_of(sel, it);
                for (i = 0; i < m; i++) if (it[i].kind == c.kind && it[i].idx == (uint8_t)at && !it[i].link && !it[i].add) item = i;
                page = 0;
            }
        }
        break;
    case HB_BTN_SAVE:
        if (glo_held) toast(seq_load() == 0 ? "RELOADED" : "NOTHING SAVED YET");
        else toast(seq_save() == 0 ? "SAVED" : "COULD NOT SAVE");
        break;
    case HB_BTN_SEL:
        switch (scr) {
        case S_TRACKS: case S_TRACKSET: go(S_TRACK); break;
        case S_TRACK: go(S_DEEP); break;
        case S_DEEP: scr = S_TRACK; break;
        case S_NOTES: go(S_TRACK); break;
        case S_MOD: if (!mod_page) { scr = S_MODDEEP; step_grp = 0; } break;
        case S_MODDEEP: scr = S_MOD; break;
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
    case HB_EV_ENC: if (glo_held) glo_used = 1u; encoder(id, arg); break;
    case HB_EV_BTN_DOWN: button(id, 1); break;
    case HB_EV_BTN_UP: button(id, 0); break;
    case HB_EV_KEY_DOWN:
        if (id >= 27u) break;
        if (glo_held) {                                 /* FUNC+KEY: go to a track */
            glo_used = 1u;
            if (id < ntr()) { sel = id; item = 0; dirty = 1u; }
            break;
        }
        key_note[id] = (uint8_t)clampi(53 + (int32_t)id + 12 * octave, 0, 127);   /* key 0 = F3 */
        ui_key(key_note[id], arg > 0 ? (uint32_t)arg : 100u);
        break;
    case HB_EV_KEY_UP:
        if (id < 27u && key_note[id]) ui_key(key_note[id], 0);
        break;
    default: break;
    }
}

void ui_init(void)
{
    scr = S_TRACKS;
    sel = item = page = cursor = zoom = 0;
    mod_sel = mod_page = route_sel = step_grp = 0;
    dirty = 1u;
    led_play = led_rec = 2u;
}
