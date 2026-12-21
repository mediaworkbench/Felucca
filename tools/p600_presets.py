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
decode of the collection's SysEx, as GliGli's p600fw v2022 plays them):
- pitch (orig_pitch): synth.c computeTunedCVs. A program's CHROMATIC mode (free, semi, oct, oct-semi, semi-oct, oct-free,
  free-oct) drops a FREQ's fraction and its note to the octave; B FINE is +-1/2 semitone (tuner.c). Guru-600 took A FREQ
  rounded, B FREQ's fraction and B FINE as up to a semitone in every mode: A and B up to 12 semitones apart.
- tune: the oscillator the pitch is heard from on a semitone (B under SYNC or when OSC B bends A, A otherwise), the
  interval kept; POLY-MOD from OSC B (exponential FM) raises A's mean pitch by another amount than the analog circuit
  the author made up for, so A FRQ and PM B are set for A's mean at the interval meant. A sound held must have an
  oscillator within 10 cents of a semitone and the other within 25 of an interval from it, or the tool stops.
- POLY-MOD's filter envelope on FREQ A: +-2.5 octaves at full in the original (software, half of a 10-octave CV),
  PM EN's 5: (raw - 32768) / 512 (Guru-600's / 242 swept A 2.1 times as far).
- LFO: no LFO destination where the amount is in GliGli's dead zone (< 512; MODW -> DEPTH at most 63 left 1/64 of it,
  +-18 cents of vibrato); LFO -> PIT off where it reaches A alone under SYNC (there a timbre, here both oscillators)."""
import json
import math
import re
import sys
from pathlib import Path

# (Guru-600 program 101..200, Felucca name, category letter (category.c), PAT(n) hint (engines.c PATTERNS)). Stored preset
# numbers index this: append, never reorder (1.9.x: the set made over, before any release: pianos and polysynth
# keys, organs, basses, pads, strings, brass; no effects, bells or single sounds; none that tune() finds out of tune)
PICK = [(103, "SYNTH PNO", "K", 6), (104, "TAP KEYS", "K", 6), (105, "PWM PIANO", "K", 6), (109, "PLAIN PNO", "K", 6),
        (131, "POLY KEYS", "K", 6), (132, "SOFT KEYS", "K", 6), (157, "CLUB ORGAN", "K", 5), (158, "CHIFF ORGN", "K", 5),
        (141, "ATK BASS", "B", 1), (145, "POP BASS", "B", 2), (142, "BASSICALLY", "B", 1), (143, "DBL BASS", "B", 2),
        (111, "POLY GLIDE", "P", 5), (112, "SOFT POLY", "P", 5), (113, "COMET PAD", "P", 5), (114, "5TH SWEEP", "P", 5),
        (115, "SLOW ATMO", "P", 5), (117, "FLY BY", "P", 5), (191, "COLD WIND", "P", 5), (195, "RETRO PAD", "P", 5),
        (163, "VOX HUMANA", "P", 5),
        (194, "FOG STRING", "P", 5), (198, "ROOM STRNG", "P", 5), (138, "ORCHESTRA", "P", 5), (139, "ORCHESTRA2", "P", 5),
        (140, "ORCHESTRA3", "P", 5),
        (135, "HORNS", "L", 5), (136, "MILD BRASS", "L", 5), (133, "TROMBONES", "L", 5), (137, "SAD BRASS", "L", 5),
        (179, "SOFT STAB", "U", 3), (177, "HARMONICS", "U", 3),
        # (8 more: what is left in tune and within the level window with a dB to spare (a UNISON one's level moves
        # ~1 dB with its voices' phases); keys and pads first. The EPs, PW PAD and the like lie 5..8 dB out)
        (199, "SHADE PAD", "P", 5), (165, "VOICE PAD", "P", 5), (150, "PERF KEYS", "K", 6), (152, "WIND ORGAN", "K", 5),
        (149, "DEEP SQR", "B", 2), (147, "SYNC BASS", "B", 2), (121, "SWELL LEAD", "L", 5), (148, "UNISON LD", "L", 4),
        # (13 more, keys and pads 5..12 dB off the median, brought to it by GAIN)
        (101, "CLAV", "K", 6), (102, "CHORUS EP", "K", 6), (107, "TREMOLO EP", "K", 6), (108, "PIANORGAN", "K", 6),
        (110, "REED PIANO", "K", 6), (154, "SPINET", "K", 6), (119, "NIGHT POLY", "K", 6), (120, "NOIR PAD", "P", 5),
        (127, "PW PAD", "P", 5), (171, "FIFTHS PAD", "P", 5), (192, "CHOIR PAD", "P", 5), (193, "STRINGS", "P", 5),
        (196, "PULSE MOD", "P", 5)]
# (chosen among the collection's 100 for a level within ~5 dB of their median, tests/p600_test.c: the Prophet-600 keeps
# no volume per program, and the collection's programs lie 40 dB apart. Since 1.9.x a program's GAIN (eng_p600.c P6_GAIN,
# LEVEL's scale: 112 0 dB, a step 0.5 dB, 126 at most) brings one nearer: the level test prints each, LEVELS=1)
GAIN_0DB = 112
GAIN = {101: 100, 102: 122, 107: 126, 108: 123, 110: 100, 154: 124, 119: 90, 120: 122, 127: 120, 171: 103, 192: 93, 193: 102, 196: 122}

PRE = re.compile(r'\{"(\d+) ([^"]*)", \{([^}]*)\}, \{([^}]*)\}, (-?\d+), (\d+), FX\(([^)]*)\)\}')


def block(src, name):
    m = re.search(r"static const \w+ " + name + r"\[\] = \{\n(.*?)\n\};", src, re.S)
    if not m:
        raise SystemExit(f"p600_bank.h: no {name}[]")
    return [ln.strip() for ln in m.group(1).splitlines() if ln.strip().startswith("{")]


REL_MAX = 118   # the VCA's REL at most ~10 s (tests/regress.c: the voices free 12 s after the note-offs; 124..127, as
                # CRYSTAL DEW POLY KEYS have it, ring longer)


OSC_CV_ST = 65536 / 10.66 / 12   # GliGli tuner.c TUNER_OSC_INIT_SCALE: the oscillators' CV a semitone (~512)
OFF_MAX, MIS_MAX = 0.10, 0.25    # a factory sound held: one oscillator at most 10 cents off the semitones, the other at most
                                 # 25 cents off an interval from it (a detune: a chorus, not out of tune)


def orig_pitch(p):
    """A, B (semitones, B with its FINE) as GliGli's synth.c computeTunedCVs plays program p: its CHROMATIC mode drops a
    FREQ's fraction (all but free) and its note to the octave (the octave modes); B FINE +-256 of the CV, +-1/2 semitone"""
    ch = p["ChromaticPitch"]                               # free semi oct oct-semi semi-oct oct-free free-oct
    ap, bp = p["FreqA"] >> 2, p["FreqB"] >> 2              # (1/256 semitone)
    an, bn = ap >> 8, bp >> 8
    af = ap & 0xFF if ch in (0, 6) else 0
    bf = bp & 0xFF if ch in (0, 5) else 0
    if ch in (2, 3, 5):
        an -= an % 12
    if ch in (2, 4, 6):
        bn -= bn % 12
    return an + af / 256, bn + bf / 256 + ((p["FreqBFine"] >> 7) - 256) / OSC_CV_ST


