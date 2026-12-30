"""X-T20 2.11: DIAL SETTING's page on the graph board, on real settings."""
import json

import pytest

from decomp.mods.controls.tests import dial_page_native as page
from decomp.mods.lib.bindings.tests import test_xpp_catalog
from decomp.mods.lib.bindings.xpp.catalog import contract
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image

pytestmark = [pytest.mark.slow, pytest.mark.timeout(1500)]

ISO = {'STOCK': 0, 'ISO': 1}     # the sheet's first two choices


@pytest.fixture(scope='module')
def image():
    """An `xt20-211` image build (Thumb, ARM size policy) of controls, focalized-ui, aspect-ratio,
    film-grain, clarity, tone-curve, recipes and the fixture mod `controls/tests/dial-page-observer`."""
    return prebuilt_xt20_image('XT20_DIAL_PAGE_IMAGE')


@pytest.fixture
def boot(image, tmp_path):
    cameras = []

    def start(dial=None, files=None, recipes=()):
        if dial is not None:
            files = json.dumps({'controls': {'dial': {'version': 3, **dial}}}).encode()
        camera = page.DialPage(image, tmp_path / f'card-{len(cameras)}', files, recipes)
        cameras.append(camera)
        return camera
    yield start
    for camera in cameras:
        camera.board.close()


def catalog():
    """Each dial's and lever's positions with their scanner events."""
    firmware = StockInputs('xt20-211')
    controls = contract(firmware, test_xpp_catalog.XppBindingCatalogTests().action_catalog())[0]
    return {row['id']: row for row in controls if row.get('keys')}


RECIPES = ('Alpha', 'Bravo', 'Charlie', 'Delta')


def binding(name):
    rows = json.loads((page.MODS / 'lib/settings/action-identities.json').read_text())['bindings']
    return next(row['id'] for row in rows if row['name'] == name)


def test_assigning_moves_an_action_and_q_takes_it_back(boot):
    camera = boot({'shutter_speed_dial': {'action': 'iso', 'positions': ['32'] * 17}})
    camera.open()
    camera.edit(page.EXPOSURE)
    camera.choose(ISO['ISO'])
    camera.assigned(page.EXPOSURE, binding('iso'))
    camera.assigned(page.SHUTTER, 0)
    camera.step_value('K_Q')
    camera.assigned(page.EXPOSURE, 0)
    camera.assigned(page.SHUTTER, binding('iso'))
    camera.close()
    back = camera.saved(lambda dial: dial['shutter_speed_dial'].get('action') == 'iso')
    assert back['exposure_compensation_dial'].get('action', 'stock') == 'stock'
    assert back['shutter_speed_dial']['positions'] == ['32'] * 17


def test_eight_positions_load_with_their_values(boot):
    # As the page before the third steps wrote them: C, +3 ... -3.
    old = ['14', '13', '12', '0', '1', '3', '14', '13']
    camera = boot({'exposure_compensation_dial': {'action': 'film_simulation', 'positions': old}})
    camera.open()
    camera.edit(page.EXPOSURE)
    camera.key('DOWN', focus=1)
    camera.position(1)      # -2 2/3
    camera.step_value('DOWN')
    camera.close()
    saved = camera.saved(lambda dial: len(dial['exposure_compensation_dial'].get('positions', ())) == 20)
    positions = saved['exposure_compensation_dial']['positions']
    assert positions[:8] == old
    # A third has the number beside it; -2 2/3 had -3's PRO Neg. Hi and is one on.
    order = catalog()['exposure_compensation_dial']['positions']
    assert positions[order.index('-2 2/3')] == '12'
    assert positions[order.index('+2 2/3')] == '13'
    assert positions[order.index('+1/3')] == positions[order.index('0')] == '1'


