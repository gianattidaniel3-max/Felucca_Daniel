/* SPDX-License-Identifier: GPL-3.0-only
 * Felucca_Daniel: Tonitor's HIVE, RUSSOLO and BAYAREA as Felucca engines (box B), ported from Tonitor (nzimas,
 * GPL-3.0-only: github.com/nzimas/tonitor, firmware/src/hive.c russolo.c bayarea.c), taken as they are into tn/
 * (their synchronous level measures cut: measured here, in the main loop, a few blocks a pass):
 *   HIVE (16)    a swarm of seven oscillators a voice (after DigiRust's SWARMER, Nuno Zimas), twelve kinds: SUB LEAD
 *                STAB PAD DRONE WASH, and the textural CLUSTER METAL SPECTRA GROUND AIR TIDES; POLY 4
 *   RUSSOLO (17) noise, logic and broken buffers (after Noisferatu by Robert Heel, GPL-3.0), seventeen kinds; one
 *                organism a part (POLY 1: the keys held are its notes)
 *   BAYAREA (18) a West Coast voice (after Vascular's bayarea opcode): a carrier morphing sine .. saw under two
 *                linear FMs, a folder, a low-pass gate or a sustaining envelope; six kinds; POLY 4
 * As CALIGULA (eng_cal.c): the sound is drawn from its parameters, so projects and user presets keep it: KIND, SEED
 * and VAR (the seed, SEED x 128 + VAR), PATH (OPEN AMBIENT EXPERIMENTAL); then Tonitor's four macros, 0 = as drawn.
 * The design is drawn in the block hook when they change (two copies, switched by one byte), its level measured by
 * the main loop afterwards (tn_poll: C3 held, Tonitor's measure, CAL_MPASS blocks a pass).
 *   DRUID (19)   strings and resonant bodies, after Mutable Instruments Rings (Emilie Gillet, MIT), Tonitor's fixed-point
 *                port (druid.c): ten kinds, a resonator (string, sympathetic strings, modal) and an exciter (pluck,
 *                strike, bow, dust); Rings' four knobs as its macros; POLY 2
 * Engine 20: ANIMA's number, kept. */

#include "tn/tn_begin.h"
#include "tn/hive.c"
#include "tn/russolo.c"
#include "tn/bayarea.c"
#include "tn/druid.c"
#include "tn/tn_end.h"

#define ENGI_HIVE 16u
#define ENGI_RUS 17u
#define ENGI_BAY 18u
#define ENGI_DRUID 19u
#define DR_POLY 2u               /* (a voice: its delay lines, 4.8 KB; and the CPU: Rings' strings are heavy) */
#define TN_GEN 6u                /* Tonitor's generation of the draws (GEN_NOW of 0.56) */
#define HV_POLY 4u
#define BA_POLY 4u
#define TN_IS(e) ((e) >= ENGI_HIVE && (e) <= ENGI_DRUID)

typedef union {
    hv_design_t h;
    rus_design_t r;
    ba_design_t b;
    dr_design_t d;
} tn_design_t;
typedef struct { hv_voice_t v[HV_POLY]; } tn_hive_mem_t;
typedef struct { ba_voice_t v[BA_POLY]; } tn_bay_mem_t;
typedef struct { dr_voice_t v[DR_POLY]; uint32_t key[DR_POLY]; uint16_t rel[DR_POLY]; } tn_druid_mem_t;   /* key: the
                                                   * design its delay lines were laid out for; rel: blocks since let go */
#define DR_FADE0 5512u           /* (Felucca: a let-go string faded from 4 s, gone at 6 s; Rings' long rings would */
#define DR_FADE1 8268u           /*  hold a voice for good: a bowl rings past half a minute) */
ENG_MEM_FITS("HIVE", sizeof(tn_hive_mem_t));
ENG_MEM_FITS("RUSSOLO", sizeof(rus_t));
ENG_MEM_FITS("BAYAREA", sizeof(tn_bay_mem_t));
ENG_MEM_FITS("DRUID", sizeof(tn_druid_mem_t));

static tn_design_t tn_des[NPART][2] __attribute__((section(".pool")));
static volatile uint8_t tn_cur[NPART];
static volatile uint32_t tn_key[NPART];            /* the engine, KIND SEED VAR PATH it was drawn from (0: none yet) */
static volatile uint8_t tn_measured[NPART];        /* the current design's level measured (or being) */

