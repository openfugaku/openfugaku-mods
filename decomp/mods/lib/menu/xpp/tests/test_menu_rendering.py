"""LCD rendering regressions in the integrated X-T20 menu."""
import json

from PIL import Image
import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor
from decomp.mods.lib.menu.xpp.tests.test_iq_pages import iq_camera, label_rows, label_text, open_setup, press_once, rows
from decomp.mods.lib.menu.xpp.tests.test_nested_pages import close_menu, select_row
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR
from tools import firmware_registry as registry


SETTINGS_PATH = 'FUJIMOD/SETTINGS.JSN'
LEGACY_EFFECT_SETTINGS = {
    'halation': {'strength': 'ultra', 'color': 'neutral'},
    'light-leaks': {'leaks': 'mid'},
    'film-borders': {'style': 'slide'},
    'date-stamp': {'style': 'yellow', 'corner': 'left'},
}


def open_labeled_row(camera, table, caption):
    select_row(camera, table, label_rows(camera, table).index(caption))
    press_once(camera, 'RIGHT')
    return camera.word(NODE)


def capture(camera, name):
    camera.run(300_000_000)
    camera.save(camera.root / f'{name}.png')


def contrast_pixels(camera, box, background, difference=40):
    left, top, right, bottom = box
    return sum(abs(camera.pixel(x, y)[0] - background) >= difference
               for x in range(left, right) for y in range(top, bottom))


@pytest.mark.parametrize('iq_camera', ['release'], indirect=True)
def test_stock_ui_placement_and_labels(iq_camera):
    from decomp.mods.lib.menu.xpp.tests.xt20_menu import SETUP_LIST, cursor

    camera = iq_camera
    press_once(camera, 'EXE_M')
    iq = camera.word(NODE)
    iq_labels = label_rows(camera, iq)
    for moved in ('FUJIMOD', 'MF SNAP FOCUS', 'DISPOSABLE', 'DESQUEEZE', 'MENU STYLE'):
        assert moved not in iq_labels
    assert 'LOAD RECIPE' in iq_labels

    def tab(index):
        press_once(camera, 'LEFT')
        select_row(camera, TAB_BAR, index)
        press_once(camera, 'RIGHT')
        return camera.word(NODE)

    def drawn_row(table, caption, *, has_value=False):
        index = label_rows(camera, table).index(caption)
        select_row(camera, table, index)
        capture(camera, caption.lower().replace(' ', '-'))
        y = 60 + 48 * (index % camera.word(table + 4))
        background = camera.pixel(495, y + 20)[0]
        assert contrast_pixels(camera, (115, y + 10, 470, y + 34), background) > 100, caption
        if has_value:
            assert contrast_pixels(camera, (525, y + 10, 675, y + 34), background) > 45, caption

    af = tab(1)
    drawn_row(af, 'MF SNAP FOCUS')
    shooting = tab(2)
    mount = next(index for index, (key, _) in enumerate(rows(camera, shooting)) if key == 0x0b)
    assert label_rows(camera, shooting)[mount + 1] == 'DESQUEEZE'
    drawn_row(shooting, 'DESQUEEZE')
    desqueeze = open_labeled_row(camera, shooting, 'DESQUEEZE')
    assert label_rows(camera, desqueeze) == ['OFF', '1.25x', '1.33x', '1.50x', '1.60x', '1.80x', '2.00x']
    capture(camera, 'desqueeze-choices')
    press_once(camera, 'DISP_B')
    assert camera.word(NODE) == shooting
    drawn_row(shooting, 'DISPOSABLE', has_value=True)
    disposable = open_labeled_row(camera, shooting, 'DISPOSABLE')
    assert disposable != shooting
    assert label_rows(camera, disposable) == ['ROLL', 'RECIPE', 'START NEW ROLL', 'WIND']
    press_once(camera, 'DISP_B')
    assert camera.word(NODE) == shooting

    assert tab(5) == SETUP_LIST
    select_row(camera, SETUP_LIST, 2)
    press_once(camera, 'RIGHT')
    screen = camera.word(NODE)
    for caption in ('OUTSIDE FRAME DISPLAY', 'RAW VIEW ASSIST', 'HUD LAYOUT',
                    'MENU STYLE', 'FILM SIMULATION DISPLAY'):
        assert caption in label_rows(camera, screen)
    framing = next(index for index, (key, _) in enumerate(rows(camera, screen)) if key == 0xe6)
    assert label_rows(camera, screen)[framing + 1] == 'CUSTOM FRAMING GUIDELINE'
    drawn_row(screen, 'CUSTOM FRAMING GUIDELINE')
    drawn_row(screen, 'OUTSIDE FRAME DISPLAY')
    surround = open_labeled_row(camera, screen, 'OUTSIDE FRAME DISPLAY')
    value = camera.symbols['shape_surround_view']
    initial = camera.word(value)
    for wanted in range(3):
        select_row(camera, surround, wanted)
        assert cursor(camera) == wanted and camera.word(value) == wanted
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == screen
        assert open_labeled_row(camera, screen, 'OUTSIDE FRAME DISPLAY') == surround
    select_row(camera, surround, initial)
    press_once(camera, 'EXE_M')
    assert camera.word(value) == initial


