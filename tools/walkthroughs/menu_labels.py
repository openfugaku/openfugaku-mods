"""Reach a menu row by the label the menu shows.

A walkthrough names a row here by the labels on the way to it: the first
label is the top-level menu (its tab in Focalized UI's menu style), each
further label is a row of the page the label before it opens, and the last is
the row wanted. `select_row` focuses that row; `open_row` then opens it (a
page opens, a value presents its options).

Both menu styles answer through the same calls. In Focalized UI's style the
helpers read a page's rows from the menu tree (`FM_Menu_getRows`, one call for
the page) and move focus with the keys, reading the published
observation; in stock's own style they read the rows stock lists
(`camera.menu()`, `camera.menu_row()`). A call goes from where the menu
already is when its route allows it, and only closes and reopens the menu
when it has to.

A label missing from its page, appearing twice, hidden or disabled fails with
the labels that page offers. A row that only displays is named as the menu
lists it but cannot take focus, and a stock row that opens no page runs in
place, as stock shows none.
"""
import struct

from . import spare_scratch
from .waits import wait_focalized_ui_started

NONE = 0xffffffff

# enum FM_MenuKind (lib/menu-tree/include/fm_menu.h)
KIND_PAGE, KIND_GROUP, KIND_VALUE, KIND_COMMAND, KIND_INFO, KIND_LINK = range(6)
# enum FM_MenuStatus, normalized across the two menu styles.
ENABLED, DISABLED, HIDDEN = range(3)

# ARM32 struct FM_MenuNode includes the trailing stock presentation fields
# even when the target does not populate them.
NODE_BYTES = 212
NODE_TEXT = 48
LABEL_OFFSET, VALUE_OFFSET = 36, 88
# struct FM_MenuRow is an int child index and then the child's node.
ROW_BYTES = 4 + NODE_BYTES
# struct Focalized_AppOpening in focalized-ui/app.h, for the read-only route
# translation used by the X70 when something asks it to open a stock route.
OPENING_DEPTH = 8
OPENING = struct.Struct('<9IB3x4I')

# The menu style whose rows come from the tree (decomp/mods/focalized-ui).
FUJIMOD_MENU_STYLE = 5


class RowLabelError(LookupError):
    """A route names a row the page does not offer, or cannot open."""


class AbsentMenuEntry(ValueError):
    """A declared link whose target this body does not have; the menu hides it."""


# ---- the parts a unit test can call without a camera ---------------------

def _offered(rows):
    """The labels a page offers, in its own order: hidden rows are not shown."""
    return [row['label'] for row in rows
            if row['label'] and row['status'] != HIDDEN]


def _where(page):
    return repr(page['label']) if page['label'] else 'the page'


def _pick(rows, label, page):
    """The row `label` names on `page`, or a failure that lists what it offers."""
    offered = _offered(rows)
    shown = ', '.join(offered) if offered else 'nothing'
    matches = [row for row in rows if row['label'] == label]
    if not matches:
        raise RowLabelError(
            f'no row labelled {label!r} on {page}; it offers: {shown}')
    if len(matches) > 1:
        raise RowLabelError(
            f'{label!r} appears twice on {page}; it offers: {shown}')
    row = matches[0]
    if row['status'] == HIDDEN:
        raise RowLabelError(
            f'the row {label!r} on {page} is hidden; it offers: {shown}')
    if row['status'] == DISABLED:
        raise RowLabelError(
            f'the row {label!r} on {page} is disabled; it offers: {shown}')
    return row


def _opened_depth(pages, *, page, stack, depth, top=None):
    """How many of the route's pages the menu already has open, top first.

    The observation's stack holds the tree's root and then each page opened
    below it; the top-level menu is the page on top at depth one (and the
    chosen tab's page below that)."""
    if not depth:
        return 0
    if depth == 1:
        return 1 if (top if top is not None else page) == pages[0] else 0
    if top is not None and top != pages[0]:
        return 0
    matched = 1
    for index in range(1, min(depth, len(pages))):
        if stack[index] != pages[index]:
            break
        matched = index + 1
    return matched


def _new_style(camera):
    """Whether the camera's menu is Focalized UI's, whose rows come from the tree."""
    if 'Focalized_observedMenuTree' not in getattr(camera, 'symbols', {}):
        return False
    if 'x70_menu_style_selected' in camera.symbols:
        return camera.word('x70_menu_style_selected') == FUJIMOD_MENU_STYLE
    menu = getattr(camera, 'focalized_ui_menu', None)
    return menu is not None and menu.open(camera.board)


def _info(row, style):
    """What the helper knows of a row: its tree id, label and value."""
    if style == 'focalized-ui':
        return dict(style=style, id=row['id'], label=row['label'], value=row['value'],
                    kind=row['kind'], status=row['status'],
                    focusable=row.get('focusable', True))
    return dict(style=style, id=None, label=row['label'], value=row.get('value'),
                key=row.get('key'), index=row.get('index'), status=row['status'],
                focusable=row.get('focusable', True))


