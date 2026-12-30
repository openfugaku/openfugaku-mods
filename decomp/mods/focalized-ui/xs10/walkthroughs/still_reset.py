"""X-S10 3.11: SET UP > USER SETTING > RESET > STILL MENU RESET puts the still menu's added settings back too.

Stock's reset writes the default into every setting of the still menu's tabs. A setting a mod adds to one of those
tabs is a value stock does not know, so it stayed as it was: ASPECT RATIO kept 5:4 while stock's own IMAGE SIZE was
back at 3:2.

- `still_reset_rows` chooses an added ratio, HALATION's STRENGTH and AF MISS in the Focal menu, answers the reset with OK,
  and reads the rows, the camera's values and SETTINGS.JSN, then once more after the next start.
- `still_reset_card` starts with a SETTINGS.JSN in which every setting the mods add to the still menu's tabs has a
  value of its own, next to settings that stand elsewhere. After the reset the first ones are at their defaults, in
  the camera and in the file, each section written once. The others, the custom settings' recipe and the recipe file
  are as before.
- `still_reset_ratio` starts with 16:9 in SETTINGS.JSN, a ratio stock has too. The menu notes its defaults before it
  reads the file, so the reset ends at 3:2. The restarted board's own size is 3:2, where the saved 16:9 rests without
  effect, so the guide chooses 16:9 once more before the reset.
- `still_reset_recipe` applies a recipe. After the reset no recipe is in use, so its row reads --- as after a start,
  and the recipe is still on the card and in the list.
"""
from contextlib import contextmanager
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.fixtures import card_files

from decomp.mods.recipes.import_recipe import file_document
from emulator.viewer.xs10_311 import focal_nav as nav

from .stock_actions import answer_reset

IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
MODE_DIAL = 'M'
SAVE_WAIT = 4_000_000_000
RATIO_3_2, RATIO_16_9, RATIO_5_4 = 3 | 2 << 16, 16 | 9 << 16, 5 | 4 << 16      # image_aspect_ratio_t: width, height
# struct x70_settings_file: eight words, then x70_settings_io (state, status, handle, bytes, save_request, loads, saves)
IO, IO_LOADS, IO_SAVES = 32, 5, 6

# Row, in the order they are taken: (choice taken, the caption of the default, the mod variable, its value then, its default).
ROWS = {
    'ASPECT RATIO': ('5:4', '3:2', 'shape_aspect_ratio', RATIO_5_4, RATIO_3_2),
    'STRENGTH': ('WEAK', 'OFF', 'halation_strength', 1, 0),
    'AF MISS': ('BEFORE PRESS', 'STOCK', 'FM_AfMiss_position', 1, 0),
}
PAGES = {'STRENGTH': ('FILM EFFECTS', 'HALATION')}      # the pages from the tab to a row that is not on it
DEFAULT_ROWS = {label: row[1] for label, row in ROWS.items()}
SECTIONS = 'screen', 'halation', 'af_miss'

