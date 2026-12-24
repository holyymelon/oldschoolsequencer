/* SPDX-License-Identifier: GPL-3.0-only */
/* PICK: a list to choose from, opened by PRESETS where it chooses a module (EDIT, FX, the CHAIN), a modulator's type (LFO),
 * a sound (ENV) or GENERATE's style. Its groups down the left (a black key each), the group's own on the right (a white key
 * each, as numbered), what's there drawn below with its words. PRESETS' first turn only opens it; then a click a step down
 * the list, straight on from one group into the next, and where you stop (PK_SETTLE) is tried, playing; a key's is at once. EDIT or the same white key again keeps it; HOME puts the old one back as it was, knobs and all,
 * and so does a knob or another button, which then does its own (a knob turns the old one). The style is only chosen:
 * SEL builds. Included by oss_ui.c. */

enum { PK_MODULE = 1, PK_LFO, PK_SOUND, PK_STYLE, PK_VALUE, PK_SKIN };   /* (PK_VALUE: a knob's long list: oss_lists.inc) */
enum { PS_TRACK, PS_SYNTH, PS_KITS, PS_MACH };          /* (the sounds: a track's; a synth lane's; the kits; RECESS's lanes) */
static uint8_t pk_on, pk_kind, pk_idx, pk_src, pk_eat;  /* (pk_eat: 1 + the button that closed it, its release kept) */
static uint8_t pk_tried, pk_t, pk_page, pk_pend;        /* something tried; the track (or modulator) and page it opened on;
                                                         * the highlight moved on, not yet tried */
static uint32_t pk_ms;                                  /* (the last turn: tried once PRESETS rests this long) */
#define PK_SETTLE 180u
static uint16_t pk_was;                                 /* the item in place when it opened (as listed, not as shown) */
static void pk_cpy(uint8_t *d, const uint8_t *f, uint32_t n) { while (n--) *d++ = *f++; }   /* (no libc here) */
static union {                                          /* what was in place, to put back */
    struct { slot_t s[NSLOT]; uint8_t x[NSLOT][4], lock; } m;   /* (the whole chain: a chain of yours tried changes it all) */
    int32_t v;                                          /* (a knob's value) */
    modl_t l;
    struct {
        uint8_t snd[NS];
#ifndef RECESS
        uint8_t other[NS], how, spare0, spare1, lane, lanes[NLANE][NS];   /* (a set of 8 tried: the drum machine as it was) */
#endif
    } s;
} pk_old;
static uint16_t pk_at, pk_seen;                         /* (pk_seen: what was in place last we looked; moved elsewhere, the list follows) */
static uint32_t pk_keys;                                /* keys pressed in it: their release kept */
uint32_t ui_pick(void) { return pk_on ? 1u + pk_at : 0u; }   /* (the tests) 0: closed; else 1 + the item highlighted */

static const uint8_t LFO_ORDER[M_NTYPES] = {M_OFF,  M_LFO, M_SH, M_ENV, M_STEP,  M_CHAOS, M_DRUNK, M_LORENZ,
    M_VELO, M_CC, M_PRESS, M_FOLLOW, M_LOUD,  M_BOUNCE, M_SPRING, M_ORBIT, M_PENDULUM,  M_BREATH, M_HEART, M_SCRATCH,
    M_PHRASE, M_MATH};
static const struct { uint8_t at; const char *name; } LFO_GROUP[6] = {{1, "SHAPES"}, {5, "WANDERING"}, {8, "FOLLOWING"},
    {13, "MOTION"}, {17, "ALIVE"}, {20, "TIME"}};
_Static_assert(sizeof LFO_ORDER == M_NTYPES, "the LFO list misses a type");
#ifdef RECESS
#define NSTYLE 5u
static const uint8_t STYLE_ORDER[NSTYLE] = {0, 1, 2, 3, 4};
static const char *const STYLE_TEXT[NSTYLE] = {
    TX("FOUR ON THE FLOOR: THE KICK ON EVERY BEAT, CLAPS AND SNARES ON 2 AND 4, OPEN HATS ON THE OFFBEATS, SHAKERS BETWEEN."),
    TX("A BROKEN BEAT: KICKS AND SNARES SYNCOPATED, GHOST NOTES, RIDES AND RATTLES; AT 170 IT'S JUNGLE."),
    TX("A LAZY BACKBEAT: KICKS LATE AND LOOSE, A FAT SNARE ON 2 AND 4, DUSTY HATS."),
    TX("HITS STRAY FROM HABIT: BURSTS, GAPS, ODD PLACES; WILD MATTERS MOST HERE."),
    TX("EACH DRUM'S FIRST LANE FROM A BREAKS PATTERN (TECHNO, FOUR ON THE FLOOR, MINIMAL, STEPPERS): SPARSE AND DEEP."),
};
#else
#define NSTYLE GS_N
static const uint8_t STYLE_ORDER[NSTYLE] = {GS_RANDOM, GS_AMBIENT, GS_DUBTECHNO, GS_DOWNTEMPO, GS_LOFI, GS_TECHNO, GS_HOUSE, GS_GARAGE, GS_ACID,
    GS_ARCADE, GS_IDM, GS_BREAKS};
static const char *const STYLE_TEXT[NSTYLE] = {   /* (in STYLE_NAME's order) */
    TX("ONE OF THE STYLES, PICKED AT EACH BUILD."),
    TX("60-90 BPM, NO BEAT: SLOW LOOPS, A DRONE."),
    TX("85-160 BPM: GLITCHED CHIMES, ODD LOOPS."),
    TX("130-138 BPM: OFFBEAT BASS, STABS, METAL."),
    TX("130-142 BPM: A 303 SLIDING, STABS."),
    TX("116-124 BPM: CHORDS IN ECHO, A DEEP SUB."),
    TX("128-138 BPM, OR 170-176 AS JUNGLE."),
    TX("120-126 BPM, SWUNG: PIANO, STRINGS."),
    TX("70-90 BPM, LAZY: WORN KEYS, A FLUTE."),
    TX("130-136 BPM, SWUNG: SKIPPING ORGANS."),
    TX("84-98 BPM: DARK KEYS, A SUB, BELLS."),
    TX("140-168 BPM: CHIPS, A TUNE, ARPEGGIOS."),
};
#endif
static const char *const STYLE_GROUP_NAME[4] = {"ANY", "CALM", "DANCE", "BROKEN"};
/* the skins by kind (SKINS' own order is kept: a skin's number is what's saved) */
static const uint8_t SKIN_ORDER[NSKIN] = {0, 1, 2, 3, 18,  4, 5, 6, 7, 16, 17, 20, 19,  8, 9, 10, 11,  12, 13, 14, 27, 29,
    15, 22, 23, 24, 25, 26,  21, 28, 30, 31};
static const struct { uint8_t at; const char *name; } SKIN_GROUP[6] = {{0, "HANDHELDS"}, {5, "SCREENS"}, {13, "SYNTHWAVE"},
    {17, "PASTEL"}, {22, "NATURE"}, {28, "MOODS"}};
