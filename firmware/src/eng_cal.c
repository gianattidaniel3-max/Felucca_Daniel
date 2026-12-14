/* SPDX-License-Identifier: GPL-3.0-only
 * Felucca_Daniel: CALIGULA, an organism, ported from Tonitor (nzimas, GPL-3.0-only: github.com/nzimas/tonitor,
 * its firmware/src/cal.c). Tonitor's words on it:
 *
 *   After the architecture of SOMA's LYRA-8 as Mike Moreno's LIRA-8 emulates it in Pure Data (BSD licence,
 *   Copyright (C) Miguel Moreno: https://github.com/MikeMorenoDSP/LIRA-8), rebuilt in fixed point: eight
 *   oscillators in four pairs on two sides; each oscillator a triangle pushed towards a square by its pair's
 *   SHARP; each with its sensor and an envelope, slow or fast; each pair frequency-modulated at audio rate by a
 *   source -- its partner, the other pair of its side, a pair of the other side, or the TOTAL FEEDBACK; a HYPER
 *   LFO of two LFOs combined (alone, AND, OR, XOR) moving the modulation's depth and gating chosen pairs; a short
 *   modulated delay (two lines, ~35 ms, mu-law at FS / 2) with feedback; a drive. While a key is held a simulated
 *   HAND lands on the eight plates, holds, taps, comes and goes as each species' hand does; the organism stirs
 *   (bursts, surges, the depths and the sharpness wandering). Silent until a key is down, tuned around the note;
 *   let go, it rings out.
 *
 * In Felucca: engine 15, one organism per part (a mono voice: POLY 1, the engine's own envelopes, ownenv). The
 * sound is drawn from its parameters, so projects and user presets keep it: SPEC the species (Tonitor's ten),
 * SEED and VAR the seed (SEED x 128 + VAR), PATH (OPEN AMBIENT EXPERIMENTAL); then Tonitor's four macros on top,
 * 0 = the design as drawn: EDGE (triangles to squares), DPTH (how deep the pairs modulate), CHAO the feedback and
 * drive (ECHO, the delay, on SPORE VEIL LITANY MOTH), HAND how busy the hand is (PULS, the gates' rate, on HIVE MOTH
 * WIRE). The design is drawn when SPEC SEED VAR or PATH change (cal_block, before the part's voices: two copies,
 * switched by one byte); the main loop then measures its level over a second of a held C3, a few blocks a pass
 * (Tonitor's cal_measure spread out, cal_poll: the main loop never stalls on it). The pitch is the voice's (bend, glide, TUNE). Its
 * cost is high (Tonitor: about four ANALOG voices): one CALIGULA part with lighter engines on the others. */

#include "cal_tables.h"            /* tools/gen_cal_tables.py */
#include "gn_rnd.h"                /* tnr_t, tn_clamp, PATH_* (shared with gen.c) */

#define ENGI_CAL 15u
#define CAL_GEN 1u                 /* Tonitor's generation 1 of CALIGULA: ten species, ten tunings, the hand's phrase */
#ifndef Q15
#define Q15 32768
#endif
#ifndef Q16
#define Q16 65536
#endif
#define LV(x) ((int32_t)((x) * 32768.0))     /* levels, depths, mixes, feedback: Q15 (constants only) */
#define IX(x) ((int32_t)((x) * 4096.0))      /* drive, gain: Q12 */
#define R16(x) ((int32_t)((x) * 65536.0))    /* a real, Q16 */
#define H16(x) ((int32_t)((x) * 65536.0))    /* slow rates: Hz Q16 */
#define MAC_MAX 64
#define NMAC 4u
/* Tonitor's fixed point (64-bit products; Felucca's mulq15 is 32-bit) */
static inline int32_t c15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static inline int32_t c16(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 16); }
static inline int32_t c12(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 12); }
static inline int32_t c_abs(int32_t x) { return x < 0 ? -x : x; }
static inline uint32_t c_exp2(int32_t x)                  /* 2^(x / 65536), Q16 */
{
    int32_t i = x >> 16;
    uint32_t f = (uint32_t)x & 0xFFFFu, k = f >> 8, a = CAL_EXP2_FRAC[k];
    uint32_t m = a + (((CAL_EXP2_FRAC[k + 1u] - a) * (f & 0xFFu)) >> 8);
    if (i >= 15)
        return 0x7FFFFFFFu;
    if (i >= 0)
        return m << i;
    if (i < -24)
        return 0;
    return m >> -i;
}
static inline int32_t c_log2(uint32_t x)                  /* log2(x), Q16 */
{
    int32_t e = 0;
    uint32_t f, k;
    if (!x)
        return -(32 << 16);
    while (x >= (2u << 15)) {
        x >>= 1;
        e++;
    }
    while (x < (1u << 15)) {
        x <<= 1;
        e--;
    }
    f = (x - (1u << 15)) << 1;
    k = f >> 8;
    return ((e + 15) << 16) + (int32_t)(CAL_LOG2_FRAC[k] + (((CAL_LOG2_FRAC[k + 1u] - CAL_LOG2_FRAC[k]) * (f & 0xFFu)) >> 8));
}
static inline int32_t c_tanh(int32_t x)                   /* tanh of a Q15 value, Q15 */
{
    int32_t a = x < 0 ? -x : x, i, f, y;
    if (a >= 4 * Q15)
        y = CAL_TANH[512];
    else {
        i = a >> 8;
        f = a & 255;
        y = CAL_TANH[i] + (((CAL_TANH[i + 1] - CAL_TANH[i]) * f) >> 8);
    }
    return x < 0 ? -y : y;
}
static inline int32_t c_sin(uint32_t ph)                  /* sine of a phase, Q15 (Felucca's SINE, as Tonitor's) */
{
    const int16_t *s = &SINE[ph >> 22];
    return s[0] + (((s[1] - s[0]) * (int32_t)((ph >> 7) & 0x7FFFu)) >> 15);
}
static inline int32_t c_expneg(int32_t a)                 /* e^(-a), Q16 */
{
    return (int32_t)c_exp2(-(int32_t)(((int64_t)a * 94548) >> 16));
}
#define CAL_DLN 768u             /* each delay line: samples at FS / 2 (~35 ms), mu-law */

enum { CS_SPORE, CS_THORN, CS_HIVE, CS_CARRION, CS_VEIL, CS_RUST,
       CS_N0,                    /* (generation 0 draws these six only) */
       CS_LITANY = CS_N0, CS_UNDERTOW, CS_WIRE, CS_MOTH, CS_N };
static const char *const CS_NAME[CS_N] = {"SPORE", "THORN", "HIVE", "CARRION", "VEIL", "RUST", "LITANY", "UNDERTOW",
                                          "WIRE", "MOTH"};
enum { CSRC_PARTNER, CSRC_SIDE, CSRC_CROSS, CSRC_TOTAL };
enum { CLNK_A, CLNK_AND, CLNK_OR, CLNK_XOR };

