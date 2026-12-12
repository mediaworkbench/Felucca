/* SPDX-License-Identifier: GPL-3.0-only
 * Adapted from MIDI clock contributions by ChanceTheMaker and keremimo (2026).
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Audio ISR state. Input timestamps keep USB/TRS jitter outside the render loop.
 * pos/rendered use fixed musical units (GRID per quarter), independent of BPM.
 * Sequencers/ARPs convert those units with fractional carries; tempo changes
 * cannot change the clock's accumulated musical phase. */
static struct {
    uint32_t pos, rendered, last_ms, start_ms, interval_ms;
    uint32_t pulse_units, interp_q8, tempo_ms;
    uint8_t mode, have_pulse, tempo_valid, tempo_n;
    uint32_t tempo_sum;                            /* midi_tempo_window: ms of the tempo_cnt windows added up */
    uint16_t tempo_odd;                            /* .. the last window when it was off the tempo, else 0 */
    uint8_t tempo_cnt;
} midi_clock;

static __attribute__((noinline)) void midi_clock_transport(uint32_t status, uint32_t ms)
{
    if (status == 0xFAu) {                         /* Start: step zero */
        midi_clock.pos = midi_clock.rendered = 0;
        midi_clock.have_pulse = midi_clock.tempo_valid = 0;
        midi_clock.interval_ms = 0;
        midi_clock.start_ms = ms;
        seq_start();
    } else if (status == 0xFBu) {                  /* Continue: preserve the step */
        midi_clock.pos = midi_clock.rendered;
        midi_clock.have_pulse = midi_clock.tempo_valid = 0;
        midi_clock.interval_ms = 0;
        midi_clock.start_ms = ms;
        if (!song.playing)
            motion_begin();
        song.playing = 1;
    } else if (status == 0xFCu) {
        seq_stop();
    }
}

static uint32_t midi_clock_scale(uint32_t value, uint32_t new_period, uint32_t old_period)
{
    return (uint32_t)(((uint64_t)value * new_period + old_period / 2u) / old_period);
}

static uint32_t midi_clock_period(uint32_t quarter, uint32_t div)
{
    return div < 6u ? quarter / DIV_DEN[div] : div < 10u ? quarter << (div - 5u) : quarter / DIV_DEN[div % 6u];
}

static uint32_t midi_clock_scale_phase(uint32_t value, uint32_t new_period, uint32_t old_period, midi_grid_t *grid)
{
    uint64_t phase = (uint64_t)value * MIDI_CLOCK_GRID + grid->remainder;
    phase = (phase * new_period + old_period / 2u) / old_period;
    grid->remainder = (uint32_t)(phase % MIDI_CLOCK_GRID);
    return (uint32_t)(phase / MIDI_CLOCK_GRID);
}

/* The external clock's tempo from its windows of six clocks (a quarter of a beat, dt ms): the new beat in samples, or
 * 0: the tempo stays. This fork, for upstream 1.8.5's (#345: a 24-clock window, a 0.5 % gate, EMA 7:1), which took ~13 s
 * from 120 to 100 BPM and stopped up to 0.5 % off. Timestamps are whole ms and TRS clocks jitter by one or two, and a
 * tempo that follows them zippers the delay and the synced LFOs, so a difference is taken in one of two ways:
 *   a window more than 5 ms off the tempo: a change when the next one is too, the same way: the two's mean at once
 *   (half a beat; one alone is a lost or a doubled clock: ignored, and not added up);
 *   less: jitter, unless it adds up: 4 beats or more (16 windows) over 7 ms off: their mean. 16 beats within it: anew.
 * The first tempo is the first whole beat's. (dt <= 400, the beat <= 70560, 64 windows: the products fit 31 bits.) */
#define TEMPO_JUMP_MS 5
#define TEMPO_DRIFT_MS 7
static uint32_t midi_tempo_window(uint32_t dt)
{
    int32_t off = (int32_t)(dt * (uint32_t)FS) - (int32_t)(midi_beat_samples * 250u);   /* 1/FS ms */
    uint32_t odd = midi_clock.tempo_odd, beat = 0;
    midi_clock.tempo_odd = 0;
    if (midi_beat_samples && (off > TEMPO_JUMP_MS * FS || off < -TEMPO_JUMP_MS * FS)) {
        if (!odd || (odd * (uint32_t)FS > midi_beat_samples * 250u) != (off > 0)) {
            midi_clock.tempo_odd = (uint16_t)dt;
            return 0;
        }
        beat = (uint32_t)FS * (dt + odd) / 500u;
    } else {
        midi_clock.tempo_sum += dt;
        midi_clock.tempo_cnt++;
        if (!midi_beat_samples) {
            if (midi_clock.tempo_cnt < 4u)
                return 0;
        } else {
            off = (int32_t)(midi_clock.tempo_sum * (uint32_t)FS) - (int32_t)(midi_beat_samples * 250u * midi_clock.tempo_cnt);
            if (midi_clock.tempo_cnt < 16u)
                return 0;
            if (off <= TEMPO_DRIFT_MS * FS && off >= -TEMPO_DRIFT_MS * FS) {
                if (midi_clock.tempo_cnt >= 64u)
                    midi_clock.tempo_sum = midi_clock.tempo_cnt = 0;
                return 0;
            }
        }
        beat = (uint32_t)FS * midi_clock.tempo_sum / (250u * midi_clock.tempo_cnt);
    }
    midi_clock.tempo_sum = midi_clock.tempo_cnt = 0;
    return beat;
}

