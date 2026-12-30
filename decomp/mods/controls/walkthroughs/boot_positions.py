"""Power-on applies the value bound to each dial's physical position."""
import json
import struct
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, replacement_card
from decomp.mods.lib.bindings.gen_catalog import stock_actions
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs

ISO = next(action for action in stock_actions('x70-110') if action['id'] == 'iso')
ISO_800 = next(value for value in ISO['values'] if value['number'] == 800)
ISO_1600 = next(value for value in ISO['values'] if value['number'] == 1600)
# ui_input_settings.iso stores the third value in each native setting-code row,
# while the action catalog's key is the row index. The checked X70 table starts
# at 0xa775c4 and has four words per row; rows 14 and 17 map to ISO 800 and 1600.
ISO_CODE_TABLE = 0xa775c4
ISO_CODE_WORDS = 4
ISO_CODE_COLUMN = 2
STOCK = StockInputs('x70-110')


def input_iso_code(value):
    row = ISO_CODE_TABLE + value['key'] * ISO_CODE_WORDS * 4
    assert STOCK.word(row + 3 * 4) == value['number']
    return STOCK.word(row + ISO_CODE_COLUMN * 4)


def dial_card(value):
    # Every EV notch selects one ISO, so the check holds wherever the dial sits.
    return {'FUJIMOD/SETTINGS.JSN': json.dumps({'controls': {'dial': {'version': 3,
        'exposure_compensation_dial': {'action': 'iso', 'positions': [value['name']] * 19}}}}).encode('ascii')}


def loaded(camera):
    # x70_settings_io follows eight pointer/size words (x70_settings.h).
    io = struct.unpack('<16i', camera.board.read_memory(camera.symbols['fujimod_bindings_settings'] + 32, 64, 0))
    return io[5] and io[9] == 1 and io[10] == 1 and io[7] == 0


FILES = dial_card(ISO_800)
# ui_input_settings field holding the native ISO code (controls.py FIELDS).
ISO_FIELD = 0x88


@card_files(FILES)
@walkthrough('Power on with the EV dial bound to ISO', role='test', feature='unlocked_controls')
def ev_dial_iso(camera, guide):
    camera.wait_until(lambda: loaded(camera), 'loaded saved bindings')
    field = camera.symbols['ui_input_settings'] + ISO_FIELD
    camera.wait_until(lambda: camera.word(field) == input_iso_code(ISO_800), 'ISO 800 from the EV dial position at power-on')
    with guide.step('Power on: ISO follows the EV dial position'):
        assert not camera.menu_is_open()
        assert camera.word(field) == input_iso_code(ISO_800), camera.word(field)


@card_files(FILES)
@walkthrough('Swap to a card binding the EV dial to another ISO', role='test', feature='unlocked_controls')
def ev_dial_card_swap(camera, guide):
    """The bound value is applied from the UI task after each SETTINGS.JSN
    load (lib/bindings posts it from the settings task), on every card."""
    field = camera.symbols['ui_input_settings'] + ISO_FIELD
    camera.wait_until(lambda: loaded(camera), 'loaded saved bindings')
    camera.wait_until(lambda: camera.word(field) == input_iso_code(ISO_800), 'ISO 800 from the first card')
    with guide.fixture('Turn POWER off, insert a card binding the EV dial to ISO 1600 and turn it on'):
        camera.power_cycle(card_medium=replacement_card(camera, dial_card(ISO_1600)), card_present=True)
    camera.wait_until(lambda: loaded(camera), "loaded the other card's bindings")
    camera.wait_until(lambda: camera.word(field) == input_iso_code(ISO_1600), "ISO 1600 from the other card's EV dial")
    with guide.step('Power on with the other card: ISO follows its EV dial position'):
        assert not camera.menu_is_open()
        assert camera.word(field) == input_iso_code(ISO_1600), camera.word(field)
