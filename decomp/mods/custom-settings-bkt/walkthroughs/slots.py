"""The CUSTOM SETTINGS BKT slot list, its chooser and the SELECT FOR
BRACKETING row on custom setting pages."""
from fujimod.walkthroughs import ref, walkthrough
from tools.focalized_ui.drawn_text import drawn_texts as focalized_texts
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import wait_for_choice_close
from tools.walkthroughs.menu_rows import menu_row
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.text_entry import drawn_texts as stock_texts

from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD
from decomp.mods.recipes.walkthroughs._helpers import (choose_row, menu_item_key, on_page,
                                                       open_favorite, open_root, tree_shown,
                                                       wait_card)

from .capture import choose_custom_bracket

STATE = 'FM_customSettingsBkt_state'
SETTING_PAGE = 'recipes_setting_page'
SLOT_LIST = 'custom_settings_bkt_page'


def slots(camera):
    raw = bytes(camera.board.read_memory(camera.symbols[STATE], 26, 0))
    return [raw[index * 13:index * 13 + 13].split(b'\0', 1)[0].decode('ascii')
            for index in range(2)]


# The keys the tree publishes for the slot list's rows: the records it names
# for them, CUSTOM 1's key 0 then CUSTOM 2's and CUSTOM 3's.
TREE_ROWS = {'custom_settings_bkt_current': 0, 'custom_settings_bkt_slot1': 1,
             'custom_settings_bkt_slot2': 2}


def row_key(camera, name):
    """Find a slot or the bracketing action among the published recipe rows."""
    if tree_shown(camera):
        if name == 'custom_settings_bkt_select':
            rows = camera.menu()['raw_items']
            key, = (row['value'] for index, row in enumerate(rows)
                    if row.get('listed_index', index) is not None
                    and menu_row(camera, index)['label'] == 'SELECT FOR BRACKETING')
            return key
        if name in TREE_ROWS:
            return TREE_ROWS[name]
    return menu_item_key(camera, name) & 0xffffffff


def on_slot_list(camera):
    if tree_shown(camera):
        return [row['value'] for row in camera.menu()['raw_items']] == list(TREE_ROWS.values())
    return camera.menu()['pointer'] == camera._nodes()[camera.symbols[SLOT_LIST]]


def drawn_texts(camera):
    if tree_shown(camera):
        return focalized_texts(camera.board, camera.symbols)
    return stock_texts(camera)


def row_status(camera, name):
    key = row_key(camera, name)
    for item, status in zip(camera.menu()['raw_items'], camera.menu()['item_statuses']):
        if item['value'] == key:
            return status
    return None


def open_slot_list(camera, guide):
    item = ref(menu='custom_settings_bkt_item')
    with guide.step('Choose CUSTOM SETTINGS BKT'):
        camera.select_menu_item(item)
        camera.open_menu_item(item)
        camera.wait_until(lambda: on_slot_list(camera) and 'CUSTOM 1' in drawn_texts(camera),
                          'slot list open', seconds=10)


def press_row(camera, name):
    choose_row(camera, row_key(camera, name))
    camera.press('menu')


@card_files(WRITABLE_CARD)
@walkthrough('Choose a custom setting for a bracket slot and remove it again', role='hero',
             hero=ref(menu='custom_settings_bkt_item'))
def choose(camera, guide):
    wait_card(camera, count=7)
    choose_custom_bracket(camera, guide)
    open_slot_list(camera, guide)
    with guide.step('CUSTOM 1 is the current settings; CUSTOM 2 and 3 are empty'):
        texts = drawn_texts(camera)
        for label in ('CUSTOM SETTINGS BKT', 'CUSTOM 1', 'CUSTOM 2', 'CUSTOM 3', '---'):
            assert label in texts, (label, texts)
        assert slots(camera) == ['', ''], slots(camera)
    with guide.step('CUSTOM 2 lists the favorite custom settings'):
        press_row(camera, 'custom_settings_bkt_slot1')
        camera.wait_until(lambda: 'Recipe 01' in drawn_texts(camera), 'favorite choice drawn')
        texts = drawn_texts(camera)
        assert 'Recipe 01' in texts, texts
    with guide.step('Choose the C1 favorite'):
        select_value(camera, 1)
        camera.press('menu')
        wait_for_choice_close(camera)
        camera.wait_until(lambda: slots(camera)[0] == 'CS00000.JSN', 'slot 1 assigned', seconds=10)
        assert on_slot_list(camera), camera.menu()
    with guide.step('--- clears CUSTOM 2'):
        press_row(camera, 'custom_settings_bkt_slot1')
        select_value(camera, 0)
        camera.press('menu')
        wait_for_choice_close(camera)
        camera.wait_until(lambda: slots(camera) == ['', ''], 'slot 1 cleared', seconds=10)


@card_files(WRITABLE_CARD)
@walkthrough('SELECT FOR BRACKETING assigns the setting open on screen')
def tree_row(camera, guide):
    wait_card(camera, count=7)
    assert camera.word('FM_customSettingsBkt_drive') == 0
    open_root(camera, guide)
    open_favorite(camera, guide, 1)
    with guide.step('Outside the drive mode the row is disabled'):
        assert row_status(camera, 'custom_settings_bkt_select') == 2, camera.menu()
        assert 'SELECT FOR BRACKETING' in drawn_texts(camera), drawn_texts(camera)
    camera.press('back')
    camera.return_to_shooting()
    choose_custom_bracket(camera, guide)
    open_root(camera, guide)
    open_favorite(camera, guide, 1)
    with guide.step('In the drive mode the row is enabled'):
        assert row_status(camera, 'custom_settings_bkt_select') == 0, camera.menu()
    with guide.step('SELECT FOR BRACKETING offers CUSTOM 2 and CUSTOM 3'):
        choose_row(camera, row_key(camera, 'custom_settings_bkt_select'))
        camera.press('menu')
        camera.wait_until(lambda: 'CUSTOM 3' in drawn_texts(camera), 'bracket slot choice drawn')
        texts = drawn_texts(camera)
        for label in ('CUSTOM 2', 'CUSTOM 3'):
            assert label in texts, (label, texts)
    with guide.step('CUSTOM 3 takes the setting that was on screen'):
        select_value(camera, 1)
        camera.press('menu')
        wait_for_choice_close(camera)
        camera.wait_until(lambda: slots(camera)[1] == 'CS00000.JSN', 'slot 2 assigned', seconds=10)
        assert on_page(camera, SETTING_PAGE), camera.menu()
