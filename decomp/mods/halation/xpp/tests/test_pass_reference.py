"""The camera's HALATION and MIST FILTER passes against lib/halation and lib/mist on the real plane.

Slow: one composed-card boot, one native shot per case, a 48 MB window copy each way, and the host
libraries on the same window. The chain runs the passes in place on the developed plane
(`xpp_still_begin_slot`); the first `xpp_halo_extract_rows` call (or the first `x70_mist_step` for a
MIST-only setting) gives the window and its bytes before the pass, `metadata_begin_compression` the
plane after the whole chain. The host runs the same library configuration the pass uses (the cell size
and spread scale the pass recorded) on those bytes: the result must be byte-identical everywhere,
including the last cell row and column and partial cells.

No emulator caches are modeled and the plane is the packed Y0 Y1 Cb Cr order the libraries take.
"""
import dataclasses
import json

import numpy as np
import pytest

from decomp.mods.lib.halation.tests import halation_host  # noqa: E402
from decomp.mods.lib.mist.tests import test_host as mist_host  # noqa: E402

from decomp.tools import mod_ninja  # noqa: E402
from decomp.mods.film_grain.xpp.tests.effects_board import MODS as MODS_DIR, SPECS, available_reason, boot_camera  # noqa: E402
from decomp.mods.film_grain.xpp.tests.test_film_effects_still import shoot  # noqa: E402
from tools.sd_boot import xpp_mods  # noqa: E402
from fujimod.emulator.registers import R0, R2, R3  # noqa: E402

REQUEST = mod_ninja.Request(tuple(str(MODS_DIR / name) for name in SPECS), target='xt20-211', mode='image')
WIDTH = 6000
FRAME_WIDTH = 6000


class Factory:
    def __init__(self, out):
        self.out = out

    def mktemp(self, tag):
        path = self.out / tag
        path.mkdir(parents=True, exist_ok=True)
        return path


class Recorder:
    """Copies the pass window at the pass's first stage call and after the chain."""

    def __init__(self, camera, halation, mist):
        self.camera, self.board = camera, camera.board
        self.halation, self.mist = halation, mist
        symbols = camera.symbols
        self.points = {symbols['xpp_halo_extract_rows']: 'halo', symbols['x70_mist_step']: 'mist',
                       symbols['metadata_begin_compression']: 'end'}
        self.before = self.after = self.window = None
        self.original = self.board.run

    def __enter__(self):
        for core in range(len(self.board.cpus)):
            self.board.native.instruction_points(core, list(self.points))
        self.board.run = self.run
        return self

    def __exit__(self, *exception):
        self.board.run = self.original
        for core in range(len(self.board.cpus)):
            self.board.native.instruction_points(core, [])

    def read(self, core, address, size):
        return bytes(self.board.read_memory(address, size, core))

    def snapshot(self, core, window):
        raw = self.read(core, window['data'], window['stride'] * window['height'])
        rows = np.frombuffer(raw, np.uint8).reshape(window['height'], window['stride'])
        return np.ascontiguousarray(rows[:, :window['width'] * 2])

    def observe(self, core, pc):
        name = self.points[pc]
        cpu = self.board.cpus[core]
        if name == 'end':
            if self.before is not None and self.after is None:
                self.after = self.snapshot(core, self.window)
            return
        if self.before is not None:
            return
        if name == 'halo' and not self.halation:
            return
        if name == 'mist':
            if self.halation:
                return
            workspace = cpu.reg_read(R2)
            shot = int.from_bytes(self.read(core, workspace + 48, 4), 'little')
            if not shot or cpu.reg_read(R3) == 0:
                return
            if int.from_bytes(self.read(core, shot + 36, 4), 'little') or \
                    int.from_bytes(self.read(core, shot + 40, 4), 'little'):
                return
        pointer = cpu.reg_read(R0)
        data, width, height, stride = (int.from_bytes(self.read(core, pointer + 4 * i, 4), 'little')
                                       for i in range(4))
        if not (data and width and height and stride):
            return
        self.window = dict(data=data, width=width, height=height, stride=stride)
        self.before = self.snapshot(core, self.window)

    def run(self, limit, **kwargs):
        target = self.board.instructions + limit
        while self.board.instructions < target:
            before = self.board.instructions
            self.original(target - before, **kwargs)
            observed = False
            while (event := self.board.native.instruction_event()) is not None:
                observed = True
                self.observe(*event)
                self.board.native.instruction_resume(*event)
            assert observed or self.board.instructions > before