def test_drive_positions_reset_and_return(boot):
    camera = boot()
    camera.open()
    camera.edit(page.DRIVE)
    camera.step_value('DOWN')
    camera.assigned(page.DRIVE, binding('drive'))
    camera.step_value('K_Q')
    camera.assigned(page.DRIVE, 0)
    camera.step_value('K_Q')
    camera.assigned(page.DRIVE, binding('drive'))
    camera.close()
    dial = camera.saved(lambda dial: dial['drive_dial'].get('action') == 'drive')
    assert len(set(dial['drive_dial']['positions'])) < len(dial['drive_dial']['positions'])


def test_a_drive_position_steps_over_values_it_cannot_have(boot):
    """ADV. 2 is only on its own position; ADV. 1 can go back to its own."""
    camera = boot()
    camera.open()
    camera.edit(page.DRIVE)
    camera.position(9)          # ADV. 1, the last position and value
    camera.step_value('UP')     # over ADV. 2 to MULTI
    camera.step_value('DOWN')
    camera.assigned(page.DRIVE, 0)
    camera.step_value('UP')
    camera.assigned(page.DRIVE, binding('drive'))
    camera.close()
    dial = camera.saved(lambda dial: dial['drive_dial'].get('action') == 'drive')
    positions = dial['drive_dial']['positions']
    assert positions.count('multiple_exposure') == 2 and 'adv2' in positions and 'adv1' not in positions


@pytest.mark.parametrize('row', (page.EXPOSURE, page.SHUTTER))
def test_every_position_applies_after_a_restart_and_stock_returns(boot, row):
    field = page.FIELDS[row]
    camera = boot()
    camera.open()
    camera.edit(row)
    camera.choose(ISO['ISO'])
    camera.key('DOWN', focus=1)
    camera.step_value('DOWN')   # writes every position's value out
    camera.close()
    camera.saved(lambda dial: dial[field]['action'] == 'iso' and
                 len(dial[field]['positions']) == len(catalog()[field]['keys']))
    files = page.controls.card_settings(camera.camera)
    values = json.loads(files)['controls']['dial'][field]['positions']
    keys = catalog()[field]['keys']

    restarted = boot(files=files)
    applied = {}
    for position, event in enumerate(keys):
        restarted.turn(event)
        restarted.until_sampled(int(values[position]), 'test_values', binding('iso'))
        applied[event] = restarted.sampled('test_values', binding('iso'))
    assert len(applied) == len(keys) and len(set(applied.values())) > 8

    # The dial now stands at its last position. STOCK gives stock that one.
    reading = 'test_ev_key' if row == page.EXPOSURE else 'test_shutter_key'
    held = restarted.sampled(reading)
    restarted.open()
    restarted.edit(row)
    restarted.choose(ISO['STOCK'])
    restarted.close()
    restarted.until_sampled(keys[-1], reading)
    assert restarted.sampled(reading) != held
    restarted.turn(keys[0])
    restarted.until_sampled(keys[0], reading)


@pytest.mark.parametrize('row,events,move', (
    (page.AUTO, (8225, 8224), 'turn'), (page.FOCUS, ('MF_AF_A', 'MF_AF_C', 'MF_AF_M'), 'lever')))
def test_levers_apply_each_position(boot, row, events, move):
    field = page.FIELDS[row]
    values = ['26', '23', '20'][:len(events)]
    camera = boot({field: {'action': 'iso', 'positions': values}})
    for event, value in [*zip(events, values), (events[0], values[0])]:
        getattr(camera, move)(event)
        camera.until_sampled(int(value), 'test_values', binding('iso'))