def _focusable(node):
    """Whether the menu's focus can land on a tree row: a displayed value and
    a heading cannot take it (Focalized_MenuRows_focusable)."""
    return (node['status'] == ENABLED
            and node['kind'] in (KIND_PAGE, KIND_VALUE, KIND_COMMAND))


# ---- reading the menu tree ------------------------------------------------

class _Tree(object):
    """The menu tree's nodes, read into checked spare memory while it is open."""

    def __init__(self, camera, *, snapshot=False):
        self.camera = camera
        self.scratch = None
        self.rows_scratch = None
        self.rows_capacity = 0
        self._cache = {}
        self._parents = {}
        self._root = None
        self._pages = {} if snapshot else None
        missing = [name for name in ('FM_Menu_getNode', 'FM_Menu_getChildId',
                                     'FM_Menu_getRootId') if name not in camera.symbols]
        if missing:
            raise RowLabelError('this build has no menu tree: ' + ', '.join(missing))

    def __enter__(self):
        self.scratch = self._reserve(NODE_BYTES)
        return self

    def __exit__(self, *error):
        if self.rows_scratch:
            self._release(self.rows_scratch)
        self.rows_scratch = None
        self.rows_capacity = 0
        if self.scratch:
            self._release(self.scratch)
        self.scratch = None

    def _reserve(self, size):
        address = spare_scratch.reserve(self.camera, size, call=lambda _, *call: self._call(*call))
        if not address:
            raise RowLabelError('the menu tree read found no spare memory')
        return address

    def _release(self, address):
        spare_scratch.release(self.camera, address, call=lambda _, *call: self._call(*call))

    def _call(self, name, *arguments):
        # Menu-tree reads run as Focal runs them on the camera: on the UI task,
        # on its host stack. The scanner task's 3 KiB stack is too small.
        from emulator.testbed.guest_calls import task_call
        return task_call(self.camera.board, self.camera.symbols, self.camera.symbols[name], *arguments) & 0xffffffff

    def root(self):
        if self._root is None:
            self._root = self._call('FM_Menu_getRootId')
        return self._root

    def parent(self, identity):
        if 'FM_Menu_getParentId' not in self.camera.symbols:
            raise RowLabelError('this build has no menu-tree parent lookup')
        if identity not in self._parents:
            self._parents[identity] = self._call('FM_Menu_getParentId', identity)
        return self._parents[identity]

    def record_id(self, address):
        from tools.focalized_ui.observation import Resolver

        resolver = Resolver(self.camera.board, self.camera.symbols)
        record = resolver.item_struct(address)
        if record.tree_node:
            return self._call('FM_Projection_rowNode', address)
        parent = resolver.item_node(record.parent_item) if record.parent_item else record.parent
        if parent:
            for index, (key, _) in enumerate(resolver._children(resolver.node(parent))):
                if key == record.key and resolver.row_item(parent, index) == address:
                    return self._call('FM_StockMenu_rowId', parent, index)
        return NONE

    def stock_row_id(self, pointer, key):
        from emulator.viewer.stock_menu import descriptor

        catalog = self.camera.catalog
        table = descriptor(self.camera.board.read_memory, pointer, catalog.menu_layout,
                           root_count=catalog.data['menus']['root_count'])
        rows = [row for row in table['raw_items'] if row['value'] == key]
        if len(rows) != 1:
            return NONE
        return self._call('FM_StockMenu_rowId', pointer, rows[0]['index'])

    def node(self, identity):
        if identity in self._cache:
            return self._cache[identity]
        if self._call('FM_Menu_getNode', identity, self.scratch) != 0:
            raise RowLabelError(f'the menu tree has no node 0x{identity:08x}')
        data = self.camera.board.read_memory(self.scratch, NODE_BYTES, 0)
        node = self._decode(data, 0)
        self._cache[identity] = node
        return node

    @staticmethod
    def _decode(data, offset):
        found, kind, status, children, action, target = struct.unpack_from('<IIIiII', data, offset)
        text = lambda at: bytes(data[at:at + NODE_TEXT]).split(b'\0', 1)[0].decode()
        return dict(id=found, kind=kind,
                    status=HIDDEN if status >= 2 else DISABLED if status == 1 else ENABLED,
                    children=children, action=action, target=target,
                    label=text(offset + LABEL_OFFSET), value=text(offset + VALUE_OFFSET))

    def menu_entry(self, catalog_node, nodes_by_id):
        """Live label and ancestry for one static declaration identity."""
        from fujimod.walkthroughs.text import MenuEntry

        identity = catalog_node['id']
        node = self.node(identity)
        label = node['label']
        if node['kind'] == KIND_LINK and node['target'] != NONE:
            try:
                target = self.node(node['target'])
            except RowLabelError:
                if node['status'] != HIDDEN:
                    raise
                raise AbsentMenuEntry(
                    f'link 0x{identity:08x} targets 0x{node["target"]:08x}, which this body lacks') from None
            label = label or target['label']

        ancestors, seen = [], {identity}
        root = self.root()
        current = self.parent(identity)
        while current != NONE and current != root:
            if current in seen:
                raise RowLabelError(f'the menu tree has a parent cycle at 0x{current:08x}')
            seen.add(current)
            parent = self.node(current)
            declared = nodes_by_id.get(current)
            navigable = parent['kind'] == KIND_PAGE
            if parent['kind'] == KIND_LINK and parent['target'] != NONE:
                target = self.node(parent['target'])
                navigable = target['kind'] == KIND_PAGE
                parent_label = parent['label'] or target['label']
            else:
                parent_label = parent['label']
            if navigable:
                ancestor_identity = (declared['identity'] if declared else
                                    f'{self.camera.catalog.firmware_id}/tree/{current:08x}')
                ancestors.append(MenuEntry(ancestor_identity, parent_label))
            current = self.parent(current)
        return MenuEntry(catalog_node['identity'], label, ancestors=tuple(reversed(ancestors)))

    def indexed_children(self, parent):
        """Positions and IDs from the firmware's composed menu provider.

        One call reads the page's rows. A scanner-context call costs about a
        scanner pass of guest time, so reading a page one child at a time
        spent seconds per route on waits."""
        if self._pages is not None and parent in self._pages:
            yield from self._pages[parent]
            return
        count = self.node(parent)['children']
        if not 0 <= count <= 1024:
            raise RowLabelError(f'the menu tree gives page 0x{parent:08x} {count} children')
        # Stock's own tables reserve a page's slot for each record a group
        # lists, and the tree answers none for those: the group's own
        # expansion draws them, so they are not children of the page.
        if not count:
            return
        scratch = self._rows_scratch(count)
        found = self._call('FM_Menu_getRows', parent, scratch, count)
        if found < 0:
            raise RowLabelError(f'the menu tree could not list page 0x{parent:08x} in {count} rows')
        data = self.camera.board.read_memory(scratch, found * ROW_BYTES, 0)
        indexed = []
        for at in range(found):
            offset = at * ROW_BYTES
            index = struct.unpack_from('<i', data, offset)[0]
            node = self._decode(data, offset + 4)
            self._cache[node['id']] = node
            indexed.append((index, node['id']))
        if self._pages is not None:
            self._pages[parent] = indexed
        yield from indexed

    def _rows_scratch(self, count):
        """A spare-memory buffer for reading one page's rows, kept for this tree."""
        need = count * ROW_BYTES
        if self.rows_scratch is not None and self.rows_capacity >= need:
            return self.rows_scratch
        if self.rows_scratch:
            self._release(self.rows_scratch)
            self.rows_scratch = None
            self.rows_capacity = 0
        self.rows_scratch = self._reserve(need)
        self.rows_capacity = need
        return self.rows_scratch

    def children(self, parent):
        return [identity for _, identity in self.indexed_children(parent)]

    def _linked_node(self, node):
        seen = set()
        status = node['status']
        while node['kind'] == KIND_LINK and node['target'] != NONE:
            if node['id'] in seen:
                raise RowLabelError(f'the menu tree has a link cycle at 0x{node["id"]:08x}')
            seen.add(node['id'])
            node = self.node(node['target'])
            status = max(status, node['status'])
        return node, status

    def rows(self, parent, *, include_hidden_groups=False):
        """The rows a page lists: a group's heading, when it has one, and the
        rows inside it in the group's place. A hidden row stays in the answer
        so a route naming it can say it is hidden; a hidden group's rows are
        not offered.

        A link shows the row it names: its label and value are the target's,
        while its own id is what the page lists and focuses."""
        rows = []
        for identity in self.children(parent):
            node = self.node(identity)
            if node['kind'] == KIND_GROUP:
                if node['status'] == HIDDEN and not include_hidden_groups:
                    continue
                if node['label']:
                    rows.append(dict(node, focusable=False))
                children = self.rows(identity, include_hidden_groups=include_hidden_groups)
                if node['status'] == HIDDEN:
                    children = [dict(row, status=HIDDEN, focusable=False) for row in children]
                rows.extend(children)
            elif node['kind'] == KIND_LINK and node['target'] != NONE:
                try:
                    target, status = self._linked_node(node)
                except RowLabelError:
                    # A hidden link to a row this body lacks, as TOUCH SCREEN MODE on X-E2S.
                    if node['status'] == HIDDEN:
                        continue
                    raise
                rows.append(dict(node, label=node['label'] or target['label'],
                                 value=node['value'] or target['value'], target=target['id'],
                                 status=status, target_kind=target['kind'],
                                 focusable=status == ENABLED and _focusable(target)))
            else:
                rows.append(dict(node, focusable=_focusable(node)))
        return rows

    def _page_roots(self, page):
        node, _ = self._linked_node(self.node(page))
        page = node['id']
        arrangement = (self._call('Focalized_pageArrangement', page)
                       if 'Focalized_pageArrangement' in self.camera.symbols else page)
        extra = (self._call('Focalized_extraRows', page)
                 if 'Focalized_extraRows' in self.camera.symbols else NONE)
        return arrangement, extra

    def _page_rows(self, page, *, include_hidden_groups=False):
        arrangement, extra = self._page_roots(page)
        rows = self.rows(arrangement, include_hidden_groups=include_hidden_groups)
        if extra != NONE:
            rows.extend(self.rows(extra, include_hidden_groups=include_hidden_groups))
        return rows

    def _route(self, labels, *, arranged):
        chosen = [_pick(self.rows(self.root()), labels[0], 'the top-level menu')]
        for label in labels[1:]:
            page = chosen[-1]
            rows = self._page_rows(page['id']) if arranged else self.rows(page['id'])
            if arranged:
                # A group caption can share a label with the setting below it,
                # and a stock substitute can be hidden when a mod supplies it.
                if any(row['label'] == label and row['status'] != HIDDEN
                       and row['kind'] != KIND_GROUP for row in rows):
                    rows = [row for row in rows if row['label'] != label or
                            row['status'] != HIDDEN and row['kind'] != KIND_GROUP]
            chosen.append(_pick(rows, label, _where(page)))
        return chosen

    def _placed(self, chosen, *, require_focus=True):
        """Ask the firmware where the arranged interface displays a stock route."""
        # Menu-tree ancestry includes groups, whose children are listed on the
        # surrounding page. The opening stack contains only pages.
        path = [node['id'] for node in chosen[:-1]
                if self.node(node['id'])['kind'] != KIND_GROUP]
        depth = len(path)
        if not 0 < depth <= OPENING_DEPTH:
            return None
        ids = [*path, chosen[-1]['id']]
        root = self.root()
        data = OPENING.pack(root, *path, *([NONE] * (OPENING_DEPTH - depth)),
                            depth, ids[-1], NONE, 0, 0)
        self.camera.board.write_memory(self.scratch, data, 0)
        self._call('Focalized_placeShootingLink', self.scratch)
        fields = OPENING.unpack(self.camera.board.read_memory(self.scratch, OPENING.size, 0))
        placed_depth, row = fields[OPENING_DEPTH + 1:OPENING_DEPTH + 3]
        if not 0 < placed_depth <= OPENING_DEPTH:
            raise RowLabelError('invalid route from the Focalized arrangement')
        placed = [*fields[1:1 + placed_depth], row]
        if ids == placed:
            return None
        actual = [self.node(placed[0])]
        for identity in placed[1:]:
            rows = self._page_rows(actual[-1]['id'])
            node = next((row for row in rows if row['id'] == identity), None)
            if node is None or (require_focus and not node['focusable']):
                raise RowLabelError(f'placed row 0x{identity:08x} cannot take focus')
            actual.append(node)
        return actual

    def placed_node(self, selected, *, require_focus=True):
        if selected == NONE:
            return None
        ids = [selected]
        root = self.root()
        for _ in range(OPENING_DEPTH):
            parent = self.parent(ids[-1])
            if parent == root:
                return self._placed([{'id': identity} for identity in reversed(ids)],
                                    require_focus=require_focus)
            if parent == NONE or parent in ids:
                return None
            ids.append(parent)
        return None

    def placed_record(self, address, *, require_focus=True):
        return self.placed_node(self.record_id(address), require_focus=require_focus)

    def route(self, labels):
        """The nodes Focalized displays for this current or stock label route."""
        try:
            return self._route(labels, arranged=True)
        except RowLabelError as error:
            if 'Focalized_placeShootingLink' not in self.camera.symbols:
                raise
            try:
                stock = self._route(labels, arranged=False)
            except RowLabelError:
                raise error from None
            placed = self._placed(stock)
            if placed is None:
                raise error
            return placed


