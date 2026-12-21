/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's GENERATE (docs/RECESS.md): the playing pattern's 16 lanes written anew in a style; the sounds, the modules
 * and the other patterns stay. STYLE: HOUSE / TECHNO, BREAKS / JUNGLE / DNB, HIP HOP / LO-FI, IDM / GLITCH, DUB TECHNO
 * (a BREAKS pattern's parts, each on the first lane of its drum; the others sparse). DENSITY:
 * how many of the optional hits; WILD: how far from the style's habits (a second kick here, a tom there; in IDM
 * retrigs, conditions, locks and lanes of other lengths). Each lane's chance at each step comes from its role in the
 * kit's order (lane 1 the kick ... lane 16 the shaker). */
#include "oss_eng.h"

#ifdef RECESS
enum { G_HOUSE, G_BREAKS, G_HIPHOP, G_IDM, G_DUB, G_N };
const char *const GEN_STYLE[G_N] = {"HOUSE / TECHNO", "BREAKS / JUNGLE / DNB", "HIP HOP / LO-FI", "IDM / GLITCH", "DUB TECHNO"};
typedef char gen_n_ok[G_N == 5 ? 1 : -1];

typedef struct { uint8_t lane, vel; uint16_t must, may; uint8_t pc; } line_t;   /* must: always; may: pc % of DENSITY */
static const line_t HOUSE[] = {
    {0, 115, 0x1111, 0x0000, 0},  {2, 100, 0x1010, 0x0000, 0},  {4, 90, 0x4444, 0xAAAA, 50}, {5, 80, 0x0000, 0x4444, 60},
    {3, 70, 0x0000, 0x0888, 35},  {15, 60, 0x0000, 0xFFFF, 45}, {12, 40, 0x0000, 0x2222, 20}, {6, 90, 0x0000, 0x0001, 20},
    {11, 70, 0x0000, 0x8080, 15}};
static const line_t BREAKS[] = {
    {0, 115, 0x0401, 0x0804, 45}, {1, 110, 0x1010, 0x0000, 0},  {12, 45, 0x0000, 0x4280, 70}, {4, 85, 0x5555, 0xAAAA, 45},
    {5, 75, 0x0000, 0x0400, 40},  {6, 80, 0x0000, 0x5555, 30},  {3, 70, 0x0000, 0x2008, 30},  {2, 90, 0x0000, 0x1000, 20}};
static const line_t HIPHOP[] = {
    {0, 115, 0x0101, 0x0488, 55}, {1, 110, 0x1010, 0x0000, 0},  {4, 80, 0x5555, 0x0000, 0},   {5, 70, 0x0000, 0x4000, 35},
    {3, 70, 0x0000, 0x1010, 30},  {15, 55, 0x0000, 0x5555, 40}, {12, 40, 0x0000, 0x0240, 40}, {7, 75, 0x0000, 0x0020, 10}};
static const line_t IDM[] = {
    {0, 115, 0x0001, 0x2490, 50}, {1, 105, 0x0000, 0x1220, 60}, {13, 90, 0x0000, 0x9249, 50}, {14, 85, 0x0000, 0x4924, 45},
    {4, 80, 0x0000, 0x6DB6, 55},  {3, 75, 0x0000, 0x0842, 40},  {10, 85, 0x0000, 0x0410, 25}, {12, 45, 0x0000, 0x2492, 40}};

static void lane_clear(uint32_t l)
{
    uint32_t s;
    lane_t *ln = &lanes[l % NLANE];
    for (s = 0; s < MAXSTEP; s++) {
        ln->note[s] = REST; ln->vel[s] = 100u; ln->gate[s] = 8u; ln->flags[s] = 0; ln->miss[s] = 0; ln->late[s] = 0;
        ln->lockc[s] = 0; ln->lockd[s] = 0; ln->cond[s] = 0; ln->rtrig[s] = 0; ln->rfade[s] = 0;
    }
    ln->len = 16u; ln->div = 1u;
    lock_drop_lane(l % NLANE);
}

