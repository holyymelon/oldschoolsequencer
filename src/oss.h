/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL: what the voice (oss_voice.c), the sequencer (oss_seq.c), the screens (oss_ui.c) and the module
 * (oss.c) share. render() runs in the audio interrupt, everything else in the main loop; what both touch is
 * volatile, one writer each, or bytes whose half-done state is harmless. */
#ifndef OSS_H
#define OSS_H
#include "hb_module.h"

/* code kept in RAM (fm1-dock's .ram_text, 16 KiB, away from the flash cache): the render's inner loops. A call from
 * flash into it, or from it out to flash, goes through a pointer (FAR): the two are beyond each other's reach */
#ifdef OSS_TEST
#define RAMCODE
#define FAR(fn) (fn)
#else
#define RAMCODE __attribute__((section(".ram_text")))
static inline __attribute__((always_inline)) void *oss_far(void *p) { void *volatile q = p; return q; }   /* (HB_FAR's, */
#define FAR(fn) ((__typeof__(&fn))oss_far((void *)&fn))                                           /*  never a call) */
#endif

extern const hb_host_t *H;
#ifdef OSS_PROF
/* (the profiling build, -DOSS_PROF: where a block's time went, in ticks; oss.c logs the worst block's every 4 s) */
enum { P_SEQ, P_V0, P_FX, P_FXC, P_JOB, P_MOD, P_WAIT, P_MIX, P_ON1, P_N };
extern volatile uint32_t prof_c[P_N];
#endif

/* RECESS (docs/RECESS.md): the drum sequencer built from these files with -DRECESS (recess/module.cfg) */
#ifdef RECESS
#define OSS_NAME "RECESS"
#else
#define OSS_NAME "OLDSCHOOL"
#endif

/* ---- the voices: one per track, each with its track's own sound (tracks[t].snd) ---- */
/* a track's sound: 64 knobs, 0..127 (a list: its index). 0-15 every engine's, 16-63 the engine's own (oss_sound.c) */
#define NS 64u
enum {
    S_ENGINE, S_LEVEL, S_PAN, S_VELO, S_TUNE, S_FINE, S_GLIDE, S_DRIVE,
    S_CRUSH, S_LOFI, S_DELAY, S_REVERB, S_CHORUS, S_PRESET, S_DRIFT, S_TAPE,   /* (PRESET: 1.. a factory sound, 64.. one of yours) */
};
#define S_GRAINS 62u                                    /* (GRAINS' send, gone 16 December 2026: the byte kept, unread) */
enum { E_ANALOG, E_FM, E_DRUMS, E_SWARM, E_RESON, E_TEXTURE, E_WAVE, E_CHIP, E_WEST, E_PHASE, E_ORGAN, E_N };
#define S_MORPH 63u                                     /* every engine's last knob: how far toward the track's OTHER sound */
/* SWARM and WAVETABLE are ANALOG with other oscillators: the same filter, envelopes and LFOs, in the same places */
enum { W_VOICES = 20, W_DETUNE, W_WIDTH, W_MOTION };    /* SWARM: OSC 1's knobs (16-19), then the swarm's */
enum { T_TABLE = 16, T_POS, T_OFFSET = 21 };            /* WAVETABLE: A_SUB, A_NOISE, A_TUNE2, A_DETUNE2, A_MIX as ANALOG's */
enum { P_WAVE1 = 16, P_AMT1, P_WAVE2 = 20, P_AMT2, P_SWEEP = 25 };   /* PHASE DISTORTION: ANALOG's, its oscillators Casio's;
                                                         * SWEEP: the filter's envelope on both AMOUNTs (A_SYNC's place) */
enum { PW_SAW, PW_SQUARE, PW_PULSE, PW_DSINE, PW_SAWPULSE, PW_RES1, PW_RES2, PW_RES3, PW_N };
enum { A_RING = 48, A_FM, A_FMENV };                    /* ANALOG, WAVETABLE, PHASE: OSC 2 on OSC 1 (0: none, as before) */
enum { FT_LOW12, FT_LOW24, FT_HIGH, FT_BAND, FT_LADDER, FT_COMB, FT_NOTCH, FT_N };   /* (A_FTYPE: the first four as ever) */
enum { WC_WAVE = 16, WC_RATIO, WC_FINE, WC_FM, WC_FOLD, WC_SYMM, WC_FOLDENV, WC_FMENV, WC_MODE, WC_DECAY, WC_COLOR };   /* WEST
                                                         * COAST; A_AA-A_AR the gate's held envelope, LFO 1 as ANALOG's */
enum { WM_PING, WM_HELD, WM_N };
enum { OR_BAR = 16, OR_PERC = 25, OR_PDECAY, OR_PLEVEL, OR_CLICK, OR_VIB, OR_OVER, OR_TONE, OR_SPEED, OR_INERTIA, OR_DEPTH,
       OR_WIDTH };                                       /* ORGAN: nine drawbars (16' .. 1', 0-8); A_AA-A_AR its envelope */
enum { OP_OFF, OP_SECOND, OP_THIRD, OP_N };
enum { OV_OFF, OV_V1, OV_V2, OV_V3, OV_C1, OV_C2, OV_C3, OV_N };
enum { OS_OFF, OS_SLOW, OS_FAST, OS_N };
enum { R_MODEL = 16, R_EXCITER, R_DECAY, R_BRIGHT, R_DAMP, R_HARD, R_POS, R_NOISE, R_STRETCH, R_WIDTH };   /* RESONATOR */
enum { CP_WAVE = 16, CP_ARP, CP_SPEED, CP_SWEEP, CP_VIB, CP_FADE, CP_RELEASE };   /* CHIP: a Game Boy's channel */
enum { CW_P12, CW_P25, CW_SQUARE, CW_TRI, CW_SAW, CW_ORGAN, CW_NOISE, CW_METAL, CW_N };
enum { TX_COLOR = 16, TX_DENSITY, TX_TONE, TX_AIR, TX_CHORD, TX_RES, TX_WIDTH, TX_MOTION, TX_WANDER, TX_GUSTS };      /* TEXTURE */
/* (RESONATOR and TEXTURE: the amp's envelope at A_AA-A_AR, LFO 1 at A_L1RATE-A_L1CUT, as ANALOG's) */
enum { RM_STRING, RM_BAR, RM_BELL, RM_BOWL, RM_GLASS, RM_MEMBRANE, RM_TUBE, RM_CHORD, RM_N };
enum { RX_MALLET, RX_PLUCK, RX_BOW, RX_BREATH, RX_N };
enum { TC_WHITE, TC_PINK, TC_RUMBLE, TC_DUST, TC_N };
enum { TB_ONE, TB_OCTAVES, TB_FIFTHS, TB_MAJOR, TB_MINOR, TB_SUS, TB_CLUSTER, TB_OPEN, TB_N };
enum {                                                  /* ANALOG */
    A_WAVE1 = 16, A_SHAPE1, A_SUB, A_NOISE, A_WAVE2, A_SHAPE2, A_TUNE2, A_DETUNE2,
    A_MIX, A_SYNC, A_FTYPE, A_FDRIVE, A_CUTOFF, A_RES, A_FENV, A_KEY,
    A_FA, A_FD, A_FS, A_FR, A_AA, A_AD, A_AS, A_AR,
    A_L1RATE, A_L1WAVE, A_L1PITCH, A_L1CUT, A_L2RATE, A_L2AMP, A_L2SHAPE, A_L2MIX,
};
enum {                                                  /* FM: 4 operators, OP k's knobs at F_OP + 4k */
    F_ALGO = 16, F_FEEDBACK, F_BRIGHT, F_TOUCH, F_OP,
    F_AA = 36, F_AD, F_AS, F_AR, F_LRATE, F_VIB, F_SWEEP, F_BLOOM,
};
enum { FO_RATIO, FO_FINE, FO_LEVEL, FO_DECAY };
enum { D_DRUM = 16, D_TUNE, D_DECAY, D_TONE, D_SNAP, D_PUNCH,   /* DRUMS */
#ifdef RECESS                                           /* RECESS: a lane's filter, choke group, PUMP amount, MACROS on */
       D_FTYPE, D_CUTOFF, D_RESO, D_CHOKE, D_PUMP, D_MACRO,
       D_M0, D_M1, D_M2, D_M3, D_M4, D_M5,              /* a drum machine's own knobs (recess/rcs_mach.c: each its meaning) */
       D_LKIND, D_LLEVEL, D_LTUNE, D_LDECAY,            /* the LAYER: what, how loud, its pitch or colour, how long */
       D_M6, D_M7, D_M8, D_M9, D_M10,                   /* a machine's pages 3 and 4: its MODEL (most), the knobs that shape it */
#else
       D_KIT,                                           /* OLDSCHOOL: whose drums (0 PLAIN: as before; oss_voice.c's KV) */
#endif
};
#ifndef RECESS
enum { KT_PLAIN, KT_808, KT_909, KT_606, KT_ELECTRO, KT_ACOUSTIC, KT_DUSTY, KT_DEEP, KT_MINIMAL, KT_INDUSTRIAL, KT_GLITCH, KT_TRIBAL, KT_N };
#endif
enum { DR_KICK, DR_SNARE, DR_HAT, DR_CLAP, DR_TOM, DR_KIT, DR_OHAT, DR_RIM, DR_COWBELL, DR_CYMBAL, DR_BLIP, DR_METAL,   /* (HAT: closed) */
       /* hand percussion, machine classics, acoustic-ish */
       DR_SHAKER, DR_CONGA, DR_BONGO, DR_CLAVE, DR_TAMB, DR_909HAT, DR_909RIDE, DR_BOOM, DR_80SNARE, DR_BRUSH, DR_FELT,
       DR_BELL, DR_SKIN,
#ifdef RECESS
       DR_MHATS, DR_MSHAKER, DR_MCYMBAL, DR_MSNARE, DR_MKICK, DR_MCLAP, DR_MTOM, DR_MPERC,   /* the drum machines */
       DR_MXHATS, DR_MXPERC,                            /* (MUTANT HATS, MUTANT PERC: each hit a new sound) */
       DR_MBASS,                                        /* (BASS: notes, an octave under the step's) */
       DR_MNOISE, DR_MVOX, DR_MGLITCH,                  /* (NOISE FX; VOX: notes, sung; GLITCH: each hit a new glitch) */
#endif
       DR_N };
#ifdef RECESS
#define NMACH 14u                                       /* (DR_MHATS ..: recess/rcs_mach.c, their sound recess/rcs_drum.inc) */
#define IS_MACH(d) ((d) >= DR_MHATS && (d) < DR_MHATS + NMACH)
#define IS_MUTANT(d) ((d) == DR_MXHATS || (d) == DR_MXPERC || (d) == DR_MGLITCH)   /* (each hit from a seed: LOCK, KEEP) */
#define IS_BASS(d) ((d) == DR_MBASS)
#define IS_NOTES(d) ((d) == DR_MBASS || (d) == DR_MVOX)   /* (lanes that play notes: GLO > KEY, the keys, SLIDE, HOLD) */
enum { BM_SUB, BM_808, BM_ACID, BM_FM, BM_REESE, BM_N };   /* BASS's MODELs */
enum { NM_CRACKLE, NM_IMPACT, NM_ZAP, NM_N };            /* NOISE FX's */
enum { GM_ANY, GM_BITS, GM_BUZZ, GM_MODEM, GM_STUTTER, GM_N };   /* GLITCH's (ANY: each hit its own) */
enum { VW_AH, VW_EH, VW_EE, VW_OH, VW_OO, VW_N };      /* VOX's vowels */
enum { VS_NONE, VS_H, VS_T, VS_K, VS_SH, VS_N };        /* and how a note starts */
#define BASS_DOWN 12                                    /* (a BASS lane sounds its step's note an octave under: 48 is C2) */
/* the mutants: WILD, LOCK and KEEP in slots no other machine knob of theirs uses */
#define D_WILD D_M5
#define D_LOCK D_SNAP
#define D_KEEP D_PUNCH
enum { KEEP_STEPS, KEEP_ONE, KEEP_N };

