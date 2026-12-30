"""The X70's effect arena across a change of stock's recording resource set.

On the X70 the arena is one main JPEG slot (group 0x22) leased from stock's
recording resources, and a burst keeps it for the next frame. ADVANCED FILTER
and MOTION PANORAMA in DRIVE select another resource set without leaving REC:
stock deletes and recreates every group's semaphore and clears its reservation
rows, but keeps the object records. It reports an error for a slot still held
then (seen on main 3bec1c839557), and the slot's release is refused under
another set, so its record stays until the camera leaves playback. The arena
must be returned before the set changes."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.drive import choose_focal_drive, hold_burst, select_burst_drive, select_single_drive
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus

MAIN_JPEG_GROUP = 0x22
RECORDS, RECORD_BYTES = 512, 44
LEASED = -1                     # the frame number of a record no picture owns
ADVANCED_FILTER, MOTION_PANORAMA = 13, 15 << 16


def slot_leases(camera):
    """Main JPEG slots held outside a picture: (slot, address) of each record."""
    leases = []
    for index in range(RECORDS):
        data = camera.board.read_memory(camera.symbols['record_group_object_records'] + index * RECORD_BYTES,
                                        RECORD_BYTES, 0)
        frame, _, group, _, slot, _, _, address = struct.unpack_from('<hHIIhHII', data)
        if not frame:
            break
        if frame == LEASED and group == MAIN_JPEG_GROUP:
            leases.append((slot, address & 0x3fffffff))
    return leases


def resource_set(camera):
    return camera.word(camera.symbols['record_object_group_state'])


def held(camera):
    return camera.word(camera.symbols['x70_effect_arena'])


def _change_after_burst(key, label):
    @needs_built('film-grain', 'lib-effect-arena/x70-110')
    @still_capture_inputs
    @walkthrough(f'Choose {label} in DRIVE after a burst with GRAIN EFFECT')
    def change(camera, guide):
        manual_focus(camera, guide)
        camera.prepare_still_capture()
        apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
        camera.return_to_shooting()
        select_burst_drive(camera, guide)
        hold_burst(camera, guide, 3)
        before = resource_set(camera)
        report = guide.report['resource_set'] = dict(burst=dict(
            set=before, arena=hex(held(camera)), leases=slot_leases(camera)))
        with guide.step('The burst keeps the arena for its next frame'):
            assert slot_leases(camera) == [(slot, held(camera)) for slot, _ in slot_leases(camera)] != [], report
        with guide.step(f'Choose {label}'):
            choose_focal_drive(camera, key, lambda: resource_set(camera) != before, label)
            camera.return_to_shooting()
        report['changed'] = dict(set=resource_set(camera), arena=hex(held(camera)), leases=slot_leases(camera))
        with guide.step('The arena went back before the resource set changed'):
            assert not held(camera) and not slot_leases(camera), report
        select_single_drive(camera, guide)
        failed = camera.word(camera.symbols['x70_effect_arena_failed'])
        with guide.step('Take a photograph with GRAIN EFFECT'):
            camera.take_photo()
        report['single'] = dict(set=resource_set(camera), arena=hex(held(camera)), leases=slot_leases(camera))
        assert camera.word(camera.symbols['x70_effect_arena_failed']) == failed, report
        assert not held(camera) and not slot_leases(camera), report
    change.walkthrough_factory = True
    return change


advanced_filter = _change_after_burst(ADVANCED_FILTER, 'ADVANCED FILTER')
motion_panorama = _change_after_burst(MOTION_PANORAMA, 'MOTION PANORAMA')
