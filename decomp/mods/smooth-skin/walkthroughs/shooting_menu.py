"""SMOOTH SKIN EFFECT: every level applied through native input, checked on
the saved JPEG of a textured patch against the model, in
FUJIMOD/SETTINGS.JSN, and in continuous drive."""

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.drive import hold_burst, select_burst_drive
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.exposure import fixed_exposure
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.photos import saved_photos
from tools.walkthroughs.applicability import needs_built, needs_linked

from . import _scene as scene
from tools.walkthroughs import saved_settings
from tools.walkthroughs.stock_settings import value as stock_value

LEVELS = ('OFF', 'WEAK', 'STRONG')
ITEM = 'smooth_skin_item'
APPLIED = 0
CONTINUOUS_DRIVE = 1
# JPEG rounding and shot-to-shot exposure, as a fraction of the OFF texture.
TOLERANCE = 0.12


def _saved(camera):
    section = saved_settings.section(camera, 'smooth-skin', {})
    if section is None:
        return None
    return section.get('level', 'off')


def _word(camera, name):
    return camera.word(camera.symbols[name])


def _view_row(camera, guide, level):
    with guide.step(f'View SMOOTH SKIN EFFECT {level}'):
        camera.select_menu_item(ref(menu=ITEM))
        camera.press('down')
        camera.press('up')
        address = camera.symbols[ITEM]
        engine = getattr(camera, 'mod_menu', None)  # X-Processor Pro: lib/menu gives the row its key
        key = engine.row_key(address) if engine else camera.inventory.items[address]['key']
        assert camera.menu()['selected_item']['value'] == key


def _prepare(camera, guide):
    fixed_exposure(camera, guide, 400)
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    scene.draw(camera, guide)
    camera.return_to_shooting()
    camera.take_photo()   # the first shot after the scene changes is exposed before AE settles


@needs_built('focalized-ui')
# Focalized UI draws the menu only where it links its MENU STYLE; the X100T
# 1.11 build shows stock's menu style.
@needs_linked('x70_menu_style_has_focalized_ui')
@walkthrough('View the SMOOTH SKIN EFFECT row icon')
def menu_icon(camera, guide):
    """The row carries the SSK plate newer bodies draw for it (X-E5/X100VI U+F3AE)."""
    from tools.focalized_ui.row_query import app_row
    from tools.walkthroughs.menu_labels import new_style, select_reference

    with guide.step('View SMOOTH SKIN EFFECT in the shooting menu'):
        select_reference(camera, ref(menu=ITEM))
        assert new_style(camera), 'Focalized UI draws the shooting menu'
        snapshot = camera.focalized_ui_menu.snapshot(camera.board)
        row = app_row(camera.board, camera.symbols, snapshot.focused)
        assert row is not None and bytes(row.label.utf8).startswith(b'SMOOTH SKIN EFFECT'), row
        assert row.icon_vector, 'SMOOTH SKIN EFFECT row has no icon'
        guide.report['row_icon_vector'] = int(row.icon_vector)


@still_capture_inputs
@walkthrough('Choose the Smooth Skin effect', role='hero', hero=ref(menu=ITEM))
def smooth_skin_effect(camera, guide):
    """WEAK, OFF, STRONG (a choice commits only when it changes the value)."""
    _prepare(camera, guide)
    shots = {}
    for index in (1, 0, 2):
        level = LEVELS[index]
        apply_menu_choice(camera, guide, ITEM, index, level)

        def verify(camera, guide, index=index, level=level):
            _view_row(camera, guide, level)
            camera.return_to_shooting()
            count = _word(camera, 'smooth_skin_shots')
            photo = camera.take_photo()
            camera.enter_playback(photo)
            with guide.step(f'View the photograph with SMOOTH SKIN EFFECT {level}'):
                shots[level] = scene.luma(camera, photo['path'])
                if index:
                    assert _word(camera, 'smooth_skin_shots') == count + 1, 'one pass per shot'
                    assert _word(camera, 'smooth_skin_last_status') == APPLIED, _word(camera, 'smooth_skin_last_status')
                    assert _word(camera, 'smooth_skin_last_level') == index
                    if 'FM_CoreJobs_refused' in camera.symbols:     # lib/core-jobs/exr2
                        assert _word(camera, 'smooth_skin_last_core1_rows'), 'core 1 smooths rows of the still'
                else:
                    assert _word(camera, 'smooth_skin_shots') == count, 'OFF never runs the pass'
            camera.half_press_shutter()
            camera.return_to_shooting()
            camera.wait_until(lambda: _saved(camera) == level.lower(), f'SMOOTH SKIN EFFECT {level} saved', seconds=10)
        camera.verify_option(ITEM, index, verify)
    off = scene.texture(shots['OFF'])
    observed = {level: scene.texture(shots[level]) / off for level in LEVELS[1:]}
    predicted = {level: scene.predicted(shots['OFF'], level) for level in LEVELS[1:]}
    guide.report['texture_ratio'] = dict(observed=observed, predicted=predicted)
    for level in LEVELS[1:]:
        assert predicted[level] < 0.9, ('the scene must show the pass', level, predicted)
        assert observed[level] < (1 + predicted[level]) / 2, ('closer to OFF than to the pass', level, observed, predicted)
        assert abs(observed[level] - predicted[level]) <= TOLERANCE, (level, observed, predicted)


@still_capture_inputs
@walkthrough('Shoot an OFF photograph, then select burst drive')
def burst_ready(camera, guide):
    _prepare(camera, guide)
    camera.take_photo()
    select_burst_drive(camera, guide)
    assert stock_value(camera, 'cont_mode') == CONTINUOUS_DRIVE


def _burst_guide(index):
    level = LEVELS[index]

    @still_capture_inputs
    @walkthrough(f'Shoot bursts with Smooth Skin {level}', start_from=burst_ready)
    def burst(camera, guide):
        """Each burst frame runs the pass, and its texture against the OFF
        photograph is the single-shot model's."""
        off = scene.luma(camera, max(saved_photos(camera.board, strict=True)))
        apply_menu_choice(camera, guide, ITEM, index, level)
        camera.return_to_shooting()
        count = _word(camera, 'smooth_skin_shots')
        paths = hold_burst(camera, guide, 2)
        with guide.step(f'View the burst photographs with SMOOTH SKIN EFFECT {level}'):
            assert len(paths) >= 2, paths
            if index:
                assert _word(camera, 'smooth_skin_shots') == count + len(paths), 'one pass per burst frame'
                assert _word(camera, 'smooth_skin_last_status') == APPLIED, _word(camera, 'smooth_skin_last_status')
                assert _word(camera, 'smooth_skin_last_level') == index
            else:
                assert _word(camera, 'smooth_skin_shots') == count, 'OFF never runs the pass'
            burst = [scene.texture(scene.luma(camera, path)) for path in paths]
        camera.half_press_shutter()
        observed = [texture / scene.texture(off) for texture in burst]
        predicted = scene.predicted(off, level) if index else 1.0
        guide.report['burst_texture'] = dict(level=level, off=scene.texture(off), burst=burst,
                                             observed=observed, predicted=predicted)
        if index:
            assert max(observed) < 0.9, (level, observed)
        assert all(abs(ratio - predicted) <= TOLERANCE for ratio in observed), (level, observed, predicted)
    burst.__name__ = f'burst_{level.lower()}'
    burst.walkthrough_factory = True
    return burst


for _index in range(len(LEVELS)):
    _guide = _burst_guide(_index)
    globals()[_guide.__name__] = _guide
del _index, _guide
