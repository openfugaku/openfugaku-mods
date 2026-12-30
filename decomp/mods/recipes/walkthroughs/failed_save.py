"""The SD card refuses a save: the camera says so and the old file stays."""
import json

from fujimod.walkthroughs import walkthrough
from decomp.mods.recipes.import_recipe import file_value
from decomp.mods.recipes.tests.card_sectors import first_file_sector
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.card_json import card_json
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.menu_frames import gl_modal

from ._fixtures import WRITABLE_CARD, filename
from ._helpers import (choose_item, choose_row, on_page, open_edit_row, open_favorite, open_root, page_action,
                       saved_auto_update, status, wait_card)

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
REFUSED = 1000  # more attempts than a save makes


def _refuse_writes(camera, sector_of, occurrences):
    """Data CRC errors on the next writes to one sector."""
    card = CardFiles.for_board(camera.board)
    camera.board.native.card_data_fault(card.name, json.dumps(dict(
        direction='write', sector=sector_of(card.medium()), after_sectors=0, occurrences=occurrences)))
    return card


def _notice(camera):
    """The text of the notice on the screen, or None."""
    modal = gl_modal(camera)
    if modal is not None:
        return modal['text'] if modal['dialog'] == 'notice' else None
    state = camera.symbols['x70_dialog_message_state']
    if not camera.word(state):
        return None
    return bytes(camera.board.read_memory(camera.word(state + 12), 28, 0)).split(b'\0')[0].decode('ascii')


def _reported(camera, guide, text):
    """The notice shows with no key pressed, and one press closes it."""
    with guide.step(f'The camera shows {text}'):
        camera.wait_until(lambda: _notice(camera) == text and camera.render_probe()['ui_idle'],
                          f'{text} shown', seconds=30)
    with guide.step(f'Close {text}'):
        camera.press('menu')
        camera.wait_until(lambda: _notice(camera) != text and camera.render_probe()['ui_idle'],
                          f'{text} closed', seconds=10)


def _choose_sharpness(camera, guide, choice):
    open_root(camera, guide)
    open_favorite(camera, guide, 1)
    page_action(camera, guide, 'recipes_setting_edit')
    camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)
    with guide.step('Change SHARPNESS'):
        open_edit_row(camera, 7)
        choose_row(camera, choice)
        camera.press('menu')


@card_files(WRITABLE_CARD)
@walkthrough('A recipe the SD card refuses keeps its old file and shows FILE ERROR', role='test')
def recipe_refused(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    path = 'FUJIMOD/CSETTING/' + filename(0)
    before = camera.card_file(path)
    card = _refuse_writes(camera, lambda medium: first_file_sector(medium, '/' + path), REFUSED)
    _choose_sharpness(camera, guide, 0)
    _reported(camera, guide, 'FILE ERROR')
    with guide.step('The file holds the old recipe'):
        assert card.state()['fault_history'], 'no write was refused'
        assert status(camera)['result'] == -4, status(camera)
        assert camera.card_file(path) == before


@card_files(WRITABLE_CARD)
@walkthrough('A recipe the SD card refuses once is saved', role='test')
def recipe_refused_once(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    path = 'FUJIMOD/CSETTING/' + filename(0)
    card = _refuse_writes(camera, lambda medium: first_file_sector(medium, '/' + path), 4)  # stock's first attempt and its three retries
    _choose_sharpness(camera, guide, 0)
    with guide.step('The file holds the new value'):
        camera.wait_until(lambda: len(card.state()['fault_history']) == 4, 'the write was refused', seconds=30)
        wait_card(camera)
        assert file_value(card_json(camera.card_file(path)), 'sharpness') == 2


@card_files(WRITABLE_CARD)
@walkthrough('Settings the SD card refuses show SETTINGS NOT SAVED, and a later save has them', role='test')
def settings_refused(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    def switch(value):
        choose_item(camera, 'recipes_root_auto')
        camera.press('menu')
        camera.wait_until(lambda: camera.word(camera.symbols['recipes_auto_update']) == value,
                          'AUTO-UPDATE CURRENT chosen', seconds=10)
    open_root(camera, guide)
    switch(1)
    camera.wait_until(lambda: saved_auto_update(camera) is True, 'AUTO-UPDATE CURRENT saved', seconds=30)
    before = camera.card_file(SETTINGS)
    # The last sector: the ones before it take the new text, and get the old one back.
    last = (len(before) - 1) // 512
    card = _refuse_writes(camera, lambda medium: first_file_sector(medium, '/' + SETTINGS) + last, REFUSED)
    switch(0)
    _reported(camera, guide, 'SETTINGS NOT SAVED')
    with guide.step('The file holds the old settings'):
        assert card.state()['fault_history'], 'no write was refused'
        assert camera.card_file(SETTINGS) == before
    camera.board.native.card_clear_data_faults(card.name)
    switch(1)
    switch(0)
    camera.wait_until(lambda: saved_auto_update(camera) is False, 'AUTO-UPDATE CURRENT saved later', seconds=60)
