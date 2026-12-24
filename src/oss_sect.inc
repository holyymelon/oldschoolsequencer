/* OLDSCHOOL's scenes, the song's sections (oss_scene.c includes this; RECESS keeps its four whole). Eleven of them, whole,
 * would take 18 KB; but most of what a section holds is as in another (A's bass is the DROP's), so each keeps a mute a
 * track and, for each track, which block of the pool is its part. scene_put gives a block back when nothing uses it,
 * and never keeps two alike for a track. Main loop only. */
const char *const SECTION_NAME[NSCENE + 1u] = {"INTRO", "A", "A2", "B", "B2", "C", "D", "BUILD", "DROP", "BREAK", "OUTRO", "END"};
scene_t scenes[NSCENE + 1u];
scb_t scb[NSCB];
kscb_t kscb[NKB];
uint8_t vary_of = NSCENE;

/* how the section now playing plays the lines (oss_seq.c: line_step, track_tick) */
const char *const LINE_NAME[LI_N] = {"WRITTEN", "VARIED", "ANSWER", "SPARSE"};
volatile uint8_t sect_line, sect_half, sect_who, sect_low, sect_up;
volatile int8_t sect_key;
volatile uint32_t sect_t0;
void sect_set(uint32_t line, int32_t key, uint32_t half)
{
    uint32_t t, i, who = 0, low = 0, up = 0;
    for (t = 0; t < NTRACK; t++) {
        const track_t *r = &tracks[t];
        uint32_t p = r->snd[S_PRESET], ch = 0;
        if (t == kit_track() || r->snd[S_ENGINE] == E_DRUMS) continue;
        for (i = 0; i < NPI; i++) if (r->pi[i].type == P_CHORDS) ch |= slot_get(&r->pi[i], KIND_PI, 0) == PG_WRITTEN ? 2u : 1u;
        if (ch & 2u) continue;                          /* (a chord lane: its steps are the chords) */
        if (sound_valid(p) ? sound_kind(preset_idx(p)) == PK_BASS : gen.part[t] == PART_BASS || gen.part[t] == PART_ACID) low |= 1u << t;
        else { who |= 1u << t; if (!ch) up |= 1u << t; }
    }
    sect_who = (uint8_t)who; sect_low = (uint8_t)low; sect_up = (uint8_t)up;
    sect_line = (uint8_t)(line % LI_N);
    sect_key = (int8_t)(key < -SECT_KEY ? -SECT_KEY : key > SECT_KEY ? SECT_KEY : key);
    if (half && !sect_half) sect_t0 = (eng_tick + 1u) / 16u * 16u;   /* (brought in on the last 16th: the next bar) */
    sect_half = half != 0u;
}

static int same(const void *a, const void *b, uint32_t n)
{
    const uint8_t *p = a, *q = b;
    while (n--) if (*p++ != *q++) return 0;
    return 1;
}
static void put_bytes(void *d, const void *s, uint32_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; }
static uint32_t block_users(uint32_t b)
{
    uint32_t i, t, n = 0;
    for (i = 0; i <= NSCENE; i++) for (t = 0; scenes[i].used && t < NTRACK; t++) n += scenes[i].b[t] == b;
    return n;
}
void scene_drop(uint32_t i) { scenes[i % (NSCENE + 1u)].used = 0; if (i == NSCENE) vary_of = NSCENE; }
int scene_put(uint32_t sc, uint32_t t, const scb_t *b)
{
    scene_t *s = &scenes[sc];
    uint32_t i, had = s->used ? s->b[t] : NSCB, n;
    for (i = 0; i <= NSCENE; i++) if (scenes[i].used && scenes[i].b[t] < NSCB && same(&scb[scenes[i].b[t]], b, sizeof *b)) { s->b[t] = scenes[i].b[t]; return 0; }
    if (had < NSCB && block_users(had) == 1u) { put_bytes(&scb[had], b, sizeof *b); return 0; }   /* (its own already) */
    for (;;) {
        for (n = 0; n < NSCB; n++) if (!block_users(n)) { put_bytes(&scb[n], b, sizeof *b); s->b[t] = (uint8_t)n; return 0; }
        if (!scenes[NSCENE].used || sc == NSCENE) return -1;
        scene_drop(NSCENE);                             /* (VARY's way back goes first) */
    }
}
int scene_kput(uint32_t sc, const kscb_t *k)
{
    uint32_t i, n, u, mine = NKB;
    for (i = 0; i <= NSCENE; i++) if (scenes[i].used && scenes[i].kit < NKB && same(&kscb[scenes[i].kit], k, sizeof *k)) { scenes[sc].kit = scenes[i].kit; return 0; }
    for (n = 0; n < NKB; n++) {
        for (i = 0, u = 0; i <= NSCENE; i++) u += scenes[i].used && scenes[i].kit == n && i != sc;
        if (!u && (mine == NKB || (scenes[sc].used && scenes[sc].kit == n))) mine = n;
    }
    if (mine == NKB) return -1;
    put_bytes(&kscb[mine], k, sizeof *k); scenes[sc].kit = (uint8_t)mine;
    return 0;
}

