"""Pytest controller and xdist workers share one Ninja edge audit journal."""

from contextlib import contextmanager
import fcntl
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

import pytest

from . import ninja_audit
from .ninja_audit import ENV, PREBUILD_ENV, SESSION_ENV, duplicate_report, undeclared_requests
from decomp.mods.lib.tests import build_mode

_STATE = pytest.StashKey[tuple[str | None, Path, tempfile.TemporaryDirectory | None]]()
_BUILD_ERRORS = pytest.StashKey[list[str]]()
_PREPARATION_ERRORS = pytest.StashKey[list[str]]()
_ASKED = pytest.StashKey[list[str]]()
_NEW_BUILD = pytest.StashKey[bool]()
_OUTER_SESSION = pytest.StashKey[str | None]()
# Where the pre-build writes its progress. xdist drops a worker's output, so
# without this a long pre-build shows nothing until the first test reports.
PROGRESS_ENV = "X70_PREBUILD_LOG"
# Where the output audit's findings are written as well, so the step that ran
# pytest can end its own log with them: the audit fails a session whose tests
# all passed, unless the session only reports repeated builds.
AUDIT_REPORT_ENV = "X70_NINJA_AUDIT_REPORT"
# The ini setting that chooses what an output built more than once does to a session.
DUPLICATE_BUILDS = "ninja_duplicate_builds"


def _progress(message):
    path = os.environ.get(PROGRESS_ENV)
    if not path:
        return
    worker = os.environ.get("PYTEST_XDIST_WORKER", "main")
    with open(path, "a") as stream:
        stream.write(f"{time.strftime('%H:%M:%S')} [{worker}] {message}\n")


def pytest_addoption(parser):
    parser.addini(DUPLICATE_BUILDS, "fail (default) or report: whether a session whose tests passed fails "
                  "when Ninja built one output more than once", default="fail")


def pytest_configure(config):
    if config.getini(DUPLICATE_BUILDS) not in ("fail", "report"):
        raise pytest.UsageError(f"{DUPLICATE_BUILDS} must be fail or report")
    config.addinivalue_line("markers", "ninja_build(request): prepare a declared Ninja target before test execution")
    config.addinivalue_line("markers", "host_library(request): prepare a declared tools.ctest.ninja.HostLink "
                            "library, which holds no mod or firmware image, before test execution")
    config.addinivalue_line("markers", "requires_mod_image: test uses a compiled firmware mod image")
    worker = getattr(config, "workerinput", None)
    if worker is None:
        temporary = tempfile.TemporaryDirectory(prefix="fujimod-ninja-audit-")
        journal = Path(temporary.name).resolve()
    else:
        temporary = None
        journal = Path(worker[ENV])
    config.stash[_STATE] = os.environ.get(ENV), journal, temporary
    config.stash[_PREPARATION_ERRORS] = []
    config.stash[_ASKED] = ninja_audit.REQUESTS if worker is None else []
    if worker is not None:
        config.workeroutput['ninja_preparation_errors'] = config.stash[_PREPARATION_ERRORS]
        config.workeroutput['ninja_requests'] = ninja_audit.REQUESTS
    config.stash[_OUTER_SESSION] = os.environ.get(SESSION_ENV)
    os.environ[ENV] = os.environ[SESSION_ENV] = str(journal)


def pytest_collection_modifyitems(config, items):
    """Declared build tests skip immediately when the shared builds are off."""
    if not build_mode.disabled():
        return
    for item in items:
        if any(item.iter_markers('ninja_build')) or any(item.iter_markers('requires_mod_image')):
            if build_mode.allowed(item.path, item.nodeid):
                item.add_marker(pytest.mark.skip(reason=build_mode.REASON))
            else:
                item.stash[_NEW_BUILD] = True


def _build_host_libraries(session):
    """Build what `host_library` declares, before a test's CPU budget starts.

    These libraries hold no mod or firmware image, so they build whether or not
    mod test builds are on. The session's first worker builds each one; the test
    still requests it and reads Ninja's output path."""
    marked = [(item, marker) for item in session.items for marker in item.iter_markers('host_library')]
    if not marked:
        return
    from tools.ctest.ninja import HostBuilder, HostBuildFailure, HostLink

    declared = {}
    for item, marker in marked:
        if len(marker.args) != 1 or marker.kwargs or type(marker.args[0]) is not HostLink:
            message = ('host_library takes one tools.ctest.ninja.HostLink, a library for this computer; '
                       'a mod or firmware build is declared with ninja_build')
            item.stash.setdefault(_BUILD_ERRORS, []).append(message)
            if message not in session.config.stash[_PREPARATION_ERRORS]:
                session.config.stash[_PREPARATION_ERRORS].append(message)
            continue
        declared.setdefault(marker.args[0], []).append(item)
    if not declared:
        return
    builder = HostBuilder(Path(__file__).resolve().parents[2])
    with _session_lock(session.config.stash[_STATE][1]) as record:
        built = set(json.loads(record.read_text())) if record.is_file() else set()
        for request, items in declared.items():
            if repr(request) in built:
                continue
            began = time.monotonic()
            try:
                builder.build_library(request)
            except (HostBuildFailure, ValueError, OSError, subprocess.CalledProcessError) as error:
                message = f'Declared host library {request.name} failed: {error}'
                session.config.stash[_PREPARATION_ERRORS].append(message)
                for item in items:
                    item.stash.setdefault(_BUILD_ERRORS, []).append(message)
            else:
                built.add(repr(request))
            _progress(f'host library {request.name}: {time.monotonic() - began:.0f} s')
        record.write_text(json.dumps(sorted(built)))