# ---- Focalized UI's menu style -------------------------------------------

def _observation(camera):
    from tools.focalized_ui.observation import read_observation
    return read_observation(camera.board, camera.symbols)


def _menu(camera):
    return getattr(camera, 'focalized_ui_menu', None)


def _wait_new(camera, predicate, description):
    found = {}

    def ready():
        found['seen'] = _observation(camera)
        return found['seen'] is not None and predicate(found['seen'])

    try:
        camera.wait_until(ready, description, seconds=15, track_frames=False)
    except TimeoutError as error:
        raise AssertionError(f'{description}: the menu did not reach it') from error
    return found['seen']


def _settle_new(camera):
    """Wait for a list or page that is leaving to go, and for a settled write."""
    def ready():
        seen = _observation(camera)
        return seen is not None and not seen.leaving

    camera.wait_until(ready, 'the menu at rest', seconds=15, track_frames=False)
    return _observation(camera)


def _press_new(camera, key, predicate, description, *, shown=True):
    _settle_new(camera)
    camera.press(key, capture=False)
    seen = _wait_new(camera, predicate, description)
    menu = _menu(camera)
    if shown and menu is not None:
        # The tree observation is live; the old menu's description is written
        # after the frame. A step's screenshot reads the description, so wait
        # until it shows the same screen as the observation.
        def shown():
            current, description = _observation(camera), menu.describe(camera.board)
            return (current is not None and description is not None
                    and bool(description.popup) == bool(current.picker)
                    and menu.laid_out(camera.board))
        camera.wait_until(shown, 'the menu shown as the tree reports it', seconds=15,
                          track_frames=False)
    return seen


