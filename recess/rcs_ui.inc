/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's own screens and keys (docs/RECESS.md), at the end of oss_ui.c: its drawing (box, say, header, ...), its
 * state and its controls are this file's too. The machine is track 1, always; its 16 lanes are what you work on.
 *
 *   HOME > GRID  all 16 lanes, 16 steps each: a lane's row shows the 16 its playhead is in (the chosen lane's: the
 *                page OCT- / OCT+ chose, following the playhead when left alone; stopped, every row that page);
 *                the knobs: the chosen lane's STEPS, DIVIDER, LEVEL, TUNE
 *   ALGORITHM    the lane, everywhere
 *   black 1-8    on HOME and SEQ: mute lanes 1-8 (SEL held: 9-16) at the next bar; again before it: as it was;
 *                FX held: at once (stopped: always). Held a second: SOLO (again: every lane as it was)
 *   black 9      held: FILL; SEL + 9: the next bar a fill
 *   black 10     PADS on or off: the white keys hit lanes 1-16 (REC, playing: kept, at the nearest step)
 *   black 11     HOME > SONG
 *   white keys   PADS off: on the grid, the chosen lane's steps; in EDIT, FX, LFO, ENV, its drum
 *   FX           tapped: FX; held, the perform layer (with a black key: at once; with a white key: a throw, later) */

static uint8_t rfx_held, rfx_used, rfill_k = 0xFFu, rsolo_on, rsolo_now, rkey_lane[27];
static uint32_t rsolo_was;

static uint32_t rcs_queued(uint32_t l) { return (uint8_t)(mute_req[l] - mute_seen[l]) & 1u; }
static uint32_t rcs_soon(uint32_t l) { return (lanes[l].mute ? 1u : 0u) ^ rcs_queued(l); }   /* muted, as the bar will have it */
static void rcs_mute(uint32_t l, uint32_t now)          /* a toggle: now (or stopped) at once, else at the next bar */
{
    if (now || !running) {
        if (rcs_queued(l)) mute_req[l] = (uint8_t)(mute_req[l] + 1u);   /* (one waiting: gone) */
        lanes[l].mute = (uint8_t)!lanes[l].mute;
    } else mute_req[l] = (uint8_t)(mute_req[l] + 1u);  /* (twice before the bar: none) */
}
static void rcs_set(uint32_t l, uint32_t m, uint32_t now) { if (rcs_soon(l) != m) rcs_mute(l, now); }

static void rcs_solo(void)                              /* a lane's black key held a second */
{
    uint32_t l, t = solo_t % NLANE;
    char b[40];
    rcs_mute(t, rsolo_now);                             /* (the press's own toggle, undone) */
    if (rsolo_on == t + 1u) {
        for (l = 0; l < NLANE; l++) rcs_set(l, rsolo_was >> l & 1u, rsolo_now);
        rsolo_on = 0;
        toast(rsolo_now ? "SOLO OFF: EVERY LANE AS IT WAS" : "SOLO OFF AT THE BAR");
        return;
    }
    if (!rsolo_on) for (rsolo_was = 0, l = 0; l < NLANE; l++) rsolo_was |= rcs_soon(l) << l;
    for (l = 0; l < NLANE; l++) rcs_set(l, l != t, rsolo_now);
    rsolo_on = (uint8_t)(t + 1u);
    cat(num(cat(b, "SOLO: LANE "), t + 1u, 0), rsolo_now ? "" : " AT THE BAR");
    toast(b);
}

static uint32_t rcs_maxlen(void)                        /* the longest lane: OCT's pages */
{
    uint32_t l, m = 1u;
    for (l = 0; l < NLANE; l++) if (track_len(NTRACK + l) > m) m = track_len(NTRACK + l);
    return m;
}
static uint32_t rcs_page(uint32_t l)                    /* the 16 steps lane l's row shows */
{
    uint32_t t = NTRACK + l, n = (track_len(t) + 15u) / 16u, p;
    p = l == lane || !running ? step_page : (uint32_t)(pos[t] % MAXSTEP) / 16u;
    return p < n ? p : n - 1u;
}

