"""rlht0 pad tuning sweep: SET_PID_PCT gains on heater 1, controlled on TC2 (pad).

Period 10000 ms, kd 0, polls every 0.5 s. Stages:
  1. P only, ki 0: kp 10, 25, 50 %/C, each a +5 C step from the pad's
     baseline, held 180 s.
  2. The stage-1 kp with the least ripple whose steady offset is within
     1 C (if none, the smallest offset), with ki 0.5, 2, 5 %/(C s), each
     the same +5 C step, held 180 s.
  3. The stage-2 pair that settled to +-0.5 C with the least overshoot +
     ripple (if none settled, the smallest offset), at setpoints 25, 30,
     35, 40 C, 180 s each, no cooling between.
Before each stage-1 and stage-2 run the heater is off (open loop, duty 0)
until the pad is within 1 C of the baseline, for at most COOL_MAX_S.

Metrics per hold, over its last 60 s unless noted: steady offset (setpoint
- mean pad), ripple (pad max - min), duty (mean on1 / period); overshoot
(max pad - setpoint over the whole hold); settling (first time after which
the pad stays within +-0.5 C to the end of the hold).

Aborts: pad or water above 45 C, any fault, any refused frame, a signal.
Any exit sets both setpoints 0, open loop and duty 0.
Log lines: "LOG" polls, "SUMMARY" per hold, "CHOICE" between stages.
"""

import os
import signal
import statistics
import time

from bread_crumbs_contracts import rlht_ops as r
from bread_crumbs_contracts.bread_caps import bread_caps_parse_payload
from bread_crumbs_contracts.bread_faults import bread_faults_parse_payload
from crumbs_i2c import Controller, LinuxBus, Message

ADDR = int(os.environ.get("RLHT_ADDR", "0x13"), 0)
BREAD_OP_GET_CAPS = 0x7F
BREAD_OP_GET_FAULTS = 0x7A
PERIOD_MS = 10000
POLL_S = 0.5
HOLD_S = 180.0
TAIL_S = 60.0
STEP_C = 5.0
COOL_BAND_C = 1.0
COOL_MAX_S = 600.0
ABORT_C = 45.0
KPS = (1000, 2500, 5000)  # x100: 10, 25, 50 %/C
KIS = (50, 200, 500)  # x100: 0.5, 2, 5 %/(C s)
RANGE_C = (25.0, 30.0, 35.0, 40.0)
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
    print(f"{time.strftime('%H:%M:%S')} {now():8.2f} {line}", flush=True)


def send(c, opcode, payload):
    c.send(ADDR, Message(type_id=r.RLHT_TYPE_ID, opcode=opcode, data=payload))
    time.sleep(0.01)
    a = c.read_ack(ADDR)
    out(f"sent 0x{opcode:02X} {payload.hex()} -> status {a.status} reason {a.reason}")
    if a.status != 1:
        raise Abort(f"opcode 0x{opcode:02X} refused: {a}")


def get_state(c):
    return r.rlht_parse_state_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=r.RLHT_OP_GET_STATE).data)


def get_faults(c):
    return bread_faults_parse_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=BREAD_OP_GET_FAULTS).data).faults


def temps(s):
    pad = None if s.t2_deci_c == -32768 else s.t2_deci_c / 10.0
    water = None if s.t1_deci_c == -32768 else s.t1_deci_c / 10.0
    return pad, water


def poll(c, label, sp_c, n):
    """One poll: log it, enforce the aborts, return (pad, water, on1)."""
    s = get_state(c)
    pad, water = temps(s)
    relay = 1 if s.flags & 0x02 else 0
    out(f"LOG {label} sp={sp_c:.1f} pad={pad} water={water} on1={s.on1_ms} relay1={relay} flags={s.flags}")
    if pad is None or water is None:
        raise Abort(f"NaN thermocouple: pad={pad} water={water}")
    if pad > ABORT_C or water > ABORT_C:
        raise Abort(f"over {ABORT_C} C: pad={pad} water={water}")
    if n % 10 == 0:
        f = get_faults(c)
        if f:
            raise Abort(f"fault 0x{f:02x}")
    return pad, water, s.on1_ms


def heater_off(c):
    send(c, r.RLHT_OP_SET_SETPOINTS, r.rlht_send_set_setpoints(0, 0))
    send(c, r.RLHT_OP_SET_MODE, r.rlht_send_set_mode(r.RLHT_MODE_OPEN_LOOP))
    send(c, r.RLHT_OP_SET_OPEN_DUTY, r.rlht_send_set_open_duty(0, 0))


def cool(c, baseline_c):
    heater_off(c)
    end = time.monotonic() + COOL_MAX_S
    n = 0
    while time.monotonic() < end:
        pad, _, _ = poll(c, "cool", 0.0, n)
        n += 1
        if pad <= baseline_c + COOL_BAND_C:
            out(f"cooled to {pad:.2f} C")
            return pad
        time.sleep(POLL_S)
    out(f"cool cap {COOL_MAX_S:.0f} s reached at {pad:.2f} C; going on")
    return pad


