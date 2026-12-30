"""Capture stock X70 REC display objects at the completed-update boundary."""
import json
import struct
from bisect import bisect_right
from collections import Counter, defaultdict
from pathlib import Path

import pytest
from fujimod.emulator import registers

from decomp.mods.focalized_ui.walkthroughs._osd_frame import (
    INFO, INFORMATION_OFF, ITEM_TEXT, STANDARD, capture_claimed, capture_updates, copied_lists, read_at,
    read_u16, read_u32)
from decomp.mods.lib.tests import modtest
from emulator.viewer.x70_110.walkthrough import TICKS_PER_SECOND, X70Camera
from tools import firmware_registry, function_bounds
from tools.walkthroughs.inventory import Inventory


LISTS = 0x0184bcf8
POOL = 0x0184c160
OBJECTS = POOL + 0x5c
OBJECT_SIZE = 0xd4
OBJECTS_END = OBJECTS + 20 * 128 * OBJECT_SIZE
UPDATE_ENTRY = 0x01b373d0
# Decompiled stock 0x01b373d0 starts with stmdb sp!, {r3,r4,r11,lr}.
STOCK_UPDATE_ENTRY_WORD = 0xe92d4818
PACKET_DRAW = 0x019cb9bc
APPEND_OBJECT = 0x01b383b0
DISPLAY_MODE = 0x00ca6cf0 + 0xf0
LCD_SELECTOR = 0x00c6431c
ITEM_ARTWORK, ITEM_SOLID, ITEM_IMAGE = 1, 2, 3
SOLID_BOX_ARTWORK = 0xff000000
PLACEHOLDERS = [[0, 0, 0, 255], [255, 255, 255, 255], [255, 0, 0, 255]]
OSD_CAPTURE_PROBE = Path(__file__).resolve().parent / 'osd-capture-probe'
WIFI_KEY_REFUSED_HOOK = 0x01e39844

MODE_NAMES = {STANDARD: 'standard', INFO: 'INFO', INFORMATION_OFF: 'information off'}
KEY_LOCK = 0x1d2


def decode_text(board, pointer):
    if not pointer:
        return None
    raw = read_at(board, pointer, 128)
    text = raw.decode('utf-16-le', errors='replace').split('\0', 1)[0]
    return text[:64]


def object_record(board, bank, index, pointer):
    address = pointer & 0x3fffffff
    if not OBJECTS <= address < OBJECTS_END or (address - OBJECTS) % OBJECT_SIZE:
        raise AssertionError(f'object pointer {pointer:#010x} is outside the stock pool')
    raw = read_at(board, pointer, OBJECT_SIZE)
    kind = read_u32(raw, 0x14)
    identifier = read_u32(raw, 0x08)
    text_pointer = read_u32(raw, 0x0c)
    components = [list(raw[0x57 + 4 * color:0x5b + 4 * color]) for color in range(3)]
    record = {
        'list_bank': bank,
        'bank': raw[0x56],
        'index': index,
        'address': f'{address:#010x}',
        'kind': kind,
        'data_pointer': f'{text_pointer:#010x}' if text_pointer else None,
        'palette_initialized': read_u32(raw, 0x50),
        'identifier': f'{identifier:#010x}',
        'packed_bounds': read_u32(raw, 0x48),
        'offset_y': read_u32(raw, 0x44),
        'clip_x': read_u16(raw, 0x34),
        'clip_y': read_u16(raw, 0x36),
        'clip_width': read_u16(raw, 0x38),
        'clip_height': read_u16(raw, 0x3a),
        'x': struct.unpack_from('<h', raw, 0x30)[0],
        'y': struct.unpack_from('<h', raw, 0x32)[0],
        'width': read_u16(raw, 0x2a),
        'height': read_u16(raw, 0x2c),
        'palette': read_u16(raw, 0x40),
        'bound_width': read_u16(raw, 0x4c),
        'bound_height': read_u16(raw, 0x4e),
        'scale_x': read_u16(raw, 0x18),
        'scale_y': read_u16(raw, 0x1a),
        'source_width': read_u16(raw, 0x24),
        'source_height': read_u16(raw, 0x26),
        'pitch': read_u16(raw, 0x28),
        'components_high_to_low': components,
        'option_primary': raw[0x54],
        'option_secondary': raw[0x55],
    }
    if kind == 1:
        record['text'] = decode_text(board, text_pointer)
    else:
        record['artwork_id'] = f'{identifier:#010x}'
    return record


