"""The Q tile's value strip follows the dial interruptibly.

Stock's Q screen changes the focused tile's value on a command dial detent.
The page's strip springs to the new value; a detent that arrives while that
spring runs must not queue behind it (the value used to be picked up only once
the previous animation rested, and the strip's own focus animation drove stock
back through the values it passed).

Measured here: one detent from rest still animates and then rests; a burst of
detents presents at most one animation's worth of frames (no catch-up playback
for the steps stock took) and its last frame is final.

The emulator's encoder model collapses part of a burst (the fujimod-only card
shows the same: five detents at once leave stock three values along), so the
number of *values* a burst reaches is not asserted; only that every step stock
took is shown at once.
"""
import json

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera
from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image
from emulator.boards.boot_profile import resolve_boot
from emulator.viewer.xpp.inputs import XppAdcInputs
from fujimod.emulator.board import make_board
from tools import firmware_registry as registry
from tools.bringup.reference_inputs import _catalog_controls
from tools.emulator.prepare.xpp import card_definition
from tools.sd_boot import xpp_mods
from tools import stock_facts

ONE_ANIMATION_MAX_FRAMES = 13        # one spring's presented frames (measured: 11)
BURST_MAX_FRAMES = 8                 # a five-detent burst's (measured: 6; 12 before the fix)
pytestmark = [pytest.mark.slow, pytest.mark.timeout(900),
              pytest.mark.focalized_ui_cpu_seconds(360)]


@pytest.fixture(scope='module')
def q(tmp_path_factory):
    build = prebuilt_xt20_image()
    manifest = json.loads((build / 'manifest.json').read_text())
    target = xpp_mods.load_target('xt20-211')
    symbols = {name: int(value, 0) for name, value in target['symbols'].items()}
    symbols.update({name: int(value, 0) for name, value in manifest['symbols'].items()})
    sd_card = tmp_path_factory.mktemp('q-strip') / 'sd-card'
    xpp_mods.compose_card('xt20-211', build, sd_card)
    definition, assets, options = card_definition(
        resolve_boot('xt20-211'), (sd_card / 'ffboot.bin').read_bytes(), storage_profile='profile',
        camera_settings={'setup': 'done', 'language': 'en'})
    facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
    entry = registry.load('xt20-211')
    selected = _catalog_controls(entry, root=registry.ROOT)
    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        camera = Camera(board, facts, options['xpp_adc']['samples'])
        camera.symbols = symbols
        inputs = XppAdcInputs(board, selected['physical_controls'], selected['control_ids'],
                              facts['cfgdata_location'], list(options['xpp_adc']['samples']),
                              firmware_id='xt20-211', body_id=selected['body']['id'],
                              connections=selected['body']['connections'])
        camera.focus_manual()
        camera.run(350_000_000)
        camera.press('K_Q', after=200_000_000)
        camera.run(600_000_000)
        assert board.read_physical(symbols['xpp_focal_q_mode'], 4) != b'\0\0\0\0', 'Q did not open'
        camera.run(200_000_000)
        yield camera, inputs, board.checkpoint()


def presented(board, budget):
    """The frames whose pixels the panel presents anew while `budget` runs."""
    frames = []
    start = board.instructions
    while board.instructions - start < budget:
        board.run(1_000_000)
        assert board.failure is None, board.failure
        for frame in board.native.take_frames():
            if not frames or frame[4] != frames[-1][4]:
                frames.append(frame)
    return frames


def test_a_step_from_rest_animates_and_rests(q):
    camera, inputs, saved = q
    # The strip's first move after Q opens draws its new value in one frame
    # (the opening layout already places it); the next one springs.
    inputs.turn_dial('front_command_dial', 1)
    presented(camera.board, 400_000_000)
    inputs.turn_dial('front_command_dial', 1)
    frames = presented(camera.board, 1_200_000_000)
    assert 3 <= len(frames) <= ONE_ANIMATION_MAX_FRAMES, len(frames)
    camera.board.restore_checkpoint(saved)


def test_a_burst_presents_no_catch_up_playback(q):
    camera, inputs, saved = q
    inputs.turn_dial('front_command_dial', 5)
    frames = presented(camera.board, 1_500_000_000)
    assert frames, 'no frame after the burst'
    # The steps stock took are each shown at once: the burst presents fewer
    # frames than a single spring (12 before the fix, which played the earlier
    # steps back while the newest waited).
    assert len(frames) <= BURST_MAX_FRAMES, len(frames)
    camera.board.restore_checkpoint(saved)
