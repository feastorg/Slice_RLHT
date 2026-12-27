# Relay Heater Controller (RLHT)

The AC heater slice for BREAD: one mains heater channel under PID control, with
two thermocouple inputs.

RLHT drives one resistive AC heater from a BREAD backplane:

- **Rating:** one channel, 10 A continuous, up to 240 VAC.
- **Control input:** TC1, a type K thermocouple read by a MAX31855K.
- **Over-temperature monitor:** TC2, a second MAX31855K on the heater itself. It
  has its own probe and converter, but shares the Nano, the SPI lines and the
  3.3 V with TC1, so it is not an independent protection: the external thermal
  cutoff is.
- **Bus:** the BREAD slice interface (SI1), I2C to the host, E_STOP, INT and
  SYNC, on an Arduino Nano.

The other heating and switching slices: HEAT drives DC heaters (12-24 V) with
MOSFETs, RLAY switches general on/off loads with relays, and the THRM slices
only read temperatures. Mains is allowed only on RLAY, RLHT and VCAC, which
measures AC voltage.

**Board:** S, 70 × 100 mm · **MCU:** Arduino Nano, socketed ·
**Generation:** G3 · details in [`slice.yaml`](slice.yaml)

**Site:** [schematic, board renders, fab outputs and case](https://feastorg.github.io/hardware/Slice_RLHT/)

**Safety: no board goes on mains until it has passed every step of
[Before mains](docs/testing.md#g3-before-mains), in order.** No G3 board has.
The slice switches one heater at up to 240 VAC, 10 A continuous. Build, wire
and test it only inside the mains case variant, with the cover screwed down and
the cord unplugged whenever the case is open. Read [Wiring](#wiring),
[the thermal cutoff](#required-an-external-thermal-cutoff) and
[thermocouple probes](#thermocouple-probes-on-mains-heaters) before wiring.
**With USB in the Nano, the heater can come back on by itself when the 12 V returns.**
Press the stop, or take USB out, before you switch the 12 V on again: see
[E-stop](#e-stop).

## Connections

The mains terminal and the thermocouple terminals sit on the right-hand edge,
top to bottom.

| Ref | Label on the board | What it carries |
| --- | --- | --- |
| J5 | L IN / L OUT | pin 2 (L IN): mains line in; pin 1 (L OUT): switched line out to the heater. Mains. |
| J2 | TC1 | control thermocouple, type K: pin 2 T+ (upper, `TC1 +`), pin 1 T− (lower, `TC1 -`) |
| J3 | TC2 | over-temperature thermocouple on the heater, type K: pin 2 T+ (upper, `TC2 +`), pin 1 T− (lower, `TC2 -`) |

`TC1 -` and `TC2 +` stand side by side in the gap between the two blocks: `TC1 -`
belongs to J2 above it, `TC2 +` to J3 below it.

F1 (T12.5A, 5×20 mm, in clips) sits above J5 on the same edge. JP1 (BENCH) is a
solder jumper beside the bus socket; see [E-stop](#e-stop).

## Nano pin map

| Pin | Net | Purpose |
| --- | --- | --- |
| D2 | ESTOP_SNS | E-stop input, LOW = stop (buffered) |
| D3 | INT | bus interrupt |
| D4 | SYNC | bus sync |
| D5 | LED | WS2812B status LED (D1) |
| D6 | KB_DRV | bypass relay K_B coil |
| D7 | TRIAC_DRV | opto-triac LED, AC-coupled (edge refresh) |
| D8 | HTR_EN | heater enable, ANDed with E-stop into +12V_SW |
| D9 | SENSE | AC-input opto across the switch (U9) |
| D10 | CS1 | TC1 MAX31855K chip select |
| D12 / D13 | MISO / SCK | hardware SPI to both MAX31855K |
| A0 | CS2 | TC2 MAX31855K chip select |
| A4 / A5 | I2C_DAT / I2C_CLK | bus I2C |
| A6 | RLY_SNS | the relays' supply +12V_SW, times 0.19: 2.3 V at 12 V |

## Status

- Built: the G3 board is not yet built. Its silkscreen title reads "BREAD
  Slice / Relay Heater Controller / SLC_RLHT / G3 r1 11-2026". Gen1 and gen2
  boards are built and in use: the bench records run on them.
- Assembly: 66 parts are placed by JLC, on both sides. These 15 are soldered by
  hand: the mains parts (F1 with its clips FC1 and FC2, C16, J5, K1, K2, Q4, R30,
  RV1, U8 and U9), the module and connectors (A1, J1, J2, J3) and the LED (D1). R30
  is on the back: keep it clear of the case's plastic, because it takes 18 W if C16
  shorts with a 240 Ω heater. Fit RV1 upright, clear of its neighbours: its coating is
  not insulation.
- Assembly: snap the JLC panel's rails off and sand the edge before soldering
  the hand parts; a break-off tab sits partly in front of D1.
- Tested: the firmware on gen1 and gen2 boards, in the
  [bench records](docs/bench/README.md). Nothing on G3: do the
  [first power-up](docs/testing.md) first, then
  [Before mains](docs/testing.md#g3-before-mains).
- Old files: `hardware/outputs.zip` holds Gerbers of an earlier board, dated
  2024-09-29. Do not order from it: G3's files come from the release build.
- Known issues: the open issues, among them
  [#109](https://github.com/feastorg/Slice_RLHT/issues/109) and
  [#22](https://github.com/feastorg/Slice_RLHT/issues/22) (the G3 firmware
  profile), [#19](https://github.com/feastorg/Slice_RLHT/issues/19) (design
  sign-off), [#49](https://github.com/feastorg/Slice_RLHT/issues/49) (thermal
  protection), [#86](https://github.com/feastorg/Slice_RLHT/issues/86) (the
  cold-junction error, to be measured on G3) and
  [#88](https://github.com/feastorg/Slice_RLHT/issues/88) (the no-rise check);
  see [all open issues](https://github.com/feastorg/Slice_RLHT/issues).

## Use

Firmware: `firmware/` in this repo, a PlatformIO project with gen1 and gen2
profiles (see [`firmware/README.md`](firmware/README.md)). Those builds enable
the Nano's internal pull-up on the e-stop, as a G2 board needs. A G3 profile
must read the e-stop (D2) with no internal pull-up, as
[Slice firmware](https://github.com/feastorg/bread-infra/blob/main/spec/slice/firmware.md#e-stop-input)
requires of a G3 board.

### Firmware status

The gen3 firmware is not written yet. This revision is hardware only; the
existing gen1 and gen2 profiles do not run a G3 board. `firmware/g3-bench/` is a sketch
for the [first power-up](docs/testing.md) of a G3 board, for 12 V only and never for
mains; it has not run on a board. Open items:

- an `RLHT_HW_GEN=3` profile: one channel, both thermocouples, the MAX31855
  driver (#22, #8), and the ESTOP_SNS and HTR_EN pins;
- the G3 pin map: D2 ESTOP_SNS, D6 KB_DRV, D7 TRIAC_DRV, D8 HTR_EN, D9 SENSE,
  D10 CS1, D12 MISO, D13 SCK (hardware SPI), A0 CS2, A6 RLY_SNS;
- the hybrid sequencer, run from a 1 ms timer interrupt (#109). Turn on: triac
  LED at t0, K_B coil at t0 + 20 ms, LED off at t0 + 45 ms. Turn off: LED at
  T_on − 40 ms, coil off at T_on − 35 ms, LED off at T_on;
- refreshing TRIAC_DRV (a short low pulse every 5 ms at most) while the triac
  is to conduct, within the hardware gate limit (11 to 45 ms after the last
  edge);
- a minimum on and off time of 80 ms, with a sigma-delta remainder carried
  forward;
- the window period: 1 s or more, default 2 s, with 10 s or more suggested
  above about 1 kW;
- the start-up self-test: with HTR_EN low, SENSE must show no mains pulses
  (pulses mean that K_S is welded, or Q3 or Q2 is shorted). Then raise HTR_EN and wait
  30 ms (K_S closes at zero current); SENSE must read open, which means a pulse in
  both half-cycles, two per mains period (100 or 120 per second). One per period
  means that the pair conducts one way, as with a triac shorted in one direction:
  the heater gets about half power with no command. That, or SENSE stuck low or
  high, is a fault. Then gate the triac for one half-cycle and SENSE must read
  closed;
- the same count of two pulses per period in every off time of a window, not only
  at the start;
- **HTR_EN never goes high again by itself.** After a stop, a fault, a reset or a lost
  12 V it stays low until a new command;
- RLY_SNS on A6, read at least every 10 ms, but not in the first 100 ms after HTR_EN
  changes. Counts of 1023 with the 5 V as reference:
  - below 300 (about 7.7 V on the rail) while HTR_EN is high: the relays' supply is
    missing, through a stop or **a lost 12 V. That counts as a stop:** drop HTR_EN at once;
  - above 60 (about 1.5 V) while HTR_EN is low: Q3 or Q2 is shorted, one of their gate
    joints is open, or HTR_EN's pin is stuck high. Keep K_B and the triac off, do not
    heat, and report it;
  - above 650 (about 17 V) at any time: R33 or R34 is shorted, R35 is open, or the bus is
    far too high. Do not heat, and report it;
  - before each heat it must have seen both states: 60 or less with HTR_EN low, then 300
    to 650 once the 100 ms are over. An open joint at A6 floats, and does not follow
    HTR_EN;
- HTR_EN low whenever no heat is wanted (setpoint 0, open duty 0 or a hold), so
  that K_S is open and RV1, Q4, C16 and R30 are off the mains. Turn the pair off
  first, by its normal turn-off, and only then drop HTR_EN, so that K_S does not break
  the load. On a fault, drop HTR_EN at once. Raise it, and run the self-test, before the
  next heat;
- a fault when TC1 and TC2 disagree by more than a limit set for the heater, or
  when one falls while the heater warms;
- the AVR watchdog, enabled: a reset releases HTR_EN and R13 pulls it low, but
  a hang without a reset holds both relays closed;
- a sensor fault on an all-zero MAX31855K frame: R3 holds SO low, so a missing
  or dead converter reads as 0 °C, which calls for full heat;
- faults: stuck closed (drop HTR_EN, which opens K_S), K_B not closed (SENSE
  open after t0 + 45 ms), and load or TCO open;
- never refreshing TRIAC_DRV past t0 + 45 ms while K_B should be closed;
- a K_B operation counter in EEPROM, written every 1000 operations;
- new GET_CAPS bits, fault bits and a relay count in `rlht_ops`
  (bread-crumbs-contracts), as a follow-up there, **and SENSE's pulse count, the
  self-test's result and RLY_SNS as replies on the bus: stages 4 to 6 of Before mains run
  without USB**.

## The hybrid switch

The heater current passes through a series safety relay and then a triac with a
bypass relay across it:

```
L_IN -> F1 (T12.5A) -> K_S -> [ Q4 triac  ||  K_B ] -> L_OUT -> external TCO -> heater -> N
                                RV1, and R30 + C16, across the pair
```

- **Q4** (ST T1635T-8G: 800 V, 16 A, ITSM 120 A at 20 ms; ST DS12734 Rev 1
  p2), with zero-crossing drive through a MOC3083 opto-triac, makes and breaks
  the current in normal operation, so neither relay contact switches under
  load. On E-stop or HTR_EN low both relays open together, with the gate drive
  removed, and a relay contact breaks the load current (G2RL-1A-E: 30,000
  operations at 16 A 250 VAC resistive, Omron J117-E1-17 p3).
- **K_B** (Omron G2RL-1A-E, 16 A 250 VAC, J117-E1-17 p2) is energised 20 ms
  after the triac and closed by 35 ms (operate time 15 ms max, J117-E1-17
  p3). It carries the current while the heater is on, then opens before the
  triac stops.
- **K_S** (Omron G2RL-1A-E) is in series with the pair. It opens on E-stop or on
  a fault, whatever the pair is doing.
- **RV1** (TDK S10K275) clamps surges across the pair at 710 V at 25 A, which
  is why Q4 and U8 are rated 800 V (DS12734 p2; MOC3083M/D p3). It has no thermal
  protection: an aged varistor can pass current through the heater that F1 never
  sees. The firmware therefore opens K_S whenever no heat is wanted. RV1 still stays
  on the mains during the off part of each window while the heater is in use.
- **R30 and C16** (22 Ω pulse-proof 2512, 22 nF X2) slow the voltage step on Q4 and
  U8 when K_S closes. With K_S closed they pass 2.0 mA at 240 VAC 60 Hz through a
  heater that is off, and with the SENSE chain's 1.7 mA about 2.6 mA in all. K_S
  open stops both. R22 to R24 discharge C16 within 20 ms. An X2 capacitor loses
  capacitance with age, and the voltage step grows as it does: measure C16 at each
  service, and replace it below 17.6 nF (-20 %).
- **U9** (SFH620A-3X016 AC-input opto) watches the voltage across the pair. It tells
  the firmware whether the pair is open or closed, and whether the heater or
  its thermal cutoff is open.

U8 and U9 carry the insulation between mains and the bus, so buy the exact
parts: MOC3083TVM (0.4 in leads, IEC 60747-5-5; MOC3083M/D p2, p9) and
SFH620A-3X016 (10.16 mm leads and the VDE option; the -3X006 has no VDE
approval, Vishay 83675 Rev 2.4 p2).

A hardware limit keeps the triac gate from staying on: the opto-triac LED is
AC-coupled from the Nano (C15 100 nF into R27 220 kΩ), so Q6 conducts for 15
to 35 ms after an edge from rest at nominal values, and 13.6 to 44.8 ms with
tolerances. D7 clamps the gate node to about -0.6 V on each low pulse, so a
refresh edge rises to about 4.4 V. With C15 -10 % and R27 -1 % (tau 19.6 ms),
the gate is about 2.6 V after 10 ms, against VGS(th) up to 2.5 V; after 5 ms
it is about 3.4 V. Q6 conducts for at least 11.1 ms after a refresh edge, so
the firmware refreshes the edge every 5 ms at most while the triac should
conduct.

## E-stop

E-stop is a hardware cut, as on HEAT. The bus E_STOP line passes a 1 kΩ series
resistor and a Schmitt buffer, with a 100 kΩ pull-down so an unwired line reads
as stopped. The buffered E_STOP and the Nano's HTR_EN line are ANDed by two
transistors that switch the +12V_SW rail. +12V_SW is the only supply for both
relay coils and the opto-triac LED, so:

- E_STOP low (or unwired) opens K_S and K_B and removes the triac gate drive.
  Firmware cannot override it.
- HTR_EN low does the same; the firmware uses it on a fault.
- Losing 5 V, or a Nano held in reset, does the same: R13 pulls HTR_EN low.
- 12 V on the 5 V rail ends the same way. If U1's upper switch shorts, L1 carries
  12 V onto +5V. D8 (SMCJ5.0A) holds the rail at 7.3 V or less (calculated for 20 A)
  until F2 (1 A, ahead of U1) opens, within about 2 ms at 5 A or more. Then +5V is
  gone. 7.3 V is above the absolute maximum of U4 (6.5 V) and of the Nano's chip
  (6.0 V), so replace the Nano, U4, U5 and U7 after this fault. F2 does not feed
  the relays. Two limits:
  - **This holds only with no USB cable in the Nano.** USB brings +5V back after F2
    has opened, to a Nano and a U4 that were just above their maximum. **Never heat
    with USB connected,** and never leave a heating board alone.
  - A U1 that is only partly shorted may pass too little for F2, which opens within
    60 s only at 2 A or more (Bourns SF-1206F). +5V then stays near D8's 6.4 to 7 V.
- The 5 V buck starts at about 7.6 V on the bus (8.1 V at most) and stops at about
  6.7 V (7.4 V at most), so it stays off while only USB feeds the Slice.
- The diode D9 (B340A, between F2 and U1) keeps USB off the 12 V, so a lost 12 V opens both relays
  with USB in too. On USB alone this Slice puts only the diode's leakage on the bus:
  under 0.5 V across 1 kΩ at room temperature (calculated). Unplug USB before you switch
  the Loaf off all the same: other Slices may lack this diode, and then put about 4 V
  there.
- **The hardware does not remember a stop.** When E_STOP is released and HTR_EN is still
  high, both relays can close again by themselves. The firmware must drop HTR_EN at a stop
  and raise it only on a new command.
- **With USB in, the relays close again by themselves when the 12 V returns.** The Nano
  runs on from USB, and both relays close again if E_STOP reads "run" and the firmware
  still asks for heat. **The G3 firmware must not allow that**
  ([Firmware status](#firmware-status)): RLY_SNS shows it that the relays' supply is
  gone, and that has to count as a stop. A gap of less than about 25 ms can go unseen.
  If the controller that feeds the stop line went off too, the relays can close when it
  comes back.
  Press the stop, or take USB out, before you switch the 12 V on again.
- RLY_SNS is +12V_SW through R33 and R34 (47 kΩ each) and R35 (22 kΩ), with C17 (1 µF)
  at A6. It is an input only and cannot turn a relay on. Two resistors stand in series at
  the top, so that one short does not put 12 V on the Nano. When the coils switch off,
  +12V_SW swings to about -20 V for a few milliseconds, and C17 keeps A6 above 0 V
  (simulated). If R33 or R34 opens, or R35 or C17 shorts, A6 reads 0 and the firmware
  does not heat.
- An open U4 output opens both relays too: R17 (1 kΩ) holds the node below 0.3 V, with
  or without D2's internal pull-up (20 kΩ or more, through R14).
- JP1 (BENCH) ties E_STOP high for bench work without a backplane. Leave it
  open in a loaf (the silk beside it reads OPEN IN LOAF): closed, it pulls the
  shared bus E_STOP line up through R12 and R10 (11 kΩ), so one bridged slice
  can make an open bus line read high on every slice in the loaf.

Two resistors limit what a single fault takes away:

- R18 (220 kΩ) stands between U4 and Q1's gate. With Q1 shorted, E_STOP no
  longer opens the relays in hardware; HTR_EN still does. Before this
  change, a gate-to-drain short lost both. R18 holds Q3's gate-source voltage to 0.35 V at 13.2 V then,
  against a threshold of 1.7 V or more at 25 °C (AOD4185 Rev 4.2 p2). R19
  (1 MΩ) holds Q1 off if R18 opens.
- R29 stands in parallel with R15, so losing one still turns Q3 off.

The added delay is about 40 µs (simulated), against the relay's release time of
5 ms.

The cut has one channel. These single faults defeat a part of it:

| Fault | What no longer works | What still turns the heater off |
| --- | --- | --- |
| Q1 shorted, drain to source or gate to drain, or its gate joint open | E_STOP | HTR_EN low; the firmware still sees the stop on ESTOP_SNS |
| U4 output stuck high | E_STOP, and ESTOP_SNS reads "run" | HTR_EN low, on a bus command or a heater fault |
| R11 open | an unwired E_STOP may not read as a stop | E_STOP driven low; HTR_EN low |
| R14 open | ESTOP_SNS: the firmware may not see the stop | E_STOP, in hardware; HTR_EN low |
| Q2 shorted, or its gate joint open | HTR_EN, so also a reset. RLY_SNS shows it | E_STOP; the firmware through K_B and the triac |
| Nano hung, or D8 stuck high | HTR_EN | E_STOP; after a hang, the watchdog's reset |
| R13 open | HTR_EN during a reset | E_STOP; HTR_EN once the firmware runs |
| Q3 shorted, or its gate joint open | E_STOP and HTR_EN: K_S stays closed. RLY_SNS shows it | the firmware through K_B and the triac |
| Q5 shorted or K_B welded | K_B: the heater is on while K_S is closed | E_STOP or HTR_EN, through K_S |
| Q6 or U8's output shorted | the triac gate: it is on while K_S is closed | E_STOP or HTR_EN, through K_S |
| C15 shorted or R27 open | the gate limit: a hung D7 can hold the triac on | TRIAC_DRV low; E_STOP or HTR_EN, through K_S |
| Q4 or RV1 shorted | the pair: the heater is on while K_S is closed | E_STOP or HTR_EN, through K_S |
| Q4 shorted in one direction | the pair: about half power while K_S is closed | E_STOP; HTR_EN, if the firmware counts SENSE's pulses |
| C16 shorted | the pair: current through R30 until R30 burns open. SENSE may still read open | E_STOP or HTR_EN, through K_S |
| U1's upper switch shorted | the 5 V rail: 12 V reaches it until F2 opens | with no USB cable in the Nano, both relays open by themselves when +5V is gone |
| The diode D9 shorted, with USB in | a lost 12 V: about 4 V stays on the coils (calculated) and may hold both relays | E_STOP or HTR_EN |
| K_S welded | K_S | the firmware or E_STOP, through K_B and the triac |

An open R15, R17, R19, R29, R32, D8, R30, C16 or C17, or a shorted R18, R31 or D9, changes
nothing that can be seen from outside, so measure them when the board is built. With D9 open the
board runs only while USB is in. With D8 open, a short in U1 can take E_STOP and HTR_EN
together. With R32 open or R31 shorted, +5V can rise too high when the Loaf comes back
with USB in.

One of these with a second one, or with a hidden one, can leave only the
external thermal cutoff and the supply: both relays welded by a short circuit,
for example. After F1 blows, replace K1, K2 and Q4 before the board is used
again.

Other limits:

- When K_S closes at a voltage peak, the voltage across Q4 and U8 steps up. Q4
  withstands 2000 V/µs at 125 °C (DS12734 p2) and U8 600 V/µs at least (MOC3083M/D
  p4). Simulated at the 264 VAC peak with a 24 Ω heater, and R30 and C16 at their
  worse tolerance:

  | Total loop inductance, heater cable included | Without R30 and C16 | With them |
  | --- | --- | --- |
  | 5 µH | 7600 V/µs | 1320 V/µs |
  | 10 µH | 5700 V/µs | 740 V/µs |
  | 20 µH | 4200 V/µs | 410 V/µs |
  | 100 µH | 2000 V/µs | 190 V/µs |
  | 500 µH | 900 V/µs | 100 V/µs |

  So U8 is inside its limit from about 13 µH up, and not on a stiffer supply. The
  simulation takes 330 pF for Q4 and RV1, which their data sheets do not give, and no
  contact bounce. Measure it on the first board.
- **Heater off is not dead.** With K_S closed, L OUT is live even with the heater
  disconnected or the TCO open: R30, C16 and the SENSE chain put nearly the full line
  voltage on it and can drive 2.6 mA at 240 VAC, 3.2 mA at 264 VAC and worst
  tolerances. A 30 mA RCD does not trip on that. Unplug the cord before touching J5 or
  the heater wires.
- K_S is not an isolator either: its contact is a micro-disconnection (Omron
  J117-E1-17 p7).
- On a 240 V split-phase supply (two hot wires, as in North America) the
  other hot wire stays connected to the heater with the relays open. The
  supply needs a two-pole disconnect.

## Wiring

The board switches L only, as gen2 did. N and PE run from the mains cord to
the heater cord without passing through the board; the mains case must provide
that joint and its strain relief.

**Heater off is not dead: L OUT stays live. Unplug the cord before touching J5 or the
heater wires** (see "Other limits" above).

```
             mains cord in                      heater cord out
             L ─────────┐                   ┌──────── L ── TCO ── heater ──┐
                        │                   │                              │
   J5  pin 2 "L IN" ────┘   J5 pin 1 "L OUT"┘                              │
             N ───────────────── (in the case) ────────── N ───────────────┘
             PE ──────────────── (in the case) ────────── PE ── heater sheath / frame

   J2  TC1 (control)        J3  TC2 (over-temperature, on the heater)
```

- **J5:** Phoenix SPT 2,5/2-H-5,0 push-in terminal, 2.5 mm² wire with
  ferrules: switched L in and L out.
- **J2, J3:** thermocouple terminals, type K, + and - as marked on the board.
- **F1:** Schurter 0001.2515, a 5×20 mm ceramic T12.5A time-lag fuse, 250 VAC,
  in two Keystone 3517 clips (15 A UL; the channel is rated 10 A). Both are in
  the BOM: F1, and FC1 and FC2. Do not fit a T16A: it is above the clips'
  rating.
- **What F1 protects:** the wiring, not the triac. It melts at 563 A²s (Schurter
  SPT 5x20, at 125 A) and Q4 is rated 95 A²s, so a short circuit can fail Q4
  first. It carries 18.75 A for at least 30 minutes, so the branch breaker must
  be 15 or 16 A.
- **Supply:** F1 breaks 500 A at 250 VAC (same sheet, note 4). The prospective
  fault current at the cord must be 500 A or less, which at 240 V is a supply
  loop of 0.48 Ω or more. A breaker's current rating does not limit it. Measure
  the loop, or put a current-limiting fuse upstream that lets less than 500 A
  through at the supply's fault current.

## Required: an external thermal cutoff

Every heater on this slice needs an independent thermal cutoff (TCO) in its
own power path, in series with the heater on L_OUT (#49). The firmware's
over-temperature and no-rise checks supplement the TCO; they do not replace
it. Choose a TCO rated for the heater current and a trip temperature below the
heater's safe limit, mounted on the heater.

## Thermocouple probes on mains heaters

The thermocouple inputs are SELV and are not isolated from the bus. On a
Class I heater (earthed metal sheath), use **ungrounded-junction sheathed
probes only**. A grounded or exposed junction touching a live part would put
mains on the bus. G3 adds no isolation hardware for this; isolated
thermocouple front ends are a future idea.

## Mains case

**No mains case exists yet. The case on the site is the standard one: never use
it with mains.** The mains case will have flame-rated material (V-0 PETG or
PC-FR), a screw-secured cover, cord grips, an internal wall between the mains
and thermocouple wiring, baffled vents and a "disconnect mains" label. Its
design is a pending follow-up in bread-mechanical.

## The board

S format, 70 × 100 mm, two layers of 2 oz copper.

- **Isolation barrier:** a stepped band 8 mm wide with no copper on either
  layer separates the mains block (top right) from the SELV side (left column
  and the thermocouple block, bottom right). The relays and both optos
  straddle it.
- **Mains spacing**, checked by `hardware/BREAD_Slice.kicad_dru`, reading
  IEC 60664-1 at OVC III, PD2, material group III, 250 V (TI SLUP421 Tables
  F.1, F.2 and F.4), for altitudes up to 2000 m:
  - 5.6 mm mains to SELV (reinforced);
  - 1.5 mm between other mains nets (functional; the 4 kV of OVC III asks
    3.0 mm of basic insulation, Table F.2), with two exceptions: 0.94 mm between
    U9's pins 1 and 2, its LEDs, with about 1.2 V across them; and 0.94 mm from
    U8's unused pin 5 to its pins 4 and 6, so 1.88 mm in total between those two.
    R30 and C16 keep it too: 1.6 mm from their joint to the heater output;
  - 3.0 mm from the live input and the fused live to the heater output, where
    an arc would bypass the relays. It is measured to the copper, the fuse clips
    and caps, and Q4's tab and leads. J5's inner metal and RV1's leads and disc
    are not measured: J5 carries its own rating, and RV1 must stand upright. The
    fuse clips are 6.4 mm wide (Keystone M75 p52) on 2.7 mm
    pads, and Q4's tab is the heater output. In DRC, a rule area inside F1's
    footprint, which moves with F1, and F1's courtyard hold this. The rules match
    net names and references: after renaming a net, a sheet or a part, check that
    they still fire;
  - 5.6 mm from mains copper and the fuse clips to the board edge;
  - 8.1 mm from mains copper to the edge of the mounting hole beside it
    (10.6 mm from its centre).
- **Mains copper:** 2 oz, poured on both layers and solid-connected to the
  pads. The narrowest cross-section of the continuous path is 7.8 mm over the
  two layers. As one conductor (IPC-2221, external) it rises 2.8 °C at 10 A,
  4.6 °C at 12.5 A and 8.1 °C at 16 A. The triac's own branch is narrower: a
  1.0 mm neck on the top beside Q4's pin 1, in parallel with the bottom pour and
  five 0.6 mm vias. It carries the load for about 85 ms in each window, which at
  2 s and 10 A is 2.1 A rms. The relays, the fuse and its clips make
  most of the heat, not the copper. Confirm on the bench. If a board is made in
  1 oz, solder a 1.5 mm² tinned bus bar along the load path.
- **Thermocouples:** each MAX31855K runs at 3.3 V behind level shifters, with
  its T pins within 3 mm of the terminal pins (pad edge to pad edge;
  4.85-5.01 mm centre to centre), on a shared ground pour, and at least 25 mm
  from the relays and the triac (#86). U2, the nearer, is 31.1 mm from the triac's pads
  and 49.4 mm from K2's (pad edge to pad edge; 33.7 and 52.1 mm from its
  centre). The nearest mains copper to U2 is C16's two pins, at 10.0 mm. The status LED
  (D1) sits 9.0 mm from U3.

Schematic sheets: `nano_bus` (Nano, bus, 5 V supply, level shifters),
`estop_power` (E-stop interlock, +12V_SW, 3.3 V), `mains` (the switch), and
`thermocouple` (used twice, TC1 and TC2).

## If K_B fails to close

The triac carries the load only while the firmware drives it. The planned
sequence turns its LED off at t0 + 45 ms, and SENSE then reads open where it
should read closed, so the firmware can raise a fault. Firmware that kept
refreshing TRIAC_DRV past that point would leave the triac on at the full
current: about 11 W at 10 A, beyond its unheatsinked rating.

## Board generations

| Generation | Board files | Switch | Thermocouples | Firmware profile |
|---|---|---|---|---|
| Gen1 | `archive/hw_archive/osf_*` | 1 relay | 2× MAX6675 | `gen1_nano`, `gen1_nanoevery` |
| Gen2 | `archive/hw_archive/finn_recent` | 2 relays | 2× MAX6675 | `gen2_nano`, `gen2_nanoevery` |
| G3 | `hardware/` | 1 channel: triac + bypass relay + safety relay, 10 A 240 VAC | 2× MAX31855K at 3.3 V | not written yet |

Details and pin maps: `docs/hardware-revisions.md`.

## Provenance

RLHT comes from the BREAD framework: Oberloier, Whisman, Hafting and Pearce,
*HardwareX* 15, e00467 (2023),
[doi:10.1016/j.ohx.2023.e00467](https://doi.org/10.1016/j.ohx.2023.e00467),
with design files on OSF. The gen1 boards in `archive/hw_archive/osf_*` are
those files, and gen2 in `archive/hw_archive/finn_recent` is Finn Hafting's
later revision. G3 keeps the slice format, the bus and the purpose; its
circuit and layout are new.

## License

Hardware under CERN-OHL-S-2.0, software under GPL-3.0-or-later: see [LICENSING.md](LICENSING.md).

---

<div align="center">
  <p>
    <img src="https://img.shields.io/badge/Developed_by-UWO--FAST-orange" alt="Developed by UWO-FAST">
    <img src="https://img.shields.io/badge/Powered_by-Open_Source-blue" alt="Powered by Open Source">
  </p>
</div>
