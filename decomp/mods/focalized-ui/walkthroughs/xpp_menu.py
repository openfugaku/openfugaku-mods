"""Focalized UI's REC menu in the X-Processor Pro layout.

An XPP body lists its shooting rows by section in one SHOOTING MENU by default. With GROUPED MENU
off it keeps its own menu organization (README, "The X-T20 REC menu in FocalUI's layout"): the stock
REC tabs, their rows and their order, drawn by the page. `default_menu` checks the menu a card
without the setting opens. The other guides turn GROUPED MENU off and check that layout against
stock's own tables: MENU opens the first tab, the rail visits every tab, each tab lists stock's rows
with stock's captions in stock's order, and DISP/BACK returns to REC.
"""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import menu_activity
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import card_files, settings_loaded

from tools.focalized_ui.observation import ROW_FOCUS

from .hero import _page_title, _wait_focalized_ui_page

# The XPP root links this; the X70-family session menus do not.
XPP_ROOT = 'FM_XppFocal_root'
# GROUPED MENU's row: a build without it has stock's organization only.
GROUPED_ITEM = 'grouped_menu_item'
GROUPED_TITLE = 'SHOOTING MENU'
UNGROUPED = {'FUJIMOD/SETTINGS.JSN': json.dumps({'ui': {'grouped_shooting_menu': False}}).encode('ascii')}

# The stock REC tabs whose rows a page lists, in stock's tab order. A tab is found by its stock
# rows, not its title: the bodies title SET-UP differently. MY MENU is not here: its rows are the
# owner's choice, not a stock table.
REC_TABS = ('IMAGE QUALITY', 'AF/MF', 'SHOOTING', 'FLASH', 'MOVIE', 'SET-UP')


def _stock_tabs(camera):
    """The row captions of each stock REC tab table, in stock's tab order, without MY MENU:
    its table lists the owner's slots, none of which carries a stock caption."""
    graph = camera.menu_graph
    tabs, slots = [], 0
    for row in graph.root_tab_rows():
        captions = [graph.row_label(item) for item in graph.table(row['child'])['rows']]
        if captions and not any(captions):
            slots += 1
            continue
        tabs.append(captions)
    if slots != 1 or len(tabs) != len(REC_TABS):
        raise AssertionError(f'Stock lists {len(tabs)} REC tab tables and {slots} MY MENU tables, '
                             f'the guide {len(REC_TABS)} and 1 (first rows {[rows[:1] for rows in tabs]})')
    return tabs


def _page(camera, description, predicate):
    return _wait_focalized_ui_page(camera, description, predicate)


def _label(page):
    return page.text(page.focused_label)


def _caption(label):
    """A label as stock's caption reader gives it: without the stock icon glyphs (private-use
    code points, AF POINT DISPLAY's zone and wide marks) the page draws beside the text."""
    return ''.join(letter for letter in label if not 0xf000 <= ord(letter) <= 0xf8ff).strip()


def _summary(page):
    return dict(title=_page_title(page), focused=page.focused, items=page.item_count,
                rail=page.rail_focused, label=_label(page), value=page.text(page.focused_value))


def _shows(page, captions):
    """The page lists this stock tab's rows and focuses one of them."""
    return (page.item_count == len(captions) and page.focused < len(captions)
            and _caption(_label(page)) == (captions[page.focused] or _caption(_label(page))))


def _first_focus(camera, page):
    """Focus starts on the first row it can land on (a tab can begin with a disabled row)."""
    focusable = _focusable(camera)
    assert focusable.count(True) and page.focused == focusable.index(True), (_summary(page), focusable)
    return focusable


def _focusable(camera):
    """Per listed row of the page on top, whether focus can land on it (not a disabled row)."""
    seen = camera.focalized_ui_menu.observed(camera.board)
    assert seen is not None and not seen.truncated, 'the page publishes every row'
    return [bool(seen.row_status[index] & ROW_FOCUS) for index in range(seen.row_count)]


def _open(camera, guide, stock):
    if GROUPED_ITEM in camera.symbols:
        # MENU takes its grouping as it opens, and the SD card is read only once REC is idle.
        settings_loaded(camera, 'FM_XppFocal_uiSettings')
    with guide.step('Press MENU to open IMAGE QUALITY SETTING'):
        camera.press('menu', navigation=True, capture=False)
        page = _page(camera, 'the first REC tab', lambda p: p.depth == 1 and p.item_count > 0)
    assert not page.rail_focused and _shows(page, stock[0]), _summary(page)
    _first_focus(camera, page)
    return page


def open_default(camera, guide):
    """MENU with the build's own settings: the grouped SHOOTING MENU, or stock's first tab where the
    build cannot group."""
    if GROUPED_ITEM not in camera.symbols:
        return _open(camera, guide, _stock_tabs(camera))
    with guide.step('Press MENU to open the SHOOTING MENU'):
        camera.press('menu', navigation=True, capture=False)
        page = _page(camera, 'the grouped SHOOTING MENU', lambda p: p.depth == 1 and p.item_count > 0)
    assert _page_title(page) == GROUPED_TITLE and not page.rail_focused, _summary(page)
    _first_focus(camera, page)
    return page


