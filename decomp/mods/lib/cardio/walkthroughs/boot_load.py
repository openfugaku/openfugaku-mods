"""Power-on card loading back to back (pace.c, fm_cardio.h "Boot pacing").

Each guide powers the camera off and on with a realistic card: the 53 preloaded
recipes plus LEICAX (54), the LEICA X card film (213LEICA.JSN) and a
SETTINGS.JSN with C1-C3 and a hidden recipe. It then acts while FujiMod is still
reading that card: waits for the custom settings list, takes a photo,
opens RECIPES, removes the card, or turns POWER off.

Card I/O used to advance one step per 300 ms timer tick, so the 54 recipes were
ready about 37 s after REC. The EXR II bodies that report every camera-state
change (X70, X-E2, X-E2S, X-T10) load back to back. Bodies whose build links
bodies without cardio/pace still load on timers; there the guides check that everything
loads within the timer bound instead. Every time here is emulator time.

Not covered: inserting a card with the camera on. Stock starts its power-off
sequence when the card switch opens and does not cancel it when a card returns,
so the removal guide stops at the empty slot.
"""
from tools.walkthroughs.card_json import card_json
import json
from pathlib import Path
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from emulator.viewer.native_menu import TICKS_PER_SECOND
from emulator.viewer.x70_110.power import supply_released
from decomp.mods.recipes.walkthroughs._helpers import (action, assigned_file, catalog,
                                                       open_library_file, open_root, status,
                                                       wait_card)
from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.stock_settings import offset

MODS = Path(__file__).resolve().parents[3]


def _card():
    files = {}
    # LEICA X (with the LEICAX recipe) moved from card-films/optional to
    # card-films/builtin; cards still carry the file.
    for folder in (MODS/'recipes/optional/preloaded', MODS/'card-films/builtin/leica-x'):
        for path in sorted(folder.rglob('*.JSN')):
            files[str(path.relative_to(folder))] = path.read_bytes()
    files['FUJIMOD/SETTINGS.JSN'] = json.dumps({
        'recipes': {'c1': 'MONORED.JSN', 'c2': 'PORTRA4F.JSN', 'c3': 'KODACH64.JSN'},
        'recipe_marks': {'hidden': 'SEPIAXT.JSN'}}).encode('ascii')
    return files


FILES = _card()
MANY = 110


def _many():
    """The same SD card with MANY recipes: the preloaded ones again under other names."""
    files, sources = dict(FILES), sorted(name for name in FILES if '/RECIPES/' in name)
    for number in range(MANY - len(sources)):
        recipe = card_json(FILES[sources[number % len(sources)]])
        recipe['name'] = f'COPY {number:03d}'
        files[f'FUJIMOD/RECIPES/COPY{number:03d}.JSN'] = json.dumps(recipe).encode('ascii')
    return files


RECIPES = {name.rsplit('/', 1)[1]: card_json(data)['name'] for name, data in FILES.items() if '/RECIPES/' in name}
MANY_FILES = _many()
FILMS = sorted(name.rsplit('/', 1)[1] for name in FILES if '/FILMS/' in name)
# The catalog was ready 37 s after REC at 300 ms per step; back to back it takes
# under 2 s after REC in the emulator. The bound leaves room for slower
# emulation of the same guest work, not for a return to timer pacing.
READY_SECONDS = 6
# Without the boot pump each loader reads one step per 300 ms timer tick.
TIMER_READY_SECONDS = 90
SHUTDOWN_SECONDS = 3
PACE_RUNNING, PACE_STOPPED, PACE_DONE, PACE_REMOVED, PACE_LIMIT = 1, 2, 1, 4, 5
FILM_DONE = 4   # lib/films/files: WAIT, LISTING, READING, READ_FILE, DONE, FAILED (main-sync added READ_FILE)


