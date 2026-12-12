/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Host test of the LEVEL / PAN glide (this fork, after SLOOP 2.7 / JIANT FM; fx.c mix_glide, mix_ramp), same sources as
 * the firmware (hostsim.c):   build/host/glide_test
 * 1. on a constant signal (plain and with SPREAD's side): a LEVEL or PAN jump never steps (the largest sample step against
 *    the whole jump), goes one way, is most of the way within ~3 ms and lands exactly on the gains of before the glide.
 * 2. in the mix (mix_block, a held note): once landed the dry mix is bit for bit a render that had the value all along; a
 *    part that was silent starts its next note at its values; a PAN the matrix moves is followed at once, as before; the
 *    REV THROW's send takes the same gain. (At rest bit for bit as before: the golden renders, regress.c.) */
#define main hostsim_main
#include "hostsim.c"
#undef main

static int bad;
static void check(const char *what, int ok)
{
    printf("glide: %-92s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}
static int32_t out_buf[2 * CTL];

static void fresh(void)
{
    uint32_t k;
    memset(&fx, 0, sizeof fx);
    memset(&pf, 0, sizeof pf);
    for (k = 0; k < NTRK; k++)
        pf.mg[k] = 32768;
    vage = 0;
    rng_state = 0x1234567u;
    memset(trk, 0, sizeof trk);
    MOD_W_CLEAR();
    host_tracks_init();
    for (k = 0; k < NPART; k++)
        host_preset(&trk[k], 0u, 0u);
    trk[0].p[P_DIST] = trk[0].p[P_CHOR] = trk[0].p[P_DLY] = trk[0].p[P_REV] = trk[0].p[P_SPRD] = 0;
    trk[0].p[P_VOICE] = V_POLY;
}

/* what the gains are at rest (mix_part / mix_spread before the glide): b and d one sample */
static void rest(const track_t *t, int32_t b, int32_t d, int32_t spread, int32_t *o)
{
    int32_t lvl = LEVEL_Q12[t->p[P_LEVEL]], s = spread ? (t->p[P_SPRD] + 1) >> 1 : 0;
    int32_t pa = clamp(t->p[P_PAN] - s, -64, 63), pb = clamp(t->p[P_PAN] + s, -64, 63);
    int32_t gla = 4096 - (pa > 0 ? pa * 64 : 0), gra = 4096 + (pa < 0 ? pa * 64 : 0);
    int32_t glb = 4096 - (pb > 0 ? pb * 64 : 0), grb = 4096 + (pb < 0 ? pb * 64 : 0);
    int32_t x = ((b >> 2) * lvl) >> 10, y = ((d >> 2) * lvl) >> 10;
    o[0] = ((x * ((gla + glb) >> 1)) >> 12) + (spread ? (y * ((gla - glb) >> 1)) >> 12 : 0);
    o[1] = ((x * ((gra + grb) >> 1)) >> 12) + (spread ? (y * ((gra - grb) >> 1)) >> 12 : 0);
}

/* a jump from (l0, p0) to (l1, p1) on the constant b (d: the side, with SPREAD) */
static int jump(int32_t l0, int32_t p0, int32_t l1, int32_t p1, int32_t spread)
{
    track_t *t = &trk[0];
    int32_t b[CTL], d[CTL], a[2], z[2], prev[2], o[2], ok = 1;
    uint32_t i, k, c, n = 0, landed = 0, cross = p0 * p1 < 0, full;
    /* cross: PAN across the centre: a side holds its full gain on its own half, so it does its whole way in a part of the
     * time: its steps against the whole PAN travel at full gain (full), not its own */
    fresh();
    T_SPREAD(t) = (uint8_t)spread;
    t->p[P_SPRD] = (int16_t)(spread ? 60 : 0);
    for (i = 0; i < CTL; i++)
        b[i] = 60000, d[i] = 9000;
    t->p[P_LEVEL] = (int16_t)l0, t->p[P_PAN] = (int16_t)p0;
    mix_glide_step(t);
    ok &= !mix_gliding(t);                              /* (the first block: at its values) */
    rest(t, b[0], d[0], spread, a);
    prev[0] = a[0], prev[1] = a[1];
    full = (uint32_t)((a[0] > a[1] ? a[0] : a[1]) * abs(p1 - p0) / 64);
    t->p[P_LEVEL] = (int16_t)l1, t->p[P_PAN] = (int16_t)p1;
    rest(t, b[0], d[0], spread, z);
    for (k = 0; k < 64u; k++) {
        for (i = 0; i < CTL; i++)
            mix_l[i] = mix_r[i] = 0;
        mix_glide_step(t);
        if (mix_gliding(t))
            n = k + 1u;
        mix_ramp(t, b, spread ? d : 0, CTL SM_ARG(&mx[0]));
        for (i = 0; i < CTL; i++)
            for (c = 0; c < 2u; c++) {
                int32_t w = z[c] - a[c], s;
                o[c] = c ? mix_r[i] : mix_l[i];
                s = o[c] - prev[c];
                if (abs(s) > (cross ? (int32_t)full : abs(w)) / 100 + 4 || (w > 0 ? s < -2 : w < 0 ? s > 2 : abs(s) > 2))
                    ok = 0;                             /* (a 32nd of a quarter of the way a sample at most; one way) */
                prev[c] = o[c];
            }
        if (k == 3u && !cross)                          /* 4 blocks, 2.9 ms: over two thirds of the way */
            for (c = 0; c < 2u; c++)
                ok &= abs(z[c] - prev[c]) <= abs(z[c] - a[c]) * 33 / 100 + 4;
    }
    for (i = 0; i < CTL; i++)
        landed += mix_l[i] == z[0] && mix_r[i] == z[1];
    return ok && landed == CTL && n > 4u && n < 32u;    /* (exactly the gains at rest; within 23 ms) */
}

static void setup(int32_t l, int32_t p, int32_t sprd)
{
    fresh();
    trk[0].p[P_LEVEL] = (int16_t)l, trk[0].p[P_PAN] = (int16_t)p, trk[0].p[P_SPRD] = (int16_t)sprd;
}
/* the dry mix of a held note, n blocks from `from`: value set to (l, p) at block at */
#define NB 120u
static int32_t ref[NB][2][CTL], got[NB][2][CTL];
static void render(int32_t (*o)[2][CTL], int32_t l0, int32_t p0, int32_t l1, int32_t p1, uint32_t at, int32_t sprd)
{
    uint32_t k;
    setup(l0, p0, sprd);
    trk_note_on(&trk[0], 48, 100);
    trk_note_on(&trk[0], 55, 100);
    for (k = 0; k < NB; k++) {
        if (k == at)
            trk[0].p[P_LEVEL] = (int16_t)l1, trk[0].p[P_PAN] = (int16_t)p1;
        mix_block(out_buf, CTL);
        memcpy(o[k][0], mix_l, sizeof o[k][0]);
        memcpy(o[k][1], mix_r, sizeof o[k][1]);
    }
}

int main(void)
{
    int ok;
    uint32_t k, s, i;
    ok = jump(40, 0, 110, 0, 0) && jump(127, 0, 0, 0, 0) && jump(0, 0, 127, 0, 0) && jump(100, -64, 100, 63, 0) &&
         jump(100, 20, 100, -50, 0) && jump(30, -30, 120, -31, 0);
    check("LEVEL, PAN on a constant: no step, one way, > 2/3 in 2.9 ms, lands on the gains at rest", ok);
    ok = jump(40, 0, 110, 0, 1) && jump(127, 10, 0, 10, 1) && jump(100, -60, 100, 60, 1);
    check("the same with SPREAD's side signal", ok);
    for (s = 0, ok = 1; s < 2u; s++) {
        render(ref, 110, -40, 110, -40, NB, s ? 80 : 0);
        render(got, 60, 30, 110, -40, 40, s ? 80 : 0);
        ok &= memcmp(ref[39], got[39], sizeof ref[0]) != 0 && memcmp(ref[41], got[41], sizeof ref[0]) != 0 &&
              !memcmp(ref[72], got[72], sizeof ref[0] * (NB - 72u));
    }
    check("a held chord (SPREAD 0, 80): landed, the mix is bit for bit the one that had the values all along", ok);
    {   /* silent, then LEVEL and PAN changed, then a note: its first block at the new values */
        track_t *t = &trk[0];
        setup(60, 30, 0);
        t->p[P_REL] = 0;
        trk_note_on(t, 48, 100);
        for (k = 0; k < 20u; k++) mix_block(out_buf, CTL);
        ok = t->mx_on;
        trk_note_off(t, 48);
        for (k = 0; k < 2000u && t->mx_on; k++) mix_block(out_buf, CTL);
        ok &= !t->mx_on;
        t->p[P_LEVEL] = 120, t->p[P_PAN] = -50;
        trk_note_on(t, 48, 100);
        mix_block(out_buf, CTL);
        ok &= t->mx_on && !mix_gliding(t) && t->mx_lv == LEVEL_Q12[120] && t->mx_pn == -50 * 64;
        check("LEVEL and PAN changed while the part is silent: its next note starts at them, no glide", ok);
    }
    {   /* the matrix on PAN: the block's own value at once (as before); the knob's LEVEL still glides */
        track_t *t = &trk[0];
        uint32_t moved = 0;
        int32_t was = 0;
        setup(100, 0, 0);
        t->p[P_M1SRC] = MS_LFO, t->p[P_M1DST] = MD_PAN, t->p[P_M1AMT] = 63, t->p[P_LRATE] = 110;
        trk_note_on(t, 48, 100);
        for (k = 0, ok = 1; k < 200u; k++) {
            if (k == 100u) t->p[P_LEVEL] = 60;
            mix_block(out_buf, CTL);
            moved += t->mx_pn != was;
            was = t->mx_pn;
            ok &= t->mx_pn0 == t->mx_pn;
            if (k == 100u) ok &= mix_gliding(t);
        }
        check("a PAN the matrix moves (LFO) is followed at once, LEVEL glides meanwhile", ok && moved > 50u);
    }
    {   /* REV THROW: the send at LEVEL's gliding gain (a constant b, the throw fully in) */
        track_t *t = &trk[0];
        int32_t b[CTL], sd[CTL], sr[CTL], prev = 0, top = 0;
        setup(127, 0, 0);
        for (i = 0; i < CTL; i++) b[i] = 60000;
        pf.rw = pf.rw1 = 32767;
        mix_glide_step(t);
        t->p[P_LEVEL] = 0;
        for (k = 0, ok = 1; k < 40u; k++) {
            memset(sd, 0, sizeof sd); memset(sr, 0, sizeof sr);
            mix_glide_step(t);
            perf_throw(t, b, sd, sr, CTL);
            for (i = 0; i < CTL; i++) {
                if (!k && !i) top = prev = sr[0];
                ok &= abs(sr[i] - prev) <= top / 100 + 4;
                prev = sr[i];
            }
        }
        check("REV THROW's send follows LEVEL's glide (no step), to nothing at LEVEL 0", ok && top > 10000 && !prev);
    }
    printf("glide: %s\n", bad ? "FAILED" : "all ok");
    return bad != 0;
}
