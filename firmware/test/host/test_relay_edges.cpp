// A relay switches at most once on and once off per period. The on-time can
// move past the time elapsed in the period and back between readings, and
// the relay must not follow it back on. A shorter on-time still turns it off
// at once; a longer one applies from the next period.
#include "host.h"
#include "globals.h"
#include "config_hardware.h"
#include <bread/rlht_ops.h>
#include <cstdio>

void setup();
void loop();

static void send_mode(uint8_t m) { host_send(RLHT_TYPE_ID, RLHT_OP_SET_MODE, &m, 1); }

static void send_periods(uint16_t p1, uint16_t p2)
{
    const uint8_t p[4] = {(uint8_t)(p1 & 0xFF), (uint8_t)(p1 >> 8), (uint8_t)(p2 & 0xFF), (uint8_t)(p2 >> 8)};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_PERIODS, p, 4);
}

static void send_duty(uint8_t d1)
{
    const uint8_t p[2] = {d1, 0};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_OPEN_DUTY, p, 2);
    (void)host_read_ack();
}

static bool relay1() { return host_pin_level[RELAY1] == HIGH; }

// Runs ms in 10 ms passes; returns relay 1's edges in that time.
static int run_edges(unsigned long ms)
{
    int edges = 0;
    bool last = relay1();
    const unsigned long end = host_now + ms;
    while (host_now < end)
    {
        host_now += 10;
        loop();
        if (relay1() != last)
        {
            edges++;
            last = relay1();
        }
    }
    return edges;
}

// Runs to the next period start; relay 1's period started at timing.relay1Start.
static void to_period_start()
{
    const unsigned long elapsed = (host_now - timing.relay1Start) % 10000UL;
    if (elapsed != 0)
        (void)run_edges(10000UL - elapsed);
    host_now += 10;
    loop();
}

int main()
{
    host_tc1_celsius = 22.0f;
    host_tc2_celsius = 22.0f;
    setup();
    loop();
    send_mode(RLHT_MODE_OPEN_LOOP);
    (void)host_read_ack();
    send_periods(10000, 10000);
    (void)host_read_ack();
    loop();

    // Steady 50 %: one on and one off per period.
    send_duty(50);
    to_period_start();
    host_check("50 %: the relay is on at the period start", relay1());
    const int steady = run_edges(30000);
    printf("     edges over 3 periods at 50 %%: %d\n", steady);
    host_check("50 %: two edges per period over three periods", steady == 6);

    // The on-time jitters across the elapsed time: 49 % and 51 % every
    // 300 ms, as a thermocouple step does at high gain. At most two edges a
    // period; before, the relay followed each crossing.
    to_period_start();
    int worst = 0;
    for (int period = 0; period < 3; period++)
    {
        int edges = 0;
        for (int i = 0; i < 33; i++)
        {
            send_duty((i % 2) ? 49 : 51);
            edges += run_edges(300);
        }
        edges += run_edges(10000 - 33 * 300);
        if (edges > worst)
            worst = edges;
    }
    printf("     most edges in one period with the on-time jittering: %d\n", worst);
    host_check("jittering on-time: at most one on and one off per period", worst <= 2);

    // A cut to 0 turns the relay off at once, and a rise later in the same
    // period does not turn it back on before the next period.
    send_duty(50);
    to_period_start();
    (void)run_edges(2000);
    host_check("on at 2 s into the period at 50 %", relay1());
    send_duty(0);
    (void)run_edges(100);
    host_check("a cut to 0 turns it off at once", !relay1());
    send_duty(50);
    (void)run_edges(1000);
    host_check("raised to 50 % again within the period, it stays off", !relay1());
    to_period_start();
    host_check("on again at the next period start", relay1());

    // A longer on-time applies from the next period, a shorter one at once.
    send_duty(30);
    to_period_start();
    (void)run_edges(4000);
    host_check("off at 4 s with 30 %", !relay1());
    send_duty(60);
    (void)run_edges(1000);
    host_check("raised to 60 % at 4 s, it stays off this period", !relay1());
    to_period_start();
    (void)run_edges(5500);
    host_check("next period: on at 5.5 s with 60 %", relay1());
    send_duty(40);
    (void)run_edges(100);
    host_check("cut to 40 % at 5.6 s: off at once", !relay1());

    // A loop stall longer than a period: at 100 % the relay stays on, with no
    // off-and-on when the loop resumes.
    send_periods(1000, 1000);
    (void)host_read_ack();
    send_duty(100);
    (void)run_edges(3000);
    host_check("100 % at a 1 s period: on", relay1());
    host_now += 2500; // the loop stalls for 2.5 periods
    const int stall = run_edges(1000);
    host_check("after a 2.5-period stall at 100 %, no edges", stall == 0 && relay1());
    send_periods(10000, 10000);
    (void)host_read_ack();
    (void)run_edges(20);

    // Off throughout at 0 %.
    send_duty(0);
    to_period_start();
    host_check("0 %: no edges over a period", run_edges(10000) == 0 && !relay1());

    return host_finish();
}
