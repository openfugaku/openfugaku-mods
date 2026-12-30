"""ACROS's built-in grain joins SMALL grain, stays fine beside LARGE grain, and NOISE REDUCTION +1
removes it and SMALL grain, as on the X100VI."""
from functools import partial
from math import isqrt

from fujimod.walkthroughs import walkthrough
from tools.film_grain.host import Engine
from tools.film_grain.statistics import ENGINE_SIZES, FLOOR_SD, FLOOR_SD_SIGMA, measure
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import choose_film
from tools.walkthroughs.films.observe import loaded_ids, published_builtins
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.exposure import choose_iso
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus, select_choice
from tools.walkthroughs.target import stock_setting_row
from .shooting_menu import _plane_luma, _sky_luma, _target

NOISE_REDUCTION = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_NR')
NR_ZERO, NR_PLUS_ONE = 2, 3          # stock row keys
# Engine strength (Q4 luma sd) of the X100VI's levels: STRENGTH WEAK (8 at 1.0 sd per level); WEAK SMALL
# plus ACROS's ISO class 1 term at NR 0 (8 + 2 at ACROS's 1.08, grain_exr2.h acros_unit_q8, ACROS_SMALL_Q8).
WEAK, ACROS_WEAK = 128, 183
WEAK_SETTINGS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"grain":{"roughness":"weak"}}\n'})
STRONG_SETTINGS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"grain":{"roughness":"strong"}}\n'})
# HIDE FILMS hides MONOCHROME while the ACROS films are published. This
# guide compares a stock MONOCHROME still, so its card shows every film.
SHOW_ALL_FILMS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})


def _noise_reduction(camera, guide, key, label):
    with guide.step(t'Choose {NOISE_REDUCTION.path()}'):
        camera.select_menu_item(NOISE_REDUCTION)
    camera.open_menu_item(NOISE_REDUCTION)
    with guide.step(f'Choose {label}'):
        select_choice(camera, key)
    camera.press('menu')
    camera.return_to_shooting()


def _predicted_sd(camera, plane, photo, strength):
    """The reference engine's sd at this strength (Q4 luma sd, SMALL) on the OFF
    plane's sky, through photo's JPEG quantization, which requantizes the
    grain."""
    return _target(camera, plane, photo, strength)['sd']


def _prepare_acros(camera, guide, loaded=('WEAK', 1)):
    cards = published_builtins(camera)
    if cards:
        camera.wait_until(lambda: loaded_ids(camera, builtins=True) == cards,
                          'built-in card films to load', seconds=15)
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.word('film_grain_graininess') == loaded[1],
                      f'STRENGTH {loaded[0]} loaded from settings', seconds=10)
    films = catalog(camera).films
    choose_film(camera, guide, next(i for i, film in enumerate(films) if film.slug == 'acros'), card_ids=cards)
    _noise_reduction(camera, guide, NR_PLUS_ONE, '+1')


@still_capture_inputs
@walkthrough('Shoot PROVIA with and without grain')
def provia_grain(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    camera.return_to_shooting()
    with guide.step('View a PROVIA photograph without grain'):
        provia_off = _sky_luma(camera, camera.take_photo())
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 1, 'WEAK')
    camera.return_to_shooting()
    with guide.step('View a PROVIA photograph with STRENGTH WEAK'):
        guide.report['provia_weak'] = measure(_sky_luma(camera, camera.take_photo()), provia_off)


@WEAK_SETTINGS
@still_capture_inputs
@walkthrough('Suppress ACROS grain with noise reduction')
def acros_nr_suppression(camera, guide):
    _prepare_acros(camera, guide)
    with guide.step('View an ACROS photograph at NOISE REDUCTION +1'):
        acros_none = _sky_luma(camera, camera.take_photo())
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 0, 'OFF')
    camera.return_to_shooting()
    with guide.step('View it with STRENGTH OFF: no grain either way'):
        acros_off = measure(_sky_luma(camera, camera.take_photo()), acros_none)
        assert acros_off['sd'] < FLOOR_SD + 3 * FLOOR_SD_SIGMA, acros_off
    guide.report['acros_off_nr1'] = acros_off


