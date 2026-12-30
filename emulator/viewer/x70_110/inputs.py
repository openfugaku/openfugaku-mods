"""X70 1.10 menu input, level pose and descriptor ABI.

This helper is not a device and adds no retained device fields. It replaces an
external ADC sample in the existing PowerInputs tuple, and a level pose
replaces the external accelerometer sample at the checked bus0 endpoint.
Actual ADC and I2C transactions, scanning, debounce, queues, callbacks and
settings run unchanged. Calibration and descriptor layouts come from the
frozen X70 1.10 corpus; physical voltages, button timing and visibility
predicates remain unmeasured.
"""
from __future__ import annotations

import math
import struct

# ui_core_frame_state.h: tree_cursor.flags_20 has 1,000 physical rows.
# A choice picker uses one hidden blank plus up to 999 selectable values.
MAX_MENU_ITEMS = 1000

CHANNEL = 8
RELEASED = 1023
ALIASES = {'menu': 'ok', 'disp': 'back'}
# 'q' (key 0x31) opens SELECT CUSTOM SETTING from REC live view in the
# emulator (decomp/mods/menu-theme README); 0x211 is AE/AF-LOCK, 0x27 is Fn.
# PLAY has no record in this ADC8 table.
KEY_RECORDS = {'up': (2, 0xb636b0), 'down': (3, 0xb636cc),
               'left': (4, 0xb636e8), 'right': (5, 0xb63704),
               'ok': (1, 0xb63774), 'back': (9, 0xb63790), 'q': (0x31, 0xb6373c),
               'fn': (0x27, 0xb63758)}
ADC8_RECORDS = tuple(0xb636b0 + 28 * index for index in range(9))
# Buttons on GPIO pins (key record input kind 2): name -> (key id, record).
# Port/pin and pressed level come from the record (+0xc port<<16|pin,
# +0x12 expected level); K_PLAY is record 47, GPIO2 pin 9, active-low, and
# KEY_DELETE (event 557) is record 48, GPIO3 pin 3.
GPIO_KEY_RECORDS = {'play': (0x0b, 0xb63154 + 47 * 28), 'delete': (0x22d, 0xb63154 + 48 * 28)}
KEY_NAMES = tuple(KEY_RECORDS) + tuple(GPIO_KEY_RECORDS)
TYPE_NAMES = {0: 'STD', 1: 'RECMODE', 2: 'THROUGH', 3: 'FMODE',
              4: 'DIRECT', 5: 'VALLIST', 6: 'KEYBOARD', 7: 'DRV',
              8: 'EXFUNC', 9: 'FUNCTION', 10: 'DUMMY', 11: 'QUICK', 12: 'CTLRING'}

LEVEL_CFG = 0x02068000
LEVEL_SENSOR_ADDRESS = 0x1c


def _number(value, name):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        raise ValueError(f'Level {name} must be a finite number of degrees')
    return float(value)


def _signed_byte(data, offset):
    value = data[offset]
    return value - 256 if value >= 128 else value


def _signed_word(data, offset):
    return int.from_bytes(data[offset:offset + 2], 'little', signed=True)


def _inverse3(matrix):
    a, b, c = matrix[0]
    d, e, f = matrix[1]
    g, h, i = matrix[2]
    determinant = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    if determinant == 0:
        raise ValueError('Level mount matrix is singular')
    return [[(e * i - f * h) / determinant, (c * h - b * i) / determinant,
             (b * f - c * e) / determinant],
            [(f * g - d * i) / determinant, (a * i - c * g) / determinant,
             (c * d - a * f) / determinant],
            [(d * h - e * g) / determinant, (b * g - a * h) / determinant,
             (a * e - b * d) / determinant]]


def level_sensor_node(session):
    """The checked primary I2C node whose endpoint 7 has an accelerometer."""
    graph = session.input_graph()
    nodes = graph.get('devices', {}).get('nodes', ()) if isinstance(graph, dict) else ()
    found = []
    for node in nodes:
        model = node.get('model', {}) if isinstance(node, dict) else {}
        options = model.get('options', {}) if isinstance(model, dict) else {}
        parts = options.get('parts', {}) if isinstance(options, dict) else {}
        if (model.get('kind') == 'i2c' and parts.get('kind') == 'primary'
                and parts.get('sensor_address') == LEVEL_SENSOR_ADDRESS
                and (parts.get('stationary') or 'endpoint7' in options.get('profile', ''))):
            found.append(node.get('name'))
    if len(found) != 1 or not isinstance(found[0], str):
        raise ValueError('Level input requires one checked accelerometer endpoint')
    return found[0]


