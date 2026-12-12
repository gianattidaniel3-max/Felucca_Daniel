/* SPDX-License-Identifier: GPL-3.0-only
 * Felucca_Daniel: the SOUND GENERATOR. A new sound for the selected track, drawn from a family, on a path; or the
 * sound it has, varied. After Tonitor's way of making sounds (nzimas, GPL-3.0-only: github.com/nzimas/tonitor):
 * no knob is turned at random; a family says what kind of sound it is (a kick, a mallet, a drone ...) and its
 * draw stays inside what that kind can be.
 *
 * On the FM-1: the EDIT layer's black keys (ui_layer.c EQA), on the engines that have families:
 *   black keys 1..n  a family: a new sound of it, each press another (the key of the last one lit)
 *   then OP|AM|EX    the path, OPEN AMBIENT EXPERIMENTAL in turn (the cell shows it; lit when not OPEN): AMBIENT slower, softer and
 *                    longer, EXPERIMENTAL harder and brighter
 * A new sound is a sound load (as a preset: the steps stay, SAVE held undoes it, the editor gets RELOAD); VAR is
 * one edit (SAVE held undoes it). The preset's name stays on the screen; the message says the family.
 *
 * FM6: a patch of its own (SLOT OWN), the macros at their centre. IMPACT MALLET PLUCK BELL DRONE NOISE are Tonitor's
 * FM families (its fm.c: IMPACT generation 4, METAL as BELL, BRUIT as NOISE), with its shaping, its AMBIENT and
 * EXPERIMENTAL and its mutations (VAR); KICK SNARE HAT are Felucca_Daniel's. ANALOG PHYS GRAIN: ranges of their
 * parameters per family (GN_*), the envelope, ENV -> PITCH / FILTER, MONO and the sends with them. */

#include "gn_rnd.h"                                     /* tnr_t and its draws, tn_clamp, PATH_* */

#define GN_FM6 (!FELUCCA_VARIANT_B)                   /* FM6's draws: box A's (Felucca_Daniel) */
static const char *const GN_PATH_NAME[PATH_N] = {"OPEN", "AMBIENT", "EXPERIMENTAL"};
static const char *const GN_PATH_ABBR[PATH_N] = {"OP", "AM", "EX"};   /* (a cell holds 2 characters) */

/* -------------------------------------- FM6: Tonitor's FM families --- */
static uint8_t *fm_op(uint8_t *p, int n) { return p + (6 - n) * FP_OP; }

static void fm_env(uint8_t *op, int r1, int r2, int r3, int r4, int l1, int l2, int l3, int l4)
{
    op[FP_R1] = (uint8_t)tn_clamp(r1, 0, 99);
    op[FP_R1 + 1] = (uint8_t)tn_clamp(r2, 0, 99);
    op[FP_R1 + 2] = (uint8_t)tn_clamp(r3, 0, 99);
    op[FP_R1 + 3] = (uint8_t)tn_clamp(r4, 0, 99);
    op[FP_L1] = (uint8_t)tn_clamp(l1, 0, 99);
    op[FP_L1 + 1] = (uint8_t)tn_clamp(l2, 0, 99);
    op[FP_L1 + 2] = (uint8_t)tn_clamp(l3, 0, 99);
    op[FP_L1 + 3] = (uint8_t)tn_clamp(l4, 0, 99);
}
/* a ratio as the DX7 has it: coarse (0 = 0.5, 1..31) x (1 + fine / 100); x in hundredths. Generations 0 and 1
 * worked the fine out 100 times too large, so nearly every ratio became (its coarse + 1) x 1.99 -- 1.00 and 1.41
 * both 3.98: the patches two octaves up and most of their ratios lost. Kept so for them (their sounds are drawn
 * again exactly); generation 2 has the ratios as they were meant */
static void fm_ratio(uint8_t *op, int32_t x100)
{
    int32_t c, f, k = 1;                            /* (Tonitor generation 2 on: the ratios as meant) */
    op[FP_MODE] = 0;
    if (x100 < 100) {
        op[FP_FC] = 0;
        op[FP_FF] = (uint8_t)tn_clamp((x100 - 50) * 2, 0, 99);
        return;
    }
    c = tn_clamp(x100 / 100, 1, 31);
    f = (x100 * k / c) - 100;                       /* the fine that makes c x (1 + f / 100) = x */
    if (f > 99) {
        c = tn_clamp(c + 1, 1, 31);
        f = (x100 * k / c) - 100;
    }
    op[FP_FC] = (uint8_t)c;
    op[FP_FF] = (uint8_t)tn_clamp(f, 0, 99);
}
/* a fixed frequency: 10^decade x 10^(fine / 100) Hz (decade 0..3: 1, 10, 100, 1000 Hz) */
static void fm_fixed(uint8_t *op, int decade, int fine)
{
    op[FP_MODE] = 1;
    op[FP_FC] = (uint8_t)tn_clamp(decade, 0, 3);
    op[FP_FF] = (uint8_t)tn_clamp(fine, 0, 99);
}

static uint32_t fm_carriers_of(const uint8_t *p) { return fm6_carriers(p[FP_ALG] & 31u); }
static int fm_is_carrier(const uint8_t *p, int n) { return (fm_carriers_of(p) >> (6 - n)) & 1u; }
static int fm_ncarriers(const uint8_t *p)
{
    int n, c = 0;
    for (n = 1; n <= 6; n++)
        c += fm_is_carrier(p, n);
    return c;
}

static void fm_name(uint8_t *p, const char *s)
{
    int i;
    for (i = 0; i < 10; i++)
        p[FP_NAME + i] = *s ? (uint8_t)*s++ : ' ';
}

/* the voice's defaults: no pitch envelope, a quiet LFO, no transpose */
static void fm_voice_defaults(uint8_t *p)
{
    int i;
    memset(p, 0, FP_SIZE + 1u);
    for (i = 0; i < 4; i++) {
        p[FP_PR1 + i] = 99;
        p[FP_PL1 + i] = 50;
    }
    p[FP_OKS] = 1;
    p[FP_LFS] = 35;
    p[FP_LFW] = 4;
    p[FP_LPMS] = 3;
    p[FP_TRNSP] = 24;
    for (i = 1; i <= 6; i++) {
        uint8_t *op = fm_op(p, i);
        fm_env(op, 99, 99, 99, 99, 99, 99, 99, 0);
        op[FP_BP] = 39;
        op[FP_DET] = 7;
        op[FP_FC] = 1;
        op[FP_OL] = 0;
    }
}

/* algorithm sets (0-based: the DX7's number - 1) */
static const uint8_t ALG_MANY[6] = {31, 30, 24, 23, 21, 28};     /* mostly carriers: additive, bells */
static const uint8_t ALG_PAIRS[6] = {4, 5, 21, 20, 18, 0};       /* pairs and stacks */
static const uint8_t ALG_DEEP[6] = {0, 1, 2, 3, 6, 15};          /* long modulator chains */

static int32_t inharm_ratio(tnr_t *r)              /* hundredths: the ratios of bells, plates and gongs */
{
    static const int16_t R[14] = {141, 173, 200, 224, 276, 300, 317, 350, 411, 541, 593, 713, 864, 1100};
    int32_t x = R[tnr_below(r, 14)];
    return x + tnr_in(r, -8, 8);
}

