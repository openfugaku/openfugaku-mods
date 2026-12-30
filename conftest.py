"""Resolve bare test helpers beside the test importing them."""
from importlib.abc import MetaPathFinder
from importlib.machinery import PathFinder
from pathlib import Path
import contextlib
import functools
import os
try:
    import resource
except ImportError:
    resource = None
import signal
import subprocess
import sys
import threading
import time

import pytest


ROOT = Path(__file__).resolve().parent
# Tests build host C with `cc` or $CC. mise.toml puts tools/host-cc first on
# PATH, where the system compiler's AddressSanitizer deadlocks before main on
# macOS 27; direct pytest runs get the same compiler here.
_HOST_CC = ROOT / "tools/host-cc"
if os.environ.get("PATH", "").split(os.pathsep)[0] != str(_HOST_CC):
    os.environ["PATH"] = os.pathsep.join((str(_HOST_CC), os.environ.get("PATH", "")))
os.environ.setdefault("CC", str(_HOST_CC / "cc"))
# Mesa's software renderers otherwise start a thread for every host CPU at a worker's first
# rendering context. tools/walkthroughs/__main__.py sets the same default, but a test selection
# that imports it late, or never, has already created a device. An explicit value is kept.
os.environ.setdefault("LP_NUM_THREADS", "1")
FOCALIZED_TEST_CPU_SECONDS = 60
_FOCALIZED_CPU_START = pytest.StashKey[float]()
_FOCALIZED_CPU_LIMIT = pytest.StashKey[float]()
_FOCALIZED_OVER_LIMIT = pytest.StashKey[bool]()
_FOCALIZED_FAILED = pytest.StashKey[bool]()
_FOCALIZED_IN_PHASE = pytest.StashKey[bool]()
_FOCALIZED_SPENT = pytest.StashKey[float]()
_FOCALIZED_BUILDS = pytest.StashKey[object]()
_WATCHDOG = pytest.StashKey[subprocess.Popen]()
FOCALIZED_TEST_PATHS = (
    Path("decomp/mods/focalized-ui/tests"),
    *(Path("decomp/mods/lib") / library / "tests" for library in
      ("gl", "focal/gl-renderer", "focal/layer-layout", "focal/ui", "glyphs", "vectors", "icons", "menu-extract", "stack-call")),
    Path("tools/focalized_ui"),
)
_FOCALIZED_WATCHDOG = """
import os, select, signal, sys, time
import psutil

# One watchdog serves every Focalized UI test of a pytest process. The test
# process writes lines: "begin LIMIT START NODEID" when a test starts, its
# reaped children's CPU seconds while it runs, and "end" when it finishes,
# which is acknowledged on stdout. An empty read means the session ended.
# "build" and "built SECONDS REAPED" enclose a shared host build. Its time is
# not the test's, and is known only once it ends, so nothing is judged between.
parent = int(sys.argv[1])
root = psutil.Process(parent)
pending = b""
test = None  # (limit, start, node) of the running test
reaped = 0.0
building, built = False, 0.0


def busy(times):
    return times.user + times.system


def descendants():
    try:
        children = root.children(recursive=True)
    except psutil.Error:  # A process exited during the walk.
        return []
    return [process for process in children if process.pid != os.getpid()]


def spent():
    total = busy(root.cpu_times()) + reaped - test[1] - built
    for process in descendants():
        try:
            total += busy(process.cpu_times())
        except psutil.Error:
            pass
    return total


def read():
    global pending, test, reaped, building, built
    data = os.read(0, 4096)
    if not data:
        sys.exit(0)
    *lines, pending = (pending + data).split(b"\\n")
    for line in lines:
        if line.startswith(b"begin "):
            limit, start, node = line[6:].decode().split(" ", 2)
            test, reaped = (float(limit), float(start), node), 0.0
            building, built = False, 0.0
        elif line == b"end":
            test = None
            os.write(1, b"\\n")
        elif line == b"build":
            building = True
        elif line.startswith(b"built "):
            seconds, reaped = map(float, line[6:].split())
            building, built = False, built + seconds
        elif test is not None:
            reaped = float(line)


while True:
    # Poll live children at the sampling interval. A begin message and its
    # initial CPU reading used to trigger two process-tree walks even for a
    # skipped test. Teardown still checks the final CPU time in the parent.
    if test is None:
        read()
        next_poll = time.monotonic() + 0.1
        continue
    remaining = next_poll - time.monotonic()
    if remaining > 0 and select.select([0], [], [], remaining)[0]:
        read()
        continue
    next_poll = time.monotonic() + 0.1
    if building or (seconds := spent()) <= test[0]:
        continue
    print(f"Timeout: Focalized UI test used {seconds:.1f} CPU seconds including setup, "
          f"and shared host builds another {built:.1f}: {test[2]}", file=sys.stderr, flush=True)
    # The test process reads this once the signal arrives.
    os.write(1, f"{seconds}\\n".encode())
    for process in descendants():
        try:
            process.kill()
        except psutil.Error:
            pass
    # The test fails and its worker goes on; a test stuck in native code
    # that ignores the request for 5 s is stopped with its worker.
    os.kill(parent, signal.SIGUSR1)
    node, deadline = test[2], time.monotonic() + 5
    while test is not None and test[2] == node and time.monotonic() < deadline:
        if select.select([0], [], [], 0.1)[0]:
            read()
    if test is not None and test[2] == node:
        os.kill(parent, signal.SIGTERM)
        break
"""


