# Felucca licensing

Felucca is free software, licensed under the GNU General Public License, version 3 only
(`GPL-3.0-only`, full text in `LICENSE`). That covers the code and its own assets. A few
bundled or ported parts keep their own licences; they are listed below, and their licence
texts are in `LICENSES/`.

Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments

## What is GPL-3.0-only

Every file in this tree that carries an `SPDX-License-Identifier: GPL-3.0-only` header:

- the firmware: `firmware/` (app, update loader, `firmware/hal/`; not `firmware/engines/`, MIT, nor `firmware/bsp/`, MPL-2.0: below)
- the build script and tools: `build.sh`, `tools/` (not `tools/gen_waves.py`, the Hügelton Sample Pack: CC0 1.0, below)
- the web pages (installer, editor, the browser emulator `web/emu/`) and their tests: `web/` (not the Fukiai and DotGothic16 fonts, below)
- the host tests: `tests/`

Four source files are ports and keep the licence of their originals:
`firmware/src/phys_dsp.c` (DaisySP, MIT), `firmware/src/phys_symp.c` (Rings, MIT),
`firmware/src/fm6_core.c` (msfa, Apache-2.0) and `firmware/src/adpcm_dsp.c` (snes_spc, LGPL-2.1-or-later; built only
with `FELUCCA_ADPCM=1`, not by default). The firmware built with them is GPL-3.0-only as a whole.

Six engines and the code they share are under the MIT licence, not the GPL. They are
Hügelton Instruments' own work and live in their own repository, Felucca-Engines
(<https://github.com/hugelton/Felucca-Engines>), included here as the git submodule
`firmware/engines/`: the ANALOG, LOFI, TRIO, WHEEL, NOISE and PHASE engines (`eng_analog.c`,
`eng_lofi.c`, `eng_trio.c`, `eng_wheel.c`, `eng_noise.c`, `eng_phase.c`), the engine interface
(`felucca_engine.h`), the shared DSP helpers (`dsp.c`) and the generator of their tables
(`SPDX-License-Identifier: MIT`, `firmware/engines/LICENSE`, also
`LICENSES/MIT-Felucca-Engines.txt`). The firmware built with them is GPL-3.0-only as a whole.
Felucca's complete source includes that submodule: clone with `--recurse-submodules`, and
give it along with the rest when you share the source. Each release also offers
`felucca-X.Y.Z-source.tar.gz`, the whole source with the submodule's files in it (GitHub's
own source archives leave the submodule empty).

