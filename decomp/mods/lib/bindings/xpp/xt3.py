"""X-T3 5.11 bindings checked against the body catalog, its control IDs and the stock menu tables.

The hand-authored declaration `xt3-511.json` names the bound controls, their
labels and the trigger identities. Each control is checked against the shared
body catalog (`fujimod/catalog/bodies/xt3/controls.json`) and the generated
control-ID document; a control the control-ID document does not claim yet
names its scanner row in the declaration, with the research basis, and the row
must carry that debug key, event and physical key.

Stock actions are the curated list (`curated_actions.def`) resolved against the
firmware's `ui-setting-names.generated.json`. Each one's picker is the
shallowest REC-menu row of its setting in the captured menu tree
(`menu-tree.generated.json`), followed from its tab's keyed root through stock's
table rows. Its options are the rows with a caption (word 2 of the row's
resource record), as `lib/menu-provider-stock/xt3-511` reads them; a row without
a caption that opens a table is a group and stays out. ISO lists the numeric
rows of its conversion table (`setp_conv_tables`) and the AUTO rows of its
picker. `actions.py --firmware xt3-511` writes the checked result to
`xt3-511-actions.generated.json`; the build recomputes it and refuses a
difference.

Curated actions the X-T3 sets with dials rather than a REC-menu picker take
their values from the source the declaration's `stock_value_sources` names:
the setting's conversion rows with their display word (word 3) for exposure
compensation (EV x 1000; word 2 counts thirds), Kelvin and the WB shift axes,
each shift and Kelvin list checked against the keyed stock picker it names;
the conversion rows' dial events (word 1, named by the control-ID document) for
photometry; or a keyed stock popup with caption resources (face detection).
Captions follow Fujifilm's style ("+1 2/3", "5600K", "+9"). Stock refuses what
the current dial or mode does not allow, which the adapter's readback catches.
Shutter speed reads the stock shutter-code table the declaration names
(`{s32 exposure time, s32 speed, s32 code}` rows, the PTP exposure-time list):
its keys are the shutter codes UI_SETP_SHUTTER_SPEED stores, fastest first,
then B; speed x100 is a denominator when positive and seconds when negative
("1/250", "1/2.5", "1\"", "900\"", "B"). Codes that only the declared movie
table lists stay out. Aperture is a live action (`lens_fnumber`): its values
are the attached lens' f-numbers (F x 100, ascending), which stock builds on
lens attach, so the generated entry lists none and the stock adapter reads them
when they are used. The declaration pins stock's nearest-step routine (whose
literals name the list and its count) and the FNUMBER_STEP case of
`setp_apply_row` the adapter's absolute apply relies on, and the target symbols
must name the same addresses. Actions the declaration lists in
`unavailable_reasons` stay unavailable with that reason in the generated file.

Position controls (EV, ISO, shutter, metering and drive dials, the focus mode
selector) take their notches from the body catalog's asserted positions, each
the scanner row the control-ID document claims for it by debug key or row.
A notch the declaration names in `native_positions` (the drive dial's movie
notch) is never reassigned: its event stays the control's, so the engine hands
it to stock, but it has no saved slot. `position_captions` names the notches
the editor shows, by position id; a control whose catalog marks a notch with an
icon must declare them. `position_defaults` gives each dial's notches their own
native values (one key of its own action per notch) and may name the notch
stock reads while the dial is bound to that action; the drive dial has no
drive action on this body, so its notches spread over the bound action.
`position_readers` pins each control's stock readers: their bodies, the key
list and every `key_is_set` call that reads a notch (r0 loaded with the key,
`bl key_is_set`, `cmp r0, #1`), whose return addresses the target names for
the key_is_set hook (`xt3-511/stock.c`).
"""
from hashlib import sha256
import json
from pathlib import Path
import struct

from decomp.mods.lib.bindings.xpp import catalog
from decomp.mods.lib.resources.stock_choices import curated_names, policy
from decomp.mods.lib.settings import action_identities
from tools import catalog_records, firmware_registry as registry, stock_facts
from tools.bringup.control_mod import documents


HERE = Path(__file__).resolve().parent
FIRMWARE_ID = 'xt3-511'
DECLARATION = HERE / f'{FIRMWARE_ID}.json'
GENERATED = HERE / f'{FIRMWARE_ID}-actions.generated.json'
TARGET = registry.ROOT / f'decomp/mods/targets/{FIRMWARE_ID}.json'
ROW_END = 0x7ffffffe
RECORD_BYTES = 48
CAPTION_WORD = 2
CODE_END = (0xffff,) * 4
NUMBER_SETTINGS = ('UI_SETP_ISO',)
# The lowest ISO the COMMAND ISO (UI_SETP_ISO_CUSTOM 0x39e, +0x466, setter 0xfddf40) ever holds: AUTO1-3, ISO 160
# (key 35) and 200 up. Stock reaches ISO 80, 100 and 125 (keys 10, 11, 34) only through the ISO dial's L notch,
# which writes UI_SETP_ISO_PSAM (0x390, +0x300) from ISO DIAL SETTING (L), so the ISO action offers no such row.
COMMAND_ISO_MIN = 160
# REC menu tabs a stock picker may come from (MY MENU repeats rows, PLAYBACK and
# SET UP hold no shooting settings).
REC_TABS = ('I.Q.', 'AF/MF', 'SHOOTING', 'FLASH', 'MOVIE')
MAX_ROWS = 512
MAX_KEYS = 1024
MAX_CODES = 512


