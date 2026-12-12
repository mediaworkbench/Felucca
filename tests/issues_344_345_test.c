/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Host tests for GitHub #344 (USER save: a pattern that will not fit is left out, the sound saved; this fork)
 * and #345 (external MIDI clock tempo: 24-clock window, 0.5 % gate, EMA 7:1). */
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

/* the sound is in slot 0 without a pattern: SAVED, then the warning */
static int saved_no_pat(int e0)
{
    int ok = up_used(0) && !up_has_pat(0) && up_value(up_rec(0), P_E0) == e0 && ui.msg_t && !strncmp(ui.msg, "SAVED", 5) &&
             str_eq(ui.msg2, "PATTERN NOT SAVED");
    frames(1100);                                  /* the first message over (~1 s): the warning on screen */
    return ok && msg_is("PATTERN NOT SAVED") && text_w(&AF_M, ui.msg) <= HEAD_MSG_W;
}

static int issue344_no_room(void)
{
    int bad = 0;
    track_t *t;
    uint32_t i;

    ui_power_on();
    t = &trk[0];
    t->p[P_SLEN] = 32;
    t->p[P_E0] = 7;
    t->step[20].time = ST_NOTE;
    t->step[20].n = 1;
    t->step[20].note[0] = 60;
    press(B_SAVE);
    press(B_OCTUP);
    press(B_OCTUP);
    bad += check("#344 LEN 32 with step 21: the sound saved, PATTERN NOT SAVED",
                 saved_no_pat(7));

    ui_power_on();
    t = &trk[0];
    t->p[P_SLEN] = 16;
    t->p[P_E0] = 7;
    t->step[0].time = ST_NOTE;
    t->step[0].n = 3;
    t->step[0].note[0] = 60;
    t->step[0].note[1] = 64;
    t->step[0].note[2] = 67;
    press(B_SAVE);
    press(B_OCTUP);
    press(B_OCTUP);
    bad += check("#344 chord (3 notes): the sound saved, PATTERN NOT SAVED",
                 saved_no_pat(7));

    ui_power_on();
    t = &trk[0];
    t->p[P_SLEN] = 16;
    t->p[P_E0] = 7;
    motion_clear(t);
    motion_set_event(t, 0, P_REV, 40);
    press(B_SAVE);
    press(B_OCTUP);
    press(B_OCTUP);
    bad += check("#344 automation event: the sound saved, PATTERN NOT SAVED",
                 saved_no_pat(7));

    ui_power_on();
    t = &trk[0];
    t->p[P_SLEN] = 16;
    t->p[P_E0] = 7;
    for (i = 0; i < 16u; i++) {
        t->step[i].time = ST_NOTE;
        t->step[i].n = 1;
        t->step[i].note[0] = (uint8_t)(48u + i);
    }
    press(B_SAVE);
    press(B_OCTUP);
    press(B_OCTUP);
    bad += check("#344 16 mono steps fit: SAVED, pattern kept",
                 up_used(0) && up_value(up_rec(0), P_E0) == 7 &&
                 up_has_pat(0) && !ui.msg2[0] &&
                 (msg_is("SAVED U01") || (ui.msg_t && ui.msg[0] == 'S')));

    ui_power_on();
    song.sel = 3;                                  /* DRUM: two notes recorded on a step are two lanes of the grid */
    t = &trk[3];
    t->step[0].time = ST_NOTE;
    t->step[0].n = 2;
    t->step[0].note[0] = 36;
    t->step[0].note[1] = 42;
    up_ui(2, 0);
    bad += check("#344 DRUM, kick + hat on a step: fits, the grid kept, no warning",
                 drum_track(t) && up_used(0) && up_rec(0)->ver == UP_VER_GRID &&
                 up_rec(0)->note[0] == step_lanes(&t->step[0]) && !ui.msg2[0]);

    up_ui(2, 0);                                   /* a chord over a slot that held a pattern: no stale one */
    song.sel = 0;
    t = &trk[0];
    t->step[0].time = ST_NOTE;
    t->step[0].n = 2;
    t->step[0].note[0] = 60;
    t->step[0].note[1] = 64;
    up_ui(2, 0);
    bad += check("#344 ..over a slot with a pattern: the new sound, the old pattern gone",
                 up_used(0) && up_rec(0)->engine == t->eng_req && !up_has_pat(0) && str_eq(ui.msg2, "PATTERN NOT SAVED"));

    return bad;
}

static void clock_pulses(uint32_t *ms, uint32_t n, uint32_t step)
{
    uint32_t i;
    for (i = 0; i < n; i++, *ms += step)
        midi_clock_pulse(*ms);
}

static int issue345_clock_filter(void)
{
    int bad = 0;
    uint32_t ms, w, i, beat0, diff;
    track_t *t = &trk[0];

    ui_power_on();
    song.g[G_CLOCK] = 1;
    midi_beat_samples = 0;
    memset(&midi_clock, 0, sizeof midi_clock);
    ms = 1000u;
    clock_pulses(&ms, 25u, 25u);                   /* 100 BPM, one quarter */
    bad += check("#345 first quarter at 100 BPM publishes 26460", midi_beat_samples == 26460u);

    beat0 = midi_beat_samples;
    for (w = 0; w < 8u; w++) {                     /* ±1 ms jitter around 25 ms (still 100 BPM) */
        for (i = 0; i < 24u; i++) {
            midi_clock_pulse(ms);
            ms += (i & 1u) ? 24u : 26u;
        }
    }
    diff = midi_beat_samples > beat0 ? midi_beat_samples - beat0 : beat0 - midi_beat_samples;
    bad += check("#345 ±1 ms jitter: beat stays within 0.5 % (gate)",
                 diff * 200u < beat0 || diff == 0u);

    for (w = 0; w < 40u; w++)                      /* 50 BPM: EMA settles near 52920 */
        clock_pulses(&ms, 24u, 50u);
    bad += check("#345 large drop to 50 BPM: beat follows (EMA)",
                 midi_beat_samples > 52920u - 400u && midi_beat_samples < 52920u + 400u);

    /* musical advance still one 16th per six clocks, independent of tempo publish */
    memset(&midi_clock, 0, sizeof midi_clock);
    midi_beat_samples = 0;
    song.playing = 1;
    t->seq_idx = 0;
    t->p[P_SDIV] = 2;
    t->p[P_SLEN] = 16;
    ms = 5000u;
    midi_clock_pulse(ms);                          /* start pulse bookkeeping */
    ms += 21u;
    for (i = 0; i < 6u; i++, ms += 21u) {
        midi_clock_pulse(ms);
        (void)midi_clock_advance(ms);
    }
    bad += check("#345 six clocks still advance GRID/4 (sync path untouched)",
                 midi_clock.pos == MIDI_CLOCK_GRID / 4u);

    song.g[G_CLOCK] = 0;
    midi_beat_samples = 0;
    song.playing = 0;
    return bad;
}

int main(void)
{
    int bad = issue344_no_room() + issue345_clock_filter();
    printf("%s\n", bad ? "ISSUES #344/#345 TEST FAILED" : "issues #344/#345 tests passed");
    return bad != 0;
}
