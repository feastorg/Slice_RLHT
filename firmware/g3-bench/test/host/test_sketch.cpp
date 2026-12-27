// The bench sketch against a model of the board: D8 and the stop line together feed the
// relays, A6 follows that supply through 18 kohm and 1 uF, and two MAX31855K answer on SPI.
#include <Arduino.h>
#include "check.h"
#include "../../src/main.cpp"

static const int STOP = 2, KB = 6, TRIAC = 7, EN = 8, CS1 = 10, CS2 = A0;

// ---- The relays' supply
static bool bus12 = true;    // the 12 V
static bool q3Short = false; // the supply does not follow D8
static bool a6Open = false;  // the joint at A6
static double a6 = 0;
static int full = 467;
static bool supply() { return bus12 && (q3Short || (hostLevel[EN] == HIGH && hostLevel[STOP] == HIGH)); }

// ---- What must never happen, whatever the test does
static bool fresh = false; // a 1 was sent, and no stop and no lost 12 V since
static bool cameOnAlone = false, triacMoved = false, startLevels = true, badSpi = false;
static int closings = 0;
static void look()
{
    // With interrupts off a stop waits to be seen, some microseconds: too short for a relay.
    if (hostMasked)
        return;
    static bool was = false;
    const bool closed = supply() && !q3Short;
    if (closed && !was)
    {
        closings++;
        cameOnAlone |= !fresh;
    }
    was = closed;
}
static void onPin(uint8_t pin, int level, int mode)
{
    if (mode == OUTPUT && (pin == KB || pin == EN) && hostMs < 1000)
        startLevels &= level == LOW;
    triacMoved |= pin == TRIAC && level == HIGH;
    look();
}

// ---- The converters
static uint32_t word1 = 0, word2 = 0;
static int spiByte = 0;
static uint8_t spi(uint8_t)
{
    badSpi |= hostSpiClock != 1000000 || (hostLevel[CS1] == LOW) == (hostLevel[CS2] == LOW);
    const uint32_t w = hostLevel[CS1] == LOW ? word1 : word2;
    return w >> (24 - 8 * (spiByte++ & 3));
}
static uint32_t thermo(double c, int faults = 0) { return (uint32_t)(int32_t)(c * 4) << 18 | (faults ? 0x10000 : 0) | 0x1900 | faults; }

// ---- The Nano's own ADC, with its sampling capacitor
static int held = 0;
static uint16_t convertStub(uint8_t admux)
{
    badSpi |= (admux & 0xF0) != _BV(REFS0);
    const int ch = admux & 0x0F;
    if (ch == 0x0F)
        return held = 0;
    badSpi |= ch != 6;
    return a6Open ? held : held = (int)a6;
}

static void run(int ms)
{
    while (ms--)
    {
        hostMs++;
        a6 += ((supply() ? full : 0) - a6) / 17.8;
        loop();
        look();
    }
}
static void send(const char *s)
{
    fresh |= strchr(s, '1') != nullptr;
    Serial.in += s;
    run((int)strlen(s));
}
static void setStop(bool held)
{
    if (held)
        fresh = false;
    hostLevel[STOP] = held ? LOW : HIGH;
    // At a release the supply comes back until the interrupt has run, some microseconds. A
    // relay needs milliseconds, so the model looks only after it.
    hostEdge();
    look();
}
static void set12(bool on)
{
    bus12 = on;
    look();
}
static bool on() { return hostLevel[EN] == HIGH && hostLevel[KB] == HIGH; }
static bool off() { return hostLevel[EN] == LOW && hostLevel[KB] == LOW; }
static bool led(int r, int g, int b)
{
    return bsc_host_led_frame[1] == r && bsc_host_led_frame[0] == g && bsc_host_led_frame[2] == b;
}
static std::string nextLine()
{
    run(1100);
    const size_t end = Serial.out.rfind("\r\n"), start = Serial.out.rfind("\r\n", end - 1);
    return Serial.out.substr(start == std::string::npos ? 0 : start + 2, end - (start == std::string::npos ? 0 : start + 2));
}
static bool is(const std::string &got, const char *want)
{
    if (got == want)
        return true;
    printf("want %s\n got %s\n", want, got.c_str());
    return false;
}
static bool ends(const std::string &s, const char *with)
{
    const size_t n = strlen(with);
    return s.size() >= n && !s.compare(s.size() - n, n, with);
}
static void close() // from any state
{
    set12(true);
    setStop(false);
    run(300);
    send("1");
    run(300);
    CHECK(on() && led(0, 25, 0));
}

