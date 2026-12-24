#include <Arduino.h>
#include <PID_v1.h>
#include <max6675.h>

#include <crumbs.h>
#include <crumbs_arduino.h>
#include <bread/rlht_ops.h>

// Watchdog
#if defined(__AVR__) || defined(ARDUINO_ARCH_MEGAAVR)
#include <avr/wdt.h>
#endif

#include "config.h"
#include "config_hardware.h"
#include "globals.h"
#if RLHT_HAS_STATUS_LED
#include <bsc_status_led.h>
#endif

static crumbs_context_t ctx;
#if RLHT_HAS_STATUS_LED
#if LED_PIN != 5
#error "bread-slice-core's status LED driver writes D5"
#endif
static bsc::StatusLed statusLed;
#endif

// Active LOW with the internal pull-up; release after 25 ms high.
bsc::EStop estopInput(ESTOP);
bsc::CommandWatchdog commandWatchdog;

RLHT_SLICE slice;
Timing timing = {0};
volatile uint8_t heaterFaults = 0;
volatile bool watchdogCommandsOnly = false;

void livenessStamp()
{
    if (!watchdogCommandsOnly)
        commandWatchdog.stamp(millis());
}

static_assert(RLHT_OVERTEMP_C > RLHT_SETPOINT_MAX_C,
              "RLHT_OVERTEMP_C must be above RLHT_SETPOINT_MAX_C, or a reachable setpoint faults");
static_assert(RLHT_NO_RISE_OUTPUT_PCT > 0 && RLHT_NO_RISE_OUTPUT_PCT <= 100,
              "RLHT_NO_RISE_OUTPUT_PCT must be 1 to 100");
static_assert(RLHT_OVERTEMP_READS >= 1 && RLHT_OVERTEMP_READS <= 255,
              "RLHT_OVERTEMP_READS must be 1 to 255");

static ControlMode appliedMode = CLOSED_LOOP;
static bool pidTuningsApplied = false;
static double lastKp1 = 0.0;
static double lastKi1 = 0.0;
static double lastKd1 = 0.0;
static double lastKp2 = 0.0;
static double lastKi2 = 0.0;
static double lastKd2 = 0.0;

// The contract's period range (rlht_ops.h). SET_PERIODS over I2C refuses a
// period outside it; the serial path and the boot defaults clamp to it.
static uint16_t clampRelayPeriod(uint16_t p)
{
    if (p < RLHT_PERIOD_MIN_MS)
        return RLHT_PERIOD_MIN_MS;
    if (p > RLHT_PERIOD_MAX_MS)
        return RLHT_PERIOD_MAX_MS;
    return p;
}

static void relaysLow()
{
    digitalWrite(RELAY1, LOW);
#if (RLHT_RELAY_COUNT >= 2)
    digitalWrite(RELAY2, LOW);
#endif
}

// Deferred relay period storage: ISR writes pending values, main loop applies.
static volatile uint16_t pendingPeriod1 = 0;
static volatile uint16_t pendingPeriod2 = 0;
static volatile bool periodPending1 = false;
static volatile bool periodPending2 = false;

MAX6675 thermocouple1(TC_CLK, TC_CS1, TC_DATA);
MAX6675 thermocouple2(TC_CLK, TC_CS2, TC_DATA);

// The PIDs work on main-loop-owned copies, never on slice fields the command
// handlers write: writing a snapshot back into slice overwrote any command
// that landed between the snapshot and the write-back (feastorg/Slice_RLHT#14).
static double pidInput1 = 0.0;
static double pidOutput1 = 0.0;
static double pidSetpoint1 = 0.0;
static double pidInput2 = 0.0;
static double pidOutput2 = 0.0;
static double pidSetpoint2 = 0.0;
// Set by each thermocouple reading and cleared by the compute that takes it,
// so each reading gets one compute (feastorg/Slice_RLHT#53).
static bool pidReadingPending1 = false;
static bool pidReadingPending2 = false;
// Set by each thermocouple reading and by the end of a hold, so the next
// relayControlLogic() pass takes a snapshot whatever the interval.
static bool snapshotDue = true;

PID relay1PID(&pidInput1, &pidOutput1, &pidSetpoint1,
              slice.relayHeater1.Kp, slice.relayHeater1.Ki, slice.relayHeater1.Kd, DIRECT);
PID relay2PID(&pidInput2, &pidOutput2, &pidSetpoint2,
              slice.relayHeater2.Kp, slice.relayHeater2.Ki, slice.relayHeater2.Kd, DIRECT);

static void apply_mode_transition_if_needed(ControlMode mode)
{
    if (mode == appliedMode)
        return;

    if (mode == CLOSED_LOOP)
    {
        // Start from 0, not from the open-loop duty or an earlier PID output:
        // computeHeater() switches each PID to automatic with a fresh input,
        // and Initialize() seeds the integral from this output
        // (feastorg/Slice_RLHT#17).
        pidOutput1 = 0;
        pidOutput2 = 0;
        appliedMode = CLOSED_LOOP;
        return;
    }

    if (mode == OPEN_LOOP)
    {
        relay1PID.SetMode(MANUAL);
        relay2PID.SetMode(MANUAL);
        appliedMode = OPEN_LOOP;
    }
}