uint8_t scene_live = NSCENE;                            /* the scene the set is now, as last brought back or kept (NSCENE: none) */
static uint32_t scene_ops;                              /* (counts what sets the knobs by itself: not yours to keep) */
static void track_now(uint32_t t, scb_t *b)
{
    uint32_t j;
    b->lock = trk_lock[t];
    for (j = 0; j < NSLOT; j++) put_bytes(b->p[j], slot_n(t, j)->p, 8);
    put_bytes(b->snd, tracks[t].snd, NS);
}
static void kit_now(kscb_t *k)
{
    uint32_t t, j;
    for (t = 0; t < NLANE; t++) put_bytes(k->snd[t], lanes[t].snd, KSND);
    for (j = 0; j < NKIT; j++) put_bytes(k->p[j], kit_slot[j].p, 8);
}
static kscb_t ktmp;                                     /* (too big for the stack) */
int scene_store(uint32_t i)                             /* the set as it is now, into scene i: 0; -1: no room */
{
    scene_t *s = &scenes[i %= NSCENE];
    uint32_t t, new_ = !s->used;
    scb_t b;
    if (new_) { for (t = 0; t < NTRACK; t++) s->b[t] = NSCB; s->kit = NKB; s->used = 1u; }
    s->mute = s->lmute = 0;
    s->line = sect_line; s->key = sect_key; s->half = sect_half;
    for (t = 0; t < NTRACK; t++) {
        track_now(t, &b);
        if (scene_put(i, t, &b)) { if (new_) s->used = 0; return -1; }
        s->mute |= (uint8_t)((tracks[t].mute != 0) << t);
    }
    kit_now(&ktmp);
    if (scene_kput(i, &ktmp)) { if (new_) s->used = 0; return -1; }
    for (t = 0; t < NLANE; t++) s->lmute |= (uint8_t)((lanes[t].mute != 0) << t);
    scene_live = (uint8_t)i; scene_ops++;
    return 0;
}
void scene_free(void)
{
    uint32_t i;
    for (i = 0; i <= NSCENE; i++) scenes[i].used = 0;
    vary_of = scene_live = NSCENE; scene_ops++;
    sect_set(LI_WRITTEN, 0, 0);
}

/* the song on: a knob turned (a sound picked, a page rolled) is kept in the scene you hear, so it's still there when its
 * section comes round; A's in A2 too, B's in B2 (and the other way), but for what's A2's own. Around each thing you do
 * on the panel: the set before it, and what's different after. Not the mutes (they're for playing: a section brings its
 * own back) */
static struct { scb_t b[NTRACK]; kscb_t k; } was;
static uint32_t was_ops, was_on;
void scene_before(void)
{
    uint32_t t;
    was_on = set.song_on && scene_live < NSCENE && scenes[scene_live].used;
    if (!was_on) return;
    was_ops = scene_ops;
    for (t = 0; t < NTRACK; t++) track_now(t, &was.b[t]);
    kit_now(&was.k);
}
static uint32_t changed(uint8_t *to, const uint8_t *is, const uint8_t *had, uint32_t n, int all)   /* what's different, into to (not
                                                         * all: where it was as it had been) */
{
    uint32_t any = 0;
    for (; n--; to++, is++, had++) if (*is != *had && (all || *to == *had) && *to != *is) { *to = *is; any = 1u; }
    return any;
}
uint32_t scene_stick(void)                              /* (not 0: something was kept; another number each time a scene comes in) */
{
    uint32_t t, m, any = 0, sc = scene_live, twin = sc == SC_A || sc == SC_B ? sc + 1u : sc == SC_A2 || sc == SC_B2 ? sc - 1u : sc;
    scb_t is, b;
    if (!was_on || !set.song_on || was_ops != scene_ops) return 0;   /* (a scene came in, a build: nothing of yours) */
    for (t = 0; t < NTRACK; t++) {
        track_now(t, &is);
        if (same(&is, &was.b[t], sizeof is)) continue;
        for (m = 0; m < (twin == sc ? 1u : 2u); m++) {
            uint32_t i = m ? twin : sc;
            if (!scenes[i].used) continue;
            b = *SCB(i, t);
            if (!changed((uint8_t *)&b, (const uint8_t *)&is, (const uint8_t *)&was.b[t], sizeof b, !m)) continue;
            if (scene_put(i, t, &b)) put_bytes(SCB(i, t), &b, sizeof b);   /* (no room for one of its own: in all that share it) */
            any = 1u;
        }
    }
    kit_now(&ktmp);
    if (!same(&ktmp, &was.k, sizeof ktmp))
        for (m = 0; m < (twin == sc ? 1u : 2u); m++) {
            static kscb_t k;
            uint32_t i = m ? twin : sc;
            if (!scenes[i].used) continue;
            put_bytes(&k, &kscb[scenes[i].kit % NKB], sizeof k);
            kit_now(&ktmp);
            if (!changed((uint8_t *)&k, (const uint8_t *)&ktmp, (const uint8_t *)&was.k, sizeof k, !m)) continue;
            if (scene_kput(i, &k)) put_bytes(&kscb[scenes[i].kit % NKB], &k, sizeof k);
            any = 1u;
        }
    return any ? scene_ops : 0u;
}

