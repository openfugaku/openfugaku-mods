"""Checked overlay event-table slot selection for the drive-mode drawing hook.

The X70 overlay event table stores a draw handler in every entry's second
pointer. Event numbers are not stable between firmware builds: the same
`ov48b_draw_descriptor_selection` handler moves from event 0xef to 0xed while
the table stride and handler offset stay put. The handler, not the event
number, names the slot, so the target slot is the one entry that stores the
located address of the handler the X70 word or the hook's expected symbol names.
"""

from tools.bringup.locators import symbol_resolution

TABLE = 'overlay_event_table'
STRIDE = 28
HANDLER_OFFSET = 8
EVENT_LIMIT = 0x200


def _handler_names():
    """One canonical X70 name for each function entry address."""
    names = {}
    for name, address in symbol_resolution.reference_symbols().items():
        if name.startswith('FUN_'):
            continue
        names.setdefault(address, []).append(name)
    return names


def site_policy(target, rows):
    names = None

    def verify(hook, row, source_read, target_read, source_address):
        nonlocal names
        site = hook.get('site')
        expected_symbol = hook.get('expected_symbol')
        if hook.get('kind') != 3 or hook.get('target_site') or (expected_symbol and expected_symbol[1]):
            return None
        if not site or site[0] != TABLE or site[1] % STRIDE != HANDLER_OFFSET:
            return None
        table = rows.get(TABLE)
        if not table or table['kind'] != 'data':
            raise ValueError('Drive event slot requires a located overlay event table')
        source_word = int.from_bytes(source_read(source_address, 4), 'little')
        if expected_symbol:
            owners = [expected_symbol[0]]
        else:
            if names is None:
                names = _handler_names()
            owners = names.get(source_word, [])
        if len(owners) != 1:
            raise ValueError('Drive event slot stock word names no unique stock handler')
        handler = rows.get(owners[0])
        if not handler or handler['kind'] != 'function':
            raise ValueError('Drive event slot handler is unresolved on the target')
        wanted = int(handler['other_address'], 0)
        base = int(table['other_address'], 0)
        found = []
        for event in range(1, EVENT_LIMIT):
            at = base + (event - 1) * STRIDE + HANDLER_OFFSET
            try:
                word = int.from_bytes(target_read(at, 4), 'little')
            except (ValueError, KeyError):
                break
            if word == wanted:
                found.append((event, at))
        if len(found) != 1:
            raise ValueError(f'Drive event slot: {len(found)} entries store the located handler')
        event, address = found[0]
        stock_word = int.from_bytes(target_read(address, 4), 'little')
        return dict(name=hook['name'], symbol=TABLE, kind=3, offset=address - base,
                    x70_address=source_address, address=address,
                    other_unit=table.get('other_unit', 'main'),
                    x70_word=source_word, stock_word=stock_word, expected_word=stock_word,
                    normalized=None,
                    semantic_site=dict(event_handler_slot=dict(
                        handler=owners[0], source_event=(site[1] - HANDLER_OFFSET) // STRIDE + 1,
                        event=event)))

    return verify