static void apply_tunings_if_needed(double kp1, double ki1, double kd1,
                                    double kp2, double ki2, double kd2)
{
    bool changed = !pidTuningsApplied ||
                   kp1 != lastKp1 || ki1 != lastKi1 || kd1 != lastKd1 ||
                   kp2 != lastKp2 || ki2 != lastKi2 || kd2 != lastKd2;

    if (!changed)
        return;

    // The PIDs compute once per thermocouple reading (see setupRLHT()), so
    // the gains are scaled to that interval: per compute, ki x 0.3 s and
    // kd / 0.3 s, as SetSampleTime(THERMO_UPDATE_TIME_MS) would give.
    relay1PID.SetTunings(kp1, ki1 * THERMO_UPDATE_TIME_MS, kd1 / THERMO_UPDATE_TIME_MS);
    relay2PID.SetTunings(kp2, ki2 * THERMO_UPDATE_TIME_MS, kd2 / THERMO_UPDATE_TIME_MS);

    lastKp1 = kp1;
    lastKi1 = ki1;
    lastKd1 = kd1;
    lastKp2 = kp2;
    lastKi2 = ki2;
    lastKd2 = kd2;
    pidTuningsApplied = true;
}

// A heater with no setpoint is off: its output is held at 0 with its PID in
// manual. PID_v1 re-initialises the integral from the output when it goes
// back to automatic, so a heater starts from 0 when a setpoint returns,
// instead of resuming the duty it had built up (feastorg/Slice_RLHT#13).
static void computeHeater(PID &pid, double &pidSetpoint, double &pidInput, double &pidOutput,
                          bool &readingPending, double setpoint, double input)
{
    if (setpoint <= 0)
    {
        pid.SetMode(MANUAL);
        pidOutput = 0;
        return;
    }
    if (isnan(input))
    {
        // Before AUTOMATIC: a re-initialisation from a NaN input would make
        // the next Compute() NaN.
        pidOutput = 0;
        return;
    }
    pidSetpoint = setpoint;
    pidInput = input;
    pid.SetMode(AUTOMATIC);
    // Only on a new reading: the PID's 1 ms sample time leaves the pacing to
    // the readings.
    if (readingPending && pid.Compute())
        readingPending = false;
}

// Called from the I2C handler, with interrupts off, and from serial, which
// masks the call (#105).
void setRelayPeriod(uint8_t relayId, uint16_t periodMs)
{
    uint16_t p = clampRelayPeriod(periodMs);

    if (relayId == 1)
    {
        pendingPeriod1 = p;
        periodPending1 = true;
        return;
    }

    if (relayId == 2)
    {
        pendingPeriod2 = p;
        periodPending2 = true;
    }
}

// A heater's period change. In open loop it keeps the duty, the share of
// the period the heater is on: the on-time scales by new/old, including a
// duty sent while the change was pending (scaled then to the old period).
// Before, the on-time was clamped to the new period, so 50 % of 10 s became
// 100 % of 1 s.
//
// In closed loop the PID restarts from 0, as on a mode change, a
// thermocouple-select change or a returning setpoint: its integral is in ms
// of the old period, SetOutputLimits() would clamp it to the new one, and a
// shorter period stepped the output to full. PID_v1's integral is private,
// so restarting is the only rescale that can't overshoot. The loop then
// re-integrates over the next few periods.
static void applyPeriod(RelayHeater &h, PID &pid, double &pidOutput, uint16_t p)
{
    // SET_PERIODS carries both heaters' periods; one left as it was is not a
    // change, and its PID keeps running.
    if (p == h.relayPeriod)
        return;

    noInterrupts();
    const uint16_t old = h.relayPeriod;
    h.relayPeriod = p;
    h.relayOnTime *= (double)p / (double)old;
    if (h.relayOnTime > (double)p)
        h.relayOnTime = (double)p;
    interrupts();

    pid.SetOutputLimits(0, p);
    pid.SetMode(MANUAL);
    pidOutput = 0;
}

// Apply deferred relay period changes from main loop context (PID not ISR-safe).
static void applyPendingPeriods()
{
    if (periodPending1)
    {
        noInterrupts();
        const uint16_t p = pendingPeriod1;
        periodPending1 = false;
        interrupts();
        applyPeriod(slice.relayHeater1, relay1PID, pidOutput1, p);
    }

    if (periodPending2)
    {
        noInterrupts();
        const uint16_t p = pendingPeriod2;
        periodPending2 = false;
        interrupts();
        applyPeriod(slice.relayHeater2, relay2PID, pidOutput2, p);
    }
}

void setup()
{
#ifdef MCUSR
    // On the ATmega328P the flag of a watchdog reset keeps the watchdog on, at
    // 16 ms, whatever wdt_disable() does. optiboot clears it; without a
    // bootloader nothing else does.
    MCUSR = 0;
#endif
    wdt_disable();
    // e-stop: no external bias resistor on current boards, so use the internal
    // pull-up. Enable it first, so it has the rest of setup to charge the
    // line before the first sample below.
    estopInput.begin();
    setupSlice();
    setupRLHT();
    // I2C is live from setupSlice(), so sample the e-stop through the boot
    // second instead of sleeping: a line held at power-up, or pressed now,
    // is asserted before loop() runs. The status LED stays blue through it;
    // loop() shows the e-stop state from its first pass. The wait restamps
    // the command watchdog when it ends, so an RLHT_WATCHDOG_BOOT_MS under a
    // second does not trip on the first pass.
    bsc::bootWait(estopInput, 1000, processEStop, &commandWatchdog);
    wdt_enable(WDTO_1S);
}

void loop()
{
    wdt_reset();
    processEStop(estopInput.poll(millis()));
    updateStatusLed();
    watchdogLogic();
    if (measureThermocouples())
        checkHeaterFaults();
    relayControlLogic();
    serialCommands();
    printSerialOutput();
}

// The commands that keep a commands-only lease alive: the ones that start or
// change heating. SET_WATCHDOG, the lease's keepalive, refreshes it through
// arm() in its handler.
static bool is_actuating_op(uint8_t opcode)
{
    return opcode == RLHT_OP_SET_MODE || opcode == RLHT_OP_SET_SETPOINTS ||
           opcode == RLHT_OP_SET_OPEN_DUTY;
}

