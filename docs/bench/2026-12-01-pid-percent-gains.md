---
title: "2026-12-01: PID gains in percent of the relay period"
parent: Bench Records
---

# 2026-12-01: PID gains in percent of the relay period

**Status: pass.** On the bioreactor rig's RLHT, with its heater and the pad thermocouple, `SET_PID_PCT` gains scale with the relay period: kp 25.50 %/°C gives 2550 ms per °C of error at a 10 s period and 255 ms per °C at 1 s. A later `SET_PID` puts the gains back in ms. With the integral alone, the on-time stops at the period and comes off it within about 4 s of the setpoint crossing. Apart from the first poll after each change, every on-time equals kp × error within 0.05 °C, the rounding of the reported temperature.

**Verifies:** this branch at `b65f12c` (PID gains in percent of the relay period), with bread-crumbs-contracts 0.16.0 (`RLHT_OP_SET_PID_PCT`, `RLHT_CAP_PID_PERCENT`).
**By:** @CameronBrooks11

## Setup

| | |
| --- | --- |
| Firmware | `b65f12c`, env `gen1_nano` with `PLATFORMIO_BUILD_FLAGS="-DRLHT_NO_RISE_DELTA_C=-1.0e9"` (no-rise fault off), 23746 B flash, 920 B RAM, no warnings, hex md5 `1fe4566c…`. bread-crumbs-contracts 0.16.0, CRUMBS 0.17.0 |
| Flashing | over the Nano's USB from a workstation while the board sat on the rig's backplane, avrdude `-p m328p -c arduino -b 115200`, written and verified. The board was then flashed back to `main` at `c4d0606` |
| Board | the rig's gen1 RLHT on a classic Nano (ATmega328P), I2C address 19 (0x13). Caps level 1, flags `0xFFFF` (`RLHT_CAP_PID_PERCENT`, bit 15, set) |
| Heater | one heater pad on relay 1 (a G5Q). Relay 2 is not connected. TC2 is on the pad surface, and TC1 in about 8 L of water in the vessel |
| Control | heater 1 on TC2, set by `SET_TC_SELECT(2, 1)`. Setpoint 27.3 °C, the pad's 24.3 °C at the start plus 3.0 °C. Heater 2's setpoint stayed 0 |
| Controller | the rig's Raspberry Pi, I2C at 50 kHz, crumbs-i2c 0.16.2 and bread-crumbs-contracts 0.16.0, through [`rlht_pct_bench.py`](assets/2026-12-01-pid-percent-gains/rlht_pct_bench.py). It polls GET_STATE every 0.5 s and prints the expected on-time beside the observed one. It aborts above setpoint + 5 °C or above 40 °C, and on any exit it sets both setpoints 0, open loop and duty 0. Run detached on the controller; the rig's runtime was stopped |
| Observer | Cam at the rig |

## Steps and Results

Times are seconds from the script's start. "Error" is the setpoint minus TC2 as GET_STATE reports it (0.1 °C). The firmware works from the raw MAX6675 reading in 0.25 °C steps. Expected on-time is kp × error, floored at 0.

