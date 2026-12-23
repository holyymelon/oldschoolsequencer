/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's scenes, the song and CAPTURE (main loop).
 *
 * A scene is a snapshot of every track's module knobs, its sound and whether it is muted. HOME > SCENES: SEL and a
 * black key keep the set as it is now in that scene; a black key brings it back; the crossfader (FADE) goes from
 * scene A to scene B, every knob in between (a choice, such as a mode, changes halfway). The crossfader writes the
 * knobs: what it leaves is the set, to edit on from there.
 *
 * The song: up to 16 entries, each a scene for so many bars and an ENDING (how it goes into the next: a fill, a riser,
 * a fade...); while it is on and playing, each entry's scene comes in for its first bar, and after the last (or an END)
 * it starts again. With the song on, what you turn is kept in the scene you hear (scene_stick). */
#include "oss_eng.h"

scene_t scenes[NSCENE];
uint8_t scene_lock[NSCENE][NTRACK];                     /* each track's KEY, in each scene */
kscene_t kscenes[NSCENE];                               /* the drum machine's: its lanes' mutes and sounds, its pool's knobs */
char oracle_said[96];
volatile uint32_t oracle_n;
static uint32_t oracle_bar = 0xFFFFFFFFu;
song_t song[NSONG];
uint8_t song_end[NSONG];                                /* how each entry ends (SE_*) */
uint8_t song_at, scene_named;                           /* (scene_named: the scenes GENERATE wrote, a bit each, named INTRO, A,
                                                         * B, BREAK; one kept by hand: its number again) */
static uint32_t song_bar, last_bar = 0xFFFFFFFFu, was_running;

static slot_t *slot_n(uint32_t t, uint32_t i)           /* slots in order: rhythm, pitch, FX */
{
    return i < NRH ? &tracks[t].rh[i] : i < NRH + NPI ? &tracks[t].pi[i - NRH] : &tracks[t].fx[i - NRH - NPI];
}
static uint32_t kind_n(uint32_t i) { return i < NRH ? KIND_RH : i < NRH + NPI ? KIND_PI : KIND_FX; }

static int is_choice(uint32_t kind, const slot_t *s, uint32_t k)   /* a knob that chooses (it jumps, halfway) */
{
    const mod_info_t *mi = slot_info(kind, s->type);
    uint32_t f = k < mi->np ? KI_FMT(&mi->p[k]) : F_NUM;
    return f == F_LIST || f == F_OFFON || f == F_PMODE || f == F_TRACKN || f == F_ROOT || f == F_SCALE_N || f == F_MODSRC ||
           f == F_CCSRC || f == F_CHAN;
}

uint8_t *scene_knobs(uint32_t sc, uint32_t t, uint32_t si)
{
    static uint8_t none[8];
    sc %= NSCENE; si %= NSLOT;
    if (t < NTRACK) return scenes[sc].p[t][si];
    if (t < NSEQ && lane_slot[t - NTRACK][si] >= 1u && lane_slot[t - NTRACK][si] <= NKIT) return kscenes[sc].p[lane_slot[t - NTRACK][si] - 1u];
    return none;
}
uint8_t scene_live = NSCENE;                            /* the scene the set is now, as last brought back or kept (NSCENE: none) */
static uint32_t scene_ops;                              /* (counts what sets the knobs by itself: not yours to keep) */
static void take(scene_t *sc, kscene_t *ks, uint8_t *lock)   /* the set as it is now */
{
    uint32_t t, j, k;
    for (t = 0; t < NTRACK; t++) {
        sc->mute[t] = tracks[t].mute;
        for (j = 0; j < NRH + NPI + NFX; j++) for (k = 0; k < 8u; k++) sc->p[t][j][k] = slot_n(t, j)->p[k];
        for (k = 0; k < NS; k++) sc->snd[t][k] = tracks[t].snd[k];
        lock[t] = trk_lock[t];
    }
    for (t = 0; t < NLANE; t++) { ks->mute[t] = lanes[t].mute; for (k = 0; k < KSND; k++) ks->snd[t][k] = lanes[t].snd[k]; }
    for (j = 0; j < NKIT; j++) for (k = 0; k < 8u; k++) ks->p[j][k] = kit_slot[j].p[k];
}
void scene_store(uint32_t i)
{
    i %= NSCENE;
    take(&scenes[i], &kscenes[i], scene_lock[i]);
    scenes[i].used = 1u; scene_live = (uint8_t)i; scene_ops++;
}