static const char *const SKIN_TEXT[NSKIN] = {   /* (in SKINS' order) */
    TX("THE FIRST HANDHELD'S PEA-GREEN SCREEN."), TX("ITS SLIMMER, GREY SUCCESSOR."), TX("THE BACKLIT ONE, GLOWING TEAL."),
    TX("RED ON BLACK, LIKE THE 3D GOGGLES."), TX("AN AMBER TERMINAL."), TX("A GREEN CRT, GLOWING, DARKER AT THE BOTTOM."), TX("BLUE, AND READY."),
    TX("THE HANDHELD'S GREEN, AFTER DARK."), TX("CYAN AND PINK ON PURPLE."), TX("PURPLE FADING INTO RED."), TX("PINK FADING INTO SKY BLUE."),
    TX("A GRID AT NIGHT."), TX("SOFT PURPLE."), TX("SOFT GREEN."), TX("SOFT ORANGE."), TX("DEEPER FURTHER DOWN."),
    TX("CYAN AND MAGENTA ON BLACK: EARLY PC GRAPHICS."), TX("A HI-FI'S BLUE-GREEN FLUORESCENT DISPLAY."),
    TX("A POCKET CALCULATOR'S GREY-GREEN LCD."), TX("E-INK: BLACK ON PAPER WHITE."), TX("AN ORANGE GAS-PLASMA PANEL."),
    TX("A TAPE'S CREAM LABEL AND ITS ORANGE STRIPE."), TX("PALE LEAVES ON A DARK FOREST FLOOR, DARKER BELOW."),
    TX("SAND IN THE SUN, WARMER BELOW."), TX("PALE BLUE ICE."), TX("DARK MOSS."), TX("RUST ON IRON, DARKER BELOW."), TX("BUBBLEGUM PINK."),
    TX("CREAM IN COFFEE."), TX("CHERRY BLOSSOM: PALE PINK, DEEP ROSE."), TX("THE GOLDEN HOUR, ROSE BELOW."), TX("SLATE STORM CLOUDS, DARKER BELOW."),
};
_Static_assert(sizeof SKIN_ORDER == NSKIN && sizeof SKIN_TEXT / sizeof *SKIN_TEXT == NSKIN, "a skin missing from PICK");
static uint32_t skin_pos(uint32_t s) { uint32_t i; for (i = 0; i < NSKIN; i++) if (SKIN_ORDER[i] == s) return i; return 0; }
static uint32_t skin_at(uint32_t i) { return SKIN_ORDER[i % NSKIN]; }
static const char *skin_group(uint32_t s, uint32_t *g0, uint32_t *g1)   /* skin s's kind: its places in the list */
{
    uint32_t p = skin_pos(s), g;
    for (g = 6u; g-- > 0u;) if (p >= SKIN_GROUP[g].at) { *g0 = SKIN_GROUP[g].at; *g1 = g + 1u < 6u ? SKIN_GROUP[g + 1u].at : NSKIN; return SKIN_GROUP[g].name; }
    *g0 = 0; *g1 = NSKIN;
    return "";
}

/* ---- the lists: how many, the group an item is in, its name, putting it in place, which is in place now ---- */
static uint8_t *pk_snd(void)                            /* the sound PICK changes */
{
#ifdef RECESS
    return lanes[lane % NLANE].snd;
#else
    return pk_src == PS_SYNTH ? lanes[lane % NLANE].snd : tracks[sel % NTRACK].snd;
#endif
}
static uint32_t pk_mine(uint32_t *mi)                   /* your saved sounds, in order */
{
    uint32_t k, n = 0;
    for (k = 0; k < NMINE; k++) if (mine_used(k)) mi[n++] = k;
    return n;
}
static uint32_t pk_synth_at(uint32_t i)                 /* (a synth lane) the ith factory sound that isn't a drum: its PRESETS place */
{
    uint32_t k, np = sound_npresets(), n = 0;
    for (k = 0; k < np; k++) if (sound_kind(sound_order(k)) != PK_DRUMS) { if (n == i) return k; n++; }
    return 0;
}
static uint32_t pk_u(void);                             /* (the highlighted one, as listed) */
static uint32_t ck_kind(uint32_t k) { return k < NRH ? KIND_RH : k < NRH + NPI ? KIND_PI : KIND_FX; }   /* (a chain's kth slot) */
static uint32_t ck_idx(uint32_t k) { return k < NRH ? k : k < NRH + NPI ? k - NRH : k - NRH - NPI; }
static void slot_put(slot_t *s, const slot_t *v)        /* (a slot written whole: nothing while it's written, as slot_type does) */
{
    slot_t o = *v;
    uint8_t ty = o.type;
    o.type = 0; s->type = 0;
    *s = o;
    s->type = ty;
}
static void pk_restore_all(void)                        /* (PICK on a module) the track's chain as it was when it opened */
{
    uint32_t k;
    for (k = 0; k < NSLOT; k++) {                       /* (those given back first: the lanes' pool) */
        slot_t *sl = slot_of(pk_t, ck_kind(k), ck_idx(k));
        if (sl->type != pk_old.m.s[k].type && !pk_old.m.s[k].type) slot_type(pk_t, ck_kind(k), ck_idx(k), 0);
    }
    for (k = 0; k < NSLOT; k++) {
        slot_t *sl = slot_of(pk_t, ck_kind(k), ck_idx(k));
        if (sl->type != pk_old.m.s[k].type) slot_type(pk_t, ck_kind(k), ck_idx(k), pk_old.m.s[k].type);
        if (pk_old.m.s[k].type || sl->type) slot_put(sl, &pk_old.m.s[k]);
        pk_cpy(TR(pk_t)->xtra[k], pk_old.m.x[k], 4);
    }
    if (pk_t < NTRACK) trk_lock[pk_t] = pk_old.m.lock;
    seq_preview();
}
#ifdef RECESS
#define pk_ny 0u
#define pk_nc 0u
#define pk_chain 0u
#else
static uint8_t pk_ny, pk_nc, pk_ym[NOWNM], pk_yc[NOWNC], pk_chain;   /* YOURS: your modules of the slot's kind; CHAINS (on the
                                                         * CHAIN page): yours; a chain tried */
