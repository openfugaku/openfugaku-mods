"""ZONE FOCUS through native input: the readout toggles, follows the aperture
ring and the lens, honors every circle-of-confusion and unit choice, SET
HYPERFOCAL moves the lens, and the settings survive a cold boot.

The oracle is floating-point (oracle.py), independent of lib/hyperfocal-distance; the raster
check compares the published pixels with the glyph atlas, as the snap-focus
badge guides do."""
from importlib import import_module
import json
import math
from pathlib import Path
import re

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import apply_menu_choice

from . import oracle
from tools.walkthroughs import saved_settings

_snap = import_module('decomp.mods.snap-focus.walkthroughs.distance')
_bindings = import_module('decomp.mods.snap-focus.walkthroughs.bindings')

ASSETS = Path(__file__).resolve().parents[1] / 'assets'
FIELDS = ('draws', 'drawn', 'pulses', 'n100', 'coc_um', 'focal_tenths', 'focus', 'near', 'far', 'hyperfocal')
WHITE, AMBER = (250, 250, 250), (245, 185, 66)
COC = {'STANDARD': 20, 'STRICT': 15}
SHOW = dict(readout='zone_readout_item', af='zone_in_af_item', coc='zone_coc_item', units='zone_units_item')
APERTURES = (('8', 800), ('16', 1600))


def view(camera):
    """What the last overlay render drew (struct zone_view)."""
    base = camera.symbols['zone_view']
    return {name: _snap._signed(camera, base + 4 * i) for i, name in enumerate(FIELDS)}


def text(camera):
    raw = camera.board.read_memory(camera.symbols['zone_text'], 40, 0)
    return raw.split(b'\0')[0].decode()


def lens_pulses(camera):
    lens = _snap._lens(camera)
    return lens['position'] - (0 if lens['direction'] == 1 else camera.word('snap_reversal_offset'))


def saved(camera, absent=None):
    """The zone_focus section of SETTINGS.JSN; absent when the readable file
    leaves it out (lib/settings omits an all-default section); None while the
    file cannot be read."""
    return saved_settings.section(camera, 'zone_focus', absent)


def setting(camera, key, default):
    """A saved value (the default when the section or key is left out), or
    None while SETTINGS.JSN cannot be read."""
    section = saved(camera, absent={})
    return None if section is None else section.get(key, default)


def _settled(camera):
    return not _snap._lens(camera)['motion']


def _numbers(string):
    """(value, unit) of every distance in a readout; infinity is None."""
    return [(None if token == '~' else float(token[:-2] if token.endswith('ft') else token[:-1]),
             'ft' if token.endswith('ft') else 'm') for token in re.findall(r'~|[\d.]+(?:ft|m)', string)]


def _glyph_check(camera, string, color):
    """The published pixels hold the readout's text in color, inside its box."""
    import numpy as np
    from PIL import Image
    pixels = _snap._pixels(camera)
    atlas = np.asarray(Image.open(ASSETS / 'glyphs.png').convert('RGBA'))
    metrics = json.loads((ASSETS / 'glyphs.json').read_text())
    glyphs = {glyph['ch']: glyph for glyph in metrics['glyphs']}
    pad = camera.word('zone_pad')
    width = sum(glyphs[ch]['advance'] for ch in string) + 2 * pad
    left = camera.word('zone_center_x') - width // 2 + pad
    top = camera.word('zone_top') + camera.word('zone_text_y')
    for ch in string:
        glyph = glyphs[ch]
        mask = atlas[:, glyph['x']:glyph['x'] + glyph['width'], 3] > 250
        if mask.any():
            drawn = pixels[top:top + metrics['height'], left:left + glyph['width']]
            agreement = (np.abs(drawn.astype(int) - np.array(color)).max(axis=2) < 5)[mask]
            assert agreement.size and float(agreement.mean()) > .9, ('Wrong readout glyph', string, ch)
        left += glyph['advance']


def _ink(camera):
    """Count of readout-colored pixels in the readout's box."""
    import numpy as np
    pixels = _snap._pixels(camera).astype(int)
    left = camera.word('zone_center_x') - 160
    box = pixels[camera.word('zone_top'):camera.word('zone_top') + camera.word('zone_box_h'), left:left + 320]
    near = lambda color: (np.abs(box - np.array(color)).max(axis=2) < 5).sum()
    return int(near(WHITE) + near(AMBER))


