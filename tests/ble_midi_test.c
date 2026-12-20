/* SPDX-License-Identifier: GPL-3.0-only
 * Part of Felucca: free software under the GNU General Public License, version 3 only (see LICENSE) */
/* Host test of Bluetooth MIDI (FELUCCA_BLE, firmware/src/midi_ble.c) with the stack (firmware/src/ble/) as the firmware
 * builds it, a fake baseband in place of the radio (FELUCCA_BLE_HW: the stack's ble_hw.h calls) and a simulated central
 * (connection events, L2CAP, ATT), after fm1-base's tests/bt/ble_stack_test.c (GPL-3.0-only OR MPL-2.0):
 *   start      OFF from boot: nothing started; ON: the radio started once (held while it starts, our own calibration),
 *              advertising as "Felucca XXXX"; OFF / ON again: advertising stops / starts, the radio not started again;
 *              ON beside the second core too (FELUCCA_CPU2); the first start held silent (ble_quiet: set before the
 *              radio starts, ended by TIMER5's ble_quiet_poll 1 s after, not before; not again at OFF / ON)
 *   in         a central's writes (notes, running status, a CC, a program change) into midi_in_q as source 3, in order;
 *              SysEx, clock and transport left out; nothing while OFF; 8 slots of midi_in_q kept (TRS): the rest waits
 *   out        midi_out_event (seq.c's) to USB as before and to a listening central: a notification with the notes and
 *              their timestamps; nothing queued while no central listens; fm1_ms's low half wrapping
 *   release    the central gone (TERMINATE_IND, or OFF from the menu) with notes on: a note-off for each, source 3 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#define FELUCCA_OTA 0
#define FELUCCA_CDC 0
#define FELUCCA_FLASH 0                   /* (no flash ID: the driver's address, the fake's) */
#define FELUCCA_CPU2 1
#define FELUCCA_BLE_HW 1                  /* (ble_stack.c: no driver; the fake below) */
#define BLE_POOL                          /* (midi_ble.c's .pool: no such section on the host) */
static void fm1_delay_ms(uint32_t ms) { (void)ms; }
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"   /* SIE register macros (never touched here) */
#include "../firmware/bsp/chip/usb.c"

/* ---- what midi_ble.c takes from felucca-bsp's radio headers and the real driver (ble_hw_wl82.c) */
struct ble_rf_trims {
    uint8_t x106[2], x107[7], x108[20], x187[68];
};
static uint8_t fm1_rf_cal_on;
static int held, attached, radio_starts, held_at_start, quiet_at_start;
static volatile uint8_t ble_quiet;                /* (midi_ble.c's, declared again: the fake start reads it) */
static void fm1_ble_irqs_hold(int hold) { held = hold; }
static void ble_hw_wl82_attach(void)
{
    attached++;
    held = 1;
}
static void ble_hw_wl82_start(const struct ble_rf_trims *t)
{
    (void)t;
    radio_starts++;
    held_at_start = held;
    quiet_at_start = ble_quiet;
    fm1_ms += 600;                                /* (the calibration's time) */
}
#include "../firmware/src/midi_ble.c"

static int fails;
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    fails += !ok;
}

/* ---- the fake baseband (ble_hw.h), as ble_stack_test.c's */
static struct {
    int adv_on, adv_starts, conn_on;
    uint8_t sr[39], sr_len;
    struct ble_hw_conn_upd upd;
    int upd_n;
} hw;
static uint32_t now_us = 1000000;
BLE_API void ble_hw_adv_start(const struct ble_hw_adv *a)
{
    hw.adv_on = 1;
    hw.adv_starts++;
    memcpy(hw.sr, a->scan_rsp, a->scan_rsp_len);
    hw.sr_len = a->scan_rsp_len;
}
BLE_API void ble_hw_adv_stop(void) { hw.adv_on = 0; }
BLE_API void ble_hw_conn_start(const struct ble_hw_conn *c)
{
    (void)c;
    hw.adv_on = 0;
    hw.conn_on = 1;
}
BLE_API void ble_hw_conn_stop(void) { hw.conn_on = 0; }
BLE_API void ble_hw_conn_update(const struct ble_hw_conn_upd *u)
{
    hw.upd = *u;
    hw.upd_n++;
}
BLE_API void ble_hw_chmap_update(const uint8_t chm[5], uint16_t instant) { (void)chm, (void)instant; }
BLE_API void ble_hw_set_lengths(uint8_t max_tx, uint8_t max_rx) { (void)max_tx, (void)max_rx; }
BLE_API void ble_hw_tx_kick(void) {}
BLE_API uint32_t ble_hw_time_us(void) { return now_us; }
BLE_API uint32_t ble_hw_diag_now(void) { return now_us; }
static const uint8_t ADDR[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0xC6};   /* random static */
BLE_API uint8_t ble_hw_addr(uint8_t addr[6])
{
    memcpy(addr, ADDR, 6);
    return 1;
}
BLE_API void ble_hw_rand(uint8_t *out, uint8_t n) { memset(out, 0, n); }

