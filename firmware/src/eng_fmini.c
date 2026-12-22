/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Guilherme Ruppert (FMini-1), Georgiy Mogelashvili (FMini-1 Pro): the voice, FMini-1 Pro's FMINI
 * (github.com/glamcoder/fmini-1-pro at ec8d381, GPL-3.0-only), itself a fork of Felucca; part of Felucca: free software
 * under the GNU General Public License, version 3 only (see LICENSE) */
/* FMINI: a synth voice in the style of the classic three-oscillator Moog instruments. Three oscillators (TRI, SHARK, SAW,
 * SQR, wide and narrow PULSE, band-limited by polyBLEP, SINE; ranges LO 32' 16' 8' 4' 2') and a noise source (white or
 * pink) -> the mixer (a level each, a squared curve) -> a 24 dB/oct transistor-ladder low-pass modelled on the
 * Minimoog's (tools/fmini_filter.py: its laws, the calibration read from CA-72's circuit notes) with its own contour
 * (ATTACK DECAY SUSTAIN; the release takes the DECAY time, as the original's) and keyboard tracking up to 1 V/oct. The
 * loudness contour is the host's ADSR. The host's LFO (or noise, M.MIX) goes to the pitch and / or the filter (M.DST),
 * MOD deep; the mod wheel (CC1) is a vibrato, +-1 semitone. Up to four voices a part (.poly, FMini-1's in Felucca).
 *
 * Parameters: EDIT 1 (FILTER) CUT, EMPH, CNTR (the contour's amount), KBD; EDIT 2 (CONTOUR) F.ATK, F.DEC, F.SUS, MOD.
 * The rest of the panel in ids no other engine of an FMINI track reads (as P600's: the retired DIGITAL's operators,
 * DRUM's lane level 3, ANALOG's filter TYPE), so every store has them already; fmini_desc names them on an FMINI track:
 *   RANGES    P_FM1_ATK DEC SUS          RNG 1, RNG 2, RNG 3
 *   WAVES     P_FM2_ATK DEC SUS REL      WAV 1, WAV 2, WAV 3, COLR (the noise: WHITE, PINK)
 *   DETUNE    P_FM3_ATK DEC SUS REL      ST 2, CT 2, ST 3, CT 3 (OSC 2 and 3 against OSC 1: semitones, cents)
 *   OSC MIX   P_FM4_ATK DEC SUS REL      OSC 1, OSC 2, OSC 3, NOISE (0: off)
 *   MOD OUT   P_FM1_LEVEL FM2, P_FTYPE, P_LN2   M.MIX (LFO .. noise), M.DST, OUT (LP, HP), GAIN (the sound's own level)
 * Felucca against FMini-1 Pro: no 32-byte patch in FM6's slot, no 200 slots and no SLOT parameter (a factory bank,
 * fmini_presets.h); the oscillators' switches are their levels (0: off); DET 2 / 3 as semitones and cents; the kept GLIDE,
 * the TUNE and the TEMPO of a patch are the host's; the LFO's square is its WAVE; the state in the part's engine memory
 * (2ND CORE: none is shared); the knobs glide per voice in ~12 ms (their steps are no zipper; FMini-1 Pro's 200 ms would
 * smear a parameter lock); the high-pass output bounded before its trim; a DC blocker (~7 Hz: the ladder's bias leaves a
 * little); the output at DCO's level with GAIN (tests/fmini_test.c).
 * Voice state: s[0..3] the ladder's stages, s[4] the feedback's lag pole (all Q8), s[5] s[6] the oscillators' drift
 * (cents, Q8), s[7] the contour (stage << 24 | level, Q23). ph[0..2] the oscillators. */
#include "fmini_filter.h"        /* the ladder's laws: FMINI_CUT FMINI_K FMINI_TRIM FMINI_CNTR FMINI_G FMINI_GX */
_Static_assert(FS == 44100, "fmini_filter.h's poles are 44.1 kHz's (tools/fmini_filter.py FS)");

