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
Someone competent in mains work does stages 4 to 6, never alone.

### 1. What must exist first

- [ ] The G3 firmware is written, passes its host tests and has run on the bench
      from 12 V (#109). Gen1 and gen2 firmware does not run this board.
- [ ] The mains case, with its cover, cord grips and inner wall.
- [ ] An external thermal cutoff in series with the heater, shown to trip and
      open the circuit at its rated temperature.
- [ ] A supply with a two-pole disconnect, a 15 or 16 A branch breaker and an RCD
      (GFCI) of 30 mA or less.
- [ ] The supply's prospective fault current, measured: 500 A or less at the cord,
      or a current-limiting fuse upstream (README, Wiring).

### 2. Unpowered

- [ ] The board was made in 2 oz copper: check the order and the maker's report.
- [ ] No flux, solder balls or wire ends on the mains side or across the
      isolation barrier, on both faces. Clean and dry the board.
- [ ] F1 is the T12.5A, fully seated in both clips. RV1 stands upright. U9 is
      marked as the VDE version.
- [ ] Live clips to Q4's tab and to the heater-output copper: 3.0 mm or more.
      Clips to the board edge: 5.6 mm or more. Measure with a caliper.
- [ ] R15 with R29 reads 5 kΩ, R17 1 kΩ, R18 220 kΩ and R19 1 MΩ, each measured
      before the board is powered and allowing for the parts around it.
- [ ] JP1 is open.
- [ ] Earth continuity from the cord's earth pin to the heater sheath and frame:
      0.1 Ω or less, plus the resistance of the cord.
- [ ] Insulation resistance, mains (J5) to the bus (J1): 500 V DC, 2 MΩ or more.
- [ ] Withstand, mains to the bus. The voltage comes from the standard the
      finished heater is built to, and stays inside the ratings of K1, K2, U8 and
      U9.
- [ ] Withstand, L IN to L OUT with both relays open: below the 1000 VAC of the
      relay's open contact (Omron J117-E1-17 p3).

### 3. 12 V only, J5 disconnected from mains

- [ ] K_S and K_B open on E_STOP low, on E_STOP unwired, with the Nano held in
      reset, and when 5 V is lost.
- [ ] Hang the firmware on purpose: the watchdog resets the Nano and both relays
      open.
- [ ] Hold TRIAC_DRV high: the opto-triac LED goes off within 45 ms.
- [ ] Unplug each thermocouple, and hold SO low: the firmware reports a sensor
      fault and does not heat.
- [ ] Inject the faults in the README's table that can be made safely at 12 V, one
      at a time. For each, the part named in the last column still opens its
      relay:
      Q1 gate to drain, Q1 gate to drain to source, U4's output lifted, U4's
      output tied to 5 V, R15 lifted, R18 lifted, Q2 drain to source, Q3 drain to
      source, Q5 drain to source, C15 shorted.

### 4. First mains, current limited

Case closed. Use an isolating transformer and a series lamp or another limiter
of 1 A or less, with a lamp as the load. An RCD does not protect behind an
isolating transformer. Use differential or isolated probes.

- [ ] SENSE and the self-test read right with the load on, the load off and the
      TCO open.
- [ ] Simulate a welded K_S and a shorted pair, one at a time: the self-test
      refuses to heat.
- [ ] Close K_S at least 100 times at random phase, some at the voltage peak. Q4
      must not conduct. Record the rate of voltage rise across Q4 and U8.
- [ ] E_STOP during heating turns the lamp off.

### 5. Full supply

Without the transformer and the limiter: the RCD is in circuit. Case closed.

- [ ] The RCD trips on its test button.
- [ ] Step the load: about 1 A, 5 A, then 10 A.
- [ ] E_STOP at 10 A opens the load, ten times. Repeat the welded-contact
      self-test afterwards.
- [ ] The external thermal cutoff opens the heater with the firmware commanding
      full output.

### 6. Thermal soak

- [ ] 10 A until every temperature is steady, and for two hours at least, in the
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
