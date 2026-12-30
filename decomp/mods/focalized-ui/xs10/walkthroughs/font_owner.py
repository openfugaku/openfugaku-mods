"""X-S10 3.11: two tasks are never inside stock's font engine at once.

Stock's `uilib` task draws the camera's own texts. The Focal menu rasterizes its letters with the same three calls
(configure, metrics, rasterize) from the `ui` task, which runs before `uilib` on the same core. The engine has one
workspace: a MENU press 2.7 s after a start caught `uilib` inside a letter of LANDSCAPE, which then went on with a null
bitmap, and the core stopped (emulator, 2026-12-27).

Whether the two really meet depends on microseconds, so the guides do not wait for the stop. They follow every call
from its entry to its return, and fail when a second task enters meanwhile, or when `uilib` gets the core in the middle
of a batch of the menu's letters."""
from collections import Counter
from contextlib import contextmanager

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough

from decomp.mods.focalized_ui.xs10.walkthroughs import first_menu
from emulator.viewer.xs10_311 import focal_nav as nav

ENGINE = 'ov48b_configure_font', 'ov48b_get_text_metrics', 'focal_font_rasterize'
LANGUAGE = 'ov48b_select_language'
BATCH = 'x70_glyphs_ensure'
RUNNING = 'threadx_current_threads'     # the kernel's current task of each core
RUNS, EXCLUDED, TASK_ID, TASK_NAME = 4, 0x98, 0xcc, 0xd0  # of a task: times it got a core, a bit per core it may not use
UI, UILIB = 1, 0x39
ONE_CORE = 0b1110                       # both tasks run on core 0 only, so `uilib` cannot enter beside a running `ui`
HOOK = 0xe51ff004                       # ldr pc, [pc, #-4]
CORES = range(4)


class FontCalls:
    """Every call of the font engine while the block runs."""

    def __init__(self, camera):
        self.camera, self.board = camera, camera.board
        self.counts, self.overlaps, self.shared, self.cores = Counter(), [], [], set()
        self.inside = {}                # task: (engine function, where it returns to)
        self.batch = None               # (where the batch returns to, uilib's runs at its start)
        self.uilib = None
        self.engine = {camera.mod_address(name) & ~1: name for name in ENGINE}
        self.batch_entry = camera.mod_address(BATCH) & ~1
        self.returns = set()

    def _points(self):
        for core in CORES:
            self.board.native.instruction_points(core, sorted({*self.engine, self.batch_entry, *self.returns}))

    def _returns_to(self, core):
        address = self.board.native.reg_read(core, '{"Arm32":{"R":14}}') & ~1
        if address not in self.returns:
            self.returns.add(address)
            self._points()
        return address

    def _name(self, task):
        return self.camera.read(task + TASK_NAME, 8).split(b'\0')[0].decode('ascii', 'replace').strip()

    def __call__(self, cpu, core, pc):
        pc &= ~1
        camera = self.camera
        task = camera.u32(camera.mod_address(RUNNING) + 4 * core)
        if not task:
            return
        if self.inside.get(task, (None, None))[1] == pc:
            del self.inside[task]
        if self.batch and self.batch[:2] == (task, pc):
            if self.uilib and camera.u32(self.uilib + RUNS) != self.batch[2]:
                self.shared.append(round(self.board.virtual_ticks / first_menu.TIMER_HZ, 4))
            self.batch = None
        if pc in self.engine:
            number = camera.u32(task + TASK_ID)
            if number == UILIB:
                self.uilib = task
            self.cores.add(camera.u32(task + EXCLUDED) & 0xf)
            others = [(self._name(other), call[0]) for other, call in self.inside.items() if other != task]
            if others:
                self.overlaps.append((round(self.board.virtual_ticks / first_menu.TIMER_HZ, 4), self._name(task),
                                      self.engine[pc], 'inside', *others[0]))
            self.counts[number] += 1
            self.inside[task] = self.engine[pc], self._returns_to(core)
        elif pc == self.batch_entry:
            self.batch = task, self._returns_to(core), self.uilib and camera.u32(self.uilib + RUNS)

    def check(self):
        assert not self.overlaps, f'{len(self.overlaps)} calls of the font engine inside another task\'s: {self.overlaps[:3]}'
        assert not self.shared, f'uilib ran in the middle of the menu\'s letters at {self.shared[:3]}'
        assert set(self.counts) == {UI, UILIB}, f'the guide missed a side, or a third task calls: {dict(self.counts)}'
        assert self.cores == {ONE_CORE}, f'the tasks do not share one core: excluded {self.cores}'
        _marks(self.camera)


def _marks(camera):
    """Stock's entries carry the marks, and none is left over."""
    missing = [name for name in (*ENGINE, LANGUAGE) if camera.word(camera.mod_address(name) & ~1) != HOOK]
    assert not missing, f'no mark at {missing}'
    camera.wait_until(lambda: not camera.word(camera.mod_address('FM_FocalHostXp4_fontCalls')), 'stock to leave its font')


@contextmanager
def font_calls(camera):
    board, before = camera.board, camera.board.instruction_observer
    calls = FontCalls(camera)
    calls._points()
    board.instruction_observer = calls
    try:
        yield calls
    finally:
        board.instruction_observer = before
        for core in CORES:
            board.native.instruction_points(core, [])


