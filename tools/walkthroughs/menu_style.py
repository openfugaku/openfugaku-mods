"""Native MENU STYLE selection and persistence shared by renderer guides."""
from contextlib import nullcontext

from fujimod.walkthroughs import ref
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.settings_save import wait_saved
from tools.walkthroughs import saved_settings

ITEM = ref(menu='menu_style_item')
STYLES = ('stock', 'x100vi', 'cupertino', 'teenage', 'eva01', 'fujimod')
LABELS = ('STOCK', 'X100VI', 'CUPERTINO', 'TEENAGE', 'EVA-01', 'FUJIMOD')
SETTINGS = 'FUJIMOD/SETTINGS.JSN'


def offered(style, guide):
    """A guide for X100VI, CUPERTINO, TEENAGE or EVA-01 (style 1-4) runs where the build
    offers that style in MENU STYLE; a body without MENU STYLE has only stock's."""
    return needs(ITEM, LABELS[style])(guide) if 1 <= style <= 4 else guide


def stock_offered(guide):
    """A guide that needs the STOCK style to load from SETTINGS.JSN runs where
    MENU STYLE offers STOCK. A build without Focalized UI already shows stock's
    menu; a Focalized-only build (X70 1.10, X-E2 4.11) offers no STOCK and
    loads FUJIMOD whatever SETTINGS.JSN saves. Call it while a build is selected."""
    from .target import built
    return needs(ITEM, LABELS[0])(guide) if built('focalized-ui') else guide


def choices(camera):
    return choices_for_symbols(camera.symbols)


def choices_for_symbols(symbols):
    if 'x70_menu_style_focalized_only' in symbols:
        return [5]
    result = [5] if 'x70_menu_style_has_focalized_ui' in symbols else []
    result.append(0)
    if 'x70_menu_style_has_themes' in symbols:
        result.append(1)
    if 'x70_menu_style_has_extra_themes' in symbols:
        result.extend(range(2, 5))
    return result


def assert_owner(camera, style):
    assert camera.menu_is_open()
    gl = style == 5
    if getattr(camera, 'focalized_ui_menu', None) is not None:
        assert camera.focalized_ui_menu.open(camera.board) == gl
        assert camera.focalized_ui_display.owns_display(camera.board) == gl
        if not gl:
            assert camera.focalized_ui_menu.closed(camera.board)
    else:
        assert not gl


def saved(camera, style):
    def persisted():
        document = saved_settings.saved(camera)
        if not isinstance(document, dict):
            return False
        menu = document.get('menu', {})
        assert 'theme' not in menu
        return menu.get('style', 'fujimod') == STYLES[style]

    wait_saved(camera, 'x70_menu_settings', persisted, 'persisted MENU STYLE')


def choose(camera, guide, style, *, hold=1.5, illustrate=True):
    if choices(camera) == [style]:
        # One linked style is no choice: MENU STYLE is hidden (the X100T 1.11
        # build offers only STOCK) and that style is already the selected one.
        assert camera.word('x70_menu_style_selected') == style
        return
    navigation = nullcontext() if illustrate else camera._focalized_ui_navigation(capture=False)
    with navigation:
        camera.open_menu_item(ITEM)
        offered = choices(camera)
        index = offered.index(style)
        menu = camera.menu()
        eligible = [row['value'] for row, status in zip(menu['raw_items'], menu['item_statuses']) if status < 2]
        assert eligible == list(range(len(offered))), (eligible, offered)
        select_value(camera, index)
    if illustrate:
        with guide.step('Choose ' + LABELS[style] + ' in MENU STYLE', hold=hold):
            assert camera.menu()['selected_item']['value'] == index
    else:
        assert camera.menu()['selected_item']['value'] == index
    # Acceptance is observed during input processing; the reopened menu is
    # the illustrated result, so skip a redundant settle of the closed picker.
    camera.press('ok', navigation=True, capture=False)
    assert camera.word('x70_menu_style_selected') == style
    return index


def reopen(camera, guide, style, *, expect_save=True, hold=1.5):
    camera.return_to_shooting()
    # Stock SET-UP defers settings writes until REC; an unchanged choice saves nothing.
    if expect_save:
        saved(camera, style)
    camera.press('menu', navigation=True, capture=False)
    # The GL host opens on its frame step: wait for the menu it publishes,
    # not the stock menu stock has open underneath during OPENING.
    if style == 5:
        camera.wait_until(lambda: camera.menu_is_open(), 'the reopened menu', seconds=15)
    else:
        # Stock can briefly expose the SET-UP page it just left before its
        # MENU entry reaches the shooting root. The illustrated frame must
        # be the settled native menu, not that transition.
        camera.wait_until(
            lambda: camera.menu_is_open() and camera.menu()['pointer'] == camera.address('shooting'),
            'the reopened native menu', seconds=15)
    with guide.step('MENU opens ' + LABELS[style], hold=hold):
        assert camera.word('x70_menu_style_selected') == style
        assert_owner(camera, style)


def switch(camera, guide, style, *, hold=1.5):
    """Change the style, leave for live view, and check the reopened menu.

    A renderer change only takes effect on the next menu opening, so every
    recorded switch has to return to REC and open MENU again.
    """
    assert camera.word('x70_menu_style_selected') != style, 'switch needs a different style'
    index = choose(camera, guide, style, hold=hold)
    reopen(camera, guide, style, hold=hold)
    return index