static int32_t *tn_out_of(uint32_t e, tn_design_t *d)
{
    return e == ENGI_HIVE ? &d->h.out : e == ENGI_RUS ? &d->r.out : e == ENGI_BAY ? &d->b.out : &d->d.out;
}
static uint32_t tn_nkind(uint32_t e) { return e == ENGI_HIVE ? HK_N : e == ENGI_RUS ? RK_N : e == ENGI_BAY ? BK_N : DK_N; }
static uint32_t tn_key_of(const track_t *t)
{
    uint32_t e = t->eng_req % NENGINES;
    return 1u << 30 | (e & 31u) << 22 | ((uint32_t)t->p[P_E0] & 31u) | ((uint32_t)t->p[P_E1] & 127u) << 5 |
           ((uint32_t)t->p[P_E2] & 127u) << 12 | ((uint32_t)t->p[P_E3] & 3u) << 19;
}
static const tn_design_t *tn_d(const track_t *t)
{
    uint32_t p = (uint32_t)(t - trk) % NPART;
    return &tn_des[p][tn_cur[p] & 1u];
}
/* the part's design is this engine's (drawn by tn_block): until then, after an engine switch, the union holds another's */
static int tn_ready(const track_t *t, uint32_t e)
{
    uint32_t k = tn_key[(uint32_t)(t - trk) % NPART];
    return k && ((k >> 22) & 31u) == e;
}
static void tn_block(track_t *t)
{
    uint32_t p = (uint32_t)(t - trk) % NPART, key = tn_key_of(t), e = t->eng_req % NENGINES, s, kind, seed, path;
    tn_design_t *d;
    if (key == tn_key[p] || !TN_IS(e))
        return;
    s = (tn_cur[p] & 1u) ^ 1u;
    d = &tn_des[p][s];
    kind = (uint32_t)t->p[P_E0] % tn_nkind(e);
    seed = ((uint32_t)t->p[P_E1] & 127u) << 7 | ((uint32_t)t->p[P_E2] & 127u);
    path = (uint32_t)t->p[P_E3] % PATH_N;
    if (e == ENGI_HIVE) {
        hv_design(&d->h, (int32_t)kind, seed, path, TN_GEN);
        d->h.rel = tn_clamp(d->h.rel, 1, 6000);        /* (Felucca: a voice ends within 12 s) */
    } else if (e == ENGI_RUS) {
        rus_design(&d->r, (int32_t)kind, seed, path, TN_GEN);
        d->r.rel = tn_clamp(d->r.rel, 1, 6000);
    } else if (e == ENGI_BAY) {
        ba_design(&d->b, (int32_t)kind, seed, path, TN_GEN);
        d->b.decay = tn_clamp(d->b.decay, 1, 6000);
    } else
        dr_design(&d->d, (int32_t)kind, seed, path, TN_GEN);
    tn_measured[p] = 0;
    tn_cur[p] = (uint8_t)s;
    tn_key[p] = key;
}
static int8_t tn_mac(const track_t *t, uint32_t k) { return (int8_t)tn_clamp(t->p[P_E4 + k], -MAC_MAX, MAC_MAX - 1); }

/* ---- HIVE: a voice each Felucca voice (the first HV_POLY) ---- */
static hv_voice_t *tn_hv(track_t *t, voice_t *v)
{
    uint32_t i = (uint32_t)(v - t->v);
    return i < HV_POLY ? &((tn_hive_mem_t *)ENG_MEM((uint32_t)(t - trk) % NPART))->v[i] : 0;
}
static void tn_hv_on(track_t *t, voice_t *v)
{
    if (!tn_ready(t, ENGI_HIVE))
        return;
    hv_voice_t *h = tn_hv(t, v);
    if (!h)
        return;
    if (!h->live)
        hv_init(h, rng());
    hv_note_on(h, &tn_d(t)->h, v->note, (int32_t)vel_eff(t, v->vel ? v->vel : 100u), !h->live);
}
static void tn_hv_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    if (!tn_ready(t, ENGI_HIVE))
        return;
    hv_voice_t *h = tn_hv(t, v);
    int32_t buf[CTL];
    uint32_t i, k;
    if (!h || !h->live)
        return;
    if (!v->gate && h->gate)
        hv_note_off(h);
    h->note = tn_clamp((m->pitch16 + 8) >> 4, 0, 127);   /* (bend, glide, TUNE: to the semitone) */
    for (k = 0; k < NMAC; k++)
        h->mac[k] = tn_mac(t, k);
    h->mac[3] = (int8_t)tn_clamp(h->mac[3] + vel_mac(t, v, 48), -MAC_MAX, MAC_MAX - 1);   /* velocity: CUT */
    if (!hv_render(h, &tn_d(t)->h, buf, CTL))
        return;
    for (i = 0; i < n && i < CTL; i++)
        out[i] += voice_amp(tn_clamp(buf[i], -32767, 32767), m, i);
}
static int tn_hv_done(track_t *t, voice_t *v)
{
    hv_voice_t *h = tn_hv(t, v);
    return !v->gate && (!h || !h->live);
}

