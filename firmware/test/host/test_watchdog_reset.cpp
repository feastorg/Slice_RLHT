// After a watchdog reset the watchdog is off through the boot wait, even when
// no bootloader cleared the reset flag, and on again after it.
#include "host.h"
#include "globals.h"

void setup();
static bool sampled = false, onDuringBoot = false;

// Runs at the first interrupts() in setup(): the handler of the e-stop press,
// in the boot wait.
static void look()
{
    sampled = true;
    onDuringBoot = host_wdt_on;
}

int main()
{
    host_estop_level = LOW;
    host_pending_irq = look;
    setup();
    host_check("the watchdog is off in the boot wait", sampled && !onDuringBoot);
    host_check("and on after it", host_wdt_on);
    return host_finish();
}
