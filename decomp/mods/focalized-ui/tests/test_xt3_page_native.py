"""X-T3 5.11 emulator coverage for the first text-only Focal page (milestone 1).

One cold boot of a production SD card with the focal-xt3-probe mod; MENU/OK opens the page over
REC (the probe shows it from its frame step once the GL session runs), and the scanned-out LCD frame is checked for Focal pixels. The frame is saved under
out/xt3_focal_page/ (or $XT3_FOCAL_PAGE_OUT).
"""
import json
import os
import subprocess
from pathlib import Path
import struct
import tempfile

import pytest

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_FOCAL_PAGE_OUT', ROOT / 'out' / 'xt3_focal_page'))
PROBE_FIELDS = ('registered opens closes active error key_events last_key last_phase steps '
                'open_result gl_state show_tries').split()
# The FocalUI X100VI theme title band (title_background) the probe page uses.
TITLE_RGB = (30, 30, 32)
# The picture layer alternates between these two planes.
OSD_PLANES = (0x0474d000, 0x04bfd000)

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000),
              pytest.mark.timeout(3000)]


def _probe(camera):
    address = camera.mod_address('FocalXt3_probe')
    return dict(zip(PROBE_FIELDS, struct.unpack(f'<{len(PROBE_FIELDS)}I',
                                                camera.read(address, 4 * len(PROBE_FIELDS)))))


WINDOW_INSTRUCTIONS = 200_000_000


def _text_symbols(elf):
    """Function symbols of the linked mod image: name -> (start, size)."""
    table = {}
    for line in subprocess.run(['nm', '-n', '-S', '--defined-only', str(elf)], check=True,
                               capture_output=True, text=True).stdout.splitlines():
        fields = line.split()
        if len(fields) == 4 and fields[2] in 'tT':
            table[fields[3]] = (int(fields[0], 16), int(fields[1], 16))
    return table


