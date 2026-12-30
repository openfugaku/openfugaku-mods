"""X-S10 3.11: ZONE FOCUS with the fitted lens, checked against stock's own values.

zone-focus/xp4 adds SET UP > ZONE FOCUS (ZONE READOUT, SHOW IN AF, CIRCLE OF CONFUSION, UNITS) and draws the
readout on the shooting display in MF; snap-focus/xp4 gives REC BUTTON the trigger SET HYPERFOCAL. Every expected
value is read from stock, not from the mod:

- the focus distance is the one stock's shooting task hands its own MF distance indicator: the u16 millimeters of
  the UI's copy (`*(0x02d9b7e8 + 0xac8) + 0x161c`, written by 0x022082dc before UI event 0x8043). The mod reads the
  shooting task's block (`lens_focus_distance_report`), so the two are read from different stores;
- the F-number is stock's stored aperture setting (settings bank 0 + 0x114, 100 x N), after the guide turns the
  lens aperture ring to F5.6, and the focal length is the fitted lens's own at its zoom position: neither is the
  word the mod reads (the display record's F-number, the lens focal length bytes);
- the zone is computed here from those stock values with the usual depth-of-field formulas;
- after SET HYPERFOCAL the lens is where stock's lens service resolved the request, and the distance stock then
  reports is the one asked for, within the lens's distance table step;
- with ZONE READOUT back OFF the stock settings bank (targets/xs10-311.json audit.persistent.settings_bank0),
  FOCUS MODE and the lens position are byte for byte what they were before it was turned on.

The emulator's lens has no focus ring to turn, so the distance changes here only through the body's own drive.
Fitted lens: the X-S10 adapter's stock lens (`fitted_lens`)."""
from functools import cache
import json
from pathlib import Path
import struct

from fujimod.walkthroughs import walkthrough

from decomp.mods.controls.walkthroughs.bodies.xs10_menu import REC, choose
from emulator.viewer.xe4_201.walkthrough import fitted_lens
from emulator.viewer.xs10_311 import focal_nav as nav

ROOT = Path(__file__).resolve().parents[5]
SET_UP, GROUP = 'SET UP', 'ZONE FOCUS'
# Row caption, the mod variable it sets and its choices in list order (zone-focus/menu.c).
ROWS = (('ZONE READOUT', 'zone_enabled', ['OFF', 'ON']),
        ('SHOW IN AF', 'zone_in_af', ['OFF', 'ON']),
        ('CIRCLE OF CONFUSION', 'zone_coc', ['STANDARD 0.020', 'STRICT 0.015']),
        ('UNITS', 'zone_feet', ['METERS', 'FEET']))
UI_SHARED, UI_SHARED_POINTER, UI_DISTANCE_MM = 0x02d9b7e8, 0xac8, 0x161c   # stock 0x022082dc
BANK_F_NUMBER_100 = 0x114        # settings bank 0: the stored aperture, 100 x N (follows the lens aperture ring)
LENS_PART, LENS_MODEL = 'xf16-80-lens', 'XF16-80mmF4 R OIS WR'
MODE_DIAL = 'M'                  # the emulator runs the live view several times slower at the boot position, AUTO
RING_F_TENTHS = 56               # the aperture ring stop the guide sets: F5.6
UNRESOLVED = -32768              # lens_resolved_focus_target before any SNAPMF request
SECONDS = 3.0
COC_UM = 20                      # CIRCLE OF CONFUSION STANDARD
CYAN, WHITE = (0x70, 0xc4, 0xf5), (0xfa, 0xfa, 0xfa)    # the bar's zone and focus tick (zone-focus/draw.c)
BAR_H = 6
# struct zone_view (zone.h): draws, drawn, pulses, n100, coc_um, focal_tenths, then focus, near, far, hyperfocal.
VIEW = struct.Struct('<2Ii3I4I')


@cache
def _target():
    return json.loads((ROOT / 'decomp/mods/targets/xs10-311.json').read_text())


def _symbol(name):
    return int(_target()['symbols'][name], 0)


def _s16(camera, name):
    return struct.unpack('<h', camera.read(_symbol(name), 2))[0]


def _word(camera, name, signed=False):
    return struct.unpack('<i' if signed else '<I', camera.read(camera.mod_address(name), 4))[0]


def _view(camera):
    names = ('draws', 'drawn', 'pulses', 'n100', 'coc_um', 'focal_tenths', 'focus_mm', 'near_mm', 'far_mm',
             'hyperfocal_mm')
    return dict(zip(names, VIEW.unpack(camera.read(camera.mod_address('zone_view'), VIEW.size))))


def _text(camera):
    return bytes(camera.read(camera.mod_address('zone_text'), 40)).split(b'\0')[0].decode('ascii')


