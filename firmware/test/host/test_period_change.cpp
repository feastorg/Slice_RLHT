// A period change keeps a heater's duty, the share of the period it is on.
// Open loop: an on-time set before the change, or a duty sent while the
// change is pending, scales to the new period instead of clamping to it.
// Closed loop: the PID's integral scales too, so a shorter period does not
// step the output to full.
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

    // Closed loop, integral only, 1 %/(C s) against a 2.4 C error at 10 s:
    // about 50 % after 21 s. With the error at 0 the integral holds; a change
    // to 1 s keeps the share. Before, the integral's 5000 ms clamped to 1000.
    send_mode(RLHT_MODE_CLOSED_LOOP);
    send_periods(10000, 10000);
    loop();
    send_pid_pct(0, 100);
    send_setpoints(250, 0);
    readings(70); // 21 s
    host_tc1_celsius = 25.0f;
    readings(4);
    const double before = on1();
    printf("     integral at 10 s with the error at 0: %.1f ms (%.1f %%)\n", before, before / 100.0);
    host_check("the integral built up to about half the period", before > 4000.0 && before < 6000.0);
    send_periods(1000, 1000);
    readings(4);
    host_check("a change to 1 s keeps the share, not full output",
               near("integral after 10 s to 1 s", on1(), before / 10.0, before / 100.0));

    // And back: a change to 10 s keeps it too, instead of a tenth.
    const double before2 = on1();
    send_periods(10000, 10000);
    readings(4);
    host_check("a change back to 10 s keeps the share",
               near("integral after 1 s to 10 s", on1(), before2 * 10.0, before2 / 10.0));

    // P and I together, percent gains, with an error: the share is kept, P
    // through the gain conversion and I through the rescale.
    host_tc1_celsius = 24.0f; // 1 C below
    send_pid_pct(1000, 100);  // kp 10 %/C, ki 1 %/(C s)
    readings(4);
    const double share10 = on1() / 10000.0;
    send_periods(1000, 1000);
    readings(1);
    const double share1 = on1() / 1000.0;
    printf("     P+I share at 10 s %.3f, at 1 s %.3f\n", share10, share1);
    host_check("P + I: the share after the change is within 2 points", std::fabs(share1 - share10) < 0.02);

    return host_finish();
}
