"""Parent repaint regression: native edits, returns and a fresh-parent pixel oracle.

Each result is compared with the same parent rebuilt by closing/reopening the
menu, after the edit. No screenshot fixtures or cursor/settings writes.
A shutter half-press closes the menu instead; stock's MENU then reopens its
tab list at the remembered row, whatever page was open (PHOTOMETRY's popup,
AF MODE under AF/MF SETTING, SOUND SET-UP). Those cases press MENU after the
half-press, in every menu theme, and compare the whole reopened screen (title,
row labels, values, footer: no live-view FujiMod version, an active cursor)
with the same list reopened after a half-press on the list itself.
MENU/OK is one physical button on X70; `ok` and `menu` deliberately exercise
that same native key. Failures remain failures, including unsupported stock
submenus. Run the complete matrix on the integration image, not a fixture mod.
"""
from io import BytesIO

import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.text_entry import drawn_texts
from decomp.mods.recipes.walkthroughs._fixtures import LIBRARY_CARD, WRITABLE_CARD
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.rows import CUSTOM_RATIO_ENABLED, RATIO_EDITOR, ratio_page
from decomp.mods.recipes.walkthroughs._helpers import (action, on_page, open_edit_row, open_library,
                                                       wait_card)
from .shutter import _aspect_files, _fujimod_children
from tools.walkthroughs.target import built, compiled_menu_items, stock_setting_row
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.menu_style import choices, offered

# Every custom page and popout reached from the SHOOTING MENU, plus two stock
# controls: a value popout (PHOTOMETRY) and a nested stock page (AF MODE).
# DIGITAL FOCAL LENGTH (X70 0x6b) is a stock popout with relabeled choices.
# Rows are named by the stock setting they open; keys differ per body (X70
# PHOTOMETRY 0x14, X100T 0x13) and X100T has no DIGITAL FOCAL LENGTH.
def _shooting_key(name):
    try:
        return stock_setting_row('ui_shooting_menu_node', name).key
    except ValueError:
        return None


STOCK = tuple(key for key in map(_shooting_key, ('UI_SETP_PHOTOMETRYMODE', 'UI_SETP_SUPER_RESOLUTION_ZOOM_STEP'))
              if key is not None)
_AF = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_REC_AUTO_FOCUS')
_AF_MODE = stock_setting_row(_AF, 'UI_SETP_FOCUS')
STOCK_SUBMENUS = ((_AF.key, _AF_MODE.key),)
# The ratio list's first row, a custom ratio on _aspect_files(0)'s SD card.
FIRST_RATIO = ratio_page(0)
# HALATION is a row of SHOOTING MENU > FILM EFFECTS; its parent is that card.
CARDS = ('film_grain_effect_item', 'color_chrome_item', 'halation_item',
         'd_range_priority_item', 'fujimod_page_item', 'shape_item',
         RATIO_EDITOR, FIRST_RATIO,
         'recipes_edit_save')
# TONE CURVE mounts its own screen rather than a declarative card page.
EXTRA = ('tone_curve_item',)
# The mod each card belongs to: its cases run where the build links that mod.
OWNERS = {'film_grain_effect_item': 'film-grain', 'color_chrome_item': 'color-chrome',
          'halation_item': 'halation', 'd_range_priority_item': 'd-range-priority',
          'shape_item': 'surround-view', RATIO_EDITOR: 'aspect-ratio',
          FIRST_RATIO: 'aspect-ratio', 'recipes_edit_save': 'recipes',
          'tone_curve_item': 'tone-curve',
          # DIGITAL FOCAL LENGTH: the stock popout digital-focal-length relabels.
          0x6b: 'digital-focal-length'}
MENU_RECT = (100, 48, 705, 408)
SCREEN_RECT = (0, 0, 720, 480)
# MENU THEME's styles; without the mod only the stock style (0) exists.
THEMES = (0, 1)
HALF_PRESS_THEMES = (0, 1, 2, 3, 4)
# ov48b_updates.busy (X70 1.10 0x00c9f5c0 + 0x4be0): a rendered frame is
# queued and not yet on the display.
OV48B_UPDATES_BUSY = 0x4be0
# lib/menu repaints a list no render has drawn by the next poll tick
# (overlay_poll_tick, 125 ms); sample after one such period.
SETTLE_SECONDS = 0.15


