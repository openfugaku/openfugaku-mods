"""Every MENU STYLE the image links, through native input, then reopened."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.menu_style import LABELS, STYLES, choose, choices_for_symbols, reopen
from tools.walkthroughs.target import built_symbols

OFFERED = choices_for_symbols(built_symbols())


def _style(style):
    @walkthrough('Open MENU with ' + LABELS[style], role='test')
    def verify(camera, guide):
        # Each style must be an actual change, rather than the active one reapplied.
        if camera.word('x70_menu_style_selected') == style:
            other = next(index for index in OFFERED if index != style)
            choose(camera, guide, other)
            reopen(camera, guide, other)
        index = choose(camera, guide, style)
        camera.verify_option('menu_style_item', index,
            lambda camera, guide: reopen(camera, guide, style))
    verify.walkthrough_factory = True
    return verify


# A single available style has no MENU STYLE row.
for _style_index in (OFFERED if len(OFFERED) > 1 else ()):
    globals()[STYLES[_style_index]] = _style(_style_index)
