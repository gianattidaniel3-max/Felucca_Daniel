/* SPDX-License-Identifier: GPL-3.0-only
 * Felucca_Daniel: Hortator's TRX, EFM and SKIN drum models for DRUM's kits on box B (eng_drum.c), ported from
 * Hortator (DEADACTIVE, GPL-3.0-only: github.com/DeadActive/hortator, firmware/src/dm_*.c), taken as they are into
 * the hz folder: the TRX models built from measurements of a classic digital drum machine's TRX machines (its
 * renders, not its code), the EFM ones after its FM machines, SKIN upstream Felucca 1.0's PHYS MEMB as a drum. */
#include "hz/hz_begin.h"
#include "hz/hz_shim.h"
#include "hz/dm_dsp.c"
#include "hz/dm_ktrx.c"
#include "hz/dm_sdtrx.c"
#include "hz/dm_xttrx.c"
#include "hz/dm_trxn.c"
#include "hz/dm_rstrx.c"
#include "hz/dm_trxm.c"
#include "hz/dm_trxcb.c"
#include "hz/dm_cltrx.c"
#include "hz/dm_b2trx.c"
#include "hz/dm_bdefm.c"
#include "hz/dm_efmn.c"
#include "hz/dm_efmm.c"
#include "hz/dm_memb.c"

/* ------------------------------------------- the models, the kits --- */
enum { HZM_KTRX, HZM_SDTRX, HZM_XTTRX, HZM_XCTRX, HZM_CPTRX, HZM_MATRX, HZM_RSTRX, HZM_CBTRX, HZM_CHTRX, HZM_OHTRX,
       HZM_CYTRX, HZM_CLTRX, HZM_B2TRX, HZM_BDEFM, HZM_SDEFM, HZM_XTEFM, HZM_CPEFM, HZM_RSEFM, HZM_CBEFM, HZM_HHEFM,
       HZM_CYEFM, HZM_MEMB, HZM_N };
static const dmodel_t HZ_MODELS[HZM_N] = {DM_KTRX_DEF, DM_SDTRX_DEF, DM_XTTRX_DEF, DM_XCTRX_DEF, DM_CPTRX_DEF,
    DM_MATRX_DEF, DM_RSTRX_DEF, DM_CBTRX_DEF, DM_CHTRX_DEF, DM_OHTRX_DEF, DM_CYTRX_DEF, DM_CLTRX_DEF, DM_B2TRX_DEF,
    DM_BDEFM_DEF, DM_SDEFM_DEF, DM_XTEFM_DEF, DM_CPEFM_DEF, DM_RSEFM_DEF, DM_CBEFM_DEF, DM_HHEFM_DEF, DM_CYEFM_DEF,
    DM_MEMB_DEF};
/* DRUM's TONE and SNAP on each model: which of its eight they move (DECY: its DECAY, the second; TUNE: its first) */
static const uint8_t HZ_KNOB[HZM_N][2] = {
    {2, 4}, {3, 2}, {2, 4}, {2, 4}, {2, 3}, {6, 7}, {2, 2}, {4, 2}, {4, 5}, {4, 5},   /* KTRX SWEEP PUNCH, SDTRX TONE SNAP,
                                                     * XT/XC RAMP DAMP, CP CLPY HARD, MA TONE HARD, RS DIST, CB TONE ENH,
                                                     * CH OH LPF MTAL */
    {3, 2}, {4, 5}, {2, 4}, {4, 2}, {7, 2}, {4, 2}, {7, 2}, {3, 4}, {4, 2}, {5, 4},   /* CY TOP RICH, CL TUNE2 CLICK,
                                                     * B2 RAMP TICK, BD MOD RAMP, SD HPF NOIS, TM MOD RAMP, CP HPF CLPS,
                                                     * RS HPF SNAR, CB MOD SNAP, HH MFRQ MOD */
    {3, 2}, {2, 6}};                                 /* CYEFM HPF FB, SKIN TONE STICK */
#include "hz/hz_end.h"

