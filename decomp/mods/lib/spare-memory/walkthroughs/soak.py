"""Memory crash soak: the everyday REC loop, repeated, and the feature
combinations that press spare memory hardest, through native input only.

Every guide here is a link of a chain (`start_from`): each stays inside the
walkthrough CPU limit and resumes the RAM, SD card and leases the previous
link left. After every step `_checkpoint` reads lib/memory's EXR II ledger
(provider.c's `fm_memory_spare_ranges` and `fm_memory_spare_leases` and the
image's planned places, located by name in the build's mods.elf, `spare_ledger.py`), computes free bytes and
the largest free block the way FM_Memory_providerAvailable does, prints one
`SOAK` JSON line and fails the guide when the ledger or a refusal word
(`soak_words.py`) cannot be read, or on any memory refusal: a bug report that ends in -12 or any error,
a still pass's "working memory refused" status, lib/effect-arena's refusal
counters, text Focal could not draw, a film table counted missing or a resident table that failed to
build. Emulator faults, CPU-limit stops and inputs not answered within their
bounds fail the guide in the runner itself.

    .venv/bin/python -m tools.walkthroughs run --build out/firmware/x70-110/release/mods \
        --only lib-spare-memory/soak --jobs 4
"""
from decomp.mods.recipes.import_recipe import file_document
import importlib
import json
import time
from io import BytesIO

from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import choose_film
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, manual_focus

from tools.walkthroughs.target import firmware_id

from . import soak_words, spare_ledger
from .soak_words import REFUSAL_COUNTERS, REFUSED_STATUS

FIRMWARE = firmware_id()

ITERATIONS = 5
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
UINT = 0xffffffff
ENOMEM = -12
# report.h: REPORT_IDLE, REQUESTED, CAPTURE, WRITE, DONE, FAILED.
REPORT_DONE, REPORT_FAILED = 4, 5
# Read when present; the refusal words are soak_words.REQUIRED.
OBSERVED = ('resident_built', 'resident_late', 'resident_waited', 'film_grain_shots',
            'film_grain_last_skipped', 'color_chrome_shots', 'halation_shots', 'negative_shots',
            'negative_last_status', 'x70_effect_arena_acquired', 'x70_effect_arena_returned',
            'x70_effect_arena_quarantines')
# Q tiles whose value the command dial turns through more than one choice.
Q_DIALED = ('film_grain_graininess_item', 'color_chrome_effect_item', 'film_grain_size_item',
            'halation_strength_item', 'clarity_item')
COLOR_FILMS = ('classic_neg', 'reala_ace', 'nostalgic_neg', 'provia', 'velvia', 'classic_chrome')


def _module(name):
    return importlib.import_module(f'decomp.mods.{name}')


def _document(name, film, **values):
    body = file_document({'v': 1, 'name': name, 'author': 'Soak fixture', 'film_simulation': film, 'iso': 400,
            'dynamic_range': 'dr100', 'white_balance': 'auto', 'white_balance_red': 0,
            'white_balance_blue': 0, 'highlight': 0, 'shadow': 0, 'color': 0, 'sharpness': 0,
            'high_iso_nr': 0, **values})
    return json.dumps(body, separators=(',', ':')).encode('ascii')


# C1 a plain film, C2 a film-table film away from the default toe (SHADOW,
# HIGHLIGHT) at COLOR +2, C3 REALA ACE (the chrome-law table) at COLOR -2.
_FILES = {
    'FUJIMOD/CSETTING/CS00000.JSN': _document('Soak Provia', 'Provia'),
    'FUJIMOD/CSETTING/CS00001.JSN': _document('Soak Classic Neg', 'Classic Negative', color=2, shadow=2,
                                              highlight=-1),
    'FUJIMOD/CSETTING/CS00002.JSN': _document('Soak Reala', 'Reala Ace', color=-2, shadow=1),
    'FUJIMOD/CSETTING/CS00003.JSN': _document('Soak Nostalgic', 'Nostalgic Negative', color=1),
    'FUJIMOD/CSETTING/CS00004.JSN': _document('Soak Velvia', 'Velvia'),
    'FUJIMOD/CSETTING/CS00005.JSN': _document('Soak Chrome', 'Classic Chrome'),
    'FUJIMOD/CSETTING/CS00006.JSN': _document('Soak Mono', 'Monochrome STD'),
}
_SLOTS = {f'c{slot}': f'CS{slot - 1:05d}.JSN' for slot in range(1, 8)}
CARD = card_files({**_FILES, SETTINGS: json.dumps({
    'recipes': {**_SLOTS, 'current': 'CS00000.JSN', 'auto_update': False, 'stock_imported': True},
    'recipe_marks': {'hidden': ''},
    'custom_settings_bkt': {'slot1': 'CS00001.JSN', 'slot2': 'CS00002.JSN'},
    'disposable': {'test_roll': 2},
}).encode('ascii')})


