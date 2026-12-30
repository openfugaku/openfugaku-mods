"""lib/film-tables' resident table (resident.c) on the host: a still reads a table computed where the setting
changed and computes one itself only when it comes before the work does (resident_late)."""
import ctypes as ct
import re
import threading
import time
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject  # noqa: E402

ENTRIES = int(re.search(r'#define RESIDENT_ENTRIES (\d+)u', (HERE.parent / 'resident.h').read_text())[1])
KEYS = tuple(range(1, ENTRIES + 1))
NEW = ENTRIES + 1

RESERVE = ct.CFUNCTYPE(ct.c_void_p, ct.c_uint)
RELEASE = ct.CFUNCTYPE(None, ct.c_void_p)
BUILD = ct.CFUNCTYPE(ct.c_int, ct.c_uint, ct.POINTER(ct.c_uint))
SCHEDULE = ct.CFUNCTYPE(None)
CLOCK = ct.CFUNCTYPE(ct.c_uint)
WAIT_MS = int(re.search(r'#define RESIDENT_WAIT_MS (\d+)u', (HERE.parent / 'resident.h').read_text())[1])
TICK_MS = 10                                   # the EXR II kernel clock's step, and the longest one-tick sleep


class Ops(ct.Structure):
    _fields_ = [('reserve', RESERVE), ('release', RELEASE), ('build', BUILD), ('schedule', SCHEDULE),
                ('schedule_release', SCHEDULE), ('wait', SCHEDULE), ('milliseconds', CLOCK)]


class Camera:
    """resident.c with counted storage: a table's one word is its key."""

    def __init__(self):
        obj = HostObject(HERE.parent / 'resident.c', ('-fPIC', '-O2', '-Wall', '-Wextra', '-Werror'), (HERE.parent,),
                         optional_warnings=False)
        self.dll = ct.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('film_tables_resident', (obj,)))))
        self.dll.resident_join.restype = ct.POINTER(ct.c_uint)
        self.live, self.scheduled, self.builds, self.fail, self.during_build = {}, 0, [], False, None
        self.release_scheduled = self.most_live = 0
        self.waiting = threading.Event()
        self.capacity = None
        self.now = 0xffffff80                       # the clock wraps inside the first waits
        self.ops = Ops(RESERVE(self.reserve), RELEASE(self.release), BUILD(self.build), SCHEDULE(self.schedule),
                       SCHEDULE(self.schedule_release), SCHEDULE(self.wait), CLOCK(lambda: self.now & 0xffffffff))
        self.dll.resident_init(ct.byref(self.ops))

    def reserve(self, key):
        if self.capacity is not None and len(self.live) >= self.capacity:
            return 0
        block = (ct.c_uint * 1)()
        self.live[ct.addressof(block)] = block
        self.most_live = max(self.most_live, len(self.live))
        return ct.addressof(block)

    def release(self, address):
        if address:
            del self.live[address]

    def build(self, key, out):
        if self.during_build:
            hook, self.during_build = self.during_build, None
            hook()
        self.builds.append(key)
        out[0] = key
        return -1 if self.fail else 0

    def schedule(self):
        self.scheduled += 1

    def schedule_release(self):
        self.release_scheduled += 1

    def wait(self):
        self.now += TICK_MS
        self.waiting.set()
        if threading.current_thread() is not threading.main_thread():
            time.sleep(0.001)

    def work_with_a_still(self, key):
        """The worker builds, and a still for `key` starts on its own task halfway. What the still's walk read."""
        read = []
        still = threading.Thread(target=lambda: read.append(self.still(key)))

        def interrupt():
            still.start()
            assert self.waiting.wait(10), "the still did not wait for the build"
        self.waiting.clear()
        self.during_build = interrupt
        self.work()
        still.join(10)
        return read[0]

    def release_due(self):
        """The delayed release's timer fires."""
        if self.release_scheduled:
            self.release_scheduled = 0
            self.dll.resident_release()

    def want(self, key):
        self.dll.resident_want(key)

    def work(self):
        """The worker task: runs the work once if it was scheduled."""
        if self.scheduled:
            self.scheduled = 0
            self.dll.resident_work()

    def still(self, key):
        """One still: join, the walk's read of the table, finish. The key the walk read, or None without a table."""
        table = self.dll.resident_join(key)
        found = table[0] if table else None
        self.dll.resident_finish()
        return found

    def count(self, name):
        return ct.c_uint.in_dll(self.dll, name).value


@pytest.fixture
def camera():
    return Camera()


def test_a_still_after_a_change_reads_the_table_work_computed(camera):
    camera.want(0x0f80)
    camera.work()
    assert camera.builds == [0x0f80]
    assert [camera.still(0x0f80) for _ in range(3)] == [0x0f80] * 3
    assert camera.builds == [0x0f80] and camera.count('resident_late') == 0 and len(camera.live) == 1


