// A thermocouple that is not on its heater: the no-rise check at any output, for
// heaters that are slow, weak or meet a cold load, and its time per heater. Also a
// heater that warms while it is off, and a hot thermocouple that no heater uses.
#include "host.h"
#include "globals.h"
#include "config.h"
#include <bread/rlht_ops.h>
#include <cmath>
#include <string>

void setup();
void loop();

// A heater: how far full output takes it above 22 C, and its time constant.
struct Heater
{
    double capacity, tau;
    double t = 22, sensor = 22;
    bool detached = false, welded = false;
};
static Heater h1{600, 300}, h2{600, 300};

static void step(Heater &h, double share, float &reads)
{
    h.t += 0.3 * ((h.welded ? 1 : share) * h.capacity - (h.t - 22)) / h.tau;
    h.sensor += 0.3 * ((h.detached ? 22 : h.t) - h.sensor) / 5;
    reads = (float)(floor(h.sensor * 4) / 4);
}
// Runs until a fault or for this many seconds, and returns the seconds.
static double run(double seconds)
{
    double s = 0;
    for (; s < seconds && !heaterFaults; s += 0.3)
    {
        step(h1, slice.relayHeater1.relayOnTime / slice.relayHeater1.relayPeriod, host_tc1_celsius);
        step(h2, RLHT_RELAY_COUNT < 2 ? 0 : slice.relayHeater2.relayOnTime / slice.relayHeater2.relayPeriod, host_tc2_celsius);
        host_now += THERMO_UPDATE_TIME_MS;
        loop();
    }
    return s;
}
static std::string serial(const char *line)
{
    Serial.out.clear();
    Serial.in += std::string(line) + "\n";
    loop();
    return Serial.out;
}
static void gains(double kp, double ki)
{
    slice.relayHeater1.Kp = slice.relayHeater2.Kp = kp;
    slice.relayHeater1.Ki = slice.relayHeater2.Ki = ki;
}
static void setpoint(double sp1, double sp2 = 0)
{
    slice.relayHeater1.setpointTemperature = sp1;
    slice.relayHeater2.setpointTemperature = sp2;
}
// Both heaters cold and as given, nothing latched, nothing learnt.
static void fresh(Heater a, Heater b = {100, 600})
{
    heaterFaults = 0;
    setpoint(0);
    h1 = a;
    h2 = b;
    loop(); // the setpoint of 0 stops the PIDs
    heaterFaults = RLHT_FAULT_H1_SENSOR; // a fault forgets how fast a heater was
    host_tc1_celsius = host_tc2_celsius = 22;
    for (int i = 0; i < 4; i++)
    {
        host_now += THERMO_UPDATE_TIME_MS;
        loop();
    }
    heaterFaults = 0;
}
static bool within(double s, double from, double to) { return s >= from && s <= to; }

