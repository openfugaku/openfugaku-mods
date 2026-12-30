"""Every film choice in the selected body's three native Film Simulation BKT slots."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs

from tools.walkthroughs.films.catalog import CARD_FILES, catalog, selected_photo_dimensions, target_builtins
from tools.walkthroughs.films.photo import assert_still_photo_pixels
from tools.walkthroughs.films.observe import live_frame
from tools.walkthroughs.films.choices import expected_recipe
from tools.walkthroughs.films.selection import picker
from tools.walkthroughs.navigation import select_value
from tools.bringup.reference_inputs import firmware_document
from .prepared import CARD_FILMS, films_ready
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.films.catalog import CARD_LOADER


def _bracket_values(camera):
    return tuple(camera.word(picker(camera, f'film_bracket_{n}_picker')['value_address'])
                 for n in range(1, 4))


def _native_drive_catalog(camera, stock, target):
    """True when the open DRIVE menu is stock's tree or a native clone of it.

    Software ND replaces menu_tree_roots[0x80] with a cloned stock root and
    cloned leaves, then inserts its own category. The stock pointer identities
    no longer apply, so validate the clone by its menu identity and the target
    row's key, child, parent and native setting.
    """
    menu = camera.menu()
    required = target['parent']
    if menu['parent_pointer'] == required:
        return True
    target_row = next((row for row in stock.nodes[required]['rows']
                       if row['child'] == target['pointer']), None)
    if target_row is None:
        return False
    parent = menu['parent_pointer']
    if not parent:
        return False
    expected = stock.nodes[required]
    layout = stock.layout
    fields = layout.fields
    def field(address, name):
        return camera.word(address + fields[name])
    if (field(parent, 'menu_id') != expected['code']
            or field(parent, 'type_code') != expected['kind']):
        return False
    rows = field(parent, 'item_array')
    for index in range(16):
        row = rows + index * layout.row_size
        key = camera.word(row + layout.row_key)
        if key == layout.sentinel:
            return False
        if key == target_row['key']:
            child = camera.word(row + layout.row_child)
            return bool(child) and (field(child, 'parent_pointer') == parent
                and field(child, 'setting_id') == target['setting'])
    return False


def _drive_bracketing(camera, guide):
    stock = camera._menu_references().stock
    facts = firmware_document(camera.catalog.entry, root=camera.catalog.root)['facts']
    setting = facts['menu_setting_names']['value']['UI_SETP_FSIM_BKT']
    target, = (node for node in stock.nodes.values() if node['setting'] == setting)
    camera.return_to_shooting()
    camera.press('drive', navigation=True)
    if camera.menu().get('owner') == 'focalized-ui':
        return _focalized_drive_bracketing(camera, guide, stock, target)
    # DRIVE keeps the selected category's child as the current descriptor.
    # LEFT focuses the category column; DOWN then switches child descriptors.
    if camera.menu()['parent_pointer']:
        with guide.step('Press LEFT to choose a drive mode'):
            pass
        camera.press('left', navigation=True)
    required = target['parent']
    assert _native_drive_catalog(camera, stock, target), (
        'Physical DRIVE did not open the required native catalog', hex(required), camera.menu())
    with guide.step('Choose FILM SIMULATION BKT'):
        camera.until('down', lambda menu: menu['setting_id'] == setting, 16)
    camera.press('right', navigation=True)
    assert camera.menu()['setting_id'] == setting
    with guide.step('Press MENU/OK to apply'):
        assert camera.menu()['selected_item']['value'] == 0
    camera.press('menu')
    camera.return_to_shooting()
    with guide.step('Confirm the committed drive mode'):
        camera.press('drive', navigation=True)
        assert camera.menu()['setting_id'] == setting
    camera.return_to_shooting()


def _focalized_drive_bracketing(camera, guide, stock, target):
    """Focalized UI owns DRIVE (X70 1.10): its list keys each drive mode by
    the stock DRIVE row whose child is that mode's setting."""
    key, = (row['key'] for row in stock.nodes[target['parent']]['rows']
            if row['child'] == target['pointer'])
    with guide.step('Choose FILM SIMULATION BKT'):
        select_value(camera, key)
    with guide.step('Press MENU/OK to apply'):
        camera.press('menu')
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                          'DRIVE applies FILM SIMULATION BKT and closes', seconds=6, track_frames=False)
    camera.return_to_shooting()
    with guide.step('Confirm the committed drive mode'):
        camera.press('drive', navigation=True)
        assert camera.focalized_ui_menu.observed(camera.board).picker_current == key
    camera.return_to_shooting()


