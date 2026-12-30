"""Native movie selection, physical playback input and completed pixel consumers."""
import json

from tools.walkthroughs.decoded_display import decoded_display_consumer, decoded_display_canvas_consumer
from tools.walkthroughs.movies import DifferentMovieInput, assert_movie_input, movie_nals

CODEC = 'exr2-isp-avc-codec'
TICKS_PER_SECOND = 12_000_000
# The native PLAYSTART wrapper also renders the movie filmstrip/PLAY prompt.
MOVIE_PREVIEW_PAGES = (0xf0, 0xfd, 0xfe, 0xff)
MOVIE_PLAY_PAGES = (0x100, 0x101, 0x102)
# Guest time a paused movie must hold without a new decoded picture, and the
# least movie time that must be left for a halt not to be the movie's own end.
PAUSE_HOLD_SECONDS = 0.5
# overlay_selection_time_label (0x1a16c30..3c), called by the movie
# progress panel at 0x1ada8f4, reads this native seconds field.
MOVIE_TIME_STATE = 0xc62dd0
MOVIE_TIME_SECONDS = 0xe8
MOVIE_TIME_TEXT = 0x1847a94


def _preview_edge_extension(receipt, raw, height):
    """Describe the exact stock four-row bottom-edge copy, without retaining pixels.

    playback_pad_image_edges (0x1d1cf58) repeats the last active packed row.
    Movie preview supplies four extra rows inside the AVC macroblock padding.
    This is an expected transformation; START must independently match it.
    """
    pitch = receipt['pitch']
    if (receipt['packing'] != 'yycbcr' or pitch != receipt['width']*2
            or receipt['height'] != ((height+15)&~15)
            or not 0 < height < height+4 <= receipt['height']
            or len(raw) != receipt['bytes'] or len(raw) != pitch*receipt['height']):
        return None
    return dict(first_row=height, rows=4)


def selected_path(camera):
    record = camera.word(0x1907890)
    if not record:
        return None
    return bytes(camera.board.read_memory(record+0x20, 64, 0)).split(b'\0', 1)[0].decode(
        'ascii', errors='strict').replace('\\', '/').upper().split(':')[-1]


def _completed_input(camera, decoder, expected):
    output, source = decoder['last_output'], decoder['last_input']
    if not decoder['frames'] or output is None or source is None:
        return None
    inputs = camera._movie_playback['input_proofs']
    key = (source.get('source'), source['bytes'])
    input_proof = inputs.get(key)
    if input_proof is None:
        compressed = camera.board.native.device_buffer(CODEC, 'decode-input')
        if source['bytes'] != len(compressed):
            raise RuntimeError('Native AVC receipt differs from its latched input extent')
        input_proof = inputs[key] = dict(assert_movie_input(compressed, expected), matches_movie=True)
    return source, input_proof


def preview(camera, movie, expected, *, after_tick):
    """A stock movie prompt needs this file's actually decoded AVC input."""
    if (selected_path(camera) != movie['path'].upper().split(':')[-1]
            or camera.word(0x18d10c8) & 0xffff not in MOVIE_PREVIEW_PAGES):
        return None
    try:
        shown = observe(camera, movie, expected, preview_canvas=True)
    except DifferentMovieInput:
        return None
    if shown is None or shown['decoder']['completed_tick'] <= after_tick:
        return None
    return dict(shown, page=camera.word(0x18d10c8) & 0xffff)

