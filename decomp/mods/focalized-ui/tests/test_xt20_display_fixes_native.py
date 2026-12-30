"""Native input regressions for X-T20 Focal display fixes."""
import pytest

from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import PROBE_HIDDEN, menu, open_sections, rec_checkpoint

pytestmark = [
    pytest.mark.slow,
    pytest.mark.focalized_ui_cpu_seconds(75),
    pytest.mark.timeout(120),
]


def presented(menu):
    layout, requested, shown, _ = menu.words('FM_FocalHostStatus', 4)
    return layout == requested == shown


def visible(menu):
    return not menu.words('FM_XppFocal_probe', PROBE_HIDDEN + 1)[PROBE_HIDDEN]


def assets_complete(menu):
    return menu.words('FM_FocalRenderer_presentedAssetsPending', 1) == (0,)


def wait_for_complete_frame(menu):
    for _ in range(100):
        if presented(menu) and assets_complete(menu):
            return
        menu.camera.run(20_000_000)
    pytest.fail(f'Frame did not settle: {menu.words("FM_FocalHostStatus", 4)}, '
                f'pending assets={menu.words("FM_FocalRenderer_presentedAssetsPending", 1)}')


def test_rec_iso_opens_at_current_value(menu):
    menu.goto_tab(2)
    open_sections(menu, ((7, 225),))
    state = menu.words('FM_XppFocal_menuState', 11)
    # ISO 200 is key 11 at raw row 20, on page 3 of the eight-row pages.
    assert (state[9], state[5], state[6]) == (20, 2, 4), state


def test_rec_white_balance_shift_presents_and_applies(menu):
    def live():
        return menu.words('Focalized_xt20LiveProbe', 16)

    menu.goto_tab(0)
    menu.select(6)
    menu.press('EXE_M')
    menu.until(lambda: live()[0])
    wait_for_complete_frame(menu)
    menu.press('RIGHT')
    menu.until(lambda: live()[7])
    wait_for_complete_frame(menu)
    opened = live()
    menu.press('UP')
    menu.until(lambda: live()[9] > opened[9])
    wait_for_complete_frame(menu)
    assert live()[13] == opened[13] + 1
    menu.press('DISP_B')
    menu.until(lambda: not live()[7])
    wait_for_complete_frame(menu)
    assert live()[0] and live()[13] == opened[13]
    menu.press('RIGHT')
    menu.until(lambda: live()[7])
    wait_for_complete_frame(menu)
    menu.press('UP')
    menu.press('EXE_M')
    menu.until(lambda: live()[10] == opened[10] + 1)


def options(menu):
    """The open value list: its table key, row count and focused row."""
    state = menu.words('FM_XppFocal_menuState', 14)
    return state[11], state[12], state[13]


def listed(menu):
    """Focal's own list as it opened: ready, row count."""
    return menu.words('FM_XppFocal_ownListProbe', 4)[:2]


def test_bkt_film_captions_reach_the_panel_with_glyphs(menu):
    menu.goto_tab(2)
    open_sections(menu, ((1, 219), (0, 293), (3, 408)))
    menu.until(lambda: presented(menu))
    menu.press('EXE_M')
    # The film list is Focal's shared value list now (a plain value list, so it
    # has no stock-mirrored option key): stock's own screen for it is not
    # shown, and the captions still reach the panel as glyphs.
    menu.until(lambda: listed(menu)[0] == 1 and listed(menu)[1] > 1)
    wait_for_complete_frame(menu)
    assert visible(menu)

    # Follow Focal_LayerTree.arena to the display-list text used by the
    # renderer. The target ABI uses 32-bit pointers and words.
    toolkit, = menu.words('FM_FocalHost__toolkit', 1)
    tree_offset, = menu.words('FM_FocalHost_treeOffset', 1)
    arena = menu.camera.word(toolkit + tree_offset + 12)
    text = menu.camera.word(arena + 12)
    used = menu.camera.word(arena + 20)
    captions = bytes(menu.camera.board.read_physical(text, used))
    assert b'PRO Neg. Hi' in captions
    assert b'PRO Neg. Std' in captions


def test_bkt2_covers_stock_after_bkt1_handoffs(menu):
    """BKT1's and BKT2's lists are Focal's shared value list over their page.

    Each list opens over the BKT1 SETTING page (293) with its own table, goes
    back to that page, and the next one opens over it again; stock's own
    screen never takes the display and the menu keeps its page.
    """
    menu.goto_tab(2)
    open_sections(menu, ((1, 219), (0, 293)))
    for raw, table in ((1, 406), (4, 409)):
        menu.select(raw)
        menu.press('EXE_M')
        menu.until(lambda: options(menu)[0] == table and options(menu)[1] > 1
                   and visible(menu))
        wait_for_complete_frame(menu)
        assert menu.focus()[2] == 293, menu.focus()
        menu.press('DISP_B', after=120_000_000)
        menu.until(lambda: options(menu)[0] == 0 and menu.focus()[2] == 293
                   and visible(menu) and presented(menu))
        if table == 406:
            open_sections(menu, ((3, 408),))
            assert menu.focus()[2] == 408 and visible(menu)
            menu.until(lambda: presented(menu))
            menu.press('DISP_B')
            assert menu.focus()[2] == 293
    menu.press('DISP_B', after=120_000_000)
    menu.until(lambda: menu.focus()[2] == 219 and visible(menu) and presented(menu))
    open_sections(menu, ((1, 293),))
    menu.until(lambda: presented(menu))
    assert visible(menu), menu.stock()
