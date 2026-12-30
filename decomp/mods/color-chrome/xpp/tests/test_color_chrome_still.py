"""COLOR CHROME on the X-T20 graph board, one boot (fixture `camera`, conftest.py), in order:

1. OFF / OFF (CLARITY OFF): a still is byte-identical to a stock card's still of the same scene
   and shot; the chain records no pass, no window and no plane access, and no tables are held.
2. The two rows sit after GRAIN EFFECT on the I.Q. page; choosing COLOR CHROME EFFECT STRONG sets
   the live value, keeps it in FUJIMOD/SETTINGS.JSN section "color-chrome", and takes the tables
   only while a still is being processed, in the chain's scoped workspace.
3. EFFECT STRONG: the pass runs once on the L 3:2 plane, the JPEG changes and keeps its
   dimensions, saturated color bars change, the neutral gray ramp stays, and the workspace is released.
   Measured mean luma drops at the eight bar windows: green 5, magenta 14, red 19, blue 23 codes;
   cyan, yellow, white and black 0.
4. FX BLUE STRONG alone (EFFECT OFF): the pass runs, and the changed bar areas are the ones the
   law's FX Blue tables name (not COLOR CHROME's): cyan 34, magenta 31, blue 23 codes; red, green,
   yellow, white and black 0.
5. Both OFF again: no Color Chrome workspace is taken and the still is the OFF control.
6. CLARITY +3 alone: the chain's cost without the color pass.
7. EFFECT STRONG + CLARITY +3: both passes ran, in one begin, two fused walks; costs recorded.
8. The settings survive a fresh boot.

Records the JPEGs, the measurements and the cost table in the test folder.
"""
import io
import json
import struct

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, leave_menu, step, tap
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR, go_to
from decomp.mods.color_chrome.xpp.tests.chrome_board import boot_camera, mod_word

pytestmark = [pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1'),
              # Every test drives the emulated camera to a JPEG: longer than 60 s on a CI runner.
              pytest.mark.timeout(900)]

IMAGE_TAB = 0
IMAGE_LIST = 0xea38e4           # recmenu_image_table, the I.Q. page
GRAIN_ROW, EFFECT_ROW, BLUE_ROW, DRANGE_ROW, WB_ROW = 4, 5, 6, 7, 8
GRAIN_KEY, WB_KEY = 0xc9, 0x1f
SHARPNESS_ROW, CLARITY_ROW, NR_ROW = 12, 13, 14
SHARPNESS_KEY, NR_KEY = 28, 32
SETUP_OPTIONS = 'xpp_menu_setup_options'
CLARITY_ENTRY, EFFECT_ENTRY, BLUE_ENTRY = 0, 1, 2   # entries sort by name
DOCUMENT = 'FUJIMOD/SETTINGS.JSN'
DIMENSIONS = (6000, 4000)
OFF, WEAK, STRONG = 0, 1, 2
BARS = ('white', 'yellow', 'cyan', 'green', 'magenta', 'red', 'blue', 'black')


def card_document(camera):
    from fujimod._native.emulator import NativeError
    try:
        return bytes(camera.board.native.card_read('sd', DOCUMENT))
    except (NativeError, OSError):
        return None


def jpeg_segments(data):
    """[(marker, offset, length)]; the SOS segment runs to the EOI marker."""
    out, at = [], 2
    while at + 4 <= len(data):
        assert data[at] == 0xff, hex(at)
        marker = data[at + 1]
        if marker == 0xda:
            end = data.rfind(b'\xff\xd9')
            out.append((marker, at, end + 2 - at))
            break
        length = int.from_bytes(data[at + 2:at + 4], 'big')
        out.append((marker, at, 2 + length))
        at += 2 + length
    return out


def scan(data):
    """The compressed scan (the SOS segment), where a plane change shows."""
    marker, at, length = [s for s in jpeg_segments(data) if s[0] == 0xda][0]
    return data[at:at + length]


