// A full receive buffer may have lost bytes, and what is left can join up into
// a command that was never sent: both heaters go off, and nothing is used until
// the line has been idle for 100 ms.
#include "host.h"
#include "globals.h"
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
    return host_finish();
}
