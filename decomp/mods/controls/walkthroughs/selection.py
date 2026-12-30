"""Shared action choices once, with native selection and persisted readback."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.menu_labels import select_row
from ._menu import control_path, function_path, new_style, open_picker, press
from .controls import (
    CARD, STOCK_ACTIONS, _choose, _option, _wait, _label, function_row,
    _verify_choice)
from .picker import action_candidates, row_value, built_mod_actions
from tools.walkthroughs import saved_settings


def saved_binding(camera, control, action):
    document = saved_settings.saved(camera)
    if not isinstance(document, dict):
        return False
    default = 'snap_focus' if control == 'af_ae_lock_button' else 'stock'
    section = document.get('controls', {}).get('dial', {})
    if control == 'control_ring':
        rows=document.get('stock_choices',{}).get('current',{}).get('values',[])
        row=next((value for value in rows if value.get('setting')=='control_ring'),{})
        if row.get('value'):
            return row['value']==action
    return section.get(control, {}).get('action', default) == action


def _read_choice(camera, item, option, caption):
    """Read the choice back: the value the new menu's control row shows, or
    stock's record picker."""
    if new_style(camera):
        assert caption, 'the choice showed no caption'
        shown = select_row(camera, *control_path(camera, item))
        assert shown['value'] == caption, (shown['value'], caption)
    else:
        camera.open_menu_item(item)
        assert camera.menu()['selected_item']['value'] == row_value(camera, item, option)


def _actions(first, stop):
    @card_files(CARD)
    @walkthrough(f'Choose and save curated actions {first+1}–{stop}')
    def actions(camera, guide):
        # Every control's function row uses this same catalog. Other guides exercise
        # one assignment per control and the effects of the mod-added actions.
        item = 'bindings_row_command_control'
        batch = (*STOCK_ACTIONS, *action_candidates(), 'stock')[first:stop]
        absent = [action for action in batch if action in action_candidates() and action not in built_mod_actions(camera)]
        if absent:
            # A curated action whose mod is not built has no row.
            title = 'No row for ' + ', '.join(_label(_option(action)) for action in absent)
            if new_style(camera):
                row, options = open_picker(camera, function_path(camera, item))
                with guide.step(title):
                    # The absent actions' rows are not there: the list is the
                    # stock actions and only those curated actions the build
                    # enrolled (fewer than the catalog names).
                    assert 1 + len(STOCK_ACTIONS) <= options.option_count < (
                        1 + len(STOCK_ACTIONS) + len(action_candidates())), (
                        options.option_count, len(STOCK_ACTIONS), len(action_candidates()))
                press(camera, 'back', lambda s: not s.picker, 'the options closed')
            else:
                camera.open_menu_item(item)
                with guide.step(title):
                    capacity = camera.inventory.items[camera.symbols[item]]['choice_capacity']
                    rows = [row['value'] for row in camera.menu()['raw_items'] if 0 <= row['value'] < capacity]
                    assert len(rows) == 1 + len(STOCK_ACTIONS) + len(built_mod_actions(camera)), rows
            camera.return_to_shooting()
        for action in batch:
            if action in absent:
                continue
            option = _option(action)
            if option == 0:
                # A final batch can contain only DEFAULT; make its save a change.
                _choose(camera, guide, item, 1)
            caption = _choose(camera, guide, item, option)
            def verify(camera, guide):
                # SETTINGS.JSN writes wait for shooting mode; then reopen the
                # function row so staged editor state cannot satisfy readback.
                camera.return_to_shooting()
                with guide.step('Saved ' + _label(option)):
                    _wait(camera, lambda: saved_binding(camera, 'command_control', action),
                          'Native binding save did not finish')
                    assert saved_binding(camera, 'command_control', action)
                with guide.step('Read ' + _label(option)):
                    _read_choice(camera, item, option, caption)
            _verify_choice(camera, guide, function_row(camera, item), option, verify)
    actions.walkthrough_factory = True
    return actions


for _first in range(0, len((*STOCK_ACTIONS, *action_candidates(), 'stock')), 1):
    _stop = min(_first + 1, len((*STOCK_ACTIONS, *action_candidates(), 'stock')))
    globals()[f'curated_actions_{_first+1:02}_{_stop:02}'] = _actions(_first, _stop)


@card_files(CARD)
@walkthrough('Assign and use a curated action through the control-ring editor')
def control_ring_action(camera, guide):
    from .controls import EXPOSURE, FIELDS, _ring, _indicated, _presentations
    option = _option('exposure_compensation')
    _choose(camera, guide, 'bindings_row_control_ring', option)
    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step('Turn the control ring to change exposure compensation'):
            address = camera.symbols['ui_input_settings']+FIELDS[EXPOSURE]
            before = camera.word(address)
            applied = camera.word('fujimod_binding_actions_applied')
            presented = _presentations(camera)
            _ring(camera, guide, lambda: camera.word(address) != before
                  and camera.word('fujimod_binding_actions_applied') == applied + 1)
            _indicated(camera, presented)
        with guide.step('Read the saved control-ring action'):
            _wait(camera,lambda:saved_binding(camera,'control_ring','exposure_compensation'),
                  'Native control-ring save did not finish')
            assert saved_binding(camera,'control_ring','exposure_compensation')
    _verify_choice(camera, guide, function_row(camera, 'bindings_row_control_ring'), option, verify)
    camera.return_to_shooting()
