/* SPDX-License-Identifier: GPL-3.0-only */
/* S1VAV engine test (firmware/src/eng_s1v.c, s1v_dsp.c) on the Mac, through hostsim.c as regress.c.
 *   build/host/s1v_test [DEMODIR]          (run_tests.sh: build/s1v_demo)
 * 1. pitch: PLS, SAW and the SUB's three types at every RNGE, DRAW's wave: the rising zero crossings over 2 s within 0.5 %.
 * 2. no DC: every preset, and lopsided waves and masks on purpose: |mean| < 1 % of a voice's full scale from 0.1 s on; a
 *    lopsided chopped saw starts without a thump (the filter's input has no step of its mean).
 * 3. bounded: the corners of the levels, CUT, RES, KEY, DRAW, MULT, OVTN, COMB and a mask, 6 notes from C1 to C6.
 * 4. a resonance alone rings by itself, bounded; RES 64 with nothing to play is silent.
 * 5. neutral: with DRAW OFF the wave and MULT, with OVTN 0 the masks and COMB, with full masks OVTN change no sample.
 * 6. CHOP: OVTN 0 -> 1 and the fade at ~1 kHz are no jump in level.
 * 7. a retrigger does not click; at most S1V_POLY voices; the masks' 48 bits go in and out of their seven ids.
 * 8. the borrowed ids: every one has its own descriptor on S1VAV, the defaults are a plain square; off S1VAV they are the
 *    other engines' (param_desc_of), MULT OVTN COMB alone record as motion.
 * 9. determinism: the same state renders the same samples again (every preset).
 * 10. level: every preset within 3 dB of the presets' median on the ACID phrase (a pad whose attack is over 1 s: from its
 *    end), that within 3 dB of DCO's.
 * 11. cost: host instructions per sample and voice, every preset and the heaviest corner; fails above S1V_COST_MAX.
 * 12. demos into DEMODIR: every preset playing its suggested pattern. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#ifdef __APPLE__
#include <libproc.h>
#include <sys/resource.h>
#endif

#define S1V_COST_MAX 420.0        /* host instructions per sample and voice */
#define NFFT 8192