@WEAK_SETTINGS
@still_capture_inputs
@walkthrough('Shoot ACROS with its own grain')
def acros_grain(camera, guide):
    _prepare_acros(camera, guide)
    with guide.step('View an ACROS photograph at NOISE REDUCTION +1'):
        none_photo = camera.take_photo()
        plane = _plane_luma(camera)
        acros_none = _sky_luma(camera, none_photo)
    _noise_reduction(camera, guide, NR_ZERO, '0')
    with guide.step('View an ACROS photograph at NOISE REDUCTION 0 with STRENGTH WEAK'):
        weak_photo = camera.take_photo()
        acros_weak = measure(_sky_luma(camera, weak_photo), acros_none)
    guide.report['acros_weak_nr0'] = acros_weak
    # ACROS adds its term to WEAK: 10 levels at its unit, within the target's 10 %
    # (statistics.assert_grain's sd allowance is 20 %), and nearer it than
    # WEAK alone.
    predicted = {strength: _predicted_sd(camera, plane, weak_photo, strength)
                 for strength in (WEAK, ACROS_WEAK)}
    guide.report['acros_grain_predicted_sd'] = predicted
    assert abs(acros_weak['sd'] - predicted[ACROS_WEAK]) < .1 * predicted[ACROS_WEAK] + .05, (predicted, acros_weak)
    assert abs(acros_weak['sd'] - predicted[ACROS_WEAK]) < abs(acros_weak['sd'] - predicted[WEAK]), (predicted, acros_weak)


@SHOW_ALL_FILMS
@still_capture_inputs
@walkthrough('Shoot ACROS before MONOCHROME')
def acros_before_monochrome(camera, guide):
    cards = published_builtins(camera)
    if cards:
        camera.wait_until(lambda: loaded_ids(camera, builtins=True) == cards,
                          'built-in card films to load', seconds=15)
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    camera.return_to_shooting()
    films = catalog(camera).films
    shots = camera.word(camera.symbols['film_grain_shots'])
    choose_film(camera, guide, next(i for i, film in enumerate(films) if film.slug == 'acros'), card_ids=cards)
    camera.return_to_shooting()
    with guide.step('View an ACROS photograph with STRENGTH OFF: its own grain'):
        camera.take_photo()
        assert camera.word(camera.symbols['film_grain_shots']) == shots + 1


@SHOW_ALL_FILMS
@still_capture_inputs
@walkthrough('Shoot MONOCHROME after ACROS without ACROS grain', start_from=acros_before_monochrome)
def monochrome_after_acros(camera, guide):
    # Stock MONOCHROME skips the still chroma lookup; the X-E2S stamped the
    # previous ACROS shot's grain on it (DSCF1187, DSCF1191). The preceding
    # guide leaves that ACROS shot and its film selected.
    cards = published_builtins(camera)
    films = catalog(camera).films
    shots = camera.word(camera.symbols['film_grain_shots'])
    choose_film(camera, guide, next(i for i, film in enumerate(films) if film.slug == 'monochrome'), card_ids=cards)
    camera.return_to_shooting()
    with guide.step('View a MONOCHROME photograph: no grain'):
        camera.take_photo()
        assert camera.word(camera.symbols['film_grain_shots']) == shots


# ACROS with SIZE LARGE at the emulator's ISO 200 (class 1), NR 0 (film-grain grain_exr2.h): LARGE at
# WEAK 8 / STRONG 16 levels of 233 * 128 / 256, and ACROS's own pair beside it, 2 levels of 276 * 271 / 256 (37).
ACROS_LARGE = {'WEAK': (58, 37), 'STRONG': (116, 37)}
NR_MINUS_ONE = 1                     # stock row key
CHANGED_ISO = 1600


def _with_pair(store, pair, data, width, strength, size, **options):
    """The store as the camera builds it for a shot with this pair (seed 0 builds a new share), then the shot."""
    store.apply(data[:2], width, strength, size, seed=0, pair=pair)
    return store.apply(data, width, strength, size, pair=pair, **options)


def _first_photo(camera, guide, title, plane, acros_none, store):
    """The first photograph after a change: whether its development asked core 1 for its share, what it grained with,
    its grain, that target, and the folded one: the same variance, all LARGE."""
    camera.return_to_shooting()
    wanted = camera.word(camera.symbols['film_grain_wanted'])
    with guide.step(title):
        photo = camera.take_photo()
        grain = measure(_sky_luma(camera, photo), acros_none)
    requested = camera.word(camera.symbols['film_grain_wanted']) - wanted
    strength, pair = (camera.word(camera.symbols[name]) for name in ('film_grain_strength', 'film_grain_pair'))
    target = _target(camera, plane, photo, strength, ENGINE_SIZES['LARGE'], partial(_with_pair, store, pair))
    folded = _target(camera, plane, photo, isqrt(strength ** 2 + pair ** 2), ENGINE_SIZES['LARGE'],
                     partial(_with_pair, store, 0))
    return dict(measured=grain, target=target, folded=folded, strength=strength, pair=pair, requested=requested)