def pytest_collection_finish(session):
    """Build declared targets before any test starts its runtime CPU budget."""
    if session.config.getoption('collectonly', default=False) or session.config.getoption('setupplan', default=False):
        return
    _build_host_libraries(session)
    if build_mode.disabled():
        _progress('C test builds are disabled; skipping declared build targets')
        return
    requests = {}

    def record_error(item, message):
        item.stash.setdefault(_BUILD_ERRORS, []).append(message)
        errors = session.config.stash[_PREPARATION_ERRORS]
        if message not in errors:
            errors.append(message)

    for item in session.items:
        for marker in item.iter_markers('ninja_build'):
            if len(marker.args) != 1 or marker.kwargs:
                record_error(item, 'ninja_build takes one typed request')
                continue
            request = marker.args[0]
            try:
                requests.setdefault(request, []).append(item)
            except TypeError:
                record_error(item, 'ninja_build requires a hashable typed request')
    if not requests:
        return
    # A session that declares no build never loads the builders (tools/test_startup_reads.py).
    from . import build_progress, mod_ninja, mod_ninja_check, mod_ninja_probe, mod_ninja_xpp, modassets, mod_extension
    from .ninja_graph import SubninjaConflict, run_batch

    from tools.walkthroughs import boot_ninja
    from tools import sd_v2_build
    from tools.ctest.ninja import HostBuilder, HostLink

    builders = {mod_ninja.Request: mod_ninja.build, mod_ninja_probe.Request: mod_ninja_probe.build,
                mod_ninja_check.Request: mod_ninja_check.build,
                mod_ninja_xpp.Request: mod_ninja_xpp.build, boot_ninja.CardRequest: boot_ninja.card,
                sd_v2_build.SettingsCodecsRequest: lambda _: sd_v2_build.settings_codecs(),
                HostLink: lambda request: HostBuilder(mod_ninja.mod.ROOT).build_check(request)}
    failures = (mod_ninja.mod.ModError, modassets.AssetError, mod_extension.ExtensionError,
                ValueError, subprocess.CalledProcessError, pytest.UsageError)

    def failure(request, error):
        message = f'Declared Ninja target {request!r} failed: {error}'
        for field in ('stdout', 'stderr', 'output'):
            value = getattr(error, field, None)
            if value and str(value) not in message:
                message += f'\n{field}:\n{value}'
        return message

    def prepare(pending):
        """The failure message of each request ({} when it built)."""
        failed = {}
        unsupported = [request for request in pending if type(request) not in builders]
        for request in unsupported:
            failed[request] = 'ninja_build requires a mod, ARM probe, SD card or settings codec request'
        # ARM32 mod requests extend one graph: their builds run together, so
        # each Ninja call serves all of them. Every other kind builds on its own.
        batched = [request for request in pending if type(request) is mod_ninja.Request]
        started = time.monotonic()
        _progress(f"pre-build: {len(pending)} requests, {len(batched)} of them batched")
        outcomes = run_batch([(lambda request=request: builders[type(request)](request)) for request in batched])
        conflicts = sum(isinstance(outcome, SubninjaConflict) for outcome in outcomes)
        errors = sum(isinstance(outcome, BaseException) for outcome in outcomes) - conflicts
        _progress(f"batched builds: {time.monotonic() - started:.0f} s, {errors} failed, {conflicts} to build alone")
        # A request that shared a subninja name with another builds again alone.
        alone = [request for request, outcome in zip(batched, outcomes) if isinstance(outcome, SubninjaConflict)]
        for request, outcome in zip(batched, outcomes):
            if isinstance(outcome, failures):
                failed[request] = failure(request, outcome)
            elif isinstance(outcome, BaseException) and not isinstance(outcome, SubninjaConflict):
                raise outcome
        for request in pending:
            if request in failed or (request in batched and request not in alone):
                continue
            began = time.monotonic()
            try:
                builders[type(request)](request)
            except failures as error:
                failed[request] = failure(request, error)
            _progress(f"built alone in {time.monotonic() - began:.0f} s"
                      f"{' (failed)' if request in failed else ''}: {request!r:.300}")
        for request, message in failed.items():
            _progress("failed: " + " | ".join(message.splitlines()[:6])[:1500])
        _progress(f"pre-build done: {time.monotonic() - started:.0f} s, {len(failed)} failed")
        return failed

    # This only deduplicates graph declarations and builds. Paths and finished
    # builds are read from Ninja by consumers; there is no Python result cache.
    # Every xdist worker declares the same requests: the first to arrive builds
    # them and the others find them finished in the session's journal, so the
    # session builds each once. A request that failed is not recorded: each
    # worker repeats it and reports its own failure.
    _, journal, _ = session.config.stash[_STATE]
    failed = {}
    waiting = time.monotonic()
    with build_progress.session(mod_ninja.mod.ROOT, 'pytest declared targets'), _session_lock(journal) as record:
        built = set(json.loads(record.read_text())) if record.is_file() else set()
        pending = [request for request in requests if repr(request) not in built]
        _progress(f"{len(requests)} declared requests, {len(pending)} not built yet "
                  f"(waited {time.monotonic() - waiting:.0f} s for the session lock)")
        if pending:
            os.environ[PREBUILD_ENV] = '1'
            try:
                failed = prepare(pending)
            finally:
                del os.environ[PREBUILD_ENV]
            record.write_text(json.dumps(sorted(built | {repr(request) for request in pending if request not in failed})))
    for request, message in failed.items():
        for item in requests[request]:
            record_error(item, message)