/* a lane of a kit: the model, its TUNE, then up to three of its parameters set (index, value; 0xFF: none) */
typedef struct { uint8_t m; int8_t tune; uint8_t i[3], v[3]; } hz_design_t;
#define HZ_NKIT 4
#define HZN 0xFF
/* lanes: KICK SNARE CLAP HATCL HATOP TOM RIM BELL */
static const hz_design_t HZ_KIT[HZ_NKIT][8] = {
    {   /* TRX: the machine's own */
        {HZM_KTRX, -4, {HZN, HZN, HZN}, {0}}, {HZM_SDTRX, 0, {HZN, HZN, HZN}, {0}}, {HZM_CPTRX, 10, {HZN, HZN, HZN}, {0}},
        {HZM_CHTRX, 0, {HZN, HZN, HZN}, {0}}, {HZM_OHTRX, 0, {HZN, HZN, HZN}, {0}}, {HZM_XTTRX, 0, {HZN, HZN, HZN}, {0}},
        {HZM_RSTRX, -4, {HZN, HZN, HZN}, {0}}, {HZM_CBTRX, 0, {HZN, HZN, HZN}, {0}},
    },
    {   /* TRX-P: its percussion (bass drum 2, shaker, claves, cymbal, conga) */
        {HZM_B2TRX, -1, {HZN, HZN, HZN}, {0}}, {HZM_MATRX, 0, {HZN, HZN, HZN}, {0}}, {HZM_CLTRX, 0, {HZN, HZN, HZN}, {0}},
        {HZM_CHTRX, 2, {1, HZN, HZN}, {4}}, {HZM_CYTRX, 0, {HZN, HZN, HZN}, {0}}, {HZM_XCTRX, 11, {HZN, HZN, HZN}, {0}},
        {HZM_RSTRX, 3, {HZN, HZN, HZN}, {0}}, {HZM_CBTRX, 5, {HZN, HZN, HZN}, {0}},
    },
    {   /* EFM: the FM machines */
        {HZM_BDEFM, -13, {HZN, HZN, HZN}, {0}}, {HZM_SDEFM, -9, {HZN, HZN, HZN}, {0}}, {HZM_CPEFM, 24, {HZN, HZN, HZN}, {0}},
        {HZM_HHEFM, -2, {1, HZN, HZN}, {20}}, {HZM_HHEFM, -2, {1, HZN, HZN}, {84}}, {HZM_XTEFM, 12, {HZN, HZN, HZN}, {0}},
        {HZM_RSEFM, 1, {HZN, HZN, HZN}, {0}}, {HZM_CBEFM, -2, {HZN, HZN, HZN}, {0}},
    },
    {   /* SKIN: struck heads (HEAD 3: inharmonic .. tabla; STICK 6) and their metal */
        {HZM_MEMB, -14, {3, 1, 6}, {8, 74, 40}}, {HZM_MEMB, 3, {3, 1, 6}, {96, 52, 90}}, {HZM_CPEFM, 24, {HZN, HZN, HZN}, {0}},
        {HZM_CHTRX, 0, {HZN, HZN, HZN}, {0}}, {HZM_OHTRX, 0, {HZN, HZN, HZN}, {0}}, {HZM_MEMB, -6, {3, 1, 4}, {0, 92, 20}},
        {HZM_MEMB, 12, {3, 1, 6}, {64, 24, 110}}, {HZM_CYEFM, -2, {HZN, HZN, HZN}, {0}},
    },
};

/* each lane's level into DRUM's chain, Q12: its peak at the knobs' 64 near the STD kit's lane (kick, snare 36000,
 * clap 30000, hats rim bell 26000, tom 32000; measured on the host, tests/variant_b_test.c checks the band) */
