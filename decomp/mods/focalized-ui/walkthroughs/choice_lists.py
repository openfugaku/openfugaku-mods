"""GL playback operation popups: PROTECT's choices in GL, the others on stock's screens."""
from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardBusy, CardFiles, InvalidFile
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.lens import take_photo
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.photos import PhotoInventory

from .scenes import scene_ids
from .confirmations import _observe


PLAYBACK_MENU = 0x37
RESIZE, SLIDE_SHOW, PRINT_ORDER = 0xbb, 0xc0, 0xc1
SET_VALUE = 'ui_setting_set_current_profile_value_forward'
# lib/menu-driver links this where stock's own screen runs the chosen operation.
# Elsewhere (X70, X-E2) Focalized UI runs it with the stock cursor closed: see
# resize.py, print_order.py and submenu_types.cursor_free_custom_wb.
STOCK_RUNS_OPERATION = 'x70_menu_driver_open_activated'


def _list_setting(camera, key):
    """The setting stock keeps the chosen option of PLAYBACK MENU row `key` in."""
    nodes = camera._menu_references().stock.nodes
    setting, = {nodes[row['child']]['setting'] for node in nodes.values() for row in node['rows']
                if row['key'] == key and row['child'] in nodes}
    return setting


def _assert_chosen(writes, setting, index):
    """Stock's operation reads its setting, not its cursor: the option chosen
    in the GL popup is the last value stock wrote there."""
    values = [value for written, value, _ in writes if written == setting]
    assert values and values[-1] == index, (index, values)


def _protocol(camera):
    names = ('Focalized_sessionPhase', 'session_error', 'Focalized_stockRun')
    return dict(words={name: camera.word(name) for name in names}, probe=camera.render_probe())


def _choose(camera, guide, key, label, count, index):
    from .hero import _published_snapshot
    if not camera.focalized_ui_menu.open(camera.board):
        camera.press('menu', navigation=True)
    camera.open_menu_item(ref(menu=PLAYBACK_MENU, key=key))
    with guide.step('Choose ' + label + ' option ' + str(index + 1)):
        select_value(camera, index)
        assert camera.focalized_ui_menu.open(camera.board)
        assert _published_snapshot(camera).popup_count == count
    camera.press('ok', navigation=True, capture=False)


def _wait_gl(camera, guide, description, predicate):
    try:
        camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board)
                          and camera.word('Focalized_sessionPhase') == 2 and predicate(),
                          description, seconds=15, track_frames=False)
    finally:
        guide.report.setdefault('states', []).append(dict(wait=description, **_protocol(camera)))


@walkthrough('Open every PROTECT screen from the GL popup')
def protect(camera, guide):
    """FRAME opens GL's frame screen and SET ALL and RESET ALL GL's question
    (8175b995e7); BACK leaves the frame screen for playback and each question
    for its option."""
    from .hero import _published_snapshot
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    playback, = scene_ids(camera, 'PLAYSTART')
    photo = take_photo(camera)
    camera.enter_playback(photo)
    for index, kind in enumerate(('frames', 'confirmation', 'confirmation')):
        _choose(camera, guide, 0xb7, 'PROTECT', 3, index)
        _wait_gl(camera, guide, 'GL PROTECT ' + kind,
                 lambda: camera.menu().get('screen_kind') == kind)
        with guide.step('Review the GL ' + kind.replace('frames', 'frame screen')):
            assert camera.menu()['screen_kind'] == kind
        camera.press('back', navigation=True, capture=False)
        if kind == 'frames':
            # As stock's, the frame screen returns to the playback display.
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                              'playback after the frame screen', seconds=15, track_frames=False)
            with guide.step('Return to playback'):
                assert camera.focalized_ui_menu.closed(camera.board)
            continue
        _wait_gl(camera, guide, 'GL PROTECT after BACK',
                 lambda: camera.menu().get('screen_kind') != 'confirmation')
        with guide.step('Return to PROTECT'):
            # The question returns to its option.
            assert _published_snapshot(camera).popup_open
            assert camera.menu()['selected_item']['value'] == index
            camera.press('back', navigation=True)
    assert not handoffs, handoffs


def _stock_operation(camera, guide, key, label, count, scenes, finish, *, chosen=None):
    """`chosen` is how many options stock keeps in the row's setting (default: all).
    Each option switches to stock's own screen (8175b995e7: a plain switch
    to stock). GL closes once stock leaves its menu, and `finish` returns
    stock to its playback display."""
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    writes, setting = _observe(camera, SET_VALUE), _list_setting(camera, key)
    playback, = scene_ids(camera, 'PLAYSTART')
    photo = take_photo(camera)
    camera.enter_playback(photo)
    for index in range(count):
        _choose(camera, guide, key, label, count, index)
        try:
            camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes
                              and camera.focalized_ui_menu.closed(camera.board)
                              and not camera.focalized_ui_display.owns_display(camera.board),
                              'stock ' + label + ' screen', seconds=15, track_frames=False)
        finally:
            guide.report['operation_entry'] = _protocol(camera)
        with guide.step('Stock opens its ' + label + ' screen'):
            assert camera.render_probe()['current_page'] in scenes
            assert len(handoffs) == index + 1, handoffs
            if index < (count if chosen is None else chosen):
                _assert_chosen(writes, setting, index)
        finish(camera, guide, index)
        try:
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                              and not camera.menu_active()
                              and camera.render_probe()['current_page'] == playback,
                              'the playback display after ' + label, seconds=15, track_frames=False)
        finally:
            guide.report['operation_end'] = _protocol(camera)
        with guide.step('Stock returns to its playback display'):
            assert camera.focalized_ui_menu.closed(camera.board) and not camera.menu_active()