static void rcs_grid(void)
{
    static const char *const F[] = {"ALGO", "LANE", "BLACK", "MUTE", "10", "PADS", "OCT", "PAGE"};
    static const char *const N[4] = {"STEPS", "DIVIDER", "LEVEL", "TUNE"};
    uint32_t l, s, blink = (H->ms() / 250u) & 1u;
    char b[40], vals[4][16];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    const track_t *ch = TR(ed());
    header("HOME > GRID");
    pagedots(14, HP_N, page);
    who(b);
    say(4, 13, b, C0);
    for (l = 0; l < NLANE; l++) {
        uint32_t t = NTRACK + l, len = track_len(t), pg = rcs_page(l), n = (len + 15u) / 16u, muted = lanes[l].mute;
        int32_t y = 23 + (int32_t)l * 10;
        uint16_t ink = l == lane ? C0 : C1, name = muted ? C2 : ink;
        char nm[16];
        if (rcs_queued(l)) name = blink ? C0 : C2;      /* (a mute waiting for the bar) */
        if (l == lane) box(0, y, 3, 9, C0);
        num(b, l + 1u, 0);
        say_r(15, y + 1, b, ink);
        say(19, y + 1, drum_of(l, nm), name);
        for (s = 0; s < 16u; s++) {                     /* 16 steps, a gap at each beat */
            uint32_t st = pg * 16u + s, k;
            int32_t x = 82 + (int32_t)s * 8 + (int32_t)(s / 4u) * 2;
            if (st >= len) continue;
            k = disp[t][st].kind;
            if (k == K_WRITTEN || k == K_CHANGED || k == K_ADDED) box(x, y + 1, 7, 6, muted ? C1 : C0);
            else if (k == K_DROPPED) frame(x, y + 1, 7, 6, C1);
            else { box(x, y + 1, 7, 6, C2); if (!(s & 3u)) box(x + 2, y + 3, 3, 2, C1); }
            if (running && pos[t] == st) box(x, y + 8, 7, 1, C0);   /* the playhead */
        }
        if (n > 1u) for (s = 0; s < n; s++) box(221 + (int32_t)s * 4, y + 3, 3, 3, s == pg ? C0 : C1);   /* its pages */
    }
    num(vals[0], track_len(ed()), 0);
    num(vals[1], ch->div < 1u ? 1u : ch->div, 0);
    sound_value(E_DRUMS, S_LEVEL, ch->snd[S_LEVEL], vals[2]);
    sound_value(E_DRUMS, D_TUNE, ch->snd[D_TUNE], vals[3]);
    knob_row(KNOB_Y, N, values);
    footer(F, 8);
}

static void rcs_knob(uint32_t k, int32_t arg)           /* the grid's knobs: the chosen lane */
{
    track_t *tr = TR(ed());
    if (k == 0u) {
        tr->len = (uint8_t)clampi((int32_t)track_len(ed()) + arg, 1, MAXSTEP);
        if (step_page * 16u >= rcs_maxlen()) step_page = (rcs_maxlen() - 1u) / 16u;
        seq_preview();
    } else if (k == 1u) tr->div = (uint8_t)clampi((int32_t)(tr->div < 1u ? 1u : tr->div) + arg, 1, 8);
    else if (k == 2u) tr->snd[S_LEVEL] = (uint8_t)clampi((int32_t)tr->snd[S_LEVEL] + arg, 0, 127);
    else tr->snd[D_TUNE] = (uint8_t)clampi((int32_t)tr->snd[D_TUNE] + arg, 0, 127);
    dirty = 1u;
}

static int rcs_event(uint32_t ev, int32_t arg)          /* 1: RECESS took it */
{
    uint32_t kind = HB_EV_KIND(ev), id = HB_EV_ID(ev), grid = sec == S_HOME && page == HP_TRACKS;
    if (kind == HB_EV_BTN_DOWN && id == HB_BTN_FX) { rfx_held = 1u; rfx_used = 0; return 1; }
    if (kind == HB_EV_BTN_UP && id == HB_BTN_FX) {      /* tapped alone: FX, as ever */
        rfx_held = 0;
        if (!rfx_used) { button(HB_BTN_FX, 1); button(HB_BTN_FX, 0); }
        return 1;
    }
    if (kind == HB_EV_ENC && id == HB_ENC_ALGORITHM && !sel_held) {
        choose_lane((uint32_t)clampi((int32_t)lane + arg, 0, (int32_t)NLANE - 1));
        return 1;
    }
    if (kind == HB_EV_ENC && id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4 && grid && !sel_held && !lfo_held) {
        rcs_knob(id - HB_ENC_KNOB1, arg);
        return 1;
    }
    if ((kind == HB_EV_BTN_DOWN || kind == HB_EV_BTN_UP) && (id == HB_BTN_OCT_DOWN || id == HB_BTN_OCT_UP) && grid && !sel_held) {
        if (kind == HB_EV_BTN_DOWN) {                   /* the grid's step pages */
            int32_t p = (int32_t)step_page + (id == HB_BTN_OCT_UP ? 1 : -1);
            step_page = (uint32_t)clampi(p, 0, (int32_t)((rcs_maxlen() - 1u) / 16u));
            page_ms = H->ms();
            dirty = 1u;
        }
        return 1;
    }
    return 0;
}

