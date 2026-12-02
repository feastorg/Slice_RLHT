"""rlht0 check for Slice_RLHT #97: SET_SETPOINTS(0,0) is accepted in open loop.

Order: open loop; setpoints 0/0 (expect OK); setpoints 0/40.0 (expect
WRONG_MODE, nothing stored); setpoints 0/0 again in case it was stored;
back to closed loop with both setpoints 0. No step can heat: a target above
0 is only ever sent in open loop, and both targets are 0 before closed loop.
"""

import os
import time

from bread_crumbs_contracts import rlht_ops as r
from crumbs_i2c import Controller, LinuxBus, Message

ADDR = int(os.environ.get("RLHT_ADDR", "0x13"), 0)


def send(c, opcode, payload):
    c.send(ADDR, Message(type_id=r.RLHT_TYPE_ID, opcode=opcode, data=payload))
    time.sleep(0.01)
    a = c.read_ack(ADDR)
    print(f"sent 0x{opcode:02X} {payload.hex()} -> ack {a}")
    return a


def state(c):
    s = r.rlht_parse_state_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=r.RLHT_OP_GET_STATE).data)
    print(f"state mode={s.mode} sp={s.sp1_deci_c},{s.sp2_deci_c} t={s.t1_deci_c},{s.t2_deci_c} on={s.on1_ms},{s.on2_ms} flags={s.flags}")
    return s


with LinuxBus("/dev/i2c-1") as bus:
    c = Controller(bus)
    state(c)
    send(c, r.RLHT_OP_SET_MODE, r.rlht_send_set_mode(r.RLHT_MODE_OPEN_LOOP))
    state(c)
    print("expect OK:")
    send(c, r.RLHT_OP_SET_SETPOINTS, r.rlht_send_set_setpoints(0, 0))
    print("expect WRONG_MODE (reason 6):")
    send(c, r.RLHT_OP_SET_SETPOINTS, r.rlht_send_set_setpoints(0, 400))
    state(c)
    send(c, r.RLHT_OP_SET_SETPOINTS, r.rlht_send_set_setpoints(0, 0))
    s = state(c)
    if s.sp1_deci_c == 0 and s.sp2_deci_c == 0:
        send(c, r.RLHT_OP_SET_MODE, r.rlht_send_set_mode(r.RLHT_MODE_CLOSED_LOOP))
    else:
        print("setpoints not 0/0: staying in open loop")
    state(c)