| Step | Expected | Observed | Result |
| --- | --- | --- | --- |
| V caps, state | `RLHT_CAP_PID_PERCENT` set | flags `0xFFFF`; mode 0, setpoints 0/0, faults 0 | pass |
| S1 `SET_TC_SELECT(2, 1)`; closed loop; `SET_PERIODS 10000 10000`; `SET_PID_PCT` kp1 2550 (25.50 %/°C), ki 0, kd 0; setpoint 27.3 °C; 30 s | on1 = 2550 ms/°C × error | 58 polls, all within 0.05 °C of kp × error: 7777 ms at a reported 3.00 °C (raw 3.05), 7139 at 2.80, 5227 at 2.00 (raw 2.05), 4589 at 1.80 | pass |
| S2 `SET_PERIODS 1000 10000`, the same gains, 8 s | on1 = 255 ms/°C × error | 16 polls. The first read 1000 (Notes); the other 15 within 0.05 °C: 395 at 1.50, 267 at 1.00, 203 at 0.80, 140 at 0.50 | pass |
| S3 `SET_PERIODS 10000 10000`; `SET_PID` x1000 kp1 25500 (25.5 ms/°C); 20 s | on1 = 25.5 ms/°C × error, independent of the period | 39 polls. The first read 140 (Notes); the other 38 within 0.05 °C: 45 at 1.80, 39 at 1.50, 33 at 1.30, 20 at 0.80 | pass |
| S4 `SET_PID_PCT` ki1 5000 (50.00 %/(°C·s)) only, until TC2 passes the setpoint and on1 falls below 9000, then 30 s more | on1 rises to the period, holds there, and comes down once TC2 passes the setpoint | table below | pass |

### Integral only (S4)

| t (s) | TC2 (°C) | Error (°C) | on1 (ms) |
| --- | --- | --- | --- |
| 58.85 | 25.5 | 1.80 | 45 |
| 59.37 | 25.8 | 1.50 | 5399 |
| 59.88 | 25.8 | 1.50 | 7724 |
| 60.40 to 64.55 | 25.5 to 27.3 | 1.80 to 0.00 | 10000 (9 polls) |
| 65.06 | 27.5 | −0.20 | 9699 |
| 65.58 | 27.5 | −0.20 | 9399 |
| 66.10 | 27.5 | −0.20 | 8424 |
| 66.64 | 27.8 | −0.50 | 6699 |
| 67.15 | 28.5 | −1.20 | 3474 |
| 67.67 | 28.3 | −1.00 | 2049 |
| 68.19 | 28.0 | −0.70 | 0 |

From 68 s to 96 s, TC2 held 26.5 to 28.3 °C on the integral alone, with on1 between 0 and 3824 ms. The script then turned the heater off: open loop, setpoints 0, duty 0, and no faults.

TC1, in the water, read 22.3 to 23.5 °C throughout. No abort, no fault latched.

## Raw Output

All in [`assets/2026-12-01-pid-percent-gains/`](assets/2026-12-01-pid-percent-gains/):

- [`rlht-pct.txt`](assets/2026-12-01-pid-percent-gains/rlht-pct.txt): the whole run, 186 polls. Columns: clock, seconds, TC2, error, on1, expected, flags, TC1.
- [`rlht_pct_bench.py`](assets/2026-12-01-pid-percent-gains/rlht_pct_bench.py): what ran, as `rlht_pct_bench.py 1 2 600`.

The "within 0.05 °C" figures come from (on1 − kp × error) / kp over each step's rows after the first.

## Not Checked

- Heater 2: not connected on this board.
- kd, in percent or in ms.
- The Nano Every builds (`gen1_nanoevery`, `gen2_nanoevery`).
- A long run, and a period change while the integral is wound up.

## Notes

- **The first poll after a change shows the old on-time.** The firmware recomputes the on-time at each thermocouple reading, every 300 ms (`THERMO_UPDATE_TIME_MS`), not when a frame arrives. So the poll right after a change can show the previous value:
  - S2's first poll read 1000: S1's on-time capped to the new 1 s period.
  - S3's first poll read 140: S2's on-time, from before the switch to ms.
  
  The next poll matched kp × error in both.
- **The integral comes off the period quickly.** In S4, on1 held at the 10 s period while the error was positive. It fell from the poll after TC2 passed 27.3 °C, reaching 0 within about 4 s of the crossing. The pad peaked at 28.5 °C, 1.2 °C over the setpoint, so the integral did not keep building while the output was at the period.
- **The pad is a fast plant.** It rose 1.8 °C in about 6 s at full output, while 8 L of water around it stayed within 1.2 °C. The 10-minute cap Cam set for S4 was not approached.
