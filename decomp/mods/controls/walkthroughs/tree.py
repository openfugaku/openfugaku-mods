"""UNLOCKED CONTROLS as the new menu's tree lists it.

The labeled group sits on BUTTON/DIAL SETTING, its rows are the body's
controls, and a control with positions opens a page whose rows are FUNCTION
and one value per position. This guide reads those rows and chooses a
function and a position value through them.
"""

from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.observation import OPTION_ALLOWED
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.menu_labels import (
    ENABLED, KIND_GROUP, KIND_PAGE, KIND_VALUE, select_row)

from ._menu import (
    BUTTONS, FUNCTION, GROUP, TOP, apply_option, control_label, control_path,
    focus_option, open_picker, position_label, position_path, seen)
from .controls import CARD, STOCK_ACTIONS, _option, _wait
from .picker import row_value
from tools.walkthroughs import saved_settings

EV = 'bindings_row_exposure_compensation_dial'
IDENTIFIER = 'exposure_compensation_dial'
ISO = _option('iso')
NOTCH = 18


@card_files(CARD)
@needs_linked('FM_Menu_getNode')
@walkthrough('The unlocked controls are the tree\'s group and its control pages')
def controls(camera, guide):
    label = control_label(camera, EV)

    heading = select_row(camera, TOP, BUTTONS, GROUP)
    with guide.step('BUTTON/DIAL SETTING lists the labeled UNLOCKED CONTROLS group'):
        assert heading['label'] == GROUP, heading
        assert heading['kind'] == KIND_GROUP, heading
        # A heading only displays: the page lists it, focus never lands on it.
        assert not heading['focusable'], heading
        assert heading['status'] == ENABLED, heading

    control = select_row(camera, TOP, BUTTONS, label)
    with guide.step(f'The group lists {label}, the control\'s own page'):
        assert control['label'] == label and control['id'] != heading['id'], (label, control)
        assert control['kind'] == KIND_PAGE and control['focusable'], control
        assert control['value'], control

    function = select_row(camera, *control_path(camera, EV) + [FUNCTION])
    with guide.step('Its page lists FUNCTION; the positions wait for a function with values'):
        current = seen(camera)
        assert current.depth == 3 and current.page == control['id'], (
            current.depth, current.page, control['id'])
        assert function['label'] == FUNCTION and function['kind'] == KIND_VALUE, function
        assert function['focusable'] and function['status'] == ENABLED, function
        # The control holds DEFAULT, whose action lists no values, so stock
        # hides every position row and the page lists FUNCTION alone.
        assert current.row_count == 1, current.row_count

    row, options = open_picker(camera, control_path(camera, EV) + [FUNCTION])
    with guide.step('FUNCTION offers the functions the stock row lists'):
        assert options.picker_node == row['id'], (hex(options.picker_node), hex(row['id']))
        assert row_value(camera, EV, ISO) < options.option_count, (options.option_count, ISO)
        assert list(options.option_keys[:options.option_count]) == list(range(options.option_count))
        assert 0 <= options.option_index < options.option_count, options.option_index
    chosen = focus_option(camera, options, ISO)
    caption = chosen.option_label.utf8.decode('utf-8', 'replace')
    apply_option(camera, chosen)
    with guide.step(f'The tree applies {caption} to {label}'):
        assert caption, chosen
        assert not seen(camera).picker, 'the options stayed open'

    shown = select_row(camera, TOP, BUTTONS, label)
    with guide.step(f'{label} now shows {caption}'):
        assert shown['value'] == caption, (shown['value'], caption)

    for notch in (0, NOTCH):
        row = select_row(camera, *position_path(camera, EV, IDENTIFIER, notch))
        with guide.step(f'The page lists {row["label"]}, one row per EV dial position'):
            assert row['label'] == position_label(camera, IDENTIFIER, notch), (notch, row)
            assert row['kind'] == KIND_VALUE and row['focusable'], row
            assert row['id'] != function['id'], (notch, row, function)

    values = STOCK_ACTIONS['iso']['values']
    path = position_path(camera, EV, IDENTIFIER, NOTCH)
    row, options = open_picker(camera, path)
    with guide.step(f'{path[-1]} offers the positions the stock row lists'):
        assert options.picker_node == row['id'], (hex(options.picker_node), hex(row['id']))
        assert options.option_count == len(values), (options.option_count, len(values))
        assert list(options.option_keys[:options.option_count]) == list(range(len(values)))
    index = next(index for index in range(len(values))
                 if index != options.picker_current
                 and options.option_allowed[index] & OPTION_ALLOWED)
    apply_option(camera, focus_option(camera, options, index))
    with guide.step(f'The tree saves {values[index]["name"]} in EV position {NOTCH + 1}'):
        camera.return_to_shooting()

        def saved():
            try:
                binding = (saved_settings.saved(camera) or {})[
                    'controls']['dial'][IDENTIFIER]
                return (binding['action'] == 'iso'
                        and binding['positions'][NOTCH] == values[index]['name'])
            except (KeyError, IndexError):
                return False
        _wait(camera, saved, 'The chosen position value was not saved')
        assert saved()
