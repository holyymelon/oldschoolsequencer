/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's modulation: 8 modulators and 64 routes.
 *
 *   LFO        a wave (sine, triangle, saw up, saw down, square), in time with the tempo (1/16 to 16 bars) or free
 *   S&H        a new random value every 1/16 to 16 bars; LOCK keeps them, so a loop of LENGTH values comes back
 *   ENV        an envelope (attack, decay), started by a track's notes
 *   STEP       its own 16 values, one every 1/16 to 16 bars
 *   CHAOS      a logistic map: a line that never repeats
 *   VELOCITY   the velocity of a track's last note
 *   MIDI CC    a controller from MIDI in
 *   PRESSURE   how hard a held key is pressed
 *   BOUNCE     a ball dropped by a track's hit or every so many bars: falls, bounces lower and quicker, settles
 *   LORENZ     the Lorenz attractor's flow: smooth, swirling, never repeating
 *   DRUNK      a random walk: a small step up or down each time, turned back at its edges
 *   SPRING     a spring kicked by a track's notes: overshoots, wobbles back to rest
 *   FOLLOW     a track's notes: their pitch around middle C, how busy it is, or its gate
 *   LOUDNESS   how loud a track's sound is now: an envelope follower
 *   PHRASE     a ramp over 1-64 bars, from the top each time: up, down, up and down, easing in
 *   MATH       two modulators, A and B: their SUM, DIFFERENCE, MIN, MAX; A QUANTIZED in steps or LAGGED
 *
 * Every block (16 frames) the modulators move and every route adds amount x source (x VIA, if it has one) to its
 * destination's offset; the sequencer and the voice read a knob as set plus its offset, clamped (oss.h lists the
 * destinations). Nothing as set is ever changed. The main loop edits routes while the audio interrupt reads them: a
 * route is filled before its source is set, and freed by clearing its source, so a half-done edit is never read. */
#include <stddef.h>
#include "oss.h"

static const char *const SHAPE_NAME[5] = {"SINE", "TRIANGLE", "SAW UP", "SAW DOWN", "SQUARE"};
static const uint16_t SYNC_STEPS[16] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256};
static const char *const SYNC_NAME[16] = {
    "1/16", "1/8", "3/16", "1/4", "3/8", "1/2", "3/4", "1 BAR",
    "1.5 BARS", "2 BARS", "3 BARS", "4 BARS", "6 BARS", "8 BARS", "12 BARS", "16 BARS",
};

#define KP(...) ((const knob_info_t[]){__VA_ARGS__})
#ifdef RECESS
#define TRK_NAME "LANE"
#else
#define TRK_NAME "TRACK"
#endif
static const char *const AXIS_NAME[3] = {"X", "Y", "Z"};
static const char *const WHAT_NAME[3] = {"PITCH", "DENSITY", "GATE"};
static const char *const PSHAPE_NAME[4] = {"RAMP UP", "RAMP DOWN", "UP AND DOWN", "EASE IN"};
static const char *const OP_NAME[6] = {"SUM", "DIFFERENCE", "MIN", "MAX", "QUANTIZE", "LAG"};
enum { OP_SUM, OP_DIFF, OP_MIN, OP_MAX, OP_QUANT, OP_LAG };
static const char *const HBEAT_NAME[4] = {"HALF A BEAT", "A BEAT", "2 BEATS", "A BAR"};
static const char *const ORBOUT_NAME[4] = {"X", "Y", "DISTANCE", "ANGLE"};
static const char *const AGAIN_NAME[7] = {"NEVER", "1 BAR", "2 BARS", "4 BARS", "8 BARS", "16 BARS", "32 BARS"};
static const char *const PENOUT_NAME[4] = {"TIP X", "TIP Y", "UPPER", "LOWER"};
static const char *const SCRATCH_NAME[7] = {"BABY", "CHIRP", "TRANSFORMER", "FLARE", "SCRIBBLE", "TEAR", "MIX"};
static const char *const SRATE_NAME[5] = {"1/16", "1/8", "1/4", "1/2", "1 BAR"};
const mod_info_t MOD_INFO[M_NTYPES] = {
    {"OFF", TX("NOTHING YET: ALGO CHOOSES WHAT IT IS"), 0, KP(KNOB(0, 0, 0, 0, 0, 0, 0))},
    {"LFO", TX("A WAVE, IN TIME WITH THE TEMPO (SYNC ON) OR FREE"), 4,
     KP(KNOB("SHAPE", 0, 4, 0, F_SHAPE, 0, 0), KNOB("RATE", 0, 127, 72, F_RATE, 0, 0), KNOB("PHASE", 0, 99, 0, F_PCT, 0, 0), KNOB("SYNC", 0, 1, 1, F_ONOFF, 0, 0))},
    {"S&H", TX("A NEW RANDOM VALUE EACH TIME; LOCK KEEPS THEM, SO A LOOP OF LENGTH VALUES COMES BACK"), 4,
     KP(KNOB("RATE", 0, 15, 3, F_STEPS, 0, 0), KNOB("SMOOTH", 0, 100, 0, F_PCT, 0, 0), KNOB("LOCK", 0, 100, 0, F_PCT, 0, 0), KNOB("LENGTH", 1, 16, 8, F_NUM, 0, 0))},
    {"ENV", "AN ENVELOPE, STARTED BY A " TRK_NAME "'S NOTES", 3,
     KP(KNOB(TRK_NAME, 0, NHIT - 1, 0, F_TRACK, 0, 0), KNOB("ATTACK", 0, 127, 0, F_MS, 0, 0), KNOB("DECAY", 0, 127, 70, F_MS, 0, 0))},
    {"STEP", TX("ITS OWN 16 VALUES, ONE EACH TIME (SEL: SET THEM)"), 3,
     KP(KNOB("RATE", 0, 15, 0, F_STEPS, 0, 0), KNOB("LENGTH", 1, 16, 8, F_NUM, 0, 0), KNOB("SMOOTH", 0, 100, 0, F_PCT, 0, 0))},
    {"CHAOS", TX("A RESTLESS LINE THAT NEVER REPEATS"), 3,
     KP(KNOB("RATE", 0, 127, 70, F_HZ, 0, 0), KNOB("CHAOS", 0, 100, 80, F_PCT, 0, 0), KNOB("SMOOTH", 0, 100, 50, F_PCT, 0, 0))},
    {"VELOCITY", "THE VELOCITY OF A " TRK_NAME "'S LAST NOTE", 2,
     KP(KNOB(TRK_NAME, 0, NHIT - 1, 0, F_TRACK, 0, 0), KNOB("SMOOTH", 0, 100, 20, F_PCT, 0, 0))},
    {"MIDI CC", TX("A CONTROLLER FROM MIDI IN (THE MOD WHEEL IS 1)"), 2,
     KP(KNOB("NUMBER", 0, 127, 1, F_NUM, 0, 0), KNOB("SMOOTH", 0, 100, 30, F_PCT, 0, 0))},
    {"PRESSURE", TX("HOW HARD YOU PRESS A KEY YOU HOLD (THE KEYS THAT SENSE IT)"), 1,
     KP(KNOB("SMOOTH", 0, 100, 30, F_PCT, 0, 0))},
    {"BOUNCE", "A BALL DROPPED BY A " TRK_NAME "'S HIT (HARDER: HIGHER) OR EVERY SO MANY BARS: IT BOUNCES LOWER AND QUICKER", 3,
     KP(KNOB("DROP", 0, NHIT + 3, NHIT, F_DROP, 0, 0), KNOB("GRAVITY", 0, 100, 40, F_PCT, 0, 0), KNOB("ELASTIC", 0, 95, 60, F_PCT, 0, 0))},
    {"LORENZ", TX("THE LORENZ ATTRACTOR: A SMOOTH SWIRLING LINE THAT NEVER REPEATS. CHAOS LOW: IT SETTLES"), 3,
     KP(KNOB("RATE", 0, 127, 60, F_HZ, 0, 0), KNOB("AXIS", 0, 2, 0, F_LIST, 0, AXIS_NAME), KNOB("CHAOS", 0, 100, 50, F_PCT, 0, 0))},
    {"DRUNK", TX("A RANDOM WALK: A STEP UP OR DOWN EACH TIME, TURNED BACK AT ITS EDGES"), 3,
     KP(KNOB("RATE", 0, 15, 1, F_STEPS, 0, 0), KNOB("STEP", 1, 100, 15, F_PCT, 0, 0), KNOB("SMOOTH", 0, 100, 40, F_PCT, 0, 0))},
    {"SPRING", "A SPRING KICKED BY A " TRK_NAME "'S NOTES (HARDER: FURTHER): IT OVERSHOOTS AND WOBBLES BACK", 3,
     KP(KNOB(TRK_NAME, 0, NHIT - 1, 0, F_TRACK, 0, 0), KNOB("STIFFNESS", 0, 100, 40, F_PCT, 0, 0), KNOB("DAMPING", 0, 100, 25, F_PCT, 0, 0))},
    {"FOLLOW", "A " TRK_NAME "'S NOTES: PITCH (C4 THE MIDDLE, TWO OCTAVES EACH WAY), DENSITY (HOW BUSY), GATE (A NOTE ON)", 3,
     KP(KNOB(TRK_NAME, 0, NHIT - 1, 0, F_TRACK, 0, 0), KNOB("WHAT", 0, 2, 0, F_LIST, 0, WHAT_NAME), KNOB("SMOOTH", 0, 100, 20, F_PCT, 0, 0))},
    {"LOUDNESS", "HOW LOUD A " TRK_NAME "'S SOUND IS NOW: ITS NOTES PUMP WHATEVER IT GOES TO", 3,
     KP(KNOB(TRK_NAME, 0, NHIT - 1, 0, F_TRACK, 0, 0), KNOB("ATTACK", 0, 127, 10, F_MS, 0, 0), KNOB("RELEASE", 0, 127, 60, F_MS, 0, 0))},
    {"PHRASE", TX("A RAMP OVER SO MANY BARS, FROM THE TOP EACH TIME: A BUILD, A SLOW SWEEP ACROSS A SECTION"), 2,
     KP(KNOB("BARS", 1, 64, 8, F_BARS, 0, 0), KNOB("SHAPE", 0, 3, 0, F_LIST, 0, PSHAPE_NAME))},
    {"MATH", TX("TWO MODULATORS: THEIR SUM, DIFFERENCE, MIN OR MAX; OR A ALONE, IN AMOUNT'S STEPS OR LAGGING"), 4,
     KP(KNOB("A", 0, NMOD - 1, 0, F_MOD, 0, 0), KNOB("B", 0, NMOD, 0, F_MODN, 0, 0), KNOB("DO", 0, 5, 0, F_LIST, 0, OP_NAME), KNOB("AMOUNT", 0, 100, 30, F_PCT, 0, 0))},
    {"BREATH", TX("BREATHING: IN (INHALE OF THE BREATH), A HOLD, OUT SLOWER, A HOLD; SECONDS A BREATH, NOW AND THEN A DEEP SIGH"), 4,
     KP(KNOB("SECONDS", 2, 20, 5, F_NUM, 0, 0), KNOB("INHALE", 20, 80, 40, F_PCT, 0, 0), KNOB("HOLD", 0, 40, 10, F_PCT, 0, 0), KNOB("SIGHS", 0, 100, 15, F_PCT, 0, 0))},
    {"HEART", TX("A HEARTBEAT IN TIME: LUB-DUB, EACH BEAT OR SO; EXCITED: THE DUB SOONER AND HARDER; SKIPS: NOW AND THEN ONE MISSED"), 4,
     KP(KNOB("BEATS", 0, 3, 1, F_LIST, 0, HBEAT_NAME), KNOB("EXCITED", 0, 100, 30, F_PCT, 0, 0), KNOB("DECAY", 0, 100, 50, F_PCT, 0, 0), KNOB("SKIPS", 0, 100, 0, F_PCT, 0, 0))},
    {"ORBIT", TX("TWO MOONS CIRCLING, THE SECOND RATIO TIMES QUICKER (NEVER QUITE A WHOLE NUMBER) AND SIZE SMALLER: X, Y, HOW FAR "
              "OUT, OR THE ANGLE. TWO ORBITS ON X AND Y: A PAIR"), 4,
     KP(KNOB("RATE", 0, 127, 50, F_HZ, 0, 0), KNOB("RATIO", 1, 16, 5, F_NUM, 0, 0), KNOB("SIZE", 0, 100, 40, F_PCT, 0, 0), KNOB("OUTPUT", 0, 3, 0, F_LIST, 0, ORBOUT_NAME))},
    {"PENDULUM", TX("A DOUBLE PENDULUM: LIFTED LOW IT SWINGS CALMLY, HIGH IT TUMBLES IN CHAOS; DAMPING SETTLES IT; LIFTED AGAIN EVERY SO "
                 "MANY BARS. ITS TIP, OR EITHER ARM'S ANGLE"), 5,
     KP(KNOB("RATE", 0, 100, 50, F_PCT, 0, 0), KNOB("LIFT", 10, 180, 120, F_NUM, 0, 0), KNOB("DAMPING", 0, 100, 20, F_PCT, 0, 0), KNOB("AGAIN", 0, 6, 3, F_LIST, 0, AGAIN_NAME),
        KNOB("OUTPUT", 0, 3, 0, F_LIST, 0, PENOUT_NAME))},
    {"SCRATCH", TX("A RECORD SCRATCHED BACK AND FORTH, IN TIME: BABY, CHIRP, TRANSFORMER (THE FADER CUTTING), FLARE, SCRIBBLE, TEAR, "
                "OR A MIX; EACH RATE LONG"), 3,
     KP(KNOB("PATTERN", 0, 6, 0, F_LIST, 0, SCRATCH_NAME), KNOB("RATE", 0, 4, 2, F_LIST, 0, SRATE_NAME), KNOB("DEPTH", 0, 100, 100, F_PCT, 0, 0))},
};

