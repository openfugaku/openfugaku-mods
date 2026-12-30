"""Execute native brightness normalization with explicit working-request inputs.

These isolated calls establish the non-Multi normalization boundary, not an
exposure policy, sensor response, native request producer or full AE report.
"""
import hashlib
import json
import struct

import pytest

from decomp.mods.lib.exposure.xpp.added_photometry.tests.test_native_grid import profile, signed
from tools.emulator.prepare.armv7a_harness import Armv7aDriverHarness

NORMALIZE = 0x01768250
WORKING = 0x01BDC43C
HISTORY = 0x01BC6640
VALUES = 0x01ACD08C


@pytest.mark.parametrize('carrier', [1, 2, 3])
@pytest.mark.parametrize('scene_field,scene_value', [(None, 0), (0x6d, 1),
                          (0x8c, 1), (0x84, 1), (0x93, 2)])
def test_native_non_multi_keeps_brightness_coordinate(profile, carrier,
                                                     scene_field, scene_value, tmp_path):
    h = Armv7aDriverHarness(profile=profile,
        sections=('stream-0023025c', 'stream-0043025c'),
        ram_fixture=((WORKING, bytes(0x9c)), (HISTORY, bytes(0x1000)),
                     (0x01ACCB00, bytes(0x1000))))
    assert h.read(0x01A20F4C, 4) == struct.pack('<I', WORKING)
    request = bytearray(0x9c)
    request[0x4a] = carrier
    request[0x36:0x38] = struct.pack('<h', 77)
    if scene_field is not None:
        request[scene_field] = scene_value
    report = h.alloc(0x300)
    sp = profile.ram_size - 0x100000
    cases = []
    for first, second, reference in ((-32768, 32767, -32768), (-345, 1234, 500),
                                      (0, -1, 0), (32767, -32768, 32767)):
        h.write(WORKING, request)
        h.write(HISTORY, bytes(0x1000))
        h.write(0x01ACCB00, bytes(0x1000))
        h.write(0x01ACCFE0, struct.pack('<h', 123))
        h.write(report, bytes([0x55]) * 0x300)
        h.write(sp, struct.pack('<II', 0, report))  # fifth/sixth AAPCS arguments
        result = h.call(NORMALIZE, (first & 0xffffffff, second & 0xffffffff,
                         reference & 0xffffffff, 0), stack_pointer=sp,
            max_instructions=3000,
            allowed_code=((NORMALIZE, NORMALIZE + 0x2e8),
                          (0x017670A8, 0x017670FC),
                          (0x00D421F0, 0x00D42204), (0x00D422D8, 0x00D422F0),
                          (0x00D0B784, 0x00D0B884), (0x00CE610C, 0x00CE61AC)),
            record_stores=True)
        assert result['returned'] and result['failure'] is None, result
        assert not result['stubs'] and not result['patches']
        assert signed(result['return_value']) == first
        values = struct.unpack('<hhh', h.read(VALUES, 6))
        assert values == (first, first, second if scene_field is not None else first)
        assert struct.unpack('<h', h.read(HISTORY + 2, 2))[0] == signed(first - 77)
        assert h.read(HISTORY, 2) == bytes((1, 1))
        assert h.read(WORKING, len(request)) == request
        if scene_field is not None:
            assert struct.unpack('<h', h.read(report + 0x26c, 2))[0] == signed(reference + 123)
            assert h.read(report + 0x276, 2) == bytes(2)
        else:
            assert h.read(report, 0x300) == bytes([0x55]) * 0x300
        cases.append(dict(first=first, second=second, reference=reference,
                          values=values, instructions=result['instructions']))
    (tmp_path / 'normalization.json').write_text(json.dumps(dict(
        firmware='xt20-211', carrier=carrier, scene_field=scene_field,
        scene_value=scene_value, fixture=profile.identity,
        code_sha256=hashlib.sha256(h.read(NORMALIZE, 0x2e8)).hexdigest(),
        cases=cases), indent=2))


def test_native_multi_enters_normalizer_before_publishing(profile, tmp_path):
    """Control: substitute only the Multi normalizer, not its dispatch/publication."""
    h = Armv7aDriverHarness(profile=profile,
        sections=('stream-0023025c', 'stream-0043025c'),
        ram_fixture=((WORKING, bytes(0x9c)), (HISTORY, bytes(0x1000)),
                     (0x01ACCB00, bytes(0x1000))))
    request = bytearray(0x9c)
    request[1] = 5
    h.write(WORKING, request)
    h.stub(0x01767F8C, 432, label='Explicit Multi normalization result; no calibration claim')
    report = h.alloc(0x300)
    sp = profile.ram_size - 0x100000
    h.write(sp, struct.pack('<II', 0, report))
    result = h.call(NORMALIZE, (1234, 2345, 600, 0), stack_pointer=sp,
        max_instructions=3000,
        allowed_code=((NORMALIZE, NORMALIZE + 0x2e8),
                      (0x017670A8, 0x017670FC), (0x01767F8C, 0x01768250),
                      (0x00D421F0, 0x00D42204), (0x00D422D8, 0x00D422F0),
                      (0x00D0B784, 0x00D0B884), (0x00CE610C, 0x00CE61AC)),
        record_stores=True)
    assert result['returned'] and result['failure'] is None, result
    assert result['return_value'] == 432
    assert struct.unpack('<hhh', h.read(VALUES, 6)) == (432, 432, 0)
    assert len(result['stubs']) == len(result['stub_hits']) == 1
    assert result['stub_hits'][0]['arguments'][:2] == [5, 1234]
    assert result['stub_hits'][0]['arguments'][3] == 0
    assert h.read(WORKING, len(request)) == request
    (tmp_path / 'multi-normalization.json').write_text(json.dumps(dict(
        firmware='xt20-211', normalization_substitution=432, caller=result), indent=2))
