"""Native SD loading shared by independent film photography workflows."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs, ordinary_still_inputs
from tools.walkthroughs.films.catalog import card_film_fixture
from tools.walkthroughs.target import built
from tools.walkthroughs.films.observe import wait_loaded

# As many card films as the build's loader has slots for; they load only where card-films is built.
CARD_FILES, _CARD_IDS = card_film_fixture()
CARD_FILMS = _CARD_IDS if built('card-films') else ()


def _load_films(camera, guide):
    camera.set_focus_mode('mf')
    wait_loaded(camera, CARD_FILMS)
    camera.return_to_shooting()
    with guide.step('SD films loaded'):
        assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']


@card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@still_capture_inputs
@walkthrough('Load the SD film catalog')
def films_ready(camera, guide):
    _load_films(camera, guide)


@card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@ordinary_still_inputs
@walkthrough('Load the SD film catalog for ordinary photographs')
def ordinary_films_ready(camera, guide):
    _load_films(camera, guide)
