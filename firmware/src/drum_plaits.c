/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Drum models: 2026 DEADACTIVE (Hortator); after Plaits, Copyright 2016 Emilie Gillet (MIT, LICENSES/MIT-Mutable-Instruments.txt)
 * Felucca_Daniel: the Plaits drums for DRUM's PL kits (eng_drum.c): BOOM PUNCH SNAP CRACK METAL HISS, ported from
 * Hortator (DEADACTIVE, GPL-3.0-only: github.com/DeadActive/hortator, firmware/src/dm_kick.c dm_snare.c dm_metal.c
 * dm_dsp.c dm_state.h), its fixed-point ports of Mutable Instruments Plaits' drum models (Emilie Gillet, MIT:
 * analog / synthetic bass drum, analog / synthetic snare drum, hi-hat). Each model: _start (at the hit: the note,
 * TONE DECAY and its character 0..127, the velocity) and _tick (a sample, Q24: QONE = a reference 1.0). The state
 * lives in the lane (drum_lane_t.pl). */

/* ----------------------------------------------------------- state --- */
typedef struct { int32_t g, r, h, s1, s2; } qsvf_t;     /* stmlib Svf: coefficients, two states */
typedef struct { int32_t g, gi, s; } qpole_t;           /* stmlib OnePole */
typedef struct {
    int32_t f0, q, scale, tone_f, leak, pulse_h, afm, sfm, pre, post;
    int32_t pulse, pulse_lp, fm_lp, retrig, lp_out, tone_lp;
    int32_t rem, fmrem, n;
    qsvf_t res;
} kboom_t;
typedef struct {
    int32_t f0, dirt, fm_amt, fm_dec, body_dec, tone_f, tlevel;
    int32_t phase, pnoise, fm, fm_lp, body, body_lp, trans, trans_lp, tone_lp;
    int32_t c_lp, c_hp, n_lp, n_hp;
    int32_t bpw, fpw;
    uint32_t rng;
    qsvf_t click;
} kpunc_t;
typedef struct {
    int32_t gain[5], snappy, leak, ndec, pulse_h;
    int32_t pulse, pulse_lp, nenv;
    int32_t rem;
    uint32_t rng;
    qsvf_t res[5], nf;
} ssnap_t;
typedef struct {
    int32_t f0, fm_amt, ddec, sdec, dlvl, slvl, rna;
    int32_t ph0, ph1, damp, samp, fm;
    int32_t hold, t;
    uint32_t rng;
    qpole_t dlp, shp;
    qsvf_t slp;
} scrak_t;
typedef struct { int32_t ph, f, next; int32_t lp, hp; uint8_t high; } qbosc_t;   /* Plaits Oscillator, square / saw */
typedef struct {
    int32_t env, edec, cdec, noisy, nf, nclk, nsmp;
    uint32_t ph[6], inc[6];
    qbosc_t osc[6];
    uint8_t ring;                       /* 0 HMETL (squares, swing VCA, resonance), 1 HNOIS (ring mod, linear, 2-stage) */
    uint32_t rng;
    qsvf_t col, hpf;
} hh_t;

/* ------------------------------------------------- the Q24 toolkit --- */
#define QONE (1 << 24)
#define Q24(x) ((int32_t)((x) * 16777216.0 + ((x) < 0 ? -0.5 : 0.5)))
#ifdef DM_QCHECK                                    /* host test builds: count Q24 results that do not fit (tests assert 0) */
static uint32_t dm_qover;
static inline int32_t qfit(int64_t p)
{
    if (p > INT32_MAX || p < INT32_MIN)
        dm_qover++;
    return (int32_t)p;
}
#else
#define qfit(p) ((int32_t)(p))
#endif
static inline int32_t qm(int32_t a, int32_t b) { return qfit(((int64_t)a * b + (1 << 23)) >> 24); }
static inline int32_t qdiv(int32_t a, int32_t b) { return qfit(((int64_t)a << 24) / b); }
/* x * k for a decay (k < 1), rounded; where rounding stops the decay (below 0.5 / (1 - k) LSB, a tail that never
 * ends) it steps one LSB toward 0 instead */