typedef struct {
    uint32_t seed;               /* what made it: cal_design(kind, seed, path, gen) + cal_measure give it again */
    uint8_t kind;
    uint8_t src[4];              /* each pair's FM source */
    uint8_t link, lfo_sq, gate_pairs, del_src;   /* hyper LFO; its shape; the pairs it gates; the delay's mod */
    int16_t tune[8];             /* each oscillator, from the root: 1/16 semitone */
    int32_t att[4], rel[4];      /* each pair's envelope: ms */
    int32_t sharp[4], mod[4];    /* Q15 */
    int32_t lfo_idx[4];          /* how much the hyper LFO moves each pair's FM depth, Q15 */
    int32_t hold[2];             /* each side: the floor its oscillators hold at while a sensor of it is down */
    int32_t lfo_a, lfo_b;        /* Hz Q16 */
    int32_t gate_depth;          /* Q15 */
    int32_t vib;                 /* vibrato, Q15 of a semitone */
    int32_t del_t[2];            /* each line's time: samples at FS / 2 */
    int32_t del_mod, del_fb, del_mix;   /* Q15 */
    int32_t drive;               /* Q12 */
    int32_t total_fb;            /* Q15 */
    int32_t burst;               /* bursts a second while awake, Q8 */
    int32_t surge;               /* surges a minute while awake, Q8 */
    int32_t drift;               /* how far depth and sharpness wander, Q15 */
    int32_t out;                 /* Q12: the measured level brought to the target */
    /* the hand */
    int32_t touch;               /* fingers landing a second, Q8 (on average: the waits are irregular) */
    int32_t hold_lo, hold_hi;    /* how long a finger stays, ms */
    int32_t tap;                 /* the share of touches that are quick taps, Q15 */
    uint8_t fingers;             /* at most this many down at once */
    uint8_t home;                /* the plates it favours, a bit each */
    uint8_t first;               /* plates it lands on at once, 1 .. 3 */
    uint8_t path;                /* PATH_*: what it was drawn on */
    /* (generation 1 on: fields after here, so generation 0's stay where they were) */
    uint8_t gen;                 /* the generators' generation that drew it */
    uint8_t motif[4];            /* the hand's phrase: the plates it comes back to (generation 1) */
    uint8_t mlen;                /* .. how many (0: no phrase, every plate by chance) */
    uint8_t mfollow;             /* .. how often it follows it, Q8 */
    uint8_t rhythm;              /* .. its touches on a pulse (the phrase's own) rather than at random */
    uint8_t rsv1;
} cal_design_t;

typedef struct {
    uint32_t ph[8], inc[8];
    int32_t env[8];              /* Q23 (Q15 and 8 bits more: a swell of seconds moves less than 1 a sample) */
    uint16_t burst[8];           /* blocks of a burst left */
    uint8_t gate[8];             /* the plates the hand holds down */
    uint16_t ftime[8];           /* blocks each finger stays (0xFFFF: until the key is let go) */
    uint8_t ftap[8];             /* that finger is a quick tap (a fast envelope) */
    uint8_t note[8], nsrc[8], nheld;   /* the keys held (the last on top), and who holds them: 1 keys, 2 loop */
    uint32_t touch_wait;         /* blocks to the next finger */
    int32_t osc[8];              /* each oscillator's last output (Q15) */
    int32_t pair[4];             /* each pair's last output */
    int32_t fb;                  /* the total feedback: the output, saturated, low-passed */
    uint32_t la, lb, vph;        /* the hyper LFO's two, the vibrato */
    int32_t gate_s;              /* the gate, slewed */
    int32_t wd[4], ws[4];        /* the wanderings of depth and sharpness, Q15 */
    int32_t wd_t[4], ws_t[4];
    uint32_t awake;              /* blocks it stays awake */
    uint32_t surge_left;
    int32_t base, base_t;        /* the note it sounds (MIDI note x 16), and where it is going (a quick snap) */
    uint8_t dl[2][CAL_DLN];
    uint32_t dw;
    int32_t dhalf[2], dlast[2];
    uint8_t odd, live;
    uint8_t hush;                /* overload (layers.c): its tail, no key on it, let go in ~30 ms */
    uint8_t mstep;               /* where the hand is in its phrase */
    int8_t mac[NMAC];            /* EDIT's macros (layers.c sets them each block; 0: the design as drawn) */
    tnr_t r;
} cal_t;

static int32_t cal_ex(int32_t ms)            /* a per-block factor: e^(-4.6 x 0.7256 / ms), Q16 */
{
    return c_expneg((int32_t)(218760u / (uint32_t)tn_clamp(ms, 1, 600000)));
}

static inline int32_t cal_dec(uint8_t b) { int32_t m = CAL_MULAW_DEC[b & 0x7Fu]; return b & 0x80u ? -m : m; }
static inline uint8_t cal_enc(int32_t x)
{
    uint32_t a = (uint32_t)(x < 0 ? -x : x);
    if (a > 32767u)
        a = 32767u;
    return (uint8_t)((x < 0 ? 0x80u : 0u) | CAL_MULAW_ENC[a >> 4]);
}

static void cal_init(cal_t *c, uint32_t seed)
{
    memset(c, 0, sizeof *c);
    tnr_seed(&c->r, seed);
    {
        uint32_t i;
        for (i = 0; i < CAL_DLN; i++)
            c->dl[0][i] = c->dl[1][i] = 0;
    }
}

static inline int cal_fingers_down(const cal_t *c)
{
    uint32_t k, n = 0;
    for (k = 0; k < 8u; k++)
        n += c->gate[k] != 0;
    return (int)n;
}
/* a finger lands on plate k: for good (until the key is let go), held a while, or tapped */
static void cal_land(cal_t *c, const cal_design_t *d, uint32_t k, int for_good)
{
    c->gate[k] = 1;
    c->ftap[k] = 0;
    if (for_good)
        c->ftime[k] = 0xFFFFu;
    else if (tnr_q15(&c->r) < d->tap) {
        c->ftap[k] = 1;
        c->ftime[k] = (uint16_t)tnr_in(&c->r, 28, 340);           /* 20 .. 250 ms */
    } else
        c->ftime[k] = (uint16_t)tn_clamp(tnr_in(&c->r, d->hold_lo, d->hold_hi) * 1378 / 1000, 30, 0xFFFE);
}
/* a plate for the next finger: the next of its phrase, if it has one, more often than not (now and then a
 * neighbour instead: a variation); else one it favours more often than not; never one already down */
static int32_t cal_pick(cal_t *c, const cal_design_t *d)
{
    uint32_t tries, k;
    if (d->mlen && (tnr_next(&c->r) & 255u) < d->mfollow) {
        k = d->motif[c->mstep++ % d->mlen] & 7u;
        if (tnr_chance(&c->r, 12))
            k ^= 1u;                                  /* (the plate beside it) */
        if (!c->gate[k])
            return (int32_t)k;
    }
    for (tries = 0; tries < 12u; tries++) {
        k = (uint32_t)tnr_below(&c->r, 8);
        if (c->gate[k])
            continue;
        if (tries < 6u && !((d->home >> k) & 1u) && tnr_chance(&c->r, 60))
            continue;
        return (int32_t)k;
    }
    return -1;
}
/* EDIT's macros on CALIGULA: EDGE (the oscillators from triangles to squares), DEPTH (how deep the pairs modulate
 * each other), CHAOS (the total feedback and the drive) or, for the gentler species, ECHO (the delay's mix and
 * feedback), and HAND (how busy the hand is: its touches and the bursts) or, for the gated ones, PULSE (the hyper
 * LFO's speed) */
static inline int cal_echoes(uint32_t kind)
{
    return kind == CS_SPORE || kind == CS_VEIL || kind == CS_LITANY || kind == CS_MOTH;
}
static inline int cal_pulses(uint32_t kind) { return kind == CS_HIVE || kind == CS_MOTH || kind == CS_WIRE; }
static const char *cal_mac_name(const cal_design_t *d, uint32_t j)
{
    return j == 0u ? "WAVEFORM" : j == 1u ? "MOD DEPTH" : j == 2u ? (cal_echoes(d->kind) ? "DELAY" : "FEEDBACK")
                                                                  : (cal_pulses(d->kind) ? "GATE RATE" : "TOUCHES");
}
/* 2^(m / MAC_MAX x oct), Q16 */
static inline int32_t cal_mac_exp(int32_t m, int32_t oct_q16) { return (int32_t)c_exp2(m * (oct_q16 / MAC_MAX)); }

