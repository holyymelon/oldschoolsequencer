/* SPDX-License-Identifier: GPL-3.0-only */
/* The modules' pictures (included by oss_ui.c, after its drawing helpers): each module drawn as what it is, live,
 * on its first page (and the chosen one on CHAIN); under it a strip of what it gave and what the track played; on
 * CHAIN a mini strip a row. A knob just turned lights its part of the picture (the rest goes pale) for a moment. */

static uint32_t hint_k = 99u, hint_si, hint_ms;         /* the knob just turned (its index in the module), its slot */
static void hint_set(uint32_t si, uint32_t k) { hint_si = si; hint_k = k; hint_ms = H->ms(); }
static uint32_t pic_si;                                 /* the slot being drawn */
static int hinting(void) { return hint_k < 16u && hint_si == pic_si && H->ms() - hint_ms < 1500u; }
static uint16_t ink(uint32_t k, uint16_t normal) { return !hinting() ? normal : hint_k == k ? C0 : C2; }

static float bsin(float ph)                             /* sin(2 pi ph), Bhaskara's: near enough to draw */
{
    float t, v;
    int neg;
    ph -= (float)(int32_t)ph;
    if (ph < 0.0f) ph += 1.0f;
    neg = ph >= 0.5f;
    t = neg ? ph * 2.0f - 1.0f : ph * 2.0f;
    v = 16.0f * t * (1.0f - t) / (5.0f - 4.0f * t * (1.0f - t));
    return neg ? -v : v;
}
static float bcos(float ph) { return bsin(ph + 0.25f); }
static void ln(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c)   /* a line, Bresenham's */
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0, sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy, n = 0;
    for (;;) {
        int32_t e2 = 2 * e;
        box(x0, y0, 1, 1, c);
        if ((x0 == x1 && y0 == y1) || ++n > 600) break;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}
static void blob(int32_t x, int32_t y, int32_t r, uint16_t c)   /* a dot, r 1..4 */
{
    if (r <= 1) { box(x, y, 1, 1, c); return; }
    box(x - r + 1, y - r, 2 * r - 1, 2 * r + 1, c);
    box(x - r, y - r + 1, 2 * r + 1, 2 * r - 1, c);
}
static uint32_t PR(uint32_t t) { uint32_t r = pic_row(t); return r < NPIC ? r : 0u; }   /* t's row of what the modules did */
static int bit_of(const slot_t *s, uint32_t i) { i %= MAXSTEP; return (s->bits[i >> 3] >> (i & 7u)) & 1u; }
static int own_of(uint32_t t, uint32_t k, uint32_t st) { st %= MAXSTEP; return (own_hit[PR(t)][k % NRH][st >> 3] >> (st & 7u)) & 1u; }
static int played_at(uint32_t t, uint32_t st)
{
    uint8_t k = disp[t % NSEQ][st % MAXSTEP].kind;
    return k == K_WRITTEN || k == K_CHANGED || k == K_ADDED;
}
static int now_at(uint32_t t, uint32_t st) { return running && pos[t % NSEQ] == st; }
static void mark(int32_t cx, int32_t y)                 /* the playhead: a small arrow down */
{
    box(cx - 3, y, 7, 1, C0); box(cx - 2, y + 1, 5, 1, C0); box(cx - 1, y + 2, 3, 1, C0); box(cx, y + 3, 1, 1, C0);
}
static void label(int32_t x, int32_t y, const char *s, uint16_t c)   /* text on a clear patch (lines may cross there) */
{
    box(x - 2, y - 1, width(s) + 4, 9, C3);
    say(x, y, s, c);
}
static void tag(int32_t x, int32_t y, const char *s, uint16_t c)   /* a small label, right-aligned at x */
{
    say(x - width(s), y, s, c);
}

/* ---- rhythm ---- */
static void lanes16(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t t, const uint8_t *on, uint16_t c, int outline)
{
    uint32_t i, w0 = win_start(t, 16), len = track_len(t);
    int32_t cw = w / 16;
    for (i = 0; i < 16u && w0 + i < len; i++) {
        int32_t cx = x + (int32_t)i * cw;
        if (on[i]) { if (outline) frame(cx + 1, y, cw - 2, h, c); else box(cx + 1, y, cw - 2, h, c); }
        else box(cx + cw / 2 - 1, y + h / 2, 2, 1, C2);
        if (now_at(t, w0 + i)) frame(cx, y - 2, cw, h + 4, C0);
    }
}

static void pic_euclid(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint8_t hit[32];
    int32_t cyc = slot_get(s, KIND_RH, 1), r = h / 2 - 5, cx = x + h / 2 + 2, cy = y + h / 2, i, px[32], py[32], first = -1, last = -1;
    char b[24];
    if (cyc < 1) cyc = 1;
    if (cyc > 32) cyc = 32;
    if (r < 8) r = 8;
    rhythm_preview(t, k, hit, (uint32_t)cyc);
    for (i = 0; i < cyc; i++) {
        float ph = (float)i / (float)cyc;
        px[i] = cx + (int32_t)((float)r * bsin(ph));
        py[i] = cy - (int32_t)((float)r * bcos(ph));
    }
    ln(cx, cy, px[0], py[0], ink(2, C2));               /* where it starts (ROTATE turns the pulses from here) */
    for (i = 0; i < cyc; i++) if (hit[i]) {             /* the pulses, joined round */
        if (last >= 0) ln(px[last], py[last], px[i], py[i], ink(0, C1));
        if (first < 0) first = i;
        last = i;
    }
    if (first >= 0 && last != first) ln(px[last], py[last], px[first], py[first], ink(0, C1));
    for (i = 0; i < cyc; i++) {
        if (hit[i]) blob(px[i], py[i], h >= 60 ? 3 : 2, ink(0, C0));
        else blob(px[i], py[i], 1, ink(1, C1));
    }
    if (running) { int32_t p = (int32_t)(pos[t] % (uint32_t)cyc); frame(px[p] - 4, py[p] - 4, 9, 9, C0); }
    if (w - h > 70) {                                   /* in words, beside it */
        int32_t tx = x + h + 14, ty = y + h / 2 - (h >= 60 ? 22 : 12), dy = h >= 60 ? 11 : 8;
        cat(num(b, (uint32_t)slot_get(s, KIND_RH, 0), 0), " PULSES"); say(tx, ty, b, ink(0, C0));
        cat(num(cat(b, "OF "), (uint32_t)cyc, 0), " STEPS"); say(tx, ty + dy, b, ink(1, C1));
        num(cat(b, "TURNED "), (uint32_t)slot_get(s, KIND_RH, 2), 0); say(tx, ty + 2 * dy, b, ink(2, C1));
        if (h >= 60) { num(cat(b, "VELOCITY "), (uint32_t)slot_get(s, KIND_RH, 3), 0); say(tx, ty + 3 * dy, b, ink(3, C1)); }
    }
}

static void pic_random(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t d = slot_get(s, KIND_RH, 0), lk = slot_get(s, KIND_RH, 1), bt = slot_get(s, KIND_RH, 2), cw = w / 16, hh = h - 18, i;
    uint32_t w0 = win_start(t, 16), len = track_len(t);
    char b[24];
    for (i = 0; i < 16 && w0 + (uint32_t)i < len; i++) {   /* each step: its chance (the outline), its die (filled) */
        uint32_t st = w0 + (uint32_t)i;
        int32_t c = d, bx = x + i * cw;
        if (st % 4u == 0u) c += (100 - c) * bt / 100; else if (st % 2u) c -= c * bt / 100;
        frame(bx + 2, y + 10 + hh - c * hh / 100, cw - 4, c * hh / 100 + 1, st % 4u == 0u && bt ? ink(2, C1) : ink(0, C1));
        if (bit_of(s, st)) box(bx + 3, y + h - 7, cw - 6, 6, ink(0, C0));
        if (now_at(t, st)) mark(bx + cw / 2, y + h - 12);
    }
    cat(num(cat(b, "KEEPS "), (uint32_t)lk, 0), "%");
    tag(x + w, y, b, ink(1, C1));
    say(x, y, "ITS CHANCE, ITS DICE", C1);
}

static void pic_turing(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t len = slot_get(s, KIND_RH, 0), lk = slot_get(s, KIND_RH, 1), dn = slot_get(s, KIND_RH, 2), i, bw, bx, by = y + 4, bh;
    uint32_t reg = (uint32_t)s->notes[0] | (uint32_t)s->notes[1] << 8, v;
    char b[24];
    (void)t;
    if (len < 2) len = 2;
    if (len > 16) len = 16;
    bw = (w - 16) / len; if (bw > 26) bw = 26;
    bh = h >= 60 ? (bw < h / 3 ? bw : h / 3) : 8;
    bx = x + 8;
    for (i = 0; i < len; i++) {                         /* the register, round and round */
        if ((reg >> i) & 1u) box(bx + i * bw + 1, by, bw - 2, bh, ink(0, C0));
        else frame(bx + i * bw + 1, by, bw - 2, bh, ink(0, C1));
    }
    {                                                   /* the way round, and how often a bit slips */
        int32_t ly = by + bh + 4, xr = bx + len * bw - bw / 2, xl = bx + bw / 2;
        ln(xr, by + bh, xr, ly, ink(1, C1)); ln(xr, ly, xl, ly, ink(1, C1)); ln(xl, ly, xl, by + bh, ink(1, C1));
        box(xl - 1, by + bh + 1, 3, 1, ink(1, C1));
        cat(num(cat(b, "SLIPS "), (uint32_t)(100 - lk), 0), "%");
        say(x + w / 2 - width(b) / 2, ly + 3, b, ink(1, C1));
    }
    if (h >= 44) {                                      /* its value now, and below what it plays */
        int32_t my = y + h - 9, thr = dn * (w - 16) / 100;
        v = turing_value(reg, (uint32_t)len);
        frame(x + 8, my, w - 16, 7, C1);
        box(x + 9, my + 1, (int32_t)v * (w - 18) / 255, 5, (int32_t)(v * 100u) < dn * 256 ? C0 : C2);
        box(x + 8 + thr, my - 3, 1, 13, ink(2, C0));
    }
}

#ifndef RECESS
static void pic_gaps(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)   /* GAPS: how many of the
                                                         * others start a note on each step, stacked from above; its hits rising
                                                         * into the room they leave */
{
    uint32_t w0 = win_start(t, 16), i, j, n = 0, room = (uint32_t)slot_live(s, KIND_RH, 1);
    int32_t cw = (w - 40) / 16, lx = x + 40, u, hh = h - 4;
    for (j = 0; j < 8u; j++) n += gaps_counts(s, t, j) != 0;
    u = n ? (hh * 2 / 3) / (int32_t)n : 1; if (u > 10) u = 10; if (u < 3) u = 3;
    say(x, y + 2, "OTHERS", ink(0, C1)); say(x, y + h - 10, "IT", C1);
    for (i = 0; i < 16u; i++) {
        uint32_t st = w0 + i, busy = 0;
        int32_t bx = lx + (int32_t)i * cw;
        for (j = 0; j < 8u; j++) if (gaps_counts(s, t, j) && played_at(j, st % (track_len(j) ? track_len(j) : 1u))) {
            box(bx + 1, y + (int32_t)busy * u, cw - 2, u - 1, busy < room ? C2 : C1); busy++;
        }
        if (own_of(t, k, st)) box(bx + 1, y + (int32_t)busy * u + 3, cw - 2, hh - (int32_t)busy * u - 3, C0);
        else box(bx + cw / 2, y + hh - 2, 1, 2, C2);
        if (now_at(t, st)) frame(bx - 1, y - 2, cw + 2, h, C0);
    }
}
#endif
static void pic_lanes(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)   /* FOLLOW, CANON, REPLY */
{
    static const uint8_t BACK[4] = {4, 8, 16, 32};
    uint32_t o = (uint32_t)slot_get(s, KIND_RH, 0) % NTRACK, w0 = win_start(t, 16), lo = track_len(o), i, back = 0;
    uint8_t a[16], b[16], n[16];
    int32_t cw = (w - 40) / 16, lx = x + 40, lh = h >= 60 ? 12 : 7, ya = y + 4, yb = y + h - lh - 2, del = 0;
    char tb[24];
    if (s->type == R_CANON) del = slot_get(s, KIND_RH, 1);
    if (s->type == R_REPLY) back = BACK[(uint32_t)slot_get(s, KIND_RH, 1) % 4u];
    for (i = 0; i < 16u; i++) {
        uint32_t st = w0 + i;
        a[i] = (uint8_t)played_at(o, (st + lo * 8u - back) % (lo ? lo : 1u));
        n[i] = (uint8_t)played_at(o, st % (lo ? lo : 1u));
        b[i] = (uint8_t)own_of(t, k, st);
    }
    num(cat(tb, "TRACK "), o + 1u, 0);
    say(x, ya + lh / 2 - 3, tb, ink(0, C1));
    say(x, yb + lh / 2 - 3, "IT", C1);
    lanes16(lx, ya, 16 * cw, lh, o, a, ink(0, C1), 0);
    lanes16(lx, yb, 16 * cw, lh, t, b, C0, 0);
    for (i = 0; i < 16u; i++) {                         /* what goes from one to the other */
        int32_t x0 = lx + (int32_t)i * cw + cw / 2;
        if (s->type == R_FOLLOW && b[i]) ln(x0, ya + lh + 2, x0, yb - 3, slot_get(s, KIND_RH, 1) ? C2 : C1);
        if (s->type == R_CANON && a[i] && (int32_t)i + del < 16) ln(x0, ya + lh + 2, x0 + del * cw, yb - 3, ink(1, C1));
        if (s->type == R_REPLY && a[i] && !n[i]) ln(x0, ya + lh + 2, x0, yb - 3, C1);
    }
    if (h >= 50) {
        const char *m = s->type == R_FOLLOW ? (slot_get(s, KIND_RH, 1) ? "WHERE IT RESTS" : "WITH IT")
                      : s->type == R_CANON ? 0 : back == 4u ? "A BEAT BACK, WHERE QUIET NOW" : back == 8u ? "HALF A BAR BACK, WHERE QUIET NOW"
                      : back == 16u ? "A BAR BACK, WHERE QUIET NOW" : "TWO BARS BACK, WHERE QUIET NOW";
        if (s->type == R_CANON) { char *p = num(tb, (uint32_t)del, 0); cat(p, del == 1 ? " 16TH LATER" : " 16THS LATER"); m = tb; }
        label(lx + 8, (ya + lh + yb) / 2 - 3, m, ink(1, C1));
    }
}

