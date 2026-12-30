"""Independent still-film settings and scene oracle for saved photographs.

Live view uses a different brightness table. Build the expected still table
and calibrated chroma with unmodified stock routines in an isolated harness;
the expected recipe supplies only the lookup values that the mod replaces.
"""
from tools.walkthroughs.card_json import card_json
from tools.walkthroughs.films.selection import selected_film
from io import BytesIO
from pathlib import Path
import struct
import sys

import numpy as np
from PIL import Image

from emulator import film_stage

from tools.walkthroughs.films.catalog import selected_photo_dimensions
from tools.walkthroughs.films.observe import RECIPE_BYTES, memory, recipe, recipe_words
from tools.walkthroughs.films.approved_recipes import remapped_recipe


MEAN_PIXEL_ERROR_LIMIT = 3
P99_PIXEL_ERROR_LIMIT = 16
# Approved calibration of the cross-camera-mapped films (review H32b): their
# compiled recipe must equal it, and their still error has a maximum envelope.
REMAPPED_GOLDEN = Path(__file__).resolve().parents[3]/'decomp/mods/film-sims/tests/golden/remapped-films.json'


def added_film_mode(payload, value):
    """Assert the MakerNote FilmMode (0x1401) lib/films gives an added film:
    0xf100 + (value - 14) for built-ins, 0xf200 + (ID - 200) for card films."""
    with Image.open(BytesIO(payload)) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'JPEG lacks the native Fuji MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    count = struct.unpack_from('<H', maker, offset)[0]
    modes = [word & 0xffff for tag, kind, length, word in
             (struct.unpack_from('<HHII', maker, offset + 2 + index * 12) for index in range(count))
             if tag == 0x1401 and kind == 3 and length == 1]
    expected = 0xf100 + value - 14 if value < 200 else 0xf200 + value - 200
    assert modes == [expected], ('MakerNote FilmMode', [hex(mode) for mode in modes], hex(expected))
    return expected


def remapped_golden(value, firmware_id='x70-110'):
    """The approved film, with its recipe for this body when the body has its own."""
    document = card_json(REMAPPED_GOLDEN.read_text())
    film = next((film for film in document['films'] if film['value'] == value), None)
    if film is None:
        return None
    return remapped_recipe(document, film['slug'], firmware_id)


def jpeg_warp_for_still(entries, still, start_index, dimensions):
    encodes = [entry for entry in entries
               if entry['still_index'] == start_index
               and entry['encoder']['0xfff62044'] == (dimensions[0] | dimensions[1] << 16)]
    assert encodes, 'Still START requires a full-size JPEG START'
    # Stock can retry an encode. Every attempt must retain this still's source
    # geometry; use its final attempt for the saved photograph's pixel grid.
    def geometry(entry):
        registers = entry['encoder']
        if entry['warp'] is None:
            return (registers['0xfff62120'], registers['0xfff62100'] & 0x3fffffff)
        warp = entry['warp']
        return (registers['0xfff62120'], warp['0xfff65010'] & 0x3fffffff,
                *(warp[hex(0xfff65000+offset)] for offset in
                  (4, 0x14, 0x18, 0x24, 0x28, 0x30, 0x34, 0x38, 0x3c, 0x40, 0x44, 0x48, 0x4c, 0x50, 0x54)))
    assert len({geometry(entry) for entry in encodes}) == 1, 'JPEG retries changed the still source geometry'
    encode = encodes[-1]
    encoder = {int(address, 16): value for address, value in encode['encoder'].items()}
    warp = None if encode['warp'] is None else {
        int(address, 16): value for address, value in encode['warp'].items()}
    if warp is None:
        assert encoder[0xfff62120] == 0
        assert (encoder[0xfff62100] & 0x3fffffff) == (still[0xfff40058] & 0x3fffffff)
        assert still[0xfff40048] == dimensions[0], 'Memory JPEG requires a tight still raster'
    else:
        assert encoder[0xfff62120] == 2 and warp[0xfff65004] == 0x40
        assert ((warp[0xfff65054] & 65535)+1, (warp[0xfff65054] >> 16)+1) == dimensions
    return warp


