/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Javier (Animatek)
 * Open303's parts: Copyright (c) 2009 Robin Schmidt, MIT (LICENSES/MIT-Open303.txt)
 * Changed for Felucca, 2026-12 (below); as part of Felucca distributed under the GPL, version 3 only (see LICENSE) */
/* The 303 engine's second voice (eng_303.c, WAVE A.SAW / A.SQR; FELUCCA_ATEK303): ATEK303 by Animatek
 * (github.com/animatek/FM1-Animatek at 3eaf19b, atek303/app/dsp/atek_voice.c, its "circuit" sound): Open303's envelopes
 * and cutoff mapping around another oscillator (polyBLEP, the rounded reset, the slewed edges, the coupling's droop),
 * a diode ladder that clips in every cell, accents that add up (two decaying charges), the OTA's and the output's
 * saturation, slides in the pitch domain and a subtle drift.
 *
 * Changed here, for the FM-1's budget (a third of the original's instructions; within ~1 dB of it in
 * every octave up to 6 kHz):
 *  - 2x oversampling, X0X's halfband behind it (x0x/bass303.c decim_hb1); 4x and a 12th-order elliptic there. 1x in the
 *    overload guard's lite mode;
 *  - slide, cutoff and the ladder's coefficients every 4 samples (every sample there), the parameters and the drift
 *    once a block;
 *  - the ladder's tanh is a polynomial (a3_clip: within 0.0012);
 *  - SAW and SQR only (no extra oscillator layer, no fine tuning menu: its defaults, as constants);
 *  - idle after BASS303_IDLE_HOLD samples of silence, as X0X's core.
 * X0X's core (b) stays the front end: its pots, its note's frequency, gate and drive; its fixed filters' coefficients
 * (de-clicker, allpass, highpass, notch) are this voice's too. Included by eng_303.c after x0x/bass303.c; float, under
 * the same rules (build.py float_check). */
#define A3_OTA 0.6f                     /* the OTA BA662A's headroom */
#define A3_SAT 1.4f                     /* the output's: 7 V of the module's 5 V */
#define A3_VOL 0.501187234f             /* -6 dB */
#define A3_DRIVE 2.0f                   /* into the ladder: +6 dB */
#define A3_OSC 0.484f
#define A3_PW 0.44f
#define A3_CAP (33.0f / 18.0f)          /* the ladder's first capacitor against the others */
#define A3_VT 1.2f                      /* the diodes' knee */
#define A3_KMAX 40.0f
#define A3_DRIFT_CUT 0.015f             /* the drift, "subtle": the cutoff's, the DAC's error a note, the pitch's (cents) */
#define A3_DRIFT_DAC 1.5f
#define A3_DRIFT_CENTS 1.5f
#define A3_DRIFT_TAU 25.0f              /* (s) */
#define A3_STEP 0.55f                   /* an accent's charge; its two decays: 100 ms, 450 ms */
#define A3_DEPTH 0.8f
#define A3_TAU_LO 86.8588964f           /* DCY: 200 ms .. 2.5 s to a tenth, as a time constant (/ ln 10, ms); accented: */
#define A3_TAU_OCT 3.64385619f          /* .. the shortest; log2(2500 / 200) */

typedef struct {                        /* the coefficients of a rate (2x, lite's 1x) */
    float lp_saw, lp_sq, hp_saw, hp_sq;
} a303_rate_t;
typedef struct {                        /* the signal's state: floats only (a303_clear, a303_flush) */
    float ph, lp, hpy, hpx;             /* the oscillator: phase, the rounded edge, the droop */
    float h1x, h1y;                     /* the highpass before the ladder */
    float y1, y2, y3, y4, fbh, fbx;     /* the ladder, its feedback's highpass */
    float apx, apy, h2x, h2y;           /* allpass, highpass, notch, de-clicker */
    float nx1, nx2, ny1, ny2;
    float dx1, dx2, dy1, dy2;
    bass303_ap_t hb[6];
    float main, rc2, amp;               /* the filter's envelope, the accent's RC, the amplitude */
} a303_sig_t;
typedef struct {
    a303_sig_t s;
    a303_rate_t rate[2];                /* [0] 2x, [1] lite */
    float main_c, acc;                  /* the sounding note's decay, its accent (0: none) */
    float rc2_c, ampd_c, ampr_c, reln_c, rela_c;   /* ampr_c: the release of the note (reln_c, rela_c accented) */
    float slew_c, slew, lf;             /* the slide, on ln Hz (a step of 4 samples), its target */
    float fast, slow, fast_c, slow_c;   /* the accents' charges, a block's decay */
    float dr_pit, dr_cut, dr_e;         /* the drift */
    float cut, scaler, offset, wheel, res;   /* this block's (a303_begin) */
    uint32_t rng;
    int32_t quiet;
    uint8_t trig, idle;
} a303_t;