static void pic_grid(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)   /* LIFE, ANT: 8 rows of 16 */
{
    int32_t cw = w / 16, ch = (h - 2) / 8, r, c, row = s->type == R_LIFE ? slot_get(s, KIND_RH, 1) - 1 : -1;
    uint32_t now = running ? pos[t] % 16u : 99u;
    if (ch < 3) ch = 3;
    for (r = 0; r < 8; r++)
        for (c = 0; c < 16; c++) {
            int32_t bx = x + c * cw, by = y + r * ch;
            if (bit_of(s, (uint32_t)(r * 16 + c))) box(bx + 1, by + 1, cw - 2, ch - 1, r == row ? C0 : ink(0, C1));
            else box(bx + cw / 2, by + ch / 2, 1, 1, C2);
        }
    if (row >= 0) frame(x - 1, y + row * ch, 16 * cw + 2, ch + 1, ink(1, C0));   /* LIFE: the row that plays */
    if (now < 16u) frame(x + (int32_t)now * cw, y - 1, cw, 8 * ch + 2, C1);
    if (s->type == R_ANT) {                             /* the ant, and where it heads */
        int32_t ax = x + (int32_t)(s->notes[0] % 16u) * cw + cw / 2, ay = y + (int32_t)(s->notes[1] % 8u) * ch + ch / 2, d = s->notes[2] % 4u, sz = ch / 2 + 1;
        frame(ax - cw / 2, ay - ch / 2, cw, ch + 1, C0);
        ln(ax, ay, ax + (d == 1 ? sz : d == 3 ? -sz : 0), ay + (d == 0 ? -sz : d == 2 ? sz : 0), C0);
        blob(ax, ay, 2, C0);
    }
}

static void pic_cells(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)   /* now, and what comes */
{
    static uint8_t a[MAXSTEP], b[MAXSTEP];
    uint32_t w0 = win_start(t, 16), len = track_len(t), i, rule = (uint32_t)slot_get(s, KIND_RH, 0) & 255u;
    int32_t cw = w / 16, ch = h / 9 < 5 ? 5 : h / 9, rows = (h - 12) / ch, r;
    char tb[16];
    for (i = 0; i < len; i++) a[i] = (uint8_t)bit_of(s, i);
    for (r = 0; r < rows; r++) {                        /* a pass each: by the RULE, from the line now */
        int32_t by = y + 12 + r * ch;
        for (i = 0; i < 16u && w0 + i < len; i++) {
            if (a[w0 + i]) box(x + (int32_t)i * cw + 1, by, cw - 2, ch - 1, r == 0 ? C0 : ink(0, r < rows - 2 ? C1 : C2));
            if (r == 0 && running && pos[t] == w0 + i) frame(x + (int32_t)i * cw, by - 1, cw, ch + 1, C0);
        }
        for (i = 0; i < len; i++) b[i] = (uint8_t)((rule >> (a[(i + len - 1u) % len] << 2 | a[i] << 1 | a[(i + 1u) % len])) & 1u);
        for (i = 0; i < len; i++) a[i] = b[i];
    }
    say(x, y, "NOW, AND THE PASSES TO COME", C1);
    num(cat(tb, "RULE "), rule, 0);
    tag(x + w, y, tb, ink(0, C0));
}

static void pic_maps(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    static const char *const NM[3] = {"KICK", "SNARE", "HAT"};
    int32_t p = h * 2 / 3 > 70 ? 70 : h * 2 / 3, X = slot_get(s, KIND_RH, 0), Y = slot_get(s, KIND_RH, 1), dr = slot_get(s, KIND_RH, 2), D = slot_get(s, KIND_RH, 3);
    int32_t i, j, px = x + X * (p - 1) / 100, py = y + Y * (p - 1) / 100, lx = x + p + 8 + 30, lw = w - p - 8 - 30, cw = lw / 16, lh = (h - 2) / 3;
    uint32_t w0 = win_start(t, 16), len = track_len(t), inst;
    frame(x, y, p, p, C1);                              /* the map: 9 patterns, X and Y between them */
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) blob(x + i * (p - 1) / 2, y + j * (p - 1) / 2, 1, C1);
    ln(px, y, px, y + p - 1, ink(0, C2)); ln(x, py, x + p - 1, py, ink(1, C2));
    blob(px, py, 3, C0);
    for (inst = 0; inst < 3u; inst++) {                 /* each drum's level at each step; what plays, dark */
        int32_t ly = y + (int32_t)inst * lh, on = dr == 3 || dr == (int32_t)inst;
        say(x + p + 8, ly + lh / 2 - 3, NM[inst], on ? ink(2, C0) : C2);
        for (i = 0; i < 16 && w0 + (uint32_t)i < len; i++) {
            uint32_t st = w0 + (uint32_t)i, lv = maps_level(s, inst, st);
            int32_t bx = lx + i * cw + cw / 2, sz = lv >= 200u ? 3 : lv >= 80u ? 2 : lv ? 1 : 0;
            int hit = lv > 0u && (int32_t)lv * 100 >= (100 - D) * 255;
            if (sz) blob(bx, ly + lh / 2, sz, !on ? C2 : hit ? ink(3, C0) : C1);
            if (on && now_at(t, st)) frame(bx - 4, ly + lh / 2 - 4, 9, 9, C0);
        }
    }
}

static void pic_bytes(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), i, base = seq_pass(t) * len;
    int32_t cw = w / 16, D = slot_get(s, KIND_RH, 3), hh = h - 12, thr = D * 256 / 100;
    char b[24];
    fmt_slot(KIND_RH, s, 0, b);
    say(x, y, b, ink(0, C1));
    for (i = 0; i < 16u && w0 + i < len; i++) {         /* the formula's byte at each step: low enough plays */
        uint32_t v = bytes_value(s, base + w0 + i);
        int32_t bh = (int32_t)v * hh / 255 + 1, bx = x + (int32_t)i * cw;
        if ((int32_t)v < thr) box(bx + 2, y + h - bh, cw - 4, bh, C0); else frame(bx + 2, y + h - bh, cw - 4, bh, C1);
        if (now_at(t, w0 + i)) mark(bx + cw / 2, y + 10);
    }
    {
        int32_t ty = y + h - (thr > 255 ? 255 : thr) * hh / 255;
        for (i = 0; i < (uint32_t)w; i += 3u) box(x + (int32_t)i, ty, 2, 1, ink(3, C1));
    }
}

static void pic_tombola(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t nb = slot_get(s, KIND_RH, 0), i, lh;
    int hit = running && own_of(t, k, pos[t]);
    if (nb < 1) nb = 1;
    if (nb > 4) nb = 4;
    lh = (h - 4) / nb;
    box(x, y, hit ? 4 : 2, h, C0); box(x + w - (hit ? 4 : 2), y, hit ? 4 : 2, h, C0);   /* the walls: they ring when hit */
    for (i = 0; i < nb; i++) {
        int32_t bx = x + 8 + (int32_t)s->notes[i] * (w - 16) / 255, by = y + 2 + i * lh + lh / 2, dir = (s->bits[0] >> i) & 1u ? -1 : 1;
        ln(x + 4, by, x + w - 5, by, C2);
        ln(bx - dir * 12, by, bx - dir * 4, by, ink(1, C1));   /* where it came from (SPEED) */
        blob(bx, by, lh >= 14 ? 4 : 2, ink(0, C0));
    }
}

static void pic_evolve(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), i, tg = (uint32_t)slot_get(s, KIND_RH, 0), fits = 0, n = 0;
    int32_t cw = (w - 44) / 16, lx = x + 44, rh_ = h >= 60 ? 16 : 8, ya = y + 4, yb = y + h - rh_ - 2;
    char b[24];
    say(x, ya + rh_ / 2 - 3, "NOW", C1);
    say(x, yb + rh_ / 2 - 3, "TOWARD", ink(0, C1));
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t st = w0 + i;
        int on = bit_of(s, st), want = tg == 0u ? TR(t)->note[st] <= 127u : tg == 1u ? st % 4u == 2u || st % 4u == 3u
                                       : tg == 2u ? st % 4u == 0u : tg == 3u ? st % 4u == 0u && st % 8u == 0u : st % 16u != 15u;
        int32_t bx = lx + (int32_t)i * cw;
        if (on) box(bx + 1, ya, cw - 2, rh_, C0); else box(bx + cw / 2 - 1, ya + rh_ / 2, 2, 1, C2);
        if (want) frame(bx + 1, yb, cw - 2, rh_, ink(0, C1));
        if (on == want) { box(bx + cw / 2, ya + rh_ + 2, 1, yb - ya - rh_ - 4, C2); fits++; }
        if (now_at(t, st)) frame(bx, ya - 2, cw, rh_ + 4, C0);
        n++;
    }
    if (h >= 44) {
        char *p = num(cat(b, "FITS "), fits, 0);
        num(cat(p, " OF "), n, 0);
        say(lx, (ya + rh_ + yb) / 2 - 3, b, ink(1, C1));
    }
}

static void pic_shadow(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    static const uint8_t CYC[3] = {16, 32, 64};
    uint8_t hit[64];
    uint32_t n = CYC[(uint32_t)slot_get(s, KIND_RH, 0) % 3u], i;
    int32_t cw = w / (int32_t)n, lh = h - 14;
    char b[32];
    rhythm_preview(t, k, hit, n);
    cat(b, n == 16u ? "THE KEYS, A BAR BACK" : n == 32u ? "THE KEYS, TWO BARS BACK" : "THE KEYS, FOUR BARS BACK");
    say(x, y, b, ink(0, C1));
    for (i = 0; i < n; i++) {
        int32_t bx = x + (int32_t)i * cw;
        if (hit[i]) box(bx + (cw > 3 ? 1 : 0), y + 12, cw > 3 ? cw - 2 : cw - 1, lh, C0);
        else box(bx + cw / 2, y + 12 + lh / 2, 1, 1, C2);
        if (i % 16u == 0u) box(bx, y + h - 1, 1, 2, C1);
    }
    if (running) mark(x + (int32_t)(pos[t] % n) * cw + cw / 2, y + 8);
    for (i = 0; i < n && !hit[i]; i++) {}
    if (i == n) label(x + 8, y + h / 2 - 3, "PLAY THE KEYS: IT ECHOES THEM LATER", C1);
}

static void pic_steps(uint32_t t, int32_t x, int32_t y, int32_t w, int32_t h)   /* rhythm STEPS: what's written */
{
    const track_t *tr = TR(t);
    uint32_t w0 = win_start(t, 16), len = track_len(t), i;
    int32_t cw = w / 16, hh = h - 8;
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t st = w0 + i;
        int32_t bx = x + (int32_t)i * cw, bh = tr->vel[st] * hh / 127 + 1;
        if (tr->note[st] <= 127u) {
            box(bx + 2, y + hh - bh, cw - 4, bh, tr->flags[st] & ST_ACCENT ? C0 : C1);
            box(bx + 1, y + h - 4, tr->gate[st] * (cw - 2) / 16 + 1, 3, C0);   /* its length */
        } else box(bx + cw / 2, y + hh, 1, 1, C2);
        if (now_at(t, st)) mark(bx + cw / 2, y);
    }
}

