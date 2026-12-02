---
title: Bench Records
permalink: /bench/
has_children: true
---

# Bench Records

Results of testing this Slice's firmware on real hardware, one file per bench
session.

## Writing a Record

Copy the [template](https://github.com/feastorg/bread-infra/blob/main/templates/bench-record.md)
to `docs/bench/YYYY-MM-DD-<short-slug>.md`. A record should let someone who
wasn't there tell what was tested and how far to trust it:

- the date, who ran it, the firmware commit and env, and the board and MCU;
- the rig: the controller, the link (serial or I2C), and what is on the outputs;
- each step with what you expected, what you saw, and pass, fail or skipped;
- the raw output, pasted or attached;
- what wasn't checked.

Add the record's row below in the same PR, and link it from the issue or PR it
verifies. The full guide is
[Bench Records](https://github.com/feastorg/bread-infra/blob/main/spec/slice/bench-records.md)
in bread-infra.

## Records

| Date | Record | Firmware | Boards | Result |
| --- | --- | --- | --- | --- |
| 2026-10-20 | [GET opcodes and type check](2026-10-20-get-opcodes.md) (backfill) | `c3015f1` | gen1 Nano | pass |
| 2026-10-24 | [bread-slice-core, serial burst and strict parsing](2026-10-24-core-and-serial.md) | `03089e1` | gen2 Nano, gen1 Nano Every | pass |
| 2026-10-25 | [Setpoint limits, heater faults, the lease and wide gains](2026-10-25-faults-lease-pid.md) | `236a0c2` | gen2 Nano | pass; open-thermocouple fault not reached, F3 skipped, P2 not checked; two spurious over-temperature latches |
| 2026-10-31 | [Opcode refusal, the fault latches and cut-short replies](2026-10-31-refusal-latch-bus.md) | `d0e6ced` | gen2 Nano | pass; 2 to 4 % of GET_STATE replies cut short (#81) |
| 2026-11-01 | [PID timing, the tc-select lock, amber, and the #81 bisect](2026-11-01-pid-tcsel-amber-bisect.md) | `a251158` | gen2 Nano | pass; #81 traced to the loop's masked windows |
| 2026-12-01 | [Rig reflash for run 1, and the off-setpoint fix](2026-12-01-rig-reflash.md) | `43f4535`, then `c4d0606` (no-rise fault off) | gen1 Nano | pass; `SET_SETPOINTS(0, 0)` accepted in open loop (#97); no heating run |
| 2026-12-01 | [PID gains in percent of the relay period](2026-12-01-pid-percent-gains.md) | `b65f12c` (no-rise fault off) | gen1 Nano | pass; on-time = kp × error at 10 s and 1 s periods; the integral comes off the period within about 4 s of the setpoint |
| 2026-12-01 | [Heater pad tuning in percent gains](2026-12-01-pad-tuning.md) | `8be2ca3` (no-rise fault off) | gen1 Nano | complete; kp 50 %/°C, ki 0.5 %/(°C·s) holds 25–40 °C within 0.2 °C mean |
| 2026-12-02 | [Rig reflash with bread-slice-core 0.2.1](2026-12-02-rig-reflash.md) | `257af38` (no-rise fault off) | gen1 Nano | pass; answers on bread-slice-core 0.2.1, caps `0xFFFF`, no faults; the watchdog fix not exercised |
| 2026-12-02 | [One relay edge each way per period, and the period-change PID restart](2026-12-02-relay-edges-period-change.md) | `490d3a6` (no-rise fault off) | gen1 Nano | pass; one on and one off edge per period, single clicks; an unchanged period keeps the PID, a changed one restarts it with no jump |
