"""The free-memory canary stays whole through each camera mode the emulator reaches.

These guides live with the EXR II provider, which owns the canary; lib/memory-guard
arms it in image builds.

Each guide boots the image, which arms lib/memory's canary at FM_BootBackground,
then watches every store into the fixed ranges and the image tail while one
mode runs. FujiMod's own code is excluded by its program counter, so what the
watch keeps is stock code or a device. A store that lands in a span the
provider holds free at the end, or a changed canary word, is a stranger
writing FujiMod's memory. Stores into lent blocks and the linked spill are
listed with their program counters but not failed: FujiMod hands those to
stock code and devices itself.

Not reached here: Wi-Fi (no EXR II Wi-Fi model), MOTION PANORAMA (no route) and
RAW CONVERSION (native RAW capture is verified for the X-E2 4.11 only).
"""
from contextlib import contextmanager
import json

from fujimod.walkthroughs import walkthrough
from tools import memory_guard
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import hdmi_inputs, movie_recording_inputs, still_capture_inputs
from tools.walkthroughs.movies import record_native_movie

FRAMES = 120

RECORD_LIMIT = 1 << 22


def _read(camera):
    return lambda address, size: bytes(camera.board.read_memory(address, size, 0))


def _inside(record, spans):
    low, high = record['physical'], record['physical'] + record['size']
    return any(start < high and low < end for start, end in spans)


@contextmanager
def guarded(camera, guide, mode):
    layout = memory_guard.Image.load(camera.inventory.build, camera.catalog.firmware_id)
    read = _read(camera)
    before = layout.check(read)
    with guide.step('The canary is armed and whole in REC'):
        assert before['guard']['armed'] == 1, before['guard']
        assert before['changed'] == 0, before['first_changed']
    watched = [*layout.ranges, *([layout.tail] if layout.tail else [])]
    native = camera.board.native
    native.memory_write_watch_begin(watched, limit=RECORD_LIMIT, exclude_pcs=[layout.linked[0]])
    failure = None
    try:
        yield
    except Exception as error:  # the mode's own failure; the canary evidence is still recorded
        failure = error
    finally:
        state = native.memory_watch_state()
        native.memory_watch_end()
    after = layout.check(read)
    gaps = layout.gaps([(int(s, 16), int(e, 16)) for s, e in after['leases']])
    records = state['records']
    strangers = [r for r in records if _inside(r, gaps)]
    owned = {}
    for record in records:
        if not _inside(record, gaps):
            key = record['source'] if record['pc'] is None else hex(record['pc'])
            low, high = record['physical'], record['physical'] + record['size']
            count, first, last = owned.get(key, (0, low, high))
            owned[key] = (count + 1, min(first, low), max(last, high))
    evidence = dict(
        before=before, after=after, records=len(records), strangers=strangers[:64],
        into_lent_or_linked={key: dict(stores=count, span=[hex(first), hex(last)])
                             for key, (count, first, last) in owned.items()}, violation=state['violation'],
        mode_failure=None if failure is None else repr(failure))
    guide.report.setdefault('memory_guard', {})[mode] = evidence
    # A failed guide keeps no report, so the evidence also goes beside it.
    (camera.output / 'memory-guard.json').write_text(json.dumps(evidence, indent=1, default=str))
    with guide.step(f'No stranger wrote free memory through {mode}'):
        assert not state['violation'], state['violation']
        assert not strangers, strangers[:8]
        assert after['changed'] == 0, after['first_changed']
        assert after['guard']['reserved_damaged'] == 0, after['guard']
    if failure is not None:
        raise failure


@needs_built('lib-memory-guard')
@still_capture_inputs
@walkthrough('Keep free memory whole through a still and its playback')
def still_playback(camera, guide):
    camera.set_focus_mode('mf')
    with guarded(camera, guide, 'still and playback'):
        photo = camera.take_photo()
        camera.enter_playback(photo)
        camera.half_press_shutter()
        camera.return_to_shooting()


@needs_built('lib-memory-guard')
@movie_recording_inputs
@walkthrough('Keep free memory whole through a movie recording')
def movie(camera, guide):
    camera.set_focus_mode('mf')
    with guarded(camera, guide, 'movie'):
        saved = record_native_movie(camera, guide, frames=FRAMES)
    guide.report['memory_guard_movie'] = dict(path=saved['path'], encoded_frames=saved['encoded_frames'])


@needs_built('lib-memory-guard', 'hdmi-rec')
@hdmi_inputs
@walkthrough('Keep free memory whole through HDMI output')
def hdmi(camera, guide):
    camera.set_focus_mode('mf')
    with guarded(camera, guide, 'HDMI'):
        camera.connect_hdmi()
        camera.check_hdmi(live=True)
