"""X-S10 3.11: choose every FHD BIT RATE and 4K BIT RATE on the Focal page's MOVIE SETTING tab.

Both rows follow MIC/REMOTE RELEASE in the stills menu's MOVIE SETTING tab. At the mode dial's movie position the camera
has another menu, whose MOVIE SETTING tab holds stock's 20 rows (MOVIEMENU_MOVIE_TBL): there both rows are its last two,
and they are the same settings (`movie_menu`). After each choice the row shows it, the
mod's own choice holds it, and the rate the movie encoder's hook will return for that choice (the mod's rate table,
kbit/s) is the one the row names; STANDARD is 0, stock's own rate. The other row's choice does not move. Each row ends
on the choice it started on.

What the encoder receives is recorded in xs10_recording.py, for STANDARD and 16Mbps in Full HD. No guide records a 4K
movie, so 4K BIT RATE is checked up to the rate the hook would return."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511.static_symbols import local_symbols

FHD = ('FHD BIT RATE', 'FM_VideoBitrate_choice', 'fhd_rates',
       ('STANDARD', '12Mbps', '16Mbps', '24Mbps', '50Mbps', '72Mbps', '100Mbps'))
UHD = ('4K BIT RATE', 'FM_VideoBitrate_4kChoice', 'uhd_rates', ('STANDARD', '130Mbps', '160Mbps', '200Mbps'))

STOCK_MOVIE_ROWS = 20    # MOVIE SETTING of stock's movie menu


def _rates(camera, name):
    """The mod's rate table (video_bitrate.c), kbit/s by choice."""
    symbol = 'video_bitrate.c', name
    address, size = local_symbols(camera.inventory.build / 'mods.elf', {symbol})[symbol]
    return struct.unpack(f'<{size // 4}I', camera.read(address, size))


def _walk(camera, guide, row, other):
    label, choice, table, captions = row
    kept = camera.mod_value(other[1])

    def applied():
        assert camera.mod_value(other[1]) == kept, (label, other[0], camera.mod_value(other[1]))
        return _rates(camera, table)[camera.mod_value(choice)]
    wanted = {text: 0 if text == 'STANDARD' else 1000 * int(text.removesuffix('Mbps')) for text in captions}
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'MOVIE SETTING'))
    start = camera.mod_value(choice)
    listed = nav.walk_picker(camera, guide, label, applied, wanted)
    assert tuple(listed) == captions, listed
    assert camera.mod_value(choice) == start, camera.mod_value(choice)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose every FHD BIT RATE on the X-S10', role='test', feature='video_bitrate')
def fhd_bit_rate(camera, guide):
    _walk(camera, guide, FHD, UHD)


@walkthrough('Choose every 4K BIT RATE on the X-S10', role='test', feature='video_bitrate')
def uhd_bit_rate(camera, guide):
    _walk(camera, guide, UHD, FHD)


@movie_recording_inputs
@walkthrough('Choose the bit rates in the movie menu of the X-S10', role='test', feature='video_bitrate')
def movie_menu(camera, guide):
    camera.set_mode_dial('F')
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'MOVIE SETTING'))
    with guide.step('At F: MOVIE SETTING ends with the bit rate rows'):
        rows = nav.row_labels(camera)
    assert rows[STOCK_MOVIE_ROWS:] == [FHD[0], UHD[0]], rows
    nav.close_page(camera)
    _walk(camera, guide, FHD, UHD)
    _walk(camera, guide, UHD, FHD)
    # One setting in two menus: a choice made at F is the one the still menu shows, and the other way round.
    held = camera.mod_value(FHD[1])
    for dial, other, choice in (('F', 'M', '16Mbps'), ('M', 'F', FHD[3][held])):
        camera.set_mode_dial(dial)
        nav.open_page(camera)
        nav.rail_to(camera, nav.tab_index(camera, 'MOVIE SETTING'))
        nav.set_row(camera, FHD[0], choice)
        nav.close_page(camera)
        camera.set_mode_dial(other)
        nav.open_page(camera)
        nav.rail_to(camera, nav.tab_index(camera, 'MOVIE SETTING'))
        nav.goto_row(camera, FHD[0])
        with guide.step(f'{choice}, chosen at {dial}, in the menu at {other}'):
            assert nav.focused(camera) == (FHD[0], choice), nav.focused(camera)
        nav.close_page(camera)
    assert camera.mod_value(FHD[1]) == held
    assert camera.focal_health().error == 0
