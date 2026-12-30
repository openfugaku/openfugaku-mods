"""Scene-content qualification at every shared shooting-view capture boundary."""
from tools.walkthroughs.card_json import card_json
from contextlib import contextmanager
from functools import lru_cache

import numpy as np
from PIL import Image, ImageChops


class MissingScene(AssertionError):
    """A displayed shooting state lacks its required sensor image."""


class DisplayTransition(MissingScene):
    """A recording sample arrived as stock retired the shooting plane."""


def exposed_scene(camera, frame, scanout):
    """Mask the graphics actually scanned out, including per-window opacity.

    Stock display bookkeeping can retire an OSD buffer before the hardware
    window changes. Video observes that hardware window's physical source.
    Screenshot completion is qualified separately by selected_memory_frame.
    """
    remaining = Image.new('L', (frame.width, frame.height), 255)
    for plane in scanout.get('graphics', []):
        if not plane.get('visible', True):
            continue
        width, height = plane.get('width', 0), plane.get('height', 0)
        stride = plane.get('stride_bytes', 0)
        if (plane.get('packing') == 'yycbcr' and 0 < width <= stride // 2 <= 4096
                and 0 < height <= 2160 and 0 <= plane.get('alpha_field', -1) <= 128):
            # A picture plane with one alpha for the whole window: the X-E2S
            # MULTIPLE EXPOSURE preview of the first frame over live view.
            window = Image.new('L', remaining.size, 255)
            window.paste(255 - 255 * plane['alpha_field'] // 128,
                         (*plane['origin'], plane['origin'][0] + width, plane['origin'][1] + height))
            remaining = ImageChops.multiply(remaining, window)
            continue
        if (plane.get('packing') != 'ABGR byte order, byte 0 straight alpha'
                or not 0 < width <= stride // 4 <= 4096 or not 0 < height <= 2160
                or stride % 4 or not 0 <= plane.get('alpha_field', -1) <= 128):
            raise MissingScene('Native graphics plane lacks supported alpha geometry')
        pixels = camera.board.native.physical_inspect(int(plane['source'], 0), stride * height)
        alpha = np.frombuffer(pixels, dtype=np.uint8).reshape(height, stride // 4, 4)[:, :width, 0]
        transparent = 255 - (alpha.astype(np.uint16) * plane['alpha_field'] // 128)
        window = Image.new('L', remaining.size, 255)
        window.paste(Image.fromarray(transparent.astype(np.uint8)), tuple(plane['origin']))
        remaining = ImageChops.multiply(remaining, window)
    exposed = np.asarray(remaining.resize((72, 48), Image.Resampling.BOX)) > 95
    exposed[:4] = exposed[-4:] = False
    exposed[:, :4] = exposed[:, -4:] = False
    return exposed


@lru_cache(maxsize=2)
def pixel_metrics(width, height, pixels, exposed):
    image = Image.frombytes('RGB', (width, height), pixels)
    rgb = np.asarray(image.resize((72,48), Image.Resampling.BOX))
    return scene_metrics(rgb, np.frombuffer(exposed, dtype=bool).reshape(48, 72))


def scene_metrics(rgb, exposed):
    """Measure visible scene pixels, including rejected frames for caching."""
    values = rgb[exposed].astype(float)
    lit = float((values.max(axis=1) > 16).mean())
    variation = float(values.std(axis=0).mean())
    return dict(lit_fraction=lit, spatial_std=variation, mean_level=float(values.mean()),
                exposed_fraction=float(exposed.mean()))


def require_scene(metrics):
    if metrics['lit_fraction'] <= .2:
        raise MissingScene(f'Shooting/live view has no sensor scene content: black image ({metrics})')
    if metrics['spatial_std'] <= 8:
        raise MissingScene(f'Shooting/live view has no sensor scene detail: flat image ({metrics})')
    return metrics


@contextmanager
def exposure_preview(camera):
    """Record shooting-view frames instead of requiring scene content.

    An exposure preview at a fast manual shutter speed is genuinely dark. The
    guide must then assert that the preview tracks the exposure it selected.
    Only a connected physical sensor qualifies: a missing sensor input would
    also be dark, and stays refused.
    """
    if not camera.board._sensor_inputs:
        raise MissingScene('Exposure preview requires a connected physical sensor')
    frames = []
    previous = getattr(camera, '_exposure_preview', None)
    camera._exposure_preview = frames
    try:
        yield frames
    finally:
        camera._exposure_preview = previous


def _exposure_note(camera):
    """The physical exposure at a rejected frame: a settled exposure means the
    sensor image really is dark, a one-line exposure means auto exposure never
    ramped."""
    try:
        live = card_json(camera.board.native.frame_state('live_frames'))
        exposure = (live.get('physical_exposure') or {}).get('exposure') or {}
        return f", exposure {exposure.get('seconds')} s, frames {live.get('frames')}"
    except Exception:
        return ''


def check_scene(camera, frame, *, boundary):
    """Require visible scene pixels when the body reports a live-view state.

    Menu state and OSD alpha decide applicability, never frame brightness.
    Native RGB is checked before it reaches either screenshots or the recorder.
    """
    state = camera.live_view_state()
    if state is None:
        return None
    scanout = card_json(frame.state)
    exposed = exposed_scene(camera, frame, scanout)
    if exposed.mean() < .05:
        return None  # An opaque stock menu or information panel covers the scene.
    from emulator.scanout import main_plane_state
    if not main_plane_state(scanout) or scanout.get('declared_backdrop_used'):
        if boundary == 'recording':
            pending_playback = getattr(camera, 'playback_transition_pending', None)
            if pending_playback is not None and pending_playback():
                raise DisplayTransition('Playback is pending after the shooting plane retired')
            capture_started = getattr(camera, 'still_capture_in_progress', None)
            if capture_started is not None and capture_started(state.get('page_name', '')):
                raise DisplayTransition('The shooting plane retired during native still acquisition')
        raise MissingScene(f'Shooting/live view has no native sensor image plane: {state}')
    metrics = pixel_metrics(frame.width, frame.height, frame.pixels(), exposed.tobytes())
    preview = getattr(camera, '_exposure_preview', None)
    if preview is not None:
        preview.append(dict(metrics, boundary=boundary))
    else:
        try:
            metrics = require_scene(metrics)
        except MissingScene as error:
            raise MissingScene(f'{error}; {boundary}, {state}{_exposure_note(camera)}') from error
    guide = camera.guide
    if guide is not None:
        summary = guide.report.setdefault('scene_validation', dict(version=1, frames=0, captures=0))
        summary['frames' if boundary == 'recording' else 'captures'] += 1
        summary['min_lit_fraction'] = min(summary.get('min_lit_fraction', 1), metrics['lit_fraction'])
        summary['min_spatial_std'] = min(summary.get('min_spatial_std', float('inf')), metrics['spatial_std'])
    return dict(state=state, **metrics)


def wait_for_scene(camera, ready, *, deadline=None, allow_current_osd_composition=False):
    """Wait for a completed stock OSD and detail in the supplied sensor scene."""
    from .display import selected_memory_frame, memory_frame_tracker
    from .framing.memory import main_frame_bytes
    from .waits import wait_until
    finished = memory_frame_tracker(camera)
    rejection = None
    rejected_raster = None
    def presented():
        nonlocal rejection, rejected_raster
        # A completed OSD can still cover stale sensor pixels. Wait on the
        # main raster until it changes before rechecking that same evidence.
        if rejection is not None and main_frame_bytes(camera) == rejected_raster:
            return False
        camera.check(dict(failure=camera.board.failure,
                          execution_error=camera.session.execution_error))
        if not ready() or camera.session.state_reader(camera.board).get('rec_initialization_idle') is not True:
            return False
        try:
            return selected_memory_frame(
                camera, finished,
                allow_current_osd_composition=allow_current_osd_composition) is not None
        except MissingScene as error:
            rejection = error
            rejected_raster = main_frame_bytes(camera)
            return False
    try:
        # This wait qualifies the first frame of the scene. Intermediate
        # scanouts may still be blank while the sensor resumes after power-on.
        wait_until(camera, presented, 'visible sensor scene and stock REC OSD after scene preparation',
                   instruction_limit=camera.render_budget, deadline=deadline, track_frames=False,
                   sample_recording=False)
    except TimeoutError:
        if rejection is not None:
            raise rejection
        raise
