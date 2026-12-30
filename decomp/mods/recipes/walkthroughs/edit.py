"""EDIT/CHECK every value row and COMPARE WITH CURRENT."""
from tools.walkthroughs.card_json import card_json
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardBusy, InvalidFile
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.recipe_editor import CONTROLLED, complete_rows, exercise_rows, observation
from tools.walkthroughs.menu_rows import menu_row
from tools.walkthroughs.per_theme import for_stock_style
from tools.walkthroughs.text_entry import shown_texts
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.target import built, stock_setting_row
from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.heroes import scenario

from decomp.mods.recipes.import_recipe import file_value
from ._fixtures import WRITABLE_CARD, document, filename
from ._helpers import (ROW_EDIT_CUSTOM, action, catalog, page_action, choose_row, choose_save_row,
                       current_file, mapping, menu_item_key, on_page, open_edit_row, open_favorite,
                       open_library_list, open_root, saved_current, status, tree_shown, wait_card)

NR_LABEL = 'HIGH ISO NR' if built('noise-reduction') else 'NOISE REDUCTION'


def held(document, key, default=None):
    """The value a recipe file holds at a dotted key."""
    for part in key.split('.'):
        if not isinstance(document, dict) or part not in document:
            return default
        document = document[part]
    return document


def leaves(document, prefix=''):
    for key, value in document.items():
        if isinstance(value, dict):
            yield from leaves(value, f'{prefix}{key}.')
        else:
            yield prefix + key, value


def _choose(camera, row, choice):
    """None re-chooses the current value: HIGHLIGHT and SHADOW 0 sit at
    another position where tone-steps adds half steps (X100T)."""
    open_edit_row(camera, row)
    choose_row(camera, camera.menu()['selected_item']['value'] if choice is None else choice)
    camera.press('menu')
    camera.wait_until(lambda: not camera.menu_is_open() or on_page(camera, 'recipes_edit_page'),
                      f'edit row {row} applied', seconds=10)


def _written(camera):
    """Every EDIT/CHECK choice, including those queued behind a write, is in the file."""
    # menu.c edit_pending_file: nonzero while a choice waits for its write.
    camera.wait_until(lambda: not camera.word(camera.symbols['edit_pending_file']),
                      'EDIT/CHECK choices written', seconds=30)
    wait_card(camera)


def _open_edit(camera, guide, slot=1):
    open_root(camera, guide)
    open_favorite(camera, guide, slot)
    page_action(camera, guide, 'recipes_setting_edit')
    camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)


def _listed(camera):
    """The labels of the rows the open page shows. Focalized UI reports the
    focused row's text alone, so each listed row is read in place there."""
    if not tree_shown(camera):
        return shown_texts(camera)
    menu = camera.menu()
    return [menu_row(camera, index)['label'] for index, row in enumerate(menu['raw_items'])
            if row.get('listed_index') is not None]


def _live(camera):
    return bytes(camera.board.read_memory(camera.symbols['ui_input_settings'], 0x73c, 0))


def _open_column(camera, guide):
    open_root(camera, guide)
    with guide.step('Open favorite C2'):
        choose_row(camera, menu_item_key(camera, 'recipes_root_c2'))
        camera.press('menu', navigation=True)
        camera.wait_until(lambda: (view := camera.focalized_ui_menu.observed(camera.board)) is not None
                          and bytes(view.title.utf8) == b'[C2] Recipe 02',
                          'the favorite page opens', track_frames=False)
    with guide.step('Choose EDIT/CHECK'):
        choose_row(camera, menu_item_key(camera, 'recipes_setting_edit'))
        camera.press('menu', navigation=True)
        camera.wait_until(lambda: observation(camera) is not None, 'the adjustment column opens',
                          track_frames=False)


