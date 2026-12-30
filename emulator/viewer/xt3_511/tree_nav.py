"""Native navigation of the X-T3 and X-T4 Focal menu in the X100VI look: physical keys only, state read from RAM.

The STOCK look's page is `focal_nav`'s. In the X100VI look the shared menu stack draws the stock menu tree
(decomp/mods/focalized-ui/xt3_menu_tree.c) and publishes what it shows in `Focalized_observedMenuTree`
(tools/focalized_ui/observation.py), which these functions read. Every function takes the `XT3Camera`.

`MenuNodes` names a declared row the way the shared guides do (`ref(menu=...)`): by its `FM_MENU` declaration, which
the build writes into its menu manifest. The menu publishes the same node ids, so a route to a row is the pages above
it in the declaration, found on the open page by id. The page's stock anchor is the body's own
(lib/menu-provider-stock/xp4/bodies/<firmware>.json), so no tab order or row position is written here."""
import ctypes
from functools import cached_property
import json
import re
import struct

from emulator.viewer.xt3_511 import focal_nav
from tools.focalized_ui.observation import (
    DEPTH, OPTION_ALLOWED, OPTIONS_LIVE, OPTIONS_SLIDER, Observation, ROW_KIND, ROW_KIND_SHIFT, ROW_STATUS, ROW_TOGGLE,
    VALUE_UNREAD)

# A guide's SD card settings with a menu section that names no MENU STYLE: the menu opens in the look the image ships
# with. (Settings without a menu section get the walkthroughs' STOCK look: walkthrough.with_default_look.)
DEFAULT_LOOK = {'FUJIMOD/SETTINGS.JSN': b'{"menu":{}}'}
OPEN_MENU = 1                           # xt3_root.c XT3_PAGE_MENU
APPLY_DONE = 6                          # FM_STOCK_APPLY_DONE
KIND_PAGE, KIND_GROUP, KIND_VALUE = 0, 1, 2  # enum FM_MenuKind
PAGE_QUIET = 250_000_000                # instructions without a new frame: the screen has settled
FRAME_LIMIT = 6_000_000_000             # instructions a key's effect, or a laid out frame, may take to show
ROW_LIMIT = 40                          # rows a search for a row moves through on one tab
TAB_LIMIT = 10                          # rail entries: FOCALIZED_RAIL_ENTRIES
NUMBER = re.compile(r'^\s*[+-]?\d+(\.\d+)?$')  # a slider's value


# What the menu publishes

def observed(camera):
    """struct Focalized_MenuObservation, as the menu stack last published it."""
    size = ctypes.sizeof(Observation)
    return Observation.from_buffer_copy(bytes(camera.read(camera.mod_address('Focalized_observedMenuTree'), size)))


def text(field):
    return focal_nav.clean(bytes(field.utf8).split(b'\0')[0].decode('utf-8', 'replace'))


def drawn(field):
    """A published text as the screen draws it, stock's pictograms (private-use code points) included."""
    return bytes(field.utf8).split(b'\0')[0].decode('utf-8', 'replace')


def root_probe(camera):
    """registered opens closes active error ... shown (xt3_root.c Focalized_xt3RootProbe)."""
    fields = ('registered opens closes active error key_events last_key last_phase steps gl_state show_tries '
              'open_result shown last_error failures').split()
    return dict(zip(fields, struct.unpack(f'<{len(fields)}I', camera.read(camera.mod_address('Focalized_xt3RootProbe'),
                                                                           4 * len(fields)))))


def tree_up(camera):
    """The X100VI look's menu is on screen."""
    return (focal_nav.local_int(camera, 'xt3_tree') == 1 and focal_nav.state(camera).open_page == OPEN_MENU and
            root_probe(camera)['shown'] == 1 and observed(camera).depth > 0)


def apply_record(camera):
    """FM_StockMenu_xp4ApplyRecord: the stock action provider's last apply."""
    fields = 'action key stage admission reason completion'.split()
    return dict(zip(fields, struct.unpack('<6I', camera.read(camera.mod_address('FM_StockMenu_xp4ApplyRecord'),
                                                                   24))))


def row(seen, index):
    """(kind, status, toggle) of listed row `index`."""
    byte = seen.row_status[index]
    return (byte & ROW_KIND) >> ROW_KIND_SHIFT, byte & ROW_STATUS, bool(byte & ROW_TOGGLE)


def rows(seen):
    """The listed rows' node ids, in order."""
    return list(seen.rows[:min(seen.row_count, len(seen.rows))])


def tab(camera):
    """The tab shown: under the stock rail the observation lists only the shown tab's page."""
    return observed(camera).tabs[0]


