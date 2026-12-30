"""X-S10 3.11: I.Q. > SHOW QR CODE shows the settings in use as a recipe QR code, on the Focal page.

The mod reads the settings back through recipes/xp4 (RecipesXp4_readCurrent). This guide does not: it decodes the QR
code from the scanned-out LCD frame and compares it with what stock itself holds. Each expected value comes from the
byte stock's setting getter loads (recipes' X-S10 apply_readback guide locates the store and the conversion tables) and
this file's own table of what each stock conversion value is called in a recipe. A COLOR change is also compared with
the caption its row draws from stock's text resources.

- With the mode dial at M, one recipe off every stock default is applied, and the QR code holds it.
- COLOR is then changed on its stock I.Q. row: the next QR code differs from the first in that one value.
- With the mode dial at C1 the QR code holds the selected custom setting, before and after the same change to it.

Nothing is written to the SD card: the page only reads the camera's settings."""
import base64
from importlib import import_module
from io import BytesIO
import json
from urllib.parse import urlsplit

from PIL import Image
import zxingcpp

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from decomp.mods.recipes.walkthroughs.keypad import apply_readback as stock
from decomp.mods.recipes.walkthroughs.keypad import menu as shared
from emulator.viewer.xs10_311 import focal_nav as nav

unpack_heatshrink = import_module('decomp.mods.recipe-qr-export.walkthroughs.export').unpack_heatshrink

ITEM, ROW, IMAGE_QUALITY = 'recipe_qr_show_item', 'SHOW QR CODE', 'IMAGE QUALITY SETTING'
IDLE, READY, FAILED = 0, 2, 3      # xpp/page.c export_stage

FOLDER = 'FUJIMOD/RECIPES'
BASE = dict(stock.BASE, name='QR base')
RECIPE = dict(stock.RECIPE, name='QR check', highlight=-1, shadow=2, color=3)
FILES = {f'{FOLDER}/QRBASE.JSN': json.dumps(BASE).encode('ascii'),
         f'{FOLDER}/QRCHECK.JSN': json.dumps(RECIPE).encode('ascii')}

# A mode dial C position uses its bank in place: for C1-C4 the getter's entry of
# each setting (the jump table apply_readback names) loads STORE + BANK_BYTES * bank + this offset, not STORED's byte.
BANK_BYTES, C1 = 0x1fc, 0
BANKED = {'UI_SETP_FILM_SIM': 0x8e71, 'UI_SETP_DRANGE': 0x8e81, 'UI_SETP_WB': 0x8e31, 'UI_SETP_GRAIN': 0x8e8e,
          'UI_SETP_SHADOWING': 0x8e8c, 'UI_SETP_HIGHLIGHT': 0x8e88, 'UI_SETP_SHADOW': 0x8e8a,
          'UI_SETP_STILLCOLOR': 0x8e84, 'UI_SETP_SHARPNESS': 0x8e86, 'UI_SETP_NR': 0x8e6b}
# What a recipe calls stock's conversion values (c3 of a setting's conversion rows).
FILMS = {0x1: 'Provia', 0x2: 'Velvia', 0x3: 'Astia', 0x4: 'Pro Neg. Hi', 0x5: 'Pro Neg. Std', 0x6: 'Monochrome STD',
         0x7: 'Monochrome Yellow', 0x8: 'Monochrome Red', 0x9: 'Monochrome Green', 0xa: 'Sepia',
         0xb: 'Classic Chrome', 0xc: 'Acros', 0xd: 'Acros Yellow', 0xe: 'Acros Red', 0xf: 'Acros Green',
         0x10: 'Eterna', 0x11: 'Classic Negative', 0x12: 'Eterna Bleach'}
RANGES = {0xffff: 'dr_auto', 100: 'dr100', 200: 'dr200', 400: 'dr400'}
BALANCES = {2: 'auto', 4: 'daylight'}               # the two this guide sets or finds
NOISE = {code: step for step, code in enumerate(    # the setting's rows in stock's order
    (0x8000, 0x7000, 0x4000, 0x3000, 0x2000, 0x1000, 0x0000, 0x6000, 0x5000), -4)}
