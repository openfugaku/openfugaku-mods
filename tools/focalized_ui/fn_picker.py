"""Focalized UI's pickers in place of stock's Fn choice views.

On a build whose shooting shortcuts Focalized UI presents, Fn opens one of
Focalized UI's pickers instead of stock's view (focalized-ui
shooting_shortcuts_x70_110.c and assigned_fn_picker_x70_110.c):

- an enrolled mod value: the FUNCTION picker of FOCAL_FN_PICKER;
- a native Fn choice: the FUNCTION picker of FOCAL_STOCK_FN_PICKER;
- a shooting shortcut (FILM SIMULATION, ISO, WHITE BALANCE...): the picker
  of the setting's own menu row.

The two FUNCTION pickers are computed rows with no stock node, so their
published screen names no pointer; a shortcut's names its menu row's node,
not the Fn view. stock_view checks a picker against the stock Fn view it
replaces and gives that view's identity.
"""

# lib/actions/include/fm_id.h
FOCAL_FN_PICKER = 0xF000        # a mod value enrolled on the Fn button
FOCAL_STOCK_FN_PICKER = 0xF001  # a native Fn choice

PICKER_KINDS = ('popup', 'live_picker')
VIEW_FIELDS = ('pointer', 'menu_id', 'type_code', 'setting_id')


def picker(menu):
    """Whether Focalized UI shows a picker: options over its page."""
    return menu.get('owner') == 'focalized-ui' and menu.get('screen_kind') in PICKER_KINDS


def fn_picker(menu):
    """A FUNCTION picker's action number, or None for any other screen."""
    if not picker(menu):
        return None
    number = (menu.get('picker_action') or 0) & 0xFFFF
    return number if number in (FOCAL_FN_PICKER, FOCAL_STOCK_FN_PICKER) else None


def stock_view(menu, pointer, *, transport, stock, fn_setting):
    """The identity of stock's Fn view `pointer`, which this Focalized UI
    picker shows in its place. Raises ValueError when it shows another.

    `transport` is lib/resources qfn's Fn view, the root stock opens for an
    enrolled mod value; `fn_setting()` reads the setting of qfn's active Fn
    session. `stock(pointer)` reads a native view's menu_id, type_code,
    setting_id and option keys in stock's table order."""
    if not picker(menu):
        raise ValueError('Focalized UI is not showing a picker')
    number = fn_picker(menu)
    if pointer == transport:
        if number != FOCAL_FN_PICKER:
            raise ValueError('Fn opened a native choice, not an enrolled mod value')
        return dict(pointer=pointer, menu_id=None, type_code=None, setting_id=fn_setting())
    if number == FOCAL_FN_PICKER:
        raise ValueError('Fn opened an enrolled mod value, not stock view 0x%x' % pointer)
    view = stock(pointer)
    shown = [row['value'] for row in menu['raw_items']]
    if number == FOCAL_STOCK_FN_PICKER:
        # The FUNCTION picker lists the view's own table.
        if shown != view['keys']:
            raise ValueError('Fn picker options %r differ from stock view 0x%x %r'
                             % (shown, pointer, view['keys']))
    else:
        # A shortcut lists its menu row's options, in that row's order.
        if menu.get('setting_id') != view['setting_id']:
            raise ValueError('Fn opened setting %r, not stock view 0x%x setting %r'
                             % (menu.get('setting_id'), pointer, view['setting_id']))
        if not set(shown) <= set(view['keys']):
            raise ValueError('Fn picker options %r are outside stock view 0x%x %r'
                             % (shown, pointer, view['keys']))
    return {field: view[field] for field in VIEW_FIELDS if field != 'pointer'} | dict(pointer=pointer)
