"""The release's Image looks and recipes reel (tools/walkthroughs/release-heroes.json) on an X-Processor 4 body: the
preloaded recipe CineStill 800T chosen in I.Q. > RECIPES, a photograph with it, HALATION set to ULTRA and LARGE on the
Focal page, and a second photograph, each reviewed in playback. The guide carries the shared reel's name (../reel.py)."""
from io import BytesIO

from fujimod.walkthroughs import walkthrough
from PIL import Image, ImageDraw

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.heroes import scenario
from tools.walkthroughs.still_photos import Photographs, distance, planes

from . import menu as chooser

NAME = 'CineStill 800T'
FILES = {path: data for path, data in chooser.RECIPES.items() if path.endswith(('CINE800T.JSN', 'ASTIAFX.JSN'))}
ULTRA, LARGE = 4, 2             # halation_strength, halation_size
HALATION = ('FILM EFFECTS', 'HALATION')
LIGHTS = (6240, 4160)


def _lights():
    """A BMP: round lights on a dark ground."""
    picture = Image.new('RGB', LIGHTS, (22, 24, 28))
    draw = ImageDraw.Draw(picture)
    for row in range(4):
        for column in range(6):
            x, y, radius = 600 + 1000 * column, 600 + 950 * row, 40 + 30 * ((row + column) % 4)
            draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=(255, 255, 255))
    out = BytesIO()
    picture.save(out, 'BMP')
    return out.getvalue()


def _choose_recipe(camera, guide):
    recipes = chooser.Recipes(camera)
    names = recipes.names()
    wanted = names.index(NAME.upper())
    assert len(names) == len(FILES), names
    nav.open_page(camera)
    nav.goto_row(camera, 'RECIPES')
    assert chooser._open(camera, recipes, names) == 0
    if nav.state(camera).picker_current == wanted:     # OK on the held choice applies nothing: apply the other first
        chooser._apply(camera, guide, recipes, names, 1 - wanted, 1 - wanted)
        chooser._open(camera, recipes, names)
    chooser._apply(camera, guide, recipes, names, wanted, wanted)
    nav.close_page(camera)


def _review(camera, guide, photo, title):
    with guide.step(title):
        shown = camera.enter_playback(photo)
        assert shown['path'].upper() == photo['path'].upper(), (shown['path'], photo['path'])
        assert tuple(shown['dimensions']) == tuple(photo['dimensions'])


@needs_built('focalized-ui', 'halation')
@card_files(FILES)
@still_capture_inputs
@walkthrough('Compare halation on two photographs with CineStill 800T', role='test')
def looks(camera, guide):
    camera.board.native.set_scene_picture(bmp=_lights())
    camera.board.native.set_scene_ev(1.0)
    guide.report['fixtures'].append(dict(
        description='Bright lights on a dark ground as the sensor picture', limits='A drawn picture.'))
    photographs = Photographs(camera, guide, nav)
    photographs.start()
    with scenario(guide, 'reel-recipe-halation-playback'):
        _choose_recipe(camera, guide)
        assert nav.mod_int(camera, 'halation_strength') == 0
        plain = camera.take_photo()
        _review(camera, guide, plain, f'{NAME} with HALATION off')
        camera.return_to_shooting()
        photographs.choose((HALATION, 'STRENGTH', 'ULTRA'), (HALATION, 'SIZE', 'LARGE'))
        assert (nav.mod_int(camera, 'halation_strength'), nav.mod_int(camera, 'halation_size')) == (ULTRA, LARGE)
        glow = camera.take_photo()
        assert nav.mod_int(camera, 'halation_last_status') == 0 and nav.mod_int(camera, 'halation_last_lit') > 0
        _review(camera, guide, glow, f'{NAME} with HALATION')
        with guide.step('The lights glow in the second photograph'):
            assert glow['path'] != plain['path'] and glow['dimensions'] == plain['dimensions']
            seen = distance(*(planes(bytes(camera.card_file(photo['path']))) for photo in (glow, plain)))
            guide.report['halation_over_plain'] = round(seen, 3)
            assert seen > .3, seen
