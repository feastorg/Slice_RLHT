"""rlht0 bench for Slice_RLHT #99: PID gains in percent of the relay period.

Usage: rlht_pct_bench.py HEATER TC [CAP_S]
  HEATER  1 or 2: the relay output that drives the heater
  TC      1 or 2: the thermocouple that heater is controlled on
  CAP_S   longest time at full output in step 4 (default 600)

Steps, on HEATER only (the other heater's setpoint stays 0):
  S1 period 10000 ms, SET_PID_PCT kp 25.50 %/C: expect on = 2550 ms/C x error
  S2 period 1000 ms, same gains (8 s, for the relay): expect 255 ms/C x error
  S3 period 10000 ms, SET_PID x1000 kp 25500 (25.5 ms/C): expect 25.5 ms/C x error
  S4 period 10000 ms, SET_PID_PCT ki 50.00 %/(C s) only: on rises to the
     period and comes down once the temperature passes the setpoint

HEATER is first set to control on TC with SET_TC_SELECT (a board fresh from
reset uses TC1 for heater 1). The setpoint is that TC's reading at the start
plus 3.0 C. Any exit, normal or not, sets both setpoints 0 and the board to
open loop at duty 0. A reading over setpoint + 5 C, or over 40 C, aborts at
once. The other TC is logged alongside.
"""

import os
import sys
import time

from bread_crumbs_contracts import rlht_ops as r
from bread_crumbs_contracts.bread_caps import bread_caps_parse_payload
from bread_crumbs_contracts.bread_faults import bread_faults_parse_payload
from crumbs_i2c import Controller, LinuxBus, Message

ADDR = int(os.environ.get("RLHT_ADDR", "0x13"), 0)
BREAD_OP_GET_CAPS = 0x7F
BREAD_OP_GET_FAULTS = 0x7A
HEATER = int(sys.argv[1])
TC = int(sys.argv[2])
CAP_S = float(sys.argv[3]) if len(sys.argv) > 3 else 600.0
RISE_C = 3.0
ABORT_OVER_C = 5.0
ABORT_ABS_C = 40.0
POLL_S = 0.5
T0 = time.monotonic()


class Abort(Exception):
    pass


def stamp():
    return f"{time.strftime('%H:%M:%S')} {time.monotonic() - T0:7.2f}"


def send(c, opcode, payload):
    c.send(ADDR, Message(type_id=r.RLHT_TYPE_ID, opcode=opcode, data=payload))
    time.sleep(0.01)
    a = c.read_ack(ADDR)
    print(f"{stamp()} sent 0x{opcode:02X} {payload.hex()} -> ack {a}", flush=True)
    if a.status != 1:
        raise Abort(f"opcode 0x{opcode:02X} refused: {a}")
    return a


def get_state(c):
    return r.rlht_parse_state_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=r.RLHT_OP_GET_STATE).data)


def temp_c(s, tc=None):
    v = s.t1_deci_c if (tc or TC) == 1 else s.t2_deci_c
    return None if v == -32768 else v / 10.0


def other_c(s):
    t = temp_c(s, 2 if TC == 1 else 1)
    return "nan" if t is None else f"{t:.2f}"


def on_ms(s):
    return s.on1_ms if HEATER == 1 else s.on2_ms


def pair(v, other=0):
    return (v, other) if HEATER == 1 else (other, v)


def gains(kp, ki, kd):
    return (kp, ki, kd, 0, 0, 0) if HEATER == 1 else (0, 0, 0, kp, ki, kd)


def log(c, label, seconds, sp_c, expect_ms_per_c, until=None):
    """Poll state; print t, temperature, error, on-time and the expectation."""
    print(f"{stamp()} == {label}: {seconds:.0f} s max", flush=True)
    print(f"stamp t TC{TC}_C err_C on_ms expect_ms flags other_TC_C", flush=True)
    end = time.monotonic() + seconds
    rows = []
    while time.monotonic() < end:
        s = get_state(c)
        t = temp_c(s)
        if t is None:
            print(f"{stamp()} NaN on TC{TC}", flush=True)
        else:
            err = sp_c - t
            exp = "-" if expect_ms_per_c is None else f"{max(0.0, expect_ms_per_c * err):.0f}"
            print(f"{stamp()} {t:6.2f} {err:6.2f} {on_ms(s):6d} {exp:>6} {s.flags} {other_c(s)}", flush=True)
            rows.append((t, err, on_ms(s)))
            limit = min(sp_c + ABORT_OVER_C, ABORT_ABS_C)
            if t > limit:
                raise Abort(f"TC{TC} {t:.2f} C is over the abort limit {limit:.2f} C")
            if until is not None and until(rows):
                print(f"{stamp()} stop condition met", flush=True)
                break
        time.sleep(POLL_S)
    return rows