class Menu:
    """Stock menu tables of the mapped image, read through the target's menu_layout."""

    def __init__(self, firmware):
        self.firmware = firmware
        target = firmware.json(TARGET)
        if target.get('firmware') != FIRMWARE_ID or target.get('firmware_sha256') != firmware.entry['source']['sha256']:
            raise ValueError('X-T3 bindings target differs from the selected firmware')
        layout = target['menu_layout']
        self.header_size = int(layout['table_header']['size'], 0)
        self.fields = {field['name']: (field['offset'], field['type']) for field in layout['table_header']['fields']}
        if int(layout['row_end'], 0) != ROW_END:
            raise ValueError('X-T3 menu row-end key differs from the checked layout')
        place = layout['key_list']
        self.key_list = int(place['address'], 0)
        if int(place['key_bytes']) != 2 or int(place['stride']) != 8:
            raise ValueError('X-T3 menu key list is not 8-byte records with a u16 key')
        self.conversion = int(target['symbols']['setp_conv_tables'], 0)

    def word(self, address):
        return self.firmware.word(address)

    def header(self, address):
        raw = self.firmware.read(address, self.header_size)
        values = {}
        for name, (offset, kind) in self.fields.items():
            width = 1 if kind == 'u8' else 2 if kind == 'u16' else 4
            values[name] = int.from_bytes(raw[offset:offset + width], 'little')
        return dict(values, address=address, raw=raw)

    def rows(self, table):
        rows = []
        for index in range(MAX_ROWS):
            key, child = struct.unpack('<2I', self.firmware.read(table['rows'] + 8 * index, 8))
            if key == ROW_END:
                return rows
            rows.append((key, child))
        raise ValueError('X-T3 menu rows at %#x have no end key' % table['rows'])

    def root(self, key):
        at = self.key_list
        for _ in range(MAX_KEYS):
            table = self.word(at + 4)
            if table == 0:
                break
            if int.from_bytes(self.firmware.read(at, 2), 'little') == key:
                return table
            at += 8
        raise ValueError('X-T3 menu key list has no table for key %#x' % key)

    def codes(self, setting):
        """The setting's conversion rows (key = word 0; display in word 3) and their bytes."""
        address = self.word(self.conversion + 4 * setting)
        for count in range(MAX_CODES):
            if struct.unpack('<4i', self.firmware.read(address + 16 * count, 16)) == CODE_END:
                raw = self.firmware.read(address, 16 * (count + 1))
                return address, [struct.unpack_from('<4i', raw, 16 * index) for index in range(count)], raw
        raise ValueError('X-T3 conversion table of setting %d has no end row' % setting)


def setting_names(firmware):
    control_dir, _ = catalog_records.firmware_records()[FIRMWARE_ID]
    document = firmware.json(control_dir / 'ui-setting-names.generated.json')
    if (document.get('firmware_id') != FIRMWARE_ID or
            document.get('firmware_sha256') != firmware.entry['source']['sha256']):
        raise ValueError('X-T3 UI setting names differ from the selected firmware')
    return document['ui_setting_names']


def action_setting(names, action_id):
    """The stock setting name whose identity is action_id: an explicit STOCK_NAME wins."""
    _, _, renames, _, _ = policy()
    renamed = [name for name, value in renames.items() if value.lower() == action_id and name in names]
    if len(renamed) == 1:
        return renamed[0]
    matches = [name for name in names if name not in renames and name.removeprefix('UI_SETP_').lower() == action_id]
    return matches[0] if len(matches) == 1 else None


def excluded(name):
    exclusions, prefixes, _, _, _ = policy()
    return name in exclusions or any(name.startswith(prefix) for prefix, _ in prefixes)


def _picker_node(tree, setting):
    """The shallowest captured REC-menu row whose OK opens the setting's picker."""
    nodes = [node for node in tree['nodes'] if node.get('property') == setting and node.get('tab') in REC_TABS
             and node.get('ok_action') in ('picker', 'page-picker')]
    if not nodes:
        return None
    depth = min(len(node['path']) for node in nodes)
    shallow = [node for node in nodes if len(node['path']) == depth]
    if len(shallow) != 1:
        raise ValueError('X-T3 setting %d has several captured pickers at one depth' % setting)
    return shallow[0]


def _resolve(menu, node):
    """Walk the captured row path from the tab's keyed root to the picker's option table."""
    table = menu.header(menu.root(node['tab_key']))
    parent, key = None, None
    for index in node['path']:
        rows = menu.rows(table)
        if not 0 <= index < len(rows) or not rows[index][1]:
            raise ValueError('X-T3 captured path %s/%s no longer opens a table' % (node['tab'], node['path']))
        key, child = rows[index]
        parent, table = table, menu.header(child)
    if node.get('row_key') != key or table['parent'] != parent['address']:
        raise ValueError('X-T3 captured row %s/%s differs from stock tables' % (node['tab'], node['path']))
    return parent, key, table


