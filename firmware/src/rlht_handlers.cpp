#include <Arduino.h>
#include <math.h>

#include <crumbs.h>
#include <crumbs_message_helpers.h>

#include <bread/rlht_ops.h>

#include "config.h"
#include "config_hardware.h"
#include "globals.h"

static int16_t temp_to_deci_c(double t)
{
    if (isnan(t))
        return BREAD_INVALID_I16;

    long scaled = lround(t * 10.0);
    if (scaled > 32767)
        scaled = 32767;
    if (scaled < -32768)
        scaled = -32768;
    return (int16_t)scaled;
}

static double deci_c_to_temp(int16_t t)
{
    return ((double)t) / 10.0;
}

// SET_SETPOINTS carries deci-degrees in an i16, so the ceiling has to fit.
static_assert(RLHT_SETPOINT_MAX_C > 0 && RLHT_SETPOINT_MAX_C <= 3276,
              "RLHT_SETPOINT_MAX_C must be 1 to 3276 C (i16 deci-degrees)");
static const int16_t SETPOINT_MAX_DECI_C = RLHT_SETPOINT_MAX_C * 10;

// 0 if no hold is in force, else the reason to refuse a heat-starting
// command with (RLHT_CAP_ESTOP_HOLD, RLHT_CAP_FAULTS). An e-stop wins over a
// watchdog trip, and both over a latched fault: clearing one does not lift
// the others.
static uint8_t hold_refuse_reason()
{
    if (estopInput.asserted())
        return BREAD_REFUSE_ESTOP;
    if (commandWatchdog.tripped())
        return BREAD_REFUSE_WATCHDOG_TRIP;
    if (heaterFaults != 0)
        return BREAD_REFUSE_FAULT;
    return 0;
}

void handler_set_watchdog(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len, void *user_data)
{
    uint16_t timeout_ms = 0;
    uint8_t flags = 0;
    (void)opcode;
    (void)user_data;

    if (crumbs_msg_read_u16(data, data_len, 0, &timeout_ms) != 0)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }
    // The lease form (RLHT_CAP_WATCHDOG_LEASE): a third byte of flags. A flag
    // this firmware does not define is refused and nothing is armed, so a
    // controller never believes a lease it did not get.
    if (data_len >= BREAD_WATCHDOG_SET_LEASE_PAYLOAD_LEN)
    {
        (void)crumbs_msg_read_u8(data, data_len, 2, &flags);
        if ((flags & ~BREAD_WATCHDOG_FLAG_COMMANDS_ONLY) != 0)
        {
            (void)crumbs_refuse(ctx, BREAD_REFUSE_UNDEFINED_VALUE);
            return;
        }
    }
    watchdogCommandsOnly = (flags & BREAD_WATCHDOG_FLAG_COMMANDS_ONLY) != 0;

    // Arms, re-arms or disarms (0) and stamps liveness. It does not clear a
    // latched trip: re-arming is safe to send while tripped, and releasing
    // the hold is a separate, explicit act (handler_clear_watchdog_trip).
    commandWatchdog.arm(timeout_ms, millis());
}

void handler_clear_watchdog_trip(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len, void *user_data)
{
    (void)opcode;
    (void)data;
    (void)user_data;

    // The payload is empty. A frame that carries one is refused and the
    // trip stays set, so a later payload form is never taken for a plain
    // clear.
    if (data_len != BREAD_WATCHDOG_CLEAR_TRIP_PAYLOAD_LEN)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }

    // BREAD_OP_CLEAR_WATCHDOG_TRIP: an operator's acknowledgement that
    // releasing the hold is safe. Clears the trip and nothing else: the
    // timeout, armed state and trip count are left as they are (liveness is
    // stamped by on_crumbs_message, as for any valid frame). It resumes
    // nothing: SET_MODE, SET_SETPOINTS and SET_OPEN_DUTY were ignored during
    // the trip, so the setpoints and on-times it zeroed are still 0, and
    // nothing heats until a new setpoint or duty arrives.
    commandWatchdog.clear();
}