def assert_same_still(a, b):
    """The same scene and shot: every segment and the compressed scan are byte-identical except
    APP1's ASCII capture-time fields, which carry the two boots' virtual clocks."""
    import re
    segments_a, segments_b = jpeg_segments(a), jpeg_segments(b)
    assert [m for m, _, _ in segments_a] == [m for m, _, _ in segments_b]
    stamp = re.compile(rb'\d{4}:\d{2}:\d{2} \d{2}:\d{2}:\d{2}')
    for (marker, at_a, length), (_, at_b, _) in zip(segments_a, segments_b):
        part_a, part_b = a[at_a:at_a + length], b[at_b:at_b + length]
        if marker != 0xe1:
            assert part_a == part_b, f'JPEG marker {marker:#x} differs'
            continue
        assert len(stamp.findall(part_a)) == len(stamp.findall(part_b)) > 0
        spans = [m.span() for m in stamp.finditer(part_a)]
        for index, (x, y) in enumerate(zip(part_a, part_b)):
            if x != y:
                assert any(abs(index - start) <= 40 or abs(index - end) <= 40 for start, end in spans), \
                    f'APP1 byte {index} differs outside the capture-time fields'


def app1_differences(a, b):
    """The APP1 byte offsets that differ between two stills (capture time, the camera's per-shot
    counter); every other segment must match byte for byte."""
    segments_a, segments_b = jpeg_segments(a), jpeg_segments(b)
    assert [m for m, _, _ in segments_a] == [m for m, _, _ in segments_b]
    offsets = []
    for (marker, at_a, length), (_, at_b, length_b) in zip(segments_a, segments_b):
        assert length == length_b
        part_a, part_b = a[at_a:at_a + length], b[at_b:at_b + length]
        if marker == 0xe1:
            offsets += [index for index, (x, y) in enumerate(zip(part_a, part_b)) if x != y]
        else:
            assert part_a == part_b, f'JPEG marker {marker:#x} differs'
    return offsets


def cost(the_camera):
    """One still, measuring guest instructions at 1M granularity (Camera.shoot polls at 10M)."""
    gpio = lambda line, high: the_camera.board.native.xpp_gpio_input('gpio', *line, high)
    the_camera.focus_manual()
    the_camera.run(50_000_000)
    assert mod_word(the_camera, 'color_chrome_tables') == 0
    assert mod_word(the_camera, 'color_chrome_ready') == 0
    released_before = mod_word(the_camera, 'color_chrome_tables_freed')
    before = the_camera.photos() or []
    start = the_camera.board.instructions
    gpio((0, 0), False)
    the_camera.run(20_000_000)
    gpio((0, 1), False)
    new = []
    for _ in range(600):
        the_camera.run(1_000_000)
        new = [p for p in (the_camera.photos() or []) if p not in before]
        if new:
            break
    gpio((0, 1), True)
    gpio((0, 0), True)
    assert new, 'no photo on the SD card'
    the_camera.run(200_000_000)
    assert mod_word(the_camera, 'color_chrome_tables') == 0
    assert mod_word(the_camera, 'color_chrome_ready') == 0
    assert mod_word(the_camera, 'color_chrome_applying') == 0
    assert mod_word(the_camera, 'color_chrome_tables_freed') == released_before + bool(
        mod_word(the_camera, 'xpp_still_ran') & 1)
    the_camera.last_photo = new[-1]
    return bytes(the_camera.board.native.card_read('sd', new[-1])), the_camera.board.instructions - start


# ---- menu ------------------------------------------------------------------

def setup_option_table(camera, entry):
    return camera.symbols[SETUP_OPTIONS] + 28 * entry


def open_image_list(camera):
    """MENU/OK, the I.Q. tab, the page's rows; the node is RECMENU_IMAGE_TBL."""
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, IMAGE_TAB)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == IMAGE_LIST