def absent(camera, guide, label):
    """The readout is not on screen (published pixels)."""
    camera.return_to_shooting()
    camera._capture(allow_selection_change=True)
    camera.set_display_level('standard')
    with guide.step(label):
        deadline = camera.board.virtual_ticks + 3 * _snap.TICKS_PER_SECOND
        while _ink(camera) >= 20:
            assert camera.board.virtual_ticks < deadline, 'The readout is still on screen'
            camera.advance(100_000)


def shown(camera, guide, label, *, feet=False, coc=None, n100=None):
    """Wait for the readout to follow the lens and aperture, then compare its
    numbers with the floating-point oracle and its pixels with the atlas."""
    camera.return_to_shooting()
    camera._capture(allow_selection_change=True)
    camera.set_display_level('standard')

    last = {}

    def current():
        v = view(camera)
        last.update(view=v, settled=_settled(camera), lens=lens_pulses(camera))
        return (v['drawn'] > 0 and last['settled'] and v['pulses'] == last['lens']
                and (n100 is None or v['n100'] == n100))
    try:
        camera.wait_until(current, 'ZONE FOCUS readout follows the lens', seconds=2)
    except TimeoutError as error:
        raise TimeoutError(f'{error}: {last}') from error
    with guide.step(label):
        v, string = view(camera), text(camera)
        if coc is not None:
            assert v['coc_um'] == coc, v
        n = v['n100'] / 100
        focus = oracle.lens_distance(v['pulses'])
        assert (v['focus'] == 0) == (focus >= 100000), (v, focus)
        assert v['focus'] == 0 or abs(v['focus'] - focus) <= 1, (v, focus)
        focus = v['focus'] or math.inf     # the limits follow the rounded distance the readout shows
        near, far = oracle.zone(focus, n, v['coc_um'] / 1000)
        h = oracle.hyperfocal(n, v['coc_um'] / 1000)
        assert abs(v['hyperfocal'] - h) <= 1, (v, h)
        assert abs(v['near'] - near) <= 2, (v, near)
        assert (v['far'] == 0) == (far == math.inf or far >= 100000), (v, far)
        if v['far']:
            assert abs(v['far'] - far) <= max(2, far * .0005), (v, far)
        unit = 'ft' if feet else 'm'
        values = _numbers(string)
        assert values and all(u == unit for value, u in values if value is not None), string
        scale = 304.8 if feet else 1000
        expected = [h] if focus == math.inf else [focus, near, far]
        for (value, _), mm in zip(values[-len(expected):], expected):
            if mm == math.inf or mm >= 100000:
                assert value is None, (string, mm)
            else:
                assert value is not None and abs(value * scale - mm) <= mm * .02 + scale * (.5 if value >= 10 else .06), (string, mm)
        hyper = focus == math.inf or .94 * h <= focus <= 1.06 * h
        assert ('HYPERFOCAL' in string or string.startswith('H ')) == hyper, (string, focus, h)
        deadline = camera.board.virtual_ticks + 5 * _snap.TICKS_PER_SECOND
        while True:
            try:
                _glyph_check(camera, string, AMBER if hyper else WHITE)
                break
            except AssertionError:
                if camera.board.virtual_ticks >= deadline:
                    raise
                camera.advance(50_000)
        camera.guide.report.setdefault('zone_focus', []).append(dict(label=label, text=string, view=v))
    return v


def enable(camera, guide):
    camera.set_focus_mode('mf')
    apply_menu_choice(camera, guide, SHOW['readout'], 1, 'ON')
    camera.return_to_shooting()             # the X-T20 saves settings once the menu has closed
    camera.wait_until(lambda: setting(camera, 'enabled', 'off') == 'on', 'ZONE READOUT saved', seconds=10)


def aperture(camera, guide, ring, n100):
    with guide.step(f'Turn the aperture ring to F{ring}'):
        camera.set_control_position('aperture_ring', ring, lambda: _snap._f_number(camera) == n100)


def move_to(camera, guide, index):
    """Focus at a MF SNAP FOCUS distance with the AE-L/AF-L button."""
    label, pulses, _ = _snap.DISTANCES[index]
    _snap._select(camera, guide, index)
    camera.return_to_shooting()
    with guide.step('Tap AE/AF-L'):
        camera.press('aeaf')
    camera.wait_until(lambda: _bindings.reached(camera, pulses), f'lens reaches {label}', seconds=10)


