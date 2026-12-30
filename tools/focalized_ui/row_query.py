"""Read rows prepared by the GL session task through its explicit tool mailbox."""
import ctypes
import struct

from fujimod.emulator.waits import wait_until
from tools.focalized_ui.model import Row


class RowQuery(ctypes.Structure):
    _fields_ = [('request_id', ctypes.c_uint32), ('completed_id', ctypes.c_uint32),
                ('requested_row', ctypes.c_uint32), ('found', ctypes.c_uint32),
                ('row', Row)]


def app_row(board, symbols, index, *, option=False):
    """Publish one row request and post its owner's UI-task step."""
    if type(index) is not int or not 0 <= index < 65536:
        raise ValueError('GL row index is outside the tool protocol')
    address = symbols['Focalized_menuRowQuery']
    read = lambda: RowQuery.from_buffer_copy(
        board.read_memory(address, ctypes.sizeof(RowQuery), 0))
    before = read()
    if before.request_id != before.completed_id:
        raise RuntimeError('A GL row query is already outstanding')
    request = (before.request_id + 1) & 0xffffffff
    board.write_memory(address + RowQuery.requested_row.offset,
                       struct.pack('<I', index | (int(option) << 16)))
    board.write_memory(address + RowQuery.request_id.offset, struct.pack('<I', request))
    from emulator.testbed.guest_calls import guest_call
    started = board.instructions
    guest_call(board, symbols['FM_FocalHost_schedule'])
    try:
        wait_until(board, lambda: int.from_bytes(board.read_memory(
            address + RowQuery.completed_id.offset, 4, 0), 'little') == request,
                   'GL session row query', deadline=board.virtual_ticks + 180_000_000)
    except TimeoutError as error:
        state = read()
        raise TimeoutError(f'{error}; index={index}, option={option}, '
                           f'request={request}, pending={state.request_id}, '
                           f'completed={state.completed_id}') from error
    result = read()
    board.record('GL session task row query', index=index, option=bool(option),
                 request_id=request, found=bool(result.found), instructions=board.instructions-started)
    return result.row if result.found else None
