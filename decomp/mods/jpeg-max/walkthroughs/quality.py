"""Native commits for every retained quality and a saved ULTRAFINE JPEG oracle."""
from importlib import import_module
from tools.walkthroughs.card_json import card_json
from io import BytesIO
import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.stock_settings import value
from tools.walkthroughs.target import stock_menus, stock_setting_row
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import ASPECT_3_2, photo_dimensions, recording_ui, select_choice
from tools.walkthroughs.films.icons import PICKER_WORD, Q_WORD, record_icon
from tools.walkthroughs.menu_frames import gl_menu_style
from tools.walkthroughs.native_objects import native_objects, plate_contents
from tools.walkthroughs.per_theme import for_stock_style
from ._persistence import saved_quality

quality = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_QUALITY')
LABELS = ('FINE','NORMAL','FINE+RAW','NORMAL+RAW','RAW','ULTRAFINE','ULTRAFINE+RAW')
KEYS = (0,1,2,3,4,6,7)
CHOICE_NAMES = {5:'ultra_fine',6:'ultra_fine_raw'}


def assert_format(camera,index):
    expected=((1,0),(0,0),(1,2),(0,2),(1,1),(1,0),(1,2))[index]
    actual=(value(camera,'quality'),value(camera,'ccd_raw'))
    if index==4:
        # RAW-only keeps the JPEG-quality input from the preceding choice.
        assert actual[1]==1,(LABELS[index],actual)
    else:
        assert actual==expected,(LABELS[index],actual,expected)


# ULTRAFINE's row value and the stock value it stands beside: U for F,
# U+RAW for F+RAW (both in the stock font, as stock's own compact values).
SIBLINGS = {5: 0, 6: 2}


def _lcd(camera):
    frame = camera.capture()
    return np.frombuffer(frame.pixels(), dtype=np.uint8).reshape(frame.height, frame.width, 3)


def _ink(region):
    """Pixels of `region` that differ from its most common color."""
    colors, counts = np.unique(region.reshape(-1, 3), axis=0, return_counts=True)
    background = colors[counts.argmax()].astype(int)
    return int((np.abs(region.astype(int) - background).max(axis=-1) > 48).sum())


def assert_row_value(rows, index):
    """The IMAGE QUALITY row shows ULTRAFINE the way it shows its stock
    sibling: the two menu frames differ only where U replaces F (the RAW
    mark follows it), and that box holds a letter as heavy as F."""
    stock, shown = rows[SIBLINGS[index]], rows[index]
    changed = np.argwhere(np.any(stock != shown, axis=-1))
    assert changed.size, (LABELS[index], 'drew the stock value')
    (top, left), (bottom, right) = changed.min(0), changed.max(0) + 1
    # One letter, or a letter and the RAW mark it shifts.
    limit = 32 if index == 5 else 100
    assert right - left <= limit and bottom - top <= 40, (LABELS[index], (left, top, right, bottom))
    box = (slice(top, bottom), slice(left, right))
    assert 0 < _ink(stock[box]) <= 2 * _ink(shown[box]), (LABELS[index], _ink(stock[box]), _ink(shown[box]))


def assert_quality_list(camera):
    """The open list is the mod's own, or stock's with the mod's rows among stock's (X-Processor Pro)."""
    if 'jpeg_max_menu' in camera.symbols:
        assert camera.menu()['pointer'] == camera.word('jpeg_max_menu')
        return
    keys = [row['value'] for row in camera.menu()['raw_items']]
    assert sorted(keys) == sorted(KEYS), keys


def verify_quality(camera, index, verify):
    """Check the committed choice. Rows added to stock's own list belong to no declared menu item
    whose commit the camera could record: there `verify` reads the setting itself."""
    if 'jpeg_max_menu' in camera.symbols:
        camera.verify_option('jpeg_max_menu', index, verify)
    else:
        verify(camera, camera.guide)