@walkthrough('Turn ZONE READOUT on and off', feature='zone_focus', role='hero',
             hero=ref(menu='zone_readout_item'))
def readout(camera, guide):
    camera.set_focus_mode('mf')
    absent(camera, guide, 'View manual focus with ZONE READOUT off')

    def on(camera, guide):
        shown(camera, guide, 'View the zone readout')
        camera.wait_until(lambda: setting(camera, 'enabled', 'off') == 'on', 'ON saved', seconds=10)
    apply_menu_choice(camera, guide, SHOW['readout'], 1, 'ON')
    camera.verify_option(SHOW['readout'], 1, on)

    def off(camera, guide):
        absent(camera, guide, 'View manual focus with ZONE READOUT off')
        camera.wait_until(lambda: setting(camera, 'enabled', 'off') == 'off', 'OFF saved', seconds=10)
    apply_menu_choice(camera, guide, SHOW['readout'], 0, 'OFF')
    camera.verify_option(SHOW['readout'], 0, off)


@walkthrough('Follow the aperture ring and the focus distance', feature='zone_focus')
def aperture_and_focus(camera, guide):
    enable(camera, guide)
    move_to(camera, guide, 2)                              # 1 m
    shown(camera, guide, 'View the zone at 1m', n100=_snap._f_number(camera))
    for ring, n100 in APERTURES:
        aperture(camera, guide, ring, n100)
        shown(camera, guide, f'View the zone at 1m, F{ring}', n100=n100)
    wide = view(camera)                                    # F16
    aperture(camera, guide, '8', 800)
    narrow = shown(camera, guide, 'View the zone at 1m, F8', n100=800)
    assert wide['near'] < narrow['near'] and (wide['far'] == 0 or wide['far'] > narrow['far'] > 0), (wide, narrow)
    for index in (4, 7):                                   # 2 m, 5 m
        move_to(camera, guide, index)
        shown(camera, guide, f'View the zone at {_snap.DISTANCES[index][0]}', n100=800)


@walkthrough('Set the hyperfocal distance for the aperture', feature='zone_focus')
def set_hyperfocal(camera, guide):
    enable(camera, guide)
    camera.return_to_shooting()
    buttons, wifi = ref(menu=0x2a), ref(menu=0x2a, key=5)
    with guide.step(t'Choose {buttons.path()}'):
        camera.select_menu_item(buttons)
    camera.open_menu_item(buttons)
    with guide.step(t'Choose {wifi.path(relative_to=buttons)}'):
        camera.select_menu_item(wifi)
    camera.open_menu_item(wifi)
    rows = camera.menu()['raw_items']
    key = camera.assignment_key('set_hyperfocal')
    with guide.step('Choose SET HYPERFOCAL'):
        camera.until(_bindings._assignment_direction(camera, key),
                     lambda menu: menu['selected_item']['value'] == key, len(rows))
    camera.press('menu')
    camera.return_to_shooting()
    move_to(camera, guide, 2)                              # start at 1 m
    for ring, n100 in APERTURES:
        aperture(camera, guide, ring, n100)
        coc = camera.word('snap_coc_um')
        target = oracle.snap_target(n100, coc)
        accepted = camera.word('zone_accepted')
        saved_target = _snap._signed(camera, camera.symbols['snap_target'])
        with guide.step('Press the Wi-Fi function button to set the hyperfocal distance'):
            camera.press('fn')
            camera.wait_until(lambda: camera.word('zone_accepted') == accepted + 1, 'SET HYPERFOCAL accepted', seconds=5)
        camera.wait_until(lambda: _bindings.reached(camera, target), f'lens reaches {target} pulses', seconds=10)
        assert camera.word('snap_hyperfocal_once') == 0 and camera.word('snap_hyperfocal') == 0
        assert _snap._signed(camera, camera.symbols['snap_target']) == saved_target, 'SNAP FOCUS target kept'
        v = shown(camera, guide, f'View the hyperfocal zone at F{ring}', n100=n100)
        assert v['far'] == 0 and v['near'] < v['hyperfocal'] * .55, v
        assert .94 * v['hyperfocal'] <= v['focus'] <= 1.06 * v['hyperfocal'], v
    camera.set_focus_mode('afs')
    refused = camera.word(camera.symbols['snap_log'] + 0x30)
    with guide.step('Press the Wi-Fi function button in AF'):
        camera.press('fn')
        camera.wait_until(lambda: camera.word(camera.symbols['snap_log'] + 0x30) == refused + 1,
                          'SET HYPERFOCAL refused outside MF', seconds=5)


