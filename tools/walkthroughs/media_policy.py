"""Positive capture evidence for opt-in Focalized UI website recordings.

The recorder adapter checks the exact captured Frame, not the camera's later
state. All timeline operations (including retained holds and finish) account
for the native recorder's emitted frames before a receipt can qualify. A
screen's owner comes from the renderer that drew it: Focalized UI, stock's
menu that Focalized UI replaces, or a native stock screen Focalized UI has no
replacement for.
"""
from tools.walkthroughs.card_json import card_json
from collections import deque
from contextlib import contextmanager
from hashlib import sha256
import json

from fujimod.walkthroughs import Guide
from .media_contracts import FOCALIZED, menu_contract
from .media_receipt import VERSION, file_hash
from .reports import saved_guide

def observe_capture(camera, frame):
    guide = getattr(camera, 'guide', None)
    policy = getattr(guide, 'media_capture_policy', None)
    if policy is not None and not guide._preparing:
        policy.observe(camera, frame)


class CapturePolicy:
    def __init__(self, report, output=None, *, contract=FOCALIZED):
        self.output = output
        self.contract = contract
        self.receipt = dict(schema=VERSION, policy=contract.policy, allowed_styles=list(contract.styles),
            allowed_owners=list(contract.owners),
            passed=False, samples=0, menu_owners={},
            menu_samples=0, non_menu_samples=0, emitted_frames=0,
            checked_emitted_frames=0, screenshots=0, surfaces={}, violations=[])
        report['focalized_menu_media'] = self.receipt
        # Strong references prevent Python id reuse from qualifying a different
        # frame. Only the last few native captures can be pending in the recorder.
        self.frames = deque(maxlen=8)
        self.menu_pictures = {}
        self.non_menu_pictures = set()
        self.chain = sha256()

    def fail(self, reason, **details):
        self.receipt['passed'] = False
        self.receipt['violations'].append(dict(reason=reason, **details))
        raise ValueError('Focalized UI media: '+reason)

    def observe(self, camera, frame):
        if any(value is frame for value, _ in self.frames):
            return
        observer = getattr(camera, 'media_ownership', None)
        if observer is None:
            self.fail('camera has no positive ownership observer')
        before = camera.board.execution_boundary()
        proof = observer(frame)
        if camera.board.execution_boundary() != before:
            self.fail('ownership observation advanced execution')
        visible = proof.get('menu_visible')
        picture = proof.get('graphics_sha256')
        # A lifecycle flag cannot retire pixels still selected for scanout.
        if picture and picture in self.menu_pictures:
            visible = True
            proof.update(self.menu_pictures[picture])
        elif picture and picture in self.non_menu_pictures:
            # The captured graphics are stronger evidence than a menu/Q flag
            # that changed before the display handed off those same pixels.
            visible = False
        proof['menu_visible'] = visible
        self.frames.append((frame, proof))

    def defer_sample(self, frame):
        """Wait for the first menu flip when its timed sample has no owner."""
        proof = next((proof for value, proof in self.frames if value is frame), None)
        if (proof is not None and proof.get('first_menu_frame_pending') is True
                and proof.get('menu_visible') is True and proof.get('owner') == 'unknown'):
            self.receipt['deferred_menu_handoff_samples'] = (
                self.receipt.get('deferred_menu_handoff_samples', 0) + 1)
            return True
        return False

    def checked(self, frame):
        proof = next((proof for value, proof in self.frames if value is frame), None)
        if proof is None:
            self.fail('emission has no capture-time ownership proof')
        visible = proof['menu_visible']
        owner, style = proof.get('owner'), proof.get('style')
        owned = (owner in self.contract.owners and
                 (owner != 'focalized' or bool(proof.get('presented_frames') or proof.get('retained_scanout'))))
        if visible is not False and (visible is not True or style not in self.contract.styles or not owned):
            rejected = None
            if self.output is not None:
                rejected = 'focal-policy-rejected.png'
                frame.save(self.output/rejected)
            self.fail('menu frame lacks positive permitted ownership', proof=proof, frame=rejected)
        self.receipt['samples'] += 1
        self.receipt['menu_samples' if visible else 'non_menu_samples'] += 1
        if visible is False and proof.get('graphics_sha256'):
            self.non_menu_pictures.add(proof['graphics_sha256'])
        if visible:
            if picture := proof.get('graphics_sha256'):
                self.menu_pictures[picture] = {key: proof.get(key) for key in
                    ('owner', 'style', 'presented_frames', 'retained_scanout')}
            owners = self.receipt['menu_owners']
            owners[owner] = owners.get(owner, 0) + 1
        surface = proof.get('surface', 'unknown')
        surfaces = self.receipt['surfaces']
        surfaces[surface] = surfaces.get(surface, 0) + 1
        # Bind the observation stream to the actual native RGB samples without
        # writing per-frame images or JSON records.
        self.chain.update(sha256(frame.pixels()).digest())
        self.chain.update(json.dumps(proof, sort_keys=True).encode())
        self.receipt['samples_sha256'] = self.chain.hexdigest()


