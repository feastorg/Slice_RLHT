---
title: "2026-12-01: heater pad tuning in percent gains"
parent: Bench Records
---

# 2026-12-01: heater pad tuning in percent gains

**Status: complete.** A sweep of `SET_PID_PCT` gains on the bioreactor rig's heater pad at a 10 s relay period ends in a recommendation: kp 50 %/°C, ki 0.5 %/(°C·s), kd 0. With it, the pad's mean over the last 60 s of a 3 min hold is within 0.2 °C of setpoints from 25 to 40 °C, and upward steps overshoot by 1.0 °C at most. The sweep ran 41 min with no abort and no fault.

**Verifies:** gains for the rig's pad on `main` at `8be2ca3` (PID gains in percent of the relay period, #99), after the [2026-12-01 percent-gains record](2026-12-01-pid-percent-gains.md).
**By:** @CameronBrooks11

## Setup

| | |
| --- | --- |
| Firmware | `8be2ca3`, env `gen1_nano` with `PLATFORMIO_BUILD_FLAGS="-DRLHT_NO_RISE_DELTA_C=-1.0e9"` (no-rise fault off), 23746 B flash, hex md5 `1fe4566c…`. bread-crumbs-contracts 0.16.0, CRUMBS 0.17.0. Caps flags `0xFFFF` |
| Flashing | over the Nano's USB from a workstation, written and verified; USB unplugged before the sweep |
| Board | the rig's gen1 RLHT on a classic Nano, I2C address 19 (0x13) |
| Heater | one heater pad on relay 1 (a G5Q). TC2 on the pad surface, TC1 in about 8 L of water in the vessel |
| Control | heater 1 on TC2 (`SET_TC_SELECT(2, 1)`), closed loop, `SET_PERIODS 10000 10000`, kd 0. Gains by `SET_PID_PCT` |
| Controller | the rig's Raspberry Pi, I2C at 50 kHz, crumbs-i2c 0.16.2 and bread-crumbs-contracts 0.16.0, through [`rlht_tune_sweep.py`](assets/2026-12-01-pad-tuning/rlht_tune_sweep.py). It runs detached on the controller and polls GET_STATE every 0.5 s, logging the setpoint, pad, water, on1 and relay 1, with GET_FAULTS every 10th poll. It aborts if the pad or water passes 45 °C, on any fault or refused frame, or on a signal. Any exit sets both setpoints 0, open loop and duty 0. The rig's runtime was stopped |
| Baseline | pad 23.0 °C, water 23.0 °C at the start; step setpoint 28.0 °C (baseline + 5) |

## Steps

1. **P only**, ki 0: kp 10, 25 and 50 %/°C. Each is a step to 28.0 °C held 180 s.
2. **P + I:** the kp from step 1 with the least max − min whose steady offset is within 1 °C (kp 50), with ki 0.5, 2 and 5 %/(°C·s). Each is the same step, held 180 s.
3. **Range:** the step-2 pair with the least overshoot + max − min (kp 50, ki 0.5) at 25, 30, 35 and 40 °C, 180 s each, with no cooling between.

Before each step-1 and step-2 run, the heater was off (open loop, duty 0) until the pad was within 1 °C of the baseline. Those waits took 0, 93, 141, 153, 144 and 141 s.

## Results

From the last 60 s of each 180 s hold:
- **Mean:** the pad's mean.
- **±0.5 °C:** the share of polls within 0.5 °C of the setpoint.
- **Overshoot:** the pad's highest reading in the whole hold, minus the setpoint.
- **Duty:** the mean of on1 / 10000.