int main()
{
    hostOnPin = onPin;
    hostSpi = spi;
    hostConvert = convertStub;
    word1 = thermo(23.25), word2 = thermo(2047.75, 1);
    static bool blue = true;
    hostOnRead = [] { blue &= led(0, 0, 50); };
    hostLevel[STOP] = HIGH;
    hostLevel[EN] = hostLevel[KB] = hostLevel[TRIAC] = HIGH; // the worst that can stand in the registers
    Serial.in = "1"; // before the start
    hostMsStep = 1;
    triacMoved = false;
    hostOnPin = [](uint8_t pin, int level, int mode) {
        if (mode == OUTPUT && (pin == KB || pin == EN || pin == TRIAC))
            startLevels &= level == LOW;
    };
    setup();
    hostOnPin = onPin;
    hostMsStep = 0;
    hostOnRead = nullptr;
    CHECK(blue && startLevels && hostMs >= 1000);
    CHECK(hostWdtWentOff && hostWdtOn);
    CHECK(hostIsrPin == STOP && hostIsrMode == CHANGE && hostMode[STOP] == INPUT);
    for (int p : {KB, TRIAC, EN, CS1, CS2})
        CHECK(hostMode[p] == OUTPUT);
    for (int p : {3, 4, 9, 15, 16, 17, 18, 19}) // INT, SYNC, SENSE, A1 to A5
        CHECK(hostMode[p] == -1);
    CHECK(Serial.out.find("12 V ONLY, NEVER MAINS") != std::string::npos);
    run(200);
    CHECK(off() && closings == 0 && led(0, 25, 0));

    // The line, and the converters' words (sheet, table 4).
    CHECK(is(nextLine(), "D2=1 D8=0 D6=0 A6=0 TC1=23.25 fault=0 TC2=2047.75 fault=1"));
    word1 = thermo(-0.25), word2 = thermo(-250, 2);
    CHECK(ends(nextLine(), "TC1=-0.25 fault=0 TC2=-250.00 fault=2"));
    word1 = 0, word2 = 0xFFFFFFFF;
    CHECK(ends(nextLine(), "TC1=no converter TC2=no converter"));
    word1 = thermo(1600, 4), word2 = 0x00020000;
    CHECK(ends(nextLine(), "TC1=1600.00 fault=4 TC2=no converter"));
    word1 = thermo(23.25), word2 = thermo(24);
    const int resets = hostWdtResets;
    Serial.out.clear();
    run(10000);
    CHECK(hostWdtResets - resets == 10000);
    int lines = 0;
    for (char c : Serial.out)
        lines += c == '\n';
    CHECK(lines == 10);

    // 1 closes both, a second 1 changes nothing, and 0 and x open them.
    for (const char *open : {"0", "x"})
    {
        send("1");
        CHECK(on());
        run(300);
        CHECK(is(nextLine(), "D2=1 D8=1 D6=1 A6=466 TC1=23.25 fault=0 TC2=24.00 fault=0") || a6 > 465);
        send("1");
        CHECK(on());
        send(open);
        CHECK(off());
        run(300);
    }
    // Not before A6 has shown for 100 ms that the supply is off.
    send("1");
    run(300);
    send("01");
    CHECK(off());
    run(300);
    CHECK(off());
    send("2a5\r\nX");
    run(10);
    CHECK(off());

    // A stop. For half a second D8 stays HIGH, and the line keeps what A6 read then.
    close();
    setStop(true);
    run(490);
    CHECK(on() && !supply() && led(50, 0, 0));
    run(20);
    CHECK(off());
    CHECK(ends(nextLine(), " STOP (with D8=1: A6=0)"));
    send("1"); // during the stop
    run(300);
    CHECK(off());
    setStop(false);
    run(3000);
    CHECK(off() && led(0, 25, 0));
    CHECK(is(nextLine(), "D2=1 D8=0 D6=0 A6=0 TC1=23.25 fault=0 TC2=24.00 fault=0"));
    // With nothing on there is no proof to show.
    setStop(true);
    CHECK(ends(nextLine(), " STOP"));
    // A stop that ends sooner, down to one between two passes.
    for (int ms : {0, 1, 5, 24, 26, 100, 400, 499})
    {
        close();
        setStop(true);
        run(ms);
        setStop(false);
        CHECK(off());
        run(2000);
        CHECK(off());
    }
    // A 1 that waits while a stop comes and goes between two passes.
    close();
    send("0");
    run(300);
    Serial.in = "1";
    setStop(true);
    setStop(false);
    run(2000);
    CHECK(off());
    // x in the half second.
    close();
    setStop(true);
    run(100);
    send("x");
    CHECK(off());

    // The 12 V is lost, and comes back: the sketch remembers it.
    close();
    set12(false);
    run(15); // A6 needs about 8 ms from 467 to 300
    CHECK(off() && led(50, 16, 0));
    fresh = false;
    CHECK(ends(nextLine(), " 12V LOST"));
    set12(true);
    run(5000);
    CHECK(off() && led(50, 16, 0));
    CHECK(ends(nextLine(), "D6=0 A6=0 TC1=23.25 fault=0 TC2=24.00 fault=0 12V LOST"));
    close();
    CHECK(!ends(nextLine(), "LOST"));
    // Lost while the relays are open: it cannot be seen, and the next 1 finds it.
    send("0");
    set12(false);
    CHECK(ends(nextLine(), "fault=0"));
    send("1");
    run(90);
    CHECK(on());
    run(30);
    CHECK(off());
    fresh = false;
    CHECK(ends(nextLine(), " 12V LOST"));
    // Red wins over amber.
    setStop(true);
    run(5);
    CHECK(led(50, 0, 0));
    // What was typed before the loss was seen closes nothing.
    close();
    set12(false);
    Serial.in += "1111111111111111111111111111111111111111";
    run(30);
    fresh = false;
    set12(true);
    run(2000);
    CHECK(off());

    // The supply does not follow D8, or is far too high: no relay is asked to close.
    close();
    send("0");
    run(300);
    q3Short = true;
    run(300);
    CHECK(led(50, 16, 0) && ends(nextLine(), " A6 HIGH"));
    send("1");
    run(300);
    CHECK(off());
    q3Short = false;
    run(300);
    close();
    full = 700;
    run(100);
    CHECK(off() && ends(nextLine(), " A6 HIGH"));
    full = 467;
    // The joint at A6 is open: the relays let go after a tenth of a second.
    a6Open = true;
    run(300);
    send("1");
    run(150);
    CHECK(off() && ends(nextLine(), " 12V LOST"));
    a6Open = false;
    // It opens while they are closed, with the last good reading still in the ADC.
    close();
    a6Open = true;
    run(2);
    CHECK(off());
    a6Open = false;

    // A flood: the relays open, and nothing of it closes them.
    close();
    Serial.in = std::string(63, '1');
    run(1);
    CHECK(off());
    run(1000);
    CHECK(off());
    // One that goes on for longer than the 100 ms after which a 1 counts again.
    close();
    bool closed = false;
    for (int i = 0; i < 400; i++)
    {
        Serial.in = std::string(63, '1');
        fresh = false;
        run(1);
        closed |= hostLevel[EN] == HIGH || hostLevel[KB] == HIGH;
    }
    run(1000);
    CHECK(!closed && off());
    close();
    Serial.in = std::string(20, '?') + "0";
    run(21);
    CHECK(off());

    // A slow serial port: the line goes out in pieces, and a stop is not held up.
    close();
    Serial.room = 0;
    run(1500);
    setStop(true);
    run(510);
    CHECK(off());
    setStop(false);
    // One character of room a pass: each line is whole.
    Serial.room = 1;
    run(1000);
    Serial.out.clear();
    run(2300);
    for (int i = 0; i < 5; i++) // each asks for a line while one goes out
    {
        send("x");
        run(20);
    }
    run(3000);
    size_t from = Serial.out.find('\n') + 1;
    for (int i = 0; i < 5; i++)
    {
        const size_t end = Serial.out.find("\r\n", from);
        CHECK(is(Serial.out.substr(from, end - from), "D2=1 D8=0 D6=0 A6=0 TC1=23.25 fault=0 TC2=24.00 fault=0"));
        from = end + 2;
    }
    Serial.room = 63;

    // A stop at each place in a pass where the sketch reads or writes a pin.
    int places = 0;
    for (int at = 1; at < 200; at++)
    {
        close();
        send("0");
        run(300);
        static int countdown;
        static bool done;
        countdown = at;
        done = false;
        auto strike = [] {
            if (done || --countdown)
                return;
            done = true;
            setStop(true);
            setStop(false);
        };
        hostOnRead = strike;
        Serial.onRead = strike;
        hostBeforePin = [](uint8_t, int level) {
            if (level == HIGH)
                hostOnRead();
        };
        fresh = true;
        Serial.in = "1";
        loop();
        hostOnRead = nullptr;
        Serial.onRead = nullptr;
        hostBeforePin = nullptr;
        if (!done)
            break;
        places++;
        run(1);
        CHECK(off());
    }
    CHECK(places >= 5);

    // Keys, stops and gaps in the 12 V at random.
    srand(1);
    close();
    int stops = 0, gaps = 0;
    for (int i = 0; i < 20000; i++)
    {
        const int what = rand() % 8;
        if (what == 0)
        {
            setStop(true);
            run(rand() % 3 ? rand() % 5 : rand() % 700);
            setStop(false);
            stops++;
        }
        else if (what == 1)
        {
            // From 25 ms on a gap is seen (README, E-stop), once the relays have been closed
            // for 100 ms.
            run(150);
            set12(false);
            run(25 + rand() % 300);
            fresh = false;
            set12(true);
            gaps++;
        }
        else if (what < 5 && !Serial.in.size())
            send("1");
        else if (what == 5)
            send(rand() % 2 ? "x" : "0");
        run(rand() % 200);
    }
    printf("random: %d stops, %d gaps, %d closings\n", stops, gaps, closings);
    CHECK(closings > 1000);

    CHECK(!cameOnAlone);
    CHECK(!triacMoved && hostLevel[TRIAC] == LOW);
    CHECK(!badSpi);
    CHECK(sizeof line.text > strlen("D2=1 D8=1 D6=1 A6=1023 TC1=-2048.00 fault=7 TC2=-2048.00 fault=7 STOP (with D8=1: A6=1023) 12V LOST\r\n"));
    return checkReport("test_sketch");
}