STRENGTHS = {1: 'off', 2: 'weak', 3: 'strong'}
# recipe key: (setting, the recipe value of c3)
SETTINGS = {
    'film_simulation': ('UI_SETP_FILM_SIM', FILMS.__getitem__),
    'dynamic_range': ('UI_SETP_DRANGE', RANGES.__getitem__),
    'white_balance': ('UI_SETP_WB', BALANCES.__getitem__),
    'color': ('UI_SETP_STILLCOLOR', lambda value: value / 10),
    'highlight': ('UI_SETP_HIGHLIGHT', lambda value: value / 10),
    'shadow': ('UI_SETP_SHADOW', lambda value: value / 10),
    'sharpness': ('UI_SETP_SHARPNESS', lambda value: value / 10),
    'high_iso_nr': ('UI_SETP_NR', NOISE.__getitem__),
    'color_chrome_effect': ('UI_SETP_SHADOWING', STRENGTHS.__getitem__),
    'grain_roughness': ('UI_SETP_GRAIN', STRENGTHS.__getitem__),
}


def _value(camera, store, name, bank=None):
    """The conversion value (c3) of the row whose c0 is the byte stock's getter loads for the setting: the live one,
    or a custom setting's (`bank`)."""
    raw = stock._stored(store, stock.STORED[name] if bank is None else BANKED[name] + BANK_BYTES * bank, 1)
    found = {c3 for c0, c3 in stock._conv(camera, camera.setting_name(name)) if c0 == raw and c3 != stock.NONE}
    assert len(found) == 1, (name, raw, found)
    value = found.pop()
    return value - (1 << 32) if value >> 31 else value


def _stock_recipe(camera, bank):
    """The recipe stock's setting store holds now, live or in a custom setting, without recipes' code."""
    store = stock._store(camera)
    found = {key: named(_value(camera, store, name, bank)) for key, (name, named) in SETTINGS.items()}
    if bank is None and found['white_balance'] == 'daylight':   # the shift bytes located are the live DAYLIGHT's
        found['white_balance_red'], found['white_balance_blue'] = (
            stock._shift(camera, store, table, offset) for table, offset, _ in stock.DAYLIGHT_SHIFT.values())
    return found


def _flat(recipe):
    """A v2 recipe document under the flat names this guide compares in (the fixtures' v1 names)."""
    assert recipe.pop('schema_version') == 2, recipe
    balance, grain = recipe.pop('white_balance'), recipe.pop('grain')
    noise = recipe.pop('noise_reduction')
    return dict(recipe, v=1, white_balance=balance['mode'], white_balance_red=balance['shift_red'],
                white_balance_blue=balance['shift_blue'], high_iso_nr=noise,
                grain_roughness=grain['roughness'], grain_size=grain['size'])


def _decode(camera, name):
    """The recipe in the QR code on the LCD, unpacked by the X70 guide's own heatshrink decoder."""
    frame = Image.open(BytesIO(camera.capture().png())).convert('RGB')
    frame.save(camera.output / f'recipe-qr-{name}.png')
    code = zxingcpp.read_barcode(frame)
    assert code is not None, 'No QR code was found in the LCD frame'
    url = urlsplit(code.text)
    assert (url.scheme, url.netloc, url.path, url.query) == ('https', 'fujimod.com', '/recipe', ''), code.text
    assert url.fragment.startswith('?v1='), code.text
    payload = url.fragment.removeprefix('?v1=')
    return _flat(json.loads(unpack_heatshrink(base64.urlsafe_b64decode(payload + '=' * (-len(payload) % 4)))))


def _open_image_quality(camera):
    nav.open_page(camera)
    tab = nav.tab_index(camera, IMAGE_QUALITY)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)


def _stage(camera):
    return nav.local_int(camera, 'FM_RecipeQr_stage')


