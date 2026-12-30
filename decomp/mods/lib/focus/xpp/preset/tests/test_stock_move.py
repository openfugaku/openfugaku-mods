"""Stock XPP MF amount/request primitives; isolated native execution only."""
import csv
import hashlib
import json
from pathlib import Path
import struct

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods
from decomp.tools import build_cpu, build_toolchain
import shlex
import subprocess
from tools import stock_facts

ROOT = registry.ROOT
PULSES, FOCUS_MODE, UI_INFO = 0x11d0836, 0x1158d9c, 0x11c70e0
LENS_CACHE, LENS_BUSY, LENS_INVALID = 0x113d422, 0x113d426, 0x113d42c
ABSOLUTE_POSITION, REQUEST_STATUS = UI_INFO + 0x793c, UI_INFO + 0xc4f8
RAM, STACK = 0x2000000, 0x1000000
GEOMETRY_SAMPLE, GEOMETRY_STALE = 0x202200, 0x201138
GEOMETRY_PHYSICAL_CHANGED = 0x201139


class NoSymbols:
    def entries(self, name):
        return ()

    def ranges(self, entry):
        return None

    def containing(self, address):
        return None


@pytest.fixture(scope='module')
def request_payload(tmp_path_factory):
    from elftools.elf.elffile import ELFFile
    profile = build_cpu.PROFILES['xprocessor-pro-mods']
    toolchain = build_toolchain.resolve(profile.toolchain,ROOT,build_toolchain.native_root(ROOT))
    if not toolchain.cc.is_file(): return None
    build_toolchain.verify_host_tools(profile.toolchain,ROOT,toolchain.root)
    source = Path(__file__).resolve().parents[1]/'request.c'
    target = json.loads((ROOT/'decomp/mods/targets/xt20-211.json').read_text())
    bindings = {name:int(target['symbols'][name],16) for name in (
        'ui_mode','mf_absolute_reference_target','ui_update_record_release_eligibility',
        'ui_request_record_focus_execution','ui_record_control_dispatch_candidate','dispatch_current_task')}
    bindings['FM_FocusXpp_frameSnapshot'] = 0x210100
    bindings['FM_FocusXpp_hyperfocalMatches'] = 0x210200
    root = tmp_path_factory.mktemp('request-payload')
    elf_path = root/'request.elf'
    subprocess.run([str(toolchain.cc),*shlex.split(profile.flags),*shlex.split(profile.defaults),
        '-ffreestanding','-nostdlib','-Wall','-Wextra','-Werror',
        '-I',str(ROOT/'decomp/mods/lib/hyperfocal/include'),
        '-I',str(ROOT/'decomp/mods/lib/hyperfocal-distance/include'),str(source),
        '-Wl,-Ttext=0x600000','-Wl,-e,FM_FocusXpp_submitReference',
        *(f'-Wl,--defsym,{name}={address:#x}' for name,address in bindings.items()),
        '-o',str(elf_path)],check=True)
    digest=lambda path:hashlib.sha256(path.read_bytes()).hexdigest()
    (root/'build.json').write_text(json.dumps(dict(cpu=profile.identifier,
        compiler_sha256=digest(toolchain.cc),source_sha256=digest(source),
        header_sha256=digest(source.with_suffix('.h')),elf_sha256=digest(elf_path),bindings=bindings),indent=2))
    with elf_path.open('rb') as f:
        elf=ELFFile(f)
        images=[(section.name,section['sh_addr'],section.data()) for section in elf.iter_sections()
            if section['sh_flags']&2 and section['sh_type']=='SHT_PROGBITS' and section['sh_size']]
        symbol=next(s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()
                    if s.name=='FM_FocusXpp_submitReference')
    return images,symbol


