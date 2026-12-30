"""The X-T3 Focalized UI menu's published state as app snapshots.

`Focalized_xt3MenuState` (decomp/mods/focalized-ui/xt3_menu_screen.c) is where the menu is and the text
of what it shows. The reader fills the toolkit's AppSnapshot (tools/focalized_ui/model.py) with what the
X-T3 page publishes; fields it does not publish (geometry) stay zero. The layout mirrors the C struct;
its text sizes are the C enums XT3_MENU_LABEL, XT3_MENU_WINDOW and FOCALIZED_XT3_TABS.

In the X100VI look (MENU STYLE, xt3_menu_tree.c) the shared menu stack draws the menu instead and publishes it as on
every other body (`Focalized_observedMenuTree`); the snapshot then holds that screen's fields and texts, and no
geometry."""
import ctypes

from emulator.viewer.xt3_511 import static_symbols
from tools.focalized_ui import observation
from tools.focalized_ui.model import AppSnapshot

LABEL, WINDOW, TABS = 48, 9, 8
DISABLED_WORDS = 3  # (FOCALIZED_XPP_MAX_CHOICES 96 + 31) / 32

# Page kinds, innermost first.
PAGE_BUSY, PAGE_EDITOR, PAGE_KEYBOARD, PAGE_PICKER, PAGE_ROWS, PAGE_QUICK = (
    'busy', 'editor', 'keyboard', 'picker', 'rows', 'quick')

# xt3_root.c XT3_PAGE_*: which page is open.
OPEN_NONE, OPEN_MENU, OPEN_QUICK = 0, 1, 2
QUICK_TILES = 16  # FOCALIZED_XT3_QUICK_TILES

_Label = ctypes.c_char * LABEL
ROW_DIMMED_KEY = ('xt3_menu_screen.c', 'xt3_row_dimmed')
ROW_DIMMED = {ROW_DIMMED_KEY}
# xt3_root.c: nonzero while the open menu page is the X100VI look's tree.
TREE_KEY = ('xt3_root.c', 'xt3_tree')


class MenuState(ctypes.Structure):
    """struct Focalized_Xt3MenuState."""
    _fields_ = [(name, ctypes.c_uint32) for name in
                ('tab row top rail depth rows page pages tabs window_count picker choices choice picker_top '
                 'property choice_key value apply_count apply_refused virt').split()] + [
        ('title', _Label), ('tab_titles', _Label * TABS), ('labels', _Label * WINDOW),
        ('values', _Label * WINDOW), ('opens', ctypes.c_uint8 * WINDOW),
        ('picker_labels', _Label * WINDOW),
        ('busy', ctypes.c_uint32), ('busy_frames', ctypes.c_uint32), ('busy_text', _Label * 2),
        ('editor', ctypes.c_uint32), ('editor_field', ctypes.c_uint32),
        ('open_page', ctypes.c_uint32), ('picker_current', ctypes.c_uint32),
        ('disabled', ctypes.c_uint32 * DISABLED_WORDS)]


class QuickState(ctypes.Structure):
    """struct Focalized_Xt3QuickState (xt3_quick_screen.c)."""
    _fields_ = [(name, ctypes.c_uint32) for name in
                'focus tiles enumerated_mask property value apply_count apply_refused'.split()] + [
        ('title', _Label), ('titles', _Label * QUICK_TILES), ('values', _Label * QUICK_TILES),
        ('current', ctypes.c_int32)]


class ToneCurveState(ctypes.Structure):
    """struct Focalized_Xt3ToneCurveState (xt3_tone_curve.h): Focal's own HIGHLIGHT/SHADOW TONE editor."""
    _fields_ = [('open', ctypes.c_uint32), ('selected', ctypes.c_uint32), ('value', ctypes.c_int32 * 2),
                ('saved', ctypes.c_int32 * 2), ('apply_count', ctypes.c_uint32)]


