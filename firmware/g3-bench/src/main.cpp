// Slice_RLHT, G3 board: a sketch for the first power-up. 12 V ONLY, NEVER MAINS.
// It is not the G3 firmware: it checks no temperature, and the steps of "G3: before
// mains" need the real firmware. It is for steps 3 and 6 to 11 of docs/testing.md.
//
// Serial, 115200 baud, single characters:
//   1     both relays closed
//   0, x  both open, at any time
// Every second, and after each of these, it prints the pins and both converters:
//   D2=1 D8=1 D6=1 A6=467 TC1=23.25 fault=0 TC2=2047.75 fault=1
// and behind that STOP, 12V LOST or A6 HIGH while that keeps the relays open.
#include <Arduino.h>
#include <SPI.h>
#include <avr/wdt.h>
#include <bread_slice_core.h>
#include <bsc_status_led.h>

static const uint8_t ESTOP_PIN = 2;
static const uint8_t KB_DRV = 6;
static const uint8_t TRIAC_DRV = 7; // stays LOW
static const uint8_t HTR_EN = 8;    // with E_STOP, the supply of both relays
static const uint8_t TC1_CS = 10;
static const uint8_t TC2_CS = A0;

// A6 is the relays' supply, about 467 counts at 12 V (README, Firmware status).
static const int RELAYS_MIN = 300, RELAYS_MAX = 650, RELAYS_OFF = 60;
static const unsigned long SETTLE_MS = 100; // after HTR_EN changes
// In a stop HTR_EN and KB_DRV stay as they are for this long, to show what the
// hardware does alone.
static const unsigned long PROOF_MS = 500;
static const unsigned long PRINT_MS = 1000;
static const unsigned long RX_IDLE_MS = 100;

static bsc::EStop estop(ESTOP_PIN, bsc::EStop::NoPullUp);
static bsc::StatusLed statusLed;
static volatile bool stopEdge = false; // D2 has changed since the last pass

enum Fault : uint8_t
{
    NONE,
    LOST, // A6 fell while HTR_EN was HIGH
    A6_HIGH
};
static Fault fault = NONE; // the last one, until the next 1
static int proofA6 = -1;   // at the end of the proof in this stop, if there was one

static void relaysOff()
{
    digitalWrite(HTR_EN, LOW);
    digitalWrite(KB_DRV, LOW);
}

// The hardware holds the relays open only as long as the stop lasts, and that can be
// shorter than a pass. So the end of the stop switches them off here, not in loop().
static void onStopChange()
{
    stopEdge = true;
    if (digitalRead(ESTOP_PIN) == HIGH)
        relaysOff();
}

// Not if a stop has come since the pass began. One that comes later is seen by
// onStopChange() as soon as interrupts are on again.
static void relaysOn()
{
    noInterrupts();
    if (!stopEdge)
    {
        digitalWrite(KB_DRV, HIGH);
        digitalWrite(HTR_EN, HIGH);
    }
    interrupts();
}

static int convert(uint8_t mux)
{
    ADMUX = _BV(REFS0) | mux; // against +5V
    ADCSRA |= _BV(ADSC);
    while (ADCSRA & _BV(ADSC))
    {
    }
    return ADC;
}

// The 0 V channel before each reading takes the charge out of the sampling capacitor, so
// that a pin with an open joint does not read as a good supply.
static int readA6()
{
    int counts = 0;
    for (uint8_t i = 0; i < 4; i++)
    {
        convert(0x0F);
        counts = convert(6);
    }
    return counts;
}

static uint32_t readConverter(uint8_t cs)
{
    digitalWrite(cs, LOW);
    const uint16_t high = SPI.transfer16(0);
    const uint16_t low = SPI.transfer16(0);
    digitalWrite(cs, HIGH);
    return (uint32_t)high << 16 | low;
}

// The line that goes out, as far as the transmit buffer has room, so printing never waits.
static struct Line : Print
{
    char text[128];
    uint8_t len = 0, sent = 0;
    using Print::write;
    size_t write(uint8_t c) override
    {
        if (len == sizeof text)
            return 0;
        text[len++] = c;
        return 1;
    }
} line;

// MAX31855K: bits 31 to 18 are the temperature in 0.25 °C, signed, and bits 2 to 0 the
// faults. Bits 17 and 3 are always 0. R3 holds SO low, so a missing chip reads 0.
static void printConverter(uint32_t word)
{
    if (word == 0 || (word & 0x00020008))
    {
        line.print(F("no converter"));
        return;
    }
    line.print(((int16_t)(word >> 16) >> 2) * 0.25);
    line.print(F(" fault="));
    line.print((uint8_t)(word & 7));
}