/* the wait to the next finger: irregular, around 1 / touch (exponential: -ln u / rate) */
static uint32_t cal_wait(cal_t *c, const cal_design_t *d)
{
    int32_t mean = (int32_t)(1378u * 256u / (uint32_t)tn_clamp(d->touch, 16, 256 * 40));   /* blocks */
    if (c->mac[3] && !cal_pulses(d->kind))            /* HAND: busier (shorter waits) or calmer */
        mean = tn_clamp(c16(mean, cal_mac_exp(-c->mac[3], R16(1.5))), 4, 1378 * 20);
    if (d->rhythm && d->mlen) {                       /* on the phrase's pulse: long, short, ... a little loose */
        static const uint8_t PULSE[4] = {2, 1, 1, 4};   /* x mean / 2 */
        int32_t w = mean * PULSE[c->mstep % d->mlen] / 2;
        return (uint32_t)tn_clamp(w + c15(w, tnr_bi(&c->r) / 6), 8, 1378 * 20);
    }
    int32_t ln = (int32_t)(((int64_t)(R16(15.0) - c_log2((uint32_t)tnr_in(&c->r, 64, Q15))) * 45426) >> 16);
    return (uint32_t)tn_clamp(c16(mean, ln), 8, 1378 * 20);
}

/* a key (or the loop: who 2) down on the note: it sounds there; from silence, the hand lands */
static void cal_note_on(cal_t *c, const cal_design_t *d, uint32_t note, uint32_t who)
{
    uint32_t k, n;
    int fresh = !c->nheld;
    for (k = 0; k < c->nheld; k++)                        /* (already held: to the top) */
        if (c->note[k] == note && c->nsrc[k] == who) {
            for (; k + 1u < c->nheld; k++) {
                c->note[k] = c->note[k + 1u];
                c->nsrc[k] = c->nsrc[k + 1u];
            }
            c->nheld--;
            break;
        }
    if (c->nheld == 8u) {
        for (k = 0; k + 1u < 8u; k++) {
            c->note[k] = c->note[k + 1u];
            c->nsrc[k] = c->nsrc[k + 1u];
        }
        c->nheld--;
    }
    c->note[c->nheld] = (uint8_t)note;
    c->nsrc[c->nheld++] = (uint8_t)who;
    c->base_t = (int32_t)note * 16;
    c->live = 1;
    c->awake = 1;
    c->hush = 0;
    if (fresh) {
        c->base = c->base_t;
        n = d->first ? d->first : 1u;
        for (k = 0; k < n; k++) {
            int32_t p = cal_pick(c, d);
            if (p >= 0)
                cal_land(c, d, (uint32_t)p, k == 0u);     /* the first for good: it always sounds */
        }
        c->touch_wait = cal_wait(c, d);
    }
}
/* everything the hand holds let go: the organism rings out */
static void cal_lift(cal_t *c)
{
    memset(c->gate, 0, sizeof c->gate);
    memset(c->burst, 0, sizeof c->burst);
    c->awake = 0;
    c->surge_left = 0;
}
static void cal_note_off(cal_t *c, uint32_t note, uint32_t who)
{
    uint32_t k;
    for (k = 0; k < c->nheld; k++)
        if (c->note[k] == note && c->nsrc[k] == who) {
            for (; k + 1u < c->nheld; k++) {
                c->note[k] = c->note[k + 1u];
                c->nsrc[k] = c->nsrc[k + 1u];
            }
            c->nheld--;
            if (c->nheld)
                c->base_t = (int32_t)c->note[c->nheld - 1u] * 16;   /* back to the key still held */
            else
                cal_lift(c);
            return;
        }
}
/* every note one holder holds (the loop, stopped), let go */
static void cal_release(cal_t *c, uint32_t who)
{
    uint32_t k = 0;
    while (k < c->nheld) {
        if (c->nsrc[k] == who)
            cal_note_off(c, c->note[k], who);
        else
            k++;
    }
}

/* the hand, a block: fingers lift when their time is up, others land (never more than it has, never none) */
static void cal_hand(cal_t *c, const cal_design_t *d)
{
    uint32_t k;
    int down;
    for (k = 0; k < 8u; k++)
        if (c->gate[k] && c->ftime[k] != 0xFFFFu && !--c->ftime[k])
            c->gate[k] = 0;
    down = cal_fingers_down(c);
    if (!down) {                                          /* (never none: one lands at once) */
        int32_t p = cal_pick(c, d);
        if (p >= 0)
            cal_land(c, d, (uint32_t)p, 0);
    }
    if (c->touch_wait && --c->touch_wait)
        return;
    c->touch_wait = cal_wait(c, d);
    if (down < d->fingers) {
        int32_t p = cal_pick(c, d);
        if (p >= 0)
            cal_land(c, d, (uint32_t)p, 0);
    } else {                                              /* all down: one lifts (not the last) */
        for (k = 0; k < 8u; k++)
            if (c->gate[k] && tnr_chance(&c->r, 40)) {
                c->gate[k] = 0;
                break;
            }
    }
}

/* the hyper LFO: 0 .. Q15 (a gate when square), from its two */
static int32_t cal_hyper(cal_t *c, const cal_design_t *d)
{
    int32_t a, b;
    if (d->lfo_sq) {
        a = c->la < 0x80000000u ? Q15 : 0;
        b = c->lb < 0x80000000u ? Q15 : 0;
    } else {
        a = (int32_t)(c->la < 0x80000000u ? c->la >> 16 : (0xFFFFFFFFu - c->la) >> 16);
        b = (int32_t)(c->lb < 0x80000000u ? c->lb >> 16 : (0xFFFFFFFFu - c->lb) >> 16);
    }
    switch (d->link) {
    case CLNK_AND: return c15(a, b);
    case CLNK_OR: return a > b ? a : b;
    case CLNK_XOR: return c_abs(a - b);
    default: return a;
    }
}