enum { LK_NONE, LK_BODY, LK_NOISE, LK_CLICK, LK_METAL, LK_N };   /* the LAYER's kinds */
#endif
#define TX(s) s                                        /* a long text: tools/pack_text.py packs it at build time (oss_ui.c: tx_get) */
enum { SF_NUM, SF_PCT, SF_BI, SF_SEMI, SF_CENTS, SF_LIST, SF_ONOFF, SF_PAN, SF_TIME };   /* TIME: an envelope's, 1 MS .. 30 S */
typedef struct { const char *name; uint8_t fmt, hi; const char *const *list; } sp_t;   /* a sound knob: 0..hi */
typedef struct { const char *name, *about; uint8_t p[4], pic; } spage_t;   /* a page: 4 knobs (255: none), a picture */
enum { PIC_SOUND, PIC_WAVE1, PIC_WAVE2, PIC_MIX, PIC_FILTER, PIC_FENV, PIC_AENV, PIC_LFO1, PIC_LFO2, PIC_PLAY,
       PIC_ALGO, PIC_OP, PIC_DRUM, PIC_HIT, PIC_FX, PIC_SENDS, PIC_SWARM, PIC_MODES, PIC_BANDS, PIC_TABLE, PIC_MORPH, PIC_CHIP,
       PIC_CROSS, PIC_PD, PIC_WEST, PIC_GATE, PIC_BARS, PIC_ROTARY };
const sp_t *sound_param(uint32_t engine, uint32_t i);
const spage_t *sound_pages(uint32_t engine, uint32_t *n);
const spage_t *lane_pages(uint32_t *n);                 /* a drum lane's sound, on ENV */
const char *sound_value(uint32_t engine, uint32_t i, uint32_t v, char *buf);
const char *engine_name(uint32_t e);                    /* an engine's name in full (the knob's: PHASE) */
void sound_engine(uint8_t *snd, uint32_t engine);       /* the engine's first sound, its sends and level kept */
uint32_t sound_npresets(void);
uint32_t sound_valid(uint32_t pv);                      /* a sound's PRESET one of the factory sounds PRESETS goes through */
char *sound_line(const uint8_t *snd, char *b);          /* a sound in a line, from its knobs (b: 160 characters) */
const char *sound_preset_name(uint32_t i);
void sound_preset(uint8_t *snd, uint32_t i);            /* a factory sound */
void sound_init(void);                                  /* (which knobs are lists, per engine: MORPH switches them halfway) */
uint32_t sound_is_list(uint32_t engine, uint32_t i);
uint32_t sound_dice(uint8_t *snd, const uint8_t *knobs, uint32_t n, uint32_t keep, uint32_t (*rnd)(void));
void sound_nudge(uint8_t *snd, uint32_t amt, uint32_t (*rnd)(void));   /* (GENERATE) its tone knobs moved a little */
                                                        /* knobs (n of them) rolled anywhere musical, each kept keep% of the
                                                         * time; how many it rolled */
uint32_t sound_engine_of(uint32_t i);                   /* a factory sound's engine */
enum { PK_BASS, PK_LEAD, PK_KEYS, PK_PAD, PK_AMBIENT, PK_DRUMS, PK_CHIP, PK_N };   /* the factory sounds' kinds, in PRESETS' order */
extern const char *const KIND_NAME[PK_N];
uint32_t sound_kind(uint32_t i);
uint32_t sound_order(uint32_t pos);                     /* the factory sound at PRESETS' place pos (kind by kind) */
uint32_t sound_pos(uint32_t i);                         /* and its place */
#ifdef RECESS
#define NPRESET_MAX 79u                                 /* (a sound's PRESET: 1..63 a factory sound, 64.. one of yours, 112..127
                                                         * the factory's 64th on; RECESS: 128.. a drum machine's) */
static inline uint32_t preset_code(uint32_t i) { return i < 63u ? i + 1u : 112u + (i - 63u); }   /* factory sound i's PRESET */
static inline uint32_t preset_idx(uint32_t v) { return v >= 1u && v <= 63u ? v - 1u : v >= 112u && v <= 127u ? v - 49u : 0xFFu; }   /* its
                                                         * factory sound (0xFF: none) */
#else
#define NPRESET_MAX 207u                                /* (OLDSCHOOL: and 128..255 the factory's 80th on) */
static inline uint32_t preset_code(uint32_t i) { return i < 63u ? i + 1u : i < 79u ? 112u + (i - 63u) : 128u + (i - 79u); }
static inline uint32_t preset_idx(uint32_t v)
{
    return v >= 1u && v <= 63u ? v - 1u : v >= 112u && v <= 255u ? v - 49u : 0xFFu;
}
#endif
#define NMINE 48u
void mine_scan(void);                                   /* main loop: your own sounds' slots, from the banks */
uint32_t mine_used(uint32_t s);
uint32_t mine_from(uint32_t s);                         /* the factory sound it came from + 1 (0: none) */
int mine_load(uint32_t s, uint8_t *snd);                /* 0: snd is slot s's (its PRESET: 64 + s) */
int mine_save(uint32_t s, const uint8_t *snd, const uint8_t *oth, uint32_t how);   /* (with its OTHER); stalls ~100 ms */
int mine_clear(uint32_t s);
uint32_t mine_engine(uint32_t s);
/* MORPH: each track's OTHER sound (the same engine as its own), and how it came: picked, taken, rolled */
enum { OH_NONE, OH_PICKED, OH_TAKEN, OH_ROLLED };
#ifdef RECESS
extern uint8_t other_snd[1][NS], other_how[1];         /* (1: NTRACK) */
#else
extern uint8_t other_snd[8][NS], other_how[8];         /* (8: NTRACK) */
#endif
int mine_other(uint32_t s, uint8_t *snd, uint8_t *how); /* slot s's OTHER, if it has one (0) */
uint32_t sound_preset_of(const char *name);            /* (its number; the demo's sounds) */
extern const float FM_RATIO[18];
float osc_shape(uint32_t wave, float t, float shape);   /* one oscillator, no band limit (the screen's drawings) */
extern volatile uint8_t now_note[], now_gate[], played[];   /* what each track's voices play now, for the screens */
extern volatile uint32_t voice_count[];                /* notes each track has started (the tests count them) */
extern volatile uint8_t last_vel[], last_gate[];       /* each track's last note: its velocity, its length (1/48 step) */

#ifndef BLK
#ifdef RECESS
#define BLK 64u                                         /* frames the voices run at once (RECESS: each note on its own sample */
#else                                                   /*  in them, the sequencer looking every SLICE) */
#define BLK 16u                                         /* frames between control updates */
#endif
#endif
#define SLICE 16u                                       /* frames between the sequencer's looks (its steps' due notes) */
void voice_init(void);
void voice_at(uint32_t at);                             /* render: the notes from here on begin at sample at of the voices' block */
void voice_at_in(uint32_t p);                           /* render: ... and p more (where in the sequencer's slice a note falls) */
RAMCODE void voice_block(int32_t *out, uint32_t n);             /* render: n <= BLK frames, every voice, mixed */
uint32_t voice_idle(void);                              /* every voice silent */
/* render only: a note of track t (its sound), gate in samples; flags N_ACCENT, N_SLIDE, N_POLY (oss_eng.h); locks:
 * its own cutoff and decay (0 none, v + 1) */
void voice_note(uint32_t t, uint32_t pitch, uint32_t vel, int32_t gate, uint32_t flags, uint32_t lockc, uint32_t lockd);
void voice_all_off(void);                               /* render only */
void voice_lane_hit(uint32_t lane, uint32_t note, uint32_t vel);   /* main loop: a drum lane hit now (a key; C3: as set) */
void voice_lane_off(uint32_t lane);                     /* main loop: a held lane's key let go (BASS; a synth lane): its note too */
void voice_key(uint32_t t, uint32_t key, uint32_t vel); /* main loop only: the keys, with track t's sound */
void voice_keys_off(void);                              /* main loop only */
void voice_hush(void);                                  /* main loop: every voice silent at once, tails too (ALL SOUND OFF) */
/* the load: render() measures each block against its time and tells the voices, which ease off when it runs short:
 * the quietest tail cut, then fewer swarm oscillators, then fewer voices (guard_lvl 0..3) */
void voice_load(uint32_t pct);                          /* render: the last block took pct % of its time */
uint32_t voice_busy(void);                              /* how many of the 10 voices sound now */
#if defined RECESS && defined OSS_TEST
uint32_t voice_lanes_on(void);
uint32_t voice_lanes_weight(void);
uint32_t voice_lane_locks(uint32_t l, uint8_t *p, uint8_t *v);
uint32_t voice_lane_on(uint32_t l);
#endif
#if !defined RECESS && defined OSS_TEST
uint32_t voice_trk_locks(uint32_t t, uint8_t *p, uint8_t *v, uint32_t *bus);   /* (the tests: a track's voice's locks; its own knobs') */
#endif
extern volatile uint8_t load_pct, load_top, guard_lvl;  /* (for GLO: now, the most of late, how far it has eased) */
float env_time(uint32_t v);                             /* an envelope knob's time, in seconds (1 ms .. 30 s) */
uint32_t env_old(uint32_t v);                           /* an envelope knob saved before 30 s: its place now */
float wt_sample(uint32_t table, float pos, float ph);   /* WAVETABLE: table at position 0..1, phase 0..1 (the drawings) */
float pd_sample(uint32_t w, float d, float t);          /* PHASE DISTORTION: wave w bent d (0..1), phase t (the drawings) */
float reson_mode(const uint8_t *snd, uint32_t k, float *st);   /* RESONATOR's mode k: semitones up, its level (drawings) */
#define NWT 14u

/* ---- skins (oss_skin.c): the screen's four shades (text, quiet text, rules, the ground); GLO > SKIN ---- */
typedef struct { const char *name; uint8_t c[4][3], bot[2][3], flash[3], grad; } skin_t;   /* bot: rules, ground at the bottom */
#define NSKIN 32u
extern const skin_t SKINS[NSKIN];
uint16_t skin_shade(uint32_t s, uint32_t role, uint32_t y, uint32_t h, uint32_t f);   /* row y of h; the ground flashed f/256 */
enum { PULSE_OFF, PULSE_SOFT, PULSE_HARD, PULSE_N };
void ui_skin_set(uint32_t s, uint32_t pulse);           /* main loop: the skin and PULSE, kept on the FM-1 */
uint32_t ui_skin(void);
uint32_t ui_pulse(void);

/* ---- MIDI out (oss_midi.c): the tracks' notes on their channels, the lanes as General MIDI drums, the clock ---- */
extern struct oss_midi { uint8_t ch[8], drums, clock_out, link; int8_t nudge; } midi_cfg;   /* channels 0-15 (shown 1-16);
                                                        * CLOCK OUT 0/1; LINK 0 OFF, 1 LEAD, 2 FOLLOW; NUDGE ms */
void midi_defaults(void);
uint32_t midi_ch(uint32_t t);                           /* track t's channel (a lane, or the drum machine's track: the drums') */
uint32_t out_of(uint32_t t);                            /* what track (or lane) t plays to: DEST_* bits (a lane: with its machine) */
void midi_note(uint32_t t, uint32_t pitch, uint32_t vel, int32_t gate, uint32_t flags);   /* render: on now, off after gate */
void midi_block(uint32_t n);                            /* render: the notes due off */
void midi_all_off(void);                                /* render: every note still on, off */
void midi_cc(uint32_t ch, uint32_t cc, uint32_t v);     /* render: a CC out (CC OUT) */
void midi_t_off(uint32_t t);                            /* render: every note of t still on, off */
void midi_rt(uint32_t st);                              /* render: clock, START, STOP (0xF8, 0xFA, 0xFC) */
void midi_flush(void);                                  /* main loop: what render queued (a dock without midi_out) */
void midi_release(void);                                /* main loop, the module going: every note off */
void midi_live(uint32_t t, uint32_t key, uint32_t vel); /* main loop: a key on track t (lane t: its drum), on or off */

