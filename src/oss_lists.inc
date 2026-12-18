/* SPDX-License-Identifier: GPL-3.0-only */
/* PICK for a knob whose names read like a library: BREAKS' PATTERN, TUNES' TUNE, MORSE's WORD, SCALE's SCALE and the KEY's
 * MOOD (GLO > KEY). Its first turn opens the list on its value; then that knob or PRESETS moves a step a click, tried where
 * it rests; the rest as PICK (oss_pick.inc, which includes this before its own lists). SEL + the knob: ten at a time, no
 * list, as ever. */

typedef struct { uint8_t at; const char *name; } vl_grp_t;

static const uint8_t BREAK_ORDER[NBREAK] = {0, 1, 2, 3, 4, 8, 9,  5, 6, 7, 36, 37, 38, 39, 34, 35,  10, 11, 12, 13,
    14, 15, 16, 17,  25, 27, 19, 18,  20, 21, 22, 23, 24, 26,  28, 29, 30, 31, 32, 33,  40, 41, 42, 46, 47,  43, 44, 45,
    48, 49, 50, 51,  52, 53, 54, 55, 56, 57, 58, 59};
static const vl_grp_t BREAK_GROUP[] = {{0, "BREAKS"}, {7, "HIP HOP"}, {16, "HOUSE"}, {20, "TECHNO"}, {24, "US CLUB"},
    {28, "UK"}, {34, "DRUM+BASS"}, {40, "LATIN"}, {45, "AFRO"}, {48, "CARIBBEAN"}, {52, "BAND"}};