/* ---- BAYAREA: the same, a voice each ---- */
static ba_voice_t *tn_ba(track_t *t, voice_t *v)
{
    uint32_t i = (uint32_t)(v - t->v);
    return i < BA_POLY ? &((tn_bay_mem_t *)ENG_MEM((uint32_t)(t - trk) % NPART))->v[i] : 0;
}
static void tn_ba_on(track_t *t, voice_t *v)
{
    if (!tn_ready(t, ENGI_BAY))
        return;
    ba_voice_t *b = tn_ba(t, v);
    if (!b)
        return;
    if (!b->live)
        ba_init(b, rng());
    ba_note_on(b, &tn_d(t)->b, v->note, (int32_t)vel_eff(t, v->vel ? v->vel : 100u), !b->live);
}
static void tn_ba_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    if (!tn_ready(t, ENGI_BAY))
        return;
    ba_voice_t *b = tn_ba(t, v);
    int32_t buf[CTL];
    uint32_t i, k;
    if (!b || !b->live)
        return;
    if (!v->gate && b->gate)
        ba_note_off(b, &tn_d(t)->b);
    for (k = 0; k < NMAC; k++)
        b->mac[k] = tn_mac(t, k);
    if (!ba_render(b, &tn_d(t)->b, buf, CTL))
        return;
    for (i = 0; i < n && i < CTL; i++)
        out[i] += voice_amp(tn_clamp(buf[i], -32767, 32767), m, i);
}
static int tn_ba_done(track_t *t, voice_t *v)
{
    ba_voice_t *b = tn_ba(t, v);
    return !v->gate && (!b || !b->live);
}

/* ---- DRUID: a voice each (the first DR_POLY); a string stops itself (dr_render: quiet a while) ---- */
static dr_voice_t *tn_dr(track_t *t, voice_t *v)
{
    uint32_t i = (uint32_t)(v - t->v);
    return i < DR_POLY ? &((tn_druid_mem_t *)ENG_MEM((uint32_t)(t - trk) % NPART))->v[i] : 0;
}
static void tn_dr_on(track_t *t, voice_t *v)
{
    if (!tn_ready(t, ENGI_DRUID))
        return;
    dr_voice_t *s = tn_dr(t, v);
    if (!s)
        return;
    {
        tn_druid_mem_t *M = (tn_druid_mem_t *)ENG_MEM((uint32_t)(t - trk) % NPART);
        uint32_t i = (uint32_t)(s - M->v), fresh = !s->live || M->key[i] != tn_key[(uint32_t)(t - trk) % NPART];
        if (fresh)                                     /* (another design: its lines laid out afresh) */
            dr_init(s, rng());
        dr_note_on(s, &tn_d(t)->d, v->note, (int)fresh);
        M->key[i] = tn_key[(uint32_t)(t - trk) % NPART];
        M->rel[i] = 0;
    }
}
static void tn_dr_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    if (!tn_ready(t, ENGI_DRUID))
        return;
    dr_voice_t *s = tn_dr(t, v);
    int32_t buf[CTL];
    uint32_t i, k;
    uint16_t *rel;
    int32_t g = Q15;
    if (!s || !s->live)
        return;
    {
        tn_druid_mem_t *M = (tn_druid_mem_t *)ENG_MEM((uint32_t)(t - trk) % NPART);
        if (M->key[s - M->v] != tn_key[(uint32_t)(t - trk) % NPART]) {   /* the design changed under it: its lines
                                                     * were laid out for another resonator: it stops */
            s->live = 0;
            return;
        }
        rel = &M->rel[s - M->v];
    }
    if (!v->gate && s->gate) {
        dr_note_off(s);
        *rel = 0;
    }
    if (!s->gate && *rel < DR_FADE1)
        (*rel)++;
    if (!s->gate && *rel >= DR_FADE0) {                /* (the fade: then the voice ends) */
        if (*rel >= DR_FADE1) {
            s->live = 0;
            return;
        }
        g = (int32_t)((uint32_t)(DR_FADE1 - *rel) * (uint32_t)Q15 / (DR_FADE1 - DR_FADE0));
    }
    for (k = 0; k < NMAC; k++)
        s->mac[k] = tn_mac(t, k);
    s->mac[1] = (int8_t)tn_clamp(s->mac[1] + vel_mac(t, v, 56), -MAC_MAX, MAC_MAX - 1);   /* velocity: the strike's BRIT */
    if (!dr_render(s, &tn_d(t)->d, buf, CTL))
        return;
    for (i = 0; i < n && i < CTL; i++)
        out[i] += voice_amp(tn_clamp((int32_t)(((int64_t)buf[i] * g) >> 15), -32767, 32767), m, i);
}
static int tn_dr_done(track_t *t, voice_t *v)
{
    dr_voice_t *s = tn_dr(t, v);
    return !v->gate && (!s || !s->live);
}