/* one block (CTL samples), Q15 into out; 0 when it has gone quiet for good */
static int cal_render(cal_t *c, const cal_design_t *d, int32_t *out)
{
    uint32_t i, k;
    int32_t h, gate, dmod_lfo, sharp_drv[4], depth[4], gp, total_fb = d->total_fb, drive = d->drive;
    int32_t del_fb = d->del_fb, del_mix = d->del_mix;
    int32_t env_t[8], env_k[8], denv[8], env_e[8], del_tq[2];
    int any = 0;
    if (!c->live)
        return 0;
    if (c->mac[2]) {                                      /* ECHO: the delay wetter and longer; CHAOS: feedback, drive */
        if (cal_echoes(d->kind)) {
            del_mix = tn_clamp(del_mix + c->mac[2] * (LV(0.45) / MAC_MAX), 0, LV(0.9));
            del_fb = tn_clamp(del_fb + c->mac[2] * (LV(0.3) / MAC_MAX), 0, LV(0.85));
        } else {
            total_fb = tn_clamp(total_fb + c->mac[2] * (LV(0.45) / MAC_MAX), 0, LV(0.92));
            drive = c->mac[2] > 0 ? drive + c->mac[2] * (IX(4.0) / MAC_MAX)
                                  : IX(1.0) + c15(drive - IX(1.0), (MAC_MAX + c->mac[2]) * (Q15 / MAC_MAX));
        }
    }
    /* the hyper LFO and what it moves */
    {
        int32_t pul = c->mac[3] && cal_pulses(d->kind) ? cal_mac_exp(c->mac[3], R16(1.5)) : Q16;   /* PULSE */
        c->la += (uint32_t)(((uint64_t)(uint32_t)c16(d->lfo_a, pul) * 3116605u) >> 16);   /* Hz Q16 -> a block's step */
        c->lb += (uint32_t)(((uint64_t)(uint32_t)c16(d->lfo_b, pul) * 3116605u) >> 16);
    }
    h = cal_hyper(c, d);
    gate = d->lfo_sq ? h : (h > Q15 / 2 ? Q15 : 0);
    c->gate_s += (gate - c->gate_s) >> 2;                 /* (a few ms: no clicks) */
    dmod_lfo = h - Q15 / 2;
    /* while a key is held: the hand, the wandering, the bursts, the surges */
    if (c->awake && c->nheld) {
        cal_hand(c, d);
        for (k = 0; k < 4u; k++) {
            if ((tnr_next(&c->r) & 1023u) == 0u) {         /* a new place to wander to, now and then */
                c->wd_t[k] = c15(tnr_bi(&c->r), d->drift);
                c->ws_t[k] = c15(tnr_bi(&c->r), d->drift);
            }
        }
        if (tnr_q15(&c->r) < (c16(d->burst, c->mac[3] && !cal_pulses(d->kind) ? cal_mac_exp(c->mac[3], R16(1.5)) : Q16) * 95) >> 10) {
            /* (bursts: Q8 a second -> a block's chance, Q15; HAND makes them more or fewer) */
            k = (uint32_t)tnr_below(&c->r, 8);
            c->burst[k] = (uint16_t)tnr_in(&c->r, 20, 520);   /* 15 .. 380 ms */
        }
        if (!c->surge_left && tnr_q15(&c->r) < (d->surge * 13) >> 13)   /* surges: Q8 a minute -> a block's, Q15 */
            c->surge_left = (uint32_t)tnr_in(&c->r, 400, 2800);   /* 0.3 .. 2 s */
    }
    for (k = 0; k < 4u; k++) {
        c->wd[k] += (c->wd_t[k] - c->wd[k]) >> 9;
        c->ws[k] += (c->ws_t[k] - c->ws[k]) >> 9;
        sharp_drv[k] = IX(1.0) + c15(tn_clamp(d->sharp[k] + c->ws[k] + c->mac[0] * (LV(0.7) / MAC_MAX), 0, Q15), IX(7.0));
        depth[k] = tn_clamp(d->mod[k] + c->wd[k] + c->mac[1] * (LV(0.6) / MAC_MAX), 0, Q15);
        depth[k] = c15(depth[k], Q15 - c15(d->lfo_idx[k], Q15 - h));   /* the hyper LFO opens and closes it */
    }
    if (c->surge_left) {                                  /* a surge: feedback and drive up, then back */
        int32_t s = c->surge_left > 200u ? Q15 : (int32_t)c->surge_left * (Q15 / 200);
        c->surge_left--;
        total_fb = total_fb + c15(s, LV(0.85) - total_fb);
        drive = drive + c15(s, IX(8.0));
    }
    c->base += (c->base_t - c->base) / 2;                 /* a new note: a quick snap, not a glide */
    c->vph += 27000000u;                                  /* the vibrato: ~5.5 Hz, small */
    {
        uint32_t j;
        int32_t v16 = (c15(c_sin(c->vph), d->vib) * 16) >> 15;
        for (j = 0; j < 8u; j++)
            c->inc[j] = pitch_inc((uint32_t)tn_clamp(c->base + d->tune[j] + v16, 0, 2047));   /* (Felucca's takes 0..2047 only) */
    }
    /* the envelopes: towards 1 (a sensor, a burst, a side's hold) or 0, slow or fast */
    for (k = 0; k < 8u; k++) {
        uint32_t p = k >> 1, side = k >> 2;
        int on = c->gate[k] || c->burst[k];
        int32_t floor_ = 0;
        if (c->burst[k])
            c->burst[k]--;
        if (!on) {                                       /* a side's hold: the others of a side touched */
            uint32_t j;
            for (j = side * 4u; j < side * 4u + 4u; j++)
                if (c->gate[j])
                    floor_ = d->hold[side];
        }
        env_t[k] = (on ? Q15 : floor_) << 8;
        env_k[k] = c->burst[k] || (c->gate[k] && c->ftap[k]) ? cal_ex(8)
                   : env_t[k] > c->env[k] ? cal_ex(d->att[p]) : cal_ex(c->hush ? 30 : d->rel[p]);
        {
            int32_t e1 = env_t[k] + c16(c->env[k] - env_t[k], env_k[k]);
            if (c_abs(e1 - env_t[k]) < 32 << 8)           /* (-60 dB: there) */
                e1 = env_t[k];
            denv[k] = (e1 - c->env[k]) / (int32_t)CTL;
            env_e[k] = e1;
        }
        if (c->env[k] || denv[k] || env_t[k])
            any = 1;
    }
    if (!any && !c->awake && c_abs(c->dlast[0]) < 16 && c_abs(c->dlast[1]) < 16 && c_abs(c->fb) < 16) {
        c->live = 0;
        for (i = 0; i < CTL; i++)
            out[i] = 0;
        return 0;
    }
    gp = Q15 - c15(d->gate_depth, Q15 - c->gate_s);    /* the gated pairs' level now */
    {   /* the delay's sweep by the hyper LFO: once a block (warped by the voices, it is worked out a sample) */
        int32_t m = c15(dmod_lfo, d->del_mod);
        for (k = 0; k < 2u; k++)
            del_tq[k] = (d->del_t[k] << 8) + c15(m, d->del_t[k] << 7);
    }
    for (i = 0; i < CTL; i++) {
        int32_t y = 0, s, mod_in[4], dy;
        for (k = 0; k < 4u; k++) {                        /* each pair's source, a sample late */
            switch (d->src[k]) {
            case CSRC_SIDE: mod_in[k] = c->pair[k ^ 1u]; break;
            case CSRC_CROSS: mod_in[k] = c->pair[k ^ 2u]; break;
            case CSRC_TOTAL: mod_in[k] = c->fb; break;
            default: mod_in[k] = 0; break;               /* the partner: below */
            }
        }
        for (k = 0; k < 4u; k++) {
            int32_t pa = 0;
            uint32_t j;
            for (j = k * 2u; j < k * 2u + 2u; j++) {
                int32_t m, t, e;
                uint32_t inc = c->inc[j];
                c->env[j] += denv[j];
                e = c->env[j] >> 8;
                if (!e) {
                    c->osc[j] = 0;
                    continue;
                }
                m = d->src[k] == CSRC_PARTNER ? c->osc[j ^ 1u] : mod_in[k];
                m = c15(m, depth[k]);                  /* FM: the increment x (1 + m), m within +-0.95 */
                m = tn_clamp(m, -31130, 31130);
                inc = (uint32_t)((int64_t)inc + (((int64_t)inc * m) >> 15));
                c->ph[j] += inc;
                t = (int32_t)(c->ph[j] >> 16);            /* a triangle, -Q15 .. Q15 */
                t = (t < 32768 ? t : 65535 - t) * 2 - Q15;
                t = c_tanh(c12(t, sharp_drv[k]));    /* pushed towards a square */
                c->osc[j] = t;
                pa += c15(t, e);
            }
            pa >>= 1;
            if ((d->gate_pairs >> k) & 1u)
                pa = c15(pa, gp);
            c->pair[k] = pa;
            y += pa;
        }
        y >>= 1;
        /* the delay: two lines at FS / 2, swept by the hyper LFO or warped by the upper pairs */
        {
            int32_t mod = d->del_src ? c15((c->pair[2] + c->pair[3]) >> 1, d->del_mod) : 0;
            for (k = 0; k < 2u; k++) {
                int32_t tq = d->del_src ? (d->del_t[k] << 8) + c15(mod, d->del_t[k] << 7) : del_tq[k];   /* Q8 */
                int32_t ti = tq >> 8, fr = tq & 255, r0, r1, a0, a1;
                ti = tn_clamp(ti, 2, (int32_t)CAL_DLN - 3);
                r0 = (int32_t)c->dw - ti;
                if (r0 < 0)
                    r0 += CAL_DLN;
                r1 = r0 - 1 < 0 ? (int32_t)CAL_DLN - 1 : r0 - 1;
                a0 = cal_dec(c->dl[k][r0]);
                a1 = cal_dec(c->dl[k][r1]);
                c->dlast[k] = a0 + (((a1 - a0) * fr) >> 8);
            }
            if (c->odd) {
                for (k = 0; k < 2u; k++)
                    c->dl[k][c->dw] = cal_enc((c->dhalf[k] + y + c15(c->dlast[k ^ 1u], del_fb)) >> 1);
                if (++c->dw >= CAL_DLN)
                    c->dw = 0;
            } else
                for (k = 0; k < 2u; k++)
                    c->dhalf[k] = y + c15(c->dlast[k ^ 1u], del_fb);
            c->odd ^= 1u;
            dy = (c->dlast[0] + c->dlast[1]) >> 1;
            y += c15(dy - y, del_mix);
        }
        /* the drive, and the total feedback (the output, saturated, low-passed, back into the modulation) */
        s = c_tanh(c12(y, drive));
        c->fb += (c15(s, total_fb) - c->fb) >> 3;
        out[i] = c12(s, d->out);
    }
    for (k = 0; k < 8u; k++)
        c->env[k] = env_e[k];                            /* (exactly where the block was going: never stuck short) */
    return 1;
}

