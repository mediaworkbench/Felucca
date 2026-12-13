/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Andrew GG: the voice, S1Vave (github.com/AndrewGG88/S1Vave at e837018), itself on OberVave by zvenson
 * (GPL-3.0-only); part of Felucca: free software under the GNU General Public License, version 3 only (see LICENSE) */
/* S1VAV: S1Vave's voice, an SH-101's architecture with two wave tricks of its own (s1v_dsp.c has the blocks and what
 * differs); this file is the Felucca engine around it. S1Vave's envelopes, LFO, arpeggiator, sequencer and effects are
 * not here: the track has its own.
 *
 * EDIT 1 (OSC): the levels of PLS, SAW, SUB, NOIS. EDIT 2 (PW VCF): PW (50 .. 5 %), CUT, RES (it self-oscillates at the
 *   top), KEY (127: the cutoff follows the keys 1:1, around middle C). The track's ENV / LFO -> SHP move PW (PWM) and ENV
 *   / LFO -> FLT the cutoff, both twice as far as on other engines (as DCO's filter: 63 sweeps the whole range).
 * OSC 2: SUBT (-2A two octaves down at 25 %, -2 the same square, -1 one octave down), RNGE (64' .. 2'), NTYP (the noise).
 * DRAW: a wave of 16 steps in the pulse's place (PLS its level, PW nothing), read MULT times a cycle.
 * CHOP: each cycle of PLS, SAW and SUB cut into 16 slices, COMB times over; the slices off in a source's mask play at
 *   OVTN: 0 as they are, 64 silent, 127 inverted. Above ~1 kHz it fades out (as S1Vave has it).
 * Sixteen steps, three masks and six more values: kept in ids that no other engine of a track reads (S1V_* below: DIGITAL's
 *   operators, DRUM's lane levels, DCO's RANGE, ANALOG's filter TYPE), as DCO's VCA ENV is, so every store has them already
 *   (projects, user presets, undo, backups). s1v_desc gives them their names, ranges and defaults on an S1VAV track
 *   (params.c); only MULT, OVTN and COMB record as motion (s1v_static, motion.c).
 * Voice state: ph[0] the phase of PLS, DRAW and SAW (the host keeps it on a retrigger and spreads it for UNISON), ph[1]
 *   the cycles counted, so the sub stays locked to it; s[0..3] the filter's two stages, s[4..6] the oscillators' last
 *   samples, s[7] the white noise's one-pole (.keep; s[2], s[3]: note_on leaves a sounding voice's alone). The pink
 *   noise's poles and the DC's two values are in the part's engine memory. The noise: one xorshift per part (s1v_nz).
 * DC: a drawn wave or a chopped one has a mean, which would thump with every note (S1Vave lets it): taken off before the
 *   filter (the wave's own as it is read, a chopped source's as the note starts: s1v_dc), and a slow high-pass after it.
 * Four voices a part (.poly), as DCO: about its cost, more with CHOP. */
#include "s1v_dsp.c"

#define S1V_POLY 4
#define S1V_KNEE 16000           /* as DCO_KNEE: the voice at 3/8, added << 1; what passes it goes softly into 2 x VOICE_FS */

/* the ids the engine borrows (above) */
#define P_S1V_WAVE P_FM1_ATK     /* .. P_FM4_ATK: the 16 steps, 0..127, 64 the middle */
#define P_S1V_DRAW P_FM4_DEC     /* OFF STEP SLOP */
#define P_S1V_MULT P_FM4_SUS     /* 1..32 */
#define P_S1V_OVTN P_FM4_REL
#define P_S1V_COMB P_FM4_LEVEL   /* 1..32 */
#define P_S1V_MASK P_LN0         /* .. P_LN6: 48 bits, 7 a value: PLS, SAW, SUB, 16 each, bit k step k + 1 (1 = plays) */
#define P_S1V_SUBT P_LN7
#define P_S1V_RNGE P_DRNG
#define P_S1V_NTYP P_FTYPE
_Static_assert(P_FM4_ATK == P_FM1_ATK + 15 && P_LN7 == P_LN0 + 7, "S1VAV: the wave's 16 ids and the masks' 7 in a row");

