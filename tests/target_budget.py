#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
"""Target-side cost estimate of the hot DSP code, from the pi32v2 objdump listing tools/build.py writes
(build/felucca.dis). For each engine's render function and the audio ISR: the instructions
inside loops (every address range closed by a backward branch: the per-sample loops and what they
contain), and the hardware divides and calls in them. cost = the loop instructions, each weighted 4 per
level of nesting (an inner loop runs several times per sample) and 1 + 8 for a divide (many cycles). A static count, not a cycle count: it changes only when the compiled code changes,
so it is exact run to run, and it catches a render loop that grew (more work per sample, a new divide,
something not inlined any more). Compared with tests/target_budget.txt at +10 %. The host
CPU check (regress.c) is the primary one; this one sees the target compiler's code.
  tests/target_budget.py [DIS [BUDGET]]      BUDGET_UPDATE=1 rewrites BUDGET"""
import os
import re
import sys

FUNCS = ["analog_render", "digital_render", "digital_render_legacy", "digital_render_custom", "phase_render", "phase_render_f", "lofi_render", "sample_render", "formant_render",
         "trio_render", "trio_pass", "wheel_render", "wheel_block",
         "grain_render", "grain_block", "phys_render", "drum_render", "noise_render", "fm6_render", "fm6_op_run", "fm6_op_fb", "px_modal_block", "px_modal_run", "px_memb_block",
         "px_string_excite", "px_string_run", "px_symp_run",
         "dv_metal_run", "dv_kick_run", "dv_snare_run", "dv_clap_run", "dv_hat_run", "dv_tom_run",   # drum_voice.c
         "dv_rim_run", "dv_bell_run", "dv_cym_run", "dv_out", "dv_metal_mix",
         "drum_syn_run",                                    # DRUM's kits of SLOOP (eng_drum.c; drum_synth.c ds_render inlined)
         "slicer_track",
         "slice_render", "slc_rev",                          # SLICE (eng_slice.c): the render, the reverse windows
         "dco_render",                                      # DCO (eng_dco.c, dco_dsp.c)
         "s1v_render",                                      # S1VAV (eng_s1v.c, s1v_dsp.c)
         "p600_render",                                     # P600 (eng_p600.c)
         "t303_block", "t303_render", "bass303_render", "a303_render", "t303_atek",     # 303 (eng_303.c; X0X's run / drive_block inlined: x0x/bass303.c)
         "cho_bbd",                                         # CHORUS TYPE I, II, I+II (fx.c)
         "fm1_alnk0_irq", "fm1_timer5_irq",               # the audio ISR; TIMER5: the key / LED scan (bsp/boards/fm1/fm1_input.h)
         "mix_part",                                        # a part's block (fx.c), on either core since the second
         "uac_tap48",                                       # the USB audio input at 48 kHz: the 44.1 -> 48 resampler (usb.c)
         "click_render",                                    # the metronome's click (click.c), while it sounds
         "mod_begin", "mod_voice", "mod_end",                 # the modulation matrix (mod.c), called when active
         "perf_begin", "perf_mute", "perf_pre", "perf_block", "perf_master",   # the FX layer (perform.c), when busy
         "perf_flanger", "perf_phaser",                     # .. FLANGER, PHASER (1.2), while held or fading
         "perf_throw",                                      # .. REV / ECHO THROW (1.5.1): per part, while held or gliding
         "rev_room", "rev_spring", "rev_hall", "rev_side_mix",   # the reverb bus (fx.c): REVERB TYPE ROOM / SPRING / HALL (and its stereo)
         "track_insert", "ins_drive", "ins_swept",          # the per-track INSERT (fx.c, 1.5), while a TYPE plays
         "adp_render", "adp_block", "adp_post"]           # ADPCM (eng_adpcm.c, FELUCCA_ADPCM=1): voices, clock, echo
