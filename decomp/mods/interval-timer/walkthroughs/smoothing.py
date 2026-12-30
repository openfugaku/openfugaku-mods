"""INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING through native input: the row
follows INTERVAL PRIORITY MODE, each choice is applied and saved, and an
interval run smooths each frame's brightness."""
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.developed_effects import SCENE_HEIGHT, SCENE_WIDTH
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice

from .number_of_times import FEATURE_KEY, INTERVAL, choose_times, observe, open_number_of_times
from .shooting import jpegs, start_run
from tools.walkthroughs import saved_settings
from emulator.viewer.probe_table import ProbeTable

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
INTERVAL_ROW = INTERVAL.key
SOFTWARE_ND_ROW = 0x1a5
PHOTOMETRY_ROW = 0x14
CHOICES = (('ON', 'on', 1), ('OFF', 'off', 0))
RUN_FRAMES = 3
SMOOTHING_FRAMES = 15   # lib/interval-exposure
SMOOTHING_WEIGHT = 50
HIDDEN_STATUS = 3      # menu item_statuses
REPORT_PRIMARY = 0x18   # s54u_scene_report.primary
SMOOTHING = ref(menu='interval_smoothing_item')


def saved(camera, stored, value):
    """The applied value is live at once and reaches SETTINGS.JSN."""
    assert camera.word(camera.symbols['FM_intervalTimer_smoothing']) == value, value

    def ready():
        document = saved_settings.saved(camera)
        if not isinstance(document, dict):
            return False
        return document.get('interval_timer', {}).get('smoothing', 'off') == stored
    camera.wait_until(ready, f'{SETTINGS} interval_timer.smoothing = {stored}', seconds=15)


def reports(camera):
    """(metered, published, history) for every AE report. The filter's input
    and history are read when it applies them; several tasks report, so each
    report is paired with the application on its own stack (None when the
    filter passed the report through)."""
    from fujimod.emulator import registers
    seen, pending = [], []

    def apply(cpu):
        *history, frames = struct.unpack(f'<{SMOOTHING_FRAMES}h2xi', bytes(camera.board.read_memory(
            cpu.reg_read(registers.R0), 2 * SMOOTHING_FRAMES + 6, 0)))
        value = cpu.reg_read(registers.R1)
        pending.append((cpu.reg_read(registers.SP), value - (1 << 32) if value >> 31 else value,
                        tuple(history[:frames])))

    def adjust(cpu):
        report, sp = cpu.reg_read(registers.R2), cpu.reg_read(registers.SP)
        published, = struct.unpack('<h', bytes(camera.board.read_memory(report + REPORT_PRIMARY, 2, 0)))
        own = [row for row in pending if 0 < sp - row[0] < 0x400]
        if own:
            row = min(own, key=lambda row: sp - row[0])
            pending.remove(row)
            seen.append((row[1], published, row[2]))
        else:
            seen.append((None, published, ()))
    observation = camera.__dict__.setdefault('_observation_probes', ProbeTable())
    for name, callback in (('FM_IntervalExposure_apply', apply), ('s54u_adjust_scene_report', adjust)):
        address = camera.symbols[name] & ~0x40000000
        # Reports arrive between inputs, where only observation probes run.
        for alias in (0, 0x40000000):
            camera._probes.setdefault(address + alias, [])
            observation.setdefault(address + alias, []).append(callback)
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    return seen


