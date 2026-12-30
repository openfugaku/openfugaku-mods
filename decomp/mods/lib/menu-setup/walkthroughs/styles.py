"""Verify every menu style offered by this compiled image."""
from fujimod.walkthroughs import option, walkthrough
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.menu_style import ITEM, choices, choose, reopen
from tools.walkthroughs.target import built_symbols_or_none


symbols = built_symbols_or_none()
website_hero = (option(ITEM, 'X100VI')
                if symbols is None or 'x70_menu_style_has_themes' in symbols else ITEM)


@needs(ITEM)
@walkthrough('Apply MENU STYLE and reopen the menu', role='hero', feature='menu_theme',
             hero=website_hero)
def available(camera, guide):
    offered = choices(camera)
    item = camera.inventory.items[camera.symbols['menu_style_item']]
    assert len(offered) == item['choice_count'], 'Compiled MENU STYLE count differs from native providers'
    # The first offered style can already be active. Start with a different
    # choice so every verify_option observes an actual native commit.
    if offered and offered[0] == camera.word('x70_menu_style_selected'):
        offered = offered[1:] + offered[:1]
    if 1 in offered:
        # This recording illustrates the X100VI choice on builds with themes.
        # Their other style recordings cover the rest of the linked catalog.
        offered = [1 if camera.word('x70_menu_style_selected') != 1 else offered[0]]
    for style in offered:
        input_start = len(guide.report['inputs'])
        unchanged = len(offered) == 1 and camera.word('x70_menu_style_selected') == style
        index = choose(camera, guide, style, hold=.6)

        def verify(camera, guide):
            # Each choice proves its native apply and reopened renderer. Let
            # intermediate writes coalesce; check the resulting document once
            # after the last choice instead of idling in REC for every style.
            reopen(camera, guide, style,
                   expect_save=not unchanged and style == offered[-1], hold=.6)
            camera.select_menu_item(ITEM)
            with guide.step('View MENU STYLE', hold=.6):
                assert camera.word('x70_menu_style_selected') == style
                assert camera.menu_is_open()

        if unchanged:
            inputs = guide.report['inputs']
            accepted = [i for i in range(input_start, len(inputs))
                        if inputs[i].get('name') == 'menu_ok_button' and inputs[i].get('pressed') is True]
            assert accepted, 'STOCK confirmation lacks a native OK input'
            camera.verify_unchanged_singleton('menu_style_item', index, accepted[-1], verify)
        else:
            camera.verify_option('menu_style_item', index, verify)