def _focalized_watchdog(config):
    """Keep one watchdog per worker even when tools.test_memory clears caches."""
    if _WATCHDOG not in config.stash:
        process = subprocess.Popen([sys.executable, "-c", _FOCALIZED_WATCHDOG, str(os.getpid())],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)

        def stop():
            process.stdin.close()
            process.wait()
            process.stdout.close()

        config.add_cleanup(stop)
        config.stash[_WATCHDOG] = process
    return config.stash[_WATCHDOG]


def _focalized_ui_test(item):
    relative = item.path.relative_to(ROOT)
    return any(relative.is_relative_to(path) for path in FOCALIZED_TEST_PATHS)


def _cpu(who):
    if resource is None:
        return time.process_time() if who == 0 else 0.0
    usage = resource.getrusage(who)
    return usage.ru_utime + usage.ru_stime


def _reaped_children_cpu():
    if resource is None:
        return b"0.0\n"
    return f"{_cpu(resource.RUSAGE_CHILDREN)}\n".encode()


# X-T20 graph-board sessions can pass the global 60 s. A module that measured its tests sets its
# own limit; the others get this one. The thread method stops a hung session, which the signal
# method does not.
XT20_GRAPH_TIMEOUT_SECONDS = 2700


@functools.cache
def _xt20_graph_module(path):
    return "FUJIMOD_XT20_GRAPH_TEST" in path.read_text(encoding="utf-8")


# Test files measured slow on the CI donors; the list says how a file leaves it.
SLOW_FILES = Path(__file__).resolve().parent / "tools/ci/slow_tests.txt"


def _measured_slow_files():
    lines = (line.split("#", 1)[0].strip() for line in SLOW_FILES.read_text(encoding="utf-8").splitlines())
    return tuple(line for line in lines if line)


# Modules whose tests boot firmware for minutes and carry no timeout marker,
# and the measured slow files.
SLOW_NODEIDS = ("tools/test_xt5_hvf_boot.py", *_measured_slow_files())
SLOW_TIMEOUT_SECONDS = 60


def _timeout_seconds(item):
    marker = item.get_closest_marker("timeout")
    if marker is None:
        return None
    value = marker.args[0] if marker.args else marker.kwargs.get("timeout")
    return float(value) if value is not None else None


@functools.cache
def _named_collection_paths(config):
    if config.args_source != pytest.Config.ArgsSource.ARGS:
        return ()
    return tuple((config.invocation_params.dir / arg.split("::", 1)[0]).resolve()
                 for arg in config.args)


def pytest_ignore_collect(collection_path, config):
    """Collect a by-hand subtree only under a path explicitly selected within it."""
    from tools.by_hand_tests import by_hand

    if not collection_path.is_relative_to(ROOT):
        return None
    if not by_hand(collection_path.relative_to(ROOT).as_posix()):
        return None
    for path in _named_collection_paths(config):
        if not path.is_relative_to(ROOT) or not by_hand(path.relative_to(ROOT).as_posix()):
            continue
        # Pytest collapses overlapping arguments, so a broader argument may
        # have to descend through the parents of an explicitly named path.
        if collection_path.is_relative_to(path) or path.is_relative_to(collection_path):
            return None
    return True


