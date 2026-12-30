"""Staged framing from native settings input, checked against shooting pixels."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.heroes import observe_options
from tools.walkthroughs.framing.function import assign_function
from tools.walkthroughs.framing.exposure import assert_live_scene, auto_exposure
from tools.walkthroughs.framing.preview import (assert_preview, assert_stable_color,
                                               return_to_information_off)
from tools.walkthroughs.framing.outcomes import (ASPECTS, apply_menu_choice, assert_recording, body_firmware,
                                               expected_frame)


@walkthrough('Assign Aspect Ratio to Fn for live framing', role='test', feature='aspect_ratio')
def aspect_ready(camera, guide):
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, ASPECTS[1].label)
    camera.return_to_shooting()
    auto_exposure(camera, guide)
    camera.set_display_level('standard')
    camera.return_to_shooting()
    assign_function(camera, guide, 'shape_aspect_item')
    with guide.step('65:24 shooting view'):
        assert_recording(camera, 1, surround=0)


@walkthrough('Prepare live framing at 17:6', role='test', feature='aspect_ratio')
def aspect_hero_ready(camera, guide):
    apply_menu_choice(camera, guide, 'shape_aspect_item', 0, ASPECTS[0].label)
    camera.return_to_shooting()
    # The X-E2S can underexpose the live preview during repeated menu returns
    # at 1/250, F8, and ISO 400. Meter the scene before recording the tour.
    auto_exposure(camera, guide)
    apply_menu_choice(camera, guide, 'shape_surround_item', 1, 'SEMI-TRANSPARENT')
    camera.return_to_shooting()
    camera.set_display_level('info_off')
    camera.return_to_shooting()
    with guide.step('17:6 shooting view'):
        assert_recording(camera, 0, surround=1)


def _observe_aspect_options(camera, guide):
    observe_options(camera, guide, camera.inventory.items[camera.symbols['shape_aspect_item']]['identity'])
    offered = [row['value'] for row, status in zip(
        camera.menu()['raw_items'], camera.menu()['item_statuses']) if status < 2]
    assert offered == list(range(len(ASPECTS))), ('Unexpected offered aspect ratios', offered)


@walkthrough('Every aspect ratio', start_from=aspect_hero_ready,
             role='hero', feature='aspect_ratio', hero=ref(menu='shape_aspect_item'))
def aspect_ratio(camera, guide):
    """Apply every offered preset in the Focal menu and check its shooting frame."""
    with guide.step('17:6 shooting view', hold=0.4):
        assert_recording(camera, 0, surround=1)
    assert_preview(camera, 0, surround=1, shooting=True)
    _, top, _, height = expected_frame(0, 100, 720, body_firmware(camera))
    assert_live_scene(camera, guide, region=(90, top + 4, 110, height - 8))

    for index in (*range(1, len(ASPECTS)), 0):
        aspect = ASPECTS[index]
        apply_menu_choice(camera, guide, 'shape_aspect_item', index, aspect.label,
                          hold=0.4, row_step=index == 1, choice_step=index == 1,
                          capture_commit=False,
                          observe=_observe_aspect_options if index == 1 else None)

        def verify(camera, guide, index=index, aspect=aspect):
            return_to_information_off(camera)
            with guide.step(f'{aspect.label} shooting view', hold=0.4, still=index == 1):
                assert_recording(camera, index, surround=1)
            assert_preview(camera, index, surround=1, shooting=True)

        camera.verify_option('shape_aspect_item', index, verify)

    checks = guide.report['framing_preview_checks']
    assert_stable_color(camera, guide, screenshots=[row['screenshot'] for row in checks])
