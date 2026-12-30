"""Show every binding row, choose a position control's FUNCTION, and bind a mod action."""
import json
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.binding_indicator import indicator
from tools.walkthroughs.screens import checked_screens
from ._catalog import CONTROLS, FIRMWARE, fixture
from .controls import ACTIONS, choose, saved_control_action
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.menu_labels import new_style, open_row
from tools.walkthroughs.navigation import select_value
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from decomp.mods.recipes.import_recipe import file_document
from decomp.mods.controls.walkthroughs._menu import control_label, function_path, position_label

PROFILE = StockInputs(FIRMWARE)
ROWS = ['bindings_row_' + control['id'] for control in CONTROLS]
# assign_iso compares notches 1 and 3; the X-T10's AUTO lever has only two.
POSITION = next(control['id'] for control in CONTROLS
                if control['kind'] == 'position' and len(control['notches']) >= 3)
TURNING, DIAL = next((control['id'], control.get('control_id', control['id']))
                     for control in CONTROLS if control['kind'] == 'turning')
ISO_INDEX = next(index for index, action in enumerate(ACTIONS, 1) if action['id'] == 'iso')
ISO = ACTIONS[ISO_INDEX - 1]


@card_files(fixture(ACTIONS[0]['id']))
@walkthrough('View each control row, then choose ISO as a position control function',
             role='test', feature='unlocked_controls')
def function(camera, guide):
    camera.return_to_shooting()
    for row in ROWS:
        declaration = camera.inventory.items[camera.symbols[row]]
        with guide.step('View ' + declaration['label_text']):
            camera.select_menu_item(row)
    # The heading sits above the first row; the X-E2S page opens scrolled past it.
    camera.select_menu_item(ROWS[0])
    camera.press('up', navigation=True)
    with guide.step('View ' + camera.inventory.items[camera.symbols['bindings_unlocked_heading']]['label_text']):
        pass
    expected = {('row', camera.inventory.items[camera.symbols[name]]['identity'], 0)
                for name in ('bindings_unlocked_heading', *ROWS)}
    observed = checked_screens(guide.report, camera.inventory.screen_requirements)
    assert expected <= observed, 'Binding rows were not illustrated: ' + str(sorted(expected - observed))
    assign_iso(camera, guide, POSITION)


def assign_iso(camera, guide, identifier):
    row = 'bindings_row_' + identifier
    field = 'bindings_action_row'
    label = control_label(camera, row)
    if new_style(camera):
        open_row(camera, *function_path(camera, row))
        with guide.step(f'Choose ISO for {label}'):
            select_value(camera, ISO_INDEX)
        camera.press('menu')
    else:
        camera.open_menu_item(row)
        assert camera.menu()['pointer'] == camera._nodes()[camera.symbols['bindings_control_page']]
        choose(camera, guide, field, ISO_INDEX, 'Choose ' + ISO['label'])

    def verify(camera, guide):
        camera.return_to_shooting()
        camera.wait_until(lambda: saved_control_action(camera, identifier, ISO['id']),
                          'native position control function save', seconds=10)
        camera.move_position(identifier, PROFILE.catalog_position(identifier, 1))
        keys = []
        for notch in (0, 2):
            applied = camera.word('fujimod_binding_actions_applied')
            position = position_label(camera, identifier, notch)
            with guide.step(f'Move {label} to {position} to set ISO'):
                camera.move_position(identifier, PROFILE.catalog_position(identifier, notch))
                camera.wait_until(lambda: camera.word('fujimod_binding_actions_applied') == applied + 1,
                                  'native ISO position application')
                keys.append(indicator(camera, ISO).key)
        assert keys[0] != keys[1], keys
    camera.verify_option(field, ISO_INDEX, verify)


def position_control_hero(identifier):
    @card_files(fixture(ACTIONS[0]['id']))
    @walkthrough('Assign ISO to ' + identifier.replace('_', ' ').upper(), role='hero',
                 feature='unlocked_controls', hero=ref(menu='bindings_row_' + identifier))
    def apply(camera, guide):
        assign_iso(camera, guide, identifier)

    apply.walkthrough_factory = True
    return apply


if FIRMWARE in ('xe2-411', 'xe2s-111'):
    for _control in CONTROLS:
        if _control['kind'] == 'position':
            _identifier = _control['id']
            globals()['assign_' + _identifier] = position_control_hero(_identifier)


def _recipe_card():
    """Seven pinned recipes, with the turning control on a stock action."""
    films = ('Provia', 'Velvia', 'Astia', 'Classic Chrome', 'Pro Neg. Hi', 'Pro Neg. Std', 'Monochrome STD')
    files = {}
    for index, film in enumerate(films):
        files[f'FUJIMOD/RECIPES/REC{index:05d}.JSN'] = json.dumps(
            file_document({'v': 1, 'name': f'Recipe {index + 1:02d}', 'author': 'Walkthrough fixture',
             'description': f'Card recipe {index + 1:02d}', 'film_simulation': film,
             'iso': (200, 400, 800)[index % 3], 'dynamic_range': 'dr100', 'white_balance': 'auto',
             'white_balance_red': 0, 'white_balance_blue': 0, 'highlight': 0, 'shadow': 0, 'color': 0,
             'sharpness': 0, 'high_iso_nr': 0}), separators=(',', ':')).encode('ascii')
    slots = {f'c{slot}': f'REC{slot - 1:05d}.JSN' for slot in range(1, 8)}
    slots['active'] = 0
    files['FUJIMOD/SETTINGS.JSN'] = json.dumps({'recipes': slots, 'controls': {'dial': {
        'version': 3, TURNING: {'action': ACTIONS[0]['id']}}}}).encode('ascii')
    return files


def _recipes_ready(camera):
    busy, ready = struct.unpack('<2i', camera.board.read_memory(camera.symbols['recipes_status'], 8, 0))
    return ready and not busy


@needs_built('recipes')
@card_files(_recipe_card())
@walkthrough('Bind RECIPES to the command dial and turn it to the next recipe',
             role='test', feature='unlocked_controls')
def select_recipe(camera, guide):
    row = 'bindings_row_' + TURNING
    choices = camera.inventory.binding_choices[camera.symbols['bindings_action_row']]
    # Compiled picker order: DEFAULT, the native actions, then built mod actions.
    index = 1 + len(choices['native_owners']) + next(
        i for i, action in enumerate(choices['mod_actions']) if action['name'] == 'select_recipe')
    camera.return_to_shooting()
    choose(camera, guide, row, index, 'Choose RECIPES')

    def verify(camera, guide):
        camera.return_to_shooting()
        camera.wait_until(lambda: saved_control_action(camera, TURNING, 'select_recipe'),
                          'recipe selection binding save', seconds=10)
        camera.wait_until(lambda: _recipes_ready(camera), 'recipe card cache', seconds=15)
        before = camera.word('recipes_recall_value')
        requests = camera.word('recipes_menu_load_requests')
        applied = camera.word('fujimod_binding_actions_applied')
        with guide.step(f'Turn the {TURNING.replace("_", " ")}: it selects the next recipe'):
            camera.turn_control(DIAL, 1)
            camera.wait_until(lambda: camera.word('fujimod_binding_actions_applied') == applied + 1
                              and camera.word('recipes_recall_value') != before,
                              'recipe selection by the turning control')
            camera.wait_until(lambda: _recipes_ready(camera), 'selected recipe load', seconds=15)
            assert camera.word('recipes_menu_load_requests') > requests
    camera.verify_option(row, index, verify)
