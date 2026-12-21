/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Marc Masse: the voice, Guru-600's P600 (github.com/MarcGoudy/guru-600 at 543ce3a, 1.9.0, GPL-3.0-only),
 * itself a fork of Felucca; part of Felucca: free software under the GNU General Public License, version 3 only (see LICENSE) */
/* P600: a Prophet-600 voice, Guru-600's. Two oscillators per voice, each a sum of saw, triangle and pulse (any of the
 * three), OSC A hard-synced to OSC B, a mixer between them, a four-pole (24 dB/oct) resonant low-pass ladder with its own
 * ADSR, keyboard tracking (OFF / HALF / FULL, from the lowest C of the original's keyboard) and POLY-MOD: the filter
 * envelope and OSC B, each with its amount, to OSC A's frequency and / or the cutoff (OSC B at audio rate). Guru-600's
 * additions: VINTAGE (each voice's own drift), a 12 dB/oct high-pass, SUB, NOISE, LFO B, POLY-MOD's further destinations
 * (PM D2), the filter's 12 dB SLOPE, OSC A's and B's continuous SHAPE.
 * The amplitude is the host's ADSR, the LFO the host's (its PIT / FLT / SHP destinations: SHP is the pulse widths),
 * GLIDE and UNISON the host's VOICE page.
 *
 * Parameters: EDIT 1 (OSC) A WAV, A FRQ, B WAV, B FRQ; EDIT 2 (FILTER) CUT, RES, MIX, FENV. The rest of the panel in ids
 * no other engine of a P600 track reads (as S1VAV's: the retired DIGITAL's operators, DRUM's lane levels 1 and 2, DCO's
 * RANGE, ANALOG's filter TYPE), so every store has them already (projects, user presets, undo, backups); p600_desc names
 * them on a P600 track (params.c), and a sound load takes its defaults from param_desc_of:
 *   PW SYNC   P_FM2_ATK DEC SUS REL      A PW, B PW, B FINE, SYNC
 *   WAVE SHP  P_LN0 P_LN1, P_LN2         A SHP, B SHP (0: OFF, A WAV / B WAV as they are), GAIN (the sound's own level)
 *   FLT ENV   P_FM1_ATK DEC SUS REL      the filter envelope
 *   POLY MOD  P_FM3_ATK DEC SUS, P_DRNG  PM ENV (amount), PM B (amount), PM DS (OFF FRQ A, FILT, BOTH, PW A ..), PM D2
 *   EXTRAS    P_FM4_ATK, P_FM3_REL, P_FM4_LEVEL, P_DETUNE   VINTAGE, KBD tracking, POLY (8 / 6), the unison's detune
 *   EXTRAS 2  P_FM4_DEC SUS REL, P_FTYPE HPF, SUB, NOISE, SLOPE (24 / 12 dB)
 *   LFO B     P_FM1_LEVEL FM2 FM3        RATE, DEPTH, DEST
 * Felucca against Guru-600 1.9.0: no MORPH, no IMPORT / EXPORT, no places (a factory bank of 32, p600_presets.h); SUB, LFO
 * B's DEPTH and the SHAPEs kept as they show (0 = none), not 127 - x (Guru-600's for its older stores; Felucca has none);
 * PM D2 in P_DRNG (Guru-600's P_ED_FX, the same id); the ladder's G table generated (P6_GT, tools/gen_tables.py), not made
 * in the audio ISR; the matrix slots a factory sound sets in p600_track_loaded (Guru-600: ui.c); a DC blocker (~7 Hz)
 * before the knee and one after it (HARD SYNC and POLY-MOD leave a synced saw a DC of up to 2/3 of a voice, which
 * Guru-600 passes on; the knee's lopsided clipping a little more); the output x 1.5, not x 4 (DCO's level: tests/p600_test.c);
 * the factory sounds' A FRQ, B FRQ, B FINE as GliGli's firmware plays the programs (their CHROMATIC mode: Guru-600's
 * make_bank.py left A and B up to 12 semitones apart), each held note on a semitone (PM B set for A's mean under
 * POLY-MOD from OSC B), PM EN at the original's depth (half Guru-600's), no LFO where a program's amount is 0
 * (tools/p600_presets.py tune).
 * Voice state: s[0] s[1] s[6] s[7] the ladder's four stages, s[4] the filter envelope (Q24), s[5] its stage
 * (1 attack, 2 decay / sustain, 3 release, 0 idle), s[2] a per-voice drift seed, s[3] its hiss. ph[0] OSC A, ph[1] OSC B. */

