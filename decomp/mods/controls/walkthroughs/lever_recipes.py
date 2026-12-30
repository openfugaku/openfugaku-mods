"""Custom settings recalled by the Auto lever reach live view at once."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from .auto import ITEM, _lever
from tools.walkthroughs.live_view import live_look
from .controls import CARD, _choose, _option, _ready, expect_live_view_change


@card_files(CARD)
@walkthrough('Auto lever: recall custom settings without opening Q', role='test', feature='unlocked_controls')
def recall_live_view(camera, guide):
    _choose(camera, guide, ITEM, _option('select_recipe'))
    camera.return_to_shooting()
    _ready(camera, 'recipes_recall_value')
    recall = camera.symbols['recipes_recall_value']
    # Default positions: MANUAL recalls C1, AUTO recalls C2 (different films).
    slots = {'manual': 0, 'AUTO': 1}
    order = ['AUTO', 'manual']
    if camera.control_position('auto_mode_selector_lever') == 'AUTO':
        order.reverse()
    for position in order:
        slot = slots[position]
        before = live_look(camera)
        with guide.step(f'Move the Auto lever to {position.upper()}: live view shows C{slot + 1}'):
            _lever(camera, guide, position, lambda slot=slot: camera.word(recall) == slot)
            expect_live_view_change(camera, before, f'recalling C{slot + 1}')
