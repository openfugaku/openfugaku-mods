"""A save that was started is on the SD card when the supply is cut (lib/cardio, Power-off hold)."""
import contextlib
import json

from fujimod.walkthroughs import ref, walkthrough
from emulator.testbed.guest_calls import guest_call
from emulator.viewer.native_menu import TICKS_PER_SECOND
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import card_files, sd_card_transfer
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.menu_labels import open_value, select_reference
from tools.walkthroughs.films.catalog import EDITOR_FILES
from tools.walkthroughs.films.observe import assert_saved_recipe

from .editor import _change_tone, _exit_choice, choose_editor_row, film_home, film_list, wait_editor

# Only the hold sends this event, so a body whose SD card closes at once has no such guide.
WALKTHROUGH_NEEDS_LINKED = ('FM_SdCardClosing_emit',)
FILM, SETTINGS = 'FUJIMOD/FILMS/200.JSN', 'FUJIMOD/SETTINGS.JSN'
SETTINGS_TEXT = {SETTINGS: b'{"films":{"hidden":[]}}\n'}
# 3 ms for each data transfer: a settings save takes longer. Slower than this the camera does not finish starting.
# Guides that start from another guide keep the usual speed.
TRANSFER_TICKS = 36_000
# Stock's storage_request_device_reset, called only by the hold: the SD card may close from here.
STOCK_CLOSE = {'x70-110': 0x00999890, 'xe2s-111': 0x009a7860}
# From the first sample of an empty battery to stock's request to close the SD card.
EMPTY_TO_CLOSE_MS = {'x70-110': 3880, 'xe2s-111': 3674}
OFF_TO_CLOSE_MS = {'x70-110': 460, 'xe2s-111': 1310}    # the same from POWER OFF, at the earliest
QUICK_START_OFF_TO_CLOSE_MS = 960       # and with QUICK START MODE on (X70)
BATTERY_CHANNEL = 5     # battery_read_measurement samples converter channel 5