def stock_entry(menu, tree, action_id, setting_name, setting):
    """One curated stock action as a checked entry and its values, or None when the X-T3 menu has no picker."""
    node = _picker_node(tree, setting)
    if node is None:
        return None
    parent, parent_key, table = _resolve(menu, node)
    if table['property'] != setting:
        raise ValueError(action_id + ' picker table holds another setting')
    rows = menu.rows(table)
    children = menu.firmware.read(table['rows'], 8 * (len(rows) + 1))
    records = menu.firmware.read(table['resources'], RECORD_BYTES * len(rows))
    captions = [struct.unpack_from('<I', records, RECORD_BYTES * index + 4 * CAPTION_WORD)[0]
                for index in range(len(rows))]
    keys = [key for key, _ in rows]
    if len(set(keys)) != len(keys):
        raise ValueError(action_id + ' picker rows are not distinct keys')
    options = [key for (key, child), caption in zip(rows, captions) if caption]
    groups = [key for (key, child), caption in zip(rows, captions) if not caption and child]
    if any(not caption and not child for (_, child), caption in zip(rows, captions)):
        raise ValueError(action_id + ' picker has a row with neither caption nor group')
    if any(not 0 < caption <= 0xffff for caption in captions if caption):
        raise ValueError(action_id + ' picker caption is outside the stock text resources')
    captured = [choice['key'] for choice in node.get('choices') or ()]
    if [key for key in captured if key in options] != options or set(groups) & set(captured):
        raise ValueError(action_id + ' picker options differ from the captured menu choices')
    caption_of = dict(zip(keys, captions))
    values = [dict(key=key, name=str(key), text=None, caption=caption_of[key]) for key in options]
    entry = dict(id=action_id, setting_name=setting_name, setting=setting,
                 tab=node['tab'], path=list(node['path']),
                 parent='%#x' % parent['address'], parent_key=parent_key,
                 table='%#x' % table['address'], table_id=table['id'],
                 table_sha256=sha256(table['raw']).hexdigest(),
                 rows_sha256=sha256(children).hexdigest(),
                 records_sha256=sha256(records).hexdigest(),
                 row_keys=keys)
    if groups:
        entry['group_row_keys'] = groups
    if setting_name in NUMBER_SETTINGS:
        address, codes, raw = menu.codes(setting)
        # Stock stores word 0 of a conversion row as the setting's key. The picker's option rows are
        # menu keys, which name the conversion row at that index (an AUTO row, display below zero);
        # the action's value is that row's own key.
        rows_by_key = {code[0]: code for code in codes}
        if len(rows_by_key) != len(codes):
            raise ValueError(action_id + ' conversion rows share a key')
        numbers = [code[0] for code in sorted((code for code in codes if COMMAND_ISO_MIN <= code[3] < ROW_END),
                                              key=lambda code: -code[3])]
        auto = {key: codes[key] for key in options if key < len(codes)}
        if set(auto) != set(options) or any(not code[3] < 0 for code in auto.values()):
            raise ValueError(action_id + ' picker options are not conversion rows without a display number')
        auto_keys = [auto[key][0] for key in options]
        if len(set(auto_keys)) != len(auto_keys) or set(auto_keys) & set(numbers):
            raise ValueError(action_id + ' picker options overlap the numeric conversion rows')
        values = [dict(key=code[0], name=str(code[0]), text=str(code[3]), caption=0, number=code[3])
                  for code in sorted((code for code in codes if code[0] in numbers), key=lambda code: -code[3])]
        values += [dict(key=auto[key][0], name=str(auto[key][0]), text=None, caption=caption_of[key])
                   for key in options]
        entry.update(code_table='%#x' % address, code_count=len(codes),
                     code_sha256=sha256(raw).hexdigest(), number_keys=numbers, auto_keys=auto_keys)
    if not values:
        raise ValueError(action_id + ' picker has no captioned option')
    return entry, values


def _ev_caption(display, thirds):
    """EV x 1000 as Fujifilm prints it: 0, +1/3, -1 2/3."""
    if round(display * 3 / 1000) != thirds:
        raise ValueError('X-T3 exposure row display differs from its thirds column')
    if thirds == 0:
        return '0'
    whole, third = divmod(abs(thirds), 3)
    parts = ([str(whole)] if whole else []) + (['%d/3' % third] if third else [])
    return ('+' if thirds > 0 else '-') + ' '.join(parts)


def _signed_caption(display, step):
    if display != step:
        raise ValueError('X-T3 shift row display differs from its step column')
    return '%+d' % display if display else '0'


NUMBER_CAPTIONS = {
    'ev': lambda code: _ev_caption(code[3], code[2]),
    'kelvin': lambda code: '%dK' % code[3],
    'shift': lambda code: _signed_caption(code[3], code[2]),
}


def _picker(menu, setting, place):
    """A keyed stock picker the declaration names: (table, rows, children bytes, records bytes, proof)."""
    root, path = place.get('root'), place.get('path')
    if type(root) is not int or not isinstance(path, list) or any(type(index) is not int for index in path):
        raise ValueError('X-T3 stock picker place is not a root key and row path')
    table = menu.header(menu.root(root))
    for index in path:
        rows = menu.rows(table)
        if not 0 <= index < len(rows) or not rows[index][1]:
            raise ValueError('X-T3 stock picker path %#x/%s no longer opens a table' % (root, path))
        parent, table = table, menu.header(rows[index][1])
        if table['parent'] != parent['address']:
            raise ValueError('X-T3 stock picker %#x/%s has another parent' % (root, path))
    if table['property'] != setting:
        raise ValueError('X-T3 stock picker %#x/%s holds another setting' % (root, path))
    rows = menu.rows(table)
    if any(child for _, child in rows):
        raise ValueError('X-T3 stock picker %#x/%s has a row that opens a table' % (root, path))
    children = menu.firmware.read(table['rows'], 8 * (len(rows) + 1))
    records = menu.firmware.read(table['resources'], RECORD_BYTES * len(rows))
    proof = dict(root=root, path=path, table='%#x' % table['address'], table_id=table['id'],
                 table_sha256=sha256(table['raw']).hexdigest(),
                 rows_sha256=sha256(children).hexdigest(),
                 records_sha256=sha256(records).hexdigest())
    captions = [struct.unpack_from('<I', records, RECORD_BYTES * index + 4 * CAPTION_WORD)[0]
                for index in range(len(rows))]
    return [key for key, _ in rows], captions, proof


