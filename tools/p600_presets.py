#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The P600 engine's factory presets (firmware/src/eng_p600.c) from Guru-600's bank.

  tools/p600_presets.py GURU [OUT]   GURU: a Guru-600 checkout (github.com/MarcGoudy/guru-600 at 543ce3a); OUT: default
                                     firmware/src/p600_presets.h

Reads firmware/firmware/src/p600_bank.h (P600_PRESETS[], P600_EXT[]: Guru-600's p600/make_bank.py output) and writes
P600_PRESETS[] and P600_PX[] for the programs listed in PICK; prints their PRESET_CAT string (category.c). Only programs
101..200, the Prophet-600 v2022 Patch Collection 1 (Andy W., el-folie, imogen, Jpro600k, Matrix12x; from the GliGli
p600fw project's v2022 release, GPL-3.0): Sequential's factory programs (1..100) state no licence of their own.
The names are Felucca's (at most 10 characters; none of a band, a film or a brand). Dry, as Guru-600 has them: no sends.

Not as Guru-600 has them (1.9.0's make_bank.py; from the programs themselves, tools/banques/v2022_bank.json, Guru-600's
decode of the collection's SysEx): the oscillators' pitch and the LFO of a program whose LFO amount is 0.
- pitch (osc_pitch): GliGli's synth.c computeTunedCVs. A program's CHROMATIC mode (0 both free, 1 both in semitones,
  2 both in octaves, 3 A in octaves, 4 B in octaves, 5 A in octaves and B free, 6 A free and B in octaves) drops a
  FREQ's fraction (all but 0, 5, 6) and its notes to the octave (2..6); B FINE is +-256 of the oscillator's CV, +-1/2
  semitone (tuner.c, 65536 / 10.66 an octave), on top. Guru-600 took A FREQ rounded, B FREQ's fraction and B FINE as
  up to a semitone up in every mode: A and B up to 12 semitones apart where the original plays them together.
  Felucca: A on the nearest semitone (the part in tune with the others: A has no FINE), B at the original's interval
  from it (B FRQ, B FINE up to 1/127 of a semitone).
- LFO: GliGli's LFO amount has a dead zone (synth.c POT_DEAD_ZONE, 512): below it no LFO. Guru-600's MODW -> DEPTH
  (WHEEL, at most 63) leaves 1/64 of it: on PIT 63 a vibrato of +-18 cents the original has not. Felucca: no LFO
  destination on such a program (the mod wheel then opens none)."""
import json
import re
import sys
from pathlib import Path

# (Guru-600 program 101..200, Felucca name, category letter (category.c), PAT(n) hint (engines.c PATTERNS)). Stored preset
# numbers index this: append, never reorder (1.9.x: the set made over once, before any release: pianos and polysynth
# keys, organs, basses, pads, strings, brass; no effects, bells or single sounds)
PICK = [(103, "SYNTH PNO", "K", 6), (104, "TAP KEYS", "K", 6), (105, "PWM PIANO", "K", 6), (131, "POLY KEYS", "K", 6),
        (132, "SOFT KEYS", "K", 6), (157, "CLUB ORGAN", "K", 5), (158, "CHIFF ORGN", "K", 5),
        (141, "ATK BASS", "B", 1), (145, "POP BASS", "B", 2), (142, "BASSICALLY", "B", 1), (143, "DBL BASS", "B", 2),
        (111, "POLY GLIDE", "P", 5), (112, "SOFT POLY", "P", 5), (113, "COMET PAD", "P", 5), (114, "5TH SWEEP", "P", 5),
        (115, "SLOW ATMO", "P", 5), (117, "FLY BY", "P", 5), (191, "COLD WIND", "P", 5), (195, "RETRO PAD", "P", 5),
        (163, "VOX HUMANA", "P", 5),
        (194, "FOG STRING", "P", 5), (198, "ROOM STRNG", "P", 5), (138, "ORCHESTRA", "P", 5), (139, "ORCHESTRA2", "P", 5),
        (140, "ORCHESTRA3", "P", 5),
        (134, "ATK BRASS", "L", 5), (135, "HORNS", "L", 5), (136, "MILD BRASS", "L", 5), (133, "TROMBONES", "L", 5),
        (137, "SAD BRASS", "L", 5), (179, "SOFT STAB", "U", 3), (177, "HARMONICS", "U", 3)]
# (chosen among the collection's 100 for a level within ~5 dB of their median, tests/p600_test.c: the Prophet-600 keeps
# no volume per program, and the collection's programs lie 40 dB apart)

PRE = re.compile(r'\{"(\d+) ([^"]*)", \{([^}]*)\}, \{([^}]*)\}, (-?\d+), (\d+), FX\(([^)]*)\)\}')


def block(src, name):
    m = re.search(r"static const \w+ " + name + r"\[\] = \{\n(.*?)\n\};", src, re.S)
    if not m:
        raise SystemExit(f"p600_bank.h: no {name}[]")
    return [ln.strip() for ln in m.group(1).splitlines() if ln.strip().startswith("{")]


REL_MAX = 118   # the VCA's REL at most ~10 s (tests/regress.c: the voices free 12 s after the note-offs; 124..127, as
                # CRYSTAL DEW POLY KEYS have it, ring longer)


OSC_CV_ST = 65536 / 10.66 / 12   # GliGli tuner.c TUNER_OSC_INIT_SCALE: the oscillators' CV a semitone (~512)


def osc_pitch(p):
    """A FRQ, B FRQ, B FINE (Felucca's) for a GliGli program p: A the original's A on the nearest semitone, B at the
    original's interval from it (eng_p600.c: B FINE f is f * 100 / 127 cents up)"""
    ch = p["ChromaticPitch"]
    ap, bp = p["FreqA"] >> 2, p["FreqB"] >> 2              # (1/256 semitone)
    an, bn = ap >> 8, bp >> 8
    af = ap & 0xFF if ch in (0, 6) else 0
    bf = bp & 0xFF if ch in (0, 5) else 0
    if ch in (2, 3, 5):
        an -= an % 12
    if ch in (2, 4, 6):
        bn -= bn % 12
    a = an + af / 256
    b = bn + bf / 256 + ((p["FreqBFine"] >> 7) - 256) / OSC_CV_ST
    fa = max(0, min(63, round(a)))
    t = fa + (b - a)                                       # B's pitch, A's semitones
    best = None
    for n in (int(t // 1), int(t // 1) + 1):
        for f in range(128):
            e = abs(n + (f * 100 // 127) / 100 - t)
            if 0 <= n <= 63 and (best is None or e < best[0] - 1e-9):
                best = (e, n, f)
    return fa, best[1], best[2]


def ints(s):
    return [int(v) for v in re.findall(r"-?\d+", s)]


def main(src_dir, out):
    src = (Path(src_dir) / "firmware/firmware/src/p600_bank.h").read_text()
    raw = json.loads((Path(src_dir) / "tools/banques/v2022_bank.json").read_text())
    if len(raw) != 100 or [p["prog"] for p in raw] != list(range(100)):
        raise SystemExit("v2022_bank.json: not the collection's 100 programs in order")
    pre = [PRE.search(ln) for ln in block(src, "P600_PRESETS")]
    ext = [ints(ln) for ln in block(src, "P600_EXT")]
    if len(pre) != 255 or len(ext) != 255 or any(len(x) != 23 for x in ext):
        raise SystemExit("p600_bank.h: not Guru-600 1.9's bank (255 programs, 23 values each)")
    names = set()
    L = ["/* SPDX-License-Identifier: GPL-3.0-only",
         " * generated by tools/p600_presets.py from Guru-600's bank (Marc Masse, github.com/MarcGoudy/guru-600 at 543ce3a,",
         " * GPL-3.0; the pitch and an LFO of amount 0 from the programs themselves, as GliGli's p600fw plays them): programs of the Prophet-600 v2022 Patch Collection 1 (Andy W., el-folie, imogen, Jpro600k, Matrix12x;",
         " * the GliGli p600fw project's v2022 release, GPL-3.0); the P600 engine's (eng_p600.c). Stored preset numbers index",
         " * this: append, never reorder */",
         "static const preset_t P600_PRESETS[] = {",
         "    /* name, {A WAV, A FRQ, B WAV, B FRQ, CUT, RES, MIX, FENV}, {A D S R}, ENV -> FLT, mono, sends, pattern; the",
         "     * program's number in Guru-600 */"]
    for num, name, cat, pat in PICK:
        if not 101 <= num <= 200:
            raise SystemExit(f"PICK {num}: only the v2022 collection's 101..200")
        if len(name) > 10 or name in names or cat not in "LPBUKDFO":
            raise SystemExit(f"PICK {num}: name {name!r} / category {cat!r}")
        names.add(name)
        m = pre[num - 1]
        if not m or int(m.group(1)) != num:
            raise SystemExit(f"p600_bank.h: program {num} not where it should be")
        e, env, fenv, mono = ints(m.group(3)), ints(m.group(4)), int(m.group(5)), int(m.group(6))
        env[3] = min(env[3], REL_MAX)
        e[1], e[3], _ = osc_pitch(raw[num - 101])
        L.append(f'    {{"{name}", {{{", ".join(map(str, e))}}}, {{{", ".join(map(str, env))}}}, {fenv}, {mono}, '
                 f'FX(0, 0, 0, 0), PAT({pat})}},   /* {num} {m.group(2)} */')
    L += ["};", "", "/* the rest of each (eng_p600.c p600_ext_t): FLT ENV, PW, B FINE, SYNC, POLY MOD, KBD, LFO, LFO ->, GLIDE, UNISON,",
          " * LFO -> AMP, VEL -> CUT, DETUNE, WHEEL; in PICK's order */",
          "static const p600_ext_t P600_PX[] = {"]
    for num, name, _, _ in PICK:
        x = list(ext[num - 1])
        p = raw[num - 101]
        x[6] = osc_pitch(p)[2]                             # B FINE
        if p["LFOAmt"] < 512:                              # no LFO: LFO -> PIT / SHP / FLT, LFO -> AMP off
            x[14:17] = [0, 0, 0]
            x[19] = 0
        g = [x[0:4], x[4:6], x[6:7], x[7:8], x[8:11], x[11:12], x[12:14], x[14:17], x[17:]]
        parts = [("{" + ", ".join(map(str, v)) + "}") if len(v) > 1 else str(v[0]) for v in g[:8]] + [str(v) for v in g[8]]
        L.append(f"    {{{', '.join(parts)}}},   /* {name} */")
    L.append("};")
    Path(out).write_text("\n".join(L) + "\n")
    print("PRESET_CAT:", "".join(c for _, _, c, _ in PICK))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else str(Path(__file__).resolve().parents[1] / "firmware/src/p600_presets.h"))
