"""X-T20 graph-board support for the film simulation display walkthrough."""
import json
import re
import sys
from pathlib import Path

MODS = Path(__file__).resolve().parents[3]
ASPECT_TESTS = MODS / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests import xt20_camera  # noqa: E402

FIRMWARE = 'xt20-211'
MODEL = MODS / 'hide-films'
NODE = 0x113a880
POLL_COUNTER = 0xfdb034
ROW_END = 0x7ffffffe
SETUP_TAB = 5
SETUP_LIST = 0xeb1858
IQ_TABLE_ID = 46
FILM_SIM_KEY = 24
FSIM_TABLE_ID = 187
TAB_BAR = 0xec03a4
IMAGE_TAB = 0
CARD_FILM = 'FUJIMOD/FILMS/205CNFRG.JSN'
# The recipe/label tables define added-film order; the adapter's catalog supplies
# stable IDs. Derive test keys from these inputs so additions cannot shift SD card keys silently.
from importlib.util import module_from_spec, spec_from_file_location
from tools import stock_facts

_spec = spec_from_file_location('hide_film_tables', MODS / 'lib/films/picker/xpp/generate.py')
_tables = module_from_spec(_spec)
sys.modules[_spec.name] = _tables
_spec.loader.exec_module(_tables)
BUILTIN_LABELS = [_tables.film_label(film, 'xt20') for film in _tables.FILMS]
_body = (MODS / 'lib/films/xt20-choice/include/film_body_xt20.h').read_text()
# The shared header also defines a separate CLASSIC Neg. row for the X-Pro2.
_xt20 = _body.split('#define FILM_BODY_COUNT XT20_FILM_COUNT', 1)[1].split('#endif', 1)[0]
BUILTIN_IDS = [int(value) for value in re.findall(r'X\(\d+, (\d+), "[^"]+"\)', _xt20)]
BUILTIN_FIRST = int(re.search(r'#define FILM_BODY_FIRST (0x[0-9a-f]+)', _body)[1], 16)
CARD_FIRST = BUILTIN_FIRST + len(BUILTIN_LABELS)
BUILTIN_KEYS = list(range(BUILTIN_FIRST, CARD_FIRST))
FILM_LABELS = [
    'PROVIA', 'Velvia', 'ASTIA', 'CLASSIC CHROME', 'PRO Neg. Hi', 'PRO Neg. Std',
    'ACROS', 'MONOCHROME', 'SEPIA',
] + BUILTIN_LABELS
assert len(BUILTIN_IDS) == len(BUILTIN_LABELS)



def available():
    return xt20_camera.available()


def boot(tmp_path_factory, card_files):
    from decomp.tools import mod_ninja_xpp
    from tools import firmware_registry as registry
    from tools.sd_boot import xpp_mods

    reason = available()
    if reason:
        raise RuntimeError(reason)
    root = tmp_path_factory.mktemp('xt20-hide-films')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (MODEL, MODS / 'card-films', Path(__file__).parent / 'input_probe'),
        target=FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    (board, options) = xt20_camera.boot_seeded((root / 'card/ffboot.bin').read_bytes(), card_files)
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    camera = xt20_camera.Camera(board, facts, options['xpp_adc']['samples'])
    camera.root = root
    camera.symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    camera.focus_manual()
    camera.run(900_000_000)
    for name in ('xpp_menu_status', 'xpp_menu_stock_status', 'film_choice_status'):
        assert camera.word(camera.symbols[name]) == 0, (name, hex(camera.word(camera.symbols[name])))
    # Resolve assigned pages and entry indices from the engine's published layout.
    from decomp.tools.mod_menu_manifest_xpp import Image
    layout = Image((build / 'mods.elf').read_bytes()).contract()
    first, end = (camera.word(layout[field]) for field in ('first_item', 'entries'))
    linked_rows = [camera.word(layout['items'] + 4 * index) for index in range(end - first)]
    assert camera.symbols['fm_features_shooting_row'] not in linked_rows
    pages = [camera.word(layout['pages'] + 4 * index)
             for index in range(camera.word(layout['page_count']))]
    target = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
    camera.screen_table = int(target['symbols']['setup_show_table'], 16)
    header = target['menu_layout']['table_header']
    table_size = int(str(header['size']), 0)
    id_offset = next(field['offset'] for field in header['fields'] if field['name'] == 'id')
    page_index = pages.index(camera.symbols['hide_films_item'])
    table = camera.symbols['xpp_menu_pages'] + table_size * page_index
    camera.hide_page = table
    camera.hide_page_id = camera.word(table + id_offset)
    return camera


def menu_state(camera):
    return [camera.word(NODE + offset) for offset in (0, 4, 8, 0x10)] + [camera.word(NODE + 0x850) & 0xff]