/* ---- RUSSOLO: one organism a part, the keys its notes (POLY 1: a new key, its note on top) ---- */
static rus_t *tn_rus(track_t *t) { return (rus_t *)ENG_MEM((uint32_t)(t - trk) % NPART); }
static void tn_rus_on(track_t *t, voice_t *v)
{
    if (!tn_ready(t, ENGI_RUS))
        return;
    rus_t *c = tn_rus(t);
    if (!c->live && !c->nheld && !c->built)            /* (zeros: the engine just claimed its region) */
        rus_init(c, rng());
    rus_note_on(c, &tn_d(t)->r, v->note);
}
static void tn_rus_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    if (!tn_ready(t, ENGI_RUS))
        return;
    rus_t *c = tn_rus(t);
    int32_t buf[CTL];
    uint32_t i, k;
    if (!v->gate && c->nheld)
        rus_release(c);
    for (k = 0; k < NMAC; k++)
        c->mac[k] = tn_mac(t, k);
    {   /* velocity: harder, wilder: RAND (the chance), CRSH by half */
        int32_t vm = vel_mac(t, v, 40);
        c->mac[3] = (int8_t)tn_clamp(c->mac[3] + vm, -MAC_MAX, MAC_MAX - 1);
        c->mac[2] = (int8_t)tn_clamp(c->mac[2] + vm / 2, -MAC_MAX, MAC_MAX - 1);
    }
    if (!c->live || !rus_render(c, &tn_d(t)->r, buf))
        return;
    for (i = 0; i < n && i < CTL; i++)
        out[i] += voice_amp(tn_clamp(buf[i], -32767, 32767), m, i);
}
static int tn_rus_done(track_t *t, voice_t *v) { return !v->gate && !tn_rus(t)->live; }

/* ------------------------------------------------- parameters, presets --- */
static const char *const N_TN_PATH[PATH_N] = {"OPEN", "AMB", "EXP"};
static const char *const N_HK[HK_N] = {"SUB", "LEAD", "STAB", "PAD", "DRONE", "WASH", "CLUSTR", "METAL", "SPECTR",
                                       "GROUND", "AIR", "TIDES"};
static const char *const N_RK[RK_N] = {"HOLD", "DUST", "GATES", "CRACKL", "NOR", "XOR", "RING", "CASCAD", "CLANG",
                                       "CHUNKS", "JUMP", "WANDER", "BEND", "QUAD", "BLIPS", "WALK", "CHORD"};
static const char *const N_BK[BK_N] = {"BONGO", "PLUCK", "CHIME", "FOLDED", "SWELL", "DRONE"};
static const char *const N_DK[DK_N] = {"PLUCK", "BOWED", "STRUCK", "SITAR", "RATTLE", "HARP", "DRONE", "BELL", "BOWL",
                                       "PLATE"};