static const char *const BREAK_TEXT[NBREAK] = {   /* (in BREAK_NAME's order) */
    "THE WINSTONS, 1969: AMEN, BROTHER. THE MOST SAMPLED BREAK THERE IS.",
    "JAMES BROWN, 1970: FUNKY DRUMMER, CLYDE STUBBLEFIELD ON DRUMS.",
    "THE HONEY DRIPPERS, 1973: IMPEACH THE PRESIDENT.",
    "LED ZEPPELIN, 1971: WHEN THE LEVEE BREAKS, JOHN BONHAM'S HUGE, SLOW BEAT.",
    "INCREDIBLE BONGO BAND, 1973: APACHE, BONGOS AND ALL.",
    "NEW YORK HIP HOP, EARLY 90S: A HARD KICK AND SNARE, ABOUT 90 BPM.",
    "BOOM BAP WITH A BUSIER KICK.",
    "J DILLA'S LOOSE, LATE, UNQUANTISED FEEL: DETROIT, LATE 90S.",
    "UK BIG BEAT, LATE 90S: BREAKS PLAYED HARD AND LOUD.",
    "A PLAIN BREAKBEAT: SYNCOPATED KICKS, THE SNARE ON 2 AND 4.",
    "THE KICK ON EVERY BEAT, AND LITTLE ELSE.",
    "CHICAGO, MID 80S: FOUR ON THE FLOOR, CLAPS ON 2 AND 4, OPEN HATS ON THE OFFBEATS.",
    "SOFTER HOUSE: SHAKERS AND RIMS, ABOUT 120 BPM.",
    "HOUSE WITH TECHNO'S DRIVE, MORE PERCUSSION.",
    "DETROIT, THEN BERLIN: STRAIGHT AND DRIVING, ABOUT 130 BPM.",
    "ROLLING TECHNO: A BUSY, TUMBLING LOW END.",
    "CHICAGO, LATE 80S: THE 303'S HOME, A 909 BEAT UNDER IT.",
    "SPARSE, CLICKY TECHNO, 2000S.",
    "808 ELECTRO, EARLY 80S: SYNCOPATED KICKS, A CLAP ON 2 AND 4.",
    "MIAMI BASS, LATE 80S: BOOMING 808 KICKS, FAST HATS.",
    "UK 2-STEP, LATE 90S: A SKIPPING KICK, SWUNG HATS.",
    "LONDON, LATE 90S: SWUNG, SHUFFLING HATS, ABOUT 130 BPM.",
    "UK, 1997: HOUSE WITH JUNGLE'S BASS AND SWING.",
    "EAST LONDON, EARLY 2000S: 140 BPM, SPARSE AND HARD.",
    "SOUTH LONDON, 2000S: 140 BPM IN HALF TIME, THE SNARE ON 3.",
    "CHICAGO, 2000S: 160 BPM, RAPID KICKS AND TRIPLETS.",
    "SHEFFIELD, 2000S: UK GARAGE WITH A BOUNCE.",
    "NEW JERSEY, 2000S: BOUNCING KICK TRIPLETS, ABOUT 140 BPM.",
    "UK, EARLY 90S: CHOPPED BREAKS AT 160 TO 170 BPM.",
    "DRUM AND BASS'S TWO STEP: KICK, SNARE, KICK KICK, SNARE.",
    "DRUM AND BASS AT HALF SPEED: THE SNARE ON 3.",
    "SMOOTH, ROLLING DRUM AND BASS.",
    "BOUNCY, BRASH DRUM AND BASS.",
    "DARK, MECHANICAL DRUM AND BASS, LATE 90S.",
    "ATLANTA, 2000S: ROLLING HATS, 808S, THE SNARE ON 3.",
    "CHICAGO, THEN LONDON: SLIDING 808S, SKIPPING HATS, SNARES OFF THE BEAT.",
    "DUSTY, LAZY HIP HOP, SWUNG.",
    "WEST COAST, EARLY 90S: SLOW AND LAID BACK.",
    "MEMPHIS RAP, EARLY 90S: COWBELLS AND 808S.",
    "MEMPHIS SAMPLED AGAIN, 2010S: COWBELLS, HARD 808S.",
    "THE DOMINICAN AND PUERTO RICAN BEAT UNDER REGGAETON.",
    "BRAZIL: A FAST, BUSY 2/4.",
    "BRAZIL, LATE 50S: A SOFT SAMBA ON THE RIM.",
    "NIGERIA, 70S: FELA KUTI AND TONY ALLEN'S BUSY GROOVE.",
    "HOUSE WITH AFRICAN PERCUSSION.",
    "SOUTH AFRICA, 2010S: LOG DRUM BASS, SHAKERS, ABOUT 112 BPM.",
    "COLOMBIA: A STEADY, SHUFFLING 2/4.",
    "NORTHEAST BRAZIL: THE ZABUMBA'S DOTTED BEAT.",
    "TRINIDAD, 70S ON: FAST AND BOUNCY.",
    "ROOTS REGGAE: THE KICK AND RIM TOGETHER ON 3.",
    "REGGAE AND DUB: THE KICK ON EVERY BEAT.",
    "JAMAICA, 80S ON: A DIGITAL RIDDIM.",
    "ROCK: THE KICK ON 1 AND 3, THE SNARE ON 2 AND 4.",
    "THE 70S: FOUR ON THE FLOOR, OPEN HATS ON THE OFFBEATS.",
    "DETROIT, 60S: THE SNARE ON EVERY BEAT.",
    "A SWUNG, TRIPLET SHUFFLE.",
    "GERMANY, 70S: NEU!'S STEADY, ENDLESS BEAT.",
    "OOM-PAH: A BRISK 2/4 FROM BOHEMIA.",
    "A SLOW, SPACIOUS BALLAD.",
    "70S FUNK: GHOST NOTES, THE ONE HIT HARD.",
};
#ifndef RECESS
static const uint8_t TUNE_ORDER[NTUNE] = {3, 1, 16, 17, 20,  2, 10, 4, 12, 18, 13, 15, 23,  11, 14, 33,  8, 30, 35,
    0, 29, 6,  19, 5, 21, 31, 32, 22, 34, 28,  25, 24, 26, 27,  7, 9};
static const vl_grp_t TUNE_GROUP[] = {{0, "SINGALONG"}, {5, "FOLK"}, {13, "CHURCH"}, {16, "BAROQUE"}, {19, "CLASSICAL"},
    {22, "ROMANTIC"}, {30, "OPERA"}, {34, "ABOUT 1900"}};
