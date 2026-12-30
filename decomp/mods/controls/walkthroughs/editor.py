"""Illustrate the binding rows and position pages through native input."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.menu_labels import KIND_PAGE, KIND_VALUE, select_row
from tools.walkthroughs.screens import checked_screens
from ._menu import BUTTONS, TOP, control_label, new_style, position_path, positions, seen, wait
from .controls import CARD, _choose, _option


def _focus(camera, label):
    """Move the open page's focus to the row with this label."""
    current = seen(camera)
    for _ in range(current.row_count + 1):
        if current.focused_label.utf8.decode('utf-8', 'replace') == label:
            return current
        focused = current.focused
        camera.press('down', capture=False)
        current = wait(camera, lambda state: state.focused != focused, 'focus on the next row')
    raise AssertionError(f'the page does not focus {label!r}')


def _legacy_screens(camera, guide, rows):
    camera.press('back', navigation=True)
    expected = {('menu', 'controls/bindings_control_page', 0),
                *(('row', camera.inventory.items[camera.symbols[row]]['identity'], 0)
                  for row in rows)}
    observed = checked_screens(guide.report, camera.inventory.screen_requirements)
    assert expected <= observed, 'Editor screens were not illustrated: ' + str(sorted(expected - observed))


def _illustrate(camera, guide, title, item, identifier, notch, page=None, visited=None):
    if new_style(camera):
        path = position_path(camera, item, identifier, notch)
        with guide.step(title):
            row = select_row(camera, *path)
            assert row['label'] == path[-1], (title, row)
            assert row['kind'] == KIND_VALUE and row['focusable'], row
            current = seen(camera)
            assert current.page == page, (title, current.page, page)
            visited.append(row['label'])
    else:
        row = 'bindings_position_' + str(notch)
        with guide.step(title):
            camera.select_menu_item(row)
            menu = camera.menu()
            assert menu['pointer'] == page
            assert menu['selected_item']['value'] == camera.inventory.items[camera.symbols[row]]['key']


@card_files(CARD)
@walkthrough('View the button function and EV dial position pages')
def button_ev_pages(camera, guide):
    # A button chooses its function directly in its own row.
    _choose(camera, guide, 'bindings_row_quick_menu_button', _option('film_simulation'))
    ev = 'bindings_row_exposure_compensation_dial'
    if new_style(camera):
        label = control_label(camera, 'bindings_row_quick_menu_button')
        with guide.step('View each control with its function'):
            row = select_row(camera, TOP, BUTTONS, label)
            assert row['label'] == label and row['kind'] == KIND_VALUE, row
            assert row['focusable'] and row['value'], row
        control = select_row(camera, TOP, BUTTONS, control_label(camera, ev))
        assert control['kind'] == KIND_PAGE, control
        page = control['id']
        visited = []
    else:
        with guide.step('View each control with its function'):
            camera.select_menu_item('bindings_row_quick_menu_button')
        page = camera._nodes()[camera.symbols['bindings_control_page']]

    _choose(camera, guide, ev, _option('exposure_compensation'), from_list=True)
    if new_style(camera):
        ev_positions = positions(camera, 'exposure_compensation_dial')
        _illustrate(camera, guide, 'View the EV dial at +3', ev,
                    'exposure_compensation_dial', 0, page, visited)
        with guide.step('View the EV dial at 0'):
            current = _focus(camera, ev_positions[9])
            assert current.page == page, ('View the EV dial at 0', current.page, page)
            visited.append(ev_positions[9])
        with guide.step('View the EV dial at -3'):
            current = _focus(camera, ev_positions[18])
            assert current.page == page, ('View the EV dial at -3', current.page, page)
            visited.append(ev_positions[18])
        assert visited == ['+3', '0', '-3'], visited
    else:
        for title, notch in (('View the EV dial at +3', 0),
                             ('View the EV dial at 0', 9),
                             ('View the EV dial at -3', 18)):
            _illustrate(camera, guide, title, ev, 'exposure_compensation_dial', notch, page)
        _legacy_screens(camera, guide, [
            'bindings_action_row', 'bindings_row_quick_menu_button',
            'bindings_position_0', 'bindings_position_9', 'bindings_position_18'])
    camera.return_to_shooting()


@card_files(CARD)
@walkthrough('View the Auto lever position page')
def auto_lever_pages(camera, guide):
    _choose(camera, guide, 'bindings_row_quick_menu_button', _option('film_simulation'))
    ev = 'bindings_row_exposure_compensation_dial'
    lever = 'bindings_row_auto_mode_selector_lever'
    if new_style(camera):
        # Keep the original page-identity assertion: the lever opens its own page.
        _choose(camera, guide, ev, _option('exposure_compensation'), from_list=True)
        control = select_row(camera, TOP, BUTTONS, control_label(camera, ev))
        assert control['kind'] == KIND_PAGE, control
        ev_page = control['id']
    else:
        with guide.step('View each control with its function'):
            camera.select_menu_item('bindings_row_quick_menu_button')
        ev_page = camera._nodes()[camera.symbols['bindings_control_page']]

    _choose(camera, guide, lever, _option('exposure_compensation'), from_list=True)
    if new_style(camera):
        lever_page = seen(camera).page
        assert lever_page != ev_page, (hex(lever_page), hex(ev_page))

    if new_style(camera):
        visited = []
        _illustrate(camera, guide, 'View the Auto lever at AUTO', lever,
                    'auto_mode_selector_lever', 0, lever_page, visited)
        manual = positions(camera, 'auto_mode_selector_lever')[1]
        with guide.step('View the Auto lever at MANUAL'):
            current = _focus(camera, manual)
            assert current.page == lever_page, ('View the Auto lever at MANUAL', current.page, lever_page)
            visited.append(manual)
        assert visited == ['AUTO', 'MANUAL'], visited
    else:
        _illustrate(camera, guide, 'View the Auto lever at AUTO', lever,
                    'auto_mode_selector_lever', 0, ev_page)
        _illustrate(camera, guide, 'View the Auto lever at MANUAL', lever,
                    'auto_mode_selector_lever', 1, ev_page)
        _legacy_screens(camera, guide, [
            'bindings_action_row', 'bindings_row_quick_menu_button',
            'bindings_position_0', 'bindings_position_1'])
    camera.return_to_shooting()
