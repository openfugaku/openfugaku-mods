"""FOCUS STACKING after a FOCUS BKT series: with FOCUS BKT SETTING > FOCUS STACKING ON, a series that took every frame or
stopped at infinity is stacked right after its last shot and the stack shown; one the camera stopped early is refused
with stock's CANNOT EXECUTE; half-press or DISP/BACK cancels a stack and returns to shooting with no new file. The
emulator has no lens for FOCUS BKT to step, so focus-stacking-probe marks the shots and ends the series as FOCUS BKT
does. A shot that cannot be aligned is left out; if none can, the last one is mixed in as it is and the stack says
CAMERA MOVED; a stack that fails says STACK NOT SAVED until a key."""
import io
import json
import struct

import numpy as np

from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import commit_menu_choice
from tools.walkthroughs.menu_labels import open_value, select_reference
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.photos import PhotoInventory

from .stack import (ALIAS, CORE1_STALLED, DONE, HEIGHT, LIVE, MIXED, MOVED, PROBE_DONE, RUNNING, SHOTS, STACKED, STARTED,
                    WIDTH, scenes, status)
from tools.walkthroughs import saved_settings

SETTINGS = 'FUJIMOD/SETTINGS.JSN'
COMPLETE, LIMIT, INTERRUPTED = 0, 1, 2      # enum FM_PictureSeriesEnd
FIT_COUNT = 32                              # counts[FIT] in focus_stacking_status
SKIPPED, UNALIGNED = 76, 80                 # in focus_stacking_status
CANCELED = 13                               # focus_stacking.c
OPENING, RESIZING = 1, 2                    # after_bkt.c
OFF, ON = 0, 1


def stacking(enabled):
    # The walkthroughs reach SHOOT WITHOUT LENS through stock's menu tree.
    return card_files({SETTINGS: json.dumps({'menu': {'style': 'stock'}, 'focus_bkt': {'enabled': True},
                                             'focus_stacking': {'enabled': enabled}}).encode('ascii')})


