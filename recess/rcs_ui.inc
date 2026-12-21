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
static int rcs_event3(uint32_t kind, uint32_t id, int32_t arg);
static void rcs_dice_roll(uint32_t l);
static void rcs_lock_knob(uint32_t k, int32_t arg);
static void rcs_glo_knob(uint32_t k, int32_t arg);
static void rcs_macro_knob(uint32_t k, int32_t arg);
static uint8_t rkey_throw[27];
static int rcs_key3(uint32_t k, int w);
static uint32_t rcs_led3(uint32_t k);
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
    header(rpads ? "HOME > PADS ON" : "HOME");
    pagestrip();
    for (l = 0; l < NLANE; l++) {
        uint32_t t = NTRACK + l, len = track_len(t), pg = rcs_page(l), n = (len + 15u) / 16u, muted = lanes[l].mute;
        int32_t y = 26 + (int32_t)l * 10;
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
            if (k == K_WRITTEN || k == K_CHANGED || k == K_ADDED) {
                box(x, y + 1, 7, 6, muted ? C1 : C0);
                if (lanes[l].cond[st]) box(x + 1, y + 5, 5, 1, C2);       /* (a condition: a line under) */
                if (lanes[l].rtrig[st] & 7u) box(x + 1, y + 2, 1, 1, C3);  /* (a retrig: a corner) */
                if (lock_any(l, st)) box(x + 3, y + 3, 1, 1, C3);         /* (locks: a dot) */
            }
            else if (k == K_DROPPED) frame(x, y + 1, 7, 6, C1);
            else { box(x, y + 1, 7, 6, C2); if (!(s & 3u)) box(x + 2, y + 3, 3, 2, C1); }
            if (running && pos[t] == st) box(x, y + 8, 7, 1, C0);   /* the playhead */
        }
        if (n > 1u) for (s = 0; s < n; s++) box(221 + (int32_t)s * 4, y + 3, 3, 3, s == pg ? C0 : C1);   /* its pages */
    }
    num(vals[0], track_len(ed()), 0);
    div_name(ch->div, vals[1]);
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
    } else if (k == 1u) tr->div = (uint8_t)div_code((uint32_t)clampi((int32_t)div_pos(tr->div) + arg, 0, DIV_N - 1u));
    else if (k == 2u) tr->snd[S_LEVEL] = (uint8_t)clampi((int32_t)tr->snd[S_LEVEL] + arg, 0, 127);
    else tr->snd[D_TUNE] = (uint8_t)clampi((int32_t)tr->snd[D_TUNE] + arg, 0, 127);
    dirty = 1u;
}