# Per-task stack high-water marks, as recipes-freeze measures them: stock fills
# a new task's stack with its id byte (dispatch_create_task); the bytes above
# the guard words still holding it were never used since power on.
SLOT_STRIDE, SLOTS_OFFSET, TASKS = 0x2c, 0x184, 0x6f
UI_TASK, TIMER_TASK, UILIB_TASK = 1, 9, 0x21
MINIMUM_HEADROOM = 1024
# Without the boot pump the loader runs on the timer task's own 300 ms tick, so
# that task's high-water mark is lower than the pump leaves it: 552 bytes
# untouched on the unpaced X100T, against the paced floor of 1024 below. The
# 1024 floor still guards the pump's timer-task work; unpaced bodies keep a
# 512-byte floor for the timer task so growth toward its 16-byte guard is still
# caught (the UI and UILib tasks keep 1024 on every body).
TIMER_UNPACED_HEADROOM = 512


def task_stacks(camera):
    """Untouched stack bytes per task with an active stack guard."""
    result = {}
    for interface in (0, 1):
        methods = camera.word(camera.symbols['dispatch_interfaces'] + 4 * interface)
        if not methods:
            continue
        for task in range(1, TASKS + 1):
            slot = methods + SLOTS_OFFSET + SLOT_STRIDE * (task - 1)
            active, pointer = camera.word(slot), camera.word(slot + 0xc)
            if task in result or not active or not pointer or not camera.word(active):
                continue
            base = camera.word(pointer)
            if not base or any(camera.word(base + 4 * i) != task * 0x01010101 for i in range(4)):
                continue
            data = bytes(camera.board.read_memory(base + 16, 0x2000, 0))
            untouched = 0
            while untouched < len(data) and data[untouched] == task & 0xff:
                untouched += 1
            result[task] = untouched
    return result


def seconds(camera, since):
    return (camera.board.virtual_ticks - since) / TICKS_PER_SECOND


def pace(camera):
    raw = camera.board.read_memory(camera.symbols['FM_cardioPaceStatus'], 36, 0)
    return dict(zip(('state', 'reason', 'start_error', 'periods', 'active_periods', 'steps',
                     'waits_mode', 'waits_busy', 'waits_stock'), struct.unpack('<3i6I', raw)))


def stopped(camera):
    current = pace(camera)
    return current['state'] == PACE_STOPPED and current['reason'] != 0


def powered_off(camera):
    """The board switched itself off: some bodies (the X100T 1.11) cut power
    through a device rather than releasing the FFF88084 hold, and the run then
    stops without a supply-off error."""
    return bool(card_json(camera.board.native.observation()).get('power_off'))


def wait_supply_off(camera, seconds=3.0):
    """Stock's card-switch path powers the body off; that is the end state here."""
    try:
        camera.wait_until(lambda: supply_released(camera.board) or powered_off(camera),
                          'stock powers the camera off', seconds=seconds, track_frames=False)
    except RuntimeError:
        if not powered_off(camera):
            raise


def films(camera):
    state, ticks, busy_ticks, timer_status, seen, candidates, following, loaded = struct.unpack(
        '<8i', camera.board.read_memory(camera.symbols['FM_filmFiles'], 32, 0))
    return dict(state=state, seen=seen, candidates=candidates, loaded=loaded)


def loaded(camera):
    current = status(camera)
    return current['ready'] and not current['busy']


def power_on(camera, guide, label):
    """POWER off and on; returns the guest tick of idle REC after the boot."""
    with guide.fixture(f'Turn POWER off and on {label}'):
        camera.power_cycle()
    since = camera.board.virtual_ticks
    print('BOOT LOAD idle REC', round(since / TICKS_PER_SECOND, 3), 's after POWER', flush=True)
    camera.wait_until(lambda: status(camera)['busy'] or status(camera)['ready'],
                      'recipes boot loader started', seconds=3)
    return since


def ready_seconds(camera):
    """The load bound: back to back with the boot pump, on timers without it."""
    return READY_SECONDS if paced(camera) else TIMER_READY_SECONDS