modl_t mods[NMOD];
route_t routes[NROUTE];
volatile int16_t mod_out[NMOD];
volatile uint8_t cc_val[128];
volatile uint8_t key_pressure;

/* the offsets the routes add, in each knob's own units (render writes, everyone reads) */
static int16_t off_slot[NSEQ][NSLOT][DP_N], off_track[NSEQ][3], off_glob[2], off_voice[NSEQ][NS], off_mod[NMOD][8];   /* (8-15: the lanes) */
static uint16_t last_dest[NROUTE];

/* rates and times, from the knob (0-127): free waves 0.02 to 20 Hz, times 1 ms to 8 s, both on a curve */
/* (in flash: 0.02 Hz as a step a sample, x 1.0558982 each, to 20 Hz; 1 ms in samples, x 1.0733293 each, to 8 s; as
 * float32 makes them one by one) */
static const float hz_inc[128] = {
    4.5351473e-07f, 4.78865388e-07f, 5.05633125e-07f, 5.33897094e-07f, 5.63740969e-07f, 5.95253084e-07f, 6.28526664e-07f,
    6.6366016e-07f, 7.00757539e-07f, 7.39928623e-07f, 7.81289316e-07f, 8.24962001e-07f, 8.71075883e-07f, 9.19767444e-07f,
    9.71180725e-07f, 1.02546801e-06f, 1.08278982e-06f, 1.14331579e-06f, 1.20722507e-06f, 1.27470673e-06f, 1.34596053e-06f,
    1.42119734e-06f, 1.50063966e-06f, 1.58452269e-06f, 1.67309463e-06f, 1.76661763e-06f, 1.8653684e-06f, 1.96963902e-06f,
    2.07973835e-06f, 2.19599201e-06f, 2.31874401e-06f, 2.44835769e-06f, 2.58521641e-06f, 2.72972534e-06f, 2.88231195e-06f,
    3.04342802e-06f, 3.21355014e-06f, 3.39318171e-06f, 3.58285433e-06f, 3.78312939e-06f, 3.99459941e-06f, 4.21789036e-06f,
    4.45366277e-06f, 4.70261466e-06f, 4.96548228e-06f, 5.24304369e-06f, 5.53612017e-06f, 5.84557938e-06f, 6.17233673e-06f,
    6.517359e-06f, 6.88166756e-06f, 7.26634016e-06f, 7.67251549e-06f, 8.101395e-06f, 8.55424787e-06f, 9.03241471e-06f,
    9.53731069e-06f, 1.00704292e-05f, 1.06333482e-05f, 1.1227733e-05f, 1.18553426e-05f, 1.2518035e-05f, 1.32177702e-05f,
    1.395662e-05f, 1.473677e-05f, 1.55605285e-05f, 1.64303347e-05f, 1.73487606e-05f, 1.83185257e-05f, 1.93424985e-05f,
    2.04237094e-05f, 2.15653581e-05f, 2.27708224e-05f, 2.40436693e-05f, 2.5387666e-05f, 2.68067906e-05f, 2.83052414e-05f,
    2.98874529e-05f, 3.15581092e-05f, 3.33221506e-05f, 3.51847993e-05f, 3.71515671e-05f, 3.92282709e-05f, 4.1421059e-05f,
    4.37364215e-05f, 4.61812087e-05f, 4.8762653e-05f, 5.14883977e-05f, 5.43665046e-05f, 5.74054939e-05f, 6.06143585e-05f,
    6.40025901e-05f, 6.75802221e-05f, 7.13578338e-05f, 7.53466084e-05f, 7.95583474e-05f, 8.40055145e-05f, 8.8701272e-05f,
    9.36595097e-05f, 9.88949032e-05f, 0.00010442295f, 0.000110260007f, 0.00011642334f, 0.000122931189f, 0.000129802822f,
    0.000137058567f, 0.000144719888f, 0.000152809473f, 0.000161351243f, 0.000170370491f, 0.00017989389f, 0.000189949627f,
    0.000200567461f, 0.000211778824f, 0.00022361688f, 0.000236116655f, 0.000249315141f, 0.000263251393f, 0.000277966668f,
    0.000293504505f, 0.000309910887f, 0.000327234331f, 0.000345526147f, 0.000364840438f, 0.000385234365f, 0.00040676826f,
    0.000429505861f, 0.000453514454f
};
static const float ms_len[128] = {
    44.0999985f, 47.3338203f, 50.8047791f, 54.5302582f, 58.5289268f, 62.8208122f, 67.4274216f, 72.3718262f, 77.6788025f,
    83.374939f, 89.4887695f, 96.0509186f, 103.094269f, 110.654106f, 118.768295f, 127.477493f, 136.825333f, 146.858643f,
    157.627686f, 169.186417f, 181.592743f, 194.908813f, 209.20134f, 224.541931f, 241.007446f, 258.680359f, 277.649231f,
    298.009064f, 319.861877f, 343.317139f, 368.49234f, 395.513641f, 424.516388f, 455.645905f, 489.058105f, 524.92041f,
    563.412476f, 604.727112f, 649.07135f, 696.667297f, 747.753418f, 802.585693f, 861.438782f, 924.607483f, 992.408325f,
    1065.18091f, 1143.28992f, 1227.12659f, 1317.11096f, 1413.69385f, 1517.35901f, 1628.62598f, 1748.052f, 1876.23547f,
    2013.8186f, 2161.49048f, 2319.99121f, 2490.1145f, 2672.71289f, 2868.70117f, 3079.06104f, 3304.84644f, 3547.18872f,
    3807.30176f, 4086.48853f, 4386.14795f, 4707.78125f, 5052.99951f, 5423.53271f, 5821.23682f, 6248.104f, 6706.27344f,
    7198.04004f, 7725.86768f, 8292.40039f, 8900.47656f, 9553.14258f, 10253.668f, 11005.5625f, 11812.5928f, 12678.8027f,
    13608.5312f, 14606.4355f, 15677.5156f, 16827.1367f, 18061.0586f, 19385.4648f, 20806.9883f, 22332.75f, 23970.3965f,
    25728.1289f, 27614.7559f, 29639.7266f, 31813.1875f, 34146.0273f, 36649.9336f, 39337.4492f, 42222.0391f, 45318.1523f,
    48641.3008f, 52208.1328f, 56036.5195f, 60145.6406f, 64556.082f, 69289.9375f, 74370.9219f, 79824.4922f, 85677.9688f,
    91960.6797f, 98704.0938f, 105942.0f, 113710.656f, 122048.984f, 130998.758f, 140604.812f, 150915.266f, 161981.781f,
    173859.797f, 186608.812f, 200292.719f, 214980.047f, 230744.391f, 247664.719f, 265825.812f, 285318.656f, 306240.875f,
    328697.312f, 352800.469f
};
static float m_a[NMOD], m_b[NMOD], m_c[NMOD];           /* (BOUNCE, LORENZ, DRUNK, SPRING, FOLLOW: their own state) */

