# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

Felucca is multi-engine synthesizer firmware for the M-VAVE FM-1 (JieLi AC79 / pi32v2 CPU), in C with no OS and no
external libc. The project is in maintenance mode (see README). BUILDING.md is the reference for the toolchain, the
build flags and the tests.

## Build

```
git submodule update --init          # firmware/engines (Felucca-Engines, MIT) and firmware/bsp (felucca-bsp) must not be empty
./build.sh                           # -> build/felucca.bin, build/loader/ota.bin, build/felucca.fwsc
./build.sh --release 1.6.1           # release build: identity FM-1_9XY, build/release-X.Y/
FELUCCA_CPU2=0 ./build.sh            # build options FELUCCA_<NAME>=0|1; table in BUILDING.md
```

Prerequisites: Python 3 with Pillow and fontTools, the JieLi toolchain (`tools/get_toolchain.sh`, `~/.jieli/toolchain`),
the AC79 SDK checkout (`~/fw-AC79_AIoT_SDK`; `AC79_SDK` / `JIELI_TOOLCHAIN` override), and Docker on macOS (the
toolchain is Linux x86-64 only; `tools/build.py` runs each tool in a `linux/amd64` container).

`tools/build.py` first generates headers into `build/gen/` (fonts, icons, keycaps, palettes, `felucca_tables.h`,
FM6 patches, `felucca_samples.h` from `assets/samples-cc0/`, `felucca_drumkits.h`), then compiles, links and runs post-link checks that fail
the build:
- `.ram_text` (code that runs with the flash off) must contain no `call`; `.c1_text` (second core) may only call
  through a register; nothing may reference chip ROM addresses.
- RAM headroom ≥ 4 KiB of `.bss`, pool headroom ≥ 8 KiB, image fits the app slot (`firmware/app.ld`).
- **Float only in the 303 engine.** The app is built for the FPU (`build.py` `FPU`, which changes no integer code)
  because `eng_303.c` wraps X0X's float Open303 (`firmware/src/x0x/`, kept byte for byte as X0X has it:
  `tests/t303_test.c` checks their hashes). `float` / `double` anywhere else fails the build (`float_check`), and so does
  an FPU instruction outside the 303's functions. TB-3PO (`tb3po.c`) is an integer port with X0X's exact lines.
