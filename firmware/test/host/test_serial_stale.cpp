// A line begun before a hold began or ended must not run after it: it would heat,
// or clear a latch, without a new command.
#include "host.h"
#include "config_hardware.h"
#include "globals.h"
#include <bread/bread_caps.h>
#include <bread/rlht_ops.h>
#include <string>

void setup();
void loop();

static bool printed(const char *what) { return Serial.out.find(what) != std::string::npos; }
static void passes(int n)
{
    while (n--)
        loop();
}
static void serial(const std::string &s, int n = 1)
{
    Serial.out.clear();
    Serial.in += s;
    passes(n);
}
static bool stale() { return printed("ERR: STALE, send it again"); }
static void press(bool on)
{
    host_estop_level = on ? LOW : HIGH;
    passes(40); // the release takes 25 ms
}
// A watchdog trip or a heater fault, held.
static void hold(bool fault)
{
    if (!fault)
    {
        serial("WDOG=100\n");
        host_now += 200;
        passes(1);
        return;
    }
    host_tc1_celsius = RLHT_OVERTEMP_C + 5.0f;
    for (int i = 0; i < RLHT_OVERTEMP_READS; i++)
    {
        host_now += THERMO_UPDATE_TIME_MS;
        loop();
    }
    host_tc1_celsius = 25.0f;
    host_now += THERMO_UPDATE_TIME_MS;
    passes(2);
}

// An I2C clear that arrives inside a serial command, or before the nth byte is
// read.
static uint8_t clearOp;
static bool clearInParse = false;
static int clearOnRead = 0;
static void heatOverI2c(bool closed);
static bool heatAfterClear = false;
static void clearNow()
{
    host_send(RLHT_TYPE_ID, clearOp, nullptr, 0);
    if (heatAfterClear)
        heatOverI2c(true);
    heatAfterClear = false;
}
extern "C" bool __real__ZN3bsc10parseFloatEPKcffPf(const char *s, float lo, float hi, float *out);
extern "C" bool __wrap__ZN3bsc10parseFloatEPKcffPf(const char *s, float lo, float hi, float *out)
{
    if (clearInParse)
    {
        clearInParse = false;
        clearNow();
    }
    return __real__ZN3bsc10parseFloatEPKcffPf(s, lo, hi, out);
}
// Or once the line has been read and the holds looked at, before it is acted on.
static bool clearInStamp = false;
extern "C" void __real__Z13livenessStampv();
extern "C" void __wrap__Z13livenessStampv()
{
    if (clearInStamp)
    {
        clearInStamp = false;
        clearNow();
    }
    __real__Z13livenessStampv();
}
static void beforeRead()
{
    if (clearOnRead && --clearOnRead == 0)
        clearNow();
}
static double on1() { return slice.relayHeater1.relayOnTime; }
// Heats both heaters over I2C: 200 C in closed loop, or half the period.
static void heatOverI2c(bool closed)
{
    const uint8_t mode = closed ? RLHT_MODE_CLOSED_LOOP : RLHT_MODE_OPEN_LOOP;
    const uint8_t sp[4] = {0xD0, 0x07, 0xD0, 0x07}, duty[2] = {50, 50};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_MODE, &mode, 1);
    if (closed)
        host_send(RLHT_TYPE_ID, RLHT_OP_SET_SETPOINTS, sp, 4);
    else
        host_send(RLHT_TYPE_ID, RLHT_OP_SET_OPEN_DUTY, duty, 2);
}
// What heater 1 or 2 is told to do: its setpoint, or its on-time.
static double told(int heater)
{
    const RelayHeater &h = heater == 1 ? slice.relayHeater1 : slice.relayHeater2;
    return slice.mode == CLOSED_LOOP ? h.setpointTemperature : h.relayOnTime;
}
// Begins a hold, and ends it over I2C or by the release. 0 e-stop, 1 trip, 2 fault.
// The watchdog is set over I2C, as a serial line may be in hand.
static void watchdog(uint16_t ms)
{
    const uint8_t p[2] = {(uint8_t)ms, (uint8_t)(ms >> 8)};
    host_send(RLHT_TYPE_ID, BREAD_OP_SET_WATCHDOG, p, 2);
}
static void begin(int which)
{
    if (which == 0)
        press(true);
    else if (which == 2)
        hold(true);
    else
    {
        watchdog(100);
        host_now += 200;
        passes(1);
        watchdog(0); // stays tripped
    }
    host_check("the hold is on", estopInput.asserted() || commandWatchdog.tripped() || heaterFaults != 0);
}
static void end(int which)
{
    clearOp = which == 2 ? BREAD_OP_CLEAR_FAULTS : BREAD_OP_CLEAR_WATCHDOG_TRIP;
    if (which)
        clearNow();
    else
        press(false);
}
// In pieces, so that a long one does not fill the receive buffer.
static void type(const std::string &s)
{
    for (size_t i = 0; i < s.size(); i += 20)
        serial(s.substr(i, 20));
}
// Splits `line` at `at`, a hold behind or before its first half, heating over I2C
// once the hold is over, and then the rest.
static void across(int which, const std::string &line, size_t at, bool before, bool closed)
{
    if (before)
        type(line.substr(0, at));
    begin(which);
    if (!before)
        type(line.substr(0, at));
    end(which);
    heatOverI2c(closed);
    host_check("I2C heats once the hold is over", told(1) > 0 && told(2) > 0);
    type(line.substr(at) + "\n");
    host_now += 20;
    passes(1); // a mode counts from the next pass
}