def gray_scene(camera, guide, level):
    # Stripes keep the scene detail a capture needs.
    with guide.fixture(f'Gray stripes at sRGB {level // 2} and {level}'):
        row = b''.join(bytes([(level // 2, level)[x // 64 % 2]]) * 3 for x in range(SCENE_WIDTH))
        camera.set_scene_rgb(SCENE_WIDTH, SCENE_HEIGHT, row * SCENE_HEIGHT)


def shooting_labels(camera):
    """The labels Focalized UI's SHOOTING MENU lists."""
    from tools.walkthroughs.menu_rows import menu_row
    camera.return_to_shooting()
    camera.shooting_menu()
    menu = camera.menu()
    labels = [menu_row(camera, index)['label'] for index, row in enumerate(menu['raw_items'])
              if row.get('listed_index') is not None]
    camera.return_to_shooting()
    return labels


def assert_hidden(camera, item):
    """The SHOOTING MENU no longer lists `item` after INTERVAL TIMER SHOOTING."""
    if getattr(camera, 'focalized_ui_menu', None) is not None:
        label = camera._menu_references().describe(item).name
        assert label not in shooting_labels(camera), label
        return
    rows = shooting_rows(camera)
    at = rows.index(INTERVAL.key)
    assert rows[at + 1] in (SOFTWARE_ND_ROW, PHOTOMETRY_ROW), [hex(k) for k in rows]


def shooting_rows(camera):
    camera.return_to_shooting()
    camera.shooting_menu()
    menu = camera.menu()
    keys = [row['value'] for row, status in zip(menu['raw_items'], menu['item_statuses']) if status != HIDDEN_STATUS]
    camera.return_to_shooting()
    return keys


@still_capture_inputs
@walkthrough('Open INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING', role='hero', feature='interval_timer',
             hero=SMOOTHING)
def row(camera, guide):
    camera.prepare_still_capture()
    item = SMOOTHING
    with guide.step(t'Choose {item.path()}'):
        camera.shooting_menu()
        camera.select_menu_item(item)
        menu = camera.menu()
        # Stock's SHOOTING list places the row after INTERVAL TIMER SHOOTING.
        # Focalized UI places it in its own tree; opening it checks the setting.
        if menu.get('owner') != 'focalized-ui':
            keys = [row['value'] for row in menu['raw_items']]
            at = keys.index(INTERVAL.key)
            assert menu['cursor'] == at + 2, (menu['cursor'], [hex(k) for k in keys])
            assert keys[at + 3] in (SOFTWARE_ND_ROW, PHOTOMETRY_ROW), [hex(k) for k in keys]
    camera.open_menu_item(item)
    with guide.step(t'{item}'):
        assert camera.menu()['setting_id'] == camera.setting_id(
            camera.inventory.items[camera.symbols['interval_smoothing_item']]), camera.menu()
    camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Interval runs with each INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING', start_from=row)
def run(camera, guide):
    for label, stored, value in CHOICES:
        apply_menu_choice(camera, guide, 'interval_smoothing_item', 1 - value, label)
        saved(camera, stored, value)
    seen = reports(camera)
    camera.return_to_shooting()
    with guide.step('Set the focus mode selector to M; AF finds nothing to focus on in the dim frames'):
        camera.set_focus_mode('mf')
    gray_scene(camera, guide, 40)
    camera.wait_until(lambda: len(seen) > 2, 'AE reports in live view', seconds=15)
    with guide.step('With OFF, AE publishes the metered brightness'):
        assert all(not history for _, _, history in seen), seen[-3:]
    apply_menu_choice(camera, guide, 'interval_smoothing_item', 0, 'ON')
    saved(camera, 'on', 1)
    del seen[:]
    writes, _ = observe(camera)
    open_number_of_times(camera, guide, 'NUMBER OF TIMES')
    choose_times(camera, RUN_FRAMES)
    shot = start_run(camera, guide, writes, 'Start a 1-second interval run with EXPOSURE SMOOTHING ON')
    gray_scene(camera, guide, 12)
    camera.wait_until(lambda: (jpegs(camera) or 0) >= shot + RUN_FRAMES, f'{RUN_FRAMES} interval frames', seconds=30)
    camera.return_to_shooting()
    smoothed = [(m, p, h) for m, p, h in seen if h]
    guide.report['smoothing_reports'] = seen[:200]
    with guide.step("After the first frame, each frame's brightness is mean + 0.5 x (current - mean)"):
        assert smoothed, ('no report used the frame history', len(seen), seen[-5:])
        for metered, published, history in smoothed:
            mean = int(sum(history) / len(history))
            assert published == mean + int(SMOOTHING_WEIGHT * (metered - mean) / 100), (metered, published, history)
        assert any(published != metered for metered, published, _ in smoothed), smoothed[:5]


@still_capture_inputs
@walkthrough('Hiding INTERVAL TIMER SHOOTING removes EXPOSURE SMOOTHING', start_from=row)
def hidden(camera, guide):
    apply_menu_choice(camera, guide, f'fm_feature_row_{FEATURE_KEY}', 1, 'HIDE')
    with guide.step('The SHOOTING MENU has no INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING'):
        assert_hidden(camera, SMOOTHING)
