// Host stand-in for the AVR watchdog: does nothing.
#pragma once
#define WDTO_1S 6
// The reset flags, with WDRF set as after a watchdog reset: the watchdog can
// only be turned off once it is clear.
#include <stdint.h>
inline uint8_t host_mcusr = 0x08;
#define MCUSR host_mcusr
inline bool host_wdt_on = true;
inline void wdt_disable() { host_wdt_on = host_mcusr & 0x08; }
inline void wdt_enable(int) { host_wdt_on = true; }
inline void wdt_reset() {}