def _own_icons(icons, where):
    """Every choice draws an icon, and no two choices draw the same one."""
    empty = [label for label, icon in icons.items() if not icon]
    assert not empty, f'{where} draws no icon for {empty}'
    shared = [label for label, icon in icons.items() if list(icons.values()).count(icon) > 1]
    assert not shared, f'{where} draws one icon for {shared}'


def assert_record_icons(camera, name, word):
    """The records of `name`: word 5 is the Fn list's icon, word 0 a Q value."""
    _own_icons({label: record_icon(camera, key, name=name, word=word)
                for label, key in zip(LABELS, KEYS)}, name)


def assert_list_icons(camera):
    """The open IMAGE QUALITY list in the FUJIMOD menu style. Stock's own list
    is text alone, for stock's choices too."""
    if not gl_menu_style(camera):
        return
    hero = import_module('decomp.mods.focalized-ui.walkthroughs.hero')
    page = hero._published_snapshot(camera)
    assert page.popup_open and page.popup_count == len(LABELS), page.popup_count
    rows = [hero._app_row(camera, index, option=True) for index in range(page.popup_count)]
    _own_icons({hero._page_text(row.label.utf8):
                (int(row.icon_role), int(row.icon_glyph), int(row.icon_vector))
                if row.icon_role or row.icon_glyph or row.icon_vector else None
                for row in rows}, 'The IMAGE QUALITY list')


def choose(camera, guide, index, rows=None):
    with guide.step('Open IMAGE QUALITY'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    assert_quality_list(camera)
    if rows is not None:
        # With each quality held in turn: the held one must not take another's icon.
        assert_list_icons(camera)
    with guide.step(f'Choose {LABELS[index]}'):
        select_choice(camera,KEYS[index])
    camera.press('menu')
    if rows is None:
        return
    with guide.step(f'IMAGE QUALITY shows {LABELS[index]}'):
        rows[index] = _lcd(camera)
        if index in SIBLINGS:
            assert_row_value(rows, index)


def applied_quality(camera, guide, index):
    camera.return_to_shooting()
    camera.wait_until(lambda:saved_quality(camera,CHOICE_NAMES.get(index,'')),
                      'persist IMAGE QUALITY',seconds=15)
    with guide.step(f'Apply {LABELS[index]}'):
        assert camera.word('jpeg_max_enabled') == int(index in CHOICE_NAMES)
        # Rows added to stock's own list leave a stock choice to stock: the mod keeps only its own keys.
        if 'jpeg_max_menu' in camera.symbols or index in CHOICE_NAMES:
            assert camera.word('jpeg_max_value') == KEYS[index]
        assert_format(camera,index)


def applied_ultra(camera, guide):
    applied_quality(camera,guide,5)


def in_playback(camera):
    if hasattr(camera, 'osd_plane'):
        return camera.mode() == camera.catalog.modes['play']
    return camera.check(camera.session.sample(False))['ui']['mode'] == camera.catalog.modes['play']


def saved_max(camera, guide):
    camera.return_to_shooting()
    with guide.step('Shoot with ULTRAFINE'):
        assert camera.word('jpeg_max_enabled') == 1
        assert_format(camera,5)
        assert recording_ui(camera)['mode'] == 3
    before = camera.word('jpeg_max_encodes')
    photo = camera.take_photo()
    data = camera.card_file(photo['path'])
    (guide.output / 'capture.jpg').write_bytes(data)
    with Image.open(BytesIO(data)) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c)
        assert isinstance(maker, bytes) and b'ULTRA  \0' in maker
        assert image.size == photo_dimensions(camera, ASPECT_3_2)[0], image.size
        assert set(image.quantization) == {0,1}
        tables = tuple(image.quantization.values())
        assert all(1 <= value <= 255 for table in tables for value in table), image.quantization
        max_tables = all(table == [1]*64 for table in tables)
        guide.report.setdefault('jpeg_max_captures', []).append({
            'bytes': photo['bytes'], 'stock_retry': not max_tables,
            'max_quantizer': max(max(table) for table in tables)})
    assert camera.word('jpeg_max_encodes') > before
    camera.enter_playback(photo)
    with guide.step('View the saved ULTRAFINE JPEG'):
        assert in_playback(camera)
    camera.show_photo_information()
    with guide.step('View ULTRAFINE photo information'):
        assert (photo['width'], photo['height']) == photo_dimensions(camera, ASPECT_3_2)[0]


