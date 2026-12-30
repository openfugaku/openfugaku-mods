"""PLAYBACK and Fn on the deepest mod card page behave as on the first.

The custom aspect-ratio page (SHOOTING MENU > SHAPE & ASPECT > EDIT
ASPECT RATIOS > ratio) is a nested card page (see "Stock menu root IDs" in DESIGN.md).
An unqualified root is a stock menu kind that stock acts on by id: it left the card drawn
over REC after a shutter half-press. Each case presses a key on AUTOFOCUS
SETTING, a stock SHOOTING MENU submenu, and then on SHAPE & ASPECT (the
first qualified root) or the ratio page, requires the same outcome, requires
REC with no card drawn once shooting resumes, and requires the menu to open
again.
"""
from fujimod.walkthroughs import ref, walkthrough
from emulator.viewer.shutter import TICKS_PER_SECOND
from tools.walkthroughs.fixtures import card_files, ordinary_still_inputs
from .shutter import _aspect_files
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.framing.rows import ratio_page
from tools.walkthroughs.target import stock_setting_row

# The stock reference is a SHOOTING MENU submenu: SET-UP menus run in another
# UI mode, so their outcome differs from a SHOOTING MENU card page for any key.
# Its row key differs per body (X70 0x8d, X100T 0x90), so name it by the
# stock setting it opens.
AF_SETTING = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_REC_AUTO_FOCUS')
FIRST_PAGE = 'shape_item'
DEEP_PAGE = ratio_page(1)
# A mod action the Wi-Fi function button can take in BUTTON SETTING.
MOD_ACTION = 'raw_view_action'
BUTTON_SETTING = ref(menu=0x2a)
WIFI_BUTTON = ref(menu=0x2a, key=5)
SETTLE_SECONDS = 1.0


def _wait(camera, seconds, description):
    until = camera.board.virtual_ticks + int(seconds*TICKS_PER_SECOND)
    camera.wait_until(lambda: camera.board.virtual_ticks >= until, description,
                      seconds=seconds + 1, until_tick=until)


def _assign_wifi_button(camera, guide, item):
    with guide.step(t'Choose {BUTTON_SETTING.path()}'):
        camera.select_menu_item(BUTTON_SETTING)
    camera.open_menu_item(BUTTON_SETTING)
    with guide.step(t'Choose {WIFI_BUTTON.path(relative_to=BUTTON_SETTING)}'):
        camera.select_menu_item(WIFI_BUTTON)
    camera.open_menu_item(WIFI_BUTTON)
    menu = camera.menu()
    keys = [row['value'] for row in menu['raw_items']]
    key = camera.assignment_key(item)
    start, target = keys.index(menu['selected_item']['value']), keys.index(key)
    direction = 'up' if (start - target) % len(keys) < (target - start) % len(keys) else 'down'
    with guide.step(t'Choose {ref(menu=item)}'):
        camera.until(direction, lambda current: current['selected_item']['value'] == key, len(keys))
    camera.press('menu')
    binding = camera.word(camera.symbols['assigned'] + 4*5)
    assert binding and camera.word(binding + camera.inventory.qfn['owner']) == camera.symbols[item], (
        f'{item} is not assigned to the Wi-Fi function button')
    camera.return_to_shooting()


def _outcome(camera):
    """What the photographer sees: a menu, the UI mode, and REC without a card."""
    record = camera.catalog.modes['record']
    mode = camera.session.sample(False)['ui']['mode']
    shown = camera.menu_is_open()
    return dict(menu=shown, mode=mode,
                shooting=None if shown or mode != record else camera.shooting_display())


def _assert_rec_without_card(camera, where):
    record = camera.catalog.modes['record']
    mode = camera.session.sample(False)['ui']['mode']
    assert not camera.menu_is_open(), f'{where}: a menu is still open after returning to shooting'
    assert mode == record, f'{where}: UI mode {mode} after returning to shooting; expected REC {record}'
    assert camera.shooting_display(), (
        f'{where}: scene {camera.render_probe()["current_page"]:#x} is drawn over REC')


def _open(camera, guide, page):
    with guide.step(t'Choose {page.path()}' if not isinstance(page, str) else f'Choose {page}'):
        camera.select_menu_item(page)
    camera.open_menu_item(page)
    # A page Focalized UI computes is none of stock's menus: it has no id.
    return camera.menu()['menu_id'] or 0