static void pk_back_chain(void) { pk_restore_all(); pk_chain = 0; }
#endif
#include "oss_lists.inc"                                /* (a knob's long list: BREAKS, TUNES, MORSE's words, the moods) */
static uint32_t u_n(void)                               /* (u_*: the list itself; pk_*: as shown, FAVOURITES and all) */
{
    if (pk_on == PK_VALUE) return vl_n();
    switch (pk_on) {
    case PK_MODULE: return npick(pk_kind) + pk_ny + pk_nc;   /* (then YOURS, then CHAINS) */
    case PK_LFO: return M_NTYPES;
    case PK_STYLE: return NSTYLE;
    case PK_SKIN: return NSKIN;
    default: {
        uint32_t np = sound_npresets(), mi[NMINE], k, n = 0;
#ifdef RECESS
        (void)mi; (void)k; (void)np; (void)n;
        return mach_npresets();
#else
        if (pk_src == PS_KITS) return kit_count() + 1u;
        if (pk_src == PS_SYNTH) { for (k = 0; k < np; k++) n += sound_kind(sound_order(k)) != PK_DRUMS; return n; }
        return np + pk_mine(mi) + kit_count();
#endif
    }
    }
}
static const char *u_group(uint32_t i, uint32_t *g0, uint32_t *g1)
{
    uint32_t n = u_n(), g;
    if (pk_on == PK_VALUE) return vl_group(i, g0, g1);
    switch (pk_on) {
    case PK_MODULE: {
        uint32_t np = npick(pk_kind);
        if (i < np) return mod_group(pk_kind, i, g0, g1);
        if (i < np + pk_ny) { *g0 = np; *g1 = np + pk_ny; return "YOURS"; }
        *g0 = np + pk_ny; *g1 = n; return "CHAINS";
    }
    case PK_SKIN:
        for (g = 6u; g-- > 0u;) if (i >= SKIN_GROUP[g].at) { *g0 = SKIN_GROUP[g].at; *g1 = g + 1u < 6u ? SKIN_GROUP[g + 1u].at : n; return SKIN_GROUP[g].name; }
        break;
    case PK_LFO:
        if (!i) { *g0 = 0; *g1 = 1; return "OFF"; }
        for (g = 6u; g-- > 0u;) if (i >= LFO_GROUP[g].at) { *g0 = LFO_GROUP[g].at; *g1 = g + 1u < 6u ? LFO_GROUP[g + 1u].at : n; return LFO_GROUP[g].name; }
        break;
    case PK_STYLE:
#ifdef RECESS
        *g0 = 0; *g1 = n; return "STYLES";
#else
        if (!i) { *g0 = 0; *g1 = 1; return STYLE_GROUP_NAME[0]; }
        g = i < 5u ? 1u : i < 10u ? 2u : 3u;
        *g0 = g == 1u ? 1u : g == 2u ? 5u : 10u; *g1 = g == 1u ? 5u : g == 2u ? 10u : n;
        return STYLE_GROUP_NAME[g];
#endif
    default: {
#ifdef RECESS
        const char *m = mach_preset_machine(mach_preset_at(i));
        for (*g0 = i; *g0 > 0u && mach_preset_machine(mach_preset_at(*g0 - 1u)) == m; (*g0)--) {}
        for (*g1 = i + 1u; *g1 < n && mach_preset_machine(mach_preset_at(*g1)) == m; (*g1)++) {}
        return m;
#else
        uint32_t np = sound_npresets(), mi[NMINE], nm = pk_mine(mi), kind;
        if (pk_src == PS_KITS) { *g0 = 0; *g1 = n; return "LANES"; }
        if (pk_src == PS_SYNTH) {
            kind = sound_kind(sound_order(pk_synth_at(i)));
            for (*g0 = i; *g0 > 0u && sound_kind(sound_order(pk_synth_at(*g0 - 1u))) == kind; (*g0)--) {}
            for (*g1 = i + 1u; *g1 < n && sound_kind(sound_order(pk_synth_at(*g1))) == kind; (*g1)++) {}
            return KIND_NAME[kind % PK_N];
        }
        if (i >= np + nm) { *g0 = np + nm; *g1 = n; return "LANES"; }
        if (i >= np) { *g0 = np; *g1 = np + nm; return "YOURS"; }
        kind = sound_kind(sound_order(i));
        for (*g0 = i; *g0 > 0u && sound_kind(sound_order(*g0 - 1u)) == kind; (*g0)--) {}
        for (*g1 = i + 1u; *g1 < np && sound_kind(sound_order(*g1)) == kind; (*g1)++) {}
        return KIND_NAME[kind % PK_N];
#endif
    }
    }
    *g0 = 0; *g1 = n;
    return "";
}
static void u_name(uint32_t i, char *b)
{
    b[0] = 0;
    if (pk_on == PK_VALUE) { cat(b, vl_name(i)); return; }
    if (pk_on == PK_SKIN) { cat(b, SKINS[SKIN_ORDER[i % NSKIN]].name); return; }
    switch (pk_on) {
    case PK_MODULE: {
#ifndef RECESS
        uint32_t np = npick(pk_kind);
        if (i >= np + pk_ny) { num(cat(b, "CHAIN "), pk_yc[(i - np - pk_ny) % NOWNC] + 1u, 0); break; }
        if (i >= np) { num(cat(cat(b, slot_info(pk_kind, own_mod_type(pk_ym[(i - np) % NOWNM]))->name), " "), pk_ym[(i - np) % NOWNM] + 1u, 0); break; }
#endif
        cat(b, i ? slot_info(pk_kind, mod_at(pk_kind, i))->name : "EMPTY");
        break;
    }
    case PK_LFO: cat(b, MOD_INFO[LFO_ORDER[i % M_NTYPES]].name); break;
#ifdef RECESS
    case PK_STYLE: cat(b, GEN_STYLE[STYLE_ORDER[i % NSTYLE]]); break;
    default: cat(b, mach_preset_name(mach_preset_at(i))); break;
#else
    case PK_STYLE: cat(b, STYLE_NAME[STYLE_ORDER[i % NSTYLE]]); break;
    default: {
        uint32_t np = sound_npresets(), mi[NMINE], nm = pk_mine(mi);
        if (pk_src == PS_KITS) { cat(b, i < kit_count() ? kit_name(i) : "NONE"); break; }
        if (pk_src == PS_SYNTH) { cat(b, sound_preset_name(sound_order(pk_synth_at(i)))); break; }
        if (i >= np + nm) cat(b, kit_name(i - np - nm));
        else if (i >= np) preset_label(64u + mi[i - np], b);
        else cat(b, sound_preset_name(sound_order(i)));
        break;
    }
#endif
    }
}
static uint32_t u_now(void)                             /* the item in place now */
{
    uint32_t i, n = u_n();
    if (pk_on == PK_VALUE) return vl_pos((uint32_t)vl_get());
    if (pk_on == PK_SKIN) return skin_pos(skin);
    switch (pk_on) {
    case PK_MODULE: return mod_pos(pk_kind, slot_of(pk_t, pk_kind, pk_idx)->type);
    case PK_LFO: for (i = 0; i < n; i++) if (LFO_ORDER[i] == mods[pk_t].type) return i; return 0;
#ifdef RECESS
    case PK_STYLE: return GEN_ST % NSTYLE;
    default: { uint32_t m = mach_preset_of(pk_snd()[S_PRESET]); return m < mach_npresets() ? mach_preset_pos(m) : 0u; }
#else
    case PK_STYLE: for (i = 0; i < n; i++) if (STYLE_ORDER[i] == gen.style) return i; return 0;
    default: {
        uint32_t pv = pk_snd()[S_PRESET], np = sound_npresets(), mi[NMINE], nm = pk_mine(mi), k;
        if (pk_src == PS_KITS) return kit_track() < NTRACK && set.spare[1] < kit_count() ? set.spare[1] : kit_count();
        if (pk_src == PS_SYNTH) {
            if (!sound_valid(pv)) return 0;
            for (i = 0; i < n; i++) if (sound_order(pk_synth_at(i)) == preset_idx(pv)) return i;
            return 0;
        }
        if (sound_valid(pv)) return sound_pos(preset_idx(pv));
        if (pv >= 64u && pv < 64u + NMINE) for (k = 0; k < nm; k++) if (mi[k] == pv - 64u) return np + k;
        return 0;
    }
#endif
    }
}
static void u_apply(uint32_t i)                         /* in place, now */
{
    char b[48];
    b[0] = 0;
    if (pk_on == PK_SKIN) {                             /* (tried: the whole screen in it; kept to the FM-1 only by EDIT) */
        if (skin != SKIN_ORDER[i % NSKIN]) { skin = SKIN_ORDER[i % NSKIN]; pk_tried = 1u; dirty = 1u; }
        return;
    }
    if (pk_on == PK_VALUE) {
        int32_t v = (int32_t)vl_order()[i % vl_n()];
        if (v != vl_get()) { vl_set(v); pk_tried = 1u; }
        return;
    }
    switch (pk_on) {
    case PK_MODULE: {
        uint32_t ty = mod_at(pk_kind, i);
        int r;
#ifndef RECESS
        uint32_t np = npick(pk_kind);
        if (i >= np) {                                  /* one of yours: a module, or a whole chain */
            if (pk_chain) pk_back_chain();              /* (a chain tried before: the track's own again first) */
            pk_tried = 1u;
            if (i >= np + pk_ny) { r = own_chain_apply(pk_yc[(i - np - pk_ny) % NOWNC], pk_t); pk_chain = 1u; }
            else r = own_mod_apply(pk_ym[(i - np) % NOWNM], pk_t, pk_kind, pk_idx);
            if (r == -2) toast("COULD NOT READ IT");
            else if (r < 0) { cat(num(cat(b, "THE LANES' "), NKIT, 0), " MODULES ARE ALL IN USE"); toast(b); }
            else if (r > 0) toast("ALL TWELVE NOTES: THE TRACK'S KEY IS FREE");
            seq_preview();
            page = 0;
            return;
        }
        if (pk_chain) pk_back_chain();
#endif
        if (i == pk_was) { pk_restore_all(); page = 0; return; }   /* (back on the one it opened on: as it was, knobs and all) */
        if (ty == slot_of(pk_t, pk_kind, pk_idx)->type) return;
        pk_tried = 1u;
        r = slot_type(pk_t, pk_kind, pk_idx, ty);
        if (r < 0) { cat(num(cat(b, "THE LANES' "), NKIT, 0), " MODULES ARE ALL IN USE"); toast(b); }
        else if (r > 0) toast("ALL TWELVE NOTES: THE TRACK'S KEY IS FREE");
        page = 0;
        return;
    }
    case PK_LFO: if (mods[pk_t].type != LFO_ORDER[i % M_NTYPES]) { mod_type(pk_t, LFO_ORDER[i % M_NTYPES]); pk_tried = 1u; } page = 1; return;
#ifdef RECESS
    case PK_STYLE: GEN_ST = (uint8_t)STYLE_ORDER[i % NSTYLE]; return;
    default: { uint8_t *snd = pk_snd(); mach_preset(snd, mach_preset_at(i)); drum_ctx(snd[D_DRUM]); pk_tried = 1u; break; }
#else
    case PK_STYLE: gen.style = STYLE_ORDER[i % NSTYLE]; return;
    default: {
        uint8_t *snd = pk_snd();
        uint32_t np = sound_npresets(), mi[NMINE], nm = pk_mine(mi), nk = kit_count();
        pk_tried = 1u;
        if (pk_src == PS_KITS) {
            if (i < nk) kit_load(sel, i); else kit_park();
        } else if (pk_src == PS_SYNTH) {
            sound_preset(snd, sound_order(pk_synth_at(i)));
            voice_lane_off(lane % NLANE);
            seq_preview();
        } else if (i >= np + nm) {                      /* a kit: the drum machine comes to this track */
            kit_load(sel, i - np - nm);
            choose_lane(lane);
        } else if (i >= np) {
            if (mine_load(mi[i - np], snd) == 0) {
                if (mine_other(mi[i - np], other_snd[sel % NTRACK], &other_how[sel % NTRACK]) != 0) other_how[sel % NTRACK] = OH_NONE;
            } else toast("COULD NOT READ IT");
        } else sound_preset(snd, sound_order(i));
        break;
    }
#endif
    }
    {
        uint32_t n;
        env_page(&n);
        if (page >= n) page = 0;
    }
}

