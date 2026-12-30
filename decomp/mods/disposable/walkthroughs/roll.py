"""A roll through native input: choose ROLL and RECIPE, START NEW ROLL, shoot to
zero with PLAYBACK locked, then unlocked; the roll survives a power cycle and
its recipe stays applied. A roll is paused and resumed, ended from the menu,
and wound on between pictures.

The cards carry "test_roll": 2, so a roll takes two exposures instead of 24
(the setting is read, never written). Everything else is native input. Each
guide stays inside the 60-CPU-second limit, so the roll is a chain of them.
"""
from tools.walkthroughs.card_json import card_json
from io import BytesIO
import json
from pathlib import Path

from decomp.mods.recipes.import_recipe import file_document
from tools.walkthroughs.films.selection import selected_film
from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.drive import select_burst_drive, select_single_drive
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.photos import saved_photos

ROLL = 'disposable_roll_item'
RECIPE = 'disposable_recipe_item'
START = ref(menu='disposable_start_item')
RESUME = ref(menu='disposable_resume_item')
END = ref(menu='disposable_end_item')
END_CANCEL = ref(menu='disposable_end_cancel_item')
END_OK = ref(menu='disposable_end_ok_item')
WIND = 'disposable_wind_item'
SIZES = (('OFF', 0), ('12', 12), ('24', 24), ('27', 27), ('36', 36), ('72', 72))
# keys.h's notices.
BLOCKED, COMPLETE, PAUSED, WIND_FILM, SINGLE_ONLY = 1, 2, 3, 4, 5
# struct roll's words (roll.h).
FIELDS = dict(size=0, slot=1, left=2, test_size=3, wind=12, paused=24, unwound=25)
UI_MODE_REC, UI_MODE_PLAY = 3, 4
CLASSIC_CHROME = 13
# Recipe slots C1..C7, each a different film; C4 is the Classic Chrome recipe.
FILMS = ('Velvia', 'Astia', 'Pro Neg. Hi', 'Classic Chrome', 'Pro Neg. Std', 'Monochrome STD', 'Provia')
# The native film codes of FILMS: C7 is Provia, the default, so its guide follows C6.
FILM_CODES = (3, 1, 12, 13, 11, 7, 0)
# lib/stock-display/exr2/notes' layout (720x480 LCD pixels) and font.
ASSETS = Path(__file__).resolve().parents[2] / 'lib/stock-display/exr2/notes/assets'
WHITE = (250, 250, 250)
PAD, GLYPH_HEIGHT, NOTICE_TOP, COUNTER_RIGHT, COUNTER_TOP = 6, 21, 96, 664, 52
TICKS_PER_SECOND = 12_000_000


def _recipes():
    files = {}
    for index, film in enumerate(FILMS):
        files[f'FUJIMOD/RECIPES/REC{index:05d}.JSN'] = json.dumps(file_document({
            'v': 1, 'name': 'Kodachrome 64' if index == 3 else f'Recipe {index + 1:02d}',
            'author': 'Walkthrough fixture', 'description': f'Card recipe {index + 1:02d}',
            'film_simulation': film, 'iso': 400, 'dynamic_range': 'dr100', 'white_balance': 'auto',
            'white_balance_red': 0, 'white_balance_blue': 0, 'highlight': 0, 'shadow': 0,
            'color': 0, 'sharpness': 0, 'high_iso_nr': 0}), separators=(',', ':')).encode('ascii')
    return files


def _card(**disposable):
    files = _recipes()
    slots = {f'c{slot}': f'REC{slot - 1:05d}.JSN' for slot in range(1, 8)}
    slots['active'] = 0  # BASE
    files['FUJIMOD/SETTINGS.JSN'] = json.dumps(
        {'recipes': slots, 'disposable': dict(test_roll=2, **disposable)}).encode('ascii')
    return files


def _word(camera, field):
    return camera.word(camera.symbols['disposable'] + 4 * FIELDS[field])


def _mode(camera):
    return camera.render_probe()['ui_mode']