# Keys

def presented(camera, description):
    """Every frame the menu laid out has reached the screen."""
    def counters():
        status = camera.focal_status()
        return status.laid_out, status.requested, status.presented
    try:
        camera.wait_until(lambda: len(set(counters())) == 1, f'{description}: every laid out frame presented',
                          instruction_limit=FRAME_LIMIT)
    except TimeoutError:
        raise AssertionError(f'{description}: laid out, requested, presented {counters()}, '
                             f'observation picker {observed(camera).picker}, root {root_probe(camera)}') from None


def settled(camera, description):
    """The screen holds still and has presented every frame it laid out; Focal is healthy."""
    camera.settle(PAGE_QUIET)
    presented(camera, description)
    health = camera.focal_health()
    assert health.active and not health.error, (description, health)
    assert camera.mod_value('FM_FocalHost_inputOverflowCount') == 0, description


def press(camera, control, until, description):
    camera.press(control, until=until, description=description, instruction_limit=FRAME_LIMIT)
    settled(camera, description)


def move(camera, control, until, description):
    """A key that only moves the focus: the adapter's own rest after the key, and every laid out frame presented."""
    camera.press(control, until=until, description=description, instruction_limit=FRAME_LIMIT)
    presented(camera, description)


def open_menu(camera):
    """MENU/OK on the shooting screen opens the menu; an open one stays as it is."""
    if not tree_up(camera):
        try:
            press(camera, 'menu_ok', lambda: tree_up(camera), 'the menu')
        except TimeoutError as error:
            raise AssertionError(f'the menu did not open: {error}; root {root_probe(camera)}') from None
    return observed(camera)


def close_menu(camera):
    """BACK until the menu is closed."""
    while tree_up(camera):
        depth = observed(camera).depth
        camera.press('back', until=lambda: not camera.focalized_ui_display.owns_display(camera.board)
                     or observed(camera).depth < depth, description='BACK', instruction_limit=FRAME_LIMIT)


def to_rows(camera):
    if observed(camera).rail:
        press(camera, 'right', lambda: not observed(camera).rail, 'the rows')


def next_tab(camera, control='down'):
    """Move the rail one tab. The new tab's page mounts again with the rail focused (xt3_menu_tree.c)."""
    if not observed(camera).rail:
        move(camera, 'left', lambda: observed(camera).rail == 1, 'the rail')
    before = tab(camera)
    move(camera, control, lambda: tab(camera) != before, 'the next tab')
    return tab(camera)


def rail_to(camera, title, control='down'):
    """Move the rail with `control` to the first tab titled `title`, then focus its rows."""
    seen = []
    for _ in range(TAB_LIMIT):
        seen.append(text(observed(camera).title))
        if seen[-1] == title:
            to_rows(camera)
            return observed(camera)
        next_tab(camera, control)
    raise AssertionError(f'no {title} tab on the rail: {seen}')


def find_row(camera, wanted, description, limit=ROW_LIMIT):
    """Move DOWN from the focused row until `wanted(observed, index)` holds for the focused row."""
    for _ in range(limit):
        seen = observed(camera)
        if seen.focused_index >= 0 and wanted(seen, seen.focused_index):
            return seen
        before = seen.focused_index
        if before + 1 >= seen.row_count:
            break
        press(camera, 'down', lambda before=before: observed(camera).focused_index != before, 'the next row')
    raise AssertionError(f'no {description} after {text(observed(camera).title)} row {before}')


def find_label(camera, label, control='down'):
    """Focus the row of the open page captioned `label`, one row at a time with `control`; a list wraps."""
    passed = []
    for _ in range(max(1, observed(camera).row_count)):
        seen = observed(camera)
        passed.append(text(seen.focused_label))
        if passed[-1] == label:
            return seen
        before = seen.focused_index
        move(camera, control, lambda before=before: observed(camera).focused_index not in (before, -1),
             'the next row')
    raise AssertionError(f'{text(observed(camera).title)} has no {label} row: {passed}')


def focus(camera, node):
    """Focus the row of the open page that is `node`, the shorter way round: a list wraps at both ends."""
    seen = observed(camera)
    listed = rows(seen)
    assert node in listed, f'{text(seen.title)} does not list {node:#x}: {[hex(n) for n in listed]}'
    for _ in range(len(listed)):
        seen = observed(camera)
        here, there = seen.focused_index, rows(seen).index(node)
        if here == there:
            return seen
        down = (there - here) % seen.row_count <= (here - there) % seen.row_count
        move(camera, 'down' if down else 'up',
             lambda here=here: observed(camera).focused_index not in (here, -1), 'the next row')
    raise AssertionError(f'{text(seen.title)}: row {node:#x} did not take focus')


