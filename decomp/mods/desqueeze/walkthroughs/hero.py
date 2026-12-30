"""Every native desqueeze ratio, checked against its live framing."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.exposure import assert_live_scene, fixed_iso_exposure
from tools.walkthroughs.framing.outcomes import (DESQUEEZES, FACTORS, apply_menu_choice,
                                               assert_recording, expected_frame)
from tools.walkthroughs.heroes import observe_options


@walkthrough('Prepare the desqueeze shooting view', role='test', feature='desqueeze')
def desqueeze_ready(camera, guide):
    fixed_iso_exposure(camera, guide, 200)
    camera.set_display_level('info_off')
    camera.return_to_shooting()


@walkthrough('Desqueeze', start_from=desqueeze_ready, role='hero', feature='desqueeze',
             hero=ref(menu='shape_desqueeze_item'))
def desqueeze(camera, guide):
    for index in (2, 0, 1, 3, 4, 5, 6):
        label = DESQUEEZES[index]
        apply_menu_choice(camera, guide, 'shape_desqueeze_item', index, label,
                          hold=0.4,
                          observe=(lambda camera, guide: observe_options(
                              camera, guide, 'desqueeze/shape_desqueeze_item'))
                          if index == 2 else None)

        def verify(camera, guide, index=index, label=label):
            camera.return_to_shooting()
            with guide.step(f'{label} shooting view', hold=3 if index == 2 else 0.4,
                            still=index == 2):
                assert_recording(camera, 4, surround=0, factor=FACTORS[index])
            _, top, _, height = expected_frame(4, FACTORS[index], 720, camera.catalog.firmware_id)
            # Clear of the X100T's centred AF box and its bottom info bar
            # (from y 400), which a full-height frame reaches.
            assert_live_scene(camera, guide, region=(90, top + 4, 220, min(height - 8, 396 - top)))

        camera.verify_option('shape_desqueeze_item', index, verify)
