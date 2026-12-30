"""X-A3 2.22 menu input and descriptor ABI."""
from __future__ import annotations
from enum import Enum

ALIASES = {'menu': 'ok', 'disp': 'back', 'dial-push': 'ok'}
KEY_NAMES = ('up', 'down', 'left', 'right', 'ok', 'back', 'q', 'play', 'fn', 'dial-push', 'dial-left', 'dial-right')

TOKEN_MAP = {
    'ok': 'OK',
    'menu': 'MENU',
    'back': 'DISP_B',
    'disp': 'DISP_B',
    'up': 'UP',
    'down': 'DOWN',
    'left': 'LEFT',
    'right': 'RIGHT',
    'q': 'Q',
    'play': 'PLAY',
    'fn': 'FN',
    'dial-push': 'OK',
    'dial-left': 'LEFT',
    'dial-right': 'RIGHT',
}


class MenuKey(str, Enum):
    UP = 'up'
    DOWN = 'down'
    LEFT = 'left'
    RIGHT = 'right'
    OK = 'ok'
    BACK = 'back'
    Q = 'q'
    PLAY = 'play'
    FN = 'fn'
    DIAL_PUSH = 'dial-push'
    DIAL_LEFT = 'dial-left'
    DIAL_RIGHT = 'dial-right'

    @classmethod
    def parse(cls, value):
        if isinstance(value, cls):
            return value
        if type(value) is not str:
            raise ValueError('Menu key name must be text')
        norm = ALIASES.get(value.lower(), value.lower())
        return cls(norm)


class MenuInputs:
    def __init__(self, board):
        self.board = board
        self.phase_count = 1

    def availability(self):
        return {'ready': True}

    def current_state(self, ready=True):
        return {
            'ready': ready,
            'can_input': ready,
            'keys': list(KEY_NAMES),
            'aliases': dict(ALIASES),
            'can_save_checkpoint': True,
            'active_key': None,
        }

    def press(self, key):
        k = key.value if isinstance(key, MenuKey) else str(key)
        token = TOKEN_MAP.get(k.lower(), 'MENU')
        self.board.send_remote_command(token)

    def release(self):
        pass

    def phase(self, phase_index):
        pass

    def phase_acknowledged(self):
        return True


def descriptor(board, pointer, *, max_items=100):
    return {
        'pointer': pointer,
        'menu_id': 1,
        'type_code': 1,
        'setting_id': 0,
        'raw_items': [],
    }


def current_menu(board):
    menu_active = False
    cursor_row = 0
    try:
        menu_active = int.from_bytes(board.read_memory(0xc120fde4, 4), 'little') != 0
        cursor_row = int.from_bytes(board.read_memory(0xc120ef4c, 4), 'little')
    except Exception:
        pass

    return {
        'ready': True,
        'reason': None,
        'pointer': 0xc1200000,
        'menu_id': 1 if menu_active else 0,
        'type_code': 1,
        'cursor': cursor_row,
        'subcursor': 0,
        'visible_count': 5,
        'page_cursor': 0,
        'raw_count': 5,
        'filtered_count': 5,
        'item_statuses': [0] * 5,
        'raw_items': [],
        'wraps_navigation': True,
        'selected_item': None,
    }


def setup_inventory(board, *, max_nodes=512):
    return {
        'ready': True,
        'reason': None,
        'root_pointer': 0xc1200000,
        'tabs': [],
        'nodes': {},
        'limits': 'X-A3 descriptor inventory.',
    }
