// A full receive buffer may have lost bytes, and what is left can join up into
// a command that was never sent: both heaters go off, and only an off is used until
// the line has been idle for 100 ms.
#include "host.h"
#include "globals.h"
#include <bread/rlht_ops.h>
#include <string>

void setup();
void loop();

static bool printed(const char *what) { return Serial.out.find(what) != std::string::npos; }
static void serial(const char *line)
{
    Serial.out.clear();
    Serial.in += line;
    Serial.in += "\n";
    loop();
}
// millis() moves 1 ms per loop pass, which reads the e-stop once.
static void passes(int n)
{
    while (n--)
        loop();
}

// 200 C over I2C while serial input is dropped, and then `rest` 25 ms later.
static void heatI2c()
{
    const uint8_t mode = 0, sp[4] = {0xD0, 0x07, 0xD0, 0x07};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_MODE, &mode, 1);
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_SETPOINTS, sp, 4);
}
static bool both(double a, double b)
{
    return slice.relayHeater1.setpointTemperature == a && slice.relayHeater2.setpointTemperature == b;
}
static void offWhileDropping()
{
    struct { std::string in; double sp1, sp2; } rows[] = {
        {"OFF\n", 0, 0}, {"off\r\n", 0, 0}, {"R1TEMP=0\n", 0, 200}, {"R2TEMP=0\n", 200, 0}, {"R1TEMP=3OFF\n", 0, 0},
        {"R1TEMP=90\nR1TEMP=0\nR2TEMP=90\n", 0, 200}, {"R1TEMP=0\nR2TEMP=0\n", 0, 0}, {"OFF", 0, 0}, // no line end
        {std::string("OFF\0\n", 5), 0, 0}, {std::string(50, 'x') + "OFF\n", 0, 0},
        {"R1TEMP=90\n", 200, 200}, {"OFF 1\n", 200, 200}, {"OFFR1TEMP=90\n", 200, 200}, {"MODE=1\n", 200, 200},
        {"R1TEMP=\n0\n", 200, 200}, {"HELP\nR1KP=9\nWDOG=50\n", 200, 200}};
    for (const auto &r : rows)
    {
        passes(200);
        serial("R1KP=1");
        Serial.in = std::string(63, 'x');
        loop();
        heatI2c();
        host_check("I2C heats while input is dropped", both(200, 200));
        passes(25);
        Serial.out.clear();
        Serial.in = r.in;
        passes(3);
        if (r.in.back() != '\n')
            passes(110);
        const bool off = r.sp1 == 0 || r.sp2 == 0;
        host_check(r.in.c_str(), both(r.sp1, r.sp2) && Serial.out.empty() == !off && slice.mode == CLOSED_LOOP &&
                                     slice.relayHeater1.Kp == 1 && commandWatchdog.timeoutMs() == 0);
    }
    // In two parts, and an off does not end the drop.
    passes(200);
    Serial.in = std::string(63, 'x');
    loop();
    heatI2c();
    Serial.in = "\nO";
    passes(50);
    Serial.in = "FF\nR1TEMP=90\n";
    passes(3);
    host_check("an OFF in two parts, and what follows is dropped", both(0, 0));
    // The buffer fills up again: what was lost may have been an off.
    heatI2c();
    Serial.out.clear();
    Serial.in = std::string(63, 'x');
    loop();
    host_check("a second overrun turns both off again", both(0, 0) && Serial.out.empty());
    // During a hold it says why it does nothing.
    host_estop_level = LOW;
    loop();
    Serial.in = "\nOFF\n";
    passes(3);
    host_check("OFF during a stop, while input is dropped", printed("Ignored: e-stop held") && estopInput.asserted());
    host_estop_level = HIGH;
    passes(200);
    serial("R1TEMP=30");
    host_check("then lines count again", both(30, 0));
    // An off out of dropped input does not feed the command watchdog.
    serial("WDOG=300");
    Serial.in = std::string(63, 'x');
    loop();
    for (int i = 0; i < 8; i++)
    {
        passes(50);
        Serial.in = "\nOFF\n";
    }
    host_check("an off while input is dropped does not feed the watchdog", commandWatchdog.tripped());
}

