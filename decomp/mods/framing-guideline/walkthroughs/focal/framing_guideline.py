"""The release's Framing guideline flow (tools/walkthroughs/release-heroes.json) on an X-Processor 4 body whose Focal
page lists stock's menu: I.Q. > SHAPE & ASPECT > FRAMING GUIDELINE, each choice made with the keys, held by the mod and
shown by its row. The guides carry the shared flow's names (../framing_guideline.py) and part the choices as it does."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

ROW = 'FRAMING GUIDELINE'
STOCK, SPIRALS, SYMMETRY = 'STOCK GUIDE', 'GOLDEN SPIRAL', 'DYNAMIC SYMMETRY'


def _captions(camera):
    """The row's captions, from its list, which is closed again."""
    nav.open_picker(camera, ROW)
    captions = nav.picker_choices(camera)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the list to close')
    return captions


def _choose(camera, guide, includes):
    """Choose the row's captions that `includes` takes. Row 0 is STOCK GUIDE (shape_guide -1); row r is the mod's guide
    type r + 3."""
    nav.open_page(camera)
    nav.enter_group(camera, 'SHAPE & ASPECT')
    captions = _captions(camera)
    assert captions[0] == STOCK and captions[-1] == SYMMETRY and len(captions) == 7, captions
    only = {index for index, caption in enumerate(captions) if includes(caption)}
    assert only, captions
    chosen = nav.walk_picker(camera, guide, ROW, lambda: nav.mod_int(camera, 'shape_guide'),
                             lambda index: -1 if index == 0 else index + 3, only=only)
    assert {captions[index] for index in only} <= set(chosen), (chosen, captions)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough("Stock's framing guideline on the Focal page", role='test', feature='framing_guideline')
def framing_guidelines(camera, guide):
    _choose(camera, guide, lambda caption: caption == STOCK)


@walkthrough('Golden Ratio and Dynamic Symmetry on the Focal page', role='test', feature='framing_guideline')
def proportion_guidelines(camera, guide):
    _choose(camera, guide, lambda caption: caption != STOCK and not caption.startswith(SPIRALS))


@walkthrough('Every Golden Spiral on the Focal page', role='test', feature='framing_guideline')
def spiral_guidelines(camera, guide):
    _choose(camera, guide, lambda caption: caption.startswith(SPIRALS))
