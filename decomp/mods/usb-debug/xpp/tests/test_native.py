"""Native X-T20 graph tests for USB DEBUGGING and the stock Fn action.

The board uses physical ADC and GPIO inputs throughout the menu tests.
Filesystem and camera configuration fixtures are installed before power-on.
"""
import json
import struct
import time

import pytest

from tools import firmware_registry as registry

FIRMWARE = 'xt20-211'
pytestmark = pytest.mark.timeout(500, method='thread')
SETTINGS = {'setup': 'done', 'language': 'en'}
# Row value of the Fn assignment list's IMAGE SIZE action. The stock control below proves it by
# opening the UI_SETP_PIXEL chooser; there is no catalog fact for the assignment list itself.
FN_ASSIGNMENT_IMAGE_SIZE = 10
F7_INDEX = 0xF7
INSTRUCTION_STEP = 10_000_000
TICK_STEP = 2_400_000
MENU_TICKS = 4_800_000
ACTION_TICKS = 24_000_000
BOOT_INSTRUCTION_BUDGET = 1_000_000_000
ASSIGNMENT_INSTRUCTION_BUDGET = 1_000_000_000
ACTION_INSTRUCTION_BUDGET = 500_000_000
INSTRUCTION_WALL_LIMIT = 15.0
TICK_WALL_LIMIT = 15.0


def facts(entry):
    from tools.bringup.reference_inputs import firmware_document

    return firmware_document(entry)['facts']


def labels(entry):
    document = json.loads((registry.ROOT / entry['walkthrough']['path']).read_text())
    return document['native_menu']['labels']


def advance_instructions(board, count, *, wall=INSTRUCTION_WALL_LIMIT):
    """Run up to the instruction budget or three guest seconds, with a host deadline."""
    target = board.instructions + count
    deadline = board.virtual_ticks + 144_000_000
    started = time.monotonic()
    while board.instructions < target and board.virtual_ticks < deadline:
        assert time.monotonic() - started < wall, 'instruction advance exceeded its wall bound'
        before = (board.instructions, board.virtual_ticks)
        board.run(min(INSTRUCTION_STEP, target - board.instructions), pause_at_tick=deadline)
        assert board.failure is None, board.failure
        board.native.take_frames()
        assert (board.instructions, board.virtual_ticks) != before, 'board made no progress'


def advance_ticks(board, ticks, *, wall=TICK_WALL_LIMIT):
    """Advance guest time by `ticks`, one bounded chunk at a time."""
    deadline = board.virtual_ticks + ticks
    while board.virtual_ticks < deadline:
        started = time.monotonic()
        before = board.virtual_ticks
        board.run(1_000_000, pause_at_tick=deadline)
        assert time.monotonic() - started < wall, 'tick chunk exceeded its wall bound'
        assert board.failure is None, board.failure
        board.native.take_frames()
        assert board.virtual_ticks > before, 'board made no tick progress'


def wait_instructions(board, predicate, description, *, budget):
    end = board.instructions + budget
    deadline = board.virtual_ticks + 1_440_000_000
    started = time.monotonic()
    while True:
        value = predicate()
        if value:
            return value
        assert board.instructions < end and board.virtual_ticks < deadline, 'timed out waiting for ' + description
        assert time.monotonic() - started < 120, 'host timeout waiting for ' + description
        advance_instructions(board, INSTRUCTION_STEP)


def wait_ticks(board, predicate, description, *, budget):
    end = board.virtual_ticks + budget
    while True:
        value = predicate()
        if value:
            return value
        assert board.virtual_ticks < end, 'timed out waiting for ' + description
        advance_ticks(board, TICK_STEP)


def wait_usb_state(board, predicate, description, *, budget):
    """Observe each controller publication so a short core-reset halt cannot be missed."""
    deadline = board.virtual_ticks + budget
    started = time.monotonic()
    while not predicate():
        assert board.virtual_ticks < deadline, 'timed out waiting for ' + description
        assert time.monotonic() - started < 60, 'host timeout waiting for ' + description
        board.run(1_000_000, pause_at_tick=deadline, device_watches=['usb'])
        assert board.failure is None, board.failure
        board.native.take_frames()


