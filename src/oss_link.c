/* SPDX-License-Identifier: GPL-3.0-only */
/* LINK (GLO > LINK): two FM-1s playing as one, over Bluetooth MIDI (fm1-dock's OPTIONS > BLUETOOTH > DEVICES: one
 * connects to the other) or any MIDI both ways. One LEADS: its tempo, HEARTBEAT, PLAY and STOP; the other FOLLOWS.
 *
 *   the clocks   each sends TIME about 12 times a second: its ticks() as it sent it. Each keeps the least of (came in,
 *                as fm1-dock stamped it, minus sent) over 24 of them, and says that least back in its own TIME.
 *                Bluetooth's waits (0-11 ms, to the next connection event) only ever add, so the least is a message
 *                that hardly waited: the other's clock plus the way's delay. The two leasts together give both, as
 *                NTP does: the delay is half their sum, the offset between the clocks what is left of one.
 *   the music    the leader starts 80 ms after PLAY, saying when in its ticks (START), and says when each pair of
 *                16ths began (ANCHOR). The follower starts then, in its own ticks, and plays its own clock at the
 *                leader's tempo and HEARTBEAT. Each anchor says how late or early its own pair began: half of that is
 *                made up over the next pair (its steps a little shorter or longer, 2 % at most) and a little of it
 *                learnt (the two crystals' drift), so soon there is hardly anything to make up. 30 ms off: a jump.
 *   a gap        no TIME for 1.5 s: FREE, playing on at its learnt speed; heard again: back in, over a few pairs.
 *   PLAY, STOP   on the follower they ask the leader: PLAY on either starts both, from the top.
 * On the wire: channel 16, pitch bends (a 14-bit word each), then CC 102: what they were, which side sent them, and
 * whether its own least is known yet. A computer on USB sees them too. All go out from render (midi_out), so a
 * message's words are never split by another's. */
#include "oss.h"

#define LK_CH 15u                                       /* (channel 16) */
#define LK_CC 102u
enum { LK_TIME = 1, LK_START, LK_STOP, LK_ANCHOR, LK_STATE, LK_PLAY, LK_HALT };
#define LK_WIN 24u                                      /* TIMEs to a least (2 s) */
#define LK_EVERY 14u                                    /* blocks between TIMEs (81 ms) */
#define MS_T 24000u                                     /* ticks in a millisecond */
#define LK_AHEAD (80u * MS_T)                           /* START: 80 ms after the leader's PLAY */
#define LK_GONE 1500u                                   /* ms without a TIME: the other is gone */

const char *const LINK_NAME[3] = {"OFF", "LEAD", "FOLLOW"};

/* the main loop's (what came in), read by render */
static uint16_t rxw[6];
static uint32_t rxn, win_min, win_n;
static volatile uint32_t lk_dmin, lk_rdmin, lk_off, lk_dly, lk_heard, lk_start_at;
static volatile uint8_t lk_dok, lk_rok, lk_other, lk_lock, lk_start_go, lk_bph, lk_req;
static volatile uint32_t anc_t[128];                    /* each pair's anchor (by pair & 127) */
static volatile uint16_t anc_n[128];
static volatile uint8_t anc_new[128], ancq[16];
static volatile uint32_t ancq_w;
/* render's */
static uint32_t ancq_r, lk_now, own_t[128], lk_blocks, lk_state_at;
static uint16_t own_n[128];
static uint8_t lk_sched, lk_synced, lk_tempo_sent, lk_hb_sent;
static float lk_tps = 24000000.0f / 44100.0f, lk_drift, lk_corr;
static volatile int32_t lk_err;                         /* the last anchor: how late the follower's pair began (ticks) */
static volatile uint8_t lk_err_ok;

static uint32_t ms_now(void) { return H->ms(); }
static int lk_can(void) { return midi_cfg.link && HB_HOST_HAS(H, midi_out) && H->midi_out; }
static int lk_heard_now(void) { return lk_can() && lk_other && ms_now() - lk_heard < LK_GONE; }
static int lk_leading(void) { return midi_cfg.link == 1u && lk_heard_now() && lk_other == 2u; }
int link_following(void) { return midi_cfg.link == 2u && lk_heard_now() && lk_other == 1u; }
int link_needs_dock(void) { return midi_cfg.link && !(HB_HOST_HAS(H, midi_out) && H->midi_out); }
static uint32_t nudge_t(void) { return (uint32_t)((int32_t)midi_cfg.nudge * (int32_t)MS_T); }