def _stock_distance_mm(camera):
    """The distance stock's UI holds for its own MF distance indicator."""
    shared, = struct.unpack('<I', camera.read(UI_SHARED + UI_SHARED_POINTER, 4))
    return struct.unpack('<H', camera.read(shared + UI_DISTANCE_MM, 2))[0]


def _bank():
    bank = _target()['audit']['persistent']['settings_bank0']
    return tuple(int(str(bank[key]), 0) for key in ('address', 'size'))


def _stock_f_number_100(camera):
    """Stock's stored aperture setting, as 100 x the F-number."""
    return struct.unpack('<H', camera.read(_bank()[0] + BANK_F_NUMBER_100, 2))[0]


def _lens_focal_mm(camera):
    """The fitted lens's focal length at the zoom step the emulator holds it at (the adapter's lens.json): the
    catalog part's optics, which the mod does not read."""
    lens = camera.observe_lens()
    held = json.loads((ROOT / 'emulator/viewer/xs10_311/lens.json').read_text())['data']['zoom_step']
    assert lens['model'] == LENS_MODEL and held == 0, (lens, held)
    optics = json.loads((ROOT / 'fujimod/catalog/parts' / LENS_PART / 'part.json').read_text())
    return optics['model']['interface']['optics']['focal_mm'][0]


# A u16 of the settings bank that stock rewrites by itself while the shooting screen is up; what it measures is
# not identified. On a boot with no zone-focus in the build and no menu opened it read 725, 725, 824, 1024 and 725
# across five memory captures (aperture ring A, F5.6, F11, A, F8), and four other stock words outside the bank
# held the same value each time. It is left out of the byte comparison and its values are printed instead.
STOCK_LIVE = range(0x7a7c, 0x7a7e)


def _bank_changes(before, after):
    """Offsets of the settings bank bytes that differ between two `_stock_state`s, stock's live field aside."""
    return [offset for offset, (a, b) in enumerate(zip(before['bank'], after['bank']))
            if a != b and offset not in STOCK_LIVE]


def _live(state):
    return int.from_bytes(state['bank'][STOCK_LIVE.start:STOCK_LIVE.stop], 'little')


def _stock_state(camera):
    return dict(bank=bytes(camera.read(*_bank())), focus_mode=camera.read(_symbol('input_focus_mode'), 1)[0],
                position=_s16(camera, 'lens_body_focus_position'))


def _manual_focus_at_f56(camera, guide):
    if camera.control_position('mode_dial') != MODE_DIAL:
        with guide.step('Turn the mode dial to M'):
            camera.set_mode_dial(MODE_DIAL)
    with guide.step('Choose MF'):
        camera.set_focus_mode('mf')
    with guide.step('Turn the lens aperture ring to F5.6'):
        camera.board.set_lens_aperture_ring(RING_F_TENTHS)
        camera.wait_until(lambda: _stock_f_number_100(camera) == RING_F_TENTHS * 10, 'stock to store F5.6',
                          seconds=SECONDS)


def _zone(focus_mm, focal_mm, f_number, coc_um):
    """Hyperfocal distance and near and far limits in millimeters (far None: infinity)."""
    coc = coc_um / 1000
    hyperfocal = focal_mm * focal_mm / (f_number * coc) + focal_mm
    spread = focus_mm * (focus_mm - focal_mm)
    near = focus_mm - spread / (hyperfocal + focus_mm - 2 * focal_mm)
    far = None if focus_mm >= hyperfocal else focus_mm + spread / (hyperfocal - focus_mm)
    return hyperfocal, near, far


def _inks(camera):
    """Where the newest rear frame holds the bar's zone ink and its tick ink (two boolean pictures)."""
    import numpy as np
    frame = camera.capture()
    width, height = frame.width, frame.height
    pixels = np.array(camera.pixels((0, 0, width, height)), dtype=int).reshape(height, width, 3)
    return tuple(np.abs(pixels - np.array(colour)).max(axis=2) <= 6 for colour in (CYAN, WHITE))


def _bar(camera, without):
    """(zone pixels, focus tick pixels) the readout's bar adds to the shooting display `without` it (`_inks`): the
    zone ink, and the tick's ink in the four rows above the bar, which only the tick reaches."""
    zone, tick = _inks(camera)
    zone &= ~without[0]
    rows = zone.any(axis=1).nonzero()[0]
    if not rows.size:
        return 0, 0
    above = slice(max(rows[0] - 4, 0), rows[0])
    return int(zone.sum()), int((tick[above] & ~without[1][above]).sum())


def _page(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, GROUP)