/* ---- FAVOURITES: SAVE stars the highlighted one (again: not); the starred come first, in their own group, after EMPTY
 * or OFF; kept on the FM-1 (its settings record, with the skin), for every set ---- */
#ifdef RECESS
enum { FB_RH = 0, FB_PI = FB_RH + 64, FB_FX = FB_PI + 48, FB_LFO = FB_FX + 48, FB_MACH = FB_LFO + 24, FB_STYLE = FB_MACH + 128,
       FB_BRK = FB_STYLE + 8, FB_WORD = FB_BRK + 64, FB_MOOD = FB_WORD + 40, FB_SKEY = FB_MOOD + 24, FB_SKIN = FB_SKEY + 8,
       FB_N = FB_SKIN + 64 };
#define FAV_OLD2 57u                                    /* (OSK2's: as it was before your modules) */
#else
enum { FB_RH = 0, FB_PI = FB_RH + 64, FB_FX = FB_PI + 48, FB_LFO = FB_FX + 48, FB_SND = FB_LFO + 24, FB_MINE = FB_SND + 80,
       FB_KIT = FB_MINE + 48, FB_STYLE = FB_KIT + 16, FB_BRK = FB_STYLE + 16, FB_TUNE = FB_BRK + 64, FB_WORD = FB_TUNE + 40,
       FB_MOOD = FB_WORD + 40, FB_SKEY = FB_MOOD + 24, FB_OWNM = FB_SKEY + 8, FB_OWNC = FB_OWNM + 16,
       FB_SKIN = FB_OWNC + 8, FB_SND2 = FB_SKIN + 64, FB_N = FB_SND2 + 128 };   /* (SND2: the factory's 81st sound on) */
#define FAV_OLD2 65u                                    /* (OSK2's: as it was before your modules; new ones only after it) */
_Static_assert(NPRESET_MAX <= 80u + 128u && NMINE <= 48u && GS_N <= 16u && NTUNE <= 40u, "FAVOURITES: a list outgrew its room");
#endif
_Static_assert(NSKIN <= 64u && R_NTYPES <= 64 && P_NTYPES <= 48 && F_NTYPES <= 48 && M_NTYPES <= 24 && NBREAK <= 64u && NMORSE <= 40u && NSCALE <= 24u,
               "FAVOURITES: a list outgrew its room");
