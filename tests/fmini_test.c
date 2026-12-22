/* SPDX-License-Identifier: GPL-3.0-only */
/* FMINI engine test (firmware/src/eng_fmini.c, FMini-1 Pro's Minimoog-style voice) on the Mac, through hostsim.c as
 * regress.c. The filter's checks are after FMini-1 Pro's tests/fmini_filter_test.c (the hardware's numbers, not the model's).
 *   build/host/fmini_test [DEMODIR]        (run_tests.sh: build/fmini_demo)
 * 1. pitch: each oscillator, its RANGES, ST and CT: the rising zero crossings over 2 s within 0.3 % (its drift is ~2 cents).
 * 2. the filter sings: the mixer silent, EMPH at the top: at the CUT dial's -3 .. +2 the hardware's 110.8 206.6 472.2 1073.8
 *    2344 5188 Hz within 70 cents (a step of CUT is 113); with KBD 127 1 V/oct over four octaves within 15 cents, with KBD 0 fixed; none
 *    below the dial's 7.5, some from 8.5.
 * 3. no DC: every preset, |mean| < 1 % of a voice's full scale. 4. bounded: the corners, four notes, voices and mix; no preset at the voice's bound.
 * 5. neutral: MOD with no destination, M.MIX and COLR with nothing to change, no sample changes; M.DST and OUT do.
 * 6. GAIN: 100 is 6 dB down. 7. a retrigger does not click; 8 notes held sound four voices, MONO one.
 * 8. the borrowed ids: their own descriptor on FMINI, the others' elsewhere; the switches do not record as motion; a preset
 *    sets its panel, another engine's puts it back. 9. a lock on CUT is there in ~30 ms, no zipper.
 * 10. determinism: the same state renders the same samples again (every preset).
 * 11. level: every preset within 7 dB of the presets' median on a phrase (the plucks and the slow pads at GAIN's top), that within 1 dB of DCO's (LEVELS=1 prints each).
 * 12. cost: host instructions per sample and voice; fails above FM_COST_MAX.
 * 13. demos into DEMODIR: every preset playing its suggested pattern. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#ifdef __APPLE__
#include <libproc.h>
#include <sys/resource.h>
#endif

#define FM_COST_MAX 420.0         /* host instructions per sample and voice */

