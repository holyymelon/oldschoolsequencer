/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's own screens (docs/RECESS.md), inside oss_ui.c: its drawing (box, say, header, ...) and its state are
 * this file's too. Step 1: HOME's GRID, all 16 lanes at once; ALGORITHM picks the lane. The lanes themselves
 * (their steps, mutes, sounds) come in step 2: until then every lane is empty. */

#define RCS_LANES 16u
static uint8_t rlane;                                   /* the lane you work on, 0-15 */

static void rcs_grid(void)
{
    static const char *const F[] = {"ALGO", "LANE", "HOME", "PAGES"};
    uint32_t l, s;
    char b[40], *p;
    header("HOME > GRID");
    pagedots(14, HP_N, page);
    say(4, 13, "16 LANES", C1);
    for (l = 0; l < RCS_LANES; l++) {
        int32_t y = 23 + (int32_t)l * 10;
        uint16_t ink = l == rlane ? C0 : C1;
        if (l == rlane) box(0, y, 3, 9, C0);
        num(b, l + 1u, 0);
        say_r(17, y + 1, b, ink);
        say(23, y + 1, "EMPTY", C1);
        for (s = 0; s < 16u; s++) {                     /* 16 steps, a gap at each beat */
            int32_t x = 56 + (int32_t)s * 10 + (int32_t)(s / 4u) * 3;
            box(x, y + 1, 8, 7, C2);
            if (!(s & 3u)) box(x + 3, y + 4, 2, 1, C1);  /* (the beat's first step) */
        }
    }
    p = cat(b, "LANE "); num(p, rlane + 1u, 0);
    glyphs(4, 188, b, C0, 2);
    say(4, 206, "EMPTY: 16 STEPS, NONE ON", C1);
    say(4, 216, "ALGORITHM: ANOTHER LANE", C1);
    footer(F, 4);
}

static int rcs_event(uint32_t ev, int32_t arg)          /* 1: RECESS took it */
{
    if (HB_EV_KIND(ev) == HB_EV_ENC && HB_EV_ID(ev) == HB_ENC_ALGORITHM && sec == S_HOME && page == HP_TRACKS && !sel_held) {
        int32_t v = (int32_t)rlane + arg;
        rlane = (uint8_t)(v < 0 ? 0 : v > (int32_t)RCS_LANES - 1 ? (int32_t)RCS_LANES - 1 : v);
        dirty = 1u;
        return 1;
    }
    return 0;
}