uint32_t mod_bipolar(uint32_t type)
{
    return type == M_LFO || type == M_SH || type == M_STEP || type == M_CHAOS || type == M_LORENZ || type == M_DRUNK
        || type == M_SPRING || type == M_MATH || type == M_ORBIT || type == M_PENDULUM || type == M_SCRATCH;
}
uint32_t mod_bip(uint32_t m) { return mod_bipolar(mods[m % NMOD].type) || (mods[m % NMOD].type == M_FOLLOW && !mods[m % NMOD].p[1]); }

int32_t mod_get(uint32_t m, uint32_t i)
{
    const mod_info_t *mi = &MOD_INFO[mods[m % NMOD].type < M_NTYPES ? mods[m % NMOD].type : 0];
    int32_t v;
    if (i >= mi->np) return 0;
    v = mi->p[i].lo + (int32_t)mods[m % NMOD].p[i];
    return v > KI_HI(&mi->p[i]) ? KI_HI(&mi->p[i]) : v;
}

void mod_set(uint32_t m, uint32_t i, int32_t v)
{
    const mod_info_t *mi = &MOD_INFO[mods[m % NMOD].type < M_NTYPES ? mods[m % NMOD].type : 0];
    if (i >= mi->np) return;
    if (v < mi->p[i].lo) v = mi->p[i].lo;
    if (v > KI_HI(&mi->p[i])) v = KI_HI(&mi->p[i]);
    mods[m % NMOD].p[i] = (uint8_t)(v - mi->p[i].lo);
}

static const int8_t STEP_DEF[16] = {100, -50, 50, -100, 75, 0, -75, 25, 100, -25, 50, -50, 0, 75, -100, 25};

void mod_type(uint32_t m, uint32_t type)
{
    modl_t *md = &mods[m % NMOD];
    const mod_info_t *mi = &MOD_INFO[type < M_NTYPES ? type : 0];
    uint32_t i;
    md->type = 0;                                       /* plays as nothing while it changes */
    for (i = 0; i < 8u; i++) md->p[i] = i < mi->np ? mi->p[i].dof : 0u;
    for (i = 0; i < 16u; i++) md->val[i] = STEP_DEF[i];
    m_a[m % NMOD] = m_b[m % NMOD] = m_c[m % NMOD] = 0.0f;
    md->type = (uint8_t)(type < M_NTYPES ? type : 0);
}

const char *mod_name(uint32_t m, char *b)
{
    char *p = b;
    const char *n = MOD_INFO[mods[m % NMOD].type < M_NTYPES ? mods[m % NMOD].type : 0].name;
    *p++ = (char)('1' + m % NMOD);
    *p++ = ' ';
    while (*n) *p++ = *n++;
    *p = 0;
    return b;
}

static char *put_u(char *b, uint32_t v)
{
    char t[10];
    uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *b++ = t[--n];
    *b = 0;
    return b;
}
static char *put_s(char *b, const char *s) { while (*s) *b++ = *s++; *b = 0; return b; }

static void fmt_hz(char *b, uint32_t r)                 /* "0.05 HZ", "2.5 HZ", "12 HZ" */
{
    uint32_t c = (uint32_t)(hz_inc[r & 127u] * 4410000.0f + 0.5f);   /* hundredths of a hertz */
    if (c < 100u) { b = put_s(b, "0."); if (c < 10u) b = put_s(b, "0"); b = put_u(b, c); }
    else if (c < 1000u) { b = put_u(b, c / 100u); b = put_s(b, "."); b = put_u(b, c / 10u % 10u); }
    else b = put_u(b, (c + 50u) / 100u);
    put_s(b, " HZ");
}

static void fmt_ms(char *b, uint32_t r)                 /* "5 MS", "250 MS", "1.2 S" */
{
    uint32_t ms = (uint32_t)(ms_len[r & 127u] * (1.0f / 44.1f) + 0.5f);
    if (ms < 1000u) { b = put_u(b, ms); put_s(b, " MS"); }
    else { b = put_u(b, ms / 1000u); b = put_s(b, "."); b = put_u(b, ms / 100u % 10u); put_s(b, " S"); }
}

const char *mod_fmt(uint32_t m, uint32_t i, char *b)
{
    const mod_info_t *mi = &MOD_INFO[mods[m % NMOD].type < M_NTYPES ? mods[m % NMOD].type : 0];
    int32_t v = mod_get(m, i);
    b[0] = 0;
    if (i >= mi->np) return b;
    switch (KI_FMT(&mi->p[i])) {
    case F_SHAPE: put_s(b, SHAPE_NAME[(uint32_t)v % 5u]); break;
    case F_STEPS: put_s(b, SYNC_NAME[(uint32_t)v & 15u]); break;
    case F_RATE: if (mod_get(m, 3)) put_s(b, SYNC_NAME[((uint32_t)v >> 3) & 15u]); else fmt_hz(b, (uint32_t)v); break;
    case F_HZ: fmt_hz(b, (uint32_t)v); break;
    case F_MS: fmt_ms(b, (uint32_t)v); break;
    case F_TRACK: put_u(b, (uint32_t)v + 1u); break;
    case F_DROP:                                        /* a track's hits, then EVERY 1, 2, 4, 8 BARS */
        if ((uint32_t)v < NHIT) put_u(put_s(b, TRK_NAME " "), (uint32_t)v + 1u);
        else { uint32_t n = 1u << ((uint32_t)v - NHIT); put_s(put_u(b, n), n > 1u ? " BARS" : " BAR"); }
        break;
    case F_MOD: mod_name((uint32_t)v, b); break;
    case F_MODN: if (v) mod_name((uint32_t)v - 1u, b); else put_s(b, "NONE"); break;
    case F_BARS: put_s(put_u(b, (uint32_t)v), v > 1 ? " BARS" : " BAR"); break;
    case F_LIST: put_s(b, mi->p[i].list ? mi->p[i].list[v - mi->p[i].lo] : ""); break;
    case F_ONOFF: put_s(b, v ? "ON" : "OFF"); break;
    case F_PCT: put_s(put_u(b, (uint32_t)v), "%"); break;
    default: put_u(b, (uint32_t)(v < 0 ? 0 : v)); break;
    }
    return b;
}

