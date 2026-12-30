"""SHOOTING MENU > CONTROL RING SETTING: choose, apply and assert every offered row.

lib/bindings extends the list its SHOOTING MENU row opens (gen_catalog
ring_menu_list) with EXPOSURE COMP. and the curated mod actions; a mod action
row is offered only when a compiled mod enrolls it.
"""
from fujimod.walkthroughs import ref, walkthrough
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
from tools.walkthroughs.fixtures import card_files, settings_loaded
from tools.walkthroughs.binding_indicator import indicator_after_action
from tools.walkthroughs.target import built_symbols_or_none
from decomp.mods.lib.bindings.gen_catalog import ring_menu_list, stock_rows
from decomp.mods.controls.walkthroughs.picker import action_candidates
from ._catalog import PROFILE, RINGS, fixture
from .controls import ACTIONS, saved_control_action
from decomp.mods.controls.walkthroughs.controls import _ring_key as ring_key
from .editor import _recipe_card, _recipes_ready

RING = 'control_ring'
_SYMBOLS = built_symbols_or_none()
# Availability-only discovery uses the body's enrolled controls. A selected
# image supplies the linked native ring implementation.
BUILT = RING in RINGS if _SYMBOLS is None else 'bindings_ring_native' in _SYMBOLS
STOCK_KEYS = ()
if BUILT:
    _SETTING = {name: setting for setting, name in PROFILE.setting_names.items()}['UI_SETP_CTLRING_SET']
    try:
        _, _NODE, _ = ring_menu_list(PROFILE, _SETTING)
    except StockInputError:
        # A linked image requires the list; listing guides for a body without one offers none.
        if _SYMBOLS is not None:
            raise
        BUILT = False
    else:
        STOCK_KEYS = tuple(key for key, _, _ in stock_rows(PROFILE, _NODE))
        # Only a body with a control ring needs the EXPOSURE COMP. action its list adds.
        EXPOSURE = next(action for action in ACTIONS if action['id'] == 'exposure_compensation')
# Mod actions this build enrolls, by the menu declaration that enrolls each.
ENROLLERS = {'select_recipe': 'recipes_recall'}
MODS = tuple(name for name in action_candidates()
             if _SYMBOLS is None or ENROLLERS.get(name) in _SYMBOLS)


def _setting(camera):
    return camera.inventory.native_settings[camera.symbols['bindings_ring_native']]


def _open(camera, guide, setting):
    assert setting['parent'] == camera.symbols['ui_shooting_menu_node'], setting
    item = ref(menu='ui_shooting_menu_node', key=setting['key'])
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    assert camera.menu()['pointer'] == setting['node'], camera.menu()


def _choose(camera, guide, key, label):
    setting = _setting(camera)
    camera.return_to_shooting()
    _open(camera, guide, setting)
    with guide.step('Choose ' + label):
        camera.until('down', lambda menu: menu['selected_item']['value'] == key, len(setting['keys']))
        assert camera.menu()['selected_item']['value'] == key, camera.menu()
    camera.press('menu')
    return setting['keys'].index(key)


def _stock(position, key):
    label = f'stock ring choice {position + 1}'
    # Start from the EXPOSURE COMP. override, so each stock row is a change.
    @card_files(fixture(EXPOSURE['id']))
    @walkthrough('Choose CONTROL RING SETTING ' + label, role='test', feature='unlocked_controls')
    def apply(camera, guide):
        settings_loaded(camera, 'x70_stock_choice_settings')
        assert camera.word('bindings_ring_value') != key
        index = _choose(camera, guide, key, label)

        def verify(camera, guide):
            camera.return_to_shooting()
            camera.wait_until(lambda: camera.word('bindings_ring_value') == key,
                              'stock ring choice applied', seconds=10)
            setting = _setting(camera)
            _open(camera, guide, setting)
            with guide.step('Saved ' + label):
                assert camera.menu()['selected_item']['value'] == key, camera.menu()
                assert camera.word('bindings_ring_value') == key
        camera.verify_option('bindings_ring_native', index, verify)
    apply.walkthrough_factory = True
    return apply


@card_files(fixture(ACTIONS[0]['id']))
@walkthrough('Choose EXPOSURE COMP. in CONTROL RING SETTING and turn the ring',
             role='test', feature='unlocked_controls')
def exposure(camera, guide):
    key = _setting(camera)['keys'][len(STOCK_KEYS)]
    index = _choose(camera, guide, key, 'EXPOSURE COMP.')

    def verify(camera, guide):
        camera.return_to_shooting()
        camera.wait_until(lambda: saved_control_action(camera, RING, EXPOSURE['id']),
                          'ring EXPOSURE COMP. save', seconds=10)
        before = camera.word('fujimod_binding_actions_applied')
        values = []
        for turn, direction in enumerate((1, -1)):
            with guide.step(f'Turn the control ring {direction:+d}: it sets EXPOSURE COMP.'):
                def perform_input():
                    camera.turn_control(RING, direction)

                def wait_for_action():
                    camera.wait_until(lambda: camera.word('fujimod_binding_actions_applied') == before + turn + 1
                                      and camera.word('bindings_indicator_shown') > 0, 'ring EXPOSURE COMP.')
                values.append(indicator_after_action(camera, EXPOSURE, perform_input, wait_for_action))
        assert values[0].key != values[1].key, values
        assert values[0].ink != values[1].ink, values
    camera.verify_option('bindings_ring_native', index, verify)


def _select_recipe():
    @card_files(_recipe_card())
    @walkthrough('Choose SELECT CUSTOM SETTING in CONTROL RING SETTING and turn the ring',
                 role='test', feature='unlocked_controls')
    def apply(camera, guide):
        key = ring_key(camera, 'select_recipe')
        index = _choose(camera, guide, key, 'SELECT CUSTOM SETTING')

        def verify(camera, guide):
            camera.return_to_shooting()
            camera.wait_until(lambda: saved_control_action(camera, RING, 'select_recipe'),
                              'ring recipe selection save', seconds=10)
            camera.wait_until(lambda: _recipes_ready(camera), 'recipe card cache', seconds=15)
            before = camera.word('recipes_recall_value')
            requests = camera.word('recipes_menu_load_requests')
            applied = camera.word('fujimod_binding_actions_applied')
            with guide.step('Turn the control ring: it selects the next recipe'):
                camera.turn_control(RING, 1)
                camera.wait_until(lambda: camera.word('fujimod_binding_actions_applied') == applied + 1
                                  and camera.word('recipes_recall_value') != before,
                                  'recipe selection by the control ring')
                camera.wait_until(lambda: _recipes_ready(camera), 'selected recipe load', seconds=15)
                assert camera.word('recipes_menu_load_requests') > requests
        camera.verify_option('bindings_ring_native', index, verify)
    apply.walkthrough_factory = True
    return apply


if BUILT:
    for _position, _key in enumerate(STOCK_KEYS):
        globals()[f'stock_{_position + 1}'] = _stock(_position, _key)
    if 'select_recipe' in MODS:
        recipe = _select_recipe()
else:
    del exposure