def _rail_to(camera, guide, stock, tab):
    """From the rows of the first tab: LEFT, DOWN to `tab`, RIGHT. A tab shows its first row."""
    with guide.step('Press LEFT to focus the tab rail'):
        camera.press('left', navigation=True, capture=False)
        page = _page(camera, 'the rail', lambda p: p.rail_focused)
    titles = [_page_title(page)]
    for index in range(1, tab + 1):
        captions = stock[index]
        with guide.step(f'Press DOWN to show the {REC_TABS[index]} tab'):
            camera.press('down', navigation=True, capture=False)
            page = _page(camera, f'the {REC_TABS[index]} tab',
                         lambda p, captions=captions: p.rail_focused and _page_title(p) != titles[-1]
                         and _shows(p, captions))
        _first_focus(camera, page)
        titles.append(_page_title(page))
    assert len(set(titles)) == len(titles) and all(titles), titles
    with guide.step(f'Press RIGHT to return to the rows of {REC_TABS[tab]}'):
        camera.press('right', navigation=True, capture=False)
        page = _page(camera, 'the rows', lambda p: not p.rail_focused)
    guide.report['tab_titles'] = titles
    return page


def _close(camera, guide):
    with guide.step('Press DISP/BACK to close the menu'):
        camera.press('back', navigation=True, capture=False)
        record = camera.catalog.modes['record']
        camera.wait_until(lambda: (not camera.focalized_ui_display.owns_display(camera.board)
                                   and camera.mode() == record and camera.menu_graph.current() is None),
                          'REC after DISP/BACK', seconds=5)


def _walk(camera, guide, tab):
    """DOWN through the tab: focus visits every row focus can land on, in stock's order, and
    each shows stock's caption."""
    stock = _stock_tabs(camera)
    page = _open(camera, guide, stock)
    if tab:
        page = _rail_to(camera, guide, stock, tab)
    name, captions = REC_TABS[tab], stock[tab]
    title = _page_title(page)
    assert _shows(page, captions), _summary(page)
    focusable = _first_focus(camera, page)
    assert len(focusable) == len(captions), (name, focusable)
    shown = {page.focused: _label(page)}
    for index in [at for at, can in enumerate(focusable) if can][1:]:
        with guide.step(f'Press DOWN to {captions[index] or f"row {index + 1}"}'):
            camera.press('down', navigation=True, capture=False)
            page = _page(camera, f'{name} row {index + 1}',
                         lambda p, index=index: not p.rail_focused and p.focused == index)
        assert _page_title(page) == title, _summary(page)
        shown[index] = _label(page)
    # A row stock captions through a mod record (FUJIMOD SET-UP) has no stock caption to compare.
    differ = [(index, captions[index], label) for index, label in shown.items()
              if not label or captions[index] is not None and _caption(label) != captions[index]]
    assert not differ, (name, differ)
    guide.report.setdefault('rows', {})[name] = dict(
        title=title, shown=[shown.get(index) for index in range(len(captions))],
        disabled=[captions[index] for index, can in enumerate(focusable) if not can])
    _close(camera, guide)


@needs_linked(XPP_ROOT, GROUPED_ITEM)
@walkthrough('MENU opens the grouped SHOOTING MENU and DISP/BACK closes it', role='test',
             feature='focalized_ui')
def default_menu(camera, guide):
    longest = max(len(rows) for rows in _stock_tabs(camera))
    page = open_default(camera, guide)
    assert page.item_count > longest, _summary(page)
    _close(camera, guide)


@card_files(UNGROUPED)
@needs_linked(XPP_ROOT)
@walkthrough('MENU opens IMAGE QUALITY SETTING and DISP/BACK closes it', role='test',
             feature='focalized_ui')
def open_close(camera, guide):
    _open(camera, guide, _stock_tabs(camera))
    _close(camera, guide)


@card_files(UNGROUPED)
@needs_linked(XPP_ROOT)
@walkthrough('The rail shows every REC tab in stock order', role='test', feature='focalized_ui')
def tab_rail(camera, guide):
    stock = _stock_tabs(camera)
    _open(camera, guide, stock)
    page = _rail_to(camera, guide, stock, len(REC_TABS) - 1)
    assert _shows(page, stock[-1]) and not page.rail_focused, _summary(page)
    _close(camera, guide)


def _tab_walk(tab, name):
    @card_files(UNGROUPED)
    @needs_linked(XPP_ROOT)
    @walkthrough(f'Walk the {REC_TABS[tab]} tab row by row', role='test', feature='focalized_ui')
    def walk(camera, guide):
        _walk(camera, guide, tab)
    walk.__name__ = walk.__qualname__ = name
    return walk


walk_image_quality = _tab_walk(0, 'walk_image_quality')
walk_af_mf = _tab_walk(1, 'walk_af_mf')
walk_shooting = _tab_walk(2, 'walk_shooting')
walk_flash = _tab_walk(3, 'walk_flash')
walk_movie = _tab_walk(4, 'walk_movie')
walk_setup = _tab_walk(5, 'walk_setup')


@card_files(UNGROUPED)
@needs_linked(XPP_ROOT, 'touch_panel_dispatch_record_hook')
@walkthrough('Menu keys and touches postpone AUTO POWER OFF; the open menu does not', role='test',
             feature='focalized_ui')
def activity(camera, guide):
    stock = _stock_tabs(camera)
    menu_activity.check(camera, guide, restarts=('ui_auto_power_off_arm', 'ui_display_off_policy'),
                        open_menu=lambda: _open(camera, guide, stock),
                        press=lambda key: camera.press(key.lower(), navigation=True, capture=False),
                        clock_hz=camera.ticks_per_second)
    _close(camera, guide)
