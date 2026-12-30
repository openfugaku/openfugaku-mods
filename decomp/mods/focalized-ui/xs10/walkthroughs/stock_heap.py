"""X-S10 3.11: stock keeps enough of its own heap for its largest screens while the card's mods are in.

Stock's graphics library allocates each box and path of a screen from stock's 2 MiB C heap and loops forever when it
gets nothing (`ALLOCATE_OR_LOOP`): the camera hangs until the battery is pulled. A camera did on WHITE BALANCE >
CUSTOM 1 (2026-12-23), because the mods held 1,277,144 bytes of that heap (lib/memory/xpp/native-heap/README.md).

Focus-area selection with 425 points needs almost as much (716,800 bytes against 720,896). HALATION is on, because it
needs the still passes' effect arena. The screen must be drawn, no core may stand in stock's loop, the heap must keep
`ROOM` bytes at its fullest, and keys must still work."""
import struct

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

TIMER_HZ = 54_000_000                   # fujimod/catalog/soc/xp4/soc.json
HEAP_END, HEAP_LIMIT = 0x017ba428, 0x01eaeeec   # stock's break word, and the end its sbrk (0x012aabc0) refuses to pass
HEAP_START = HEAP_LIMIT - 0x200000      # where the break stood before the first allocation
ALLOCATE_OR_LOOP = 0x013ee080           # vglib's allocator callback: `b .` when malloc returned nothing
ROOM = 0x20000                          # the largest block a mod takes for one shot (SMOOTH SKIN, 121,092 bytes)


def _seconds(camera, since):
    return (camera.board.virtual_ticks - since) / TIMER_HZ


def _run(camera, duration):
    start = camera.board.virtual_ticks
    while _seconds(camera, start) < duration:
        camera._run(500_000)


def _drive(camera, key, pressed):
    camera._drive(next(row for row in camera._ids().rows if row.get('debug_key') == key), pressed)


def _tap(camera, key, after=1.0):
    _drive(camera, key, True)
    _run(camera, 0.12)
    _drive(camera, key, False)
    _run(camera, after)


def in_use(camera):
    """(bytes, blocks) in use in stock's heap, counted from its allocator's own chunks: the word at +4 of each is its size,
    and bit 0 of it says that the chunk before is in use. The last chunk is the free rest up to the break.

    The break itself says nothing about a leak: a block that finds no hole moves it up a page or two, and the allocator
    gives that room back only when more than 128 KiB are free there."""
    start, end = (HEAP_START + 7) & ~7, camera.word(HEAP_END)
    sizes = struct.unpack(f'<{(end - start) // 4}I', camera.board.read_memory(start, (end - start) // 4 * 4))
    at, used, blocks = 0, 0, 0
    while True:
        size = sizes[at + 1] & ~3
        assert size >= 16 and start + 4 * at + size <= end, f'no chunk at {start + 4 * at:#x}: {size:#x}'
        if start + 4 * at + size == end:
            return used, blocks
        at += size // 4
        if sizes[at + 1] & 1:
            used, blocks = used + size, blocks + 1


def settled(camera):
    """`in_use` at its lowest within 4 s. Stock holds the boxes of a screen it has left until it draws again: 103 blocks,
    10 KB, for up to 2 s after the Focal page closed. So one reading may hold them and the next not."""
    readings = []
    for _ in range(8):
        readings.append(in_use(camera))
        _run(camera, 0.5)
    return min(readings)


def opens_a_large_screen(camera, key):
    """Press `key`, which opens one of stock's 425-box screens; the bytes left in stock's heap at its fullest."""
    frame, fullest, start, released = camera.frame_sequence(), 0, camera.board.virtual_ticks, False
    _drive(camera, key, True)
    while (passed := _seconds(camera, start)) < 4:
        camera._run(300_000)
        if not released and passed >= 0.12:
            _drive(camera, key, False)
            released = True
        fullest = max(fullest, camera.word(HEAP_END))
        assert all(cpu.reg_read(registers.PC) != ALLOCATE_OR_LOOP for cpu in camera.board.cpus), \
            f"stock got no memory for its screen and hangs: {HEAP_LIMIT - fullest} bytes left in its heap"
    assert camera.frame_sequence() > frame, 'the screen was not drawn'
    left = HEAP_LIMIT - fullest
    assert left >= ROOM, f'{left} bytes left in stock\'s heap, {ROOM} wanted'
    return left


def _draws_a_large_screen(camera, key):
    """`opens_a_large_screen`, then a key that leaves the screen."""
    left = opens_a_large_screen(camera, key)
    frame = camera.frame_sequence()
    _tap(camera, 'DISP_B', after=1.5)
    assert camera.frame_sequence() > frame, 'the picture no longer changes after a key'
    return left


def _close_all(camera):
    for _ in range(10):
        if not nav.page_open(camera) and not camera.menu_open():
            return
        _tap(camera, 'DISP_B')
    raise TimeoutError(f'the menus did not close: {camera.state()}')


def _choose(camera, tab, row, wanted, pages=()):
    """Apply the first choice of `row` whose label holds `wanted`. `pages` lead from the tab to the row."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, tab))
    for page in pages:
        nav.enter_group(camera, page)
    picker = nav.open_picker(camera, row)
    for index in range(picker.choices):
        nav.move_choice(camera, index)
        if wanted in (nav.choice_label(camera) or '').upper():
            nav.apply_choice(camera, index)
            break
    else:
        raise AssertionError(f'{row}: no choice {wanted}')
    _close_all(camera)
    _run(camera, 2)


def _halation_on(camera):
    camera.set_mode_dial('P')
    _choose(camera, 'IMAGE QUALITY SETTING', 'STRENGTH', 'WEAK', ('FILM EFFECTS', 'HALATION'))
    assert nav.mod_int(camera, 'halation_strength') and camera.word(camera.mod_address('xpp_effect_arena')), \
        'HALATION is on without its working memory'


@walkthrough("The focus stick opens stock's focus-area selection with 425 points, with HALATION on, on the X-S10",
             role='test')
def focus_area(camera, guide):
    _halation_on(camera)
    _choose(camera, 'AF/MF SETTING', 'NUMBER OF FOCUS POINTS', '425')
    left = _draws_a_large_screen(camera, '8DIR_U')
    with guide.step(f"The focus stick with 425 points: drawn, {left:,} bytes left in stock's heap"):
        pass
