"""A button acting as another button: the press reaches stock as that key.

Each guide first records what the other button's own key does in stock, then
chooses it for the button and checks the button now does the same. A lock key
(AE-L, AF-L, AE-L/AF-L) is held: stock changes the input settings block while
it is down and restores it on release. Q is pressed: stock opens its menu.
"""
import json
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from decomp.mods.lib.bindings.gen_catalog import CONTROL_LABELS, key_bindings, key_choices

LABELS = dict(key_bindings())
QUICK_MENU = 'quick_menu_button'
# ui_input_settings words compared; every checked field lies below +0x700.
BLOCK_WORDS = 0x700 // 4
TICKS_PER_SECOND = 12_000_000
# The configured button starts at the last stock action, a few rows above its
# key bindings; every other control keeps its stock function.
START = 'white_balance'
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
HOLD_SECONDS = 0.3


def physical(camera, identifier):
    """The remote's name for a button row's physical contact."""
    bindings = camera.catalog.data['inputs']['bindings']
    press = identifier.removesuffix('_press') + '.press' if identifier.endswith('_press') else None
    for name in (identifier, press, identifier.removesuffix('_button')):
        if name in bindings:
            return name
    return identifier.removesuffix('_press')  # The X70 remote names the control itself.


def key_value(camera, row, keys, key):
    """The row value of a key binding. A button row lists its key bindings
    (`keys`, in key_choices order) after all its other choices."""
    count = camera.inventory.items[camera.symbols['bindings_row_' + row]]['choice_count']
    return count - len(keys) + keys.index(key)


def _block(camera):
    data = camera.board.read_memory(camera.symbols['ui_input_settings'], 4 * BLOCK_WORDS, 0)
    return struct.unpack('<%dI' % BLOCK_WORDS, data)


def _settle(camera, seconds, predicate=lambda: False):
    target = camera.board.virtual_ticks + int(seconds * TICKS_PER_SECOND)
    camera.wait_until(lambda: predicate() or camera.board.virtual_ticks >= target,
                      'input settings settle', seconds=seconds + 1, until_tick=target)


def _hold(camera, name, predicate):
    if name in camera.catalog.data['inputs']['bindings']:
        camera.hold_until(name, lambda *_: predicate())
        return
    with camera.guide.action(), camera._input():
        camera.set_input(name, 'pressed', edge=True)
        try:
            camera.wait_until(predicate, 'held ' + name + ' effect')
        finally:
            camera.set_input(name, 'released', edge=False)


def hold_effect(camera, guide, name, label):
    """The input settings words a held key changes, and their held values."""
    camera.return_to_shooting()
    shooting = camera.menu()['menu_id']
    first = _block(camera)
    _settle(camera, 0.25)
    before = _block(camera)
    volatile = {index for index, (a, b) in enumerate(zip(first, before)) if a != b}
    held = {}
    pressed = []

    def changed():
        # Stock writes a lock's fields over several frames: read them after
        # the key has been held for HOLD_SECONDS.
        now = _block(camera)
        held.clear()
        held.update({index: value for index, (old, value) in enumerate(zip(before, now))
                     if old != value and index not in volatile})
        if held and not pressed:
            pressed.append(camera.board.virtual_ticks)
        return bool(held) and camera.board.virtual_ticks - pressed[0] >= HOLD_SECONDS * TICKS_PER_SECOND
    with guide.step('Hold ' + label):
        _hold(camera, name, changed)
        assert camera.menu()['menu_id'] == shooting, 'The held key opened a menu'
    effect = dict(held)
    with guide.step('Release ' + label):
        camera.wait_until(lambda: all(_block(camera)[index] == before[index] for index in effect),
                          label + ' released')
    return effect


# FOCALIZED_SESSION_CLOSED (focalized-ui/handover.h).
FOCALIZED_SESSION_CLOSED = 0


def _menu_active(camera):
    """A Q menu is open: stock's menu cursor (it keeps its node and menu id
    once closed) or, in the FUJIMOD style, Focalized UI's session."""
    if camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']):
        return True
    return ('Focalized_sessionPhase' in camera.symbols and
            camera.word(camera.symbols['Focalized_sessionPhase']) != FOCALIZED_SESSION_CLOSED)


def tap_effect(camera, guide, name, label):
    """The menu a pressed key opens; a second press closes it."""
    camera.return_to_shooting()
    shooting = camera.menu()['menu_id']
    with guide.step('Press ' + label):
        camera.tap_control(name)
        camera.wait_until(lambda: camera.menu()['menu_id'] != shooting, label + ' menu')
        opened = camera.menu()['menu_id']
    _settle(camera, 0.25)
    with guide.step('Press ' + label + ' again'):
        camera.tap_control(name)
        camera.wait_until(lambda: not _menu_active(camera), label + ' closing the menu')
    return opened


def effect(camera, guide, control, key):
    name, label = physical(camera, control), control.replace('_', ' ').upper()
    if key == QUICK_MENU:
        return tap_effect(camera, guide, name, label)
    return hold_effect(camera, guide, name, label)


def start_files(files, row):
    document = json.loads(files[SETTINGS])
    document['controls']['dial'][row] = {'action': START}
    return {**files, SETTINGS: json.dumps(document).encode('ascii')}


def key_guide(row, keys, key, choose, files, module):
    """Choose `key` for `row` with `choose(camera, guide, row, value, label)`
    and check the row's button does what the key's own button does in stock."""
    item = 'bindings_row_' + row

    @card_files(start_files(files, row))
    @walkthrough(CONTROL_LABELS[row] + ' acts as ' + LABELS[key])
    def guide_function(camera, guide):
        stock = effect(camera, guide, key, key)
        assert stock, 'The stock ' + LABELS[key] + ' key changed nothing observable'
        value = key_value(camera, row, keys, key)
        choose(camera, guide, row, value, 'Choose ' + LABELS[key])

        def verify(camera, guide):
            camera.return_to_shooting()
            acted = effect(camera, guide, row, key)
            assert acted == stock, dict(stock={hex(4 * k): hex(v) for k, v in stock.items()} if isinstance(stock, dict) else stock,
                                        acted={hex(4 * k): hex(v) for k, v in acted.items()} if isinstance(acted, dict) else acted)
        camera.verify_option(item, value, verify)
    guide_function.__name__ = row + '_as_' + key
    guide_function.walkthrough_factory = True
    guide_function.walkthrough_module = module
    return guide_function


def key_guides(rows, choose, files, module):
    """One guide for each key binding a button row of this body offers,
    collected as guides of `module`."""
    pairs = key_choices(rows)
    return {guide.__name__: guide for guide in
            (key_guide(row, [other for owner, other in pairs if owner == row], key, choose, files, module)
             for row, key in pairs)}
