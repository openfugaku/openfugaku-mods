"""SHOOTING MENU > AE/AF & SCENE through native input: one row in AE/AF-LOCK
MODE's place opens a page with the stock AE/AF-LOCK MODE, AE/AF-LOCK BUTTON
and SCENE POSITION settings (their stock values, read live from the stock
popups). A value chosen there is the stock setting's value
(ui_setting_current_value) and survives turning the camera off and on. The
stock AE/AF-LOCK BUTTON and SCENE POSITION rows (SCENE POSITION's greyed
"PROGRAM AE" in P/S/A/M) are not in the SHOOTING MENU; on the page SCENE
POSITION is greyed in P/S/A/M and selectable with the AUTO lever, as stock."""
from emulator.viewer.menu_rows import row_statuses
from tools.walkthroughs import spare_scratch
from tools.walkthroughs.applicability import needs, needs_capability, needs_linked
from functools import cache
from importlib import import_module
from io import BytesIO
import ctypes
import struct

import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.per_theme import for_each_theme, in_stock_style, wait_style_loaded

PAGE = 'ae_af_lock_item'
LEVER = 'control:auto_mode_selector_lever'
# Each row's stock setting, by generate.py's name for it: its id, row key and
# popup option keys are the body's (_binding).
LOCK_ROWS = (('ae_af_lock_mode_item', 1, 'AE_AF_LOCK_MODE'),
             ('ae_af_lock_button_item', 2, 'AE_AF_LOCK_BUTTON'))
SCENE_ROW = ('scene_position_item', 3, 'SCENE_POSITION')
ROWS = LOCK_ROWS + (SCENE_ROW,)
MODE_KEY, BUTTON_KEY, SCENE_POSITION_KEY = 0x57, 0x54, 0x34
# A lib/menu choice popup's hidden blank row (X70_MOD_VALUE_BLANK).
BLANK = 0x7ffffffd
# Row status in the cursor (stock availability): 0 shown, 2 shown greyed, 3 hidden.
SHOWN, GREYED, HIDDEN = 0, 2, 3
# Stock values chosen on the page: each lock setting's last popup option,
# AE/AF-LOCK MODE "ON/OFF SWITCH" and AE/AF-LOCK BUTTON "AE/AF LOCK"; both
# differ from the defaults.
LOCKS = tuple(setting for _, _, setting in LOCK_ROWS)
# SCENE POSITION: the popup's fourth option, LANDSCAPE (key 3), chosen on the
# page. The emulator cannot run ADVANCED SR AUTO's (key 0, the default) live
# view scaler (fujimod emulator-exr2-isp-output: "scaler zero-chroma validity
# tags are unsupported"; also why controls/auto/choice_0 fails), so before the
# lever goes to AUTO the scene is set to PORTRAIT (key 1) through stock
# ui_apply_setting, as a fixture. That call also switches the record mode
# to the scene's (PORTRAIT, 0x5) and live view to the AUTO page (0x3e) with
# the lever still at manual, a state stock cannot reach. So the fixture runs
# just before the lever goes to AUTO, with no P screenshot between them (a
# P screenshot waits for a P page that no longer comes: "No finished stock
# OSD memory frame"; whether the P page came first depended on menu timing,
# so only some themes failed).
SCENE_INDEX, SCENE_KEY, START_SCENE = 3, 3, 1
# ui_input_settings word 0: record mode (tools/walkthroughs/framing/exposure.py).
P, S, A, M = 0x21, 0x22, 0x23, 0x24
MANUAL_MODES = (P, S, A, M)


# Card page geometry on the 720x480 LCD capture (lib/menu cards.c): rows of
# 48 px from y 96; values end at x 650 (FILM EFFECTS' "OFF" ink ends at 649),
# the selected row's submenu arrow starts at 655; the card panel's edge is
# x 675. The rows' value plate (TEENAGE, CUPERTINO) starts at x 518.
ROW_TOP, ROW_HEIGHT = 96, 48
VALUE_LEFT, VALUE_END, ARROW, PANEL_END = 520, 651, 655, 674
EMPTY_Y = 330                      # inside the panel, below the three rows
INK, SPILL = 90, 60                # summed RGB difference from the row's background
MIN_CONTRAST = 3.0                 # value ink against its plate (WCAG ratio)