static void fm_gen_metal(uint8_t *p, tnr_t *r)
{
    int n, k = 0;
    p[FP_ALG] = ALG_MANY[tnr_below(r, 6)];
    p[FP_FB] = (uint8_t)tnr_below(r, 4);
    for (n = 1; n <= 6; n++) {
        uint8_t *op = fm_op(p, n);
        if (fm_is_carrier(p, n)) {
            int32_t ratio = k == 0 ? 100 : inharm_ratio(r) * (tnr_chance(r, 25) ? 2 : 1);
            int32_t dec = 30 + tnr_below(r, 25) - (ratio > 400 ? 12 : 0) - k * 3;   /* high partials die first */
            fm_ratio(op, ratio);
            fm_env(op, 99, dec, dec - tnr_below(r, 15), 20 + tnr_below(r, 30), 99, 70 + tnr_below(r, 25), 0, 0);
            op[FP_OL] = (uint8_t)(k == 0 ? 99 : 80 + tnr_below(r, 18));
            op[FP_RS] = (uint8_t)(2 + tnr_below(r, 5));
            op[FP_DET] = (uint8_t)(4 + tnr_below(r, 7));
            k++;
        } else {
            fm_ratio(op, inharm_ratio(r));
            fm_env(op, 99, 40 + tnr_below(r, 30), 30 + tnr_below(r, 30), 40, 99, 60, 0, 0);
            op[FP_OL] = (uint8_t)(55 + tnr_below(r, 30));
        }
    }
    p[FP_LFS] = (uint8_t)tnr_in(r, 20, 45);
    p[FP_LAMD] = (uint8_t)tnr_below(r, 15);
    p[FP_LPMD] = (uint8_t)tnr_below(r, 6);
}
static void fm_gen_drone(uint8_t *p, tnr_t *r)
{
    static const int16_t NEAR[8] = {50, 100, 100, 200, 300, 100, 400, 150};
    int n;
    p[FP_ALG] = ALG_PAIRS[tnr_below(r, 6)];
    p[FP_FB] = (uint8_t)(2 + tnr_below(r, 5));
    for (n = 1; n <= 6; n++) {
        uint8_t *op = fm_op(p, n);
        int32_t ratio = NEAR[tnr_below(r, 8)] + tnr_below(r, 4);    /* near-harmonic, a little off */
        fm_ratio(op, ratio);
        op[FP_DET] = (uint8_t)tnr_below(r, 15);                    /* detuned: the pairs beat */
        if (fm_is_carrier(p, n)) {
            fm_env(op, 10 + tnr_below(r, 25), 20 + tnr_below(r, 20), 15, 12 + tnr_below(r, 20), 95, 99,
                   85 + tnr_below(r, 14), 0);
            op[FP_OL] = (uint8_t)(88 + tnr_below(r, 11));
            op[FP_AMS] = (uint8_t)tnr_below(r, 2);
        } else {
            /* the index wanders: up slowly, somewhere else even more slowly, held there */
            fm_env(op, 5 + tnr_below(r, 25), 3 + tnr_below(r, 15), 2 + tnr_below(r, 12), 20, 50 + tnr_below(r, 50),
                   tnr_below(r, 99), 40 + tnr_below(r, 59), 0);
            op[FP_OL] = (uint8_t)(60 + tnr_below(r, 32));
        }
    }
    p[FP_LFS] = (uint8_t)tnr_in(r, 2, 18);
    p[FP_LFW] = (uint8_t)(tnr_chance(r, 50) ? 0 : 4);
    p[FP_LPMD] = (uint8_t)tnr_in(r, 2, 12);
    p[FP_LAMD] = (uint8_t)tnr_in(r, 0, 25);
    p[FP_LPMS] = (uint8_t)tnr_in(r, 2, 4);
}
static void fm_gen_bruit(uint8_t *p, tnr_t *r)
{
    int n;
    static const uint8_t FBALG[6] = {31, 5, 3, 16, 0, 7};    /* algorithms whose feedback operator matters */
    p[FP_ALG] = FBALG[tnr_below(r, 6)];
    p[FP_FB] = (uint8_t)(6 + tnr_below(r, 2));
    for (n = 1; n <= 6; n++) {
        uint8_t *op = fm_op(p, n);
        if (tnr_chance(r, 45))
            fm_fixed(op, 2 + tnr_below(r, 2), tnr_below(r, 100));
        else
            fm_ratio(op, tnr_in(r, 300, 2500));
        if (fm_is_carrier(p, n)) {
            int sust = tnr_chance(r, 60);
            fm_env(op, tnr_in(r, 40, 99), tnr_in(r, 20, 60), tnr_in(r, 15, 50), tnr_in(r, 25, 60), 99,
                   tnr_in(r, 60, 95), sust ? tnr_in(r, 60, 90) : 0, 0);
            op[FP_OL] = (uint8_t)tnr_in(r, 85, 99);
        } else {
            fm_env(op, tnr_in(r, 30, 99), tnr_in(r, 10, 50), tnr_in(r, 10, 50), 40, 99, tnr_in(r, 70, 99),
                   tnr_in(r, 70, 99), 0);
            op[FP_OL] = (uint8_t)tnr_in(r, 82, 99);
        }
    }
    p[FP_LFW] = 5;                                  /* sample and hold */
    p[FP_LFS] = (uint8_t)tnr_in(r, 45, 92);
    p[FP_LPMD] = (uint8_t)tnr_in(r, 15, 70);
    p[FP_LPMS] = (uint8_t)tnr_in(r, 4, 7);
    p[FP_LAMD] = (uint8_t)tnr_in(r, 0, 40);
}
/* ------------------------------------------------- generation 3's families --- */
/* plucked strings, bright or dark: the modulators die quickly (the attack's brightness), the carriers die away */
static void fm_gen_pluck(uint8_t *p, tnr_t *r)
{
    static const uint8_t ALG[6] = {4, 5, 0, 1, 15, 21};
    int n, dark = tnr_chance(r, 45);
    p[FP_ALG] = ALG[tnr_below(r, 6)];
    p[FP_FB] = (uint8_t)tnr_in(r, 0, dark ? 3 : 6);
    for (n = 1; n <= 6; n++) {
        uint8_t *op = fm_op(p, n);
        if (fm_is_carrier(p, n)) {
            fm_ratio(op, tnr_chance(r, 75) ? 100 : tnr_chance(r, 50) ? 200 : 50);
            fm_env(op, 99, tnr_in(r, 28, 52), tnr_in(r, 20, 40), tnr_in(r, 35, 60), 99, tnr_in(r, 40, 75), 0, 0);
            op[FP_OL] = (uint8_t)tnr_in(r, 92, 99);
            op[FP_DET] = (uint8_t)tnr_in(r, 5, 9);
        } else {
            static const int16_t BR[6] = {100, 200, 300, 100, 400, 500};
            fm_ratio(op, dark ? (tnr_chance(r, 70) ? 100 : 200) : BR[tnr_below(r, 6)]);
            fm_env(op, 99, tnr_in(r, dark ? 55 : 45, dark ? 85 : 75), tnr_in(r, 30, 60), tnr_in(r, 40, 70), 99,
                   tnr_in(r, 0, dark ? 25 : 45), 0, 0);
            op[FP_OL] = (uint8_t)(dark ? tnr_in(r, 55, 76) : tnr_in(r, 74, 92));
        }
        op[FP_RS] = (uint8_t)tnr_in(r, 3, 6);              /* (higher strings die quicker) */
        op[FP_KVS] = (uint8_t)tnr_in(r, 0, 3);
    }
    p[FP_LAMD] = 0;
    p[FP_LPMD] = (uint8_t)tnr_in(r, 0, 4);
    if (dark && p[FP_TRNSP] >= 12u && tnr_chance(r, 40))
        p[FP_TRNSP] -= 12;
}
/* struck bars: marimba, vibraphone, kalimba -- a high modulator's knock, gone at once; the bar rings on */
static void fm_gen_mallet(uint8_t *p, tnr_t *r)
{
    static const int16_t KNOCK[6] = {350, 400, 700, 1000, 540, 314};
    int n;
    p[FP_ALG] = ALG_PAIRS[tnr_below(r, 6)];
    p[FP_FB] = (uint8_t)tnr_below(r, 3);
    for (n = 1; n <= 6; n++) {
        uint8_t *op = fm_op(p, n);
        if (fm_is_carrier(p, n)) {
            fm_ratio(op, tnr_chance(r, 70) ? 100 : tnr_chance(r, 50) ? 400 : 1000);
            fm_env(op, 99, tnr_in(r, 32, 55), tnr_in(r, 25, 45), tnr_in(r, 35, 60), 99, tnr_in(r, 30, 60), 0, 0);
            op[FP_OL] = (uint8_t)tnr_in(r, 88, 99);
            if (tnr_chance(r, 30))
                op[FP_AMS] = 2;                            /* (a vibraphone's motor) */
        } else {
            fm_ratio(op, KNOCK[tnr_below(r, 6)] + tnr_in(r, -6, 6));
            fm_env(op, 99, tnr_in(r, 75, 95), tnr_in(r, 50, 80), 60, 99, tnr_in(r, 0, 20), 0, 0);
            op[FP_OL] = (uint8_t)tnr_in(r, 68, 90);
        }
        op[FP_RS] = (uint8_t)tnr_in(r, 2, 5);
    }
    p[FP_LFW] = 4;
    p[FP_LFS] = (uint8_t)tnr_in(r, 30, 45);
    p[FP_LAMD] = (uint8_t)tnr_in(r, 0, 30);
    p[FP_LPMD] = 0;
}
/* generation 4: IMPACT as struck things of many kinds -- a falling pitch (the old one's every sound) now one kind in
 * ten; the tone moved about (the carriers' ratios, the octave) */
