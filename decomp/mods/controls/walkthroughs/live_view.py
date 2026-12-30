"""Every picture setting a bound control changes reaches live view at once.

The command control applies its bound setting directly, with no stock picker
closing afterward, so these guides catch a change that is saved but not yet
rendered (a recalled custom setting once stayed invisible until Q closed)."""
from tools.walkthroughs.input_settings import drange_address
from tools.walkthroughs.target import stock_setting_row
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.live_view import live_look
from .controls import (CARD, _choose, _command, _label, _option, _ready,
                       expect_live_view_change)

PICTURE_ACTIONS = ('film_simulation', 'white_balance', 'highlight', 'shadow', 'stillcolor',
                   'drange', 'select_recipe')


def _set_drange_baseline(camera, guide):
    """Set DR200 through stock's shooting menu so the bound step reaches DR400."""
    from tools.walkthroughs.navigation import select_value

    item = (ref(menu='dynamic_range_page__dynamic_range_stock_item')
            if 'dynamic_range_page__dynamic_range_stock_item' in camera.symbols else
            stock_setting_row('ui_shooting_menu_node', 'UI_SETP_DRANGE', firmware=camera.catalog.firmware_id))
    with guide.step('Set DYNAMIC RANGE to DR200'):
        camera.open_menu_item(item)
        select_value(camera, 2)
        camera.press('menu')
        camera.return_to_shooting()
        assert camera.word(drange_address(camera)) == 2


def _guide(name):
    option = _option(name)

    @card_files(CARD)
    @walkthrough(f'Command control: {_label(option)} reaches live view', role='test',
                 feature='unlocked_controls')
    def changed(camera, guide):
        _choose(camera, guide, 'bindings_row_command_control', option)
        camera.return_to_shooting()
        if name == 'drange':
            _set_drange_baseline(camera, guide)
        _ready(camera, 'recipes_recall_value' if name == 'select_recipe' else None)
        if name == 'select_recipe':
            # BASE and C1 can share a look; measure the C1 -> C2 recall.
            recall = camera.symbols['recipes_recall_value']
            _command(camera, lambda: camera.word(recall) == 0)
            from .controls import _wait_recipes
            _wait_recipes(camera)
        before = live_look(camera)
        setting_before = camera.word(drange_address(camera)) if name == 'drange' else None
        applied = camera.word('fujimod_binding_actions_applied')
        with guide.step(f'Press the command control right: live view shows the new {_label(option)}'):
            _command(camera, lambda: camera.word('fujimod_binding_actions_applied') == applied + 1)
            expect_live_view_change(camera, before, _label(option), setting_before=setting_before,
                                    setting_expected=3 if name == 'drange' else None)
    changed.__name__ = name
    changed.walkthrough_factory = True
    return changed


for _name in PICTURE_ACTIONS:
    globals()[_name] = _guide(_name)


def _picker_guide(name):
    """The stock picker path, for comparison with a directly applied setting."""
    option = _option(name)

    @card_files(CARD)
    @walkthrough(f'Q picker: {_label(option)} reaches live view', role='test', feature='unlocked_controls')
    def picker(camera, guide):
        from .heroes_unlocked import _next_picker_value
        _choose(camera, guide, 'bindings_row_quick_menu_button', option)
        camera.return_to_shooting()
        _set_drange_baseline(camera, guide)
        before = live_look(camera)
        setting_before = camera.word(drange_address(camera))
        with guide.step(f'Press Q to open the {_label(option)} picker'):
            camera.open_function_picker(camera.symbols['x70_qfn_fn_view'], 'quick_menu_button')
        with guide.step(f'Choose the next {_label(option)}'):
            _next_picker_value(camera)
        camera.press('menu')
        camera.return_to_shooting()
        with guide.step(f'Live view shows the new {_label(option)}'):
            expect_live_view_change(camera, before, f'the {_label(option)} picker',
                                    setting_before=setting_before, setting_expected=3)
    picker.__name__ = 'picker_' + name
    picker.walkthrough_factory = True
    return picker


for _name in ('film_simulation', 'white_balance', 'drange'):
    globals()['picker_' + _name] = _picker_guide(_name)
