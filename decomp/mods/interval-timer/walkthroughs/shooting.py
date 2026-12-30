"""Interval shooting with NUMBER OF TIMES infinity keeps shooting past 999."""
import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import SETTINGS, card_files, settings_loaded, still_capture_inputs

from .number_of_times import INFINITY, observe, open_number_of_times

# Stock RAM that holds the profile images (TIMES, COUNT halfword pairs).
RAM = (0x00b00000, 0x00e00000)


def ram(camera):
    return np.frombuffer(bytes(camera.board.read_memory(RAM[0], RAM[1] - RAM[0], 0)), dtype='<u2')


def jpegs(camera):
    from tools.emulator.prepare.card import CardFiles
    card = CardFiles.for_board(camera.board)
    if card.state()['busy']:
        return None
    paths = []

    def visit(entries):
        for entry in entries:
            if entry['kind'] == 'directory':
                visit(entry['children'])
            elif entry['path'].upper().endswith('.JPG'):
                paths.append(entry['path'])
    visit(card.tree()['entries'])
    return len(paths)


# The run, not the editor, is under test; infinity covers Focalized UI's editor.
@card_files({SETTINGS: b'{"menu":{"style":"stock"}}'})
@still_capture_inputs
@walkthrough('Shoot past 999 frames with NUMBER OF TIMES infinity')
def past_999(camera, guide):
    # The menu style reads FUJIMOD until the card's SETTINGS.JSN applies.
    settings_loaded(camera, 'x70_menu_settings')
    camera.prepare_still_capture()
    writes, signs = observe(camera)
    before = ram(camera)
    open_number_of_times(camera, guide, 'NUMBER OF TIMES')
    for _ in range(998 - camera.menu()['cursor']):
        camera.press('down', navigation=True)
    camera.press('down', navigation=True)
    # INTERVAL 0h01m00s becomes 0h00m01s: seconds up, then minutes down.
    for key in ('left', 'up', 'left', 'down'):
        camera.press(key, navigation=True)
    with guide.step('Choose infinity and an INTERVAL of 1 second'):
        assert writes[-1] == INFINITY
    # The profile images' TIMES: the halfwords this choice changed from 1.
    times = np.nonzero((ram(camera) == INFINITY) & (before == 1))[0]
    camera.press('ok', navigation=True)
    with guide.step('START WAITING TIME'):
        pass
    from fujimod.emulator import registers
    labels = []
    label = camera.symbols['overlay_setting_pair_label'] & ~0x40000000
    for alias in (0, 0x40000000):
        camera._probes.setdefault(label + alias, []).append(lambda cpu: labels.append(cpu.reg_read(registers.R0)))
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    shot = jpegs(camera)
    camera.press('ok', capture=False)
    camera.wait_until(lambda: (jpegs(camera) or 0) > shot, 'the first interval frame', seconds=10, track_frames=False)
    # Each profile image holds COUNT after TIMES; the run counts one frame.
    words = ram(camera)
    counts = [RAM[0] + 2 * int(at) + 2 for at in times if words[at] == INFINITY and words[at + 1] == 1]
    assert counts, 'no TIMES/COUNT pair counts the first frame'
    with guide.fixture('The run has already taken 998 frames'):
        for address in counts:
            camera.board.write_memory(address, (998).to_bytes(2, 'little'), 0)

    def count():
        return int.from_bytes(bytes(camera.board.read_memory(counts[0], 2, 0)), 'little')
    seen = []
    camera.wait_until(lambda: (seen.append(count()) or 1001 in seen), 'frames 999 to 1001', seconds=20, track_frames=False)
    # Frame 1001's JPEG is written after its count.
    camera.wait_until(lambda: (jpegs(camera) or 0) >= shot + 4, 'the JPEG of frame 1001', seconds=10, track_frames=False)
    with guide.step('Shooting continues past 999'):
        assert {999, 1000, 1001} <= set(seen), sorted(set(seen))
        text = bytes(camera.board.read_memory(labels[-1], 8, 0)).split(b'\0')[0].decode()
        assert text == str(count()) or text == str(count() - 1), (text, count())


def start_run(camera, guide, writes, title, one_second=True):
    """From the editor's NUMBER OF TIMES, START, first setting INTERVAL 0h01m00s
    to 0h00m01s; wait for the first frame."""
    for key in ('left', 'up', 'left', 'down') if one_second else ():
        camera.press(key, navigation=True)
    with guide.step(title):
        pass
    camera.press('ok', navigation=True)
    shot = jpegs(camera)
    camera.press('ok', capture=False)
    camera.wait_until(lambda: (jpegs(camera) or 0) > shot, 'the first interval frame', seconds=10, track_frames=False)
    return shot


# The run, not the editor, is under test; infinity covers Focalized UI's editor.
@card_files({SETTINGS: b'{"menu":{"style":"stock"}}'})
@still_capture_inputs
@walkthrough('Hiding infinity leaves a stock 999-frame run')
def hidden_run(camera, guide):
    from tools.walkthroughs.framing.outcomes import apply_menu_choice
    from .number_of_times import FEATURE_KEY
    settings_loaded(camera, 'x70_menu_settings')
    camera.prepare_still_capture()
    writes, signs = observe(camera)
    before = ram(camera)
    open_number_of_times(camera, guide, 'NUMBER OF TIMES')
    for _ in range(998 - camera.menu()['cursor']):
        camera.press('down', navigation=True)
    camera.press('down', navigation=True)
    assert writes[-1] == INFINITY
    times = [RAM[0] + 2 * int(at) for at in np.nonzero((ram(camera) == INFINITY) & (before == 1))[0]]
    start_run(camera, guide, writes, 'Start an infinite run')
    # A profile image holds COUNT after TIMES and the run has counted one
    # frame; other halfwords that changed from 1 with the choice are not TIMES.
    words = ram(camera)
    times = [at for at in times
             if words[(at - RAM[0]) // 2] == INFINITY and words[(at - RAM[0]) // 2 + 1] == 1]
    assert times, 'no TIMES/COUNT pair counts the first frame'
    camera.press('ok', capture=False)
    camera.return_to_shooting()

    def stored():
        return [int.from_bytes(bytes(camera.board.read_memory(at, 2, 0)), 'little') for at in times]
    with guide.step('Cancel the run; infinity stays stored'):
        assert set(stored()) == {INFINITY}, stored()
    apply_menu_choice(camera, guide, f'fm_feature_row_{FEATURE_KEY}', 1, 'HIDE')
    camera.return_to_shooting()
    with guide.step('Hiding stores the stock 999'):
        assert set(stored()) == {999}, stored()
    open_number_of_times(camera, guide, 'NUMBER OF TIMES shows 999')
    assert camera.menu()['cursor'] == 0
    shot = start_run(camera, guide, writes, 'Start a 999-frame run', one_second=False)
    counts = [at + 2 for at in times]
    with guide.fixture('The run has already taken 997 frames'):
        for address in counts:
            camera.board.write_memory(address, (997).to_bytes(2, 'little'), 0)
    camera.wait_until(lambda: (jpegs(camera) or 0) >= shot + 3, 'frames 998 and 999', seconds=10, track_frames=False)
    try:
        camera.wait_until(lambda: (jpegs(camera) or 0) > shot + 3, 'a frame past 999', seconds=5, track_frames=False)
        extra = True
    except RuntimeError:
        extra = False
    with guide.step('The run ends after frame 999'):
        assert not extra, jpegs(camera) - shot
