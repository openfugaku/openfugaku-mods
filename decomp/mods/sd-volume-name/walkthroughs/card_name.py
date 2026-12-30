"""FORMAT CARD NAME: in-camera FORMAT names the card after the camera date."""
from fujimod.walkthroughs import ref, walkthrough
from io import BytesIO
from PIL import Image
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.sd_presentation import card_labels, show_sd_card, hide_sd_card
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.target import stock_setting_opener

ITEM = 'sd_volume_name_item'
LABELS = ('ON', 'OFF')
FORMAT = stock_setting_opener('UI_SETP_FORMAT')
# struct calendar_service_context: 12-byte request, 16-byte payload, timer.
CALENDAR_CURRENT = 32



def _camera_date(camera):
    """Stock calendar_context.current (years from 2000), last written by a stock clock read."""
    address = camera.catalog.stock_symbols()['calendar_context']
    year, month, day = camera.board.read_memory(address + CALENDAR_CURRENT, 3, 0)
    return f'{2000 + year:04d}-{month:02d}-{day:02d}'


def _choose(camera, guide, index):
    hide_sd_card(guide)
    item = ref(menu=ITEM)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose {LABELS[index]}'):
        select_choice(camera, index)
    camera.press('menu')


def _format(camera, guide):
    card = CardFiles.for_board(camera.board)
    before = card.state()['revision']
    with guide.step(t'Choose {FORMAT.path()}'):
        camera.select_menu_item(FORMAT)
    camera.press('right', navigation=True)
    with guide.step('Choose OK'):
        # FORMAT owns a stock dialog; the menu cursor stays on its opening row.
        camera.press('up')
        overlay = show_sd_card(camera, guide)
        assert overlay.visible
        old_paths = overlay.paths
    camera.press('menu')
    def formatted():
        ui = camera.session.sample(False)['ui']
        state = card.state()
        return state['revision'] != before and not state['busy'] and not ui['busy'] and not ui['pending']
    camera.wait_until(formatted, 'native card format', seconds=60)
    overlay = show_sd_card(camera, guide, formatted=True)
    assert not overlay.paths, overlay.paths
    assert not any(path in overlay.paths for path in old_paths)
    camera.return_to_shooting()


def _existing_photo():
    data = BytesIO()
    Image.new('RGB', (160, 120), (90, 120, 150)).save(data, 'JPEG')
    return data.getvalue()


@card_files({'DCIM/100_FUJI/DSCF0001.JPG': _existing_photo()})
@walkthrough('Name the card after the format date', role='hero', feature='sd_volume_name',
             hero=ref(menu=ITEM))
def card_name(camera, guide):
    for index in (1, 0):
        _choose(camera, guide, index)

        def verify(camera, guide, index=index):
            _format(camera, guide)
            with guide.step('Return to shooting with the formatted card'):
                boot, root = card_labels(camera)
                overlay = show_sd_card(camera, guide)
            if index == 0:
                date = _camera_date(camera)
                assert root == date, (boot, root, date)
                assert boot in (None, date), (boot, date)
                assert overlay.label == date
            else:
                assert root is None and boot in (None, 'NO NAME', ''), (boot, root)
                assert overlay.label == '(untitled)'

        camera.verify_option(ITEM, index, verify)
