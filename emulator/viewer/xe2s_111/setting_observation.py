"""Read-only X-E2S 1.11 interval settings across recording transitions.

ui_profile_setting_read (0x008a402c) selects image zero at 0x00cbd040
(stride 0x1684). Its cases at 0x008a8470..0x008a8558 read the six interval
fields directly, masking hours to 5 bits and minutes and seconds to 6; the
case at 0x008aa014 extracts header bit 4 for interval status. These reads keep
working when interval standby retires the key-scanner callback.
"""

PROFILE_BASE = 0xcbd040

PROFILE_FIELDS = {
    0x178: (0x132, 1, 0, 0x1f),     # UI_SETP_INTERVAL_HOUR
    0x179: (0x130, 1, 0, 0x3f),     # UI_SETP_INTERVAL_MINUTE
    0x17a: (0x131, 1, 0, 0x3f),     # UI_SETP_INTERVAL_SECOND
    0x17b: (0x12c, 2, 0, 0xffff),   # UI_SETP_INTERVAL_TIMES
    0x17c: (0x1660, 1, 0, 0xff),    # UI_SETP_INTERVAL_START_HOUR
    0x17d: (0x165f, 1, 0, 0xff),    # UI_SETP_INTERVAL_START_MINUTE
    0x180: (0xb, 1, 4, 1),          # UI_SETP_INTERVAL_STATUS
}


def current_value(board, setting_id):
    offset, size, shift, mask = PROFILE_FIELDS[setting_id]
    return (int.from_bytes(board.read_memory(PROFILE_BASE + offset, size, 0), 'little') >> shift) & mask
