"""X70 lib/menu row captions and native checkbox artwork semantics."""


def native_menu_row(camera, menu, index):
    from emulator.testbed.guest_calls import guest_call
    def call(name, *args):
        return guest_call(camera.board, camera.symbols[name], *args)
    result = dict(menu['raw_items'][index])
    item = call('x70_menu_row_item', menu['pointer'], result['index'])
    if not item:
        raise ValueError('Native row has no observable lib/menu item')
    resource = call('x70_menu_item_label_resource', item)
    pointer = call('x70_resource_caption', resource, 1)
    if not pointer:
        raise ValueError('Native menu row has no label')
    text = bytearray()
    for offset in range(0, 1024, 64):
        block = bytes(camera.board.read_memory(pointer + offset, 64, 0))
        text.extend(block.split(b'\0', 1)[0])
        if b'\0' in block:
            break
    else:
        raise ValueError('Native menu row label is unterminated')
    bitmap = call('x70_menu_item_bitmap', item)
    result.update(label=text.decode('utf-8'),
        checked=bitmap == 0xff0003c5 if bitmap in (0xff0003c5, 0xff000665) else None)
    return result


def computed_menu_label(camera, item):
    """A lib/menu row's label: its compiled text, or for computed content (a
    tree ROWS record, whose compiled label is a placeholder) the text the
    projection's label provider gives when stock draws the row. Executes
    guest code, so it belongs outside passive predicates."""
    label = item['label_text']
    if label.strip():
        return label
    provider = camera.symbols.get('FM_Projection_labelText')
    shown = camera.symbols.get('x70_menu_item_shown')
    if provider is None or shown is None:
        return label
    from emulator.testbed.guest_calls import guest_call
    from tools.walkthroughs.menu_labels import NODE_TEXT

    # A computed row past its content (an unused HIDE FILMS row) is not
    # shown and has no text.
    if not guest_call(camera.board, shown, item['address']):
        return label
    address = guest_call(camera.board, provider, item['address'])
    return bytes(camera.board.read_memory(address, NODE_TEXT, 0)).split(b'\0', 1)[0].decode()