static inline int32_t qdecay(int32_t x, int32_t k)
{
    int32_t y = qm(x, k);
    return y != x ? y : x > 0 ? x - 1 : x < 0 ? x + 1 : 0;
}
static inline int32_t qabs(int32_t x) { return x < 0 ? -x : x; }
static inline int32_t qmin(int32_t a, int32_t b) { return a < b ? a : b; }
static inline int32_t qmax(int32_t a, int32_t b) { return a > b ? a : b; }
static inline int32_t qlim(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : x > hi ? hi : x; }
static inline int32_t qsat(int32_t x) { return qdiv(x, QONE + qabs(x)); }          /* x / (1 + |x|) */
static inline int32_t qsoftclip(int32_t x)                                          /* stmlib SoftClip */
{
    int32_t x2;
    if (x <= -3 * QONE)
        return -QONE;
    if (x >= 3 * QONE)
        return QONE;
    x2 = qm(x, x);
    return qdiv(qm(x, 27 * QONE + x2), 27 * QONE + 9 * x2);
}
/* p (0..127) as 0..1 */
static inline int32_t qknob(int32_t p) { return (int32_t)(((int64_t)qlim(p, 0, 127) << 24) / 127); }
/* v * 2^(st / 12), st in Q24 semitones; saturates at +-2^31 */
static int32_t qratio(int32_t v, int32_t st)
{
    int64_t oct = ((int64_t)st * 1398101) >> 24;          /* st / 12 in Q24 (1398101 = 2^24 / 12) */
    int32_t n = (int32_t)(oct >> 24), f = (int32_t)(oct & 0xFFFFFF);   /* floor octave, fraction Q24 */
    int64_t m = 22370;                                     /* 2^f = sum (f ln 2)^k / k!, k <= 5 (0.3 cent) */
    int64_t y;
    m = 161365 + ((m * f) >> 24);
    m = 931204 + ((m * f) >> 24);
    m = 4030332 + ((m * f) >> 24);
    m = 11629080 + ((m * f) >> 24);
    m = QONE + ((m * f) >> 24);
    y = ((int64_t)v * m) >> 24;
    if (n >= 0)
        y = n > 30 ? (y ? (y > 0 ? INT32_MAX : INT32_MIN) : 0) : y << n;
    else
        y = n < -40 ? 0 : y >> -n;
    return y > INT32_MAX ? INT32_MAX : y < INT32_MIN ? INT32_MIN : (int32_t)y;
}
/* stmlib tan approximations of pi f (f: Q24 normalized frequency) */
static inline int32_t qtan_dirty(int32_t f)
{
    int32_t x = qm(f, Q24(3.14159265358979)), x2 = qm(x, x);
    return qm(x, QONE + qm(Q24(0.3736), x2));
}
static inline int32_t qtan_fast(int32_t f)
{
    int32_t x = qm(f, Q24(3.14159265358979)), x2 = qm(x, x);
    return qm(x, QONE + qm(x2, Q24(0.3260) + qm(Q24(0.1823), x2)));
}
static inline int32_t qtan_acc(int32_t f)
{
    int32_t x = qm(f, Q24(3.14159265358979)), x2 = qm(x, x), p;
    p = Q24(9.5168091e-03);
    p = Q24(2.900525e-03) + qm(p, x2);
    p = Q24(5.33740603e-02) + qm(p, x2);
    p = Q24(1.333923995e-01) + qm(p, x2);
    p = Q24(3.333314036e-01) + qm(p, x2);
    return qm(x, QONE + qm(p, x2));
}
/* atan(x) in radians (Q24), x >= 0 (Abramowitz & Stegun 4.4.49 on [0, 1]; above 1: pi / 2 - atan(1 / x)) */
static int32_t qatan(int32_t x)
{
    int32_t inv = x > QONE, t = inv ? qdiv(QONE, x) : x, t2 = qm(t, t), p;
    p = Q24(0.0028662257);
    p = Q24(-0.0161657367) + qm(p, t2);
    p = Q24(0.0429096138) + qm(p, t2);
    p = Q24(-0.0752896400) + qm(p, t2);
    p = Q24(0.1065626393) + qm(p, t2);
    p = Q24(-0.1420889944) + qm(p, t2);
    p = Q24(0.1999355085) + qm(p, t2);
    p = Q24(-0.3333314528) + qm(p, t2);
    p = qm(t, QONE + qm(p, t2));
    return inv ? Q24(1.57079632679) - p : p;
}
/* the 44.1 kHz coefficient g of a stmlib filter Plaits sets with FREQUENCY_FAST at f48 (normalized at 48 kHz,
 * <= 0.5): the same analog cutoff in Hz, tan(atan(g48) * 48000 / 44100). Near Nyquist the 48 kHz normalized
 * value (or its clamp at 0.5) would land elsewhere in Hz at 44.1 kHz. Above pi / 4, tan(x) = 1 / tan(pi / 2 - x). */
static int32_t qtan48(int32_t f48)
{
    int32_t a = qm(qatan(qtan_fast(f48)), Q24(48000.0 / 44100.0 / 3.14159265358979)), b, t;   /* the 44.1 kHz f */
    b = a <= QONE / 4 ? a : QONE / 2 - a;
    t = qtan_acc(b / 2);                                   /* tan(pi b) = 2 t / (1 - t^2): the polynomial below pi / 8 */
    t = qdiv(2 * t, QONE - qm(t, t));
    return a <= QONE / 4 ? t : qdiv(QONE, t);
}
/* 1 / q with q in Q12 (q up to ~5e5): the damping of a resonator */
static inline int32_t qinv12(int32_t q12) { return (int32_t)((1LL << 36) / q12); }
/* stmlib Svf (trapezoidal, Simper); state type qsvf_t in dm_state.h */
static inline void qsvf_set(qsvf_t *f, int32_t g, int32_t r)
{
    f->g = g;
    f->r = r;
    /* 1 / (1 + r g + g^2); near Nyquist (g ~ 10) the sum passes 128: then a 4-bit shorter 32-bit divisor (native) */
    int64_t d = (int64_t)QONE + qm(r, g) + qm(g, g);
    f->h = d <= INT32_MAX ? (int32_t)((1LL << 48) / (int32_t)d) : (int32_t)((1LL << 44) / (int32_t)(d >> 4));
}
/* one sample: returns hp, *lp, *bp */
static inline int32_t qsvf_tick(qsvf_t *f, int32_t in, int32_t *lp, int32_t *bp)
{
    int32_t hp = qm(in - qm(f->r + f->g, f->s1) - f->s2, f->h), b, l;
    b = qm(f->g, hp) + f->s1;
    f->s1 = qm(f->g, hp) + b;
    l = qm(f->g, b) + f->s2;
    f->s2 = qm(f->g, b) + l;
    *lp = l;
    *bp = b;
    return hp;
}
/* stmlib OnePole (trapezoidal); state type qpole_t in dm_state.h */
static inline void qpole_set(qpole_t *p, int32_t g) { p->g = g; p->gi = qdiv(QONE, QONE + g); }
static inline int32_t qpole_lp(qpole_t *p, int32_t in)
{
    int32_t lp = qm(qm(p->g, in) + p->s, p->gi);
    p->s = qm(p->g, in - lp) + lp;
    return lp;
}
/* stmlib Random: the same LCG, per voice; Q24 in [0, 1) */
static inline int32_t qrand(uint32_t *st)
{
    *st = *st * 1664525u + 1013904223u;
    return (int32_t)(*st >> 8);
}
/* sqrt of x (Q24, >= 0) */
static int32_t qsqrt(int32_t x)
{
    uint64_t v = (uint64_t)(x < 0 ? 0 : x) << 24, r = 0, b = 1ULL << 62;
    while (b > v)
        b >>= 2;
    while (b) {
        if (v >= r + b) {
            v -= r + b;
            r = (r >> 1) + b;
        } else {
            r >>= 1;
        }
        b >>= 2;
    }
    return (int32_t)r;
}
/* MIDI note -> normalized frequency at 44.1 kHz (Q24); its 48 kHz equivalent (f * 44100 / 48000) */
static inline int32_t qnote(int32_t note) { return qratio(Q24(8.17579891564 / 44100.0 * 64.0), note << 24) >> 6; }
static inline int32_t q48(int32_t f) { return qm(f, Q24(44100.0 / 48000.0)); }
/* MIDI note (0..127) -> the exact phase increment 2^32 f at 44.1 kHz: one semitone table (2^16 more bits, folded
 * at compile time) shifted by octaves. Naive squares need it: their aliased edges move with a 1e-4 pitch error. */