int main()
{
    setup();
    loop();
    serial("MODE=OPEN_LOOP");
    serial("R1TIME=1000");
    serial("R1PERIOD=1000");
    passes(20);
    host_check("relay 1 is on", host_pin_level[RELAY1] == HIGH);

    Serial.in = std::string(62, '\n');
    passes(62);
    host_check("62 bytes waiting change nothing",
               host_pin_level[RELAY1] == HIGH && slice.relayHeater1.relayOnTime == 1000 && Serial.in.empty());

    Serial.in = "R1TIME=9"; // half a line in hand
    loop();
    Serial.out.clear();
    Serial.in = "R1TIME=900\n" + std::string(52, '\n');
    loop();
    host_check("63 bytes turn relay 1 off", host_pin_level[RELAY1] == LOW);
    host_check("and are reported", printed("ERR: OVERRUN, heaters off"));
    host_check("and are dropped", Serial.in.empty() && slice.relayHeater1.relayOnTime == 0);
    loop();
    host_check("the last snapshot does not turn it on again", host_pin_level[RELAY1] == LOW);

    Serial.out.clear();
    for (int i = 0; i < 6; i++)
    {
        Serial.in = "R1TIME=900\n";
        passes(95);
    }
    host_check("nothing is taken until the line has been idle",
               slice.relayHeater1.relayOnTime == 0 && Serial.out.empty() && host_pin_level[RELAY1] == LOW);

    // I2C has lost nothing: SET_OPEN_DUTY 50 % on heater 1.
    Serial.in = "R1TIME=900\n";
    loop();
    const uint8_t duty[2] = {50, 0};
    host_send(RLHT_TYPE_ID, RLHT_OP_SET_OPEN_DUTY, duty, 2);
    host_check("an I2C duty still applies", slice.relayHeater1.relayOnTime == 500);

    passes(110);
    serial("00");
    host_check("the rest of the half line is no command", printed("Invalid cmd!") && slice.relayHeater1.relayOnTime == 500);
    serial("R1TIME=800");
    host_check("a command after the idle time applies", slice.relayHeater1.relayOnTime == 800);
    Serial.in = "R1TIME=" + std::string(50, '0'); // in two parts, each short of 63
    loop();
    serial("0000000000700");
    host_check("a line over 63 characters is refused",
               printed("ERR: line too long") && slice.relayHeater1.relayOnTime == 800);

    // Closed loop: the setpoint goes to 0 and the PID starts again from 0.
    serial("MODE=CLOSED_LOOP");
    serial("R1KP=65");
    serial("R1TEMP=100");
    passes(700);
    host_check("closed loop heats", slice.relayHeater1.relayOnTime > 0);
    Serial.in = std::string(70, 'x');
    loop();
    host_check("63 bytes set the setpoint to 0", slice.relayHeater1.setpointTemperature == 0 && slice.relayHeater1.relayOnTime == 0);
    passes(400);
    host_check("and it stays off", host_pin_level[RELAY1] == LOW && slice.relayHeater1.relayOnTime == 0);
    host_check("the mode stays", slice.mode == CLOSED_LOOP && heaterFaults == 0 && !commandWatchdog.tripped());
    // An e-stop that ends while bytes are still being dropped does not make the
    // first line after them an old one.
    (void)host_read_ack();
    Serial.in = std::string(63, 'x');
    host_estop_level = LOW;
    for (int i = 0; i < 120; i++)
    {
        if (i == 60)
            host_estop_level = HIGH;
        Serial.in += "R1TIME=500\n";
        host_now++;
        loop();
    }
    host_check("nothing dropped is acted on", slice.relayHeater1.relayOnTime == 0);
    for (int i = 0; i < 200; i++)
    {
        host_now++;
        loop();
    }
    slice.mode = CLOSED_LOOP;
    Serial.out.clear();
    Serial.in += "R1TEMP=40\n";
    host_now++;
    loop();
    host_check("the first line after the drop counts", slice.relayHeater1.setpointTemperature == 40 &&
                                                          Serial.out.find("STALE") == std::string::npos);
    offWhileDropping();
    return host_finish();
}
