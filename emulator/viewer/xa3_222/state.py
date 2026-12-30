"""X-A3 2.22 paused state evidence."""
from __future__ import annotations


class Reader:
    def __init__(self, board):
        self.board = board
        self.reads = []

    def read(self, address, size):
        data = bytes(self.board.read_memory(address, size))
        self.reads.append((address, size))
        return data

    def record(self, label, address, count):
        data = self.read(address, count)
        return {'address': address, 'bytes': count, 'data': data.hex()}


def ui_state(board_or_reader):
    board = getattr(board_or_reader, 'board', board_or_reader)
    ui_mode = int.from_bytes(board.read_memory(0xc12001a1, 1), 'little')
    sys_mode = int.from_bytes(board.read_memory(0xc132d628, 4), 'little')
    return {
        'mode': ui_mode,
        'system_mode': sys_mode,
        'rec_ready': ui_mode == 3 and sys_mode == 1,
        'busy': False,
        'pending': 0,
        'previous_mode': 0,
    }


def collect(board):
    reader = Reader(board)
    return {
        'schema': 'xa3-222-ui-state-v1',
        'instructions': board.instructions,
        'virtual_ticks': board.virtual_ticks,
        'failure': board.failure,
        'ui': ui_state(board),
        'devices': [board.scanout_state()],
        'memory_reads': reader.reads,
        'limits': ['X-A3 2.22 paused state evidence.'],
    }
