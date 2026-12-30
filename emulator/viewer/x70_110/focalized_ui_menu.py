"""Read the active GL screen without consulting stock's retained cursor."""
from typing import NamedTuple

from tools.focalized_ui import observation

# Focalized_SessionState (focalized-ui/session.h)
FOCALIZED_SESSION_CLOSED = 0
FOCALIZED_SESSION_OPENING = 1
FOCALIZED_SESSION_OPEN = 2
FOCALIZED_SESSION_HANDING_OFF = 3
FOCALIZED_SESSION_RETURNING = 4
# Focalized UI's Q app pages (focalized-ui/q_assignment.h).
Q_PAGE_ASSIGNMENT = 1
Q_PAGE_CHOICES = 2


class RailTab(NamedTuple):
    """One tab of the rail, as the menu publishes it."""
    node: int
    first_row: int
    row_count: int
    tab_vector: int
    badge_color: int


class FocalizedUIMenu:
    """Read what Focalized UI's menu publishes of itself from guest RAM
    (tools/focalized_ui/observation.py)."""

    SYMBOLS = ('Focalized_sessionPhase', 'Focalized_sessionAppChoice',
               'Focalized_observedMenuTree', 'FM_FocalHostStatus',
               'FM_FocalHost_inputOverflowCount')
    Q_OBSERVATIONS = ('Focalized_observedQPage', 'Focalized_observedQFocus',
                      'Focalized_observedQChoice', 'Focalized_observedQTile',
                      'Focalized_observedQChoiceKeys', 'Focalized_observedQChoiceCount')

    def __init__(self, symbols, action_choice_owners=None):
        missing = set(self.SYMBOLS) - set(symbols)
        if missing:
            raise ValueError('Focalized UI build lacks menu symbols: ' + ', '.join(sorted(missing)))
        self.symbols = {name: int(symbols[name]) for name in self.SYMBOLS}
        self.q_symbols = {name: int(symbols[name]) for name in self.Q_OBSERVATIONS
                          if name in symbols}
        # The camera's tables the reader resolves the menu's ids through.
        self.action_choice_owners = dict(action_choice_owners or {})
        self.image_symbols = symbols
        self._readers = None
        self._described = None

    @staticmethod
    def _word(board, address):
        return int.from_bytes(board.read_memory(address, 4, 0), 'little')


    def q_observed(self):
        """Whether every Q assignment-page observation is in this build."""
        return len(self.q_symbols) == len(self.Q_OBSERVATIONS)

    def q_page(self, board):
        """The Q app's visible page, or None in a build without that observation."""
        if not self.q_observed():
            return None
        return self._word(board, self.q_symbols['Focalized_observedQPage'])

    def q_focus(self, board):
        """The focused tile on Q's assignment page."""
        return self._word(board, self.q_symbols['Focalized_observedQFocus'])

    def q_choice(self, board):
        """The focused row on a Q tile's choice page."""
        return self._word(board, self.q_symbols['Focalized_observedQChoice'])

    def q_tile(self, board):
        """The tile whose choices the Q app is showing."""
        return self._word(board, self.q_symbols['Focalized_observedQTile'])

    def q_choice_count(self, board):
        """Rows on the Q app's choice page."""
        return self._word(board, self.q_symbols['Focalized_observedQChoiceCount'])

    def q_choice_key(self, board, index):
        """One choice page row's native key."""
        return self._word(board, self.q_symbols['Focalized_observedQChoiceKeys'] + 4 * index)

    def q_screen(self, board, *, pointer, grid):
        """Q's assignment or choice page as the Q edit screen.

        The GL Q app keeps stock's Q cursor on the tiles underneath, so the
        native observation never names EDIT/SAVE QUICK MENU while the visible
        page is the assignment screen. Expose the page the app publishes with
        the pointer and rows stock's Q editor would have. `pointer` is the
        stock EDIT/SAVE QUICK MENU node and `grid` the catalog's Q grid."""
        if not self.q_observed() or not self.native_q(board):
            return None
        from fujimod.walkthroughs.menu import menu_model
        page = self.q_page(board)
        if page == Q_PAGE_ASSIGNMENT:
            focus = self.q_focus(board)
            count = grid['rows'] * grid['columns']
            if not 0 <= focus < count:
                raise ValueError('Focalized UI Q assignment focus is outside its grid')
            rows = [dict(index=index, value=index, child_pointer=0,
                         identity=('q-assignment', index))
                    for index in range(count)]
            return menu_model(dict(pointer=pointer, identity=('q-assignment',),
                menu_id=grid['menu_code'], screen_kind='grid', owner='focalized-ui',
                columns=grid['columns'], cursor=focus, focus='rows',
                raw_items=rows, item_statuses=[0] * count, visible_indices=list(range(count)),
                wraps_navigation=False))
        if page != Q_PAGE_CHOICES:
            return None
        tile = self.q_tile(board)
        cursor = self.q_choice(board)
        keys = self.q_choice_keys(board, tile)
        if not keys or not 0 <= cursor < len(keys):
            raise ValueError('Focalized UI Q choice focus is outside its rows')
        rows = [dict(index=index, value=key, child_pointer=0, identity=('q-choice', key))
                for index, key in enumerate(keys)]
        return menu_model(dict(pointer=pointer, identity=('q-choices', tile),
            screen_kind='list', owner='focalized-ui', cursor=cursor, focus='rows',
            raw_items=rows, item_statuses=[0] * len(rows),
            visible_indices=list(range(len(rows))), wraps_navigation=False))

    def q_choice_keys(self, board, tile):
        """A Q tile's choice keys in the choice page's row order."""
        count = self.q_choice_count(board)
        if not 0 < count <= 64 or self.q_tile(board) != tile:
            raise ValueError('Q choice page does not describe its tile')
        return [self.q_choice_key(board, index) for index in range(count)]

    def _phase(self, board):
        """The session phase (FOCALIZED_SESSION_*)."""
        return self._word(board, self.symbols['Focalized_sessionPhase'])

    def _app_choice(self, board):
        """The app the open session shows: 1 the menu, 2 stock's Q drawn by GL."""
        return self._word(board, self.symbols['Focalized_sessionAppChoice'])

    def open(self, board):
        """The GL menu app owns navigation and publishes a menu description."""
        return self._phase(board) == FOCALIZED_SESSION_OPEN and self._app_choice(board) == 1

    def native_q(self, board):
        """GL draws Q while the native controller owns its cursor/transaction."""
        return self._phase(board) == FOCALIZED_SESSION_OPEN and self._app_choice(board) == 2

    def native_q_pending(self, board):
        """Native Q input must reach its GL publication before a capture qualifies."""
        return self.native_q(board) and self.presentation_pending(board)

    def presentation_pending(self, board):
        """The latest Focal layout has yet to reach scanout."""
        from tools.focalized_ui.host_status import host_status_addresses
        addresses = host_status_addresses(self.symbols)
        current, requested, presented = (self._word(board, addresses[name]) for name in
            ('laid_out', 'requested', 'presented'))
        return not current or current != requested or requested != presented

    def laid_out(self, board):
        """The host laid out every change requested so far, so the published
        description is GL's current screen, not one that pending work (a
        resumed session, a page restored under a pop) is about to replace."""
        from tools.focalized_ui.host_status import host_status_addresses
        addresses = host_status_addresses(self.symbols)
        return (self._word(board, addresses['laid_out'])
                == self._word(board, addresses['requested']))

    def input_overflows(self, board):
        """Key events that found the frame step or a draw holding the tree and
        waited for the next step. Stock's UI loop reads keys between the UI
        task's jobs, so this stays zero."""
        return self._word(board, self.symbols['FM_FocalHost_inputOverflowCount'])

    def entering(self, board):
        return self._phase(board) == FOCALIZED_SESSION_OPENING

    def pending(self, board):
        """OPENING and RETURNING: stock is still moving under GL's frame
        (menu-parity.json pending_phases), so no screen has settled."""
        return (self._phase(board)
                in (FOCALIZED_SESSION_OPENING, FOCALIZED_SESSION_RETURNING))

    def closed(self, board):
        return self._phase(board) == FOCALIZED_SESSION_CLOSED

    def stock_shown(self, board):
        """Focalized UI switched a row to the stock screen stock draws for it;
        BACK returns to it."""
        return (self._phase(board)
                in (FOCALIZED_SESSION_HANDING_OFF, FOCALIZED_SESSION_RETURNING))

    def handing_off(self, board):
        """The app yielded this screen to stock: stock draws the row it opened
        until BACK returns to the app."""
        return (self._phase(board)
                == FOCALIZED_SESSION_HANDING_OFF)
    def _reader(self, board):
        """The reader's resolver and toolkit for `board`. The tables they
        cache are the build's, the same for every board of one image."""
        if self._readers is None or self._readers[0] is not board:
            self._readers = (board, observation.Resolver(board, self.image_symbols, self.action_choice_owners),
                             observation.Toolkit(board, self.image_symbols))
            self._described = None
        return self._readers[1], self._readers[2]

    def observed(self, board, *, any_phase=False):
        """The menu's publication (observation.Observation), or None while
        closed or mid-write. With `any_phase`, also what it last published
        while the session hands the screen to stock or takes it back."""
        if not any_phase and not self.open(board):
            return None
        seen = observation.read_observation(board, self.symbols)
        return seen if seen is not None and seen.depth else None

    def describe(self, board):
        """The screen on top (observation.Screen), or None while closed,
        mid-write or between two parts of one screen's publication."""
        seen = self.observed(board)
        if seen is None:
            return None
        resolver, _ = self._reader(board)
        # A publication that has not changed describes the same screen.
        published = bytes(seen)
        if self._described is not None and self._described[0] == published:
            return self._described[1]
        try:
            screen = observation.screen_from_observation(seen, resolver)
        except observation.Unsettled:
            return None
        # One that read a value from a mod's own variable is read again.
        self._described = None if resolver.read_variable else (published, screen)
        return screen

    def picker_row(self, board):
        """The row whose options the open picker lists (observation.RowIdentity:
        its value and the stock table it is a row of), or None while no picker
        is open or the row is not one of stock's."""
        seen = self.observed(board)
        if seen is None or not seen.picker or not seen.depth:
            return None
        resolver, _ = self._reader(board)
        try:
            return resolver.row_identity(seen.stack[seen.depth - 1])
        except observation.UncoveredScreen:
            return None

    def popup_state(self, board):
        """'open' while something is presented over the page, 'leaving'
        while it moves out and the page beneath it already takes the keys,
        'closed' otherwise; None while the menu is closed or mid-write."""
        seen = self.observed(board)
        return None if seen is None else observation.popup_state(seen)

    def popup_open(self, board):
        """Whether something is presented over the page, or None while
        closed or mid-write."""
        state = self.popup_state(board)
        return None if state is None else state != 'closed'

    def popup_leaving(self, board):
        """Whether what is presented is moving out: the page beneath it
        already takes the keys, so no key is sent for it."""
        return self.popup_state(board) == 'leaving'

    def snapshot(self, board, *, any_phase=False):
        """Where focus is, what is listed and where it is laid out
        (tools/focalized_ui/model.py AppSnapshot), or None while closed or
        mid-write."""
        from tools.focalized_ui.model import AppSnapshot

        seen = self.observed(board, any_phase=any_phase)
        if seen is None:
            return None
        _, toolkit = self._reader(board)
        snapshot = AppSnapshot(sequence=seen.sequence)
        fields = observation.snapshot_fields(seen)
        fields.update(observation.layer_geometry(board, self.image_symbols, seen, toolkit))
        for name, value in fields.items():
            setattr(snapshot, name, value)
        for name, value in observation.shown_texts(seen).items():
            getattr(snapshot, name).utf8 = value.encode('utf-8')[:observation.TEXT_BYTES - 1]
        return snapshot

    def push(self, board):
        """The motion the page or the presented options carry
        (tools/focalized_ui/model.py PushObservation) under the sequence of
        the publication it was read with: all zero with no motion recorded,
        None while closed, mid-write or while the toolkit writes the motion."""
        from tools.focalized_ui.model import PushObservation

        seen = self.observed(board, any_phase=True)
        if seen is None:
            return None
        _, toolkit = self._reader(board)
        state = observation.push_state(seen, toolkit)
        if state is None:
            return PushObservation(sequence=seen.sequence)
        if state.sequence & 1:
            return None
        push = PushObservation.from_buffer_copy(bytes(state))
        push.sequence = seen.sequence
        return push

    def modal(self, board):
        """The hosted page's dialog or keyboard as the menu presents it
        (tools/focalized_ui/model.py MenuModal), or None while closed."""
        from tools.focalized_ui.model import MenuModal

        seen = self.observed(board)
        if seen is None:
            return None
        modal = MenuModal(dialog=seen.modal_dialog, focus=seen.modal_focus,
                          keyboard=seen.modal_keyboard, key=seen.modal_key)
        modal.title.utf8 = bytes(seen.modal_title.utf8)
        modal.text.utf8 = bytes(seen.modal_text.utf8)
        return modal

    def _tabs(self, board, select):
        """select(tab nodes) over the open menu's tabs; None while the
        publication is mid-write."""
        tabs = self.rail_tabs(board)
        return None if tabs is None else select([tab.node for tab in tabs])

    def rail_tabs(self, board):
        """Every tab of the rail: the stock node it shows, the part of that
        page it lists, its artwork and its mode box. None while the
        publication is mid-write."""
        seen = self.observed(board)
        if seen is None:
            return None
        resolver, _ = self._reader(board)
        return [RailTab(*tab) for tab in observation.rail_tabs(seen, resolver)]

    def root_tab(self, board, root, key):
        """The tab showing top-level stock menu `root`. A tab is one whole
        top-level menu, so `key`, the row wanted in it, does not choose it."""
        del key
        return self._tabs(board, lambda nodes: next(
            (tab for tab, node in enumerate(nodes) if node == root), None))

    def root_tabs(self, board, root):
        """The rail's tabs showing top-level stock menu `root`."""
        return self._tabs(board, lambda nodes: [
            tab for tab, node in enumerate(nodes) if node == root])