class Meter:
    """Instructions the stock present spends in the registered painters, per present: one count
    from the entry of `screen_overlay_present` to the instruction after its call in the hook
    (every painter registered in the pass, the fujimod build overlay included). The emulator
    reports a PC-point callback; the instruction count is the core's own, so a call another
    thread preempts reads high (the median is reported)."""

    def __init__(self, camera, elf):
        self.camera = camera
        symbols = _text_symbols(elf)
        self.entry = symbols['screen_overlay_present'][0]
        hook = symbols['screen_overlay_present_hook'][0]
        words = struct.unpack('<7I', camera.read(hook, 28))
        call = next(i for i, word in enumerate(words) if word & 0xfffffff0 == 0xe12fff30 or word & 0xff000000 == 0xeb000000)
        self.exit = hook + 4 * (call + 1)
        self.entered, self.calls = {}, []
        self.native = camera.board.native
        camera.board.instruction_observer = self._hit
        for core in range(len(camera.board.cpus)):
            camera.board.instruction_points(core, sorted([self.entry, self.exit]))

    def _hit(self, _cpu, core, pc):
        now = self.native.instructions[core]
        if pc == self.entry:
            self.entered[core] = now
        elif core in self.entered:
            self.calls.append((self.camera.board.instructions, core, now - self.entered.pop(core)))
        return None

    def mark(self):
        return len(self.calls)

    def since(self, mark, label):
        deltas = sorted(c[2] for c in self.calls[mark:])
        result = dict(phase=label, presents=len(deltas), instructions_per_present=deltas,
                      median=deltas[len(deltas) // 2] if deltas else None,
                      blits=self.camera.mod_value('xpp_osd_publish_copy_count_record'))
        print('PRESENT_COST', json.dumps(result))
        return result, self.mark()


def run_window(camera):
    start = camera.board.instructions
    while camera.board.instructions < start + WINDOW_INSTRUCTIONS:
        camera._run(camera._execution['step_instructions'])


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-focal-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focal-xt3-probe'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    instance = catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)
    instance.mods_elf = mods / 'mods.elf'
    return instance


def test_xt3_focal_text_page(camera):
    stock = camera.capture()
    stock.save(str(OUT / 'rec_stock.png'))
    stock_rgba = bytes(camera._frame['rgba'])
    meter = Meter(camera, camera.mods_elf)
    cost = {}
    run_window(camera)
    cost['a_no_page'], opened_from = meter.since(0, 'a')
    before = _probe(camera)
    assert before['registered'] == 1 and before['error'] == 0, before
    frame_before = camera._frame['sequence']
    camera.press('menu_ok', until=lambda: _probe(camera)['opens'] == 1, description='the Focal page to open')
    probe = _probe(camera)
    assert probe['error'] == 0 and probe['open_result'] == 0, probe
    camera.wait_until(lambda: camera._frame['sequence'] != frame_before and
                      camera.pixels((400, 4, 401, 5))[0] == TITLE_RGB,
                      'the Focal title band on the LCD')
    shot = camera.capture()
    shot.save(str(OUT / 'focal_page.png'))
    assert camera.pixels((400, 4, 401, 5))[0] == TITLE_RGB
    assert camera.menu_open() == 0
    # The page replaces the whole OSD plane: every pixel of the plane the page was drawn into
    # (the double-buffer entry holding the title band) has alpha 0xff, so the live view layer
    # never shows through, and so does the scanned-out frame.
    def title_plane(base):
        word = struct.unpack('<I', camera.read(base + 4 * (4 * 720 + 400), 4))[0]
        return word == int.from_bytes(bytes((0xff, TITLE_RGB[2], TITLE_RGB[1], TITLE_RGB[0])), 'little')
    planes = [base for base in OSD_PLANES if title_plane(base)]
    assert planes, 'no OSD plane holds the page'
    for base in planes:
        words = struct.unpack('<%dI' % (720 * 480), camera.read(base, 720 * 480 * 4))
        translucent = sum(1 for word in words if word & 0xff != 0xff)
        assert translucent == 0, f'{translucent} pixels of plane {base:#x} below alpha 0xff'
    assert all(a == 0xff for a in bytes(camera._frame['rgba'])[3::4])
    copies, failures = struct.unpack('<2I', camera.read(camera.mod_address('xpp_gl_gpu_export_record'), 8))
    assert copies > 0 and failures == 0, (copies, failures)
    cost['b_page_open'], idle_from = meter.since(opened_from, 'b')
    run_window(camera)
    cost['b_page_open_idle_window'], closing_from = meter.since(idle_from, 'b_idle')
    publisher_active = lambda: camera.mod_value('xpp_osd_publish_active_record')
    assert publisher_active() == 1
    assert not camera.unsupported('back'), camera.unsupported('back')
    camera.press('back', until=lambda: _probe(camera)['closes'] == 1, description='the Focal page to close')
    probe = _probe(camera)
    assert probe['active'] == 0 and probe['error'] == 0, probe
    camera.wait_until(lambda: publisher_active() == 0, 'the OSD publisher to go inactive')
    camera.wait_until(lambda: camera.pixels((400, 4, 401, 5))[0] != TITLE_RGB,
                      'the stock view to return')
    restored = camera.capture()
    restored.save(str(OUT / 'focal_page_closed.png'))
    assert camera.pixels((400, 4, 401, 5))[0] != TITLE_RGB
    # The stock copy into the pixmap runs again after close: the scanned-out frame is the stock
    # REC frame again (its OSD in the rows the page covered), not the opaque page.
    restored_rgba = bytes(camera._frame['rgba'])
    same = sum(1 for a, b in zip(memoryview(restored_rgba).cast('I'), memoryview(stock_rgba).cast('I'))
               if a == b)
    assert same >= 0.9 * 720 * 480, f'only {same} of {720 * 480} pixels match the stock REC frame'
    cost['c_close'], idle_from = meter.since(closing_from, 'c_close')
    run_window(camera)
    cost['c_after_close_idle_window'], _ = meter.since(idle_from, 'c_idle')
    (OUT / 'present_cost.json').write_text(json.dumps(cost, indent=1))
