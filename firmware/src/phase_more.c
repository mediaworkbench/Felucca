/* SPDX-License-Identifier: GPL-3.0-only
 * Part of Felucca: free software under the GNU General Public License, version 3 only (see LICENSE)
 * Copyright (C) 2026 isod89 (3dSam): SOFT KEYS .. RESO BASS, SLOOP's PHASE sounds (github.com/isod89/sloop-fm1 at bac9c05) */
/* This fork: PHASE's presets after its six (FELUCCA_PHASEX). PHASE is Felucca-Engines' (MIT, ../engines/src/eng_phase.c),
 * which keeps its six as they are: engine 2 is ENG_PHASE_X, the same engine with a longer list. Every field but the
 * presets is ENG_PHASE's (tests/phasex_test.c checks it field by field, so an upstream change of PHASE's controls shows).
 *
 * 11 more, keys, pads and synths first (category.c):
 * - SLOOP's 5 (GPL-3.0, its eng_phase.c: CZ BASS, SOFT KEYS, CZ LEAD, CZ PAD, CZ RESO), their values as they are,
 *   renamed: SOFT KEYS, PD PAD, PD LEAD, RESO TRI, RESO BASS. CZ BASS's glide and 2 octaves down (its XP) are not a
 *   preset's here: it plays where the notes are.
 * - 6 after Ravel's CZ tones (De-Pattern's Ravel_FM1 at 62626d9, GPL-3.0, firmware/app/rv_presets.c: CZ BELL, FOAM,
 *   CZ STRINGS, RESO SWEEP, CZ BRASS, CZ BASS), PHASE's way: one envelope moves both the level and DCW (DCW = the knob
 *   + ENV x the envelope), so a tone's DCW and DCA envelopes become one ADSR between them; its waves are PHASE's
 *   (the CZ's eight in its order), its second line DTN's, its vibrato and chorus left to the track. PD BELL (a double
 *   sine against a pulse, the brightness gone at once), FOAM PAD (square and double sine swelling; FOLD's soft edge for
 *   its foam), SOFT STRNG (a detuned square, slow), RESO SWEEP (the saw window's resonance swept by the envelope),
 *   SYN BRASS (a detuned saw opening), PD BASS (saw against square, closing fast, SUB under it). */
#if FELUCCA_PHASEX
static const preset_t PHASE_X_PRESETS[] = {
    /* name, {WAVE, WAVE2, DCW, ENV, DTN, LINE, SUB, FOLD}, {A D S R}, fenv, mono: Felucca-Engines' six as they are */
    {"BRASS", {0, 0, 30, 90, 0, 0, 0, 0}, {8, 70, 90, 40}, 0, 0, FX(0, 20, 20, 40), PAT(6)},
    {"ORGAN", {3, 0, 40, 0, 0, 0, 0, 0}, {0, 127, 127, 30}, 0, 0, FX(0, 40, 0, 30), PAT(6)},
    {"STRING", {0, 4, 50, 40, 12, 0, 0, 0}, {40, 90, 100, 70}, 0, 0, FX(0, 50, 20, 60), PAT(5)},
    {"RESO", {5, 0, 60, 60, 0, 0, 0, 0}, {0, 70, 30, 60}, 0, 0, FX(0, 0, 40, 40), PAT(1)},
    {"BELL", {6, 0, 80, 50, 0, 0, 0, 0}, {0, 95, 0, 90}, 0, 0, FX(0, 0, 30, 70), PAT(7)},
    {"WIRE", {4, 7, 70, 40, 7, 0, 0, 0}, {10, 80, 80, 60}, 0, 0, FX(15, 30, 30, 40), PAT(4)},
    /* this fork: SLOOP's (S) and after Ravel's (R) */
    {"SOFT KEYS", {3, 0, 40, 70, 0, 0, 0, 0}, {0, 80, 20, 50}, 0, 0, FX(0, 35, 14, 28), PAT(6)},       /* S */
    {"PD BELL", {3, 3, 24, 80, 7, 0, 0, 0}, {0, 92, 0, 85}, 0, 0, FX(0, 10, 30, 50), PAT(7)},          /* R CZ BELL */
    {"PD PAD", {1, 4, 45, 30, 14, 0, 0, 0}, {70, 90, 115, 85}, 0, 0, FX(0, 50, 20, 60), PAT(5)},      /* S CZ PAD */
    {"FOAM PAD", {1, 4, 15, 75, 0, 0, 0, 20}, {55, 90, 115, 75}, 0, 0, FX(0, 30, 40, 45), PAT(5)},    /* R FOAM */
    {"SOFT STRNG", {1, 0, 25, 40, 12, 0, 0, 0}, {45, 90, 118, 75}, 0, 0, FX(0, 60, 20, 60), PAT(5)},  /* R CZ STRINGS */
    {"RESO SWEEP", {5, 0, 20, 100, 0, 0, 0, 0}, {20, 85, 90, 60}, 0, 0, FX(0, 20, 30, 45), PAT(5)},   /* R RESO SWEEP */
    {"PD LEAD", {0, 0, 70, 60, 6, 0, 0, 0}, {2, 70, 110, 30}, 0, 1, FX(0, 10, 25, 25), PAT(4)},       /* S CZ LEAD */
    {"SYN BRASS", {0, 0, 12, 85, 6, 0, 0, 0}, {10, 70, 100, 40}, 0, 0, FX(0, 25, 15, 30), PAT(6)},    /* R CZ BRASS */
    {"RESO TRI", {6, 0, 80, 90, 0, 0, 0, 0}, {0, 70, 60, 40}, 0, 0, FX(0, 10, 25, 30), PAT(13)},      /* S CZ RESO */
    {"RESO BASS", {5, 0, 36, 70, 0, 0, 72, 0}, {0, 64, 64, 22}, 0, 1, FX(5, 0, 0, 4), PAT(2)},        /* S CZ BASS */
    {"PD BASS", {0, 2, 10, 90, 2, 0, 40, 0}, {0, 60, 95, 25}, 0, 1, FX(0, 0, 10, 10), PAT(2)},        /* R CZ BASS */
};
_Static_assert(NELEM(PHASE_X_PRESETS) == 6u + 11u, "PHASE: its six, then this fork's 11");

static const engine_t ENG_PHASE_X = {
    .name = "PHASE",
    .page_title = {"PHS", "LINE"},
    .edit = {
        {"WAVE", F_ENUM, 0, 7, 0, N_PD_WAVE, 0},
        {"WAVE2", F_ENUM, 0, 8, 0, N_PD_WAVE2, 0},
        {"DCW", F_PCT, 0, 127, 60, 0, 0},
        {"ENV", F_PCT, 0, 127, 64, 0, 0},
        {"DTN", F_INT, 0, 127, 0, 0, "ct"},
        {"LINE", F_ENUM, 0, 1, 0, N_PD_LINE, 0},
        {"SUB", F_PCT, 0, 127, 0, 0, 0},
        {"FOLD", F_PCT, 0, 127, 0, 0, 0},       /* 0 = off */
    },
    .presets = PHASE_X_PRESETS,
    .npresets = NELEM(PHASE_X_PRESETS),
    .note_on = phase_note_on,
    .render = phase_render,
    .keep = 0x30,                /* FOLD's DC blocker: a retrigger does not restart it */
    .knob = {P_E2, P_E3, P_E4, P_REL},
};
#define ENG_PHASE_PLAYS ENG_PHASE_X
#else
#define ENG_PHASE_PLAYS ENG_PHASE
#endif