static uint32_t m_type_rate(uint32_t type) { return type == M_SCRATCH ? 1u : 0u; }   /* (the knob mod_rate shows) */
const char *mod_rate(uint32_t m, char *b)
{
    b[0] = 0;
    switch (mods[m % NMOD].type) {
    case M_LFO: return mod_fmt(m, 1, b);
    case M_SH: case M_STEP: return mod_fmt(m, 0, b);
    case M_CHAOS: return mod_fmt(m, 0, b);
    case M_ENV: case M_VELO: case M_SPRING: case M_FOLLOW: case M_LOUD: put_u(put_s(b, TRK_NAME " "), (uint32_t)mod_get(m, 0) + 1u); return b;
    case M_BOUNCE: case M_LORENZ: return mod_fmt(m, 0, b);
    case M_DRUNK: return mod_fmt(m, 0, b);
    case M_PHRASE: return mod_fmt(m, 0, b);
    case M_HEART: case M_ORBIT: case M_SCRATCH: return mod_fmt(m, m_type_rate(mods[m % NMOD].type), b);
    case M_BREATH: put_s(put_u(b, (uint32_t)mod_get(m, 0)), " S"); return b;
    case M_CC: put_s(b, "CC "); put_u(b + 3, (uint32_t)mod_get(m, 0)); return b;
    default: return b;
    }
}

/* ---- where a destination is, and how far it goes ---- */
uint32_t slot_index(uint32_t kind, uint32_t i) { return kind == KIND_RH ? i : kind == KIND_PI ? NRH + i : NRH + NPI + i; }
uint16_t dest_slot(uint32_t t, uint32_t si, uint32_t p)
{
#ifdef RECESS
    if (t < NTRACK) return 0;                           /* (the machine's own stacks never play) */
#endif
    return (uint16_t)(0x1000u | DS_TBITS(t) << 8 | (si & 15u) << 4 | (p & 15u));
}
static void dfields(uint32_t d, uint32_t *a, uint32_t *b, uint32_t *c)   /* a destination's fields, by its kind */
{
    *a = (d >> 8) & 15u; *b = (d >> 4) & 15u; *c = d & 15u;
    if (d >> 12 == 1u) *a = DS_T(d);
    else if (d >> 12 == 2u) { *a = (d >> 9) & 7u; *b = (d >> 4) & 31u; }   /* (t << 4: RECESS's 17th too) */
}

static const slot_t *slot_at(uint32_t t, uint32_t si, uint32_t *kind, uint32_t *idx)
{
    *kind = si < NRH ? KIND_RH : si < NRH + NPI ? KIND_PI : KIND_FX;
    *idx = si < NRH ? si : si < NRH + NPI ? si - NRH : si - NRH - NPI;
    return slot_of(t, *kind, *idx);
}

static int16_t *off_of(uint32_t d)
{
    uint32_t a, b, c;
    dfields(d, &a, &b, &c);
    switch (d >> 12) {
    case 1: return a < NSEQ && b < NSLOT && c < DP_N ? &off_slot[a][b][c] : 0;
    case 2: return b < NSEQ && c < 3u && a == 0 ? &off_track[b][c] : 0;
    case 3: return (d & 0xFFFu) < 2u ? &off_glob[d & 0xFFFu] : 0;
    case 4: return (d & 0xFFFu) >> 6 < NSEQ ? &off_voice[(d >> 6) & 63u][d & 63u] : 0;
    case 5: return a == 0 && b < NMOD && c < 8u ? &off_mod[b][c] : 0;
    default: return 0;
    }
}

int dest_range(uint32_t d, int32_t *lo, int32_t *hi)
{
    uint32_t a, b, c;
    dfields(d, &a, &b, &c);
    if (!off_of(d)) return 0;
    switch (d >> 12) {
    case 1: {
        uint32_t kind, idx;
        const slot_t *s = slot_at(a, b, &kind, &idx);
        if (!s->type) return 0;
        if (c < 8u) {
            const mod_info_t *mi = slot_info(kind, s->type);
            if (c >= mi->np) return 0;
            *lo = mi->p[c].lo; *hi = KI_HI(&mi->p[c]);
            return 1;
        }
        if (c == DP_LINK || c == DP_AMOUNT) {
            if (kind == KIND_FX || idx == 0u) return 0;
            *lo = 0; *hi = c == DP_AMOUNT ? 100 : kind == KIND_RH ? (int32_t)L_RN - 1 : (int32_t)L_PN - 1;
            return 1;
        }
        if (kind != KIND_FX) return 0;
        if (c == DP_WHEN) { *lo = 0; *hi = W_N - 1; return 1; }
        if (c == DP_EVERY) { *lo = 1; *hi = 16; return 1; }
        if (c == DP_CHANCE) { *lo = 0; *hi = 100; return 1; }
        return 0;
    }
    case 2:
        if (c == 0u) { *lo = 1; *hi = MAXSTEP; }
        else if (c == 1u) { *lo = 0; *hi = DIV_N - 1; }   /* (the DIVIDER's places on its knob: 1/4 .. 8) */
        else { *lo = 0; *hi = 1; }
        return 1;
    case 3:
        if (c == 0u) { *lo = 40; *hi = 240; } else { *lo = 0; *hi = 50; }
        return 1;
    case 4: *lo = 0; *hi = 127; return 1;
    case 5: {
        const mod_info_t *mi = &MOD_INFO[mods[b].type < M_NTYPES ? mods[b].type : 0];
        if (c >= mi->np) return 0;
        *lo = mi->p[c].lo; *hi = KI_HI(&mi->p[c]);
        return 1;
    }
    default: return 0;
    }
}

int32_t dest_set(uint32_t d)
{
    uint32_t a, b, c;
    dfields(d, &a, &b, &c);
    int32_t lo, hi;
    if (!dest_range(d, &lo, &hi)) return 0;
    switch (d >> 12) {
    case 1: {
        uint32_t kind, idx;
        const slot_t *s = slot_at(a, b, &kind, &idx);
        if (c < 8u) return slot_get(s, kind, c);
        if (c == DP_LINK) return kind == KIND_RH ? (int32_t)(s->link % L_RN) : (int32_t)(s->link % L_PN);
        if (c == DP_AMOUNT) return s->amount;
        if (c == DP_WHEN) return s->when % W_N;
        if (c == DP_EVERY) return s->every < 1u ? 1 : s->every;
        return s->chance;
    }
    case 2: return c == 0u ? (int32_t)track_len(b) : c == 1u ? (int32_t)div_pos(TR(b)->div) : TR(b)->mute != 0;
    case 3: return c == 0u ? set.tempo : set.swing;
    case 4: return TR((d >> 6) & 63u)->snd[d & 63u];
    case 5: return mod_get(b, c);
    default: return 0;
    }
}

int32_t live_off(uint32_t d) { const int16_t *o = off_of(d); return o ? *o : 0; }

int32_t dest_live(uint32_t d)
{
    int32_t lo, hi, v;
    if (!dest_range(d, &lo, &hi)) return 0;
    v = dest_set(d) + live_off(d);
    return v < lo ? lo : v > hi ? hi : v;
}

uint32_t dest_routes(uint32_t d)
{
    uint32_t r, n = 0;
    for (r = 0; r < NROUTE; r++) n += routes[r].src && routes[r].dest == d;
    return n;
}

