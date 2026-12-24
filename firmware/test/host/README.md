# Host tests

The firmware's own sources (`firmware/src`), built with the host C++ compiler
and run on the host. Nothing is reimplemented:

- **Real:** `main.cpp`, `rlht_handlers.cpp`, `serialCommands.cpp`, the CRUMBS
  core, the contracts headers, `PID_v1` and bread-slice-core. These come from
  PlatformIO's libdeps, so they are the versions the firmware builds with.
  bread-slice-core is built with `BSC_HOST_TEST`, so its status LED records
  the last frame (`bsc_host_led_frame`) instead of sending it.
- **Stubbed** (`stubs/`): the Arduino core, the AVR watchdog and the MAX6675
  driver. `digitalWrite()` records each pin's level (`host_pin_level`), so a
  test reads the relays; `noInterrupts()` counts its calls
  (`host_masked_windows`); the MAX6675 stub returns `host_tc1_celsius` and
  `host_tc2_celsius`.

Frames go in through `crumbs_peripheral_handle_receive()` and replies come
back through `crumbs_peripheral_build_reply()`, the two calls the I2C
interrupts make. So a test sees what a controller on the bus would see,
including GET_ACK.

## Run

```sh
cd firmware
pio pkg install -e gen2_nano   # once, for the libraries in libdeps
make -C test/host
```

Each test is built once per PlatformIO env (`gen1_nano`, `gen2_nano`,
`gen1_nanoevery`, `gen2_nanoevery`), with that env's `RLHT_HW_GEN` and MCU
macros. The relay count and status LED then follow the same `#if` paths as on
the board. `make` exits non-zero if any check fails.

## Tests