# SETTINGS.JSN of still_reset_card. Section: (its text, {mod variable: (value with it, default)}, its x70_settings_file).
STILL = {
    'screen': ({'aspect_ratio': {'width': 5, 'height': 4}, 'surround': 'line', 'framing_guideline': 'golden_ratio',
                'desqueeze': '1.33x', 'desqueeze_jpeg': False},
               {'shape_aspect_ratio': (RATIO_5_4, RATIO_3_2), 'shape_surround_view': (2, 0), 'shape_guide': (4, -1),
                'shape_desqueeze': (133, 0), 'shape_desqueeze_jpeg': (0, 1)}, 'shape_settings'),
    'matte': ({'value': 1}, {'FM_Matte_choice': (1, 0)}, 'matte_setting'),
    'film-borders': ({'borders': 'on', 'style': 'slide'}, {'borders_enabled': (1, 0), 'borders_style': (1, 0)},
                     'borders_settings'),
    'film-negative': ({'negative': 'on'}, {'negative_enabled': (1, 0)}, 'negative_settings'),
    'light-leaks': ({'leaks': 'strong', 'color': 'red', 'expired': 'on'},
                    {'light_leaks_level': (2, 0), 'light_leaks_color': (1, 0), 'light_leaks_expired': (1, 0)},
                    'light_leaks_settings'),
    'date-stamp': ({'on': 'on', 'style': 'white', 'format': 'time', 'corner': 'left'},
                   {'date_stamp_on': (1, 0), 'date_stamp_style': (1, 0), 'date_stamp_format': (3, 0),
                    'date_stamp_corner': (1, 0)}, 'date_stamp_settings'),
    'halation': ({'strength': 'medium', 'color': 'red', 'size': 'large'},
                 {'halation_strength': (2, 0), 'halation_color': (2, 0), 'halation_size': (2, 0)}, 'halation_settings'),
    'tone-effects': ({'vignette': 'medium', 'rolloff': 'strong', 'shadow': 'weak', 'shadow_hue': 'red',
                      'highlight': 'strong', 'highlight_hue': 'blue', 'balance': 1},
                     {'tone_vignette': (2, 0), 'tone_rolloff': (2, 0), 'tone_shadow': (1, 0), 'tone_shadow_hue': (0, 4),
                      'tone_highlight': (2, 0), 'tone_highlight_hue': (5, 1), 'tone_balance': (1, 0)},
                     'tone_effects_settings'),
    'smooth-skin': ({'level': 'weak'}, {'smooth_skin_level': (1, 0)}, 'smooth_skin_settings'),
    'snap_focus': ({'distance_m': 2, 'enabled': False}, {'snap_target': (2000, 1000), 'snap_enabled': (0, 1)},
                   'snap_settings'),
    'af_miss': ({'value': 1}, {'FM_AfMiss_position': (1, 0)}, 'af_miss_setting'),
    'hud-layout': ({'layout': 'Stock'}, {'hud_layout_phone': (0, 1)}, 'hud_layout_settings'),
    'recipe_exif': ({'enabled': False}, {'recipe_exif_enabled': (0, 1)}, 'recipe_exif_settings'),
    'highlight_meter': ({'level': 'high'}, {'highlight_gr_level': (1, 0)}, 'highlight_level_settings'),
    'interval_timer': ({'priority': 'on'}, {'FM_intervalTimer_priority': (1, 0)}, 'interval_timer_settings'),
    # slot2, slot3, grouped_filenames and on, a byte each
    'custom_settings_bkt': ({'slot2': 1, 'slot3': 2, 'on': True}, {'FM_customSettingsBkt': (0x01000201, 0)},
                            'FM_customSettingsBkt_settings'),
    # Choices the mods add to a list of stock's
    'stock_choices': ({'current': {'values': [{'setting': 'noise_reduction', 'value': 'luma_off'},
                                              {'setting': 'photometry', 'value': 'highlight'},
                                              {'setting': 'image_quality', 'value': 'ultra_fine'}]}},
                      {'nr_xp4_enabled': (1, 0), 'highlight_enabled': (1, 0), 'jpeg_max_enabled': (1, 0)},
                      'x70_stock_choice_settings'),
}
FIRST_RECIPE = 'FUJIMOD/RECIPES/AFIRST.JSN'
RECIPE, RECIPE_NAME = 'FUJIMOD/RECIPES/KEEPME.JSN', 'KEEP ME'
STAY = {
    # What SET-UP RESET takes back (set_up_reset.py)
    'zone_focus': ({'enabled': 'on', 'units': 'feet'}, {'zone_enabled': 1, 'zone_feet': 1}),
    'save_data': ({'date_folders': True, 'date_card_name': False, 'raw_crop_file': False},
                  {'save_data_date_folders': 1, 'save_data_date_card_name': 0, 'save_data_raw_crop_file': 0}),
    'eye_sensor_delay': ({'delay': 'off'}, {'FM_EyeSensorDelay_choice': 0}),
    'animations': ({'enabled': False}, {'menu_animations_enabled': 0}),
    'controls': ({'dial': {'version': 3, 'command_control': {'action': 'halation_color'},
                           'fn1_button': {'action': 'halation_strength'}}}, {}),
    'hide_films': ({'hidden': ['sepia']}, {}),
    'recipes': ({'c1': 'KEEPME.JSN'}, {}),
}
FILES = {
    saved_settings.SETTINGS: json.dumps({name: row[0] for name, row in (*STILL.items(), *STAY.items())}).encode(),
    RECIPE: json.dumps(file_document({'v': 1, 'name': RECIPE_NAME, 'film_simulation': 'Velvia', 'color': 1})).encode(),
}