static const char *const TUNE_TEXT[NTUNE] = {   /* (in TUNE_NAME's order) */
    "BEETHOVEN, 1824: THE NINTH SYMPHONY'S LAST MOVEMENT.",
    "A FRENCH NURSERY ROUND, 18TH CENTURY.",
    "AN ENGLISH BALLAD, LATE 16TH CENTURY.",
    "TWINKLE TWINKLE: A FRENCH MELODY OF 1761, ENGLISH WORDS OF 1806.",
    "A RUSSIAN SONG ON A POEM OF 1861: THE TETRIS THEME.",
    "GRIEG, 1875: IN THE HALL OF THE MOUNTAIN KING, FROM PEER GYNT.",
    "BEETHOVEN, ABOUT 1810: A PIANO BAGATELLE.",
    "SATIE, 1888: THE FIRST GYMNOPEDIE, SLOW AND STILL.",
    "PACHELBEL, LATE 17TH CENTURY: THE CANON IN D.",
    "SCOTT JOPLIN, 1902: A PIANO RAG.",
    "SCARBOROUGH FAIR, AN ENGLISH BALLAD.",
    "A 13TH CENTURY PLAINCHANT, QUOTED EVER SINCE.",
    "SAKURA SAKURA, A JAPANESE FOLK SONG.",
    "A SEA SHANTY, 19TH CENTURY.",
    "A HYMN: WORDS OF 1779, ITS TUNE NEW BRITAIN OF 1829.",
    "A SCOTTISH SONG: ROBERT BURNS, 1788.",
    "AN ENGLISH NURSERY RHYME.",
    "MARY HAD A LITTLE LAMB: AMERICAN, 1830.",
    "A MEXICAN FOLK SONG.",
    "BRAHMS, 1868: HIS LULLABY, WIEGENLIED.",
    "JAMES PIERPONT, 1857.",
    "GRIEG, 1875: MORNING MOOD, FROM PEER GYNT.",
    "TCHAIKOVSKY, 1876: THE SWANS' THEME.",
    "AN AMERICAN SONG, 18TH CENTURY.",
    "OFFENBACH, 1858: THE GALOP FROM ORPHEUS IN THE UNDERWORLD.",
    "ROSSINI, 1829: THE OVERTURE'S GALLOP.",
    "BIZET, 1875: THE TOREADOR SONG, FROM CARMEN.",
    "BIZET, 1875: THE HABANERA, FROM CARMEN.",
    "RIMSKY-KORSAKOV, 1900: FLIGHT OF THE BUMBLEBEE.",
    "MOZART, ABOUT 1783: THE RONDO ALLA TURCA.",
    "PETZOLD, 1725: FROM THE NOTEBOOK FOR ANNA MAGDALENA BACH.",
    "CHOPIN, 1839: THE MARCH FROM HIS SECOND SONATA.",
    "JOHANN STRAUSS II, 1866: A WALTZ.",
    "BACH, OR SO IT'S SAID, EARLY 1700S: THE TOCCATA IN D MINOR.",
    "TCHAIKOVSKY, 1892: THE SUGAR PLUM FAIRY, FROM THE NUTCRACKER.",
    "VIVALDI, 1725: SPRING, FROM THE FOUR SEASONS.",
};
#endif
static const uint8_t WORD_ORDER[NMORSE] = {0, 1, 29, 30, 2, 23, 24,  5, 6, 7, 8, 9, 10, 11, 12,  13, 14, 15, 16, 17, 20,
    18, 19, 21, 22, 26, 27, 28, 25,  3, 4, 31,  32};
static const vl_grp_t WORD_GROUP[] = {{0, "RADIO"}, {7, "GENRES"}, {15, "STUDIO"}, {21, "DREAMY"}, {29, "NAMES"}, {32, "YOURS"}};
static const uint8_t SCALE_ORDER[NSCALE + 2u] = {14, 15,  1, 5, 6, 7, 18,  2, 3, 4, 8, 9, 10, 11, 12,  13, 16, 17, 20, 21, 22, 23,
    0, 19};                                             /* (SCALE's numbers: the first 14, THE KEY, THE CHORD, then the new) */
static const vl_grp_t SCALE_GROUP[] = {{0, "FOLLOW"}, {2, "BRIGHT"}, {7, "DARK"}, {15, "WORLD"}, {22, "FREE"}};
#ifndef RECESS
static const uint8_t MOOD_ORDER[NSCALE] = {1, 5, 6, 7, 16,  2, 3, 4, 8, 9, 10, 11, 12,  13, 14, 15, 18, 19, 20, 21,  0, 17};
static const vl_grp_t MOOD_GROUP[] = {{0, "BRIGHT"}, {5, "DARK"}, {13, "WORLD"}, {20, "FREE"}};
static const uint8_t WSCALE_ORDER[NSCALE + 1u] = {0,  2, 6, 7, 8, 17,  3, 4, 5, 9, 10, 11, 12, 13,  14, 15, 16, 19, 20, 21, 22,
    1, 18};                                             /* (SEQ > WRITE's SCALE: THE KEY, then MOOD's, each + 1) */