def open_focused(camera, description):
    """MENU/OK on the focused page row opens the page."""
    depth = observed(camera).depth
    press(camera, 'menu_ok', lambda: observed(camera).depth == depth + 1, description)
    return observed(camera)


def value_read(camera):
    """The observation once the list has read the focused row's value: a page that has just opened names its rows
    before it has laid them out, and what a row holds and whether it is a toggle come with the layout."""
    def read():
        seen = observed(camera)
        return seen.focused_index >= 0 and seen.row_value[seen.focused_index] != VALUE_UNREAD
    camera.wait_until(read, "the focused row's value to be read", instruction_limit=FRAME_LIMIT)
    return observed(camera)


def toggle(camera, label):
    """MENU/OK on the focused two-option row flips it in place; returns the key applied."""
    seen = value_read(camera)
    assert text(seen.focused_label) == label and row(seen, seen.focused_index)[2], (label, text(seen.focused_label))
    applied = seen.applied_count
    press(camera, 'menu_ok', lambda: observed(camera).applied_count != applied, f'{label} to flip')
    return observed(camera).applied_key


def open_picker(camera, label):
    seen = observed(camera)
    assert seen.focused_index < 0 or not row(seen, seen.focused_index)[2], f'{label} flips in place: it opens no list'
    press(camera, 'menu_ok', lambda: observed(camera).picker == 1 and observed(camera).option_count > 0,
          f'the picker of {label}')
    return observed(camera)


def to_option(camera, index):
    """Move the open picker to option `index`."""
    while observed(camera).option_index != index:
        before = observed(camera).option_index
        press(camera, 'down' if index > before else 'up',
              lambda before=before: observed(camera).option_index != before, 'the option')


def apply_option(camera, index, label):
    """Move the open picker to option `index` and apply it; the picker closes over the row."""
    to_option(camera, index)
    seen = observed(camera)
    key, applied = seen.option_keys[index], seen.applied_count
    try:
        press(camera, 'menu_ok',
              lambda: observed(camera).picker == 0 and observed(camera).applied_count != applied,
              f'{label}: the option to apply')
    except TimeoutError as error:
        seen = observed(camera)
        raise AssertionError(f'{label}: option {index} (key {key:#x}) not applied: {error}; picker '
                             f'{seen.picker}, applied {seen.applied_count}, apply record '
                             f'{apply_record(camera)}') from None
    seen = observed(camera)
    assert seen.applied_key == key, (label, seen.applied_key, key)
    return key


def option_list(camera, stock_rows):
    """The open list of one of `stock_rows` (menu id -> inventory item, tools/walkthroughs/stock_choices.py) in the
    shape the shared hero evidence reads (heroes.py observe_options): the published keys, 0 for an option stock allows.
    A stock value's action has its row's id; a live picker is a page, whose observation may name the row alone."""
    seen = observed(camera)
    live = live_up(camera)
    item = stock_rows.get(seen.picker_action) or (stock_rows.get(seen.picker_node) if live else None)
    if item is None or not (live or seen.picker == 1):
        raise LookupError(f'No list of a stock setting with added options is open: picker {seen.picker}, live {live}, '
                          f'row {seen.picker_node:#x}, action {seen.picker_action:#x}')
    count = seen.live_count if live else seen.option_count
    keys = list(seen.option_keys[:count])
    focus = seen.live_index if live else seen.option_index
    return dict(pointer=item['stock_node'], owner_item=item['address'], raw_items=[dict(value=key) for key in keys],
                item_statuses=[0 if seen.option_allowed[at] & OPTION_ALLOWED else 2 for at in range(count)],
                selected_item=dict(value=keys[focus]))


# The live pickers (xt3_live_views.c): a wheel of options over the live image

def live_page(camera):
    """xt3_root.c xt3_live_page: the page last laid out leaves the live image showing."""
    return focal_nav.local_int(camera, 'xt3_live_page')


def live_up(camera):
    seen = observed(camera)
    return seen.live_picker == 1 and seen.options_kind == OPTIONS_LIVE and \
        seen.live_row == seen.picker_node


def open_live(camera, label):
    seen = observed(camera)
    assert text(seen.focused_label) == label, (text(seen.focused_label), label)
    depth = seen.depth
    press(camera, 'menu_ok', lambda: observed(camera).depth == depth + 1 and live_up(camera),
          f'the {label} live picker')
    seen = observed(camera)
    row = seen.live_row
    assert seen.live_count > 1 and seen.live_index == seen.live_current, (
        label, seen.live_count, seen.live_index, seen.live_current)
    assert live_page(camera) == 1, f'{label}: the page is not transparent over the live image'
    return row, seen


