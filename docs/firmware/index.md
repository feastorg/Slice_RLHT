---
title: "Firmware"
permalink: /firmware/
description: "How the gen1 and gen2 firmware is structured, the heater control loop, and the holds and faults, as figures."
---

How the gen1 and gen2 firmware fits together, drawn. The
[Architecture Overview](../architecture.md) says what the boards do.

PlatformIO, Arduino framework, in `firmware/`. One build per board
generation and MCU: `gen1_nano`, `gen2_nano`, `gen1_nanoevery`,
`gen2_nanoevery`. The serial commands are in the
[firmware README](https://github.com/feastorg/Slice_RLHT/blob/main/firmware/README.md),
the wire format in `bread-crumbs-contracts` (`rlht_ops.h`). Libraries:
CRUMBS, PID_v1, MAX6675, and bread-slice-core (e-stop, command watchdog,
status LED).

## Structure

The CRUMBS handlers run in the I2C interrupt and only write the shared
command state: mode, setpoints, gains, periods, thermocouple selects and
open-loop duties. The main loop copies that state in short interrupt-masked
windows, on each reading and otherwise every 10 ms, and acts on the copy, so
a handler never switches a relay itself. Serial commands, read one line per
pass of the main loop, write the same state. The main loop writes back the
temperatures, on-times and flags that `GET_STATE` replies with. The relays
are on D6, and D7 on gen2; the e-stop is on D2.

![The firmware's parts: the BREAD controller talks I2C to the CRUMBS handlers, which write the shared state; the main loop and the shared state exchange a snapshot; the e-stop and the two MAX6675 thermocouple converters, over SPI, feed the main loop, which drives the relays and heaters. The handlers, shared state and main loop run on the Nano or Nano Every.](figures/structure.svg)

`setup()` enables the e-stop input, starts CRUMBS and registers the
handlers, sets both relays off, then samples the e-stop for one second
before it enables the 1 s AVR watchdog. Each pass of `loop()` then runs, in
order: the AVR watchdog reset; the e-stop, whose press zeroes the setpoints
and on-times and turns the relays off; the status LED (gen2); the command
watchdog, whose trip does the same; every 300 ms, a reading of both
thermocouples and the fault checks; relay control; one serial command line;
and debug output.

![One pass of loop(): AVR watchdog reset, e-stop, status LED, command watchdog; if 300 ms have passed since the last reading, read the thermocouples and check faults; then relay control, one serial line and debug output.](figures/loop.svg)

## Heater control

Each heater has a mode, a setpoint *T\** and a relay period *P*, 100 to
10 000 ms (default 1000). The figure shows one heater.

![Block diagram of one heater: T* minus T gives e, which passes the PI term Kp' + Ki'·Ts/(1 − z⁻¹); the derivative Kd'(1 − z⁻¹)/Ts of T is subtracted, and the sum saturates to 0 to P to give t_pid. The mode selector takes t_pid in closed loop, or the duty d scaled by P/100 in open loop, to give t_on. A switch opened by a hold leads to the relay window of period P, which drives the heater H(s) to T.](figures/heater-loop.svg)

Closed loop, PID_v1 computes once per thermocouple reading, so
*T<sub>s</sub>* = 0.3 s, with *e* = *T\** − *T* and *T* the selected
thermocouple's reading. Its integral and output are both clamped to 0 to *P*,
and the output is the relay's on-time in each period, in ms:

```text
I_k   = clamp(I_(k-1) + Ki' * Ts * e_k,  0, P)
t_pid = clamp(Kp' * e_k + I_k - (Kd' / Ts) * (T_k - T_(k-1)),  0, P)
```

The derivative acts on the reading, not the error, so a setpoint step does
not kick it. A setpoint of 0 turns the heater off, and a heater whose
thermocouple reads open, or whose converter is dead (NaN), gets an on-time of 0.

The gains *K′* are in ms of on-time: *K<sub>p</sub>′* ms per °C, *K<sub>i</sub>′*
ms per °C s, *K<sub>d</sub>′* ms s per °C, as `SET_PID` sends them.
`SET_PID_PCT` sends gains *K* in percent of the period instead. They are kept
in percent and turned into ms at the heater's running period, and again
after each `SET_PERIODS`. A period change keeps an open-loop heater's duty,
scaling its on-time, and restarts a closed-loop heater's PID from 0:

```text
K' = K * P / 100
```

Open loop, `SET_OPEN_DUTY` sets the on-time from a duty *d* in percent:

```text
t_on = d * P / 100
```

The relay window is time-proportioned. The relay is on for the first
*t*<sub>on</sub> ms of each *P* ms period and off for the rest; the period's
start *t₀* advances by whole periods once a period has passed. It switches
at most once on and once off per period: once off, it stays off until the
next period, even if *t*<sub>on</sub> rises.

```text
relay on  while  not off_in_period  and  t - t0 < t_on
```

Entering open loop zeroes both setpoints and on-times. A setpoint above 0
is refused in open loop, and `SET_OPEN_DUTY` in closed loop. A setpoint
above `RLHT_SETPOINT_MAX_C` (500 °C) is refused, and `RLHT_OVERTEMP_C` must
be above it.

A hold, below, opens the relay whatever the mode. A heater's thermocouple
select can't change while it heats in closed loop with a setpoint, since the
swap would read as a step in the measurement.

## Holds and faults

Three things turn both relays off and zero both setpoints and on-times. The
e-stop holds while it is pressed. A command-watchdog trip, when the watchdog
is armed and nothing has fed it for its timeout, latches until
`CLEAR_WATCHDOG_TRIP` or serial `WDCLEAR`. It boots disarmed unless built
with `RLHT_WATCHDOG_BOOT_MS`. Armed plainly, any valid command frame, reply
or serial line feeds it; armed as a commands-only lease, only `SET_MODE`,
`SET_SETPOINTS`, `SET_OPEN_DUTY` and `SET_WATCHDOG` do, so it trips while
`GET_STATE` polls still arrive. A heater fault latches until
`CLEAR_FAULTS` or serial `FAULTCLEAR`. While any of them holds, mode,
setpoint and duty commands are refused, and after it ends nothing heats
until new setpoints or duties arrive. The holds can overlap, and clearing
one does not lift the others.

![The holds: from Running, a press goes to E-stop, which returns on release; a lapsed watchdog goes to Watchdog trip, which returns on CLEAR_WATCHDOG_TRIP; a latched fault goes to Fault, which returns on CLEAR_FAULTS.](figures/holds.svg)

The heater faults are checked on each thermocouple reading, per heater:

| Fault | Latches when | Default |
| --- | --- | --- |
| over-temperature | whatever the mode or setpoint, that many readings in a row above `RLHT_OVERTEMP_C`, on either thermocouple | 3 readings, 525 °C |
| warming while off | whatever the mode, the on-time 0 for `RLHT_OFF_WAIT_MS` and then a rise of `RLHT_OFF_RISE_C`, above the last setpoint and the other heater | 5 min, 20 °C |
| no rise, full output | closed loop with a setpoint: the PID output at or above `RLHT_NO_RISE_OUTPUT_PCT` of the period for `RLHT_NO_RISE_MS` with less than `RLHT_NO_RISE_DELTA_C` of rise | 90 %, 120 s, 2 °C |
| no rise, any output | the same without that rise in its share of the longest heat-up, `RLHT_HEATUP_DEFAULT_H`, from `RLHT_DRIVEN_PCT` | 12 h, 10 % |
| sensor | closed loop with a setpoint: that many open-thermocouple (NaN) readings in a row | 3 readings |

The defaults are starting values, not measured ones. A deployment sets them
for its equipment with build flags (`firmware/include/config.h`), and the heat-up time of
a slow heater, which replaces the 120 s, also with serial `R1HEATUP=`. What the checks do not catch is in
[`firmware/README.md`](../../firmware/README.md#what-the-firmware-does-not-catch).
