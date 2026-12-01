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
static int bit_of(const slot_t *s, uint32_t i) { i %= MAXSTEP; return (s->bits[i >> 3] >> (i & 7u)) & 1u; }
static int own_of(uint32_t t, uint32_t k, uint32_t st) { st %= MAXSTEP; return (own_hit[t % NTRACK][k % NRH][st >> 3] >> (st & 7u)) & 1u; }
static int played_at(uint32_t t, uint32_t st)
{
    uint8_t k = disp[t % NTRACK][st % MAXSTEP].kind;
    return k == K_WRITTEN || k == K_CHANGED || k == K_ADDED;
}
static int now_at(uint32_t t, uint32_t st) { return running && pos[t % NTRACK] == st; }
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
        int on = bit_of(s, st), want = tg == 0u ? tracks[t].note[st] <= 127u : tg == 1u ? st % 4u == 2u || st % 4u == 3u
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
    const track_t *tr = &tracks[t];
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
    default: {
        uint8_t hit[16];
        rhythm_preview(t, k, hit, 16);
        lanes16(x, y + h / 4, w, h / 2, t, hit, C0, 0);
        break;
    }
    }
}

/* ---- pitch and FX, for now: the notes it gave; the notes in and out ---- */
static void pic_pitch(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), i, lo = 127u, hi = 0u;
    int32_t cw = w / 16, px = -1, py = 0;
    (void)s;
    for (i = 0; i < 16u && w0 + i < len; i++) { uint32_t p = own_note[t][k][w0 + i]; if (p <= 127u) { if (p < lo) lo = p; if (p > hi) hi = p; } }
    if (lo > hi) { say(x, y + h / 2 - 3, "NO NOTES YET: A RHYTHM MODULE GIVES IT HITS", C1); return; }
    if (hi - lo < 12u) { lo = lo > 6u ? lo - (12u - (hi - lo)) / 2u : 0u; hi = lo + 12u; }
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t p = own_note[t][k][w0 + i];
        int32_t bx = x + (int32_t)i * cw + cw / 2, by;
        if (p > 127u) continue;
        by = y + h - 4 - (int32_t)(p - lo) * (h - 8) / (int32_t)(hi - lo);
        if (px >= 0) ln(px, py, bx, by, C1);
        blob(bx, by, 2, C0);
        if (now_at(t, w0 + i)) frame(bx - 4, by - 4, 9, 9, C0);
        px = bx; py = by;
    }
}
static void pic_fxmod(uint32_t t, uint32_t k, const slot_t *s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint32_t w0 = win_start(t, 16), len = track_len(t), i;
    int32_t cw = (w - 24) / 16, lx = x + 24, lh = h >= 60 ? 12 : 7, ya = y + 2, yb = y + h - lh - 2;
    (void)s;
    say(x, ya + lh / 2 - 3, "IN", C1);
    say(x, yb + lh / 2 - 3, "OUT", C1);
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t st = w0 + i, d = fx_did[t][k][st];
        int32_t bx = lx + (int32_t)i * cw;
        if (fx_from[t][k][st] <= 127u && d != FD_NONE && d != FD_ADDED) frame(bx + 1, ya, cw - 2, lh, C1);
        if (d == FD_DROPPED) ln(bx + 2, yb, bx + cw - 3, yb + lh - 1, C1);
        else if (d != FD_NONE && fx_to[t][k][st] <= 127u) box(bx + 1, yb, cw - 2, lh, d == FD_SAME ? C1 : C0);
        if (d == FD_CHANGED || d == FD_ADDED || d == FD_MORE) ln(bx + cw / 2, ya + lh + 2, bx + cw / 2, yb - 3, C1);
        if (now_at(t, st)) frame(bx, ya - 2, cw, yb + lh - ya + 4, C0);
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
        else if (kind == KIND_PI) mine = own_note[t][idx][st] <= 127u;
        else mine = fx_did[t][idx][st] >= FD_CHANGED;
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
        for (i = 0; i < 16u && w0 + i < len; i++) { uint32_t p = own_note[t][idx][w0 + i]; if (p <= 127u) { if (p < lo) lo = p; if (p > hi) hi = p; } }
    for (i = 0; i < 16u && w0 + i < len; i++) {
        uint32_t st = w0 + i;
        int32_t bx = x + (int32_t)i * 6;
        if (kind == KIND_RH) { if (own_of(t, idx, st)) box(bx, y, 4, 7, fg); else box(bx + 1, y + 3, 2, 1, dim); }
        else if (kind == KIND_PI) {
            uint32_t p = own_note[t][idx][st];
            if (p <= 127u) box(bx, y + 6 - (hi > lo ? (int32_t)(p - lo) * 6 / (int32_t)(hi - lo) : 3), 4, 2, fg);
            else box(bx + 1, y + 3, 2, 1, dim);
        } else {
            uint32_t d = fx_did[t][idx][st];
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
    uint32_t n = 0, cut = 0;
    while (a[n] && a[n] != '.' && a[n] != ';' && a[n] != '(' && a[n] != ':' && n < 38u) { b[n] = a[n]; if (a[n] == ' ') cut = n; n++; }
    if (n >= 38u && a[n] && cut) n = cut;               /* (too long: at a word) */
    while (n && (b[n - 1u] == ' ' || b[n - 1u] == ',')) n--;
    b[n] = 0;
}