enum { FM_CUT, FM_EMPH, FM_CNTR, FM_KBD, FM_FATK, FM_FDEC, FM_FSUS, FM_MOD };   /* P_E0.. */
#define FM_RNG P_FM1_ATK         /* .. DEC SUS: the three ranges */
#define FM_WAV P_FM2_ATK         /* .. DEC SUS: the three waves */
#define FM_COLR P_FM2_REL
#define FM_ST2 P_FM3_ATK         /* -7 .. +7 */
#define FM_CT2 P_FM3_DEC         /* -50 .. +50 */
#define FM_ST3 P_FM3_SUS
#define FM_CT3 P_FM3_REL
#define FM_LVL P_FM4_ATK         /* .. DEC SUS: the three levels */
#define FM_NOIS P_FM4_REL
#define FM_MMIX P_FM1_LEVEL      /* the modulation's source: 0 LFO .. 127 noise */
#define FM_MDST P_FM2_LEVEL      /* bit 0 the oscillators, 1 the filter */
#define FM_OUT P_FTYPE           /* 0 the low-pass, 1 the high-pass (of the same stages) */
#define FM_GAIN P_LN2            /* LEVEL's scale (F_DB: 112 0 dB, 0.5 dB a step), up to 126 (+7 dB) */
#define FM_GAIN_0DB 112
#define FM_POLY 4
#define FMINI_OUT_Q8 2048        /* the output's factor at GAIN 0 dB, Q8 (FMini-1 Pro's): the presets at DCO's level with their GAIN */
#define FMINI_VMAX 55000         /* a voice's bound: four of them at LEVEL 127 stay in fx.c mix_part's 32 bits (no factory
                                  * preset reaches it at velocity 127) */

static const char *const N_FM_RNG[] = {"LO", "32", "16", "8", "4", "2"};
static const char *const N_FM_WAV[] = {"TRI", "SHARK", "SAW", "SQR", "PLS W", "PLS N", "SINE"};
static const char *const N_FM_COLR[] = {"WHITE", "PINK"};
static const char *const N_FM_MDST[] = {"OFF", "OSC", "FILT", "BOTH"};
static const char *const N_FM_OUT[] = {"LP", "HP"};

/* the borrowed ids on an FMINI track (params.c track_desc, param_desc_of); 0: an id it leaves as it is */
#define FMD(l, f, mn, mx, d) {l, f, mn, mx, d, 0, 0}
#define FME(l, n, d, u) {l, F_ENUM, 0, (int16_t)(NELEM(n) - 1), d, n, u}
static const param_desc_t FM_D[P_FM4_REL - P_FM1_ATK + 1] = {
    [P_FM1_ATK - P_FM1_ATK] = FME("RNG 1", N_FM_RNG, 3, "FT"),
    [P_FM1_DEC - P_FM1_ATK] = FME("RNG 2", N_FM_RNG, 3, "FT"),
    [P_FM1_SUS - P_FM1_ATK] = FME("RNG 3", N_FM_RNG, 2, "FT"),
    [P_FM1_LEVEL - P_FM1_ATK] = FMD("M.MIX", F_PCT, 0, 127, 0),
    [P_FM2_ATK - P_FM1_ATK] = FME("WAV 1", N_FM_WAV, 2, 0),
    [P_FM2_DEC - P_FM1_ATK] = FME("WAV 2", N_FM_WAV, 2, 0),
    [P_FM2_SUS - P_FM1_ATK] = FME("WAV 3", N_FM_WAV, 2, 0),
    [P_FM2_REL - P_FM1_ATK] = FME("COLR", N_FM_COLR, 0, 0),
    [P_FM2_LEVEL - P_FM1_ATK] = FME("M.DST", N_FM_MDST, 0, 0),
    [P_FM3_ATK - P_FM1_ATK] = FMD("ST 2", F_SEMI, -7, 7, 0),
    [P_FM3_DEC - P_FM1_ATK] = {"CT 2", F_INT, -50, 50, 8, 0, "ct"},
    [P_FM3_SUS - P_FM1_ATK] = FMD("ST 3", F_SEMI, -7, 7, 0),
    [P_FM3_REL - P_FM1_ATK] = {"CT 3", F_INT, -50, 50, -6, 0, "ct"},
    [P_FM4_ATK - P_FM1_ATK] = FMD("OSC 1", F_PCT, 0, 127, 100),
    [P_FM4_DEC - P_FM1_ATK] = FMD("OSC 2", F_PCT, 0, 127, 90),
    [P_FM4_SUS - P_FM1_ATK] = FMD("OSC 3", F_PCT, 0, 127, 0),
    [P_FM4_REL - P_FM1_ATK] = FMD("NOISE", F_PCT, 0, 127, 0),
};
static const param_desc_t FM_D_OUT = FME("OUT", N_FM_OUT, 0, 0);
static const param_desc_t FM_D_GAIN = FMD("GAIN", F_DB, 0, 126, FM_GAIN_0DB);
#undef FMD
#undef FME
static const param_desc_t *fmini_desc(uint32_t id)
{
    if (id >= P_FM1_ATK && id <= P_FM4_REL)
        return FM_D[id - P_FM1_ATK].label ? &FM_D[id - P_FM1_ATK] : 0;   /* (P_FM3_LEVEL: not borrowed) */
    return id == FM_OUT ? &FM_D_OUT : id == FM_GAIN ? &FM_D_GAIN : 0;
}
/* a borrowed id that is a setting, not a movement: no motion (motion.c), not in the EVENTS list */
static int fmini_static(uint32_t id) { return id == FM_COLR || id == FM_MDST || id == FM_OUT; }

