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
command state. The main loop copies that state in short interrupt-masked
windows and acts on the copy, so a handler never switches a relay itself.

```mermaid
flowchart TB
    C["BREAD controller"]
    subgraph MCU["Nano / Nano Every"]
        H["CRUMBS handlers<br/>(I2C interrupt)"]
        S[("shared<br/>command state")]
        L["main loop:<br/>PID, relay windows,<br/>faults, holds"]
    end
    TC["thermocouples 1, 2<br/>(MAX6675)"]
    E["e-stop, D2"]
    R["relays and heaters<br/>D6; D7 on gen2"]

    C -- "I2C: SET_MODE,<br/>SET_SETPOINTS, SET_PID,<br/>SET_OPEN_DUTY, ..." --> H
    H -- "GET_STATE<br/>reply" --> C
    H -- write --> S
    S -- "masked snapshot,<br/>each reading or 10 ms" --> L
    L -- "temperatures,<br/>on-times, flags" --> S
    TC -- "SPI, every<br/>300 ms" --> L
    E --> L
    L --> R
```

`setup()` enables the e-stop input, starts CRUMBS and registers the
handlers, sets both relays off, then samples the e-stop for one second
before it enables the 1 s AVR watchdog. Each pass of `loop()` then runs, in
order:

```mermaid
flowchart TD
    S(["loop()"]) --> W["reset the AVR watchdog"]
    W --> E["e-stop: pressed zeroes<br/>setpoints and on-times,<br/>relays off"]
    E --> LED["status LED"]
    LED --> WD["command watchdog:<br/>a trip zeroes setpoints<br/>and on-times, relays off"]
    WD --> T{{"300 ms since<br/>the last reading?"}}
    T -- yes --> R["read both<br/>thermocouples"]
    R --> F["check heater faults"]
    F --> RC
    T -- no --> RC["relay control:<br/>hold, or snapshot,<br/>PID and relay windows"]
    RC --> SER["one serial<br/>command line"]
    SER --> DBG["debug output"]
```

### Heater control

Each heater has a mode, a setpoint and a relay period *P*, 100 to 10 000 ms
(default 1000). Closed loop, its PID computes once per thermocouple reading,
every 0.3 s, and its output, clamped to 0 to *P*, is the relay's on-time in
each period. Open loop, `SET_OPEN_DUTY` sets the on-time to a duty of the
period directly. A setpoint of 0 turns the heater off, and a heater whose
thermocouple reads open (NaN) gets an on-time of 0.

![One heater's control loop. The setpoint T* less the selected thermocouple reading T is the error e. PID_v1 computes on each reading, every 0.3 s: the integral I = clamp(I + Ki'·Ts·e, 0, P), and the on-time t_pid = clamp(Kp'·e + I − (Kd'/Ts)(T − previous T), 0, P). The gains K' are in ms of on-time as SET_PID sends them, or K' = K·P/100 from SET_PID_PCT, in percent of the period. The mode picks the on-time: closed loop t_pid, open loop d·P/100 from SET_OPEN_DUTY. A hold for the e-stop, a watchdog trip or a latched fault turns the relay off. Otherwise the relay window keeps the relay on while t − t0 < t_on, and advances t0 by P once t − t0 > P. The relay switches the heater, the MAX6675 converters read both thermocouples every 300 ms, and the selected one is fed back.]({{ '/figures/heater-loop.svg' | relative_url }})

The figure's symbols: *T\** the setpoint, *T* the selected thermocouple's
reading, *e* = *T\** − *T*, *P* the relay period in ms, *T<sub>s</sub>* = 0.3 s the
reading interval, *t*<sub>on</sub> the on-time per period in ms, *d* the
open-loop duty in percent.

The gains are in ms of on-time per period: *K<sub>p</sub>* ms per °C, *K<sub>i</sub>* ms per
°C s, *K<sub>d</sub>* ms s per °C. `SET_PID_PCT` sends them in percent of the period
instead. They are kept in percent and turned into ms at the heater's running
period, again after each `SET_PERIODS`. The derivative acts on the reading,
not the error, so a setpoint step does not kick it.

The relay is time-proportioned: on for the first *t*<sub>on</sub> ms of each
*P* ms period, off for the rest. A heater's thermocouple select can't change
while it heats in closed loop with a setpoint, since the swap would read as a
step in the measurement.

### Holds and faults

Three things turn both relays off and zero both setpoints and on-times. The
e-stop holds while it is pressed. A command-watchdog trip and a heater fault
latch until they are cleared. While any of them holds, mode, setpoint and
duty commands are refused, and after it ends nothing heats until new
setpoints or duties arrive.

```mermaid
stateDiagram-v2
    direction LR
    [*] --> Running
    Running --> EStop: e-stop pressed
    EStop --> Running: released<br/>(setpoints stay 0)
    Running --> WatchdogTrip: armed watchdog,<br/>bus silent for<br/>the timeout
    WatchdogTrip --> Running: CLEAR_WATCHDOG_TRIP<br/>or serial WDCLEAR
    Running --> Fault: a fault bit latches
    Fault --> Running: CLEAR_FAULTS<br/>or serial FAULTCLEAR
```

The heater faults are checked on each thermocouple reading, per heater:

| Fault | Latches when | Default |
| --- | --- | --- |
| over-temperature | in either mode, that many readings in a row above `RLHT_OVERTEMP_C` | 3 readings, 525 °C |
| no rise | closed loop with a setpoint: the PID output at or above `RLHT_NO_RISE_OUTPUT_PCT` of the period for `RLHT_NO_RISE_MS` with less than `RLHT_NO_RISE_DELTA_C` of rise | 90 %, 120 s, 2 °C |
| sensor | closed loop with a setpoint: that many open-thermocouple (NaN) readings in a row | 3 readings |

The defaults are starting values, not measured ones. A deployment sets them
for its equipment with build flags (`firmware/include/config.h`).

---