def popup_labels(camera, table):
    resources = camera.word(table + 0x14)
    # X-T20 draws this word for each choice in the native popup.
    return [label_text(camera, camera.word(resources + 48 * i + 8))
            for i, _ in enumerate(rows(camera, table))]


@pytest.mark.parametrize('iq_camera', ['devtools'], indirect=True)
def test_usb_debugging_draws_in_the_native_developer_page(iq_camera):
    from decomp.mods.lib.menu.xpp.tests.xt20_menu import SETUP_LIST
    from decomp.mods.lib.menu.xpp.tests.test_nested_pages import open_setup

    camera = iq_camera
    open_setup(camera)
    setup = open_labeled_row(camera, SETUP_LIST, 'FUJIMOD SET-UP')
    settings = open_labeled_row(camera, setup, 'DEV TOOLS')
    assert label_rows(camera, settings) == ['FEATURE DISPLAY', 'DEVELOPER SETTING']
    features = open_labeled_row(camera, settings, 'FEATURE DISPLAY')
    press_once(camera, 'DISP_B')
    assert camera.word(NODE) == settings
    developer = open_labeled_row(camera, settings, 'DEVELOPER SETTING')
    assert camera.word(developer + 4) == camera.word(features + 4)
    assert camera.word(developer + 8) == camera.word(features + 8)

    assert label_rows(camera, developer) == ['USB DEBUGGING', 'BUILD OVERLAY', 'OVERLAY RENDERING']
    select_row(camera, developer, 0)
    capture(camera, 'usb-debugging')
    y = 156  # Native three-row SET UP pages center their first row two rows down.
    background = camera.pixel(495, y + 20)[0]
    assert contrast_pixels(camera, (115, y + 10, 470, y + 34), background) > 100
    assert contrast_pixels(camera, (525, y + 10, 675, y + 34), background) > 45

    popup = open_labeled_row(camera, developer, 'USB DEBUGGING')
    assert popup_labels(camera, popup) == ['OFF', 'ON']
    capture(camera, 'usb-debugging-choices')
    for row in range(2):
        y = 180 + 48 * row  # Native two-choice popup row bands.
        background = camera.pixel(492, y + 10)[0]
        assert contrast_pixels(camera, (324, y, 482, y + 28), background) > 70


@pytest.mark.parametrize('iq_camera', ['release'], indirect=True)
def test_feature_display_toggles_native_on_off_caption(iq_camera):
    camera = iq_camera
    open_setup(camera)
    setup = open_labeled_row(camera, camera.word(NODE), 'FUJIMOD SET-UP')
    settings = open_labeled_row(camera, setup, 'DEV TOOLS')
    display = open_labeled_row(camera, settings, 'FEATURE DISPLAY')
    feature = label_rows(camera, display).index('DESQUEEZE')
    select_row(camera, display, feature)
    child = rows(camera, display)[feature][1]
    value_word = camera.word(child + 20) + 8
    hidden_count = camera.symbols['fm_features_hidden_count']
    original_count = camera.word(hidden_count)

    def show_feature_value(state, count):
        capture(camera, f'feature-display-{state}')
        assert camera.word(value_word) == camera.symbols['fm_feature_' + state]
        assert camera.word(hidden_count) == count

    show_feature_value('on', original_count)
    camera.press('RIGHT', until=lambda: camera.word(hidden_count) != original_count)
    assert camera.word(NODE) == display
    show_feature_value('off', original_count + 1)
    camera.press('RIGHT', until=lambda: camera.word(hidden_count) == original_count)
    assert camera.word(NODE) == display
    show_feature_value('on', original_count)