class MovieTransfers:
    """Bounded host observations before stock completion acknowledgments.

    Hardware receives no program information. These verified instruction points
    only retain already completed DMA identities while decode runs ahead of LCD.
    """
    # fff60c24_flags.c: status ACK STR; fff640_status.c: ISR entry.
    # Words are verified against the executable before observation is armed.
    # Three decoder slots can run ahead of queued conversion and display.
    # Keep only metadata across this bounded handoff window.
    COMPLETIONS = 8
    PROBES = {0x927254: 0xe50233db, 0x91fb80: 0xe52db004,
        0x93645c: 0xe28bd000, 0x97abfc: 0xe92d4830}

    def __init__(self, camera, expected):
        self.camera, self.expected = camera, expected
        self.decoded, self.converted, self.frames, self.added = [], [], [], set()
        self.latch_rejections = []

    def arm(self):
        camera = self.camera
        for address, word in self.PROBES.items():
            if camera.word(address) != word:
                raise ValueError(f'Movie completion instruction differs at {address:#x}')
            if address not in camera._probes:
                camera._probes[address] = []
                self.added.add(address)
        for core in (0, 1):
            camera.board.native.instruction_points(core, sorted(camera._probes))

    def close(self):
        camera = self.camera
        for address in self.added:
            if not camera._probes[address]:
                del camera._probes[address]
        for core in (0, 1):
            camera.board.native.instruction_points(core, sorted(camera._probes))

    def _sample_decoder(self):
        camera = self.camera
        state, = json.loads(camera.board.native.device_states(CODEC))
        decoder = state['decode']
        if (not decoder['frames'] or self.decoded and
                decoder['frames'] == self.decoded[-1][0]['frames']):
            return
        try:
            completed = _completed_input(camera, decoder, self.expected)
        except DifferentMovieInput:
            # Preview prefetch may decode another file into a different cache
            # buffer. Retain its ancestry, without claiming this movie's input.
            source = decoder['last_input']
            completed = (source, dict(bytes=source['bytes'], matches_movie=False))
        if completed is not None:
            self.decoded.append((decoder, completed))
            del self.decoded[:-self.COMPLETIONS]

    def _sample_conversion(self):
        camera = self.camera
        state, = json.loads(camera.board.native.device_states('exr2-isp-image-transfer'))
        receipt = state['last_output']
        if receipt is not None and (not self.converted or
                receipt['completed_tick'] != self.converted[-1][0]['completed_tick']):
            actual = camera.board.inspect_memory(receipt['destination'] & 0x3fffffff, receipt['bytes'], 0)
            for decoder, completed in reversed(self.decoded):
                output = decoder['last_output']
                if ((output['destination'] & 0x3fffffff) == receipt['source']
                        and output['completed_tick'] <= receipt['started_tick'] <= receipt['completed_tick']):
                    movie = camera._movie_playback.get('movie')
                    extension = None if movie is None else _preview_edge_extension(
                        receipt, actual, movie['dimensions'][1])
                    if extension is not None:
                        receipt = dict(receipt, stock_edge_extension=extension)
                    self.converted.append((receipt, decoder, completed))
                    del self.converted[:-self.COMPLETIONS]
                    break

    def hit(self, address):
        camera = self.camera
        if address == 0x927254:
            self._sample_decoder()
        elif address == 0x91fb80:
            self._sample_conversion()
        elif address == 0x93645c:
            # Steady playback can pass different acknowledgment paths. The
            # scaler boundary also observes atomic completed device receipts.
            self._sample_decoder()
            self._sample_conversion()
            pending = camera._playback_transfers.resize.pending
            if pending is None:
                return
            geometry = pending['geometry']
            for conversion, decoder, completed in reversed(self.converted):
                if ((conversion['destination'] & 0x3fffffff) != (geometry['source'] & 0x3fffffff)
                        or conversion['completed_tick'] > pending['started_tick']):
                    continue
                source = conversion['destination'] & 0x3fffffff
                extension = None
                if conversion.get('stock_edge_extension') is not None:
                    extension = conversion['stock_edge_extension']
                pending['source_completion'] = dict(destination=conversion['destination'],
                    width=conversion['width'], height=conversion['height'], pitch=conversion['pitch'],
                    output_bytes=conversion['bytes'],
                    completed_tick=conversion['completed_tick'], packing=conversion['packing'],
                    observed_tick=pending['started_tick'])
                if extension is not None:
                    pending['source_completion']['edge_extension'] = extension
                if completed[1]['matches_movie'] and not self.frames and camera._movie_playback.get('movie'):
                    from .movie_preview import canvas_receipt
                    canvas = canvas_receipt(pending,
                        camera.board.native.device_buffer('exr2-isp-warp', 'dma-output'),
                        camera._movie_playback['movie']['dimensions'])
                    if canvas is not None:
                        pending['cpu_canvas'] = canvas
                pending['movie_frame'] = (decoder, completed, conversion)
                return
        elif address == 0x97abfc:
            self._sample_decoder()
            self._sample_conversion()
            last = camera._playback_transfers.resize.last
            if last is not None and 'movie_frame' in last:
                frame = (*last['movie_frame'], last)
                if not self.frames or self.frames[-1] != frame:
                    self.frames.append(frame)
                    del self.frames[:-32]


