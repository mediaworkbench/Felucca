/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Andrew GG: S1Vave (github.com/AndrewGG88/S1Vave at e837018: firmware/src/obv_dsp.h, obv_engine.h),
 * itself on OberVave by zvenson (GPL-3.0-only)
 * Adapted for Felucca, 2026; free software under the GNU General Public License, version 3 only (see LICENSE)
 *
 * The S1VAV engine's building blocks (eng_s1v.c), integer only:
 *   edges  a naive saw and pulse, each jump corrected one sample late (polyBLEP as an event: H/2 t^2 to the sample
 *          before it, H/2 (1-t)^2 off the one after)
 *   DRAW   a 16-step wave read MULT times a cycle: STEP with its edges softened over 1/8 of a step, SLOP with a
 *          smoothstep between the steps
 *   CHOP   the cycle cut into 16 slices COMB times over; a slice whose bit is off plays at the OVTN gain
 *   NOISE  white through a one-pole, or pink (three poles, then two low-passes)
 *   VCF    two state-variable low-passes in series (dsp.c tsvf_coef_k), the first resonant, its band-pass state through
 *          a soft saturation: it self-oscillates at the top of RES and stays bounded
 * Differences from S1Vave: the phases are whole cycles x MULT / COMB (both whole numbers there too), so a 32-bit product
 * that wraps does for its 64-bit one; the other 64-bit products as mulq16 or a bit less resolution; the pink poles
 * rounded (its truncation is a DC); the filter's second state clamped as in dsp.c tsvf_lp; blocks of 32 samples, not
 * 16; a chopped source's level comes up to 1 as OVTN goes to 0 and as CHOP fades out up the keyboard (S1Vave: 0.65 all the
 * way, then a step of 3.7 dB); CUT on Felucca's scale (SVF_G: 30 Hz .. 16 kHz), not in semitones (tools/s1vave_presets.py converts). */

enum { S1V_DRAW_OFF, S1V_DRAW_STEP, S1V_DRAW_SLOP };

/* a jump of h at t (0..32767: 0..1 sample) before the current sample */
static inline __attribute__((always_inline)) void s1v_event(int32_t *prev, int32_t *cur, int32_t h, uint32_t tq)
{
    int32_t t = tq > 32767u ? 32767 : (int32_t)tq, u = 32767 - t, h16 = h >> 4;
    *prev += (h16 * ((t * t) >> 15)) >> 12;
    *cur -= (h16 * ((u * u) >> 15)) >> 12;
}

/* one sample of a saw (-32768 .. 32767) at phase ph, which has just moved by inc (d = inc >> 15); *prev the sample before,
 * still open to a correction: it comes out */
static inline __attribute__((always_inline)) int32_t s1v_saw(int32_t *prev, uint32_t ph, uint32_t inc, uint32_t d)
{
    int32_t out = *prev, cur = (int32_t)(ph >> 16) - 32768;
    if (ph < inc && d)
        s1v_event(&out, &cur, -65536, ph / d);
    *prev = cur;
    return out;
}

/* .. of a pulse of mean 0, 65536 from edge to edge, pw wide (saw(ph) - saw(ph + pw)) */
static inline __attribute__((always_inline)) int32_t s1v_pulse(int32_t *prev, uint32_t ph, uint32_t inc, uint32_t d, uint32_t pw)
{
    uint32_t ph2 = ph + pw;
    int32_t out = *prev, cur = (int32_t)(ph >> 16) - (int32_t)(ph2 >> 16);
    if (ph < inc && d)
        s1v_event(&out, &cur, -65536, ph / d);
    if (ph2 < inc && d)
        s1v_event(&out, &cur, 65536, ph2 / d);
    *prev = cur;
    return out;
}

