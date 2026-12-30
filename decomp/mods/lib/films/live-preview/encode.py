"""Map the shared film-stage word encoding to XPP live-color fields.

No firmware or body addresses enter this codec. Only the register fields it
owns are replaced; the native publisher preserves all other bits. A single
input tone curve populates all three native channel slots.
"""


def color_words(encoded):
    """Return {native register offset: (value, mask)}; refuse unknown fields."""
    result = {}
    for offset, value in encoded.items():
        if type(offset) is not int or offset & 3 or type(value) is not int or not 0 <= value <= 0xffffffff:
            raise ValueError('Invalid encoded color word')
        if offset == 0x200:
            destinations, mask = [0x100], 0x7fff7fff
        elif offset == 0x204:
            destinations, mask = [0x104], 0x7fff
        elif 0x304 <= offset <= 0x32c:
            destinations, mask = [offset-0x100], 0x3fff3fff
        elif 0x400 <= offset <= 0x414:
            destinations = [offset-0x100]
            mask = 0x1fff if offset & 4 else 0x1fff1fff
        elif offset == 0x500:
            destinations, mask = [0xa58], 0x77777777
        elif offset == 0x504:
            destinations, mask = [0xa5c], 7
        elif 0x508 <= offset <= 0x53c:
            destinations = [slot+offset-0x508 for slot in (0x400, 0x43c, 0x478)]
            mask = 0x3fff3fff
        elif offset in (0x604, 0x608):
            destinations, mask = [offset-0x100], 0x1fff1fff
        elif offset == 0x640:
            destinations, mask = [0x540], 0xffffffff
        elif 0x644 <= offset <= 0x654:
            destinations, mask = [offset-0x100], 0x03ff07ff
        else:
            raise ValueError(f'Unsupported encoded color field {offset:#x}')
        for destination in destinations:
            if destination in result:
                raise ValueError('Encoded color fields overlap')
            result[destination] = (value & mask, mask)
    return result