# --- The ledger --------------------------------------------------------------

def _ledger_symbols(camera):
    symbols = getattr(camera, '_soak_ledger_symbols', None)
    if symbols is None:
        symbols = camera._soak_ledger_symbols = spare_ledger.elf_symbols(camera.inventory.build / 'mods.elf')
    return symbols


def _ledger(camera):
    return spare_ledger.read(camera.word, _ledger_symbols(camera))


def _word(camera, name):
    try:
        return camera.word(camera.symbols[name])
    except (KeyError, TypeError):
        return None


def _signed(value):
    return value - (1 << 32) if value is not None and value & 0x80000000 else value


def _refusals(camera, words):
    found = []
    for name in REFUSAL_COUNTERS:
        if words.get(name):
            found.append(f'{name}={words[name]}')
    for name, refused in REFUSED_STATUS.items():
        if words.get(name) == refused:
            found.append(f'{name}={refused} (working memory refused)')
    if words.get('report_phase') == REPORT_FAILED:
        found.append(f'report_error={_signed(words.get("report_error"))}')
    elif _signed(words.get('report_error')) == ENOMEM:
        found.append('report_error=-12')
    return found


def _checkpoint(camera, guide, label):
    now = time.monotonic()
    ticks = camera.board.virtual_ticks
    last = guide.report.get('soak_last') or dict(wall=now, ticks=ticks)
    required = soak_words.check(camera.symbols, FIRMWARE)
    words = {name: camera.word(camera.symbols[name]) for name in required}
    observed = {name: _word(camera, name) for name in OBSERVED}
    words.update({name: value for name, value in observed.items() if value is not None})
    row = dict(step=label, wall_s=round(now - last['wall'], 2),
               camera_s=round((ticks - last['ticks']) / 12_000_000, 3), **_ledger(camera),
               words=words)
    guide.report['soak_last'] = dict(wall=now, ticks=ticks)
    guide.report.setdefault('soak', []).append(row)
    print('SOAK', json.dumps(row, separators=(',', ':')), flush=True)
    refused = _refusals(camera, words)
    faults = spare_ledger.plan_faults(camera.word, _ledger_symbols(camera))
    if faults:
        refused.append('planned buffer refused: ' + ', '.join(map(hex, faults)))
    assert not refused, f'{label}: memory refused: {", ".join(refused)}'


# --- Base loop steps ---------------------------------------------------------

def _idle(camera):
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'REC idle', seconds=20)


def _dial_once(camera, direction):
    try:
        camera.dial(direction)
        return True
    except TimeoutError:
        return False


def _dial_q(camera, search):
    """Turn the dial on the Q tile and back; a tile at the end of its choices
    turns the other way. A Q page whose tiles publish no value the dial changes
    (X70's stock grid) still takes both detents through the physical control,
    and Q must stay open and answer."""
    for direction in (1, -1):
        if _dial_once(camera, direction):
            assert _dial_once(camera, -direction), 'the Q dial did not turn back'
            return
    grid = camera.catalog.grid['menu_code']
    camera.turn_control('command_control', 1)
    camera.turn_control('command_control', -1)
    camera.wait_until(lambda: camera.menu()['menu_id'] == grid, 'Q still open after the dial', seconds=10)


