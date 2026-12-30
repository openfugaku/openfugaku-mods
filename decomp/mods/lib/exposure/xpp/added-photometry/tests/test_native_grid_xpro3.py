"""X-Pro3 2.00 stock cell boundaries and capture accessors, with explicit isolated caller inputs.

The X-Pro3 twins of the X-T20 routines in test_native_grid.py, at the addresses and request
offsets bound in targets/xpro3-200-xp4.json and targets/xpro3-200-xp4.h (bias +0x14 rather than
+0xe; the clamp's base halfword +0x74 rather than +0x6e). No mod policy, sensor calibration or
live feedback is exercised. The logarithm substitution in the bounded-cell test isolates the
two native clamps; the clamp-only test executes without any callee substitution.
"""
import hashlib
import json
from pathlib import Path
import random
import struct

import pytest

pytest.importorskip("fujimod._native")

from tools import checked_inputs, firmware_registry as registry
from tools.emulator.prepare.armv7a_harness import Armv7aDriverHarness
from tools.emulator.prepare.routine_profile import RoutineProfile

FIRMWARE = 'xpro3-200'
SECTION = 'stream-00580274'
CLAMP = 0x021DCE6C
BOUNDED_CELL = 0x021DD598
LOGARITHM = 0x02117228
POINTERS = 0x0250AA80
PARAMETERS = 0x029C9700
REQUEST = 0x029C9570
PROCESS_REQUEST = 0x029C963C


def signed(value):
    return (value + 32768) % 65536 - 32768


@pytest.fixture(scope='module')
def profile():
    from fujimod import _native
    native_path = registry.ROOT / 'fujimod/bindings/python/python/fujimod/_native.abi3.so'
    assert native_path.resolve() == Path(_native.__file__).resolve()
    entry = registry.load(FIRMWARE)
    checked_inputs.request_unpacked(entry)
    manifest = registry.mapped_manifest(entry)
    assert manifest['source_sha256'] == entry['source']['sha256']
    soc_file = registry.ROOT / 'fujimod/catalog/soc/xp4/soc.json'
    body_file = registry.ROOT / 'fujimod/catalog/bodies/xpro3/body.json'
    soc, body = json.loads(soc_file.read_bytes()), json.loads(body_file.read_bytes())
    assert soc['processors'][0]['model'] == 'cortex-a7'
    mapped = registry.path(entry, 'mapped')

    def checked(section):
        data = (mapped / (section['name'] + '.bin')).read_bytes()
        assert len(data) == section['size']
        assert hashlib.sha256(data).hexdigest() == section['sha256']
        return data

    return RoutineProfile(firmware_id=FIRMWARE, update_sha256=entry['source']['sha256'],
        ram_size=body['dram_bytes'], cpu_model='cortex-a7', cores=len(soc['processors']),
        cbar=0xffff0000, rom_file=None, rom_address=0, rom_sha256=None, rom_size=None,
        dram_alias=None, sram_address=None, sram_size=None, vector_aliases=(),
        interrupt_bases=(), execution=None, sections=tuple(manifest['sections']),
        section_bytes=checked, identity=dict(firmware_id=FIRMWARE,
            source_sha256=entry['source']['sha256'], isolated_mmu_off=True,
            native_sha256=hashlib.sha256(native_path.read_bytes()).hexdigest(),
            cbar_basis='Declared discovery input; unused by these routines',
            soc_sha256=hashlib.sha256(soc_file.read_bytes()).hexdigest(),
            body_sha256=hashlib.sha256(body_file.read_bytes()).hexdigest()))


@pytest.fixture
def caller(profile):
    harness = Armv7aDriverHarness(profile=profile, sections=(SECTION,),
                                 ram_fixture=((PARAMETERS, bytes(0x40)), (REQUEST, bytes(0xcc))))
    # metering_request (+4) and metering_working_request (+0xc) are the bound pointer cells.
    assert struct.unpack('<IIII', harness.read(POINTERS, 16)) == (
        PARAMETERS, REQUEST, 0x02B5CC00, PROCESS_REQUEST)
    return harness