def _saved(camera):
    """The saved roll, with the fields the file leaves out when they are 0."""
    media = CardFiles.for_board(camera.board)
    try:
        tree = media.tree()
        if not tree:
            return {}
        document = card_json(media.read('FUJIMOD/SETTINGS.JSN', revision=tree['revision']))
        saved = document.get('disposable')
        return dict(recipe=0, wind=0, paused=0, unwound=0) | saved if saved else {}
    except (KeyError, FileNotFoundError, ValueError):
        return {}


def _film(camera):
    # The stock film picker's value, located per body (X70 ui_input_settings+0x8c, X100T +0x88).
    return selected_film(camera)


def _wait_recipes(camera):
    camera.wait_until(lambda: camera.word(camera.symbols['recipes_status'] + 4) == 1 and
                      not camera.word(camera.symbols['recipes_status']) and camera.render_probe()['ui_idle'],
                      'recipe catalog ready', seconds=60)


def _choose_size(camera, guide, size, verify=None):
    index = [value for _, value in SIZES].index(size)
    apply_menu_choice(camera, guide, ROLL, index, SIZES[index][0])
    assert _word(camera, 'size') == size, _word(camera, 'size')
    if verify:
        camera.verify_option(ROLL, index, verify)


def _roll_started(size):
    def verify(camera, guide):
        _start(camera, guide, 2)
        with guide.step(f'The {size} exposure roll is in progress'):
            assert _word(camera, 'left') == 2 and _word(camera, 'size') == size
            assert camera.word('disposable_notice') == 0
        camera.wait_until(lambda: _saved(camera).get('roll') == size, 'the roll saved', seconds=30)
    return verify


def _choose_recipe(camera, guide, slot, verify=None):
    apply_menu_choice(camera, guide, RECIPE, slot, 'NONE' if slot == 0 else f'C{slot}')
    assert _word(camera, 'slot') == slot
    if verify:
        camera.verify_option(RECIPE, slot, verify)


def _recipe_applied(slot, size=27):
    def verify(camera, guide):
        before = _film(camera)
        _start(camera, guide, 2)
        expected = FILM_CODES[slot - 1] if slot else before
        camera.wait_until(lambda: _film(camera) == expected, 'the roll recipe applied', seconds=30)
        with guide.step('NONE leaves the film alone' if slot == 0 else f'C{slot} {FILMS[slot - 1]} is applied for the roll'):
            assert _film(camera) == expected and _word(camera, 'slot') == slot
            assert _word(camera, 'left') == 2 and _word(camera, 'size') == size
        camera.wait_until(lambda: _saved(camera).get('recipe') == slot, 'the roll saved', seconds=30)
    return verify


def _start(camera, guide, expected_left, *, before_shooting=None):
    with guide.step(t'Choose {START.path()}'):
        camera.select_menu_item(START)
    camera.press('menu')
    # The roll starts once its recipe is applied, which can first ask to save
    # the changes to CURRENT.
    if before_shooting is not None:
        before_shooting()
    camera.wait_until(lambda: _word(camera, 'left') == expected_left, 'a new roll', seconds=10)
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'shooting display idle', seconds=10)


def _pixels(camera):
    import numpy as np
    from PIL import Image
    pixels = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'))
    assert pixels.shape == (480, 720, 3), pixels.shape
    return pixels


def _font():
    import numpy as np
    from PIL import Image
    metrics = card_json((ASSETS / 'glyphs.json').read_text())
    return np.asarray(Image.open(ASSETS / 'glyphs.png').convert('RGBA')), {g['ch']: g for g in metrics['glyphs']}