#ifndef RECESS
/* the song on: a knob turned (a sound picked, a page rolled) is kept in the scene you hear, so it's still there when its
 * section comes round. Around each thing you do on the panel: the set before it, and what's different after, into that
 * scene. Not the mutes (they're for playing: a section brings its own back) */
static struct { scene_t s; kscene_t k; uint8_t lock[NTRACK]; } was;
static uint32_t was_ops, was_on;
void scene_before(void)
{
    was_on = set.song_on && scene_live < NSCENE && scenes[scene_live].used;
    if (!was_on) return;
    was_ops = scene_ops;
    take(&was.s, &was.k, was.lock);
}
uint32_t scene_stick(void)                              /* (not 0: something was kept; another number each time a scene comes in) */
{
    scene_t *sc = &scenes[scene_live % NSCENE];
    kscene_t *ks = &kscenes[scene_live % NSCENE];
    uint32_t t, j, k, any = 0;
    if (!was_on || !set.song_on || was_ops != scene_ops) return 0;   /* (a scene came in, a build: nothing of yours) */
#define KEEP(is, had, to) do { if ((is) != (had)) { (to) = (is); any = 1u; } } while (0)
    for (t = 0; t < NTRACK; t++) {
        for (j = 0; j < NRH + NPI + NFX; j++) for (k = 0; k < 8u; k++) KEEP(slot_n(t, j)->p[k], was.s.p[t][j][k], sc->p[t][j][k]);
        for (k = 0; k < NS; k++) KEEP(tracks[t].snd[k], was.s.snd[t][k], sc->snd[t][k]);
        KEEP(trk_lock[t], was.lock[t], scene_lock[scene_live % NSCENE][t]);
    }
    for (t = 0; t < NLANE; t++) for (k = 0; k < KSND; k++) KEEP(lanes[t].snd[k], was.k.snd[t][k], ks->snd[t][k]);
    for (j = 0; j < NKIT; j++) for (k = 0; k < 8u; k++) KEEP(kit_slot[j].p[k], was.k.p[j][k], ks->p[j][k]);
    return any ? scene_ops : 0u;
}
#endif