def _advance(camera, milliseconds):
    camera.advance_ticks(milliseconds * TICKS_PER_SECOND // 1000)


def _supply_released(camera):
    clock, = json.loads(camera.board.native.device_state_values('clock-control'))
    return clock['registers'][0x84 // 4] & 1 == 0 and clock['power_off_due'] is None


@contextlib.contextmanager
def _hold(camera, guide):
    """When stock asked for the SD card's close and when the hold passed it on."""
    board, times = camera.board, {}
    points = {camera.symbols['FM_SdCardClosing_emit'] & ~0x40000001: 'asked',
              STOCK_CLOSE[camera.catalog.firmware_id]: 'closed'}
    previous, probes = board.instruction_observer, camera._probes

    def observe(cpu, core, pc):
        if previous is not None:
            previous(cpu, core, pc)
        name = points.get(pc & ~0x40000000)
        if name:
            times.setdefault(name, board.virtual_ticks)
    added = [point for point in points if point not in probes]
    for point in added:
        probes[point] = []
    board.instruction_observer = observe
    for core in (0, 1):
        board.native.instruction_points(core, sorted(probes))
    try:
        yield times
    finally:
        for point in added:
            probes.pop(point)
        board.instruction_observer = previous
        for core in (0, 1):
            board.native.instruction_points(core, sorted(probes))
        if 'closed' in times:
            guide.report['held_ms'] = round((times['closed'] - times['asked']) * 1000 / TICKS_PER_SECOND, 1)
            print('HELD', camera.catalog.firmware_id, guide.report['held_ms'], 'ms', flush=True)


def _assert_held(times):
    """Without a save the hold passes the close on within a fraction of a millisecond."""
    assert times['closed'] - times['asked'] > TICKS_PER_SECOND // 1000, 'The save had ended before the close was asked for'


def _wait_for(camera, times, name, seconds):
    """Go on in short steps: the wake has to arrive while the close is still held."""
    end = camera.board.virtual_ticks + seconds * TICKS_PER_SECOND
    while name not in times:
        assert camera.board.virtual_ticks < end, f'The SD card close was not {name}'
        _advance(camera, 2)


def _drain_battery(camera, guide, before_close_ms):
    """The shutdown an empty battery starts needs no key, so it can meet a save. Returns that long before
    stock asks for the SD card's close; keys still work until then."""
    session = camera.board.session
    samples = list(session.adc_samples('adc'))
    samples[BATTERY_CHANNEL] = 1
    with guide.fixture('Drain the battery'):
        session.set_adc_samples('adc', samples)
        _advance(camera, EMPTY_TO_CLOSE_MS[camera.catalog.firmware_id] - before_close_ms)


def _switched_off_during_a_save(camera, guide):
    with guide.fixture('The camera switches itself off'), _hold(camera, guide) as times:
        camera.wait_until(lambda: _supply_released(camera), 'supply off', seconds=30, track_frames=False)
    _assert_held(times)


@sd_card_transfer(TRANSFER_TICKS)
@card_files(SETTINGS_TEXT)
@walkthrough('Turn POWER off 0.1 s after a changed setting', role='test')
def off_after_setting(camera, guide):
    """The save ends about a second before stock asks for the SD card's close."""
    _advance(camera, 3000)          # the settings of the SD card are read
    with guide.step('Open the row of a film'):
        reference = ref(menu='hide_films__rows__row3_item')
        open_value(camera, reference, row=select_reference(camera, reference))
    select_choice(camera, 1)
    camera.queue_key('menu')
    _advance(camera, 100)
    with guide.fixture('Turn POWER off'), _hold(camera, guide):
        camera.set_input('power_switch', 'position', position='OFF', edge=True)
        camera.wait_until(lambda: _supply_released(camera), 'supply off', seconds=30, track_frames=False)
    assert json.loads(camera.card_file(SETTINGS))['films']['hidden'], 'The changed setting was lost'


def _call(camera, name, *arguments):
    return guest_call(camera.board, camera.symbols[name], *arguments)


def _hide_a_film(camera):
    """As the film's row in the menu does, without its request to save."""
    assert _call(camera, 'FM_Films_hide', _call(camera, 'HideFilms_item', 0, 3) - 1, 1) & 0xff == 0  # FM_FILMS_DONE


def _request_save(camera):
    _call(camera, 'FM_NativeSettingsRequestSave', camera.symbols['film_visibility_settings'], 0)


@sd_card_transfer(TRANSFER_TICKS)
@card_files(SETTINGS_TEXT)
@walkthrough('A setting that still waits to be saved when the SD card closes is saved', role='test')
def waiting_setting(camera, guide):
    """No key reaches a menu this late, so the row's own call stands in for it."""
    _advance(camera, 3000)          # the settings of the SD card are read
    with guide.step('The camera is ready to shoot'):
        pass
    with guide.fixture('Hide a film and turn POWER off'), _hold(camera, guide) as times:
        _hide_a_film(camera)
        camera.set_input('power_switch', 'position', position='OFF', edge=True)
        _advance(camera, OFF_TO_CLOSE_MS[camera.catalog.firmware_id] - 80)
        _request_save(camera)
        assert 'asked' not in times, 'The save was asked for too late'
        camera.wait_until(lambda: _supply_released(camera), 'supply off', seconds=30, track_frames=False)
    _assert_held(times)
    assert json.loads(camera.card_file(SETTINGS))['films']['hidden'], 'The changed setting was lost'


@card_files(SETTINGS_TEXT)
@walkthrough('Turn POWER off after a changed setting the SD card refuses to save', role='test')
def write_locked(camera, guide):
    """The save fails: the camera switches off as soon as it would without one.

    Stock reads the lock switch when it starts, so the camera restarts with the locked SD card."""
    before = camera.card_file(SETTINGS)
    with guide.fixture("Turn POWER off, set the SD card's lock switch and turn POWER on"):
        camera.board.native.card_contacts(CardFiles.for_board(camera.board).name, True, True)
        camera.power_cycle(card_present=True)   # the SD card's contacts carry over
    assert CardFiles.for_board(camera.board).state()['protected']
    _advance(camera, 5000)          # the settings of the SD card are read
    with guide.step('PROTECTED CARD'):
        pass
    with guide.fixture('Hide a film as its row in the menu does: MENU does not open with a locked SD card'):
        _hide_a_film(camera)
        _request_save(camera)
        assert _call(camera, 'FM_NativeSettingsSavePending') & 0xff, 'No save was started'
    with guide.fixture('Turn POWER off'), _hold(camera, guide) as times:
        off = camera.board.virtual_ticks
        camera.set_input('power_switch', 'position', position='OFF', edge=True)
        camera.wait_until(lambda: _supply_released(camera), 'supply off', seconds=30, track_frames=False)
    guide.report['off_to_close_ms'] = round((times['closed'] - off) * 1000 / TICKS_PER_SECOND)
    print('HELD OFF to close', guide.report['off_to_close_ms'], 'ms', flush=True)
    assert times['closed'] - times['asked'] < TICKS_PER_SECOND // 5, 'A save that cannot be made held the camera on'
    assert camera.card_file(SETTINGS) == before


def _film(before_close_ms):
    @card_files(SETTINGS_TEXT)
    @walkthrough(f'SAVE a film {before_close_ms} ms before an empty battery closes the SD card',
                 start_from=film_home, role='test')
    def guide_(camera, guide):
        before = camera.card_file(FILM)
        expected = _change_tone(camera, guide)
        camera.press('back', navigation=True)
        wait_editor(camera, 7)
        with guide.step('Choose SAVE'):
            choose_editor_row(camera, 7, 0)
        _drain_battery(camera, guide, before_close_ms)
        camera.queue_key('menu')
        _switched_off_during_a_save(camera, guide)
        after = camera.card_file(FILM)  # fails when the film is gone
        assert after != before, 'SAVE was lost'
        assert_saved_recipe(camera, after, expected)
    guide_.__name__ = f'film_{before_close_ms:03}'
    return guide_


def _editor_choice(name, row, label, saved):
    """POWER is stock's key: a screen of ours that is busy with a save must not take it."""
    @card_files(SETTINGS_TEXT)
    @walkthrough(f'Turn POWER off 0.3 s after {label}', start_from=film_home, role='test')
    def guide_(camera, guide):
        before = camera.card_file(FILM)
        expected = _change_tone(camera, guide)
        _exit_choice(camera, guide, row, label)
        _advance(camera, 300)
        with guide.fixture('Turn POWER off'), _hold(camera, guide):
            camera.set_input('power_switch', 'position', position='OFF', edge=True)
            camera.wait_until(lambda: _supply_released(camera), 'supply off', seconds=10, track_frames=False)
        assert_saved_recipe(camera, camera.card_file(saved), expected)
        assert (camera.card_file(FILM) == before) == (saved != FILM)
    guide_.__name__ = name
    return guide_


off_after_save = _editor_choice('off_after_save', 0, 'SAVE', FILM)
off_after_save_as_new = _editor_choice('off_after_save_as_new', 1, 'SAVE AS NEW', 'FUJIMOD/FILMS/215DESER.JSN')


@needs_linked('quick_start_delay')
@card_files({**EDITOR_FILES, SETTINGS: b'{"menu":{"style":"stock","quick_start":10},"films":{"hidden":[]}}\n'})
@walkthrough('Turn POWER on again while the camera waits for a save on the way to sleep', role='test')
def wake_during_the_wait(camera, guide):
    """The emulator has no sleep, so the run ends once stock has its SD card close back.

    A save chosen before POWER OFF ends before the close is asked for. One chosen just after it does not."""
    film_list(camera, guide)
    film_home(camera, guide)
    expected = _change_tone(camera, guide)
    camera.press('back', navigation=True)
    wait_editor(camera, 7)
    with guide.step('Choose SAVE'):
        choose_editor_row(camera, 7, 0)
    with guide.fixture('Turn POWER off, then on again during the wait'), _hold(camera, guide) as times:
        camera.set_input('power_switch', 'position', position='OFF', edge=True)
        _advance(camera, QUICK_START_OFF_TO_CLOSE_MS - 100)
        camera.queue_key('menu')
        _wait_for(camera, times, 'asked', 10)
        assert 'closed' not in times, 'The save had already ended'
        camera.set_input('power_switch', 'position', position='ON', edge=True)
        assert 'closed' not in times, 'The save ended before the wake'
        _wait_for(camera, times, 'closed', 20)
    assert_saved_recipe(camera, camera.card_file(FILM), expected)


for _before in (60, 100, 170):
    globals()[f'film_{_before:03}'] = _film(_before)
del _before