/* ---- the fifth lot: games, a code, orbits ---- */
static float pic_where(uint32_t t)                      /* (steps since PLAY: where the stateless ones are) */
{
    return running ? (float)(seq_pass(t) * track_len(t) + pos[t % NSEQ]) : 0.0f;
}
static void pic_snake(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint32_t cells = s->notes[5] ? s->notes[5] : snake_cells(track_len(t)), bw = cells > 16u ? 8u : 4u, bh = cells / bw, q;
    int32_t cs = w / (int32_t)bw < h / (int32_t)bh ? w / (int32_t)bw : h / (int32_t)bh, ox, oy, dead = s->notes[4] != 0u;
    if (cs > 26) cs = 26;
    ox = x + (w - cs * (int32_t)bw) / 2; oy = y + (h - cs * (int32_t)bh) / 2;
    frame(ox - 2, oy - 2, cs * (int32_t)bw + 4, cs * (int32_t)bh + 4, ink(2, C1));   /* the walls */
    for (q = 0; q < cells; q++) {
        int32_t bx = ox + (int32_t)(q % bw) * cs, by = oy + (int32_t)(q / bw) * cs;
        uint32_t at = snake_at(s, q);
        if (at == 2u) { box(bx + 1, by + 1, cs - 2, cs - 2, C0); box(bx + cs / 2, by + cs / 3, 2, 2, C3); }   /* (its eye) */
        else if (at == 1u) { if (dead) frame(bx + 1, by + 1, cs - 2, cs - 2, C0); else box(bx + 2, by + 2, cs - 4, cs - 4, ink(0, C1)); }
        else if (at == 3u) blob(bx + cs / 2, by + cs / 2, cs >= 12 ? 3 : 2, ink(1, C0));
        else box(bx + cs / 2, by + cs / 2, 1, 1, C2);
        if (running && pos[t % NSEQ] % cells == q) frame(bx, by, cs, cs, C0);
    }
}
static void pic_blocks(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t cw = w / 16, ch = (h - 4) / 8, r, c, ox = x + (w - 16 * cw) / 2;
    uint32_t m = BLOCK[s->notes[0] % 7u][s->notes[1] % 4u], k, burst = s->notes[6] == 0xA5u ? s->notes[4] : 0u;
    if (ch > cw) ch = cw;
    box(ox - 2, y, 1, 8 * ch + 1, C1); box(ox + 16 * cw + 1, y, 1, 8 * ch + 1, C1); box(ox - 2, y + 8 * ch + 1, 16 * cw + 4, 1, C1);
    for (r = 0; r < 8; r++)
        for (c = 0; c < 16; c++) {
            int32_t bx = ox + c * cw, by = y + (7 - r) * ch;
            if (blocks_row(s, (uint32_t)r) >> c & 1u) box(bx + 1, by + 1, cw - 2, ch - 1, r == 0 ? C0 : ink(0, C1));
        }
    if (s->notes[6] == 0xA5u)                           /* the piece falling */
        for (k = 0; k < 16u; k++) if (m >> k & 1u) {
            int32_t cx = (int32_t)s->notes[2] + (int32_t)(k % 4u), cy = (int32_t)s->notes[3] + (int32_t)(k / 4u);
            if (cy < 8 && cx < 16) frame(ox + cx * cw + 1, y + (7 - cy) * ch + 1, cw - 2, ch - 1, C0);
        }
    if (burst) box(ox, y + 7 * ch, 16 * cw, ch + 1, (burst & 2u) ? C0 : C1);   /* a line cleared: the bar of 16ths */
    frame(ox - 1, y + 7 * ch, 16 * cw + 2, ch + 2, ink(1, C0));   /* the row that plays */
    if (running) mark(ox + (int32_t)(pos[t % NSEQ] % 16u) * cw + cw / 2, y + 8 * ch + 3);
}
static void pic_rally(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    float nx, gap, f;
    uint32_t side, cnt;
    int32_t bx, by, pl, pr, i;
    char b[12];
    (void)t;
    rally_state(s, &nx, &gap, &side, &cnt);
    f = gap > 0.0f ? 1.0f - nx / gap : 1.0f;            /* how far across */
    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    for (i = 0; i < h; i += 6) box(x + w / 2, y + i, 1, 3, C2);   /* the net */
    bx = side ? x + 8 + (int32_t)(f * (float)(w - 16)) : x + w - 8 - (int32_t)(f * (float)(w - 16));
    by = y + h / 2 + (int32_t)((float)(h / 3) * bsin((float)(cnt % 7u) * 0.13f + f * 0.5f));
    pl = side ? by - 8 + (int32_t)(cnt % 3u) * 4 : by - 8;   /* (the paddle it heads to waits for it) */
    pr = side ? by - 8 : by - 4 - (int32_t)(cnt % 3u) * 4;
    if (pl < y) pl = y;
    if (pr < y) pr = y;
    if (pl > y + h - 16) pl = y + h - 16;
    if (pr > y + h - 16) pr = y + h - 16;
    box(x, pl, 3, 16, ink(2, C0)); box(x + w - 3, pr, 3, 16, ink(2, C0));
    if (nx > gap * 1.5f && !cnt) label(x + w / 2 - 12, y + 2, "MISS", C0);
    else { b[0] = 0; num(b, cnt, 0); label(x + w / 2 - width(b) / 2, y + 2, b, ink(1, C0)); }
    blob(bx, by, 3, C0);
}
static void pic_morse(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    char wd[10];
    uint32_t n = morse_word(0, s, wd), per, u, unit = (uint32_t)slot_live(s, KIND_RH, 1) % 3u, now;
    int32_t ux, i;
    float q = pic_where(t);
    if (!n) { say(x + w / 2 - 30, y + h / 2 - 4, "NO WORD YET", C1); return; }
    glyphs(x + w / 2 - (int32_t)n * 6, y + 2, wd, ink(0, C0), 2);
    morse_mark(wd, 0, &per);
    now = (uint32_t)(unit == 0u ? q * 2.0f : unit == 1u ? q : q * 0.5f) % (per ? per : 1u);
    ux = (w - 4) / (int32_t)per; if (ux < 1) ux = 1;
    for (u = 0; u < per; u++) {
        uint32_t m = morse_mark(wd, u, &per);
        int32_t bx = x + 2 + (int32_t)u * ux;
        if (m == 1u) box(bx, y + h - 14, ux > 2 ? ux - 1 : 1, 6, C0);
        else if (m == 2u) box(bx, y + h - 14, ux * 3 - 1, 6, ink(2, C0));
        if (running && u == now) { for (i = 0; i < 3; i++) box(bx + ux / 2 - 1 + i - 1, y + h - 5 + i, 3 - 2 * (i > 1), 1, C0); }
    }
}
static void pic_planets(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint32_t n = planets_n(0, s), i, k, marks = (uint32_t)slot_live(s, KIND_RH, 4) % 3u;
    float e = (float)slot_live(s, KIND_RH, 3) * 0.01f, q = pic_where(t), bq = 1.0f - 0.5f * e * e - 0.125f * e * e * e * e;
    int32_t cx = x + w / 2, cy = y + h / 2 + (int32_t)((float)(h / 2) * e * 0.4f), R = (h < w ? h : w) / 2 - 3;
    blob(cx, cy, 3, C0);                                /* the sun */
    if (marks != 1u) box(cx, y, 1, 4, ink(4, C0));      /* the marks: the top; the sides */
    if (marks) { box(x + 2, cy, 4, 1, ink(4, C0)); box(x + w - 6, cy, 4, 1, ink(4, C0)); }
    for (i = 0; i < n; i++) {
        float a = (float)R * (float)(i + 1u) / (float)n, per = planets_period(0, s, i), M, E;
        int32_t px, py;
        for (k = 0; k < 40u; k++) {                     /* its orbit, the sun at a focus, nearest at the top */
            float ph = (float)k / 40.0f;
            box(cx + (int32_t)(a * bq * bsin(ph)), cy - (int32_t)(a * (bcos(ph) - e)), 1, 1, C2);
        }
        M = per > 0.0f ? q / per : 0.0f;
        M -= (float)(uint32_t)M;
        for (E = M, k = 0; k < 4u; k++) E = M + e * bsin(E) * 0.159155f;   /* Kepler's, in turns */
        px = cx + (int32_t)(a * bq * bsin(E)); py = cy - (int32_t)(a * (bcos(E) - e));
        blob(px, py, i == 0u ? 2 : 3, ink(i == 0u ? 2 : 0, C0));
    }
}

static void pic_rhythm(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    switch (s->type) {
    case R_STEPS: pic_steps(t, x, y, w, h); break;
    case R_EUCLID: pic_euclid(t, k, s, x, y, w, h); break;
    case R_RANDOM: pic_random(t, s, x, y, w, h); break;
    case R_TURING: pic_turing(t, s, x, y, w, h); break;
    case R_FOLLOW: case R_CANON: case R_REPLY: pic_lanes(t, k, s, x, y, w, h); break;
    case R_LIFE: case R_ANT: pic_grid(t, s, x, y, w, h); break;
    case R_CELLS: pic_cells(t, s, x, y, w, h); break;
    case R_MAPS: pic_maps(t, s, x, y, w, h); break;
    case R_BYTES: pic_bytes(t, s, x, y, w, h); break;
    case R_TOMBOLA: pic_tombola(t, k, s, x, y, w, h); break;
    case R_EVOLVE: pic_evolve(t, s, x, y, w, h); break;
    case R_SHADOW: pic_shadow(t, k, s, x, y, w, h); break;
    case R_SNAKE: pic_snake(t, s, x, y, w, h); break;
    case R_BLOCKS: pic_blocks(t, s, x, y, w, h); break;
    case R_RALLY: pic_rally(t, s, x, y, w, h); break;
    case R_MORSE: pic_morse(t, s, x, y, w, h); break;
    case R_PLANETS: pic_planets(t, s, x, y, w, h); break;
#ifndef RECESS
    case R_GAPS: pic_gaps(t, k, s, x, y, w, h); break;
#endif
    default: {
        uint8_t hit[16];
        rhythm_preview(t, k, hit, 16);
        lanes16(x, y + h / 4, w, h / 2, t, hit, C0, 0);
        break;
    }
    }
}

/* ---- pitch ---- */
static int32_t ny(uint32_t p, uint32_t lo, uint32_t hi, int32_t y, int32_t h)   /* a note's height in a roll */
{
    if (hi <= lo) hi = lo + 1u;
    if (p < lo) p = lo;
    if (p > hi) p = hi;
    return y + h - 2 - (int32_t)(p - lo) * (h - 4) / (int32_t)(hi - lo);
}
static void keys_v(int32_t x, int32_t y, int32_t h, uint32_t lo, uint32_t hi)   /* a keyboard on its side */
{
    uint32_t p;
    int32_t rh = h / (int32_t)(hi - lo + 1u);
    if (rh < 1) rh = 1;
    box(x + 6, y, 1, h, C2);
    for (p = lo; p <= hi; p++) {
        uint32_t pc = p % 12u;
        int32_t yy = ny(p, lo, hi, y, h);
        if (pc == 1u || pc == 3u || pc == 6u || pc == 8u || pc == 10u) box(x, yy - rh / 2, 5, rh > 1 ? rh - 1 : 1, C1);
        else if (pc == 0u) { box(x, yy, 6, 1, C0); }
    }
}
static void wide(uint32_t *lo, uint32_t *hi, uint32_t span)   /* at least span semitones, round the middle */
{
    if (*lo > *hi) { *lo = 60u; *hi = 72u; }
    if (*hi - *lo < span) { uint32_t m = (*lo + *hi) / 2u; *lo = m > span / 2u ? m - span / 2u : 0u; *hi = *lo + span; }
    if (*hi > 127u) { *hi = 127u; }
}
static void notes16(uint32_t t, const uint8_t *src, uint8_t *n)   /* the 16 in view of a per-step array */
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), i;
    for (i = 0; i < 16u; i++) n[i] = w0 + i < len ? src[(w0 + i) % MAXSTEP] : REST;
}
static void spread(const uint8_t *n, uint32_t cnt, uint32_t *lo, uint32_t *hi)
{
    uint32_t i;
    for (i = 0; i < cnt; i++) if (n[i] <= 127u) { if (n[i] < *lo) *lo = n[i]; if (n[i] > *hi) *hi = n[i]; }
}
static void roll(uint32_t t, const uint8_t *n, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t lo, uint32_t hi, uint16_t c, int join)
{
    uint32_t w0 = win_start(t, 16), i;
    int32_t cw = w / 16, px = -1, py = 0;
    for (i = 0; i < 16u; i++) {
        int32_t bx = x + (int32_t)i * cw, by;
        if (n[i] > 127u) { px = -1; continue; }
        by = ny(n[i], lo, hi, y, h);
        if (join && px >= 0) ln(px, py, bx + cw / 2, by, C1);
        box(bx + 1, by - 1, cw - 2, 3, c);
        if (c == C0 && now_at(t, w0 + i)) frame(bx - 1, by - 4, cw + 2, 9, C0);
        px = bx + cw / 2; py = by;
    }
}
static void hline(int32_t x, int32_t y, int32_t w, uint16_t c) { int32_t i; for (i = 0; i < w; i += 3) box(x + i, y, 2, 1, c); }
static char *note_at(char *b, uint32_t p) { return (char *)note_name(p, b); }