def boot(definition, assets):
    from fujimod.emulator.board import make_board

    board = make_board(definition, assets)
    board.set_execution_policy('exact')
    run = board.run
    def diagnosed_run(*args, **kwargs):
        try:
            return run(*args, **kwargs)
        except Exception:
            state = json.loads(board.native.xpp_usb_state('usb'))['state']
            print('controller failure', {key: state[key] for key in ('running', 'connected', 'pending')},
                  'DCTL', state['registers'].get(str(0xc704)),
                  'cores', [{r: cpu.reg_read({'Arm32': {'R': n}})
                            for r,n in (('r0',0),('r1',1),('lr',14),('pc',15))} for cpu in board.cpus],
                  flush=True)
            raise
    board.run = diagnosed_run
    return board


def scene(entry, facts, options, board, manifest=None):
    from emulator.viewer.xpp.inputs import XppAdcInputs
    from emulator.viewer.xpp.menus import XPPMenuGraph
    from tools.bringup.reference_inputs import _catalog_controls

    selected = _catalog_controls(entry, root=registry.ROOT)
    assert selected is not None, 'the X-T20 firmware has no catalog control documents'
    inputs = XppAdcInputs(board, selected['physical_controls'], selected['control_ids'],
                           facts['cfgdata_location'], list(options['xpp_adc']['samples']),
                           firmware_id=entry['id'], body_id=selected['body']['id'],
                           connections=selected['body']['connections'])
    manifest = manifest or {}
    regions = [(int(region['address'], 16), int(region['address'], 16) + region['size'])
               for region in manifest.get('regions', ())]
    return inputs, XPPMenuGraph(board, facts, labels=labels(entry),
                                words=manifest.get('words'), data=regions)


def mode(board, facts):
    return board.read_memory(facts['ui_mode']['value'], 1, 0)[0]


def f7_byte(board, facts):
    location = facts['cfgdata_location']['value']
    assert location['kind'] == 'pointer', 'the X-T20 configuration base is a pointer cell'
    base = int.from_bytes(board.read_memory(location['address'], 4, 0), 'little')
    return board.read_memory(base + F7_INDEX, 1, 0)[0]


def tap(board, inputs, control, *, ticks=MENU_TICKS):
    inputs.press(control)
    advance_ticks(board, ticks)
    inputs.release()
    advance_ticks(board, ticks)


def boot_to_rec(board, facts):
    wait_instructions(board, lambda: mode(board, facts) == 3, 'REC after the card start',
                      budget=BOOT_INSTRUCTION_BUDGET)
    advance_ticks(board, 48_000_000)


def assign_image_size(board, inputs, menu):
    """Press the unassigned Fn button and choose IMAGE SIZE from its assignment list."""
    inputs.press('fn1_button')
    state = wait_instructions(board, menu.current, 'the Fn assignment menu',
                              budget=ASSIGNMENT_INSTRUCTION_BUDGET)
    inputs.release()
    rows = wait_instructions(
        board, lambda: (menu.current() or {}).get('table', {}).get('rows'),
        'the populated Fn assignment list', budget=ASSIGNMENT_INSTRUCTION_BUDGET)
    target = next(row['index'] for row in rows if row['value'] == FN_ASSIGNMENT_IMAGE_SIZE)
    for _ in range(len(rows)):
        if menu.current()['cursor'] == target:
            break
        cursor = menu.current()['cursor']
        control = 'selector_down_button' if target > cursor else 'selector_up_button'
        tap(board, inputs, control)
        moved = menu.current()['cursor']
        step = 1 if control == 'selector_down_button' else -1
        assert moved == (cursor + step) % len(rows), (cursor, moved)
    assert menu.current()['selected']['value'] == FN_ASSIGNMENT_IMAGE_SIZE
    tap(board, inputs, 'menu_ok_button')
    advance_ticks(board, ACTION_TICKS)
    if menu.current() is not None:
        tap(board, inputs, 'disp_back_button')
        advance_ticks(board, ACTION_TICKS)
    assert menu.current() is None


