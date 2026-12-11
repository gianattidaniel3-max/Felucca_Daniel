/* SPDX-License-Identifier: GPL-3.0-only
 * Felucca_Daniel: the random draws the SOUND GENERATOR (gen.c) and CALIGULA (eng_cal.c) share, as Tonitor's dsp.h
 * has them (nzimas, GPL-3.0-only): xorshift32, uniform, weighted; and the generative paths */
#ifndef GN_RND_H
#define GN_RND_H
#include <stdint.h>
typedef struct { uint32_t s; } tnr_t;
static inline uint32_t tnr_next(tnr_t *r)
{
    uint32_t x = r->s ? r->s : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    r->s = x;
    return x;
}
static inline void tnr_seed(tnr_t *r, uint32_t seed)
{
    uint32_t i;
    r->s = seed * 2654435761u + 0x6A09E667u;
    if (!r->s)
        r->s = 1;
    for (i = 0; i < 4u; i++)
        tnr_next(r);
}
static inline int32_t tnr_q15(tnr_t *r) { return (int32_t)(tnr_next(r) >> 17); }                 /* 0 .. 32767 */
static inline int32_t tnr_bi(tnr_t *r) { return (int32_t)(tnr_next(r) >> 16) - 32768; }          /* -32768 .. 32767 */
static inline int32_t tnr_below(tnr_t *r, int32_t n) { return n <= 1 ? 0 : (int32_t)(((uint64_t)tnr_next(r) * (uint32_t)n) >> 32); }
static inline int tnr_chance(tnr_t *r, int32_t p_pct) { return tnr_below(r, 1000) < p_pct * 10; }
static inline int32_t tnr_in(tnr_t *r, int32_t a, int32_t b) { return a + (int32_t)(((int64_t)(b - a) * tnr_q15(r)) >> 15); }
static inline uint32_t tnr_weighted(tnr_t *r, const uint8_t *w, uint32_t n)   /* one of n, as likely as its weight */
{
    uint32_t i, t = 0, x;
    for (i = 0; i < n; i++)
        t += w[i];
    x = (uint32_t)tnr_below(r, (int32_t)t);
    for (i = 0; i + 1u < n && x >= w[i]; i++)
        x -= w[i];
    return i;
}
static inline int32_t tn_clamp(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : x > hi ? hi : x; }
enum { PATH_OPEN, PATH_AMBIENT, PATH_EXP, PATH_N };
#endif
