// A line begun before a hold began or ended must not run after it: it would heat,
// or clear a latch, without a new command.
#include "host.h"
#include "globals.h"
#include <bread/bread_caps.h>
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
static void clearNow() { host_send(RLHT_TYPE_ID, clearOp, nullptr, 0); }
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
static void beforeRead()
{
    if (clearOnRead && --clearOnRead == 0)
        clearNow();
}
static double on1() { return slice.relayHeater1.relayOnTime; }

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

    serial(std::string("R1TIME=100\0\n", 12));
    host_check("a zero byte does not end a line early", printed("ERR: line too long") && on1() == 500);
    return host_finish();
}
