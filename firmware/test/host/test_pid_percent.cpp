// SET_PID_PCT (RLHT_CAP_PID_PERCENT): gains in percent of the relay period,
// converted to ms at the running period and again when SET_PERIODS changes
// it. SET_PID's ms gains still apply when it is sent last. The PID's output,
// the on-time, stays within the period, and the integral does not wind up
// past it.
#include "host.h"
#include "globals.h"
#include "config_hardware.h"
#include <bread/bread_caps.h>
#include <bread/rlht_ops.h>
#include <cmath>
#include <cstdio>

void setup();
void loop();

static void send_setpoints(int16_t a, int16_t b)
{
    const uint8_t p[4] = {(uint8_t)(a & 0xFF), (uint8_t)((uint16_t)a >> 8), (uint8_t)(b & 0xFF),
                          (uint8_t)((uint16_t)b >> 8)};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_SETPOINTS, p, 4);
}

static void send_periods(uint16_t p1, uint16_t p2)
{
    const uint8_t p[4] = {(uint8_t)(p1 & 0xFF), (uint8_t)(p1 >> 8), (uint8_t)(p2 & 0xFF), (uint8_t)(p2 >> 8)};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_PERIODS, p, 4);
}

// Six u16 gains, heater 1's then heater 2's, as SET_PID_PCT (x100) or the
// 12-byte SET_PID (x1000) carries them.
static void send_gains(uint8_t opcode, uint16_t kp1, uint16_t ki1, uint16_t kd1, uint8_t len = 12)
{
    const uint16_t g[6] = {kp1, ki1, kd1, 0, 0, 0};
    uint8_t p[12];
    for (int i = 0; i < 6; i++)
    {
        p[2 * i] = (uint8_t)(g[i] & 0xFF);
        p[2 * i + 1] = (uint8_t)(g[i] >> 8);
    }
    host_send(RLHT_TYPE_ID, opcode, p, len);
}

static bool applied() { return host_read_ack().status == CRUMBS_ACK_APPLIED; }

static bool refused(uint8_t reason)
{
    const crumbs_ack_t a = host_read_ack();
    return a.status == CRUMBS_ACK_REFUSED && a.reason == reason;
}

static void readings(int n)
{
    for (int i = 0; i < n; i++)
    {
        host_now += THERMO_UPDATE_TIME_MS;
        loop();
    }
}

static double on1() { return slice.relayHeater1.relayOnTime; }

static bool near(double got, double want, double tol)
{
    printf("     on-time %.1f ms, expected %.1f\n", got, want);
    return std::fabs(got - want) <= tol;
}

int main()
{
    host_tc1_celsius = 22.6f;
    host_tc2_celsius = 22.6f;
    setup();
    readings(2);

    crumbs_message_t reply;
    bread_caps_result_t caps = {};
    host_check("GET_CAPS advertises RLHT_CAP_PID_PERCENT",
               host_query(BREAD_OP_GET_CAPS, &reply) && bread_caps_parse_payload(reply.data, reply.data_len, &caps) == 0 &&
                   (caps.flags & RLHT_CAP_PID_PERCENT) != 0);

    send_gains(RLHT_OP_SET_PID_PCT, 2550, 0, 0, 11);
    host_check("an 11-byte SET_PID_PCT is refused MALFORMED", refused(BREAD_REFUSE_MALFORMED));
    host_check("and stores nothing", !slice.relayHeater1.gainsPercent);

    // Kp 25.5 % per C, P only, against a 2.4 C error: 61.2 % of the period.
    send_periods(10000, 10000);
    (void)host_read_ack();
    send_gains(RLHT_OP_SET_PID_PCT, 2550, 0, 0);
    host_check("SET_PID_PCT is applied", applied() && slice.relayHeater1.gainsPercent && slice.relayHeater1.Kp == 25.5);
    send_setpoints(250, 0); // 25.0 C
    (void)host_read_ack();
    readings(4);
    host_check("at a 10 s period, Kp 25.5 %/C x 2.4 C is 6120 ms", near(on1(), 6120.0, 30.0));

    send_periods(1000, 1000);
    (void)host_read_ack();
    readings(4);
    host_check("at a 1 s period the same gain is 612 ms", near(on1(), 612.0, 5.0));

    // SET_PID sent last: its gains are ms again, 25.5 ms/C x 2.4 C.
    send_gains(RLHT_OP_SET_PID, 25500, 0, 0);
    host_check("a later SET_PID is applied in ms", applied() && !slice.relayHeater1.gainsPercent);
    readings(4);
    host_check("Kp 25.5 ms/C x 2.4 C is 61.2 ms", near(on1(), 61.2, 2.0));

    // Integral only, 50 %/(C s): the output reaches the period and stops
    // there, and falls as soon as the error turns.
    send_gains(RLHT_OP_SET_PID_PCT, 0, 5000, 0);
    (void)host_read_ack();
    readings(60);
    host_check("the integral holds the on-time at the 1 s period", near(on1(), 1000.0, 0.5));
    host_tc1_celsius = 26.0f; // 1 C above the setpoint
    readings(2);
    host_check("an error of -1 C brings it down within two readings, no windup", on1() < 800.0);

    // Back to a 10 s period with percent gains: rescaled. Setpoint 0 first
    // turns the heater off, which restarts its PID from 0 (no integral kept
    // from the step above).
    send_setpoints(0, 0);
    (void)host_read_ack();
    readings(2);
    host_tc1_celsius = 22.6f;
    send_setpoints(250, 0);
    (void)host_read_ack();
    send_gains(RLHT_OP_SET_PID_PCT, 2550, 0, 0);
    (void)host_read_ack();
    send_periods(10000, 10000);
    (void)host_read_ack();
    readings(4);
    host_check("a period change back to 10 s rescales to 6120 ms", near(on1(), 6120.0, 30.0));

    return host_finish();
}