/* ---- the central: one connection event delivers its queued PDUs, takes ours (all acknowledged), then ends */
static struct {
    uint8_t q[16][2 + 255];
    int qn;
    uint16_t evt, interval;
    uint8_t l2[1024];
    int l2_have, l2_need;
    uint8_t fr[64][600];
    uint16_t fr_len[64];
    int fr_n, fr_seen;
} C;
static void c_pdu(uint8_t llid, const uint8_t *p, int n)
{
    uint8_t *q = C.q[C.qn++];
    q[0] = llid;
    q[1] = (uint8_t)n;
    memcpy(q + 2, p, n);
}
static void c_l2cap(uint16_t cid, const uint8_t *p, int n)
{
    uint8_t f[600];
    int off = 0;
    f[0] = (uint8_t)n, f[1] = (uint8_t)(n >> 8), f[2] = (uint8_t)cid, f[3] = (uint8_t)(cid >> 8);
    memcpy(f + 4, p, n);
    while (off < n + 4) {
        int k = n + 4 - off < 27 ? n + 4 - off : 27;
        c_pdu(off ? 1 : 2, f + off, k);
        off += k;
    }
}
static void c_take(const uint8_t *pdu)
{
    uint8_t llid = pdu[0] & 3, n = pdu[1];
    const uint8_t *p = pdu + 2;
    if (llid == 3)
        return;
    if (llid == 2) {
        C.l2_have = 0;
        C.l2_need = (p[0] | p[1] << 8) + 4;
    }
    if (!C.l2_need)
        return;
    memcpy(C.l2 + C.l2_have, p, n);
    C.l2_have += n;
    if (C.l2_have == C.l2_need) {
        memcpy(C.fr[C.fr_n % 64], C.l2, C.l2_have);
        C.fr_len[C.fr_n % 64] = (uint16_t)C.l2_have;
        C.fr_n++;
        C.l2_need = 0;
    }
}
static void c_event(void)
{
    int i;
    uint8_t pdu[2 + 255];
    if (!hw.conn_on)
        return;
    for (i = 0; i < C.qn; i++)
        ble_ll_hw_rx(C.q[i], (uint16_t)(2 + C.q[i][1]));
    C.qn = 0;
    for (i = 0; i < 32 && hw.conn_on; i++) {
        uint16_t n = ble_ll_hw_tx(pdu);
        if (!n)
            break;
        c_take(pdu);
        ble_ll_hw_tx_acked();
    }
    if (!hw.conn_on)
        return;
    now_us += (uint32_t)C.interval * 1250u;
    ble_ll_hw_event_end(C.evt, 1);
    C.evt++;
    if (hw.upd_n && C.evt == hw.upd.instant)
        C.interval = hw.upd.interval;
}
static void c_events(int n)
{
    while (n-- > 0)
        c_event();
}
static const uint8_t *c_frame(uint16_t cid, int *n)   /* the next frame on cid not yet looked at (a few events) */
{
    int tries;
    for (tries = 0; tries < 9; tries++) {
        while (C.fr_seen < C.fr_n) {
            uint8_t *f = C.fr[C.fr_seen++ % 64];
            if ((f[2] | f[3] << 8) == cid) {
                *n = C.fr_len[(C.fr_seen - 1) % 64] - 4;
                return f + 4;
            }
        }
        c_event();
    }
    *n = 0;
    return 0;
}
static int connect(void)
{
    static const uint8_t init_a[6] = {1, 2, 3, 4, 5, 6};
    uint8_t pdu[36];
    memset(&C, 0, sizeof C);
    C.interval = 12;
    hw.upd_n = 0;
    pdu[0] = 0x05 | 0x80 | 0x40;               /* CONNECT_IND, RxAdd random (ours), TxAdd random */
    pdu[1] = 34;
    memcpy(pdu + 2, init_a, 6);
    memcpy(pdu + 8, ADDR, 6);
    pdu[14] = 0x6B, pdu[15] = 0x4A, pdu[16] = 0x65, pdu[17] = 0x50;   /* access address */
    pdu[18] = 0x56, pdu[19] = 0x34, pdu[20] = 0x12;                   /* CRC init */
    pdu[21] = 2, pdu[22] = 3, pdu[23] = 0;                            /* window size, offset */
    pdu[24] = 12, pdu[25] = 0, pdu[26] = 0, pdu[27] = 0, pdu[28] = 100, pdu[29] = 0;   /* 15 ms, latency 0, 1 s */
    memset(pdu + 30, 0xFF, 4);
    pdu[34] = 0x1F;
    pdu[35] = 7 | 1 << 5;                      /* hop 7, SCA 1 */
    return ble_ll_hw_connect_ind(pdu, 36);
}
static void midi_write(const uint8_t *m, int n)   /* a BLE-MIDI packet to the MIDI I/O value (handle 14), no response */
{
    uint8_t w[64];
    w[0] = 0x52, w[1] = 14, w[2] = 0;
    memcpy(w + 3, m, n);
    c_l2cap(4, w, 3 + n);
    c_event();
}
static void cccd(int on)                       /* the MIDI notifications on / off (handle 15) */
{
    int n;
    uint8_t w[5] = {0x12, 15, 0, (uint8_t)on, 0};
    c_l2cap(4, w, 5);
    (void)c_frame(4, &n);
}

