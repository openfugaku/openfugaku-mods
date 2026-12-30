"""F-Log RECORDING on the X-T20, checked in the movie live view.

The emulated X-T20 does not record. With the drive dial on MOVIE its firmware publishes the
movie's color to the color unit, where F-Log ON must put the whole F-Log profile and OFF must
leave stock's. The still live view keeps stock's color either way."""
from pathlib import Path
import re

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.films import xpp
from tools.walkthroughs.navigation import select_value

SETTING = ref(menu='f_log_recording_item')
PROFILE = Path(__file__).resolve().parents[2] / 'lib/development/xpp/movie-log/profile.generated.h'
COLOR_UNIT, UNIT_BYTES = 0xfff47000, 0x1000
PUBLISH_SECONDS = 5
WALKTHROUGH_NEEDS_LINKED = ('f_log_recording_item', 'film_choice_key')


def profile():
    """(offset in the color unit, mask, value) of each word F-Log replaces."""
    rows = re.findall(r'\{0x([0-9a-f]+)u \+ 0x([0-9a-f]+), 0x([0-9a-f]+)u, 0x([0-9a-f]+)u\}', PROFILE.read_text())
    words = [(int(base, 16) + int(offset, 16) - COLOR_UNIT, int(mask, 16), int(value, 16))
             for base, offset, mask, value in rows]
    assert len(words) > 40 and all(0 <= offset < UNIT_BYTES for offset, _, _ in words), len(words)
    return words


def log_words(camera):
    """How many of the profile's words the color unit holds."""
    unit = camera.register_unit(COLOR_UNIT)
    return sum(unit.get(offset, 0) & mask == value for offset, mask, value in profile())


def _choose(camera, guide, on):
    camera.return_to_shooting()
    with guide.step(t'Choose {SETTING.path()}'):
        camera.select_menu_item(SETTING)
    camera.open_menu_item(SETTING)
    with guide.step('Choose ON' if on else 'Choose OFF'):
        select_value(camera, int(on))
    camera.press('menu')
    camera.return_to_shooting()
    assert camera.word('f_log_enabled') == int(on)


def _wait_saved(camera, on):
    # The document leaves out a setting at its default, OFF.
    camera.wait_until(lambda: (section := saved_settings.section(camera, 'f_log', {})) is not None
                      and section.get('recording', False) is on, 'F-Log RECORDING saved', seconds=10)


def _look(on):
    @walkthrough(f'F-Log RECORDING {"ON" if on else "OFF"} in the movie live view', role='test')
    def look(camera, guide):
        camera.set_focus_mode('mf')
        stock, still = log_words(camera), xpp.color(camera)
        total = len(profile())
        assert stock < total // 4, 'The still live view already has the F-Log look'
        _choose(camera, guide, True)
        _wait_saved(camera, True)
        if not on:
            _choose(camera, guide, False)          # OFF is a change only from ON
            _wait_saved(camera, False)
        assert log_words(camera) == stock and xpp.color(camera) == still, 'F-Log changed the stills'

        def verify(camera, guide):
            xpp.turn_to_movie(camera, guide)
            with guide.step('View the F-Log picture' if on else 'View the ordinary movie picture', hold=2):
                if on:
                    camera.wait_until(lambda: log_words(camera) == total, 'the F-Log profile in the color unit',
                                      seconds=PUBLISH_SECONDS)
                else:
                    # As long as ON is given to publish.
                    end = camera.board.virtual_ticks + round(PUBLISH_SECONDS * camera.ticks_per_second)
                    camera.wait_until(lambda: camera.board.virtual_ticks >= end, 'the movie picture to settle',
                                      seconds=2 * PUBLISH_SECONDS)
                    assert log_words(camera) == stock, (log_words(camera), stock)
        camera.verify_option('f_log_recording_item', int(on), verify)
    look.walkthrough_factory = True
    return look


on = _look(True)
off = _look(False)