// Fires for every CRC-valid inbound command frame (SET_REPLY excluded by
// CRUMBS): any valid command proves a live master, so it stamps liveness.
// It does not clear a trip (feastorg/Slice_RLHT#9). The trip latches until
// an explicit clear: BREAD_OP_CLEAR_WATCHDOG_TRIP
// (handler_clear_watchdog_trip), the serial WDCLEAR command, or a reboot.
// SET_WATCHDOG re-arms without clearing (feastorg/Slice_DCMT#26), and
// RLHT_CAP_CLEAR_WATCHDOG_TRIP in GET_CAPS tells a controller so.
//
// Every valid frame stamps liveness, a refused one included: the watchdog
// watches for a live master, not for commands it accepts. on_message runs
// before the opcode's handler, so a frame whose opcode is not a command is
// refused here; CRUMBS cannot reject it itself, since on_message takes every
// frame.
//
// The commands are the opcodes setupSlice() registers a handler for, asked of
// the handler table itself: the contract's opcode tables also hold the GET
// opcodes, which are queries answered through SET_REPLY. A GET opcode sent as
// a command frame has no handler, so it is refused; it read APPLIED before
// (feastorg/Slice_RLHT#36). So is a command whose registration failed.
static void on_crumbs_message(crumbs_context_t *c, const crumbs_message_t *msg)
{
    if (!watchdogCommandsOnly || is_actuating_op(msg->opcode))
        commandWatchdog.stamp(millis());
    if (!crumbs_has_handler(c, msg->opcode))
        (void)crumbs_refuse(c, BREAD_REFUSE_UNKNOWN_OP);
}

void watchdogLogic()
{
    // True once, on the pass that trips: armed, not already tripped (the
    // relayControlLogic hold keeps the relays LOW while it is), and silent
    // for the timeout. commandWatchdog has latched the trip with interrupts
    // off before it returns, so the I2C handlers already refuse heating
    // commands.
    if (!commandWatchdog.check(millis()))
        return;

    relaysLow();

    // Same safe-state fields as processEStop.
    noInterrupts();
    slice.relayHeater1.setpointTemperature = 0;
    slice.relayHeater2.setpointTemperature = 0;
    slice.relayHeater1.relayOnTime = 0;
    slice.relayHeater2.relayOnTime = 0;
    slice.relay1State = false;
    slice.relay2State = false;
    interrupts();
    // relayControlLogic() skips computeHeater() while tripped, so it never
    // sees this setpoint at 0: drop the integral now. A setpoint sent after
    // the clear then starts the PID from an on-time of 0.
    relay1PID.SetMode(MANUAL);
    relay2PID.SetMode(MANUAL);
    pidOutput1 = 0;
    pidOutput2 = 0;
    SLICE_DEBUG_PRINTLN(F("WATCHDOG TRIPPED: bus silent, relays off"));
}