@walkthrough('Select every IMAGE QUALITY in the shooting menu')
def qualities(camera, guide):
    camera.set_focus_mode('mf')
    # Move off FINE before reselecting it so the default has a native commit.
    rows = {}
    for index in (1,0,2,3,4,5,6):
        choose(camera,guide,index,rows)
        def verify(camera,guide,index=index):
            applied_quality(camera,guide,index)
        verify_quality(camera,index,verify)


for_stock_style(qualities)

function_buttons = ref(menu='ui_qfn_fn_buttons_node')
# IMAGE QUALITY's row in the stock Fn assignment list: key 0x0b on the X70
# (list 0xa95d4c, records 0xa4c/0xa11) and on the X100T (list 0xaa8990,
# records 0xa02/0x9c7), whose list keeps the X70's key order.
QUALITY_FUNCTION_KEY = 0x0b


def assignment_list(camera):
    """The stock menu code of the list a Fn button row opens."""
    menus = stock_menus(camera.catalog.entry['id'])
    buttons = menus.nodes[menus.symbols['ui_qfn_fn_buttons_node']]
    lists = {row['child'] for row in buttons['rows']}
    assert len(lists) == 1, lists
    return menus.nodes[lists.pop()]['code']


def assign_function(camera, guide):
    physical_fn = ref(menu='ui_qfn_fn_buttons_node',key=camera.function_button_selector)
    quality_function = ref(menu=assignment_list(camera),key=QUALITY_FUNCTION_KEY,via=physical_fn)
    camera.set_focus_mode('mf')
    with guide.step('Open function button assignments'):
        camera.select_menu_item(function_buttons)
    camera.open_menu_item(function_buttons)
    with guide.step(f'Choose Fn{camera.function_button_selector+1}'):
        camera.select_menu_item(physical_fn)
    camera.open_menu_item(physical_fn)
    with guide.step('Assign IMAGE QUALITY'):
        camera.select_menu_item(quality_function)
    camera.press('menu')
    camera.return_to_shooting()


@walkthrough('Select every IMAGE QUALITY with Fn')
def function_quality(camera,guide):
    assign_function(camera,guide)
    assert_record_icons(camera, 'jpeg_max_function', PICKER_WORD)
    for index in (1,0,2,3,4,5,6):
        camera.open_function_picker(camera.word('jpeg_max_function'))
        assert camera.menu()['pointer'] == camera.word('jpeg_max_function')
        with guide.step(f'Choose {LABELS[index]} with Fn'):
            select_choice(camera,KEYS[index])
        camera.press('menu')
        if index in (5,6):
            def verify(camera,guide,index=index):
                applied_quality(camera,guide,index)
            verify_quality(camera,index,verify)
        else:
            camera.return_to_shooting()
            with guide.step(f'Apply {LABELS[index]}'):
                assert camera.word('jpeg_max_enabled')==0
                assert camera.word('jpeg_max_value')==KEYS[index]
                assert_format(camera,index)


edit_quick = ref(menu='ui_edit_quick_menu_node')


def quick_offers_quality(camera):
    """Whether the restored Q grid already holds the IMAGE QUALITY tile."""
    camera.press('q',navigation=True)
    node=camera.word('jpeg_max_quick')
    offered=any(row['child_pointer']==node for row in camera.menu()['raw_items'])
    camera.press('back',navigation=True)
    camera.return_to_shooting()
    return offered


