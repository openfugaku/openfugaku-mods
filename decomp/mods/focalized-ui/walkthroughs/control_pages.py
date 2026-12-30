"""Each Controls row opens its own GL screen: position controls open the
tree's page of FUNCTION and one row per position, and button and turning
controls open their function list."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.menu_labels import open_row
from tools.walkthroughs.target import firmware_id
from decomp.mods.lib.bindings.gen_catalog import CONTROL_LABELS
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs

# The body's bindable controls, in the order its Controls page lists them. A
# body without the stock choice contract fails its Controls guide, not every
# guide this package plans.
try:
    CONTROLS = tuple((control, CONTROL_LABELS[control])
                     for control in StockInputs(firmware_id()).profile['binding_controls'])
    CONTROLS_ERROR = None
except StockInputError as error:
    CONTROLS, CONTROLS_ERROR = (), str(error)


def _popup_open(camera):
    from .hero import _app_snapshot
    page = _app_snapshot(camera)
    return page is not None and page.popup_open


def _view_page(camera, guide, item, title):
    from decomp.mods.controls.walkthroughs._menu import FUNCTION, control_path, seen
    from tools.walkthroughs.menu_labels import select_row
    from .hero import _published_snapshot
    page = open_row(camera, *control_path(camera, item))
    function = select_row(camera, *control_path(camera, item), FUNCTION)
    with guide.step('View ' + title):
        assert _published_snapshot(camera).title.utf8 == title.encode()
        assert seen(camera).page == page['id']
        assert function['label'] == FUNCTION
    if item == 'bindings_row_exposure_compensation_dial':
        camera.press('right', navigation=True)
        camera.wait_until(lambda: _popup_open(camera), 'EV dial function submenu',
                          seconds=15, track_frames=False)
        with guide.step('Open EV DIAL FUNCTION with right'):
            assert _popup_open(camera)
        camera.press('back', navigation=True)
        camera.wait_until(lambda: not _popup_open(camera), 'return to EV DIAL',
                          seconds=15, track_frames=False)


def _view_function_list(camera, guide, item, title):
    from .hero import _popup_rows, _published_snapshot
    camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board) and _popup_open(camera),
                      'GL control function list', seconds=15, track_frames=False)
    with guide.step('View ' + title):
        page = _published_snapshot(camera)
        assert len(_popup_rows(camera, page)) == page.popup_count
        assert page.popup_focused == page.popup_current
        assert camera.word('presented_count') == 0


def _pages(first, stop):
    @walkthrough('Open GL controls pages ' + str(first + 1) + '–' + str(stop))
    def pages(camera, guide):
        for control, title in CONTROLS[first:stop]:
            item = 'bindings_row_' + control
            # A control with positions opens the tree's page of FUNCTION and
            # its positions; any other control lists its functions.
            if camera.inventory.items[camera.symbols[item]]['open_page']:
                _view_page(camera, guide, item, title)
            else:
                camera.open_menu_item(item)
                _view_function_list(camera, guide, item, title)
            cursor = camera.word('menu_cursor')
            camera.press('back', navigation=True, capture=False)
            camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board)
                              and camera.word('presented_count') == 0
                              and camera.menu()['pointer'] == camera.symbols['ui_button_dial_menu_node']
                              and not _popup_open(camera),
                              'control presentation scope closes', seconds=15, track_frames=False)
            assert camera.word('menu_cursor') == cursor
    pages.walkthrough_factory = True
    return pages


if CONTROLS_ERROR is not None:
    @walkthrough('Open GL controls pages')
    def pages(camera, guide):
        raise AssertionError(CONTROLS_ERROR)

for _first in range(0, len(CONTROLS), 4):
    globals()['pages_' + str(_first + 1) + '_' + str(min(_first + 4, len(CONTROLS)))] = _pages(_first, min(_first + 4, len(CONTROLS)))