static void fm_gen_impact4(uint8_t *p, tnr_t *r)
{
    static const int16_t SKIN[6] = {100, 159, 214, 230, 265, 292};   /* a drum skin's modes */
    static const int16_t WOOD[5] = {100, 200, 300, 400, 275};
    int n, kind = (int)tnr_below(r, 100), fb;
    kind = kind < 22 ? 0 : kind < 42 ? 1 : kind < 62 ? 2 : kind < 78 ? 3 : kind < 90 ? 4 : 5;
    p[FP_ALG] = kind == 2 || kind == 3 ? ALG_MANY[tnr_below(r, 6)]
                : tnr_chance(r, 50) ? ALG_PAIRS[tnr_below(r, 6)] : ALG_DEEP[tnr_below(r, 6)];
    fb = kind == 4 ? tnr_in(r, 5, 7) : (int)tnr_below(r, 4);
    p[FP_FB] = (uint8_t)fb;
    for (n = 1; n <= 6; n++) {
        uint8_t *op = fm_op(p, n);
        if (fm_is_carrier(p, n)) {
            int dec = kind == 0 ? tnr_in(r, 45, 75) : kind == 2 ? tnr_in(r, 15, 45) : kind == 4 ? tnr_in(r, 50, 80)
                                                                                      : tnr_in(r, 30, 60);
            fm_ratio(op, kind == 0 ? (tnr_chance(r, 50) ? 50 : 100)
                         : kind == 1 ? WOOD[tnr_below(r, 5)] + tnr_in(r, -4, 4)
                         : kind == 2 ? inharm_ratio(r)
                         : kind == 3 ? SKIN[tnr_below(r, 6)] + tnr_in(r, -3, 3)
                         : kind == 4 ? tnr_in(r, 50, 400)
                                     : (tnr_chance(r, 60) ? 100 : inharm_ratio(r)));
            fm_env(op, 99, dec, tnr_in(r, 20, 50), tnr_in(r, 30, 60), 99, tnr_in(r, 0, 40), 0, 0);
            op[FP_OL] = (uint8_t)tnr_in(r, 88, 99);
            op[FP_DET] = (uint8_t)tnr_in(r, 4, 10);
        } else {
            if (kind == 0 || kind == 4 || tnr_chance(r, 25))
                fm_fixed(op, kind == 0 ? tnr_in(r, 1, 2) : tnr_in(r, 2, 3), tnr_below(r, 100));   /* a thud, a crack */
            else
                fm_ratio(op, kind == 1 ? tnr_in(r, 300, 900) : kind == 3 ? tnr_in(r, 100, 300)
                                                              : tnr_chance(r, 50) ? inharm_ratio(r) : tnr_in(r, 50, 700));
            fm_env(op, 99, kind == 1 ? tnr_in(r, 80, 99) : tnr_in(r, 55, 90), tnr_in(r, 40, 70), 50, 99,
                   tnr_in(r, 0, 40), 0, 0);   /* the strike's brightness, gone first */
            op[FP_OL] = (uint8_t)(kind == 2 ? tnr_in(r, 50, 80) : tnr_in(r, 70, 99));
        }
        op[FP_RS] = (uint8_t)tnr_below(r, 5);
    }
    if (tnr_chance(r, 30))                                 /* (an octave down or up) */
        p[FP_TRNSP] = (uint8_t)(tnr_chance(r, 60) ? 12 : 36);
    if (kind == 5) {                                       /* the pitch falling to the note: now and then */
        p[FP_PL1 + 3] = (uint8_t)tnr_in(r, 58, 80);
        p[FP_PL1] = p[FP_PL1 + 1] = p[FP_PL1 + 2] = 50;
        p[FP_PR1] = (uint8_t)tnr_in(r, 60, 92);
        p[FP_PR1 + 1] = p[FP_PR1 + 2] = 99;
    } else if (tnr_chance(r, 15)) {                        /* .. or barely: a strike's slight settling */
        p[FP_PL1 + 3] = (uint8_t)tnr_in(r, 51, 54);
        p[FP_PR1] = (uint8_t)tnr_in(r, 70, 95);
    }
    p[FP_LAMD] = 0;
    p[FP_LPMD] = 0;
}
/* generation 1's care, on every patch: no screaming sidebands, the brightness scaled down the keyboard */
static void fm_shape1(uint8_t *p, uint32_t path, tnr_t *r)
{
    int n;
    for (n = 1; n <= 6; n++) {
        uint8_t *op = fm_op(p, n);
        if (!fm_is_carrier(p, n)) {
            int32_t ratio = op[FP_MODE] ? 0 : (op[FP_FC] ? op[FP_FC] : 1) * (100 + op[FP_FF]) / 100;
            if (ratio > 4 && path != PATH_EXP)          /* sidebands far up alias and scream */
                op[FP_OL] = (uint8_t)tn_clamp(op[FP_OL] - tn_clamp((ratio - 4) * 2, 0, 12), 0, 99);
            op[FP_BP] = (uint8_t)tnr_in(r, 36, 46);    /* about C3 .. A3 */
            op[FP_RD] = (uint8_t)tnr_in(r, 12, path == PATH_EXP ? 25 : 40);   /* up the keyboard: less bright */
            op[FP_RC] = 1;                              /* (-EXP) */
            op[FP_LD] = (uint8_t)tnr_in(r, 0, 18);      /* down it: less mud */
            op[FP_LC] = 0;                              /* (-LIN) */
        } else if (op[FP_RS] == 0)
            op[FP_RS] = (uint8_t)tnr_in(r, 1, 3);       /* the higher, the quicker its envelope, a little */
    }
}
/* generation 1's mutations: a patch bent, not broken */
static void fm_mutate1(uint8_t *p, uint32_t path, tnr_t *r)
{
    int n = 1 + tnr_below(r, 6);
    uint8_t *op = fm_op(p, n);
    switch (tnr_below(r, 7)) {
    case 0:                                             /* one operator detuned against the rest: a slow beat */
        op[FP_DET] = (uint8_t)(tnr_chance(r, 50) ? tnr_in(r, 0, 3) : tnr_in(r, 11, 14));
        break;
    case 1: {                                           /* an envelope turned over: it grows as it holds */
        uint8_t t = op[FP_L1];
        op[FP_L1] = (uint8_t)tnr_below(r, 40);
        op[FP_L1 + 2] = t > 60 ? t : 80;
        op[FP_R1 + 2] = (uint8_t)tnr_in(r, 5, 30);
        break;
    }
    case 2:                                             /* the LFO waits, then moves the timbre */
        p[FP_LFD] = (uint8_t)tnr_in(r, 40, 90);
        if (!fm_is_carrier(p, n))
            op[FP_AMS] = (uint8_t)tnr_in(r, 1, 3);
        if (!p[FP_LAMD])
            p[FP_LAMD] = (uint8_t)tnr_in(r, 15, 45);
        break;
    case 3:                                             /* an octave down */
        if (p[FP_TRNSP] >= 12)
            p[FP_TRNSP] -= 12;
        break;
    case 4:                                             /* a partial nailed to a frequency (the edgier paths only) */
        if (path != PATH_AMBIENT)
            fm_fixed(op, tnr_in(r, 1, 3), tnr_below(r, 100));
        break;
    case 5:                                             /* more feedback */
        p[FP_FB] = (uint8_t)tn_clamp(p[FP_FB] + tnr_in(r, 1, 3), 0, path == PATH_AMBIENT ? 5 : 7);
        break;
    default:                                            /* the modulator's ratio moved to a neighbour */
        if (!fm_is_carrier(p, n) && !op[FP_MODE])
            fm_ratio(op, tn_clamp(((op[FP_FC] ? op[FP_FC] : 1) * (100 + op[FP_FF])) + (tnr_chance(r, 50) ? 100 : -50), 50, 3100));
        break;
    }
}
/* AMBIENT: slower, darker, longer, stiller */
static void fm_ambient(uint8_t *p, int32_t struck, tnr_t *r)
{
    int n, i;
    for (n = 1; n <= 6; n++) {
        uint8_t *op = fm_op(p, n);
        if (fm_is_carrier(p, n)) {
            if (!struck || tnr_chance(r, 50))
                                                              /* swells (a bell, a pluck may keep its strike) */
                op[FP_R1] = (uint8_t)tn_clamp(op[FP_R1], 0, tnr_in(r, 18, 55));
            op[FP_R1 + 3] = (uint8_t)tn_clamp(op[FP_R1 + 3], 0, tnr_in(r, 8, 28));   /* long tails */
        } else
            op[FP_OL] = (uint8_t)tn_clamp(op[FP_OL] - tnr_in(r, 4, 14), 0, 99);      /* darker */
    }
    p[FP_FB] = (uint8_t)tn_clamp(p[FP_FB], 0, 5);
    p[FP_LFS] = (uint8_t)tn_clamp(p[FP_LFS], 0, 28);
    if (p[FP_LPMS] >= 5u) {                                   /* no sirens */
        p[FP_LPMS] = 3;
        p[FP_LPMD] = (uint8_t)tn_clamp(p[FP_LPMD], 0, 10);
    }
    for (i = 0; i < 4; i++)                                   /* the glissandi narrowed to a third */
        p[FP_PL1 + i] = (uint8_t)(50 + (p[FP_PL1 + i] - 50) / 3);
    if (p[FP_TRNSP] >= 24u && tnr_chance(r, 35))
        p[FP_TRNSP] -= 12;                                    /* an octave down */
}
/* EXPERIMENTAL: brighter, harder */
static void fm_experimental(uint8_t *p, tnr_t *r)
{
    int n;
    for (n = 1; n <= 6; n++)
        if (!fm_is_carrier(p, n))
            fm_op(p, n)[FP_OL] = (uint8_t)tn_clamp(fm_op(p, n)[FP_OL] + tnr_in(r, 0, 10), 0, 99);
}