enum { P6_A_WAV, P6_A_FRQ, P6_B_WAV, P6_B_FRQ, P6_CUT, P6_RES, P6_MIX, P6_FENV };
#define P6_FATK P_FM1_ATK
#define P6_FDEC P_FM1_DEC
#define P6_FSUS P_FM1_SUS
#define P6_FREL P_FM1_REL
#define P6_APW P_FM2_ATK
#define P6_BPW P_FM2_DEC
#define P6_BFIN P_FM2_SUS
#define P6_SYNC P_FM2_REL
#define P6_PMENV P_FM3_ATK
#define P6_PMB P_FM3_DEC
#define P6_PMDST P_FM3_SUS
#define P6_KBD P_FM3_REL
#define P6_VINT P_FM4_ATK        /* VINTAGE, the analog instability: each voice's own detune and cutoff */
#define P6_HPF P_FM4_DEC         /* a 12 dB/oct high-pass after the ladder: 1..127 = about 30 Hz .. 3.5 kHz, 0 = off */
#define P6_SUB P_FM4_SUS         /* a square one octave under OSC A, its level in the mixer */
#define P6_NOIS P_FM4_REL        /* white noise, its level in the mixer */
#define P6_L2RATE P_FM1_LEVEL    /* LFO B (one for the part, its voices in step, as a Prophet's), a triangle: RATE (F_LFOHZ) */
#define P6_L2AMT P_FM2_LEVEL     /* .. its depth */
#define P6_L2DST P_FM3_LEVEL     /* .. 0 PITCH, 1 PW A, 2 PW B, 3 FILT, 4 AMP, 5 OFF */
enum { P6L2_PITCH, P6L2_PWA, P6L2_PWB, P6L2_FILT, P6L2_AMP, P6L2_OFF };
#define P6_POLY P_FM4_LEVEL      /* 0 = eight voices, anything else six (the original's; voice.c trk_nvoice) */
#define P6_PMD2 P_DRNG           /* POLY MOD > PM D2: bit 0 RES, 1 FRQ B, 2 NOISE */
#define P6_SLOPE P_FTYPE         /* EXTRAS 2 > SLOPE: 0 24 dB (the original's), 1 12 dB (the ladder's second stage) */
#define P6_ASHP P_LN0            /* OSC A's continuous SHAPE: 0 OFF (A WAV), 1..127 the saw through the triangle and the saw */
#define P6_BSHP P_LN1            /* with the pulse to the pulse (as the later Prophets' wave shape); OSC B's */
#define P6_GAIN P_LN2            /* 1.9.x: the sound's own level, LEVEL's scale (F_DB: 112 0 dB, 0.5 dB a step) up to 126
                                  * (+7 dB): the Prophet-600 keeps no volume per program and the v2022 collection's lie
                                  * 40 dB apart (tools/p600_presets.py GAIN). 127, DRUM's lane default, is what a P600 track
                                  * stored before it holds: played as 0 dB (p6_gain) */
#define P6_GAIN_0DB 112

/* the waves an oscillator sums: bit 0 saw, 1 triangle, 2 pulse */
static const char *const N_P6_WAVE[] = {"OFF", "SAW", "TRI", "SAW+T", "PLS", "SAW+P", "TRI+P", "ALL"};
static const char *const N_P6_PMDST[] = {"OFF", "FRQ A", "FILT", "BOTH", "PW A", "FRQ+PW", "FLT+PW", "ALL"};
static const char *const N_P6_PMD2[] = {"OFF", "RES", "FRQ B", "RES+B", "NOISE", "RES+N", "B+NOIS", "ALL"};
static const char *const N_P6_KBD[] = {"OFF", "HALF", "FULL"};
static const char *const N_P6_SYNC[] = {"OFF", "ON"};
static const char *const N_P6_POLY[] = {"8", "6"};
static const char *const N_P6_L2DST[] = {"PITCH", "PW A", "PW B", "FILT", "AMP", "OFF"};
static const char *const N_P6_SLOPE[] = {"24 dB", "12 dB"};

/* the borrowed ids on a P600 track (params.c track_desc, param_desc_of); 0: an id it leaves as it is. The defaults are
 * Guru-600's for a program (p600_track_loaded sets a factory sound's own) */