def _assert_plate(pixels, text, x, y):
    """text in white at (x, y) on a solid dark plate: every glyph pixel is the
    font's, and every other pixel of the plate is dark (no stripes, no stray
    glyph sheet, no scene showing through)."""
    import numpy as np
    atlas, glyphs = _font()
    width = sum(glyphs[ch]['advance'] for ch in text)
    left, top = x - PAD, y - PAD // 2
    ink = np.zeros((GLYPH_HEIGHT + PAD, width + 2 * PAD), bool)
    cursor = PAD
    for ch in text:
        glyph = glyphs[ch]
        mask = atlas[:, glyph['x']:glyph['x'] + glyph['width'], 3] > 250
        if mask.any():
            drawn = pixels[y:y + GLYPH_HEIGHT, x + cursor - PAD:x + cursor - PAD + glyph['width']]
            agreement = (np.abs(drawn.astype(int) - np.array(WHITE)).max(axis=2) < 8)[mask]
            assert agreement.size and float(agreement.mean()) > .95, ('Wrong glyph', text, ch, float(agreement.mean()))
            ink[PAD // 2:PAD // 2 + GLYPH_HEIGHT, cursor:cursor + glyph['width']] |= mask
        cursor += glyph['advance']
    plate = pixels[top:top + GLYPH_HEIGHT + PAD, left:left + width + 2 * PAD].astype(int)
    # One pixel in from the plate's edge; glyph pixels and their neighbours excluded.
    near_ink = ink.copy()
    near_ink[1:] |= ink[:-1]; near_ink[:-1] |= ink[1:]; near_ink[:, 1:] |= ink[:, :-1]; near_ink[:, :-1] |= ink[:, 1:]
    background = ~near_ink
    background[0, :] = background[-1, :] = background[:, 0] = background[:, -1] = False
    bright = plate.max(axis=2)[background] >= 110
    assert not bright.any(), ('The plate is not solid', text, int(bright.sum()), int(background.sum()))


def _text_width(text):
    return sum(_font()[1][ch]['advance'] for ch in text)


def _notice_text(kind, left):
    return {BLOCKED: f'ROLL IN PROGRESS: {left} LEFT', COMPLETE: 'ROLL COMPLETE', PAUSED: f'ROLL PAUSED: {left} LEFT',
            WIND_FILM: 'WIND FILM: TURN DIAL', SINGLE_ONLY: 'WIND: SINGLE FRAME ONLY'}[kind]


def _assert_screen(camera, notice=None):
    """The shooting display shows the counter (while exposures are left) and
    the notice, each cleanly on its plate; retried over a few frames."""
    deadline = camera.board.virtual_ticks + 2 * TICKS_PER_SECOND
    while True:
        try:
            pixels = _pixels(camera)
            left = _word(camera, 'left')
            if left > 0 and _word(camera, 'size') and not _word(camera, 'paused'):
                count = str(left) + (' WIND' if _word(camera, 'unwound') else '')
                _assert_plate(pixels, count, COUNTER_RIGHT - _text_width(count), COUNTER_TOP)
            if notice is not None:
                text = _notice_text(notice, left)
                _assert_plate(pixels, text, (720 - _text_width(text)) // 2, NOTICE_TOP)
            return
        except AssertionError:
            if camera.board.virtual_ticks >= deadline:
                raise
            camera.advance(100_000)


def _press_play(camera, guide, title):
    if 'play' in camera.catalog.data['inputs']['bindings']:
        camera.press('play')
    else:
        camera.tap_physical('playback_button')
    camera.wait_until(lambda: camera.word('disposable_blocked') >= 1, 'PLAYBACK refused', seconds=10)
    _notice(camera, guide, BLOCKED, title)


def _notice(camera, guide, kind, title):
    camera.wait_until(lambda: camera.word('disposable_notice_drawn') == kind and camera.render_probe()['ui_idle'],
                      'the notice drawn', seconds=10)
    with guide.step(title):
        assert _mode(camera) == UI_MODE_REC, _mode(camera)
        assert camera.word('disposable_notice') == kind
        _assert_screen(camera, kind)


def _refused_press(camera, guide, kind, title):
    """A full press the roll takes: no picture, and the notice says why."""
    refused, shots, left = camera.word('disposable_wind_blocked'), camera.word('disposable_shots'), _word(camera, 'left')
    photos = len(saved_photos(camera.board, strict=True))
    stage = camera._shutter_stages()
    stage('half_press')
    try:
        stage('full_press')
        camera.wait_until(lambda: camera.word('disposable_wind_blocked') == refused + 1, 'the press refused', seconds=5)
    finally:
        stage('released')
    _notice(camera, guide, kind, title)
    assert camera.word('disposable_shots') == shots and _word(camera, 'left') == left
    assert len(saved_photos(camera.board, strict=True)) == photos


def _pause(camera, guide):
    with guide.step('Hold DISP/BACK'):
        camera.hold_key('back', 1.2)
    camera.wait_until(lambda: _word(camera, 'paused') == 1, 'the roll paused', seconds=5)


@card_files(_card())
@walkthrough('Choose a 24 exposure roll and start it')
def started(camera, guide):
    manual_focus(camera, guide)
    _choose_size(camera, guide, 24, _roll_started(24))
    with guide.step('The counter shows the exposures left'):
        assert _word(camera, 'left') == 2 and _word(camera, 'size') == 24
        assert camera.word('disposable_notice') == 0
        _assert_screen(camera)


@walkthrough('PLAYBACK is refused in the middle of a roll', start_from=started)
def shot_one(camera, guide):
    camera.take_photo()
    camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'shooting display idle', seconds=10)
    with guide.step('One exposure used'):
        assert _word(camera, 'left') == 1
    _press_play(camera, guide, 'PLAYBACK is refused while the roll is in progress')
    camera.wait_until(lambda: camera.word('disposable_notice') == 0, 'notice gone', seconds=10)


@walkthrough('The last exposure completes the roll', start_from=shot_one)
def complete(camera, guide):
    camera.take_photo()
    camera.wait_until(lambda: camera.word('disposable_notice_drawn') == COMPLETE and camera.render_probe()['ui_idle'],
                      'ROLL COMPLETE drawn', seconds=10)
    with guide.step('ROLL COMPLETE'):
        assert _word(camera, 'left') == 0 and _mode(camera) == UI_MODE_REC
        _assert_screen(camera, COMPLETE)
    camera.wait_until(lambda: _saved(camera).get('left') == 0, 'the finished roll saved', seconds=30)


@walkthrough('PLAYBACK works after the roll', start_from=complete)
def unlocked(camera, guide):
    photo = list(saved_photos(camera.board, strict=True).values())[-1]
    camera.enter_playback(photo)
    with guide.step('PLAYBACK shows the last photograph'):
        assert _mode(camera) == UI_MODE_PLAY
        assert camera.word('disposable_blocked') == 1


@walkthrough('A roll in progress survives a power cycle', start_from=shot_one)
def persistence(camera, guide):
    camera.wait_until(lambda: _saved(camera).get('left') == 1, 'the roll saved mid-roll', seconds=30)
    assert _saved(camera)['roll'] == 24
    with guide.fixture('POWER off and cold boot with the same card and NAND'):
        camera.power_cycle()
    camera.wait_until(lambda: _word(camera, 'left') == 1, 'the roll restored', seconds=60)
    with guide.step('The roll continues at 1 left'):
        assert _word(camera, 'size') == 24
    _press_play(camera, guide, 'PLAYBACK is still refused after power on')


@card_files(_card())
@walkthrough('Choose a 27 exposure roll')
def recipe_started(camera, guide):
    manual_focus(camera, guide)
    _wait_recipes(camera)
    assert _film(camera) == 0
    _choose_size(camera, guide, 27, _roll_started(27))


@walkthrough('Start a roll with recipe C1', start_from=recipe_started)
def recipe_c1(camera, guide):
    _choose_recipe(camera, guide, 1, _recipe_applied(1))


@walkthrough('Start a roll with recipe C2', start_from=recipe_c1)
def recipe_c2(camera, guide):
    _choose_recipe(camera, guide, 2, _recipe_applied(2))


@walkthrough('Start a roll with recipe C3', start_from=recipe_c2)
def recipe_c3(camera, guide):
    _choose_recipe(camera, guide, 3, _recipe_applied(3))


@walkthrough('Start a roll with recipe C4', start_from=recipe_c3)
def recipe_c4(camera, guide):
    _choose_recipe(camera, guide, 4, _recipe_applied(4))


@walkthrough('Start a roll with recipe C5', start_from=recipe_c4)
def recipe_c5(camera, guide):
    _choose_recipe(camera, guide, 5, _recipe_applied(5))


@walkthrough('Start a roll with recipe C6', start_from=recipe_c5)
def recipe_c6(camera, guide):
    _choose_recipe(camera, guide, 6, _recipe_applied(6))


@walkthrough('Start a roll with recipe C7', start_from=recipe_c6)
def recipe_c7(camera, guide):
    _choose_recipe(camera, guide, 7, _recipe_applied(7))


@walkthrough('Choose no recipe for the roll', start_from=recipe_c7)
def recipe_none(camera, guide):
    # NONE is the default, so its commit follows a recipe; the film C7 set stays.
    _choose_recipe(camera, guide, 0, _recipe_applied(0))
    assert _film(camera) == FILM_CODES[6]


def _size_guide(size):
    @card_files(_card())
    @walkthrough(f'Choose a {size} exposure roll')
    def selected(camera, guide):
        manual_focus(camera, guide)
        _choose_size(camera, guide, size, _roll_started(size))
    selected.walkthrough_factory = True
    return selected


roll_12 = _size_guide(12)
roll_72 = _size_guide(72)


@card_files(_card())
@walkthrough('Choose a 36 exposure roll')
def roll_36(camera, guide):
    manual_focus(camera, guide)
    _choose_size(camera, guide, 36, _roll_started(36))


@card_files(_card(roll=24, left=2))
@walkthrough('Choose OFF to end a roll in progress')
def roll_off(camera, guide):
    manual_focus(camera, guide)
    camera.wait_until(lambda: _word(camera, 'left') == 2 and _word(camera, 'size') == 24,
                      'the roll restored', seconds=60)

    def verify(camera, guide):
        camera.press('menu')
        camera.return_to_shooting()
        camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'shooting display idle', seconds=10)
        camera.wait_until(lambda: _word(camera, 'left') == 0, 'the roll ended with the menu closed', seconds=5)
        with guide.step('The counter is gone and the roll has ended'):
            assert _word(camera, 'left') == 0 and _word(camera, 'size') == 0
        camera.take_photo()
        camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'shooting display idle', seconds=10)
        with guide.step('A photograph does not count against the ended roll'):
            assert _word(camera, 'left') == 0
        camera.wait_until(lambda: _saved(camera).get('roll') == 0 and _saved(camera).get('left') == 0,
                          'the ended roll saved', seconds=30)
    _choose_size(camera, guide, 0)
    camera.verify_option(ROLL, 0, verify)