@walkthrough('Prepare the zone readout at 1.5m', feature='zone_focus', role='test')
def zone_ready(camera, guide):
    enable(camera, guide)
    move_to(camera, guide, 3)
    shown(camera, guide, 'View the zone at 1.5m')


@walkthrough('Choose the circle of confusion', feature='zone_focus', role='hero',
             start_from=zone_ready, hero=ref(menu='zone_coc_item'))
def circle_of_confusion(camera, guide):
    for index, name in reversed(list(enumerate(COC))):     # a choice commits only when it changes the value
        def verify(camera, guide, name=name):
            v = shown(camera, guide, f'View the zone with {name}', coc=COC[name])
            camera.wait_until(lambda: setting(camera, 'coc', 'standard') == name.lower(),
                              f'{name} saved', seconds=10)
            return v
        apply_menu_choice(camera, guide, SHOW['coc'], index, f'{name} {COC[name] / 1000:.3f}')
        camera.verify_option(SHOW['coc'], index, verify)
    assert camera.word('snap_coc_um') == COC['STANDARD']


@walkthrough('Choose meters or feet', feature='zone_focus', role='hero',
             start_from=zone_ready, hero=ref(menu='zone_units_item'))
def units(camera, guide):
    for index, (name, feet) in reversed(list(enumerate((('METERS', False), ('FEET', True))))):
        def verify(camera, guide, name=name, feet=feet):
            shown(camera, guide, f'View the zone in {name.lower()}', feet=feet)
            camera.wait_until(lambda: setting(camera, 'units', 'meters') == name.lower(),
                              f'{name} saved', seconds=10)
        apply_menu_choice(camera, guide, SHOW['units'], index, name)
        camera.verify_option(SHOW['units'], index, verify)


@walkthrough('Show the readout in autofocus', feature='zone_focus', role='hero',
             hero=ref(menu='zone_in_af_item'))
def show_in_af(camera, guide):
    enable(camera, guide)
    camera.return_to_shooting()
    camera.set_focus_mode('afs')

    def visible(camera, guide):
        shown(camera, guide, 'View autofocus with the readout')
        camera.wait_until(lambda: setting(camera, 'in_af', 'off') == 'on', 'SHOW IN AF saved', seconds=10)
    apply_menu_choice(camera, guide, SHOW['af'], 1, 'ON')
    camera.verify_option(SHOW['af'], 1, visible)

    def hidden(camera, guide):
        absent(camera, guide, 'View autofocus without the readout')
        camera.wait_until(lambda: setting(camera, 'in_af', 'off') == 'off',
                          'SHOW IN AF OFF saved', seconds=10)
    apply_menu_choice(camera, guide, SHOW['af'], 0, 'OFF')
    camera.verify_option(SHOW['af'], 0, hidden)


@walkthrough('Keep ZONE FOCUS after turning the camera off and on', feature='zone_focus')
def power_cycle(camera, guide):
    camera.set_focus_mode('mf')
    for key, index, label in (('readout', 1, 'ON'), ('af', 1, 'ON'), ('coc', 1, 'STRICT 0.015'), ('units', 1, 'FEET')):
        apply_menu_choice(camera, guide, SHOW[key], index, label)
    expected = {'enabled': 'on', 'in_af': 'on', 'coc': 'strict', 'units': 'feet'}
    camera.wait_until(lambda: saved(camera) == expected, 'ZONE FOCUS saved', seconds=10)
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: tuple(camera.word(name) for name in ('zone_enabled', 'zone_in_af', 'zone_coc', 'zone_feet'))
                      == (1, 1, 1, 1), 'restore ZONE FOCUS', seconds=15)
    for key in SHOW:
        row = ref(menu=SHOW[key])
        camera.select_menu_item(row)
        camera.open_menu_item(row)
        with guide.step(f'Read {key} after restarting'):
            assert camera.menu()['selected_item']['value'] == 1
        camera.press('menu')
    shown(camera, guide, 'View the zone after restarting', feet=True, coc=15)

