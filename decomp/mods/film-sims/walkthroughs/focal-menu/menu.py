"""X-T3 5.11: IMAGE QUALITY SETTING > FILM SIMULATION in the Focal menu: every film the film-sims mod adds to the
picker (choice keys from 0x20) is selected and applied through the keypad; the first film is restored.

IMAGE QUALITY SETTING > FUJIMOD > FILM ICONS (lib/films/icon-choice/xt3-511): STOCK, TILES and FRAMES through the
keypad. The row's parent is the FUJIMOD page, which the X-T3 builds as a page table of the I.Q. list
(XPP_MENU_IQ_PAGE_TABLES in targets/xt3-511.h), so Focal lists it as the FUJIMOD group of the first tab. Each choice
must set the drawn pack and the PROVIA picker icon record's data word: the pack's blob, or under STOCK the word the
record held before."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

FIRST_ADDED_KEY = 0x20  # film-sims' added-film choice keys; the stock films' keys are below it
# lib/films/xt3-packs (film_xt3_packs.h) and icon-choice/xt3-511/film_icons.c
PACK_FILMS, STYLES = 21, 3  # FILM_XT3_PACK_FILMS, FILM_XT3_STYLES; PROVIA is film 0, PICKER is style 0
STOCK_LAST = 0xcdc          # icon ids below it are stock icon_table records
RECORD, DATA = 12, 8        # struct xpp_icon_record: its size and its data pointer's offset


@walkthrough('Choose the added films on the X-T3', role='test')
def added_films(camera, guide):
    nav.open_page(camera)
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    original, count = opened.picker_current, opened.choices
    # The added films end the list: read them from the last choice back to the first stock one.
    added = []
    for index in range(count - 1, -1, -1):
        nav.move_choice(camera, index)
        key = nav.state(camera).choice_key
        if key < FIRST_ADDED_KEY:
            break
        added.append((index, nav.choice_label(camera), key))
    assert added, 'the picker lists no film the film-sims mod adds'
    added.reverse()
    assert len({label for _, label, _ in added}) == len(added), added
    nav.move_choice(camera, original)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    original_label = nav.focused(camera)[1]
    applied = None
    for index, label, key in added:
        opened = nav.open_picker(camera, 'FILM SIMULATION')
        # The picker opens on the film the mod holds: the previous apply took.
        assert applied is None or opened.picker_current == applied[0], (applied, opened.picker_current)
        nav.move_choice(camera, index)
        with guide.step(f'Choose FILM SIMULATION > {label}'):
            nav.apply_choice(camera, index)
        assert nav.focused(camera) == ('FILM SIMULATION', label), nav.focused(camera)
        applied = (index, label)
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    assert opened.picker_current == applied[0], (applied, opened.picker_current)
    with guide.step(f'Choose FILM SIMULATION > {original_label}'):
        nav.apply_choice(camera, original)
    assert nav.focused(camera) == ('FILM SIMULATION', original_label), nav.focused(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def _provia_word(camera):
    """The address of the PROVIA picker icon record's data word in stock's icon_table."""
    icon = struct.unpack('<I', camera.read(camera.mod_address('film_xt3_pack_stock_ids'), 4))[0] & 0xffffff
    assert icon < STOCK_LAST, hex(icon)
    return camera.stock_address('icon_table') + RECORD * icon + DATA


@walkthrough('Choose FILM ICONS on the X-T3', role='test')
def film_icons_row(camera, guide):
    assert nav.mod_int(camera, 'film_icon_pack') == 0, 'a SETTINGS.JSN pack was drawn at boot'
    word = _provia_word(camera)
    stock = camera.u32(word)
    blobs = camera.mod_address('film_xt3_pack_blobs')
    # film_xt3_pack_blobs[pack - 1][film][style]: PROVIA's PICKER blob of each pack.
    wanted = [stock] + [camera.u32(blobs + 4 * (pack * PACK_FILMS * STYLES)) for pack in range(2)]
    assert len(set(wanted)) == 3 and all(wanted), [hex(value) for value in wanted]
    nav.open_page(camera)
    nav.enter_group(camera, 'FUJIMOD')
    choices = nav.walk_picker(camera, guide, 'FILM ICONS',
                              lambda: (nav.mod_int(camera, 'film_icon_pack'), camera.u32(word)),
                              lambda index: (index, wanted[index]))
    assert choices == ['STOCK', 'TILES', 'FRAMES'], choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0