#define QNI(k) ((uint64_t)(4294967296.0 * 65536.0 * 8.17579891564 / 44100.0 * (k) + 0.5))
static uint32_t qnote_inc(int32_t note)
{
    static const uint64_t SEMI[12] = {QNI(1.0), QNI(1.0594630943593), QNI(1.1224620483094), QNI(1.1892071150027),
                                      QNI(1.2599210498949), QNI(1.3348398541700), QNI(1.4142135623731),
                                      QNI(1.4983070768767), QNI(1.5874010519682), QNI(1.6817928305074),
                                      QNI(1.7817974362807), QNI(1.8877486253634)};
    note = qlim(note, 0, 127);
    return (uint32_t)(((SEMI[note % 12] << (note / 12)) + 32768u) >> 16);
}
/* per-sample coefficient c of Plaits (48 kHz) at 44.1 kHz: 1 - (1 - c)^(48000 / 44100) (literals) */
#define C44_75 Q24(0.7788451)
#define C44_50 Q24(0.5297289)
#define C44_10 Q24(0.1083469)
#define C44_05 Q24(0.0542996)
#define C44_04 Q24(0.0434595)
#define C44_005 Q24(0.005441)
#define C44_002 Q24(0.0021767)
#define K44 Q24(48000.0 / 44100.0)          /* small per-sample rates scale by this */
static inline int32_t qsine(int32_t ph) { return sine_i((uint32_t)ph << 8) * 512; }   /* sin(2 pi ph), any phase */

/* ---- output and lifetime of the M1-C models */
#define DM_FLOAT1 24576                    /* Q15 level of a reference sample of 1.0 */
#define DM_QEND 4228                       /* -72 dB re 1.0 (Q24, -78 dBFS out): quiet; an integer tail (a DC fixed point,
                                            * a small limit cycle) stays above 1 LSB for good (user, M1-C review) */
#define DM_QQUIET 64                       /* quiet blocks in a row that end a voice (46 ms: > half a period of 11 Hz) */
#define LIFE_A ((uint32_t)FS * 11u / 2u)   /* M1-C voices fade out from 5.5 s ... */
#define LIFE_B ((uint32_t)FS * 6u)         /* ... and end at 6 s (their longest DECAY rings 9-15 s; the M1 limit is 6.5 s) */

/* add one M1-C sample y (Q24, 1.0 = a reference sample of 1.0): no velocity gain (the model applies its
 * accent itself), the lifetime fade, the declick memory */

