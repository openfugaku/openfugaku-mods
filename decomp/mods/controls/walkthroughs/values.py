"""Save one native choice in every position row of the shared value catalog."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from ._menu import (
    apply_option, new_style, open_picker, position_path, press)
from .controls import CARD, STOCK_ACTIONS, _choose, _option, _wait, _verify_choice
from tools.walkthroughs import saved_settings


def _positions(camera, guide, notches):
    action = max(STOCK_ACTIONS.values(), key=lambda entry: len(entry['values']))
    action_name = action['id']
    values = action['values']
    capacity = camera.inventory.items[camera.symbols['bindings_position_0']]['choice_count']
    assert len(values) == capacity, 'Update the largest-catalog walkthrough when its declaration grows'
    _choose(camera, guide, 'bindings_row_exposure_compensation_dial', _option(action_name))
    identifier = 'exposure_compensation_dial'
    item = 'bindings_row_exposure_compensation_dial'

    def verify_value(notch, index):
        value = values[index]
        row = 'bindings_position_' + str(notch)
        def verify(camera, guide):
            camera.return_to_shooting()
            def saved():
                try:
                    binding = (saved_settings.saved(camera) or {})['controls']['dial'][identifier]
                    return binding['action'] == action_name and binding['positions'][notch] == value['name']
                except (KeyError, IndexError):
                    return False
            _wait(camera, saved, 'The chosen position value was not saved')
            with guide.step(f'EV position {notch + 1} saves the chosen stock value'):
                assert saved()
        _verify_choice(camera, guide, row, index, verify)

    # One native change/save per row. Read the next choice from
    # the real picker so the guide does not duplicate the fixed default rules.
    if new_style(camera):
        # The tree's route to a control's page costs a menu opening, so every
        # position is chosen in one visit; the saves are checked afterwards.
        chosen = []
        for notch in notches:
            path = position_path(camera, item, identifier, notch)
            with guide.step(f'Choose the next value for EV position {notch + 1}'):
                _, options = open_picker(camera, path)
                previous = options.picker_current
                options = press(camera, 'down', lambda s: s.picker_key != previous,
                                'the next value')
                index = options.picker_key
                assert index != previous and 0 <= index < len(values)
            apply_option(camera, options)
            chosen.append((notch, index))
        camera.return_to_shooting()
        for notch, index in chosen:
            verify_value(notch, index)
        return
    for notch in notches:
        row = 'bindings_position_' + str(notch)
        camera.open_menu_item('bindings_row_exposure_compensation_dial')
        camera.open_menu_item(row)
        previous = camera.menu()['selected_item']['value']
        with guide.step(f'Choose the next value for EV position {notch + 1}'):
            camera.press('down', navigation=True)
            index = camera.menu()['selected_item']['value']
            assert index != previous and 0 <= index < len(values)
        camera.press('menu')
        verify_value(notch, index)
    # lib/bindings' generated value-catalog guides cover each index once.
    # This guide supplies the independent at-least-one requirement per row.


def _guide(first, stop):
    @card_files(CARD)
    @walkthrough(f'Save native choices in EV positions {first+1}–{stop}')
    def positions(camera, guide):
        _positions(camera, guide, range(first, stop))
    positions.walkthrough_factory = True
    return positions


for _first in range(0,19,2):
    _stop = min(_first+2,19)
    globals()[f'positions_{_first+1:02}_{_stop:02}'] = _guide(_first,_stop)
