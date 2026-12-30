"""STRENGTH AUTO: a strength by ISO at the menu's SIZE (grain_auto.h). No grain below ISO 800; at ISO 1600 5/8 of
WEAK at the same size."""
from fujimod.walkthroughs import walkthrough
from tools.film_grain.host import Engine
from tools.film_grain.statistics import ENGINE_SIZES, FLOOR_SD, FLOOR_SD_SIGMA, measure
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.exposure import choose_iso
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.photos import keep_photo
from .shooting_menu import SIZES, _grain_tags, _saved, _sky_luma, _target, _view_effect, grain_off_reference

AUTO = 3
# The shots' ISO, at program AE. At ISO 6400 the X-E2S emulator's program AE (1/140 F4.5) and 1/250 clip the sky
# (Y 255), where no grain shows; the X70's 1/250 F8 clips it at ISO 1600.
ISO = 1600
# Engine strength (Q4 luma sd) of AUTO at ISO 1600 (ISO class 4), by SIZE: grain_auto_level 5 through grain.c's
# iso_unit_q8 216 and SMALL_Q8 304 or LARGE_Q8 128: (5 * (216 * 304 // 256) + 8) // 16, (5 * (216 * 128 // 256)
# + 8) // 16.
STRENGTH = {'SMALL': 80, 'LARGE': 34}
# MakerNote at ISO 1600: GrainEffectRoughness level 5 times 4; GrainEffectSize 16 SMALL, 32 LARGE.
ROUGHNESS = 20
SIZE_TAG = {'SMALL': 16, 'LARGE': 32}
# Each guide makes one change in the menu and starts from the rest on the SD card, inside the CPU-second limit.
LARGE_SETTINGS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"grain":{"size":"large"}}\n'})