def _choose(camera, guide, option):
    if 'menu_style_item' not in camera.symbols:
        # Without MENU STYLE the stock style is the only one.
        assert option == 0, 'MENU STYLE is not in this build'
        return
    try:
        camera.select_menu_item('menu_style_item')
    except ValueError:
        # A linked library can declare the row without installing it in this image.
        assert option == 0, 'MENU STYLE is not in this build'
        return
    camera.open_menu_item('menu_style_item')
    # An option's value is its place among the linked styles, which is the
    # style's number only where FUJIMOD is not offered first.
    place = choices(camera).index(option)
    current = camera.menu()['selected_item']['value']
    if current != place:
        camera.until('up' if place < current else 'down',
                     lambda menu: menu['selected_item']['value'] == place, 5)
    camera.press('menu')
    assert camera.word('x70_menu_style_selected') == option


def _settle(camera):
    """Wait until the menu has drawn the last input: one poll-tick period,
    then no rendered frame still queued for the display. A capture taken
    while the latest frame is queued shows the frame before it."""
    from emulator.viewer.native_menu import TICKS_PER_SECOND
    end = camera.board.virtual_ticks + round(SETTLE_SECONDS * TICKS_PER_SECOND)
    busy = camera.symbols['ov48b_updates'] + OV48B_UPDATES_BUSY
    camera.wait_until(lambda: camera.board.virtual_ticks >= end and not camera.word(busy),
                      'menu drawing settled', seconds=3, until_tick=end)


def _pixels(camera, rect=MENU_RECT):
    png = camera._capture(allow_selection_change=True).png()
    with Image.open(BytesIO(png)) as image:
        return np.asarray(image.convert('RGB').crop(rect), dtype=np.int16)


def _menu_after_half_press(camera, guide, step):
    """Press MENU in live view after a half-press; sample the settled menu."""
    try:
        camera.press('menu', navigation=True)
        failure = None
    except TimeoutError as error:
        failure = error
    else:
        _settle(camera)
    # On record before the assertions, including a menu that never became ready.
    with guide.step(step):
        pass
    if failure:
        raise AssertionError(f'MENU after the half-press did not reopen an active menu: {failure}')
    active = camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active'])
    assert camera.menu_is_open() and active, 'MENU after the half-press left the menu cursor inactive'
    pointer = camera.menu()['pointer']
    assert pointer not in set(camera._nodes().values()), \
        ('MENU after the half-press reopened a mod page; stock reopens its tab list', hex(pointer))
    return _rows(camera), _assert_parent(camera), _pixels(camera, SCREEN_RECT)


def _half_press_reopen(camera, guide, entry, theme):
    """Stock's reopen after S1, compared with the same list reopened after S1
    from the list itself: labels, values, title, footer and cursor band."""
    actual_rows, actual_text, actual = _menu_after_half_press(camera, guide, 'MENU after the half-press')
    camera.half_press_shutter()
    assert not camera.menu_is_open() and camera.shooting_display()
    fresh_rows, fresh_text, fresh = _menu_after_half_press(
        camera, guide, 'The same list after a half-press on the list')
    assert actual_rows == fresh_rows, (actual_rows, fresh_rows)
    assert actual_text == fresh_text, (actual_text, fresh_text)
    changed = np.any(actual != fresh, axis=2)
    guide.report['half_press_reopen'] = dict(entry=str(entry), theme=theme, changed_pixels=int(changed.sum()))
    assert not changed.any(), 'Reopened menu differs from the stock list reopened after a half-press'


def _assert_parent(camera):
    """Read the actual row mask and completed text, without requesting redraw."""
    menu = camera.menu()
    if 'tone_curve_item' not in camera.symbols:
        # SHADOW TONE is a stock row; only TONE CURVE hides it.
        return drawn_texts(camera)
    shadow_key = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_SHADOW',
                                   firmware=camera.catalog.firmware_id).key
    if menu['pointer'] == camera.symbols['ui_shooting_menu_node']:
        shadow = [status for row, status in zip(menu['raw_items'], menu['item_statuses'])
                  if row['value'] == shadow_key]
        assert shadow == [3], ('SHADOW TONE must stay hidden', shadow)
    texts = drawn_texts(camera)
    assert not any(text == 'SHADOW' or 'SHADOW TONE' in text for text in texts), texts
    return texts


def _rows(camera):
    menu = camera.menu()
    return (menu['pointer'], menu['cursor'], menu['raw_items'], menu['item_statuses'])


