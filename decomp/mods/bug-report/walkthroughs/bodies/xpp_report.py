"""BUG REPORT on the X-T20: the menu row writes an archive to the card and shows its QR code.

This body has no shortcut button. FM_ReportActivate notes the display planes that are on the LCD when the
row is chosen and the report task copies them, so the guide compares the archived screen with the frame
the display controller had scanned out before the press."""
from importlib import import_module
from io import BytesIO
import json
from pathlib import Path
import tarfile

import jsonschema
import numpy as np
from PIL import Image
import zxingcpp

from decomp.mods.focalized_ui.walkthroughs import xpp_menu
from decomp.mods.focalized_ui.walkthroughs.hero import _page_title
from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardFiles

inspect_link = import_module('decomp.mods.bug-report.walkthroughs.report').inspect_link
PAGES = 'FUJIMOD SET-UP', 'DEV TOOLS', 'DEVELOPER SETTING'
SCHEMA = Path(__file__).parents[2] / 'schemas/manifest.schema.json'
# report.h phases, and port.h's status without a card.
IDLE, DONE, FAILED = 0, 4, 5
NO_SD_CARD = -19
LCD = 720, 480


def focus(camera, label):
    """Press DOWN until the focus is on the row with this label."""
    page = camera.focalized_ui_menu.snapshot(camera.board)
    for _ in range(page.item_count + 1):
        if page.text(page.focused_label) == label:
            return
        before = page.focused
        camera.press('down', navigation=True, capture=False)
        page = xpp_menu._page(camera, f'the focus after row {before}', lambda p, before=before: p.focused != before)
    raise AssertionError(f'{_page_title(page)} has no row {label} the focus can reach')


def select_report(camera):
    """FUJIMOD SET-UP is a page of its own, not a table of stock's menu, so its rows are found by label."""
    graph = camera.menu_graph
    setup = graph.nodes[graph.roots['roles']['setup']]
    camera.select_menu_item(ref(menu=setup['node_index'], key=graph.table(setup['address'])['rows'][0]['value']))
    for title in PAGES:
        focus(camera, title)
        camera.press('ok', navigation=True, capture=False)
        xpp_menu._page(camera, title, lambda p, title=title: _page_title(p) == title)
    focus(camera, 'BUG REPORT')


def rgb(frame):
    return np.asarray(Image.open(BytesIO(frame.png())).convert('RGB'))


def as_rgb565(pixels):
    """The frame as an RGB565 bitmap reader expands it again."""
    levels = pixels.astype(np.uint16)
    return np.stack(((levels[:, :, 0] >> 3) * 255 // 31, (levels[:, :, 1] >> 2) * 255 // 63,
                     (levels[:, :, 2] >> 3) * 255 // 31), axis=-1).astype(np.uint8)


def signed(camera, name):
    return (camera.word(name) ^ 1 << 31) - (1 << 31)


def close(camera, guide):
    with guide.step('Press DISP/BACK to return to the menu'):
        camera.press_and_wait('back', lambda: not camera.word('report_visible')
                              and camera.word('report_phase') == IDLE, 'the closed report')
        assert zxingcpp.read_barcode(Image.fromarray(rgb(camera.capture()))) is None


def finish(camera, phase):
    camera.wait_until(lambda: camera.word('report_phase') in (DONE, FAILED) and camera.word('report_visible')
                      and not camera.word('report_loading'), 'the finished report', seconds=30)
    assert camera.word('report_phase') == phase, signed(camera, 'report_error')


def inspect_archive(camera, guide, shown):
    """The TAR file on the card: the screen, the event log and the manifest."""
    path = bytes(camera.board.read_memory(camera.symbols['report_path'], 64, 0)).split(b'\0', 1)[0].decode()
    raw = CardFiles.for_board(camera.board).read(path.split(':', 1)[1].replace('\\', '/'))
    (guide.output / 'report.tar').write_bytes(raw)
    with tarfile.open(fileobj=BytesIO(raw)) as archive:
        assert archive.getnames() == ['screen.bmp', 'fujimod-log.bin', 'manifest.json'], archive.getnames()
        manifest = json.load(archive.extractfile('manifest.json'))
        jsonschema.validate(manifest, json.loads(SCHEMA.read_text()))
        assert manifest['format_version'] == 1 and manifest['firmware'] == camera.catalog.firmware_id
        assert len(manifest['commit']) == 40 and manifest['captured_at']
        sizes = {item['path']: item.get('bytes', 0) for item in manifest['files'] if not item.get('status')}
        assert sizes == {name: archive.getmember(name).size for name in archive.getnames()[:-1]}, sizes
        records = archive.extractfile('fujimod-log.bin').read()
        assert records and len(records) % 40 == 0
        with Image.open(BytesIO(archive.extractfile('screen.bmp').read())) as image:
            assert image.format == 'BMP' and image.size == LCD
            image.save(guide.output / 'archive-screen.png')
            different = np.abs(np.asarray(image.convert('RGB')).astype(int) - as_rgb565(shown)).max(axis=2)
    guide.report['archived_screen'] = dict(different_pixels=int((different > 0).sum()), largest=int(different.max()))
    # The planes are blended in 8 bits and rounded once more, so a pixel can land one RGB565 step away.
    assert different.max() <= 9, guide.report['archived_screen']
    return path, raw, manifest


@walkthrough('Report a camera bug from the menu')
def capture(camera, guide):
    camera.set_focus_mode('mf')
    with guide.step('Choose BUG REPORT'):
        select_report(camera)
        shown = rgb(camera.capture())
    with guide.step('Press MENU/OK and scan the QR code to report the bug', hold=6):
        camera.press_and_wait('ok', lambda: camera.word('report_phase') != IDLE, 'the requested report')
        finish(camera, DONE)
        path, raw, manifest = inspect_archive(camera, guide, shown)
        url, link = inspect_link(camera, path, raw, manifest)
    guide.report['bug_report'] = dict(path=path, bytes=len(raw), manifest=manifest, issue_url=url, link=link)
    close(camera, guide)


@walkthrough('Report a camera bug without a memory card')
def no_card(camera, guide):
    camera.set_focus_mode('mf')
    select_report(camera)
    with guide.fixture('Take the SD card out'):
        CardFiles.for_board(camera.board).set_inserted(False)
    with guide.step('Choose BUG REPORT without a memory card'):
        camera.press_and_wait('ok', lambda: camera.word('report_phase') != IDLE, 'the requested report')
        finish(camera, FAILED)
        assert signed(camera, 'report_error') == NO_SD_CARD
        assert zxingcpp.read_barcode(Image.fromarray(rgb(camera.capture()))) is None
    close(camera, guide)