def expected_item(record, texts, pixels):
    """The item the EXR II adapter makes of one stock object, or None; text
    lines append to texts, and an image's copy to pixels (its word count)."""
    kind = record['kind']
    if kind not in (1, 2, 5, 6) or not record['width'] or not record['height']:
        return None
    x, y = record['x'], record['y']
    if record['clip_width'] and record['clip_height']:
        clip = (record['clip_x'], record['clip_y'], record['clip_x'] + record['clip_width'],
                record['clip_y'] + record['clip_height'])
    else:
        clip = (x, y, x + record['width'], y + record['height'])
    item = {'kind': kind, 'x': x, 'y': y, 'width': record['width'],
            'height': record['height'], 'clip': clip}
    zero = [[0, 0, 0, 0]] * 3
    if kind == 1:
        if not record.get('text'):
            return None
        texts.append(record['text'])
        return {**item, 'type': ITEM_TEXT, 'identifier': f'{len(texts) - 1:#010x}',
                'source_width': 0, 'source_height': 0, 'pitch': 0,
                'components_high_to_low': record['components_high_to_low'],
                'text': record['text']}
    if kind == 2:
        if not record['data_pointer']:
            return None
        offset = pixels[0]
        pixels[0] += record['source_width'] * record['source_height']
        return {**item, 'type': ITEM_IMAGE, 'identifier': f'{offset:#010x}',
                'source_width': record['source_width'],
                'source_height': record['source_height'], 'pitch': record['source_width'],
                'components_high_to_low': zero}
    identifier = int(record['identifier'], 16)
    colors = record['components_high_to_low']
    if not identifier or (kind == 5 and not any(color[3] for color in colors)):
        return None
    solid = kind == 5 and identifier == SOLID_BOX_ARTWORK
    return {**item, 'type': ITEM_SOLID if solid else ITEM_ARTWORK,
            'identifier': f'{0 if solid else identifier:#010x}', 'source_width': 0,
            'source_height': 0, 'pitch': 0,
            'components_high_to_low': PLACEHOLDERS if kind == 6 else colors}


def post_ui_callback(camera, callback_name):
    from emulator.testbed.guest_calls import guest_call

    result = guest_call(
        camera.board, camera.symbols['x70_menu_post'], camera.symbols[callback_name])
    assert result == 0, f"could not post {callback_name} to the UI task"


def run_menu_input_boot(camera):
    """Install packet routing that the paused runtime install leaves to late init.

    The walkthrough runs the runtime build's early boot stage only, so
    x70_menu_post holds its packets until menu_input_boot (FM_BootScreenOn)
    installs the processor that runs them."""
    from emulator.testbed.guest_calls import guest_call

    entry = next((entry for entry in camera.inventory.manifest['inits']
                  if entry.get('stage') == 'late' and entry.get('name') == 'menu_input_boot'),
                 None)
    assert entry is not None, 'the runtime build has no menu_input_boot initializer'
    result = guest_call(camera.board, int(entry['address'], 16),
                        timeout_instructions=10_000_000)
    assert result == 0, f'menu_input_boot returned {result}'


def lcd_scanout(board):
    selector = read_u32(read_at(board, LCD_SELECTOR, 4), 0)
    frame = board.scanout(1 - selector if selector in (0, 1) else 0)
    assert frame is not None and frame.rgb is not None, 'LCD scanout is unavailable'
    return frame.rgb.tobytes()


def compact_object_data(record):
    keys = ('kind', 'data_pointer', 'clip_x', 'clip_y', 'clip_width',
            'clip_height', 'width', 'height', 'bank', 'palette_initialized',
            'identifier', 'option_primary', 'option_secondary', 'palette',
            'packed_bounds', 'bound_width', 'bound_height', 'x', 'y',
            'offset_y', 'scale_x', 'scale_y', 'components_high_to_low')
    return {key: record[key] for key in keys}


def read_lists(board):
    objects = []
    bank_counts = {}
    visited = set()
    for bank in range(20):
        pointer = read_u32(read_at(board, LISTS + bank * 8, 8), 0)
        count = 0
        while pointer:
            address = pointer & 0x3fffffff
            if address in visited:
                raise AssertionError(f'object list repeats {address:#010x}')
            if count == 128:
                raise AssertionError(f'bank {bank} exceeds its 128-object pool')
            visited.add(address)
            raw = read_at(board, pointer, OBJECT_SIZE)
            objects.append(object_record(board, bank, count, pointer))
            pointer = read_u32(raw, 0)
            count += 1
        if count:
            bank_counts[str(bank)] = count
    return {'bank_counts': bank_counts, 'count': len(objects), 'objects': objects}


