"""Open, inspect and apply the combined X-T20 film choices through native input."""
import json
import struct
import sys
from pathlib import Path

from PIL import Image
import pytest

from decomp.tools import mod_ninja
from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu
from tools import firmware_registry as registry
from tools.sd_boot import xpp_availability, xpp_mods

MODS = registry.ROOT / 'decomp/mods'
from decomp.mods.lib.menu.xpp.tests.xt20_camera import BANKS, FUNC_SET, Camera, FIRMWARE  # noqa: E402
from tools import stock_facts

# The combined X-T20 image quality and recipe build. Recipe QR Export needs
# the release card's extension loader and is not exercised by these tests.
SELECTION = (
    'fujimod', 'aspect-ratio', 'surround-view', 'desqueeze', 'jpeg-max',
    'noise-reduction', 'framing-guideline', 'film-sims', 'card-films',
    'color-chrome', 'halation', 'light-leaks', 'film-borders',
    'clarity', 'tone-curve', 'tone-steps', 'd-range-priority', 'highlight-meter',
    'raw-view', 'f-log', 'controls', 'menu-theme', 'focalized-ui', 'recipes',
    'snap-focus', 'recipe-exif', 'hide-films', 'disposable', 'date-stamp',
    'hud-layout', 'menu-order', 'usb-debug', 'sd-volume-name', 'date-folders',
    'raw-exposure', 'bug-report',
)
BUILD = mod_ninja.Request(
    tuple(str(xpp_availability.build_directory(name, FIRMWARE)) for name in SELECTION),
    target=FIRMWARE, mode='image', xpp_thumb=True, xpp_arm_size_policy=True,
)
pytestmark = [
    pytest.mark.ninja_build(BUILD), pytest.mark.slow, pytest.mark.timeout(290),
    pytest.mark.focalized_ui_cpu_seconds(180),
]

FILM = (
    (0, '/STANDARD'), (1, '/SOFT'), (14, 'CLASSIC CHROME'), (13, 'PRO Neg. Hi'),
    (12, 'PRO Neg. Std'), (16, ''), (18, '+Ye FILTER'), (17, '+R FILTER'),
    (19, '+G FILTER'), (32, 'ETERNA'), (33, 'CLASSIC Neg.'),
    (34, 'ETERNA BLEACH BYPASS'), (35, 'NOSTALGIC Neg.'), (36, 'REALA ACE'),
    (37, 'Neutral'), (38, 'WARM CHROME'), (40, 'CN Calibrated v3'),
)
TEXT_BYTES = 192  # struct Focal_Text
OPTION_FIELDS = 32
CHOICE_LABEL_OFFSET = (31 + 6 * OPTION_FIELDS) * 4 + 4 * TEXT_BYTES