def _io(camera, owner, field):
    # FM_CHOICE_SETTING's x70_settings_file is file-local.
    file = camera.symbols.get(owner) or nav.local_symbol(camera, owner)
    return int.from_bytes(camera.read(file + IO + 4 * field, 4), 'little', signed=True)


def _started(camera):
    camera.wait_until(lambda: _io(camera, 'shape_settings', IO_LOADS) >= 1, 'SETTINGS.JSN to be read',
                      seconds=30)
    camera.set_mode_dial(MODE_DIAL)


def _values(camera, names):
    return {name: nav.local_int(camera, name) if name == 'highlight_enabled' else nav.mod_int(camera, name)
            for name in names}


def _kept_choices(document):
    values = document.get('stock_choices', {}).get('current', {}).get('values', [])
    return [row for row in values if row.get('value')]


def _reset(camera, guide):
    record = camera.catalog.modes['record']
    answer_reset(camera, guide, 'STILL MENU RESET')
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                      'the shooting screen after the reset', seconds=10)


@contextmanager
def _list_of(camera, label):
    """The list with the row `label`, from the tab and back to it."""
    for page in PAGES.get(label, ()):
        nav.enter_group(camera, page)
    yield
    for _ in PAGES.get(label, ()):
        nav.leave_group(camera)


def _rows(camera, guide, text, labels=tuple(ROWS)):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
    shown = {}
    with guide.step(text):
        for label in labels:
            with _list_of(camera, label):
                shown |= nav.row_values(camera, [label])
    nav.close_page(camera)
    return shown


def _document(camera, done):
    """SETTINGS.JSN once `done(document)` holds."""
    camera.wait_until(lambda: isinstance(saved_settings.saved(camera), dict) and done(saved_settings.saved(camera)),
                      'SETTINGS.JSN to be saved', instruction_limit=SAVE_WAIT)
    return saved_settings.saved(camera)


@walkthrough("STILL MENU RESET puts the still menu's added rows back on the X-S10", role='test')
def still_reset_rows(camera, guide):
    _started(camera)
    defaults = {row[2]: row[4] for row in ROWS.values()}
    assert _values(camera, defaults) == defaults, _values(camera, defaults)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
    for label, (choice, _, variable, value, _) in ROWS.items():
        with _list_of(camera, label):
            with guide.step(f'Choose {label} > {choice}'):
                nav.choose_label(camera, label, choice)
            nav.wait_row_shows(camera, label, choice)
        assert nav.mod_int(camera, variable) == value, (label, nav.mod_int(camera, variable))
    nav.close_page(camera)
    _document(camera, lambda document: all(document.get(name) for name in SECTIONS))

    _reset(camera, guide)
    assert _values(camera, defaults) == defaults, _values(camera, defaults)
    shown = _rows(camera, guide, 'The rows after STILL MENU RESET')
    assert shown == DEFAULT_ROWS, shown
    # A section leaves its default out, or a choice names it as value 0.
    default = None, {}, {'value': 0}
    document = _document(camera, lambda document: all(document.get(name) in default for name in SECTIONS[1:]))
    assert document.get('screen', {}).get('aspect_ratio', {'width': 3, 'height': 2}) == {'width': 3, 'height': 2}

    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    _started(camera)
    assert _values(camera, defaults) == defaults, _values(camera, defaults)
    shown = _rows(camera, guide, 'ASPECT RATIO after the next start', ['ASPECT RATIO'])
    assert shown == {'ASPECT RATIO': '3:2'}, shown
    assert camera.focal_health().error == 0, camera.focal_health()


def _still(index):
    return {name: pair[index] for _, variables, _ in STILL.values() for name, pair in variables.items()}


def _stays(camera, document):
    for name, (section, variables) in STAY.items():
        assert document.get(name) == section, (name, document.get(name))
        assert _values(camera, variables) == variables, (name, _values(camera, variables))
    assert camera.card_file(RECIPE) == FILES[RECIPE]