| File | Covers |
| --- | --- |
| `test_dispatch.cpp` | Which frames are taken as commands: every opcode is swept, GET opcodes sent as commands are refused, queries answer through SET_REPLY, and another family's frame is rejected without arming or refreshing the watchdog (#36) |
| `test_estop_hold.cpp` | An e-stop press during open-loop heating: GET_STATE reports it and its count, the relays go off and the on-times to 0, a SET is refused `ESTOP`, the release is debounced and heats nothing, and a second press counts (`RLHT_CAP_ESTOP_HOLD`) |
| `test_watchdog_trip.cpp` | A command-watchdog trip: GET_WATCHDOG reports it, the relays go off, a SET is refused `WATCHDOG_TRIP`, a re-arm leaves it latched, and `CLEAR_WATCHDOG_TRIP` lifts it, keeps the count and heats nothing |
| `test_serial_burst.cpp` | A burst of serial lines is answered one line per `loop()` pass, so an e-stop pressed mid-burst is asserted before the next line and the lines after it are refused (#39) |
| `test_serial_overrun.cpp` | A full receive buffer (63 bytes) turns both heaters off and prints `ERR: OVERRUN`; the line in hand and everything until the line has been idle for 100 ms are dropped, while an I2C SET still applies and an off still counts; when the buffer fills up again, both go off again; a line over 63 characters is refused, not cut |
| `test_serial_off.cpp` | `OFF` turns both relays off in the same `loop()` pass in both modes, whether serial or I2C heated, keeps the mode and gains and latches nothing; `R1TEMP=0` in open loop and `R1TIME=0` in closed loop change nothing and name `OFF`; during an e-stop, a trip or a fault it says why it is ignored and ends none of them; it feeds the command watchdog as any new line does, but not a commands-only lease |
| `test_serial_stale.cpp` | A serial line begun before a hold (e-stop, watchdog trip, heater fault), or during one that I2C or a release ended, is refused, read or still in the receive buffer: it neither heats nor clears a latch. Only an off (`OFF`, `R1TEMP=0`, `R2TEMP=0`, `R1TIME=0`, `R2TIME=0`, `MODE=CLOSED_LOOP`) counts, also when I2C has heated since; it does not feed the watchdog. Lines sent together with the serial command that ends the hold count |
| `test_serial_cut.cpp` | Half a serial line is dropped after 5 s without a byte, so a late line end or its rest runs nothing, while a line typed slowly counts; also when a byte comes right after the firmware asked for one, at each time it asks; an off without its line end counts after the 5 s; two offs in one line turn both heaters off, whatever stands between them, also in a line that is too long; an `OFF`, `R1TEMP=0`, `R1TIME=0` or `MODE=CLOSED_LOOP` right behind half a line, in lower case, with a zero byte or behind too long a line still turns the heater off, and nothing else does anything |
| `test_detached_probe.cpp` | A simulated heater around the firmware. Its probe off from the start or in use latches no rise, at full output and at the default gains, with noise and spikes, in warm air, and after a cold fill; heaters that are slow, weak, far below their setpoint, cooled by a load or switched off and on do not, the slow ones with their hours set (#88); `R1HEATUP=` and `HEATUP`; a heater that warms while off latches over-temperature, one with a heavy element or warmed by the other does not; a hot thermocouple that no heater uses latches it too |
| `test_unused_heater.cpp` | Heater 1 warms the thermocouple of heater 2, which has not been used since the start, or both are on it: no fault; with heater 1 off, heater 2 is checked |
| `test_serial_numbers.cpp` | Serial numbers are parsed strictly: each row of #51 (trailing junk, empty, NaN, inf, out of range) is refused with no change, and in-range values still apply (#51) |
| `test_serial_races.cpp` | A `SET_MODE` frame landing while `R1TEMP=`/`R1TIME=` (and heater 2's) parse their number: nothing is stored in the wrong mode; and a `SET_WATCHDOG` just before `WDOG=` arms leaves one whole lease. Built with `-Wl,--wrap` on `bsc::parseFloat` and `CommandWatchdog::arm`; a frame arriving with interrupts masked is held until `interrupts()` (#105) |
| `test_setpoint_limits.cpp` | SET_SETPOINTS is refused `WRONG_MODE` in open loop and `UNDEFINED_VALUE` above `RLHT_SETPOINT_MAX_C`, storing neither setpoint; the ceiling and negative values apply; one refused in open loop heats nothing after the switch back; GET_CAPS sets `RLHT_CAP_SETPOINT_LIMITS` (#47) |
| `test_heater_faults.cpp` | Each heater fault latches and holds both heaters off: an open thermocouple after `RLHT_SENSOR_FAULT_READS` readings (not on an idle heater), and a dead converter, which reads 0.00 C or above 1023.75 C, an over-temperature in open loop after `RLHT_OVERTEMP_READS` readings in a row (not after fewer, and not at the limit itself), no rise at full output past `RLHT_NO_RISE_MS` (not for a heater that keeps rising). GET_FAULTS and `RLHT_FLAG_FAULT` report it, SETs are refused `FAULT` (`ESTOP` wins), CLEAR_FAULTS with a payload is refused, CLEAR_FAULTS and serial `FAULTCLEAR` clear and heat nothing, a persisting over-temperature latches again, and gen1 checks no heater 2 (#48) |
| `test_watchdog_lease.cpp` | The commands-only lease: polls, SET_PID and serial lines no longer refresh the watchdog while SET_MODE and a re-sent SET_WATCHDOG do; the 2-byte form and serial `WDOG=` end the lease; an undefined flag is refused and arms nothing; GET_CAPS sets `RLHT_CAP_WATCHDOG_LEASE` (bread-crumbs-contracts#63) |
| `test_pid_sample.cpp` | The heater PIDs compute once per thermocouple reading: with Kd alone and one step per reading, the on-time holds the derivative of one reading between readings, on 7 ms passes that don't divide the 300 ms interval, and Ki 1.0 at a steady 10 °C error adds 10 ms of on-time a second (#53) |
| `test_tc_select.cpp` | A heater's thermocouple select can't change while it heats in closed loop: SET_TC_SELECT is refused `WRONG_MODE` for that channel and applies the other, resending the select in force is applied, serial `R1TC=` is ignored; with the setpoint at 0 it changes, and the heater restarts on the new sensor with no derivative kick and no P term carried over (#54). The serial status line shows the selected reading in open loop (#28) |
| `test_set_pid_length.cpp` | SET_PID takes 6 bytes (u8 x10) and 12 bytes (u16 x1000, up to 65.535, `RLHT_CAP_PID_X1000`); 5, 7, 11 and 13 bytes are refused `MALFORMED` and change no gain (#50, bread-crumbs-contracts#64) |
| `test_status_led.cpp` | Blue through the boot wait, then green or red on the first `loop()` pass, with the e-stop released or held from power-up; no LED driven on gen1 (#46) |
| `test_status_led_hold.cpp` | Amber while a command-watchdog trip or a latched heater fault holds the heaters off, red over amber while the e-stop is held, amber again on the release while the hold stays latched, and green once it is cleared; no LED driven on gen1 |
| `test_mask_rate.cpp` | The loop opens a masked window only on a thermocouple reading or once `RLHT_SNAPSHOT_INTERVAL_MS` has passed, not on every pass (#81): counted over 3 s of closed-loop heating through a `noInterrupts()` that counts. A duty change still reaches relay 1 within the interval, and the e-stop drops it on the next pass |
| `test_watchdog_reset.cpp` | After a watchdog reset with its flag still set, as without a bootloader, `setup()` clears the flag, so the watchdog is off through the boot wait, and turns it on again after it |

## Writing a test

- Include `host.h` for the fake clock, e-stop line, relay pins and
  thermocouples, and for `host_send()`, `host_query()`, `host_read_ack()` and
  `host_check()`.
- `millis()` advances 1 ms per `digitalRead()`, so `setup()`'s one-second
  boot wait ends after about 1000 reads. Set `host_now` to jump ahead.
- Every reply build stamps the command watchdog, as on the board, so a
  GET_STATE or GET_WATCHDOG query between an arm and the expected trip moves
  the trip.
- `setup()` and `loop()` keep state in file statics. Each case that needs a
  cold boot runs as its own process: see the `test` target in the Makefile.
- Add the file to `SINGLE` in the Makefile and a row to the table above.

Not covered here: how well the PID controls a real heater, the thermocouple timing, and
anything that needs the board.
