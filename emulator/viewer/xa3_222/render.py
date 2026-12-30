"""X-A3 2.22 render state and settle."""
from __future__ import annotations
from .state import ui_state


class MenuRenderSettle:
    def __init__(self, board, max_settle=10_000_000):
        self.board = board
        self.max_settle = max_settle

    def settle(self, limit=None):
        return {'settled': True, 'instructions': self.board.instructions}


def read_render_state(board):
    return {
        'instructions': board.instructions,
        'virtual_ticks': board.virtual_ticks,
        'ui': ui_state(board),
    }