void handler_clear_faults(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len, void *user_data)
{
    (void)opcode;
    (void)data;
    (void)user_data;

    // Empty, like CLEAR_WATCHDOG_TRIP: a frame with a payload is refused
    // and the faults stay latched.
    if (data_len != BREAD_FAULTS_CLEAR_PAYLOAD_LEN)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }

    // BREAD_OP_CLEAR_FAULTS: an operator's acknowledgement that the cause is
    // dealt with. Clears every fault and resumes nothing: the setpoints and
    // on-times the latch zeroed are still 0. A condition that persists, such
    // as an over-temperature, latches again on the next reading.
    heaterFaults = 0;
}

void reply_get_faults(crumbs_context_t *ctx, crumbs_message_t *reply, void *user_data)
{
    (void)ctx;
    (void)user_data;
    (void)bread_faults_build_reply(reply, RLHT_TYPE_ID, heaterFaults);
    // A reply build proves a live master too.
    livenessStamp();
}

void reply_get_watchdog(crumbs_context_t *ctx, crumbs_message_t *reply, void *user_data)
{
    uint16_t timeout_ms = commandWatchdog.timeoutMs();
    (void)ctx;
    (void)user_data;

    (void)bread_watchdog_build_reply(reply, RLHT_TYPE_ID,
                                     timeout_ms != 0 ? 1 : 0, timeout_ms,
                                     commandWatchdog.tripped() ? 1 : 0, commandWatchdog.tripCount());
    // A reply build proves a live master too.
    livenessStamp();
}

void handler_set_mode(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len, void *user_data)
{
    rlht_set_mode_t v;
    (void)opcode;
    (void)user_data;

    // Refused while the watchdog is tripped, the e-stop is held or a fault
    // is latched, so nothing sent during a hold is stored and acted on when
    // it ends. The trip and
    // the press each set their flag in the same masked window that zeroes
    // the setpoints and on-times, so a frame either lands before it (a mode
    // it set is kept, its setpoints and duties are then zeroed) or sees it
    // and is refused.
    const uint8_t hold = hold_refuse_reason();
    if (hold != 0)
    {
        (void)crumbs_refuse(ctx, hold);
        return;
    }

    if (rlht_set_mode_unpack(data, data_len, &v) != 0)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }

    if (v.mode != RLHT_MODE_CLOSED_LOOP && v.mode != RLHT_MODE_OPEN_LOOP)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_UNDEFINED_VALUE);
        return;
    }

    // Entering open loop starts from 0, not from the PID's last on-time,
    // which open loop would otherwise keep driving with no setpoint to stop it.
    // The setpoints go to 0 too: open loop refuses SET_SETPOINTS (#47), so a
    // kept one could not be cleared there and would heat at the next switch
    // to closed loop (#94).
    if (v.mode == RLHT_MODE_OPEN_LOOP && slice.mode != OPEN_LOOP)
    {
        slice.relayHeater1.relayOnTime = 0;
        slice.relayHeater2.relayOnTime = 0;
        slice.relayHeater1.setpointTemperature = 0;
        slice.relayHeater2.setpointTemperature = 0;
    }
    slice.mode = static_cast<ControlMode>(v.mode);
}

void handler_set_setpoints(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len, void *user_data)
{
    rlht_set_setpoints_t v;
    (void)opcode;
    (void)user_data;

    // Refused while the watchdog is tripped, the e-stop is held or a fault
    // is latched, so nothing sent during a hold is stored and acted on when
    // it ends. The trip and
    // the press each set their flag in the same masked window that zeroes
    // the setpoints and on-times, so a frame either lands before it (a mode
    // it set is kept, its setpoints and duties are then zeroed) or sees it
    // and is refused.
    const uint8_t hold = hold_refuse_reason();
    if (hold != 0)
    {
        (void)crumbs_refuse(ctx, hold);
        return;
    }

    if (rlht_set_setpoints_unpack(data, data_len, &v) != 0)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }

    // RLHT_CAP_SETPOINT_LIMITS (#47). A setpoint above 0 is a closed-loop
    // target: stored in open loop, it would heat at the next switch to closed
    // loop. A setpoint at or below 0 is off, as entering open loop leaves both
    // (#94), so a frame of two of them is accepted in either mode: a
    // controller can always turn both heaters' targets off.
    if (slice.mode != CLOSED_LOOP && (v.sp1_deci_c > 0 || v.sp2_deci_c > 0))
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_WRONG_MODE);
        return;
    }

    // Above the ceiling neither setpoint is stored, unlike the per-channel
    // SETs: a frame is one target for the slice. A setpoint at or below 0 is
    // off and accepted.
    if (v.sp1_deci_c > SETPOINT_MAX_DECI_C || v.sp2_deci_c > SETPOINT_MAX_DECI_C)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_UNDEFINED_VALUE);
        return;
    }

    slice.relayHeater1.setpointTemperature = deci_c_to_temp(v.sp1_deci_c);
    slice.relayHeater2.setpointTemperature = deci_c_to_temp(v.sp2_deci_c);
}