static int bad;
static void check(const char *what, int ok)
{
    printf("s1v: %-88s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

/* a block before the first note, as the device has had: the part's engine memory is S1VAV's (engines.c eng_mem_claim) */
static void claim(void)
{
    static int32_t b[CTL];
    track_render(&trk[0], b, CTL);
}

/* track 0 S1VAV at its defaults (CLEAN INIT's) with e[0..7], a flat envelope, no sends, POLY */
static void setup(const int16_t *e)
{
    uint32_t i;
    track_t *t = &trk[0];
    memset(trk, 0, sizeof trk);
    eng_mem_owner[0] = 0;
    host_tracks_init();
    host_preset(t, ENGI_S1V, 0);
    for (i = 0; i < P_E0; i++)
        t->p[i] = param_desc_of(ENGI_S1V, i)->def;
    for (i = 0; i < 8u; i++)
        t->p[P_E0 + i] = e[i];
    t->p[P_ATK] = 0;
    t->p[P_SUS] = 127;
    t->p[P_REL] = 10;
    t->p[P_DIST] = t->p[P_CHOR] = t->p[P_DLY] = t->p[P_REV] = 0;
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

static void fft(double *re, double *im, uint32_t n)
{
    uint32_t i, j, len;
    for (i = 1, j = 0; i < n; i++) {
        uint32_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            double t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (len = 2; len <= n; len <<= 1) {
        double a = -2 * M_PI / len;
        for (i = 0; i < n; i += len)
            for (j = 0; j < len / 2; j++) {
                double wr = cos(a * j), wi = sin(a * j);
                double xr = re[i + j + len / 2] * wr - im[i + j + len / 2] * wi;
                double xi = re[i + j + len / 2] * wi + im[i + j + len / 2] * wr;
                re[i + j + len / 2] = re[i + j] - xr, im[i + j + len / 2] = im[i + j] - xi;
                re[i + j] += xr, im[i + j] += xi;
            }
    }
}

static void spectrum(const double *y, double *ps)
{
    static double re[NFFT], im[NFFT];
    uint32_t i;
    for (i = 0; i < NFFT; i++) {
        re[i] = y[i] * (0.5 - 0.5 * cos(2 * M_PI * i / NFFT));
        im[i] = 0;
    }
    fft(re, im, NFFT);
    for (i = 0; i < NFFT / 2; i++)
        ps[i] = re[i] * re[i] + im[i] * im[i];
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
    static const char *const RN[6] = {"64'", "32'", "16'", "8'", "4'", "2'"};
    double worst = 0;
    uint32_t w, rg;
    char what[160], at[64] = "";
    for (w = 0; w < 6u; w++)                             /* PLS SAW, SUB -2A -2 -1, DRAW */
        for (rg = 0; rg < 6u; rg++) {
            int16_t e[8] = {w == 0 || w == 5u ? 127 : 0, w == 1u ? 127 : 0, w >= 2u && w <= 4u ? 127 : 0, 0, 0, 127, 0, 0};
            double f, want = 440.0 * pow(2.0, (double)rg - 3.0), err;
            if (w >= 2u && w <= 4u)
                want /= w == 4u ? 2 : 4;
            setup(e);
            trk[0].p[P_S1V_RNGE] = (int16_t)rg;
            trk[0].p[P_S1V_SUBT] = (int16_t)(w >= 2u && w <= 4u ? w - 2u : 2u);
            trk[0].p[P_S1V_DRAW] = w == 5u ? 2 : 0;
            if (want < 25)                               /* (the DC blocker tilts a pulse below: the crossings as well) */
                continue;
            voice_render(69, Y, 2 * FS);
            f = crossing_hz(Y, 2 * FS);
            err = fabs(f / want - 1);
            if (getenv("VERBOSE"))
                printf("s1v:   source %u %s: %.2f Hz (%.2f)\n", w, RN[rg], f, want);
            if (err > worst) {
                worst = err;
                snprintf(at, sizeof at, "source %u at %.1f Hz: %.2f", w, want, f);
            }
        }
    snprintf(what, sizeof what, "pitch: PLS SAW SUB (3 types) DRAW at every RNGE: worst %.2f %% %s", worst * 100, at);
    check(what, worst < 0.005);
}

static void dc_and_bounds(void)
{
    static int32_t b[CTL], o[2 * CTL];
    uint32_t pi, k, i, j, wk = 0;
    double worst = 0, m;
    int32_t vmax = 0, omax = 0, thump = 0, plain = 0;
    char what[160];
    for (pi = 0; pi < ENG_S1V.npresets + 8u; pi++) {
        double mean = 0;
        for (k = 0; k < 8u; k++) {
            if (pi < ENG_S1V.npresets) {
                memset(trk, 0, sizeof trk);
                eng_mem_owner[0] = 0;
                host_tracks_init();
                host_preset(&trk[0], ENGI_S1V, pi);
                trk[0].p[P_LD_PIT] = trk[0].p[P_LD_FLT] = 0;
            } else {                                   /* lopsided on purpose */
                int16_t e[8] = {127, 127, 127, 0, 0, 100, 0, 0};
                uint32_t c = pi - ENG_S1V.npresets;
                setup(e);
                trk[0].p[P_S1V_DRAW] = (int16_t)(c & 3u ? c & 3u : 0) % 3;
                for (i = 0; i < 16u; i++)
                    trk[0].p[P_S1V_WAVE + i] = i < 2u ? 0 : 127;
                trk[0].p[P_S1V_OVTN] = c & 4u ? 64 : 127;
                s1v_mask_put(trk[0].p, 0, 0x00FF);
                s1v_mask_put(trk[0].p, 1, 0xFF00);
                s1v_mask_put(trk[0].p, 2, 0x000F);
            }
            trk[0].p[P_ATK] = 0;
            trk[0].p[P_SUS] = 127;
            voice_render(36 + 6 * k, Y, FS);
            rms(Y, FS, &m);
            mean += m / 8;
        }
        if (fabs(mean) * 32768.0 / VOICE_FS > worst)
            worst = fabs(mean) * 32768.0 / VOICE_FS, wk = pi;
    }
    snprintf(what, sizeof what, "no DC: worst |mean| %.3f %% of a voice's full scale (%s)", worst * 100,
             wk < ENG_S1V.npresets ? ENG_S1V.presets[wk].name : "lopsided");
    check(what, worst < 0.01);
    for (k = 0; k < 2u; k++) {                         /* the thump: a high saw, half of it cut, through a low filter */
        int16_t e[8] = {0, 127, 0, 0, 0, 20, 0, 0};
        setup(e);
        trk[0].p[P_S1V_OVTN] = k ? 64 : 0;
        s1v_mask_put(trk[0].p, 1, 0xFF00);
        trk_note_on(&trk[0], 80, 127);
        for (i = 0; i < FS / 10u / CTL; i++) {
            track_render(&trk[0], b, CTL);
            for (j = 0; j < CTL; j++)
                if (k) thump = abs(b[j]) > thump ? abs(b[j]) : thump;
                else plain = abs(b[j]) > plain ? abs(b[j]) : plain;
        }
    }
    snprintf(what, sizeof what, "no thump: a half cut saw above the filter starts with %d at most (whole: %d)", thump, plain);
    check(what, thump <= plain);
    for (k = 0; k < 1024u; k++) {
        int16_t e[8] = {k & 1u ? 127 : 0, k & 2u ? 127 : 0, k & 4u ? 127 : 0, k & 8u ? 127 : 0, 0, k & 16u ? 127 : 40,
                        k & 32u ? 127 : 0, k & 64u ? 127 : 0};
        uint32_t pass;
        for (pass = 0; pass < 2u; pass++) {
            setup(e);
            trk[0].p[P_LEVEL] = 127;
            trk[0].p[P_S1V_DRAW] = (int16_t)(k >> 7 & 1u) * 2;
            trk[0].p[P_S1V_MULT] = k & 256u ? 32 : 1;
            for (i = 0; i < 16u; i++)
                trk[0].p[P_S1V_WAVE + i] = i & 1u ? 127 : 0;
            trk[0].p[P_S1V_OVTN] = k & 512u ? 127 : 0;
            trk[0].p[P_S1V_COMB] = k & 256u ? 32 : 3;
            for (i = 0; i < 3u; i++)
                s1v_mask_put(trk[0].p, i, 0x5555);
            for (i = 0; i < 6u; i++)
                trk_note_on(&trk[0], 24 + 12 * i, 127);
            for (i = 0; i < FS / 4u / CTL; i++)
                if (!pass) {
                    track_render(&trk[0], b, CTL);
                    for (j = 0; j < CTL; j++)
                        vmax = abs(b[j]) > vmax ? abs(b[j]) : vmax;
                } else {
                    mix_block(o, CTL);
                    for (j = 0; j < 2u * CTL; j++)
                        omax = abs(o[j]) > omax ? abs(o[j]) : omax;
                }
        }
    }
    snprintf(what, sizeof what, "bounded at the corners: voice sum peak %d (%d voices, limit %d), mix peak %d", vmax, S1V_POLY,
             S1V_POLY * 2 * VOICE_FS, omax);
    check(what, vmax < S1V_POLY * 2 * VOICE_FS && omax < 32767);
}

static void resonance(void)
{
    int16_t e[8] = {0, 0, 0, 0, 0, 64, 127, 0};
    double r, m, peak = 0;
    uint32_t i;
    char what[160];
    setup(e);
    voice_render(60, Y, 2 * FS);
    r = rms(Y + FS, FS, &m);
    for (i = 0; i < 2u * FS; i++)
        peak = fabs(Y[i]) > peak ? fabs(Y[i]) : peak;
    snprintf(what, sizeof what, "a resonance alone (RES 127) rings by itself: RMS %.1f dB, peak %.2f", 20 * log10(r + 1e-12),
             peak * 32768.0 / VOICE_FS);
    check(what, 20 * log10(r + 1e-12) > -40 && peak * 32768.0 < 2.0 * VOICE_FS);
    e[6] = 64;
    setup(e);
    voice_render(60, Y, FS);
    check("RES 64, nothing to play: silent", rms(Y, FS, &m) == 0 && m == 0);
}

/* half a second of a chord on setup e with the borrowed ids as fn sets them */
static int32_t NA[FS / 2], NB[FS / 2];
static void chord(const int16_t *e, int32_t *y, uint32_t how)
{
    static int32_t b[CTL];
    uint32_t i, k;
    setup(e);
    if (how == 1u) {                                  /* DRAW OFF: a wave, MULT */
        for (i = 0; i < 16u; i++)
            trk[0].p[P_S1V_WAVE + i] = (int16_t)(i * 8u);
        trk[0].p[P_S1V_MULT] = 7;
    } else if (how == 2u) {                           /* OVTN 0: masks, COMB */
        for (i = 0; i < 3u; i++)
            s1v_mask_put(trk[0].p, i, 0x1234);
        trk[0].p[P_S1V_COMB] = 9;
    } else if (how == 3u) {                           /* full masks: OVTN, COMB */
        for (i = 0; i < 3u; i++)
            s1v_mask_put(trk[0].p, i, 0xFFFF);
        trk[0].p[P_S1V_OVTN] = 100;
        trk[0].p[P_S1V_COMB] = 5;
    }
    for (i = 0; i < 4u; i++)
        trk_note_on(&trk[0], 45 + 7 * i, 100);
    for (i = 0; i < FS / 2 / CTL; i++) {
        track_render(&trk[0], b, CTL);
        for (k = 0; k < CTL; k++)
            y[i * CTL + k] = b[k];
    }
}
static void neutral(void)
{
    static const int16_t E[8] = {100, 100, 100, 0, 20, 90, 40, 64};
    static const char *const W[3] = {"DRAW OFF: the wave and MULT change no sample", "OVTN 0: the masks and COMB change no sample",
                                     "every slice on: OVTN and COMB change no sample"};
    uint32_t how;
    chord(E, NA, 0);
    for (how = 1; how < 4u; how++) {
        chord(E, NB, how);
        check(W[how - 1u], !memcmp(NA, NB, sizeof NA));
    }
}

static double chop_rms(uint32_t note, int ov)
{
    int16_t e[8] = {0, 127, 0, 0, 0, 127, 0, 0};
    setup(e);
    trk[0].p[P_S1V_OVTN] = (int16_t)ov;
    s1v_mask_put(trk[0].p, 1, 0xAAAA);
    voice_render(note, Y, FS / 2);
    return 20 * log10(rms(Y, FS / 2, 0) + 1e-12);
}
static void chop(void)
{
    double worst = 0, d, a, b;
    uint32_t n;
    int ov;
    char what[160];
    for (a = chop_rms(48, 0), ov = 1; ov < 128; ov++, a = b) {
        b = chop_rms(48, ov);
        worst = fabs(b - a) > worst ? fabs(b - a) : worst;
    }
    snprintf(what, sizeof what, "CHOP: a step of OVTN moves the level by %.2f dB at most", worst);
    check(what, worst < 0.6);
    for (worst = 0, a = chop_rms(76, 64), n = 77; n < 92u; n++, a = b) {
        b = chop_rms(n, 64);
        d = fabs(b - a);
        worst = d > worst ? d : worst;
    }
    snprintf(what, sizeof what, "CHOP: from key to key through its fade at 1 kHz the level moves by %.2f dB at most", worst);
    check(what, worst < 3.5);
}

static void retrigger(void)
{
    static int32_t b[CTL];
    int16_t e[8] = {0, 127, 0, 0, 0, 20, 0, 0};
    int32_t prev = 0, steady = 0, at = 0;
    uint32_t i, j, n = 0, same = 1, ok = 1;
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
    setup(e);
    for (i = 0; i < 8u; i++)
        trk_note_on(&trk[0], 48 + 2 * i, 100);
    track_render(&trk[0], b, CTL);
    for (i = 0; i < NVOICE; i++)
        n += trk[0].v[i].active != 0;
    snprintf(what, sizeof what, "8 notes held: %u voices sound (the cap of %d)", n, S1V_POLY);
    check(what, n == S1V_POLY);
    setup(e);
    trk[0].p[P_VOICE] = V_UNISON;
    trk[0].p[P_DETUNE] = 20;
    trk_note_on(&trk[0], 57, 100);
    for (i = 1; i < S1V_POLY; i++)
        same &= trk[0].v[i].ph[0] == trk[0].v[0].ph[0];
    check("UNISON: its voices start at different phases", !same);
    for (i = 0; i < 3000u; i++) {
        uint32_t m[3] = {i * 40503u & 0xFFFFu, i * 30011u & 0xFFFFu, i * 7919u & 0xFFFFu};
        for (j = 0; j < 3u; j++)
            s1v_mask_put(trk[0].p, j, m[j]);
        for (j = 0; j < 3u; j++)
            ok &= s1v_mask(trk[0].p, j) == m[j];
        for (j = 0; j < 7u; j++)
            ok &= trk[0].p[P_S1V_MASK + j] >= 0 && trk[0].p[P_S1V_MASK + j] <= 127;
    }
    check("the masks: 48 bits in and out of seven values of 0..127", ok);
}

static void borrowed(void)
{
    uint32_t i, n = 0, own = 1, off = 1, st = 1;
    for (i = 0; i < P_E0; i++) {
        const param_desc_t *d = param_desc_of(ENGI_S1V, i);
        if (d != &TP[i]) {
            n++;
            own &= d == s1v_desc(i) && d->def >= d->min && d->def <= d->max && d->max <= 127 && d->min >= 0;
            st &= s1v_static(i) == (i != P_S1V_MULT && i != P_S1V_OVTN && i != P_S1V_COMB);
        } else
            st &= !s1v_static(i);
        off &= param_desc_of(ENGI_DCO, i) == &TP[i] && param_desc_of(ENGI_DRUM, i) == &TP[i];
    }
    check("the 30 ids it borrows have its own range and default on S1VAV, the others' elsewhere", n == 30u && own && off);
    check("MULT OVTN COMB record as motion, the other borrowed ids do not", st);
    host_preset(&trk[0], ENGI_S1V, 13);
    host_preset(&trk[0], ENGI_DRUM, 0);
    for (off = 1, i = 0; i < 8u; i++)
        off &= trk[0].p[P_LN0 + i] == TP[P_LN0].def;
    check("S1VAV -> DRUM: the lanes at their level", off);
}

static void fresh(uint32_t pi)
{
    uint32_t i;
#if FELUCCA_CPU2
    for (i = 0; i < NTRK; i++)
        s1v_nz[i] = 0x5BD1E995;
#else
    s1v_nz = 0x5BD1E995;
#endif
    memset(trk, 0, sizeof trk);
    eng_mem_owner[0] = 0;
    host_tracks_init();
    host_preset(&trk[0], ENGI_S1V, pi);
    claim();
    (void)i;
}
static void determinism(void)
{
    static int32_t a[FS / 2], b[CTL];
    uint32_t pi, i, k, pass, same = 1;
    for (pi = 0; pi < ENG_S1V.npresets; pi++)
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
/* a held chord's notes one after the other, dry, LEVEL 80, 3/8 s each. A pad whose attack takes longer than a second
 * (S1VAV: ATK > 96, F_TIME: 10^(ATK / 31.75) ms; GLASS PAD ..) is held through its attack as well and measured from
 * its end: 3/8 s of it would be its rise alone */
static double phrase_db(uint32_t e, uint32_t pi)
{
    static const uint8_t N[8] = {48, 60, 55, 63, 67, 51, 72, 58};
    static int32_t o[2 * CTL];
    uint32_t s, i, j, a = 0, n = 0;
    double sum = 0;
    fresh(0);
    host_preset(&trk[0], e, pi);
    trk[0].p[P_DIST] = trk[0].p[P_CHOR] = trk[0].p[P_DLY] = trk[0].p[P_REV] = 0;
    trk[0].p[P_LEVEL] = 80;
    if (e == ENGI_S1V && trk[0].p[P_ATK] > 96)
        a = (uint32_t)(FS / 1000.0 * pow(10, trk[0].p[P_ATK] / 31.75)) / CTL * CTL;
    for (s = 0; s < 8u; s++) {
        trk_note_on(&trk[0], N[s], 100);
        for (i = 0; i < a + FS / 2u; i += CTL) {
            if (i / CTL == (a + FS * 3u / 8u) / CTL)
                trk_note_off(&trk[0], N[s]);
            mix_block(o, CTL);
            if (i >= a)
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
    double v[128], d[128], m = median_db(ENGI_S1V, v, ENG_S1V.npresets), dm = median_db(ENGI_DCO, d, 64), worst = 0;
    uint32_t i, at = 0;
    char what[160];
    for (i = 0; i < ENG_S1V.npresets; i++) {
        if (getenv("LEVELS"))
            printf("level %s %.2f\n", ENG_S1V.presets[i].name, v[i] - dm);
        if (fabs(v[i] - m) > worst)
            worst = fabs(v[i] - m), at = i;
    }
    snprintf(what, sizeof what, "level: the presets' median %.1f dB from DCO's, %s farthest from it: %.1f dB", m - dm,
             ENG_S1V.presets[at].name, worst);
    check(what, fabs(m - dm) < 2 && worst < 3);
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
    static const int16_t HEAVY[8] = {127, 127, 127, 127, 64, 90, 120, 127};
    static int32_t o[2 * CTL];
    uint32_t i, nb = FS * 2u / CTL;
    uint64_t i0;
    if (pi < 0) {
        setup(HEAVY);
        trk[0].p[P_LD_SHP] = 30;
        trk[0].p[P_S1V_OVTN] = 127;
        trk[0].p[P_S1V_COMB] = 3;
        trk[0].p[P_S1V_DRAW] = pi == -2 ? 2 : 0;
        for (i = 0; i < 3u; i++)
            s1v_mask_put(trk[0].p, i, 0x3333);
    } else
        fresh((uint32_t)pi);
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
        printf("s1v: cost: no instruction counter on this host (proc_pid_rusage); not measured\n");
        return;
    }
    idle = mix_cost(-1, 0);
    printf("s1v: cost, host instructions per sample and voice (%d held; DCO on this scale: ~250, 7.5 .. 9 %% of the device):\n", S1V_POLY);
    for (pi = -2; pi < (int32_t)ENG_S1V.npresets; pi++) {
        c = (mix_cost(pi, S1V_POLY) - idle) / S1V_POLY;
        if (getenv("VERBOSE") || pi < 0)
            printf("s1v:   %-12s %5.0f\n", pi >= 0 ? ENG_S1V.presets[pi].name : pi == -2 ? "(all, DRAW)" : "(all, PLS)", c);
        worst = c > worst ? c : worst;
        sum += pi >= 0 ? c : 0;
    }
    snprintf(what, sizeof what, "cost: at most %.0f instructions a sample and voice, the presets %.0f on average (limit %.0f)", worst,
             sum / ENG_S1V.npresets, S1V_COST_MAX);
    check(what, worst <= S1V_COST_MAX);
}

/* --------------------------------------------------------------- demos --- */
static void demo(const char *dir, uint32_t pi)
{
    static int32_t o[2 * CTL];
    const preset_t *pr = &ENG_S1V.presets[pi];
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
    host_preset(&trk[0], ENGI_S1V, pi);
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
    chop();
    retrigger();
    borrowed();
    determinism();
    level();
    cost();
    if (argc > 1) {
        for (pi = 0; pi < ENG_S1V.npresets; pi++)
            demo(argv[1], pi);
        printf("s1v: demos in %s/\n", argv[1]);
    }
    if (bad)
        printf("s1v: %d check(s) FAILED\n", bad);
    return bad ? 1 : 0;
}