// Off always counts, however old the line is. Nothing else in one does.
static void offCounts()
{
    struct { const char *line; bool closed, off1, off2; } offs[] = {
        {"R1TEMP=0", true, true, false}, {"R2TEMP=0", true, false, true}, {"R1TIME=0", false, true, false},
        {"R2TIME=0", false, false, true}, {"MODE=CLOSED_LOOP", false, true, true}, {"mode=0", false, true, true},
        {"r1temp=0.0", true, true, false}, {"R1TEMP=30R1TEMP=0", true, true, false}, {"R1TER2TEMP=0", true, false, true},
        {"7777777777777777777777777777777777777777777777777777777777777777777777R1TEMP=0", true, true, false},
        {"OFF", true, true, true}, {"OFF", false, true, true}, {"off", false, true, true}, {"R1TEMP=300OFF", true, true, true},
        {"R2TIOFF", false, true, true}, {"7777777777777777777777777777777777777777777777777777777777777777777777OFF", false, true, true}};
    for (int which = 0; which < 3; which++)
        for (const auto &o : offs)
            for (size_t at : {(size_t)1, strlen(o.line) - 1, strlen(o.line)})
                for (bool before : {true, false})
                {
                    serial("WDOG=0\n");
                    across(which, o.line, at, before, o.closed);
                    host_check(o.line, (told(1) == 0) == o.off1 && (told(2) == 0) == o.off2 && !stale());
                }
    // What sets anything else is refused, and changes nothing.
    for (int which = 0; which < 3; which++)
        for (const char *line : {"R1TEMP=1", "R1TEMP=300", "R2TEMP=0.01", "R1TEMP=0R1TEMP=300", "R1TEMP=0x", "MODE=OPEN_LOOP", "MODE=1",
                                 "R1TIME=0", "R1KP=0", "WDOG=0", "R1PERIOD=500", "R1TC=2", "MODE=CLOSED_LOOPS", "HEATUP", "OFFS", "OFF 1", "OFF=0",
                                 "OFFR1TEMP=300", "R1TEMP=OF", "R3TEMP=0"})
        {
            serial("WDOG=0\nR1KP=1\n", 2);
            across(which, line, 3, true, true);
            const bool wrongMode = !strcmp(line, "R1TIME=0"); // an off, of the other mode
            host_check(line, told(1) == 200 && told(2) == 200 && slice.mode == CLOSED_LOOP && slice.relayHeater1.Kp == 1 &&
                                 (wrongMode ? printed("R1 time only in OPEN_LOOP") : stale()));
        }
    // MODE=CLOSED_LOOP turns nothing on: not from open loop, whose setpoints are
    // 0, nor from closed loop, where it changes nothing. R1TEMP= behind it is as
    // old, and does not count.
    for (bool closed : {false, true})
        for (int which = 0; which < 3; which++)
        {
            serial("WDOG=0\nR1TEMP=250\nR2TEMP=250\n", 3);
            serial("MODE=CLOSED_LOOP\nR1TEMP=300"); // one line taken, one in hand
            across(which, "MODE=CLOSED_LOOP", 6, false, closed);
            host_check("MODE=CLOSED_LOOP sets no target",
                       slice.mode == CLOSED_LOOP && told(1) == (closed ? 200 : 0) && told(2) == (closed ? 200 : 0));
            host_now += 2 * THERMO_UPDATE_TIME_MS;
            passes(3);
            bool on = on1() != 0 || host_pin_level[RELAY1] == HIGH;
#ifdef RELAY2 // gen1 has no relay for heater 2
            on = on || slice.relayHeater2.relayOnTime != 0 || host_pin_level[RELAY2] == HIGH;
#endif
            host_check("nor does it heat", closed || !on);
        }
    // Whole lines that waited in the receive buffer: the offs count, one a pass.
    serial("MODE=0\n");
    press(true);
    host_estop_level = HIGH;
    passes(1);
    while (estopInput.asserted())
    {
        Serial.in = "R1TEMP=300\nR2TEMP=0\nR1TEMP=9"; // unread when the pass begins that sees the release
        loop();
        if (estopInput.asserted())
            Serial.in.clear(); // the first line was read, and nothing is in hand
    }
    heatOverI2c(true);
    passes(2);
    host_check("a whole old off counts, the lines around it do not", told(1) == 200 && told(2) == 0);
    serial("\n");
    host_check("nor the half behind it", told(1) == 200 && stale());
    // An I2C clear and an I2C setpoint just before the line end is read, after the
    // pass looked at the holds.
    hold(false);
    clearOp = BREAD_OP_CLEAR_WATCHDOG_TRIP;
    heatAfterClear = true;
    clearOnRead = 9;
    serial("R1TEMP=0\n");
    host_check("an off counts when the hold ends under it", !heatAfterClear && told(1) == 0 && told(2) == 200 && !stale());
    // The same after the line end is read: an off counts, and the next line, a
    // setpoint, does not.
    for (const char *line : {"R1TEMP=0\n", "R1TEMP=300\n"})
    {
        hold(false);
        heatAfterClear = clearInStamp = true;
        serial(line);
        host_check("the clear landed inside the line", !clearInStamp && !commandWatchdog.tripped());
        const bool off = strcmp(line, "R1TEMP=0\n") == 0;
        host_check(line, told(1) == (off ? 0 : 200) && told(2) == 200 && stale() == !off);
    }
    // OFF keeps the mode, and so does an old one.
    for (bool closed : {true, false})
    {
        serial("WDOG=0\n");
        across(0, "OFF", 2, true, closed);
        host_check("an old OFF keeps the mode", slice.mode == (closed ? CLOSED_LOOP : OPEN_LOOP) && printed("Both heaters off"));
    }
    // Begun before a hold and ended in it, what could heat says why it does not.
    for (int which = 0; which < 3; which++)
        for (const char *line : {"R1TEMP=30", "R2TIME=30", "MODE=OPEN_LOOP", "OFF"})
        {
            serial("WDOG=0\n");
            serial(std::string(line, 2));
            begin(which);
            serial(std::string(line + 2) + "\n");
            host_check("the reason, not STALE", printed("Ignored: ") && !stale());
            end(which);
        }
    // Such a line shows nobody who watches the heaters: it does not feed the watchdog.
    for (bool all : {false, true})
    {
        serial("WDOG=0\nMODE=0\n", 2);
        serial(all ? "OF" : "R1TEMP=");
        press(true);
        press(false);
        serial("");
        heatOverI2c(true);
        watchdog(1000);
        host_now += 600;
        serial(all ? "F\n" : "0\n");
        host_check("the old off counts", told(1) == 0 && told(2) == (all ? 0 : 200) && !commandWatchdog.tripped());
        host_now += 600;
        passes(1);
        host_check("and does not feed the command watchdog", commandWatchdog.tripped());
        if (!all)
            serial("WDCLEAR\n");
    }
    // An off ends no hold, and during one it says why it does nothing.
    serial("R1TEMP=0\n");
    host_check("an off clears no trip", commandWatchdog.tripped() && printed("Ignored: watchdog tripped"));
    serial("WDCLEAR\nWDOG=0\n", 2);
}

