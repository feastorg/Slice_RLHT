#ifndef CONFIG_H
#define CONFIG_H

// Hardware generation has no default: it selects the relay pin map, and a
// wrong guess drives pins the board does not have (#27).
#ifndef RLHT_HW_GEN
#error "RLHT_HW_GEN is not set: build the board's env with pio run -e <env> (envs in firmware/platformio.ini, boards in docs/hardware-revisions.md)"
#endif

// Bus address is independent of hardware generation.
// Override with a build flag: -DI2C_ADR=<addr>
// 19 (0x13) is outside the addresses CRUMBS says to avoid (#12).
#ifndef I2C_ADR
#define I2C_ADR 19
#endif

// Highest setpoint, in whole degrees C, that SET_SETPOINTS and serial
// R1TEMP=/R2TEMP= accept (#47). Above it, SET_SETPOINTS is refused
// UNDEFINED_VALUE and serial replies out of range; nothing is stored.
// Override with a build flag: -DRLHT_SETPOINT_MAX_C=<C>
#ifndef RLHT_SETPOINT_MAX_C
#define RLHT_SETPOINT_MAX_C 500
#endif

// Heater faults (#48, RLHT_CAP_FAULTS). Each latches until CLEAR_FAULTS,
// serial FAULTCLEAR or a reboot, and holds both heaters off meanwhile.
// These are starting values, not measured ones: a deployment sets them for
// its equipment with build flags.
//
// Over-temperature, in either mode: RLHT_OVERTEMP_READS consecutive
// readings of either thermocouple above RLHT_OVERTEMP_C (whole degrees C),
// whether a heater uses it or not. One bad reading does not latch it (#70).
#ifndef RLHT_OVERTEMP_C
#define RLHT_OVERTEMP_C 525
#endif
#ifndef RLHT_OVERTEMP_READS
#define RLHT_OVERTEMP_READS 3
#endif
// No rise, in closed loop: a probe that has come off the heater, or whose cable
// is shorted. Temperatures here are averages over about 10 s. Two rules:
//
// 1. At full output: the PID output has stayed at or above
//    RLHT_NO_RISE_OUTPUT_PCT of the relay period for RLHT_NO_RISE_MS, and the
//    temperature has risen less than RLHT_NO_RISE_DELTA_C in that time. It stops
//    a slow heater too, and then the heater's own time has to be set (rule 2).
// 2. From RLHT_DRIVEN_PCT of the period: RLHT_HEATUP1_H and RLHT_HEATUP2_H are the
//    longest time, in hours, that each heater may take at full output to its
//    setpoint. A rise of RLHT_NO_RISE_DELTA_C has its share of that time, by how
//    far it is to the setpoint, and longer at a lower output. Each such rise
//    starts the time again. It is never under RLHT_NO_RISE_MS at full output.
//    A heater that has warmed up may level off, so it is not checked
//    (firmware/README.md).
//
// RLHT_HEATUP_UNSET is both rules, the second one with RLHT_HEATUP_DEFAULT_H.
// Hours, by build flag or serial R1HEATUP=<h> until the next reset, replace the
// first rule. 0 is no check.
#ifndef RLHT_NO_RISE_MS
#define RLHT_NO_RISE_MS 120000UL
#endif
#ifndef RLHT_NO_RISE_OUTPUT_PCT
#define RLHT_NO_RISE_OUTPUT_PCT 90
#endif
#ifndef RLHT_NO_RISE_DELTA_C
#define RLHT_NO_RISE_DELTA_C 2.0
#endif
#define RLHT_HEATUP_UNSET 255
#ifndef RLHT_HEATUP1_H
#define RLHT_HEATUP1_H RLHT_HEATUP_UNSET
#endif
#ifndef RLHT_HEATUP2_H
#define RLHT_HEATUP2_H RLHT_HEATUP_UNSET
#endif
#ifndef RLHT_HEATUP_DEFAULT_H
#define RLHT_HEATUP_DEFAULT_H 12
#endif
#ifndef RLHT_DRIVEN_PCT
#define RLHT_DRIVEN_PCT 10
#endif
#ifndef RLHT_WARM_C
#define RLHT_WARM_C 10.0
#endif
// Warming while off, in either mode: a heater whose on-time has been 0 for
// RLHT_OFF_WAIT_MS gets RLHT_OFF_RISE_C warmer than its lowest reading since, above
// its last setpoint, and warmer than the other heater has been. Its relay is then
// probably welded, or its driver shorted. The wait is for the heat that a heavy
// element still holds; three times the rise counts after the first minute.
#ifndef RLHT_OFF_RISE_C
#define RLHT_OFF_RISE_C 20.0
#endif
#ifndef RLHT_OFF_WAIT_MS
#define RLHT_OFF_WAIT_MS 300000UL
#endif
// Sensor, in closed loop with a setpoint: this many consecutive readings of
// an open thermocouple, or of a converter that sends no temperature: 0.00 C, as
// from a data line stuck low, or above 1023.75 C. One reading every THERMO_UPDATE_TIME_MS; the
// first readings after a reset can be NaN.
#ifndef RLHT_SENSOR_FAULT_READS
#define RLHT_SENSOR_FAULT_READS 3
#endif

#ifdef SLICE_DEBUG

#define SLICE_DEBUG_PRINT(...) \
    Serial.print(__VA_ARGS__)

#define SLICE_DEBUG_PRINTLN(...) \
    Serial.println(__VA_ARGS__)

#else
#define SLICE_DEBUG_PRINT(...)
#define SLICE_DEBUG_PRINTLN(...)
#endif

#endif // CONFIG_H
