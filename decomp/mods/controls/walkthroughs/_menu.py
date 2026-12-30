"""The controls' rows in either menu style.

The new menu lists UNLOCKED CONTROLS from the declared tree: a group on
BUTTON/DIAL SETTING whose rows are the controls, and a control with positions
opens a page whose rows are FUNCTION and one row per position. Stock's own
menu style lists the hand-written records instead. A route here is the labels
the new menu shows, so a guide keeps one set of steps and takes the tree's
rows when the camera shows the tree.
"""
from tools.walkthroughs.menu_labels import RowLabelError, new_style, open_row

GROUP = 'UNLOCKED CONTROLS'
FUNCTION = 'FUNCTION'
# The stock page the group is listed on: its row in the top-level menu.
TOP = 'SET-UP'
BUTTONS = 'BUTTON/DIAL SETTING'


def control_label(camera, item):
    """The label a control's row shows, from the record the row names."""
    return camera.inventory.items[camera.symbols[item]]['label_text']


_POSITION_LABELS = {}


def positions(camera, identifier):
    """The labels a control's position rows show, in the body's order.

    The catalog is generated from the selected body's checked stock choice
    facts, so the guide reads the same labels the generated menu does."""
    firmware = camera.board.firmware_id
    if firmware not in _POSITION_LABELS:
        from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
        _POSITION_LABELS[firmware] = StockInputs(firmware).profile['position_labels']
    return _POSITION_LABELS[firmware][identifier]


def position_label(camera, identifier, notch):
    """The label one of a control's position rows shows."""
    return positions(camera, identifier)[notch]


def has_function_page(camera, item):
    """Whether the control's row opens a page of FUNCTION and positions."""
    return bool(camera.inventory.items[camera.symbols[item]]['open_page'])


def control_path(camera, item):
    """The labels from the top-level menu to a control's row.

    The group is a labeled heading on BUTTON/DIAL SETTING, so the control is
    a row of that page, listed after the heading."""
    return [TOP, BUTTONS, control_label(camera, item)]


def function_path(camera, item):
    """The labels from the top-level menu to the row that holds the
    control's function: the control's page when it has one, else its row."""
    path = control_path(camera, item)
    if has_function_page(camera, item):
        path.append(FUNCTION)
    return path


def position_path(camera, item, identifier, notch):
    """The labels from the top-level menu to one of the control's positions."""
    return control_path(camera, item) + [position_label(camera, identifier, notch)]


def seen(camera):
    """The menu's published observation, or None while it is being written."""
    from tools.focalized_ui.observation import read_observation
    return read_observation(camera.board, camera.symbols)


def wait(camera, predicate, description):
    found = {}

    def ready():
        found['seen'] = seen(camera)
        return found['seen'] is not None and predicate(found['seen'])

    try:
        camera.wait_until(ready, description, seconds=15, track_frames=False)
    except TimeoutError as error:
        current = found.get('seen')
        state = None if current is None else dict(
            depth=current.depth, picker=current.picker, page=hex(current.page),
            focused=hex(current.focused), rows=current.row_count)
        raise AssertionError(f'{description}: {state}') from error
    return found['seen']


def press(camera, key, predicate, description):
    """Press `key` and wait for the tree observation to satisfy `predicate`."""
    def accepted():
        current = seen(camera)
        return current is not None and predicate(current)
    camera.press_and_wait(key, accepted, description, seconds=15)
    current = wait(camera, predicate, description)
    # The observation is live; a step's screenshot reads the menu's own
    # description, so wait until it shows the same screen.
    def shown():
        shown_menu = camera.focalized_ui_menu.describe(camera.board)
        latest = seen(camera)
        return (latest is not None and shown_menu is not None
                and bool(shown_menu.popup) == bool(latest.picker)
                and camera.focalized_ui_menu.laid_out(camera.board))
    camera.wait_until(shown, 'the menu shown as the tree reports it', seconds=15,
                      track_frames=False)
    return current


def open_picker(camera, path):
    """Open the row the route names and return it with its options."""
    row = open_row(camera, *path)
    current = wait(camera, lambda s: s.picker and s.picker_node == row['id'],
                   'the options of ' + row['label'])
    return row, current


def focus_option(camera, current, option, *, before_move=None):
    """Move the open options to the one whose key is `option`.

    Moving within the open options needs only the tree observation; the
    description wait is for the step that follows."""
    keys = list(current.option_keys[:current.option_count])
    if option not in keys:
        raise RowLabelError(f'the options offer no {option}; they offer: {keys}')
    index = keys.index(option)
    # The list wraps at both ends, so go the shorter way round.
    down = (index - current.option_index) % len(keys)
    up = (current.option_index - index) % len(keys)
    direction, steps = ('up', up) if up < down else ('down', down)
    for _ in range(steps):
        if before_move is not None:
            before_move()
        key = current.picker_key
        camera.press(direction, capture=False)
        current = wait(camera, lambda s: s.picker_key != key, 'focus on the next option')
    assert current.picker_key == option, (current.picker_key, option)
    return current


def apply_option(camera, current):
    """MENU/OK applies the focused option and returns to its row."""
    before, node, key = current.applied_count, current.picker_node, current.picker_key
    try:
        return press(camera, 'ok', lambda s: (not s.picker and s.applied_count > before
                     and s.applied_node == node and s.applied_key == key), 'the option applied')
    except TimeoutError as error:
        latest = seen(camera)
        actual = None if latest is None else dict(picker=latest.picker,
            count=latest.applied_count, node=latest.applied_node, key=latest.applied_key)
        raise TimeoutError(f'{error}; expected after count={before}, node={node}, key={key}; {actual}') from error


def choose(camera, path, option):
    """Open the row the route names, focus option `option` and apply it.

    Returns the option's caption: the text the row shows once it holds it."""
    row, current = open_picker(camera, path)
    current = focus_option(camera, current, option)
    caption = current.option_label.utf8.decode('utf-8', 'replace')
    apply_option(camera, current)
    return caption
