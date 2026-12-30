"""Read-only stock UI gates for the X70 1.10 walkthrough driver.

These are host navigation observations, never peripheral behavior. Stock
ui_record_parameter_has_pending_change(0x56), 0x9050d0, is also checked by
the REC MENU handler through 0x10417fc. A finished LCD draw does not imply
that the asynchronous recording-parameter operation has completed.
"""
import struct

OV48B_OBJECT_LISTS = 0x184bcf8


def record_parameters_pending(board):
    frame = 0xcb05d8
    category1, category2 = struct.unpack('<2Q', board.read_memory(frame + 0xc4e8, 16, 0))
    word = lambda offset: int.from_bytes(board.read_memory(frame + offset, 4, 0), 'little')
    if category1 & (1 << 9) or word(0xd248):
        return True
    exceptions = (1 << 14) | (1 << 3)
    if category2 & ~exceptions:
        return True
    return word(0xe2a8) != 1 and bool(category2 & exceptions)


def packet_consumed(probe):
    """Page sequences survive the unsequenced resource-completion packet.

    0x19f5f14 posts 0x8000 through 0x10e0044 with operation 0; matching
    playback_update_sequence (0x10dfe44) returns zero for that operation.
    It does not replace the last primary-page sender/consumer sequence.
    """
    return (probe['copied_command'] == probe['sender_command']
            and probe['sender_token'] != 0
            and probe['sender_token'] == probe['consumer_token']
            and (probe['packet_token'] == probe['sender_token']
                 or (probe['copied_command'] == 0x8000 and probe['packet_token'] == 0)))
