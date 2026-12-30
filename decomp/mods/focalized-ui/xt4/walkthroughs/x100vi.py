"""X-T4 2.12: the menu a camera with no saved MENU STYLE opens: the X100VI look (xt3_menu_tree.c) over stock's menus.
The rail goes round every tab, a stock value is chosen in its list, reads back from stock and is restored, and BACK
gives the shooting screen back. Keys only; the menu's state is read from what it publishes."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav, tree_nav as nav
from tools.walkthroughs.fixtures import card_files

X100VI = 1                      # xt3_menu_style.h FOCALIZED_XT3_STYLE_X100VI
ROW = 'COLOR SPACE'             # a stock value of two plain options, near the top of the first tab
SHOOTING_MENU, SET_UP, MY_MENU = 'SHOOTING MENU', 'SET UP', 'MY MENU'


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Open the menu and choose a setting on the X-T4', role='test', feature='focalized_ui')
def shooting_menu(camera, guide):
    assert focal_nav.local_int(camera, 'xt3_style') == X100VI
    with guide.step('Press MENU/OK'):
        nav.open_menu(camera)
    first = nav.tab(camera)
    assert nav.text(nav.observed(camera).title) == SHOOTING_MENU, nav.text(nav.observed(camera).title)

    titles = []
    for _ in range(nav.TAB_LIMIT):
        page = nav.next_tab(camera)
        title = nav.text(nav.observed(camera).title)
        titles.append(title)
        if title in (SET_UP, MY_MENU):
            with guide.step(f'Show the {title} tab'):
                pass
        if page == first:
            break
    # The grouped tabs show one SHOOTING MENU; SET UP and MY MENU end the rail, which wraps to the first tab.
    assert nav.tab(camera) == first and titles[-3:] == [SET_UP, MY_MENU, SHOOTING_MENU], titles
    assert len(titles) > 3 and set(titles[:-3]) == {SHOOTING_MENU}, titles
    nav.to_rows(camera)

    nav.find_label(camera, ROW)
    original = nav.open_picker(camera, ROW).option_index
    other = 1 - original
    for index, step in ((other, 'the other option'), (original, 'its original option')):
        with guide.step(f'Choose {ROW} > {step}'):
            key = nav.apply_option(camera, index, ROW)
        record = nav.apply_record(camera)
        assert record['key'] == key and record['stage'] == nav.APPLY_DONE, (record, key)
        # The list opens on the option stock holds.
        opened = nav.open_picker(camera, ROW)
        assert opened.option_count == 2 and (opened.option_index, opened.picker_current) == (index, key), (
            opened.option_count, opened.option_index, opened.picker_current, key)
    nav.press(camera, 'back', lambda: nav.observed(camera).picker == 0, f'the {ROW} list to close')

    with guide.step('Press BACK to return to the shooting screen'):
        nav.close_menu(camera)
        assert camera.mode() == camera.catalog.modes['record'], camera.state()
    assert camera.focal_health().error == 0
