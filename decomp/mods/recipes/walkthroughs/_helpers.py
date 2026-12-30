"""Native input sequences and passive v3 observations."""
import struct

from emulator.viewer.menu_rows import row_statuses
from tools.walkthroughs.target import stock_menus, stock_setting_ids
from fujimod.walkthroughs import ref
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.text_entry import shown_texts
from tools.walkthroughs import saved_settings


ROOT_ITEM = 'recipes_edit_save'
ROOT_PAGE = 'recipes_root'
STATUS_WORDS = 10   # busy, ready, result, generation, active, count, seen,
                    # ev_present, ev_thirds, current
FILE_BYTES = 84     # 13 file + 64 name + short film + folder + protected + author id + original
SLOT_BYTES = 13
LIST_ROWS = 16      # menu.c LIST_ROWS, including its MORE row


# menu.c, "the menu tree": a computed row's handle is what the row is in the
# high byte, and its favorite, group or catalog file in the low one.
(ROW_CURRENT, ROW_FAVORITE, ROW_FILE, ROW_FILM_GROUP, ROW_AUTHOR_GROUP, ROW_EMPTY,
 ROW_AUTHOR, ROW_CHOOSE, ROW_ACTION) = range(1, 10)
(ROW_SELECT, ROW_MOVE_A, ROW_MOVE_B, ROW_EDIT, ROW_SAVE_CHANGES, ROW_RESET_CHANGES,
 ROW_COMPARE, ROW_COPY, ROW_PROTECT, ROW_ERASE, ROW_RENAME, ROW_EDIT_VALUE) = range(13, 25)
VALUE_ROWS = 20     # recipes.h RECIPES_VALUE_ROWS
ROW_SAVE_ALL = ROW_EDIT_VALUE + VALUE_ROWS
ROW_SAVE_VALUE = ROW_SAVE_ALL + 1
CUSTOM_SETTINGS = 10  # custom_settings.generated.h FM_CUSTOM_SETTINGS
# EDIT/CHECK's AUTO ISO groups, custom setting groups and custom values.
ROW_EDIT_AUTO = ROW_SAVE_VALUE + VALUE_ROWS
ROW_EDIT_LOOK = ROW_EDIT_AUTO + 3
ROW_EDIT_CUSTOM = ROW_EDIT_LOOK + CUSTOM_SETTINGS

# The computed row the tree lists where stock's menu style shows a
# hand-written record.
TREE_ROWS = {
    'recipes_root_current': ROW_CURRENT,
    'recipes_setting_author': ROW_AUTHOR, 'recipes_setting_chooser': ROW_CHOOSE,
    'recipes_setting_select': ROW_SELECT, 'recipes_setting_move_a': ROW_MOVE_A,
    'recipes_setting_move_b': ROW_MOVE_B, 'recipes_setting_edit': ROW_EDIT,
    'recipes_setting_save_changes': ROW_SAVE_CHANGES,
    'recipes_setting_reset_changes': ROW_RESET_CHANGES,
    'recipes_setting_compare': ROW_COMPARE, 'recipes_setting_copy': ROW_COPY,
    'recipes_setting_protect': ROW_PROTECT, 'recipes_setting_erase': ROW_ERASE,
    'recipes_setting_rename': ROW_RENAME, 'recipes_save_all': ROW_SAVE_ALL,
}
TREE_ROW_SETS = (('recipes_root_c', ROW_FAVORITE), ('recipes_setting_action_', ROW_ACTION),
                 ('recipes_edit_row_', ROW_EDIT_VALUE), ('recipes_save_row_', ROW_SAVE_VALUE))
# The computed rows that are the pages stock's menu style has one page for.
TREE_PAGES = {
    'recipes_setting_page': (ROW_CURRENT, ROW_FAVORITE, ROW_FILE),
    'recipes_edit_page': (ROW_EDIT,), 'recipes_compare_page': (ROW_COMPARE,),
}


# EDIT/CHECK, COMPARE WITH CURRENT and the destination picker are one page of
# pooled rows in stock's menu style (menu.c): COMPARE WITH CURRENT's SAVE ALL
# is pool row 0 and its value row n pool row n + 1; destination n is row n.
POOL_PAGE = 'recipes_edit_page'
POOL_ROW = 'recipes_edit_row_'


