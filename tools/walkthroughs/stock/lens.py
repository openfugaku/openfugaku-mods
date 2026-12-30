"""Require actual native aperture and focus-drive results for the fitted lens."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.stock.checks import check, plan
from tools.walkthroughs.stock.native import require_method
from tools.walkthroughs.fixtures import stock_lens


@stock_lens
@walkthrough('Operate the lens')
def lens(camera, guide):
    plan(guide, ['identify', 'aperture', 'focus-drive'])
    with check(guide, 'identify'), guide.step('Identify the lens'):
        current = require_method(camera, 'observe_lens')()
        assert current['present'] and current['initialized']
    with check(guide, 'aperture'), guide.step('Change the aperture'):
        changed = require_method(camera, 'exercise_lens_aperture')()
        assert changed['native_inputs'] and changed['commanded_positions']
        assert changed['commanded_positions'] == changed['observed_positions']
        assert len(set(changed['observed_positions'])) > 1
    with check(guide, 'focus-drive'), guide.step('Move lens focus'):
        changed = require_method(camera, 'exercise_lens_focus')()
        assert changed['native_inputs'] and changed['commanded_positions']
        assert changed['commanded_positions'] == changed['observed_positions']
        assert len(set(changed['observed_positions'])) > 1
