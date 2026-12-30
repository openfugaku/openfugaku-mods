"""The list behind an option popup, on every SHOOTING MENU and SET-UP page,
in every theme: stock collapses the list into a column left of the popup.
Every row in it keeps the list's icon; in SHOOTING MENU an unselected row
shows its value (cut at the popup, AUTO -> AUT) and the popup's own row its
name, in SET-UP every row its name. No row is blank where the list has text,
none appears that the list does not show (SHADOW TONE, which TONE CURVE
replaces), and the tab strip's focus leaves the list's rows unchanged and
returns to the same row.

Each page's list, its popup and (from a stock row) the tab-strip focus are
compared in pixels (parent_column.py): mod rows and stock rows alike."""
import json

from tools.walkthroughs.target import stock_setting_row
from tools.walkthroughs.applicability import needs_linked
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import SETTINGS, card_files
from tools.walkthroughs.menu_style import offered

from .parent_column import column_rows, compare, compare_lists, list_rows

THEMES = ('stock', 'x100vi', 'cupertino', 'teenage', 'eva01')
SHOOTING, SETUP = 'ui_shooting_menu_node', 'ui_setup_menu_node'


def _node(camera, pointer):
    from emulator.viewer.stock_menu import descriptor
    return descriptor(lambda a, s: camera.board.read_memory(a, s, 0), pointer, camera.catalog.menu_layout,
                      root_count=camera.catalog.data['menus']['root_count'])


def _opens_popup(camera, row):
    """The row's child is an option popup: a node with the list's menu
    index whose rows are all leaves."""
    if not row['child_pointer']:
        return False
    try:
        child = _node(camera, row['child_pointer'])
    except ValueError:
        return False
    return (child['menu_id'] == camera.menu()['menu_id'] and bool(child['raw_items'])
            and all(not r['child_pointer'] for r in child['raw_items']))


def _reference(camera, symbol, key):
    """A stock row by key, a mod row by its declaration."""
    node = camera.symbols[symbol]
    for item in camera.inventory.items.values():
        if item.get('parent') == node and item.get('key') == key and not item.get('parent_item'):
            return item['name'], False
    return ref(menu=symbol, key=key), True


def _screen(camera, guide, title):
    from PIL import Image
    import numpy as np
    with guide.step(title):
        pass
    return np.asarray(Image.open(camera.output / guide.report['steps'][-1]['screenshot']).convert('RGB'))


def pages(camera, guide, symbol, name, first, last, values):
    menu = camera.menu()
    statuses = dict(zip([r['value'] for r in menu['raw_items']], menu['item_statuses']))
    visible = [r for r in menu['raw_items'] if statuses[r['value']] != 3]
    per = menu['rows_per_page']
    found = guide.report.setdefault('parent_column', [])
    problems = []
    for page in range(first, min(last, (len(visible) + per - 1) // per) + 1):
        rows = visible[(page - 1) * per:page * per]
        # A stock row first: LEFT there moves focus to the tab strip.
        candidates = [(index, row) for index, row in enumerate(rows)
                      if not statuses[row['value']] and _opens_popup(camera, row)]
        candidates.sort(key=lambda pair: not _reference(camera, symbol, pair[1]['value'])[1])
        if not candidates:
            found.append(dict(menu=name, page=page, popup=None))
            continue
        index, row = candidates[0]
        item, stock = _reference(camera, symbol, row['value'])
        camera.select_menu_item(item)
        listed = list_rows(_screen(camera, guide, f'{name} {page}: list'))
        camera.press('right', navigation=True)
        assert camera.menu()['pointer'] == row['child_pointer'], (name, page, hex(row['value']))
        column = column_rows(_screen(camera, guide, f'{name} {page}: popup'))
        camera.press('left', navigation=True)
        disabled = {i for i, r in enumerate(rows) if statuses[r['value']]}
        result = compare(listed, column, index, values, disabled)
        entry = dict(menu=name, page=page, popup=hex(row['value']), selected=index, rows=len(listed),
                     icons=[r['icon'] for r in column], text=[r['text'] for r in column], problems=result)
        if stock and name == 'SHOOTING MENU':
            camera.press('left', navigation=True)
            assert camera.menu()['pointer'] == camera.address('tabs'), 'tab strip focus'
            tabs = list_rows(_screen(camera, guide, f'{name} {page}: tab strip focus'))
            camera.press('right', navigation=True)
            assert camera.menu()['selected_item']['value'] == row['value'], (name, page, 'RIGHT left the row')
            entry['tabs'] = compare_lists(listed, tabs, skip=(index,))
            result = result + [('tab focus',) + problem for problem in entry['tabs']]
        found.append(entry)
        problems += [(name, page) + problem for problem in result]
    assert not problems, ('Collapsed column differs from its list', problems)


def shooting_first(camera, guide):
    camera.return_to_shooting()
    camera.select_menu_item(stock_setting_row(SHOOTING, 'UI_SETP_DRANGE', firmware=camera.catalog.firmware_id))
    pages(camera, guide, SHOOTING, 'SHOOTING MENU', 1, 3, True)


def shooting_last(camera, guide):
    camera.return_to_shooting()
    camera.select_menu_item(stock_setting_row(SHOOTING, 'UI_SETP_DRANGE', firmware=camera.catalog.firmware_id))
    pages(camera, guide, SHOOTING, 'SHOOTING MENU', 4, 6, True)


def setup(camera, guide):
    camera.return_to_shooting()
    camera.select_menu_item(stock_setting_row(SETUP, 'UI_SETP_REC_SHOW', firmware=camera.catalog.firmware_id))
    pages(camera, guide, SETUP, 'SET-UP', 1, 6, False)


def _themed(body, title, option, name):
    @card_files({SETTINGS: json.dumps({'menu': {'style': THEMES[option]}}).encode()})
    @walkthrough(f'{title} in {THEMES[option].upper()}', role='test')
    def guide(camera, guide):
        assert camera.word('x70_menu_style_selected') == option
        body(camera, guide)
    guide.walkthrough_factory = True
    guide.__name__ = guide.__qualname__ = name
    # The collapsed parent column left of a popup is Focalized UI's rendering
    # of the stock list; a body without Focalized UI (the X100T) keeps stock's
    # own popup-parent drawing, whose column differs from the list in pixels.
    return needs_linked('Focalized_observedMenuTree')(offered(option, guide))


for _option, _theme in enumerate(THEMES):
    for _body, _name, _title in ((shooting_first, 'shooting_1_3', 'SHOOTING MENU pages 1-3 behind a popup'),
                                 (shooting_last, 'shooting_4_6', 'SHOOTING MENU pages 4-6 behind a popup'),
                                 (setup, 'setup', 'SET-UP pages behind a popup')):
        globals()[f'{_name}_{_theme}'] = _themed(_body, _title, _option, f'{_name}_{_theme}')
