"""Film Editor: all seven native canvas screens and durable edit workflows."""
from tools.walkthroughs.fixtures import card_files as _film_visibility_fixture
from tools.walkthroughs.films.selection import selected_film
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import has_capability
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.menu_frames import no_stock_menu_frames

from tools.walkthroughs.films.catalog import CARD_FILES, EDITOR_FILES
from tools.walkthroughs.films.effects import photo_workflow
from tools.walkthroughs.films.observe import (assert_recipe_applied, assert_saved_recipe,
                       canvas_screen, choose_editor_row, editor, loaded_ids,
                       memory, wait, wait_editor, wait_loaded)


film_editor = ref(menu='film_editor_item')


@card_files({**EDITOR_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Open EDIT/SAVE FILM SIMULATION')
def film_list(camera, guide):
    wait_loaded(camera, range(200, 215))
    camera.set_focus_mode('mf')
    if has_capability(camera, 'interchangeable_lens'):
        # Without a lens stock drops the shutter half-press (the shutter guides
        # need it live) and every exposure: declare the lensless fixture once.
        camera.prepare_still_capture()
    with guide.step(t'Choose {film_editor.path()}'):
        camera.select_menu_item(film_editor)
    # This action mounts its live-view host and leaves the menu as BACK does;
    # it does not open an ordinary menu-node page. No stock menu frame shows
    # on the way to its film list.
    with no_stock_menu_frames(camera, 'Opening EDIT/SAVE FILM SIMULATION'):
        camera.press('right', navigation=True)
        wait_editor(camera, 1, 0)
    with guide.step('Choose a film'):
        assert canvas_screen(camera) == 1
        assert loaded_ids(camera) == tuple(range(200, 215))


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Edit a card film', start_from=film_list)
def film_home(camera, guide):
    with guide.step('Choose Desert 01'):
        choose_editor_row(camera, 1, 0)
    camera.press('menu')
    wait_editor(camera, 2, 0)
    with guide.step('Desert 01'):
        state = editor(camera)
        assert state['id'] == 200 and state['slot'] == 0
        assert state['dirty'] == 0
        assert_recipe_applied(camera, state['recipe'])


def _open_panel(camera, guide, row, title):
    with guide.step(f'Choose {title}'):
        choose_editor_row(camera, 2, row)
    camera.press('menu')
    wait_editor(camera, row + 3, 0)


def _change_control(camera, guide, screen, row, label, key='right'):
    with guide.step(f'Choose {label}'):
        choose_editor_row(camera, screen, row)
    previous = editor(camera)['recipe']
    camera.press(key)
    wait_editor(camera, screen, row)
    with guide.step(label):
        current = editor(camera)
        assert current['recipe'] != previous, f'{label} did not change the working recipe'
        assert current['dirty'] == 1
        assert_recipe_applied(camera, current['recipe'])


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Fine-tune every film control', start_from=film_home)
def fine_controls(camera, guide):
    _open_panel(camera, guide, 0, 'TONE CURVE')
    for row in range(10):
        # The white endpoint begins at its upper bound on a neutral curve.
        _change_control(camera, guide, 3, row, f'Tone handle {row + 1}',
                        'left' if row == 9 else 'right')
    _finish_control_panel(camera, guide, 0)


def _finish_control_panel(camera, guide, row):
    camera.press('back', navigation=True)
    wait_editor(camera, 2, row)
    camera.press('back', navigation=True)
    wait_editor(camera, 7, 0)
    with guide.step('SAVE CHANGES?'):
        assert editor(camera)['dirty'] == 1
        assert canvas_screen(camera) == 7


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Adjust every film color cell', start_from=film_home)
def fine_controls_color_matrix(camera, guide):
    _open_panel(camera, guide, 1, 'COLOUR')
    for row in range(9):
        before = editor(camera)['recipe']['matrix']
        _change_control(camera, guide, 4, row, f'Color cell {row // 3 + 1}, {row % 3 + 1}')
        after = editor(camera)['recipe']['matrix']
        assert [sum(after[i:i+3]) for i in (0, 3, 6)] == [sum(before[i:i+3]) for i in (0, 3, 6)]
    _finish_control_panel(camera, guide, 1)


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Adjust film saturation and hue', start_from=film_home)
def fine_controls_saturation_hue(camera, guide):
    _open_panel(camera, guide, 2, 'SATURATION / HUE')
    for row, label in enumerate(('Saturation', 'Hue')):
        _change_control(camera, guide, 5, row, label)
    _finish_control_panel(camera, guide, 2)


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Adjust every film brightness band control', start_from=film_home)
def fine_controls_brightness_bands(camera, guide):
    _open_panel(camera, guide, 3, 'SATURATION BY BRIGHTNESS')
    for row in range(14):
        label = (f'Band {row + 1} boost' if row < 5 else
                 f'Band {row - 4} saturation' if row < 10 else f'Brightness edge {row - 9}')
        _change_control(camera, guide, 6, row, label)
    _finish_control_panel(camera, guide, 3)


def _change_tone(camera, guide):
    _open_panel(camera, guide, 0, 'TONE CURVE')
    _change_control(camera, guide, 3, 5, 'Tone handle 6')
    camera.press('back', navigation=True)
    wait_editor(camera, 2, 0)
    return editor(camera)['recipe']


def _exit_choice(camera, guide, row, label):
    camera.press('back', navigation=True)
    wait_editor(camera, 7)
    with guide.step(f'Choose {label}'):
        choose_editor_row(camera, 7, row)
    camera.press('menu')


@still_capture_inputs
@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Save a film', start_from=film_home)
def save_film(camera, guide):
    before = camera.card_file('FUJIMOD/FILMS/200.JSN')
    expected = _change_tone(camera, guide)
    _exit_choice(camera, guide, 0, 'SAVE')
    wait_editor(camera, 1)
    with guide.step('View the saved film'):
        saved = camera.card_file('FUJIMOD/FILMS/200.JSN')
        assert saved != before
        assert_saved_recipe(camera, saved, expected)
        assert loaded_ids(camera) == tuple(range(200, 215))
    camera.press('back', navigation=True)
    photo_workflow(camera, guide, value=200, label='the saved Desert 01', expected_recipe=expected)


@still_capture_inputs
@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Save a film as new', start_from=film_home)
def save_as_new(camera, guide):
    original = camera.card_file('FUJIMOD/FILMS/200.JSN')
    expected = _change_tone(camera, guide)
    _exit_choice(camera, guide, 1, 'SAVE AS NEW')
    wait_editor(camera, 1)
    wait_loaded(camera, range(200, 216))
    with guide.step('View the new film'):
        assert camera.card_file('FUJIMOD/FILMS/200.JSN') == original
        assert_saved_recipe(camera, camera.card_file('FUJIMOD/FILMS/215DESER.JSN'), expected)
        assert selected_film(camera) == 215
    camera.press('back', navigation=True)
    photo_workflow(camera, guide, value=215, label='the new Desert 01', expected_recipe=expected)


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Discard film changes', start_from=film_home)
def discard_changes(camera, guide):
    original = camera.card_file('FUJIMOD/FILMS/200.JSN')
    expected = editor(camera)['recipe']
    _change_tone(camera, guide)
    _exit_choice(camera, guide, 2, 'DISCARD')
    wait_editor(camera, 1)
    with guide.step('View the original film'):
        assert camera.card_file('FUJIMOD/FILMS/200.JSN') == original
        assert loaded_ids(camera) == tuple(range(200, 215))
        assert_recipe_applied(camera, expected)
    camera.press('back', navigation=True)
    with guide.step('View the original film in shooting'):
        assert camera.card_file('FUJIMOD/FILMS/200.JSN') == original
        assert_recipe_applied(camera, expected)


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Keep editing a film', start_from=film_home)
def keep_editing(camera, guide):
    expected = _change_tone(camera, guide)
    _exit_choice(camera, guide, 3, 'KEEP EDITING')
    wait_editor(camera, 2, 0)
    with guide.step('Continue editing'):
        state = editor(camera)
        assert state['dirty'] == 1 and state['recipe'] == expected
        assert_recipe_applied(camera, expected)


@still_capture_inputs
@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Create a new film', start_from=film_list)
def new_film(camera, guide):
    previous = selected_film(camera)
    with guide.step('Choose NEW FILM'):
        choose_editor_row(camera, 1, 15)
    camera.press('menu')
    wait_editor(camera, 2, 0)
    with guide.step('Edit the new film'):
        state = editor(camera)
        assert state['id'] == 215 and state['slot'] == -1 and state['dirty'] == 1
    expected = _change_tone(camera, guide)
    _exit_choice(camera, guide, 0, 'SAVE')
    wait_editor(camera, 1)
    wait_loaded(camera, range(200, 216))
    with guide.step('View the saved new film'):
        assert_saved_recipe(camera, camera.card_file('FUJIMOD/FILMS/215CUSTO.JSN'), expected)
        assert selected_film(camera) == 215
    camera.press('back', navigation=True)
    photo_workflow(camera, guide, value=215, label='Custom', expected_recipe=expected)


@card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('A full film catalog')
def full_catalog(camera, guide):
    wait_loaded(camera, range(200, 216))
    with guide.step(t'Choose {film_editor.path()}'):
        camera.select_menu_item(film_editor)
    camera.press('right', navigation=True)
    wait_editor(camera, 1)
    with guide.step('Choose NEW FILM'):
        choose_editor_row(camera, 1, 16)
    camera.press('menu')
    # Native notice remains over LIST and must be illustrated while visible.
    with guide.step('NO FREE NUMBER (200-215)'):
        assert editor(camera)['message'] == 3
        assert canvas_screen(camera) == 1
        assert loaded_ids(camera) == tuple(range(200, 216))
        assert all(camera.card_file(path) == data for path, data in CARD_FILES.items())
