// A period change. Open loop keeps the duty: an on-time set before the
// change, or a duty sent while the change is pending, scales to the new
// period instead of clamping to it. Closed loop restarts the PID from 0, so
// no state from the old period, including a saturated output, a stale
// setpoint or two changes before a reading, can step the output up.
#include "host.h"
#include "globals.h"
#include "config_hardware.h"
#include <bread/rlht_ops.h>
#include <cmath>
#include <cstdio>

void setup();
void loop();

static void send_mode(uint8_t m)
{
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_MODE, &m, 1);
    (void)host_read_ack();
}

static void send_periods(uint16_t p1, uint16_t p2)
{
    const uint8_t p[4] = {(uint8_t)(p1 & 0xFF), (uint8_t)(p1 >> 8), (uint8_t)(p2 & 0xFF), (uint8_t)(p2 >> 8)};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_PERIODS, p, 4);
    (void)host_read_ack();
}

static void send_duty(uint8_t d1)
{
    const uint8_t p[2] = {d1, 0};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_OPEN_DUTY, p, 2);
    (void)host_read_ack();
}

static void send_setpoints(int16_t a, int16_t b)
{
    const uint8_t p[4] = {(uint8_t)(a & 0xFF), (uint8_t)((uint16_t)a >> 8), (uint8_t)(b & 0xFF),
                          (uint8_t)((uint16_t)b >> 8)};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_SETPOINTS, p, 4);
    (void)host_read_ack();
}

static void send_pid_pct(uint16_t kp1, uint16_t ki1)
{
    const uint16_t g[6] = {kp1, ki1, 0, 0, 0, 0};
    uint8_t p[12];
    for (int i = 0; i < 6; i++)
    {
        p[2 * i] = (uint8_t)(g[i] & 0xFF);
        p[2 * i + 1] = (uint8_t)(g[i] >> 8);
    }
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_PID_PCT, p, 12);
    (void)host_read_ack();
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

static bool near(const char *what, double got, double want, double tol)
{
    printf("     %s: on-time %.1f ms, expected %.1f\n", what, got, want);
    return std::fabs(got - want) <= tol;
}

int main()
{
    host_tc1_celsius = 22.6f;
    host_tc2_celsius = 22.6f;
    setup();
    loop();

    // Open loop: 50 % of 10 s, then a 1 s period. Before, clamped to 1000.
    send_mode(RLHT_MODE_OPEN_LOOP);
    send_periods(10000, 10000);
    loop();
    send_duty(50);
    loop();
    host_check("open loop 50 % of 10 s is 5000 ms", near("50 % at 10 s", on1(), 5000.0, 0.5));
    send_periods(1000, 1000);
    loop();
    host_check("a change to 1 s keeps 50 %: 500 ms", near("after 10 s to 1 s", on1(), 500.0, 0.5));

    // SET_PERIODS 10 s then SET_OPEN_DUTY 50 before the next pass: the duty
    // is scaled to the old period, then rescaled with the change.
    send_periods(10000, 10000);
    send_duty(50);
    loop();
    host_check("duty sent while the change is pending still gives 50 %",
               near("pending change then 50 %", on1(), 5000.0, 0.5));
    send_periods(1000, 1000);
    send_duty(50);
    loop();
    host_check("and the other way, 10 s to 1 s, 500 ms", near("pending change then 50 % at 1 s", on1(), 500.0, 0.5));

    // Closed loop, integral only, 1 %/(C s): about half of 10 s, then the
    // error at 0. A change to 1 s restarts the PID: no step to full (before,
    // the integral's 5000 ms clamped to 1000), and it re-integrates from 0.
    send_mode(RLHT_MODE_CLOSED_LOOP);
    send_periods(10000, 10000);
    loop();
    send_pid_pct(0, 100);
    send_setpoints(250, 0);
    readings(70); // 21 s at a 2.4 C error
    host_tc1_celsius = 25.0f;
    readings(4);
    printf("     integral at 10 s with the error at 0: %.1f ms\n", on1());
    host_check("the integral built up to about half the period", on1() > 4000.0 && on1() < 6000.0);
    send_periods(1000, 1000);
    readings(4);
    host_check("a change to 1 s restarts the PID: 0, not full output", near("after 10 s to 1 s", on1(), 0.0, 0.5));

    // SET_PERIODS carries both periods. Heater 1's left as it was is not a
    // change: its integral keeps running.
    send_periods(10000, 10000);
    readings(2);
    host_tc1_celsius = 22.6f;
    readings(70);
    host_tc1_celsius = 25.0f;
    readings(4);
    const double held = on1();
    send_periods(10000, 5000);
    readings(4);
    host_check("an unchanged period keeps the PID running", near("same period resent", on1(), held, 0.5));

    // Overshoot, P only: 40 C against 25 C saturates the output at 0. A change
    // then the temperature back at the setpoint: still 0. An estimate from the
    // clamped output read it as a large integral and drove full output.
    send_pid_pct(1000, 0); // kp 10 %/C
    send_periods(10000, 10000);
    host_tc1_celsius = 40.0f;
    readings(4);
    host_check("40 C against 25 C: output 0", near("overshoot", on1(), 0.0, 0.5));
    send_periods(1000, 1000);
    readings(1);
    host_tc1_celsius = 25.0f;
    readings(4);
    host_check("after a change during the overshoot, at the setpoint: 0", near("overshoot then 25 C", on1(), 0.0, 0.5));

    // An off heater: last run above its setpoint, setpoint 0, then a period
    // change and a setpoint in the same pass. It starts from 0 (#13).
    host_tc1_celsius = 30.0f;
    send_setpoints(250, 0);
    readings(4);
    send_setpoints(0, 0);
    readings(2);
    host_tc1_celsius = 25.0f;
    send_periods(5000, 5000);
    send_setpoints(250, 0);
    readings(4);
    host_check("off heater, period change and setpoint together: starts from 0", near("off then back", on1(), 0.0, 0.5));

    // Two changes before a reading, 10 s to 5 s to 10 s in consecutive passes,
    // P only at a 1 C error: the P share, 10 %, nothing compounded.
    send_periods(10000, 10000);
    readings(2);
    host_tc1_celsius = 24.0f;
    readings(4);
    host_check("kp 10 %/C at a 1 C error, 10 s: 1000 ms", near("P at 10 s", on1(), 1000.0, 1.0));
    send_periods(5000, 5000);
    loop();
    send_periods(10000, 10000);
    loop();
    readings(2);
    host_check("two changes before a reading: still 1000 ms", near("after 10 s to 5 s to 10 s", on1(), 1000.0, 1.0));

    // Never above the period, whatever the order.
    host_check("never above the period", on1() <= (double)slice.relayHeater1.relayPeriod);

    return host_finish();
}