/* ---- the sequencer (design 2: tracks) ---- */
#ifdef RECESS                                           /* RECESS: one track, the drum machine; 16 lanes of 64 steps */
#define NTRACK 1u
#define NLANE 16u
#define MAXSTEP 64u
#else
#define NTRACK 8u
#define NLANE 8u                                        /* the drum machine's lanes (one machine a set, on any track) */
#define MAXSTEP 128u
#endif
#define NSEQ (NTRACK + NLANE)
#ifdef RECESS
extern uint8_t mut_gen[NLANE][MAXSTEP + 1u];             /* (oss_voice.c) the mutants: each step's sound, the lane's one at
                                                         * [MAXSTEP] (KEEP ONE, a key's hit); kept with the set */
void mut_clear(void);
#endif                           /* what the sequencer plays: 0-7 the tracks, 8-15 the lanes */
/* a module knob's destination (0x1000 | t << 8 | slot << 4 | knob) holds 4 bits of t: RECESS's 17 sequences, the lane's
 * number (only lanes have modules there). DS_T: the sequence it names; DS_TBITS: what is written */
#ifdef RECESS
#define DS_T(d) ((((uint32_t)(d) >> 8) & 15u) + NTRACK)
#define DS_TBITS(t) (((uint32_t)(t) - NTRACK) & 15u)
#else
#define DS_T(d) (((uint32_t)(d) >> 8) & 15u)
#define DS_TBITS(t) ((uint32_t)(t) & 15u)
#endif
#ifdef RECESS
#define NKIT 64u                                        /* the modules the lanes share */
#else
#define NKIT 32u
#endif
#define NRH 3u                                          /* rhythm modules in a track */
#define NPI 3u                                          /* pitch modules */
#define NFX 4u                                          /* FX */
#define NSLOT (NRH + NPI + NFX)                         /* a track's slots: 0-2 rhythm, 3-5 pitch, 6-9 FX */
#define REST 255u

/* module types, by kind (0: empty); new ones only ever go at the end (a saved set keeps the numbers) */
enum { R_NONE, R_STEPS, R_EUCLID, R_RANDOM, R_TURING, R_FOLLOW, R_CANON, R_REPLY,
       R_LIFE, R_CELLS, R_ANT, R_MAPS, R_BYTES, R_TOMBOLA, R_EVOLVE, R_SHADOW, R_BOUNCE, R_TUPLET, R_SIEVE, R_FRACTAL,
#ifdef RECESS                                           /* RECESS's own (recess/rcs_mods.c) */
       R_BREED, R_SPROUT, R_WANDER, R_STYLE,
#endif
       R_THRESHOLD, R_QUASI, R_CLAVE, R_BREAKS,         /* (after RECESS's own: each firmware's sets keep their numbers) */
       R_SNAKE, R_BLOCKS, R_RALLY, R_MORSE, R_PLANETS,
#ifndef RECESS
       R_GAPS,
#endif
       R_NTYPES };
enum { P_NONE, P_STEPS, P_RANDOM, P_TURING, P_DRUNK, P_FOLLOW, P_CANON, P_REPLY, P_CHORDS, P_TONNETZ,
       P_MARKOV, P_SHADOW, P_ENDLESS, P_GROW, P_CHAOS, P_BYTES, P_EVOLVE, P_LISTEN, P_VOICE, P_BASSIST, P_COUNTER, P_MOTIF,
       P_SHEPARD, P_TENSION, P_GRAVITY, P_TWELVE, P_MODULATOR, P_OVERTONE, P_CHANGES, P_DIGITS, P_TUNES, P_NTYPES };
enum { F_NONE, F_CHANCE, F_SHIFT, F_SCALE, F_MUTATE, F_WEIGHTS,
       F_RULES, F_CLIMB, F_PATH, F_ROTATE, F_MIRROR, F_RATCHET, F_ECHO, F_ARP, F_HUMAN, F_GRACE, F_STRUM, F_SHUFFLE,
       F_CONNECT, F_DYNAMIC, F_MERGE, F_TIDES, F_GHOSTS, F_KEYED, F_PHASE, F_HARMONY, F_FORM, F_ERODE, F_WARP, F_XY,
       F_DUCK, F_GROOVE, F_REPEAT, F_HOCKET, F_ACCENTS, F_SPEED,
#ifdef RECESS
       F_FILL, F_RECALL, F_PREY, F_FLOCK, F_TERRITORY,
#endif
       F_PEDAL, F_CCOUT,
       F_BUILD, F_BIRDS, F_ORNAMENT, F_TRADE, F_JACKPOT,
#ifndef RECESS
       F_TINTIN, F_WORN,
#endif
       F_NTYPES };
enum { KIND_RH, KIND_PI, KIND_FX };
/* links: between a stack's module and the one before it */
enum { L_OR, L_AND, L_XOR, L_NOT, L_FLIP, L_RN };       /* rhythm */
enum { L_ADD, L_ALT, L_PICK, L_PFLIP, L_PN };           /* pitch */
/* WHEN an FX acts */
enum { W_ON, W_SOMETIMES, W_EVERY, W_FILL, W_ALT, W_N };
enum { K_NONE, K_WRITTEN, K_CHANGED, K_DROPPED, K_ADDED };   /* what happened to a step's note */
/* OUTPUT, as bits: 1 its voice, 2 MIDI out (on its channel). A lane plays what both it and the drum machine's track have */
enum { DEST_OFF, DEST_VOICE, DEST_MIDI, DEST_BOTH, DEST_N };
extern const char *const DEST_NAME[DEST_N];
enum { VIEW_LIST, VIEW_GRID, VIEW_BARS, VIEW_ROLL, VIEW_N };

typedef struct {
    uint8_t type;                                       /* by kind; 0: empty */
    uint8_t p[8];                                       /* knobs, stored as value - lo */
    uint8_t link, cross, amount;                        /* the link to the module before it: type, both ways, FLIP's % */
    uint8_t when, every, chance;                        /* FX only: WHEN, its N, its % */
    uint8_t bits[16];                                   /* rhythm: random bits / FLIP mask (LIFE: its 8 x 16 grid) */
    uint8_t notes[MAXSTEP];                             /* pitch: random notes / FLIP overrides (REST: none) */
} slot_t;
#ifndef RECESS
#define NOWNM 16u                                       /* your own modules (OLDSCHOOL): 2 kept in each track's bank */
#define NOWNC 8u                                        /* your own chains: 1 in each */
uint32_t own_mod_kind(uint32_t s);                      /* its kind + 1 (0: empty) */
uint32_t own_mod_type(uint32_t s);
int own_mod_apply(uint32_t s, uint32_t t, uint32_t kind, uint32_t idx);   /* into t's slot (-2 unreadable; else slot_type's) */
int own_mod_save(uint32_t s, uint32_t kind, const slot_t *sl, const uint8_t *x);   /* sl 0: emptied */
uint32_t own_chain_used(uint32_t c);
uint32_t own_chain_type(uint32_t c, uint32_t k);        /* its kth slot's module (a track's order: rhythm, pitch, FX) */
int own_chain_apply(uint32_t c, uint32_t t);            /* onto t (-2 unreadable, -1 lanes' modules ran out, 1 KEY freed) */
int own_chain_save(uint32_t c, uint32_t t);             /* track or lane t's chain; t NSEQ: emptied */
#endif

/* a track, and a drum lane: what both have, in this order (a lane is a track without its slots: its modules are the
 * kit's, from a shared pool) */
#ifdef RECESS                                           /* RECESS: a step's condition (CD_*), retrig (count - 1, rate << 3), fade */
#define SEQ_RECESS uint8_t cond[MAXSTEP], rtrig[MAXSTEP], rfade[MAXSTEP];
#else
#define SEQ_RECESS
#endif
#define SEQ_PART                                                                                                        \
    uint8_t len, div, dest, mute;                       /* steps 1..128, divider 1..8, DEST_*, muted */                 \
    uint8_t snd[NS];                                    /* its sound: the engine and its knobs (S_*, A_*, F_*, D_*) */  \
    uint8_t note[MAXSTEP], vel[MAXSTEP], gate[MAXSTEP]; /* the STEPS: what the keys write (gate: 1/16 step) */          \
    uint8_t flags[MAXSTEP];                             /* each step's own: ST_ACCENT, ST_SLIDE */                      \
    uint8_t miss[MAXSTEP];                              /* the chance (%) it does not play; 0: it always does */        \
    uint8_t late[MAXSTEP];                              /* how late it plays: 0..24 (1/48 of a step) */                 \
    uint8_t lockc[MAXSTEP], lockd[MAXSTEP];             /* its voice's cutoff and decay for that note: 0 none, v + 1 */ \
    SEQ_RECESS                                                                                                          \
    uint8_t xtra[NRH + NPI + NFX][4];                   /* each slot's shared knobs (XR_, XP_, XF_); 0: as before */
typedef struct { SEQ_PART } lane_t;
typedef struct {
    SEQ_PART
    slot_t rh[NRH], pi[NPI], fx[NFX];
} track_t;
/* the shared knobs every module of a kind has (0 is always "no change", so older sets load as they played) */
enum { XR_VELO, XR_LENGTH, XR_NUDGE, XR_MISS };         /* rhythm: velocity -64..63 (int8), length (LEN_*), late 0..24/48, miss % */
enum { XP_OCTAVE, XP_RANGE, XP_HOLD };                  /* pitch: octaves -3..3 (int8), fold into 1..4 octaves (0 all), hold 0..15 hits */
enum { XF_SKIP, XF_STEPS };                             /* FX: the chance (%) a note is left alone (100 - AMOUNT), which steps (FS_*) */
enum { FS_ALL, FS_BEATS, FS_OFFBEATS, FS_ODD, FS_EVEN, FS_EARLY, FS_LATE, FS_LASTBEAT, FS_N };
#define LEN_N 8u                                        /* LENGTH: as written, 25 50 75 150 200 300 400% */
uint8_t *slot_xtra(const slot_t *s);                    /* a slot's shared knobs (a slot not in a track: zeros) */
int slot_move(uint32_t t, uint32_t kind, uint32_t i, int32_t dir);   /* along its stack, with its knobs, routes, scenes; -1 */
int slot_copy(uint32_t t, uint32_t kind, uint32_t i, uint32_t t2);  /* into t2's first empty slot of the kind: where; -1 */
int fs_takes(uint32_t which, uint32_t st, uint32_t len);   /* FX STEPS: does it take step st */
/* what each module did at each step, as the steps last ran (or would run, stopped): for the modules' pictures */
enum { FD_NONE, FD_SAME, FD_CHANGED, FD_ADDED, FD_DROPPED, FD_MORE };   /* an FX: off, on but no change, ... more notes */
#define NPIC 2u                                         /* (two rows: the track on show, pic_track; the drum lane on show, kit_pic) */
extern uint8_t own_hit[NPIC][NRH][MAXSTEP / 8u];       /* a rhythm module's own hits (before its links) */
extern uint8_t own_note[NPIC][NPI][MAXSTEP];           /* a pitch module's own note (REST: none) */
extern uint8_t fx_did[NPIC][NFX][MAXSTEP];             /* an FX's FD_* */
extern uint8_t fx_from[NPIC][NFX][MAXSTEP], fx_to[NPIC][NFX][MAXSTEP];   /* the note into it, out of it */
uint32_t pic_row(uint32_t t);                           /* t's row in those (a lane not on show: NPIC) */
uint32_t seq_pass(uint32_t t);                          /* the pass a track is on */
uint32_t seq_bar(void);                                 /* bars since PLAY */
extern uint8_t played_from[NSEQ][MAXSTEP];            /* at each playhead step, the step that played (PATH, ROTATE...) */
uint32_t fx_scale_pcs(const slot_t *s);                 /* SCALE: the pitch classes it pulls to (bits) */
uint32_t turing_value(uint32_t reg, uint32_t len);      /* a TURING register as 0..255 */
uint32_t maps_level(const slot_t *s, uint32_t inst, uint32_t st);   /* MAPS: a drum's level at a step, 0..255 */
uint32_t bytes_value(const slot_t *s, uint32_t t);      /* BYTES: the formula at time t, 0..255 */
void chord_now(uint32_t t, const slot_t *s, int32_t *rtfs);   /* CHORDS, TONNETZ: root, third, fifth, seventh now */
uint32_t chords_prog(uint32_t t, const slot_t *s, uint8_t *deg, uint32_t *now);   /* CHORDS: its degrees (1-7; a WRITTEN
                                                         * root outside the key: 16 + its note above the key's), which now */