def _open_menu_new(camera):
    menu = _menu(camera)
    if menu is None:
        raise RowLabelError('the camera has no Focalized UI menu')
    if menu.pending(camera.board):
        camera.wait_until(lambda: not menu.pending(camera.board),
                          'the menu session', seconds=15, track_frames=False)
    if menu.open(camera.board):
        return _settle_new(camera)
    wait_focalized_ui_started(camera)
    camera.press('menu', capture=False)

    def ready():
        return menu.open(camera.board) and _observation(camera) is not None

    try:
        camera.wait_until(ready, 'the menu opens', seconds=2, track_frames=False)
    except TimeoutError:
        if not menu.pending(camera.board):
            camera.wait_until(ready, 'the menu opens', seconds=13, track_frames=False)
        else:
            # Stock never opened its menu under this entry, so the app stays
            # OPENING; MENU cancels the entry and the next MENU opens the menu.
            camera.press('menu', capture=False)
            camera.wait_until(lambda: menu.closed(camera.board),
                              'the canceled menu entry', seconds=5, track_frames=False)
            camera.press('menu', capture=False)
            camera.wait_until(ready, 'the menu opens after the retry', seconds=15,
                              track_frames=False)
    return _settle_new(camera)


def _top_page(seen):
    return seen.tabs[seen.tab] if seen.tab < seen.tab_count else None