# The AE/AF & SCENE page (FM_MENU_ORDER_AE_AF_PAGE).
PAGE = ref(menu='ae_af_lock_item')
# The FUJIMOD style's list: the chevron is a narrow mark at the row's right end.
CHEVRON_MAX = 16


def _drawn_texts(camera):
    """The composed box of every text Focalized UI drew, unclipped."""
    from tools.focalized_ui.drawn_text import scroll_view_diagnostic
    return [(entry['text'], entry['composed_box'])
            for entry in scroll_view_diagnostic(camera.board, camera.symbols, [])['texts']
            if entry['layer_drawn_visible'] and entry['text'].strip()]


def _luminance(rgb):
    c = np.asarray(rgb, dtype=float) / 255
    c = np.where(c <= 0.03928, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    return float(c @ [0.2126, 0.7152, 0.0722])


def value_layout(camera, guide, selected, legible):
    """Every row's value inside the card's value plate, ending left of the
    submenu arrow (which never covers it), nothing drawn past the panel, and
    each value in `legible` (row indices) at least MIN_CONTRAST against its
    plate. Reports per-row ink extents and contrast. This is lib/menu's card
    (cards.c), where stock draws the page; focalized_value_layout checks the
    same properties where Focalized UI draws it."""
    with Image.open(BytesIO(camera._capture(allow_selection_change=True).png())) as image:
        rgb = np.asarray(image.convert('RGB'), dtype=int)
    empty = rgb[EMPTY_Y]
    report, problems = [], []
    for row in range(len(ROWS)):
        band = rgb[ROW_TOP + ROW_HEIGHT * row + 8:ROW_TOP + ROW_HEIGHT * row + 40]
        plate = band[:, VALUE_LEFT:PANEL_END].reshape(-1, 3)
        colors, counts = np.unique(plate, axis=0, return_counts=True)
        background = colors[counts.argmax()]
        ink = np.abs(band - background).sum(axis=2) > INK
        columns = np.flatnonzero(ink[:, :PANEL_END].any(axis=0))
        value = columns[(columns >= VALUE_LEFT) & (columns < VALUE_END)]
        late = columns[(columns >= VALUE_END) & (columns < PANEL_END)]
        spill = int((np.abs(band[:, PANEL_END + 3:] - empty[PANEL_END + 3:]).sum(axis=2) > SPILL).sum())
        entry = dict(row=row, value=[int(value.min()), int(value.max())] if value.size else None,
                     past_value_end=[int(late.min()), int(late.max())] if late.size else None, spill=spill)
        if not value.size and row in legible:
            # A greyed row's value can sit below the ink threshold.
            problems.append((row, 'no value drawn'))
        if spill:
            problems.append((row, 'drawn past the card panel', spill))
        if row == selected:
            # The submenu arrow (absent in CUPERTINO) only right of the value.
            if late.size and late.min() < ARROW:
                problems.append((row, 'value runs into the submenu arrow', entry['past_value_end']))
        elif late.size:
            problems.append((row, 'value past the value column', entry['past_value_end']))
        if value.size:
            # The glyphs' own color: the ink pixels farthest from the plate
            # (the upper quartile; edges are blended with the plate).
            pixels = band[:, VALUE_LEFT:VALUE_END][ink[:, VALUE_LEFT:VALUE_END]]
            plate_l = _luminance(background)
            levels = np.array([_luminance(p) for p in pixels])
            far = levels[np.argsort(np.abs(levels - plate_l))][-max(1, len(levels) // 4):]
            lighter, darker = sorted((float(np.median(far)), plate_l), reverse=True)
            entry['contrast'] = round((lighter + 0.05) / (darker + 0.05), 2)
            if row in legible and entry['contrast'] < MIN_CONTRAST:
                problems.append((row, 'value not legible on its plate', entry['contrast']))
        report.append(entry)
    guide.report.setdefault('value_layout', []).append(dict(selected=selected, rows=report))
    assert not problems, (problems, report)


def focalized_value_layout(camera, guide, selected, legible):
    """The same properties where Focalized UI draws the page (the FUJIMOD
    style): every row's value is drawn, ends inside its row and inside the
    screen, and never runs into the row's chevron; each value in `legible`
    (row indices) is at least MIN_CONTRAST against the row behind it. Reads
    the menu's published row geometry, the row query's values and the
    captured frame."""
    from tools.focalized_ui.row_query import app_row
    with Image.open(BytesIO(camera._capture(allow_selection_change=True).png())) as image:
        rgb = np.asarray(image.convert('RGB'), dtype=int)
    snapshot = camera.focalized_ui_menu.snapshot(camera.board)
    assert snapshot is not None, 'the FUJIMOD menu published no snapshot'
    texts = _drawn_texts(camera)
    screen_height, screen_width = rgb.shape[:2]
    first_top = snapshot.rows_top - snapshot.rows_scroll_offset
    left, right = snapshot.rows_left, snapshot.rows_left + snapshot.rows_width
    rows = []
    for index in range(snapshot.item_count):
        row = app_row(camera.board, camera.symbols, index)
        if row is None:
            break
        rows.append((index, bytes(row.value.utf8).split(b'\0')[0].decode('utf-8', 'replace')))
    assert rows, 'the FUJIMOD menu lists no row'
    bands = []
    for index, _ in rows:
        top = int(round(first_top + index * snapshot.row_height))
        band = rgb[max(0, top):max(0, top) + int(round(snapshot.row_height))]
        colors, counts = np.unique(band.reshape(-1, 3), axis=0, return_counts=True)
        background = colors[counts.argmax()]
        ink = np.abs(band - background).sum(axis=2) > INK
        groups = []
        for column in np.flatnonzero(ink.any(axis=0)):
            if groups and column - groups[-1][1] <= 4:
                groups[-1][1] = int(column)
            else:
                groups.append([int(column), int(column)])
        # The chevron is the narrow mark at the row's right end; a row that
        # opens nothing draws none, and a value drawn into one joins its ink.
        marks = [start for start, end in groups if end - start < CHEVRON_MAX and start > right - 60]
        bands.append((top, band, background, min(marks) if marks else None))
    report, problems = [], []
    for (index, value), (top, band, background, chevron) in zip(rows, bands):
        entry = dict(row=index, value=value or None, top=top, chevron=chevron)
        drawn = [box for text, box in texts
                 if text == value and top <= (box[1] + box[3]) / 2 <= top + snapshot.row_height]
        if not value:
            problems.append((index, 'no value published'))
        elif not drawn:
            problems.append((index, 'value not drawn', value))
        else:
            box = drawn[0]
            entry['box'] = [round(float(v), 1) for v in box]
            if not (left <= box[0] and box[2] <= right and top <= box[1] and box[3] <= top + snapshot.row_height):
                problems.append((index, 'value past its row', entry['box']))
            if not (0 <= box[0] and box[2] <= screen_width and 0 <= box[1] and box[3] <= screen_height):
                problems.append((index, 'value past the screen edge', entry['box']))
            if chevron is not None and box[2] > chevron:
                problems.append((index, 'value runs into the row chevron', entry['box']))
            columns = band[:, max(0, int(box[0])):min(band.shape[1], int(np.ceil(box[2])))]
            pixels = columns[np.abs(columns - background).sum(axis=2) > INK]
            if len(pixels):
                # The glyphs' own color, as value_layout reads it.
                plate = _luminance(background)
                levels = np.array([_luminance(p) for p in pixels])
                far = levels[np.argsort(np.abs(levels - plate))][-max(1, len(levels) // 4):]
                lighter, darker = sorted((float(np.median(far)), plate), reverse=True)
                entry['contrast'] = round((lighter + 0.05) / (darker + 0.05), 2)
                if index in legible and entry['contrast'] < MIN_CONTRAST:
                    problems.append((index, 'value not legible on its row', entry['contrast']))
        report.append(entry)
    guide.report.setdefault('focalized_value_layout', []).append(dict(selected=selected, rows=report))
    assert not problems, (problems, report)


def check_values(camera, guide, selected, legible):
    """The page's values as the style that draws it shows them: lib/menu's
    card where stock draws the page, the drawn rows where Focalized UI does."""
    if camera.focalized_ui_menu is not None and camera.focalized_ui_menu.open(camera.board):
        focalized_value_layout(camera, guide, selected, legible)
    else:
        value_layout(camera, guide, selected, legible)


@cache
def _bindings(firmware_id):
    return import_module('decomp.mods.menu-order.generate').bindings(firmware_id)


def _binding(camera, setting):
    """The body's stock setting: its id, SHOOTING MENU row key and popup option keys."""
    return _bindings(camera.catalog.firmware_id)[setting]


@cache
def _labels(firmware_id):
    return import_module('decomp.mods.menu-order.generate').labels(firmware_id)


def stock_label(camera, setting):
    """The body's stock name for the row, e.g. AF-LOCK MODE on the X-E2S."""
    return _labels(camera.catalog.firmware_id)[setting]


def options(camera, setting):
    """The stock popup's option keys, in order: a page row lists them by index."""
    return _binding(camera, setting)['values']


def wanted(camera, setting):
    return options(camera, setting)[-1]


def stock_value(camera, setting):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, camera.symbols['ui_setting_current_value'],
                      _binding(camera, setting)['setting'])


def shooting_statuses(camera):
    """SHOOTING MENU's rows and their cursor status."""
    camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x3b))
    menu = camera.menu()
    return row_statuses(menu)


def page_statuses(camera):
    camera.select_menu_item(ref(menu=LOCK_ROWS[0][0]))
    menu = camera.menu()
    return row_statuses(menu)


def _word(camera):
    return camera.word(camera.symbols['ui_input_settings'])


def _start_scene(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    with guide.fixture('Scene PORTRAIT before AUTO (the emulator cannot show ADVANCED SR AUTO)'):
        guest_call(camera.board, camera.symbols['ui_apply_setting'],
                   _binding(camera, SCENE_ROW[2])['setting'], START_SCENE)
        assert stock_value(camera, SCENE_ROW[2]) == START_SCENE


def _lever(camera, guide, position, before=None):
    want_auto = position == 'AUTO'
    with guide.step('AUTO lever to ' + position):
        camera.return_to_shooting()
        if before:
            before()
        camera.set_control_position('auto_mode_selector_lever', position,
                                    lambda: (_word(camera) not in MANUAL_MODES) == want_auto)


BUTTON_DIAL = ('SET-UP', 'BUTTON/DIAL SETTING')


@needs(PAGE)
@walkthrough('View AE/AF-LOCK MODE and AE/AF-LOCK BUTTON in BUTTON/DIAL SETTING', role='test')
def focalized_placement(camera, guide):
    """Focalized UI lists the two lock settings in SET-UP > BUTTON/DIAL
    SETTING, and its SHOOTING MENU has no AE/AF & SCENE row."""
    from tools.walkthroughs.menu_labels import ENABLED, HIDDEN, new_style, page_statuses, select_row
    assert new_style(camera), 'Focalized UI draws the menu'
    labels = import_module('decomp.mods.menu-order.generate').focalized_labels(camera.catalog.firmware_id)
    names = [labels[setting] for setting in LOCKS]
    guide.report['labels'] = names
    for label in names:
        with guide.step(f'View SET-UP > BUTTON/DIAL SETTING > {label}'):
            row = select_row(camera, *BUTTON_DIAL, label)
            assert row['status'] == ENABLED and row['focusable'], row
    guide.report['button_dial'] = page_statuses(camera, *BUTTON_DIAL)
    shooting = page_statuses(camera, 'SHOOTING MENU')
    guide.report['shooting'] = shooting
    for label in ('AE/AF & SCENE', *names):
        assert shooting.get(label, HIDDEN) == HIDDEN, shooting


@in_stock_style
@needs(PAGE)
@walkthrough('Open AE/AF & SCENE', role='test')
def ae_af_lock_page(camera, guide):
    statuses = shooting_statuses(camera)
    guide.report['statuses'] = {hex(key): statuses.get(key) for key in (MODE_KEY, BUTTON_KEY, SCENE_POSITION_KEY)}
    with guide.step('AE/AF & SCENE replaces AE/AF-LOCK MODE, AE/AF-LOCK BUTTON and the greyed PROGRAM AE row'):
        assert statuses[MODE_KEY] == SHOWN, guide.report['statuses']
        assert statuses[BUTTON_KEY] == HIDDEN and statuses[SCENE_POSITION_KEY] == HIDDEN, guide.report['statuses']
    with guide.step('View AE/AF & SCENE in the SHOOTING MENU'):
        camera.select_menu_item(PAGE)
        assert camera.menu()['selected_item']['value'] == MODE_KEY
    with guide.step('View the AE/AF & SCENE page with AE/AF-LOCK MODE selected'):
        camera.select_menu_item(ref(menu=LOCK_ROWS[0][0]))
        menu = camera.menu()
        assert [row['value'] for row in menu['raw_items']] == [key for _, key, _ in ROWS], menu['raw_items']
        guide.report['page_statuses'] = menu['item_statuses']
        assert menu['item_statuses'][2] == GREYED, ('SCENE POSITION is not greyed in P', menu['item_statuses'])
        check_values(camera, guide, 0, legible=(0, 1))
    with guide.step('View the AE/AF & SCENE page with AE/AF-LOCK BUTTON selected'):
        camera.select_menu_item(ref(menu=LOCK_ROWS[1][0]))
        assert camera.menu()['selected_item']['value'] == LOCK_ROWS[1][1]
        check_values(camera, guide, 1, legible=(0, 1))
    for name, _, setting in LOCK_ROWS:
        label = stock_label(camera, setting)
        row = ref(menu=name)
        camera.select_menu_item(row)
        current = stock_value(camera, setting)
        with guide.step(f'Open AE/AF & SCENE > {label}: its stock values'):
            camera.open_menu_item(row)
            assert camera.menu_is_open()
            menu = camera.menu()
            guide.report[label] = dict(values=[item['value'] for item in menu['raw_items']],
                                       selected=menu['selected_item']['value'], stock=current)
            values = [item['value'] for item in menu['raw_items'] if item['value'] != BLANK]
            keys = options(camera, setting)
            assert values == list(range(len(keys))), (keys, menu['raw_items'])
            assert menu['selected_item']['value'] == keys.index(current), guide.report[label]
        camera.press('menu')
    camera.return_to_shooting()


for_each_theme(ae_af_lock_page)


# The menu tree's view of the page (lib/menu-tree), read on the camera: the
# hand-written record's tree_node names the declared page, and each row
# record's tree_node names the declared VALUE row of this file's action.
TREE_NONE = 0xffffffff
# Shared temporary storage for FM_MenuNode and FM_Action output.
TREE_SCRATCH_BYTES = 256
SHOOTING = 0x0100               # FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING)
KIND_PAGE, KIND_VALUE = 0, 2
# FM_MenuStatus_ENABLED, _DISABLED, _HIDDEN -> the cursor statuses above.
TREE_STATUS = {0: SHOWN, 1: GREYED, 2: HIDDEN}


def _guest(camera, address, *arguments):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, address, *arguments) & 0xffffffff


def _address(camera, name):
    value = camera.symbols[name]
    return int(value, 0) if isinstance(value, str) else int(value)


def _read_word(camera, address, offset=0):
    return int.from_bytes(camera.board.read_memory(address + offset, 4, 0), 'little')


def _read_string(camera, address):
    if not address:
        return ''
    text = b''
    while True:
        chunk = camera.board.read_memory(address + len(text), 32, 0)
        end = chunk.find(b'\0')
        if end >= 0:
            return (text + chunk[:end]).decode('utf-8', 'replace')
        text += chunk


def _tree_node(camera, identity, out):
    """struct FM_MenuNode, as FM_Menu_getNode fills it."""
    assert _guest(camera, camera.symbols['FM_Menu_getNode'], identity, out) == 0, hex(identity)
    data = camera.board.read_memory(out, 144, 0)
    found, kind, status, children, action, target = struct.unpack_from('<IIIiII', data)
    text = lambda offset: bytes(data[offset:offset + 48]).split(b'\0', 1)[0].decode()
    return dict(id=found, kind=kind, status=status, children=children, action=action,
                target=target, label=text(36), value=text(88))


def _tree_children(camera, parent, out):
    node = _tree_node(camera, parent, out)
    return [_guest(camera, camera.symbols['FM_Menu_getChildId'], parent, index)
            for index in range(node['children'])]


def _record(camera, name):
    """The hand-written record's address and struct x70_menu_item."""
    from tools.focalized_ui.observation import MenuItem
    address = _address(camera, name)
    return address, MenuItem.from_buffer_copy(
        camera.board.read_memory(address, ctypes.sizeof(MenuItem), 0))


def _record_status(camera, address, record):
    """The record's row status as stock's cursor reads it: its own functions."""
    shown = _guest(camera, record.visible, address) if record.visible else 1
    greyed = _guest(camera, record.disabled, address) if record.disabled else 0
    return HIDDEN if not shown else GREYED if greyed else SHOWN


def _record_value(camera, record):
    """The row's value text, as the record's own text resource gives it."""
    if not record.value_resource:
        return ''
    function = _read_word(camera, record.value_resource, 8)     # text_fn
    return _read_string(camera, _guest(camera, function, record.value_resource))


def _tree_action(camera, identity, out):
    """struct FM_Action, as FM_Action_get fills it: kind, count, current, label."""
    assert _guest(camera, camera.symbols['FM_Action_get'], identity, out) == 0, hex(identity)
    data = camera.board.read_memory(out, 68, 0)
    kind, = struct.unpack_from('<i', data, 0)
    count, current = struct.unpack_from('<iI', data, 8)
    return dict(kind=kind, count=count, current=current,
                label=bytes(data[20:68]).split(b'\0', 1)[0].decode())


# The page's rows: the record that stands for each row and its stock setting,
# whether the action lists the stock popup's options, and whether the
# action's current option must be one of them.
TREE_ROWS = ((('ae_af_lock_mode_item', LOCK_ROWS[0][2]), True, True),
             (('ae_af_lock_button_item', LOCK_ROWS[1][2]), True, True),
             (('scene_position_item', SCENE_ROW[2]), False, False))


@needs(PAGE)
@needs_linked('FM_Menu_getNode')
@walkthrough('The tree lists AE/AF & SCENE as the declared page with the hand-written rows',
             role='test')
def ae_af_scene_tree(camera, guide):
    """Read the menu tree itself (lib/menu-tree): the AE/AF & SCENE record's
    tree_node is the declared page, listed once in the SHOOTING MENU, and its
    three children are VALUE rows of this mod's actions whose labels, values
    and statuses are the hand-written records' (each record's own label, its
    value text, and its visible/disabled answers)."""
    scratch = spare_scratch.reserve(camera, TREE_SCRATCH_BYTES)
    assert scratch, 'the tree read has no scratch memory'
    try:
        _, record = _record(camera, PAGE.menu)
        page = record.tree_node
        with guide.step('The record names the declared page, listed once in the SHOOTING MENU'):
            assert page != TREE_NONE and page & 0xffff >= 0x3000, hex(page)
            node = _tree_node(camera, page, scratch)
            assert (node['kind'], node['label']) == (KIND_PAGE, 'AE/AF & SCENE'), node
            assert node['children'] == len(TREE_ROWS), node
            assert _guest(camera, camera.symbols['FM_Menu_getParentId'], page) == SHOOTING
            children = _tree_children(camera, SHOOTING, scratch)
            assert children.count(page) == 1, [hex(child) for child in children]
        with guide.step('Its rows are the hand-written rows, as VALUE rows of this mod'):
            rows = _tree_children(camera, page, scratch)
            assert len(rows) == len(TREE_ROWS), [hex(row) for row in rows]
            guide.report['rows'] = []
            for identity, ((name, setting), listed, holds) in zip(rows, TREE_ROWS):
                address, row = _record(camera, name)
                node = _tree_node(camera, identity, scratch)
                action = _tree_action(camera, node['action'], scratch)
                value = _record_value(camera, row)
                label = _read_string(camera, row.label)
                status = _record_status(camera, address, row)
                guide.report['rows'].append(dict(
                    record=name, node=hex(identity), label=node['label'], value=node['value'],
                    status=node['status'], record_label=label, record_value=value,
                    record_status=status, action=hex(node['action']), options=action['count']))
                assert row.tree_node == identity, (name, hex(row.tree_node), hex(identity))
                assert node['kind'] == KIND_VALUE, (name, node)
                assert node['label'] == label == action['label'], (name, node['label'], label,
                                                                   action['label'])
                # In P the tree names the exposure mode on the greyed SCENE POSITION row, as stock does.
                shown = 'PROGRAM AE' if setting == SCENE_ROW[2] and _word(camera) == P else value
                assert value and node['value'] == shown, (name, node['value'], shown)
                assert TREE_STATUS[node['status']] == status, (name, node['status'], status)
                assert action['kind'] == 0 and action['count'] > 0, (name, action)
                if listed:
                    assert action['count'] == len(options(camera, setting)), (name, action)
                if holds:
                    assert action['current'] == stock_value(camera, setting), (name, action)
    finally:
        spare_scratch.release(camera, scratch)


@in_stock_style
@needs(PAGE)
@walkthrough('Keep AE/AF-LOCK MODE and BUTTON after turning the camera off and on', role='test')
def ae_af_lock_settings(camera, guide):
    want = {setting: wanted(camera, setting) for setting in LOCKS}
    before = {setting: stock_value(camera, setting) for setting in LOCKS}
    guide.report['before'] = before
    assert all(before[setting] != value for setting, value in want.items()), (before, want)
    for name, _, setting in LOCK_ROWS:
        label = stock_label(camera, setting)
        index = options(camera, setting).index(want[setting])
        apply_menu_choice(camera, guide, name, index, f'{label} value {want[setting]}')
        with guide.step(f'The stock {label} setting changed'):
            assert stock_value(camera, setting) == want[setting], (label, stock_value(camera, setting))
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    wait_style_loaded(camera)
    camera.return_to_shooting()
    after = {setting: stock_value(camera, setting) for setting in LOCKS}
    guide.report['after_power_cycle'] = after
    with guide.step('The stock settings kept their values'):
        assert after == want, after
    for name, _, setting in LOCK_ROWS:
        label = stock_label(camera, setting)
        row = ref(menu=name)
        camera.select_menu_item(row)
        camera.open_menu_item(row)
        with guide.step(f'Read {label} after restarting'):
            assert camera.menu()['selected_item']['value'] == options(camera, setting).index(want[setting])
        camera.press('menu')
    camera.return_to_shooting()


@in_stock_style
@needs(PAGE)
@needs_capability(LEVER)
@walkthrough('Choose SCENE POSITION on AE/AF & SCENE with the AUTO lever', role='test')
def scene_position(camera, guide):
    name, key, setting = SCENE_ROW
    label = stock_label(camera, setting)
    report = guide.report
    with guide.step('P: SCENE POSITION is greyed on the page'):
        report['P'] = dict(mode=hex(_word(camera)), page=page_statuses(camera), list=shooting_statuses(camera).get(SCENE_POSITION_KEY))
        assert _word(camera) in MANUAL_MODES and report['P']['page'][key] == GREYED, report['P']
        assert report['P']['list'] == HIDDEN, report['P']
    camera.return_to_shooting()
    _lever(camera, guide, 'AUTO', before=lambda: _start_scene(camera, guide))
    with guide.step('AUTO: SCENE POSITION is selectable on the page, not a SHOOTING MENU row'):
        report['AUTO'] = dict(mode=hex(_word(camera)), page=page_statuses(camera),
                              list=shooting_statuses(camera).get(SCENE_POSITION_KEY), stock=stock_value(camera, setting))
        assert report['AUTO']['page'][key] == SHOWN and report['AUTO']['list'] == HIDDEN, report['AUTO']
        assert report['AUTO']['stock'] != SCENE_KEY, report['AUTO']
    with guide.step('AUTO: the SCENE POSITION value inside its plate and legible'):
        camera.select_menu_item(ref(menu=name))
        statuses = page_statuses(camera)
        camera.select_menu_item(ref(menu=name))
        check_values(camera, guide, 2, legible=[i for i, (_, k, _) in enumerate(ROWS) if statuses[k] == SHOWN])
    apply_menu_choice(camera, guide, name, SCENE_INDEX, 'LANDSCAPE')
    with guide.step('The stock SCENE POSITION setting changed'):
        assert stock_value(camera, setting) == SCENE_KEY, stock_value(camera, setting)
    camera.return_to_shooting()


for_each_theme(scene_position)


@in_stock_style
@needs(PAGE)
@needs_capability(LEVER)
@walkthrough('Keep SCENE POSITION after turning the camera off and on', role='test', start_from=scene_position)
def scene_position_kept(camera, guide):
    name, key, setting = SCENE_ROW
    label = stock_label(camera, setting)
    report = guide.report
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    wait_style_loaded(camera)
    camera.return_to_shooting()
    with guide.step('SCENE POSITION kept LANDSCAPE'):
        report['after_power_cycle'] = stock_value(camera, setting)
        assert report['after_power_cycle'] == SCENE_KEY, report['after_power_cycle']
        row = ref(menu=name)
        camera.select_menu_item(row)
        check_values(camera, guide, 2, legible=(0, 2))
        camera.select_menu_item(row)
        camera.open_menu_item(row)
        assert camera.menu()['selected_item']['value'] == SCENE_INDEX
    camera.press('menu')
    _lever(camera, guide, 'manual')
    with guide.step('Back in P/S/A/M: SCENE POSITION greyed again'):
        assert page_statuses(camera)[key] == GREYED
    camera.return_to_shooting()


def _mode(camera, guide, label, predicate, before=None, **controls):
    camera.return_to_shooting()
    if before:
        before()
    for control, position in controls.items():
        camera.set_control_position(control, position, predicate)
    statuses = shooting_statuses(camera)
    report = dict(record_mode=hex(_word(camera)), scene_position=statuses.get(SCENE_POSITION_KEY),
                  ae_af_lock=statuses.get(MODE_KEY), advanced_filter=statuses.get(0x8b))
    guide.report.setdefault('modes', {})[label] = report
    with guide.step(f'{label}: no greyed PROGRAM AE row, AE/AF & SCENE shown'):
        assert predicate(), report
        assert statuses.get(SCENE_POSITION_KEY) == HIDDEN and statuses.get(MODE_KEY) == SHOWN, report
    camera.return_to_shooting()


@in_stock_style
@needs(PAGE)
@needs_capability(LEVER)
@walkthrough('No greyed PROGRAM AE row in any exposure mode', role='test')
def exposure_modes(camera, guide):
    word = lambda: _word(camera)
    _mode(camera, guide, 'P', lambda: word() == P, shutter_speed_dial='A', aperture_ring='A')
    _mode(camera, guide, 'S', lambda: word() == S, shutter_speed_dial='250')
    _mode(camera, guide, 'M', lambda: word() == M, aperture_ring='8')
    _mode(camera, guide, 'A', lambda: word() == A, shutter_speed_dial='A')
    _mode(camera, guide, 'AUTO', lambda: word() not in MANUAL_MODES, before=lambda: _start_scene(camera, guide),
          auto_mode_selector_lever='AUTO')
    _mode(camera, guide, 'A again', lambda: word() == A, auto_mode_selector_lever='manual')
