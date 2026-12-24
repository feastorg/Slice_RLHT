// OFF turns both heaters off at once, in either mode, and does nothing else.
// test_serial_stale has the old lines, test_serial_cut the cut and too long ones.
#include "host.h"
#include "config_hardware.h"
#include "globals.h"
#include <bread/bread_caps.h>
#include <bread/rlht_ops.h>
#include <string>

void setup();
void loop();

static bool said(const char *s) { return Serial.out.find(s) != std::string::npos; }
static void passes(int n)
{
    while (n--)
        loop();
}
static void type(const std::string &s, int n = 1)
{
    Serial.out.clear();
    Serial.in += s;
    passes(n);
}
static bool driven()
{
    bool on = host_pin_level[RELAY1] == HIGH;
#ifdef RELAY2
    on = on || host_pin_level[RELAY2] == HIGH;
#endif
    return on;
}
static bool allDriven()
{
    bool on = host_pin_level[RELAY1] == HIGH;
#ifdef RELAY2
    on = on && host_pin_level[RELAY2] == HIGH;
#endif
    return on;
}
static bool zero()
{
    return slice.relayHeater1.setpointTemperature == 0 && slice.relayHeater2.setpointTemperature == 0 &&
           slice.relayHeater1.relayOnTime == 0 && slice.relayHeater2.relayOnTime == 0;
}
// Until both relays are on, from serial or from I2C.
static void heat(bool closed, bool i2c)
{
    if (i2c)
    {
        const uint8_t mode = closed ? RLHT_MODE_CLOSED_LOOP : RLHT_MODE_OPEN_LOOP;
        const uint8_t sp[4] = {0xD0, 0x07, 0xD0, 0x07}, duty[2] = {80, 80};
        host_send(RLHT_TYPE_ID, RLHT_OP_SET_MODE, &mode, 1);
        if (closed)
            host_send(RLHT_TYPE_ID, RLHT_OP_SET_SETPOINTS, sp, 4);
        else
            host_send(RLHT_TYPE_ID, RLHT_OP_SET_OPEN_DUTY, duty, 2);
    }
    else
        type(closed ? "MODE=0\nR1TEMP=200\nR2TEMP=200\n" : "MODE=1\nR1TIME=800\nR2TIME=800\n", 3);
    for (int i = 0; i < 3000 && !allDriven(); i++)
    {
        host_now += 10;
        loop();
    }
    host_check("both relays are on", allDriven() && !zero());
}
// Never on again by itself.
static bool staysOff()
{
    for (int i = 0; i < 1000; i++)
    {
        host_now += 10;
        loop();
        if (driven() || !zero())
            return false;
    }
    return true;
}
static void watchdog(uint16_t ms, uint8_t flags = 0)
{
    const uint8_t p[3] = {(uint8_t)ms, (uint8_t)(ms >> 8), flags};
    host_send(RLHT_TYPE_ID, BREAD_OP_SET_WATCHDOG, p, 3);
}
static bool held() { return estopInput.asserted() || commandWatchdog.tripped() || heaterFaults != 0; }

int main()
{
    host_tc1_celsius = host_tc2_celsius = 25;
    setup();
    passes(3);
    type("R1KP=65\nR2KP=65\n", 2); // full output at 200 C

    for (bool closed : {true, false})
        for (bool i2c : {false, true})
            for (const char *line : {"OFF\n", "off\r\n", "  Off \n"})
            {
                heat(closed, i2c);
                type(line);
                host_check("OFF: both relays off in the same pass", !driven() && zero() && said("Both heaters off"));
                host_check("it keeps the mode and the gains",
                           slice.mode == (closed ? CLOSED_LOOP : OPEN_LOOP) && slice.relayHeater1.Kp == 65);
                host_check("nothing heats after it", staysOff());
                host_check("and it latches nothing", !held());
            }
    // It leaves nothing behind that either mode would heat from.
    for (const char *mode : {"MODE=1\n", "MODE=0\n"})
    {
        type(mode);
        host_check("nor does a change of the mode heat", staysOff());
    }
    heat(true, false); // a new command heats at once

    // An off for the other mode is refused, and its reply names the one that works.
    for (bool closed : {true, false})
        for (const char *line : {closed ? "R1TIME=0\n" : "R1TEMP=0\n", closed ? "R2TIME=0\n" : "R2TEMP=0\n"})
        {
            heat(closed, true);
            type(line);
            const std::string reply = std::string(line, 2) + (closed ? " time only in OPEN_LOOP. OFF: both heaters off\r\n"
                                                                     : " temp only in CLOSED_LOOP. OFF: both heaters off\r\n");
            host_check(line, !zero() && Serial.out.find(reply.substr(0, reply.size() - 2)) == 0);
            type("OFF\n");
            host_check("OFF works there", !driven() && zero());
        }

    // During a hold it says why it does nothing, and ends no hold.
    for (int hold = 0; hold < 3; hold++)
    {
        heat(false, true);
        const char *why[] = {"Ignored: e-stop held", "Ignored: watchdog tripped", "Ignored: heater fault latched"};
        if (hold == 0)
            host_estop_level = LOW;
        else if (hold == 1)
        {
            watchdog(100);
            host_now += 200;
        }
        else
        {
            host_tc1_celsius = RLHT_OVERTEMP_C + 5.0f;
            for (int i = 0; i < RLHT_OVERTEMP_READS; i++)
            {
                host_now += THERMO_UPDATE_TIME_MS;
                loop();
            }
            host_tc1_celsius = 25;
            host_now += THERMO_UPDATE_TIME_MS;
        }
        passes(3);
        host_check("the hold turns both off", held() && !driven());
        type("OFF\n");
        host_check(why[hold], held() && said(why[hold]) && !said("Both heaters off") && !driven());
        host_estop_level = HIGH;
        passes(40);
        type("WDOG=0\nWDCLEAR\nFAULTCLEAR\n", 3);
        host_check("nothing heats after the hold", !held() && staysOff());
    }

    // Like any new line it feeds the command watchdog, but not a commands-only lease.
    for (bool lease : {false, true})
    {
        heat(false, true);
        watchdog(1000, lease ? BREAD_WATCHDOG_FLAG_COMMANDS_ONLY : 0);
        passes(1);
        for (int i = 0; i < 4; i++)
        {
            host_now += 600;
            type("OFF\n");
        }
        host_check(lease ? "OFF does not feed a commands-only lease" : "OFF feeds the command watchdog",
                   commandWatchdog.tripped() == lease);
        type("WDOG=0\nWDCLEAR\n", 2);
    }
    type("HELP\n");
    host_check("HELP names it first", said("Commands:\r\nOFF - ") || said("Commands:\nOFF - "));
    return host_finish();
}
