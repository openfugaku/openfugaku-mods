"""How long a stock task waits ready while another task holds its core.

A walkthrough measures that wait for one stock task through a block of camera
work (`ready_waits`), on the kernel the body runs:

- **EXR II.** Tasks of one priority do not preempt each other: a task made
  ready while another of its priority computes waits until that one blocks.
  The task is the core-0 table row whose descriptor names the label's entry;
  its state byte (1: on the ready queue, as the kernel's ready-queue insert
  sets it; other states with bit 0 set wait) and the core's running-task word
  are read as paused-board memory inside every camera wait's predicate, which
  puts them in its dependency set: each change wakes the predicate and the
  spans end at the exact tick.
- **ThreadX SMP (X-Processor 4).** The walkthrough catalog declares the kernel
  (`observation.threads`: the created-thread list, the per-core current-thread
  words, and the thread name each label has there). A thread waits while its
  state word is TX_READY and no core's current-thread word names it. Both are
  sampled after every slice of instructions the camera executes
  (`camera.probing`), so a span is exact to one slice. `resolution_ms` is the
  longest virtual time one slice took: about 15 ms while a core computes, and
  more where every core idles and time passes faster (no thread waits then).
"""
from __future__ import annotations

from contextlib import contextmanager

from emulator.viewer.x70_110.walkthrough import TICKS_PER_SECOND
from tools.bringup.locators.menu_completion import locate

READY = 1


class ReadyWaits:
    """The longest span the task stayed ready without running."""
    ticks_per_second = TICKS_PER_SECOND

    def __init__(self, read_word, read_byte, ticks, *, tcb, running_word):
        self._word, self._byte, self._ticks = read_word, read_byte, ticks
        self.tcb, self.running_word = tcb, running_word
        self.longest_ticks = 0
        self.longest_at = None
        self.observations = 0
        self._since = None

    def _waiting(self):
        # Read both every time: each read joins the wait's dependency set.
        state, running = self._byte(self.tcb + 0xc), self._word(self.running_word)
        return state == READY and running != self.tcb

    def observe(self):
        now = self._ticks()
        self.observations += 1
        waiting = self._waiting()
        if waiting and self._since is None:
            self._since = now
        elif not waiting and self._since is not None:
            self._close(now)

    def finish(self):
        if self._since is not None:
            self._close(self._ticks())

    def _close(self, now):
        span = now - self._since
        if span > self.longest_ticks:
            self.longest_ticks, self.longest_at = span, self._since
        self._since = None

    @property
    def longest_ms(self):
        return self.longest_ticks * 1000 / self.ticks_per_second


# ThreadX TX_THREAD: the 'THRD' id word, the name pointer, the priority (lower runs first), the state word
# (TX_READY 0, also while the thread executes) and the created-list link. The layout tools/sd_boot/rtos_watchdog.py
# reads on the X-T3.
TX_THREAD_ID, TX_NAME, TX_PRIORITY, TX_STATE, TX_CREATED_NEXT = 0x54485244, 0x28, 0x2c, 0x30, 0x8c
TX_READY = 0
TX_THREADS_MAX = 512


def threadx_threads(read_word, read, created_list):
    """{name: [TCB, ...]} of the kernel's created threads, in list order (a name can repeat)."""
    head = at = read_word(created_list)
    threads = {}
    for _ in range(TX_THREADS_MAX):
        if not at or read_word(at) != TX_THREAD_ID:
            raise ValueError(f'ThreadX created-thread list {created_list:#x} holds no thread at {at:#x}')
        # The firmware pads its thread names with spaces ('ui        ').
        name = bytes(read(read_word(at + TX_NAME), 32)).split(b'\0')[0].decode('ascii', 'replace').rstrip()
        threads.setdefault(name, []).append(at)
        at = read_word(at + TX_CREATED_NEXT)
        if at == head:
            return threads
    raise ValueError(f'ThreadX created-thread list {created_list:#x} does not close')


