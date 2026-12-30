"""A GL display opened at FM_BootScreenOn draws before the overlays load.

The probe (tests/early-probe) posts FM_GLDisplay_open to the UI task from
screen-on and draws a fill, a rectangle and bitmap-font text with no stock
assets. The test boots the image through SD boot v2 and records the
instruction count and virtual time at which each probe word first changes,
beside REC entry and FM_BootBackground (the overlays' phase).
"""
from pathlib import Path
import struct

import pytest

from decomp.mods.lib.tests import modtest

PROBE = Path(__file__).resolve().parent / 'early-probe'
REQUEST = ((str(PROBE), 'sd-boot-v2-runtime'), 'image')
OPTIONS = dict(build_mode='debug', in_place=False, require_all=True)
TICKS_PER_SECOND = 12_000_000
LCD_SELECTOR = 0xc6431c  # LCD instance = 1 - selector
FIELDS = ('screen_on', 'post_result', 'queued', 'open_called', 'open_result', 'created',
          'drawn', 'presented', 'after_present', 'state', 'gl_error', 'boot_background')
STEP = 500_000

pytestmark = modtest.declared(*REQUEST, **OPTIONS)


def boot_with_probe(self, budget, *, with_scene=True):
    """Boot in small steps, timestamping each probe word's first change."""
    address = self.symbols['gl_display_early_probe_result']
    self.probe_timeline = timeline = {}
    rec = None
    for state in self._boot_states_fine(budget):
        words = struct.unpack(f'<{len(FIELDS)}I', self.board.read_memory(address, 4 * len(FIELDS), 0))
        now = (self.board.instructions, self.board.virtual_ticks)
        for name, value in zip(FIELDS, words):
            if value and name not in timeline:
                timeline[name] = (*now, value)
                if name == 'presented':
                    self.probe_frame = lcd_frame(self.board)
        if rec is None and self._rec_entry_ready(state):
            rec = timeline['rec_entry'] = (*now, 1)
        if rec is not None and 'presented' in timeline and 'boot_background' in timeline:
            return
    raise RuntimeError(f'probe did not finish: {timeline}')


def lcd_frame(board):
    selector = int.from_bytes(board.read_memory(LCD_SELECTOR, 4, 0), 'little')
    return board.scanout(1 - selector if selector in (0, 1) else 0, png=True)


def boot_states_fine(self, budget):
    if getattr(self, '_sd_card_boot_buttons_held', False):
        from emulator.sd_card_boot_board import release_sd_card_boot_buttons
        from emulator.viewer.x70_110.walkthrough import SD_CARD_BOOT_BUTTON_SECONDS
        until = round(SD_CARD_BOOT_BUTTON_SECONDS * TICKS_PER_SECOND)
        while self.board.virtual_ticks < until:
            self.board.run(1_000_000)
            self.check(dict(failure=self.board.failure))
        release_sd_card_boot_buttons(self.board)
        self._sd_card_boot_buttons_held = False
    while self.board.instructions < budget:
        yield self.check(self.session.run({'limit': STEP, 'pixels': False}))


@pytest.mark.timeout(600)
def test_gl_display_draws_from_screen_on(tmp_path, monkeypatch):
    from emulator.viewer.x70_110.walkthrough import X70Camera
    from tools.walkthroughs.inventory import Inventory

    build = modtest.request_build(*REQUEST, **OPTIONS)
    monkeypatch.setattr(X70Camera, '_boot', boot_with_probe)
    monkeypatch.setattr(X70Camera, '_boot_states_fine', boot_states_fine, raising=False)
    monkeypatch.setattr(X70Camera, '_settle_exposure', lambda self: None)
    inventory = Inventory(build)
    camera = X70Camera(inventory, tmp_path / 'boot', catalog=inventory.camera_catalog,
                       shared_boot=False)
    try:
        timeline = camera.probe_timeline
        for name, (instructions, ticks, value) in sorted(timeline.items(), key=lambda row: row[1][0]):
            print(f'{name:16} {instructions / 1e6:8.1f}M {ticks / TICKS_PER_SECOND:7.3f} s  {value:#x}')
        result = dict(zip(FIELDS, struct.unpack(f'<{len(FIELDS)}I', camera.board.read_memory(
            camera.symbols['gl_display_early_probe_result'], 4 * len(FIELDS), 0))))
        assert result['open_result'] == 0, result
        assert result['gl_error'] == 0, result
        # The first frame reaches the screen before the overlays load.
        assert timeline['presented'][0] < timeline['boot_background'][0], timeline
        frame = camera.probe_frame
        from PIL import Image
        import io
        image = Image.open(io.BytesIO(frame.png)).convert('RGB')
        scale = image.width / 720
        # The pill (12, 12, 156 x 40) is purple outside the text.
        red, green, blue = image.getpixel((int(16 * scale), int(48 * scale)))
        assert blue > green + 40 and red > green, (red, green, blue)
        # Text: white in the first column of "B".
        assert min(image.getpixel((int(25 * scale), int(30 * scale)))) > 200
    finally:
        camera.board.close()