void setupSlice()
{
    int rc;

    Serial.begin(115200);

    crumbs_arduino_init_peripheral(&ctx, I2C_ADR);
    // CRUMBS rejects a frame typed for another family before any handler
    // runs: the families' opcodes overlap, so one misaddressed would
    // otherwise be acted on as an RLHT command. Type 0x00 still matches.
    crumbs_set_type_id(&ctx, RLHT_TYPE_ID);
    crumbs_set_callbacks(&ctx, on_crumbs_message, nullptr, nullptr);

    rc = crumbs_register_handler(&ctx, RLHT_OP_SET_MODE, handler_set_mode, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register RLHT_OP_SET_MODE"));

    rc = crumbs_register_handler(&ctx, RLHT_OP_SET_SETPOINTS, handler_set_setpoints, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register RLHT_OP_SET_SETPOINTS"));

    rc = crumbs_register_handler(&ctx, RLHT_OP_SET_PID, handler_set_pid, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register RLHT_OP_SET_PID"));

    rc = crumbs_register_handler(&ctx, RLHT_OP_SET_PID_PCT, handler_set_pid_pct, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register RLHT_OP_SET_PID_PCT"));

    rc = crumbs_register_handler(&ctx, RLHT_OP_SET_PERIODS, handler_set_periods, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register RLHT_OP_SET_PERIODS"));

    rc = crumbs_register_handler(&ctx, RLHT_OP_SET_TC_SELECT, handler_set_tc_select, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register RLHT_OP_SET_TC_SELECT"));

    rc = crumbs_register_handler(&ctx, RLHT_OP_SET_OPEN_DUTY, handler_set_open_duty, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register RLHT_OP_SET_OPEN_DUTY"));

    rc = crumbs_register_handler(&ctx, BREAD_OP_SET_WATCHDOG, handler_set_watchdog, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register BREAD_OP_SET_WATCHDOG"));

    rc = crumbs_register_handler(&ctx, BREAD_OP_CLEAR_WATCHDOG_TRIP, handler_clear_watchdog_trip, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register BREAD_OP_CLEAR_WATCHDOG_TRIP"));

    rc = crumbs_register_handler(&ctx, BREAD_OP_CLEAR_FAULTS, handler_clear_faults, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register BREAD_OP_CLEAR_FAULTS"));

    rc = crumbs_register_reply_handler(&ctx, 0x00, reply_version, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register version reply handler"));

    rc = crumbs_register_reply_handler(&ctx, RLHT_OP_GET_STATE, reply_get_state, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register RLHT_OP_GET_STATE reply handler"));

    rc = crumbs_register_reply_handler(&ctx, BREAD_OP_GET_CAPS, reply_get_caps, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register BREAD_OP_GET_CAPS reply handler"));

    rc = crumbs_register_reply_handler(&ctx, BREAD_OP_GET_WATCHDOG, reply_get_watchdog, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register BREAD_OP_GET_WATCHDOG reply handler"));

    rc = crumbs_register_reply_handler(&ctx, BREAD_OP_GET_FAULTS, reply_get_faults, nullptr);
    if (rc != 0)
        SLICE_DEBUG_PRINTLN(F("CRUMBS: Failed to register BREAD_OP_GET_FAULTS reply handler"));

#ifdef RLHT_WATCHDOG_BOOT_MS
    // Integration opt-in: come up armed (e.g. e-stop wirings that power-cycle
    // the board). Default builds boot disarmed.
    commandWatchdog.arm((uint16_t)RLHT_WATCHDOG_BOOT_MS, millis());
#endif

#if RLHT_HAS_STATUS_LED
    statusLed.begin();
    statusLed.set(bsc::StatusLed::Boot);
#endif

    SLICE_DEBUG_PRINTLN(F("RLHT SLICE INITIALIZED"));
    SLICE_DEBUG_PRINT(F("VERSION: "));
    SLICE_DEBUG_PRINT(RLHT_MODULE_VER_MAJOR);
    SLICE_DEBUG_PRINT(F("."));
    SLICE_DEBUG_PRINT(RLHT_MODULE_VER_MINOR);
    SLICE_DEBUG_PRINT(F("."));
    SLICE_DEBUG_PRINTLN(RLHT_MODULE_VER_PATCH);
#if (RLHT_HW_GEN == 1)
    SLICE_DEBUG_PRINTLN(F("HW Profile: Gen1"));
#else
    SLICE_DEBUG_PRINTLN(F("HW Profile: Gen2"));
#endif
}

void setupRLHT()
{
    pinMode(RELAY1, OUTPUT);
#if (RLHT_RELAY_COUNT >= 2)
    pinMode(RELAY2, OUTPUT);
#endif

    relaysLow();

    // Deterministic default mapping: Relay1->TC1, Relay2->TC2.
    // Controllers may override this later via RLHT_OP_SET_TC_SELECT.
    slice.relayHeater1.thermocoupleSelect = 1;
    slice.relayHeater2.thermocoupleSelect = 2;

    // Apply initial relay periods directly (no ISR active during setup).
    slice.relayHeater1.relayPeriod = clampRelayPeriod(slice.relayHeater1.relayPeriod);
    relay1PID.SetOutputLimits(0, slice.relayHeater1.relayPeriod);
    slice.relayHeater2.relayPeriod = clampRelayPeriod(slice.relayHeater2.relayPeriod);
    relay2PID.SetOutputLimits(0, slice.relayHeater2.relayPeriod);

    // One compute per thermocouple reading (feastorg/Slice_RLHT#53). At
    // PID_v1's 100 ms default the derivative came as one impulse, three times
    // its size, on the compute after each reading, and as zero on the two
    // after it. PID_v1 times a compute from the previous one, so its own
    // 300 ms schedule would drift against the readings and now and then take
    // two at once. Its sample time is 1 ms instead, so it computes whenever
    // computeHeater() asks, on each reading, and apply_tunings_if_needed()
    // scales the gains to the reading interval.
    relay1PID.SetSampleTime(1);
    relay2PID.SetSampleTime(1);

    appliedMode = CLOSED_LOOP;
    apply_tunings_if_needed(slice.relayHeater1.Kp, slice.relayHeater1.Ki, slice.relayHeater1.Kd,
                            slice.relayHeater2.Kp, slice.relayHeater2.Ki, slice.relayHeater2.Kd);

    timing.lastThermoRead = millis();
    timing.lastSerialPrint = millis();
    timing.relay1Start = millis();
    timing.relay2Start = millis();
}

// Red while the e-stop is held, amber while a command-watchdog trip or a
// latched heater fault holds the heaters off (the hold relayControlLogic and
// checkHeaterFaults apply), green otherwise; red wins over amber. StatusLed
// writes only on a change. Called from loop() only. The boot wait in setup()
// polls the e-stop too, and when that wrote the LED, its first pass replaced
// the boot blue within microseconds.
void updateStatusLed()
{
#if RLHT_HAS_STATUS_LED
    statusLed.set(bsc::StatusLed::stateFor(estopInput.asserted(), commandWatchdog.tripped() || heaterFaults != 0));
#endif
}

// Both relays off, and setpoints and on-times 0: nothing heats until new ones
// arrive.
void heatersOff()
{
    noInterrupts();
    slice.relayHeater1.setpointTemperature = 0;
    slice.relayHeater2.setpointTemperature = 0;
    slice.relayHeater1.relayOnTime = 0;
    slice.relayHeater2.relayOnTime = 0;
    slice.relay1State = false;
    slice.relay2State = false;
    interrupts();

    relaysLow();
    // The loop may skip computeHeater() until a setpoint returns, as it does
    // while the e-stop is held, and never see these at 0: drop the integral
    // now, so heating restarts from 0.
    relay1PID.SetMode(MANUAL);
    relay2PID.SetMode(MANUAL);
    pidOutput1 = 0;
    pidOutput2 = 0;
    // The last snapshot may still say to drive.
    snapshotDue = true;
}

// The line is sampled every pass by estopInput.poll(), not edge-triggered.
// The first LOW sample asserts the e-stop, so bounce or an edge train cannot
// postpone a stop (#29); release needs the line HIGH for 25 ms without a
// single LOW sample. By the time Pressed arrives here, estopInput has set
// asserted() and counted the press with interrupts off, so the I2C handlers
// already refuse heating commands.
void processEStop(bsc::EStop::Event e)
{
    if (e == bsc::EStop::Pressed)
    {
        heatersOff();
        SLICE_DEBUG_PRINTLN(F("ESTOP PRESSED!"));
    }
    else if (e == bsc::EStop::Released)
    {
        // Nothing heats: setpoints and on-times stay 0 until new ones arrive.
        SLICE_DEBUG_PRINTLN(F("ESTOP RELEASED!"));
    }
}

// A MAX6675 frame, as its driver returns it, or NAN if it is no temperature.
// The driver returns NAN for an open thermocouple and for a data line stuck
// high (0xFFFF), but 0.00 C for a line stuck low, so for a dead or unpowered
// converter: a heater would run on that for ever. A thermocouple at 0 C or below
// reads 0.00 too and cannot be told apart, so it is a fault as well. The
// converter's range ends at 1023.75 C; more means that the dummy sign bit, always
// 0, was set.
static double validReading(float celsius)
{
    return celsius > 0.0f && celsius <= 1023.75f ? celsius : NAN;
}

// True on a pass that took a new reading.
bool measureThermocouples()
{
    if (millis() - timing.lastThermoRead >= THERMO_UPDATE_TIME_MS)
    {
        // Read outside the masked window, store inside it: reply_get_state()
        // reads these from the TWI ISR, and an unmasked 4-byte store landing
        // mid-reply reports a mix of the old and new value
        // (feastorg/Slice_RLHT#25).
        const double t1 = validReading(thermocouple1.readCelsius());
        const double t2 = validReading(thermocouple2.readCelsius());
        noInterrupts();
        slice.temperature1 = t1;
        slice.temperature2 = t2;
        interrupts();
        timing.lastThermoRead += THERMO_UPDATE_TIME_MS;
        pidReadingPending1 = true;
        pidReadingPending2 = true;
        snapshotDue = true;
        return true;
    }
    return false;
}

double selectedTemperature(uint8_t thermocoupleSelect)
{
    return (thermocoupleSelect == 2) ? slice.temperature2 : slice.temperature1;
}

volatile bool tcSelectChanged1 = false;
volatile bool tcSelectChanged2 = false;

bool thermocoupleSelectLocked(const RelayHeater &heater)
{
    return slice.mode == CLOSED_LOOP && heater.setpointTemperature > 0;
}

// Latch fault bits and hold the safe state the e-stop and the watchdog trip
// hold: relays off, setpoints and on-times 0, PIDs in manual. The flag is set
// in the same masked window, so the I2C handlers refuse from then on. Clearing
// resumes nothing: the setpoints are 0 until new ones arrive, and a PID put
// back in automatic starts from 0.
static void latchFaults(uint8_t bits)
{
    noInterrupts();
    heaterFaults |= bits;
    slice.relayHeater1.setpointTemperature = 0;
    slice.relayHeater2.setpointTemperature = 0;
    slice.relayHeater1.relayOnTime = 0;
    slice.relayHeater2.relayOnTime = 0;
    slice.relay1State = false;
    slice.relay2State = false;
    interrupts();

    relaysLow();
    relay1PID.SetMode(MANUAL);
    relay2PID.SetMode(MANUAL);
    pidOutput1 = 0;
    pidOutput2 = 0;
    SLICE_DEBUG_PRINTLN(F("HEATER FAULT: relays off until FAULTCLEAR"));
}

uint8_t heatupHours1 = RLHT_HEATUP1_H;
uint8_t heatupHours2 = RLHT_HEATUP2_H;

// Per-thermocouple state, main loop only.
struct Channel
{
    double average = NAN; // over about 10 s
    uint8_t reads = 0;    // that it holds, up to AVERAGE_READS
    double lowest = NAN;  // of the average; creeps up while not heating
    uint8_t hotReads = 0; // in a row above RLHT_OVERTEMP_C
};
static const uint8_t AVERAGE_READS = 10000UL / THERMO_UPDATE_TIME_MS;
static Channel channel1;
static Channel channel2;

// True after RLHT_OVERTEMP_READS readings in a row above the limit.
static bool updateChannel(Channel &c, double temp)
{
    if (isnan(temp))
    {
        c.hotReads = 0;
        return false;
    }
    if (c.reads == 0)
        c.average = temp;
    if (c.reads < AVERAGE_READS)
        c.reads++;
    c.average += (temp - c.average) / c.reads;
    if (c.reads == AVERAGE_READS && !(c.lowest <= c.average))
        c.lowest = c.average;
    if (temp <= RLHT_OVERTEMP_C)
        c.hotReads = 0;
    else if (c.hotReads < RLHT_OVERTEMP_READS)
        c.hotReads++;
    return c.hotReads >= RLHT_OVERTEMP_READS;
}

// A time at full output without a rise.
struct Window
{
    bool open = false;
    unsigned long start = 0;
    double temp = 0.0;
};

// True once RLHT_NO_RISE_MS have passed without a rise of RLHT_NO_RISE_DELTA_C.
static bool expired(Window &w, double temp)
{
    const unsigned long now = millis();
    if (!w.open || temp - w.temp >= RLHT_NO_RISE_DELTA_C)
    {
        w.open = true;
        w.start = now;
        w.temp = temp;
    }
    return now - w.start >= RLHT_NO_RISE_MS;
}

// Per-heater state for the other checks, main loop only.
struct FaultWatch
{
    uint8_t nanReads = 0;
    bool wasNan = false;
    // no rise at full output
    Window single;  // by single readings
    Window average; // by the average, which a spike does not start again
    // no rise in its share of the heat-up
    double waited = 0.0;       // on-time in ms, times the way to the setpoint in C
    double from = NAN;         // the lowest since the last rise
    double hottest = NAN;      // since the setpoint was set or lowered
    bool falling = true;       // to a lower setpoint: the hottest follows it down
    double topSetpoint = 0.0;
    // warming while off
    bool used = false; // it had a setpoint or an on-time since the start
    uint16_t offReads = 0;
    double offLowest = 0.0;
    double otherHottest = 0.0;
    double lastSetpoint = 0.0;
};
static FaultWatch watch1;
static FaultWatch watch2;

static void forgetHeating(FaultWatch &w)
{
    w.single.open = w.average.open = false;
    w.waited = 0;
    w.from = NAN;
    w.hottest = NAN;
}

// True once a heater has been driven for the time allowed without a rise of
// RLHT_NO_RISE_DELTA_C (config.h).
static bool noRise(FaultWatch &w, const Channel &c, double reading, double setpoint, double output, uint16_t period, uint8_t hours)
{
    if (hours == 0)
        return false;
    const double temp = c.average;
    const double percent = output * 100 / period;
    const bool full = percent >= RLHT_NO_RISE_OUTPUT_PCT;
    const bool set = hours != RLHT_HEATUP_UNSET;
    if (!set)
        hours = RLHT_HEATUP_DEFAULT_H;

    // The average is still falling when the heater has just met a cold load.
    if (temp < w.average.temp)
        w.average.temp = temp;
    if (set || !full)
        w.single.open = w.average.open = false;
    else if (expired(w.single, reading) || expired(w.average, temp))
        return true;

    // The hottest so far. After a lower setpoint the heater may fall and settle.
    if (isnan(w.hottest) || setpoint < w.topSetpoint - 5)
    {
        w.hottest = temp;
        w.falling = true;
        w.topSetpoint = setpoint;
    }
    if (setpoint > w.topSetpoint)
        w.topSetpoint = setpoint;
    if (temp > w.hottest + 1)
        w.falling = false;
    if (w.falling ? temp < w.hottest : temp > w.hottest)
        w.hottest = temp;

    // A warm heater may level off below its setpoint. A probe that falls off one
    // loses much of what it had gained, but can still read warmer than the lowest.
    const double gained = temp - c.lowest;
    const bool lost = w.hottest - temp > (w.hottest - c.lowest) / 3;
    const bool warm = !lost && gained >= (set && full ? (setpoint - c.lowest) / 2 : RLHT_WARM_C);
    if (warm || temp >= w.from + RLHT_NO_RISE_DELTA_C)
    {
        w.waited = 0;
        w.from = temp;
        return false;
    }
    if (!(w.from <= temp))
        w.from = temp;
    if (percent < RLHT_DRIVEN_PCT || setpoint <= temp)
        return false;
    // At full output a rise may take hours * RLHT_NO_RISE_DELTA_C / way. A way over
    // `most` would make that less than RLHT_NO_RISE_MS.
    const double most = hours * (3600000.0 * RLHT_NO_RISE_DELTA_C / RLHT_NO_RISE_MS);
    double way = setpoint - temp;
    if (way > most)
        way = most;
    w.waited += output * way;
    return w.waited >= most * period * ((double)RLHT_NO_RISE_MS / THERMO_UPDATE_TIME_MS);
}

// What the other heater tells about this one's heat.
struct Neighbour
{
    double temp;     // of its own thermocouple, NAN without one
    bool inUse;      // it has a setpoint or an on-time
    bool sharesMine; // both heaters are set to one thermocouple
};

// True for a heater that keeps warming RLHT_OFF_WAIT_MS after it was switched off.
static bool warmsWhileOff(FaultWatch &w, const Channel &c, bool off, const Neighbour &other)
{
    // The other heater warms the thermocouple: the shared one, or one that this
    // heater has never used.
    if (!off || (other.inUse && (other.sharesMine || !w.used)))
    {
        w.offReads = 0;
        return false;
    }
    if (w.offReads == 0)
        w.otherHottest = 0;
    if (other.temp > w.otherHottest)
        w.otherHottest = other.temp;
    else if (other.inUse && isnan(other.temp))
        w.otherHottest = RLHT_OVERTEMP_C; // no way to tell where the heat comes from
    if (isnan(c.average))
        return false;
    const uint16_t minute = 60000UL / THERMO_UPDATE_TIME_MS, wait = RLHT_OFF_WAIT_MS / THERMO_UPDATE_TIME_MS;
    if (w.offReads < wait)
        w.offReads++;
    if (w.offReads <= minute || w.offReads == wait - 1 || c.average < w.offLowest)
        w.offLowest = c.average;
    // Three times the rise counts after a minute: a small heater is at its hottest
    // before the wait is over.
    return c.average - w.offLowest >= (w.offReads < wait ? 3 : 1) * RLHT_OFF_RISE_C && c.average > w.lastSetpoint &&
           c.average > w.otherHottest + 5;
}

static void printHeaterError(uint8_t heater, const __FlashStringHelper *what)
{
    Serial.print(F("ERR: R"));
    Serial.print(heater);
    Serial.println(what);
}

// The no-rise, sensor and warming fault bits one heater sets this reading.
// `active` is true in closed loop with a setpoint and no hold, the only state in
// which it depends on its thermocouple.
static uint8_t heaterFaultBits(uint8_t heater, FaultWatch &w, Channel &c, double temp, double setpoint, bool active,
                               double output, uint16_t period, uint8_t hours, bool off, const Neighbour &other)
{
    const uint8_t overtempBit = heater == 1 ? RLHT_FAULT_H1_OVERTEMP : RLHT_FAULT_H2_OVERTEMP;
    uint8_t bits = 0;

    if (active && isnan(temp))
    {
        if (w.nanReads < RLHT_SENSOR_FAULT_READS)
            w.nanReads++;
        if (w.nanReads >= RLHT_SENSOR_FAULT_READS)
            bits |= heater == 1 ? RLHT_FAULT_H1_SENSOR : RLHT_FAULT_H2_SENSOR;
    }
    else
    {
        w.nanReads = 0;
    }

    if (!active || period == 0)
    {
        forgetHeating(w);
        // For a room that gets warmer, or a probe that was in ice water.
        if (c.lowest < c.average)
            c.lowest += 10.0 * THERMO_UPDATE_TIME_MS / 3600000.0;
    }
    // An open reading stopped the output, for this check too short to count.
    else if (!isnan(temp) && !w.wasNan && noRise(w, c, temp, setpoint, output, period, hours))
    {
        forgetHeating(w);
        printHeaterError(heater, F(" does not warm: probe off? If slow, set HEATUP"));
        bits |= heater == 1 ? RLHT_FAULT_H1_NO_RISE : RLHT_FAULT_H2_NO_RISE;
    }
    w.wasNan = isnan(temp);

    if (setpoint > 0)
        w.lastSetpoint = setpoint;
    if (setpoint > 0 || !off)
        w.used = true;
    if (warmsWhileOff(w, c, off, other))
    {
        w.offReads = 0; // after a clear it has to warm again
        if (!(heaterFaults & overtempBit))
            printHeaterError(heater, F(" warms while off: relay welded?"));
        bits |= overtempBit;
    }

    return bits;
}

// Runs on each new thermocouple reading (#48, RLHT_CAP_FAULTS).
void checkHeaterFaults()
{
    noInterrupts();
    const bool hold = estopInput.asserted() || commandWatchdog.tripped() || heaterFaults != 0;
    const bool closed = (slice.mode == CLOSED_LOOP);
    const double sp1 = slice.relayHeater1.setpointTemperature;
    const double sp2 = slice.relayHeater2.setpointTemperature;
    const bool on1 = slice.relayHeater1.relayOnTime > 0;
    const uint8_t tc1 = slice.relayHeater1.thermocoupleSelect;
    interrupts();

    // Both thermocouples, also one that no heater uses: it still is on
    // something that a heater can overheat.
    const bool hot1 = updateChannel(channel1, slice.temperature1);
    const bool hot2 = updateChannel(channel2, slice.temperature2);
    uint8_t bits = 0;
    const double t1 = selectedTemperature(tc1);
#if (RLHT_RELAY_COUNT >= 2)
    noInterrupts();
    const bool on2 = slice.relayHeater2.relayOnTime > 0;
    const uint8_t tc2 = slice.relayHeater2.thermocoupleSelect;
    interrupts();
    const double t2 = selectedTemperature(tc2);
    // The heaters that use it, or else the one of the same number.
    if (tc1 == 2 ? hot2 : hot1)
        bits |= RLHT_FAULT_H1_OVERTEMP;
    if (tc2 == 2 ? hot2 : hot1)
        bits |= RLHT_FAULT_H2_OVERTEMP;
    if (hot1 && !bits)
        bits |= RLHT_FAULT_H1_OVERTEMP;
    if (hot2 && !bits)
        bits |= RLHT_FAULT_H2_OVERTEMP;
    const bool shared = (tc1 == 2) == (tc2 == 2);
    const Neighbour of2 = {shared ? NAN : t1, on1 || sp1 > 0, shared};
    const Neighbour of1 = {shared ? NAN : t2, on2 || sp2 > 0, shared};
    bits |= heaterFaultBits(2, watch2, tc2 == 2 ? channel2 : channel1, t2, sp2, closed && sp2 > 0 && !hold, pidOutput2,
                            slice.relayHeater2.relayPeriod, heatupHours2, !on2, of2);
#else
    // Gen1 has no second heater to fault.
    const Neighbour of1 = {NAN, false, false};
    if (hot1 || hot2)
        bits |= RLHT_FAULT_H1_OVERTEMP;
    (void)sp2;
    (void)watch2;
#endif
    bits |= heaterFaultBits(1, watch1, tc1 == 2 ? channel2 : channel1, t1, sp1, closed && sp1 > 0 && !hold, pidOutput1,
                            slice.relayHeater1.relayPeriod, heatupHours1, !on1, of1);

    if (bits != 0 && (bits & ~heaterFaults) != 0)
        latchFaults(bits);
}

// What actuateRelay() drives between snapshots: the on-times the last
// snapshot settled on.
static double drive1 = 0.0;
static double drive2 = 0.0;
static unsigned long lastSnapshotMs = 0;

// Snapshot ISR-written command fields, run the PIDs and publish the on-times.
// Keep each masked window short (<~10 us): a long cli window delays TWI ISR
// entry at the SLA+R boundary and the resulting clock stretch is mishandled
// by Linux SBC I2C masters (see feastorg/Slice_DCMT#3). Per-heater fields stay
// in one window so a heater's tunings are never torn; a torn view across
// windows self-corrects next snapshot.
static void takeSnapshot()
{
    noInterrupts();
    ControlMode localMode = slice.mode;
    double sp1 = slice.relayHeater1.setpointTemperature;
    double sp2 = slice.relayHeater2.setpointTemperature;
    double onTime1 = slice.relayHeater1.relayOnTime;
    double onTime2 = slice.relayHeater2.relayOnTime;
    interrupts();

    noInterrupts();
    double kp1 = slice.relayHeater1.Kp;
    double ki1 = slice.relayHeater1.Ki;
    double kd1 = slice.relayHeater1.Kd;
    const bool pct1 = slice.relayHeater1.gainsPercent;
    uint8_t tc1 = slice.relayHeater1.thermocoupleSelect;
    const bool tcChanged1 = tcSelectChanged1;
    tcSelectChanged1 = false;
    interrupts();

    noInterrupts();
    double kp2 = slice.relayHeater2.Kp;
    double ki2 = slice.relayHeater2.Ki;
    double kd2 = slice.relayHeater2.Kd;
    const bool pct2 = slice.relayHeater2.gainsPercent;
    uint8_t tc2 = slice.relayHeater2.thermocoupleSelect;
    const bool tcChanged2 = tcSelectChanged2;
    tcSelectChanged2 = false;
    interrupts();

    // A select changes only while its heater is off or in open loop
    // (thermocoupleSelectLocked()), so restarting from 0 drops no heating. A
    // setpoint that landed since the change then starts the PID from the new
    // sensor, as a returning setpoint does.
    if (tcChanged1)
    {
        relay1PID.SetMode(MANUAL);
        pidOutput1 = 0;
    }
    if (tcChanged2)
    {
        relay2PID.SetMode(MANUAL);
        pidOutput2 = 0;
    }

    // The snapshot is read, never written back: the command handlers own
    // mode, setpoints, gains, thermocouple selects and the open-loop on-times,
    // and a write-back would overwrite a command that landed after the
    // snapshot (feastorg/Slice_RLHT#14).

    apply_mode_transition_if_needed(localMode);
    // Percent gains (SET_PID_PCT) become ms at each heater's running period;
    // relayPeriod is written only by applyPendingPeriods() in this loop, so a
    // period change gives new ms gains on the next snapshot.
    if (pct1)
    {
        const double s1 = slice.relayHeater1.relayPeriod / 100.0;
        kp1 *= s1;
        ki1 *= s1;
        kd1 *= s1;
    }
    if (pct2)
    {
        const double s2 = slice.relayHeater2.relayPeriod / 100.0;
        kp2 *= s2;
        ki2 *= s2;
        kd2 *= s2;
    }
    apply_tunings_if_needed(kp1, ki1, kd1, kp2, ki2, kd2);

    if (localMode == CLOSED_LOOP)
    {
        computeHeater(relay1PID, pidSetpoint1, pidInput1, pidOutput1, pidReadingPending1, sp1, selectedTemperature(tc1));

#if (RLHT_RELAY_COUNT >= 2)
        computeHeater(relay2PID, pidSetpoint2, pidInput2, pidOutput2, pidReadingPending2, sp2, selectedTemperature(tc2));
#else
        // Gen1 has no second heater: its snapshot fields go unused.
        (void)sp2;
        (void)tc2;
#endif

        drive1 = pidOutput1;
        drive2 = pidOutput2;

        // In closed loop the on-time is the PID's to publish. Skip it if a
        // SET_MODE open landed during this pass: the on-time is the open-duty
        // handler's from then on.
        noInterrupts();
        if (slice.mode == CLOSED_LOOP)
        {
            slice.relayHeater1.relayOnTime = pidOutput1;
#if (RLHT_RELAY_COUNT >= 2)
            slice.relayHeater2.relayOnTime = pidOutput2;
#endif
        }
        interrupts();
    }
    else if (localMode == OPEN_LOOP)
    {
        // In open loop, drive from the snapshot of the handler-written on-times.
        drive1 = onTime1;
        drive2 = onTime2;
    }
    else
    {
        // Drives of 0 hold both relays off until a valid mode arrives.
        drive1 = 0.0;
        drive2 = 0.0;
        SLICE_DEBUG_PRINTLN(F("ERROR INVALID MODE, ENTERED UNKNOWN STATE!"));
    }
}

void relayControlLogic()
{
    // Apply any deferred relay period changes from ISR context.
    applyPendingPeriods();

    // A tripped command watchdog or a latched fault holds the same safe state
    // as e-stop until an explicit clear (CLEAR_WATCHDOG_TRIP or serial
    // WDCLEAR; CLEAR_FAULTS or serial FAULTCLEAR). Checked on every pass and
    // with no masked window: each flag is one byte, read in one instruction,
    // and only the main loop sets them.
    if (estopInput.asserted() || commandWatchdog.tripped() || heaterFaults != 0)
    {
        relaysLow();
        if (slice.relay1State || slice.relay2State)
        {
            noInterrupts();
            slice.relay1State = false;
            slice.relay2State = false;
            interrupts();
        }
        // After the hold, the first pass drives from a fresh snapshot.
        snapshotDue = true;
        return;
    }

    // The masked snapshot only on a new reading or once the interval has
    // passed, not on every pass (feastorg/Slice_RLHT#81).
    const unsigned long now = millis();
    if (snapshotDue || now - lastSnapshotMs >= RLHT_SNAPSHOT_INTERVAL_MS)
    {
        snapshotDue = false;
        lastSnapshotMs = now;
        takeSnapshot();
    }

    actuateRelay(RELAY1, timing.relay1Start, timing.relay1OffInPeriod, (unsigned long)slice.relayHeater1.relayPeriod,
                 (unsigned long)drive1, slice.relay1State);
#if (RLHT_RELAY_COUNT >= 2)
    actuateRelay(RELAY2, timing.relay2Start, timing.relay2OffInPeriod, (unsigned long)slice.relayHeater2.relayPeriod,
                 (unsigned long)drive2, slice.relay2State);
#endif
}

// Time-proportioning: in each period the relay is on from the start for the
// on-time, then off. The on-time is recomputed on every thermocouple reading,
// and at high gain one reading's step can move it past the time elapsed in
// the period and back. Comparing the two on every pass then switched the
// relay on and off several times a period, which wears a mechanical relay.
// So a relay switches at most once on and once off per period: once it has
// turned off within a period, it stays off until the next period starts. A
// shorter on-time, a hold or a setpoint of 0 still turns it off at once. A
// relay off since the period started can still turn on when its on-time
// rises past the elapsed time.
void actuateRelay(uint8_t relayPin, unsigned long &relayStart, bool &offInPeriod, unsigned long relayPeriod,
                  unsigned long relayOnTime, bool &relayState)
{
    unsigned long currentTime = millis();

    if (relayPeriod == 0)
    {
        digitalWrite(relayPin, LOW);
        relayState = false;
        return;
    }

    // Move to the current period, whole periods at a time: after a stall
    // longer than one period, a single step would leave the elapsed time past
    // the period and read a full on-time as off.
    if (currentTime - relayStart >= relayPeriod)
    {
        relayStart += ((currentTime - relayStart) / relayPeriod) * relayPeriod;
        offInPeriod = false;
    }

    const bool wasOn = relayState;
    relayState = !offInPeriod && (currentTime - relayStart) < relayOnTime;
    if (wasOn && !relayState)
        offInPeriod = true;
    digitalWrite(relayPin, relayState ? HIGH : LOW);
}
