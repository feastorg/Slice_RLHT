// An I2C frame landing while a serial command runs (#105). The receive
// interrupt can fire anywhere interrupts are on, so this build wraps
// bsc::parseFloat (-Wl,--wrap, see the Makefile) to deliver a frame during
// the parse, between the mode check and the store as main had them.
//
// The same for WDOG=, with a SET_WATCHDOG delivered just before its arm().
// A frame arriving with interrupts masked is held until they are unmasked.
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

// The receive interrupt: at once with interrupts on, held until
// interrupts() with them masked.
static void irq(void (*frame)())
{
    if (host_irq_masked)
        host_pending_irq = frame;
    else
        frame();
}

// The mode a SET_MODE frame mid-parse sets, or -1 for none.
static int midParseMode = -1;
static uint8_t frameMode;
static void sendMode() { host_send(RLHT_TYPE_ID, RLHT_OP_SET_MODE, &frameMode, 1); }

extern "C" bool __real__ZN3bsc10parseFloatEPKcffPf(const char *s, float lo, float hi, float *out);
extern "C" bool __wrap__ZN3bsc10parseFloatEPKcffPf(const char *s, float lo, float hi, float *out)
{
    if (midParseMode >= 0)
    {
        frameMode = (uint8_t)midParseMode;
        midParseMode = -1;
        irq(sendMode);
    }
    return __real__ZN3bsc10parseFloatEPKcffPf(s, lo, hi, out);
}

// A commands-only SET_WATCHDOG of 7000 ms, landing just before serial
// WDOG= arms (after it has cleared the commands-only flag).
static bool leaseBeforeArm = false;
static void sendLease()
{
    const uint8_t d[3] = {(uint8_t)(7000 & 0xFF), (uint8_t)(7000 >> 8), BREAD_WATCHDOG_FLAG_COMMANDS_ONLY};
    host_send(RLHT_TYPE_ID, BREAD_OP_SET_WATCHDOG, d, 3);
}

extern "C" void __real__ZN3bsc15CommandWatchdog3armEtm(bsc::CommandWatchdog *w, uint16_t ms, unsigned long now);
extern "C" void __wrap__ZN3bsc15CommandWatchdog3armEtm(bsc::CommandWatchdog *w, uint16_t ms, unsigned long now)
{
    if (leaseBeforeArm)
    {
        leaseBeforeArm = false;
        irq(sendLease);
    }
    __real__ZN3bsc15CommandWatchdog3armEtm(w, ms, now);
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

    // WDOG=5000 ends a commands-only lease. A commands-only SET_WATCHDOG
    // between its two steps left 5000 ms with the commands-only flag, a lease
    // neither side sent. Either whole lease is fine: here the frame lands
    // after, so the I2C one (7000 ms, commands-only) wins.
    leaseBeforeArm = true;
    serial("WDOG=5000");
    printf("     WDOG=5000, commands-only SET_WATCHDOG 7000 before the arm: %u ms, commands-only %d\n",
           (unsigned)commandWatchdog.timeoutMs(), (int)watchdogCommandsOnly);
    host_check("WDOG= and a SET_WATCHDOG: one whole lease, not a mix",
               (commandWatchdog.timeoutMs() == 5000 && !watchdogCommandsOnly) ||
                   (commandWatchdog.timeoutMs() == 7000 && watchdogCommandsOnly));
    serial("WDOG=0");

    return host_finish();
}
