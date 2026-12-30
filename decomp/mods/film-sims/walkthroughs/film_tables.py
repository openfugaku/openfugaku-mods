"""A film's built-in table (lib/film-tables), in a build with the film-tables-test fixture: ETERNA carries a test table
that lifts the shadows by up to 4 levels and turns the chroma with luma, ETERNA BLEACH the identity table, and PROVIA
none. Each guide shoots its film, then the same scene in continuous drive: the burst frame runs the same passes and
is the photograph's pixels, but for the light between the two frames' programmed curtain points. At every other
COLOR CHROME EFFECT x FX BLUE setting, COLOR CHROME runs after the identity table, in the table's walk, and alone on
PROVIA; either way the photograph's luma drop from the film's COLOR CHROME OFF photograph follows lib/color-chrome's
law for the film's codes. After the identity table the burst has its own guide, at the strongest setting. At COLOR +2
the test table acts before COLOR: the photograph's chroma is its COLOR 0 photograph's scaled by COLOR's level about
neutral, and its luma is the same."""
from functools import cache
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import sys

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools import still_timing_record
from tools.walkthroughs.developed_effects import _jpeg_of
from tools.walkthroughs.drive import hold_burst, select_burst_drive
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import choose_film
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus, select_choice
from tools.walkthroughs.target import built

from decomp.mods.lib.color_chrome import law  # noqa: E402
from tools.walkthroughs import saved_settings

ORDER = 60
CHROME_ORDER = 100
FILM_FIRST = 14     # lib/films: its own films, from here, develop working codes, which take COLOR CHROME's working law
LEVELS = ('OFF', 'WEAK', 'STRONG')
WIDTH, HEIGHT = 4896, 3264
COLOR = ref(menu='ui_shooting_menu_node', key=3)
COLOR_PLUS_TWO, COLOR_PLUS_TWO_LEVEL = 2, 141   # the row's value (+2 +1 0 -1 -2, or +4 ... -4 with tone-steps) and chroma level


@cache
def scene_rgb():
    """A hue wheel over a luma ramp: every table cell sees pixels."""
    yy, xx = np.mgrid[0:HEIGHT, 0:WIDTH].astype(np.float32)
    h = 2 * np.pi * xx / WIDTH
    luma = 20 + 200 * yy / HEIGHT
    rgb = np.stack([luma * (1 + 0.5 * np.cos(h + k * 2.094)) / 1.5 for k in range(3)], -1)
    return np.clip(rgb, 0, 255).astype(np.uint8).tobytes()


# Stock programs the curtains on a 1485-clock line for a single and an 811-clock line for a burst, so one shutter speed
# has two nearly equal exposures: X-E2S cards 62 and 65 at 1/15, 62.370 and 62.379 ms.
BURST_LINE_SECONDS = 811 / 33e6


def raw_exposure(camera):
    """The light of the latest RAW: the seconds between its curtains' programmed points, gain and aperture."""
    state, = json.loads(camera.board.native.device_state_values('exr2-isp-image-input'))
    exposure = state['state']['raw_exposure']
    return dict(exposure['exposure'], aperture_squared=exposure['aperture_squared'])


def check_burst_frame(found, single, burst):
    """The burst frame differs from the photograph by no more than its light does: a share of full scale."""
    seconds = single.pop('seconds'), burst.pop('seconds')
    found.update(seconds=seconds, burst_bound=255 * abs(seconds[1] / seconds[0] - 1))
    assert single == burst and abs(seconds[1] - seconds[0]) < BURST_LINE_SECONDS, ('one exposure', single, burst, found)
    assert found['burst_abs'] <= found['burst_bound'], ('the burst frame is the photograph', found)