def level_sensor_gravity(board, *, roll=0.0, pitch=0.0):
    """Convert level pose degrees to the accelerometer's sensor-frame gravity.

    The firmware reads a twelve-bit raw vector, multiplies it by cfgdata's
    signed 3x3 mount matrix, then removes per-axis gain and bias. This inverts
    that chain. The calibrated gravity is
    ``(cos pitch cos roll, -cos pitch sin roll, sin pitch)``: the roll turns
    the in-plane direction, whose positive sense drives the second channel
    negative, and the pitch lifts the third channel. Roll 0 and pitch 0 is
    an upright, level camera. A board whose pose was never set keeps stock's
    fixed sensor sample instead.
    """
    roll = _number(roll, 'roll')
    pitch = _number(pitch, 'pitch')
    if not -180.0 <= roll <= 180.0:
        raise ValueError('Level roll must be within -180..180 degrees')
    if not -90.0 <= pitch <= 90.0:
        raise ValueError('Level pitch must be within -90..90 degrees')
    data = _raw(board, LEVEL_CFG + 0x96f2, 0x45)
    if data[0x9729 - 0x96f2] != 0:
        raise ValueError('Level temperature compensation is not invertible by this input')
    matrix = [[_signed_byte(data, offset - 0x96f2) for offset in range(row, row + 3)]
              for row in (0x972b, 0x972e, 0x9731)]
    gains = [1000 + _signed_byte(data, offset - 0x96f2)
             for offset in (0x970e, 0x970f, 0x9710)]
    bias_settings = [_signed_word(data, 0x9711 - 0x96f2),
                     _signed_word(data, 0x96f2 - 0x96f2),
                     _signed_word(data, 0x9713 - 0x96f2),
                     _signed_word(data, 0x9715 - 0x96f2)]
    roll_radians, pitch_radians = math.radians(roll), math.radians(pitch)
    calibrated = (math.cos(pitch_radians) * math.cos(roll_radians),
                  -math.cos(pitch_radians) * math.sin(roll_radians),
                  math.sin(pitch_radians))
    bias = [bias_settings[0 if calibrated[1] < 0 else 1] * 100,
            bias_settings[2] * 100, bias_settings[3] * 100]
    calibrated_counts = [value * gains[axis] * 1024.0 / 1000.0 + bias[axis] / 1000.0
                         for axis, value in enumerate(calibrated)]
    inverse = _inverse3(matrix)
    sensor_counts = [sum(inverse[raw_axis][calibrated_axis]
                         * calibrated_counts[calibrated_axis] for calibrated_axis in range(3))
                     for raw_axis in range(3)]
    return tuple(value / 1024.0 for value in sensor_counts)


def _raw(board, address, count):
    physical = address - 0x40000000 if 0x40000000 <= address < 0x60000000 else address
    if not (count > 0 and 0 < physical and physical + count <= 0x20000000):
        raise ValueError(f'Menu diagnostic requires a bounded RAM range: {address:#x}/{count}')
    data = bytes(board.read_memory(address, count, cpu_id=0))
    if len(data) != count:
        raise ValueError('Truncated menu RAM read')
    return data


def _word(board, address):
    return int.from_bytes(_raw(board, address, 4), 'little')


def _descriptor_reads(pointer, *, max_items=MAX_MENU_ITEMS):
    """Read F5B01C's complete sentinel-terminated list, without calling it.

    Child pointers are candidate submenu descriptors, not claims of currently
    enabled/visible rows. Word 1 is UI_MENU_TYPE (8C8F54), not a resource id.
    """
    if type(max_items) is not int or not 1 <= max_items <= MAX_MENU_ITEMS:
        raise ValueError(f'Menu list limit must be 1..{MAX_MENU_ITEMS}')
    words = struct.unpack('<8I', (yield pointer, 32))
    menu_id, type_code, setting_id, rows_per_page, flags, parent, items, handlers = words
    if menu_id > 0xbc or type_code not in TYPE_NAMES or rows_per_page > 256:
        raise ValueError(f'Unknown stock menu descriptor at {pointer:#x}')
    values = []
    if items:
        for index in range(max_items + 1):
            value, child = struct.unpack('<2I', (yield items + index * 8, 8))
            if value == 0x7ffffffe and child == 0:
                break
            if index == max_items:
                raise ValueError(f'Menu list lacks its bounded terminator at {pointer:#x}, items {items:#x}')
            values.append({'index': index, 'value': value, 'child_pointer': child})
    return {'pointer': pointer, 'menu_id': menu_id, 'type_code': type_code,
            'type_name': TYPE_NAMES[type_code], 'setting_id': setting_id,
            'rows_per_page': rows_per_page, 'flags_word': flags,
            # F5B434 tests the whole descriptor+10 word for equality to 1;
            # all other values permit wrap while skipping row status >=2.
            'wraps_navigation': flags != 1,
            'parent_pointer': parent, 'item_array': items, 'handlers_pointer': handlers,
            'raw_items': values,
            'limits': 'Static candidate rows; firmware visibility/enable predicates are not evaluated.'}


