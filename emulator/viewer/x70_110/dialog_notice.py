"""Observe an owned warning's submitted stock objects and visible LCD ink."""
from io import BytesIO
from math import ceil, floor
import struct

from PIL import Image


def message_pixels(camera, png):
    address = camera.symbols.get('x70_dialog_message_state')
    if not address:
        return None
    read = lambda address, size: bytes(camera.board.read_memory(address, size, 0))
    active, owner, row, text = struct.unpack('<4I', read(address, 16))
    menu = camera.menu()
    if not active or (owner, row) != (menu['pointer'], menu['cursor']):
        return None
    expected = read(text, 28).split(b'\0')[0].decode('ascii')
    image = Image.open(BytesIO(png)).convert('RGB')
    if image.size != (720, 480):
        raise RuntimeError('Warning exceeds the checked LCD geometry')
    visible = dict(text=False, icon=False)
    # ov48b_state.h: actual current-pass objects, not the resource cache.
    for bank in range(20):
        node = camera.word(camera.symbols['ov48b_object_lists'] + bank * 8)
        seen = set()
        while node:
            if node in seen or len(seen) == 128:
                raise RuntimeError('Invalid native warning object list')
            seen.add(node)
            raw = read(node, 64)
            node, handle, resource, string, _, kind = struct.unpack_from('<6I', raw)
            if not handle:
                continue
            role = 'icon' if resource == 0xff00001e else None
            if kind == 1 and string:
                units = struct.unpack('<28H', read(string, 56))
                value = ''.join(chr(code - 0xe100 if 0xe120 <= code <= 0xe17e else code)
                                for code in units[:units.index(0) if 0 in units else 28])
                if value.rstrip() == expected:
                    role = 'text'
            if role is None:
                continue
            width, height = struct.unpack_from('<2H', raw, 42)
            x, y = struct.unpack_from('<2h', raw, 48)
            box = (max(0, floor(x * 9 / 8)), max(0, y),
                   min(720, ceil((x + width) * 9 / 8)), min(480, y + height))
            if box[2] <= box[0] or box[3] <= box[1]:
                continue
            extrema = image.crop(box).convert('L').getextrema()
            visible[role] |= extrema[1] - extrema[0] >= 80
    return dict(kind='warning-message', text=expected, visible=visible,
                passed=all(visible.values()))