class OSDProbe:
    def __init__(self, camera):
        self.camera = camera
        self.board = camera.board
        catalog_path = (Path(__file__).resolve().parents[4] /
                        'fujimod/catalog/firmware/x70/1.10/osd-items.generated.json')
        catalog = json.loads(catalog_path.read_text())
        assert catalog['firmware_id'] == 'x70-110'
        self.catalog = catalog
        self.records_by_packet = {}
        for record in catalog['sprite_records']:
            panel, packet = record['id'].split(':', 1)
            assert panel == record['panel']
            packet_address = int(packet, 16)
            assert packet_address not in self.records_by_packet
            self.records_by_packet[packet_address] = record
        self.scene_events_by_draw = {
            int(event['draw'], 16): event['event_id']
            for event in catalog['scene_variants']
        }
        bounds = function_bounds.slice_path(firmware_registry.load('x70-110')).read_text().splitlines()
        self.function_addresses = sorted(int(fields[1], 16) for fields in (line.split('\t') for line in bounds[1:])
                                         if fields[0] == 'main')
        self.calls = 0
        self.capture_mode = None
        self.capture_key = None
        self.capture_gate = None
        self.pending_capture = None
        self.last_calls = []
        self.captures = {}
        self.calls_since_update = []
        self.active_packets = defaultdict(list)
        self.return_points = set()
        self.render_draw_cache = self._canonical(
            camera.symbols['ov48b_render_draw_cache'])
        self.flush_draw_cache = self._canonical(
            camera.symbols['ov48b_flush_draw_cache'])
        self.render_calls = 0
        self.flush_calls = 0
        self.hook_word = None
        self.arm_hook = False
        self.hook_counts = None
        self.hook_updates = 0
        camera.__dict__.setdefault('_probes', {})
        camera.__dict__.setdefault('_observation_probes', {})
        camera.__dict__.setdefault('_input_scope', False)
        for address in (UPDATE_ENTRY, PACKET_DRAW, APPEND_OBJECT,
                        self.render_draw_cache, self.flush_draw_cache):
            self._add_points(address)
        self.previous_observer = camera.board.instruction_observer or camera._breakpoint
        camera.board.instruction_observer = self._dispatch
        self._refresh_points()

    def mode(self):
        return read_u32(read_at(self.board, DISPLAY_MODE, 4), 0)

    @staticmethod
    def _canonical(address):
        return address & 0x3fffffff

    def _add_points(self, address):
        address = self._canonical(address)
        self.camera._probes.setdefault(address, [])
        self.camera._probes.setdefault(address + 0x40000000, [])

    def _refresh_points(self):
        points = sorted(self.camera._probes)
        for core in (0, 1):
            self.board.native.instruction_points(core, points)

    def _add_return_point(self, address):
        address = self._canonical(address)
        if address not in self.return_points:
            self.return_points.add(address)
            self._add_points(address)
            self._refresh_points()

    def _caller_function(self, call_site):
        index = bisect_right(self.function_addresses, call_site) - 1
        if index < 0:
            return None
        return self.function_addresses[index]

    def _dispatch(self, cpu, core, address):
        instruction_address = address
        address = self._canonical(instruction_address)
        if address == PACKET_DRAW:
            self._packet_entry(cpu, core)
        elif address == APPEND_OBJECT:
            self._append_object(cpu, core)
        elif address == UPDATE_ENTRY:
            self._complete_update()
        elif address == self.render_draw_cache:
            self.render_calls += 1
        elif address == self.flush_draw_cache:
            self.flush_calls += 1
        elif address in self.return_points:
            self._packet_return(core, address)
        self.previous_observer(cpu, core, instruction_address)

    def _packet_entry(self, cpu, core):
        packet_address = self._canonical(cpu.reg_read(registers.R0))
        caller_return = self._canonical(cpu.reg_read(registers.LR))
        call_site = self._canonical(caller_return - 4)
        caller_function = self._caller_function(call_site)
        record = self.records_by_packet.get(packet_address)
        record_panel = int(record['panel'], 16) if record else None
        record_matches_caller = record is not None and record_panel == caller_function
        call = {
            'packet_address': f'{packet_address:#010x}',
            'caller_return': f'{caller_return:#010x}',
            'call_site': f'{call_site:#010x}',
            'caller_function': f'{caller_function:#010x}' if caller_function is not None else None,
            'calling_panel': record['panel'] if record_matches_caller else None,
            'catalog_record_candidate': record['id'] if record else None,
            'catalog_record_id': record['id'] if record_matches_caller else None,
            'scene_event_id': self.scene_events_by_draw.get(caller_function),
            'object_addresses': [],
            'return_pc': caller_return,
        }
        self.calls_since_update.append(call)
        self.active_packets[core].append(call)
        self._add_return_point(caller_return)

    def _append_object(self, cpu, core):
        stack = self.active_packets.get(core)
        if stack:
            address = self._canonical(cpu.reg_read(registers.R1))
            stack[-1]['object_addresses'].append(f'{address:#010x}')

    def _packet_return(self, core, address):
        stack = self.active_packets.get(core)
        if stack and stack[-1]['return_pc'] == address:
            stack.pop()

    def _complete_update(self):
        self.calls += 1
        if self.arm_hook:
            word = read_u32(read_at(self.board, UPDATE_ENTRY, 4), 0)
            if word == self.hook_word:
                self.arm_hook = False
                self.hook_counts = (self.render_calls, self.flush_calls)
                self.hook_updates = capture_updates(self.camera)
        calls = self.calls_since_update
        self.calls_since_update = []
        # The copy runs at the end of an update body, so a list captured at
        # the entry is one frame early. Record a list only after two entries
        # agree; that list is what the next copy reads.
        mode = self.mode()
        if self.pending_capture is not None:
            pending_mode, pending_key, previous = self.pending_capture
            self.pending_capture = None
            if mode == pending_mode and pending_key not in self.captures:
                lists = read_lists(self.board)
                signature = [compact_object_data(item) for item in lists['objects']]
                if signature == previous:
                    self._attribute_objects(lists, self.last_calls + calls)
                    self.captures[mode] = {
                        'mode': mode,
                        'mode_name': MODE_NAMES[mode],
                        'probe_call': self.calls,
                        **lists,
                    }
                    if pending_key != mode:
                        self.captures[pending_key] = dict(self.captures[mode], scenario=pending_key)
                else:
                    self.pending_capture = (mode, pending_key, signature)
        mode = self.mode()
        key = self.capture_key if self.capture_key is not None else mode
        if (self.pending_capture is None and mode == self.capture_mode
                and key not in self.captures
                and (self.capture_gate is None or self.capture_gate())):
            lists = read_lists(self.board)
            self.pending_capture = (mode, key,
                                    [compact_object_data(item) for item in lists['objects']])
        self.last_calls = calls

    def _attribute_objects(self, lists, calls):
        by_object = defaultdict(list)
        for call in calls:
            for address in set(call['object_addresses']):
                by_object[address].append(call)
        unattributed = []
        for obj in lists['objects']:
            candidates = by_object.get(obj['address'], [])
            record_ids = {call['catalog_record_id'] for call in candidates}
            if candidates and len(record_ids) == 1 and None not in record_ids:
                obj['catalog_record_id'] = next(iter(record_ids))
                obj['packet_calls'] = [{
                    'packet_address': call['packet_address'],
                    'calling_panel': call['calling_panel'],
                    'caller_function': call['caller_function'],
                    'catalog_record_id': call['catalog_record_id'],
                    'caller_return': call['caller_return'],
                    'call_site': call['call_site'],
                    'scene_event_id': call['scene_event_id'],
                } for call in candidates]
            else:
                obj['unattributed_reason'] = (
                    'no packet append observed' if not candidates else
                    'packet or caller absent from catalog' if None in record_ids else
                    'multiple catalog records emitted this object')
                obj['packet_calls'] = [{
                    'packet_address': call['packet_address'],
                    'calling_panel': call['calling_panel'],
                    'caller_function': call['caller_function'],
                    'catalog_record_candidate': call['catalog_record_candidate'],
                    'catalog_record_id': call['catalog_record_id'],
                    'caller_return': call['caller_return'],
                    'call_site': call['call_site'],
                    'scene_event_id': call['scene_event_id'],
                } for call in candidates]
                unattributed.append(obj)
        lists['unattributed_objects'] = unattributed

    def close(self):
        self.board.instruction_observer = self.previous_observer