static void pic_changes(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)   /* the rows, the treble's line */
{
    uint32_t meth = (uint32_t)slot_live(s, KIND_PI, 0), bells = (uint32_t)slot_live(s, KIND_PI, 1), hit = running ? seq_hits(t) : 0u, m, r0, r, i;
    uint8_t row[8];
    int32_t rh = (h - 2) / 9, cw, lx = -1, ly = 0;
    char b[2] = {0, 0};
    m = changes_row(s, meth, bells, 0, row);
    cw = (w - 20) / (int32_t)(m ? m : 1u); if (cw > 22) cw = 22;
    r0 = hit / (m ? m : 1u);
    r0 = r0 > 4u ? r0 - 4u : 0u;
    for (r = 0; r < 9u; r++) {
        int32_t ry = y + (int32_t)r * rh, now = running && r0 + r == hit / m;
        changes_row(s, meth, bells, r0 + r, row);
        for (i = 0; i < m; i++) {
            int32_t bx = x + 10 + (int32_t)i * cw;
            b[0] = (char)('1' + row[i]);
            if (row[i] == 0u) {                         /* the treble: its line */
                if (lx >= 0) ln(lx, ly, bx + 2, ry + 3, ink(0, C0));
                lx = bx + 2; ly = ry + 3;
            }
            say(bx, ry, b, now && i == hit % m ? C0 : row[i] == 0u ? ink(0, C0) : C1);
            if (now && i == hit % m) frame(bx - 2, ry - 2, 10, 11, C0);
        }
    }
}
static void pic_digits(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    static const char *const NN[NDIGITS] = {"PI", "E", "GOLDEN", "ROOT 2", "ROOT 3", "1/7", "1/13", "1/17", "1/19", "22/7"};
    uint32_t num = (uint32_t)slot_live(s, KIND_PI, 0) % NDIGITS, h0 = running ? seq_hits(t) : 0u, idx = digits_index(0, s, h0), i, lo = 127u, hi = 0u;
    uint8_t mine[16];
    char b[2] = {0, 0};
    glyphs(x + 4, y, NN[num], ink(0, C0), 2);
    for (i = 0; i < 17u; i++) {                         /* the digits round the one now */
        uint32_t j = idx + i >= 8u ? idx + i - 8u : 0u;
        int32_t bx = x + 4 + (int32_t)i * 13;
        if (idx + i < 8u) continue;
        b[0] = (char)('0' + digits_at(num, j));
        if (i == 8u) { box(bx - 2, y + 22, 11, 13, C0); glyphs(bx, y + 24, b, C3, 1); }
        else say(bx, y + 24, b, i < 8u ? C2 : C1);
    }
    notes16(t, own_note[PR(t)][k], mine);
    spread(mine, 16, &lo, &hi); wide(&lo, &hi, 12u);
    roll(t, mine, x + 10, y + 40, w - 10, h - 40, lo, hi, C0, 1);
}
static void pic_tunes(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)   /* the whole tune, a roll */
{
    uint32_t tn = (uint32_t)slot_live(s, KIND_PI, 0) % NTUNE, n = tune_len(tn), j, tot = 0, at = 0, cnt = 0, now, k = 0;
    int32_t lo = 99, hi = -99, deg, alt;
    for (j = 0; j < n; j++) {
        uint32_t d = tune_note(tn, j, &deg, &alt);
        tot += tune_dur(tn, j);
        if (d) { cnt++; if (deg < lo) lo = deg; if (deg > hi) hi = deg; }
    }
    if (!cnt || !tot) return;
    if (hi - lo < 7) { lo -= (7 - (hi - lo)) / 2; hi = lo + 7; }
    now = running ? seq_hits(t) % cnt : 0xFFFFu;
    if ((uint32_t)slot_live(s, KIND_PI, 3) & 1u) now = cnt - 1u - now % cnt;
    label(x + 4, y, TUNE_NAME[tn], ink(0, C0));
    for (j = 0; j < n; j++) {
        uint32_t d = tune_note(tn, j, &deg, &alt);
        int32_t bx = x + (int32_t)(at * (uint32_t)w / tot), bw = (int32_t)(tune_dur(tn, j) * (uint32_t)w / tot), by;
        if (d) {
            by = y + h - 4 - (deg - lo) * (h - 16) / (hi - lo);
            if (k == now) { box(bx, by - 2, bw > 2 ? bw - 1 : 1, 5, C0); frame(bx - 1, by - 4, bw + 1, 9, C0); }
            else box(bx, by - 1, bw > 2 ? bw - 1 : 1, 3, alt ? ink(1, C0) : ink(1, C1));
            k++;
        }
        at += tune_dur(tn, j);
    }
}

