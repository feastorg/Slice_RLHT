// An I2C frame landing while a serial command runs (#105). The receive
// interrupt can fire anywhere interrupts are on, so this build wraps
// bsc::parseFloat (-Wl,--wrap, see the Makefile) to deliver a frame during
// the parse, between the mode check and the store as main had them.
//
// The byte-level halves of #105 (a period, setpoint, on-time or gain stored
// one byte at a time on AVR) cannot interleave on the host; the AVR
// disassembly shows those stores inside the masked window.
#include "host.h"
#include "globals.h"
#include <bread/rlht_ops.h>
#include <cstdio>
#include <string>

void setup();
void loop();

// The mode a SET_MODE frame mid-parse sets, or -1 for none.
static int midParseMode = -1;

extern "C" bool __real__ZN3bsc10parseFloatEPKcffPf(const char *s, float lo, float hi, float *out);
extern "C" bool __wrap__ZN3bsc10parseFloatEPKcffPf(const char *s, float lo, float hi, float *out)
{
    if (midParseMode >= 0)
    {
        const uint8_t m = (uint8_t)midParseMode;
        midParseMode = -1;
        host_send(RLHT_TYPE_ID, RLHT_OP_SET_MODE, &m, 1);
    }
    return __real__ZN3bsc10parseFloatEPKcffPf(s, lo, hi, out);
}

static void serial(const char *line)
{
    Serial.out.clear();
    Serial.in += line;
    Serial.in += "\n";
    loop();
}

static bool replied(const char *text) { return Serial.out.find(text) != std::string::npos; }

int main()
{
    host_tc1_celsius = 22.6f;
    host_tc2_celsius = 22.6f;
    setup();
    loop();

    // Closed loop; R1TEMP=40 while a SET_MODE open loop lands. Open loop
    // zeroes the setpoints (#94), so 40 must not be stored after it: the next
    // switch to closed loop would heat to it.
    serial("MODE=0");
    midParseMode = RLHT_MODE_OPEN_LOOP;
    serial("R1TEMP=40");
    printf("     R1TEMP=40, SET_MODE open mid-parse: mode %d, sp1 %.1f\n", (int)slice.mode,
           slice.relayHeater1.setpointTemperature);
    host_check("R1TEMP= after a mid-parse SET_MODE open loop stores nothing",
               slice.mode == OPEN_LOOP && slice.relayHeater1.setpointTemperature == 0.0);
    host_check("and says why", replied("R1 temp only in CLOSED_LOOP") && !replied("Relay 1 setpoint"));

    serial("MODE=0");
    midParseMode = RLHT_MODE_OPEN_LOOP;
    serial("R2TEMP=40");
    host_check("R2TEMP= the same", slice.mode == OPEN_LOOP && slice.relayHeater2.setpointTemperature == 0.0 &&
                                       replied("R2 temp only in CLOSED_LOOP"));

    // Open loop; R1TIME=900 while a SET_MODE closed loop lands. An open-loop
    // on-time stored in closed loop drives the relay until the PID's next
    // output.
    midParseMode = RLHT_MODE_CLOSED_LOOP;
    serial("R1TIME=900");
    printf("     R1TIME=900, SET_MODE closed mid-parse: mode %d, on1 %.1f\n", (int)slice.mode,
           slice.relayHeater1.relayOnTime);
    host_check("R1TIME= after a mid-parse SET_MODE closed loop stores nothing",
               slice.mode == CLOSED_LOOP && slice.relayHeater1.relayOnTime == 0.0 &&
                   replied("R1 time only in OPEN_LOOP"));

    serial("MODE=1");
    midParseMode = RLHT_MODE_CLOSED_LOOP;
    serial("R2TIME=900");
    host_check("R2TIME= the same", slice.mode == CLOSED_LOOP && slice.relayHeater2.relayOnTime == 0.0 &&
                                       replied("R2 time only in OPEN_LOOP"));

    // A frame that leaves the mode as it was: the command applies.
    serial("MODE=0");
    midParseMode = RLHT_MODE_CLOSED_LOOP;
    serial("R1TEMP=30");
    host_check("a mid-parse SET_MODE to the same mode: R1TEMP=30 applies",
               slice.relayHeater1.setpointTemperature == 30.0 && replied("Relay 1 setpoint"));
    serial("R1TEMP=0");

    return host_finish();
}