static uint32_t mixed(uint32_t a, uint32_t b, uint32_t f) { return (a * (100u - f) + b * f + 50u) / 100u; }
static void blend(uint32_t sa, uint32_t sb, uint32_t f)  /* f 0..100: scene sa to sb */
{
    const scene_t *a = &scenes[sa], *b = &scenes[sb], *hf = f <= 50u ? a : b;
    const kscb_t *ka = &kscb[a->kit % NKB], *kb = &kscb[b->kit % NKB], *kh = f <= 50u ? ka : kb;
    uint32_t t, j, k;
    scene_live = (uint8_t)(sa == sb ? sa : NSCENE); scene_ops++;
    for (t = 0; t < NTRACK; t++) {
        const scb_t *x = SCB(sa, t), *y = SCB(sb, t), *h = f <= 50u ? x : y;
        tracks[t].mute = (uint8_t)(hf->mute >> t & 1u);
        trk_lock[t] = (uint8_t)(h->lock % KY_N);        /* (the KEY: a choice, halfway) */
        for (j = 0; j < NSLOT; j++) {
            slot_t *s = slot_n(t, j);
            for (k = 0; k < 8u; k++) s->p[k] = is_choice(kind_n(j), s, k) ? h->p[j][k] : (uint8_t)mixed(x->p[j][k], y->p[j][k], f);
        }
        for (k = 0; k < NS; k++)                        /* (the engine, a list: halfway) */
            tracks[t].snd[k] = k == S_ENGINE || sound_param(x->snd[S_ENGINE], k)->fmt == SF_LIST || sound_param(x->snd[S_ENGINE], k)->fmt == SF_ONOFF
                             ? h->snd[k] : (uint8_t)mixed(x->snd[k], y->snd[k], f);
    }
    for (t = 0; t < NLANE; t++) {                       /* the LANES: a lane's sound (its own engine's lists; a scene kept with
                                                         * another engine leaves it as it is), its pool's modules */
        uint32_t e = lanes[t].snd[S_ENGINE] % E_N;
        lanes[t].mute = (uint8_t)(hf->lmute >> t & 1u);
        if (ka->snd[t][S_ENGINE] != e || kb->snd[t][S_ENGINE] != e) continue;
        for (k = 1; k < KSND; k++)
            lanes[t].snd[k] = k == S_PRESET || sound_param(e, k)->fmt == SF_LIST || sound_param(e, k)->fmt == SF_ONOFF
                            ? kh->snd[t][k] : (uint8_t)mixed(ka->snd[t][k], kb->snd[t][k], f);
    }
    for (j = 0; j < NKIT; j++) {
        slot_t *s = &kit_slot[j];
        uint32_t kind;
        if (kit_own[j] == 0xFFu || !s->type) continue;
        kind = kind_n(kit_own[j] & 15u);
        for (k = 0; k < 8u; k++) s->p[k] = is_choice(kind, s, k) ? kh->p[j][k] : (uint8_t)mixed(ka->p[j][k], kb->p[j][k], f);
    }
    sect_set(hf->line, hf->key, hf->half);
}

