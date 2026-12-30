"""Observe a menu row through the current owner's native presentation API.

These queries can execute guest code and belong outside passive predicates.
"""


def menu_row(camera, index):
    menu = camera.menu()
    if type(index) is not int or not 0 <= index < len(menu['raw_items']):
        raise ValueError('Menu row index is outside the current screen')
    result = dict(menu['raw_items'][index])
    if menu['owner'] == 'focalized-ui':
        from tools.focalized_ui.row_query import app_row
        from tools.focalized_ui.model import ROW_KIND_CHECKBOX_OFF, ROW_KIND_CHECKBOX_ON
        # The menu answers for the rows it lists; a hidden row has no place
        # among them.
        listed = result.get('listed_index', index)
        row = None if listed is None else app_row(camera.board, camera.symbols, listed,
            option=menu['screen_kind'] in ('popup', 'window', 'checklist', 'live_picker'))
        if row is None:
            raise RuntimeError('The menu owner did not publish the requested row')
        result.update(label=bytes(row.label.utf8).split(b'\0', 1)[0].decode('utf-8'),
            checked=row.kind == ROW_KIND_CHECKBOX_ON if row.kind in
                (ROW_KIND_CHECKBOX_OFF, ROW_KIND_CHECKBOX_ON) else None)
    else:
        result = camera._native_menu_row(menu, index)
    after = camera.menu()
    if (after['owner'] != menu['owner'] or after['identity'] != menu['identity']
            or index >= len(after['raw_items'])
            or after['raw_items'][index]['identity'] != result['identity']):
        raise RuntimeError('Menu changed while observing its row')
    return result
