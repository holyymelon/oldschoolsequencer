/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's engine, inside: what the modules (oss_mods.c) and the sequencer (oss_seq.c) share.
 *
 * A step makes a set of notes. The rhythm stack says whether it plays, the pitch stack which note, and the FX turn
 * that note into notes: dropped, moved, repeated inside the step, made into a chord, echoed later. Each note has a
 * time inside (or after) its step and a length, in 1/48 of a step, and goes to the scheduler; the voices play it. */
#ifndef OSS_ENG_H
#define OSS_ENG_H
#include "oss.h"

#define MAXN 12u                                        /* notes a step can make */
#define N_ACCENT 1u
#define N_SLIDE 2u
#define N_POLY 4u                                       /* a voice of its own (a chord's, an echo's): it cuts nothing */
#define N_MUTE 8u                                       /* heard by the other tracks, not played (HOCKET: not its turn) */
#define TICKS 48u                                       /* a step, in note times */

typedef struct { uint8_t pitch, vel, gate, flags, lockc, lockd; uint16_t at; } note_t;   /* gate, at: 1/48 step */
typedef struct { uint32_t n; note_t nt[MAXN]; } notes_t;
uint32_t song_step(uint32_t t, notes_t *n);             /* (OLDSCHOOL) a step's notes in an entry's ENDING (oss_scene.c) */
typedef struct {                                        /* gate: 1/16 of a step; note: a drum's (MAPS ALL), else REST */
    uint8_t hit, vel, gate, note;
    uint8_t late, nmore, more_at[3], more_vel[3];       /* off the grid: how late (1/48 step); more hits in the step */
} rh_out_t;

typedef struct ctx_s {                                     /* what a module sees of the step being played */
    uint32_t t, pos, st, h, pass, len, preview;         /* pos: the playhead; st: the step it plays (PATH...) */
    track_t *tr;
    uint32_t dropped;                                   /* a note dropped at this step (by a link or an FX): its pitch */
    uint32_t last;                                      /* the track's last played pitch */
    uint32_t nextra, extra_of;                          /* a pitch module's chord: its other notes, and its own note */
    uint8_t extra[4], xvel[4], pvel;                    /* (and how loud each, its own: % of the hit's; 0: as loud) */
} ctx_t;

/* dice: the audio interrupt's, and the main loop's */
uint32_t rnd(void);
uint32_t urnd(void);
extern uint8_t dice_own;
void kit_blank(void);
void seq_blank_track(uint32_t t);
uint32_t urnd_at(uint32_t v);                           /* its state as v (0: only read); as it was */
static inline uint32_t chance(uint32_t pct) { return rnd() % 100u < pct; }

/* a slot's bits (a rhythm's FLIP mask, a random rhythm's dice) */
int bit(const slot_t *s, uint32_t i);
void flip(slot_t *s, uint32_t i);
void put_bit(slot_t *s, uint32_t i, int on);

uint32_t quantize(uint32_t p, uint32_t root, uint32_t scale);
uint32_t clamp_note(int32_t p);
int32_t knob_of(const ctx_t *c, const slot_t *s, uint32_t kind, uint32_t i);   /* as played: routes, macros */
#ifdef RECESS                                           /* RECESS's own modules (recess/rcs_mods.c): 1, it was one */
int rcs_rh(ctx_t *c, slot_t *s, rh_out_t *o);
int rcs_fx(ctx_t *c, slot_t *s, notes_t *n);
void rcs_pass(ctx_t *c, uint32_t kind, slot_t *s);
#endif

/* the modules (oss_mods.c) */
rh_out_t rh_run(ctx_t *c, slot_t *s);
uint32_t pi_run(ctx_t *c, slot_t *s);                   /* REST: none */
int rh_fun(ctx_t *c, slot_t *s, rh_out_t *o);            /* the fifth lot (oss_fun.c): 0, not one of them */
uint32_t pi_fun(ctx_t *c, slot_t *s);                   /* (REST: not one of them) */
uint32_t pi_fun_base(const slot_t *s);
void fx_fun(ctx_t *c, slot_t *s, notes_t *n);
uint32_t pi_base(const slot_t *s);                      /* the note ADD and PICK measure from */
void fx_note(ctx_t *c, slot_t *s, uint32_t k, notes_t *n);
int fx_on_rests(uint32_t type);                         /* it can add a note where there is none */
int fx_is_order(uint32_t type);                         /* it chooses which step plays (PATH, ROTATE...) */
uint32_t fx_order(ctx_t *c, slot_t *s, uint32_t st);
uint32_t fold_range(uint32_t p, uint32_t oct);          /* RANGE: into so many octaves round C4 (0: as it is) */
uint32_t mk_hash(uint32_t a, uint32_t b, uint32_t c);   /* LOCK's dice: the same for the same a, b, c */
uint32_t fx_pstep(ctx_t *c, slot_t *s, uint32_t pst);   /* which step's note plays (MIRROR: backwards) */
void slot_pass(ctx_t *c, uint32_t kind, slot_t *s);     /* render: a pass of its track begins */
void slot_init(slot_t *s, uint32_t kind, uint32_t type);   /* main loop: what it starts with, beyond its knobs */
void mods_reset(void);                                  /* render, from the top: the modules' own memory */

