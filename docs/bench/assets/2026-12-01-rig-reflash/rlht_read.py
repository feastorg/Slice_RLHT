"""Read-only RLHT check: version, caps, state, faults. Sends no SET commands."""

import os

from bread_crumbs_contracts import rlht_ops as r
from bread_crumbs_contracts.bread_caps import bread_caps_parse_payload
from bread_crumbs_contracts.bread_faults import bread_faults_parse_payload
from crumbs_i2c import Controller, LinuxBus

ADDR = int(os.environ.get("RLHT_ADDR", "0x13"), 0)
BREAD_OP_GET_CAPS = 0x7F
BREAD_OP_GET_FAULTS = 0x7A

with LinuxBus("/dev/i2c-1") as bus:
    c = Controller(bus)
    print("version", c.get_version(ADDR, type_id=r.RLHT_TYPE_ID))
    caps = bread_caps_parse_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=BREAD_OP_GET_CAPS).data)
    print(f"caps schema={caps.schema} level={caps.level} flags={caps.flags:#06x}")
    s = r.rlht_parse_state_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=r.RLHT_OP_GET_STATE).data)
    print("state", s)
    f = bread_faults_parse_payload(c.query(ADDR, type_id=r.RLHT_TYPE_ID, opcode=BREAD_OP_GET_FAULTS).data)
    print("faults", f)