class ThreadXReadyWaits(ReadyWaits):
    """The longest span a ThreadX SMP thread stayed ready while no core ran it, from samples."""

    def __init__(self, read_word, ticks, *, tcb, current, cores, ticks_per_second):
        super().__init__(read_word, None, ticks, tcb=tcb, running_word=current)
        self.cores, self.ticks_per_second = cores, ticks_per_second
        self.priority = read_word(tcb + TX_PRIORITY)
        self.resolution_ticks = 0
        self._last = None

    def _waiting(self):
        now = self._ticks()
        if self._last is not None:
            self.resolution_ticks = max(self.resolution_ticks, now - self._last)
        self._last = now
        running = any(self._word(self.running_word + 4 * core) == self.tcb for core in range(self.cores))
        return self._word(self.tcb + TX_STATE) == TX_READY and not running

    @property
    def resolution_ms(self):
        return self.resolution_ticks * 1000 / self.ticks_per_second


def _ram(address):
    physical = address & ~0x40000000 if 0x40000000 <= address < 0x60000000 else address
    return 0 < physical < 0x20000000 - 0x10


def _task_row(camera, label):
    """The core-0 task table row whose descriptor names `label`'s entry."""
    tasks = locate(camera.catalog.firmware_id)['tasks']
    entry = tasks['entries'][label]
    table = next(t for t in tasks['tables'] if t['core'] == 0)
    for index in range(table['count']):
        tcb = table['base'] + index * table['stride']
        descriptor = camera.word(tcb + tasks['descriptor_offset'])
        if _ram(descriptor) and camera.word(descriptor + tasks['entry_offset']) == entry:
            return tcb
    raise ValueError(f'No core-0 stock task runs {label}')


def _declared_threads(camera):
    """The catalog's kernel thread declaration (`observation.threads`), or None on a body without one."""
    data = getattr(getattr(camera, 'catalog', None), 'data', None) or {}
    return (data.get('observation') or {}).get('threads')


def tick_rate(camera):
    """The board's virtual ticks per second: the SoC catalog's cpu-tick clock."""
    from fujimod.emulator.catalog import resolve_reference
    clocks = resolve_reference(camera.catalog.data['body_id'], camera.catalog.firmware_id)['soc']['clocks']
    return next(clock['frequency_hz'] for clock in clocks if clock['id'] == 'cpu-tick')


@contextmanager
def _threadx_ready_waits(camera, declared, label):
    if declared.get('kernel') != 'threadx-smp':
        raise NotImplementedError(f"No ready-wait reader for the {declared.get('kernel')} kernel")
    name = declared['names'].get(label)
    if name is None:
        raise NotImplementedError(f'The walkthrough catalog names no kernel thread for {label}')
    board = camera.board
    word = lambda address: int.from_bytes(bytes(board.read_memory(address, 4)), 'little')
    found = threadx_threads(word, board.read_memory, declared['created_list']).get(name, ())
    if len(found) != 1:
        raise ValueError(f'{len(found)} ThreadX threads are named {name}')
    waits = ThreadXReadyWaits(word, lambda: board.virtual_ticks, tcb=found[0], current=declared['current'],
                              cores=declared['cores'], ticks_per_second=tick_rate(camera))
    waits.observe()
    try:
        with camera.probing(waits.observe):
            yield waits
    finally:
        waits.finish()


@contextmanager
def ready_waits(camera, label='main_ui'):
    """Measure `label`'s ready waits through the camera work in the block."""
    declared = _declared_threads(camera)
    if declared is not None:
        with _threadx_ready_waits(camera, declared, label) as waits:
            yield waits
        return
    board = camera.board
    waits = ReadyWaits(
        lambda address: int.from_bytes(bytes(board.read_memory(address, 4, 0)), 'little'),
        lambda address: bytes(board.read_memory(address, 1, 0))[0],
        lambda: board.virtual_ticks,
        tcb=_task_row(camera, label), running_word=camera.symbols['kernel0_running_task'])
    wait_until = camera.wait_until

    def observed_wait(predicate, description, *args, **options):
        def observed():
            waits.observe()
            return predicate()
        return wait_until(observed, description, *args, **options)

    camera.wait_until = observed_wait
    try:
        yield waits
    finally:
        del camera.wait_until
        waits.finish()