typedef struct {                        /* a part's engine memory */
    s1v_vs_t v[NVOICE];
    int32_t w[16];                      /* DRAW's wave, its mean off, Q15 */
    uint32_t mask[3];
} s1v_part_t;
ENG_MEM_FITS("S1VAV", sizeof(s1v_part_t));
#define S1V(t) ((s1v_part_t *)ENG_MEM((uint32_t)((t) - trk) % NPART))

#if FELUCCA_CPU2
_Static_assert(NTRK == 4, "s1v_nz: a seed per part");
static int32_t s1v_nz[NTRK] = {0x5BD1E995, 0x5BD1E995, 0x5BD1E995, 0x5BD1E995};
#define S1V_NZ(t) s1v_nz[C1_PI(t)]
#else
static int32_t s1v_nz = 0x5BD1E995;
#define S1V_NZ(t) s1v_nz
#endif

static const char *const N_S1V_SUBT[] = {"-2A", "-2", "-1"};
static const char *const N_S1V_RNGE[] = {"64", "32", "16", "8", "4", "2"};
static const char *const N_S1V_NTYP[] = {"PINK", "WHT"};
static const char *const N_S1V_DRAW[] = {"OFF", "STEP", "SLOP"};

/* the borrowed ids on an S1VAV track (params.c track_desc, param_desc_of); 0: an id it leaves as it is. The defaults are
 * a plain sound: DRAW OFF (a triangle drawn), OVTN 0 (no CHOP; the odd slices in the masks, so OVTN has an edge to it) */
static const param_desc_t S1V_D_WAVE[16] = {
#define SW(l, d) {l, F_INT, 0, 127, d, 0, 0}
    SW("W1", 14), SW("W2", 26), SW("W3", 39), SW("W4", 52), SW("W5", 64), SW("W6", 76), SW("W7", 89), SW("W8", 102),
    SW("W9", 114), SW("W10", 102), SW("W11", 89), SW("W12", 76), SW("W13", 64), SW("W14", 52), SW("W15", 39), SW("W16", 26),
#undef SW
};
static const param_desc_t S1V_D_MOD[4] = {
    {"DRAW", F_ENUM, 0, 2, 0, N_S1V_DRAW, 0},
    {"MULT", F_INT, 1, 32, 1, 0, 0},
    {"OVTN", F_INT, 0, 127, 0, 0, 0},
    {"COMB", F_INT, 1, 32, 1, 0, 0},
};
static const param_desc_t S1V_D_MASK[2] = {{"MASK", F_INT, 0, 127, 0x55, 0, 0}, {"MASK", F_INT, 0, 127, 0x2A, 0, 0}};
static const param_desc_t S1V_D_SUBT = {"SUBT", F_ENUM, 0, 2, 2, N_S1V_SUBT, 0};
static const param_desc_t S1V_D_RNGE = {"RNGE", F_ENUM, 0, 5, 3, N_S1V_RNGE, "FT"};
static const param_desc_t S1V_D_NTYP = {"NTYP", F_ENUM, 0, 1, 0, N_S1V_NTYP, 0};
static const param_desc_t *s1v_desc(uint32_t id)
{
    if (id >= P_S1V_WAVE && id < P_S1V_WAVE + 16u)
        return &S1V_D_WAVE[id - P_S1V_WAVE];
    if (id >= P_S1V_DRAW && id <= P_S1V_COMB)
        return &S1V_D_MOD[id - P_S1V_DRAW];
    if (id >= P_S1V_MASK && id < P_S1V_MASK + 7u)
        return &S1V_D_MASK[(id - P_S1V_MASK) & 1u];
    return id == P_S1V_SUBT ? &S1V_D_SUBT : id == P_S1V_RNGE ? &S1V_D_RNGE : id == P_S1V_NTYP ? &S1V_D_NTYP : 0;
}
/* a borrowed id that is a setting, not a movement: no motion (motion.c), not in the EVENTS list */
static int s1v_static(uint32_t id)
{
    return s1v_desc(id) && id != P_S1V_MULT && id != P_S1V_OVTN && id != P_S1V_COMB;
}