def test_command_dials_keep_their_actions_and_presses_may_repeat(boot):
    camera = boot({'command_dial': {'action': 'highlight'}})
    camera.open()
    camera.row(page.COMMAND)
    camera.key('EXE_M', screen=page.SLOTS)
    camera.choose(ISO['ISO'])                           # F TURN
    camera.key('DOWN', slot=1)
    camera.choose(ISO['ISO'])                           # F PRESS: a button may repeat it
    camera.key('DISP_B', screen=page.OVERVIEW)
    camera.close()
    dial = camera.saved(lambda dial: dial['command_control'].get('action') == 'iso')
    assert dial['command_dial']['action'] == 'highlight'
    assert dial['command_control_press']['action'] == 'iso'

    restarted = boot(files=page.controls.card_settings(camera.camera))
    restarted.camera.run(200_000_000)

    def changes(name, act):
        before = restarted.sampled('test_values', binding(name))
        act()
        for _ in range(60):
            if restarted.sampled('test_values', binding(name)) != before:
                return True
            restarted.camera.run(20_000_000)
        return False
    encoder = restarted.board.native.encoder_cycles
    restarted.turn(12340)                               # the first key starts the sampling
    restarted.camera.run(400_000_000)
    assert changes('highlight', lambda: encoder('controls-encoder-rear', 1))
    assert changes('iso', lambda: encoder('controls-encoder-front', 1))
    assert changes('iso', lambda: restarted.camera.press('CMD2_PUSH'))


def test_every_drive_position_takes_another_ones_mode(boot):
    row = catalog()['drive_dial']
    events = dict(zip(row['positions'], row['keys']))
    # Every position gives another one's mode. The board has no picture
    # processing for Adv.1 and Adv.2, so neither is given, only remapped.
    given = {'movie': 'S', 'BKT1': 'BKT2', 'BKT2': 'BKT1', 'CH': 'multiple_exposure', 'CL': 'BKT1', 'S': 'CH',
             'Adv.1': 'BKT2', 'Adv.2': 'S', 'multiple_exposure': 'CL', 'panorama': 'BKT1'}
    saved = {'S': 's', 'CH': 'ch', 'CL': 'cl', 'BKT1': 'BKT1', 'BKT2': 'BKT2', 'multiple_exposure': 'multiple_exposure'}
    assert given.keys() == events.keys()

    def modes(camera, names):
        seen = {}
        for name in names:
            camera.turn(events[name])
            camera.camera.run(700_000_000)
            seen[name] = page.controls.drive_state(camera.camera)
        return seen
    stock = modes(boot(), sorted(set(given.values())))
    assert len(set(stock.values())) == 5                # CH and CL differ in speed alone
    remapped = modes(boot({'drive_dial': {'action': 'drive', 'positions': [saved[given[name]] for name in row['positions']]}}),
                     row['positions'])
    assert remapped == {name: stock[mode] for name, mode in given.items()}


def test_each_dial_steps_through_its_own_actions_values(boot):
    """The first position's value, one on, for five dials with five lists."""
    dials = {page.EXPOSURE: ('iso', '17'), page.SHUTTER: ('film_simulation', '14'), page.AUTO: ('quality', '0'),
             page.FOCUS: ('selftimer', None), page.DRIVE: ('drive', None)}
    camera = boot({page.FIELDS[row]: {'action': action, **({'positions': [value]} if value else {})}
                   for row, (action, value) in dials.items() if row != page.DRIVE})
    camera.open()
    expected = {}
    for row, (action, value) in dials.items():
        camera.edit(row)
        if row != page.DRIVE:
            camera.key('DOWN', focus=1)
        # The focus switch's M starts on OFF, the timer's last value.
        camera.step_value('UP' if row == page.FOCUS else 'DOWN')
        while camera.state()['screen'] != page.OVERVIEW:
            camera.key('DISP_B')
            camera.camera.run(60_000_000)
        expected[page.FIELDS[row]] = action
    camera.close()
    dial = camera.saved(lambda dial: dial['drive_dial'].get('action') == 'drive')
    assert {field: dial[field]['action'] for field in expected} == expected
    lists = [tuple(dial[field]['positions']) for field in expected]
    assert [len(values) for values in lists] == [20, 17, 2, 3, 10]
    assert len(set(lists)) == len(lists)


@pytest.mark.parametrize('action,values', (
    ('white_balance', range(12)), ('pixel', (1, 2, 3, 5, 6, 7, 9, 10, 11)),
    ('photometrymode', range(4)), ('shutter_type', range(3))))