enum { PG_WRITTEN = 8, PG_THECHORD = 9 };
#define NBREAK 60u                                      /* BREAKS' patterns (src/oss_breaks.inc) */
extern const char *const BREAK_NAME[NBREAK];
int breaks_write(uint32_t t, slot_t *s);               /* main loop: BREAKS (its PART, its bars) as t's written steps; 0 not one */
uint32_t breaks_find(const char *name);                 /* a BREAKS PATTERN by its name (0: AMEN, if none) */
int breaks_has(uint32_t pat, uint32_t part);            /* its part 1-5 (KICK .. PERC) has hits */
uint32_t breaks_part(uint32_t t);                       /* PART AUTO's for t: a lane's by its drum, a track's KICK */
uint32_t breaks_level(uint32_t pat, uint32_t part, uint32_t st32);   /* its part 1-5 at step st32 of its two bars: 0 none, 1 ghost,
                                                         * 2 a hit, 3 an accent */
#define NPROG 40u                                       /* CHORDS' fixed progressions: 8, WRITTEN, THE CHORD, then 32 more */
/* the fifth lot (src/oss_fun.c): its state and words, for the screens */
struct ctx_s;                                           /* (oss_eng.h's ctx_t) */
#define NMORSE 33u                                      /* MORSE's words: 32, then YOURS (its knobs 5-12) */
extern const char *const MORSE_WORD[NMORSE], *const MORSE_LETTER[37];
extern const uint16_t BLOCK[7][4];                      /* BLOCKS' pieces, each turn a 4 x 4 (bit y x 4 + x, y up) */
uint32_t snake_cells(uint32_t len);                     /* SNAKE's board for a track this long: 16, 32 or 64 cells */
uint32_t snake_at(const slot_t *s, uint32_t cell);      /* 0 empty, 1 its body, 2 its head, 3 the food */
uint32_t blocks_row(const slot_t *s, uint32_t r);       /* BLOCKS: row r of the well (0 the bottom), a bit a column */
void rally_state(const slot_t *s, float *next, float *gap, uint32_t *side, uint32_t *count);
uint32_t morse_word(const struct ctx_s *c, const slot_t *s, char *b);   /* (c 0: as set) the word, its length */
uint32_t morse_mark(const char *w, uint32_t u, uint32_t *period);   /* at unit u: 0, 1 a dot, 2 a dash; the units it takes */
uint32_t planets_n(const struct ctx_s *c, const slot_t *s);
float planets_period(const struct ctx_s *c, const slot_t *s, uint32_t i);   /* body i's orbit, in steps */
float planets_side(uint32_t ecc);                       /* the side mark's share of an orbit, by ECCENTRIC % */
uint32_t changes_row(const slot_t *s, uint32_t meth, uint32_t bells, uint32_t r, uint8_t *row);   /* CHANGES: row r; bells */
#define NDIGITS 10u                                     /* DIGITS' numbers: PI, E, GOLDEN, ROOT 2, ROOT 3, 1/7, 1/13, 1/17, 1/19, 22/7 */
uint32_t digits_at(uint32_t num, uint32_t k);           /* its kth digit */
uint32_t digits_index(const struct ctx_s *c, const slot_t *s, uint32_t h);
#define NTUNE 36u
extern const char *const TUNE_NAME[NTUNE];
uint32_t tune_len(uint32_t tn);                         /* its notes (rests too) */
uint32_t tune_dur(uint32_t tn, uint32_t j);             /* its jth's 16ths (a rest's too) */
uint32_t tune_note(uint32_t tn, uint32_t j, int32_t *deg, int32_t *alt);   /* its jth: 16ths (0: a rest), degree, raised */
enum { LIB_NONE, LIB_BREAK, LIB_TUNE, LIB_WORD, LIB_SCALE, LIB_MOOD, LIB_WSCALE };   /* PICK's lists for a knob (oss_pick.inc) */
uint32_t knob_lib(const char *const *list);             /* the list a knob's names make, if one (else LIB_NONE) */
uint32_t mood_mask(uint32_t mood);                      /* a mood's notes: bit d, d semitones above the root */
const char *morse_code(char ch);                        /* a letter's dots and dashes ("" for others) */
uint32_t tune_pitch(uint32_t tn, int32_t deg, int32_t alt, uint32_t from, uint32_t own);
int tunes_write(uint32_t t, slot_t *s);                 /* main loop: TUNES as t's steps (SEL + EDIT); 0 not one */
uint32_t seq_hits(uint32_t t);                          /* (the screens) the hits a track has played since PLAY */
uint32_t build_phase(const struct ctx_s *c, const slot_t *s, uint32_t q, uint32_t *in, uint32_t *gap);   /* BUILD at step q: 0-99 */
uint32_t trade_now(const struct ctx_s *c, const slot_t *s, uint32_t q);   /* TRADE at step q: 1, taking */
uint32_t jackpot_block(const struct ctx_s *c, const slot_t *s, uint32_t q);   /* JACKPOT: the spin step q is in */
int gaps_counts(const slot_t *s, uint32_t t, uint32_t k);   /* GAPS on t: track k is one it leaves room for */
uint32_t tintin_of(const struct ctx_s *c, const slot_t *s, uint32_t p, uint32_t h);   /* TINTIN: p's bell, the h-th note (REST: none) */
uint32_t worn_at(const struct ctx_s *c, const slot_t *s, uint32_t t, uint32_t st, uint32_t pass);   /* WORN: a step's wear, 0-100; 255: a hole */
uint32_t seq_where(uint32_t t);                         /* (the screens) steps since PLAY, on a track */
enum { CT_TRIADS, CT_SEVENTHS, CT_SUS2, CT_SUS4, CT_ADD9, CT_N };   /* CHORDS' TYPE */
int chords_four(const slot_t *s);                       /* CHORDS: a fourth note in its chord (SEVENTHS, ADD 9, TONES SEVENTHS) */
#define ST_ACCENT 1u
#define ST_SLIDE 2u

typedef struct { uint8_t written, played, kind, by; } disp_t;   /* a step as it last played (or would play) */
#define BY(kind, type) ((uint8_t)((kind) << 6 | (type)))   /* disp's by: which module (kind, type) */
#define BY_KEY 0xC0u                                    /* (by the track's KEY) */
#define BY_KIND(by) ((uint32_t)(by) >> 6)
#define BY_TYPE(by) ((uint32_t)(by) & 63u)

typedef struct {                                        /* (12 bytes: KNOB() makes one, KI_HI() and the rest read it) */
    const char *name;
    const char *const *list;                            /* F_LIST: the values' names, from lo */
    int8_t lo;
    uint8_t span, dof;                                  /* hi - lo; def - lo */
    uint8_t fr;                                         /* its format (6 bits); the role ENERGY and STEER give it (2 bits) */
} knob_info_t;
#define KNOB(n, lo, hi, def, fmt, role, list) {n, list, (int8_t)(lo), (uint8_t)((hi) - (lo)), (uint8_t)((def) - (lo)), (uint8_t)((fmt) | (role) << 6)}
#define KI_HI(k) ((int32_t)(k)->lo + (int32_t)(k)->span)
#define KI_DEF(k) ((int32_t)(k)->lo + (int32_t)(k)->dof)
#define KI_FMT(k) ((uint32_t)(k)->fr & 63u)
#define KI_ROLE(k) ((uint32_t)(k)->fr >> 6)
typedef struct {
    const char *name, *about;                           /* at most 7 letters; one line on what it does */
    uint8_t np;                                         /* knobs: 0-7 in the slot's p[]; 8-18 at its notes' end (WEIGHTS, CC OUT) */
    const knob_info_t *p;                               /* np of them (as many as it has, no more) */
} mod_info_t;
enum { F_NUM, F_NOTE, F_SIGNED, F_ROOT, F_SCALE_N, F_PCT, F_PMODE, F_LIST, F_TRACKN, F_OFFON, F_STEP48,
       F_MODSRC,                                        /* a modulator, 0..7 ("1 LORENZ") */
       F_CCSRC,                                         /* CC OUT's SOURCE: VELOCITY, NOTE, VALUES, RANDOM, then modulators */
       F_CHAN,                                          /* a MIDI channel: 0 the track's, 1..16 */
       F_ALL0, F_OFF0, F_NEVER0 };                      /* a number; 0 says ALL, OFF or NEVER */
enum { ROLE_NONE, ROLE_DENSITY, ROLE_LOCK, ROLE_WILD };  /* ENERGY moves DENSITY; STEER moves LOCK down, WILD up */

extern const mod_info_t RH_INFO[R_NTYPES], PI_INFO[P_NTYPES], FX_INFO[F_NTYPES];
uint32_t key_steps(uint32_t p, int32_t by);
uint32_t mod_pos(uint32_t kind, uint32_t type);         /* the pickers: in groups */
uint32_t mod_at(uint32_t kind, uint32_t pos);
uint32_t npick(uint32_t kind);                          /* the picker's places (RECESS: fewer than the types) */
const char *mod_group(uint32_t kind, uint32_t pos, uint32_t *start, uint32_t *next);
extern const char *const RLINK_NAME[L_RN], *const PLINK_NAME[L_PN], *const WHEN_NAME[W_N];
extern track_t tracks[NTRACK];
extern lane_t lanes[NLANE];
#ifndef RECESS                                          /* LANES (the drum machine): a lane plays a drum, or any engine's sound */
#define LANE_HOLD 4u                                    /* (a lane's dest, above DEST_*: HOLD, a synth lane's one voice held, gliding) */
#define LANE_SYNTH(l) (lanes[(l) % NLANE].snd[S_ENGINE] != E_DRUMS)
#define LANE_HELD(l) (LANE_SYNTH(l) && (lanes[(l) % NLANE].dest & LANE_HOLD))
extern volatile uint8_t mq_set, mq_seen;                /* (HOME > LANES: mutes for the next bar, the main loop's ^ render's) */
#define DRIFT_N 16                                      /* DRIFT (HOME > LANES): -16..16, a lane a little slow or fast */
extern int8_t lane_drift[NLANE];                        /* (saved with the set; PLAY: every lane on its first step together) */
int32_t drift_live(uint32_t l);                         /* its DRIFT as it plays (0 while HOME > MOVING holds DRIFT still) */
/* HOME > MOVING (OLDSCHOOL): what changes by itself, each its own row; a bit set: held still, its settings kept */
enum { MV_ORACLE, MV_WEATHER, MV_HEART, MV_WALK, MV_ENDLESS, MV_WRITE, MV_CHANGE, MV_DRIFT, MV_MUTATE, MV_MODULES, MV_N };
extern uint16_t mv_off;                                 /* (saved with the set; RECESS: always 0) */
#define MV_STILL(k) ((mv_off >> (k)) & 1u)
uint32_t seq_unsaved(uint32_t now);                     /* changed since the set was last saved or loaded (checked once a second) */
uint32_t drift_pct(int32_t d);                          /* its size, in 1/20 % */
float drift_speed(uint32_t l);                          /* lane l's speed: 0.9 .. 1.1 */
#endif
#ifdef RECESS
#define MV_STILL(k) 0u                                  /* (RECESS: no MOVING page, nothing held) */
#endif
extern disp_t disp[NSEQ][MAXSTEP];
extern volatile uint8_t pos[NSEQ];                      /* the step each track (and lane) played last */
static inline track_t *TR(uint32_t t)                  /* track t, or (t >= NTRACK) drum lane t - NTRACK: its slots, never */
{
    if (t >= NTRACK && t < NSEQ) return (track_t *)(void *)&lanes[t - NTRACK];   /* (the parts both have) */
    return &tracks[t % NTRACK];
}
extern volatile uint8_t running, fill_on;
#ifdef RECESS
/* RECESS: a lane's mute queued to the next bar (the main loop counts its presses, render takes an odd count as a
 * toggle when the bar begins); SEL + black key 9: the next bar a fill (fill_bar, render's, for that bar) */