/* source src's (0 PLS, 1 SAW, 2 SUB) mask in a track's values, and back */
static uint32_t s1v_mask(const int16_t *p, uint32_t src)
{
    uint32_t k, b = src * 16u, m = 0;
    for (k = 0; k < 16u; k++, b++)
        m |= (((uint32_t)p[P_S1V_MASK + b / 7u] >> (b % 7u)) & 1u) << k;
    return m;
}
static void s1v_mask_put(int16_t *p, uint32_t src, uint32_t m)
{
    uint32_t k, b = src * 16u;
    for (k = 0; k < 16u; k++, b++) {
        int16_t *q = &p[P_S1V_MASK + b / 7u];
        *q = (int16_t)((*q & ~(1 << (b % 7u))) | (int32_t)((m >> k) & 1u) << (b % 7u));
    }
}

/* the part's wave and masks from its values (once a block; a note's start too, which comes before its first block) */
static void s1v_block(track_t *t)
{
    s1v_part_t *q = S1V(t);
    uint32_t i;
    int32_t m = 0;
    for (i = 0; i < 16u; i++)
        m += q->w[i] = (clamp(t->p[P_S1V_WAVE + i], 0, 127) - 64) * 512;
    for (i = 0, m >>= 4; i < 16u; i++)
        q->w[i] -= m;
    for (i = 0; i < 3u; i++)
        q->mask[i] = s1v_mask(t->p, i);
}

/* PW 0..127 with the track's shape modulation (x 2) -> the pulse's width: 50 % .. 5 % (95 % the other way) */
static uint32_t s1v_pw(const int16_t *p, int32_t shape)
{
    int32_t w = clamp((p[P_E4] << 8) + (shape - (64 << 8)) * 2, -(127 << 8), 127 << 8);
    return 0x80000000u - (uint32_t)(w * 59392);
}

/* the mean of the chopped pulse (or drawn wave) and saw over a cycle, as they go into the filter: 64 points. The sub's is
 * 0: it has every phase of its own at each of the saw's */
static int32_t s1v_dc(const track_t *t, const s1v_part_t *q)
{
    const int16_t *p = t->p;
    uint32_t i, pw = s1v_pw(p, 64 << 8), comb = (uint32_t)clamp(p[P_S1V_COMB], 1, 32);
    uint32_t mode = (uint32_t)clamp(p[P_S1V_DRAW], 0, 2), mult = (uint32_t)clamp(p[P_S1V_MULT], 1, 32);
    int32_t g = s1v_chop_gain(clamp(p[P_S1V_OVTN], 0, 127)), lv = s1v_chop_level(g), a = 0;
    if (g == 32767 || (q->mask[0] & q->mask[1]) == 0xFFFFu)
        return 0;
    for (i = 0; i < 64u; i++) {
        uint32_t ph = (i << 26) + (1u << 25);
        int32_t x = mode ? s1v_draw(q->w, ph, mult, mode) : (int32_t)(ph >> 16) - (int32_t)((ph + pw) >> 16);
        a += (s1v_chop(x, ph, q->mask[0], comb, g, lv) * p[P_E0]) >> 7;
        a += (s1v_chop((int32_t)(ph >> 16) - 32768, ph, q->mask[1], comb, g, lv) * p[P_E1]) >> 7;
    }
    return a >> 6;
}

static void s1v_note_on(track_t *t, voice_t *v)
{
    if (!v->env && !v->env_out) {                       /* a fresh voice (not a retrigger): from rest */
        static const s1v_vs_t Z;
        s1v_part_t *q = S1V(t);
        uint32_t i;
        s1v_block(t);
        v->ph[0] = v->ph[1] = v->ph[2] = 0;
        for (i = 0; i < 8u; i++)
            v->s[i] = 0;
        q->v[(uint32_t)(v - t->v) % NVOICE] = Z;
        q->v[(uint32_t)(v - t->v) % NVOICE].dc = s1v_dc(t, q);
        if (t->p[P_E6] >= 110)                          /* its filter starts ringing (a sound of the resonance alone) */
            v->s[0] = 2000;
    }
}

