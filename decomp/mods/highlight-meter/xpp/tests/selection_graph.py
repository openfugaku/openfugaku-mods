"""Production X-T20 2.11 graph walk for the extra PHOTOMETRY choice.

Assign the native PHOTOMETRY function to AE-L, walk the native Fn and REC lists,
cancel and commit HIGHLIGHT, and reboot once with the committed SETTINGS.JSN.
"""
import hashlib
import json
import struct
from pathlib import Path

import pytest

pytest.importorskip('fujimod._native')
from tools import firmware_registry as registry
from decomp.mods.lib.menu.xpp.tests.xt20_camera import (AE_L, BANKS, FUNC_SET, Camera, FIRMWARE, available,
                                                            boot_seeded)
from decomp.mods.lib.menu.xpp.tests.xt20_menu import (BUTTON_LIST, FN_LIST, FUNC_SET_TABLE, NODE,
                                                                   SETUP_LIST, SETUP_TAB, cursor, leave_menu,
                                                                   step, stored_func, tap as stock_tap)
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR
from tools import verify_sd_boot_v1_xpp_emulator as verify
from tools.sd_boot import xpp_mods
from tools import stock_facts

pytestmark = pytest.mark.skipif(available() is not None,
                                reason='needs xt20-211 and Arm GNU 13.2.Rel1')
pytestmark = [pytestmark, pytest.mark.timeout(2400, method='thread')]

MOD = Path(__file__).resolve().parents[2]
REC_TAB, SHOOTING_TABLE = 2, 0xea3b38
REC_PHOTOMETRY_ROW, PHOTOMETRY_TABLE = 4, 0xe7e7cc
PHOTOMETRY_FN_TABLE, PHOTOMETRY_Q_TABLE = 0xeada10, 0xe82878
PHOTOMETRY_FN_ROW, PHOTOMETRY_FN_ROW_KEY = 15, 0x0d  # SETUP_FUNC_SET_TBL row key -> stored value 0x0a
PHOTOMETRY_FN_ASSIGNMENT = 0x0a          # native FUNC6_SET value; fn_open_chooser maps it to table key 6
PHOTOMETRY_Q_ROW, PHOTOMETRY_Q_KEY = 17, 0x1a  # Q conversion row -> stored 0x29 -> item key 0x16
PHOTOMETRY_Q_STORED, PHOTOMETRY_Q_ITEM = 0x29, 0x16
QUICK_GRID, QUICK_LIST = 0xe84484, 0xebb660
PHOTOMETRY_BANK = 0x114c4cc              # bank0 + 0x160, parent-verified X-T20 getter/setter byte
FUNC_ROWS, STOCK_PHOTOMETRY, EXTRA_KEY = 35, [0, 1, 2, 3], 5
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
STOCK_CHOICE_NAME = 'highlight'


def tap(camera, key):
    """Retry dropped directional taps until the native cursor or table changes."""
    if key not in ('UP', 'DOWN'):
        return stock_tap(camera, key)
    node, current = camera.word(NODE), cursor(camera)
    changed = lambda: camera.word(NODE) != node or cursor(camera) != current
    for _ in range(8):
        if changed():
            return
        camera.press(key, hold=8_000_000, after=300_000_000, until=changed)
    assert changed(), (key, node, current)


def table_rows(camera, table, capacity=16):
    rows = camera.word(table + 0x10)
    result = []
    for index in range(capacity):
        key = camera.word(rows + 8 * index)
        if key == 0x7ffffffe:
            return result
        result.append(key)
    raise AssertionError(f'no stock row terminator in table {table:#x}')