/* ------------------------------------------------------ the models --- */
static void kboom_start(kboom_t *k, int32_t note, int32_t tone, int32_t decay, int32_t chr, int32_t vel)
{
    int32_t h = qknob(chr), morph = qknob(decay), timbre = qknob(tone), acc = qknob(vel);
    int32_t f0 = qnote(note), f48 = q48(f0), drive, d, d2, pga, pgb, pre, sq;
    k->f0 = f0;
    k->q = qratio(Q24(1500.0 / 65536.0), qm(morph, Q24(80.0)));          /* q / 2^16 */
    k->scale = qdiv(Q24(0.001), f48);
    k->tone_f = qmin(qratio(4 * f0, qm(timbre, Q24(108.0))), QONE);
    k->leak = qm(Q24(0.08), timbre + Q24(0.25));
    k->pulse_h = Q24(3.0) + qm(Q24(7.0), acc);
    k->afm = qm(qmin(4 * h, QONE), Q24(1.7));
    k->sfm = qm(qlim(4 * h - QONE, 0, QONE), Q24(0.08));
    drive = qm(qmax(2 * h - QONE, 0), qmax(QONE - 16 * f48, 0));
    d = Q24(0.5) + drive / 2;
    d2 = qm(d, d);
    pga = d / 2;
    pgb = qm(qm(qm(d2, d2), d), Q24(24.0));
    pre = pga + qm(pgb - pga, d2);
    sq = qm(d, 2 * QONE - d);
    k->pre = pre;
    k->post = qdiv(QONE, qsoftclip(Q24(0.33) + qm(sq, pre - Q24(0.33))));
    k->pulse = k->pulse_lp = k->fm_lp = k->retrig = k->lp_out = k->tone_lp = 0;
    k->res.s1 = k->res.s2 = 0;
    k->n = 0;
    k->rem = FS / 1000;                                                    /* 1 ms */
    k->fmrem = 6 * FS / 1000;                                              /* 6 ms */
}
static int32_t kboom_tick(kboom_t *k)
{
    static const int32_t PDEC = Q24(1.0 - 1.0 / (0.2e-3 * FS)), PFILT = Q24(1.0 / (0.1e-3 * FS));
    static const int32_t RDEC = Q24(1.0 - 1.0 / (0.05 * FS));
    int32_t pulse = 0, fm_pulse = 0, punch, f, ro, lp, d;
    if (k->rem) {
        k->rem--;
        pulse = k->rem ? k->pulse_h : k->pulse_h - QONE;
        k->pulse = pulse;
    } else if (k->pulse) {
        k->pulse = qdecay(k->pulse, PDEC);
        pulse = k->pulse;
    }
    if (pulse || k->pulse_lp) {
        k->pulse_lp = pulse ? k->pulse_lp + qm(PFILT, pulse - k->pulse_lp) : 0;
        d = (pulse - k->pulse_lp) + qm(pulse, Q24(0.044));
        pulse = d >= 0 ? d : qm(Q24(0.7), qsat(2 * d));                     /* Diode */
    }
    if (k->fmrem) {
        k->fmrem--;
        fm_pulse = QONE;
        k->retrig = k->fmrem ? 0 : Q24(-0.8);
    } else {
        k->retrig = qdecay(k->retrig, RDEC);
    }
    k->fm_lp += qm(PFILT, fm_pulse - k->fm_lp);
    if (!(k->n++ & 1)) {                       /* the resonator follows the pitch every 2 samples (22 kHz): cost */
        d = 10 * k->lp_out - QONE;
        punch = Q24(0.7) + (d >= 0 ? d : qm(Q24(0.7), qsat(2 * d)));
        f = k->f0 + qm(k->f0, qm(k->fm_lp, k->afm) + qm(punch, k->sfm));
        f = qlim(f, 0, Q24(0.4));
        qsvf_set(&k->res, qtan_dirty(f), qinv12(4096 + (int32_t)(((int64_t)k->q * q48(f)) >> 20)));
    }
    qsvf_tick(&k->res, qm(pulse - qm(k->retrig, Q24(0.2)), k->scale), &lp, &ro);
    k->lp_out = lp;
    k->tone_lp += qm(k->tone_f, qm(pulse, k->leak) + ro - k->tone_lp);
    return qm(qsoftclip(qm(k->pre, k->tone_lp)), k->post);
}
static void kpunc_start(kpunc_t *k, int32_t note, int32_t tone, int32_t decay, int32_t chr, int32_t vel, uint32_t seed)
{
    int32_t h = qknob(chr), morph = qknob(decay), timbre = qknob(tone), acc = qknob(vel);
    int32_t f0 = qnote(note), dec = qm(morph, morph), fed = qmax(2 * h - QONE, 0), lvl;
    k->f0 = f0;
    k->dirt = qm(Q24(0.4) - qm(Q24(0.25), dec), qmax(QONE - 8 * q48(f0), 0));
    k->fm_amt = qm(qmin(2 * h, QONE), Q24(3.5));
    fed = qm(fed, fed);
    /* 1 - 1 / (0.008 (1 + 4 fed) SR) */
    k->fm_dec = QONE - (int32_t)((1LL << 40) / (int32_t)(((int64_t)23121101 * (QONE + 4 * fed)) >> 24));   /* 352.8 = 0.008 SR, Q16; a 32-bit divisor: native divide */
    k->body_dec = QONE - qratio(Q24(1.0 / (0.02 * FS)), -qm(dec, Q24(60.0)));
    k->tone_f = qmin(qratio(4 * f0, qm(timbre, Q24(108.0))), QONE);
    k->tlevel = timbre;
    lvl = Q24(0.3) + qm(Q24(0.7), acc);
    k->fm = QONE;
    k->body = k->trans = lvl;
    k->phase = k->pnoise = k->fm_lp = k->body_lp = k->trans_lp = k->tone_lp = 0;
    k->c_lp = k->c_hp = QONE;                             /* the click's rest state: its input is 1 between hits */
    k->n_lp = k->n_hp = QONE / 2;                         /* the noise filters at rest: the noise's mean */
    k->bpw = FS / 1000;                                   /* 1 ms */
    k->fpw = (int32_t)(FS * 0.0013);                      /* 1.3 ms */
    k->rng = seed;
    qsvf_set(&k->click, qtan_fast(Q24(5000.0 / FS)), Q24(0.5));
    k->click.s1 = k->click.s2 = 0;
}
static int32_t kpunc_dsine(int32_t ph, int32_t pn, int32_t dirt)   /* DistortedSine */
{
    int32_t x = ph + qm(pn, dirt), p = x >= 0 ? x & (QONE - 1) : -((-x) & (QONE - 1)), tri, s;   /* x - trunc(x) */
    tri = (p < QONE / 2 ? p : QONE - p) * 4 - QONE;
    s = qdiv(2 * tri, QONE + qabs(tri));
    return s + qm(QONE - dirt, qsine(p + Q24(0.75)) - s);
}
static int32_t kpunc_tick(kpunc_t *k)
{
    static const int32_t TDEC = Q24(1.0 - 1.0 / (0.005 * FS));
    int32_t mix, body, tr, s, g, lp, bp;
    k->pnoise += qm(C44_002, qrand(&k->rng) - QONE / 2 - k->pnoise);
    if (k->fpw) {
        k->fpw--;
        k->phase = QONE / 4;
    } else {
        k->fm = qdecay(k->fm, k->fm_dec);
        k->phase += qmin(k->f0 + qm(k->f0, qm(k->fm_amt, k->fm_lp)), QONE / 2);
        if (k->phase >= QONE)
            k->phase -= QONE;
    }
    if (k->bpw) {
        k->bpw--;
    } else {
        k->body = qdecay(k->body, k->body_dec);
        k->trans = qdecay(k->trans, TDEC);
    }
    k->body_lp += qm(C44_10, k->body - k->body_lp);
    k->trans_lp += qm(C44_10, k->trans - k->trans_lp);
    k->fm_lp += qm(C44_10, k->fm - k->fm_lp);
    body = kpunc_dsine(k->phase, k->pnoise, k->dirt);
    s = (k->bpw ? 0 : QONE) - k->c_lp;                       /* click: SLOPE, ONE_POLE, Svf LP */
    k->c_lp += qm(s > 0 ? C44_50 : C44_10, s);
    k->c_hp += qm(C44_04, k->c_lp - k->c_hp);
    qsvf_tick(&k->click, k->c_lp - k->c_hp, &lp, &bp);
    k->n_lp += qm(C44_05, qrand(&k->rng) - k->n_lp);         /* attack noise */
    k->n_hp += qm(C44_005, k->n_lp - k->n_hp);
    tr = lp + k->n_lp - k->n_hp;
    g = k->body_lp;                                          /* TransistorVCA */
    s = qm(body - Q24(0.6), g);
    mix = -(qdiv(3 * s, 2 * QONE + qabs(s)) + qm(g, Q24(0.3)));
    mix -= qm(qm(tr, k->trans_lp), k->tlevel);
    k->tone_lp += qm(k->tone_f, mix - k->tone_lp);
    return k->tone_lp;
}
static void ssnap_start(ssnap_t *k, int32_t note, int32_t tone, int32_t decay, int32_t chr, int32_t vel, uint32_t seed)
{
    static const int32_t MODE[5] = {Q24(1.00), Q24(2.00), Q24(3.18), Q24(4.16), Q24(5.62)};
    int32_t sn = qknob(chr), d = qknob(decay), t = qknob(tone), acc = qknob(vel);
    int32_t f0 = qnote(note), dxt = qm(d, QONE + qm(d, d - QONE)), q, fn, i;
    q = qratio(Q24(2000.0 / 65536.0), qm(dxt, Q24(84.0)));     /* q / 2^16 */
    k->ndec = QONE - qm(qratio(Q24(0.0017), -qm(d, Q24(50.0) + qm(sn, Q24(10.0)))), K44);
    k->leak = qm(qm(sn, 2 * QONE - sn), Q24(0.1));
    k->snappy = qlim(qm(sn, Q24(1.1)) - Q24(0.05), 0, QONE);
    k->pulse_h = Q24(3.0) + qm(Q24(7.0), acc);
    for (i = 0; i < 5; i++) {
        int32_t f = qmin(qm(f0, MODE[i]), Q24(0.499)), qi = i == 0 ? q : q / 4;
        qsvf_set(&k->res[i], qtan_fast(f), qinv12(4096 + (int32_t)(((int64_t)qi * q48(f)) >> 20)));
        k->res[i].s1 = k->res[i].s2 = 0;
    }
    if (t < Q24(0.666667)) {
        t = qm(t, Q24(1.5));
        k->gain[0] = Q24(1.5) + qm(qm(QONE - t, QONE - t), Q24(4.5));
        k->gain[1] = 2 * t + Q24(0.15);
        k->gain[2] = k->gain[3] = k->gain[4] = 0;
    } else {
        t = qm(t - Q24(0.666667), Q24(3.0));
        k->gain[0] = Q24(1.5) - t / 2;
        k->gain[1] = Q24(2.15) - qm(t, Q24(0.7));
        for (i = 2; i < 5; i++) {
            k->gain[i] = t;
            t = qm(t, t);
        }
    }
    fn = qlim(16 * f0, 0, Q24(0.499));
    qsvf_set(&k->nf, qtan_fast(fn), qdiv(QONE, QONE + qm(q48(fn), Q24(1.5))));
    k->nf.s1 = k->nf.s2 = 0;
    k->rem = FS / 1000;
    k->nenv = 2 * QONE;
    k->pulse = k->pulse_lp = 0;
    k->rng = seed;
}
static int32_t ssnap_tick(ssnap_t *k)
{
    static const int32_t PDEC = Q24(1.0 - 1.0 / (0.1e-3 * FS));
    int32_t pulse, shell = 0, noise, i, lp, bp;
    if (k->rem) {
        k->rem--;
        pulse = k->rem ? k->pulse_h : k->pulse_h - QONE;
        k->pulse = pulse;
    } else {
        k->pulse = qdecay(k->pulse, PDEC);
        pulse = k->pulse;
    }
    k->pulse_lp += qm(C44_75, pulse - k->pulse_lp);
    for (i = 0; i < 5; i++) {
        int32_t ex = i == 0 ? (pulse - k->pulse_lp) + qm(Q24(0.006), pulse) : qm(Q24(0.026), pulse);
        if (!k->gain[i])
            continue;
        qsvf_tick(&k->res[i], ex, &lp, &bp);
        shell += qm(k->gain[i], bp + qm(ex, k->leak));
    }
    shell = qsoftclip(shell);
    noise = qmax(2 * qrand(&k->rng) - QONE, 0);
    k->nenv = qdecay(k->nenv, k->ndec);
    noise = qm(qm(noise, k->nenv), 2 * k->snappy);
    qsvf_tick(&k->nf, noise, &lp, &bp);
    return bp + qm(shell, QONE - k->snappy);
}
static void scrak_start(scrak_t *k, int32_t note, int32_t tone, int32_t decay, int32_t chr, int32_t vel, uint32_t seed)
{
    int32_t sn = qknob(chr), d = qknob(decay), fa = qknob(tone), acc = qknob(vel);
    int32_t f0 = qnote(note), dxt = qm(d, QONE + qm(d, d - QONE)), r;
    fa = qm(fa, fa);
    k->f0 = f0;
    k->fm_amt = 4 * fa;
    k->ddec = QONE - qratio(Q24(1.0 / (0.015 * FS)), -qm(dxt, Q24(72.0)) - qm(fa, Q24(12.0)) + qm(sn, Q24(7.0)));
    k->sdec = QONE - qratio(Q24(1.0 / (0.01 * FS)), -qm(d, Q24(60.0)) - qm(sn, Q24(7.0)));
    sn = qlim(qm(sn, Q24(1.1)) - Q24(0.05), 0, QONE);
    k->dlvl = qsqrt(QONE - sn);
    k->slvl = qsqrt(sn);
    r = qlim(qm(Q24(0.125) - q48(f0), Q24(8.0)), 0, QONE);
    k->rna = qm(qm(r, r), fa);
    qpole_set(&k->shp, qtan_fast(qmin(10 * f0, QONE / 2)));
    qsvf_set(&k->slp, qtan48(qmin(35 * q48(f0), QONE / 2)), qdiv(QONE, Q24(0.5) + 2 * sn));   /* up to Nyquist: in Hz */
    qpole_set(&k->dlp, qtan_fast(3 * f0));
    k->dlp.s = k->shp.s = k->slp.s1 = k->slp.s2 = 0;
    k->samp = k->damp = Q24(0.3) + qm(Q24(0.7), acc);
    k->fm = QONE;
    k->ph0 = k->ph1 = 0;
    k->hold = (int32_t)(((int64_t)(Q24(0.04) + qm(d, Q24(0.03))) * FS) >> 24);
    k->t = 0;
    k->rng = seed;
}
static int32_t scrak_dsine(int32_t p)
{
    int32_t tri = (p < QONE / 2 ? p : QONE - p) * 4 - Q24(1.3);
    return qdiv(2 * tri, QONE + qabs(tri));
}
static int32_t scrak_tick(scrak_t *k)
{
    static const int32_t FDEC = Q24(1.0 - 1.0 / (0.007 * FS));
    int32_t rn, f, drum, noise, snare, lp, bp;
    if (k->damp > Q24(0.03) || (k->t & 1))
        k->damp = qdecay(k->damp, k->ddec);
    if (k->hold)
        k->hold--;
    else
        k->samp = qdecay(k->samp, k->sdec);
    k->fm = qdecay(k->fm, FDEC);
    k->t++;
    rn = (k->ph0 > QONE / 2 ? -QONE : QONE) + (k->ph1 > QONE / 2 ? -QONE : QONE);
    rn = qm(rn, qm(k->rna, Q24(0.025)));
    f = k->f0 + qm(k->f0, qm(k->fm_amt, k->fm));
    k->ph0 += f;
    k->ph1 += qm(f, Q24(1.47));
    if (k->rna > Q24(0.1)) {
        if (k->ph0 >= QONE + rn)
            k->ph0 = QONE - k->ph0;
        if (k->ph1 >= QONE + rn)
            k->ph1 = QONE - k->ph1;
    } else {
        if (k->ph0 >= QONE)
            k->ph0 -= QONE;
        if (k->ph1 >= QONE)
            k->ph1 -= QONE;
    }
    drum = -Q24(0.1) + qm(scrak_dsine(k->ph0), Q24(0.60)) + qm(scrak_dsine(k->ph1), Q24(0.25));
    drum = qpole_lp(&k->dlp, qm(qm(drum, k->damp), k->dlvl));
    noise = qrand(&k->rng);
    qsvf_tick(&k->slp, noise, &lp, &bp);
    snare = lp - qpole_lp(&k->shp, lp);                      /* OnePole high-pass */
    snare = qm(qm(snare + Q24(0.1), k->samp + k->fm), k->slvl);
    return snare + drum;
}
static void hh_start(hh_t *k, int ring, int32_t note, int32_t tone, int32_t decay, int32_t chr, int32_t vel, uint32_t seed)
{
    static const int32_t RAT[6] = {Q24(1.0), Q24(1.304), Q24(1.466), Q24(1.787), Q24(1.932), Q24(2.536)};
    int32_t n = qknob(chr), d = qknob(decay), t = qknob(tone), acc = qknob(vel);
    int32_t f0 = qnote(note), f = 2 * f0, cut, i;
    k->ring = (uint8_t)ring;
    k->edec = QONE - qm(qratio(Q24(0.003), -qm(d, Q24(84.0))), K44);
    k->cdec = QONE - qm(qratio(Q24(0.0025), -qm(d, Q24(36.0))), K44);
    k->env = qm(Q24(1.5) + (QONE - d) / 2, Q24(0.3) + qm(Q24(0.7), acc));
    cut = qlim(qratio(Q24(150.0 / FS), qm(t, Q24(72.0))), 0, Q24(16000.0 / FS));
    qsvf_set(&k->col, qtan_acc(cut), ring ? QONE : qdiv(QONE, Q24(3.0) + qm(Q24(3.0), t)));
    qsvf_set(&k->hpf, qtan_acc(cut), 2 * QONE);
    k->col.s1 = k->col.s2 = k->hpf.s1 = k->hpf.s2 = 0;
    n = qm(n, n);
    k->noisy = n;
    k->nf = qlim(qm(f0, Q24(16.0) + qm(Q24(16.0), QONE - n)), 0, QONE / 2);
    k->rng = seed;
    k->nclk = qrand(&k->rng);              /* the running module's state at a hit: sources run, the noise holds a value */
    k->nsmp = qrand(&k->rng) - QONE / 2;
    if (!ring) {
        uint64_t f2 = 2ull * qnote_inc(note);                      /* 2 f0, exact: the squares' edges depend on it */
        for (i = 0; i < 6; i++) {
            uint64_t fi = (f2 * (uint32_t)RAT[i]) >> 24;
            k->inc[i] = (uint32_t)(fi < 2143188679u ? fi : 2143188679u);   /* 0.499 * 2^32 */
            k->ph[i] = (uint32_t)qrand(&k->rng) << 8;
        }
    } else {
        int32_t r = qdiv(q48(f), Q24(0.01) + q48(f));
        static const int32_t HZ[6] = {Q24(200.0 / FS), Q24(7530.0 / FS), Q24(510.0 / FS), Q24(8075.0 / FS),
                                      Q24(730.0 / FS), Q24(10500.0 / FS)};
        for (i = 0; i < 6; i++) {
            k->osc[i].f = qlim(qm(HZ[i], r), 1, QONE / 4);
            k->osc[i].ph = qrand(&k->rng);
            k->osc[i].high = k->osc[i].ph >= QONE / 2;
            k->osc[i].next = i & 1 ? k->osc[i].ph : k->osc[i].high ? QONE : 0;   /* square even, saw odd */
            k->osc[i].lp = k->osc[i].hp = 0;
        }
    }
}
/* Plaits Oscillator, pw 0.5: square (sq = 1) or saw, polyBLEP, one sample late */
static int32_t qbosc_tick(qbosc_t *o, int sq)
{
    int32_t th = o->next, t;
    o->next = 0;
    o->ph += o->f;
    if (sq) {
        if (o->high ^ (o->ph >= QONE / 2)) {
            t = qdiv(o->ph - QONE / 2, o->f);
            th += qm(t, t) / 2;
            t = QONE - t;
            o->next -= qm(t, t) / 2;
            o->high = o->ph >= QONE / 2;
        }
        if (o->ph >= QONE) {
            o->ph -= QONE;
            t = qdiv(o->ph, o->f);
            th -= qm(t, t) / 2;
            t = QONE - t;
            o->next += qm(t, t) / 2;
            o->high = 0;
        }
        o->next += o->high ? QONE : 0;
        return 2 * th - QONE;
    }
    if (o->ph >= QONE) {
        o->ph -= QONE;
        t = qdiv(o->ph, o->f);
        th -= qm(t, t) / 2;
        t = QONE - t;
        o->next += qm(t, t) / 2;
    }
    o->next += o->ph;
    return 2 * th - QONE;
}
static int32_t hh_tick(hh_t *k)
{
    int32_t x, lp, bp, i;
    if (!k->ring) {
        int32_t s = 0;
        for (i = 0; i < 6; i++) {
            k->ph[i] += k->inc[i];
            s += (int32_t)(k->ph[i] >> 31);
        }
        x = qm(Q24(0.33), s * QONE) - QONE;
    } else {
        x = 0;
        for (i = 0; i < 6; i += 2)
            x += qm(qbosc_tick(&k->osc[i], 1), qbosc_tick(&k->osc[i + 1], 0));
    }
    qsvf_tick(&k->col, x, &lp, &bp);
    x = bp;
    k->nclk += k->nf;
    if (k->nclk >= QONE) {
        k->nclk -= QONE;
        k->nsmp = qrand(&k->rng) - QONE / 2;
    }
    x += qm(k->noisy, k->nsmp - x);
    k->env = qdecay(k->env, k->env > Q24(0.5) || !k->ring ? k->edec : k->cdec);
    if (!k->ring) {                                           /* SwingVCA */
        x = qm(x, x > 0 ? 4 * QONE : Q24(0.1));
        x = qm(qsat(x) + Q24(0.1), k->env);
    } else {
        x = qm(x, k->env);
    }
    return qsvf_tick(&k->hpf, x, &lp, &bp);
}