def b_fine(t):
    """B FRQ, B FINE nearest B at t semitones (eng_p600.c: B FINE f is f * 100 / 127 cents up)"""
    best = None
    for n in (int(t // 1), int(t // 1) + 1):
        for f in range(128):
            e = abs(n + (f * 100 // 127) / 100 - t)
            if 0 <= n <= 63 and (best is None or e < best[0] - 1e-9):
                best = (e, n, f)
    return best[1], best[2]


def osc_wave(w, pwv, n=2048):
    """eng_p600.c p6_osc over a cycle: w bit 0 saw, 1 triangle, 2 pulse of width pwv (p6_pw); 0: the triangle POLY-MOD
    takes then"""
    w, out = w or 2, []
    pw16 = max(1311, min(64225, pwv << 9))
    for i in range(n):
        f, s = i / n, 0
        if w & 1:
            s += int(f * 65536) - 32768
        if w & 2:
            t = int(f * 131072)
            s += t - 32768 if t < 65536 else 98303 - t
        if w & 4:
            s += 65536 - pw16 if f < pw16 / 65536 else -pw16
        out.append(s >> 1)
    return out


def fm_rise(wav, pmb):
    """how far POLY-MOD from OSC B (amount pmb) raises OSC A's mean pitch, semitones (eng_p600.c: d = src * pmb >> 7,
    d * 768 >> 15 sixteenths, exponential)"""
    if not pmb:
        return 0.0
    m = sum(2 ** ((((s * pmb) >> 7) * 768 >> 15) / 192) for s in wav) / len(wav)
    return 12 * math.log2(m)


def env_lift(pm0, sus):
    """POLY-MOD's filter envelope on OSC A at its sustain (eng_p600.c: pmenv = fenv * PM EN >> 7, * 960 >> 15), semitones"""
    return (((sus << 8) * pm0 >> 7) * 960 >> 15) / 16


def tune(p, e, x):
    """the oscillators of program p in place (e: A WAV, A FRQ, B WAV, B FRQ, .. MIX; x: p600_ext_t's values) and how a
    held note sits: (off the semitones, A and B off an interval, what was done). The original's FREQ A and FREQ B are
    in no tune of their own: the player tunes the instrument. Felucca puts the oscillator the pitch is heard from on a
    semitone: B when SYNC holds A to it or OSC B bends A (POLY-MOD to FREQ A), A otherwise; and keeps the interval.
    POLY-MOD from OSC B raises A's mean pitch (exponential FM), the analog circuit's by what the program's author made
    up for (A set short of B by a fraction): Felucca's by another amount, so A FRQ and PM B are set for A's mean at
    the next interval up from the program's A (within 2 cents, the PM B nearest the program's)"""
    a, b = orig_pitch(p)
    sync, dst, sus = x[7], x[10], x[2]
    lift_o = (120 * p["FilSus"] / 65536 * ((p["PModFilEnv"] - 32768) / 2) / 65536) if p["PModFA"] else 0.0
    pm0 = max(0, min(127, round((p["PModFilEnv"] - 32768) / 512))) if p["PModFA"] else 0   # (+-2.5 octaves, the
    x[8] = pm0                                             # original's software path: half of a 10-octave CV)
    wav = osc_wave(e[2], x[5])
    how = ""
    if sync or (dst & 1 and x[9]):
        bg = max(0, round(b))
        sh = bg - b
        e[3], x[6] = bg, 0
        if sync:
            e[1] = max(0, min(63, round(a + sh)))
            how = "SYNC: B on the semitone"
            if p["LFOTargets"] & 16:                       # an LFO on A's pitch alone: under SYNC a timbre, not a pitch
                x[14] = 0
                how += ", LFO -> PIT off (A only)"
        else:
            t = bg + math.ceil(a + sh + env_lift(pm0, sus) - bg - 0.02)    # the interval the author tuned A to
            rises = [fm_rise(wav, k) for k in range(128)]
            best = None
            for fa in range(64):
                for k in range(1, 128):
                    err = abs(fa + env_lift(pm0, sus) + rises[k] - t)
                    key = (err > 0.02, abs(k - x[9]), err)
                    if best is None or key < best[0]:
                        best = (key, fa, k)
            e[1], how = best[1], f"POLY-MOD B: A at B {t - bg:+d}, PM B {x[9]} -> {best[2]}"
            x[9] = best[2]
    else:
        e[1] = max(0, min(63, round(a)))
        e[3], x[6] = b_fine(e[1] + (b - a))
        how = "A on the semitone"
    ae = e[1] + (env_lift(pm0, sus) if dst & 1 else 0) + (fm_rise(wav, x[9]) if dst & 1 else 0)
    be = e[3] + (x[6] * 100 // 127) / 100
    if sync:
        return be - round(be), 0.0, how
    offs = [o - round(o) for o, wav_on in ((ae, e[0]), (be, e[2])) if wav_on] or [ae - round(ae)]
    d = ae - be
    return min(offs, key=abs), d - round(d) if e[0] and e[2] else 0.0, how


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
         " * GPL-3.0; the pitch, POLY-MOD and the LFO from the programs themselves, as GliGli's p600fw plays them): programs",
         " * of the Prophet-600 v2022 Patch Collection 1 (Andy W., el-folie, imogen, Jpro600k, Matrix12x; the GliGli p600fw",
         " * project's v2022 release, GPL-3.0); the P600 engine's (eng_p600.c). Stored preset numbers index",
         " * this: append, never reorder */",
         "static const preset_t P600_PRESETS[] = {",
         "    /* name, {A WAV, A FRQ, B WAV, B FRQ, CUT, RES, MIX, FENV}, {A D S R}, ENV -> FLT, mono, sends, pattern; the",
         "     * program's number in Guru-600 */"]
    rows, bad = [], []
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
        p, x = raw[num - 101], list(ext[num - 1])
        if p["LFOAmt"] < 512:                              # no LFO: LFO -> PIT / SHP / FLT, LFO -> AMP off
            x[14:17] = [0, 0, 0]
            x[19] = 0
        off, mis, how = tune(p, e, x)
        print(f"  {name:10} {off * 100:+4.0f} ct off, A-B {mis * 100:+4.0f} ct   {how}")
        if abs(off) > OFF_MAX or abs(mis) > MIS_MAX:
            bad.append(name)
        x.append(GAIN.get(num, GAIN_0DB))
        if not 1 <= x[-1] <= 126:
            raise SystemExit(f"GAIN {num}: 1..126")
        rows.append((num, name, pat, m, e, env, fenv, mono, x))
    if bad:
        raise SystemExit(f"out of tune (> {OFF_MAX * 100:.0f} ct off, or A and B > {MIS_MAX * 100:.0f} ct off an "
                         f"interval): {', '.join(bad)}")
    for num, name, pat, m, e, env, fenv, mono, x in rows:
        L.append(f'    {{"{name}", {{{", ".join(map(str, e))}}}, {{{", ".join(map(str, env))}}}, {fenv}, {mono}, '
                 f'FX(0, 0, 0, 0), PAT({pat})}},   /* {num} {m.group(2)} */')
    L += ["};", "", "/* the rest of each (eng_p600.c p600_ext_t): FLT ENV, PW, B FINE, SYNC, POLY MOD, KBD, LFO, LFO ->, GLIDE, UNISON,",
          " * LFO -> AMP, VEL -> CUT, DETUNE, WHEEL, GAIN; in PICK's order */",
          "static const p600_ext_t P600_PX[] = {"]
    for num, name, pat, m, e, env, fenv, mono, x in rows:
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
