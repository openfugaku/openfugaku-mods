"""MF SNAP FOCUS on the X-T20: every distance of the menu row, the badge in live view and a tap that focuses.

The saved target is a distance in millimeters (xpp/units.h) and does not depend on the lens. The badge shows
it in manual focus; the button is Q, bound to SNAP FOCUS by the card's settings file."""
from io import BytesIO
import json
from pathlib import Path

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.fixtures import card_files, settings_loaded
from tools.walkthroughs.settings_save import wait_loaded
from tools.walkthroughs.value_items import choose_value

ITEM = 'snap_focus_distance_item'
INFINITY = 65535
# choices.c DISTANCES: the label and the target in millimeters. OFF and HYPERFOCAL keep the target.
CHOICES = (('OFF', None), ('0.3m', 300), ('1m', 1000), ('1.5m', 1500), ('2m', 2000), ('2.5m', 2500),
           ('3.5m', 3500), ('5m', 5000), ('INF', INFINITY), ('HYPERFOCAL', None))
OFF, HYPERFOCAL = 0, len(CHOICES) - 1
ASSETS = Path(__file__).parents[3] / 'lib/focus/camera/preset-mark/assets'
CYAN = 112, 196, 245
# struct snap_log (snap_focus.h).
SHORT_PRESSES, SNAPS, AT_TARGET, REFUSED = 0x1c, 0x28, 0x2c, 0x30
Q_CARD = {'FUJIMOD/SETTINGS.JSN': json.dumps({'controls': {'dial': {
    'version': 3, 'quick_menu_button': {'action': 'snap_focus'}}}}, separators=(',', ':')).encode('ascii')}


def lcd(camera):
    return np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'))


def near(pixels, color, tolerance=5):
    return np.abs(pixels.astype(int) - np.array(color)).max(axis=2) < tolerance


def badge(camera, text):
    """Whether the LCD shows the armed badge starting with `text`, or no badge at all for None."""
    pixels = lcd(camera)
    # lib/focus/xpp/preset/view.c: above XPP_OSD_LCD_SNAP_BADGE_FLOOR (targets/xt20-211.h). x and y are shared defaults.
    h = camera.word('snap_badge_h')
    x, y = 82 + camera.word('snap_badge_x') - 84, 360 - h - 4 + camera.word('snap_badge_y') - 372
    box = near(pixels[y:y + h, x:x + 160], CYAN)
    if text is None:
        return not box[0].any()
    atlas = np.asarray(Image.open(ASSETS / 'glyphs.png').convert('RGBA'))[:, :, 3] > 250
    glyphs = {glyph['ch']: glyph for glyph in json.loads((ASSETS / 'glyphs.json').read_text())['glyphs']}
    column, row = camera.word('snap_label_x'), camera.word('snap_label_y')
    for char in text:
        glyph = glyphs[char]
        ink = atlas[:, glyph['x']:glyph['x'] + glyph['width']]
        drawn = box[row:row + ink.shape[0], column:column + ink.shape[1]]
        if ink.any() and drawn[ink].mean() < .9:
            return False
        column += glyph['advance']
    # The outline is as wide as the label with its padding.
    return bool(box[0, :column + camera.word('snap_label_pad')].all())


def view_badge(camera, guide, title, text):
    # Stock's dial hint can take the badge's place for a few seconds.
    camera.wait_until(lambda: badge(camera, text), f'the badge {text!r}', seconds=8)
    with guide.step(title):
        assert badge(camera, text), text


def saved(camera, index, target):
    """The card's snap_focus section; the codec writes only what differs from the defaults (1 m, on)."""
    document = saved_settings.section(camera, 'snap_focus', {})
    return document is not None and (
        document.get('enabled', True) == bool(index)
        and document.get('hyperfocal', False) == (index == HYPERFOCAL or index == OFF and bool(camera.word('snap_hyperfocal')))
        and round(document.get('distance_m', 1) * 1000) == (0 if target == INFINITY else target))