@card_files(FILES)
@walkthrough("STILL MENU RESET with every setting of the mods chosen, and what must stay, on the X-S10", role='test')
def still_reset_card(camera, guide):
    _started(camera)
    camera.wait_until(lambda: _values(camera, _still(0)) == _still(0), 'the settings of the SD card', seconds=30)
    _stays(camera, saved_settings.saved(camera))
    saves = {owner: _io(camera, owner, IO_SAVES) for _, _, owner in STILL.values()}
    start = camera.board.instructions
    _reset(camera, guide)
    print('STILL RESET instructions to the shooting screen', camera.board.instructions - start, flush=True)
    values = _values(camera, _still(1))
    assert values == _still(1), {name: value for name, value in values.items() if value != _still(1)[name]}
    # A write counts for all its sections at once: with the first one written, all of them are.
    def written():
        return {name: _io(camera, owner, IO_SAVES) - saves[owner] for name, (_, _, owner) in STILL.items()}
    camera.wait_until(lambda: any(written().values()), 'SETTINGS.JSN to be written', instruction_limit=SAVE_WAIT)
    assert set(written().values()) == {1}, written()
    document = _document(camera, lambda document: True)
    print('STILL RESET document', json.dumps(document), flush=True)
    # Some sections name their defaults, others leave them out: no key keeps what the card had.
    kept = [(name, key) for name, (section, _, _) in STILL.items() for key, value in section.items()
            if document.get(name, {}).get(key) == value]
    assert not kept and not _kept_choices(document), (kept, document)
    assert set(written().values()) == {1}, written()
    _stays(camera, document)

    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    _started(camera)
    values = _values(camera, _still(1))
    assert values == _still(1), {name: value for name, value in values.items() if value != _still(1)[name]}
    _stays(camera, saved_settings.saved(camera))
    assert camera.focal_health().error == 0, camera.focal_health()


@walkthrough('STILL MENU RESET after a start with ASPECT RATIO at 16:9 on the X-S10', role='test')
def still_reset_ratio(camera, guide):
    _started(camera)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
    with guide.step('Choose ASPECT RATIO 16:9'):
        nav.choose_label(camera, 'ASPECT RATIO', '16:9')
    nav.close_page(camera)
    _document(camera, lambda document: document.get('screen', {}).get('aspect_ratio') == {'width': 16, 'height': 9})
    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    _started(camera)
    camera.wait_until(lambda: nav.mod_int(camera, 'shape_aspect_ratio') == RATIO_16_9, 'the saved ratio', seconds=30)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
    with guide.step('Choose ASPECT RATIO 16:9 again'):
        nav.choose_label(camera, 'ASPECT RATIO', '16:9')
    nav.close_page(camera)
    _reset(camera, guide)
    assert nav.mod_int(camera, 'shape_aspect_ratio') == RATIO_3_2, nav.mod_int(camera, 'shape_aspect_ratio')
    assert _rows(camera, guide, 'ASPECT RATIO after STILL MENU RESET', ['ASPECT RATIO']) == {'ASPECT RATIO': '3:2'}


def _recipe_row(camera, guide, text):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
    with guide.step(text):
        shown = nav.row_values(camera, ['RECIPES'])['RECIPES']
    nav.open_picker(camera, 'RECIPES')
    listed = nav.picker_choices(camera)
    return shown, listed


@card_files({RECIPE: FILES[RECIPE], FIRST_RECIPE: FILES[RECIPE].replace(RECIPE_NAME.encode(), b'FIRST')})
@walkthrough('STILL MENU RESET leaves no recipe in use and every recipe on the card on the X-S10', role='test')
def still_reset_recipe(camera, guide):
    _started(camera)
    shown, listed = _recipe_row(camera, guide, 'RECIPES at the start')
    assert shown == '---' and listed == ['FIRST', RECIPE_NAME], (shown, listed)
    with guide.step(f'Choose {RECIPE_NAME}'):
        nav.apply_choice(camera, listed.index(RECIPE_NAME))
    nav.wait_row_shows(camera, 'RECIPES', RECIPE_NAME)
    nav.close_page(camera)
    _reset(camera, guide)
    after = _recipe_row(camera, guide, 'RECIPES after STILL MENU RESET')
    assert after == (shown, listed), after
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the list closed')
    nav.close_page(camera)
    assert camera.card_file(RECIPE) == FILES[RECIPE]
    assert camera.focal_health().error == 0, camera.focal_health()