/* ------------------------------------------------- DRUM's PL kits --- */
/* Felucca_Daniel glue. A PL kit's lane plays one model; the lane's design (PL_KIT: its note at TUNE 64, TONE DECY
 * and the model's character at the knobs' 64) and the knobs at the hit (TUNE +-12 semitones, TONE DECY SNAP +-64 on the
 * design, ACC the velocity it is struck with) set it up; it then rings as struck (a Plaits drum takes its
 * parameters at the trigger). The end: Hortator's (dm_qend: 46 ms under -72 dB after the model's guard; a fade
 * from 5.5 s, the end at 6 s); a choke (the closed hat on the open one) fades it in a block. */
enum { PLM_BOOM, PLM_PUNCH, PLM_SNAP, PLM_CRACK, PLM_METAL, PLM_HISS, PLM_N };
#define PL_NKIT 3
#define PL_ROLE0 0xA0u                                   /* a PL lane's role: PL_ROLE0 + kit * 8 + lane (above DV_KTYPE's) */
#define PL_ROLE(k, l) (PL_ROLE0 + (uint32_t)(k) * 8u + (uint32_t)(l))
static inline int pl_is(uint32_t role) { return role >= PL_ROLE0 && role < PL_ROLE(PL_NKIT, 0); }

typedef struct {
    union { kboom_t kb; kpunc_t kp; ssnap_t ss; scrak_t sc; hh_t hh; } m;
    uint32_t t, rng;
    uint16_t quiet;
    uint8_t model, pad;
} pl_lane_t;

