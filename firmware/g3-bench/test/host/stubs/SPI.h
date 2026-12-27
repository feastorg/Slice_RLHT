// Host stand-in for the SPI library: a test sees each byte and answers it.
#pragma once
#include <Arduino.h>
#define MSBFIRST 1
#define SPI_MODE0 0
struct SPISettings
{
    unsigned long clock;
    uint8_t order, mode;
    SPISettings(unsigned long c, uint8_t o, uint8_t m) : clock(c), order(o), mode(m) {}
};
inline uint8_t (*hostSpi)(uint8_t out) = nullptr;
inline unsigned long hostSpiClock = 0;
struct SPIClass
{
    void begin() {}
    void beginTransaction(SPISettings s) { hostSpiClock = s.order == MSBFIRST && s.mode == SPI_MODE0 ? s.clock : 0; }
    uint8_t transfer(uint8_t v) { return hostSpi(v); }
    uint16_t transfer16(uint16_t v)
    {
        const uint16_t high = transfer(v >> 8);
        return high << 8 | transfer(v & 0xFF);
    }
};
inline SPIClass SPI;