/* a part's state (its engine memory, engines.c ENG_MEM: zeros when FMINI comes onto it) */
typedef struct {
    int32_t cut, emp, cnt;       /* the CUT, EMPH, CNTR knobs gliding (Q16) */
    int32_t on;                  /* .. they follow (0: they start at the knobs) */
    int32_t dc;                  /* the output's coupling capacitor (Q8) */
} fmv_t;
typedef struct {
    fmv_t v[NVOICE];
    int32_t nst;                 /* the part's noise generator (0: not seeded) */
    int32_t pk[3];               /* its pink filter */
    int32_t mn;                  /* this block's modulation noise, +-16384 */
    int32_t nb[CTL];             /* this block's noise, +-65535: one source, all the part's voices */
} fmmem_t;
ENG_MEM_FITS("FMINI", sizeof(fmmem_t));
static fmmem_t *fmem_of(const track_t *t) { return (fmmem_t *)ENG_MEM((uint32_t)(t - trk) % NPART); }
static int32_t *fm_nst(const track_t *t)
{
    static const int32_t SEED[NPART] = {0x2F6E2B1, 0x1A2B3C5, 0x3C4D5E7, 0x0F1E2D3};
    fmmem_t *m = fmem_of(t);
    if (!m->nst)
        m->nst = SEED[(uint32_t)(t - trk) % NPART];
    return &m->nst;
}

/* once a block and part, before its voices: the noise (white, or pink: Kellet's filter) and the modulation's, when
 * something reads them */
static void fmini_block(track_t *t)
{
    fmmem_t *m = fmem_of(t);
    int32_t *nst;
    uint32_t i;
    for (i = 0; i < NVOICE && !t->v[i].active; i++)
        ;
    if (i == NVOICE)
        return;                                       /* nothing sounds */
    nst = fm_nst(t);
    if (t->p[FM_MMIX] > 0)
        m->mn = (int32_t)(noise32(nst) >> 17) - 16384;
    if (t->p[FM_NOIS] > 0) {
        int32_t b0 = m->pk[0], b1 = m->pk[1], b2 = m->pk[2];
        for (i = 0; i < CTL; i++) {
            int32_t w = (int32_t)(noise32(nst) >> 16) - 32768;   /* white, +-32768 */
            if (t->p[FM_COLR]) {
                b0 += ((w * 3245) >> 15) - ((b0 * 77) >> 15);      /* 0.0990 in, 0.99765 kept */
                b1 += ((w * 9716) >> 15) - ((b1 * 1212) >> 15);    /* 0.2965 in, 0.963 kept */
                b2 += ((w * 34495) >> 15) - ((b2 * 14090) >> 15);  /* 1.0527 in, 0.57 kept */
                w = clamp((b0 + b1 + b2 + ((w * 6056) >> 15)) >> 1, -65535, 65535);
            }
            m->nb[i] = w;
        }
        m->pk[0] = b0;
        m->pk[1] = b1;
        m->pk[2] = b2;
    }
}

