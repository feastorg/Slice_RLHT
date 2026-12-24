// A serial line that is cut: its half is dropped after 5 s, and an R1TEMP=0 or
// R2TEMP=0 behind it still turns the heater off.
#include "host.h"
#include "globals.h"
#include <string>

void setup();
void loop();

static bool said(const char *s) { return Serial.out.find(s) != std::string::npos; }
static void type(const std::string &s, unsigned long later = 0)
{
    host_now += later;
    Serial.in += s;
    loop();
}
static double sp1() { return slice.relayHeater1.setpointTemperature; }
static double sp2() { return slice.relayHeater2.setpointTemperature; }

int main()
{
    setup();
    loop();
    host_tc1_celsius = host_tc2_celsius = 25;

    // An hour later a line end does not run the half line, nor does its rest.
    type("R1TEMP=300");
    Serial.out.clear();
    type("\n", 3600000UL);
    host_check("a line end after an hour runs nothing", sp1() == 0 && said("ERR: line cut, send it again"));
    type("R1TEMP=3");
    type("00\n", 5000);
    host_check("nor does the rest after 5 s", sp1() == 0);
    type("R1TEMP=" + std::string(40, '0'));
    type(std::string(40, '0'));
    Serial.out.clear();
    type("R1TEMP=40\n", 5000);
    host_check("a line too long is dropped too", sp1() == 40);
    // A slow typist, up to 5 s between two keys, is understood.
    for (const char *k : {"R", "1", "T", "E", "M", "P", "=", "6", "0", "\n"})
        type(k, 4900);
    host_check("a line typed slowly counts", sp1() == 60);

    // Off is not lost to a cut line, after a pause or without one.
    for (unsigned long later : {0UL, 100UL, 6000UL})
        for (const char *cut : {"R1TE", "R1TEMP=", "R1TEMP=30", "x", "R2TEMP=0R1TEMP=5", "R1TEMP=0"})
        {
            type("R1TEMP=200\n", 6000);
            host_check("heating", sp1() == 200);
            type(cut);
            type(" R1TEMP=0 \r\n" + (later ? 0 : 1), later);
            host_check(cut, sp1() == 0);
        }
    type("R1TEMP=200\n", 6000);
    type("R2TEMP=200\n");
    type("R1TEMP=20R2TEMP=0\n");
    host_check("R2TEMP=0 behind half a line turns heater 2 off, not 1", sp2() == 0 && sp1() == 200);
    // Nothing else behind half a line is taken.
    for (const char *line : {"R1TER1TEMP=100\n", "R1TEMP=30R1TEMP=1\n", "R1TER1TEMP=0x\n", "R1R3TEMP=0\n", "R1TETEMP=0\n",
                             "R1TER1TEMP=0R1TEMP=50\n", "R1TER1TIME=0\n", "R1TER1TEMP=\n"})
    {
        type(line);
        host_check(line, sp1() == 200 && sp2() == 0);
    }
    return host_finish();
}