#define P6D(l, f, mx, d) {l, f, 0, mx, d, 0, 0}
#define P6E(l, n, d) {l, F_ENUM, 0, (int16_t)(NELEM(n) - 1), d, n, 0}
static const param_desc_t P6_D_FM[P_FM4_LEVEL - P_FM1_ATK + 1] = {
    [P_FM1_ATK - P_FM1_ATK] = P6D("ATK", F_TIME, 127, 0),
    [P_FM1_DEC - P_FM1_ATK] = P6D("DEC", F_TIME, 127, 70),
    [P_FM1_SUS - P_FM1_ATK] = P6D("SUS", F_PCT, 127, 64),
    [P_FM1_REL - P_FM1_ATK] = P6D("REL", F_TIME, 127, 60),
    [P_FM2_ATK - P_FM1_ATK] = P6D("A PW", F_PCT, 127, 64),
    [P_FM2_DEC - P_FM1_ATK] = P6D("B PW", F_PCT, 127, 64),
    [P_FM2_SUS - P_FM1_ATK] = P6D("B FIN", F_INT, 127, 0),
    [P_FM2_REL - P_FM1_ATK] = P6E("SYNC", N_P6_SYNC, 0),
    [P_FM3_ATK - P_FM1_ATK] = P6D("PM EN", F_PCT, 127, 0),
    [P_FM3_DEC - P_FM1_ATK] = P6D("PM B", F_PCT, 127, 0),
    [P_FM3_SUS - P_FM1_ATK] = P6E("PM DS", N_P6_PMDST, 0),
    [P_FM3_REL - P_FM1_ATK] = P6E("KBD", N_P6_KBD, 2),
    [P_FM4_ATK - P_FM1_ATK] = P6D("VINT", F_PCT, 127, 24),
    [P_FM4_DEC - P_FM1_ATK] = P6D("HPF", F_PCT, 127, 0),
    [P_FM4_SUS - P_FM1_ATK] = P6D("SUB", F_PCT, 127, 0),
    [P_FM4_REL - P_FM1_ATK] = P6D("NOISE", F_PCT, 127, 0),
    [P_FM1_LEVEL - P_FM1_ATK] = P6D("RATE", F_LFOHZ, 127, 60),
    [P_FM2_LEVEL - P_FM1_ATK] = P6D("DEPTH", F_PCT, 127, 0),
    [P_FM3_LEVEL - P_FM1_ATK] = P6E("DEST", N_P6_L2DST, P6L2_OFF),
    [P_FM4_LEVEL - P_FM1_ATK] = P6E("POLY", N_P6_POLY, 1),
};
static const param_desc_t P6_D_PMD2 = P6E("PM D2", N_P6_PMD2, 0);
static const param_desc_t P6_D_SLOPE = P6E("SLOPE", N_P6_SLOPE, 0);
static const param_desc_t P6_D_SHP[2] = {P6D("A SHP", F_PCT, 127, 0), P6D("B SHP", F_PCT, 127, 0)};
static const param_desc_t P6_D_GAIN = P6D("GAIN", F_DB, 126, P6_GAIN_0DB);
#undef P6D
#undef P6E
static const param_desc_t *p600_desc(uint32_t id)
{
    if (id >= P_FM1_ATK && id <= P_FM4_LEVEL)
        return &P6_D_FM[id - P_FM1_ATK];
    if (id == P6_ASHP || id == P6_BSHP)
        return &P6_D_SHP[id - P6_ASHP];
    if (id == P6_GAIN)
        return &P6_D_GAIN;
    return id == P6_PMD2 ? &P6_D_PMD2 : id == P6_SLOPE ? &P6_D_SLOPE : 0;
}
/* a borrowed id that is a setting, not a movement (a switch): no motion (motion.c), not in the EVENTS list */
static int p600_static(uint32_t id)
{
    return id == P6_SYNC || id == P6_PMDST || id == P6_KBD || id == P6_L2DST || id == P6_POLY || id == P6_PMD2 ||
           id == P6_SLOPE;
}

/* GAIN as the output's factor, Q12 with the x 1.5 that puts P600 at DCO's level: 6144 at 0 dB (and at 127, a store's of
 * before GAIN: p6_gain's (x * 6144) >> 12 is then the (x * 3) >> 1 of before, bit for bit) */
static inline int32_t p6_gain(const int16_t *p)
{
    int32_t g = p[P6_GAIN];
    return g >= 127 ? 6144 : (int32_t)LEVEL_Q12[clamp(g, 0, 126)] * 3 >> 1;
}

/* G = g / (1 + g) of the one-pole stages for a cutoff 0..127 << 8 (Q15; P6_GT: tools/gen_tables.py, from SVF_G's g) */
static inline int32_t p6_g(int32_t cut)
{
    int32_t i, g;
    cut = clamp(cut, 0, 127 << 8);
    i = cut >> 8;
    g = P6_GT[i];
    if (i < 127)
        g += ((P6_GT[i + 1] - g) * (cut & 255)) >> 8;
    return g;
}

/* the ladder's coefficients: G, 1 - G, G^4 and 1 / (1 + k G^4) (Q15); k 0..5.7 (Q12) */
typedef struct { int32_t g, b, g4, inv, k; } p6lad_t;
static inline void p6_coef(p6lad_t *c, int32_t cut, int32_t k)
{
    int32_t g2;
    c->g = p6_g(cut);
    c->b = 32768 - c->g;
    g2 = mulq15(c->g, c->g);
    c->g4 = mulq15(g2, g2);
    c->k = k;
    c->inv = (int32_t)((1u << 30) / (uint32_t)(32768 + ((k * c->g4) >> 12)));
}