def hold(c, label, kp, ki, sp_c, set_mode=True):
    """Run one setpoint for HOLD_S and return its metrics."""
    if set_mode:
        send(c, r.RLHT_OP_SET_MODE, r.rlht_send_set_mode(r.RLHT_MODE_CLOSED_LOOP))
        send(c, r.RLHT_OP_SET_PERIODS, r.rlht_send_set_periods(PERIOD_MS, PERIOD_MS))
        send(c, r.RLHT_OP_SET_PID_PCT, r.rlht_send_set_pid_pct(kp, ki, 0, 0, 0, 0))
    send(c, r.RLHT_OP_SET_SETPOINTS, r.rlht_send_set_setpoints(int(round(sp_c * 10)), 0))
    start = now()
    rows = []
    n = 0
    while now() - start < HOLD_S:
        pad, water, on1 = poll(c, label, sp_c, n)
        rows.append((now() - start, pad, water, on1))
        n += 1
        time.sleep(POLL_S)
    tail = [x for x in rows if x[0] >= HOLD_S - TAIL_S]
    pads = [x[1] for x in tail]
    settle = None
    for i in range(len(rows)):
        if all(abs(x[1] - sp_c) <= 0.5 for x in rows[i:]):
            settle = rows[i][0]
            break
    m = {
        "label": label,
        "kp": kp / 100,
        "ki": ki / 100,
        "sp": sp_c,
        "start_pad": rows[0][1],
        "overshoot": max(x[1] for x in rows) - sp_c,
        "offset": sp_c - statistics.mean(pads),
        "ripple": max(pads) - min(pads),
        "duty": statistics.mean(x[3] for x in tail) / PERIOD_MS,
        "settle_s": settle,
        "water_end": rows[-1][2],
    }
    out(
        "SUMMARY {label} kp={kp:g} ki={ki:g} sp={sp:.1f} start={start_pad:.2f} "
        "overshoot={overshoot:+.2f} offset={offset:+.2f} ripple={ripple:.2f} duty={duty:.3f} "
        "settle_s={settle_s} water_end={water_end:.2f}".format(**m)
    )
    return m


with LinuxBus("/dev/i2c-1") as bus:
    c = Controller(bus)
    try:
        caps = bread_caps_parse_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=BREAD_OP_GET_CAPS).data)
        out(f"caps level={caps.level} flags={caps.flags:#06x}")
        if not caps.flags & r.RLHT_CAP_PID_PERCENT:
            raise Abort("RLHT_CAP_PID_PERCENT not advertised")
        if get_faults(c):
            raise Abort("fault latched at start")
        heater_off(c)
        send(c, r.RLHT_OP_SET_TC_SELECT, r.rlht_send_set_tc_select(2, 1))
        s = get_state(c)
        out(f"start {s}")
        if s.tc1 != 2:
            raise Abort(f"heater 1 is not on TC2: tc1={s.tc1}")
        baseline = temps(s)[0]
        out(f"baseline pad {baseline:.2f} C; step setpoint {baseline + STEP_C:.1f} C")

        p_runs = []
        for kp in KPS:
            cool(c, baseline)
            p_runs.append(hold(c, f"P_kp{kp // 100}", kp, 0, round(baseline + STEP_C, 1)))
        within = [m for m in p_runs if abs(m["offset"]) <= 1.0]
        best_p = min(within, key=lambda m: m["ripple"]) if within else min(p_runs, key=lambda m: abs(m["offset"]))
        kp_best = int(round(best_p["kp"] * 100))
        out(f"CHOICE stage 2 kp={best_p['kp']:g} ({'least ripple within 1 C' if within else 'none within 1 C: smallest offset'})")

        pi_runs = []
        for ki in KIS:
            cool(c, baseline)
            pi_runs.append(hold(c, f"PI_kp{kp_best // 100}_ki{ki / 100:g}", kp_best, ki, round(baseline + STEP_C, 1)))
        settled = [m for m in pi_runs if m["settle_s"] is not None]
        best_pi = (
            min(settled, key=lambda m: max(m["overshoot"], 0) + m["ripple"])
            if settled
            else min(pi_runs, key=lambda m: abs(m["offset"]))
        )
        ki_best = int(round(best_pi["ki"] * 100))
        out(f"CHOICE stage 3 kp={best_pi['kp']:g} ki={best_pi['ki']:g} ({'settled, least overshoot + ripple' if settled else 'none settled: smallest offset'})")

        first = True
        for sp in RANGE_C:
            hold(c, f"RANGE_{sp:.0f}", kp_best, ki_best, sp, set_mode=first)
            first = False
    except Abort as e:
        out(f"ABORT: {e}")
    except Exception as e:  # anything else still ends safe
        out(f"ERROR: {type(e).__name__}: {e}")
    finally:
        try:
            heater_off(c)
        except Exception as e:
            out(f"heater_off failed: {e}")
        try:
            out(f"final {get_state(c)} faults=0x{get_faults(c):02x}")
        except Exception as e:
            out(f"final read failed: {e}")
        out("DONE")