def configure(harness, offset, lower, upper, bias):
    harness.write(REQUEST + 0x74, struct.pack('<h', offset))
    harness.write(REQUEST + 0x14, struct.pack('<h', bias))
    harness.write(PARAMETERS + 0x18, struct.pack('<hh', upper, lower))


def call(harness, entry, arguments):
    result = harness.call(entry, arguments, max_instructions=200,
                          allowed_code=((CLAMP, CLAMP + 0x58),
                                        (BOUNDED_CELL, BOUNDED_CELL + 0x5c)),
                          record_stores=True)
    assert result['returned'] and result['failure'] is None, result
    return result


def test_native_signed_clamp_preserves_input_between_bounds(caller, tmp_path):
    value = caller.alloc(2)
    randomizer = random.Random(0x585033)
    cases = []
    # Bounds that do not cross; the X-Pro3 tests the lower bound first, the X-T20 the upper.
    for offset, lower, upper in ((200, -300, 400), (-200, -700, 200),
                                 (32760, 20, 100), (-32760, -100, -20)):
        configure(caller, offset, lower, upper, 0)
        low, high = signed(offset + lower), signed(offset + upper)
        inputs = [-32768, -901, -100, 0, 101, 601, 32767]
        inputs += [randomizer.randint(-32768, 32767) for _ in range(20)]
        for source in inputs:
            caller.write(value, struct.pack('<h', source))
            result = call(caller, CLAMP, (value,))
            observed, = struct.unpack('<h', caller.read(value, 2))
            expected = low if source < low else high if source > high else source
            assert observed == expected
            assert not result['stubs']
            cases.append(dict(source=source, lower=low, upper=high, value=observed))
    (tmp_path / 'clamp.json').write_text(json.dumps(dict(firmware=FIRMWARE,
        code_sha256=hashlib.sha256(caller.read(CLAMP, 0x58)).hexdigest(), cases=cases), indent=2))


@pytest.mark.parametrize('raw,bias,expected', [
    (-900, 500, 400), (0, 500, 500), (2000, 500, 1100),
    (0, 2600, 2500), (0, -3000, -3000), (0, 32767, 2500),
    (100, 32767, -32669),
])
def test_native_cell_adds_bias_then_signed_ceiling(caller, raw, bias, expected, tmp_path):
    configure(caller, 200, -300, 400, bias)
    caller.stub(LOGARITHM, raw, label='Explicit logarithm result; no sensor measurement')
    result = call(caller, BOUNDED_CELL, (0x1234, 0x5678))
    observed = result['registers']['r0']
    if observed & 0x80000000:
        observed -= 1 << 32
    assert observed == expected
    assert len(result['stubs']) == 1
    # The X-Pro3 passes the arguments to the logarithm unswapped: (value, normalization).
    assert result['stub_hits'][0]['arguments'][:2] == [0x5678, 0x1234]
    # The clamp hook in lib/metering/xpp/capture.c checks this return address.
    assert struct.unpack('<I', caller.read(BOUNDED_CELL + 0x28, 4))[0] == 0xebfffe29
    (tmp_path / 'bounded-cell.json').write_text(json.dumps(dict(
        firmware=FIRMWARE, logarithm_result=raw, bias=bias, value=observed,
        code_sha256=hashlib.sha256(caller.read(BOUNDED_CELL, 0x5c)).hexdigest(),
        caller=result), indent=2))


@pytest.mark.parametrize('entry,size,expected', [(0x021b5420, 0x1c, 0x028f4688),
                                               (0x021f2864, 0x1c, 0x3e196af0)])
def test_native_capture_accessors_return_bound_objects(profile, entry, size, expected):
    h = Armv7aDriverHarness(profile=profile, sections=(SECTION,), ram_fixture=())
    result = h.call(entry, (), allowed_code=((entry, entry + size),), max_instructions=30)
    assert result['returned'] and result['failure'] is None, result
    assert result['return_value'] == expected
    assert not result['stubs'] and not result['patches']