def stock_record(name):
    """The record stock's menu style shows for row or page `name`."""
    if name in ('recipes_compare_page', 'recipes_picker_page'):
        return POOL_PAGE
    if name == 'recipes_save_all':
        return f'{POOL_ROW}0'
    if name.startswith('recipes_save_row_'):
        return f'{POOL_ROW}{int(name[len("recipes_save_row_"):]) + 1}'
    return name


def tree_shown(camera):
    """Focalized UI shows the menu, so EDIT/SAVE CUSTOM SETTING is the
    declared tree; stock's menu style shows the hand-written records."""
    gl = getattr(camera, 'focalized_ui_menu', None)
    return gl is not None and not (gl.closed(camera.board) and camera.menu_is_open())


def favorite_title(camera, slot, name):
    """The title of favorite `slot`'s page: the tree's names the slot in
    brackets before the name; stock's menu style names it plainly."""
    return f'[C{slot}] {name}' if tree_shown(camera) else f'C{slot} {name}'


def tree_row(name):
    """The computed row the tree lists for record `name`: its kind, and the
    favorite it is for, or None for a row that carries its setting's file or
    a list row known by its place. None for a row the tree declares."""
    if name in TREE_ROWS:
        return TREE_ROWS[name], 0 if name == 'recipes_root_current' else None
    for prefix, kind in TREE_ROW_SETS:
        if name.startswith(prefix) and name[len(prefix):].isdigit():
            number = int(name[len(prefix):])
            return (kind, number) if kind == ROW_FAVORITE else (kind + number, None)
    if name.startswith('recipes_list_row_'):
        return None, int(name[len('recipes_list_row_'):])
    return None


def menu_item_key(camera, name):
    """The key the menu shown knows row `name` by: the handle of the tree's
    computed row, or the hand-written record's key in stock's menu style.
    None for a computed row its page does not list."""
    row = tree_row(name)
    if row is None or not tree_shown(camera):
        # struct x70_menu_item: parent pointer (4 bytes), then the int row key.
        address = camera.symbols[stock_record(name)]
        return struct.unpack('<i', camera.board.read_memory(address + 4, 4, 0))[0]
    kind, value = row
    if kind is not None and value is not None:
        return kind << 8 | value
    listed = [item['value'] for item in camera.menu()['raw_items']
              if item.get('listed_index') is not None]
    if kind is None:
        return listed[value] if value < len(listed) else None
    return next((key for key in listed if key >> 8 == kind), None)


def on_page(camera, name):
    """Page `name` is on top: the tree's computed page that stands for it,
    or its own node in stock's menu style."""
    menu = camera.menu()
    if menu.get('handle'):
        return menu['handle'] >> 8 in TREE_PAGES.get(name, ())
    return menu['pointer'] == camera._nodes()[camera.symbols[stock_record(name)]]


def wait_setting_left(camera):
    """The erased setting's page has closed. The camera leaves it on its next
    menu refresh, a few milliseconds after `wait_card` sees the SD card work
    end, so what the menu shows is checked only after this."""
    camera.wait_until(lambda: not on_page(camera, 'recipes_setting_page') and camera.render_probe()['ui_idle'],
                      "the erased setting's page closed", seconds=10)


def destinations_offered(camera, slots):
    """The destination picker offers `slots` (0 is LIBRARY): the tree's
    choice lists them as its options; stock's menu style opens the picker page."""
    menu = camera.menu()
    if tree_shown(camera):
        return not menu.get('handle') and [row['value'] for row in menu['raw_items']] == list(slots)
    return menu['pointer'] == camera._nodes()[camera.symbols[POOL_PAGE]]


def choose_save_row(camera, key):
    """Focus COMPARE WITH CURRENT's row `key`: 0 is SAVE ALL, then the values."""
    if tree_shown(camera):
        key = menu_item_key(camera, 'recipes_save_all' if not key else f'recipes_save_row_{key - 1}')
    choose_row(camera, key)


def status(camera):
    raw = camera.board.read_memory(camera.symbols['recipes_status'], STATUS_WORDS * 4, 0)
    return dict(zip(('busy', 'ready', 'result', 'generation', 'active', 'count',
                     'seen', 'ev_present', 'ev_thirds', 'current'), struct.unpack('<10i', raw)))


def menu_closed(camera):
    """The menu is gone, whether stock or Focalized UI owned it."""
    gl = getattr(camera, 'focalized_ui_menu', None)
    if gl is not None and gl.closed(camera.board):
        return True
    return not camera.menu_is_open()