#define FAV_BYTES ((FB_N + 7) / 8)
static uint8_t pk_favs[FAV_BYTES];                      /* (a bit each; prefs_put keeps them) */
static uint8_t pk_fl[256], pk_nf, pk_lead;              /* the starred, in the list's order; EMPTY or OFF first (1) */
static void prefs_put(void);                            /* (oss_ui.c: the FM-1's settings record) */
static int32_t u_fav_bit(uint32_t i)                    /* item i's star (-1: none to be had) */
{
    uint32_t v, lim = 256u;
    int32_t b = -1;
    switch (pk_on) {
    case PK_MODULE:
        if (!i) return -1;
#ifndef RECESS
        if (i >= npick(pk_kind) + pk_ny) { v = pk_yc[(i - npick(pk_kind) - pk_ny) % NOWNC]; return FB_OWNC + (int32_t)v; }
        if (i >= npick(pk_kind)) { v = pk_ym[(i - npick(pk_kind)) % NOWNM]; return FB_OWNM + (int32_t)v; }
#endif
        v = mod_at(pk_kind, i); b = (int32_t)(pk_kind == KIND_RH ? FB_RH : pk_kind == KIND_PI ? FB_PI : FB_FX) + (int32_t)v;
        lim = pk_kind == KIND_RH ? 64u : 48u;
        break;
    case PK_LFO: v = LFO_ORDER[i % M_NTYPES]; if (v == M_OFF) return -1; b = FB_LFO + (int32_t)v; lim = 24u; break;
    case PK_STYLE: v = STYLE_ORDER[i % NSTYLE]; b = FB_STYLE + (int32_t)v; lim = NSTYLE > 8u ? 16u : 8u; break;
    case PK_SKIN: v = SKIN_ORDER[i % NSKIN]; b = FB_SKIN + (int32_t)v; lim = 64u; break;
    case PK_VALUE: {
        v = vl_order()[i % vl_n()];
        switch (vl_lib) {
        case LIB_BREAK: b = FB_BRK + (int32_t)v; lim = 64u; break;
#ifndef RECESS
        case LIB_TUNE: b = FB_TUNE + (int32_t)v; lim = 40u; break;
        case LIB_MOOD: b = FB_MOOD + (int32_t)v; lim = 24u; break;
        case LIB_WSCALE:                                /* (THE KEY's and the moods' shared with SCALE's) */
            if (!v) { b = FB_SKEY; lim = 8u; } else { v--; b = FB_MOOD + (int32_t)v; lim = 24u; }
            break;
#endif
        case LIB_WORD: b = FB_WORD + (int32_t)v; lim = 40u; break;
        default:                                        /* (SCALE's: the moods shared with the KEY's; THE KEY, THE CHORD) */
            if (v == SC_THEKEY || v == SC_THECHORD) { b = FB_SKEY + (int32_t)(v - SC_THEKEY); lim = 8u; }
            else { v = v < SC_THEKEY ? v : v - 2u; b = FB_MOOD + (int32_t)v; lim = 24u; }
            break;
        }
        break;
    }
    default: {
#ifdef RECESS
        v = mach_preset_at(i); b = FB_MACH + (int32_t)v; lim = 128u;
#else
        uint32_t np = sound_npresets(), mi[NMINE], nm = pk_mine(mi);
        if (pk_src == PS_KITS) { if (i >= kit_count()) return -1; v = i; b = FB_KIT + (int32_t)v; lim = 16u; }
        else if (pk_src == PS_SYNTH) { v = sound_order(pk_synth_at(i)); b = v < 80u ? FB_SND + (int32_t)v : FB_SND2 + (int32_t)(v - 80u); lim = 208u; }
        else if (i < np) { v = sound_order(i); b = v < 80u ? FB_SND + (int32_t)v : FB_SND2 + (int32_t)(v - 80u); lim = 208u; }
        else if (i < np + nm) { v = mi[i - np]; b = FB_MINE + (int32_t)v; lim = 48u; }
        else { v = i - np - nm; b = FB_KIT + (int32_t)v; lim = 16u; }
#endif
        break;
    }
    }
    return v < lim ? b : -1;
}
static uint32_t u_starred(uint32_t i) { int32_t b = u_fav_bit(i); return b >= 0 && (pk_favs[b >> 3] >> (b & 7) & 1u); }
static void pk_refav(void)                              /* the starred, again */
{
    uint32_t i, n = u_n();
    pk_lead = pk_on == PK_MODULE || pk_on == PK_LFO;
    for (i = pk_nf = 0; i < n && pk_nf < 255u; i++) if (u_starred(i)) pk_fl[pk_nf++] = (uint8_t)i;
}
static uint32_t u_of(uint32_t p)                        /* a place as shown: its item */
{
    return p < pk_lead ? p : p < pk_lead + (uint32_t)pk_nf ? pk_fl[p - pk_lead] : p - pk_nf;
}
static uint32_t p_of(uint32_t u) { return u < pk_lead ? u : u + pk_nf; }   /* an item: its place in its own group */
static uint32_t pk_u(void) { return u_of(pk_at); }      /* the highlighted one */
static uint32_t pk_n(void) { return u_n() + pk_nf; }
static uint32_t pk_now(void) { return p_of(u_now()); }
static void pk_apply(uint32_t p) { u_apply(u_of(p)); }
static void pk_name(uint32_t p, char *b) { u_name(u_of(p), b); }
static uint32_t pk_in_favs(uint32_t p) { return p >= pk_lead && p < pk_lead + (uint32_t)pk_nf; }
static const char *pk_group(uint32_t p, uint32_t *g0, uint32_t *g1)
{
    uint32_t a, b;
    const char *nm;
    if (pk_in_favs(p)) { *g0 = pk_lead; *g1 = pk_lead + pk_nf; return "FAVOURITES"; }
    nm = u_group(u_of(p), &a, &b);
    *g0 = p_of(a); *g1 = p_of(b - 1u) + 1u;
    return nm;
}
static void pk_star(void)                               /* SAVE: the highlighted one a favourite, or no longer */
{
    uint32_t u = pk_u();
    int32_t b = u_fav_bit(u);
    char t[48], nm[24];
    if (b < 0) { toast("NOTHING TO STAR THERE"); return; }
    pk_favs[b >> 3] ^= (uint8_t)(1u << (b & 7));
    prefs_put();
    pk_refav();
    pk_at = (uint16_t)p_of(u);                          /* (still on it, in its own group) */
    pk_seen = (uint16_t)pk_now();
    u_name(u, nm);
    t[0] = 0;
    cat(cat(t, nm), u_starred(u) ? ": A FAVOURITE" : ": NO LONGER A FAVOURITE");
    toast(t);
    dirty = 1u;
}