def test_xt20_full_selection_film_choices(tmp_path: Path):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition

    build = mod_ninja.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    assert not [entry for entry in manifest['availability'] if not entry['available']]
    composed = tmp_path / 'sd-card'
    xpp_mods.compose_card(FIRMWARE, build, composed)
    card_files = {
        'FUJIMOD/SETTINGS.JSN': json.dumps({
            'controls': {'dial': {'version': 3}},
            'ui': {'grouped_shooting_menu': False},
            'films': {'hidden': [3, 5, 7, 8, 9, 10, 205]},
        }).encode(),
        'FUJIMOD/FILMS/205CNFRG.JSN': (MODS / 'card-films/tests/fixtures/205CNFRG.JSN').read_bytes(),
        'FUJIMOD/FILMS/212CNCV3.JSN': (MODS / 'card-films/tests/fixtures/212CNCV3.JSN').read_bytes(),
    }
    definition, assets, options = card_definition(
        resolve_boot(FIRMWARE), (composed / 'ffboot.bin').read_bytes(),
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
        card_files=card_files,
    )
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    target = xpp_mods.load_target(FIRMWARE)
    symbols = {name: int(value, 0) for name, value in
               (target['symbols'] | manifest['symbols']).items()}
    root = symbols['FM_XppFocal_probe']
    quality = symbols['Focalized_xt20QualityProbe']
    node = symbols['menu_node']
    live = symbols['Focalized_xt20LiveProbe']
    menu_open = symbols['menu_open']

    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        camera = Camera(board, facts, options['xpp_adc']['samples'])
        camera.focus_manual()
        menu = Menu(camera, symbols)

        def word(symbol):
            return camera.word(symbols[symbol])

        def check_runtime(label):
            state = root_state()
            assert state[4] == 0, (label, native_position(), state, quality_state())
            failures = word('FM_FocalHost_layoutFailures')
            assert failures == 0, (label, 'Focal layout failures', failures,
                                  native_position(), state, quality_state())

        def runtime_status():
            return struct.unpack('<4I', board.read_physical(symbols['FM_FocalHostStatus'], 16))

        def wait(predicate, label, limit=60):
            for _ in range(limit):
                if predicate():
                    check_runtime(label)
                    return
                check_runtime(label)
                camera.run(10_000_000)
            raise AssertionError((label, native_position(), root_state(), quality_state(),
                                  runtime_status()))

        def root_state():
            return struct.unpack('<6I', board.read_physical(root, 24))

        def quality_state():
            return struct.unpack('<31I', board.read_physical(quality, 124))

        def native_position():
            return struct.unpack('<H2xI', board.read_physical(node + 4, 8))

        requested_before_press = 0

        def press(key):
            # Each caller waits for the picker transition it sent the key for.
            nonlocal requested_before_press
            requested_before_press = runtime_status()[1]
            camera.press(key, hold=15_000_000, after=25_000_000)

        def shot(name, *, picker=True):
            check_runtime(name)
            def presented():
                if camera.frame is None or runtime_status()[2] <= requested_before_press:
                    return False
                if not picker:
                    return camera.pixel(400, 4) == (30, 30, 32)
                # The title is left of the wheel, whose chips can scroll past
                # the top edge of the 48-pixel title band.
                _, width, height, raw = camera.frame
                band = Image.frombytes('RGBA', (width, height), raw).crop((0, 0, 480, 48))
                ink = band.convert('L').point(lambda value: 255 if value >= 96 else 0).getbbox()
                return ink and 0 < ink[1] < ink[3] < band.height

            try:
                wait(presented, f'Focal frame presented for {name}', limit=48)
            finally:
                if camera.frame is not None:
                    camera.save(tmp_path / f'{name}.png')

        camera.run(350_000_000)
        def catalog_loaded():
            return word('film_card_shown') >= 2

        try:
            wait(catalog_loaded, 'both SD card films published', limit=300)
        except AssertionError:
            loader = struct.unpack('<12i', board.read_physical(symbols['FM_filmFiles'], 48))
            raise AssertionError((loader, word('film_card_count'), word('film_card_shown'))) from None
        assert word('film_card_shown') == 2
        wait(lambda: word('xpp_menu_stock_relayouts') > 0, 'HIDE FILMS applied')
        def open_film_from_menu():
            press('EXE_M')
            wait(lambda: root_state()[3] and menu.focus()[4], 'Focal menu opens')
            assert board.read_physical(menu_open, 1) == b'\x01'
            # Focal owns the I.Q. row focus over the stock table.
            menu.goto_tab(0)
            film_row = quality_state()[20]
            menu.select(film_row)
            assert menu.focus()[:4] == (0, 0, 0, film_row)
            stock_tab = menu.stock()[:2]
            press('EXE_M')
            wait(lambda: quality_state()[2] == 2, 'film picker opens')
            assert menu.stock()[:2] == stock_tab

        def closed():
            return not root_state()[3] and board.read_physical(menu_open, 1) == b'\0'

        # A published SD card film adds a writable caption declaration to both lists.
        open_film_from_menu()
        press('DISP_B')
        wait(lambda: not quality_state()[2], 'back from the I.Q. picker')
        press('DISP_B')
        wait(closed, 'back to live view')
        for bank in BANKS:
            board.write_physical(bank + FUNC_SET, bytes([9]) * 8)  # Stock Fn FILM SIMULATION.
        camera.press('FUNCTION', hold=28_000_000, after=100_000_000)
        wait(lambda: camera.word(live) == 3 and menu.stock()[0] == 11, 'Fn Film Simulation opens')
        press('DISP_B')
        wait(closed, 'back from the Fn picker')
        open_film_from_menu()

        keys = struct.unpack(f'<{len(FILM)}I', board.read_physical(
            quality + (31 + OPTION_FIELDS) * 4, len(FILM) * 4))
        assert quality_state()[6:8] == (len(FILM), len(FILM))
        assert keys == tuple(key for key, _ in FILM)
        assert quality_state()[8] == 0
        shot('stock-film-picker')
        press('UP')
        wait(lambda: quality_state()[8] == len(FILM) - 1, 'wrap to the last film')
        shot('wrap-last-film-picker')
        press('DOWN')
        wait(lambda: quality_state()[8] == 0, 'wrap back to the first film')
        shot('wrap-first-film-picker')

        def selected():
            raw = board.read_physical(quality + CHOICE_LABEL_OFFSET, TEXT_BYTES)
            return quality_state()[9], raw.split(b'\0', 1)[0].decode()

        labels = []
        for index, (key, _) in enumerate(FILM):
            wait(lambda: quality_state()[9] == key, f'choice {key}')
            label = selected()[1]
            if index == 1:
                shot('second-film-picker')
            labels.append(label)
            print(f'{key}: {label!r}', flush=True)
            if index + 1 < len(FILM):
                press('DOWN')

        # Apply the SD card film and verify the extra key is current and selected on reopen.
        shot('sd-card-film-picker')
        press('EXE_M')
        wait(lambda: quality_state()[2] == 0 and quality_state()[24] == FILM[-1][0],
             'SD card film applied')
        assert word('film_choice_key') == FILM[-1][0]
        press('EXE_M')
        wait(lambda: quality_state()[2] == 2 and selected() == (FILM[-1][0], labels[-1]),
             'applied SD card film selected')
        shot('reopen-last-film-picker')

        # Move to an added film and apply it through the same stock setter.
        for index in range(len(FILM) - 2, len(FILM) - 6, -1):
            press('UP')
            wait(lambda: quality_state()[8] == index, f'focus {FILM[index][0]}')
        assert selected() == (35, labels[12])
        shot('added-film-picker')
        press('EXE_M')
        wait(lambda: quality_state()[2] == 0 and quality_state()[24] == 35, 'added film applied')
        assert word('film_choice_key') == 35
        press('EXE_M')
        wait(lambda: quality_state()[2] == 2 and selected() == (35, labels[12]),
             'applied added film selected')
        press('UP')
        wait(lambda: selected()[0] != 35, 'preview another film')
        press('DISP_B')
        wait(lambda: quality_state()[2] == 0 and root_state()[3] == 1, 'BACK returns to Focal')
        assert word('film_choice_key') == 35
        shot('back-to-focal', picker=False)
        # Stock renders PROVIA, ASTIA and ACROS using private-use logo glyphs.
        for (key, caption), label in zip(FILM, labels, strict=True):
            if key in (0, 1, 16, 18, 17, 19):
                assert '\ue000' <= label[0] <= '\uf8ff' and label[1:] == caption, (key, label)
            else:
                assert label == caption, (key, label)
        check_runtime('film choices complete')