def _current_menu_reads():
    pointer = int.from_bytes((yield 0xc90900, 4), 'little')
    if not pointer:
        return {'pointer': 0, 'menu_id': None, 'type_code': None, 'setting_id': None,
                'cursor': None, 'subcursor': None, 'visible_count': None,
                'filtered_count': None, 'raw_count': None, 'selected_item': None,
                'wraps_navigation': False, 'item_statuses': [], 'raw_items': []}
    result = yield from _descriptor_reads(pointer)
    result.update(cursor=int.from_bytes((yield 0xc90908, 4), 'little'), subcursor=int.from_bytes((yield 0xc9090c, 4), 'little'),
                  visible_count=int.from_bytes((yield 0xc90910, 4), 'little'), raw_count=int.from_bytes((yield 0xc90918, 4), 'little'),
                  filtered_count=int.from_bytes((yield 0xc9091c, 4), 'little'), value_cursor=int.from_bytes((yield 0xc90914, 4), 'little'))
    # 8A0DBC indexes the raw list with C90908; the filtered subcursor/count
    # may be smaller when F5C174 has marked entries hidden (status 3).
    cursor = result['cursor']
    result['selected_item'] = (dict(result['raw_items'][cursor])
                               if cursor < len(result['raw_items']) else None)
    result['item_statuses'] = []
    for index in range(len(result['raw_items'])):
        result['item_statuses'].append(int.from_bytes((yield 0xc90920 + index * 4, 4), 'little'))
    return result


def _read_menu(board, requests):
    result = None
    try:
        while True:
            address, count = requests.send(result)
            result = _raw(board, address, count)
    except StopIteration as done:
        return done.value
    finally:
        requests.close()


def descriptor(board, pointer, *, max_items=MAX_MENU_ITEMS):
    return _read_menu(board, _descriptor_reads(pointer, max_items=max_items))


def current_menu(board):
    return _read_menu(board, _current_menu_reads())


async def read_current_menu(read):
    """Decode the same menu ABI over an awaitable, bounded RAM reader."""
    requests = _current_menu_reads()
    result = None
    try:
        while True:
            address, count = requests.send(result)
            physical = address - 0x40000000 if 0x40000000 <= address < 0x60000000 else address
            if not (count > 0 and 0 < physical and physical + count <= 0x20000000):
                raise ValueError(f'Menu diagnostic requires a bounded RAM range: {address:#x}/{count}')
            result = bytes(await read(address, count))
            if len(result) != count:
                raise ValueError('Truncated menu RAM read')
    except StopIteration as done:
        return done.value
    finally:
        requests.close()


def setup_inventory(board, *, max_nodes=512):
    """Follow SETUP children selected by root tab values D0/D1/D2.

    Does not decode instructions or seed settings. Repeated menu ids are
    distinct descriptors; cycles/aliases are keyed by pointer. Inventory is
    potential coverage, separate from observed firmware/frame coverage.
    """
    if type(max_nodes) is not int or not 1 <= max_nodes <= 512:
        raise ValueError('Inventory node bound must be 1..512')
    root = descriptor(board, _word(board, 0xb56384))
    tabs = [item for item in root['raw_items'] if item['value'] in (0xd0, 0xd1, 0xd2)]
    if len(tabs) != 3 or any(not item['child_pointer'] for item in tabs):
        raise ValueError('Stock root does not contain the three expected SETUP tabs')
    pending = list(dict.fromkeys(item['child_pointer'] for item in tabs))
    nodes = {}
    while pending:
        pointer = pending.pop()
        if pointer in nodes:
            continue
        if len(nodes) == max_nodes:
            raise ValueError('SETUP graph exceeds the declared node bound')
        node = descriptor(board, pointer)
        nodes[pointer] = node
        pending.extend(item['child_pointer'] for item in node['raw_items']
                       if item['child_pointer'] and item['child_pointer'] not in nodes)
    return {'root_pointer': root['pointer'], 'tabs': tabs, 'nodes': list(nodes.values()),
            'limits': 'Potential static descriptor graph; not observed navigation, enabled rows or rendered coverage.'}