/* ------------------------------------ FM6: Felucca_Daniel's drums --- */
/* all three on algorithm 5 (three pairs: 2 -> 1, 4 -> 3, 6 -> 5, the feedback on 6); one-shot envelopes (L2 L3 0) */
static void fm_hit_env(uint8_t *op, int dec) { fm_env(op, 99, dec, 50, 45, 99, 0, 0, 0); }
static void fm_pitch_drop(uint8_t *p, int from, int rate)   /* the pitch falls from `from` (50: none) to the note */
{
    p[FP_PL1] = p[FP_PL1 + 1] = p[FP_PL1 + 2] = 50;
    p[FP_PL1 + 3] = (uint8_t)tn_clamp(from, 0, 99);
    p[FP_PR1] = (uint8_t)tn_clamp(rate, 0, 99);
    p[FP_PR1 + 1] = p[FP_PR1 + 2] = p[FP_PR1 + 3] = 99;
}
/* a kick: a sine (or its octave below) falling an octave or two, a modulator's short thump, a click on top */
static void fm_gen_kick(uint8_t *p, tnr_t *r)
{
    static const int16_t THUMP[3] = {100, 200, 50};
    uint8_t *op;
    p[FP_ALG] = 4;
    p[FP_FB] = (uint8_t)tnr_below(r, 3);
    op = fm_op(p, 1);
    fm_ratio(op, tnr_chance(r, 50) ? 50 : 100);
    fm_hit_env(op, tnr_in(r, 42, 62));
    op[FP_OL] = 99;
    op = fm_op(p, 2);
    fm_ratio(op, THUMP[tnr_below(r, 3)]);
    fm_hit_env(op, tnr_in(r, 68, 90));
    op[FP_OL] = (uint8_t)tnr_in(r, 45, 78);
    op = fm_op(p, 3);                                   /* the click: a fixed 1 .. 4 kHz, gone at once */
    fm_fixed(op, 3, tnr_in(r, 0, 60));
    fm_hit_env(op, tnr_in(r, 86, 96));
    op[FP_OL] = (uint8_t)tnr_in(r, 45, 72);
    op = fm_op(p, 4);
    fm_fixed(op, 3, tnr_below(r, 100));
    fm_hit_env(op, tnr_in(r, 86, 96));
    op[FP_OL] = (uint8_t)tnr_in(r, 55, 90);
    fm_op(p, 5)[FP_OL] = 0;
    fm_op(p, 6)[FP_OL] = 0;
    fm_pitch_drop(p, tnr_in(r, 70, 88), tnr_in(r, 55, 75));
    p[FP_LAMD] = p[FP_LPMD] = 0;
}
/* a snare: a body (two drum modes) and a noise (a fixed high pair with all the feedback) */
static void fm_gen_snare(uint8_t *p, tnr_t *r)
{
    static const int16_t MODE2[4] = {159, 214, 230, 265};
    uint8_t *op;
    p[FP_ALG] = 4;
    p[FP_FB] = 7;
    op = fm_op(p, 1);
    fm_ratio(op, 100);
    fm_hit_env(op, tnr_in(r, 55, 68));
    op[FP_OL] = (uint8_t)tnr_in(r, 88, 97);
    op = fm_op(p, 2);
    fm_ratio(op, tnr_in(r, 150, 250));
    fm_hit_env(op, tnr_in(r, 72, 90));
    op[FP_OL] = (uint8_t)tnr_in(r, 40, 66);
    op = fm_op(p, 3);
    fm_ratio(op, MODE2[tnr_below(r, 4)] + tnr_in(r, -3, 3));
    fm_hit_env(op, tnr_in(r, 58, 72));
    op[FP_OL] = (uint8_t)tnr_in(r, 68, 85);
    fm_op(p, 4)[FP_OL] = 0;
    op = fm_op(p, 5);                                   /* the snares: 2.5 .. 10 kHz, noisy from operator 6 */
    fm_fixed(op, 3, tnr_in(r, 40, 99));
    fm_hit_env(op, tnr_in(r, 48, 66));
    op[FP_OL] = (uint8_t)tnr_in(r, 86, 97);
    op = fm_op(p, 6);
    fm_fixed(op, 3, tnr_below(r, 100));
    fm_hit_env(op, tnr_in(r, 40, 60));
    op[FP_OL] = 99;
    fm_pitch_drop(p, tnr_in(r, 54, 62), tnr_in(r, 60, 82));
    p[FP_LAMD] = p[FP_LPMD] = 0;
}
/* a hat: three high fixed carriers rung by inharmonic modulators; closed (most) or open */
static void fm_gen_hat(uint8_t *p, tnr_t *r)
{
    int n, open = tnr_chance(r, 30), dec = open ? tnr_in(r, 38, 55) : tnr_in(r, 68, 86);
    p[FP_ALG] = 4;
    p[FP_FB] = (uint8_t)tnr_in(r, 5, 7);
    for (n = 1; n <= 6; n++) {
        uint8_t *op = fm_op(p, n);
        if (n & 1) {
            fm_fixed(op, 3, tnr_in(r, 50, 99));
            fm_hit_env(op, dec + tnr_in(r, -4, 4));
            op[FP_OL] = (uint8_t)(n == 1 ? 99 : tnr_in(r, 80, 95));
        } else {
            fm_fixed(op, 3, tnr_below(r, 100));
            fm_hit_env(op, dec - tnr_in(r, 0, 10));
            op[FP_OL] = (uint8_t)tnr_in(r, 85, 99);
        }
    }
    fm_pitch_drop(p, 50, 99);
    p[FP_LAMD] = p[FP_LPMD] = 0;
}

enum { FMF_KICK, FMF_SNARE, FMF_HAT, FMF_IMPACT, FMF_MALLET, FMF_PLUCK, FMF_BELL, FMF_DRONE, FMF_NOISE, FMF_N };
static const char *const FMF_NAME[FMF_N] = {"KICK", "SNARE", "HAT", "IMPACT", "MALLET", "PLUCK", "BELL", "DRONE",
                                            "NOISE"};
static const char *const FMF_ABBR[FMF_N] = {"KI", "SN", "HH", "IM", "ML", "PL", "BL", "DR", "NZ"};

/* a patch of family f from r, on path */
static void fm_generate(uint8_t *p, uint32_t f, uint32_t path, tnr_t *r)
{
    int drum = f <= FMF_HAT, struck = f == FMF_IMPACT || f == FMF_MALLET || f == FMF_PLUCK || f == FMF_BELL;
    fm_voice_defaults(p);
    switch (f) {
    case FMF_KICK: fm_gen_kick(p, r); break;
    case FMF_SNARE: fm_gen_snare(p, r); break;
    case FMF_HAT: fm_gen_hat(p, r); break;
    case FMF_IMPACT: fm_gen_impact4(p, r); break;
    case FMF_MALLET: fm_gen_mallet(p, r); break;
    case FMF_PLUCK: fm_gen_pluck(p, r); break;
    case FMF_BELL: fm_gen_metal(p, r); break;
    case FMF_DRONE: fm_gen_drone(p, r); break;
    default: fm_gen_bruit(p, r); break;
    }
    if (!drum) {
        fm_shape1(p, path, r);
        if (path == PATH_AMBIENT)
            fm_ambient(p, struck, r);
        else if (path == PATH_EXP)
            fm_experimental(p, r);
    } else if (path == PATH_EXP) {                      /* drums: harder, not slower */
        fm_experimental(p, r);
        p[FP_FB] = (uint8_t)tn_clamp(p[FP_FB] + 2, 0, 7);
    } else if (path == PATH_AMBIENT) {                  /* drums: softer, a little longer */
        int n;
        for (n = 1; n <= 6; n++) {
            uint8_t *op = fm_op(p, n);
            op[FP_R1 + 1] = (uint8_t)tn_clamp(op[FP_R1 + 1] - tnr_in(r, 3, 9), 0, 99);
            if (!fm_is_carrier(p, n))
                op[FP_OL] = (uint8_t)tn_clamp(op[FP_OL] - tnr_in(r, 4, 12), 0, 99);
        }
    }
    {
        char nm[11] = "GEN       ";
        const char *a = FMF_NAME[f % FMF_N];
        uint32_t i;
        for (i = 0; a[i] && i < 6u; i++)
            nm[4 + i] = a[i];
        fm_name(p, nm);
    }
}

/* ------------------------------- ANALOG PHYS GRAIN: families as ranges --- */
/* a family of a parameter engine: for each of P_E0..P_E7 a range (lo == hi: that value; an enum: GN_PICK, one of
 * pick[]), the envelope's ranges, ENV -> FILTER and ENV -> PITCH, MONO, the sends (DIST CHOR DLY REV), and up to
 * two other track parameters set (xp: P_*, 0 = none) */