# built only with FELUCCA_FM4=1 (DIGITAL, src/eng_digital.c; not in the default build, so not in BUDGET): absent,
# they are skipped; present, checked against these (their budget lines until the engine was retired in 1.0)
OPTIONAL = {"digital_render": 12, "digital_render_legacy": 333, "digital_render_custom": 558,
            "uac_tap48": 642,           # (absent from a FELUCCA_UAC_48K=0 or FELUCCA_UAC=0 build; 507 until felucca-bsp
                                        # 14610bd (#16) put each multiply-accumulate out of line, a call a tap)
            "mix_part": 1932,           # (1754 upstream; this fork's 1918, 1932 since GRAIN left out (5bec891): the
                                        # same code and calls, registers allocated otherwise, one more spill)
            "adp_render": 2577, "adp_block": 102, "adp_post": 309,   # (ADPCM: built only with FELUCCA_ADPCM=1)
            # this fork's engine switches (src/core.h, off by default): LOFI, SAMPLE, VOICE, TRIO, GRAIN, SLICE when built
            "lofi_render": 123, "sample_render": 128, "formant_render": 312, "slice_render": 436, "slc_rev": 120,
            "trio_render": 341, "trio_pass": 175, "grain_render": 1723, "grain_block": 137,
            "a303_render": 6935, "t303_atek": 269}   # (the 303's A.SAW / A.SQR, FELUCCA_ATEK303=1: off in this fork)   # (ADPCM: built only with FELUCCA_ADPCM=1)           # (bsp/chip/libc.c: the word-wise memset / memcpy, longer loops, faster; FELUCCA_CPU2=1, the default since 1.6.1: out of line, either core may run it)
# a FELUCCA_CPU2=0 build (no mix_part: inlined into the audio ISR, as 1.6) has the one-core ISR, checked against this
ONE_CORE = {"fm1_alnk0_irq": 13782}
TOL = 0.10                      # exact (no noise): small edits pass, a grown render loop does not
DIV_W = 8                       # a divide weighs 1 + 8 instructions
NEST = 4                        # an instruction in a loop inside a loop weighs 4, two deep 16, ...
MAXD = 4

dis = sys.argv[1] if len(sys.argv) > 1 else "build/felucca.dis"
budget = sys.argv[2] if len(sys.argv) > 2 else "tests/target_budget.txt"
LABEL = re.compile(r"^([A-Za-z_][A-Za-z_0-9.]*):$")
INSN = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s*(.*)$")
TARGET = re.compile(r"goto -?\d+ <[^>]*: ([0-9a-f]+) >")
FPU_OP = re.compile(r"3f [ef]5 $")
ADDRESS = re.compile(r"^\s*[0-9a-f]+:")
UNDECODED = re.compile(r"^(?:\.\w+|\(bad\)|unknown\b|unknown_instruction\b)", re.I)


def functions(path):
    """{name: [(addr, text)]}: a function runs to the next label not starting with '.' (the compiler's
    jump-table labels are inside functions); jump-table data ('< n : 0x.. >') is left out"""
    out, cur, name, fpu = {}, None, None, False
    with open(path) as f:
        for no, line in enumerate(f, 1):
            m = LABEL.match(line.strip())
            if m:
                name = m.group(1)
                if not name.startswith("."):
                    cur = out.setdefault(name, []) if name in FUNCS else None
                continue
            m = INSN.match(line)
            if m and fpu:               # the FPU instruction's second half, which objdump reads as one of its own
                fpu = False
                continue
            if m and FPU_OP.match(m.group(2)) and "unknown" in m.group(3):   # an FPU instruction (the 303's float code, src/eng_303.c): 4 bytes,
                fpu = True              # prefix 3f e5 / 3f f5, unknown to objdump: one instruction (before the
                if cur is not None:     # undecoded check below, which would reject it)
                    cur.append((int(m.group(1), 16), "fpu"))
                continue
            if cur is None:
                continue
            if not m:
                if ADDRESS.match(line):
                    raise ValueError(f"{path}:{no}: {name}: unparsed instruction: {line.strip()}")
                continue
            text = m.group(3).strip()
            if text.startswith("<"):               # objdump jump-table data
                continue
            if not text or UNDECODED.match(text):
                raise ValueError(f"{path}:{no}: {name}: undecoded instruction: {text or '(empty)'}")
            cur.append((int(m.group(1), 16), text))
    return out


