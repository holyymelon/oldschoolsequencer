/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL: what the voice (oss_voice.c), the sequencer (oss_seq.c), the screens (oss_ui.c) and the module
 * (oss.c) share. render() runs in the audio interrupt, everything else in the main loop; what both touch is
 * volatile, one writer each, or bytes whose half-done state is harmless. */
#ifndef OSS_H
#define OSS_H
#include "hb_module.h"

extern const hb_host_t *H;

/* ---- the voice ---- */
enum {
    P_SAW, P_PULSE, P_SUB, P_NOISE,                     /* OSC */
    P_PW, P_PWM, P_SUBOCT, P_LEVEL,                     /* PULSE */
    P_CUTOFF, P_RES, P_ENVAMT, P_KEYTRK,                /* FILTER */
    P_ATTACK, P_DECAY, P_SUSTAIN, P_RELEASE,            /* ENV */
    P_LFORATE, P_LFOFLT, P_GLIDE, P_VCA,                /* MOD */
    NP
};
#define NPAGE 5u
extern const uint8_t DEF[NP];
extern volatile uint8_t P[NP];
extern const char *const PAGE_NAME[NPAGE];
extern const char *const PARAM_NAME[NP];
extern volatile uint8_t now_note, now_gate, played;    /* what plays now, for the screens */

#define BLK 16u                                         /* frames between control updates */
void voice_block(int32_t *out, uint32_t n);             /* render: n <= BLK frames */
uint32_t voice_idle(void);
void voice_seq_on(uint32_t key);                        /* render only */
void voice_seq_off(void);                               /* render only */
void voice_key(uint32_t key, uint32_t vel);             /* main loop only */
void voice_keys_off(void);                              /* main loop only */

/* ---- the sequencer (design 2: tracks) ---- */
#define NTRACK 8u
#define MAXSTEP 128u
#define NRH 3u                                          /* rhythm modules in a track */
#define NPI 3u                                          /* pitch modules */
#define NFX 4u                                          /* FX */
#define REST 255u

/* module types, by kind (0: empty) */
enum { R_NONE, R_STEPS, R_EUCLID, R_RANDOM, R_NTYPES };
enum { P_NONE, P_STEPS, P_RANDOM, P_NTYPES };
enum { F_NONE, F_CHANCE, F_SHIFT, F_SCALE, F_NTYPES };
enum { KIND_RH, KIND_PI, KIND_FX };
/* links: between a stack's module and the one before it */
enum { L_OR, L_AND, L_XOR, L_NOT, L_FLIP, L_RN };       /* rhythm */
enum { L_ADD, L_ALT, L_PICK, L_PFLIP, L_PN };           /* pitch */
/* WHEN an FX acts */
enum { W_ON, W_SOMETIMES, W_EVERY, W_FILL, W_ALT, W_N };
enum { K_NONE, K_WRITTEN, K_CHANGED, K_DROPPED, K_ADDED };   /* what happened to a step's note */
enum { DEST_OFF, DEST_VOICE, DEST_N };
enum { VIEW_LIST, VIEW_GRID, VIEW_BARS, VIEW_ROLL, VIEW_N };

typedef struct {
    uint8_t type;                                       /* by kind; 0: empty */
    uint8_t p[8];                                       /* knobs, stored as value - lo */
    uint8_t link, cross, amount;                        /* the link to the module before it: type, both ways, FLIP's % */
    uint8_t when, every, chance;                        /* FX only: WHEN, its N, its % */
    uint8_t bits[MAXSTEP / 8u];                         /* rhythm: random bits / FLIP mask */
    uint8_t notes[MAXSTEP];                             /* pitch: random notes / FLIP overrides (REST: none) */
} slot_t;

typedef struct {
    uint8_t len, div, dest, mute;                       /* steps 1..128, divider 1..8, DEST_*, muted */
    slot_t rh[NRH], pi[NPI], fx[NFX];
    uint8_t note[MAXSTEP], vel[MAXSTEP], gate[MAXSTEP];  /* the track's STEPS: what the keys write */
} track_t;

typedef struct { uint8_t written, played, kind, by; } disp_t;   /* a step as it last played (or would play) */

typedef struct {
    const char *name, *about;                           /* at most 7 letters; one line on what it does */
    uint8_t np;
    struct { const char *name; int16_t lo, hi, def; uint8_t fmt; } p[8];
} mod_info_t;
enum { F_NUM, F_NOTE, F_SIGNED, F_ROOT, F_SCALE_N, F_PCT, F_PMODE };

extern const mod_info_t RH_INFO[R_NTYPES], PI_INFO[P_NTYPES], FX_INFO[F_NTYPES];
extern const char *const RLINK_NAME[L_RN], *const PLINK_NAME[L_PN], *const WHEN_NAME[W_N];
extern track_t tracks[NTRACK];
extern disp_t disp[NTRACK][MAXSTEP];
extern volatile uint8_t pos[NTRACK];                    /* the step each track played last */
extern volatile uint8_t running, fill_on;
extern struct oss_set { uint8_t tempo, clock, view, swing, ntracks; } set;

const mod_info_t *slot_info(uint32_t kind, uint32_t type);
slot_t *slot_of(uint32_t t, uint32_t kind, uint32_t i);
uint32_t stack_size(uint32_t kind);
uint32_t stack_used(uint32_t t, uint32_t kind);        /* modules in the stack (they sit at the front) */
uint32_t ntypes(uint32_t kind);
int32_t slot_get(const slot_t *s, uint32_t kind, uint32_t i);
void slot_set(slot_t *s, uint32_t kind, uint32_t i, int32_t v);
void slot_type(uint32_t t, uint32_t kind, uint32_t i, uint32_t type);   /* type 0: removes it, the rest move up */
int slot_add(uint32_t t, uint32_t kind);                /* the stack's first free slot, a default type; -1 full */
uint32_t track_len(uint32_t t);
void rhythm_preview(uint32_t t, uint32_t k, uint8_t *out, uint32_t n);   /* rhythm module k's hits, as written */

void seq_init(void);                                    /* the default set, or the saved one */
void seq_advance(uint32_t n);                           /* render: n frames have passed */
void seq_play(void);                                    /* main loop */
void seq_stop(void);
void seq_midi_rt(uint32_t st);                          /* main loop: a realtime message from USB */
void seq_preview(void);                                 /* main loop: disp from the tracks as written */
int seq_save(void);                                     /* 0 saved */
int seq_load(void);
const char *note_name(uint32_t p, char *buf);           /* "C3", "C#3"; REST: "--" */
const char *fmt_value(const mod_info_t *mi, uint32_t i, int32_t v, char *buf);

/* ---- the screens ---- */
void ui_init(void);
void ui_event(uint32_t ev, int32_t arg);
void ui_draw(uint32_t full);
void ui_key(uint32_t key, uint32_t vel);                /* a note in (keys or MIDI): play it, record it */
#endif
