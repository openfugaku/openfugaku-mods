from elftools.elf.elffile import ELFFile
from fujimod.walkthroughs import walkthrough

from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, check_saved_size, stock_menu


# Option indexes of CUSTOM WIDTH (from 2.20) and CUSTOM HEIGHT (from 1.00): -1000, +1000, -1, +1,
# 0, +10 take the width to 2.30; -10, +10, -100 (1.00 to 99.99), +1 (99.99 to 0.01), +100 the
# height to 1.01.
SIDE_STEPS = ((0, 8, 3, 5, 4, 6), (2, 6, 1, 5, 7))


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('ASPECT RATIO on X-E5 1.12', role='test')
def xe5_aspect(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('SHAPE & ASPECT')
    menu.exercise(menu.shape_row('aspect-ratio'), 'ASPECT RATIO', (
        '17:6', '65:24', '2.35:1', '16:9', '3:2', '4:3', '5:4', '7:6', '1:1'))
    # Relative ranges always reopen at the middle entry. Check the
    # committed pair itself after each native confirmation and Back.
    with (camera.inventory.build / 'mods.elf').open('rb') as stream:
        symbols = ELFFile(stream).get_section_by_name('.symtab')
        table, = [s['st_value'] for s in symbols.get_symbol_by_name('ratios') if s['st_size'] == 52]
    first = menu.shape_row('custom-width')
    expected = [220, 100]
    steps = (-1000, -100, -10, -1, 0, 1, 10, 100, 1000)
    # Each of the nine steps on one side or both, each side's -1000/+1000 or 1/9999 wrap, and
    # 220 -> 230 and 100 -> 101 at the end: a choice costs about 4.5 guest seconds of menu settling.
    for side, title in enumerate(('CUSTOM WIDTH', 'CUSTOM HEIGHT')):
        for index in SIDE_STEPS[side]:
            values = [(expected[side] - 1 + step) % 9999 + 1 for step in steps]
            options = [f'{value // 100}.{value % 100:02}' for value in values]
            menu.choose(first + side, title, options, index, recentered=4)
            expected[side] = values[index]
            assert camera.word(table + 12 * 4) == expected[0] | (expected[1] << 16)
    # The edited proportion now sits between 2.35:1 and 16:9.
    options = ('17:6', '65:24', '2.35:1', '230:101', '16:9', '3:2', '4:3', '5:4', '7:6', '1:1')
    menu.choose(menu.shape_row('aspect-ratio'), 'ASPECT RATIO', options, 4)
    menu.choose(menu.shape_row('aspect-ratio'), 'ASPECT RATIO', options, 3)
    ratio = {'width': expected[0], 'height': expected[1]}
    menu.saved('screen', {'aspect_ratio': ratio, 'custom_aspect_ratios': [ratio]})
    photo = camera.take_photo()
    # The full width of the stock L 3:2 picture and the rows of 230:101 on the 8-row grid.
    width = menu.target['still_sizes'][0]
    rows = width * expected[1] / expected[0]
    check_saved_size(camera.card_file(photo['path']), {(width, int(rows) // 8 * 8 + extra) for extra in (0, 8)})