typedef struct { uint8_t model, note, tone, decay, chr; } pl_design_t;
/* lanes: KICK SNARE CLAP HATCL HATOP TOM RIM BELL */
static const pl_design_t PL_KIT[PL_NKIT][8] = {
    {   /* PL-A: the analog models */
        {PLM_BOOM, 31, 64, 64, 32}, {PLM_SNAP, 55, 64, 64, 64}, {PLM_SNAP, 62, 92, 30, 112}, {PLM_METAL, 60, 80, 24, 40},
        {PLM_METAL, 60, 80, 72, 40}, {PLM_BOOM, 43, 72, 56, 24}, {PLM_SNAP, 67, 100, 8, 30}, {PLM_METAL, 72, 40, 60, 8},
    },
    {   /* PL-B: the synthetic models */
        {PLM_PUNCH, 31, 64, 64, 64}, {PLM_CRACK, 55, 64, 64, 64}, {PLM_CRACK, 58, 80, 40, 112}, {PLM_HISS, 72, 80, 24, 40},
        {PLM_HISS, 72, 80, 72, 40}, {PLM_PUNCH, 43, 72, 56, 50}, {PLM_CRACK, 64, 92, 12, 40}, {PLM_METAL, 67, 60, 56, 20},
    },
    {   /* PL-X: mixed */
        {PLM_BOOM, 31, 64, 64, 40}, {PLM_CRACK, 55, 64, 64, 64}, {PLM_SNAP, 62, 92, 30, 112}, {PLM_METAL, 60, 80, 24, 40},
        {PLM_HISS, 72, 80, 72, 40}, {PLM_PUNCH, 43, 72, 56, 50}, {PLM_CRACK, 64, 92, 12, 40}, {PLM_METAL, 67, 60, 56, 20},
    },
};
/* each model's guard (dm_qend: no quiet end before) */
static const uint16_t PL_GUARD[PLM_N] = {FS * 3 / 10, FS / 20, FS / 20, FS / 10, FS / 50, FS / 50};
#define PL_GAIN 23000                                    /* Q15 of a reference 1.0 into DRUM's chain (the model kits' level) */