def still_recipe(camera, expected, selected, color_space):
    """The recipe a built-in film's still develops: lib/films' film_still_recipes (working codes) unless
    film_still_srgb_direct keeps the film's own recipe at COLOR SPACE sRGB (option 0x10c, 1 = Adobe RGB)."""
    index = selected - 14                          # lib/films FILM_FIRST
    count = camera.inventory.symbol_sizes.get('film_still_recipes', 0) // RECIPE_BYTES
    if not 0 <= index < count:
        return expected
    direct = ('film_still_srgb_direct' in camera.symbols
              and memory(camera, camera.symbols['film_still_srgb_direct'] + index, 1)[0])
    if direct and color_space != 1:
        return expected
    return recipe(memory(camera, camera.symbols['film_still_recipes'] + index * RECIPE_BYTES, RECIPE_BYTES))


ROOT = Path(__file__).resolve().parents[3]
FILM_TABLES = ROOT / 'decomp/mods/lib/film-tables/still/tables.json'


def still_table(body, selected, color_space):
    """lib/film-tables' order-60 pass of a still whose table carries the conversion to sRGB (tables.json
    srgb_in_table, COLOR SPACE sRGB): the film's table over the RGB cube at COLOR 0, with its built-in law and the
    conversion composed by the camera's own C, as a function of the packed working-code plane; None where the still
    has no such pass. lib/films/toe's order-55 pass is left out: it drops the toe at HIGHLIGHT and SHADOW 0 and
    DR100, where these photographs are taken."""
    tables = card_json(FILM_TABLES.read_text())
    if color_space == 1 or selected not in tables['srgb_in_table'].get(body, ()):
        return None
    from tools.film_model import camera_table as ct
    from tools.film_model import film_tables as ft
    film = next(name for name, (identity, _) in ft.IDENTITY.items() if identity == selected)
    words = ft.words(body, film)
    composed = ct.with_srgb(ct.no_change() if words is None else words, film=film)
    return lambda plane: ct.table(plane, composed, ct.rgb_kernel)


def expected_still_words(camera, expected, *, selected=None, options=None):
    from tools.bringup.film_observation_inputs import layout as calibration_layout
    from tools.bringup.still_film_inputs import layout as native_layout
    from tools.film_sim_recipes import film_index, filter_index
    from tools.walkthroughs.films.oracle import StillOracle

    firmware = camera.catalog.firmware_id
    native = native_layout(firmware)
    calibration = calibration_layout(firmware)
    if selected is None:
        selected = selected_film(camera)
    if options is None:
        options = memory(camera, native.options, native.snapshot_bytes)
    word = lambda offset: struct.unpack_from('<I', options, offset)[0]
    expected = still_recipe(camera, expected, selected, word(0x10c))
    kind = film_index(selected)
    assert (word(0x104), word(0xe8), word(0xec), word(0x108)) == (1, 0, 0, kind), (
        'Still processing context differs from the selected film', selected,
        {hex(o): word(o) for o in (0x104, 0xe8, 0xec, 0x108, 0x114, 0x144)})
    assert word(0x114) == (selected if selected >= 14 else filter_index(selected)), (
        'Still processing lost the film ID or monochrome filter', selected, word(0x114))
    cfg_base = camera.word(calibration.cfg_pointer)
    cfg = memory(camera, cfg_base, calibration.cfg_bytes)
    oracle = StillOracle.for_context(camera, cfg)
    words = oracle.expected_words(expected, selected=selected, options=options)
    camera.guide.report['fixtures'].append(dict(description='Independent stock still-film oracle',
        firmware=firmware,options_address=native.options,cfg_pointer=calibration.cfg_pointer,
        cfg_bytes=len(cfg),
        expected_recipe=expected if selected >= 14 else None, selected_film=selected,
        expected_words={hex(o): value for o, value in words.items()}, harness=oracle.last_results))
    return words