/* a * q (q Q15, at most 1.0) for a up to 2^20: a's three low bits go (32 bits, no overflow) */
static inline int32_t p6_mul(int32_t q, int32_t a) { return (q * (a >> 3) + 2048) >> 12; }
/* a * q rounded (not floored: the floor's dead zone would stop the faint signal a self-oscillation grows from) */
static inline int32_t p6_mq(int32_t q, int32_t a) { return (q * a + 16384) >> 15; }

/* one sample of the ladder (Zavalishin's zero-delay form, the input through tanh): in about +-16384, the stages
 * within +-65535 (b * 65535 fits 32 bits). Its four-pole output; *y2 (SLOPE 12 dB) the second stage's, the feedback
 * still from the fourth (the resonance as at 24 dB) */
static inline int32_t p6_ladder(const p6lad_t *c, int32_t in, int32_t *st, int32_t *y2)
{
    int32_t g = c->g, b = c->b, y, x, sig;
    sig = p6_mul(b, st[3] + p6_mul(g, st[2] + p6_mul(g, st[1] + p6_mul(g, st[0]))));
    y = p6_mul(c->inv, p6_mul(c->g4, in) + sig);
    x = softclip(in - ((c->k * y) >> 12));             /* the feedback, softly limited as the CEM3320's input */
    y = p6_mq(g, x) + p6_mq(b, st[0]);
    st[0] = clamp(2 * y - st[0], -65535, 65535);
    y = p6_mq(g, y) + p6_mq(b, st[1]);
    st[1] = clamp(2 * y - st[1], -65535, 65535);
    sig = y;                                          /* (the second stage's output) */
    y = p6_mq(g, y) + p6_mq(b, st[2]);
    st[2] = clamp(2 * y - st[2], -65535, 65535);
    y = p6_mq(g, y) + p6_mq(b, st[3]);
    st[3] = clamp(2 * y - st[3], -65535, 65535);
    *y2 = sig;
    return y;
}

/* an oscillator's waves summed, at half scale each: w bit 0 saw, 1 triangle, 2 pulse of width pw */
static inline int32_t p6_osc(uint32_t w, uint32_t ph, uint32_t inc, uint32_t pw)
{
    int32_t s = 0;
    if (w & 1u)
        s += osc_saw(ph, inc);
    if (w & 2u)
        s += osc_tri(ph);
    if (w & 4u)
        s += shl(osc_pulse(ph, inc, pw), 1);
    return s >> 1;
}
/* two sums faded, k 0..256 of the way from w0 to w1 (SHAPE) */
static int32_t p6_osc_m(uint32_t w0, uint32_t w1, int32_t k, uint32_t ph, uint32_t inc, uint32_t pw)
{
    int32_t s = p6_osc(w0, ph, inc, pw);
    return w0 == w1 || !k ? s : s + (((p6_osc(w1, ph, inc, pw) - s) * k) >> 8);
}
/* a SHAPE 1..127 as the two waves it is between and how far (0..256): SAW 1, TRI 43, SAW+P 85, PLS 127 */
static int32_t p6_shape(int32_t s, uint32_t *w0, uint32_t *w1)
{
    static const uint8_t ORD[4] = {1, 2, 5, 4};
    int32_t t = (s - 1) * 256 / 42, g = t >> 8;
    if (g >= 3)
        g = 2, t = 3 << 8;
    *w0 = ORD[g];
    *w1 = ORD[g + 1];
    return t - (g << 8);
}

/* a pulse width 0..127 (the original's knob: 64 square) as a phase offset, 2 % .. 98 %, plus the shape modulation */
static inline uint32_t p6_pw(int32_t v, int32_t shape)
{
    int32_t w = (v << 9) + shl(shape - (64 << 8), 1);  /* Q16 of the cycle */
    return (uint32_t)clamp(w, 1311, 64225) << 16;
}

static void p600_note_on(track_t *t, voice_t *v)
{
    (void)t;
    v->ph[1] = v->ph[0] + 0x40000000u;
    if (!v->s[2])
        v->s[2] = (int32_t)(0x2468ACEu + v->age * 2654435761u);   /* the voice's drift */
    v->s[5] = 1;                                      /* the filter envelope attacks (from where it is) */
}

/* one control tick of the filter envelope (the host's curves: ENV_LIN, ENV_EXP); returns Q15 */
static int32_t p6_fenv(const int16_t *p, voice_t *v)
{
    int32_t e = v->s[4];
    if (!v->gate && v->s[5] && v->s[5] < 3)
        v->s[5] = 3;
    switch (v->s[5]) {
    case 1:
        e += (int32_t)ENV_LIN[p[P6_FATK] & 127];
        if (e >= (1 << 24)) {
            e = 1 << 24;
            v->s[5] = 2;
        }
        break;
    case 2:
        e += mulq16(((int32_t)p[P6_FSUS] << 17) - e, ENV_EXP[p[P6_FDEC] & 127]);
        break;
    case 3:
        e -= mulq16(e, ENV_EXP[p[P6_FREL] & 127]);
        if (e < (1 << 12)) {
            e = 0;
            v->s[5] = 0;
        }
        break;
    default:
        e = 0;
        break;
    }
    v->s[4] = e;
    return e >> 9;
}