// Two lengths, told apart by data_len, and any other refused MALFORMED
// (#50): 6 bytes, six u8 gains x10 (0 to 25.5 in steps of 0.1); 12 bytes,
// six u16 gains x1000 (0 to 65.535), RLHT_CAP_PID_X1000. Each unpack alone
// accepts trailing bytes, so the length is checked first.
void handler_set_pid(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len, void *user_data)
{
    double kp1, ki1, kd1, kp2, ki2, kd2;
    (void)opcode;
    (void)user_data;

    if (data_len == RLHT_SET_PID_PAYLOAD_LEN)
    {
        rlht_set_pid_t v;
        if (rlht_set_pid_unpack(data, data_len, &v) != 0)
        {
            (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
            return;
        }
        kp1 = v.kp1_x10 / 10.0;
        ki1 = v.ki1_x10 / 10.0;
        kd1 = v.kd1_x10 / 10.0;
        kp2 = v.kp2_x10 / 10.0;
        ki2 = v.ki2_x10 / 10.0;
        kd2 = v.kd2_x10 / 10.0;
    }
    else if (data_len == RLHT_SET_PID_X1000_PAYLOAD_LEN)
    {
        rlht_set_pid_x1000_t v;
        if (rlht_set_pid_x1000_unpack(data, data_len, &v) != 0)
        {
            (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
            return;
        }
        kp1 = v.kp1_x1000 / 1000.0;
        ki1 = v.ki1_x1000 / 1000.0;
        kd1 = v.kd1_x1000 / 1000.0;
        kp2 = v.kp2_x1000 / 1000.0;
        ki2 = v.ki2_x1000 / 1000.0;
        kd2 = v.kd2_x1000 / 1000.0;
    }
    else
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }

    slice.relayHeater1.Kp = kp1;
    slice.relayHeater1.Ki = ki1;
    slice.relayHeater1.Kd = kd1;
    slice.relayHeater1.gainsPercent = false;
    slice.relayHeater2.Kp = kp2;
    slice.relayHeater2.Ki = ki2;
    slice.relayHeater2.Kd = kd2;
    slice.relayHeater2.gainsPercent = false;
}

// SET_PID_PCT (RLHT_CAP_PID_PERCENT): six u16 gains x100 in percent of each
// heater's relay period. They are kept in percent and converted to ms at the
// running period in the control pass, so a later SET_PERIODS keeps the same
// share of the period. Like SET_PID, it is not refused during a hold.
void handler_set_pid_pct(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len,
                         void *user_data)
{
    rlht_set_pid_pct_t v;
    (void)opcode;
    (void)user_data;

    if (rlht_parse_set_pid_pct_payload(data, data_len, &v) != 0)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }

    slice.relayHeater1.Kp = v.kp1_x100 / 100.0;
    slice.relayHeater1.Ki = v.ki1_x100 / 100.0;
    slice.relayHeater1.Kd = v.kd1_x100 / 100.0;
    slice.relayHeater1.gainsPercent = true;
    slice.relayHeater2.Kp = v.kp2_x100 / 100.0;
    slice.relayHeater2.Ki = v.ki2_x100 / 100.0;
    slice.relayHeater2.Kd = v.kd2_x100 / 100.0;
    slice.relayHeater2.gainsPercent = true;
}