extern volatile uint8_t mute_req[NLANE], mute_seen[NLANE], fill_req, fill_seen, fill_bar;
extern volatile uint8_t rec_skip[NSEQ];                 /* a step just recorded ahead of the playhead: not played again (+ 1) */
uint32_t seq_rec_step(uint32_t t, uint32_t *ahead);     /* main loop: the step of t nearest now (ahead: not played yet) */
#define FILLING (fill_on | fill_bar)
/* RECESS's own settings (kept with the set): the drum bus, PUMP, the throws */
typedef struct {
    uint8_t comp, drive, attack, mix;                   /* the bus: COMPRESS, DRIVE, ATTACK, MIX (%) */
    uint8_t psrc, pdepth, prel;                         /* PUMP: SOURCE (a lane; NLANE: a steady quarter), DEPTH %, RELEASE */
    uint8_t throw_to, spare0, spare[7];                 /* THROW: DELAY, REVERB, BOTH; (RESLICE's ORDER, gone); (GENERATE's) */
    int8_t mdecay, mtone;                               /* MACROS: DECAY, TONE (-100..100), SPACE, CRUSH (0..100) */
    uint8_t mspace, mcrush;
} rcs_set_t;
extern rcs_set_t rcs;
void rcs_defaults(void);
void rcs_generate(uint32_t style, uint32_t density, uint32_t wild);   /* main loop: the playing pattern anew (recess/rcs_gen.c) */
extern const char *const GEN_STYLE[5];
#define GEN_ST rcs.spare[0]                             /* (GENERATE's STYLE, DENSITY, WILD: kept with the set) */
#define GEN_DEN rcs.spare[1]
#define GEN_WILD rcs.spare[2]
#define GEN_SND rcs.spare[4]                            /* (GENERATE's SOUNDS: 0 KEEP, as before; 1 STYLE; 2 ANY) */
#define DICE_OFF rcs.spare[3]                           /* (HOME > DICE: what it leaves, 1 steps, 2 modules, 4 FX; WILD / 5 above) */
uint32_t rcs_dice_lane(uint32_t l, uint32_t what, uint32_t wild);   /* main loop: a lane rolled (1 steps, 2 modules, 4 FX); what it did */
void bus_block(float *l, float *r, uint32_t n);         /* render: the lanes' sum, the drum bus (recess/rcs_fx.c) */
void pump_block(uint32_t n);                            /* render: each lane's PUMP for this block (oss_voice.c) */
extern float pumpg[NSEQ];
extern volatile uint32_t rcs_tick;                      /* render: 16ths since PLAY */
extern volatile uint16_t throw_mask;                    /* the lanes thrown now (FX + their white key held) */
void macro_apply(void);                                 /* render: MACROS on the lanes' sounds this block (oss_voice.c) */
/* a lock: a lane's step plays a knob of its sound at its own value (the playing pattern's; recess/rcs_pat.c) */
#define NLOCK 256u
typedef struct { uint8_t lane, step, p, v; } lock_t;
int lock_set(uint32_t lane, uint32_t step, uint32_t p, int32_t v);   /* main loop: v < 0 removes it; -1 full */
int32_t lock_val(uint32_t lane, uint32_t step, uint32_t p);         /* -1: none */
void lock_copy(uint32_t lane, uint32_t n);              /* main loop: steps 0..n-1's locks onto n..2n-1 (EXPAND) */
uint32_t lock_any(uint32_t lane, uint32_t step);
void lock_drop_lane(uint32_t lane);
uint32_t lock_take(uint32_t lane, uint32_t step, uint8_t *p, uint8_t *v, uint32_t max);   /* render */
uint32_t lock_count(void);
extern volatile uint8_t rcs_ev_step;                    /* render: the step of the note being started (0xFF: a key's) */
/* ---- RECESS's patterns, song and sets (recess/rcs_pat.c) ---- */
#define NPAT 16u                                        /* patterns in a set */
#define NSET 3u
#define RSONG 32u
typedef struct { uint8_t pat, bars; } rsong_t;          /* a song's entry: a pattern (0-15) for so many bars */
extern rsong_t rsong[RSONG];
extern uint8_t rsong_n, rset_cur;                       /* the song's entries; the set loaded (0-2) */
extern volatile uint8_t rsong_at, rsong_left, pat_cur, pat_next, pat_go;
void pat_block(void);                                   /* render, every block */
void pat_tick(uint32_t bar, uint32_t first);            /* render, every 16th (bar: one begins; first: PLAY's) */
void pat_poll(void);                                    /* main loop */
void pat_queue(uint32_t p, uint32_t now);               /* main loop: at the next bar (now: the next 16th); stopped: at once */
uint32_t pat_queued(void);                              /* the pattern on its way; NPAT: none */
uint32_t pat_hits(uint32_t p);                          /* its hits (the playing one: as it is now) */
uint32_t pat_room(void);                                /* the patterns' room left, % */
int pat_copy(uint32_t from, uint32_t to);               /* 0; -1 no room; -2 a switch on its way */
void pat_clear(uint32_t p);
void pat_fresh(void);                                   /* every pattern empty, the first playing, no song */
void song_start(void);                                  /* main loop: PLAY with SONG on */
int set_save(uint32_t s);                               /* 0 kept; -1 the flash said no; -2 too much; -3 a switch on its way */
int set_load(uint32_t s);                               /* 0 loaded; -1 none there */
uint32_t set_used(uint32_t s);
void seq_lanes_top(void);                               /* every lane from its first step, its first pass */
void seq_fresh(uint32_t beat);                          /* a fresh set (beat: the demo's first beat) */
#else
#define FILLING fill_on
#endif
/* a step's condition: as Elektron's machines have them; A:B from CD_AB, B 2-8, A 1-B (1:2, 2:2, 1:3 ... 8:8) */
enum { CD_NONE, CD_FILL, CD_NOTFILL, CD_FIRST, CD_NOTFIRST, CD_PREV, CD_NOTPREV, CD_NEIGH, CD_NOTNEIGH, CD_AB };
#define CD_N (CD_AB + 35u)
char *cond_name(uint32_t c, char *b);
extern const uint8_t RT_RATE[8];                        /* a retrig's rate: 48ths of a 16th */
extern const char *const RT_NAME[8];
#ifdef RECESS
#define VLK 6u                                          /* (a note's locks, at most) */
#endif
#ifndef RECESS
/* OLDSCHOOL: a track's steps' extras (src/oss_stepx.c), kept beside the track (its bank keeps them after it): each
 * step's condition (CD_*), retrig (count - 1, rate << 3) and fade (-100..100), and the track's locks (as RECESS's,
 * lane = the track: a step plays a knob of the track's sound at its own value). Pan, sends, drive, crush, lofi, tape:
 * the track's own, so their locks hold from the step to the track's next note; the rest are the note's own voice's */
#define VLK 8u                                          /* locks a step holds (its note takes them all) */
#define NTLK 128u                                       /* locks a track holds */
typedef struct { uint8_t step, p, v; } tlock_t;
int lock_set(uint32_t t, uint32_t step, uint32_t p, int32_t v);   /* main loop: v < 0 removes it; -1 the track's full, -2 the step's */
int32_t lock_val(uint32_t t, uint32_t step, uint32_t p);           /* -1: none */
uint32_t lock_any(uint32_t t, uint32_t step);
uint32_t lock_take(uint32_t t, uint32_t step, uint8_t *p, uint8_t *v, uint32_t max);   /* render */
typedef struct { uint8_t cond[MAXSTEP], rtrig[MAXSTEP], rfade[MAXSTEP]; uint8_t nlk; tlock_t lk[NTLK]; } stepx_t;
extern stepx_t stx[NTRACK];
extern volatile uint8_t sx_ev_step;                     /* render: the step of the track's note being started (0xFF: none) */
extern uint32_t sx_cap;                                 /* records a track's bank keeps (oss_seq.c): locks + set fields */
uint32_t sx_records(uint32_t t);
int sx_room(uint32_t t);                                /* another record would be kept */
int sx_bus(uint32_t p);                                 /* a knob the track's own (held to its next note) */
uint32_t lock_n(uint32_t t, uint32_t st);               /* a step's locks */
void sx_blank(uint32_t t, uint32_t s);                  /* a step's extras as new, its locks gone */
void sx_move(uint32_t t, uint32_t from, uint32_t to);   /* step from's extras onto step to (to's own gone) */
void sx_twice(uint32_t t, uint32_t n);                  /* steps 0..n-1's onto n..2n-1 */
void sx_clear(uint32_t t);
void sx_copy(uint32_t from, uint32_t to);
void sx_keep(uint32_t t);                               /* (the undo's: kept, and swapped back) */
void sx_swap(uint32_t t);
uint32_t sx_pack(uint32_t t, uint8_t *b, uint32_t max); /* (the set: 3 bytes a record, at most max: how many) */
void sx_unpack(uint32_t t, const uint8_t *b, uint32_t n);
#endif
extern struct oss_set {
    uint8_t tempo, clock, view, swing, ntracks;
    uint8_t key_root, mood, walk, walk_dir;             /* the key (harmony): its root, its mode, the walk */
    int8_t energy, steer;                               /* the macros, -100..100 */
    uint8_t weather, heartbeat, transpose, keys_mode;   /* weather's depth, the tempo's breath, the set's transpose (+64) */
    uint8_t oracle_every, oracle_deck, scene_a, scene_b, fade, song_on, spare[4];
} set;

const mod_info_t *slot_info(uint32_t kind, uint32_t type);
slot_t *slot_of(uint32_t t, uint32_t kind, uint32_t i);
int slot_dice(uint32_t t, uint32_t kind, uint32_t i);  /* main loop: DICE (oss_seq.c): 1 a new module, 0 its knobs, -2 no room */
uint32_t stack_size(uint32_t kind);
uint32_t stack_used(uint32_t t, uint32_t kind);        /* how many of the stack's slots hold a module */
int slot_before(uint32_t t, uint32_t kind, uint32_t i); /* the filled slot a link at i joins; -1: none */
uint32_t ntypes(uint32_t kind);
int32_t slot_get(const slot_t *s, uint32_t kind, uint32_t i);
void slot_set(slot_t *s, uint32_t kind, uint32_t i, int32_t v);
int slot_type(uint32_t t, uint32_t kind, uint32_t i, uint32_t type);   /* type 0: empties it (the others stay); -1: no
                                                         * room (a lane: the kit's pool is full) */
int slot_add(uint32_t t, uint32_t kind);                /* the stack's first empty slot, a default type; -1 full */
uint32_t track_len(uint32_t t);
void seq_twice(uint32_t t);                             /* main loop: twice as long, its steps (and a lane's locks) copied after */
/* a track's (or lane's) DIVIDER: 1-8 (16ths a step), or under 1: 0x81 1/2, 0x82 2/3, 0x83 1/3, 0x84 1/4 (steps faster
 * than the 16ths). On the knob, in order: 1/4, 1/3, 1/2, 2/3, 1 .. 8 (div_pos) */