def safe(c):
    for opcode, payload in (
        (r.RLHT_OP_SET_SETPOINTS, r.rlht_send_set_setpoints(0, 0)),
        (r.RLHT_OP_SET_MODE, r.rlht_send_set_mode(r.RLHT_MODE_OPEN_LOOP)),
        (r.RLHT_OP_SET_OPEN_DUTY, r.rlht_send_set_open_duty(0, 0)),
    ):
        try:
            send(c, opcode, payload)
        except Exception as e:  # keep going: each step makes it safer
            print(f"{stamp()} safe step failed: {e}", flush=True)
    s = get_state(c)
    print(f"{stamp()} final {s}", flush=True)
    f = bread_faults_parse_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=BREAD_OP_GET_FAULTS).data)
    print(f"{stamp()} faults {f}", flush=True)


def s4_done(rows):
    # passed the setpoint, and the on-time has come down from the period
    return len(rows) > 4 and rows[-1][1] < 0 and rows[-1][2] < 9000


with LinuxBus("/dev/i2c-1") as bus:
    c = Controller(bus)
    try:
        caps = bread_caps_parse_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=BREAD_OP_GET_CAPS).data)
        print(f"{stamp()} caps level={caps.level} flags={caps.flags:#06x} pid_percent={bool(caps.flags & r.RLHT_CAP_PID_PERCENT)}", flush=True)
        if not caps.flags & r.RLHT_CAP_PID_PERCENT:
            raise Abort("RLHT_CAP_PID_PERCENT not advertised")
        other = 2 if TC == 1 else 1
        send(c, r.RLHT_OP_SET_TC_SELECT, r.rlht_send_set_tc_select(*((TC, other) if HEATER == 1 else (other, TC))))
        s = get_state(c)
        print(f"{stamp()} start {s}", flush=True)
        if (s.tc1 if HEATER == 1 else s.tc2) != TC:
            raise Abort(f"heater {HEATER} is not on TC{TC}: tc1={s.tc1} tc2={s.tc2}")
        t = temp_c(s)
        if t is None:
            raise Abort(f"TC{TC} reads NaN")
        sp_c = round(t + RISE_C, 1)
        sp_deci = int(round(sp_c * 10))
        print(f"{stamp()} heater {HEATER} on TC{TC}: start {t:.2f} C, setpoint {sp_c:.1f} C", flush=True)

        # S1
        send(c, r.RLHT_OP_SET_MODE, r.rlht_send_set_mode(r.RLHT_MODE_CLOSED_LOOP))
        send(c, r.RLHT_OP_SET_PERIODS, r.rlht_send_set_periods(*pair(10000, 10000)))
        send(c, r.RLHT_OP_SET_PID_PCT, r.rlht_send_set_pid_pct(*gains(2550, 0, 0)))
        send(c, r.RLHT_OP_SET_SETPOINTS, r.rlht_send_set_setpoints(*pair(sp_deci)))
        log(c, "S1 period 10000, kp 25.50 %/C", 30, sp_c, 2550.0)
        # S2
        send(c, r.RLHT_OP_SET_PERIODS, r.rlht_send_set_periods(*pair(1000, 10000)))
        log(c, "S2 period 1000, kp 25.50 %/C", 8, sp_c, 255.0)
        # S3
        send(c, r.RLHT_OP_SET_PERIODS, r.rlht_send_set_periods(*pair(10000, 10000)))
        send(c, r.RLHT_OP_SET_PID, r.rlht_send_set_pid_x1000(*gains(25500, 0, 0)))
        log(c, "S3 period 10000, SET_PID kp 25.5 ms/C", 20, sp_c, 25.5)
        # S4
        send(c, r.RLHT_OP_SET_PID_PCT, r.rlht_send_set_pid_pct(*gains(0, 5000, 0)))
        log(c, "S4 period 10000, ki 50.00 %/(C s) only", CAP_S, sp_c, None, until=s4_done)
        log(c, "S4 after the stop condition", 30, sp_c, None)
    except Abort as e:
        print(f"{stamp()} ABORT: {e}", flush=True)
    finally:
        safe(c)
        print(f"{stamp()} DONE", flush=True)