/* ------------------------------------------------------------- designs --- */
/* the intervals a species tunes its eight oscillators to, from the root, semitones */
#define CSET_N1 10u              /* the tunings of generation 1 (generation 0: the first six) */
static const int8_t CAL_SETS[CSET_N1][8] = {
    {0, 0, 12, 12, 7, 7, 19, 24},        /* pillars: root, octave, fifth */
    {0, 1, 12, 13, -12, -11, 7, 8},      /* clusters: each a semitone off itself */
    {-12, -12, 0, 0, -24, -24, 7, 12},   /* the depths */
    {0, 0, 7, 7, 12, 19, 24, 31},        /* the spectrum: harmonics, roughly */
    {0, 0, 0, 12, 12, 12, -12, 7},       /* unisons, beating */
    {0, 6, 12, 18, -12, -6, 7, 13},      /* tritones */
    /* (generation 1) */
    {0, 0, 5, 5, 12, 12, 17, 24},        /* fourths */
    {0, 0, 3, 3, 7, 7, 10, 12},          /* a minor seventh: melancholy */
    {-12, -12, 0, 0, 7, 7, 14, 19},      /* open fifths, stacked */
    {0, 0, 0, 0, 12, 12, -12, 7},        /* a quarter-tone cluster (the odd ones a quarter tone up) */
};

/* the species' and the tunings' weights on each path (the open path: all alike) */
static const uint8_t CS_W[3][CS_N0] = {{1, 1, 1, 1, 1, 1}, {4, 0, 0, 2, 4, 1}, {1, 3, 3, 2, 0, 3}};
static const uint8_t CSET_W[3][6] = {{1, 1, 1, 1, 1, 1}, {3, 1, 3, 2, 3, 0}, {1, 3, 1, 1, 1, 3}};
/* generation 1: ten species, ten tunings */
static const uint8_t CS_W1[3][CS_N] = {{1, 1, 1, 1, 1, 1, 1, 1, 1, 1}, {4, 0, 0, 2, 4, 1, 4, 3, 0, 2},
                                       {1, 3, 3, 2, 0, 3, 0, 1, 4, 2}};
static const uint8_t CSET_W1[3][CSET_N1] = {{1, 1, 1, 1, 1, 1, 1, 1, 1, 1}, {3, 1, 3, 2, 3, 0, 2, 3, 3, 1},
                                            {1, 3, 1, 1, 1, 3, 1, 0, 1, 3}};

/* generation 1: the four new species made what they are; a phrase for the hand; a bed that never goes; no harsh
 * pair on AMBIENT */
static void cal_care1(cal_design_t *d, uint32_t kind, uint32_t path, tnr_t *r)
{
    uint32_t k;
    switch (kind) {
    case CS_LITANY:                                   /* a slow choir: unisons beating, nothing sharp */
        for (k = 0; k < 4u; k++) {
            d->att[k] = tnr_in(r, 800, 3000);
            d->rel[k] = tnr_in(r, 4000, 9000);
            d->sharp[k] = tnr_in(r, 0, LV(0.2));
            d->mod[k] = tnr_in(r, 0, LV(0.25));
        }
        d->hold[0] = tnr_in(r, LV(0.3), LV(0.6));
        d->hold[1] = tnr_in(r, LV(0.3), LV(0.6));
        d->gate_pairs = 0;
        d->lfo_a = tnr_in(r, H16(0.05), H16(0.4));
        d->burst = tnr_in(r, 0, 128);
        d->surge = tnr_in(r, 0, 256);
        d->drive = tnr_in(r, IX(1.0), IX(1.5));
        d->total_fb = tnr_in(r, LV(0.05), LV(0.25));
        d->del_mix = tnr_in(r, LV(0.2), LV(0.4));
        d->touch = tnr_in(r, 40, 110);
        d->hold_lo = 3000, d->hold_hi = 9000, d->tap = 0, d->fingers = (uint8_t)tnr_in(r, 3, 4);
        break;
    case CS_UNDERTOW:                                 /* deep, slow, the feedback and the delay pulling it under */
        for (k = 0; k < 4u; k++) {
            d->att[k] = tnr_in(r, 400, 2500);
            d->rel[k] = tnr_in(r, 3000, 9000);
            d->sharp[k] = tnr_in(r, LV(0.2), LV(0.5));
        }
        d->total_fb = tnr_in(r, LV(0.4), LV(0.75));
        d->del_src = 1;
        d->del_mod = tnr_in(r, LV(0.15), LV(0.4));
        d->del_fb = tnr_in(r, LV(0.5), LV(0.75));
        d->drive = tnr_in(r, IX(1.5), IX(3.0));
        d->surge = tnr_in(r, 256 * 2, 256 * 5);
        d->burst = tnr_in(r, 0, 128);
        d->touch = tnr_in(r, 50, 120);
        d->hold_lo = 2000, d->hold_hi = 8000, d->tap = LV(0.05), d->fingers = (uint8_t)tnr_in(r, 2, 3);
        break;
    case CS_WIRE:                                     /* high, sharp, a quick hand tapping */
        for (k = 0; k < 4u; k++) {
            d->att[k] = tnr_in(r, 5, 60);
            d->rel[k] = tnr_in(r, 80, 600);
            d->sharp[k] = tnr_in(r, LV(0.7), Q15);
            d->mod[k] = tnr_in(r, LV(0.6), Q15);
        }
        d->lfo_a = tnr_in(r, H16(3.0), H16(11.0));
        d->lfo_sq = 1;
        d->gate_pairs = (uint8_t)(1 + tnr_below(r, 14));
        d->gate_depth = tnr_in(r, LV(0.6), Q15);
        d->burst = tnr_in(r, 256 * 3, 256 * 8);
        d->touch = tnr_in(r, 1000, 2500);
        d->hold_lo = 40, d->hold_hi = 300, d->tap = LV(0.8), d->fingers = (uint8_t)tnr_in(r, 4, 6);
        break;
    case CS_MOTH:                                     /* soft wings: triangles fluttering through the gates */
        for (k = 0; k < 4u; k++) {
            d->sharp[k] = tnr_in(r, 0, LV(0.3));
            d->mod[k] = tnr_in(r, LV(0.2), LV(0.5));
        }
        d->lfo_a = tnr_in(r, H16(1.5), H16(6.0));
        d->lfo_sq = 1;
        d->gate_pairs = (uint8_t)(3 + tnr_below(r, 12));
        d->gate_depth = tnr_in(r, LV(0.5), LV(0.9));
        d->burst = tnr_in(r, 128, 512);
        d->touch = tnr_in(r, 200, 500);
        d->hold_lo = 300, d->hold_hi = 1500, d->tap = LV(0.3), d->fingers = 3;
        break;
    default:
        break;
    }
    if (kind >= CS_N0)
        d->lfo_b = c16(d->lfo_a, tnr_in(r, R16(0.37), R16(2.71)));
    /* a phrase: two to four plates it comes back to, sometimes on a pulse (always for the new species but WIRE) */
    if ((kind >= CS_N0 && kind != CS_WIRE) || tnr_chance(r, 50)) {
        d->mlen = (uint8_t)tnr_in(r, 2, 4);
        for (k = 0; k < 4u; k++)
            d->motif[k] = (uint8_t)tnr_below(r, 8);
        d->mfollow = (uint8_t)tnr_in(r, 150, 230);
        d->rhythm = (uint8_t)(kind == CS_MOTH || tnr_chance(r, 45));
    }
    if ((d->gate_pairs & 15u) == 15u)                /* a pair the gates never close on: the bed */
        d->gate_pairs = (uint8_t)(15u & ~(1u << tnr_below(r, 4)));
    if (path == PATH_AMBIENT)                         /* sharp and deeply modulated together grates */
        for (k = 0; k < 4u; k++)
            if (d->sharp[k] > LV(0.5) && d->mod[k] > LV(0.5))
                d->mod[k] = LV(0.5);
}