#define GN_PICK (-128)
typedef struct {
    const char *name, *abbr;
    int8_t lo[8], hi[8];
    uint8_t pick[4];                     /* GN_PICK's choices (P_E0, the enum: WAVE, MODEL, SRC); 0xFF unused */
    uint8_t env_lo[4], env_hi[4];
    int8_t flt_lo, flt_hi, pit_lo, pit_hi;
    uint8_t mono;
    uint8_t fx_lo[4], fx_hi[4];
    uint8_t xp[2];
    int8_t xv[2];
} gn_fam_t;
#define X_ 0xFF
/* ANALOG: WAVE DTN MIX NOIS CUT RES DRV KTR (WAVE: 0 SAW 1 SQR 2 TRI 3 SIN 4 PWM 5 SYNC 6 SUB) */
static const gn_fam_t GN_ANALOG[] = {
    {"KICK", "KI", {GN_PICK, 0, 0, 0, 40, 0, 20, 40}, {0, 0, 0, 8, 80, 30, 90, 80}, {3, 2, 3, X_},
     {0, 35, 0, 25}, {0, 58, 0, 45}, 0, 20, 40, 63, 1, {0, 0, 0, 0}, {20, 0, 5, 15}, {0, 0}, {0, 0}},
    {"SNARE", "SN", {2, 0, 0, 70, 70, 10, 10, 64}, {2, 0, 30, 120, 110, 50, 60, 64}, {X_},
     {0, 30, 0, 25}, {0, 50, 0, 40}, 10, 40, 15, 35, 0, {0, 0, 0, 10}, {15, 0, 10, 35}, {0, 0}, {0, 0}},
    {"HAT", "HH", {1, 0, 0, 120, 100, 20, 0, 64}, {1, 30, 64, 127, 127, 70, 30, 64}, {X_},
     {0, 10, 0, 10}, {0, 38, 0, 32}, 0, 20, 0, 0, 0, {0, 0, 0, 0}, {10, 10, 10, 20}, {P_FTYPE, 0}, {2, 0}},
    {"TOM", "TM", {GN_PICK, 0, 0, 0, 60, 0, 10, 64}, {0, 6, 0, 12, 100, 40, 60, 64}, {3, 2, X_},
     {0, 45, 0, 35}, {0, 70, 0, 55}, 0, 25, 20, 45, 0, {0, 0, 0, 10}, {10, 0, 10, 30}, {0, 0}, {0, 0}},
    {"BASS", "BS", {GN_PICK, 0, 30, 0, 25, 20, 10, 40}, {0, 15, 90, 0, 70, 90, 70, 90}, {0, 1, 6, X_},
     {0, 40, 10, 15}, {5, 75, 70, 40}, 15, 55, 0, 0, 1, {0, 0, 0, 0}, {25, 10, 15, 15}, {0, 0}, {0, 0}},
    {"LEAD", "LD", {GN_PICK, 5, 20, 0, 60, 10, 0, 50}, {0, 30, 100, 10, 110, 60, 50, 90}, {0, 1, 4, 5},
     {0, 50, 60, 30}, {10, 90, 120, 60}, 0, 35, 0, 0, 1, {0, 0, 20, 10}, {20, 30, 50, 40}, {0, 0}, {0, 0}},
    {"PAD", "PD", {GN_PICK, 10, 30, 0, 40, 0, 0, 30}, {0, 40, 100, 20, 90, 30, 20, 70}, {0, 4, 2, X_},
     {60, 70, 90, 70}, {100, 100, 127, 110}, -10, 20, 0, 0, 0, {0, 30, 10, 50}, {0, 70, 40, 90}, {0, 0}, {0, 0}},
    {"PLUCK", "PL", {GN_PICK, 0, 20, 0, 30, 20, 0, 50}, {0, 20, 100, 6, 70, 70, 40, 90}, {0, 1, 2, 5},
     {0, 35, 0, 30}, {0, 60, 0, 60}, 30, 63, 0, 0, 0, {0, 0, 10, 10}, {10, 30, 40, 50}, {0, 0}, {0, 0}},
    {"ZAP", "ZP", {5, 20, 0, 0, 60, 60, 30, 64}, {5, 127, 64, 20, 120, 120, 90, 64}, {X_},
     {0, 20, 0, 20}, {0, 45, 0, 40}, 40, 63, 45, 63, 1, {0, 0, 0, 0}, {40, 10, 40, 30}, {0, 0}, {0, 0}},
};
/* PHYS: MODEL, then per model: MODAL STRC BRIT DAMP POS ACC BOW EXC; STRNG the same; MEMB HARM BRIT DAMP POS ACC
 * BEND EXC; SYMP CHRD BRIT DAMP SYMP ACC BUZZ EXC (MODEL: 0 MODAL 1 STRNG 2 MEMB 3 SYMP) */
static const gn_fam_t GN_PHYS[] = {
    {"KICK", "KI", {2, 0, 10, 20, 10, 100, 40, 0}, {2, 30, 40, 50, 50, 127, 90, 30}, {X_},
     {0, 100, 127, 50}, {0, 100, 127, 70}, 0, 0, 0, 0, 0, {0, 0, 0, 0}, {20, 0, 5, 15}, {0, 0}, {0, 0}},
    {"SNARE", "SN", {2, 60, 70, 30, 30, 100, 0, 30}, {2, 127, 110, 60, 80, 127, 30, 80}, {X_},
     {0, 100, 127, 50}, {0, 100, 127, 70}, 0, 0, 0, 0, 0, {0, 0, 0, 10}, {15, 0, 10, 35}, {0, 0}, {0, 0}},
    {"TOM", "TM", {2, 0, 40, 35, 20, 100, 20, 10}, {2, 60, 80, 70, 60, 127, 70, 40}, {X_},
     {0, 100, 127, 55}, {0, 100, 127, 75}, 0, 0, 0, 0, 0, {0, 0, 0, 10}, {10, 0, 10, 30}, {0, 0}, {0, 0}},
    {"HAND", "HD", {2, 80, 60, 40, 30, 90, 0, 10}, {2, 127, 100, 70, 70, 127, 30, 40}, {X_},
     {0, 100, 127, 55}, {0, 100, 127, 75}, 0, 0, 0, 0, 0, {0, 0, 0, 10}, {10, 10, 10, 30}, {0, 0}, {0, 0}},
    {"MALLET", "ML", {0, 90, 20, 30, 10, 80, 0, 20}, {0, 127, 60, 70, 40, 110, 0, 50}, {X_},
     {0, 90, 127, 45}, {0, 100, 127, 70}, 0, 0, 0, 0, 0, {0, 0, 0, 15}, {0, 20, 25, 40}, {0, 0}, {0, 0}},
    {"BELL", "BL", {0, 40, 80, 90, 5, 80, 0, 0}, {0, 90, 120, 125, 30, 110, 0, 20}, {X_},
     {0, 100, 127, 80}, {0, 100, 127, 110}, 0, 0, 0, 0, 0, {0, 10, 10, 40}, {0, 40, 40, 80}, {0, 0}, {0, 0}},
    {"PLUCK", "PL", {1, 30, 50, 60, 20, 80, 0, 0}, {1, 90, 100, 100, 70, 110, 0, 30}, {X_},
     {0, 100, 127, 50}, {0, 100, 127, 80}, 0, 0, 0, 0, 0, {0, 0, 10, 20}, {0, 30, 35, 60}, {0, 0}, {0, 0}},
    {"BOWED", "BW", {0, 60, 50, 90, 5, 60, 60, 0}, {0, 120, 100, 120, 40, 100, 120, 20}, {X_},
     {30, 80, 110, 70}, {80, 100, 127, 100}, 0, 0, 0, 0, 0, {0, 20, 10, 40}, {0, 60, 40, 85}, {0, 0}, {0, 0}},
    {"DRONE", "DR", {3, 0, 60, 80, 40, 80, 30, 0}, {3, 127, 100, 120, 100, 110, 110, 20}, {X_},
     {10, 90, 120, 70}, {60, 100, 127, 110}, 0, 0, 0, 0, 0, {0, 10, 10, 50}, {0, 50, 40, 90}, {0, 0}, {0, 0}},
};
/* GRAIN: SRC POS SIZE DENS PTCH SPRD RAND TONE (SRC: 0 FMBEL 1 SAWST 2 VOX 3 NOISE 4 GLASS) */
static const gn_fam_t GN_GRAIN[] = {
    {"CLOUD", "CL", {GN_PICK, 20, 80, 70, -12, 30, 5, 80}, {0, 90, 110, 100, 12, 70, 30, 120}, {1, 2, 4, X_},
     {50, 80, 100, 80}, {90, 100, 127, 110}, 0, 0, 0, 0, 0, {0, 20, 10, 50}, {0, 60, 40, 90}, {0, 0}, {0, 0}},
    {"FROZEN", "FZ", {GN_PICK, 10, 95, 60, -12, 0, 0, 70}, {0, 110, 120, 90, 0, 10, 15, 110}, {0, 1, 4, X_},
     {40, 80, 110, 80}, {80, 100, 127, 110}, 0, 0, 0, 0, 0, {0, 10, 10, 50}, {0, 40, 30, 95}, {0, 0}, {0, 0}},
    {"GLITCH", "GL", {GN_PICK, 0, 10, 90, -24, 60, 60, 90}, {0, 127, 40, 127, 24, 127, 127, 127}, {3, 0, 4, 2},
     {0, 50, 60, 20}, {5, 80, 110, 50}, 0, 0, 0, 0, 0, {0, 0, 20, 10}, {30, 10, 60, 40}, {0, 0}, {0, 0}},
    {"SHIMMER", "SH", {GN_PICK, 10, 50, 80, 12, 20, 10, 100}, {0, 80, 90, 110, 24, 60, 40, 127}, {4, 0, 1, X_},
     {30, 80, 100, 80}, {70, 100, 127, 110}, 0, 0, 0, 0, 0, {0, 30, 30, 60}, {0, 70, 60, 100}, {0, 0}, {0, 0}},
    {"PERC", "PC", {GN_PICK, 0, 25, 105, -12, 0, 0, 70}, {0, 40, 60, 127, 12, 30, 40, 127}, {0, 3, 4, X_},
     {0, 48, 0, 30}, {0, 75, 0, 50}, 0, 0, 0, 0, 0, {0, 0, 0, 10}, {20, 10, 20, 35}, {0, 0}, {0, 0}},
    {"DRONE", "DR", {GN_PICK, 30, 100, 50, -24, 10, 0, 50}, {0, 100, 127, 90, 0, 50, 20, 100}, {1, 2, 0, X_},
     {60, 80, 110, 80}, {110, 100, 127, 120}, 0, 0, 0, 0, 0, {0, 20, 10, 60}, {0, 60, 40, 100}, {0, 0}, {0, 0}},
    {"SWARM", "SW", {GN_PICK, 0, 20, 110, -12, 80, 40, 80}, {0, 127, 60, 127, 12, 127, 90, 127}, {1, 3, 2, X_},
     {20, 80, 100, 60}, {60, 100, 127, 100}, 0, 0, 0, 0, 0, {0, 20, 20, 40}, {20, 60, 50, 80}, {0, 0}, {0, 0}},
    {"DUST", "DU", {GN_PICK, 0, 5, 10, -12, 60, 40, 60}, {0, 127, 30, 50, 24, 127, 100, 127}, {3, 4, 0, X_},
     {10, 80, 100, 60}, {50, 100, 127, 100}, 0, 0, 0, 0, 0, {0, 0, 30, 40}, {10, 30, 70, 90}, {0, 0}, {0, 0}},
};
typedef struct { uint8_t eng, n; const gn_fam_t *f; } gn_set_t;
static const gn_set_t GN_SETS[] = {
#if !FELUCCA_VARIANT_B
    {0, NELEM(GN_ANALOG), GN_ANALOG},                    /* ANALOG */
    {9, NELEM(GN_PHYS), GN_PHYS},                        /* PHYS */
    {8, NELEM(GN_GRAIN), GN_GRAIN},                      /* GRAIN */
#else
    {0xFF, 0, 0},                                        /* (box B has none of the three: no engine's) */
#endif
};
#define GN_MAXF 9u                                       /* families per engine at most (11 black keys: + VAR PTH) */
static const gn_set_t *gn_set(uint32_t e)
{
    uint32_t i;
    for (i = 0; i < NELEM(GN_SETS); i++)
        if (GN_SETS[i].eng == e)
            return &GN_SETS[i];
    return 0;
}