@card_files(_card(roll=24, recipe=4, left=2))
@walkthrough('A roll in progress applies its recipe at power on')
def recipe_resumed(camera, guide):
    # recipes.active is BASE on this card: only the roll can select C4.
    camera.wait_until(lambda: _film(camera) == CLASSIC_CHROME, 'the roll recipe applied', seconds=90)
    with guide.step('C4 Classic Chrome returns with the roll'):
        assert _word(camera, 'left') == 2 and _film(camera) == CLASSIC_CHROME


@card_files(_card(roll=36, left=36))
@walkthrough('PLAYBACK at the start of a 36 exposure roll shows the whole notice')
def play_notice(camera, guide):
    # The widest notice and a two-digit counter: ROLL IN PROGRESS: 36 LEFT.
    camera.wait_until(lambda: _word(camera, 'left') == 36 and _word(camera, 'size') == 36,
                      'the roll restored', seconds=60)
    camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'shooting display idle', seconds=10)
    with guide.step('The counter reads 36 below the stock top row'):
        _assert_screen(camera)
    _press_play(camera, guide, 'ROLL IN PROGRESS: 36 LEFT, every letter on its plate')


@card_files(_card(roll=24, left=1))
@walkthrough('The last exposure of a restored roll shows ROLL COMPLETE')
def complete_notice(camera, guide):
    camera.wait_until(lambda: _word(camera, 'left') == 1 and _word(camera, 'size') == 24,
                      'the roll restored', seconds=60)
    manual_focus(camera, guide)
    camera.take_photo()
    camera.wait_until(lambda: camera.word('disposable_notice_drawn') == COMPLETE and camera.render_probe()['ui_idle'],
                      'ROLL COMPLETE drawn', seconds=10)
    with guide.step('ROLL COMPLETE on its plate, and the counter is gone'):
        assert _word(camera, 'left') == 0 and _mode(camera) == UI_MODE_REC
        _assert_screen(camera, COMPLETE)


