/* SPDX-License-Identifier: GPL-3.0-only */
/* P600 engine test (firmware/src/eng_p600.c, Guru-600's Prophet-600 voice) on the Mac, through hostsim.c as regress.c.
 *   build/host/p600_test [DEMODIR]         (run_tests.sh: build/p600_demo)
 * 1. pitch: OSC A (A FRQ 24 and 36), OSC B (B FRQ 24), SUB (an octave under A): the rising zero crossings over 2 s within
 *    0.5 %; B FINE 127 a semitone up within 3 cents.
 * 2. no DC: every preset, |mean| < 1 % of a voice's full scale from 0.1 s on.
 * 3. bounded: the corners of the waves, CUT, RES, MIX, FENV, SYNC, POLY-MOD and PM D2, HPF, SUB, NOISE, SLOPE, SHAPE and
 *    LFO B, 8 notes from C1 to G6: the voices' sum and the mix.
 * 4. RES 127 with both oscillators OFF rings by itself (the circuit's hiss starts it), bounded.
 * 5. neutral: LFO B OFF or DEPTH 0, PM B with no destination, SHAPE 0, HPF / SUB / NOISE 0 change no sample.
 * 5b. GAIN (1.9.x): 127, what a P600 track stored before it holds, plays as 0 dB (112) bit for bit; 100 is 6 dB down.
 * 6. a retrigger does not click; POLY 8 sounds 8 voices, POLY 6 six, UNISON six.
 * 7. the borrowed ids: every one has its own descriptor on P600, the others' elsewhere (param_desc_of); the switches do not
 *    record as motion; a preset sets its panel, LFO, matrix slots and GAIN, another engine's preset puts them back.
 * 8. determinism: the same state renders the same samples again (every preset).
 * 9. level: every preset within 5 dB of the presets' median on a phrase, that within 2 dB of DCO's (5: the set is
 *    chosen by kind first, pianos, pads, strings .. (tools/p600_presets.py PICK); FLY BY 4.7 dB under).
 * 10. cost: host instructions per sample and voice, every preset and the heaviest corner; fails above P6_COST_MAX.
 * 11. demos into DEMODIR: every preset playing its suggested pattern. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#ifdef __APPLE__
#include <libproc.h>
#include <sys/resource.h>
#endif

#define P6_COST_MAX 600.0         /* host instructions per sample and voice */