def at_shooting_menu(camera):
    """The recipes page was left: the shooting menu is back, or the menu closed."""
    if menu_closed(camera):
        return True
    return (camera.menu_is_open()
            and camera.menu().get('pointer') == camera.symbols['ui_shooting_menu_node'])


def wait_card(camera, *, count=None):
    if 'rx_state' in camera.symbols:
        # recipes_xpp.h: RX_READY. Read the published catalog after any
        # outstanding save has finished, using the loader's own status.
        camera.wait_until(lambda: camera.word('rx_state') == 1 and not camera.word('rx_save_pending'),
                          'native recipe catalog ready', seconds=60)
        current = dict(count=camera.word('rx_count'), result=camera.word('rx_save_result'),
                       parse_failures=camera.word('rx_parse_failures'))
        assert current['result'] < 1 << 31 and current['parse_failures'] == 0, current
        if count is not None:
            assert current['count'] == count, current
        return current
    current = None

    def ready():
        nonlocal current
        current = status(camera)
        return current['ready'] and not current['busy'] and camera.render_probe()['ui_idle']

    camera.wait_until(ready, 'custom setting SD operation and its menu refresh', seconds=60)
    assert current['result'] >= 0, current
    if count is not None:
        assert current['count'] == count, current
    return current


def mapping(camera):
    document = saved_settings.saved(camera)
    assert isinstance(document, dict), document
    return document


def saved_current(camera, expected):
    """Wait for CURRENT's durable filename, including an active SD write."""
    document = saved_settings.saved(camera)
    return isinstance(document, dict) and document.get('recipes', {}).get('current', '') == expected


def saved_owner(camera):
    """The owner section as SETTINGS.JSN holds it; None while it is being rewritten."""
    return saved_settings.section(camera, 'owner', {})


def saved_auto_update(camera):
    """AUTO-UPDATE as SETTINGS.JSN holds it; None while it is being rewritten."""
    document = saved_settings.saved(camera)
    if not isinstance(document, dict):
        return None
    return document['recipes'].get('auto_update', False)


def assigned_file(camera, slot):
    raw = camera.board.read_memory(camera.symbols['recipes_slots'] + (slot - 1) * SLOT_BYTES,
                                   SLOT_BYTES, 0)
    return bytes(raw).split(b'\0', 1)[0].decode('ascii')


def current_file(camera):
    raw = camera.board.read_memory(camera.symbols['recipes_slots'] + 7 * SLOT_BYTES,
                                   SLOT_BYTES, 0)
    return bytes(raw).split(b'\0', 1)[0].decode('ascii')


def catalog(camera):
    result = []
    for index in range(status(camera)['count']):
        raw = camera.board.read_memory(camera.symbols['recipes_files'] + index * FILE_BYTES,
                                       FILE_BYTES, 0)
        # struct recipes_file pads the short film to an even offset.
        file, name, film, folder, protected, _author, _original = struct.unpack('<13s64sxhBBBB', raw)
        result.append(dict(file=file.split(b'\0', 1)[0].decode('ascii'),
                           name=name.split(b'\0', 1)[0].decode('ascii'),
                           film=film, folder=folder, protected=protected))
    return result


def row_index(camera, file):
    return next(index for index, row in enumerate(catalog(camera)) if row['file'] == file)


def _name_fold(text):
    # marks.c name_compare lowercases ASCII A-Z only, then breaks ties by file.
    return ''.join(chr(ord(letter) + 32) if 'A' <= letter <= 'Z' else letter for letter in text)


def library_position(camera, file):
    return next(index for index, row in enumerate(library_files(camera)) if row['file'] == file)


def library_item(camera, file):
    position = library_position(camera, file)
    assert position < LIST_ROWS, (file, 'MORE is not a library row', position)
    return ref(menu=f'recipes_list_row_{position}')


def shooting_film(camera):
    return selected_film(camera)


def choose_row(camera, value):
    current = camera.menu()['selected_item']['value']
    camera.until('up' if value < current else 'down',
                 lambda menu: menu['selected_item']['value'] == value, 100)
    assert camera.menu()['selected_item']['value'] == value


def choose_list_row(camera, position):
    """Focus row `position` of the library list shown."""
    choose_row(camera, menu_item_key(camera, f'recipes_list_row_{position}'))


