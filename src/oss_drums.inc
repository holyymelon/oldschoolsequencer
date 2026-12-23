/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's drums (oss_voice.c takes this in; RECESS has its own). The audio's code fills the FM-1's flash cache (32 KB)
 * to the brim: a drum's own code, fetched as it's hit, cost more than its sound. So nearly every drum is one small loop,
 * in RAM (drum_run): sines falling in pitch, squares (hats, cymbals, the cowbell), noise, a filter; BLIP and METAL are
 * drum_fm's. What a hit needs is worked out once, as it starts, or as a knob moves (drum_set) */
/* ---- OLDSCHOOL's KITs: each note's drum, tuned (semitones), with its own DECAY, TONE, SNAP, PUNCH (as the knobs' values),
 * how long its pitch falls (as DECAY's) and its level (80: as a plain one). The notes: C the kick, C# a second, D the
 * snare, D# the clap, E a rim or a second snare, F the tom, F# the closed hat, G G# A three percussions, A# the open hat,
 * B a cymbal ---- */
typedef struct { uint8_t drum; int8_t up; uint8_t decay, tone, snap, punch, fall, vol; } kv_t;
static const uint8_t SOLO_AT[DR_OHAT + 1u] = {0, 2, 6, 3, 5, 12, 10};   /* (one drum alone: which of the kit's it is) */
static uint32_t kv_at(uint32_t v, uint32_t knob, uint32_t from)   /* a kit's value, moved as far as the knob is from its start */
{
    int32_t r = (int32_t)v + (int32_t)knob - (int32_t)from;
    return (uint32_t)(r < 0 ? 0 : r > 127 ? 127 : r);
}
static const kv_t KV[KT_N - 1u][12] = {
    {   /* 808: a long soft boom, a snappy snare, ticking hats, a cowbell, congas */
        {DR_BOOM, 3, 92, 18, 12, 40, 14, 80}, {DR_KICK, 5, 70, 10, 10, 45, 10, 108}, {DR_SNARE, 0, 42, 62, 96, 40, 8, 86},
        {DR_CLAP, 0, 58, 60, 40, 70, 8, 80}, {DR_RIM, 2, 60, 60, 40, 70, 6, 79}, {DR_TOM, 0, 74, 8, 5, 25, 20, 96},
        {DR_HAT, 0, 22, 92, 10, 70, 8, 149}, {DR_COWBELL, 0, 52, 50, 40, 70, 8, 61}, {DR_CONGA, 2, 46, 20, 20, 30, 10, 71},
        {DR_CLAVE, 0, 40, 60, 20, 70, 6, 82}, {DR_OHAT, 0, 68, 92, 10, 70, 8, 127}, {DR_CYMBAL, -3, 92, 60, 20, 70, 8, 43},
    },
    {   /* 909: a hard thump, a noisy snare, 6-bit hats, a ride */
        {DR_KICK, 1, 62, 62, 70, 100, 13, 93}, {DR_KICK, 6, 48, 80, 90, 110, 10, 92}, {DR_SNARE, 2, 56, 78, 104, 90, 10, 62},
        {DR_CLAP, 2, 52, 92, 40, 70, 8, 74}, {DR_RIM, 5, 44, 90, 70, 70, 6, 76}, {DR_TOM, 2, 66, 40, 40, 70, 18, 77},
        {DR_909HAT, 0, 26, 70, 60, 70, 8, 42}, {DR_TOM, 7, 58, 40, 40, 70, 16, 69}, {DR_909HAT, 3, 16, 90, 80, 70, 8, 68},
        {DR_909RIDE, 0, 66, 70, 40, 70, 8, 30}, {DR_909HAT, 0, 72, 74, 60, 70, 8, 39}, {DR_CYMBAL, 0, 96, 84, 80, 70, 8, 29},
    },
    {   /* 606: small and tinny */
        {DR_KICK, 7, 44, 6, 60, 35, 7, 165}, {DR_KICK, 11, 36, 10, 60, 40, 7, 152}, {DR_SNARE, 5, 34, 96, 78, 30, 6, 109},
        {DR_CLAP, 5, 34, 110, 40, 70, 8, 82}, {DR_RIM, 8, 36, 40, 60, 70, 6, 87}, {DR_TOM, 7, 48, 0, 20, 30, 12, 132},
        {DR_HAT, 5, 14, 112, 5, 70, 8, 170}, {DR_TOM, 12, 42, 0, 20, 30, 12, 119}, {DR_HAT, 8, 10, 120, 0, 70, 8, 170},
        {DR_COWBELL, 7, 34, 80, 40, 70, 8, 61}, {DR_OHAT, 5, 56, 112, 5, 70, 8, 151}, {DR_CYMBAL, 6, 78, 110, 10, 70, 8, 51},
    },
    {   /* ELECTRO: the 80s' digital ones: a gated snare, a knocking kick, synth toms */
        {DR_KICK, 3, 52, 34, 100, 70, 16, 113}, {DR_BLIP, -29, 48, 10, 30, 60, 8, 92}, {DR_80SNARE, 0, 46, 70, 40, 80, 14, 52},
        {DR_CLAP, -2, 66, 70, 40, 70, 8, 74}, {DR_RIM, 0, 52, 80, 80, 70, 6, 81}, {DR_TOM, 4, 78, 30, 10, 110, 40, 73},
        {DR_HAT, 2, 24, 84, 70, 70, 8, 52}, {DR_TOM, 11, 72, 30, 10, 110, 40, 61}, {DR_TAMB, 0, 40, 70, 40, 70, 8, 49},
        {DR_COWBELL, 3, 58, 64, 40, 70, 8, 49}, {DR_OHAT, 2, 74, 84, 70, 70, 8, 48}, {DR_CYMBAL, -2, 100, 74, 70, 70, 8, 30},
    },
    {   /* ACOUSTIC: a felt beater, skins, brushes */
        {DR_FELT, 7, 54, 50, 90, 60, 9, 93}, {DR_FELT, 10, 44, 60, 80, 60, 9, 89}, {DR_SNARE, 3, 50, 50, 84, 70, 9, 86},
        {DR_BRUSH, 0, 54, 60, 70, 50, 8, 114}, {DR_RIM, -7, 50, 50, 80, 70, 6, 101}, {DR_SKIN, 0, 66, 50, 50, 60, 12, 92},
        {DR_HAT, -2, 28, 74, 100, 70, 8, 35}, {DR_SKIN, 7, 58, 50, 50, 60, 12, 77}, {DR_TAMB, 0, 44, 60, 60, 70, 8, 39},
        {DR_BELL, 0, 62, 40, 60, 70, 8, 58}, {DR_OHAT, -2, 78, 70, 100, 70, 8, 33}, {DR_CYMBAL, -4, 100, 60, 90, 70, 8, 26},
    },
    {   /* DUSTY: an old record's: short, dark, boxy */
        {DR_FELT, 9, 46, 34, 110, 90, 12, 96}, {DR_KICK, 8, 38, 70, 40, 50, 10, 113}, {DR_SNARE, -1, 44, 30, 88, 90, 12, 114},
        {DR_CLAP, -6, 44, 30, 40, 70, 8, 104}, {DR_BRUSH, -2, 40, 40, 100, 70, 8, 129}, {DR_SKIN, -2, 54, 20, 60, 70, 12, 108},
        {DR_HAT, -5, 20, 44, 110, 70, 8, 43}, {DR_SHAKER, 0, 34, 30, 60, 70, 8, 65}, {DR_SKIN, 9, 40, 40, 90, 60, 8, 90},
        {DR_RIM, -10, 40, 30, 60, 70, 6, 115}, {DR_OHAT, -5, 60, 44, 110, 70, 8, 42}, {DR_CYMBAL, -8, 80, 30, 100, 70, 8, 31},
    },
    {   /* DEEP: dub's: round and quiet, a rim for a snare, a shaker */
        {DR_KICK, 0, 70, 8, 4, 40, 16, 142}, {DR_KICK, 5, 56, 5, 4, 30, 14, 130}, {DR_RIM, -5, 62, 20, 30, 70, 6, 146},
        {DR_CLAP, -4, 72, 24, 40, 70, 8, 89}, {DR_RIM, 0, 40, 30, 20, 70, 6, 102}, {DR_CONGA, -9, 60, 8, 10, 30, 14, 86},
        {DR_SHAKER, 0, 28, 40, 70, 70, 8, 43}, {DR_CONGA, 0, 52, 14, 14, 30, 12, 74}, {DR_HAT, -4, 20, 50, 80, 70, 8, 68},
        {DR_CLAVE, -9, 46, 20, 10, 70, 6, 109}, {DR_OHAT, -3, 64, 50, 90, 70, 8, 38}, {DR_909RIDE, -5, 80, 30, 30, 70, 8, 42},
    },
    {   /* MINIMAL: clicks and ticks */
        {DR_KICK, 4, 40, 14, 30, 75, 8, 163}, {DR_KICK, 12, 26, 10, 50, 60, 6, 170}, {DR_RIM, 7, 30, 90, 50, 70, 5, 119},
        {DR_CLAP, 7, 22, 100, 40, 70, 8, 86}, {DR_CLAVE, 5, 26, 60, 60, 70, 5, 90}, {DR_BLIP, -12, 34, 6, 20, 80, 10, 99},
        {DR_HAT, 6, 8, 110, 90, 70, 8, 71}, {DR_BLIP, 7, 24, 20, 30, 70, 6, 86}, {DR_SHAKER, 0, 14, 110, 120, 70, 8, 86},
        {DR_CLAVE, -4, 30, 50, 40, 70, 5, 100}, {DR_OHAT, 6, 40, 110, 90, 70, 8, 62}, {DR_BELL, 9, 40, 30, 20, 70, 6, 108},
    },
    {   /* INDUSTRIAL: driven, clanging */
        {DR_BOOM, 5, 60, 110, 90, 120, 18, 30}, {DR_METAL, -24, 50, 40, 90, 90, 14, 32}, {DR_80SNARE, -4, 58, 40, 90, 110, 20, 22},
        {DR_CLAP, -5, 76, 80, 40, 70, 8, 38}, {DR_METAL, 6, 34, 90, 100, 90, 8, 31}, {DR_METAL, -12, 66, 70, 40, 100, 22, 26},
        {DR_METAL, 26, 16, 120, 110, 60, 8, 39}, {DR_METAL, 0, 52, 60, 30, 80, 14, 25}, {DR_909HAT, -4, 22, 40, 120, 70, 8, 20},
        {DR_COWBELL, -7, 60, 30, 40, 70, 8, 31}, {DR_909HAT, -5, 78, 50, 110, 70, 8, 20}, {DR_CYMBAL, -9, 104, 40, 60, 70, 8, 20},
    },
    {   /* GLITCH: blips and torn bits */
        {DR_KICK, 5, 34, 90, 110, 127, 7, 131}, {DR_BLIP, -24, 40, 90, 90, 127, 12, 67}, {DR_BLIP, 5, 30, 110, 120, 30, 6, 82},
        {DR_80SNARE, 9, 10, 100, 80, 30, 6, 42}, {DR_BLIP, 19, 22, 70, 110, 90, 6, 70}, {DR_BLIP, -7, 50, 40, 60, 120, 26, 55},
        {DR_BLIP, 40, 10, 100, 120, 20, 5, 76}, {DR_METAL, 12, 24, 110, 60, 110, 8, 88}, {DR_RIM, 14, 24, 100, 110, 70, 5, 73},
        {DR_BLIP, 12, 44, 8, 40, 127, 30, 45}, {DR_METAL, 28, 46, 120, 90, 60, 8, 71}, {DR_METAL, 19, 70, 90, 40, 30, 8, 55},
    },
    {   /* TRIBAL: hands, wood and shells */
        {DR_SKIN, -12, 70, 40, 60, 90, 16, 137}, {DR_SKIN, -5, 58, 50, 60, 70, 12, 107}, {DR_CONGA, 5, 40, 80, 120, 40, 8, 108},
        {DR_CLAP, 1, 40, 70, 40, 70, 8, 84}, {DR_BONGO, 0, 36, 70, 90, 40, 6, 82}, {DR_CONGA, -5, 62, 40, 40, 40, 12, 81},
        {DR_SHAKER, 0, 24, 90, 80, 70, 8, 52}, {DR_BONGO, -3, 44, 50, 50, 40, 8, 81}, {DR_CLAVE, -2, 36, 60, 40, 70, 6, 87},
        {DR_CONGA, 0, 52, 60, 60, 40, 10, 64}, {DR_TAMB, 0, 62, 60, 40, 70, 8, 50}, {DR_BELL, -5, 60, 50, 60, 70, 8, 96},
    },
};