def _literal_number(firmware, address):
    """A stock picker's literal caption (`R: 9`, `B:-9`) as its number."""
    text = firmware.read(address, 8).split(b'\0')[0].decode('ascii')
    label, _, number = text.partition(':')
    if not label or not number.strip().lstrip('+-').isdigit():
        raise ValueError('X-T3 stock picker literal is not a signed step: %r' % text)
    return int(number)


def _key_event_captions(firmware, codes, captions):
    """Each conversion row's dial event (word 1), named through the control-ID document."""
    _, ids = documents(FIRMWARE_ID, firmware.json)
    texts, controls = [], set()
    for code in codes:
        rows = [item for item in ids['inputs'] if item.get('event') == code[1] and item.get('debug_key')]
        if len(rows) != 1 or rows[0]['target'].get('kind') != 'control' or rows[0]['debug_key'] not in captions:
            raise ValueError('X-T3 conversion row event is not one named dial key: %d' % code[1])
        texts.append(captions[rows[0]['debug_key']])
        controls.add(rows[0]['target']['control_id'])
    if len(controls) != 1 or sorted(texts) != sorted(set(captions.values())):
        raise ValueError('X-T3 dial-event captions differ from one control\'s declared keys')
    return texts


def _captured_page_keys(tree, setting):
    """Row keys of the captured REC page that holds the setting, or None."""
    pages = [node for node in tree['nodes'] if node.get('property') == setting and node.get('tab') in REC_TABS
             and node.get('ok_action') == 'page']
    if not pages:
        return None
    depth = min(len(node['path']) for node in pages)
    page = next(node for node in pages if len(node['path']) == depth)
    rows = sorted((node['path'][-1], node['row_key']) for node in tree['nodes']
                  if node.get('tab') == page['tab'] and node['path'][:-1] == page['path'])
    return [key for _, key in rows]


SHUTTER_END = 0x7fffffff
SHUTTER_BULB = -1
MAX_SHUTTER_ROWS = 256


def _shutter_rows(firmware, address):
    """The (exposure time, speed, code) rows of a stock shutter-code table and its bytes, end row included."""
    for count in range(MAX_SHUTTER_ROWS):
        if struct.unpack('<i', firmware.read(address + 12 * count, 4))[0] == SHUTTER_END:
            raw = firmware.read(address, 12 * (count + 1))
            return [struct.unpack_from('<3i', raw, 12 * index) for index in range(count)], raw
    raise ValueError('X-T3 shutter table at %#x has no end row' % address)


def _shutter_caption(speed):
    """Speed x100 as Fujifilm prints it: 1/8000, 1/2.5, 1", 1.3", 900", B."""
    if speed == SHUTTER_BULB:
        return 'B'
    if speed == 0:
        raise ValueError('X-T3 shutter row has no speed')
    number = ('%.2f' % (abs(speed) / 100)).rstrip('0').rstrip('.')
    return '1/' + number if speed > 0 else number + '"'


def shutter_entry(firmware, entry, source):
    """Still shutter codes from the declared code table, checked against the declared movie table."""
    address, movie = int(source.get('table', ''), 0), int(source.get('movie_table', ''), 0)
    rows, raw = _shutter_rows(firmware, address)
    movie_rows, movie_raw = _shutter_rows(firmware, movie)
    timed = [row for row in rows if row[1] != SHUTTER_BULB]
    bulb = rows[len(timed):]
    if not timed or len(bulb) > 1 or any(row[1] != SHUTTER_BULB for row in bulb):
        raise ValueError('X-T3 shutter table does not end with at most one B row')
    if any(not 0 < row[2] <= 0xff for row in rows):
        raise ValueError('X-T3 shutter table code is outside the setting byte')
    if any(not (a[0] < b[0] and a[2] > b[2]) for a, b in zip(timed, timed[1:])):
        raise ValueError('X-T3 shutter table rows are not ordered fast to slow with descending codes')
    speeds = {code: speed for _, speed, code in rows}
    if any(code in speeds and speeds[code] != speed for _, speed, code in movie_rows):
        raise ValueError('X-T3 movie shutter rows give a still code another speed')
    values = [dict(key=code, name=str(code), text=_shutter_caption(speed), caption=0, **(
        dict(number=time) if speed != SHUTTER_BULB else {})) for time, speed, code in rows]
    entry.update(code_table='%#x' % address, code_count=len(rows), code_sha256=sha256(raw).hexdigest(),
                 movie_table='%#x' % movie, movie_sha256=sha256(movie_raw).hexdigest(),
                 movie_only_keys=sorted({code for _, _, code in movie_rows} - set(speeds)))
    return values