static __attribute__((noinline)) void midi_clock_pulse(uint32_t ms)
{
    if (!midi_clock.tempo_valid) {
        midi_clock.tempo_valid = 1;
        midi_clock.tempo_ms = ms;
        midi_clock.tempo_n = midi_clock.tempo_cnt = 0;
        midi_clock.tempo_sum = midi_clock.tempo_odd = 0;
    } else if (++midi_clock.tempo_n == 6u) {
        uint32_t dt = ms - midi_clock.tempo_ms;
        midi_clock.tempo_ms = ms;
        midi_clock.tempo_n = 0;
        /* Six clocks are a quarter of a beat: 62..375 ms at 240..40 BPM, with room for jitter. Reject gaps and
         * corrupt bursts. */
        if (dt < 56u || dt > 400u) {
            midi_clock.tempo_odd = 0;
        } else {
            uint32_t new_beat = midi_tempo_window(dt);
            if (new_beat) {
                uint32_t old_beat = beat_samples();
                if (song.playing && new_beat != old_beat) {
                    uint32_t i;
                    /* Preserve each track's fractional step phase when the master
                     * changes tempo. The next pulse then lands on its new boundary. */
                    for (i = 0; i < NTRK; i++) {
                        uint32_t div = (uint32_t)trk[i].p[P_SDIV];
                        uint32_t old_period = midi_clock_period(old_beat, div), new_period = midi_clock_period(new_beat, div);
                        if (trk[i].seq_pos < 0x7FFFFFFFu)
                            trk[i].seq_pos = midi_clock_scale_phase(trk[i].seq_pos, new_period, old_period, &midi_seq_grid[i]);
                        if (trk[i].seq_off)
                            trk[i].seq_off = midi_clock_scale(trk[i].seq_off, new_period, old_period);
                        if (trk[i].nd_late)            /* (NUDGE: the latched plays, seq_pos + 1, with the step) */
                            trk[i].nd_late = midi_clock_scale(trk[i].nd_late - 1u, new_period, old_period) + 1u;
                        if (trk[i].nd_early)
                            trk[i].nd_early = midi_clock_scale(trk[i].nd_early - 1u, new_period, old_period) + 1u;
                        div = (uint32_t)trk[i].p[P_ARATE];
                        old_period = midi_clock_period(old_beat, div); new_period = midi_clock_period(new_beat, div);
                        if (trk[i].arp_pos < 0xFFFFFFFu)
                            trk[i].arp_pos = midi_clock_scale_phase(trk[i].arp_pos, new_period, old_period, &midi_arp_grid[i]);
                        if (trk[i].arp_off)
                            trk[i].arp_off = midi_clock_scale(trk[i].arp_off, new_period, old_period);
                    }
                    if (clk_pos != CLK_START)          /* (the metronome's beat as the steps) */
                        clk_pos = midi_clock_scale_phase(clk_pos, new_beat / 4u, old_beat / 4u, &midi_click_grid);
                    beat_pos = midi_clock_scale_phase(beat_pos, new_beat, old_beat, &midi_beat_grid);
                }
                midi_beat_samples = new_beat;
                song.g[G_BPM] = (int16_t)clamp((int32_t)(((uint32_t)FS * 60u + new_beat / 2u) / new_beat), 40, 240);
            }
        }
    }
    if (song.playing) {
        if (!midi_clock.have_pulse) {
            /* Enter a fresh start before later clocks in the same queue are
             * consumed; the start sentinel must not discard their progress. */
            for (uint32_t i = 0; i < NTRK; i++) {
                seq_tick(&trk[i], 0);
                if (trk[i].arp_pos == 0xFFFFFFFu) arp_step(&trk[i], 0, 0);
            }
        }
        if (midi_clock.have_pulse) {
            uint32_t interval = ms - midi_clock.last_ms;
            if (interval >= 8u && interval <= 80u)
                midi_clock.interval_ms = interval;
            midi_clock.pos += MIDI_CLOCK_GRID / 24u;
        }
        midi_clock.have_pulse = 1;
    }
    midi_clock.pulse_units = MIDI_CLOCK_GRID / 24u;
    if (!midi_clock.interval_ms)
        midi_clock.interval_ms = beat_samples() * 1000u / ((uint32_t)FS * 24u);
    midi_clock.interp_q8 = midi_clock.pulse_units * 256u / midi_clock.interval_ms;
    midi_clock.last_ms = ms;
}

static uint32_t midi_clock_advance(uint32_t now)
{
    uint32_t target, elapsed, offset, n;
    if (!midi_clock.have_pulse)
        return 0;
    elapsed = now - midi_clock.last_ms;
    /* Interpolate to the next pulse, never across it before it arrives. */
    if (elapsed > midi_clock.interval_ms)
        elapsed = midi_clock.interval_ms;
    offset = elapsed * midi_clock.interp_q8 >> 8;
    if (offset >= midi_clock.pulse_units)
        offset = midi_clock.pulse_units - 1u;
    target = midi_clock.pos + offset;
    n = (int32_t)(target - midi_clock.rendered) > 0 ? target - midi_clock.rendered : 0u;
    if (n > MIDI_CLOCK_GRID / 2u)
        n = MIDI_CLOCK_GRID / 2u;
    midi_clock.rendered += n;
    return n;
}