static void a303_clear(a303_t *a)
{
    float *p = (float *)&a->s;
    uint32_t i;
    for (i = 0; i < sizeof a->s / sizeof *p; i++)
        p[i] = 0.0f;
}
static void a303_flush(a303_t *a)       /* decaying states to 0 before they get denormal, once a block (as X0X) */
{
    float *p = (float *)&a->s;
    uint32_t i;
    for (i = 0; i < sizeof a->s / sizeof *p; i++)
        p[i] = fm_flush(p[i]);
}

static float a3_coeff(float ms) { return fm_expf(-1.0f / (0.001f * ms * BASS303_SR)); }

/* the slide's time constant: ATEK303's 120 ms at the track's GLIDE 0, else twice GLIDE's 2 .. 360 ms (as X0X's 60 ms,
 * GLIDE 21, is its stock slide) */
static void a303_slide(a303_t *a, int32_t glide)
{
    a->slew_c = fm_expf(-(float)BASS303_CTRL /
                        (0.001f * (glide > 0 ? 4.0f + (float)glide * (716.0f / 127.0f) : 120.0f) * BASS303_SR));
}

static void a303_init(a303_t *a)
{
    uint8_t *p = (uint8_t *)a;
    uint32_t i;
    for (i = 0; i < sizeof *a; i++)
        p[i] = 0;
    for (i = 0; i < 2u; i++) {
        float t = FM_TWO_PI / (i ? BASS303_SR : 2.0f * BASS303_SR);
        a->rate[i].lp_saw = 1.0f - fm_expf(-t * 7957.74715f);    /* the reset's corner: 20 us */
        a->rate[i].lp_sq = 1.0f - fm_expf(-t * (i ? 0.45f * BASS303_SR : 31830.9886f));   /* the edges': 5 us */
        a->rate[i].hp_saw = fm_expf(-t * 15.0f);                 /* the droops, Hz */
        a->rate[i].hp_sq = fm_expf(-t * 60.0f);
    }
    a->rc2_c = a3_coeff(15.0f);
    a->ampd_c = a3_coeff(1230.0f);
    a->reln_c = a->ampr_c = a3_coeff(1.0f);
    a->rela_c = a3_coeff(50.0f);
    a->main_c = a3_coeff(A3_TAU_LO);
    a->fast_c = fm_expf(-(float)CTL / (0.10f * BASS303_SR));
    a->slow_c = fm_expf(-(float)CTL / (0.45f * BASS303_SR));
    a->dr_e = 0.25f * fm_sqrtf((float)CTL / BASS303_SR);
    a->rng = 0x9E3779B9u;
    a->idle = 1;
    a303_slide(a, 0);
}

/* a note (after bass303_note_on: b has its pots and its frequency): trig, or a slide to it */
static void a303_note(a303_t *a, const bass303_t *b, uint32_t acc, uint32_t trig)
{
    a->acc = 0.0f;
    a->ampr_c = a->reln_c;
    if (acc) {
        a->acc = fm_minf(1.0f, b->accent * (1.0f + A3_DEPTH * 0.5f * (a->fast + a->slow)));
        a->fast = fm_minf(1.0f, a->fast + A3_STEP);
        a->slow = fm_minf(1.0f, a->slow + A3_STEP);
        a->ampr_c = a->rela_c;
    }
    a->main_c = a3_coeff(acc ? A3_TAU_LO : A3_TAU_LO * fm_exp2f((float)b->pot[BASS303_DECAY] * (A3_TAU_OCT / 127.0f)));
    if (trig) {
        a->s.main = 1.0f / a->main_c;                  /* (the next sample is 1) */
        a->trig = 1;
    }
    a->idle = 0;
    a->quiet = 0;
}

static float a3_gauss(a303_t *a)        /* three uniforms: variance 1 */
{
    float s = -3.0f;
    uint32_t i, x = a->rng;
    for (i = 0; i < 3u; i++) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        s += (float)(x >> 8) * (2.0f / 16777216.0f);
    }
    a->rng = x;
    return s;
}
static float a3_dac(uint32_t note)      /* the DAC's error, -1 .. 1: fixed, a note's own */
{
    uint32_t h = note * 2654435761u;
    h ^= h >> 13;
    h *= 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFu) * (1.0f / 32768.0f) - 1.0f;
}

