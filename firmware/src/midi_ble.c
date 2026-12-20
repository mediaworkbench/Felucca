/* SPDX-License-Identifier: GPL-3.0-only
 * Part of Felucca: free software under the GNU General Public License, version 3 only (see LICENSE) */
/* Bluetooth MIDI (FELUCCA_BLE, off by default): the FM-1 as a BLE-MIDI peripheral that a computer or a phone connects
 * to, beside USB and TRS. The stack is Henri David's from Optimist, as fm1-base carries it (ble/, GPL-3.0-only OR
 * MPL-2.0, kept as fm1-base 3a13209 has it; ble/README.md): no JieLi library, no task, no OS. It runs in the radio's two
 * interrupts (IRQ 45 event, IRQ 29 RX, priority 2: below ALNK0 and TIMER5, so it never delays a render or the scan) and
 * talks to the rest through single-producer rings:
 *   in   ble_app_midi_in (the BLE interrupts) decodes a central's writes into USB-MIDI packets, channel messages only,
 *        into ble_in_q; ble_midi_poll (TIMER5, 2 kHz, as uart_midi_poll) moves them into midi_in_q as source 3, so
 *        seq.c events_block plays them as it plays USB's and TRS's (MIDI IN, T1..T4 CHANNEL). Nothing else: no clock or
 *        transport (CLOCK has no Bluetooth source yet), no SysEx (the editor and updates stay on USB). Their time is
 *        when the tick moved them (the BLE-MIDI timestamps are not used yet: a connection interval's bunching stays).
 *   out  every midi_out_event (seq.c: the FM-1's notes, aftertouch; ui_input.c: the mod wheel's CC) goes to USB as
 *        before and, while a central has the MIDI notifications on, into ble_out_q; the stack packs them into
 *        notifications at the next connection event, with BLE-MIDI timestamps. (The audio ISR and the main loop both
 *        produce, as they do for usb.c's midi_out_q: a CC from the main loop that the render preempts at that instant
 *        can be lost, never corrupt the ring.)
 * MENU > MIDI > BLUETOOTH (menu_items.c, ui.c PREF_BLE_ON: fork_prefs bit 3, 0 = OFF in every older setting): OFF from
 * boot = the radio never started (no RF register written). ON: started after the splash (main.c; not when the last boot
 * crashed in its first 30 s) or when the menu turns it ON, then advertising as "Felucca XXXX". OFF after that: advertising stopped, a central let go, the notes
 * it left sounding ended. The radio is calibrated at every start by felucca-bsp's own measurement (chip/fm1_rf_cal.h),
 * so nothing stored is read. Beside MENU > SYSTEM > 2ND CORE too, as Guru-600 1.7 runs its radio beside its second core
 * (github.com/MarcGoudy/guru-600, src/radio_guru.c, GPL-3.0): the radio is core 0's alone (its interrupts, the main loop;
 * core 1 only renders the parts the audio ISR hands it, waiting from RAM, and is never busy under a flash write:
 * fm1_cpu1.h), the supplies are M-VAVE's own (main.c fm1_cstart: VDC14, SYSVDD and, in a FELUCCA_BLE build, the rest of
 * its power setup, fm1_power_stock), and the radio's first start is held silent (ble_quiet below). No pairing
 * (BLE_SMP_LEGACY 0: macOS and iOS connect without), no central role (connecting out to devices), one link. */
#define BLE_DEVICE_NAME "Felucca"                     /* "Felucca XXXX", XXXX the address's last four hex digits */
#define BLE_NAME_SEP " "
#define BLE_BARRIER() RING_PUBLISH()
#ifndef BLE_LL_TX_RING
#define BLE_LL_TX_RING 512u                           /* the link layer's L2CAP ring (1024 in ble_cfg.h): two full ATT
                                                       * frames still fit, its check; 512 B of RAM back (the headroom) */
#endif
#ifndef BLE_DIAG
#define BLE_DIAG 0                                    /* the link layer's counters and rings (2.4 KB of RAM): off */
#endif
#include "ble/ble_stack.c"

#define BLE_MSRC 3u                                   /* midi_in_source: 1 USB, 2 TRS, 3 Bluetooth */
#define BMQ 64u
#ifndef BLE_POOL
#define BLE_POOL __attribute__((section(".pool")))   /* (the rings and the held notes, 1 KB: in the pool, RAM's headroom) */
#endif
static uint32_t ble_in_q[BMQ] BLE_POOL, ble_out_q[BMQ] BLE_POOL;
static uint16_t ble_out_ms[BMQ] BLE_POOL;             /* (fm1_ms's low 16 bits: BLE-MIDI keeps 13) */
static volatile uint32_t bmi_w, bmi_r, bmo_w, bmo_r;
static volatile uint8_t ble_out_on;                   /* a central has the MIDI notifications on */
static volatile uint8_t ble_release;                  /* the link is gone or OFF: end the notes it left (TIMER5) */
static uint8_t ble_was_conn;                          /* (the BLE interrupts') */
static uint8_t ble_on;                                /* advertising or connected (the menu's ON, the radio up) */
static volatile uint8_t ble_up;                       /* the radio and the stack started (once per boot; TIMER5 reads it) */
/* the radio's first start (ble_radio_start) and 1 s from it: its calibration draws ~500 ms of high current, and what is
 * read from the flash meanwhile can come back wrong (fm1-base radio.c radio_quiet; Guru-600 1.7 holds its render and
 * its timer so). Meanwhile the audio ISR writes silence (audio.c: no render, nothing read from the flash, no job for core
 * 1) and TIMER5 only counts fm1_ms (timer5.c: no scan, USB, TRS or Bluetooth in): the sequencer pauses that second.
 * Once per power-on: OFF / ON again start nothing */