class CheckedRecording:
    """Composition over the public Recorder ABI, including retained-frame paths."""
    def __init__(self, recorder, policy, output):
        self.recorder, self.policy, self.output = recorder, policy, output
        self.retained = None

    def __getattr__(self, name):
        if name not in ('seconds', 'fps', 'sample_fps', 'video', 'has_poster',
                        'skipped_seconds', 'frames', 'metrics'):
            raise AttributeError(name)
        return getattr(self.recorder, name)

    @property
    def idle_limit(self):
        return self.recorder.idle_limit

    @idle_limit.setter
    def idle_limit(self, value):
        self.recorder.idle_limit = value

    def emit(self, operation, *args, frame=None, checked=True, retained_ok=False, **kwargs):
        if frame is not None and checked:
            self.policy.checked(frame)
        # Retained Frames are immutable and were checked when installed. Never
        # replace their capture-time proof with the camera's later lifecycle.
        before = self.recorder.frames
        result = getattr(self.recorder, operation)(*args, **kwargs)
        emitted = self.recorder.frames - before
        if emitted and frame is None and self.retained is None and not retained_ok:
            self.policy.fail('unobserved retained frame emitted', operation=operation)
        self.policy.receipt['emitted_frames'] += emitted
        self.policy.receipt['checked_emitted_frames'] += emitted
        return result

    def frame(self, frame, seconds):
        result = self.emit('frame', frame, seconds, frame=frame)
        self.retained = frame
        return result

    def still(self, frame, seconds):
        result = self.emit('still', frame, seconds, frame=frame)
        self.retained = frame
        return result

    def screenshot(self, frame, name):
        self.emit('screenshot', frame, name, frame=frame)
        self.policy.receipt['screenshots'] += 1

    def input(self, *args):
        return self.emit('input', *args)

    def touch(self, *args):
        return self.emit('touch', *args)

    def animate(self, *args):
        return self.emit('animate', *args)

    def card_panel(self, *args):
        return self.emit('card_panel', *args)

    def card_formatting(self):
        return self.emit('card_formatting')

    def display_panel(self, frame=None, **kwargs):
        # A panel shows a previously captured screen as an inset annotation;
        # it is not a new scanout emission and has no capture-time proof.
        return self.emit('display_panel', frame, frame=frame, checked=False,
                         retained_ok=True, **kwargs)

    def finish(self):
        self.emit('finish')
        receipt = self.policy.receipt
        metrics = card_json(self.recorder.metrics())
        if receipt['emitted_frames'] != metrics['written_frames']:
            self.policy.fail('native video frame accounting differs')
        if self.recorder.video and not receipt['violations'] and receipt['samples']:
            receipt['videos'] = {field: dict(file=name, sha256=file_hash(self.output/name))
                for field, name in (('video', 'video.mp4'), ('video_clean', 'video-clean.mp4'))}
            receipt['passed'] = True


class MediaGuide(Guide):
    def _saved_report(self):
        return saved_guide(self.report)

    def __init__(self, *args, require_focalized_menu=False, **kwargs):
        super().__init__(*args, **kwargs)
        self.media_capture_policy = None
        if require_focalized_menu:
            contract = menu_contract(self.report.get('identity', {}).get('walkthrough'))
            self.media_capture_policy = CapturePolicy(self.report, self.output, contract=contract)
            self.recording = CheckedRecording(self.recording, self.media_capture_policy, self.output)
        # check(where) at the end of every step, its failure the step's (tools/walkthroughs/cache_refusal.py).
        self.step_check = None

    @contextmanager
    def step(self, title, text='', **options):
        with super().step(title, text, **options):
            yield
            if self.step_check is not None:
                # A replayed prerequisite's steps are not numbered in this report.
                where = 'a prerequisite step' if self._preparing else f'step {len(self.report["steps"]) + 1}'
                self.step_check(f'by the end of {where}' + (f' ({title})' if isinstance(title, str) else ''))
