---
title: "2026-12-01: rig reflash for run 1, and the off-setpoint fix"
parent: Bench Records
---

# 2026-12-01: rig reflash for run 1, and the off-setpoint fix

**Status: pass.** The bioreactor rig's RLHT was reflashed twice from `main` with the no-rise fault turned off for run 1, first at `43f4535` and then at `c4d0606`. Each build answered with no faults and did not heat. On `c4d0606`, `SET_SETPOINTS` with both setpoints 0 is accepted in open loop, and a setpoint above 0 is still refused `WRONG_MODE` with nothing stored.

**Verifies:** [#97](https://github.com/feastorg/Slice_RLHT/pull/97) (accept off setpoints in open loop) on hardware, and the run-1 build of the rig's RLHT.
**By:** @CameronBrooks11

## Setup

| | |
| --- | --- |
| Firmware | Flash 1: `43f4535`, env `gen1_nano` with `PLATFORMIO_BUILD_FLAGS="-DRLHT_NO_RISE_DELTA_C=-1.0e9"`, 23082 B, hex md5 `501361f2…`. Flash 2: `c4d0606` with the same env and flag, 23094 B flash, 918 B RAM, no warnings, hex md5 `8dc1670b…`. Both: CRUMBS 0.17.0 |
| Flashing | over the Nano's USB from a workstation while the board sat on the rig's backplane, avrdude `-p m328p -c arduino -b 115200`, written and verified |
| Board | the rig's RLHT on a classic Nano (ATmega328P), I2C address 19 (0x13), on the backplane with two Slice_DCMT boards at 20 and 21 |
| Outputs | two MAX6675 thermocouples at room temperature. No step set a setpoint above 0 in closed loop or an on-time above 0, so no relay switched |
| Controller | the rig's Raspberry Pi, I2C at 50 kHz, crumbs-i2c 0.16.2 and bread-crumbs-contracts 0.15.0, through [`rlht_read.py`](assets/2026-12-01-rig-reflash/rlht_read.py) (version, caps, state, faults; sends nothing) and [`rlht_setpoint_check.py`](assets/2026-12-01-rig-reflash/rlht_setpoint_check.py). The rig's runtime was stopped throughout, so nothing else drove the bus |

## Steps and Results

| Step | Expected | Observed | Result |
| --- | --- | --- | --- |
| B0 `rlht_read.py` ×3 on the firmware the board arrived with | a reply | module 1.0.0 on CRUMBS 1602, caps flags `0x07FF`; mode 1, setpoints 0/0, relays off, 22.5–22.8 C. GET_FAULTS fails each time: the reply is 0xFF bytes, read as a frame declaring 255 bytes | pass |
| F1 flash `43f4535`; `rlht_read.py` ×2 | CRUMBS 1700; faults answered; nothing heats | module 1.0.0 on CRUMBS 1700, caps level 1 flags `0x7FFF`; mode 0, setpoints 0/0, on-times 0/0; faults 0. Both temperatures −32768 (NaN) | pass |
| F1b state ×3, 2 s apart, a few seconds later | temperatures read | 22.3–22.8 C on both | pass |
| F2 flash `c4d0606`; `rlht_read.py` | the board resets; nothing heats | mode 1 before the flash, mode 0 after it, so the Nano flashed is the one at 0x13. CRUMBS 1700, caps flags `0x7FFF`; setpoints 0/0, on-times 0/0, 22.3–22.5 C; faults 0 | pass |
| F3 `SET_MODE` open loop, then `SET_SETPOINTS(0, 0)` (#97) | accepted | ack status 1, reason 0 | pass |
| F4 `SET_SETPOINTS(0, 40.0 C)` in open loop (#47) | refused `WRONG_MODE`; nothing stored | status 2, reason 6; state setpoints 0/0 | pass |
| F5 `SET_SETPOINTS(0, 0)`, then `SET_MODE` closed loop | back as booted | both OK; mode 0, setpoints 0/0, on-times 0/0, flags 0; faults 0 | pass |

## Raw Output

All in [`assets/2026-12-01-rig-reflash/`](assets/2026-12-01-rig-reflash/):

- [`console.txt`](assets/2026-12-01-rig-reflash/console.txt): every step's output, copied from the controller's console. No log files were saved.
- [`rlht_read.py`](assets/2026-12-01-rig-reflash/rlht_read.py) and [`rlht_setpoint_check.py`](assets/2026-12-01-rig-reflash/rlht_setpoint_check.py): what ran.

## Not Checked

- Heating: no step drove a relay, so the heater loop, the over-temperature latch and the sensor fault were not exercised on this board.
- The no-rise fault itself. The flag disables it by construction (Notes); no heat-up ran to show it stays quiet.
- `43f4535` refusing `SET_SETPOINTS(0, 0)` in open loop, the behaviour #97 fixes: F1 sent no setpoint frame.
- Which commit the board arrived with. Its CRUMBS 1602 and caps flags `0x07FF` (no faults bit) predate `a251158` (2026-11-01 record: CRUMBS 1700, flags `0x7FFF`).

## Notes

- **The no-rise fault is off for run 1.** Cam chose this for run 1. `RLHT_NO_RISE_DELTA_C=-1.0e9` turns it off: the check at `main.cpp:640` restarts its window whenever the temperature has risen at least that much, which is always true, so the fault never latches. The default is 2.0 C over 120 s at 90 % output or more (`config.h`).
- **−32768 right after a reset is not a fault.** Both temperatures start as NaN (`globals.h`) until the first thermocouple reading. GET_STATE reports NaN as −32768. The first reads after F1 came before that reading.
- **Faults before the reflash.** The board arrived on firmware with no GET_FAULTS reply. A read of opcode 0x7A returned 0xFF bytes, which the binding rejects as a frame of 255 bytes.