/* ---- open, the keys, closing ---- */
static int pk_open(uint32_t what)                       /* 1: open */
{
    pk_on = (uint8_t)what; pk_tried = 0; pk_page = (uint8_t)page;
    if (what == PK_MODULE) {
        uint32_t kind, idx;
        chosen(&kind, &idx);
        pk_kind = (uint8_t)kind; pk_idx = (uint8_t)idx; pk_t = (uint8_t)ed();
        {
            uint32_t k;
            for (k = 0; k < NSLOT; k++) { pk_old.m.s[k] = *slot_of(pk_t, ck_kind(k), ck_idx(k)); pk_cpy(pk_old.m.x[k], TR(pk_t)->xtra[k], 4); }
#ifndef RECESS
            pk_chain = 0;
            for (k = pk_ny = 0; k < NOWNM; k++) if (own_mod_kind(k) == kind + 1u) pk_ym[pk_ny++] = (uint8_t)k;
            pk_nc = 0;
            if (sec == S_CHAIN) for (k = 0; k < NOWNC; k++) if (own_chain_used(k)) pk_yc[pk_nc++] = (uint8_t)k;
#endif
        }
        pk_old.m.lock = pk_t < NTRACK ? trk_lock[pk_t] : 0u;
    }
    if (what == PK_LFO) { pk_t = (uint8_t)(mod_sel % NMOD); pk_old.l = mods[pk_t]; }
    if (what == PK_SOUND) {
#ifdef RECESS
        pk_src = PS_MACH;
#else
        pk_src = on_kit() ? (LANE_SYNTH(lane) ? PS_SYNTH : PS_KITS) : PS_TRACK;
        pk_t = (uint8_t)(sel % NTRACK);
        pk_cpy(pk_old.s.other, other_snd[pk_t], NS); pk_old.s.how = other_how[pk_t];
        pk_old.s.spare0 = set.spare[0]; pk_old.s.spare1 = set.spare[1]; pk_old.s.lane = (uint8_t)lane;
        { uint32_t l; for (l = 0; l < NLANE; l++) pk_cpy(pk_old.s.lanes[l], lanes[l].snd, NS); }
#endif
        pk_cpy(pk_old.s.snd, pk_snd(), NS);
    }
    if (what == PK_VALUE) pk_old.v = vl_get();
    if (what == PK_SKIN) pk_old.v = skin;
    pk_refav();
    if (!pk_n()) { pk_on = 0; return 0; }
    pk_at = pk_seen = (uint16_t)pk_now();
    pk_was = (uint16_t)u_now();
    dirty = 1u;
    return 1;
}
static void pk_go(uint32_t i);
static void pk_keep(void)                               /* kept: closed; a module's visit, one undo (SEL + OCT+: as before it) */
{
    if (pk_pend) pk_go(pk_at);                          /* (kept before it rested: the highlighted one) */
    if (pk_on == PK_MODULE && pk_tried) {
        uint32_t k, pass;
        for (pass = 0; pass < 2u; pass++) {             /* (swapped: the track as it was, kept for the undo; swapped back) */
            for (k = 0; k < NSLOT; k++) {
                slot_t *sl = slot_of(pk_t, ck_kind(k), ck_idx(k)), now = *sl;
                uint8_t *x = TR(pk_t)->xtra[k], nx[4];
                pk_cpy(nx, x, 4);
                slot_put(sl, &pk_old.m.s[k]); pk_cpy(x, pk_old.m.x[k], 4);
                pk_old.m.s[k] = now; pk_cpy(pk_old.m.x[k], nx, 4);
            }
            if (!pass) seq_keep(pk_t);
        }
    }
    if (pk_on == PK_SKIN && pk_tried) ui_skin_set(skin, pulse);   /* (kept: to the FM-1) */
#ifndef RECESS
    if (pk_on == PK_SOUND && pk_src == PS_TRACK && pk_tried && pk_t != kit_track()
        && tracks[pk_t].snd[S_PRESET] != pk_old.s.snd[S_PRESET]) {   /* a track's sound picked: yours (ENDLESS keeps it); SONG
                                                         * ON, into every scene that had the old one (B's other stays) */
        gen_mine |= (uint8_t)(1u << pk_t);
        if (set.song_on) scene_sound(pk_t, pk_old.s.snd[S_PRESET]);
    }
#endif
    pk_on = 0; dirty = 1u;
}
static void pk_back(void)                               /* not kept: what was in place, as it was; closed */
{
    char b[40];
    b[0] = 0;
    pk_pend = 0;
    if (pk_tried && pk_on == PK_SKIN) { skin = (uint8_t)pk_old.v; cat(cat(b, SKINS[skin % NSKIN].name), " AS IT WAS"); }
    else if (pk_tried && pk_on == PK_VALUE) { vl_set(pk_old.v); cat(cat(b, vl_name(vl_pos((uint32_t)pk_old.v))), " AS IT WAS"); }
    else if (pk_tried) switch (pk_on) {
    case PK_MODULE: {
        const slot_t *o = &pk_old.m.s[slot_index(pk_kind, pk_idx)];
        pk_restore_all();
        if (pk_chain) cat(b, "THE CHAIN AS IT WAS");
        else cat(cat(b, o->type ? slot_info(pk_kind, o->type)->name : "EMPTY"), " AS IT WAS");
#ifndef RECESS
        pk_chain = 0;
#endif
        break;
    }
    case PK_LFO:
        if (mods[pk_t].type != pk_old.l.type) mod_type(pk_t, pk_old.l.type);
        mods[pk_t] = pk_old.l;
        cat(cat(b, MOD_INFO[pk_old.l.type < M_NTYPES ? pk_old.l.type : 0].name), " AS IT WAS");
        break;
    case PK_SOUND: {
        uint8_t *snd = pk_snd();
#ifdef RECESS
        pk_cpy(snd, pk_old.s.snd, NS);
        drum_ctx(snd[D_DRUM]);
        cat(b, "THE SOUND AS IT WAS");
#else
        uint32_t l;
        if (pk_src == PS_SYNTH) { pk_cpy(snd, pk_old.s.snd, NS); voice_lane_off(lane % NLANE); cat(b, "THE SOUND AS IT WAS"); }
        else {                                          /* (a track's sound, or a set of 8 tried: the drum machine too) */
            uint32_t kits = set.spare[0] != pk_old.s.spare0 || set.spare[1] != pk_old.s.spare1;
            for (l = 0; l < NLANE; l++) pk_cpy(lanes[l].snd, pk_old.s.lanes[l], NS);
            set.spare[1] = pk_old.s.spare1; set.spare[0] = pk_old.s.spare0;
            if (pk_src == PS_TRACK) {
                pk_cpy(tracks[pk_t].snd, pk_old.s.snd, NS);
                pk_cpy(other_snd[pk_t], pk_old.s.other, NS); other_how[pk_t] = pk_old.s.how;
            }
            choose_lane(pk_old.s.lane);
            cat(b, pk_src == PS_KITS ? "THE LANES AS THEY WERE" : kits ? "THE TRACK AS IT WAS" : "THE SOUND AS IT WAS");
        }
        seq_preview();
#endif
        break;
    }
    default: break;
    }
    page = pk_page;
    pk_on = 0; dirty = 1u;
    if (b[0]) toast(b);
}
static void pk_go(uint32_t i)
{
    uint32_t n = pk_n();
    pk_pend = 0;
    if (!n) return;
    pk_at = (uint16_t)(i < n ? i : n - 1u);
    pk_apply(pk_at);
    pk_seen = (uint16_t)pk_now();
    dirty = 1u;
}
static void pk_turn(int32_t arg)                        /* PRESETS: a click a step, however quick, on into the next group;
                                                         * tried once it rests (the style: chosen at once) */
{
    uint32_t n = pk_n(), at, was = pk_now();
    if (!pk_pend && was != pk_seen) pk_at = pk_seen = (uint16_t)was;   /* (changed elsewhere meanwhile) */
    at = (uint32_t)clampi((int32_t)pk_at + arg, 0, (int32_t)n - 1);
    if (at == pk_at) return;
    if (pk_on == PK_STYLE) { pk_go(at); return; }
    pk_at = (uint16_t)at; pk_pend = 1u; pk_ms = H->ms();
    dirty = 1u;
}
static void pick_tick(uint32_t now)                     /* (ui_draw) PRESETS at rest: the highlighted one tried */
{
    if (pk_on && pk_pend && now - pk_ms >= PK_SETTLE) pk_go(pk_at);
}
static void pk_start(uint32_t what, int32_t arg)        /* PRESETS turned: the list opens where you are (a bump: nothing changes) */
{
    (void)arg;
    pk_open(what);
}
static uint32_t pk_first_real(void)                     /* the first group a black key reaches (EMPTY, OFF, ANY: not one) */
{
    uint32_t g0, g1;
    pk_group(0, &g0, &g1);
    return (pk_on == PK_MODULE || pk_on == PK_LFO) && g1 == 1u ? 1u : 0u;
}
static int pk_group_start(uint32_t g, uint32_t *start)  /* real group g's first item (0: there's no such) */
{
    uint32_t at = pk_first_real(), k = 0, n = pk_n(), g0, g1;
    while (at < n) {
        pk_group(at, &g0, &g1);
        if (k == g) { *start = g0; return 1; }
        k++; at = g1;
    }
    return 0;
}
static int pick_event(uint32_t kind, uint32_t id, int32_t arg)   /* (after HELP, before the rest) 1: PICK took it */
{
    if (kind == HB_EV_KEY_UP && id < 27u && pk_keys >> id & 1u) { pk_keys &= ~(1u << id); return 1; }   /* (even closed by it) */
    if (kind == HB_EV_BTN_UP && pk_eat && id + 1u == pk_eat) { pk_eat = 0; return 1; }
    if (!pk_on) return 0;
    if (kind == HB_EV_ENC && ((id == HB_ENC_PRESETS && !sel_held) || (pk_on == PK_VALUE && id == vl_enc))) { pk_turn(arg); return 1; }   /* (a knob's list: that knob too) */   /* (SEL + PRESETS: closed, and its own) */
    if (kind == HB_EV_KEY_DOWN && id < 27u) {
        uint32_t g0, g1, st;
        pk_keys |= 1u << id;
        if (BLACK_OF[id] >= 0) { if (pk_group_start((uint32_t)BLACK_OF[id], &st)) pk_go(st); return 1; }
        if (WHITE_OF[id] >= 0) {
            uint32_t w = (uint32_t)WHITE_OF[id];
            pk_group(pk_at, &g0, &g1);
            if (g1 - g0 == 1u && g0 == 0u && pk_first_real()) pk_group(1u, &g0, &g1);   /* (on EMPTY: the first group's) */
            if (g0 + w >= g1) return 1;
            if (g0 + w == pk_at) { pk_keep(); return 1; }   /* (the same again: kept) */
            pk_go(g0 + w);
        }
        return 1;
    }
    if (kind == HB_EV_BTN_DOWN) {
        if (id == HB_BTN_PLAY || id == HB_BTN_REC || id == HB_BTN_SEL) return 0;   /* (as ever, the list stays) */
        if (id == HB_BTN_SAVE) { pk_star(); pk_eat = (uint8_t)(id + 1u); return 1; }   /* (SAVE: a favourite; the list stays) */
        if (id == HB_BTN_EDIT || pk_on == PK_STYLE) pk_keep(); else pk_back();   /* (EDIT keeps; the rest put it back) */
        if (id != HB_BTN_EDIT && id != HB_BTN_HOME) return 0;   /* (the rest go on as themselves) */
        pk_eat = (uint8_t)(id + 1u);                    /* (EDIT, HOME: just that) */
        return 1;
    }
    if (kind == HB_EV_ENC) { if (pk_on == PK_STYLE) pk_keep(); else pk_back(); return 0; }   /* (a knob: put back, and it turns the old one) */
    return 0;
}