/* ------------------------------------------------------------------ voice --- */
static inline int32_t fmini_shark(uint32_t ph)        /* a triangle that rises for 3/4 of the cycle */
{
    uint32_t x = ph >> 16;
    return x < 49152u ? (int32_t)((x * 43691u) >> 15) - 32768 : 32767 - (int32_t)((x - 49152u) * 4u);
}

/* the ladder's input is the mixer's sum 12 dB down and its output raised by the same: the original's ladder runs well
 * under its pairs' knee, so a waveform comes out as drawn while the singing sits at the hardware's level against it */
#define FMINI_LADDER_IN 2
/* a differential pair: tanh with its bias, the bias's own offset (pair_off) taken away (its 2nd harmonic at full level
 * is -37 dB) */
#define FMINI_PAIR_BIAS 1500
static inline int32_t fm_pair(int32_t x, int32_t pair_off) { return softclip(x + FMINI_PAIR_BIAS) - pair_off; }

/* dsp.c's blep, the same bits, with its bounds (lo, hi) and step d worked out once a block: two compares a sample */
static inline int32_t fm_blep(uint32_t ph, uint32_t d, uint32_t lo, uint32_t hi)
{
    int32_t x;
    if (ph < lo) {
        x = (int32_t)(ph / d);
        return x + x - ((x * x) >> 15) - 32768;
    }
    if (ph > hi) {
        x = -(int32_t)((0xFFFFFFFFu - ph) / d);
        return ((x * x) >> 15) + x + x + 32768;
    }
    return 0;
}

/* one oscillator into the mix at level g (Q15). keep -1 adds to what it holds, 0 writes it (the first oscillator).
 * A pulse is the saw less the saw a width on: 1/2, 1/3 (PLS W), 1/9 of the cycle (PLS N) */
static void fmini_wave(uint32_t w, uint32_t *php, uint32_t inc, int32_t g, int32_t *mix, uint32_t n, int32_t keep)
{
    uint32_t ph = *php, i, d = inc >> 15;
    uint32_t lo = d ? inc : 0u, hi = d ? 0xFFFFFFFFu - inc : 0xFFFFFFFFu;   /* d == 0: no residual at all */
    if (w == 0u) {
        for (i = 0; i < n; i++, ph += inc)
            mix[i] = (mix[i] & keep) + mulq15(osc_tri(ph), g);
    } else if (w == 1u) {
        for (i = 0; i < n; i++, ph += inc)
            mix[i] = (mix[i] & keep) + mulq15(fmini_shark(ph), g);
    } else if (w == 2u) {
        for (i = 0; i < n; i++, ph += inc)
            mix[i] = (mix[i] & keep) + mulq15(((int32_t)(ph >> 16) - 32768) - fm_blep(ph, d, lo, hi), g);
    } else if (w >= 6u) {
        for (i = 0; i < n; i++, ph += inc)
            mix[i] = (mix[i] & keep) + mulq15(osc_sine(ph), g);
    } else {
        uint32_t o = w == 3u ? 0x80000000u : w == 4u ? 0x55555555u : 0x1C71C71Cu;
        for (i = 0; i < n; i++, ph += inc) {
            uint32_t q = ph + o;
            mix[i] = (mix[i] & keep) + mulq15((((int32_t)(ph >> 16) - (int32_t)(q >> 16)) - fm_blep(ph, d, lo, hi) +
                                               fm_blep(q, d, lo, hi)) >> 1, g);
        }
    }
    *php = ph;
}

