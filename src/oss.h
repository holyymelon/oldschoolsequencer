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

/* ---- the sequencer ---- */
#define POOL 64u                                        /* modules, shared by all lanes */
#define NLANE 16u
#define MAXCHAIN 12u                                    /* modules in one lane */
#define NSTEP 16u
#define MAXEV 4u                                        /* notes on one step of one lane */
#define REST 255u

enum { M_NONE, M_STEPS, M_EUCLID, M_CHANCE, M_TRANSPOSE, M_QUANT, M_NTYPES };
enum { K_NONE, K_WRITTEN, K_CHANGED, K_DROPPED, K_ADDED };   /* what happened to a step's note */
enum { DEST_OFF, DEST_VOICE, DEST_N };
enum { VIEW_LIST, VIEW_GRID, VIEW_BARS, VIEW_ROLL, VIEW_N };

typedef struct {
    uint8_t type;                                       /* M_*, M_NONE: free */
    uint8_t p[8];                                       /* parameters, stored as value - lo (see MODS) */
    uint8_t st[64];                                     /* its own data: STEPS keeps its 16 notes, velocities, gates here */
} mod_t;

typedef struct {
    uint8_t n, chain[MAXCHAIN];                         /* the modules, in order: indices into pool */
    uint8_t len, div, dest, mute;                       /* steps 1..16, clock divider 1..8, DEST_*, muted */
} lane_t;

typedef struct { uint8_t written, played, kind, by; } disp_t;   /* a step as it last played (or would play) */

typedef struct {
    const char *name, *abbr, *about;                    /* "EUCLID", "EUC", one line on what it does */
    uint8_t source;                                     /* makes notes (else it shapes them) */
    uint8_t np;
    struct { const char *name; int16_t lo, hi, def; uint8_t fmt; } p[8];
} mod_info_t;
enum { F_NUM, F_NOTE, F_SIGNED, F_EUC_MODE, F_ROOT, F_SCALE, F_PCT };

extern const mod_info_t MODS[M_NTYPES];
extern mod_t pool[POOL];
extern lane_t lanes[NLANE];
extern disp_t disp[NLANE][NSTEP];
extern volatile uint8_t pos[NLANE];                     /* the step each lane played last */
extern volatile uint8_t running;
extern struct oss_set { uint8_t tempo, clock, view, swing; } set;   /* tempo 40..240, clock 0 INT 1 USB */

void seq_init(void);                                    /* the default set, or the saved one */
void seq_advance(uint32_t n);                           /* render: n frames have passed */
void seq_play(void);                                    /* main loop */
void seq_stop(void);
void seq_midi_rt(uint32_t st);                          /* main loop: a realtime message from USB */
void seq_preview(void);                                 /* main loop: disp from the lanes as written */
int seq_insert(uint32_t lane, uint32_t at, uint32_t type);   /* 0 done, -1 the pool or the lane is full */
void seq_remove(uint32_t lane, uint32_t at);
void seq_set_type(uint32_t lane, uint32_t at, uint32_t type);
int32_t mod_get(const mod_t *m, uint32_t i);            /* parameter i as its value (lo..hi) */
void mod_set(mod_t *m, uint32_t i, int32_t v);          /* clamped */
mod_t *lane_steps(uint32_t lane);                       /* the lane's first STEPS module, or 0 */
uint32_t pool_used(void);
int seq_save(void);                                     /* 0 saved */
int seq_load(void);
const char *note_name(uint32_t p, char *buf);           /* "C-3", "C#3"; REST: "---" */
const char *fmt_value(const mod_info_t *mi, uint32_t i, int32_t v, char *buf);

/* ---- the screens ---- */
void ui_init(void);
void ui_event(uint32_t ev, int32_t arg);
void ui_draw(uint32_t full);
void ui_key(uint32_t key, uint32_t vel);                /* a note in (keys or MIDI): play it, record it */
#endif