/* EXTRAS 2's state, a voice's own (the part's engine memory, engines.c ENG_MEM): the high-pass's two stages, the
 * sub-oscillator's sign (flips each time OSC A wraps); the output's coupling capacitors, before and after the knee (Q8) */
typedef struct { int32_t h1, h2, sub, dc, dc2; } p6x_t;
typedef struct { p6x_t v[NVOICE]; uint32_t l2ph; int32_t l2; } p6mem_t;   /* (and the part's LFO B: phase, value Q15) */
ENG_MEM_FITS("P600", sizeof(p6mem_t));
static p6mem_t *p6mem_of(const track_t *t) { return (p6mem_t *)ENG_MEM((uint32_t)(t - trk) % NPART); }
static p6x_t *p6x_of(const track_t *t, const voice_t *v)
{
    return &p6mem_of(t)->v[(uint32_t)(v - t->v) % NVOICE];
}
/* once a block and part (engine_t.block): LFO B on, its triangle; nothing when it is OFF */
static void p600_block(track_t *t)
{
    p6mem_t *m = p6mem_of(t);
    int32_t s;
    if (t->p[P6_L2DST] >= P6L2_OFF || t->p[P6_L2AMT] <= 0) {
        m->l2 = 0;
        return;
    }
    m->l2ph += LFO_INC[t->p[P6_L2RATE] & 127];
    s = (int32_t)(m->l2ph >> 15);                      /* 0..131071 */
    m->l2 = s < 65536 ? s - 32768 : 98303 - s;
}