def pytest_collection_modifyitems(items):
    for item in items:
        if item.get_closest_marker("timeout") is None and _xt20_graph_module(item.path):
            item.add_marker(pytest.mark.timeout(XT20_GRAPH_TIMEOUT_SECONDS, method="thread"))
        seconds = _timeout_seconds(item)
        if (seconds is not None and seconds > SLOW_TIMEOUT_SECONDS) or item.nodeid.startswith(SLOW_NODEIDS):
            item.add_marker(pytest.mark.slow)
        if item.nodeid.startswith("tools/test_xt5_hvf_boot.py"):
            item.add_marker(pytest.mark.hvf)


@pytest.fixture(scope="module", autouse=True)
def _registry_records_unchanged():
    """Fail the module that changes a shared firmware record, not a later one that reads it."""
    yield
    # Most modules never load the registry; do not load it for them.
    if "tools.firmware_registry" in sys.modules:
        from tools.registry_guard import check_records

        check_records()


def pytest_addoption(parser):
    parser.addini("focalized_ui_cpu_seconds", "Default CPU budget per Focalized UI test, including setup",
                  default=str(FOCALIZED_TEST_CPU_SECONDS))


def pytest_configure(config):
    from tools.build_guard import install

    install()
    config.addinivalue_line(
        "markers", "cpu_slots(count): hold up to this many CPU slots for the whole test; its "
        "time limit starts once they are held")
    config.addinivalue_line(
        "markers", "test_reads(patterns, modules=()): repository files the test file reads and modules it "
        "imports later (tools/test_nodes.py)")
    config.addinivalue_line("markers", "focalized_ui_cpu_seconds(seconds): Focalized UI CPU limit for this test")
    config.addinivalue_line(
        "markers", "firmware(firmware_id): run in a child pytest that builds only this firmware")
    config.pluginmanager.register(FirmwareChild(), "firmware-child")
    config.pluginmanager.register(CpuSlots(), "cpu-slots")


class CpuSlots:
    """A cpu_slots test waits for its slots before pytest-timeout's limit starts,
    and the builds it runs reuse them without waiting."""

    @pytest.hookimpl(wrapper=True, tryfirst=True)
    def pytest_runtest_protocol(self, item, nextitem):
        marker = item.get_closest_marker("cpu_slots")
        if marker is None:
            return (yield)
        from tools.compute import cpu
        with cpu.slots(marker.args[0], label="test jobs"):
            return (yield)


_FIRMWARE_CHILD = "FUJIMOD_TEST_FIRMWARE_CHILD"


class FirmwareChild:
    """The build module selects one firmware per process, so a test for
    another firmware runs alone in a child pytest and reports its outcome."""

    @pytest.hookimpl(tryfirst=True)
    def pytest_runtest_protocol(self, item, nextitem):
        marker = item.get_closest_marker("firmware")
        if (marker is None or item.get_closest_marker("skip") is not None
                or os.environ.get(_FIRMWARE_CHILD) == marker.args[0]):
            return None
        from _pytest.reports import TestReport
        from _pytest.outcomes import Exit
        from _pytest.runner import CallInfo
        item.ihook.pytest_runtest_logstart(nodeid=item.nodeid, location=item.location)
        start = time.time()
        keywords = {name: 1 for name in item.keywords}
        item.ihook.pytest_runtest_logreport(report=TestReport(
            item.nodeid, item.location, keywords, "passed", None, "setup", start=start, stop=start))

        def run_child():
            import tempfile
            from xml.etree import ElementTree

            with tempfile.TemporaryDirectory(prefix="firmware-pytest-") as directory:
                result = Path(directory) / "result.xml"
                # The child runs under the settings this run was started with: a
                # lane that allows each test more time allows it here too.
                overrides = [argument for setting in item.config.getoption("override_ini") or ()
                             for argument in ("-o", setting)]
                child = subprocess.run(
                    [sys.executable, "-m", "pytest", "-q", "-p", "no:cacheprovider", *overrides,
                     f"--junitxml={result}", item.nodeid], cwd=item.config.rootpath,
                    capture_output=True, text=True, env={**os.environ, _FIRMWARE_CHILD: marker.args[0]})
                if child.returncode:
                    pytest.fail(child.stdout + child.stderr, pytrace=False)
                cases = ElementTree.parse(result).findall(".//testcase")
                if not cases:
                    pytest.fail(f"The child did not report {item.nodeid}", pytrace=False)
                if len(cases) == 1:
                    skipped = cases[0].find("skipped")
                    if skipped is not None:
                        reason = skipped.get("message", "")
                        if skipped.get("type") == "pytest.xfail":
                            pytest.xfail(reason)
                        pytest.skip(reason)

        # A timeout raised while waiting for the child belongs to this item.
        # Reporting it through pytest also lets xdist finish the rest of its queue.
        call = CallInfo.from_call(run_child, when="call", reraise=(KeyboardInterrupt, Exit))
        report = item.ihook.pytest_runtest_makereport(item=item, call=call)
        item.ihook.pytest_runtest_logreport(report=report)
        # The preceding parent test kept fixtures shared with this item. Even
        # though execution ran in a child, release them for the next parent
        # item. Parent setup hooks did not run for this item, so their teardown
        # hooks (including capture/logging) cannot run; fixture finalizers can.
        teardown = CallInfo.from_call(
            lambda: item.session._setupstate.teardown_exact(nextitem),
            when="teardown", reraise=(KeyboardInterrupt, Exit))
        report = item.ihook.pytest_runtest_makereport(item=item, call=teardown)
        item.ihook.pytest_runtest_logreport(report=report)
        item.ihook.pytest_runtest_logfinish(nodeid=item.nodeid, location=item.location)
        return True