static void fmini_note_on(track_t *t, voice_t *v)
{
    if (!v->env && !v->env_out) {                     /* from silence: the ladder and the contour from 0 */
        int32_t *nst = fm_nst(t);
        v->s[0] = v->s[1] = v->s[2] = v->s[3] = v->s[4] = v->s[7] = 0;
        if (t->p[P_E0 + FM_EMPH] >= 96)               /* it will sing: a nudge (the hardware has its own noise) */
            v->s[0] = (noise32(nst) & 0x80000000u) ? 700 * 256 : -700 * 256;
        v->s[5] = (int32_t)(noise32(nst) >> 20) - 2048;   /* the VCOs start a little apart */
        v->s[6] = (int32_t)(noise32(nst) >> 20) - 2048;
        fmem_of(t)->v[(uint32_t)(v - t->v) % NVOICE].on = 0;
    }
    v->s[7] = (int32_t)(1u << 24) | (v->s[7] & 0xFFFFFF);   /* the contour attacks from where it is */
}

/* the contour, once a block: stage 1 attack, 2 decay to the sustain, 3 release (the DECAY time); level Q23 -> Q15 */
static int32_t fmini_contour(const int16_t *p, voice_t *v)
{
    uint32_t st = (uint32_t)v->s[7] >> 24;
    int32_t e = v->s[7] & 0xFFFFFF, k = (int32_t)ENV_EXP[p[P_E0 + FM_FDEC] & 127];
    if (!v->gate && st)
        st = 3;
    if (st == 1u) {                                   /* a capacitor charging toward a level above full: a concave rise */
        int32_t step = (int32_t)(ENV_LIN[p[P_E0 + FM_FATK] & 127] >> 1);
        int32_t d = (int32_t)(((int64_t)((5 << 21) - e) * step * 824) >> 32);   /* that ends in a corner */
        e += d < 1 ? 1 : d;
        if (e >= (1 << 23)) {
            e = 1 << 23;
            st = 2;
        }
    } else if (st == 2u)
        e += mulq16(((int32_t)p[P_E0 + FM_FSUS] << 16) - e, (uint32_t)k);
    else if (st == 3u)
        e -= mulq16(e, (uint32_t)k);
    v->s[7] = (int32_t)(st << 24) | (e & 0xFFFFFF);
    return e >> 8;
}

/* a * k / 65536 rounded (mulq16 floors: four stages of it leave a bias a quiet, low ladder cannot sing against) */
static inline int32_t fm_mulr(int32_t a, uint32_t k)
{
    return (int32_t)(((a >> 16) * (int32_t)k) + (int32_t)(((uint32_t)(a & 0xFFFF) * k + 32768u) >> 16));
}
/* a knob's glide: 1/16 of the way a block (~12 ms), an exact landing */
static inline int32_t fm_glide(int32_t at, int32_t want, int32_t on)
{
    int32_t d = want - at;
    return !on || (d < 2048 && d > -2048) ? want : at + (d >> 4);
}
/* tab at a knob's Q16 value, linear between its steps */
#define FM_AT(tab, q) ((q) >= 127 << 16 ? (int32_t)(tab)[127] \
                       : (tab)[(q) >> 16] + ((((int32_t)(tab)[((q) >> 16) + 1] - (int32_t)(tab)[(q) >> 16]) * \
                                              (((q) >> 8) & 255)) >> 8))

/* The filter: four equal one-pole stages, each a differential pair (tanh in front), the last stage's output fed back to the
 * first through a lag pole (the emphasis network), solved without a delay in the loop (zero-delay feedback: each stage
 * is a trapezoidal integrator, G = g / (1 + g), and the feedback is found from the stages' states before the sample is
 * processed). The lag pole puts the loop's 180-degree point at 0.686 of the stage pole: the filter sings at 1.578 times
 * its -3 dB corner, when the feedback k reaches 2.92. The knobs and the pitch work in 1/16 semitones of the singing pitch
 * (MIDI x 16): CUT the dial -5 .. +5, the keyboard 1 V/oct from F (MIDI 41) at KBD 127, the contour up to 6.3 octaves.
 * With the mixer silent and EMPH past 8 of 10 it sings a sine in tune.
 * Q formats: signals +-32768 (tanh(1)); the states Q8 (a quiet ladder at a low cutoff moves less than a LSB a sample);
 * G Q16; the prediction's coefficients c Q14; k Q12 */