def select_native_photometry_for_ae_l(camera):
    """Choose the native Fn assignment row, then prove its stored byte by opening it."""
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, SETUP_TAB)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    go_to(camera, SETUP_LIST, 3)            # BUTTON/DIAL SETTING
    step(camera, 'RIGHT')
    assert camera.word(NODE) == BUTTON_LIST
    go_to(camera, BUTTON_LIST, 1)           # Fn/AE-L/AF-L BUTTON SETTING
    step(camera, 'RIGHT')
    assert camera.word(NODE) == FN_LIST
    go_to(camera, FN_LIST, AE_L)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == FUNC_SET_TABLE
    assert camera.word(NODE + 0x10) == FUNC_ROWS
    assert table_rows(camera, FUNC_SET_TABLE, FUNC_ROWS + 1)[PHOTOMETRY_FN_ROW] == PHOTOMETRY_FN_ROW_KEY
    go_to(camera, FUNC_SET_TABLE, PHOTOMETRY_FN_ROW)
    camera.run(300_000_000)                 # let the native row label reach the LCD
    camera.save(camera.root / 'fn-assignment-photometry-row.png')
    tap(camera, 'EXE_M')
    leave_menu(camera)
    camera.run(300_000_000)                 # the mirror follows when SET-UP closes
    assert stored_func(camera, AE_L) == [PHOTOMETRY_FN_ASSIGNMENT] * 3
    assert PHOTOMETRY_FN_ASSIGNMENT != camera.word(PHOTOMETRY_FN_TABLE + 0x18)  # assignment != table ID 6
    camera.press('AE_L')
    assert camera.word(NODE) == PHOTOMETRY_FN_TABLE


def open_fn_photometry(camera):
    camera.press('AE_L')
    assert camera.word(NODE) == PHOTOMETRY_FN_TABLE
    rows = table_rows(camera, PHOTOMETRY_FN_TABLE)
    assert rows == STOCK_PHOTOMETRY + [EXTRA_KEY], rows
    assert camera.word(NODE + 0x10) == 5
    return rows


