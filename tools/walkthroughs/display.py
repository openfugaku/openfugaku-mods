"""Display scanout captures and the stock OSD completion evidence behind them."""
from tools.walkthroughs.card_json import card_json
import json
from types import SimpleNamespace
from functools import lru_cache

from emulator.viewer.frame_memory import MemoryFrames
from emulator.viewer.graphics_memory import compose_graphics


@lru_cache(maxsize=2)
def encoded_rgb(width, height, pixels):
    """Memoize encoding by current bytes, never execution time or UI identity."""
    from fujimod.recording import Frame
    return Frame.rgb(width, height, pixels).png()


def capture_display(camera, output='lcd', *, diagnostics=True):
    """Observe the selected engine's actual main/graphics composition.

    The native recorder caches only after rechecking registers and source RAM.
    It neither advances execution nor substitutes a missing image plane.
    """
    from fujimod.recording import capture_scanout
    memory = camera.osd_memory
    if output not in ('lcd', 'hdmi'):
        raise ValueError('Display output must be lcd or hdmi')
    instance = memory.lcd_instance() if output == 'lcd' else 0
    if instance is None or output == 'hdmi' and not memory.hdmi_selected():
        return None
    before = camera.board.execution_boundary()
    frame = capture_scanout(camera.board.native, instance=instance, diagnostics=diagnostics)
    if camera.board.execution_boundary() != before:
        raise RuntimeError('Display capture changed the guest execution boundary')
    if frame is not None:
        from .media_policy import observe_capture
        observe_capture(camera, frame)
    return frame


def memory_screenshot(camera, output='lcd'):
    """Read the current stock OSD buffer; this alone proves no completion."""
    memory = camera.osd_memory
    if output not in ('lcd', 'hdmi'):
        raise ValueError('OSD output must be lcd or hdmi')
    if output == 'hdmi' and not memory.hdmi_selected():
        return None
    instance = memory.lcd_instance() if output == 'lcd' else 0
    if instance is None:
        return None
    frame = MemoryFrames(memory).capture(instance, diagnostics=True, png=True)
    if frame is None:
        return None
    return SimpleNamespace(png=frame.png, rgb=frame.rgb, raw=frame.raw, state=frame.state,
        metadata=dict(output=output, instance=instance, source=frame.state['source'],
                      width=frame.state['width'],
                      height=frame.state['height'], source_kind='stock OSD memory'))


def observe_display(camera, output):
    """Read native plane geometry without composing the live image."""
    memory = camera.osd_memory
    if output not in ('lcd', 'hdmi'):
        raise ValueError('Display output must be lcd or hdmi')
    instance = memory.lcd_instance() if output == 'lcd' else 0
    if instance is None or output == 'hdmi' and not memory.hdmi_selected():
        return None
    boundary = camera.board.execution_boundary()
    result = camera.board.native.scanout('scanout', instance, False, True)
    if camera.board.execution_boundary() != boundary:
        raise RuntimeError('Display observation changed the guest execution boundary')
    if result is None:
        return None
    _raw, _rgb, state, width, height = result
    return SimpleNamespace(state=state, width=width, height=height)



def memory_frame_tracker(camera, output=None):
    """Host observations live only as long as this camera execution session."""
    from emulator.viewer.frame_memory import FinishedFrame
    if not hasattr(camera, '_frame_readiness'):
        camera._frame_readiness = {}
    output = output or getattr(camera, '_selected_output', 'lcd')
    if output not in camera._frame_readiness:
        camera._frame_readiness[output] = FinishedFrame()
    return camera._frame_readiness[output]


def _render_probe_receipt(probe):
    if probe is None:
        return None
    tasks = probe.get('tasks', {})
    return dict(ui_idle=probe.get('ui_idle'), ui_mode=probe.get('ui_mode'),
        current_page=probe.get('current_page'), menu_pointer=probe.get('menu_pointer'),
        cursor=probe.get('cursor'), subcursor=probe.get('subcursor'),
        tasks={name:{key:task.get(key) for key in ('cpu','tcb','status','wait_record')}
            for name,task in tasks.items()})


def _retain_render_observation(camera, *, phase, output, probe, frame=None):
    camera._last_osd_diagnostic = dict(phase=phase, output=output,
        probe=_render_probe_receipt(probe), frame=frame,
        instructions=camera.board.instructions, virtual_ticks=camera.board.virtual_ticks)


