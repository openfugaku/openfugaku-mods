"""live-view-speedups on the X-S10 3.11: the hooked routine against the X-T30 2.01's.

lib/stock-routines/xp4/live-view/logarithm.S was written for the X-T30's s53c_logarithm32 (0x01ed9ef8): it replaces `mov r2, r0` at +0x1c and
resumes at `cmp r3, #8` at +0x3c. The X-S10's s53c_logarithm32 (facts mod_symbols, 0x02335b24) holds the same
instructions, so the same hook applies. The check reads both images through the firmware registry and fails if the
fact or either firmware drifts."""
import json
from pathlib import Path
import struct

import pytest

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402
from tools import firmware_registry, stock_facts

XT30 = 0x01ed9ef8
XS10 = 0x02335b24
BODY = 0x50                # through the loop and the compare the thunk resumes at
HOOK, RESUME = 0x1c, 0x3c


def reader(firmware):
    try:
        return curve_registry.firmware_reader(firmware)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def test_the_published_fact_is_the_hooked_routine():
    facts = json.loads(stock_facts.firmware_file(firmware_registry.load('xs10-311'), 'facts.json').read_text())
    assert facts['facts']['mod_symbols']['value']['symbols']['s53c_logarithm32']['address'] == XS10


def test_the_x_s10_routine_is_the_x_t30_one():
    xs10, xt30 = reader('xs10-311')(XS10, BODY), reader('xt30-201')(XT30, BODY)
    assert xs10 == xt30
    assert struct.unpack_from('<I', xs10, HOOK)[0] == 0xe1a02000      # mov r2, r0: the hooked word
    assert struct.unpack_from('<I', xs10, RESUME)[0] == 0xe3530008    # cmp r3, #8: where the thunk resumes