| Run (setpoint, °C) | Mean (°C) | ±0.5 °C | Overshoot (°C) | Duty | Max − min (°C) |
| --- | --- | --- | --- | --- | --- |
| P kp 10 (28) | 26.71 | 0 % | −0.7 (not reached) | 0.131 | 1.30 |
| P kp 25 (28) | 27.57 | 72 % | +0.3 | 0.112 | 1.80 |
| P kp 50 (28) | 27.85 | 93 % | +0.5 | 0.117 | 1.50 |
| kp 50, ki 0.5 (28) | 28.07 | 98 % | +0.8 | 0.123 | 1.20 |
| kp 50, ki 2 (28) | 27.98 | 95 % | +1.0 | 0.165 | 1.50 |
| kp 50, ki 5 (28) | 28.03 | 97 % | +1.5 | 0.123 | 1.20 |
| kp 50, ki 0.5 (25) | 25.19 | 98 % | n/a: started at 28 and came down | 0.023 | 1.30 |
| kp 50, ki 0.5 (30) | 30.09 | 95 % | +0.8 | 0.232 | 1.50 |
| kp 50, ki 0.5 (35) | 35.14 | 86 % | +1.0 | 0.478 | 1.70 |
| kp 50, ki 0.5 (40) | 40.20 | 88 % | +1.0 | 0.711 | 1.50 |

The water (TC1) stayed at 22.0 to 24.5 °C throughout. The sweep ended with the pad at 40.5 °C and cooling, the heater off, and faults 0.

### P-only cross-check

With P alone, the on-time is kp × error × period, so the steady error should be duty × 100 / kp:

| kp | Duty | Predicted error (°C) | Predicted mean (°C) | Measured mean (°C) |
| --- | --- | --- | --- | --- |
| 10 | 0.131 | 1.31 | 26.69 | 26.71 |
| 25 | 0.112 | 0.448 | 27.55 | 27.57 |
| 50 | 0.117 | 0.234 | 27.77 | 27.85 |

Each prediction is within 0.08 °C of the measured mean.

## Recommendation

**kp 50.00 %/°C, ki 0.50 %/(°C·s), kd 0, at a 10 s period**, sent as `SET_PID_PCT` 5000, 50, 0.
- Of the three ki values, it has the least overshoot (+0.8 °C at the step), the highest ±0.5 °C share (98 %) and a mean within 0.1 °C.
- Across 25 to 40 °C, the mean stays within 0.2 °C.
- The ±0.5 °C share falls to 86 to 88 % at 35 and 40 °C, where the duty is 0.5 to 0.7.

These gains need `SET_PID_PCT`: kp 50 % of a 10 s period is 5000 ms/°C, and `SET_PID` x1000 tops out at 65.535 ms/°C.

## Raw Output

All in [`assets/2026-12-01-pad-tuning/`](assets/2026-12-01-pad-tuning/):

- [`rlht-tune.txt`](assets/2026-12-01-pad-tuning/rlht-tune.txt): the whole sweep, 4768 polls (1298 of them cooling).
  - Every poll is a `LOG` line with the run label, setpoint, pad, water, on1, relay 1 and flags.
  - Each hold ends in a `SUMMARY` line, and the choices between stages are `CHOICE` lines.
- [`rlht_tune_sweep.py`](assets/2026-12-01-pad-tuning/rlht_tune_sweep.py): what ran.

The `SUMMARY` lines carry a `settle_s` the script computed; the Notes explain why it is not used. The ±0.5 °C share was computed afterwards from the `LOG` lines, over each hold's last 60 s.

## Not Checked

- kp above 50 %/°C: the best result sat at the top of the grid.
- Holds longer than 3 min.
- A different vessel load: about 8 L of water here, not culture, and a different fill or stirring may change the pad's losses.
- kd.

## Notes

- **The ±0.5 °C share replaces settling time.** In every hold, the pad's max − min over the last 60 s is 1.2 to 1.8 °C, wider than the 1.0 °C band. So a settling time to ±0.5 °C only marks when a run happened to stay in the band through its last few seconds. Every run reported one near 150 to 177 s, or none.
  - Most of that max − min is the MAX6675's 0.25 °C steps and noise, not relay ripple.
  - The relay switches on once per 10 s period, 5 to 10 times a minute, while the pad's local maxima come about every 3 to 4 s.
  - No gain can remove that, so the share of polls within the band is the fairer measure.
- **The pad is fast and the water slow.** Every upward step except P kp 10 reached its setpoint within the hold. Over the 41 min, the water read 22.0 to 24.5 °C, within its thermocouple's noise of the 23.0 °C start.
