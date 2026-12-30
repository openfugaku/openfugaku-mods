"""Original playback predicate and access gate on declared pointer-backed RAM.

X-E2's REC profile omits overlay48: its two complete, unchanged indexed bodies
are explicit code payloads at their original addresses. No mod, callee stub,
code patch, source-body fallback, device transaction or JPEG/UI claim.
"""
from hashlib import sha256
import json
import struct

import pytest

from tools.bringup.locators.firmware_image import FirmwareImage
from tools.bringup.emulator_target import RECIPES
from emulator.boards.boot_profile import resolve_boot
from tools.emulator.prepare.harness import FirmwareHarness

PINS = {
    'x70-110': dict(getter=0x1a170a0, gate=0x1a1619c, session=0xc62dd0,
        field=0x194, frame=0xc61390, mode=0xce30, counter=0xca5788,
        getter_sha='bb9917158603ca3244df91ef11f3b6ae9f7b670e46c09f83ae48b0dd261c456e',
        gate_sha='a38967316d4c6de779c857a3009097962e2dd0fd2ba6d1387be6e33f716869ff'),
    'xe2-411': dict(getter=0x1a380cc, gate=0x1a371c8, session=0xc79db4,
        field=0x190, frame=0xc78150, mode=0xbd64, counter=0xcbda94,
        getter_sha='888bd8ac2b37b88a612898b55688c387dbe6a7f2ecff2f7d2ea36401df9705b9',
        gate_sha='36cc085061e24d575630440eb6d512acb5f2d7a0e2c32f53e093aeb17fff256c'),
}


@pytest.mark.parametrize('firmware', PINS)
def test_original_predicate_uses_target_field_and_native_access_gate(firmware, tmp_path):
    pin = PINS[firmware]
    image = FirmwareImage(firmware, unit='main' if firmware == 'x70-110' else 'overlay48')
    for name, size in (('getter', 64), ('gate', 104)):
        assert image.function_ranges(pin[name]) == ((pin[name], pin[name]+size),)
        assert sha256(image.read(pin[name], size)).hexdigest() == pin[name+'_sha']
    payloads = ()
    if firmware == 'x70-110':
        harness = FirmwareHarness(firmware=firmware, sections=('overlay48',),
                                  ram_fixture=(), fetch_guard=True)
    else:
        recipe = RECIPES[firmware]
        profile = resolve_boot(firmware, configuration_id=recipe.configuration_id,
                               overlays=recipe.overlays)
        payloads = ((pin['getter'], image.read(pin['getter'], 64)),
                    (pin['gate'], image.read(pin['gate'], 104)))
        harness = FirmwareHarness(profile=profile,
            sections=tuple(row['name'] for row in profile.manifest['sections']),
            ram_fixture=(), fetch_guard=True, payloads=payloads)
    calls = []
    try:
        session, frame, counter = harness.alloc(0x1b0), harness.alloc(0xd000), harness.alloc(4)
        def word(address, value):
            harness.write(address, struct.pack('<I', value & 0xffffffff))
        word(pin['session'], session)
        word(pin['frame'], frame)
        word(pin['counter'], counter)
        other_field = 0x190 if pin['field'] == 0x194 else 0x194
        for mode in (0x25, 0x26, 0x2a, 0x32):
            for count in (0, 1):
                word(frame+pin['mode'], mode)
                word(counter, count)
                blocked = not count or 0 <= mode-0x26 <= 13 and (0x3081 >> (mode-0x26)) & 1
                for value in (0, 3, 5, 6, 0xffffffff):
                    word(session+other_field, 0xdeadbeef)
                    word(session+pin['field'], value)
                    before = harness.read(session, 0x1b0)
                    for expected in (0, 3, 5, 6, 0xffffffff):
                        result = harness.call(pin['getter'], args=(expected,), max_instructions=1000)
                        assert result['returned'] and result['failure'] is None, result
                        assert not result['patches'] and not result['data_overrides'] and not result['transactions'], result
                        assert result['return_value'] == int(not blocked and value == expected)
                        assert harness.read(session, 0x1b0) == before
                        calls.append(dict(mode=mode, counter=count, value=value,
                                          expected=expected, receipt=result))
        assert len(calls) == 200
        output = tmp_path / firmware
        output.mkdir(parents=True, exist_ok=True)
        (output/'native.json').write_text(json.dumps(dict(
            firmware=firmware, pins=pin,
            declared_original_payloads=[dict(address=a, bytes=len(b), sha256=sha256(b).hexdigest())
                                        for a, b in payloads],
            calls=calls, scope='Isolated original getter/access-gate ABI; no mod UI, JPEG decoder or camera acceptance.'),
            indent=2)+'\n')
    finally:
        harness.board.close()