def press_disp(camera, control):
    camera.set_input(control, 'pressed', edge=None)
    camera.set_input(control, 'released', edge=None)


def capture_mode(camera, probe, mode, control):
    probe.capture_mode = mode
    probe.capture_key = mode
    probe.capture_gate = None
    for _ in range(8):
        current = probe.mode()
        if current == mode:
            break
        press_disp(camera, control)
        camera.wait_until(lambda: probe.mode() != current,
                          f'DISP changes mode from {current}', seconds=5,
                          track_frames=False)
    assert probe.mode() == mode, f'DISP did not reach {MODE_NAMES[mode]}'
    camera.wait_until(lambda: mode in probe.captures,
                      f'the {MODE_NAMES[mode]} OSD list', seconds=5,
                      track_frames=False, max_run_instructions=500_000)
    capture = probe.captures[mode]
    assert capture['count'] > 0, f'{MODE_NAMES[mode]} produced an empty object list'
    return capture


def verify_capture(camera, probe, capture, hook_word):
    camera.board.write_memory(UPDATE_ENTRY, struct.pack('<I', STOCK_UPDATE_ENTRY_WORD))
    stock_call = probe.calls
    # A completed frame, not the entry whose body is still running: the
    # second entry means the first update after the write has finished.
    camera.wait_until(lambda: probe.calls > stock_call + 1,
                      'the stock-body LCD frame', seconds=5,
                      track_frames=False, max_run_instructions=500_000)
    stock_scanout = lcd_scanout(camera.board)

    probe.hook_word = hook_word
    probe.arm_hook = True
    probe.hook_counts = None
    camera.board.write_memory(UPDATE_ENTRY, struct.pack('<I', hook_word))
    camera.wait_until(lambda: probe.hook_counts is not None and
                      probe.flush_calls > probe.hook_counts[1],
                      'the fallback rasterize and flush', seconds=5,
                      track_frames=False, max_run_instructions=500_000)
    assert probe.render_calls > probe.hook_counts[0], (
        "a fallback frame must still rasterize stock's display")
    copied = copied_lists(camera)
    assert capture_updates(camera) > probe.hook_updates
    assert copied['fallback'] == 0, "every kind stock's shooting display draws translates"
    assert all(1 <= item['bank'] < 20 for item in capture['objects'])
    # The copy is in stock's drawing order: highest bank first, each bank in
    # list order.
    drawing_order = sorted(capture['objects'], key=lambda item: -item['list_bank'])
    texts, pixels = [], [0]
    expected = [item for item in (expected_item(record, texts, pixels) for record in drawing_order)
                if item is not None]
    assert copied['count'] == len(expected)
    assert copied['objects'] == expected
    assert lcd_scanout(camera.board) == stock_scanout, (
        f"Focal list copying changed the {capture['mode_name']} LCD scanout")


