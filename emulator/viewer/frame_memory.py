"""Finished OSD frames from camera RAM, usable with a real debug-link reader.

Firmware adapters locate the task state, display shadow, rendered buffer and
stock render wait records. This module reads no emulator device or output state.
"""
from dataclasses import dataclass
from io import BytesIO

from PIL import Image
import numpy as np
from types import SimpleNamespace


@dataclass(frozen=True)
class OsdBuffer:
    instance: int
    source: int
    rendered_source: int
    width: int
    height: int
    stride: int
    pixels: bytes
    channel: int = 0

    def __post_init__(self):
        if (self.instance not in (0, 1) or self.channel not in range(4) or self.source <= 0 or self.rendered_source <= 0
                or not 0 < self.width <= self.stride <= 4096
                or not 0 < self.height <= 2160
                or len(self.pixels) != self.stride * self.height * 4):
            raise ValueError('Invalid stock OSD buffer bounds')

    @property
    def selected(self):
        return self.source == self.rendered_source

    def image(self):
        # Stock group-1 source format 11 is linear A,B,G,R, straight alpha.
        return Image.frombytes('RGBA', (self.stride, self.height), self.pixels,
                               'raw', 'ABGR').crop((0, 0, self.width, self.height))

    def png(self):
        result = BytesIO()
        self.image().save(result, format='PNG')
        return result.getvalue()


@dataclass(frozen=True)
class DisplayRequest:
    address: int
    handle: int
    callback: int

    def receipt(self):
        return dict(address=hex(self.address), handle=self.handle, callback=hex(self.callback),
                    priority=2, flags=0)


@dataclass(frozen=True)
class RenderWait:
    address: int
    task: int
    owner: int
    pattern: int
    mode: int
    result: int
    released: int
    display_request: DisplayRequest | None = None
    request_sequence: int | None = None

    @property
    def identity(self):
        return self.address,self.task,self.owner,self.pattern,self.mode,self.request_sequence

    @property
    def completed(self):
        return self.result == 0 and self.pattern == 0xfefe and self.released & self.pattern == self.pattern

    def receipt(self):
        return dict(address=hex(self.address), task=hex(self.task), owner=self.owner,
                    pattern=self.pattern, mode=self.mode, result=self.result, released=self.released,
                    display_request=None if self.display_request is None else self.display_request.receipt(),
                    request_sequence=self.request_sequence)


@dataclass(frozen=True)
class RenderSample:
    ui_idle: bool
    waiting: bool
    context: tuple[int, int, int, int]  # menu pointer, cursor, subcursor, UILIB page
    selection: tuple | None
    wait: RenderWait | None
    buffer: OsdBuffer | None
    windows: tuple = ()