static int bad;
static void check(const char *what, int ok)
{
    printf("fmini: %-87s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

/* a block before the first note, as the device has had: the part's engine memory is FMINI's (engines.c eng_mem_claim) */
static void claim(void)
{
    static int32_t b[CTL];
    track_render(&trk[0], b, CTL);
}

/* track 0 FMINI at its defaults (CLEAN INIT's) with e[0..7], a flat envelope, no sends, POLY, OSC 1 alone */
static void setup(const int16_t *e)
{
    uint32_t i;
    track_t *t = &trk[0];
    memset(trk, 0, sizeof trk);
    eng_mem_owner[0] = 0;
    vage = 0;                                        /* (each voice's drift and hiss are seeded from its age) */
    host_tracks_init();
    host_preset(t, ENGI_FMINI, 0);
    for (i = 0; i < P_E0; i++)
        t->p[i] = param_desc_of(ENGI_FMINI, i)->def;
    for (i = 0; i < 8u; i++)
        t->p[P_E0 + i] = e[i];
    t->p[P_ATK] = 0;
    t->p[P_SUS] = 127;
    t->p[P_REL] = 10;
    t->p[P_DIST] = t->p[P_CHOR] = t->p[P_DLY] = t->p[P_REV] = 0;
    t->p[P_DEC] = 0;
    t->p[FM_LVL] = 100;
    t->p[FM_LVL + 1] = t->p[FM_LVL + 2] = t->p[FM_NOIS] = 0;
    claim();
}

static double Y[4 * FS];

/* the voices' sum (track_render, before the mix) of note for n samples, after 0.1 s */
static void voice_render(uint32_t note, double *y, uint32_t n)
{
    static int32_t b[CTL];
    uint32_t i, k;
    trk_note_on(&trk[0], note, 100);
    for (i = 0; i < FS / 10u / CTL; i++)
        track_render(&trk[0], b, CTL);
    for (i = 0; i < n; i += CTL) {
        track_render(&trk[0], b, CTL);
        for (k = 0; k < CTL && i + k < n; k++)
            y[i + k] = b[k] / 32768.0;
    }
}

static double rms(const double *y, uint32_t n, double *mean)
{
    double s = 0, m = 0;
    uint32_t i;
    for (i = 0; i < n; i++)
        m += y[i];
    m /= n;
    for (i = 0; i < n; i++)
        s += (y[i] - m) * (y[i] - m);
    if (mean)
        *mean = m;
    return sqrt(s / n);
}

static double crossing_hz(const double *y, uint32_t n)
{
    double h = rms(y, n, 0) * 0.1;
    uint32_t i, c = 0, i0 = 0, i1 = 0;
    int below = 0;
    for (i = 0; i < n; i++) {
        if (y[i] < -h)
            below = 1;
        else if (below && y[i] > h) {
            if (!c++)
                i0 = i;
            i1 = i;
            below = 0;
        }
    }
    return c > 1u ? (double)(c - 1u) * FS / (i1 - i0) : 0;
}

static void pitch(void)
{
    static const struct { uint8_t k, rng, wav; int8_t st, ct; double hz; const char *name; } C[] = {
        {0, 3, 2, 0, 0, 440.0, "OSC 1"}, {0, 2, 3, 0, 0, 220.0, "OSC 1 16'"}, {0, 1, 0, 0, 0, 110.0, "OSC 1 32'"},
        {1, 3, 6, 0, 0, 440.0, "OSC 2"}, {1, 4, 1, 0, 0, 880.0, "OSC 2 4'"}, {1, 3, 2, 7, 0, 659.255, "OSC 2 ST +7"},
        {2, 3, 4, 0, 0, 440.0, "OSC 3"}, {2, 5, 0, 0, 0, 1760.0, "OSC 3 2'"}, {2, 3, 5, -5, -50, 320.244, "OSC 3 ST -5 CT -50"},
    };
    static const int16_t E[8] = {127, 0, 0, 0, 0, 64, 127, 0};
    double worst = 0;
    uint32_t i;
    char what[160], at[80] = "";
    for (i = 0; i < NELEM(C); i++) {
        double f, err;
        setup(E);
        trk[0].p[FM_LVL] = 0;
        trk[0].p[FM_LVL + C[i].k] = 100;
        trk[0].p[FM_RNG + C[i].k] = C[i].rng;
        trk[0].p[FM_WAV + C[i].k] = C[i].wav;
        if (C[i].k) {
            trk[0].p[C[i].k == 1u ? FM_ST2 : FM_ST3] = C[i].st;
            trk[0].p[C[i].k == 1u ? FM_CT2 : FM_CT3] = C[i].ct;
        }
        voice_render(69, Y, 2 * FS);
        f = crossing_hz(Y, 2 * FS);
        err = fabs(f / C[i].hz - 1);
        if (err >= worst) {
            worst = err;
            snprintf(at, sizeof at, "%s %.2f Hz for %.2f", C[i].name, f, C[i].hz);
        }
    }
    snprintf(what, sizeof what, "pitch: OSC 1 2 3, RANGES, ST, CT: worst %.3f %% (%s)", worst * 100, at);
    check(what, worst < 0.003);
}

/* the ladder alone (the mixer silent): how loud and how high it sings */
static double sing(int16_t cut, int16_t emph, int16_t kbd, uint32_t note, double *db)
{
    int16_t e[8] = {cut, emph, 0, kbd, 0, 64, 127, 0};
    uint32_t i;
    setup(e);
    trk[0].p[FM_LVL] = 0;
    trk_note_on(&trk[0], note, 100);
    for (i = 0; i < 2u * FS / CTL; i++) {
        static int32_t b[CTL];
        track_render(&trk[0], b, CTL);
    }
    trk[0].v[0].gate = 1;
    for (i = 0; i < FS; i += CTL) {
        static int32_t b[CTL];
        uint32_t k;
        track_render(&trk[0], b, CTL);
        for (k = 0; k < CTL && i + k < FS; k++)
            Y[i + k] = b[k] / 32768.0;
    }
    *db = 20 * log10(rms(Y, FS, 0) + 1e-12);
    return crossing_hz(Y, FS);
}
static void singing(void)
{
    static const double HZ[6] = {110.8, 206.6, 472.2, 1073.8, 2344.0, 5188.0};
    double db, f, c, worst = 0, quiet = 0, f0 = 0, wk = 0;
    int32_t i;
    char what[160];
    for (i = 0; i < 6; i++) {                         /* the dial -3 .. +2: (d + 5) / 10 of the knob */
        f = sing((int16_t)lround((i + 2) * 12.7), 127, 0, 41, &db);
        c = 1200 * log2(f / HZ[i] + 1e-9);
        worst = fabs(c) > fabs(worst) ? c : worst;
        quiet = db < quiet ? db : quiet;
    }
    snprintf(what, sizeof what, "the ladder sings at the CUT dial's -3 .. +2 as the hardware: worst %+.0f cents (70), at least %.0f dB", worst, quiet);
    check(what, fabs(worst) < 70 && quiet > -45);
    for (i = 0; i <= 4; i++) {
        f = sing(50, 127, 127, 41 + 12 * (uint32_t)i, &db);
        if (!i)
            f0 = f;
        c = 1200 * log2(f / f0 + 1e-9) - 1200 * i;
        wk = fabs(c) > fabs(wk) ? c : wk;
    }
    snprintf(what, sizeof what, "KBD 127: the singing follows the keys, 1 V/oct over four octaves: worst %+.1f cents (15)", wk);
    check(what, fabs(wk) < 15);
    f0 = sing(64, 127, 0, 41, &db);
    f = sing(64, 127, 0, 77, &db);
    check("KBD 0: the same pitch on every key", fabs(1200 * log2(f / f0 + 1e-9)) < 5);
    sing(64, 95, 0, 41, &c);                          /* (the dial's 7.5) */
    sing(64, 108, 0, 41, &db);                        /* (8.5) */
    snprintf(what, sizeof what, "EMPH: silent at the dial's 7.5 (%.0f dB), singing at 8.5 (%.0f dB)", c, db);
    check(what, c < -90 && db > -50);
}

static void dc_and_bounds(void)
{
    static int32_t b[CTL], o[2 * CTL];
    uint32_t pi, k, i, j, wk = 0, pass;
    double worst = 0, m;
    int32_t vmax = 0, omax = 0;
    char what[160];
    for (pi = 0; pi < ENG_FMINI.npresets; pi++) {
        double mean = 0;
        for (k = 0; k < 4u; k++) {
            memset(trk, 0, sizeof trk);
            eng_mem_owner[0] = 0;
            host_tracks_init();
            host_preset(&trk[0], ENGI_FMINI, pi);
            trk[0].p[P_ATK] = 0;
            trk[0].p[P_SUS] = 127;
            claim();
            voice_render(36 + 9 * k, Y, FS);
            rms(Y, FS, &m);
            mean += m / 4;
        }
        if (fabs(mean) * 32768.0 / VOICE_FS > worst)
            worst = fabs(mean) * 32768.0 / VOICE_FS, wk = pi;
    }
    snprintf(what, sizeof what, "no DC: worst |mean| %.3f %% of a voice's full scale (%s)", worst * 100, ENG_FMINI.presets[wk].name);
    check(what, worst < 0.01);
    for (k = 0; k < 2048u; k++) {
        int16_t e[8] = {k & 1u ? 127 : k & 2u ? 60 : 0, k & 4u ? 127 : 0, k & 8u ? 127 : 0, k & 16u ? 127 : 0, 0, 64, 127,
                        k & 32u ? 127 : 0};
        for (pass = 0; pass < 2u; pass++) {
            track_t *t = &trk[0];
            setup(e);
            t->p[P_LEVEL] = 127;
            for (i = 0; i < 3u; i++) {
                t->p[FM_LVL + i] = 127;
                t->p[FM_RNG + i] = k & 64u ? 5 : k & 128u ? (int16_t)i : 3;
                t->p[FM_WAV + i] = (int16_t)((k >> 8 & 3u) + i + (k & 1u));
            }
            t->p[FM_NOIS] = 127;
            t->p[FM_COLR] = (int16_t)(k >> 6 & 1u);
            t->p[FM_MDST] = 3;
            t->p[FM_MMIX] = k & 512u ? 127 : 0;
            t->p[FM_OUT] = (int16_t)(k >> 10 & 1u);
            t->p[FM_GAIN] = 126;
            t->p[P_LRATE] = 127;
            for (i = 0; i < 4u; i++)
                trk_note_on(t, 24 + 21 * i, 127);
            for (i = 0; i < FS / 8u / CTL; i++)
                if (!pass) {
                    track_render(t, b, CTL);
                    for (j = 0; j < CTL; j++)
                        vmax = abs(b[j]) > vmax ? abs(b[j]) : vmax;
                } else {
                    mix_block(o, CTL);
                    for (j = 0; j < 2u * CTL; j++)
                        omax = abs(o[j]) > omax ? abs(o[j]) : omax;
                }
        }
    }
    snprintf(what, sizeof what, "bounded at the corners: voice sum peak %d (4 voices at GAIN +7 dB, limit %d), mix peak %d", vmax,
             FM_POLY * FMINI_VMAX, omax);
    check(what, vmax <= FM_POLY * FMINI_VMAX && omax < 32767);
}

static void fresh(uint32_t pi);
static void peaks(void)                               /* no factory sound reaches the voice's bound */
{
    static int32_t b[CTL];
    uint32_t pi, k, i, j, at = 0;
    int32_t top = 0;
    char what[160];
    for (pi = 0; pi < ENG_FMINI.npresets; pi++)
        for (k = 0; k < 6u; k++) {
            fresh(pi);
            trk_note_on(&trk[0], 30 + 11 * k, 127);
            for (i = 0; i < FS / 2u / CTL; i++) {
                track_render(&trk[0], b, CTL);
#if FELUCCA_CPU2
                track_lfo_end(&trk[0]);
#endif
                for (j = 0; j < CTL; j++)
                    if (abs(b[j]) > top)
                        top = abs(b[j]), at = pi;
            }
        }
    snprintf(what, sizeof what, "no preset clips a voice at velocity 127: peak %d of %d (%s)", top, FMINI_VMAX,
             ENG_FMINI.presets[at].name);
    check(what, top < FMINI_VMAX);
}

static int32_t NA[FS / 2], NB[FS / 2];
static void chord(int32_t *y, uint32_t how)           /* half a second of a chord, the panel as how sets it */
{
    static const int16_t E[8] = {60, 50, 40, 64, 20, 80, 60, 100};
    static int32_t b[CTL];
    uint32_t i, k;
    track_t *t = &trk[0];
    setup(E);
    t->p[FM_LVL + 1] = 90;
    t->p[P_LRATE] = 90;
    if (how == 1u)                                    /* MOD deep, no destination */
        t->p[P_E0 + FM_MOD] = 0;
    else if (how == 2u)                               /* COLR with no NOISE */
        t->p[FM_COLR] = 1;
    else if (how == 3u)
        t->p[FM_MDST] = 1;
    else if (how == 4u)
        t->p[FM_MDST] = 2;
    else if (how == 5u)
        t->p[FM_OUT] = 1;
    else if (how == 6u)
        t->p[FM_NOIS] = 60;
    else if (how == 7u)
        t->p[FM_GAIN] = 100;
    for (i = 0; i < 3u; i++)
        trk_note_on(t, 45 + 7 * i, 100);
    for (i = 0; i < FS / 2 / CTL; i++) {
        track_render(t, b, CTL);
#if FELUCCA_CPU2
        track_lfo_end(t);                             /* (the LFO's other half: fx.c mix_block) */
#endif
        for (k = 0; k < CTL; k++)
            y[i * CTL + k] = b[k];
    }
}
static void neutral(void)
{
    static const char *const W[7] = {"MOD with M.DST OFF: no sample changes", "COLR with no NOISE: no sample changes",
                                     "M.DST OSC changes the sound", "M.DST FILT changes the sound", "OUT HP changes the sound",
                                     "NOISE changes the sound", ""};
    uint32_t how, i, n = FS / 2 / CTL * CTL;
    double a = 0, b = 0;
    char what[160];
    chord(NA, 0);
    for (how = 1; how < 7u; how++) {
        chord(NB, how);
        check(W[how - 1u], !memcmp(NA, NB, n * sizeof NA[0]) == (how < 3u));
    }
    chord(NB, 7);
    for (i = 0; i < n; i++)
        a += (double)NA[i] * NA[i], b += (double)NB[i] * NB[i];
    snprintf(what, sizeof what, "GAIN 100: %.2f dB against 0 dB (-6)", 10 * log10(b / a));
    check(what, fabs(10 * log10(b / a) + 6) < 0.1);
}

static void retrigger(void)
{
    static const int16_t E[8] = {50, 20, 0, 0, 0, 64, 127, 0};
    static int32_t b[CTL];
    int32_t prev = 0, steady = 0, at = 0;
    uint32_t i, j, n, pass;
    double lo = 0, hi = 0, mid = 0;
    char what[160];
    setup(E);
    trk[0].p[P_ATK] = 40;
    trk_note_on(&trk[0], 45, 100);
    for (i = 0; i < FS / CTL; i++) {
        if (i == FS / 2u / CTL)
            trk_note_on(&trk[0], 45, 100);
        track_render(&trk[0], b, CTL);
        for (j = 0; j < CTL; j++) {
            int32_t d = abs(b[j] - prev);
            prev = b[j];
            if (i > FS / 4u / CTL && i < FS / 2u / CTL)
                steady = d > steady ? d : steady;
            else if (i >= FS / 2u / CTL && i < FS / 2u / CTL + 4u)
                at = d > at ? d : at;
        }
    }
    snprintf(what, sizeof what, "a retrigger keeps the voice going: largest step %d after it, %d steady", at, steady);
    check(what, at <= steady * 3 / 2 + 8);
    for (pass = 0; pass < 2u; pass++) {
        setup(E);
        trk[0].p[P_VOICE] = pass ? V_MONO : V_POLY;
        for (i = 0; i < 8u; i++)
            trk_note_on(&trk[0], 48 + 2 * i, 100);
        for (i = 0; i < 8u; i++)
            track_render(&trk[0], b, CTL);
        for (i = 0, n = 0; i < NVOICE; i++)
            n += trk[0].v[i].active != 0;
        snprintf(what, sizeof what, "%s: 8 notes held sound %u voices (%u)", pass ? "MONO" : "POLY", n, pass ? 1u : (uint32_t)FM_POLY);
        check(what, n == (pass ? 1u : (uint32_t)FM_POLY));
    }
    {   /* CUT 20 -> 110 as a lock writes it: the cutoff most of the way in 30 ms, there in 150 */
        int16_t e[8] = {20, 0, 0, 0, 0, 64, 127, 0};
        int32_t *cut;
        setup(e);
        trk_note_on(&trk[0], 45, 100);
        for (i = 0; i < 100u; i++)
            track_render(&trk[0], b, CTL);
        cut = &fmem_of(&trk[0])->v[0].cut;
        lo = *cut / 65536.0;
        trk[0].p[P_E0 + FM_CUT] = 110;
        for (i = 0; i < 206u; i++) {
            track_render(&trk[0], b, CTL);
            if (i == 41u)
                mid = *cut / 65536.0;
        }
        hi = *cut / 65536.0;
        snprintf(what, sizeof what, "a step of CUT %.0f -> 110 glides: %.1f after 30 ms, %.2f after 150", lo, mid, hi);
        check(what, lo == 20 && mid > 100 && mid < 110 && hi == 110);
    }
}

static void borrowed(void)
{
    uint32_t i, n = 0, own = 1, off = 1, st = 1, nst = 0;
    track_t *t = &trk[0];
    char what[160];
    for (i = 0; i < P_E0; i++) {
        const param_desc_t *d = param_desc_of(ENGI_FMINI, i);
        if (d != &TP[i]) {
            n++;
            own &= d == fmini_desc(i) && d->def >= d->min && d->def <= d->max && d->max <= 127 && d->min >= -64;
        } else
            st &= !fmini_static(i);
        nst += fmini_static(i) != 0;
        off &= param_desc_of(ENGI_DCO, i) == &TP[i] && param_desc_of(ENGI_DRUM, i) == &TP[i] &&
               param_desc_of(0u, i) == &TP[i];
    }
    snprintf(what, sizeof what, "the %u ids it borrows have their own range and default on FMINI, the others' elsewhere", n);
    check(what, n == 19u && own && off);
    check("its 3 switches (COLR M.DST OUT) do not record as motion", st && nst == 3u);
    memset(trk, 0, sizeof trk);
    host_tracks_init();
    for (i = 0, own = 1; i < NELEM(FMINI_PX); i++) {
        const fmini_ext_t *x = &FMINI_PX[i];
        uint32_t k;
        host_preset(t, ENGI_FMINI, i);
        for (k = 0; k < 3u; k++)
            own &= t->p[FM_RNG + k] == x->rng[k] && t->p[FM_WAV + k] == x->wav[k];
        own &= t->p[FM_CT2] == x->ct2 && t->p[FM_CT3] == x->ct3 && t->p[FM_NOIS] == x->lvl[3] && t->p[FM_GAIN] == x->gain &&
               t->p[P_LRATE] == x->lfo[0] && t->p[P_GLIDE] == x->glide && t->p[FM_MDST] == x->mdst;
        for (k = 0; k < P_COUNT; k++)
            own &= t->p[k] >= param_desc_of(ENGI_FMINI, k)->min && t->p[k] <= param_desc_of(ENGI_FMINI, k)->max;
    }
    check("every FMINI preset sets its panel, LFO, GLIDE and GAIN, all in range", own);
    host_preset(t, 0u, 0);
    for (off = 1, i = P_FM1_ATK; i <= P_FM4_LEVEL; i++)
        off &= t->p[i] == TP[i].def;
    check("FMINI -> ANALOG: the borrowed ids, the LFO and GLIDE at their defaults", off && t->p[P_LN2] == TP[P_LN2].def &&
          t->p[P_FTYPE] == TP[P_FTYPE].def && t->p[P_LFADE] == TP[P_LFADE].def && t->p[P_GLIDE] == TP[P_GLIDE].def);
}

static void fresh(uint32_t pi)
{
    memset(trk, 0, sizeof trk);
    eng_mem_owner[0] = 0;
    vage = 0;
    host_tracks_init();
    host_preset(&trk[0], ENGI_FMINI, pi);
    claim();
}
static void determinism(void)
{
    static int32_t a[FS / 2], b[CTL];
    uint32_t pi, i, k, pass, same = 1;
    for (pi = 0; pi < ENG_FMINI.npresets; pi++)
        for (pass = 0; pass < 2u; pass++) {
            fresh(pi);
            trk[0].p[P_VOICE] = V_POLY;                 /* (UNISON's start phases go on from note to note: voice.c) */
            trk_note_on(&trk[0], 62, 100);
            for (i = 0; i < FS / 2 / CTL; i++) {
                track_render(&trk[0], b, CTL);
                for (k = 0; k < CTL; k++) {
                    if (pass)
                        same &= a[i * CTL + k] == b[k];
                    a[i * CTL + k] = b[k];
                }
            }
        }
    check("the same state renders the same samples again (every preset)", same);
}

/* --------------------------------------------------------------- level --- */
static double phrase_db(uint32_t e, uint32_t pi)         /* a held chord's notes one after the other, dry, LEVEL 80 */
{
    static const uint8_t N[8] = {48, 60, 55, 63, 67, 51, 72, 58};
    static int32_t o[2 * CTL];
    uint32_t s, i, j, n = 0;
    double sum = 0;
    fresh(0);
    host_preset(&trk[0], e, pi);
    trk[0].p[P_DIST] = trk[0].p[P_CHOR] = trk[0].p[P_DLY] = trk[0].p[P_REV] = 0;
    trk[0].p[P_LEVEL] = 80;
    for (s = 0; s < 8u; s++) {
        trk_note_on(&trk[0], N[s], 100);
        for (i = 0; i < FS / 2u; i += CTL) {
            if (i / CTL == FS * 3u / 8u / CTL)
                trk_note_off(&trk[0], N[s]);
            mix_block(o, CTL);
            for (j = 0; j < 2u * CTL; j++, n++)
                sum += (double)o[j] * o[j];
        }
    }
    return 10 * log10(sum / n + 1e-9);
}
static double median_db(uint32_t e, double *v, uint32_t n)
{
    double s[128], x;
    uint32_t i, j;
    for (i = 0; i < n; i++) {
        v[i] = x = phrase_db(e, i);
        for (j = i; j > 0 && s[j - 1] > x; j--)
            s[j] = s[j - 1];
        s[j] = x;
    }
    return s[n / 2u];
}
static void level(void)
{
    double v[128], d[128], m = median_db(ENGI_FMINI, v, ENG_FMINI.npresets), dm = median_db(ENGI_DCO, d, 64), worst = 0;
    uint32_t i, at = 0;
    char what[160];
    for (i = 0; i < ENG_FMINI.npresets; i++) {
        if (getenv("LEVELS"))
            printf("level %s %.2f\n", ENG_FMINI.presets[i].name, v[i] - dm);
        if (fabs(v[i] - m) > worst)
            worst = fabs(v[i] - m), at = i;
    }
    snprintf(what, sizeof what, "level: the presets' median %.1f dB from DCO's, %s farthest from it: %.1f dB", m - dm,
             ENG_FMINI.presets[at].name, worst);
    check(what, fabs(m - dm) < 1 && worst < 7);
}

/* ---------------------------------------------------------------- cost --- */
static uint64_t instr_now(void)
{
#ifdef __APPLE__
    struct rusage_info_v4 ri;
    if (!proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&ri))
        return ri.ri_instructions;
#endif
    return 0;
}

static double mix_cost(int32_t pi, uint32_t notes)
{
    static const int16_t HEAVY[8] = {90, 90, 80, 100, 60, 90, 60, 80};
    static int32_t o[2 * CTL];
    uint32_t i, nb = FS / CTL;
    uint64_t i0;
    if (pi < 0) {
        setup(HEAVY);
        for (i = 0; i < 3u; i++) {
            trk[0].p[FM_LVL + i] = 100;
            trk[0].p[FM_WAV + i] = 4;
            trk[0].p[FM_RNG + i] = 4;
        }
        trk[0].p[FM_NOIS] = 60;
        trk[0].p[FM_COLR] = 1;
        trk[0].p[FM_MDST] = 3;
        trk[0].p[FM_MMIX] = 60;
        trk[0].p[FM_OUT] = 1;
    } else
        fresh((uint32_t)pi);
    trk[0].p[P_VOICE] = V_POLY;
    trk[0].p[P_SUS] = 127;
    for (i = 0; i < notes; i++)
        trk_note_on(&trk[0], 48 + 7 * i, 100);
    for (i = 0; i < 64u; i++)
        mix_block(o, CTL);
    i0 = instr_now();
    for (i = 0; i < nb; i++)
        mix_block(o, CTL);
    return (double)(instr_now() - i0) / (nb * CTL);
}
static void cost(void)
{
    double idle, c, worst = 0, sum = 0;
    int32_t pi;
    char what[160];
    if (!instr_now()) {
        printf("fmini: cost: no instruction counter on this host (proc_pid_rusage); not measured\n");
        return;
    }
    idle = mix_cost(-1, 0);
    printf("fmini: cost, host instructions per sample and voice (4 held; DCO on this scale: ~250, 7.5 .. 9 %% of the device):\n");
    for (pi = -1; pi < (int32_t)ENG_FMINI.npresets; pi++) {
        c = (mix_cost(pi, FM_POLY) - idle) / FM_POLY;
        if (getenv("VERBOSE") || pi < 0)
            printf("fmini:   %-12s %5.0f\n", pi >= 0 ? ENG_FMINI.presets[pi].name : "(all on)", c);
        worst = c > worst ? c : worst;
        sum += pi >= 0 ? c : 0;
    }
    snprintf(what, sizeof what, "cost: at most %.0f instructions a sample and voice, the presets %.0f on average (limit %.0f)", worst,
             sum / ENG_FMINI.npresets, FM_COST_MAX);
    check(what, worst <= FM_COST_MAX);
}

/* --------------------------------------------------------------- demos --- */
static void demo(const char *dir, uint32_t pi)
{
    static int32_t o[2 * CTL];
    const preset_t *pr = &ENG_FMINI.presets[pi];
    uint32_t pat = pr->pat ? pr->pat - 1u : 4u, step = FS / 8u, s, i, held = 0, frames = 0;
    char path[512], nm[32];
    FILE *w;
    for (i = 0; pr->name[i] && i < 31u; i++)
        nm[i] = pr->name[i] == ' ' ? '_' : pr->name[i];
    nm[i] = 0;
    snprintf(path, sizeof path, "%s/%02u_%s.wav", dir, pi, nm);
    if (!(w = fopen(path, "wb")))
        return;
    wav_hdr(w, 0);
    memset(trk, 0, sizeof trk);
    host_tracks_init();
    host_preset(&trk[0], ENGI_FMINI, pi);
    for (s = 0; s < 48u; s++) {                       /* three times through the pattern's 16 steps, 120 BPM 1/16 */
        uint32_t k = s % 16u, note = PATTERNS[pat].note[k], fl = PATTERNS[pat].flags[k];
        if (!(fl & 4u) && held) {
            trk_note_off(&trk[0], held);
            held = 0;
        }
        if (note && !(fl & 4u)) {
            trk_note_on(&trk[0], note, fl & 1u ? 120 : 90);
            held = note;
        }
        for (i = 0; i < step; i += CTL) {
            uint32_t j;
            mix_block(o, CTL);
            for (j = 0; j < CTL; j++)
                wav_put(w, o[2 * j], o[2 * j + 1]);
            frames += CTL;
        }
    }
    if (held)
        trk_note_off(&trk[0], held);
    for (i = 0; i < FS * 2u; i += CTL) {
        uint32_t j;
        mix_block(o, CTL);
        for (j = 0; j < CTL; j++)
            wav_put(w, o[2 * j], o[2 * j + 1]);
        frames += CTL;
    }
    fseek(w, 0, SEEK_SET);
    wav_hdr(w, frames);
    fclose(w);
}

int main(int argc, char **argv)
{
    uint32_t pi;
    pitch();
    singing();
    dc_and_bounds();
    peaks();
    neutral();
    retrigger();
    borrowed();
    determinism();
    level();
    cost();
    if (argc > 1) {
        for (pi = 0; pi < ENG_FMINI.npresets; pi++)
            demo(argv[1], pi);
        printf("fmini: demos in %s/\n", argv[1]);
    }
    if (bad)
        printf("fmini: %d check(s) FAILED\n", bad);
    return bad ? 1 : 0;
}