@needs_built('recipe-editor')
@needs_linked('Focalized_observedMenuTree')
@card_files(WRITABLE_CARD)
@walkthrough('Edit a saved recipe over live view and restore the camera on exit', role='test')
def edit_column(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    live_film = selected_film(camera)
    path = 'FUJIMOD/CSETTING/' + filename(1)

    def editor():
        view = camera.focalized_ui_menu.observed(camera.board)
        return view if view is not None and view.recipe_count else None

    def stored_film():
        try:
            return card_json(camera.card_file(path)).get('film_simulation', 'Provia')
        except (CardBusy, InvalidFile, FileNotFoundError, json.JSONDecodeError):
            return None

    for keep in (False, True):
        _open_column(camera, guide)
        with guide.step('Preview the file named Recipe 02'):
            camera.wait_until(lambda: editor() is not None and selected_film(camera) == 3,
                              'Velvia is previewed', track_frames=False)
            assert bytes(editor().title.utf8) == b'Recipe 02'
            assert editor().recipe_focused == 0
            assert editor().recipe_rows[0].current == 1  # Velvia follows Provia.
        with guide.step('Change the saved film to Astia'):
            camera.press('right')
            try:
                camera.wait_until(lambda: selected_film(camera) == 1 and stored_film() == 'Astia',
                                  'Astia is previewed and written to the SD card', seconds=15)
            except TimeoutError as error:
                shown = editor()
                raise AssertionError({
                    'value': selected_film(camera), 'file': stored_film(), 'status': status(camera),
                    'column': (shown.recipe_rows[0].opened, shown.recipe_rows[0].current,
                               shown.recipe_rows[0].count) if shown is not None else None,
                }) from error
        with guide.step('Keep the saved change' if keep else 'Restore the opening file'):
            camera.press('ok' if keep else 'back', navigation=True)
            camera.wait_until(lambda: editor() is None and selected_film(camera) == live_film,
                              'the camera leaves the preview', track_frames=False)
            expected = 'Astia' if keep else 'Velvia'
            camera.wait_until(lambda: stored_film() == expected,
                              'the file holds the expected film', seconds=15)
        camera.return_to_shooting()


@card_files(WRITABLE_CARD)
@walkthrough('EDIT/CHECK edits every value row into the file', feature='recipes',
             role='hero', hero=ref(menu='recipes_edit_page'))
def edit_values(camera, guide):
    with scenario(guide, 'edit-current-without-applying'):
        _edit_values(camera, guide)


for_stock_style(edit_values)


def _edit_values(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    live = _live(camera)
    current = current_file(camera)
    _open_edit(camera, guide, 1)
    path = 'FUJIMOD/CSETTING/' + filename(0)
    # page.c recipes_fields: iso, dr, film, wb, wb shift (red, blue), color,
    # sharpness, highlight, shadow, nr
    with guide.step('EDIT/CHECK lists and edits every value'):
        for row, label, choice in ((0, 'ISO', 0), (1, 'DYNAMIC RANGE', 2), (2, 'FILM SIMULATION', 0),
                                   (3, 'WHITE BALANCE', 0), (4, 'WB SHIFT R', 8), (5, 'WB SHIFT B', 8),
                                   (6, 'COLOR', 2), (7, 'SHARPNESS', 2), (8, 'HIGHLIGHT TONE', None),
                                   (9, 'SHADOW TONE', None), (10, NR_LABEL, 2)):
            _choose(camera, row, choice)
            # Label asserts navigation (the row is focused), not the written
            # value; the write-completion wait belongs only where a committed
            # VALUE string is asserted (see _edit_rows).
            assert label in shown_texts(camera), (row, label, shown_texts(camera))
    _written(camera)
    saved = card_json(camera.card_file(path))
    # The file omits values equal to recipe.schema.json's defaults.
    defaults = {'dynamic_range': 'dr100', 'film_simulation': 'Provia', 'white_balance': 'auto',
                'color': 0, 'sharpness': 0, 'highlight': 0, 'shadow': 0, 'high_iso_nr': 0}
    def value(key):
        held = file_value(saved, key)
        return defaults.get(key) if held is None else held
    with guide.step('The file holds the edited values; live settings are unchanged'):
        assert value('iso') == 'auto_1', saved
        assert value('dynamic_range') == 'dr200', saved
        assert value('film_simulation') == 'Provia', saved
        assert value('white_balance') == 'auto', saved
        assert value('white_balance_red') == 1, saved
        assert value('white_balance_blue') == 1, saved
        for key in ('color', 'sharpness', 'highlight', 'shadow', 'high_iso_nr'):
            assert value(key) == 0, (key, saved)
        assert current_file(camera) == current == filename(0)
    camera.return_to_shooting()
    camera.wait_until(lambda: saved_current(camera, current), 'CURRENT filename unchanged on SD', seconds=30)
    with guide.step('Editing CURRENT did not apply the edited file'):
        assert _live(camera) == live
        assert card_json(camera.card_file(path)) == saved
    _open_edit(camera, guide, 1)
    with guide.step('Reopen EDIT/CHECK with the saved changes'):
        assert current_file(camera) == current
        assert card_json(camera.card_file(path)) == saved


def _edit_rows(camera, guide, title, choices):
    """Choose each (row, choice, shown) of EDIT/CHECK under one guide step,
    where the row shows `shown` at once (None: not checked), and return the
    file once every choice is written."""
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    _open_edit(camera, guide, 1)
    with guide.step(title):
        for row, choice, shown in choices:
            _choose(camera, row, choice)
            # Every choice queues a write that finishes asynchronously (two SD
            # replaces + a menu refresh). Wait for it to drain before opening
            # the next row's picker; otherwise the next edit is deferred behind
            # the in-flight write (busy stays 1) and its confirm is dropped.
            camera.wait_until(lambda: not status(camera)['busy'],
                              f'edit row {row} written', seconds=30)
            if shown is not None:
                # The page redraws after the write; until then no text is shown.
                camera.wait_until(lambda: shown in shown_texts(camera), f'edit row {row} shows {shown}', seconds=10)
    _written(camera)
    return card_json(camera.card_file('FUJIMOD/CSETTING/' + filename(0)))


@card_files(WRITABLE_CARD)
@walkthrough('EDIT/CHECK edits the AUTO ISO 1 rows into the file')
def edit_auto_iso_1(camera, guide):
    saved = _edit_rows(camera, guide, 'AUTO ISO 1 base, max and shutter',
                       ((11, 10, '1600'), (12, 3, '3200'), (13, 10, '1/200')))
    # Choices follow stock's lists: base from L (100), 200, 250 ... and the
    # minimum shutter from 1/4.
    assert file_value(saved, 'auto_iso1') == {'base': 1600, 'maximum': 3200, 'min_shutter_denominator': 200}, saved


for_stock_style(edit_auto_iso_1)


@card_files(WRITABLE_CARD)
@walkthrough('EDIT/CHECK edits the AUTO ISO 2 rows into the file')
def edit_auto_iso_2(camera, guide):
    saved = _edit_rows(camera, guide, 'AUTO ISO 2 base, max and shutter',
                       ((14, 9, '1250'), (15, 4, '6400'), (16, 11, '1/250')))
    # Choices follow stock's lists: base from L (100), 200, 250 ...; maximum
    # 400..6400; minimum shutter from 1/4.
    assert saved['auto_iso2'] == {'base': 1250, 'maximum': 6400, 'min_shutter_denominator': 250}, saved


for_stock_style(edit_auto_iso_2)


@card_files(WRITABLE_CARD)
@walkthrough('EDIT/CHECK edits the AUTO ISO 3 rows into the file')
def edit_auto_iso_3(camera, guide):
    saved = _edit_rows(camera, guide, 'AUTO ISO 3 base, max and shutter',
                       ((17, 10, '1600'), (18, 3, '3200'), (19, 10, '1/200')))
    # Choices follow stock's lists: base from L (100), 200, 250 ...; maximum
    # 400..6400; minimum shutter from 1/4.
    assert saved['auto_iso3'] == {'base': 1600, 'maximum': 3200, 'min_shutter_denominator': 200}, saved


for_stock_style(edit_auto_iso_3)


# Each value row's setting in the file, and its place in the row's list.
AUTO_ISO = {'base': 200, 'maximum': 1600, 'min_shutter_denominator': 125}
OPENING_CARD = {**WRITABLE_CARD, 'FUJIMOD/CSETTING/' + filename(0): json.dumps(document(
    0, iso=-2, dynamic_range='dr200', white_balance_red=3, white_balance_blue=-2, color=1, sharpness=1,
    highlight=1, shadow=1, high_iso_nr=1, auto_iso1=AUTO_ISO, auto_iso2=AUTO_ISO, auto_iso3=AUTO_ISO)).encode('ascii')}
OPENING_POSITIONS = (1, 2, 0, 0, 6, 11, 1, 1, 1, 1, 1, *(1, 2, 8) * 3)


@card_files(OPENING_CARD)
@walkthrough("EDIT/CHECK's lists open on the file's values", role='test')
def lists_open_on_file_values(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    _open_edit(camera, guide, 1)
    with guide.step('Open every value row'):
        opened = []
        for row in range(len(OPENING_POSITIONS)):
            open_edit_row(camera, row)
            opened.append(camera.menu()['selected_item']['value'])
            camera.press('back')
            camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), f'edit row {row} closed', seconds=10)
        assert tuple(opened) == OPENING_POSITIONS, opened


for_stock_style(lists_open_on_file_values)


# The values of the settings custom settings control by default, in
# custom_settings.generated.h order (fm_custom_value_formats): each one's
# last choice, as the file names it.
# The mod that adds each look row; a body's build may leave it out (the X100T
# has no LIGHT LEAKS).
LOOK_MODS = {'grain_roughness': 'film-grain', 'grain_size': 'film-grain',
             'color_chrome_effect': 'color-chrome', 'color_chrome_fx_blue': 'color-chrome',
             'halation_strength': 'halation', 'halation_color': 'halation', 'halation_size': 'halation',
             'clarity': 'clarity', 'smooth_skin': 'smooth-skin', 'light_leaks': 'light-leaks',
             'light_leaks_expired': 'light-leaks', 'light_leaks_color': 'light-leaks',
             'd_range_priority': 'd-range-priority'}
LOOK_VALUES = (
    ('GRAIN EFFECT', 'ROUGHNESS', 'grain.roughness', 'strong'),
    ('GRAIN EFFECT', 'SIZE', 'grain.size', 'large'),
    ('COLOR CHROME', 'EFFECT', 'color_chrome_effect', 'strong'),
    ('COLOR CHROME', 'FX BLUE', 'color_chrome_fx_blue', 'strong'),
    ('HALATION', 'STRENGTH', 'halation.strength', 'ultra'),
    ('HALATION', 'COLOR', 'halation.color', 'red'),
    ('HALATION', 'SIZE', 'halation.size', 'large'),
    (None, 'CLARITY', 'clarity', 5),
    (None, 'SMOOTH SKIN EFFECT', 'smooth_skin', 'strong'),
    ('LIGHT LEAKS', 'LIGHT LEAKS', 'light_leaks.level', 'high'),
    ('LIGHT LEAKS', 'EXPIRED', 'light_leaks.expired', True),
    ('LIGHT LEAKS', 'COLOR', 'light_leaks.color', 'rainbow'),
    (None, 'D RANGE PRIORITY', 'd_range_priority', 'strong'),
)
# fm_custom_value_formats index of each LOOK_VALUES key.
CUSTOM_VALUE = {'grain.roughness': 0, 'grain.size': 1, 'color_chrome_effect': 2, 'color_chrome_fx_blue': 3,
                'halation.strength': 4, 'halation.color': 5, 'halation.size': 6, 'clarity': 7, 'smooth_skin': 8,
                'light_leaks.level': 9, 'light_leaks.color': 10, 'light_leaks.expired': 11, 'd_range_priority': 12}


def _edit_looks(camera, guide, values):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    _open_edit(camera, guide, 1)
    path = 'FUJIMOD/CSETTING/' + filename(0)
    with guide.step('EDIT/CHECK is titled with the favorite and its name'):
        # Focalized UI titles the page with the favorite and its name; stock's
        # menu style draws the page's own title (menu.c edit_page_title).
        title = 'EDIT/CHECK [C1] Recipe 01' if tree_shown(camera) else 'EDIT/CHECK'
        assert shown_texts(camera, title=True) == [title], shown_texts(camera, title=True)
    mods = {mod['name'] for mod in camera.inventory.manifest['mods']}
    values = [value for value in values if LOOK_MODS[value[2]] in mods]
    for heading, label, key, last in values:
        handle = (ROW_EDIT_CUSTOM + CUSTOM_VALUE[key]) << 8
        with guide.step(f'{heading + " " if heading else ""}{label}: choose its last option'):
            listed = [row['value'] for row in camera.menu()['raw_items']]
            row = next((value for value in listed if value >> 8 == handle >> 8), None)
            assert row is not None, ('EDIT/CHECK lists no row', key, hex(handle), [hex(v) for v in listed])
            choose_row(camera, row)
            assert label in shown_texts(camera), (label, shown_texts(camera))
            if heading:
                assert heading in _listed(camera), (heading, _listed(camera))
            camera.press('menu')
            camera.wait_until(lambda: not on_page(camera, 'recipes_edit_page'), f'{key} choices', seconds=10)
            camera.until('down', lambda menu: menu['selected_item']['value'] == len(menu['raw_items']) - 1, 20)
            camera.press('menu')
            camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), f'{key} applied', seconds=10)
    _written(camera)
    saved = card_json(camera.card_file(path))
    with guide.step('The file holds every edited look value'):
        for _, _, key, last in values:
            assert held(saved, key) == last, (key, saved)


