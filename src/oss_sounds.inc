/* SPDX-License-Identifier: GPL-3.0-only */
/* the factory sounds: FAC(name, engine, kind, what differs from the engine's own: index, value pairs, END). oss_sound.c reads
 * it twice: the names, then the rest end to end (fixed places of 48 bytes were a third empty). New ones only ever at the end */
    FAC("BASS", E_ANALOG, PK_BASS, A_TUNE2, 52, A_MIX, 50, A_SUB, 60, A_CUTOFF, 50, A_RES, 40, A_FENV, 100, A_FD, 45, A_FS, 20,
                        A_AD, 70, A_AS, 90, A_AR, 20, END)
    FAC("ACID", E_ANALOG, PK_BASS, A_MIX, 0, A_CUTOFF, 35, A_RES, 105, A_FENV, 115, A_FD, 35, A_FS, 0, A_FR, 20, A_AD, 80, A_AS, 110,
                        A_AR, 10, S_GLIDE, 30, A_FDRIVE, 40, S_DRIVE, 30, END)
    FAC("PAD", E_ANALOG, PK_PAD, A_WAVE2, 0, A_DETUNE2, 76, A_MIX, 64, A_CUTOFF, 60, A_RES, 20, A_FENV, 76, A_FA, 80, A_FD, 90,
                       A_FS, 80, A_FR, 90, A_AA, 85, A_AD, 90, A_AS, 110, A_AR, 95, A_L1RATE, 30, A_L1CUT, 20,
                       S_CHORUS, 70, S_REVERB, 70, END)
    FAC("LEAD", E_ANALOG, PK_LEAD, A_WAVE1, 1, A_SHAPE1, 30, A_WAVE2, 0, A_TUNE2, 76, A_MIX, 30, A_CUTOFF, 80, A_RES, 50, A_AD, 70,
                        A_L1RATE, 70, A_L1PITCH, 8, S_GLIDE, 20, S_DELAY, 40, END)
    FAC("PLUCK", E_ANALOG, PK_KEYS, A_WAVE2, 2, A_MIX, 40, A_CUTOFF, 40, A_RES, 50, A_FENV, 110, A_FD, 40, A_FS, 0, A_AD, 50,
                         A_AS, 0, A_AR, 40, S_REVERB, 40, S_DELAY, 30, END)
    FAC("BRASS", E_ANALOG, PK_LEAD, A_WAVE2, 0, A_DETUNE2, 70, A_MIX, 50, A_CUTOFF, 50, A_FENV, 100, A_FA, 40, A_FD, 70, A_FS, 60,
                         A_AA, 30, A_AD, 80, A_AS, 100, END)
    FAC("SUB", E_ANALOG, PK_BASS, A_WAVE1, 3, A_MIX, 0, A_SUB, 40, A_CUTOFF, 90, A_FENV, 64, A_AD, 60, A_AS, 110, END)
    FAC("WOBBLE", E_ANALOG, PK_BASS, A_TUNE2, 52, A_CUTOFF, 40, A_RES, 70, A_L1RATE, 70, A_L1CUT, 90, A_FDRIVE, 50, END)
    FAC("E.PIANO", E_FM, PK_KEYS, F_ALGO, 3, F_TOUCH, 90, F_OP + 2, 110, F_OP + 3, 80, F_OP + 6, 60, F_OP + 7, 50, F_OP + 10, 100,
                       F_OP + 11, 70, F_OP + 12, 16, F_OP + 14, 30, F_OP + 15, 20, F_AD, 90, F_AS, 40, F_AR, 60,
                       S_CHORUS, 50, END)
    FAC("BELL", E_FM, PK_KEYS, F_ALGO, 3, F_OP + 2, 120, F_OP + 3, 110, F_OP + 4, 6, F_OP + 6, 70, F_OP + 7, 80, F_OP + 8, 3,
                    F_OP + 10, 90, F_OP + 11, 100, F_OP + 12, 4, F_OP + 14, 60, F_OP + 15, 70, F_AD, 100, F_AS, 0,
                    F_AR, 100, S_REVERB, 60, END)
    FAC("FM BASS", E_FM, PK_BASS, F_ALGO, 0, F_FEEDBACK, 30, F_OP + 2, 120, F_OP + 3, 127, F_OP + 6, 80, F_OP + 7, 50,
                       F_OP + 8, 3, F_OP + 10, 40, F_OP + 11, 40, F_OP + 14, 0, F_AD, 60, F_AS, 100, F_AR, 20, END)
    FAC("MARIMBA", E_FM, PK_KEYS, F_ALGO, 0, F_OP + 2, 110, F_OP + 3, 60, F_OP + 4, 7, F_OP + 6, 60, F_OP + 7, 30, F_OP + 10, 0,
                       F_OP + 14, 0, F_AD, 60, F_AS, 0, F_AR, 50, S_REVERB, 40, END)
    FAC("ORGAN", E_FM, PK_KEYS, F_ALGO, 7, F_OP + 0, 0, F_OP + 2, 90, F_OP + 3, 127, F_OP + 4, 1, F_OP + 6, 110, F_OP + 7, 127,
                     F_OP + 8, 3, F_OP + 10, 80, F_OP + 11, 127, F_OP + 12, 5, F_OP + 14, 60, F_OP + 15, 127, F_AA, 5,
                     F_AS, 120, F_AR, 20, F_VIB, 10, S_CHORUS, 60, END)
    FAC("METAL", E_FM, PK_KEYS, F_ALGO, 1, F_FEEDBACK, 80, F_OP + 4, 2, F_OP + 6, 100, F_OP + 8, 4, F_OP + 10, 90, F_OP + 12, 6,
                     F_OP + 14, 80, F_AD, 70, F_AS, 20, END)
    FAC("GLASS", E_FM, PK_KEYS, F_ALGO, 4, F_OP + 2, 100, F_OP + 4, 3, F_OP + 6, 80, F_OP + 7, 100, F_OP + 8, 5, F_OP + 10, 60,
                     F_OP + 12, 10, F_OP + 14, 50, F_AD, 100, F_AS, 30, F_AR, 90, S_REVERB, 70, S_DELAY, 30, END)
    FAC("CLAV", E_FM, PK_KEYS, F_ALGO, 0, F_FEEDBACK, 40, F_OP + 6, 90, F_OP + 7, 40, F_OP + 4, 5, F_AD, 40, F_AS, 0, F_AR, 20, END)
    FAC("KICK 808", E_DRUMS, PK_DRUMS, D_DRUM, DR_KICK, D_DECAY, 90, D_TONE, 20, D_SNAP, 20, D_PUNCH, 60, END)
    FAC("KICK 909", E_DRUMS, PK_DRUMS, D_DRUM, DR_KICK, D_DECAY, 55, D_TONE, 70, D_SNAP, 80, D_PUNCH, 90, S_DRIVE, 40, END)
    FAC("SNARE", E_DRUMS, PK_DRUMS, D_DRUM, DR_SNARE, D_DECAY, 50, D_TONE, 70, D_SNAP, 90, END)
    FAC("CLAP", E_DRUMS, PK_DRUMS, D_DRUM, DR_CLAP, D_DECAY, 50, D_TONE, 50, S_REVERB, 30, END)
    FAC("CLOSED HAT", E_DRUMS, PK_DRUMS, D_DRUM, DR_HAT, D_DECAY, 20, D_TONE, 80, END)
    FAC("OPEN HAT", E_DRUMS, PK_DRUMS, D_DRUM, DR_HAT, D_DECAY, 75, D_TONE, 80, END)
    FAC("TOM", E_DRUMS, PK_DRUMS, D_DRUM, DR_TOM, D_DECAY, 60, D_PUNCH, 60, S_REVERB, 30, END)
    FAC("KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, END)
    /* ambient, and the rest of the new engines */
    FAC("SUPERSAW", E_SWARM, PK_PAD, W_DETUNE, 72, W_WIDTH, 110, W_MOTION, 30, A_CUTOFF, 96, A_RES, 15, A_FENV, 64, A_AA, 5, A_AD, 80,
                                   A_AS, 110, A_AR, 55, S_CHORUS, 30, S_REVERB, 50, END)
    FAC("STRINGS", E_SWARM, PK_PAD, W_VOICES, 1, W_DETUNE, 42, W_WIDTH, 90, A_CUTOFF, 72, A_FENV, 72, A_FA, 70, A_FD, 90, A_FS, 70,
                                  A_AA, 76, A_AR, 88, A_L1RATE, 52, A_L1PITCH, 9, S_CHORUS, 50, S_REVERB, 60, END)
    FAC("HALO", E_SWARM, PK_AMBIENT, A_WAVE1, 2, W_DETUNE, 46, W_WIDTH, 127, W_MOTION, 75, A_FTYPE, 0, A_CUTOFF, 70, A_FENV, 64,
                                   A_AA, 110, A_AD, 100, A_AS, 120, A_AR, 118, A_L1RATE, 15, A_L1CUT, 20, S_DRIFT, 60,
                                   S_DELAY, 40, S_REVERB, 100, END)
    FAC("HOVER", E_SWARM, PK_AMBIENT, A_WAVE1, 3, A_SUB, 30, W_VOICES, 1, W_DETUNE, 36, W_WIDTH, 100, W_MOTION, 95, A_CUTOFF, 64,
                                    A_RES, 30, A_FENV, 80, A_FA, 100, A_FD, 115, A_FS, 40, A_AA, 105, A_AS, 127, A_AR, 115,
                                    S_TAPE, 50, S_REVERB, 90, END)
    FAC("BOWL", E_RESON, PK_AMBIENT, R_MODEL, RM_BOWL, R_DECAY, 118, R_BRIGHT, 50, R_DAMP, 40, R_HARD, 35, R_POS, 50, R_NOISE, 5,
                                   R_WIDTH, 80, A_AR, 124, A_L1RATE, 20, A_L1PITCH, 6, S_REVERB, 80, END)
    FAC("KALIMBA", E_RESON, PK_KEYS, R_MODEL, RM_BAR, R_DECAY, 62, R_BRIGHT, 40, R_DAMP, 70, R_HARD, 82, R_POS, 25, R_NOISE, 30,
                                   A_AR, 70, S_DELAY, 30, S_REVERB, 40, END)
    FAC("VIBES", E_RESON, PK_KEYS, R_MODEL, RM_BAR, R_DECAY, 96, R_BRIGHT, 30, R_DAMP, 50, R_HARD, 30, R_WIDTH, 60, A_AR, 90,
                                 A_L1RATE, 72, A_L1CUT, 40, S_CHORUS, 30, S_REVERB, 50, END)
    FAC("BOWED", E_RESON, PK_AMBIENT, R_EXCITER, RX_BOW, R_DECAY, 90, R_BRIGHT, 56, R_DAMP, 60, R_HARD, 40, R_POS, 30, R_NOISE, 10,
                                    R_WIDTH, 60, A_AA, 95, A_AD, 100, A_AS, 110, A_AR, 100, A_L1RATE, 60, A_L1PITCH, 15,
                                    S_REVERB, 80, END)
    FAC("CHIMES", E_RESON, PK_AMBIENT, R_MODEL, RM_BELL, R_DECAY, 116, R_BRIGHT, 80, R_DAMP, 30, R_HARD, 90, R_POS, 40, R_STRETCH, 70,
                                     R_WIDTH, 100, A_AR, 120, S_LEVEL, 55, S_DELAY, 50, S_REVERB, 90, END)
    FAC("WIND", E_TEXTURE, PK_AMBIENT, TX_TONE, 60, TX_AIR, 30, TX_RES, 100, TX_WIDTH, 110, TX_MOTION, 30, TX_WANDER, 80, TX_GUSTS, 95,
                                     A_AA, 110, A_AR, 115, S_REVERB, 60, END)
    FAC("OCEAN", E_TEXTURE, PK_AMBIENT, TX_CHORD, TB_OCTAVES, TX_RES, 20, TX_TONE, 80, TX_AIR, 70, TX_WIDTH, 127, TX_MOTION, 10,
                                      TX_WANDER, 30, TX_GUSTS, 127, A_AA, 100, A_AR, 120, A_L1RATE, 5, A_L1CUT, 60, S_REVERB, 50, END)
    FAC("RAIN", E_TEXTURE, PK_AMBIENT, TX_COLOR, TC_DUST, TX_DENSITY, 100, TX_TONE, 100, TX_AIR, 0, TX_CHORD, TB_OPEN, TX_RES, 70,
                                     TX_WIDTH, 127, TX_MOTION, 90, TX_WANDER, 100, TX_GUSTS, 30, S_TUNE, 88, A_AA, 60, A_AR, 100,
                                     S_REVERB, 70, END)
    FAC("BREATH", E_TEXTURE, PK_AMBIENT, TX_COLOR, TC_WHITE, TX_TONE, 50, TX_AIR, 40, TX_CHORD, TB_ONE, TX_RES, 70, TX_MOTION, 20,
                                       TX_WANDER, 10, TX_GUSTS, 20, A_AA, 70, A_AD, 90, A_AS, 100, A_AR, 70, A_L1RATE, 40,
                                       A_L1CUT, 20, END)
    FAC("GLASS PAD", E_WAVE, PK_PAD, T_TABLE, 1, T_POS, 30, T_OFFSET, 96, A_DETUNE2, 74, A_MIX, 50, A_CUTOFF, 86, A_FENV, 70,
                                   A_AA, 90, A_AR, 100, A_L2RATE, 15, A_L2SHAPE, 60, S_CHORUS, 40, S_REVERB, 80, END)
    FAC("VOX", E_WAVE, PK_AMBIENT, T_TABLE, 2, T_POS, 30, T_OFFSET, 84, A_DETUNE2, 70, A_MIX, 50, A_CUTOFF, 100, A_AA, 85, A_AS, 115,
                                 A_AR, 100, A_L2RATE, 10, A_L2SHAPE, 80, A_L1RATE, 55, A_L1PITCH, 8, S_DRIFT, 40, S_REVERB, 70, END)
    FAC("DRONE", E_WAVE, PK_AMBIENT, T_TABLE, 6, T_POS, 64, A_SUB, 40, T_OFFSET, 34, A_TUNE2, 76, A_DETUNE2, 70, A_MIX, 40,
                                   A_CUTOFF, 70, A_RES, 50, A_AA, 100, A_AS, 127, A_AR, 120, A_L1RATE, 5, A_L1CUT, 50, A_L2RATE, 8,
                                   A_L2SHAPE, 100, S_TAPE, 40, S_REVERB, 90, END)
    FAC("TAPE PAD", E_ANALOG, PK_PAD, A_WAVE2, 0, A_DETUNE2, 76, A_MIX, 64, A_CUTOFF, 60, A_RES, 20, A_FENV, 76, A_FA, 80, A_FD, 90,
                                    A_FS, 80, A_FR, 90, A_AA, 100, A_AD, 90, A_AS, 110, A_AR, 110, A_L1RATE, 30, A_L1CUT, 20,
                                    S_DRIFT, 70, S_TAPE, 90, S_CHORUS, 50, S_REVERB, 80, END)
    FAC("DRIFT KEYS", E_FM, PK_KEYS, F_ALGO, 3, F_TOUCH, 90, F_OP + 2, 110, F_OP + 3, 80, F_OP + 6, 60, F_OP + 7, 50, F_OP + 10, 100,
                                   F_OP + 11, 70, F_OP + 12, 16, F_OP + 14, 30, F_OP + 15, 20, F_AD, 90, F_AS, 40, F_AR, 80,
                                   S_DRIFT, 50, S_TAPE, 70, S_CHORUS, 60, END)
    /* CHIP: a Game Boy's */
    FAC("CHIP LEAD", E_CHIP, PK_CHIP, CP_WAVE, CW_P25, CP_ARP, 0, CP_VIB, 60, CP_FADE, 54, CP_RELEASE, 40, S_DELAY, 35, END)
    FAC("CHIP BASS", E_CHIP, PK_CHIP, CP_WAVE, CW_TRI, CP_ARP, 0, CP_RELEASE, 20, END)
    FAC("CHIP ARP", E_CHIP, PK_CHIP, CP_WAVE, CW_P12, CP_ARP, 4, CP_FADE, 44, CP_RELEASE, 30, S_DELAY, 40, END)
    FAC("WAVE PAD", E_CHIP, PK_CHIP, CP_WAVE, CW_ORGAN, CP_ARP, 1, CP_SPEED, 5, CP_FADE, 110, CP_RELEASE, 95, CP_VIB, 40,
                                  S_CHORUS, 50, S_REVERB, 70, END)
    FAC("CHIP KICK", E_CHIP, PK_CHIP, CP_WAVE, CW_SQUARE, CP_ARP, 0, CP_SWEEP, 8, CP_FADE, 4, CP_RELEASE, 10, S_TUNE, 52, END)
    FAC("CHIP SNARE", E_CHIP, PK_CHIP, CP_WAVE, CW_NOISE, CP_ARP, 0, CP_FADE, 14, CP_RELEASE, 15, S_TUNE, 76, END)
    FAC("CHIP HAT", E_CHIP, PK_CHIP, CP_WAVE, CW_METAL, CP_ARP, 0, CP_FADE, 0, CP_RELEASE, 5, S_TUNE, 88, END)
    /* (later ones: a sound keeps its number) the newer styles' */
    FAC("DUB CHORD", E_ANALOG, PK_KEYS, A_WAVE2, 0, A_DETUNE2, 70, A_MIX, 55, A_CUTOFF, 45, A_RES, 35, A_FENV, 100, A_FD, 50, A_FS, 10,
                                      A_AD, 60, A_AS, 30, A_AR, 50, A_L1RATE, 20, A_L1CUT, 25, S_CHORUS, 40, S_DELAY, 90, S_REVERB, 60, END)
    FAC("DUB STAB", E_FM, PK_KEYS, F_ALGO, 3, F_OP + 2, 90, F_OP + 3, 60, F_OP + 6, 70, F_OP + 7, 40, F_OP + 10, 80, F_OP + 11, 50,
                                 F_AD, 55, F_AS, 10, F_AR, 50, S_DELAY, 100, S_REVERB, 70, END)
    FAC("REESE", E_SWARM, PK_BASS, A_WAVE1, 0, W_VOICES, 1, W_DETUNE, 40, W_WIDTH, 30, W_MOTION, 40, A_CUTOFF, 52, A_RES, 25, A_FENV, 64,
                                 A_AD, 80, A_AS, 115, A_AR, 30, A_L1RATE, 25, A_L1CUT, 30, S_DRIVE, 30, END)
    FAC("HOUSE PIANO", E_FM, PK_KEYS, F_ALGO, 3, F_TOUCH, 100, F_OP + 2, 120, F_OP + 3, 100, F_OP + 6, 90, F_OP + 7, 70, F_OP + 10, 110,
                                    F_OP + 11, 90, F_OP + 12, 14, F_OP + 14, 60, F_OP + 15, 30, F_AD, 85, F_AS, 30, F_AR, 55, S_REVERB, 40, END)
    FAC("HOUSE ORGAN", E_FM, PK_KEYS, F_ALGO, 7, F_OP + 2, 100, F_OP + 3, 127, F_OP + 4, 2, F_OP + 6, 100, F_OP + 7, 60, F_OP + 8, 4,
                                    F_OP + 10, 70, F_OP + 11, 40, F_OP + 12, 8, F_OP + 14, 50, F_OP + 15, 30, F_AA, 2, F_AS, 110, F_AR, 25,
                                    S_CHORUS, 40, S_REVERB, 35, END)
    FAC("LO-FI KEYS", E_FM, PK_KEYS, F_ALGO, 3, F_TOUCH, 80, F_OP + 2, 105, F_OP + 3, 80, F_OP + 6, 55, F_OP + 7, 50, F_OP + 10, 95,
                                   F_OP + 11, 70, F_OP + 12, 16, F_OP + 14, 20, F_OP + 15, 20, F_AD, 90, F_AS, 40, F_AR, 70,
                                   S_DRIFT, 40, S_TAPE, 80, S_LOFI, 30, S_CHORUS, 40, END)
    FAC("DUSTY PAD", E_ANALOG, PK_PAD, A_WAVE2, 0, A_DETUNE2, 74, A_MIX, 60, A_CUTOFF, 58, A_RES, 15, A_FENV, 70, A_FA, 80, A_FD, 90,
                                     A_FS, 80, A_FR, 90, A_AA, 72, A_AD, 90, A_AS, 110, A_AR, 100, A_L1RATE, 25, A_L1CUT, 25,
                                     S_DRIFT, 60, S_TAPE, 100, S_LOFI, 40, S_CHORUS, 40, S_REVERB, 80, END)
    FAC("SUB PLUCK", E_ANALOG, PK_BASS, A_WAVE1, 3, A_MIX, 0, A_SUB, 50, A_CUTOFF, 70, A_AD, 55, A_AS, 40, A_AR, 20, END)
    FAC("ORGAN BASS", E_FM, PK_BASS, F_ALGO, 7, F_OP + 2, 120, F_OP + 3, 127, F_OP + 4, 1, F_OP + 6, 80, F_OP + 7, 90, F_OP + 10, 0,
                                   F_OP + 14, 0, F_AA, 0, F_AS, 120, F_AR, 15, END)
    FAC("RAVE STAB", E_SWARM, PK_KEYS, A_WAVE1, 0, W_DETUNE, 85, W_WIDTH, 100, A_CUTOFF, 75, A_RES, 30, A_FENV, 100, A_FD, 50, A_FS, 20,
                                     A_AD, 60, A_AS, 40, A_AR, 40, S_REVERB, 50, END)
    FAC("JUNGLE PAD", E_WAVE, PK_PAD, T_TABLE, 2, T_POS, 50, T_OFFSET, 90, A_DETUNE2, 72, A_MIX, 50, A_CUTOFF, 92, A_AA, 80, A_AR, 105,
                                    A_L2RATE, 12, A_L2SHAPE, 70, S_DELAY, 40, S_REVERB, 100, END)
    FAC("WARM BASS", E_ANALOG, PK_BASS, A_WAVE2, 0, A_TUNE2, 52, A_MIX, 40, A_SUB, 70, A_CUTOFF, 38, A_RES, 15, A_FENV, 85, A_FD, 60,
                                      A_FS, 30, A_AD, 80, A_AS, 100, A_AR, 25, S_DRIVE, 20, END)
    FAC("DUB SIREN", E_ANALOG, PK_LEAD, A_WAVE1, 1, A_MIX, 0, A_CUTOFF, 90, A_L1RATE, 85, A_L1PITCH, 60, A_AS, 120, S_DELAY, 100,
                                      S_REVERB, 60, END)
    FAC("HOOVER", E_SWARM, PK_LEAD, A_WAVE1, 0, W_DETUNE, 110, W_WIDTH, 127, W_MOTION, 60, A_CUTOFF, 90, A_RES, 10, A_AA, 10, A_AS, 120,
                                  A_AR, 40, A_L1RATE, 40, A_L1PITCH, 12, S_GLIDE, 60, S_CHORUS, 60, END)
    FAC("LOG DRUM", E_FM, PK_BASS, F_ALGO, 0, F_FEEDBACK, 10, F_OP + 2, 120, F_OP + 3, 70, F_OP + 6, 70, F_OP + 7, 30, F_AD, 60, F_AS, 0,
                                 F_AR, 40, END)
    FAC("VINYL", E_TEXTURE, PK_AMBIENT, TX_COLOR, TC_DUST, TX_DENSITY, 80, TX_TONE, 60, TX_AIR, 0, TX_CHORD, TB_ONE, TX_RES, 0,
                                      TX_WIDTH, 100, TX_MOTION, 30, TX_WANDER, 50, TX_GUSTS, 10, A_AA, 20, A_AS, 127, A_AR, 80, END)
    /* the newer tables' */
    FAC("SYNC LEAD", E_WAVE, PK_LEAD, T_TABLE, 8, T_POS, 20, T_OFFSET, 70, A_DETUNE2, 68, A_MIX, 40, A_CUTOFF, 100, A_FENV, 64, A_AD, 80,
                                    A_AS, 100, A_L2RATE, 40, A_L2SHAPE, 90, S_GLIDE, 15, S_DELAY, 35, END)
    FAC("PWM STRINGS", E_WAVE, PK_PAD, T_TABLE, 9, T_POS, 60, T_OFFSET, 80, A_DETUNE2, 74, A_MIX, 50, A_CUTOFF, 78, A_AA, 70, A_AR, 90,
                                     A_L2RATE, 20, A_L2SHAPE, 60, S_CHORUS, 80, S_REVERB, 60, END)
    FAC("SAW PULSE", E_WAVE, PK_BASS, T_TABLE, 9, T_POS, 70, A_SUB, 40, A_MIX, 0, A_CUTOFF, 55, A_RES, 40, A_FENV, 100, A_FD, 45,
                                    A_AD, 60, A_AS, 80, A_AR, 20, END)
    FAC("BELL WAVE", E_WAVE, PK_KEYS, T_TABLE, 10, T_POS, 90, T_OFFSET, 64, A_MIX, 0, A_CUTOFF, 110, A_AA, 0, A_AD, 85, A_AS, 0, A_AR, 85,
                                    S_DELAY, 30, S_REVERB, 60, END)
    FAC("CLANG", E_WAVE, PK_KEYS, T_TABLE, 11, T_POS, 100, T_OFFSET, 70, A_MIX, 30, A_CUTOFF, 100, A_AD, 60, A_AS, 0, A_AR, 50,
                                S_REVERB, 40, END)
    FAC("NES LEAD", E_WAVE, PK_CHIP, T_TABLE, 12, T_POS, 20, T_OFFSET, 64, A_MIX, 0, A_CUTOFF, 127, A_AD, 70, A_AS, 100, A_AR, 20,
                                   A_L1RATE, 70, A_L1PITCH, 6, S_DELAY, 30, END)
    FAC("NES BASS", E_WAVE, PK_CHIP, T_TABLE, 12, T_POS, 127, A_MIX, 0, A_CUTOFF, 127, A_AD, 60, A_AS, 110, A_AR, 10, END)
    FAC("GB WAVE", E_WAVE, PK_CHIP, T_TABLE, 13, T_POS, 40, A_MIX, 0, A_CUTOFF, 127, A_AD, 70, A_AS, 90, A_AR, 30, S_DELAY, 30, END)
    FAC("CHIP CHORD", E_CHIP, PK_CHIP, CP_WAVE, CW_P25, CP_ARP, 1, CP_SPEED, 2, CP_FADE, 60, CP_RELEASE, 40, S_DELAY, 30, END)
    /* made for the modulators: motion of their own, or room for a route */
    FAC("WANDER PAD", E_SWARM, PK_AMBIENT, A_WAVE1, 2, W_DETUNE, 50, W_WIDTH, 120, W_MOTION, 110, A_CUTOFF, 65, A_RES, 25, A_AA, 100,
                                         A_AS, 120, A_AR, 115, A_L1RATE, 10, A_L1CUT, 40, S_DRIFT, 80, S_REVERB, 100, END)
    FAC("PLUCKED", E_RESON, PK_KEYS, R_MODEL, RM_STRING, R_EXCITER, RX_PLUCK, R_DECAY, 70, R_BRIGHT, 70, R_DAMP, 50, R_HARD, 70, R_POS, 30,
                                   A_AR, 60, S_DELAY, 50, S_REVERB, 40, END)
    FAC("GLASS RAIN", E_RESON, PK_AMBIENT, R_MODEL, RM_GLASS, R_DECAY, 100, R_BRIGHT, 90, R_HARD, 95, R_WIDTH, 120, A_AR, 110,
                                         S_LEVEL, 70, S_DELAY, 60, S_REVERB, 90, END)
    FAC("TUBE FLUTE", E_RESON, PK_LEAD, R_MODEL, RM_TUBE, R_EXCITER, RX_BREATH, R_DECAY, 80, R_BRIGHT, 50, R_NOISE, 40, A_AA, 40,
                                      A_AS, 110, A_AR, 50, A_L1RATE, 60, A_L1PITCH, 10, S_REVERB, 60, END)
    FAC("HAND DRUM", E_RESON, PK_KEYS, R_MODEL, RM_MEMBRANE, R_EXCITER, RX_MALLET, R_DECAY, 60, R_BRIGHT, 40, R_HARD, 60, A_AR, 50,
                                     S_REVERB, 30, END)
#ifndef RECESS                                          /* (OLDSCHOOL: its 80th on, PRESET 128 and up) */
    /* the new filters, RING and FM */
    FAC("LADDER BASS", E_ANALOG, PK_BASS, A_FTYPE, FT_LADDER, A_MIX, 0, A_SUB, 40, A_CUTOFF, 40, A_RES, 95, A_FENV, 106, A_FD, 40,
                                        A_FS, 10, A_AD, 60, A_AS, 100, A_AR, 15, A_FDRIVE, 30, END)
    FAC("COMB PLUCK", E_ANALOG, PK_KEYS, A_FTYPE, FT_COMB, A_MIX, 0, A_NOISE, 90, A_CUTOFF, 56, A_KEY, 127, A_RES, 118, A_FENV, 64,
                                       A_AA, 0, A_AD, 55, A_AS, 0, A_AR, 45, S_REVERB, 35, S_DELAY, 25, END)
    FAC("RING BELL", E_ANALOG, PK_KEYS, A_WAVE1, 3, A_WAVE2, 3, A_TUNE2, 82, A_DETUNE2, 70, A_RING, 110, A_CUTOFF, 115, A_FENV, 64,
                                      A_AD, 80, A_AS, 0, A_AR, 80, S_REVERB, 50, END)
    FAC("FM GROWL", E_ANALOG, PK_BASS, A_WAVE2, 3, A_TUNE2, 64, A_MIX, 0, A_FM, 60, A_FMENV, 55, A_CUTOFF, 60, A_RES, 50, A_FENV, 100,
                                     A_FD, 50, A_FS, 30, A_AD, 70, A_AS, 100, A_AR, 15, END)
    FAC("COMB DRONE", E_SWARM, PK_AMBIENT, W_VOICES, 1, W_DETUNE, 30, W_WIDTH, 110, W_MOTION, 60, A_FTYPE, FT_COMB, A_CUTOFF, 56,
                                         A_KEY, 127, A_RES, 100, A_FENV, 64, A_AA, 105, A_AS, 120, A_AR, 112, S_DRIFT, 50,
                                         S_REVERB, 90, END)
    /* PHASE DISTORTION */
    FAC("CZ BRASS", E_PHASE, PK_LEAD, P_WAVE1, PW_SAW, P_AMT1, 20, P_WAVE2, PW_SAW, P_AMT2, 20, A_DETUNE2, 70, A_MIX, 40, P_SWEEP, 95,
                                    A_CUTOFF, 127, A_FENV, 64, A_FA, 45, A_FD, 70, A_FS, 60, A_AA, 30, A_AD, 80, A_AS, 100, END)
    FAC("CZ BASS", E_PHASE, PK_BASS, P_WAVE1, PW_SQUARE, P_AMT1, 35, A_MIX, 0, A_SUB, 40, P_SWEEP, 100, A_CUTOFF, 110, A_FENV, 64,
                                   A_FD, 40, A_FS, 0, A_AD, 60, A_AS, 90, A_AR, 15, END)
    FAC("CZ PLUCK", E_PHASE, PK_KEYS, P_WAVE1, PW_RES1, P_AMT1, 10, A_MIX, 0, P_SWEEP, 110, A_CUTOFF, 127, A_FENV, 64, A_FD, 50,
                                    A_FS, 0, A_AD, 55, A_AS, 0, A_AR, 45, S_DELAY, 30, S_REVERB, 35, END)
    FAC("CZ STRINGS", E_PHASE, PK_PAD, P_WAVE1, PW_SAW, P_AMT1, 50, P_WAVE2, PW_SAW, P_AMT2, 45, A_DETUNE2, 74, A_MIX, 50, P_SWEEP, 20,
                                     A_CUTOFF, 100, A_FENV, 64, A_AA, 80, A_AS, 110, A_AR, 90, A_L2RATE, 20, A_L2SHAPE, 40,
                                     S_CHORUS, 70, S_REVERB, 60, END)
    FAC("CZ CHIME", E_PHASE, PK_KEYS, P_WAVE1, PW_DSINE, P_AMT1, 100, P_WAVE2, PW_RES3, P_AMT2, 40, A_TUNE2, 76, A_MIX, 40, P_SWEEP, 0,
                                    A_CUTOFF, 127, A_AD, 85, A_AS, 0, A_AR, 85, S_REVERB, 60, S_DELAY, 30, END)
    FAC("CZ LEAD", E_PHASE, PK_LEAD, P_WAVE1, PW_SAWPULSE, P_AMT1, 70, A_MIX, 0, P_SWEEP, 30, A_CUTOFF, 110, A_FENV, 64, A_AD, 70,
                                   A_AS, 100, A_L1RATE, 70, A_L1PITCH, 8, S_GLIDE, 20, S_DELAY, 35, END)
    /* WEST COAST */
    FAC("WEST PING", E_WEST, PK_KEYS, WC_RATIO, 3, WC_FM, 40, WC_FMENV, 50, WC_FOLD, 25, WC_FOLDENV, 50, WC_DECAY, 65, WC_COLOR, 100,
                                    S_DELAY, 30, S_REVERB, 40, END)
    FAC("BONGO", E_WEST, PK_KEYS, WC_RATIO, 4, WC_FM, 20, WC_FMENV, 90, WC_FOLD, 10, WC_FOLDENV, 80, WC_DECAY, 40, WC_COLOR, 127,
                                S_REVERB, 25, END)
    FAC("WEST BASS", E_WEST, PK_BASS, WC_MODE, WM_HELD, WC_RATIO, 1, WC_FM, 30, WC_FMENV, 20, WC_FOLD, 40, WC_FOLDENV, 60, WC_COLOR, 90,
                                    A_AA, 0, A_AD, 50, A_AS, 80, A_AR, 20, END)
    FAC("FOLD LEAD", E_WEST, PK_LEAD, WC_MODE, WM_HELD, WC_RATIO, 1, WC_FM, 10, WC_FOLD, 60, WC_SYMM, 80, WC_FOLDENV, 40, WC_COLOR, 70,
                                    A_AA, 10, A_AD, 60, A_AS, 110, A_AR, 40, A_L1RATE, 70, A_L1PITCH, 8, S_DELAY, 35, END)
    FAC("WEST DRONE", E_WEST, PK_AMBIENT, WC_MODE, WM_HELD, WC_RATIO, 2, WC_FM, 50, WC_FOLD, 50, WC_COLOR, 60, A_AA, 100, A_AS, 120,
                                        A_AR, 110, A_L1RATE, 10, A_L1CUT, 60, S_DRIFT, 60, S_REVERB, 100, END)
    FAC("STRUCK METAL", E_WEST, PK_KEYS, WC_RATIO, 6, WC_FM, 80, WC_FMENV, 70, WC_FOLD, 30, WC_DECAY, 85, WC_COLOR, 80, S_REVERB, 60,
                                       END)
    /* ORGAN */
    FAC("TONEWHEEL", E_ORGAN, PK_KEYS, OR_BAR + 0, 8, OR_BAR + 1, 8, OR_BAR + 2, 8, OR_CLICK, 30, OR_VIB, OV_C3, OR_SPEED, OS_SLOW,
                                     S_VELO, 0, S_REVERB, 30, END)
    FAC("JAZZ ORGAN", E_ORGAN, PK_KEYS, OR_BAR + 0, 8, OR_BAR + 1, 8, OR_BAR + 2, 8, OR_PERC, OP_THIRD, OR_PDECAY, 25, OR_PLEVEL, 90,
                                      OR_CLICK, 50, OR_VIB, OV_C3, OR_SPEED, OS_SLOW, S_VELO, 0, S_REVERB, 25, END)
    FAC("ROCK ORGAN", E_ORGAN, PK_KEYS, OR_BAR + 0, 8, OR_BAR + 1, 8, OR_BAR + 2, 8, OR_BAR + 3, 6, OR_CLICK, 50, OR_VIB, OV_OFF,
                                      OR_OVER, 75, OR_SPEED, OS_FAST, S_VELO, 0, END)
    FAC("GOSPEL", E_ORGAN, PK_KEYS, OR_BAR + 0, 8, OR_BAR + 1, 8, OR_BAR + 2, 8, OR_BAR + 3, 8, OR_BAR + 8, 8, OR_PERC, OP_SECOND,
                                  OR_PLEVEL, 60, OR_OVER, 30, OR_SPEED, OS_FAST, S_VELO, 0, S_REVERB, 40, END)
    FAC("CHURCH", E_ORGAN, PK_PAD, OR_BAR + 0, 8, OR_BAR + 1, 8, OR_BAR + 2, 8, OR_BAR + 3, 8, OR_BAR + 4, 6, OR_BAR + 5, 8, OR_BAR + 8, 8,
                                 OR_CLICK, 0, OR_VIB, OV_OFF, OR_SPEED, OS_OFF, A_AA, 30, A_AR, 60, S_VELO, 0, S_REVERB, 90, END)
    FAC("SOFT FLUTES", E_ORGAN, PK_PAD, OR_BAR + 0, 0, OR_BAR + 1, 0, OR_BAR + 2, 8, OR_BAR + 3, 4, OR_CLICK, 10, OR_VIB, OV_V2,
                                      OR_SPEED, OS_SLOW, A_AA, 20, A_AR, 40, S_VELO, 0, S_REVERB, 60, END)
    /* more: IDM and ambient, the classic staples, worn tape (PRESET 151 and up) */
    FAC("SQUARE LEAD", E_ANALOG, PK_LEAD, A_WAVE1, 1, A_SHAPE1, 20, A_WAVE2, 1, A_DETUNE2, 72, A_MIX, 45, A_CUTOFF, 85, A_RES, 25, A_FENV, 80,
                                        A_AD, 70, A_AS, 100, A_AR, 25, A_L1RATE, 75, A_L1PITCH, 6, S_GLIDE, 15, S_DELAY, 35, END)
    FAC("FAT LEAD", E_ANALOG, PK_LEAD, A_WAVE2, 0, A_TUNE2, 52, A_DETUNE2, 70, A_MIX, 50, A_SUB, 30, A_FTYPE, FT_LADDER, A_CUTOFF, 60,
                                     A_RES, 60, A_FENV, 100, A_FD, 60, A_FS, 50, A_AD, 70, A_AS, 110, A_AR, 20, A_FDRIVE, 30, S_GLIDE, 25,
                                     END)
    FAC("WHISTLE", E_ANALOG, PK_LEAD, A_WAVE1, 3, A_MIX, 0, A_CUTOFF, 127, A_FENV, 64, A_AA, 20, A_AS, 110, A_AR, 40, A_L1RATE, 72,
                                    A_L1PITCH, 10, S_DELAY, 30, S_REVERB, 45, END)
    FAC("GLIDE LEAD", E_WAVE, PK_LEAD, T_TABLE, 2, T_POS, 60, A_MIX, 0, A_CUTOFF, 100, A_AS, 110, A_L2RATE, 50, A_L2SHAPE, 70, S_GLIDE, 45,
                                     S_DELAY, 40, S_LEVEL, 127, END)
    FAC("FM LEAD", E_FM, PK_LEAD, F_ALGO, 0, F_FEEDBACK, 30, F_BRIGHT, 70, F_OP + 2, 120, F_OP + 3, 127, F_OP + 4, 1, F_OP + 6, 80,
                                F_OP + 7, 100, F_OP + 8, 3, F_OP + 10, 50, F_OP + 11, 70, F_OP + 12, 1, F_OP + 14, 20, F_AA, 5, F_AS, 110,
                                F_AR, 30, F_LRATE, 70, F_VIB, 15, S_DELAY, 35, END)
    FAC("TAPE LEAD", E_ANALOG, PK_LEAD, A_WAVE1, 2, A_WAVE2, 0, A_MIX, 30, A_CUTOFF, 70, A_AR, 40, A_L1RATE, 30, A_L1PITCH, 4, S_TAPE, 80,
                                      S_DRIFT, 50, S_CRUSH, 15, S_DELAY, 30, END)
    FAC("CZ SYNC", E_PHASE, PK_LEAD, P_WAVE1, PW_RES2, P_AMT1, 30, A_MIX, 0, P_SWEEP, 80, A_CUTOFF, 127, A_FENV, 64, A_FD, 70, A_FS, 50,
                                   A_L1RATE, 70, A_L1PITCH, 6, S_GLIDE, 15, S_DELAY, 30, END)
    FAC("RING LEAD", E_ANALOG, PK_LEAD, A_WAVE2, 3, A_TUNE2, 83, A_RING, 80, A_CUTOFF, 95, A_RES, 30, A_AD, 60, A_AS, 90, S_GLIDE, 10,
                                      S_DELAY, 45, END)
    FAC("WEST LEAD", E_WEST, PK_LEAD, WC_MODE, WM_HELD, WC_RATIO, 1, WC_FM, 25, WC_FMENV, 30, WC_FOLD, 45, WC_FOLDENV, 40, WC_COLOR, 80,
                                    A_AA, 5, A_AD, 70, A_AS, 100, A_AR, 35, A_L1RATE, 72, A_L1PITCH, 7, S_GLIDE, 15, S_DELAY, 30, END)
    FAC("SAW LEAD", E_SWARM, PK_LEAD, W_VOICES, 0, W_DETUNE, 40, W_WIDTH, 70, A_CUTOFF, 100, A_FENV, 80, A_AA, 0, A_AS, 110, A_AR, 30,
                                    S_GLIDE, 10, S_DELAY, 35, END)
    FAC("BITS LEAD", E_ANALOG, PK_LEAD, A_WAVE1, 1, A_SHAPE1, 60, A_MIX, 0, A_CUTOFF, 110, A_AD, 50, A_AS, 80, S_CRUSH, 70, S_LOFI, 50,
                                      S_DELAY, 40, END)
    FAC("FIDDLE", E_RESON, PK_LEAD, R_MODEL, RM_STRING, R_EXCITER, RX_BOW, R_DECAY, 90, R_BRIGHT, 55, A_AA, 40, A_AS, 110, A_AR, 50,
                                  A_L1RATE, 72, A_L1PITCH, 8, S_REVERB, 50, S_LEVEL, 85, END)
    FAC("ORGAN LEAD", E_ORGAN, PK_LEAD, OR_BAR + 0, 0, OR_BAR + 1, 0, OR_BAR + 2, 8, OR_BAR + 3, 8, OR_BAR + 5, 8, OR_PERC, OP_THIRD,
                                      OR_PDECAY, 20, OR_OVER, 60, OR_SPEED, OS_FAST, S_VELO, 0, END)
    FAC("CZ FLUTE", E_PHASE, PK_LEAD, P_WAVE1, PW_DSINE, P_AMT1, 30, A_MIX, 0, P_SWEEP, 0, A_NOISE, 15, A_CUTOFF, 110, A_FENV, 64, A_AA, 25,
                                    A_AS, 110, A_AR, 40, A_L1RATE, 70, A_L1PITCH, 8, S_REVERB, 40, END)
    FAC("WARM PAD", E_ANALOG, PK_PAD, A_WAVE2, 0, A_DETUNE2, 74, A_MIX, 50, A_CUTOFF, 55, A_RES, 15, A_FENV, 70, A_FA, 90, A_FD, 100,
                                    A_FS, 70, A_AA, 90, A_AS, 115, A_AR, 100, S_CHORUS, 90, S_REVERB, 60, END)
    FAC("ENSEMBLE", E_SWARM, PK_PAD, W_VOICES, 1, W_DETUNE, 30, W_MOTION, 70, A_FTYPE, FT_LOW12, A_CUTOFF, 70, A_AA, 80, A_AR, 95,
                                   S_CHORUS, 100, S_REVERB, 50, END)
    FAC("SQUARE PAD", E_ANALOG, PK_PAD, A_WAVE1, 1, A_SHAPE1, 40, A_WAVE2, 1, A_DETUNE2, 72, A_CUTOFF, 65, A_FENV, 64, A_AA, 85, A_AS, 115,
                                      A_AR, 95, A_L2RATE, 30, A_L2SHAPE, 60, S_CHORUS, 70, S_REVERB, 55, END)
    FAC("CHOIR", E_WAVE, PK_PAD, T_TABLE, 2, T_POS, 50, T_OFFSET, 72, A_DETUNE2, 74, A_MIX, 50, A_CUTOFF, 85, A_AA, 90, A_AR, 100,
                               A_L2RATE, 25, A_L2SHAPE, 50, S_CHORUS, 60, S_REVERB, 80, END)
    FAC("TAPE STRINGS", E_SWARM, PK_PAD, W_VOICES, 1, W_DETUNE, 35, A_CUTOFF, 60, A_AA, 85, A_AR, 95, S_TAPE, 100, S_DRIFT, 40,
                                       S_REVERB, 60, END)
    FAC("VHS PAD", E_WAVE, PK_PAD, T_TABLE, 0, T_POS, 70, A_CUTOFF, 55, A_AA, 80, A_AR, 90, S_TAPE, 120, S_LOFI, 30, S_CRUSH, 20,
                                 S_CHORUS, 40, S_REVERB, 50, END)
    FAC("CZ PAD", E_PHASE, PK_PAD, P_WAVE1, PW_RES3, P_AMT1, 20, P_WAVE2, PW_SAW, P_AMT2, 30, A_DETUNE2, 74, A_MIX, 50, P_SWEEP, 60,
                                 A_CUTOFF, 110, A_FENV, 64, A_FA, 110, A_FD, 110, A_FS, 40, A_AA, 90, A_AS, 110, A_AR, 100,
                                 S_CHORUS, 50, S_REVERB, 70, END)
    FAC("FM PAD", E_FM, PK_PAD, F_ALGO, 3, F_BRIGHT, 50, F_OP + 3, 127, F_OP + 4, 3, F_OP + 6, 50, F_OP + 7, 110, F_OP + 9, 70,
                              F_OP + 11, 127, F_OP + 12, 5, F_OP + 14, 40, F_OP + 15, 100, F_AA, 90, F_AS, 110, F_AR, 100, F_LRATE, 30,
                              F_SWEEP, 40, F_BLOOM, 90, S_CHORUS, 60, S_REVERB, 70, END)
    FAC("ORGAN PAD", E_ORGAN, PK_PAD, OR_BAR + 0, 6, OR_BAR + 1, 0, OR_BAR + 2, 8, OR_BAR + 3, 6, OR_CLICK, 0, OR_TONE, 90, A_AA, 60,
                                    A_AR, 70, S_VELO, 0, S_REVERB, 70, END)
    FAC("PHASER PAD", E_ANALOG, PK_PAD, A_WAVE2, 0, A_DETUNE2, 74, A_MIX, 50, A_FTYPE, FT_NOTCH, A_CUTOFF, 70, A_RES, 20, A_FENV, 64,
                                      A_L1RATE, 25, A_L1CUT, 70, A_AA, 90, A_AS, 115, A_AR, 100, S_CHORUS, 60, S_REVERB, 60, END)
    FAC("DARK PAD", E_ANALOG, PK_PAD, A_WAVE2, 0, A_DETUNE2, 76, A_MIX, 50, A_SUB, 30, A_FTYPE, FT_LADDER, A_CUTOFF, 48, A_RES, 50,
                                    A_FENV, 72, A_FA, 100, A_FD, 110, A_FS, 60, A_AA, 100, A_AS, 115, A_AR, 105, S_REVERB, 80, END)
    FAC("BRASS PAD", E_ANALOG, PK_PAD, A_WAVE2, 0, A_DETUNE2, 72, A_MIX, 50, A_CUTOFF, 55, A_FENV, 100, A_FA, 70, A_FD, 90, A_FS, 60,
                                     A_AA, 60, A_AS, 110, A_AR, 80, S_CHORUS, 50, S_REVERB, 50, END)
    FAC("WEST PAD", E_WEST, PK_PAD, WC_MODE, WM_HELD, WC_RATIO, 1, WC_FM, 20, WC_FOLD, 30, WC_FOLDENV, 40, WC_COLOR, 90, A_AA, 100,
                                  A_AS, 115, A_AR, 105, A_L1RATE, 20, A_L1CUT, 50, S_CHORUS, 40, S_REVERB, 80, END)
    FAC("SLOW SWEEP", E_ANALOG, PK_PAD, A_WAVE2, 0, A_DETUNE2, 74, A_MIX, 50, A_CUTOFF, 62, A_RES, 60, A_FENV, 64, A_L1RATE, 15,
                                      A_L1CUT, 75, A_AA, 90, A_AS, 115, A_AR, 100, S_DELAY, 30, S_REVERB, 70, END)
    FAC("ROUND BASS", E_ANALOG, PK_BASS, A_TUNE2, 52, A_MIX, 40, A_FTYPE, FT_LADDER, A_CUTOFF, 45, A_RES, 30, A_FENV, 100, A_FD, 45,
                                       A_FS, 20, A_AD, 60, A_AS, 100, A_AR, 15, END)
    FAC("SQUELCH", E_ANALOG, PK_BASS, A_WAVE1, 1, A_MIX, 0, A_FTYPE, FT_LADDER, A_CUTOFF, 30, A_RES, 110, A_FENV, 118, A_FD, 35, A_FS, 0,
                                    A_FDRIVE, 50, S_DRIVE, 20, S_GLIDE, 30, END)
    FAC("BOOM BASS", E_ANALOG, PK_BASS, A_WAVE1, 3, A_MIX, 0, A_CUTOFF, 127, A_FENV, 64, A_AD, 90, A_AS, 0, A_AR, 60, S_DRIVE, 25,
                                      S_GLIDE, 10, END)
    FAC("FM SLAP", E_FM, PK_BASS, F_ALGO, 0, F_FEEDBACK, 40, F_OP + 2, 120, F_OP + 3, 90, F_OP + 4, 1, F_OP + 6, 90, F_OP + 7, 50,
                                F_OP + 8, 5, F_OP + 10, 50, F_OP + 11, 35, F_OP + 14, 0, F_AD, 60, F_AS, 70, F_AR, 20, END)
    FAC("PULSE BASS", E_WAVE, PK_BASS, T_TABLE, 4, T_POS, 60, A_MIX, 0, A_SUB, 40, A_CUTOFF, 60, A_RES, 40, A_FENV, 100, A_FD, 45,
                                     A_FS, 20, A_AD, 60, A_AS, 90, A_AR, 15, END)
    FAC("TAPE BASS", E_ANALOG, PK_BASS, A_WAVE1, 2, A_MIX, 0, A_SUB, 50, A_CUTOFF, 60, A_AD, 70, A_AS, 80, A_AR, 20, S_TAPE, 90,
                                      S_DRIFT, 30, END)
    FAC("COMB BASS", E_ANALOG, PK_BASS, A_MIX, 0, A_SUB, 50, A_FTYPE, FT_COMB, A_CUTOFF, 56, A_KEY, 127, A_RES, 90, A_FENV, 64, A_AD, 60,
                                      A_AS, 60, A_AR, 20, END)
    FAC("RING BASS", E_ANALOG, PK_BASS, A_WAVE2, 3, A_TUNE2, 71, A_RING, 70, A_SUB, 50, A_CUTOFF, 60, A_RES, 40, A_FENV, 100, A_FD, 45,
                                      A_FS, 20, A_AD, 60, A_AS, 90, A_AR, 15, END)
    FAC("CZ RESO BASS", E_PHASE, PK_BASS, P_WAVE1, PW_RES1, P_AMT1, 10, A_MIX, 0, A_SUB, 40, P_SWEEP, 100, A_CUTOFF, 127, A_FENV, 64,
                                        A_FD, 40, A_FS, 10, A_AD, 60, A_AS, 90, A_AR, 15, END)
    FAC("FOLD BASS", E_WEST, PK_BASS, WC_MODE, WM_HELD, WC_RATIO, 0, WC_FM, 30, WC_FOLD, 50, WC_FOLDENV, 70, WC_COLOR, 100, A_AA, 0,
                                    A_AD, 40, A_AS, 70, A_AR, 15, S_TUNE, 52, END)
    FAC("BOUNCE BASS", E_ANALOG, PK_BASS, A_TUNE2, 52, A_MIX, 40, A_FTYPE, FT_LADDER, A_CUTOFF, 45, A_RES, 70, A_L1RATE, 80, A_L1WAVE, 1,
                                        A_L1CUT, 70, A_AD, 70, A_AS, 100, A_AR, 15, END)
    FAC("DEEP SPACE", E_SWARM, PK_AMBIENT, A_WAVE1, 3, W_VOICES, 1, W_DETUNE, 25, W_WIDTH, 127, W_MOTION, 90, A_CUTOFF, 85, A_AA, 104,
                                         A_AS, 127, A_AR, 120, S_DRIFT, 40, S_DELAY, 40, S_REVERB, 110, END)
    FAC("BELL FIELD", E_RESON, PK_AMBIENT, R_MODEL, RM_BELL, R_DECAY, 115, R_BRIGHT, 60, R_HARD, 40, R_WIDTH, 110, A_AR, 120,
                                         S_DELAY, 50, S_REVERB, 100, S_LEVEL, 80, END)
    FAC("TEMPLE", E_RESON, PK_AMBIENT, R_MODEL, RM_BOWL, R_EXCITER, RX_BOW, R_DECAY, 110, R_BRIGHT, 40, R_STRETCH, 50, A_AA, 100,
                                     A_AS, 120, A_AR, 115, S_REVERB, 100, END)
    FAC("RADIO", E_TEXTURE, PK_AMBIENT, TX_COLOR, TC_WHITE, TX_CHORD, TB_CLUSTER, TX_RES, 110, TX_TONE, 50, TX_MOTION, 90, TX_WANDER, 100,
                                      TX_GUSTS, 60, S_LOFI, 40, S_CRUSH, 30, S_LEVEL, 75, END)
    FAC("UNDERWATER", E_TEXTURE, PK_AMBIENT, TX_COLOR, TC_RUMBLE, TX_CHORD, TB_OCTAVES, TX_RES, 85, TX_TONE, 30, TX_WIDTH, 120,
                                           TX_MOTION, 20, TX_WANDER, 60, A_AA, 100, A_AR, 110, S_TUNE, 52, S_REVERB, 90, S_LEVEL, 40, END)
    FAC("COMB CLOUD", E_SWARM, PK_AMBIENT, W_VOICES, 1, A_NOISE, 80, A_FTYPE, FT_COMB, A_CUTOFF, 56, A_KEY, 127, A_RES, 110, A_FENV, 64,
                                         A_L1RATE, 20, A_L1CUT, 30, A_AA, 110, A_AS, 120, A_AR, 115, S_DELAY, 40, S_REVERB, 100, END)
    FAC("DROPLETS", E_WEST, PK_AMBIENT, WC_RATIO, 3, WC_FM, 15, WC_FMENV, 40, WC_FOLD, 0, WC_FOLDENV, 30, WC_DECAY, 70, WC_COLOR, 127,
                                      A_L1RATE, 90, A_L1WAVE, 3, A_L1PITCH, 12, S_DELAY, 60, S_REVERB, 90, END)
    FAC("CZ HAZE", E_PHASE, PK_AMBIENT, P_WAVE1, PW_RES2, P_AMT1, 40, P_WAVE2, PW_DSINE, P_AMT2, 60, A_TUNE2, 76, A_DETUNE2, 70,
                                      A_MIX, 40, P_SWEEP, 0, A_CUTOFF, 110, A_L2RATE, 15, A_L2SHAPE, 80, A_AA, 110, A_AS, 120,
                                      A_AR, 115, S_DRIFT, 50, S_CHORUS, 50, S_REVERB, 100, END)
    FAC("FM DRIFT", E_FM, PK_AMBIENT, F_ALGO, 4, F_OP + 2, 100, F_OP + 3, 127, F_OP + 4, 1, F_OP + 5, 72, F_OP + 6, 100, F_OP + 7, 127,
                                    F_OP + 8, 1, F_OP + 9, 56, F_OP + 10, 100, F_OP + 11, 127, F_OP + 12, 4, F_OP + 14, 40, F_OP + 15, 110,
                                    F_AA, 100, F_AS, 120, F_AR, 110, F_LRATE, 20, F_SWEEP, 50, F_BLOOM, 100, S_DRIFT, 70,
                                    S_REVERB, 100, END)
    FAC("NIGHT AIR", E_TEXTURE, PK_AMBIENT, TX_COLOR, TC_PINK, TX_CHORD, TB_MAJOR, TX_RES, 105, TX_TONE, 60, TX_AIR, 30, TX_MOTION, 30,
                                          TX_WANDER, 50, TX_GUSTS, 50, A_AA, 100, A_AR, 110, S_REVERB, 100, S_LEVEL, 70, END)
    FAC("GLASS DRONE", E_WAVE, PK_AMBIENT, T_TABLE, 1, T_POS, 30, T_OFFSET, 90, A_TUNE2, 76, A_MIX, 40, A_CUTOFF, 100, A_L2RATE, 10,
                                         A_L2SHAPE, 100, A_AA, 110, A_AS, 120, A_AR, 115, S_DRIFT, 40, S_DELAY, 30, S_REVERB, 100, END)
    FAC("TAPE LOOP", E_ANALOG, PK_AMBIENT, A_WAVE1, 2, A_WAVE2, 3, A_TUNE2, 76, A_MIX, 40, A_CUTOFF, 60, A_AA, 100, A_AS, 120, A_AR, 110,
                                         S_TAPE, 127, S_DRIFT, 60, S_LOFI, 20, S_DELAY, 50, S_REVERB, 80, END)
    FAC("TINE KEYS", E_FM, PK_KEYS, F_ALGO, 3, F_TOUCH, 100, F_OP + 2, 120, F_OP + 3, 80, F_OP + 4, 16, F_OP + 6, 50, F_OP + 7, 30,
                                  F_OP + 8, 1, F_OP + 10, 100, F_OP + 11, 85, F_OP + 12, 1, F_OP + 14, 60, F_OP + 15, 60, F_AD, 90,
                                  F_AS, 30, F_AR, 60, S_CHORUS, 40, END)
    FAC("TAPE PIANO", E_FM, PK_KEYS, F_ALGO, 3, F_OP + 2, 110, F_OP + 3, 90, F_OP + 4, 1, F_OP + 6, 50, F_OP + 7, 60, F_OP + 8, 1,
                                   F_OP + 10, 100, F_OP + 11, 85, F_OP + 12, 17, F_OP + 14, 25, F_OP + 15, 25, F_AD, 90, F_AS, 40,
                                   F_AR, 60, S_TAPE, 90, S_LOFI, 20, S_REVERB, 40, END)
    FAC("MUSIC BOX", E_RESON, PK_KEYS, R_MODEL, RM_BAR, R_DECAY, 80, R_BRIGHT, 70, R_HARD, 100, R_POS, 15, A_AR, 80, S_TUNE, 76,
                                     S_REVERB, 60, S_LEVEL, 127, END)
    FAC("CELESTE", E_FM, PK_KEYS, F_ALGO, 3, F_OP + 2, 120, F_OP + 3, 70, F_OP + 4, 7, F_OP + 6, 40, F_OP + 7, 40, F_OP + 8, 3,
                                F_OP + 10, 90, F_OP + 11, 60, F_OP + 12, 9, F_OP + 14, 30, F_OP + 15, 30, F_AD, 80, F_AS, 0, F_AR, 70,
                                S_REVERB, 60, END)
    FAC("HARP", E_RESON, PK_KEYS, R_MODEL, RM_STRING, R_EXCITER, RX_PLUCK, R_DECAY, 85, R_BRIGHT, 50, R_HARD, 50, R_POS, 50, A_AR, 90,
                                S_REVERB, 70, END)
    FAC("STEEL DRUM", E_FM, PK_KEYS, F_ALGO, 0, F_OP + 2, 120, F_OP + 3, 60, F_OP + 4, 4, F_OP + 6, 70, F_OP + 7, 40, F_OP + 10, 0,
                                   F_OP + 14, 0, F_AD, 70, F_AS, 0, F_AR, 60, S_REVERB, 40, END)
    FAC("GLITCH KEYS", E_ANALOG, PK_KEYS, A_WAVE1, 1, A_WAVE2, 0, A_TUNE2, 88, A_RING, 60, A_CUTOFF, 90, A_FENV, 110, A_FD, 30, A_FS, 0,
                                        A_AD, 35, A_AS, 0, A_AR, 30, S_CRUSH, 50, S_DELAY, 40, END)
    FAC("FM BLIP", E_FM, PK_KEYS, F_ALGO, 0, F_FEEDBACK, 60, F_OP + 2, 120, F_OP + 3, 40, F_OP + 4, 11, F_OP + 6, 100, F_OP + 7, 25,
                                F_OP + 8, 6, F_OP + 10, 60, F_OP + 11, 20, F_OP + 14, 0, F_AD, 30, F_AS, 0, F_AR, 20, S_DELAY, 50, END)
    FAC("CZ KEYS", E_PHASE, PK_KEYS, P_WAVE1, PW_DSINE, P_AMT1, 60, P_WAVE2, PW_RES1, P_AMT2, 20, A_TUNE2, 76, A_MIX, 25, P_SWEEP, 50,
                                   A_CUTOFF, 127, A_FENV, 64, A_FD, 60, A_FS, 20, A_AD, 80, A_AS, 30, A_AR, 60, S_CHORUS, 40, END)
    FAC("WOOD PING", E_WEST, PK_KEYS, WC_RATIO, 7, WC_FM, 10, WC_FMENV, 60, WC_FOLD, 0, WC_FOLDENV, 30, WC_DECAY, 50, WC_COLOR, 120,
                                    S_REVERB, 40, END)
    FAC("WORN PIANO", E_FM, PK_KEYS, F_ALGO, 3, F_OP + 2, 110, F_OP + 3, 85, F_OP + 4, 1, F_OP + 6, 40, F_OP + 7, 45, F_OP + 8, 3,
                                   F_OP + 10, 70, F_OP + 11, 70, F_OP + 12, 1, F_OP + 14, 20, F_OP + 15, 20, F_AD, 85, F_AS, 20,
                                   F_AR, 50, S_TAPE, 110, S_DRIFT, 50, S_LOFI, 25, S_CRUSH, 15, S_REVERB, 45, END)
    FAC("SOFT MALLET", E_RESON, PK_KEYS, R_MODEL, RM_BAR, R_DECAY, 70, R_BRIGHT, 35, R_HARD, 20, A_AR, 70, S_REVERB, 50, S_LEVEL, 127, END)
    FAC("COMBO ORGAN", E_ORGAN, PK_KEYS, OR_BAR + 0, 0, OR_BAR + 1, 0, OR_BAR + 2, 8, OR_BAR + 3, 8, OR_BAR + 4, 8, OR_BAR + 5, 8,
                                       OR_BAR + 8, 8, OR_VIB, OV_V3, OR_SPEED, OS_OFF, OR_OVER, 20, S_VELO, 0, END)
    FAC("CHIP BELL", E_CHIP, PK_CHIP, CP_WAVE, CW_TRI, CP_ARP, 2, CP_SPEED, 1, CP_FADE, 30, CP_RELEASE, 60, S_DELAY, 50, END)
    FAC("CHIP PAD", E_CHIP, PK_CHIP, CP_WAVE, CW_P25, CP_ARP, 0, CP_FADE, 100, CP_VIB, 50, CP_RELEASE, 90, S_CHORUS, 50, S_REVERB, 50, END)
    FAC("CHIP PLUCK", E_CHIP, PK_CHIP, CP_WAVE, CW_P12, CP_ARP, 0, CP_FADE, 10, CP_RELEASE, 20, CP_SWEEP, 70, S_DELAY, 40, END)
    FAC("CHIP SAW", E_CHIP, PK_CHIP, CP_WAVE, CW_SAW, CP_ARP, 0, CP_VIB, 50, CP_FADE, 64, CP_RELEASE, 30, S_DELAY, 30, END)
    /* the KITs: a whole one, and its kick alone (GENERATE's BEAT) */
    FAC("808 KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_808, END)
    FAC("909 KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_909, END)
    FAC("606 KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_606, END)
    FAC("ELECTRO KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_ELECTRO, END)
    FAC("ACOUSTIC KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_ACOUSTIC, END)
    FAC("DUSTY KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_DUSTY, S_LOFI, 25, S_CRUSH, 20, END)
    FAC("DEEP KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_DEEP, END)
    FAC("MINIMAL KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_MINIMAL, END)
    FAC("INDUSTRY KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_INDUSTRIAL, S_DRIVE, 30, END)
    FAC("GLITCH KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_GLITCH, S_CRUSH, 30, END)
    FAC("TRIBAL KIT", E_DRUMS, PK_DRUMS, D_DRUM, DR_KIT, D_KIT, KT_TRIBAL, END)
    FAC("KICK BOOM", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_808, END)
    FAC("KICK THUMP", E_DRUMS, PK_DRUMS, S_LEVEL, 63, D_KIT, KT_909, S_DRIVE, 25, END)
    FAC("KICK 606", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_606, END)
    FAC("KICK ELECTRO", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_ELECTRO, END)
    FAC("KICK FELT", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_ACOUSTIC, END)
    FAC("KICK DUSTY", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_DUSTY, S_LOFI, 25, S_CRUSH, 15, END)
    FAC("KICK DEEP", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_DEEP, END)
    FAC("KICK MINIMAL", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_MINIMAL, END)
    FAC("KICK HARD", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_INDUSTRIAL, S_DRIVE, 45, END)
    FAC("KICK GLITCH", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_GLITCH, S_CRUSH, 25, END)
    FAC("KICK TRIBAL", E_DRUMS, PK_DRUMS, S_PAN, 64, D_KIT, KT_TRIBAL, END)
#endif
