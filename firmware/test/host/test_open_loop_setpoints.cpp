// Entering open loop zeroes both setpoints (#94). Open loop refuses
// SET_SETPOINTS (#47), so a setpoint kept from closed loop could not be
// cleared there, and heated at the next switch back to closed loop. Covers
// SET_MODE and serial MODE=.
#include "host.h"
#include "globals.h"
#include "config_hardware.h"
#include <bread/rlht_ops.h>
#include <string>

void setup();
void loop();

static void send_setpoints(int16_t a, int16_t b)
{
    const uint8_t p[4] = {(uint8_t)(a & 0xFF), (uint8_t)((uint16_t)a >> 8), (uint8_t)(b & 0xFF),
                          (uint8_t)((uint16_t)b >> 8)};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_SETPOINTS, p, 4);
}

static void send_mode(uint8_t m) { host_send(RLHT_TYPE_ID, RLHT_OP_SET_MODE, &m, 1); }

static void serial(const char *line)
{
    Serial.out.clear();
    Serial.in += line;
    Serial.in += "\n";
    loop();
}

static void run_ms(unsigned long ms)
{
    const unsigned long end = host_now + ms;
    while (host_now < end)
    {
        loop();
        host_now += 10;
    }
}

// Passes in closed loop with relay 1 or relay 2 on, over ms.
static int heated_passes(unsigned long ms)
{
    int on = 0;
    const unsigned long end = host_now + ms;
    while (host_now < end)
    {
        loop();
        host_now += 10;
        bool heating = host_pin_level[RELAY1] == HIGH;
#ifdef RELAY2
        heating = heating || host_pin_level[RELAY2] == HIGH;
#endif
        on += heating;
    }
    return on;
}

static bool setpoints_are(double sp1, double sp2)
{
    return slice.relayHeater1.setpointTemperature == sp1 && slice.relayHeater2.setpointTemperature == sp2;
}

int main()
{
    host_tc1_celsius = 20.0f;
    host_tc2_celsius = 20.0f;
    setup();
    loop();

    // SET_MODE. Boots in closed loop.
    send_setpoints(800, 800);
    host_check("80.0 C applied in closed loop",
               host_read_ack().status == CRUMBS_ACK_APPLIED && setpoints_are(80.0, 80.0));
    run_ms(500);
    send_mode(RLHT_MODE_OPEN_LOOP);
    host_check("SET_MODE open loop is applied", host_read_ack().status == CRUMBS_ACK_APPLIED);
    host_check("entering open loop through SET_MODE zeroes both setpoints", setpoints_are(0.0, 0.0));
    run_ms(1000);
    send_mode(RLHT_MODE_CLOSED_LOOP);
    (void)host_read_ack();
    host_check("back in closed loop with no new setpoint, nothing heats", heated_passes(5000) == 0);

    // Serial MODE=.
    serial("R1TEMP=80");
    serial("R2TEMP=80");
    host_check("R1TEMP=80 and R2TEMP=80 store 80.0 C in closed loop", setpoints_are(80.0, 80.0));
    run_ms(500);
    serial("MODE=OPEN_LOOP");
    host_check("entering open loop through serial MODE= zeroes both setpoints", setpoints_are(0.0, 0.0));
    run_ms(1000);
    serial("MODE=CLOSED_LOOP");
    host_check("back in closed loop after serial MODE=, nothing heats", heated_passes(5000) == 0);

    // Already in open loop: a repeated SET_MODE open loop changes nothing.
    send_mode(RLHT_MODE_OPEN_LOOP);
    (void)host_read_ack();
    send_mode(RLHT_MODE_OPEN_LOOP);
    host_check("SET_MODE open loop while in open loop is applied", host_read_ack().status == CRUMBS_ACK_APPLIED);
    host_check("and the setpoints stay 0", setpoints_are(0.0, 0.0));

    return host_finish();
}