def _enter_top_new(camera, target, label):
    """Focus the rows of the top-level menu `target`."""
    seen = _settle_new(camera)
    tabs = list(seen.tabs[:seen.tab_count])
    if seen.depth == 1 and target in (seen.page, _top_page(seen)):
        if seen.rail:
            return _press_new(camera, 'right', lambda s: not s.rail, 'focus in the rows')
        return seen
    if target in tabs:
        if not seen.rail:
            seen = _press_new(camera, 'left', lambda s: s.rail, 'focus on the tab rail',
                              shown=False)
        for _ in range(seen.tab_count + 1):
            if _top_page(seen) == target:
                break
            tab = seen.tab
            seen = _press_new(camera, 'down',
                              lambda s: s.tab != tab and _top_page(s) is not None,
                              'the next tab', shown=False)
        if _top_page(seen) != target:
            raise RowLabelError(f'the tab rail does not reach the {label!r} menu')
        return _press_new(camera, 'right', lambda s: not s.rail, 'focus in the rows',
                          shown=False)
    # Not a tab: a screen at depth one that no route of the rail reaches. Start
    # again from the menu the camera opens.
    if seen.depth:
        camera.press('back', capture=False)
        camera.wait_until(lambda: not _menu(camera).open(camera.board),
                          'the menu closed', seconds=15, track_frames=False)
    seen = _open_menu_new(camera)
    if not seen.depth or seen.page != target:
        raise RowLabelError(f'the menu does not open on the {label!r} menu')
    if seen.rail:
        return _press_new(camera, 'right', lambda s: not s.rail, 'focus in the rows')
    return seen


def _focus_new(camera, row_id, *, shown=True):
    seen = _settle_new(camera)
    for _ in range(max(1, seen.row_count) + 1):
        if seen.focused == row_id:
            return seen
        before = seen.focused
        seen = _press_new(camera, 'down', lambda s: s.focused != before,
                          'focus on the next row', shown=shown)
    raise RowLabelError(f'the menu did not focus row 0x{row_id:08x}')


def _open_page_new(camera, row, depth):
    if row.get('target_kind', row['kind']) != KIND_PAGE:
        raise RowLabelError(f'the row {row["label"]!r} opens no page')
    return _press_new(camera, 'ok',
                      lambda s: s.depth == depth + 1 and s.stack[depth] == row['id'],
                      row['label'] + ' opens', shown=False)


def _open_last_new(camera, row, depth):
    kind = row.get('target_kind', row['kind'])
    if kind == KIND_PAGE:
        return _open_page_new(camera, row, depth)
    if kind == KIND_VALUE:
        return _press_new(camera, 'ok',
                          lambda s: s.depth > depth and (
                              s.picker and s.picker_node in (row['id'], row['target'])
                              or s.editor or s.live_picker),
                          row['label'] + ' presents its options')
    if kind == KIND_LINK:
        return _press_new(camera, 'ok',
                          lambda s: (s.depth > depth and s.picker
                                     and s.picker_node == row['target']),
                          row['label'] + ' presents its options')
    if kind == KIND_COMMAND:
        _settle_new(camera)
        camera.press('ok', capture=False)

        def ready():
            menu = _menu(camera)
            if menu is None or not menu.open(camera.board):
                return True
            seen = _observation(camera)
            return seen is not None and not seen.leaving

        camera.wait_until(ready, 'the menu after ' + row['label'], seconds=15,
                          track_frames=False)
        return _observation(camera)
    raise RowLabelError(f'the row {row["label"]!r} only displays')


