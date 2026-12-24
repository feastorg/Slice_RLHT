// A thermocouple that is not on its heater: the no-rise check at any output, with
// noise, and for heaters that are slow, weak or meet a cold load. Also a heater that
// warms while it is off, and a hot thermocouple that no heater uses.
#include "host.h"
#include "globals.h"
#include "config.h"
#include <bread/rlht_ops.h>
#include <cmath>
#include <random>
#include <string>

void setup();
void loop();

// A heater: how far full output takes it above 22 C, its time constant and that of
// its element. A probe that is off reads the room, or `air` of the heater's excess.
struct Heater
{
    double capacity, tau, element = 0;
    double t = 22, sensor = 22, heat = 0, air = 0;
    bool detached = false, welded = false;
};
static Heater h1{600, 300}, h2{600, 300};
static double noise = 0, spike = 0; // C rms, and C on one reading every 2 min
static std::mt19937 rng(1);
static std::normal_distribution<double> gauss;
static long readings = 0;

static void step(Heater &h, double share, float &reads)
{
    if (h.welded)
        share = 1;
    h.heat = h.element > 0 ? h.heat + 0.3 * (share - h.heat) / h.element : share;
    h.t += 0.3 * (h.heat * h.capacity - (h.t - 22)) / h.tau;
    h.sensor += 0.3 * ((h.detached ? 22 + h.air * (h.t - 22) : h.t) - h.sensor) / 5;
    const double r = h.sensor + noise * gauss(rng) + (readings % 400 == 0 ? spike : 0);
    reads = (float)(floor((r < 0.25 ? 0.25 : r) * 4) / 4);
}
static void tick()
{
    readings++;
    host_now += THERMO_UPDATE_TIME_MS;
    loop();
}
// Runs until a fault or for this many seconds, and returns the seconds.
static double run(double seconds)
{
    double s = 0;
    for (; s < seconds && !heaterFaults; s += 0.3)
    {
        step(h1, slice.relayHeater1.relayOnTime / slice.relayHeater1.relayPeriod, host_tc1_celsius);
        step(h2, RLHT_RELAY_COUNT < 2 ? 0 : slice.relayHeater2.relayOnTime / slice.relayHeater2.relayPeriod, host_tc2_celsius);
        tick();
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
static bool printed(const char *s) { return Serial.out.find(s) != std::string::npos; }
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
// Both heaters off and as given, for 3 h in the room, so that nothing is left of
// the last case but the last setpoint.
static void fresh(Heater a, Heater b = {100, 600})
{
    heaterFaults = 0;
    setpoint(0);
    noise = spike = 0;
    a.detached = b.detached = false;
    h1 = a;
    h2 = b;
    const bool w1 = h1.welded, w2 = h2.welded;
    h1.welded = h2.welded = false;
    run(3 * 3600);
    h1.welded = w1;
    h2.welded = w2;
    Serial.out.clear();
}
static bool within(double s, double from, double to) { return s >= from && s <= to; }
static void check(const char *what, double seconds, bool ok)
{
    char line[200];
    snprintf(line, sizeof line, "%s (%.1f min, fault %02X, heater at %.0f C)", what, seconds / 60, heaterFaults, h1.t);
    host_check(line, ok);
}

int main()
{
    setup();
    loop();
    double s;
    const uint8_t noRise = RLHT_FAULT_H1_NO_RISE;
    host_check("no heat-up time is set", heatupHours1 == RLHT_HEATUP_UNSET && heatupHours2 == RLHT_HEATUP_UNSET);

    // ---- Off from the start, with noise and without: 2 min at full output, and
    // below 90 % a rise of 2 C has its share of 12 h, by the way to the setpoint.
    struct { double sp, kp, minutes; } off[] = {{400, 10, 2}, {200, 10, 2}, {80, 20, 2}, {40, 100, 2}, {500, 1, 6.3}, {200, 1, 45.5}, {200, 4, 11.4}};
    struct { double noise, spike; } noises[] = {{0, 0}, {0.5, 0}, {1, 0}, {0, 3}};
    for (const auto &n : noises)
        for (const auto &c : off)
        {
            fresh({600, 300});
            h1.detached = true;
            noise = n.noise;
            spike = n.spike;
            gains(c.kp, 0);
            setpoint(c.sp);
            s = run(86400);
            char what[120];
            snprintf(what, sizeof what, "probe off, setpoint %.0f, Kp %.0f, noise %.1f, spikes %.0f", c.sp, c.kp, n.noise, n.spike);
            check(what, s, heaterFaults == noRise && within(s / 60, c.minutes * 0.9, c.minutes * 1.12));
        }
    host_check("the fault says what to set", printed("ERR: R1 does not warm: probe off? If slow, set HEATUP"));
    fresh({600, 300});
    h1.detached = true;
    gains(1, 0);
    setpoint(100); // under 10 % output: 60 C above the room at most
    s = run(86400);
    check("below RLHT_DRIVEN_PCT nothing latches", s, heaterFaults == 0 && h1.t < 22 + 61);

    // ---- One that comes off in use: into the room, into air that the heater
    // warms, and from a vessel that was filled cold.
    fresh({600, 300});
    gains(10, 0.5);
    setpoint(100);
    s = run(3600);
    check("a heater at its setpoint is healthy", s, heaterFaults == 0 && fabs(h1.t - 100) < 3);
    h1.detached = true;
    s = run(3600);
    check("a probe that comes off", s, heaterFaults == noRise && within(s, 120, 180));
    for (int hours : {(int)RLHT_HEATUP_UNSET, 12, 1})
    {
        heatupHours1 = 12;
        fresh({400, 1500});
        gains(100, 1);
        setpoint(100);
        run(3 * 3600);
        h1.detached = true;
        // Up to 82 C, or 34 C: over 10 C above the room. With hours set the first
        // one passes for warm (README).
        h1.air = hours == RLHT_HEATUP_UNSET ? 0.15 : 0.03;
        heatupHours1 = (uint8_t)hours;
        s = run(6 * 3600);
        check("a probe that hangs in warm air", s, heaterFaults == noRise && s < (hours == 12 ? 4 * 3600 : hours == 1 ? 1200 : 7200));
        heatupHours1 = 12;
        fresh({600, 300});
        for (int i = 0; i < 200; i++)
        {
            h1.t = h1.sensor = 5;
            run(0.3);
        }
        setpoint(37);
        run(3600);
        h1.detached = true;
        heatupHours1 = (uint8_t)hours;
        s = run(6 * 3600);
        check("filled at 5 C and held at 37 C, then in a room of 22 C", s,
              heaterFaults == noRise && s < (hours == 12 ? 7200 : hours == 1 ? 900 : 180));
    }
    // In warm air from the start, with hours set.
    heatupHours1 = 12;
    fresh({400, 1500});
    h1.detached = true;
    h1.air = 0.09; // up to 58 C, not quite halfway
    gains(100, 1);
    setpoint(100);
    s = run(8 * 3600);
    check("a probe in warm air from the start", s, heaterFaults == noRise);
    heatupHours1 = RLHT_HEATUP_UNSET;
    // Where single readings find it and the average does not, as when the first one
    // of the time was high, that still counts.
    fresh({600, 300});
    gains(100, 0);
    setpoint(200);
    host_tc1_celsius = 27;
    tick();
    tick(); // the output is on from the first reading, the time from this one
    for (s = 0; s < 600 && !heaterFaults; s += 0.3)
    {
        host_tc1_celsius = (float)(22 + s / 50);
        tick();
    }
    check("a first reading that was 5 C high", s, heaterFaults == noRise && within(s, 118, 122));
    fresh({600, 300});
    gains(4, 0);
    setpoint(170); // 59 % output at 22 C
    run(3600);
    h1.detached = true;
    s = run(3600);
    check("at 59 % output it gets the longer time", s, heaterFaults == noRise && s > 900);

    // ---- Healthy heaters (#88), with their time set: 34 W on 8 L of water, 0.06
    // C/min, and heaters that cannot reach a setpoint of 300 C.
    heatupHours1 = 12;
    struct { double capacity, tau, sp, hours; } slow[] = {
        {43, 12 * 3600.0, 37, 30}, {43, 12 * 3600.0, 55, 60}, {248, 3600, 300, 12}, {263, 3600, 300, 12},
        {278, 3600, 300, 12}, {308, 3600, 300, 12}, {600, 30, 300, 6}};
    for (const auto &c : slow)
        for (int g = 0; g < 2; g++)
        {
            fresh({c.capacity, c.tau});
            noise = 0.25;
            gains(g ? 100 : 20, g ? 1 : 0.1);
            setpoint(c.sp);
            s = run(c.hours * 3600);
            check("healthy", s, heaterFaults == 0 && h1.t > 36);
            h1.t = 22; // a cold load, once warm
            s = run(c.hours * 3600);
            check("and after a cold load", s, heaterFaults == 0 && h1.t > 36);
        }
    // A weak heater, at its hottest, then with a lower setpoint that it does not
    // reach either.
    fresh({100, 300});
    gains(10, 0);
    setpoint(200);
    run(3600);
    setpoint(120);
    s = run(86400);
    check("a weak heater after a lowered setpoint", s, heaterFaults == 0 && fabs(h1.t - 71) < 3);
    // Without a time the slowest one is stopped, as it always was.
    heatupHours1 = RLHT_HEATUP_UNSET;
    fresh({43, 12 * 3600.0});
    gains(100, 1);
    setpoint(37);
    s = run(3600);
    check("a slow heater without its time", s, heaterFaults == noRise && within(s, 119, 125));
    // Default gains hold it far below its setpoint, before and after a lower one.
    fresh({600, 300});
    gains(1, 0);
    setpoint(200);
    s = run(2 * 86400);
    check("a heater that holds 110 C below its setpoint is healthy", s, heaterFaults == 0 && fabs(h1.t - 89) < 3);
    gains(3, 0);
    setpoint(150);
    run(86400);
    setpoint(100);
    s = run(2 * 86400);
    check("a lowered setpoint is no fault", s, heaterFaults == 0);
    setpoint(0);
    run(60);
    setpoint(150);
    s = run(86400);
    check("nor is switching it off and on", s, heaterFaults == 0);
    // An open reading does not start the time again.
    fresh({600, 300});
    h1.detached = true;
    gains(10, 0);
    setpoint(200);
    s = 0;
    while (!heaterFaults && s < 3600)
    {
        s += run(30);
        host_tc1_celsius = NAN;
        tick();
    }
    check("an open reading every 30 s does not put the fault off", s, heaterFaults == noRise && within(s, 118, 155));
    // A probe that was in ice water does not look warm for ever.
    fresh({600, 300});
    for (int i = 0; i < 100; i++)
    {
        host_tc1_celsius = 1;
        tick();
    }
    run(3 * 3600);
    h1.detached = true;
    gains(4, 0);
    setpoint(200);
    s = run(3600);
    check("off for 3 h, a probe that was in ice water", s, heaterFaults == noRise);

    // ---- The time is set per heater, and 0 is no check.
    host_check("HEATUP shows that none is set", serial("HEATUP").find("R1 heat-up: not set") != std::string::npos);
    host_check("R1HEATUP=2 is taken", serial("R1HEATUP=2").find("R1 heat-up: 2 h") != std::string::npos && heatupHours1 == 2 && heatupHours2 == RLHT_HEATUP_UNSET);
    host_check("HEATUP shows it", serial("HEATUP").find("R1 heat-up: 2 h") != std::string::npos &&
                                      printed("R2 heat-up:") == (RLHT_RELAY_COUNT >= 2));
    fresh({600, 300});
    h1.detached = true;
    gains(20, 0);
    setpoint(80);
    s = run(86400);
    check("2 h", s, heaterFaults == noRise && within(s, 235, 265));
    serial("R1HEATUP=1");
    fresh({600, 300});
    h1.detached = true;
    setpoint(400);
    s = run(86400);
    check("never before RLHT_NO_RISE_MS", s, heaterFaults == noRise && within(s, 119, 125));
    host_check("R1HEATUP=0 is taken", serial("R1HEATUP=0").find("no-rise check off") != std::string::npos);
    fresh({600, 300});
    h1.detached = true;
    setpoint(80);
    s = run(86400);
    check("0 switches the check off", s, heaterFaults == 0);
    for (const char *bad : {"R1HEATUP=251", "R1HEATUP=-1", "R1HEATUP=2.5", "R1HEATUP=", "R3HEATUP=2"})
        host_check(bad, serial(bad).find("heat-up:") == std::string::npos && heatupHours1 == 0);
    host_check("R2HEATUP=3 is taken", serial("R2HEATUP=3").find("R2 heat-up: 3 h") != std::string::npos && heatupHours2 == 3 && heatupHours1 == 0);
    heatupHours1 = heatupHours2 = 0; // from here on it is not about this check

    // ---- Warming while off: a welded relay, on an idle heater.
    fresh({400, 1000});
    setpoint(30); // the last setpoint
    run(1);
    setpoint(0);
    run(600);
    h1.welded = true;
    s = run(3600);
    check("a relay that welds on an idle heater", s, heaterFaults == RLHT_FAULT_H1_OVERTEMP && within(s, 45, 90));
    host_check("and says so", printed("ERR: R1 warms while off: relay welded?"));
    heaterFaults = 0;
    s = run(3600);
    check("after a clear it has to warm again", s, heaterFaults == RLHT_FAULT_H1_OVERTEMP && s > 60);
    // On switching off, for a small, a medium and a slow heater.
    for (double tau : {60.0, 1000.0, 10000.0})
    {
        fresh({500, tau});
        gains(20, 0.1);
        setpoint(100);
        run(3 * tau + 1800);
        h1.welded = true;
        setpoint(0);
        s = run(7200);
        check("a relay that welds on switching off", s, heaterFaults == RLHT_FAULT_H1_OVERTEMP && h1.t > 100 && s < 1200);
    }
    // Not: heat still on its way, also from a heavy element, or a heater that cools.
    for (double tau : {60.0, 600.0, 7200.0})
        for (double element : {0.0, 60.0, 300.0})
        {
            fresh({400, tau, element});
            gains(100, 1);
            setpoint(300);
            run(tau / 3 + 60);
            setpoint(0);
            s = run(7200);
            check("a heater switched off on its way up is no fault", s, heaterFaults == 0);
        }
    for (Heater h : {Heater{2500, 3000, 100}, Heater{1200, 3000, 150}}) // 20 to 60 C more after the first minute
    {
        fresh(h);
        gains(100, 1);
        setpoint(400);
        run(400);
        setpoint(30); // so that it is above the last setpoint
        run(0.3);
        setpoint(0);
        run(60);
        const double then = h1.sensor;
        double top = then;
        for (s = 0; s < 3600 && !heaterFaults; s += 0.3)
        {
            run(0.3);
            top = h1.sensor > top ? h1.sensor : top;
        }
        check("nor is a heavy element", s, heaterFaults == 0 && top - then > 20);
    }
#if (RLHT_RELAY_COUNT >= 2)
    // Heat from the other heater, in a block that both share: heater 2 before its
    // first use is in test_unused_heater.cpp.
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
    check("a heater that the other one warms is no fault", 1800, heaterFaults == 0 && h1.t > 120);
    // With both on one thermocouple there is nothing to compare.
    fresh({400, 1000});
    slice.relayHeater2.thermocoupleSelect = 1;
    setpoint(30, 30);
    run(1);
    setpoint(0);
    run(600);
    h1.welded = true;
    s = run(3600);
    check("a welded relay with both heaters on TC1", s, heaterFaults == (RLHT_FAULT_H1_OVERTEMP | RLHT_FAULT_H2_OVERTEMP));
    slice.relayHeater2.thermocoupleSelect = 2;
    // While one of them heats, both used before, their thermocouple gets warm.
    fresh({400, 1000});
    slice.relayHeater2.thermocoupleSelect = 1;
    setpoint(30, 30);
    run(1);
    setpoint(0);
    run(600);
    gains(20, 0.1);
    setpoint(200);
    s = run(3600);
    check("heater 1 warms the thermocouple of both", s, heaterFaults == 0 && h1.t > 190);
    // After that heater 2 is checked again: its last setpoint was 30 C, not 200 C.
    setpoint(0);
    run(3 * 3600);
    h1.welded = true;
    s = run(3600);
    check("and is checked again when heater 1 is off", s, heaterFaults == RLHT_FAULT_H2_OVERTEMP && h1.t < 150);
    slice.relayHeater2.thermocoupleSelect = 2;
    // Heater 2 has the same checks.
    heatupHours2 = RLHT_HEATUP_UNSET;
    fresh({100, 600}, {600, 300});
    h2.detached = true;
    gains(10, 0);
    setpoint(0, 200);
    s = run(3600);
    check("heater 2 latches H2_NO_RISE", s, heaterFaults == RLHT_FAULT_H2_NO_RISE && printed("ERR: R2 does not warm"));
    fresh({100, 600}, {400, 1000});
    setpoint(0, 30);
    run(1);
    setpoint(0);
    run(600);
    h2.welded = true;
    s = run(3600);
    check("a welded relay 2 latches H2_OVERTEMP", s, heaterFaults == RLHT_FAULT_H2_OVERTEMP && printed("ERR: R2 warms while off"));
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
    for (int i = 0; i < 5; i++) // it was off, so at first it warms while off too
    {
        heaterFaults = 0;
        run(2);
    }
    host_check("a hot TC1 that both use latches both", heaterFaults == (RLHT_RELAY_COUNT < 2 ? RLHT_FAULT_H1_OVERTEMP : RLHT_FAULT_H1_OVERTEMP | RLHT_FAULT_H2_OVERTEMP));
    return host_finish();
}
