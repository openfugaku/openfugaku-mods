"""Keep Fn previews visible from information-off with the grid checkbox enabled."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.framing.function import open_function
from tools.walkthroughs.framing.outcomes import GUIDELINES
from .framing_guideline import assert_guideline_preview, guideline_fn_ready, live_guideline_enabled


@walkthrough('Preview guidelines from information-off with the grid enabled',
             start_from=guideline_fn_ready, role='test', feature='framing_guideline')
def information_off(camera, guide):
    assert live_guideline_enabled(camera)
    camera.set_display_level('info_off')
    with guide.step('Open Framing Guideline from the information-off display'):
        open_function(camera, 'shape_guideline_item')
    for index in range(len(GUIDELINES)):
        if index:
            with guide.step(f'Preview {GUIDELINES[index]}'):
                camera.dial(1)
        assert camera.menu()['selected_item']['value'] == index + 1
        assert_guideline_preview(camera, guide, index)
    with guide.step('Cancel the preview'):
        camera.press('back')
        camera.return_to_shooting()
    assert live_guideline_enabled(camera)
    assert camera.display_level() == 'info_off'
    assert camera.word('shape_guide') == 0xffffffff