@pytest.fixture(scope='module')
def camera(tmp_path_factory):
    if available_reason() is not None:
        pytest.skip(available_reason())
    build = mod_ninja.build(REQUEST)
    root = tmp_path_factory.mktemp('pass-reference')
    xpp_mods.compose_card('xt20-211', build, root / 'card')
    camera = boot_camera(tmp_path_factory, 'pass-reference', ffboot=(root / 'card/ffboot.bin').read_bytes(),
                         card_files={'FUJIMOD/SETTINGS.JSN': b'{}'})
    manifest = json.loads((build / 'manifest.json').read_text())
    camera.symbols.update({name: int(value, 16) for name, value in manifest['symbols'].items()})
    camera.run(600_000_000)
    yield camera
    camera.board.close()


def select(camera, halation=None, mist=None):
    camera.board.write_memory(camera.symbols['halation_strength'],
                              (halation[0] if halation else 0).to_bytes(4, 'little'))
    camera.board.write_memory(camera.symbols['halation_color'],
                              (halation[1] if halation else 0).to_bytes(4, 'little'))
    camera.board.write_memory(camera.symbols['mist_type'], (mist[0] if mist else 0).to_bytes(4, 'little'))
    camera.board.write_memory(camera.symbols['mist_grade'], (mist[1] if mist else 0).to_bytes(4, 'little'))


def plan(camera, name, halation=None, mist=None):
    """one shot; the pass window before and after, the pass counters"""
    select(camera, halation, mist)
    with Recorder(camera, halation, mist) as recorder:
        shoot(camera, name)
    assert recorder.before is not None and recorder.after is not None, name
    counters = {key: camera.word(camera.symbols[key]) for key in
                ('halation_cell', 'halation_scale', 'mist_cell', 'mist_scale')}
    return recorder.before, recorder.after, recorder.window['width'], recorder.window['height'], counters


def expected_halation(before, width, height, strength, color, cell, scale, engine):
    config = engine.setting(strength, color, FRAME_WIDTH)
    config = dataclasses.replace(config, reduction=cell, scale=scale)
    rows = np.frombuffer(before, np.uint8).reshape(height, width // 2, 4)
    out, _tables = engine.run(rows, config)
    return np.ascontiguousarray(out).tobytes()


def expected_mist(before, width, height, kind, grade, cell, scale, engine):
    config = engine.config(kind, grade)
    config.reduction, config.scale = cell, scale
    rows = np.frombuffer(before, np.uint8).reshape(height, width // 2, 4)
    return np.ascontiguousarray(engine.run(config, rows, padding=0)).tobytes()


def assert_identical(after, expected, name):
    after_array = np.frombuffer(after, np.uint8)
    expected_array = np.frombuffer(expected, np.uint8)
    assert after_array.size == expected_array.size, name
    difference = np.abs(after_array.astype(np.int16) - expected_array.astype(np.int16))
    differ = difference != 0
    assert (difference == 0).all(), (name, int(difference.max()), int(differ.sum()), int(np.argmax(differ)))


@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(1200, method='thread')
@pytest.mark.slow
def test_halation_matches_lib(camera, tmp_path):
    engine = halation_host.Engine(halation_host.build())
    for strength, color in ((1, 0), (4, 0), (4, 2)):
        before, after, width, height, counters = plan(camera, f'halation-{strength}-{color}', halation=(strength, color))
        assert width == WIDTH and height == 4000, (width, height)
        expected = expected_halation(before, width, height, strength, color,
                                     counters['halation_cell'], counters['halation_scale'], engine)
        assert_identical(after, expected, f'halation {strength} {color}')


@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(1200, method='thread')
@pytest.mark.slow
def test_mist_matches_lib(camera, tmp_path):
    engine = mist_host.MistEngine(str(tmp_path))
    for kind, grade in ((0, 1), (2, 4)):
        before, after, width, height, counters = plan(camera, f'mist-{kind}-{grade}', mist=(kind, grade))
        expected = expected_mist(before, width, height, kind, grade,
                                 counters['mist_cell'], counters['mist_scale'], engine)
        assert_identical(after, expected, f'mist {kind} {grade}')


@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(1200, method='thread')
@pytest.mark.slow
def test_mist_after_halation_matches_lib(camera, tmp_path):
    halo = halation_host.Engine(halation_host.build())
    mist = mist_host.MistEngine(str(tmp_path))
    before, after, width, height, counters = plan(camera, 'both', halation=(4, 0), mist=(2, 4))
    stepped = expected_halation(before, width, height, 4, 0, counters['halation_cell'],
                                counters['halation_scale'], halo)
    expected = expected_mist(stepped, width, height, 2, 4, counters['mist_cell'], counters['mist_scale'], mist)
    assert_identical(after, expected, 'halation then mist')