def _focalized_spent(item):
    """The test's CPU seconds as the watchdog measured them when it found the
    test over its limit. It writes them before it signals."""
    if _FOCALIZED_SPENT not in item.stash:
        item.stash[_FOCALIZED_SPENT] = float(item.config.stash[_WATCHDOG].stdout.readline())
    return item.stash[_FOCALIZED_SPENT]


def _over_limit_message(item, seconds):
    return (f"Focalized UI test used {seconds:.1f} CPU seconds including setup, more than "
            f"{item.stash[_FOCALIZED_CPU_LIMIT]:g}. Shared host builds took another "
            f"{item.stash[_FOCALIZED_BUILDS].seconds:.1f}, which are not counted.")


@pytest.hookimpl(wrapper=True)
def pytest_runtest_makereport(item, call):
    report = yield
    # Only a checkout whose registry leaves the boot ROM to its user can miss one: such a test cannot run there.
    # Starting pytest does not load the registry: a test that raised its error has.
    registry = sys.modules.get("tools.firmware_registry")
    if (registry and report.failed and call.excinfo is not None
            and call.excinfo.errisinstance(registry.BootRomMissing)):
        report.outcome = "skipped"
        report.longrepr = (*item.location[:2], f"Skipped: {call.excinfo.value}")
    # A test that catches the limit's failure still fails.
    if item.stash.get(_FOCALIZED_OVER_LIMIT, False) and report.passed and report.when != "teardown":
        report.outcome = "failed"
        report.longrepr = _over_limit_message(item, _focalized_spent(item))
    if report.when != "teardown" and report.failed:
        item.stash[_FOCALIZED_FAILED] = True
    if report.when == "teardown" and _FOCALIZED_CPU_START in item.stash:
        elapsed = (_cpu(resource.RUSAGE_SELF) + _cpu(resource.RUSAGE_CHILDREN) -
                   item.stash[_FOCALIZED_CPU_START] - item.stash[_FOCALIZED_BUILDS].seconds)
        # A test that finished between the watchdog's polls still fails.
        if (elapsed > item.stash[_FOCALIZED_CPU_LIMIT] and report.passed and
                not item.stash.get(_FOCALIZED_FAILED, False)):
            report.outcome = "failed"
            report.longrepr = _over_limit_message(item, elapsed)

        report.user_properties.extend([
            ("focalized_ui_cpu_seconds", elapsed),
            ("focalized_ui_cpu_limit_seconds", item.stash[_FOCALIZED_CPU_LIMIT]),
            ("focalized_ui_shared_build_cpu_seconds", item.stash[_FOCALIZED_BUILDS].seconds),
        ])
    return report