#define BLE_QUIET_MS 1000u
static volatile uint8_t ble_quiet;
static uint32_t ble_quiet_t0;
static uint8_t ble_held[16][16] BLE_POOL;             /* the notes the central has on, a bit each (TIMER5's) */
static volatile uint32_t ble_in_lost;                 /* (ble_in_q full: the console) */

BLE_API void ble_app_state(void)                      /* the BLE interrupts (or the main loop with them held) */
{
    uint8_t c = (uint8_t)ble_connected();
    ble_out_on = (uint8_t)ble_midi_ready();
    if (!ble_out_on)
        bmo_r = bmo_w;                                /* nothing waits for a central that does not listen */
    if (ble_was_conn && !c)
        ble_release = 1;                              /* its notes are not ended by a note-off that never comes */
    ble_was_conn = c;
}

BLE_API int ble_app_midi_peek(uint32_t *pkt, uint32_t *t_ms)
{
    if (bmo_r == bmo_w)
        return 0;
    RING_PUBLISH();                                   /* (the slot read after the index: the audio ISR fills it) */
    *pkt = ble_out_q[bmo_r % BMQ];
    *t_ms = (fm1_ms & ~0xFFFFu) | ble_out_ms[bmo_r % BMQ];
    if (*t_ms > fm1_ms)
        *t_ms -= 1u << 16;                             /* (queued before fm1_ms's low half wrapped) */
    return 1;
}

BLE_API void ble_app_midi_pop(void)
{
    RING_PUBLISH();
    bmo_r++;
}

/* a central's message (cable 0, as USB's), the BLE interrupts: channel messages whose CIN matches their status, as
 * usb.c's ep1 parser takes them */
BLE_API void ble_app_midi_in(uint32_t pkt, uint16_t ts, uint16_t last_ts)
{
    uint32_t cin = pkt & 15u, st = (pkt >> 8) & 0xFFu;
    (void)ts, (void)last_ts;
    if (!ble_on || cin < 8u || cin > 0xEu || (st >> 4) != cin || ((pkt >> 16) & 0x80u) || (pkt & 0x80000000u))
        return;
    if (bmi_w - bmi_r >= BMQ) {
        ble_in_lost++;
        return;
    }
    ble_in_q[bmi_w % BMQ] = pkt & ~0xF0u;
    RING_PUBLISH();
    bmi_w++;
}

static void ble_midi_out(uint32_t pkt)                /* the audio ISR (or the main loop): to a listening central */
{
    if (!ble_out_on || bmo_w - bmo_r >= BMQ)
        return;
    ble_out_q[bmo_w % BMQ] = pkt;
    ble_out_ms[bmo_w % BMQ] = (uint16_t)fm1_ms;
    RING_PUBLISH();
    bmo_w++;
}
/* usb.c's midi_out_event, and the same to Bluetooth: every caller below (seq.c, ui_input.c) sends to both */
static void midi_out_both(uint32_t pkt)
{
    midi_out_event(pkt);
    ble_midi_out(pkt);
}
#define midi_out_event midi_out_both

static void ble_note_seen(uint32_t pkt)               /* the notes the central has on, to end them if it goes */
{
    uint32_t st = (pkt >> 8) & 0xF0u, ch = (pkt >> 8) & 15u, n = (pkt >> 16) & 0x7Fu;
    if (st == 0x90u && ((pkt >> 24) & 0x7Fu))
        ble_held[ch][n >> 3] |= (uint8_t)(1u << (n & 7u));
    else if (st == 0x80u || st == 0x90u)
        ble_held[ch][n >> 3] &= (uint8_t)~(1u << (n & 7u));
}

static int ble_in_room(void) { return mi_w - mi_r < MQ - 8u; }   /* (8 slots kept for TRS, as usb.c ep1_rx keeps them;
                                                                  * a full midi_in_q would panic every track) */

static void ble_notes_end(void)                       /* a note-off for each note the central left on (more next tick) */
{
    uint32_t ch, b, n;
    for (ch = 0; ch < 16u; ch++)
        for (b = 0; b < 16u; b++)
            while (ble_held[ch][b]) {                 /* (TIMER5: a byte of 8 notes at a time, empty ones skipped) */
                for (n = 0; !(ble_held[ch][b] & (1u << n)); n++)
                    ;
                if (!ble_in_room() || !midi_enqueue(8u | (0x80u | ch) << 8 | (b * 8u + n) << 16, BLE_MSRC))
                    return;
                ble_held[ch][b] &= (uint8_t)~(1u << n);
            }
    ble_release = 0;
}