def _consumer(camera, movie, decoder, completed, transfers, *, resize=None, preview_canvas=False):
    output = decoder['last_output']
    source, input_proof = completed
    width, height = movie['dimensions']
    if (output['width'] != width or not height <= output['height'] < height+16
            or output['packing'] != 'i420' or output['stride'] != width
            or output['height'] % 2 or width % 2
            or output['bytes'] != width*output['height']*3//2):
        raise RuntimeError('Native AVC output geometry differs from the saved movie')
    decoded = dict(destination=output['destination'], width=output['width'], height=output['height'],
        pitch=output['stride'], output_bytes=output['bytes'],
        completed_tick=output['completed_tick'], packing=output['packing'])
    consumer = decoded_display_consumer(camera, decoded,
        camera._playback_transfers.resize if resize is None else resize, image_transfers=transfers)
    if consumer is None and preview_canvas and resize is not None:
        consumer = decoded_display_canvas_consumer(camera, decoded, resize.last, image_transfers=transfers)
    if consumer is None:
        return None
    if not input_proof['matches_movie']:
        raise DifferentMovieInput('Native AVC input differs from the selected saved movie')
    return dict(path=movie['path'], dimensions=movie['dimensions'],
        decoded_frames=decoder['frames'], input=dict(source, **input_proof), **consumer)


def observe(camera, movie, expected, *, preview_canvas=False):
    """Join the displayed frame to its causal completed decode, not decode-ahead."""
    if selected_path(camera) != movie['path'].upper().split(':')[-1]:
        return None
    observer = camera._movie_playback.get('observer')
    if observer is not None and observer.frames:
        from types import SimpleNamespace
        from tools.walkthroughs.framing.memory import main_image
        resize = camera._playback_transfers.resize
        selected = main_image(camera, pixels=False)
        if selected is None:
            return None
        main = selected.state
        start = int(main['source'], 16) & 0x3fffffff
        end = start+main['stride']*main['height']
        if resize.pending is not None:
            pending = resize.pending['geometry']
            destination = pending['destination'] & 0x3fffffff
            pending_end = destination+(pending['height']-1)*pending['pitch']+pending['width']*2
            if max(start, destination) < min(end, pending_end):
                return None
        seen = set()
        for decoder, completed, conversion, scaled in reversed(observer.frames):
            geometry = scaled['geometry']
            destination = geometry['destination'] & 0x3fffffff
            if (destination in seen or not start <= destination < end
                    or geometry['pitch'] != main['stride']):
                continue
            seen.add(destination)
            # A source-bound movie frame has one direct scaler edge. Select
            # its actual LCD buffer before expensive pixel checks, and avoid
            # a quadratic search across unrelated previous ring-buffer writes.
            candidate = SimpleNamespace(pending=None, last=scaled, operations=[scaled])
            shown = _consumer(camera, movie, decoder, completed, [conversion], resize=candidate,
                preview_canvas=preview_canvas)
            if shown is not None:
                return shown
        return None
    if observer is None:
        state, = json.loads(camera.board.native.device_states(CODEC))
        decoder = state['decode']
        completed = _completed_input(camera, decoder, expected)
        history = [] if completed is None else [(decoder, completed)]
        transfers = []
    else:
        history = list(observer.decoded)
        transfers = [entry[0] for entry in observer.converted]
    for state in json.loads(camera.board.native.device_states('exr2-isp-image-transfer')):
        receipt = state['last_output']
        if receipt is not None and receipt not in transfers:
            transfers.append(receipt)
    for decoder, completed in reversed(history):
        shown = _consumer(camera, movie, decoder, completed, transfers)
        if shown is not None:
            return shown
    return None


def _enter(camera, movie):
    """Select the actual saved file, then require successive native played frames."""
    raw = camera.card_file(movie['path'])
    if 'bytes' in movie and len(raw) != movie['bytes']:
        raise ValueError('Requested movie extent changed on the card')
    expected = movie_nals(camera.output/movie['artifact'])
    camera._movie_playback = dict(movie=movie, proofs=[], input_proofs={})
    camera._observe_playback_transfers()
    observer = camera._movie_playback['observer'] = MovieTransfers(camera, expected)
    observer.arm()
    entered_tick = camera.board.virtual_ticks
    camera.press('play')
    shown_preview = None
    def selected_preview():
        nonlocal shown_preview
        shown_preview = preview(camera, movie, expected, after_tick=entered_tick)
        return shown_preview is not None
    camera.wait_until(selected_preview, 'native selected movie preview', seconds=20)
    camera._capture(allow_selection_change=True, expected_pages=MOVIE_PREVIEW_PAGES)
    camera.guide.report['movie_preview'] = shown_preview
    initial, = json.loads(camera.board.native.device_states(CODEC))
    before = initial['decode']['frames']
    camera.press('down')
    proofs = camera._movie_playback['proofs']
    def playing():
        shown = observe(camera, movie, expected)
        if (shown is None or shown['decoded_frames'] <= before
                or camera.word(0x18d10c8) & 0xffff not in MOVIE_PLAY_PAGES):
            return False
        if (not proofs or shown['decoded_frames'] > proofs[-1]['decoded_frames']
                and shown['decoder']['completed_tick'] > proofs[-1]['decoder']['completed_tick']):
            proofs.append(shown)
        return len(proofs) >= 2
    camera.wait_until(playing, 'two successive native movie frames on the LCD', seconds=15)
    # Preserve an actual second of movie execution in the presentation. The
    # expensive RAM ancestry check has already qualified successive frames;
    # sampling the native display continues while the stock timer runs.
    started, target, elapsed_start, elapsed_end, elapsed_label = _playback_second(camera)
    final = None
    def displayed():
        nonlocal final
        final = observe(camera, movie, expected)
        return final is not None
    camera.wait_until(displayed, 'completed saved-movie pixels after playback', seconds=10)
    playing_now = camera.word(0x18d10c8) & 0xffff in MOVIE_PLAY_PAGES
    assert playing_now, 'Native movie playback stopped before its final displayed-frame proof'
    if elapsed_label is not None and isinstance(elapsed_label.get('pixels'), (bytes, bytearray)):
        name = 'movie-elapsed-label.rgba'
        (camera.output/name).write_bytes(elapsed_label.pop('pixels'))
        elapsed_label.update(pixels_file=name, pixels_bytes=(camera.output/name).stat().st_size)
    result = dict(final, displayed_frames=len(proofs), played=True, playing=playing_now)
    evidence = []
    for shown in proofs:
        scaled = shown['resize']
        evidence.append(dict(decoded_frames=shown['decoded_frames'], input=shown['input'],
            decoder=shown['decoder'], main=shown['main'], image_rectangle=shown['image_rectangle'],
            resize={key: scaled[key] for key in ('geometry', 'started_tick', 'completed_tick')},
            provenance=[{key: value for key, value in step.items() if key in (
                'kind', 'source', 'destination', 'bytes', 'width', 'height', 'pitch', 'packing',
                'geometry', 'started_tick', 'completed_tick', 'source_packing', 'source_pitch', 'source_bytes',
                'latched_tick', 'source_completion',
                'verified_output_prefix', 'stock_rounding_rows', 'source_dependency')}
                for step in shown['provenance']]))
    camera.guide.report['movie_playback'] = dict(path=movie['path'],
        dimensions=movie['dimensions'], displayed_frames=len(proofs), played=True, playing=playing_now, frames=evidence,
        playback_start_tick=started, playback_end_tick=camera.board.virtual_ticks,
        playback_minimum_end_tick=target, playback_start_elapsed_seconds=elapsed_start,
        playback_end_elapsed_seconds=elapsed_end, playback_elapsed_label=elapsed_label)
    return result


def _elapsed_label_pixels(png):
    """Pixels of the native elapsed text, excluding the moving progress bar."""
    from io import BytesIO
    from PIL import Image
    image = Image.open(BytesIO(png)).convert('RGBA')
    assert image.size == (720, 480), 'Native movie OSD dimensions differ'
    return image.crop((586, 0, 650, 36)).tobytes()


def _elapsed_seconds(camera):
    """The whole elapsed seconds the stock movie HUD shows."""
    state = camera.word(MOVIE_TIME_STATE)
    assert state, 'Native movie elapsed-time state is missing'
    return camera.word(state+MOVIE_TIME_SECONDS)


def _playback_second(camera):
    """Sample a full second and the stock movie HUD's first elapsed second."""
    started = camera.board.virtual_ticks
    target = started + TICKS_PER_SECOND
    elapsed_start = _elapsed_seconds(camera)
    elapsed_end = elapsed_start
    from tools.walkthroughs.display import memory_screenshot, memory_frame_tracker, selected_memory_frame
    initial = memory_screenshot(camera)
    assert initial is not None, 'Native movie elapsed label has no selected OSD buffer'
    initial_pixels = _elapsed_label_pixels(initial.png)
    finished = memory_frame_tracker(camera)
    elapsed_label = None
    def changed_label(candidate):
        return _elapsed_label_pixels(candidate['png']) != initial_pixels
    def active_until_target():
        nonlocal elapsed_end, elapsed_label
        assert camera.word(0x18d10c8) & 0xffff in MOVIE_PLAY_PAGES, (
            'Native movie playback stopped during the sampled second')
        elapsed_end = _elapsed_seconds(camera)
        if camera.board.virtual_ticks < target or elapsed_end < 1:
            return False
        text = bytes(camera.board.read_memory(MOVIE_TIME_TEXT, 10, 0)).split(b'\0', 1)[0]
        if text != f'{elapsed_end}s'.encode('ascii'):
            return False
        selected = selected_memory_frame(camera, finished, qualify_osd=changed_label)
        if selected is None:
            return False
        elapsed_label = dict(text=text.decode('ascii'), pixels=_elapsed_label_pixels(selected['osd_png']),
            frame_memory=selected['frame_memory'])
        return True
    recorder = camera.guide.recording
    idle_limit = recorder.idle_limit
    try:
        recorder.idle_limit = idle_limit+6
        camera._sample_recording(force=True)
        camera.wait_until(active_until_target, 'one second of actual native movie playback and HUD elapsed time',
                          seconds=6)
        camera._sample_recording(force=True)
    finally:
        recorder.idle_limit = idle_limit
    return started, target, elapsed_start, elapsed_end, elapsed_label


def _page(camera):
    return camera.word(0x18d10c8) & 0xffff


def _decoded_frames(camera):
    state, = json.loads(camera.board.native.device_states(CODEC))
    return state['decode']['frames']


def _require_movie_left(camera, elapsed, action):
    """Refuse a halt that may be the movie's own end. Stock counts whole seconds
    and rounds down (a 3.003 s movie ends showing 2), so the position is only
    known to be below `elapsed` + 1."""
    duration = camera._movie_playback['movie']['duration_seconds']
    if elapsed + 1 + PAUSE_HOLD_SECONDS > duration:
        raise RuntimeError(f'The movie may have ended by itself instead of being {action}: '
                           f'{elapsed} s elapsed of {duration:g} s')
    return duration


def pause(camera):
    """DOWN while the movie plays: with movie left to play, stock stays on its
    MOVIEPLAY page and, over a hold, its elapsed time stands still and the AVC
    decoder completes no new picture."""
    if _page(camera) not in MOVIE_PLAY_PAGES:
        raise RuntimeError(f'Pause requires a playing movie, not page {_page(camera):#x}')
    before = _decoded_frames(camera)
    last = [before, camera.board.virtual_ticks]

    def halted():
        # Pictures latched before the key may still complete: the decoder has
        # halted once it completes none for a tenth of a second.
        if _page(camera) not in MOVIE_PLAY_PAGES:
            raise RuntimeError(f'The movie left playback instead of pausing: page {_page(camera):#x}')
        frames, ticks = _decoded_frames(camera), camera.board.virtual_ticks
        if frames != last[0]:
            last[:] = [frames, ticks]
        return ticks - last[1] >= TICKS_PER_SECOND // 10
    camera.press_and_wait('down', halted, 'stock movie playback paused')
    decoded, elapsed = _decoded_frames(camera), _elapsed_seconds(camera)
    duration = _require_movie_left(camera, elapsed, 'paused')
    end = camera.board.virtual_ticks + round(PAUSE_HOLD_SECONDS * TICKS_PER_SECOND)

    def held():
        now = _page(camera), _decoded_frames(camera), _elapsed_seconds(camera)
        if now[0] not in MOVIE_PLAY_PAGES or now[1:] != (decoded, elapsed):
            raise RuntimeError(f'The movie did not stay paused: page {now[0]:#x}, decoded {now[1]} '
                               f'after {decoded}, {now[2]} s elapsed after {elapsed} s')
        return camera.board.virtual_ticks >= end
    camera.wait_until(held, 'a paused movie over the hold', seconds=PAUSE_HOLD_SECONDS + 1, until_tick=end)
    camera._capture(allow_selection_change=True, expected_pages=MOVIE_PLAY_PAGES)
    result = dict(paused=True, page=_page(camera), decoded_frames=decoded, decoded_before_key=before,
                  elapsed_seconds=elapsed, duration_seconds=duration, hold_seconds=PAUSE_HOLD_SECONDS)
    camera.guide.report.setdefault('movie_playback_controls', []).append(dict(result, step='pause'))
    return result


def stop(camera):
    """UP while the movie plays or is paused: with movie left to play, stock
    ends playback and returns to the movie's PLAYSTART screen."""
    if _page(camera) not in MOVIE_PLAY_PAGES:
        raise RuntimeError(f'Stop requires a playing or paused movie, not page {_page(camera):#x}')
    elapsed = _elapsed_seconds(camera)

    def stopped():
        nonlocal elapsed
        if _page(camera) in MOVIE_PLAY_PAGES:
            elapsed = _elapsed_seconds(camera)
        return _page(camera) in MOVIE_PREVIEW_PAGES
    camera.press_and_wait('up', stopped, 'stock movie playback stopped (PLAYSTART)')
    # The movie's own end returns to the same screen.
    duration = _require_movie_left(camera, elapsed, 'stopped')
    camera._capture(allow_selection_change=True, expected_pages=MOVIE_PREVIEW_PAGES)
    result = dict(stopped=True, page=_page(camera), elapsed_seconds=elapsed, duration_seconds=duration)
    camera.guide.report.setdefault('movie_playback_controls', []).append(dict(result, step='stop'))
    return result


def enter(camera, movie):
    from tools.emulator.prepare.exr2 import MmioWindow, BusAddress, BusRecordLimit
    camera.board.begin_mmio_watch((
        MmioWindow(BusAddress(0xfff60000), BusAddress(0xfff61000)),
        MmioWindow(BusAddress(0xfff64000), BusAddress(0xfff64020))),
        limit=BusRecordLimit(65536))
    failed = False
    try:
        return _enter(camera, movie)
    except BaseException:
        failed = True
        try:
            state, = json.loads(camera.board.native.device_states(CODEC))
            registers = state['registers']
            camera.guide.report['movie_playback_failure'] = dict(
                decoder={key: state['decode'][key] for key in ('frames', 'last_input', 'last_output')},
                page=camera.word(0x18d10c8) & 0xffff,
                displayed=[dict(decoded_frames=proof['decoded_frames'],
                    decoded_tick=proof['decoder']['completed_tick'],
                    warp_tick=proof['resize']['completed_tick'])
                    for proof in camera._movie_playback.get('proofs', [])])
            if transfers := getattr(camera, '_playback_transfers', None):
                from tools.walkthroughs.framing.memory import main_image
                main = main_image(camera, pixels=False)
                if main is not None:
                    raw = bytes(camera.board.inspect_memory(int(main.state['source'], 16),
                        main.state['stride'] * main.state['height'], 0))
                    (camera.output/'movie-playback-main.bin').write_bytes(raw)
                    camera.guide.report['movie_playback_main'] = dict(main.state,
                        bytes=len(raw), artifact='movie-playback-main.bin')
                def warp_summary(row):
                    return {key: value for key, value in row.items() if key in (
                        'geometry', 'started_tick', 'completed_tick', 'source_completion',
                        'source_dependencies')}
                observer = camera._movie_playback.get('observer')
                roots = [] if observer is None else observer.frames[-8:]
                camera.guide.report['movie_playback_failure']['display'] = dict(
                    selected=None if main is None else main.state,
                    pending=None if transfers.resize.pending is None else warp_summary(transfers.resize.pending),
                    latch_rejections=[] if observer is None else observer.latch_rejections,
                    decoder_history=[] if observer is None else [dict(frames=row['frames'],
                        output=row['last_output']) for row, _ in observer.decoded],
                    conversion_history=[] if observer is None else [dict(decoded_frames=row['frames'],
                        receipt=receipt) for receipt, row, _ in observer.converted],
                    warps=[warp_summary(row) for row in transfers.resize.operations[-8:]],
                    roots=[dict(decoded_frames=decoder['frames'], conversion=conversion,
                        warp=warp_summary(warp)) for decoder, _, conversion, warp in
                        roots])
            lines = [f'{0xfff60000+4*i:#010x} {value:#010x}' for i, value in enumerate(registers) if value]
            for transfer in json.loads(camera.board.native.device_states('exr2-isp-image-transfer')):
                camera.guide.report['movie_playback_failure']['image_transfer'] = {
                    key: transfer[key] for key in ('transfers', 'last_output') if key in transfer}
                lines.extend(f'{0xfff64000+4*i:#010x} {value:#010x}'
                    for i, value in enumerate(transfer['registers']) if value)
            (camera.output/'movie-playback-registers.txt').write_text('\n'.join(lines)+'\n')
            source, count = registers[0x490//4], registers[0x494//4]
            if source and 0 < count <= 1024*1024:
                raw = bytes(camera.board.read_memory(source & 0x3fffffff, count, 0))
                name = 'movie-playback-input.bin'
                (camera.output/name).write_bytes(raw)
                camera.guide.report['movie_playback_input_failure'] = dict(
                    source=hex(source), bytes=len(raw), artifact=name)
        except Exception as error:
            camera.guide.report['movie_playback_diagnostics_error'] = str(error)
        raise
    finally:
        if observer := getattr(camera, '_movie_playback', {}).pop('observer', None):
            try:
                observer.close()
            except Exception as error:
                if not failed:
                    raise
                camera.guide.report['movie_playback_observer_error'] = str(error)
        try:
            rows = camera.board.end_mmio_watch()
            lines = [f'{row.tick} CPU{row.core} PC{row.pc:#x} {row.address:#x} = {row.value:#x}'
                     for row in rows if row.operation.value == 'write']
            (camera.output/'movie-playback-writes.txt').write_text('\n'.join(lines)+'\n')
        except Exception as error:
            if not failed:
                raise
            camera.guide.report['movie_playback_watch_error'] = str(error)
        if not failed:
            # The two displayed frames and sampled second are fully proven.
            # Let stock playback continue during presentation without collecting
            # unused decode/scaler raster receipts for every following frame.
            camera._stop_playback_transfers()


def finish(camera):
    """The authored movie step already proved successive actual displayed frames."""
    if camera.guide.report.get('error'):
        return
    playback = camera._movie_playback
    if len(playback['proofs']) < 2:
        raise RuntimeError('Movie playback ended without successive native displayed frames')
