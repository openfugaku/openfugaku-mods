"""Completed-LCD-frame guest instruction budgets for fixed native UI states.

The test boots the shared end-user selection, reaches each state through the
native menu protocol, and measures retired guest instructions across complete
display-timing frame periods. No camera or USB session is used.
"""

from bisect import bisect_right
from contextlib import nullcontext
import importlib
import json
from pathlib import Path
import tempfile
from statistics import median
from types import MethodType
import time

import pytest
from tools.walkthroughs import saved_settings

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[1]
from decomp.mods.lib.tests import modtest

from emulator.viewer.camera import Camera
from fujimod.walkthroughs import ref
from tools.walkthroughs.inventory import Inventory


SETTINGS = 'FUJIMOD/SETTINGS.JSN'
FRAME_DEVICE_KIND = 'display-timing'
FRAME_DEVICE_NODE = 'display_timing'
WARMUP_FRAMES = 4
MEASURE_FRAMES = 30
MEASURE_WINDOWS = 5
MAX_WINDOW_INSTRUCTIONS = 250_000_000
OUTPUT = modtest.out_dir('lib') / 'tests/frame-budget'

# Custom ratios from the aspect-ratio walkthrough. Eight entries fill every
# custom slot; enabling both optional presets makes all 19 catalog entries live.
CUSTOM = ((2, 1), (3, 4), (2, 3), (9, 16), (7, 3), (4, 5), (5, 3), (11, 7))


class BudgetGuide:
    """The small Guide surface used by native camera navigation.

    This records no screenshots or video. It still exercises the production
    input, menu, rendering and capture checks on the native board.
    """

    def __init__(self):
        self.report = dict(fixtures=[], option_commits=[], option_checks=[], captures=[])
        self.recording = type('Recording', (), dict(video=False, has_poster=True, sample_fps=30))()
        self._preparing = False
        self._recording = False
        self.inputs = []

    def action(self, **_options):
        return nullcontext()

    def step(self, *_args, **_options):
        return nullcontext()

    def input(self, name, pressed, seconds):
        self.inputs.append(dict(name=name, pressed=pressed, seconds=seconds))
        return len(self.inputs) - 1

    def interaction(self, *_args, **_evidence):
        pass

    def frame(self, *_args, **_options):
        pass


def native_press(camera, name, *, navigation=False, capture=True):
    """Apply a key and wait for its finished native display, without a guide frame."""
    del navigation, capture
    camera.session.press(name, render=True)
    return camera.check(camera.session.sample(False))


def skip_capture(camera, **_options):
    """Menu navigation already settled each input; the budget needs no screenshot."""
    del camera
    return None


def settings_document():
    """Maximum editor/catalog state and the EV-dial aspect action."""
    return {
        'menu': {'style': 'stock'},
        'screen': {
            'custom_aspect_ratios': [
                {'width': width, 'height': height} for width, height in CUSTOM
            ],
            'enabled_aspect_ratios': [
                {'width': 239, 'height': 100},
                {'width': 37, 'height': 20},
            ],
        },
        'controls': {
            'dial': {
                'version': 3,
                'exposure_compensation_dial': {'action': 'aspect_ratio'},
            },
        },
    }


def display_frames(board):
    """Completed frame counter named by the X70 remote board contract."""
    states = json.loads(board.native.device_states(FRAME_DEVICE_KIND))
    if len(states) != 1:
        raise AssertionError(f'Expected one {FRAME_DEVICE_KIND} device, found {len(states)}')
    return states[0]['banks'][1]['frames']


def advance_frames(board, count):
    """Run exactly ``count`` complete display-timing frame periods."""
    frames = display_frames(board)
    target = frames + count
    while frames < target:
        before = board.instructions
        published = board.run(MAX_WINDOW_INSTRUCTIONS, device_watches=[FRAME_DEVICE_NODE])
        if board.failure is not None:
            raise RuntimeError(str(board.failure))
        if not published:
            raise AssertionError('Display timing did not publish within the instruction bound')
        after = display_frames(board)
        if after > frames + 1:
            raise AssertionError(f'Display published more than one frame in one watched run: {frames}->{after}')
        if board.instructions == before:
            raise AssertionError('Display publication made no guest instruction progress')
        frames = after
    if frames != target:
        raise AssertionError(f'Frame alignment overshot {target}: {frames}')