static const preset_t HIVE_PRESETS[] = {
    {"SUB", {HK_SUB, 9, 40, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 0, 15)},
    {"LEAD", {HK_LEAD, 31, 7, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 10, 25, 30)},
    {"STAB", {HK_STAB, 55, 91, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 30, 30)},
    {"PAD", {HK_PAD, 12, 64, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 20, 20, 60)},
    {"DRONE", {HK_DRONE, 70, 3, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 10, 25, 70)},
    {"WASH", {HK_WASH, 101, 50, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 20, 30, 80)},
    {"CLUSTER", {HK_CLUSTER, 44, 18, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 20, 50)},
    {"METAL", {HK_METAL, 88, 120, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 30, 45)},
    {"SPECTRA", {HK_SPECTRA, 6, 77, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 15, 20, 70)},
    {"GROUND", {HK_GROUND, 63, 33, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 15, 60)},
    {"AIR", {HK_AIR, 19, 99, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 10, 25, 75)},
    {"TIDES", {HK_TIDES, 120, 12, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 20, 20, 75)},
};
static const preset_t RUS_PRESETS[] = {
    {"HOLD", {RK_HOLD, 14, 2, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 20, 30)},
    {"DUST", {RK_DUST, 77, 41, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 25, 60)},
    {"GATES", {RK_GATES, 3, 90, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 20, 35)},
    {"CRACKLE", {RK_CRACKLE, 52, 66, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 15, 55)},
    {"NOR", {RK_NOR, 23, 17, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(10, 0, 20, 25)},
    {"XOR", {RK_XOR, 99, 8, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(10, 0, 20, 25)},
    {"RING", {RK_RING, 40, 111, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 25, 35)},
    {"CASCADE", {RK_CASCADE, 65, 29, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 20, 30)},
    {"CLANG", {RK_CLANG, 10, 73, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 25, 40)},
    {"CHUNKS", {RK_CHUNKS, 87, 50, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 20, 30)},
    {"JUMP", {RK_JUMP, 33, 5, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 25, 30)},
    {"WANDER", {RK_WANDER, 118, 61, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 30, 55)},
    {"BEND", {RK_BEND, 2, 37, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 20, 35)},
    {"QUAD", {RK_QUAD, 49, 84, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 20, 30)},
    {"BLIPS", {RK_BLIPS, 71, 22, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 35, 50)},
    {"WALK", {RK_WALK, 26, 103, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 30, 50)},
    {"CHORD", {RK_CHORD, 94, 46, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 10, 25, 65)},
};
static const preset_t BAY_PRESETS[] = {
    {"BONGO", {BK_BONGO, 21, 13, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 15, 30)},
    {"PLUCK", {BK_PLUCK, 58, 87, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 25, 35)},
    {"CHIME", {BK_CHIME, 7, 44, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 10, 25, 60)},
    {"FOLDED", {BK_FOLDED, 93, 70, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 1, FX(0, 0, 20, 30)},
    {"SWELL", {BK_SWELL, 36, 9, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 15, 20, 65)},
    {"DRONE", {BK_DRONE, 112, 58, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 10, 25, 70)},
};

static const preset_t DRUID_PRESETS[] = {
    {"PLUCK", {DK_PLUCK, 17, 60, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 20, 35)},
    {"BOWED", {DK_BOWED, 42, 9, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 10, 20, 55)},
    {"STRUCK", {DK_STRUCK, 66, 101, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 20, 40)},
    {"SITAR", {DK_SITAR, 5, 33, PATH_OPEN, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 25, 45)},
    {"RATTLE", {DK_RATTLE, 90, 72, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 15, 35)},
    {"HARP", {DK_HARP, 28, 118, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 10, 25, 65)},
    {"DRONE", {DK_DRONE, 51, 4, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 15, 20, 70)},
    {"BELL", {DK_BELL, 74, 88, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 25, 60)},
    {"BOWL", {DK_BOWL, 13, 56, PATH_AMBIENT, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 10, 20, 70)},
    {"PLATE", {DK_PLATE, 107, 25, PATH_EXP, 0, 0, 0, 0}, {0, 100, 127, 100}, 0, 0, FX(0, 0, 20, 45)},
};

/* EDIT 2 on RUSSOLO: the kind's own two parameters (Tonitor's names, to four letters) */
static const param_desc_t TN_RUS_D[RK_N][2] = {
    {{"RATE", F_BIPCT, -64, 63, 0, 0, 0}, {"CHNC", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"TONE", F_BIPCT, -64, 63, 0, 0, 0}, {"DENS", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"WIDT", F_BIPCT, -64, 63, 0, 0, 0}, {"WAND", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"HISS", F_BIPCT, -64, 63, 0, 0, 0}, {"DENS", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"RATI", F_BIPCT, -64, 63, 0, 0, 0}, {"DRFT", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"RATI", F_BIPCT, -64, 63, 0, 0, 0}, {"DRFT", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"RATI", F_BIPCT, -64, 63, 0, 0, 0}, {"DRFT", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"RATI", F_BIPCT, -64, 63, 0, 0, 0}, {"SUB", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"SPRD", F_BIPCT, -64, 63, 0, 0, 0}, {"CLCK", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"DENS", F_BIPCT, -64, 63, 0, 0, 0}, {"CHNG", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"SILN", F_BIPCT, -64, 63, 0, 0, 0}, {"JMPS", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"WIND", F_BIPCT, -64, 63, 0, 0, 0}, {"WAND", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"DENS", F_BIPCT, -64, 63, 0, 0, 0}, {"CLCK", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"DENS", F_BIPCT, -64, 63, 0, 0, 0}, {"CLCK", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"SPRD", F_BIPCT, -64, 63, 0, 0, 0}, {"RATE", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"STEP", F_BIPCT, -64, 63, 0, 0, 0}, {"RATE", F_BIPCT, -64, 63, 0, 0, 0}},
    {{"DPTH", F_BIPCT, -64, 63, 0, 0, 0}, {"RATE", F_BIPCT, -64, 63, 0, 0, 0}},
};
static const param_desc_t *tn_rus_desc(const track_t *t, uint32_t k)
{
    return k == 4u || k == 5u ? &TN_RUS_D[(uint32_t)t->p[P_E0] % RK_N][k - 4u] : 0;
}
static const param_desc_t TN_HV_NOIS = {"NOIS", F_BIPCT, -64, 63, 0, 0, 0};
static const param_desc_t *tn_hv_desc(const track_t *t, uint32_t k)   /* (GROUND AIR: MIX is the noise) */
{
    uint32_t kind = (uint32_t)t->p[P_E0] % HK_N;
    return k == 6u && (kind == HK_GROUND || kind == HK_AIR) ? &TN_HV_NOIS : 0;
}

#define TN_ED(names, n) {"KIND", F_ENUM, 0, (n) - 1, 0, names, 0}, {"SEED", F_INT, 0, 127, 0, 0, 0}, \
                        {"VAR", F_INT, 0, 127, 0, 0, 0}, {"PATH", F_ENUM, 0, PATH_N - 1, 0, N_TN_PATH, 0}
static const engine_t ENG_HIVE = {
    .name = "HIVE",
    .page_title = {"SWARM", "MACROS"},
    .edit = {TN_ED(N_HK, HK_N), {"DETN", F_BIPCT, -64, 63, 0, 0, 0}, {"MOVE", F_BIPCT, -64, 63, 0, 0, 0},
             {"MIX", F_BIPCT, -64, 63, 0, 0, 0}, {"CUT", F_BIPCT, -64, 63, 0, 0, 0}},
    .presets = HIVE_PRESETS,
    .npresets = NELEM(HIVE_PRESETS),
    .knob = {P_E4, P_E5, P_E6, P_E7},
    .poly = HV_POLY,
    .note_on = tn_hv_on,
    .render = tn_hv_render,
    .desc = tn_hv_desc,
    .block = tn_block,
    .ownenv = 1,
    .done = tn_hv_done,
    .mem = sizeof(tn_hive_mem_t),
};
static const engine_t ENG_RUS = {
    .name = "RUSSO",                    /* (RUSSOLO: the name as the screens fit it) */
    .page_title = {"NOISE", "MACROS"},
    .edit = {TN_ED(N_RK, RK_N), {"PAR1", F_BIPCT, -64, 63, 0, 0, 0}, {"PAR2", F_BIPCT, -64, 63, 0, 0, 0},
             {"CRSH", F_BIPCT, -64, 63, 0, 0, 0}, {"RAND", F_BIPCT, -64, 63, 0, 0, 0}},
    .presets = RUS_PRESETS,
    .npresets = NELEM(RUS_PRESETS),
    .knob = {P_E4, P_E5, P_E6, P_E7},
    .poly = 1,
    .note_on = tn_rus_on,
    .render = tn_rus_render,
    .desc = tn_rus_desc,
    .block = tn_block,
    .ownenv = 1,
    .done = tn_rus_done,
    .mem = sizeof(rus_t),
};
static const engine_t ENG_BAY = {
    .name = "BAYAR",                    /* (BAYAREA) */
    .page_title = {"WEST", "MACROS"},
    .edit = {TN_ED(N_BK, BK_N), {"SHAP", F_BIPCT, -64, 63, 0, 0, 0}, {"FOLD", F_BIPCT, -64, 63, 0, 0, 0},
             {"FM", F_BIPCT, -64, 63, 0, 0, 0}, {"DCY", F_BIPCT, -64, 63, 0, 0, 0}},
    .presets = BAY_PRESETS,
    .npresets = NELEM(BAY_PRESETS),
    .knob = {P_E4, P_E5, P_E6, P_E7},
    .poly = BA_POLY,
    .note_on = tn_ba_on,
    .render = tn_ba_render,
    .block = tn_block,
    .ownenv = 1,
    .done = tn_ba_done,
    .mem = sizeof(tn_bay_mem_t),
};
static const engine_t ENG_DRUID = {
    .name = "DRUID",
    .page_title = {"STRINGS", "RINGS"},
    .edit = {TN_ED(N_DK, DK_N), {"STRC", F_BIPCT, -64, 63, 0, 0, 0}, {"BRIT", F_BIPCT, -64, 63, 0, 0, 0},
             {"DAMP", F_BIPCT, -64, 63, 0, 0, 0}, {"POS", F_BIPCT, -64, 63, 0, 0, 0}},
    .presets = DRUID_PRESETS,
    .npresets = NELEM(DRUID_PRESETS),
    .knob = {P_E4, P_E5, P_E6, P_E7},
    .poly = DR_POLY,
    .note_on = tn_dr_on,
    .render = tn_dr_render,
    .block = tn_block,
    .ownenv = 1,
    .done = tn_dr_done,
    .mem = sizeof(tn_druid_mem_t),
};
#undef TN_ED

/* ---------------------------------------- the main loop: the level --- */
/* Tonitor's measures (hv_measure_on, ba_measure_on, rus_measure): C3 held (HIVE: at full), let go at 1378 blocks
 * (HIVE BAYAREA), 2067 blocks; the 75th percentile of 16-block windows brought to 0.1 RMS, no more than keeps the
 * loudest under half scale (RUSSOLO: at most x1). Here CAL_MPASS blocks a pass of the main loop */
#define TN_MBLOCKS 2067u
#define TN_MOFF 1378u
static union { hv_voice_t h; rus_t r; ba_voice_t b; dr_voice_t d; } tn_probe __attribute__((section(".pool")));
static int32_t tn_mwin[TN_MBLOCKS / 16u + 1u];
static struct { int8_t part; uint8_t eng; uint32_t key, blk, nwin; int64_t acc; int32_t peak; } tn_m = {-1, 0, 0, 0, 0, 0, 1};

static void tn_measure_start(uint32_t p)
{
    tn_design_t *d = &tn_des[p][tn_cur[p] & 1u];
    uint32_t e = (tn_key[p] >> 22) & 31u;
    memset(&tn_probe, 0, sizeof tn_probe);
    if (e == ENGI_HIVE) {
        hv_init(&tn_probe.h, d->h.seed ^ 0x77u);
        hv_note_on(&tn_probe.h, &d->h, 48, 127, 1);
        tn_probe.h.hold = 1;
    } else if (e == ENGI_RUS) {
        rus_init(&tn_probe.r, d->r.seed ^ 0x77u);
        rus_note_on(&tn_probe.r, &d->r, 48);
    } else if (e == ENGI_BAY) {
        ba_init(&tn_probe.b, d->b.seed ^ 0x77u);
        ba_note_on(&tn_probe.b, &d->b, 48, 127, 1);
    } else {
        dr_init(&tn_probe.d, d->d.seed ^ 0x77u);
        dr_note_on(&tn_probe.d, &d->d, 48, 1);
    }
    tn_measured[p] = 1;
    tn_m.part = (int8_t)p;
    tn_m.eng = (uint8_t)e;
    tn_m.key = tn_key[p];
    tn_m.blk = tn_m.nwin = 0;
    tn_m.acc = 0;
    tn_m.peak = 1;
}
static void tn_measure_step(void)
{
    uint32_t p = (uint32_t)tn_m.part, b, k, i, e = tn_m.eng;
    tn_design_t *d, probe_d;
    int32_t out[CTL];
    if (tn_m.part < 0)
        return;
    if (tn_key[p] != tn_m.key) {                       /* drawn again meanwhile: measure that one */
        tn_measure_start(p);
        return;
    }
    d = &tn_des[p][tn_cur[p] & 1u];
    probe_d = *d;
    *tn_out_of(e, &probe_d) = 4096;
    for (b = 0; b < CAL_MPASS && tn_m.blk < TN_MBLOCKS; b++, tn_m.blk++) {
        int live;
        if (tn_m.blk == TN_MOFF) {
            if (e == ENGI_HIVE)
                hv_note_off(&tn_probe.h);
            else if (e == ENGI_BAY)
                ba_note_off(&tn_probe.b, &probe_d.b);
            else if (e == ENGI_DRUID)
                dr_note_off(&tn_probe.d);
        }
        live = e == ENGI_HIVE ? hv_render(&tn_probe.h, &probe_d.h, out, CTL)
             : e == ENGI_RUS ? rus_render(&tn_probe.r, &probe_d.r, out)
             : e == ENGI_BAY ? ba_render(&tn_probe.b, &probe_d.b, out, CTL) : dr_render(&tn_probe.d, &probe_d.d, out, CTL);
        if (!live)
            memset(out, 0, sizeof out);
        for (i = 0; i < CTL; i++) {
            int32_t a = out[i] < 0 ? -out[i] : out[i];
            tn_m.acc += ((int64_t)out[i] * out[i]) >> 6;
            if (a > tn_m.peak)
                tn_m.peak = a;
        }
        if ((tn_m.blk & 15u) == 15u) {
            if (tn_m.nwin < NELEM(tn_mwin))
                tn_mwin[tn_m.nwin++] = (int32_t)((tn_m.acc >> 9) > 0x7FFFFFFF ? 0x7FFFFFFF : (tn_m.acc >> 9));
            tn_m.acc = 0;
        }
    }
    if (tn_m.blk < TN_MBLOCKS)
        return;
    for (b = 1; b < tn_m.nwin; b++)
        for (k = b; k > 0 && tn_mwin[k - 1] > tn_mwin[k]; k--) {
            int32_t tmp = tn_mwin[k];
            tn_mwin[k] = tn_mwin[k - 1];
            tn_mwin[k - 1] = tmp;
        }
    {
        uint32_t root = tn_m.nwin ? cal_isqrt((uint32_t)tn_mwin[tn_m.nwin * 3u / 4u]) : 0;
        int32_t g = root ? (int32_t)(1677722u / root) : 4096 * 8;
        int32_t gp = (int32_t)((uint32_t)(Q15 / 2) * 4096u / (uint32_t)tn_m.peak);
        g = g < gp ? g : gp;
        *tn_out_of(e, d) = e == ENGI_RUS ? tn_clamp(g, 300, 4096) : tn_clamp(g, 64, 4096 * (e == ENGI_DRUID ? 48 : 16));
    }
    tn_m.part = -1;
}
/* each pass of the main loop: a part's new design measured (tn_block drew it), CAL_MPASS blocks a pass */
static void tn_poll(void)
{
    uint32_t p;
    if (tn_m.part < 0)
        for (p = 0; p < NPART; p++)
            if (TN_IS(trk[p].eng_req % NENGINES) && tn_key[p] && !tn_measured[p] &&
                ((tn_key[p] >> 22) & 31u) == trk[p].eng_req % NENGINES) {
                tn_measure_start(p);
                break;
            }
    tn_measure_step();
}