def spans(heads):
    """the loops of {head: end}: spans that overlap without one holding the other are one loop entered at two
    heads (the compiler's layout: a rarely taken path branching back to a little before the loop's head), joined
    into one; only a span inside another is a loop nested in it"""
    out = []
    for h, e in sorted(heads.items()):
        i = 0
        while i < len(out):
            h0, e0 = out[i]
            if h0 < h <= e0 < e or h < h0 <= e < e0:
                del out[i]
                h, e = min(h, h0), max(e, e0)
                i = 0
            else:
                i += 1
        out.append((h, e))
    return out


def cost(insns):
    """loops: one span per loop head (the farthest backward branch to it), spans that only overlap joined
    (spans()); an instruction inside d spans weighs NEST ** (d - 1) (an inner loop runs several times per pass
    of the outer one)"""
    lo = insns[0][0]
    heads = {}
    for a, t in insns:
        m = TARGET.search(t)
        if m and lo <= int(m.group(1), 16) < a:
            h = int(m.group(1), 16)
            heads[h] = max(heads.get(h, a), a)
    loops = spans(heads)
    n = divs = calls = 0
    w = 0
    for a, t in insns:
        d = min(sum(1 for h, e in loops if h <= a <= e), MAXD)
        if not d:
            continue
        k = NEST ** (d - 1)
        n += 1
        if re.search(r"= r\d+ / r\d+", t):
            divs += 1
            k *= 1 + DIV_W
        calls += t.startswith("call")
        w += k
    return {"insns": len(insns), "loop": n, "div": divs, "call": calls, "cost": w}


def main():
    if not os.path.exists(dis):
        print(f"target: skip ({dis} missing: run ./build.sh)")
        return 0
    try:
        fns = functions(dis)
    except (OSError, ValueError) as e:
        print(f"target: FAIL {e}")
        return 1
    res = {n: cost(fns[n]) for n in FUNCS if fns.get(n)}
    missing = [n for n in FUNCS if n not in res and n not in OPTIONAL]
    base = {}
    if os.path.exists(budget):
        with open(budget) as f:
            for no, line in enumerate(f, 1):
                p = line.split()
                if len(p) >= 2 and not line.startswith("#"):
                    try:
                        value = int(p[1])
                        if value < 0:
                            raise ValueError
                    except ValueError:
                        print(f"target: FAIL {budget}:{no}: invalid budget for {p[0]}: expected a nonnegative integer")
                        return 1
                    base[p[0]] = value
    if os.environ.get("BUDGET_UPDATE"):
        with open(budget, "w") as f:
            f.write("# FELUCCA target cost budget (tests/target_budget.py): instructions in the loops of each\n"
                    f"# function in build/felucca.dis, x{NEST} per nesting level, divides x{1 + DIV_W}. The check allows "
                    f"+{TOL * 100:.0f} %.\n# Rewritten by BUDGET_UPDATE=1.\n")
            for n, r in res.items():
                if n not in OPTIONAL:
                    f.write(f"{n} {r['cost']}\n")
        print(f"target: budget {budget} rewritten ({len(res)} functions)")
    fail = 0
    for n in missing:
        print(f"target: FAIL {n} not found in {dis} (renamed? inlined? update FUNCS)")
        fail += 1
    for n, r in res.items():
        b = base.get(n, OPTIONAL.get(n))
        if "mix_part" not in res and n in ONE_CORE:
            b = ONE_CORE[n]
        state = "no budget (BUDGET_UPDATE=1 adds it)" if b is None else "ok"
        if b is not None and not os.environ.get("BUDGET_UPDATE"):
            if b == 0:
                if r["cost"] > 0:
                    state = f"OVER BUDGET (cost {r['cost']} exceeds zero baseline)"
                    fail += 1
            elif r["cost"] > b * (1 + TOL):
                state = f"OVER BUDGET (+{(r['cost'] / b - 1) * 100:.0f} %, limit +{TOL * 100:.0f} %)"
                fail += 1
            elif r["cost"] < b * (1 - TOL):
                state = f"note: {(r['cost'] / b - 1) * 100:.0f} % (BUDGET_UPDATE=1 to keep it)"
        print(f"target: {n:15s} {r['insns']:5d} instructions, {r['loop']:4d} in loops, {r['div']} divides, "
              f"{r['call']:2d} calls there: cost {r['cost']:5d} (budget {b if b is not None else '-'}) {state}")
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main())
