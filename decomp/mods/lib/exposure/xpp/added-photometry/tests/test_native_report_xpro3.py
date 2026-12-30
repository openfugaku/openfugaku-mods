"""X-Pro3 2.00: native brightness normalization with the HIGHLIGHT carrier at process request +0x50.

The twin of test_native_report.py. lib/metering/xpp/carrier.c writes 1 to the copied process
request's photometry byte (+0x50 here, +0x4a on the X-T20) once a complete HIGHLIGHT window
exists; this checks that the X-Pro3 normalizer then keeps the brightness coordinate as the
X-T20's does. Isolated calls with explicit working-request inputs: not an exposure policy,
sensor response, native request producer or full AE report.
"""
import hashlib
import json
import struct

import pytest

from decomp.mods.lib.exposure.xpp.added_photometry.tests.test_native_grid_xpro3 import POINTERS, PROCESS_REQUEST, profile, signed
from tools.emulator.prepare.armv7a_harness import Armv7aDriverHarness

NORMALIZE = 0x021DE394
HISTORY = 0x029C0FC0
STATE = 0x02737E5C          # +0x1c report reference, +0x110/+0x112/+0x114 published values
VALUES = STATE + 0x110
CODE = ((0x00F21000, 0x00F21000 + 0x72E918), (0x01CE3000, 0x01CE3000 + 0x844000))
SECTIONS = ('stream-00260274', 'stream-00580274')


@pytest.mark.parametrize('carrier', [1, 2, 3])
@pytest.mark.parametrize('scene_field,scene_value', [(None, 0), (0x77, 1),
                          (0x99, 1), (0x8c, 1), (0xa0, 2)])
def test_native_non_multi_keeps_brightness_coordinate(profile, carrier,
                                                     scene_field, scene_value, tmp_path):
    h = Armv7aDriverHarness(profile=profile, sections=SECTIONS,
        ram_fixture=((PROCESS_REQUEST, bytes(0xc4)), (HISTORY, bytes(0x1000)),
                     (STATE, bytes(0x200)), (0x02737D70, bytes(2))))
    assert h.read(POINTERS + 0xc, 4) == struct.pack('<I', PROCESS_REQUEST)
    request = bytearray(0xc4)
    request[0x50] = carrier
    request[0x3a:0x3c] = struct.pack('<h', 77)
    if scene_field is not None:
        request[scene_field] = scene_value
    report = h.alloc(0x300)
    sp = profile.ram_size - 0x100000
    cases = []
    for first, second, reference in ((-32768, 32767, -32768), (-345, 1234, 500),
                                      (0, -1, 0), (32767, -32768, 32767)):
        h.write(PROCESS_REQUEST, request)
        h.write(HISTORY, bytes(0x1000))
        h.write(STATE, bytes(0x200))
        h.write(STATE + 0x1c, struct.pack('<h', 123))
        h.write(report, bytes([0x55]) * 0x300)
        h.write(sp, struct.pack('<II', 0, report))  # fifth/sixth AAPCS arguments
        result = h.call(NORMALIZE, (first & 0xffffffff, second & 0xffffffff,
                         reference & 0xffffffff, 0), stack_pointer=sp,
                        max_instructions=3000, allowed_code=CODE, record_stores=True)
        assert result['returned'] and result['failure'] is None, result
        assert not result['stubs'] and not result['patches']
        assert signed(result['return_value']) == first
        values = struct.unpack('<hhh', h.read(VALUES, 6))
        assert values == (first, first, second if scene_field is not None else first)
        assert h.read(PROCESS_REQUEST, len(request)) == request
        if scene_field is not None:
            assert struct.unpack('<h', h.read(report + 0x26c, 2))[0] == signed(reference + 123)
            assert h.read(report + 0x276, 2) == bytes(2)
        else:
            assert h.read(report, 0x300) == bytes([0x55]) * 0x300
        cases.append(dict(first=first, second=second, reference=reference,
                          values=values, instructions=result['instructions']))
    (tmp_path / 'normalization.json').write_text(json.dumps(dict(
        firmware='xpro3-200', carrier=carrier, scene_field=scene_field,
        scene_value=scene_value, fixture=profile.identity,
        code_sha256=hashlib.sha256(h.read(NORMALIZE, 0x300)).hexdigest(),
        cases=cases), indent=2))