def _set_readout(camera, guide, choice, page_open=False):
    """ZONE READOUT OFF or ON from the shooting screen or from its open page, and to the shooting screen."""
    index = ROWS[0][2].index(choice)
    with guide.step(f'Choose {SET_UP} > {GROUP} > ZONE READOUT > {choice}'):
        if not page_open:
            _page(camera)
        nav.open_picker(camera, 'ZONE READOUT')
        nav.move_choice(camera, index)
        assert nav.choice_label(camera) == choice, nav.choice_label(camera)
        nav.apply_choice(camera, index)
        nav.wait_row_shows(camera, 'ZONE READOUT', choice)
        nav.close_page(camera)
    assert camera.focal_health().error == 0 and _word(camera, 'zone_enabled') == index


def _check_readout(camera, guide, title, since, without):
    """The readout against stock's distance, aperture and focal length, once it has drawn stock's current distance
    after draw number `since`; returns what it shows."""
    with guide.step(title):
        camera.wait_until(lambda: _view(camera)['drawn'] > since
                          and _view(camera)['focus_mm'] == _stock_distance_mm(camera),
                          'the readout to draw the distance stock reports', seconds=SECONDS)
        view, stock_mm, stock_f = _view(camera), _stock_distance_mm(camera), _stock_f_number_100(camera)
        focal_mm = _lens_focal_mm(camera)
        assert view['focus_mm'] == stock_mm, (view, stock_mm)
        assert view['n100'] == stock_f, (view, stock_f)
        assert view['focal_tenths'] == round(10 * focal_mm), (view, focal_mm)
        hyperfocal, near, far = _zone(stock_mm, focal_mm, stock_f / 100, COC_UM)
        assert abs(view['hyperfocal_mm'] - hyperfocal) <= 1, (view, hyperfocal)
        assert abs(view['near_mm'] - near) <= 1, (view, near)
        # The far limit grows without bound toward the hyperfocal distance, so its rounding is relative.
        assert (view['far_mm'] == 0 if far is None or far >= 100000
                else abs(view['far_mm'] - far) <= max(1, far / 200)), (view, far)
        zone, tick = _bar(camera, without)
        assert zone > 0 and tick > 0, ('the bar is not on the screen', zone, tick)
        shown = dict(view, text=_text(camera), stock_distance_mm=stock_mm, stock_f_number_100=stock_f,
                     lens_focal_mm=focal_mm, bar_zone_pixels=zone, bar_tick_pixels=tick)
        guide.report.setdefault('zone_readout', []).append(shown)
        print('zone-focus readout:', title, shown, flush=True)
    return shown


@fitted_lens
@walkthrough('Read the focus zone on the X-S10', role='test')
def zone_readout(camera, guide):
    _manual_focus_at_f56(camera, guide)
    before = _stock_state(camera)
    assert before['focus_mode'] == 0, before['focus_mode']
    with guide.step('The shooting display without the readout'):
        assert _word(camera, 'zone_enabled') == 0
        without = _inks(camera)

    _page(camera)
    for label, name, captions in ROWS:
        names = nav.walk_picker(camera, guide, label, lambda name=name: nav.mod_int(camera, name))
        assert names == captions, (label, names)
    assert [_word(camera, name) for _, name, _ in ROWS] == [0, 0, 0, 0]
    drawn = _view(camera)['drawn']
    assert drawn == 0, ('the readout drew while its page was open', _view(camera))
    _set_readout(camera, guide, 'ON', page_open=True)   # finding the page again takes many slow key presses
    shown = _check_readout(camera, guide, 'View the zone readout in MF', drawn, without)
    assert shown['text'], shown
    with guide.step('Stock state with the readout on'):
        lit = _stock_state(camera)
        changed = _bank_changes(before, lit)
        print('zone-focus with the readout on: bank bytes changed', [hex(offset) for offset in changed[:16]],
              'stock live field', _live(before), _live(lit), flush=True)
        assert not changed, ('drawing the readout changed stock settings bank bytes', [hex(o) for o in changed[:16]])
        assert (lit['focus_mode'], lit['position']) == (before['focus_mode'], before['position'])

    _set_readout(camera, guide, 'OFF')
    with guide.step('The shooting display after ZONE READOUT OFF'):
        assert _bar(camera, without) == (0, 0), _bar(camera, without)
        after = _stock_state(camera)
        differing = _bank_changes(before, after)
        print('zone-focus after ZONE READOUT OFF: bank bytes compared', len(before['bank']), 'changed',
              [hex(offset) for offset in differing[:16]], 'stock live field', _live(before), _live(after),
              'focus mode', before['focus_mode'], after['focus_mode'],
              'lens position', before['position'], after['position'], flush=True)
        assert not differing, ('stock settings bank bytes changed', [hex(offset) for offset in differing[:16]])
        assert (after['focus_mode'], after['position']) == (before['focus_mode'], before['position']), (
            after['focus_mode'], after['position'])


