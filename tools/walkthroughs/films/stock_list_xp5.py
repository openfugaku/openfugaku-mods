"""The stock FILM SIMULATION list of an XP5 body, opened and walked with the physical keys.

A guide names the body's FILM SIMULATION setting (`film_settings` in its mod target,
`decomp/mods/targets/<firmware>.json`); `menu()` reports the open list's node and cursor."""
import json
from pathlib import Path

from tools.walkthroughs.target import firmware_id

TARGETS = Path(__file__).resolve().parents[3] / 'decomp/mods/targets'
LIST_TYPE = 3  # a stock value list node


def film_setting():
    """The FILM SIMULATION setting of the firmware being walked, or None for a body without the field or
    outside a walkthrough's firmware context (a catalog discovers guides without one)."""
    try:
        firmware = firmware_id()
    except ValueError:
        return None
    path = TARGETS / f'{firmware}.json'
    settings = json.loads(path.read_text()).get('film_settings') if path.exists() else None
    return settings[0] if settings else None


def tap(camera, control):
    camera.set_input(control, 'pressed', edge=True)
    camera.set_input(control, 'released', edge=False)
    camera.settle(700_000_000)


def _word(camera, address):
    return int.from_bytes(bytes(camera.board.read_memory(address, 4, 0)), 'little')


def _opens(camera, setting, item):
    child = (item or {}).get('child_pointer', 0)
    return bool(child) and _word(camera, child + 4) == LIST_TYPE and _word(camera, child + 8) == setting


def open_menu(camera):
    """MENU, again if the REC screen did not take it yet (walkthrough.json observation.menu)."""
    for _ in range(3):
        tap(camera, 'menu_ok_button')
        if camera.menu()['pointer']:
            return
        camera.settle(1_000_000_000)
    raise AssertionError('MENU did not open the stock menu')


def open_film_list(camera, guide, setting):
    """Open the stock FILM SIMULATION list from the REC screen; returns its `menu()`."""
    with guide.step('Open MENU'):
        camera.return_to_shooting()
        camera.settle(1_000_000_000)
        open_menu(camera)
    if not _opens(camera, setting, camera.menu()['selected_item']):
        with guide.step('Move to the IMAGE QUALITY SETTING tab'):
            if not any(_opens(camera, setting, row) for row in camera.menu()['raw_items']):
                tap(camera, 'focus_stick.left')
                camera.until('up', lambda menu: menu['cursor'] == 0, limit=10)
                tap(camera, 'focus_stick.right')
        with guide.step('Move to FILM SIMULATION'):
            # The tab reopens on the row it was left on, which can be below FILM SIMULATION.
            camera.until('up', lambda menu: menu['cursor'] == 0, limit=40)
            camera.until('down', lambda menu: _opens(camera, setting, menu['selected_item']), limit=30)
    with guide.step('Open FILM SIMULATION'):
        tap(camera, 'focus_stick.right')
    menu = camera.menu()
    assert menu['type_code'] == LIST_TYPE and menu['setting_id'] == setting, (hex(menu['pointer']), menu['setting_id'])
    return menu


def reachable(camera):
    """The films the open list's cursor reaches with DOWN, from where it stands until the list wraps."""
    seen, path = [], []
    for _ in range(64):
        menu = camera.menu()
        value = menu['selected_item']['value'] if menu['selected_item'] else None
        path.append((menu['cursor'], value))
        if value in seen:
            return seen
        seen.append(value)
        camera.press('down', navigation=True)
    raise AssertionError(f'the FILM SIMULATION list did not wrap: {path}')