def _acros_large(camera, guide, loaded=('WEAK', 1)):
    """ACROS at NOISE REDUCTION 0 with SIZE LARGE, after the photograph at NR +1 every guide measures against:
    the OFF plane, that photograph's sky and the host engine."""
    _prepare_acros(camera, guide, loaded)
    with guide.step('View an ACROS photograph at NOISE REDUCTION +1'):
        none_photo = camera.take_photo()
        plane = _plane_luma(camera)
        acros_none = _sky_luma(camera, none_photo)
    _noise_reduction(camera, guide, NR_ZERO, '0')
    apply_menu_choice(camera, guide, 'film_grain_size_item', 1, 'LARGE')
    return plane, acros_none, Engine()


def _assert_first_photo(label, shot, *, requested):
    """requested: the change reaches the store only through the shot's development (NR, ISO). A STRENGTH or SIZE
    change has the settings prebuild build a share first, from the last shot's ISO and NR."""
    measured, target, folded = shot['measured'], shot['target'], shot['folded']
    if requested:
        assert shot['requested'] == 1, (label, shot)
    # assert_grain's JPEG allowance on sd.
    assert abs(measured['sd'] - target['sd']) < .2 * target['sd'] + .05, (label, shot)
    # Lag 1 nearer the pair's target than the folded pass's (the pair lowers it, most at WEAK).
    lag, lag_target, lag_folded = ((s['h1'] + s['v1']) / 2 for s in (measured, target, folded))
    assert abs(lag - lag_target) < abs(lag - lag_folded), (label, shot)


def _strength_large(camera, guide, index, label, loaded):
    """loaded: the other STRENGTH, from the SD card, so the choice changes the value and commits."""
    plane, acros_none, store = _acros_large(camera, guide, loaded)
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', index, label)
    shots = {}

    def verify(camera, guide):
        shots[label] = _first_photo(camera, guide, f'View an ACROS photograph with STRENGTH {label} and size LARGE',
                                    plane, acros_none, store)
        assert (shots[label]['strength'], shots[label]['pair']) == ACROS_LARGE[label], (label, shots[label])
    camera.verify_option('film_grain_graininess_item', index, verify)
    guide.report['acros_large'] = shots
    _assert_first_photo(label, shots[label], requested=False)


@WEAK_SETTINGS
@still_capture_inputs
@walkthrough('Shoot ACROS with STRONG LARGE grain')
def acros_large(camera, guide):
    """ACROS keeps its own fine grain beside LARGE grain, as the X100VI does."""
    _strength_large(camera, guide, 2, 'STRONG', ('WEAK', 1))


@STRONG_SETTINGS
@still_capture_inputs
@walkthrough('Shoot ACROS with WEAK LARGE grain')
def acros_large_weak(camera, guide):
    """ACROS's fine grain beside WEAK LARGE grain, where its share is largest."""
    _strength_large(camera, guide, 1, 'WEAK', ('STRONG', 2))


@WEAK_SETTINGS
@still_capture_inputs
@walkthrough('Change NOISE REDUCTION with ACROS and LARGE grain')
def acros_large_noise_reduction(camera, guide):
    """The first photograph after a NOISE REDUCTION change grains with its own share of ACROS's grain beside
    LARGE, which its development has core 1 build."""
    plane, acros_none, store = _acros_large(camera, guide)
    _noise_reduction(camera, guide, NR_MINUS_ONE, '-1')
    shot = _first_photo(camera, guide, 'View an ACROS photograph at NOISE REDUCTION -1', plane, acros_none, store)
    guide.report['acros_large'] = {'NR -1': shot}
    _assert_first_photo('NR -1', shot, requested=True)


@WEAK_SETTINGS
@still_capture_inputs
@walkthrough('Change ISO with ACROS and LARGE grain')
def acros_large_iso(camera, guide):
    """The first photograph after an ISO change grains with its own share of ACROS's grain beside LARGE, which its
    development has core 1 build."""
    plane, acros_none, store = _acros_large(camera, guide)
    choose_iso(camera, guide, CHANGED_ISO)
    label = f'ISO {CHANGED_ISO}'
    shot = _first_photo(camera, guide, f'View an ACROS photograph at {label}', plane, acros_none, store)
    guide.report['acros_large'] = {label: shot}
    _assert_first_photo(label, shot, requested=True)