@pytest.fixture(scope='module')
def stock(tmp_path_factory,request_payload):
    from fujimod.emulator.board import make_board
    from fujimod.emulator.definition import Definition
    from fujimod.emulator.driver_harness import DriverHarness
    from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
    from fujimod.emulator.harness_memory import MemoryLayout
    from fujimod.emulator.routine_board import RoutineBoard
    entry = registry.load('xt20-211')
    if not registry.source_path(entry).is_file():
        pytest.skip('needs xt20-211 firmware')
    image, _, _ = xpp_mods.base_image('xt20-211')
    rows = {r['name']: r for r in csv.DictReader(
        stock_facts.ledger_file('xt20-211', 'symbols.tsv').open(), delimiter='\t')}
    names = ('ui_set_mf_move_pulses', 'ui_request_record_focus_execution',
             'ui_update_record_release_eligibility', 'ui_has_focus_target', 'lens_cached_focus_position',
             'lens_focus_position', 'lens_focus_status', 'lens_relative_focus_target',
             'ui_submit_record_mf', 'record_build_relative_mf_message',
             'record_build_absolute_mf_message', 'mf_position_to_request_word',
             'mf_position_to_request_word_bridge', 'mf_position_low_halfword',
             'lens_resolve_reference_focus_target', 'lens_correct_focus_direction',
             'lens_queue_reference_focus_target', 'lens_control_send_request',
             'lens_position_to_table_value', 'lens_table_value_to_position',
             'lens_position_table_search_literal', 'lens_value_table_search_literal',
             'lens_refresh_focus_position')
    bindings, images = {}, []
    for name in names:
        row = rows[name]
        address, end = int(row['address'], 16), int(row['end'], 16)
        data = image.data[address:end]
        assert hashlib.sha256(data).hexdigest() == row['sha256']
        bindings[name] = address
        images.append(CodeImage(name, address, data))
    if request_payload is not None:
        images.extend(CodeImage(name,address,data) for name,address,data in request_payload[0])
        bindings['FM_FocusXpp_submitReference']=request_payload[1]
    for name in ('ui_record_focus_event_class', 'ui_exe_record','ui_record_control_dispatch_candidate'):
        bindings[name] = int(rows[name]['address'], 16)
        images.append(CodeImage(name + ' explicit stub', bindings[name], bytes.fromhex('1eff2fe1')))
    sinks = {'task': 0xce2160, 'message': 0xce2ce4, 'token': 0x14d6380,
             'profile': 0xd0ec1c, 'reference_offset': 0xd0f974,
             'reference_map': 0xd11bd4, 'context_map': 0xd10a54, 'cfg16': 0xcd7840,
             'cfg8': 0xcd7830, 'table_base': 0xd11ddc, 'divide64': 0xde3a74,
             'lens_unavailable': 0xd0ddf4, 'yield': 0xce266c,
             'focus_query': 0xd3c470, 'wait_reply': 0xd3ca14, 'error_log': 0xce9bd0,
             'sample':0x210100,'geometry_match':0x210200,
             'permission_role':0xbf0040,'permission_ring':0xc0c3e0,
             'permission_busy':0xc15c64,'permission_pending':0xbf0750,
             'permission_special':0xc0c5b8,'permission_path':0xc0c49c,
             'permission_cookie':0xbf090c,'permission_match':0xbf093c,
             'permission_capture':0xc0c470}

    for name, address in sinks.items():
        images.append(CodeImage(name + ' explicit sink', address, bytes.fromhex('1eff2fe1')))
    execution = dict(processors=[dict(model='cortex-a7', released=True, mprofile=None, rprofile=None,
        registers=[['Pstate', 0x13], ['Sp', STACK]])], ram=[dict(base=0, size=RAM)],
        mappings=[dict(core=0, address=0, physical=0, size=RAM, permissions=7)],
        dma_mappings=[dict(address=0, physical=0, size=RAM, permissions=3)],
        peripherals=[], decoders=[], instructions_per_tick=[1, 1])
    devices = dict(kind='xpp', cpus=[dict(mpidr=0x80000000, configuration_base=0xffff0000,
        cycles_per_tick=64)], gic=dict(distributor=0xffff1000, cpu_interface=0xffff2000, lines=256), nodes=[])
    board = make_board(Definition(execution, devices, ()), {})
    caller = RoutineBoard(board, cpu_identity=(None,), device_graph={},
                          input_manifest={'scene': {}, 'assets': {}})
    harness = DriverHarness(HarnessInputs(board=caller, memory=MemoryLayout((0, RAM), (), ()),
        images=tuple(images), reserved_images=(), caller=CallerLayout(0x1000, STACK, (0x200000, 0x210000)),
        symbols=NoSymbols(), observed_memory=((0, RAM),)), ram_fixture=(), fetch_guard=True)
    calls, receipts = [], []
    def event_class(context):
        calls.append(('class', context.arg(0)))
        return 0x1234
    def request(context):
        calls.append(('request', *(context.arg(i) for i in range(5))))
        return 0
    harness.stub(bindings['ui_record_focus_event_class'], event_class, label='explicit event-class result')
    harness.stub(bindings['ui_exe_record'], request, label='request construction sink; no UI dispatch')
    harness.write(0x201008, b'\1')
    harness.stub(sinks['task'], lambda context: context.read(0x201008, 1)[0],
                 label='explicit caller task identity fixture')
    def completion_token(context):
        calls.append(('token', context.arg(0)))
        return 0x2071234
    harness.stub(sinks['token'], completion_token, label='explicit completion token; no event lifecycle')
    def message(context):
        kind, sender, receiver, size, pointer = struct.unpack('<HBBII', context.read(context.arg(1), 12))
        payload = context.read(pointer, size)
        if kind == 0x14a8:
            calls.append(('lens-message', context.arg(0), kind, sender, receiver, size, payload.hex()))
        else:
            calls.append(('message', context.arg(0), kind, sender, receiver, size,
                          payload[0], payload[8:10].hex(), payload[12:16].hex(), payload[16:20].hex()))
        return 0
    harness.stub(sinks['message'], message, label='copied message sink; no recording task or lens dispatch')
    def profile(context):
        calls.append(('profile', context.arg(0)))
        return 0
    def offset(context):
        calls.append(('offset', context.arg(0), context.arg(1)))
        return 1000
    def reference(context):
        calls.append(('reference-map', *(context.arg(i) for i in range(7))))
        return context.arg(0) + 200
    def correction(context):
        calls.append(('context-map', *(context.arg(i) for i in range(4))))
        return context.arg(3) + 300
    def cfg16(context):
        calls.append(('cfg16', context.arg(0)))
        assert context.arg(0) == 0x1a0240
        return 21
    harness.stub(sinks['profile'], profile, label='explicit reference profile mapping result')
    harness.stub(sinks['reference_offset'], offset, label='explicit synthetic reference offset; not lens calibration')
    harness.stub(sinks['reference_map'], reference, label='explicit nonidentity reference-map sink')
    harness.stub(sinks['context_map'], correction, label='explicit nonidentity context-correction sink')
    harness.stub(sinks['cfg16'], cfg16, label='explicit direction-correction configuration value')
    def cfg8(context):
        assert context.arg(0) == 0x1a0009
        return context.read(0x201000, 1)[0]
    def table_base(context):
        calls.append(('table-base', *(context.arg(i) for i in range(4)), context.arg(5)))
        context.write(context.arg(4), struct.pack('<h', 100))
        return 1
    def divide64(context):
        numerator = struct.unpack('<q', struct.pack('<II', context.arg(0), context.arg(1)))[0]
        denominator = struct.unpack('<q', struct.pack('<II', context.arg(2), context.arg(3)))[0]
        assert denominator != 0
        quotient = abs(numerator) // abs(denominator)
        if (numerator < 0) != (denominator < 0):
            quotient = -quotient
        context.set_reg('r1', (quotient >> 32) & 0xffffffff)
        return quotient & 0xffffffff
    harness.stub(sinks['cfg8'], cfg8, label='explicit table bypass configuration fixture')
    harness.stub(sinks['table_base'], table_base, label='explicit synthetic base; no physical calibration')
    harness.stub(sinks['divide64'], divide64, label='explicit signed 64-bit arithmetic sink')
    harness.stub(sinks['lens_unavailable'], lambda context: context.read(0x20100c, 1)[0],
                 label='explicit lens availability predicate fixture')
    harness.stub(sinks['yield'], lambda context: 0, label='explicit scheduler yield sink')
    def focus_query(context):
        calls.append(('focus-query', context.arg(0), context.arg(1)))
        return 0
    def wait_reply(context):
        calls.append(('wait-reply', context.arg(0)))
        return 0
    def error_log(context):
        calls.append(('error-log', context.arg(0), context.arg(1)))
        return 0
    harness.stub(sinks['focus_query'], focus_query, label='explicit lens query sink; no transport')
    harness.stub(sinks['wait_reply'], wait_reply, label='explicit completed wait; reply RAM is a fixture')
    harness.stub(sinks['error_log'], error_log, label='explicit native diagnostic sink')
    sample_calls = [0]
    geometry_calls = [0]
    def sample(context):
        sample_calls[0] += 1
        flag = context.read(0x201130,1)[0]
        if flag == 5 or (flag == 3 and sample_calls[0] % 2 == 0): return 0
        epoch = 2 if flag == 1 and sample_calls[0] % 2 == 0 else 1
        position = 201 if flag == 2 and sample_calls[0] % 2 == 0 else 200
        if context.read(GEOMETRY_PHYSICAL_CHANGED,1)[0]:position=201
        changed=sample_calls[0]%2==0
        direction=0 if flag==6 and changed else 1
        iris=1 if flag==7 and changed else 0
        native_context=26 if flag==8 and changed else 25
        context.write(context.arg(0),struct.pack('<IIiIII',epoch,sample_calls[0],position,
                                               direction,iris,native_context))
        return 1
    harness.stub(sinks['sample'],sample,label='explicit accepted frame snapshot fixture; serial advances on every read')
    def geometry_match(context):
        geometry_calls[0] += 1
        pointer = context.arg(0)
        calls.append(('geometry', pointer))
        if context.read(0x201130,1)[0]==10 and geometry_calls[0]==2:
            context.write(GEOMETRY_PHYSICAL_CHANGED,b'\1')
        return int(pointer == GEOMETRY_SAMPLE and not context.read(GEOMETRY_STALE, 1)[0])
    harness.stub(sinks['geometry_match'], geometry_match,
                 label='explicit geometry freshness boundary; no optical calculation')
    def permission_role(context):
        role=context.arg(0)
        assert role in (0x18,0x17,0x1b)
        calls.append(('role',role))
        return context.read(0x201100+(0x18,0x17,0x1b).index(role),1)[0]
    harness.stub(sinks['permission_role'],permission_role,label='explicit native role predicate')
    def predicate(name,index):
        def value(context):
            calls.append((name,context.arg(0)))
            if name == 'permission_path' and context.read(0x201130,1)[0] == 4:
                context.write(0x11cf044,b'\x09')
            if name == 'permission_path' and context.read(0x201130,1)[0] == 9:
                context.write(GEOMETRY_STALE,b'\x01')
            return context.read(0x201100+index,1)[0]
        return value
    for index,name in enumerate(('permission_ring','permission_busy','permission_pending',
        'permission_special','permission_path','permission_match','permission_capture'),3):
        harness.stub(sinks[name],predicate(name,index),label='explicit '+name+' predicate')
    def cookie(context):
        calls.append(('permission_cookie',context.arg(0)))
        context.set_reg('r1',0x55667788)
        return 0x11223344
    harness.stub(sinks['permission_cookie'],cookie,label='explicit native64bit permission token')
    def dispatch(context):
        calls.append(('dispatch',struct.unpack('<h',context.read(ABSOLUTE_POSITION,2))[0]))
        return 17
    harness.stub(bindings['ui_record_control_dispatch_candidate'],dispatch,
                 label='explicit UI dispatch boundary; no UI state transition or lens movement')
    root = tmp_path_factory.mktemp('snap-stock-primitives')
    def call(name, *args):
        if name=='FM_FocusXpp_submitReference' and request_payload is None:
            pytest.skip('needs pinned XPP Arm GNU13.2.Rel1 compiler')
        sample_calls[0]=0
        geometry_calls[0]=0
        stores = ((ABSOLUTE_POSITION,ABSOLUTE_POSITION+2),(PULSES,PULSES+2),
                  (0x202000,0x202004),(0x11cf044,0x11cf045)) if name=='FM_FocusXpp_submitReference' else \
                 ((REQUEST_STATUS, REQUEST_STATUS + 4),) if name == 'ui_submit_record_mf' else \
                 ((PULSES, PULSES + 2),) if name.startswith('ui_') else \
                 ((LENS_CACHE, LENS_CACHE + 2),) if name == 'lens_refresh_focus_position' else ()
        result = harness.call(bindings[name], args, max_instructions=10000, record_stores=True,
                              allowed_stores=stores,registers={'cpacr':15<<20,'fpexc':1<<30})
        receipts.append(dict(name=name, args=args, result=result))
        (root / 'receipts.json').write_text(json.dumps(receipts, indent=2, default=str))
        assert result['returned'] and result['failure'] is None, result
        return result
    yield harness, call, calls
    board.close()