static const vl_grp_t WSCALE_GROUP[] = {{0, "FOLLOW"}, {1, "BRIGHT"}, {6, "DARK"}, {14, "WORLD"}, {21, "FREE"}};
#endif

static uint8_t vl_lib, vl_kind, vl_idx, vl_t, vl_param, vl_enc;   /* the list; the module's slot and knob; the knob turned */

static uint32_t vl_n(void)
{
    switch (vl_lib) {
    case LIB_BREAK: return NBREAK;
#ifndef RECESS
    case LIB_TUNE: return NTUNE;
    case LIB_MOOD: return NSCALE;
    case LIB_WSCALE: return NSCALE + 1u;
#endif
    case LIB_WORD: return NMORSE;
    default: return NSCALE + 2u;
    }
}
static const uint8_t *vl_order(void)
{
    switch (vl_lib) {
    case LIB_BREAK: return BREAK_ORDER;
#ifndef RECESS
    case LIB_TUNE: return TUNE_ORDER;
    case LIB_MOOD: return MOOD_ORDER;
    case LIB_WSCALE: return WSCALE_ORDER;
#endif
    case LIB_WORD: return WORD_ORDER;
    default: return SCALE_ORDER;
    }
}
static const vl_grp_t *vl_groups(uint32_t *ng)
{
    switch (vl_lib) {
    case LIB_BREAK: *ng = sizeof BREAK_GROUP / sizeof *BREAK_GROUP; return BREAK_GROUP;
#ifndef RECESS
    case LIB_TUNE: *ng = sizeof TUNE_GROUP / sizeof *TUNE_GROUP; return TUNE_GROUP;
    case LIB_MOOD: *ng = sizeof MOOD_GROUP / sizeof *MOOD_GROUP; return MOOD_GROUP;
    case LIB_WSCALE: *ng = sizeof WSCALE_GROUP / sizeof *WSCALE_GROUP; return WSCALE_GROUP;
#endif
    case LIB_WORD: *ng = sizeof WORD_GROUP / sizeof *WORD_GROUP; return WORD_GROUP;
    default: *ng = sizeof SCALE_GROUP / sizeof *SCALE_GROUP; return SCALE_GROUP;
    }
}
static const char *vl_group(uint32_t i, uint32_t *g0, uint32_t *g1)
{
    uint32_t ng, g;
    const vl_grp_t *gr = vl_groups(&ng);
    for (g = ng; g-- > 0u;) if (i >= gr[g].at) { *g0 = gr[g].at; *g1 = g + 1u < ng ? gr[g + 1u].at : vl_n(); return gr[g].name; }
    *g0 = 0; *g1 = vl_n();
    return "";
}
static slot_t *vl_slot(void) { return slot_of(vl_t, vl_kind, vl_idx); }
static const knob_info_t *vl_info(void) { return &slot_info(vl_kind, vl_slot()->type)->p[vl_param]; }
static int32_t vl_get(void)                             /* the value now, from the list's first */
{
#ifndef RECESS
    if (vl_lib == LIB_MOOD) return set.mood % NSCALE;
    if (vl_lib == LIB_WSCALE) return (int32_t)wr_get(vl_t, WR_SCALE);
#endif
    return slot_get(vl_slot(), vl_kind, vl_param) - vl_info()->lo;
}
static void vl_set(int32_t v)
{
#ifndef RECESS
    if (vl_lib == LIB_MOOD) set.mood = (uint8_t)v;
    else if (vl_lib == LIB_WSCALE) { int live = wr_live(); wr_set(vl_t, WR_SCALE, v); if (live) wr_again(); }
    else
#endif
    slot_set(vl_slot(), vl_kind, vl_param, vl_info()->lo + v);
    seq_preview();
}
static uint32_t vl_pos(uint32_t v)                      /* a value's place in the list */
{
    uint32_t i, n = vl_n();
    const uint8_t *o = vl_order();
    for (i = 0; i < n; i++) if (o[i] == v) return i;
    return 0;
}
static const char *vl_name(uint32_t i)
{
    uint32_t v = vl_order()[i % vl_n()];
#ifndef RECESS
    if (vl_lib == LIB_MOOD) return SCALE_NAME[v % NSCALE];
    if (vl_lib == LIB_WSCALE) return v ? SCALE_NAME[(v - 1u) % NSCALE] : "THE KEY";
#endif
    return vl_info()->list[v];
}
static void vl_title(char *b)                           /* "BREAKS: PATTERN" */
{
#ifndef RECESS
    if (vl_lib == LIB_MOOD) { cat(b, "KEY: MOOD"); return; }
    if (vl_lib == LIB_WSCALE) { cat(b, "WRITE: SCALE"); return; }
#endif
    cat(cat(cat(b, slot_info(vl_kind, vl_slot()->type)->name), ": "), vl_info()->name);
}
static uint32_t vl_mood(uint32_t v, uint32_t *root)     /* the mood a SCALE or MOOD value plays, and its root; NSCALE: none */
{
    *root = set.key_root % 12u;
#ifndef RECESS
    if (vl_lib == LIB_MOOD) return v % NSCALE;
    if (vl_lib == LIB_WSCALE) { *root = key_now % 12u; return v ? (v - 1u) % NSCALE : NSCALE; }
#endif
    {
        int32_t r = slot_get(vl_slot(), vl_kind, 0);    /* (SCALE's ROOT: 12, THE KEY's) */
        if (r >= 0 && r < 12) *root = (uint32_t)r;
    }
    return v == SC_THEKEY || v == SC_THECHORD ? NSCALE : v < SC_THEKEY ? v : v - 2u;
}
static const char *vl_words(uint32_t i, char *b)        /* what the highlighted one is */
{
    uint32_t v = vl_order()[i % vl_n()];
    b[0] = 0;
    switch (vl_lib) {
    case LIB_BREAK: return BREAK_TEXT[v % NBREAK];
#ifndef RECESS
    case LIB_TUNE: return TUNE_TEXT[v % NTUNE];
#endif
    case LIB_WORD: {                                    /* its dots and dashes */
        char w[12];
        uint32_t k, j, n = 0;
        if (v + 1u < NMORSE) { const char *m = MORSE_WORD[v]; for (k = 0; m[k] && k < 9u; k++) w[k] = m[k]; w[k] = 0; }
        else { morse_word(0, vl_slot(), w); n = (uint32_t)(cat(b, "YOUR OWN WORD, ON LETTER 1 TO 8: ") - b); }
        for (k = 0; w[k] && n < 190u; k++) {
            const char *m = morse_code(w[k]);
            if (k) { b[n++] = ' '; b[n++] = ' '; }
            for (j = 0; m[j] && n < 196u; j++) b[n++] = m[j];
        }
        b[n] = 0;
        if (!w[0]) cat(b + n, "NOTHING SPELLED YET.");
        return b;
    }
    default: {                                          /* a mood: its notes */
        uint32_t root, m = vl_mood(v, &root), d, k = 0;
        char *e = b;                                    /* (cat writes where it's told and gives back the end) */
        if (m >= NSCALE) return v == SC_THEKEY || vl_lib == LIB_WSCALE ? "THE KEY: THE SET'S (GLO > KEY), OR THE TRACK'S OWN, AS IT WALKS."
                                               : "THE CHORD PLAYING NOW (CHORDS, TONNETZ): ONLY ITS NOTES.";
        for (d = 0; d < 12u; d++) if (mood_mask(m) >> d & 1u) { e = cat(cat(e, k ? " " : ""), ROOT_NAME[(root + d) % 12u]); k++; }
        cat(num(cat(e, ": "), k, 0), " NOTES.");
        return b;
    }
    }
}
static void vl_pic(int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint32_t root, m, d;
    if (vl_lib != LIB_SCALE && vl_lib != LIB_MOOD && vl_lib != LIB_WSCALE) { pic_slot(vl_t, vl_kind, vl_idx, x, y, w, h); return; }   /* (the module, as it plays) */
    m = vl_mood(vl_order()[pk_u() % vl_n()], &root);
    (void)w;
    for (d = 0; d < 12u; d++) {                         /* an octave from the root: its notes lit */
        int32_t bx = x + 4 + (int32_t)d * 19, on = m < NSCALE && (mood_mask(m) >> d & 1u);
        if (on) box(bx, y + 6, 16, h - 20, d ? C1 : C0); else frame(bx, y + 6, 16, h - 20, C2);
        say(bx + (ROOT_NAME[(root + d) % 12u][1] ? 2 : 5), y + h - 10, ROOT_NAME[(root + d) % 12u], on ? C0 : C2);
    }
}
