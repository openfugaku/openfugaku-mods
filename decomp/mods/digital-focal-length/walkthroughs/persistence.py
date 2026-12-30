"""DIGITAL FOCAL LENGTH across power cycles and the modes that disable it."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from ._focal import (remember_zoom, ADVANCED, CCD_RAW, CONT_MODE, FOCAL_LENGTH, FOCAL_LENGTHS, QUALITIES, QUALITY,
                     RECORD_MODE, applied, card_choice, choose, drive_menu, power_cycle, saved,
                     single_frame, wait_saved, word)
from .shooting_menu import read_menu


@remember_zoom
@walkthrough('Keep DIGITAL FOCAL LENGTH after turning the camera off and on')
def power_off(camera, guide):
    for step in (1, 2):
        _restart_with(camera, guide, step)


@remember_zoom
@walkthrough('Return DIGITAL FOCAL LENGTH to 28mm and keep it after turning the camera off and on',
             start_from=power_off)
def power_off_28mm(camera, guide):
    _restart_with(camera, guide, 0)


def _restart_with(camera, guide, step):
    choose(camera, guide, FOCAL_LENGTH, step, FOCAL_LENGTHS[step])
    wait_saved(camera, step)
    power_cycle(camera, guide, step)
    read_menu(camera, guide, step, f'Read {FOCAL_LENGTHS[step]} after restarting')


def _raw_keeps_zoom(camera):
    # raw-teleconverter removes the stock RAW exclusion.
    return 'teleconverter_resolve_compatibility' in camera.symbols


@remember_zoom
@walkthrough('Keep DIGITAL FOCAL LENGTH through FINE+RAW and a restart')
def raw(camera, guide):
    choose(camera, guide, FOCAL_LENGTH, 1, FOCAL_LENGTHS[1])
    wait_saved(camera, 1)
    choose(camera, guide, QUALITY, 2, QUALITIES[2])
    keeps = _raw_keeps_zoom(camera)
    with guide.step('View FINE+RAW shooting' + (' at 35mm' if keeps else ' at 28mm')):
        assert word(camera, CCD_RAW) == 2
        assert applied(camera, 1 if keeps else 0)
        assert saved(camera) and card_choice(camera) == '35mm'
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: word(camera, CCD_RAW) == 2 and card_choice(camera) == '35mm'
                      and applied(camera, 1 if keeps else 0), 'restore FINE+RAW', seconds=20)
    choose(camera, guide, QUALITY, 0, QUALITIES[0])
    with guide.step('View 35mm after choosing FINE'):
        camera.wait_until(lambda: applied(camera, 1), 'restore 35mm', seconds=5)
        assert word(camera, CCD_RAW) == 0
    read_menu(camera, guide, 1, 'Read 35mm')


@remember_zoom
@walkthrough('Restore DIGITAL FOCAL LENGTH after PANORAMA')
def panorama(camera, guide):
    choose(camera, guide, FOCAL_LENGTH, 2, FOCAL_LENGTHS[2])
    wait_saved(camera, 2)
    original_mode = camera.word(RECORD_MODE)
    drive_menu(camera)
    with guide.step('Choose ADVANCED'):
        camera.until('down', lambda menu: menu['pointer'] == ADVANCED, 16)
    camera.press('right', navigation=True)
    with guide.step('Choose PANORAMA'):
        camera.until('right', lambda menu: menu['selected_item']['value'] == 0, 4)
    camera.press('menu')
    camera.return_to_shooting()
    with guide.step('View PANORAMA at 28mm'):
        assert camera.word(RECORD_MODE) == 0x1d, hex(camera.word(RECORD_MODE))
        assert applied(camera, 0)
    single_frame(camera, guide)
    with guide.step('View 50mm again in single-frame shooting'):
        assert camera.word(RECORD_MODE) == original_mode
        camera.wait_until(lambda: applied(camera, 2), 'restore 50mm', seconds=5)
        assert card_choice(camera) == '50mm'
    read_menu(camera, guide, 2, 'Read 50mm')


def _burst(camera, guide):
    from tools.walkthroughs.drive import select_burst_drive
    select_burst_drive(camera, guide)
    with guide.step('View burst shooting at 28mm'):
        assert word(camera, CONT_MODE) == 1
        assert applied(camera, 0)


@remember_zoom
@walkthrough('Restore DIGITAL FOCAL LENGTH after burst drive')
def burst(camera, guide):
    for step in (2, 1):
        choose(camera, guide, FOCAL_LENGTH, step, FOCAL_LENGTHS[step])
        wait_saved(camera, step)
        _burst(camera, guide)
        single_frame(camera, guide)
        with guide.step(f'View {FOCAL_LENGTHS[step]} again in single-frame shooting'):
            assert word(camera, CONT_MODE) == 0
            camera.wait_until(lambda: applied(camera, step), f'restore {FOCAL_LENGTHS[step]}', seconds=5)
            assert card_choice(camera) == FOCAL_LENGTHS[step]
        read_menu(camera, guide, step, f'Read {FOCAL_LENGTHS[step]}')


@remember_zoom
@walkthrough('Restore DIGITAL FOCAL LENGTH after turning the camera off and on in burst')
def burst_power_off(camera, guide):
    choose(camera, guide, FOCAL_LENGTH, 2, FOCAL_LENGTHS[2])
    wait_saved(camera, 2)
    _burst(camera, guide)
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: word(camera, CONT_MODE) == 1 and card_choice(camera) == '50mm',
                      'restore burst', seconds=20)
    with guide.step('View burst shooting after restarting'):
        assert applied(camera, 0)
    single_frame(camera, guide)
    with guide.step('View 50mm again in single-frame shooting'):
        camera.wait_until(lambda: applied(camera, 2), 'restore 50mm', seconds=5)
    read_menu(camera, guide, 2, 'Read 50mm')


# Movie writer state words, as decomp/mods/movie-film/walkthroughs/helpers.py.
MOVIE_WRITER = 0x18da248
MOVIE_MODE = 0x2c


def _movie_ready(camera):
    from emulator.viewer.x70_110.input_readiness import record_parameters_pending
    return (camera.word(0xcbd3e0) == 3 and not camera.word(0xcbd3ec)
            and not camera.word(0xcbf3a0) and camera.word(0x15e4f48) & 0xffff == 4
            and not record_parameters_pending(camera.board))


@movie_recording_inputs
@remember_zoom
@walkthrough('Keep DIGITAL FOCAL LENGTH through a movie recording')
def movie(camera, guide):
    from tools.emulator.prepare.card import CardFiles
    choose(camera, guide, FOCAL_LENGTH, 2, FOCAL_LENGTHS[2])
    wait_saved(camera, 2)
    camera.wait_until(lambda: _movie_ready(camera), 'idle shooting controller')
    with guide.step('Press the movie-record button'):
        with guide.action(), camera._input(movie_record_button=True):
            camera.set_input('movie_record_button', 'pressed', edge=True)
            try:
                camera.wait_until(lambda: camera.word(RECORD_MODE) == MOVIE_MODE
                                  and camera.word(MOVIE_WRITER + 0x5c) > 0,
                                  'movie button held until recording starts', seconds=10)
            finally:
                camera.set_input('movie_record_button', 'released', edge=False)
            camera.wait_until(lambda: camera.word(MOVIE_WRITER + 0x5c) > 0
                              and not camera.word(MOVIE_WRITER + 0x1f8)
                              and not camera.word(MOVIE_WRITER + 0x28c), 'native movie recording', seconds=30)
        guide.report['movie_zoom_step'] = word(camera, 0x688)
        assert card_choice(camera) == '50mm'
    with guide.step('Press the movie-record button to stop'):
        camera.tap_control('movie_record_button')
        camera.wait_until(lambda: camera.word(MOVIE_WRITER + 0x1f8) and camera.word(MOVIE_WRITER + 0x288)
                          and not camera.word(MOVIE_WRITER + 0xb4c) and not camera.word(0x18db300),
                          'native movie stop', seconds=45)
        card = CardFiles.for_board(camera.board)
        camera.wait_until(lambda: not card.state()['busy'], 'drained saved movie')
    camera.wait_until(lambda: _movie_ready(camera) and camera.word(RECORD_MODE) != MOVIE_MODE
                      and not camera.word(0xcbf3b4), 'idle still shooting controller', seconds=20)
    with guide.step('View 50mm again in still shooting'):
        camera.wait_until(lambda: applied(camera, 2), 'restore 50mm', seconds=5)
        assert card_choice(camera) == '50mm'
    read_menu(camera, guide, 2, 'Read 50mm')