class FinishedFrame:
    """Compare RAM bytes across the two phases of a stock display wait.

    The first display commit schedules the stock post-display callback.
    Its queue entry permits the first byte read. The later display callback
    releases the manager's wait and permits the second read. Only an idle UI
    and matching bytes can produce a screenshot; another render is unnecessary.
    """
    def __init__(self):
        self.wait = None
        self.before = None
        self.ready_context = None
        self.rejection = None
        self.last_observation = None
        self._rejected_wait = None
        self._encoded_buffer = None
        self._encoded_png = None

    @staticmethod
    def _sample_receipt(sample):
        if sample is None:
            return None
        buffer = sample.buffer
        windows = [list(window[:7]) if len(window) == 8 else list(window)
                   for window in sample.windows]
        return dict(ui_idle=sample.ui_idle, waiting=sample.waiting, windows=windows,
            context=list(sample.context), selection=None if sample.selection is None else list(sample.selection),
            wait=None if sample.wait is None else sample.wait.receipt(),
            buffer=None if buffer is None else dict(instance=buffer.instance, channel=buffer.channel,
                source=hex(buffer.source), rendered_source=hex(buffer.rendered_source),
                width=buffer.width, height=buffer.height, stride=buffer.stride,
                bytes=len(buffer.pixels), selected=buffer.selected))

    def _diagnose(self, sample, reason, *, failed_checks=None):
        self.last_observation = dict(reason=reason, sample=self._sample_receipt(sample))
        if failed_checks:
            self.last_observation['failed_checks'] = list(failed_checks)
        return None

    def encode_png(self, buffer):
        """Reuse compression only; every observation still rereads camera RAM."""
        if buffer != self._encoded_buffer:
            self._encoded_png = buffer.png()
            self._encoded_buffer = buffer
        return self._encoded_png

    def clear(self):
        self.wait = None
        self.before = None
        self.ready_context = None

    def invalidate_page(self, page):
        """Discard old-page evidence without allowing its wait to be rebound."""
        if self.wait is not None and self.wait.context[3] != page:
            if self.before is not None:
                self._rejected_wait = self.before.identity
            self.clear()

    def accept(self, context):
        """Bind a consumer-accepted screenshot, after its UI/pixel checks."""
        if (self.wait is None or self.wait.waiting or not self.wait.ui_idle
                or self.wait.context != context):
            raise ValueError('No current finished RAM frame for this UI context')
        self.ready_context = context

    def observe(self, sample):
        if sample is None:
            return self._diagnose(None, 'No coherent native OSD probe was available.')
        self.invalidate_page(sample.context[3])
        if sample.waiting:
            if sample.wait is None or sample.wait.result <= 0:
                return self._diagnose(sample, 'VGLIB is waiting without a positive wait result.')
            if sample.wait.display_request is None:
                # Stock consumes the request before posting the flag. Keep
                # an already-observed first boundary through that gap; it
                # cannot qualify until this same wait successfully wakes.
                if (self.wait is not None and self.wait.waiting and self.before is not None
                        and sample.wait.identity == self.before.identity
                        and sample.selection == self.wait.selection):
                    return self._diagnose(sample, 'The observed display request was consumed while its wait remains pending.')
                self.clear()
                return self._diagnose(sample, 'The pending VGLIB wait has no matching queued display request.')
            if (sample.wait.request_sequence is None
                    or sample.wait.request_sequence == sample.wait.display_request.handle):
                self.clear()
                return self._diagnose(sample, 'The display request sequence does not prove a committed request.')
            if sample.wait.identity == self._rejected_wait:
                return self._diagnose(sample, 'This VGLIB wait identity was already rejected.')
            if (self.wait is not None and self.wait.waiting and self.before is not None
                    and sample.wait.identity == self.before.identity):
                # Preserve the first RAM read for this publication, including
                # while same-page cursor bookkeeping finishes.
                return self._diagnose(sample, 'The same first display-wait boundary is still pending.')
            if sample.buffer is not None and sample.buffer.selected:
                self._rejected_wait = None
                self.wait = sample
                self.before = sample.wait
                self.ready_context = None
                return self._diagnose(sample, 'The first selected OSD buffer is recorded; its display wait has not completed yet.')
            elif (self.wait is not None and (sample.context != self.wait.context
                    or sample.selection != self.wait.selection
                    or sample.wait.address != self.wait.wait.address)):
                self.clear()
            return self._diagnose(sample, 'No selected OSD buffer was available at the first display boundary.')
        pending = self.wait
        if pending is None:
            return self._diagnose(sample, 'No first display-wait boundary has been observed.')
        wait, before = sample.wait, self.before
        buffer, old = sample.buffer, pending.buffer
        checks = []
        def check(name, passed):
            checks.append((name, passed))
            return passed
        if (not check('first_request_observed', before is not None and before.display_request is not None)
                or not check('request_consumed', wait is not None and wait.display_request is None)
                or not check('wait_completed', wait is not None and wait.completed)
                or not check('wait_identity_stable', wait is not None and before is not None
                    and wait.identity == before.identity)
                or not check('page_stable', sample.context[3] == pending.context[3])
                or not check('windows_stable', sample.windows == pending.windows)
                or not check('accepted_context_stable', self.ready_context is None
                    or sample.context == self.ready_context)
                or not check('selection_stable', sample.selection == pending.selection)
                or not check('current_buffer_present', buffer is not None)
                or not check('original_buffer_present', old is not None)
                or not check('current_buffer_selected', buffer is not None and buffer.selected)
                or not check('geometry_stable', buffer is not None and old is not None
                    and (buffer.instance, buffer.channel, buffer.width, buffer.height, buffer.stride)
                    == (old.instance, old.channel, old.width, old.height, old.stride))
                or not check('pixels_stable', buffer.pixels == old.pixels)):
            failed = [name for name, passed in checks if not passed]
            self.rejection = dict(context_before=pending.context, context_after=sample.context,
                selection_before=pending.selection, selection_after=sample.selection,
                wait_before=None if before is None else before.receipt(),
                wait_after=None if wait is None else wait.receipt(),
                buffer_present=buffer is not None, selected=buffer is not None and buffer.selected,
                bytes_equal=buffer is not None and old is not None and buffer.pixels==old.pixels,
                failed_checks=failed)
            self.clear()
            return self._diagnose(sample, 'The completed display wait failed its stable-frame checks.',
                failed_checks=failed)
        # A static menu may never render again. Keep its observed completion,
        # while every screenshot still rereads and compares the actual RAM.
        self.wait = sample
        self.rejection = None
        if not sample.ui_idle:
            return self._diagnose(sample, 'The display wait completed, but the UI is not idle.')
        # Cursor bookkeeping can finish after this wake within the same UILIB
        # page. A page change begins another render and invalidates this pair.
        # Only the consumer's
        # accept(), after its pixel checks, binds the final screenshot context.
        result = dict(buffer=buffer, context=sample.context, frame_memory=dict(
            instance=buffer.instance, channel=buffer.channel, source=hex(buffer.source),
            windows=[list(window[:7]) if len(window) == 8 else list(window)
                     for window in sample.windows],
            rendered_source=hex(buffer.rendered_source),
            width=buffer.width, height=buffer.height, stride=buffer.stride,
            bytes=len(buffer.pixels),completion='stock-display-wait',
            wait_before=before.receipt(), wait_after=wait.receipt()))
        self.last_observation = dict(reason='A completed stock display wait produced a stable selected OSD frame.',
            sample=self._sample_receipt(sample), failed_checks=[])
        return result