def live_to(camera, label, target):
    """Move the wheel's focus to option `target`; each allowed option previews at once."""
    for _ in range(observed(camera).live_count):
        seen = observed(camera)
        here = seen.live_index
        if here == target:
            break
        press(camera, 'down' if target > here else 'up', lambda here=here: observed(camera).live_index != here,
              f'{label}: the next option')
        seen = observed(camera)
        assert (seen.live_index > here) == (target > here), (label, here, seen.live_index, target)
    seen = observed(camera)
    assert seen.live_index == target, (label, seen.live_index, target)
    key = seen.option_keys[target]
    if seen.option_allowed[target] & OPTION_ALLOWED:
        try:
            camera.wait_until(lambda: observed(camera).picker_current == key, f'{label}: the option previewed')
        except TimeoutError as error:
            seen = observed(camera)
            raise AssertionError(f'{error}; key {key:#x}, held {seen.picker_current:#x}, focus '
                                 f'{seen.live_index}, apply record {apply_record(camera)}') from None
        record = apply_record(camera)
        assert record['key'] == key and record['stage'] == APPLY_DONE, (label, record, key)
    return key


def live_back(camera, label, key=None):
    """BACK leaves the live picker keeping the focused option `key`, as stock's BACK does. Without a key the focus is on
    the option the picker opened on: that is no choice, and nothing is applied."""
    depth, applied = observed(camera).depth, observed(camera).applied_count
    press(camera, 'back', lambda: observed(camera).depth == depth - 1 and
          (key is None or observed(camera).applied_count != applied), f'{label}: BACK to keep the option')
    seen = observed(camera)
    assert seen.applied_key == key if key is not None else seen.applied_count == applied, (
        label, hex(seen.applied_key), key, applied, seen.applied_count)
    assert live_page(camera) == 0, f'{label}: the page is still transparent'


def live_apply(camera, label, target, key):
    """Focus option `target` and apply it with OK."""
    live_to(camera, label, target)
    depth, applied = observed(camera).depth, observed(camera).applied_count
    press(camera, 'menu_ok', lambda: observed(camera).depth == depth - 1 and observed(camera).applied_count != applied,
          f'{label}: the option to apply')
    assert observed(camera).applied_key == key, (label, hex(observed(camera).applied_key), hex(key))


# The slider (xt3_live_views.c): a number's steps over the live image, counted from the lowest value up

def number(value):
    assert NUMBER.match(value), value
    return float(value)


def open_slider(camera, label):
    """OK on the focused row `label` opens its slider at the step it holds: (the value, the observation). A
    SHOOTING MENU row links to its value."""
    seen = observed(camera)
    assert text(seen.focused_label) == label, (text(seen.focused_label), label)
    depth = seen.depth
    press(camera, 'menu_ok', lambda: observed(camera).depth == depth + 1 and
          observed(camera).options_kind == OPTIONS_SLIDER, f'the {label} slider')
    seen = observed(camera)
    assert seen.option_count >= 3 and 0 <= seen.option_index < seen.option_count, (
        label, seen.option_count, seen.option_index)
    assert live_page(camera) == 1, f'{label}: the page is not transparent over the live image'
    return seen.picker_node, seen


def slider_step(camera, label, toward):
    """One step of the open slider toward step `toward`: the step previews its value. Returns its key."""
    seen = observed(camera)
    before, value = seen.option_index, number(text(seen.focused_value))
    assert toward != before, (label, toward)
    # The slider's top is its highest step: UP steps up.
    press(camera, 'up' if toward > before else 'down', lambda: observed(camera).option_index != before,
          f'{label}: the next step')
    seen = observed(camera)
    after, shown = seen.option_index, number(text(seen.focused_value))
    assert (after > before) == (toward > before), (label, before, after, toward)
    assert (shown > value) == (after > before), (label, value, shown, before, after)
    key = seen.picker_key
    camera.wait_until(lambda: observed(camera).picker_current == key, f'{label}: the step previewed')
    record = apply_record(camera)
    assert record['key'] == key and record['stage'] == APPLY_DONE, (label, record, key)
    return key


def slider_back(camera, label, held):
    """BACK leaves the slider without an apply: the value holds step `held` again."""
    depth, applied = observed(camera).depth, observed(camera).applied_count
    press(camera, 'back', lambda: observed(camera).depth == depth - 1, f'{label}: the page beneath')
    assert observed(camera).applied_count == applied, label
    assert live_page(camera) == 0, f'{label}: the page is still transparent'
    _, seen = open_slider(camera, label)
    assert seen.option_index == held, (label, seen.option_index, held)