/* the hit: the lane's design, the knobs (p: the part's parameters), the GM note's semitones, the velocity 0..127 */
static __attribute__((noinline)) void pl_start(pl_lane_t *L, uint32_t role, const int16_t *p, int32_t st, int32_t vel)
{
    const pl_design_t *d = &PL_KIT[(role - PL_ROLE0) >> 3][role & 7u];
    int32_t note = d->note + st + (((p[P_E1] - 64) * 3 + 8) >> 4);
    int32_t tone = clamp(d->tone + p[P_E2] - 64, 0, 127), dec = clamp(d->decay + p[P_E3] - 64, 0, 127);
    int32_t chr = clamp(d->chr + p[P_E4] - 64, 0, 127);
    uint32_t seed;
    vel = clamp(vel, 1, 127);
    L->rng = L->rng * 1664525u + 1013904223u;
    seed = L->rng | 1u;
    L->model = d->model;
    L->t = 0;
    L->quiet = 0;
    switch (d->model) {
    case PLM_BOOM: kboom_start(&L->m.kb, note, tone, dec, chr, vel); break;
    case PLM_PUNCH: kpunc_start(&L->m.kp, note, tone, dec, chr, vel, seed); break;
    case PLM_SNAP: ssnap_start(&L->m.ss, note, tone, dec, chr, vel, seed); break;
    case PLM_CRACK: scrak_start(&L->m.sc, note, tone, dec, chr, vel, seed); break;
    default: hh_start(&L->m.hh, d->model == PLM_HISS, note, tone, dec, chr, vel, seed); break;
    }
}

