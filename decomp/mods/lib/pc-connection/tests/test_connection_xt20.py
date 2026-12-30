"""The stock connect step the X-Processor Pro provider changes, read from X-T20 2.11's own code.

The build checks the replaced word itself; this checks what the word means, so a target entry moved
to another address or a changed comparison fails here. tools/bringup/rehearse_xt20_tether.py runs it.
"""
import hashlib
import json
from pathlib import Path

from tools import firmware_registry as registry

MODS = Path(__file__).resolve().parents[3]
TARGET = json.loads((MODS / 'targets/xt20-211.json').read_text())
CONNECT = int(TARGET['symbols']['ui_shooting_connect_action'], 16)
SIZE = 0xe4
SHA256 = '21de20c7d4b855cdbc8a28c264c722cfe9ba9542946e7a111ed135c5fd2bf636'


def connect_step():
    for base, data in registry.mapped_regions(registry.load('xt20-211')):
        if base <= CONNECT and CONNECT + SIZE <= base + len(data):
            return data[CONNECT - base:CONNECT - base + SIZE]
    raise AssertionError(f'{CONNECT:#x} is not mapped')


def test_only_the_raw_conversion_mode_falls_through_the_replaced_branch():
    code = connect_step()
    assert hashlib.sha256(code).hexdigest() == SHA256
    word = lambda offset: int.from_bytes(code[offset:offset + 4], 'little')
    assert word(0x24) == 0xe3500003            # cmp r0, #3
    assert word(0x28) == 0x1a00000a            # bne
    # The same target, taken always.
    assert word(0x28) & 0x00ffffff == 0xea00000a & 0x00ffffff