const char *dest_name(uint32_t d, char *b)
{
    static const char *const TW[3] = {"STEPS", "DIVIDER", "MUTE"};
    uint32_t a, bb, c;
    char *p = b;
    dfields(d, &a, &bb, &c);
    int32_t lo, hi;
    *p = 0;
    if (!dest_range(d, &lo, &hi)) { put_s(b, "NOTHING"); return b; }
    switch (d >> 12) {
    case 1: {
        uint32_t kind, idx;
        const slot_t *s = slot_at(a, bb, &kind, &idx);
        const mod_info_t *mi = slot_info(kind, s->type);
        p = a < NTRACK ? put_u(put_s(p, "TRACK "), a + 1u) : put_u(put_s(p, "LANE "), a - NTRACK + 1u);
        p = put_s(put_s(p, " "), mi->name);
        if (c < 8u) put_s(put_s(p, " "), c < mi->np ? mi->p[c].name : "?");
        else put_s(p, c == DP_LINK ? " LINK" : c == DP_AMOUNT ? " LINK AMOUNT" : c == DP_WHEN ? " WHEN" : c == DP_EVERY ? " EVERY" : " CHANCE");
        break;
    }
    case 2: put_s(put_s(put_u(put_s(p, bb < NTRACK ? "TRACK " : "LANE "), bb < NTRACK ? bb + 1u : bb - NTRACK + 1u), " "), TW[c % 3u]); break;
    case 3: put_s(p, c ? "SWING" : "TEMPO"); break;
    case 4: {                                           /* "TRACK 1 FILTER CUTOFF" */
        uint32_t t = (d >> 6) & 63u, i = d & 63u, e = TR(t)->snd[S_ENGINE] < E_N ? TR(t)->snd[S_ENGINE] : 0u, np, k, j;
        const spage_t *pg = t < NTRACK ? sound_pages(e, &np) : lane_pages(&np);
        const char *pn = "SOUND";
        for (k = 0; k < np; k++) for (j = 0; j < 4u; j++) if (pg[k].p[j] == i) { pn = pg[k].name; k = np; break; }
        put_s(put_s(put_s(put_s(put_u(put_s(p, t < NTRACK ? "TRACK " : "LANE "), t < NTRACK ? t + 1u : t - NTRACK + 1u), " "), pn), " "), sound_param(e, i)->name);
        break;
    }
    case 5: {
        char n[16];
        mod_name(bb, n);
        put_s(put_s(put_s(p, n), " "), MOD_INFO[mods[bb].type].p[c].name);
        break;
    }
    default: break;
    }
    return b;
}

/* ---- routes (main loop) ---- */
void route_remove(uint32_t r) { if (r < NROUTE) routes[r].src = 0; }

uint32_t route_count(void)
{
    uint32_t r, n = 0;
    for (r = 0; r < NROUTE; r++) n += routes[r].src != 0;
    return n;
}

int route_ok(const route_t *r)                          /* (whether its knob is there is asked as it plays) */
{
    return r->src <= NMOD && r->via <= NMOD && r->amount >= -100 && r->amount <= 100 && (!r->src || off_of(r->dest));
}

int route_turn(uint32_t src, uint32_t dest, int32_t by)
{
    uint32_t r, fr = NROUTE;
    int32_t lo, hi;
    if (src < 1u || src > NMOD || !dest_range(dest, &lo, &hi)) return -1;
    for (r = 0; r < NROUTE; r++) {
        route_t *rt = &routes[r];
        if (rt->src == src && rt->dest == dest) {
            int32_t a = rt->amount + by;
            a = a < -100 ? -100 : a > 100 ? 100 : a;
            if (a == 0) route_remove(r);
            else rt->amount = (int8_t)a;
            return (int)r;
        }
        if (!rt->src && fr == NROUTE) fr = r;
    }
    if (!by || fr == NROUTE) return -1;
    routes[fr].dest = (uint16_t)dest;
    routes[fr].amount = (int8_t)(by < -100 ? -100 : by > 100 ? 100 : by);
    routes[fr].via = 0;
    routes[fr].src = (uint8_t)src;                     /* last: now it plays */
    return (int)fr;
}

/* ---- what the sequencer and the voice read ---- */
typedef char slots_in_a_row[offsetof(track_t, fx) == offsetof(track_t, rh) + (NRH + NPI) * sizeof(slot_t) ? 1 : -1];

static int where(const slot_t *s, uint32_t *t, uint32_t *si)   /* a slot in tracks[]: its track and place */
{
    uintptr_t b = (uintptr_t)tracks, p = (uintptr_t)s, k = (uintptr_t)kit_slot;
    uint32_t off, in;
    if (p >= k && p < k + sizeof kit_slot) {            /* the drum machine's pool: its owner, a lane */
        uint32_t q = (uint32_t)(p - k) / (uint32_t)sizeof(slot_t), o = kit_own[q];
        if ((uint32_t)(p - k) % (uint32_t)sizeof(slot_t) || o == 0xFFu || (o & 15u) >= NSLOT || (o >> 4) >= NLANE) return 0;
        *t = NTRACK + (o >> 4); *si = o & 15u;
        return 1;
    }
    if (p < b || p >= b + sizeof tracks) return 0;
    off = (uint32_t)(p - b);
    *t = off / (uint32_t)sizeof(track_t);
    in = off % (uint32_t)sizeof(track_t);
    if (in < offsetof(track_t, rh)) return 0;
    in -= (uint32_t)offsetof(track_t, rh);
    if (in % (uint32_t)sizeof(slot_t)) return 0;
    *si = in / (uint32_t)sizeof(slot_t);
    return *si < NSLOT;
}

uint8_t *slot_xtra(const slot_t *s)
{
    static uint8_t none[4];
    uint32_t t, si;
    if (!where(s, &t, &si)) { none[0] = none[1] = none[2] = none[3] = 0; return none; }
    return TR(t)->xtra[si];
}

int32_t slot_live(const slot_t *s, uint32_t kind, uint32_t i)
{
    const mod_info_t *mi = slot_info(kind, s->type);
    uint32_t t, si;
    int32_t v = slot_get(s, kind, i);
    if (i >= mi->np || i >= 8u || !where(s, &t, &si)) return v;   /* (routes reach knobs 0-7; past them: the link, WHEN...) */
    v += off_slot[t][si][i];
    return v < mi->p[i].lo ? mi->p[i].lo : v > KI_HI(&mi->p[i]) ? KI_HI(&mi->p[i]) : v;
}

uint32_t slot_u8_live(const slot_t *s, uint32_t p, uint32_t v, uint32_t lo, uint32_t hi)
{
    uint32_t t, si;
    int32_t x = (int32_t)v;
    if (p < DP_N && where(s, &t, &si)) x += off_slot[t][si][p];
    return x < (int32_t)lo ? lo : x > (int32_t)hi ? hi : (uint32_t)x;
}

static uint8_t vmod[NSEQ];                              /* (a route moves something of its sound this block) */
RAMCODE void voice_live_all(uint32_t t, uint8_t *q)
{
    const uint8_t *snd = t % NSEQ < NTRACK ? tracks[t % NSEQ].snd : lanes[t % NSEQ - NTRACK].snd, *b = 0;   /* (TR's, here) */
    const int16_t *o = off_voice[t % NSEQ];
    uint32_t i, e = snd[S_ENGINE];
    int32_t m = 0;
    if (t < NTRACK && other_how[t] && other_snd[t][S_ENGINE] == e && e < E_N) {   /* MORPH: toward the OTHER (its LFO too) */
        m = (int32_t)snd[S_MORPH] + o[S_MORPH];
        m = m < 0 ? 0 : m > 127 ? 127 : m;
        if (m) b = other_snd[t];
    }
#ifdef RECESS
    if (!b && !vmod[t % NSEQ] && !((uintptr_t)snd & 3u) && !((uintptr_t)q & 3u)) {   /* (most of the time, a lane's: */
        for (i = 0; i < NS / 4u; i++) {                                                 /*  as set, 4 bytes a time) */
            uint32_t w = ((const uint32_t *)snd)[i];
            if (w & 0x80808080u) {                      /* (a byte past 127: as the full way would have it) */
                uint32_t k;
                for (k = 4u * i; k < 4u * i + 4u; k++) q[k] = (uint8_t)(snd[k] > 127u ? 127u : snd[k]);
            } else ((uint32_t *)q)[i] = w;
        }
        return;
    }
#endif
    if (!b && !vmod[t % NSEQ] && !((uintptr_t)snd & 1u) && !((uintptr_t)q & 3u)) {   /* (most of the time: as set; */
        for (i = 0; i < NS / 2u; i++) {                                                 /*  a track's sound: 2-aligned) */
            uint32_t w = ((const uint16_t *)snd)[i];
            if (w & 0x8080u) {                          /* (a byte past 127: as the full way would have it) */
                q[2u * i] = (uint8_t)(snd[2u * i] > 127u ? 127u : snd[2u * i]);
                q[2u * i + 1u] = (uint8_t)(snd[2u * i + 1u] > 127u ? 127u : snd[2u * i + 1u]);
            } else ((uint16_t *)q)[i] = (uint16_t)w;
        }
        return;
    }
    for (i = 0; i < NS; i++) {
        int32_t v = (int32_t)snd[i];
        if (b && i != S_ENGINE && i != S_PRESET && i != S_MORPH)   /* a list switches halfway; the rest in between */
            v = FAR(sound_is_list)(e, i) ? (m >= 64 ? (int32_t)b[i] : v) : v + ((int32_t)b[i] - v) * m / 127;
        v += o[i];
        q[i] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
    }
}

uint32_t voice_live(uint32_t t, uint32_t i)
{
    int32_t v = (int32_t)TR(t % NSEQ)->snd[i % NS] + off_voice[t % NSEQ][i % NS];
    return v < 0 ? 0u : v > 127 ? 127u : (uint32_t)v;
}