def state(camera):
    """Observable state that must remain fixed across a measurement window."""
    sample = camera.check(camera.session.sample(False))
    menu = camera.menu()
    selected = menu.get('selected_item')
    controls = json.loads(camera.board.native.control_state())
    return dict(
        ui_mode=sample['ui']['mode'],
        pending=sample['ui']['pending'],
        busy=sample['ui']['busy'],
        menu_id=menu['menu_id'],
        pointer=menu['pointer'],
        cursor=menu['cursor'],
        selected=None if selected is None else selected['value'],
        current_page=camera.render_probe()['current_page'],
        record_mode=camera.word(camera.symbols['ui_input_settings']),
        native_aspect=camera.word(camera.symbols['ui_input_settings'] + 0x68),
        selected_aspect=camera.word(camera.symbols['shape_aspect_ratio']),
        control_positions=dict(controls['positions']),
        controls_ready=sample['navigation']['input_readiness']['ready'],
    )


def measure(camera):
    """Measure five consecutive complete-frame windows after warming up."""
    # Idle windows have no menu input to attribute. Keep the state and frame
    # observations while suspending the guide's input evidence callbacks.
    with camera.pause_menu_probes():
        return measure_windows(camera)


def measure_windows(camera):
    board = camera.board
    advance_frames(board, WARMUP_FRAMES)
    before = state(camera)
    advance_frames(board, 1)
    window_start = state(camera)
    if window_start != before:
        raise AssertionError(f'State changed during frame alignment: {before} -> {window_start}')
    windows = []
    for index in range(MEASURE_WINDOWS):
        start_frame = display_frames(board)
        start_instructions = board.instructions
        advance_frames(board, MEASURE_FRAMES)
        end_frame = display_frames(board)
        end_instructions = board.instructions
        after = state(camera)
        if after != window_start:
            raise AssertionError(
                f'State changed during frame window {index}: {window_start} -> {after}')
        completed = end_frame - start_frame
        windows.append(dict(
            frames=completed,
            instructions=end_instructions - start_instructions,
            instructions_per_frame=(end_instructions - start_instructions) / completed,
            start_instructions=start_instructions,
            end_instructions=end_instructions,
            start_frame=start_frame,
            end_frame=end_frame,
        ))
    completed = sum(window['frames'] for window in windows)
    instructions = sum(window['instructions'] for window in windows)
    return dict(
        frames=completed,
        instructions=instructions,
        instructions_per_frame=instructions / completed,
        median_instructions_per_frame=median(
            window['instructions_per_frame'] for window in windows),
        window_instructions_per_frame=[
            window['instructions_per_frame'] for window in windows],
        start_instructions=windows[0]['start_instructions'],
        end_instructions=windows[-1]['end_instructions'],
        start_frame=windows[0]['start_frame'],
        end_frame=windows[-1]['end_frame'],
        windows=windows,
    )


def symbol_rows(inventory):
    rows = sorted(
        (row['address'], row['size'], name)
        for name, row in inventory.menu_manifest['symbols'].items()
        if row['size'] > 0
    )
    return [row[0] for row in rows], rows


def profile_window(camera, names):
    """Rerun one window with block profiling and attribute the hottest blocks."""
    board = camera.board
    advance_frames(board, 1)
    start_frame = display_frames(board)
    start_instructions = board.instructions
    board.native.start_guest_profile()
    profiling = True
    try:
        advance_frames(board, MEASURE_FRAMES)
        profile = json.loads(board.native.guest_profile())
        profiling = False
    finally:
        if profiling:
            board.native.guest_profile()
    starts, rows = symbol_rows(camera.inventory)
    blocks = []
    for core in profile['cores']:
        for block in core.get('blocks', []):
            address = block['address']
            index = bisect_right(starts, address) - 1
            symbol = (rows[index][2], address - rows[index][0]) if index >= 0 else ('?', address)
            instructions = block['idle_instructions'] + block['key_instructions']
            blocks.append(dict(
                core=core['core'], address=address, symbol=symbol[0], offset=symbol[1],
                entries=block['entries'], instructions=instructions,
            ))
    blocks.sort(key=lambda row: row['instructions'], reverse=True)
    return dict(
        frames=display_frames(board) - start_frame,
        instructions=board.instructions - start_instructions,
        top_blocks=blocks[:25],
    )