def _boot_press(camera, guide):
    """Turn POWER off and on, pressing PLAYBACK after screen on while the
    card's roll is still unread. Returns the roll word seen at the press.

    The guide body runs after boot has reached REC; on a body whose strict
    boot waits for late init, the card's roll is already decoded by then
    (X100T: first read at 1.75 s, REC later). Press during the cold boot
    instead, as lock.c's play_filter takes the key while the roll is unknown.
    """
    from emulator.testbed.contact_inputs import ContactInputs
    from tools.raw_exposure.remote import connect_controls
    from emulator.viewer.native_menu import TICKS_PER_SECOND

    address = camera.symbols['disposable']
    screen_on = camera.symbols.get('x70mod_boot_screen_on_done')
    state = dict(start=None, press=None, release=None, actuator=None, left=None, screen_cleared=False)

    def word(board, offset):
        return int.from_bytes(bytes(board.read_memory(address + offset, 4, 0)), 'little')

    def progress(board):
        if state['start'] is None:
            state['start'] = board.virtual_ticks
        seconds = (board.virtual_ticks - state['start']) / TICKS_PER_SECOND
        if state['press'] is None:
            if screen_on:
                # The boot word holds stale RAM until the boot clears it; wait
                # for the clear, then for FM_BootScreenOn.
                marker = int.from_bytes(bytes(board.read_memory(screen_on, 4, 0)), 'little')
                state['screen_cleared'] = state['screen_cleared'] or marker == 0
                ready = state['screen_cleared'] and marker != 0
            else:
                ready = seconds >= 1.0
            if ready and word(board, 8) == 0:
                state['left'] = word(board, 8)
                state['press'] = seconds
                contacts = ContactInputs(board, driver=connect_controls(board),
                                         ready=lambda *a: True, advance=lambda ticks: None)
                state['actuator'] = contacts._actuator('playback_button')['id']
                board.native.contact_input(state['actuator'], None, False)
        elif state['release'] is None and seconds >= state['press'] + 0.12:
            state['release'] = seconds
            board.native.contact_input(state['actuator'], None, True)

    with guide.fixture('Turn POWER off and on, pressing PLAYBACK before the roll is read from the card'):
        camera.power_cycle(on_progress=progress)
    if state['release'] is None and state['actuator'] is not None:
        camera.board.native.contact_input(state['actuator'], None, True)
    return state