def _show(camera, guide, name, bank=None):
    """SHOW QR CODE, its code decoded and checked against stock, and BACK to the I.Q. list."""
    nav.goto_row(camera, ROW)
    assert _stage(camera) == IDLE
    with guide.step('Choose I.Q. > SHOW QR CODE'):
        camera.press('menu_ok', until=lambda: _stage(camera) in (READY, FAILED), description='the QR code page')
        assert _stage(camera) == READY, 'CANNOT SHOW QR CODE'
    with guide.step('Scan the QR code'):
        shown = _decode(camera, name)
    held = _stock_recipe(camera, bank)
    guide.report.setdefault('qr_codes', {})[name] = dict(shown=shown, stock=held)
    with guide.step('The QR code holds the settings stock holds'):
        assert {key: shown[key] for key in held} == held, (shown, held)
    with guide.step('Press DISP/BACK for the I.Q. list'):
        camera.press('back', until=lambda: _stage(camera) == IDLE, description='the QR code page to close')
        assert nav.page_open(camera) and nav.focused(camera)[0] == ROW
    return shown


def _step(caption):
    """The number a stock step caption shows ("+2", "0")."""
    return int(caption.replace('\u00b1', '').replace(' ', ''))


def _set_color(camera, guide, step):
    """Stock's COLOR through its I.Q. row: the choice whose conversion row holds `step`."""
    key = stock._row_of(stock._conv(camera, camera.setting_name('UI_SETP_STILLCOLOR')), 10 * step)
    opened = nav.open_picker(camera, 'COLOR')
    for _ in range(opened.choices):
        if nav.state(camera).choice_key == key:
            break
        nav.move_choice(camera, (nav.state(camera).choice + 1) % opened.choices)
    assert nav.state(camera).choice_key == key, (step, key)
    with guide.step(f'Set COLOR to {nav.choice_label(camera)}'):
        caption = nav.choice_label(camera)
        assert _step(caption) == step, (caption, step)      # stock's caption of the choice
        nav.apply_choice(camera, nav.state(camera).choice)
    nav.wait_row_shows(camera, 'COLOR', caption)


@card_files(FILES)
@walkthrough('Show the settings in use as a recipe QR code', feature='recipe_qr_export')
def recipe_qr(camera, guide):
    if camera.control_position('mode_dial') != 'M':
        camera.set_mode_dial('M')       # AUTO greys most I.Q. rows
    recipes = shared.Recipes(camera)
    names = recipes.names()
    recipe = names.index(RECIPE['name'].upper())
    _open_image_quality(camera)
    nav.goto_row(camera, 'RECIPES')
    shared._open(camera, recipes, names)
    if nav.state(camera).picker_current == recipe:      # OK on the held choice applies nothing
        shared._apply(camera, guide, recipes, names, 1 - recipe, 1 - recipe)
        shared._open(camera, recipes, names)
    shared._apply(camera, guide, recipes, names, recipe, recipe)

    first = _show(camera, guide, 'recipe')
    assert first == _flat(dict(RECIPE, name=RECIPE['name'].upper())), first
    _set_color(camera, guide, -2)
    changed = _show(camera, guide, 'changed')
    assert changed == dict(first, name='Custom', color=-2), (first, changed)
    nav.close_page(camera)

    camera.set_mode_dial('C1')
    _open_image_quality(camera)
    custom = _show(camera, guide, 'custom', C1)
    assert custom['name'] == 'Custom' and custom['film_simulation'] != changed['film_simulation'], custom
    live = _value(camera, stock._store(camera), 'UI_SETP_STILLCOLOR')
    step = 4 if custom['color'] != 4 else -4
    _set_color(camera, guide, step)
    captions = nav.row_values(camera, ('SHARPNESS', 'HIGH ISO NR'))
    assert [_step(text) for text in captions.values()] == [custom['sharpness'], custom['high_iso_nr']], captions
    followed = _show(camera, guide, 'custom-changed', C1)
    assert followed == dict(custom, color=step), (custom, followed)
    assert _value(camera, stock._store(camera), 'UI_SETP_STILLCOLOR') == live == -20, live     # C1's changed, not M's
    nav.close_page(camera)
    assert camera.focal_health().error == 0