def _first_menu(camera, guide, seconds):
    """MENU as the first key, `seconds` after the shooting screen first showed: stock still draws its first texts."""
    with font_calls(camera) as calls, guide.step('MENU as the first key'):
        end = camera.board.virtual_ticks + round(seconds * first_menu.TIMER_HZ)
        while camera.board.virtual_ticks < end:
            camera._run(1_000_000)
        nav.open_page(camera)
        first_menu._still(camera)
    calls.check()
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('MENU at once after a start: the menu and the camera take turns with the font on the X-S10', role='test')
def menu_at_once(camera, guide):
    _first_menu(camera, guide, 0)


@walkthrough('MENU 0.3 s later: the menu and the camera take turns with the font on the X-S10', role='test')
def menu_soon(camera, guide):
    _first_menu(camera, guide, .3)


@walkthrough('MENU 0.7 s later: the menu and the camera take turns with the font on the X-S10', role='test')
def menu_later(camera, guide):
    _first_menu(camera, guide, .7)


@walkthrough('The hidden menu preparation and the camera take turns with the font on the X-S10', role='test')
def preparation(camera, guide):
    with font_calls(camera) as calls:
        with guide.step('The preparation out of sight'):
            camera.wait_until(lambda: first_menu._warm(camera, first_menu.STATE) == first_menu.DONE,
                              'the hidden preparation to end', **first_menu.PREPARED)
        with guide.step('MENU'):
            nav.open_page(camera)
            first_menu._still(camera)
        nav.close_page(camera)
        camera._wait_focal_closed()
    calls.check()
    assert camera.focal_health().error == 0


@walkthrough("A glyph job asked for in the middle of the camera's own letter starts right after it on the X-S10",
             role='test')
def in_the_middle(camera, guide):
    """The first menus rarely meet a letter of stock's any more, so this guide makes it happen: `uilib`, inside the
    engine for the shooting screen's first texts, is made to post a glyph job. The UI task takes the core at once and
    looks; it must go away, and start the job when the letter is done. The job is a harmless function of the runtime's;
    no menu is open and the hidden preparation has not begun, so no other job is under way."""
    board, address = camera.board, camera.mod_address
    # Behind the two words of the hook.
    entries = sorted((address(name) & ~1) + 8 for name in ('ov48b_get_text_metrics', 'focal_font_rasterize'))
    post, asked, job = (address(name) & ~1 for name in (
        'FM_FocalHostXp4_glyphPost', 'FM_FocalHostXp4_fontInUse', 'FM_FocalHost_fontReady'))
    scratch = [registers.R0, registers.R1, registers.R2, registers.R3, registers.R12, registers.LR, registers.CPSR]
    before, saved, events, letter_done = board.instruction_observer, [], [], []

    def points(addresses):
        for core in CORES:
            board.native.instruction_points(core, addresses)

    def note(event):
        events.append((event, board.virtual_ticks))

    def observe(cpu, core, pc):
        pc &= ~1
        number = camera.u32(camera.u32(address(RUNNING) + 4 * core) + TASK_ID)
        if pc in entries and number == UILIB and not events:
            saved.extend(cpu.reg_read(register) for register in scratch)
            letter_done.append(saved[scratch.index(registers.LR)] & ~1)
            points(sorted({pc, asked, job, *letter_done}))
            note('posted')
            cpu.reg_write(registers.R0, job | 1)
            cpu.reg_write(registers.LR, pc)
            cpu.reg_write(registers.PC, post | 1)       # the runtime is Thumb code
        elif pc in entries and number == UILIB and saved:
            for register, value in zip(scratch, saved):
                cpu.reg_write(register, value)
            saved.clear()
        elif pc in letter_done and number == UILIB:
            note('letter done')
            letter_done.clear()
        elif events and pc in (asked, job) and number == UI and events[-1][0] != 'job':
            note('asked' if pc == asked else 'job')

    points(entries)
    board.instruction_observer = observe
    try:
        with guide.step('A glyph job in the middle of a letter'):
            camera.wait_until(lambda: events and events[-1][0] == 'job', 'the glyph job to start', seconds=5)
    finally:
        board.instruction_observer = before
        points([])
    names = [name for name, _ in events]
    assert names == ['posted', 'asked', 'letter done', 'asked', 'job'], names
    assert first_menu._warm(camera, first_menu.STATE) == first_menu.IDLE, 'the hidden preparation came in between'
    waited = (events[-1][1] - events[2][1]) / first_menu.TIMER_HZ
    assert waited < .001, f'the job came {waited * 1000:.1f} ms after the letter'
    _marks(camera)
    nav.open_page(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('The Focal menu gets its letters although a mark on the camera\'s font was left over, on the X-S10',
             role='test')
def a_mark_left_over(camera, guide):
    """No path of stock's leaves one (each call returns through its hook), so the guide sets it: `uilib` seems to be
    inside for ever. But a task that sleeps is not in there, and the menu's letters come while it does."""
    count = camera.mod_address('FM_FocalHostXp4_fontCalls')

    def add(calls):
        camera.board.write_memory(count, (camera.word(count) + calls).to_bytes(4, 'little'))
    add(1)
    with font_calls(camera) as log, guide.step('MENU with a mark left over'):
        nav.open_page(camera)
        first = first_menu._still(camera)
        assert camera.word(count) == 1
    add(-1)
    log.check()
    nav.close_page(camera)
    camera._wait_focal_closed()
    with guide.step('MENU without it'):
        nav.open_page(camera)
        assert first == first_menu._still(camera), 'letters are missing'
    nav.close_page(camera)
    assert camera.focal_health().error == 0
