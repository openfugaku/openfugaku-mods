from tools.walkthroughs.menu_style import choose as choose_style
"""Fn previews remain visible when shooting guidelines are hidden (issue #34)."""
from tools.walkthroughs.menu_style import offered
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.framing.function import open_function
from tools.walkthroughs.framing.outcomes import GUIDELINES, apply_menu_choice
from .framing_guideline import (
    assert_guideline_preview, assert_no_guideline, display_framing_guideline, guideline_fn_ready,
    live_guideline_enabled,
)


def disable_shooting_guidelines(camera, guide):
    with guide.step(t'Choose {display_framing_guideline.path()}'):
        camera.select_menu_item(display_framing_guideline)
    camera.press('menu')
    assert not live_guideline_enabled(camera)
    camera.return_to_shooting()
    camera.set_display_level('standard')


@walkthrough('Preview guidelines with the shooting grid disabled',
             start_from=guideline_fn_ready, role='test', feature='framing_guideline')
def hidden_grid(camera, guide):
    disable_shooting_guidelines(camera, guide)
    for level, label in (('standard', 'standard display'), ('info_off', 'information-off display')):
        camera.set_display_level(level)
        with guide.step(f'Open Framing Guideline from the {label}'):
            open_function(camera, 'shape_guideline_item')
            assert camera.menu()['selected_item']['value'] == 0
        assert_no_guideline(camera, guide)
        for index in range(len(GUIDELINES)):
            with guide.step(f'Preview {GUIDELINES[index]}'):
                camera.dial(1)
            assert camera.menu()['selected_item']['value'] == index + 1
            assert_guideline_preview(camera, guide, index)
        with guide.step('Cancel the preview'):
            camera.press('back')
            camera.return_to_shooting()
        assert not live_guideline_enabled(camera)
        assert camera.word('shape_guide') == 0xffffffff


@walkthrough('Prepare hidden shooting guidelines for rendering checks',
             start_from=guideline_fn_ready, role='test', feature='framing_guideline')
def rendering_ready(camera, guide):
    disable_shooting_guidelines(camera, guide)


THEMES = ('STOCK', 'X100VI', 'CUPERTINO', 'TEENAGE', 'EVA-01')
OVERLAYS = ('COMPOSITOR', 'COPY')


def _rendering_case(overlay, theme):
    overlay_label, theme_label = OVERLAYS[overlay], THEMES[theme]

    @walkthrough(f'Preview guidelines with {overlay_label} and {theme_label}',
                 start_from=rendering_ready, role='test', feature='framing_guideline')
    def rendering(camera, guide):
        apply_menu_choice(camera, guide, 'screen_overlay_rendering_item', overlay, overlay_label)
        camera.return_to_shooting()
        choose_style(camera, guide, theme)
        camera.return_to_shooting()
        assert camera.word('x70_screen_cache_mode') == overlay
        assert camera.word('x70_menu_style_selected') == theme
        open_function(camera, 'shape_guideline_item')
        for index in (0, 3, 7, 8):
            with guide.step(f'{overlay_label}, {theme_label}: {GUIDELINES[index]}'):
                current = camera.menu()['selected_item']['value']
                for _ in range(index + 1 - current):
                    camera.dial(1)
                assert camera.menu()['selected_item']['value'] == index + 1
            assert_guideline_preview(camera, guide, index)
        camera.press('back')
        camera.return_to_shooting()
        assert not live_guideline_enabled(camera)

    rendering.walkthrough_factory = True
    return offered(theme, rendering)


compositor_default = _rendering_case(0, 0)
compositor_x100vi = _rendering_case(0, 1)
compositor_cupertino = _rendering_case(0, 2)
compositor_teenage = _rendering_case(0, 3)
compositor_eva01 = _rendering_case(0, 4)
copy_default = _rendering_case(1, 0)
copy_x100vi = _rendering_case(1, 1)
copy_cupertino = _rendering_case(1, 2)
copy_teenage = _rendering_case(1, 3)
copy_eva01 = _rendering_case(1, 4)