@pytest.mark.parametrize('amount', [-32768, -123, 0, 123, 32767])
def test_stock_move_amount_writes_only_its_signed_halfword(stock, amount):
    harness, call, _ = stock
    harness.write(PULSES - 4, b'\xa5' * 10)
    call('ui_set_mf_move_pulses', amount & 0xffffffff)
    expected = b'\xa5' * 4 + struct.pack('<h', amount) + b'\xa5' * 4
    assert harness.read(PULSES - 4, 10) == expected


def test_stock_focus_request_uses_xpp_execution_id_and_caller_policy(stock):
    harness, call, calls = stock
    calls.clear()
    harness.write(UI_INFO, struct.pack('<I', 0x4321))
    call('ui_request_record_focus_execution', 2)
    assert calls == [('class', 0x4321), ('request', 0x65, 2, 0x1234, 0, 0)]


@pytest.mark.parametrize('focus_mode', [1, 2])
def test_non_mf_stock_permission_refuses_and_clears_the_move(stock, focus_mode):
    harness, call, _ = stock
    harness.write(FOCUS_MODE, bytes([focus_mode]))
    harness.write(PULSES, struct.pack('<h', 123))
    result = call('ui_update_record_release_eligibility', 0)
    assert result['registers']['r0'] == 0
    assert harness.read(PULSES, 2) == b'\0\0'