def _edit(camera):
    """Move one native choice; descend only from a declared card page.

    Stock popup choices can themselves have children (WB SHIFT, AUTO ISO).
    Following them recursively changes the screen under test and can launch
    an action instead of editing the popup that the case actually opened.
    """
    menu = camera.menu()
    pages = {camera._nodes().get(item['address']) for item in camera.inventory.items.values()
             if item['page']}
    if menu['pointer'] in pages:
        camera.press('right', navigation=True)
    before = camera.menu()['selected_item']['value']
    camera.press('down', navigation=True)
    after = camera.menu()['selected_item']['value']
    if after == before:
        camera.press('up', navigation=True)
        after = camera.menu()['selected_item']['value']
    assert after != before, 'Native choice did not move'


def _select(camera, guide, entry, target):
    if entry == 'recipes_edit_save':
        wait_card(camera, count=10)
    camera.select_menu_item(target)


def _change(camera, guide, entry):
    if entry == 'tone_curve_item':
        from importlib import import_module
        tone = import_module('decomp.mods.tone-curve.walkthroughs.tone_curve')
        before = tone.stock(camera)
        camera.press('down' if before[0] == 2 else 'up')
        assert tone.stock(camera) != before
    elif entry in (RATIO_EDITOR, FIRST_RATIO):
        if entry == RATIO_EDITOR:
            camera.open_menu_item(FIRST_RATIO)
        camera.select_menu_item(CUSTOM_RATIO_ENABLED)
        camera.press('menu')
    else:
        # These stock containers start with an action or another submenu.
        # Select a real editable row instead of opening the first row blindly.
        stock_leaf = {_AF.key: (_AF_MODE.menu, _AF_MODE.key)}
        if entry in stock_leaf:
            node, key = stock_leaf[entry]
            camera.open_menu_item(ref(menu=node, key=key))
        if entry == 'recipes_edit_save':
            open_library(camera, guide, 0)
            action(camera, guide, 'recipes_setting_edit')
            camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)
            open_edit_row(camera, 6)
        _edit(camera)
        if entry == 'd_range_priority_item':
            # The choice commits on the exit key: action_write posts the apply to
            # the UI task (menu.c -> x70_menu_post), so the parent's locked
            # HIGHLIGHT/DRANGE rows change a dispatch after the return. Record the
            # selected mode; _case waits for it to land before sampling.
            guide.report['d_range_priority_target'] = camera.menu()['selected_item']['value']


def _discard_edited_recipe(camera):
    """Leaving an edited recipe asks Save Changes To <name>?; Discard (RIGHT,
    MENU) closes that review without writing the file, so the fresh comparison
    starts from the saved value."""
    review = camera.symbols.get('x70_dialog_review_state')
    if not review or camera.word(review) != 1:
        return
    camera.press('right')
    camera.press('menu')
    camera.wait_until(lambda: camera.word(review) != 1, 'review closed after discarding', seconds=15)


def _target(camera, entry):
    if isinstance(entry, str):
        return ref(menu=entry)
    if isinstance(entry, int):
        return ref(menu='ui_shooting_menu_node', key=entry)
    stock = camera._menu_references().stock
    pointer = stock.pointer('ui_shooting_menu_node')
    via = None
    for key in entry:
        target = ref(menu=stock.nodes[pointer]['code'], key=key, via=via)
        pointer = stock.row(pointer, key)['child']
        via = target
    return target