/* the drawn wave (16 values, Q15) at phase ph */
static inline __attribute__((always_inline)) int32_t s1v_draw(const int32_t *w, uint32_t ph, uint32_t mult, uint32_t mode)
{
    uint32_t e = ph * mult, i = e >> 28;
    if (mode == S1V_DRAW_STEP) {
        uint32_t s = (e >> 20) & 255u;
        if (s < 32u) {
            int32_t a = w[(i + 15u) & 15u];
            return a + (((w[i] - a) * (int32_t)(s << 3)) >> 8);
        }
        return w[i];
    } else {
        uint32_t t = (e >> 13) & 0x7FFFu, t2 = (t * t) >> 15;         /* 3 t^2 - 2 t^3, Q15 */
        uint32_t k = (t2 * (98304u - 2u * t)) >> 16;
        return w[i] + mulq16(w[(i + 1u) & 15u] - w[i], k << 1);
    }
}

/* OVTN -> the gain (Q15) of the slices cut: 0 as they are, 64 silent, 127 inverted (S1Vave's 0, 100, 200) */
static inline int32_t s1v_chop_gain(int32_t ov)
{
    int32_t a = ov <= 64 ? ov * 512 : 32768 + (ov - 64) * 32768 / 63;
    a = 32767 - a;
    return a < -32767 ? -32767 : a;
}

/* x through CHOP: its slices where mask has no bit at gain g, the last 1/8 of a slice a ramp to the next one's; then x lv,
 * the level of a chopped source: 0.65 (S1Vave's) with the slices silent or inverted, 1 (Q14) where the cut ends (g full) */
static inline int32_t s1v_chop_level(int32_t g) { return 10647 + ((g > 0 ? g : 0) >> 8) * 5737 / 127; }
static inline __attribute__((always_inline)) int32_t s1v_chop(int32_t x, uint32_t ph, uint32_t mask, uint32_t comb, int32_t g, int32_t lv)
{
    uint32_t e = ph * comb, i = e >> 28, pos = (e >> 20) & 255u;
    int32_t a = (mask >> i) & 1u ? 32767 : g;
    if (pos >= 224u) {
        int32_t b = (mask >> ((i + 1u) & 15u)) & 1u ? 32767 : g;
        a += ((b - a) * (int32_t)((pos - 224u) << 3)) >> 8;
    }
    return ((((x >> 1) * a) >> 14) * lv) >> 14;
}

/* a voice's slow state (the part's engine memory, eng_s1v.c) */
typedef struct {
    int32_t b0, b1, b2, l1, l2;   /* pink */
    int32_t dc;                   /* the oscillators' mean at the note's start, taken off before the filter */
    int32_t hp;                   /* the coupling capacitor after it (Q8): what is left of one */
} s1v_vs_t;

static inline __attribute__((always_inline)) int32_t s1v_pink(s1v_vs_t *p, int32_t w)
{
    int32_t x;
    p->b0 = mulq16(p->b0, 65382u) + ((w * 464) >> 15) + 1;
    p->b1 = mulq16(p->b1, 63110u) + ((w * 1400) >> 15) + 1;
    p->b2 = mulq16(p->b2, 37354u) + ((w * 4400) >> 15) + 1;
    x = p->b0 + p->b1 + p->b2;
    p->l1 += mulq16(x - p->l1, 48000u);
    p->l2 += mulq16(p->l1 - p->l2, 56000u);
    return p->l2;
}

/* one low-pass: tsvf_lp with the band-pass state (*ic1) through the saturation */
static inline __attribute__((always_inline)) int32_t s1v_lp(const tsvf_t *c, int32_t in, int32_t *ic1, int32_t *ic2)
{
    int32_t v3 = in - *ic2;
    int32_t v1 = (c->a1 * *ic1 + c->a2 * v3) >> 13;
    int32_t v2 = *ic2 + ((c->a2 * *ic1 + c->a3 * v3) >> 13);
    int32_t n = 2 * v1 - *ic1;
    *ic1 = (uint32_t)(n + 24576) < 49152u ? n : softclip(n >> 1) * 2;
    *ic2 = clamp(2 * v2 - *ic2, -150000, 150000);
    return v2;
}