/* ---- out (render) ---- */
static void pb(uint32_t w) { H->midi_out(0xE0u | LK_CH, w & 127u, (w >> 7) & 127u); }
static void w32(uint32_t v) { pb(v & 0x3FFFu); pb((v >> 14) & 0x3FFFu); pb(v >> 28); }
static void commit(uint32_t type, uint32_t ok) { H->midi_out(0xB0u | LK_CH, LK_CC, type | (uint32_t)(midi_cfg.link % 3u) << 3 | (ok ? 32u : 0u)); }

/* ---- in (main loop) ---- */
static uint32_t r32(uint32_t i) { return (uint32_t)rxw[i] | (uint32_t)rxw[i + 1u] << 14 | (uint32_t)rxw[i + 2u] << 28; }
static void lk_solve(void)                              /* both leasts known: the delay and the offset */
{
    int32_t s, d, j;
    uint32_t off;
    if (!lk_dok || !lk_rok) return;
    s = (int32_t)(lk_dmin + lk_rdmin);                  /* (twice the delay) */
    if (s < 0 || s > (int32_t)(500u * MS_T)) return;    /* (not of one link: wait for the next) */
    d = s / 2;
    off = lk_dmin - (uint32_t)d;                        /* (theirs to ours: add it) */
    j = (int32_t)(off - lk_off);
    if (!lk_lock || j > (int32_t)(20u * MS_T) || j < -(int32_t)(20u * MS_T)) lk_off = off;
    else lk_off += (uint32_t)(j / 2);
    lk_dly = (uint32_t)d;
    lk_lock = 1u;
}
static void lk_got(uint32_t type, uint32_t role, uint32_t ok, uint32_t when)
{
    uint32_t n = rxn;
    if (type == LK_TIME) {
        uint32_t d;
        if (n != 6u) return;
        if (role != lk_other || ms_now() - lk_heard >= LK_GONE) {   /* (another partner, or back from a gap) */
            win_n = 0; lk_dok = lk_rok = 0; lk_lock = 0;
            if (role != lk_other) { lk_drift = 0.0f; lk_synced = 0; }
        }
        lk_other = (uint8_t)role;
        lk_heard = ms_now();
        d = when - r32(0);
        if (!win_n || (int32_t)(d - win_min) < 0) win_min = d;
        if (ok) { lk_rdmin = r32(3); lk_rok = 1u; }
        if (++win_n >= LK_WIN) { lk_dmin = win_min; lk_dok = 1u; win_n = 0; lk_solve(); }
        return;
    }
    if (!lk_heard_now() || role != lk_other) return;    /* (a TIME first) */
    switch (type) {
    case LK_START:                                      /* the leader: START at its time, the tempo, HEARTBEAT, the breath */
        if (midi_cfg.link != 2u || role != 1u || n != 6u) return;
        set.tempo = (uint8_t)(rxw[3] < 40u ? 40u : rxw[3] > 240u ? 240u : rxw[3]);
        set.heartbeat = (uint8_t)(rxw[4] > 100u ? 100u : rxw[4]);
        lk_bph = (uint8_t)(rxw[5] & 127u);
        lk_start_at = r32(0) + lk_off + nudge_t();
        lk_start_go = lk_lock ? 2u : 1u;                /* (not locked yet: at once) */
        seq_play_now();
        return;
    case LK_STOP:
        if (midi_cfg.link == 2u && role == 1u) seq_stop_now();
        return;
    case LK_ANCHOR: {                                   /* a pair of the leader's began then */
        uint32_t k;
        if (midi_cfg.link != 2u || role != 1u || n != 4u) return;
        k = rxw[0] & 127u;
        anc_t[k] = r32(1); anc_n[k] = rxw[0]; anc_new[k] = 1u;
        ancq[ancq_w % 16u] = (uint8_t)k; ancq_w = ancq_w + 1u;
        return;
    }
    case LK_STATE:
        if (midi_cfg.link != 2u || role != 1u || n != 2u) return;
        set.tempo = (uint8_t)(rxw[0] < 40u ? 40u : rxw[0] > 240u ? 240u : rxw[0]);
        set.heartbeat = (uint8_t)(rxw[1] > 100u ? 100u : rxw[1]);
        return;
    case LK_PLAY: if (midi_cfg.link == 1u && role == 2u) seq_play_now(); return;   /* (the follower's PLAY: both, from the top) */
    case LK_HALT: if (midi_cfg.link == 1u && role == 2u) seq_stop_now(); return;
    default: return;
    }
}