def _case(entry, theme, exit_key):
    title = (f'{entry}: MENU after a half-press, theme {theme}' if exit_key == 'half_press' else
             f'{entry}: parent after {exit_key}, theme {theme}')

    @walkthrough(title, role='test')
    def case(camera, guide):
        _choose(camera, guide, theme)
        camera.return_to_shooting()
        target = _target(camera, entry)
        _select(camera, guide, entry, target)
        parent = _rows(camera)
        # Each step only navigates; its screenshot is taken before the
        # assertions below, so a failing parent is still on record.
        with guide.step('Open the page over the SHOOTING MENU'):
            if entry == 'tone_curve_item':
                # This activation mounts an overlay; it has no child cursor.
                camera.press('right', navigation=True)
                from importlib import import_module
                from tools.walkthroughs.target import selected
                # TONE CURVE's guide module reads the walkthrough target and the
                # built mods at import, which a running guide has not set.
                manifest = camera.inventory.manifest
                with selected(camera.catalog.firmware_id, [row['name'] for row in manifest['mods']]
                              + ['lib-' + row['name'] for row in manifest.get('libs', [])]):
                    tone = import_module('decomp.mods.tone-curve.walkthroughs.tone_curve')
                tone.wait_screen(camera, True)
            else:
                camera.open_menu_item(target)
        # The parent drawn under the popout: no hidden SHADOW TONE row.
        _assert_parent(camera)
        _change(camera, guide, entry)
        if exit_key == 'half_press':
            with guide.step('Half-press the shutter'):
                camera.half_press_shutter()
            assert not camera.menu_is_open() and camera.shooting_display()
            _half_press_reopen(camera, guide, entry, theme)
            return
        with guide.step(f'Return with {exit_key}'):
            camera.press('back' if exit_key == 'back' else 'menu')
            # A choice returns to its card first. Ascend with real BACK
            # presses; never select/repaint the parent before sampling it.
            for _ in range(8):
                if not camera.menu_is_open() or camera.menu()['pointer'] == parent[0]:
                    break
                camera.press('back')
                _discard_edited_recipe(camera)
        _settle(camera)
        if entry == 'd_range_priority_item' and exit_key != 'back':
            # OK and MENU commit the choice and post its apply to the UI task
            # (menu.c action_write -> x70_menu_post): the parent's locked
            # HIGHLIGHT/DRANGE rows change a dispatch later. BACK cancels, so
            # nothing changes. Wait for the mode to land and the parent rows
            # to lock before sampling.
            target_mode = guide.report['d_range_priority_target']
            locked_rows = {stock_setting_row('ui_shooting_menu_node', name,
                                             firmware=camera.catalog.firmware_id).key
                           for name in ('UI_SETP_DRANGE', 'UI_SETP_HIGHLIGHT')}

            def applied():
                if camera.word('d_range_priority') != target_mode:
                    return False
                menu = camera.menu()
                # A row that replaces a stock one keeps its key; X-E2 lists the hidden stock row after it.
                locked = {row['value'] for row, status in zip(menu['raw_items'], menu['item_statuses'])
                          if status == 2}
                return locked_rows <= locked

            camera.wait_until(applied, 'D RANGE PRIORITY applied', seconds=5)
        with guide.step('Parent after the return'):
            pass
        assert camera.menu()['pointer'] == parent[0], ('Did not return to the opener parent', camera.menu())
        actual_rows = _rows(camera)
        actual_text = _assert_parent(camera)
        actual = _pixels(camera)
        camera.half_press_shutter()
        _select(camera, guide, entry, target)
        _settle(camera)
        with guide.step('The same parent opened fresh from shooting'):
            pass
        fresh_rows = _rows(camera)
        fresh_text = _assert_parent(camera)
        fresh = _pixels(camera)
        assert actual_rows == fresh_rows, (actual_rows, fresh_rows)
        assert actual_text == fresh_text, (actual_text, fresh_text)
        changed = np.any(actual != fresh, axis=2)
        guide.report['parent_repaint'] = dict(entry=str(entry), theme=theme, exit=exit_key,
                                              changed_pixels=int(changed.sum()))
        assert not changed.any(), 'Returned parent differs from fresh labels/values/backing pixels'
    case.walkthrough_factory = True
    files = LIBRARY_CARD if entry == 'recipes_edit_save' else WRITABLE_CARD | _aspect_files(0)
    case = offered(theme, card_files(files)(case))
    return needs_built(OWNERS[entry])(case) if entry in OWNERS else case


_compiled = compiled_menu_items()
_cards = tuple(entry for entry in CARDS if entry != 'fujimod_page_item' or
               _compiled is None or _compiled.intersection(_fujimod_children))
# A built mod can present its setting without the card (the X-E2S's COLOR
# CHROME rows): there is no card row to open. A mod the build leaves out is
# reported by needs_built instead.
_cards = tuple(entry for entry in _cards if _compiled is None or entry in _compiled
               or entry in OWNERS and not built(OWNERS[entry]))
for _entry in (*STOCK, *STOCK_SUBMENUS, *_cards, *EXTRA):
    for _exit in ('back', 'ok', 'half_press', 'menu'):
        for _theme in HALF_PRESS_THEMES if _exit == 'half_press' else THEMES:
            globals()[f'{_entry if isinstance(_entry, str) else hex(_entry) if isinstance(_entry, int) else "_".join(hex(key) for key in _entry)}_{_theme}_{_exit}'] = _case(_entry, _theme, _exit)
