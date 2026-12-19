<!-- SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 -->
# The Bluetooth stack (FELUCCA_BLE)

Henri David's BLE stack from [Optimist](https://github.com/w0ts/optimist), as
[fm1-base](https://github.com/charlesvestal/fm1-base) carries it in `bt/ble/`, copied **unchanged** from fm1-base at
`3a1320992d02fc030cc195558d0dfad0368e1085`. Offered by its author under GPL-3.0-only or MPL-2.0
([w0ts/optimist#55](https://github.com/w0ts/optimist/issues/55)); every file keeps its dual SPDX header. It was written
from the Bluetooth Core Specification and the MIDI Association's BLE-MIDI specification; no JieLi library is linked.

Keep these files as fm1-base has them, so they can be synced again: Felucca's settings go in `../midi_ble.c` before it
includes `ble_stack.c` (`BLE_DEVICE_NAME`, `BLE_LL_TX_RING`, `BLE_DIAG`, `BLE_BARRIER`), not here. The radio's drivers
are felucca-bsp's (`firmware/bsp/chip/fm1_ble.h`, `fm1_ble_rf.h`, `fm1_rf_cal.h`, `ble_rf_tables_v15.h`).

Felucca builds the peripheral only (`BLE_CENTRAL 0`), without pairing (`BLE_SMP_LEGACY 0`) or the diagnostics
(`BLE_DIAG 0`): `ble_central.c`, `ble_gattc.c`, `ble_scan.c`, `ble_ll_central.c`, `ble_hw_wl82_central.c`, `ble_smp_init.c`,
`ble_aes.c`, `ble_diag.c`, `ble_time.c` and `ble_vm.c` are in the tree but not compiled. How it works: fm1-base's
`docs/bt/BLE-STACK.md` and `docs/bt/BLE-HW-FACTS.md`; its own host tests are fm1-base's `tests/bt/`. Felucca's test of
the glue with this stack: `tests/ble_midi_test.c`.