/* ------------------------------------------------------- the generator --- */
static uint8_t gn_path[NTRK];                          /* PATH_* per track */
static uint8_t gn_fam[NTRK] = {0xFF, 0xFF, 0xFF, 0xFF};   /* the family of the track's last draw (0xFF: none) */
static uint8_t gn_eng[NTRK];                           /* the engine it was drawn on */
static uint32_t gn_count;

#if FELUCCA_CAL
/* CALIGULA: its families are Tonitor's ten species (eng_cal.c); a draw is a new seed of one, on the track's path; no
 * VAR (a species' key again draws another) */
static const char *const CAL_ABBR[CS_N] = {"SP", "TH", "HV", "CR", "VL", "RS", "LT", "UN", "W", "M"};   /* (WIRE MOTH: W M alone, two wide letters spill the 17 px cell) */
static const char *const CAL_FNAME[CS_N] = {"SPORE", "THORN", "HIVE", "CARRION", "VEIL", "RUST", "LITANY", "UNDERTOW",
                                            "WIRE", "MOTH"};
#define GN_IS_CAL(e) ((e) == ENGI_CAL)
/* HIVE RUSSOLO BAYAREA (eng_tn.c): families of Tonitor's kinds (a draw: one of the family's kinds, a new seed) */
typedef struct { const char *abbr, *name; uint8_t n, k[4]; } gn_tnf_t;
static const gn_tnf_t GN_HIVE[] = {
    {"SU", "SUB", 1, {HK_SUB}}, {"LD", "LEAD", 1, {HK_LEAD}}, {"ST", "STAB", 1, {HK_STAB}}, {"PD", "PAD", 1, {HK_PAD}},
    {"DR", "DRONE", 1, {HK_DRONE}}, {"W", "WASH", 1, {HK_WASH}}, {"CL", "CLUSTER", 1, {HK_CLUSTER}},
    {"M", "METAL", 1, {HK_METAL}}, {"SP", "SPECTRA", 1, {HK_SPECTRA}}, {"TX", "TEXTURE", 3, {HK_GROUND, HK_AIR, HK_TIDES}},
};
static const gn_tnf_t GN_RUS[] = {
    {"NS", "NOISE", 3, {RK_HOLD, RK_DUST, RK_CRACKLE}}, {"GT", "GATES", 1, {RK_GATES}}, {"LG", "LOGIC", 2, {RK_NOR, RK_XOR}},
    {"RG", "RING", 1, {RK_RING}}, {"CS", "CASCADE", 1, {RK_CASCADE}}, {"CL", "CLANG", 1, {RK_CLANG}},
    {"BF", "BUFFERS", 4, {RK_CHUNKS, RK_JUMP, RK_WANDER, RK_BEND}}, {"QD", "QUAD", 2, {RK_QUAD, RK_BLIPS}},
    {"LN", "WALK", 1, {RK_WALK}}, {"CH", "CHORD", 1, {RK_CHORD}},
};
static const gn_tnf_t GN_BAY[] = {
    {"BO", "BONGO", 1, {BK_BONGO}}, {"PL", "PLUCK", 1, {BK_PLUCK}}, {"CH", "CHIME", 1, {BK_CHIME}},
    {"FO", "FOLDED", 1, {BK_FOLDED}}, {"SL", "SWELL", 1, {BK_SWELL}}, {"DR", "DRONE", 1, {BK_DRONE}},
};
static const gn_tnf_t GN_DRUID[] = {
    {"PL", "PLUCK", 1, {DK_PLUCK}}, {"BO", "BOWED", 1, {DK_BOWED}}, {"ST", "STRUCK", 1, {DK_STRUCK}},
    {"SI", "SITAR", 1, {DK_SITAR}}, {"RT", "RATTLE", 1, {DK_RATTLE}}, {"HP", "HARP", 1, {DK_HARP}},
    {"DR", "DRONE", 1, {DK_DRONE}}, {"BE", "BELL", 1, {DK_BELL}}, {"BL", "BOWL", 1, {DK_BOWL}}, {"PT", "PLATE", 1, {DK_PLATE}},
};
static const gn_tnf_t *gn_tn(uint32_t e, uint32_t *n)
{
    *n = e == ENGI_HIVE ? NELEM(GN_HIVE) : e == ENGI_RUS ? NELEM(GN_RUS) : e == ENGI_BAY ? NELEM(GN_BAY)
       : e == ENGI_DRUID ? NELEM(GN_DRUID) : 0u;
    return e == ENGI_HIVE ? GN_HIVE : e == ENGI_RUS ? GN_RUS : e == ENGI_BAY ? GN_BAY : e == ENGI_DRUID ? GN_DRUID : 0;
}
#define GN_IS_TN(e) TN_IS(e)
#else
#define GN_IS_CAL(e) 0
#define GN_IS_TN(e) 0
#endif
static uint32_t gn_nfam(uint32_t e)
{
    const gn_set_t *s = gn_set(e);
#if FELUCCA_CAL
    if (GN_IS_CAL(e))
        return CS_N;
    if (GN_IS_TN(e)) {
        uint32_t n;
        gn_tn(e, &n);
        return n;
    }
#endif
    return GN_FM6 && e == ENGI_FM6 ? FMF_N : s ? s->n : 0u;
}
/* no VR key on any engine (Felucca_Daniel, 11/12/2026: as CALIGULA): the family's key again draws another; gn_vary
 * stays for an editor or a later key */