def _choose_bracket(camera, guide, slot, index):
    native = picker(camera, f'film_bracket_{slot + 1}_picker')
    parent = camera._menu_references().stock.reference(native['parent'])
    bracket_setting = ref(menu=parent.menu, key=native['key'], via=parent.via)
    film = catalog(camera).films[index]
    with guide.step(t'Choose {bracket_setting.path()}'):
        camera.select_menu_item(bracket_setting)
    camera.open_menu_item(bracket_setting)
    assert camera.menu()['pointer'] == native['node']
    assert camera.menu()['setting_id'] == native['setting']
    with guide.step(f'Choose {film.label}'):
        select_value(camera, film.key)
        assert camera.menu()['selected_item']['value'] == film.key
    camera.press('menu')


def _show_bracket_photo(camera, guide, photo, film_index, number):
    film = catalog(camera).films[film_index]
    dimensions = selected_photo_dimensions(camera)
    playback = camera.enter_playback(photo)
    with guide.step(f'View bracket photograph {number}: {film.label}'):
        assert playback['path'] == photo['path']
        assert tuple(playback['dimensions']) == dimensions
        assert playback['decoder'] and playback['resize'] and playback['main']
        assert_still_photo_pixels(camera,photo,expected_recipe(camera,film_index),
                                 start_index=number-1,selected=film.value)
    if number == 3:
        information = camera.show_photo_information()
        with guide.step(f'View bracket photograph {number} information'):
            assert information['path'] == photo['path']
            assert tuple(information['dimensions']) == dimensions
            assert information['info_display'] is True
    camera.half_press_shutter()
    camera.return_to_shooting()


@card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@still_capture_inputs
@walkthrough('Prepare Film Simulation BKT', start_from=films_ready)
def bracket_ready(camera, guide):
    _drive_bracketing(camera, guide)
    camera.prepare_still_capture()
    # Distinct baseline films let the photographs prove each slot's order.
    for slot in range(3):
        _choose_bracket(camera, guide, slot, slot)
        camera.return_to_shooting()
    with guide.step('View the initial bracket films'):
        assert _bracket_values(camera) == tuple(film.value for film in catalog(camera).builtins[:3])


def _bracket_guide(slot, first, card):
    owner = f'film_bracket_{slot + 1}_picker'
    @card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @still_capture_inputs
    @walkthrough(f'Film {slot + 1} BKT choice {first+1} ({"card" if card else "builtin"})',
                 start_from=bracket_ready)
    def bracket_films(camera, guide):
        entries = catalog(camera).films
        indices = [len(catalog(camera).builtins)+first if card else first]
        if first == 0 and not card:
            _choose_bracket(camera, guide, slot, 1)
            camera.return_to_shooting()
        for index in indices:
            film = entries[index]
            _choose_bracket(camera, guide, slot, index)
            def verify_result(camera, guide):
                camera.return_to_shooting()
                values = _bracket_values(camera)
                with guide.step(f'View FILM {slot + 1}: {film.label} in shooting'):
                    assert values[slot] == film.value
                    frame = live_frame(camera)
                    assert frame['width'] > 0 and frame['height'] > 0
                capture = camera.take_photo(expected_count=3, hold_seconds=3)
                photos = capture['photos']
                assert len(photos) == 3, 'One native Film BKT shutter must produce three new JPEGs'
                assert len({photo['path'] for photo in photos}) == 3
                # Review newest first, following native playback order.
                for number in range(3, 0, -1):
                    photo, value = photos[number-1], values[number-1]
                    film_index = next(i for i, candidate in enumerate(catalog(camera).films) if candidate.value == value)
                    _show_bracket_photo(camera, guide, photo, film_index, number)
                assert _bracket_values(camera) == values
            camera.verify_option(owner, index, verify_result)
    bracket_films.__name__ = f'film_{slot + 1}_{"card" if card else "builtin"}_{first+1:02}'
    return needs_linked(CARD_LOADER)(bracket_films) if card else bracket_films


for _slot in range(3):
    for _card in (False, True):
        for _first in range(len(CARD_FILMS) if _card else len(target_builtins())):
            _guide = _bracket_guide(_slot, _first, _card)
            globals()[_guide.__name__] = _guide
del _guide