void handler_set_periods(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len, void *user_data)
{
    rlht_set_periods_t v;
    (void)opcode;
    (void)user_data;

    if (rlht_set_periods_unpack(data, data_len, &v) != 0)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }

    // A period outside RLHT_PERIOD_MIN_MS..RLHT_PERIOD_MAX_MS is not one the
    // contract defines: that relay keeps its period, the other still takes
    // its own, and the frame is refused. (setRelayPeriod's clamp is for the
    // serial R1PERIOD=/R2PERIOD= path.)
    const bool p1_ok = (v.p1_ms >= RLHT_PERIOD_MIN_MS && v.p1_ms <= RLHT_PERIOD_MAX_MS);
    const bool p2_ok = (v.p2_ms >= RLHT_PERIOD_MIN_MS && v.p2_ms <= RLHT_PERIOD_MAX_MS);
    if (p1_ok)
        setRelayPeriod(1, v.p1_ms);
    if (p2_ok)
        setRelayPeriod(2, v.p2_ms);
    if (!p1_ok || !p2_ok)
        (void)crumbs_refuse(ctx, BREAD_REFUSE_UNDEFINED_VALUE);
}

void handler_set_tc_select(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len, void *user_data)
{
    rlht_set_tc_select_t v;
    (void)opcode;
    (void)user_data;

    if (rlht_set_tc_select_unpack(data, data_len, &v) != 0)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }

    // Each channel is set if it is 1 or 2 and its heater isn't running from
    // its thermocouple (thermocoupleSelectLocked()); resending the select in
    // force changes nothing and is applied. A frame with a channel it can't
    // set still sets the other, then is refused with the first ignored
    // channel's reason.
    uint8_t reason = 0;
    const uint8_t want[2] = {v.tc1, v.tc2};
    RelayHeater *const heater[2] = {&slice.relayHeater1, &slice.relayHeater2};
    for (uint8_t i = 0; i < 2; i++)
    {
        uint8_t r = 0;
        if (want[i] != 1 && want[i] != 2)
            r = BREAD_REFUSE_UNDEFINED_VALUE;
        else if (want[i] != heater[i]->thermocoupleSelect && thermocoupleSelectLocked(*heater[i]))
            r = BREAD_REFUSE_WRONG_MODE;
        else if (want[i] != heater[i]->thermocoupleSelect)
        {
            heater[i]->thermocoupleSelect = want[i];
            if (i == 0)
                tcSelectChanged1 = true;
            else
                tcSelectChanged2 = true;
        }
        if (r != 0 && reason == 0)
            reason = r;
    }
    if (reason != 0)
        (void)crumbs_refuse(ctx, reason);
}

void handler_set_open_duty(crumbs_context_t *ctx, uint8_t opcode, const uint8_t *data, uint8_t data_len, void *user_data)
{
    rlht_set_open_duty_t v;
    (void)opcode;
    (void)user_data;

    // Refused while the watchdog is tripped, the e-stop is held or a fault
    // is latched, so nothing sent during a hold is stored and acted on when
    // it ends. The trip and
    // the press each set their flag in the same masked window that zeroes
    // the setpoints and on-times, so a frame either lands before it (a mode
    // it set is kept, its setpoints and duties are then zeroed) or sees it
    // and is refused.
    const uint8_t hold = hold_refuse_reason();
    if (hold != 0)
    {
        (void)crumbs_refuse(ctx, hold);
        return;
    }

    if (rlht_set_open_duty_unpack(data, data_len, &v) != 0)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_MALFORMED);
        return;
    }

    if (slice.mode != OPEN_LOOP)
    {
        (void)crumbs_refuse(ctx, BREAD_REFUSE_WRONG_MODE);
        return;
    }

    // A duty above RLHT_OPEN_DUTY_MAX_PCT is not one the contract defines:
    // that heater keeps its on-time, the other still takes its own, and the
    // frame is refused.
    const bool d1_ok = (v.duty1_pct <= RLHT_OPEN_DUTY_MAX_PCT);
    const bool d2_ok = (v.duty2_pct <= RLHT_OPEN_DUTY_MAX_PCT);
    if (d1_ok)
        slice.relayHeater1.relayOnTime = map(v.duty1_pct, 0, RLHT_OPEN_DUTY_MAX_PCT, 0, slice.relayHeater1.relayPeriod);
    if (d2_ok)
        slice.relayHeater2.relayOnTime = map(v.duty2_pct, 0, RLHT_OPEN_DUTY_MAX_PCT, 0, slice.relayHeater2.relayPeriod);
    if (!d1_ok || !d2_ok)
        (void)crumbs_refuse(ctx, BREAD_REFUSE_UNDEFINED_VALUE);
}