/* ---- the firmware side */
static uint32_t in_n;
static uint32_t in_pkt[64], in_src[64];
static void tick(int n)                        /* TIMER5's 2 kHz polls; the audio ISR takes midi_in_q */
{
    while (n-- > 0) {
        ble_midi_poll();
        fm1_ms++;
    }
    while (mi_r != mi_w) {
        in_pkt[in_n % 64] = midi_in_q[mi_r % MQ];
        in_src[in_n % 64] = midi_in_source[mi_r % MQ];
        in_n++;
        mi_r++;
    }
}
#define NOTE(st, d1, d2) ((uint32_t)(st) >> 4 | (uint32_t)(st) << 8 | (uint32_t)(d1) << 16 | (uint32_t)(d2) << 24)

int main(void)
{
    const uint8_t *r;
    int n, ok, i;

    /* ---- start */
    ble_midi_attach();
    check("boot: the vectors attached and held, no radio started", attached == 1 && held == 1 && !radio_starts && !ble_up);
    check("boot: no hold", !ble_quiet && !ble_quiet_poll());
    {
        uint32_t t0 = fm1_ms;
        ble_midi_set(1);
        check("ON: the radio started once, held while it starts, our own calibration",
              radio_starts == 1 && held_at_start == 1 && fm1_rf_cal_on == 1 && ble_up && ble_on && held == 0);
        check("ON: silent before the radio draws, still 1 ms short of 1 s after it began",
              quiet_at_start && (fm1_ms = t0 + BLE_QUIET_MS - 1u, ble_quiet_poll()) && ble_quiet);
        fm1_ms = t0 + BLE_QUIET_MS;
        check("ON: the hold over 1 s after the start began (TIMER5's ble_quiet_poll)", !ble_quiet_poll() && !ble_quiet);
    }
    /* SCAN_RSP: header, AdvA, then the AD: length, 0x09 (complete local name), the name */
    check("ON: advertising as \"Felucca 2211\" (the address's last four digits)",
          hw.adv_on && hw.sr_len == 22 && !memcmp(hw.sr + 2, ADDR, 6) && hw.sr[8] == 13 && hw.sr[9] == 0x09 &&
          !memcmp(hw.sr + 10, "Felucca 2211", 12));
    ble_midi_set(0);
    tick(1);                                   /* (TIMER5 runs between: the release, nothing held) */
    check("OFF: advertising stopped, nothing to release", !hw.adv_on && !ble_on && !ble_release && mi_w == mi_r);
    ble_midi_set(1);
    check("ON again: advertising, the radio not started again, no hold", hw.adv_on && radio_starts == 1 && !ble_quiet);

    /* ---- in */
    check("a central connects", connect() && hw.conn_on && ble_connected());
    c_events(2);
    {
        static const uint8_t p1[] = {0x80, 0x81, 0x90, 60, 100, 64, 90, 0x82, 0xB1, 1, 64, 0x83, 0xC2, 5};
        static const uint8_t p2[] = {0x80, 0x81, 0xF0, 0x7E, 0x7F, 0x82, 0xF7, 0x83, 0xF8, 0x84, 0xFA};
        midi_write(p1, sizeof p1);
        midi_write(p2, sizeof p2);
    }
    tick(4);
    ok = in_n == 4 && in_pkt[0] == NOTE(0x90, 60, 100) && in_pkt[1] == NOTE(0x90, 64, 90) &&
         in_pkt[2] == NOTE(0xB1, 1, 64) && in_pkt[3] == (0x0Cu | 0xC2u << 8 | 5u << 16);
    for (i = 0; i < 4; i++)
        ok &= in_src[i] == BLE_MSRC;
    check("in: notes (running status), CC, program change, in order, as source 3", ok);
    check("in: SysEx, clock and Start left out", in_n == 4);
    mi_w = mi_r + MQ - 8u;                     /* midi_in_q all but TRS's 8 slots full */
    {
        static const uint8_t p[] = {0x80, 0x81, 0x90, 67, 80};
        midi_write(p, sizeof p);
    }
    ble_midi_poll();
    check("in: midi_in_q at its last 8 slots: the message waits (TRS's room kept)", bmi_r != bmi_w && mi_w - mi_r == MQ - 8u);
    mi_r = mi_w;
    in_n = 0;
    tick(2);
    check("in: ... and comes once there is room", in_n == 1 && in_pkt[0] == NOTE(0x90, 67, 80));

    /* ---- out */
    midi_out_event(NOTE(0x90, 48, 110));
    check("out: nothing queued while the central does not listen", bmo_w == bmo_r);
    cccd(1);
    check("out: the central turns the notifications on", ble_midi_ready() && ble_out_on);
    (void)c_frame(5, &n);                      /* (the L2CAP parameter request it asks with: let be) */
    fm1_ms = 1000;
    midi_out_event(NOTE(0x90, 48, 110));
    fm1_ms = 1003;
    midi_out_event(NOTE(0x80, 48, 0));
    c_event();
    r = c_frame(4, &n);
    {
        static const uint8_t want[] = {0x1B, 14, 0, 0x80 | (1000 >> 7), 0x80 | (1000 & 0x7F), 0x90, 48, 110,
                                       0x80 | (1003 & 0x7F), 0x80, 48, 0};
        check("out: a notification, the notes with their times (1000, 1003 ms)",
              r && n == (int)sizeof want && !memcmp(r, want, sizeof want) && bmo_r == bmo_w);
    }
    fm1_ms = 0x1FFF0u;
    ble_midi_out(NOTE(0x90, 50, 1));
    fm1_ms = 0x20005u;
    {
        uint32_t pkt, t;
        check("out: fm1_ms's low half wrapped since queued: the time as queued",
              ble_app_midi_peek(&pkt, &t) && t == 0x1FFF0u && pkt == NOTE(0x90, 50, 1));
    }
    c_event();
    (void)c_frame(4, &n);

    /* ---- release */
    in_n = 0;
    {
        static const uint8_t p[] = {0x80, 0x81, 0x90, 72, 100, 0x81, 0x93, 40, 90, 0x82, 0x90, 74, 100, 0x82, 0x80, 74, 0};
        midi_write(p, sizeof p);
    }
    tick(2);
    check("release: the central plays three notes, ends one", in_n == 4);
    {
        uint8_t d[2] = {0x02, 0x13};           /* LL_TERMINATE_IND, remote user terminated */
        c_pdu(3, d, 2);
        c_event();
    }
    check("release: the central goes (TERMINATE_IND): advertising again", !ble_connected() && hw.adv_on && !ble_out_on);
    in_n = 0;
    tick(2);
    {   /* left on: ch 1 60, 64 (the "in" part), 67 (the wait), 72; ch 4 40. In channel then note order */
        static const uint32_t want[5] = {NOTE(0x80, 60, 0), NOTE(0x80, 64, 0), NOTE(0x80, 67, 0), NOTE(0x80, 72, 0),
                                         NOTE(0x83, 40, 0)};
        ok = in_n == 5;
        for (i = 0; i < 5 && ok; i++)
            ok = in_pkt[i] == want[i] && in_src[i] == BLE_MSRC;
    }
    check("release: a note-off for each note it left on (ch 1 60 64 67 72, ch 4 40), source 3", ok && !ble_release);

    check("reconnect", connect() && hw.conn_on);
    c_events(2);
    in_n = 0;
    {
        static const uint8_t p[] = {0x80, 0x81, 0x90, 61, 100};
        midi_write(p, sizeof p);
    }
    tick(2);
    ble_midi_set(0);
    c_events(2);
    check("OFF from the menu while connected: the link ended, no advertising", !hw.conn_on && !hw.adv_on);
    tick(2);
    check("... and its note ended", in_n == 2 && in_pkt[1] == NOTE(0x80, 61, 0) && in_src[1] == BLE_MSRC);

    printf("%s\n", fails ? "Bluetooth MIDI: FAILED" : "Bluetooth MIDI: all passed");
    return fails != 0;
}
