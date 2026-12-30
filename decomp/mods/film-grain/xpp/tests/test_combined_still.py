"""Combined X-T20 capture regression for the camera's cap5 effects failures.

Run through the machine emulator slot. This boots a real composed image and
uses a settings document and native MENU/BACK/shutter inputs, without heap
stubs or patched firmware state. JPEG pixels and allocator ownership are
checked after the shot, including a second shot's reuse of the lease.
"""
import copy
import io
import json
import struct

import numpy as np
import pytest
from PIL import Image

from decomp.tools import mod_ninja
from decomp.mods.film_grain.xpp.tests.effects_board import available_reason, boot_camera, mod_word
from decomp.mods.film_grain.xpp.tests.test_film_effects_still import shoot
from tools.sd_boot import xpp_availability, xpp_mods
from fujimod.emulator.registers import R0, R1

SPECS = (
    'fujimod', 'aspect-ratio', 'surround-view', 'desqueeze', 'jpeg-max',
    'noise-reduction', 'framing-guideline', 'film-sims', 'card-films',
    'color-chrome', 'halation', 'light-leaks', 'film-borders',
    'clarity', 'tone-curve', 'tone-steps', 'd-range-priority', 'highlight-meter',
    'raw-view', 'f-log', 'controls', 'menu-theme', 'focalized-ui', 'recipes',
    'snap-focus', 'recipe-exif', 'hide-films', 'disposable', 'date-stamp',
    'hud-layout', 'menu-order', 'usb-debug', 'sd-volume-name', 'date-folders',
    'raw-exposure',
)
REQUEST = mod_ninja.Request(tuple(str(xpp_availability.build_directory(name, 'xt20-211')) for name in SPECS),
                            target='xt20-211', mode='image')
SETTINGS = {
    'screen': {'aspect_ratio': {'width': 47, 'height': 20}},
    'clarity': {'state': 'on', 'strength': 5},
    'color-chrome': {'effect': 'strong'},
    'halation': {'strength': 'ultra'},
    'light-leaks': {'leaks': 'high'},
    'film-borders': {'borders': 'on', 'style': 'thin'},
    'date-stamp': {'on': 'on'},
    'stock_choices': {'current': {'values': [
        {'setting': 'image_quality', 'value': 'ultra_fine'},
        {'setting': 'film_simulation', 'value': 'eterna'},
    ]}},
}


def counters(camera):
    names = (
        'xpp_still_mains', 'xpp_still_arena_failed', 'xpp_still_arena_last',
        'xpp_still_arena_bytes', 'xpp_effect_arena', 'xpp_still_aborted',
        'xpp_still_ran', 'xpp_still_walks', 'halation_shots', 'clarity_shots',
        'light_leaks_shots', 'borders_shots', 'date_stamp_shots',
        'jpeg_output_reserved', 'jpeg_output_base', 'jpeg_max_encodes',
        'halation_last_status', 'clarity_last_status', 'light_leaks_last_status',
        'borders_last_status', 'date_stamp_last_status',
    )
    return {name: mod_word(camera, name) for name in names}


class StillWitness:
    """Read-only boundaries: pass time, the arena reservation and any graphics-pool allocation of its size."""
    def __init__(self, camera):
        self.camera, self.board = camera, camera.board
        self.original_run = self.board.run
        self.pending, self.events = {}, []
        self.points = {camera.symbols[name]: name for name in (
            'xpp_still_begin', 'metadata_begin_compression',
            'graphics_allocate_raw', 'graphics_release', 'FM_XppStillArena_reserve',
            'FM_XppStill_resize', 'record_resize_plane_wait')}

    def __enter__(self):
        for core in range(len(self.board.cpus)):
            self.board.native.instruction_points(core, list(self.points))
        self.board.run = self.run
        return self

    def observe(self, core, pc):
        camera, cpu = self.camera, self.board.cpus[core]
        name, argument = self.points[pc], cpu.reg_read(R0)
        if name in ('xpp_still_begin', 'FM_XppStill_resize'):
            resize = name == 'FM_XppStill_resize'
            if not resize:
                state = camera.word(argument + 0x14) if argument else 0
                request = camera.word(state + 0x20) if state else 0
                if not request or camera.word(request + 0xc) != 1 or camera.word(request + 0xac) < 3008:
                    return
            self.pending[core] = dict(start_instructions=self.board.instructions, resize=resize,
                start_ticks=mod_word(camera, 'kernel_tick_count'), allocated=[], released=[], reserved=[])
        elif core in self.pending:
            event = self.pending[core]
            if name == 'FM_XppStillArena_reserve':
                event['reserved'].append(argument)
            elif name == 'graphics_allocate_raw' and argument == mod_word(camera, 'xpp_still_arena_bytes'):
                event['allocated'].append((argument, cpu.reg_read(R1)))
            elif name == 'graphics_release' and argument == mod_word(camera, 'xpp_still_arena_last'):
                event['released'].append(argument)
            elif name == ('record_resize_plane_wait' if event['resize'] else 'metadata_begin_compression'):
                self.pending.pop(core)
                if not event['reserved']:
                    return
                event['instructions'] = self.board.instructions - event['start_instructions']
                event['virtual_ms'] = ((mod_word(camera, 'kernel_tick_count') - event['start_ticks']) & 0xffffffff) * 10
                event['arena'] = mod_word(camera, 'xpp_still_arena_last')
                self.events.append(event)

    def run(self, limit, **kwargs):
        target = self.board.instructions + limit
        while self.board.instructions < target:
            before = self.board.instructions
            self.original_run(target - before, **kwargs)
            observed = False
            while (event := self.board.native.instruction_event()) is not None:
                observed = True
                self.observe(*event)
                self.board.native.instruction_resume(*event)
            assert observed or self.board.instructions > before

    def __exit__(self, *exception):
        self.board.run = self.original_run
        for core in range(len(self.board.cpus)):
            self.board.native.instruction_points(core, [])
        (self.camera.root / 'still-boundaries.json').write_text(json.dumps(self.events, indent=2))