def _route_depth(seen, pages):
    top = _top_page(seen)
    return _opened_depth(pages, page=seen.page, stack=seen.stack, depth=seen.depth, top=top)


def _new_row(camera, labels, *, open_it):
    with _Tree(camera) as tree:
        chosen = tree.route(labels)
    return _navigate_new(camera, chosen, open_it=open_it)


def _navigate_new(camera, chosen, *, open_it):
    pages = [node['id'] for node in chosen[:-1] or chosen]
    seen = _open_menu_new(camera)
    # Back out to the deepest page of the route the menu already has open.
    for _ in range(seen.depth + 1):
        matched = _route_depth(seen, pages)
        if seen.depth <= 1 or matched == seen.depth:
            break
        depth = seen.depth
        seen = _press_new(camera, 'back', lambda s: s.depth < depth,
                          'BACK to the page below')
    matched = _route_depth(seen, pages)
    if matched == 0:
        seen = _enter_top_new(camera, pages[0], chosen[0]['label'])
        matched = 1
    elif seen.depth == 1 and seen.rail:
        seen = _press_new(camera, 'right', lambda s: not s.rail, 'focus in the rows')
    for index in range(matched, len(chosen)):
        row = chosen[index]
        if index == len(chosen) - 1:
            if row['focusable']:
                # A focus-only selection is the screen a step will photograph;
                # an opener settles the description itself.
                seen = _focus_new(camera, row['id'], shown=not open_it)
            elif open_it:
                raise RowLabelError(
                    f'the row {row["label"]!r} only displays; it cannot take focus')
            if open_it:
                seen = _open_last_new(camera, row, index)
            return _info(row, 'focalized-ui')
        seen = _focus_new(camera, row['id'], shown=False)
        seen = _open_page_new(camera, row, index)
    return _info(chosen[-1], 'focalized-ui')


def select_relocated_record(camera, address):
    """Select a stable menu record at its live interface placement."""
    if not _new_style(camera) or 'Focalized_placeShootingLink' not in camera.symbols:
        return False
    with _Tree(camera) as tree:
        chosen = tree.placed_record(address)
    if chosen is None:
        return False
    _navigate_new(camera, chosen, open_it=False)
    return True


# ---- stock's own menu style ----------------------------------------------

def _stock_roots(camera):
    """The top-level menus the camera offers, by the title stock shows."""
    references = camera._menu_references()
    roots = []
    for code, route in camera.catalog.root_routes.items():
        resource = camera.catalog.root_titles.get(code)
        label = references.resources.text(resource)[0] if resource is not None else ''
        pointer = (references.stock.roots[code]
                   if 0 <= code < len(references.stock.roots) else 0)
        roots.append(dict(code=code, label=label, route=route, pointer=pointer,
                          status=ENABLED, id=None, value=None))
    return roots


def _stock_enter(camera, root):
    if camera.menu_active() and camera.menu()['pointer'] == root['pointer']:
        return
    camera.enter_menu_list(root['route'])
    menu = camera.menu()
    if menu['pointer'] != root['pointer']:
        raise AssertionError(
            f"entering {root['label']!r} left the menu at 0x{menu['pointer']:08x}")


def _caption_name(resources, records):
    """A record's caption text, without the artwork `caption` would build."""
    for resource in records[:2]:
        try:
            name, _ = resources.text(resource)
        except (ValueError, IndexError, struct.error):
            name = ''
        if name:
            return name
    return ''


def _stock_label(camera, menu, item):
    """The label stock draws for a row: its record's caption, the title of a
    page it opens, or the label the lib/menu row carries."""
    references = camera._menu_references()
    width = camera.catalog.data['menus']['layout']['caption_words']
    handlers = menu.get('handlers_pointer') or 0
    if handlers:
        data = camera.board.read_memory(handlers + item['index'] * width * 4, width * 4, 0)
        name = _caption_name(references.resources, struct.unpack('<%dI' % width, data))
        if name:
            return name
    child = item.get('child_pointer') or 0
    node = references.stock.nodes.get(child)
    if node is not None:
        resource = camera.catalog.root_titles.get(node['code'])
        if resource is not None:
            try:
                name, _ = references.resources.text(resource)
            except ValueError:
                name = ''
            if name:
                return name
    if 'x70_menu_row_item' in camera.symbols:
        try:
            return camera.menu_row(item['index'])['label']
        except (ValueError, RuntimeError):
            pass
    return ''