typedef struct {
    uint32_t k0, k1, k2;                                /* the knobs, the note it was worked out from */
    uint8_t fm, np, ns, sq, fl;                         /* drum_fm's; how many sines, squares; from which sine on the squared envelope */
    float inc[4], a[4], b[4];                           /* each sine's step, how much with the amp's envelope, */
    float drive, pp, pb;                                /*  the noise's envelope; the first's drive; the pitch's fall: how much */
    float g1, g2, g3, g0;                               /* the filter, worked out */
    float bn, bp, ba, ha, lp, rp;                       /* what comes out of it: band by the noise's envelope, by the click's, by the
                                                         * amp's; high; low; and the noise raw */
    float st[6], sm, sz, qn, qi;                        /* the squares' steps, how much of them and of the noise; the bits */
    float ca, cn, cp, att, hold;                        /* the envelopes' falls; a swell; a gate (samples) */
    float vol;
} dp_t;
enum { DF_FILT = 1, DF_CLAP = 2, DF_JINGLE = 4, DF_METAL = 8, DF_NTAIL = 16 };
static dp_t DP[NVO];

static __attribute__((noinline)) void drum_set(const voice_t *v, const uint8_t *q, dp_t *d)
{
    uint32_t drum = q[D_DRUM] < DR_N ? q[D_DRUM] : DR_KICK, dk = q[D_DECAY], fall = 8u, k, kit = q[D_KIT] < KT_N ? q[D_KIT] : 0u;
    uint32_t tone_v = q[D_TONE], snap_v = q[D_SNAP], punch_v = q[D_PUNCH], w = 12u;
    float up = semis(q[S_TUNE]) + semis(q[D_TUNE]), tone, snap, punch, base = 54.0f, gp, kq = 1.2f, inc, mul, all = 1.0f;
    d->vol = 0.8f;
    if (kit) w = drum == DR_KIT ? v->note % 12u : drum <= DR_OHAT ? SOLO_AT[drum] : 12u;
    if (w < 12u) {                                      /* a KIT's own drum: the knobs, from where they start, move it */
        const kv_t *kv = &KV[kit - 1u][w];
        if (drum != DR_KIT && tuned_by_note(drum)) up += (float)v->note - 48.0f;
        drum = kv->drum; up += (float)kv->up;
        dk = kv_at(kv->decay, dk, 60u);
        tone_v = kv_at(kv->tone, tone_v, 40u);
        snap_v = kv_at(kv->snap, snap_v, 40u);
        punch_v = kv_at(kv->punch, punch_v, 70u);
        fall = kv->fall; d->vol = (float)kv->vol * 0.01f;
    } else if (drum == DR_KIT) {
        uint32_t pc = v->note % 12u;
        drum = KIT_DRUM[pc];
        up += (float)KIT_UP[pc];
        if (pc == 10u) dk = dk + 30u > 127u ? 127u : dk + 30u;   /* the open hat */
        if (pc == 6u || pc == 8u) dk = dk / 3u;
    } else if (tuned_by_note(drum)) up += (float)v->note - 48.0f;   /* one drum: the note tunes it */
    tone = (float)tone_v * (1.0f / 127.0f); snap = (float)snap_v * (1.0f / 127.0f); punch = (float)punch_v * (1.0f / 127.0f);
    for (k = 0; k < 4u; k++) d->inc[k] = d->a[k] = d->b[k] = 0.0f;
    d->fm = 0; d->np = 1u; d->ns = 0; d->sq = 4u; d->fl = DF_FILT; d->qn = 0.0f;
    d->drive = d->pp = d->pb = d->bn = d->bp = d->ba = d->ha = d->lp = d->rp = d->hold = 0.0f;
    d->att = 0.0f;
    d->ca = OSS_DECAY[drum == DR_SNARE ? dk / 2u : drum == DR_RIM ? dk / 4u : drum == DR_CLAVE ? dk / 3u : dk];
    d->cn = OSS_DECAY[drum == DR_SNARE ? dk : dk / 2u];
    d->cp = OSS_DECAY[fall];
    gp = 100.0f + tone * 30.0f;
    d->a[0] = 1.0f;
    switch (drum) {
    case DR_KICK: case DR_TOM:                          /* a sine falling in pitch, a click */
        base = drum == DR_TOM ? 43.0f : 31.0f; d->fl = 0;   /* 98, 49 Hz */
        d->pp = punch * 5.0f; d->drive = 1.0f + tone * 3.0f; d->rp = snap * (drum == DR_TOM ? 0.3f : 0.6f); all = 0.55f;
        break;
    case DR_BOOM:                                       /* the 808's long boom */
        base = 28.0f; d->fl = 0; d->pb = punch * 1.5f; d->drive = 1.0f + tone * 2.0f; d->a[0] = 0.85f; d->rp = snap * 0.3f;
        break;
    case DR_FELT:                                       /* a felt beater's soft one */
        base = 31.0f; d->pp = punch * 1.2f; d->a[0] = 0.8f; d->lp = snap * 0.64f; gp = 64.0f + tone * 24.0f; kq = 1.4f;
        break;
    case DR_SNARE:                                      /* a body and the noise */
        d->pp = 0.3f * punch; d->a[0] = (1.0f - snap * 0.5f) * 0.8f; d->bn = snap * 1.6f; d->fl |= DF_NTAIL;
        break;
    case DR_80SNARE:                                    /* two tones and noise, gated, in 8 bits */
        base = 52.0f; d->np = 2u; d->inc[1] = 1.9f; d->pp = 0.4f * punch; d->a[0] = 0.5f; d->a[1] = 0.3f; d->bn = (0.5f + snap) * 1.3f;
        d->hold = 1500.0f + (float)dk * 60.0f; d->fl |= DF_NTAIL; d->qn = 128.0f; kq = 1.1f;
        break;
    case DR_CLAP:                                       /* three bursts 10 ms apart, then the tail */
        d->np = 0; d->ba = 1.6f; d->fl |= DF_CLAP; gp = 88.0f + tone * 14.0f; kq = 0.7f;
        break;
    case DR_RIM:                                        /* two short sines (a third apart, the low one quieter), a click */
        base = 89.0f; d->np = 2u; d->inc[1] = 0.34f; d->a[0] = 0.7f + tone * 0.3f; d->a[1] = 0.45f; d->bp = snap * 1.2f; kq = 1.0f;
        break;
    case DR_CLAVE:                                      /* a hard wood's ping, and its click */
        base = 98.0f; d->fl = 0; all = 0.8f + tone * 0.4f; d->a[0] = 0.8f; d->rp = snap * 0.3f;
        break;
    case DR_CONGA: case DR_BONGO:                       /* a skin: its note and an overtone, falling a little; SNAP: the slap */
        base = drum == DR_BONGO ? 67.0f : 57.0f; d->np = 2u; d->inc[1] = 1.51f; d->pp = punch * 0.6f; d->b[1] = 0.2f + tone * 0.5f;
        d->bp = snap * 1.5f; all = 0.62f; kq = 1.4f;
        break;
    case DR_SKIN:                                       /* a drum's skin: three modes, each its own decay */
        base = 45.0f; d->np = 3u; d->sq = 2u; d->inc[1] = 1.59f; d->inc[2] = 2.14f; d->pp = punch * 0.4f;
        d->b[1] = 0.3f + tone * 0.4f; d->b[2] = tone * 0.4f; d->bp = snap * 0.9f; all = 0.55f; kq = 1.3f;
        break;
    case DR_BELL:                                       /* sines at a bell's odd ratios; the high ones go first */
        base = 79.0f; d->np = 4u; d->fl = 0; d->inc[1] = 2.4f; d->inc[2] = 3.9f; d->inc[3] = 5.4f; d->a[1] = 0.6f;
        d->b[2] = 0.4f * (0.4f + tone); d->b[3] = 0.25f * (0.4f + tone); d->rp = snap * 0.44f; all = 0.45f;
        break;
    case DR_SHAKER: case DR_BRUSH:                      /* noise swelling in, then falling; a shaker high, a brush lower */
        d->np = 0; d->att = 1.0f / (40.0f + (1.0f - snap) * (drum == DR_BRUSH ? 1600.0f : 700.0f));
        if (drum == DR_BRUSH) { d->ba = 1.4f; gp = 92.0f + tone * 24.0f; kq = 1.6f; } else { d->ha = 1.1f; gp = 110.0f + tone * 24.0f; kq = 0.9f; }
        break;
    case DR_BLIP:                                       /* a sine moving another, its depth falling fast */
        base = 72.0f; d->fm = 1u; d->fl = 0; d->pp = punch * 2.0f; d->inc[1] = 1.0f + tone * 7.0f; d->b[1] = 0.2f + snap * 3.0f; all = 0.7f;
        break;
    case DR_METAL:                                      /* sines at odd ratios, moving each other, with feedback */
        base = 66.0f; d->fm = 1u; d->fl |= DF_METAL; d->pp = punch * 2.0f; d->inc[1] = 2.76f; d->inc[2] = 1.414f; d->b[1] = tone * 0.8f;
        d->b[2] = 0.5f + tone * 2.0f; d->bn = snap * 0.8f; all = 0.6f;
        break;
    default: {                                          /* six squares and noise, high-passed; the cowbell: two, band-passed */
        float sn = snap * 0.6f, gain = 2.4f, sq = 1.0f - sn;
        d->np = 0; d->ns = 6u;
        mul = 1.0f;
        gp = 112.0f + tone * 20.0f;
        if (drum == DR_CYMBAL) { mul = 1.9f; sn = 0.3f + snap * 0.5f; sq = 1.0f - sn; gain = 2.0f; gp = 104.0f + tone * 24.0f; }
        else if (drum == DR_TAMB || drum == DR_909HAT || drum == DR_909RIDE) {
            mul = drum == DR_TAMB ? 3.1f : drum == DR_909HAT ? 1.35f : 2.3f;
            sq = 0.75f - snap * 0.4f; sn = 0.25f + snap * 0.4f; gain = 2.2f; gp = 110.0f + tone * 24.0f; kq = 0.8f;
            if (drum == DR_TAMB) d->fl |= DF_JINGLE; else d->qn = 32.0f;
            if (drum == DR_909RIDE) { d->np = 1u; d->a[0] = 0.0f; d->b[0] = tone * 0.25f; base = 80.0f; }   /* (its bell) 830 Hz */
        } else if (drum == DR_COWBELL) { d->ns = 2u; base = 73.0f; sq = 3.0f; sn = 0.0f; gp = 90.0f + tone * 20.0f; kq = 0.9f; }
        inc = inc_of(base + up);
        mul = mul * (1.0f / 44100.0f) * (1.0f + up * 0.0578f);
        if (mul < 0.0f) mul = 0.0f;
        for (k = 0; k < d->ns; k++) d->st[k] = d->ns == 2u ? inc * (k ? 1.48f : 1.0f) : HAT_HZ[k] * mul;
        d->sm = sq * (1.0f / 6.0f); d->sz = sn;
        if (d->ns == 2u) { d->ba = 1.05f; d->bp = 0.9f; } else d->ha = gain;
        break;
    }
    }
    d->qi = d->qn > 0.0f ? 1.0f / d->qn : 0.0f;
    inc = inc_of(base + up);
    d->inc[0] = inc;
    for (k = 1u; k < 4u; k++) d->inc[k] *= inc;
    if (!d->ns) {
        if (!d->fm) { for (k = 0; k < 4u; k++) { d->a[k] *= all; d->b[k] *= all; } d->bp *= all; d->rp *= all; }
        else d->a[0] = all;
    }
    {
        float g = lerp_tab(OSS_G, 143u, gp);
        d->g0 = kq; d->g1 = 1.0f / (1.0f + g * (g + kq)); d->g2 = g * d->g1; d->g3 = g * d->g2;
    }
}

