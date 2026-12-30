"""Native GPU review of viewport-derived rows and stock-sized capital letters."""
import json
from io import BytesIO
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from .hero import _app_snapshot, _published_snapshot, _snapshot_record


def settled(camera):
    camera.wait_until(lambda: (page := _app_snapshot(camera)) is not None
                      and page.row_height > 0 and not camera.word(camera.symbols['FM_FocalHost_animationRunning']),
                      'the published row geometry and motion to settle')
    return _published_snapshot(camera)


def geometry(page, *, root=False):
    assert page.row_height == (58 if root else 57), page.row_height
    assert page.title_height == page.guide_height == 48 and page.tab_height == 53, (
        page.title_height, page.guide_height, page.tab_height)
    if root:
        assert page.rows_top == 48 and page.rows_height == 432
        assert page.row_height == round(page.rows_height / 7.5)
        assert page.first_visible <= page.focused < page.first_visible + page.visible_count


def capital_height(camera, guide, page):
    """Measure the capital-letter ink in AUTOFOCUS SETTING's label."""
    from tools.focalized_ui.drawn_text import drawn_text_boxes

    path = guide.output / guide.report['steps'][-1]['screenshot']
    with Image.open(path) as source:
        pixels = source.convert('RGB')
    boxes = dict(drawn_text_boxes(camera.board, camera.symbols))
    left, top, right, bottom = boxes['AUTOFOCUS SETTING']
    left = max(left, round(page.rows_left + 75))
    background = max(pixels.getpixel((left, top + 2)))
    ink = [y for y in range(top, bottom)
           if any(min(pixels.getpixel((x, y))) > background + 20
                  for x in range(left, min(right, left + 75)))]
    assert ink and ink[-1] - ink[0] + 1 == 25, (ink, page.focused)
    return ink[-1] - ink[0] + 1


def _title_ink(pixels, left):
    return [y for y in range(48)
            if any(min(pixels.getpixel((x, y))) > 80 for x in range(left, 640))]


def wait_title(camera, left):
    """Wait for the native renderer to present the title's glyphs."""
    def visible(png):
        with Image.open(BytesIO(png)) as source:
            ink = _title_ink(source.convert('RGB'), left)
        return bool(ink) and ink[-1] - ink[0] + 1 == 17
    camera.capture(pixels=visible)


def title_ink(guide, left):
    path = guide.output / guide.report['steps'][-1]['screenshot']
    with Image.open(path) as source:
        pixels = source.convert('RGB')
    # Every page, popup and sheet draws the grouped title bar.
    assert pixels.getpixel((710, 2)) == (20, 20, 20)
    assert pixels.getpixel((710, 47)) == (72, 72, 76)
    # Exclude the stock title icon and page counter; keep the capitals alone.
    ink = _title_ink(pixels, left)
    assert ink and ink[-1] - ink[0] + 1 == 17, ink
    assert max(pixels.crop((left, 0, 640, 48)).getextrema()[0]) == 180


@walkthrough('Review 7.5-row pages and 25-pixel capitals on the native GPU', role='test')
def screens(camera, guide):
    records = {}
    camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x8d))
    page = settled(camera)
    with guide.step('Shooting rows keep their height beneath the title'):
        geometry(page, root=True)
        assert page.text(page.focused_label) == 'AUTOFOCUS SETTING'
        wait_title(camera, 162)
    title_ink(guide, 162)
    records['root'] = _snapshot_record(page)
    records['capital_height'] = capital_height(camera, guide, page)

    camera.open_menu_item(ref(menu='ui_shooting_menu_node', key=0x8d))
    page = settled(camera)
    with guide.step('AUTOFOCUS SETTING uses the shared row height'):
        geometry(page)
        assert page.depth == 2 and page.text(page.title) == 'AUTOFOCUS SETTING'
        assert page.rows_left == 0 and page.rows_width == 720
        assert page.rows_top == 48 and page.rows_height == 432
        assert camera.menu()['screen_kind'] == 'full_page'
        wait_title(camera, 97)
    title_ink(guide, 97)
    records['submenu'] = _snapshot_record(page)

    camera.open_menu_item(ref(menu='ui_setup_menu_node', key=0x44))
    page = settled(camera)
    with guide.step('SOUND & FLASH popup uses the shared row height'):
        geometry(page)
        assert page.popup_open and abs(page.popup_option_pitch - page.row_height) < .001
    records['popup'] = _snapshot_record(page)

    camera.open_menu_item(ref(menu=0x15))
    page = settled(camera)
    with guide.step('DISPLAY CUSTOM SETTING uses the shared row height'):
        geometry(page)
        assert page.popup_open and page.popup_options_top == 48
        assert abs(page.popup_option_pitch - page.row_height) < .001
        wait_title(camera, 166)
    title_ink(guide, 166)
    records['window'] = _snapshot_record(page)

    camera.open_menu_item(ref(menu='ui_setup_menu_node', key=0x5a))
    page = settled(camera)
    with guide.step('BUTTON/DIAL SETTING uses the shared row height'):
        geometry(page)
        assert page.text(page.title) == 'BUTTON/DIAL SETTING' and page.rows_left == 0
        wait_title(camera, 300)
    title_ink(guide, 300)
    records['full_page'] = _snapshot_record(page)
    (guide.output / 'geometry.json').write_text(json.dumps(records, indent=2) + '\n')