void reply_version(crumbs_context_t *ctx, crumbs_message_t *reply, void *user_data)
{
    (void)ctx;
    (void)user_data;
    // Every reply build proves a live master (SET_REPLY staging frames are
    // not dispatched to on_message, so this is where poll traffic stamps).
    livenessStamp();
    crumbs_build_version_reply(reply, RLHT_TYPE_ID, RLHT_MODULE_VER_MAJOR, RLHT_MODULE_VER_MINOR, RLHT_MODULE_VER_PATCH);
}

void reply_get_state(crumbs_context_t *ctx, crumbs_message_t *reply, void *user_data)
{
    rlht_state_t s;
    uint8_t flags = 0;
    uint8_t tc_pack = 0;
    uint16_t on1 = 0;
    uint16_t on2 = 0;

    // The controller's periodic state poll is the primary liveness signal.
    livenessStamp();
    double on1d = 0.0;
    double on2d = 0.0;
    (void)ctx;
    (void)user_data;

    if (estopInput.asserted())
        flags |= RLHT_FLAG_ESTOP;
    if (heaterFaults != 0)
        flags |= RLHT_FLAG_FAULT;
    if (slice.relay1State)
        flags |= RLHT_FLAG_RELAY1_ON;
    if (slice.relay2State)
        flags |= RLHT_FLAG_RELAY2_ON;

    on1d = slice.relayHeater1.relayOnTime;
#if (RLHT_RELAY_COUNT >= 2)
    // Gen1 accepts channel-2 commands but has no relay to run them.
    on2d = slice.relayHeater2.relayOnTime;
#endif

    // Defensive clamp for reply serialization only. Runtime invariants should
    // keep values in-range via PID output limits and command validation.
    if (on1d < 0.0)
        on1d = 0.0;
    if (on2d < 0.0)
        on2d = 0.0;
    if (on1d > (double)slice.relayHeater1.relayPeriod)
        on1d = (double)slice.relayHeater1.relayPeriod;
    if (on2d > (double)slice.relayHeater2.relayPeriod)
        on2d = (double)slice.relayHeater2.relayPeriod;

    on1 = (uint16_t)on1d;
    on2 = (uint16_t)on2d;

    tc_pack = (slice.relayHeater1.thermocoupleSelect & 0x03);
    tc_pack |= (uint8_t)((slice.relayHeater2.thermocoupleSelect & 0x03) << 2);

    s.mode = (uint8_t)slice.mode;
    s.flags = flags;
    s.t1_deci_c = temp_to_deci_c(slice.temperature1);
    s.t2_deci_c = temp_to_deci_c(slice.temperature2);
    s.sp1_deci_c = temp_to_deci_c(slice.relayHeater1.setpointTemperature);
    s.sp2_deci_c = temp_to_deci_c(slice.relayHeater2.setpointTemperature);
    s.on1_ms = on1;
    s.on2_ms = on2;
    s.period1_ms = (uint16_t)slice.relayHeater1.relayPeriod;
    s.period2_ms = (uint16_t)slice.relayHeater2.relayPeriod;
    s.tc_select = tc_pack;

    crumbs_msg_init(reply, RLHT_TYPE_ID, RLHT_OP_GET_STATE);
    (void)rlht_state_pack(reply, &s);
    // RLHT_CAP_ESTOP_COUNT: append estop_count at RLHT_STATE_OFF_ESTOP_COUNT,
    // making the reply 20 bytes (rlht_state_pack writes the first 19).
    (void)crumbs_msg_add_u8(reply, estopInput.count());
}

void reply_get_caps(crumbs_context_t *ctx, crumbs_message_t *reply, void *user_data)
{
    (void)ctx;
    (void)user_data;

    livenessStamp();
    (void)bread_caps_build_reply(reply, RLHT_TYPE_ID, RLHT_CAP_LEVEL_1,
                                 RLHT_CAP_BASELINE_FLAGS | RLHT_CAP_CMD_WATCHDOG |
                                     RLHT_CAP_CLEAR_WATCHDOG_TRIP | RLHT_CAP_ESTOP_COUNT |
                                     RLHT_CAP_REFUSES | RLHT_CAP_ESTOP_HOLD | RLHT_CAP_SETPOINT_LIMITS |
                                     RLHT_CAP_FAULTS | RLHT_CAP_WATCHDOG_LEASE |
                                     RLHT_CAP_PID_X1000 | RLHT_CAP_PID_PERCENT);
}