int link_midi(uint32_t st, uint32_t d1, uint32_t d2)    /* main loop: 1 when it was the link's */
{
    uint32_t when;
    if (!midi_cfg.link || (st & 15u) != LK_CH) return 0;
    if ((st & 0xF0u) == 0xE0u) { if (rxn < 6u) rxw[rxn] = (uint16_t)(d1 | d2 << 7); rxn++; return 1; }
    if ((st & 0xF0u) != 0xB0u || d1 != LK_CC) return 0;
    when = HB_HOST_HAS(H, midi_when) && H->midi_when ? H->midi_when() : 0u;
    if (!when) when = H->ticks();                       /* (an older dock: as late as it got here) */
    lk_got(d2 & 7u, (d2 >> 3) & 3u, (d2 >> 5) & 1u, when);
    rxn = 0;
    return 1;
}

int link_play(void)                                     /* main loop, PLAY: 1 when the leader is asked instead */
{
    if (!link_following()) return 0;
    lk_req = 1u;
    return 1;
}
int link_stop(void)
{
    if (!link_following()) return 0;
    lk_req = 2u;
    return 1;
}

/* ---- render ---- */
static void lk_fix(uint32_t k)                          /* the follower: its pair and the leader's anchor for it */
{
    int32_t e;
    float es, f;
    anc_new[k] = 0;
    if (!lk_synced || !lk_lock || !link_following()) return;
    e = (int32_t)(own_t[k] - (anc_t[k] + lk_off + nudge_t()));   /* (late: more than nothing) */
    lk_err = e; lk_err_ok = 1u;
    es = (float)e / lk_tps;
    if (es > 1323.0f || es < -1323.0f) { seq_shift(es); lk_corr = 0.0f; return; }   /* (30 ms off: there at once) */
    f = es / (2.0f * seq_sixteenth());
    lk_corr = -0.5f * f;                                /* (half of it over the next pair) */
    lk_corr = lk_corr < -0.02f ? -0.02f : lk_corr > 0.02f ? 0.02f : lk_corr;
    lk_drift -= 0.02f * f;                              /* (and a little of it learnt) */
    lk_drift = lk_drift < -0.002f ? -0.002f : lk_drift > 0.002f ? 0.002f : lk_drift;
}

void link_block(uint32_t t0, float tps)                 /* a render begins: t0 its ticks, tps ticks a sample */
{
    lk_now = t0;
    if (tps > 400.0f && tps < 700.0f) lk_tps = tps;
    if (!lk_can()) { lk_lock = 0; return; }
    if (!lk_heard_now()) lk_lock = 0;
    if (++lk_blocks >= LK_EVERY) {                      /* TIME: when, and the least I see */
        uint32_t ok = lk_dok, mine = lk_dmin, t;
        lk_blocks = 0;
        t = H->ticks();
        w32(t); w32(mine);
        commit(LK_TIME, ok);
    }
    if (lk_req) { commit(lk_req == 1u ? LK_PLAY : LK_HALT, 0); lk_req = 0; }
    if (lk_leading() && (set.tempo != lk_tempo_sent || set.heartbeat != lk_hb_sent || ms_now() - lk_state_at > 2000u)) {
        lk_tempo_sent = set.tempo; lk_hb_sent = set.heartbeat; lk_state_at = ms_now();
        pb(set.tempo); pb(set.heartbeat);
        commit(LK_STATE, 0);
    }
    while (ancq_r != ancq_w) {                          /* anchors for pairs already played here: now */
        uint32_t k = ancq[ancq_r % 16u];
        ancq_r++;
        if (anc_new[k] && own_n[k] == anc_n[k]) lk_fix(k);
    }
}
void link_at(uint32_t t) { lk_now = t; }                /* render: the ticks of the 64 samples about to play */

