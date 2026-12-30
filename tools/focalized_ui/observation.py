"""Focalized UI's menu observation, and the stock identities behind its ids.

The menu publishes what it shows in camera memory
(`struct Focalized_MenuObservation`, focalized-ui/menu_observation.h). It
names rows, pages and options by `FM_MenuId` and option keys; a walkthrough is
written against stock's identity: a page's stock node pointer, a row's key in
its page's table, the node a row opens, a mod row's record.

This module mirrors the observation, reads it with the publication's sequence
check, and resolves an id to those identities by reading the tables that sit
in camera memory. Nothing here runs camera code, so a wait predicate may call
it.

A row's status, the rows its page hides, and an open list's kind, action ID,
options and held option are the menu's own: it publishes them as it read them
from the tree and the action, so stock's and a mod's read the same way.

A computed row (`ROWS`) is known by its place in its list, which the page's
listed and hidden rows give; the place of the row a page opened from is the
menu's own too, read from the list as it stood when the page opened.

A row's current value and check box are the menu's as well: it publishes what
each row's action holds when its list reads the action to show the row, so a
row the list has not shown yet is unread. The value editors, a page's dialog
and keyboard, questions, the frame screens and a page's operations and check
boxes are read from what their components publish.

Where the rows, the options and the tabs are laid out is read from the
toolkit's layer tree, by the elements the observation names
(`layer_geometry`).

What the toolkit keeps and no layer holds is read from the toolkit's own
memory (`Toolkit`), at its records' member offsets: the theme's sizes, and
the motion a navigation stack and a presentation each record for their
element (`push_state`).

What the menu applied is the observation's own (`applied`): the row's node,
action and option key, which `Focalized_MenuObservation_applied` takes; a tool
that has to hear of an apply as it happens breaks there.

The texts the screen shows (its title, the focused row's label and value,
the focused option's label) are the menu's too: it publishes each from what
it holds when it fills the title, the focused row and the focused option
(`shown_texts`).

A page the menu opened without listing the page beneath it names the row it
was opened from (`stack_row`); that row's place is its place in its page's
table, read here.

What stays unread: a row's value before its list has read the row's action,
and the place of an applied option whose keys only camera code lists while
its options are not presented (`applied` gives None for the place). A tool
that needs either asks the row query (tools/focalized_ui/row_query.py) where
it stops, never in a wait predicate.
"""
import collections
import contextlib
import ctypes
import struct

TEXT_BYTES = 192
DEPTH = 8
TABS = 16
ROWS = 128
HIDDEN = 64
OPTIONS = 128
PLACE_UNKNOWN = 0xFF
EDITOR_FIELDS = 8
RECIPE_ROWS = 32

# A listed row's byte in row_status (FOCALIZED_MENU_ROW_*).
ROW_STATUS = 0x03
ROW_TOGGLE = 0x04
ROW_RUNS = 0x08
ROW_KIND = 0x70
ROW_KIND_SHIFT = 4
ROW_FOCUS = 0x80
# enum FM_MenuStatus
STATUS_ENABLED, STATUS_DISABLED, STATUS_HIDDEN = range(3)
# enum Focalized_MenuOptionsKind
(OPTIONS_NONE, OPTIONS_LIST, OPTIONS_SLIDER, OPTIONS_LIVE, OPTIONS_OPERATIONS,
 OPTIONS_CHECKLIST) = range(6)

# A listed row's byte in row_value (FOCALIZED_MENU_VALUE_*).
VALUE_UNREAD, VALUE_NONE, VALUE_WIDE = 0xFF, 0xFE, 0xFD
# A listed option's byte in option_allowed (FOCALIZED_MENU_OPTION_*).
OPTION_ALLOWED, OPTION_RUNS, OPTION_BOX, OPTION_CHECKED = 0x01, 0x02, 0x04, 0x08
# enum Focalized_PageDialog (focalized-ui/menu_modal.h)
DIALOG_NONE, DIALOG_CONFIRM, DIALOG_NOTICE, DIALOG_REVIEW, DIALOG_ALERT = range(5)

FM_MENU_NONE = 0xFFFFFFFF
FM_ACTION_NONE = 0xFFFFFFFF

FM_ID_ANCHOR_FIRST = 0x0100
FM_ID_ANCHOR_LAST = 0x0FFF
FM_ID_STOCK_MENU_FIRST = 0x1000
FM_ID_STOCK_MENU_LAST = 0x1FFF
FM_ID_MOD_FIRST = 0x3000
FM_ID_MOD_LAST = 0xEFFF

X70_MENU_CHILD_END_KEY = 0x7FFFFFFE
ROW_LIMIT = 1000

# enum FM_MenuKind
KIND_PAGE, KIND_GROUP, KIND_VALUE, KIND_COMMAND, KIND_INFO, KIND_LINK = range(6)
# enum FM_ActionKind
ACTION_CHOICE, ACTION_TOGGLE, ACTION_RANGE, ACTION_COMMAND = range(4)

SCREEN_KINDS = ('list', 'popup', 'window', 'checklist', 'full_page',
                'editor', 'live_picker', 'grid', 'confirmation', 'live_slider', 'frames')


class Text(ctypes.Structure):
    """struct Focal_Text."""
    _fields_ = [('utf8', ctypes.c_char * TEXT_BYTES)]


class RecipeRow(ctypes.Structure):
    _fields_ = [('action', ctypes.c_uint32), ('custom', ctypes.c_int16),
                ('count', ctypes.c_uint16), ('current', ctypes.c_uint16),
                ('opened', ctypes.c_uint16), ('zero', ctypes.c_uint16),
                ('scale', ctypes.c_uint8), ('continues', ctypes.c_uint8)]


class Observation(ctypes.Structure):
    """struct Focalized_MenuObservation (focalized-ui/menu_observation.h)."""
    _fields_ = [('sequence', ctypes.c_uint32),
                ('depth', ctypes.c_uint8), ('rail', ctypes.c_uint8),
                ('picker', ctypes.c_uint8), ('truncated', ctypes.c_uint8),
                ('tab', ctypes.c_uint8), ('tab_count', ctypes.c_uint8),
                ('leaving', ctypes.c_uint8),
                ('stack', ctypes.c_uint32 * DEPTH), ('tabs', ctypes.c_uint32 * TABS),
                ('tab_first', ctypes.c_uint16 * TABS), ('tab_rows', ctypes.c_uint16 * TABS),
                ('tab_vector', ctypes.c_uint32 * TABS), ('tab_badge', ctypes.c_uint32 * TABS),
                ('page', ctypes.c_uint32), ('focused', ctypes.c_uint32),
                ('row_count', ctypes.c_int32), ('focused_index', ctypes.c_int32),
                ('first_visible', ctypes.c_int32), ('visible_count', ctypes.c_int32),
                ('picker_node', ctypes.c_uint32), ('picker_action', ctypes.c_uint32),
                ('picker_key', ctypes.c_uint32),
                ('option_count', ctypes.c_int32), ('option_index', ctypes.c_int32),
                ('question', ctypes.c_uint8), ('question_index', ctypes.c_int32),
                ('navigation', ctypes.c_uint32), ('scroll', ctypes.c_uint32),
                ('list', ctypes.c_uint32),
                ('frames', ctypes.c_uint8), ('frame_index', ctypes.c_int32),
                ('frame_count', ctypes.c_int32),
                ('editor', ctypes.c_uint8), ('editor_definition', ctypes.c_uint32),
                ('editor_field', ctypes.c_int32), ('editor_field_count', ctypes.c_int32),
                ('editor_values', ctypes.c_int32 * EDITOR_FIELDS),
                ('picker_list', ctypes.c_uint32),
                ('applied_count', ctypes.c_uint32),
                ('applied_node', ctypes.c_uint32), ('applied_action', ctypes.c_uint32),
                ('applied_key', ctypes.c_uint32),
                ('rows', ctypes.c_uint32 * ROWS),
                ('live_picker', ctypes.c_uint8), ('live_shift', ctypes.c_uint8),
                ('live_row', ctypes.c_uint32), ('live_count', ctypes.c_int32),
                ('live_index', ctypes.c_int32), ('live_key', ctypes.c_uint32),
                ('live_current', ctypes.c_int32),
                ('live_first', ctypes.c_int32), ('live_visible', ctypes.c_int32),
                ('live_values', ctypes.c_int32 * 2),
                ('live_title', Text), ('live_name', Text), ('live_axis', Text * 2),
                ('live_left', ctypes.c_float), ('live_width', ctypes.c_float),
                ('live_top', ctypes.c_float), ('live_scroll', ctypes.c_float),
                ('modal_dialog', ctypes.c_uint8), ('modal_focus', ctypes.c_uint8),
                ('modal_keyboard', ctypes.c_uint8), ('modal_key', ctypes.c_uint8),
                ('modal_title', Text), ('modal_text', Text),
                ('row_status', ctypes.c_uint8 * ROWS),
                ('hidden_count', ctypes.c_uint8),
                ('hidden_before', ctypes.c_uint8 * HIDDEN),
                ('hidden', ctypes.c_uint32 * HIDDEN),
                ('options_kind', ctypes.c_uint8), ('options_listed', ctypes.c_uint8),
                ('option_allowed', ctypes.c_uint8 * OPTIONS),
                ('picker_current', ctypes.c_uint32),
                ('option_keys', ctypes.c_uint32 * OPTIONS),
                ('stack_place', ctypes.c_uint8 * DEPTH),
                ('columns', ctypes.c_uint8),
                ('row_value', ctypes.c_uint8 * ROWS),
                ('title', Text), ('focused_label', Text), ('focused_value', Text),
                ('option_label', Text),
                ('stack_row', ctypes.c_uint32 * DEPTH),
                ('recipe_count', ctypes.c_uint8), ('recipe_focused', ctypes.c_uint8),
                ('recipe_options', ctypes.c_uint8), ('recipe_rows', RecipeRow * RECIPE_ROWS),
                ('complete', ctypes.c_uint32)]


