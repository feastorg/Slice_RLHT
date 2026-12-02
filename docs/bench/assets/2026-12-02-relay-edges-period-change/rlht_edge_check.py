"""rlht0 check for Slice_RLHT #104 and #106, on heater 1 controlled on TC2 (pad).

Setup: SET_TC_SELECT(2, 1), SET_PERIODS 10000, SET_PID_PCT kp 50.00 ki 0.50
(5000, 50), closed loop, setpoint SP_C (default 30.0).
  A  poll GET_STATE as fast as the bus allows for A_S (180 s); log every poll.
     Count relay-1 on and off edges, and the on edges in each 10 s period.
  B  holding: SET_PERIODS(10000, 10000), unchanged; poll 30 s. on1 should not
     drop (#106: an unchanged period is left alone).
  C  SET_PERIODS(5000, 10000) for 60 s, then back to 10000 for 90 s. on1
     restarts from 0 and recovers, with no jump toward full (#106).
Aborts: pad or water over 45 C, any fault, a refused frame, a signal.
Any exit: setpoints 0, open loop, duty 0.
Usage: rlht_edge_check.py [SP_C] [--no-c]
"""

import os
import signal
import sys
import time

from bread_crumbs_contracts import rlht_ops as r
from bread_crumbs_contracts.bread_caps import bread_caps_parse_payload
from bread_crumbs_contracts.bread_faults import bread_faults_parse_payload
from crumbs_i2c import Controller, LinuxBus, Message

ADDR = int(os.environ.get("RLHT_ADDR", "0x13"), 0)
BREAD_OP_GET_CAPS = 0x7F
BREAD_OP_GET_FAULTS = 0x7A
args = [a for a in sys.argv[1:] if not a.startswith("--")]
SP_C = float(args[0]) if args else 30.0
RUN_C = "--no-c" not in sys.argv
A_S = 180.0
ABORT_C = 45.0
T0 = time.monotonic()


class Abort(Exception):
    pass


def on_signal(signum, _frame):
    raise Abort(f"signal {signum}")


signal.signal(signal.SIGTERM, on_signal)
signal.signal(signal.SIGINT, on_signal)


def now():
    return time.monotonic() - T0


def out(line):
    print(f"{time.strftime('%H:%M:%S')} {now():9.3f} {line}", flush=True)


def send(c, opcode, payload):
    c.send(ADDR, Message(type_id=r.RLHT_TYPE_ID, opcode=opcode, data=payload))
    time.sleep(0.01)
    a = c.read_ack(ADDR)
    out(f"sent 0x{opcode:02X} {payload.hex()} -> status {a.status} reason {a.reason}")
    if a.status != 1:
        raise Abort(f"opcode 0x{opcode:02X} refused: {a}")


def faults(c):
    return bread_faults_parse_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=BREAD_OP_GET_FAULTS).data).faults


def heater_off(c):
    send(c, r.RLHT_OP_SET_SETPOINTS, r.rlht_send_set_setpoints(0, 0))
    send(c, r.RLHT_OP_SET_MODE, r.rlht_send_set_mode(r.RLHT_MODE_OPEN_LOOP))
    send(c, r.RLHT_OP_SET_OPEN_DUTY, r.rlht_send_set_open_duty(0, 0))


def run(c, label, seconds, sleep_s=0.0):
    """Poll for `seconds`; log every poll; return [(t, pad, water, on1, period1, relay)]."""
    rows = []
    end = now() + seconds
    n = 0
    while now() < end:
        s = r.rlht_parse_state_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=r.RLHT_OP_GET_STATE).data)
        pad = None if s.t2_deci_c == -32768 else s.t2_deci_c / 10.0
        water = None if s.t1_deci_c == -32768 else s.t1_deci_c / 10.0
        relay = 1 if s.flags & r.RLHT_FLAG_RELAY1_ON else 0
        t = now()
        print(f"LOG {label} {t:9.3f} pad={pad} water={water} on1={s.on1_ms} p1={s.period1_ms} relay1={relay} flags={s.flags}", flush=True)
        rows.append((t, pad, water, s.on1_ms, s.period1_ms, relay))
        if pad is None or water is None:
            raise Abort(f"NaN thermocouple: pad={pad} water={water}")
        if pad > ABORT_C or water > ABORT_C:
            raise Abort(f"over {ABORT_C} C: pad={pad} water={water}")
        if s.flags & r.RLHT_FLAG_FAULT:
            raise Abort(f"fault flag set: flags={s.flags}")
        n += 1
        if n % 200 == 0 and faults(c):
            raise Abort("fault latched")
        if sleep_s:
            time.sleep(sleep_s)
    return rows


def edges(rows):
    ons, offs = [], []
    for a, b in zip(rows, rows[1:]):
        if a[5] == 0 and b[5] == 1:
            ons.append(b[0])
        elif a[5] == 1 and b[5] == 0:
            offs.append(b[0])
    return ons, offs