/* the engine's, for the modules (oss_seq.c) */
#define NHEARD 256u
extern uint32_t eng_tick;                               /* 16ths since PLAY */
extern uint8_t last_pitch[NSEQ];                        /* each track's (and lane's) last note */
/* a module that hears another (FOLLOW, CANON, DUCK, HOCKET...): its TRACK knob, the one it hears. RECESS: a LANE, its lanes
 * heard as tracks are; HX: the knob's value as a row of heard[] (and a sequence) */
#ifdef RECESS
#define NHR NSEQ
#define HX(x) (NTRACK + (uint32_t)(x) % NLANE)
#else
#define NHR NTRACK
#define HX(x) ((uint32_t)(x) % NTRACK)
#endif
extern uint8_t heard[NHR][NHEARD], heard_vel[NHR], heard_acc[NHR];      /* what each played at each 16th (REST: nothing), the last 256 */
extern uint32_t heard_cnt[NHR];                         /* how many notes each has played (HOCKET's turns) */
int mod_hears(uint32_t kind, uint32_t type);
/* oss_fx.c: the shared delay, reverb and chorus (render); l, r: the mix, in and out; d, rv, ch: the sends */
RAMCODE void fx_block(float *l, float *r, const float *d, const float *rv, const float *ch, uint32_t n);
void stutter_block(float *l, float *r, uint32_t n);
void stutter_rec(void);                                 /* render, either core: the last block's mix, kept for it */
    /* render, core 0: PERFORM's STUTTER, REVERSE, HALF, on the mix */
float seq_since(void);                                  /* samples since the last 16th */
uint32_t stutter_len(void);
uint32_t fx_idle(void);                                 /* nothing rings on */
void fx_init(void);
void fx_clear(void);                                    /* every tail, gone */
void fx_setup(void);                                    /* render: the knobs and the tempo, before fx_block */
float seq_sixteenth(void);                              /* samples in a 16th at the tempo (no swing) */
/* oss_more.c: LIFE, CELLS, ANT, MAPS, BYTES, TOMBOLA, EVOLVE, SHADOW, MARKOV, ENDLESS, GROW, CHAOS, XY */
int rh_more(ctx_t *c, slot_t *s, rh_out_t *o);
uint32_t pi_more(ctx_t *c, slot_t *s);
uint32_t pi_more_base(const slot_t *s);
uint32_t order_more(ctx_t *c, slot_t *s, uint32_t st);
void pass_more(ctx_t *c, uint32_t kind, slot_t *s);
void init_more(slot_t *s, uint32_t kind, uint32_t type);            /* (oss_mods.c) it listens to another track */

/* the key and the chord (GLO > THE KEY; CHORDS, TONNETZ) */
extern uint8_t key_now;                                 /* the key's root now (it may walk) */
extern uint16_t chord_mask;                             /* the chord now: bit pc */
uint16_t key_mask(void);                                /* the key's notes now: bit (pc - key_now) */
uint32_t degree_move(uint32_t p, int32_t k);            /* k notes of the key up (or down) from p */
uint32_t chord_move(uint32_t p, int32_t k);             /* k of the chord's notes (oss_play.c) */
void chords_tick(uint32_t tick);                        /* render: the chord at this 16th (oss_mods.c) */
uint32_t quantize_mask(uint32_t p, uint32_t root, uint32_t mask);
extern uint8_t fx_pass_on[NSEQ][NFX];
/* oss_mods.c, for the chord modules: another track's note (REST: none; _note: never a rest), the chord's root at a 16th */
uint32_t mod_heard(const ctx_t *c, uint32_t x, uint32_t back);
uint32_t mod_heard_note(const ctx_t *c, uint32_t x);
uint32_t chord_root_at(uint32_t tick);
/* oss_chord.c: LISTEN, VOICE, BASSIST, COUNTER, MOTIF; the ARP; DUCK, GROOVE */
int chord_listen(uint32_t *mask, uint32_t *root);       /* the first LISTEN with a chord: 1 */
void listen_tracks(uint32_t tick);                      /* render, each beat: LISTEN on the tracks */
void listen_tick(uint32_t tick);                        /* render, each 16th: LISTEN's CHANGE and FORGET */
void listen_rtfs(const slot_t *s, int32_t base, int32_t *q);
void voice_lead(void);                                  /* the voices, to the chord now */
uint32_t pi_chord(ctx_t *c, slot_t *s);
void fx_arp(ctx_t *c, slot_t *s, notes_t *n);
void fx_chord(ctx_t *c, slot_t *s, notes_t *n);
/* oss_play.c: BOUNCE, TUPLET, SIEVE, FRACTAL; SHEPARD, TENSION, TWELVE, GRAVITY; REPEAT, HOCKET, ACCENTS, SPEED */
int rh_play(ctx_t *c, slot_t *s, rh_out_t *o);
uint32_t pi_play(ctx_t *c, slot_t *s);
uint32_t pi_play_base(const slot_t *s);
void fx_play(ctx_t *c, slot_t *s, notes_t *n);
void init_play(slot_t *s, uint32_t kind, uint32_t type);
void play_reset(void);                                  /* render, from the top: REPEAT's memory */
int speed_ratio(const slot_t *s, uint32_t *num, uint32_t *den);   /* SPEED: steps per step, num / den */
#endif