AVERAGE = 0x021DD3C8
RING = 0x02E56B40
# The four plane accessors return 0x3e196af0.. (test_native_capture_accessors_return_bound_objects
# checks the first); those addresses lie outside the isolated MMU-off DRAM, so the planes are
# allocated and the accessors substituted with their addresses.
PLANE_ACCESSORS = (0x021F2864, 0x021F2880, 0x021F289C, 0x021F28B8)
# metering_averaged_primary first: the plane metering_primary_base returns.
OUTPUTS = (0x0298F29C, 0x03226A50, 0x029CA03C, 0x03226C50)


def test_shared_average_matches_native_four_plane_function(profile, tmp_path):
    """The X-Pro3 moved the X-T20's inline loop into 0x21dd3c8(weight); execute it whole."""
    import ctypes
    from tools.ctest.ninja import HostBuilder, HostLink, HostObject

    row_type = ctypes.c_short * 256
    rows_type = row_type * 64

    class History(ctypes.Structure):
        _fields_ = [('rows', ctypes.POINTER(row_type)),
                    ('valid', ctypes.POINTER(ctypes.c_ubyte)),
                    ('cursor', ctypes.c_uint), ('count', ctypes.c_uint),
                    ('current_weight', ctypes.c_short), ('shift', ctypes.c_int)]

    shared = registry.ROOT / 'decomp/mods/lib/metering/history'
    average = HostObject((shared / 'average.c').relative_to(registry.ROOT),
                         ('-fPIC', '-O2', '-Wall', '-Wextra', '-Werror'), (shared / 'include',))
    library_file = HostBuilder(registry.ROOT).build_library(HostLink('metering-history-average', (average,)))
    library = ctypes.CDLL(str(library_file))
    library.FM_metering_history_average.argtypes = (ctypes.POINTER(History),
                                                    ctypes.POINTER(ctypes.c_short))
    rng = random.Random(0x58503348)
    rows = rows_type(*(row_type(*(rng.randint(-32768, 32767) for _ in range(256)))
                       for _ in range(64)))
    other = bytes(rng.getrandbits(8) for _ in range(64 * 512))
    h = Armv7aDriverHarness(profile=profile, sections=(SECTION,), ram_fixture=(
        (RING, bytes(2)), *((address, bytes(512)) for address in OUTPUTS)))
    planes = [h.alloc(64 * 512, data=bytes(rows))] + [h.alloc(64 * 512, data=other) for _ in range(3)]
    for accessor, plane in zip(PLANE_ACCESSORS, planes):
        h.stub(accessor, plane, label='Plane base; the stock accessor returns a mapped address')
    valid = (ctypes.c_ubyte * 64)(*([1] * 64))
    cases = []
    for cursor, count, weight in ((0, 0, 1), (0, 2, 2), (1, 64, 32767),
                                  (63, 64, -63), (20, 17, -3), (63, 1, 1)):
        h.write(RING, bytes((cursor, count)))
        result = h.call(AVERAGE, (weight & 0xffffffff,), max_instructions=2000000,
                        allowed_code=((AVERAGE, AVERAGE + 0x1d0),),
                        record_stores=False)
        assert result['returned'] and result['failure'] is None, result
        assert len(result['stubs']) == 4 and not result['patches']
        expected = row_type()
        assert library.FM_metering_history_average(
            History(rows, valid, cursor, count, weight, 0), expected) == 1
        actual = h.read(OUTPUTS[0], 512)
        assert actual == bytes(expected)
        cases.append(dict(cursor=cursor, count=count, weight=weight,
                          output_sha256=hashlib.sha256(actual).hexdigest()))
    (tmp_path / 'history-equivalence.json').write_text(json.dumps(dict(
        firmware=FIRMWARE, full_ae=False, planes=4, cases=cases,
        code_sha256=hashlib.sha256(h.read(AVERAGE, 0x1d0)).hexdigest(),
        shared_source_sha256=hashlib.sha256((shared / 'average.c').read_bytes()).hexdigest()), indent=2))