def assert_visible_frame(camera, data, name, dimensions):
    image = Image.open(io.BytesIO(data)).convert('RGB')
    assert image.size == dimensions
    pixels = np.asarray(image)
    # THIN style has black bars at all four edges of the saved crop.
    for edge in (pixels[:8], pixels[-8:], pixels[:, :8], pixels[:, -8:]):
        assert edge.mean() < 16
    box = struct.unpack('<4I', bytes(camera.board.read_physical(
        camera.symbols['date_stamp_last_box'], 16)))
    x, y, width, height = box
    assert x + width <= image.width and y + height <= image.height
    stamp = pixels[y:y + height, x:x + width].astype(np.int16)
    # The default orange stamp's lit digit cores survive JPEG compression.
    assert ((stamp[:, :, 0] > 220) & (stamp[:, :, 1] > 90) &
            (stamp[:, :, 1] < 180) & (stamp[:, :, 2] < 70)).sum() > 100
    image.crop((x, y, x + width, y + height)).save(camera.root / f'{name}-stamp.png')
    image.crop((0, 0, 800, 160)).save(camera.root / f'{name}-top.png')
    assert all(all(value == 1 for value in table) for table in
               Image.open(io.BytesIO(data)).quantization.values())
    return box


@pytest.mark.parametrize('ratio,desqueeze,dimensions', [
    ((47, 20), 'off', (6000, 2552)),
    ((16, 9), 'off', (6000, 3376)),
    ((1, 1), 'off', (4000, 4000)),
    ((47, 20), '2x', (6000, 2552)),
    ((3, 2), 'off', (6000, 4000)),
], ids=['2.35', '16-9', '1-1', 'desqueeze', '3-2'])
@pytest.mark.skipif(available_reason() is not None, reason='needs X-T20 inputs and toolchain')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(1200, method='thread')
@pytest.mark.slow
def test_graph_all_effects_after_menu_with_ultrafine(tmp_path_factory, ratio, desqueeze, dimensions):
    build = mod_ninja.build(REQUEST)
    root = tmp_path_factory.mktemp('combined-still-image')
    xpp_mods.compose_card('xt20-211', build, root / 'card')
    settings = copy.deepcopy(SETTINGS)
    settings['screen'].update(aspect_ratio=dict(zip(('width', 'height'), ratio)), desqueeze=desqueeze)
    camera = boot_camera(tmp_path_factory, 'combined-still',
        ffboot=(root / 'card/ffboot.bin').read_bytes(),
        card_files={'FUJIMOD/SETTINGS.JSN': json.dumps(settings).encode()})
    manifest = json.loads((build / 'manifest.json').read_text())
    assert all(row['available'] for row in manifest['availability'])
    assert 'FM_XppStillSavedWindow' in manifest['symbols']
    camera.symbols.update({name: int(value, 16) for name, value in manifest['symbols'].items()})
    try:
        camera.run(400_000_000)
        assert mod_word(camera, 'jpeg_max_enabled') == 1
        assert mod_word(camera, 'jpeg_max_value') == 6
        assert camera.aspect_ratio() == ratio
        assert bool(mod_word(camera, 'shape_desqueeze')) == (desqueeze != 'off')
        camera.press('EXE_M')
        camera.press('DISP_B')
        # The menu must give its working storage back before capture.
        for _ in range(40):
            if mod_word(camera, 'FM_FocalHost__toolkit') == 0:
                break
            camera.run(10_000_000)
        assert mod_word(camera, 'FM_FocalHost__toolkit') == 0
        before = counters(camera)
        with StillWitness(camera) as witness:
            shots = [shoot(camera, f'all-on-{shot}') for shot in range(2)]
        assert len(witness.events) == 2
        for event in witness.events:
            # The passes' scratch is the cached block, never a graphics-pool lease.
            assert event['reserved'] == [mod_word(camera, 'xpp_still_arena_bytes')]
            assert event['allocated'] == [] and event['released'] == []
            assert event['arena'] == camera.symbols['xpp_still_cached_arena']
        # Counters after both shots prove both passes and successful reuse.
        for shot, data in enumerate(shots):
            result = counters(camera)
            for name in ('halation_shots', 'clarity_shots', 'light_leaks_shots',
                         'borders_shots', 'date_stamp_shots', 'jpeg_max_encodes'):
                assert result[name] == before[name] + 2, (name, result)
            for name in ('xpp_still_arena_failed', 'xpp_still_aborted',
                         'halation_last_status', 'clarity_last_status',
                         'light_leaks_last_status', 'borders_last_status',
                         'date_stamp_last_status', 'xpp_effect_arena'):
                assert result[name] == 0, (name, result)
            assert result['xpp_still_arena_last'] % 64 == 0
            assert result['xpp_still_arena_bytes'] > 338688
            for name in ('color_chrome_tables', 'halation_tables', 'mist_memory'):
                assert mod_word(camera, name) == 0, name
            assert result['jpeg_output_reserved'] == 33786368
            box = assert_visible_frame(camera, data, f'all-on-{shot}', dimensions)
            (camera.root / f'counters-{shot}.json').write_text(json.dumps(
                dict(result, stamp_box=box), indent=2))
    finally:
        camera.board.close()