class Xt3FocalizedUIMenu:
    def __init__(self, symbols, display, elf_path):
        if 'Focalized_xt3MenuState' not in symbols:
            raise ValueError('Focalized UI build lacks the X-T3 menu state symbol')
        self.address = int(symbols['Focalized_xt3MenuState'])
        self.quick_address = int(symbols['Focalized_xt3QuickState'])
        # lib/text-entry's session: its first byte (`opened`) is set while Focal's keyboard is up.
        self.keyboard_address = int(symbols['FM_TextEntry_state'])
        # xt3_tone_curve.c's editor: its first word (`open`) is set while TONE CURVE's editor is up.
        self.tone_curve_address = int(symbols['Focalized_xt3ToneCurveState'])
        self.display = display
        # xt3_row_dimmed[XT3_MENU_WINDOW]: refresh() sets entry i for the row listed at `top + i`.
        found = static_symbols.local_symbols(elf_path, ROW_DIMMED | {TREE_KEY})
        address, size = found[ROW_DIMMED_KEY]
        if size != WINDOW:
            raise ValueError(f'xt3_row_dimmed is {size} bytes, the menu window is {WINDOW} rows')
        self.row_dimmed = address
        self.tree_address = found[TREE_KEY][0]
        self.symbols = symbols

    def state(self, board):
        return MenuState.from_buffer_copy(bytes(board.read_memory(self.address, ctypes.sizeof(MenuState))))

    def quick_state(self, board):
        return QuickState.from_buffer_copy(bytes(board.read_memory(self.quick_address, ctypes.sizeof(QuickState))))

    def tone_curve_state(self, board):
        return ToneCurveState.from_buffer_copy(
            bytes(board.read_memory(self.tone_curve_address, ctypes.sizeof(ToneCurveState))))

    def open(self, board):
        return self.display.owns_display(board)

    def tree_open(self, board):
        """The X100VI look's menu is the open page: the menu stack draws it and `state` is not written."""
        return (self.open(board) and self.state(board).open_page == OPEN_MENU
                and int.from_bytes(bytes(board.read_memory(self.tree_address, 4)), 'little') != 0)

    def observed(self, board):
        """What the X100VI look's menu publishes (observation.Observation), or None while it is closed or mid-write."""
        if not self.tree_open(board):
            return None
        seen = observation.read_observation(board, self.symbols)
        return seen if seen is not None and seen.depth else None

    def keyboard_open(self, board):
        return bool(bytes(board.read_memory(self.keyboard_address, 1))[0])

    def tone_curve_open(self, board):
        return bool(int.from_bytes(bytes(board.read_memory(self.tone_curve_address, 4)), 'little'))

    def page_kind(self, board):
        state = self.state(board)
        if state.open_page == OPEN_QUICK:
            return PAGE_QUICK
        if self.keyboard_open(board):
            return PAGE_KEYBOARD
        if state.busy:
            return PAGE_BUSY
        if state.editor or self.tone_curve_open(board):
            return PAGE_EDITOR
        return PAGE_PICKER if state.picker else PAGE_ROWS

    def disabled_choices(self, board):
        """Indexes of the open picker's choices Focal lists as not allowed (empty while no picker is open)."""
        state = self.state(board)
        if not state.picker:
            return set()
        return {i for i in range(state.choices) if state.disabled[i // 32] >> (i % 32) & 1}

    def snapshot(self, board):
        """Where focus is and what is listed (AppSnapshot), or None while the page is closed."""
        if not self.display.owns_display(board):
            return None
        if self.tree_open(board):
            return self._tree_snapshot(board)
        state = self.state(board)
        snapshot = AppSnapshot(sequence=self.display.status(board).requested)
        snapshot.tab, snapshot.tab_count, snapshot.depth = state.tab, state.tabs, state.depth
        snapshot.focus = snapshot.focused = snapshot.focused_item = state.row
        snapshot.item_count, snapshot.first_visible = state.rows, state.top
        snapshot.visible_count = state.window_count
        snapshot.rail_focused = int(bool(state.rail))
        snapshot.popup_open = int(bool(state.picker))
        snapshot.editor_open = int(bool(state.editor) or self.tone_curve_open(board))
        snapshot.popup_count, snapshot.popup_focused = state.choices, state.choice
        snapshot.popup_current = state.picker_current if state.picker else -1
        text = lambda value: bytes(value).split(b'\0')[0]
        snapshot.title.utf8 = text(state.title)
        at = state.row - state.top
        # Whether Focal draws the focused row dimmed: not an AppSnapshot field, `xt3_row_dimmed` (file-local to
        # xt3_menu_screen.c, indexed by window row as `labels` is) holds it.
        snapshot.focused_dimmed = 0
        if 0 <= at < state.window_count:
            snapshot.focused_label.utf8 = text(state.labels[at])
            snapshot.focused_value.utf8 = text(state.values[at])
            snapshot.focused_dimmed = bytes(board.read_memory(self.row_dimmed, WINDOW))[at]
        at = state.choice - state.picker_top
        if state.picker and 0 <= at < WINDOW:
            snapshot.popup_focused_label.utf8 = text(state.picker_labels[at])
        return snapshot

    def _tree_snapshot(self, board):
        """The X100VI look's screen, or None mid-write."""
        seen = self.observed(board)
        if seen is None:
            return None
        snapshot = AppSnapshot(sequence=seen.sequence)
        for name, value in observation.snapshot_fields(seen).items():
            setattr(snapshot, name, value)
        for name, value in observation.shown_texts(seen).items():
            getattr(snapshot, name).utf8 = value.encode('utf-8')[:observation.TEXT_BYTES - 1]
        return snapshot

    def labels(self, board):
        """The window's row labels and values, in order."""
        state = self.state(board)
        return [(bytes(state.labels[i]).split(b'\0')[0].decode(), bytes(state.values[i]).split(b'\0')[0].decode())
                for i in range(state.window_count)]