def choose_and_view(camera, guide, index):
    label, millimeters = CHOICES[index]
    target = camera.word('snap_target') if millimeters is None else millimeters
    choose_value(camera, guide, ITEM, index, 'MF SNAP FOCUS ' + label)

    def verify(camera, guide):
        camera.return_to_shooting()
        assert camera.word('snap_enabled') == bool(index) and camera.word('snap_target') == target
        assert index == OFF or camera.word('snap_hyperfocal') == (index == HYPERFOCAL)
        camera.wait_until(lambda: saved(camera, index, target), f'{label} saved', seconds=15)
        if index == HYPERFOCAL:
            return hyperfocal_badge(camera, guide)
        text = None if index == OFF else label
        view_badge(camera, guide, 'View live view without a preset' if text is None else f'View the {label} preset', text)

    camera.verify_option(ITEM, index, verify)


def hyperfocal_badge(camera, guide):
    """H and a distance that comes from the lens: H = f² / (N c) + f, so more than its focal length."""
    view_badge(camera, guide, 'View the hyperfocal preset', 'H ')


def _distances(first, stop):
    @walkthrough(f'Choose MF SNAP FOCUS {CHOICES[first][0]} to {CHOICES[stop - 1][0]}')
    def distances(camera, guide):
        camera.set_focus_mode('mf')
        camera.set_display_level('standard')
        wait_loaded(camera)
        # 1 m is the default: choose it after another distance, so that it is a change.
        for index in (*range(first, stop)[1:], first):
            choose_and_view(camera, guide, index)
    distances.walkthrough_factory = True
    return distances


near_distances = _distances(1, 5)
far_distances = _distances(5, 9)


@walkthrough('Turn MF SNAP FOCUS off and on again')
def off(camera, guide):
    camera.set_focus_mode('mf')
    camera.set_display_level('standard')
    wait_loaded(camera)
    for index in (OFF, 4):
        choose_and_view(camera, guide, index)


# HYPERFOCAL's badge and the tap's move start from the focus position the lens reports. The emulated X-T20
# lens reports none (tools/walkthroughs/XPP.md), so `hyperfocal` and `tap` fail until it does.
@walkthrough('Choose MF SNAP FOCUS HYPERFOCAL')
def hyperfocal(camera, guide):
    camera.set_focus_mode('mf')
    camera.set_display_level('standard')
    wait_loaded(camera)
    choose_and_view(camera, guide, HYPERFOCAL)


@card_files(Q_CARD)
@walkthrough('Tap a button to focus at the preset')
def tap(camera, guide):
    camera.set_focus_mode('mf')
    camera.set_display_level('standard')
    wait_loaded(camera)
    log = camera.symbols['snap_log']

    def counts():
        return {name: camera.word(log + offset) for name, offset in
                dict(short=SHORT_PRESSES, snaps=SNAPS, at=AT_TARGET, refused=REFUSED).items()}

    def position():
        return camera._lens_line()['focus']

    seen = []
    for index in (8, 2):
        choose_value(camera, guide, ITEM, index, 'MF SNAP FOCUS ' + CHOICES[index][0])
        camera.return_to_shooting()
        before = counts()
        with guide.step(f'Tap Q to focus at {CHOICES[index][0]}'):
            camera.tap_physical('quick_menu_button')
            camera.wait_until(lambda: counts()['short'] > before['short'], 'the tap', seconds=3)
            camera.wait_until(lambda: camera._lens_line()['drive_until'] is None, 'the lens at rest', seconds=5)
        seen.append(dict(choice=CHOICES[index][0], before=before, after=counts(), position=position()))
        guide.report['snap'] = dict(seen=seen, refusal=camera.word('snap_refusal_stage'))
        assert seen[-1]['after']['snaps'] == before['snaps'] + 1, guide.report['snap']
    assert seen[0]['position'] != seen[1]['position'], seen


@walkthrough('Start the camera in manual focus with a saved preset', role='test', feature='snap_focus')
def restart(camera, guide):
    camera.set_focus_mode('mf')
    camera.set_display_level('standard')
    wait_loaded(camera)
    choose_and_view(camera, guide, 4)
    with guide.fixture('Turn the camera off and on with the focus switch on M'):
        camera.restart_with_sd_card()
    camera.set_display_level('standard')
    settings_loaded(camera, 'snap_settings')
    with guide.step('View the 2m preset after the start'):
        assert camera.control_position('focus_mode_selector') == 'M'
        assert camera.word('snap_enabled') == 1 and camera.word('snap_target') == 2000
        assert badge(camera, '2m')