# Look rows are Focalized UI's: stock EDIT/CHECK lists values and AUTO ISO only.
@needs_built('focalized-ui')
# Focalized UI draws the menu only where it links its MENU STYLE; the X100T
# 1.11 build shows stock's menu style.
@needs_linked('x70_menu_style_has_focalized_ui')
@card_files(WRITABLE_CARD)
@walkthrough('EDIT/CHECK edits GRAIN EFFECT, COLOR CHROME and HALATION into the file')
def edit_grain_chrome_halation(camera, guide):
    _edit_looks(camera, guide, LOOK_VALUES[:7])


# Look rows are Focalized UI's: stock EDIT/CHECK lists values and AUTO ISO only.
@needs_built('focalized-ui')
# Focalized UI draws the menu only where it links its MENU STYLE; the X100T
# 1.11 build shows stock's menu style.
@needs_linked('x70_menu_style_has_focalized_ui')
@card_files(WRITABLE_CARD)
@walkthrough('EDIT/CHECK edits CLARITY, SMOOTH SKIN EFFECT, LIGHT LEAKS and D RANGE PRIORITY into the file')
def edit_clarity_light_leaks(camera, guide):
    _edit_looks(camera, guide, LOOK_VALUES[7:])


@card_files(WRITABLE_CARD)
@walkthrough('COMPARE WITH CURRENT marks differences and saves one or all', feature='recipes',
             role='hero', hero=ref(menu='recipes_setting_compare'))
