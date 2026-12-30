"""Explicit body catalog for isolated adapter observation tests."""
from tools.walkthroughs.card_json import card_json
import json
from types import SimpleNamespace
from unittest.mock import Mock

from emulator.viewer.camera_catalog import CameraCatalog
from emulator.viewer.x70_110.walkthrough import X70Camera


def camera_stub():
    camera = X70Camera.__new__(X70Camera)
    camera.catalog = CameraCatalog.load('x70-110')
    camera.focalized_ui_display = camera.focalized_ui_menu = None
    return camera


def native_display_fixture(camera, buffer, image=None):
    """Declared scanout result and OSD geometry for isolated capture tests."""
    def planes():
        osd = buffer()
        size = (osd.height - 1) * osd.stride * 4 + osd.width * 4
        return [dict(layer=1, channel=0, source=hex(osd.source),
            width=osd.width, height=osd.height, stride_bytes=osd.stride * 4,
            packing='ABGR byte order, byte 0 straight alpha', alpha_field=128, origin=[0,0],
            bytes=size)]
    def record(name, instance, diagnostics):
        osd = buffer()
        rgb = (image if image is not None else osd.image()).convert('RGB')
        state = dict(graphics=planes(), instance=instance,
            width=rgb.width, height=rgb.height)
        return rgb.tobytes(), json.dumps(state), rgb.width, rgb.height
    camera.osd_memory.read_graphics = lambda instance, stock_buffer=None: planes()
    camera.board.native.recording_frame = Mock(side_effect=record)
    def scanout(name, instance, pixels, diagnostics):
        assert not pixels
        _rgb, state, width, height = record(name, instance, diagnostics)
        return b'', None, state, width, height
    camera.board.native.scanout = Mock(side_effect=scanout)
    if not hasattr(camera.board.native, 'device_states'):
        # Declared display clock for host-only capture tests: one frame per
        # simulated step (or million-instruction continuation).
        def device_states(name):
            if name != 'display-timing':
                raise AssertionError('Unexpected fixture device: ' + name)
            number = getattr(camera, 'steps', camera.board.instructions // 1_000_000) + 1
            return json.dumps([dict(banks=[dict(frames=number), dict(frames=number)])])
        camera.board.native.device_states = device_states
    if not hasattr(camera.board.native, 'display_frame_count'):
        camera.board.native.display_frame_count = lambda instance: card_json(
            camera.board.native.device_states('display-timing'))[0]['banks'][instance]['frames']
    camera.board.native.physical_inspect = Mock(side_effect=lambda address, size: buffer().pixels[:size])
    camera.osd_memory.inspect = camera.board.native.physical_inspect
    camera.live_view_state = lambda: None
    camera.display_composition_state = lambda probe, **kwargs: None
    camera.render_wait_probe = lambda: camera.render_probe()
    camera.board.execution_boundary = lambda: (camera.board.instructions, camera.board.virtual_ticks)
    camera.osd_memory.lcd_instance = lambda: buffer().instance


def watchable_board(camera, *, quantum=250_000, advance=None, after_run=None):
    """Install the passive read-set and run interface used by native waits."""
    native = SimpleNamespace(read_set_begin=lambda: None,
        read_set_end=lambda: json.dumps(dict(stores=[(4, 8)], devices=[])))
    board = SimpleNamespace(instructions=0, virtual_ticks=0, failure=None, native=native)

    def run(limit, *, pause_at_tick=None, store_watches, device_watches):
        amount = min(limit, quantum)
        if pause_at_tick is not None:
            amount = min(amount, max(0, pause_at_tick-board.virtual_ticks))
        before = board.instructions, board.virtual_ticks
        step = advance if advance is not None else camera.__dict__.get('advance')
        if step is not None:
            step(amount)
        if board.instructions == before[0]:
            board.instructions += amount
        if board.virtual_ticks == before[1]:
            board.virtual_ticks += amount
        if after_run is not None:
            after_run()

    board.run = Mock(side_effect=run)
    camera.board = board
    return board