def _stock_rows(camera, menu):
    """The rows stock lists, in their order, with their status."""
    rows = []
    for item, status in zip(menu['raw_items'], menu['item_statuses']):
        label = _stock_label(camera, menu, item)
        if not label:
            # A heading or separator with no caption cannot be named.
            continue
        normalized = DISABLED if status == 2 else ENABLED
        rows.append(dict(id=None, label=label, value=item.get('current_value'),
                         key=item['value'], index=item['index'],
                         status=normalized, focusable=normalized == ENABLED))
    return rows


def _stock_page_index(menu, key):
    visible = [item['value'] for item in menu['raw_items']]
    return visible.index(key) // max(1, menu['rows_per_page'])


def _stock_focus(camera, root, row, menu):
    """Move stock's cursor onto `row`, changing the rail's page when needed."""
    if menu.get('focus') == 'tabs':
        camera.press('right', navigation=True, capture=False)
        menu = camera.menu()
    code = root['code']
    # Only a top-level menu's own list paginates through the rail's tabs: a
    # page opened from one of its rows scrolls instead.
    if (code in camera.catalog.page_tabs and menu['pointer'] == root['pointer']
            and menu['selected_item'] is not None):
        try:
            here = _stock_page_index(menu, menu['selected_item']['value'])
            there = _stock_page_index(menu, row['key'])
        except ValueError:
            here = there = 0
        if here != there:
            camera._select_tab(camera.catalog.page_tabs[code] + there)
            menu = camera.menu()
    current = menu['selected_item']
    values = [item['value'] for item in menu['raw_items']]
    here = values.index(current['value']) if current is not None else None
    there = values.index(row['key']) if row['key'] in values else row['index']
    if here is None:
        key = 'down'
    elif menu['wraps_navigation']:
        # A wrapping list reaches the row the shorter way round.
        key = 'down' if (there - here) % len(values) <= (here - there) % len(values) else 'up'
    else:
        key = 'down' if here < there else 'up'
    camera.until(key, lambda m: m['selected_item'] is not None
                 and m['selected_item']['value'] == row['key'],
                 len(values) + 2)
    menu = camera.menu()
    if menu['selected_item'] is None or menu['selected_item']['value'] != row['key']:
        raise RowLabelError(f"stock's cursor did not reach the {row['label']!r} row")
    return menu


def _stock_opened(menu):
    """What tells one stock screen from the next: its descriptor and rows."""
    return (menu['pointer'], menu['menu_id'],
            tuple(item['value'] for item in menu['raw_items']))


def _stock_open(camera, row, menu, *, seconds=2):
    """Press OK and wait for the screen the row opens.

    A row that opens no page (a command, a record's own activation) runs in
    place: the wait ends with the screen as it was. A row whose activation
    closes the menu to mount a screen over live view (TONE CURVE) ends with
    the menu closed, which is also a successful open."""
    before = _stock_opened(menu)
    camera.press('ok', navigation=True, capture=False)
    try:
        camera.wait_until(lambda: _stock_opened(camera.menu()) != before
                          or not camera.menu_active(),
                          row['label'] + ' opens', seconds=seconds)
    except TimeoutError:
        pass
    return camera.menu()


def _stock_row(camera, labels, *, open_it):
    roots = _stock_roots(camera)
    top = _pick(roots, labels[0], 'the top-level menu')
    menu = None
    start = 1
    if camera.menu_active():
        # The open menu may already be on the route: continue from the page
        # this route opened last rather than walking down from the top. A
        # listed label alone does not name the page: every mod page is the
        # same stock node, and GRAIN EFFECT's and HALATION's both list STRENGTH.
        current = camera.menu()
        if len(labels) > 1:
            opened = getattr(camera, '_stock_opened_route', None)
            # Only a page above the wanted row is a place to continue from: a
            # route that ends on the open page's own row starts from the top.
            if (opened and opened[0] == _stock_opened(current) and len(opened[1]) < len(labels)
                    and labels[:len(opened[1])] == opened[1]):
                start = len(opened[1])
                menu = current
        elif current['pointer'] == top['pointer']:
            menu = current
    if menu is None:
        _stock_enter(camera, top)
        menu = camera.menu()
        camera._stock_opened_route = (_stock_opened(menu), labels[:1])
    if len(labels) == 1:
        return _info(top, 'stock')
    for index in range(start, len(labels)):
        rows = _stock_rows(camera, menu)
        row = _pick(rows, labels[index], repr(labels[index - 1]))
        menu = _stock_focus(camera, top, row, menu)
        if index == len(labels) - 1:
            if open_it:
                _stock_open(camera, row, menu)
            return _info(row, 'stock')
        before = _stock_opened(menu)
        menu = _stock_open(camera, row, menu)
        if _stock_opened(menu) == before:
            raise RowLabelError(
                f'the row {row["label"]!r} on {labels[index - 1]!r} opens no page')
        camera._stock_opened_route = (_stock_opened(menu), labels[:index + 1])
    return _info(top, 'stock')