def open_rec_photometry(camera, extra_keys=(EXTRA_KEY,)):
    step(camera, 'EXE_M')
    for _ in range(6):
        if camera.word(NODE) == TAB_BAR:
            break
        step(camera, 'LEFT')
    assert camera.word(NODE) == TAB_BAR
    go_to(camera, TAB_BAR, REC_TAB)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SHOOTING_TABLE
    go_to(camera, SHOOTING_TABLE, REC_PHOTOMETRY_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == PHOTOMETRY_TABLE
    rows = table_rows(camera, PHOTOMETRY_TABLE)
    assert rows == STOCK_PHOTOMETRY + list(extra_keys), rows
    assert camera.word(NODE + 0x10) == 4 + len(extra_keys)
    return rows


def card_file(camera, path):
    from fujimod._native.emulator import NativeError
    try:
        return bytes(camera.board.native.card_read('sd', path))
    except NativeError:
        return None


def stock_choice_values(document):
    section = json.loads(document)['stock_choices']
    return {item['setting']: item.get('value', '')
            for item in section.get('current', {}).get('values', [])}


def find_local_symbol(elf_path, name):
    from elftools.elf.elffile import ELFFile
    with elf_path.open('rb') as stream:
        symbols = ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
        found = [symbol['st_value'] for symbol in symbols if symbol.name == name]
    assert len(found) == 1, (name, found)
    return found[0]


def carrier(camera):
    return camera.board.read_physical(PHOTOMETRY_BANK, 1)[0]


def q_tile_pixels(camera, box=(45, 68, 135, 126)):
    """Raw BGRA pixels from the value glyph in Q slot 1 at a fixed screen location."""
    _, width, height, frame = camera.frame
    left, top, right, bottom = box
    assert 0 <= left < right <= width and 0 <= top < bottom <= height
    rows = [frame[(y * width + left) * 4:(y * width + right) * 4]
            for y in range(top, bottom)]
    return b''.join(rows)


def q_icon_draw_points(elf_path):
    """Locate fallback draw points so native Q can reject carrier remapping."""
    from elftools.elf.elffile import ELFFile
    with elf_path.open('rb') as stream:
        elf = ELFFile(stream)
        symbols = elf.get_section_by_name('.symtab').iter_symbols()
        symbol = next(symbol for symbol in symbols if symbol.name == 'draw_stock_icon')
        section = elf.get_section(symbol['st_shndx'])
        offset = symbol['st_value'] - section['sh_addr']
        code = section.data()[offset:offset + symbol['st_size']]
    assert symbol['st_size'] == 36, symbol['st_size']
    # Current pinned ARM build: BLX after the temporary +4 replacement, then
    # STR original,+4 and POP. Points stop before BLX and before POP.
    assert struct.unpack_from('<I', code, 0x18)[0] == 0xe12fff33, code.hex()
    assert struct.unpack_from('<I', code, 0x20)[0] == 0xe8bd8070, code.hex()
    return symbol['st_value'] + 0x18, symbol['st_value'] + 0x20


def trace_q_icon_resource(camera, draw_pc, restored_pc, original, replacement,
                          instructions=300_000_000):
    """Record fallback resource remaps; direct native Q readers need none."""
    board = camera.board
    cores = len(board.native.instructions)
    points = [draw_pc, restored_pc]
    for core in range(cores):
        board.native.instruction_points(core, points)
    start, target = board.instructions, board.instructions + instructions
    pending, pairs = {}, []
    try:
        while board.instructions < target:
            board.run(min(1_000_000, target - board.instructions))
            assert board.failure is None, board.failure
            for output, sequence, width, height, rgba in board.native.take_frames():
                if output == 0:
                    camera.frame = (sequence, width, height, bytes(rgba))
            while (event := board.native.instruction_event()) is not None:
                core, pc = event
                if pc in points:
                    cpu = board.cpus[core]
                    obj = cpu.reg_read({'Arm32': {'R': 4}})
                    word = int.from_bytes(board.read_memory(obj + 4, 4, core), 'little')
                    key = core, obj
                    if pc == draw_pc:
                        pending.setdefault(key, []).append(word)
                        pairs.append({'core': core, 'object': hex(obj),
                                      'at_stock_blx': hex(word), 'after_restore': None})
                    else:
                        prior = pending.get(key, [])
                        before = prior.pop() if prior else None
                        match = next((pair for pair in reversed(pairs)
                                      if pair['core'] == core and pair['object'] == hex(obj)
                                      and pair['after_restore'] is None), None)
                        if match is not None:
                            match['after_restore'] = hex(word)
                            match['stock_resource_before_restore'] = hex(before) if before is not None else None
                board.native.instruction_resume(core, pc)
                if board.instructions >= target:
                    target += 1
    finally:
        for core in range(cores):
            board.native.instruction_points(core, [])
    return {'instructions_start': start, 'instructions_end': board.instructions,
            'draw_pc': hex(draw_pc), 'restored_pc': hex(restored_pc),
            'expected_stock_resource': hex(original), 'expected_temporary_resource': hex(replacement),
            'pairs': pairs, 'pending_calls': sum(map(len, pending.values()))}


def selected(camera):
    return camera.word(camera.symbols['highlight_enabled'])


def go_to(camera, table, row):
    """Follow the native table cursor; retry single 8M taps before moving on."""
    seen = [cursor(camera)]
    for _ in range(40):
        if camera.word(NODE) == table and cursor(camera) == row:
            return
        node = camera.word(NODE)
        current = cursor(camera)
        key = 'UP' if current > row else 'DOWN'
        changed = lambda: camera.word(NODE) != node or cursor(camera) != current
        camera.press(key, hold=8_000_000, after=300_000_000, until=changed)
        seen.append(cursor(camera))
    assert camera.word(NODE) == table and cursor(camera) == row, seen


def move_to_row(camera, row):
    """Move within the short policy/quality lists and assert the resulting cursor.

    Long Fn/Q assignment lists use go_to's shorter, directional presses: an
    11M hold can repeat there and skip the requested native row.
    """
    rows = camera.word(NODE + 0x10)
    assert 0 <= row < rows
    for _ in range(2 * rows):
        current = cursor(camera)
        if current == row:
            return
        camera.press('DOWN', hold=11_000_000, after=100_000_000,
                     until=lambda: cursor(camera) != current)
    assert cursor(camera) == row, (cursor(camera), row, rows)


def assert_clean_status(camera):
    symbols = camera.symbols
    assert camera.word(symbols['highlight_xpp_status']) == 0
    assert camera.word(symbols['highlight_xpp_policy_status']) == 0
    assert camera.word(symbols['xpp_menu_stock_status']) == 0
    assert camera.word(symbols['x70_mod_settings_status']) == 0
    assert camera.word(symbols['xpp_menu_stock_counts'] + 5 * 4) == 0  # no odd key to stock


def verify_selected_policy_request(camera, expected_mode=0x100):
    """Let native jobs run after commit and require a fresh tagged Highlight report."""
    symbols = camera.symbols
    before = camera.word(symbols['FM_metering_xpp_report_replacements'])
    camera.focus_manual()
    camera.run(50_000_000)
    camera.board.native.xpp_gpio_input('gpio', 0, 0, False)  # native S1 half press
    try:
        for _ in range(8):
            camera.run(50_000_000)
            if camera.word(symbols['FM_metering_xpp_report_replacements']) > before:
                break
    finally:
        camera.board.native.xpp_gpio_input('gpio', 0, 0, True)
        camera.run(100_000_000)  # let native S1 release finish before opening another menu
    assert camera.word(symbols['FM_metering_xpp_report_replacements']) > before
    assert camera.word(symbols['FM_metering_xpp_report_mode']) == expected_mode
    assert camera.word(symbols['FM_metering_xpp_tag_losses']) == 0


def open_quick_photometry_assignment(camera):
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, SETUP_TAB)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    go_to(camera, SETUP_LIST, 3)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == BUTTON_LIST
    go_to(camera, BUTTON_LIST, 0)         # EDIT/SAVE QUICK MENU
    step(camera, 'RIGHT')
    assert camera.word(NODE) == QUICK_GRID and cursor(camera) == 0
    tap(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_LIST and camera.word(NODE + 0x10) == 29
    rows = table_rows(camera, QUICK_LIST, 30)
    assert rows[PHOTOMETRY_Q_ROW] == PHOTOMETRY_Q_KEY
    return QUICK_LIST


def make_camera(tmp_path, card_files=None, mods=None, *, private=False):
    build = xpp_mods.request_build(FIRMWARE, mods or [MOD], tmp_path / 'build')
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(FIRMWARE, build, tmp_path / 'card')
    ffboot = (tmp_path / 'card/ffboot.bin').read_bytes()
    board, options, _ = verify.ready_board(FIRMWARE, ffboot, 600_000_000,
                                           card_files=card_files, private=private)
    if card_files is not None:
        board.run(600_000_000)               # X70_INIT_LATE restores the SD value
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_bytes())['facts']
    camera = Camera(board, facts, options['xpp_adc']['samples'])
    camera.root = tmp_path
    camera.symbols = {key: int(value, 16) for key, value in manifest['symbols'].items()}
    camera.symbols['highlight_enabled'] = find_local_symbol(build / 'mods.elf', 'highlight_enabled')
    camera.focus_manual()
    return camera, manifest, ffboot


