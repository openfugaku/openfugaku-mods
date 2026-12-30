"""Website outcomes with real roll lengths and seven valid pinned settings.

The short-roll diagnostics in roll.py are separate. These guides never use
test_roll or represent a two-exposure diagnostic as a 24-exposure roll.
"""
from tools.walkthroughs.card_json import card_json
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.heroes import observe_options, scenario

from decomp.mods.recipes.walkthroughs._fixtures import FILMS, WRITABLE_CARD, filename
from decomp.mods.recipes.walkthroughs._helpers import current_file, saved_current, wait_card
from . import roll

SD_FILES = dict(WRITABLE_CARD)
_settings = card_json(SD_FILES['FUJIMOD/SETTINGS.JSN'])
_settings['disposable'] = dict(roll=0, recipe=0, left=0)
SD_FILES['FUJIMOD/SETTINGS.JSN'] = json.dumps(_settings).encode('ascii')
ROLL_ORDER = (12, 24, 27, 36, 72, 0)
RECIPE_ORDER = (*range(1, 8), 0)


def _ready(camera, guide):
    camera.prepare_still_capture()
    roll.manual_focus(camera, guide)
    wait_card(camera, count=7)
    assert roll._word(camera, 'test_size') == 0
    assert roll._word(camera, 'left') == 0


def _saved(camera, size, slot, left):
    camera.wait_until(
        lambda: all(roll._saved(camera).get(key) == value
                    for key, value in (('roll', size), ('recipe', slot), ('left', left))),
        'the full roll state saved', seconds=30)


def _start_with_recipe(camera, guide, size, expected_file, expected_film):
    def applied():
        return current_file(camera) == expected_file and roll._film(camera) == expected_film

    def review():
        if camera.focalized_ui_menu is None:
            return None  # no Focalized UI (X100T): stock applies without a save review
        modal = camera.focalized_ui_menu.modal(camera.board)
        if modal and modal.dialog and bytes(modal.title.utf8).startswith(b'Save Changes To '):
            return modal
        return None

    def finish_selection():
        outcome = camera.wait_until(lambda: 'applied' if applied() else 'review' if review() else None,
                                    'the new roll recipe or its save review', seconds=15)
        if outcome == 'review':
            with guide.step('Choose Discard to apply the new roll recipe'):
                camera.press_and_wait('down', lambda: (modal := review()) is not None and modal.focus == 1,
                                      'Discard focused in the save review')
            camera.press_and_wait('menu', applied, 'the reviewed roll recipe applied', seconds=15)

    roll._start(camera, guide, size, before_shooting=finish_selection)
    assert applied()


def _blocked(camera, guide):
    before = camera.word('disposable_blocked')
    roll._press_play(camera, guide, 'PLAYBACK stays locked while the roll is in progress')
    camera.wait_until(lambda: camera.word('disposable_blocked') > before,
                      'this PLAYBACK press refused', seconds=10)
    assert camera.word('disposable_blocked') > before


@still_capture_inputs
@card_files(SD_FILES)
@walkthrough('Choose every roll size, then end the roll with OFF', feature='disposable',
             role='hero', hero=ref(menu=roll.ROLL))
def roll_sizes(camera, guide):
    _ready(camera, guide)
    with guide.step('Take a photograph before starting a roll'):
        photo = camera.take_photo()
    for size in ROLL_ORDER:
        def verify(camera, guide):
            if size:
                roll._start(camera, guide, size)
                with guide.step(f'The new roll starts with {size} exposures left'):
                    assert roll._word(camera, 'left') == size
                    assert roll._word(camera, 'size') == size
                    roll._assert_screen(camera)
                _blocked(camera, guide)
            else:
                camera.return_to_shooting()
                camera.wait_until(lambda: roll._word(camera, 'left') == 0, 'the roll ended', seconds=5)
                with guide.step('OFF ends the roll and unlocks the saved photograph'):
                    assert roll._word(camera, 'left') == roll._word(camera, 'size') == 0
                    playback = camera.enter_playback(photo)
                    assert playback['path'] == photo['path']
                    assert tuple(playback['dimensions']) == tuple(photo['dimensions'])
                camera.half_press_shutter()
                camera.return_to_shooting()
            _saved(camera, size, 0, size)
        roll._choose_size(camera, guide, size, verify)


@still_capture_inputs
@card_files(SD_FILES)
@walkthrough('Start a real roll with each pinned recipe and with NONE', feature='disposable',
             role='hero', hero=ref(menu=roll.RECIPE))
def recipes(camera, guide):
    _ready(camera, guide)
    roll._choose_size(camera, guide, 24)
    reference = ref(menu=roll.RECIPE)
    camera.select_menu_item(reference)
    camera.open_menu_item(reference)
    with guide.step('NONE and all seven real pinned settings are available'):
        observe_options(camera, guide, 'disposable/disposable_recipe_item')
        menu = camera.menu()
        # Stock's hidden failed-lookup header (X70_MOD_VALUE_BLANK) is no choice.
        rows = [(row['value'], status) for row, status in zip(menu['raw_items'], menu['item_statuses'])
                if row['value'] != 0x7ffffffd]
        assert {value for value, _ in rows} == set(RECIPE_ORDER), rows
        assert not {2, 3}.intersection(status for _, status in rows), menu
    camera.press('back')
    for slot in RECIPE_ORDER:
        previous_film = roll._film(camera)
        previous_current = current_file(camera)

        def verify(camera, guide):
            expected_film = FILMS[slot - 1][1] if slot else previous_film
            expected_current = filename(slot - 1) if slot else previous_current
            _start_with_recipe(camera, guide, 24, expected_current, expected_film)
            camera.wait_until(lambda: saved_current(camera, expected_current),
                              'the roll recipe CURRENT filename saved', seconds=30)
            with guide.step(f'C{slot} is CURRENT for the roll' if slot
                            else 'NONE leaves the previous recipe and film unchanged'):
                assert roll._word(camera, 'slot') == slot
                assert roll._word(camera, 'left') == roll._word(camera, 'size') == 24
                assert roll._film(camera) == expected_film
                assert current_file(camera) == expected_current
                roll._assert_screen(camera)
            _saved(camera, 24, slot, 24)
        roll._choose_recipe(camera, guide, slot, verify)