#define DIV_N 16u
uint32_t div_pos(uint32_t code);
uint32_t div_code(uint32_t pos);
void div_ratio(uint32_t code, uint32_t *ticks, uint32_t *steps);   /* steps in so many 16ths */
char *div_name(uint32_t code, char *b);

/* ---- the drum machine: one a set, on any track (it plays its 8 lanes, not its own stacks). A lane is a sequence of
 * its own (NTRACK + lane: steps, length, divider, mute, a DRUMS sound) whose modules come from a pool of NKIT the
 * lanes share; it plays on a voice of its own. A kit (oss_sound.c) is 8 lanes' sounds. */
extern slot_t kit_slot[NKIT];
extern uint8_t kit_own[NKIT], lane_slot[NLANE][NSLOT];
extern volatile uint8_t kit_pic;                        /* the lane on show (main loop sets) */
extern volatile uint8_t pic_track;                      /* the track on show (main loop sets): its modules' pictures */
uint32_t kit_track(void);                               /* the track that is the drum machine; NTRACK: none */
uint32_t kit_used(void);                                /* pool slots in use */
int kit_load(uint32_t t, uint32_t kit);                 /* main loop: a kit's sounds on the lanes, the machine on track t */
void kit_park(void);                                    /* main loop: no track is the machine (its lanes kept) */
uint32_t kit_count(void);                               /* the factory kits (oss_sound.c) */
#ifdef RECESS
/* the drum machines (recess/rcs_mach.c): their knobs, pages, sounds and kits */
const sp_t *mach_param(uint32_t drum, uint32_t i);      /* a machine's knob i, or 0 when it is the drums' own */
const spage_t *mach_pages(uint32_t drum, uint32_t *n);  /* a machine lane's ENV pages */
const char *mach_about(const uint8_t *snd, uint32_t page);   /* KICK's, SNARE's page 4: its text by MODEL (0: the page's) */
void drum_ctx(uint32_t drum);                           /* whose knobs sound_param names (the lane on screen) */
uint32_t drum_ctx_now(void);
uint32_t drum_step(uint32_t drum, int32_t arg);         /* the DRUM knob: the machines first, then the classics */
void mach_defaults(uint8_t *snd, uint32_t drum);        /* a machine's first sound (its knobs and LAYER) */
uint32_t mach_npresets(void);
const char *mach_preset_name(uint32_t i);
uint32_t mach_preset_drum(uint32_t i);
uint32_t mach_preset_step(uint32_t i, int32_t arg);    /* PRESETS from sound i: arg on, machine by machine */
void mach_preset(uint8_t *snd, uint32_t i);             /* a sound: the drum, its knobs, its LAYER (the mix kept) */
uint32_t mach_preset_of(uint32_t code);                 /* a sound's S_PRESET: which machine sound (mach_npresets(): none). The
                                                         * first 128: MP_BASE + it; past them, 64 + (it - 128): RECESS has no
                                                         * sounds of your own there */
uint32_t mach_nkits(void);
uint32_t mach_unclassic(uint8_t *snd);                  /* a classic drum as the machines' nearest sound (1: it was one) */
const char *mach_kit_name(uint32_t k);
uint32_t mach_preset_at(uint32_t pos);                  /* PICK: the machine sound at a place (machine by machine), */
uint32_t mach_preset_pos(uint32_t i);                   /* a sound's place, */
const char *mach_preset_machine(uint32_t i);            /* its machine's name */
void mach_kit_sound(uint32_t k, uint32_t lane, uint8_t *snd);
void mach_gen_sound(uint32_t lane, uint32_t style, uint32_t how, uint32_t r);   /* GENERATE's SOUNDS (1 STYLE, 2 ANY): a lane's */
uint32_t mach_pick(uint32_t style, uint32_t lane, uint32_t r);   /* (tests) a role's pick in a style: its preset (none: past the last) */
uint32_t mach_pick_n(uint32_t style, uint32_t lane);
const char *lane_label(uint32_t l, char *b);            /* a lane's name on the grid: its sound's, short */
const sp_t *drum_param(uint32_t drum, uint32_t i);      /* (oss_sound.c) a knob of that drum's, whatever is on screen */
#define MP_BASE 128u                                    /* S_PRESET of a machine sound: MP_BASE + its index */
#endif
const char *kit_name(uint32_t k);
void kit_sound(uint32_t k, uint32_t lane, uint8_t *snd); /* kit k's sound for a lane */
uint32_t lane_of_note(uint32_t note);                   /* a General MIDI drum note's lane; NLANE: none */
extern const uint8_t LANE_GM[NLANE];                    /* each lane's own General MIDI note */
void rhythm_preview(uint32_t t, uint32_t k, uint8_t *out, uint32_t n);   /* rhythm module k's hits, as written */

void seq_init(void);                                    /* the saved set, or a plain one */
#ifdef OSS_TEST                                         /* the tests: every note the voices were given */
#define NHEARD_LOG 512u
typedef struct { uint8_t t, pitch, vel, st; uint16_t pass; int32_t gate; uint32_t at; } heard_t;
extern heard_t heard_log[NHEARD_LOG];
extern volatile uint32_t heard_n, seq_samples;
#endif
/* clearing (main loop): each keeps the track as it was first, for seq_undo */
void seq_clear_steps(uint32_t t);                       /* every step empty (modules kept, their edits of the steps gone) */
void seq_clear_track(uint32_t t);                       /* and its modules: STEPS + STEPS, 16 steps; its sound kept */
uint32_t seq_remove_steps(uint32_t t, const uint8_t *steps, uint32_t n);   /* those steps out, the rest move up: how many */
int seq_undo(void);                                     /* the track as before the last change kept (again: redo); -1 none */
void seq_keep(uint32_t t);                              /* keep track (or lane) t as it is, for seq_undo */
uint32_t seq_undo_of(void);                             /* the track (or lane) seq_undo would bring back (255: none) */
uint32_t seq_copy_track(uint32_t from);                 /* into the next empty track (kept for undo): which; NTRACK none */
void seq_plain(void);                                   /* a plain set: track 1 plays what's written, the rest empty */
void seq_demo(void);                                    /* the demo: four tracks that change themselves */
void seq_advance(uint32_t n);                           /* render: n frames have passed */
void seq_time(uint32_t t);                              /* render: this slice's time (ticks; following MIDI clock) */
void seq_play(void);                                    /* main loop: PLAY (on a LINK's follower: the leader asked) */
void seq_stop(void);
void seq_play_now(void);                                /* main loop: here, whatever LINK says */
void seq_stop_now(void);
void seq_shift(float samples);                          /* render: the internal clock that many samples on (LINK) */

/* ---- LINK (oss_link.c): two FM-1s as one, over Bluetooth MIDI; GLO > LINK ---- */
extern const char *const LINK_NAME[3];
int link_midi(uint32_t st, uint32_t d1, uint32_t d2);   /* main loop: 1 when the message was the link's */
int link_play(void);                                    /* main loop: 1 when PLAY / STOP go to the leader instead */
int link_stop(void);
int link_following(void);                               /* FOLLOW, and the leader heard */
int link_needs_dock(void);                              /* LINK on, but the dock has no midi_out */
void link_block(uint32_t t0, float tps);                /* render: a block begins (its ticks; ticks a sample) */
void link_at(uint32_t t);                               /* render: the next 64 samples' ticks */
int link_start(uint32_t n, float *off, uint32_t *bph);  /* render: PLAY waits: 1 now (off samples in) */
void link_stopped(void);
void link_pair(uint32_t pair, float s);                 /* render: a pair of 16ths begins, s samples in */
float link_rate(void);                                  /* render: the follower's steps' length, x */
uint32_t link_state(void);                              /* 0 off, 1 not heard, 2 searching, 3 locked, 4 both alike, 5 free */
uint32_t link_other(void);                              /* the other's: 0 none, 1 LEAD, 2 FOLLOW */
int32_t link_delay_us(void), link_err_us(void), link_drift_ppm(void);
void link_reset(void);
#ifdef OSS_TEST
uint32_t link_own(uint32_t pair);
uint32_t link_offset(void);
#endif
void seq_midi_rt(uint32_t st);                          /* main loop: a realtime message from USB */
void seq_preview(void);                                 /* main loop: disp from the tracks as written */
int seq_save(void);                                     /* 0 saved */
int seq_load(void);
const char *note_name(uint32_t p, char *buf);           /* "C3", "C#3"; REST: "--" */
const char *fmt_value(const mod_info_t *mi, uint32_t i, int32_t v, char *buf);

/* ---- modulation ----
 * 8 modulators and 64 routes. A route adds (amount x its source, scaled by VIA's source if it has one) to a knob as
 * the sequencer and the voice read it; the knob as set is never changed. Destinations, as one number:
 *   0x1000 | t << 8 | s << 4 | p   track t's slot s (0-2 rhythm, 3-5 pitch, 6-9 FX), knob p (0-7; 8 its link,
 *                                  10 the link's amount, 11 when, 12 every, 13 chance)
 *   0x2000 | t << 4 | w            track t's steps (w 0), divider (1), mute (2): taken at the start of its next pass
 *   0x3000 | w                     tempo (0), swing (1)
 *   0x4000 | t << 6 | p            track t's sound's knob p (0-63)
 *   0x5000 | m << 4 | p            modulator m's knob p */
#define NMOD 8u
#define NROUTE 64u
#define DP_LINK 8u
#define DP_AMOUNT 10u
#define DP_WHEN 11u
#define DP_EVERY 12u
#define DP_CHANCE 13u
#define DP_N 14u
enum { M_OFF, M_LFO, M_SH, M_ENV, M_STEP, M_CHAOS, M_VELO, M_CC, M_PRESS,
       M_BOUNCE, M_LORENZ, M_DRUNK, M_SPRING, M_FOLLOW, M_LOUD, M_PHRASE, M_MATH, M_BREATH, M_HEART, M_ORBIT, M_PENDULUM, M_SCRATCH,
       M_NTYPES };   /* (new ones last: a set
                                                         * keeps its numbers) */
enum { F_SHAPE = 16, F_STEPS, F_RATE, F_HZ, F_MS, F_TRACK, F_ONOFF, F_DROP, F_MOD, F_MODN, F_BARS };   /* modulators' knob formats */
#ifdef RECESS
#define NHIT NLANE                                      /* what ENV, VELOCITY, BOUNCE... follow: RECESS's lanes */
#else
#define NHIT NTRACK                                     /* ... OLDSCHOOL's tracks (a lane's note: the LANES track's) */
#endif

typedef struct {
    uint8_t type, p[8];                                 /* p stored as value - lo, like a module's */
    int8_t val[16];                                     /* STEP: its values, -100..100 */
} modl_t;
typedef struct { uint8_t src, via; int8_t amount; uint8_t spare; uint16_t dest; } route_t;   /* src 0: free; 1..8 */

extern const mod_info_t MOD_INFO[M_NTYPES];
extern modl_t mods[NMOD];
extern route_t routes[NROUTE];
extern volatile int16_t mod_out[NMOD];                 /* what each plays now: -32767..32767 (0.. for one-sided) */
extern volatile uint8_t cc_val[128];                   /* MIDI CC in, for MIDI CC modulators */
extern volatile uint8_t key_pressure;

/* HOME > PERFORM: what the white keys do while held (the main loop sets, the engine plays) */
enum { PF_STUTTER, PF_REVERSE, PF_HALF, PF_JUMP, PF_REROLL, PF_FREEZE, PF_BURST, PF_INVERT, PF_FILL, PF_N };
extern volatile uint32_t perf;                          /* bit PF_*: held now */
extern volatile uint32_t perf_jump;                     /* JUMP: counted presses */
extern int32_t weather_now;                             /* WEATHER's drift now, -100..100 (render) */

/* scenes and the song (oss_scene.c, main loop): a scene is every track's knobs, sound and mute; the crossfader goes
 * from scene A to scene B; the song plays scenes, so many bars each */