def observe_memory_frames(camera):
    """Observe stock waits during input execution, before capture is requested."""
    display = getattr(camera, 'focalized_ui_display', None)
    if display is not None and display.owns_display(camera.board):
        return
    if getattr(camera, 'osd_memory', None) is None:
        # This body's camera takes its frames itself; it models no stock OSD memory frames.
        return
    probe = camera.render_wait_probe()
    previous = getattr(camera, '_last_osd_diagnostic', None)
    previous_frame = None if previous is None else previous.get('frame', previous.get('outputs'))
    diagnostics = dict(phase='passive-wait-observer', probe=_render_probe_receipt(probe), outputs={},
        previous_frame=previous_frame,
        instructions=camera.board.instructions, virtual_ticks=camera.board.virtual_ticks)
    camera._last_osd_diagnostic = diagnostics
    for output in ('lcd', 'hdmi'):
        if output == 'hdmi' and not camera.osd_memory.hdmi_selected():
            continue
        finished = memory_frame_tracker(camera, output)
        if (probe['tasks']['vglib']['status'] == 0x32
                or finished.wait is not None and finished.wait.waiting):
            sample = camera.osd_memory.observe(camera.render_wait_probe,
                previous_wait=finished.wait, output=output, initial_probe=probe)
            finished.observe(sample)
            diagnostics['outputs'][output] = finished.last_observation


def native_display_composition_frame(camera, output, initial_probe, *,
                                     allow_current_osd_composition=False):
    """Capture the real REC composition when no current finished OSD frame exists."""
    probe = initial_probe or camera.render_probe()
    presentation = camera.display_composition_state(
        probe, allow_current_osd_composition=allow_current_osd_composition)
    if presentation is None:
        return None
    instance = camera.osd_memory.lcd_instance() if output == 'lcd' else 0
    if instance is None:
        return None
    buffer = camera.osd_memory.read_buffer(instance)
    if (buffer is not None and buffer.selected
            and not allow_current_osd_composition):
        return None
    frame = capture_display(camera, output)
    if frame is None:
        return None
    state = card_json(frame.state)
    if buffer is not None and buffer.selected and not any(
            plane.get('visible', True) and plane['layer'] == 1 and plane['channel'] == buffer.channel
            and int(plane['source'], 0) == buffer.source
            and graphics_bytes(camera, plane) == buffer.pixels[:graphics_size(plane)]
            for plane in state.get('graphics', [])):
        return None
    from .scene import check_scene
    scene = check_scene(camera, frame, boundary='capture')
    png = encoded_rgb(frame.width, frame.height, frame.pixels())
    context = tuple(probe.get(name) for name in ('menu_pointer', 'cursor', 'subcursor', 'current_page'))
    from emulator.scanout import main_plane_state
    frame_memory = dict(instance=instance, source_kind='native display composition',
        source=(main_plane_state(state) or {}).get('source'),
        width=frame.width, height=frame.height,
        completion='native-display-composition', **presentation)
    retain_graphics(camera, state)
    return dict(frame=frame, png=png, osd_png=None, context=context, frame_memory=frame_memory,
        selection_pixels=dict(kind='native-display-composition', presentation=presentation, passed=True),
        metadata=dict(output=output, source_kind='native display composition',
                      scanout=state, scene=scene))


def _observe_selected_memory(camera, finished, initial_probe):
    """Read one stock wait boundary, retaining its completion and diagnostics."""
    output = getattr(camera, '_selected_output', 'lcd')
    probe = initial_probe
    if probe is not None:
        _retain_render_observation(camera, phase='selected-frame-capture', output=output,
            probe=probe, frame=finished.last_observation)
    else:
        diagnostic=getattr(camera, '_last_osd_diagnostic', None)
        if diagnostic is None:
            _retain_render_observation(camera, phase='selected-frame-capture', output=output,
                probe=None, frame=finished.last_observation)
        else:
            diagnostic.update(phase='selected-frame-capture', output=output,
                frame=finished.last_observation)
    def read_probe():
        value=camera.render_probe()
        _retain_render_observation(camera, phase='selected-frame-capture', output=output,
            probe=value, frame=finished.last_observation)
        return value
    sample = camera.osd_memory.observe(read_probe,
        previous_wait=finished.wait, output=output, initial_probe=probe)
    result = finished.observe(sample)
    camera._last_osd_diagnostic['frame'] = finished.last_observation
    return result


