/* SPDX-License-Identifier: GPL-3.0-only
 * Felucca_Daniel: box B (FELUCCA_VARIANT_B=1, tests/run_tests.sh builds it so): only B's engines can be picked
 * (PRESETS' ENG knob, the EDIT layer, the generators), power-on gives B's parts, a project or a sound of an engine B
 * does not offer loads as CALIGULA's defaults, and every part sounds. ui_test.c's harness, its own checks not run. */
#define UI_TEST_NO_MAIN
#include "ui_test.c"

static double part_energy(uint32_t k, uint32_t note)
{
    double en = 0;
    uint32_t b, i;
    int32_t o2[CTL];
    trk_note_on(&trk[k], note, 110);
    for (b = 0; b < 1500u; b++) {
        if (b == 700u)
            trk_note_off(&trk[k], note);
        memset(o2, 0, sizeof o2);
        track_render(&trk[k], o2, CTL);
        for (i = 0; i < CTL; i++)
            en += (double)o2[i] * o2[i];
    }
    return en;
}

int main(void)
{
    int bad = 0, ok;
    uint32_t i, k, e, seen = 0;
    project_t *p = calloc(1, sizeof *p);
    ui_power_on();
    ok = NENG_SHOWN == 3 && ENGINE_ORDER[0] == 15u && ENGINE_ORDER[1] == 8u && ENGINE_ORDER[2] == ENGI_DRUM;
    for (e = 0; e < NENGINES; e++)
        ok &= eng_ok(e) == ((FELUCCA_B_ENGS >> e & 1u) != 0u);
    bad += check("B: three engines to pick (CALIGULA GRAIN DRUM), in that order", ok);
    ok = 1;
    for (k = 0; k < NTRK; k++)
        ok &= eng_ok(trk[k].eng_req) && trk[k].eng_req == TRK_DEF[k][0];
    bad += check("B: power-on parts CALIGULA GRAIN CALIGULA DRUM", ok && trk[3].eng_req == ENGI_DRUM);
    e = trk[0].eng_req;
    for (i = 0; i < 7u; i++) {                         /* the ENG step wraps among B's only */
        e = eng_step(e, 1);
        seen |= 1u << e;
    }
    bad += check("B: stepping the engine visits B's three and nothing else", seen == FELUCCA_B_ENGS);
    project_capture(p);                                /* a project of box A: ANALOG FM6 PHYS on three parts */
    p->t[0].engine = 0;
    p->t[1].engine = ENGI_FM6;
    p->t[2].engine = ENGI_PHYS;
    p->sum = proj_sum(p);
    bad += check("B: a project with A's engines loads", project_restore_runtime(p) == 0);
    ok = trk[3].eng_req == ENGI_DRUM;
    for (k = 0; k < 3u; k++) {
        ok &= trk[k].eng_req == ENGI_FALLBACK;
        for (i = 0; i < 8u; i++)
            ok &= trk[k].p[P_E0 + i] == ENG_CAL.edit[i].def;
    }
    bad += check("B: A's engines come in as CALIGULA at its defaults, DRUM stays", ok);
    ui_power_on();
    ok = 1;
    for (k = 0; k < NTRK; k++) {                       /* every part sounds */
        double en;
        en = part_energy(k, k == 3u ? 36u : 48u);
        if (getenv("BDBG")) printf("part %u engine %u energy %.3g\n", k, trk[k].eng_req, en);
        ok &= en > 1e6;
    }
    bad += check("B: every power-on part sounds", ok);
    free(p);
    printf("variant_b: %d failed\n", bad);
    return bad != 0;
}
