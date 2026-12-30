"""A recipe file holding HIGHLIGHT -0.5, SHADOW +3.5, COLOR +4, SHARPNESS -4 and
HIGH ISO NR -4 shows the first three on
its page, applies them (not their clamped stock values) when loaded, processes
a photograph with them, and saves them back as the same numbers."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.target import built
from tools.walkthroughs.stock_settings import offset

from tools.walkthroughs.text_entry import shown_texts
from decomp.mods.recipes.walkthroughs._fixtures import document, files, filename
from decomp.mods.recipes.walkthroughs._helpers import (action, choose_item, on_page, open_favorite,
                                                       open_root, status, wait_card)

from ._values import diagnostics, expected_latch, latched, selected

TONES = dict(highlight=-0.5, shadow=3.5, color=4)
# No step exists below -2 for these: the file keeps the number, the camera applies -2.
LOW = dict(sharpness=-4, high_iso_nr=-4)
SHOWN = dict(color='+4', highlight='-0.5', shadow='+3.5')
# EDIT/CHECK value rows (recipes_fields: ISO, DR, FILM, WB, WB SHIFT R,
# WB SHIFT B, COLOR, SHARPNESS, HIGHLIGHT, SHADOW); a row draws only while
# on screen.
ROWS = dict(color=6, highlight=8, shadow=9)


def card():
    result = files(7)
    result['FUJIMOD/CSETTING/' + filename(0)] = json.dumps(
        document(0, **TONES, **LOW), separators=(',', ':')).encode('ascii')
    return result


def load_recipe(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    if status(camera)['current'] >= 0:
        action(camera, guide, 'recipes_root_unselect')
        camera.wait_until(lambda: status(camera)['current'] == -1, 'CURRENT cleared', seconds=10)
    open_favorite(camera, guide, 1)
    action(camera, guide, 'recipes_setting_edit')
    camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)
    for name, row in ROWS.items():
        choose_item(camera, f'recipes_edit_row_{row}')
        with guide.step(f'{name.upper()} reads {SHOWN[name]} on the recipe page'):
            try:
                camera.wait_until(lambda: SHOWN[name] in shown_texts(camera), name + ' on the page')
            except TimeoutError:
                raise AssertionError((name, camera.menu()['selected_item'], shown_texts(camera)))
    camera.press('back')
    camera.wait_until(lambda: on_page(camera, 'recipes_setting_page'), 'setting page', seconds=10)
    action(camera, guide, 'recipes_setting_select')
    wait_card(camera)
    camera.return_to_shooting()
    with guide.step('HIGHLIGHT -0.5, SHADOW +3.5 and COLOR +4 are applied'):
        assert tuple(selected(camera, axis) for axis in range(3)) == tuple(TONES.values())
    with guide.step('SHARPNESS -4 and HIGH ISO NR -4 apply -2'):
        base = camera.symbols['ui_input_settings']
        assert (camera.word(base + offset(camera, 'sharpness')),
                camera.word(base + offset(camera, 'noise_reduction'))) == (0, 0)
    photo = camera.take_photo()
    with guide.step('The photograph is processed with them'):
        assert latched(camera) == expected_latch(*TONES.values()), diagnostics(camera)
        words = guide.report['capture_still_registers'][-1][0]
        assert any(words.get(hex(0xfff44104 + 4 * i), 0) for i in range(11)), words
    camera.enter_playback(photo)
    camera.half_press_shutter()
    camera.return_to_shooting()


# The recipes mod is not built for every body (the X-E2S).
if built('recipes'):
    load_recipe = card_files(card())(walkthrough('Load a recipe with half-step and COLOR +4 tones')(load_recipe))
else:
    del load_recipe