static void fmini_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    fmmem_t *mm = fmem_of(t);
    fmv_t *x = &mm->v[(uint32_t)(v - t->v) % NVOICE];
    int32_t *nst = fm_nst(t);
    int32_t mix[CTL];
    int32_t env15 = fmini_contour(p, v), mod, lfo, p16, lc, k12, trim12, G16, gx16, c0, c1, c2, c3, inv14, kinv12, gq;
    int32_t pair_off = softclip(FMINI_PAIR_BIAS), dc = x->dc, keep = 0, dr[3];
    int32_t s0 = v->s[0], s1 = v->s[1], s2 = v->s[2], s3 = v->s[3], sx = v->s[4];
    uint32_t hp = p[FM_OUT] != 0, dst = (uint32_t)p[FM_MDST], i, k;
    if (n > CTL)
        n = CTL;

    /* modulation: the LFO or noise held for the block, MOD deep; the mod wheel's vibrato, +-1 semitone at full wheel */
    lfo = mulq15(t->lfo_val, t->lfo_fade);
    mod = mulq15(lfo, 32767 - (int32_t)p[FM_MMIX] * 258);
    if (p[FM_MMIX] > 0)
        mod += mulq15(mm->mn << 1, (int32_t)p[FM_MMIX] * 258);
    mod = mulq15(mod, (int32_t)p[P_E0 + FM_MOD] * 258);
    p16 = m->pitch16 + ((mulq15(lfo, (int32_t)t->mw * 258) * 16) >> 15) + (dst & 1u ? (mod * 16) >> 14 : 0);   /* +-2 st */

    /* the VCOs wander: a slow random walk per oscillator, about +-2 cents */
    v->s[5] += (((int32_t)(noise32(nst) >> 20) - 2048) >> 6) - (v->s[5] >> 11);
    v->s[6] += (((int32_t)(noise32(nst) >> 20) - 2048) >> 6) - (v->s[6] >> 11);
    dr[0] = v->s[5] >> 8;
    dr[1] = p[FM_CT2] + (v->s[6] >> 8);
    dr[2] = p[FM_CT3] + ((v->s[5] - v->s[6]) >> 9);

    for (k = 0; k < 3u; k++) {                        /* the oscillators into the mix */
        static const int16_t R16[6] = {-48 * 16, -24 * 16, -12 * 16, 0, 12 * 16, 24 * 16};   /* LO 32' .. 2' */
        int32_t g = p[FM_LVL + k], st = k ? p[k == 1u ? FM_ST2 : FM_ST3] * 16 : 0;
        uint32_t inc = cents_inc(clamp(p16 + R16[(uint32_t)p[FM_RNG + k] % 6u] + st, 0, 2047), dr[k], m->fine);
        if (g > 0) {
            fmini_wave((uint32_t)p[FM_WAV + k], &v->ph[k], inc, g * g * 2, mix, n, keep);
            keep = -1;
        } else
            v->ph[k] += inc * n;
    }
    if (!keep)
        for (i = 0; i < n; i++)
            mix[i] = 0;
    if (p[FM_NOIS] > 0) {
        int32_t g = p[FM_NOIS] * p[FM_NOIS] * 2;
        for (i = 0; i < n; i++)
            mix[i] += mulq15(mm->nb[i], g);
    }

    /* the singing pitch (MIDI x 16): the dial, the host's routings, the contour, the keyboard, the modulation */
    x->cut = fm_glide(x->cut, clamp(p[P_E0 + FM_CUT], 0, 127) << 16, x->on);
    x->emp = fm_glide(x->emp, clamp(p[P_E0 + FM_EMPH], 0, 127) << 16, x->on);
    x->cnt = fm_glide(x->cnt, clamp(p[P_E0 + FM_CNTR], 0, 127) << 16, x->on);
    x->on = 1;
    lc = FM_AT(FMINI_CUT, x->cut) + ((m->cutoff * 55) >> 10);   /* (the host's step: 1/14 octave) */
    lc += (int32_t)(((int64_t)env15 * FM_AT(FMINI_CNTR, x->cnt) * FMINI_CNTR_FULL16) >> 30);
    lc += ((v->pitch_cur - FMINI_NOTE0 * 16) * (int32_t)p[P_E0 + FM_KBD] * 516) >> 16;
    if (dst & 2u)
        lc += (mod * 547) >> 15;                      /* +-2.85 octaves */
    lc = clamp(lc, FMINI_GM0 * 16, FMINI_FOSC_MAX16);
    {   /* the stage pole G and the lag pole's (an entry a semitone, linear between), the feedback solved ahead */
        uint32_t ix = (uint32_t)((lc >> 4) - FMINI_GM0), fr = (uint32_t)lc & 15u, gxq, g2, g3, g4, om;
        int32_t den;
        G16 = (int32_t)((FMINI_G[ix] + (((FMINI_G[ix + 1u] - FMINI_G[ix]) * fr) >> 4) + 128u) >> 8);
        gxq = FMINI_GX[ix] + (((FMINI_GX[ix + 1u] - FMINI_GX[ix]) * fr) >> 4);
        gx16 = (int32_t)((gxq + 128u) >> 8);
        om = 65536u - (uint32_t)G16;
        g2 = ((uint32_t)G16 * (uint32_t)G16) >> 16;
        g3 = (g2 * (uint32_t)G16) >> 16;
        g4 = (g3 * (uint32_t)G16) >> 16;
        c3 = (int32_t)(om >> 2);                      /* y4 = G^4 u + c0 s0 + c1 s1 + c2 s2 + c3 s3 */
        c2 = (int32_t)(((uint32_t)G16 * om) >> 18);
        c1 = (int32_t)((g2 * om) >> 18);
        c0 = (int32_t)((g3 * om) >> 18);
        k12 = FM_AT(FMINI_K, x->emp);
        trim12 = FM_AT(FMINI_TRIM, x->emp);
        den = 65536 + ((k12 * (int32_t)(((gxq >> 8) * g4) >> 16)) >> 12);   /* 1 + k Gx G^4: the loop around the sample */
        inv14 = (int32_t)((1u << 30) / (uint32_t)den);
        kinv12 = (k12 * inv14) >> 14;
    }
    gq = LEVEL_Q12[clamp(p[FM_GAIN], 0, 126)] * FMINI_OUT_Q8 >> 8;

    for (i = 0; i < n; i++) {
        int32_t in = clamp(mix[i], -(32767 << FMINI_LADDER_IN), 32767 << FMINI_LADDER_IN) >> FMINI_LADDER_IN;
        int32_t S, fbc, u, xin, d, y1, y2, y3, y4, o;
        S = (c0 * ((s0 + 128) >> 8) + c1 * ((s1 + 128) >> 8) + c2 * ((s2 + 128) >> 8) + c3 * ((s3 + 128) >> 8)) >> 14;
        fbc = sx + fm_mulr((S << 8) - sx, (uint32_t)gx16);                /* what the stages hold, through the lag pole */
        u = ((in * inv14) >> 14) - ((kinv12 * ((fbc + 128) >> 8)) >> 12); /* the input less the feedback, the loop solved */
        xin = shl(fm_pair(u, pair_off), 8);
        d = fm_mulr(xin - s0, (uint32_t)G16);
        y1 = d + s0;
        s0 = y1 + d;
        d = fm_mulr(shl(fm_pair((y1 + 128) >> 8, pair_off), 8) - s1, (uint32_t)G16);
        y2 = d + s1;
        s1 = y2 + d;
        d = fm_mulr(shl(fm_pair((y2 + 128) >> 8, pair_off), 8) - s2, (uint32_t)G16);
        y3 = d + s2;
        s2 = y3 + d;
        d = fm_mulr(shl(fm_pair((y3 + 128) >> 8, pair_off), 8) - s3, (uint32_t)G16);
        y4 = d + s3;
        s3 = y4 + d;
        d = fm_mulr(y4 - sx, (uint32_t)gx16);         /* the lag pole follows the output */
        sx += d + d;
        /* HP: the stages are one-pole lows H; (1 - H)^4 = 1 - 4H + 6H^2 - 4H^3 + H^4 of their outputs */
        o = hp ? clamp((xin - 4 * y1 + 6 * y2 - 4 * y3 + y4) >> 8, -32767, 32767) : (y4 + 128) >> 8;
        o = (o * trim12) >> 12;
        dc += (shl(o, 8) - dc) >> 10;
        o -= dc >> 8;
        out[i] += clamp((voice_amp(o, m, i) * gq) >> 12, -FMINI_VMAX, FMINI_VMAX);
    }
    x->dc = dc;
    v->s[0] = s0;
    v->s[1] = s1;
    v->s[2] = s2;
    v->s[3] = s3;
    v->s[4] = sx;
}