/* once a block, after the notes and pots: the accents' charges, the drift, the envelope's mapping, the slide's target */
static void a303_begin(a303_t *a, const bass303_t *b, uint32_t note)
{
    float e, c, lo, hi;
    a->fast = fm_flush(a->fast * a->fast_c);
    a->slow = fm_flush(a->slow * a->slow_c);
    if (a->idle)
        return;
    c = 1.0f - (float)CTL / (BASS303_SR * A3_DRIFT_TAU);
    a->dr_pit = fm_clampf(a->dr_pit * c + a3_gauss(a) * a->dr_e, -3.0f, 3.0f);
    a->dr_cut = fm_clampf(a->dr_cut * c + a3_gauss(a) * a->dr_e, -3.0f, 3.0f);
    a->wheel = fm_exp2f((a3_dac(note) * A3_DRIFT_DAC + a->dr_pit * A3_DRIFT_CENTS) * (1.0f / 1200.0f));
    a->cut = b->cutoff * (1.0f + a->dr_cut * A3_DRIFT_CUT);
    a->res = (float)b->pot[BASS303_RESO] * (1.0f / 127.0f);
    e = (float)b->pot[BASS303_ENVMOD] * (1.0f / 127.0f);
    e = e * e * e;                                     /* the log pot */
    c = fm_log2f(a->cut * (1.0f / 313.8152786f)) * (1.0f / 2.931683907f);   /* (as X0X's calc_envmod) */
    lo = 3.773996325f * e + 0.736965594f;
    hi = 4.194548788f * e + 0.864344901f;
    a->scaler = (1.0f - c) * lo + c * hi;
    a->offset = 0.048292931f * c + 0.294391201f;
    a->lf = fm_logf(b->osc_freq);
    if (a->trig)
        a->slew = a->lf;
}

static inline float a3_clip(float x)    /* A3_VT tanh(x / A3_VT) */
{
    float z;
    x *= 1.0f / A3_VT;
    x = x > 2.5f ? 2.5f : x < -2.5f ? -2.5f : x;
    z = x * x;
    return A3_VT * x * (1.0f + z * (-0.320250866f + z * (0.100513531f + z * (-0.0211797529f +
           z * (0.00245985491f - z * 0.000116719027f)))));
}

