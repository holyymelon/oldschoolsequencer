/* SPDX-License-Identifier: GPL-3.0-only */
/* RECESS's GENERATE (docs/RECESS.md): the playing pattern's 16 lanes written anew in a style; the sounds, the modules
 * and the other patterns stay. STYLE: HOUSE / TECHNO, BREAKS / JUNGLE / DNB, HIP HOP / LO-FI, IDM / GLITCH. DENSITY:
 * how many of the optional hits; WILD: how far from the style's habits (a second kick here, a tom there; in IDM
 * retrigs, conditions, locks and lanes of other lengths). Each lane's chance at each step comes from its role in the
 * kit's order (lane 1 the kick ... lane 16 the shaker). */
#include "oss_eng.h"

#ifdef RECESS
enum { G_HOUSE, G_BREAKS, G_HIPHOP, G_IDM, G_N };
const char *const GEN_STYLE[G_N] = {"HOUSE / TECHNO", "BREAKS / JUNGLE / DNB", "HIP HOP / LO-FI", "IDM / GLITCH"};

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

void rcs_generate(uint32_t style, uint32_t density, uint32_t wild)
{
    const line_t *t = style == G_BREAKS ? BREAKS : style == G_HIPHOP ? HIPHOP : style == G_IDM ? IDM : HOUSE;
    uint32_t n = style == G_BREAKS ? sizeof BREAKS / sizeof BREAKS[0] : style == G_HIPHOP ? sizeof HIPHOP / sizeof HIPHOP[0]
               : style == G_IDM ? sizeof IDM / sizeof IDM[0] : sizeof HOUSE / sizeof HOUSE[0], i, l, s;
    for (l = 0; l < NLANE; l++) lane_clear(l);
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
#endif