@pytest.fixture(scope='module')
def frame_build():
    return modtest.shared('x70-release')


@pytest.fixture
def frame_camera(frame_build):
    root = OUTPUT / 'runs'
    root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='run-', dir=root) as output:
        camera = Camera.open(
            Inventory(frame_build),
            Path(output),
            card_files={SETTINGS: json.dumps(settings_document()).encode('ascii')},
        )
        try:
            camera.guide = BudgetGuide()
            camera._start_tick = camera.board.virtual_ticks
            camera._last_recording_sample = -1
            camera.press = MethodType(native_press, camera)
            camera._capture = MethodType(skip_capture, camera)
            # Navigation needs only the base cursor word.
            camera.menu_active = MethodType(Camera.menu_active, camera)
            camera.menu_is_open = MethodType(Camera.menu_is_open, camera)
            yield camera
        finally:
            camera.board.close()


def prepare_record(camera):
    assert not camera.menu_is_open()
    assert camera.check(camera.session.sample(False))['ui']['mode'] == camera.catalog.modes['record']
    document = saved_settings.saved(camera)
    assert isinstance(document, dict), document
    assert document['controls']['dial']['exposure_compensation_dial']['action'] == 'aspect_ratio'


def prepare_aspect_menu(camera, item, choices):
    camera.open_menu_item(ref(menu=item))
    menu = camera.menu()
    assert menu['pointer'] == camera._nodes()[camera.symbols[item]]
    assert [row['value'] for row in menu['raw_items'] if 0 <= row['value'] < choices] == list(range(choices))


def prepare_stock_nested_menu(camera):
    from emulator.viewer.menu_references import MenuReferences

    reference = MenuReferences(camera)
    setup = reference.stock.pointer('ui_setup_menu_node')
    child = reference.stock.row(setup, 0x44)['child']
    camera.open_menu_item(ref(menu='ui_setup_menu_node', key=0x44))
    assert camera.menu()['pointer'] == child


FRAME_STATES = {
    'rec': prepare_record,
    'aspect_picker': lambda camera: prepare_aspect_menu(camera, 'shape_aspect_item', 19),
    'aspect_editor_full': lambda camera: prepare_aspect_menu(camera, 'aspect_ratio_editor_item', 20),
    'stock_nested_menu': prepare_stock_nested_menu,
}


@pytest.fixture
def frame_state(request, frame_camera):
    # Reach the exact screen through native controls before timing its steady
    # frames. Navigation has its own bounded input and publication waits.
    FRAME_STATES[request.param](frame_camera)
    return request.param, frame_camera


@pytest.mark.cpu_slots(2)
@pytest.mark.timeout(60, func_only=True)
@pytest.mark.parametrize('frame_state', FRAME_STATES, indirect=True)
def test_completed_frame_guest_budget(frame_state):
    name, camera = frame_state
    started = time.monotonic()
    result = measure(camera)
    print(f'Frame budget {name}:', json.dumps(result), flush=True)
    measured = result['median_instructions_per_frame']
    budget = BUDGETS[name]
    if measured > budget:
        profile = profile_window(camera, name)
        pytest.fail(f'{name}: {measured:.0f} median instructions/frame exceeds {budget:.0f}; '
                    f'profile={json.dumps(profile, indent=2)}')
    elapsed = time.monotonic() - started
    assert elapsed < 60, f'{name} frame measurement took {elapsed:.1f} s'


# Five consecutive 30-frame windows are reduced by median so one periodic
# stock redraw cannot trip or hide the ceiling. The optimized build medians are
# rec 2249209, aspect_picker 1120329, aspect_editor_full 984889 and
# stock_nested_menu 63662 instructions per frame. These ceilings are each
# median plus 10%.
BUDGETS = {
    'rec': 2_474_129,
    'aspect_picker': 1_232_361,
    'aspect_editor_full': 1_083_378,
    'stock_nested_menu': 70_028,
}


if __name__ == '__main__':
    raise SystemExit(pytest.main([__file__, '-v']))
