"""Every CLARITY value, with one shared checkerboard reference."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from . import shooting_menu as menu

# The values this guide photographs: the strongest of each sign. The per-value
# guides photograph the rest.
PHOTOGRAPHED = (5, -5)


@still_capture_inputs
@walkthrough('Choose every CLARITY value', role='hero', hero=ref(menu='clarity_item'))
def clarity(camera, guide):
    off_y, base, results = menu._prepare(camera, guide)
    for value in (*range(1, 6), *range(-5, 1)):
        # One picker session per value: the row's own selection is the first
        # illustrated step's work, not a screen of its own.
        menu._choose(camera, guide, value, off_y, base, results, row_step=False,
                     photograph=value in PHOTOGRAPHED, choice_step=value in PHOTOGRAPHED)
    camera.wait_until(lambda: menu._saved(camera) == 0, 'CLARITY 0 saved', seconds=10)
    assert results['+5']['observed'] > base + 3, results
    assert results['-5']['observed'] < base - 3, results
    guide.report['contrast'] = results