def selected_memory_frame(camera, finished, *, initial_probe=None, qualify_osd=None,
                          allow_current_osd_composition=False, settled_display=None):
    """Require stable RAM bytes across a successful stock display wait."""
    output = getattr(camera, '_selected_output', 'lcd')
    probe = initial_probe
    observed, result = False, None
    if settled_display is not None:
        probe = probe if probe is not None else camera.render_probe()
        # A pending wait needs both RAM observations even between display
        # frames. After completion, subscribe to the task and display clock;
        # reread its entire raster only at the final screenshot boundary.
        if (probe['tasks']['vglib']['status'] == 0x32
                or finished.wait is not None and finished.wait.waiting):
            result = _observe_selected_memory(camera, finished, probe)
            observed = True
        completed = finished.wait is not None and not finished.wait.waiting
        if not completed and camera.record_composition_state(probe,
                allow_current_osd_composition=allow_current_osd_composition) is None:
            return None
        if settled_display.observe(camera, output) is None:
            return None
    if not observed:
        result = _observe_selected_memory(camera, finished, probe)
    if result is None:
        frame = native_display_composition_frame(camera, output, probe,
            allow_current_osd_composition=allow_current_osd_composition)
        if frame is None:
            camera._last_osd_diagnostic['fallback'] = 'No native display composition frame was available.'
        return frame
    buffer = result['buffer']
    osd_png = finished.encode_png(buffer)
    # Qualify all published OSD windows from RAM before inspecting scanout.
    # A COMPOSITOR frame can keep its entire UI in passive cached windows.
    planes = camera.osd_memory.read_graphics(buffer.instance, stock_buffer=buffer)
    if planes is None:
        return None
    published_pixels = {id(plane): graphics_bytes(camera, plane) for plane in planes}
    from io import BytesIO
    encoded = BytesIO()
    compose_graphics(camera.osd_memory.inspect, buffer.width, buffer.height, planes).save(encoded, format='PNG')
    graphics_png = encoded.getvalue()
    if qualify_osd is not None and not qualify_osd(dict(
            png=graphics_png, context=result['context'], frame_memory=result['frame_memory'])):
        camera._last_osd_diagnostic['fallback'] = 'The published OSD windows failed their pixel qualification.'
        return None
    frame = capture_display(camera, output)
    if frame is None:
        camera._last_osd_diagnostic['fallback'] = 'The native display composition was unavailable.'
        return None
    state = card_json(frame.state)
    stock_size = (buffer.height - 1) * buffer.stride * 4 + buffer.width * 4
    stock_selected = any(plane.get('visible', True) and plane['layer'] == 1 and plane['channel'] == buffer.channel
        and int(plane['source'], 0) == buffer.source and graphics_bytes(camera, plane) == buffer.pixels[:stock_size]
        for plane in state.get('graphics', []))
    if not stock_selected or not all(any(actual['layer'] == expected['layer'] and actual['channel'] == expected['channel']
                   and all(actual.get(key) == expected[key] for key in
                           ('source', 'width', 'height', 'stride_bytes', 'origin', 'alpha_field'))
                   and graphics_bytes(camera, actual) == published_pixels[id(expected)]
                   for actual in state.get('graphics', [])) for expected in planes):
        camera._last_osd_diagnostic['fallback'] = 'Scanout did not match the published OSD window bytes.'
        return None
    from .scene import check_scene
    scene = check_scene(camera, frame, boundary='capture')
    png = encoded_rgb(frame.width, frame.height, frame.pixels())
    camera._last_osd_diagnostic['frame'] = dict(reason='Selected OSD bytes matched native scanout.',
        frame_memory=result['frame_memory'])
    retain_graphics(camera, state)
    return dict(frame=frame, png=png, osd_png=osd_png, graphics_png=graphics_png, context=result['context'], frame_memory=result['frame_memory'],
                metadata=dict(output=output, source_kind='native display composition', scanout=state,
                              scene=scene))


def settled_scanout_frame(camera, settled, output, *, qualify_osd=None):
    """One completion condition for every display owner and their handoffs.

    Stock artwork checks use the exact graphics windows in this scanout. No
    stock task wait or renderer frame counter supplies screenshot readiness.
    """
    frame = settled.observe(camera, output)
    if frame is None:
        return None
    return settled_scanout_candidate(camera, settled, output, frame, qualify_osd=qualify_osd)