static void cal_design(cal_design_t *d, int32_t kind, uint32_t seed, uint32_t path, uint32_t gen)
{
    tnr_t rr, *r = &rr;
    uint32_t k, set;
    path = path < PATH_N ? path : PATH_OPEN;
    tnr_seed(r, seed ^ 0xCA11u);
    {   /* (the family drawn always, a family given or not: the seed and the family then make the sound again, however
         * the family was come to -- SHIFT + PRESETS, a preset, a session) */
        int32_t drawn = gen == 0u ? (path == PATH_OPEN ? tnr_below(r, CS_N0) : (int32_t)tnr_weighted(r, CS_W[path], CS_N0))
                                  : (int32_t)tnr_weighted(r, CS_W1[path], CS_N);
        if (kind < 0 || kind >= CS_N)
            kind = drawn;
    }
    memset(d, 0, sizeof *d);
    d->seed = seed;
    d->kind = (uint8_t)kind;
    d->path = (uint8_t)path;
    d->gen = (uint8_t)gen;
    /* the tuning: a set of intervals from the root, each pair detuned against itself (it beats) */
    if (gen == 0u)
        set = path == PATH_OPEN ? (uint32_t)tnr_below(r, 6) : tnr_weighted(r, CSET_W[path], 6);
    else if (kind == CS_LITANY)
        set = tnr_chance(r, 50) ? 4u : tnr_chance(r, 50) ? 0u : 7u;   /* unisons, pillars, the minor seventh */
    else if (kind == CS_UNDERTOW)
        set = tnr_chance(r, 50) ? 2u : 8u;                            /* the depths, open fifths */
    else if (kind == CS_WIRE)
        set = tnr_chance(r, 40) ? 1u : tnr_chance(r, 50) ? 5u : 9u;   /* clusters, tritones, quarter tones */
    else
        set = tnr_weighted(r, CSET_W1[path], CSET_N1);
    for (k = 0; k < 8u; k++) {
        int32_t semis = CAL_SETS[set][k], cents;
        if (kind == CS_CARRION || kind == CS_SPORE || kind == CS_UNDERTOW)
            semis -= 12;
        if (kind == CS_WIRE)
            semis += 12;
        cents = (k & 1u) ? tnr_in(r, 3, kind == CS_THORN || kind == CS_RUST ? 40 : 18) : tnr_in(r, -4, 4);
        if (tnr_chance(r, 50))
            cents = -cents;
        d->tune[k] = (int16_t)(semis * 16 + cents * 16 / 100 + (set == 9u && (k & 1u) ? 8 : 0));
    }
    for (k = 0; k < 4u; k++) {
        int slow = tnr_chance(r, kind == CS_HIVE || kind == CS_THORN ? 30 : 75);
        d->att[k] = slow ? tnr_in(r, 200, 3000) : tnr_in(r, 5, 100);
        d->rel[k] = slow ? tnr_in(r, 2000, 9000) : tnr_in(r, 80, 900);
        d->sharp[k] = tnr_in(r, 0, kind == CS_VEIL ? LV(0.25) : kind == CS_THORN || kind == CS_RUST ? Q15 : LV(0.7));
        d->mod[k] = tnr_in(r, kind == CS_VEIL ? 0 : LV(0.1), kind == CS_VEIL ? LV(0.3) : kind == CS_THORN ? Q15 : LV(0.75));
        d->src[k] = (uint8_t)tnr_below(r, 4);
        d->lfo_idx[k] = tnr_in(r, 0, LV(0.9));
    }
    d->hold[0] = tnr_chance(r, 60) ? tnr_in(r, LV(0.15), LV(0.6)) : 0;
    d->hold[1] = tnr_chance(r, 60) ? tnr_in(r, LV(0.15), LV(0.6)) : 0;
    /* the hyper LFO: slow and breathing, or quick and rhythmic (the hive), the two never in step */
    if (kind == CS_HIVE || (kind == CS_RUST && tnr_chance(r, 50))) {
        d->lfo_a = tnr_in(r, H16(2.0), H16(11.0));
        d->lfo_sq = 1;
        d->gate_pairs = (uint8_t)(1 + tnr_below(r, 15));
        d->gate_depth = tnr_in(r, LV(0.6), Q15);
    } else {
        d->lfo_a = tnr_in(r, H16(0.05), H16(1.5));
        d->lfo_sq = (uint8_t)tnr_chance(r, 35);
        d->gate_pairs = (uint8_t)(tnr_chance(r, 30) ? 1 + tnr_below(r, 15) : 0);
        d->gate_depth = tnr_in(r, LV(0.3), LV(0.9));
    }
    d->lfo_b = c16(d->lfo_a, tnr_in(r, R16(0.37), R16(2.71)));   /* (never a whole ratio, nearly) */
    d->link = (uint8_t)tnr_below(r, 4);
    d->vib = tnr_in(r, 0, LV(0.04));
    /* the delay: a chorus, a flanger, a warp */
    d->del_t[0] = tnr_in(r, 20, 700);
    d->del_t[1] = tnr_in(r, 20, 700);
    d->del_src = (uint8_t)tnr_chance(r, kind == CS_CARRION || kind == CS_RUST ? 60 : 25);
    d->del_mod = d->del_src ? tnr_in(r, LV(0.05), LV(0.4)) : tnr_in(r, LV(0.02), LV(0.15));
    d->del_fb = tnr_in(r, LV(0.1), kind == CS_CARRION ? LV(0.8) : LV(0.6));
    d->del_mix = tnr_in(r, LV(0.1), LV(0.55));
    d->drive = tnr_in(r, IX(1.0), kind == CS_THORN || kind == CS_RUST || kind == CS_CARRION ? IX(6.0) : IX(2.0));
    d->total_fb = tnr_in(r, LV(0.05), kind == CS_CARRION || kind == CS_THORN ? LV(0.9) : LV(0.5));
    /* its life of its own */
    d->burst = kind == CS_HIVE || kind == CS_THORN ? tnr_in(r, 256, 256 * 5) : tnr_in(r, 0, 256 * 2);
    d->surge = kind == CS_CARRION || kind == CS_RUST ? tnr_in(r, 256 * 2, 256 * 10) : tnr_in(r, 0, 256 * 3);
    d->drift = tnr_in(r, LV(0.1), LV(0.6));
    d->out = IX(1.0);
    /* the hand: how a player of this species would touch the plates */
    switch (kind) {
    case CS_SPORE:
        d->touch = tnr_in(r, 50, 160);            /* 0.2 .. 0.6 a second */
        d->hold_lo = 2000, d->hold_hi = 8000, d->tap = LV(0.05), d->fingers = (uint8_t)tnr_in(r, 2, 4);
        break;
    case CS_THORN:
        d->touch = tnr_in(r, 380, 1000);
        d->hold_lo = 200, d->hold_hi = 1500, d->tap = LV(0.4), d->fingers = (uint8_t)tnr_in(r, 3, 5);
        break;
    case CS_HIVE:
        d->touch = tnr_in(r, 770, 2050);
        d->hold_lo = 50, d->hold_hi = 400, d->tap = LV(0.7), d->fingers = 4;
        break;
    case CS_CARRION:
        d->touch = tnr_in(r, 80, 260);
        d->hold_lo = 1000, d->hold_hi = 6000, d->tap = LV(0.15), d->fingers = 3;
        break;
    case CS_VEIL:
        d->touch = tnr_in(r, 50, 130);
        d->hold_lo = 3000, d->hold_hi = 10000, d->tap = 0, d->fingers = (uint8_t)tnr_in(r, 2, 3);
        break;
    default:   /* RUST */
        d->touch = tnr_in(r, 260, 770);
        d->hold_lo = 300, d->hold_hi = 3000, d->tap = LV(0.3), d->fingers = 4;
        break;
    }
    d->home = 0;
    for (k = tnr_in(r, 1, 3); k; k--)
        d->home |= (uint8_t)(1u << tnr_below(r, 8));
    d->first = (uint8_t)tnr_in(r, 1, 3);
    if (gen >= 1u)
        cal_care1(d, (uint32_t)kind, path, r);
    if (path == PATH_AMBIENT) {
        for (k = 0; k < 4u; k++) {
            if (d->att[k] < 200 && tnr_chance(r, 60)) {   /* most pairs swell */
                d->att[k] = tnr_in(r, 300, 2500);
                d->rel[k] = tnr_in(r, 2500, 9000);
            }
            d->sharp[k] = c15(d->sharp[k], LV(0.6));
        }
        d->drive = tn_clamp(d->drive, IX(1.0), IX(2.5));
        d->total_fb = c15(d->total_fb, LV(0.75));
        d->burst = c15(d->burst, LV(0.4));
        d->surge = c15(d->surge, LV(0.4));
        d->touch = c15(d->touch, LV(0.7));
        d->hold_lo += d->hold_lo / 2;
        d->hold_hi += d->hold_hi / 2;
        d->tap = c15(d->tap, LV(0.5));
    } else if (path == PATH_EXP) {
        for (k = 0; k < 4u; k++)
            d->sharp[k] = tn_clamp(d->sharp[k], LV(0.3), Q15);
        d->drive = tn_clamp(d->drive + IX(1.0), IX(1.0), IX(7.0));
        d->burst += d->burst / 2 + 128;
        d->surge += d->surge / 2;
        d->touch += d->touch / 3;
    }
}


