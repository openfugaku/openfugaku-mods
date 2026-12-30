"""HUD LAYOUT: the battery, film icon and digital focal length on the shooting
display, in every DISP/BACK state, at 28/35/50mm, with different films, with
the framing guideline, electronic level and histogram, while recording a
movie, and back to STOCK.

Each check reads the native resource objects the stock renderer actually
drew (`ov48b_object_lists`) and the screenshot of the same state: every
moved item must be at its new box, show visible ink, and overlap no other
drawn item (plates and backgrounds aside)."""
import struct

from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from decomp.mods.lib.films.generate import indicator_admission
from decomp.mods.lib.films.info_plates import INFO_PLATES
from emulator.testbed.guest_calls import guest_call
from emulator.viewer.native_menu import TICKS_PER_SECOND
from tools.walkthroughs.fixtures import movie_recording_inputs, card_files
from tools.walkthroughs.waits import wait_until
from tools.walkthroughs.framing.outcomes import apply_menu_choice, select_choice
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import film_setting
from tools.walkthroughs.films.icons import expected_icons, film_slug
from tools.walkthroughs.films.observe import memory
from tools.walkthroughs.applicability import has_capability, needs_capability
from tools.walkthroughs.live_view_displays import eye_at_finder
from tools.walkthroughs.movies import avc_state, card_movie_paths, press_movie_button, saved_movie
from tools.walkthroughs.waits import wait_focalized_ui_started
from tools.walkthroughs import saved_settings, stock_settings
from tools.walkthroughs.target import stock_setting_opener, stock_setting_row

ITEM = 'hud_layout_item'
STOCK, PHONE = 0, 1
DIGITAL_FOCAL_LENGTH = ref(menu='ui_shooting_menu_node', key=0x6b)
# DISP. CUSTOM SETTING's rows by the setting each toggles.
GUIDE_ROWS = (('UI_SETP_LCD_CUSTOM_GUIDE', 'FRAMING GUIDELINE'), ('UI_SETP_LCD_CUSTOM_LEVEL', 'ELECTRONIC LEVEL'),
              ('UI_SETP_LCD_CUSTOM_HISTOGRAM', 'HISTOGRAM'))

FOCAL = {'35mm': 0xff000021, '50mm': 0xff000022}
BACKGROUND = (0, 0xff000000)
# PHONE: top-right corner and bottom-right corner (right icon column).
PHONE_BOXES = dict(battery=(685, 18, 715, 32), film=(682, 433, 718, 469), focal=(682, 395, 718, 431))
# STOCK: the bottom plate and the top left (lib/films beside stock's sprite).
STOCK_BATTERY, STOCK_FOCAL = (609, 444, 639, 458), (70, 7, 106, 43)
# Stock's battery sprites on the body (lib/stock-display's corner places); in
# the X100T's range only the 30x14 ones are batteries.
BATTERY = {'x100t-111': range(0xff00027f, 0xff00028b)}
_DEFAULT_BATTERY = range(0xff000075, 0xff00007b)
# Native DISP/BACK states of the LCD: standard, information off, INFO display.
STANDARD, INFO_OFF, INFO = 8, 2, 5
# The INFO display draws its own battery at the top right (status panel
# 01ade278 / 01ae11a8); HUD LAYOUT leaves that layout stock.
INFO_BATTERY = (640, 30, 670, 44)


def objects(camera):
    """(resource, kind, box) for every drawn native resource object."""
    found = []
    for bank in range(20):
        node = camera.word(camera.symbols['ov48b_object_lists'] + bank * 8)
        for _ in range(128):
            if not node:
                break
            raw = memory(camera, node, 0x3c)
            following, _, resource, _, _, kind = struct.unpack_from('<6I', raw)
            width, height = struct.unpack_from('<2H', raw, 0x2a)
            x, y = struct.unpack_from('<2h', raw, 0x30)
            found.append((resource, kind, (x, y, x + width, y + height)))
            node = following
        else:
            raise AssertionError('Unbounded shooting resource list')
    return found