def settled_scanout_candidate(camera, settled, output, frame, *, qualify_osd=None):
    """Qualify an already-settled scanout frame as the completed capture."""
    state = card_json(frame.state)
    png = frame.png()
    probe = camera.render_probe()
    candidate = dict(frame=frame, png=png, frame_memory=None,
        context=tuple(probe.get(name) for name in
                      ('menu_pointer', 'cursor', 'subcursor', 'current_page')),
        metadata=settled.metadata(output) | dict(scanout=state))
    if qualify_osd is not None:
        from io import BytesIO
        from PIL import Image
        width, height, rgba = settled.picture
        encoded = BytesIO()
        Image.frombytes('RGBA', (width, height), rgba).save(encoded, format='PNG')
        if not qualify_osd(dict(candidate, png=encoded.getvalue())):
            return None
    from .scene import check_scene
    candidate['metadata']['scene'] = check_scene(camera, frame, boundary='capture')
    camera._illustrated_graphics = settled.completed_windows
    return candidate


def presented_frames(camera, output='lcd'):
    """Frames the output's display timing generator has started."""
    memory = getattr(camera, 'osd_memory', None)
    instance = memory.lcd_instance() if memory is not None and output == 'lcd' else 0
    native = getattr(camera.board, 'native', None)
    count = getattr(native, 'display_frame_count', None)
    return count(instance) if count is not None else 0


SETTLED_FRAMES = 3


def graphics_size(plane):
    return (plane['height'] - 1) * plane['stride_bytes'] + plane['width'] * 4


def graphics_bytes(camera, plane):
    return bytes(camera.board.native.physical_inspect(int(plane['source'], 0), graphics_size(plane)))


def retain_graphics(camera, state):
    camera._illustrated_graphics = [(plane, graphics_bytes(camera, plane))
        for plane in state.get('graphics', []) if plane.get('visible', True)]


def _read_graphics(camera, state):
    return [(plane, graphics_bytes(camera, plane)) for plane in state.get('graphics', [])
            if plane.get('visible', True)]


def _graphics_signature(windows):
    return tuple((plane['layer'], plane['channel'], pixels,
                  tuple((key, json.dumps(plane.get(key), sort_keys=True)) for key in
                        ('width', 'height', 'stride_bytes', 'origin', 'alpha_field', 'scale', 'packing')))
                 for plane, pixels in windows)


def presented_graphics(frame, camera):
    """The graphics plane contents and geometry, independent of buffer addresses."""
    return _graphics_signature(_read_graphics(camera, card_json(frame.state)))


def _graphics_picture(frame, windows):
    """Compose the graphics contribution visible in the captured windows.

    Transparent RGB, stride padding, clipped pixels and retired windows are
    not display changes. Stock and GL may rewrite them while showing the
    same picture over a moving sensor image.
    """
    pixels = {(int(plane['source'], 0), graphics_size(plane)): raw
              for plane, raw in windows}
    image = compose_graphics(lambda address, size: pixels[address, size],
                             frame.width, frame.height, (plane for plane, _ in windows))
    return frame.width, frame.height, image.tobytes()