@pytest.mark.parametrize(
    'iq_camera', [('effects', {SETTINGS_PATH: json.dumps(LEGACY_EFFECT_SETTINGS).encode()})],
    ids=['cap7-settings'], indirect=True,
)
def test_iq_film_effect_captions_and_legacy_preview_cancel(iq_camera):
    camera = iq_camera
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
    bias = int(target['menu_layout']['text_words']['declared_bias'], 0)

    def check_caption(table, name, expected):
        index = label_rows(camera, table).index(name)
        select_row(camera, table, index)
        camera.run(300_000_000)
        child = rows(camera, table)[index][1]
        resource = camera.word(camera.word(child + 20) + 8) - bias
        assert camera.word(resource) == 0x54787058
        raw = bytes(camera.board.read_physical(camera.word(resource + 4), 32))
        assert raw.split(b'\0')[0].decode() == expected

    def cancel_preview(table, row, symbol, original, choices, selected):
        assert camera.word(camera.symbols[symbol]) == original
        popup = open_labeled_row(camera, table, row)
        assert camera.word(camera.symbols[symbol]) == original
        assert popup_labels(camera, popup) == choices
        if symbol == 'halation_strength':
            capture(camera, 'halation-popup-from-legacy')
            edge = (278, 210, 303, 246)
            with (Image.open(camera.root / 'stock-iq-popup.png') as stock,
                  Image.open(camera.root / 'halation-popup-from-legacy.png') as mod):
                assert stock.crop(edge).tobytes() == mod.crop(edge).tobytes()
            masks = []
            for index in range(len(choices)):
                y = 144 + 48 * index
                background = camera.pixel(492, y + 10)[0]
                mask = tuple(abs(camera.pixel(x, py)[0] - background) >= 40
                             for py in range(y, y + 28) for x in range(324, 482))
                assert sum(mask) > 70
                masks.append(mask)
            assert len(set(masks)) == len(choices)
        if cursor(camera) == selected:
            select_row(camera, popup, (selected + 1) % len(choices))
        select_row(camera, popup, selected)
        assert camera.word(camera.symbols[symbol]) != original
        press_once(camera, 'DISP_B')
        assert camera.word(NODE) == table
        assert camera.word(camera.symbols[symbol]) == original

    press_once(camera, 'EXE_M')
    iq = camera.symbols['recmenu_image_table']
    assert camera.word(NODE) == iq
    depth = camera.symbols['menu_rec_depth']
    root_depth = camera.word(depth)
    select_row(camera, iq, 0)  # Stock IMAGE SIZE.
    press_once(camera, 'RIGHT')
    capture(camera, 'stock-iq-popup')
    press_once(camera, 'DISP_B')
    assert camera.word(NODE) == iq
    check_caption(iq, 'FILM EFFECT', '2 ON')
    effects = open_labeled_row(camera, iq, 'FILM EFFECT')
    assert label_rows(camera, effects) == ['HALATION', 'MIST FILTER', 'LIGHT LEAK', 'FILM FRAME', 'DATE STAMP']
    assert camera.word(depth) == root_depth + 1
    stock_sublist = camera.symbols['setup_save_table']
    assert camera.word(effects) & 0xffff == camera.word(stock_sublist) & 0xffff
    capture(camera, 'film-effect-legacy-settings')
    # The I.Q. tab rail and its fade end before the list's selection stripe.
    assert camera.pixel(50, 160) == (30, 30, 30)
    assert camera.pixel(92, 160) == (25, 25, 25)
    assert camera.pixel(93, 160) == (185, 16, 0)

    check_caption(effects, 'HALATION', 'ULTRA')
    page = open_labeled_row(camera, effects, 'HALATION')
    assert label_rows(camera, page) == ['HALATION', 'COLOR']
    cancel_preview(page, 'HALATION', 'halation_strength', 4, ['OFF', 'WEAK', 'STRONG'], 1)
    cancel_preview(page, 'COLOR', 'halation_color', 1, ['WARM', 'RED'], 1)
    press_once(camera, 'DISP_B')

    check_caption(effects, 'LIGHT LEAK', 'MEDIUM')
    page = open_labeled_row(camera, effects, 'LIGHT LEAK')
    assert label_rows(camera, page) == ['LIGHT LEAK', 'COLOR', 'AGED FILM', 'PLACEMENT']
    cancel_preview(page, 'LIGHT LEAK', 'light_leaks_level', 3, ['OFF', 'WEAK', 'STRONG'], 1)
    press_once(camera, 'DISP_B')

    check_caption(effects, 'DATE STAMP', 'OFF')
    page = open_labeled_row(camera, effects, 'DATE STAMP')
    assert label_rows(camera, page) == ['DATE STAMP', 'COLOR', 'FORMAT', 'POSITION']
    cancel_preview(page, 'COLOR', 'date_stamp_style', 2, ['ORANGE', 'WHITE'], 1)
    press_once(camera, 'DISP_B')

    check_caption(effects, 'FILM FRAME', 'OFF')
    page = open_labeled_row(camera, effects, 'FILM FRAME')
    assert label_rows(camera, page) == ['FILM FRAME', 'STYLE', 'NEGATIVE IMAGE']
    assert camera.word(camera.symbols['borders_style']) == 1
    press_once(camera, 'DISP_B')

    check_caption(effects, 'MIST FILTER', 'OFF')
    page = open_labeled_row(camera, effects, 'MIST FILTER')
    assert label_rows(camera, page) == ['MIST FILTER', 'TYPE']
    popup = open_labeled_row(camera, page, 'MIST FILTER')
    assert popup_labels(camera, popup) == ['OFF', '1/8', '1/4', '1/2', '1']
    select_row(camera, popup, 2)
    press_once(camera, 'EXE_M')
    assert camera.word(camera.symbols['mist_grade']) == 2
    press_once(camera, 'DISP_B')
    check_caption(effects, 'MIST FILTER', 'BLACK 1/4')
    press_once(camera, 'DISP_B')
    check_caption(iq, 'FILM EFFECT', '3 ON')

    close_menu(camera)
    camera.run(300_000_000)
    saved = json.loads(bytes(camera.board.native.card_read('sd', SETTINGS_PATH)))
    for section, values in LEGACY_EFFECT_SETTINGS.items():
        assert saved[section] == values