static void s1v_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    static const int8_t CARD[NVOICE] = {0, 9, -9, 5, -5, 7, -7, 3};   /* each voice a few cents off (1/4096), the first true */
    const int16_t *p = t->p;
    s1v_part_t *q = S1V(t);
    uint32_t vi = (uint32_t)(v - t->v) % NVOICE, i, inc = m->inc, d, ph = v->ph[0], cyc = v->ph[1], rg, pw, so, sinc, sd, spw;
    uint32_t mode = (uint32_t)clamp(p[P_S1V_DRAW], 0, 2), mult = (uint32_t)clamp(p[P_S1V_MULT], 1, 32);
    uint32_t comb = (uint32_t)clamp(p[P_S1V_COMB], 1, 32), m0 = q->mask[0], m1 = q->mask[1], m2 = q->mask[2], white;
    int32_t lp = p[P_E0], ls = p[P_E1], lb = (p[P_E2] * 7) >> 2, ln = p[P_E3] * 6;
    int32_t pp = v->s[4], ps = v->s[5], pb = v->s[6], nlp = v->s[7], nst = S1V_NZ(t);
    int32_t f0 = v->s[0], f1 = v->s[1], f2 = v->s[2], f3 = v->s[3], g = 32767, lv, cut, dc;
    s1v_vs_t *x = &q->v[vi], s = *x;
    tsvf_t c1, c2;

    inc += (uint32_t)((int32_t)(inc >> 12) * CARD[vi]);
    rg = (uint32_t)clamp(p[P_S1V_RNGE], 0, 5);          /* RNGE: 8' as played, 64' three octaves down, 2' two up */
    if (rg <= 3u)
        inc >>= 3u - rg;
    else
        inc = inc >= 0x80000000u >> (rg - 3u) ? 0x7FFFFFFFu : inc << (rg - 3u);
    d = inc >> 15;
    pw = s1v_pw(p, m->shape);
    rg = (uint32_t)clamp(p[P_S1V_SUBT], 0, 2);
    so = rg == 2u ? 1u : 2u;                            /* the sub: octaves down, width */
    spw = rg ? 0x80000000u : 0x40000000u;
    sinc = inc >> so;
    sd = sinc >> 15;
    white = p[P_S1V_NTYP] > 0;

    /* CHOP: off with nothing cut; from 0.9 to 1.1 kHz it fades to the plain sources */
    if ((m0 & m1 & m2) != 0xFFFFu && inc < 107130000u) {
        g = s1v_chop_gain(clamp(p[P_S1V_OVTN], 0, 127));
        if (inc > 87652000u)
            g += mulq15((32767 - g) >> 1, (int32_t)((((inc - 87652000u) >> 8) * 32767u) / 76086u)) * 2;
    }
    lv = s1v_chop_level(g);
    dc = g == 32767 ? 0 : s.dc;

    /* CUT, the track's ENV / LFO -> FLT (x 2), KEY: a semitone is 1.168 of CUT's steps (SVF_G) */
    cut = (clamp(p[P_E5], 0, 127) << 8) + m->cutoff * 2 + (((v->pitch_cur - 60 * 16) * clamp(p[P_E7], 0, 127) * 151) >> 10);
    tsvf_coef_k(&c1, cut, 8192 - clamp(p[P_E6], 0, 127) * 8400 / 127);
    tsvf_coef_k(&c2, cut, 8192);

    for (i = 0; i < n; i++) {
        int32_t a = 0, y;
        ph += inc;
        if (ph < inc)
            cyc++;
        if (lp) {
            y = mode ? s1v_draw(q->w, ph, mult, mode) : s1v_pulse(&pp, ph, inc, d, pw);
            if (g != 32767)
                y = s1v_chop(y, ph, m0, comb, g, lv);
            a = y * lp;
        }
        if (ls) {
            y = s1v_saw(&ps, ph, inc, d);
            if (g != 32767)
                y = s1v_chop(y, ph, m1, comb, g, lv);
            a += y * ls;
        }
        if (lb) {
            y = s1v_pulse(&pb, (ph >> so) | (cyc << (32u - so)), sinc, sd, spw);
            if (g != 32767)
                y = s1v_chop(y, ph, m2, comb, g, lv);
            a += y * lb;
        }
        if (ln) {
            y = (int32_t)(noise32(&nst) >> 16) - 32768;
            if (white) {
                nlp += (y - nlp) >> 1;
                y = (nlp * 180) >> 8;
            } else
                y = s1v_pink(&s, y);
            a += y * ln;
        }
        a = clamp((a >> 7) - dc, -65535, 65535);
        y = s1v_lp(&c1, a, &f0, &f1);
        y = s1v_lp(&c2, y, &f2, &f3);
        s.hp += ((y << 8) - s.hp) >> 11;                /* 3.4 Hz */
        y -= s.hp >> 8;
        out[i] += voice_amp(soft_knee((y * 3) >> 3, S1V_KNEE), m, i) << 1;
    }
    v->ph[0] = ph;
    v->ph[1] = cyc;
    v->s[0] = f0; v->s[1] = f1; v->s[2] = f2; v->s[3] = f3;
    v->s[4] = pp; v->s[5] = ps; v->s[6] = pb; v->s[7] = nlp;
    *x = s;
    S1V_NZ(t) = nst;
}