@card_files(_card(roll=24, left=2))
@walkthrough('PLAYBACK is refused on the first press after power on')
def play_at_power_on(camera, guide):
    with guide.step('Press PLAYBACK before the roll is read from the card'):
        state = _boot_press(camera, guide)
    camera.wait_until(lambda: _word(camera, 'left') == 2, 'the roll restored', seconds=60)
    with guide.step('PLAYBACK did not open'):
        assert state['left'] == 0, state
        assert _mode(camera) == UI_MODE_REC, _mode(camera)
    _press_play(camera, guide, 'PLAYBACK is refused once the roll is read')


@card_files(_card())
@walkthrough('START NEW ROLL with ROLL OFF starts 24 exposures')
def start_off(camera, guide):
    assert _word(camera, 'size') == 0
    _start(camera, guide, 2)
    with guide.step('A 24 exposure roll is in progress'):
        assert _word(camera, 'size') == 24
        _assert_screen(camera)


@card_files(_card(roll=24, left=12))
@walkthrough('Hold DISP/BACK to leave the roll, then resume it')
def pause_and_resume(camera, guide):
    camera.wait_until(lambda: _word(camera, 'left') == 12, 'the roll restored', seconds=60)
    manual_focus(camera, guide)
    _pause(camera, guide)
    _notice(camera, guide, PAUSED, 'ROLL PAUSED, and the counter is gone')
    photo = camera.take_photo()
    camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'shooting display idle', seconds=10)
    with guide.step('A photograph does not count while the roll is paused'):
        assert _word(camera, 'left') == 12
    camera.enter_playback(photo)
    with guide.step('PLAYBACK opens while the roll is paused'):
        assert _mode(camera) == UI_MODE_PLAY
    camera.return_to_shooting()
    camera.wait_until(lambda: _saved(camera).get('paused') == 1, 'the paused roll saved', seconds=30)
    with guide.step(t'Choose {RESUME.path()}'):
        camera.select_menu_item(RESUME)
    camera.press('menu')
    camera.wait_until(lambda: _word(camera, 'paused') == 0, 'the roll resumed', seconds=10)
    camera.return_to_shooting()
    with guide.step('The roll continues at 12 left'):
        assert _word(camera, 'left') == 12
        _assert_screen(camera)
    _press_play(camera, guide, 'PLAYBACK is refused again')


