"""The declared DYNAMIC RANGE page takes stock's SHOOTING MENU row.

Only the FM_D_RANGE_PRIORITY_DR_PAGE build declares the page, so `needs`
leaves this guide out of a build that keeps D RANGE PRIORITY on its own row.
"""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs

from .priority import PAGE, choose, locks


@needs(ref(menu=PAGE))
@walkthrough('Stock DYNAMIC RANGE row holds the declared page', role='test')
def page(camera, guide):
    choose(camera, guide, 1)  # AUTO
    # The page stays open in the SHOOTING MENU row stock's DYNAMIC RANGE had,
    # and the page's DYNAMIC RANGE row locks while the priority is on.
    locks(camera, guide, True)
    choose(camera, guide, 0)  # OFF