class MemoryFrames:
    """Session frame source backed exclusively by a firmware RAM adapter."""
    def __init__(self, adapter):
        self.adapter = adapter

    def select(self, frames):
        instance = self.adapter.lcd_instance()
        return instance if instance in frames else None

    def capture(self, instance, *, pixels=True, diagnostics=False, png=False):
        if pixels:
            buffer = self.adapter.read_buffer(instance)
            if buffer is None:
                return None
            geometry = dict(instance=instance, channel=buffer.channel, source=hex(buffer.source),
                rendered_source=hex(buffer.rendered_source), width=buffer.width,
                height=buffer.height, stride=buffer.stride)
            raw = buffer.pixels
            image = buffer.image()
            encoded = buffer.png() if png else None
        else:
            geometry = self.adapter.describe_buffer(instance)
            if geometry is None:
                return None
            raw, image, encoded = b'', None, None
        width, height = geometry['width'], geometry['height']
        plane = {key:value for key,value in geometry.items() if key != 'instance'} | dict(
            captured_bytes=len(raw), layer=1, channel=geometry['channel'], origin=[0,0])
        state = geometry | dict(canvas=[width,height], source_kind='stock OSD memory',
                                graphics=[plane])
        return SimpleNamespace(raw=raw, rgb=None if image is None else np.array(image.convert('RGB')),
                               png=encoded, state=state)
