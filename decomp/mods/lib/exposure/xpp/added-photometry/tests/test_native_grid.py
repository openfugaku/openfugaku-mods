"""X-T20 stock cell boundaries, with explicit isolated caller inputs.

No mod policy, other firmware, sensor calibration or live feedback is exercised.
The logarithm substitution in the bounded-cell test isolates the two native
clamps; the clamp-only test executes without any callee substitution.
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

CLAMP = 0x01767040
BOUNDED_CELL = 0x01767598
LOGARITHM = 0x016B451C
REQUEST = 0x01BDC388
PARAMETERS = 0x01BDC4D8
POINTERS = 0x01A20F40


def signed(value):
    return (value + 32768) % 65536 - 32768


@pytest.fixture(scope='module')
def profile():
    # An isolated MMU-off caller does not need a loader-start boot configuration.
    # Select checked mapped images and SoC/body facts explicitly instead.
    from fujimod import _native
    native_path = registry.ROOT / 'fujimod/bindings/python/python/fujimod/_native.abi3.so'
    assert native_path.resolve() == Path(_native.__file__).resolve()
    entry = registry.load('xt20-211')
    checked_inputs.request_unpacked(entry)
    manifest = registry.mapped_manifest(entry)
    assert manifest['source_sha256'] == entry['source']['sha256']
    soc_file = registry.ROOT / 'fujimod/catalog/soc/xpp/soc.json'
    body_file = registry.ROOT / 'fujimod/catalog/bodies/xt20/body.json'
    soc, body = json.loads(soc_file.read_bytes()), json.loads(body_file.read_bytes())
    assert soc['processors'][0]['model'] == 'cortex-a7'
    mapped = registry.path(entry, 'mapped')

    def checked(section):
        data = (mapped / (section['name'] + '.bin')).read_bytes()
        assert len(data) == section['size']
        assert hashlib.sha256(data).hexdigest() == section['sha256']
        return data

    return RoutineProfile(firmware_id='xt20-211', update_sha256=entry['source']['sha256'],
        ram_size=body['dram_bytes'], cpu_model='cortex-a7', cores=len(soc['processors']),
        cbar=0xffff0000, rom_file=None, rom_address=0, rom_sha256=None, rom_size=None,
        dram_alias=None, sram_address=None, sram_size=None, vector_aliases=(),
        interrupt_bases=(), execution=None, sections=tuple(manifest['sections']),
        section_bytes=checked, identity=dict(firmware_id='xt20-211',
            source_sha256=entry['source']['sha256'], isolated_mmu_off=True,
            native_sha256=hashlib.sha256(native_path.read_bytes()).hexdigest(),
            cbar_basis='Declared discovery input; unused by these routines',
            soc_sha256=hashlib.sha256(soc_file.read_bytes()).hexdigest(),
            body_sha256=hashlib.sha256(body_file.read_bytes()).hexdigest()))


@pytest.fixture
def caller(profile):
    harness = Armv7aDriverHarness(profile=profile, sections=('stream-0043025c',),
                                 ram_fixture=((REQUEST, bytes(0x170)),))
    assert struct.unpack('<II', harness.read(POINTERS, 8)) == (PARAMETERS, REQUEST)
    return harness


def configure(harness, offset, lower, upper, base):
    harness.write(REQUEST + 0x6e, struct.pack('<h', offset))
    harness.write(REQUEST + 0x0e, struct.pack('<h', base))
    harness.write(PARAMETERS + 0x18, struct.pack('<hh', upper, lower))


def call(harness, entry, arguments):
    result = harness.call(entry, arguments, max_instructions=200,
                          allowed_code=((CLAMP, CLAMP + 0x68),
                                        (BOUNDED_CELL, BOUNDED_CELL + 0x5c)),
                          record_stores=True)
    assert result['returned'] and result['failure'] is None, result
    return result


def test_native_signed_clamp_preserves_input_between_bounds(caller, tmp_path):
    value = caller.alloc(2)
    randomizer = random.Random(0x585050)
    cases = []
    # Include sums that wrap as signed halfwords, as the native UXTH/SXTH do.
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
    (tmp_path / 'clamp.json').write_text(json.dumps(dict(firmware='xt20-211',
        code_sha256=hashlib.sha256(caller.read(CLAMP, 0x68)).hexdigest(), cases=cases), indent=2))


@pytest.mark.parametrize('raw,base,expected', [
    (-900, 500, 400), (0, 500, 500), (2000, 500, 1100),
    (0, 2600, 2500), (0, -3000, -3000), (0, 32767, 2500),
    (100, 32767, -32669),
])
def test_native_cell_adds_offset_then_signed_ceiling(caller, raw, base, expected, tmp_path):
    configure(caller, 200, -300, 400, base)
    caller.stub(LOGARITHM, raw, label='Explicit logarithm result; no sensor measurement')
    result = call(caller, BOUNDED_CELL, (0x1234, 0x5678))
    observed = result['registers']['r0']
    if observed & 0x80000000:
        observed -= 1 << 32
    assert observed == expected
    assert len(result['stubs']) == 1
    assert result['stub_hits'][0]['arguments'][:2] == [0x5678, 0x1234]
    (tmp_path / 'bounded-cell.json').write_text(json.dumps(dict(
        firmware='xt20-211', logarithm_result=raw, base=base, value=observed,
        code_sha256=hashlib.sha256(caller.read(BOUNDED_CELL, 0x5c)).hexdigest(),
        caller=result), indent=2))


def test_shared_average_matches_native_four_plane_loop(profile, tmp_path):
    """Execute just the stock loop with declared registers/stack, not full AE."""
    import ctypes
    import subprocess

    row_type = ctypes.c_short * 256
    rows_type = row_type * 64

    class History(ctypes.Structure):
        _fields_ = [('rows', ctypes.POINTER(row_type)),
                    ('valid', ctypes.POINTER(ctypes.c_ubyte)),
                    ('cursor', ctypes.c_uint), ('count', ctypes.c_uint),
                    ('current_weight', ctypes.c_short), ('shift', ctypes.c_int)]

    shared = registry.ROOT / 'decomp/mods/lib/metering/history'
    library_file = tmp_path / 'average.so'
    subprocess.run(['cc', '-shared', '-fPIC', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(shared / 'include'), str(shared / 'average.c'),
                    '-o', str(library_file)], check=True)
    library = ctypes.CDLL(str(library_file))
    library.FM_metering_history_average.argtypes = (ctypes.POINTER(History),
                                                    ctypes.POINTER(ctypes.c_short))
    outputs = (0x01bb4314, 0x01d53550, 0x01bdce00, 0x01d53750)
    h = Armv7aDriverHarness(profile=profile, sections=('stream-0043025c',),
                            ram_fixture=tuple((address, bytes(512)) for address in outputs))
    rng = random.Random(0x58505048)
    rows = rows_type(*(row_type(*(rng.randint(-32768, 32767) for _ in range(256)))
                       for _ in range(64)))
    base = h.alloc(ctypes.sizeof(rows), data=bytes(rows))
    ring = h.alloc(2)
    sp = profile.ram_size - 0x100000
    h.stop_at(0x01772570, label='After all 256 cells, before scalar mean processing')
    valid = (ctypes.c_ubyte * 64)(*([1] * 64))
    cases = []
    for cursor, count, weight in ((0, 0, 1), (0, 2, 2), (1, 64, 32767),
                                  (63, 64, -63), (20, 17, -3), (63, 1, 1)):
        h.write(ring, bytes((cursor, count)))
        h.write(sp - 0x200, bytes(0x200))
        # Saved locals needed by the exact loop entry. No upstream AE code,
        # callback, request queue or initialization is claimed to have run.
        for offset, value in ((0x1ac, weight), (0x1a8, base), (0x1e0, base)):
            h.write(sp - offset, struct.pack('<I', value & 0xffffffff))
        result = h.call(0x017723cc, (), registers={'r11': sp, 'r10': ring,
                        'r5': base, 'r4': base, 'r0': base}, stack_pointer=sp,
                        max_instructions=1000000, allowed_code=((0x017723cc, 0x01772570),),
                        record_stores=True)
        assert result['failure'] is None, result
        assert result['stopped_at']['address'] == 0x01772570
        assert not result['stubs'] and not result['patches']
        expected = row_type()
        assert library.FM_metering_history_average(
            History(rows, valid, cursor, count, weight, 0), expected) == 1
        actual = [h.read(address, 512) for address in outputs]
        assert all(body == bytes(expected) for body in actual)
        cases.append(dict(cursor=cursor, count=count, weight=weight,
                          output_sha256=hashlib.sha256(actual[0]).hexdigest(), caller=result))
    (tmp_path / 'history-equivalence.json').write_text(json.dumps(dict(
        firmware='xt20-211', full_ae=False, planes=4, cases=cases,
        code_sha256=hashlib.sha256(h.read(0x017723cc, 0x1a4)).hexdigest(),
        shared_source_sha256=hashlib.sha256((shared / 'average.c').read_bytes()).hexdigest()), indent=2))


def test_native_reset_replication_preserves_seed_row_zero(profile, tmp_path):
    pointers = (0x01cf92f4, 0x01c7d8e0, 0x01c6ae60, 0x01c7d850)
    h = Armv7aDriverHarness(profile=profile, sections=('stream-0043025c',),
                            ram_fixture=tuple((address, bytes(4)) for address in pointers))
    planes = [h.alloc(64 * 512, data=struct.pack('<h', 400) * (64 * 256)) for _ in pointers]
    cell = 119
    for pointer, base in zip(pointers, planes):
        h.write(pointer, struct.pack('<I', base + 512))
        h.write(base + 512 + cell * 2, struct.pack('<h', 1100))
    h.stop_at(0x017697e0, label='After native reset replication for one cell')
    result = h.call(0x0176978c, (), registers={'r4': cell * 2, 'r5': pointers[1],
                    'r6': pointers[0]}, allowed_code=((0x0176978c, 0x017697e0),),
                    record_stores=True, max_instructions=10000)
    assert result['failure'] is None
    assert result['stopped_at']['address'] == 0x017697e0
    assert not result['stubs'] and not result['patches']
    for base in planes:
        for row in range(64):
            values = struct.unpack('<256h', h.read(base + row * 512, 512))
            assert values[cell] == (400 if row == 0 else 1100)
            assert all(value == 400 for index, value in enumerate(values) if index != cell)
    assert len(result['stores']) == 63 * 4
    (tmp_path / 'reset-replication.json').write_text(json.dumps(dict(
        firmware='xt20-211', whole_capture=False, selected_reset_branch=True,
        caller=result), indent=2))


@pytest.mark.parametrize('entry,size,expected', [(0x0173fa1c, 0x18, 0x01b8e570),
                                               (0x01777680, 0x1c, 0x3f569af0)])
def test_native_capture_accessors_return_bound_objects(profile, entry, size, expected):
    h = Armv7aDriverHarness(profile=profile, sections=('stream-0043025c',), ram_fixture=())
    result = h.call(entry, (), allowed_code=((entry, entry + size),), max_instructions=30)
    assert result['returned'] and result['failure'] is None, result
    assert result['return_value'] == expected
    assert not result['stubs'] and not result['patches']