def slider_apply(camera, label):
    """OK applies the shown step and leaves the slider; returns its key."""
    seen = observed(camera)
    key, depth, applied = seen.picker_key, seen.depth, seen.applied_count
    press(camera, 'menu_ok', lambda: observed(camera).depth == depth - 1 and observed(camera).applied_count != applied,
          f'{label}: the step to apply')
    seen = observed(camera)
    assert seen.applied_key == key, (label, seen.applied_key, key)
    return key


# Declared rows

class MenuNodes:
    """The declared rows of a build's menus, by their declaration or record name, for one camera."""

    def __init__(self, camera):
        self.camera = camera

    @cached_property
    def nodes(self):
        """name -> declared node; a shared guide's record name (`fujimod_setup__build__mods_item`) too."""
        manifest = json.loads((self.camera.inventory.build / 'menu-manifest.json').read_bytes())
        tree = manifest.get('menu_tree')
        if tree is None:
            raise LookupError('This build declares no menu tree')
        self._anchors = {entry['root']: entry for entry in tree['attachments']}
        found = {node['name']: node for node in tree['nodes']}
        return {**{name.replace('.', '__') + '_item': node for name, node in found.items()}, **found}

    @cached_property
    def page_anchors(self):
        """Stock anchor -> the captions of the tab and rows that lead to its page on this body."""
        body = f'decomp/mods/lib/menu-provider-stock/xp4/bodies/{self.camera.catalog.firmware_id}.json'
        return json.loads((self.camera.catalog.root / body).read_text())['page_anchors']

    def path(self, reference):
        """The declared rows to choose in turn, the wanted one last, and the anchor the first sits in."""
        if reference.key is not None or reference.via is not None:
            raise ValueError('Declared menu nodes already identify their row')
        node = self.nodes.get(reference.menu)
        if node is None:
            raise LookupError(f'{reference.menu} is not a declared menu node of this build')
        path = [node]
        while node['parent'] is not None:
            node = self.nodes[node['parent']]
            if node['kind'] == 'PAGE':  # a group's rows are listed on the page around it
                path.insert(0, node)
        attached = self._anchors.get(node['name'])
        if attached is None:
            raise LookupError(f'{node["name"]} is attached to no stock menu')
        return path, attached['anchor']

    def describe(self, reference):
        """The reference's captions and the pages above it (fujimod.walkthroughs.text.MenuEntry)."""
        from fujimod.walkthroughs.text import MenuEntry
        path, anchor = self.path(reference)
        firmware = self.camera.catalog.firmware_id
        entries = [MenuEntry(f'{firmware}/anchor/{anchor}/{level}', caption)
                   for level, caption in enumerate(self.page_anchors[anchor])]
        for node in path:
            entries.append(MenuEntry(node['identity'], node['label_text']))
        entry = entries.pop()
        return MenuEntry(entry.identity, entry.name, ancestors=tuple(entries))

    def select(self, reference):
        """Focus the row, from wherever the menu is."""
        path, _ = self.path(reference)
        ids = [node['id'] for node in path]
        seen = open_menu(self.camera)
        for _ in range(DEPTH):
            if seen.depth <= 1 or seen.page in ids[:-1]:
                break
            depth = seen.depth
            press(self.camera, 'back', lambda: observed(self.camera).depth < depth, 'the page below')
            seen = observed(self.camera)
        level = ids.index(seen.page) + 1 if seen.page in ids[:-1] else 0
        if not level:
            self._to_tab_listing(ids[0])
        for node in ids[level:-1]:
            focus(self.camera, node)
            open_focused(self.camera, f'the page {node:#x}')
        return focus(self.camera, ids[-1])

    def _to_tab_listing(self, node):
        """Move the rail until the shown tab lists `node`, then focus its rows."""
        for _ in range(TAB_LIMIT):
            if node in rows(observed(self.camera)):
                return to_rows(self.camera)
            # SET UP and MY MENU end the rail, which wraps: they are nearer upwards.
            next_tab(self.camera, 'up')
        raise AssertionError(f'no tab lists {node:#x}')

    def open(self, reference):
        """Focus the row and choose it: a page opens, a value shows its options."""
        self.select(reference)
        node = self.nodes[reference.menu]
        if node['kind'] == 'PAGE':
            return open_focused(self.camera, node['label_text'])
        return open_picker(self.camera, node['label_text'])