int main()
{
    setup();
    loop();
    char what[160];

    // ---- Warming while off: a welded relay, from power-up.
    fresh({400, 1000});
    h1.welded = true;
    Serial.out.clear();
    double s = run(3600);
    host_check("a heater that warms with no setpoint latches H1_OVERTEMP", heaterFaults == RLHT_FAULT_H1_OVERTEMP && within(s, 105, 120));
    host_check("and says so", Serial.out.find("ERR: a heater warms while off, relay welded?\n") != std::string::npos ||
                                  Serial.out.find("ERR: a heater warms while off, relay welded?\r\n") != std::string::npos);
    heaterFaults = 0;
    s = run(3600);
    host_check("after a clear it has to warm for another minute", heaterFaults == RLHT_FAULT_H1_OVERTEMP && s > 60);
    // ---- Off from the start: a rise of 2 C has its share of 12 h, by the way to
    // the setpoint, and more at a low output.
    struct { double sp, kp, minutes; } off[] = {{500, 1, 6.3}, {200, 1, 45.5}, {200, 4, 11.4}, {400, 10, 3.8}, {80, 20, 24.8}};
    for (const auto &c : off)
    {
        Heater a{600, 300};
        a.detached = true;
        fresh(a);
        gains(c.kp, 0);
        setpoint(c.sp);
        const double min = run(86400) / 60;
        snprintf(what, sizeof what, "probe off, setpoint %.0f, Kp %.0f: H1_NO_RISE after %.1f min", c.sp, c.kp, min);
        host_check(what, heaterFaults == RLHT_FAULT_H1_NO_RISE && within(min, c.minutes * 0.9, c.minutes * 1.1));
    }
    {
        Heater a{600, 300};
        a.detached = true;
        fresh(a);
        gains(1, 0);
        setpoint(100); // under 10 % output: 60 C above the room at most
        run(86400);
        host_check("below RLHT_NO_RISE_OUTPUT_PCT nothing latches", heaterFaults == 0 && h1.t < 22 + 61);
    }

    // ---- One that comes off a heater that has shown how fast it is.
    fresh({600, 300});
    gains(10, 0.5);
    setpoint(100);
    run(3600);
    host_check("a heater at its setpoint is healthy", heaterFaults == 0 && fabs(h1.t - 100) < 3);
    h1.detached = true;
    s = run(3600);
    host_check("a probe that comes off then latches within 3 min", heaterFaults == RLHT_FAULT_H1_NO_RISE && within(s, 120, 180));
    // The fault forgets that speed: the next load may be a slower one.
    heaterFaults = 0;
    setpoint(100);
    s = run(86400);
    host_check("after the fault it has the full time again", heaterFaults == RLHT_FAULT_H1_NO_RISE && s > 900);

    // A slower one gets as long as its warm-up took, and less than full output the
    // full time.
    fresh({100, 2000});
    gains(100, 1);
    setpoint(80);
    run(6 * 3600);
    h1.detached = true;
    s = run(3600);
    host_check("a heater that took 3.5 min to warm by 10 C gets that long", heaterFaults == RLHT_FAULT_H1_NO_RISE && within(s, 200, 330));
    fresh({600, 300});
    gains(4, 0);
    setpoint(170); // 59 % output at 22 C
    run(3600);
    h1.detached = true;
    s = run(3600);
    host_check("at 59 % output it gets the full time", heaterFaults == RLHT_FAULT_H1_NO_RISE && s > 900);
    // One reading far too low does not make it look warm.
    {
        Heater a{600, 300};
        a.detached = true;
        fresh(a);
        host_tc1_celsius = 1;
        host_now += THERMO_UPDATE_TIME_MS;
        loop();
        setpoint(400);
        gains(10, 0);
        run(3600);
        host_check("one low reading does not make it look warm", heaterFaults == RLHT_FAULT_H1_NO_RISE);
    }

    // ---- Healthy heaters (#88): 34 W on 8 L of water, 0.06 C/min, and heaters
    // that cannot reach a setpoint of 300 C, which hold at full output.
    struct { double capacity, tau, sp, hours; } slow[] = {
        {43, 12 * 3600.0, 37, 30}, {43, 12 * 3600.0, 55, 60}, {248, 3600, 300, 12}, {263, 3600, 300, 12},
        {278, 3600, 300, 12}, {308, 3600, 300, 12}, {600, 30, 300, 6}};
    for (const auto &c : slow)
        for (int g = 0; g < 2; g++)
        {
            fresh({c.capacity, c.tau});
            gains(g ? 100 : 20, g ? 1 : 0.1);
            setpoint(c.sp);
            run(c.hours * 3600);
            snprintf(what, sizeof what, "healthy, %.0f C above the room at full output, tau %.0f s, setpoint %.0f: no fault at %.1f C",
                     c.capacity, c.tau, c.sp, h1.t);
            host_check(what, heaterFaults == 0 && h1.t > 36);
        }
    // The water again, once warm, with a cold load.
    fresh({43, 12 * 3600.0});
    gains(100, 1);
    setpoint(55);
    run(40 * 3600);
    h1.t = 22;
    run(24 * 3600);
    host_check("a cold load on 8 L of water is no fault", heaterFaults == 0 && h1.t > 50);
    // Default gains hold it far below its setpoint.
    fresh({600, 300});
    gains(1, 0);
    setpoint(200);
    run(2 * 86400);
    host_check("a heater that holds 110 C below its setpoint is healthy", heaterFaults == 0 && fabs(h1.t - 89) < 3);
    // Lower, then a cold load to below where it started, then off and on again.
    setpoint(100);
    run(86400);
    host_check("a lowered setpoint is no fault", heaterFaults == 0);
    gains(20, 0.1);
    setpoint(150);
    run(7200);
    h1.t = 10;
    run(7200);
    host_check("a cold load is no fault", heaterFaults == 0 && fabs(h1.t - 150) < 3);
    setpoint(0);
    run(60);
    setpoint(150);
    run(7200);
    host_check("nor is switching it off and on", heaterFaults == 0);
    // One bad reading does not start the time again.
    {
        Heater a{600, 300};
        a.detached = true;
        fresh(a);
        gains(10, 0);
        setpoint(200);
        double t = 0;
        while (!heaterFaults && t < 3600)
        {
            t += run(30);
            host_tc1_celsius = NAN;
            host_now += THERMO_UPDATE_TIME_MS;
            loop();
        }
        host_check("an open reading every 30 s does not put the fault off", heaterFaults == RLHT_FAULT_H1_NO_RISE && within(t, 450, 560));
    }

    // A probe that was in ice water, or a room that gets warmer, does not make a
    // heater that never warmed look warm.
    {
        Heater a{600, 300};
        a.detached = true;
        fresh(a);
        for (int i = 0; i < 4; i++)
        {
            host_tc1_celsius = 1;
            host_now += THERMO_UPDATE_TIME_MS;
            loop();
        }
        run(3 * 3600);
        gains(10, 0);
        setpoint(200);
        run(3600);
        host_check("off again for 3 h, a probe that was in ice water is checked", heaterFaults == RLHT_FAULT_H1_NO_RISE);
    }

    // ---- The time is set per heater, and 0 is no check.
    {
        Heater a{600, 300};
        a.detached = true;
        host_check("R1HEATUP=2 is taken", serial("R1HEATUP=2").find("R1 heat-up: 2 h") != std::string::npos && heatupHours1 == 2 && heatupHours2 == RLHT_HEATUP2_H);
        fresh(a);
        gains(20, 0);
        setpoint(80);
        s = run(86400);
        host_check("2 h fault six times as soon as 12 h", heaterFaults == RLHT_FAULT_H1_NO_RISE && within(s, 235, 265));
        serial("R1HEATUP=1");
        fresh(a);
        setpoint(400);
        s = run(86400);
        host_check("but never before RLHT_NO_RISE_MS", heaterFaults == RLHT_FAULT_H1_NO_RISE && within(s, 119, 125));
        host_check("R1HEATUP=0 is taken", serial("R1HEATUP=0").find("no-rise check off") != std::string::npos);
        fresh(a);
        setpoint(80);
        run(86400);
        host_check("0 switches the check off", heaterFaults == 0);
        for (const char *bad : {"R1HEATUP=251", "R1HEATUP=-1", "R1HEATUP=2.5", "R1HEATUP=", "R3HEATUP=2"})
            host_check(bad, serial(bad).find("heat-up:") == std::string::npos && heatupHours1 == 0);
        host_check("R2HEATUP=3 is taken", serial("R2HEATUP=3").find("R2 heat-up: 3 h") != std::string::npos && heatupHours2 == 3 && heatupHours1 == 0);
        heatupHours1 = RLHT_HEATUP1_H;
        heatupHours2 = RLHT_HEATUP2_H;
    }

    // ---- Warming while off again, with a last setpoint.
    // After work at 100 C it has to pass 100 C.
    fresh({400, 1000});
    gains(20, 0.1);
    setpoint(100);
    run(3 * 3600);
    setpoint(0);
    run(600);
    h1.welded = true;
    run(86400);
    host_check("after work it latches above the last setpoint", heaterFaults == RLHT_FAULT_H1_OVERTEMP && within(h1.t, 100, 125));
    // Not: heat still on its way, or a heater that is off and cools.
    for (double tau : {60.0, 600.0, 7200.0})
    {
        fresh({600, tau});
        gains(100, 1);
        setpoint(400);
        run(tau / 3);
        setpoint(0);
        run(7200);
        host_check("a heater switched off on its way up is no fault", heaterFaults == 0);
    }
#if (RLHT_RELAY_COUNT >= 2)
    // Heat from the other heater, in a block that both share.
    fresh({600, 600}, {600, 600});
    gains(20, 0.1);
    setpoint(30, 200); // the last setpoint of heater 1 is 30 C
    run(1);
    setpoint(0, 200);
    for (int i = 0; i < 6000 && !heaterFaults; i++)
    {
        run(0.3);
        h1.t += (h2.t - 10 - h1.t) * 0.01;
    }
    host_check("a heater that the other one warms is no fault", heaterFaults == 0 && h1.t > 120);
    // With both on one thermocouple there is nothing to compare.
    fresh({400, 1000});
    slice.relayHeater2.thermocoupleSelect = 1;
    setpoint(30, 30); // starts the time off again
    run(1);
    setpoint(0);
    h1.welded = true;
    run(3600);
    host_check("a welded relay is found with both heaters on TC1", heaterFaults != 0 && h1.t < 200);
    slice.relayHeater2.thermocoupleSelect = 2;
    // Heater 2 has the same checks.
    {
        Heater b{600, 300};
        b.detached = true;
        fresh({100, 600}, b);
        gains(10, 0);
        setpoint(0, 200);
        run(3600);
        host_check("heater 2 latches H2_NO_RISE", heaterFaults == RLHT_FAULT_H2_NO_RISE);
        fresh({100, 600}, {400, 1000});
        h2.welded = true;
        run(3600);
        host_check("a welded relay 2 latches H2_OVERTEMP", heaterFaults == RLHT_FAULT_H2_OVERTEMP);
    }
#endif

    // ---- Over-temperature on a thermocouple that no heater uses.
    fresh({100, 600});
    slice.relayHeater2.thermocoupleSelect = 1;
    h2.t = h2.sensor = 800;
    run(5);
    host_check("a hot TC2 that no heater uses latches a fault",
               heaterFaults == (RLHT_RELAY_COUNT < 2 ? RLHT_FAULT_H1_OVERTEMP : RLHT_FAULT_H2_OVERTEMP));
    fresh({100, 600});
    h1.t = h1.sensor = 800;
    run(5);
    heaterFaults = 0; // it was off, so it warmed while off too
    run(5);
    host_check("a hot TC1 that both use latches both", heaterFaults == (RLHT_RELAY_COUNT < 2 ? RLHT_FAULT_H1_OVERTEMP : RLHT_FAULT_H1_OVERTEMP | RLHT_FAULT_H2_OVERTEMP));
    slice.relayHeater2.thermocoupleSelect = 2;
    return host_finish();
}
