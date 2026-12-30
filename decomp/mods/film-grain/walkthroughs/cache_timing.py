"""GRAIN pass time with the L1 data-cache timing model, against the camera.

The model charges the line fills the pass's preloads (`pld`) do not hide. It
does not model instruction timing or the memory bandwidth the two cores share,
so it reads the pass below the camera. MODEL_MS is its prediction
for today's passes and CAMERA_MS the camera's SMALL
shots. A change to the pass's memory
traffic or to the model that moves the prediction outside TOLERANCE of
MODEL_MS, or above the camera, needs a new calibration there.
"""
from tools.walkthroughs.card_json import card_json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import data_cache_timing, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from .shooting_menu import SIZES

# Camera ms per size (STRONG), per firmware, X-E2S 1.11: SMALL's template, and LARGE's store in tiles
# (lib/grain/store.c), 7 of the 8 shots of 2026-12-24; the 8th read 505 ms, as single shots of every build do.
CAMERA_MS = {'xe2s-111': {'SMALL': (308.9, 318.0), 'LARGE': (313.5, 325.9)}}
# The model's ms for the tiled store, both sizes, with the plane maintained by line (no whole-cache walk). The camera's
# SMALL range is still the template's, which the store replaced: the store's own range is not measured yet.
MODEL_MS = {'xe2s-111': {'SMALL': 259.4, 'LARGE': 265.2}}
TOLERANCE = 0.05
TIMER_HZ = 3_000_000


@data_cache_timing
@still_capture_inputs
@walkthrough('Time the GRAIN pass against the model and the camera')
def grain_cache_timing(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
    native = camera.board.native
    shots = []
    for index, size in enumerate(SIZES[:2]):
        if index:
            apply_menu_choice(camera, guide, 'film_grain_size_item', index, size)
        camera.return_to_shooting()
        native.reset_data_cache_profiles()
        camera.take_photo()
        ms = camera.word('film_grain_last') * 1000 / TIMER_HZ
        # The native board answers JSON: one profile per processor, null for
        # a processor whose data cache is not timed.
        profiles = [profile for profile in card_json(native.data_cache_profiles()) if profile is not None]
        assert profiles, 'no processor has a timed data cache'
        fills = [profile['fills'] for profile in profiles]
        shots.append(dict(size=size, ms=round(ms, 1), fills=fills))
        camera.half_press_shutter()
    guide.report.setdefault('results', {})['grain_cache_timing'] = shots
    model, measured = MODEL_MS.get(camera.catalog.firmware_id), CAMERA_MS.get(camera.catalog.firmware_id)
    if model is None:
        return
    for shot in shots:
        predicted, (_, high) = model[shot['size']], measured[shot['size']]
        assert abs(shot['ms'] - predicted) <= predicted * TOLERANCE, (
            f"{shot['size']} GRAIN {shot['ms']} ms is outside the model's {predicted} ms ±{TOLERANCE:.0%}")
        assert shot['ms'] <= high, f"{shot['size']} GRAIN {shot['ms']} ms is above the camera's {high} ms"