def test_the_same_setting_reported_again_schedules_nothing(camera):
    camera.want(0x0f80)
    camera.work()
    for _ in range(100):
        camera.want(0x0f80)
    assert camera.scheduled == 0


def test_a_burst_computes_nothing(camera):
    camera.want(0x1180)
    camera.work()
    assert [camera.still(0x1180) for _ in range(20)] == [0x1180] * 20
    assert camera.builds == [0x1180] and camera.count('resident_late') == 0


def test_a_color_change_recomputes_once_off_the_still(camera):
    for key in (0x0f80, 0x0f9a, 0x0f66):
        camera.want(key)
        camera.work()
        assert camera.still(key) == key
    assert camera.builds == [0x0f80, 0x0f9a, 0x0f66] and camera.count('resident_late') == 0
    assert len(camera.live) == ENTRIES


def test_a_development_reports_its_film_before_its_still(camera):
    """RAW CONVERSION: no live view reports the conversion's film; its development's start does, and the worker
    runs before the passes."""
    camera.want(0x0f80)
    camera.work()
    camera.want(0x1166)            # film_still_latch at the conversion's development
    camera.work()
    assert camera.still(0x1166) == 0x1166 and camera.count('resident_late') == 0


def test_a_still_before_work_ran_computes_its_own_and_leaves_the_resident_to_work(camera):
    camera.want(0x0f80)
    camera.work()
    camera.want(0x0f9a)            # the change; the shot comes before the worker
    assert camera.still(0x0f9a) == 0x0f9a
    assert camera.count('resident_late') == 1 and len(camera.live) == 1
    camera.work()                  # scheduled by the change, and again by the still's finish
    assert camera.still(0x0f9a) == 0x0f9a and camera.count('resident_late') == 1
    assert camera.builds == [0x0f80, 0x0f9a, 0x0f9a]


def test_work_never_rewrites_a_table_a_still_holds(camera):
    camera.want(0x0f80)
    camera.work()
    table = camera.dll.resident_join(0x0f80)
    camera.want(0x1180)            # the film changes while the walk runs
    camera.work()
    assert table[0] == 0x0f80 and camera.builds == [0x0f80]
    camera.dll.resident_finish()   # schedules the deferred work
    camera.work()
    assert camera.still(0x1180) == 0x1180 and camera.count('resident_late') == 0


def test_a_still_that_interrupts_work_waits_and_reads_the_whole_table(camera):
    camera.want(0x0f80)
    assert camera.work_with_a_still(0x0f80) == 0x0f80
    assert camera.builds == [0x0f80] and camera.count('resident_late') == 0
    assert camera.most_live == 1 and camera.count('resident_waited') >= 1


def test_a_still_with_a_stored_table_does_not_wait_for_another_build(camera):
    camera.want(0x0f80)
    camera.work()
    camera.want(0x1180)
    read = []

    def interrupt():
        table = camera.dll.resident_join(0x0f80)       # the walk goes on past the end of the build
        read.append(table)
    camera.during_build = interrupt
    camera.work()
    assert read[0][0] == 0x0f80 and camera.count('resident_waited') == 0
    assert camera.count('resident_late') == 0 and len(camera.live) == 1
    camera.dll.resident_finish()                       # the dropped build runs again
    camera.work()
    assert camera.still(0x1180) == 0x1180 and camera.count('resident_late') == 0


def test_a_still_never_waits_forever_for_a_stuck_build(camera):
    camera.want(0x0f80)
    seen = []
    camera.during_build = lambda: seen.append(camera.still(0x0f80))    # the build cannot go on meanwhile
    camera.work()
    assert camera.count('resident_waited') == WAIT_MS          # by the clock, not by counting sleeps
    assert seen == [None] and camera.count('resident_failed') == 1 and camera.most_live == 1
    assert camera.still(0x0f80) == 0x0f80


def test_another_film_releases_the_table_after_the_delay(camera):
    camera.want(0x0f80)
    camera.work()
    camera.want(0)                 # a film without a computed table
    camera.work()
    assert len(camera.live) == 1 and camera.release_scheduled
    camera.release_due()
    assert camera.live == {}


def test_half_press_reporting_no_table_then_the_film_builds_nothing(camera):
    """X-E2S half-press: key 0, then the selected film's key, repeatedly; the table stays and the worker builds
    nothing inside the shot (color-chrome/shooting_menu/reala_ace stalled when it did)."""
    camera.want(0x1a80)
    camera.work()
    for _ in range(5):
        camera.want(0)
        camera.want(0x1a80)
    assert camera.scheduled == 0
    camera.release_due()
    assert camera.still(0x1a80) == 0x1a80 and camera.builds == [0x1a80] and camera.count('resident_late') == 0