# ---- the tool ------------------------------------------------------------

def new_style(camera):
    """Whether the camera's menu shows the tree's rows (Focalized UI's style)
    rather than stock's own menu built from the hand-written records."""
    return _new_style(camera)


def select_row(camera, *labels):
    """Focus the row the route of labels reaches from the menu's top.

    The first label names the top-level menu (its tab in Focalized UI's
    style), each further label a row of the page the one before opens, and
    the last the row wanted. Returns what the helper knows of the row: its
    tree id in Focalized UI's style, its label and its value. A row that
    only displays is named as the page lists it; no focus lands on it.
    """
    if not labels or not all(isinstance(label, str) and label for label in labels):
        raise ValueError('select_row() takes the labels of a menu route')
    if _new_style(camera):
        return _new_row(camera, labels, open_it=False)
    return _stock_row(camera, labels, open_it=False)


def open_row(camera, *labels):
    """Focus the row the route reaches and open it: a page opens, a value or
    a link presents its options. A stock row that opens no page runs in
    place. Returns the same row information as `select_row`."""
    if not labels or not all(isinstance(label, str) and label for label in labels):
        raise ValueError('open_row() takes the labels of a menu route')
    if _new_style(camera):
        return _new_row(camera, labels, open_it=True)
    return _stock_row(camera, labels, open_it=True)


def reference_route(camera, reference):
    """The labels from the top-level menu to a resolved menu reference."""
    cache = getattr(camera, '_menu_label_routes', None)
    if cache is None:
        cache = camera._menu_label_routes = {}
    marker = (_new_style(camera), reference.menu, reference.key, reference.via)
    labels = cache.get(marker)
    if labels is not None:
        return labels
    entry = camera.menu_reference(reference)
    labels = tuple(ancestor.name for ancestor in entry.ancestors) + (entry.name,)
    if not all(labels):
        raise RowLabelError('the reference has an empty live label on its route')
    cache[marker] = labels
    return labels


def select_reference(camera, reference):
    """Focus a reference by the labels both menu styles publish."""
    if getattr(camera, 'menu_graph', None) is not None:
        camera.select_menu_item(reference)
        return camera.menu()['selected_item']
    return select_row(camera, *reference_route(camera, reference))


def page_statuses(camera, *labels):
    """{label: ENABLED, DISABLED or HIDDEN} for each row the page at `labels`
    shows, the least hidden where a label repeats; a row it does not show is
    absent. The tree's style is read without navigating; stock's opens the
    page."""
    if _new_style(camera):
        with _Tree(camera) as tree:
            rows = tree.rows(tree.root()) if not labels else \
                tree._page_rows(tree.route(list(labels))[-1]['id'])
        rows = [row for row in rows if row['kind'] != KIND_GROUP]
    else:
        open_row(camera, *labels)
        menu = camera.menu()
        rows = [dict(label=_stock_label(camera, menu, item),
                     status=HIDDEN if status == 3 else DISABLED if status == 2 else ENABLED)
                for item, status in zip(menu['raw_items'], menu['item_statuses'])]
    statuses = {}
    for row in rows:
        statuses[row['label']] = min(row['status'], statuses.get(row['label'], HIDDEN))
    return statuses


def row_status(camera, reference):
    """ENABLED, DISABLED or HIDDEN: how the page its route opens shows the
    reference's row."""
    labels = reference_route(camera, reference)
    return page_statuses(camera, *labels[:-1]).get(labels[-1], HIDDEN)


def arranged_record_listed(camera, reference):
    """Whether the menu lists the record's row where the arrangement has it.

    The arrangement can list a page's rows on SHOOTING MENU and leave the page
    itself out, so a row it does not place has no page to open."""
    route = reference_route(camera, reference)
    with _Tree(camera) as tree:
        try:
            listed = tree.route(list(route))[-1]['status'] != HIDDEN
        except RowLabelError:
            listed = False
    if not listed:
        return False
    select_row(camera, *route)
    menu = camera.menu()
    address = camera.symbols[reference.menu]
    return any(row['menu_item'] == address and status != 3
               for row, status in zip(menu['raw_items'], menu['item_statuses'], strict=True))


def open_value(camera, reference, *, row=None):
    """Reach a value or command row through its labels and open it.

    Focalized UI opens a value with MENU/OK; RIGHT moves to the tab rail.
    Stock's own style uses the same label route and its descriptor's own
    activation key. Neither style is driven through the other's menu roots.
    `row` is what `select_reference` returned when the caller already focused
    the row to show it; the row is then opened without focusing it again.
    """
    if getattr(camera, 'menu_graph', None) is not None:
        camera.open_menu_item(reference)
        return
    labels = reference_route(camera, reference)
    if _new_style(camera):
        if row is None:
            select_row(camera, *labels)
        camera.press('menu', navigation=True)
    elif row is None:
        open_row(camera, *labels)
    else:
        _stock_open(camera, row, camera.menu())
