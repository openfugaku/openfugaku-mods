"""SD card films over a sleep, with the same SD card and with another one.

The emulator does not model the wake after POWER on, so the sleep guides send
the two stock storage requests of the power sequence themselves: the device
reset that syscont_register_mode3_callback sends before the camera sleeps, and
the device configuration of syscont_complete_storage_identity after the wake.
"""
from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs import saved_settings
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.films.catalog import CARD_FILES, CARD_LOADER, catalog
from tools.walkthroughs.films.choices import choose_film, expected_recipe
from tools.walkthroughs.films.observe import loaded_ids, wait_loaded
from tools.walkthroughs.films.photo import assert_still_photo_pixels
from tools.walkthroughs.fixtures import card_files, ordinary_still_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice

FILMS = tuple(range(200, 216))
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
JOB_OPERATION, JOB_CLOSING, WRITE_AT = 4, 136, 4     # struct FM_CardioJob
ALL_FILES = {**CARD_FILES, SETTINGS: b'{"films":{"hidden":[]}}\n'}


def _word(camera, name):
    return camera.word(camera.symbols[name])


def _choose(camera, guide, value):
    index = next(index for index, film in enumerate(catalog(camera).films) if film.value == value)
    choose_film(camera, guide, index)
    return expected_recipe(camera, index)


def _call(camera, name):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, camera.symbols[name], 0, timeout_instructions=400_000_000)


def _close_storage(camera):
    _call(camera, 'storage_request_device_reset')
    camera.wait_until(lambda: not _word(camera, 'storage_context_slot'), 'stock closes storage', seconds=2)


def _close_storage_before_the_file(camera):
    """The device reset, queued between the save's write and the close of its file:
    the job's closing step runs there. The whole save takes about 1 ms."""
    from emulator.testbed.guest_calls import tail_call
    job = _word(camera, 'FM_cardioActive')
    with tail_call(camera.board, camera.symbols['storage_request_device_reset']) as closing:
        camera.board.write_memory(job + JOB_CLOSING, closing.to_bytes(4, 'little'))
        camera.wait_until(lambda: not _word(camera, 'storage_context_slot'), 'stock closes storage', seconds=2)


def _open_storage(camera):
    # A loader looks at the SD card on the wake's camera state changes, on some
    # wakes before stock has mounted it.
    assert _call(camera, 'FM_Cardio_ready') == 0
    _call(camera, 'syscont_complete_storage_identity')
    camera.wait_until(lambda: _word(camera, 'storage_context_slot'), 'stock opens storage', seconds=2)


def _wait_saved(camera, level, sd_card='SD card'):
    camera.wait_until(lambda: (saved_settings.section(camera, 'smooth-skin', {}) or {}).get('level') == level,
                      f'the setting is on the {sd_card}', seconds=10)


def _change_and_save(camera, guide, sd_card, index=1, value='WEAK'):
    """A setting every body keeps on the SD card. The film choice is not one: the X70
    saves it in the camera."""
    apply_menu_choice(camera, guide, 'smooth_skin_item', index, value)
    camera.return_to_shooting()
    with guide.step(f'SMOOTH SKIN EFFECT {value} is saved to the {sd_card}'):
        _wait_saved(camera, value.lower(), sd_card)


def _open_files(camera):
    """Stock's tokens in use: files that are open or about to be."""
    tokens = camera.board.read_memory(camera.symbols['completion_token_slots'], 64, 0)
    return sum(any(tokens[at:at + 4]) for at in range(0, 64, 4))


def _writing(camera):
    """lib/cardio's job in flight writes into a file (FM_CARDIO_WRITE_AT)."""
    job = _word(camera, 'FM_cardioActive')
    return job and camera.word(job + JOB_OPERATION) == WRITE_AT


def _wake_with_the_same_sd_card(camera, epoch):
    _open_storage(camera)
    # Each call waits for the next key scan, 20 ms: 3 s in all.
    assert any(_call(camera, 'FM_Cardio_ready') for _ in range(150)), 'the SD card cannot be used again'
    assert _call(camera, 'FM_Cardio_mediaEpochSeen') == epoch, 'the same SD card counted as another one'