def select_menu_row(board, inputs, menu, index):
    state = menu.current()
    table = state['table']['address']
    for _ in state['table']['rows']:
        if state['cursor'] == index:
            return state
        control = 'selector_down_button' if index > state['cursor'] else 'selector_up_button'
        previous = state['cursor']
        inputs.press(control)
        try:
            for _ in range(20):
                advance_ticks(board, MENU_TICKS // 10)
                state = menu.current()
                if state is None or state['cursor'] != previous:
                    break
        finally:
            inputs.release()
        advance_ticks(board, MENU_TICKS)
        state = wait_instructions(board, menu.current, 'the menu after cursor movement',
                                  budget=ACTION_INSTRUCTION_BUDGET)
        assert state['table']['address'] == table, (control, hex(table), previous, state)
    assert state['cursor'] == index
    return state


def mod_label(board, symbols, row, *, popup=False):
    for offset in ((8,) if popup else (4, 8)):
        resource = int.from_bytes(board.read_memory(row['record'] + offset, 4, 0), 'little')
        if resource >> 24 == 0xfe:
            pointer = symbols['xpp_menu_labels'] + (resource & 0xffffff) * 32
            return bytes(board.read_memory(pointer, 32, 0)).split(b'\0')[0].decode()
    return None


def enter_row(board, inputs, menu, index):
    parent = select_menu_row(board, inputs, menu, index)['table']['address']
    tap(board, inputs, 'selector_right_button')
    return wait_instructions(
        board, lambda: (state := menu.current()) and state['table']['address'] != parent and state,
        'the native child menu', budget=ACTION_INSTRUCTION_BUDGET)['table']


def enter_mod_settings(board, inputs, menu, symbols):
    tap(board, inputs, 'menu_ok_button')
    wait_instructions(board, menu.current, 'the main menu', budget=ACTION_INSTRUCTION_BUDGET)
    tap(board, inputs, 'selector_left_button')
    state = menu.current()
    setup = next(row['index'] for row in state['table']['rows']
                 if row['child'] == symbols['setup_table'])
    setup_table = enter_row(board, inputs, menu, setup)
    assert setup_table['address'] == symbols['setup_table']
    user_row = next(row for row in setup_table['rows'] if menu.row_label(row) == 'USER SETTING')
    user = enter_row(board, inputs, menu, user_row['index'])
    assert user['address'] == user_row['child']
    captions = [mod_label(board, symbols, row) for row in user['rows']]
    assert 'MOD SETTING' in captions, (user, captions)
    return enter_row(board, inputs, menu, captions.index('MOD SETTING'))


def open_debug_choices(board, inputs, menu, symbols):
    settings = enter_mod_settings(board, inputs, menu, symbols)
    developer = next(row['index'] for row in settings['rows']
                     if mod_label(board, symbols, row) == 'DEVELOPER SETTING')
    page = enter_row(board, inputs, menu, developer)
    debug = next(row['index'] for row in page['rows']
                 if mod_label(board, symbols, row) == 'USB DEBUGGING')
    return settings, page, debug, enter_row(board, inputs, menu, debug)


def close_menu(board, inputs, menu):
    for _ in range(8):
        if menu.current() is None:
            return
        tap(board, inputs, 'disp_back_button')
    assert menu.current() is None


def set_usb_debugging(board, inputs, menu, symbols, value):
    open_debug_choices(board, inputs, menu, symbols)
    select_menu_row(board, inputs, menu, value)
    tap(board, inputs, 'menu_ok_button')
    close_menu(board, inputs, menu)


@pytest.mark.parametrize('modded', [False, True], ids=['stock', 'mod'])
def test_fn_assignment_opens_the_stock_image_size_chooser(modded, request):
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.xpp import card_definition, graph_definition

    entry = registry.load(FIRMWARE)
    document = facts(entry)
    profile = resolve_boot(FIRMWARE)
    settings = dict(storage_profile='profile', camera_settings=SETTINGS)
    manifest = None
    if modded:
        card = request.getfixturevalue('card')
        manifest = request.getfixturevalue('built').manifest
        definition, assets, options = card_definition(
            profile, (card['directory'] / 'ffboot.bin').read_bytes(), **settings)
    else:
        definition, assets, options = graph_definition(profile, **settings)
    with boot(definition, assets) as board:
        inputs, menu = scene(entry, document, options, board, manifest)
        boot_to_rec(board, document)
        assign_image_size(board, inputs, menu)
        tap(board, inputs, 'fn1_button')
        state = wait_instructions(board, menu.current, 'the stock IMAGE SIZE chooser',
                                  budget=ACTION_INSTRUCTION_BUDGET)
        assert state['table']['setting'] == document['menu_setting_names']['value']['UI_SETP_PIXEL']
        assert state['table']['address'] in menu.root_by_address
        assert f7_byte(board, document) == 0
        tap(board, inputs, 'disp_back_button')
        assert menu.current() is None


def test_developer_setting_applies_only_confirmed_usb_choices(built, card):
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.xpp import card_definition

    entry = registry.load(FIRMWARE)
    document = facts(entry)
    definition, assets, options = card_definition(
        resolve_boot(FIRMWARE), (card['directory'] / 'ffboot.bin').read_bytes(),
        storage_profile='profile', camera_settings=SETTINGS)
    symbols = built.symbols
    with boot(definition, assets) as board:
        inputs, menu = scene(entry, document, options, board, built.manifest)
        boot_to_rec(board, document)
        assert f7_byte(board, document) == 0

        settings, page, debug, popup = open_debug_choices(board, inputs, menu, symbols)
        assert page['parent'] == settings['address']
        assert page['rows_per_page'] == settings['rows_per_page']
        assert page['flags_word'] == settings['flags_word']
        assert page['rows_per_page'] > len(page['rows'])
        assert page['rows'][debug]['child'] == popup['address']
        assert [mod_label(board, symbols, row, popup=True) for row in popup['rows']] == ['OFF', 'ON']
        assert menu.current()['cursor'] == 0

        select_menu_row(board, inputs, menu, 1)
        assert f7_byte(board, document) == 0
        tap(board, inputs, 'disp_back_button')
        assert menu.current()['table']['address'] == page['address']
        assert f7_byte(board, document) == 0

        for previous, selected in ((0, 1), (1, 0), (0, 1), (1, 0)):
            assert enter_row(board, inputs, menu, debug)['address'] == popup['address']
            assert menu.current()['cursor'] == previous
            select_menu_row(board, inputs, menu, selected)
            assert f7_byte(board, document) == previous
            tap(board, inputs, 'menu_ok_button')
            assert menu.current()['table']['address'] == page['address']
            assert f7_byte(board, document) == selected

        tap(board, inputs, 'disp_back_button')
        assert menu.current()['table']['address'] == settings['address']


def restore_normal_usb(board, inputs, menu, usb_board, document, symbols, ticks_per_second):
    """After a confirmed ff80 close, restore the setting through the native menu."""
    # Unplug and wait for the stock controller to publish the disconnected state.
    usb_board.set_usb_cable(False)

    def guarded():
        return (struct.unpack('<I', board.read_memory(symbols['xt20_usb_debug_debounced_vbus'], 4, 0))[0] & 1,
                struct.unpack('<H', board.read_memory(symbols['xt20_usb_debug_driver_state'], 2, 0))[0],
                board.read_memory(symbols['xt20_usb_debug_context_state'], 1, 0)[0],
                board.read_memory(symbols['xt20_usb_debug_cable_decision'], 1, 0)[0],
                struct.unpack('<I', board.read_memory(symbols['xt20_usb_debug_context_class'], 4, 0))[0])

    wait_ticks(board, lambda: guarded() == (0, 2, 2, 0, 3), 'the disconnected guards',
               budget=20 * ticks_per_second)
    set_usb_debugging(board, inputs, menu, symbols, 0)
    assert f7_byte(board, document) == 0

    # Reconnect as normal PTP 04cb:02d4.
    usb_board.set_usb_cable(True)
    wait_usb_state(board, lambda: not usb_board.usb_running(),
               'the reconnect core-reset halt', budget=20 * ticks_per_second)
    wait_usb_state(board, lambda: mode(board, document) == 8 and usb_board.usb_running(),
               'normal USB mode and controller', budget=20 * ticks_per_second)
    advance_ticks(board, round(0.05 * ticks_per_second))
    usb_board.usb_bus_reset()
    advance_ticks(board, round(0.05 * ticks_per_second))
    device, _ = _usb_host(usb_board).enumerate()
    assert struct.unpack_from('<HH', device, 8) == (0x04CB, 0x02D4)


def _usb_host(usb_board):
    from tools.emulator.usb_host import UsbHost

    return UsbHost(usb_board, limit=200_000_000)