def test_a_dial_applies_every_value_of_a_stock_setting(boot, action, values):
    values = list(values)
    keys = catalog()['shutter_speed_dial']['keys']
    names = [str(values[index % len(values)]) for index in range(len(keys))]
    camera = boot({'shutter_speed_dial': {'action': action, 'positions': names}})
    for event, value in [*zip(keys, values), (keys[0], values[0])]:
        camera.turn(event)
        camera.until_sampled(value, 'test_values', binding(action))
    assert not any(camera.failures().values())


@pytest.mark.parametrize('action,names', (
    ('aspect_ratio', ('65:24', '1:1', '3:2', '17:6')), ('select_recipe', RECIPES), ('film_grain', None),
    ('clarity', None), ('tone_curve', None)))
def test_a_dial_sets_a_mods_menu_option(boot, action, names):
    """The option's own getter answers with the value the dial's position names."""
    recipes = RECIPES if action == 'select_recipe' else ()
    camera = boot({'shutter_speed_dial': {'action': action, **({'positions': list(names)} if names else {})}},
                  recipes=recipes)
    keys = catalog()['shutter_speed_dial']['keys']
    seen = []
    for event in keys[:4]:
        camera.turn(event)
        camera.camera.run(500_000_000)
        seen.append(camera.sampled('test_option', binding(action)))
    assert 0xffffffff not in seen and len(set(seen)) >= 3, seen     # FILM GRAIN has three values
    # A name the option does not have (an erased ratio or recipe) changes nothing.
    gone = boot({'shutter_speed_dial': {'action': action, 'positions': ['no such value'] * len(keys)}},
                recipes=recipes)
    before = gone.sampled('test_option', binding(action))
    for event in keys[:3]:
        gone.turn(event)
        gone.camera.run(300_000_000)
    assert gone.sampled('test_option', binding(action)) == before


@pytest.mark.parametrize('action,name,index', (('aspect_ratio', '65:24', None), ('select_recipe', 'Charlie', 2)))
def test_a_dial_standing_on_a_value_read_from_the_card_applies_it_at_power_on(boot, action, name, index):
    """Ratios and recipes are read after the dial's settings; no turn is needed."""
    keys = catalog()['shutter_speed_dial']['keys']
    camera = boot({'shutter_speed_dial': {'action': action, 'positions': [name] * len(keys)}},
                  recipes=RECIPES if action == 'select_recipe' else ())
    camera.open()
    camera.close()
    camera.camera.run(1_000_000_000)
    held = camera.sampled('test_option', binding(action))
    assert held != 0xffffffff
    if index is None:
        camera.turn(keys[0])                    # names the same ratio: nothing changes
        camera.camera.run(500_000_000)
        assert camera.sampled('test_option', binding(action)) == held != 0
    else:
        assert held == index


def test_a_dial_loads_a_custom_setting_once(boot):
    camera = boot({'shutter_speed_dial': {'action': 'custom_setting', 'positions': ['C1', 'C3']},
                   'exposure_compensation_dial': {'action': 'film_simulation', 'positions': ['3', '1']}})
    shutter, exposure = (catalog()[name]['keys'] for name in ('shutter_speed_dial', 'exposure_compensation_dial'))
    film = binding('film_simulation')
    camera.turn(shutter[0])
    camera.camera.run(600_000_000)
    assert camera.sampled('test_values', film) == 0     # the factory C1 to C3 hold PROVIA, Velvia and ASTIA
    camera.turn(exposure[0])                            # Velvia, over what C1 holds
    camera.until_sampled(3, 'test_values', film)
    camera.press('EXE_M', after=340_000_000)            # a menu visit does not load C1 again
    camera.close()
    camera.camera.run(400_000_000)
    assert camera.sampled('test_values', film) == 3
    camera.turn(shutter[1])
    camera.camera.run(600_000_000)
    assert camera.sampled('test_values', film) == 1
