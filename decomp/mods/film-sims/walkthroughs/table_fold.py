"""A ported film's still develops with one table walk on every body that ships lib/film-tables' tables: at COLOR SPACE
sRGB its order-60 table carries the toe, the film, COLOR, the COLOR CHROME law and the conversion to sRGB, so
neither the color-space pass (order 210) nor COLOR CHROME's own pass (order 100) runs. Taken in RAW+JPEG, whose
repeat encode runs nothing, and checked against the X-E2S's composed table (the body lists the X-E2S's table files,
which hash to its recipes)."""
from fujimod.walkthroughs import walkthrough
from tools import still_timing_record
from tools.walkthroughs.developed_effects import RAW_QUALITIES, _jpeg_of, choose_quality
from tools.walkthroughs.fixtures import card_files, ordinary_still_inputs
from tools.walkthroughs.films.catalog import CARD_FILES, catalog
from tools.walkthroughs.films.choices import choose_film, expected_recipe
from tools.walkthroughs.films.photo import assert_still_photo_pixels
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.target import built
from .prepared import ordinary_films_ready

TABLE, CHROME, COLOR_SPACE = 60, 100, 210        # lib/still-passes orders
CLASSIC_NEG = 15                                 # lib/films identity
WALK = 3000                                      # 3 MHz counts: 1 ms, more than a pass that skips the still


def _shot(camera, guide, label):
    """One RAW+JPEG still: its passes, as {order: ms}, after checking that the color-space pass converted nothing and
    no still lacked its table."""
    converted = camera.word(camera.symbols['color_space_shots'])
    runs = still_timing_record.read(camera)['runs']
    photo = _jpeg_of(camera, camera.take_photo())
    record = still_timing_record.read(camera)
    # RAW+JPEG runs the chain for the primary encode and again, empty, for the repeat: the shot's run is its longest.
    new = record['runs'] - runs
    assert new >= 1, record
    chain, passes = max(zip(record['chains'][-new:], record['shot_passes'][-new:]), key=lambda run: run[0])
    found = dict(runs=new, passes_ms={order: counts / 3000 for order, counts in passes.items() if counts},
                 chain_ms=chain / 3000,
                 color_space_shots=camera.word(camera.symbols['color_space_shots']) - converted,
                 film_tables_missing=camera.word(camera.symbols['film_tables_missing']))
    guide.report.setdefault('table_fold', {})[label] = found
    with guide.step(f'One table walk ({label})'):
        assert passes.get(TABLE, 0) > WALK, ('the table walk ran', found)
        assert passes.get(COLOR_SPACE, 0) < WALK and passes.get(CHROME, 0) < WALK, ('nothing after the table', found)
        assert found['color_space_shots'] == 0 and found['film_tables_missing'] == 0, found
    return photo


if built('lib-film-tables/still') and built('color-space') and built('color-chrome'):
    @card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @ordinary_still_inputs
    @walkthrough('CLASSIC Neg. in RAW+JPEG at sRGB is one table walk', start_from=ordinary_films_ready)
    def raw_jpeg_srgb(camera, guide):
        camera.set_focus_mode('mf')
        choose_quality(camera, guide, *RAW_QUALITIES[0])
        index = next(i for i, film in enumerate(catalog(camera).films) if film.value == CLASSIC_NEG)
        choose_film(camera, guide, index)
        camera.return_to_shooting()
        assert selected_film(camera) == CLASSIC_NEG
        camera.prepare_still_capture()
        photo = _shot(camera, guide, 'chrome_off')
        with guide.step("The JPEG is the X-E2S's composed table"):
            assert_still_photo_pixels(camera, photo, expected_recipe(camera, index), selected=CLASSIC_NEG)
        for item, level in (('color_chrome_effect_item', 'STRONG'), ('color_chrome_blue_item', 'STRONG')):
            apply_menu_choice(camera, guide, item, 2, level)
        camera.return_to_shooting()
        camera.prepare_still_capture()
        _shot(camera, guide, 'chrome_strong')