static void pic_pitch(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint8_t mine[16], other[16];
    uint32_t lo = 127u, hi = 0u, i, w0 = win_start(t, 16);
    int32_t rx = x + 10, rw = w - 10;
    char b[40], b2[8];
    notes16(t, own_note[PR(t)][k], mine);
    switch (s->type) {
    case P_RANDOM: case P_TURING: case P_DRUNK: case P_BYTES: case P_EVOLVE: case P_CHAOS: {
        uint32_t a = s->type == P_RANDOM ? 0u : s->type == P_BYTES ? 3u : 2u;
        int32_t l = slot_get(s, KIND_PI, a), r = slot_get(s, KIND_PI, a + 1u);
        uint32_t L = (uint32_t)(l < r ? l : r), R = (uint32_t)(l < r ? r : l);
        lo = L > 2u ? L - 2u : 0u; hi = R + 2u; wide(&lo, &hi, 12u);
        if (s->type == P_CHAOS) {                       /* the Lorenz attractor: where it goes from here */
            union { float f[3]; uint8_t c[12]; } v;
            float px, pz;
            int32_t ax = x + 2, aw = w / 2 - 4, j, axis = slot_get(s, KIND_PI, 1) % 3;
            for (j = 0; j < 12; j++) v.c[j] = s->notes[j];
            for (j = 0; j < 3; j++) if (!(v.f[j] == v.f[j]) || v.f[j] > 100.0f || v.f[j] < -100.0f) { v.f[0] = 0.1f; v.f[1] = 0.0f; v.f[2] = 0.0f; }
            for (j = 0; j < 500; j++) {
                if (v.f[0] > 60.0f || v.f[0] < -60.0f || v.f[2] > 80.0f || v.f[2] < -10.0f || v.f[1] > 80.0f || v.f[1] < -80.0f) break;
                float dx = 10.0f * (v.f[1] - v.f[0]), dy = v.f[0] * 28.0f - v.f[0] * v.f[2] - v.f[1], dz = v.f[0] * v.f[1] - 2.6667f * v.f[2];
                if (j == 0) { px = v.f[0]; pz = v.f[2]; blob(ax + aw / 2 + (int32_t)(px * (float)aw / 44.0f), y + h - 4 - (int32_t)(pz * (float)(h - 8) / 52.0f), 3, C0); }
                v.f[0] += dx * 0.008f; v.f[1] += dy * 0.008f; v.f[2] += dz * 0.008f;
                box(ax + aw / 2 + (int32_t)(v.f[0] * (float)aw / 44.0f), y + h - 4 - (int32_t)(v.f[2] * (float)(h - 8) / 52.0f), 1, 1, j < 120 ? C0 : C1);
            }
            say(ax, y, axis == 0 ? "PLAYS ITS X" : axis == 1 ? "PLAYS ITS Y" : "PLAYS ITS Z", ink(1, C1));
            rx = x + w / 2 + 12; rw = w / 2 - 12;
        }
        keys_v(rx - 10, y, h, lo, hi);
        hline(rx, ny(L, lo, hi, y, h) + 2, rw, ink(a, C1));
        hline(rx, ny(R, lo, hi, y, h) - 2, rw, ink(a + 1u, C1));
        if (s->type == P_RANDOM) {                      /* its middle (BIAS) and how far round it (SPREAD) */
            int32_t bias = slot_get(s, KIND_PI, 3), sp = slot_get(s, KIND_PI, 4);
            uint32_t ctr = L + (R - L) * (uint32_t)bias / 100u, half = (R - L) * (uint32_t)sp / 200u;
            int32_t y0 = ny(ctr + half > R ? R : ctr + half, lo, hi, y, h), y1 = ny(ctr < L + half ? L : ctr - half, lo, hi, y, h);
            frame(rx, y0, rw, y1 - y0 + 1, ink(4, C2));
            ln(rx, ny(ctr, lo, hi, y, h), rx + rw - 1, ny(ctr, lo, hi, y, h), ink(3, C2));
            notes16(t, s->notes, other);
            roll(t, other, rx, y, rw, h, lo, hi, C1, 0);
            cat(num(cat(b, "KEEPS "), (uint32_t)slot_get(s, KIND_PI, 2), 0), "%");
            tag(x + w, y, b, ink(2, C1));
        }
        if (s->type == P_TURING) {                      /* its register */
            int32_t len = slot_get(s, KIND_PI, 0), bw;
            uint32_t reg = (uint32_t)s->bits[0] | (uint32_t)s->bits[1] << 8;
            if (len < 2) len = 2;
            bw = (rw / 2) / len;
            for (i = 0; i < (uint32_t)len; i++) {
                if ((reg >> i) & 1u) box(rx + (int32_t)i * bw, y, bw - 1, 6, ink(0, C0)); else frame(rx + (int32_t)i * bw, y, bw - 1, 6, ink(0, C1));
            }
            cat(num(cat(b, "SLIPS "), (uint32_t)(100 - slot_get(s, KIND_PI, 1)), 0), "%");
            tag(x + w, y, b, ink(1, C1));
        }
        if (s->type == P_DRUNK) {                       /* where it stands, and how far a step goes */
            int32_t st = slot_get(s, KIND_PI, 0), yy = ny(s->bits[0], lo, hi, y, h), dy = st * (h - 4) / (int32_t)(hi - lo);
            ln(x + w - 4, yy - dy, x + w - 4, yy + dy, ink(0, C0));
            box(x + w - 7, yy - dy, 7, 1, ink(0, C0)); box(x + w - 7, yy + dy, 7, 1, ink(0, C0));
            cat(num(cat(b, "STEPS "), (uint32_t)slot_get(s, KIND_PI, 1), 0), "% OF THE TIME");
            say(rx, y, b, ink(1, C1));
            rw -= 10;
        }
        if (s->type == P_BYTES) { fmt_slot(KIND_PI, s, 0, b); say(rx, y, b, ink(0, C1)); }
        if (s->type == P_EVOLVE) {                      /* toward: the line it wants */
            int32_t tg = slot_get(s, KIND_PI, 0), j;
            for (j = 0; j < 16; j++) {
                uint32_t want = tg == 1 ? L + (R - L) * (uint32_t)j / 15u : tg == 2 ? R - (R - L) * (uint32_t)j / 15u
                              : tg == 3 ? L + (R - L) * (uint32_t)(j < 8 ? j : 15 - j) / 7u : tg == 4 ? (L + R) / 2u
                              : TR(t)->note[(w0 + (uint32_t)j) % MAXSTEP];
                if (want <= 127u) box(rx + j * (rw / 16) + rw / 32, ny(want, lo, hi, y, h), 2, 1, ink(0, C1));
            }
            fmt_slot(KIND_PI, s, 0, b2);
            cat(cat(b, "TOWARD "), b2);
            say(rx, y, b, ink(0, C1));
            notes16(t, s->notes, other);
            roll(t, other, rx, y, rw, h, lo, hi, C1, 0);
        }
        roll(t, mine, rx, y, rw, h, lo, hi, C0, s->type == P_DRUNK || s->type == P_CHAOS);
        break;
    }
    case P_FOLLOW: case P_CANON: case P_REPLY: case P_COUNTER: {   /* the other track's notes, and its own, moved */
        static const uint8_t BACK[4] = {4, 8, 16, 32};
        uint32_t o = (uint32_t)slot_get(s, KIND_PI, 0) % NTRACK, lo2 = track_len(o), back = 0;
        int32_t semi = s->type == P_FOLLOW ? slot_get(s, KIND_PI, 1) : s->type == P_COUNTER ? 0 : slot_get(s, KIND_PI, 2);
        if (s->type == P_CANON) back = (uint32_t)slot_get(s, KIND_PI, 1);
        if (s->type == P_REPLY) back = BACK[(uint32_t)slot_get(s, KIND_PI, 1) % 4u];
        for (i = 0; i < 16u; i++) other[i] = disp[o][(w0 + i + lo2 * 8u - back) % (lo2 ? lo2 : 1u)].played;
        spread(other, 16, &lo, &hi); spread(mine, 16, &lo, &hi);
        wide(&lo, &hi, 12u);
        keys_v(x, y + 10, h - 10, lo, hi);
        roll(t, other, rx, y + 10, rw, h - 10, lo, hi, ink(0, C1), 0);
        roll(t, mine, rx, y + 10, rw, h - 10, lo, hi, C0, 0);
        if (s->type == P_COUNTER) cat(num(cat(b, "AGAINST TRACK "), o + 1u, 0), slot_get(s, KIND_PI, 1) ? ", BELOW IT" : ", ABOVE IT");
        else { char *q = num(cat(b, "TRACK "), o + 1u, 0); q = cat(q, semi > 0 ? ", +" : semi < 0 ? ", -" : ", ");
               q = num(q, (uint32_t)(semi < 0 ? -semi : semi), 0); cat(q, " SEMITONES"); }
        if (back) { char *q = b; while (*q) q++; cat(num(cat(q, ", "), back, 0), " 16THS BACK"); }
        say(x, y, b, ink(0, C1));
        break;
    }
    case P_CHORDS: case P_TONNETZ: {
        int32_t ch[4], j, sev = chords_four(s);
        uint16_t lit = 0;
        chord_now(t, s, ch);
        for (j = 0; j < 4; j++) if (j < 3 || sev) lit = (uint16_t)(lit | 1u << (((ch[j] % 12) + 12) % 12));
        if (s->type == P_TONNETZ) {                     /* the lattice: fifths across, thirds up; the triad on it */
            static const char *const PC[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
            int32_t dx = w / 8, dy = (h - 4) / 4, col, row, bi = 3, bj = 1, best = 999, minor = ((ch[1] - ch[0]) % 12 + 12) % 12 == 3;
            uint32_t root = (uint32_t)(((ch[0] % 12) + 12) % 12);
            for (row = minor ? 1 : 0; row < (minor ? 4 : 3); row++) for (col = 0; col < 6; col++) {   /* (room for its triangle) */
                uint32_t pc = (uint32_t)((60 + 7 * col + 4 * row - 7 * 3 - 4 * 1) % 12);
                int32_t d = (col - 3) * (col - 3) + (row - 1) * (row - 1);
                if (pc == root && d < best) { best = d; bi = col; bj = row; }
            }
            {
                int32_t x0 = x + dx / 2, y0 = y + h - dy / 2 - 2;
                int32_t ax = x0 + bi * dx + bj * dx / 2, ay = y0 - bj * dy;
                int32_t fx = ax + dx, fy = ay;
                int32_t tx = minor ? x0 + (bi + 1) * dx + (bj - 1) * dx / 2 : x0 + bi * dx + (bj + 1) * dx / 2;   /* the third: */
                int32_t ty = minor ? ay + dy : ay - dy;         /* up a row (major), down (minor) */
                ln(ax, ay, fx, fy, ink(0, C0)); ln(fx, fy, tx, ty, ink(0, C0)); ln(tx, ty, ax, ay, ink(0, C0));
                for (row = 0; row < 4; row++) for (col = 0; col < 8; col++) {
                    uint32_t pc = (uint32_t)((60 + 7 * col + 4 * row - 7 * 3 - 4 * 1) % 12);
                    int32_t nx = x0 + col * dx + row * dx / 2, nyy = y0 - row * dy;
                    int on = (col == bi && row == bj) || (col == bi + 1 && row == bj) || (col == (minor ? bi + 1 : bi) && row == (minor ? bj - 1 : bj + 1));
                    if (nx > x + w - 6) continue;
                    if (on) { box(nx - 7, nyy - 5, 15, 11, C0); say(nx - width(PC[pc]) / 2, nyy - 3, PC[pc], C3); }
                    else say(nx - width(PC[pc]) / 2, nyy - 3, PC[pc], (lit >> pc) & 1u ? C0 : C2);
                }
            }
            fmt_slot(KIND_PI, s, 0, b2);
            cat(cat(b, "MOVES "), b2);
            say(x, y, b, ink(0, C1));
        } else {                                        /* the progression, and the chord on a keyboard */
            uint8_t deg[12];
            static const char *const RN[8] = {"", "I", "II", "III", "IV", "V", "VI", "VII"};
            uint32_t now, n = chords_prog(t, s, deg, &now), kw = 0;
            int32_t bw = n > 6u ? 28 : 36;              /* (WRITTEN: up to 8, narrower) */
            int32_t kx = x, ky = y + 22, kh = h - 22, wk = w / 15, p0 = (ch[0] / 12) * 12, j2;
            {   /* the chord's notes, by name */
                char *q = b;
                int32_t q2;
                b[0] = 0;
                for (q2 = 0; q2 < 4; q2++) if (q2 < 3 || sev) { note_at(b2, (uint32_t)ch[q2]); q = cat(cat(q, b2), " "); }
                tag(x + w, y + 4, b, C0);
            }
            for (i = n > 8u ? (now > 3u ? (now - 3u < n - 8u ? now - 3u : n - 8u) : 0u) : 0u; i < n; i++) {   /* (past 8: the
                                                         * 8 round the one now) */
                int32_t bx = x + (int32_t)(i - (n > 8u ? (now > 3u ? (now - 3u < n - 8u ? now - 3u : n - 8u) : 0u) : 0u)) * bw;
                if (bx + bw > x + w + 4) break;
                const char *rn = deg[i] >= 16u ? ROOT_NAME[(key_now + deg[i] - 16u) % 12u] : RN[deg[i] % 8u];   /* (borrowed: its name) */
                if (i == now) { box(bx, y, bw - 4, 14, C0); say(bx + (bw - 4) / 2 - width(rn) / 2, y + 4, rn, C3); }
                else { frame(bx, y, bw - 4, 14, ink(0, C1)); say(bx + (bw - 4) / 2 - width(rn) / 2, y + 4, rn, ink(0, C1)); }
            }
            for (j2 = 0; j2 < 15; j2++) {               /* two octaves of white keys from the chord's octave */
                static const uint8_t WK[7] = {0, 2, 4, 5, 7, 9, 11};
                int32_t p = p0 + 12 * (j2 / 7) + WK[j2 % 7], on = 0, q;
                for (q = 0; q < 4; q++) if ((q < 3 || sev) && ch[q] == p) on = 1;
                if (on) { box(kx + j2 * wk + 1, ky, wk - 2, kh, C0); box(kx + j2 * wk + wk / 2 - 1, ky + kh - 6, 3, 3, C3); }
                else frame(kx + j2 * wk, ky, wk + 1, kh, C1);
                kw++;
            }
            for (j2 = 0; j2 < 14; j2++) {               /* the black keys on top */
                static const uint8_t BK_[7] = {1, 3, 0, 6, 8, 10, 0};
                int32_t bk = BK_[j2 % 7], p = p0 + 12 * (j2 / 7) + bk, on = 0, q;
                if (!bk) continue;
                for (q = 0; q < 4; q++) if ((q < 3 || sev) && ch[q] == p) on = 1;
                box(kx + j2 * wk + wk * 2 / 3, ky, wk * 2 / 3, kh * 3 / 5, on ? C0 : C2);
                if (on) box(kx + j2 * wk + wk, ky + kh * 3 / 5 - 6, 2, 3, C3);
            }
            (void)kw;
        }
        break;
    }
    case P_LISTEN: {                                    /* its chord: where from, its name, its notes on an octave */
        static const char *const FROM[3] = {"FROM THE KEYS ON THIS TRACK", "FROM MIDI, CHANNEL ", "FROM ALL THE TRACKS"};
        uint32_t src = (uint32_t)slot_get(s, KIND_PI, 0), root, mask;
        int32_t kw = w / 12, ky = y + 40, j;
        if (src >= 3u) num(cat(b, "FROM TRACK "), src - 2u, 0);
        else if (src == 1u) num(cat(b, FROM[1]), (uint32_t)slot_get(s, KIND_PI, 1), 0);
        else cat(b, FROM[src]);
        say(x, y, b, ink(0, C1));
        if (!listen_of(s, &root, &mask)) {
            say(x, y + 18, src == 0u ? "PLAY A CHORD ON THE KEYS" : src == 1u ? "PLAY A CHORD ON THAT CHANNEL" : "IT WAITS FOR A CLEAR CHORD", C0);
            root = chord_root % 12u; mask = chord_mask;
        } else {
            chord_name(root, mask, b);
            if (width(b) * 2 <= w) glyphs(x, y + 14, b, C0, 2); else say(x, y + 18, b, C0);
        }
        for (j = 0; j < 12; j++) {                      /* an octave from C: its notes lit, the root marked */
            int blk = j == 1 || j == 3 || j == 6 || j == 8 || j == 10;
            if (mask >> j & 1u) { box(x + j * kw + 1, ky, kw - 2, h - 40, C0); if ((uint32_t)j == root) box(x + j * kw + kw / 2 - 2, ky + h - 48, 4, 4, C3); }
            else frame(x + j * kw + 1, ky, kw - 2, h - 40, blk ? C1 : C2);
            say(x + j * kw + kw / 2 - width(ROOT_NAME[j]) / 2, ky - 9, ROOT_NAME[j], mask >> j & 1u ? C0 : C2);
        }
        break;
    }
    case P_MARKOV: {                                    /* what follows what in the notes you wrote */
        uint8_t ds[8], cnt[8][8], seq[MAXSTEP];
        uint32_t nd = 0, n = 0, len = track_len(t), a, c2, mx = 1;
        int32_t cs;
        for (i = 0; i < len; i++) if (TR(t)->note[i] <= 127u) seq[n++] = TR(t)->note[i];
        for (i = 0; i < n; i++) { for (a = 0; a < nd && ds[a] != seq[i]; a++) {} if (a == nd && nd < 8u) ds[nd++] = seq[i]; }
        for (a = 0; a < nd; a++) for (c2 = a + 1u; c2 < nd; c2++) if (ds[c2] < ds[a]) { uint8_t q = ds[a]; ds[a] = ds[c2]; ds[c2] = q; }
        for (a = 0; a < 8u; a++) for (c2 = 0; c2 < 8u; c2++) cnt[a][c2] = 0;
        for (i = 0; i < n; i++) {
            uint32_t f = 9, to = 9;
            for (a = 0; a < nd; a++) { if (ds[a] == seq[i]) f = a; if (ds[a] == seq[(i + 1u) % n]) to = a; }
            if (f < 8u && to < 8u && ++cnt[f][to] > mx) mx = cnt[f][to];
        }
        if (!nd) { say(x, y + h / 2 - 3, "WRITE SOME NOTES IN SEQ: IT LEARNS FROM THEM", C1); break; }
        cs = (h - 12) / (int32_t)nd; if (cs > 12) cs = 12;
        say(x, y, "FROM", C1); say(x + 34 + (int32_t)nd * cs + 4, y + 12, "TO", C1);
        for (a = 0; a < nd; a++) {
            int32_t ry = y + 12 + (int32_t)a * cs, cur = s->bits[0] == ds[a];
            note_at(b2, ds[a]);
            if (cur) box(x, ry, 30, cs - 1, C0);
            say(x + 2, ry + cs / 2 - 3, b2, cur ? C3 : C1);
            for (c2 = 0; c2 < nd; c2++) {
                uint32_t v = cnt[a][c2];
                int32_t cx = x + 34 + (int32_t)c2 * cs;
                if (!v) box(cx + cs / 2, ry + cs / 2, 1, 1, C2);
                else box(cx + 1, ry + 1, cs - 2, cs - 2, v * 3u >= mx * 2u ? C0 : v * 3u >= mx ? C1 : C2);
            }
        }
        {   /* and what it plays */
            int32_t lx = x + 34 + (int32_t)nd * cs + 30;
            lo = 127u; hi = 0u; spread(mine, 16, &lo, &hi); wide(&lo, &hi, 12u);
            roll(t, mine, lx, y + 22, x + w - lx, h - 22, lo, hi, C0, 1);
            cat(cat(b, slot_get(s, KIND_PI, 0) >= 2 ? "TWO BACK" : "ONE BACK"), "");
            tag(x + w, y, b, ink(0, C1));
        }
        break;
    }
    case P_ENDLESS: {                                   /* Norgard's series: s(2n) = -s(n), s(2n+1) = s(n) + 1 */
        int32_t seed = slot_get(s, KIND_PI, 0), base = slot_get(s, KIND_PI, 2), range = slot_get(s, KIND_PI, 3), cx2, j, bwid = w / 32;
        int32_t mid = y + h / 2 + 4;
        hline(x, mid, w, C2);
        for (j = 0; j < 32; j++) {
            uint32_t nn = (uint32_t)(seed * 16 + j), kk;
            int32_t v = 0;
            for (kk = 32u; kk-- > 0u;) if ((nn >> kk) || v) v = (nn >> kk) & 1u ? v + 1 : -v;
            cx2 = x + j * bwid;
            if (v > 0) box(cx2 + 1, mid - v * (h / 2 - 8) / 8, bwid - 2, v * (h / 2 - 8) / 8, j < 16 ? ink(0, C0) : C1);
            else if (v < 0) box(cx2 + 1, mid + 1, bwid - 2, -v * (h / 2 - 8) / 8, j < 16 ? ink(0, C0) : C1);
            else box(cx2 + 1, mid - 1, bwid - 2, 3, C1);
        }
        note_at(b2, (uint32_t)base);
        num(cat(cat(cat(b, "AROUND "), b2), ", SEMITONES +-"), (uint32_t)range, 0);
        say(x, y, b, ink(2, C1));
        break;
    }
    case P_GROW: {                                      /* the melody the rules grew, all of it */
        uint32_t n = s->bits[0] ? s->bits[0] : 1u;
        int32_t px = -1, py = 0;
        lo = 127u; hi = 0u; spread(s->notes, n > 128u ? 128u : n, &lo, &hi); wide(&lo, &hi, 12u);
        for (i = 0; i < n && i < 128u; i++) {
            int32_t bx = x + (int32_t)i * (w - 2) / (int32_t)n, by = ny(s->notes[i], lo, hi, y + 12, h - 12);
            if (px >= 0) ln(px, py, bx, by, C1);
            blob(bx, by, n <= 32u ? 2 : 1, C0);
            px = bx; py = by;
        }
        { char *q = num(b, n, 0); q = cat(q, " NOTES, GROWN "); q = num(q, (uint32_t)slot_get(s, KIND_PI, 1), 0); cat(q, " TIMES"); }
        say(x, y, b, ink(1, C1));
        break;
    }
    case P_CHANGES: pic_changes(t, s, x, y, w, h); break;
    case P_DIGITS: pic_digits(t, k, s, x, y, w, h); break;
    case P_TUNES: pic_tunes(t, s, x, y, w, h); break;
    default: {                                          /* STEPS, SHADOW: the notes it gives */
        spread(mine, 16, &lo, &hi);
        if (s->type == P_STEPS) { notes16(t, TR(t)->note, other); spread(other, 16, &lo, &hi); }
        wide(&lo, &hi, 12u);
        keys_v(x, y, h, lo, hi);
        if (s->type == P_STEPS) roll(t, other, rx, y, rw, h, lo, hi, C2, 0);
        roll(t, mine, rx, y, rw, h, lo, hi, C0, 1);
        if (lo <= hi && mine[0] > 127u && s->type == P_SHADOW) label(rx + 8, y + h / 2 - 3, "PLAY THE KEYS: IT ECHOES THEM LATER", C1);
        break;
    }
    }
}

/* ---- FX ---- */
static void knobline(uint32_t kind, const slot_t *s, uint32_t from, uint32_t n, char *b)   /* "NAME VALUE, NAME VALUE" */
{
    const mod_info_t *mi = slot_info(kind, s->type);
    uint32_t i;
    char *p = b, v[16];
    *p = 0;
    for (i = from; i < from + n && i < mi->np; i++) {
        if (p != b) p = cat(p, ", ");
        fmt_slot(kind, s, i, v);
        p = cat(cat(cat(p, mi->p[i].name), " "), v);
    }
}
static void fx_roll(uint32_t t, uint32_t k, int32_t x, int32_t y, int32_t w, int32_t h)   /* the notes in (outline), out (dark) */
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), i, lo = 127u, hi = 0u;
    int32_t cw = w / 16;
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t st = w0 + i;
        if (fx_did[PR(t)][k][st] == FD_NONE) continue;
        if (fx_from[PR(t)][k][st] <= 127u) { if (fx_from[PR(t)][k][st] < lo) lo = fx_from[PR(t)][k][st]; if (fx_from[PR(t)][k][st] > hi) hi = fx_from[PR(t)][k][st]; }
        if (fx_to[PR(t)][k][st] <= 127u) { if (fx_to[PR(t)][k][st] < lo) lo = fx_to[PR(t)][k][st]; if (fx_to[PR(t)][k][st] > hi) hi = fx_to[PR(t)][k][st]; }
    }
    if (lo > hi) { label(x + 8, y + h / 2 - 3, "NOTHING THROUGH IT YET", C1); return; }
    wide(&lo, &hi, 12u);
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t st = w0 + i, d = fx_did[PR(t)][k][st], a = fx_from[PR(t)][k][st], b = fx_to[PR(t)][k][st];
        int32_t bx = x + (int32_t)i * cw, ya = a <= 127u ? ny(a, lo, hi, y, h) : 0, yb = b <= 127u ? ny(b, lo, hi, y, h) : 0;
        if (d == FD_NONE) continue;
        if (a <= 127u && d != FD_ADDED) frame(bx + 1, ya - 2, cw - 2, 5, C1);
        if (d == FD_DROPPED) { ln(bx + 1, ya - 4, bx + cw - 2, ya + 4, C0); ln(bx + 1, ya + 4, bx + cw - 2, ya - 4, C0); continue; }
        if (b <= 127u) box(bx + 2, yb - 1, cw - 4, 3, d == FD_ADDED ? C1 : C0);
        if (d == FD_ADDED && b <= 127u) { box(bx + cw / 2, yb - 5, 1, 3, C0); box(bx + cw / 2 - 1, yb - 4, 3, 1, C0); }
        if (d == FD_MORE && b <= 127u) box(bx + 2, yb + 3, cw - 4, 1, C0);
        if (d == FD_CHANGED && a <= 127u && b <= 127u && ya != yb) ln(bx + cw / 2, ya + (yb > ya ? 3 : -3), bx + cw / 2, yb + (yb > ya ? -2 : 2), C1);
        if (now_at(t, st)) frame(bx - 1, (b <= 127u ? yb : ya) - 4, cw + 2, 9, C0);
    }
}
static void fx_map(uint32_t t, int32_t x, int32_t y, int32_t w, int32_t h)   /* order FX: as it goes, what plays */
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), i;
    int32_t cw = (w - 40) / 16, lx = x + 40;
    say(x, y + 2, "GOES", C1); say(x, y + h - 8, "PLAYS", C1);
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t f = played_from[t][w0 + i] % (len ? len : 1u);
        int32_t ax = lx + (int32_t)i * cw + cw / 2;
        box(ax - 2, y + 2, 5, 5, now_at(t, w0 + i) ? C0 : C1);
        if (f >= w0 && f < w0 + 16u) {
            int32_t bx = lx + (int32_t)(f - w0) * cw + cw / 2;
            ln(ax, y + 9, bx, y + h - 11, f == w0 + i ? C2 : C0);
            box(bx - 2, y + h - 9, 5, 5, TR(t)->note[f] <= 127u ? C0 : C1);
        }
    }
}
static void timeline(int32_t x, int32_t y, int32_t w, int32_t steps)   /* a short stretch of time, step marks */
{
    int32_t i;
    box(x, y, w, 1, C1);
    for (i = 0; i <= steps; i++) box(x + i * (w - 1) / steps, y - 3, 1, 7, C1);
}
static void tick(int32_t x, int32_t y, int32_t hgt, uint16_t c) { box(x - 1, y - hgt, 3, hgt, c); }

