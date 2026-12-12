/* SPDX-License-Identifier: GPL-3.0-only
 * Felucca_Daniel: what Hortator's drum models (the hz folder) read of Hortator itself, for a DRUM lane of Felucca's
 * (eng_hz.c): its track (the model's eight parameters, the note, the declick tail), its voice (Hortator core.h's
 * dvoice_t, without SAMPLE's playback), the model's description, the block count. Inside hz_begin.h's names. */
#define NDV 2
#define P_E0 0
#define PD(l, f, mn, mx, df) {l, f, mn, mx, df, 0, 0}
typedef struct { int32_t a1, a2, a3, k; } dsvf_t;
#include "dm_state.h"
typedef struct {
    uint8_t active, vel;
    uint32_t age;
    uint32_t t;
    uint32_t ph[3], inc[3];
    int32_t env[3];
    uint32_t k[3];
    dsvf_t c[2];
    int32_t f[4];
    int32_t x[4];
    int32_t rng;
    int32_t last;
    dm_state_t ms;
} dvoice_t;
struct hz_track {
    int16_t p[8];                /* the model's eight (its DEF's order) */
    int8_t nt;                   /* the note, from C4 (the lane's tuning, the GM note's offset) */
    int32_t dtail;               /* (SKIN: the declick a re-strike takes back) */
};
#define track hz_track
typedef struct hz_track track_t;
typedef struct {
    const char *name;
    uint8_t voices, choke;
    param_desc_t edit[8];
    void (*trigger)(track_t *t, dvoice_t *v);
    void (*render)(track_t *t, dvoice_t *v, int32_t *out, uint32_t n);
    uint8_t weight;
    void (*glide)(track_t *t, dvoice_t *v);
    void (*gate)(track_t *t, dvoice_t *v, int open);
} dmodel_t;
static uint32_t dblock;
