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
    if (later)
    {
        host_now += later;
        loop(); // it looks every millisecond
    }
    Serial.in += s;
    do // the drop of a half line takes a pass of its own
        loop();
    while (!Serial.in.empty());
}
// In pieces, so that a long line does not fill the receive buffer.
static void typeLong(const std::string &s)
{
    for (size_t i = 0; i < s.size(); i += 20)
        type(s.substr(i, 20));
}
static double sp1() { return slice.relayHeater1.setpointTemperature; }
static double sp2() { return slice.relayHeater2.setpointTemperature; }

// `late` comes right after the nth time that the firmware asks for input: in one go, a
// byte each time, or a byte every other pass.
static std::string late;
static int nth, askedFor;
static int how;
static void onAvailable()
{
    if (late.empty() || --askedFor > 0)
        return;
    const size_t n = how ? 1 : late.size();
    Serial.in += late.substr(0, n);
    late.erase(0, n);
    if (how == 2)
        askedFor = 1000; // no more in this pass
}
static void pass(int n)
{
    while (n--)
    {
        if (how == 2)
            askedFor = n % 2 ? nth : 1000;
        loop(); // a millisecond each
    }
}
static void betweenTwoQuestions()
{
    host_tc1_celsius = host_tc2_celsius = 205; // warm enough, or the hours would be a no-rise fault
    Serial.onAvailable = onAvailable;
    for (nth = 1; nth <= 14; nth++)
        for (how = 0; how < 3; how++)
        {
            if (how == 2 && nth > 2)
                continue; // it asks twice in a pass without input
            // The rest of a half line, before the 5 s are over, around their end and
            // hours later.
            for (int gap : {10, 4995, 4996, 4997, 4998, 4999, 5000, 5001, 5002, 5003, 7200000})
                for (const char *rest : {"\n", "0\n", "\nR1TEMP=70\n"})
                {
                    type("R1TEMP=200\n", 6000);
                    type("R1TEMP=300");
                    Serial.out.clear();
                    if (gap < 5000000)
                        pass(gap);
                    else
                        type("", gap);
                    late = rest;
                    askedFor = nth;
                    pass(40);
                    const bool fresh = strstr(rest, "70");
                    const bool cut = said("ERR: line cut, send it again");
                    if (gap > 5002)
                        host_check("a rest that comes late runs nothing", cut && sp1() == (fresh ? 70 : 200));
                    else if (gap < 4990)
                        host_check("one in time does", !cut && (fresh ? sp1() == 70 : *rest == '0' ? sp1() == 200 : sp1() == 300));
                    else
                        host_check("either or", fresh ? sp1() == 70 : cut ? sp1() == 200 : *rest == '0' ? said("Temp out of range") : sp1() == 300);
                    host_check("it is said once", Serial.out.find("line cut", Serial.out.find("line cut") + 1) == std::string::npos || !cut);
                }
            // A whole line after hours, and an off.
            for (const char *line : {"R1TEMP=80\n", "OFF\n", "R1TEMP=0\n"})
            {
                type("R1TEMP=200\n", 6000);
                Serial.out.clear();
                type("", 7200000);
                late = line;
                askedFor = nth;
                pass(40);
                host_check(line, sp1() == (line[7] == '8' ? 80 : 0) && !said("ERR"));
            }
            // The line end of an off that waits.
            for (int gap : {4990, 4999, 5000, 5001, 7200000})
            {
                type("R1TEMP=200\n", 6000);
                type("R1TEMP=30OFF");
                Serial.out.clear();
                type("", gap);
                late = "\n";
                askedFor = nth;
                pass(40);
                host_check("an off counts, whenever its line end comes", sp1() == 0 && said("Both heaters off") && !said("ERR"));
            }
        }
    Serial.onAvailable = nullptr;
}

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
    type(std::string(1, '\0'));
    Serial.out.clear();
    type("R1TEMP=46\n", 5000);
    host_check("and a zero byte alone", sp1() == 46 && said("ERR: line cut"));
    type("R1TEMP=45\n");
    host_check("a line cut behind a zero byte is dropped too", sp1() == 45);
    // Only an off counts, whether its line end comes late, or another line.
    for (const char *off : {"OFF", "off \r", "R1TEMP=0", "R1TEMP=30R1TEMP=0", "MODE=OPENOFF"})
        for (const char *late : {"\n", "R1TEMP=70\n", "5\n"})
        {
            type("R1TEMP=200\n", 6000);
            type(off);
            host_check("an off without its line end waits", sp1() == 200);
            Serial.out.clear();
            type("", 4900);
            host_check("for 5 s", sp1() == 200 && Serial.out.empty());
            type("", 100);
            host_check("and counts then, with nothing behind it", sp1() == 0 && !said("ERR"));
            type(late, 3600000UL);
            host_check(off, sp1() == (*late == 'R' ? 70 : 0) && !said("ERR: line cut")); // what follows is a new line
        }
    // A slow typist, up to 5 s between two keys, is understood.
    for (const char *k : {"R", "1", "T", "E", "M", "P", "=", "6", "0", "\n"})
        type(k, 4900);
    host_check("a line typed slowly counts", sp1() == 60);
    // So is a byte that is there when the 5 s end, but not read yet.
    type("R1TEMP=61");
    host_now += 5000;
    type("\n");
    host_check("a byte that waits is not late", sp1() == 61);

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
    // Whatever stands behind a cut turns nothing on, at any point of the line.
    for (const char *line : {"R1TEMP=300", "R2TEMP=250.5", "R1TIME=900", "R2TIME=1000", "MODE=OPEN_LOOP", "MODE=1"})
        for (size_t at = 1; at < strlen(line); at++)
            for (const char *mode : {"MODE=0", "MODE=1"})
            {
                type("OFF\n", 6000);
                type(std::string(mode) + "\n");
                type("", 20);
                const uint8_t was = slice.mode;
                type(std::string(line, at));
                type("", 5100);
                type(std::string(line + at) + "\n");
                host_check(line, sp1() == 0 && sp2() == 0 && slice.relayHeater1.relayOnTime == 0 && slice.relayHeater2.relayOnTime == 0 && slice.mode == was);
            }
    type("OFF\n");
    type("MODE=0\n");
    // Two offs in one line are two lines whose line end was lost or damaged: both count,
    // whatever stands between them, and also when the line is too long to keep.
    const std::string fill(39, 'x');
    for (const std::string &two : std::initializer_list<std::string>{
             "R1TEMP=0;R2TEMP=0", "OFF;R2TEMP=0", "R1TEMP=0R1KP=5R2TEMP=0", "r1temp=0.00\x80R2TEMP=0", "MODE=0;R1TEMP=0", "mode=closed_loop\tR2TEMP=0",
             "R1TIME=0 R2TEMP=0", "R2TIME=-0,R1TEMP=0", "OFFR1TEMP=300R2TEMP=0", "R1TEMP=0\rR2TEMP=0", std::string("R1TEMP=0\0;R2TEMP=0", 18),
             "R1TEMP=0" + fill + fill + "R2TEMP=0", fill + "OFF" + fill + "R2TEMP=0", fill + "aR2TEMP=0" + fill + "R1TEMP=0", fill.substr(1) + "R1TEMP=0" + fill + fill + fill + "R2TEMP=0",
             fill + fill + "R1TEMP=0;R2TEMP=0", std::string(38, 'x') + "MODE=CLOSED_LOOP" + fill + "R2TEMP=0",
             "R1TEMP=0R2TEMP=0", "R2TEMP=0 R1TEMP=0", "OFFR2TEMP=0", "r1temp=0OFF", "xOFFR1TEMP=0", "R1TEMP=0R1TEMP=0R2TEMP=0"})
        for (bool end : {true, false})
        {
            type("R1TEMP=200\n", 6000);
            type("R2TEMP=200\n");
            Serial.out.clear();
            typeLong(two);
            if (end)
                type("\n");
            else
                type("", 5000);
            host_check(two.c_str(), sp1() == 0 && sp2() == 0 && said("Both heaters off"));
        }
    type("R1TEMP=200\n");
    type("R2TEMP=200\n");
    type("R1TEMP=0.5R2TEMP=0\n");
    host_check("a setpoint before it is no off", sp1() == 200 && sp2() == 0);
    // One alone turns off what it names, behind anything else.
    for (const std::string &before : std::initializer_list<std::string>{
             "", "x", "R1TEMP=0.1", "R1TEMP=01;", "R1TEMP= 0;", "R1TEMP=;", "R3TEMP=0;", "R1KP=0;", "MODE=1;", "MODE=CLOSED;", "OF;", "TEMP=0;", "R1TEMP=1e-3;", fill, fill + fill + fill,
             fill + "R1TEMP=20", "R1TEMP=300" + fill + fill})
    {
        type("R1TEMP=200\n");
        type("R2TEMP=200\n");
        typeLong(before + "R2TEMP=0\n");
        host_check(before.c_str(), sp1() == 200 && sp2() == 0);
        // And nothing of it is left for the next line.
        typeLong("R1TEMP=0" + before + "\n");
        type("R2TEMP=100\n");
        type("R1TEMP=200\n");
        type("R1TEMP=0\n");
        host_check("the next line starts from nothing", sp1() == 0 && sp2() == 100);
    }
    // Nor does one count twice that is still there when the start of its line goes.
    for (int length = 36; length < 80; length++)
    {
        type("R1TEMP=200\n");
        type("R2TEMP=200\n");
        typeLong(std::string(length, 'x') + "R2TEMP=0          \n");
        if (sp1() != 200)
            host_check("one off behind a line of any length is one", false);
    }
    host_check("one off behind 36 to 79 characters turns off its heater", sp1() == 200 && sp2() == 0);
    // A zero byte does not hide one in the part of the line that is gone.
    for (const std::string &gone : {"OFF" + std::string(70, 'x'), "R1TEMP=0;" + std::string(70, 'x')})
    {
        type("R1TEMP=200\n");
        type("R2TEMP=200\n");
        Serial.out.clear();
        typeLong(gone + std::string(1, '\0') + "R2TEMP=0\n");
        host_check("an off, a long rest, a zero byte and an off", sp1() == 0 && sp2() == 0 && said("Both heaters off"));
    }
    // An overrun turns both off, and what was in hand then does not count again.
    typeLong("OFF" + std::string(70, 'x'));
    type(std::string(63, 'x'));
    slice.relayHeater1.setpointTemperature = slice.relayHeater2.setpointTemperature = 200; // as over I2C
    type("R2TEMP=0\n");
    host_check("one off behind an overrun turns off its heater", sp1() == 200 && sp2() == 0);
    type("", 200);
    type("", 200);
    // With anything behind the last one it is refused, and says so.
    for (const char *bad : {"R1TEMP=0;", "OFF;R1TEMP=300", "R1TEMP=0;R2TEMP=0;", "OFF OFF 1", "R1TEMP=0R2TEMP=0R1KP=5", "R1TEMP=0;R2TEMP= 0"})
    {
        type("R1TEMP=200\n");
        type("R2TEMP=200\n");
        Serial.out.clear();
        type(std::string(bad) + "\n");
        host_check(bad, sp1() == 200 && sp2() == 200 && (said("Temp out of range") || said("Invalid cmd!") || said("K")));
    }
    betweenTwoQuestions();
    return host_finish();
}
