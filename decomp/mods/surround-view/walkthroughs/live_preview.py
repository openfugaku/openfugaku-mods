"""Every Focal Surround View, checked on the published shooting frame."""
from tools.walkthroughs.applicability import needs, needs_built
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.heroes import observe_options
from tools.walkthroughs.framing.exposure import manual_exposure
from tools.walkthroughs.framing.outcomes import (ASPECTS, SURROUNDS, apply_menu_choice,
                                                  assert_recording)
from tools.walkthroughs.framing.preview import assert_preview, return_to_information_off


# SHAPE & ASPECT's ASPECT RATIO comes from aspect-ratio.
@needs_built('aspect-ratio')
@needs(ref(menu='shape_surround_item'))
@walkthrough('Prepare 65:24 live framing', role='test', feature='surround_view')
def surround_ready(camera, guide):
    if camera.catalog.firmware_id == 'xe2s-111':
        manual_exposure(camera, guide, iso=400)
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, ASPECTS[1].label)
    apply_menu_choice(camera, guide, 'shape_surround_item', 0, SURROUNDS[0])
    camera.return_to_shooting()
    camera.set_display_level('info_off')
    camera.return_to_shooting()
    with guide.step('65:24 shooting view'):
        assert_recording(camera, 1, surround=0)


def _observe_surround_options(camera, guide):
    observe_options(camera, guide, camera.inventory.items[camera.symbols['shape_surround_item']]['identity'])
    offered = [row['value'] for row, status in zip(
        camera.menu()['raw_items'], camera.menu()['item_statuses']) if status < 2]
    assert offered == list(range(len(SURROUNDS))), ('Unexpected surround modes', offered)


@walkthrough('Apply every Surround View', start_from=surround_ready,
             role='hero', feature='surround_view', hero=ref(menu='shape_surround_item'))
def surround_view(camera, guide):
    with guide.step('65:24 shooting view', hold=0.4):
        assert_recording(camera, 1, surround=0)
    assert_preview(camera, 1, 0, shooting=True)

    for index in (1, 2, 0):
        label = SURROUNDS[index]
        apply_menu_choice(camera, guide, 'shape_surround_item', index, label,
                          hold=0.4,
                          observe=_observe_surround_options if index == 1 else None)

        def verify(camera, guide, index=index, label=label):
            return_to_information_off(camera)
            with guide.step(f'{label} shooting view', hold=0.4, still=index == 1):
                assert_recording(camera, 1, surround=index)
            assert_preview(camera, 1, index, shooting=True)

        camera.verify_option('shape_surround_item', index, verify)
