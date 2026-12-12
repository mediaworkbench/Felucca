/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Host tests for GitHub #344 (USER save: a pattern that will not fit is left out, the sound saved; this fork)
 * and #345 (external MIDI clock tempo: steady under jitter, a change followed at once; midi_tempo_window). */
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
    bad += check("#345 ±1 ms jitter: beat stays within 0.5 %",
                 diff * 200u < beat0 || diff == 0u);

    for (w = 0; w < 40u; w++)                      /* 50 BPM: EMA settles near 52920 */
        clock_pulses(&ms, 24u, 50u);
    bad += check("#345 large drop to 50 BPM: beat follows",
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

/* this fork's tempo filter: clocks at bpm with jitter +-j ms (whole ms stamps, as fm1_ms), from *t on; lost: the
 * clock left out (0 none). Returns the tempo updates, *jump the largest step and *late the last clock more than 1 %
 * off, in ms from the start */
static uint32_t tf_rnd;
static uint32_t tf_run(double *t, double bpm, uint32_t beats, int j, uint32_t lost, double *jump, double *late)
{
    uint32_t i, n = 0, was = midi_beat_samples;
    double t0 = *t, want = FS * 60.0 / bpm;
    *jump = *late = 0;
    for (i = 1; i <= beats * 24u; i++) {
        *t += 2500.0 / bpm;
        tf_rnd = tf_rnd * 1664525u + 1013904223u;
        if (i == lost)
            continue;
        midi_clock_pulse((uint32_t)(*t + j * ((tf_rnd >> 16) / 32768.0 - 1.0)));
        if (was && midi_beat_samples != was) {
            double d = fabs((double)midi_beat_samples / was - 1.0);
            n++;
            *jump = d > *jump ? d : *jump;
        }
        was = midi_beat_samples;
        if (fabs(was / want - 1.0) > 0.01)
            *late = *t - t0;
    }
    return n;
}

static void tf_reset(uint32_t seed)
{
    midi_beat_samples = 0;
    memset(&midi_clock, 0, sizeof midi_clock);
    tf_rnd = seed * 7919u + 1u;
}

static int tempo_filter(void)
{
    static const struct { double a, b, beats; } C[] = {     /* from, to, within 1 % after at most this many beats */
        {120, 100, 2}, {120, 140, 2}, {70, 140, 6}, {140, 70, 6}, {60, 240, 10}, {240, 40, 10}, {120, 125, 10}, {120, 121, 1}};
    int bad = 0, ok;
    uint32_t k, s, n, most;
    double t, jump, late, worst, end;
    char l[96];

    ui_power_on();
    song.g[G_CLOCK] = 1;
    for (k = 0; k < sizeof C / sizeof C[0]; k++) {
        worst = end = 0;
        for (s = 0; s < 40u; s++) {
            tf_reset(s);
            t = 1000;
            tf_run(&t, C[k].a, 16, 1, 0, &jump, &late);
            tf_run(&t, C[k].b, 64, 1, 0, &jump, &late);
            worst = late > worst ? late : worst;
            late = fabs(midi_beat_samples / (FS * 60.0 / C[k].b) - 1.0);
            end = late > end ? late : end;
        }
        snprintf(l, sizeof l, "tempo %.0f -> %.0f, +-1 ms: 1 %% in %.1f s, then %.2f %% off", C[k].a, C[k].b, worst / 1000.0, end * 100.0);
        bad += check(l, worst <= C[k].beats * 60000.0 / C[k].b && end < 0.003);
    }
    for (k = 0; k < 4u; k++) {
        static const double B[] = {40, 70, 120, 240};
        most = 0;
        worst = 0;
        for (s = 0; s < 40u; s++) {
            tf_reset(s);
            t = 1000;
            tf_run(&t, B[k], 8, 1, 0, &jump, &late);
            n = tf_run(&t, B[k], 128, 1, 0, &jump, &late);
            most = n > most ? n : most;
            worst = jump > worst ? jump : worst;
        }
        snprintf(l, sizeof l, "tempo steady %.0f, +-1 ms, 128 beats: %u updates at most, by %.2f %%", B[k], (unsigned)most, worst * 100.0);
        bad += check(l, most <= 4u && worst < 0.006);
    }
    for (ok = 1, s = 1; s <= 24u; s++) {
        tf_reset(s);
        t = 1000;
        tf_run(&t, 120, 8, 0, 0, &jump, &late);
        ok &= tf_run(&t, 120, 32, 0, 100u + s, &jump, &late) == 0u;
    }
    bad += check("tempo 120, one clock lost (each of a beat's 24): it stays", ok);

    tf_reset(1);                                   /* played at 120, then 100: each step's phase kept, none skipped */
    song.playing = 1;
    t = 1000;
    tf_run(&t, 120, 8, 1, 0, &jump, &late);
    k = midi_clock.pos;
    tf_run(&t, 100, 8, 1, 0, &jump, &late);
    bad += check("tempo change while playing: the musical position is the clocks' alone", midi_clock.pos - k == 8u * MIDI_CLOCK_GRID);
    song.playing = 0;
    song.g[G_CLOCK] = 0;
    midi_beat_samples = 0;
    return bad;
}

int main(void)
{
    int bad = issue344_no_room() + issue345_clock_filter() + tempo_filter();
    printf("%s\n", bad ? "ISSUES #344/#345 TEST FAILED" : "issues #344/#345 tests passed");
    return bad != 0;
}
