/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* USB STEMS (this fork, FELUCCA_UAC_STEMS: felucca.c, fx.c stem_part, audio.c audio_block): the real audio_block into
 * bsp/chip/usb.c's 10-channel ring. A part alone fills its own pair and no other; twice the four pairs add up to the
 * dry mix (PAN, SPREAD, a drum part) frame by frame, over halves that wrap the ring (blocks straddling its end); the
 * master pair is what the DAC gets; the DAC's output is bit for bit a render nobody records; nobody recording, nothing
 * is written. (The descriptors and packets of FELUCCA_UAC_CH: firmware/bsp/tests, desc-ch10.) */
#define FELUCCA_UAC 1
#define FELUCCA_UAC_CH 10
#define FELUCCA_UAC_STEMS 1
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#define main hostsim_main
#include "hostsim.c"
#undef main

#define FM1_AUDIO_HALF 0x80u
#define FM1_TICKS_PER_US 1u
static uint32_t host_clock;
static volatile uint32_t t5_nested_ticks;
static uint32_t fm1_ticks(void) { return host_clock += 10u; }
static uint8_t fm1_audio_pending(void) { return FM1_AUDIO_HALF; }
static void fm1_audio_ack_aux(uint8_t p) { (void)p; }
static uint32_t fm1_audio_free_half(void) { return 0; }
static void fm1_audio_ack_half(void) {}
static void fm1_audio_init(int32_t *b, uint32_t n, void (*isr)(void), uint32_t p)
{ (void)b; (void)n; (void)isr; (void)p; }
void isr_alnk0(void) {}
#include "../firmware/src/audio.c"