def save_from_current(camera, guide):
    with scenario(guide, 'compare-copy-one-and-all-without-applying'):
        _save_from_current(camera, guide)


for_stock_style(save_from_current)


def _save_from_current(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    # Change live sharpness through its stock shooting row.
    sharpness = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_SHARPNESS',
                                  firmware=camera.catalog.firmware_id)
    with guide.step(t'Choose {sharpness.path()}'):
        camera.select_menu_item(sharpness)
    camera.open_menu_item(sharpness)
    with guide.step('Choose a different sharpness'):
        choose_row(camera, 3)
    camera.press('menu')
    camera.return_to_shooting()
    live = _live(camera)
    live_sharpness = input_setting(camera, 'sharpness') - 2
    assert live_sharpness != 0
    current = current_file(camera)
    path = 'FUJIMOD/CSETTING/' + filename(1)
    original = card_json(camera.card_file(path))
    open_root(camera, guide)
    open_favorite(camera, guide, 2)
    page_action(camera, guide, 'recipes_setting_compare')
    with guide.step('COMPARE WITH CURRENT lists every setting; a red dot marks SHARPNESS'):
        assert on_page(camera, 'recipes_compare_page'), camera.menu()['pointer']
        assert 'SAVE ALL' in shown_texts(camera), shown_texts(camera)
    with guide.step('Choose SHARPNESS'):
        # Row keys follow page.c recipes_fields after SAVE ALL (0): ISO, DR,
        # FILM, WB, WB SHIFT R, WB SHIFT B, COLOR, SHARPNESS (8).
        choose_save_row(camera, 8)
        camera.press('menu')
    wait_card(camera)
    with guide.step('Only SHARPNESS changed in the file'):
        saved = card_json(camera.card_file(path))
        assert saved['sharpness'] == live_sharpness
        defaults = {'schema_version': 2, 'white_balance.mode': 'auto', 'dynamic_range': 'dr100', 'color': 0,
                    'white_balance.shift_red': 0, 'white_balance.shift_blue': 0, 'highlight': 0, 'shadow': 0,
                    'noise_reduction': 0}
        for key, value in leaves(original):
            if key != 'sharpness':
                assert held(saved, key, defaults.get(key)) == value, (key, saved, original)
        assert current_file(camera) == current
    camera.press('back')
    page_action(camera, guide, 'recipes_setting_compare')
    with guide.step('Choose SAVE ALL'):
        choose_save_row(camera, 0)
        camera.press('menu')
    wait_card(camera)
    # The SD operation can finish before Focalized UI publishes the rebuilt page.
    camera.wait_until(
        lambda: on_page(camera, 'recipes_compare_page')
        and 'SAVE ALL' not in shown_texts(camera)
        and (not tree_shown(camera) or menu_item_key(camera, 'recipes_save_all') is None),
        'COMPARE WITH CURRENT refresh without SAVE ALL', seconds=5)
    with guide.step('The file now holds every live difference'):
        saved = card_json(camera.card_file(path))
        assert saved['sharpness'] == live_sharpness
        assert saved != original
        assert current_file(camera) == current
        # SAVE ALL is visible only while at least one saved/live value differs.
        assert 'SAVE ALL' not in shown_texts(camera), shown_texts(camera)
    camera.return_to_shooting()
    with guide.step('Copying one or all values did not change the live settings'):
        assert _live(camera) == live
        assert card_json(camera.card_file(path)) == saved
    camera.wait_until(lambda: saved_current(camera, current), 'CURRENT filename unchanged on SD', seconds=30)
    open_root(camera, guide)
    open_favorite(camera, guide, 2)
    page_action(camera, guide, 'recipes_setting_compare')
    with guide.step('Reopened COMPARE WITH CURRENT has no remaining differences'):
        assert on_page(camera, 'recipes_compare_page'), camera.menu()['pointer']
        assert 'SAVE ALL' not in shown_texts(camera), shown_texts(camera)
        assert card_json(camera.card_file(path)) == saved