- **All hardware register access lives in the hardware layer** (`firmware/bsp/`, the felucca-bsp submodule, MPL-2.0, and
  `firmware/hal/`, this repo's additions; a file in `hal/` shadows the BSP's of the same name). In `src/`, `engines/src/` and `loader/`: no volatile
  pointer casts (except `*(volatile T *)&obj`), no literal register/window addresses, no inline asm (except
  `RING_PUBLISH()`), no HAL register macros. Add a `hal/` helper instead (the 303's FPU / IRQ / crash helpers: `hal/fm1_irq_extra.h`).

## Tests

```
tests/run_tests.sh                   # everything; run after ./build.sh (needs build/ and build/gen/)
SANITIZE=0 tests/run_tests.sh        # skip the ASan/UBSan reruns and fuzzers
TSAN=1 tests/run_tests.sh            # adds the dual-core test under ThreadSanitizer (~6 min)
DAISYSP=/path/to/DaisySP tests/run_tests.sh   # also compares PHYS with DaisySP's float originals
```

Each test is a standalone C program; to run one, copy its line from `tests/run_tests.sh`, e.g.:

```
cc -O1 -Wall -Wno-unused-function -w -Ibuild/gen -Ifirmware/src -o build/host/ui_test tests/ui_test.c -lm && build/host/ui_test
```

Some tests take arguments (output dirs for demo WAVs, `build/felucca.fwsc`, golden files) and some are built several
times with different `-D` flags (`-DFELUCCA_FM4=1`, `-DFELUCCA_CPU2=0`, `-DC1_HOST -pthread`, the USB descriptor
variants); the script is the source of truth for both. Its header comment describes what every suite covers.

Baselines:
- `tests/regress.c` hashes a render of every engine × preset against `tests/golden.txt` (bit-exact), and checks CPU
  cost against `tests/cpu_baseline.txt` (instruction counts via macOS `proc_pid_rusage`, ±25 %) and
  `tests/target_budget.txt` (static loop instruction counts from `build/felucca.dis`, +10 %).
- `GOLDEN_UPDATE=1` / `BUDGET_UPDATE=1 sh tests/run_tests.sh` rewrite them. Only do this for a reviewed, intended
  change of sound or cost, and keep every unaffected entry. Many features are tested as "OFF / 0 is bit for bit as
  before": a new parameter at its default must not change any golden render.
- `tests/union_golden.txt` (engine switches) and `firmware/engines/tests/golden.txt` (the submodule's engines, also
  rendered with Felucca's generated tables) are golden files too.
- UI renders write PNGs and lint reports to `build/ui_new/` (clipped/overlapping text, alignment off by ≥ 1 px fails).

Web tests (`node web/test_web.mjs`, `node web/test_backup.mjs`) run from `run_tests.sh` when Node is installed (the
browser emulator, `web/emu`, came back upstream in 1.8.3 and runs when `emcc` is installed; its `felucca_web.c` stubs
the HAL `main.c` uses, so a new HAL call in `main.c` needs a stub there).

## Architecture

**Single compilation unit.** `firmware/src/felucca.c` holds the build-option defaults and `#include`s every other
`.c` file in dependency order (each file uses what the files above it define), ending with `main.c`. Several
files include sub-files themselves (e.g. `engines.c` → `eng_*.c`, `seq.c` → `chord.c` / `motion.c` / `midi_*.c`,
`editor.c` → `editor_*.c`, `ui.c` / `ui_draw.c` / `ui_graph.c` → `ui_*.c`, `fx.c` → `perform.c` / `click.c`,
`project.c` → `settings_persist.c` / `slice_store.c`). A new source file is added with an `#include` at the right
place, not to a build list. The HAL (`firmware/bsp/chip`, `firmware/bsp/boards/fm1`, `firmware/hal`: `fm1_*.h`) is header-only plus a few `.S` files. Functions are
mostly `static`; there is no `#include` of system headers beyond `<stdint.h>` (`libc.c` provides `memset` etc.).

**Host tests include the same sources.** Tests `#include "../firmware/src/*.c"` directly against stubs for the
hardware (`tests/hostsim.c` is the base for the DSP / sequencer; `tests/ui_test.c` and `tests/ui_render.c` add the
UI files). So a change in include order or a new global in `felucca.c` may need the matching change in the test
harnesses.

**Runtime.** `main.c` boots and runs the main loop (UI, storage, editor, USB/MIDI). Two ISRs: ALNK0 (`audio.c`)
renders each I2S half buffer (`HALF_FRAMES` = 128) via `fx.c` `mix_block` (events → each part's engine/voices →
INSERT / SLICER → sends → buses → master → USB audio tap → metronome click); TIMER5 (10 kHz, outranks ALNK0) scans
keys/LEDs and services USB audio while nested in the audio ISR. With `FELUCCA_CPU2` and MENU > SYSTEM > 2ND CORE ON,
a second core renders some parts (`bsp/chip/fm1_cpu1.h`, `C1_*` in `core.h`); output must be bit-identical to one core.

**Model** (`core.h`): 4 tracks, each a synth part with its own engine, preset, parameters and 64-step pattern,
sharing a budget of 8 voices (`voice.c`). Engines implement the interface in
`firmware/engines/src/felucca_engine.h`. ANALOG, LOFI, TRIO, WHEEL, NOISE and the shared `dsp.c` live in the
**Felucca-Engines submodule (MIT)**: changes to them belong in that repository. The others (`eng_*.c` here) are
GPL. This fork leaves out SAMPLE (4), LOFI (3), VOICE (5), TRIO (6), GRAIN (8) and SLICE (13) by default (`FELUCCA_SAMPLE` /
`_LOFI` / `_VOICE` / `_TRIO` / `_GRAIN` / `_SLICE` = 0, core.h; reserved slots, `ENG_GONE`), and with them the built-in sample sets
and the user sample slots (`SMP_ON`: only with SAMPLE, GRAIN or SLICE; without, SMP_INFO says 0 slots and the editor has no
Samples tab). Tests that exercise the slots or TRIO build them in (`#define FELUCCA_GRAIN 1` / `FELUCCA_TRIO 1` at their top). Keep upstream's code under `#if` rather than deleting it, so merges stay clean.
DRUM (`eng_drum.c`) has two kinds of kit: its own (KIT 0..11, `drum_voice.c`) and SLOOP's synthesised ones (KIT 12..,
`FELUCCA_DKITS`: `drum_synth.c`, SLOOP's voice kept as SLOOP has it but for the changes its header lists; the kits from
`tools/gen_drumkits.py`, whose `PICK` is append-only: its order is the stored KIT value). A lane plays the kind it was
struck with (`drum_lane_t.syn`). Their levels are measured (`tools/level_drumkits.py`, `tests/drum_loud.h`) and
`tests/dsyn_test.c` fails when a sound is off: level a changed or added kit, do not edit `tools/drumkit_levels.json` by hand.
Bluetooth MIDI (`FELUCCA_BLE`, built in by default; MENU > MIDI > BLUETOOTH, OFF by default) is `midi_ble.c` over Optimist's stack
in `src/ble/`, kept as fm1-base has it (settings and glue go in `midi_ble.c`); it runs on core 0 only, beside 2ND CORE too.
DIGITAL (`FELUCCA_FM4`) is retired: engine 1 is reserved and its sounds load as FM6 via `fm4_convert.c`.
Upstream's ADPCM (`eng_adpcm.c`, upstream's engine 14) is in the tree but has no number in this fork: 14 is DCO, so
`FELUCCA_ADPCM=1` stops the build (`core.h`); its `#if FELUCCA_ADPCM` blocks are kept as upstream has them for merges.
Engine numbers are append-only (SLICE 13, DCO 14, 303 15, S1VAV 16, P600 17, FMINI 18); `NENGINES` is 19 in every build: a build without SLICE,
with `FELUCCA_303=0`, `FELUCCA_S1V=0`, `FELUCCA_P600=0`, `FELUCCA_FMINI=0` or `FELUCCA_FM4=1` reserves its slot instead (`engines.c` `eng_ok` / `eng_stored_ok`), and
the EDIT layer has keys for at most 15 engines plus INIT (`ui_layer.c` `LY_INIT < 16`; CLEAN INIT is the INIT dialog's
KNOB 1). On a 303 track ARP opens TB-3PO (`ui_tb3po.c`: GENERATE / MUTATE, OCT+ a new line, OCT- a MUTATE) instead of
the arpeggiator (`seq.c` `arp_mode`); a project keeps its settings in that track's FM6 area (`tb3po.c` `tb3_pack`). Its key is
the track's SCL page (`tb3_keyof`, `tb3_gcfg`: draw lines with that copy, never with `tb3_cfg[k]`); steps it wrote (`own`) follow
SCL at the next bar and repeat when LEN goes up (`tb3_len`), steps played by hand stay. Its
MODEL page's MODE AICD (`FELUCCA_AICD`) draws lines from Aicd's model (`assets/aicd/lm.js`, MIT, as it is; tables from
`tools/gen_aicd.py`); TB-3PO's own lines stay X0X's exactly.
S1VAV (`eng_s1v.c`, `s1v_dsp.c`, S1Vave's voice, integer; pages `ui_s1v.c`) keeps its wave, CHOP masks and switches in ids
no other engine of a track reads (`P_S1V_*`: DIGITAL's operators, DRUM's lane levels, `P_DRNG`, `P_FTYPE`), so the stores did
not change; `s1v_desc` gives their label, range and default on an S1VAV track, so take a default from `param_desc_of`, never
from `TP[]`. Its presets: `tools/s1vave_presets.py` (`PICK` append-only), not `s1v_presets.h` by hand.
P600 (`eng_p600.c`, Guru-600's Prophet-600 voice, integer) borrows ids the same way (DIGITAL's operators, `P_LN0`/`P_LN1`,
`P_DRNG`, `P_FTYPE`; `p600_desc`, `p600_static` for the switches); its pages are `PAGES[]` entries with `.eng = ENGI_P600 + 1`.
A factory sound's extras (FLT ENV, LFO, matrix slots 3/4, UNISON) come from `p600_track_loaded`. Its presets:
`tools/p600_presets.py` from Guru-600's `p600_bank.h`, v2022 programs only (`PICK` append-only).
FMINI (`eng_fmini.c`, FMini-1 Pro's Minimoog-style voice, integer) borrows 19 ids the same way (`fmini_desc`, `fmini_static`;
pages in `PAGES[]`); its state is in the part's engine memory. A voice stays within `FMINI_VMAX`: `mix_part` is 32-bit. Its
ladder's tables: `tools/fmini_filter.py`, not `fmini_filter.h` by hand; its presets: `tools/fmini_presets.py` from an FMini-1 Pro
checkout (`PICK` append-only, `GAIN` levels each; `tests/fmini_test.c` with LEVELS=1 prints how far each is off).

**Stored formats and compatibility.** Projects (FUN1..FUN10, `project.c`), user presets (`upreset.c`), settings,
the FM6 voice bank and the full backup live in NOR flash (`storage.c`, A/B copies, tested against torn writes and
power cuts). Every older format must keep loading exactly; tests check this with old-format fixtures
(`tests/old_pack.h`). New common per-track parameters go just before `P_E0` in the `P_*` enum: stores map
parameters by count (first `np - 8` common, last 8 engine). Flash regions are fixed (the loader never writes
`[0x97000, 0xE0000)`, user data).

**Editor protocol.** `firmware/src/editor.c` answers SysEx over USB-MIDI, documented in `web/EDITOR_PROTOCOL.md`
(versioned, earlier reply bytes never move). The web test's mock device must equal the firmware's tables:
`tests/descdump.c` → `build/host/desc.json`, `tests/editor_test.c` → `build/host/menu.json`. The web editor and
installer themselves are in the separate Felucca-WebApp repo; `web/` here holds the protocol libraries, tests,
`make_site.py`.

**Update path.** `firmware/loader/` is a separate RAM-resident update loader (its own unit, `loader.c`), packed with
the app into a `.fwsc` by `tools/fm1pkg_make.py`. `tools/fm1_install.py` installs from the command line.

## Conventions

- Every new file carries the GPL-3.0-only SPDX header and the copyright line used in existing files. Ported files
  keep their own licence (`fm6_core.c` Apache-2.0 from msfa, `phys_dsp.c` / `phys_symp.c` MIT from DaisySP); see
  LICENSING.md.
- Comments are dense and terse and reference issue numbers and the version a behavior arrived in (`1.5.5 (#209)`);
  match that style.
- `FELUCCA_VERSION` is defined in `firmware/src/felucca.c`; tests read it from there.
- PRs should be small, run `tests/run_tests.sh`, and be tested on a real FM-1 (CONTRIBUTING.md).
