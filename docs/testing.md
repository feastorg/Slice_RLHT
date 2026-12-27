---
title: "Testing Instructions"
description: "Hardware and firmware testing checklist and procedures."
---

Testing procedures for this Slice. Covers manual validation and optional automated checks.

## Hardware Checklist

- [ ] Visual inspection (solder joints, polarity, orientation)
- [ ] No shorts across power rails
- [ ] All headers and connectors populated

## G3: before mains

No G3 board goes on mains until it has passed every step here, in this order. A
failed step stops the sequence: find the cause, repair, and start again from
stage 1. Write each board's results up as a [bench record](bench/README.md).

Someone competent in mains work does the insulation and withstand tests in stage
2 and all of stages 4 to 6, never alone. Unplug the cord, or switch off the 12 V,
before fitting or removing any jumper, probe or lead.

Limits marked † are my own choices, not taken from a standard. The person who
does the test may set stricter ones.

### 1. What must exist first

- [ ] The G3 firmware is written and passes its host tests (#109). It first runs
      on a G3 board, this one in stage 3 or a sister board, with 12 V and nothing
      on J5. A run on a gen1 or gen2 board does not count.
- [ ] The mains case, with its cover, cord grips and inner wall.
- [ ] An external thermal cutoff in series with the heater, shown to trip and
      open the circuit at its rated temperature.
- [ ] A supply with a two-pole disconnect, a 15 or 16 A branch breaker and an RCD
      (GFCI) of 30 mA† or less.
- [ ] The supply's prospective fault current, measured: 500 A or less at the cord,
      or a current-limiting fuse upstream (README, Wiring).

### 2. Unpowered

- [ ] The board was made in 2 oz copper: check the order and the maker's report.
- [ ] No flux, solder balls or wire ends on the mains side or across the
      isolation barrier, on both faces, and no solder bridge or flux between
      Q1's gate parts (R18, R19) and the KB_DRV track, which pass 0.33 mm apart.
      Clean and dry the board.
- [ ] F1 is the T12.5A, fully seated in both clips. RV1 stands upright. U9 is
      marked as the VDE version.
- [ ] Live clips to Q4's tab and to the heater-output copper: 3.0 mm or more.
      Clips to the board edge: 5.6 mm or more. Measure with a caliper.
- [ ] R15 with R29 reads 5 kΩ, R17 1 kΩ, R18 220 kΩ, R19 1 MΩ,
      R31 100 kΩ and R32 18 kΩ, each measured
      before the board is powered and allowing for the parts around it.
- [ ] The divider at A6, with the Nano out and the relays fitted: R33 and R34 read 28 kΩ
      each and R35 18 kΩ (47 kΩ and 22 kΩ with the parts around them). C17 charges first.
- [ ] D8 conducts one way only (diode test, +5V to ground). F2 reads 1 Ω or less.
- [ ] D9 conducts from F2 to C1 (diode test, about 0.2 to 0.4 V), and not the other way
      once C1 is charged. Its band is at the end nearer R31.
- [ ] R30 reads 22 Ω. C16 reads 22 nF, measured before it is fitted.
- [ ] JP1 is open.
- [ ] Wiring, by continuity: line reaches J5 pin 2 (L IN), the heater is on pin 1
      (L OUT), and neutral runs straight through without being switched.
- [ ] Earth continuity from the cord's earth pin to the heater sheath and frame:
      0.1 Ω† or less, plus the resistance of the cord.
- [ ] For the next two tests, make two groups. Mains: F1 fitted, and J5 pins 1 and 2
      joined. Low voltage: all ten pins of J1, J2's two and J3's two joined. K_S is
      open, so a probe on L IN alone would reach only J5 pin 2, F1 and one contact of K1,
      and would miss Q4, U8, U9, RV1, C16 and K2.
- [ ] Insulation resistance, mains group to low-voltage group: 500 V DC, 2 MΩ† or
      more. Discharge the board afterwards.
- [ ] Withstand, mains group to low-voltage group. The voltage comes from the standard the
      finished heater is built to, and stays inside the ratings of K1, K2, U8 and
      U9. Discharge the board afterwards.
- [ ] Take both joints off. Withstand, L IN to L OUT with both relays open: below the 1000 VAC of the
      relay's open contact (Omron J117-E1-17 p3). Discharge it afterwards.

### 3. 12 V only, J5 disconnected from mains

- [ ] No USB, 12 V on: +5V reads 4.9 to 5.1 V. 0 V: D9 is open or reversed, or it is F2
      or U1. With USB in, this fault does not show.
- [ ] With this Slice alone on the Loaf and nothing on its outputs: USB in, then switch
      the 12 V on, with an oscilloscope on +5V. The peak stays under 5.5 V. This once:
      normally switch the Loaf on first. Take USB out again.
- [ ] Everything off. Take the Slice off the Loaf. Two wires in J1 pins 2 and 1, **connected
      to no supply**, and 1 kΩ between their free ends. USB in, at room temperature: under
      0.5 V from F2's end away from D9 to the wire in pin 1. About 4 V: D9 is shorted or
      bridged. In between: D9 is warm or leaks too much, so let it cool and measure again.
      Without the 1 kΩ more than 0.5 V is no fault. USB out, then the wires off.
- [ ] RLY_SNS, from the Nano's A6 to ground, with 12.0 V on the bus: 2.1 to 2.4 V with both
      relays closed, and under 0.1 V with HTR_EN low.
- [ ] USB in, both relays closed, E_STOP fed from a supply that stays on. Switch the 12 V
      off: both open, while ESTOP_SNS still reads "run".
- [ ] Switch the 12 V on again: **both stay open until a new heat command.** If they close
      by themselves, the firmware lacks the rule for a lost 12 V: the board does not go on
      mains. RLY_SNS shows the loss, so this needs no mains.
- [ ] K_S and K_B open on E_STOP low, on E_STOP unwired, on HTR_EN driven low by
      the firmware, with the Nano held in reset, and when 5 V is lost.
- [ ] Hang the firmware on purpose: the watchdog resets the Nano and both relays
      open.
- [ ] Hold TRIAC_DRV high: the opto-triac LED goes off within 45 ms.
- [ ] Unplug each thermocouple, and hold SO low: the firmware reports a sensor
      fault and does not heat.
- [ ] Which probe is which: warm the probe at J2 by hand. TC1 rises and TC2 does
      not. Then warm the one at J3: TC2 rises and TC1 does not.
- [ ] Polarity: a reading that falls when its probe is warmed is wired the wrong way
      round. A reversed TC1 calls for more heat as the heater warms, and a reversed TC2
      never trips.
- [ ] Short each probe's two wires together while the other probe is warm. Short them
      at a cool place, away from the heater: the MAX31855K reports no fault, and the
      reading goes to the temperature of the point where the wires touch. The firmware must
      raise a fault when TC1 and TC2 disagree, and must not heat.
- [ ] Inject these faults one at a time, on this board or on a sacrificial one of
      the same build. Switch off before each change.

| Fault | Expected |
| --- | --- |
| Q1 gate to drain; then gate, drain and source together | With HTR_EN held high by a test build, E_STOP does not open K_S. HTR_EN low opens it |
| U4 pin 4 lifted | Neither relay closes, whatever E_STOP and D2's pull-up do |
| U4 pin 4 lifted, then its pad tied to 5 V | E_STOP does not open K_S, and ESTOP_SNS reads "run". HTR_EN low opens it |
| R15 lifted | No change: E_STOP and HTR_EN both open the relays |
| R18 lifted | Neither relay closes |
| Q2 drain to source | HTR_EN does not open K_S. E_STOP opens it. The firmware reports the live supply on RLY_SNS and does not heat again |
| Q3 drain to source | K_S stays closed. The firmware still opens K_B, reports the live supply on RLY_SNS and does not heat again |
| R33 lifted | The firmware drops HTR_EN and reports that the relays' supply is missing. The relays may close for about 100 ms first |
| R33 bridged | RLY_SNS reads above 650, and the firmware does not heat |
| Q5 drain to source | K_B closes with K_S. E_STOP and HTR_EN open both |
| C15 shorted | The LED stays on while TRIAC_DRV is high. E_STOP and HTR_EN turn it off |
| U1 pin 3 to pin 5, on a sacrificial board only, with no USB cable in the Nano | F2 opens and both relays open. Record +5V on a scope: 7.5 V or less |

- [ ] On a board that will go on mains: remove every injected fault, resolder
      every lifted part, clean and inspect. Then repeat the resistor checks of
      stage 2, and the check that K_S and K_B open on every stop: E_STOP low,
      E_STOP unwired, HTR_EN low, the Nano in reset, and 5 V lost. A sacrificial
      board never goes on mains.

### 4. First mains, current limited

Case closed. Use an isolating transformer and a series lamp or another limiter
of 1 A† or less, with a lamp as the load. An RCD does not protect behind an
isolating transformer. Use differential or isolated probes.

- [ ] Supply polarity, by continuity: the limiter's output goes to J5 pin 2, and
      the return is not switched.
- [ ] SENSE and the self-test read right with the load on, the load off and the
      TCO open.
- [ ] Simulate a welded K_S and a shorted pair, one at a time: the self-test
      refuses to heat.
- [ ] Simulate a pair shorted in one direction: a diode of 600 V or more across it,
      first one way round, then the other. SENSE gives one pulse per mains period, not
      two, and the self-test refuses to heat.
- [ ] Close K_S at least 100† times at random phase, some at the voltage peak. Q4
      must not conduct. Record the rate of voltage rise across Q4 and U8. The
      transformer and the limiter slow it, so this does not stand in for the same test in
      stage 5.
- [ ] With no heat wanted, K_S is open and SENSE shows no pulses. A scope shows the pair
      turning off first and K_S opening after it, with no current to break.
- [ ] E_STOP during heating turns the lamp off.

### 5. Full supply

Without the transformer and the limiter: the RCD is in circuit. Case closed.

- [ ] The RCD trips on its test button.
- [ ] Before plugging in, check at the outlet that line and neutral are the right
      way round.
- [ ] Repeat the K_S closing test of stage 4 at the full supply, with a load of
      about 1 A and before any larger one. Q4 must not conduct. Record the rate of
      voltage rise: 600 V/µs is U8's limit.
- [ ] Step the load: about 1 A, 5 A, then 10 A.
- [ ] E_STOP at 10 A opens the load, ten† times. Repeat the welded-contact
      self-test afterwards.
- [ ] The external thermal cutoff opens the heater with the firmware commanding
      full output. The firmware's own limits would stop it first, so run it open
      loop with both probes off the heater, or with a test build whose TC1 and TC2
      limits are raised. Fix a separate thermometer to the heater beside the
      cutoff, one that does not depend on this board. Stay with it, a hand on the
      disconnect, and unplug if that thermometer passes the cutoff's rated
      temperature plus its tolerance, or the heater's own safe limit, whichever is
      lower. Afterwards refit the probes, load the normal build, and check that
      TC2's limit trips.

### 6. Thermal soak

- [ ] 10 A until every temperature is steady, and for two hours† at least, in the
      closed case at the highest ambient it will see.
- [ ] Record F1's clips, K1, K2, Q4, J5, the mains copper and the air in the case.
      Each stays inside its data sheet's limit; K1 and K2 are rated to 85 °C
      ambient (Omron J117-E1-17 p3).
- [ ] Compare TC1 and TC2 with a reference thermometer, for the cold-junction
      error (#86).
- [ ] Unplug the cord, open the case, and look for discoloured board, clips or
      terminals.

## Power-On Verification

1. Apply logic power (e.g., 5V).
2. Confirm LED heartbeat (if present).
3. Measure voltage rails at test points.

## Functional Tests

| Test        | Method                            | Expected Result                     |
| ----------- | --------------------------------- | ----------------------------------- |
| UART output | Connect USB-Serial, open terminal | Data output at expected baud rate   |
| Input test  | Drive digital/PWM input           | MCU registers or reacts accordingly |
| Output test | Scope or multimeter at output pin | Output toggles or changes as coded  |

## Firmware Regression

Host tests build the firmware's sources against the real CRUMBS core and run
them on the host. CI runs them on every firmware change. See
[`firmware/test/host/README.md`](../firmware/test/host/README.md).

```bash
cd firmware
pio pkg install -e gen2_nano
make -C test/host
```

## Bench Records

Each bench session on real hardware is written up in [`bench/`](bench/README.md),
with a table of all records there.

## Test Setup

<!-- insert annotated image of bench setup under docs/assets/ and insert here -->