void scene_take(uint32_t t, uint32_t with_snd)          /* (ENDLESS, the song on) a track built again: its knobs and its sound
                                                         * into every scene, its mutes as each has them; CHORDS' progression
                                                         * as each has it (B's own); the LANES', their pool's */
{
    uint32_t i, j, k;
    scb_t b, is;
    if (t < NTRACK) track_now(t, &is);
    for (i = 0; i <= NSCENE; i++) {
        if (!scenes[i].used) continue;
        if (t < NTRACK) {
            b = *SCB(i, t);
            for (j = 0; j < NSLOT; j++)
                for (k = 0; k < 8u; k++) if (k > 1u || slot_n(t, j)->type != P_CHORDS || j < NRH || j >= NRH + NPI) b.p[j][k] = is.p[j][k];
            if (with_snd && !(gen_mine >> t & 1u)) put_bytes(b.snd, is.snd, NS);   /* (a sound you picked: each scene keeps its own) */
            if (scene_put(i, t, &b)) put_bytes(SCB(i, t), &b, sizeof b);
        }
        if (t == kit_track()) { kit_now(&ktmp); if (scene_kput(i, &ktmp)) put_bytes(&kscb[scenes[i].kit % NKB], &ktmp, sizeof ktmp); }
    }
}
void scene_sound(uint32_t t, uint32_t was_)             /* (a sound picked, the song on) into every scene that had the old one */
{
    uint32_t i;
    scb_t b;
    for (i = 0; i <= NSCENE; i++) {
        if (!scenes[i].used || SCB(i, t)->snd[S_PRESET] != was_) continue;
        b = *SCB(i, t);
        put_bytes(b.snd, tracks[t].snd, NS);
        if (scene_put(i, t, &b)) put_bytes(SCB(i, t), &b, sizeof b);
    }
}
static uint8_t *knobs_in(uint32_t sc, uint32_t t, uint32_t si, scb_t *b)   /* slot si of t's 8 knobs in scene sc: b's copy of a track's; a
                                                         * lane's, in ktmp (0: none) */
{
    uint32_t q;
    if (t < NTRACK) return b->p[si];
    q = t < NSEQ ? lane_slot[t - NTRACK][si] : 0u;
    (void)sc;
    return q >= 1u && q <= NKIT ? ktmp.p[q - 1u] : 0;
}
void scene_swap(uint32_t t, uint32_t si, uint32_t sj)
{
    uint32_t i, k;
    scb_t b;
    for (i = 0; i <= NSCENE && t < NTRACK; i++) {
        if (!scenes[i].used) continue;
        b = *SCB(i, t);
        for (k = 0; k < 8u; k++) { uint8_t q = b.p[si][k]; b.p[si][k] = b.p[sj][k]; b.p[sj][k] = q; }
        if (scene_put(i, t, &b)) put_bytes(SCB(i, t), &b, sizeof b);
    }
}
void scene_copy(uint32_t t, uint32_t si, uint32_t t2, uint32_t sj)
{
    uint32_t i;
    scb_t from, to;
    for (i = 0; i <= NSCENE; i++) {
        const uint8_t *f;
        uint8_t *o;
        if (!scenes[i].used) continue;
        put_bytes(&ktmp, &kscb[scenes[i].kit % NKB], sizeof ktmp);
        if (t < NTRACK) from = *SCB(i, t);
        if (t2 < NTRACK) to = *SCB(i, t2);
        f = knobs_in(i, t, si, &from); o = knobs_in(i, t2, sj, &to);
        if (!f || !o) continue;
        put_bytes(o, f, 8);
        if (t2 < NTRACK) { if (scene_put(i, t2, &to)) put_bytes(SCB(i, t2), &to, sizeof to); }
        else if (scene_kput(i, &ktmp)) put_bytes(&kscb[scenes[i].kit % NKB], &ktmp, sizeof ktmp);
    }
}
void scene_bring(uint32_t i) { if (scenes[i % NSCENE].used) blend(i % NSCENE, i % NSCENE, 0); }
void scene_recall(uint32_t i)
{
    if (!scenes[i % NSCENE].used) return;
    scene_bring(i);
    seq_preview();
}
void scene_fade(void)
{
    uint32_t a = set.scene_a % NSCENE, b = set.scene_b % NSCENE;
    if (!scenes[a].used || !scenes[b].used) return;     /* (an empty scene: nothing to fade to) */
    blend(a, b, set.fade > 100u ? 100u : set.fade);
    seq_preview();
}
uint32_t scene_plays(uint32_t sc, uint32_t t) { return scenes[sc % NSCENE].used && !(scenes[sc % NSCENE].mute >> t % NTRACK & 1u); }
int scene_play(uint32_t sc, uint32_t t, uint32_t on)    /* HOME > SECTIONS: a track in or out of a scene, heard at once if it's the one */
{
    sc %= NSCENE; t %= NTRACK;
    if (!scenes[sc].used && scene_store(sc)) return -1;  /* (nothing kept there: the set as it is now) */
    scenes[sc].mute = (uint8_t)((scenes[sc].mute & ~(1u << t)) | (uint32_t)!on << t);
    if (scene_live == sc) tracks[t].mute = (uint8_t)!on;
    return 0;
}
