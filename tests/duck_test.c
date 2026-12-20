/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Host test of DUCK (1.9; src/fx.c track_duck, duck_block, sc_measure; eng_drum.c drum_render's KICK lane), on the
 * real sources:
 *   build/host/duck_test                 (run_tests.sh builds and runs it)
 * A DRUM kit on track 1, a held pad on track 2 (DUCK DEPTH SOURCE RELEASE as each scene says), a bass on track 3; each
 * scene in a fork()ed child (no state carried over).
 * 1. off is bit for bit: DEPTH 0 with a SOURCE, SOURCE OFF with a DEPTH, render what the defaults render; on, they differ.
 * 2. the KICK lane at full LEVEL and velocity 100 (the default kit) drives the envelope full (SC_REF), the lane at 64
 *    (square law: a quarter) a quarter of it.
 * 3. timing: the pad down within two blocks of the kick (0.7 .. 1.5 ms), not in the kick's own block; back up with the
 *    kick's tail (this kit's kick is -6 dB at 73 ms, gone at 260: a short RELEASE follows it), later for a RELEASE slower than it
 *    (1.4 s); DEPTH 64 about half as deep as 127. The envelope falls smoothly (no ripple of the kick's low cycles).
 * 4. the kick lane muted (the EDIT layer's black key): no ducking; the other lanes never duck (a snare alone).
 * 5. a non-DRUM SOURCE (a bass on track 3): the pad down while it plays, up after.
 * 6. SPREAD on the ducked track (its side signal too); a DRUM track as its own SOURCE: its hats under its kick, bounded. */
#define main hostsim_main
#include "hostsim.c"
#undef main

#define NB 2400u                                 /* blocks recorded (CTL 32 samples each: 1.74 s) */
#define WARM 1400u                               /* blocks of the pad's attack before NB (1 s) */
#define K0 100u                                  /* the hit's block in NB (73 ms on: the pad's level before it) */

typedef struct {
    int duck, src, rel, ln0, vel, mute_kick, sprd, bass, self, snare;
} cfg_t;
typedef struct {
    uint64_t hash;
    int32_t pk2[NB], r1[NB], r0[NB];             /* track 2's peak (track_t.peak: after the duck and LEVEL), its and track
                                                  * 1's reduction at the block's end */
    int32_t envmax, omax, pk1max;
} res_t;

static uint32_t preset_named(uint32_t e, const char *n)
{
    uint32_t k;
    for (k = 0; k < ENGINES[e]->npresets; k++)
        if (str_eq(ENGINES[e]->presets[k].name, n))
            return k;
    return 0;
}

static void scene(const cfg_t *c, res_t *r)
{
    static const uint8_t CHORD[3] = {48, 55, 64};
    int32_t o[2 * CTL];
    uint32_t b, i, k;
    uint64_t h = 0xCBF29CE484222325ull;
    host_tracks_init();
    host_preset(&trk[0], ENGI_DRUM, 0);          /* DRUM KIT: the default kit */
    host_preset(&trk[1], 0, preset_named(0, "SOFT PAD"));
    host_preset(&trk[2], 0, 0);
    trk[1].p[P_VOICE] = V_POLY;
    trk[1].p[P_SPRD] = (int16_t)c->sprd;
    trk[1].p[P_DUCK] = (int16_t)c->duck;
    trk[1].p[P_DKSRC] = (int16_t)c->src;
    trk[1].p[P_DKREL] = (int16_t)c->rel;
    trk[0].p[P_LN0] = (int16_t)c->ln0;
    if (c->self) {                               /* the kit ducks itself under its kick */
        trk[0].p[P_DUCK] = 127;
        trk[0].p[P_DKSRC] = 1;
        trk[0].p[P_DKREL] = (int16_t)c->rel;
    }
    drum_mute[0] = (uint8_t)(c->mute_kick ? 1u : 0u);
    for (i = 0; i < 3u; i++)
        trk_note_on(&trk[1], CHORD[i], 100);
    for (b = 0; b < WARM + NB; b++) {
        uint32_t at = b >= WARM ? b - WARM : NB;
        if (at == K0) {
            if (c->bass)
                trk_note_on(&trk[2], 36, 110);
            else
                trk_note_on(&trk[0], c->snare ? 38u : 36u, (uint32_t)c->vel);
        }
        if (c->self && at < NB && at % 160u == 80u)
            trk_note_on(&trk[0], 42, 90);        /* closed hats between */
        if (c->bass && at == K0 + 300u)
            trk_note_off(&trk[2], 36);
        trk[1].peak = 0;
        trk[0].peak = 0;
        mix_block(o, CTL);
        for (i = 0; i < 2u * CTL; i++) {
            int32_t a = o[i] < 0 ? -o[i] : o[i];
            if (a > r->omax)
                r->omax = a;
            for (k = 0; k < 4u; k++) {
                h ^= ((uint32_t)o[i] >> (8u * k)) & 0xFFu;
                h *= 0x100000001B3ull;
            }
        }
        if (at < NB) {
            r->pk2[at] = trk[1].peak;
            r->r1[at] = dk[1].r1;
            r->r0[at] = dk[0].r1;
            if (dk[1].env > r->envmax)
                r->envmax = dk[1].env;
            if (trk[0].peak > r->pk1max)
                r->pk1max = trk[0].peak;
        }
    }
    r->hash = h;
}

static res_t run(cfg_t c)
{
    static res_t r;
    int fd[2];
    pid_t pid;
    size_t got = 0;
    memset(&r, 0, sizeof r);
    if (!c.vel)
        c.vel = 100;
    if (!c.ln0)
        c.ln0 = 127;
    if (!c.rel)
        c.rel = 69;
    if (pipe(fd))
        return r;
    fflush(stdout);
    if (!(pid = fork())) {
        scene(&c, &r);
        if (write(fd[1], &r, sizeof r) != (ssize_t)sizeof r)
            _exit(1);
        _exit(0);
    }
    close(fd[1]);
    while (got < sizeof r) {
        ssize_t n = read(fd[0], (char *)&r + got, sizeof r - got);
        if (n <= 0)
            break;
        got += (size_t)n;
    }
    close(fd[0]);
    waitpid(pid, 0, 0);
    if (got != sizeof r)
        memset(&r, 0, sizeof r);
    return r;
}

static int bad;
static void ck(const char *what, int ok)
{
    printf("duck: %-100s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

/* the most of a[i0 .. i1) (a level: one block, CTL, is 0.73 ms, less than a cycle of the pad's low notes) */
static int32_t most(const int32_t *a, uint32_t i0, uint32_t i1)
{
    int32_t m = 0;
    for (; i0 < i1; i0++)
        m = a[i0] > m ? a[i0] : m;
    return m;
}
/* the first block from a on with no reduction left (NB: never) */
static uint32_t up_at(const int32_t *r1, uint32_t a)
{
    for (; a < NB && r1[a]; a++)
        ;
    return a;
}

int main(void)
{
    res_t off, d0, s0, on, half, l64, rs, rl, mk, sn, bs, sp, spo, sf;
    int32_t pre;
    uint32_t i, ok;
    char msg[200];

    off = run((cfg_t){0});
    d0 = run((cfg_t){.duck = 0, .src = 1});
    s0 = run((cfg_t){.duck = 127, .src = 0});
    on = run((cfg_t){.duck = 127, .src = 1});
    ck("off: DEPTH 0 with SOURCE T1, SOURCE OFF with DEPTH 100 %: the defaults' render bit for bit; on: another",
       off.hash && off.hash == d0.hash && off.hash == s0.hash && on.hash != off.hash);
    ok = 1;
    for (i = 0; i < NB; i++)
        ok &= !off.r1[i] && !d0.r1[i] && !s0.r1[i];
    ck("off: no reduction in any block", ok);

    l64 = run((cfg_t){.duck = 127, .src = 1, .ln0 = 64});
    snprintf(msg, sizeof msg, "SC_REF %d: the default kit's kick (lane 100 %%, velocity 100) drives the envelope full; at lane 64 %.3f",
             SC_REF, l64.envmax / 32768.0);
    ck(msg, on.envmax == 32768 && l64.envmax > 32768 * 24 / 100 && l64.envmax < 32768 * 27 / 100);

    pre = most(on.pk2, 0, K0);
    snprintf(msg, sizeof msg, "timing: the pad at %d before the kick, as it was in the kick's block, %d two blocks on (down within 1.5 ms)",
             pre, most(on.pk2, K0 + 2u, K0 + 20u));
    ck(msg, pre > 1000 && on.pk2[K0] == off.pk2[K0] && on.r1[K0] > 0 && !on.r1[K0 - 1u] && most(on.pk2, K0 + 2u, K0 + 20u) < pre / 8);
    half = run((cfg_t){.duck = 64, .src = 1});
    snprintf(msg, sizeof msg, "DEPTH 64: down by %.2f of what 127 takes (%d / %d)", half.r1[K0 + 1u] / (double)on.r1[K0 + 1u],
             half.r1[K0 + 1u], on.r1[K0 + 1u]);
    ck(msg, on.r1[K0 + 1u] > 32768 * 9 / 10 && half.r1[K0 + 1u] > on.r1[K0 + 1u] * 45 / 100 && half.r1[K0 + 1u] < on.r1[K0 + 1u] * 56 / 100);

    rs = run((cfg_t){.duck = 127, .src = 1, .rel = 40});
    rl = run((cfg_t){.duck = 127, .src = 1, .rel = 100});
    {
        uint32_t us = up_at(rs.r1, K0 + 1u), um = up_at(on.r1, K0 + 1u), ul = up_at(rl.r1, K0 + 1u);
        snprintf(msg, sizeof msg, "RELEASE: back up at block %u (REL 18 ms), %u (149 ms): with the kick's tail; %u (1.4 s): later; then the pad bit for bit as without DUCK",
                 us, um, ul);
        ck(msg, us <= um && um + 50u < ul && ul < NB && !memcmp(on.pk2 + NB - 100u, off.pk2 + NB - 100u, 100u * sizeof on.pk2[0]));
    }
    ok = 1;
    for (i = K0 + 2u; i < up_at(on.r1, K0 + 1u); i++)
        ok &= on.r1[i] <= on.r1[i - 1u] + 32768 / 200;   /* (the kick's tail may rise a little: no more than 0.5 %) */
    ck("the reduction falls after the kick (its low cycles' block peaks held 35 ms: no ripple)", ok);

    mk = run((cfg_t){.duck = 127, .src = 1, .mute_kick = 1});
    sn = run((cfg_t){.duck = 127, .src = 1, .snare = 1});
    ok = 1;
    for (i = 0; i < NB; i++)
        ok &= !mk.r1[i] && !sn.r1[i];
    ck("the KICK lane muted: no ducking; a snare alone: none (only the KICK lane is heard)", ok);

    bs = run((cfg_t){.duck = 127, .src = 3, .bass = 1});
    {
        uint32_t u = up_at(bs.r1, K0 + 1u);
        snprintf(msg, sizeof msg, "a non-DRUM SOURCE (a bass on T3): down while it plays (%d), back up %u blocks after the key's release",
                 bs.r1[K0 + 150u], u - (K0 + 300u));
        ck(msg, bs.r1[K0 + 1u] > 0 && bs.r1[K0 + 150u] > 32768 / 4 && most(bs.pk2, K0 + 140u, K0 + 160u) < most(bs.pk2, 0, K0) / 2 && u > K0 + 300u && u < NB);
    }

    sp = run((cfg_t){.duck = 127, .src = 1, .sprd = 100});
    spo = run((cfg_t){.sprd = 100});
    ck("SPREAD 100 on the ducked track: its side ducks too (down two blocks on, the render other than without)",
       most(sp.pk2, K0 + 2u, K0 + 20u) < most(sp.pk2, 0, K0) / 8 && sp.hash != spo.hash);

    sf = run((cfg_t){.self = 1});
    {
        int has = 0;
        for (i = 0; i < NB; i++)
            has |= sf.r0[i] > 0;
        snprintf(msg, sizeof msg, "a DRUM track as its own SOURCE: it ducks (its hats under the kick), the kick heard (%d), the output bounded (%d)",
                 sf.pk1max, sf.omax);
        ck(msg, has && sf.pk1max > 1000 && sf.omax <= 32768);
    }

    if (bad)
        printf("DUCK TEST FAILED (%d)\n", bad);
    else
        printf("duck: all ok\n");
    return bad != 0;
}
