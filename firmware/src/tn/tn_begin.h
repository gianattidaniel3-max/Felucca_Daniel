/* SPDX-License-Identifier: GPL-3.0-only
 * Felucca_Daniel: Tonitor's engines (the tn folder, github.com/nzimas/tonitor, GPL-3.0-only) as they are, inside Felucca's
 * single build: every name of Tonitor's fixed-point helpers (tn/tn_dsp.h) and tables (tn/tn_tables.h) taken to
 * tn_* / TN_* while they are compiled (Felucca has a mulq15, a pitch_inc, a SINE of its own); tn_end.h takes the
 * renames back. Felucca's pitch_inc under Tonitor's (which clamps its input to 0..2047). */
static inline uint32_t tn_pitch_inc_of(int32_t p) { return pitch_inc(p < 0 ? 0 : p > 2047 ? 2047 : p); }
#undef AINL
#undef POOL
#undef FAST
#undef DLYMEM
#undef GEN_NOW
#undef GEN_N
#define clampi tn_clampi
#define mulq15 tn_mulq15
#define mulq16 tn_mulq16
#define mulq12 tn_mulq12
#define absi tn_absi
#define maxi tn_maxi
#define exp2_q16 tn_exp2_q16
#define log2_q16 tn_log2_q16
#define tanh_q15 tn_tanh_q15
#define sin_ph tn_sin_ph
#define isqrt32 tn_isqrt32
#define udiv64_32 tn_udiv64_32
#define hz8_inc tn_hz8_inc
#define inc_hz8 tn_inc_hz8
#define svf_g tn_svf_g
#define mul24 tn_mul24
#define mulr16 tn_mulr16
#define mulr24 tn_mulr24
#define svf_t tn_svf_t
#define svf_c tn_svf_c
#define svf_coef tn_svf_coef
#define svf_run tn_svf_run
#define rnd_t tn_rnd_t
#define rnd_next tn_rnd_next
#define rnd_seed tn_rnd_seed
#define rnd_q15 tn_rnd_q15
#define rnd_bi tn_rnd_bi
#define rnd_below tn_rnd_below
#define rnd_chance tn_rnd_chance
#define rnd_weighted tn_rnd_weighted
#define rnd_chance_q15 tn_rnd_chance_q15
#define rnd_in tn_rnd_in
#define SINE tn_SINE
#define EXP2_FRAC tn_EXP2_FRAC
#define LOG2_FRAC tn_LOG2_FRAC
#define TANH_Q15 tn_TANH_Q15
#define TAN_G tn_TAN_G
#undef TANG_FMAX
#define pitch_inc tn_pitch_inc_of
#include "tn/tn_tables.h"
#include "tn/tn_dsp.h"
#undef POOL
#undef FAST
#undef DLYMEM
#define POOL __attribute__((section(".pool")))
#define FAST                      /* (Felucca: the flash, as its own engines) */
#define DLYMEM __attribute__((section(".pool")))
#ifndef IX
#define IX(x) ((int32_t)((x) * 4096.0))
#endif
#ifndef LV
#define LV(x) ((int32_t)((x) * 32768.0))
#endif

