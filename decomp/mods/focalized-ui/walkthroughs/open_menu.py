"""Exercise queued explicit menu routes through the guest API."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs, needs_linked
from tools.walkthroughs.menu_style import ITEM, assert_owner, choose
from tools.walkthroughs.target import built_symbols_or_none
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive


STOCK, FUJIMOD = 0, 5
ROUTES = (
    ('shooting', 'SHOOTING MENU > COLOR CHROME > COLOR CHROME FX BLUE',
     'ui_shooting_menu_node', 'Focalized_openMenuProbeShootingKeysAddress', 2,
     'color_chrome_blue_item'),
    ('setup', 'SET-UP > MENU STYLE', 'ui_setup_menu_node',
     'Focalized_openMenuProbeSetupKeysAddress', 1, 'menu_style_item'),
)


def _assert_shooting_pixels(camera, guide):
    """Check the published labels and the ink for every visible letter."""
    from PIL import Image
    from tools.focalized_ui.drawn_text import drawn_text_boxes

    boxes = dict(drawn_text_boxes(camera.board, camera.symbols))
    step = guide.report['steps'][-1]
    image = Image.open(guide.output / step['screenshot']).convert('RGB')
    for text in ('SHOOTING MENU', 'COLOR CHROME FX BLUE'):
        assert text in boxes, tuple(boxes)
        left, top, right, bottom = boxes[text]
        columns = [any(min(image.getpixel((x, y))) > 125 for y in range(top, bottom))
                   for x in range(left, right)]
        letter_runs = sum(on and (i == 0 or not columns[i - 1]) for i, on in enumerate(columns))
        assert letter_runs >= len(text.replace(' ', '')), (text, letter_runs)


def _route(style, route):
    name, title, root_name, keys_name, depth, item_name = route
    if style == FUJIMOD and name == 'shooting':
        title = 'SHOOTING MENU > IMAGE PROCESSING > COLOR CHROME FX BLUE'

    @needs(ITEM)
    @walkthrough(f'Focalized_openMenu {title} in {"STOCK" if style == STOCK else "FUJIMOD"}',
                 role='test')
    def open_route(camera, guide):
        choose(camera, guide, style)
        camera.return_to_shooting()
        root = camera.symbols[root_name]
        item = camera.inventory.items[camera.symbols[item_name]]
        keys = [item['key']]
        ancestor = item
        for _ in range(depth - 1):
            ancestor = camera.inventory.items[ancestor['parent_item']]
            keys.insert(0, ancestor['key'])
        assert ancestor['parent'] == root and not ancestor['parent_item'], (name, ancestor)
        from emulator.testbed.guest_calls import guest_call

        keys_address = guest_call(camera.board, camera.symbols[keys_name])
        camera.board.write_memory(keys_address,
                                  struct.pack('<' + 'H' * len(keys), *keys))
        status = camera.symbols['Focalized_openMenuStatus']

        with guide.step(f'Open {title} using the queued guest route'):
            assert guest_call(camera.board, camera.symbols['Focalized_openMenuProbe'],
                              root, keys_address, len(keys)) == 0
            camera.wait_until(lambda: camera.word(status) != 1,
                              f'{title} route completion', seconds=15)
            assert camera.word(status) == 0, (title, camera.word(status))
            phase = 2 if style == FUJIMOD else 0
            try:
                camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == phase,
                                  'Focalized UI session phase', seconds=15)
            except TimeoutError as error:
                diagnostic = {name: camera.word(name) for name in (
                    'Focalized_sessionPhase', 'session_error', 'Focalized_openMenuStatus',
                    'Focalized_sessionAppChoice') if name in camera.symbols}
                try:
                    from .hero import _session_counter_snapshot
                    diagnostic['runtime_counters'] = _session_counter_snapshot(camera)
                except Exception as counter_error:
                    diagnostic['runtime_counters_error'] = str(counter_error)
                try:
                    from elftools.elf.elffile import ELFFile
                    with (camera.inventory.build / 'mods.elf').open('rb') as stream:
                        symbols = ELFFile(stream).get_section_by_name('.symtab')
                        entry = next(symbol for symbol in symbols.iter_symbols()
                                     if symbol.name == 'entry' and symbol['st_size'] == 0x24
                                     and symbols.elffile.get_section(
                                         symbol['st_shndx']).name == '.bss')
                    raw_entry = camera.board.read_memory(entry['st_value'], 0x24, 0)
                    diagnostic['session_lifecycle_entry'] = list(struct.unpack('<9I', raw_entry))
                except Exception as entry_error:
                    diagnostic['session_lifecycle_entry_error'] = str(entry_error)
                if 'Focalized_stockRun' in camera.symbols:
                    diagnostic['Focalized_stockRun'] = camera.word('Focalized_stockRun')
                for symbol in ('Focalized_sessionStockFocus', 'Focalized_stockMenuDepth',
                               'FM_FocalHost_failed', 'FM_GLDisplay_state', 'FM_GLDisplay_hidden',
                               'overlay_current_event_id',
                               'overlay_current_event_reset_alias'):
                    if symbol in camera.symbols:
                        try:
                            diagnostic[symbol] = guest_call(camera.board,
                                                            camera.symbols[symbol])
                        except Exception as symbol_error:
                            diagnostic[symbol + '_error'] = str(symbol_error)
                try:
                    diagnostic['menu'] = camera.menu()
                except Exception as menu_error:
                    diagnostic['menu_error'] = str(menu_error)
                try:
                    diagnostic['render_probe'] = camera.render_probe()
                except Exception as probe_error:
                    diagnostic['render_probe_error'] = str(probe_error)
                guide.report['open_menu_timeout'] = diagnostic
                raise AssertionError(f'{title} session phase timeout: {diagnostic}') from error
            assert camera.menu_is_open()
            assert_owner(camera, style)
            menu = camera.menu()
            parent = item['parent_item'] or item['parent']
            parent_pointer = camera._nodes()[parent] if item['parent_item'] else parent
            displayed_pointer = root if name == 'shooting' and style == FUJIMOD else parent_pointer
            assert menu['pointer'] == displayed_pointer, (name, menu['pointer'], displayed_pointer)
            selected = menu['selected_item']
            assert selected['value'] == keys[-1], (name, selected)
            identity = (('item', item['address'], keys[-1]) if selected.get('menu_item')
                        else (('node', parent_pointer), keys[-1]))
            assert selected['identity'] == identity, (name, selected)

        if style == FUJIMOD:
            step = guide.report['steps'][-1]
            scanout = guide.report['captures'][step['capture_index']]['output_metadata']['scanout']
            assert not scanout.get('rectangles'), scanout['rectangles']
            if name == 'shooting':
                _assert_shooting_pixels(camera, guide)

    open_route.walkthrough_factory = True
    return open_route


@needs_linked('x70_menu_style_focalized_only')
@walkthrough('Native menu opens leave the cursor inactive', role='test', feature='focalized_ui')
def native_cursor_open_refused(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    from .hero import _wait_focalized_ui_page

    # Call the original entry address so this exercises the installed patch.
    entry = next(row for row in camera.inventory.manifest['overrides']
                 if row['name'] == 'menu_cursor_dispatch_and_refresh')
    refresh = int(entry['stock'], 16)
    dispatcher = camera.symbols['ui_dispatch_menu_cursor_and_save_event']
    cursor = camera.catalog.cursor_address(camera.symbols)
    root = camera.word(camera.address('shooting'))
    with _require_stock_cursor_inactive(camera):
        for address in (dispatcher, refresh):
            before = camera.word(cursor)
            assert guest_call(camera.board, address, 1, root, 0, 0) == 0
            assert camera.word(cursor) == before
            assert not camera.menu_is_open()
        _press_camera_contact(camera, 'menu')
        _wait_focalized_ui_page(camera, 'FocalUI Shooting menu', lambda p: p.depth == 1)
        _press_camera_contact(camera, 'back')
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                          and not camera.menu_is_open(),
                          'Back returns to live view', seconds=6, track_frames=False)
        with guide.step('Back returns from FocalUI to live view'):
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']


@needs_linked('x70_menu_style_focalized_only', 'Focalized_openMenuProbe',
              'Focalized_openMenuProbeSetupKeysAddress')
@walkthrough('Queued links switch FocalUI between Set-Up and Shooting', role='test')
def cursor_free_routes(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    from .hero import _wait_focalized_ui_page

    with _require_stock_cursor_inactive(camera):
        _press_camera_contact(camera, 'menu')
        _wait_focalized_ui_page(camera, 'FocalUI is open', lambda page: page.depth == 1)
        keys = guest_call(camera.board, camera.symbols['Focalized_openMenuProbeSetupKeysAddress'])
        for root, key, mode in (('setup', 0x7a, 'setup'), ('shooting', 0x55, 'record')):
            camera.board.write_memory(keys, struct.pack('<H', key))
            assert guest_call(camera.board, camera.symbols['Focalized_openMenuProbe'],
                              camera.address(root), keys, 1) == 0
            camera.wait_until(lambda: camera.word('Focalized_openMenuStatus') != 1,
                              'FocalUI finishes the queued link', seconds=8, track_frames=False)
            assert camera.word('Focalized_openMenuStatus') == 0
            camera.wait_until(lambda: camera.render_probe()['ui_mode'] == camera.catalog.modes[mode]
                              and camera.focalized_ui_menu.open(camera.board),
                              f'camera enters {mode} for the FocalUI link',
                              seconds=8, track_frames=False)
        _press_camera_contact(camera, 'back')
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                          'FocalUI closes to live view', seconds=6, track_frames=False)
        with guide.step('Set-Up and Shooting links leave the stock menu closed'):
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']


_symbols = built_symbols_or_none()
if _symbols is None or {'Focalized_openMenu', 'Focalized_openMenuStatus',
                        'Focalized_openMenuProbe', 'Focalized_openMenuProbeShootingKeysAddress',
                        'Focalized_openMenuProbeSetupKeysAddress'} <= _symbols:
    for _style in (STOCK, FUJIMOD):
        for _route_spec in ROUTES:
            globals()[f'{_route_spec[0]}_{_style}'] = _route(_style, _route_spec)
