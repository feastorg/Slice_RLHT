// Host stand-in for the Arduino core: the calls the firmware makes, no more.
// Time, pins and the serial port are defined in host.cpp.
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <string>
#include <type_traits>

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define DEC 10
#define HEX 16

unsigned long millis();
void noInterrupts();
void interrupts();
int digitalRead(uint8_t pin);
void digitalWrite(uint8_t pin, uint8_t val);
void pinMode(uint8_t pin, uint8_t mode);
inline void analogWrite(uint8_t, int) {}
inline int analogRead(uint8_t) { return 0; }

template <typename T, typename L, typename H>
inline T constrain(T x, L lo, H hi) { return x < lo ? lo : (x > hi ? hi : x); }
// As WMath.cpp defines it.
inline long map(long x, long in_min, long in_max, long out_min, long out_max)
{
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

typedef char __FlashStringHelper;
#define F(s) (s)
#define PSTR(s) (s)
#define PROGMEM
typedef const char *PGM_P;
#define strncmp_P strncmp
#define strncasecmp_P strncasecmp
#define strcasecmp_P strcasecmp
#define strlen_P strlen
#define strcmp_P strcmp
#define strcpy_P strcpy

// main.cpp includes <avr/wdt.h> only on AVR builds; host builds get it here.
#include <avr/wdt.h>

// Everything printed is appended to out, so a test can read the replies.
class Print
{
public:
    std::string out;
    void print(const char *s) { out += s; }
    void print(char c) { out += c; }
    void println(const char *s) { out += s; out += "\n"; }
    void println() { out += "\n"; }
    template <typename T> void print(T v) { out += std::to_string(v); }
    template <typename T> void println(T v) { out += std::to_string(v); out += "\n"; }
    // The second argument is a base for an integer (HEX is honoured) and a
    // digit count for a float (ignored).
    template <typename T> void print(T v, int base) { out += number(v, base); }
    template <typename T> void println(T v, int base) { out += number(v, base); out += "\n"; }

private:
    template <typename T> static std::string number(T v, int base)
    {
        if constexpr (std::is_integral<T>::value)
        {
            if (base == HEX)
            {
                char buf[24];
                snprintf(buf, sizeof buf, "%llX", (unsigned long long)v);
                return buf;
            }
        }
        (void)base;
        return std::to_string(v);
    }
};

// Bytes a test appends to in are what the firmware reads. The board's buffer
// holds 63 bytes; in is not limited.
#define SERIAL_RX_BUFFER_SIZE 64
class HardwareSerial : public Print
{
public:
    std::string in;
    void begin(unsigned long) {}
    // A byte can come right after the firmware asked: onAvailable may add it.
    void (*onAvailable)() = nullptr;
    int available()
    {
        const int n = (int)in.size();
        if (onAvailable)
            onAvailable();
        return n;
    }
    void (*onRead)() = nullptr;
    int read()
    {
        if (onRead)
            onRead();
        if (in.empty())
            return -1;
        int c = (unsigned char)in[0];
        in.erase(0, 1);
        return c;
    }
};
extern HardwareSerial Serial;

enum { A0 = 14, A1, A2, A3, A4, A5, A6, A7 };
