"""A recipe saved with NR OFF names it on its page and restores it on load;
an edited or copied recipe saves and applies the same NR value."""
from tools.walkthroughs.card_json import card_json
from io import BytesIO
import json
import struct

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD, document, filename
from decomp.mods.recipes.walkthroughs._helpers import (action, assigned_file, choose_item,
                                                       choose_row, current_file, menu_item_key, on_page,
                                                       open_root, status, wait_card)
from tools.walkthroughs.text_entry import accept, drawn_texts, shown_texts
from ._engine import nr_field, SETTING, assert_mod_level, assert_still_engine
from .shooting_menu import choose, declare_lens

OFF_KEY, OFF_OPTION, ZERO_KEY, PLUS_TWO = 9, 8, 2, 4
# Fujifilm MakerNote NoiseReduction: 0x100 is +2.
HIGH_ISO_NR_TAG, HIGH_ISO_NR_PLUS_TWO = 0x100e, 0x100


def _settings_without_slot(slot):
    settings = card_json(WRITABLE_CARD['FUJIMOD/SETTINGS.JSN'])
    settings['recipes'].pop(f'c{slot}', None)
    return {**WRITABLE_CARD, 'FUJIMOD/SETTINGS.JSN': json.dumps(settings, separators=(',', ':')).encode('ascii')}


CARD = _settings_without_slot(4)
STOCK_CARD = {**CARD, 'FUJIMOD/SETTINGS.JSN': json.dumps({
    **card_json(CARD['FUJIMOD/SETTINGS.JSN']),
    'menu': {'style': 'stock'},
}).encode('ascii')}


def _off_document(index):
    return document(index, high_iso_nr=-2,
                    stock_choices={'values': [{'setting': 'noise_reduction', 'value': 'off'}]})


# C4 holds an NR OFF recipe to edit; the guide's subject is the edit and save.
EDIT_CARD = {**STOCK_CARD, 'FUJIMOD/SETTINGS.JSN': json.dumps({
    **card_json(WRITABLE_CARD['FUJIMOD/SETTINGS.JSN']),
    'menu': {'style': 'stock'},
}).encode('ascii'), 'FUJIMOD/CSETTING/' + filename(3): json.dumps(
    _off_document(3), separators=(',', ':')).encode('ascii')}


def maker_short_tags(exif):
    maker = exif.get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'Captured file lacks native Fuji MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    assert offset <= len(maker) - 2
    count = struct.unpack_from('<H', maker, offset)[0]
    assert count <= 512 and offset + 2 + count * 12 <= len(maker)
    result = {}
    for index in range(count):
        tag, kind, length, value = struct.unpack_from('<HHII', maker, offset + 2 + index * 12)
        if kind == 3 and length == 1:
            result[tag] = value & 0xffff
    return result


def _wait_saved(camera):
    base = camera.symbols['recipes_status']
    camera.wait_until(lambda: camera.word(base + 4) and not camera.word(base), 'recipe SD operation', seconds=60)
    assert camera.word(base + 8) == 0, ('recipe operation failed', camera.word(base + 8))


def _loaded_file(camera):
    return bytes(camera.board.read_memory(camera.symbols['recipes_loaded_file'], 13, 0)).split(b'\0', 1)[0].decode()


def _open_slot(camera, guide, slot):
    open_root(camera, guide)
    favorite = menu_item_key(camera, f'recipes_root_c{slot}')
    with guide.step(f'Choose C{slot}'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == favorite, 20)
        camera.press('menu')
    camera.wait_until(lambda: on_page(camera, 'recipes_setting_page'), 'custom setting page drawn', seconds=10)


def _select_slot(camera, guide, slot):
    open_root(camera, guide)
    target = assigned_file(camera, slot)
    if status(camera)['current'] >= 0:
        action(camera, guide, 'recipes_root_unselect')
        camera.wait_until(lambda: status(camera)['current'] == -1, 'CURRENT cleared', seconds=10)
    favorite = menu_item_key(camera, f'recipes_root_c{slot}')
    with guide.step(f'Choose C{slot}'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == favorite, 20)
        camera.press('menu')
    camera.wait_until(lambda: on_page(camera, 'recipes_setting_page'), 'custom setting page drawn', seconds=10)
    action(camera, guide, 'recipes_setting_select')
    camera.wait_until(lambda: current_file(camera) == target, 'selected recipe applied', seconds=30)
    wait_card(camera)
    camera.return_to_shooting()


def _show_nr_row(camera, guide):
    choose_item(camera, 'recipes_setting_edit')
    camera.press('menu')
    camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)
    choose_item(camera, 'recipes_edit_row_10')   # NR after the WB SHIFT B row
    with guide.step('View NOISE REDUCTION in the recipe'):
        camera.capture()
        assert camera.menu()['selected_item']['index'] == 10
        texts = drawn_texts(camera)
        assert 'OFF' in texts, texts
        guide.report['recipe_row_value'] = texts