def _binding(camera):
    return struct.unpack('<i', camera.read(camera.mod_address('fujimod_bindings') + 4 * REC, 4))[0]


def _left_to_stock(camera):
    """lib/bindings' count of a bound control's presses it left to stock."""
    return camera.word(camera.mod_address('bindings_xp4_counts') + 8)


@fitted_lens
@walkthrough('Set the hyperfocal distance with the movie record button on the X-S10', role='test')
def set_hyperfocal(camera, guide):
    _manual_focus_at_f56(camera, guide)
    with guide.step('The shooting display without the readout'):
        without = _inks(camera)
    choose(camera, guide, REC, 'SET HYPERFOCAL')
    binding = _binding(camera)
    assert binding != 0
    _set_readout(camera, guide, 'ON')
    first = _check_readout(camera, guide, 'View the zone readout before SET HYPERFOCAL', 0, without)
    start = _s16(camera, 'lens_body_focus_position')
    assert _word(camera, 'FM_FocusXp4_presetMoves') == 0 and _s16(camera, 'lens_resolved_focus_target') == UNRESOLVED

    drawn = _view(camera)['drawn']
    with guide.step('Press the movie record button in MF'):
        camera.press('movie_recording_button', until=False)
    camera.wait_until(lambda: _word(camera, 'FM_FocusXp4_presetMoves') == 1 or _word(camera, 'FM_FocusXp4_presetRefusal') != 0,
                      'SET HYPERFOCAL to post its request', seconds=SECONDS)
    target_mm = _word(camera, 'FM_FocusXp4_presetTarget', signed=True)
    assert (_word(camera, 'FM_FocusXp4_presetMoves'), _word(camera, 'FM_FocusXp4_presetRefusal')) == (1, 0), (
        'SET HYPERFOCAL was refused', _word(camera, 'FM_FocusXp4_presetRefusal'), target_mm)

    def arrived():
        resolved = _s16(camera, 'lens_resolved_focus_target')
        return resolved != UNRESOLVED and _s16(camera, 'lens_body_focus_position') == resolved

    camera.wait_until(arrived, 'the lens to reach the resolved hyperfocal target', seconds=SECONDS)
    camera.wait_until(lambda: _stock_distance_mm(camera) != first['stock_distance_mm'],
                      'stock to report the new distance', seconds=SECONDS)
    with guide.step('The lens is at the hyperfocal distance stock reports'):
        hyperfocal, _, _ = _zone(first['stock_distance_mm'], first['lens_focal_mm'],
                                 first['stock_f_number_100'] / 100, COC_UM)
        resolved, stock_mm = _s16(camera, 'lens_resolved_focus_target'), _stock_distance_mm(camera)
        lens = camera.observe_lens()
        assert abs(target_mm - hyperfocal) <= 1, (target_mm, hyperfocal)
        assert lens['body_focus_position'] == resolved != start, (lens, resolved, start)
        assert _word(camera, 'snap_target', signed=True) == 1000, 'SET HYPERFOCAL changed the saved distance'
        guide.report['set_hyperfocal'] = dict(
            requested_mm=target_mm, stock_reported_mm=stock_mm, start_mm=first['stock_distance_mm'],
            reference=_word(camera, 'FM_FocusXp4_presetReference', signed=True), resolved=resolved, start=start)
        print('zone-focus SET HYPERFOCAL:', guide.report['set_hyperfocal'], flush=True)
        # The lens's distance table step around the target: stock reports the table's distance for the position.
        assert abs(stock_mm - target_mm) <= target_mm * 4 // 100, (stock_mm, target_mm)
    second = _check_readout(camera, guide, 'View the zone readout at the hyperfocal distance', drawn, without)
    assert second['focus_mm'] == _stock_distance_mm(camera) != first['focus_mm'], (first, second)

    with guide.step('Choose AF-S'):
        camera.set_focus_mode('afs')
    with guide.step('In AF-S the readout is hidden'):
        assert _bar(camera, without)[0] == 0, _bar(camera, without)
        assert _binding(camera) == binding, (_binding(camera), binding)
    # The last step: a movie started from a still mode records no time on this board, so the guide does not end it.
    still, left = camera.record_mode(), _left_to_stock(camera)
    with guide.step('Press the movie record button in AF-S'):
        camera.press('movie_recording_button', until=False)
    camera.wait_until(lambda: camera.record_mode() != still, "stock's movie recording to start", seconds=SECONDS)
    with guide.step('In AF-S the button starts a movie and SET HYPERFOCAL does nothing'):
        assert _left_to_stock(camera) == left + 1, (_left_to_stock(camera), left)
        assert _word(camera, 'FM_FocusXp4_presetMoves') == 1 and _s16(camera, 'lens_resolved_focus_target') == resolved
