"""XPP (X-T20, X-T2) regressions for the edit screen and its quick-menu summary under Focalized UI."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.fixtures import SETTINGS, card_files


@needs_built('focalized-ui')
@needs_linked('FM_XppFocal_menuState', 'tone_curve_xpp_open', 'FM_FocalHost_layerBytes')
@card_files({SETTINGS: b'{"tone-steps":{"highlight_tenths":5,"shadow_tenths":0}}'})
@walkthrough('Open TONE CURVE without moving either slider', role='test')
def sliders_hold_the_opening_values(camera, guide):
    camera.press('menu', navigation=True, capture=False)
    state = camera.symbols['FM_XppFocal_menuState']
    raw_cursor = state + 9 * 4
    table = camera.menu_graph._table(camera.symbols['recmenu_image_table'])
    key = camera.mod_menu.row_key(camera.symbols['tone_curve_item'])
    target, = (row['index'] for row in table['rows'] if row['value'] == key)
    camera.wait_until(lambda: camera.word(state + 4 * 4), 'Focal has read the I.Q. page')
    for _ in range(len(table['rows'])):
        if camera.word(raw_cursor) == target:
            break
        # Focal moves its own cursor while stock's cursor stays on the tab.
        camera._press_menu_key('down', press_instructions=18_000_000)
    assert camera.word(raw_cursor) == target
    camera._press_menu_key('menu_ok')

    def sliders():
        # open, selected, labelled, started, value[2], initial[2]
        return struct.unpack('<8i', camera.board.read_memory(camera.symbols['tone_curve'], 32, 0))

    camera.wait_until(lambda: sliders()[0], 'TONE CURVE is open')
    tick = camera.board.virtual_ticks + camera.ticks_per_second
    camera.wait_until(lambda: camera.board.virtual_ticks >= tick, 'the menu handoff has settled',
                      seconds=2)
    with guide.step('The opening values remain unchanged while the screen is idle'):
        opened = sliders()
        assert opened[0] and opened[4:6] == opened[6:8], opened

    camera.press('right', capture=False)
    camera.wait_until(lambda: sliders()[1] == 1, 'SHADOWS takes focus')
    camera.press('up', capture=False)
    camera.wait_until(lambda: sliders()[5] != opened[5], 'SHADOWS previews a different value')
    camera.press('back', capture=False)

    def returned_to_row():
        # Other mods' I.Q. rows (tone-effects' SHADOWS) can share the page, so the row is
        # identified by Focal's published menu and cursor, not by the screen's names going away.
        return (not sliders()[0] and camera.focalized_ui_menu.open(camera.board)
                and camera.word(raw_cursor) == target
                and 'TONE CURVE' in drawn_texts(camera.board, camera.symbols))

    with guide.step('Cancel restores both values and returns to the TONE CURVE row'):
        camera.wait_until(returned_to_row, 'the I.Q. page after canceling TONE CURVE')
        assert sliders()[4:6] == opened[4:6]


@needs_built('focalized-ui')
@needs_linked('FM_XppMenu_quickText', 'FM_ToneCurve_quick', 'FM_FocalHost_layerBytes')
@walkthrough('Draw the TONE CURVE tile with one value', role='test')
def q_tone_curve_draws_text_only(camera, guide):
    cursor = camera.symbols['menu_node']
    camera._press_menu_key('quick')
    camera.wait_until(lambda: camera.word(cursor) and camera.word(camera.word(cursor) + 24) == 2,
                      'the native Q grid')
    assert camera.word(cursor + 8) == 0
    # TONE CURVE replaces the default HIGHLIGHT TONE assignment at Q9.
    for slot in (4, 8):
        camera._press_menu_key('down', press_instructions=18_000_000)
        camera.wait_until(lambda: camera.word(cursor + 8) == slot,
                          f'Q slot {slot + 1}')
    camera.wait_until(lambda: 'TONE CURVE' in drawn_texts(camera.board, camera.symbols),
                      'the selected Tone Curve tile')
    # qv starts with Focalized_QValues (three words and up to 64 keys),
    # then strip_tile. The grid's tile count is the absent-strip value.
    strip_tile = camera.symbols['qv'] + (3 + 64) * 4
    with guide.step('The Tone Curve tile draws its live summary once'):
        values = [value for value in drawn_texts(camera.board, camera.symbols)
                  if value.startswith('H') and ' S' in value]
        assert values == ['H0 S0'], values
        assert camera.word(strip_tile) == 16
