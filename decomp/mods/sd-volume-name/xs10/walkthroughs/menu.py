"""X-S10 3.11: SET UP > SAVE DATA SET-UP > FORMAT CARD NAME in the Focal menu.

`format_card_name_row` chooses every value through the keypad. The X-S10 compiles the X-E4's Focal page, and its
navigation is the X-E4's (`emulator.viewer.xs10_311.focal_nav`), so the X-E4 guide's steps and checks run there
unchanged; only the guide this body reports is its own.

`format_names_card` checks what the row does to the card, on the emulated SD card's own sectors
(`sd_presentation.card_labels`: the label in the boot sector and the root folder's volume-label entry). SET UP > USER
SETTING > FORMAT is stock's: MENU/OK on the Focal row hands over to stock's question, whose OK formats the card. The
card starts with a photograph of an earlier day, and the camera clock is first set to a date whose month and day
differ (USER SETTING > DATE/TIME; the emulated clock starts on 1 January). With FORMAT CARD NAME ON the format erases
the photograph and names the card YYYY-MM-DD, the capture date stock writes into a photograph taken right after it.
With it OFF the next format erases that photograph and the card has no name.

The still path is the declared still-develop stand-in with no lens (the X-S10 adapter's still setup)."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.photos import capture_time
from tools.walkthroughs.sd_presentation import card_labels

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511 import focal_date_time

shared = import_module('decomp.mods.sd-volume-name.xe4.walkthroughs.menu')
# A photograph of an earlier day in DCIM/100_FUJI.
EARLIER = import_module('decomp.mods.date-folders.walkthroughs.date_folders').EARLIER
handoff = import_module('decomp.mods.focalized-ui.xs10.walkthroughs._handoff')
actions = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.stock_actions')

ITEM = 'sd_volume_name_item'
OFF = 1                 # the row's second choice (xpp/volume_name.c)


@walkthrough('Choose FORMAT CARD NAME on the X-S10', role='test')
def format_card_name_row(camera, guide):
    shared.format_card_name_row(camera, guide)


def _photos(camera):
    """The paths of every file below DCIM on the SD card, from the card's FAT."""
    def files(entries):
        for entry in entries:
            if entry['kind'] == 'directory':
                yield from files(entry['children'])
            else:
                yield entry['path'].lstrip('/')
    return [path for path in files(CardFiles.for_board(camera.board).tree()['entries']) if path.startswith('DCIM/')]


def _format(camera, guide):
    """SET UP > USER SETTING > FORMAT > OK, from the shooting screen or the USER SETTING page; returns the card's
    two labels once stock has formatted it and shows its shooting screen."""
    assert _photos(camera), 'the card has no photograph to erase'
    if nav.page_open(camera):
        nav.goto_row(camera, 'FORMAT')
    else:
        actions._to_row(camera, 'USER SETTING', 'FORMAT')
    handoff.press_ok(camera, lambda: not nav.page_open(camera) and not handoff.active(camera)
                     and actions._question(camera), "stock's FORMAT question")
    with guide.step("MENU/OK on FORMAT: stock's question"):
        pass
    camera.press('up', until=False, description='UP to OK')
    card = CardFiles.for_board(camera.board)
    before = card.state()['revision']
    camera.press('menu_ok', until=False, description='OK')

    def formatted():
        state = card.state()
        return not state['busy'] and state['revision'] != before and not actions._question(camera)
    camera.wait_until(formatted, 'stock to format the card', seconds=60)
    camera.return_to_shooting()
    assert not _photos(camera), _photos(camera)
    return card_labels(camera)


@still_capture_inputs
@card_files(EARLIER)
@walkthrough('FORMAT CARD NAME names the card FORMAT formats after the date on the X-S10', role='test')
def format_names_card(camera, guide):
    camera.prepare_still_capture()
    camera.start_scene()
    assert camera.mod_value('save_data_date_card_name') == 1, 'FORMAT CARD NAME starts ON'
    actions._to_row(camera, 'USER SETTING', 'DATE/TIME')
    shown = ' '.join(focal_date_time.set_date(camera, nav, (1, 2, 4))[:3])
    with guide.step(f'Set DATE/TIME to {shown}'):
        pass

    boot, root = _format(camera, guide)
    with guide.step('Take a photo on the card formatted with FORMAT CARD NAME on'):
        photo = camera.take_photo()
    taken = capture_time(camera.card_file(photo['path']))
    assert taken.month != taken.day, taken
    with guide.step(f'The card is named {root}, the date of the photo'):
        assert boot == root == taken.strftime('%Y-%m-%d'), (boot, root, taken)

    apply_menu_choice(camera, guide, ITEM, OFF, 'OFF')
    assert camera.mod_value('save_data_date_card_name') == 0
    boot, root = _format(camera, guide)
    with guide.step('The card formatted with FORMAT CARD NAME off has no name'):
        assert root is None and boot in ('', 'NO NAME'), (boot, root)
    assert camera.focal_health().error == 0, camera.focal_health()
