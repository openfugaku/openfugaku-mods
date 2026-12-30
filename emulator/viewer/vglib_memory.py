"""Read the 32-bit stock VGLIB surfaces and saved display registers from RAM.

Offsets are the stock RenderState and DisplaySavedImage ABI, not emulator
device state. X70 instructions 973814/18 and 97385c..84 identify the surface
buffer at object+1c and the alternating rendered-buffer selector at state+160.
The saved register mapping is display_apply_saved_state (962d54).
"""
from dataclasses import dataclass, replace
import struct

from .frame_memory import RenderSample, RenderWait, OsdBuffer, DisplayRequest


@dataclass(frozen=True)
class VglibLayout:
    render_state: int
    display_saved_bank: int
    lcd_selector: int
    bridge_mode: int
    display_queue: int
    display_event: int
    request_sequence: int


class VglibMemory:
    """`read` serves the state a wait depends on; `inspect` serves frame
    contents, which a wait checks at each wake but must not wake on: the
    firmware stores to a frame buffer thousands of times while drawing it."""

    def __init__(self, read, inspect, layout):
        self.read = read
        self.inspect = inspect
        self.layout = layout

    def raw(self, address, size, read=None):
        if not 0 < address < 0x20000000 or not 0 < size <= 4096 * 2160 * 4 or address + size > 0x20000000:
            raise ValueError('Stock OSD read exceeds the camera RAM aperture')
        result = bytes((read or self.read)(address, size))
        if len(result) != size:
            raise ValueError('Truncated stock OSD memory read')
        return result

    def word(self, address):
        return int.from_bytes(self.raw(address, 4), 'little')

    def buffer_index(self):
        return self.raw(self.layout.render_state + 0x160, 1)[0]

    def lcd_instance(self):
        selector = self.word(self.layout.lcd_selector)
        return 1 - selector if selector in (0, 1) else None

    def hdmi_selected(self):
        mode = self.word(self.layout.bridge_mode)
        if mode == 1:
            return True
        if mode != 0 or self.lcd_instance() != 1:
            return False
        # A second engine can mirror the LCD without switching the stock AV
        # output. Require the enabled OSD shadows to name the same surface.
        # The enabled layer (0xa0) is stock's OSD or a compositor's own.
        offsets = (0, 0x9c, 0xa0, 0xa4, 0xac, 0xb0, 0xb4)
        bank = self.layout.display_saved_bank
        first = tuple(self.word(bank + offset) for offset in offsets)
        second = tuple(self.word(bank + 0x1a4 + offset) for offset in offsets)
        return (first == second and first[0] >> 24 & 15 == 11
                and first[1] == 1 and first[2] != 0 and first[5] != 0)

    @staticmethod
    def physical(address):
        if address >> 30 not in (0, 1):
            raise ValueError('Unresolved stock OSD RAM alias')
        return address & 0x3fffffff

    def _selection(self, instance):
        if instance not in (0, 1):
            raise ValueError('OSD instance must be zero or one')
        if instance != self.lcd_instance() and not (instance == 0 and self.hdmi_selected()):
            return None
        render = self.layout.render_state
        index = self.buffer_index()
        if index not in (0, 1):
            return None
        mode = self.word(render + 0x80)
        if mode in (8, 10):
            stage = 0 if instance == 1 else (3 if mode == 8 else 5)
        else:
            stage = {0: 0, 1: 0, 2: 1, 3: 2, 5: 3, 6: 4, 7: 5}.get(mode)
        if stage is None:
            return None
        object_address = self.word(render + 0xc0 + stage * 8 + index * 4)
        if not object_address:
            return None
        object_address = self.physical(object_address)
        rendered = self.physical(self.word(object_address + 0x1c))
        saved = self.layout.display_saved_bank + instance * 0x1a4
        control = self.word(saved)
        mode_word = self.word(saved + 0x9c)
        mask = self.word(saved + 0xa0)
        if control >> 24 & 15 != 11 or mode_word != 1:
            return None
        # A compositor can move the stock surface below passive windows.
        # Identify it by the actual rendered-buffer address, then validate
        # that channel's packed geometry and alpha. Without a match, retain
        # channel 0's stale selection for the ordinary completion refusal.
        channel = next((channel for channel in range(4)
            if mask & (1 << (channel * 4)) and
            self.physical(self.word(saved + 0xb0 + channel * 16)) == rendered), 0)
        alpha = self.raw(saved + 0xa4 + channel, 1)[0]
        # Alpha zero hides an enabled window without retiring its selected
        # surface. Its RAM still supplies both reads of the stock completion
        # proof (for example when shooting indicators are hidden).
        if not mask & (1 << (channel * 4)) or alpha > 128:
            return None
        dims = self.word(saved + 0xac + channel * 16)
        source = self.physical(self.word(saved + 0xb0 + channel * 16))
        padding = self.word(saved + 0xb4 + channel * 16)
        if dims & 0xe000e000 or padding & ~0xfff:
            raise ValueError('Unresolved stock OSD dimensions or stride')
        width, height = ((dims >> 16) & 0x1fff) + 1, (dims & 0x1fff) + 1
        return index, stage, rendered, source, width, height, width + padding, channel

    def read_graphics(self, instance, *, stock_buffer=None):
        """Read a coherent set of stock OSD shadows and cached window bytes."""
        if instance not in (0, 1):
            raise ValueError('OSD instance must be zero or one')
        saved = self.layout.display_saved_bank + instance * 0x1a4
        header = self.raw(saved + 0x9c, 0x4c)
        word = lambda offset: int.from_bytes(header[offset:offset + 4], 'little')
        if word(0) != 1:
            return None
        canvas = self.canvas_size(instance)
        windows = []
        # The lowest-numbered hardware window is on top.
        for channel in range(3, -1, -1):
            if not word(4) & (1 << (channel * 4)):
                continue
            origin, dims, source, padding = (word(12 + channel * 16 + i * 4) for i in range(4))
            alpha = header[8 + channel]
            if dims & 0xe000e000 or origin & 0xe000e000 or padding & ~0xfff or alpha > 128:
                raise ValueError('Unresolved stock OSD window geometry or alpha')
            width, height = (dims >> 16) + 1, (dims & 0xffff) + 1
            if origin >> 16 >= canvas[0] or origin & 0xffff >= canvas[1]:
                # The display does not fetch a window entirely outside its
                # canvas. It has no pixels to join to the composed scanout.
                continue
            stride = (width + padding) * 4
            source = self.physical(source)
            if not source:
                return None
            if not 0 < width <= stride // 4 <= 4096 or not 0 < height <= 2160:
                raise ValueError('Stock OSD window exceeds the capture bound')
            count = (height - 1) * stride + width * 4
            if (stock_buffer is not None and stock_buffer.channel == channel
                    and (stock_buffer.source, stock_buffer.width, stock_buffer.height, stock_buffer.stride * 4)
                        == (source, width, height, stride)):
                raw = stock_buffer.pixels[:count]
            else:
                raw = self.raw(source, count, self.inspect)
            windows.append(dict(layer=1, channel=channel, source=hex(source), width=width, height=height,
                stride_bytes=stride, origin=[origin >> 16, origin & 0xffff], alpha_field=alpha,
                packing='ABGR byte order, byte 0 straight alpha', pixels=raw))
        return windows if (self.raw(saved + 0x9c, 0x4c) == header
                           and self.canvas_size(instance) == canvas) else None

    def canvas_size(self, instance):
        dimensions = self.word(self.layout.display_saved_bank + instance * 0x1a4 + 0x10)
        if dimensions & 0xf000f000:
            raise ValueError('Unresolved stock display canvas')
        width, height = (dimensions >> 16) + 1, (dimensions & 0xffff) + 1
        if width > 4096 or height > 2160:
            raise ValueError('Stock display canvas exceeds the capture bound')
        return width, height

    def describe_buffer(self, instance):
        selected = self._selection(instance)
        if selected is None:
            return None
        _, _, rendered, source, width, height, stride, channel = selected
        if not source or not rendered:
            return None
        count = stride * height * 4
        if (not 0 < width <= stride <= 4096 or not 0 < height <= 2160
                or source + count > 0x20000000):
            raise ValueError('Stock OSD geometry exceeds the capture bound')
        return dict(instance=instance, channel=channel, source=hex(source), rendered_source=hex(rendered),
                    width=width, height=height, stride=stride)

    def read_buffer(self, instance):
        selected = self._selection(instance)
        if selected is None:
            return None
        _, _, rendered, source, width, height, stride, channel = selected
        if not source or not rendered:
            return None
        if not 0 < width <= stride <= 4096 or not 0 < height <= 2160:
            raise ValueError('Stock OSD geometry exceeds the capture bound')
        pixels = self.raw(source, stride * height * 4, self.inspect)
        # A live debug link cannot freeze the camera. Refuse a torn selection
        # instead of joining one commit's pointer to another commit's bytes.
        if self._selection(instance) != selected:
            return None
        return OsdBuffer(instance, source, rendered, width, height, stride, pixels, channel)

    def display_requests(self):
        """Stock post-display callbacks VGLIB has scheduled and not yet applied."""
        # vglib_register_display_callback schedules priority 2 / flags 0
        # only after display_apply_saved_state clears/calls its callback.
        # The next display phase clears the scheduled request before posting
        # 0xfefe, so this is an applied first commit, not a render counter.
        requests = []
        queue = struct.unpack('<16I', self.raw(self.layout.display_queue, 64))
        for index in range(4):
            address = self.layout.display_queue + index * 16
            words = queue[index * 4:index * 4 + 4]
            if words[2] == self.layout.display_event:
                if not words[0] or words[1] != 2 or words[3] != 0:
                    raise ValueError('Unresolved stock post-display request')
                requests.append(DisplayRequest(address, words[0], words[2]))
        return tuple(requests)

    def _wait_record(self, address, task):
        address = self.physical(address)
        # Task status, its wait-record pointer and the display callback queue
        # wake this observation. Inspect the stack payload at each pause;
        # watching its page would instrument unrelated VGLIB stack stores.
        raw = self.raw(address, 24, self.inspect)
        words = [int.from_bytes(raw[n:n+4], 'little') for n in range(0, 24, 4)]
        return RenderWait(address, self.physical(task), words[2], words[3], words[4],
                          words[0] if words[0] < 0x80000000 else words[0] - (1 << 32), words[5])

    def observe(self, read_probe, *, previous_wait=None, output='lcd', initial_probe=None):
        if output not in ('lcd', 'hdmi'):
            raise ValueError('OSD output must be lcd or hdmi')
        # A caller at this same pause may already have read the task state.
        # The second probe below remains fresh to reject torn camera reads.
        probe = read_probe() if initial_probe is None else initial_probe
        context = tuple(probe.get(name) for name in (
            'menu_pointer', 'cursor', 'subcursor', 'current_page'))
        task = probe['tasks']['vglib']
        waiting = task['status'] == 0x32
        wait = None
        if waiting and task['wait_record']:
            wait = self._wait_record(task['wait_record'], task['tcb'])
            if wait.pattern != 0xfefe:
                wait = None
        elif previous_wait is not None and previous_wait.wait is not None:
            pending = previous_wait.wait
            # The wait record belongs to the kernel call's stack. Read its
            # result once on wake; after completion that stack is reusable.
            # The host retains the observed successful boundary, while the
            # selected buffer, UI state and bytes are read again below.
            wait = (self._wait_record(pending.address, pending.task)
                    if previous_wait.waiting else pending)
        cached = previous_wait is not None and not previous_wait.waiting and not waiting
        sequence = None if cached else self.word(self.layout.request_sequence)
        if wait is not None:
            requests = self.display_requests()
            # Mirrored engines may schedule the same callback twice. Wait
            # until one request can be bound to this publication; ambiguity
            # supplies neither a first boundary nor completion evidence.
            if len(requests) > 1:
                return None
            wait = replace(wait, display_request=requests[0] if requests else None,
                request_sequence=wait.request_sequence if cached else sequence)
        instance = self.lcd_instance() if output == 'lcd' else 0
        selected = None if instance is None or output == 'hdmi' and not self.hdmi_selected() else self._selection(instance)
        buffer = None
        if waiting and wait is not None and wait.result > 0 and wait.display_request is not None:
            if (previous_wait is None or not previous_wait.waiting or previous_wait.context != context
                    or previous_wait.selection != selected or previous_wait.wait is None
                    or previous_wait.wait.address != wait.address
                    or previous_wait.wait.display_request != wait.display_request
                    or previous_wait.wait.request_sequence != wait.request_sequence):
                buffer = self.read_buffer(instance) if instance is not None else None
        elif (wait is not None and wait.completed
                and previous_wait is not None and selected == previous_wait.selection):
            buffer = self.read_buffer(instance)
        windows = ()
        if buffer is not None:
            published = self.read_graphics(instance, stock_buffer=buffer)
            if published is None:
                buffer = None
            else:
                windows = tuple((window['channel'], window['source'], window['width'], window['height'],
                    window['stride_bytes'], tuple(window['origin']), window['alpha_field'], window['pixels'])
                    for window in published)
        after = read_probe()
        after_context = tuple(after.get(name) for name in (
            'menu_pointer', 'cursor', 'subcursor', 'current_page'))
        # The debug reader may race the running camera. Keep only coherent
        # task, wait, surface and shadow observations; a new render can begin.
        coherent = (after_context == context and after['ui_idle'] == probe['ui_idle']
                    and after['tasks']['vglib']['status'] == task['status']
                    and after['tasks']['vglib']['wait_record'] == task['wait_record']
                    and (instance is None or self._selection(instance) == selected)
                    and (wait is None or self.display_requests()
                         == (() if wait.display_request is None else (wait.display_request,)))
                    and (cached or self.word(self.layout.request_sequence) == sequence))
        if not coherent:
            return None
        return RenderSample(probe['ui_idle'], waiting, context, selected, wait, buffer, windows)