def lens_fnumber_entry(firmware, entry, source):
    """A live aperture action: the checked stock routines and lens list its adapter reads."""
    symbols = firmware.json(TARGET).get('symbols', {})
    proofs = source.get('witness') or {}
    if set(proofs) != {'step', 'apply'}:
        raise ValueError('X-T3 lens f-number source lacks its step and apply witnesses')
    for name, proof in proofs.items():
        if sha256(firmware.read(int(proof['address'], 0), proof['size'])).hexdigest() != proof['sha256']:
            raise ValueError('X-T3 lens f-number %s routine bytes changed' % name)
    places = dict(lens_fnumber_values=source.get('list'), lens_fnumber_count=source.get('count'),
                  lens_fnumber_step=proofs['step']['address'])
    step = int(proofs['step']['address'], 0)

    def movw_movt(offset):
        low, high = struct.unpack('<2I', firmware.read(step + offset, 8))
        if low & 0xfff00000 != 0xe3000000 or high & 0xfff00000 != 0xe3400000:
            raise ValueError('X-T3 lens f-number step routine no longer loads its list addresses')
        return (low & 0xfff) | (low >> 4 & 0xf000) | ((high & 0xfff) | (high >> 4 & 0xf000)) << 16
    # The nearest-step routine loads the count byte (+0x8) and the list (+0x20) it searches.
    if (movw_movt(0x8), movw_movt(0x20)) != (int(places['lens_fnumber_count'] or '0', 0),
                                             int(places['lens_fnumber_values'] or '0', 0)):
        raise ValueError('X-T3 lens f-number list differs from the one stock\'s step routine searches')
    if any(not isinstance(place, str) or int(symbols.get(name, '0'), 0) != int(place, 0)
           for name, place in places.items()):
        raise ValueError('X-T3 target lens f-number symbols differ from the declared source')
    entry.update(live=True, list=places['lens_fnumber_values'], count=places['lens_fnumber_count'],
                 step=proofs['step']['address'], step_sha256=proofs['step']['sha256'],
                 apply=proofs['apply']['address'], apply_sha256=proofs['apply']['sha256'])
    return []


def _conversion(menu, entry, setting):
    """The setting's conversion rows, recorded in the entry with their table's address and SHA-256."""
    address, codes, raw = menu.codes(setting)
    entry.update(code_table='%#x' % address, code_count=len(codes), code_sha256=sha256(raw).hexdigest())
    return codes


def declared_entry(menu, tree, action_id, setting_name, setting, source):
    """One curated action from its declared value source: a checked entry and its values."""
    display = source.get('display')
    entry = dict(id=action_id, setting_name=setting_name, setting=setting, source=display)
    if display == 'caption':
        keys, captions, proof = _picker(menu, setting, source.get('picker') or {})
        if len(set(keys)) != len(keys) or any(not 0 < caption <= 0xffff for caption in captions):
            raise ValueError(action_id + ' popup rows are not distinct captioned keys')
        captured = _captured_page_keys(tree, setting)
        if captured is not None and captured != keys:
            raise ValueError(action_id + ' popup keys differ from the captured menu page')
        values = [dict(key=key, name=str(key), text=None, caption=caption) for key, caption in zip(keys, captions)]
        entry.update(picker=proof, row_keys=keys)
        return entry, values
    if display == 'lens_fnumber':
        values = lens_fnumber_entry(menu.firmware, entry, source)
    elif display == 'shutter':
        values = shutter_entry(menu.firmware, entry, source)
    elif display == 'key_event':
        codes = _conversion(menu, entry, setting)
        texts = _key_event_captions(menu.firmware, codes, source.get('captions') or {})
        values = [dict(key=code[0], name=str(code[0]), text=text, caption=0) for code, text in zip(codes, texts)]
    elif display in NUMBER_CAPTIONS:
        codes = _conversion(menu, entry, setting)
        if any(not -ROW_END < code[3] < ROW_END for code in codes):
            raise ValueError(action_id + ' conversion rows lack a display number')
        values = [dict(key=code[0], name=str(code[0]), text=NUMBER_CAPTIONS[display](code), caption=0, number=code[3])
                  for code in codes]
        if source.get('picker') is not None:
            keys, captions, proof = _picker(menu, setting, source['picker'])
            if keys != [code[0] for code in codes]:
                raise ValueError(action_id + ' stock picker rows differ from the conversion rows')
            if display == 'shift' and [_literal_number(menu.firmware, caption) for caption in captions] != \
                    [code[3] for code in codes]:
                raise ValueError(action_id + ' stock picker literals differ from the conversion rows')
            entry['picker'] = proof
    else:
        raise ValueError(action_id + ' has an unknown declared value source: %r' % display)
    if len({value['text'] for value in values}) != len(values):
        raise ValueError(action_id + ' declared values share a caption')
    entry['row_keys'] = [value['key'] for value in values]
    return entry, values


