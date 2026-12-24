// Heater 2 without a setpoint or an on-time since the start, while heater 1 warms
// its thermocouple: that is no welded relay. Once heater 1 is off it is checked.
#include "host.h"
#include "globals.h"
#include "config.h"
#include <bread/rlht_ops.h>

void setup();
void loop();

static double t = 22;
// One heater of 400 C and 20 min; both thermocouples read it.
static void run(double seconds, bool welded = false)
{
    for (double s = 0; s < seconds && !heaterFaults; s += 0.3)
    {
        const double share = welded ? 1 : slice.relayHeater1.relayOnTime / slice.relayHeater1.relayPeriod;
        t += 0.3 * (share * 400 - (t - 22)) / 1200;
        host_tc1_celsius = (float)(22 + (t - 22) / 5); // the water that heater 1 controls
        host_tc2_celsius = (float)t;                   // the pad
        host_now += THERMO_UPDATE_TIME_MS;
        loop();
    }
}

int main()
{
    setup();
    loop();
    heatupHours1 = 0;
    slice.relayHeater1.Kp = 100;
    slice.relayHeater1.Ki = 1;
    slice.relayHeater1.setpointTemperature = 45;
    run(4 * 3600);
    host_check("TC2 on the pad, TC1 in the water: no fault", heaterFaults == 0 && t > 120);
    slice.relayHeater1.setpointTemperature = 0;
    run(3 * 3600);
    slice.relayHeater1.thermocoupleSelect = 2; // both on TC2
    tcSelectChanged1 = true;
    slice.relayHeater1.setpointTemperature = 200;
    run(3 * 3600);
    host_check("both on TC2: no fault", heaterFaults == 0 && t > 190);
    slice.relayHeater1.setpointTemperature = 0;
    run(4 * 3600);
    host_check("nor after it", heaterFaults == 0 && t < 40);
    slice.relayHeater1.thermocoupleSelect = 1;
    run(3600, true);
#if (RLHT_RELAY_COUNT >= 2)
    host_check("then heater 2 is checked", heaterFaults == RLHT_FAULT_H2_OVERTEMP);
#else
    host_check("gen1 has no heater 2 to check", !(heaterFaults & RLHT_FAULT_H2_OVERTEMP));
#endif
    return host_finish();
}