def assign_quick(camera, guide):
    camera.set_focus_mode('mf')
    camera.return_to_shooting()
    # Some bodies' restored default grids omit IMAGE QUALITY (X70); others
    # keep it (X100T). Assign a missing native entry through the real Q editor
    # before checking every retained/added display. EDIT/SAVE QUICK MENU opens
    # that editor in either menu style; a long Q press opens Focalized UI's own
    # Q page, whose function grid assigns tiles.
    if quick_offers_quality(camera):
        return
    with guide.step('Open EDIT/SAVE QUICK MENU'):
        camera.select_menu_item(edit_quick)
    camera.press('right', navigation=True)
    with guide.step('Choose row 2, column 4'):
        camera.select_q_tile(2, 4)
    camera.press('menu', navigation=True)
    with guide.step('Assign IMAGE QUALITY'):
        camera.until('up', lambda menu: menu['selected_item']['value'] == 6, 50)
    camera.press('menu')
    camera.return_to_shooting()


@walkthrough('View and apply every IMAGE QUALITY in Q')
def quick_quality(camera,guide):
    assign_quick(camera,guide)
    assert_record_icons(camera, 'jpeg_max_quick', Q_WORD)
    for index in (1,0,2,3,4,5,6):
        camera.press('q',navigation=True)
        node=camera.word('jpeg_max_quick')
        tile=next(row['index'] for row in camera.menu()['raw_items'] if row['child_pointer']==node)
        camera.select_q_tile(tile//4+1,tile%4+1)
        for _ in range(7):
            selected=camera.menu()['selected_item']['child_pointer']
            assert selected==node
            # The setting dispatcher returns the staged native key to Q.
            current=KEYS.index(camera.word('jpeg_max_value'))
            if current==index:
                break
            camera.dial(1 if current<index else -1)
        else:
            raise AssertionError(f'Q could not select {LABELS[index]}')
        with guide.step(f'IMAGE QUALITY Q: {LABELS[index]}'):
            assert camera.word('jpeg_max_value')==KEYS[index]
        camera.half_press_shutter()
        if index in (5,6):
            def verify(camera,guide,index=index):
                applied_quality(camera,guide,index)
            verify_quality(camera,index,verify)


@walkthrough('Cancel ULTRAFINE without changing FINE')
def cancel_max(camera,guide):
    choose(camera,guide,0)
    camera.return_to_shooting()
    with guide.step('Open IMAGE QUALITY'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step('Highlight ULTRAFINE'):
        select_choice(camera,KEYS[5])
    camera.press('back')
    camera.return_to_shooting()
    with guide.step('Keep FINE after canceling'):
        assert camera.word('jpeg_max_enabled')==0
    with guide.step('Read back FINE'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step('FINE is still selected'):
        assert camera.menu()['selected_item']['value']==0

    camera.press('back')
    camera.return_to_shooting()
    choose(camera,guide,5)
    camera.return_to_shooting()
    with guide.step('Open IMAGE QUALITY with ULTRAFINE selected'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step('Highlight NORMAL'):
        select_choice(camera,KEYS[1])
    camera.press('back')
    camera.return_to_shooting()
    with guide.step('Keep ULTRAFINE after canceling NORMAL'):
        assert camera.word('jpeg_max_enabled')==1
        assert_format(camera,5)
    with guide.step('Read back ULTRAFINE'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step('ULTRAFINE is still selected'):
        assert camera.menu()['selected_item']['value']==KEYS[5]


@still_capture_inputs
@walkthrough('Save an ULTRAFINE JPEG selected in the shooting menu')
def capture_menu(camera,guide):
    camera.prepare_still_capture()
    camera.set_focus_mode('mf')
    choose(camera,guide,5)
    saved_max(camera,guide)


@still_capture_inputs
@walkthrough('Save an ULTRAFINE JPEG selected with Fn')
def capture_function(camera,guide):
    camera.prepare_still_capture()
    assign_function(camera,guide)
    camera.open_function_picker(camera.word('jpeg_max_function'))
    with guide.step('Choose ULTRAFINE with Fn'):
        select_choice(camera,6)
    camera.press('menu')
    saved_max(camera,guide)


@still_capture_inputs
@walkthrough('Save an ULTRAFINE JPEG selected in Q')
def capture_quick(camera,guide):
    camera.prepare_still_capture()
    assign_quick(camera,guide)
    camera.press('q',navigation=True)
    node=camera.word('jpeg_max_quick')
    tile=next(row['index'] for row in camera.menu()['raw_items'] if row['child_pointer']==node)
    camera.select_q_tile(tile//4+1,tile%4+1)
    for _ in range(7):
        if camera.word('jpeg_max_value')==6: break
        camera.dial(1)
    else: raise AssertionError('Q could not select ULTRAFINE')
    with guide.step('Choose ULTRAFINE in Q'):
        assert camera.word('jpeg_max_value')==6
    camera.half_press_shutter()
    saved_max(camera,guide)


def _display_table():
    """The body's reviewed ULTRAFINE artwork table (jpeg-max-display.json)."""
    import json
    from tools import stock_facts
    from tools.walkthroughs.target import firmware_id
    table = stock_facts.ledger_file(firmware_id(), 'jpeg-max-display.json')
    return card_json(table.read_text()) if table.is_file() else {}


def _info_plate():
    """The body's information-screen QUAL plate."""
    plate = _display_table().get('info_plate')
    return None if plate is None else int(plate, 16)


# ULTRAFINE replaces the size badge stock draws in the QUAL plate; it adds
# nothing beside it.
QUAL_PLATE = _info_plate()


@walkthrough('View ULTRAFINE on the information screen')
def info_screen_quality(camera, guide):
    choose(camera, guide, 0)
    applied_quality(camera, guide, 0)
    camera.set_display_level('info_panel')
    with guide.step('View FINE on the information screen'):
        fine = plate_contents(camera, QUAL_PLATE)
        assert fine, 'stock draws no QUAL value'
    choose(camera, guide, 5)
    applied_quality(camera, guide, 5)
    camera.set_display_level('info_panel')
    with guide.step('View ULTRAFINE on the information screen'):
        ultra = plate_contents(camera, QUAL_PLATE)
        assert len(ultra) == len(fine), (fine, ultra)
        assert [box for _, box in ultra] == [box for _, box in fine], (fine, ultra)
        assert ultra != fine, ultra


if QUAL_PLATE is None:
    del info_screen_quality



def _rec_letter():
    """The stock REC quality letter (F) that ULTRAFINE draws as U."""
    stock = [int(row['stock'], 16) for row in _display_table().get('replacements', ())
             if row['artwork'] == 'jpeg_ultra_fine_letter']
    return stock[0] if stock else None


REC_LETTER = _rec_letter()


def rec_letters(camera, resource):
    """The boxes of every drawn native object with this resource id."""
    return [box for drawn, _, box in native_objects(camera) if drawn == resource]


@walkthrough('View ULTRAFINE on the shooting screen')
def rec_quality(camera, guide):
    choose(camera, guide, 0)
    applied_quality(camera, guide, 0)
    camera.set_display_level('standard')
    with guide.step('View F on the shooting screen'):
        camera.wait_until(lambda: rec_letters(camera, REC_LETTER), 'the REC quality letter F')
        (fine,) = rec_letters(camera, REC_LETTER)
    choose(camera, guide, 5)
    applied_quality(camera, guide, 5)
    camera.set_display_level('standard')
    ultra = camera.symbols['jpeg_ultra_fine_letter']
    with guide.step('View U on the shooting screen'):
        camera.wait_until(lambda: rec_letters(camera, ultra), 'the REC quality letter U')
        assert rec_letters(camera, REC_LETTER) == [], 'stock F still drawn'
        (letter,) = rec_letters(camera, ultra)
        # U stands where stock drew F, in the letter's own 30x30 box.
        assert letter[:2] == fine[:2], (fine, letter)
        assert (letter[2] - letter[0], letter[3] - letter[1]) == (30, 30), letter


if REC_LETTER is None:
    del rec_quality