def stock_actions(firmware):
    """Every curated stock action the X-T3 offers: [(entry, values)], and the curated ids it lacks."""
    menu = Menu(firmware)
    names = setting_names(firmware)
    tree = firmware.json(stock_facts.firmware_file(firmware.entry, 'menu-tree.generated.json'))
    if tree.get('firmware') != FIRMWARE_ID:
        raise ValueError('X-T3 captured menu tree differs from the selected firmware')
    sources = firmware.json(DECLARATION).get('stock_value_sources', {})
    curated = curated_names()['stock']
    if not set(sources) <= set(curated):
        raise ValueError('X-T3 declared value sources name an action outside the curated list')
    found, missing = [], []
    for action_id in curated:
        source = sources.get(action_id)
        setting_name = (source or {}).get('setting') or action_setting(names, action_id)
        if (setting_name is None or setting_name not in names or excluded(setting_name) or
                action_id not in catalog.STOCK_ACTION_LABELS):
            if source:
                raise ValueError(action_id + ' declared value source names no usable setting')
            missing.append(action_id)
            continue
        if source:
            found.append(declared_entry(menu, tree, action_id, setting_name, names[setting_name], source))
            continue
        result = stock_entry(menu, tree, action_id, setting_name, names[setting_name])
        if result is None:
            missing.append(action_id)
        else:
            found.append(result)
    if 'iso' not in [entry['id'] for entry, _ in found]:
        raise ValueError('X-T3 stock actions lack ISO')
    return found, missing


def _document(firmware, found, missing):
    """The generated file's content: the checked actions, and the curated ids without one with their declared reasons."""
    reasons = firmware.json(DECLARATION).get('unavailable_reasons', {})
    if any(action_id not in missing or not isinstance(reason, str) or not reason
           for action_id, reason in reasons.items()):
        raise ValueError('X-T3 unavailable reason names an available action or is empty')
    return dict(firmware_id=FIRMWARE_ID, firmware_sha256=firmware.entry['source']['sha256'],
                stock_actions=[entry for entry, _ in found], unavailable=missing,
                unavailable_reasons={action_id: reasons[action_id] for action_id in missing if action_id in reasons})


def generated_document(firmware):
    return _document(firmware, *stock_actions(firmware))


def emit(document):
    """The generated file's exact form: 2-space JSON, integer lists on one line."""
    import re
    text = json.dumps(document, indent=2, ensure_ascii=False)

    def collapse(match):
        return match.group(1) + '[' + ', '.join(re.findall(r'-?\d+', match.group(2))) + ']'
    return re.sub(r'("(?:row_keys|number_keys|auto_keys|group_row_keys|movie_only_keys|path)": )\[(.*?)\]', collapse, text, flags=re.S) + '\n'


def _physical(physical, physical_id):
    """The body behavior of a control id, or of one direction of a pad (`selector.up`)."""
    base, _, direction = physical_id.partition('.')
    body = physical['controls'].get(base) or {}
    behavior = body.get('behavior') or {}
    if direction:
        key = (behavior.get('directions') or {}).get(direction)
        return body, (dict(kind='button', press=key) if behavior.get('kind') == 'pad' and key else {})
    return body, behavior


def _inputs(ids, debug_key):
    rows = [item for item in ids['inputs'] if item.get('debug_key') == debug_key]
    events = {item.get('event') for item in rows}
    if not rows or len(events) != 1:
        raise ValueError('X-T3 debug key has no single event identity: ' + debug_key)
    event = rows[0]['event']
    if type(event) is not int or not 0 < event <= 0xffff:
        raise ValueError('X-T3 control event is outside the 16-bit UI event range: ' + debug_key)
    return rows, event


def _button(row, physical_id, behavior, ids):
    """A button's checked UI event: claimed for the control, or a declared scanner row."""
    claimed = row.get('input')
    press = (behavior.get('press') or {}) if behavior else {}
    name = press.get('name') if press.get('kind') == 'debug_key' else None
    if claimed is not None:
        if name is not None and claimed.get('debug_key') != name:
            raise ValueError('X-T3 declared input differs from the body press key: ' + row['id'])
        name = claimed.get('debug_key')
    if not isinstance(name, str):
        raise ValueError('X-T3 button lacks a press key: ' + row['id'])
    rows, event = _inputs(ids, name)
    if claimed is None:
        if not any(item['target'] == dict(kind='control', control_id=physical_id) for item in rows):
            raise ValueError('X-T3 button key is not claimed for its control: ' + row['id'])
        return event
    scanner = [item for item in rows if (item.get('scanner') or {}).get('index') == claimed.get('scanner_index')]
    if (len(scanner) != 1 or claimed.get('event') != event or
            claimed.get('physical_key') != scanner[0]['scanner']['witness'].get('physical_key') or
            not isinstance(claimed.get('basis'), str) or not claimed['basis']):
        raise ValueError('X-T3 declared input differs from its control-ID scanner row: ' + row['id'])
    return event


