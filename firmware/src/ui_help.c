/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* HELP (1.5, Discussion #156; MENU > SYSTEM > HELP, OFF by default): a short, visual hint per page and per layer, key
 * caps and two or three words, never a screen of text.
 *   a page   entered (a page button, HOME): its hint in the footer's first row for HELP_FRAMES (~2 s; in place of the
 *            steps or the OCT+ / OCT- hint, which come back after), ui_draw.c draw_foot
 *   a layer  while its map shows: a second footer row under the layer's own (ui_layer.c draw_layer)
 * A hint is "[KEYCAP]WORDS" up to three times (gfx.c kc_tag names the keycaps); help_parse splits it for cv_key_row.
 * Pages by their title (a page added later has none until it is written here); HOME, HOME LEVELS and the DRUM grid by
 * what they are. Every hint fits its row with every word (tests/ui_test.c test_help: no word dropped). The setting and
 * the timer: ui.c help_on, help_start (PREF_HELP, ui.help_t) */

static const char H_EDIT[] = "[K1-4]SOUND[EDIT]HOLD: ENGINES";
static const char H_LANES[] = "[K1-4]LANE LEVELS[EDIT]HOLD: MUTES";
static const char H_FMOP[] = "[K1]OPERATOR[SAVE]HOLD: UNDO";
static const struct { const char *title, *hint; } HELP_PAGE[] = {
    {"ENV", "[K1-4]A D S R[ENV]ENV DEST"},
    {"ENV DEST", "[K1-4]ENV AMOUNTS[ENV]ENV"},
    {"VCA", "[K1]ENV GATE ADSR[ENV]NEXT"},
    {"VCA ENV", "[K1-4]A D S R[ENV]ENV"},
    {"LFO", "[K1-4]SHAPE[LFO]HOLD: MOMENTARY"},
    {"LFO 2", "[K1]SYNC TO BPM[LFO]LFO DEST"},
    {"LFO DEST", "[K1-4]LFO AMOUNTS[LFO]MOD"},
    {"MOD", "[K1]SLOT[K2]SOURCE[K3]DEST"},
    {"FX", "[K1-4]SENDS[FX]HOLD: PERFORM"},
    {"SLICER", "[K1]ON[K2]PATTERN[FX]INSERT"},
    {"INSERT", "[K1]TYPE[FX]DRY / WET"},
    {"INSERT 2", "[K1]DRY / WET[FX]DLY"},
    {"DLY", "[K1-4]ALL TRACKS[FX]REVERB"},
    {"REVERB", "[K1]ROOM SPRING HALL[FX]CHORUS"},
    {"CHORUS", "[K1-4]ALL TRACKS[FX]DUCK"},
    {"DUCK", "[K1]SOURCE[K2]DEPTH[FX]FX"},   /* 1.9 (fx.c track_duck) */
    {"SCL", "[K2]SCALE[K3]QUANTIZE[SCL]CHORDS"},
    {"CHORD", "[K1]CHORD[KEYS]ONE FINGER[SCL]SCL"},
    {"EDIT 1", H_EDIT},
    {"EDIT 2", H_EDIT},
    {"FILTER", "[K1]LP BP HP[K2]CUTOFF[EDIT]VOICE"},
    {"RANGE", "[K1]16 8 4 FT[K2]WAVE[EDIT]VOICE"},
    {"OSC 2", "[K1]SUB[K2]64 - 2 FT[EDIT]DRAW"},      /* S1VAV (ui_s1v.c) */
    {"DRAW", "[K1]ON[K3]STEP[K4]ITS LEVEL"},
    {"CHOP", "[K1]AMOUNT[K4]MASK[EDIT]STEPS"},
    {"CHOP STEP", "[K2]SLICE[K3]ON, OFF[EDIT]VOICE"},
    {"PW SYNC", "[K3]B FINE[K4]SYNC A TO B[EDIT]SHAPE"},   /* P600 (eng_p600.c) */
    {"WAVE SHP", "[K1]A SHAPE[K2]B SHAPE[K3]GAIN[EDIT]ENV"},
    {"FLT ENV", "[K1-4]A D S R[EDIT]POLY MOD"},
    {"POLY MOD", "[K1]FENV[K2]OSC B[K3]DEST[EDIT]EXTRAS"},
    {"EXTRAS", "[K1]VINTAGE[K2]KEYS[K3]8, 6 VOICES"},
    {"EXTRAS 2", "[K1]HPF[K4]24, 12 DB[EDIT]VOICE"},
    {"RANGES", "[K1-3]OSC 1 2 3 FT[EDIT]WAVES"},      /* FMINI (eng_fmini.c) */
    {"WAVES", "[K1-3]OSC 1 2 3[K4]NOISE[EDIT]TUNE"},
    {"DETUNE", "[K1]OSC 2[K3]OSC 3[EDIT]MIX"},
    {"OSC MIX", "[K1-3]OSC 1 2 3[K4]NOISE"},
    {"MOD OUT", "[K1]LFO, NOISE[K2]DEST[K3]LP, HP"},
    {"LFO B", "[K1]RATE[K2]DEPTH[K3]DEST[LFO]LFO"},
    {"LANES", H_LANES},
    {"LANES 2", H_LANES},
    {"SLICES", "[K1]SLICE[K2]MOVE[OCT+]SPLIT, JOIN"},
    {"OPERATOR", H_FMOP},
    {"OP ENV", H_FMOP},
    {"OPERATOR 2", H_FMOP},
    {"VOICE", "[K1]POLY, MONO[K2]GLIDE"},
    {"VOICE 2", "[K2]DETUNE[K3]PAN[K4]MUTE"},
    {"VOICE 3", "[K1]SPREAD[K2]AFTERTOUCH F3-C5"},
    {"SONG", "[K1]SECTION[KEYS]A-D[PLAY]SONG"},
    {"USER", "[K1]SLOT[OCT+]SAVE[SAVE]PRESETS"},
    {"PRESETS", "[K2]ENGINE[K3]FAV[K4]LIST"},
    {"PHRASES", "[K1]PHRASE[OCT+]LOAD[SAVE]PROJECT"},
    {"PROJECT", "[K2]ERASE[K3]LOAD[K4]SAVE"},   /* (1.5.5, #199: ERASE; 1.8: LOAD) */
    {"TOOLS", "[K1]CLEAR[K2]INIT, CLEAN[OCT+]DO"},   /* (1.5.5, #190: KNOB 2 on, CLEAN INIT) */
    {"ARP", "[K1]MODE[KEYS]CHORD[ARP]ARP 2"},
    {"ARP 2", "[K3]HOLD[K4]ORDER[ARP]ARP"},   /* (1.8: as its card) */
    {"GENERATE", "[K1-4]THE LINE[ARP]MUTATE"},   /* TB-3PO, a 303 track's ARP (ui_tb3po.c) */
    {"MUTATE", "[K2]AUTO MUTATE[SCL]THE KEY"},
    {"MODEL", "[K2]SEED[K3]HISTORY[ARP]NEXT"},   /* (the lines by number, the last 8) */
    {"SHAPE", "[K1-4]THE NEXT LINE[ARP]NEXT"},    /* MODE ACID, AICD */
    {"FORM", "[K2]FLAIR[K3]TWIST[ARP]PLAY"},
    {"PLAY", "[K1]MORPH[K2]SLIP[ARP]LINK"},
    {"LINK", "[K1]POCKET[K3]ROOT<[ARP]GENERATE"},
    {"BRAIN", "[K1]STYLE[K3]DENS[ARP]BRAIN 2"},   /* DrumBrain, a DRUM track's ARP (ui_dbrain.c) */
    {"BRAIN 2", "[K1]LANES[K2]BARS[ARP]ARP"},
    {"STEP", "[REC]WRITE[K1]STEP[SEQ]DETAIL"},   /* (1.5.1: SEQ to DETAIL; 1.8: the keys write once armed) */
    {"DETAIL", "[PRESETS]STEP[K1]CHANCE, 1:4, FILL"},   /* (1.5.5: the conditions past 100 %) */
    {"AUTOMATION", "[K1]ROW[OCT+]DO[EDIT]DELETE"},
    {"MIXER", "[K4]MUTE[ALGO]TRACK[HOME]CLOCK"},
    {"CLOCK", "[SELECT]TEMPO[GLO]HOLD: TAP"},
};
#define H_HOME "[PRESETS]SOUND[HOME]HOLD: MENU"
#define H_HOME_ENG "[PRESETS]SOUND[SELECT]ENGINE"   /* (this fork: MENU > SELECT ENGINE, the default) */
#define H_LEVELS "[K1-4]T1-T4 LEVEL[HOME]MIXER"
#define H_GRID "[KEYS]STEPS[K2]LANE[SEQ]DETAIL"
/* a layer's (LAYER_*): what its footer row (LAYERS[].foot) does not say */
static const char *const HELP_LAYER[LAYER_N] = {
    "", "[KEYS]BLACK: MUTES[FX]2 TAPS: LOCK", "[KEYS]SOLO MUTE FILL TAP[K1-4]LEVELS", "[KEYS]ROOT[K1-4]ROOT SCL CHORD",
    "[K1]ENGINE[K2]SOUND[K3]FAV", "[K1]LENGTH[K3]SWING[K4]GATE", "[K1]CLICK[K2]COUNT-IN[K3]LEVEL",
};

