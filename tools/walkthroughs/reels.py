"""Reel direction and editing on the walkthrough recorder's frame clock."""
from tools.walkthroughs.card_json import card_json
from contextlib import contextmanager
from functools import cache
from math import isfinite
from pathlib import Path
import subprocess


@cache
def assignments():
    """Map each homepage reel to its single release walkthrough."""
    from .heroes import RELEASE_HERO_FLOWS
    flows = card_json(RELEASE_HERO_FLOWS.read_bytes())['flows']
    reels = {}
    for flow in flows:
        if reel := flow.get('reel'):
            if reel in reels or len(flow['guides']) != 1 or flow['guides'][0] in reels.values():
                raise ValueError(f'Reel needs a unique walkthrough: {reel}')
            reels[reel] = flow['guides'][0]
    return reels


def playback_scene(camera, guide, filename, description):
    """Feed a playback demo photograph to the sensor before metering and capture."""
    from PIL import Image
    from .developed_effects import settle_exposure
    source = Path('fujimod/apps/web/public/features/playback/img') / filename
    with Image.open(Path(__file__).resolve().parents[2] / source) as image:
        rgb = image.convert('RGB')
    pixels = rgb.tobytes()
    with guide.fixture(f'{description} ({source.as_posix()})'):
        camera.set_scene_rgb(*rgb.size, pixels)
    settle_exposure(camera)


class Reel:
    """Mark decisions by native screen or input, using frames from one recording."""
    def __init__(self, guide):
        self.guide = guide
        self.feature = None
        self.ev_dial = None

    def title(self, page, anchor):
        self.feature = (page, anchor)

    def mark(self, kind, start, *, end=None, seconds=None):
        if self.guide._preparing or not self.guide.recording.video:
            return
        end = self.guide.recording.frames if end is None else end
        if end > start:
            mark = dict(kind=kind, start=start, end=end, seconds=seconds, feature=self.feature)
            if self.ev_dial is not None:
                mark['ev_dial'] = self.ev_dial
            self.guide.report.setdefault('reel_edits', []).append(mark)

    @contextmanager
    def navigate(self):
        start = self.guide.recording.frames
        yield
        self.mark('navigate', start)

    @contextmanager
    def follow(self):
        """Keep native transitions and input feedback at their recorded cadence."""
        start = self.guide.recording.frames
        yield
        self.mark('follow', start)

    @contextmanager
    def wait(self, *, shutter=False):
        start = self.guide.recording.frames
        first_input = len(self.guide.report['inputs'])
        yield
        end = self.guide.recording.frames
        if shutter and self.guide.recording.video:
            fps = self.guide.recording.fps
            edges = self.guide.report['inputs'][first_input:]
            press = next(edge for edge in reversed(edges)
                         if edge['name'] == 'shutter_button' and edge['pressed'])
            start = max(start, round(press['video_seconds'] * fps))
            end = min(end, start + int(.3 * fps))
        self.mark('wait', start, end=end)

    @contextmanager
    def hold(self, title, *, seconds=1.2):
        start = self.guide.recording.frames
        with self.guide.step(title, hold=1 / self.guide.recording.fps):
            yield
        self.mark('hold', start, seconds=seconds)

    def frame(self, seconds):
        start = self.guide.recording.frames
        self.guide.pause(1 / self.guide.recording.fps)
        self.mark('hold', start, seconds=seconds)


def focus_choice(camera, reel, value, *, order=None, limit=20, dwell=1):
    """Present each row the native picker crosses before its destination.

    `order` lists the row values top to bottom when they are not ascending."""
    place = order.index if order else (lambda key: key)
    current = camera.menu()['selected_item']['value']
    for move in range(limit):
        if current == value:
            return
        # The opened picker first shows the current choice long enough to read.
        reel.frame(.27 * dwell if move else .75 * dwell)
        camera.press('up' if place(value) < place(current) else 'down', navigation=True)
        current = camera.menu()['selected_item']['value']
    assert current == value, (current, value)



def walk_choice(camera, reel, item, key, label, *, dwell=1):
    """Follow the visible route from the parent page to the confirmed value."""
    from .menu_labels import open_value, select_reference
    from .framing.outcomes import commit_menu_choice
    with reel.follow():
        row = select_reference(camera, item)
    reel.frame(dwell)
    with reel.follow():
        open_value(camera, item, row=row)
    focus_choice(camera, reel, key, dwell=dwell)
    with reel.hold(label, seconds=dwell):
        assert camera.menu()['selected_item']['value'] == key
    with reel.follow():
        commit_menu_choice(camera)
    reel.frame(.9 * dwell)


def set_choice(camera, reel, item, key, label):
    with reel.navigate():
        camera.open_menu_item(item)
    focus_choice(camera, reel, key)
    with reel.hold(label):
        assert camera.menu()['selected_item']['value'] == key
    camera.press('menu')
    from .framing.outcomes import wait_for_choice_close
    wait_for_choice_close(camera)