def photograph(camera, guide, path, label):
    data = camera.card_file(path)
    (guide.output / f'{label}.jpg').write_bytes(data)
    passes = still_timing_record.read(camera)['passes']
    guide.report.setdefault('film_table_photos', {})[label] = dict(sha256=sha256(data).hexdigest(), passes=passes)
    image = Image.open(BytesIO(data))
    image.draft('YCbCr', image.size)              # the encoded YCbCr, without an RGB round trip that clips chroma
    assert image.mode == 'YCbCr', image.mode
    return np.asarray(image, np.float32), passes.get(ORDER, 0)


def _guide(name, film, check, chrome=None, burst=True, chrome_off=True):
    def run(camera, guide):
        manual_focus(camera, guide)
        camera.prepare_still_capture()
        with guide.fixture('A hue wheel over a luma ramp'):
            camera.set_scene_rgb(WIDTH, HEIGHT, scene_rgb())
        index = next(i for i, entry in enumerate(catalog(camera).films) if entry.value == film)
        choose_film(camera, guide, index)
        camera.return_to_shooting()
        assert selected_film(camera) == film
        if chrome:
            if chrome_off:
                off, _ = photograph(camera, guide, _jpeg_of(camera, camera.take_photo())['path'], 'chrome_off')
            for item, level in zip(('color_chrome_effect_item', 'color_chrome_blue_item'), chrome):
                if level:
                    apply_menu_choice(camera, guide, item, level, LEVELS[level])
            camera.return_to_shooting()
        single, ran = photograph(camera, guide, _jpeg_of(camera, camera.take_photo())['path'], 'single')
        single_exposure = raw_exposure(camera)
        status = camera.word(camera.symbols['color_chrome_last_status']) if chrome else None
        chrome_ran = guide.report['film_table_photos']['single']['passes'].get(CHROME_ORDER, 0)
        found = guide.report['comparison'] = dict(single_counts=ran)
        if chrome:
            found.update(chrome_status=status, chrome_counts=chrome_ran)
            if chrome_off:
                found.update(_chrome_error(single, off, *chrome, working=film >= FILM_FIRST))
        if burst:
            camera.return_to_shooting()
            select_burst_drive(camera, guide)
            frame, burst_ran = photograph(camera, guide, hold_burst(camera, guide, 2)[-1], 'burst')
            burst_exposure = raw_exposure(camera)
            with guide.step(f'Compare the photograph with its burst frame ({name})'):
                found.update(burst_abs=float(np.abs(single - frame).mean()), burst_counts=burst_ran)
                check_burst_frame(found, single_exposure, burst_exposure)
                assert (ran > 3000) == (burst_ran > 3000), ('the burst frame runs the same passes', found)
        check(ran, found)
    run.__name__ = name
    return still_capture_inputs(walkthrough(f'Shoot with the {name.replace("_", " ")}')(run))


def _chrome_error(single, off, effect, blue, working):
    """The photograph's luma drop from its COLOR CHROME OFF photograph against law.py's integer model on that
    photograph's pairs."""
    pairs = np.rint(np.stack([off[:, 0::2, 0], off[:, 1::2, 0], (off[:, 0::2, 1] + off[:, 1::2, 1]) / 2,
                              (off[:, 0::2, 2] + off[:, 1::2, 2]) / 2], -1)).astype(np.uint8)
    tables = law.tables(law.config(law.load(), effect, blue, working=working))
    predicted = law.apply(pairs, *tables)[..., :2].astype(np.float32)
    drop = np.stack([off[:, 0::2, 0] - single[:, 0::2, 0], off[:, 1::2, 0] - single[:, 1::2, 0]], -1)
    expected = pairs[..., :2] - predicted
    return dict(mean_drop=float(drop.mean()), predicted_drop=float(expected.mean()),
                drop_error=float(np.abs(drop - expected).mean()))