static uint32_t gn_has_var(uint32_t e) { (void)e; return 0u; }
static const char *gn_fam_abbr(uint32_t e, uint32_t f)
{
    const gn_set_t *s = gn_set(e);
#if FELUCCA_CAL
    if (GN_IS_CAL(e))
        return CAL_ABBR[f % CS_N];
    if (GN_IS_TN(e)) {
        uint32_t n;
        const gn_tnf_t *F = gn_tn(e, &n);
        return f < n ? F[f].abbr : "-";
    }
#endif
    return GN_FM6 && e == ENGI_FM6 ? FMF_ABBR[f % FMF_N] : s && f < s->n ? s->f[f].abbr : "-";
}
static const char *gn_fam_name(uint32_t e, uint32_t f)
{
    const gn_set_t *s = gn_set(e);
#if FELUCCA_CAL
    if (GN_IS_CAL(e))
        return CAL_FNAME[f % CS_N];
    if (GN_IS_TN(e)) {
        uint32_t n;
        const gn_tnf_t *F = gn_tn(e, &n);
        return f < n ? F[f].name : "-";
    }
#endif
    return GN_FM6 && e == ENGI_FM6 ? FMF_NAME[f % FMF_N] : s && f < s->n ? s->f[f].name : "-";
}
static void gn_rnd(tnr_t *r)
{
    tnr_seed(r, rng() ^ (fm1_ms * 2654435761u) ^ (++gn_count * 40503u));
}
/* a value of lo..hi (a pick: one of pick[]) */
static int32_t gn_draw(tnr_t *r, int32_t lo, int32_t hi, const uint8_t *pick)
{
    uint32_t n;
    if (lo != GN_PICK)
        return lo <= hi ? tnr_in(r, lo, hi) : tnr_in(r, hi, lo);
    for (n = 0; n < 4u && pick[n] != X_; n++)
        ;
    return n ? pick[tnr_below(r, (int32_t)n)] : 0;
}
/* the path on a parameter family's sound: AMBIENT slower attacks, longer tails, more reverb, less drive;
 * EXPERIMENTAL more drive and resonance (the parameters that are, per engine), more delay */
static void gn_path_params(int16_t *p, uint32_t e, uint32_t path, tnr_t *r, int perc)
{
    if (path == PATH_AMBIENT) {
        if (!perc)
            p[P_ATK] = (int16_t)tn_clamp(p[P_ATK] + tnr_in(r, 10, 35), 0, 127);
        p[P_REL] = (int16_t)tn_clamp(p[P_REL] + tnr_in(r, 10, 30), 0, 127);
        p[P_REV] = (int16_t)tn_clamp(p[P_REV] + tnr_in(r, 15, 35), 0, 127);
        p[P_DIST] = (int16_t)(p[P_DIST] / 3);
        if (e == 0u)
            p[P_E0 + 6] = (int16_t)(p[P_E0 + 6] / 2);   /* ANALOG DRV */
    } else if (path == PATH_EXP) {
        p[P_DIST] = (int16_t)tn_clamp(p[P_DIST] + tnr_in(r, 10, 40), 0, 127);
        p[P_DLY] = (int16_t)tn_clamp(p[P_DLY] + tnr_in(r, 0, 30), 0, 127);
        if (e == 0u) {
            p[P_E0 + 5] = (int16_t)tn_clamp(p[P_E0 + 5] + tnr_in(r, 10, 40), 0, 127);   /* RES */
            p[P_E0 + 6] = (int16_t)tn_clamp(p[P_E0 + 6] + tnr_in(r, 10, 40), 0, 127);   /* DRV */
        } else if (e == 8u) {
            p[P_E0 + 6] = (int16_t)tn_clamp(p[P_E0 + 6] + tnr_in(r, 20, 50), 0, 127);   /* GRAIN RAND */
        }
    }
}

/* a new sound of family f for track t (a sound load: load_begin .. load_end, as apply_preset_to) */
static void gn_generate(track_t *t, uint32_t f)
{
    uint32_t tr = trk_index(t) % NTRK, e = t->eng_req % NENGINES, i, path = gn_path[tr] % PATH_N;
    const gn_set_t *s = gn_set(e);
    tnr_t r;
    if (f >= gn_nfam(e))
        return;
    gn_rnd(&r);
    load_begin(t, UNDO_SOUND);
    panic_req |= (uint8_t)(1u << tr);
    t->user = 0;
    if (t == TSEL)
        sync_reload = 1;
    for (i = 0; i < P_E0; i++)                         /* the rest of the sound to its defaults, as a preset */
        if (!param_kept(i))
            t->p[i] = TP[i].def;
#if FELUCCA_CAL
    if (GN_IS_CAL(e)) {                                /* a species, a new seed, the track's path, the macros at 0 */
        uint32_t seed = (uint32_t)tnr_below(&r, 128 * 128);
        t->p[P_E0] = (int16_t)f;
        t->p[P_E1] = (int16_t)(seed >> 7);
        t->p[P_E2] = (int16_t)(seed & 127u);
        t->p[P_E3] = (int16_t)path;
        for (i = 4; i < 8u; i++)
            t->p[P_E0 + i] = 0;
        t->p[P_VOICE] = V_LEGATO;
        t->p[P_CHOR] = 10;
        t->p[P_DLY] = (int16_t)tnr_in(&r, 10, 30);
        t->p[P_REV] = (int16_t)(path == PATH_AMBIENT ? tnr_in(&r, 55, 85) : tnr_in(&r, 30, 60));
    } else if (GN_IS_TN(e)) {                          /* one of the family's kinds, a new seed, the track's path */
        uint32_t n, seed = (uint32_t)tnr_below(&r, 128 * 128);
        const gn_tnf_t *F = gn_tn(e, &n);
        t->p[P_E0] = (int16_t)F[f].k[tnr_below(&r, F[f].n)];
        t->p[P_E1] = (int16_t)(seed >> 7);
        t->p[P_E2] = (int16_t)(seed & 127u);
        t->p[P_E3] = (int16_t)path;
        for (i = 4; i < 8u; i++)
            t->p[P_E0 + i] = 0;
        t->p[P_VOICE] = e == ENGI_RUS ? V_LEGATO : V_POLY;
        t->p[P_CHOR] = (int16_t)(e == ENGI_RUS ? 0 : tnr_in(&r, 0, 20));
        t->p[P_DLY] = (int16_t)tnr_in(&r, path == PATH_EXP ? 10 : 15, path == PATH_EXP ? 35 : 30);
        t->p[P_REV] = (int16_t)(path == PATH_AMBIENT ? tnr_in(&r, 55, 85) : tnr_in(&r, 25, 55));
        t->p[P_DIST] = (int16_t)(path == PATH_EXP ? tnr_in(&r, 0, 25) : 0);
    } else
#endif
    if (GN_FM6 && e == ENGI_FM6) {                     /* (box B: no FM6, nor its draws in the image) */
        uint8_t p[FP_SIZE + 1u];
        int perc = f <= FMF_HAT;
        fm_generate(p, f, path, &r);
        for (i = 0; i < 7u; i++)
            t->p[P_E0 + i] = 0;                         /* the macros at their centre: the patch as drawn */
        t->p[P_E7] = FM6_OWN;
        t->p[P_VOICE] = V_POLY;
        t->p[P_DIST] = 0;
        t->p[P_CHOR] = (int16_t)(perc ? 0 : 24);
        t->p[P_DLY] = (int16_t)(perc ? 0 : 28);
        t->p[P_REV] = (int16_t)(perc ? tnr_in(&r, 5, 25) : 36 + (path == PATH_AMBIENT ? 30 : 0));
        fm6_set_patch(tr, p);
        fm6_own_ok &= (uint8_t)~(1u << tr);
        fm6_slot[tr] = FM6_OWN;
    } else {
        const gn_fam_t *F = &s->f[f];
        int perc = !F->env_hi[2] && F->env_hi[0] <= 5;  /* no sustain, no attack: a hit */
        for (i = 0; i < 8u; i++) {
            const param_desc_t *d = &ENGINES[e]->edit[i];
            int32_t v = gn_draw(&r, F->lo[i], F->hi[i], F->pick);
            if (d->max > d->min)
                v = tn_clamp(v, d->min, d->max);
            t->p[P_E0 + i] = (int16_t)v;
        }
        t->p[P_ATK] = (int16_t)tnr_in(&r, F->env_lo[0], F->env_hi[0]);
        t->p[P_DEC] = (int16_t)tnr_in(&r, F->env_lo[1], F->env_hi[1]);
        t->p[P_SUS] = (int16_t)tnr_in(&r, F->env_lo[2], F->env_hi[2]);
        t->p[P_REL] = (int16_t)tnr_in(&r, F->env_lo[3], F->env_hi[3]);
        t->p[P_ED_FLT] = (int16_t)tnr_in(&r, F->flt_lo, F->flt_hi);
        t->p[P_ED_PIT] = (int16_t)tnr_in(&r, F->pit_lo, F->pit_hi);
        t->p[P_VOICE] = F->mono ? V_LEGATO : V_POLY;
        for (i = 0; i < 4u; i++)
            t->p[P_DIST + i] = (int16_t)tnr_in(&r, F->fx_lo[i], F->fx_hi[i]);
        for (i = 0; i < 2u; i++)
            if (F->xp[i])
                t->p[F->xp[i]] = F->xv[i];
        gn_path_params(t->p, e, path, &r, perc);
    }
    gn_fam[tr] = (uint8_t)f;
    gn_eng[tr] = (uint8_t)e;
    load_end(t);
    ui_say(gn_fam_name(e, f), path == PATH_OPEN ? "" : path == PATH_AMBIENT ? " AMB" : " EXP");
}