def overlaps(a, b):
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


def inside(box, outer):
    return outer is not None and outer[0] <= box[0] and outer[1] <= box[1] and box[2] <= outer[2] and box[3] <= outer[3]


def info_film_value(camera):
    """The value box of the information screen's FILM plate, or None."""
    plate = INFO_PLATES.get(camera.catalog.firmware_id)
    if plate is None:
        return None
    x, y, width, height = plate['value']
    return (x, y, x + width, y + height)


def display_mode(camera):
    """ui_input_settings.disp_mode at the body's located offset, the X70
    struct's +0xf0 where the body's located layout does not place it."""
    try:
        offset = stock_settings.offset(camera, 'disp_mode')
    except ValueError:
        offset = 0xf0
    return camera.word(camera.symbols['ui_input_settings'] + offset)


def is_battery(camera, resource):
    return resource in BATTERY.get(camera.catalog.firmware_id, _DEFAULT_BATTERY)


def stock_film(camera):
    """The STOCK box of the film icon, where the body's lib/films indicator draws it."""
    x, y = indicator_admission(camera.catalog.firmware_id)['icon']
    return x, y, x + 36, y + 36


def ink(camera, guide, box):
    """The share of the box's pixels at least 48 levels from the box's median
    brightness: an icon's strokes and plate edges. The X100T film icons are a
    translucent gray plate, so no fixed brightness tells them from the scene;
    the emulator scene's sky and ground stay under 5%, the icons over 25%."""
    from statistics import median
    path = camera.output / guide.report['steps'][-1]['screenshot']
    with Image.open(path) as frame:
        levels = [sum(p) // 3 for p in frame.convert('RGB').crop(box).getdata()]
    middle = median(levels)
    return sum(1 for level in levels if abs(level - middle) >= 48) / len(levels)


def hud(camera, focal=None, film=None):
    """Boxes of the three items as drawn: {name: [box, ...]}. A battery is one
    of the body's battery sprites drawn at 30x14."""
    drawn = [(r, k, box) for r, k, box in objects(camera) if k != 1]
    return dict(
        battery=[box for r, _, box in drawn
                 if is_battery(camera, r) and (box[2] - box[0], box[3] - box[1]) == (30, 14)],
        focal=[box for r, _, box in drawn if r in FOCAL.values()],
        film=[box for r, _, box in drawn if film is not None and r == film],
    ), drawn


def assert_layout(camera, guide, state, *, boxes=PHONE_BOXES, focal=None, film=None, battery=True):
    """After a step: the items are at `boxes`, visible and clear of every other item."""
    found, drawn = hud(camera, focal, film)
    expected = dict(battery=[boxes['battery']] if battery else [],
                    focal=[boxes['focal']] if focal else [],
                    film=[boxes['film']] if film is not None else [])
    assert found == expected, (state, 'HUD items not where expected', found, expected,
                               [(hex(r), k, b) for r, k, b in drawn])
    if focal:
        assert [r for r, _, box in drawn if box == boxes['focal'] and r in FOCAL.values()] == [FOCAL[focal]], \
            (state, 'wrong focal length sprite', focal)
    moved = [box for boxes_ in found.values() for box in boxes_]
    for box in moved:
        others = [(hex(r), k, b) for r, k, b in drawn
                  if b != box and r not in BACKGROUND and overlaps(b, box)]
        assert not others, (state, 'HUD item overlaps another indicator', box, others)
        assert ink(camera, guide, box) >= 0.15, (state, 'HUD item has no visible ink', box)
    guide.report.setdefault('hud_layout_states', []).append(dict(
        state=state, display_mode=display_mode(camera), boxes=found,
        screenshot=guide.report['steps'][-1]['screenshot'],
        objects=[(hex(r), k, b) for r, k, b in drawn]))


def selected_icon(camera):
    """The resource lib/films publishes for the selected film."""
    from tools.walkthroughs.films.selection import selected_film
    value = selected_film(camera)
    film = next(f for f in catalog(camera).films if f.value == value)
    return expected_icons(camera, film_slug(film))[0], film


def each_display_state(camera, guide, label, *, focal=None):
    """DISP/BACK through every LCD state once, checking each."""
    icon, film = selected_icon(camera)
    seen = []
    for _ in range(6):
        mode = display_mode(camera)
        if mode in seen:
            break
        seen.append(mode)
        name = {STANDARD: 'standard', INFO_OFF: 'information off', INFO: 'INFO display'}.get(mode, mode)
        with guide.step(f'{label}: {name} display'):
            assert camera.session.sample(False)['ui']['mode'] == 3 and not camera.menu_is_open()
            if mode == INFO:
                # The display settles before stock draws the INFO status panel
                # (main-sync's emulator): wait for its battery.
                camera.wait_until(lambda: hud(camera, focal, icon)[0]['battery'],
                                  'INFO display battery drawn', seconds=10)
        if mode == STANDARD:
            assert_layout(camera, guide, f'{label} {name}', focal=focal, film=icon)
        elif mode == INFO_OFF:
            # Stock hides all three; nothing may appear at the new places.
            assert_layout(camera, guide, f'{label} {name}', battery=False)
        else:
            found, drawn = hud(camera, focal, icon)
            assert found['battery'] == [INFO_BATTERY], (label, name, found)
            # lib/films draws an added film's icon in the information
            # screen's FILM plate; HUD LAYOUT moves no film icon here.
            assert all(inside(box, info_film_value(camera)) for box in found['film']), (label, name, found)
            guide.report.setdefault('hud_layout_states', []).append(dict(
                state=f'{label} {name}', display_mode=mode, boxes=found,
                screenshot=guide.report['steps'][-1]['screenshot'],
                objects=[(hex(r), k, b) for r, k, b in drawn]))
        camera.press('back', navigation=True)
        camera.wait_until(lambda: display_mode(camera) != mode, 'DISP/BACK display state')
    assert sorted(seen) == sorted((STANDARD, INFO_OFF, INFO)), ('DISP/BACK states', seen)
    assert display_mode(camera) == seen[0]
    return film


def choose_focal_length(camera, guide, index, label):
    camera.return_to_shooting()
    with guide.step('Choose DIGITAL TELE-CONV.'):
        camera.select_menu_item(DIGITAL_FOCAL_LENGTH)
    camera.open_menu_item(DIGITAL_FOCAL_LENGTH)
    with guide.step(f'Choose {label}'):
        select_choice(camera, index)
    camera.press('menu')
    camera.return_to_shooting()


@walkthrough('Show the phone HUD in every DISP/BACK state', role='hero', feature='hud_layout',
             hero=ref(menu=ITEM))
def display_states(camera, guide):
    camera.return_to_shooting()
    assert camera.word('hud_layout_phone') == PHONE
    each_display_state(camera, guide, '28mm')


def choose_film(camera, guide, steps):
    """Move the native FILM SIMULATION picker `steps` rows down and commit."""
    camera.return_to_shooting()
    row = film_setting(camera)
    with guide.step(t'Choose {row.path()}'):
        camera.select_menu_item(row)
    camera.open_menu_item(row)
    before = camera.menu()['selected_item']['value']
    with guide.step('Choose another film'):
        for _ in range(steps):
            camera.press('down', navigation=True)
        assert camera.menu()['selected_item']['value'] != before
    camera.press('menu')
    camera.return_to_shooting()


def teleconverter(camera):
    """Whether the body offers DIGITAL TELE-CONV., which draws the focal length."""
    return has_capability(camera, 'digital_teleconverter')


def _focal_guide(index, label, steps):
    @needs_capability('digital_teleconverter')
    @walkthrough(f'Show the phone HUD at {label}')
    def focal(camera, guide):
        choose_focal_length(camera, guide, index, label)
        choose_film(camera, guide, steps)
        film = each_display_state(camera, guide, label, focal=label)
        guide.report['hud_layout_film'] = film.label
    focal.__name__ = 'focal_' + label
    focal.walkthrough_factory = True
    return focal


focal_35mm = _focal_guide(1, '35mm', 1)   # the film after PROVIA
focal_50mm = _focal_guide(2, '50mm', 6)   # six rows further


@walkthrough('Show the phone HUD with the framing guideline, level and histogram')
def guides(camera, guide):
    # DISP. CUSTOM SETTING: X70 SCREEN SET-UP; X100T SHOOTING MENU, then EVF/LCD.
    custom = stock_setting_opener('UI_SETP_LCD_CUSTOM', firmware=camera.catalog.firmware_id)
    with guide.step(t'Choose {custom.path()}'):
        camera.select_menu_item(custom)
    camera.open_menu_item(custom)
    # Off by default; MENU/OK toggles the selected row.
    for setting, label in GUIDE_ROWS:
        key = stock_setting_row(custom, setting, firmware=camera.catalog.firmware_id).key
        with guide.step(f'Check {label}'):
            camera.until('down', lambda menu: menu['selected_item']['value'] == key, 24)
            camera.press('menu', navigation=True)
    focal = '50mm' if teleconverter(camera) else None
    if focal:
        choose_focal_length(camera, guide, 2, focal)
    else:
        camera.return_to_shooting()
    with guide.step('Shooting display with guides and histogram'):
        assert camera.session.sample(False)['ui']['mode'] == 3 and display_mode(camera) == STANDARD
    histogram = [b for r, k, b in objects(camera) if r == 0xfd000001]
    assert histogram, 'No histogram drawn'
    icon, _ = selected_icon(camera)
    assert_layout(camera, guide, f'guides {focal}', focal=focal, film=icon)
    guide.report['hud_layout_histogram'] = histogram


@needs_capability('viewfinder')
@walkthrough("Keep stock's places in the viewfinder")
def viewfinder(camera, guide):
    """PHONE's places are places on the LCD: in the viewfinder stock draws its
    items again and none moves. A hybrid finder shows both its displays."""
    def moves():
        return [camera.word(camera.symbols['FM_StockDisplay_cornerMoves'] + 4 * item) for item in range(3)]

    def redraw():
        camera.advance_ticks(TICKS_PER_SECOND)  # stock switches the display
        before = moves()
        guest_call(camera.board, camera.symbols['playback_post_event_41e9'], 2)
        camera.advance_ticks(TICKS_PER_SECOND)
        return before

    camera.return_to_shooting()
    assert camera.word('hud_layout_phone') == PHONE
    eye_at_finder(camera, True)
    try:
        for finder in range(2 if has_capability(camera, 'control:viewfinder_selector') else 1):
            if finder:
                camera.set_input('viewfinder_selector', 'pressed')
                camera.advance_ticks(TICKS_PER_SECOND // 2)
                camera.set_input('viewfinder_selector', 'released')
            before = redraw()
            width, height = camera.osd_memory.canvas_size(0)
            assert guest_call(camera.board, camera.symbols['ov48b_display_width']) == width > 720, (width, height)
            drawn = [(r, box) for r, kind, box in objects(camera) if kind != 1]
            guide.report.setdefault('hud_layout_viewfinder', []).append(dict(
                canvas=(width, height), objects=[(hex(r), box) for r, box in drawn]))
            batteries = [box for r, box in drawn if is_battery(camera, r)]
            assert batteries and PHONE_BOXES['battery'] not in batteries, (finder, batteries, drawn)
            assert moves() == before, (finder, 'HUD LAYOUT moved an item in the viewfinder', before, moves())
    finally:
        eye_at_finder(camera, False)
    with guide.step('Back on the LCD: the battery in the top-right corner'):
        before = redraw()
        assert moves() != before and hud(camera)[0]['battery'] == [PHONE_BOXES['battery']]


# Encoded frames before the recording display is illustrated.
MOVIE_FRAMES = 30


def recording_light(png):
    """The stock red REC indicator, top center (as f-log's movie guide)."""
    from io import BytesIO
    with Image.open(BytesIO(png)) as frame:
        lamp = frame.convert('RGB').crop((292, 14, 315, 36)).getdata()
        return sum(1 for r, g, b in lamp if r > 140 and r > 2 * g and r > 2 * b) >= 100


@movie_recording_inputs
@walkthrough('Show the phone HUD while recording a movie')
def movie(camera, guide):
    camera.return_to_shooting()
    existing = card_movie_paths(camera)
    wait_focalized_ui_started(camera)
    start = avc_state(camera)['frames']
    with guide.step('Press the movie-record button'):
        with guide.action(), camera.movie_record_input():
            camera.start_movie_recording(lambda: avc_state(camera)['frames'] > start,
                                         'movie recording starts', 10)
            camera.wait_until(lambda: avc_state(camera)['frames'] - start >= MOVIE_FRAMES,
                              'native movie recording', seconds=30)
            camera._capture(allow_selection_change=True)
    # The red REC indicator blinks: sample the display until it is lit, as
    # f-log's recording guide does, then illustrate that frame.
    deadline = camera.board.virtual_ticks + 2 * TICKS_PER_SECOND
    while not recording_light(camera.capture().png()):
        assert camera.board.virtual_ticks < deadline, 'Native red REC indicator did not appear'
        tick = min(deadline, camera.board.virtual_ticks + 200_000)
        wait_until(camera, lambda: camera.board.virtual_ticks >= tick,
                   'next native REC blink sample', until_tick=tick, track_frames=False)
    with guide.step('Recording: the battery in the top-right corner'):
        assert camera.word('ui_input_settings') == 0x2c
        assert recording_light(camera.capture().png()), 'REC indicator went out before the illustration'
    assert_layout(camera, guide, 'movie recording')
    written = saved_movie(camera, existing, MOVIE_FRAMES)
    with guide.step('Press the movie-record button to stop'):
        press_movie_button(camera, guide, written, 'recorded movie saved to the SD card', 45,
                           capture=True, start=False)


def _section(camera):
    document = saved_settings.saved(camera)
    if not isinstance(document, dict):
        return 'unreadable'
    return document.get('hud-layout')


@walkthrough('Choose the STOCK HUD layout')
def stock(camera, guide):
    apply_menu_choice(camera, guide, ITEM, STOCK, 'STOCK')

    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step('STOCK: the shooting display draws, battery in the bottom row'):
            assert camera.word('hud_layout_phone') == STOCK and display_mode(camera) == STANDARD
            assert hud(camera)[0]['battery'] == [STOCK_BATTERY]
        focal = '35mm' if teleconverter(camera) else None
        if focal:
            choose_focal_length(camera, guide, 1, focal)
        with guide.step('STOCK: battery in the bottom row, film and focal length at the top left'):
            assert camera.word('hud_layout_phone') == STOCK and display_mode(camera) == STANDARD
        icon, _ = selected_icon(camera)
        found, _ = hud(camera, focal, icon)
        assert found == dict(battery=[STOCK_BATTERY], focal=[STOCK_FOCAL] if focal else [],
                             film=[stock_film(camera)]), found
    camera.verify_option(ITEM, STOCK, verify)
    camera.wait_until(lambda: _section(camera) == {'layout': 'Stock'}, 'HUD LAYOUT saved', seconds=10)


@walkthrough('Keep the STOCK HUD layout after turning the camera off and on', start_from=stock)
def power_cycle(camera, guide):
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: camera.word('hud_layout_phone') == STOCK, 'restore HUD LAYOUT', seconds=15)
    camera.return_to_shooting()
    with guide.step('STOCK after restarting'):
        assert display_mode(camera) == STANDARD
    found, _ = hud(camera)
    assert found['battery'] == [STOCK_BATTERY], found


def _lcd(board, selector):
    """The LCD's current scanout frame, or None before the first."""
    instance = int.from_bytes(board.read_memory(selector, 4, 0), 'little')
    return board.scanout(1 - instance if instance in (0, 1) else 0, png=False)


def _battery_boxes(frame):
    """The frame's pixels in the battery's STOCK and PHONE boxes."""
    return tuple(frame.rgb[y0:y1, x0:x1].astype('int16')
                 for x0, y0, x1, y1 in (STOCK_BATTERY, PHONE_BOXES['battery']))


# Stock shows its focus frame (a rectangle overlay, compositor register 0x108)
# one flip before the first OSD frame, as without mods.
FOCUS_FRAME_ALONE_LIMIT = TICKS_PER_SECOND // 10


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"hud-layout":{"layout":"Stock"}}'})
@walkthrough('Power on with STOCK saved: the first shooting display already shows it')
def boot_saved_layout(camera, guide):
    # Seen on a camera: the first shooting display after power
    # on moved the battery and film icon once FujiMod read SETTINGS.JSN. Every
    # LCD frame from the first that shows the battery icon must show it in the
    # saved box. Seen on a camera: stock's focus frame showed alone for
    # a second before the icons; it may lead them by one flip at most.
    selector = camera.osd_memory.layout.lcd_selector
    frames = []

    def sample(board):
        frame = _lcd(board, selector)
        if frame is None:
            return
        boxes, focus = _battery_boxes(frame), bool(frame.state.get('rectangles'))
        if not frames or focus != frames[-1][2] or any((a != b).any() for a, b in zip(boxes, frames[-1][1])):
            frames.append((board.virtual_ticks, boxes, focus))
    observers = []

    def watch(board):
        # Sample after every run from the first instruction on. The boot's own
        # calls end one step before REC, which is where the X70 shows its first
        # icons, and power_cycle runs the camera for 0.1 s more after REC.
        if not observers:
            observers.append(lambda: sample(board))
            board._run_observers.append(observers[0])
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle(on_progress=watch)
    board = camera.board
    board._run_observers.remove(observers[0])
    later = board.virtual_ticks + 2 * TICKS_PER_SECOND
    camera.wait_until(lambda: sample(board) or board.virtual_ticks >= later,
                      'two seconds of shooting display', until_tick=later)
    with guide.step('STOCK from the first shooting display frame after power on'):
        assert camera.word('hud_layout_phone') == STOCK and display_mode(camera) == STANDARD
        icon = _battery_boxes(_lcd(board, selector))[0].min(axis=2) >= 180
        assert icon.sum() >= 20, 'no battery icon in the STOCK box'

        def shows(box):
            # The icon's white pixels, and little else (a torn scanout).
            box = box.min(axis=2) >= 180
            return box[icon].mean() >= 0.9 and (box & ~icon).sum() <= icon.sum() / 4
        places = [(ticks, 'STOCK' if shows(stock) else 'PHONE' if shows(phone) else None, focus)
                  for ticks, (stock, phone), focus in frames]
        shown = [entry for entry in places if entry[1]]
        assert shown and all(place == 'STOCK' for _, place, _ in shown), shown
    with guide.step("Stock's focus frame shows with the icons, not before them"):
        alone = [ticks for ticks, place, focus in places if focus and not place and ticks < shown[0][0]]
        if alone:
            assert shown[0][0] - alone[0] <= FOCUS_FRAME_ALONE_LIMIT, (
                f'focus frame alone for {(shown[0][0] - alone[0]) * 1000 // TICKS_PER_SECOND} ms', places)


@walkthrough('Choose the PHONE HUD layout again', start_from=stock)
def phone(camera, guide):
    apply_menu_choice(camera, guide, ITEM, PHONE, 'PHONE')

    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step('PHONE: battery top right, film and focal length bottom right'):
            assert camera.word('hud_layout_phone') == PHONE and display_mode(camera) == STANDARD
        icon, _ = selected_icon(camera)
        focal = '35mm' if teleconverter(camera) else None
        assert_layout(camera, guide, f'phone again {focal}', focal=focal, film=icon)
    camera.verify_option(ITEM, PHONE, verify)
    camera.wait_until(lambda: _section(camera) in (None, {}), 'HUD LAYOUT default saved', seconds=10)
