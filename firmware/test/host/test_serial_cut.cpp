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
    // So is one that was too long for a zero byte, with nothing behind it.
    type(std::string("R1TEMP=1\0", 9));
    type("R1TEMP=45\n", 5000);
    host_check("a line cut behind a zero byte is dropped too", sp1() == 45);
    // Only an off counts, whether its line end comes late, or another line.
    for (const char *off : {"OFF", "off \r", "R1TEMP=0", "R1TEMP=30R1TEMP=0", "MODE=OPENOFF"})
        for (const char *late : {"\n", "R1TEMP=70\n", "5\n"})
        {
            type("R1TEMP=200\n", 6000);
            type(off);
            host_check("an off without its line end waits", sp1() == 200);
            Serial.out.clear();
            type(late, 3600000UL);
            host_check(off, sp1() == 0 && !said("ERR: line cut"));
            type("");
            host_check("and what follows is a new line", sp1() == (*late == 'R' ? 70 : 0));
        }
    // A slow typist, up to 5 s between two keys, is understood.
    for (const char *k : {"R", "1", "T", "E", "M", "P", "=", "6", "0", "\n"})
        type(k, 4900);
    host_check("a line typed slowly counts", sp1() == 60);

    // Off is not lost to a cut line, after a pause or without one.
    for (unsigned long later : {0UL, 100UL, 6000UL})
        for (const char *off : {" R1TEMP=0 \r\n", " OFF \r\n", "off\n"})
            for (const char *cut : {"R1TE", "R1TEMP=", "R1TEMP=30", "x", "R2TEMP=0R1TEMP=5", "R1TEMP=0"})
            {
                type("R1TEMP=200\n", 6000);
                host_check("heating", sp1() == 200);
                type(cut);
                type(off + (later == 0 && *off == ' '), later);
                type(""); // a cut line that is an off itself takes a pass
                host_check(cut, sp1() == 0);
            }
    type("R1TEMP=200\n", 6000);
    type("R2TEMP=200\n");
    type("R1TEMP=20R2TEMP=0\n");
    host_check("R2TEMP=0 behind half a line turns heater 2 off, not 1", sp2() == 0 && sp1() == 200);
    // Also in open loop, in lower case, on its own, and behind so much that the line
    // is too long, or a zero byte.
    for (const std::string &line : {std::string("r1temp=0"), std::string("R1TEr1temp=0"), std::string(70, 'x').substr(0, 40) + "R1TEMP=0",
                                    std::string("R1TEMP=1\0R1TEMP=0", 17), std::string("R1TEMMODE=OPENMODE=closed_loop"),
                                    std::string("off"), std::string("R1TEMP=300Off"), std::string("R1TEMP=1\0OFF", 12),
                                    std::string("OFF\0", 4), std::string("R1TEMP=0\0", 9), std::string("R1TEMP=9\0R1TEMP=0 \0", 19), std::string("WDOG=OFF")})
    {
        type("R1TEMP=200\n", 6000);
        type(line + "\n");
        host_check("an off in another form", sp1() == (line.find("closed") == std::string::npos ? 0 : 200));
    }
    for (const char *off : {"R1TEMP=0   \r\n", "OFF   \r\n"})
        for (int length = 40; length < 140; length++)
        {
            type("R1TEMP=200\n", 6000);
            for (int i = 0; i < length; i++)
                type("7");
            type(off);
            if (sp1() != 0)
                host_check("an off behind a line of any length", false);
        }
    host_check("an off behind 40 to 139 characters", sp1() == 0);
    type("MODE=OPEN_LOOP\n", 6000);
    for (const char *line : {"R1TIR1TIME=0\n", "r1time=0\n", "R1TIME=9R1TIME=0\n", "MODEMODE=CLOSED_LOOP\n", "R1TIMEmode=0\n",
                             "OFF\n", "R1TIME=9OFF\n"})
    {
        type("MODE=OPEN_LOOP\n");
        type("R1TIME=900\n");
        host_check("open loop heats", slice.relayHeater1.relayOnTime == 900);
        type(line);
        type("", 20); // a mode counts from the next pass
        host_check(line, slice.relayHeater1.relayOnTime == 0);
    }
    type("MODE=CLOSED_LOOP\n");
    type("R1TEMP=200\n");
    type("R2TEMP=0\n");
    // Nothing else behind half a line is taken.
    for (const char *line : {"R1TER1TEMP=100\n", "R1TEMP=30R1TEMP=1\n", "R1TER1TEMP=0x\n", "R1R3TEMP=0\n", "R1TETEMP=0\n",
                             "R1TER1TEMP=0R1TEMP=50\n", "R1TER3TIME=0\n", "R1TER1TEMP=\n", "R1TEMODE=OPEN_LOOP\n", "R1TEMODE=1\n",
                             "R1TER1KP=0\n", "OFFR1TEMP=50\n", "OFFS\n", "R1TEOFF 1\n", "OFF?\n", "O\n", "FF\n", "R1TEWDOG=0\n"})
    {
        type(line);
        host_check(line, sp1() == 200 && sp2() == 0 && slice.mode == CLOSED_LOOP && slice.relayHeater1.Kp == 1);
    }
    Serial.out.clear();
    for (int i = 0; i < 10; i++)
        type("R1TEMP=1");
    type("\n");
    host_check("a line too long is refused", sp1() == 200 && said("ERR: line too long"));
    // An overrun behind it leaves nothing of it.
    for (int i = 0; i < 10; i++)
        type("R1TEMP=1");
    type(std::string(70, 'x'));
    type("", 200);
    type("", 200);
    type("R1TEMP=50\n");
    host_check("a line after an overrun behind a line too long", sp1() == 50);
    return host_finish();
}