@pytest.hookimpl(wrapper=True, tryfirst=True)
def pytest_runtest_protocol(item):
    """The Focalized UI CPU limit covers fixtures, class setup, cleanup and every
    process the test starts, except the shared host builds of `HostBuilder`."""
    if not _focalized_ui_test(item):
        return (yield)
    from tools.compute.host_build_time import Recorder, recording

    # A separate process measures the CPU time, because native calls may hold
    # the GIL (including dlopen on macOS) and stall any in-process timer. Only
    # this process can read its reaped children's time, so a thread sends it;
    # reaping needs the GIL too, so the value is current whenever it changes.
    # The count starts here, not when the watchdog has started up.
    start = _cpu(resource.RUSAGE_SELF) + _cpu(resource.RUSAGE_CHILDREN)
    marker = item.get_closest_marker("focalized_ui_cpu_seconds")
    limit = float(marker.args[0] if marker else item.config.getini("focalized_ui_cpu_seconds"))

    if limit <= 0:
        raise ValueError("Focalized UI CPU limits must be positive")
    item.stash[_FOCALIZED_CPU_START] = start
    item.stash[_FOCALIZED_CPU_LIMIT] = limit
    watchdog = _focalized_watchdog(item.config)
    watchdog.stdin.write(f"begin {limit} {start} {item.nodeid}\n".encode())
    watchdog.stdin.write(_reaped_children_cpu())
    finished = threading.Event()
    builds = item.stash[_FOCALIZED_BUILDS] = Recorder(
        started=lambda: watchdog.stdin.write(b"build\n"),
        finished=lambda seconds: watchdog.stdin.write(
            f"built {seconds} ".encode() + _reaped_children_cpu()))

    def send_reaped_children_cpu():
        while not finished.wait(0.1):
            try:
                watchdog.stdin.write(_reaped_children_cpu())
            except OSError:
                return

    sender = threading.Thread(target=send_reaped_children_cpu, daemon=True)

    def over_limit(signum, frame):
        item.stash[_FOCALIZED_OVER_LIMIT] = True
        if item.stash.get(_FOCALIZED_IN_PHASE, False):
            pytest.fail(_over_limit_message(item, _focalized_spent(item)), pytrace=False)

    previous = signal.signal(signal.SIGUSR1, over_limit)
    sender.start()
    try:
        with recording(builds):
            return (yield)
    finally:
        finished.set()
        sender.join()
        # The acknowledgement, an empty line, means the watchdog will not signal
        # for this test. A measurement nobody read may come before it.
        watchdog.stdin.write(b"end\n")
        while watchdog.stdout.readline() not in (b"\n", b""):
            pass
        signal.signal(signal.SIGUSR1, previous)



@contextlib.contextmanager
def _focalized_phase(item):
    """The limit's failure is raised only while a setup, call or teardown phase
    runs, where pytest reports it as that phase's failure. Raised while pytest
    builds or logs a report, it would be an internal error that ends the
    session; there it is only recorded, and the report hook fails the test."""
    item.stash[_FOCALIZED_IN_PHASE] = True
    try:
        yield
    finally:
        item.stash[_FOCALIZED_IN_PHASE] = False


@pytest.hookimpl(wrapper=True, tryfirst=True)
def pytest_runtest_setup(item):
    with _focalized_phase(item):
        return (yield)


@pytest.hookimpl(wrapper=True, tryfirst=True)
def pytest_runtest_call(item):
    with _focalized_phase(item):
        return (yield)


@pytest.hookimpl(wrapper=True, tryfirst=True)
def pytest_runtest_teardown(item):
    with _focalized_phase(item):
        return (yield)

@functools.cache
def _test_source(filename):
    """Classify a code filename once; sibling existence is still checked fresh."""
    source = Path(filename)
    if source.suffix != ".py" or ROOT not in source.parents:
        return None
    relative = source.relative_to(ROOT)
    if ("tests" in relative.parts or source.name.startswith("test_")
            or source.name.endswith("_test.py")):
        return source.stem, source.parent
    return None


class TestSiblingFinder(MetaPathFinder):
    def find_spec(self, fullname, path=None, target=None):
        # A test higher in the import stack must not redirect dependencies of
        # standard modules (for example cProfile importing profile).
        if path is not None or "." in fullname or fullname in sys.stdlib_module_names:
            return None
        frame = sys._getframe(1)
        checked = set()
        while frame is not None:
            source = _test_source(frame.f_code.co_filename)
            if source is not None:
                stem, parent = source
                if stem != fullname and parent not in checked:
                    checked.add(parent)
                    module_file = parent / f"{fullname}.py"
                    package_file = parent / fullname / "__init__.py"
                    if module_file.is_file() or package_file.is_file():
                        return PathFinder.find_spec(fullname, [str(parent)])
            frame = frame.f_back
        return None


finder_position = sys.meta_path.index(PathFinder)
sys.meta_path.insert(finder_position, TestSiblingFinder())