def _back(camera, guide, index):
    camera.press('back', navigation=True, capture=False)


@walkthrough('Open every RESIZE operation from the GL popup')
def resize(camera, guide):
    _stock_operation(camera, guide, RESIZE, 'RESIZE', 3, scene_ids(camera, 'RESIZEOK'), _back)


def _resize_saves(size, index, dimensions):
    @still_capture_inputs
    @needs_linked(STOCK_RUNS_OPERATION)
    @walkthrough(f'RESIZE to {size} from the GL popup saves a {size} picture')
    def saves(camera, guide):
        review, = scene_ids(camera, 'RESIZEOK')
        photo = take_photo(camera)
        camera.enter_playback(photo)
        inventory = PhotoInventory(camera.board, camera.photo_store)
        before = inventory.poll(strict=True)
        _choose(camera, guide, RESIZE, 'RESIZE', 3, index)
        camera.wait_until(lambda: camera.render_probe()['current_page'] == review and camera.render_probe()['ui_idle']
                          and camera.focalized_ui_menu.closed(camera.board),
                          'stock RESIZE OK?', seconds=20, track_frames=False)
        with guide.step(f'Save the {size} picture'):
            camera.press('ok', navigation=True, capture=False)
            camera.wait_until(lambda: inventory.poll().keys() - before.keys(),
                              'one resized JPEG', seconds=40, track_frames=False)
            after = inventory.poll(strict=True)
            path, = after.keys() - before.keys()
            assert (after[path]['width'], after[path]['height']) == dimensions, after[path]
    saves.walkthrough_factory = True
    return saves


resize_saves_m = _resize_saves('M', 0, (3456, 2304))
resize_saves_s = _resize_saves('S', 1, (2496, 1664))
resize_saves_640 = _resize_saves('640', 2, (768, 512))


@walkthrough('Open every SLIDE SHOW option from the GL popup')
def slide_show(camera, guide):
    def finish(camera, guide, index):
        camera.press('ok', navigation=True, capture=False)
    _stock_operation(camera, guide, SLIDE_SHOW, 'SLIDE SHOW', 5, scene_ids(camera, 'AUTOPLAY', 'AUTOPLAYCHANGE'), finish)


@walkthrough('Open every PRINT ORDER operation from the GL popup')
def dpof(camera, guide):
    summary, = scene_ids(camera, 'DPOFSETEND')

    def finish(camera, guide, index):
        camera.press('back', navigation=True, capture=False)
        if index < 2:
            camera.wait_until(lambda: camera.render_probe()['current_page'] == summary,
                              'print order summary', seconds=15, track_frames=False)
            with guide.step('Finish PRINT ORDER'):
                assert camera.render_probe()['current_page'] == summary
            camera.press('ok', navigation=True, capture=False)
    _stock_operation(camera, guide, PRINT_ORDER, 'PRINT ORDER (DPOF)', 3,
                     scene_ids(camera, 'DPOFSETSTART', 'DPOFSETMODE', 'DPOFALLCANCEL', 'DPOFSETEND'), finish, chosen=2)


@still_capture_inputs
@needs_linked(STOCK_RUNS_OPERATION)
@walkthrough('PRINT ORDER from the GL popup writes the date only for WITH DATE')
def print_order_date(camera, guide):
    playback, summary = scene_ids(camera, 'PLAYSTART', 'DPOFSETEND')
    card = CardFiles.for_board(camera.board)
    photo = take_photo(camera)
    camera.enter_playback(photo)

    def order(count):
        try:
            data = card.read('C:/MISC/AUTPRINT.MRK')
        except (CardBusy, InvalidFile):
            return None
        return data if f'PRT QTY = {count:03d}'.encode('ascii') in data else None

    # WITHOUT DATE first: stock opens the list on WITH DATE.
    for count, index, label in ((1, 1, 'WITHOUT DATE'), (2, 0, 'WITH DATE')):
        _choose(camera, guide, PRINT_ORDER, 'PRINT ORDER (DPOF)', 3, index)
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scene_ids(camera, 'DPOFSETSTART', 'DPOFSETMODE')
                          and camera.render_probe()['ui_idle'] and camera.focalized_ui_menu.closed(camera.board),
                          'the PRINT ORDER editor', seconds=20, track_frames=False)
        with guide.step(f'Order {count} {label}'):
            camera.press('up', navigation=True, capture=False)
            camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'the copy count', seconds=10, track_frames=False)
            camera.press('ok', navigation=True, capture=False)
            camera.wait_until(lambda: camera.render_probe()['current_page'] == summary and order(count),
                              'the saved order', seconds=30, track_frames=False)
            data = order(count)
            assert (b'CFG DSC =' in data) == (index == 0), (label, data)
        camera.press('ok', navigation=True, capture=False)
        camera.wait_until(lambda: camera.render_probe()['current_page'] == playback and camera.render_probe()['ui_idle'],
                          'the playback display', seconds=20, track_frames=False)
