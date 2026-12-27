---
title: "Testing Instructions"
description: "Low-voltage first power-up, then the checks before mains."
---

# Testing

No G3 board is built, so nothing has been measured on one. Values marked "calculated" are mine. This page
has two parts: the first power-up, with **no mains**, and then [G3: before mains](#g3-before-mains). There
is no G3 firmware yet, and the gen1 and gen2 builds do not fit this board. Steps 3 and 6 to 11 use a small
**test sketch** in `firmware/g3-bench/`, for 12 V only: see [Test sketch](#test-sketch).

- **You need:** two bench supplies with a current limit, a multimeter, an oscilloscope, a thermometer with
  an insulated tip, three 1 kΩ resistors, a breadboard strip and jumper wires, a short copper wire, 2.5 mm²
  wire with ferrules for step 11, and a Loaf with an
  [e-stop chain](https://github.com/feastorg/Loaf_x004/blob/main/docs/controller-wiring/index.md#e-stop).
  The chain's 5 V comes from a Pi or a USB charger, minus to the Loaf's GND.
- **No heater and no mains.** Up to step 10 nothing is on J5, and the fuse F1 is out of its clips. In step
  11 the relays, F1's clips and J5 can still get hot enough to burn.
- **The hardware does not remember a stop.** When E_STOP is released and HTR_EN is still high, both relays
  can close again by themselves. The firmware must drop HTR_EN at a stop and raise it only on a new
  command. With USB in they also close again when the 12 V returns, if the sketch still asks for them. The
  test sketch remembers both, a stop and a lost 12 V.
- **"Switch on"** means: the Loaf's 12 V, then USB. **"Switch off"** means: any other supply, USB out, the
  12 V off, then wait until C13 reads below 1 V.
- **If something smokes, gets hot, or a relay does not open: the 12 V first, at the supply's output switch,
  then USB.**

## Before power

1. The Nano is out of its socket, and F1 out of its clips. Look at the board:
   - U1's pin 1, at the `*` on the back, is wetted to its pad: with that joint open, +5V can rise far above
     5 V.
   - The stripes of D2 and D3 face each other, and so do those of D4 and D5 on the back. Turned round, D3 or
     D5 shorts the relays' 12 V. D8's stripe is at the end nearer C3 and C4: turned round, it shorts +5V.
     D9's stripe is at the end nearer R31: turned round, there is no +5V from the 12 V.
   - U8 and U9: the dot is at the square pad. Q4, K1, K2, J5 and the other parts soldered by hand: every
     joint wetted, none bridged.
   - JP1 (OPEN IN LOAF) is open, and stays open. Closed, it makes an open e-stop line read as run.
2. Measure resistance, the red lead on the first point. C13 and C14, beside U5, have GND at their lower end.
   The upper end of C13 is +5V, and that of C14 is +3.3V.
   - First the resistors, D8, D9, F2, R30 and C16, as [stage 2](#2-unpowered) lists them: they need a board
     that has never had power. Write them down for stage 2. C16 is measured before it is soldered in. If that
     was missed, measure across its pins: about 22 nF there too.
   - C13 and C14, upper to lower end: both climb while the capacitors charge, and end well above 100 Ω.
     Near 0 is a short: find it before any power.
   - The 12 V in two places: J1 pin 2, and D9's end with the stripe, each to J1 pin 1: both end above 10 kΩ.
     Near 0 at J1: a short near J1 or F2. Near 0 at D9: a short at C1 or U1, which J1 shows only through D9.
   - U1 pin 1 to the upper end of C13: below 1 Ω. If not: solder it again. A probe can hide an open joint.
   - Both relays, at rest. **A** is F1's clip beside K1, **B** the end of R30 (on the back) nearer the
     terminal edge, and **C** is L OUT on J5. A to B: open. B to C, with the leads both ways round: above
     100 kΩ. If not: K1 or K2 is welded, or Q4 or RV1 is shorted: do not go on.
   - A, B and C to GND: open. If not: do not use the board.
3. Plug the Nano, still off the board, into USB, and load the test sketch from the repo's root:
   `pio run -d firmware/g3-bench -t upload`. **Not the project in `firmware/` itself: its gen1 and gen2
   builds do not fit this board.** Then `pio device monitor -d firmware/g3-bench`. The first line says
   `12 V ONLY, NEVER MAINS`, and then comes a line a second. With the Nano alone any values in it are
   right. If not: do not fit this Nano. Either way close the monitor and unplug USB.

## First power

4. Lay the board on something that does not conduct. Nothing on J2, J3 and J5, and not in the Loaf. Supply
   at 12 V, limit 0.2 A, output off: plus to J1 pin 2 or 9 (12V), minus to pin 1, 5 or 10 (GND). Pin 1 is
   the top one, by the gear logo. Pin 3, beside pin 2, is the bus clock: 12 V must not touch it. **Check the
   polarity twice: D9 protects only the 5 V supply, and nothing protects the rest.**
   - Output on. It shows less than 20 mA (calculated), C13 reads 4.9 to 5.1 V, and C14 reads 3.2 to 3.4 V.
     No relay clicks.
   - C13 from 5.1 to 5.3 V: write it down and go on. Anything else: output off, back to step 1.
     No +5V at all: check D9's stripe, F2, R31, R32, U1 and L1.
5. The ways to open the relays, without a sketch. Output off before you move a wire. One jumper wire goes
   from the Nano's 5V hole (right row, fourth from the top) to the breadboard strip. From there three wires,
   each with a 1 kΩ in it: the first to J1 pin 6 (ESTOP), the second to the D8 hole (left row, eleventh from
   the top), the third to the D6 hole (left row, ninth). Before you switch on, check that the first wire is
   in the sixth hole from the top, marked ESTOP on the back. Pin 9 has 12 V.
   - All three in: both relays click, and the supply shows about 70 mA more (calculated). A to B and B to C:
     below 1 Ω each.
   - RLY_SNS is the relays' supply, divided. With all three in and 12.0 V from the supply, the Nano's A6 hole
     (right row, sixth from the top) reads 2.1 to 2.4 V to GND. A jumper wire in the hole makes that easier.
     Too low: check R33 to R35 and C17. About 3.8 V: R33 or R34 is shorted. About 12 V: R35 is open. Do not
     fit the Nano before it is right.
   - D6 out: K2 opens. B to C is above 100 kΩ, and A to B stays below 1 Ω.
   - D6 in again and D8 out: both open. Then D8 in and ESTOP out: both open. That is the hardware stop
     alone. Both times A to B is open, B to C is above 100 kΩ, and the A6 hole falls below 0.1 V. If it
     stays near 2.3 V: Q3 is shorted, or Q2 (D8 out), or Q1 (ESTOP out). Do not use the board.
   - Then once more with the output on: pull each wire at the breadboard strip, not at the socket. You hear
     the click, and the same readings follow.
   - If a relay stays closed: output off, and do not use the board. On a heater it would stay on.
   - Either way output off, **take all wires out of the holes,** and the leads on J1 off.

## USB and 12 V together

6. Fit the Nano, USB at the edge with D1: turned round, it puts +5V on a wrong pin. Loaf off and empty, the
   slot guide on: seat the board. Connect the e-stop chain, its 5 V on, and press the stop.
   - Oscilloscope tip on the upper end of C13, its ground spring on the lower end. It is earthed.
   - Loaf supply 12 V, 0.5 A limit, plug centre positive (measure). Single shot, trigger at 5.3 V. **This
     once** USB in first, then 12 V.
   - The peak on +5V stays under 5.5 V, and afterwards C13 reads 4.9 to 5.1 V. If not: 12 V off, USB out,
     and stop. Then switch off, and take the oscilloscope off.

## Functions

7. The stop released. Switch on, and open the monitor. The LED is blue for a second, then green, and the
   line begins with `D2=1 D8=0 D6=0`. Red means that the stop line reads stop. With nothing on J2 and J3
   both channels show `fault=1`, an open thermocouple. Join TC1 + and TC1 − on J2 with the copper wire:
   channel 1 alone shows a temperature within 15 °C of the room, from its own chip. Then the same on J3
   for channel 2. If the other channel answers, or one says `no converter`: check U2, U3, U6 and U7.
   **Take the wire off again:** a short left on a thermocouple input hides a hot heater. **Both channels
   show `fault=1` again.**
8. Send `1`: both relays click, and A to B and B to C read below 1 Ω. A6 prints 400 to 550 from the next
   line on; the line right after `1` still shows about 0. `0`: both open. `1` again, then the Nano's reset
   button: both open, and stay open. If not: 12 V off, and do not use this sketch or the board.
   - Both open again after a tenth of a second, and the line ends in `12V LOST`: A6 does not see their
     supply. With the 12 V on it is the joint of the Nano's A6 pin, or R33 to R35 or C17. Switched off,
     solder it again.
   - The line ends in `A6 HIGH` before you send `1`: Q2 or Q3 is shorted, or one of their gate joints is
     open. Do not use the board.
   - `A6 HIGH` only after `1`: R33 or R34 is shorted, or R35 is open.

## E-stop

9. `1`, then press the stop: both relays open at once, the LED turns red, and the Nano's D2 pin (left row,
   fifth from the top) reads below 0.5 V. Wait for a line with `D8=0`: it ends in
   `STOP (with D8=1: A6=0)`, or another A6 below 60. **That is the hardware alone:** for half a second
   after the press the sketch still asks for both relays, and their supply was gone all the same. If A6
   there is 60 or more, or a relay stays closed: 12 V off, and do not use the board.
   - `STOP` without the brackets and with `D8=1`: the half second is not over, so read the next line.
     Without the brackets and with `D8=0`: the contact bounced, and the sketch was quicker. Release the
     stop, send `1`, and press it again.
   - Release the stop: both relays **stay open**, and the LED is green. Send `1`: both close. Send `0`. If
     they close by themselves at the release: 12 V off, and do not use this sketch.
10. **The 12 V fails.** `1`, then USB out: both relays stay closed, as the Loaf feeds the Nano. Now the
    Loaf's 12 V off: both open. The 12 V on again: both stay open. If not: do not use the board. Either way
    switch off.
    - **The same with USB in.** Switch on, `1`: A6 prints 400 to 550 from the next line on. Then the 12 V
      off: both open, the LED turns amber, the line ends in `12V LOST`, and A6 falls below 60. If one
      stays closed or chatters: USB out, and do not use the board. The 12 V on again: **both stay open,**
      and the line still says `12V LOST`, as the sketch remembers it. Only a new `1` closes them. Send it,
      then `0`, and switch off. If they close by themselves: do not use this sketch.
    - The sketch opens the relays itself as soon as A6 falls below 300. So this does not prove that D9
      keeps USB off them. The next part does.
    - **USB must not reach the 12 V.** USB out. Take the board off the Loaf and lay it on something that does
      not conduct. Two wires in J1 pins 2 and 1, **connected to no supply**, and a 1 kΩ between their free
      ends. USB in, at room temperature. Red on F2's end away from D9, on the back, black on the wire in pin
      1: under 0.5 V. Without the 1 kΩ more than 0.5 V is no fault.
    - About 4 V: D9 is shorted or bridged, so do not use the board. In between: D9 is warm or leaks too much.
      Let it cool, and measure again. Either way USB out, then the wires off J1.

## At its limits

11. The current path, at 3 V. Everything switched off. Seat the board on the Loaf again, the e-stop chain
    connected and its 5 V on, the stop released. Fit F1. Second supply at 3 V, limit 5 A, output off:
    plus to J5 L IN, minus to J5 L OUT, with 2.5 mm² wire. Switch on, `1`, then this supply's output on. It
    shows 5 A.
    - A to B and B to C: 0.55 V or less each (calculated). L IN to A, the fuse and its clips: write it down.
    - 30 minutes. Read K1, K2, F1's clips and J5 after 5, 15 and 30: **stop at 85 °C**, my own limit: this
      supply off, then switch off, and do not go on.
    - Then this supply off, `0`, switch off, and let it cool. Take the wires off J5. **Measure again: A to
      B open, B to C above 100 kΩ.** If not, a contact has welded: do not use the board. **Take F1 out
      again:** stage 2 puts it back. If a drop was too high: solder that relay again, clean off the flux,
      and repeat this step.
    - **The bench sketch is still in the Nano.** Put a label on it, `bench sketch, 12 V only`, until the
      G3 firmware is loaded.

**A board that passes these steps is still not ready for mains or for any heater.** They do not test the
insulation, the triac, the 10 A or the firmware. [G3: before mains](#g3-before-mains) does, and every step
of it still counts. Also not tested: SENSE, INT, SYNC and I2C.

## Test sketch

[`firmware/g3-bench/`](../firmware/g3-bench/) is a PlatformIO project of its own. **For 12 V only, never
mains.** It looks at no temperature, keeps the triac off and is not the G3 firmware: no step of [G3:
before mains](#g3-before-mains) can be done with it. It has not run on a board.

- Opening the monitor, 115200 baud, usually resets the Nano: both relays are then open. Every second, and
  after each command, it prints one line:

  ```text
  D2=1 D8=1 D6=1 A6=467 TC1=23.25 fault=0 TC2=2047.75 fault=1
  ```

- `1` sets D6 and D8 HIGH: both relays close. `0` and `x` set both LOW, at any time. D7, the triac, stays
  LOW, and no command changes that. D3, D4 and D9 are not used.
- **A stop,** however short, is remembered. For half a second after it D8 and D6 stay as they are, or
  until the release if that comes sooner. Then they go LOW. While the stop lasts, the line ends in `STOP`,
  and in brackets what A6 read at the end of that half second.
- **A lost 12 V** is remembered too. A6 is the supply of the relays, as a count from 0 to 1023 with the 5
  V as the reference, so it shows the 12 V only while D8 is HIGH, and from 100 ms after that. Below 300
  the sketch sets D8 and D6 LOW, and the line ends in `12V LOST` until the next `1`, also when the 12 V is
  back. A 12 V that is lost while the relays are open does not show: the next `1` finds it. A gap of up to
  about 15 ms is not seen, nor one of up to about 0.1 s right after a `1`. The relays may then open and
  close again by themselves. That does no harm in these steps, which have at most 3 V on the contacts. It
  is one more reason why this sketch never goes on mains.
- `A6 HIGH`: A6 is above 60 with D8 LOW, or above 650. The sketch then opens both and closes nothing.
- What you typed before a stop or a fault was over closes nothing. `1` counts only 100 ms after the relays
  opened.
- For each converter (D10 for channel 1, A0 for channel 2) it prints the temperature in °C and the fault
  bits: 1 is open, 2 a short to GND, 4 a short to VCC. With a fault the temperature means nothing.
  `no converter`: the chip does not answer.
- The LED is blue for the first second, then red in a stop, amber after `12V LOST` or `A6 HIGH`, else
  green.

## Results

Write the values here, then make a
[bench record](https://github.com/feastorg/bread-infra/blob/main/spec/slice/bench-records.md) with the
board's stamp, the instruments and the sketch's commit.

| What (step first) | Expected | Read | Date |
| --- | --- | --- | --- |
| 2: +5V and +3.3V to GND | well above 100 Ω | | |
| 2: J1 pin 2 / D9's end with the stripe, to GND | above 10 kΩ each | | |
| 2: R15 with R29, R17, R18, R19, R31, R32, R30, R33, R34, R35, F2, D8, D9, C16 | as stage 2 lists them | | |
| 2: A to B / B to C, at rest | open / above 100 kΩ | | |
| 4: supply current / +5V / +3.3V | below 20 mA / 4.9 to 5.1 V (5.3 V at most) / 3.2 to 3.4 V | | |
| 5: all three in, more current / A to B, B to C | about 70 mA / below 1 Ω each | | |
| 5: A6 with all three in / with D8 or ESTOP out | 2.1 to 2.4 V / below 0.1 V | | |
| 5: D6 out / D8 out / ESTOP out | K2 opens / both open / both open | | |
| 6: peak on +5V | under 5.5 V | | |
| 7: channel 1 / channel 2 / room | within 15 °C of the room | | |
| 9: A6 in the brackets, D8 still HIGH | below 60 | | |
| 10: A6 with both relays closed / with the 12 V off | 400 to 550 / below 60 | | |
| 10: the 12 V off with USB in: K1, K2 / USB alone, at F2 with 1 kΩ | both open / under 0.5 V | | |
| 11: A to B / B to C, at 5 A | 0.55 V or less each | | |
| 11: L IN to A, at 5 A | no limit: write it down | | |
| 11: hottest part | below 85 °C | | |
| 11: afterwards, A to B / B to C | open / above 100 kΩ | | |
| 3, 8, 9 and 10: as written | yes | | |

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
- [ ] D9 on the diode test, red on the end without the stripe, black on the stripe: 0.1 to
      0.4 V. Swapped leads must not read the same, or D9 is shorted or bridged. The
      stripe is at the end nearer R31.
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
- [ ] With heat asked for, press the stop and release it: both relays stay open until a new
      command.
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

**From here on no USB cable is in the Nano while the mains cord is plugged in.** The
Loaf's controller sends the commands and reads the answers over the bus. To load a
build: unplug the cord, open the case, load it, take USB out, close the case, then plug
the cord in again. A test build must therefore report SENSE's pulse count, the
self-test's result and RLY_SNS over the bus.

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
      lower. Afterwards **unplug the cord,** refit the probes, load the normal build,
      **take USB out,** and check that TC2's limit trips.

### 6. Thermal soak

- [ ] 10 A until every temperature is steady, and for two hours† at least, in the
      closed case at the highest ambient it will see. **Stay beside it.**
- [ ] Record F1's clips, K1, K2, Q4, J5, the mains copper and the air in the case.
      Each stays inside its data sheet's limit; K1 and K2 are rated to 85 °C
      ambient (Omron J117-E1-17 p3).
- [ ] Compare TC1 and TC2 with a reference thermometer, for the cold-junction
      error (#86).
- [ ] Unplug the cord, open the case, and look for discoloured board, clips or
      terminals.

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
