/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's scenes, the song and CAPTURE (main loop).
 *
 * A scene is a snapshot of every track's module knobs, its sound and whether it is muted. HOME > SCENES: SEL and a
 * black key keep the set as it is now in that scene; a black key brings it back; the crossfader (FADE) goes from
 * scene A to scene B, every knob in between (a choice, such as a mode, changes halfway). The crossfader writes the
 * knobs: what it leaves is the set, to edit on from there.
 *
 * The song: up to 16 entries, each a scene for so many bars; while it is on and playing, each entry's scene comes in
 * on its first bar, and after the last (or an END) it starts again. */
#include "oss_eng.h"

scene_t scenes[NSCENE];
song_t song[NSONG];
uint8_t song_at;
static uint32_t song_bar, last_bar = 0xFFFFFFFFu, was_running;

static slot_t *slot_n(uint32_t t, uint32_t i)           /* slots in order: rhythm, pitch, FX */
{
    return i < NRH ? &tracks[t].rh[i] : i < NRH + NPI ? &tracks[t].pi[i - NRH] : &tracks[t].fx[i - NRH - NPI];
}
static uint32_t kind_n(uint32_t i) { return i < NRH ? KIND_RH : i < NRH + NPI ? KIND_PI : KIND_FX; }

static int is_choice(uint32_t kind, const slot_t *s, uint32_t k)   /* a knob that chooses (it jumps, halfway) */
{
    const mod_info_t *mi = slot_info(kind, s->type);
    uint32_t f = k < mi->np ? mi->p[k].fmt : F_NUM;
    return f == F_LIST || f == F_OFFON || f == F_PMODE || f == F_TRACKN || f == F_ROOT || f == F_SCALE_N;
}

void scene_store(uint32_t i)
{
    scene_t *sc = &scenes[i % NSCENE];
    uint32_t t, j, k;
    for (t = 0; t < NTRACK; t++) {
        sc->mute[t] = tracks[t].mute;
        for (j = 0; j < NRH + NPI + NFX; j++) for (k = 0; k < 8u; k++) sc->p[t][j][k] = slot_n(t, j)->p[k];
        for (k = 0; k < NP; k++) sc->snd[t][k] = tracks[t].snd[k];
    }
    sc->used = 1u;
}

static void blend(const scene_t *a, const scene_t *b, uint32_t f)   /* f 0..100: a to b */
{
    uint32_t t, j, k;
    for (t = 0; t < NTRACK; t++) {
        tracks[t].mute = f <= 50u ? a->mute[t] : b->mute[t];
        for (j = 0; j < NRH + NPI + NFX; j++) {
            slot_t *s = slot_n(t, j);
            for (k = 0; k < 8u; k++)
                s->p[k] = is_choice(kind_n(j), s, k) ? (f <= 50u ? a->p[t][j][k] : b->p[t][j][k])
                                                     : (uint8_t)((a->p[t][j][k] * (100u - f) + b->p[t][j][k] * f + 50u) / 100u);
        }
        for (k = 0; k < NP; k++) tracks[t].snd[k] = (uint8_t)((a->snd[t][k] * (100u - f) + b->snd[t][k] * f + 50u) / 100u);
    }
}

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

void scene_poll(void)
{
    uint32_t bar;
    if (!running || !set.song_on) { was_running = running; last_bar = 0xFFFFFFFFu; return; }
    bar = eng_tick / 16u;
    if (!was_running || last_bar == 0xFFFFFFFFu) {      /* PLAY: from the song's first entry */
        was_running = 1u;
        song_at = 0; song_bar = 0; last_bar = bar;
        if (song[0].scene < NSCENE) scene_recall(song[0].scene);
        return;
    }
    if (bar == last_bar) return;
    last_bar = bar;
    if (++song_bar < (song[song_at].bars ? song[song_at].bars : 1u)) return;
    song_bar = 0;
    song_at = (uint8_t)((song_at + 1u) % NSONG);
    if (song[song_at].scene >= NSCENE) song_at = 0;     /* END: again from the start */
    if (song[song_at].scene < NSCENE) scene_recall(song[song_at].scene);
}

void scene_init(void)
{
    uint32_t i;
    for (i = 0; i < NSCENE; i++) scenes[i].used = 0;
    for (i = 0; i < NSONG; i++) { song[i].scene = i < 2u ? (uint8_t)i : SONG_END; song[i].bars = 4u; }
    song_at = 0;
}

/* CAPTURE: what a track played on its last pass, written into the next empty track (STEPS and STEPS) */
uint32_t capture(uint32_t from)
{
    uint32_t t, s, len = track_len(from);
    track_t *src = &tracks[from % NTRACK], *dst;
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
    for (s = 0; s < NP; s++) dst->snd[s] = src->snd[s];
    dst->len = (uint8_t)len; dst->div = src->div; dst->dest = DEST_VOICE; dst->mute = 0;
    for (s = 0; s < NPI; s++) slot_type(t, KIND_PI, s, 0);
    for (s = 0; s < NFX; s++) slot_type(t, KIND_FX, s, 0);
    slot_add(t, KIND_RH);
    slot_add(t, KIND_PI);
    if (set.ntracks <= t) set.ntracks = (uint8_t)(t + 1u);
    seq_preview();
    return t;
}