def summarise_a(rows):
    ons, offs = edges(rows)
    gaps = [b[0] - a[0] for a, b in zip(rows, rows[1:])]
    span = rows[-1][0] - rows[0][0]
    on_gaps = [b - a for a, b in zip(ons, ons[1:])]
    off_gaps = [b - a for a, b in zip(offs, offs[1:])]
    # periods: windows starting at each on edge, 10 s long; edges inside each
    per_period = []
    for t in ons:
        n_on = sum(1 for x in ons if t <= x < t + 10.0)
        n_off = sum(1 for x in offs if t <= x < t + 10.0)
        per_period.append((n_on, n_off))
    out(f"SUMMARY A polls={len(rows)} span={span:.1f}s poll_median_ms={1000 * sorted(gaps)[len(gaps) // 2]:.1f} poll_max_ms={1000 * max(gaps):.1f}")
    out(f"SUMMARY A on_edges={len(ons)} off_edges={len(offs)} expected_periods={span / 10.0:.1f}")
    if on_gaps:
        out(f"SUMMARY A on-to-on s: min={min(on_gaps):.3f} max={max(on_gaps):.3f}")
    if off_gaps:
        out(f"SUMMARY A off-to-off s: min={min(off_gaps):.3f} max={max(off_gaps):.3f}")
    worst = max(per_period, default=(0, 0))
    out(f"SUMMARY A most edges in a 10 s window from an on edge: on={max((p[0] for p in per_period), default=0)} off={max((p[1] for p in per_period), default=0)}")
    pads = [x[1] for x in rows if x[0] >= rows[-1][0] - 60]
    out(f"SUMMARY A last 60 s pad min={min(pads):.2f} max={max(pads):.2f} mean={sum(pads) / len(pads):.2f}")
    return worst


def on1_trace(label, rows):
    # one line per distinct on1 value change, to show restarts and recovery
    last = None
    for t, pad, _, on1, p1, relay in rows:
        if on1 != last:
            out(f"TRACE {label} t={t:.2f} on1={on1} p1={p1} pad={pad}")
            last = on1


with LinuxBus("/dev/i2c-1") as bus:
    c = Controller(bus)
    try:
        caps = bread_caps_parse_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=BREAD_OP_GET_CAPS).data)
        out(f"caps level={caps.level} flags={caps.flags:#06x}")
        if not caps.flags & r.RLHT_CAP_PID_PERCENT:
            raise Abort("RLHT_CAP_PID_PERCENT not advertised")
        if faults(c):
            raise Abort("fault latched at start")
        heater_off(c)
        send(c, r.RLHT_OP_SET_TC_SELECT, r.rlht_send_set_tc_select(2, 1))
        send(c, r.RLHT_OP_SET_MODE, r.rlht_send_set_mode(r.RLHT_MODE_CLOSED_LOOP))
        send(c, r.RLHT_OP_SET_PERIODS, r.rlht_send_set_periods(10000, 10000))
        send(c, r.RLHT_OP_SET_PID_PCT, r.rlht_send_set_pid_pct(5000, 50, 0, 0, 0, 0))
        send(c, r.RLHT_OP_SET_SETPOINTS, r.rlht_send_set_setpoints(int(round(SP_C * 10)), 0))
        out(f"== A: setpoint {SP_C:.1f} C, fastest poll, {A_S:.0f} s")
        a_rows = run(c, "A", A_S)
        summarise_a(a_rows)

        before = run(c, "B0", 5.0, 0.1)
        out(f"== B: SET_PERIODS(10000, 10000), unchanged; on1 before {before[-1][3]}")
        send(c, r.RLHT_OP_SET_PERIODS, r.rlht_send_set_periods(10000, 10000))
        b_rows = run(c, "B", 30.0, 0.1)
        on1_trace("B0", before)
        on1_trace("B", b_rows)
        out(f"SUMMARY B on1 before={before[-1][3]} after: min={min(x[3] for x in b_rows)} first={b_rows[0][3]}")

        if RUN_C:
            out("== C1: SET_PERIODS(5000, 10000)")
            send(c, r.RLHT_OP_SET_PERIODS, r.rlht_send_set_periods(5000, 10000))
            c1 = run(c, "C1", 60.0, 0.1)
            on1_trace("C1", c1)
            out("== C2: SET_PERIODS(10000, 10000)")
            send(c, r.RLHT_OP_SET_PERIODS, r.rlht_send_set_periods(10000, 10000))
            c2 = run(c, "C2", 90.0, 0.1)
            on1_trace("C2", c2)
            for lab, rows in (("C1", c1), ("C2", c2)):
                p = rows[-1][4]
                out(f"SUMMARY {lab} period={p} on1 first={rows[0][3]} max={max(x[3] for x in rows)} max_frac={max(x[3] for x in rows) / p:.2f} last={rows[-1][3]} pad {min(x[1] for x in rows):.2f}-{max(x[1] for x in rows):.2f}")
    except Abort as e:
        out(f"ABORT: {e}")
    except Exception as e:
        out(f"ERROR: {type(e).__name__}: {e}")
    finally:
        try:
            heater_off(c)
        except Exception as e:
            out(f"heater_off failed: {e}")
        try:
            s = r.rlht_parse_state_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=r.RLHT_OP_GET_STATE).data)
            out(f"final {s} faults=0x{faults(c):02x}")
        except Exception as e:
            out(f"final read failed: {e}")
        out("DONE")