@pytest.mark.timeout(600)
def test_stock_shooting_display_objects_follow_native_display_modes(tmp_path):
    inventory = Inventory(modtest.runtime(OSD_CAPTURE_PROBE))
    assert inventory.manifest['target'] == 'x70-110'
    assert inventory.manifest['mode'] == 'runtime'
    mod_names = {item['name'] for item in inventory.manifest['mods']}
    assert {'focalized-ui', 'focalized-ui-osd-capture-probe'} <= mod_names
    assert inventory.manifest['firmware_sha256'] == (
        '7dd5b358a66f38d1fc7dad899a77d35fe4e6ed0edd0ed1d04fbca512d5dc8fd6')
    camera = X70Camera(inventory, tmp_path / 'boot', catalog=inventory.camera_catalog)
    probe = None
    begin_posted = False
    try:
        wifi_hook = next(word for word in inventory.manifest['words']
                         if int(word['address'], 16) == WIFI_KEY_REFUSED_HOOK)
        assert wifi_hook['old'] == '0xebfdcf94'
        assert camera.word(WIFI_KEY_REFUSED_HOOK) == int(wifi_hook['new'], 16)
        run_menu_input_boot(camera)
        post_ui_callback(camera, 'Focalized_osdCaptureProbeBegin')
        begin_posted = True
        camera.wait_until(lambda: capture_claimed(camera),
                          'the OSD capture buffer to begin', seconds=5,
                          track_frames=False)
        probe = OSDProbe(camera)
        assert probe.catalog['firmware_sha256'] == inventory.manifest['firmware_sha256']
        hook_word = read_u32(read_at(camera.board, UPDATE_ENTRY, 4), 0)
        assert hook_word != STOCK_UPDATE_ENTRY_WORD
        assert hook_word >> 24 == 0xea, f'OSD override entry is not a branch: {hook_word:#010x}'
        control = camera._key_control('back')
        captures = []
        for mode in (STANDARD, INFO, INFORMATION_OFF):
            capture = capture_mode(camera, probe, mode, control)
            verify_capture(camera, probe, capture, hook_word)
            captures.append(capture)
        assert {capture['mode'] for capture in captures} == set(MODE_NAMES)
        assert all(capture['objects'] and capture['count'] > 0 for capture in captures)
        unlocked = camera.board.read_memory(camera.symbols['g_00c9bef0'] + KEY_LOCK, 1, 0)[0]
        lock_control = camera._key_control('menu')
        camera.set_input(lock_control, 'pressed', edge=None)
        camera.wait_until(lambda: camera.board.read_memory(
            camera.symbols['g_00c9bef0'] + KEY_LOCK, 1, 0)[0] != unlocked,
            'the control lock', seconds=5, track_frames=False)
        lock_tick = camera.board.virtual_ticks + 2 * TICKS_PER_SECOND
        camera.wait_until(lambda: camera.board.virtual_ticks >= lock_tick,
                          'the control-lock display', seconds=3, until_tick=lock_tick,
                          track_frames=False)
        probe.capture_mode = probe.mode()
        probe.capture_key = 'control lock'
        probe.capture_gate = None
        camera.wait_until(lambda: 'control lock' in probe.captures,
                          'the control-lock OSD list', seconds=5,
                          track_frames=False, max_run_instructions=500_000)
        locked = probe.captures['control lock']
        assert locked['objects'] and locked['count'] > 0
        verify_capture(camera, probe, locked, hook_word)
        captures.append(locked)
        camera.set_input(lock_control, 'released', edge=None)
        print('OSD_CAPTURE ' + json.dumps({
            'target': inventory.manifest['target'],
            'firmware_sha256': inventory.manifest['firmware_sha256'],
            'states': captures,
        }, sort_keys=True))
        catalog_record_ids = {record['id'] for record in probe.records_by_packet.values()}
        expected_unattributed_callers = {
            'standard': Counter(),
            'INFO': Counter(),
            'information off': Counter(),
            'control lock': Counter(),
        }
        for capture in captures:
            scenario = capture.get('scenario', capture['mode_name'])
            assert len(capture['objects']) == (
                sum(bool(obj.get('catalog_record_id')) for obj in capture['objects']) +
                len(capture['unattributed_objects']))
            unattributed_callers = Counter(
                call['caller_function']
                for obj in capture['unattributed_objects']
                for call in obj['packet_calls'])
            assert unattributed_callers == expected_unattributed_callers[scenario], (
                f'{scenario} catalog gaps changed: {unattributed_callers}')
            for obj in capture['objects']:
                if obj.get('catalog_record_id'):
                    assert obj['catalog_record_id'] in catalog_record_ids
                    assert obj['packet_calls']
                    assert all(call['catalog_record_id'] == obj['catalog_record_id']
                               and call['calling_panel'] is not None
                               for call in obj['packet_calls'])
                else:
                    assert obj['unattributed_reason']
                    assert obj['packet_calls'], f"unattributed object has no packet trace: {obj}"
                    assert all(call['caller_function'] is not None for call in obj['packet_calls']), (
                        f"unattributed object has no resolved caller function: {obj}")
                    assert all(call['catalog_record_candidate'] is None
                               and call['catalog_record_id'] is None
                               for call in obj['packet_calls']), (
                        f"unattributed object matched a packet address but not its caller: {obj}")
    finally:
        try:
            if begin_posted and capture_claimed(camera):
                post_ui_callback(camera, 'Focalized_osdCaptureProbeEnd')
                camera.wait_until(lambda: not capture_claimed(camera),
                                  'the OSD capture buffer to end', seconds=5,
                                  track_frames=False)
        finally:
            try:
                if probe is not None:
                    probe.close()
            finally:
                camera.board.close()