static const uint16_t HZ_GAIN[HZ_NKIT][8] = {
    {3446, 8722, 7748, 51747, 47971, 12382, 8581, 9717},
    {3897, 65535, 5543, 56347, 16344, 9998, 7396, 9327},
    {5079, 65535, 24517, 36647, 28475, 2596, 13932, 5462},
    {3911, 3200, 24517, 49076, 47164, 4679, 2264, 20449},
};
typedef struct {
    hz_dvoice_t v;
    struct hz_track t;
    hz_memb_body_t memb;         /* (SKIN's head: the lane's own) */
    uint16_t g;                  /* its HZ_GAIN */
    uint8_t m, rsv;
} hz_lane_t;
#define HZ_ROLE0 0xC0u                                   /* a TRX EFM SKIN lane's role: HZ_ROLE0 + kit x 8 + lane */
#define HZ_ROLE(k, l) (HZ_ROLE0 + (uint32_t)(k) * 8u + (uint32_t)(l))
static inline int hz_is(uint32_t role) { return role >= HZ_ROLE0 && role < HZ_ROLE(HZ_NKIT, 0); }
static uint32_t hz_age;

/* the hit: the lane's design, DRUM's knobs (TUNE +-12 semitones, TONE DECY SNAP +-64 on the model's), the GM note's
 * semitones, the velocity; a hit on a sounding lane: its last sample taken over by the declick tail */
static __attribute__((noinline)) void hz_start(hz_lane_t *L, uint32_t role, const int16_t *p, int32_t st, int32_t vel)
{
    const hz_design_t *d = &HZ_KIT[(role - HZ_ROLE0) >> 3][role & 7u];
    const hz_dmodel_t *m = &HZ_MODELS[d->m];
    uint32_t k;
    if (L->v.active && L->m == d->m)
        L->t.dtail += L->v.last;
    for (k = 0; k < 8u; k++)
        L->t.p[k] = m->edit[k].def;
    for (k = 0; k < 3u; k++)
        if (d->i[k] < 8u)
            L->t.p[d->i[k]] = d->v[k];
    L->t.p[0] = (int16_t)clamp(d->tune + (((p[P_E1] - 64) * 3 + 8) >> 4), -24, 24);
    L->t.p[1] = (int16_t)clamp(L->t.p[1] + p[P_E3] - 64, 0, 127);
    L->t.p[HZ_KNOB[d->m][0]] = (int16_t)clamp(L->t.p[HZ_KNOB[d->m][0]] + p[P_E2] - 64, 0, 127);
    if (HZ_KNOB[d->m][1] != HZ_KNOB[d->m][0])
        L->t.p[HZ_KNOB[d->m][1]] = (int16_t)clamp(L->t.p[HZ_KNOB[d->m][1]] + p[P_E4] - 64, 0, 127);
    L->t.nt = (int8_t)clamp(st, -24, 24);
    if (L->m != d->m)
        memset(&L->memb, 0, sizeof L->memb);
    L->m = d->m;
    L->g = HZ_GAIN[(role - HZ_ROLE0) >> 3][role & 7u];
    memset(&L->v, 0, sizeof L->v);
    L->v.active = 1;
    L->v.vel = (uint8_t)clamp(vel, 1, 127);
    L->v.age = ++hz_age;
    L->v.rng = (int32_t)(hz_age * 2654435761u) | 1;
    hz_memb_cur = &L->memb;
    m->trigger(&L->t, &L->v);
}

/* n samples added to y (cleared by the caller); 0 when the lane is silent. A choke fades it in the block */
static __attribute__((noinline)) int hz_run(hz_lane_t *L, int32_t *y, uint32_t n, int choke)
{
    uint32_t i;
    if (L->v.active) {
        hz_memb_cur = &L->memb;
        HZ_MODELS[L->m].render(&L->t, &L->v, y, n);
    }
    for (i = 0; i < n && L->t.dtail; i++) {         /* the declick (Hortator's drum_core.c track_render) */
        int32_t d = L->t.dtail >> 4;
        y[i] += L->t.dtail;
        L->t.dtail -= d ? d : (L->t.dtail > 0 ? 1 : -1);
    }
    for (i = 0; i < n; i++)
        y[i] = clamp((int32_t)(((int64_t)y[i] * L->g) >> 12), -131072, 131072);
    if (choke) {
        for (i = 0; i < n; i++)
            y[i] = y[i] * (int32_t)(n - i) / (int32_t)n;
        L->v.active = 0;
        L->t.dtail = 0;
        return 0;
    }
    return L->v.active || L->t.dtail;
}