static int rcs_key_down(uint32_t k, uint32_t vel)       /* 1: RECESS took it */
{
    int b = BLACK_OF[k], w = WHITE_OF[k];
    if (b == 8) {                                       /* FILL: held; SEL: the next bar */
        if (sel_held) { sel_used = 1u; fill_req = (uint8_t)(fill_req + 1u); toast(running ? "FILL: THE NEXT BAR" : "FILL: THE FIRST BAR"); }
        else { fill_on = 1u; rfill_k = (uint8_t)k; }
        key_role[k] = KR_PICK; dirty = 1u;
        return 1;
    }
    if (b == 9) {
        rpads = (uint8_t)!rpads;
        toast(rpads ? "PADS: THE WHITE KEYS HIT LANES 1-16" : "PADS OFF");
        key_role[k] = KR_PICK; dirty = 1u;
        return 1;
    }
    if (b == 10) { if (sec != S_HOME) go(S_HOME); page = HP_SONG; key_role[k] = KR_PICK; dirty = 1u; return 1; }
    if (b >= 0 && b < 8 && (sec == S_HOME || sec == S_SEQ) && !(sec == S_HOME && page == HP_SCENES)) {
        uint32_t l = (uint32_t)b + (sel_held ? 8u : 0u), now = rfx_held || !running;
        char t[48], nm[16], *p;
        if (sel_held) sel_used = 1u;
        if (rfx_held) rfx_used = 1u;
        rcs_mute(l, now);
        solo_k = (uint8_t)k; solo_t = (uint8_t)l; solo_ms = H->ms(); rsolo_now = (uint8_t)now;
        p = cat(cat(num(cat(t, "LANE "), l + 1u, 0), " "), drum_of(l, nm));
        if (now) cat(p, lanes[l].mute ? ": MUTED" : ": PLAYS");
        else if (!rcs_queued(l)) cat(p, ": AS IT WAS");
        else cat(p, rcs_soon(l) ? ": MUTES AT THE BAR" : ": PLAYS FROM THE BAR");
        toast(t);
        key_role[k] = KR_PICK; dirty = 1u;
        return 1;
    }
    if (w >= 0 && rfx_held) { rfx_used = 1u; key_role[k] = KR_PICK; return 1; }   /* (FX + a white key: a throw, later) */
    if (w >= 0 && rpads) {                              /* PADS: lane w, chosen, heard; REC keeps it */
        kit_hit((uint32_t)w, vel ? vel : 100u);
        rkey_lane[k] = (uint8_t)(w + 1);
        key_role[k] = KR_DRUM; dirty = 1u;
        return 1;
    }
    if (w >= 0 && sec == S_HOME && page == HP_TRACKS) { step_down((uint32_t)w); key_role[k] = KR_STEP; dirty = 1u; return 1; }
    if (w >= 0 && sec != S_HOME && sec != S_SEQ && sec != S_GLO) {   /* the chosen lane's drum */
        play_lane(lane, 48u, vel ? vel : 100u);
        rkey_lane[k] = (uint8_t)(lane + 1u);
        key_role[k] = KR_DRUM; dirty = 1u;
        return 1;
    }
    return 0;
}

static int rcs_key_up(uint32_t k)
{
    if (k == rfill_k) { rfill_k = 0xFFu; fill_on = 0; dirty = 1u; }
    if (k < 27u && rkey_lane[k]) { play_lane(rkey_lane[k] - 1u, 0, 0); rkey_lane[k] = 0; key_role[k] = KR_NONE; dirty = 1u; return 1; }
    return 0;
}

static uint32_t rcs_led(uint32_t k)                     /* a key's light; 0xFF: as OLDSCHOOL has it */
{
    int b = BLACK_OF[k], w = WHITE_OF[k];
    uint32_t blink = (H->ms() / 250u) & 1u;
    if (b == 8) return FILLING ? 1u : (uint8_t)(fill_req - fill_seen) ? blink : 2u;
    if (b == 9) return rpads ? 1u : 2u;
    if (b == 10) return sec == S_HOME && page == HP_SONG ? 1u : 2u;
    if (b >= 0 && b < 8 && (sec == S_HOME || sec == S_SEQ) && !(sec == S_HOME && page == HP_SCENES)) {
        uint32_t l = (uint32_t)b + (sel_held ? 8u : 0u);
        if (rcs_queued(l)) return blink;
        return lanes[l].mute ? 0u : now_gate[NTRACK + l] ? 1u : 2u;   /* playing: a glow, lit as it hits */
    }
    if (w >= 0 && rpads) return now_gate[NTRACK + (uint32_t)w] ? 1u : (uint32_t)w == lane ? 2u : 0u;
    if (w >= 0 && sec == S_HOME && page == HP_TRACKS) {
        uint32_t st = step_page * 16u + (uint32_t)w;
        if (st >= track_len(ed())) return 0;
        return (held_steps >> w) & 1u || (running && pos[ed()] == st) ? 1u : TR(ed())->note[st] <= 127u ? 2u : 0u;
    }
    return 0xFFu;
}