@pytest.mark.parametrize('iq_camera', ['release'], indirect=True)
def test_setup_sections_draw_first_label_in_top_row(iq_camera):
    from decomp.mods.lib.menu.xpp.tests.xt20_menu import SETUP_LIST
    from decomp.mods.lib.menu.xpp.tests.test_nested_pages import open_setup

    camera = iq_camera
    open_setup(camera)
    sections = [child for _, child in rows(camera, SETUP_LIST)]
    for symbol, count in (('setup_save_table', 6), ('setup_connect_setting_table', 5)):
        table = camera.symbols[symbol]
        select_row(camera, SETUP_LIST, sections.index(table))
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == table
        assert len(rows(camera, table)) == count
        capture(camera, symbol)

        # Native SET UP labels start at x=117, and the first row occupies
        # y=60..107. The stock centering gap contains only flat background.
        background = camera.pixel(490, 82)[0]
        assert contrast_pixels(camera, (115, 71, 480, 98), background) > 110, symbol
        press_once(camera, 'DISP_B')
        assert camera.word(NODE) == SETUP_LIST


@pytest.mark.parametrize('iq_camera', ['release'], indirect=True)
def test_photometry_highlight_badge_differs_from_spot(iq_camera):
    camera = iq_camera
    press_once(camera, 'EXE_M')
    press_once(camera, 'LEFT')
    select_row(camera, TAB_BAR, 2)  # SHOOTING SETTING
    press_once(camera, 'RIGHT')
    shooting = camera.word(NODE)
    popup = camera.symbols['photometry_menu_table']
    select_row(camera, shooting, [child for _, child in rows(camera, shooting)].index(popup))

    masks = []
    for key, choice in ((2, 'spot'), (5, 'highlight')):
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == popup
        select_row(camera, popup, [row_key for row_key, _ in rows(camera, popup)].index(key))
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == shooting
        # Wait for the LCD to remove the popup, which can lag the native pop
        # while the new selection is saved to the SD card.
        for _ in range(10):
            camera.run(100_000_000)
            if camera.pixel(589, 275)[0] >= 128:
                break
        camera.save(camera.root / f'photometry-{choice}.png')

        # Inspect the center mark on the highlighted PHOTOMETRY row.
        # Both badges have brackets; their center marks identify the settings.
        background = camera.pixel(589, 275)[0]
        assert background >= 128, choice
        mask = [background - camera.pixel(x, y)[0] > 60
                for y in range(267, 285) for x in range(541, 564)]
        assert sum(mask) > 20, choice
        masks.append(mask)
    assert sum(spot != highlight for spot, highlight in zip(*masks)) >= 16