static void p600_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t wa = (uint32_t)p[P_E0 + P6_A_WAV] & 7u, wb = (uint32_t)p[P_E0 + P6_B_WAV] & 7u, i;
    uint32_t sync = p[P6_SYNC] != 0, dst = (uint32_t)p[P6_PMDST] & 7u;
    uint32_t wa1 = wa, wb1 = wb;
    int32_t wf = dst & 1u ? 256 : 0, wt = dst & 2u ? 256 : 0, kq = p[P6_KBD] * 256;
    int32_t wp = dst & 4u ? 256 : 0;                  /* (PW A's weight) */
    int32_t fenv = p6_fenv(p, v);
    int32_t ka = 0, kb = 0;                           /* each oscillator's SHAPE fade */
    {
        int32_t sa = clamp(p[P6_ASHP], 0, 127), sb = clamp(p[P6_BSHP], 0, 127);
        if (sa)
            ka = p6_shape(sa, &wa, &wa1);
        if (sb)
            kb = p6_shape(sb, &wb, &wb1);
    }
    int32_t vint = p[P6_VINT];                         /* VINTAGE 0..127: each voice off by up to +-20 cents, its */
    int32_t drift = (((int32_t)((uint32_t)v->s[2] >> 24) - 128) * vint * 3) >> 10;   /* cutoff by up to +-6 steps */
    int32_t cdrift = (((int32_t)(((uint32_t)v->s[2] >> 16) & 255u) - 128) * vint * 6) >> 6;
    int32_t pa = m->pitch16 + (p[P_E0 + P6_A_FRQ] - 24) * 16;
    int32_t pb = m->pitch16 + (p[P_E0 + P6_B_FRQ] - 24) * 16;
    int32_t pmenv = (fenv * p[P6_PMENV]) >> 7;        /* Q15 */
    uint32_t d2 = (uint32_t)p[P6_PMD2] & 7u, two = p[P6_SLOPE] == 1;
    int32_t pmb = p[P6_PMB] * (dst | d2 ? 1 : 0);
    int32_t kbd = ((kq >> 4) * (v->pitch16 - 36 * 16) * 150) >> 8;   /* FULL: 1.17 cutoff steps a semitone */
    int32_t cut = (p[P_E0 + P6_CUT] << 8) + m->cutoff + kbd + ((fenv * p[P_E0 + P6_FENV]) >> 7) + cdrift;
    int32_t k = p[P_E0 + P6_RES] * 23406 / 127;      /* 0 .. 5.7 (Q12): self-oscillation past 7 of 10 (k 4), as the
                                                        * original's manual says (CM600A 7-5) */
    int32_t comp = 4096 + (k >> 2);                   /* the ladder's passband loss, half made up */
    int32_t mb = p[P_E0 + P6_MIX] * 258, ma = 32767 - mb;
    uint32_t pwa = p6_pw(p[P6_APW], m->shape), pwb = p6_pw(p[P6_BPW], m->shape);
    uint32_t inca, incb, ph0 = v->ph[0], ph1 = v->ph[1];
    int32_t nz = v->s[3] ? v->s[3] : 0x13579BDF ^ (int32_t)(v->age * 2654435761u);   /* the voice's own hiss (s[3]):
                                                       * no state shared between the cores (2ND CORE) */
    int32_t st[4] = {v->s[0], v->s[1], v->s[6], v->s[7]};
    p6lad_t c;
    p6x_t *x = p6x_of(t, v);
    int32_t hg = p[P6_HPF] ? p6_g(p[P6_HPF] * 96 / 127 << 8) : 0;   /* (Q15; 0: no high-pass, nothing computed) */
    int32_t sub = clamp(p[P6_SUB], 0, 127) * 129, nzl = p[P6_NOIS] * 129;   /* 0..16383 */
    int32_t gq = p6_gain(p);                          /* (GAIN and the x 1.5, Q12) */
    int32_t pbq = 0, bfx = 0, nzb = nzl;              /* (PM D2 > FRQ B from OSC B: B's pitch, its fine factor) */
    if (dst & 1u)
        pa += (((pmenv * 960) >> 15) * wf) >> 8;      /* PM ENV -> FRQ A: up to 5 octaves */
    if (dst & 2u)
        cut += (pmenv * wt) >> 8;                     /* PM ENV -> FILT */
    if (d2) {                                         /* PM D2: what 1982's POLY-MOD could not reach */
        if (d2 & 1u)                                  /* PM ENV -> RES: up to the whole knob */
            k = clamp(k + ((pmenv * 23406) >> 15), 0, 23406), comp = 4096 + (k >> 2);
        if (d2 & 2u)                                  /* PM ENV -> FRQ B: up to 5 octaves, as FRQ A */
            pb += (pmenv * 960) >> 15;
        if (d2 & 4u)                                  /* PM ENV -> NOISE: the noise's level up to full */
            nzl = clamp(nzl + (pmenv >> 1), 0, 16383), nzb = nzl;
    }
    int32_t pwq = (int32_t)(pwa >> 16);               /* PW A, Q16 of the cycle */
    int32_t l2d = t->p[P6_L2DST] < P6L2_OFF ? t->p[P6_L2DST] : P6L2_OFF;
    int32_t l2amt = clamp(t->p[P6_L2AMT], 0, 127);
    int32_t l2 = l2d < P6L2_OFF ? (p6mem_of(t)->l2 * l2amt) >> 7 : 0;   /* +-32767 */
    int32_t l2amp = 32767;
    if (l2) {                                         /* LFO B to its destination */
        switch (l2d) {
        case P6L2_PITCH: pa += (l2 * 192) >> 15; pb += (l2 * 192) >> 15; break;   /* +-1 octave */
        case P6L2_PWA: pwq = clamp(pwq + ((l2 * 29491) >> 15), 1311, 64225); pwa = (uint32_t)pwq << 16; break;
        case P6L2_PWB: pwb = (uint32_t)clamp((int32_t)(pwb >> 16) + ((l2 * 29491) >> 15), 1311, 64225) << 16; break;
        case P6L2_FILT: cut += (l2 * 48) >> 7; break;  /* +-48 cutoff steps */
        default: {                                    /* AMP: down by the depth at the LFO's top, none at its foot */
            int32_t dp = l2amt * 258;
            l2amp = 32767 - ((dp * ((p6mem_of(t)->l2 + 32768) >> 1)) >> 15);
            break;
        }
        }
    }
    if (dst & 4u) {                                   /* PM ENV -> PW A: up to 45 % of the cycle wider */
        pwq = clamp(pwq + ((((pmenv * 29491) >> 15) * wp) >> 8), 1311, 64225);
        pwa = (uint32_t)pwq << 16;
    }
    inca = pitch_inc(clamp(pa, 0, 2047));
    incb = cents_inc(clamp(pb, 0, 2047), p[P6_BFIN] * 100 / 127, 0);   /* B FINE: up to a semitone up */

    inca += (uint32_t)((int32_t)(inca >> 12) * (m->fine + drift));
    incb += (uint32_t)((int32_t)(incb >> 12) * (m->fine - drift));
    if ((d2 & 2u) && pmb) {                           /* (FRQ B from OSC B, a sample's own: cents_inc in two parts) */
        int32_t ct = p[P6_BFIN] * 100 / 127, d16 = ct * 16 / 100;
        pbq = pb + d16;
        bfx = (ct * 16 - d16 * 100) * 2367 / 16000 + m->fine - drift;
    }
    p6_coef(&c, cut, k);
    uint32_t was = ((uint32_t)x->sub >> 1) & 1u, xf = was != two;   /* (SLOPE's fade, Q15 a sample) */
    int32_t xs = n ? 32768 / (int32_t)n : 0, xg = 0;
    for (i = 0; i < n; i++) {
        int32_t b = p6_osc_m(wb, wb1, kb, ph1, incb, pwb), a, s;
        uint32_t ia = inca, ib = incb;
        if (pmb) {                                    /* POLY-MOD from OSC B at audio rate */
            int32_t src = wb ? b : osc_tri(ph1);
            int32_t d = (src * pmb) >> 7;             /* +-32767 at full */
            if (dst & 1u)
                ia = pitch_inc(clamp(pa + ((((d * 768) >> 15) * wf) >> 8), 0, 2047));   /* up to +-4 octaves */
            if (!(i & 3u)) {                          /* the cutoff every 4 samples (11 kHz): a divide less */
                if (d2 & 1u)                          /* (RES from OSC B, +-half the knob) */
                    p6_coef(&c, cut + (dst & 2u ? ((d >> 1) * wt) >> 8 : 0), clamp(k + ((d * 11703) >> 15), 0, 23406));
                else if (dst & 2u)
                    p6_coef(&c, cut + (((d >> 1) * wt) >> 8), k);
            }
            if (dst & 4u)                             /* PW A from OSC B: +-45 % of the cycle */
                pwa = (uint32_t)clamp(pwq + ((((d * 29491) >> 15) * wp) >> 8), 1311, 64225) << 16;
            if (d2 & 2u) {                            /* (FRQ B from OSC B itself: its own FM, up to +-4 octaves) */
                ib = pitch_inc(clamp(pbq + ((d * 768) >> 15), 0, 2047));
                ib += (uint32_t)((int32_t)(ib >> 12) * bfx);
            }
            if (d2 & 4u)                              /* (NOISE from OSC B: its level follows B, up to full) */
                nzl = clamp(nzb + (d >> 1), 0, 16383);
        }
        a = p6_osc_m(wa, wa1, ka, ph0, ia, pwa);
        ph0 += ia;
        if (ph0 < ia)                                 /* (OSC A wrapped: the sub-oscillator's half period ends) */
            x->sub ^= 1;                              /* (bit 0; bit 1: the slope the last block ended on) */
        ph1 += ib;
        if (sync && ph1 < ib)                         /* OSC B wrapped: OSC A restarts with it */
            ph0 = (ph1 / ((ib >> 16) | 1u)) * (ia >> 16);
        {
            uint32_t r = noise32(&nz);
            s = mulq15(a, ma) + mulq15(b, mb) + (int32_t)(r >> 24) - 128;   /* the circuit's hiss:
                                                                     * what a self-oscillating filter starts from */
            if (sub)                                  /* EXTRAS 2: SUB and NOISE into the mixer */
                s += x->sub & 1 ? sub : -sub;
            if (nzl)
                s += ((int32_t)r >> 16) * nzl >> 15;
        }
        {
            int32_t y2, y4 = p6_ladder(&c, s >> 1, st, &y2);
            if (xf) {                                 /* (SLOPE changed: from the old output to the new over this
                                                         * block, no click) */
                int32_t a0 = was ? y2 : y4, a1 = two ? y2 : y4;
                xg += xs;
                s = a0 + (((a1 - a0) >> 2) * xg >> 13);
            } else
                s = two ? y2 : y4;
        }
        s = (s * comp) >> 11;                         /* (x2: the level of the other engines) */
        if (l2amp < 32767)                            /* LFO B > AMP */
            s = mulq15(s, l2amp);
        if (hg) {                                     /* EXTRAS 2: HPF, two one-pole high-passes (zero-delay form) */
            int32_t u = shl(mulq15((s - x->h1) >> 1, hg), 1), l = u + x->h1;   /* (>> 1: no overflow) */
            x->h1 = l + u;
            s -= l;
            u = shl(mulq15((s - x->h2) >> 1, hg), 1), l = u + x->h2;
            x->h2 = l + u;
            s -= l;
        }
        x->dc += (shl(s, 8) - x->dc) >> 10;           /* the output's coupling capacitor (~7 Hz, Felucca's: Guru-600 has
                                                         * none): a synced or POLY-MODed saw's DC, up to 2/3 of a voice */
        s -= x->dc >> 8;
        s = soft_knee(s, 16000);
        x->dc2 += (shl(s, 8) - x->dc2) >> 10;         /* (and the knee's own, a lopsided wave's, as DCO's dcv) */
        s -= x->dc2 >> 8;
        out[i] += (voice_amp(s, m, i) * gq) >> 12;    /* (x 1.5 at GAIN 0 dB: the level of DCO's sounds; Guru-600's x 4
                                                         * is 8.5 dB louder) */
    }
    x->sub = (x->sub & 1) | (int32_t)(two << 1);      /* (the slope this block ended on) */
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->s[3] = nz;
    v->s[0] = st[0];
    v->s[1] = st[1];
    v->s[6] = st[2];
    v->s[7] = st[3];
}