def _position(row, physical_id, body, behavior, ids, fields):
    """The declared notches in saved order with their events, and the events of the native notches.

    A native notch (`native_positions`, each with its basis) is never reassigned: its event stays
    the control's, so the engine routes it to stock, but it has no saved slot."""
    positions = catalog._control_positions(dict(behavior=behavior))
    if behavior.get('kind') not in ('dial', 'lever', 'switch') or not positions:
        raise ValueError('X-T3 position control lacks checked stock positions: ' + physical_id)
    native = row.get('native_positions', {})
    if not isinstance(native, dict) or any(not isinstance(basis, str) or not basis for basis in native.values()):
        raise ValueError('X-T3 native positions need a basis each: ' + row['id'])
    events = {}
    for position in positions:
        if position.get('asserted') is not True:
            continue
        key = position.get('key') or {}
        field, value = {'debug_key': ('debug_key', key.get('name')), 'scanner_row': ('id', key.get('row'))}.get(
            key.get('kind'), (None, None))
        rows = [item for item in ids['inputs'] if field and item.get(field) == value and item.get('scanner')
                and item['target'] == dict(kind='control', control_id=physical_id)]
        if not value or len(rows) != 1:
            raise ValueError('X-T3 position lacks one claimed scanner row: ' + position['id'])
        events[position['id']] = rows[0]['event']
    if not set(native) <= set(events):
        raise ValueError('X-T3 native position is not a checked position: ' + row['id'])
    native_keys = [events.pop(position) for position in native]
    order = row.get('position_order', list(events))
    if sorted(order) != sorted(events) or not 0 < len(order) <= fields[row['id']][1]:
        raise ValueError('X-T3 saved position order differs from checked positions: ' + row['id'])
    captions = row.get('position_captions')
    if captions is not None and (not isinstance(captions, dict) or set(captions) != set(order) or any(
            not isinstance(text, str) or not 1 <= len(text) <= 15 or any(c in text for c in '\\"\n\r')
            for text in captions.values())):
        raise ValueError('X-T3 position captions differ from the saved positions: ' + row['id'])
    marked = [item['id'] for item in body.get('positions', []) if item.get('label') == 'icon' and item['id'] in order]
    if marked and captions is None:
        raise ValueError('X-T3 position control marks notches with icons and needs position_captions: ' + row['id'])
    return order, [events[position] for position in order], native_keys, captions


def controls(firmware, declaration, fields):
    physical, ids = documents(FIRMWARE_ID, firmware.json)
    scanner = ids['scanner']
    if sha256(firmware.read(scanner['base'], scanner['count'] * scanner['stride'])).hexdigest() != scanner['sha256']:
        raise ValueError('X-T3 scanner bytes differ from the control-ID proof')
    rows, key_rows, counts = [], [], {}
    for row in declaration['controls']:
        field, physical_id, label, kind = (row.get(key) for key in ('id', 'physical_id', 'label', 'kind'))
        if (field not in fields or kind != fields[field][0] or field in [item['id'] for item in rows] or
                not isinstance(label, str) or not 1 <= len(label) <= 63 or any(c in label for c in '\\"\n\r')):
            raise ValueError('Invalid or duplicate X-T3 binding control: %r' % field)
        body, behavior = _physical(physical, physical_id)
        if not body:
            raise ValueError('X-T3 binding control is not a body control: ' + physical_id)
        connection = row.get('connection')
        if connection is not None and connection not in body.get('connection_ids', []):
            raise ValueError('X-T3 control lacks its declared connection: ' + field)
        if kind == 'turning':
            motion = behavior.get('motion') or {}
            if behavior.get('kind') != 'dial' or motion.get('kind') != 'steps':
                raise ValueError('X-T3 turning control lacks step behavior: ' + physical_id)
            events = []
            for side in ('decrease', 'increase'):
                inputs, event = _inputs(ids, motion[side]['name'])
                if any(item.get('scanner') for item in inputs) or not any(
                        item['target'] == dict(kind='control', control_id=physical_id) for item in inputs):
                    raise ValueError('X-T3 encoder turn is not a claimed native event: ' + field)
                events.append(event)
            key_rows += [(field, event) for event in events]
            rows.append(dict(id=field, physical_id=physical_id, label=label, kind=kind,
                             decrease=events[0], increase=events[1]))
        elif kind == 'button':
            event = _button(row, physical_id, behavior, ids)
            key_rows.append((field, event))
            rows.append(dict(id=field, physical_id=physical_id, label=label, kind=kind, key=event))
        elif kind == 'position':
            order, keys, native_keys, captions = _position(row, physical_id, body, behavior, ids, fields)
            key_rows += [(field, key) for key in keys + native_keys]
            counts[field] = len(keys)
            rows.append(dict(id=field, physical_id=physical_id, label=label, kind=kind, keys=keys, positions=order,
                             native_keys=native_keys, **({'captions': [captions[name] for name in order]}
                                                         if captions else {})))
        else:
            raise ValueError('Unknown X-T3 control kind: %r' % kind)
    if len({key for _, key in key_rows}) != len(key_rows):
        raise ValueError('X-T3 binding controls share a UI event')
    return rows, key_rows, counts


def position_defaults(declaration, rows, found):
    """Each position control's own native values: {action id: ({control: keys}, {control: stock notch index})}.

    A declared control lists one value key of its action per notch, in physical order, and may
    name the notch stock reads while the dial is bound to that action."""
    declared = declaration.get('position_defaults', {})
    positions = {row['id']: row['positions'] for row in rows if row['kind'] == 'position'}
    values = {entry['id']: {value['key'] for value in action_values} for entry, action_values in found}
    if not set(declared) <= set(positions):
        raise ValueError('X-T3 position defaults name an undeclared position control')
    result = {}
    for control, row in declared.items():
        action, keys, stock = row.get('action'), row.get('values'), row.get('stock_position')
        if (action not in values or not isinstance(keys, list) or len(keys) != len(positions[control]) or
                any(type(key) is not int or key not in values[action] for key in keys) or
                (stock is not None and stock not in positions[control]) or
                not isinstance(row.get('basis'), str) or not row['basis']):
            raise ValueError('X-T3 position defaults differ from the control\'s notches or action: ' + control)
        defaults, stocks = result.setdefault(action, ({}, {}))
        defaults[control] = keys
        if stock is not None:
            stocks[control] = positions[control].index(stock)
    return result