def reload_camera(tmp_path, manifest, ffboot, document):
    board, options = boot_seeded(ffboot, {SETTINGS: document})
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_bytes())['facts']
    camera = Camera(board, facts, options['xpp_adc']['samples'])
    camera.root = tmp_path
    camera.symbols = {key: int(value, 16) for key, value in manifest['symbols'].items()}
    camera.symbols['highlight_enabled'] = find_local_symbol(tmp_path / 'build/mods.elf', 'highlight_enabled')
    camera.focus_manual()
    camera.run(600_000_000)                  # X70_INIT_LATE restores the SD value
    return camera


def test_native_photometry_fn_rec_commit_cancel_and_sd_reload(tmp_path):
    if reason := available():
        pytest.skip(reason)
    camera, manifest, ffboot = make_camera(tmp_path)
    rebooted = None
    try:
        print(f'production build symbols: {len(manifest["symbols"])}; strict X-T20 REC boot reached')
        camera.run(400_000_000)
        assert_clean_status(camera)
        # Start at the native shooting menu so the stock REC integration is the first gate.
        rows = open_rec_photometry(camera)
        assert rows == [0, 1, 2, 3, 5] and cursor(camera) == 0
        assert carrier(camera) == 0 and selected(camera) == 0
        for row in range(1, 4):
            tap(camera, 'DOWN')
            assert cursor(camera) == row and carrier(camera) == row and selected(camera) == 0
        tap(camera, 'DOWN')
        assert cursor(camera) == 4 and carrier(camera) == 0 and selected(camera) == 1
        camera.run(300_000_000)                 # allow the native LCD cursor to catch up
        camera.save(camera.root / 'rec-highlight-preview.png')
        tap(camera, 'DISP_B')
        assert camera.word(NODE) == SHOOTING_TABLE  # DISP/BACK cancels the value popup to its parent
        assert carrier(camera) == 0 and selected(camera) == 0
        leave_menu(camera)
        rows = open_rec_photometry(camera)
        assert rows == [0, 1, 2, 3, 5] and cursor(camera) == 0
        assert carrier(camera) == 0 and selected(camera) == 0
        leave_menu(camera)

        # Commit through the native REC option list. The carrier remains stock MULTI (0).
        open_rec_photometry(camera)
        move_to_row(camera, 4)
        assert carrier(camera) == 0 and selected(camera) == 1
        camera.save(camera.root / 'rec-highlight-commit.png')
        tap(camera, 'EXE_M')
        camera.run(300_000_000)
        leave_menu(camera)
        assert carrier(camera) == 0 and selected(camera) == 1
        assert_clean_status(camera)
        verify_selected_policy_request(camera)
        assert_clean_status(camera)
        document = None
        for _ in range(40):
            camera.run(50_000_000)
            document = card_file(camera, SETTINGS)
            if document and stock_choice_values(document).get('photometry') == STOCK_CHOICE_NAME:
                break
        assert document is not None, 'no FUJIMOD/SETTINGS.JSN after native commit'
        assert stock_choice_values(document) == {'photometry': STOCK_CHOICE_NAME}
        (camera.root / 'saved-settings.json').write_bytes(document)

        # REC reopens on HIGHLIGHT while the four native values remain present.
        rows = open_rec_photometry(camera)
        assert rows == [0, 1, 2, 3, 5] and cursor(camera) == 4
        assert carrier(camera) == 0 and selected(camera) == 1
        camera.save(camera.root / 'rec-highlight-open.png')
        for row in (3, 2, 1, 0):
            tap(camera, 'UP')
            assert cursor(camera) == row and carrier(camera) == row and selected(camera) == 0
        tap(camera, 'DISP_B')
        assert camera.word(NODE) == SHOOTING_TABLE
        assert carrier(camera) == 0 and selected(camera) == 1
        leave_menu(camera)
        rows = open_rec_photometry(camera)
        assert rows == [0, 1, 2, 3, 5] and cursor(camera) == 4
        assert carrier(camera) == 0 and selected(camera) == 1
        leave_menu(camera)
        print('native REC list: keys=[0,1,2,3,5]; stock previews used bank values0..3; '
              'cancel restored HIGHLIGHT/carrier0; commit saved')

        # Prove the native Fn assignment by selecting the visible Photometry row.
        select_native_photometry_for_ae_l(camera)
        assert stored_func(camera, AE_L) == [PHOTOMETRY_FN_ASSIGNMENT] * 3
        assert camera.word(NODE) == PHOTOMETRY_FN_TABLE
        rows = table_rows(camera, PHOTOMETRY_FN_TABLE)
        assert rows == [0, 1, 2, 3, 5] and cursor(camera) == 4
        assert carrier(camera) == 0 and selected(camera) == 1
        camera.save(camera.root / 'fn-highlight-open.png')
        for row in (3, 2, 1, 0):
            tap(camera, 'UP')
            assert cursor(camera) == row and carrier(camera) == row and selected(camera) == 0
        tap(camera, 'DISP_B')
        assert carrier(camera) == 0 and selected(camera) == 1
        rows = open_fn_photometry(camera)
        assert rows == [0, 1, 2, 3, 5] and cursor(camera) == 4
        assert carrier(camera) == 0 and selected(camera) == 1
        leave_menu(camera)
        print('Fn native assignment: picker row key0x0d stores FUNC6_SET0x0a; headerID6 opens')

        # The stock Q assignment uses its native picker. Observe the actual Q-screen tile.
        open_quick_photometry_assignment(camera)
        go_to(camera, QUICK_LIST, PHOTOMETRY_Q_ROW)
        tap(camera, 'EXE_M')
        assert camera.word(NODE) == QUICK_GRID
        assert camera.word(camera.symbols['xpp_menu_assign_last']) == (0x161 << 16) | PHOTOMETRY_Q_KEY
        leave_menu(camera)
        camera.press('K_Q', hold=9_000_000)
        assert camera.word(NODE + 4) == 2 and cursor(camera) == 0
        camera.run(300_000_000)
        camera.save(camera.root / 'q-highlight-tile.png')
        q_records = camera.symbols['xpp_stock_photometry_q_records']
        print(f'Q HIGHLIGHT tile word: {camera.word(q_records + 4 * 48 + 4 * 4):#x}; '
              f'carrier={carrier(camera)} selected={selected(camera)}')
        print(f'Q screen opened with slot 1 selected; Q header {PHOTOMETRY_Q_TABLE:#x}')
        tap(camera, 'EXE_M')
        leave_menu(camera)

        # Close the first board before the SD-restore boot so only one heavy graph is active.
        camera.board.close()
        camera = reload_camera(tmp_path, manifest, ffboot, document)
        rebooted = camera
        assert 'x70_stock_choices_restored' in camera.symbols
        assert camera.word(camera.symbols['x70_stock_choices_restored']) == 1
        rows = open_rec_photometry(camera)
        assert rows == [0, 1, 2, 3, 5] and cursor(camera) == 4
        assert carrier(camera) == 0 and selected(camera) == 1
        camera.save(camera.root / 'rec-highlight-after-reload.png')
        print('SD reload restored photometry=highlight; native REC cursor reopened on key 5')
        leave_menu(camera)
    finally:
        if rebooted is not None:
            rebooted.board.close()
        elif camera.board is not None:
            camera.board.close()


