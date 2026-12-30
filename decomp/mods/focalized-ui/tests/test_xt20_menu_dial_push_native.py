"""The X-T20 REC menu takes a command-dial press as OK.

Owner report (camera, cap22c): "pressing back wheel dial while in menu switches
to the old tab rail style and makes the menu blank". A command-dial press
reached stock's REC menu unmapped, and stock takes it as SET: it pushed the
focused row's child table beneath the page (graph board: the IMAGE SIZE value
list, table 0xe8fa2c, key 184). The page kept drawing, but its rows band was
empty: stock's menu had moved, and the page showed its rail over a blank list.

Both dial presses now map to Focal's activate event (xpp/input_profile.c):
the page opens the row itself, keeps stock's menu where it was and stays drawn
and navigable. Emulator evidence only.
"""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile

from PIL import Image
import pytest

from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image
from tools import firmware_registry as registry
from tools import stock_facts

MOD = registry.ROOT / 'decomp/mods/focalized-ui'
# The 5-mod development card the bug was reported on.
pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(75),
              pytest.mark.timeout(1200)]
WIDTH, HEIGHT = 720, 480
LCD_LAG = 320_000_000
# FM_XppFocalProbe word indices (xpp/root.c).
PROBE_KEY_EVENTS = 6
PROBE_LAST_KEY, PROBE_KEY_RESULTS, PROBE_LAST_CONSUMED = 7, 34, 35
PROBE_HIDDEN = 42
# FM_XppFocalMenuState word indices (xpp/menu_state.c).
STATE = 'tab row top rail rows page pages child_key child_kind raw_row raw_rows'.split()
# Hardware key index 31's line: the rear command dial's press (GPIO bank 0
# bit 13; the hardware log calls it the front dial's). It reaches the UI as key 0x2025.
REAR_DIAL_PUSH_GPIO = (0, 13)
STOCK_DIAL_PRESS_KEYS = {0x2025, 0x201f}
# The rows band, outside the rail: text pixels of a drawn list.
BAND = (90, 40, 700, 440)
# A drawn list has thousands of them; the blank page this test guards had none.
BRIGHT_MINIMUM = 1000


def band_bright_pixels(frame):
    _, width, height, rgba = frame
    assert (width, height) == (WIDTH, HEIGHT)
    left, top, right, bottom = BAND
    return sum(1 for y in range(top, bottom) for x in range(left, right)
               if max(rgba[4 * (y * width + x):4 * (y * width + x) + 3]) > 120)


