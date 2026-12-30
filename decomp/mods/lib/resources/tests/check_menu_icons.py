"""Record every linked declaration once using its target-compiler layout."""
import struct


def record_declarations(harness, symbols, call):
    layout = struct.unpack('<8I', harness.read(symbols['menu_icon_item_layout'], 32))
    width, row_fn, row_storage, choice_fn, choice_storage, _, used_offset, error_offset = layout
    names = {address: name for name, address in symbols.items()
             if not name.startswith('__')}

    def word(address):
        return struct.unpack('<I', harness.read(address, 4))[0]

    results = []
    for item in range(symbols['__x70_menu_items_start'], symbols['__x70_menu_items_end'], width):
        name = names.get(item, hex(item))
        for kind, fn, storage_offset in (('row', row_fn, row_storage), ('choice', choice_fn, choice_storage)):
            if not word(item + fn):
                continue
            storage = word(item + storage_offset)
            if not storage:
                raise AssertionError(f'{name}: {kind} icon callback has no storage')
            count, rectangles, icons, data, fixed = struct.unpack('<5I', harness.read(storage, 20))
            expected = 1 if kind == 'row' else call('x70_menu_choice_capacity', item)
            if count != expected or not rectangles or not icons or not data:
                raise AssertionError(f'{name}: invalid {kind} icon storage')
            for index in range(count):
                rid = call('x70_menu_item_bitmap', item) if kind == 'row' else call('x70_menu_choice_bitmap', item, index)
                if not rid:
                    raise AssertionError(f'{name}: {kind} icon {index} has no bitmap')
                call('x70_bitmap_prepare', rid)
                used, error = word(rid + used_offset), word(rid + error_offset)
                if error or not used or used > rectangles:
                    raise AssertionError(f'{name}: {kind} icon {index} recorded {used}/{rectangles} rectangles, error={error}')
                results.append(dict(item=name, kind=kind, index=index, rectangles=used, capacity=rectangles, fixed=bool(fixed)))
    return results