def stock_setup_inventory(profile):
    """Read the potential stock graph from its verified immutable section.

    Installed mods can publish row storage before its first menu preparation,
    and can replace or release that storage while a non-menu screen is active.
    The static coverage universe must not traverse those live allocations.
    Actual navigation continues to read the current guest descriptor.
    """
    import hashlib
    root_address = 0xb56384
    section = next(row for row in profile.manifest['sections']
                   if row['address'] <= root_address < row['address'] + row['size'])
    data = (profile.root / section['file']).read_bytes()
    if len(data) != section['size'] or hashlib.sha256(data).hexdigest() != section['sha256']:
        raise ValueError('Stock menu inventory section identity mismatch')

    class Image:
        def read_memory(self, address, count, *, cpu_id=0):
            start = address - section['address']
            if cpu_id != 0 or start < 0 or count <= 0 or start + count > len(data):
                raise ValueError('Stock menu inventory read outside verified section')
            return data[start:start + count]

    inventory = setup_inventory(Image())
    inventory['limits'] = 'Potential stock graph from the verified image; live navigation and mod rows are observed separately.'
    return inventory


class MenuInputs:
    """Single ADC8 button at a time, chosen from actual loaded calibration."""
    keys = tuple(KEY_RECORDS)
    aliases = dict(ALIASES)

    def __init__(self, board):
        self.board = board
        graph = board.session.input_graph()
        devices = graph.get('devices') if isinstance(graph, dict) else None
        nodes = devices.get('nodes') if isinstance(devices, dict) else None
        if not isinstance(nodes, list):
            raise TypeError('Menu input requires a checked native input graph')
        by_kind = {}
        for node in nodes:
            if not isinstance(node, dict) or type(node.get('name')) is not str:
                continue
            model = node.get('model')
            if isinstance(model, dict) and type(model.get('kind')) is str:
                by_kind.setdefault(model['kind'], []).append(node['name'])
        adc_nodes = by_kind.get('adc', [])
        gpio_nodes = by_kind.get('gpio', [])
        if len(adc_nodes) != 1 or len(gpio_nodes) != 1:
            raise ValueError('Menu input requires one checked ADC and GPIO node')
        self.adc_node, self.gpio_node = adc_nodes[0], gpio_nodes[0]
        self._samples()

    def _samples(self):
        samples = self.board.session.adc_samples(self.adc_node)
        if (type(samples) is not tuple or len(samples) != 12 or
                any(type(value) is not int or not 0 <= value <= 0xffff for value in samples)):
            raise ValueError('ADC input requires the existing typed 12-sample tuple')
        return samples

    def intervals(self):
        base = _word(self.board, 0xbe39fc)
        result = {}
        for address in ADC8_RECORDS:
            record = _raw(self.board, address, 28)
            identifier = int.from_bytes(record[:4], 'little')
            if record[9] != 1 or int.from_bytes(record[12:16], 'little') != CHANNEL:
                raise ValueError('ADC8 key records do not match the stock input layout')
            low_tag, high_tag = struct.unpack_from('<2H', record, 16)
            low = int.from_bytes(_raw(self.board, base + low_tag, 2), 'little')
            high = int.from_bytes(_raw(self.board, base + high_tag, 2), 'little')
            if not 0 <= low <= high <= 1023:
                raise ValueError('ADC8 calibration is outside the known 10-bit range')
            result[identifier] = (low, high)
        return result

    def availability(self):
        """Read-only capability check; cold ROM boards have unloaded tables.

        A registered scanner and valid loaded calibration allow external
        input. They do not establish that a menu is visible or accepts it.
        """
        if not _word(self.board, 0xbe39fc) or not _word(self.board, 0xb56384):
            return {'ready': False, 'reason': 'Stock calibration/menu tables are not loaded'}
        if not _word(self.board, 0xca7d00):
            return {'ready': False, 'reason': 'Stock input scanner is not registered'}
        try:
            intervals = self.intervals()
            if any(low <= RELEASED <= high for low, high in intervals.values()):
                raise ValueError('Release level asserts a calibrated key')
            for identifier, _ in KEY_RECORDS.values():
                low, high = intervals[identifier]
                midpoint = (low + high) // 2
                if [key for key, (start, end) in intervals.items()
                        if start <= midpoint <= end] != [identifier]:
                    raise ValueError('Calibration midpoint asserts competing keys')
        except (KeyError, ValueError) as error:
            return {'ready': False, 'reason': 'Stock ADC8 calibration is not ready: ' + str(error)}
        return {'ready': True, 'reason': None}

    def _set(self, sample, name):
        samples = list(self._samples())
        samples[CHANNEL] = sample
        # An external input, not a guest RAM/register write. The device's
        # actual ADC data read observes this existing tuple naturally.
        self.board.session.set_adc_samples(self.adc_node, samples)
        return sample

    def _gpio_record(self, name):
        identifier, address = GPIO_KEY_RECORDS[name]
        record = _raw(self.board, address, 28)
        if int.from_bytes(record[:4], 'little') != identifier or record[9] != 2:
            raise ValueError('Stock GPIO key record does not match: ' + name)
        target = int.from_bytes(record[12:16], 'little')
        pressed = struct.unpack_from('<H', record, 0x12)[0]
        if pressed not in (0, 1):
            raise ValueError('GPIO key expected level is not a logic level')
        return (target >> 16) & 0xf, target & 0xf, pressed

    def _gpio(self, name, pressed):
        port, pin, level = self._gpio_record(name)
        self.board.session.gpio_input(self.gpio_node, port, pin, bool(level if pressed else 1 - level))
        self.gpio_pressed = name if pressed else None

    def press(self, name):
        if type(name) is not str:
            raise ValueError('Menu key name must be text')
        name = ALIASES.get(name.lower(), name.lower())
        if name in GPIO_KEY_RECORDS:
            return self._gpio(name, True)
        if name not in KEY_RECORDS:
            raise ValueError('Unknown menu key: ' + name)
        identifier, address = KEY_RECORDS[name]
        if _word(self.board, address) != identifier:
            raise ValueError('Stock menu key id/address does not match')
        intervals = self.intervals()
        low, high = intervals[identifier]
        sample = (low + high) // 2
        matches = [key for key, (start, end) in intervals.items() if start <= sample <= end]
        if matches != [identifier]:
            raise ValueError('Menu calibration midpoint asserts competing ADC8 keys')
        return self._set(sample, name)

    def release(self):
        if getattr(self, 'gpio_pressed', None):
            self._gpio(self.gpio_pressed, False)
        if any(low <= RELEASED <= high for low, high in self.intervals().values()):
            raise ValueError('ADC8 release level asserts a calibrated key')
        return self._set(RELEASED, None)

    def scanner_state(self, name):
        """Read the stock sample/debounce state, including forced UI releases.

        key_release_stable can clear +21 during a mode change while +22/+23
        still contain a pressed sample. That alone does not acknowledge the
        external release. key_scan_groups and key_events.c define these bytes.
        """
        name = ALIASES.get(name.lower(), name.lower())
        identifier, address = (KEY_RECORDS | GPIO_KEY_RECORDS)[name]
        record = _raw(self.board, address, 28)
        if int.from_bytes(record[:4], 'little') != identifier or any(
                record[offset] not in (0,1) for offset in (21,22,23)):
            raise ValueError('Stock key record identity/scanner state differs: ' + name)
        return dict(threshold=record[20],stable=record[21],sample=record[22],
                    previous=record[23],count=record[24])

    def scanner_observed(self, name, level):
        state = self.scanner_state(name)
        return (all(state[field] == level for field in ('stable','sample','previous'))
                and state['count'] >= state['threshold'])

    def current_state(self, *, ready=True):
        sample = self._samples()[CHANNEL]
        active = []
        if ready:
            intervals = self.intervals()
            active = [name for name, (identifier, _) in KEY_RECORDS.items()
                      if intervals[identifier][0] <= sample <= intervals[identifier][1]]
        return {'adc8_sample': sample, 'pressed': active[0] if len(active) == 1 else None,
                'current_menu': current_menu(self.board)}