def wait_card_loaded(camera, timeline=None):
    def done():
        if timeline is not None:
            timeline.sample()
        return loaded(camera)
    try:
        camera.wait_until(done, 'RECIPES catalog loaded', seconds=ready_seconds(camera))
    except (TimeoutError, RuntimeError) as error:
        # A native wait that runs out raises RuntimeError (see wait-stall.json).
        raise AssertionError(f'RECIPES did not load: recipes={status(camera)}, films={films(camera)}, '
                             f'pace={pace(camera) if paced(camera) else "unpaced"}') from error


class LoadTimeline:
    """How much of a load is SD card jobs and how much is time between them.

    The wait's predicate reads the queue owner, so the wait stops at each
    change of it: the edges are exact guest times, not samples."""

    def __init__(self, camera, since):
        self.camera, self.since, self.edges, self.listed = camera, since, [], None

    def sample(self):
        busy = self.camera.word(self.camera.symbols['FM_cardioActive']) != 0
        now = self.camera.board.virtual_ticks
        if not self.edges or self.edges[-1][1] != busy:
            self.edges.append((now, busy))
        if self.listed is None and status(self.camera)['count']:
            self.listed = now

    def report(self):
        jobs = [(start, end) for (start, busy), (end, _) in zip(self.edges, self.edges[1:]) if busy]
        gaps = [(after - end) / TICKS_PER_SECOND for (_, end), (after, _) in zip(jobs, jobs[1:])]
        return dict(jobs=len(jobs), card_seconds=sum(end - start for start, end in jobs) / TICKS_PER_SECOND,
                    gap_seconds=sum(gaps), longest_gap=max(gaps, default=0),
                    median_gap=sorted(gaps)[len(gaps) // 2] if gaps else 0,
                    first_job=seconds_at(jobs[0][0], self.since) if jobs else None,
                    listed=seconds_at(self.listed, self.since) if self.listed else None)


def seconds_at(tick, since):
    return (tick - since) / TICKS_PER_SECOND


def assert_card_loaded(camera, guide, since):
    timeline = LoadTimeline(camera, since)
    wait_card_loaded(camera, timeline)
    ready = seconds(camera, since)
    print('BOOT LOAD timeline', timeline.report(), flush=True)
    with guide.step('View every recipe, film and pin from the card'):
        current = status(camera)
        assert current['result'] >= 0 and current['count'] == len(RECIPES) == 54, current
        rows = catalog(camera)
        assert {row['file']: row['name'] for row in rows} == RECIPES, rows
        assert all(row['folder'] == 1 for row in rows), rows
        current_films = films(camera)
        assert current_films['state'] == FILM_DONE and current_films['loaded'] == len(FILMS) == 1, current_films
        pins = [assigned_file(camera, slot) for slot in range(1, 4)]
        assert pins == ['MONORED.JSN', 'PORTRA4F.JSN', 'KODACH64.JSN'], pins
    guide.report['recipes_ready_seconds'] = ready
    if not paced(camera):
        guide.report['pace'] = 'unpaced'
        print('BOOT LOAD recipes ready', round(ready, 3), 's after idle REC on loader timers', flush=True)
        return ready
    camera.wait_until(lambda: stopped(camera), 'boot pump finished', seconds=1)
    assert pace(camera)['reason'] == PACE_DONE, pace(camera)
    guide.report['pace'] = pace(camera)
    print('BOOT LOAD recipes ready', round(ready, 3), 's after idle REC; pace', pace(camera), flush=True)
    return ready


def paced(camera):
    """Builds before the boot pump have no pace status (stack and removal baselines)."""
    return 'FM_cardioPaceStatus' in camera.symbols


def stack_headroom(camera, task):
    """The floor of untouched stack bytes a watched task must keep."""
    if task == TIMER_TASK and not paced(camera):
        return TIMER_UNPACED_HEADROOM
    return MINIMUM_HEADROOM


def assert_loading(camera, what):
    if paced(camera):
        camera.wait_until(lambda: pace(camera)['state'] == PACE_RUNNING,
                          'boot pump running for ' + what, seconds=2)
    current = status(camera)
    assert current['busy'] and not current['ready'] and (
        not paced(camera) or pace(camera)['state'] == PACE_RUNNING), (
        what + ' must happen while the card loads', current, paced(camera) and pace(camera))


@needs_built('recipes')
@card_files(FILES)
@walkthrough('Power on with 54 recipes and a card film: everything loads', role='test')
def ready(camera, guide):
    camera.set_focus_mode('mf')
    since = power_on(camera, guide, 'with 54 recipes and a card film')
    assert_card_loaded(camera, guide, since)


@needs_built('recipes')
@card_files(MANY_FILES)
@walkthrough('Power on with 110 recipes: the list is ready', role='test')
def ready_many(camera, guide):
    camera.set_focus_mode('mf')
    since = power_on(camera, guide, 'with 110 recipes and a card film')
    timeline = LoadTimeline(camera, since)
    wait_card_loaded(camera, timeline)
    guide.report['recipes_ready_seconds'] = seconds(camera, since)
    with guide.step('View every recipe from the SD card'):
        current = status(camera)
        assert current['result'] >= 0 and current['count'] == MANY, current
        assert all(row['name'] for row in catalog(camera)), catalog(camera)
    print('BOOT LOAD 110 recipes ready', round(seconds(camera, since), 3), timeline.report(), flush=True)


@needs_built('recipes')
@card_files(FILES)
@walkthrough('Task stacks after the power-on card load', role='test')
def stacks(camera, guide):
    """Stack high-water marks once the card is loaded. Builds without the boot
    pump take about 37 s to load it; this guide waits for either."""
    camera.set_focus_mode('mf')
    power_on(camera, guide, 'with 54 recipes and a card film')
    camera.wait_until(lambda: loaded(camera), 'RECIPES catalog loaded', seconds=60)
    with guide.step('Card loaded'):
        assert status(camera)['count'] == len(RECIPES), status(camera)
    stacks = task_stacks(camera)
    watched = {task: stacks.get(task) for task in (UI_TASK, TIMER_TASK, UILIB_TASK)}
    guide.report['task_stack_untouched'] = {str(t): v for t, v in stacks.items()}
    print('BOOT LOAD STACK untouched bytes', watched, flush=True)
    assert all(v is not None and v >= stack_headroom(camera, task)
               for task, v in watched.items()), watched


@needs_built('recipes')
@card_files(FILES)
@walkthrough('Take a photo while the card loads: it saves as quickly as after loading', role='test')
def shot(camera, guide):
    camera.set_focus_mode('mf')
    since = power_on(camera, guide, 'with 54 recipes and a card film')
    assert_loading(camera, 'The first photo')
    with guide.step('Press the shutter while the card loads'):
        during = camera.take_photo()
        assert during['path'] and during['bytes'] > 0
    first = save_seconds(camera)
    assert_card_loaded(camera, guide, since)
    camera.return_to_shooting()
    with guide.step('Press the shutter after loading'):
        after = camera.take_photo()
        assert after['path'] and after['path'] != during['path']
    second = save_seconds(camera)
    guide.report['save_seconds'] = dict(during_load=first, after_load=second)
    print('BOOT LOAD photo saved in', round(first, 3), 's during the load,', round(second, 3), 's after', flush=True)
    assert first <= second * 1.2 + 0.05, ('a photo taken while the card loads saved more slowly', first, second)


def save_seconds(camera):
    """Shutter capture start to the new JPEG complete on the card."""
    start = camera.guide.report['capture_starts'][-1]['virtual_ticks']
    saved = camera.guide.report['photos'][-1]['virtual_ticks']
    return (saved - start) / TICKS_PER_SECOND


@needs_built('recipes')
@card_files(FILES)
@walkthrough('Control: the first photo after power on, taken once the card has loaded', role='test')
def shot_after_load(camera, guide):
    camera.set_focus_mode('mf')
    power_on(camera, guide, 'with 54 recipes and a card film')
    camera.wait_until(lambda: loaded(camera), 'RECIPES catalog loaded', seconds=60)
    camera.return_to_shooting()
    with guide.step('Press the shutter after loading'):
        photo = camera.take_photo()
        assert photo['path'] and photo['bytes'] > 0
    guide.report['save_seconds'] = save_seconds(camera)
    print('BOOT LOAD first photo after loading saved in', round(save_seconds(camera), 3), 's', flush=True)


@needs_built('recipes')
@card_files(FILES)
@walkthrough('Shoot a burst while the SD card loads: every frame saves', role='test')
def burst(camera, guide):
    from tools.walkthroughs.drive import hold_burst, select_burst_drive, select_single_drive
    camera.set_focus_mode('mf')
    select_burst_drive(camera, guide)
    power_on(camera, guide, 'with 54 recipes and a card film')
    assert_loading(camera, 'The burst')
    paths = hold_burst(camera, guide, 3)
    assert len(paths) >= 3 and len(set(paths)) == len(paths), paths
    # The guide ends here: in the emulator X70 1.10 never returns to idle REC
    # after a burst that follows a power cycle, also once the SD card has
    # loaded, and every loader waits for idle REC.


@needs_built('recipes')
@card_files(FILES)
@walkthrough('Open and close Q while the SD card loads: it answers and the load finishes', role='test')
def open_q(camera, guide):
    camera.set_focus_mode('mf')
    since = power_on(camera, guide, 'with 54 recipes and a card film')
    assert_loading(camera, 'Q')
    with guide.step('Press Q while the SD card loads'):
        camera.press('q', navigation=True)
    with guide.step('Move in Q, then close it'):
        camera.press('right', navigation=True)
        camera.press('q', navigation=True)
    camera.return_to_shooting()
    assert_card_loaded(camera, guide, since)


@needs_built('recipes')
@card_files(FILES)
@walkthrough('Open RECIPES while the card loads, then load a recipe from it', role='test')
def open_recipes(camera, guide):
    camera.set_focus_mode('mf')
    since = power_on(camera, guide, 'with 54 recipes and a card film')
    assert_loading(camera, 'Opening RECIPES')
    open_root(camera, guide)
    assert_card_loaded(camera, guide, since)
    # The v3 library views list settings by name; open the library row, then
    # load it through SELECT AS CURRENT on its setting page.
    open_library_file(camera, guide, 'KODAKCN.JSN')
    action(camera, guide, 'recipes_setting_select')
    wait_card(camera)
    camera.return_to_shooting()
    with guide.step('View the loaded recipe in shooting'):
        settings = camera.symbols['ui_input_settings']
        signed = lambda value: value - (1 << 32) if value >= 1 << 31 else value
        # The film-simulation and WB-shift words move between bodies (fsim
        # X70 +0x8c, X100T +0x88; wb_compensation[0] follows white_balance).
        fsim = offset(camera, 'fsim')
        wb_shift = offset(camera, 'white_balance') + 8
        assert camera.word(settings + fsim) == 13, (fsim, camera.word(settings + fsim))
        assert (signed(camera.word(settings + wb_shift)), signed(camera.word(settings + wb_shift + 4))) == (6, -7)
        name = bytes(camera.board.read_memory(camera.symbols['recipes_loaded_file'], 13, 0)).split(b'\0')[0]
        assert name == b'KODAKCN.JSN', name


@needs_built('recipes')
@card_files(FILES)
@walkthrough('Remove the card while it loads: loading stops cleanly', role='test')
def removed(camera, guide):
    from tools.emulator.prepare.card import CardFiles
    camera.set_focus_mode('mf')
    with guide.step('REC before power on'):
        pass
    power_on(camera, guide, 'with 54 recipes and a card film')
    # The emulated SD host fails the run on any command after the contacts
    # open and before stock notices the removal, which a real host reports
    # to stock as a timeout. So the card leaves at idle REC, while every
    # loader is still loading but before their first request (about 0.8 s
    # later), not between two files.
    assert_loading(camera, 'The removal')
    CardFiles.for_board(camera.board).set_inserted(False)
    try:
        if paced(camera):
            camera.wait_until(lambda: stopped(camera), 'boot pump stopped', seconds=2)
            # The contacts can open after the pump's last step; RECIPES then
            # abandons the card and reports ready with nothing loaded.
            assert pace(camera)['reason'] in (PACE_REMOVED, PACE_DONE), pace(camera)
        camera.wait_until(lambda: not status(camera)['busy'], 'recipes abandoned their card', seconds=2)
    except RuntimeError:
        # Stock's card-switch path can switch the body off first.
        if not powered_off(camera):
            raise
    else:
        wait_supply_off(camera)
    current = status(camera)
    assert current['count'] == 0 and current['result'] >= 0, current


@needs_built('recipes')
@card_files(FILES)
@walkthrough('Turn POWER off while the card loads: the camera turns off in time and loads again', role='test')
def power_off(camera, guide):
    camera.set_focus_mode('mf')
    power_on(camera, guide, 'with 54 recipes and a card film')
    assert_loading(camera, 'POWER OFF')
    start = camera.board.virtual_ticks
    old = camera.board
    since = power_on(camera, guide, 'while the card loads')
    shutdown = (old.virtual_ticks - start) / TICKS_PER_SECOND
    guide.report['shutdown_seconds'] = shutdown
    print('BOOT LOAD POWER OFF released the supply hold after', round(shutdown, 3), 's', flush=True)
    assert shutdown <= SHUTDOWN_SECONDS, ('POWER OFF during the card load took too long', shutdown)
    assert_card_loaded(camera, guide, since)


@needs_built('recipes')
@needs_linked('FM_cardioPaceStatus')
@card_files(FILES)
@walkthrough('Power on without a card: the boot pump stops on its own', role='test')
def no_card(camera, guide):
    """With no card the pump used to run at 200 Hz for the whole session,
    sampling card presence every 5 ms. It now stops when a wake finds every
    loader has given up (DONE), or at the latest after 30 s of idle REC
    (LIMIT, pace.c; test_pace covers a loader that never gives up)."""
    camera.set_focus_mode('mf')
    with guide.fixture('Turn POWER off, take the card out and turn it on'):
        camera.power_cycle(card_present=False)
    since = camera.board.virtual_ticks
    camera.wait_until(lambda: stopped(camera), 'boot pump stopped', seconds=40)
    with guide.step('The boot pump stopped; nothing was loaded from a card'):
        current = pace(camera)
        assert current['reason'] in (PACE_DONE, PACE_LIMIT), current
        assert not status(camera)['ready'] or status(camera)['count'] == 0, status(camera)
    guide.report['pace'] = pace(camera)
    print('BOOT LOAD no card: pump stopped after', round(seconds(camera, since), 3), 's', pace(camera), flush=True)


@needs_built('recipes')
@needs_linked('FM_cardioPaceStatus')
@card_files(FILES)
@walkthrough('Power on into playback: the boot pump stops on its own, the card loads in REC', role='test')
def playback(camera, guide):
    """Left in playback, the pump waits without sampling card presence and
    stops 60 s after power on; the loaders then finish on their own timers."""
    camera.set_focus_mode('mf')
    power_on(camera, guide, 'with 54 recipes and a card film')
    assert_loading(camera, 'PLAYBACK')
    with guide.step('Press PLAYBACK while the card loads'):
        camera.press('play')
    camera.wait_until(lambda: stopped(camera), 'boot pump stopped', seconds=70,
                      track_frames=False)
    with guide.step('The boot pump stopped in playback'):
        assert pace(camera)['reason'] == PACE_LIMIT, pace(camera)
    with guide.step('Back in REC the card loads on the loaders\' own timers'):
        camera.press('play')
        camera.return_to_shooting()
        camera.wait_until(lambda: status(camera)['count'] == len(RECIPES),
                          'RECIPES catalog loaded', seconds=60, track_frames=False)
        assert status(camera)['count'] == len(RECIPES), status(camera)