static void formatState(int a6, bool stopped)
{
    line.len = line.sent = 0;
    line.print(F("D2="));
    line.print(digitalRead(ESTOP_PIN));
    line.print(F(" D8="));
    line.print(digitalRead(HTR_EN));
    line.print(F(" D6="));
    line.print(digitalRead(KB_DRV));
    line.print(F(" A6="));
    line.print(a6);
    line.print(F(" TC1="));
    printConverter(readConverter(TC1_CS));
    line.print(F(" TC2="));
    printConverter(readConverter(TC2_CS));
    if (stopped)
        line.print(F(" STOP"));
    if (stopped && proofA6 >= 0)
    {
        line.print(F(" (with D8=1: A6="));
        line.print(proofA6);
        line.print(')');
    }
    if (fault != NONE)
        line.print(fault == LOST ? F(" 12V LOST") : F(" A6 HIGH"));
    line.println();
}

static void outputAt(uint8_t pin, uint8_t level)
{
    digitalWrite(pin, level);
    pinMode(pin, OUTPUT);
}

void setup()
{
    // The flag of a watchdog reset keeps the watchdog on, at 16 ms, whatever
    // wdt_disable() does. Without a bootloader nothing else clears it.
    MCUSR = 0;
    wdt_disable();
    outputAt(HTR_EN, LOW);
    outputAt(KB_DRV, LOW);
    outputAt(TRIAC_DRV, LOW);
    outputAt(TC1_CS, HIGH);
    outputAt(TC2_CS, HIGH);
    estop.begin();
    statusLed.begin();
    statusLed.set(bsc::StatusLed::Boot);
    SPI.begin();
    SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0)); // for good
    Serial.begin(115200);
    Serial.println(F("RLHT G3 bench sketch: 12 V ONLY, NEVER MAINS. 1 = close, 0 or x = open"));
    bsc::bootWait(estop, 1000, [](bsc::EStop::Event) {}); // nothing is on yet
    attachInterrupt(digitalPinToInterrupt(ESTOP_PIN), onStopChange, CHANGE);
    wdt_enable(WDTO_1S);
}

void loop()
{
    wdt_reset();
    const unsigned long now = millis();

    noInterrupts();
    const bool edge = stopEdge;
    stopEdge = false;
    interrupts();
    const bsc::EStop::Event event = estop.update(edge || digitalRead(ESTOP_PIN) == LOW, now);
    const bool stopped = estop.asserted();
    const int a6 = readA6();

    static unsigned long stopAt = 0;
    static bool proof = false; // a stop has come, and HTR_EN is still as it was
    if (event == bsc::EStop::Pressed)
    {
        stopAt = now;
        proof = true;
        proofA6 = -1;
    }
    if (proof && (digitalRead(ESTOP_PIN) == HIGH || now - stopAt >= PROOF_MS))
    {
        proof = false;
        if (digitalRead(HTR_EN) == HIGH)
            proofA6 = a6;
        relaysOff();
    }

    // What A6 can say depends on HTR_EN: with it LOW, or in a stop, there is no supply to
    // see. So a lost 12 V shows only while the relays are to be closed.
    static unsigned long changedAt = 0;
    static bool wasOn = false;
    const bool on = digitalRead(HTR_EN) == HIGH;
    if (on != wasOn)
        changedAt = now;
    wasOn = on;
    const bool settled = now - changedAt >= SETTLE_MS;
    const bool lost = on && !stopped && settled && a6 < RELAYS_MIN;
    const bool high = a6 > RELAYS_MAX || (!on && settled && a6 > RELAYS_OFF);
    if (lost || high)
    {
        relaysOff();
        fault = lost ? LOST : A6_HIGH;
    }
    statusLed.set(bsc::StatusLed::stateFor(stopped, fault != NONE));

    static unsigned long lastPrint = 0, lastRx = 0;
    static bool wasHeld = true; // so that nothing sent before the start counts
    static bool flood = false;
    const bool held = stopped || lost || high;
    int n = Serial.available();
    // A full buffer may have lost an x.
    if (n >= SERIAL_RX_BUFFER_SIZE - 1)
    {
        relaysOff();
        flood = true;
    }
    if (n)
        lastRx = now;
    else if (now - lastRx >= RX_IDLE_MS)
        flood = false;
    // What came before the end of a stop, of a fault or of a flood closes nothing, whether
    // it has been read or not. Only what opens counts.
    const bool dropOn = held || wasHeld || flood;
    wasHeld = held;
    for (n = dropOn ? n : min(n, 1); n > 0; n--)
    {
        const char c = Serial.read();
        if (c == '0' || c == 'x')
            relaysOff();
        else if (c == '1' && !dropOn && !on)
        {
            // Only after A6 has shown that the supply is off: an open joint there does not
            // follow HTR_EN.
            if (!settled)
                continue;
            fault = NONE;
            relaysOn();
        }
        else
            continue;
        lastPrint = now - PRINT_MS;
    }

    if (line.sent == line.len && now - lastPrint >= PRINT_MS)
    {
        lastPrint = now;
        formatState(a6, stopped);
    }
    for (int room = Serial.availableForWrite(); room > 0 && line.sent < line.len; room--)
        Serial.write(line.text[line.sent++]);
}