@card_files(_card(roll=24, left=12))
@walkthrough('END ROLL & RESET asks before it ends the roll')
def end_roll(camera, guide):
    camera.wait_until(lambda: _word(camera, 'left') == 12, 'the roll restored', seconds=60)
    for answer, left in ((END_CANCEL, 12), (END_OK, 0)):
        camera.open_menu_item(END)
        with guide.step(t'Choose {answer.path()}'):
            camera.select_menu_item(answer)
        camera.press('menu')
        camera.wait_until(lambda left=left: _word(camera, 'left') == left, 'the answer taken', seconds=10)
        camera.return_to_shooting()
        with guide.step('The roll goes on' if left else 'The roll has ended'):
            assert _word(camera, 'left') == left and _word(camera, 'size') == 24
            _assert_screen(camera)
    camera.wait_until(lambda: _saved(camera).get('left') == 0, 'the ended roll saved', seconds=30)


@card_files(_card(roll=24, left=12))
@walkthrough('WIND makes the next picture wait for the command dial')
def wind_on(camera, guide):
    camera.wait_until(lambda: _word(camera, 'left') == 12, 'the roll restored', seconds=60)
    manual_focus(camera, guide)

    def verify(camera, guide):
        camera.return_to_shooting()
        camera.take_photo()
        camera.wait_until(lambda: _word(camera, 'unwound') == 1 and camera.render_probe()['ui_idle'],
                          'the film to wind', seconds=15)
        with guide.step('The counter reads WIND'):
            assert _word(camera, 'left') == 11
            _assert_screen(camera)
        _refused_press(camera, guide, WIND_FILM, 'WIND FILM: TURN DIAL')
        with guide.step('Turn the rear command dial three clicks'):
            for _ in range(3):
                camera.dial(1)
        camera.wait_until(lambda: _word(camera, 'unwound') == 0, 'the film wound', seconds=5)
        camera.take_photo()
        camera.wait_until(lambda: _word(camera, 'left') == 10, 'the next exposure counted', seconds=15)
        camera.wait_until(lambda: _saved(camera).get('wind') == 1 and _saved(camera).get('unwound') == 1,
                          'WIND and the film to wind saved', seconds=30)
    apply_menu_choice(camera, guide, WIND, 1, 'ON')
    assert _word(camera, 'wind') == 1
    camera.verify_option(WIND, 1, verify)


@card_files(_card(roll=24, left=11, wind=1, unwound=1))
@walkthrough('WIND OFF takes the next picture at once')
def wind_off(camera, guide):
    camera.wait_until(lambda: _word(camera, 'left') == 11 and _word(camera, 'unwound') == 1, 'the roll restored',
                      seconds=60)
    manual_focus(camera, guide)

    def verify(camera, guide):
        camera.return_to_shooting()
        for left in (10, 9):
            camera.take_photo()
            camera.wait_until(lambda left=left: _word(camera, 'left') == left, 'the exposure counted', seconds=15)
        with guide.step('Two pictures without winding'):
            assert _word(camera, 'unwound') == 0
            _assert_screen(camera)
    apply_menu_choice(camera, guide, WIND, 0, 'OFF')
    assert _word(camera, 'wind') == 0
    camera.verify_option(WIND, 0, verify)


@card_files(_card(roll=24, left=12, wind=1))
@walkthrough('WIND refuses a burst')
def wind_burst(camera, guide):
    camera.wait_until(lambda: _word(camera, 'left') == 12, 'the roll restored', seconds=60)
    manual_focus(camera, guide)
    select_burst_drive(camera, guide)
    _refused_press(camera, guide, SINGLE_ONLY, 'WIND: SINGLE FRAME ONLY')
    select_single_drive(camera, guide)
    camera.take_photo()
    camera.wait_until(lambda: _word(camera, 'left') == 11, 'the single picture counted', seconds=15)
