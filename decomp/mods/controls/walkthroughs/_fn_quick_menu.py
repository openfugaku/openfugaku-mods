"""FUNCTION (Fn) SETTING offers QUICK MENU: the button opens Q's own menu.

A plain button's second press closes the menu, as Q's does. A selector button
opens it only while shooting: inside the menu it still moves the cursor.
"""
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from ._key_redirect import QUICK_MENU, SETTINGS, _menu_active, _settle, physical, tap_effect

FN_BUTTONS = ref(menu='ui_qfn_fn_buttons_node')


def _direction(menu, key):
    keys = [row['value'] for row in menu['raw_items']]
    start, target = keys.index(menu['selected_item']['value']), keys.index(key)
    if menu['wraps_navigation']:
        return 'up' if (start - target) % len(keys) < (target - start) % len(keys) else 'down'
    return 'up' if target < start else 'down'


def assign(camera, guide, row):
    """Give the button of the list's row `row` the function QUICK MENU."""
    camera.return_to_shooting()
    with guide.step('Choose FUNCTION (Fn) SETTING'):
        camera.select_menu_item(FN_BUTTONS)
    camera.open_menu_item(FN_BUTTONS)
    camera.until('down', lambda menu: menu['selected_item']['value'] == row,
                 len(camera.menu()['raw_items']))
    camera.press('right', navigation=True)
    key = camera.assignment_key('quick_menu', fn=True)
    menu = camera.menu()
    with guide.step('Choose QUICK MENU'):
        camera.until(_direction(menu, key), lambda now: now['selected_item']['value'] == key,
                     len(menu['raw_items']))
    camera.press('menu')
    camera.return_to_shooting()


def function_guide(module, name, button, row, *, selector=False):
    """The guide for the button the remote calls `button`, row `row` of the
    Fn list, collected as one of `module`."""
    @card_files({SETTINGS: json.dumps({'menu': {'style': 'stock'}}).encode('ascii')})
    @walkthrough(name + ' has the function QUICK MENU')
    def guide_function(camera, guide):
        stock = tap_effect(camera, guide, physical(camera, QUICK_MENU), 'Q')
        assign(camera, guide, row)
        shooting = camera.menu()['menu_id']
        with guide.step('Press ' + name):
            camera.press(button)
            camera.wait_until(lambda: camera.menu()['menu_id'] != shooting, 'the menu')
            opened = camera.menu()['menu_id']
        assert opened == stock, (hex(stock), hex(opened))
        _settle(camera, 0.25)
        before = camera.menu()['pointer'], camera.menu()['selected_item']
        with guide.step('Press ' + name + ' again'):
            camera.press(button)
            if selector:
                _settle(camera, 0.5)
                assert _menu_active(camera), 'The selector button closed the menu'
                now = camera.menu()['pointer'], camera.menu()['selected_item']
                assert now != before, ('The selector button did not move the cursor', before)
            else:
                camera.wait_until(lambda: not _menu_active(camera), name + ' closing the menu')
        camera.return_to_shooting()
    guide_function.__name__ = 'function_button' if not selector else 'selector_button'
    guide_function.walkthrough_factory = True
    guide_function.walkthrough_module = module
    return guide_function