static void blend(const scene_t *a, const scene_t *b, uint32_t f)   /* f 0..100: a to b */
{
    uint32_t t, j, k;
    scene_live = (uint8_t)(a == b ? (uint32_t)(a - scenes) : NSCENE); scene_ops++;
    for (t = 0; t < NTRACK; t++) {
        tracks[t].mute = f <= 50u ? a->mute[t] : b->mute[t];
        trk_lock[t] = (uint8_t)(scene_lock[(f <= 50u ? a : b) - scenes][t] % KY_N);   /* (the KEY: a choice, halfway) */
        for (j = 0; j < NRH + NPI + NFX; j++) {
            slot_t *s = slot_n(t, j);
            for (k = 0; k < 8u; k++)
                s->p[k] = is_choice(kind_n(j), s, k) ? (f <= 50u ? a->p[t][j][k] : b->p[t][j][k])
                                                     : (uint8_t)((a->p[t][j][k] * (100u - f) + b->p[t][j][k] * f + 50u) / 100u);
        }
        for (k = 0; k < NS; k++)                        /* (the engine, a list: halfway) */
            tracks[t].snd[k] = k == S_ENGINE || sound_param(a->snd[t][S_ENGINE], k)->fmt == SF_LIST || sound_param(a->snd[t][S_ENGINE], k)->fmt == SF_ONOFF
                             ? (f <= 50u ? a->snd[t][k] : b->snd[t][k])
                             : (uint8_t)((a->snd[t][k] * (100u - f) + b->snd[t][k] * f + 50u) / 100u);
    }
    {                                                   /* the drum machine: its lanes, its pool's modules */
        const kscene_t *ka = &kscenes[a - scenes], *kb = &kscenes[b - scenes];
        for (t = 0; t < NLANE; t++) {
            lanes[t].mute = f <= 50u ? ka->mute[t] : kb->mute[t];
#ifndef RECESS
            {                                           /* (a lane's sound: its own engine's lists; a scene kept with another
                                                         *  engine leaves it as it is) */
                uint32_t e = lanes[t].snd[S_ENGINE] % E_N;
                if (ka->snd[t][S_ENGINE] != e || kb->snd[t][S_ENGINE] != e) continue;
                for (k = 1; k < KSND; k++)
                    lanes[t].snd[k] = k == S_PRESET || sound_param(e, k)->fmt == SF_LIST || sound_param(e, k)->fmt == SF_ONOFF
                                    ? (f <= 50u ? ka->snd[t][k] : kb->snd[t][k])
                                    : (uint8_t)((ka->snd[t][k] * (100u - f) + kb->snd[t][k] * f + 50u) / 100u);
                continue;
            }
#endif
            for (k = 1; k < KSND; k++)                  /* (the engine stays DRUMS) */
#ifdef RECESS
                lanes[t].snd[k] = k == D_DRUM || k == S_PRESET || drum_param(f <= 50u ? ka->snd[t][D_DRUM] : kb->snd[t][D_DRUM], k)->fmt == SF_LIST
                                ? (f <= 50u ? ka->snd[t][k] : kb->snd[t][k])   /* (a machine's lists by its own knobs) */
#else
                lanes[t].snd[k] = k == D_DRUM || sound_param(E_DRUMS, k)->fmt == SF_LIST ? (f <= 50u ? ka->snd[t][k] : kb->snd[t][k])
#endif
                                : (uint8_t)((ka->snd[t][k] * (100u - f) + kb->snd[t][k] * f + 50u) / 100u);
        }
        for (j = 0; j < NKIT; j++) {
            slot_t *s = &kit_slot[j];
            uint32_t kind;
            if (kit_own[j] == 0xFFu || !s->type) continue;
            kind = kind_n(kit_own[j] & 15u);
            for (k = 0; k < 8u; k++)
                s->p[k] = is_choice(kind, s, k) ? (f <= 50u ? ka->p[j][k] : kb->p[j][k])
                                                : (uint8_t)((ka->p[j][k] * (100u - f) + kb->p[j][k] * f + 50u) / 100u);
        }
    }
}

void scene_take(uint32_t t, uint32_t with_snd)                             /* (ENDLESS, the song on) a track built again: its knobs and its sound
                                                         * into every scene, its mutes as each has them; CHORDS' progression
                                                         * as each has it (B's own); the LANES', their pool's */
{
    uint32_t i, j, k;
    for (i = 0; i < NSCENE; i++) {
        if (!scenes[i].used) continue;
        if (t < NTRACK) {
            for (j = 0; j < NRH + NPI + NFX; j++)
                for (k = 0; k < 8u; k++) if (k > 1u || slot_n(t, j)->type != P_CHORDS || j < NRH || j >= NRH + NPI) scenes[i].p[t][j][k] = slot_n(t, j)->p[k];
#ifndef RECESS
            if (with_snd && !(gen_mine >> t & 1u))      /* (a sound you picked: each scene keeps its own) */
#endif
            for (k = 0; k < NS && with_snd; k++) scenes[i].snd[t][k] = tracks[t].snd[k];
        }
        if (t == kit_track()) {
            for (j = 0; j < NLANE; j++) for (k = 0; k < KSND; k++) kscenes[i].snd[j][k] = lanes[j].snd[k];
            for (j = 0; j < NKIT; j++) for (k = 0; k < 8u; k++) kscenes[i].p[j][k] = kit_slot[j].p[k];
        }
    }
}
#ifndef RECESS
void scene_sound(uint32_t t, uint32_t was)              /* (a sound picked, the song on) into every scene that had the old one */
{
    scene_t *s;
    uint32_t k;
    for (s = scenes; s < scenes + NSCENE; s++)
        if (s->used && s->snd[t][S_PRESET] == was) for (k = 0; k < NS; k++) s->snd[t][k] = tracks[t].snd[k];
}
#endif
void song_restart(void) { last_bar = 0xFFFFFFFFu; }
uint32_t song_pos(void) { return song_bar; }            /* (the SONG page's strip) the bars into the entry playing */   /* (GENERATE's song: from its first entry, at the next bar) */
void scene_recall(uint32_t i)
{
    const scene_t *sc = &scenes[i % NSCENE];
    if (!sc->used) return;
    blend(sc, sc, 0);
    seq_preview();
}