def test_xt20_menu_dial_press_activates_without_leaving_the_page():
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card, load_target

    root = registry.ROOT
    parent = root / 'out/focal-backend/xt20-menu-dial-push'
    parent.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix='dial-push-', dir=parent))
    build = prebuilt_xt20_image()
    manifest = json.loads((Path(build) / 'manifest.json').read_text())
    symbols = {name: int(value, 0) for name, value in manifest['symbols'].items()}
    compose_card('xt20-211', build, output / 'sd-card')
    ffboot = (output / 'sd-card/ffboot.bin').read_bytes()
    definition, assets, options = card_definition(resolve_boot('xt20-211'), ffboot,
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'})
    target = load_target('xt20-211')
    menu_open_address = int(target['symbols']['menu_open'], 0)
    menu_node_address = int(target['symbols']['menu_node'], 0)
    probe_address = symbols['FM_XppFocal_probe']
    state_address = symbols['FM_XppFocal_menuState']
    firmware_entry = registry.load('xt20-211')
    report = dict(firmware_sha256=manifest['firmware_sha256'], steps=[])

    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        from emulator.viewer.camera_catalog import CameraCatalog
        from emulator.viewer.xpp.walkthrough import gpio_lines
        _, FOCUS = gpio_lines(CameraCatalog.load('xt20-211').data['inputs'])
        for bank, bit, high in FOCUS['mf']:
            board.native.xpp_gpio_input('gpio', bank, bit, high)

        helper_path = root / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
        spec = importlib.util.spec_from_file_location('dial_push_xt20_camera', helper_path)
        helper = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(helper)
        facts = json.loads(stock_facts.firmware_file(firmware_entry, 'facts.json').read_text())['facts']
        camera = helper.Camera(board, facts, options['xpp_adc']['samples'])

        def words(address, count):
            return struct.unpack(f'<{count}I', board.read_physical(address, 4 * count))

        def state(label):
            probe = words(probe_address, PROBE_HIDDEN + 1)
            page = words(state_address, len(STATE))
            now = dict(label=label, hidden=probe[PROBE_HIDDEN],
                       key_events=probe[PROBE_KEY_EVENTS], last_key=probe[PROBE_LAST_KEY],
                       last_consumed=probe[PROBE_LAST_CONSUMED],
                       stock_menu=board.read_physical(menu_open_address, 1)[0],
                       stock_node=words(menu_node_address, 1)[0],
                       stock_key=words(menu_node_address + 4, 1)[0] & 0xffff,
                       stock_row=words(menu_node_address + 8, 1)[0],
                       **dict(zip(STATE, page)))
            report['steps'].append(now)
            return now

        def until(predicate, label, limit=160):
            for _ in range(limit):
                now = state(label)
                if predicate(now):
                    return now
                camera.run(5_000_000)
                assert board.failure is None, board.failure
            raise AssertionError(f'{label}: {report["steps"][-1]}')

        def drawn(name):
            """Run to the LCD and fail on a blank rows band."""
            camera.run(LCD_LAG)
            now = state(name)
            bright = band_bright_pixels(camera.frame)
            assert bright > BRIGHT_MINIMUM, f'{name}: the rows band is blank ({bright}): {now}'
            Image.frombytes('RGBA', (WIDTH, HEIGHT), camera.frame[3]).save(
                output / f'{name}.png')
            now['bright'] = bright
            return now

        def assert_page(now, before, label):
            # Stock's menu is where Focal left it: the press never reached it.
            assert (now['stock_menu'], now['stock_node'], now['stock_key'], now['stock_row']) == \
                (1, before['stock_node'], before['stock_key'], before['stock_row']), (label, now)
            assert now['hidden'] == 0, (label, now)
            assert (now['tab'], now['rows']) == (before['tab'], before['rows']), (label, now)

        def front_dial_press(hold=15_000_000):
            bank, bit = REAR_DIAL_PUSH_GPIO
            board.native.xpp_gpio_input('gpio', bank, bit, False)
            camera.run(hold)
            board.native.xpp_gpio_input('gpio', bank, bit, True)
            camera.run(20_000_000)

        camera.run(350_000_000)
        camera.press('EXE_M', after=40_000_000)
        opened = until(lambda now: now['stock_menu'] == 1 and now['rows'] != 0, 'menu open')
        assert opened['hidden'] == 0 and opened['tab'] == 0 and opened['row'] == 0, opened
        before = drawn('01-open')

        # The front dial's press used to go to stock, which pushed the row's
        # child table beneath the page; the page then drew a blank row band.
        front_dial_press()
        pressed = until(lambda now: now['last_key'] == 0x2025, 'dial press key')
        assert pressed['last_consumed'] == 1, pressed
        activated = drawn('02-front-dial-press')
        assert_page(activated, before, 'front dial press')
        assert activated['key_events'] > before['key_events'], activated

        # The row's own choices are up and take the keys; BACK returns to the page.
        camera.press('DOWN', after=20_000_000)
        camera.press('DISP_B', after=20_000_000)
        back = drawn('03-back-to-page')
        assert_page(back, before, 'back')
        assert back['row'] == before['row'] and back['rail'] == 0, back

        # The page is still navigable: rows, then the rail.
        camera.press('DOWN', after=20_000_000)
        camera.press('DOWN', after=20_000_000)
        rows = until(lambda now: now['row'] == before['row'] + 2, 'row step')
        drawn('04-rows')
        camera.press('LEFT', after=20_000_000)
        rail = until(lambda now: now['rail'] == 1, 'rail focus')
        drawn('05-rail')

        # The rear dial's press does nothing in stock's menu; the X-T3's Focal
        # makes it OK, and so does this page.
        camera.press('CMD2_PUSH', after=20_000_000)
        rear = until(lambda now: now['last_key'] == 0x201f, 'rear dial press key')
        assert rear['last_consumed'] == 1, rear
        rear_drawn = drawn('06-rear-dial-press')
        assert rear_drawn['stock_menu'] == 1, rear_drawn
        assert (rear_drawn['stock_node'], rear_drawn['stock_key']) == \
            (before['stock_node'], before['stock_key']), rear_drawn
        assert rear_drawn['hidden'] == 0, rear_drawn

    (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