def set_color(camera, guide, value):
    """COLOR from SHOOTING MENU: the row labeled with value (+2 +1 0 -1 -2; +4 ... -4 with tone-steps)."""
    camera.select_menu_item(COLOR)
    camera.open_menu_item(COLOR)
    rows = camera.menu()['raw_items']
    with guide.step(f'COLOR {value:+d}' if value else 'COLOR 0'):
        select_choice(camera, rows[(len(rows) // 2) - value]['value'])
    camera.press('menu')
    camera.return_to_shooting()


def _test_table_color(camera, guide):
    """ETERNA's test table at COLOR 0 and +2: the table acts before COLOR, so the +2 photograph is the 0 one with its
    chroma scaled by 141 / 128 about neutral (lib/film-tables with_color), not the table applied to scaled chroma."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    with guide.fixture('A hue wheel over a luma ramp'):
        camera.set_scene_rgb(WIDTH, HEIGHT, scene_rgb())
    index = next(i for i, entry in enumerate(catalog(camera).films) if entry.value == 14)
    choose_film(camera, guide, index)
    camera.return_to_shooting()
    assert selected_film(camera) == 14
    zero, ran_zero = photograph(camera, guide, _jpeg_of(camera, camera.take_photo())['path'], 'color0')
    camera.return_to_shooting()
    set_color(camera, guide, COLOR_PLUS_TWO)
    plus, ran_plus = photograph(camera, guide, _jpeg_of(camera, camera.take_photo())['path'], 'color+2')
    with guide.step('COLOR +2 scales the table\'s chroma'):
        predicted = 128 + (zero[..., 1:] - 128) * COLOR_PLUS_TWO_LEVEL / 128
        chroma = np.abs(plus[..., 1:] - zero[..., 1:]).mean()
        found = dict(table_counts=(ran_zero, ran_plus), luma_error=float(np.abs(plus[..., 0] - zero[..., 0]).mean()),
                     chroma_error=float(np.abs(plus[..., 1:] - predicted).mean()), chroma_change=float(chroma))
        guide.report['comparison'] = found
        assert min(ran_zero, ran_plus) > 3000, ('the table pass ran', found)
        assert found['chroma_change'] > 2.0, ('COLOR +2 changed the chroma', found)
        assert found['luma_error'] < 1.0 and found['chroma_error'] < 1.0, ('the table, then COLOR', found)


def _table(ran, found):
    assert ran > 3000, ('the table pass ran', found)


def _follows_law(found):
    """The photograph shows the law of its own two levels: an effect that did not run, or ran at another level, leaves
    a mean drop outside the bound."""
    assert found['chrome_status'] in (0, 3), ('COLOR CHROME applied', found)
    assert found['predicted_drop'] > 0.2, ('the scene has saturated colors', found)
    assert abs(found['mean_drop'] - found['predicted_drop']) <= 0.1 + 0.01 * found['predicted_drop'], \
        ('the drop follows the law', found)
    assert found['drop_error'] < 0.5, ('per pixel, the law', found)


def _table_then_chrome(ran, found):
    """COLOR CHROME shares the table's walk, whose whole time counts under the table."""
    assert ran > 3000, ('the table pass ran', found)
    _follows_law(found)


def _table_with_chrome(ran, found):
    assert ran > 3000 and found['chrome_status'] in (0, 3), ('the table pass; COLOR CHROME applied', found)


def _own_pass(ran, found):
    assert ran < 3000, ('no table pass', found)
    assert found['chrome_counts'] > 3000, ("COLOR CHROME's own pass", found)
    _follows_law(found)


def _no_table(ran, found):
    assert ran < 3000, ('no pass', found)


COLOR_LEVELS = {-4: 102, -2: 115, 2: 141, 4: 154}   # lib/films still_color_levels; -4 and +4 are tone-steps' rows


@cache
def table_orders():
    """{film: order} of the shipped tables (lib/film-tables' sidecars; only the X-E2S ships them)."""
    import importlib.util
    spec = importlib.util.spec_from_file_location('film_tables_still', Path(__file__).resolve().parents[2] /
                                                  'lib/film-tables/still/generate.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return {film: order for film, (_, order, *_) in module.tables(['film-sims'], 'xe2s-111').items()}


def _ported_color(camera, guide, film, table, step=COLOR_PLUS_TWO):
    """A ported film at COLOR 0 and at step, with its shipped table (CLASSIC Neg., ETERNA BLEACH BYPASS, NOSTALGIC
    Neg., REALA ACE) or none (ETERNA). Where COLOR acts last (no table, or the table then COLOR: ETERNA, CLASSIC Neg.)
    the photograph at step is the COLOR 0 one with its chroma scaled by COLOR's level about
    neutral, and its luma is the same. Where a table acts after COLOR (BLEACH BYPASS's, and NOSTALGIC Neg.'s one
    table per level) the table reshapes the scaled chroma, so only the mean chroma's ratio follows the level, within
    LEVEL_RATIO. The X-E2S camera (2026-11-23, DSCF1720-1722) rendered NOSTALGIC Neg. at COLOR -2 and +2 9-11
    ΔE2000 from the port while COLOR 0 matched it: with COLOR CHROME off, with_chrome handed back with_color's table
    as pixel pairs. Checked within chroma INNER_CHROMA of neutral, where the table has nodes; past it the composed
    table interpolates between sparse knots (outer_chroma_error)."""
    level, name = COLOR_LEVELS[step], f'COLOR {step:+d}'
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    with guide.fixture('A hue wheel over a luma ramp'):
        camera.set_scene_rgb(WIDTH, HEIGHT, scene_rgb())
    index = next(i for i, entry in enumerate(catalog(camera).films) if entry.value == film)
    choose_film(camera, guide, index)
    camera.return_to_shooting()
    assert selected_film(camera) == film
    zero, ran_zero = photograph(camera, guide, _jpeg_of(camera, camera.take_photo())['path'], 'color0')
    camera.return_to_shooting()
    set_color(camera, guide, step)
    stepped, ran_step = photograph(camera, guide, _jpeg_of(camera, camera.take_photo())['path'], f'color{step:+d}')
    with guide.step(f'{name} scales the chroma'):
        predicted = 128 + (zero[..., 1:] - 128) * level / 128
        error = np.abs(stepped[..., 1:] - predicted).mean(-1)
        inner = np.hypot(zero[..., 1] - 128, zero[..., 2] - 128) < INNER_CHROMA
        found = dict(table_counts=(ran_zero, ran_step), level=level,
                     luma_error=float(np.abs(stepped[..., 0] - zero[..., 0]).mean()),
                     chroma_error=float(error[inner].mean()), outer_chroma_error=float(error[~inner].mean()),
                     chroma_change=float(np.abs(stepped[..., 1:] - zero[..., 1:]).mean()))
        found['chroma_ratio'] = float(np.abs(stepped[..., 1:][inner] - 128).mean() /
                                      np.abs(zero[..., 1:][inner] - 128).mean())
        guide.report['comparison'] = found
        assert (min(ran_zero, ran_step) > 3000) == table, ('the table pass ran', found)
        assert found['chroma_change'] > 2.0, (f'{name} changed the chroma', found)
        if table_orders().get(film, 'table-then-color') == 'table-then-color':
            assert found['luma_error'] < 1.0 and found['chroma_error'] < 1.0, ('the table, then COLOR', found)
        else:
            assert abs(found['chroma_ratio'] - level / 128) < LEVEL_RATIO, ('COLOR, then the table', found)


INNER_CHROMA = 60
LEVEL_RATIO = 0.05
TABLE_FILMS = {'classic_neg': (15, 'CLASSIC Neg.'), 'bleach_bypass': (16, 'ETERNA BLEACH BYPASS'),
               'nostalgic_neg': (17, 'NOSTALGIC Neg.'), 'reala_ace': (18, 'REALA ACE')}
# lib/film-tables links film-tables/still only on the bodies that have tables (its target_libs); the others,
# such as the X100T, get an empty library and develop their ported films without a table.
if built('lib-film-tables/still') and not built('film-tables-test'):
    def _color_guide(name, film, label, table, step):
        def run(camera, guide):
            _ported_color(camera, guide, film, table, step)
        run.__name__ = name
        return still_capture_inputs(walkthrough(f'Shoot {label} at COLOR {step:+d}')(run))
    for _key, (_film, _label) in TABLE_FILMS.items():
        for _step in COLOR_LEVELS:
            if _step in (-2, 2) or built('tone-steps'):
                _name = f'ported_table_color_{_key}_{"minus" if _step < 0 else "plus"}{abs(_step)}'
                globals()[_name] = _color_guide(_name, _film, _label, True, _step)
    ported_stage_color = _color_guide('ported_stage_color', 14, 'ETERNA', False, COLOR_PLUS_TWO)

if built('film-tables-test'):
    test_table = _guide('test_table', 14, _table)                     # ETERNA
    _test_table_color.__name__ = 'test_table_color'
    test_table_color = still_capture_inputs(walkthrough('Shoot with the test table at COLOR +2')(_test_table_color))
    identity_table = _guide('identity_table', 16, _table)             # ETERNA BLEACH
    no_table = _guide('no_table', 0, _no_table)                       # PROVIA
    for _effect in range(3):
        for _blue in range(3):
            if _effect or _blue:
                _levels = f'cc{_effect}_fxb{_blue}'
                globals()[f'identity_table_{_levels}'] = _guide(f'identity_table_{_levels}', 16, _table_then_chrome,
                                                                (_effect, _blue), burst=False)
                globals()[f'no_table_{_levels}'] = _guide(f'no_table_{_levels}', 0, _own_pass, (_effect, _blue))
    identity_table_burst_cc2_fxb2 = _guide('identity_table_burst_cc2_fxb2', 16, _table_with_chrome, (2, 2),
                                           chrome_off=False)


def _table_after_restart(camera, guide):
    """NOSTALGIC Neg.'s table runs on a still shot after a cold boot that restored the film from SETTINGS.JSN, with
    no setting touched since the boot, as it does on the still shot right after choosing the film."""
    film = TABLE_FILMS['nostalgic_neg'][0]
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    with guide.fixture('A hue wheel over a luma ramp'):
        camera.set_scene_rgb(WIDTH, HEIGHT, scene_rgb())
    index = next(i for i, entry in enumerate(catalog(camera).films) if entry.value == film)
    choose_film(camera, guide, index)
    camera.return_to_shooting()
    _, chosen = photograph(camera, guide, _jpeg_of(camera, camera.take_photo())['path'], 'chosen')
    camera.wait_until(lambda: {'setting': 'film_simulation', 'value': 'nostalgic_negative'} in
                      (saved_settings.saved(camera) or {}).get('stock_choices', {}).get('current', {}).get('values', []),
                      'NOSTALGIC Neg. saved in SETTINGS.JSN', seconds=15)
    with guide.fixture('Native OFF and cold boot, retaining the SD card and NAND'):
        camera.power_cycle()
        camera.set_scene_rgb(WIDTH, HEIGHT, scene_rgb())
    camera.wait_until(lambda: selected_film(camera) == film, 'NOSTALGIC Neg. restored after the boot', seconds=15)
    camera.return_to_shooting()
    _, restarted = photograph(camera, guide, _jpeg_of(camera, camera.take_photo())['path'], 'restarted')
    with guide.step('The table pass ran after the restart'):
        found = guide.report['comparison'] = dict(chosen=chosen, restarted=restarted)
        assert chosen > 3000 and restarted > 3000, ('the table pass ran on both stills', found)


if built('lib-film-tables/still') and not built('film-tables-test'):
    _table_after_restart.__name__ = 'table_after_restart'
    table_after_restart = still_capture_inputs(walkthrough('Shoot NOSTALGIC Neg. after a restart')(_table_after_restart))
