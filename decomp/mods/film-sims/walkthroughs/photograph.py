"""A color-film capture through the native sensor, card and playback paths."""
from tools.walkthroughs.films.selection import selected_film

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.photos import assert_color_photo
from tools.walkthroughs.fixtures import card_files, ordinary_still_inputs
from tools.walkthroughs.films.catalog import CARD_FILES, selected_photo_dimensions
from tools.walkthroughs.films.effects import recording_thumbnail
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.films.choices import choose_film
from .prepared import CARD_FILMS


@card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@ordinary_still_inputs
@walkthrough('An ASTIA photograph')
def astia(camera, guide):
    wait_loaded(camera, CARD_FILMS)
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    choose_film(camera, guide, 2)
    with guide.step('View ASTIA in shooting'):
        assert selected_film(camera) == 1
        assert camera.session.state['ui']['mode'] == 3
    photo = camera.take_photo()
    dimensions = selected_photo_dimensions(camera)
    color = assert_color_photo(camera, photo)
    guide.report['photo_color'] = color
    pixels = camera.photo_store.get(photo['path']).box48x32()
    # These native paths have distinct programmed tone curves. Playback must
    # preserve the saved JPEG, whose color is tested independently of OSD.
    playback = camera.enter_playback(photo)
    with guide.step('View the ASTIA photograph in playback'):
        assert playback['path'] == photo['path']
        assert tuple(playback['dimensions']) == dimensions
        assert float(np.abs(recording_thumbnail(camera, dimensions)-pixels).mean()) < 12
        assert_color_photo(camera, photo)
    information = camera.show_photo_information()
    with guide.step('View the photograph information'):
        assert information['path'] == photo['path']
        assert tuple(information['dimensions']) == dimensions
        assert information['info_display'] is True
        assert float(np.abs(recording_thumbnail(camera, dimensions)-pixels).mean()) < 12
    camera.half_press_shutter()
    camera.return_to_shooting()


@card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@ordinary_still_inputs
@walkthrough('An ACROS photograph of a hue wheel is one gray')
def acros_gray(camera, guide):
    """ACROS keeps its X100VI matrix and a zero chroma matrix (lib/films ported_matrix), so the film stage's
    matrix -> curve -> chroma 0 encodes no color, whatever the hue."""
    from io import BytesIO
    from PIL import Image
    from tools.walkthroughs.films.catalog import catalog
    from .film_tables import HEIGHT, WIDTH, scene_rgb
    acros = 20                                     # lib/films identity: Acros
    wait_loaded(camera, CARD_FILMS)
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    with guide.fixture('A hue wheel over a luma ramp'):
        camera.set_scene_rgb(WIDTH, HEIGHT, scene_rgb())
    choose_film(camera, guide, next(i for i, entry in enumerate(catalog(camera).films) if entry.value == acros))
    camera.return_to_shooting()
    with guide.step('View ACROS in shooting'):
        assert selected_film(camera) == acros
    photo = camera.take_photo()
    image = Image.open(BytesIO(camera.card_file(photo['path'])))
    image.draft('YCbCr', image.size)
    ycc = np.asarray(image, np.int16)
    with guide.step('The ACROS photograph carries no chroma'):
        chroma = np.abs(ycc[..., 1:] - 128)
        guide.report['acros_chroma'] = dict(max=int(chroma.max()), mean=float(chroma.mean()),
                                            luma_span=[int(ycc[..., 0].min()), int(ycc[..., 0].max())])
        assert chroma.max() <= 1, guide.report['acros_chroma']
        assert ycc[..., 0].max() - ycc[..., 0].min() > 100, guide.report['acros_chroma']
    with guide.step('ACROS develops one NR step below the menu'):
        # The development's NR option (scan option 0x198, NR + 2) one below the menu's, which lib/films' still
        # latch keeps in bits 16..23 for film-grain; HIGH ISO NR is 0.
        from tools.bringup.still_film_inputs import layout
        developed = camera.word(layout(camera.catalog.firmware_id).options + 0x198)
        guide.report['acros_nr_option'] = dict(developed=developed,
                                               latched=camera.word(camera.symbols['still_pass']) >> 16 & 255)
        assert guide.report['acros_nr_option'] == dict(developed=1, latched=2), guide.report['acros_nr_option']
    with guide.step("ACROS develops with the X100VI's luma filter, demosaic and detail ring words"):
        # lib/film-engine/exr2/still-words, by the development's ISO class (still latch bits 8..15).
        from emulator import film_detail
        iso_class = camera.word(camera.symbols['still_pass']) >> 8 & 255
        words = {int(address, 16): word for address, word in guide.report['capture_still_registers'][-1][0].items()}
        thresholds = ([(200, 100)]*4 + [(400, 100)]*2 + [(800, 200), (800, 400), (800, 400), (1600, 800)])[iso_class]
        detail = film_detail.decode(words)
        guide.report['acros_words'] = dict(
            iso_class=iso_class, luma_center=words.get(0xfff44504, 0) & 0x7ff,
            thresholds=[words.get(0xfff44228, 0) & 0xffff, words.get(0xfff44228, 0) >> 16],
            restoration=words.get(0xfff4422c, 0) & 0xffffff, rings=detail['params'], limits=detail['limits'])
        assert guide.report['acros_words'] == dict(
            iso_class=iso_class, luma_center=664 if iso_class < 8 else 488, thresholds=list(thresholds),
            restoration=0x1f1f1f, rings=[31, 4, 4] + [0]*7 if iso_class < 4 else [31, 8, 8, 4, 4, 4, 2, 2, 2, 2],
            limits=[64, 32]), guide.report['acros_words']
    camera.half_press_shutter()
    camera.return_to_shooting()


