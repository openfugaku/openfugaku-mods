"""FUNCTION (Fn) SETTING in the X-Processor 4 Focal menu: each button row shows and changes its own button.

Stock lists every button of its Fn list on one shared property (UI_SETP_FUNC_SET). Its getter and applier pick the
button's own setting from `ui_info_fn_index`: stock's own list sets that byte for the row it has open, and each
button's shooting-time handler sets it for the pressed button before it runs the button's function. The byte is not
the row key: stock stores the key converted through the list's own conversion table. A page that read the shared
property without naming the row's button showed one button's value on every row (the one pressed last); a page that
wrote the row key there read and wrote the next button's setting.

A body names each button row as stock's own screen binds it (`FnButtons`): the row key, the value
`ui_info_fn_index` holds while stock has the row open, and the address of the byte stock changes when a function is
chosen there. Those come from a run of stock's own FUNCTION (Fn) SETTING screen, never from the mapping the Focal
model uses. The checks read those bytes and the page the Focalized UI publishes; they never call the firmware. The
value stock's getter returns, and the page holds, is not the stored code but its row in the property's conversion
table (`setp_conv_tables`): the getter calls the conversion lookup with (property, code, 1, 0), the index of the first
row whose word 0 is the code (X-T3 5.11 lookup 0x00ff8288, X-S10 3.11 0x0102300c)."""
import struct
from dataclasses import dataclass

from . import focal_nav as nav

# Table header: the parent table at +0x10 (targets' menu_layout table_header).
PARENT = 0x10
CONV_END = 0xffff


@dataclass(frozen=True)
class FnButton:
    """One button row as stock's own FUNCTION (Fn) SETTING screen binds it: `index` is what `ui_info_fn_index`
    holds while stock has the row open, `store` the address of the byte stock changes when a function is chosen."""
    index: int
    store: int


@dataclass(frozen=True)
class FnButtons:
    """A body's Fn buttons: `property` is UI_SETP_FUNC_SET, `values` the stock table the button rows open (every
    row the same table), `buttons` maps a button's row key to its `FnButton`, read from stock's own screen, and
    `slot` names stock's byte that picks the button (LARGE INDICATORS' L1 to R4: `menu_function_button`).
    `unlisted` holds the row keys of the stock table that the body's page leaves out, as stock's own screen does."""
    property: int
    values: int
    buttons: dict
    slot: str = 'ui_info_fn_index'
    unlisted: tuple = ()


def stock_address(camera, name):
    """A stock address: the target's declared symbol, else the one the build links (the X-S10 locates
    `ui_info_fn_index`, `setp_conv_tables` and `setup_func_set_table` as firmware facts, which the mod build links)."""
    try:
        return camera.stock_address(name)
    except KeyError:
        return camera.mod_address(name)


def conv_index(camera, prop, code):
    """Stock's conversion of a stored code to its value: the first row of the property's conversion table whose
    word 0 is the code (16-byte rows ended by four 0xffff words)."""
    table = camera.u32(stock_address(camera, 'setp_conv_tables') + 4 * prop)
    for index in range(512):
        row = struct.unpack('<4I', camera.read(table + 16 * index, 16))
        if row == (CONV_END,) * 4:
            break
        if row[0] == code:
            return index
    raise AssertionError(f'property {prop:#x}: no conversion row for code {code}')


def codes(camera, body):
    """Each button's stored assignment code, by row key."""
    return {key: camera.read(button.store, 1)[0] for key, button in body.buttons.items()}


def stored(camera, body):
    """Each button's stored assignment as stock's getter returns it (its conversion row), by row key."""
    return {key: conv_index(camera, body.property, code) for key, code in codes(camera, body).items()}


def fn_index(camera):
    """Stock's `ui_info_fn_index`: the button its getter and applier read for UI_SETP_FUNC_SET."""
    return camera.read(stock_address(camera, 'ui_info_fn_index'), 1)[0]


def slot_byte(camera, body):
    """Stock's byte that picks the button of `body`'s shared property."""
    return camera.read(stock_address(camera, body.slot), 1)[0]


def set_fn_index(camera, body, key):
    """Stand in for a shooting-time press of the button with row key `key`: its handler writes this byte."""
    camera.board.write_memory(stock_address(camera, 'ui_info_fn_index'), bytes([body.buttons[key].index]))


def row_keys(camera, body):
    """The row keys of the stock FUNCTION (Fn) SETTING table the page lists, in list order (the parent of the values
    table, without the body's `unlisted` keys)."""
    return [row['key'] for row in camera.menu_table(camera.u32(body.values + PARENT)) if row['key'] not in body.unlisted]


def listed(camera):
    """Every row of the list shown as (caption, value), in order, read by moving the focus down the list."""
    count = nav.state(camera).rows
    rows = [None] * count
    for index in range(count):
        nav.goto_index(camera, index)
        current = nav.state(camera)
        for offset, row in enumerate(nav.window(camera)):
            if current.top + offset < count:
                rows[current.top + offset] = row
    return rows