/* n samples (Q15 into DRUM's chain); 0 when the drum has ended. Out of line: drum_render's own loops stay as they were
 * (tests/target_budget.py) */
static __attribute__((noinline)) int pl_run(pl_lane_t *L, int32_t *y, uint32_t n, int choke)
{
    uint32_t i;
    int32_t pk = 0;
    for (i = 0; i < n; i++) {
        int32_t q, x;
        switch (L->model) {
        case PLM_BOOM: q = kboom_tick(&L->m.kb); break;
        case PLM_PUNCH: q = kpunc_tick(&L->m.kp); break;
        case PLM_SNAP: q = ssnap_tick(&L->m.ss); break;
        case PLM_CRACK: q = scrak_tick(&L->m.sc); break;
        default: q = hh_tick(&L->m.hh); break;
        }
        pk = qmax(pk, qabs(q));
        x = clamp((int32_t)(((int64_t)q * PL_GAIN + (1 << 23)) >> 24), -4 * 32768, 4 * 32768);
        if (L->t + i >= LIFE_A)                          /* (no 64-bit divide: the link has no __divdi3) */
            x = L->t + i >= LIFE_B ? 0 : (int32_t)(((int64_t)x * (int32_t)((LIFE_B - (L->t + i)) * 32768u /
                                                                            (LIFE_B - LIFE_A))) >> 15);
        if (choke)
            x = x * (int32_t)(n - i) / (int32_t)n;       /* (|x| <= 2^17, n <= CTL: 32 bits) */
        y[i] = x;
    }
    L->t += n;
    L->quiet = pk < DM_QEND ? (uint16_t)(L->quiet + 1u) : 0u;
    return !(choke || L->t >= LIFE_B || (L->t > PL_GUARD[L->model] && L->quiet >= DM_QQUIET));
}
