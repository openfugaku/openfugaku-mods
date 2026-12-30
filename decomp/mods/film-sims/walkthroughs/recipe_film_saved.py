"""A film a recipe sets is saved, also after BACK left the FILM SIMULATION picker."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.films.choices import film_setting
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.target import built

from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD, document
from decomp.mods.recipes.walkthroughs._helpers import (action, open_library_file, open_root, shooting_film,
                                                       wait_card)

FILE = 'CS00007.JSN'
CLASSIC_NEGATIVE = 15


def _saved_film(camera):
    """The added film SETTINGS.JSN names, None while the file cannot be read."""
    choices = saved_settings.section(camera, 'stock_choices', {})
    if choices is None:
        return None
    rows = choices.get('current', {}).get('values', [])
    return next((row.get('value', '') for row in rows if row['setting'] == 'film_simulation'), '')


if built('recipes'):
    @card_files({**WRITABLE_CARD,
                 'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n',
                 'FUJIMOD/CSETTING/' + FILE: json.dumps(document(7, name='Classic Neg', film_simulation='Classic Negative'),
                                                        separators=(',', ':')).encode('ascii')})
    @walkthrough('POWER off and on keeps the film a recipe set', role='test')
    def recipe_film_saved(camera, guide):
        wait_card(camera, count=8)
        camera.set_focus_mode('mf')
        opening = shooting_film(camera)
        assert opening != CLASSIC_NEGATIVE
        camera.open_menu_item(film_setting(camera))
        with guide.step('Preview another film'):
            camera.press('down', navigation=True)
            camera.wait_until(lambda: shooting_film(camera) != opening, 'the film is previewed', seconds=10)
        camera.press('back')
        with guide.step('BACK puts the film back'):
            camera.wait_until(lambda: shooting_film(camera) == opening, 'the opening film', seconds=10)
        camera.return_to_shooting()
        open_root(camera, guide)
        open_library_file(camera, guide, FILE)
        action(camera, guide, 'recipes_setting_select')
        wait_card(camera)
        camera.return_to_shooting()
        with guide.step('The recipe set CLASSIC Neg.'):
            assert shooting_film(camera) == CLASSIC_NEGATIVE
        # The X-E2 and X-E2S profile has no room for an added film, so SETTINGS.JSN holds it
        # (stock-settings/exr2/narrow-film-field). The X70 keeps it in the camera's own setting.
        if 'film_preference_status' in camera.symbols:
            camera.wait_until(lambda: _saved_film(camera) == 'classic_negative', 'the film is saved', seconds=20)
        with guide.fixture('Turn POWER off and on'):
            camera.power_cycle()
        wait_card(camera, count=8)
        with guide.step('CLASSIC Neg. is still in use'):
            assert shooting_film(camera) == CLASSIC_NEGATIVE