#define NSONG 16u
typedef struct { uint8_t scene, bars; } song_t;         /* scene 0.., SONG_END: the song ends (and starts again) */
#ifdef RECESS
#define NSCENE 4u
#define SONG_END 4u
#define SC_A 0u                                         /* (a new set fades scene 1 to 2) */
#define SC_B 1u
typedef struct { uint8_t used, mute[NTRACK], p[NTRACK][NRH + NPI + NFX][8], snd[NTRACK][NS]; } scene_t;
extern scene_t scenes[NSCENE];
#define KSND 43u                                        /* (RECESS: with its filter, choke, PUMP, MACROS, machine, LAYER, MODEL) */
#define KSND_OLD 28u                                    /* (sets kept before the machines) */
#define KSND_M8 38u                                     /* (sets kept before the machines' MODEL and page 4) */
typedef struct { uint8_t mute[NLANE], snd[NLANE][KSND], p[NKIT][8]; } kscene_t;   /* the drum machine's part of a scene */
extern kscene_t kscenes[NSCENE];
void kscene_init(void);
#else
/* OLDSCHOOL: eleven, a section each (a black key each). Most of what one holds is the same as another's, so each track's
 * part is a block from a pool, one block for every section it's alike in; a change in one gives it a block of its own */
enum { SC_INTRO, SC_A, SC_A2, SC_B, SC_B2, SC_C, SC_D, SC_BUILD, SC_DROP, SC_BREAK, SC_OUTRO, NSCENE };
#define SONG_END 11u
#define KSND 24u                                        /* a lane's sound in a scene: its first knobs (the common ones, the drum's) */
#define NSCB 36u                                        /* the pool: each track's knobs, sound and KEY */
#define NKB 4u                                          /* and the LANES' */
typedef struct { uint8_t lock, p[NSLOT][8], snd[NS]; } scb_t;
typedef struct { uint8_t snd[NLANE][KSND], p[NKIT][8]; } kscb_t;
typedef struct { uint8_t used, kit, mute, lmute, b[NTRACK], line, half; int8_t key; } scene_t;   /* the mutes: a bit a track, a bit a
                                                         * lane; the blocks; its LINES (LI_*), at HALF speed, its KEY (semitones) */
/* LINES: how a section plays the written steps: always the same lines, so the song stays one piece. VARIED: every other
 * time round another ending; ANSWER: the second half first (a top line's a third up); SPARSE: every other note, longer.
 * The top lines and the stabs; VARIED the bass too. Never the drums nor a pad's chords */
enum { LI_WRITTEN, LI_VARIED, LI_ANSWER, LI_SPARSE, LI_N };
#define SECT_KEY 12                                     /* (KEY: this far up or down) */
extern const char *const LINE_NAME[LI_N];
extern volatile uint8_t sect_line, sect_half, sect_who, sect_low, sect_up;   /* as it plays now; the tracks it's for, the basses,
                                                         * the ones that may move up (a bit each) */
extern volatile int8_t sect_key;
extern volatile uint32_t sect_t0;                       /* (HALF: counted from this 16th, a bar's first) */
void sect_set(uint32_t line, int32_t key, uint32_t half);
extern scene_t scenes[NSCENE + 1u];                     /* (one more: a section as it was before VARY) */
extern scb_t scb[NSCB];
extern kscb_t kscb[NKB];
extern uint8_t vary_of;                                 /* (the section the last is of; NSCENE: none) */
extern const char *const SECTION_NAME[NSCENE + 1u];
#define SCB(sc, t) (&scb[scenes[sc].b[t] % NSCB])       /* (a used scene's) */
int scene_put(uint32_t sc, uint32_t t, const scb_t *b); /* a track's part of a scene: 0, or -1 no room (as it was) */
int scene_kput(uint32_t sc, const kscb_t *k);
void scene_drop(uint32_t i);                            /* nothing kept there */
void scene_bring(uint32_t i);                           /* as scene_recall, the screens' previews left */
void scene_free(void);                                  /* none of them kept */
void vary(uint32_t sc);                                 /* (oss_gen.c) SECTIONS' VARY: another version of one */
int vary_back(uint32_t sc);
#endif
void scene_swap(uint32_t t, uint32_t si, uint32_t sj);  /* (a module moved) two slots' knobs, in every scene */
void scene_copy(uint32_t t, uint32_t si, uint32_t t2, uint32_t sj);   /* (a module copied) */
extern song_t song[NSONG];
enum { SE_CUT, SE_FILL, SE_RISER, SE_NOKICK, SE_SILENCE, SE_STUTTER, SE_FADE, SE_SURPRISE, SE_N };   /* how an entry ends */
extern uint8_t song_end[NSONG];
extern const char *const SONG_END_NAME[SE_N];
extern uint8_t song_at;                                 /* the song's entry playing */
int scene_store(uint32_t i);                            /* 0; -1: no room (OLDSCHOOL) */
void scene_recall(uint32_t i);
void scene_take(uint32_t t, uint32_t with_snd);         /* (ENDLESS, DICE: the song on) a track's knobs (and its sound) into every scene */
void song_restart(void);
void scene_sound(uint32_t t, uint32_t was);             /* (OLDSCHOOL, a sound picked, the song on) into every scene that had the old one */
uint32_t song_pos(void);
extern uint8_t scene_live;                              /* the scene the set is now (NSCENE: none) */
void scene_before(void);                                /* (OLDSCHOOL, the song on) around what's done on the panel: */
uint32_t scene_stick(void);                             /*  what it changed, kept in that scene (0: nothing) */
uint32_t scene_plays(uint32_t sc, uint32_t t);          /* (OLDSCHOOL, HOME > SECTIONS) track t heard in scene sc */
int scene_play(uint32_t sc, uint32_t t, uint32_t on);   /*  and made so (a scene with nothing kept: the set as it is, first) */
void song_cue(void);                                    /* (OLDSCHOOL) PLAY: the first entry's scene in */
void song_tick(uint32_t tk);                            /* render, as a 16th begins: the entry's ENDING */
extern uint8_t se_now;
extern volatile uint8_t se_hush, se_stut;
extern uint8_t song_gated;
void song_gate(float *l, float *r, float *d, float *rv, float *c, uint32_t n);
extern uint8_t gen_built;                               /* (OLDSCHOOL) the style GENERATE last built (RANDOM's pick; GS_N: none yet) */
extern uint8_t gen_mine;                                /* (OLDSCHOOL) the tracks whose sound you picked, a bit each */
extern uint8_t gen_change, dice_snd;                    /* (OLDSCHOOL) AMBIENT's CHANGE (AUTO_BARS's place); HOME > DICE's SOUND */
uint32_t track_dice(uint32_t t, uint32_t what);         /* (OLDSCHOOL) HOME > DICE: a track rolled (1 notes, 2 modules, 4 FX, 8 sound) */
void scene_fade(void);                                  /* set.scene_a to set.scene_b, by set.fade */
void scene_poll(void);                                  /* main loop: the song moves on */
void scene_init(void);
uint32_t capture(uint32_t from);
void seq_reroll(uint32_t t);
void shadow_add(uint32_t note);                         /* main loop: a key played, for SHADOW */                            /* RE-ROLL: the track's random modules roll their dice again */
extern char oracle_said[96];                            /* the ORACLE's last card */
extern volatile uint32_t oracle_n;                      /* cards drawn */                        /* what a track played, into the next empty track: which (NTRACK: none) */
extern uint8_t key_now;                                 /* the key's root now: GLO's, walked */
#define NSCALE 22u                                      /* the moods (scales): CHROMATIC .. BLUES, then HARMONIC MINOR,
                                                         * MELODIC MINOR, LOCRIAN, PHRYGIAN DOMINANT, then HUNGARIAN MINOR,
                                                         * DOUBLE HARMONIC, LYDIAN DOMINANT, WHOLE TONE, HIRAJOSHI, KUMOI,
                                                         * IN SEN, PELOG */
enum { SC_THEKEY = 14u, SC_THECHORD = 15u };            /* SCALE's (the FX) past the first 14 moods; the new ones after */
/* GLO > THE KEY's walks: by an interval (FIFTHS..RANDOM), or by what the key is (the relative, the parallel, a mode
 * brighter or darker, a chromatic mediant, a key near home) */
enum { WD_FIFTHS, WD_FOURTHS, WD_UP, WD_DOWN, WD_RANDOM, WD_RELATIVE, WD_PARALLEL, WD_BRIGHTER, WD_DARKER, WD_MEDIANTS,
       WD_NEAR, WD_N };
/* a track's KEY (FX's last stage): what its notes are pulled into, after the FX */
enum { KY_FREE, KY_KEY, KY_CHORD, KY_BRIGHTER, KY_DARKER, KY_PARALLEL, KY_PENT, KY_N };
extern const char *const KY_NAME[KY_N], *const WD_NAME[WD_N];
extern uint8_t trk_lock[NTRACK], trk_spice[NTRACK], trk_live[NTRACK];
#ifdef RECESS
extern uint8_t scene_lock[NSCENE][NTRACK];              /* each scene's KEYs */
#endif
                                                          /* KEY, SPICE (%), LIVE KEYS (0 locked, 1 free) */
extern uint8_t mood_now;                                /* the key's mood now (a walk may change it) */
extern uint16_t chord_mask;                             /* the chord now: bit pc */
extern uint8_t chord_root;                              /* its root (pc) */
extern uint8_t voicing[4];                              /* the chord as four voices, led smoothly from the last (VOICE) */
/* the chord modules (oss_chord.c): LISTEN takes the chord from the keys, MIDI or the tracks; the ARP plays held keys */
int listen_midi(uint32_t ch, uint32_t key, uint32_t vel);   /* main loop: MIDI in on a LISTEN's channel: 1 taken */
void listen_key(uint32_t t, uint32_t key, uint32_t vel);    /* main loop: a key on track t (its LISTEN: THE KEYS) */
int arp_key(uint32_t t, uint32_t key, uint32_t vel);        /* main loop: a key on track t, playing, with an ARP: 1 taken */
uint32_t arp_held(uint32_t t);                          /* the keys its ARP holds (latched or held) */
const char *chord_name(uint32_t root, uint32_t mask, char *b);   /* "C MINOR", "G SEVENTH" */
int listen_of(const slot_t *s, uint32_t *root, uint32_t *mask);   /* a LISTEN's chord: 1 it has one */
uint32_t groove_late(uint32_t style, uint32_t st);      /* GROOVE: how late step st plays, in 48ths of a step */
uint32_t lock_pcs(uint32_t t);                          /* the notes track t is pulled into now (bit pc); 0: free */
uint32_t lock_note(uint32_t p, uint32_t pcs, uint32_t was);   /* p into pcs: the nearest, a tie leaning off was */
uint32_t lock_move(uint32_t p, int32_t k, uint32_t pcs);      /* k notes of pcs up (or down) from p */
uint32_t lock_of(uint32_t lock, uint32_t root, uint32_t mood, uint32_t *r2, uint32_t *m2);   /* a lock's key: its root, mood */
uint32_t pcs_of(uint32_t root, uint32_t mood);          /* a key's notes (bit pc) */
#ifndef RECESS
#define DICE_WHAT set.spare[2]                          /* (HOME > DICE: what it leaves, 1 notes, 2 modules, 4 FX; above: an old
                                                         * WILD, unused) */
#define AUTO_DICE set.spare[3]                          /* (AMBIENT's CHANGE as it plays: AUTO_BARS's place) */
#define AUTO_N 6u
extern const uint8_t AUTO_BARS[AUTO_N];
uint32_t lane_dice(uint32_t l, uint32_t what, uint32_t wild);   /* main loop: a lane rolled (1 steps, 2 modules, 4 FX); what it did */
#endif
uint32_t pcs_pent(uint32_t root, uint32_t mood);        /* its five safest (no half steps) */
void key_walk_to(uint32_t *root, uint32_t *mood, uint32_t dir, uint32_t home_r, uint32_t home_m, uint32_t r);   /* a walk */
extern const char *const SCALE_NAME[], *const ROOT_NAME[];                   /* the keys' aftertouch, 0..127, for PRESSURE */

