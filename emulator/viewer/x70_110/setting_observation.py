"""Read-only X70 1.10 settings needed across recording transitions.

ui_setting_get_current_profile_value(id, 0) selects image zero at 0xc9bef0.
The getter cases at 0x8a9394..0x8a945c read the six interval fields directly;
0x8aa950 extracts header bit 4 for interval status. These observations keep
working when interval standby retires the key-scanner callback.
"""

PROFILE_FIELDS = {
    0x17a: (0x176, 1, 0, 0xff),
    0x17b: (0x177, 1, 0, 0xff),
    0x17c: (0x178, 1, 0, 0xff),
    0x17d: (0x18, 2, 0, 0xffff),
    0x17e: (0x16d6, 1, 0, 0xff),
    0x17f: (0x16d7, 1, 0, 0xff),
    0x182: (0xb, 1, 4, 1),
}


def profile_value(board, setting_id):
    offset, size, shift, mask = PROFILE_FIELDS[setting_id]
    return (int.from_bytes(board.read_memory(0xc9bef0 + offset, size, 0), 'little') >> shift) & mask


# ui_setting_current_value at 0x108ef10/0x108f7dc reads these input words and
# map column 3 to row index through ui_setting_lookup_code (0x8b68bc).
# Read the live pointer table: installed film catalogs replace its 0x19a row.
INPUT_FIELDS = {0x173: 0x34, 0x19a: 0x8c}
OBSERVED_SETTINGS = PROFILE_FIELDS.keys() | INPUT_FIELDS.keys()


def current_value(board, setting_id):
    if setting_id in PROFILE_FIELDS:
        return profile_value(board, setting_id)
    offset = INPUT_FIELDS[setting_id]
    value = int.from_bytes(board.read_memory(0xca6cf0 + offset, 4, 0), 'little')
    table = int.from_bytes(board.read_memory(0xb55580 + setting_id * 4, 4, 0), 'little')
    if table:
        for index in range(1024):
            row = board.read_memory(table + index * 16, 12, 0)
            columns = tuple(int.from_bytes(row[at:at+4], 'little') for at in (0, 4, 8))
            if columns == (0xffff,) * 3:
                break
            if columns[2] == value:
                return index
        else:
            raise ValueError(f'Unterminated setting code table for {setting_id:#x}')
    raise ValueError(f'No current setting code for {setting_id:#x} input {value:#x}')