/* ---- the fifth lot's FX: BUILD's ramp, TRADE's turns, JACKPOT's reels ---- */
static void pic_build(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    static const uint8_t EV[4] = {4, 8, 16, 32};
    uint32_t cyc = 16u * EV[(uint32_t)slot_live(s, KIND_FX, 0) % 4u], q, in, gap, ph, now = running ? seq_where(t) % cyc : 0xFFFFu;
    int32_t base = y + h - 6, px;
    for (q = 0; q < cyc; q++) {                         /* each step: its height in the build, the gap empty */
        int32_t bx = x + (int32_t)(q * (uint32_t)w / cyc), bw = (int32_t)((q + 1u) * (uint32_t)w / cyc) - (bx - x), bh;
        ph = build_phase(0, s, q, &in, &gap);
        if (gap) { if (q % 2u == 0u) box(bx, base, bw > 1 ? bw - 1 : 1, 1, C2); continue; }
        bh = in ? 2 + (int32_t)ph * (h - 14) / 100 : 2;
        box(bx, base - bh + 1, bw > 1 ? bw - 1 : 1, bh, in ? ink(1, C0) : C1);
        if (q % 16u == 0u) box(bx, base + 2, 1, 3, C1);  /* (the bars) */
    }
    if (now < cyc) { px = x + (int32_t)(now * (uint32_t)w / cyc); mark(px, y); }
    tag(x + w, y, "THE DROP", C1);
}
static void pic_trade(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint32_t q0 = running ? seq_where(t) : 0u, b0 = q0 / 16u, i, other = (uint32_t)slot_live(s, KIND_FX, 0);
    int32_t bw = w / 8, rh = (h - 20) / 2;
    char b[24];
    b[0] = 0;
    say(x, y + 4, "ITS OWN", C1);
    cat(num(cat(b, t >= NTRACK ? "LANE " : "TRACK "), other + 1u, 0), "'S");
    say(x, y + 14 + rh, b, C1);
    for (i = 0; i < 8u; i++) {                          /* the next 8 bars: whose */
        uint32_t take = trade_now(0, s, (b0 + i) * 16u);
        int32_t bx = x + (int32_t)i * bw;
        box(bx + 1, take ? y + 14 + rh + 10 : y + 14, bw - 2, rh - 10, i == 0u && running ? C0 : ink(1, C1));
    }
    if (running) mark(x + (int32_t)(q0 % 16u) * bw / 16, y);
}
static void pic_reel(int32_t x, int32_t y, int32_t w, uint32_t icon, uint16_t c)   /* CHERRY, BELL, BAR, SEVEN (0: blank) */
{
    int32_t cx = x + w / 2, cy = y + 14, i;
    switch (icon % 5u) {
    case 1: ln(cx, cy - 10, cx - 5, cy + 2, c); ln(cx, cy - 10, cx + 5, cy + 2, c); blob(cx - 5, cy + 4, 4, c); blob(cx + 5, cy + 4, 4, c); break;
    case 2: for (i = 0; i < 6; i++) box(cx - 2 - i, cy - 9 + i * 2, 5 + 2 * i, 2, c); box(cx - 8, cy + 3, 17, 2, c); blob(cx, cy + 7, 2, c); break;
    case 3: box(cx - 12, cy - 5, 25, 11, c); say(cx - 8, cy - 3, "BAR", C3); break;
    case 4: glyphs(cx - 6, cy - 8, "7", c, 3); break;
    default: box(cx - 6, cy, 13, 2, C2); break;
    }
}
static void pic_jackpot(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    static const char *const FXN[3][5] = {{"-", "OCTAVE UP", "A FIFTH", "OCTAVE DOWN", "OCT + 5TH"},
                                          {"-", "DOUBLE", "HALF", "RATCHET", "LATE"}, {"-", "ACCENTS", "SWING", "A BREAK", "SHORT"}};
    static const char *const RN[3] = {"PITCH", "TIME", "FEEL"};
    uint32_t i, q = running ? seq_where(t) : 0u, blk = jackpot_block(0, s, q), spin = running && jackpot_block(0, s, q + 4u) != blk;
    uint32_t r[3], jack;
    int32_t rw = (w - 8) / 3;
    for (i = 0; i < 3u; i++) r[i] = s->notes[4] == 0xA5u ? s->notes[i] % 5u : 0u;
    jack = r[0] && r[0] == r[1] && r[1] == r[2];
    for (i = 0; i < 3u; i++) {
        int32_t rx = x + (int32_t)i * (rw + 4);
        frame(rx, y, rw, 32, ink(1, C0));
        if (spin) pic_reel(rx, y + 2, rw, (H->ms() / 70u + i * 2u) % 5u, C1);   /* (the last beat: spinning) */
        else pic_reel(rx, y + 2, rw, r[i], jack ? C0 : ink(0, C0));
        say(rx + rw / 2 - width(RN[i]) / 2, y + 36, RN[i], C1);
        if (!spin) say(rx + rw / 2 - width(FXN[i][r[i]]) / 2, y + 46, FXN[i][r[i]], jack ? C1 : C0);
    }
    if (jack && !spin) label(x + w / 2 - 24, y + h - 12, "JACKPOT!", (H->ms() / 250u) % 2u ? C0 : C1);
}