@still_capture_inputs
@card_files(SD_FILES)
@walkthrough('START NEW ROLL applies the size and recipe and counts a photograph',
             feature='disposable', role='hero', hero=ref(menu='disposable_start_item'))
def start_new_roll(camera, guide):
    _ready(camera, guide)
    roll._choose_size(camera, guide, 24)
    roll._choose_recipe(camera, guide, 4)
    with scenario(guide, 'start-real-roll'):
        _start_with_recipe(camera, guide, 24, filename(3), FILMS[3][1])
        with guide.step('The new roll has 24 exposures and C4 is CURRENT'):
            assert roll._word(camera, 'left') == 24
            roll._assert_screen(camera)
        with guide.step('Press the shutter once'):
            photo = camera.take_photo()
            assert len(photo['photos']) == 1
        camera.wait_until(lambda: roll._word(camera, 'left') == 23,
                          'one exposure counted', seconds=15)
        with guide.step('The real 24-exposure roll now has 23 left'):
            assert roll._word(camera, 'size') == 24
            assert roll._word(camera, 'slot') == 4
            roll._assert_screen(camera)
        _blocked(camera, guide)
        _saved(camera, 24, 4, 23)
        assert saved_current(camera, filename(3))


def _roll_of_24(camera, guide):
    _ready(camera, guide)
    roll._choose_size(camera, guide, 24)
    roll._start(camera, guide, 24)


@still_capture_inputs
@card_files(SD_FILES)
@walkthrough('Hold DISP/BACK to leave a roll and RESUME ROLL to go on',
             feature='disposable', role='hero', hero=ref(menu='disposable_resume_item'))
def resume_roll(camera, guide):
    _roll_of_24(camera, guide)
    roll._pause(camera, guide)
    roll._notice(camera, guide, roll.PAUSED, 'ROLL PAUSED: 24 LEFT')
    with guide.step(t'Choose {roll.RESUME.path()}'):
        camera.select_menu_item(roll.RESUME)
    camera.press('menu')
    camera.wait_until(lambda: roll._word(camera, 'paused') == 0, 'the roll resumed', seconds=10)
    camera.return_to_shooting()
    with guide.step('The roll goes on with 24 exposures left'):
        assert roll._word(camera, 'left') == 24
        roll._assert_screen(camera)
    _blocked(camera, guide)


@still_capture_inputs
@card_files(SD_FILES)
@walkthrough('END ROLL & RESET ends the roll and unlocks PLAYBACK',
             feature='disposable', role='hero', hero=ref(menu='disposable_end_item'))
def end_roll(camera, guide):
    _ready(camera, guide)
    with guide.step('Take a photograph before starting a roll'):
        photo = camera.take_photo()
    roll._choose_size(camera, guide, 24)
    roll._start(camera, guide, 24)
    _blocked(camera, guide)
    camera.open_menu_item(roll.END)
    with guide.step(t'Choose {roll.END_OK.path()}'):
        camera.select_menu_item(roll.END_OK)
    camera.press('menu')
    camera.wait_until(lambda: roll._word(camera, 'left') == 0, 'the roll ended', seconds=10)
    camera.return_to_shooting()
    with guide.step('PLAYBACK opens the photograph'):
        assert camera.enter_playback(photo)['path'] == photo['path']


@still_capture_inputs
@card_files(SD_FILES)
@walkthrough('WIND the film on with the command dial after each picture',
             feature='disposable', role='hero', hero=ref(menu=roll.WIND))
def wind(camera, guide):
    _roll_of_24(camera, guide)
    for index, label in ((1, 'ON'), (0, 'OFF')):
        def verify(camera, guide):
            camera.return_to_shooting()
            left = roll._word(camera, 'left')
            camera.take_photo()
            camera.wait_until(lambda: roll._word(camera, 'left') == left - 1 and camera.render_probe()['ui_idle'],
                              'one exposure counted', seconds=15)
            assert roll._word(camera, 'unwound') == index
            if index:
                roll._refused_press(camera, guide, roll.WIND_FILM, 'WIND FILM: TURN DIAL')
                with guide.step('Turn the rear command dial three clicks'):
                    for _ in range(3):
                        camera.dial(1)
                camera.wait_until(lambda: roll._word(camera, 'unwound') == 0, 'the film wound', seconds=5)
            with guide.step(f'{left - 1} exposures left'):
                roll._assert_screen(camera)
        roll.apply_menu_choice(camera, guide, roll.WIND, index, label)
        assert roll._word(camera, 'wind') == index
        camera.verify_option(roll.WIND, index, verify)