def test_a_failed_computation_leaves_no_table_and_no_storage(camera):
    camera.fail = True
    camera.want(0x0f80)
    camera.work()
    assert camera.still(0x0f80) is None and camera.live == {}


def test_live_view_and_development_keys_each_build_once(camera):
    """A still whose development key differs from live view's (K14: 15 builds over 4 stills) flips between two
    tables that both stay."""
    for _ in range(4):
        for key in (0x0f80, 0x2f80):           # live view's report, then the development's
            camera.want(key)
            camera.work()
            assert camera.still(key) == key
    assert camera.builds == [0x0f80, 0x2f80] and camera.count('resident_built') == 2
    assert camera.count('resident_late') == 0


def test_a_release_due_during_a_build_leaves_the_build_and_the_tables_alone(camera):
    camera.want(0x0f80)
    camera.work()
    seen = []

    def release_then_still():
        camera.want(0)
        camera.release_due()                       # comes due on another task, halfway through the build
        seen.append((len(camera.live), camera.release_scheduled, camera.count('resident_built')))
        still = threading.Thread(target=lambda: seen.append(camera.still(0x1180)))
        camera.waiting.clear()
        still.start()
        assert camera.waiting.wait(10), 'the still took the build for finished'
        seen.append(still)
    camera.want(0x1180)
    camera.during_build = release_then_still
    camera.work()
    seen[1].join(10)
    assert seen[0] == (2, 1, 1)                    # the stored table and the running build's; released later
    assert seen[2] == 0x1180 and camera.builds == [0x0f80, 0x1180] and camera.count('resident_late') == 0
    camera.release_due()
    assert not camera.live


def test_one_key_more_replaces_the_least_recently_used(camera):
    for key in KEYS:
        camera.want(key)
        camera.work()
    camera.want(KEYS[0])                       # used again: KEYS[1] is now the oldest
    assert camera.scheduled == 0
    camera.want(NEW)
    camera.work()
    kept = (KEYS[0], *KEYS[2:], NEW)
    assert sorted(camera.still(key) for key in kept) == sorted(kept)
    assert camera.count('resident_late') == 0 and len(camera.live) == ENTRIES
    assert camera.still(KEYS[1]) == KEYS[1] and camera.count('resident_late') == 1


def test_one_build_runs_at_a_time_whatever_the_still_asks_for(camera):
    """The plan holds ENTRIES tables and one more (film_tables.c)."""
    for key in KEYS:
        camera.want(key)
        camera.work()
    camera.want(NEW)
    assert camera.work_with_a_still(NEW + 1) == NEW + 1    # stored nowhere: the still computes it after the build
    assert camera.count('resident_late') == 1 and camera.most_live == ENTRIES + 1
    assert camera.still(NEW) == NEW and len(camera.live) == ENTRIES


def test_refused_storage_replaces_the_oldest_first(camera):
    camera.capacity = ENTRIES
    for key in (*KEYS, NEW):
        camera.want(key)
        camera.work()
    assert len(camera.live) == ENTRIES and camera.count('resident_built') == ENTRIES + 1
    assert camera.still(NEW) == NEW and camera.still(KEYS[0]) == KEYS[0]   # the shot computes its own
    assert camera.count('resident_failed') == 0


def test_work_that_a_still_holds_off_runs_after_it(camera):
    camera.want(0x0f80)
    camera.work()
    camera.want(0x1180)
    camera.dll.resident_join(0x0f80)
    camera.work()
    assert camera.builds == [0x0f80] and len(camera.live) == 1
    camera.dll.resident_finish()
    camera.work()
    assert camera.still(0x1180) == 0x1180 and camera.count('resident_late') == 0
    assert camera.builds == [0x0f80, 0x1180]


def test_a_still_finding_no_spare_memory_gets_its_table_from_the_released_stored_ones(camera):
    camera.capacity = ENTRIES
    for key in KEYS:
        camera.want(key)
        camera.work()
    assert camera.still(0x09) == 0x09                  # a key work never built, storage full
    assert camera.count('resident_late') == 1 and camera.count('resident_failed') == 0
    assert len(camera.live) == 0                       # the stored tables went back, the still's own too
    camera.work()                                      # finish scheduled the wanted table again
    assert camera.scheduled == 0


def test_a_table_that_cannot_be_had_at_all_is_counted(camera):
    camera.capacity = 0
    camera.want(0x0f80)
    camera.work()
    assert camera.still(0x0f80) is None
    assert camera.count('resident_failed') == 1