class MenuNode(ctypes.Structure):
    """struct x70_menu_node (x70_menu_types.h; the X70 layout is 36 bytes)."""
    _fields_ = [('index_0', ctypes.c_uint32), ('value_4', ctypes.c_int32),
                ('id_8', ctypes.c_int32), ('value_c', ctypes.c_int32),
                ('value_10', ctypes.c_int32), ('parent_14', ctypes.c_uint32),
                ('children_18', ctypes.c_uint32), ('records_1c', ctypes.c_uint32),
                ('value_20', ctypes.c_uint16)]


class MenuItem(ctypes.Structure):
    """struct x70_menu_item (lib/menu/include/x70_menu.h), ARM32."""
    _fields_ = [('parent', ctypes.c_uint32), ('key', ctypes.c_int32),
                ('label', ctypes.c_uint32),
                ('label_text', ctypes.c_uint32), ('short_label', ctypes.c_uint32),
                ('icon', ctypes.c_uint32), ('rows', ctypes.c_uint32),
                ('event', ctypes.c_uint32), ('draw', ctypes.c_uint32),
                ('file', ctypes.c_uint32), ('value', ctypes.c_uint32),
                ('choices', ctypes.c_uint32), ('choice_labels', ctypes.c_uint32),
                ('changed', ctypes.c_uint32), ('activate', ctypes.c_uint32),
                ('input', ctypes.c_uint32), ('choice_icon', ctypes.c_uint32),
                ('parent_item', ctypes.c_uint32), ('page', ctypes.c_uint32),
                ('icon_resource', ctypes.c_uint32), ('icon_resource_fn', ctypes.c_uint32),
                ('value_label', ctypes.c_uint32), ('value_text', ctypes.c_uint32),
                ('open_page', ctypes.c_uint32), ('context', ctypes.c_uint32),
                ('visible', ctypes.c_uint32), ('dynamic_choices', ctypes.c_uint32),
                ('value_resource', ctypes.c_uint32),
                ('value_resource_fn', ctypes.c_uint32),
                ('choice_capacity', ctypes.c_uint32),
                ('choice_values', ctypes.c_uint32),
                ('choice_resource_fn', ctypes.c_uint32),
                ('icon_bitmaps', ctypes.c_uint32), ('choice_bitmaps', ctypes.c_uint32),
                ('staged_changed', ctypes.c_uint32),
                ('staged_discarded', ctypes.c_uint32),
                ('fn_column_resource', ctypes.c_uint32),
                ('q_context_free', ctypes.c_uint32), ('fn_action', ctypes.c_uint32),
                ('fn_action_identity', ctypes.c_uint32),
                ('q_assignable', ctypes.c_uint32),
                ('option_names', ctypes.c_uint32), ('choice_name', ctypes.c_uint32),
                ('qtile_value', ctypes.c_uint32), ('heading', ctypes.c_uint32),
                ('disabled', ctypes.c_uint32),
                ('trigger_phase', ctypes.c_uint32),
                ('trigger_hold', ctypes.c_uint32), ('replace_stock', ctypes.c_uint32),
                ('after', ctypes.c_int32),
                ('choice_description', ctypes.c_uint32),
                ('tree_node', ctypes.c_uint32),
                ('native_transaction', ctypes.c_uint32 * 3)]


class MenuChoices(ctypes.Structure):
    """struct x70_menu_choices, ARM32 callback table."""
    _fields_ = [(name, ctypes.c_uint32) for name in
                ('count', 'label', 'current', 'apply', 'allowed', 'checkpoint', 'restore', 'commit')]


class ActionChoice(ctypes.Structure):
    """struct FM_ActionChoiceDeclaration (lib/actions/include/fm_action_declare.h)."""
    _fields_ = [('caption', ctypes.c_uint32), ('value', ctypes.c_int32),
                ('description', ctypes.c_uint32), ('name', ctypes.c_uint32)]


class ActionDecl(ctypes.Structure):
    """struct FM_ActionDecl (lib/actions/include/fm_action_declare.h)."""
    _fields_ = [('label', ctypes.c_uint32), ('name', ctypes.c_uint32),
                ('description', ctypes.c_uint32), ('assign', ctypes.c_uint32),
                ('fn_after', ctypes.c_uint32), ('short_label', ctypes.c_uint32),
                ('value', ctypes.c_uint32),
                ('choices', ctypes.c_uint32), ('choice_count', ctypes.c_int32),
                ('changed', ctypes.c_uint32), ('read', ctypes.c_uint32),
                ('write', ctypes.c_uint32), ('run', ctypes.c_uint32),
                ('enabled', ctypes.c_uint32), ('busy', ctypes.c_uint32),
                ('requires_confirmation', ctypes.c_bool),
                ('preview', ctypes.c_uint32), ('preview_end', ctypes.c_uint32),
                ('checkpoint', ctypes.c_uint32), ('restore', ctypes.c_uint32),
                ('count', ctypes.c_uint32), ('option', ctypes.c_uint32),
                ('option_limit', ctypes.c_int32), ('option_names', ctypes.c_uint32),
                ('settings', ctypes.c_uint32), ('kind', ctypes.c_int32),
                ('instance', ctypes.c_uint32)]


class MenuBinding(ctypes.Structure):
    """struct x70_menu_binding (lib/menu/include/x70_menu.h), ARM32."""
    _fields_ = [('node', ctypes.c_uint32), ('stock_children', ctypes.c_uint32),
                ('stock_records', ctypes.c_uint32), ('stock_rows', ctypes.c_uint32),
                ('children', ctypes.c_uint32), ('records', ctypes.c_uint32),
                ('ui_modes', ctypes.c_uint32), ('capacity', ctypes.c_uint32),
                ('items', ctypes.c_uint32), ('plain_rows', ctypes.c_uint32),
                ('choice_template', ctypes.c_uint32),
                ('picker_opened', ctypes.c_uint32), ('added', ctypes.c_uint32),
                ('order', ctypes.c_uint32), ('order_count', ctypes.c_uint32),
                ('no_saved_mod_row', ctypes.c_uint32), ('no_row_values', ctypes.c_uint32),
                ('plain_labels', ctypes.c_uint32)]


class ModMenuNode(ctypes.Structure):
    """struct FM_ModMenuNode (lib/menu-tree/include/fm_mod_menu.h)."""
    _fields_ = [('label', ctypes.c_uint32), ('parent', ctypes.c_uint16),
                ('first_child', ctypes.c_uint16), ('ref', ctypes.c_uint16),
                ('child_count', ctypes.c_uint8), ('kind', ctypes.c_uint8)]


class AnchorTarget(ctypes.Structure):
    """struct FM_StockAnchorTarget (stock-menu/exr2/include/fm_stock_place_nodes.h)."""
    _fields_ = [('node', ctypes.c_uint32), ('page', ctypes.c_uint32),
                ('key', ctypes.c_uint16), ('raw', ctypes.c_uint16)]


class RowIdentity(object):
    """What tools know one row by: stock's table entry or the build's record."""
    __slots__ = ('value', 'child', 'menu_item', 'parent', 'raw')

    def __init__(self, value, child, menu_item, parent=None, raw=None):
        self.value = value
        self.child = child
        self.menu_item = menu_item
        self.parent = parent
        self.raw = raw


class Option(object):
    __slots__ = ('key', 'allowed', 'current')

    def __init__(self, key, allowed=True, current=False):
        self.key = key
        self.allowed = allowed
        self.current = current


class UncoveredScreen(Exception):
    """A screen or table this slice does not read yet."""


class UnknownRow(UncoveredScreen):
    """A row tools have no key for: no row of stock's table, and no record."""


class Unsettled(Exception):
    """The menu is between two parts of one screen's publication."""


def _number(id_):
    return id_ & 0xFFFF


def _item(id_):
    return id_ >> 16


def _make(number, item):
    return ((item & 0xFFFF) << 16) | (number & 0xFFFF)