@contextmanager
def _session_lock(journal):
    """Serialize the session's workers on its shared record of finished builds."""
    with open(journal / 'declared-targets.lock', 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        yield journal / 'declared-targets.json'


@pytest.hookimpl(tryfirst=True)
def pytest_runtest_setup(item):
    if item.stash.get(_NEW_BUILD, False):
        pytest.fail(build_mode.NEW_REASON.format(file=item.nodeid), pytrace=False)
    if errors := item.stash.get(_BUILD_ERRORS, []):
        pytest.fail('\n'.join(errors), pytrace=False)


@pytest.hookimpl(optionalhook=True)
def pytest_configure_node(node):
    node.workerinput[ENV] = str(node.config.stash[_STATE][1])


@pytest.hookimpl(optionalhook=True)
def pytest_testnodedown(node, error):
    output = getattr(node, 'workeroutput', {})
    node.config.stash[_PREPARATION_ERRORS].extend(output.get('ninja_preparation_errors', []))
    node.config.stash[_ASKED].extend(output.get('ninja_requests', []))


def pytest_sessionfinish(session):
    config = session.config
    _, journal, temporary = config.stash[_STATE]
    if temporary is None:
        return  # Only the controller can see the complete journal.
    errors = list(dict.fromkeys(config.stash[_PREPARATION_ERRORS]))
    reporter = config.pluginmanager.get_plugin("terminalreporter")
    if errors:
        if reporter is not None:
            reporter.write_line("Declared Ninja target preparation failures:", red=True)
            for message in errors:
                reporter.write_line(message, red=True)
        if session.exitstatus == pytest.ExitCode.OK:
            session.exitstatus = pytest.ExitCode.TESTS_FAILED
    declared = journal / 'declared-targets.json'
    undeclared = undeclared_requests(config.stash[_ASKED], json.loads(declared.read_text()) if declared.is_file() else [])
    if undeclared and reporter is not None:
        reporter.write_line(f"Mod builds requested inside tests, not declared with pytest.mark.ninja_build: "
                            f"{len(undeclared)}", yellow=True)
        for request in undeclared[:20]:
            reporter.write_line(f"  {request}")
        if len(undeclared) > 20:
            reporter.write_line(f"  ... and {len(undeclared) - 20} more")
    try:
        lines = duplicate_report(journal)
    except (OSError, ValueError) as error:
        # An audit that cannot be read is never only reported.
        message, fails = f"Invalid Ninja output audit: {error}", True
    else:
        if not lines:
            return
        message = "Ninja outputs built more than once:\n" + "\n".join(lines)
        fails = config.getini(DUPLICATE_BUILDS) == "fail"
    if reporter is not None:
        reporter.write_line(message, red=fails, yellow=not fails)
    if path := os.environ.get(AUDIT_REPORT_ENV):
        Path(path).write_text(message + "\n")
    if fails and session.exitstatus == pytest.ExitCode.OK:
        session.exitstatus = pytest.ExitCode.TESTS_FAILED


def pytest_unconfigure(config):
    previous, _, temporary = config.stash[_STATE]
    for name, value in ((ENV, previous), (SESSION_ENV, config.stash[_OUTER_SESSION])):
        if value is None:
            os.environ.pop(name, None)
        else:
            os.environ[name] = value
    if temporary is not None:
        temporary.cleanup()

