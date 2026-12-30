"""Icons of the choices mods add to stock settings.

An added choice draws an icon wherever stock's own choices of that setting do,
and not the icon of another choice. Stock's keys come from the body's own menu
tree, so a mod that adds a choice is covered without naming it here.
"""
import struct

from .films.observe import memory

# The record words each surface draws a choice's artwork from.
RECORD_WORDS = {'fn': (5,), 'q': (0, 1)}


def icon_problems(icons, stock):
    """What is wrong with the added choices in `icons`, {choice: icon or None},
    where `stock` holds stock's own choices.

    Settings stock lists as text alone may stay so, and a setting whose stock
    choices all carry one picture (a tone's) may give it to added ones too."""
    added = [choice for choice in icons if choice not in stock]
    own = [icons[choice] for choice in icons if choice in stock]
    if not added or not own:
        return {}
    problems = {}
    empty = [choice for choice in added if not icons[choice]]
    if empty and any(own):
        problems['no_icon'] = empty
    one_picture = len(own) > 1 and own[0] and all(icon == own[0] for icon in own)
    shared = [choice for choice in added if icons[choice]
              and list(icons.values()).count(icons[choice]) > 1
              and not (one_picture and icons[choice] == own[0])]
    if shared:
        problems['shared_icon'] = shared
    return problems


def _not_checked(camera, reason):
    """Say in the guide's result what this guard skipped; the runner prints it."""
    skipped = camera.guide.report.setdefault('not_checked', [])
    if reason not in skipped:
        skipped.append(reason)


def stock_keys(camera, setting):
    """The keys stock's own menus list for `setting`; empty for a mod's own.
    A body whose stock menu tree is not located (X-Processor Pro and 4) has
    none either, and the guide's result says its choices were not checked."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    from decomp.mods.lib.resources.stock_choices import menu_graph
    try:
        nodes = menu_graph(camera.catalog.entry['id']).nodes
    except StockInputError as error:
        _not_checked(camera, f'icons of added choices: {error}')
        return set()
    return {row['key'] for node in nodes.values()
            if node['setting'] == setting for row in node['rows']}


def popup_problems(camera, icons):
    """`icon_problems` of the open option list, whose options draw `icons` in order."""
    menu = camera.menu()
    setting = menu.get('setting_id')
    if not setting:
        return {}
    keys = [row['value'] for row in menu['raw_items']]
    if len(keys) != len(icons):
        _not_checked(camera, f'icons of added choices: setting {setting:#x} lists {len(keys)} choices, '
                             f'the page draws {len(icons)}')
        return {}
    return icon_problems(dict(zip(keys, icons)), stock_keys(camera, setting))


def record_icons(camera, node, words):
    """{key: artwork words or None} of the choices in stock's records of `node`."""
    layout = camera.catalog.menu_layout
    children, = struct.unpack('<I', memory(camera, node + layout.fields['item_array'], 4))
    records, = struct.unpack('<I', memory(camera, node + layout.fields['handlers_pointer'], 4))
    icons = {}
    for index in range(64):
        key, = struct.unpack('<I', memory(
            camera, children + layout.row_size * index + layout.row_key, 4))
        if key == layout.sentinel:
            return icons
        drawn = tuple(struct.unpack('<I', memory(
            camera, records + 4 * (layout.caption_words * index + word), 4))[0] for word in words)
        icons[key] = drawn if any(drawn) else None
    raise AssertionError(f'Choice table of {node:#x} has no end')


def record_problems(camera):
    """{setting name: problems} for every Fn and Q choice table the build's mods declare."""
    names = {address: name for name, address in camera.symbols.items()}
    found = {}
    for owner, row in camera.inventory.native_settings.items():
        words = RECORD_WORDS.get(row['surface_name'])
        if words is None:
            continue
        problems = icon_problems(record_icons(camera, row['node'], words),
                                 stock_keys(camera, row['setting']))
        if problems:
            found[names.get(owner, hex(owner))] = problems
    return found