/* the rest of a factory sound, what preset_t has no room for */
typedef struct {
    uint8_t rng[3], wav[3];
    int8_t st2, ct2, st3, ct3;
    uint8_t lvl[4], colr, mdst;
    uint8_t lfo[3];              /* RATE WAVE FADE */
    int8_t lfod[2], edpit;       /* LFO -> PIT, AMP; ENV -> PIT */
    uint8_t glide, gain;
} fmini_ext_t;
#include "fmini_presets.h"       /* FMINI_PRESETS, FMINI_PX (tools/fmini_presets.py) */
_Static_assert(NELEM(FMINI_PRESETS) == NELEM(FMINI_PX), "FMINI: an FMINI_PX per preset");
_Static_assert(NELEM(FMINI_PRESETS) <= 64, "FMINI: its favourites' row holds 64 (favorites.c)");

static const engine_t ENG_FMINI = {
    .name = "FMINI",
    .page_title = {"FILTER", "CONTOUR"},
    .edit = {
        {"CUT", F_PCT, 0, 127, 64, 0, 0},
        {"EMPH", F_PCT, 0, 127, 40, 0, 0},
        {"CNTR", F_PCT, 0, 127, 40, 0, 0},
        {"KBD", F_PCT, 0, 127, 64, 0, 0},
        {"F.ATK", F_TIME, 0, 127, 0, 0, 0},
        {"F.DEC", F_TIME, 0, 127, 80, 0, 0},
        {"F.SUS", F_PCT, 0, 127, 40, 0, 0},
        {"MOD", F_PCT, 0, 127, 0, 0, 0},
    },
    .presets = FMINI_PRESETS,
    .npresets = NELEM(FMINI_PRESETS),
    .note_on = fmini_note_on,
    .render = fmini_render,
    .knob = {P_E0 + FM_CUT, P_E0 + FM_EMPH, P_E0 + FM_CNTR, P_E0 + FM_FDEC},
    .poly = FM_POLY,
    .mem = sizeof(fmmem_t),
    .block = fmini_block,
    .keep = 0x13,                /* the ladder (s[0] s[1] s[4]; s[2] s[3] and the rest as note_on leaves them) */
};

