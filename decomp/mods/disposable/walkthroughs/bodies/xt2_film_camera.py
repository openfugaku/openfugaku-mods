"""X-T2: DISPOSABLE on SHOOTING SETTING, and what opens from it.

A shutter half-press leaves each of them for the shooting view, and MENU then opens the stock list again.
Stock closes a menu by the menu key its table carries: with another body's I.Q. key the X-T2 closed the
menu's node and left a list without labels on the screen."""
from fujimod.walkthroughs import ref, walkthrough

DISPOSABLE = ref(menu='disposable_item')
# struct roll's words (roll.h).
SIZE, LEFT, WIND = 0, 2, 12


def labels(camera):
    return [text for _, text in sorted(camera.native_menu_labels().items())]


def roll(camera, word):
    return camera.word(camera.symbols['disposable'] + 4 * word)


def open_page(camera, *expected):
    """Opens the page and checks its rows; RECIPE is there when RECIPES is installed."""
    camera.open_menu_item(DISPOSABLE)
    assert [caption for caption in labels(camera) if caption != 'RECIPE'] == list(expected), labels(camera)


def leave(camera, guide, level):
    with guide.step('Half-press the shutter'):
        camera.half_press_shutter()
        camera.wait_until(lambda: not camera.menu_active() and camera.display_level() == level,
                          'the shooting view after the half-press', seconds=5)
    with guide.step('MENU opens SHOOTING SETTING'):
        camera.press('menu')
        captions = labels(camera)
        assert {'SELF-TIMER', 'DISPOSABLE'} <= set(captions) and all(captions), captions
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.display_level() == level, 'the shooting view after DISP/BACK', seconds=5)


@walkthrough('Half-press on DISPOSABLE', role='test')
def disposable_page(camera, guide):
    level = camera.display_level()
    with guide.step('DISPOSABLE'):
        open_page(camera, 'ROLL', 'START NEW ROLL', 'WIND')
    leave(camera, guide, level)


@walkthrough('Half-press on the ROLL choices', role='test')
def roll_choices(camera, guide):
    level = camera.display_level()
    open_page(camera, 'ROLL', 'START NEW ROLL', 'WIND')
    camera.select_native_menu_label('ROLL')
    with guide.step('ROLL'):
        camera.press('menu')
        assert labels(camera) == ['OFF', '12', '24', '27', '36', '72'], labels(camera)
    leave(camera, guide, level)


@walkthrough('Half-press on END ROLL & RESET', role='test')
def end_roll(camera, guide):
    level = camera.display_level()
    open_page(camera, 'ROLL', 'START NEW ROLL', 'WIND')
    camera.select_native_menu_label('START NEW ROLL')
    camera.press('menu')
    camera.wait_until(lambda: roll(camera, LEFT) == 24, 'a new roll of 24 with ROLL OFF', seconds=5)
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.display_level() == level, 'the shooting view of a new roll', seconds=5)
    with guide.step('DISPOSABLE during a roll'):
        open_page(camera, 'ROLL', 'START NEW ROLL', 'END ROLL & RESET', 'WIND')
    camera.select_native_menu_label('END ROLL & RESET')
    with guide.step('END ROLL & RESET asks first'):
        camera.press('menu')
        assert labels(camera) == ['CANCEL', 'OK'], labels(camera)
    leave(camera, guide, level)


@walkthrough('Go back from DISPOSABLE', role='test')
def back_to_list(camera, guide):
    for key in ('left', 'back'):
        open_page(camera, 'ROLL', 'START NEW ROLL', 'WIND')
        camera.press(key)
        with guide.step(f'{key.upper()} returns to SHOOTING SETTING'):
            assert {'SELF-TIMER', 'DISPOSABLE'} <= set(labels(camera)), labels(camera)


@walkthrough('Choose every ROLL size and both WIND values', role='test')
def every_option(camera, guide):
    sizes = (('12', 12), ('24', 24), ('27', 27), ('36', 36), ('72', 72), ('OFF', 0))
    for caption, word, options in (('ROLL', SIZE, sizes), ('WIND', WIND, (('ON', 1), ('OFF', 0)))):
        for label, value in options:
            open_page(camera, 'ROLL', 'START NEW ROLL', 'WIND')
            camera.select_native_menu_label(caption)
            camera.press('menu')
            camera.select_native_menu_label(label)
            camera.press('menu')
            with guide.step(f'{caption} {label}'):
                assert roll(camera, word) == value, (caption, roll(camera, word))
            camera.return_to_shooting()
            assert roll(camera, LEFT) == 0
