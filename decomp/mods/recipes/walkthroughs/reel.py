"""One native recipe and film effects story for the homepage."""

from fujimod.walkthroughs import ref, walkthrough
from emulator.viewer.x70_110.media_ownership import stock_scene_names

from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.developed_effects import settle_exposure
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.heroes import scenario
from tools.walkthroughs.reels import Reel, walk_choice
from tools.walkthroughs.scene import exposure_preview, require_scene
from tools.walkthroughs.scene_files import scene_raf
from tools.walkthroughs.text_entry import shown_texts

from ._fixtures import PRELOADED_CARD
from ._helpers import (ROOT_ITEM, choose_list_row, choose_row, current_file, library_files, menu_item_key,
                       on_page, open_library_list, wait_card)


def _zoom_playback(camera, reel=None):
    # In this RAW the strongest glow is where the sky meets the roof under
    # the center palm. Nudge the playback window along the way so that edge
    # stays in the center, away from the locator in the lower right.
    pan = {2: 'down', 4: 'right', 5: 'down', 7: 'down', 11: 'down'}
    scenes = stock_scene_names(camera.catalog.firmware_id)
    zoom = scenes['UILIB_SUB_SCR_ZOOMMODE']
    guide = camera.guide
    # Keep each actual magnification, easing in and out with two extra
    # frames at the ends. Discard rocker debounce and the intermediate pan.
    frames = (3, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 3)
    if 'playback_zoom_in' in camera.catalog.data.get('inputs', {}).get('bindings', {}):
        # A body with a playback zoom-in button (X-E2S: DRIVE) magnifies one
        # step per press. Stock hides the locator after an idle second
        # (ZOOMMODESTANDBY) and keeps the magnification.
        magnified = (zoom, scenes['UILIB_SUB_SCR_ZOOMMODESTANDBY'])
        for step, duration in enumerate(frames, 1):
            camera.press('playback_zoom_in', capture=False)
            if step == 1:
                camera.wait_until(lambda: camera.ui_page_state()['current_page'] == zoom, 'playback zoom')
            if step in pan:
                camera.press(pan[step], capture=False)
            if reel:
                reel.frame(duration / guide.recording.fps)
            else:
                guide.pause(.08)
        assert camera.ui_page_state()['current_page'] in magnified
        return
    with guide.action(capture=False), camera._input():
        for step, duration in enumerate(frames, 1):
            camera.turn_control('command_control', 1)
            if step == 1:
                camera.wait_until(lambda: camera.ui_page_state()['current_page'] == zoom, 'playback zoom')
            if step in pan:
                guide.pause(.08)
                camera._tap(camera._key_control(pan[step]))
            if reel:
                reel.frame(duration / guide.recording.fps)
            else:
                guide.pause(.08)
    assert camera.ui_page_state()['current_page'] == zoom


@needs_built('focalized-ui', 'halation')
@card_files(PRELOADED_CARD)
@still_capture_inputs
@walkthrough('Compare halation on two photographs with CineStill 800T', role='test')
def looks(camera, guide):
    reel = Reel(guide)
    camera.prepare_still_capture()
    with reel.navigate():
        camera.set_focus_mode('mf')
        camera.set_display_level('standard')
        wait_card(camera, count=len(PRELOADED_CARD) - 1)
        with guide.fixture('Streetlamp in a tree at dusk, X70 RAW'):
            camera.board.set_scene_raf(scene_raf('scenes/streetlamp'))
        # The first frames still use the daylight exposure from the boot scene.
        # Require a fully metered shooting view before opening the menu.
        with exposure_preview(camera) as frames:
            settle_exposure(camera)
        if frames:
            require_scene(frames[-1])
            assert frames[-1]['mean_level'] > min(frame['mean_level'] for frame in frames)
        # Keep the same film recipe for both exposures.
        camera.open_menu_item(ref(menu=ROOT_ITEM))
        name = 'CineStill 800T'
        files = library_files(camera)
        position, = [index for index, row in enumerate(files) if row['name'] == name]
        open_library_list(camera, None)
        choose_list_row(camera, position)
        assert name in shown_texts(camera)
        camera.press('menu')
        camera.wait_until(lambda: on_page(camera, 'recipes_setting_page'), 'the setting page')
        choose_row(camera, menu_item_key(camera, 'recipes_setting_select'))
        assert name in shown_texts(camera, title=True)
        camera.press('menu')
        # Stock asks whether to keep edits to the recipe being replaced.
        if any(text.startswith('Save Changes To') for text in shown_texts(camera)):
            camera.press('down')
            camera.press('menu')
        camera.wait_until(lambda: current_file(camera) == files[position]['file'],
                          'library recipe applied')
        assert camera.word(camera.symbols['ui_input_settings'] + 0x8c) == 11  # Pro Neg. Std
        camera.return_to_shooting()

    with scenario(guide, 'reel-recipe-halation-playback'):
        reel.title('edit-save-custom-setting', 'shooting-menu--edit-save-custom-setting--current')
        with reel.navigate():
            assert camera.word('halation_strength') == 0
            camera.half_press_shutter()
            original = camera.take_photo()
            camera.enter_playback(original)
            playback = camera.show_photo_information_off()
        reel.frame(1)
        _zoom_playback(camera, reel)
        with reel.hold('CineStill 800T with halation off', seconds=1.45):
            assert playback['photo_visible']
            assert playback['path'] == original['path']
        with reel.navigate():
            camera.press('back', navigation=True, capture=False)
            camera.press('play', navigation=True, capture=False)
            camera.return_to_shooting()
            camera.select_menu_item(ref(menu='halation_item'))
        reel.title('film-effects', 'shooting-menu--halation')
        reel.frame(1)
        walk_choice(camera, reel, ref(menu='halation_strength_item'), 4, 'ULTRA', dwell=.6)
        assert camera.word('halation_strength') == 4
        reel.title('film-effects', 'shooting-menu--halation--size')
        walk_choice(camera, reel, ref(menu='halation_size_item'), 2, 'LARGE', dwell=.6)
        assert camera.word('halation_size') == 2
        with reel.follow():
            camera.return_to_shooting()
        reel.frame(.45)
        with reel.navigate():
            camera.half_press_shutter()
        shots = camera.word('halation_shots')
        with reel.wait(shutter=True):
            photo = camera.take_photo()
            assert camera.word('halation_shots') == shots + 1
            assert camera.word('halation_last_status') == 0
            assert camera.word('halation_last_lit') > 0
        with reel.navigate():
            camera.enter_playback(photo)
            playback = camera.show_photo_information_off()
            _zoom_playback(camera)
        reel.title('film-effects', 'shooting-menu--halation')
        with reel.hold('Review the photo with halation', seconds=2.5):
            assert photo['path'] != original['path']
            assert tuple(photo['dimensions']) == tuple(original['dimensions'])
            assert playback['photo_visible']
            assert playback['path'] == photo['path']
            assert tuple(playback['dimensions']) == tuple(photo['dimensions'])
