"""The release's Film Borders flow (tools/walkthroughs/release-heroes.json) on an X-Processor 4 body whose Focal page
lists stock's menu: NEGATIVE turned ON and a photograph taken as a color negative; NEGATIVE turned OFF after it was
saved ON and a photograph taken as stock does. The guides carry the shared flow's names (../negative.py)."""
from decomp.mods.lib.film_negative.tests import film_negative_host
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, packed, planes, saved, unpacked

ITEM, EFFECTS = 'negative_item', ('FILM EFFECTS',)
OFF, ON = 0, 1


def _choose(camera, guide, photographs, choice, label):
    photographs.choose((EFFECTS, 'NEGATIVE', label))

    def verify(camera, guide):
        with guide.step(f'NEGATIVE is {label}'):
            assert nav.mod_int(camera, 'negative_enabled') == choice, nav.mod_int(camera, 'negative_enabled')
    camera.verify_option(ITEM, choice, verify)


def _is_negative(guide, title, photographs, negative, plain):
    """The mod's own negative code, built for the host, makes the same picture from the plain photograph."""
    negative, plain = planes(negative), planes(plain)
    with guide.step(title):
        expected, _ = film_negative_host.negate(film_negative_host.build(), packed(plain))
        photographs.matches('NEGATIVE', negative, plain, unpacked(expected), shown=20)


@still_capture_inputs
@walkthrough('Photograph a color negative', role='test')
def negative_enabled(camera, guide):
    photographs = Photographs(camera, guide, nav)
    photographs.start()
    plain = photographs.take('NEGATIVE off')
    _choose(camera, guide, photographs, ON, 'ON')
    _is_negative(guide, 'The photograph is a color negative', photographs, photographs.take('NEGATIVE on', 'borders'), plain)


@still_capture_inputs
@card_files(saved({'film-negative': {'negative': 'on'}}))
@walkthrough('Turn NEGATIVE OFF after saving ON', role='test')
def negative_disabled(camera, guide):
    assert nav.mod_int(camera, 'negative_enabled') == ON, 'the saved setting is ON'
    photographs = Photographs(camera, guide, nav)
    photographs.start('borders')
    negative = photographs.take('NEGATIVE on', 'borders')
    _choose(camera, guide, photographs, OFF, 'OFF')
    _is_negative(guide, 'The next photograph is the plain picture of that negative', photographs, negative,
                 photographs.take('NEGATIVE off'))