/* ---- the screen ---- */
static void pk_pic(int32_t x, int32_t y, int32_t w, int32_t h)   /* what's in place, as it plays */
{
    if (pk_on == PK_VALUE) { vl_pic(x, y, w, h); return; }
    if (pk_on == PK_SKIN) { skin_swatch(x + w / 2 - 60, y + 2, 120, h - 4, SKIN_ORDER[pk_u() % NSKIN]); return; }   /* (the highlighted one) */
    switch (pk_on) {
    case PK_MODULE:
        if (slot_of(ed(), pk_kind, pk_idx)->type) pic_slot(ed(), pk_kind, pk_idx, x, y, w, h);
        else say(x + w / 2 - 36, y + h / 2 - 4, "NOTHING HERE", C1);
        break;
    case PK_LFO:
        box(x, y + h / 2, w, 1, C2);
        trace(mod_sel % NMOD, x, y + 2, w, h - 4, C0);
        break;
    case PK_STYLE: {
#ifdef RECESS
        say(x + 4, y + h / 2 - 4, "THE PATTERN PLAYING: ITS 16 LANES ANEW", C1);
#else
        uint32_t t, st = STYLE_ORDER[pk_u() % NSTYLE], p;
        for (t = 0; t < 8u; t++) {                      /* the part each track gets (-: none) */
            char b[16];
            int32_t bx = x + 2 + (int32_t)(t % 4u) * 58, by = y + 6 + (int32_t)(t / 4u) * 20;
            b[0] = (char)('1' + t); b[1] = 0;
            frame(bx, by, 54, 16, C2);
            say(bx + 3, by + 4, b, C2);
            say(bx + 12, by + 4, st == GS_RANDOM ? "?" : (p = gen_style_part(st, t)) < PART_N ? PART_NAME[p] : "-", C0);
        }
#endif
        break;
    }
    default: {                                          /* a sound: its envelope's shape */
        const uint8_t *snd = pk_snd();
        uint32_t e = snd[S_ENGINE] % E_N, aa, ad, as, ar, i;
        int32_t ys[232], n = 0, bot = y + h - 3, top = y + 4, wa, wd, wr, ws, sy;
        aa = e == E_FM ? snd[F_AA] : snd[A_AA]; ad = e == E_FM ? snd[F_AD] : snd[A_AD]; as = e == E_FM ? snd[F_AS] : snd[A_AS]; ar = e == E_FM ? snd[F_AR] : snd[A_AR];
        if (e == E_DRUMS || e == E_CHIP || (e == E_WEST && snd[WC_MODE] % WM_N == WM_PING)) {
            aa = 0; ad = e == E_DRUMS ? snd[D_DECAY] : e == E_WEST ? snd[WC_DECAY] : 60u; as = 0; ar = 0;
        }
        if (w > 232) w = 232;
        wa = 2 + (int32_t)aa * (w / 4) / 127; wd = 2 + (int32_t)ad * (w / 4) / 127; wr = 2 + (int32_t)ar * (w / 4) / 127;
        ws = w - wa - wd - wr; sy = bot - (int32_t)as * (bot - top) / 127;
        for (i = 0; i < (uint32_t)wa; i++) ys[n++] = bot - (bot - top) * (int32_t)i / wa;
        for (i = 0; i < (uint32_t)wd; i++) ys[n++] = top + (sy - top) * (int32_t)i / wd;
        for (i = 0; i < (uint32_t)ws && n < 232; i++) ys[n++] = sy;
        for (i = 0; i < (uint32_t)wr && n < 232; i++) ys[n++] = sy + (bot - sy) * (int32_t)i / wr;
        polyline(x, ys, (uint32_t)n, C0);
        box(x, bot + 1, w, 1, C2);
        break;
    }
    }
}
static const char *pk_words(char *b, uint32_t cap)      /* what's in place, in words (b: cap bytes) */
{
    (void)cap;                                          /* (RECESS: no YOURS) */
    if (pk_on == PK_VALUE) return vl_words(pk_u(), b);
    if (pk_on == PK_SKIN) return SKIN_TEXT[SKIN_ORDER[pk_u() % NSKIN]];
    switch (pk_on) {
    case PK_MODULE: {
#ifndef RECESS
        uint32_t np = npick(pk_kind), u = pk_u();
        if (u >= np + pk_ny) { cat(chain_line(pk_yc[(u - np - pk_ny) % NOWNC], cat(b, "YOUR CHAIN, THE WHOLE TRACK'S MODULES: ")), "."); return b; }
        if (u >= np) { catn(cat(b, "YOURS, ITS KNOBS AS KEPT. "), slot_info(pk_kind, own_mod_type(pk_ym[(u - np) % NOWNM]))->about, b + cap - 1u); return b; }
#endif
        return pk_u() ? slot_info(pk_kind, mod_at(pk_kind, pk_u()))->about : "NOTHING IN THIS SLOT: IT PASSES THE NOTES ON AS THEY ARE.";
    }
    case PK_LFO: return MOD_INFO[LFO_ORDER[pk_u() % M_NTYPES]].about;
    case PK_STYLE:
#ifdef RECESS
        return STYLE_TEXT[pk_u() % NSTYLE];
#else
        return STYLE_TEXT[STYLE_ORDER[pk_u() % NSTYLE]];
#endif
    default:
#ifndef RECESS
        if (pk_src == PS_KITS || (pk_src == PS_TRACK && pk_u() >= sound_npresets() + pk_mine((uint32_t[NMINE]){0})))
            return pk_src == PS_KITS && pk_u() >= kit_count() ? "NO LANES: THE TRACK PLAYS ITS OWN SOUND AGAIN."
                                                              : "A SET OF 8 DRUMS AND SOUNDS: THE LANES TRACK (THE DRUM MACHINE) ON THIS TRACK.";
#endif
        return sound_line(pk_snd(), b);
    }
}
static void paint_pick(void)
{
    static const char *const WHAT[7] = {"", "", "LFO ", "SOUND", "GENERATE: STYLE", "", "SKIN"};
    char t[48], b[48], words[PK_WORDS];
    uint32_t n = pk_n(), i, g0, g1, ng = 0, gsel = 0, at, top, rows = 0;
    const char *gn[16];
    uint32_t gs[16];
    box(0, 0, 240, 240, C3);
    t[0] = 0;
    if (pk_on == PK_MODULE) num(cat(cat(cat(t, "PICK > "), KIND_LABEL[pk_kind]), " "), pk_idx + 1u, 0);
    else if (pk_on == PK_LFO) num(cat(t, "PICK > LFO "), mod_sel % NMOD + 1u, 0);
    else if (pk_on == PK_VALUE) vl_title(cat(t, "PICK > "));
#ifndef RECESS
    else if (pk_on == PK_SOUND && pk_src == PS_TRACK) num(cat(t, "PICK > SOUND, TRACK "), pk_t + 1u, 0);
#endif
    else cat(cat(t, "PICK > "), WHAT[pk_on]);
    header(t);
    for (at = 0; at < n && ng < 16u; at = g1) {         /* the groups */
        gn[ng] = pk_group(at, &g0, &g1);
        gs[ng] = g0;
        if (pk_at >= g0 && pk_at < g1) gsel = ng;
        if (g1 <= at) break;
        ng++;
    }
    top = gsel >= 8u ? gsel - 7u : 0u;
    for (i = top; i < ng && i < top + 8u; i++) {
        int32_t y = 15 + (int32_t)(i - top) * 12;
        pk_group(gs[i], &g0, &g1);
        b[0] = 0; num(b, g1 - g0, 0);
        if (i == gsel) { box(2, y - 2, 80, 11, C1); say(5, y, gn[i], C3); say_r(80, y, b, C3); }
        else { say(5, y, gn[i], C1); say_r(80, y, b, C2); }
    }
    box(85, 13, 1, 98, C2);
    pk_group(pk_at, &g0, &g1);
    at = pk_at - g0;
    top = at >= 8u ? at - 7u : 0u;
    for (i = g0 + top; i < g1 && rows < 8u; i++, rows++) {   /* the group's own, a white key each */
        int32_t y = 15 + (int32_t)rows * 12;
        char nm[24];
        pk_name(i, nm);
        if (!pk_in_favs(i) && u_starred(u_of(i))) {     /* (a favourite, in its own group too: *) */
            uint32_t q;
            for (q = 0; nm[q]; q++) {}
            for (; q + 1u > 0u && q < 22u; q--) nm[q + 1u] = nm[q];
            nm[0] = '*';
        }
        b[0] = 0;
        if (i - g0 < 16u) num(b, i - g0 + 1u, 0);
        if (i == pk_at) {
            const char *tag = pk_on == PK_STYLE ? "CHOSEN" : u_of(i) != pk_was && pk_tried ? "TRYING" : "ON";
            box(89, y - 2, 149, 11, C0);
            say_r(103, y, b, C2); say(109, y, nm, C3);
            if (!pk_pend && 109 + width(nm) + 6 <= 236 - width(tag)) say_r(236, y, tag, C2);   /* (where the name leaves room) */
        } else {
            say_r(103, y, b, C2); say(109, y, nm, C0);
            if (u_of(i) == pk_was && !pk_in_favs(i) && pk_tried && pk_on != PK_STYLE && pk_on != PK_SOUND && 109 + width(nm) + 6 <= 236 - width("WAS"))
                say_r(236, y, "WAS", C2);               /* (what HOME puts back) */
        }
    }
    if (top) say_r(236, 15, "MORE", C2);
    if (g1 - g0 > top + 8u && at - top != 7u) say_r(236, 99, "MORE", C2);   /* (the chosen one there says ON) */
    box(0, 113, 240, 1, C1);
    pk_pic(4, 117, 232, 46);
    box(0, 166, 240, 1, C2);
    {
        txr_t r = tx_of(pk_words(words, sizeof words));
        uint32_t lines = 0, cut;
        int32_t y = 170;
        while (tx_peek(r) && lines < 6u) {              /* (six lines; SEL + GLO: all of it) */
            char line[44];
            r = tx_line(r, line, 38u);
            for (cut = 0; line[cut]; cut++) {}
            if (lines == 5u && tx_peek(r)) { while (cut > 34u) cut--; line[cut] = 0; cat(line + cut, "..."); }
            say(4, y, line, C0);
            y += 10; lines++;
        }
    }
    box(0, 229, 240, 11, C0);
    say(4, 231, pk_on == PK_STYLE ? "PRESETS OR A KEY: CHOOSE  SEL: BUILD" : "PRESETS: TRY  EDIT: KEEP  HOME: BACK", C3);
}