def open_list_row(camera, position):
    """Open row `position` of the library list shown: its setting's page."""
    name = f'recipes_list_row_{position}'
    if tree_shown(camera):
        choose_list_row(camera, position)
        camera.press('menu')
    else:
        camera.open_menu_item(ref(menu=name))
    camera.wait_until(lambda: on_page(camera, 'recipes_setting_page'), 'setting page', seconds=10)


def choose_item(camera, name, guide=None):
    item = ref(menu=name)

    def choose():
        if tree_row(name) is not None and tree_shown(camera):
            key = menu_item_key(camera, name)
            assert key is not None, (name, 'is not listed', camera.menu()['raw_items'])
            choose_row(camera, key)
        else:
            camera.select_menu_item(item)

    if guide is not None:
        with guide.step(t'Choose {item}'):
            choose()
    else:
        choose()
    return item


def open_edit_row(camera, row):
    """Open the choices of EDIT/CHECK's value row `row`."""
    name = f'recipes_edit_row_{row}'
    if tree_shown(camera):
        # The tree's row is a choice: OK lists the file's candidates over the page.
        choose_item(camera, name)
        camera.press('menu')
        camera.wait_until(lambda: not on_page(camera, 'recipes_edit_page'),
                          f'edit row {row} choices', seconds=10)
    else:
        item = ref(menu=name)
        camera.select_menu_item(item)
        camera.open_menu_item(item)


def open_root(camera, guide):
    item = ref(menu=ROOT_ITEM)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
        menu = camera.menu()
        assert menu['pointer'] == camera.symbols['ui_shooting_menu_node']
    camera.open_menu_item(item)
    node = camera._nodes()[camera.symbols[ROOT_PAGE]]
    assert camera.menu()['pointer'] == node, (camera.menu()['pointer'], node)
    return node


def back_to_root(camera):
    """BACK until EDIT/SAVE CUSTOM SETTING's root page is shown."""
    node = camera._nodes()[camera.symbols[ROOT_PAGE]]
    for _ in range(4):
        if camera.menu()['pointer'] == node:
            return
        camera.press('back')
    assert camera.menu()['pointer'] == node, camera.menu()['pointer']


def open_favorite(camera, guide, slot):
    name = f'recipes_root_c{slot}'
    choose_item(camera, name, guide)
    camera.press('menu')
    camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'setting page drawn', seconds=10)
    return camera._nodes()[camera.symbols['recipes_setting_page']]


def open_library_list(camera, guide):
    choose_item(camera, 'recipes_root_by_name', guide)
    camera.press('menu')
    camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'library list drawn', seconds=10)
    return camera._nodes()[camera.symbols['recipes_files_page']]


def library_files(camera):
    """The BY NAME library order: catalog files that are not pinned or hidden."""
    pinned = {assigned_file(camera, slot) for slot in range(1, 8)} - {''}
    hidden = set(mapping(camera).get('recipe_marks', {}).get('hidden', '').split())
    rows = [row for row in catalog(camera) if row['file'] not in pinned | hidden]
    return sorted(rows, key=lambda row: (_name_fold(row['name'] or row['file']), row['file']))