void scene_fade(void)
{
    const scene_t *a = &scenes[set.scene_a % NSCENE], *b = &scenes[set.scene_b % NSCENE];
    if (!a->used || !b->used) return;                   /* (an empty scene: nothing to fade to) */
    blend(a, b, set.fade > 100u ? 100u : set.fade);
    seq_preview();
}

/* the ORACLE: every few bars, a card: a knob nudged (GENTLE), further, or a track muted (BOLD), or an FX changed (WILD) */
static uint32_t ornd(void) { return urnd(); }
static char *put(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *putn(char *d, uint32_t v) { char t[8]; uint32_t n = 0; do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }

static void oracle_draw(void)
{
    uint32_t n = set.ntracks < 1u ? 1u : set.ntracks > NTRACK ? NTRACK : set.ntracks, t, deck = set.oracle_deck % 3u, r = ornd() % 100u, i;
    uint8_t live[NTRACK];
    char *p = put(oracle_said, "TRACK "), b[16];
    for (t = 0, i = 0; t < n; t++) if (stack_used(t, KIND_RH) && t != kit_track()) live[i++] = (uint8_t)t;   /* a track that plays */
    if (!i) return;
    t = live[ornd() % i];
    p = putn(p, t + 1u);
    if (deck >= 1u && r < 20u) {                        /* a track in or out */
        tracks[t].mute = !tracks[t].mute;
        put(p, tracks[t].mute ? " RESTS" : " PLAYS AGAIN");
    } else if (deck == 2u && r < 45u) {                 /* an FX slot: a new one */
        uint32_t k = ornd() % NFX, ty = 1u + ornd() % (F_NTYPES - 1u);
        if (ty == F_FORM || ty == F_RULES || ty == F_CCOUT || ty == F_TRADE || ty == F_BIRDS) ty = F_ECHO;
        slot_type(t, KIND_FX, k, ty);
        if (!tracks[t].fx[k].when) tracks[t].fx[k].when = W_ON;
        put(put(p, " GETS "), slot_info(KIND_FX, ty)->name);
    } else {                                            /* a knob, nudged */
        slot_t *sl[NRH + NPI + NFX];
        uint32_t kinds[NRH + NPI + NFX], m = 0, kind, k;
        const mod_info_t *mi;
        int32_t v, span, d;
        for (kind = 0; kind < 3u; kind++)
            for (i = 0; i < stack_size(kind); i++) {
                slot_t *s = slot_of(t, kind, i);
                if (s->type && slot_info(kind, s->type)->np) { sl[m] = s; kinds[m] = kind; m++; }
            }
        if (!m) { put(p, ": NOTHING TO TURN"); oracle_n = oracle_n + 1u; return; }
        i = ornd() % m;
        mi = slot_info(kinds[i], sl[i]->type);
        k = ornd() % (mi->np > 8u ? 8u : mi->np);
        v = slot_get(sl[i], kinds[i], k);
        span = KI_HI(&mi->p[k]) - mi->p[k].lo;
        d = span * (deck ? 30 : 10) / 100;
        if (d < 1) d = 1;
        slot_set(sl[i], kinds[i], k, v + (ornd() & 1u ? d : -d));
        p = put(put(put(p, ": "), mi->name), " ");
        p = put(put(p, mi->p[k].name), " ");
        p = put(put(p, fmt_value(mi, k, v, b)), " > ");
        put(p, fmt_value(mi, k, slot_get(sl[i], kinds[i], k), b));
    }
    seq_preview();
    oracle_n = oracle_n + 1u;
}

static void oracle_poll(void)
{
    static const uint8_t EVERY[5] = {0, 4, 8, 16, 32};
    uint32_t every = EVERY[set.oracle_every % 5u], bar = eng_tick / 16u;
    if (!running || !every || MV_STILL(MV_ORACLE)) { oracle_bar = 0xFFFFFFFFu; return; }
    if (oracle_bar == 0xFFFFFFFFu) { oracle_bar = bar; return; }
    if (bar != oracle_bar && bar % every == 0u) oracle_draw();
    oracle_bar = bar;
}

#ifndef RECESS
/* ---- how an entry ends (ENDING): the main loop says which and when (song_fx, song_t1: the tick the next one begins);
 * render plays it, a 16th at a time (song_tick, as each begins; song_step, on each step's notes) ---- */
static volatile uint8_t song_fx, song_rl, song_kit, song_low, song_kicks;   /* (the kit's track + 1; the basses', the kicks', a bit each) */
static volatile uint32_t song_t1;
uint8_t se_now;                                         /* render: the ending playing, this 16th (0: none) */
static uint8_t se_i, se_len, se_pat;                    /* where in it, how long it is, which fill (16ths) */
volatile uint8_t se_hush, se_stut;                      /* the mix let go (the echoes ring on); STUTTER held */
void song_tick(uint32_t tk)
{
    static const uint8_t LEN[SE_N] = {0, 8, 0, 16, 4, 4, 0, 0};
    uint32_t e = running && set.song_on ? song_fx % SE_N : 0u, len = e == SE_RISER ? 16u * song_rl : LEN[e], left = song_t1 - tk;
    if (!len || left == 0u || left > len) { se_now = 0; se_hush = 0; se_stut = 0; return; }
    if (!se_now) se_pat = (uint8_t)(rnd() % 4u);
    se_now = (uint8_t)e; se_len = (uint8_t)len; se_i = (uint8_t)(len - left);
    se_hush = e == SE_SILENCE || (e == SE_RISER && left <= 4u);
    se_stut = e == SE_STUTTER;
}
static void again(notes_t *n, uint32_t by)              /* each note by times in its step, shorter */
{
    uint32_t m = n->n, i, j;
    if (by < 2u || m * by > MAXN) return;
    for (i = 0; i < m; i++) {
        n->nt[i].gate = (uint8_t)(TICKS / by * 2u / 3u);
        for (j = 1; j < by; j++) {
            note_t nt = n->nt[i];
            nt.at = (uint16_t)(nt.at + j * TICKS / by); nt.flags &= (uint8_t)~N_SLIDE;
            n->nt[n->n++] = nt;
        }
    }
}
static void hit(notes_t *n, uint32_t pitch, uint32_t vel, uint32_t by)   /* the kit's roll: a drum of its own, by times */
{
    uint32_t j;
    for (j = 0; j < by && n->n < MAXN; j++) {
        note_t nt = {0};
        nt.pitch = (uint8_t)pitch; nt.vel = (uint8_t)(vel > 127u ? 127u : vel); nt.gate = 8u; nt.at = (uint16_t)(j * TICKS / by);
        n->nt[n->n++] = nt;
    }
}
uint32_t song_step(uint32_t t, notes_t *n)              /* a step's notes, in an ending (1: they play though the track is muted) */
{
    static const uint8_t FILLS[4][8] = {                /* the kit's note, from C (2 the snare, 5 the tom, 7-9 the percussions); + 16
                                                         * twice, + 32 three times; 255: as written */
        {2, 2, 2, 2, 2, 2, 18, 18}, {2, 2, 9, 9, 8, 8, 5, 5}, {2, 255, 2, 2, 255, 2, 5, 21}, {255, 255, 255, 255, 2, 18, 18, 34}};
    uint32_t tb = t < NTRACK ? 1u << t : 0u, kit = song_kit == t + 1u, i, ph = se_len ? se_i * 100u / se_len : 0u;
    if (se_now == SE_FILL) {
        if (kit) {
            uint32_t f = FILLS[se_pat % 4u][se_i % 8u];
            if (f == 255u) return 0;
            n->n = 0;
            hit(n, 48u + (f & 15u), 70u + 7u * (uint32_t)se_i, 1u + (f >> 4));
            return 1u;
        }
        if (se_i >= 4u && song_kit) { if (song_kicks & tb) n->n = 0; }
        else if (se_i >= 4u) again(n, 2u);              /* (no kit: the notes themselves double up) */
    } else if (se_now == SE_RISER) {
        if (kit) {                                      /* the roll: on the beats, the 8ths, the 16ths, then twice as fast */
            uint32_t q = ph / 25u, mute = tracks[t % NTRACK].mute;
            if (mute) n->n = 0;                         /* (resting here: only the roll) */
            if (se_i % (q == 0u ? 4u : q == 1u ? 2u : 1u) == 0u) hit(n, 50u, 45u + ph * 75u / 100u, q == 3u ? 2u : 1u);
            return 1u;
        }
        if ((song_kicks & tb) || !n->n) return 0;
        {                                               /* the rest: their filters open */
            const uint8_t *q = TR(t)->snd;
            uint32_t g = q[S_ENGINE], b = q[g == E_FM ? F_BRIGHT : g == E_DRUMS ? D_TONE : g == E_RESON ? R_BRIGHT : g == E_TEXTURE ? TX_TONE
                                          : g == E_WEST ? WC_FOLD : g == E_ORGAN ? OR_TONE : A_CUTOFF];
            if (b < 127u) for (i = 0; i < n->n; i++) n->nt[i].lockc = (uint8_t)(1u + b + (127u - b) * ph * 3u / 400u);
        }
        if (!song_kit && ph >= 75u && n->n == 1u) again(n, 2u);
    } else if (se_now == SE_NOKICK) {
        if ((song_kicks | song_low) & tb) n->n = 0;
        else if (kit) {                                 /* (a kick on the kit: that one) */
            uint32_t j = 0;
            for (i = 0; i < n->n; i++) if (n->nt[i].pitch % 12u > 1u) n->nt[j++] = n->nt[i];
            n->n = j;
        }
    }
    return 0;
}

static uint32_t ent0, cued, src, faded;                 /* the bar the entry began at; the next scene is in already; its ENDING
                                                         * as set; how far FADE has gone */
static uint32_t song_next(void) { uint32_t i = (song_at + 1u) % NSONG; return song[i].scene < NSCENE ? i : 0u; }
static void ending(void)                                /* this entry's: which it is this time */
{
    static uint8_t last;
    uint32_t e = song_end[song_at] % SE_N, a = song[song_at].scene, b = song[song_next()].scene;
    int same = a == b || a >= NSCENE || b >= NSCENE || !scenes[a].used || !scenes[b].used;   /* (nothing to fade to) */
    src = song_end[song_at]; faded = 0;
    if (e == SE_SURPRISE) { do e = 1u + urnd() % SE_FADE; while (e == last || (e == SE_FADE && same)); last = (uint8_t)e; }
    song_fx = (uint8_t)(e == SE_FADE && same ? SE_CUT : e);
}
static void who_plays(void)                             /* (for render) the kit's track, the kicks, the basses */
{
    uint32_t t, kit = 0, low = 0, ki = 0;
    for (t = 0; t < NTRACK; t++) {
        const uint8_t *q = tracks[t].snd;
        if (t == kit_track() || t >= set.ntracks) continue;
        if (q[S_ENGINE] == E_DRUMS) {
            if (q[D_DRUM] == DR_KIT) { if (!kit) kit = t + 1u; }
            else if (q[D_DRUM] == DR_KICK) ki |= 1u << t;
        } else if (sound_valid(q[S_PRESET]) ? sound_kind(preset_idx(q[S_PRESET])) == PK_BASS : gen.part[t] == PART_BASS || gen.part[t] == PART_ACID) low |= 1u << t;
    }
    song_kit = (uint8_t)kit; song_low = (uint8_t)low; song_kicks = (uint8_t)ki;
}
uint32_t scene_plays(uint32_t sc, uint32_t t) { return scenes[sc % NSCENE].used && !scenes[sc % NSCENE].mute[t % NTRACK]; }
void scene_play(uint32_t sc, uint32_t t, uint32_t on)   /* HOME > SECTIONS: a track in or out of a scene, heard at once if it's the one */
{
    sc %= NSCENE; t %= NTRACK;
    if (!scenes[sc].used) scene_store(sc);              /* (nothing kept there: the set as it is now) */
    scenes[sc].mute[t] = (uint8_t)!on;
    if (scene_live == sc) tracks[t].mute = (uint8_t)!on;
}
void song_cue(void)                                     /* PLAY: the first entry's scene before the first step, not after it */
{
    if (!set.song_on || song[0].scene >= NSCENE) return;
    song_at = 0; song_bar = 0;
    scene_recall(song[0].scene);
}
#endif
void scene_poll(void)
{
#ifndef RECESS
    uint32_t tk, bar, bars, left, a, b;
#endif
    oracle_poll();
#ifndef RECESS                                          /* (RECESS: its song plays patterns, recess/rcs_pat.c) */
    if (!running || !set.song_on) { was_running = running; last_bar = 0xFFFFFFFFu; song_fx = 0; return; }
    tk = eng_tick; bar = tk / 16u;
    if (!was_running || last_bar == 0xFFFFFFFFu || bar < last_bar) {   /* PLAY (or from the top): from the song's first entry */
        was_running = 1u;
        song_at = 0; song_bar = 0; ent0 = last_bar = bar; cued = 0;
        if (song[0].scene < NSCENE && scene_live != song[0].scene) scene_recall(song[0].scene);
        song_fx = 0; ending(); who_plays();
        return;
    }
    last_bar = bar;
    bars = song[song_at].bars ? song[song_at].bars : 1u;
    if (bar - ent0 >= bars) {                           /* the next entry (END: again from the start) */
        ent0 = bar - ent0 == bars || bar - ent0 < 2u * bars ? ent0 + bars : bar;
        song_fx = 0;
        song_at = (uint8_t)song_next();
        if (!cued && song[song_at].scene < NSCENE) scene_recall(song[song_at].scene);
        cued = 0;
        bars = song[song_at].bars ? song[song_at].bars : 1u;
        ending();
    } else if (src != song_end[song_at]) ending();      /* (set as it plays) */
    song_bar = bar - ent0;
    song_rl = (uint8_t)(bars >= 8u ? 4u : bars >= 2u ? bars / 2u : 1u);   /* (RISER, FADE: 4 bars, no more than half of it) */
    song_t1 = (ent0 + bars) * 16u;
    left = song_t1 - tk;
    a = song[song_at].scene; b = song[song_next()].scene;
    if (left <= 68u && !cued) who_plays();
    if (song_fx == SE_FADE && !cued && left <= 16u * song_rl && a < NSCENE && b < NSCENE) {
        uint32_t len = 16u * song_rl, f = (len - left) * 100u / len;
        if (f && f != faded) { faded = f; blend(&scenes[a], &scenes[b], f); }
    }
    if (left == 1u && !cued && b < NSCENE && seq_since() * 4.0f > seq_sixteenth()) {   /* the last 16th: the next scene in,
                                                         * so its first beat is its own (it came in a moment after it) */
        cued = 1u;
        scene_recall(b);
    }
#endif
}

void kscene_init(void)                                  /* (a set from before the drum machine: its scenes keep lanes as new) */
{
    uint32_t i, t, k;
    for (i = 0; i < NSCENE; i++) {
        for (t = 0; t < NLANE; t++) { uint8_t q[NS]; kscenes[i].mute[t] = 0; kit_sound(0, t, q); for (k = 0; k < KSND; k++) kscenes[i].snd[t][k] = q[k]; }
        for (t = 0; t < NKIT; t++) for (k = 0; k < 8u; k++) kscenes[i].p[t][k] = 0;
    }
}
void scene_init(void)
{
    uint32_t i;
    for (i = 0; i < NSCENE; i++) scenes[i].used = 0;
    scene_named = 0;
    for (i = 0; i < NSONG; i++) { song[i].scene = i < 2u ? (uint8_t)i : SONG_END; song[i].bars = 4u; song_end[i] = SE_CUT; }
    song_at = 0; scene_live = NSCENE; scene_ops++;
}

/* CAPTURE: what a track played on its last pass, written into the next empty track (STEPS and STEPS) */
uint32_t capture(uint32_t from)
{
    uint32_t t, s, len = track_len(from);
    track_t *src = &tracks[from % NTRACK], *dst;
    if (from >= NTRACK && from < NSEQ) {                /* a drum lane: what it played becomes its steps, its modules go */
        track_t *tr = TR(from);
        uint32_t k;
        for (s = 0; s < MAXSTEP; s++) {
            const disp_t *d = &disp[from][s];
            int hit = s < len && (d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED);
            tr->note[s] = hit ? d->played : REST;
            if (hit && !tr->vel[s]) tr->vel[s] = 100u;
        }
        for (k = 0; k < NRH; k++) slot_type(from, KIND_RH, k, 0);
        for (k = 0; k < NPI; k++) slot_type(from, KIND_PI, k, 0);
        for (k = 0; k < NFX; k++) slot_type(from, KIND_FX, k, 0);
        slot_type(from, KIND_RH, 0, R_STEPS);
        seq_preview();
        return from;
    }
    for (t = 0; t < NTRACK && stack_used(t, KIND_RH); t++) {}
    if (t >= NTRACK) return NTRACK;
    dst = &tracks[t];
    for (s = 0; s < MAXSTEP; s++) {
        const disp_t *d = &disp[from % NTRACK][s];
        int hit = s < len && (d->kind == K_WRITTEN || d->kind == K_CHANGED || d->kind == K_ADDED);
        dst->note[s] = hit ? d->played : REST;
        dst->vel[s] = src->vel[s] ? src->vel[s] : 100u; dst->gate[s] = src->gate[s] ? src->gate[s] : 8u;
        dst->flags[s] = src->flags[s]; dst->miss[s] = 0; dst->late[s] = 0; dst->lockc[s] = src->lockc[s]; dst->lockd[s] = src->lockd[s];
    }
    for (s = 0; s < NS; s++) dst->snd[s] = src->snd[s];
    dst->len = (uint8_t)len; dst->div = src->div; dst->dest = (uint8_t)(src->dest & 3u ? src->dest & 3u : DEST_VOICE); dst->mute = 0;
    for (s = 0; s < NPI; s++) slot_type(t, KIND_PI, s, 0);
    for (s = 0; s < NFX; s++) slot_type(t, KIND_FX, s, 0);
    slot_add(t, KIND_RH);
    slot_add(t, KIND_PI);
    if (set.ntracks <= t) set.ntracks = (uint8_t)(t + 1u);
    seq_preview();
    return t;
}