int link_start(uint32_t n, float *off, uint32_t *bph)   /* render, PLAY waiting: 1 start now, off samples in */
{
    int32_t a;
    *off = 0.0f;
    if (lk_start_go) {                                  /* the follower: the leader's START */
        if (lk_start_go == 2u) {
            a = (int32_t)(lk_start_at - lk_now);
            if (a >= (int32_t)((float)n * lk_tps) && a < (int32_t)(1000u * MS_T)) return 0;   /* (not yet) */
            if (a > 0 && a < (int32_t)((float)n * lk_tps)) *off = (float)a / lk_tps;
        }
        *bph = lk_bph;
        lk_start_go = 0; lk_corr = 0.0f; lk_synced = 1u;
        return 1;
    }
    lk_synced = 0;
    if (!lk_leading()) { lk_sched = 0; return 1; }      /* (no link: at once, as ever) */
    if (!lk_sched) {                                    /* the leader: START in 80 ms, said now */
        lk_sched = 1u;
        lk_start_at = lk_now + LK_AHEAD;
        w32(lk_start_at); pb(set.tempo); pb(set.heartbeat); pb(*bph & 127u);
        commit(LK_START, 0);
    }
    a = (int32_t)(lk_start_at - lk_now);
    if (a >= (int32_t)((float)n * lk_tps)) return 0;
    if (a > 0) *off = (float)a / lk_tps;
    lk_sched = 0;
    return 1;
}

void link_stopped(void)                                 /* render: it stopped */
{
    lk_synced = 0; lk_sched = 0; lk_corr = 0.0f;
    if (lk_leading()) commit(LK_STOP, 0);
}

void link_pair(uint32_t pair, float s)                  /* render: a pair of 16ths begins s samples into these 64 */
{
    uint32_t k = pair & 127u, t;
    if (!midi_cfg.link) return;
    t = lk_now + (uint32_t)(int32_t)(s * lk_tps);       /* (s may be below 0: a step caught up late) */
    own_t[k] = t; own_n[k] = (uint16_t)(pair & 0x3FFFu);
    if (lk_leading()) { pb(pair & 0x3FFFu); w32(t); commit(LK_ANCHOR, 0); }
    else if (anc_new[k] && anc_n[k] == own_n[k]) lk_fix(k);   /* (its anchor came first) */
}

float link_rate(void) { return midi_cfg.link == 2u ? 1.0f + lk_drift + lk_corr : 1.0f; }

/* ---- what GLO > LINK shows (main loop) ---- */
uint32_t link_state(void)                               /* 0 off, 1 not heard, 2 searching, 3 locked, 4 both alike, 5 FREE */
{
    if (!midi_cfg.link) return 0;
    if (!lk_heard_now()) return lk_other && lk_synced ? 5u : 1u;
    if (lk_other == midi_cfg.link) return 4u;
    return lk_lock ? 3u : 2u;
}
uint32_t link_other(void) { return lk_heard_now() ? lk_other : 0u; }
int32_t link_delay_us(void) { return (int32_t)(lk_dly / 24u); }
int32_t link_err_us(void) { return lk_err_ok ? lk_err / 24 : 0; }
int32_t link_drift_ppm(void) { return (int32_t)(lk_drift * 1000000.0f); }
void link_reset(void)                                   /* LINK turned: from nothing */
{
    lk_other = 0; lk_lock = lk_dok = lk_rok = 0; win_n = 0; lk_synced = 0; lk_sched = 0; lk_start_go = 0;
    lk_drift = lk_corr = 0.0f; lk_err_ok = 0; rxn = 0;
}
#ifdef OSS_TEST
uint32_t link_own(uint32_t pair) { return own_n[pair & 127u] == (uint16_t)(pair & 0x3FFFu) ? own_t[pair & 127u] : 0u; }
uint32_t link_offset(void) { return lk_off; }
#endif