def _column_card():
    card = dict(WRITABLE_CARD)
    settings = card_json(card['FUJIMOD/SETTINGS.JSN'])
    settings['setting_control'] = CONTROLLED
    card['FUJIMOD/SETTINGS.JSN'] = json.dumps(settings).encode()
    path = 'FUJIMOD/CSETTING/' + filename(1)
    recipe = json.loads(card[path])
    recipe['shooting']['iso'] = '800'
    card[path] = json.dumps(recipe).encode()
    return card


@needs_built('recipe-editor')
@needs_linked('Focalized_observedMenuTree')
@card_files(_column_card())
@walkthrough('Set each saved film, grain, color, white balance and dynamic range option', role='test')
def edit_column_first_rows(camera, guide):
    wait_card(camera, count=7)
    _open_column(camera, guide)
    exercise_rows(camera, guide, complete_rows(camera, 0, 10))
    camera.press('back')
    camera.wait_until(lambda: observation(camera) is None, 'the adjustment column closes',
                      track_frames=False)


@needs_built('recipe-editor')
@needs_linked('Focalized_observedMenuTree')
@card_files(_column_card())
@walkthrough('Set each saved tone and film effect option', role='test')
def edit_column_remaining_rows(camera, guide):
    wait_card(camera, count=7)
    _open_column(camera, guide)
    exercise_rows(camera, guide, complete_rows(camera, 10, 28))
    camera.press('ok')
    camera.wait_until(lambda: observation(camera) is None, 'the adjustment column closes',
                      track_frames=False)
    wait_card(camera)
    with guide.step('The saved file keeps the edited scale values'):
        saved = card_json(camera.card_file('FUJIMOD/CSETTING/' + filename(1)))
        for key in ('highlight', 'shadow', 'color', 'sharpness', 'high_iso_nr'):
            assert file_value(saved, key) == -2, (key, saved)
        assert saved['clarity'] == -5, saved