The hardware layer (the chip: clock, interrupts, guards, flash, USB, the update entry, the second core, the boot
entry and libc; and the FM-1's board code: keys, LEDs, audio, display, ADC) is felucca-bsp
(<https://github.com/hugelton/felucca-bsp>), included as the git submodule `firmware/bsp/`, under the Mozilla
Public License 2.0 (`SPDX-License-Identifier: MPL-2.0`, `firmware/bsp/LICENSE`, also
`LICENSES/MPL-2.0-felucca-bsp.txt`; its authors and origins in `firmware/bsp/NOTICE`). Felucca builds
`firmware/bsp/chip/` and `firmware/bsp/boards/fm1/` with its own code; `firmware/hal/fm1_uart.h` (GPL-3.0-only) is
Felucca's own and is used instead of the BSP's. AFTERTOUCH's key readings, `firmware/src/keytouch.{c,h}`, are
MPL-2.0 too: a port of charlesvestal's fm1-base (<https://github.com/charlesvestal/fm1-base>, `lib/sense.c`,
`lib/touch.c`, MPL-2.0). The firmware built with them is GPL-3.0-only as a whole; the MPL files stay MPL-2.0, and
their source is part of Felucca's complete source as the engines' is.

You may use, study, change and share Felucca under the GPL. If you distribute Felucca, or
firmware derived from it, you must also give your recipients its complete corresponding
source under the same licence. That includes devices that ship with modified Felucca inside.

## Hügelton Instruments' own work

All by Hügelton Instruments (Leo Kuroshita), in this tree:

| What | Licence | Where |
| --- | --- | --- |
| Felucca: firmware, tools, web pages, tests | GPL-3.0-only | `LICENSE` |
| The DRUM voices and kit | GPL-3.0-only | `firmware/src/drum_voice.c`, `firmware/src/eng_drum.c` |
| The Hügelton Sample Pack: Felucca's drum sounds, made by `tools/gen_waves.py`, from which the SLICE engine's BREAK is built; the script and the sounds it makes | CC0 1.0 (<https://creativecommons.org/publicdomain/zero/1.0/>) | `tools/gen_waves.py` |
| The controls picture | GPL-3.0-only | `docs/controls.jpg` |
| The Fukiai icon font (<https://github.com/hugelton/Fukiai>): the firmware's icons (rasterised at build time by `tools/gen_aa_icons.py`) and the web editor's | MIT | `web/fukiai.ttf`, `LICENSES/MIT-Fukiai.txt`, `web/FUKIAI-LICENSE.txt` |
| The ANALOG, LOFI, TRIO, WHEEL, NOISE and PHASE engines, the engine interface and the shared DSP helpers: Felucca-Engines (<https://github.com/hugelton/Felucca-Engines>) | MIT | `firmware/engines/`, `LICENSES/MIT-Felucca-Engines.txt` |

## Third-party material

| What | Licence | Where |
| --- | --- | --- |
| Inter Tight font by The Inter Project Authors: the UI text, rasterised into the firmware at build time (`tools/gen_aa_font.py`; the generated tables are not offered as a font, and the font declares no Reserved Font Name) | SIL OFL 1.1 | `assets/fonts/InterTight[wght].ttf`, `LICENSES/OFL-InterTight.txt` (also `assets/fonts/OFL.txt`) |
| Instrument samples (Versilian Studios VSCO-2 Community Edition, VCSL): the SAMPLE sets, also the SLICE engine's PIANO (the PIANO set's middle C) | CC0 1.0 | `assets/samples-cc0/`, provenance in `ATTRIBUTION.txt` there |
| DaisySP by Electrosmith, Corp and Emilie Gillet (<https://github.com/electro-smith/DaisySP>): the PHYS engine's modal and string models and the resonator, ported to fixed point | MIT | `firmware/src/phys_dsp.c`, `LICENSES/MIT-DaisySP.txt` |
| Rings by Emilie Gillet (<https://github.com/pichenettes/eurorack>): the PHYS engine's sympathetic strings, ported to fixed point | MIT | `firmware/src/phys_symp.c`, `LICENSES/MIT-Rings.txt` |
| snes_spc 0.9.0 by Shay Green (<http://www.slack.net/~ant/>): the ADPCM engine's DSP (BRR decoding, Gaussian interpolation, ADSR and GAIN envelopes, noise, echo and FIR), ported to C one voice at a time by ugotworms; `tools/gen_adpcm.py`'s BRR decoder follows its `decode_brr`. Built only with `FELUCCA_ADPCM=1` (off by default) | LGPL-2.1-or-later | `firmware/src/adpcm_dsp.c`, `LICENSES/LGPL-2.1-snes_spc.txt` |
| msfa by Google Inc. and Pascal Gauthier, from Dexed (<https://github.com/asb2m10/dexed>): the FM6 engine's synthesis, ported to integer C (Dexed itself is GPL-3.0; only msfa is used; the FM6 factory patches F1..F8 are Felucca's own, this fork's F9..F32 Melodee's and sloopDX's, GPL-3.0: `tools/gen_fm6_patches.py`) | Apache-2.0 | `firmware/src/fm6_core.c`, `LICENSES/Apache-2.0-msfa.txt` |
| klattsch by Tony Gies (<https://github.com/tgies/klattsch>): design reference for the VOICE engine; no code copied. Formant data from Klatt (1980) / Hillenbrand et al. (1995) | MIT (klattsch) | credit only |
| Ultramaster KR-106 by Kayrock Screenprinting (<https://github.com/kayrockscreenprinting/ultramaster_kr106>): the Juno-106 models (DCO, IR3109 VCF, HPF, MN3009 BBD chorus) and their measured tables, through fm-106 by PatttF (<https://github.com/PatttF/fm-106>, GPL-3.0-only, at db39e04), their fixed-point port to the FM-1; adapted for Felucca's engine interface. The DCO engine's factory presets are 70 of the Juno-106 factory patches as KR-106 and fm-106 carry them (fm-106 at db39e04, the same at b795c3d), converted by `tools/fm106_presets.py` | GPL-3.0 | `firmware/src/dco_dsp.c`, `dco_tables.h`, `dco_presets.h`, `eng_dco.c`; the BBD chorus in `firmware/src/fx.c` (`cho_bbd`) |
| Open303 by Robin Schmidt (<https://github.com/RobinSchmidt/Open303>): the 303 engine's TB-303 model, through schwung-303 by Charles Vestal (<https://github.com/charlesvestal/schwung-303>, GPL-3.0: the Devilfish ranges after jc303 by midilab, the SOFT / RAT drive after dm-Rat by Dave Mollen, GPL-3.0) and X0X's single-precision port to the FM-1 (<https://github.com/charlesvestal/fm1-x0x> at 54194c5, GPL-3.0-only), whose files are in `x0x/` as they are there; Felucca's engine around them. The ACID preset is X0X's factory 303 | GPL-3.0-only (the Open303 parts MIT) | `firmware/src/x0x/`, `firmware/src/eng_303.c`, `t303_presets.h`, `LICENSES/MIT-Open303.txt` |
| S1Vave by Andrew GG (<https://github.com/AndrewGG88/S1Vave> at e837018, `firmware/src/obv_dsp.h`, `obv_engine.h`), itself on OberVave by zvenson: the S1VAV engine's oscillators (DRAW, CHOP), filter and noise; ported to Felucca's engine interface with the changes listed in the files. The engine's 20 factory presets are programs of S1Vave (`obv_patches.h`), which its author labels as the Roland S-1's factory patterns, converted by `tools/s1vave_presets.py`; their names are Felucca's | GPL-3.0-only | `firmware/src/s1v_dsp.c`, `eng_s1v.c`, `s1v_presets.h` |
| Guru-600 by Marc Massé (<https://github.com/MarcGoudy/guru-600> at 543ce3a, 1.9.0, a firmware made from Felucca, `firmware/src/eng_p600.c`): the P600 engine's voice (oscillators, sync, ladder, filter envelope, POLY-MOD, VINTAGE, HPF, SUB, NOISE, LFO B, SLOPE, SHAPE); ported with the changes listed in the file (no MORPH, IMPORT / EXPORT or program places; the ladder's table generated by `tools/gen_tables.py`; a DC blocker; the output level) | GPL-3.0-only | `firmware/src/eng_p600.c` |
| The P600 engine's 32 factory presets: programs 101..200 of Guru-600's bank (`p600_bank.h`), the Prophet-600 v2022 Patch Collection 1 (Andy W., el-folie, imogen, Jpro600k, Matrix12x) from the GliGli p600fw project's v2022 release (<https://github.com/image-et-son/p600fw/releases/tag/v2022>), converted by `tools/p600_presets.py` (the VCA's release at most 118); their names are Felucca's. Guru-600's programs 1..100 (Sequential's factory programs, no licence stated) are not used | GPL-3.0 (the p600fw project's licence; the collection has none of its own) | `firmware/src/p600_presets.h`, `tools/p600_presets.py` |
| FMini-1 Pro by Georgiy Mogelashvili (<https://github.com/glamcoder/fmini-1-pro> at ec8d381, a firmware made from FMini-1 by Guilherme Ruppert, <https://github.com/ruppert/fmini-1>, itself made from Felucca; `firmware/src/eng_fmini.c`, `tools/fmini_filter.py`, `eng_fmini_presets.h`): the FMINI engine's voice (oscillators, noise, mixer, ladder, contour, modulation), its filter tables' generator and 50 of its 200 factory patches; ported with the changes listed in the file (no panel, patch places, arpeggiator or effects; the state in the part's engine memory, a DC blocker, GAIN and a bound a voice); the patches converted by `tools/fmini_presets.py`, their names Felucca's. The ladder's calibration was read by FMini-1 from the circuit notes of CA-72 by idlefoundry (<https://github.com/idlefoundry/ca-72>, GPL-3.0-or-later) | GPL-3.0-only | `firmware/src/eng_fmini.c`, `fmini_filter.h`, `fmini_presets.h`, `tools/fmini_filter.py`, `tools/fmini_presets.py`; after its tests: `tests/fmini_test.c` |
| SLOOP by isod89 (<https://github.com/isod89/sloop-fm1> at bac9c05, a firmware made from Felucca): its synthesised drum kits and the drum voice that plays them, with the changes listed in the file; 16 of its 32 kits are built, their levels measured again in Felucca's DRUM engine (KIT 808 .. JAZZ) | GPL-3.0-only | `firmware/src/drum_synth.c`, `tools/gen_drumkits.py`, `tools/drumkit_levels.json`; after its tools: `tools/level_drumkits.py`, `tests/drum_level.c`, `tests/dsyn_test.c` |
| SLOOP by isod89 (as above) and, through it, JIANT FM by juanjiant-bit (<https://github.com/juanjiant-bit/JIANT>): the curve of KNOB ACCEL (its shape and the caps by the range; calmer here), the LEVEL / PAN glide (a quarter of the way a block) | GPL-3.0-only | `accel` in `firmware/src/ui_input.c`, `mix_glide` in `firmware/src/fx.c` |
| SLOOP by isod89 (as above): five of its PHASE presets (its `eng_phase.c`: CZ BASS, SOFT KEYS, CZ LEAD, CZ PAD, CZ RESO), their values as they are, renamed. With six PHASE presets after the tones of Ravel by De-Pattern (<https://github.com/De-Pattern/Ravel_FM1> at 62626d9, GPL-3.0, `rv_presets.c`), set up anew on PHASE's controls (no values copied: Ravel's tones have two envelopes and its own parameters) | GPL-3.0-only | `firmware/src/phase_more.c` |
| Aicd by Michael Ganss (<https://github.com/mganss/Aicd> at 2afe043): its acid line model `lm.js` as it is (a character n-gram trained on ABL3 patterns), turned into flash tables at build time (`tools/gen_aicd.py`) for TB-3PO's MODE AICD; no code copied | MIT | `assets/aicd/lm.js`, `LICENSES/MIT-Aicd.txt` |
| DrumBrain by Michael Ganss (<https://github.com/mganss/DrumBrain> at 95a7cb4): its drum pattern model `model.js` as it is (a Lempel-Ziv continuation dictionary per style and instrument), turned into flash tables at build time (`tools/gen_dbrain.py`) for a DRUM track's BRAIN pages; its `generate()` ported to integer C (`firmware/src/dbrain.c`); its trainer `model.csx` ported to Python (`tools/train_dbrain.py`, the genre styles' tables) | MIT | `assets/drumbrain/model.js`, `LICENSES/MIT-DrumBrain.txt` |
| U-MA's grooves by Buenos Aires Front (<https://github.com/buenosairesfront/drumpatterns> at ec88848, `extra-patterns.js`): its House, Techno, Hip Hop, Jungle and Drum and Bass grooves (ratchets as single hits; Jungle grooves on a kick of its Classics left out, as its LICENSE §3 leaves those out), extracted by `tools/uma_import.py`; training data, with our own patterns (`assets/drumbrain/grooves.txt`, GPL-3.0-only), for DrumBrain's genre styles (HOUSE TECHNO HIPHOP BREAKS), whose flash tables are adapted from them under GPL-3.0 (CC BY-SA 4.0's compatible licence) | CC BY-SA 4.0 | `assets/drumbrain/grooves_uma.txt`, `LICENSES/CC-BY-SA-4.0.txt` |
| TB-3PO, the 303's line generator: X0X's (<https://github.com/charlesvestal/fm1-x0x> at 54194c5), from schwung-tb3po by Charles Vestal (<https://github.com/charlesvestal/schwung-tb3po>), a port of the Phazerville Hemisphere Suite's TB_3PO applet (djphazer and contributors, <https://github.com/djphazer/O_C-Phazerville>); ported to integer C here (the same lines). X0X's float original is the test reference | GPL-3.0 | `firmware/src/tb3po.c`, `firmware/src/ui_tb3po.c`; `tests/ref/` |
| X0X by charlesvestal (<https://github.com/charlesvestal/fm1-x0x>), a Felucca fork: the design of the browser emulator (the worklet, the device clock driven by its audio, the exports); its files credit it in their headers | GPL-3.0 | `web/emu/` |
| The second core: Melodee's by keremimo (<https://github.com/keremimo/melodee>), in felucca-bsp under MPL-2.0 by agreement, with charlesvestal's start and API (X0X, <https://github.com/charlesvestal/fm1-x0x>) | MPL-2.0 | `firmware/bsp/chip/fm1_cpu1.{h,S}`, `firmware/bsp/NOTICE` |
| The parts' split across the two cores, its measurements and hardening after Jangada by zednaked (<https://github.com/zednaked/jangada>); credited in its files | GPL-3.0 | `firmware/src/fx.c`, `tests/c1_host.h`, `tests/dualcore_test.c` |
| DotGothic16 font by The DotGothic16 Project Authors (<https://github.com/fontworks-fonts/DotGothic16>): the browser emulator's knob labels, served with its page (cut to printable ASCII; the font declares no Reserved Font Name) | SIL OFL 1.1 | `web/emu/fonts/DotGothic16-subset.woff`, `LICENSES/OFL-DotGothic16.txt` (also `web/emu/fonts/OFL.txt`) |
| The Bluetooth stack by Henri David (<https://github.com/w0ts/optimist>, written from the Bluetooth Core and BLE-MIDI specifications), as fm1-base by Charles Vestal carries it (<https://github.com/charlesvestal/fm1-base> at 3a13209, `bt/ble/`), unchanged; offered under GPL-3.0-only or MPL-2.0 (w0ts/optimist#55), each file keeps its dual SPDX header. Built only with `FELUCCA_BLE=1`; its radio drivers and start-up tables are felucca-bsp's (`chip/fm1_ble.h`, `fm1_ble_rf.h`, `fm1_rf_cal.h`, `ble_rf_tables_v15.h`: `firmware/bsp/NOTICE`) | GPL-3.0-only OR MPL-2.0 | `firmware/src/ble/` (`ble/README.md`); Felucca's glue `firmware/src/midi_ble.c` (GPL-3.0-only) |
| JieLi AC79 SDK by JieLi Technology: three of its files go into every `.fwsc` package (below); none are in this tree | Apache-2.0 | `LICENSES/Apache-2.0.txt` |

On the device, HOME held > ABOUT opens the information screen; turning PRESETS scrolls on into
CREDITS, a short list of these authors, licences and source URLs.

## JieLi SDK files in the packages (Apache-2.0)

A `.fwsc` package made by `tools/build.py` (with `tools/fm1pkg_make.py`; this is the package the
web installer installs) holds three unmodified files from the JieLi AC79 SDK
(<https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK>, `cpu/wl82/tools/`). They are read from your SDK
checkout at build time (see BUILDING.md); no SDK files are in this tree.

| File in the package | What it is |
| --- | --- |
| `uboot.boot` | the first-stage boot loader (SPL) |
| `cfg_tool.bin` | the chip configuration block |
| `eq_cfg_hw.bin` | the default hardware EQ table |

They are licensed under the Apache License, Version 2.0 (`LICENSES/Apache-2.0.txt`), not under
the GPL, and their copyright stays with JieLi Technology. The SDK has no NOTICE file. Apache-2.0
files may be distributed together with GPL-3.0 code; Felucca itself stays GPL-3.0-only.

Every distribution of a package carries the licence texts with it: the release folder
(`tools/build.py --release`) and the site (`web/make_site.py`, next to the package in
`firmware/` and linked from the installer page).

## No vendor material

No M-VAVE material is part of Felucca. The firmware links no vendor code and contains no vendor
data, and the packages hold only Felucca and the three SDK files above. The installer's
"Return to official firmware" holds only the official V15 and V16 files' sizes and SHA-256: you select
the official firmware file you downloaded yourself, and it is checked and installed in your browser,
never uploaded or redistributed.

## Contributions

Contributions are welcome under GPL-3.0-only. Changes to the six engines and the code they
share (`firmware/engines/`) go to the Felucca-Engines repository, under the MIT licence.

## Trademarks

"Felucca" and "Hügelton Instruments" are names of Hügelton Instruments.

"TB-303", "S-1" and "Roland" are trademarks of Roland Corporation, named only to say what the 303 engine models
and where the S1VAV engine's presets come from. S1Vave is the name of Andrew GG's firmware; Felucca is not affiliated with it.

"Prophet-600" and "Sequential" are trademarks of their owner, named only to say what the P600 engine models; Felucca is
not affiliated with Sequential. Guru-600 is the name of Marc Massé's firmware; Felucca is not affiliated with it.

"Minimoog" and "Moog" are trademarks of their owner, named only to say what the FMINI engine models; Felucca is not
affiliated with Moog Music. FMini-1 and FMini-1 Pro are the names of Guilherme Ruppert's and Georgiy Mogelashvili's
firmware; Felucca is not affiliated with them.

"M-VAVE" and "FM-1" are trademarks of their respective owners. Felucca is independent
firmware that runs on FM-1 hardware. It is not affiliated with, endorsed by or supported
by those owners.

## Radio

Felucca never enables the Bluetooth / Wi-Fi radio of the hardware.