def _press_on(camera, guide, page, press, label, back):
    """Open the page, press, return to shooting; the outcome after the press."""
    menu_id = _open(camera, guide, page)
    name = page if isinstance(page, str) else 'AUTOFOCUS SETTING'
    with guide.step(f'Press {label}'):
        press(camera)
    with guide.step(f'{SETTLE_SECONDS:g} s later'):
        _wait(camera, SETTLE_SECONDS, f'settle after {label}')
    outcome = _outcome(camera)
    if outcome['shooting'] is False:
        raise AssertionError(f'{name} (menu id {menu_id:#x}): scene '
                             f'{camera.render_probe()["current_page"]:#x} drawn over REC after {label}')
    with guide.step('Return to shooting'):
        back(camera, outcome)
        _wait(camera, SETTLE_SECONDS, 'settle in shooting')
    _assert_rec_without_card(camera, f'{name} (menu id {menu_id:#x}) after {label}')
    return menu_id, outcome


def _reopen(camera, guide):
    """The menu opens again after shooting resumed, then closes."""
    with guide.step(f'Open the menu again and choose {FIRST_PAGE}'):
        camera.select_menu_item(FIRST_PAGE)
    camera.half_press_shutter()
    _wait(camera, SETTLE_SECONDS, 'settle in shooting')
    _assert_rec_without_card(camera, 'the reopened SHOOTING MENU')


def _check(camera, guide, page, press, label, back):
    """The key on AUTOFOCUS SETTING, then on page: the same outcome."""
    stock_id, stock = _press_on(camera, guide, AF_SETTING, press, label, back)
    page_id, outcome = _press_on(camera, guide, page, press, label, back)
    guide.report['page_keys'] = dict(key=label, page=page, stock=dict(stock, menu_id=stock_id),
                                     outcome=dict(outcome, menu_id=page_id))
    assert outcome == stock, f'{label} on {page} ({page_id:#x}): {outcome}; on AUTOFOCUS SETTING: {stock}'
    _reopen(camera, guide)
    return page_id


def _fn(camera):
    camera.press('fn')


def _leave_playback(camera, outcome):
    assert outcome['mode'] == camera.playback_ui_mode, (
        f'PLAYBACK did not enter playback: {outcome}')
    camera.half_press_shutter()


def _leave_menu(camera, outcome):
    camera.half_press_shutter()


def _playback(page):
    def run(camera, guide):
        if hasattr(camera, 'prepare_still_capture'):
            camera.prepare_still_capture()
        with guide.step('Take a picture to play back'):
            photo = camera.take_photo()
        # Stock playback must decode and show the picture: the native proof of entry.
        return _check(camera, guide, page, lambda camera: camera.enter_playback(photo), 'PLAYBACK', _leave_playback)
    return run


def _fn_stock(page):
    def run(camera, guide):
        return _check(camera, guide, page, _fn, 'the Wi-Fi function button', _leave_menu)
    return run


def _fn_mod_action(page):
    def run(camera, guide):
        _assign_wifi_button(camera, guide, MOD_ACTION)
        return _check(camera, guide, page, _fn, 'the Wi-Fi function button', _leave_menu)
    return run


CASES = (('playback', 'Press PLAYBACK', _playback),
         ('fn_stock', 'Press the Wi-Fi function button, with its stock role,', _fn_stock),
         ('fn_mod_action', 'Press the Wi-Fi function button, bound to RAW VIEW,', _fn_mod_action))
PAGES = (('first_page', 'on SHAPE & ASPECT', FIRST_PAGE),
         ('deep_page', 'on the deepest card page', DEEP_PAGE))


def _case(title, body, page):
    @walkthrough(f'{title} {page[1]}', role='test')
    def case(camera, guide):
        menu_id = body(page[2])(camera, guide)
        if page[2] == DEEP_PAGE:
            guide.report['deep_page_root'] = menu_id
    case.walkthrough_factory = True
    case = card_files(_aspect_files(1))(case)
    case = ordinary_still_inputs(case) if body is _playback else case
    # The pages are SHAPE & ASPECT (surround-view) and the aspect-ratio editor;
    # the mod action is RAW VIEW.
    owners = ('surround-view', 'aspect-ratio', *(('raw-view',) if body is _fn_mod_action else ()))
    return needs_built(*owners)(case)


for _name, _title, _body in CASES:
    for _page in PAGES:
        globals()[f'{_name}_{_page[0]}'] = _case(_title, _body, _page)