void mod_init(void);                                    /* main loop, first: tables, and nothing playing */
void mod_block(uint32_t n);                             /* render: n frames, after the sequencer's */
void mod_hit(uint32_t t, uint32_t vel, uint32_t pitch);   /* render: track t (RECESS: lane t) played a note (ENV, VELOCITY,
                                                         * BOUNCE, SPRING, FOLLOW) */
uint32_t mod_bip(uint32_t m);                           /* modulator m goes both ways (-1..1), not 0..1 */
float voice_level(uint32_t t);                          /* (LOUDNESS) track t's voices (RECESS: lane t's): how loud now, 0..1 */
extern volatile uint8_t meter_on;                       /* GLO > MIXER on show: the meters measure */
void voice_meters(float *pk, float *out, float *guard); /* its meters: each track's (and lane's, NSEQ) peak and the mix's since
                                                         * last asked, 0..1+; the guard's gain now (1: not turning down) */
uint32_t voice_gate(uint32_t t);                        /* (FOLLOW's GATE) a note of track t's sounding, held */
void mod_defaults(void);                                /* main loop: the first set's modulators and routes */
int32_t mod_get(uint32_t m, uint32_t i);                /* a modulator's knob as set */
void mod_set(uint32_t m, uint32_t i, int32_t v);
void mod_type(uint32_t m, uint32_t type);               /* its defaults */
uint32_t mod_bipolar(uint32_t type);
const char *mod_name(uint32_t m, char *buf);            /* "1 LFO", "3 S&H" */
const char *mod_fmt(uint32_t m, uint32_t i, char *buf); /* a knob's value in words ("2 BARS", "0.50 HZ") */
const char *mod_rate(uint32_t m, char *buf);            /* how fast, in words ("" if it has no rate) */

uint16_t dest_slot(uint32_t t, uint32_t si, uint32_t p);
uint32_t slot_index(uint32_t kind, uint32_t i);        /* 0-2 rhythm, 3-5 pitch, 6-9 FX */
int dest_range(uint32_t dest, int32_t *lo, int32_t *hi);   /* 0: not a destination (now) */
int32_t dest_set(uint32_t dest);                        /* as set */
int32_t dest_live(uint32_t dest);                       /* as played */
uint32_t dest_routes(uint32_t dest);                    /* how many routes go to it */
const char *dest_name(uint32_t dest, char *buf);        /* "TRACK 2 EUCLID PULSES", "VOICE CUTOFF" */
int route_turn(uint32_t src, uint32_t dest, int32_t by);   /* main loop: LFO held + a knob; the route's index, -1 */
void route_remove(uint32_t r);
uint32_t route_count(void);
int route_ok(const route_t *r);                         /* a route a saved set may hold */

/* what the sequencer and the voice read (render): a knob with its routes, clamped to its range */
int32_t slot_live(const slot_t *s, uint32_t kind, uint32_t i);
uint32_t dyn_g(const slot_t *s, uint32_t st, uint32_t len, uint32_t pass);   /* DYNAMIC: how loud there, 0..100 */
uint32_t slot_u8_live(const slot_t *s, uint32_t p, uint32_t v, uint32_t lo, uint32_t hi);   /* link, amount, when... */
int32_t live_off(uint32_t dest);                        /* the routes' sum, in the knob's own units */
uint32_t voice_live(uint32_t t, uint32_t i);           /* track t's voice's knob i, as played */
RAMCODE void voice_live_all(uint32_t t, uint8_t *q);            /* all NS of them (render: a block's sound) */

/* the sequencer's clock, for synced modulators: 16ths since PLAY (or free, at the tempo, when stopped) */
float seq_clock(void);
float seq_sixteenth(void);                              /* samples in a 16th at the tempo (no swing) */

/* GENERATE and FREE (oss_gen.c, HOME): tracks built in a style; a track free of its steps. Saved with the set */
enum { GS_RANDOM, GS_AMBIENT, GS_IDM, GS_TECHNO, GS_ACID, GS_DUBTECHNO, GS_BREAKS, GS_HOUSE, GS_LOFI,
#ifndef RECESS
       GS_GARAGE, GS_DOWNTEMPO, GS_ARCADE,
#endif
       GS_N };
enum { PART_KICK, PART_HAT, PART_SNARE, PART_PERC, PART_KIT, PART_BASS, PART_ACID, PART_LEAD, PART_PAD, PART_BELL, PART_STAB, PART_N };
enum { FREE_OFF, FREE_SKIP, FREE_WRITE, FREE_N };
#define ENDLESS_N 5u                                    /* ENDLESS: off, every 4, 8, 16, 32 bars */
#define EVERY_N 6u                                      /* WRITE: every 1, 2, 4, 8, 16, 32 bars */
typedef struct {
    uint8_t style, complexity, density, endless, lock, next;   /* lock: tracks kept (bits); next: ENDLESS's turn */
    uint8_t free[NTRACK], every[NTRACK], part[NTRACK];  /* FREE_*, an EVERY_BARS index, the part it was built as */
} gen_t;
extern gen_t gen;
extern const char *const STYLE_NAME[GS_N], *const PART_NAME[PART_N], *const FREE_NAME[FREE_N];
uint32_t gen_style_part(uint32_t style, uint32_t t);    /* (PICK) the part a style gives track t */
extern const uint8_t ENDLESS_BARS[ENDLESS_N], EVERY_BARS[EVERY_N];
extern char gen_said[40];                               /* what ENDLESS did, for the screen */
extern volatile uint32_t gen_n;
void gen_defaults(void);
uint32_t gen_part(uint32_t t);
uint32_t gen_part_shown(uint32_t t);                    /* what GENERATE would build there (PART_N: nothing, AMBIENT) */
void gen_build_all(void);                               /* main loop: every track not kept */
void gen_build(uint32_t t);
void gen_free(uint32_t t, uint32_t mode);               /* FREE: OFF, SKIP (its stacks filled), WRITE (steps written now) */
void gen_write(uint32_t t);
#ifndef RECESS
/* the last builds, from their dice: the same seed and knobs, the same song (oss_gen.c). SAVE stars one: it isn't pushed out,
 * and is kept in the FM-1's settings (oss_ui.c) as long as GENERATE writes the same: change what it does, raise GEN_VER */
#define GEN_VER 2u                                      /* (1-15; the test knows each style's songs from a seed) */
#define GEN_SAME(b) ((b).style >> 4 == GEN_VER || ((b).style >> 4 == 1u && (b).style & 15u && (b).cx <= 100u))   /* (it still makes b's song:
                                                         * 1's all but RANDOM, fewer styles to pick from, and COMPLEX ALL, fewer modules) */
#define NBUILD 8u
typedef struct { uint32_t seed; uint8_t style, cx, dens, how, form, kit, deck, card; } build_t;   /* style: + GEN_VER << 4; how: its
                                                         * tracks, + 16 the song on, + 32 starred; what it must not repeat (the
                                                         * form, the kit) and COMPLEX ALL's deck, as they were */
extern build_t builds[NBUILD];                          /* (the oldest first) */
extern uint8_t build_n, build_at;                       /* how many; which one the set is (NBUILD: none of them) */
int gen_step(int32_t by);                               /* that many builds on (back: under 0), built again; -1: no more */
int gen_star(void);                                     /* 1 starred, 0 no more, -1 no build, -2 one must stay free */
extern uint8_t gen_tracks;                              /* GENERATE's TRACKS: how many its next build fills (1-8) */
void gen_take_tracks(void);
#endif
void gen_poll(void);                                    /* main loop: every bar */
#ifndef RECESS
/* SEQ > WRITE (OLDSCHOOL): a track's steps written from its own settings and a seed (the same seed, the same steps) */
enum { WR_DENS, WR_LEN, WR_RHY, WR_SCALE, WR_LOW, WR_RANGE, WR_SHAPE, WR_REP, WR_VARY, WR_ACC, WR_SLIDE, WR_N };
enum { RY_FREE, RY_BEAT, RY_OFF, RY_SYNC, RY_EVEN, RY_BURST, RY_N };   /* RHYTHM: where the notes go first */
enum { SH_WALK, SH_LEAPS, SH_RISE, SH_FALL, SH_ARCH, SH_CHORD, SH_PEDAL, SH_ONE, SH_N };   /* SHAPE: how the notes move */
#define WLEN_MIXED 17u                                  /* LENGTH: 1..16 (sixteenths of a step), 17 each its own */
#define WREP_N 10u
extern const uint8_t WREP[WREP_N];                      /* REPEAT: the steps repeated (0: none) */
extern const char *const RY_NAME[RY_N], *const SH_NAME[SH_N];
extern uint8_t wr_raw[NTRACK][WR_N];                    /* by track: 0 its default, else the value + 1 (kept with the set) */
uint32_t wr_get(uint32_t t, uint32_t i);
uint32_t wr_hi(uint32_t i);                             /* (all from 0 but LENGTH, RANGE: from 1) */
void wr_set(uint32_t t, uint32_t i, int32_t v);         /* (clamped) */
uint32_t seq_write(uint32_t t, uint32_t seed);          /* writes; gives back its steps' sum, to know them again */
uint32_t seq_write_sum(uint32_t t);
uint32_t seq_write_seed(void);                         /* (a new one: the UI's dice) */
void wr_pack(uint8_t *b);                               /* (the set: 9 bytes a track) */
void wr_unpack(const uint8_t *b);
#endif

/* the shared effects (oss_fx.c): their settings, GLO > EFFECTS; saved with the set */
enum { X_DLEVEL, X_RLEVEL, X_CLEVEL, X_WASH,           /* EFFECTS: what comes back of each, the delay into the reverb */
       X_DTIME, X_DFEED, X_DTONE, X_DWIDTH,             /* DELAY */
       X_RSIZE, X_RDECAY, X_RTONE, X_RMOTION,           /* REVERB */
       X_CRATE, X_CDEPTH, X_CTIME, X_CFEED,             /* CHORUS */
       X_SAMOUNT, X_SINT, X_STONE,                      /* SHIMMER: the reverb's tail pitched up, fed back into it */
       X_GLEVEL, X_GSIZE, X_GDENS, X_GSCAT,             /* (GRAINS', gone: their places kept, so a set's STUTTER slice */
       X_GPITCH, X_GBACK, X_GFREEZE, X_GWASH,           /*  stays where it was) */
       X_SLICE,                                         /* STUTTER (PERFORM's held keys, on the sound): its slice */
       X_N };
extern uint8_t fxs[X_N];
void fx_defaults(void);
const char *fx_name(uint32_t i);
uint32_t fx_hi(uint32_t i);
const char *fx_value(uint32_t i, uint32_t v, char *buf); /* in words: 3/16, 2.4S, FOREVER, 0.80HZ */
float fx_decay_s(uint32_t v);                           /* REVERB's DECAY, in seconds */
float fx_delay_time(void);                              /* the delay's time as it plays, in seconds (a long one folded) */

/* ---- the screens ---- */
void ui_init(void);
void ui_event(uint32_t ev, int32_t arg);
void ui_draw(uint32_t full);
void ui_key(uint32_t key, uint32_t vel);                /* a note in (keys or MIDI): play it, record it */
void ui_note(uint32_t key, uint32_t vel);               /* a note from MIDI: in SEQ, F3-G5 act as the keys (LOCAL OFF) */
uint32_t ui_track(void);                                /* the track chosen (MIDI in plays and sets its voice) */
uint32_t ui_edit(void);                                 /* what ENV shows: the track, or (the drum machine) its lane */
uint32_t ui_where(void);                                /* the section and its page: section << 8 | page (the tests) */
void ui_forget(void);                                   /* every section opens on its first page again (the tests) */
uint32_t ui_help(void);                                 /* (the tests) HELP: 0 closed, else 1 + its first line shown */
#endif
