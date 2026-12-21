#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The S1VAV engine's factory presets (firmware/src/eng_s1v.c) from S1Vave's programs.

  tools/s1vave_presets.py S1VAVE_SRC [OUT]   S1VAVE_SRC: S1Vave's firmware folder (github.com/AndrewGG88/S1Vave, e837018)
                                             OUT: default firmware/src/s1v_presets.h

Reads src/obv_patches.h (the programs, which S1Vave's author labels as the Roland S-1's factory patterns; they have
numbers there, no names: the names here are Felucca's own) and gen/obv_tables.h (its curves), and writes S1V_PRESETS[] and
S1V_PX[] for the programs listed in PICK; prints their PRESET_CAT string (category.c). The mapping, S1Vave -> Felucca:
  OSC    the levels -> PLS SAW SUB NOIS (E0..E3) x LEVEL (below), RANGE, SUB TYPE, NOISE MODE, DRAW, CHOP as they are:
         OVERTONE 0..200 -> OVTN 0..127 (100 = 64), the wave to 7 bits
  PWM    MAN: PW (E4). LFO / ENV: PW 0 and the track's LFO / ENV -> SHP at half the depth (the engine reads it twice)
  VCF    CUTOFF: its taper in semitones (from 8.18 Hz) -> Hz -> CUT (30 Hz .. 16 kHz: 1.168 steps a semitone). ENV AMT:
         its sweep in semitones; CUT stops at 30 Hz and many programs start below, so the envelope's peak is kept and
         ENV -> FLT (x 2 in the engine) is what is left of the way. RESO x 2 (as S1Vave plays it). KEY as it is
  ENV    by time: the attack's length, the decay's and release's time constants (x 1.08, x 1.25 on the knob as S1Vave
         plays them); its attack is an exponential, Felucca's a line. SUSTAIN through its taper
  LFO    its Hz (SYNC at the program's tempo, FAST x 2.75) -> RATE, 40 Hz at most; RND and NOISE are S&H; the inverse
         saw is SAW with its depths turned round; -> PIT 3/16 semitone a step, -> FLT as ENV's
  FX     CHORUS on -> the CHORUS send, DELAY and REVERB levels -> their sends at about half
Not carried over: the noise's CHOP mask, VOLUME (LEVEL has the sounds even), the bender, glide, chord memory."""
import math
import re
import sys
from pathlib import Path

# (S1Vave program 1..64, Felucca name, category letter (category.c), PAT(n) hint (engines.c PATTERNS)). Stored preset
# numbers index this: append, never reorder
PICK = [(27, "COPPER", "K", 6), (18, "PWM KEYS", "K", 6), (4, "CHOP KEYS", "K", 6), (28, "PIXEL ORGN", "K", 5), (7, "DUSK KEYS", "K", 6),
        (2, "SAW DRIFT", "B", 1), (20, "DRAWN BASS", "B", 1), (21, "KNOCK BASS", "B", 2), (13, "SLICE SUB", "B", 2),
        (53, "SWARM BASS", "B", 5), (50, "BUZZ BASS", "B", 5), (6, "SPLINTER", "U", 3), (19, "CLAY PLUCK", "U", 13),
        (60, "DROP PLUCK", "U", 13), (5, "SINGING", "L", 4), (17, "WARM BED", "P", 5), (31, "PWM RISE", "P", 5),
        (8, "CHALK PAD", "P", 5), (51, "MOSAIC PAD", "P", 5), (40, "SMOKE PAD", "P", 5),
        (29, "BRIGHT BED", "P", 5), (45, "PWM CHOIR", "P", 5), (52, "RESO STRNG", "P", 5), (56, "GLASS PAD", "P", 5),
        (58, "WIDE PAD", "P", 5), (61, "HALO PAD", "P", 5), (62, "BREATH PAD", "P", 5), (22, "BOW SWELL", "P", 5),
        (33, "PULSE EP", "K", 6), (26, "HOLLOW KEY", "K", 6), (49, "CHORUS KEY", "K", 6), (54, "SAW KEYS", "K", 6),
        (10, "STAB KEYS", "K", 6), (12, "NIGHT KEYS", "K", 6), (15, "SOFT PIANO", "K", 6), (63, "THIN KEYS", "K", 6),
        (34, "PWM PLUCK", "U", 13), (55, "CHIME", "U", 13)]
OCT_UP = {53: 1, 50: 1}     # RANGE raised: 64' puts the FM-1's own keys below 45 Hz
RES = {5: 112}              # RES: at 127 its filter whistles on one note under every key (KEY 22)
# the oscillator levels' factor per program: the presets even in loudness (tests/s1v_test.c prints each one's)
LEVEL = {27: 0.927, 18: 0.551, 4: 2.579, 28: 2.009, 7: 0.966, 2: 0.560, 20: 0.676, 21: 0.782, 13: 0.415, 53: 2.270, 50: 1.971, 6: 0.966, 19: 2.058, 60: 0.753, 5: 0.213, 17: 0.947, 31: 1.391, 8: 1.159, 51: 0.831, 40: 0.328,
         29: 0.753, 45: 0.821, 52: 0.186, 56: 1.464, 58: 0.423, 61: 0.763, 62: 0.925, 22: 0.392, 33: 0.707, 26: 0.754,
         49: 0.420, 54: 2.311, 10: 0.793, 12: 1.154, 15: 0.605, 63: 0.910, 34: 0.512, 55: 1.110}
FS, CTL = 44100, 16
REL_MAX = 118           # a voice ends within 12 s of its note-off (tests/regress.c FREE_CAP_S)
CUT_ST = 127 / (12 * math.log2(16000 / 30))     # CUT's steps a semitone
TRIANGLE = [14, 26, 39, 52, 64, 76, 89, 102, 114, 102, 89, 76, 64, 52, 39, 26]     # eng_s1v.c S1V_D_WAVE's defaults
DEF = dict(RANGE=3, PULSE_LVL=100, SAW_LVL=110, SUB_LVL=80, SUB_TYPE=2, NOISE_LVL=0, NOISE_MODE=0, PWM_SRC=1, PWM_DEPTH=64,
           DRAW_SW=0, DRAW_MULT=0, CHOP_OVTN=0, CHOP_COMB=0, CUTOFF=85, RESO=25, FENV_AMT=0, FLFO_AMT=0, KEYTRK=64,
           ATTACK=5, DECAY=65, SUSTAIN=80, RELEASE=45, LFO_RATE=60, LFO_WAVE=2, LFO_SYNC=0, LFO_MODE=0, LFO_PITCH=0,
           DLY_LVL=0, REV_LVL=0, CHO_MODE=0, POLY_MODE=2)     # obv_params.h PDEF's defaults


def table(src, name):
    m = re.search(r"static const \w+ " + name + r"\[\d+\] = \{(.*?)\};", src, re.S)
    return [int(v.strip().rstrip("u"), 0) for v in m.group(1).replace("\n", " ").split(",") if v.strip()]


def felucca_time(ms):
    """the F_TIME value whose time is nearest ms (1 ms .. 10 s, exponential)"""
    return max(0, min(127, round(127 * math.log10(max(ms, 1.0)) / 4)))


def clip(v, lo, hi):
    return max(lo, min(hi, round(v)))


def main(src_dir, out_path):
    d = Path(src_dir)
    src, tabs = (d / "src" / "obv_patches.h").read_text(), (d / "gen" / "obv_tables.h").read_text()
    taper, pitch, lfo_hz = (table(tabs, n) for n in ("CUTOFF_TAPER_WARM", "LFO_PITCH_DEPTH", "LFO_HZ_X100"))
    k_att, k_dec, k_rel = (table(tabs, "ENV_K_" + n) for n in ("ATT", "DEC", "REL"))
    ratio = [tuple(map(int, r)) for r in re.findall(r"\{(\d+), *(\d+)\}", re.search(
        r"LFO_SYNC_RATIO\[31\]\[2\] = \{(.*?)\n\};", (d / "src" / "obv_params.h").read_text(), re.S).group(1))]
    tempo = table(src.replace("FACT_TEMPO[NFACT]", "FACT_TEMPO[64]"), "FACT_TEMPO")
    prog = {}
    for m in re.finditer(r"PF_(\d+)\[\] = \{(.*?)\};", src, re.S):
        t = [x.strip() for x in m.group(2).split(",")]
        prog[int(m.group(1))] = {**DEF, **{t[i][2:]: int(t[i + 1]) for i in range(0, len(t) - 1, 2)}}
    waves = [([int(v) for v in a.split(",") if v.strip()], [int(v.strip().rstrip("u")) for v in b.split(",") if v.strip()])
             for a, b in re.findall(r"\{\s*\{([^{}]*)\}\s*,\s*\{([^{}]*)\}\s*\}",
                                    re.search(r"FACT_WAVE\[.*?\] = \{(.*?)\n\};", src, re.S).group(1))]

    def tau(k):             # a block's coefficient (Q24) -> ms
        return CTL * 1000 / FS / -math.log(1 - k / 2 ** 24)

    rows, px, cats, shapes = [], [], "", []
    for n, name, cat, pat in PICK:
        p = prog[n]
        wave, mask = waves[n - 1]
        lev = min(LEVEL.get(n, 1.0), 127 / max(p[k + "_LVL"] for k in ("PULSE", "SAW", "SUB", "NOISE")))   # (the mix kept: none clips)
        # the filter, in semitones
        base = taper[p["CUTOFF"]] / 256
        fa = p["FENV_AMT"]
        if p["CUTOFF"] < 32:
            fa = fa * (75 + (52 * p["CUTOFF"] >> 5)) // 127
        if fa > 80:
            fa = 80 + (fa - 80) * 6 // 8
        to_cut = (lambda st: (st + 12 * math.log2(8.1758 / 30)) * CUT_ST)
        cut = clip(to_cut(base), 0, 127)
        peak = to_cut(min(136, base + fa * 244 / 256))
        fenv = clip((peak - cut) / 2, 0, 63) if fa else 0
        # PWM, LFO
        src_pw, depth = p["PWM_SRC"], p["PWM_DEPTH"]
        pw = depth if src_pw == 1 else 0
        half = min(63, depth // 2)
        if p["LFO_SYNC"]:
            slot = p["LFO_RATE"] if p["LFO_RATE"] < 31 else p["LFO_RATE"] * 30 // 127
            hz = tempo[n - 1] * 25971 * ratio[slot][1] / ratio[slot][0] / 2 ** 32 * FS / CTL
        else:
            hz = lfo_hz[p["LFO_RATE"]] / 100 * (2.75 if p["LFO_MODE"] else 1)
        sign = -1 if p["LFO_WAVE"] == 1 else 1
        lfo = [clip(127 * math.log(max(hz, 0.05) / 0.05) / math.log(800), 0, 127),
               {0: 2, 1: 2, 2: 1, 3: 3, 4: 4, 5: 4}[p["LFO_WAVE"]],
               sign * clip(pitch[p["LFO_PITCH"]] / 256 / (3 / 16), 0, 63),
               sign * clip((p["FLFO_AMT"] * 38 + (p["FLFO_AMT"] ** 2 * 70 >> 7)) / 256 * CUT_ST / 2, 0, 63),
               half if src_pw == 2 and not (p["DRAW_SW"] or not p["PULSE_LVL"]) else 0,
               half if src_pw == 0 and not (p["DRAW_SW"] or not p["PULSE_LVL"]) else 0]
        if not (lfo[2] or lfo[3]):      # PWM alone: always its triangle
            lfo[1] = 1
        if not any(lfo[2:5]):
            lfo[:2] = [DEF["LFO_RATE"], 1]
        s = p["SUSTAIN"]
        env = [felucca_time(1.299 * tau(k_att[p["ATTACK"]])), felucca_time(4.6 * tau(k_dec[min(127, p["DECAY"] * 115 // 106)])),
               min(127, s + (s * (127 - s) * 29 >> 12)),
               min(REL_MAX, felucca_time(4.6 * tau(k_rel[min(127, p["RELEASE"] * 5 // 4)])))]
        e = [clip(p["PULSE_LVL"] * lev, 0, 127), clip(p["SAW_LVL"] * lev, 0, 127), clip(p["SUB_LVL"] * lev, 0, 127),
             clip(p["NOISE_LVL"] * lev, 1, 127) if p["NOISE_LVL"] else 0, pw, cut, RES.get(n, min(127, p["RESO"] * 2)), p["KEYTRK"]]
        fx = [0, 70 if p["CHO_MODE"] else 0, clip(p["DLY_LVL"] / 2, 0, 70), clip(p["REV_LVL"] / 2, 0, 70)]
        mono = p["POLY_MODE"] == 0
        ov = p["CHOP_OVTN"]
        ov = clip(ov * 0.64, 0, 64) if ov <= 100 else clip(64 + (ov - 100) * 0.63, 64, 127)
        if all(m == 0xFFFF for m in mask[:3]) or not ov:     # nothing cut: CHOP at rest (the masks: odd)
            ov, comb, mask = 0, 1, [0x5555] * 4
        else:
            comb = p["CHOP_COMB"] + 1
        w = [clip(64 + v / 512, 0, 127) for v in wave]
        wref = "0"
        if w != TRIANGLE and p["DRAW_SW"]:
            shapes.append(f"static const uint8_t S1V_W{n:02d}[16] = {{{', '.join(map(str, w))}}};")
            wref = f"S1V_W{n:02d}"
        rows.append(f'    {{"{name}", {{{", ".join(map(str, e))}}}, {{{", ".join(map(str, env))}}}, {fenv}, {int(mono)}, '
                    f'FX({", ".join(map(str, fx))}), PAT({pat})}},   /* {(n - 1) // 16 + 1}-{(n - 1) % 16 + 1:02d} */')
        px.append(f"    {{{{{', '.join(map(str, lfo))}}}, {int(p['POLY_MODE'] == 1)}, {p['SUB_TYPE']}, {p['RANGE'] + OCT_UP.get(n, 0)}, {p['NOISE_MODE']}, "
                  f"{p['DRAW_SW']}, {p['DRAW_MULT'] + 1 if p['DRAW_SW'] else 1}, {ov}, {comb}, {wref}, "
                  f"{{{', '.join(f'0x{m:04X}' for m in mask[:3])}}}}},   /* {name} */")
        cats += cat
    L = ["/* SPDX-License-Identifier: GPL-3.0-only",
         " * generated by tools/s1vave_presets.py from S1Vave's programs (Andrew GG, GPL-3.0-only, github.com/AndrewGG88/S1Vave at",
         " * e837018; its author labels them as the Roland S-1's factory patterns); the S1VAV engine's (eng_s1v.c). Stored preset",
         " * numbers index this: append, never reorder */",
         "static const preset_t S1V_PRESETS[] = {",
         "    /* name, {PLS, SAW, SUB, NOIS, PW, CUT, RES, KEY}, {A D S R}, ENV -> FLT, mono, sends, pattern; S1Vave's number */",
         *rows, "};",
         "/* the waves drawn (0 in S1V_PX: the triangle, S1V_D_WAVE's defaults) */", *shapes,
         "/* the rest of each preset (eng_s1v.c s1v_track_loaded): LFO RATE, WAVE, -> PIT, -> FLT, -> SHP, ENV -> SHP; UNISON;",
         " * SUBT, RNGE, NTYP, DRAW, MULT, OVTN, COMB; the wave; the masks of PLS, SAW, SUB */",
         "typedef struct {",
         "    int8_t lfo[6];",
         "    uint8_t uni, subt, rnge, ntyp, draw, mult, ovtn, comb;",
         "    const uint8_t *wave;",
         "    uint16_t mask[3];",
         "} s1v_px_t;",
         "static const s1v_px_t S1V_PX[] = {", *px, "};", ""]
    Path(out_path).write_text("\n".join(L))
    print(f'{out_path}: {len(rows)} presets; category.c PRESET_CAT[16]: "{cats}"')


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2] if len(sys.argv) == 3 else
         str(Path(__file__).resolve().parents[1] / "firmware" / "src" / "s1v_presets.h"))
