"""X-T4 2.12: IMAGE QUALITY SETTING > RECIPE IN EXIF in the Focal menu. A recipe is applied from RECIPES (the
X-T3/X-T4 chooser, recipes/xp4), then a photo is taken with the row OFF and one with it ON; the JPEGs' EXIF
UserComment is read back from the SD card. The shared guides (../../walkthroughs/exif_comment.py) drive the X70's
recipe library, which the X-T4 does not build."""
import importlib.util
from pathlib import Path

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.stock import capture

from decomp.mods.recipes.walkthroughs.keypad import menu as recipes
from emulator.viewer.xt4_212 import focal_nav as nav

_spec = importlib.util.spec_from_file_location(
    'recipe_exif_inspect_comment', Path(__file__).resolve().parents[2]/'inspect_comment.py')
inspect_comment = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(inspect_comment)

ROW = 'RECIPE IN EXIF'
PREFIX = b'ASCII\0\0\0'
# recipes/optional/preloaded/FUJIMOD/RECIPES/ASTIAFX.JSN and the comment words its values give (comment.c): the
# comment is read back from the camera's settings after RECIPES applied the file, so each word checks both. The
# file's DR400 is not among them: the camera reports the dynamic range in effect, which its ISO limits (DR400 from
# ISO 640, DR200 from 320), and the emulated scene's ISO gave DR200 (2026-12-15).
RECIPE = 'ASTIA (FUJI X WEEKLY)'
WORDS = ('Astia', '2650K', 'R+8', 'B-8', 'H-2', 'C-2', 'Sharp-1', 'NR-2')
DYNAMIC_RANGES = {'DR100', 'DR200', 'DR400', 'DR-Auto'}


def _apply_recipe(camera, guide):
    """Apply RECIPE from the chooser's first page; returns its display name."""
    model = recipes.Recipes(camera)
    names = model.names()
    nav.open_page(camera)
    nav.goto_row(camera, 'RECIPES')
    page = recipes._open(camera, model, names)
    while page:
        page = recipes._turn(camera, guide, model, names, page, recipes.PREV)
    rows = recipes.page_rows(len(names), 0)
    recipe = names.index(RECIPE)
    assert recipe in rows, (RECIPE, rows)
    slot = rows.index(recipe)
    if nav.state(camera).picker_current == slot:
        # OK on the held choice applies nothing: apply a neighbour first.
        other = next(i for i, row in enumerate(rows) if isinstance(row, int) and i != slot)
        recipes._apply(camera, guide, model, names, other, rows[other])
        assert recipes._open(camera, model, names) == 0
    recipes._apply(camera, guide, model, names, slot, recipe)
    return names[recipe]


def _set(camera, guide, choice):
    with guide.step(f'Choose {ROW} > {choice}'):
        nav.set_row(camera, ROW, choice)
    assert nav.mod_int(camera, 'recipe_exif_enabled') == (choice == 'ON')


def _shoot(camera, guide, text):
    writes = nav.mod_int(camera, 'FM_UserComment_writes')
    with guide.step(text):
        photo = camera.take_photo()
    return photo, nav.mod_int(camera, 'FM_UserComment_writes') - writes


def _user_comment(camera, photo):
    """The UserComment value's bytes as the JPEG holds them."""
    exif = inspect_comment.structure(camera.card_file(photo['path']))
    assert inspect_comment.USER_COMMENT in exif, 'the JPEG has no UserComment'
    kind, _, raw, _ = exif[inspect_comment.USER_COMMENT]
    assert kind == 7, kind
    return raw


@still_capture_inputs
@card_files(recipes.RECIPES, camera_observes=True)
@walkthrough('Save the applied recipe in each photo on the X-T4', role='test')
def recipe_in_photo(camera, guide):
    capture.prepare(camera, guide)
    name = _apply_recipe(camera, guide)

    _set(camera, guide, 'OFF')
    nav.close_page(camera)
    photo, writes = _shoot(camera, guide, 'Take a photo with RECIPE IN EXIF off')
    raw = _user_comment(camera, photo)
    assert writes == 0 and not raw.startswith(PREFIX + b'FujiMod'), (writes, raw[:40])

    nav.open_page(camera)
    _set(camera, guide, 'ON')
    nav.close_page(camera)
    photo, writes = _shoot(camera, guide, 'Take a photo')
    raw = _user_comment(camera, photo)
    # The value is the full 256-byte UserComment row; the mod zero-fills it past the text.
    comment = inspect_comment.recipe_comment(camera.card_file(photo['path'])).rstrip('\0')
    guide.report['recipe_comment'] = comment
    assert writes >= 1, writes
    assert raw[:8] == PREFIX, raw[:16]
    assert comment.startswith(f'FujiMod Recipe: {name} | '), (name, comment)
    missing = [word for word in WORDS if word not in comment.split()]
    assert not missing, (missing, comment)
    assert DYNAMIC_RANGES & set(comment.split()), comment
    assert camera.focal_health().error == 0


@walkthrough('Choose RECIPE IN EXIF on the X-T4', role='test')
def recipe_exif_row(camera, guide):
    """Both choices of the row, each applied through the keypad and read from the mod's own state; recipe_in_photo
    shows what each does to a photo."""
    nav.open_page(camera)
    choices = nav.walk_picker(camera, guide, ROW, lambda: nav.mod_int(camera, 'recipe_exif_enabled'),
                              {'ON': 1, 'OFF': 0})
    assert sorted(choices) == ['OFF', 'ON'], choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0