/* an FMINI factory preset's panel beyond preset_t, its LFO and glide (apply_preset_to, after the rest) */
static void fmini_track_loaded(track_t *t, uint32_t pi)
{
    const fmini_ext_t *x;
    uint32_t k;
    if (t->eng_req % NENGINES != ENGI_FMINI)
        return;
    x = &FMINI_PX[pi % NELEM(FMINI_PX)];
    for (k = 0; k < 3u; k++) {
        t->p[FM_RNG + k] = x->rng[k];
        t->p[FM_WAV + k] = x->wav[k];
    }
    for (k = 0; k < 4u; k++)
        t->p[FM_LVL + k] = x->lvl[k];                 /* (.. NOISE) */
    t->p[FM_ST2] = x->st2;
    t->p[FM_CT2] = x->ct2;
    t->p[FM_ST3] = x->st3;
    t->p[FM_CT3] = x->ct3;
    t->p[FM_COLR] = x->colr;
    t->p[FM_MDST] = x->mdst;
    t->p[P_LRATE] = x->lfo[0];
    t->p[P_LWAVE] = x->lfo[1];
    t->p[P_LFADE] = x->lfo[2];
    t->p[P_LD_PIT] = x->lfod[0];
    t->p[P_LD_AMP] = x->lfod[1];
    t->p[P_ED_PIT] = x->edpit;
    t->p[P_GLIDE] = x->glide;
    t->p[FM_GAIN] = x->gain;
}