#ifndef RECESS
static void pic_tintin(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)   /* each note, its bell a ring,
                                                         * the triad's notes the lines they hang from */
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), j, lo = 127u, hi = 0u, cnt = 0, p, q;
    int32_t cw = w / 16;
    for (j = 0; j < 16u && w0 + j < len; j++) {
        p = fx_from[PR(t)][k][w0 + j];
        if (!fx_did[PR(t)][k][w0 + j] || p > 127u) continue;
        q = tintin_of(0, s, p, cnt++);
        if (p < lo) lo = p;
        if (p > hi) hi = p;
        if (q <= 127u) { if (q < lo) lo = q; if (q > hi) hi = q; }
    }
    if (lo > hi) { label(x + 8, y + h / 2 - 3, "NOTHING THROUGH IT YET", C1); return; }
    wide(&lo, &hi, 12u);
    for (p = lo; p <= hi; p++) if (tintin_of(0, s, p ? p - 1u : 0u, 0) == p && !slot_live(s, KIND_FX, 4) && slot_live(s, KIND_FX, 0) % 4 == 0) hline(x, ny(p, lo, hi, y, h), w, C2);
    for (j = 0, cnt = 0; j < 16u && w0 + j < len; j++) {
        int32_t bx = x + (int32_t)j * cw, py, by;
        p = fx_from[PR(t)][k][w0 + j];
        if (!fx_did[PR(t)][k][w0 + j] || p > 127u) continue;
        q = tintin_of(0, s, p, cnt++);
        py = ny(p, lo, hi, y, h);
        if (q <= 127u) {
            by = ny(q, lo, hi, y, h);
            box(bx + cw / 2, by < py ? by + 3 : py + 2, 1, (by < py ? py - by : by - py) - 4 > 0 ? (by < py ? py - by : by - py) - 4 : 0, C1);
            frame(bx + cw / 2 - 3, by - 3, 7, 7, ink(0, C0));
        }
        box(bx + 2, py - 1, cw - 4, 3, C0);
        if (now_at(t, w0 + j)) frame(bx - 1, py - 4, cw + 2, 9, C0);
    }
}
static void pic_worn(uint32_t t, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)   /* the loop's steps: what's left of each, now
                                                         * (a hole: an outline); and how far through its tape */
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), j, i, pass = seq_pass(t), tape = (uint32_t)slot_live(s, KIND_FX, 1);
    int32_t cw = w / 16, hh = h - 12;
    for (j = 0; j < 16u && w0 + j < len; j++) {
        uint32_t st = w0 + j, wr = worn_at(0, s, t, st, pass);
        int32_t bx = x + (int32_t)j * cw, bh = wr == 255u ? hh : hh - (int32_t)wr * (hh - 4) / 125;
        if (wr == 255u) { for (i = 0; i < (uint32_t)hh; i += 4u) { box(bx + 2, y + (int32_t)i, 1, 2, C2); box(bx + cw - 3, y + (int32_t)i, 1, 2, C2); } }
        else {
            box(bx + 2, y + hh - bh, cw - 4, bh, TR(t)->note[st] <= 127u ? ink(0, C0) : C2);
            for (i = 0; i < wr / 6u; i++) {              /* (flakes gone) */
                uint32_t q = (st * 7919u + i * 104729u) >> 2;
                box(bx + 2 + (int32_t)(q % (uint32_t)(cw - 5)), y + hh - 1 - (int32_t)((q >> 4) % (uint32_t)(bh > 1 ? bh : 1)), 2, 1, C3);
            }
        }
        if (now_at(t, st)) mark(bx + cw / 2, y - 2);
    }
    box(x, y + h - 4, w, 1, C2);
    if (tape) box(x, y + h - 5, (int32_t)(((pass % tape) + 1u) * (uint32_t)w / tape), 3, ink(1, C1));
}
#endif
static void pic_fxmod(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    char b[64];
    int32_t ry = y + 11, rh = h - 11, i;
    knobline(KIND_FX, s, 0, s->type == F_WEIGHTS ? 1u : 4u, b);
    if (width(b) > w) b[w / 6] = 0;
    say(x, y, b, C1);
    switch (s->type) {
    case F_SCALE: {                                     /* the notes it pulls to, on a keyboard; then in and out */
        uint32_t pcs = fx_scale_pcs(s);
        int32_t kw = w / 12;
        for (i = 0; i < 12; i++) {
            int blk = i == 1 || i == 3 || i == 6 || i == 8 || i == 10;
            if ((pcs >> i) & 1u) box(x + i * kw + 1, ry, kw - 2, 10, ink(1, C0));
            else frame(x + i * kw + 1, ry + (blk ? 0 : 0), kw - 2, 10, blk ? C1 : C2);
        }
        fx_roll(t, k, x, ry + 14, w, rh - 14);
        break;
    }
    case F_WEIGHTS: {                                   /* each note's weight */
        static const char *const PC[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        int32_t bw = w / 12, hh = rh - 22;
        for (i = 0; i < 12; i++) {
            int32_t v = slot_get(s, KIND_FX, (uint32_t)(i + 1)), bh = v * hh / 100;
            box(x + i * bw + 2, ry + hh - bh, bw - 4, bh + 1, ink((uint32_t)(i + 1), C0));
            say(x + i * bw + bw / 2 - width(PC[i]) / 2, ry + hh + 4, PC[i], C1);
        }
        break;
    }
    case F_CHANCE: case F_ERODE: case F_MUTATE: case F_SHIFT: case F_RULES: case F_KEYED: case F_MERGE: case F_GHOSTS:
    case F_CONNECT:
        fx_roll(t, k, x, ry, w, rh);
        break;
    case F_HARMONY: {                                   /* each note, and what it adds (near enough: in the key) */
        static const int8_t ADD[7][3] = {{4, 0, 0}, {7, 0, 0}, {9, 0, 0}, {12, 0, 0}, {4, 7, 0}, {4, 7, 11}, {4, 7, 0}};
        uint32_t w0 = win_start(t, 16), len = track_len(t), j, lo = 127u, hi = 0u, a = (uint32_t)slot_get(s, KIND_FX, 0) % 7u;
        int32_t dir = slot_get(s, KIND_FX, 1) ? -1 : 1, cw = w / 16, q;
        for (j = 0; j < 16u && w0 + j < len; j++) { uint32_t p = fx_to[PR(t)][k][w0 + j]; if (fx_did[PR(t)][k][w0 + j] && p <= 127u) { if (p < lo) lo = p; if (p > hi) hi = p; } }
        if (lo > hi) { label(x + 8, ry + rh / 2 - 3, "NOTHING THROUGH IT YET", C1); break; }
        lo = dir < 0 ? (lo > 14u ? lo - 14u : 0u) : lo; hi = dir > 0 ? hi + 14u : hi;
        for (j = 0; j < 16u && w0 + j < len; j++) {
            uint32_t p = fx_to[PR(t)][k][w0 + j];
            int32_t bx = x + (int32_t)j * cw, py = ny(p, lo, hi, ry, rh);
            if (!fx_did[PR(t)][k][w0 + j] || p > 127u) continue;
            box(bx + 2, py - 1, cw - 4, 3, C0);
            for (q = 0; q < 3 && ADD[a][q]; q++) {
                int32_t ay = ny((uint32_t)((int32_t)p + dir * ADD[a][q]), lo, hi, ry, rh);
                frame(bx + 2, ay - 2, cw - 4, 5, ink(0, C1));
                box(bx + cw / 2, dir > 0 ? ay + 3 : py + 2, 1, dir > 0 ? py - ay - 4 : ay - py - 4, C2);
            }
            if (now_at(t, w0 + j)) frame(bx - 1, py - 4, cw + 2, 9, C0);
        }
        break;
    }
    case F_CLIMB: {                                     /* how far it has climbed, pass by pass */
        int32_t iv = slot_get(s, KIND_FX, 0), lim = slot_get(s, KIND_FX, 1), mode = slot_get(s, KIND_FX, 2), ev = slot_get(s, KIND_FX, 3);
        int32_t sw = (w / 2 - 8) / 12, base = ry + rh / 2, off = 0, dir = 1, p;
        uint32_t pass = seq_pass(t);
        if (ev < 1) ev = 1;
        for (p = 0; p < 12; p++) {
            int32_t yy = base - off * (rh / 2 - 4) / (lim ? lim : 1);
            box(x + p * sw, yy, sw, 2, (uint32_t)p == (pass / (uint32_t)ev) % 12u ? C0 : ink(0, C1));
            off += iv * dir;
            if (off > lim || off < -lim) { if (mode == 0) off = 0; else if (mode == 1) { dir = -dir; off += 2 * iv * dir; } else off -= iv * dir; }
        }
        hline(x, base - (rh / 2 - 4), w / 2 - 8, ink(1, C2)); hline(x, base + (rh / 2 - 4), w / 2 - 8, ink(1, C2));
        fx_roll(t, k, x + w / 2, ry, w / 2, rh);
        break;
    }
    case F_MIRROR: {                                    /* the axis notes turn over */
        fx_roll(t, k, x, ry, w, rh);
        break;
    }
    case F_PATH: case F_ROTATE: case F_SHUFFLE: case F_XY:
        fx_map(t, x, ry, w, rh);
        break;
    case F_RATCHET: case F_ECHO: case F_GRACE: case F_STRUM: case F_ARP: {   /* one note, drawn in time */
        int32_t ly = ry + rh - 8, tw = w, st4 = s->type == F_ECHO ? 4 : 1;
        int32_t sx = x + 2, sw2 = (tw - 4) / (s->type == F_ECHO ? 5 : 2);
        timeline(x, ly, tw, s->type == F_ECHO ? 5 : 2);
        if (s->type == F_RATCHET) {
            int32_t cnt = slot_get(s, KIND_FX, 0), cv = slot_get(s, KIND_FX, 2), j;
            for (j = 0; j < cnt; j++) {
                float f = (float)j / (float)cnt;
                if (cv == 1) f = 1.0f - (1.0f - f) * (1.0f - f); else if (cv == 2) f = f * f;
                tick(sx + (int32_t)(f * (float)sw2), ly - 1, cv == 3 ? (rh - 16) * (cnt - j) / cnt : rh - 16, ink((uint32_t)(j == 0 ? 0 : 2), C0));
            }
            tick(sx + sw2, ly - 1, (rh - 16) / 2, C2);
            cat(num(cat(b, "IN "), (uint32_t)slot_get(s, KIND_FX, 1), 0), "% OF ITS STEPS");
            tag(x + w, ry, b, ink(1, C1));
        } else if (s->type == F_ECHO) {
            static const uint8_t TQ[6] = {1, 2, 4, 8, 12, 16};   /* in quarter steps */
            int32_t tm = TQ[slot_get(s, KIND_FX, 0) % 6], rep = slot_get(s, KIND_FX, 1), fade = slot_get(s, KIND_FX, 2), pit = slot_get(s, KIND_FX, 3), j, lv = 100;
            for (j = 0; j <= rep; j++) {
                int32_t ex = sx + j * tm * sw2 / 4, hh = (rh - 20) * lv / 100;
                (void)st4;
                if (ex > x + w - 3) break;
                tick(ex, ly - 1 - j * pit / 2, hh > 2 ? hh : 2, j == 0 ? C0 : ink(1, C1));
                lv = lv * (100 - fade) / 100;
            }
        } else if (s->type == F_GRACE) {
            int32_t kd = slot_get(s, KIND_FX, 0);
            tick(sx + sw2 / 2, ly - 1, rh - 16, C0);
            tick(sx + sw2 / 2 - 8, ly - 1 - (kd == 2 ? 8 : kd == 3 ? -6 : 0), (rh - 16) / 3, ink(0, C1));
            if (kd == 1) tick(sx + sw2 / 2 - 14, ly - 1, (rh - 16) / 3, ink(0, C1));
            cat(num(cat(b, "ON "), (uint32_t)slot_get(s, KIND_FX, 1), 0), "% OF NOTES");
            tag(x + w, ry, b, ink(1, C1));
        } else if (s->type == F_STRUM) {
            int32_t sp = slot_get(s, KIND_FX, 0), dn = slot_get(s, KIND_FX, 1), j, gap = (sp < 1 ? 1 : sp) * sw2 / 12;
            for (j = 0; j < 4; j++) {                   /* a chord's four notes, one after another */
                int32_t jj = dn ? 3 - j : j, nx = sx + sw2 / 6 + j * gap, nyy = ly - 10 - jj * (rh - 24) / 4;
                box(nx, nyy, sw2 - j * gap > 8 ? sw2 - j * gap : 8, 5, ink(0, C0));
                box(nx, nyy, 2, ly - nyy, C2);
            }
        } else {                                        /* ARP: the chord's notes, over octaves, in its order */
            int32_t md = slot_get(s, KIND_FX, 0), oc = slot_get(s, KIND_FX, 2), n = 3 * oc, j, step = (tw - 8) / (n > 1 ? n : 1);
            if (t < NTRACK && arp_held(t)) { num(b, arp_held(t), 0); cat(b, arp_held(t) == 1u ? " KEY HELD" : " KEYS HELD"); tag(x + w, ry, b, C0); }
            for (j = 0; j < n; j++) {
                int32_t up = md == 1 ? n - 1 - j : md == 2 || md == 7 ? (j < (n + 1) / 2 ? j * 2 : (n - 1 - j) * 2) : md == 3 ? (j * 7) % n
                           : md == 5 ? (j % 2 ? n - 1 - j / 2 : j / 2) : md == 6 ? (j % 2 ? 1 + j / 2 : 0) : j;
                if (up >= n) up = n - 1;
                blob(x + 4 + j * step, ly - 6 - up * (rh - 24) / (n > 1 ? n - 1 : 1), 2, ink(0, C0));
            }
        }
        break;
    }
    case F_HUMAN: {                                     /* each note pushed a little late or early, and its loudness */
        int32_t cw = w / 16, tm = slot_get(s, KIND_FX, 0), vl = slot_get(s, KIND_FX, 1), j, hh = rh - 14;
        for (j = 0; j < 16; j++) {
            int32_t off = ((j * 73 + 11) % 41 - 20) * cw * tm / 100 / 40, vv = 100 - ((j * 37 + 5) % 29) * vl / 29 / 2;
            int32_t gx = x + j * cw + cw / 2;
            box(gx, ry + hh, 1, 3, C1);                 /* where it was */
            box(gx + off - 1, ry + hh - vv * hh / 100, 3, vv * hh / 100, j % 4 == 0 ? ink(1, C0) : ink(0, C0));
        }
        say(x, ry + rh - 8, "LATER, EARLIER, LOUDER, SOFTER", C1);
        break;
    }
    case F_GROOVE: {                                    /* each 16th of a bar: where it was, how late it plays */
        int32_t cw = w / 16, j, hh = rh - 14;
        for (j = 0; j < 16; j++) {
            int32_t gx = x + j * cw + cw / 2, off = (int32_t)groove_late((uint32_t)slot_get(s, KIND_FX, 0), (uint32_t)j) * slot_get(s, KIND_FX, 1) / 100;
            box(gx, ry + hh, 1, 3, C1);
            box(gx + off * cw / 48 - 1, ry + (j % 4 == 0 ? 0 : hh / 3), 3, j % 4 == 0 ? hh : hh * 2 / 3, ink(0, C0));
        }
        say(x, ry + rh - 8, "LATER, AND HOW MUCH", C1);
        break;
    }
    case F_PHASE: case F_WARP: {                        /* the timing, wandering */
        int32_t mid = ry + rh / 2, j, py = mid, amp = rh / 2 - 4;
        hline(x, mid, w, C2);
        for (j = 0; j < w; j += 2) {
            float f = (float)j / (float)w;
            int32_t yy = mid;
            if (s->type == F_PHASE) yy = mid - (int32_t)(bsin(f) * (float)(amp * slot_get(s, KIND_FX, 1) / 100));
            else if (s->type == F_WARP) {
                float wv = bsin(f * 1.5f) * (float)slot_get(s, KIND_FX, 0) / 100.0f + bsin(f * 23.0f) * (float)slot_get(s, KIND_FX, 1) / 300.0f;
                yy = mid - (int32_t)(wv * (float)amp);
                if (slot_get(s, KIND_FX, 2) && ((j / 2) * 37 % 100) < slot_get(s, KIND_FX, 2) / 4) { py = yy; continue; }   /* a dropout */
            }
            if (j) ln(x + j - 2, py, x + j, yy, ink(0, C0));
            py = yy;
        }
        if (s->type == F_PHASE) { int32_t dr = slot_get(s, KIND_FX, 0); uint32_t ps = seq_pass(t); int32_t mx = x + (int32_t)((ps % (uint32_t)(dr > 0 ? dr : 1)) * (uint32_t)w / (uint32_t)(dr > 0 ? dr : 1)); box(mx, ry, 1, rh, C0); }
        say(x, ry + rh - 8, s->type == F_PHASE ? "LATER, AND BACK, OVER THE PASSES" : "THE TAPE'S SPEED", C1);
        break;
    }
    case F_DYNAMIC: case F_TIDES: case F_DUCK: {        /* how loud, step by step */
        uint32_t w0 = win_start(t, 16), len = track_len(t), j;
        int32_t cw = w / 16, hh = rh - 4, depth = slot_get(s, KIND_FX, s->type == F_TIDES ? 2u : 1u);
        for (j = 0; j < 16u && w0 + j < len; j++) {
            uint32_t st = w0 + j, g;
            if (s->type == F_DYNAMIC) g = dyn_g(s, st, len, seq_pass(t));
            else if (s->type == F_DUCK) {           /* (the other's hit: quiet, then back) */
                uint32_t o = (uint32_t)slot_get(s, KIND_FX, 0) % NTRACK, dl = (uint32_t)slot_get(s, KIND_FX, 3), q, lo2 = track_len(o);
                for (q = 0, g = 100u; q < dl; q++) if (played_at(o, (st + lo2 * 8u - q) % lo2)) { g = q * 100u / dl; break; }
            } else {
                uint32_t o = (uint32_t)slot_get(s, KIND_FX, 0) % NTRACK, busy = 0, q;
                for (q = 0; q < 4u; q++) busy += (uint32_t)played_at(o, (st + track_len(o) * 4u - q) % (track_len(o) ? track_len(o) : 1u));
                g = busy * 25u;
            }
            {
                int32_t v = 100 - depth * (100 - (int32_t)g) / 100, bh = v * hh / 100;
                box(x + (int32_t)j * cw + 2, ry + hh - bh, cw - 4, bh + 1, TR(t)->note[st] <= 127u || played_at(t, st) ? ink(0, C0) : C2);
                if (now_at(t, st)) mark(x + (int32_t)j * cw + cw / 2, ry);
            }
        }
        break;
    }
    case F_FORM: {                                      /* its sections, the one now lit */
        static const char *const FM[9] = {"AABA", "ABAB", "AAAB", "ABAC", "AABB", "ABCA", "ABCB", "AABC", "ABBA"};
        const char *f = FM[slot_get(s, KIND_FX, 0) % 9];
        int32_t bars = slot_get(s, KIND_FX, 1), now = (int32_t)((seq_bar() / (uint32_t)(bars > 0 ? bars : 1)) % 4u), sw = (w - 6) / 4;
        char l[2] = {0, 0};
        for (i = 0; i < 4; i++) {
            l[0] = f[i];
            if (running && i == now) { box(x + i * sw + 2, ry + 4, sw - 4, rh - 8, C0); glyphs(x + i * sw + sw / 2 - 6, ry + rh / 2 - 7, l, C3, 2); }
            else { frame(x + i * sw + 2, ry + 4, sw - 4, rh - 8, ink(0, C1)); glyphs(x + i * sw + sw / 2 - 6, ry + rh / 2 - 7, l, ink(0, C1), 2); }
        }
        break;
    }
    case F_BUILD: pic_build(t, s, x, ry, w, rh); break;
    case F_TRADE: pic_trade(t, s, x, ry, w, rh); break;
    case F_JACKPOT: pic_jackpot(t, s, x, ry, w, rh); break;
#ifndef RECESS
    case F_TINTIN: pic_tintin(t, k, s, x, ry, w, rh); break;
    case F_WORN: pic_worn(t, s, x, ry, w, rh); break;
#endif
    default: fx_roll(t, k, x, ry, w, rh); break;
    }
}

/* ---- any module ---- */
static void pic_slot(uint32_t t, uint32_t kind, uint32_t idx, int32_t x, int32_t y, int32_t w, int32_t h)
{
    const slot_t *s = slot_of(t, kind, idx);
    pic_si = slot_index(kind, idx);
    if (!s->type) return;
    if (kind == KIND_RH) pic_rhythm(t, idx, s, x, y, w, h);
    else if (kind == KIND_PI) pic_pitch(t, idx, s, x, y, w, h);
    else pic_fxmod(t, idx, s, x, y, w, h);
}

/* what it gave, and what the track played: two rows of the 16 steps in view */
static void pic_strip(uint32_t t, uint32_t kind, uint32_t idx, int32_t x, int32_t y, int32_t w)
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), i;
    int32_t cw = (w - 44) / 16, lx = x + 44;
    say(x, y, "IT GAVE", C1);
    say(x, y + 10, "PLAYED", C1);
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t st = w0 + i, mine;
        int32_t bx = lx + (int32_t)i * cw;
        int pl = played_at(t, st);
        if (kind == KIND_RH) mine = (uint32_t)own_of(t, idx, st);
        else if (kind == KIND_PI) mine = own_note[PR(t)][idx][st] <= 127u;
        else mine = fx_did[PR(t)][idx][st] >= FD_CHANGED;
        if (mine) box(bx + 1, y, cw - 2, 7, C0); else box(bx + cw / 2, y + 3, 1, 1, C2);
        if (pl) box(bx + 1, y + 10, cw - 2, 7, mine || kind == KIND_FX ? C0 : C1);
        else if (mine && kind == KIND_RH) frame(bx + 1, y + 10, cw - 2, 7, C1);   /* it gave, a link or an FX took away */
        if (now_at(t, st)) frame(bx, y - 2, cw, 21, C0);
    }
}

