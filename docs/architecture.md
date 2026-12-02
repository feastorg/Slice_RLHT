---
title: "Architecture Overview"
description: "High-level architecture: electrical, firmware, and mechanical design notes."
---

Overview of the electrical, firmware, and mechanical design of this Slice.

## 🧠 Purpose

RLHT switches resistive heating elements through relays to hold them at a
set temperature, measured by type-K thermocouples. This page describes the
gen1 and gen2 boards and their firmware, as built today:

- Gen1 drives one heater relay, gen2 two. Both read two thermocouples through
  MAX6675 converters, and either heater can follow either thermocouple.
- Each heater runs closed loop, a PID on temperature whose output is the
  relay's on-time in each period, or open loop at a set duty.
- A BREAD controller commands it over I2C with CRUMBS. A held e-stop, a
  silent bus with the command watchdog armed, or a heater fault turns both
  relays off.

[Hardware Revisions](hardware-revisions.md) maps each generation's pins.

## 🔌 Interfaces

| Signal | Connector | Direction | Voltage | Notes |
| ------ | --------- | --------- | ------- | ----- |
| ...    | ...       | ...       | ...     | ...   |

## 🪛 MCU Pin Mapping

| MCU Pin | Function | Net | Notes |
| ------- | -------- | --- | ----- |
| ...     | ...      | ... | ...   |

## 🔋 Power Domains

- Logic power: ...
- High-current domain: ...

## 🧩 Mechanical

- Mounting pattern: ...
- Dimensions: ...
- Notes: ...

## 🧱 Firmware

PlatformIO, Arduino framework, in `firmware/`. One build per board
generation and MCU: `gen1_nano`, `gen2_nano`, `gen1_nanoevery`,
`gen2_nanoevery`. The serial commands are in the
[firmware README](https://github.com/feastorg/Slice_RLHT/blob/main/firmware/README.md),
the wire format in `bread-crumbs-contracts` (`rlht_ops.h`). Libraries:
CRUMBS, PID_v1, MAX6675, and bread-slice-core (e-stop, command watchdog,
status LED).

### Structure

The CRUMBS handlers run in the I2C interrupt and only write the shared
command state: mode, setpoints, gains, periods, thermocouple selects and
open-loop duties. The main loop copies that state in short interrupt-masked
windows, on each reading or at most every 10 ms, and acts on the copy, so a
handler never switches a relay itself. The main loop writes back the
temperatures, on-times and flags that `GET_STATE` replies with. The relays
are on D6, and D7 on gen2; the e-stop is on D2.

![The firmware's parts: the BREAD controller talks I2C to the CRUMBS handlers, which write the shared state; the main loop and the shared state exchange a snapshot; the e-stop and the two MAX6675 thermocouple converters, over SPI, feed the main loop, which drives the relays and heaters. The handlers, shared state and main loop run on the Nano or Nano Every.]({{ '/figures/structure.svg' | relative_url }})

`setup()` enables the e-stop input, starts CRUMBS and registers the
handlers, sets both relays off, then samples the e-stop for one second
before it enables the 1 s AVR watchdog. Each pass of `loop()` then runs, in
order: the AVR watchdog reset; the e-stop, whose press zeroes the setpoints
and on-times and turns the relays off; the status LED; the command
watchdog, whose trip does the same; every 300 ms, a reading of both
thermocouples and the fault checks; relay control; one serial command line;
and debug output.

![One pass of loop(): AVR watchdog reset, e-stop, status LED, command watchdog; if 300 ms have passed since the last reading, read the thermocouples and check faults; then relay control, one serial line and debug output.]({{ '/figures/loop.svg' | relative_url }})

### Heater control

Each heater has a mode, a setpoint *T\** and a relay period *P*, 100 to
10 000 ms (default 1000). The figure shows one heater.

![Block diagram of one heater: T* minus T gives e, which passes the PI term Kp' + Ki'·Ts/(1 − z⁻¹); the derivative Kd'(1 − z⁻¹)/Ts of T is subtracted, and the sum saturates to 0 to P to give t_pid. The mode selector takes t_pid in closed loop, or the duty d scaled by P/100 in open loop, to give t_on. A switch opened by a hold leads to the relay window of period P, which drives the heater H(s) to T.]({{ '/figures/heater-loop.svg' | relative_url }})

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
thermocouple reads open (NaN) gets an on-time of 0.

The gains *K′* are in ms of on-time: *K<sub>p</sub>′* ms per °C, *K<sub>i</sub>′*
ms per °C s, *K<sub>d</sub>′* ms s per °C, as `SET_PID` sends them.
`SET_PID_PCT` sends gains *K* in percent of the period instead. They are kept
in percent and turned into ms at the heater's running period, and again
after each `SET_PERIODS`:

```text
K' = K * P / 100
```

Open loop, `SET_OPEN_DUTY` sets the on-time from a duty *d* in percent:

```text
t_on = d * P / 100
```

The relay window is time-proportioned. The relay is on for the first
*t*<sub>on</sub> ms of each *P* ms period and off for the rest; the period's
start *t₀* advances by *P* once a period has passed:

```text
relay on  while  t - t0 < t_on
```

A hold, below, opens the relay whatever the mode. A heater's thermocouple
select can't change while it heats in closed loop with a setpoint, since the
swap would read as a step in the measurement.

### Holds and faults

Three things turn both relays off and zero both setpoints and on-times. The
e-stop holds while it is pressed. A command-watchdog trip, when the watchdog
is armed and the bus has been silent for its timeout, latches until
`CLEAR_WATCHDOG_TRIP` or serial `WDCLEAR`. A heater fault latches until
`CLEAR_FAULTS` or serial `FAULTCLEAR`. While any of them holds, mode,
setpoint and duty commands are refused, and after it ends nothing heats
until new setpoints or duties arrive.

![The holds: from Running, a press goes to EStop, which returns on release; a silent bus goes to WatchdogTrip, which returns on CLEAR_WATCHDOG_TRIP; a latched fault goes to Fault, which returns on CLEAR_FAULTS.]({{ '/figures/holds.svg' | relative_url }})

The heater faults are checked on each thermocouple reading, per heater:

| Fault | Latches when | Default |
| --- | --- | --- |
| over-temperature | in either mode, that many readings in a row above `RLHT_OVERTEMP_C` | 3 readings, 525 °C |
| no rise | closed loop with a setpoint: the PID output at or above `RLHT_NO_RISE_OUTPUT_PCT` of the period for `RLHT_NO_RISE_MS` with less than `RLHT_NO_RISE_DELTA_C` of rise | 90 %, 120 s, 2 °C |
| sensor | closed loop with a setpoint: that many open-thermocouple (NaN) readings in a row | 3 readings |

The defaults are starting values, not measured ones. A deployment sets them
for its equipment with build flags (`firmware/include/config.h`).

---
