---
title: "2026-12-02: rig reflash with bread-slice-core 0.2.1"
parent: Bench Records
---

# 2026-12-02: rig reflash with bread-slice-core 0.2.1

**Status: pass.** The bioreactor rig's RLHT runs `main` at `257af38`, which pins bread-slice-core 0.2.1 (#101), with the no-rise fault off for run 1 as on 12-01. It answers with module 1.0.0, caps `0xFFFF` (`RLHT_CAP_PID_PERCENT` included) and no faults, and did not heat.

**Verifies:** the run-1 build of #101 on the rig's RLHT. The watchdog fix itself (feastorg/bread-slice-core#6) is not exercised here (Not Checked).
**By:** @CameronBrooks11

## Setup

| | |
| --- | --- |
| Firmware | `257af38`, env `gen1_nano` with `PLATFORMIO_BUILD_FLAGS="-DRLHT_NO_RISE_DELTA_C=-1.0e9"`, 23746 B, no warnings, hex md5 `752a18e7…`. bread-slice-core 0.2.1, read from `.pio/libdeps/gen1_nano/bread-slice-core/library.json` before flashing. bread-crumbs-contracts 0.16.0, CRUMBS 0.17.0 |
| Flashing | over the Nano's USB from a workstation while the board sat on the rig's backplane, avrdude `-p m328p -c arduino -b 115200`, written and verified. USB unplugged afterwards; the two Slice_DCMT boards were reflashed next |
| Board | the rig's gen1 RLHT on a classic Nano, I2C address 19 (0x13): heater pad on relay 1, TC2 on the pad, TC1 in the vessel's water |
| Controller | the rig's Raspberry Pi, I2C at 50 kHz, crumbs-i2c 0.16.2, through the 12-01 [`rlht_read.py`](assets/2026-12-01-rig-reflash/rlht_read.py), which sends nothing. The rig's runtime was stopped throughout |

## Steps and Results

| Step | Expected | Observed | Result |
| --- | --- | --- | --- |
| B state before the flash | a reading to compare against | `8be2ca3` from the 12-01 pad tuning; mode 1 (open loop), setpoints 0/0, on-times 0/0, 23.3 C on both thermocouples | — |
| F1 flash `257af38`; `rlht_read.py` | the board resets; module 1.0.0; percent gains advertised; nothing heats | mode 0 after the reset, so the flashed Nano is the one at 0x13. CRUMBS 1700, caps level 1 flags `0xFFFF`; setpoints 0/0, on-times 0/0, flags 0; TC1 23.0 C, TC2 22.3 C; faults 0 | pass |
| F2 `rlht_read.py` after both DCMT flashes | still answers | module 1.0.0, faults 0 | pass |

## Raw Output

[`assets/2026-12-02-rig-reflash/console.txt`](assets/2026-12-02-rig-reflash/console.txt): the build's summary and every read, copied from the console. No log files were saved.

## Not Checked

- The watchdog fix itself (feastorg/bread-slice-core#6). It shows only over a long, polled idle: the trip it fixes latched after 29 min, polled every 2.5 s with a 10 s lease. The rig's soak after this reflash is the check.
- Heating. The firmware's code is unchanged from `8be2ca3` apart from the dependency pin, and the [12-01 pad tuning](2026-12-01-pad-tuning.md) heated on that commit.

## Notes

- **The reset restores the boot defaults.** After the flash, heater 1 controls on TC1, with 1 s periods and both setpoints 0. A controller that runs heater 1 on the pad sends `SET_TC_SELECT(2, 1)` again, as the rig's runtime does on entering AUTO.