def edit_plan(report, manual):
    """Convert source-frame marks to retained spans and manual-derived output cues."""
    fps = report['presentation']['fps']
    total = report['recording_metrics']['written_frames']
    if type(fps) is not int or fps <= 0:
        raise ValueError('Invalid reel frame rate')
    previous_end = 0
    output = 0
    active = None
    active_dial = None
    poster_frame = None
    comparison_span = None
    spans, cues = [], []
    for mark in report.get('reel_edits', ()):
        start, end = mark['start'], mark['end']
        if (type(start) is not int or type(end) is not int
                or not 0 <= previous_end <= start < end <= total):
            raise ValueError(f'Invalid reel edit interval: {mark}')
        previous_end = end
        match mark['kind']:
            case 'navigate':
                continue
            case 'follow':
                # Resolving a menu reference can leave several seconds of idle
                # footage before the first press. Keep every frame from that input.
                presses = (round(edge['video_seconds'] * fps) for edge in report['inputs']
                           if edge['pressed'])
                start = next((frame for frame in presses if start <= frame < end), start)
                length = end - start
            case 'wait':
                start = max(start, end - int(.3 * fps))
                length = end - start
                if not length:
                    continue
            case 'hold':
                seconds = mark['seconds']
                if not isfinite(seconds) or seconds <= 0:
                    raise ValueError(f'Invalid reel hold: {mark}')
                # Keep the frames that lead into the held state, up to the hold,
                # then freeze its last frame until the hold is long enough.
                length = max(1, int(seconds * fps + .5))
                start = max(start, end - length)
                if poster_frame is None:
                    poster_frame = output + (end - start) - 1
            case _:
                raise ValueError(f'Invalid reel edit mark: {mark}')
        feature = mark['feature']
        dial = mark.get('ev_dial')
        if feature != active or dial != active_dial:
            if active is not None:
                cues[-1]['end'] = output / fps
            if feature is not None:
                page, anchor = feature
                section, = [entry for entry in manual['pages'][page]['sections']
                            if entry['anchor'] == anchor]
                cues.append(dict(start=output / fps, text=section['title'].upper()))
                if dial is not None:
                    cues[-1]['dial'] = dial
            active = feature
            active_dial = dial
        if len(cues) == 1 and mark['kind'] == 'hold':
            comparison_span = (end - 1, end, length)
        spans.append((start, end, length))
        output += length
    if active is not None:
        cues[-1]['end'] = output / fps
    if poster_frame is None or not cues:
        raise ValueError('A homepage reel needs a held frame and caption cues')
    if (report.get('identity', {}).get('walkthrough') == assignments()['looks']
            and [cue['text'] for cue in cues] == ['CURRENT', 'HALATION', 'SIZE', 'HALATION']):
        # The first chapter can include native playback zoom. Repeat only
        # its final held view, matching the second photograph's magnification.
        if comparison_span is None:
            raise ValueError('The halation comparison needs a held reference photo')
        _, _, length = comparison_span
        result = cues[-1]
        if result['start'] != (output - spans[-1][2]) / fps:
            raise ValueError('The halation comparison needs two isolated playback shots')
        spans.insert(-1, comparison_span)
        comparison = dict(text=cues[0]['text'], start=result['start'])
        comparison['end'] = result['start'] = (output - spans[-1][2] + length) / fps
        result['end'] = (output + length) / fps
        cues.insert(-1, comparison)
    return fps, spans, cues, poster_frame


def edit(recording, report, manual, output):
    """Render the accepted clean video and return its cues and held poster image."""
    fps, spans, cues, poster_frame = edit_plan(report, manual)
    filters = []
    for i, (start, end, length) in enumerate(spans):
        filters.append(f'[0:v]trim=start_frame={start}:end_frame={end},setpts=PTS-STARTPTS,'
                       f'tpad=stop_mode=clone:stop={length - (end - start)}[span{i}]')
    inputs = ''.join(f'[span{i}]' for i in range(len(spans)))
    filters.append(f'{inputs}concat=n={len(spans)}:v=1:a=0,setpts=N/({fps}*TB)[edited]')
    subprocess.run(
        ['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y',
         '-i', str(recording/report['video_clean']), '-filter_complex', ';'.join(filters),
         '-map', '[edited]', '-an', '-r', str(fps), '-c:v', 'libx264',
         '-preset', 'fast', '-crf', '18', '-pix_fmt', 'yuv420p', '-movflags', '+faststart',
         str(output)], check=True)
    poster = subprocess.check_output(
        ['ffmpeg', '-hide_banner', '-loglevel', 'error', '-i', str(output),
         '-vf', f'trim=start_frame={poster_frame}', '-frames:v', '1',
         '-c:v', 'png', '-f', 'image2pipe', 'pipe:1'])
    return cues, poster