def move_to_value(camera, target, count):
    """Tap to `target` in an open option popup, the short way round (the popup wraps); the
    cursor is followed, not counted, so a lost press is retried."""
    for _ in range(count):
        if cursor(camera) == target:
            return
        forward = (target - cursor(camera)) % count
        tap(camera, 'DOWN' if forward <= count // 2 else 'UP')
    assert cursor(camera) == target, cursor(camera)


def choose(camera, row, entry, target):
    """Open the row's option popup, move to value `target`, keep it with MENU/OK and close the
    menu (lib/settings writes the document once the menu is closed). The cursor opens on the
    current value; every move applies at once."""
    open_image_list(camera)
    go_to(camera, IMAGE_LIST, row)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == setup_option_table(camera, entry)
    move_to_value(camera, target, camera.word(NODE + 0x10))
    tap(camera, 'EXE_M')
    leave_menu(camera)
    camera.run(100_000_000)


def wait_for_document(camera, want):
    """Poll until the card document holds `want` (lib/settings writes once the menu is closed)."""
    for _ in range(80):
        camera.run(10_000_000)
        text = card_document(camera)
        if text:
            saved = json.loads(text)
            if saved.get('color-chrome') == want.get('color-chrome') and saved.get('clarity') == want.get('clarity'):
                return text
    return card_document(camera)


# ---- the scene: eight color bars in the top band, a gray ramp below -------------------------------

def windows(size):
    """(x0, x1, y0, y1) around each bar's centre and around three gray-ramp points (the board's
    declared virtual scene, native/tests/test_xt20_graph_capture.py: bar i centred at
    width * (2i+1) / 16, y = height / 10; gray ramp at 7 * height / 10)."""
    width, height = size
    bars = [(width * (2 * i + 1) // 16 - 20, width * (2 * i + 1) // 16 + 20,
             height // 10 - 8, height // 10 + 8) for i in range(8)]
    grays = [(x - 20, x + 20, 7 * height // 10 - 8, 7 * height // 10 + 8)
             for x in (width // 4, width // 2, 3 * width // 4)]
    return bars, grays


def measure(reference, changed, tag, folder):
    """Per-window Y and chroma deltas between two stills of the same scene, plus each window's
    reference luma and chroma and the HSV saturation change (recorded, not asserted)."""
    from PIL import Image
    a, b = Image.open(io.BytesIO(reference)), Image.open(io.BytesIO(changed))
    assert a.size == b.size == DIMENSIONS
    ya, cba, cra = a.convert('YCbCr').split()
    yb, cbb, crb = b.convert('YCbCr').split()
    rgb_a, rgb_b = a.convert('RGB'), b.convert('RGB')
    ha, sa, va = rgb_a.convert('HSV').split()
    hb, sb, vb = rgb_b.convert('HSV').split()
    bars, grays = windows(a.size)

    def window(picture):
        x0, x1, y0, y1 = picture
        return [(x, y) for y in range(y0, y1, 2) for x in range(x0, x1, 2)]

    def stats(region):
        points = window(region)
        dy = [abs(yb.getpixel(p) - ya.getpixel(p)) for p in points]
        dcb = [abs(cbb.getpixel(p) - cba.getpixel(p)) for p in points]
        dcr = [abs(crb.getpixel(p) - cra.getpixel(p)) for p in points]
        sat = [sb.getpixel(p) - sa.getpixel(p) for p in points]
        return dict(dy_mean=sum(dy) / len(dy), dy_max=max(dy), dcb=sum(dcb) / len(dcb), dcr=sum(dcr) / len(dcr),
                    sat_mean=sum(sat) / len(sat), y=sum(ya.getpixel(p) for p in points) / len(points),
                    cb=sum(cba.getpixel(p) for p in points) / len(points),
                    cr=sum(cra.getpixel(p) for p in points) / len(points))

    out = dict(bars={name: stats(region) for name, region in zip(BARS, bars)},
               grays=[stats(region) for region in grays], size=list(a.size), tag=tag)
    (folder / f'measure-{tag}.json').write_text(json.dumps(out, indent=1))
    return out


def test_color_chrome_off_still_matches_the_stock_card(camera, tmp_path_factory):
    """The control: with both levels OFF the chain leaves the plane and the JPEG alone, and no
    no Color Chrome workspace is held."""
    from tools.sd_boot import xpp_mods
    camera.run(300_000_000)                     # the settings load and the idle gate
    assert (mod_word(camera, 'color_chrome_effect'), mod_word(camera, 'color_chrome_blue')) == (OFF, OFF)
    assert mod_word(camera, 'color_chrome_tables') == 0
    data, instructions = cost(camera)
    (camera.root / 'off.jpg').write_bytes(data)
    assert mod_word(camera, 'xpp_still_mains') == 1
    assert mod_word(camera, 'xpp_still_ran') == 0
    assert mod_word(camera, 'xpp_still_walks') == 0
    assert mod_word(camera, 'xpp_still_refused') == 0
    assert mod_word(camera, 'color_chrome_mains') == 0      # an inactive pass is never entered
    assert mod_word(camera, 'color_chrome_shots') == 0
    assert mod_word(camera, 'clarity_shots') == 0
    assert mod_word(camera, 'xpp_still_trace_count') == 0
    assert data[:2] == b'\xff\xd8'
    from PIL import Image
    with Image.open(io.BytesIO(data)) as image:
        assert image.size == DIMENSIONS
        assert image.format == 'JPEG'
    stock = boot_camera(tmp_path_factory, 'xt20-color-chrome-stock',
                        ffboot=xpp_mods.base_image('xt20-211')[0].data)
    try:
        stock_jpeg = stock.shoot()
        (camera.root / 'stock.jpg').write_bytes(stock_jpeg)
    finally:
        stock.board.close()
    assert_same_still(data, stock_jpeg)
    (camera.root / 'cost.json').write_text(json.dumps(dict(off=instructions), indent=1))


def test_the_rows_follow_grain_effect_and_keep_the_setting(camera):
    """The I.Q. page's rows 5 and 6 are the two color-chrome entries, directly after GRAIN EFFECT
    (row 4, key 0xc9) and before DYNAMIC RANGE (row 7) and WHITE BALANCE (row 8); COLOR CHROME
    EFFECT STRONG applies live and is written to SETTINGS.JSN after the menu closes, while
    no table workspace is held outside a still."""
    rows = camera.symbols['xpp_menu_entries_image_rows']
    key = lambda row: struct.unpack('<i', bytes(camera.board.read_physical(rows + 8 * row, 4)))[0]
    child = lambda row: struct.unpack('<I', bytes(camera.board.read_physical(rows + 8 * row + 4, 4)))[0]
    assert (key(GRAIN_ROW), key(DRANGE_ROW), key(WB_ROW)) == (GRAIN_KEY, 0x19, WB_KEY)
    assert child(EFFECT_ROW) == setup_option_table(camera, EFFECT_ENTRY)
    assert child(BLUE_ROW) == setup_option_table(camera, BLUE_ENTRY)
    assert (key(SHARPNESS_ROW), key(NR_ROW)) == (SHARPNESS_KEY, NR_KEY)
    assert child(CLARITY_ROW) == camera.symbols[SETUP_OPTIONS]
    # The three mod rows carry the entries' item keys, in name order: clarity (0x7f10), COLOR
    # CHROME (0x7f11), CHROME FX BLUE (0x7f12); CUSTOM SET SAVE stays last, then the end row.
    assert (key(EFFECT_ROW), key(BLUE_ROW), key(CLARITY_ROW)) == (0x7f11, 0x7f12, 0x7f10)
    assert (key(19), key(20), key(21)) == (96, 97, 0x7ffffffe)
    assert mod_word(camera, 'xpp_menu_status') == 0

    open_image_list(camera)
    assert camera.word(NODE + 0x10) == 21             # 18 stock rows + clarity + the two color rows
    go_to(camera, IMAGE_LIST, EFFECT_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == setup_option_table(camera, EFFECT_ENTRY)
    assert cursor(camera) == OFF                      # the popup opens on the value
    assert camera.word(NODE + 0x10) == 3              # OFF, WEAK, STRONG
    move_to_value(camera, STRONG, 3)
    assert cursor(camera) == STRONG
    assert mod_word(camera, 'color_chrome_effect') == STRONG
    assert mod_word(camera, 'color_chrome_blue') == OFF
    assert card_document(camera) is None, 'a section was written while the menu stayed open'
    tap(camera, 'EXE_M')
    leave_menu(camera)
    saved = wait_for_document(camera, {'color-chrome': {'effect': 'strong'}})
    assert json.loads(saved) == {'color-chrome': {'effect': 'strong'}}, saved
    (camera.root / 'settings.json').write_bytes(saved)
    assert mod_word(camera, 'color_chrome_effect') == STRONG
    assert mod_word(camera, 'color_chrome_blue') == OFF
    tables = mod_word(camera, 'color_chrome_tables')
    assert tables == 0
    assert mod_word(camera, 'color_chrome_ready') == 0
    assert mod_word(camera, 'color_chrome_table_failed') == 0
    assert mod_word(camera, 'color_chrome_tables_freed') == 0
    (camera.root / 'tables.json').write_text(json.dumps(
        dict(bound_base=hex(tables),
             failed=mod_word(camera, 'color_chrome_table_failed'), freed=0), indent=1))


def test_effect_strong_runs_one_pass_and_changes_saturated_colors(camera):
    """COLOR CHROME EFFECT STRONG: one pass, one fused walk, the plane in its own byte order; the
    color bars change, the neutral gray ramp does not, and no tables stay between shots."""
    before_shots = mod_word(camera, 'color_chrome_shots')
    before_mains = mod_word(camera, 'color_chrome_mains')
    off = (camera.root / 'off.jpg').read_bytes()
    data, instructions = cost(camera)
    (camera.root / 'effect.jpg').write_bytes(data)
    assert scan(data) != scan(off), 'COLOR CHROME EFFECT STRONG left the JPEG unchanged'
    from PIL import Image
    with Image.open(io.BytesIO(data)) as image:
        assert image.size == DIMENSIONS
    assert mod_word(camera, 'color_chrome_shots') == before_shots + 1
    assert mod_word(camera, 'color_chrome_mains') == before_mains + 1
    assert mod_word(camera, 'color_chrome_last_status') == 0
    assert mod_word(camera, 'color_chrome_last_levels') == STRONG
    assert mod_word(camera, 'color_chrome_last_written') > 0
    assert mod_word(camera, 'xpp_still_ran') & 0x1
    assert mod_word(camera, 'xpp_still_walks') == 1
    assert mod_word(camera, 'xpp_still_permuted') == 0
    assert mod_word(camera, 'xpp_still_aborted') == 0
    assert mod_word(camera, 'xpp_still_trace_count') >= 1
    assert mod_word(camera, 'color_chrome_tables') == 0
    assert mod_word(camera, 'color_chrome_tables_freed') == 1
    measured = measure(off, data, 'effect', camera.root)
    bars, grays = measured['bars'], measured['grays']
    # COLOR CHROME EFFECT's hue rows, measured over the eight bar windows: green, magenta, red and
    # blue change; cyan, yellow, white and black do not (the decoded X100VI profile's rows).
    assert bars['green']['dy_mean'] >= 2, bars['green']
    assert bars['magenta']['dy_mean'] >= 8, bars['magenta']
    assert bars['red']['dy_mean'] >= 10, bars['red']
    assert bars['blue']['dy_mean'] >= 10, bars['blue']
    for name in ('cyan', 'yellow', 'white', 'black'):
        assert bars[name]['dy_mean'] <= 1, (name, bars[name])
    # The decoded color of the darkened areas changes too (the dropped luma clips the RGB
    # reconstruction); the neutral gray ramp's decoded chroma stays exactly neutral.
    assert max(max(b['dcb'], b['dcr']) for b in bars.values()) >= 5
    for gray in grays:
        assert gray['dy_mean'] <= 1 and gray['dy_max'] <= 2, gray
        assert gray['dcb'] <= 1 and gray['dcr'] <= 1, gray
    costs = json.loads((camera.root / 'cost.json').read_text())
    costs.update(effect=instructions, effect_minus_off=instructions - costs['off'])
    (camera.root / 'cost.json').write_text(json.dumps(costs, indent=1))


def test_fx_blue_strong_alone_changes_the_fx_blue_areas(camera):
    """With EFFECT OFF, FX BLUE STRONG runs the same pass and changes a different set of areas:
    FX Blue's hue rows (the law's tables), not COLOR CHROME's. Both menu changes leave the
    tables unbound; the next still builds its own tables from FX BLUE STRONG."""
    off = (camera.root / 'off.jpg').read_bytes()
    choose(camera, EFFECT_ROW, EFFECT_ENTRY, OFF)
    assert mod_word(camera, 'color_chrome_effect') == OFF
    assert mod_word(camera, 'color_chrome_tables') == 0
    assert mod_word(camera, 'color_chrome_tables_freed') == 1
    choose(camera, BLUE_ROW, BLUE_ENTRY, STRONG)
    assert mod_word(camera, 'color_chrome_blue') == STRONG
    assert mod_word(camera, 'color_chrome_tables') == 0
    assert mod_word(camera, 'color_chrome_tables_freed') == 1
    data, instructions = cost(camera)
    (camera.root / 'fx-blue.jpg').write_bytes(data)
    assert scan(data) != scan(off)
    assert mod_word(camera, 'color_chrome_last_levels') == STRONG << 4
    assert mod_word(camera, 'color_chrome_last_status') == 0
    assert mod_word(camera, 'xpp_still_ran') & 0x1
    assert mod_word(camera, 'xpp_still_walks') == 1
    measured = measure(off, data, 'fx-blue', camera.root)
    bars, grays = measured['bars'], measured['grays']
    effect = json.loads((camera.root / 'measure-effect.json').read_text())['bars']
    # Measure: the mean luma drop in the window at each bar's centre. The blue-dominant areas
    # (the cyan bar, B = G > R, and the blue bar, B > R, G) change most; the red, green and yellow
    # bars (not blue-dominant) do not. Magenta (R = B) also changes: its hue row is in the decoded
    # FX Blue family's window.
    assert bars['cyan']['dy_mean'] >= 20, bars['cyan']
    assert bars['blue']['dy_mean'] >= 10, bars['blue']
    for name in ('red', 'green', 'yellow', 'white', 'black'):
        assert bars[name]['dy_mean'] <= 1, (name, bars[name])
    # The two levels act on different areas: COLOR CHROME's strongest bar is the red one, which
    # FX BLUE alone leaves alone, and FX BLUE's cyan bar is one COLOR CHROME alone leaves alone.
    assert bars['red']['dy_mean'] <= 1 < effect['red']['dy_mean']
    assert bars['cyan']['dy_mean'] >= 20 > effect['cyan']['dy_mean']
    for gray in grays:
        assert gray['dy_mean'] <= 1 and gray['dy_max'] <= 2, gray
    costs = json.loads((camera.root / 'cost.json').read_text())
    costs.update(fx_blue=instructions)
    (camera.root / 'cost.json').write_text(json.dumps(costs, indent=1))


def test_no_workspace_is_held_and_the_still_is_the_control(camera):
    """Both levels OFF again: the apply holds no table workspace, and the still is the
    OFF control (byte-identical apart from APP1's capture time)."""
    off = (camera.root / 'off.jpg').read_bytes()
    before_shots = mod_word(camera, 'color_chrome_shots')
    choose(camera, BLUE_ROW, BLUE_ENTRY, OFF)
    assert mod_word(camera, 'color_chrome_blue') == OFF
    assert mod_word(camera, 'color_chrome_tables') == 0
    assert mod_word(camera, 'color_chrome_tables_freed') == 2
    assert mod_word(camera, 'color_chrome_table_failed') == 0
    data, _ = cost(camera)
    (camera.root / 'off-again.jpg').write_bytes(data)
    assert mod_word(camera, 'color_chrome_shots') == before_shots
    assert mod_word(camera, 'xpp_still_ran') == 0
    assert mod_word(camera, 'xpp_still_walks') == 0
    (camera.root / 'off-again-app1.json').write_text(json.dumps(dict(differ=app1_differences(data, off)), indent=1))
    assert scan(data) == scan(off)


def test_clarity_alone_is_the_chains_second_walk(camera):
    """CLARITY +3 with both color levels OFF: the chain's cost without the color pass (one
    gather walk and one rows walk)."""
    before_color = mod_word(camera, 'color_chrome_shots')
    before_clarity = mod_word(camera, 'clarity_shots')
    choose(camera, CLARITY_ROW, CLARITY_ENTRY, 8)
    assert (mod_word(camera, 'clarity_on'), mod_word(camera, 'clarity_strength')) == (1, 3)
    data, instructions = cost(camera)
    (camera.root / 'clarity.jpg').write_bytes(data)
    assert mod_word(camera, 'xpp_still_ran') == 0x4
    assert mod_word(camera, 'xpp_still_walks') == 2
    assert mod_word(camera, 'color_chrome_shots') == before_color
    assert mod_word(camera, 'clarity_shots') == before_clarity + 1
    assert mod_word(camera, 'color_chrome_tables') == 0
    costs = json.loads((camera.root / 'cost.json').read_text())
    costs.update(clarity=instructions, clarity_minus_off=instructions - costs['off'])
    (camera.root / 'cost.json').write_text(json.dumps(costs, indent=1))


def test_effect_strong_with_clarity_runs_both_passes(camera):
    """EFFECT STRONG + CLARITY +3: both passes ran in one begin request, the color pass in the
    first fused walk and CLARITY's gather/rows in the two; the costs add up."""
    before_color = mod_word(camera, 'color_chrome_shots')
    before_clarity = mod_word(camera, 'clarity_shots')
    off = (camera.root / 'off.jpg').read_bytes()
    choose(camera, EFFECT_ROW, EFFECT_ENTRY, STRONG)
    assert mod_word(camera, 'color_chrome_effect') == STRONG
    assert mod_word(camera, 'color_chrome_tables') == 0
    data, instructions = cost(camera)
    (camera.root / 'both.jpg').write_bytes(data)
    assert mod_word(camera, 'color_chrome_shots') == before_color + 1
    assert mod_word(camera, 'clarity_shots') == before_clarity + 1
    assert mod_word(camera, 'xpp_still_ran') == 0x5        # COLOR CHROME | CLARITY
    assert mod_word(camera, 'xpp_still_walks') == 2
    assert mod_word(camera, 'color_chrome_last_status') == 0
    assert mod_word(camera, 'clarity_last_status') == 0
    assert mod_word(camera, 'xpp_still_aborted') == 0
    effect = (camera.root / 'effect.jpg').read_bytes()
    clarity = (camera.root / 'clarity.jpg').read_bytes()
    assert scan(data) not in (scan(off), scan(effect), scan(clarity))
    measured = measure(off, data, 'both', camera.root)
    assert measured['size'] == list(DIMENSIONS)
    costs = json.loads((camera.root / 'cost.json').read_text())
    costs.update(both=instructions, both_minus_off=instructions - costs['off'],
                 color_pass=instructions - costs['clarity'], clarity_pass=instructions - costs['effect'])
    (camera.root / 'cost.json').write_text(json.dumps(costs, indent=1))
    saved = card_document(camera)
    assert json.loads(saved) == {'clarity': {'state': 'on', 'strength': 3}, 'color-chrome': {'effect': 'strong'}}, saved


def test_the_settings_survive_a_fresh_boot(camera, tmp_path_factory):
    saved = card_document(camera)
    assert saved
    fresh = boot_camera(tmp_path_factory, 'xt20-color-chrome-fresh', card_files={DOCUMENT: saved})
    try:
        for _ in range(60):
            fresh.run(10_000_000)
            if mod_word(fresh, 'color_chrome_effect') == STRONG and mod_word(fresh, 'clarity_on') == 1:
                break
        assert (mod_word(fresh, 'color_chrome_effect'), mod_word(fresh, 'color_chrome_blue')) == (STRONG, OFF)
        assert (mod_word(fresh, 'clarity_on'), mod_word(fresh, 'clarity_strength')) == (1, 3)
        # Loading the preference holds no tables before a shot.
        fresh.run(200_000_000)
        assert mod_word(fresh, 'color_chrome_tables') == 0
        assert mod_word(fresh, 'color_chrome_ready') == 0
        assert mod_word(fresh, 'color_chrome_table_failed') == 0
        assert json.loads(saved) == {'clarity': {'state': 'on', 'strength': 3},
                                     'color-chrome': {'effect': 'strong'}}
    finally:
        fresh.board.close()