@card_files(STOCK_CARD)
@walkthrough('Save NR OFF in a recipe and load it')
def recipe(camera, guide):
    wait_card(camera, count=7)
    camera.set_focus_mode('mf')
    choose(camera, guide, OFF_KEY, 'NR OFF')

    saved_file = []

    def saved(camera, guide):
        camera.return_to_shooting()
        open_root(camera, guide)
        action(camera, guide, 'recipes_root_save_new')
        with guide.step('Choose C4'):
            choose_row(camera, 4)
        camera.press('menu')
        with guide.step('Accept the new recipe name'):
            accept(camera)
        _wait_saved(camera)
        file = _loaded_file(camera)
        saved = card_json(camera.card_file('FUJIMOD/CSETTING/' + file))
        assert {'setting': 'noise_reduction', 'value': 'off'}.items() <= next(
            item for item in saved['stock_choices']['values'] if item['setting'] == 'noise_reduction').items(), saved
        camera.return_to_shooting()
        _open_slot(camera, guide, 4)
        _show_nr_row(camera, guide)
        saved_file.append(4)
        camera.return_to_shooting()
    camera.verify_option(SETTING, OFF_OPTION, saved)

    choose(camera, guide, ZERO_KEY, '0')
    camera.return_to_shooting()
    assert camera.word(camera.symbols['ui_input_settings'] + nr_field(camera)) == ZERO_KEY
    assert camera.word(camera.symbols['noise_reduction_enabled']) == 0
    _select_slot(camera, guide, saved_file[0])
    with guide.step('NR OFF is restored from the recipe'):
        assert_mod_level(camera, OFF_KEY, 'NR OFF')


def _create_off_recipe(camera, guide):
    """Choose NR OFF and save the current settings as a new, loaded recipe."""
    choose(camera, guide, OFF_KEY, 'NR OFF')
    camera.return_to_shooting()
    open_root(camera, guide)
    action(camera, guide, 'recipes_root_save_new')
    with guide.step('Choose C4'):
        choose_row(camera, 4)
    camera.press('menu')
    with guide.step('Accept the new recipe name'):
        accept(camera)
    _wait_saved(camera)
    return _loaded_file(camera)


def _named_nr(saved):
    return [item for item in saved.get('stock_choices', {}).get('values', [])
            if item['setting'] == 'noise_reduction' and 'value' in item]


def _stock_level(camera, key):
    return (camera.word(camera.symbols['ui_input_settings'] + nr_field(camera)) == key
            and camera.word(camera.symbols['noise_reduction_enabled']) == 0)


@card_files(EDIT_CARD)
@walkthrough('Edit an NR OFF recipe to NR +2, save it and shoot')
def edit_off_recipe(camera, guide):
    wait_card(camera, count=7)
    camera.set_focus_mode('mf')
    path = 'FUJIMOD/CSETTING/' + filename(3)
    _select_slot(camera, guide, 4)
    with guide.step('C4 starts at NR OFF'):
        assert_mod_level(camera, OFF_KEY, 'NR OFF')
    choose(camera, guide, PLUS_TWO, '+2')
    camera.return_to_shooting()
    _open_slot(camera, guide, 4)
    action(camera, guide, 'recipes_setting_save_changes')
    wait_card(camera)
    saved = card_json(camera.card_file(path))
    with guide.step('View the saved NR +2 recipe'):
        assert saved['noise_reduction'] == 2 and not _named_nr(saved), saved
    camera.return_to_shooting()
    # SAVE THE CHANGES captures the live NR +2 into the current recipe.
    with guide.step('NR +2 is applied in REC'):
        assert _stock_level(camera, PLUS_TWO)
    declare_lens(camera)
    photo = camera.take_photo()
    with guide.step('Save the NR +2 photograph'):
        assert _stock_level(camera, PLUS_TWO)
        with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
            assert maker_short_tags(image.getexif()).get(HIGH_ISO_NR_TAG) == HIGH_ISO_NR_PLUS_TWO
    camera.enter_playback(photo)
    camera.half_press_shutter()
    camera.return_to_shooting()
    # Loading the recipe again applies the same saved value.
    choose(camera, guide, OFF_KEY, 'NR OFF')
    camera.return_to_shooting()
    _select_slot(camera, guide, 4)
    with guide.step('Loading the recipe restores NR +2'):
        assert _stock_level(camera, PLUS_TWO)


@card_files(STOCK_CARD)
@walkthrough('Copy an NR OFF recipe into a favorite')
def copy_off_recipe(camera, guide):
    wait_card(camera, count=7)
    camera.set_focus_mode('mf')
    file = _create_off_recipe(camera, guide)
    camera.return_to_shooting()
    _open_slot(camera, guide, 4)
    action(camera, guide, 'recipes_setting_copy')
    with guide.step('Choose C3'):
        choose_row(camera, 3)
        camera.press('menu')
    with guide.step('REPLACE? asks first'):
        # recipes/menu.c: x70_dialog_confirm2 draws REPLACE? over the replaced recipe's name.
        texts = shown_texts(camera)
        assert any(text.split('\n')[0] == 'REPLACE?' for text in texts), texts
    with guide.step('Choose OK'):
        camera.press('up')
        camera.press('menu')
    wait_card(camera, count=9)
    copied = assigned_file(camera, 3)
    saved = card_json(camera.card_file('FUJIMOD/CSETTING/' + copied))
    with guide.step('View the copied NR OFF recipe'):
        assert {'setting': 'noise_reduction', 'value': 'off'}.items() <= _named_nr(saved)[0].items(), saved
    camera.return_to_shooting()
    _select_slot(camera, guide, 1)
    with guide.step('The loaded recipe has stock NR 0'):
        assert _stock_level(camera, ZERO_KEY)
    _select_slot(camera, guide, 3)
    with guide.step('NR OFF is applied in REC'):
        assert_mod_level(camera, OFF_KEY, 'NR OFF')
    declare_lens(camera)
    photo = camera.take_photo()
    with guide.step('Save the NR OFF photograph'):
        assert_still_engine(camera, OFF_KEY, 'NR OFF')
    camera.enter_playback(photo)
    camera.half_press_shutter()
    camera.return_to_shooting()