static uint32_t pick_help(const char **seg, char *kb, uint32_t cap, char *title)   /* HELP over PICK: the highlighted one in full */
{
    uint32_t n = 0;
    char nm[24];
    if (!pk_on) return 0;
    pk_name(pk_at, nm);
    cat(cat(title, "PICK > "), nm);
    seg[n++] = pk_words(kb, cap);                       /* (a sound's line is written in kb: no knobs then) */
    {
        uint32_t u = pk_u();
        const mod_info_t *mi = pk_on == PK_MODULE && u ? slot_info(pk_kind, mod_at(pk_kind, u))
                             : pk_on == PK_LFO && u ? &MOD_INFO[LFO_ORDER[u % M_NTYPES]] : 0;
        if (mi && mi->np) { help_knobs(mi, kb, cap); seg[n++] = kb; }
    }
    seg[n++] = HELP_PICK;
    return n;
}

static int pick_knob(uint32_t k)                        /* (knob) a knob with a long list: its first turn opens PICK on it; 1: opened */
{
    uint32_t lib = LIB_NONE;
    if (sel_held || lfo_held || pk_on) return 0;        /* (SEL + the knob: ten at a time, no list) */
#ifndef RECESS
    if (sec == S_GLO && page == GP_KEY && k == 1u) lib = LIB_MOOD;
    else if (sec == S_SEQ && !on_kit() && page == SP_WNOTES && k == 0u) { lib = LIB_WSCALE; vl_t = (uint8_t)ed(); }   /* (WRITE's SCALE) */
    else
#endif
    if (sec == S_EDIT || sec == S_FX || sec == S_CHAIN) {
        uint32_t kind, idx, what = PG_KNOBS, kp = 0, i;
        slot_t *s;
        if (keystage()) return 0;
        chosen(&kind, &idx);
        s = slot_of(ed(), kind, idx);
        if (sec != S_CHAIN) slot_pages(page, &what, &kp);
        i = kp * 4u + k;
        if (what != PG_KNOBS || !s->type || i >= slot_info(kind, s->type)->np) return 0;
        lib = knob_lib(slot_info(kind, s->type)->p[i].list);
        vl_kind = (uint8_t)kind; vl_idx = (uint8_t)idx; vl_t = (uint8_t)ed(); vl_param = (uint8_t)i;
    }
    if (!lib) return 0;
    vl_lib = (uint8_t)lib; vl_enc = (uint8_t)(HB_ENC_KNOB1 + k);
    return pk_open(PK_VALUE);
}

#ifdef OSS_TEST
/* (tests: every packed text as read back, and its lines at 38 letters; tests/run_host.sh compares them, packed and not) */
static void tx_out(void (*out)(const char *), const char *s)
{
    static char b[4096];
    char *e;
    txr_t r;
    if (!s) return;
    e = cat(b, s); r = tx_of(s);
    while (tx_peek(r) && e < b + sizeof b - 48u) { *e++ = '|'; r = tx_line(r, e, 38u); while (*e) e++; }
    out(b);
}
void tx_dump(void (*out)(const char *));
void tx_dump(void (*out)(const char *))
{
    uint32_t i, k, n;
    for (i = 0; i < HP_N; i++) tx_out(out, HELP_HOME[i]);
    for (i = 0; i < KP_N; i++) tx_out(out, HELP_KIT[i]);
    for (i = 0; i < SP_N; i++) tx_out(out, HELP_SEQ[i]);
    for (i = 0; i < GP_N; i++) tx_out(out, HELP_GLO[i]);
    tx_out(out, HELP_CHAIN); tx_out(out, HELP_MOD_RH); tx_out(out, HELP_MOD_PI); tx_out(out, HELP_MOD_FX); tx_out(out, HELP_KEY);
    tx_out(out, HELP_ROSTER); tx_out(out, HELP_MODTOR); tx_out(out, HELP_ENV); tx_out(out, HELP_PICK); tx_out(out, HELP_TAIL);
    for (k = 0; k < 3u; k++) for (i = 0; i < ntypes(k); i++) tx_out(out, slot_info(k, i)->about);
    for (i = 0; i < M_NTYPES; i++) tx_out(out, MOD_INFO[i].about);
    for (k = 0; k <= E_N; k++) {
        const spage_t *pg = k < E_N ? sound_pages(k, &n) : lane_pages(&n);
        for (i = 0; i < n; i++) if (pg[i].about) tx_out(out, pg[i].about);
    }
    for (i = 0; i < NSTYLE; i++) tx_out(out, STYLE_TEXT[i]);
    for (i = 0; i < NSKIN; i++) tx_out(out, SKIN_TEXT[i]);
}
#endif