static int bad;
static void check(const char *what, int ok)
{
    printf("p600: %-87s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

/* a block before the first note, as the device has had: the part's engine memory is P600's (engines.c eng_mem_claim) */
static void claim(void)
{
    static int32_t b[CTL];
    track_render(&trk[0], b, CTL);
}

/* track 0 P600 at its defaults (CLEAN INIT's) with e[0..7], a flat envelope, no sends, POLY 8, no drift */
static void setup(const int16_t *e)
{
    uint32_t i;
    track_t *t = &trk[0];
    memset(trk, 0, sizeof trk);
    eng_mem_owner[0] = 0;
    vage = 0;                                        /* (each voice's drift and hiss are seeded from its age) */
    host_tracks_init();
    host_preset(t, ENGI_P600, 0);
    for (i = 0; i < P_E0; i++)
        t->p[i] = param_desc_of(ENGI_P600, i)->def;
    for (i = 0; i < 8u; i++)
        t->p[P_E0 + i] = e[i];
    t->p[P_ATK] = 0;
    t->p[P_SUS] = 127;
    t->p[P_REL] = 10;
    t->p[P_DIST] = t->p[P_CHOR] = t->p[P_DLY] = t->p[P_REV] = 0;
    t->p[P6_POLY] = 0;
    t->p[P6_VINT] = 0;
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
    /* {A WAV, A FRQ, B WAV, B FRQ, MIX, SUB, B FINE}, the frequency wanted at A4 */
    static const struct { int16_t aw, af, bw, bf, mix, sub, fine; double hz; const char *name; } C[] = {
        {1, 24, 0, 24, 0, 0, 0, 440.0, "OSC A"},
        {4, 36, 0, 24, 0, 0, 0, 880.0, "OSC A +12"},
        {0, 24, 1, 24, 127, 0, 0, 440.0, "OSC B"},
        {0, 24, 1, 24, 127, 0, 127, 440.0 * 1.0594631, "OSC B, B FINE 127"},
        {0, 24, 0, 24, 0, 127, 0, 220.0, "SUB"},
    };
    double worst = 0;
    uint32_t i;
    char what[160], at[80] = "";
    for (i = 0; i < NELEM(C); i++) {
        int16_t e[8] = {C[i].aw, C[i].af, C[i].bw, C[i].bf, 127, 0, C[i].mix, 0};
        double f, err;
        setup(e);
        trk[0].p[P6_SUB] = C[i].sub;
        trk[0].p[P6_BFIN] = C[i].fine;
        voice_render(69, Y, 2 * FS);
        f = crossing_hz(Y, 2 * FS);
        err = fabs(f / C[i].hz - 1);
        if (getenv("VERBOSE"))
            printf("p600:   %s: %.2f Hz (%.2f)\n", C[i].name, f, C[i].hz);
        if (err > worst) {
            worst = err;
            snprintf(at, sizeof at, "%s %.2f Hz for %.2f", C[i].name, f, C[i].hz);
        }
    }
    snprintf(what, sizeof what, "pitch: OSC A, A FRQ, OSC B, B FINE, SUB: worst %.3f %% (%s)", worst * 100, at);
    check(what, worst < 0.005);
}

static void dc_and_bounds(void)
{
    static int32_t b[CTL], o[2 * CTL];
    uint32_t pi, k, i, j, wk = 0;
    double worst = 0, m;
    int32_t vmax = 0, omax = 0;
    char what[160];
    for (pi = 0; pi < ENG_P600.npresets; pi++) {
        double mean = 0;
        for (k = 0; k < 6u; k++) {
            memset(trk, 0, sizeof trk);
            eng_mem_owner[0] = 0;
            host_tracks_init();
            host_preset(&trk[0], ENGI_P600, pi);
            trk[0].p[P_LD_PIT] = trk[0].p[P_LD_FLT] = 0;
            trk[0].p[P_ATK] = 0;
            trk[0].p[P_SUS] = 127;
            voice_render(36 + 6 * k, Y, FS);
            rms(Y, FS, &m);
            mean += m / 6;
        }
        if (fabs(mean) * 32768.0 / VOICE_FS > worst)
            worst = fabs(mean) * 32768.0 / VOICE_FS, wk = pi;
    }
    snprintf(what, sizeof what, "no DC: worst |mean| %.3f %% of a voice's full scale (%s)", worst * 100, ENG_P600.presets[wk].name);
    check(what, worst < 0.01);
    for (k = 0; k < 4096u; k++) {
        int16_t e[8] = {k & 1u ? 7 : 1, k & 2u ? 63 : 24, k & 4u ? 7 : 4, k & 8u ? 0 : 36, k & 16u ? 127 : 0,
                        k & 32u ? 127 : 0, k & 64u ? 127 : 64, k & 128u ? 127 : 0};
        uint32_t pass;
        for (pass = 0; pass < 2u; pass++) {
            track_t *t = &trk[0];
            setup(e);
            t->p[P_LEVEL] = 127;
            t->p[P6_SYNC] = (int16_t)(k >> 8 & 1u);
            t->p[P6_PMENV] = t->p[P6_PMB] = k & 512u ? 127 : 0;
            t->p[P6_PMDST] = k & 512u ? 7 : 0;
            t->p[P6_PMD2] = k & 1024u ? 7 : 0;
            t->p[P6_HPF] = k & 2048u ? 127 : 0;
            t->p[P6_SUB] = t->p[P6_NOIS] = k & 2048u ? 127 : 0;
            t->p[P6_SLOPE] = (int16_t)(k >> 10 & 1u);
            t->p[P6_ASHP] = t->p[P6_BSHP] = k & 1024u ? 60 : 0;
            t->p[P6_L2DST] = (int16_t)(k % 5u);
            t->p[P6_L2AMT] = 127;
            t->p[P6_L2RATE] = 127;
            t->p[P6_KBD] = 2;
            t->p[P6_FATK] = 0;
            t->p[P6_FSUS] = 127;
            for (i = 0; i < 8u; i++)
                trk_note_on(t, 24 + 9 * i, 127);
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
    snprintf(what, sizeof what, "bounded at the corners: voice sum peak %d (8 voices, limit %d), mix peak %d", vmax,
             8 * 4 * VOICE_FS, omax);
    check(what, vmax < 8 * 4 * VOICE_FS && omax < 32767);
}

static void resonance(void)
{
    int16_t e[8] = {0, 24, 0, 24, 64, 127, 64, 0};
    double r, m, peak = 0;
    uint32_t i;
    char what[160];
    setup(e);
    voice_render(60, Y, 2 * FS);
    r = rms(Y + FS, FS, &m);
    for (i = 0; i < 2u * FS; i++)
        peak = fabs(Y[i]) > peak ? fabs(Y[i]) : peak;
    snprintf(what, sizeof what, "RES 127, both oscillators OFF: rings by itself, RMS %.1f dB, peak %.2f of a voice",
             20 * log10(r + 1e-12), peak * 32768.0 / VOICE_FS);
    check(what, 20 * log10(r + 1e-12) > -40 && peak * 32768.0 < 4.0 * VOICE_FS);
}

/* half a second of a chord on setup e with the borrowed ids as how sets them */
static int32_t NA[FS / 2], NB[FS / 2];
static void chord(const int16_t *e, int32_t *y, uint32_t how)
{
    static int32_t b[CTL];
    uint32_t i, k;
    track_t *t = &trk[0];
    setup(e);
    t->p[P6_VINT] = 40;
    t->p[P6_PMENV] = 50;
    t->p[P6_PMDST] = 3;
    if (how == 1u) {                                  /* LFO B DEST OFF, a depth */
        t->p[P6_L2AMT] = 100;
        t->p[P6_L2RATE] = 90;
    } else if (how == 2u) {                           /* LFO B DEST PITCH, no depth */
        t->p[P6_L2DST] = P6L2_PITCH;
        t->p[P6_L2AMT] = 0;
    } else if (how >= 3u) {                           /* POLY MOD's destinations off: 3 with PM B, 4 (3's reference)
                                                         * without */
        t->p[P6_PMDST] = 0;
        t->p[P6_PMB] = how == 3u ? 100 : 0;
    }
    for (i = 0; i < 4u; i++)
        trk_note_on(t, 45 + 7 * i, 100);
    for (i = 0; i < FS / 2 / CTL; i++) {
        track_render(t, b, CTL);
        for (k = 0; k < CTL; k++)
            y[i * CTL + k] = b[k];
    }
}
static void neutral(void)
{
    static const int16_t E[8] = {5, 24, 3, 31, 70, 40, 64, 50};
    static const char *const W[3] = {"LFO B, DEST OFF: its DEPTH and RATE change no sample",
                                     "LFO B, DEST PITCH at DEPTH 0: no sample changes",
                                     "PM B with no POLY-MOD destination: no sample changes"};
    uint32_t how;
    chord(E, NA, 0);
    for (how = 1; how < 4u; how++) {
        if (how == 3u)
            chord(E, NA, 4u);
        chord(E, NB, how);
        check(W[how - 1u], !memcmp(NA, NB, sizeof NA));
    }
    {   /* SHAPE 0 plays A WAV / B WAV; a SHAPE on does change the sound */
        int16_t e[8] = {5, 24, 3, 31, 90, 20, 64, 0};
        static int32_t b[CTL];
        uint32_t i, k, pass;
        double d = 0;
        for (pass = 0; pass < 2u; pass++) {
            setup(e);
            trk[0].p[P6_ASHP] = pass ? 43 : 0;          /* (43: the triangle) */
            trk_note_on(&trk[0], 57, 100);
            for (i = 0; i < FS / 4 / CTL; i++) {
                track_render(&trk[0], b, CTL);
                for (k = 0; k < CTL; k++) {
                    if (pass)
                        d += fabs((double)b[k] - NA[i * CTL + k]);
                    else
                        NA[i * CTL + k] = b[k];
                }
            }
        }
        check("SHAPE: 0 is OFF (A WAV as it is), 43 another wave", d > 0);
    }
}

static void gain(void)
{
    static const int16_t E[8] = {5, 24, 3, 31, 70, 40, 64, 50}, G[3] = {P6_GAIN_0DB, 127, 100};
    static int32_t b[CTL];
    uint32_t pass, i, k, same = 1;
    double e0 = 0, e2 = 0;
    char what[160];
    for (pass = 0; pass < 3u; pass++) {
        setup(E);
        trk[0].p[P6_GAIN] = G[pass];
        for (i = 0; i < 4u; i++)
            trk_note_on(&trk[0], 45 + 7 * i, 100);
        for (i = 0; i < FS / 2 / CTL; i++) {
            track_render(&trk[0], b, CTL);
            for (k = 0; k < CTL; k++) {
                int32_t j = (int32_t)(i * CTL + k);
                if (!pass)
                    NA[j] = b[k], e0 += (double)b[k] * b[k];
                else if (pass == 1u)
                    same &= b[k] == NA[j];
                else
                    e2 += (double)b[k] * b[k];
            }
        }
    }
    check("GAIN 127 (a track stored before GAIN) renders as 0 dB (112), bit for bit", same);
    snprintf(what, sizeof what, "GAIN 100: %.2f dB against 0 dB (-6)", 10 * log10(e2 / e0));
    check(what, fabs(10 * log10(e2 / e0) + 6) < 0.1);
}

static void retrigger(void)
{
    static int32_t b[CTL];
    int16_t e[8] = {1, 24, 0, 24, 30, 0, 0, 0};
    int32_t prev = 0, steady = 0, at = 0;
    uint32_t i, j, n, pass;
    char what[160];
    setup(e);
    trk[0].p[P_ATK] = 40;                              /* a soft attack: the envelope's restart is no step either */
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
    for (pass = 0; pass < 3u; pass++) {
        static const uint32_t WANT[3] = {8, 6, 6};
        static const char *const NM[3] = {"POLY 8", "POLY 6", "UNISON"};
        setup(e);
        trk[0].p[P6_POLY] = pass ? 1 : 0;
        if (pass == 2u) {
            trk[0].p[P6_POLY] = 0;                       /* (UNISON: six whatever POLY says) */
            trk[0].p[P_VOICE] = V_UNISON;
        }
        for (i = 0; i < 8u; i++)
            trk_note_on(&trk[0], 48 + 2 * i, 100);
        track_render(&trk[0], b, CTL);
        for (i = 0, n = 0; i < NVOICE; i++)
            n += trk[0].v[i].active != 0;
        snprintf(what, sizeof what, "%s: 8 notes held sound %u voices (%u)", NM[pass], n, WANT[pass]);
        check(what, n == WANT[pass]);
    }
}

static void borrowed(void)
{
    uint32_t i, n = 0, own = 1, off = 1, st = 1, nst = 0;
    track_t *t = &trk[0];
    char what[160];
    for (i = 0; i < P_E0; i++) {
        const param_desc_t *d = param_desc_of(ENGI_P600, i);
        if (d != &TP[i]) {
            n++;
            own &= d == p600_desc(i) && d->def >= d->min && d->def <= d->max && d->max <= 127 && d->min >= 0;
        } else
            st &= !p600_static(i);
        nst += p600_static(i) != 0;
        off &= param_desc_of(ENGI_DCO, i) == &TP[i] && param_desc_of(ENGI_DRUM, i) == &TP[i] &&
               param_desc_of(0u, i) == &TP[i];
    }
    snprintf(what, sizeof what, "the %u ids it borrows have its own range and default on P600, the others' elsewhere", n);
    check(what, n == 25u && own && off);
    check("its 7 switches (SYNC PM DS KBD DEST POLY PM D2 SLOPE) do not record as motion", st && nst == 7u);
    memset(trk, 0, sizeof trk);
    host_tracks_init();
    host_preset(t, ENGI_P600, 0);                      /* CLAV */
    own = t->p[P6_FDEC] == P600_PX[0].fenv[1] && t->p[P6_APW] == P600_PX[0].pw[0] && t->p[P_LRATE] == P600_PX[0].lfo[0] &&
          t->p[P_M3SRC] == MS_VEL && t->p[P_M3DST] == MD_CUT && t->p[P_M4SRC] == MS_MODW && t->p[P_M4DST] == MD_DEPTH &&
          t->p[P_M4AMT] == P600_PX[0].wheel;
    check("a P600 preset sets its FLT ENV, PW, LFO and matrix slots 3 VEL -> CUT, 4 MODW -> DEPTH", own);
    for (i = 0, own = t->p[P6_GAIN] == P6_GAIN_0DB, n = 0; i < NELEM(P600_PX); i++) {
        host_preset(t, ENGI_P600, i);
        own &= t->p[P6_GAIN] == P600_PX[i].gain && P600_PX[i].gain >= 1 && P600_PX[i].gain <= 126;
        n += P600_PX[i].gain != P6_GAIN_0DB;
    }
    snprintf(what, sizeof what, "every P600 preset sets its GAIN (%u not 0 dB)", n);
    check(what, own && n > 0);
    host_preset(t, 0u, 0);
    off = t->p[P_M3SRC] == TP[P_M3SRC].def && t->p[P_M4SRC] == TP[P_M4SRC].def && t->p[P_M4AMT] == TP[P_M4AMT].def &&
          t->p[P6_FDEC] == TP[P6_FDEC].def && t->p[P_LN0] == TP[P_LN0].def;
    check("P600 -> ANALOG: the matrix slots and the borrowed ids at their defaults", off);
    host_preset(t, ENGI_P600, 0);
    host_preset(t, ENGI_DRUM, 0);
    for (off = 1, i = 0; i < 8u; i++)
        off &= t->p[P_LN0 + i] == TP[P_LN0].def;
    check("P600 -> DRUM: the lanes at their level", off);
}

static void fresh(uint32_t pi)
{
    memset(trk, 0, sizeof trk);
    eng_mem_owner[0] = 0;
    vage = 0;
    host_tracks_init();
    host_preset(&trk[0], ENGI_P600, pi);
    claim();
}
static void determinism(void)
{
    static int32_t a[FS / 2], b[CTL];
    uint32_t pi, i, k, pass, same = 1;
    for (pi = 0; pi < ENG_P600.npresets; pi++)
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
    double v[128], d[128], m = median_db(ENGI_P600, v, ENG_P600.npresets), dm = median_db(ENGI_DCO, d, 64), worst = 0;
    uint32_t i, at = 0;
    char what[160];
    for (i = 0; i < ENG_P600.npresets; i++) {
        if (getenv("LEVELS"))
            printf("level %s %.2f\n", ENG_P600.presets[i].name, v[i] - dm);
        if (fabs(v[i] - m) > worst)
            worst = fabs(v[i] - m), at = i;
    }
    snprintf(what, sizeof what, "level: the presets' median %.1f dB from DCO's, %s farthest from it: %.1f dB", m - dm,
             ENG_P600.presets[at].name, worst);
    check(what, fabs(m - dm) < 2 && worst < 5);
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
    static const int16_t HEAVY[8] = {7, 24, 7, 31, 90, 100, 64, 80};
    static int32_t o[2 * CTL];
    uint32_t i, nb = FS * 2u / CTL;
    uint64_t i0;
    if (pi < 0) {
        setup(HEAVY);
        trk[0].p[P_LD_SHP] = 30;
        trk[0].p[P6_PMB] = trk[0].p[P6_PMENV] = 80;
        trk[0].p[P6_PMDST] = 7;
        trk[0].p[P6_PMD2] = 7;
        trk[0].p[P6_SYNC] = 1;
        trk[0].p[P6_HPF] = 40;
        trk[0].p[P6_SUB] = trk[0].p[P6_NOIS] = 60;
        trk[0].p[P6_ASHP] = trk[0].p[P6_BSHP] = 60;
        trk[0].p[P6_L2DST] = P6L2_AMP;
        trk[0].p[P6_L2AMT] = 80;
    } else
        fresh((uint32_t)pi);
    trk[0].p[P6_POLY] = 0;
    trk[0].p[P_VOICE] = V_POLY;
    for (i = 0; i < notes; i++)
        trk_note_on(&trk[0], 48 + 3 * i, 100);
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
        printf("p600: cost: no instruction counter on this host (proc_pid_rusage); not measured\n");
        return;
    }
    idle = mix_cost(-1, 0);
    printf("p600: cost, host instructions per sample and voice (8 held; DCO on this scale: ~250, 7.5 .. 9 %% of the device):\n");
    for (pi = -1; pi < (int32_t)ENG_P600.npresets; pi++) {
        c = (mix_cost(pi, 8) - idle) / 8;
        if (getenv("VERBOSE") || pi < 0)
            printf("p600:   %-12s %5.0f\n", pi >= 0 ? ENG_P600.presets[pi].name : "(all on)", c);
        worst = c > worst ? c : worst;
        sum += pi >= 0 ? c : 0;
    }
    snprintf(what, sizeof what, "cost: at most %.0f instructions a sample and voice, the presets %.0f on average (limit %.0f)", worst,
             sum / ENG_P600.npresets, P6_COST_MAX);
    check(what, worst <= P6_COST_MAX);
}

/* --------------------------------------------------------------- demos --- */
static void demo(const char *dir, uint32_t pi)
{
    static int32_t o[2 * CTL];
    const preset_t *pr = &ENG_P600.presets[pi];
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
    host_preset(&trk[0], ENGI_P600, pi);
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
    dc_and_bounds();
    resonance();
    neutral();
    gain();
    retrigger();
    borrowed();
    determinism();
    level();
    cost();
    if (argc > 1) {
        for (pi = 0; pi < ENG_P600.npresets; pi++)
            demo(argv[1], pi);
        printf("p600: demos in %s/\n", argv[1]);
    }
    if (bad)
        printf("p600: %d check(s) FAILED\n", bad);
    return bad ? 1 : 0;
}