/* ---- the modulators (render) ---- */
static float m_ph[NMOD], m_out[NMOD], m_x[NMOD];
static int16_t sh_v[NMOD][16];
static uint32_t m_last[NMOD], m_pos[NMOD];
static uint8_t env_up[NMOD];
static uint8_t hit_now[NHIT], hit_vel[NHIT], hit_pitch[NHIT];
static float m_clk[NMOD];                               /* (FOLLOW's DENSITY: the clock it last saw) */
static uint32_t mrng = 0x6C8E9CF5u;
static uint32_t mrnd(void) { mrng ^= mrng << 13; mrng ^= mrng >> 17; mrng ^= mrng << 5; return mrng; }

void mod_hit(uint32_t t, uint32_t vel, uint32_t pitch)
{
    if (t < NHIT) { hit_now[t] = 1u; hit_vel[t] = (uint8_t)(vel > 127u ? 127u : vel); hit_pitch[t] = (uint8_t)(pitch & 127u); }
}

static int32_t mp(uint32_t m, uint32_t i)               /* a modulator's knob, with what modulates it */
{
    const mod_info_t *mi = &MOD_INFO[mods[m].type < M_NTYPES ? mods[m].type : 0];
    int32_t v;
    if (i >= mi->np) return 0;
    v = mod_get(m, i) + off_mod[m][i];
    return v < mi->p[i].lo ? mi->p[i].lo : v > KI_HI(&mi->p[i]) ? KI_HI(&mi->p[i]) : v;
}

static float wave(uint32_t shape, float ph)             /* ph 0..1 > -1..1 */
{
    float s;
    switch (shape) {
    case 1: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case 2: return 2.0f * ph - 1.0f;
    case 3: return 1.0f - 2.0f * ph;
    case 4: return ph < 0.5f ? 1.0f : -1.0f;
    default:                                            /* a sine, as two parabolas */
        s = ph * 2.0f;
        return s < 1.0f ? 4.0f * s * (1.0f - s) : -4.0f * (s - 1.0f) * (2.0f - s);
    }
}

static uint32_t m_n = SLICE;                            /* (this block's frames) */
static float slew(float smooth)                         /* per block of 16 frames (more: as that many 16s) */
{
    float k = 1.0f / (1.0f + smooth * smooth * 0.3f), a = 1.0f - k;
    uint32_t i;
    if (m_n <= SLICE) return k;
    for (i = 2u * SLICE; i <= m_n; i += SLICE) a *= 1.0f - k;
    return 1.0f - a;
}

static uint32_t sample_at(float clk, uint32_t rate)    /* which 1/16..16-bar slot the clock is in */
{
    float q = clk / (float)SYNC_STEPS[rate & 15u];
    return q > 0.0f ? (uint32_t)q : 0u;
}

/* ---- the fifth lot's modulators: BREATH, HEART, ORBIT, PENDULUM, SCRATCH ---- */
static float msin(float x)                              /* sin x (radians), to 0.0002 */
{
    float q = x * 0.15915494f, x2;
    int32_t k = (int32_t)(q < 0.0f ? q - 0.5f : q + 0.5f);
    x -= (float)k * 6.2831853f;                         /* (-pi..pi) */
    if (x > 1.5707963f) x = 3.1415927f - x;
    else if (x < -1.5707963f) x = -3.1415927f - x;
    x2 = x * x;
    return x * (1.0f - x2 * (0.16666667f - x2 * (0.0083333333f - x2 * 0.00019841270f)));
}
static float mcos(float x) { return msin(x + 1.5707963f); }
static float msqrt(float v) { float r = v > 1.0f ? v : 1.0f; uint32_t i; if (v <= 0.0f) return 0.0f; for (i = 0; i < 12u; i++) r = 0.5f * (r + v / r); return r; }
static float matan2(float y, float x)                   /* (radians, to 0.005) */
{
    float ax = x < 0.0f ? -x : x, ay = y < 0.0f ? -y : y, a, r, s;
    if (ax < 1e-9f && ay < 1e-9f) return 0.0f;
    a = ax > ay ? ay / ax : ax / ay;
    s = a * a;
    r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 1.5707963f - r;
    if (x < 0.0f) r = 3.1415927f - r;
    return y < 0.0f ? -r : r;
}
static float smooth01(float x) { if (x <= 0.0f) return 0.0f; if (x >= 1.0f) return 1.0f; return x * x * (3.0f - 2.0f * x); }
static uint32_t hash32(uint32_t h) { h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16; return h; }
static float scratch_at(uint32_t pat, float ph, float *gate)   /* the record's place (-1..1), the fader (1 open) */
{
    float r;
    *gate = 1.0f;
    switch (pat) {
    case 1: r = ph < 0.5f ? -1.0f + 4.0f * ph : 1.0f - 4.0f * (ph - 0.5f); if (ph >= 0.5f) *gate = 0.0f; break;   /* CHIRP: out, cut back */
    case 2: r = ph < 0.5f ? -1.0f + 4.0f * ph : 3.0f - 4.0f * ph; *gate = ((uint32_t)(ph * 8.0f)) % 2u ? 0.0f : 1.0f; break;   /* TRANSFORMER */
    case 3: r = ph < 0.5f ? -1.0f + 4.0f * ph : 3.0f - 4.0f * ph; if ((ph > 0.2f && ph < 0.28f) || (ph > 0.7f && ph < 0.78f)) *gate = 0.0f; break;   /* FLARE: a click each way */
    case 4: r = 0.35f * msin(6.2831853f * ph * 8.0f); break;   /* SCRIBBLE: tight and quick */
    case 5: r = ph < 0.2f ? -1.0f + 5.0f * ph : ph < 0.3f ? 0.0f : ph < 0.5f ? 5.0f * (ph - 0.3f) : 1.0f - 2.0f * smooth01((ph - 0.5f) * 2.0f) * 1.0f; break;   /* TEAR: out in two */
    default: r = ph < 0.5f ? -1.0f + 2.0f * smooth01(ph * 2.0f) : 1.0f - 2.0f * smooth01((ph - 0.5f) * 2.0f); break;   /* BABY */
    }
    return r;
}
static float mod_fun(uint32_t m, float y, float clk, uint32_t n)
{
    float dt = (float)n * (1.0f / 44100.0f);
    switch (mods[m].type) {
    case M_BREATH: {                                    /* m_ph: through the breath; m_a its depth; m_b its length (s) */
        float in = (float)mp(m, 1) * 0.01f, hold = (float)mp(m, 2) * 0.01f, p, top, out0;
        if (m_b[m] <= 0.0f) { m_b[m] = (float)mp(m, 0); m_a[m] = 0.75f; }
        m_ph[m] += dt / m_b[m];
        if (m_ph[m] >= 1.0f) {                          /* a new breath: now and then a sigh, deeper and longer */
            int sigh = (uint32_t)(mrnd() % 100u) < (uint32_t)mp(m, 3);
            m_ph[m] -= (float)(uint32_t)m_ph[m];
            m_a[m] = sigh ? 1.0f : 0.65f + (float)(mrnd() % 200u) * 0.001f;
            m_b[m] = (float)mp(m, 0) * (sigh ? 1.6f : 0.9f + (float)(mrnd() % 200u) * 0.001f);
        }
        p = m_ph[m]; top = in + hold * 0.5f; out0 = 1.0f - hold * 0.5f;
        if (p < in) return m_a[m] * smooth01(p / in);
        if (p < top) return m_a[m];
        if (p < out0) { float u = (p - top) / (out0 - top); return m_a[m] * (1.0f - u) * (1.0f - u); }   /* (out: slower at the end) */
        return 0.0f;
    }
    case M_HEART: {                                     /* lub at the beat, dub soon after; each a quick decay */
        static const uint8_t PER[4] = {2, 4, 8, 16};
        float per = (float)PER[(uint32_t)mp(m, 0) % 4u], q = clk / per, ph = q - (float)(uint32_t)q, ex = (float)mp(m, 1) * 0.01f;
        float d = 0.35f - 0.17f * ex, amp = 0.55f + 0.4f * ex, tau = 0.04f + 0.14f * (float)mp(m, 2) * 0.01f, a, b;
        uint32_t beat = (uint32_t)q;
        if (hash32(beat * 2654435761u + m) % 100u < (uint32_t)mp(m, 3)) return 0.0f;   /* SKIPS: a beat missed */
        a = ph / tau; b = ph >= d ? (ph - d) / tau : 99.0f;
        a = a < 3.0f ? (1.0f - a / 3.0f) * (1.0f - a / 3.0f) * (1.0f - a / 3.0f) : 0.0f;
        b = b < 3.0f ? (1.0f - b / 3.0f) * (1.0f - b / 3.0f) * (1.0f - b / 3.0f) * amp : 0.0f;
        return a > b ? a : b;
    }
    case M_ORBIT: {                                     /* m_ph the first moon, m_a the second (in turns) */
        float ratio = (float)mp(m, 1) * 0.5f + 0.5618034f, sz = (float)mp(m, 2) * 0.01f, x, yy;
        m_ph[m] += hz_inc[mp(m, 0) & 127] * (float)n;
        m_a[m] += hz_inc[mp(m, 0) & 127] * (float)n * ratio;
        if (m_ph[m] >= 1.0f) m_ph[m] -= (float)(uint32_t)m_ph[m];
        if (m_a[m] >= 1.0f) m_a[m] -= (float)(uint32_t)m_a[m];
        x = (mcos(6.2831853f * m_ph[m]) + sz * mcos(6.2831853f * m_a[m])) / (1.0f + sz);
        yy = (msin(6.2831853f * m_ph[m]) + sz * msin(6.2831853f * m_a[m])) / (1.0f + sz);
        switch (mp(m, 3)) {
        case 1: return yy;
        case 2: return 2.0f * msqrt(x * x + yy * yy) - 1.0f;
        case 3: return matan2(yy, x) * 0.31830989f;
        default: return x;
        }
    }
    case M_PENDULUM: {                                  /* the arms' angles m_a, m_b; their speeds m_c, m_x (unit arms and weights) */
        static const uint8_t AG[7] = {0, 1, 2, 4, 8, 16, 32};
        float g = 4.0f + (float)mp(m, 0) * 0.36f, damp = (float)mp(m, 2) * 0.004f, lift = (float)mp(m, 1) * 0.017453293f, h;
        uint32_t ag = AG[(uint32_t)mp(m, 3) % 7u], k, steps;
        if (ag) {
            uint32_t at = (uint32_t)(clk / (16.0f * (float)ag));
            if (at != m_last[m]) { m_last[m] = at; m_a[m] = lift; m_b[m] = lift; m_c[m] = 0.0f; m_x[m] = 0.0f; }
        }
        if (m_a[m] == 0.0f && m_b[m] == 0.0f && m_c[m] == 0.0f) { m_a[m] = lift; m_b[m] = lift; m_x[m] = 0.0f; }
        steps = (uint32_t)(dt / 0.004f) + 1u;
        if (steps > 16u) steps = 16u;
        h = dt / (float)steps;
        for (k = 0; k < steps; k++) {
            float t1 = m_a[m], t2 = m_b[m], w1 = m_c[m], w2 = m_x[m], dl = t1 - t2, sd = msin(dl), cd = mcos(dl), den = 3.0f - mcos(2.0f * dl);
            float a1 = (-3.0f * g * msin(t1) - g * msin(t1 - 2.0f * t2) - 2.0f * sd * (w2 * w2 + w1 * w1 * cd)) / den;
            float a2 = 2.0f * sd * (2.0f * w1 * w1 + 2.0f * g * mcos(t1) + w2 * w2 * cd) / den;
            w1 += a1 * h; w2 += a2 * h;
            w1 -= w1 * damp * h * 10.0f; w2 -= w2 * damp * h * 10.0f;
            if (w1 > 60.0f) w1 = 60.0f;
            if (w1 < -60.0f) w1 = -60.0f;
            if (w2 > 60.0f) w2 = 60.0f;
            if (w2 < -60.0f) w2 = -60.0f;
            m_c[m] = w1; m_x[m] = w2;
            m_a[m] = t1 + w1 * h; m_b[m] = t2 + w2 * h;
        }
        switch (mp(m, 4)) {
        case 1: return -(mcos(m_a[m]) + mcos(m_b[m])) * 0.5f;
        case 2: return msin(m_a[m] * 0.5f);             /* (an arm's angle, round the top: -1..1) */
        case 3: return msin(m_b[m] * 0.5f);
        default: return (msin(m_a[m]) + msin(m_b[m])) * 0.5f;
        }
    }
    case M_SCRATCH: {
        static const uint8_t RT[5] = {1, 2, 4, 8, 16};
        float per = (float)RT[(uint32_t)mp(m, 1) % 5u], q = clk / per, ph = q - (float)(uint32_t)q, gate, r;
        uint32_t pat = (uint32_t)mp(m, 0) % 7u;
        if (pat == 6u) pat = hash32((uint32_t)q * 2654435761u + m) % 6u;   /* MIX: another each time */
        r = scratch_at(pat, ph, &gate);
        r *= gate * (float)mp(m, 2) * 0.01f;
        return y + (r - y) * 0.6f;                      /* (a hand, not a jump) */
    }
    default: return 0.0f;
    }
}