/* n samples (a multiple of BASS303_CTRL) into out, before the drive */
static __attribute__((noinline)) void a303_render(a303_t *a, const bass303_t *b, float *out, uint32_t n)
{
    const uint32_t lite = b->lite != 0, nos = lite ? 1u : 2u, square = b->wave != 0;
    const a303_rate_t *r = &a->rate[lite];
    const float fs = lite ? BASS303_SR : 2.0f * BASS303_SR;
    const float lpc = square ? r->lp_sq : r->lp_saw, hpc = square ? r->hp_sq : r->hp_saw;
    const float h1b = lite ? b->hp1l_b0 : b->hp1_b0, h1a = lite ? b->hp1l_a1 : b->hp1_a1;
    const float fbc = lite ? b->fbhpl_a1 : b->fbhp_a1;
    const float acc = a->acc, res = a->res, boost = b->gate ? 0.45f + 4.0f * acc : 0.0f;
    const float ampc = b->gate ? a->ampd_c : a->ampr_c;
    a303_sig_t *s = &a->s;
    float ph = s->ph, lp = s->lp, hpy = s->hpy, hpx = s->hpx, h1x = s->h1x, h1y = s->h1y;
    float y1 = s->y1, y2 = s->y2, y3 = s->y3, y4 = s->y4, fbh = s->fbh, fbx = s->fbx;
    float my = s->main, rc2 = s->rc2, amp = s->amp, os[2];
    uint32_t i, j, q;

    if (a->trig)                                       /* (attack 0: the first sample is 1) */
        amp = 1.0f / ampc;
    a->trig = 0;
    os[1] = 0.0f;
    for (i = 0; i < n; i += BASS303_CTRL) {
        float inc, fx, b0, b1, k, g;
        a->slew = a->lf + a->slew_c * (a->slew - a->lf);
        inc = fm_minf(fm_expf(a->slew) * a->wheel, 0.45f * fs) / fs;
        g = my * a->main_c;
        fx = a->cut * fm_exp2f(a->scaler * (g - a->offset) + acc * rc2);
        fx = fm_clampf(fx, 10.0f, 14000.0f) * (0.707106781f / fs);
        b0 = (0.00045522346f + 6.1922189f * fx) / (1.0f + 12.358354f * fx + 4.4156345f * (fx * fx));
        k = fx * (fx * (fx * (fx * (fx * (fx + 7198.6997f) - 5837.7917f) - 476.47308f) + 614.95611f) + 213.87126f) + 16.998792f;
        g = 2.0f * ((k * (1.0f / 17.0f) - 1.0f) * res + 1.0f) * (1.0f + res);
        k = fm_minf(k * res, A3_KMAX);
        b1 = A3_CAP * b0;
        for (j = 0; j < BASS303_CTRL; j++) {
            float x, t, y, am;
            my *= a->main_c;
            x = acc > 0.0f ? my : 0.0f;
            rc2 = x + a->rc2_c * (rc2 - x);
            amp *= ampc;
            x = amp + boost * my;                      /* the amplitude, de-clicked */
            am = b->dc_b0 * (x + s->dx2) + b->dc_b1 * s->dx1 + b->dc_a1 * s->dy1 + b->dc_a2 * s->dy2;
            s->dx2 = s->dx1;
            s->dx1 = x;
            s->dy2 = s->dy1;
            s->dy1 = am;
            for (q = 0; q < nos; q++) {
                ph += inc;
                if (ph >= 1.0f)
                    ph -= 1.0f;
                if (square) {
                    t = ph + (1.0f - A3_PW);
                    if (t >= 1.0f)
                        t -= 1.0f;
                    x = (ph < A3_PW ? 1.0f : -1.0f) + b303_blep(ph, inc) - b303_blep(t, inc);
                } else {
                    x = ph + ph - 1.0f - b303_blep(ph, inc);
                }
                lp += lpc * (x - lp);
                hpy = hpc * (hpy + lp - hpx);
                hpx = lp;
                x = -A3_OSC * hpy;
                h1y = h1b * (x - h1x) + h1a * h1y;
                h1x = x;
                t = k * a3_clip(y4);                   /* the feedback, through its highpass */
                fbh = fbc * (fbh + t - fbx);
                fbx = t;
                x = A3_DRIVE * h1y - fbh;
                y1 += b1 * a3_clip(x - y1 + y2);
                y2 += b0 * a3_clip(y1 - 2.0f * y2 + y3);
                y3 += b0 * a3_clip(y2 - 2.0f * y3 + y4);
                y4 += b0 * a3_clip(y3 - 2.0f * y4);
                os[q] = g * y4;
            }
            x = lite ? os[0] : decim_hb1(s->hb, os[0], os[1]);
            t = b->ap_b0 * (x - s->apy) + s->apx;
            s->apx = x;
            s->apy = t;
            y = b->hp2_b0 * (t - s->h2x) + b->hp2_a1 * s->h2y;
            s->h2x = t;
            s->h2y = y;
            x = b->nt_b0 * (y + s->nx2) + b->nt_b1 * s->nx1 + b->nt_a1 * s->ny1 + b->nt_a2 * s->ny2;
            s->nx2 = s->nx1;
            s->nx1 = y;
            s->ny2 = s->ny1;
            s->ny1 = x;
            x = A3_OTA * fm_tanhf(x * (1.0f / A3_OTA));
            out[i + j] = A3_SAT * fm_tanhf(x * am * (A3_VOL / A3_SAT));
        }
    }
    s->ph = ph; s->lp = lp; s->hpy = hpy; s->hpx = hpx; s->h1x = h1x; s->h1y = h1y;
    s->y1 = y1; s->y2 = y2; s->y3 = y3; s->y4 = y4; s->fbh = fbh; s->fbx = fbx;
    s->main = my; s->rc2 = rc2; s->amp = amp;
}

/* the block's end: X0X's drive on it (b's pots and states, as bass303_render), the silence counted, idle */
static void a303_drive(bass303_t *b, float *out, uint32_t n)
{
    float *const z[] = {&b->s_pre.z1, &b->s_pre.z2, &b->s_post.z1, &b->s_post.z2, &b->up_lp.z1, &b->up_lp.z2,
                        &b->down_lp.z1, &b->down_lp.z2, &b->r_z[0], &b->r_z[1], &b->r_z[2], &b->r_corr_z,
                        &b->r_tone_z, &b->dcb_x1, &b->dcb_y1};
    uint32_t i;
    if (b->drv_type == BASS303_DRV_OFF || !(b->drv_amt > 0.0f))
        return;
    drive_block(b, out, (int)n);
    for (i = 0; i < NELEM(z); i++)
        *z[i] = fm_flush(*z[i]);
}
static void a303_end(a303_t *a, bass303_t *b, uint32_t n)
{
    a303_flush(a);
    if (b->gate || a->s.amp >= 1e-6f || fm_fabsf(a->s.dy1) >= 1e-6f || fm_fabsf(a->s.dy2) >= 1e-6f ||
        fm_fabsf(b->dcb_y1) >= 1e-6f) {
        a->quiet = 0;
    } else if ((a->quiet += (int32_t)n) >= BASS303_IDLE_HOLD) {
        a303_clear(a);
        clear_audio_state(b);                          /* (the drive's) */
        a->idle = 1;
    }
}
