from .outcomes import image_size, wait_for_choice_close
from ..menu_labels import new_style, open_value
from ..stock_settings import value
from tools.walkthroughs.target import stock_setting_row


def size_item(camera):
    """IMAGE SIZE on this camera, by the stock setting it opens (its key differs per body)."""
    return stock_setting_row('ui_shooting_menu_node','UI_SETP_PIXEL',firmware=camera.catalog.firmware_id)
SIZE_KEYS=(1,5,9)
SIZES=('L','M','S')


def xt20_image_size(camera):
    """Read the applied X-T20 size byte written by input_set_pixel (0xbf38cc)."""
    size = value(camera, 'ea_pixel')
    assert size in range(len(SIZES)), ('Unknown X-T20 IMAGE SIZE value', size)
    return size


def linked_size_keys(camera):
    """The X-T20 projection publishes three size keys in L, M, S order."""
    name = 'FM_XppImageSize_rows'
    if name not in camera.symbols:
        return None
    inventory = camera.inventory
    base = inventory.symbols[name]
    graph = camera.menu_graph.layout
    stride, offset, end = (graph[name] for name in ('row_bytes', 'row_key_offset', 'end_key'))
    keys = tuple(inventory.word(base + index + offset)
                 for index in range(0, inventory.symbol_sizes[name], stride))
    if len(keys) != len(SIZES) + 1 or keys[-1] != end or len(set(keys)) != len(keys):
        raise ValueError('Invalid linked IMAGE SIZE choice table')
    return keys[:-1]


def choose_size(camera, guide, size):
    item = size_item(camera)
    projected = linked_size_keys(camera)
    key = (projected or SIZE_KEYS)[size]
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    if new_style(camera):
        open_value(camera, item)
    else:
        camera.open_menu_item(item)
    with guide.step(f'Choose {SIZES[size]}'):
        current = camera.menu()['selected_item']['value']
        camera.until('up' if key < current else 'down',
                     lambda menu: menu['selected_item']['value'] == key, len(camera.menu()['raw_items']))
    camera.press('menu')
    wait_for_choice_close(camera)
    camera.return_to_shooting()
    if projected:
        camera.open_menu_item(item)
        assert camera.menu()['selected_item']['value'] == key
        camera.return_to_shooting()
    else:
        assert image_size(camera) == size