@pytest.mark.parametrize('position', [-32768, -123, 0, 123, 32767])
def test_lens_cache_readback_is_signed_and_does_not_change_neighbors(stock, position):
    harness, call, _ = stock
    before = b'\xa5'*4 + struct.pack('<h', position) + b'\xa5'*10
    harness.write(LENS_CACHE - 4, before)
    for name in ('lens_cached_focus_position', 'lens_focus_position'):
        result = call(name)
        assert result['registers']['r0'] == position & 0xffffffff
        assert harness.read(LENS_CACHE - 4, len(before)) == before


@pytest.mark.parametrize('invalid,busy,expected', [
    (0, 0, 0), (0, 1, 1), (0, 2, 0), (1, 0, 2), (1, 1, 2), (2, 1, 1)])
def test_lens_status_prioritizes_invalid_then_busy(stock, invalid, busy, expected):
    harness, call, _ = stock
    harness.write(LENS_INVALID, bytes([invalid]))
    harness.write(LENS_BUSY, bytes([busy]))
    assert call('lens_focus_status')['registers']['r0'] == expected
    assert harness.read(LENS_INVALID, 1) == bytes([invalid])
    assert harness.read(LENS_BUSY, 1) == bytes([busy])


@pytest.mark.parametrize('position,delta,expected', [
    (-123, 50, -73), (123, -50, 73), (-32768, -1, -32768),
    (32767, 1, 32767), (-32768, 32767, -1), (32767, -32768, -1),
    (32760, 7, 32767), (-32760, -8, -32768)])
def test_relative_target_saturates_numeric_range_without_changing_cache(stock, position, delta, expected):
    harness, call, _ = stock
    harness.write(LENS_CACHE, struct.pack('<h', position))
    result = call('lens_relative_focus_target', delta & 0xffffffff)
    assert result['registers']['r0'] == expected & 0xffffffff
    assert harness.read(LENS_CACHE, 2) == struct.pack('<h', position)