/* the eight after PRESSURE (their own state in m_a, m_b, m_c; the block's n frames, the clock in 16ths) */
static float mod_more(uint32_t m, float y, float clk, uint32_t n)
{
    float dt = (float)n * (1.0f / 44100.0f);
    switch (mods[m].type) {
    case M_BOUNCE: {                                    /* m_a: the ball's height (0..1), m_b: its speed (up +) */
        uint32_t d = (uint32_t)mp(m, 0);
        float g = 3.0f + (float)mp(m, 1) * 0.4f;        /* (0.82 s down from 1 .. 0.26 s) */
        if (d < NHIT) { if (hit_now[d]) { m_a[m] = 0.25f + 0.75f * (float)hit_vel[d] * (1.0f / 127.0f); m_b[m] = 0.0f; } }
        else {
            uint32_t at = (uint32_t)(clk / (16.0f * (float)(1u << (d - NHIT))));
            if (at != m_last[m]) { m_last[m] = at; m_a[m] = 1.0f; m_b[m] = 0.0f; }
        }
        m_b[m] -= g * dt;
        m_a[m] += m_b[m] * dt;
        if (m_a[m] <= 0.0f) {                           /* (the floor: back up, ELASTIC of its speed) */
            m_a[m] = 0.0f;
            m_b[m] = -m_b[m] * (float)mp(m, 2) * 0.01f;
            if (m_b[m] < 0.05f) m_b[m] = 0.0f;
        }
        return m_a[m];
    }
    case M_LORENZ: {                                    /* x m_a, y m_b, z m_c; sigma 10, beta 8/3, rho from CHAOS */
        float adv = hz_inc[mp(m, 0) & 127] * (float)n * 4.0f, rho = 18.0f + (float)mp(m, 2) * 0.2f, h;
        uint32_t k, steps = (uint32_t)(adv * 200.0f) + 1u;
        if (m_a[m] == 0.0f && m_b[m] == 0.0f && m_c[m] == 0.0f) { m_a[m] = 0.1f + 0.1f * (float)m; m_b[m] = 0.0f; m_c[m] = 1.0f; }
        if (steps > 32u) steps = 32u;
        h = adv / (float)steps;
        for (k = 0; k < steps; k++) {
            float x = m_a[m], yy = m_b[m], z = m_c[m];
            m_a[m] = x + h * 10.0f * (yy - x);
            m_b[m] = yy + h * (x * (rho - z) - yy);
            m_c[m] = z + h * (x * yy - 2.6666667f * z);
        }
        switch (mp(m, 1)) {
        case 1: return m_b[m] * (1.0f / 27.0f);
        case 2: return (m_c[m] - 24.0f) * (1.0f / 24.0f);
        default: return m_a[m] * (1.0f / 20.0f);
        }
    }
    case M_DRUNK: {                                     /* m_a: where it's walked to */
        uint32_t at = sample_at(clk, (uint32_t)mp(m, 0));
        if (at != m_last[m]) {
            float st = (float)mp(m, 1) * 0.02f * (float)(mrnd() % 1001u) * 0.001f;
            m_last[m] = at;
            m_a[m] += mrnd() & 1u ? st : -st;
            if (m_a[m] > 1.0f) m_a[m] = 2.0f - m_a[m];   /* (turned back at its edges) */
            if (m_a[m] < -1.0f) m_a[m] = -2.0f - m_a[m];
        }
        return y + (m_a[m] - y) * slew((float)mp(m, 2));
    }
    case M_SPRING: {                                    /* m_a: where it is, m_b: its speed; kicked by a note */
        uint32_t tr = (uint32_t)mp(m, 0) % NHIT;
        float w = 6.2831853f * (0.5f + (float)mp(m, 1) * 0.115f), z = 0.02f + (float)mp(m, 2) * 0.0098f;
        if (hit_now[tr]) m_b[m] += w * (float)hit_vel[tr] * (1.0f / 127.0f);
        m_b[m] -= (w * w * m_a[m] + 2.0f * z * w * m_b[m]) * dt;
        m_a[m] += m_b[m] * dt;
        if (m_a[m] > 1.5f) m_a[m] = 1.5f;
        if (m_a[m] < -1.5f) m_a[m] = -1.5f;
        return m_a[m];
    }
    case M_FOLLOW: {
        uint32_t tr = (uint32_t)mp(m, 0) % NHIT;
        float tg;
        switch (mp(m, 1)) {
        case 1: {                                       /* DENSITY: each note a 16th's worth, fading over a bar */
            float dc = clk - m_clk[m];
            m_clk[m] = clk;
            if (dc > 0.0f && dc < 16.0f) m_a[m] *= 1.0f - dc * (1.0f / 16.0f);
            if (hit_now[tr]) m_a[m] += 1.0f / 16.0f;
            tg = m_a[m] > 1.0f ? 1.0f : m_a[m];
            break;
        }
        case 2: tg = voice_gate(tr) ? 1.0f : 0.0f; break;   /* GATE */
        default:                                        /* PITCH: C4 the middle, two octaves each way */
            if (hit_now[tr]) m_a[m] = ((float)hit_pitch[tr] - 60.0f) * (1.0f / 24.0f);
            tg = m_a[m];
            break;
        }
        return y + (tg - y) * slew((float)mp(m, 2));
    }
    case M_LOUD: {                                      /* an envelope follower on the track's voices */
        float lv = voice_level((uint32_t)mp(m, 0) % NHIT);
        if (lv > y) y += (lv - y) * (float)n / ms_len[mp(m, 1) & 127];
        else y += (lv - y) * (float)n / ms_len[mp(m, 2) & 127];
        return y;
    }
    case M_PHRASE: {
        float len = 16.0f * (float)mp(m, 0), q = clk / len, ph = q - (float)(uint32_t)q;
        switch (mp(m, 1)) {
        case 1: return 1.0f - ph;
        case 2: return ph < 0.5f ? 2.0f * ph : 2.0f - 2.0f * ph;
        case 3: return ph * ph * ph;
        default: return ph;
        }
    }
    case M_MATH: {                                      /* (A or B further on: last block's) */
        float a = m_out[(uint32_t)mp(m, 0) % NMOD], b = mp(m, 1) ? m_out[((uint32_t)mp(m, 1) - 1u) % NMOD] : 0.0f;
        switch (mp(m, 2)) {
        case OP_DIFF: return a - b;
        case OP_MIN: return a < b ? a : b;
        case OP_MAX: return a > b ? a : b;
        case OP_QUANT: {                                /* A in 2..16 steps across -1..1 */
            float k = 1.0f + (float)(1 + mp(m, 3) * 15 / 100), u = (a + 1.0f) * 0.5f * k;
            uint32_t s = (uint32_t)(u + 0.5f);
            return (float)s / k * 2.0f - 1.0f;
        }
        case OP_LAG: return y + (a - y) * slew((float)mp(m, 3));
        default: return a + b;
        }
    }
    default: return mod_fun(m, y, clk, n);
    }
}

