---
title: "Architecture Overview"
description: "High-level architecture: electrical, firmware, and mechanical design notes."
---

Overview of the electrical, firmware, and mechanical design of this Slice.

## 🧠 Purpose

RLHT switches resistive heating elements through relays to hold them at a
set temperature, measured by type-K thermocouples. This page describes the
gen1 and gen2 boards and their firmware; the G3 board in `hardware/` has no
firmware yet (#22):

- Gen1 drives one heater relay, gen2 two. Both read two thermocouples through
  MAX6675 converters, and either heater can follow either thermocouple.
- Each heater runs closed loop, a PID on temperature whose output is the
  relay's on-time in each period, or open loop at a set duty.
- A BREAD controller commands it over I2C with CRUMBS. A held e-stop, a
  lapsed command watchdog, or a heater fault turns both relays off.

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
`gen2_nanoevery`. [Firmware](firmware/index.md) draws how it is structured,
the heater control loop, and the holds and faults.

---