int main()
{
    // Without a stop, what arrives in the boot second counts.
    Serial.in = "MODE=1\nR1TIME=9";
    Serial.onRead = beforeRead;
    setup();
    passes(3);
    host_check("without a stop, input from the boot second counts", slice.mode == OPEN_LOOP);
    serial("0\n");
    host_check("a whole line heats", on1() == 90);

    // The e-stop.
    struct { const char *before, *during, *after; } split[] = {
        {"R1TIME=9", "", "00\n"}, {"", "R1TIME=9", "00\n"}, {"R1TIME=900", "", "\n"}};
    for (const auto &l : split)
    {
        serial("R1TIME=500\n");
        host_check("open loop heats", on1() == 500);
        serial(l.before);
        press(true);
        serial(l.during);
        press(false);
        serial(l.after);
        host_check("a line begun before the release is refused", stale() && on1() == 0);
        serial("R1TIME=900\n");
        host_check("a new one is taken", on1() == 900);
    }
    host_estop_level = LOW;
    passes(1);
    host_estop_level = HIGH;
    passes(1);
    while (estopInput.asserted())
    {
        Serial.in = "R1TIME=700\nR1TIME=8"; // unread when the pass begins that sees the release
        loop();
        if (estopInput.asserted())
            passes(1);
    }
    passes(1);
    serial("00\n", 3);
    host_check("nor do bytes that waited in the receive buffer", on1() == 0);

    // A watchdog trip: a WDCLEAR begun before it does not clear it, nor does a
    // line begun during it run once I2C has cleared it.
    serial("WDOG=100\n");
    serial("WDCL");
    host_now += 200;
    passes(1);
    host_check("the watchdog trips", commandWatchdog.tripped());
    serial("EAR\n");
    host_check("a WDCLEAR begun before the trip is refused", stale() && commandWatchdog.tripped());
    serial("R1TIME=9");
    host_send(RLHT_TYPE_ID, BREAD_OP_CLEAR_WATCHDOG_TRIP, nullptr, 0);
    serial("00\n");
    host_check("a line begun during the trip is refused after it", !commandWatchdog.tripped() && stale() && on1() == 0);
    serial("WDOG=0\n");

    // A heater fault, and lines sent together with the serial clear.
    serial("FAULTCL");
    host_tc1_celsius = RLHT_OVERTEMP_C + 5.0f;
    for (int i = 0; i < RLHT_OVERTEMP_READS; i++)
    {
        host_now += THERMO_UPDATE_TIME_MS;
        loop();
    }
    host_tc1_celsius = 25.0f;
    host_now += THERMO_UPDATE_TIME_MS;
    passes(2);
    host_check("the fault latches", heaterFaults != 0);
    serial("EAR\n");
    host_check("a FAULTCLEAR begun before the fault is refused", stale() && heaterFaults != 0);
    serial("FAULTCLEAR\nR1TIME=600\n", 2);
    host_check("a clear and the next line in one go are both taken", heaterFaults == 0 && !stale() && on1() == 600);

    // An I2C clear can land while a line is being handled: here from inside its
    // parse (bsc::parseFloat is wrapped). Lines that came during the hold do not
    // count then either, and nor does the line itself.
    serial("MODE=1\n");
    for (int fault = 0; fault < 2; fault++)
        for (int own = 0; own < 3; own++)
        {
            hold(fault);
            clearOp = fault ? BREAD_OP_CLEAR_FAULTS : BREAD_OP_CLEAR_WATCHDOG_TRIP;
            if (own == 2)
            {
                // Right before the line end is read, after the pass looked at the
                // holds.
                Serial.in = "R1TIME=900\n";
                clearOnRead = 11;
                passes(3);
            }
            else
            {
                clearInParse = true;
                serial(own ? "R2KP=1\nR1TIME=900\nR1TIME=800\n" : "R1KP=1\nR1TIME=900\n", 4);
            }
            host_check("the I2C clear landed", !commandWatchdog.tripped() && heaterFaults == 0 && !clearInParse && !clearOnRead);
            host_check("a line from during the hold does not heat after it", on1() == 0 && stale());
            serial("R1TIME=700\n");
            host_check("a new one does", on1() == 700);
            serial("R1TIME=0\n");
            serial("WDOG=0\n");
        }

    // The settings that need no clear are refused too when their line is older than
    // the stop: WDOG= before it and 0 during it would switch the watchdog off.
    serial("WDOG=5000\n");
    const uint16_t period = slice.relayHeater1.relayPeriod;
    for (const char *const *half : (const char *const[][2]){{"WDOG=", "0\n"}, {"R1PERIOD=5", "00\n"}, {"R1KP=", "9\n"}})
    {
        serial(half[0]);
        press(true);
        serial(half[1]);
        host_check("a setting begun before a stop is refused during it", stale());
        serial("WDOG=4000\n");
        host_check("a whole one is taken during it", commandWatchdog.timeoutMs() == 4000);
        press(false);
        serial("WDOG=5000\n");
        passes(1);
    }
    host_check("nothing changed", slice.relayHeater1.relayPeriod == period && slice.relayHeater1.Kp == 1);
    serial("WDOG=0\n");

    // No hold keeps an old target: a clear brings none back, and a command for
    // heater 1 does not restart heater 2.
    serial("MODE=0\n");
    for (int hold = 0; hold < 3; hold++) // e-stop, watchdog trip, fault of heater 1
    {
        serial("R1TEMP=80\nR2TEMP=80\n", 2);
        host_check("both setpoints are taken",
                   slice.relayHeater1.setpointTemperature == 80 && slice.relayHeater2.setpointTemperature == 80);
        if (hold == 0)
        {
            press(true);
            press(false);
        }
        else if (hold == 1)
        {
            serial("WDOG=100\n");
            host_now += 200;
            passes(1);
            host_check("the watchdog trips again", commandWatchdog.tripped());
            serial("WDCLEAR\nWDOG=0\n", 2);
        }
        else
        {
            host_tc1_celsius = NAN;
            for (int i = 0; i < RLHT_SENSOR_FAULT_READS; i++)
            {
                host_now += THERMO_UPDATE_TIME_MS;
                loop();
            }
            host_tc1_celsius = 25.0f;
            host_check("heater 1 faults", heaterFaults != 0);
            serial("FAULTCLEAR\n");
        }
        host_check("the clear or release brings no target back",
                   slice.relayHeater1.setpointTemperature == 0 && slice.relayHeater2.setpointTemperature == 0);
        serial("R1TEMP=40\n");
        host_now += 2 * THERMO_UPDATE_TIME_MS;
        passes(400);
        host_check("a command for heater 1 leaves heater 2 off",
                   slice.relayHeater1.setpointTemperature == 40 && slice.relayHeater2.setpointTemperature == 0 &&
                       slice.relayHeater2.relayOnTime == 0 && host_pin_level[7] != HIGH);
        serial("R1TEMP=0\n");
    }
    serial("MODE=1\n");

    // I2C frames come whole: one after the release counts.
    press(true);
    const uint8_t duty[2] = {50, 0};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_OPEN_DUTY, duty, 2);
    press(false);
    host_check("an I2C duty sent during a stop does nothing after it", on1() == 0);
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_OPEN_DUTY, duty, 2);
    host_check("one sent after it heats", on1() == 500);

    offCounts();
    serial("MODE=1\nR1TIME=500\n", 2);
    serial(std::string("R1TIME=100\0\n", 12));
    host_check("a zero byte does not end a line early", printed("ERR: line too long") && on1() == 500);
    return host_finish();
}