static void ble_midi_poll(void)                       /* TIMER5, 2 kHz: Bluetooth in -> midi_in_q */
{
    while (bmi_r != bmi_w && ble_in_room()) {
        uint32_t pkt;
        RING_PUBLISH();
        pkt = ble_in_q[bmi_r % BMQ];
        if (!midi_enqueue(pkt, BLE_MSRC))
            return;
        ble_note_seen(pkt);
        RING_PUBLISH();
        bmi_r++;
    }
    if (ble_release && bmi_r == bmi_w)
        ble_notes_end();                              /* (after what the central sent before it went) */
}

/* the address: static random (Core Vol 6 Part B 1.3.2.1, the top two bits 11), the same at every power-on, from the
 * flash's factory unique ID (fm1_flash.h fl_uid; felucca.c sets FL_UID with FELUCCA_BLE): a Mac or phone finds the same
 * device again. Without one (no flash, or a part that reads all 0 / FF): a random one, new at each power-on */
#if FELUCCA_FLASH
static uint8_t flash_ok;                              /* (storage_hw.c: the JEDEC id matched) */
static int fl_uid(uint8_t *dst);                      /* (fm1_flash_api.h, after this file) */
#endif
static void ble_addr_make(uint8_t a[6])
{
    uint32_t g = 0x9E3779B9u, h = 0x811C9DC5u, any = 0;
#if FELUCCA_FLASH
    uint32_t i;
    uint8_t u[16];
    if (flash_ok && !fl_uid(u))
        for (i = 0; i < 16u; i++) {
            g = (g ^ u[i]) * 2246822519u;
            h = (h ^ u[i]) * 16777619u;
            any |= (u[i] != u[0]);
        }
#endif
    if (!any) {
        (void)ble_hw_addr(a);                         /* (the engine's random generator: random static) */
        return;
    }
    a[0] = (uint8_t)h;
    a[1] = (uint8_t)(h >> 8);
    a[2] = (uint8_t)(h >> 16);
    a[3] = (uint8_t)g;
    a[4] = (uint8_t)(g >> 8);
    a[5] = (uint8_t)((g >> 16) | 0xC0u);
    if ((a[0] & a[1] & a[2] & a[3] & a[4] & (a[5] | 0xC0u)) == 0xFFu)
        a[0] = 0xFE;                                  /* (the random part may be neither all ones */
    else if (!(a[0] | a[1] | a[2] | a[3] | a[4] | (a[5] & 0x3Fu)))
        a[0] = 1;                                     /*  nor all zeros) */
}

/* the radio's start-up records the calibration does not measure: the SDK board's crystal load and PA bias, as fm1-base's
 * device/bt_own.c gives them (RF-CALIBRATION.md §3.1, §3.3, §3.4 there); 187 (the BT trims) measured, fm1_rf_cal_on */
static const struct ble_rf_trims BLE_TRIMS = {{0x0B, 0x0B}, {1, 7, 4, 7, 11, 1, 7}, {0}, {0}};

/* the radio, its calibration and the stack, the first time BLUETOOTH is ON (main loop, the interrupts on: the crystal
 * ramp runs from RAM with them off, fm1_ble_rf.h). The two BLE interrupts stay held: the caller lets them go */
static void ble_radio_start(void)
{
    uint8_t a[6];
    ble_addr_make(a);
    ble_init(a, 1);
    ble_quiet_t0 = fm1_ms;
    RING_PUBLISH();                                   /* (its start before the hold: TIMER5 reads both) */
    ble_quiet = 1;                                    /* silence from the next half buffer, before the radio draws */
    fm1_rf_cal_on = 1;                                /* (our own measurement, not a stored record) */
    ble_hw_wl82_start(&BLE_TRIMS);
    ble_up = 1;
}

/* TIMER5, every tick, after fm1_ms: 1 while the radio's first start holds (above), its end 1 s after it began and not
 * before the start returned */
static int ble_quiet_poll(void)
{
    if (ble_quiet && ble_up && fm1_ms - ble_quiet_t0 >= BLE_QUIET_MS)
        ble_quiet = 0;
    return ble_quiet;
}

/* MENU > MIDI > BLUETOOTH (menu_items.c menu_put) and main.c at power-on, main loop. ON: advertise (the radio started
 * the first time). OFF: stop advertising, or ask a connected central to go (LL_TERMINATE_IND), and end what it left on.
 * With or without the second core */
static void ble_midi_set(uint32_t on)
{
    on = on != 0u;
    if (on == ble_on)
        return;
    fm1_ble_irqs_hold(1);
    if (on && !ble_up)
        ble_radio_start();
    ble_on = (uint8_t)on;
    ble_enable((int)on);
    if (!on)
        ble_release = 1;
    fm1_ble_irqs_hold(0);
}

static void ble_midi_attach(void)                     /* main.c, before fm1_guard_lock_top: the two vectors, held */
{
    ble_hw_wl82_attach();
}