static int bad;
static void check(const char *what, int ok)
{
    printf("stems: %-74s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static void setup(uint32_t only)                       /* only: bit k = part k sounds */
{
    static const uint8_t note[NPART] = {48, 60, 67, 36};
    uint32_t p;
    memset(trk, 0, sizeof trk);
    memset(&song, 0, sizeof song);
    host_tracks_init();
    song.master_q12 = MASTER_FULL;
    for (p = 0; p < NPART; p++) {
        host_preset(&trk[p], p == 3u ? ENGI_DRUM : p == 1u ? ENGI_FM6 : 0u, 0);
        trk[p].p[P_CHOR] = trk[p].p[P_DLY] = trk[p].p[P_REV] = 0;   /* (the dry mix alone: the stems' sum) */
    }
    trk[0].p[P_PAN] = -64;                              /* hard left */
    trk[1].p[P_PAN] = 40;
    trk[2].p[P_VOICE] = V_POLY;                         /* SPREAD: mix_spread's side into the pair */
    trk[2].p[P_SPRD] = 100;
    trk[2].p[P_PAN] = -20;
    for (p = 0; p < NPART; p++)
        if (only >> p & 1u) {
            trk_note_on(&trk[p], note[p], 110);
            if (p == 2u)
                trk_note_on(&trk[p], note[p] + 4u, 100);
        }
}

static void record(int on)
{
    usb.config = 1;
    uac.alt = (uint8_t)on;
    uac.flowing = (uint8_t)on;
}

static void drain(void)                                 /* the host takes packets: the ring's fill near its band */
{
    static uint32_t pk[(UAC_MAXP + 3u) / 4u];
    while (ua_fill(ua_w, ua_r) > UA_HI)
        uac_packet(pk);
}

/* one half as the audio ISR renders it; the frames of each block checked against the dry mix. Returns the frames whose
 * pairs were not the mix's (sum test) or held a part not in `only` */
static uint32_t half(int32_t *dac, uint32_t only, uint32_t *alone_bad, uint32_t *master_bad, uint32_t *peak)
{
    uint32_t b, i, c, sum_bad = 0;
    uac_render_start();
    for (b = 0; b < HALF_FRAMES; b += CTL) {
        int32_t *o = dac + 2u * b;
        audio_block(o, CTL);
        if (!uac.feed)
            continue;
        for (i = 0; i < CTL; i++) {
            const int16_t *f = ua_ring[(ua_w + UA_WRAP - CTL + i) % UA_N];
            int32_t sl = 0, sr = 0;
            for (c = 0; c < NPART; c++) {
                int32_t l = f[2u + 2u * c], r = f[3u + 2u * c], a = l < 0 ? -l : l;
                sl += l;
                sr += r;
                if (!(only >> c & 1u) && (l | r))
                    (*alone_bad)++;
                if ((uint32_t)a > *peak)
                    *peak = (uint32_t)a;
            }
            if (abs(2 * sl - mix_l[i]) > 2 * NPART || abs(2 * sr - mix_r[i]) > 2 * NPART)
                sum_bad++;
            if (f[0] != (int16_t)clamp(o[2u * i] >> OUT_SHIFT, -32768, 32767) ||   /* (audio_block: up for the I2S after the tap) */
                f[1] != (int16_t)clamp(o[2u * i + 1u] >> OUT_SHIFT, -32768, 32767))
                (*master_bad)++;
        }
    }
    drain();
    return sum_bad;
}

#define HALVES 24u                                      /* 3072 frames: the 384-frame ring eight times over */

int main(void)
{
    static int32_t dac[2u * HALF_FRAMES], ref[HALVES][2u * HALF_FRAMES];
    uint32_t h, p, alone = 0, mbad = 0, sbad = 0, peak = 0, straddle = 0;
    printf("stems: ring %u frames x %u channels, blocks of %u\n", (unsigned)UA_N, (unsigned)UAC_NCH, (unsigned)CTL);

    for (p = 0; p < NPART; p++) {                       /* each part alone: its pair, no other */
        uint32_t a = 0, m = 0, s = 0, pk = 0;
        setup(1u << p);
        record(1);
        uac.go = 0;
        for (h = 0; h < 8u; h++)
            s += half(dac, 1u << p, &a, &m, &pk);
        printf("stems: part %u alone: peak %u (other pairs %u, sum %u, master %u)\n", (unsigned)p + 1u, (unsigned)pk,
               (unsigned)a, (unsigned)s, (unsigned)m);
        check(p == 0 ? "part 1 alone: on channels 3-4 only, the dry mix" : p == 1 ? "part 2 alone: on channels 5-6 only" :
              p == 2 ? "part 3 alone (SPREAD): on channels 7-8 only" : "part 4 alone (DRUM): on channels 9-10 only",
              a == 0 && s == 0 && m == 0 && pk > 200u);
    }

    {                                                   /* all four: the DAC as nobody records (a forked twin) */
        int fd[2];
        pid_t pid;
        if (pipe(fd) != 0)
            return 1;
        setup(15u);
        uac.go = 0;
        ua_w = ua_r = 0;
        pid = fork();
        if (pid == 0) {
            record(0);
            for (h = 0; h < HALVES; h++) {
                uint32_t a = 0, m = 0, pk = 0;
                half(dac, 15u, &a, &m, &pk);
                if (write(fd[1], dac, sizeof dac) != (ssize_t)sizeof dac)
                    _exit(1);
            }
            _exit(stem_p != 0);                         /* nobody records: no pointer handed down */
        }
        record(1);
        for (h = 0; h < HALVES; h++) {
            uint32_t w = ua_w % UA_N;
            sbad += half(dac, 15u, &alone, &mbad, &peak);
            straddle += w + HALF_FRAMES > UA_N;
            memcpy(ref[h], dac, sizeof dac);
        }
        {
            int st = 0, same = 1;
            static int32_t twin[2u * HALF_FRAMES];
            for (h = 0; h < HALVES; h++) {
                size_t got = 0;
                while (got < sizeof twin) {
                    ssize_t r = read(fd[0], (char *)twin + got, sizeof twin - got);
                    if (r <= 0)
                        break;
                    got += (size_t)r;
                }
                same &= got == sizeof twin && memcmp(twin, ref[h], sizeof twin) == 0;
            }
            waitpid(pid, &st, 0);
            check("four parts: twice the pairs add up to the dry mix, frame by frame", sbad == 0 && alone == 0);
            check("the halves wrap the ring (a block across its end)", straddle > 0u);
            check("the master pair is what the DAC gets", mbad == 0);
            check("the DAC's output: bit for bit a render nobody records", same);
            check("nobody records: no channel pointer, nothing written", WIFEXITED(st) && WEXITSTATUS(st) == 0);
            printf("stems: four parts: stem peak %u, %u halves across the ring's end\n", (unsigned)peak, (unsigned)straddle);
        }
    }
    printf(bad ? "stems: FAILED\n" : "stems: all ok\n");
    return bad != 0;
}