class Resolver(object):
    """Stock identities behind the menu's ids, read from camera tables."""

    def __init__(self, memory, symbols, action_choice_owners=None):
        self.action_choice_owners = dict(action_choice_owners or {})
        self.memory = memory
        self.symbols = {name: int(value) for name, value in symbols.items()}
        self._records = None
        self._record_places = None
        self._item_addresses = b""
        self._item_indices = {}
        self._mod_actions = None
        self._item_addresses = b''
        self._item_indices = {}
        self._nodes = None
        # One screen read sees a stopped menu. Its tables cannot change while
        # the screen is built, so cache each child table for that read.
        self._children_tables = None
        # What the last screen read left unread: each a row's identity with
        # 'value' (the list has not shown the row) or 'child'.
        self.unread = set()
        # Whether the last screen read took a value from a mod's variable,
        # which changes without a publication.
        self.read_variable = False

    # -- primitive reads ---------------------------------------------------
    def _bytes(self, address, size):
        return self.memory.read_memory(address, size, 0)

    def word(self, address):
        return int.from_bytes(self._bytes(address, 4), 'little')

    def half(self, address):
        return int.from_bytes(self._bytes(address, 2), 'little')

    def int32(self, address):
        return int.from_bytes(self._bytes(address, 4), 'little', signed=True)

    def _symbol(self, name):
        if name not in self.symbols:
            raise UncoveredScreen('the image has no ' + name)
        return self.symbols[name]

    def node(self, address):
        return MenuNode.from_buffer_copy(self._bytes(address, ctypes.sizeof(MenuNode)))

    def item_struct(self, address):
        return MenuItem.from_buffer_copy(self._bytes(address, ctypes.sizeof(MenuItem)))

    def _children(self, node):
        """The rows of a node's child table, in stock's order."""
        if not node.children_18:
            return []
        cached = (None if self._children_tables is None
                  else self._children_tables.get(node.children_18))
        if cached is not None:
            return list(cached)
        rows = []
        for raw in range(ROW_LIMIT):
            key, child = struct.unpack('<iI', self._bytes(node.children_18 + raw * 8, 8))
            if key == X70_MENU_CHILD_END_KEY and not child:
                break
            rows.append((key, child))
        if self._children_tables is not None:
            self._children_tables[node.children_18] = tuple(rows)
        return rows

    @contextlib.contextmanager
    def one_screen(self):
        """Share the child-table reads of one screen's resolution."""
        previous = self._children_tables
        self._children_tables = {}
        try:
            yield
        finally:
            self._children_tables = previous

    # -- stock pages and anchors ------------------------------------------
    def stock_page_count(self):
        return self.word(self._symbol('FM_StockMenu_pageCount'))

    def stock_page(self, index):
        if index < 0 or index >= self.stock_page_count():
            return None
        return self.word(self._symbol('FM_StockMenu_pages') + index * 4) or None

    def anchor_count(self):
        return self.word(self._symbol('FM_StockMenu_anchorCount'))

    def anchor_target(self, index):
        if index < 0 or index >= self.anchor_count():
            return None
        return AnchorTarget.from_buffer_copy(self._bytes(
            self._symbol('FM_StockMenu_anchorTargets') +
            index * ctypes.sizeof(AnchorTarget), ctypes.sizeof(AnchorTarget)))

    def anchor_node(self, index):
        target = self.anchor_target(index)
        if target is None:
            return None
        # A row place's node is what its row opens now, as FM_StockMenu_anchor reads it.
        if target.page:
            for key, child in self._children(self.node(target.page)):
                if key == target.key:
                    return child or None
            return None
        return target.node or None

    def page_number(self, node_id):
        """The stock number a stock page id carries, or None for a mod's page."""
        number = _number(node_id)
        if FM_ID_ANCHOR_FIRST <= number <= FM_ID_ANCHOR_LAST:
            return number
        if FM_ID_STOCK_MENU_FIRST < number <= FM_ID_STOCK_MENU_LAST:
            return number
        return None

    def page_node(self, node_id):
        """The stock node a stock page id names, or None."""
        number = self.page_number(node_id)
        if number is None or number == FM_ID_STOCK_MENU_FIRST:
            return None
        if number < FM_ID_STOCK_MENU_FIRST:
            return self.anchor_node(number - FM_ID_ANCHOR_FIRST)
        return self.stock_page(number - FM_ID_STOCK_MENU_FIRST - 1)

    def anchor_id(self, node_address):
        for index in range(self.anchor_count()):
            if node_address and self.anchor_node(index) == node_address:
                return _make(FM_ID_ANCHOR_FIRST + index, 0)
        return None

    def page_id(self, node_address):
        """The id the stock provider gives a page node, or None."""
        anchor = self.anchor_id(node_address)
        if anchor is not None:
            return anchor
        for index in range(self.stock_page_count()):
            if self.stock_page(index) == node_address:
                return _make(FM_ID_STOCK_MENU_FIRST + 1 + index, 0)
        return None

    # -- lib/menu's tables -------------------------------------------------
    def item_count(self):
        return self.word(self._symbol('x70_menu_item_count'))

    def binding_count(self):
        return self.word(self._symbol('x70_menu_binding_count'))

    def binding(self, index):
        address = self.word(self._symbol('x70_menu_bindings') + index * 4)
        if not address:
            return None
        return MenuBinding.from_buffer_copy(
            self._bytes(address, ctypes.sizeof(MenuBinding)))

    def item_at(self, index):
        return self.word(self._symbol('x70_menu_items') + index * 4)

    def row_item(self, parent, raw):
        """x70_menu_row_item: the mod row declaration in row `raw`, or 0."""
        nodes = self._symbol('x70_menu_nodes')
        size = ctypes.sizeof(MenuNode)
        direct = (parent - nodes) & 0xFFFFFFFF
        if direct < self.item_count() * size and direct % size == 0:
            index = direct // size
            item = self.item_at(index)
            if item and self.item_struct(item).page:
                rows = self.word(self._symbol('x70_menu_page_rows') + index * 4)
                count = self.word(self._symbol('x70_menu_page_count') + index * 4)
                return self.word(rows + raw * 4) if raw < count else 0
        for b in range(self.binding_count()):
            binding = self.binding(b)
            if binding is None or binding.node != parent:
                continue
            if raw < binding.stock_rows + binding.added:
                child = self.word(binding.children + raw * 8 + 4)
                offset = (child - nodes) & 0xFFFFFFFF
                if child and offset < self.item_count() * size and offset % size == 0:
                    return self.item_at(offset // size)
        return 0

    def item_node(self, item_address):
        """x70_menu_item_node: the node a lib/menu declaration was built as."""
        if not item_address:
            return None
        item = self.item_struct(item_address)
        if item.open_page:
            item_address = item.open_page
        nodes = self._symbol('x70_menu_nodes')
        count = self.item_count()
        if not count:
            return None
        addresses = self._bytes(self._symbol('x70_menu_items'), count * 4)
        if len(addresses) != count * 4:
            raise UncoveredScreen('truncated menu item pointer table')
        # Read the live table even during a wait. Its bytes are the cache key,
        # and the read keeps table changes in the predicate's dependencies.
        if addresses != self._item_addresses:
            indices = {}
            for index, (address,) in enumerate(struct.iter_unpack('<I', addresses)):
                indices.setdefault(address, index)
            self._item_addresses = addresses
            self._item_indices = indices
        index = self._item_indices.get(item_address)
        return None if index is None else nodes + index * ctypes.sizeof(MenuNode)

    # -- the build's projection records -----------------------------------
    def records(self):
        if self._records is None:
            address = self._symbol('FM_projectionRecords')
            records = []
            for index in range(4096):
                record = self.word(address + index * 4)
                if not record:
                    break
                records.append(record)
            self._records = records
        return self._records

    def record(self, node_id):
        """FM_Projection_record: the camera address of a declared node's record."""
        return self._record_index().get((node_id, 0))

    def computed_record(self, number, place):
        """FM_Projection_rowNode, read backward: the record the build wrote
        for the row at `place` of the list ROWS record `number` computes."""
        return self._record_index().get((number, place + 1))

    def _record_index(self):
        """The build's records by the node each names and its place in a
        computed list; the build wrote them, and nothing rewrites them."""
        if self._record_places is None:
            index = {}
            for address in self.records():
                record = self.item_struct(address)
                index.setdefault((record.tree_node, record.context), address)
            self._record_places = index
        return self._record_places

    # -- ids to identities -------------------------------------------------
    def row_identity(self, row_id, place=None):
        """What a row id names: its key, the node it opens and its record.
        `place` is a computed row's place in its list, when the page gives it."""
        number = self.page_number(row_id)
        if number is not None:
            if _item(row_id):
                page = self.page_node(row_id)
                if page is None:
                    raise UncoveredScreen(f'page of row 0x{row_id:08x}')
                raw = _item(row_id) - 1
                rows = self._children(self.node(page))
                if raw >= len(rows):
                    raise UncoveredScreen(f'row 0x{row_id:08x} is past its table')
                key, child = rows[raw]
                return RowIdentity(key, child, self.row_item(page, raw),
                                   parent=page, raw=raw)
            # A page's or row anchor's id: the row that owns the node.
            node_address = self.page_node(row_id)
            if node_address is None:
                if number < FM_ID_STOCK_MENU_FIRST:
                    target = self.anchor_target(number - FM_ID_ANCHOR_FIRST)
                    if target is not None and target.page:
                        for raw, (key, child) in enumerate(self._children(self.node(target.page))):
                            if key == target.key and not child:
                                return RowIdentity(key, child, self.row_item(target.page, raw),
                                                   parent=target.page, raw=raw)
                    raise UnknownRow(f'anchor 0x{row_id:08x} has no row')
                raise UncoveredScreen(f'page 0x{row_id:08x}')
            parent = self.node(node_address).parent_14
            if not parent:
                raise UncoveredScreen(f'row 0x{row_id:08x} has no page')
            for raw, (key, child) in enumerate(self._children(self.node(parent))):
                if child == node_address:
                    return RowIdentity(key, node_address, self.row_item(parent, raw),
                                       parent=parent, raw=raw)
            # A replaced stock child still has its stock node and parent
            # pointers. Its record no longer belongs to the presented page.
            if number < FM_ID_STOCK_MENU_FIRST:
                raise UnknownRow(f'stock anchor 0x{row_id:08x} was replaced')
            raise UncoveredScreen(f'row 0x{row_id:08x} is not in its page')
        node = self.mod_node(row_id) if not _item(row_id) else None
        if node is not None and node.kind == KIND_LINK and node.ref:
            return self.row_identity(_make(node.ref, 0))
        record = self.record(row_id)
        if record is None and place is not None:
            record = self.computed_record(_number(row_id), place)
        if record is None:
            raise UnknownRow(f'row id 0x{row_id:08x}')
        return RowIdentity(self.item_struct(record).key, self.item_node(record), record)

    # -- declared actions --------------------------------------------------
    def mod_node(self, node_id):
        number = _number(node_id)
        if not FM_ID_MOD_FIRST <= number <= FM_ID_MOD_LAST:
            return None
        index = number - FM_ID_MOD_FIRST
        if index >= self.half(self._symbol('FM_modMenuNodeCount')):
            return None
        return ModMenuNode.from_buffer_copy(self._bytes(
            self._symbol('FM_modMenuNodes') + index * ctypes.sizeof(ModMenuNode),
            ctypes.sizeof(ModMenuNode)))

    def node_kind(self, node_id):
        node = self.mod_node(node_id)
        return None if node is None else node.kind

    def declared_action(self, node_id):
        """The action a declared node names (FM_ModMenu_describe's `ref`)."""
        node = self.mod_node(node_id)
        if node is None or node.kind not in (KIND_VALUE, KIND_COMMAND):
            return None
        return _make(node.ref, _item(node_id))

    def mod_action(self, action_id):
        number = _number(action_id)
        if not FM_ID_MOD_FIRST <= number <= FM_ID_MOD_LAST:
            return None
        index = number - FM_ID_MOD_FIRST
        if self._mod_actions is None:
            count = self.half(self._symbol('FM_modActionCount'))
            address = self._symbol('FM_modActions')
            self._mod_actions = [self.word(address + at * 4) for at in range(count)]
        if index >= len(self._mod_actions):
            return None
        return ActionDecl.from_buffer_copy(
            self._bytes(self._mod_actions[index], ctypes.sizeof(ActionDecl)))

    def declared_options(self, decl):
        """A declared value's options, as its provider lists them."""
        if decl.count or decl.option:
            raise UncoveredScreen('options computed while the camera runs')
        options = []
        value = self.int32(decl.value) if decl.value else None
        for index in range(decl.choice_count):
            choice = ActionChoice.from_buffer_copy(self._bytes(
                decl.choices + index * ctypes.sizeof(ActionChoice),
                ctypes.sizeof(ActionChoice)))
            options.append(Option(index, True, value is not None and choice.value == value))
        return options

def read_observation(memory, symbols, *, stable=True, complete=True):
    """The published observation, or None while a part of it is being written.
    The menu writes one screen's parts one after another through a frame:
    with `complete`, None too until the frame that wrote the last part ended
    (`complete` holds the `sequence` each frame step left)."""
    address = int(symbols['Focalized_observedMenuTree'])
    seen = Observation.from_buffer_copy(
        memory.read_memory(address, ctypes.sizeof(Observation), 0))
    if not seen.sequence or seen.sequence & 1:
        return None
    if stable and int.from_bytes(memory.read_memory(address, 4, 0), 'little') != seen.sequence:
        return None
    if stable and complete and seen.complete != seen.sequence:
        return None
    if (seen.depth > DEPTH or seen.row_count > ROWS or seen.tab_count > TABS
            or seen.hidden_count > HIDDEN or seen.options_listed > OPTIONS
            or seen.recipe_count > RECIPE_ROWS):
        raise ValueError('the menu observation is not a valid publication')
    return seen


def page_identity(seen, resolver):
    """The node tools know the page on top by, and the record behind it."""
    node = resolver.page_node(seen.page)
    if node is not None:
        return node, None
    # An interface arrangement supplies the rows of the selected native
    # root. Observers still address that root by its stock node.
    if seen.depth == 1 and seen.tab < seen.tab_count:
        native_root = resolver.page_node(seen.tabs[seen.tab])
        if native_root is not None:
            return native_root, None
    record = resolver.record(seen.page)
    if record is None:
        if _computed(seen.page):
            # A page that is a computed row has no node and no record: tools
            # know it by the handle its mod gave it (`handle`).
            return 0, None
        if resolver.node_kind(seen.page) == KIND_PAGE:
            # A declared page below a tree's root keeps no stock anchor or
            # record: the camera names it by the node the build gave it.
            return 0, None
        raise UncoveredScreen(f'page id 0x{seen.page:08x}')
    return resolver.item_node(record), record


def node_info(resolver, node):
    struct = resolver.node(node)
    return dict(menu_id=struct.index_0, type_code=struct.value_4,
                setting_id=struct.id_8, parent_pointer=struct.parent_14)


def _owner(seen, resolver):
    """The row of the page beneath that opened this one: its record and place.

    A declared page has no row of stock's own that names it (FM_StockMenu_row
    answers none), and the description leaves the owner empty for it."""
    if seen.depth < 2 or resolver.page_number(seen.stack[seen.depth - 1]) is None:
        return 0, 0xFFFF
    identity = resolver.row_identity(seen.stack[seen.depth - 1])
    if identity.parent is None or identity.raw is None:
        return 0, 0xFFFF
    place = seen.stack_place[seen.depth - 1]
    if place == PLACE_UNKNOWN:
        # The menu opened the page without listing the page beneath: the
        # row's place is its place in that page's table.
        place = _table_place(resolver, seen.stack_row[seen.depth - 1])
        if place is None:
            place = identity.raw
    return identity.menu_item, place


def _table_place(resolver, row_id):
    """The place of row `row_id` in its page's table: stock's table for one
    of stock's rows, the declared page's children for a declared node. None
    for a row the menu did not name or whose page has no table."""
    if row_id == FM_MENU_NONE:
        return None
    if resolver.page_number(row_id) is not None:
        try:
            return resolver.row_identity(row_id).raw
        except UncoveredScreen:
            return None
    node = resolver.mod_node(row_id)
    parent = resolver.mod_node(_make(node.parent, 0)) if node is not None else None
    if parent is None:
        return None
    place = _number(row_id) - parent.first_child
    return place if 0 <= place < parent.child_count else None


def _computed(row_id):
    """A row computed while the camera runs: its ROWS record's number, with
    the handle its mod gave it."""
    return _item(row_id) and FM_ID_MOD_FIRST <= _number(row_id) <= FM_ID_MOD_LAST


def _declared_value(resolver, node_id):
    """has_value, current_value and checked of a declared value node."""
    kind = resolver.node_kind(node_id)
    if kind != KIND_VALUE:
        return False, None, None
    action_id = resolver.declared_action(node_id)
    decl = resolver.mod_action(action_id) if action_id is not None else None
    if decl is None or decl.run:
        return False, None, None
    options = resolver.declared_options(decl)
    current = next((option.key for option in options if option.current), None)
    if current is None:
        # A value its action reads with its own function, or one that is
        # none of the declared choices: only camera code says what it holds.
        return True, None, None
    checked = None
    if decl.kind == ACTION_TOGGLE:
        checked = current != 0
    return True, current, checked


def _held(value, toggle):
    """has_value, current_value and checked from a row's FOCALIZED_MENU_VALUE_
    byte, or None for a row whose action the list has not read."""
    if value in (VALUE_UNREAD, VALUE_WIDE):
        return None
    current = -1 if value == VALUE_NONE else value
    return True, current, (value not in (0, VALUE_NONE)) if toggle else None


def _opened(resolver, identity):
    """The node a row opens: a hand-written lib/menu row's is the node its
    declaration was built as, or the page it names."""
    child = identity.child
    if child and identity.menu_item and not resolver.item_struct(identity.menu_item).tree_node:
        child = resolver.item_node(identity.menu_item) or child
    return child or 0


def _empty_identity():
    """A row tools have no key for: the description publishes it with none."""
    return RowIdentity(0, 0, 0)


def _listed_identity(resolver, row_id, place):
    try:
        return resolver.row_identity(row_id, place)
    except UnknownRow:
        if _computed(row_id):
            # A computed row the build wrote no record for: the handle its
            # mod gave it is its key.
            return RowIdentity(_item(row_id), 0, 0)
        return _empty_identity()


def _computed_places(seen):
    """Each computed row's place in its list: a list's rows follow one
    another in the page, the hidden ones among them. A page that is itself
    a computed row lists rows the build wrote no records for."""
    order = []
    for at in range(seen.row_count + 1):
        order.extend(seen.hidden[index] for index in range(seen.hidden_count)
                     if seen.hidden_before[index] == at)
        if at < seen.row_count:
            order.append(seen.rows[at])
    places, counted = {}, {}
    for row_id in order:
        if _computed(row_id) and not (_computed(seen.page)
                                      and _number(seen.page) == _number(row_id)):
            places[row_id] = counted.get(_number(row_id), 0)
            counted[_number(row_id)] = places[row_id] + 1
    return places


def page_rows(seen, resolver):
    """The page's rows in its own order: each listed row with its place among
    the listed rows, and each child the list passed over as hidden where it
    passed it, with None. A hidden row tools have no key for (a group, a
    link) is left out, as stock's own table has no row for it."""
    computed = _computed_places(seen)
    hidden = {}
    for at in range(seen.hidden_count):
        try:
            identity = resolver.row_identity(seen.hidden[at], computed.get(seen.hidden[at]))
        except UnknownRow:
            continue
        hidden.setdefault(seen.hidden_before[at], []).append((seen.hidden[at], identity))
    rows = []
    for at in range(seen.row_count + 1):
        rows.extend((row_id, identity, None) for row_id, identity in hidden.get(at, ()))
        if at < seen.row_count:
            rows.append((seen.rows[at], _listed_identity(
                resolver, seen.rows[at], computed.get(seen.rows[at])), at))
    return rows


def _row_key(identity, node, place):
    return (('item', identity.menu_item, identity.value) if identity.menu_item else
            ('row', node, place, identity.value))


def _page(seen, resolver):
    if seen.truncated:
        raise UncoveredScreen('a page with more rows than the observation lists')
    node, record = page_identity(seen, resolver)
    rows = page_rows(seen, resolver)
    places = {listed_at: index for index, (_, _, listed_at) in enumerate(rows)
              if listed_at is not None}
    raw_rows, statuses = [], []
    for index, (row_id, identity, listed_at) in enumerate(rows):
        child = _opened(resolver, identity)
        key = _row_key(identity, node, listed_at)
        if listed_at is None:
            # A hidden row is not focused and shows no value.
            has_value, current, checked = False, None, None
            statuses.append(3)
        else:
            status = seen.row_status[listed_at]
            # Focus never lands on a disabled row, a heading or a row that
            # only displays: tools read all three as disabled.
            statuses.append(0 if status & ROW_FOCUS else 2)
            # A row OK runs in place: RIGHT has no page to reach.
            if status & ROW_RUNS:
                child = 0
            held = _held(seen.row_value[listed_at], status & ROW_TOGGLE)
            has_value, current, checked = False, None, None
            if held is not None:
                has_value, current, checked = held
            elif not _computed(row_id) and resolver.mod_node(row_id) is not None:
                # A declared value the list has not shown: its declaration
                # says what it holds when it keeps it in a variable.
                resolver.read_variable = True
                try:
                    has_value, current, checked = _declared_value(resolver, row_id)
                except UncoveredScreen:
                    # Its options are computed while the camera runs.
                    has_value, current, checked = True, None, None
                if has_value and current is None:
                    resolver.unread.add((key, 'value'))
            elif (status & ROW_KIND) >> ROW_KIND_SHIFT == KIND_VALUE:
                resolver.unread.add((key, 'value'))
        if not has_value:
            current = None
        raw_rows.append(dict(index=index, value=identity.value, child_pointer=child,
                             identity=key, menu_item=identity.menu_item,
                             model_item=listed_at, listed_index=listed_at,
                             current_value=current, checked=checked))
    focus_owner, owner_row = _owner(seen, resolver)
    first_visible = min(max(0, seen.first_visible), seen.row_count)
    visible_count = min(max(0, seen.visible_count), seen.row_count - first_visible)
    # A page whose own view lays its rows out as tiles shows them all, and a
    # move past the grid's edge stops there.
    grid = seen.columns >= 2
    if grid:
        first_visible, visible_count = 0, seen.row_count
    depth = seen.depth
    metadata = node_info(resolver, node) if node else {}
    handle = _item(seen.page) if _computed(seen.page) else 0
    return dict(metadata, pointer=node, handle=handle,
        identity=('node', node) if node else ('page', seen.page) if handle
        else ('row', owner_row),
        screen_kind='grid' if grid else 'list' if depth <= 1 else 'full_page',
        owner='focalized-ui',
        owner_item=focus_owner, model_item=owner_row,
        raw_items=raw_rows,
        item_statuses=statuses,
        cursor=places.get(max(0, seen.focused_index), max(0, seen.focused_index)),
        focus='tabs' if seen.rail else 'rows',
        columns=seen.columns if grid else 1, rows_per_page=max(1, len(rows)),
        wraps_navigation=not grid,
        visible_indices=[places[listed_at] for listed_at in range(
            first_visible, min(seen.row_count, first_visible + visible_count))])


def _row_owner(seen, resolver, row_id):
    """The node and the record tools know a row's own screen by. The page
    beneath stays listed while the row's screen is over it."""
    try:
        identity = resolver.row_identity(row_id, _computed_places(seen).get(row_id))
    except UnknownRow:
        if row_id == seen.picker_node:
            owner = resolver.action_choice_owners.get(_number(seen.picker_action))
            if owner is not None:
                return 0, owner
        return 0, 0
    node = identity.child
    if not node and identity.menu_item:
        node = resolver.item_node(identity.menu_item)
    return node or 0, identity.menu_item or 0


def _signed(value):
    return ctypes.c_int32(value).value


def _options(seen):
    """The open list's options, as the menu read them from the action."""
    if seen.options_listed != seen.option_count:
        raise UncoveredScreen('more options than the observation lists')
    current = seen.picker_current
    return [Option(seen.option_keys[index], bool(seen.option_allowed[index] & OPTION_ALLOWED),
                   seen.option_keys[index] == current)
            for index in range(seen.options_listed)]


def _owner_row(seen):
    """The focused row of the page the options are presented over."""
    return seen.focused_index if seen.focused_index >= 0 else 0xFFFF


def _option_rows(options, node, record, owner_row, current):
    return [dict(index=index, value=option.key, child_pointer=0,
                 identity=('item', record, option.key) if record else
                 ('row', node, owner_row, option.key),
                 menu_item=record, model_item=owner_row, listed_index=index,
                 current_value=current, checked=None)
            for index, option in enumerate(options)]


def _screen(resolver, node, owner_row, **fields):
    """A screen over the page: known by its row's node, or by the row."""
    metadata = node_info(resolver, node) if node else {}
    return dict(metadata, pointer=node,
        identity=('node', node) if node else ('row', owner_row),
        owner='focalized-ui', model_item=owner_row, **fields)


def _slider(seen, resolver):
    """A range's steps on the live slider: one row, the step shown."""
    node, record = _row_owner(seen, resolver, seen.picker_node)
    key = seen.picker_key if seen.picker_key != FM_ACTION_NONE else seen.picker_current
    row = dict(index=0, value=0, child_pointer=0, identity=('row', node, 0, 0),
               menu_item=0, model_item=0, listed_index=0, current_value=_signed(key),
               checked=None)
    return _screen(resolver, node, _owner_row(seen), screen_kind='live_slider',
                   owner_item=record, raw_items=[row], item_statuses=[0], cursor=0,
                   focus='tabs' if seen.rail else 'rows', columns=1, rows_per_page=1,
                   wraps_navigation=True, visible_indices=[0])


def _picker(seen, resolver):
    kind = seen.options_kind
    if kind in (OPTIONS_NONE, OPTIONS_LIVE):
        raise Unsettled('the options are not listed yet')
    if kind == OPTIONS_SLIDER:
        return _slider(seen, resolver)
    if kind != OPTIONS_LIST:
        return _operations(seen, resolver)
    node, record = _row_owner(seen, resolver, seen.picker_node)
    options = _options(seen)
    owner_row = _owner_row(seen)
    rows = _option_rows(options, node, record, owner_row, _signed(seen.picker_current))
    return _screen(resolver, node, owner_row, screen_kind='popup', owner_item=record,
                   picker_action=seen.picker_action,
                   raw_items=rows,
                   item_statuses=[0 if option.allowed else 2 for option in options],
                   cursor=max(0, seen.option_index),
                   focus='tabs' if seen.rail else 'rows', columns=1,
                   rows_per_page=max(1, len(rows)), wraps_navigation=True,
                   visible_indices=list(range(len(rows))))


def _live_picker(seen, resolver):
    """The live picker: a value's options on the wheel, or the shift grid."""
    node, record = _row_owner(seen, resolver, seen.live_row)
    owner_row = _owner_row(seen)
    if seen.live_shift:
        rows = [dict(index=axis, value=axis, child_pointer=0,
                     identity=('item', record, axis) if record else
                     ('row', node, owner_row, axis),
                     menu_item=record, model_item=owner_row, listed_index=axis,
                     current_value=seen.live_values[axis], checked=None)
                for axis in range(2)]
        return _screen(resolver, node, owner_row, screen_kind='editor', owner_item=record,
                       raw_items=rows, item_statuses=[0, 0], cursor=0,
                       focus='tabs' if seen.rail else 'fields', columns=0,
                       rows_per_page=2, wraps_navigation=False, visible_indices=[0, 1])
    if (seen.options_kind != OPTIONS_LIVE or seen.picker_node != seen.live_row
            or seen.option_count != seen.live_count):
        raise Unsettled("the wheel's options are not listed yet")
    options = _options(seen)
    rows = _option_rows(options, node, record, owner_row, _signed(seen.picker_current))
    first = min(max(0, seen.live_first), len(rows))
    visible = min(max(0, seen.live_visible), len(rows) - first)
    return _screen(resolver, node, owner_row, screen_kind='live_picker', owner_item=record,
                   picker_action=seen.picker_action,
                   raw_items=rows,
                   item_statuses=[0 if option.allowed else 2 for option in options],
                   cursor=max(0, seen.live_index),
                   focus='tabs' if seen.rail else 'rows', columns=0,
                   rows_per_page=max(1, len(rows)), wraps_navigation=True,
                   visible_indices=list(range(first, first + visible)))


def _operations(seen, resolver):
    """A page's operations or check boxes: its shown children, listed over
    the row that opens the page."""
    if seen.options_listed != seen.option_count:
        raise UncoveredScreen('more options than the observation lists')
    node, record = _row_owner(seen, resolver, seen.picker_node)
    checklist = seen.options_kind == OPTIONS_CHECKLIST
    rows, statuses = [], []
    for index in range(seen.options_listed):
        bits = seen.option_allowed[index]
        identity = _listed_identity(resolver, seen.option_keys[index], None)
        key = _row_key(identity, node, index)
        current = checked = None
        if checklist:
            # A box is read when its list shows it.
            if bits & OPTION_BOX:
                checked = bool(bits & OPTION_CHECKED)
                current = int(checked)
            else:
                resolver.unread.add((key, 'value'))
        rows.append(dict(index=index, value=identity.value,
                         child_pointer=0 if bits & OPTION_RUNS else _opened(resolver, identity),
                         identity=key, menu_item=identity.menu_item, model_item=index,
                         listed_index=index, current_value=current, checked=checked))
        statuses.append(0 if bits & OPTION_ALLOWED else 2)
    return _screen(resolver, node, _owner_row(seen),
                   screen_kind='checklist' if checklist else 'popup', owner_item=record,
                   raw_items=rows, item_statuses=statuses, cursor=max(0, seen.option_index),
                   focus='tabs' if seen.rail else 'rows', columns=1,
                   rows_per_page=max(1, len(rows)), wraps_navigation=True,
                   visible_indices=list(range(len(rows))))


def _plain_rows(node, count, **fields):
    """Rows that are only places: a field, a frame, an answer."""
    return [dict(dict(index=index, value=index, child_pointer=0,
                      identity=('row', node, 0, index), menu_item=0, model_item=0,
                      listed_index=index, current_value=None, checked=None), **fields)
            for index in range(count)]


def _top(seen):
    return seen.stack[seen.depth - 1] if 0 < seen.depth <= DEPTH else FM_MENU_NONE


def _editor(seen, resolver):
    """A value editor: its fields, the focused one and the values staged."""
    node, record = _row_owner(seen, resolver, _top(seen))
    count = min(max(0, seen.editor_field_count), EDITOR_FIELDS)
    rows = _plain_rows(node, count)
    for index, row in enumerate(rows):
        row['current_value'] = seen.editor_values[index]
    return _screen(resolver, node, _owner_row(seen), screen_kind='editor', owner_item=record,
                   raw_items=rows, item_statuses=[0] * count,
                   cursor=max(0, seen.editor_field),
                   focus='tabs' if seen.rail else 'fields', columns=0,
                   rows_per_page=max(1, count), wraps_navigation=False,
                   visible_indices=list(range(count)))


def _frames(seen, resolver):
    """A frame screen: the frame playback shows, and how many it has."""
    top = _top(seen)
    try:
        node = (resolver.row_identity(top).child if _item(top)
                else resolver.page_node(top)) or 0
    except UncoveredScreen:
        node = 0
    count = min(max(0, seen.frame_count), ROWS)
    rows = _plain_rows(node, count, value=0, identity=('row', node, 0, 0), checked=False)
    return _screen(resolver, node, 0xFFFF, screen_kind='frames', owner_item=0,
                   raw_items=rows, item_statuses=[0] * count,
                   cursor=max(0, seen.frame_index),
                   focus='tabs' if seen.rail else 'rows', columns=0,
                   rows_per_page=max(1, count), wraps_navigation=False,
                   visible_indices=[0] if count else [])


def _question(seen, resolver):
    """A question over the page: accept and cancel. Tools know it by the
    page of the row that asks."""
    try:
        node = resolver.row_identity(_top(seen)).parent or 0
    except UncoveredScreen:
        node = 0
    return dict(pointer=node, identity=('node', node) if node else ('row', 0),
                owner='focalized-ui', model_item=0, screen_kind='confirmation', owner_item=0,
                raw_items=_plain_rows(node, 2), item_statuses=[0, 0],
                cursor=0 if seen.question_index == 0 else 1,
                focus='tabs' if seen.rail else 'rows', columns=0, rows_per_page=2,
                wraps_navigation=False, visible_indices=[0, 1])


def _modal(seen, screen):
    """A page's dialog or keyboard, over whatever the page shows: the
    dialog's actions take the place of the rows; a keyboard keeps them."""
    dialog = seen.modal_dialog
    actions = 0 if not dialog else 1 if dialog in (DIALOG_NOTICE, DIALOG_ALERT) else 2
    screen['screen_kind'] = 'confirmation' if dialog else 'editor'
    screen['focus'] = ('tabs' if seen.rail else 'fields' if seen.modal_keyboard else 'rows')
    if actions:
        screen.update(raw_items=_plain_rows(screen['pointer'], actions),
                      item_statuses=[0] * actions, cursor=seen.modal_focus,
                      rows_per_page=actions, visible_indices=list(range(actions)))
    return screen


class ScreenRow(object):
    """One listed row of the screen on top, or one of its hidden rows."""
    __slots__ = ('key', 'child', 'menu_item', 'row_index', 'current_value', 'has_value',
                 'checked', 'disabled')

    def __init__(self, item, status):
        self.key = item['value']
        self.child = item['child_pointer']
        self.menu_item = item['menu_item']
        self.row_index = item['model_item']
        # None for a row with no value and for one its list has not read.
        self.current_value = item['current_value']
        self.has_value = item['current_value'] is not None
        self.checked = item['checked']
        self.disabled = status == 2

    def __repr__(self):
        return 'ScreenRow(%s)' % ', '.join(
            '%s=%r' % (name, getattr(self, name)) for name in self.__slots__)


class Screen(object):
    """The screen on top as tools address it: stock's node, the rows the
    menu lists in their order, and where focus is among them."""

    def __init__(self, seen, fields, unread=()):
        self.fields = fields
        self.unread = frozenset(unread)
        items = fields['raw_items']
        statuses = fields['item_statuses']
        listed = sorted((item for item in items if item['listed_index'] is not None),
                        key=lambda item: item['listed_index'])
        self.rows = [ScreenRow(item, statuses[item['index']]) for item in listed]
        self.hidden_rows = [ScreenRow(item, 3) for item in items
                            if item['listed_index'] is None]
        self.node = fields['pointer']
        self.count = len(self.rows)
        self.hidden_count = len(self.hidden_rows)
        cursor = fields['cursor']
        focused = items[cursor]['listed_index'] if 0 <= cursor < len(items) else None
        self.cursor = cursor if focused is None else focused
        self.kind = fields['screen_kind']
        self.popup = popup_state(seen) != 'closed'
        self.editor = self.kind == 'editor'
        self.editor_definition = seen.editor_definition if seen.editor else 0
        self.wraps = bool(fields['wraps_navigation'])
        self.tab = seen.tab
        self.tab_count = seen.tab_count
        self.rail = bool(seen.rail)
        self.depth = page_depth(seen)
        self.columns = fields['columns']
        self.owner = fields['owner_item']
        self.owner_row = fields['model_item']
        visible = [items[index]['listed_index'] for index in fields['visible_indices']]
        self.first_visible = visible[0] if visible else 0
        self.visible_count = len(visible)

    def model(self):
        """The dictionary camera.menu() returns."""
        from fujimod.walkthroughs.menu import menu_model
        return menu_model(dict(self.fields))

    def __repr__(self):
        return ('Screen(node=0x%x, kind=%r, count=%d, cursor=%d, popup=%r, editor=%r, '
                'rail=%r, tab=%d, depth=%d)' % (
                    self.node, self.kind, self.count, self.cursor, self.popup, self.editor,
                    self.rail, self.tab, self.depth))


def screen_from_observation(seen, resolver):
    """The screen on top, read from the observation alone."""
    fields = _screen_fields(seen, resolver)
    return Screen(seen, fields, resolver.unread)


def menu_from_observation(seen, resolver):
    """The dictionary camera.menu() returns, read from the observation alone."""
    from fujimod.walkthroughs.menu import menu_model
    return menu_model(_screen_fields(seen, resolver))


def _recipe_editor(seen, resolver):
    rows = [
        dict(index=index, value=index, listed_index=index, child_pointer=0,
             identity=('row', seen.page, index, 0), model_item=0, menu_item=0,
             current_value=item.current, checked=None)
        for index, item in enumerate(seen.recipe_rows[:seen.recipe_count])
    ]
    # The opening menu row names the entry point. Choices in the column
    # belong to each adjustment row, so it has no stock option owner.
    return _screen(resolver, 0, _owner_row(seen), screen_kind='recipe_editor',
                   owner_item=0, handle=_item(seen.page) if _computed(seen.page) else 0,
                   raw_items=rows, item_statuses=[0] * len(rows), cursor=seen.recipe_focused,
                   focus='rows', columns=1, rows_per_page=8, wraps_navigation=False,
                   visible_indices=[])


def _screen_fields(seen, resolver):
    resolver.unread = set()
    resolver.read_variable = False
    with resolver.one_screen():
        if seen.question:
            screen = _question(seen, resolver)
        elif seen.frames:
            screen = _frames(seen, resolver)
        elif seen.live_picker:
            screen = _live_picker(seen, resolver)
        elif seen.recipe_count:
            screen = _recipe_editor(seen, resolver)
        elif seen.editor:
            screen = _editor(seen, resolver)
        elif seen.picker:
            screen = _picker(seen, resolver)
        else:
            screen = _page(seen, resolver)
    if seen.modal_dialog or seen.modal_keyboard:
        screen = _modal(seen, screen)
    return screen


def rail_tabs(seen, resolver):
    """Each tab of the rail as (stock node, first row, rows, icon, mode box):
    the tab shapes the menu publishes, the last tab of a page taking the rest
    of its listed rows."""
    tabs = []
    for index in range(seen.tab_count):
        node = resolver.page_node(seen.tabs[index]) or 0
        rows = seen.tab_rows[index]
        if not rows and (seen.tabs[index] == seen.page or
                         (seen.depth == 1 and index == seen.tab)):
            rows = max(0, seen.row_count - seen.tab_first[index])
        tabs.append((node, seen.tab_first[index], rows, seen.tab_vector[index],
                     seen.tab_badge[index]))
    return tabs


def child_id(parent, index):
    """Focal_childID: the id of a component's own part."""
    scope, key = parent & 0xFFFFFFFF, index & 0xFFFFFFFF
    value = scope ^ ((key + 0x9E3779B9 + (scope << 6) + (scope >> 2)) & 0xFFFFFFFF)
    value ^= value >> 16
    value = (value * 0x7FEB352D) & 0xFFFFFFFF
    value ^= value >> 15
    return value or 1


# The parts of the toolkit's components the menu's elements own.
NAVIGATION_PAGE_PART = 1       # Focal_Navigation_pageID
SCROLL_CONTENT_PART = 1        # the scroll view's content layer
SCROLL_INDICATOR_PART = 2
PRESENTATION_PANEL_PART = 2    # Focal_Presentation_panelID
OPTION_LIST_SCROLL_PART = 4    # OptionList.c


def layer_geometry(memory, symbols, seen, toolkit=None):
    """Where the rows and the options presented are laid out, read from the
    toolkit's layer tree by the elements the observation names. Keys are the
    snapshot's (tools/focalized_ui/model.py AppSnapshot); one whose layer is
    not in the tree is absent. With a `Toolkit`, the sizes the theme gives
    are added: the title's, the tabs' and the guide's height, the rows' and
    the options' pitch, and the options' width and top."""
    from tools.focalized_ui import drawn_text
    word = lambda address: int.from_bytes(memory.read_memory(address, 4, 0), 'little')
    runtime = word(int(symbols['FM_FocalHost__toolkit']))
    if not runtime:
        return {}
    address = runtime + word(int(symbols['FM_FocalHost_treeOffset']))
    tree = drawn_text.Tree.from_buffer_copy(
        bytes(memory.read_memory(address, ctypes.sizeof(drawn_text.Tree), 0)))
    if not 0 < tree.count <= tree.capacity:
        raise ValueError('GL layer tree has an invalid count')
    layers = drawn_text.layer_array(memory, symbols, tree)
    # A slot at or past the count is zeroed, so its links name the root.
    live, visited, pending = {}, set(), [0]
    while pending:
        index = pending.pop()
        if index >= tree.count or index in visited:
            raise ValueError('GL layer tree has an invalid child chain')
        visited.add(index)
        live.setdefault(layers[index].model.id, index)
        child = layers[index].model.first_child
        while child != drawn_text.LAYER_NONE:
            if child >= tree.count or len(pending) > tree.count:
                raise ValueError('GL layer tree has an invalid sibling chain')
            pending.append(child)
            child = layers[child].model.next_sibling

    def frame(index):
        return drawn_text._content_origin(layers, index, tree.capacity, own_origin=False)

    def scrolled(scroll):
        content = live.get(child_id(scroll, SCROLL_CONTENT_PART))
        return layers[content].model.bounds_origin_y if content is not None else 0.0

    out = {}
    clip = live.get(seen.scroll) if seen.scroll else None
    if clip is not None:
        x, y, _, _ = frame(clip)
        page = live.get(child_id(seen.navigation, NAVIGATION_PAGE_PART))
        if page is not None:
            x -= layers[page].model.position_x
            y -= layers[page].model.position_y
        out.update(rows_left=x, rows_top=y, rows_width=layers[clip].model.width,
                   rows_height=layers[clip].model.height,
                   rows_scroll_offset=scrolled(seen.scroll))
        indicator = live.get(child_id(seen.scroll, SCROLL_INDICATOR_PART))
        if indicator is not None:
            out.update(rows_indicator_top=frame(indicator)[1],
                       rows_indicator_height=layers[indicator].model.height)
    if seen.live_picker and not seen.live_shift:
        out.update(popup_left=seen.live_left, popup_width=seen.live_width,
                   popup_options_top=seen.live_top, popup_scroll_offset=seen.live_scroll)
    elif seen.picker and seen.picker_list:
        panel = live.get(child_id(seen.picker_list, PRESENTATION_PANEL_PART))
        if panel is not None and layers[panel].model.width > 0 and layers[panel].model.height > 0:
            _, panel_top, scale_x, _ = frame(panel)
            panel_width = layers[panel].model.width * scale_x
            out.update(popup_left=layers[0].model.width - panel_width,
                       popup_scroll_offset=scrolled(
                           child_id(seen.picker_list, OPTION_LIST_SCROLL_PART)))
    sizes = toolkit.sizes(layers[0].model.height) if toolkit is not None else None
    if sizes is None:
        return out
    arranged = seen.depth == 1 and seen.tab < seen.tab_count and seen.tabs[seen.tab] != seen.page
    out.update(title_height=sizes['title_height'], tab_height=sizes['tab_height'],
               guide_height=sizes['guide_height'],
               row_height=sizes['grouped_row_height'] if arranged else sizes['row_height'],
               popup_option_pitch=sizes['row_height'])
    if seen.list:
        end = min(seen.first_visible + seen.visible_count, seen.row_count)
        for index in (seen.focused_index, *range(max(seen.first_visible, 0), end)):
            if not 0 <= index < seen.row_count or (seen.row_status[index] & ROW_KIND) >> ROW_KIND_SHIFT == KIND_GROUP:
                continue
            cell = live.get(child_id(seen.list, index + 1))
            if cell is not None:
                out['row_height'] = layers[cell].model.height
                break
    if seen.live_picker and not seen.live_shift:
        # The live picker's wheel is the options' list on this screen.
        out['popup_option_pitch'] = sizes['picker_pitch']
    elif 'popup_left' in out:
        # A sheet covers the page under its own title; a popover sits beside
        # the row that opened it, inside its border.
        push = toolkit.push(seen.picker_list)
        sheet = push is not None and push.kind == PUSH_WINDOW
        border = 0.0 if sheet else sizes['popup_border_width']
        out.update(popup_width=panel_width - border,
                   popup_options_top=panel_top + (sizes['title_height'] if sheet else border))
    else:
        # With nothing presented the first option sits just past the
        # screen's trailing edge.
        out.update(popup_left=layers[0].model.width, popup_width=0.0, popup_options_top=0.0,
                   popup_scroll_offset=0.0)
    return out


class PushState(ctypes.Structure):
    """struct Focal_PushState (lib/focal/ui/include/focal_transition.h)."""
    _fields_ = [('sequence', ctypes.c_uint32), ('kind', ctypes.c_uint32),
                ('moving', ctypes.c_uint32), ('progress', ctypes.c_float),
                ('front_x', ctypes.c_float), ('underneath_x', ctypes.c_float),
                ('underneath_y', ctypes.c_float), ('underneath_scale', ctypes.c_float),
                ('scrim', ctypes.c_float)]


# struct Focal_PushRecord (lib/focal/ui/ui_internal.h): the magic, then the
# state. A navigation's and a presentation's record both begin with one. A
# presentation's (presentation.c) follows it with a pointer and the element
# id; a navigation's (navigation.c) with its struct Focal_NavigationState.
PUSH_RECORD_MAGIC = 0x50555348
PUSH_RECORD_ID = 4 + ctypes.sizeof(PushState) + 4
# enum Focal_PushKind
PUSH_POPUP, PUSH_WINDOW, PUSH_PAGE = range(3)


# Where the toolkit's records keep what is read here: each member's offset in
# its struct (lib/focal/ui/ui_internal.h, focal_layer_layout.h,
# focal_components.h). A release image carries no DWARF to read them from;
# test_observation.py checks them against the camera compiler.
TOOLKIT_MEMBERS = {
    ('Focal_UI', 'layout'): 0, ('Focal_LayerLayout', 'environment'): 84,
    ('Focal_LayerLayout', 'tree'): 16, ('Focal_LayerLayout', 'roots'): 68,
    ('Focal_LayerLayout', 'running'): 76,
    ('Focal_UI', 'tree'): 120, ('Focal_UI', 'records'): 2704,
    ('Focal_UI', 'data_records'): 3728,
    ('Focal_Record', 'active'): 48, ('Focal_Record', 'theme'): 72,
    ('Focal_Record', 'data'): 88,
    ('Focal_Theme', 'picker'): 796, ('Focal_PickerStyle', 'pitch'): 0,
    ('Focal_Theme', 'rows_per_page'): 1948, ('Focal_Theme', 'title_height'): 2032,
    ('Focal_Theme', 'tab_height'): 2034, ('Focal_Theme', 'guide_height'): 2036,
    ('Focal_Theme', 'popup_border_width'): 2178,
    ('Focal_NavigationState', 'id'): 72,
}


class Toolkit(object):
    """What the toolkit keeps in its own memory and no layer holds: the
    theme's sizes and the push records."""

    def __init__(self, memory, symbols, members=None):
        self.memory = memory
        self.symbols = symbols
        self.members = TOOLKIT_MEMBERS if members is None else members
        self._push = {}

    def member_offset(self, struct, member):
        return self.members[struct, member]

    def _word(self, address):
        return int.from_bytes(self.memory.read_memory(address, 4, 0), 'little')

    def _half(self, address):
        return int.from_bytes(self.memory.read_memory(address, 2, 0), 'little')

    def ui(self):
        """The toolkit's struct Focal_UI, or 0 before it is created. The
        runtime keeps its pointer right after the layer tree
        (struct FM_FocalToolkit, lib/focal-host/camera/engine.c), and the
        UI names that tree: one that does not is not read."""
        from tools.focalized_ui import drawn_text
        toolkit = self._word(int(self.symbols['FM_FocalHost__toolkit']))
        if not toolkit:
            return 0
        tree = toolkit + self._word(int(self.symbols['FM_FocalHost_treeOffset']))
        ui = self._word(tree + ctypes.sizeof(drawn_text.Tree))
        if ui and self._word(ui + self.member_offset('Focal_UI', 'tree')) != tree:
            raise ValueError("the toolkit's UI is not kept after its layer tree")
        return ui

    def _records(self, ui):
        """Each active component record: its address."""
        first = self.member_offset('Focal_UI', 'records')
        count = (self.member_offset('Focal_UI', 'data_records') - first) // 4
        table = self.memory.read_memory(ui + first, count * 4, 0)
        active = self.member_offset('Focal_Record', 'active')
        for at in range(count):
            record = int.from_bytes(table[at * 4:at * 4 + 4], 'little')
            if record and self.memory.read_memory(record + active, 1, 0)[0]:
                yield record

    def theme(self):
        """The struct Focal_Theme the menu is drawn with, or 0: the one a
        pass is under, or between passes the one a record keeps for its
        observer."""
        ui = self.ui()
        if not ui:
            return 0
        theme = self._word(ui + self.member_offset('Focal_UI', 'layout') +
                           self.member_offset('Focal_LayerLayout', 'environment'))
        if theme:
            return theme
        kept = self.member_offset('Focal_Record', 'theme')
        for record in self._records(ui):
            theme = self._word(record + kept)
            if theme:
                return theme
        return 0

    def sizes(self, screen_height):
        """The theme's sizes the geometry is made of, or None with no theme.
        `row_height` is Focal_Row_height: the rows share what the title
        leaves of the screen. Grouped rows round their pitch before layout.
        """
        theme = self.theme()
        if not theme:
            return None
        offset = lambda member: theme + self.member_offset('Focal_Theme', member)
        title = self._half(offset('title_height'))
        rows_per_page = ctypes.c_float.from_buffer_copy(
            self.memory.read_memory(offset('rows_per_page'), 4, 0)).value
        pitch = ((screen_height - title) / rows_per_page
                 if rows_per_page > 0 and screen_height > title else 0.0)
        return dict(title_height=float(title),
                    tab_height=float(self._half(offset('tab_height'))),
                    guide_height=float(self._half(offset('guide_height'))),
                    popup_border_width=float(self._half(offset('popup_border_width'))),
                    picker_pitch=float(self._half(
                        offset('picker') + self.member_offset('Focal_PickerStyle', 'pitch'))),
                    row_height=float(int(pitch)), grouped_row_height=float(int(pitch + 0.5)))

    def _push_at(self, record, element):
        """The push state in `record`'s data when it is `element`'s."""
        data = record + self.member_offset('Focal_Record', 'data')
        head = self.memory.read_memory(data, PUSH_RECORD_ID + 4, 0)
        if int.from_bytes(head[:4], 'little') != PUSH_RECORD_MAGIC:
            return None
        if int.from_bytes(head[PUSH_RECORD_ID:], 'little') != element:
            navigation = 4 + ctypes.sizeof(PushState) + self.member_offset('Focal_NavigationState', 'id')
            if self._word(data + navigation) != element:
                return None
        return PushState.from_buffer_copy(head[4:4 + ctypes.sizeof(PushState)])

    def push(self, element):
        """Focal_PushState_at: the motion a navigation stack or a
        presentation records for its element id, or None. Read again while
        its sequence is odd."""
        ui = self.ui() if element else 0
        if not ui:
            return None
        active = self.member_offset('Focal_Record', 'active')
        record = self._push.get(element)
        if record is not None and self.memory.read_memory(record + active, 1, 0)[0]:
            state = self._push_at(record, element)
            if state is not None:
                return state
        self._push.pop(element, None)
        for record in self._records(ui):
            state = self._push_at(record, element)
            if state is not None:
                self._push[element] = record
                return state
        return None


def push_state(seen, toolkit):
    """The motion the page or the presented options carry: the
    presentation's own while it is shown, else the navigation stack's."""
    element = seen.picker_list if seen.picker and seen.picker_list else seen.navigation
    return toolkit.push(element)


# enum Focal_FocusScope, as the snapshot names where focus is.
FOCUS_ROWS, FOCUS_TABS, FOCUS_POPUP = range(3)


def _presents_options(seen):
    """Options, operations or check boxes are over the page; a range's
    slider is a page of its own."""
    return bool(seen.picker) and seen.options_kind != OPTIONS_SLIDER


def page_depth(seen):
    """The page count tools know as the depth: the navigation stack without
    the overlay on top of it. A value's options, a page's operations and a
    question are overlays; a slider, the live picker, an editor and a frame
    screen are pages."""
    if not seen.depth:
        return 0
    if seen.question:
        return seen.depth - 1
    if seen.live_picker or seen.editor or seen.frames:
        return seen.depth
    return seen.depth - 1 if _presents_options(seen) else seen.depth


def popup_state(seen):
    """'open' while something is presented over the page (options, a
    question, the live picker, a dialog or the keyboard), 'leaving' while it
    moves out and the page beneath already takes the keys, else 'closed'."""
    presented = (seen.question or seen.live_picker or seen.modal_dialog
                 or seen.modal_keyboard or _presents_options(seen))
    return 'closed' if not presented else 'leaving' if seen.leaving else 'open'


def shown(seen):
    """Where focus is and what is listed, under the snapshot's names."""
    count = max(0, seen.row_count)
    first = min(max(0, seen.first_visible), count)
    current = -1
    if seen.picker:
        current = next((at for at in range(seen.options_listed)
                        if seen.option_keys[at] == seen.picker_current), -1)
    return dict(tab=seen.tab, tab_count=seen.tab_count, depth=page_depth(seen),
                focus=FOCUS_POPUP if seen.picker else FOCUS_TABS if seen.rail else FOCUS_ROWS,
                rail_focused=seen.rail, focused=max(0, seen.focused_index),
                focused_item=max(0, seen.focused_index), item_count=count,
                first_visible=first,
                visible_count=min(max(0, seen.visible_count), count - first),
                popup_open=int(bool(seen.picker)),
                popup_focused=max(0, seen.option_index) if seen.picker else 0,
                popup_count=max(0, seen.option_count) if seen.picker else 0,
                popup_current=current)


def text(value):
    """A struct Focal_Text as a string."""
    return bytes(value.utf8).split(b'\0')[0].decode('utf-8', 'replace')


def _wheel(seen):
    return bool(seen.live_picker) and not seen.live_shift


def shown_texts(seen):
    """The texts the screen shows, as the menu held them when it filled the
    title, the focused row and the focused option."""
    presented = seen.picker or seen.question or seen.live_picker
    option = text(seen.option_label) if presented else ''
    if _wheel(seen) and text(seen.live_name):
        # The wheel labels an option by its name.
        option = text(seen.live_name)
    return dict(
        # A page of tiles is titled by its focused tile, as EDIT/SAVE QUICK
        # MENU names the function in its slot.
        title=text(seen.modal_title if seen.modal_dialog or seen.modal_keyboard
                   else seen.live_title if seen.live_picker
                   else seen.focused_label if seen.columns else seen.title),
        focused_label=text(seen.focused_label),
        focused_value=text(seen.live_name if _wheel(seen) else seen.focused_value),
        popup_focused_label=option)


def snapshot_fields(seen):
    """`shown`, with what is presented over the page as the snapshot names
    it: a question's two answers, the live picker's wheel and a dialog's
    actions stand where a list's options do; a range's slider is a page."""
    out = shown(seen)
    out['editor_open'] = 0
    if seen.question:
        out.update(popup_open=1, popup_count=2,
                   popup_focused=0 if seen.question_index == 0 else 1)
    elif seen.frames:
        pass
    elif seen.live_picker:
        out.update(popup_open=1, popup_focused=max(0, seen.live_index),
                   popup_count=max(0, seen.live_count),
                   popup_current=seen.live_current if seen.live_current >= 0 else -1,
                   editor_open=int(bool(seen.live_shift)))
    elif seen.editor:
        out['editor_open'] = 1
    elif seen.picker and seen.options_kind == OPTIONS_SLIDER:
        out['popup_open'] = 0
    if seen.modal_dialog or seen.modal_keyboard:
        dialog = seen.modal_dialog
        out.update(popup_open=1, popup_focused=seen.modal_focus, popup_current=-1,
                   popup_count=0 if not dialog else
                   1 if dialog in (DIALOG_NOTICE, DIALOG_ALERT) else 2,
                   editor_open=int(bool(seen.modal_keyboard)))
    return out


# How a tool hears that the menu applied a row's action.
(APPLY_UNREPORTED,     # nothing a tool records
 APPLY_COMMAND,        # the row's record ran its command
 APPLY_OPTION,         # the row's record, and the option's place
 APPLY_STOCK_OPTION,   # stock's choice table node, and the key
 ) = range(4)

Applied = collections.namedtuple('Applied', 'kind record node key place action',
                                 defaults=(None,))


def _applied_place(seen, resolver, node_id, key):
    """An applied option's place among its action's options, -1 for a key
    that is none of them, or None when only camera code lists them."""
    if (seen.picker_node == node_id and seen.options_kind in (OPTIONS_LIST, OPTIONS_LIVE)
            and seen.options_listed == seen.option_count):
        return next((at for at in range(seen.options_listed)
                     if seen.option_keys[at] == key), -1)
    action = resolver.declared_action(node_id)
    decl = resolver.mod_action(action) if action is not None else None
    if decl is None or decl.count or decl.option:
        return None
    # A declared action's option keys are their places.
    count = 2 if decl.kind == ACTION_TOGGLE else decl.choice_count
    return key if key < count else -1


def applied(seen, resolver, node=None, action=None, key=None, listed=None):
    """What the menu last applied through a row's action, as tools record
    it, or None when it has applied nothing. `node` and `key` are the
    arguments of Focalized_MenuObservation_applied for a tool stopped at its
    entry, before the observation holds them. `action` overrides the published
    action for that entry probe. `listed(record)` is the number of choices a
    record lists, or None when the tool does not know.

    The row's record is the one the build wrote for a declared row, or the
    hand-written one of a mod's row on a stock page; one of stock's own rows
    has none, only stock's node for its choice table."""
    node_id = seen.applied_node if node is None else node
    action_id = seen.applied_action if action is None else action
    action_id = None if action_id == FM_ACTION_NONE else action_id
    key = seen.applied_key if key is None else key
    if node_id == FM_MENU_NONE:
        return None
    stock_node, record = _row_owner(seen, resolver, node_id)
    command = key == FM_ACTION_NONE
    if (not record and action_id is not None
            and _number(action_id) in resolver.action_choice_owners and not command):
        # Only the accepted action and its actually presented keys establish
        # this computed row's choice. No state read substitutes for a commit.
        owner = resolver.action_choice_owners[_number(action_id)]
        count = listed(owner) if listed is not None else None
        presented = (seen.picker_node == node_id
                     and seen.options_kind in (OPTIONS_LIST, OPTIONS_LIVE)
                     and seen.options_listed == seen.option_count)
        place = (next((at for at in range(seen.options_listed)
                       if seen.option_keys[at] == key), -1) if presented else -1)
        reported = place >= 0 and (count is None or place < count)
        return Applied(APPLY_OPTION if reported else APPLY_UNREPORTED,
                       owner, stock_node, key, place, action_id)
    if not record:
        # Stock's menu, whose commit tools observe otherwise, is not what
        # applied it: its choice table's node names the setting.
        kind = APPLY_STOCK_OPTION if stock_node and not command else APPLY_UNREPORTED
        return Applied(kind, 0, stock_node, key, None, action_id)
    if command:
        return Applied(APPLY_COMMAND, record, stock_node, key, None, action_id)
    count = listed(record) if listed is not None else None
    if count == 0:
        # A hand-written check box lists no choices in its record: its own
        # activation, which tools observe, is what changed it.
        return Applied(APPLY_UNREPORTED, record, stock_node, key, None, action_id)
    place = _applied_place(seen, resolver, node_id, key)
    if place is None:
        # Only camera code lists the action's options: the tool asks the
        # row query for them where it stops.
        return Applied(APPLY_OPTION, record, stock_node, key, None, action_id)
    reported = place >= 0 and (count is None or place < count)
    return Applied(APPLY_OPTION if reported else APPLY_UNREPORTED, record, stock_node, key,
                   place, action_id)