@pytest.mark.parametrize('position', [-32767, -123, 0, 123, 32767])
def test_absolute_mf_submission_preserves_target_bits_through_stock_packet_builders(stock, position):
    harness, call, calls = stock
    calls.clear()
    harness.write(ABSOLUTE_POSITION, struct.pack('<h', position))
    harness.write(REQUEST_STATUS, b'\xa5'*4)
    result = call('ui_submit_record_mf', 3, 0)
    assert result['registers']['r0'] == 0
    assert calls[0] == ('token', 0x2070000)
    packet = calls[1]
    assert packet[:7] == ('message', 3, 0x20f, 1, 3, 20, 2)
    assert packet[8:] == (struct.pack('<I', position & 0xffff).hex(), '34120702')
    assert harness.read(REQUEST_STATUS, 4) == b'\0'*4
    assert harness.read(ABSOLUTE_POSITION, 2) == struct.pack('<h', position)
    assert len(calls) == 2


@pytest.mark.parametrize('amount', [-123, 0, 123])
def test_relative_mf_submission_uses_distinct_packet_mode_and_amount_field(stock, amount):
    harness, call, calls = stock
    calls.clear()
    harness.write(PULSES, struct.pack('<h', amount))
    call('ui_submit_record_mf', 2, 0)
    assert calls[0] == ('token', 0x2060000)
    packet = calls[1]
    assert packet[:8] == ('message', 3, 0x20f, 1, 3, 20, 1, struct.pack('<h', amount).hex())
    assert packet[9] == '34120702'
    assert len(calls) == 2


@pytest.mark.parametrize('target', [-123, 0, 123])
def test_native_reference_queue_preserves_callback_and_target_in_lens_control_message(stock, target):
    _, call, calls = stock
    calls.clear()
    call('lens_queue_reference_focus_target', 0x12345678, target & 0xffff)
    payload = struct.pack('<II', 0x12345678, target & 0xffff).hex()
    assert calls == [('lens-message', 0x39, 0x14a8, 1, 0x39, 8, payload)]


def test_reference_target_sentinel_returns_current_without_calibration_calls(stock):
    _, call, calls = stock
    calls.clear()
    result = call('lens_resolve_reference_focus_target', 0x80000000, (-123)&0xffffffff, 1, 0, 25)
    assert result['registers']['r0'] == (-123)&0xffffffff
    assert calls == []


@pytest.mark.parametrize('current,direction,expected', [
    (100, 1, 1551), (2000, 1, 1530), (1530, 1, 1530),
    (100, 0, 1551), (2000, 0, 1530), (1551, 0, 1551),
    (1540, 1, 1530), (1540, 0, 1551)])
def test_reference_target_runs_nonidentity_mapping_then_direction_correction(stock, current, direction, expected):
    _, call, calls = stock
    calls.clear()
    result = call('lens_resolve_reference_focus_target', 30, current, direction, 0, 25)
    assert result['registers']['r0'] == expected
    assert calls[:4] == [('profile', 0), ('offset', 0, 0),
        ('reference-map', 1030, 0, 0, 0, 0, 0, direction),
        ('context-map', 0, 0, 25, 1230)]
    corrected = 1530 + (21 if direction == 0 else 0)
    assert calls[4:] == [('cfg16', 0x1a0240)] * (1 if current == corrected else 2)


@pytest.fixture
def calibrated_table(stock):
    """Synthetic, deliberately nonidentity data; no physical distance units."""
    harness, _, _ = stock
    harness.write(0x201000, b'\0')
    harness.write(0x11e3828, struct.pack('<101H', *(100 + 10*i for i in range(101))))
    for profile in range(2):
        harness.write(0x11464d4 + profile*202,
                      struct.pack('<101h', *(1000 + profile*200 - 20*i for i in range(101))))
    yield stock
    harness.write(0x201000, b'\0')


@pytest.mark.parametrize('profile', [0, 1])
@pytest.mark.parametrize('direction', [0, 1])
@pytest.mark.parametrize('index', [0, 1, 37, 99, 100])
def test_native_lookup_pair_roundtrips_table_knots(calibrated_table, profile, direction, index):
    _, call, calls = calibrated_table
    base = 100 + (21 if direction == 0 else 0)
    position = base + 1000 + profile*200 - 20*index
    scalar = 100 + 10*index
    calls.clear()
    actual = call('lens_table_value_to_position', scalar, profile, 7, 25, direction, 9)
    assert actual['registers']['r0'] == position & 0xffffffff
    assert calls == [('table-base', profile, 7, 25, 9, 0), ('cfg16', 0x1a0240)]
    calls.clear()
    actual = call('lens_position_to_table_value', position & 0xffffffff, profile, 7, 25, direction, 9)
    assert actual['registers']['r0'] == scalar
    assert calls == [('table-base', profile, 7, 25, 9, 0), ('cfg16', 0x1a0240)]