@still_capture_inputs
@walkthrough('Let ISO set the grain')
def grain_auto(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    verify_auto(camera, guide, *grain_off_reference(camera, guide))


def verify_auto(camera, guide, plane, stock):
    del plane
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', AUTO, 'AUTO')

    def verify(camera, guide):
        _view_effect(camera, guide, 'AUTO')
        camera.return_to_shooting()
        shots = camera.word(camera.symbols['film_grain_shots'])
        photo = camera.take_photo()
        keep_photo(camera, photo, 'AUTO · ISO 200')
        camera.enter_playback(photo)
        with guide.step('View the photograph with STRENGTH AUTO at ISO 200: no grain'):
            grain = measure(_sky_luma(camera, photo), stock)
        guide.report['grain_auto_iso_200'] = grain
        assert grain['sd'] < FLOOR_SD + 3 * FLOOR_SD_SIGMA, grain
        assert camera.word(camera.symbols['film_grain_shots']) == shots
        tags = _grain_tags(camera, photo)
        assert (tags[0][2], tags[1][2]) == (0, 0), tags
        camera.half_press_shutter()
        camera.return_to_shooting()
        camera.wait_until(lambda: _saved(camera, 'roughness') == 'auto', 'STRENGTH AUTO saved', seconds=10)
    camera.verify_option('film_grain_graininess_item', AUTO, verify)


@still_capture_inputs
@walkthrough('Let ISO 1600 set the grain')
def grain_auto_iso(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    verify_iso(camera, guide)


@still_capture_inputs
@walkthrough('Let ISO set the grain in RAW+JPEG')
def grain_auto_raw_jpeg(camera, guide):
    """RAW+JPEG encodes one developed plane twice (the RAF's preview, then the JPEG); AUTO grains it once."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.return_to_shooting()
    verify_iso(camera, guide, RAW_QUALITIES[0][0])


def verify_iso(camera, guide, quality='FINE'):
    """ISO 1600, SIZE SMALL: the AUTO shot's sky grain is SMALL grain at STRENGTH on the OFF shot's plane,
    through the shot's own JPEG tables."""
    camera.return_to_shooting()
    choose_iso(camera, guide, ISO)
    plane, stock = grain_off_reference(camera, guide)
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', AUTO, 'AUTO')
    camera.verify_option('film_grain_graininess_item', AUTO,
                         lambda camera, guide: _grained_shot(camera, guide, plane, stock, quality))


def _grained_shot(camera, guide, plane, stock, quality):
    suffix = '' if quality == 'FINE' else f' in {quality}'
    camera.return_to_shooting()
    shots = camera.word(camera.symbols['film_grain_shots'])
    photo = camera.take_photo()
    keep_photo(camera, photo, f'AUTO · ISO {ISO}' + suffix)
    camera.enter_playback(photo)
    with guide.step(f'View the photograph with STRENGTH AUTO at ISO {ISO}' + suffix):
        grain = measure(_sky_luma(camera, photo), stock)
        predicted = _target(camera, plane, photo, STRENGTH['SMALL'], ENGINE_SIZES['SMALL'])['sd']
        report = dict(measured=grain, predicted_sd=predicted, shots=camera.word(camera.symbols['film_grain_shots']) - shots)
        guide.report[f'grain_auto_iso_{ISO}' + ('' if quality == 'FINE' else '_raw_jpeg')] = report
        # One grain pass, also for RAW+JPEG's two encodes, at the engine's sd within the JPEG target's 10 %.
        assert report['shots'] == 1, report
        assert predicted > .5, report      # an unclipped sky, where the grain shows
        assert abs(grain['sd'] - predicted) < .1 * predicted + .05, report
        tags = _grain_tags(camera, photo)
        assert (tags[0][2], tags[1][2]) == (ROUGHNESS, SIZE_TAG['SMALL']), tags
    camera.half_press_shutter()
    camera.return_to_shooting()


def _auto_sizes(camera, guide, sizes):
    """AUTO at ISO 1600 at each (SIZE index, shot count) in turn, from SIZE LARGE on the SD card: each shot's sky
    grain, its target from the body's own store (lib/grain store.c on the host), its GRAIN pass time and its
    MakerNote. A SIZE choice commits only when it changes the value."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.word('film_grain_size') == 1, 'SIZE LARGE loaded from settings', seconds=10)
    camera.return_to_shooting()
    choose_iso(camera, guide, ISO)
    plane, stock = grain_off_reference(camera, guide)
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', AUTO, 'AUTO')
    store = Engine()
    shots = []

    def shoot(camera, guide, label, count):
        _view_effect(camera, guide, 'AUTO')
        for _ in range(count):
            camera.return_to_shooting()
            photo = camera.take_photo()
            elapsed = camera.word('film_grain_last')
            keep_photo(camera, photo, f'AUTO · {label} · ISO {ISO} ({len(shots) + 1})')
            camera.enter_playback(photo)
            with guide.step(f'View the photograph with STRENGTH AUTO and size {label} at ISO {ISO}'):
                grain = measure(_sky_luma(camera, photo), stock)
            target = _target(camera, plane, photo, STRENGTH[label], ENGINE_SIZES[label], store.apply)
            tags = _grain_tags(camera, photo)
            shots.append(dict(size=label, measured=grain, target=target, elapsed=elapsed,
                              tags=(tags[0][2], tags[1][2])))
            camera.half_press_shutter()
        camera.return_to_shooting()
        camera.wait_until(lambda: _saved(camera, 'size') == label.lower(), f'SIZE {label} saved', seconds=10)

    for index, count in sizes:
        label = SIZES[index]
        if index != 1 or shots:
            apply_menu_choice(camera, guide, 'film_grain_size_item', index, label)
            camera.verify_option('film_grain_size_item', index,
                                 lambda camera, guide, label=label, count=count: shoot(camera, guide, label, count))
        else:
            camera.verify_option('film_grain_graininess_item', AUTO,
                                 lambda camera, guide, label=label, count=count: shoot(camera, guide, label, count))
    assert all(shot['target']['sd'] > .5 for shot in shots), shots     # an unclipped sky, where the grain shows
    assert all(shot['tags'] == (ROUGHNESS, SIZE_TAG[shot['size']]) for shot in shots), shots
    # assert_grain's JPEG allowance on sd. The X70's LARGE shots measure lag 1 0.33 to 0.39 against the store's
    # 0.48 through the encoder model (the X-E2S's 0.60 to 0.63 against 0.60), so lag 1 is only ordered below.
    assert all(abs(shot['measured']['sd'] - shot['target']['sd']) < .2 * shot['target']['sd'] + .05
               for shot in shots), shots
    return shots


@LARGE_SETTINGS
@still_capture_inputs
@walkthrough('Let ISO set the LARGE grain')
def grain_auto_large(camera, guide):
    """AUTO at ISO 1600 keeps the menu's SIZE LARGE: two shots from the LARGE store, built, then renewed on core 1
    between them."""
    guide.report['grain_auto_large'] = _auto_sizes(camera, guide, ((1, 2),))


@LARGE_SETTINGS
@still_capture_inputs
@walkthrough('Change the SIZE of ISO-set grain')
def grain_auto_size(camera, guide):
    """AUTO at ISO 1600 follows SIZE changes: SMALL, which releases the LARGE store, then LARGE again, which builds
    it again. LARGE's lag 1 is above SMALL's."""
    shots = _auto_sizes(camera, guide, ((0, 1), (1, 1)))
    guide.report['grain_auto_size'] = shots
    small, large = (shot['measured'] for shot in shots)
    for key in ('h1', 'v1'):
        assert large[key] > small[key], (key, shots)


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"grain":{"roughness":"auto","size":"small"}}\n'})
@still_capture_inputs
@walkthrough('Take the first photo with ISO-set grain')
def grain_auto_first_photo(camera, guide):
    """AUTO at ISO 1600 straight after power-on: the first photo's JPEG gets the output space the second's gets. The
    space opens before the still's ISO is known, and no still has gone before the first."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.word('film_grain_graininess') == AUTO, 'AUTO loaded from settings', seconds=10)
    choose_iso(camera, guide, ISO)
    photos = []
    for label in ('first', 'second'):
        camera.return_to_shooting()
        shots = camera.word(camera.symbols['film_grain_shots'])
        photo = camera.take_photo()
        with guide.step(f'Take the {label} photograph with STRENGTH AUTO at ISO {ISO}'):
            photos.append(dict(grained=camera.word(camera.symbols['film_grain_shots']) - shots,
                               reserved=camera.word('jpeg_output_reserved')))
        keep_photo(camera, photo, f'AUTO · ISO {ISO} · {label}')
        camera.half_press_shutter()
    camera.return_to_shooting()
    guide.report['grain_auto_first_photo'] = photos
    assert all(photo['grained'] == 1 for photo in photos), photos
    assert photos[0]['reserved'] == photos[1]['reserved'] > 0, photos


# Kernel counts per ms (3 MHz). A store rebuilt inside a shot's pass adds about 31 ms (the AUTO review: STRONG
# LARGE's first ISO 6400 shot after an ISO 200 prebuild took 186.9 ms on the X-E2S and 188.9 ms on the X70).
COUNTS_PER_MS = 3000
REBUILD_MS = 10


@still_capture_inputs
@walkthrough('Keep STRONG LARGE grain at ISO 6400')
def grain_large_iso_6400(camera, guide):
    """SIZE LARGE at ISO 6400, where ISO lowers STRONG's engine strength into WEAK's range: STRONG keeps its own
    taps, and WEAK and AUTO its softer ones, by the setting. STRONG LARGE is chosen before any shot, so its prebuild
    assumes ISO 200. The first photo after each change (ISO 200 to 6400, STRONG to WEAK, WEAK to AUTO, AUTO to
    STRONG) takes as long as a repeat, so no store was rebuilt inside its GRAIN pass."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    apply_menu_choice(camera, guide, 'film_grain_size_item', 1, 'LARGE')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
    shots = []

    def shoot(label):
        camera.return_to_shooting()
        count = camera.word(camera.symbols['film_grain_shots'])
        photo = camera.take_photo()
        with guide.step(label):
            shots.append(dict(step=label, grained=camera.word(camera.symbols['film_grain_shots']) - count,
                              soft=camera.word(camera.symbols['film_grain_soft']),
                              pass_ms=camera.word(camera.symbols['film_grain_last']) / COUNTS_PER_MS))
        camera.half_press_shutter()

    camera.return_to_shooting()
    choose_iso(camera, guide, 6400)
    shoot('STRONG LARGE · ISO 6400 (first)')
    shoot('STRONG LARGE · ISO 6400 (second)')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 1, 'WEAK')
    shoot('WEAK LARGE · ISO 6400 (first)')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', AUTO, 'AUTO')
    shoot('AUTO LARGE · ISO 6400 (first)')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
    shoot('STRONG LARGE · ISO 6400 (after AUTO)')
    guide.report['grain_large_iso_6400'] = shots
    assert all(shot['grained'] == 1 for shot in shots), shots
    assert [shot['soft'] for shot in shots] == [0, 0, 1, 1, 0], shots
    repeat = shots[1]['pass_ms']
    for shot in shots:
        assert shot['pass_ms'] < repeat + REBUILD_MS, (shot, shots)