/* ------------------------------------------------------- Felucca's engine --- */
static const char *const N_CAL_SPEC[CS_N] = {"SPORE", "THORN", "HIVE", "CARRION", "VEIL", "RUST", "LITANY", "UNDRTOW",
                                             "WIRE", "MOTH"};
static const char *const N_CAL_PATH[PATH_N] = {"OPEN", "AMB", "EXP"};
static cal_design_t cal_des[NPART][2] __attribute__((section(".pool")));   /* each part's design, two copies: the audio reads cal_cur's */
static volatile uint8_t cal_cur[NPART];
static volatile uint32_t cal_key[NPART];           /* SPEC SEED VAR PATH it was drawn from (0: none yet) */
ENG_MEM_FITS("CALIGULA", sizeof(cal_t));

static uint32_t cal_key_of(const track_t *t)
{
    return 1u << 24 | ((uint32_t)t->p[P_E0] & 15u) | ((uint32_t)t->p[P_E1] & 127u) << 4 |
           ((uint32_t)t->p[P_E2] & 127u) << 11 | ((uint32_t)t->p[P_E3] & 3u) << 18;
}
static const cal_design_t *cal_d(const track_t *t)
{
    uint32_t p = (uint32_t)(t - trk) % NPART;
    return &cal_des[p][cal_cur[p] & 1u];
}
/* the part's design for SPEC SEED VAR PATH, drawn when they changed (the block hook: before the voices, so a sound
 * load, MOTION or MIDI on them is heard at once; a draw is cheap, the level's measurement is the main loop's) */
static void cal_block(track_t *t)
{
    uint32_t p = (uint32_t)(t - trk) % NPART, key = cal_key_of(t), s, k;
    if (key == cal_key[p])
        return;
    s = (cal_cur[p] & 1u) ^ 1u;
    cal_design(&cal_des[p][s], (int32_t)((uint32_t)t->p[P_E0] % CS_N),
               ((uint32_t)t->p[P_E1] & 127u) << 7 | ((uint32_t)t->p[P_E2] & 127u), (uint32_t)t->p[P_E3] % PATH_N, CAL_GEN);
    for (k = 0; k < 4u; k++)                           /* Felucca: tails at most 6 s to -40 dB (Tonitor's go to 9 s): */
        cal_des[p][s].rel[k] = tn_clamp(cal_des[p][s].rel[k], 1, 6000);   /* a part's voice ends within 12 s */
    cal_des[p][s].out = IX(1.0);                       /* (until measured: cal_poll) */
    cal_cur[p] = (uint8_t)s;
    cal_key[p] = key;
}
static cal_t *cal_of(track_t *t) { return (cal_t *)ENG_MEM((uint32_t)(t - trk) % NPART); }

static void cal_note_on_v(track_t *t, voice_t *v)
{
    cal_t *c = cal_of(t);
    cal_note_on(c, cal_d(t), v->note, 1u);
}
static void cal_render_v(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    cal_t *c = cal_of(t);
    const cal_design_t *d = cal_d(t);
    int32_t buf[CTL];
    uint32_t i, k;
    if (!v->gate && c->nheld) {                         /* the key let go: the hand lifts, it rings out */
        c->nheld = 0;
        cal_lift(c);
    }
    c->base_t = tn_clamp(m->pitch16, 0, 2047 - 31 * 16);
    for (k = 0; k < NMAC; k++)
        c->mac[k] = (int8_t)tn_clamp(t->p[P_E4 + k], -MAC_MAX, MAC_MAX - 1);
    {   /* Felucca_Daniel: velocity: WAVEFORM (the plates' sharpness) and MOD DEPTH, around the note at 100 */
        int32_t vm = vel_mac(t, v, 40);
        c->mac[0] = (int8_t)tn_clamp(c->mac[0] + vm, -MAC_MAX, MAC_MAX - 1);
        c->mac[1] = (int8_t)tn_clamp(c->mac[1] + vm, -MAC_MAX, MAC_MAX - 1);
    }
    if (!cal_render(c, d, buf))
        return;
    for (i = 0; i < n && i < CTL; i++)
        out[i] += voice_amp(tn_clamp(buf[i], -32767, 32767), m, i);
}
static int cal_done(track_t *t, voice_t *v) { return !v->gate && !cal_of(t)->live; }