@pytest.mark.parametrize('scalar,expected', [(0, 1100), (99, 1100), (1101, -900), (65535, -900)])
def test_native_forward_lookup_clamps_to_loaded_table(calibrated_table, scalar, expected):
    _, call, _ = calibrated_table
    assert call('lens_table_value_to_position', scalar, 0, 0, 25, 1, 0)['registers']['r0'] == expected & 0xffffffff


@pytest.mark.parametrize('position,expected', [(32767, 100), (1101, 100), (-901, 1100), (-32000, 1100)])
def test_native_inverse_lookup_clamps_to_loaded_table(calibrated_table, position, expected):
    _, call, _ = calibrated_table
    assert call('lens_position_to_table_value', position & 0xffffffff, 0, 0, 25, 1, 0)['registers']['r0'] == expected


def test_native_lookup_uses_reciprocal_interpolation(calibrated_table):
    _, call, _ = calibrated_table
    scale = 0xffffff
    scalar = 475
    i = 37
    magnitude = abs(scale//scalar - scale//470)
    span = abs(scale//480 - scale//470)
    # Stock uses signed division, truncating toward zero.
    expected = 100 + 1000 - 20*i - (20*magnitude)//span
    position = call('lens_table_value_to_position', scalar, 0, 0, 25, 1, 0)['registers']['r0']
    assert position == expected
    reciprocal = scale//470 - (abs(position - (100+1000-20*i))*abs(scale//480-scale//470))//20
    expected_inverse = scale//reciprocal
    assert call('lens_position_to_table_value', position, 0, 0, 25, 1, 0)['registers']['r0'] == expected_inverse


def test_native_lookup_bypass_preserves_distinct_forward_and_inverse_results(calibrated_table):
    harness, call, calls = calibrated_table
    harness.write(0x201000, b'\1')
    calls.clear()
    assert call('lens_position_to_table_value', 333, 0, 7, 25, 0, 9)['registers']['r0'] == 1100
    assert calls == []
    assert call('lens_table_value_to_position', 475, 0, 7, 25, 0, 9)['registers']['r0'] == 121
    assert calls == [('table-base', 0, 7, 25, 9, 0), ('cfg16', 0x1a0240)]


@pytest.fixture
def refresh(stock):
    harness, _, calls = stock
    harness.write(0x201008, b'\x41')
    harness.write(0x20100c, b'\0')
    harness.write(LENS_CACHE-2, b'\xa5\xa5' + struct.pack('<h', -123) + b'\xa5\xa5')
    harness.write(0x11de1cb, b'\0')
    calls.clear()
    yield stock
    harness.write(0x201008, b'\1')
    harness.write(0x20100c, b'\0')


@pytest.mark.parametrize('position', [-32767, -200, 0, 200, 32767])
def test_refresh_accepts_signed_reply_and_only_changes_position_cache(refresh, position):
    harness, call, calls = refresh
    harness.write(0x11de1c4, struct.pack('<h', position))
    result = call('lens_refresh_focus_position', 7)
    assert result['registers']['r0'] == 0
    assert result['stores'] == [(LENS_CACHE, 2, position & 0xffff, 0xd3ce90)]
    assert harness.read(LENS_CACHE-2, 6) == b'\xa5\xa5'+struct.pack('<h', position)+b'\xa5\xa5'
    assert calls == [('focus-query', 0xd3b9d8, 7), ('wait-reply', 2)]


def test_refresh_rejected_sentinel_returns_zero_but_keeps_old_position(refresh):
    harness, call, calls = refresh
    harness.write(0x11de1c4, struct.pack('<h', -32768))
    result = call('lens_refresh_focus_position', 7)
    assert result['registers']['r0'] == 0 and result['stores'] == []
    assert harness.read(LENS_CACHE-2, 6) == b'\xa5\xa5'+struct.pack('<h', -123)+b'\xa5\xa5'
    assert calls == [('focus-query', 0xd3b9d8, 7), ('wait-reply', 2),
                     ('error-log', 0x41, 0xe5baf4)]


def test_refresh_error_reply_keeps_old_cache_and_returns_error(refresh):
    harness, call, calls = refresh
    harness.write(0x11de1c4, struct.pack('<h', 200))
    harness.write(0x11de1cb, b'\1')
    result = call('lens_refresh_focus_position', 7)
    assert result['registers']['r0'] == 0x86 and result['stores'] == []
    assert harness.read(LENS_CACHE, 2) == struct.pack('<h', -123)
    assert calls == [('focus-query', 0xd3b9d8, 7), ('wait-reply', 2)]


def test_refresh_unavailable_lens_skips_query_and_preserves_old_cache(refresh):
    harness, call, calls = refresh
    harness.write(0x20100c, b'\1')
    result = call('lens_refresh_focus_position', 7)
    assert result['registers']['r0'] == 0x86 and result['stores'] == []
    assert harness.read(LENS_CACHE, 2) == struct.pack('<h', -123)
    assert calls == []


def test_refresh_wrong_task_returns_zero_without_refreshing(refresh):
    harness, call, calls = refresh
    harness.write(0x201008, b'\1')
    result = call('lens_refresh_focus_position', 7)
    assert result['registers']['r0'] == 0 and result['stores'] == []
    assert harness.read(LENS_CACHE, 2) == struct.pack('<h', -123)
    assert calls == [('error-log', 1, 0xe5badc)]


@pytest.fixture
def permission(stock):
    h,call,calls=stock
    h.write(0x201100,bytes(0x40));h.write(0x11cf044,b'\3')
    h.write(UI_INFO,struct.pack('<I',0))
    h.write(FOCUS_MODE,b'\0');h.write(0x1158d54,b'\0')
    for a in (0x11cf4d1,0x11d0847,0x1159263,0x1158dda,0x115926c,
              0x11cff62,0x11cfa24,0x11cfa75,0x11d12be): h.write(a,b'\0')
    h.write(ABSOLUTE_POSITION,struct.pack('<h',30000))
    h.write(0x202000,b'\xa5'*4);calls.clear()
    h.write(GEOMETRY_STALE,b'\0')
    h.write(GEOMETRY_PHYSICAL_CHANGED,b'\0')
    yield h,call,calls



def submit(h,call,start=200,context=1,reference=123,output=0x202000,
           direction=1,iris=0,native_context=25,expected=0x202100,geometry=0,
           geometry_epoch=None,geometry_serial=99,geometry_position=None,
           geometry_direction=None,geometry_iris=None,geometry_context=None):
    if expected:
        h.write(expected,struct.pack('<IIiIII',context,1,start,direction,iris,native_context))
    if geometry:
        h.write(geometry,struct.pack('<IIiIII',
            context if geometry_epoch is None else geometry_epoch,
            geometry_serial,
            start if geometry_position is None else geometry_position,
            direction if geometry_direction is None else geometry_direction,
            iris if geometry_iris is None else geometry_iris,
            native_context if geometry_context is None else geometry_context))
    return call('FM_FocusXpp_submitReference',expected,reference&0xffffffff,geometry,output)

@pytest.mark.parametrize('gate',list(range(13)))
def test_native_mf_permission_rejects_each_stock_guard(permission,gate):
    h,call,calls=permission
    if gate < 3: h.write(0x201100+gate,b'\1')
    elif gate==3: h.write(FOCUS_MODE,b'\1')
    elif gate==4: h.write(0x201103,b'\1')
    elif gate==5: h.write(0x201104,b'\1')
    elif gate==6: h.write(0x11d0847,b'\1')
    elif gate==7:
        h.write(0x1159263,b'\1');h.write(0x115926c,b'\1');h.write(0x201106,b'\1')
    elif gate in (8,9,10,11):
        h.write(0x201107,b'\1')
        if gate>=9: h.write(0x1158d54,b'\x1f')
        if gate>=10: h.write(0x11cfa24,b'\1')
        if gate==10: h.write(0x201108,b'\1')
        if gate==11: h.write(0x201109,b'\1')
    else: h.write(0x11cfa75,b'\1');h.write(0x11d12be,b'\2')
    assert call('ui_update_record_release_eligibility',0)['return_value']==0
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    calls.clear()
    assert submit(h,call)['return_value']==0
    assert not any(x[0] in ('request','dispatch') for x in calls)
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    assert h.read(0x202000,4)==b'\xa5'*4


@pytest.mark.parametrize('path',['idle','direct','final','tail'])
def test_native_mf_permission_accepts_stock_eligible_paths(permission,path):
    h,call,calls=permission
    if path=='direct': h.write(0x201107,b'\1');h.write(0x201105,b'\1')
    if path=='final':
        h.write(0x201107,b'\1');h.write(0x1158d54,b'\x1f');h.write(0x11cfa24,b'\1')
    if path=='tail': h.write(0x11cfa75,b'\1')
    assert call('ui_update_record_release_eligibility',0)['return_value']==1
    assert not any(x[0] in ('request','dispatch') for x in calls)


@pytest.mark.parametrize('reference',[-32767,-123,0,123,32767])
def test_absolute_request_helper_uses_native_permission_then_policy3(permission,reference):
    h,call,calls=permission
    assert submit(h,call,reference=reference)['return_value']==1
    assert struct.unpack('<i',h.read(0x202000,4))[0]==17
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',reference)
    assert [x for x in calls if x[0] in ('class','request','dispatch')] == [
        ('class',0),('request',0x65,3,0x1234,0,0),('dispatch',reference)]


def test_absolute_request_helper_accepts_matching_geometry_with_stock_policy3(permission):
    h,call,calls=permission
    assert submit(h,call,geometry=GEOMETRY_SAMPLE,geometry_serial=2,
                  geometry_position=201,geometry_direction=0)['return_value']==1
    assert [x for x in calls if x[0]=='geometry'] == [
        ('geometry',GEOMETRY_SAMPLE),('geometry',GEOMETRY_SAMPLE)]
    assert [x for x in calls if x[0] in ('class','request','dispatch')] == [
        ('class',0),('request',0x65,3,0x1234,0,0),('dispatch',123)]


@pytest.mark.parametrize('kwargs',[{'geometry_epoch':2},{'geometry_iris':1},
    {'geometry_context':26}])
def test_absolute_request_helper_rejects_geometry_from_another_calibration(permission,kwargs):
    h,call,calls=permission
    result=submit(h,call,geometry=GEOMETRY_SAMPLE,**kwargs)
    assert result['return_value']==0 and not result['stores']
    assert calls==[('geometry',GEOMETRY_SAMPLE)]
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    assert h.read(0x202000,4)==b'\xa5'*4


def test_absolute_request_helper_rejects_stale_geometry_before_native_permission(permission):
    h,call,calls=permission
    h.write(GEOMETRY_STALE,b'\1')
    result=submit(h,call,geometry=GEOMETRY_SAMPLE)
    assert result['return_value']==0 and not result['stores']
    assert calls == [('geometry',GEOMETRY_SAMPLE)]
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    assert h.read(0x202000,4)==b'\xa5'*4


def test_absolute_request_helper_rechecks_geometry_after_native_permission(permission):
    h,call,calls=permission
    h.write(0x201130,b'\x09')
    h.write(PULSES,struct.pack('<h',123))
    result=submit(h,call,geometry=GEOMETRY_SAMPLE)
    assert result['return_value']==0 and not result['stores']
    assert [x for x in calls if x[0]=='geometry'] == [
        ('geometry',GEOMETRY_SAMPLE),('geometry',GEOMETRY_SAMPLE)]
    assert any(x[0]=='permission_path' for x in calls)
    assert not any(x[0] in ('request','dispatch') for x in calls)
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    assert h.read(0x202000,4)==b'\xa5'*4
    # Successful native permission leaves the relative amount intact here;
    # refusing stale geometry must not add cleanup or target publication.
    assert h.read(PULSES,2)==struct.pack('<h',123)


def test_absolute_request_helper_checks_physical_frame_after_last_geometry_read(permission):
    h,call,calls=permission
    h.write(0x201130,b'\x0a')
    result=submit(h,call,geometry=GEOMETRY_SAMPLE)
    assert result['return_value']==0 and not result['stores']
    assert h.read(GEOMETRY_PHYSICAL_CHANGED,1)==b'\1'
    assert not any(x[0] in ('request','dispatch') for x in calls)
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    assert h.read(0x202000,4)==b'\xa5'*4


@pytest.mark.parametrize('reference',[-32768,30000,32768,-32769])
def test_absolute_request_helper_refuses_invalid_or_unset_reference(permission,reference):
    h,call,calls=permission
    assert submit(h,call,reference=reference)['return_value']==0
    assert not calls
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    assert h.read(0x202000,4)==b'\xa5'*4


@pytest.mark.parametrize('flag',[1,2,3,4,5,6,7,8])
def test_absolute_request_helper_refuses_stale_context_position_or_lost_sample(permission,flag):
    h,call,calls=permission
    h.write(0x201130,bytes([flag]))
    assert submit(h,call)['return_value']==0
    assert not any(x[0] in ('request','dispatch') for x in calls)
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    assert h.read(0x202000,4)==b'\xa5'*4


@pytest.mark.parametrize('mode',[0,1,4,5,6,9,10,12,14])
def test_absolute_request_helper_refuses_outside_rec_without_stock_calls(permission,mode):
    h,call,calls=permission
    h.write(0x11cf044,bytes([mode]))
    result=submit(h,call)
    assert not result['return_value'] and not result['stores'] and not calls


@pytest.mark.parametrize('reference',[-32768,-32767,-123,0,123,29999,30000,30001,32767])
def test_native_mf_target_presence_uses_30000_as_unset(permission,reference):
    h,call,calls=permission
    h.write(ABSOLUTE_POSITION,struct.pack('<h',reference))
    result=call('ui_has_focus_target')
    assert result['return_value']==int(reference!=30000)
    assert not result['stores'] and not calls


@pytest.mark.parametrize('start,context,output',[(200,0,0x202000),(200,1,0),(201,1,0x202000),(-32768,1,0x202000)])
def test_absolute_request_helper_refuses_missing_or_incompatible_inputs(permission,start,context,output):
    h,call,calls=permission
    result=submit(h,call,start=start,context=context,output=output)
    assert not result['return_value'] and not result['stores'] and not calls
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    assert h.read(0x202000,4)==b'\xa5'*4


@pytest.mark.parametrize('kwargs',[{'direction':2},{'direction':0},{'iris':1},
    {'native_context':26},{'expected':0}])
def test_absolute_request_helper_refuses_missing_or_mismatched_frame(permission,kwargs):
    h,call,calls=permission
    result=submit(h,call,**kwargs)
    assert result['return_value']==0 and not result['stores'] and not calls
    assert h.read(ABSOLUTE_POSITION,2)==struct.pack('<h',30000)
    assert h.read(0x202000,4)==b'\xa5'*4


@pytest.mark.parametrize('task',[0,2,0x41,0xff])
def test_absolute_request_helper_only_submits_from_the_ui_task(permission,task):
    h,call,calls=permission
    h.write(0x201008,bytes([task]))
    result=submit(h,call)
    assert result['return_value']==0 and not result['stores'] and not calls
