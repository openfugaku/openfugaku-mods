"""D RANGE PRIORITY and a custom setting's own DR and tones.

SETTING CONTROL decides who wins. FROM CUSTOM SETTING (the default): the
priority is part of the custom setting, so selecting one sets it, to OFF when
the file does not name it. GLOBAL: custom settings never touch the priority,
and an active one keeps holding DR and the tones over the file's values."""
from tools.walkthroughs.card_json import card_json
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from decomp.mods.recipes.walkthroughs._fixtures import document, files, filename
from decomp.mods.recipes.walkthroughs._helpers import (
    action, current_file, open_favorite, open_root, status, wait_card,
)
from .priority import choose, choose_open, locks, stock
from tools.walkthroughs.applicability import needs_built


CARD = files(7)
SETTINGS = card_json(CARD['FUJIMOD/SETTINGS.JSN'])
SETTINGS['recipes']['current'] = ''
SETTINGS['d_range_priority'] = {'mode': 0, 'saved_dr': 0, 'saved_highlight': 0, 'saved_shadow': 0}
CARD['FUJIMOD/SETTINGS.JSN'] = json.dumps(SETTINGS, separators=(',', ':')).encode('ascii')
BASELINE = document(0, dynamic_range='dr100', highlight=1, shadow=-1, iso=800)
CARD['FUJIMOD/CSETTING/' + filename(0)] = json.dumps(BASELINE).encode('ascii')
CONFLICT = document(2, dynamic_range='dr100', highlight=2, shadow=2, iso=800)
CARD['FUJIMOD/CSETTING/' + filename(2)] = json.dumps(CONFLICT).encode('ascii')
PRIORITY = document(3, dynamic_range='dr100', highlight=2, shadow=2, iso=800, d_range_priority='weak')
CARD['FUJIMOD/CSETTING/' + filename(3)] = json.dumps(PRIORITY).encode('ascii')
# The same SD card with D RANGE PRIORITY set GLOBAL in SETTING CONTROL.
GLOBAL_CARD = dict(CARD)
GLOBAL_SETTINGS = card_json(json.dumps(SETTINGS))
GLOBAL_SETTINGS['setting_control'] = {'d_range_priority': 'global'}
GLOBAL_CARD['FUJIMOD/SETTINGS.JSN'] = json.dumps(GLOBAL_SETTINGS, separators=(',', ':')).encode('ascii')


def load(camera, guide, slot, file):
    open_root(camera, guide)
    if status(camera)['current'] >= 0:
        action(camera, guide, 'recipes_root_unselect')
        camera.wait_until(lambda: status(camera)['current'] == -1, 'CURRENT cleared', seconds=10)
    open_favorite(camera, guide, slot)
    action(camera, guide, 'recipes_setting_select')
    # Read the completion marker, without a setting change or menu transition
    # that could hide a missed reload notification by triggering the observer.
    camera.wait_until(
        lambda: bytes(camera.board.read_memory(camera.symbols['recipes_loaded_file'], 13, 0))
        .split(b'\0', 1)[0].decode('ascii') == file,
        'recipe applied', seconds=30)
    camera.return_to_shooting()


@needs_built('recipes')
@card_files(CARD)
@walkthrough('Load the baseline recipe for the priority conflict')
def conflict_ready(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    load(camera, guide, 1, filename(0))
    with guide.step('User settings: DR100, H +1, S -1'):
        assert current_file(camera) == filename(0)
        assert stock(camera) == (1, 1, 3), stock(camera)


@needs_built('recipes')
@card_files(CARD)
@walkthrough('Selecting a custom setting without a priority turns D RANGE PRIORITY off',
             start_from=conflict_ready)
def recall_turns_priority_off(camera, guide):
    choose(camera, guide, 3)
    assert stock(camera) == (3, 4, 4)
    load(camera, guide, 3, filename(2))
    with guide.step('The custom setting has no priority: OFF, with its own DR100, H +2 and S +2'):
        assert camera.word('d_range_priority') == 0
        assert stock(camera) == (1, 0, 0), stock(camera)
    locks(camera, guide, False)


@needs_built('recipes')
@card_files(CARD)
@walkthrough('Selecting a custom setting with a priority selects it over its own DR and tones',
             start_from=conflict_ready)
def recall_selects_priority(camera, guide):
    load(camera, guide, 4, filename(3))
    with guide.step('WEAK is on and holds DR200 and the soft tones'):
        assert camera.word('d_range_priority') == 2
        assert stock(camera) == (2, 4, 4), stock(camera)
    locks(camera, guide, True)
    choose_open(camera, guide, 0)
    with guide.step("OFF returns to the custom setting's own DR100, H +2 and S +2"):
        assert stock(camera) == (1, 0, 0), stock(camera)
    locks(camera, guide, False, opened=True)


@needs_built('recipes')
@card_files(GLOBAL_CARD)
@walkthrough('Load the baseline recipe with D RANGE PRIORITY set GLOBAL')
def global_ready(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    load(camera, guide, 1, filename(0))
    with guide.step('User settings: DR100, H +1, S -1'):
        assert current_file(camera) == filename(0)
        assert stock(camera) == (1, 1, 3), stock(camera)


@needs_built('recipes')
@card_files(GLOBAL_CARD)
@walkthrough('GLOBAL: active priority survives conflicting recipe DR and tone values',
             start_from=global_ready)
def conflict(camera, guide):
    original = stock(camera)
    choose(camera, guide, 3)
    assert stock(camera) == (3, 4, 4)
    load(camera, guide, 3, filename(2))
    assert stock(camera) == (3, 4, 4), stock(camera)
    assert camera.word('d_range_priority') == 3
    with guide.step('STRONG remains applied after the recipe load'):
        assert stock(camera) == (3, 4, 4)
    locks(camera, guide, True)
    choose_open(camera, guide, 0)
    # OFF keeps the pre-priority snapshot, not the conflicting recipe values.
    assert stock(camera) == original, (stock(camera), original)
    with guide.step('OFF restores the original DR and tones after a recipe'):
        assert stock(camera) == original
    locks(camera, guide, False, opened=True)
