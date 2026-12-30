"""Focalized UI's menu publication on X-Processor Pro bodies.

The XPP root publishes the same menu description as the other bodies
(`Focalized_observedMenuTree`, decomp/mods/focalized-ui/menu_observation.c), so the shared
reader reads it. The root keeps no session phase word; its open, pending, hidden and Q flags
(decomp/mods/focalized-ui/xpp/root.c) give the phase and the app it shows."""
from emulator.viewer.x70_110.focalized_ui_menu import (
    FOCALIZED_SESSION_CLOSED, FOCALIZED_SESSION_HANDING_OFF, FOCALIZED_SESSION_OPEN,
    FOCALIZED_SESSION_OPENING, FocalizedUIMenu)

APP_MENU, APP_STOCK_Q = 1, 2


class XppFocalizedUIMenu(FocalizedUIMenu):
    SYMBOLS = ('Focalized_observedMenuTree', 'FM_FocalHostStatus', 'FM_FocalHost_inputOverflowCount',
               'xpp_focal_open', 'xpp_focal_pending', 'xpp_focal_hidden',
               'xpp_focal_q_mode', 'xpp_focal_qedit_mode')

    @classmethod
    def from_symbols(cls, symbols, action_choice_owners=None):
        """The reader for a build that links the XPP root, else None."""
        return cls(symbols, action_choice_owners) if 'xpp_focal_open' in symbols else None

    def _flag(self, board, name):
        return self._word(board, self.symbols[name]) != 0

    def _phase(self, board):
        """MENU passed to stock is OPENING until the page opens; a page hidden for a
        stock screen is HANDING_OFF."""
        if not self._flag(board, 'xpp_focal_open'):
            return (FOCALIZED_SESSION_OPENING if self._flag(board, 'xpp_focal_pending')
                    else FOCALIZED_SESSION_CLOSED)
        return FOCALIZED_SESSION_HANDING_OFF if self._flag(board, 'xpp_focal_hidden') else FOCALIZED_SESSION_OPEN

    def _app_choice(self, board):
        """The page draws stock's Q menu or its editor while one of them is up."""
        if self._flag(board, 'xpp_focal_q_mode') or self._flag(board, 'xpp_focal_qedit_mode'):
            return APP_STOCK_Q
        return APP_MENU