#define DR_NOISE() (z ^= z << 13, z ^= z >> 17, z ^= z << 5, (float)(int32_t)z * (1.0f / 2147483648.0f))
#define DR_SVF(x) do { float v3 = (x) - s2; bp = d->g1 * s1 + d->g2 * v3; lo = s2 + d->g2 * s1 + d->g3 * v3; \
                       s1 = 2.0f * bp - s1; s2 = 2.0f * lo - s2; } while (0)
RAMCODE static __attribute__((noinline)) void drum_run(voice_t *v, const dp_t *d, uint32_t n, float *bus, float level, float det)
{
    uint32_t i, k, z = v->noise, np = d->np, ns = d->ns, fl = d->fl;
    float ae = v->aenv, pe = v->penv, ne = v->nenv, s1 = v->f[0], s2 = v->f[1], ck = v->clock, y = 0.0f;
    for (i = 0; i < n; i++) {
        float x = DR_NOISE(), f = det * (1.0f + d->pp * pe + d->pb * ne), ea = ae, p2 = pe * pe, p, s, bp, lo;
        y = x * d->rp * p2;
        for (k = 0; k < np; k++) {
            p = v->ph[k] + d->inc[k] * f;
            if (p >= 1.0f) p -= (float)(int32_t)p;
            v->ph[k] = p;
            s = sine_i(p);
            if (d->drive > 0.0f) s = softclip(s * d->drive);
            y += s * (ae * d->a[k] + (k >= d->sq ? ne * ne : ne) * d->b[k]);
        }
        if (fl & DF_FILT) {
            if (ns) {                                   /* (a hat: squares and noise in the noise's place) */
                x *= d->sz;
                for (k = 0; k < ns; k++) {
                    p = v->ph[2u + k] + d->st[k] * det;
                    if (p >= 1.0f) p -= 1.0f;
                    v->ph[2u + k] = p;
                    x += p < 0.5f ? d->sm : -d->sm;
                }
            }
            DR_SVF(x);
            if (fl & DF_CLAP) {                         /* (three bursts, 10 ms apart: each from 1 down) */
                if (ck < 1323.0f) { ea = v->fb2 = v->fb2 <= 0.0f ? 1.0f : v->fb2 - 1.0f / 441.0f; ae = 0.8f; }
            } else if (fl & DF_JINGLE) {                /* (a tambourine's: three shakes) */
                if (ck < 1764.0f) { p = ck * (1.0f / 588.0f); ea *= 1.0f - 0.45f * (p - (float)(int32_t)p); }
            } else if (ck * d->att < 1.0f && d->att > 0.0f) ea *= ck * d->att;
            y += bp * (d->bn * ne + d->bp * p2 + d->ba * ea) + (x - lo) * d->ha * ea + lo * d->lp * pe;
        }
        if (d->qn > 0.0f) y = (float)(int32_t)(y * d->qn) * d->qi;
        ae -= ae * d->ca; pe -= pe * d->cp;
        if (ck >= d->hold) ne -= ne * d->cn;
        ck += 1.0f;
        y *= level;
        bus[i] += y;
    }
    v->noise = z; v->aenv = ae; v->penv = pe; v->nenv = ne; v->f[0] = s1; v->f[1] = s2; v->clock = ck; v->last_y = y;
}
static __attribute__((noinline)) void drum_fm(voice_t *v, const dp_t *d, uint32_t n, float *bus, float level, float det)
{
    uint32_t i, k, z = v->noise, np = d->fl & DF_METAL ? 3u : 2u;
    float ae = v->aenv, pe = v->penv, ne = v->nenv, s1 = v->f[0], s2 = v->f[1], bp, lo, y = 0.0f;
    for (i = 0; i < n; i++) {
        float f = det * (1.0f + d->pp * pe), m, q0;
        for (k = 0; k < np; k++) {
            v->ph[k] += d->inc[k] * (np == 2u ? f : det);
            if (v->ph[k] >= 1.0f) v->ph[k] -= (float)(int32_t)v->ph[k];
        }
        if (np == 2u) y = sine(v->ph[0] + sine(v->ph[1]) * d->b[1] * ne) * ae;
        else {
            float nz = DR_NOISE();
            m = sine(v->ph[1] + v->fb1 * d->b[1]); v->fb1 = m;
            q0 = sine(v->ph[2] + m * d->b[2]);
            DR_SVF(nz);
            y = sine(v->ph[0] + q0 * (1.0f + d->pp * pe)) * ae + bp * d->bn * ne;
        }
        ae -= ae * d->ca; pe -= pe * d->cp; ne -= ne * d->cn;
        y *= d->a[0] * level;
        bus[i] += y;
    }
    v->noise = z; v->aenv = ae; v->penv = pe; v->nenv = ne; v->f[0] = s1; v->f[1] = s2; v->last_y = y;
}
static uint32_t kit_cut(const uint8_t *q, uint32_t pc)  /* which hit cuts which: PLAIN the same drum; a KIT the same note, and its two hats */
{
    return !q[D_KIT] ? KIT_DRUM[pc] : pc == 10u ? 6u : pc;
}
static void run_drums(uint32_t vi, uint32_t n, const uint8_t *q, float *bus)
{
    voice_t *v = &VO[vi];
    dp_t *d = &DP[vi];
    uint32_t k0 = ((const uint32_t *)(const void *)q)[4], k1 = q[20] | (uint32_t)q[21] << 8 | (uint32_t)q[22] << 16 | (uint32_t)q[S_TUNE] << 24, k2 = v->note + 1u;
    float level, det = 1.0f + v->pofs * 0.0578f;        /* (TAPE's wow: a little of a semitone) */
    if (v->fresh) {
        uint32_t k;
        v->fresh = 0;
        v->astage = 1u; v->aenv = 1.0f; v->penv = 1.0f; v->nenv = 1.0f; v->clock = 0.0f; v->choke = 0;
        for (k = 0; k < 8u; k++) v->ph[k] = 0.0f;
        v->f[0] = v->f[1] = v->f[2] = v->f[3] = 0.0f;
        v->fb1 = v->fb2 = 0.0f;
    }
    if (!v->astage) return;
    if (d->k0 != k0 || d->k1 != k1 || d->k2 != k2) { d->k0 = k0; d->k1 = k1; d->k2 = k2; drum_set(v, q, d); }
    level = level_of(v, q) * d->vol;
    if (d->fm) drum_fm(v, d, n, bus, level, det); else FAR(drum_run)(v, d, n, bus, level, det);
    v->loud = v->aenv;
    if (v->aenv < 0.001f && (!(d->fl & DF_NTAIL) || v->nenv < 0.001f) && (!(d->fl & DF_CLAP) || v->clock >= 1323.0f)
        && v->clock >= d->hold) { v->astage = 0; v->last_y = 0.0f; }   /* (60 dB down: done) */
    if (!(v->f[0] < 50.0f && v->f[0] > -50.0f) || !(v->f[1] < 50.0f && v->f[1] > -50.0f)) v->f[0] = v->f[1] = 0.0f;
    if (!(v->fb1 < 2.0f && v->fb1 > -2.0f)) v->fb1 = 0.0f;
}