def assert_still_photo_pixels(camera, photo, expected, *, start_index=None, selected=None, adjust=None, hue=True):
    """`adjust` maps the expected RGB scene through a later still stage; hue=False
    expects the scene without the still hue stage."""
    expected_recipe = expected
    evidence = camera.photo_store.get(photo['path'])
    dimensions = selected_photo_dimensions(camera)
    assert tuple(evidence.metadata['dimensions']) == dimensions
    # Match the oracle's four adjacent phases after full JPEG decoding.
    # libjpeg's half-size DCT is not the average of those RGB pixels.
    pixels = evidence.box48x32()
    actual_pixels = evidence.rgb()
    options = None
    inputs = camera.guide.report.get('capture_still_inputs', [[]])[-1]
    if start_index is not None and inputs:
        options = (camera.output/inputs[start_index]['options_file']).read_bytes()
    words = expected_still_words(camera, expected,selected=selected,options=options)
    if options is None:
        from tools.bringup.still_film_inputs import layout as native_layout
        native = native_layout(camera.catalog.firmware_id)
        options = memory(camera, native.options, native.snapshot_bytes)
    table = still_table(camera.catalog.firmware_id, selected if selected is not None else selected_film(camera),
                        struct.unpack_from('<I', options, 0x10c)[0])
    starts = camera.guide.report['capture_still_starts'][-1]
    if start_index is None:
        assert len(starts) == 1, 'Still-film verification requires one observed START'
        start_index = 0
    r = {int(address, 16): value for address, value in starts[start_index].items()}
    actual = {offset: r[film_stage.STILL_BASE + film_stage.still_offset(offset)]
              for offset in words}
    assert actual == words, ('Still ISP did not receive the selected recipe',
                            {hex(o): (words[o], actual[o]) for o in words if words[o] != actual[o]})
    warp = jpeg_warp_for_still(camera.guide.report['capture_jpeg_starts'][-1],
                              r, start_index, dimensions)
    from .still import sampled_scene
    source = camera.board.native.device_buffer('exr2-isp-still-processor', 'raw-input')
    cfa = camera.board.imaging_hardware['capture_color']['processing_cfa']
    reference_samples = []
    for y_phase in (0, 1):
        for x_phase in (0, 1):
            expected, sample_x, sample_y, observation = sampled_scene(
                source, r, cfa, words, sample_scale=2, x_phase=x_phase, y_phase=y_phase, warp=warp, hue=hue,
                table=table)
            reference_samples.append(expected.astype(np.uint16))
            if x_phase == y_phase == 0:
                x, y = sample_x, sample_y
    if adjust is not None:
        reference_samples = [adjust(sample.astype(np.uint8)).astype(np.uint16) for sample in reference_samples]
    reference = np.rint(np.stack(reference_samples).mean(axis=0)).astype(np.uint8)
    decoded_samples = [actual_pixels[(y + dy)[:, None], (x + dx)[None, :]].astype(np.uint16)
        for dy in (0, 1) for dx in (0, 1)]
    sampled = np.rint(np.stack(decoded_samples).mean(axis=0)).astype(float)
    error = np.abs(sampled - reference.astype(float))
    metrics = dict(mean_error=float(error.mean()), p99_error=float(np.quantile(error, .99)),
                   max_error=float(error.max()),
                   scene_std=float(pixels.std()), expected_std=float(reference.std()))
    evidence.release_pixels()
    camera.guide.report.setdefault('film_photo_checks', []).append(dict(photo=photo, input=observation, **metrics))
    if (metrics['mean_error'] >= MEAN_PIXEL_ERROR_LIMIT
            or metrics['p99_error'] > P99_PIXEL_ERROR_LIMIT):
        Image.fromarray(reference).save(camera.output / 'expected-still.png')
        Image.fromarray(sampled.astype(np.uint8)).save(camera.output / 'observed-still.png')
        (camera.output / 'still-raw.bin').write_bytes(source)
        (camera.output / 'observed-still.jpg').write_bytes(evidence.payload)
    assert float(reference.std()) > 2, 'The expected film scene is flat'
    assert metrics['mean_error'] < MEAN_PIXEL_ERROR_LIMIT, (
        'JPEG differs from the expected still-film scene', metrics)
    assert metrics['p99_error'] <= P99_PIXEL_ERROR_LIMIT, (
        'JPEG colors differ from the expected still-film scene', metrics)
    golden = remapped_golden(selected if selected is not None else selected_film(camera),
                             camera.catalog.firmware_id)
    if golden is not None:
        recipe = {k: list(expected_recipe[k]) for k in ('matrix', 'chroma', 'segments', 'points')}
        assert recipe == {k: golden[k] for k in recipe}, (
            'Compiled recipe differs from the approved calibration', golden['slug'], recipe)
        assert metrics['max_error'] <= golden['still_pixel_max'], (
            'JPEG exceeds the approved still-error envelope', golden['slug'], metrics)
    return pixels