static const char H_EUCLID[] = "[K1]HITS[K2]STEPS[K3]ROTATE";   /* SEQ TOOLS' EUCLID open (1.5.5) */
/* the hint of the page shown, 0 = none */
static const char *help_page(void)
{
    uint32_t i;
    const char *t;
    if (ui.home)
        return home_levels() ? H_LEVELS : sel_mode() == SEL_ENG ? H_HOME_ENG : H_HOME;
    if (grid_on() && !detail_on())
        return H_GRID;
    t = cur_page()->title;
    if (DBRAIN_ON && str_eq(t, "ARP 2") && drum_track(TSEL))   /* (a DRUM track's ARP goes on to DrumBrain's pages) */
        return "[K3]HOLD[K4]ORDER[ARP]BRAIN";
    if (sel_mode() != SEL_BPM && str_eq(t, "CLOCK"))   /* (1.5.5: SELECT steps the pages; 1.5.6: or plays) */
        return "[K1]TEMPO[GLO]HOLD: TAP";
    for (i = 0; i < NELEM(HELP_PAGE); i++)
        if (str_eq(HELP_PAGE[i].title, t))
            return HELP_PAGE[i].hint;
    return 0;
}
/* "[K1]SLOT[OCT+]SAVE" -> kh[] (at most 3), their words in b (bn bytes); the number of hints */
static uint32_t help_parse(const char *s, khint_t *kh, char *b, uint32_t bn)
{
    uint32_t n = 0, i = 0, len;
    int32_t id;
    while (s && n < 3u && (id = kc_tag(s, &len)) >= 0) {
        s += len;
        kh[n].key = (uint8_t)id;
        kh[n++].act = b + i;
        while (*s && *s != '[' && i + 2u < bn)
            b[i++] = *s++;
        b[i++] = 0;
    }
    return n;
}
/* a hint as a row of key hints from x 8 to 232 at y (the footer's rows: 2, 21); 0 = nothing to draw */
static int help_row(const char *s, int32_t y)
{
    khint_t kh[3];
    char b[48];
    uint32_t n = help_parse(s, kh, b, sizeof b);
    if (n)
        cv_key_row(8, 232, y, kh, n, 7u, T_BG);
    return n != 0u;
}