/* EDIT 2's last two: what the species makes of them (ECHO for the gentler ones, PULS for the gated ones) */
static const param_desc_t CAL_D_ECHO = {"ECHO", F_BIPCT, -64, 63, 0, 0, 0};
static const param_desc_t CAL_D_PULS = {"PULS", F_BIPCT, -64, 63, 0, 0, 0};
static const param_desc_t *cal_desc(const track_t *t, uint32_t k)
{
    uint32_t s = (uint32_t)t->p[P_E0] % CS_N;
    return k == 6u && cal_echoes(s) ? &CAL_D_ECHO : k == 7u && cal_pulses(s) ? &CAL_D_PULS : 0;
}

/* one of each species: {SPEC, SEED, VAR, PATH, EDGE DPTH CHAO HAND} */
static const preset_t CAL_PRESETS[] = {
    {"SPORE", {CS_SPORE, 12, 34, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 10, 20, 60)},
    {"THORN", {CS_THORN, 77, 5, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 25, 35)},
    {"HIVE", {CS_HIVE, 40, 90, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 20, 40)},
    {"CARRION", {CS_CARRION, 3, 61, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 15, 55)},
    {"VEIL", {CS_VEIL, 101, 17, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 20, 20, 70)},
    {"RUST", {CS_RUST, 58, 120, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 30, 35)},
    {"LITANY", {CS_LITANY, 22, 8, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 30, 15, 75)},
    {"UNDERTOW", {CS_UNDERTOW, 90, 44, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 20, 60)},
    {"WIRE", {CS_WIRE, 66, 66, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 35, 30)},
    {"MOTH", {CS_MOTH, 15, 99, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 15, 25, 55)},
};

static const engine_t ENG_CAL = {
    .name = "CALIG",                    /* (CALIGULA: the name as the screens fit it) */
    .page_title = {"ORGANISM", "MACROS"},
    .edit = {
        {"SPEC", F_ENUM, 0, CS_N - 1, 0, N_CAL_SPEC, 0},
        {"SEED", F_INT, 0, 127, 0, 0, 0},
        {"VAR", F_INT, 0, 127, 0, 0, 0},
        {"PATH", F_ENUM, 0, PATH_N - 1, 0, N_CAL_PATH, 0},
        {"EDGE", F_BIPCT, -64, 63, 0, 0, 0},
        {"DPTH", F_BIPCT, -64, 63, 0, 0, 0},
        {"CHAO", F_BIPCT, -64, 63, 0, 0, 0},
        {"HAND", F_BIPCT, -64, 63, 0, 0, 0},
    },
    .presets = CAL_PRESETS,
    .npresets = NELEM(CAL_PRESETS),
    .knob = {P_E4, P_E5, P_E6, P_E7},
    .poly = 1,
    .note_on = cal_note_on_v,
    .render = cal_render_v,
    .desc = cal_desc,
    .block = cal_block,
    .ownenv = 1,
    .done = cal_done,
    .mem = sizeof(cal_t),
};

/* ---------------------------------------- the main loop: draw, measure --- */
/* the level, as Tonitor's cal_measure: C3 held (the hand playing, the slow pairs swelling), the 75th percentile of
 * 16-block windows brought to 0.1 RMS; here one second, CAL_MPASS blocks a main-loop pass */
#define CAL_MBLOCKS 1376u
#define CAL_MPASS 8u                  /* (8 blocks: about 0.2 ms of the FM-1's time a pass) */
static cal_t cal_probe __attribute__((section(".pool")));
static int32_t cal_mwin[CAL_MBLOCKS / 16u];
static struct { int8_t part; uint32_t key, blk, nwin; int64_t acc; } cal_m = {-1, 0, 0, 0, 0};
static uint32_t cal_isqrt(uint32_t x)
{
    uint32_t r = 0, b = 1u << 30;
    while (b > x)
        b >>= 2;
    while (b) {
        if (x >= r + b) {
            x -= r + b;
            r = (r >> 1) + b;
        } else
            r >>= 1;
        b >>= 2;
    }
    return r;
}
static void cal_measure_start(uint32_t p)
{
    cal_design_t *d = &cal_des[p][cal_cur[p] & 1u];
    memset(&cal_probe, 0, sizeof cal_probe);
    tnr_seed(&cal_probe.r, d->seed ^ 0x51u);
    cal_note_on(&cal_probe, d, 48, 1u);
    d->rsv1 = 1u;                                      /* (rsv1: measured, or being measured) */
    cal_m.part = (int8_t)p;
    cal_m.key = cal_key[p];
    cal_m.blk = cal_m.nwin = 0;
    cal_m.acc = 0;
}
static void cal_measure_step(void)
{
    uint32_t p = (uint32_t)cal_m.part, b, k, i;
    cal_design_t *d;
    int32_t out[CTL];
    if (cal_m.part < 0)
        return;
    if (cal_key[p] != cal_m.key) {                     /* drawn again meanwhile: measure that one */
        cal_measure_start(p);
        return;
    }
    d = &cal_des[p][cal_cur[p] & 1u];
    for (b = 0; b < CAL_MPASS && cal_m.blk < CAL_MBLOCKS; b++, cal_m.blk++) {
        cal_design_t probe_d = *d;
        probe_d.out = IX(1.0);
        cal_render(&cal_probe, &probe_d, out);
        for (i = 0; i < CTL; i++)
            cal_m.acc += ((int64_t)out[i] * out[i]) >> 6;
        if ((cal_m.blk & 15u) == 15u) {
            if (cal_m.nwin < NELEM(cal_mwin))
                cal_mwin[cal_m.nwin++] = (int32_t)((cal_m.acc >> 9) > 0x7FFFFFFF ? 0x7FFFFFFF : (cal_m.acc >> 9));
            cal_m.acc = 0;
        }
    }
    if (cal_m.blk < CAL_MBLOCKS)
        return;
    for (b = 1; b < cal_m.nwin; b++)
        for (k = b; k > 0 && cal_mwin[k - 1] > cal_mwin[k]; k--) {
            int32_t tmp = cal_mwin[k];
            cal_mwin[k] = cal_mwin[k - 1];
            cal_mwin[k - 1] = tmp;
        }
    {
        uint32_t root = cal_m.nwin ? cal_isqrt((uint32_t)cal_mwin[cal_m.nwin * 3u / 4u]) : 0;
        int32_t g = root ? (int32_t)(1677722u / root) : 4096 * 8;
        d->out = tn_clamp(g, 300, 4096 * 8);
    }
    cal_m.part = -1;
}
/* each pass of the main loop: the level of a part's new design measured (cal_block drew it: rsv1 0), a few blocks
 * a pass */
static void cal_poll(void)
{
    uint32_t p;
    if (cal_m.part < 0)
        for (p = 0; p < NPART; p++)
            if (trk[p].eng_req % NENGINES == ENGI_CAL && cal_key[p] && !cal_des[p][cal_cur[p] & 1u].rsv1) {
                cal_measure_start(p);
                break;
            }
    cal_measure_step();
}