@needs_linked(CARD_LOADER, 'smooth_skin_item')
@card_files(ALL_FILES)
@ordinary_still_inputs
@walkthrough('Shoot an SD card film right after the camera slept')
def photo_after_sleep(camera, guide):
    wait_loaded(camera, FILMS)
    camera.set_focus_mode('mf')
    recipe = _choose(camera, guide, FILMS[0])
    camera.return_to_shooting()
    camera.prepare_still_capture()
    epoch = _call(camera, 'FM_Cardio_mediaEpochSeen')
    with guide.step('The camera sleeps and wakes with the same SD card'):
        _close_storage(camera)
        _open_storage(camera)
    with guide.step('Take a photo at once: it has the film'):
        photo = camera.take_photo()
        assert_still_photo_pixels(camera, photo, recipe)
    assert _call(camera, 'FM_Cardio_mediaEpochSeen') == epoch, 'the same SD card counted as another one'
    assert loaded_ids(camera) == FILMS
    _choose(camera, guide, FILMS[1])
    _change_and_save(camera, guide, 'SD card')


@needs_linked(CARD_LOADER, 'smooth_skin_item')
@card_files(ALL_FILES)
@ordinary_still_inputs
@walkthrough('Swap the SD card while the camera sleeps')
def swap_asleep(camera, guide):
    """Stock turns the camera off when the SD card leaves with the camera on, so
    a swap with the camera on ends in this same mount."""
    wait_loaded(camera, FILMS)
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    epoch = _call(camera, 'FM_Cardio_mediaEpochSeen')
    settings = b'{"films":{"hidden":[201]}}\n'
    card = CardFiles.for_board(camera.board)
    with guide.step('Another SD card is in after the sleep'):
        _close_storage(camera)
        card.format(dict(label='SECOND', partition_start=8192, sectors_per_cluster=64, max_dirty_sectors=131072,
                         sectors=0x1000000), {'FUJIMOD/FILMS/203.JSN': CARD_FILES['FUJIMOD/FILMS/203.JSN'],
                                           SETTINGS: settings}.items())
        _open_storage(camera)
        wait_loaded(camera, (203,))
    assert _call(camera, 'FM_Cardio_mediaEpochSeen') != epoch, 'the new SD card is not noticed'
    assert camera.card_file(SETTINGS) == settings, 'the first SD card\'s settings were written to the second one'
    # After these two storage requests an unmodified X-E2S image answers the
    # first MENU press with CARD ERROR and closes its menu; the next one opens it.
    with guide.step('Take a photo on the second SD card'):
        camera.take_photo()
    _choose(camera, guide, 203)
    _change_and_save(camera, guide, 'second SD card')
    assert b'201' in camera.card_file(SETTINGS)


@needs_linked(CARD_LOADER, 'smooth_skin_item')
@card_files({**ALL_FILES, SETTINGS: b'{"films":{"hidden":[]},"zz-probe":{"pad":"%s"}}\n' % (b'x' * 1900)})
@ordinary_still_inputs
@walkthrough('Let the camera sleep in the middle of a save')
def save_cut_off(camera, guide):
    """SETTINGS.JSN takes several reads. A file of ours that is open must not count
    as stock's work, neither in the same storage session nor in the next one."""
    wait_loaded(camera, FILMS)
    camera.set_focus_mode('mf')
    epoch = _call(camera, 'FM_Cardio_mediaEpochSeen')

    def choose_while_storage_is_closed():
        # With storage open the save starts and ends within this key press.
        _close_storage(camera)
        camera.press_and_wait('menu', lambda: _word(camera, 'smooth_skin_level') == 1, 'the choice is applied')

    apply_menu_choice(camera, guide, 'smooth_skin_item', 1, 'WEAK', commit=choose_while_storage_is_closed)
    with guide.step('The camera wakes, saves the setting and sleeps in the middle of the save'):
        _open_storage(camera)
        camera.wait_until(lambda: _writing(camera) and _open_files(camera), 'SETTINGS.JSN is being written', seconds=10)
        _close_storage_before_the_file(camera)
        assert _open_files(camera) == 1, 'the save closed its file before the camera slept'
        _wake_with_the_same_sd_card(camera, epoch)
    with guide.step('The setting is saved after the wake'):
        camera.wait_until(lambda: not _open_files(camera), 'the cut off save leaves no file open', seconds=3)
        _wait_saved(camera, 'weak')
    camera.return_to_shooting()
    _change_and_save(camera, guide, 'SD card', 2, 'STRONG')
    with guide.step('The camera sleeps right after a save'):
        _close_storage(camera)
        _wake_with_the_same_sd_card(camera, epoch)
        camera.wait_until(lambda: not _open_files(camera), 'no file stays open', seconds=3)
    _change_and_save(camera, guide, 'SD card')
    assert loaded_ids(camera) == FILMS