/* CHAIN: a row's mini strip, 16 steps in 96 pixels */
static void pic_mini(uint32_t t, uint32_t kind, uint32_t idx, int32_t x, int32_t y, uint16_t fg, uint16_t dim)
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), i, lo = 127u, hi = 0u;
    if (kind == KIND_PI)
        for (i = 0; i < 16u && w0 + i < len; i++) { uint32_t p = own_note[PR(t)][idx][w0 + i]; if (p <= 127u) { if (p < lo) lo = p; if (p > hi) hi = p; } }
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t st = w0 + i;
        int32_t bx = x + (int32_t)i * 6;
        if (kind == KIND_RH) { if (own_of(t, idx, st)) box(bx, y, 4, 7, fg); else box(bx + 1, y + 3, 2, 1, dim); }
        else if (kind == KIND_PI) {
            uint32_t p = own_note[PR(t)][idx][st];
            if (p <= 127u) box(bx, y + 6 - (hi > lo ? (int32_t)(p - lo) * 6 / (int32_t)(hi - lo) : 3), 4, 2, fg);
            else box(bx + 1, y + 3, 2, 1, dim);
        } else {
            uint32_t d = fx_did[PR(t)][idx][st];
            if (d >= FD_CHANGED && d != FD_DROPPED) box(bx, y, 4, 7, fg);
            else if (d == FD_DROPPED) frame(bx, y, 4, 7, fg);
            else if (d == FD_SAME) box(bx + 1, y + 3, 2, 1, fg);
            else box(bx + 1, y + 3, 2, 1, dim);
        }
        if (now_at(t, st)) box(bx, y + 8, 4, 1, fg);
    }
}

static void brief(const char *a, char *b)               /* the about's first clause, on one line */
{
    txr_t r = tx_of(a);
    uint32_t n = 0, cut = 0;
    char c;
    while ((c = tx_peek(r)) != 0 && c != '.' && c != ';' && c != '(' && c != ':' && n < 38u) { b[n] = tx_get(&r); if (c == ' ') cut = n; n++; }
    if (n >= 38u && tx_peek(r) && cut) n = cut;         /* (too long: at a word) */
    while (n && (b[n - 1u] == ' ' || b[n - 1u] == ',')) n--;
    b[n] = 0;
}
