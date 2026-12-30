"""Assign a declared row to the physical Fn button and open its picker.

The camera answers which button that is, which list assigns it and who owns it
(`function_button_selector`, `function_assignment_node`, `assignment_key`,
`function_assigned`, `function_picker`, `function_shows`), so these steps are
the same on every processor generation.
"""
from fujimod.walkthroughs import ref
from tools.walkthroughs.menu_labels import new_style
from tools.walkthroughs.navigation import select_value


def hold_function_assignment(camera, guide):
    """Hold the physical Fn button until its assignment list opens."""
    selector = camera.function_button_selector
    focal = 'Focalized_openFnHold' in camera.symbols and new_style(camera)
    ui = camera.focalized_ui_menu if focal else None

    def assignment(menu):
        if ui is not None:
            return (menu.get('owner') == 'focalized-ui' and menu['screen_kind'] == 'popup'
                    and menu['model_item'] == selector)
        return menu['pointer'] == camera.function_assignment_node

    with guide.step(f'Press and hold Fn{selector+1}'):
        camera.hold_until('fn', assignment)
        if ui is not None:
            camera.wait_until(lambda: ui.popup_state(camera.board) == 'open'
                              and not ui.presentation_pending(camera.board),
                              'Fn assignment presented after release', seconds=10, track_frames=False)
            assert camera.ui_page_state()['ui_mode'] == camera.catalog.modes['record']
            assert not camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
        assert assignment(camera.menu())
    return ui


def confirm_function_assignment(camera, ui):
    camera.press('menu')
    if ui is not None:
        camera.wait_until(lambda: ui.closed(camera.board),
                          'Fn assignment closed over live view', seconds=10, track_frames=False)


def assign_function(camera, guide, item):
    ui = hold_function_assignment(camera, guide)
    with guide.step(t'Choose {ref(menu=item)}'):
        select_value(camera, camera.assignment_key(item, fn=True))
    confirm_function_assignment(camera, ui)
    assert camera.function_assigned(item), (item, 'is not assigned to the Fn button')
    camera.return_to_shooting()


def open_function(camera, item):
    """Press Fn and wait for the assigned row's picker."""
    camera.open_function_picker(camera.function_picker(item))


def function_shows(camera, item):
    """Whether the open picker edits the row."""
    return camera.function_shows(item)
