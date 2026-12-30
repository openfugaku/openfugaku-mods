"""Loading the same custom setting again gives the same settings each time.

Each favorite names a different WHITE BALANCE (preset, Kelvin, custom) with a
WB shift, film, DR, tone, COLOR, SHARPNESS and NR. The guide loads them
through Q in an order that starts every load from another setting's state,
loads C1 again after turning the camera off and on, and reads back the live
input settings the engine uses after each load.
"""
from tools.walkthroughs.card_json import card_json
import json
import struct

from fujimod.walkthroughs import walkthrough
from tools.bringup.input_settings_layout import fields
from tools.walkthroughs.fixtures import card_files

from ._fixtures import document, files, filename
from ._helpers import current_file, open_q, status, wait_card


RECALL = 'recipes_recall'
# Recipe order of white_balance (decomp/mods/lib/settings/schemas/recipe.schema.json),
# which is also the WHITE BALANCE value the camera holds in its input settings.
WB = ('auto', 'daylight', 'shade', 'fluorescent_1', 'fluorescent_2', 'fluorescent_3',
      'incandescent', 'underwater', 'custom_1', 'custom_2', 'kelvin')
# The WB KELVIN choices in order (recipes_kelvins, format.c): the camera holds
# the choice's position.
KELVINS = (2500, 2550, 2650, 2700, 2800, 2850, 2950, 3000, 3100, 3200, 3300, 3400, 3600, 3700,
           3800, 4000, 4200, 4300, 4500, 4800, 5000, 5300, 5600, 5900, 6300, 6700, 7100, 7700,
           8300, 9100, 10000)
SETTINGS = (
    dict(film_simulation='Classic Chrome', dynamic_range='dr200', white_balance='daylight',
         white_balance_red=-3, white_balance_blue=1, highlight=-1, shadow=1, color=-2,
         sharpness=-1, high_iso_nr=-2),
    dict(film_simulation='Velvia', dynamic_range='dr100', white_balance='shade',
         white_balance_red=2, white_balance_blue=-2, highlight=1, shadow=0, color=1,
         sharpness=1, high_iso_nr=0),
    dict(film_simulation='Astia', dynamic_range='dr400', white_balance='kelvin', wb_kelvin=5300,
         white_balance_red=1, white_balance_blue=-1, highlight=0, shadow=-1, color=0,
         sharpness=0, high_iso_nr=1),
    dict(film_simulation='Pro Neg. Hi', dynamic_range='dr100', white_balance='custom_1',
         white_balance_red=0, white_balance_blue=3, highlight=2, shadow=2, color=2,
         sharpness=2, high_iso_nr=2),
    dict(film_simulation='Provia', dynamic_range='dr200', white_balance='incandescent',
         white_balance_red=-4, white_balance_blue=0, highlight=-2, shadow=-2, color=-1,
         sharpness=-2, high_iso_nr=-1),
    dict(film_simulation='Pro Neg. Std', dynamic_range='dr100', white_balance='fluorescent_1',
         white_balance_red=4, white_balance_blue=4, highlight=0, shadow=0, color=0,
         sharpness=0, high_iso_nr=0),
    dict(film_simulation='Monochrome STD', dynamic_range='dr100', white_balance='underwater',
         white_balance_red=0, white_balance_blue=0, highlight=0, shadow=0, color=0,
         sharpness=0, high_iso_nr=0),
)


def _card(settings_of=SETTINGS):
    card = files(7)
    for index, wanted in enumerate(settings_of):
        path = f'FUJIMOD/CSETTING/{filename(index)}'
        card[path] = json.dumps(document(index, **wanted, iso=200), separators=(',', ':')).encode('ascii')
    # No CURRENT, so the first Q choice already loads a setting.
    settings = card_json(card['FUJIMOD/SETTINGS.JSN'])
    del settings['recipes']['current']
    card['FUJIMOD/SETTINGS.JSN'] = json.dumps(settings).encode('ascii')
    return card


CARD = _card()
# C6 shares C1's WHITE BALANCE and differs in its shift.
CANCEL_CARD = _card((*SETTINGS[:5], {**SETTINGS[5], 'white_balance': 'daylight'}, SETTINGS[6]))
# The Q order: each load starts from another setting's state, and C1 comes
# back four times.
ORDER = (0, 1, 0, 2, 0, 3, 4, 0, 5, 6, 2)


def _input(camera, name):
    offset, _ = fields(camera.catalog.firmware_id)[name]
    return camera.word(camera.symbols['ui_input_settings'] + offset)


def _live_block(camera):
    """The input settings up to the last field the body's layout names."""
    size = max(offset for offset, _ in fields(camera.catalog.firmware_id).values()) + 4
    raw = camera.board.read_memory(camera.symbols['ui_input_settings'], size, 0)
    return struct.unpack(f'<{size // 4}I', raw)


def live(camera):
    """The settings the engine uses: the input settings stock fills."""
    result = dict(white_balance=WB[_input(camera, 'white_balance')],
                  sharpness=_input(camera, 'sharpness') - 2)
    if result['white_balance'] == 'kelvin':
        result['color_temperature'] = _input(camera, 'color_temperature')
    return result


def expected(camera, index):
    wanted = SETTINGS[index]
    result = dict(white_balance=wanted['white_balance'], sharpness=wanted['sharpness'])
    if wanted['white_balance'] == 'kelvin':
        result['color_temperature'] = KELVINS.index(wanted['wb_kelvin'])
    return result


def load(camera, guide, index):
    open_q(camera, guide)
    with guide.step(f'Choose C{index + 1}'):
        for _ in range(8):
            if camera.q_preview(RECALL) == index:
                break
            camera.dial(1)
        assert camera.q_preview(RECALL) == index
    camera.half_press_shutter()
    camera.return_to_shooting()
    wait_card(camera)
    with guide.step(f'C{index + 1} is CURRENT'):
        assert status(camera)['current'] == index
        assert current_file(camera) == filename(index)


@card_files(CARD)
@walkthrough('Loading a custom setting again gives the same settings')
def recall_repeat(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    seen = {}
    for index in ORDER:
        load(camera, guide, index)
        with guide.step(f'C{index + 1} WHITE BALANCE ({SETTINGS[index]["white_balance"]}) is in effect'):
            settings = live(camera)
            assert settings == expected(camera, index), (index, settings)
            assert seen.setdefault(index, settings) == settings, (index, seen[index], settings)
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    for index in (0, 0):
        load(camera, guide, index)
        with guide.step('C1 gives the same settings after turning the camera off and on'):
            assert live(camera) == seen[index], (live(camera), seen[index])


@card_files(CANCEL_CARD)
@walkthrough('Q: BACK from another custom setting changes nothing')
def preview_cancel(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    for current in (0, 2):
        load(camera, guide, current)
        before = _live_block(camera)
        for index in (5, 1, 3):
            open_q(camera, guide)
            with guide.step(f'Preview C{index + 1}'):
                for _ in range(8):
                    if camera.q_preview(RECALL) == index:
                        break
                    camera.dial(1)
                assert camera.q_preview(RECALL) == index
                assert _live_block(camera) != before
            camera.press('back')
            camera.return_to_shooting()
            with guide.step(f'C{current + 1}\'s settings are in use, WHITE BALANCE and its shift included'):
                after = _live_block(camera)
                assert after == before, {hex(4 * n): pair for n, pair in enumerate(zip(before, after)) if pair[0] != pair[1]}