#include "s1v_presets.h"         /* S1V_PRESETS, S1V_PX (tools/s1vave_presets.py) */
_Static_assert(NELEM(S1V_PX) == NELEM(S1V_PRESETS), "S1V_PX: a row per preset");
_Static_assert(NELEM(S1V_PRESETS) <= 128u, "S1VAV's favourites: half a row (favorites.c)");

static const engine_t ENG_S1V = {
    .name = "S1VAV",
    .page_title = {"OSC", "PW VCF"},
    .edit = {
        {"PLS", F_PCT, 0, 127, 127, 0, 0},          /* (CLEAN INIT: a square, so PW and DRAW do something at once) */
        {"SAW", F_PCT, 0, 127, 0, 0, 0},
        {"SUB", F_PCT, 0, 127, 0, 0, 0},
        {"NOIS", F_PCT, 0, 127, 0, 0, 0},
        {"PW", F_PCT, 0, 127, 0, 0, 0},
        {"CUT", F_PCT, 0, 127, 100, 0, 0},
        {"RES", F_PCT, 0, 127, 0, 0, 0},
        {"KEY", F_PCT, 0, 127, 64, 0, 0},
    },
    .presets = S1V_PRESETS,
    .npresets = NELEM(S1V_PRESETS),
    .note_on = s1v_note_on,
    .render = s1v_render,
    .block = s1v_block,
    .knob = {P_E5, P_E6, P_ATK, P_REL},
    .poly = S1V_POLY,
    .keep = 0xF3,
    .mem = sizeof(s1v_part_t),
};

/* an S1VAV factory preset's LFO, LFO -> .., ENV -> SHP, voice mode and borrowed ids (apply_preset_to, after the rest) */
static void s1v_track_loaded(track_t *t, uint32_t pi)
{
    const s1v_px_t *x;
    uint32_t i;
    if (t->eng_req % NENGINES != ENGI_S1V)
        return;
    x = &S1V_PX[pi % NELEM(S1V_PX)];
    t->p[P_LRATE] = x->lfo[0];
    t->p[P_LWAVE] = x->lfo[1];
    t->p[P_LD_PIT] = x->lfo[2];
    t->p[P_LD_FLT] = x->lfo[3];
    t->p[P_LD_SHP] = x->lfo[4];
    t->p[P_ED_SHP] = x->lfo[5];
    if (x->uni)
        t->p[P_VOICE] = V_UNISON;
    t->p[P_S1V_SUBT] = x->subt;
    t->p[P_S1V_RNGE] = x->rnge;
    t->p[P_S1V_NTYP] = x->ntyp;
    t->p[P_S1V_DRAW] = x->draw;
    t->p[P_S1V_MULT] = x->mult;
    t->p[P_S1V_OVTN] = x->ovtn;
    t->p[P_S1V_COMB] = x->comb;
    for (i = 0; i < 16u; i++)
        t->p[P_S1V_WAVE + i] = x->wave ? x->wave[i] : S1V_D_WAVE[i].def;
    for (i = 0; i < 3u; i++)
        s1v_mask_put(t->p, i, x->mask[i]);
}