/* the rest of a factory program, what preset_t has no room for (Guru-600's p600_bank.h, p600/make_bank.py) */
typedef struct {
    uint8_t fenv[4], pw[2], fine, sync, pm[3], kbd, lfo[2];
    int8_t lfod[3];
    uint8_t glide, unison, lfoamp, vel, detune, wheel;
    uint8_t gain;                /* GAIN (P6_GAIN_0DB: none) */
} p600_ext_t;
#include "p600_presets.h"        /* P600_PRESETS, P600_PX (tools/p600_presets.py) */
_Static_assert(NELEM(P600_PRESETS) == NELEM(P600_PX), "P600: a P600_PX per preset");

static const engine_t ENG_P600 = {
    .name = "P600",
    .page_title = {"OSC", "FILTER"},
    .edit = {
        {"A WAV", F_ENUM, 0, 7, 1, N_P6_WAVE, 0},
        {"A FRQ", F_INT, 0, 63, 24, 0, "st"},
        {"B WAV", F_ENUM, 0, 7, 1, N_P6_WAVE, 0},
        {"B FRQ", F_INT, 0, 63, 24, 0, "st"},
        {"CUT", F_CUTOFF, 0, 127, 90, 0, 0},
        {"RES", F_PCT, 0, 127, 0, 0, 0},
        {"MIX", F_PCT, 0, 127, 64, 0, 0},
        {"FENV", F_PCT, 0, 127, 40, 0, 0},
    },
    .presets = P600_PRESETS,
    .npresets = NELEM(P600_PRESETS),
    .note_on = p600_note_on,
    .render = p600_render,
    .knob = {P_E0 + P6_CUT, P_E0 + P6_RES, P_E0 + P6_FENV, P_E0 + P6_MIX},
    .poly = 8,                   /* (Guru-600 1.4.0: eight voices, two more than the original's six; POLY 6 the six) */
    .mem = sizeof(p6mem_t),      /* (EXTRAS 2's state, LFO B's) */
    .block = p600_block,
    .keep = 0xD3,                /* the ladder (s[0] s[1] s[6] s[7]) and the filter envelope's level (s[4]) */
};