def step(camera, key):
    code = {'EXE_M': 1, 'UP': 2, 'DOWN': 3, 'LEFT': 4, 'RIGHT': 5, 'DISP_B': 9}[key]
    def count(phase):
        return camera.word(camera.symbols[f'FM_HideFilmsKey{phase}'] + 4 * code)
    before = tuple(count(phase) for phase in ('Presses', 'Repeats', 'Releases'))
    # Follow the menu-buttons native test: release after PRESS is observed,
    # wait for RELEASE, and require exactly one press with no repeat.
    camera.press(key, hold=30_000_000,
                 held_until=lambda: count('Presses') > before[0],
                 until=lambda: count('Releases') > before[2])
    after = tuple(count(phase) for phase in ('Presses', 'Repeats', 'Releases'))
    assert after == (before[0] + 1, before[1], before[2] + 1), (key, before, after)


def cursor(camera):
    return camera.word(NODE + 8)


def table_rows(camera):
    table = camera.word(NODE)
    rows = []
    for index in range(128):
        key = camera.word(camera.word(table + 0x10) + 8 * index)
        if key == ROW_END:
            return rows
        rows.append(key)
    raise AssertionError('menu table has no end row')


def child_row(camera, child):
    base = camera.word(camera.word(NODE) + 0x10)
    return next(index for index, _ in enumerate(table_rows(camera))
                if camera.word(base + 8 * index + 4) == child)


def move_to(camera, target):
    for _ in range(4 * camera.word(NODE + 0x10) + 16):
        if cursor(camera) == target:
            return
        step(camera, 'UP' if cursor(camera) > target else 'DOWN')
    assert cursor(camera) == target, menu_state(camera)


def go_to(camera, table, row):
    for _ in range(40):
        if camera.word(NODE) == table and cursor(camera) == row:
            return
        step(camera, 'UP' if cursor(camera) > row else 'DOWN')
    assert camera.word(NODE) == table and cursor(camera) == row, menu_state(camera)


def leave_menu(camera):
    for _ in range(8):
        if not camera.word(NODE + 0x850) & 0xff:
            return
        step(camera, 'DISP_B')
    assert not camera.word(NODE + 0x850) & 0xff


def open_hide_page(camera):
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, SETUP_TAB)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    move_to(camera, child_row(camera, camera.hide_page))
    step(camera, 'RIGHT')
    assert camera.word(NODE + 4) == camera.hide_page_id, menu_state(camera)
    return table_rows(camera)


def open_film_picker(camera):
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, IMAGE_TAB)
    step(camera, 'RIGHT')
    assert camera.word(NODE + 4) == IQ_TABLE_ID
    move_to(camera, table_rows(camera).index(FILM_SIM_KEY))
    step(camera, 'RIGHT')
    assert camera.word(NODE + 4) == FSIM_TABLE_ID
    return table_rows(camera)


def set_page_row(camera, row, hidden):
    """Choose HIDE or SHOW for the row of a label, or for a row by its place (the SD card films)."""
    move_to(camera, FILM_LABELS.index(row) if isinstance(row, str) else row)
    step(camera, 'RIGHT')
    assert len(table_rows(camera)) == 2, menu_state(camera)
    move_to(camera, int(hidden))
    step(camera, 'EXE_M')
    assert camera.word(NODE + 4) == camera.hide_page_id, menu_state(camera)


def binding_rows(camera, symbol='xpp_stock_film_menu_rows'):
    base = camera.symbols[symbol]
    rows = []
    for index in range(64):
        key = camera.word(base + 8 * index)
        if key == ROW_END:
            return rows
        rows.append(key)
    raise AssertionError('film binding has no end row')


def hidden_ids(camera):
    words = [camera.word(camera.symbols['FM_Films_list'] + 4 * index) for index in range(8)]
    return [film for film in range(256) if words[film // 32] >> (film % 32) & 1]


def settings_bytes(camera, attempts=30):
    from fujimod._native.emulator import NativeError
    for _ in range(attempts):
        try:
            data = bytes(camera.board.native.card_read('sd', 'FUJIMOD/SETTINGS.JSN'))
            if data:
                return data
        except NativeError:
            pass
        camera.run(100_000_000)
    return None


def select_film(camera, key):
    rows = open_film_picker(camera)
    move_to(camera, rows.index(key))
    step(camera, 'EXE_M')
    leave_menu(camera)
    camera.run(300_000_000)


def wait(camera, predicate, tries=40):
    for _ in range(tries):
        if predicate():
            return True
        camera.run(100_000_000)
    return predicate()


def stored_film(camera):
    return [bytes(camera.board.read_physical(bank + 0x124, 1))[0] for bank in xt20_camera.BANKS]


def settings_document(camera):
    data = settings_bytes(camera)
    return json.loads(data) if data else None