def _menu_and_q(camera, guide, label):
    _idle(camera)
    with guide.step('Press MENU/OK'):
        camera.press('menu', navigation=True)
        camera.wait_until(lambda: camera.menu_is_open(), 'MENU open', seconds=10)
    _idle(camera)
    _checkpoint(camera, guide, f'{label}: MENU')
    grid = camera.catalog.grid['menu_code']
    camera.press('q', navigation=True)
    camera.wait_until(lambda: camera.menu()['menu_id'] == grid, 'Q open', seconds=10)
    grid_size = camera.catalog.grid['rows'] * camera.catalog.grid['columns']
    tile = next((t for t in range(grid_size) if camera.q_assignment(t) in Q_DIALED), None)
    print('SOAK Q tiles', [camera.q_assignment(t) for t in range(grid_size)], flush=True)
    if tile is not None:
        camera.select_q_tile(tile // camera.catalog.grid['columns'] + 1, tile % camera.catalog.grid['columns'] + 1)
    with guide.step('Turn the rear command dial in the Q menu'):
        _dial_q(camera, tile is None)
        assert camera.menu()['menu_id'] == grid
    camera.press('q', navigation=True)
    _idle(camera)
    _checkpoint(camera, guide, f'{label}: Q')


def _pick_film(camera, guide, slug):
    films = catalog(camera).films
    index = next((i for i, film in enumerate(films) if film.slug == slug), None)
    if index is None:
        return False
    choose_film(camera, guide, index)
    _idle(camera)
    assert selected_film(camera) == films[index].value, (slug, selected_film(camera))
    return True


def _recipes(camera, guide, label):
    helpers = _module('recipes.walkthroughs._helpers')
    text_entry = importlib.import_module('tools.walkthroughs.text_entry')
    _idle(camera)
    helpers.wait_card(camera)
    helpers.open_root(camera, guide)
    helpers.open_favorite(camera, guide, 2)
    helpers.page_action(camera, guide, 'recipes_setting_edit')
    camera.wait_until(lambda: helpers.on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)
    _checkpoint(camera, guide, f'{label}: EDIT/CHECK')
    camera.press('back', navigation=True)
    camera.wait_until(lambda: helpers.on_page(camera, 'recipes_setting_page'), 'setting page', seconds=10)
    helpers.page_action(camera, guide, 'recipes_setting_compare')
    camera.wait_until(lambda: helpers.on_page(camera, 'recipes_compare_page'), 'COMPARE WITH CURRENT open',
                      seconds=10)
    _checkpoint(camera, guide, f'{label}: COMPARE WITH CURRENT')
    camera.press('back', navigation=True)
    helpers.back_to_root(camera)
    count = len(helpers.catalog(camera))
    helpers.action(camera, guide, 'recipes_root_save_new')
    with guide.step('Choose LIBRARY'):
        helpers.choose_row(camera, 0)
    camera.press('menu')
    text_entry.keyboard(camera)
    text_entry.type_text(camera, 'S')
    text_entry.accept(camera)
    helpers.wait_card(camera, count=count + 1)
    _idle(camera)
    _checkpoint(camera, guide, f'{label}: SAVE CURRENT AS NEW')


def _grain(camera, guide, strength, size):
    labels = ('OFF', 'WEAK', 'STRONG')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', strength, labels[strength])
    apply_menu_choice(camera, guide, 'film_grain_size_item', size, ('SMALL', 'LARGE')[size])
    _idle(camera)


def _shoot(camera, guide, label, expected_count=1, **hold):
    _idle(camera)
    with guide.step('Take a photograph'):
        photo = camera.take_photo(expected_count=expected_count, **hold)
    _checkpoint(camera, guide, f'{label}: still')
    return photo


def _playback(camera, guide, label, photo):
    with guide.step('View the photograph'):
        assert camera.enter_playback(photo)['path'] == photo['path']
    _checkpoint(camera, guide, f'{label}: playback')
    camera.half_press_shutter()
    _idle(camera)


def _report_stack(camera, guide, label):
    """The deepest the FM_REPORT task's stack (bug-report x70.c `worker_stack`, zero at load) has reached."""
    found = getattr(camera, '_soak_report_stack', None)
    if found is None:
        from elftools.elf.elffile import ELFFile
        found, source = (), ''
        with (camera.inventory.build / 'mods.elf').open('rb') as stream:
            for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols():
                if symbol['st_info']['type'] == 'STT_FILE':
                    source = symbol.name
                elif symbol.name == 'worker_stack' and source == 'x70.c':
                    found = (symbol['st_value'], symbol['st_size'])
        camera._soak_report_stack = found
    if not found:
        return
    address, size = found
    stack = bytes(camera.board.read_memory(address, size, 0))
    untouched = len(stack) - len(stack.lstrip(b'\0'))
    peak = size - untouched
    guide.report['report_stack_peak'] = max(peak, guide.report.get('report_stack_peak', 0))
    print('SOAK_STACK', json.dumps(dict(step=label, peak=peak, size=size)), flush=True)
    assert untouched >= 1024, f'{label}: FM_REPORT stack within {untouched} bytes of its end'


def _bug_report(camera, guide, label):
    report = _module('bug-report.walkthroughs.report')
    _idle(camera)
    report.long_press(camera)
    camera.wait_until(lambda: _word(camera, 'report_phase') in (REPORT_DONE, REPORT_FAILED),
                      'bug report finished', seconds=90)
    with guide.step('The bug report panel'):
        pass
    _checkpoint(camera, guide, f'{label}: bug report')
    _report_stack(camera, guide, label)
    if _word(camera, 'report_visible'):
        report.dismiss(camera)
    _idle(camera)
    _checkpoint(camera, guide, f'{label}: bug report dismissed')


# --- Chains ------------------------------------------------------------------

def _guide(name, title, body, *, start_from=None, needs=()):
    def run(camera, guide):
        body(camera, guide)
    run.__name__ = run.__qualname__ = name
    run.__doc__ = title
    decorated = walkthrough(title, start_from=start_from)(run) if start_from else walkthrough(title)(run)
    decorated = still_capture_inputs(CARD(decorated))
    if needs:
        decorated = needs_built(*needs)(decorated)
    globals()[name] = decorated
    return decorated


def _chain(prefix, title, links, needs=()):
    previous = None
    for index, (label, body) in enumerate(links, 1):
        previous = _guide(f'{prefix}_{index:02d}_{label}', f'{title}: {label.replace("_", " ")}', body,
                          start_from=previous, needs=needs)
    return previous


def _start(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    _idle(camera)
    helpers = _module('recipes.walkthroughs._helpers')
    camera.wait_until(lambda: helpers.assigned_file(camera, 3) == _SLOTS['c3'], 'recipe favorites loaded',
                      seconds=30)
    _checkpoint(camera, guide, 'boot: REC idle')


def _loop_links(iterations):
    links = [('boot', _start)]
    for k in range(1, iterations + 1):
        slug = COLOR_FILMS[(k - 1) % len(COLOR_FILMS)]
        tag = f'loop {k}'

        def menus(camera, guide, tag=tag, slug=slug):
            _menu_and_q(camera, guide, tag)
            _pick_film(camera, guide, slug)
            _checkpoint(camera, guide, f'{tag}: FILM SIMULATION')

        def recipes(camera, guide, tag=tag):
            _recipes(camera, guide, tag)

        def capture(camera, guide, tag=tag, k=k):
            _grain(camera, guide, 1 + k % 2, k % 2)
            _checkpoint(camera, guide, f'{tag}: grain')
            photo = _shoot(camera, guide, tag)
            _playback(camera, guide, tag, photo)

        def report(camera, guide, tag=tag):
            _bug_report(camera, guide, tag)

        links += [(f'loop{k}_menus', menus), (f'loop{k}_recipes', recipes),
                  (f'loop{k}_capture', capture), (f'loop{k}_report', report)]
    return links


_chain('base', 'Memory soak', _loop_links(ITERATIONS), needs=('bug-report',))


# 1. GRAIN LARGE STRONG + COLOR CHROME EFFECT STRONG + FX BLUE STRONG, a still, a bug report, MENU and Q.
def _p1_looks(camera, guide):
    _start(camera, guide)
    _grain(camera, guide, 2, 1)
    apply_menu_choice(camera, guide, 'color_chrome_effect_item', 2, 'STRONG')
    apply_menu_choice(camera, guide, 'color_chrome_blue_item', 2, 'STRONG')
    _idle(camera)
    _checkpoint(camera, guide, 'grain LARGE STRONG, CCE STRONG, FX BLUE STRONG')


_chain('p1', 'Memory soak: grain LARGE STRONG and COLOR CHROME STRONG', [
    ('looks', _p1_looks),
    ('still', lambda camera, guide: _shoot(camera, guide, 'p1')),
    ('report', lambda camera, guide: _bug_report(camera, guide, 'p1')),
    ('menu_q', lambda camera, guide: _menu_and_q(camera, guide, 'p1')),
], needs=('bug-report',))


# 2. Grain LARGE with each aspect ratio and DIGITAL FOCAL LENGTH, then shoot.
def _p2_aspect(index):
    def body(camera, guide):
        apply_menu_choice(camera, guide, 'shape_aspect_item', index, ASPECTS[index].label)
        _shoot(camera, guide, f'p2 {ASPECTS[index].label}')
    return body


def _p2_ready(camera, guide):
    _start(camera, guide)
    _grain(camera, guide, 2, 1)
    _checkpoint(camera, guide, 'grain LARGE STRONG')


_chain('p2', 'Memory soak: grain LARGE with each aspect ratio',
       [('ready', _p2_ready)] + [(f'aspect{i}', _p2_aspect(i)) for i in range(len(ASPECTS))],
       needs=('aspect-ratio',))


def _p2_focal(index, label):
    def body(camera, guide):
        if index == 1:
            _p2_ready(camera, guide)
        focal = _module('digital-focal-length.walkthroughs._focal')
        focal.choose(camera, guide, focal.FOCAL_LENGTH, index, label)
        _shoot(camera, guide, f'p2 {label}')
    return body


_chain('p2f', 'Memory soak: grain LARGE at each DIGITAL FOCAL LENGTH',
       [('focal35', _p2_focal(1, '35mm')), ('focal50', _p2_focal(2, '50mm'))],
       needs=('digital-focal-length',))


# 3. HALATION and a bug report.
def _p3_halation(camera, guide):
    _start(camera, guide)
    apply_menu_choice(camera, guide, 'halation_strength_item', 3, 'STRONG')
    _idle(camera)
    _checkpoint(camera, guide, 'HALATION STRONG')


_chain('p3', 'Memory soak: HALATION and a bug report', [
    ('halation', _p3_halation),
    ('still', lambda camera, guide: _shoot(camera, guide, 'p3')),
    ('report', lambda camera, guide: _bug_report(camera, guide, 'p3')),
    ('menu_q', lambda camera, guide: _menu_and_q(camera, guide, 'p3')),
], needs=('halation', 'bug-report'))


# 4. DRIVE CUSTOM SETTINGS BKT: slots of film-table films away from COLOR 0, NEGATIVE ON.
def _p4_negative(camera, guide):
    _start(camera, guide)
    apply_menu_choice(camera, guide, 'negative_item', 1, 'ON')
    _idle(camera)
    _checkpoint(camera, guide, 'NEGATIVE ON')


def _p4_drive(camera, guide):
    capture = _module('custom-settings-bkt.walkthroughs.capture')
    capture.choose_custom_bracket(camera, guide)
    camera.wait_until(lambda: camera.word(camera.symbols['FM_customSettingsBkt_prefetched']) == 2,
                      'slot recipes resident', seconds=30)
    _idle(camera)
    _checkpoint(camera, guide, 'CUSTOM SETTINGS BKT')


_chain('p4', 'Memory soak: CUSTOM SETTINGS BKT with NEGATIVE and film tables', [
    ('negative', _p4_negative),
    ('drive', _p4_drive),
    ('bracket', lambda camera, guide: _shoot(camera, guide, 'p4 bracket', expected_count=3, hold_seconds=3)),
    ('report', lambda camera, guide: _bug_report(camera, guide, 'p4')),
], needs=('custom-settings-bkt', 'film-borders', 'bug-report'))


# 5. A disposable roll on REALA ACE (the chrome-law table) with COLOR CHROME STRONG.
def _p5_roll(camera, guide):
    roll = _module('disposable.walkthroughs.roll')
    _start(camera, guide)
    apply_menu_choice(camera, guide, 'color_chrome_effect_item', 2, 'STRONG')
    roll._choose_size(camera, guide, 24)
    roll._choose_recipe(camera, guide, 3)
    roll._wait_recipes(camera)
    with guide.step(t'Choose {roll.START}'):
        camera.select_menu_item(roll.START)
    camera.press('menu')
    # A changed CURRENT asks to save its changes before the roll's recipe replaces it.
    _discard_review(camera, guide, lambda: roll._word(camera, 'left') == 2, 'a new roll')
    camera.wait_until(lambda: selected_film(camera) == 18, 'REALA ACE applied for the roll', seconds=30)
    _idle(camera)
    _checkpoint(camera, guide, 'roll on REALA ACE')


_chain('p5', 'Memory soak: a disposable roll on REALA ACE', [
    ('roll', _p5_roll),
    ('still', lambda camera, guide: _shoot(camera, guide, 'p5')),
    ('report', lambda camera, guide: _bug_report(camera, guide, 'p5')),
    ('menu_q', lambda camera, guide: _menu_and_q(camera, guide, 'p5')),
], needs=('disposable', 'bug-report'))


# 6. A toe-base film table (CLASSIC Neg. at SHADOW +2 from recipe C2), a bug report, then a backup.
def _review(camera):
    menu = getattr(camera, 'focalized_ui_menu', None)
    modal = menu.modal(camera.board) if menu is not None else None
    if modal and modal.dialog and bytes(modal.title.utf8).startswith(b'Save Changes To '):
        return modal
    return None


def _discard_review(camera, guide, applied, description):
    outcome = camera.wait_until(lambda: 'applied' if applied() else 'review' if _review(camera) else None,
                                description, seconds=15)
    if outcome == 'review':
        with guide.step('Choose Discard'):
            camera.press_and_wait('down', lambda: (modal := _review(camera)) is not None and modal.focus == 1,
                                  'Discard focused in the save review')
        camera.press_and_wait('menu', applied, description, seconds=15)


def _select_recipe(camera, guide, slot, film):
    helpers = _module('recipes.walkthroughs._helpers')
    helpers.wait_card(camera)
    helpers.open_root(camera, guide)
    helpers.open_favorite(camera, guide, slot)
    helpers.page_action(camera, guide, 'recipes_setting_select')
    _discard_review(camera, guide, lambda: helpers.current_file(camera) == _SLOTS[f'c{slot}'],
                    'recipe selected as CURRENT')
    _idle(camera)
    camera.wait_until(lambda: selected_film(camera) == film, 'recipe film applied', seconds=30)
    camera.half_press_shutter()
    _idle(camera)


def _p6_table(camera, guide):
    _start(camera, guide)
    _select_recipe(camera, guide, 2, 15)
    _checkpoint(camera, guide, 'CLASSIC Neg. toe table')


def _backup(camera, guide):
    setup = _module('lib.fujimod-setup-page.walkthroughs.setup')
    setup.backup(camera, guide)
    _idle(camera)
    _checkpoint(camera, guide, 'BACK UP INTERNAL DATA')


_chain('p6', 'Memory soak: toe-base film table, a bug report and a backup', [
    ('table', _p6_table),
    ('still', lambda camera, guide: _shoot(camera, guide, 'p6')),
    ('report', lambda camera, guide: _bug_report(camera, guide, 'p6')),
    ('backup', _backup),
    ('menu_q', lambda camera, guide: _menu_and_q(camera, guide, 'p6')),
], needs=('lib-fujimod-setup-page', 'bug-report'))


# 7. Everything the menus allow at once.
def _optional(camera, guide, item, index, label):
    if item in camera.symbols:
        apply_menu_choice(camera, guide, item, index, label)


def _p7_recipe(camera, guide):
    _start(camera, guide)
    _select_recipe(camera, guide, 2, 15)
    _checkpoint(camera, guide, 'CLASSIC Neg. toe table')


def _p7_looks(camera, guide):
    _grain(camera, guide, 2, 1)
    _optional(camera, guide, 'color_chrome_effect_item', 2, 'STRONG')
    _optional(camera, guide, 'color_chrome_blue_item', 2, 'STRONG')
    _idle(camera)
    _checkpoint(camera, guide, 'grain and COLOR CHROME')


def _p7_effects(camera, guide):
    _optional(camera, guide, 'halation_strength_item', 3, 'STRONG')
    _optional(camera, guide, 'negative_item', 1, 'ON')
    _optional(camera, guide, 'clarity_item', 3, '+2')
    _idle(camera)
    _checkpoint(camera, guide, 'HALATION, NEGATIVE, CLARITY')


def _p7_more(camera, guide):
    _optional(camera, guide, 'smooth_skin_item', 2, 'STRONG')
    _optional(camera, guide, 'light_leaks_level_item', 2, 'STRONG')
    _optional(camera, guide, 'shape_aspect_item', 1, ASPECTS[1].label)
    _idle(camera)
    _checkpoint(camera, guide, 'SMOOTH SKIN, LIGHT LEAKS, 65:24')


_chain('p7', 'Memory soak: every memory feature at once', [
    ('recipe', _p7_recipe),
    ('looks', _p7_looks),
    ('effects', _p7_effects),
    ('more', _p7_more),
    ('still', lambda camera, guide: _shoot(camera, guide, 'p7')),
    ('report', lambda camera, guide: _bug_report(camera, guide, 'p7')),
    ('menu_q', lambda camera, guide: _menu_and_q(camera, guide, 'p7')),
    ('backup', _backup),
    ('still_after', lambda camera, guide: _shoot(camera, guide, 'p7 after backup')),
], needs=('lib-fujimod-setup-page', 'bug-report'))


# 8. DIGITAL CROP: a cropped 3:2 still borrows lib/shaped-capture's preview copy from the same ledger as the
# grain store, the COLOR CHROME tables and the NEGATIVE tables.
def _p8_crop(camera, guide, index):
    guides = _module('digital-crop.walkthroughs.shooting_menu')
    apply_menu_choice(camera, guide, 'digital_crop_item', index, guides.labels_for(35)[index])
    assert camera.word('FM_DigitalCrop_choice') == index
    _idle(camera)


def _p8_ready(camera, guide):
    _start(camera, guide)
    _p8_crop(camera, guide, 2)
    _checkpoint(camera, guide, 'DIGITAL CROP')


def _p8_looks(camera, guide):
    _grain(camera, guide, 2, 1)
    apply_menu_choice(camera, guide, 'color_chrome_effect_item', 2, 'STRONG')
    apply_menu_choice(camera, guide, 'color_chrome_blue_item', 2, 'STRONG')
    _idle(camera)
    _checkpoint(camera, guide, 'DIGITAL CROP, grain LARGE STRONG, CCE STRONG, FX BLUE STRONG')


def _exif_thumbnail(jpeg):
    start = jpeg.index(b'\xff\xd8', 2)
    return Image.open(BytesIO(jpeg[start:jpeg.index(b'\xff\xd9', start) + 2])).convert('L')


def _p8_still(camera, guide, label, native=True):
    """A cropped still whose preview copy was lent (the thumbnail is black left of the crop) and returned."""
    _idle(camera)
    before = _ledger(camera)
    photo = _shoot(camera, guide, label)
    after = _ledger(camera)
    assert after == before, f'{label}: leases before the still {before}, after it {after}'
    jpeg = camera.card_file(photo['path'])
    if native:
        thumbnail = _exif_thumbnail(jpeg)
        assert thumbnail.size == (160, 120), thumbnail.size
        outside, inside = (max(thumbnail.crop(box).get_flattened_data()) for box in
                           ((4, 50, 16, 70), (60, 40, 100, 80)))
        assert outside < 24 < inside, f'{label}: no cropped preview ({outside}, {inside})'
    return photo


def _p8_negative(camera, guide):
    apply_menu_choice(camera, guide, 'negative_item', 1, 'ON')
    _idle(camera)
    _checkpoint(camera, guide, 'DIGITAL CROP and NEGATIVE ON')


def _p8_aspect(camera, guide):
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, ASPECTS[1].label)
    _p8_still(camera, guide, f'p8 {ASPECTS[1].label}', native=False)


_chain('p8', 'Memory soak: DIGITAL CROP with grain LARGE, COLOR CHROME and NEGATIVE', [
    ('ready', _p8_ready),
    ('looks', _p8_looks),
    ('still', lambda camera, guide: _p8_still(camera, guide, 'p8')),
    ('report', lambda camera, guide: _bug_report(camera, guide, 'p8')),
    ('menu_q', lambda camera, guide: _menu_and_q(camera, guide, 'p8')),
    ('negative', _p8_negative),
    ('negative_still', lambda camera, guide: _p8_still(camera, guide, 'p8 NEGATIVE')),
    ('aspect', _p8_aspect),
], needs=('digital-crop', 'color-chrome', 'film-borders', 'bug-report'))