def test_native_q_photometry_selector_tile_dial_and_sd_reload(tmp_path):
    if reason := available():
        pytest.skip(reason)
    document = json.dumps({'stock_choices': {'current': {'values': [
        {'setting': 'photometry', 'value': STOCK_CHOICE_NAME}]}}}).encode()
    camera, manifest, ffboot = make_camera(tmp_path, {SETTINGS: document})
    rebooted = None
    try:
        camera.run(400_000_000)  # let the seeded menu/input state settle before opening Q setup
        assert camera.word(camera.symbols['x70_stock_choices_restored']) == 1
        assert carrier(camera) == 0 and selected(camera) == 1
        open_quick_photometry_assignment(camera)
        go_to(camera, QUICK_LIST, PHOTOMETRY_Q_ROW)
        camera.save(camera.root / 'q-assignment-photometry-row.png')
        tap(camera, 'EXE_M')
        assert camera.word(camera.symbols['xpp_menu_assign_last']) == (0x161 << 16) | PHOTOMETRY_Q_KEY
        leave_menu(camera)

        camera.board.write_physical(camera.symbols['xpp_menu_stock_callers'], bytes(16 * 4))
        camera.board.write_physical(camera.symbols['xpp_menu_stock_callers_answered'], bytes(4))
        camera.press('K_Q', hold=9_000_000)
        assert camera.word(NODE + 4) == 2 and cursor(camera) == 0
        q_records = camera.symbols['xpp_stock_photometry_q_records']
        highlight_tile = camera.word(q_records + 4 * 48 + 4 * 4)
        multi_tile = camera.word(q_records + 4 * 4)
        draw_pc, restored_pc = q_icon_draw_points(tmp_path / 'build/mods.elf')
        resource_witness = trace_q_icon_resource(camera, draw_pc, restored_pc,
                                                 multi_tile, highlight_tile)
        camera.save(camera.root / 'q-highlight-tile.png')
        assert (carrier(camera), selected(camera)) == (0, 1)
        before_pixels = q_tile_pixels(camera)
        caller_address = camera.symbols.get('xpp_menu_stock_callers')
        answered_address = camera.symbols.get('xpp_menu_stock_callers_answered')
        callers = ([camera.word(caller_address + 4 * i) for i in range(16)]
                   if caller_address is not None else [])
        answered = camera.word(answered_address) if answered_address is not None else None
        trace_path = camera.root / 'q-highlight-stock-reader-trace.json'
        trace_path.write_text(json.dumps({
            'screen_node': hex(camera.word(NODE)),
            'screen_id': camera.word(NODE + 4),
            'photometry_carrier': carrier(camera),
            'highlight_selected': selected(camera),
            'q_tile_record': hex(highlight_tile),
            'multi_tile_record': hex(multi_tile),
            'xpp_menu_stock_callers': [hex(pc) for pc in callers],
            'xpp_menu_stock_callers_answered': hex(answered) if answered is not None else None,
            'tile_pixel_box': [45, 68, 135, 126],
            'highlight_pixels_sha256': hashlib.sha256(before_pixels).hexdigest(),
            'draw_resource_witness': resource_witness,
        }, indent=2) + '\n')
        (camera.root / 'q-highlight-tile-pixels.bgra').write_bytes(before_pixels)
        (camera.root / 'q-highlight-resource-witness.json').write_text(
            json.dumps(resource_witness, indent=2) + '\n')
        target_symbols = xpp_mods.load_target(FIRMWARE)['symbols']
        expected_readers = {int(target_symbols[name], 16) for name in (
            'menu_row_info_shown_return', 'ui_list_value_return', 'ui_item_value_return')}
        assert answered is not None
        answered_readers = {pc for index, pc in enumerate(callers) if answered & (1 << index)}
        assert answered_readers == expected_readers, (callers, answered, expected_readers)
        assert answered == sum(1 << index for index, pc in enumerate(callers)
                               if pc in expected_readers), (callers, answered)
        for index, pc in enumerate(callers):
            if pc == 0x138d190:
                assert not answered & (1 << index), (callers, answered)
        # Native item-value readers select the actual HIGHLIGHT row. The old
        # carrier-tile borrowing path must not run for this Q resource.
        assert resource_witness['pairs'] == [], resource_witness
        assert resource_witness['pending_calls'] == 0, resource_witness
        assert highlight_tile != multi_tile, (hex(highlight_tile), hex(multi_tile))
        before = carrier(camera), selected(camera)
        camera.board.native.encoder_cycles('controls-encoder-front', 1)
        camera.run(200_000_000)
        camera.save(camera.root / 'q-highlight-dial-next.png')
        after = carrier(camera), selected(camera)
        after_pixels = q_tile_pixels(camera)
        (camera.root / 'q-multi-tile-pixels.bgra').write_bytes(after_pixels)
        assert after != before and after[1] == 0, (before, after)
        camera.board.native.encoder_cycles('controls-encoder-front', -1)
        camera.run(200_000_000)
        restored_pixels = q_tile_pixels(camera)
        (camera.root / 'q-highlight-dial-back-pixels.bgra').write_bytes(restored_pixels)
        assert (carrier(camera), selected(camera)) == before
        print(f'Q row{PHOTOMETRY_Q_ROW}/key{PHOTOMETRY_Q_KEY:#x} -> '
              f'stored{PHOTOMETRY_Q_STORED:#x} -> item{PHOTOMETRY_Q_ITEM:#x}; '
              f'tile={highlight_tile:#x}; front dial {before}->{after}->{before}')

        # The Q screen stays on its own RAM table; its front dial edits this slot directly.
        assert table_rows(camera, PHOTOMETRY_Q_TABLE) == [0, 1, 2, 3, 5]
        assert carrier(camera) == 0 and selected(camera) == 1
        assert_clean_status(camera)
        camera.board.close()

        rebooted = reload_camera(tmp_path, manifest, ffboot, document)
        assert rebooted.word(rebooted.symbols['x70_stock_choices_restored']) == 1
        assert carrier(rebooted) == 0 and selected(rebooted) == 1
        rows = open_rec_photometry(rebooted)
        assert rows == [0, 1, 2, 3, 5] and cursor(rebooted) == 4
        rebooted.save(rebooted.root / 'rec-highlight-after-q-reload.png')
        print('Q selector loaded the native photometry table rows; SD reload restored HIGHLIGHT')
        leave_menu(rebooted)
        pixel_evidence = {
            'tile_pixel_box': [45, 68, 135, 126],
            'highlight_sha256': hashlib.sha256(before_pixels).hexdigest(),
            'multi_sha256': hashlib.sha256(after_pixels).hexdigest(),
            'highlight_restored_sha256': hashlib.sha256(restored_pixels).hexdigest(),
            'highlight_multi_changed_bytes': sum(a != b for a, b in zip(before_pixels, after_pixels)),
        }
        (camera.root / 'q-highlight-pixel-evidence.json').write_text(json.dumps(pixel_evidence, indent=2) + '\n')
        assert pixel_evidence['highlight_sha256'] != pixel_evidence['multi_sha256'], pixel_evidence
        assert pixel_evidence['highlight_sha256'] == pixel_evidence['highlight_restored_sha256'], pixel_evidence
    finally:
        if rebooted is not None:
            rebooted.board.close()
        elif camera.board is not None:
            camera.board.close()
