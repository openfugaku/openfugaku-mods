"""X-A3 2.22 compact scanout diagnostics."""
from __future__ import annotations
from .state import ui_state


def compact_board_state(board):
    return {
        'instructions': board.instructions,
        'virtual_ticks': board.virtual_ticks,
        'entry': 'rom',
        'failure': board.failure,
        'quiescent': True,
        'ui': ui_state(board),
        'rec_initialization_idle': None,
        'devices': [board.scanout_state()],
        'events': [],
    }
