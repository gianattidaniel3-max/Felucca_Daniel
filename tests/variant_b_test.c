/* SPDX-License-Identifier: GPL-3.0-only
 * Felucca_Daniel: box B (FELUCCA_VARIANT_B=1, tests/run_tests.sh builds it so): only B's engines can be picked
 * (PRESETS' ENG knob, the EDIT layer, the generators), power-on gives B's parts, a project or a sound of an engine B
 * does not offer loads as CALIGULA's defaults, and every part sounds. ui_test.c's harness, its own checks not run. */
#define UI_TEST_NO_MAIN
#include "ui_test.c"

static double part_energy_v(uint32_t k, uint32_t note, uint32_t vel);
static double part_energy(uint32_t k, uint32_t note) { return part_energy_v(k, note, 110); }
static double part_energy_v(uint32_t k, uint32_t note, uint32_t vel)
{
    double en = 0;
    uint32_t b, i;
    int32_t o2[CTL];
    if (trk[k].eng_req >= ENGI_HIVE && trk[k].eng_req <= ENGI_DRUID) {   /* a Tonitor engine: the design and its */
        tn_block(&trk[k]);                                                /* level, as the block hook and the main */
        for (b = 0; b < 2000u && (tn_m.part >= 0 || !tn_measured[k]); b++) /* loop do on the box */
            tn_poll();
    }
    trk_note_on(&trk[k], note, vel);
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

static void vb_engine(uint32_t k, uint32_t e)          /* part k on engine e, its design drawn and measured */
{
    uint32_t n;
    ui_power_on();                                     /* (no engine fade left over: a note in one would wait for it) */
    set_engine_of(&trk[k], e);
    trk[k].engine = trk[k].eng_req;
    eng_mem_claim(&trk[k]);
    if (e == 15u) {
        cal_block(&trk[k]);
        for (n = 0; n < 4000u; n++) cal_poll();
    } else {
        tn_block(&trk[k]);
        for (n = 0; n < 2000u && (tn_m.part >= 0 || !tn_measured[k]); n++) tn_poll();
    }
}

int main(void)
{
    int bad = 0, ok;
    uint32_t i, k, e, seen = 0;
    project_t *p = calloc(1, sizeof *p);
    ui_power_on();
    ok = NENG_SHOWN == 6 && ENGINE_ORDER[0] == 15u && ENGINE_ORDER[1] == ENGI_HIVE && ENGINE_ORDER[2] == ENGI_RUS &&
         ENGINE_ORDER[3] == ENGI_BAY && ENGINE_ORDER[4] == ENGI_DRUID && ENGINE_ORDER[5] == ENGI_DRUM && !eng_ok(8);
    for (e = 0; e < NENGINES; e++)
        ok &= eng_ok(e) == ((FELUCCA_B_ENGS >> e & 1u) != 0u);
    bad += check("B: six engines to pick (CALIGULA HIVE RUSSOLO BAYAREA DRUID DRUM; no GRAIN), in that order", ok);
    ok = 1;
    for (k = 0; k < NTRK; k++)
        ok &= eng_ok(trk[k].eng_req) && trk[k].eng_req == TRK_DEF[k][0];
    bad += check("B: power-on parts CALIGULA HIVE CALIGULA DRUM", ok && trk[3].eng_req == ENGI_DRUM);
    e = trk[0].eng_req;
    for (i = 0; i < 13u; i++) {                        /* the ENG step wraps among B's only */
        e = eng_step(e, 1);
        seen |= 1u << e;
    }
    bad += check("B: stepping the engine visits B's six and nothing else", seen == FELUCCA_B_ENGS);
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
    {   /* HIVE RUSSOLO BAYAREA DRUID: every preset sounds once its level is measured (tn_poll), and is silent 12 s after */
        static const uint32_t E3[4] = {ENGI_HIVE, ENGI_RUS, ENGI_BAY, ENGI_DRUID};
        uint32_t j, pi;
        int snd = 1, quiet = 1, meas = 1;
        int32_t o[CTL];
        for (j = 0; j < 4u; j++)
            for (pi = 0; pi < ENGINES[E3[j]]->npresets; pi++) {
                double en = 0, tail = 0;
                int32_t pk = 0;
                uint32_t b, q, n;
                ui_power_on();
                set_engine_of(&trk[0], E3[j]);
                apply_preset_to(&trk[0], pi);
                trk[0].engine = trk[0].eng_req;
                eng_mem_claim(&trk[0]);
                memset(o, 0, sizeof o);
                tn_block(&trk[0]);                     /* (the block hook: the design drawn) */
                for (n = 0; n < 2000u && (tn_m.part >= 0 || !tn_measured[0]); n++)
                    tn_poll();
                if (getenv("BDBG")) printf("key %x meas %u part %d out %d e %u\n", tn_key[0], tn_measured[0], tn_m.part, *tn_out_of(E3[j], &tn_des[0][tn_cur[0] & 1u]), trk[0].eng_req);
                meas &= tn_measured[0] && tn_m.part < 0;
                trk_note_on(&trk[0], 48, 110);
                for (b = 0; b < 1200u; b++) {
                    if (b == 600u)
                        trk_note_off(&trk[0], 48);
                    memset(o, 0, sizeof o);
                    track_render(&trk[0], o, CTL);
                    for (q = 0; q < CTL; q++) {
                        en += (double)o[q] * o[q];
                        if (abs(o[q]) > pk)
                            pk = abs(o[q]);
                    }
                }
                for (b = 0; b < 16000u; b++) {
                    memset(o, 0, sizeof o);
                    track_render(&trk[0], o, CTL);
                    if (b > 15000u)
                        for (q = 0; q < CTL; q++)
                            tail += (double)o[q] * o[q];
                }
                if (getenv("BDBG")) printf("%s %s energy %.3g peak %d tail %.3g\n", ENGINES[E3[j]]->name, ENGINES[E3[j]]->presets[pi].name, en, pk, tail);
                snd &= en > 1e6;
                quiet &= tail < 1e3;
            }
        bad += check("B: HIVE RUSSOLO BAYAREA DRUID: every preset's level measured in the main loop", meas);
        bad += check("B: HIVE RUSSOLO BAYAREA DRUID: every preset sounds", snd);
        bad += check("B: HIVE RUSSOLO BAYAREA DRUID: every preset rings out to silence", quiet);
    }
    {   /* their generator keys: each family's key draws a sound of one of its kinds, on the track's path */
        static const uint32_t E3[4] = {ENGI_HIVE, ENGI_RUS, ENGI_BAY, ENGI_DRUID};
        uint32_t j, f, n;
        int okg = 1;
        for (j = 0; j < 4u; j++) {
            const gn_tnf_t *F = gn_tn(E3[j], &n);
            ui_power_on();
            set_engine_of(TSEL, E3[j]);
            okg &= eqa_count(TSEL) == n + 1u && n <= 10u;
            for (f = 0; f < n; f++) {
                uint32_t k, in = 0;
                gn_generate(TSEL, f);
                for (k = 0; k < F[f].n; k++)
                    in |= TSEL->p[P_E0] == F[f].k[k];
                okg &= in && TSEL->eng_req == E3[j] && gn_fam[trk_index(TSEL)] == f;
            }
        }
        bad += check("B: HIVE RUSSOLO BAYAREA DRUID: the generator's families (black keys) draw their kinds", okg);
    }
    {   /* DRUM's TRX TRX-P EFM SKIN kits (Hortator's models, eng_hz.c): every lane sounds alone, near the STD kit's
         * level, and ends within 6 s; the closed hat chokes the open one */
        static const uint8_t NOTE[NLANE] = {36, 38, 39, 42, 46, 45, 37, 56};
        static const uint32_t KITS[4] = {DK_TRX, DK_TRXP, DK_EFM, DK_SKIN};
        uint32_t ki, l, b, q;
        int snd = 1, ends = 1, band = 1, choke;
        int32_t o[CTL];
        for (ki = 0; ki < 4u; ki++)
            for (l = 0; l < NLANE; l++) {
                int32_t pk = 0;
                uint32_t last = 0;
                ui_power_on();
                memset(trk[3].v, 0, sizeof trk[3].v);
                memset(ENG_MEM(3), 0, sizeof(drum_lane_t) * DV_NLANE);
                trk[3].p[P_E0] = (int16_t)KITS[ki];
                trk_note_on(&trk[3], NOTE[l], 110);
                for (b = 0; b < 8000u; b++) {
                    memset(o, 0, sizeof o);
                    track_render(&trk[3], o, CTL);
                    for (q = 0; q < CTL; q++) {
                        if (abs(o[q]) > pk)
                            pk = abs(o[q]);
                        if (abs(o[q]) > 30)
                            last = b;
                    }
                }
                if (getenv("BDBG")) printf("kit %s lane %u peak %d last %u ms\n", N_DRUM_KIT[KITS[ki]], l, pk, last * CTL * 1000u / FS);
                snd &= pk > 8000;
                band &= pk < 70000;
                ends &= last * CTL < 6u * FS;
            }
        ui_power_on();                                 /* TRX: the open hat, then the closed one: the open one stops */
        memset(trk[3].v, 0, sizeof trk[3].v);
        memset(ENG_MEM(3), 0, sizeof(drum_lane_t) * DV_NLANE);
        trk[3].p[P_E0] = DK_TRX;
        trk[3].p[P_E3] = 127;
        trk_note_on(&trk[3], 46, 110);
        for (b = 0; b < 40u; b++) {
            memset(o, 0, sizeof o);
            track_render(&trk[3], o, CTL);
        }
        trk_note_on(&trk[3], 42, 110);
        for (b = 0; b < 200u; b++) {
            memset(o, 0, sizeof o);
            track_render(&trk[3], o, CTL);
        }
        choke = !((drum_lane_t *)ENG_MEM(3))[DV_HATO].v.live;
        bad += check("B: DRUM TRX TRX-P EFM SKIN: every lane sounds", snd);
        bad += check("B: DRUM TRX TRX-P EFM SKIN: every lane near the STD kit's level", band);
        bad += check("B: DRUM TRX TRX-P EFM SKIN: every lane ends within 6 s", ends);
        bad += check("B: DRUM TRX: the closed hat chokes the open one", choke);
    }
    {   /* the whole-kit draws on box B: CL the machines (TRX TRX-P among them), XP the rest (PL EFM SKIN) */
        uint32_t rep, c;
        int okd = 1, seen_trx = 0, seen_xp = 0;
        ui_power_on();
        track_select(3);
        okd &= str_eq(eqa_dk_name(TSEL, 0), "CL") && str_eq(eqa_dk_name(TSEL, 1), "XP");
        for (c = 0; c < 2u; c++)
            for (rep = 0; rep < 40u; rep++) {
                int32_t kit;
                gn_drum(TSEL, c);
                kit = TSEL->p[P_E0];
                okd &= c == 0u ? (kit <= DK_PERC || kit == DK_TRX || kit == DK_TRXP) && (kit < DK_HAND || kit > DK_HCYM)
                               : (kit >= DK_PLA && kit <= DK_PLX) || kit == DK_EFM || kit == DK_SKIN;
                seen_trx |= kit == DK_TRX || kit == DK_TRXP;
                seen_xp |= kit == DK_EFM || kit == DK_SKIN;
            }
        bad += check("B: DRUM's CL draws the machines (TRX TRX-P too), XP PL EFM SKIN", okd && seen_trx && seen_xp);
    }
    free(p);
    {   /* VEL (VOICE 4, P_VELS): AUTO as before; a depth draws the velocity toward 127 and the level follows it */
        static const uint8_t ENG[5] = {15, ENGI_HIVE, ENGI_RUS, ENGI_DRUID, ENGI_BAY};
        double lo, hi;
        int okd = vel_eff(&trk[1], 30) == 30u;
        trk[1].p[P_VELS] = 1;
        okd &= vel_eff(&trk[1], 30) == 127u && vel_eff(&trk[1], 127) == 127u;
        trk[1].p[P_VELS] = 51;
        okd &= vel_eff(&trk[1], 27) == 77u;
        trk[1].p[P_VELS] = 101;
        okd &= vel_eff(&trk[1], 30) == 30u;
        trk[1].p[P_VELS] = 0;
        bad += check("VEL: AUTO the velocity as it came; 0 % every note 127; 50 % half way; 100 % as it came", okd);
        ok = 1;
        for (i = 0; i < 5u; i++) {                         /* each engine with its own envelopes: VEL 100 % */
            vb_engine(1, ENG[i]);
            trk[1].p[P_VELS] = 101;
            lo = part_energy_v(1, 48, 25);
            hi = part_energy_v(1, 48, 127);
            if (getenv("BDBG")) printf("VEL eng %u: 100%% lo %.3g hi %.3g\n", ENG[i], lo, hi);
            ok &= hi > 0 && lo < hi * 0.5;
            trk[1].p[P_VELS] = 0;
        }
        bad += check("VEL 100 %: a soft note is quieter on CALIGULA HIVE RUSSOLO DRUID BAYAREA", ok);
        ok = 1;
        for (i = 0; i < 4u; i++) {                         /* AUTO: the velocity moves their timbre macros */
            static const uint8_t MK[4][2] = {{0, 1}, {3, 3}, {3, 2}, {1, 1}};   /* CALIG WAVE/DEPTH, HIVE CUT, RUS RAND/CRSH, DRUID BRIT */
            static const int8_t SP[4][2] = {{40, 40}, {48, 48}, {40, 20}, {56, 56}};
            uint32_t vv;
            vb_engine(1, ENG[i]);
            for (vv = 0; vv < 3u; vv++) {
                static const uint8_t VV[3] = {20, 100, 127};
                const int8_t *mac;
                voice_t *v = &trk[1].v[0];
                int32_t o2[CTL], want0, want1;
                uint32_t q;
                trk_note_on(&trk[1], 48, VV[vv]);
                for (q = 0; q < NVOICE; q++)
                    if (trk[1].v[q].active && trk[1].v[q].gate) { v = &trk[1].v[q]; break; }
                for (q = 0; q < 4u; q++) { memset(o2, 0, sizeof o2); track_render(&trk[1], o2, CTL); }
                mac = ENG[i] == 15 ? cal_of(&trk[1])->mac : ENG[i] == ENGI_HIVE ? tn_hv(&trk[1], v)->mac
                    : ENG[i] == ENGI_RUS ? tn_rus(&trk[1])->mac : tn_dr(&trk[1], v)->mac;
                want0 = (VV[vv] - 100) * SP[i][0] / 100;
                want1 = (VV[vv] - 100) * SP[i][1] / 100;
                if (getenv("BDBG")) printf("[mvel %u vi %d vm %d E4 %d E5 %d] ", v->mvel, (int)(v - trk[1].v), (int)vel_mac(&trk[1], v, 40), trk[1].p[P_E4], trk[1].p[P_E5]);
                if (getenv("BDBG")) printf("VEL eng %u vel %u: mac %d %d want %d %d\n", ENG[i], VV[vv], mac[MK[i][0]], mac[MK[i][1]], want0, want1);
                ok &= mac[MK[i][0]] == want0 && (MK[i][0] == MK[i][1] || mac[MK[i][1]] == want1);
                trk_note_off(&trk[1], 48);
                for (q = 0; q < 3000u; q++) { memset(o2, 0, sizeof o2); track_render(&trk[1], o2, CTL); }
            }
        }
        bad += check("VEL AUTO: the velocity moves CALIGULA's WAVE DEPTH, HIVE's CUT, RUSSOLO's RAND CRSH, DRUID's BRIT (none at 100)", ok);
    }
    printf("variant_b: %d failed\n", bad);
    return bad != 0;
}