@card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@ordinary_still_inputs
@walkthrough("An ETERNA photograph takes the X100VI's luma filter selection and detail stage")
def eterna_luma_filter(camera, guide):
    """lib/film-engine/exr2/still-words: an X100VI color film develops with no 9x9 luma filter through ISO 400, the 664-center
    kernel through ISO 12800 and the 488-center one above (the development's ISO class, still latch bits 8..15),
    and with the X100VI color films' detail kernel, curve, rings, range and SHARPNESS 0 gain."""
    from tools.walkthroughs.films.catalog import catalog
    eterna = 14                                    # lib/films identity: Eterna
    wait_loaded(camera, CARD_FILMS)
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    choose_film(camera, guide, next(i for i, entry in enumerate(catalog(camera).films) if entry.value == eterna))
    camera.return_to_shooting()
    with guide.step('View ETERNA in shooting'):
        assert selected_film(camera) == eterna
    camera.take_photo()
    with guide.step("ETERNA develops with the X100VI's luma filter selection"):
        iso_class = camera.word(camera.symbols['still_pass']) >> 8 & 255
        words = {int(address, 16): word for address, word in guide.report['capture_still_registers'][-1][0].items()}
        guide.report['eterna_luma_filter'] = dict(iso_class=iso_class, center=words.get(0xfff44504, 0) & 0x7ff)
        assert guide.report['eterna_luma_filter']['center'] == (0x3ff if iso_class < 3 else 664 if iso_class < 8 else 488), \
            guide.report['eterna_luma_filter']
    with guide.step("ETERNA develops with the X100VI's detail stage"):
        from emulator import film_detail
        detail = film_detail.decode(words)
        guide.report['eterna_detail'] = {key: detail[key] for key in ('coeffs', 'knees', 'segments', 'gain', 'params', 'limits')}
        assert guide.report['eterna_detail'] == dict(
            coeffs=[256, 55, -43, -21, -29, 0, 3, 0, 0, 0] if iso_class < 7 else [256, 88, 0, -52, -46, -8, 0, 0, 0, 0],
            knees=[127, 164], segments=[(128, 0), (0, 127), (0, 127)], gain=([41]*4 + [31] + [10]*5)[iso_class],
            params=[31, 5, 4, 4, 3, 2, 0, 0, 0, 0], limits=[64, ([56]*5 + [48, 48, 32, 24, 24])[iso_class]]), \
            guide.report['eterna_detail']
    camera.half_press_shutter()
    camera.return_to_shooting()