def elsewhere():
    """A shot of another scene, as when the camera moved between shots: it cannot be aligned with the others."""
    rows, columns = np.indices((HEIGHT // 8, WIDTH // 8))
    texture = 80 + 90 * ((rows // 37 + columns // 23) % 2) + np.random.default_rng(2).integers(0, 70, rows.shape)
    return Image.fromarray(texture.astype(np.uint8)).resize((WIDTH, HEIGHT), Image.Resampling.BICUBIC).convert('RGB')


def shoot_series(camera, guide, reason, drop_shown=0, frames=2, prepare=True, moved=()):
    """A series of `frames` shots, ended for `reason`: near ones, each a pixel off the one before as on a camera held by
    hand, then a far one; with `drop_shown`, stock's answer to PLAY never reaches the mods; the shots numbered in `moved`
    are of another scene. Returns the SD card's photos from before it and the inventory. Without `prepare`, SHOOT WITHOUT
    LENS is already on from a series before."""
    if prepare:
        camera.prepare_still_capture()
    inventory = PhotoInventory(camera.board, camera.photo_store)
    before = inventory.poll(strict=True)
    camera.board.write_memory(camera.symbols['focus_stacking_probe'] & ~ALIAS, struct.pack('<I', PROBE_DONE), 0)
    camera.board.write_memory(camera.symbols['focus_stacking_probe_series'] & ~ALIAS,
                              struct.pack('<IIII', 1, frames, reason, drop_shown), 0)
    near, far = scenes()
    with guide.step('Shoot a near and a far shot as a series' if frames == 2 else f'Shoot {frames} shots held by hand as a series, the far one last'):
        for shot in range(frames - 1):
            held = np.asarray(elsewhere()) if shot in moved else np.roll(np.asarray(near), shot % 3 - 1 if frames > 2 else 0, axis=1)
            camera.set_scene_rgb(WIDTH, HEIGHT, held.tobytes())
            camera.take_photo()
        camera.set_scene_rgb(WIDTH, HEIGHT, far.tobytes())
        # take_photo expects exactly the shot's file; stacking starts once it is saved.
        stage = camera._shutter_stages()
        with camera.guide.action(), camera._input():
            for name in ('half_press', 'full_press', 'released'):
                stage(name)
    camera.wait_until(lambda: len(inventory.poll().keys() - before.keys()) >= frames, 'every shot on the SD card', seconds=30,
                      track_frames=False, max_run_instructions=300_000,
                      ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
    return before, inventory


def new_files(inventory, before, strict=True):
    return sorted(inventory.poll(strict=strict).keys() - before.keys())


def auto_runs(camera):
    return camera.word(camera.symbols['FocusStacking_autoRuns'])


def shown(camera):
    return camera._bound_photo()[0].replace('\\', '/').rsplit('/', 1)[-1]


def in_shooting(camera):
    return camera._shooting_return_ready()


def title(camera):
    """The FOCUS STACKING band's text as last drawn (processing.c)."""
    return bytes(camera.board.read_memory(camera.symbols['FocusStacking_title'], 32, 0)).split(b'\0', 1)[0].decode()


def band_shown(frame):
    """Stock's STORING band across the top of the screen: dark, with light text, over a lighter picture."""
    frame = frame.convert('L')
    scale = frame.height / 480
    band = frame.crop((0, int(30 * scale), frame.width, int(66 * scale)))
    below = frame.crop((0, int(80 * scale), frame.width, frame.height))
    histogram = band.histogram()
    return sum(histogram[:40]) > 0.8 * band.width * band.height and sum(histogram[150:]) and below.getextrema()[1] >= 40


BLOCK_PLACES = ((0, 0), (13, 0), (25, 0), (25, 11), (25, 22), (13, 22), (0, 22), (0, 11))   # processing.c
COLOR_GRAYS = (25, 55, 60, 80, 100, 140, 160, 170)
PREVIEW_WIDTH, PREVIEW_HEIGHT = 360, 240
BLOCK_STEP_TICKS = 12_000_000 * 15 // 100  # longer than a step of 125 ms
SETTLE_TICKS = 12_000_000 * 12 // 10


def busy_frame(frame):
    """The frame of stock's busy blocks the screen shows in its middle, or None (processing.c)."""
    frame = frame.convert('L')
    scale = frame.width / 720, frame.height / 480
    grays = [frame.getpixel((int((348 + x) * scale[0]), int((229 + y) * scale[1]))) for x, y in BLOCK_PLACES]
    return next((step for step in range(8)
                 if all(abs(gray - COLOR_GRAYS[(8 - place + step) % 8]) <= 8 for place, gray in enumerate(grays))), None)


def preview(camera):
    """The stack so far as the screen shows it under the band, or None when no stack is made."""
    address = camera.word(camera.symbols['FocusStacking_preview'])
    if not address:
        return None
    words = np.frombuffer(bytes(camera.board.read_memory(address, PREVIEW_WIDTH * PREVIEW_HEIGHT * 4, 0)), '<u4')
    return np.stack([(words >> shift) & 255 for shift in (24, 16, 8)], -1).reshape(PREVIEW_HEIGHT, PREVIEW_WIDTH, 3).astype(np.uint8)


def previews(camera):
    return camera.word(camera.symbols['FocusStacking_previewRevision'])


def stacked(camera, guide, reason, runs=1, back=False, frames=2, during=None, prepare=True, drop_shown=0):
    """With `back`, DISP/BACK leaves the shown stack, else a half-press; `during` runs while the blocks turn."""
    drawn_before = previews(camera)
    before, inventory = shoot_series(camera, guide, reason, frames=frames, prepare=prepare, drop_shown=drop_shown)
    with guide.step("FOCUS STACKING with the shots mixed in, the stack so far and stock's busy blocks show while the series is stacked"):
        camera.wait_until(lambda: auto_runs(camera) == runs, 'RESIZE started on the last shot', seconds=30)
        drawing = tuple(f'FOCUS STACKING {done}/{frames}' for done in range(1, frames + 1))
        camera.wait_until(lambda: status(camera, 0) == RUNNING and title(camera) in drawing, f'FOCUS STACKING n/{frames} laid out', seconds=60, track_frames=False, max_run_instructions=300_000,
                          ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
        # The title is written when the band is laid out, a settled screen or more before the band is shown.
        for _ in range(4):
            frame = Image.open(io.BytesIO(camera.capture().png()))
            if band_shown(frame):
                break
        frame.save(camera.output / 'processing.png')
        assert band_shown(frame), 'no FOCUS STACKING band on the screen'
        # The blocks turn: two screens a step apart show different frames of stock's turn.
        later = camera.board.virtual_ticks + BLOCK_STEP_TICKS
        camera.wait_until(lambda: camera.board.virtual_ticks >= later, 'a step of the busy blocks', seconds=2,
                          track_frames=False, until_tick=later)
        turned = {busy_frame(frame), busy_frame(Image.open(io.BytesIO(camera.capture().png())))}
        assert None not in turned and len(turned) > 1, f"stock's busy blocks do not turn: {turned}"
        if during:
            during()
        # The farthest shot is the first preview, once its sharpness is measured.
        camera.wait_until(lambda: previews(camera) > drawn_before, 'the first preview', seconds=60, track_frames=False,
                          max_run_instructions=300_000, ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
        shown_preview = preview(camera)
        assert shown_preview is not None, 'no preview of the stack'
        below_band = slice(40, PREVIEW_HEIGHT)
        for _ in range(4):
            frame = Image.open(io.BytesIO(camera.capture().png()))
            screen = np.asarray(frame.convert('RGB').resize((PREVIEW_WIDTH, PREVIEW_HEIGHT), Image.BOX), dtype=float)
            difference = np.abs(screen[below_band] - shown_preview[below_band]).mean()
            if difference < 8:
                break
        frame.save(camera.output / 'preview.png')
        Image.fromarray(shown_preview).save(camera.output / 'preview-memory.png')
        assert difference < 8, f'the screen differs from the preview by {difference:.1f} levels'
    with guide.step('The series is stacked and the stack shown'):
        last, bar = [], set()

        def saved():
            bar.add(camera.word(camera.symbols['FocusStacking_barSteps']))
            if not last and previews(camera) - drawn_before >= frames:
                last.append(preview(camera))  # every shot mixed in
            return len(new_files(inventory, before, False)) == frames + 1
        camera.wait_until(saved, 'the stack on the SD card', seconds=90 * frames,
                          track_frames=False, max_run_instructions=300_000,
                          ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
        assert (status(camera, 0), status(camera, SHOTS), status(camera, MIXED)) == (STACKED, frames - 1, frames - 1)
        stack = new_files(inventory, before)[-1]
        picture = Image.open(io.BytesIO(camera.card_file(stack)))
        assert picture.size == (WIDTH, HEIGHT)
        assert last and last[0] is not None, 'no preview of the whole stack'
        # The bar moves within a shot, as it is fitted and aligned (processing.c), not only once it is mixed in.
        assert any(steps % 3 for steps in bar), f'the bar moved only with whole shots: {sorted(bar)}'
        # The preview samples two rows of a pair of pixels for each of its own (processing.c).
        rows = (np.arange(PREVIEW_HEIGHT) * 2 + 1) * HEIGHT // (PREVIEW_HEIGHT * 2)
        columns = (np.arange(PREVIEW_WIDTH) * 2 + 1) * WIDTH // (PREVIEW_WIDTH * 2) & ~1
        rgb = np.asarray(picture.convert('RGB'), dtype=float)
        reduced = sum(rgb[rows[:, None] + down, columns[None, :] + across] for down in (0, 1) for across in (0, 1)) / 4
        difference = np.abs(reduced - last[0]).mean()
        assert difference < 6, f'the last preview differs from the saved stack by {difference:.1f} levels'
        assert previews(camera) - drawn_before == frames
        assert preview(camera) is None
        camera.wait_until(lambda: shown(camera) == stack.rsplit('/', 1)[-1], 'the stack shown', seconds=15)
    shown_png = camera.capture().png()
    (camera.output / 'stack-shown.png').write_bytes(shown_png)
    assert not band_shown(Image.open(io.BytesIO(shown_png))), 'the FOCUS STACKING band stayed'
    with guide.step(f'{"DISP/BACK" if back else "Half-press"} to go back to shooting'):
        if back:
            camera.press('back', capture=False)
        else:
            camera.half_press_shutter()
        camera.wait_until(lambda: in_shooting(camera), 'REC after the stack', seconds=15)
    if back:
        (camera.output / 'rec.png').write_bytes(camera.capture().png())


@stacking(True)
@still_capture_inputs
@walkthrough('A FOCUS BKT series that took every frame is stacked and shown; DISP/BACK goes back to shooting')
def every_frame(camera, guide):
    stacked(camera, guide, COMPLETE, back=True)


@stacking(True)
@still_capture_inputs
@walkthrough('A FOCUS BKT series held by hand is stacked and shown')
def hand_held(camera, guide):
    # The shots move, so each is warped onto the farthest one on both cores, as on the camera in combined-17.
    stacked(camera, guide, COMPLETE, frames=3)
    moved, = struct.unpack('<f', camera.board.read_memory(camera.symbols['focus_stacking_status'] + MOVED, 4, 0))
    assert moved >= 0.25, moved  # WARP_PIXELS: the last shot was warped


@stacking(True)
@still_capture_inputs
@walkthrough('A FOCUS BKT series is stacked and shown when playback last showed photo information')
def information_page(camera, guide):
    # Stock remembers the playback page; on the camera (kit 128 run B) PLAY then opened the page and the stack never
    # started.
    camera.prepare_still_capture()
    photo = camera.take_photo()
    with guide.step('Show photo information in playback, then go back to shooting'):
        camera.enter_playback(photo)
        camera.show_photo_information()
        camera.half_press_shutter()
        camera.wait_until(lambda: in_shooting(camera), 'REC after playback', seconds=15)
    stacked(camera, guide, COMPLETE, back=True, prepare=False)


@stacking(True)
@still_capture_inputs
@walkthrough('The next FOCUS BKT series is stacked and shown too, again from photo information', start_from=information_page)
def information_page_next(camera, guide):
    # On the camera the series after a stack made from photo information never opened (kit 130 run S).
    stacked(camera, guide, COMPLETE, runs=2, back=True, prepare=False)


@stacking(True)
@still_capture_inputs
@walkthrough('A FOCUS BKT series that stopped at infinity is stacked and shown')
def infinity(camera, guide):
    stacked(camera, guide, LIMIT)


@stacking(True)
@still_capture_inputs
@walkthrough('A FOCUS BKT series the camera stopped early is refused')
def interrupted(camera, guide):
    before, inventory = shoot_series(camera, guide, INTERRUPTED)
    with guide.step('CANNOT EXECUTE, and no new file'):
        camera.wait_until(lambda: auto_runs(camera) == 1, 'RESIZE started on the last shot', seconds=30)
        camera.wait_until(lambda: all(task['status'] == 0x12 for task in camera.render_probe()['tasks'].values()),
                          'RESIZE ended', seconds=15)
        assert status(camera, 0) == 0  # nothing was stacked
        assert len(new_files(inventory, before)) == 2
    (camera.output / 'refused.png').write_bytes(camera.capture().png())


@stacking(True)
@still_capture_inputs
@walkthrough('A series whose last shot PLAY never answers is stacked once playback shows that shot')
def unopened(camera, guide):
    # On the camera stock skipped this answer when another UI event came in while PLAY opened (kit 111 round 5), and
    # combined-27 runs 1 and 3 gave up with playback on the last shot.
    stacked(camera, guide, COMPLETE, drop_shown=1)
    assert camera.word(camera.symbols['FocusStacking_unanswered']) == 1
    assert camera.word(camera.symbols['FocusStacking_unopened']) == 0


@stacking(True)
@still_capture_inputs
@walkthrough('A series whose RESIZE is never asked for goes back to shooting with no new file, the keys held until then')
def resize_unanswered(camera, guide):
    # On the camera (kit 128 run B) the flow stayed at RESIZING for 35 minutes, and no key or USB restart reached it.
    before, inventory = shoot_series(camera, guide, COMPLETE, drop_shown=2)
    files = [camera.card_file(path) for path in new_files(inventory, before)]
    with guide.step('DISP/BACK while it waits for RESIZE, then back to shooting'):
        camera.wait_until(lambda: camera.word(camera.symbols['FocusStacking_auto']) == RESIZING, 'waiting for RESIZE',
                          seconds=15)
        camera.press('back', capture=False)
        assert camera.word(camera.symbols['FocusStacking_auto']) == RESIZING, 'DISP/BACK reached stock while it waited'
        camera.wait_until(lambda: in_shooting(camera), 'REC after the flow gave up', seconds=60, track_frames=False,
                          max_run_instructions=300_000, ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
    assert camera.word(camera.symbols['FocusStacking_unopened']) == 1 and auto_runs(camera) == 0 and status(camera, 0) == 0
    assert [camera.card_file(path) for path in new_files(inventory, before)] == files  # the shots kept, no stack
    (camera.output / 'unanswered.png').write_bytes(camera.capture().png())


def cancel(camera, guide, press, frames=2, ready=lambda: True):
    """Cancel by `press` once the stack runs and `ready` holds."""
    before, inventory = shoot_series(camera, guide, COMPLETE, frames=frames)
    files = [camera.card_file(path) for path in new_files(inventory, before)]
    camera.wait_until(lambda: status(camera, 0) == RUNNING and ready(), 'stacking', seconds=60,
                      track_frames=False, max_run_instructions=300_000)
    with guide.step('Cancel while it stacks'):
        press()
        camera.wait_until(lambda: in_shooting(camera), 'REC after the cancel', seconds=60, track_frames=False,
                          max_run_instructions=300_000, ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
    assert status(camera, 0) == CANCELED
    assert [camera.card_file(path) for path in new_files(inventory, before)] == files  # the shots kept, no stack


def notice(camera, guide, text, inventory, before, files):
    """`text` stays on the screen until a key, then the camera goes back to shooting with only the shots saved."""
    with guide.step(f'{text} stays until a key'):
        camera.wait_until(lambda: title(camera) == text, text, seconds=30)
        later = camera.board.virtual_ticks + 3 * SETTLE_TICKS
        camera.wait_until(lambda: camera.board.virtual_ticks >= later, 'a while', seconds=10, track_frames=False,
                          until_tick=later)
        frame = camera.capture().png()
        (camera.output / 'notice.png').write_bytes(frame)
        assert title(camera) == text and not in_shooting(camera)
        assert band_shown(Image.open(io.BytesIO(frame))), f'{text} is not on the screen'
        assert [camera.card_file(path) for path in new_files(inventory, before)] == files
    with guide.step('DISP/BACK goes back to shooting'):
        camera.press('back', capture=False)
        camera.wait_until(lambda: in_shooting(camera), 'REC after the notice', seconds=15)
    assert [camera.card_file(path) for path in new_files(inventory, before)] == files


@stacking(True)
@still_capture_inputs
@walkthrough('A shot that moved is left out: the others are stacked, and the shown stack says so')
def skipped_shot(camera, guide):
    # Kit 136 A1: the nearest shot had moved, and the camera ended with no stack and nothing on the screen.
    before, inventory = shoot_series(camera, guide, COMPLETE, frames=3, moved=(0,))
    shown_stack(camera, guide, inventory, before, '1 FRAME SKIPPED', (1, 1, 0))


def shown_stack(camera, guide, inventory, before, text, mixed):
    """The stack is saved and shown with `text` until DISP/BACK; `mixed`: the shots mixed in, skipped and unaligned."""
    shots = new_files(inventory, before)
    with guide.step(f'The stack is saved and shown, with {text}'):
        camera.wait_until(lambda: status(camera, 0) not in (0, RUNNING), 'the stack ended', seconds=180, track_frames=False,
                          max_run_instructions=300_000, ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
        assert status(camera, 0) == STACKED
        assert (status(camera, MIXED), status(camera, SKIPPED), status(camera, UNALIGNED)) == mixed
        camera.wait_until(lambda: len(new_files(inventory, before, strict=False)) > len(shots), 'the stack saved', seconds=30)
        stack, = sorted(set(new_files(inventory, before)) - set(shots))
        camera.wait_until(lambda: shown(camera) == stack.rsplit('/', 1)[-1], 'the stack shown', seconds=15)
        camera.wait_until(lambda: title(camera) == text, text, seconds=15)
        frame = camera.capture().png()
        (camera.output / 'shown.png').write_bytes(frame)
        assert band_shown(Image.open(io.BytesIO(frame))), f'{text} is not on the screen'
    with guide.step('DISP/BACK goes back to shooting'):
        camera.press('back', capture=False)
        camera.wait_until(lambda: in_shooting(camera), 'REC after the stack', seconds=15)


@stacking(True)
@still_capture_inputs
@walkthrough('A series whose shots cannot be aligned is stacked as they are, and the shown stack says CAMERA MOVED')
def camera_moved(camera, guide):
    before, inventory = shoot_series(camera, guide, COMPLETE, frames=3, moved=(0, 1))
    shown_stack(camera, guide, inventory, before, 'CAMERA MOVED', (1, 1, 1))


@stacking(True)
@still_capture_inputs
@walkthrough('A stack that fails says STACK NOT SAVED until a key, with no new file')
def failed(camera, guide):
    # On the camera a CORE1_STALLED stack stayed in a black playback (combined-17).
    before, inventory = shoot_series(camera, guide, COMPLETE)
    files = [camera.card_file(path) for path in new_files(inventory, before)]
    core1, stopped = camera.symbols['FM_CoreRows_core1'], []

    def stop():
        live, started, done = (camera.word(core1 + offset) for offset in (LIVE, STARTED, DONE))
        if not stopped and live and live == started != done:    # core 1 is at work: cancel it behind CPU0's back
            camera.board.write_memory(core1 & ~ALIAS, bytes(4), 0)
            stopped.append(live)
        return status(camera, 0) not in (0, RUNNING)
    with guide.step('Core 1 stops while it helps to stack'):
        camera.wait_until(stop, 'the stack ended', seconds=180, track_frames=False, max_run_instructions=300_000,
                          ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
        assert stopped and status(camera, 0) == CORE1_STALLED
    notice(camera, guide, 'STACK NOT SAVED', inventory, before, files)


@stacking(True)
@still_capture_inputs
@walkthrough('DISP/BACK cancels a stack and goes back to shooting')
def back_cancels(camera, guide):
    cancel(camera, guide, lambda: camera.press('back', capture=False))


@stacking(True)
@still_capture_inputs
@walkthrough('DISP/BACK while the last shot is mixed in cancels the stack and goes back to shooting')
def back_last_shot(camera, guide):
    # The stack looked for DISP/BACK only before each shot, so pressed during the last one it saved the stack anyway.
    fitted = []

    def last_fitted():
        # Once the first shot is mixed in, wait for the last one's fit to end: it is then aligned and mapped.
        if not fitted:
            if status(camera, MIXED) >= 1:
                fitted.append(status(camera, FIT_COUNT))
            return False
        return status(camera, FIT_COUNT) != fitted[0]
    cancel(camera, guide, lambda: camera.press('back', capture=False), frames=3, ready=last_fitted)
    assert status(camera, MIXED) == 1, 'the last shot was mixed in after DISP/BACK'


@stacking(True)
@still_capture_inputs
@walkthrough('A half-press while it stacks does nothing: the stack is saved and shown')
def half_press_held(camera, guide):
    # On the camera the series' end left shooting and playback usable while it stacked (kit 128 run B).
    def held():
        stage = camera._shutter_stages()
        with camera.guide.action(), camera._input():
            stage('half_press')
            stage('released')
        later = camera.board.virtual_ticks + 4 * BLOCK_STEP_TICKS
        camera.wait_until(lambda: camera.board.virtual_ticks >= later, 'after the half-press', seconds=2,
                          track_frames=False, until_tick=later)
        assert status(camera, 0) == RUNNING and not in_shooting(camera), 'the half-press left the stack'
        assert band_shown(Image.open(io.BytesIO(camera.capture().png()))), 'the band left after the half-press'
    stacked(camera, guide, COMPLETE, back=True, during=held)


@stacking(True)
@still_capture_inputs
@walkthrough('Keys and DISP/BACK while playback opens the last shot are held: the band shows, then shooting with no stack')
def held_while_opening(camera, guide):
    # Stock's answer to PLAY is withheld, so the flow stays at opening the last shot for OPEN_MS (R110).
    before, inventory = shoot_series(camera, guide, COMPLETE, drop_shown=1)
    files = [camera.card_file(path) for path in new_files(inventory, before)]
    with guide.step('DISP/BACK while playback opens the last shot'):
        stage = camera.word(camera.symbols['FocusStacking_auto'])
        assert stage == OPENING, f'the flow is at {stage}, not opening the last shot'
        camera.press('back', capture=False)
        frame = Image.open(io.BytesIO(camera.capture().png()))
        frame.save(camera.output / 'opening.png')
        assert band_shown(frame) and busy_frame(frame) is not None, 'no band and busy blocks while it opens'
        assert camera.word(camera.symbols['FocusStacking_auto']) == OPENING, 'DISP/BACK reached stock while it opened'
        camera.wait_until(lambda: in_shooting(camera), 'REC after the flow gave up', seconds=60, track_frames=False,
                          max_run_instructions=300_000, ignored_devices=(camera.board.native_storage_nodes['sd-host'],))
    # Playback shows the last shot, so RESIZE is asked for anyway, and DISP/BACK cancels it as it starts.
    assert (auto_runs(camera), status(camera, 0)) == (1, CANCELED), (auto_runs(camera), status(camera, 0))
    assert [camera.card_file(path) for path in new_files(inventory, before)] == files  # the shots kept, no stack


@stacking(True)
@still_capture_inputs
@walkthrough('After a canceled stack, the next FOCUS BKT series is stacked without the shots before it')
def next_series(camera, guide):
    cancel(camera, guide, lambda: camera.press('back', capture=False))
    stacked(camera, guide, COMPLETE, runs=2, prepare=False)


@stacking(False)
@still_capture_inputs
@walkthrough('With FOCUS STACKING OFF a FOCUS BKT series stays as it is')
def off(camera, guide):
    before, inventory = shoot_series(camera, guide, COMPLETE)
    with guide.step('No stack, still shooting'):
        assert auto_runs(camera) == 0 and status(camera, 0) == 0
        assert len(new_files(inventory, before)) == 2
        # The last file is on the SD card about a tenth of a second before stock closes the shot's request. A camera that
        # does not come back within a second has stalled.
        camera.wait_until(lambda: in_shooting(camera), 'shooting after the series', seconds=1, track_frames=False)


@stacking(False)
@still_capture_inputs
@walkthrough('Choose FOCUS BKT SETTING > FOCUS STACKING ON and OFF')
def row(camera, guide):
    camera.prepare_still_capture()
    # X-Processor Pro lists the setting by its own menu record.
    item = ref(menu=next(name for name in ('focus_stacking_enabled_item', 'focus_stacking_item')
                         if name in camera.symbols))
    for value, label in ((ON, 'ON'), (OFF, 'OFF')):
        camera.return_to_shooting()
        with guide.step(t'Choose {item.path()}'):
            row = select_reference(camera, item)
        open_value(camera, item, row=row)
        with guide.step(f'Choose {label}'):
            select_value(camera, value)
        commit_menu_choice(camera)
        assert camera.word(camera.symbols['FM_focusStacking_enabled']) == value
        camera.return_to_shooting()  # settings save once no menu is open

        def saved():
            document = saved_settings.saved(camera)
            if not isinstance(document, dict):
                return False
            return document.get('focus_stacking', {}).get('enabled', False) == bool(value)
        camera.wait_until(saved, f'{SETTINGS} focus_stacking.enabled = {bool(value)}', seconds=15)
    camera.return_to_shooting()