void mod_block(uint32_t n)
{
    uint32_t m, r, t;
    float clk = seq_clock();
    m_n = n;
    for (m = 0; m < NMOD; m++) {
        float y = m_out[m], tg;
        switch (mods[m].type) {
        case M_LFO: {
            float ph;
            if (mp(m, 3)) {
                float q = clk / (float)SYNC_STEPS[((uint32_t)mp(m, 1) >> 3) & 15u];
                ph = q - (float)(uint32_t)q;
            } else {
                m_ph[m] += hz_inc[mp(m, 1) & 127] * (float)n;
                if (m_ph[m] >= 1.0f) m_ph[m] -= (float)(uint32_t)m_ph[m];
                ph = m_ph[m];
            }
            ph += (float)mp(m, 2) * 0.01f;
            if (ph >= 1.0f) ph -= 1.0f;
            y = wave((uint32_t)mp(m, 0), ph);
            break;
        }
        case M_SH: case M_STEP: {
            uint32_t rate = (uint32_t)mp(m, 0), len = (uint32_t)(mods[m].type == M_SH ? mp(m, 3) : mp(m, 1));
            uint32_t at = sample_at(clk, rate);
            float smooth = (float)(mods[m].type == M_SH ? mp(m, 1) : mp(m, 2));
            if (len < 1u) len = 1u;
            if (at != m_last[m]) {                      /* a new slot */
                m_last[m] = at;
                m_pos[m] = at % len;
                if (mods[m].type == M_SH && mrnd() % 100u >= (uint32_t)mp(m, 2))
                    sh_v[m][m_pos[m]] = (int16_t)((int32_t)(mrnd() & 0xFFFFu) - 32768);
            }
            m_pos[m] %= len;
            tg = mods[m].type == M_SH ? (float)sh_v[m][m_pos[m]] * (1.0f / 32768.0f) : (float)mods[m].val[m_pos[m]] * 0.01f;
            y += (tg - y) * slew(smooth);
            break;
        }
        case M_ENV: {
            uint32_t tr = (uint32_t)mp(m, 0) % NHIT;
            if (hit_now[tr]) env_up[m] = 1u;
            if (env_up[m]) {
                y += (float)n / ms_len[mp(m, 1) & 127];
                if (y >= 1.0f) { y = 1.0f; env_up[m] = 0; }
            } else {
                y -= y * (float)n / ms_len[mp(m, 2) & 127];
                if (y < 0.0001f) y = 0.0f;
            }
            break;
        }
        case M_CHAOS: {
            m_ph[m] += hz_inc[mp(m, 0) & 127] * (float)n;
            if (m_ph[m] >= 1.0f) {
                float k = 3.5f + (float)mp(m, 1) * 0.005f;
                m_ph[m] -= (float)(uint32_t)m_ph[m];
                m_x[m] = k * m_x[m] * (1.0f - m_x[m]);
                if (m_x[m] < 0.001f || m_x[m] > 0.999f) m_x[m] = 0.1f + (float)(mrnd() % 800u) * 0.001f;
            }
            y += (2.0f * m_x[m] - 1.0f - y) * slew((float)mp(m, 2));
            break;
        }
        case M_VELO: y += ((float)hit_vel[(uint32_t)mp(m, 0) % NHIT] * (1.0f / 127.0f) - y) * slew((float)mp(m, 1)); break;
        case M_CC: y += ((float)cc_val[(uint32_t)mp(m, 0) & 127u] * (1.0f / 127.0f) - y) * slew((float)mp(m, 1)); break;
        case M_PRESS: y += ((float)key_pressure * (1.0f / 127.0f) - y) * slew((float)mp(m, 0)); break;
        default: y = mod_more(m, y, clk, n); break;
        }
        if (y > 1.0f) y = 1.0f;
        if (y < -1.0f) y = -1.0f;
        m_out[m] = y;
        mod_out[m] = (int16_t)(y * 32767.0f);
    }
    for (t = 0; t < NHIT; t++) hit_now[t] = 0;

    /* the routes: last block's offsets out, this block's in */
    for (r = 0; r < NROUTE; r++)
        if (last_dest[r]) { int16_t *o = off_of(last_dest[r]); if (o) *o = 0; last_dest[r] = 0; }
    for (t = 0; t < NSEQ; t++) vmod[t] = 0;
    for (r = 0; r < NROUTE; r++) {
        const route_t *rt = &routes[r];
        uint32_t src = rt->src, via = rt->via, dest = rt->dest;
        int32_t v, lo, hi, a = rt->amount;
        int16_t *o;
        if (src < 1u || src > NMOD || !mods[src - 1u].type || !a) continue;
        if (!(o = off_of(dest)) || !dest_range(dest, &lo, &hi)) continue;
        v = mod_out[src - 1u];
        if (via >= 1u && via <= NMOD) {                 /* VIA: its source, 0..1, scales this one */
            int32_t u = mod_out[via - 1u];
            if (mod_bip(via - 1u)) u = (u + 32767) / 2;
            if (u < 0) u = 0;
            v = v * u / 32767;
        }
        v = v * a * (hi - lo) / 3276700;
        v += *o;
        *o = (int16_t)(v < -32767 ? -32767 : v > 32767 ? 32767 : v);
        last_dest[r] = (uint16_t)dest;
        if (dest >> 12 == 4u) vmod[(dest >> 6) & 63u] = 1u;
    }
}

/* ---- the start ---- */
void mod_init(void)
{
    uint32_t i;
    for (i = 0; i < NMOD; i++) { m_x[i] = 0.3f + 0.05f * (float)i; m_out[i] = 0.0f; m_last[i] = 0xFFFFFFFFu; }
}

void mod_defaults(void)
{
    uint32_t i;
    static const uint8_t TYPES[NMOD] = {M_LFO, M_LFO, M_SH, M_ENV, M_STEP, M_CHAOS, M_VELO, M_CC};
    for (i = 0; i < NROUTE; i++) routes[i].src = 0;
    for (i = 0; i < NMOD; i++) mod_type(i, TYPES[i]);
    mod_set(1, 0, 1); mod_set(1, 1, 11 * 8);           /* 2: a triangle over 4 bars */
    mod_set(2, 1, 20); mod_set(2, 2, 50);               /* 3: smooth, half locked */
    route_turn(1, 0x4000u | A_CUTOFF, 20);              /* 1 LFO > track 1's cutoff */
    route_turn(2, dest_slot(1, 0, 0), 20);              /* 2 LFO > track 2 EUCLID's pulses */
    route_turn(3, dest_slot(1, 1, 0), 30);              /* 3 S&H > track 2 RANDOM's density */
    route_turn(4, 0x4000u | A_RES, 20);                 /* 4 ENV (track 1's notes) > track 1's resonance */
}