def check_position_readers(firmware, declaration, rows):
    """Each remappable position control's stock readers: their bodies, key list and checked key_is_set calls.

    Each call loads r0 with a key, calls key_is_set and compares the result with 1; the target names
    each call's return address (the word after `bl key_is_set`), and the binding's key_is_set entry
    hook answers only those calls."""
    readers = declaration.get('position_readers') or {}
    target = firmware.json(TARGET)
    symbols = target.get('symbols', {})
    checked = readers.get('key_is_set') or {}
    key_is_set = int(checked.get('address', '0'), 0)

    def witness(proof, description):
        if sha256(firmware.read(int(proof['address'], 0), proof['size'])).hexdigest() != proof['sha256']:
            raise ValueError('X-T3 stock %s bytes changed' % description)

    witness(checked, 'key_is_set')
    if int(symbols.get('key_is_set', '0'), 0) != key_is_set:
        raise ValueError('X-T3 target key_is_set differs from the checked position reader query')
    controls = readers.get('controls') or {}
    positions = [row for row in rows if row['kind'] == 'position']
    if set(controls) != {row['id'] for row in positions}:
        raise ValueError('X-T3 position controls and their checked stock readers differ')
    for row in positions:
        reader = controls[row['id']]
        if not reader.get('readers') or not reader.get('key_checks'):
            raise ValueError('X-T3 %s lacks its checked stock readers' % row['id'])
        for proof in reader['readers']:
            witness(proof, row['id'] + ' reader')
        for check in reader['key_checks']:
            back = int(check['return'], 0)
            words = [int(word, 0) for word in check['words']]
            found = list(struct.unpack('<3I', firmware.read(back - 8, 12)))
            load, call = words[0], words[1]
            offset = (call & 0xffffff) - ((call & 0x800000) << 1)
            # mov r0, rN or movw r0, #key
            loads_r0 = (load & 0xfffffff0) == 0xe1a00000 or (load & 0xfff0f000) == 0xe3000000
            if (found != words or not loads_r0 or call >> 24 != 0xeb or back + 4 + 4 * offset != key_is_set or
                    words[2] != 0xe3500001 or int(symbols.get(check['symbol'], '0'), 0) != back):
                raise ValueError('X-T3 %s no longer queries key_is_set at %s' % (row['id'], check['return']))
        place = reader.get('key_list')
        if place is not None:
            keys, address = [], int(place['address'], 0)
            declared = row['keys'] + row['native_keys']
            while len(keys) <= len(declared) + 8:
                key = struct.unpack('<H', firmware.read(address + place['stride'] * len(keys), 2))[0]
                if key == 0:
                    break
                keys.append(key)
            if not set(declared) <= set(keys):
                raise ValueError('X-T3 %s keys are not all in its stock reader\'s list' % row['id'])


def contract(firmware, providers, stock_labels):
    """Return the shared binding catalog for the X-T3 5.11 controls and stock actions."""
    declaration = firmware.json(DECLARATION)
    if (declaration.get('schema') != 1 or declaration.get('firmware') != FIRMWARE_ID or
            declaration.get('firmware_sha256') != firmware.entry['source']['sha256']):
        raise ValueError('X-T3 bindings declaration differs from the selected firmware')
    for path in (Path(__file__), Path(catalog.__file__)):
        firmware.inputs[str(path.relative_to(registry.ROOT))] = sha256(path.read_bytes()).hexdigest()
    rows, key_rows, counts = controls(firmware, declaration, catalog._control_fields(firmware.json(catalog.CONTROLS_SCHEMA)))
    check_position_readers(firmware, declaration, rows)

    found, missing = stock_actions(firmware)
    if firmware.json(GENERATED) != json.loads(emit(_document(firmware, found, missing))):
        raise ValueError('X-T3 stock actions differ from %s; run actions.py --firmware %s --write' %
                         (GENERATED.name, FIRMWARE_ID))
    identities = action_identities.load()
    defaults = position_defaults(declaration, rows, found)
    actions = []
    for entry, values in found:
        identifier = entry['id']
        if identifier not in identities['stock_names'] or identifier not in identities['bindings']:
            raise ValueError(identifier + ' stock action lacks its allocated binding identity')
        numeric = [value['number'] for value in values if 'number' in value]
        # A live list (the lens f-numbers) is ascending, so it stops at its ends like a dial.
        directional = entry.get('live') or len(numeric) > 2 and (
            all(a > b for a, b in zip(numeric, numeric[1:])) or all(a < b for a, b in zip(numeric, numeric[1:])))
        action = dict(id=identifier, binding='FUJIMOD_BINDING_' + identifier.upper(), setting=entry['setting'],
                      values=values, defaults=None, directional=int(directional), label=stock_labels[identifier],
                      profile_row=False, live=bool(entry.get('live')))
        if identifier in defaults:
            action['position_defaults'], action['position_stock'] = defaults[identifier]
        actions.append(action)

    triggers = declaration.get('triggers', [])
    if (not triggers or len(set(triggers)) != len(triggers) or
            any(name not in identities['bindings'] or name in identities['stock_names'] for name in triggers)):
        raise ValueError('X-T3 binding trigger lacks a distinct allocated identity')
    if not set(providers) <= set(triggers):
        raise ValueError('X-T3 binding provider lacks a declared trigger identity')
    # No checked stock Fn list is declared for this body, so it offers no
    # button as another button (key_bindings.def).
    return firmware.inputs, (rows, key_rows, providers, actions, [], None)
