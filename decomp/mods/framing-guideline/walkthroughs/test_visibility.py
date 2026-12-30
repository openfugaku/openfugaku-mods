"""Keep every overlay/theme preview in an independent native walkthrough."""
from contextlib import nullcontext
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

from fujimod.walkthroughs import discover
from tools.walkthroughs.__main__ import execution_plan
from tools.walkthroughs.target import selected as select_target


def test_rendering_matrix_retains_all_ten_combinations_and_four_previews():
    with select_target('x70-110'):
        guides = discover(Path(__file__).parent)
    cases = [item for item in guides
             if item.source.stem == 'visibility' and item.name.startswith(('compositor_', 'copy_'))]
    assert len(cases) == 10
    assert len({item.name for item in cases}) == 10
    execution_plan([(f'framing-guideline/{item.source.stem}/{item.name}', item) for item in guides])
    combinations = set()
    for item in cases:
        selected = {}
        previews = []
        current = 0
        def choose(camera, guide, owner, value, label):
            selected[owner] = value
        def dial(steps):
            nonlocal current
            current += steps
        def preview(camera, guide, index):
            assert current == index + 1
            previews.append(index)
        camera = SimpleNamespace(symbols=dict(shape_guideline_item=0x1000),
                function_picker=lambda item: 0x1000,
            word=lambda name: selected[{'x70_screen_cache_mode': 'screen_overlay_rendering_item',
                                        'x70_menu_style_selected': 'menu_style_item'}[name]],
            return_to_shooting=lambda: None, open_function_picker=lambda pointer: None,
            menu=lambda: dict(selected_item=dict(value=current)), dial=dial,
            press=lambda key: None)
        with patch.dict(item.function.__globals__, apply_menu_choice=choose,
                        assert_guideline_preview=preview, live_guideline_enabled=lambda camera: False,
                        choose_style=lambda camera, guide, value: choose(camera, guide, 'menu_style_item', value, '')):
            item.function(camera, SimpleNamespace(step=lambda text: nullcontext()))
        assert previews == [0, 3, 7, 8]
        assert item.start_from.__name__ == 'rendering_ready'
        combinations.add((selected['screen_overlay_rendering_item'], selected['menu_style_item']))
    assert combinations == {(overlay, theme) for overlay in range(2) for theme in range(5)}