static void hit(uint32_t l, uint32_t s, uint32_t vel)
{
    lane_t *ln = &lanes[l % NLANE];
    int32_t v = (int32_t)vel + (int32_t)(rnd() % 13u) - 6;
    ln->note[s % MAXSTEP] = 48u; ln->gate[s % MAXSTEP] = 4u;
    ln->vel[s % MAXSTEP] = (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
}

static void dub_lanes(uint32_t density, uint32_t wild)   /* DUB TECHNO: one of TECHNO, FOUR FLOOR, MINIMAL, STEPPERS: each part
                                                         * on the first lane of its drum; the rest a hit here and there, off the
                                                         * beat (DENSITY), WILD strays */
{
    static const char *const PAT[4] = {"TECHNO", "FOUR FLOOR", "MINIMAL", "STEPPERS"};
    uint32_t pat = breaks_find(PAT[rnd() % 4u]), had = 0, l, s, part, lv;
    for (l = 0; l < NLANE; l++) {
        part = breaks_part(NTRACK + l);
        if (IS_NOTES(lanes[l].snd[D_DRUM])) continue;   /* (BASS, VOX: as they were written, cleared) */
        if (breaks_has(pat, part) && !(had >> part & 1u)) {
            had |= 1u << part;
            for (s = 0; s < 16u; s++) if ((lv = breaks_level(pat, part, s)) != 0u) hit(l, s, lv == 3u ? 115u : lv == 2u ? 95u : 50u);
        } else
            for (s = 0; s < 16u; s++)
                if ((s % 4u == 2u || s % 4u == 3u) && rnd() % 400u < density) hit(l, s, 55u + rnd() % 25u);
        for (s = 0; s < 16u; s++) if (wild && rnd() % 1000u < wild && lanes[l].note[s] > 127u) hit(l, s, 60u);   /* (WILD: strays) */
    }
}

void rcs_generate(uint32_t style, uint32_t density, uint32_t wild)
{
    const line_t *t = style == G_BREAKS ? BREAKS : style == G_HIPHOP ? HIPHOP : style == G_IDM ? IDM : HOUSE;
    uint32_t n = style == G_BREAKS ? sizeof BREAKS / sizeof BREAKS[0] : style == G_HIPHOP ? sizeof HIPHOP / sizeof HIPHOP[0]
               : style == G_IDM ? sizeof IDM / sizeof IDM[0] : sizeof HOUSE / sizeof HOUSE[0], i, l, s;
    for (l = 0; l < NLANE; l++) lane_clear(l);
    if (GEN_SND % 3u)                                   /* SOUNDS: STYLE, each lane the style's for its role; ANY, any of its drum's */
        for (l = 0; l < NLANE; l++) if (!IS_NOTES(lanes[l].snd[D_DRUM])) mach_gen_sound(l, style, GEN_SND % 3u, rnd());
    if (style == G_DUB) { dub_lanes(density, wild); seq_lanes_top(); seq_preview(); return; }
    for (i = 0; i < n; i++) {
        const line_t *ln = &t[i];
        for (s = 0; s < 16u; s++) {
            uint32_t on = ln->must >> s & 1u;
            if (!on && ln->may >> s & 1u) on = rnd() % 100u < ln->pc * density / 50u;
            if (!on && wild && rnd() % 1000u < wild * (style == G_IDM ? 4u : 1u)) on = 1u;   /* (WILD: strays) */
            if (on) hit(ln->lane, s, ln->vel * (s % 4u ? 85u : 100u) / 100u);
        }
    }
    if (wild > 30u) for (s = 0; s < 16u; s++)           /* (the toms: a run now and then) */
        if (rnd() % 100u < (wild - 30u) / 6u) hit(8u + rnd() % 3u, s, 90u);
    if (style == G_BREAKS && wild > 40u) { hit(1, 14, 70); lanes[1].rtrig[14] = (uint8_t)(1u | 4u << 3); }   /* (a snare roll in) */
    if (style == G_HIPHOP) {                            /* lo-fi: the hats darker, everything a little laid back */
        lanes[4].snd[D_CUTOFF] = (uint8_t)(110u - wild / 2u); lanes[15].snd[D_CUTOFF] = 100u;
        for (l = 0; l < NLANE; l++) for (s = 1; s < 16u; s += 2u) lanes[l].late[s] = (uint8_t)(4u + wild / 12u);
    }
    if (style == G_IDM) {                               /* retrigs, conditions, locks, other lengths */
        for (l = 0; l < NLANE; l++)
            for (s = 0; s < 16u; s++) {
                if (lanes[l].note[s] > 127u) continue;
                if (rnd() % 100u < wild / 3u) { lanes[l].rtrig[s] = (uint8_t)((1u + rnd() % 6u) | (4u + rnd() % 4u) << 3); lanes[l].rfade[s] = (uint8_t)(int8_t)((int32_t)(rnd() % 120u) - 60); }
                if (rnd() % 100u < wild / 4u) lanes[l].cond[s] = (uint8_t)(rnd() & 1u ? CD_AB + rnd() % 9u : CD_NOTFIRST);
                if (rnd() % 100u < wild / 4u) lock_set(l, s, D_TUNE, (int32_t)(52u + rnd() % 24u));
            }
        if (wild > 50u) { lanes[13].len = 12u; lanes[14].len = 15u; lanes[3].len = 10u; }
    }
    seq_lanes_top();
    seq_preview();
}

/* ---- DICE (HOME > DICE): a lane's steps anew by what plays on it (a kick on the beats, a snare on 2 and 4, hats on
 * the 8ths, a crash on the one ...; BASS and VOX their notes in GLO > KEY, a slide and an accent here and there), WILD
 * further from the habit (strays; past half, retrigs and conditions); its modules' knobs and FX rolled as the module
 * DICE does (a lane with no FX gets one). 1 steps, 2 modules, 4 FX: what it did ---- */
static uint32_t role_pc(uint32_t d, uint32_t b)       /* the chance (%) of a hit at the bar's 16th b, by the drum */
{
    switch (d) {
    case DR_MKICK: case DR_KICK: return b == 0u ? 100u : b % 4u == 0u ? 80u : b % 2u == 0u ? 12u : 6u;
    case DR_MSNARE: case DR_SNARE: case DR_MCLAP: case DR_CLAP: return b == 4u || b == 12u ? 95u : 7u;
    case DR_MHATS: case DR_HAT: case DR_MSHAKER: case DR_MXHATS: return b % 2u == 0u ? 85u : 30u;
    case DR_MCYMBAL: case DR_CYMBAL: return b == 0u ? 70u : 3u;
    case DR_MNOISE: return b == 0u ? 60u : 2u;
    case DR_MBASS: return b % 4u == 0u ? 70u : b % 2u == 0u ? 35u : 25u;
    case DR_MVOX: return b % 4u == 0u ? 40u : b % 2u == 0u ? 20u : 10u;
    case DR_MTOM: case DR_MPERC: case DR_MXPERC: case DR_MGLITCH: return b % 2u ? 20u : b % 4u == 2u ? 15u : 8u;
    default: return b % 4u == 0u ? 50u : 15u;
    }
}
static uint32_t key_note(uint32_t base)                 /* a note of GLO > KEY's scale near base (the root and fifth most) */
{
    uint32_t pcs = pcs_of(set.key_root % 12u, set.mood % NSCALE), r = rnd() % 100u, p, d, n = 0, want;
    want = r < 35u ? 0u : r < 55u ? 4u : r < 65u ? 7u : rnd() % 7u;   /* (degrees: the root, the fifth, the octave, any) */
    p = base + set.key_root % 12u;
    for (d = 0; d < 24u && n < want; d++) { p++; if (pcs >> (p % 12u) & 1u) n++; }
    while (!(pcs >> (p % 12u) & 1u)) p++;
    return p > 127u ? 127u : p;
}
uint32_t rcs_dice_lane(uint32_t l, uint32_t what, uint32_t wild)
{
    lane_t *ln = &lanes[l % NLANE];
    uint32_t d = ln->snd[D_DRUM], len = ln->len < 1u ? 1u : ln->len > MAXSTEP ? MAXSTEP : ln->len, s, k, did = 0, n = 0;
    uint32_t notes = IS_NOTES(d);
    l %= NLANE;
    if (what & 1u) {
        for (s = 0; s < MAXSTEP; s++) {
            ln->note[s] = REST; ln->vel[s] = 100u; ln->gate[s] = 8u; ln->flags[s] = 0; ln->miss[s] = 0; ln->late[s] = 0;
            ln->lockc[s] = 0; ln->lockd[s] = 0; ln->cond[s] = 0; ln->rtrig[s] = 0; ln->rfade[s] = 0;
        }                                               /* (its locks kept: PRESETS left brings it all back) */
        for (s = 0; s < len; s++) {
            uint32_t b = s % 16u, pc = role_pc(d, b);
            pc += (100u - pc) * wild / 300u;            /* (WILD: strays) */
            if (rnd() % 100u >= pc) continue;
            n++;
            ln->note[s] = notes ? (uint8_t)key_note(d == DR_MVOX ? 48u : 36u + (rnd() % 10u == 0u ? 12u : 0u)) : 48u;
            ln->vel[s] = (uint8_t)((b % 4u == 0u ? 105u : b % 2u == 0u ? 85u : 65u) + rnd() % 13u - 6u);
            ln->gate[s] = (uint8_t)(notes ? 6u + rnd() % 8u : 4u);
            if (notes && rnd() % 100u < 20u) ln->flags[s] |= ST_ACCENT;
            if (notes && s && ln->note[s - 1u] <= 127u && rnd() % 100u < 15u + wild / 5u) {   /* (a slide: tied over from the last) */
                ln->flags[s] |= ST_SLIDE; ln->gate[s - 1u] = 20u;
            }
            if (!notes && wild > 50u && rnd() % 100u < (wild - 50u) / 3u) ln->rtrig[s] = (uint8_t)((1u + rnd() % 3u) | (4u + rnd() % 3u) << 3);
            if (wild > 60u && rnd() % 100u < (wild - 60u) / 4u) ln->cond[s] = (uint8_t)(rnd() & 1u ? CD_AB + rnd() % 9u : CD_NOTFIRST);
        }
        if (!n) { ln->note[0] = notes ? (uint8_t)key_note(d == DR_MVOX ? 48u : 36u) : 48u; ln->vel[0] = 100u; ln->gate[0] = notes ? 8u : 4u; }
        did |= 1u;
    }
    if (what & 2u)                                      /* its modules' knobs (not STEPS) */
        for (k = 0; k < NRH + NPI; k++) {
            uint32_t kind = k < NRH ? KIND_RH : KIND_PI, i = k < NRH ? k : k - NRH;
            const slot_t *sl = slot_of(NTRACK + l, kind, i);
            if (!sl->type || (kind == KIND_RH && sl->type == R_STEPS) || (kind == KIND_PI && sl->type == P_STEPS)) continue;
            if (slot_dice(NTRACK + l, kind, i) >= 0) did |= 2u;
        }
    if (what & 4u) {                                    /* its FX (none: one, new) */
        for (k = 0; k < NFX; k++) if (slot_of(NTRACK + l, KIND_FX, k)->type && slot_dice(NTRACK + l, KIND_FX, k) >= 0) did |= 4u;
        if (!(did & 4u) && slot_dice(NTRACK + l, KIND_FX, 0) >= 0) did |= 4u;
    }
    seq_preview();
    return did;
}
#endif