/* VAR: the track's sound varied. FM6: Tonitor's mutations (one or two) on its patch. A parameter engine: each of
 * P_E1..P_E7 (the enum P_E0 stays) and the envelope drawn again with a chance of 1 in 3, inside the last family's
 * ranges when the track's last draw was one on this engine, else nudged by up to an eighth of its range */
static void gn_vary(track_t *t)
{
    uint32_t tr = trk_index(t) % NTRK, e = t->eng_req % NENGINES, i, path = gn_path[tr] % PATH_N;
    const gn_set_t *s = gn_set(e);
    const gn_fam_t *F = s && gn_fam[tr] < s->n && gn_eng[tr] == e ? &s->f[gn_fam[tr]] : 0;
    tnr_t r;
    if (!gn_nfam(e) || !gn_has_var(e))
        return;
    gn_rnd(&r);
    edit_undo_take(t, 0, UNDO_SOUND);
    if (GN_FM6 && e == ENGI_FM6) {
        uint8_t p[FP_SIZE + 1u];
        memcpy(p, fm6_patch[tr], FP_SIZE);
        p[FP_SIZE] = 0;
        fm_mutate1(p, path, &r);
        if (tnr_chance(&r, 50))
            fm_mutate1(p, path, &r);
        fm6_set_patch(tr, p);
        fm6_own_ok &= (uint8_t)~(1u << tr);
        fm6_slot[tr] = FM6_OWN;
        t->p[P_E7] = FM6_OWN;
    } else {
        for (i = 1; i < 8u; i++) {
            const param_desc_t *d = &ENGINES[e]->edit[i];
            int32_t v = t->p[P_E0 + i], span = d->max - d->min;
            if (d->fmt == F_ENUM || span <= 0 || !tnr_chance(&r, 34))
                continue;
            if (F && F->lo[i] != GN_PICK)
                v = gn_draw(&r, F->lo[i], F->hi[i], F->pick);
            else
                v += tnr_in(&r, -(span / 8 + 1), span / 8 + 1);
            t->p[P_E0 + i] = (int16_t)tn_clamp(v, d->min, d->max);
        }
        for (i = 0; i < 4u; i++)
            if (tnr_chance(&r, 34)) {
                int32_t v = F ? tnr_in(&r, F->env_lo[i], F->env_hi[i]) : t->p[P_ATK + i] + tnr_in(&r, -12, 12);
                t->p[P_ATK + i] = (int16_t)tn_clamp(v, 0, 127);
            }
    }
    motion_undo_done(t);
    if (t == TSEL)
        sync_reload = 1;
    ui_say("VARIED", F || e == ENGI_FM6 ? "" : " (NUDGED)");
}
static void gn_path_next(track_t *t)
{
    uint32_t tr = trk_index(t) % NTRK;
    gn_path[tr] = (uint8_t)((gn_path[tr] + 1u) % PATH_N);
    ui_say("PATH ", GN_PATH_NAME[gn_path[tr]]);
}

/* ------------------------------------------- DRUM: the whole kit drawn --- */
/* Felucca_Daniel (11/12/2026): DRUM's EDIT black keys 9..11 (after the lane mutes): CL a classic kit (STD 80 10 66 55 77
 * DEEP TIGHT PERC), PL a Plaits kit (PL-A PL-B PL-X: eng_drum.c, drum_plaits.c), PTH the track's path. The kit's knobs
 * (TUNE TONE DECY SNAP ACC KICK DRV), the 8 lane levels and the sends are drawn on the path: OPEN near the design,
 * AMBIENT longer and wetter, EXPERIMENTAL anywhere, driven, lanes dropped low. A sound load (SAVE held: undo); the
 * key again draws another kit. One draw for the kit, not per lane: nothing per voice to store or run */
enum { GND_CL, GND_PL, GND_N };
#if FELUCCA_VARIANT_B                                  /* box B: CL the machines (TRX TRX-P too), XP the rest */
static const char *const GND_ABBR[GND_N] = {"CL", "XP"};
static const uint8_t GND_CL_KITS[] = {DK_STD, DK_80, DK_10, DK_66, DK_55, DK_77, DK_DEEP, DK_TIGHT, DK_PERC, DK_TRX,
                                      DK_TRXP};
static const uint8_t GND_PL_KITS[] = {DK_PLA, DK_PLB, DK_PLX, DK_EFM, DK_SKIN};
#else
static const char *const GND_ABBR[GND_N] = {"CL", "PL"};
static const uint8_t GND_CL_KITS[] = {DK_STD, DK_80, DK_10, DK_66, DK_55, DK_77, DK_DEEP, DK_TIGHT, DK_PERC};
static const uint8_t GND_PL_KITS[] = {DK_PLA, DK_PLB, DK_PLX};
#endif

static void gn_drum(track_t *t, uint32_t c)
{
    uint32_t tr = trk_index(t) % NTRK, path = gn_path[tr] % PATH_N, i, kit;
    int32_t lo, hi;
    tnr_t r;
    if (c >= GND_N)
        return;
    gn_rnd(&r);
    kit = c == GND_CL ? GND_CL_KITS[tnr_below(&r, NELEM(GND_CL_KITS))] : GND_PL_KITS[tnr_below(&r, NELEM(GND_PL_KITS))];
    load_begin(t, UNDO_SOUND);
    panic_req |= (uint8_t)(1u << tr);
    t->user = 0;
    if (t == TSEL)
        sync_reload = 1;
    for (i = 0; i < P_E0; i++)                         /* the rest of the sound to its defaults, as a preset */
        if (!param_kept(i))
            t->p[i] = TP[i].def;
    lo = path == PATH_EXP ? 8 : path == PATH_AMBIENT ? 40 : 44;
    hi = path == PATH_EXP ? 120 : 84;
    t->p[P_E0] = (int16_t)kit;
    t->p[P_E1] = (int16_t)tnr_in(&r, lo, hi);                                  /* TUNE */
    t->p[P_E2] = (int16_t)tnr_in(&r, path == PATH_AMBIENT ? 30 : lo, path == PATH_AMBIENT ? 70 : hi);   /* TONE */
    t->p[P_E3] = (int16_t)(path == PATH_AMBIENT ? tnr_in(&r, 70, 112) : tnr_in(&r, lo, hi));         /* DECY */
    t->p[P_E4] = (int16_t)tnr_in(&r, lo, hi);                                  /* SNAP */
    t->p[P_E5] = (int16_t)tnr_in(&r, path == PATH_EXP ? 40 : 70, 127);         /* ACC */
    t->p[P_E6] = (int16_t)tnr_below(&r, 2);                                    /* KICK (STD) */
    t->p[P_E7] = (int16_t)(path == PATH_EXP ? tnr_in(&r, 20, 90) : path == PATH_AMBIENT ? 0 : tnr_in(&r, 0, 24));   /* DRV */
    for (i = 0; i < NLANE; i++) {                      /* the lane levels: near full; EXP drops some low */
        int32_t v = tnr_in(&r, path == PATH_EXP ? 60 : 92, 127);
        if (path == PATH_EXP && tnr_chance(&r, 20))
            v = tnr_in(&r, 0, 50);
        t->p[P_LN0 + i] = (int16_t)(i == 0u ? tn_clamp(v + 20, 0, 127) : v);   /* (the kick kept up) */
    }
    t->p[P_REV] = (int16_t)(path == PATH_AMBIENT ? tnr_in(&r, 40, 75) : tnr_in(&r, 4, 26));
    t->p[P_DLY] = (int16_t)(path == PATH_AMBIENT ? tnr_in(&r, 10, 35) : path == PATH_EXP ? tnr_in(&r, 0, 30) : 0);
    t->p[P_DIST] = (int16_t)(path == PATH_EXP ? tnr_in(&r, 5, 40) : 0);
    gn_fam[tr] = (uint8_t)c;
    gn_eng[tr] = (uint8_t)ENGI_DRUM;
    load_end(t);
    ui_say("KIT ", N_DRUM_KIT[kit]);
}