def open_library(camera, guide, position=0, count=None, description=None):
    """Open BY NAME row `position`; `count` lets it cross MORE pages."""
    open_library_list(camera, guide)
    if tree_shown(camera):
        # The tree lists every setting of the view on one page.
        with guide.step(description or f'Choose library row {position}'):
            choose_row(camera, menu_item_key(camera, f'recipes_list_row_{position}'))
        camera.press('menu')
        camera.wait_until(lambda: on_page(camera, 'recipes_setting_page'), 'setting page', seconds=10)
        return camera._nodes()[camera.symbols['recipes_setting_page']]
    page = 0
    while True:
        offset = page * (LIST_ROWS - 1)
        more = count is None or offset + LIST_ROWS < count
        visible = LIST_ROWS - 1 if more else min(count - offset, LIST_ROWS)
        if position < offset + visible:
            break
        assert more, ('library row is not on a reachable page', position, count)
        item = ref(menu=f'recipes_list_row_{LIST_ROWS - 1}')
        with guide.step('Choose MORE'):
            camera.select_menu_item(item)
        camera.press('menu')
        camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'library page', seconds=10)
        page += 1
    item = ref(menu=f'recipes_list_row_{position - page * (LIST_ROWS - 1)}')
    with guide.step(description or f'Choose library row {position}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    return camera._nodes()[camera.symbols['recipes_setting_page']]


def open_library_file(camera, guide, file):
    rows = library_files(camera)
    position = next(index for index, row in enumerate(rows) if row['file'] == file)
    return open_library(camera, guide, position, count=len(rows),
                        description='Choose ' + rows[position]['name'])


def action(camera, guide, name):
    item = choose_item(camera, name, guide)
    camera.press('menu')
    return item


def page_action(camera, guide, name):
    """OK on row `name` of the page already open. The setting page has an
    opener per favorite and library row, so navigating to it by reference
    could leave the setting a library row opened."""
    item = ref(menu=name)
    with guide.step(t'Choose {item}'):
        choose_row(camera, menu_item_key(camera, name))
    camera.press('menu')
    return item


def wait_row_hidden(camera, page, key, description):
    node = camera._nodes()[camera.symbols[page]]

    def ready():
        menu = camera.menu()
        if menu['pointer'] != node:
            return False
        statuses = row_statuses(menu)
        selected = menu.get('selected_item')
        return statuses.get(key) == 3 and selected and selected['value'] != key

    camera.wait_until(ready, description, seconds=15)


def open_q(camera, guide):
    camera.press('q')
    camera.select_q_tile(1, 1)
    with guide.step('Q: C1-C7 and NONE'):
        # A stock custom-setting choice: its menu id is per body (X70 0xad, X100T 0xa0).
        menu = camera.menu()
        assert menu['menu_id'] in custom_setting_codes(camera), (menu['menu_id'], custom_setting_codes(camera))


def custom_setting_codes(camera):
    """Menu ids of this body's stock nodes for UI_SETP_CUSTOM_SET_CALL."""
    firmware = camera.catalog.firmware_id
    wanted = stock_setting_ids(firmware)['UI_SETP_CUSTOM_SET_CALL']
    return {node['code'] for node in stock_menus(firmware).nodes.values() if node['setting'] == wanted}


def assign_fn(camera, guide):
    buttons = ref(menu='ui_qfn_fn_buttons_node')
    physical_fn = ref(menu='ui_qfn_fn_buttons_node', key=camera.function_button_selector)
    with guide.step(t'Choose {buttons.path()}'):
        camera.select_menu_item(buttons)
    camera.open_menu_item(buttons)
    with guide.step(t'Choose {physical_fn.path(relative_to=buttons)}'):
        camera.select_menu_item(physical_fn)
    camera.open_menu_item(physical_fn)
    key = camera.assignment_key('recipes_recall')
    with guide.step('Choose CUSTOM SETTINGS'):
        choose_row(camera, key)
    camera.press('menu')
    camera.return_to_shooting()


def asks(camera, question, name):
    """The CUSTOM SETTINGS confirmation shows `question` over `name`.
    Focalized UI reports the two lines as one text; stock's dialog draws each
    line as its own font object (X100T, no Focalized UI)."""
    texts = shown_texts(camera)
    return (texts[:2] == ['CUSTOM SETTINGS', f'{question}\n{name}'] or
            texts[:3] == ['CUSTOM SETTINGS', question, name])


def confirm_replace(camera, guide, slot):
    """OK on the REPLACE? question a filled destination `slot` asks."""
    name = next(row['name'] for row in catalog(camera) if row['file'] == assigned_file(camera, slot))
    with guide.step(f'REPLACE? {name}: choose OK'):
        assert asks(camera, 'REPLACE?', name), shown_texts(camera)
        camera.press('up')
        camera.press('menu')
    # The card write follows OK. The X100T 1.11 redraws the menu a moment
    # after the write, so let that finish before the next screenshot.
    wait_card(camera)
    camera.advance(500_000_000)


def auto_presets(camera):
    """AUTO ISO presets the body's firmware holds (generate.py AUTO_PRESETS):
    recipes compare only those, so a body with one preset (the X100T 1.11)
    has no AUTO ISO 2/3 difference to review."""
    import ast
    from pathlib import Path
    tree = ast.parse((Path(__file__).parents[1] / 'generate.py').read_text())
    table = next(node.value for node in tree.body if isinstance(node, ast.Assign)
                 and any(getattr(t, 'id', None) == 'AUTO_PRESETS' for t in node.targets))
    return ast.literal_eval(table).get(camera.catalog.firmware_id, 3)
