"""Reach a lib/menu row in the X-S10 3.11 stock menu by the tables the firmware links, with keypad presses only.

The stock menu's tab column (walkthrough.json `observation.menu.tab_node`) is a table whose rows lead to the
tabs' tables; a row with a child table opens it with MENU/OK (RIGHT from the tab column). `path_to` reads those
tables from RAM and finds the rows that lead from the tab column to the table holding a key; `open_table_holding`
presses LEFT until the tab column shows, then follows the path. Reads guest memory only; every move is a key press
through `emulator.viewer.xt4_212.stock_menu.StockMenu`.
"""

# Tables deep below the tab column a row may sit (tab, page, sub-page, ...).
DEPTH = 5
# LEFT presses allowed to reach the tab column from an open table.
LEFTS = 6


def tab_node(camera):
    return camera.catalog.data['observation']['menu']['tab_node']


def path_to(menu, key, start):
    """[(table, row index), ...] from `start` to the table whose rows hold `key`, breadth first; None if no table
    within DEPTH levels holds it."""
    seen, level = {start}, [(start, [])]
    for _ in range(DEPTH):
        following = []
        for table, path in level:
            try:
                rows = menu.camera.menu_table(table)
            except ValueError:
                continue
            for index, row in enumerate(rows):
                child = row['child']
                if not child or child in seen:
                    continue
                seen.add(child)
                keys = menu._child_keys(child)
                if keys is None:
                    continue
                step = path + [(table, index)]
                if key in keys:
                    return step
                following.append((child, step))
        level = following
    return None


def open_table_holding(camera, menu, name):
    """Open the stock table that holds the row of the lib/menu item `name` and return it."""
    return open_table_holding_key(camera, menu, menu.row_key(name), name)


def open_table_holding_key(camera, menu, key, name):
    """Open the stock table that holds the row `key` (named `name` in errors) and return it."""
    if key in menu.keys():
        return menu.node()
    rail = tab_node(camera)
    for _ in range(LEFTS):
        if menu.node() == rail:
            break
        here = menu.node()
        menu._press('left', lambda: menu.node() != here, 'LEFT toward the tab column')
    if menu.node() != rail:
        raise RuntimeError(f'LEFT did not reach the tab column {rail:#x}: {menu.node():#x}')
    path = path_to(menu, key, rail)
    if path is None:
        raise LookupError(f'No stock table within {DEPTH} levels of the tab column holds the {name} row')
    for table, index in path:
        if menu.node() != table:
            raise RuntimeError(f'Expected table {table:#x} on the way to {name}, showing {menu.node():#x}')
        menu.move_to(index)
        child = camera.menu_table(table)[index]['child']
        if table == rail:
            menu._press('right', lambda: menu.node() == child, 'RIGHT to enter the tab')
        else:
            menu._press('menu_ok', lambda: menu.node() == child, 'MENU/OK to open the row')
    if key not in menu.keys():
        raise RuntimeError(f'Table {menu.node():#x} lacks the {name} row')
    return menu.node()


def walk_value_row(camera, guide, item, value, choices, path):
    """Choose every choice of the lib/menu value row `item` through the keypad, the one it started on last, and
    check after each native commit that the mod value `value` holds it (`camera.verify_option`).

    `choices` is ((caption, popup row, stored value), ...) in the row's order; `path` names the row in guide
    steps, for example 'I.Q. > FILM EFFECTS > HALATION > STRENGTH'."""
    from emulator.viewer.xt4_212.stock_menu import StockMenu
    menu = StockMenu(camera)
    original = camera.mod_value(value)
    title = path.rsplit(' > ', 1)[-1]
    order = [choice for choice in choices if choice[2] != original] + [c for c in choices if c[2] == original]
    for label, row, stored in order:
        menu.open()
        with guide.step(f'Choose {path}'):
            page = open_table_holding(camera, menu, item)
            menu.highlight(item)
        menu.enter(item)
        with guide.step(f'Choose {label}'):
            menu.highlight_choice(row)
        menu.apply(page)

        def verify(camera, guide, label=label, stored=stored):
            with guide.step(f'{title} is {label}'):
                assert camera.mod_value(value) == stored, (label, camera.mod_value(value))
        camera.verify_option(item, row, verify)
        menu.close()
    assert camera.mod_value(value) == original


def walk_entry_row(camera, guide, symbol, value, labels, path):
    """Choose every value of the XPP_MENU_ENTRY row `symbol` through the keypad, the one it started on last, and
    check after each MENU/OK that the mod value `value` holds the choice index. An entry is no declared item of the
    walkthrough inventory, so the check is the step's own assertion, as in aspect-ratio's XP4 guide, not
    `camera.verify_option`.

    The entry's row key and popup table are `StockMenu.entry`'s; its popup rows are keyed by choice index, so
    `labels` are the captions in the row's order. `path` names the row in guide steps, for example
    'I.Q. > DATE STAMP'."""
    from emulator.viewer.xt4_212.stock_menu import StockMenu
    menu = StockMenu(camera)
    key, popup = menu.entry(symbol)
    original = camera.mod_value(value)
    title = path.rsplit(' > ', 1)[-1]
    for index in [index for index in range(len(labels)) if index != original] + [original]:
        menu.open()
        with guide.step(f'Choose {path}'):
            page = open_table_holding_key(camera, menu, key, title)
            menu.highlight_key(key, title)
            assert menu.open_highlighted() == popup, f'{title} popup'
            assert menu.keys() == list(range(len(labels))), (title, menu.keys())
        with guide.step(f'Choose {labels[index]}'):
            menu.highlight_choice(index)
            menu.apply(page)
            assert camera.mod_value(value) == index, (title, labels[index], camera.mod_value(value))
        menu.close()
    assert camera.mod_value(value) == original
