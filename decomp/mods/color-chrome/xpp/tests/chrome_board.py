"""Boot helpers for the COLOR CHROME X-T20 tests: the composed color-chrome + clarity card (or a
stock image) on the strict graph board, at MF, in REC. Camera, keys and the menu helpers come from
the aspect-ratio and lib/menu X-T20 tests."""
import json
from pathlib import Path

from tools import firmware_registry as registry

MODS = Path(__file__).resolve().parents[3]
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, available  # noqa: E402
from tools import stock_facts

COLOR_CHROME = MODS / 'color-chrome'
CLARITY = MODS / 'clarity'


def available_reason():
    return available()


def boot_camera(tmp_path_factory, tag, *, card_files=None, ffboot=None):
    """Boot the composed color-chrome + clarity card (or `ffboot`, e.g. the stock image) to REC;
    returns the Camera. The composed card is in camera.root/card."""
    from fujimod.emulator.board import make_board
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp(tag)
    if ffboot is None:
        from decomp.tools import mod_ninja
        build = mod_ninja.build(mod_ninja.Request((str(COLOR_CHROME), str(CLARITY)), target=FIRMWARE, mode='image'))
        manifest = json.loads((build / 'manifest.json').read_text())
        xpp_mods.compose_card(FIRMWARE, build, root / 'card')
        image = (root / 'card/ffboot.bin').read_bytes()
        symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
        root.joinpath('built').symlink_to(build)
    else:
        image = ffboot
        symbols = {}
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    definition, assets, options = card_definition(
        resolve_boot(FIRMWARE), image, storage_profile='profile',
        camera_settings={'setup': 'done', 'language': 'en'}, card_files=card_files)
    board = make_board(definition, assets)
    board.set_execution_policy('exact')
    camera = Camera(board, facts, list(options['xpp_adc']['samples']))
    camera.root = root
    camera.symbols = {name: int(value, 16) for name, value in xpp_mods.load_target(FIRMWARE)['symbols'].items()}
    camera.symbols.update(symbols)
    camera.focus_manual()
    limit = 900_000_000
    while board.instructions < limit:
        camera.run(10_000_000)
        if board.read_memory(facts['ui_mode']['value'], 1, 0)[0] == facts['ui_modes']['value']['rec']:
            break
    else:
        raise AssertionError('the card did not reach REC')
    camera.run(50_000_000)
    return camera


def mod_word(camera, name):
    return camera.word(camera.symbols[name])
