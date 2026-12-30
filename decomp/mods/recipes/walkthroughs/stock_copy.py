"""A C slot whose file is missing, damaged or of an unsupported version gives
the camera's own C slot, through Q, Fn and the setting's page."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.card_json import card_json
from tools.walkthroughs.menu_frames import gl_menu_style, gl_shown
from tools.walkthroughs.fixtures import UnreadableRecipe, card_files, replacement_card
from tools.walkthroughs.stock_settings import fields
from tools.walkthroughs.text_entry import shown_texts

from ._fixtures import document, files, filename
from ._helpers import (assign_fn, assigned_file, back_to_root, choose_list_row, choose_row, confirm_replace, current_file,
                       mapping, open_favorite, open_library_list, open_q, open_root, page_action, shooting_film, status, wait_card)
from .recall_repeat import live


RECALL = 'recipes_recall'
FOLDER = 'FUJIMOD/CSETTING/'
MISSING, DAMAGED, GOOD, UNSUPPORTED = 1, 2, 3, 4      # C2, C3, C4, C5
NAMES = {MISSING: 'missing', DAMAGED: 'damaged', UNSUPPORTED: 'of an unsupported version'}
# What C4's file sets, and what the camera's own C slots hold until a setting
# is moved into them: (film, WHITE BALANCE, SHARPNESS).
RECIPE = (13, 'daylight', -1)
CAMERA = (0, 'auto', 0)
# Recipe 08, moved to C3 so that the camera's own C3 differs from the others.
MOVED = (1, 'shade', 1)


def _file(index, **settings):
    return json.dumps(document(index, **settings), separators=(',', ':')).encode('ascii')


def _card():
    card = files(7)
    del card[FOLDER + filename(MISSING)]
    card[FOLDER + filename(DAMAGED)] = UnreadableRecipe(_file(DAMAGED)[:60])
    card[FOLDER + filename(UNSUPPORTED)] = UnreadableRecipe(
        json.dumps({**document(UNSUPPORTED), 'schema_version': 99}).encode('ascii'))
    card[FOLDER + filename(GOOD)] = _file(GOOD, white_balance='daylight', sharpness=-1)
    settings = card_json(card['FUJIMOD/SETTINGS.JSN'])
    # No CURRENT, so the first choice already loads a setting.
    del settings['recipes']['current']
    settings['recipes'].update(stock_imported=True, names=[
        dict(file=filename(index), name=document(index)['name']) for index in range(7)])
    card['FUJIMOD/SETTINGS.JSN'] = json.dumps(settings).encode('ascii')
    return card


CARD = _card()
FIRST_CARD = files(8)
FIRST_CARD[FOLDER + filename(7)] = _file(7, film_simulation='Astia', white_balance='shade', sharpness=1)


def in_effect(camera):
    """The film, and what the engine uses for WHITE BALANCE and SHARPNESS where the body's
    layout names them (the X-E2's does not); the film alone tells the three sets apart."""
    film = shooting_film(camera)
    if 'white_balance' not in fields(camera.catalog.firmware_id):
        return next((known for known in (RECIPE, CAMERA, MOVED) if known[0] == film), (film,))
    settings = live(camera)
    return film, settings['white_balance'], settings['sharpness']


def ready(camera):
    """The SD card is idle. wait_card also refuses the FILE ERROR these guides expect."""
    def idle():
        current = status(camera)
        return current['ready'] and not current['busy'] and camera.render_probe()['ui_idle']
    camera.wait_until(idle, 'SD card idle', seconds=60)


def file_error(camera):
    camera.wait_until(lambda: any('FILE ERROR' in text for text in shown_texts(camera)), 'FILE ERROR shown', seconds=5)


def file_error_dialog(camera):
    """The menu's dialog. Stock's text objects can still hold an earlier FILE ERROR."""
    texts = gl_shown if gl_menu_style(camera) else shown_texts
    camera.wait_until(lambda: any('FILE ERROR' in text for text in texts(camera)), 'FILE ERROR dialog', seconds=10)


def camera_slot_in_use(camera, guide, index, own):
    with guide.step(f'The camera\'s own C{index + 1} is in use; its file is {NAMES[index]}'):
        # The file is read before the camera's own slot takes its place.
        camera.wait_until(lambda: (status(camera)['current'], status(camera)['active']) == (-1, index + 1),
                          'the choice applied', seconds=20)
        ready(camera)
        assert in_effect(camera) == own, (index, in_effect(camera), own)
        assert current_file(camera) == ''
        assert status(camera)['active'] == index + 1, status(camera)
        assert assigned_file(camera, index + 1) == filename(index)


def recipe_in_use(camera, guide):
    with guide.step('C4\'s recipe is in use'):
        camera.wait_until(lambda: current_file(camera) == filename(GOOD), 'the choice applied', seconds=20)
        ready(camera)
        assert in_effect(camera) == RECIPE, in_effect(camera)
        assert current_file(camera) == filename(GOOD)


def q_shows(camera, guide, index, values):
    open_q(camera, guide)
    with guide.step(f'Preview C{index + 1}'):
        for _ in range(8):
            if camera.q_preview(RECALL) == index:
                break
            camera.dial(1)
        assert camera.q_preview(RECALL) == index
        camera.wait_until(lambda: in_effect(camera) == values, f'C{index + 1} previewed', seconds=5)


def q_choose(camera, guide, index, values):
    q_shows(camera, guide, index, values)
    camera.half_press_shutter()
    if index != GOOD:
        with guide.step('FILE ERROR says that the file was not used'):
            file_error(camera)
    camera.return_to_shooting()


@card_files(FIRST_CARD)
@walkthrough('Q: a C slot without a usable file gives the camera\'s own')
def q_stock_copy(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=8)
    open_root(camera, guide)
    open_library_list(camera, guide)
    with guide.step('Open Recipe 08'):
        choose_list_row(camera, 0)
        camera.press('menu')
    page_action(camera, guide, 'recipes_setting_move_a')
    with guide.step('Choose C3, which also writes the camera\'s own C3'):
        choose_row(camera, 3)
    camera.press('menu')
    confirm_replace(camera, guide, 3)
    wait_card(camera)
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, insert an SD card with damaged and missing files and turn it on'):
        camera.power_cycle(card_medium=replacement_card(camera, CARD), card_present=True)
    camera.set_focus_mode('mf')
    ready(camera)
    before = camera.card_file(FOLDER + filename(DAMAGED))
    q_choose(camera, guide, GOOD, RECIPE)
    recipe_in_use(camera, guide)
    q_shows(camera, guide, DAMAGED, MOVED)
    camera.press('back')
    camera.return_to_shooting()
    recipe_in_use(camera, guide)
    for index, own in ((MISSING, CAMERA), (UNSUPPORTED, CAMERA), (DAMAGED, MOVED)):
        q_choose(camera, guide, index, own)
        camera_slot_in_use(camera, guide, index, own)
        if index == MISSING:
            q_choose(camera, guide, GOOD, RECIPE)
            recipe_in_use(camera, guide)
    with guide.step('The SD card keeps the damaged file and its slot'):
        camera.wait_until(lambda: mapping(camera)['recipes'].get('active') == DAMAGED + 1, 'C3 saved', seconds=20)
        assert mapping(camera)['recipes']['c3'] == filename(DAMAGED)
        assert mapping(camera)['recipes'].get('current', '') == ''
        assert camera.card_file(FOLDER + filename(DAMAGED)) == before
    with guide.fixture('Turn POWER off and on'):
        camera.power_cycle()
    camera.set_focus_mode('mf')
    camera_slot_in_use(camera, guide, DAMAGED, MOVED)


@card_files(CARD)
@walkthrough('Fn: a C slot without a usable file gives the camera\'s own')
def fn_stock_copy(camera, guide):
    camera.set_focus_mode('mf')
    ready(camera)
    assign_fn(camera, guide)
    for index in (MISSING, DAMAGED, GOOD, UNSUPPORTED, GOOD):
        values = RECIPE if index == GOOD else CAMERA
        camera.press('fn')
        with guide.step(f'Preview C{index + 1}'):
            camera.until('up', lambda menu: camera.word(camera.symbols['recipes_recall_preview']) == index, 10)
            camera.wait_until(lambda: in_effect(camera) == values, f'C{index + 1} previewed', seconds=5)
        camera.press('menu')
        if index == GOOD:
            recipe_in_use(camera, guide)
        else:
            with guide.step('FILE ERROR on the shooting screen says that the file was not used'):
                file_error(camera)
                assert camera.shooting_display() and not camera.menu_is_open()
            camera_slot_in_use(camera, guide, index, CAMERA)
            assert camera.shooting_display() and not camera.menu_is_open()


@card_files(CARD)
@walkthrough('SELECT AS CURRENT on a damaged C slot gives the camera\'s own')
def menu_stock_copy(camera, guide):
    camera.set_focus_mode('mf')
    ready(camera)
    q_choose(camera, guide, GOOD, RECIPE)
    recipe_in_use(camera, guide)
    for index in (DAMAGED, UNSUPPORTED):
        open_root(camera, guide)
        open_favorite(camera, guide, index + 1)
        ready(camera)
        page_action(camera, guide, 'recipes_setting_select')
        with guide.step('FILE ERROR says that the file was not used'):
            file_error_dialog(camera)
        camera.press('back')
        camera_slot_in_use(camera, guide, index, CAMERA)
        back_to_root(camera)
        camera.return_to_shooting()
        q_choose(camera, guide, GOOD, RECIPE)
        recipe_in_use(camera, guide)
