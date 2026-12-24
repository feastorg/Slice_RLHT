---
title: "Hardware Revisions"
description: "Board generations, which archived boards they are, and their pin maps."
---

Which board generation is which, and how their pins differ.

## Generations

| | Board files | Relays | Thermocouples | Firmware profile |
|---|---|---|---|---|
| **Gen1** | `archive/hw_archive/osf_2022-05-19`, `osf_2022-06-30`, `osf_2023-02-01`, `osf_2023-12-06` | 1 | 2× MAX6675 | `gen1_nano`, `gen1_nanoevery` |
| **Gen2** | `archive/hw_archive/finn_recent` | 2 | 2× MAX6675 | `gen2_nano`, `gen2_nanoevery` |
| **G3** | `hardware/` | 1 AC channel: triac, bypass relay K_B, safety relay K_S | 2× MAX31855K at 3.3 V | **None yet** (#22) |

`hardware/` is not gen2. It uses MAX31855K converters, which the firmware's
MAX6675 driver cannot read, and routes the thermocouple pins differently.

## Gen1 and gen2: never mains

**Gen1 and gen2 boards are for 12 to 24 V heater supplies only, never mains.** The boards
are not built for it, whatever their relays carry. The smallest distance from the
copper of the relay contacts and heater terminals to the board's ground, which is the bus,
the Nano and USB, read from the board files:

| Board files | Distance to ground | Where |
|---|---|---|
| `osf_2022-05-19`, `osf_2022-06-30`, `osf_2023-02-01`, `osf_2023-12-06` (gen1) | 0.51 mm | relay pins 2, 3 and 4 to the ground pour, B.Cu |
| `finn_recent` (gen2) | 1.25 mm | all ten contact nets to the ground pour, B.Cu |
| `hardware/` (G3) | 8 mm | mains to low voltage; what it still needs is in the [README](../README.md) |

On gen1 the +12 V bus track also passes 1.04 mm from a contact. On `osf_2022-05-19`,
`osf_2022-06-30` and `osf_2023-02-01` the minus terminal of the heater supply (J4 pin 2)
is the board's ground itself. On gen2 two ground terminals (J8, J16) stand among the
heater terminals.

## Pin maps

Each net below is the Nano `A1` pad's net, read out of the PCB.

| Arduino pin | Gen1 | Gen2 | G3 (`hardware/`) |
|---|---|---|---|
| D2 | `/E_STOP` | `/E_STOP` | `ESTOP_SNS` (buffered E_STOP, read only) |
| D5 | — | `/LED` | `LED` |
| D6 | `/PWM` (relay K1) | `/Relay1` | `KB_DRV` (bypass relay K_B) |
| D7 | — | `/Relay2` | `TRIAC_DRV` (opto-triac, AC-coupled) |
| D8 | — | — | `HTR_EN` |
| D9 | — | — | `SENSE` (opto across the switch) |
| D10 | `/SS1` | `/SS1` | `CS1` |
| D11 | `/SS2` | `/SS2` | — (MOSI, unused) |
| D12 | `/TC_DATA` | `/TC_DATA` | `MISO` (SO through U7) |
| D13 | `/TC_CLK` | `/TC_CLK` | `SCK` |
| A0 | — | — | `CS2` |

— is unconnected.

## Gen1 has one relay

Gen1 has one relay, K1, driven from D6. D7 is not connected. Both thermocouple
channels are populated.

The gen1 firmware profile sets `RLHT_RELAY_COUNT` to 1 and does not define
`RELAY2`, so D7 is never driven. Channel-2 commands are still accepted, so the
wire format is the same on both generations, but they drive nothing:
`GET_STATE` never reports `RLHT_FLAG_RELAY2_ON` or a channel-2 on-time. A
channel can still read either thermocouple through `SET_TC_SELECT`.

`GET_CAPS` is the same on both generations, so a host cannot tell them apart
over the bus.

Gen1 has no status LED either: D5 is unconnected, and the gen1 profile compiles
the LED out (`RLHT_HAS_STATUS_LED`).

## Gen1 thermocouple T-

On gen1 the MAX6675's T- pin is not connected to ground. In all four gen1 board
files, U3 pin 2 (`/T-1`) and U4 pin 2 (`/T-2`) reach only the filter capacitor,
the ferrite bead and the thermocouple terminal (C3, FB2, J7; C6, FB4, J8). The
MAX6675 datasheet's pin description for T- reads "Alumel Lead of Type-K
Thermocouple. Should be connected to ground externally.", and under Open
Thermocouple:

> In order to allow the operation of the open thermocouple detector, T- must
> be grounded. Make the ground connection as close to the GND pin as possible.

The gen1 boards in use carry a hand rework for this: a solder bridge from pin 1
(GND) to pin 2 (T-) on each MAX6675. A gen1 board without the bridge has a
floating thermocouple input.

Gen2 (`finn_recent`) grounds T- in the layout: U3 and U4 pin 2 are on GND. The
current `hardware/` design uses MAX31855K converters, whose datasheet says the
opposite for T- ("Thermocouple Input. See Table 1. Do not connect to GND."), and
leaves it off GND.

Gen1 thermocouples also read high as the board warms, by about 2 °C after
hours powered (#86).
