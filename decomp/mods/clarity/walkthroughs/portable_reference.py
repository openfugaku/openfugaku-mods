"""Compare the EXR II row-local passes with core 1 and on CPU0."""
from hashlib import sha256
from io import BytesIO
import json
import struct

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools import still_timing_record
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.exposure import manual_exposure
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.photos import keep_photo
from tools.walkthroughs.target import built, firmware_id
from tools.walkthroughs.teleconverter import choose_focal_length

from . import _scene as scene


def _capture(camera, guide, label, *, status):
    symbols = camera.symbols
    runs = camera.word(symbols['x70_still_fused_runs'])
    shots = camera.word(symbols['clarity_shots'])
    start = camera.board.virtual_ticks
    with guide.step(f'Save the 35mm photograph, {label}'):
        photo = camera.take_photo()
        elapsed = camera.board.virtual_ticks - start
        assert camera.word(symbols['clarity_shots']) == shots + 1
        assert camera.word(symbols['clarity_last_zoom']) == 3279
        members = camera.word(symbols['x70_still_fused_members'])
        assert members.bit_count() >= 2, members
        # Each row-local pass is a traversal of its own (lib/still-passes, "EXR II row worker").
        assert camera.word(symbols['x70_still_fused_runs']) == runs + members.bit_count()
        assert camera.word(symbols['x70_still_fused_status']) == status
        core1_rows = camera.word(symbols['clarity_last_core1_bands'])
        assert (core1_rows != 0) == (status == 0), core1_rows
        keep_photo(camera, photo, label)
        jpeg = camera.card_file(photo['path'])
        with Image.open(BytesIO(jpeg)) as image:
            pixels = sha256(image.tobytes()).hexdigest()
        print('CLARITY 35mm', json.dumps(dict(
            workers=label, pixels=pixels, jpeg=sha256(jpeg).hexdigest(),
            core1_rows=core1_rows, fused_members=members, virtual_save_ticks=elapsed,
            still_timing=still_timing_record.read(camera)), sort_keys=True), flush=True)
    return pixels


if firmware_id() == 'x70-110' and built('film-borders'):
    # DIGITAL TELE-CONV. upscaling on: the 35mm crop is enlarged, so CLARITY runs its zoomed analysis.
    @still_capture_inputs
    @card_files({'FUJIMOD/SETTINGS.JSN': b'{"teleconverter":{"upscale_jpeg":true}}\n'})
    @walkthrough('Run CLARITY and NEGATIVE at 35mm with and without core 1', role='test')
    def crop_and_workers(camera, guide):
        manual_focus(camera, guide)
        manual_exposure(camera, guide, iso=200)
        scene.draw(camera, guide)
        apply_menu_choice(camera, guide, 'clarity_item', 0, '+5')
        apply_menu_choice(camera, guide, 'negative_item', 1, 'ON')
        choose_focal_length(camera, guide, 1)
        camera.return_to_shooting()
        camera.prepare_still_capture()
        active = _capture(camera, guide, 'core 1 active', status=0)
        refused = camera.symbols['FM_CoreJobs_refused']
        prior = camera.word(refused)
        try:
            with guide.fixture('Refuse new core 1 jobs for the CPU0 fallback'):
                camera.board.write_memory(refused, struct.pack('<I', 1), 0)
            fallback = _capture(camera, guide, 'CPU0 alone', status=1)
        finally:
            camera.board.write_memory(refused, struct.pack('<I', prior), 0)
        assert active == fallback
