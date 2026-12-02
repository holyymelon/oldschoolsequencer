/* SPDX-License-Identifier: GPL-3.0-only */
/* The skins: what the screen's four shades are. The screen is drawn in four shades by role (text, quiet text, rules,
 * the ground), never in colours, so a skin is only these: each role's colour, and for a gradient the rules' and the
 * ground's at the bottom row (they fade top to bottom; text stays one colour, so it reads the same everywhere). The
 * PULSE brightens the ground toward FLASH on the beat. Dark skins are the same roles the other way round: light text
 * on a dark ground.
 *
 * The test checks each for reading: text against the ground (top, bottom, at the PULSE's brightest) at 4.5:1 or
 * more, quiet text at 3:1. */
#include "oss.h"

#define RGB(x) {(uint8_t)((x) >> 16), (uint8_t)((x) >> 8 & 0xFFu), (uint8_t)((x) & 0xFFu)}
#define FLAT(n, t, q, r, g, f) {n, {RGB(t), RGB(q), RGB(r), RGB(g)}, {RGB(r), RGB(g)}, RGB(f), 0}
#define FADE(n, t, q, r, g, rb, gb, f) {n, {RGB(t), RGB(q), RGB(r), RGB(g)}, {RGB(rb), RGB(gb)}, RGB(f), 1}

const skin_t SKINS[NSKIN] = {
    /*    name         text      quiet     rules     ground    (bottom: rules, ground)  flash */
    FLAT("GREEN",      0x0F380F, 0x306230, 0x8BAC0F, 0x9BBC0F,                         0xD0EC5C),   /* the first handheld */
    FLAT("POCKET",     0x1C1C1A, 0x4C4C46, 0x9A9A8E, 0xC6C6B8,                         0xF4F4E6),   /* its grey successor */
    FLAT("TEAL",       0x0A3A2E, 0x1F6B55, 0x2FB08A, 0x3ED4A6,                         0x9CF8D8),   /* the backlit one */
    FLAT("VIRTUAL",    0xFF2A2A, 0xC81818, 0x4A0606, 0x080000,                         0x3C0404),   /* red on black */
    FLAT("AMBER",      0xFFB52E, 0xC07A12, 0x5A3606, 0x160C02,                         0x5C3608),   /* an amber terminal */
    FADE("PHOSPHOR",   0x5CFF7A, 0x22B048, 0x145A26, 0x0A2412, 0x0B3316, 0x020803,     0x1C6030),   /* a green CRT, glowing */
    FLAT("COMMODORE",  0xCCC6FF, 0x9A8EEA, 0x5444B0, 0x352879,                         0x4A3CA0),   /* blue, ready */
    FLAT("NIGHT",      0xA8D020, 0x82AA1C, 0x23461A, 0x0C1E0C,                         0x2E5C1C),   /* the green, dark */
    FLAT("NEON",       0x3FE8FF, 0xE04FC0, 0x4A2478, 0x170A2A,                         0x4E1A70),   /* cyan and pink on purple */
    FADE("SUNSET",     0xFFE6F2, 0xFF9AC8, 0x5A2470, 0x1C0A36, 0xA2385E, 0x6E1A44,     0x8A2A6A),   /* purple into red */
    FADE("VAPOR",      0x3A1A5E, 0x7A4AA8, 0xF0A8D8, 0xFFD6EE, 0x9CD4F0, 0xC8ECFF,     0xFFA8E4),   /* pink into sky */
    FADE("MIDNIGHT",   0x7FEFFF, 0xC070FF, 0x2A3470, 0x080C24, 0x3C1C5C, 0x1C0830,     0x2C2C70),   /* a grid at night */
    FLAT("LAVENDER",   0x3A2C58, 0x6A5A92, 0xC4B6E6, 0xE8E0F8,                         0xC8ACFF),
    FLAT("MINT",       0x1C4638, 0x4A8670, 0xA6DCC6, 0xDCF6EA,                         0x9CF4CC),
    FLAT("PEACH",      0x5A2A1E, 0xA0604A, 0xF0BCA4, 0xFFE8DC,                         0xFFC0A0),
    FADE("OCEAN",      0xA8ECFF, 0x52A8CC, 0x145470, 0x06304A, 0x0A3044, 0x01121C,     0x0E5478),   /* deeper further down */
};

/* a role's colour at row y of h, with the ground flashed by f (0..256), as the panel takes it */
uint16_t skin_shade(uint32_t s, uint32_t role, uint32_t y, uint32_t h, uint32_t f)
{
    const skin_t *k = &SKINS[s % NSKIN];
    uint8_t c[3];
    uint32_t i, t = k->grad && h > 1u ? (y >= h ? h - 1u : y) * 256u / (h - 1u) : 0;
    uint16_t v;
    role &= 3u;
    for (i = 0; i < 3u; i++) {
        int32_t a = k->c[role][i], b = role >= 2u ? k->bot[role - 2u][i] : a;
        a += (b - a) * (int32_t)t / 256;
        if (role == 3u && f) a += ((int32_t)k->flash[i] - a) * (int32_t)(f > 256u ? 256u : f) / 256;
        c[i] = (uint8_t)a;
    }
    v = HB_RGB(c[0], c[1], c[2]);
    return (uint16_t)(v >> 8 | v << 8);
}