class SettledDisplay:
    """The composed scanout once the display has presented unchanged graphics
    planes for SETTLED_FRAMES frames, all after `since`. The live image under
    them moves every frame and is part of the picture only."""

    def __init__(self, since):
        self.since = since
        self.frame_number = None
        self.first_frame = None
        self.graphics = None
        self.quiet = 0
        self.main_geometry = None
        self.picture = self._raw_graphics = None
        self.completed_windows = None
        self.picture_changes = 0
        self.observed_frame = None
        self.waiting_for = 'a display observation'

    def observe(self, camera, output):
        number = presented_frames(camera, output)
        self.observed_frame = number
        if number <= self.since or number == self.frame_number:
            self.waiting_for = 'a display frame after the input' if number <= self.since else 'the next display frame'
            return None
        frame = observe_display(camera, output)
        if frame is None:
            self.waiting_for = 'an available scanout from the selected output'
            self.frame_number = self.first_frame = self.graphics = None
            self.quiet = 0
            return None
        state = card_json(frame.state)
        windows = _read_graphics(camera, state)
        graphics = _graphics_signature(windows)
        raw = frame.width, frame.height, graphics
        if self.picture is None or raw != self._raw_graphics:
            picture = _graphics_picture(frame, windows)
            self._raw_graphics = raw
        else:
            picture = self.picture
        main = state.get('main')
        geometry = None if not main else tuple((key, json.dumps(main.get(key), sort_keys=True))
            for key in ('width', 'height', 'stride_bytes', 'origin', 'format'))
        if self.first_frame is None or picture != self.picture or geometry != self.main_geometry:
            self.first_frame = number
            self.main_geometry = geometry
            self.picture_changes += 1
        self.picture, self.graphics = picture, graphics
        self.frame_number = number
        self.quiet = number - self.first_frame
        self.waiting_for = 'quiet graphics' if self.quiet < SETTLED_FRAMES else None
        if not (graphics or main) or self.quiet < SETTLED_FRAMES:
            return None
        completed = capture_display(camera, output)
        completed_state = card_json(completed.state) if completed is not None else {}
        completed_windows = _read_graphics(camera, completed_state)
        if completed is None or (completed.width, completed.height) != (frame.width, frame.height) or \
                _graphics_signature(completed_windows) != graphics or completed_state.get('main') != main:
            raise RuntimeError('Native scanout changed between observation and composition')
        self.completed_windows = completed_windows
        return completed

    def metadata(self, output):
        return dict(output=output, source_kind='settled display scanout',
                    since_frame=self.since, frame=self.frame_number,
                    quiet_frames=self.quiet, picture_changes=self.picture_changes,
                    observed_frame=self.observed_frame, waiting_for=self.waiting_for,
                    graphics=[dict(layer=layer, channel=channel)
                              for layer, channel, _pixels, _geometry in self.graphics or ()])


def sample_memory_recording(camera, *, force=False):
    """Record the same native display composition used for illustrations."""
    guide = camera.guide
    if guide is None or guide._preparing:
        return
    recording = guide.recording
    if not recording.video and recording.has_poster:
        return
    seconds = camera._seconds()
    if force or seconds - camera._last_recording_sample >= 1 / recording.sample_fps:
        boundary = camera.board.execution_boundary()
        output = getattr(camera, '_selected_output', 'lcd')
        if output not in ('lcd', 'hdmi'):
            raise ValueError('OSD output must be lcd or hdmi')
        frame = capture_display(camera, output, diagnostics=False)
        focalized_ui_display = getattr(camera, 'focalized_ui_display', None)
        if frame is not None:
            policy = getattr(guide, 'media_capture_policy', None)
            if policy is not None and policy.defer_sample(frame):
                camera._last_recording_sample = seconds
                return
            if focalized_ui_display is not None and focalized_ui_display.owns_display(camera.board):
                from emulator.viewer.x70_110.focalized_ui_display import GL_OPENING, GL_RUNNING, GL_CLOSING
                if (focalized_ui_display.session_state(camera.board) in (GL_OPENING, GL_RUNNING, GL_CLOSING)
                        and not focalized_ui_display.frame_count(camera.board)
                        and not focalized_ui_display.retained_scanout(camera.board, card_json(frame.state))):
                    # Ownership can precede scanout. Keep the last recorded
                    # frame until GL flips or proves it drew the shown buffer.
                    return
            else:
                from .scene import DisplayTransition, check_scene
                try:
                    check_scene(camera, frame, boundary='recording')
                except DisplayTransition:
                    return
            preview = getattr(camera, '_display_preview', None)
            if preview is not None:
                secondary_output, handle = preview
                secondary = capture_display(camera, secondary_output, diagnostics=False)
                if secondary is None:
                    raise RuntimeError('Secondary display has no native output: '+secondary_output)
                handle.update(secondary)
            if camera.board.execution_boundary() != boundary:
                raise RuntimeError('Display recording changed the guest execution boundary')
            guide.frame(frame, seconds)
            camera._last_recording_sample = seconds


def save_rejected_frame(camera, candidate):
    """Save a failed illustration's exact RAM candidate, never coverage evidence."""
    selected=candidate['selected']
    camera.output.mkdir(parents=True,exist_ok=True)
    path=camera.output/'rejected-frame.png'
    path.write_bytes(selected['png'])
    return dict(file=path.name,context=selected['context'],frame_memory=selected['frame_memory'],
        instructions=candidate['instructions'],virtual_ticks=candidate['virtual_ticks'])
