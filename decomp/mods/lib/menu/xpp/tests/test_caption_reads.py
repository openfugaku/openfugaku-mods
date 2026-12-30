"""Native page captions stay inside the X-T20 stock-read contracts."""
import hashlib
import json
import shutil
import time

import pytest

from decomp.tools import mod_ninja_xpp
from decomp.tools.mod_menu_manifest_xpp import Image
from tools import firmware_registry as registry
from tools.sd_boot import xpp_audit_run as audit, xpp_mods
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, SETUP_LIST, cursor
from decomp.mods.lib.menu.xpp.tests.test_nested_pages import MOD, open_setup, press_once, select_row
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, POLL_COUNTER, available

REQUEST = mod_ninja_xpp.Request((MOD,), target='xt20-211', region='located-0')
OBJECTS = ('FM_Menu_pageCaptions', 'FM_Menu_captionRows')


def exercise_caption_reads(root):
    build = mod_ninja_xpp.build(REQUEST)
    xpp_mods.compose_card('xt20-211', build, root / 'sd-card')
    subject = audit.existing_card(root / 'sd-card')
    elf_bytes = (build / 'mods.elf').read_bytes()
    image = Image(elf_bytes)
    objects = {}
    for name in OBJECTS:
        symbol, = image.elf.get_symbol_by_name(name)
        objects[name] = (symbol['st_value'], symbol['st_value'] + symbol['st_size'])

    class FrameSession(audit.Session):
        frame = None

        def drain(self):
            frames = self.board.native.take_frames()
            self._frames += len(frames)
            for output, sequence, width, height, rgba in frames:
                if output == audit.LCD:
                    pixels = bytes(rgba)
                    self._lcd_lit = any(pixels[0::4])
                    self.frame = (sequence, width, height, pixels)

    session = FrameSession(subject, 'xt20-211', persistent=True)

    class ObservedCamera(Camera):
        def run(self, instructions):
            session.run(instructions, persistent=False)
            assert session.failure is None, session.failure
            self.frame = session.frame

    camera = ObservedCamera(session.board, session.facts, session.adc_samples)
    camera.root = root
    camera.symbols = dict(subject.symbols)
    try:
        assert session.run_until_mode(session.mode('rec'), audit.REC_BUDGET, persistent=False)
        assert session.run(audit.DRAW_BUDGET, persistent=False, until=session.drawn)
        camera.run(200_000_000)
        open_setup(camera)
        pages = camera.symbols['xpp_menu_pages']
        select_row(camera, SETUP_LIST, 7)
        camera.run(300_000_000)
        standalone = camera.word(camera.word(SETUP_LIST + 16) + 7 * 8 + 4)
        assert objects[OBJECTS[0]][0] <= standalone < objects[OBJECTS[0]][1]
        camera.save(root / 'standalone-caption.png')
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == pages
        select_row(camera, pages, 2)
        camera.run(300_000_000)
        alias = camera.word(camera.word(pages + 16) + 2 * 8 + 4)
        assert alias != pages + 3 * 28
        assert camera.word(alias + 16) == objects[OBJECTS[1]][0]
        camera.save(root / 'alias-caption.png')
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == pages + 3 * 28
        press_once(camera, 'DISP_B')
        assert camera.word(NODE) == pages and cursor(camera) == 2
        press_once(camera, 'DISP_B')
        assert camera.word(NODE) == SETUP_LIST and cursor(camera) == 7
        run = session.finish()
        check = audit.read_check(run, subject, session.names)
        records = (run.get('watch') or {}).get('records', [])
        evidence = dict(
            firmware_id='xt20-211',
            elf_sha256=hashlib.sha256(elf_bytes).hexdigest(),
            execution=dict(policy='exact', delivery='composed full-image SD card',
                           storage_profile='profile', callee_stubs=[], scratch_buffers=[],
                           persistent_store_recording=False, early_store_guard=True),
            input_aids=[dict(address=hex(POLL_COUNTER), size=4, value=8,
                             purpose='standard Camera GPIO polling-counter aid')],
            objects={name: dict(start=low, end=high) for name, (low, high) in objects.items()},
            undeclared_caption_reads=[row for row in records if any(
                low <= row['address'] < high for low, high in objects.values())],
            check=check,
        )
        (root / 'caption-reads.json').write_text(json.dumps(evidence, indent=2) + '\n')
        return evidence
    finally:
        session.board.close()


@pytest.mark.skipif(available() is not None, reason='needs X-T20 inputs and Arm GNU 13.2')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(1200, method='thread')
@pytest.mark.slow
def test_native_caption_tables_have_bounded_stock_reads(tmp_path):
    evidence = exercise_caption_reads(tmp_path)
    output = registry.ROOT / 'out/menu-caption-read-graphs' / str(time.time_ns())
    output.mkdir(parents=True)
    for name in ('caption-reads.json', 'standalone-caption.png', 'alias-caption.png'):
        shutil.copyfile(tmp_path / name, output / name)
    print(f'Native caption-read evidence: {output}', flush=True)
    assert evidence['check']['result'] == 'pass', evidence