def check_rows(camera, guide, body, step):
    """On the open FUNCTION (Fn) SETTING list: every button row shows its own button's stored assignment.

    Walking down the list, each button row's picker opens on the button's stored assignment (the page's held
    `value`) and the row shows that choice's caption. The list leaves stock's slot byte as it found it.
    Returns {key: (label, shown)}."""
    keys = row_keys(camera, body)
    assert nav.state(camera).rows == len(keys), (nav.state(camera).rows, keys)
    expected, index_before = stored(camera, body), slot_byte(camera, body)
    rows, shown = [], {}
    for index, key in enumerate(keys):
        nav.goto_index(camera, index)
        label, value = nav.focused(camera)
        rows.append((label, value))
        if key not in body.buttons:
            continue  # Bluetooth (its own setting), or a row stock's own list leaves out (X-T3 key 8, no caption)
        with guide.step(f'{step}: {label} opens on its own assignment, {value}'):
            camera.press('menu_ok', until=lambda: nav.state(camera).picker == 1,
                         description=f'the picker of {label}')
            current = nav.state(camera)
            caption = nav.choice_label(camera)
            assert current.value == expected[key], (label, key, current.value, expected[key])
            assert current.choice == current.picker_current, (label, current.choice, current.picker_current,
                                                              current.choices, caption, value)
            assert caption == value, (label, caption, value, current.choice, current.picker_top)
        camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
        # the page re-reads its rows after a picker closes
        nav.wait_row_shows(camera, label, value)
        shown[key] = (label, value)
    assert slot_byte(camera, body) == index_before, (slot_byte(camera, body), index_before)
    assert stored(camera, body) == expected, (stored(camera, body), expected)
    with guide.step(f'{step}: every button row shows its own assignment',
                    '; '.join(f'{label}: {value}' for label, value in rows)):
        pass
    return shown


def check_shown(camera, guide, body, shown, step):
    """On the open FUNCTION (Fn) SETTING list: every button row still shows what `check_rows` read, without
    opening a picker (the stored assignments have not changed)."""
    keys = row_keys(camera, body)
    rows = listed(camera)
    now = {key: rows[index] for index, key in enumerate(keys) if key in body.buttons}
    with guide.step(f'{step}: every button row still shows its own assignment',
                    '; '.join(f'{label}: {value}' for label, value in rows)):
        assert now == shown, (now, shown)


def check_write(camera, guide, body, label, step):
    """Choose another value on row `label`: only the byte stock's own screen changes for that row changes, the
    row shows the value, and `ui_info_fn_index` is left naming the row's button as stock leaves it. The original
    value is applied again after, so the button ends as it began."""
    keys = row_keys(camera, body)
    assert nav.state(camera).rows == len(keys), (nav.state(camera).rows, keys)
    before = stored(camera, body)
    current = nav.open_picker(camera, label)
    key = keys[current.row]
    original = current.picker_current
    target = (original + 1) % current.choices
    nav.move_choice(camera, target)
    chosen, chosen_key = nav.choice_label(camera), nav.state(camera).choice_key
    with guide.step(f'{step}: choose {label} > {chosen}'):
        nav.apply_choice(camera, target)
    nav.wait_row_shows(camera, label, chosen)
    camera.wait_until(lambda: stored(camera, body)[key] == chosen_key, f'{label} to store {chosen}')
    after = stored(camera, body)
    assert {k: v for k, v in after.items() if k != key} == {k: v for k, v in before.items() if k != key}, (before, after)
    assert slot_byte(camera, body) == body.buttons[key].index, (label, slot_byte(camera, body), body.buttons[key])
    with guide.step(f'{step}: {label} shows {chosen}, and no other button changed'):
        pass
    nav.open_picker(camera, label)
    nav.apply_choice(camera, original)
    camera.wait_until(lambda: stored(camera, body) == before, f'{label} to store its first value again')
    return chosen


def check_no_button_rows(camera, guide, body, step):
    """On the open FUNCTION (Fn) SETTING list: a row with no caption, which stock's own list leaves out and binds
    to no button (X-T3 key 8), opens no picker, so nothing can be assigned through it."""
    keys = row_keys(camera, body)
    for index, key in enumerate(keys):
        if key in body.buttons:
            continue
        nav.goto_index(camera, index)
        if nav.focused(camera)[0]:
            continue  # a row of another setting (Bluetooth)
        before = codes(camera, body)
        with guide.step(f'{step}: OK on the row with no caption (key {key}) opens no picker'):
            camera.press('menu_ok', until=False)
            current = nav.state(camera)
            assert current.picker == 0 and current.row == index, (key, current)
        assert codes(camera, body) == before, (before, codes(camera, body))