static int rcs_event(uint32_t ev, int32_t arg)          /* 1: RECESS took it */
{
    uint32_t kind = HB_EV_KIND(ev), id = HB_EV_ID(ev), grid = sec == S_HOME && page == HP_TRACKS;
    if (rcs_event3(kind, id, arg)) return 1;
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
    if (kind == HB_EV_ENC && id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4 && sec == S_GLO && (page == GP_KEY || page == GP_SHIMMER) && !sel_held && !lfo_held) {
        rcs_glo_knob(id - HB_ENC_KNOB1, arg);
        return 1;
    }
    if (kind == HB_EV_ENC && id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4 && sec == S_GLO && (page == GP_THROWS || page == GP_RKEY)
        && !sel_held && !lfo_held) {                    /* THROWS: THROW TO; KEY: ROOT, SCALE (the other knobs: nothing) */
        if (id >= HB_ENC_KNOB3 || (page == GP_THROWS && id == HB_ENC_KNOB2)) return 1;
        if (page == GP_THROWS) rcs.throw_to = (uint8_t)clampi((int32_t)rcs.throw_to + arg, 0, 2);
        else if (id == HB_ENC_KNOB1) set.key_root = (uint8_t)wrap((int32_t)(set.key_root % 12u) + arg, 12);
        else set.mood = (uint8_t)clampi((int32_t)(set.mood % NSCALE) + arg, 0, (int32_t)NSCALE - 1);
        if (page == GP_RKEY) seq_preview();
        dirty = 1u;
        return 1;
    }
    if (kind == HB_EV_ENC && id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4 && sec == S_HOME && page == HP_FREE && !sel_held && !lfo_held) {
        rcs_macro_knob(id - HB_ENC_KNOB1, arg);
        return 1;
    }
    if (kind == HB_EV_ENC && id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4 && sec == S_ENV && held_steps && !sel_held && !lfo_held) {
        rcs_lock_knob(id - HB_ENC_KNOB1, arg);
        return 1;
    }
    if ((kind == HB_EV_BTN_DOWN || kind == HB_EV_BTN_UP) && (id == HB_BTN_OCT_DOWN || id == HB_BTN_OCT_UP) && (grid || sec == S_ENV) && !sel_held) {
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

/* a BASS lane chosen (and PADS off): the white keys its notes, where they play the chosen lane (EDIT, FX, LFO, CHAIN):
 * the key's notes from its root, an octave under on the first white key (CHROMATIC: as the keys are). Held: held. REC:
 * written on the nearest step, its length as long as the key was held */
static uint8_t rbass_note[27], rbass_step[27];          /* (each key: its note + 1; the step it wrote + 1) */
static uint32_t rbass_ms[27];
static uint32_t bass_note(uint32_t k, uint32_t w)
{
    uint32_t pcs = pcs_of(set.key_root % 12u, set.mood % NSCALE), p, d = 0;
    int32_t o = 12 * octave;
    if (pcs == 0xFFFu) return (uint32_t)clampi(53 + (int32_t)k + o, 0, 127);
    for (p = 48u + set.key_root % 12u; p < 127u; p++) if (pcs >> (p % 12u) & 1u) { if (d == w) break; d++; }
    return (uint32_t)clampi((int32_t)p + o, 0, 127);
}
static void bass_key(uint32_t k, uint32_t w, uint32_t vel)
{
    uint32_t l = lane % NLANE, p = bass_note(k, w);
    track_t *tr = TR(NTRACK + l);
    play_lane(l, p, vel ? vel : 100u);
    last_note[NTRACK + l] = (uint8_t)p;
    rbass_note[k] = (uint8_t)(p + 1u); rbass_step[k] = 0; rbass_ms[k] = H->ms();
    key_role[k] = KR_DRUM; dirty = 1u;
    if (rec_on) {                                       /* REC: the nearest step (ahead of the playhead: not again) */
        uint32_t ahead = 0, s = !running ? cursor % MAXSTEP : seq_rec_step(NTRACK + l, &ahead);
        if (s >= track_len(NTRACK + l)) return;
        if (ahead && running) rec_skip[NTRACK + l] = (uint8_t)(s + 1u);
        tr->note[s] = (uint8_t)p; tr->vel[s] = (uint8_t)(vel ? (vel > 127u ? 127u : vel) : 100u); tr->gate[s] = 4u;
        rbass_step[k] = (uint8_t)(s + 1u);
        ensure_steps(NTRACK + l);
        seq_preview();
    }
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
    if (w >= 0 && k < 27u && IS_NOTES(lanes[lane % NLANE].snd[D_DRUM]) && !rpads && !rfx_held && sec != S_HOME && sec != S_SEQ
        && sec != S_GLO && sec != S_ENV) { bass_key(k, (uint32_t)w, vel); return 1; }
    if (b >= 0 && b < 8 && sec == S_HOME && page == HP_DICE) {   /* DICE: that lane rolled (SEL: 9-16) */
        if (sel_held) sel_used = 1u;
        rcs_dice_roll((uint32_t)b + (sel_held ? 8u : 0u));
        key_role[k] = KR_PICK;
        return 1;
    }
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
    if (w >= 0 && sec == S_GLO && page == GP_MIXER && !rfx_held) return 0;   /* (GLO > MIXER: the white keys mute its strips) */
    if (rcs_key3(k, w)) return 1;
    if (w >= 0 && rfx_held) {                           /* FX + a white key: that lane thrown, while held */
        rfx_used = 1u; key_role[k] = KR_PICK;
        throw_mask = (uint16_t)(throw_mask | 1u << w); rkey_throw[k] = (uint8_t)(w + 1);
        dirty = 1u;
        return 1;
    }
    if (w >= 0 && rpads) {                              /* PADS: lane w, chosen, heard; REC keeps it */
        kit_hit((uint32_t)w, vel ? vel : 100u);
        rkey_lane[k] = (uint8_t)(w + 1);
        key_role[k] = KR_DRUM; dirty = 1u;
        return 1;
    }
    if (w >= 0 && sec == S_HOME && page == HP_TRACKS) { step_down((uint32_t)w); key_role[k] = KR_STEP; dirty = 1u; return 1; }
    if (w >= 0 && sec == S_HOME && page != HP_PERFORM) { key_role[k] = KR_PICK; return 1; }   /* (HOME's other pages: none) */
    if (w >= 0 && sec == S_ENV) { step_down((uint32_t)w); key_role[k] = KR_STEP; dirty = 1u; return 1; }   /* (held: its locks) */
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
    if (k < 27u && rkey_throw[k]) { throw_mask = (uint16_t)(throw_mask & ~(1u << (rkey_throw[k] - 1u))); rkey_throw[k] = 0; key_role[k] = KR_NONE; dirty = 1u; return 1; }
    if (k == rfill_k) { rfill_k = 0xFFu; fill_on = 0; dirty = 1u; }
    if (k < 27u && rbass_note[k]) {                     /* a BASS key let go: its note (if it's the lane's last), its length */
        uint32_t l = lane % NLANE, p = rbass_note[k] - 1u, j, other = 0;
        for (j = 0; j < 27u; j++) other |= j != k && rbass_note[j];
        if (!other) voice_lane_off(l);
        play_lane(l, p, 0);
        if (rbass_step[k]) {
            uint32_t held = H->ms() - rbass_ms[k], st = (uint32_t)(seq_sixteenth() * 1000.0f / 44100.0f) + 1u;
            TR(NTRACK + l)->gate[(rbass_step[k] - 1u) % MAXSTEP] = (uint8_t)clampi((int32_t)(held * 16u / st), 1, 64);
            seq_preview();
        }
        rbass_note[k] = 0; rbass_step[k] = 0; key_role[k] = KR_NONE; dirty = 1u;
        return 1;
    }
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
    if (b >= 0 && b < 8 && sec == S_HOME && page == HP_DICE) {   /* (DICE: the lane rolled last, lit) */
        uint32_t l = (uint32_t)b + (sel_held ? 8u : 0u);
        return l == lane % NLANE ? 1u : now_gate[NTRACK + l] ? 1u : 2u;
    }
    if (b >= 0 && b < 8 && (sec == S_HOME || sec == S_SEQ) && !(sec == S_HOME && page == HP_SCENES)) {
        uint32_t l = (uint32_t)b + (sel_held ? 8u : 0u);
        if (rcs_queued(l)) return blink;
        return lanes[l].mute ? 0u : now_gate[NTRACK + l] ? 1u : 2u;   /* playing: a glow, lit as it hits */
    }
    if (w >= 0 && rpads) return now_gate[NTRACK + (uint32_t)w] ? 1u : (uint32_t)w == lane ? 2u : 0u;
    if (rcs_led3(k) != 0xFFu) return rcs_led3(k);
    if (w >= 0 && ((sec == S_HOME && page == HP_TRACKS) || sec == S_ENV)) {
        uint32_t st = step_page * 16u + (uint32_t)w;
        if (st >= track_len(ed())) return 0;
        if ((held_steps >> w) & 1u || (running && pos[ed()] == st)) return 1u;
        {                                               /* what plays: written or a module's hit, not one a module dropped */
            uint32_t kd = disp[ed()][st].kind;
            return kd == K_WRITTEN || kd == K_CHANGED || kd == K_ADDED ? 2u : 0u;
        }
    }
    return 0xFFu;
}

/* ---- step 3: patterns, the song, the sets ----
 *   ARP          tapped: HOME > PATTERNS; held + a white key: that pattern at the next bar (SEL too: at once)
 *   PATTERNS     the 16 patterns of the set; a white key: that pattern at the next bar (stopped: at once);
 *                SEL + a white key: copied, SEL + another: pasted there; SEL + OCT- held a second: the playing one
 *                cleared. SET (KNOB 1): which of the 3 sets SAVE keeps into and SEL (tapped here) loads; ALL STEPS
 *                (KNOB 2): every lane's length at once
 *   SONG         entries of a pattern for so many bars: ENTRY, PATTERN (NONE: the entry goes), BARS, SONG on or
 *                off; PLAY with it on: from the first entry, round and round */
static uint8_t rarp, rarp_used, rclip = 0xFFu, rset_pick, rsong_cur;
static uint32_t rclr_ms;

static void rcs_pat_key(uint32_t w, uint32_t now)       /* a pattern, queued */
{
    char b[40], *p;
    if (set.song_on && rsong_n && running) { toast("THE SONG CHOOSES THE PATTERNS: SONG OFF FIRST"); return; }
    pat_queue(w, now);
    p = num(cat(b, "PATTERN "), w + 1u, 0);
    cat(p, !running || w == pat_cur ? "" : now ? ": AT ONCE" : ": AT THE BAR");
    toast(b);
}

static void rcs_patterns(void)
{
    static const char *const F[] = {"WHITE", "QUEUE", "SEL", "COPY", "SAVE", "KEEP"};
    static const char *const N[4] = {"SET", "ALL STEPS", "", ""};
    uint32_t p, q = pat_queued(), blink = (H->ms() / 250u) & 1u, l, len = track_len(NTRACK), same = 1u;
    char b[40], vals[4][16];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("HOME");
    pagestrip();
    cat(num(cat(b, "SET "), rset_pick + 1u, 0), rset_pick == rset_cur ? "" : set_used(rset_pick) ? ": SEL LOADS IT" : ": EMPTY, SEL STARTS IT");
    say(4, 13, b, C0);
    for (p = 0; p < NPAT; p++) {
        int32_t x = 4 + (int32_t)(p % 4u) * 58, y = 24 + (int32_t)(p / 4u) * 40;
        uint32_t n = pat_hits(p), cur = p == pat_cur;
        uint16_t ink = cur ? C3 : n ? C0 : C1;
        if (cur) box(x, y, 54, 36, C0);
        else frame(x, y, 54, 36, n ? C1 : C2);
        if (p == q && blink) { frame(x - 1, y - 1, 56, 38, C0); frame(x, y, 54, 36, C0); }
        num(b, p + 1u, 0);
        glyphs(x + 4, y + 4, b, ink, 2);
        if (n) cat(num(b, n, 0), n == 1u ? " HIT" : " HITS"); else cat(b, "EMPTY");
        say(x + 4, y + 25, b, ink);
    }
    for (l = 1; l < NLANE; l++) if (track_len(NTRACK + l) != len) same = 0;
    num(vals[0], rset_pick + 1u, 0);
    if (same) num(vals[1], len, 0); else cat(vals[1], "MIXED");
    vals[2][0] = vals[3][0] = 0;
    knob_row(KNOB_Y, N, values);
    footer(F, 6);
}

static void rcs_song(void)
{
    static const char *const F[] = {"PLAY", "FROM ENTRY 1", "SEL+PLAY", "STOP"};
    static const char *const N[4] = {"ENTRY", "PATTERN", "BARS", "SONG"};
    uint32_t i, first = rsong_cur > 8u ? rsong_cur - 8u : 0u;
    char b[40], vals[4][16], *p;
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("HOME");
    pagestrip();
    p = cat(b, set.song_on ? "SONG ON: " : "SONG OFF: ");
    cat(num(p, rsong_n, 0), rsong_n == 1u ? " ENTRY" : " ENTRIES");
    say(4, 28, b, C0);
    for (i = first; i <= rsong_n && i < first + 10u && i < RSONG; i++) {
        int32_t y = 41 + (int32_t)(i - first) * 15;
        uint16_t ink = i == rsong_cur ? C3 : C0;
        if (i == rsong_cur) box(2, y - 2, 236, 13, C0);
        if (i == rsong_n) { say(8, y + 1, "+ A NEW ENTRY: TURN PATTERN", i == rsong_cur ? C3 : C1); continue; }
        num(b, i + 1u, 0); say_r(20, y + 1, b, ink);
        p = num(cat(b, "PATTERN "), rsong[i].pat + 1u, 0); say(32, y + 1, b, ink);
        cat(num(b, rsong[i].bars, 0), rsong[i].bars == 1u ? " BAR" : " BARS"); say(130, y + 1, b, ink);
        if (set.song_on && running && i == rsong_at) say(214, y + 1, "<", ink);   /* (the entry playing) */
    }
    num(vals[0], rsong_cur + 1u, 0);
    if (rsong_cur < rsong_n) { num(vals[1], rsong[rsong_cur].pat + 1u, 0); num(vals[2], rsong[rsong_cur].bars, 0); }
    else { cat(vals[1], "NONE"); cat(vals[2], "-"); }
    cat(vals[3], set.song_on ? "ON" : "OFF");
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

static void rcs_song_knob(uint32_t k, int32_t arg)
{
    uint32_t i;
    if (k == 0u) rsong_cur = (uint8_t)clampi((int32_t)rsong_cur + arg, 0, (int32_t)(rsong_n < RSONG ? rsong_n : RSONG - 1u));
    else if (k == 1u) {
        int32_t v = (rsong_cur < rsong_n ? (int32_t)rsong[rsong_cur].pat + 1 : 0) + arg;
        if (rsong_cur >= rsong_n) {                     /* the new entry: made */
            if (v < 1 || rsong_n >= RSONG) return;
            rsong[rsong_n].pat = (uint8_t)clampi(arg > 0 ? (int32_t)pat_cur + 1 : 1, 1, NPAT) - 1u;
            rsong[rsong_n].bars = 4u;
            rsong_n++;
        } else if (v < 1) {                             /* NONE: the entry goes */
            for (i = rsong_cur; i + 1u < rsong_n; i++) rsong[i] = rsong[i + 1u];
            rsong_n--;
            if (rsong_at >= rsong_n) rsong_at = 0;
        } else rsong[rsong_cur].pat = (uint8_t)(clampi(v, 1, NPAT) - 1);
    } else if (k == 2u) { if (rsong_cur < rsong_n) rsong[rsong_cur].bars = (uint8_t)clampi((int32_t)rsong[rsong_cur].bars + arg, 1, 64); }
    else set.song_on = arg > 0;
    dirty = 1u;
}

static void rcs_pat_knob(uint32_t k, int32_t arg)
{
    uint32_t l;
    if (k == 0u) rset_pick = (uint8_t)clampi((int32_t)rset_pick + arg, 0, NSET - 1);
    else if (k == 1u) {                                 /* every lane's length */
        int32_t v = clampi((int32_t)track_len(NTRACK) + arg, 1, MAXSTEP);
        for (l = 0; l < NLANE; l++) lanes[l].len = (uint8_t)v;
        if (step_page * 16u >= (uint32_t)v) step_page = ((uint32_t)v - 1u) / 16u;
        seq_preview();
    }
    dirty = 1u;
}

static void rcs_save(void)                              /* SAVE held: the set, into the SET chosen */
{
    char b[40];
    int r = set_save(rset_pick);
    if (r == 0) cat(num(cat(b, "SET "), rset_pick + 1u, 0), " KEPT");
    else cat(b, r == -2 ? "TOO MUCH TO KEEP: CLEAR A PATTERN" : r == -3 ? "SAVE ONCE THE PATTERN HAS SWITCHED" : "COULD NOT SAVE");
    toast(b);
}

static void rcs_load(void)                              /* SEL tapped on PATTERNS: the SET chosen */
{
    char b[40];
    seq_stop();
    if (set_load(rset_pick) == 0) cat(num(cat(b, "SET "), rset_pick + 1u, 0), " LOADED");
    else { seq_fresh(0); rset_cur = rset_pick; cat(num(cat(b, "SET "), rset_pick + 1u, 0), ": A FRESH ONE"); }
    lane = 0; step_page = 0; held_steps = 0;
    toast(b);
}

static int rcs_event3(uint32_t kind, uint32_t id, int32_t arg)   /* step 3's controls; 1: taken */
{
    uint32_t pats = sec == S_HOME && page == HP_ORACLE;
    if (kind == HB_EV_BTN_DOWN && id == HB_BTN_ARP) { rarp = 1u; rarp_used = 0; return 1; }
    if (kind == HB_EV_BTN_UP && id == HB_BTN_ARP) {
        rarp = 0;
        if (!rarp_used) { if (sec != S_HOME) go(S_HOME); page = HP_ORACLE; dirty = 1u; }
        return 1;
    }
    if (kind == HB_EV_BTN_DOWN && id == HB_BTN_PLAY && !running && set.song_on && rsong_n) song_start();   /* (then PLAY, as ever) */
    if (kind == HB_EV_BTN_UP && id == HB_BTN_SEL) {
        uint32_t load = pats && sel_held && !sel_used, gen = sec == S_HOME && page == HP_GENERATE && sel_held && !sel_used;
        rclip = 0xFFu; rclr_ms = 0;
        if (load) { button(HB_BTN_SEL, 0); rcs_load(); return 1; }
        if (gen) {                                      /* GENERATE: SEL alone writes the playing pattern anew */
            char b[48];
            button(HB_BTN_SEL, 0);
            rcs_generate(GEN_ST % 5u, GEN_DEN, GEN_WILD);
            cat(cat(b, "BUILT: "), GEN_STYLE[GEN_ST % 5u]);
            toast(b);
            return 1;
        }
        return 0;
    }
    if (kind == HB_EV_BTN_DOWN && id == HB_BTN_OCT_DOWN && pats && sel_held) { rclr_ms = H->ms() | 1u; sel_used = 1u; return 1; }
    if (kind == HB_EV_BTN_UP && id == HB_BTN_OCT_DOWN && pats && rclr_ms) { rclr_ms = 0; toast("HOLD A SECOND TO CLEAR IT"); return 1; }
    if (kind == HB_EV_ENC && id == HB_ENC_PRESETS && sec == S_HOME && page == HP_DICE && !sel_held && !lfo_held) {
        if (arg > 0) rcs_dice_roll(lane % NLANE);       /* PRESETS: right, the lane again; left, back as it was */
        else if (seq_undo() >= 0) toast("BACK AS IT WAS (LEFT AGAIN: THE ROLL)");
        else toast("NOTHING TO GO BACK TO");
        dirty = 1u;
        return 1;
    }
    if (kind == HB_EV_ENC && id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4 && sec == S_HOME && !sel_held && !lfo_held) {
        if (page == HP_ORACLE) { rcs_pat_knob(id - HB_ENC_KNOB1, arg); return 1; }
        if (page == HP_SONG) { rcs_song_knob(id - HB_ENC_KNOB1, arg); return 1; }
        if (page == HP_DICE) {
            uint32_t k = id - HB_ENC_KNOB1, w = DICE_OFF >> 3;
            if (k < 3u) { if ((arg > 0) == !!(DICE_OFF >> k & 1u)) DICE_OFF = (uint8_t)(DICE_OFF ^ 1u << k); }   /* (right: on) */
            else DICE_OFF = (uint8_t)((DICE_OFF & 7u) | (uint32_t)clampi((int32_t)w + arg, 0, 20) << 3);
            dirty = 1u;
            return 1;
        }
        if (page == HP_GENERATE) {
            uint32_t k = id - HB_ENC_KNOB1;
            if (k == 0u) GEN_ST = (uint8_t)clampi((int32_t)GEN_ST + arg, 0, 4);
            else if (k == 1u) GEN_DEN = (uint8_t)clampi((int32_t)GEN_DEN + arg, 0, 100);
            else if (k == 2u) GEN_WILD = (uint8_t)clampi((int32_t)GEN_WILD + arg, 0, 100);
            else if (k == 3u) GEN_SND = (uint8_t)clampi((int32_t)(GEN_SND % 3u) + arg, 0, 2);   /* SOUNDS: KEEP, STYLE, ANY */
            dirty = 1u;
            return 1;
        }
    }
    return 0;
}

static void rcs_poll(void)                              /* ui_draw: SEL + OCT- held on PATTERNS */
{
    if (rclr_ms && sel_held && H->ms() - rclr_ms >= 1000u) {
        char b[40];
        rclr_ms = 0;
        pat_clear(pat_cur);
        cat(num(cat(b, "PATTERN "), pat_cur + 1u, 0), " CLEARED");
        toast(b);
    }
}

static int rcs_key3(uint32_t k, int w)                  /* a white key, step 3's; 1: taken */
{
    char b[40];
    if (w < 0) return 0;
    if (rarp) { rarp_used = 1u; if (sel_held) sel_used = 1u; rcs_pat_key((uint32_t)w, sel_held); key_role[k] = KR_PICK; return 1; }
    if (rpads || sec != S_HOME || page != HP_ORACLE) return 0;
    if (sel_held) {                                     /* copy, then paste */
        int r;
        sel_used = 1u;
        if (rclip == 0xFFu) { rclip = (uint8_t)w; cat(num(cat(b, "PATTERN "), (uint32_t)w + 1u, 0), " COPIED: SEL + ANOTHER PASTES"); }
        else {
            r = pat_copy(rclip, (uint32_t)w);
            if (r == 0) cat(num(cat(num(cat(b, "PATTERN "), rclip + 1u, 0), " INTO "), (uint32_t)w + 1u, 0), "");
            else cat(b, r == -1 ? "NO ROOM FOR IT: CLEAR A PATTERN" : "AFTER THE SWITCH");
        }
        toast(b);
    } else rcs_pat_key((uint32_t)w, 0);
    key_role[k] = KR_PICK; dirty = 1u;
    return 1;
}

static uint32_t rcs_led3(uint32_t k)                    /* a white key on PATTERNS; 0xFF: not one */
{
    int w = WHITE_OF[k];
    if (w < 0 || rpads || !(sec == S_HOME && page == HP_ORACLE)) return 0xFFu;
    if ((uint32_t)w == pat_queued()) return (H->ms() / 250u) & 1u;
    return (uint32_t)w == pat_cur ? 1u : pat_hits((uint32_t)w) ? 2u : 0u;
}

/* ---- step 4: locks. On ENV the white keys are the chosen lane's steps (OCT: their pages); a step held and a knob
 * turned: that knob locked for it (and every step held), from the lane's own value; turned back to it, unlocked.
 * Held, ENV shows the step's sound as it will play. The drum itself is never locked. ---- */
static const uint8_t *rcs_locked(uint32_t l, const uint8_t *own, uint8_t *b)
{
    uint32_t i, w, st = 0;
    for (w = 0; w < 16u; w++) if (held_steps >> w & 1u) { st = held_st[w]; break; }
    for (i = 0; i < NS; i++) { int32_t v = lock_val(l, st, i); b[i] = (uint8_t)(v >= 0 ? v : own[i]); }
    return b;
}

static void rcs_lock_knob(uint32_t k, int32_t arg)
{
    uint32_t n, p = env_page(&n)->p[k & 3u], w, l = lane % NLANE, done = 0, last = 0;
    char b[48], v[16], *q;
    if (p >= NS || p == S_ENGINE || p == D_DRUM || p == S_PRESET) { toast("THE DRUM ITSELF CAN'T BE LOCKED"); return; }
    for (w = 0; w < 16u; w++) {
        uint32_t st = held_st[w];
        int32_t old, nv;
        if (!(held_steps >> w & 1u)) continue;
        old = lock_val(l, st, p);
        nv = clampi((old >= 0 ? old : (int32_t)lanes[l].snd[p]) + arg, 0, sound_param(E_DRUMS, p)->hi);
        if (lock_set(l, st, p, nv == (int32_t)lanes[l].snd[p] ? -1 : nv) < 0) { toast("ALL 256 LOCKS OF THIS PATTERN ARE IN USE"); return; }
        done++; last = (uint32_t)nv;
    }
    held_turned |= held_steps;
    q = cat(cat(b, sound_param(E_DRUMS, p)->name), " ");
    q = cat(q, sound_value(E_DRUMS, p, (uint8_t)last, v));
    cat(q, (uint32_t)last == lanes[l].snd[p] ? ": AS THE LANE" : done > 1u ? ": LOCKED, THOSE STEPS" : ": LOCKED");
    toast(b);
    dirty = 1u;
}

/* ---- step 5: GLO > BUS (the drum bus) and GLO > PUMP ---- */
static void rcs_pct(char *b, uint32_t v) { cat(num(b, v, 0), "%"); }

static void rcs_glo_bus(void)
{
    static const char *const F[] = {"GLO", "NEXT PAGE"};
    static const char *const N[4] = {"COMPRESS", "DRIVE", "ATTACK", "MIX"};
    char vals[4][16];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("GLO");
    pagestrip();
    say_wrap(4, 30, "THE DRUM BUS: EVERY LANE TOGETHER, BEFORE THE DELAY AND REVERB COME BACK. COMPRESS: LOUD HITS PRESSED "
                    "DOWN, THE REST BROUGHT UP. DRIVE: A SOFT CLIP AFTER IT. ATTACK: HOW QUICKLY IT CATCHES A HIT (UP: THE "
                    "CLICK GETS THROUGH). MIX: THE BUS AGAINST THE DRY LANES (BELOW 100: PARALLEL).", C1, 38);
    rcs_pct(vals[0], rcs.comp); rcs_pct(vals[1], rcs.drive); rcs_pct(vals[2], rcs.attack); rcs_pct(vals[3], rcs.mix);
    knob_row(KNOB_Y, N, values);
    footer(F, 2);
}

static void rcs_glo_pump(void)
{
    static const char *const F[] = {"GLO", "NEXT PAGE", "ENV > GROUP", "EACH LANE'S"};
    static const char *const N[4] = {"SOURCE", "DEPTH", "RELEASE", ""};
    char vals[4][16], nm[16];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("GLO");
    pagestrip();
    say_wrap(4, 30, "PUMP: THE SOURCE'S HITS (A LANE, OR A STEADY QUARTER) DUCK EVERY OTHER LANE, DEPTH DEEP, BACK OVER "
                    "RELEASE. HOW MUCH EACH LANE DUCKS: ENV > GROUP > PUMP (THE SNARE AT 0: UNTOUCHED).", C1, 38);
    if (rcs.psrc < NLANE) cat(cat(num(vals[0], rcs.psrc + 1u, 0), " "), drum_of(rcs.psrc, nm)); else cat(vals[0], "QUARTERS");
    rcs_pct(vals[1], rcs.pdepth);
    cat(num(vals[2], 10u + (uint32_t)rcs.prel * 5u, 0), " MS");
    vals[3][0] = 0;
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

static void rcs_glo_knob(uint32_t k, int32_t arg)
{
    if (page == GP_KEY) {
        uint8_t *v = k == 0u ? &rcs.comp : k == 1u ? &rcs.drive : k == 2u ? &rcs.attack : &rcs.mix;
        *v = (uint8_t)clampi((int32_t)*v + arg, 0, 100);
    } else {
        if (k == 0u) rcs.psrc = (uint8_t)clampi((int32_t)rcs.psrc + arg, 0, NLANE);
        else if (k == 1u) rcs.pdepth = (uint8_t)clampi((int32_t)rcs.pdepth + arg, 0, 100);
        else if (k == 2u) rcs.prel = (uint8_t)clampi((int32_t)rcs.prel + arg, 0, 118);
    }
    dirty = 1u;
}

/* ---- step 7: GLO > THROWS, HOME > MACROS; FX + a white key: a throw ---- */
static const char *const THROW_NAME[3] = {"DELAY", "REVERB", "BOTH"};

static void rcs_glo_later(void)                         /* THROWS, the KEY */
{
    static const char *const F[] = {"GLO", "NEXT PAGE"};
    static const char *const NT[4] = {"THROW TO", "", "", ""}, *const NK[4] = {"ROOT", "SCALE", "", ""};
    char vals[4][24], b[40];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("GLO");
    pagestrip();
    vals[0][0] = vals[1][0] = vals[2][0] = vals[3][0] = 0;
    if (page == GP_THROWS) {
        say_wrap(4, 30, "THROW TO: FX HELD AND A WHITE KEY HELD, THAT LANE GOES WHOLLY TO THE DELAY (OR THE REVERB, OR BOTH), ITS "
                        "ECHOES RINGING ON AFTER. LET GO: AS IT WAS.", C1, 38);
        cat(vals[0], THROW_NAME[rcs.throw_to % 3u]);
    } else {
        uint32_t n = 0;
        say_wrap(4, 30, "THE KEY THE BASS LANES PLAY IN: THEIR STEPS AND PITCH MODULES, EACH NOTE TO THE NEAREST OF ITS SCALE; "
                        "THE WHITE KEYS ITS NOTES, FROM THE ROOT. CHROMATIC: AS WRITTEN. THE DRUMS: NEVER.", C1, 38);
        cat(vals[0], ROOT_NAME[set.key_root % 12u]);
        cat(vals[1], SCALE_NAME[set.mood % NSCALE]);
        cat(cat(cat(b, ROOT_NAME[set.key_root % 12u]), " "), SCALE_NAME[set.mood % NSCALE]);
        say(4, 106, "PLAYING IN", C1);
        while (b[n]) n++;
        if (n <= 19u) glyphs(4, 118, b, C0, 2); else say(4, 122, b, C0);
    }
    knob_row(KNOB_Y, page == GP_THROWS ? NT : NK, values);
    footer(F, 2);
}

static void rcs_signed(char *b, int32_t v) { char *p = b; if (v > 0) *p++ = '+'; else if (v < 0) *p++ = '-'; cat(num(p, (uint32_t)(v < 0 ? -v : v), 0), "%"); }

static void rcs_macros(void)
{
    static const char *const F[] = {"REC", "WRITES THEM", "ENV > GROUP", "WHICH LANES"};
    static const char *const N[4] = {"DECAY", "TONE", "SPACE", "CRUSH"};
    char vals[4][16];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("HOME");
    pagestrip();
    say_wrap(4, 30, "EVERY LANE AT ONCE (ITS MACROS ON, ENV > GROUP): DECAY SHORTER OR LONGER; TONE DARKER OR BRIGHTER; "
                    "SPACE: MORE TO THE DELAY AND REVERB; CRUSH: FEWER BITS. THE LANES' OWN KNOBS STAY AS SET. REC ON, "
                    "PLAYING: THE MOVES ARE WRITTEN AS LOCKS ON THE STEPS THEY PASS.", C1, 38);
    rcs_signed(vals[0], rcs.mdecay); rcs_signed(vals[1], rcs.mtone);
    cat(num(vals[2], rcs.mspace, 0), "%"); cat(num(vals[3], rcs.mcrush, 0), "%");
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

static void rcs_macro_knob(uint32_t k, int32_t arg)
{
    uint32_t l;
    if (k == 0u) rcs.mdecay = (int8_t)clampi(rcs.mdecay + arg, -100, 100);
    else if (k == 1u) rcs.mtone = (int8_t)clampi(rcs.mtone + arg, -100, 100);
    else if (k == 2u) rcs.mspace = (uint8_t)clampi((int32_t)rcs.mspace + arg, 0, 100);
    else rcs.mcrush = (uint8_t)clampi((int32_t)rcs.mcrush + arg, 0, 100);
    if (rec_on && running)                              /* REC: the moves as locks, on the steps playing */
        for (l = 0; l < NLANE; l++) {
            const lane_t *ln = &lanes[l];
            uint32_t st = pos[NTRACK + l] % MAXSTEP;
            if (!ln->snd[D_MACRO] || ln->note[st] > 127u) continue;
            if (k == 0u) lock_set(l, st, D_DECAY, ln->snd[D_DECAY] + rcs.mdecay * 64 / 100);
            else if (k == 1u) lock_set(l, st, D_TONE, clampi(ln->snd[D_TONE] + rcs.mtone * 64 / 100, 0, 127));
            else if (k == 2u) lock_set(l, st, S_REVERB, clampi(ln->snd[S_REVERB] + rcs.mspace, 0, 127));
            else lock_set(l, st, S_CRUSH, clampi(ln->snd[S_CRUSH] + rcs.mcrush, 0, 127));
        }
    dirty = 1u;
}

/* ---- HOME > DICE: a lane at a time ---- */
static void rcs_dice_roll(uint32_t l)
{
    uint32_t what = ~DICE_OFF & 7u, did;
    char b[56], nm[16], *p;
    l %= NLANE;
    if (!what) { toast("DICE: STEPS, MODULES, FX ALL OFF"); return; }
    if (lane % NLANE != l) choose_lane(l);
    seq_keep(NTRACK + l);                               /* (PRESETS left: back) */
    did = rcs_dice_lane(l, what, (DICE_OFF >> 3) * 5u);
    p = cat(cat(num(cat(b, "LANE "), l + 1u, 0), " "), drum_of(l, nm));
    p = cat(p, ":");
    if (did & 1u) p = cat(p, " STEPS");
    if (did & 2u) p = cat(p, " MODULES");
    if (did & 4u) p = cat(p, " FX");
    if (!did) cat(p, " NOTHING TO ROLL");
    toast(b);
    dirty = 1u;
}

static void rcs_dice_page(void)
{
    static const char *const F[] = {"BLACK", "ROLL", "PRESETS", "AGAIN/BACK"};
    static const char *const N[4] = {"STEPS", "MODULES", "FX", "WILD"};
    char vals[4][24], nm[16];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    uint32_t l, s, k;
    header("HOME");
    pagestrip();
    say_wrap(4, 30, "A BLACK KEY ROLLS ITS LANE (SEL: LANES 9-16) BY WHAT PLAYS ON IT: A KICK ON THE BEATS, HATS ON THE 8THS, "
                    "BASS AND VOX IN GLO > KEY. THE SOUND STAYS. PRESETS RIGHT: THE LANE AGAIN; LEFT: BACK.", C1, 38);
    l = lane % NLANE;
    cat(cat(num(cat(vals[3], "LANE "), l + 1u, 0), " "), drum_of(l, nm));
    say(4, 100, vals[3], C0);
    for (s = 0; s < 16u; s++) {                         /* (its first 16 steps) */
        k = disp[NTRACK + l][s].kind;
        box(4 + (int32_t)s * 14 + (int32_t)(s / 4u) * 3, 112, 12, 8,
            s >= track_len(NTRACK + l) ? C3 : k == K_WRITTEN || k == K_CHANGED || k == K_ADDED ? C0 : C2);
    }
    for (l = 0; l < NLANE; l++)                         /* (every lane, small) */
        for (s = 0; s < 16u; s++) {
            k = disp[NTRACK + l][s].kind;
            box(4 + (int32_t)s * 14 + (int32_t)(s / 4u) * 3, 126 + (int32_t)l * 4, 12, 3,
                s >= track_len(NTRACK + l) ? C3 : k == K_WRITTEN || k == K_CHANGED || k == K_ADDED ? (l == lane % NLANE ? C0 : C1) : C2);
        }
    for (k = 0; k < 3u; k++) cat(vals[k], DICE_OFF >> k & 1u ? "OFF" : "ON");
    vals[3][0] = 0; cat(num(vals[3], (DICE_OFF >> 3) * 5u, 0), "%");
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}

/* ---- step 6: HOME > GENERATE ---- */
static void rcs_gen_page(void)
{
    static const char *const F[] = {"SEL", "BUILD IT", "BLACK", "MUTE"};
    static const char *const N[4] = {"STYLE", "DENSITY", "WILD", "SOUNDS"};
    static const char *const SN[3] = {"KEEP", "STYLE", "ANY"};
    char vals[4][24];
    const char *values[4] = {vals[0], vals[1], vals[2], vals[3]};
    header("HOME");
    pagestrip();
    say_wrap(4, 30, "SEL WRITES THE PLAYING PATTERN ANEW, ALL 16 LANES, IN A STYLE; THE MODULES AND OTHER PATTERNS STAY. "
                    "DENSITY: HOW MANY OF THE HITS THE STYLE MAY HAVE. WILD: FURTHER FROM ITS HABITS (IDM: RETRIGS, "
                    "CONDITIONS, LOCKS, LANES OF OTHER LENGTHS). SOUNDS: KEPT, THE STYLE'S, OR ANY OF EACH DRUM. SEL AGAIN: "
                    "ANOTHER.", C1, 38);
    {                                                   /* the playing pattern, small: what SEL built */
        uint32_t l, s;
        for (l = 0; l < NLANE; l++)
            for (s = 0; s < 16u; s++) {
                uint32_t k = disp[NTRACK + l][s].kind;
                box(4 + (int32_t)s * 14 + (int32_t)(s / 4u) * 3, 124 + (int32_t)l * 4, 12, 3,
                    s >= track_len(NTRACK + l) ? C3 : k == K_WRITTEN || k == K_CHANGED || k == K_ADDED ? C0 : C2);
            }
    }
    cat(vals[0], GEN_STYLE[GEN_ST % 5u]);
    cat(num(vals[1], GEN_DEN, 0), "%"); cat(num(vals[2], GEN_WILD, 0), "%");
    vals[3][0] = 0; cat(vals[3], SN[GEN_SND % 3u]);
    knob_row(KNOB_Y, N, values);
    footer(F, 4);
}
