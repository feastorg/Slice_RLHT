---
title: "2026-12-02: one relay edge each way per period, and the period-change PID restart"
parent: Bench Records
---

# 2026-12-02: one relay edge each way per period, and the period-change PID restart

**Status: pass.** On the bioreactor rig's heater, `main` at `490d3a6` switches relay 1 once on and once off per period, over 3 min of polls about every 18 ms, and Cam heard single clicks only (#104). An unchanged `SET_PERIODS` leaves the PID running. A changed period restarts it from 0, and the on-time recovers without a jump toward full (#106).

**Verifies:** [#104](https://github.com/feastorg/Slice_RLHT/pull/104) (switch each relay at most once on and once off a period) and [#106](https://github.com/feastorg/Slice_RLHT/pull/106) (keep open-loop duty and restart the PID on a period change), in closed loop on the heater pad.
**By:** @CameronBrooks11

## Setup

| | |
| --- | --- |
| Firmware | `490d3a6`, env `gen1_nano` with `PLATFORMIO_BUILD_FLAGS="-DRLHT_NO_RISE_DELTA_C=-1.0e9"` (no-rise fault off), 23814 B, no warnings, hex md5 `3c1f2f74…`. bread-slice-core 0.2.1 (read from `.pio/libdeps/gen1_nano/bread-slice-core/library.json` before flashing), bread-crumbs-contracts 0.16.0, CRUMBS 0.17.0 |
| Flashing | over the Nano's USB from a workstation while the board sat on the rig's backplane, written and verified; USB unplugged before the check. After the flash: caps `0xFFFF`, faults 0, and mode 1→0 and periods 10000→1000 from the reset |
| Board | the rig's gen1 RLHT on a classic Nano, I2C address 19 (0x13). Heater pad on relay 1 (a G5Q); TC2 on the pad, TC1 in about 8 L of water |
| Control | heater 1 on TC2 (`SET_TC_SELECT(2, 1)`), closed loop, `SET_PERIODS 10000 10000`, `SET_PID_PCT` kp 5000, ki 50, kd 0 (50 %/°C, 0.5 %/(°C·s): the [12-01 pad tuning](2026-12-01-pad-tuning.md) gains), setpoint 30.0 °C. The pad started at 23.0 °C |
| Controller | the rig's Raspberry Pi, I2C at 50 kHz, crumbs-i2c 0.16.2 and bread-crumbs-contracts 0.16.0, through [`rlht_edge_check.py`](assets/2026-12-02-relay-edges-period-change/rlht_edge_check.py), run detached. It logs every GET_STATE poll (pad, water, on1, period 1, relay 1 from `RLHT_FLAG_RELAY1_ON`). It aborts if the pad or water passes 45 °C, or on a fault, a refused frame or a signal; any exit sets setpoints 0, open loop and duty 0. The rig's runtime was stopped |
| Observer | Cam at the rig, listening to the relay during A |

## Steps and Results

Times are seconds from the script's start (15:15:56). "Edges" are changes of relay 1 between consecutive polls, so a pulse shorter than the poll gap can be missed (Notes).

| Step | Expected | Observed | Result |
| --- | --- | --- | --- |
| A setpoint 30.0 °C; poll as fast as the bus allows for 180 s (#104) | at most one on and one off edge per 10 s period; single clicks | 10194 polls, gap median 17.6 ms, max 35.1 ms. 17 on and 17 off edges; on to on 9.991 to 10.014 s, so one on per period, and edges alternate, so one off. Cam: single clicks only. The pad held 29.3 to 30.8 °C, mean 30.08 over the last 60 s | pass |
| B `SET_PERIODS(10000, 10000)`, unchanged; poll every ~0.12 s for 30 s (#106) | accepted; on1 does not drop | status 1. on1 carries on at the values it had before: at a pad reading of 30.0 °C (error 0, so the integral alone) 3446 and 3461 ms before, 3326, 3318 and 3315 after; at 30.5 °C, 950, 942 and 935 before, 882, 860 and 841 after. 3 on and 3 off edges, 9.91 to 10.02 s apart | pass |
| C1 `SET_PERIODS(5000, 10000)`, 60 s (#106) | on1 restarts low and recovers; no jump toward full | first poll on1 0. At 30.0 °C: 5, 11, 16, 20, 26 ms from 6 to 10.5 s after the change (the pad first read 30.0 at 6 s), 485 ms by 57 s. Highest on1 4010 of 5000 (0.80) with the pad at 28.5 °C: the P term while the pad dipped. 12 on edges, 4.94 to 5.08 s apart | pass |
| C2 `SET_PERIODS(10000, 10000)`, 90 s (#106) | as C1 | first poll on1 0. At 30.0 °C: 7, 11, 18, 48 ms over the first 3.4 s, about 1300 ms by 84 s. Highest on1 7296 of 10000 (0.73) with the pad at 28.8 °C. 9 on edges, 9.90 to 10.03 s apart | pass |

The run ended with the heater off (open loop, setpoints 0), the pad at 29.5 °C, the water at 23.8 °C, and faults 0. The water read 22.8 to 24.3 °C throughout.

## Raw Output

All in [`assets/2026-12-02-relay-edges-period-change/`](assets/2026-12-02-relay-edges-period-change/):

- [`rlht-edge.txt`](assets/2026-12-02-relay-edges-period-change/rlht-edge.txt): the whole run, 11766 polls. Each poll is a `LOG` line with the phase (A, B0, B, C1, C2), time, pad, water, on1, period 1, relay 1 and flags. The `TRACE` lines list each change of on1 in B, C1 and C2, and the `SUMMARY` lines close each phase.
- [`rlht_edge_check.py`](assets/2026-12-02-relay-edges-period-change/rlht_edge_check.py): what ran, as `rlht_edge_check.py 30`.

B, C1 and C2's edge counts were computed afterwards from the `LOG` lines, the same way as A's.

## Not Checked

- A relay pulse shorter than the poll gap: up to 35 ms in A and 136 ms in B and C. Cam's ear covers A.
- Heater 2: not connected on this board.
- Open-loop duty across a period change (#106's other half): every step ran in closed loop.
- A period change with the pad far from its setpoint.

## Notes

- **The `SUMMARY A` line's "on=2" is not a double edge.** The script counted edges in a 10 s window starting at each on edge. With on edges 9.991 s apart, the window also caught the next one. The on-to-on spacing is the measure.
- **on1 changes at every thermocouple reading.** With kp 50 %/°C, a 0.25 °C step in the pad reading moves on1 by 1250 ms at a 10 s period, so B compares on1 at equal pad readings.
- **The restarted integral rebuilds slowly at ki 0.5.**
  - Before C1, the integral was about 3300 ms of 10000 (33 %). By the end of C1 it was about 485 of 5000 (10 %), and by the end of C2 about 1300 of 10000 (13 %).
  - Meanwhile the pad sat 0.5 to 1.5 °C under the setpoint.
  - #106 restarts the PID by design. On the rig the period changes only on the first heater-on after a boot, from 1000 to 10000 ms, where the integral starts from 0 anyway. A mid-run period change would cost minutes below setpoint at these gains.