/* a P600 factory preset's panel beyond preset_t, its LFO, matrix slots, glide and unison (apply_preset_to, after the
 * rest, which set every borrowed id to p600_desc's default: EXTRAS 2, LFO B, PM D2, SLOPE, SHAPE off). The matrix
 * numbers are mod.c's (included after this file; mod.c checks them): slot 3 VEL -> CUT, the program's velocity amount;
 * slot 4 the mod wheel -> the LFO's depth, the share of the LFO the wheel opens (the original's INITIAL AMOUNT + MOD) */
#define P6_MS_VEL 3
#define P6_MS_MODW 6
#define P6_MD_CUT 2
#define P6_MD_DEPTH 20
static void p600_track_loaded(track_t *t, uint32_t pi)
{
    const p600_ext_t *x;
    if (t->eng_req % NENGINES != ENGI_P600)
        return;
    x = &P600_PX[pi % NELEM(P600_PX)];
    t->p[P6_FATK] = x->fenv[0];
    t->p[P6_FDEC] = x->fenv[1];
    t->p[P6_FSUS] = x->fenv[2];
    t->p[P6_FREL] = x->fenv[3];
    t->p[P6_APW] = x->pw[0];
    t->p[P6_BPW] = x->pw[1];
    t->p[P6_BFIN] = x->fine;
    t->p[P6_SYNC] = x->sync;
    t->p[P6_PMENV] = x->pm[0];
    t->p[P6_PMB] = x->pm[1];
    t->p[P6_PMDST] = x->pm[2];
    t->p[P6_KBD] = x->kbd;
    t->p[P_LRATE] = x->lfo[0];
    t->p[P_LWAVE] = x->lfo[1];
    t->p[P_LD_PIT] = x->lfod[0];
    t->p[P_LD_SHP] = x->lfod[1];
    t->p[P_LD_FLT] = x->lfod[2];
    t->p[P_LD_AMP] = x->lfoamp;                       /* (GliGli's VCA target; the original has none) */
    t->p[P_M3SRC] = P6_MS_VEL;
    t->p[P_M3DST] = P6_MD_CUT;
    t->p[P_M3AMT] = x->vel;
    t->p[P_M4SRC] = P6_MS_MODW;
    t->p[P_M4DST] = P6_MD_DEPTH;
    t->p[P_M4AMT] = (int16_t)x->wheel;
    t->p[P_GLIDE] = x->glide;
    if (x->unison) {
        t->p[P_VOICE] = V_UNISON;
        t->p[P_DETUNE] = x->detune;                   /* the original stacks its voices, only their drift apart (12) */
    }
    t->p[P_ED_FLT] = 0;                               /* the filter has its own envelope */
    t->p[P6_GAIN] = x->gain;
}
